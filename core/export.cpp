#include "export.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include "engine.h"
#include "group.h"
#include "library.h"
#include "project.h"

namespace {
constexpr float SR = 48000.f;
const char* const FILES[NTRACKS] = {"Drums", "Percus", "Basse", "Synthe"};   // noms de fichiers sans accent
// Un accent monte le son de 30 % (DrumKit::noteOn) : en crans de vélocité.
const int ACCENT_VEL = (int)std::lround(20.0 * std::log10(1.3) / DrumKit::VEL_DB_STEP);

std::string flat(std::string s) {
    for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}

bool copyFile(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    if (!in || !out) return false;
    out << in.rdbuf();
    return (bool)out.flush();
}

float peakOf(const Sample& s) {
    float p = 0.f;
    for (size_t i = 0; i < s.frames(); i++) p = std::max(p, std::max(std::fabs(s.L[i]), std::fabs(s.R[i])));
    return p;
}

// Écrit le son sans jamais l'écrêter ; rend le gain (dB) à remettre à la lecture.
bool writeSound(Sample& s, const std::string& path, float& db) {
    float p = peakOf(s), k = p > 1.f ? 1.f / p : 1.f;
    db = k < 1.f ? -20.f * std::log10(k) : 0.f;
    if (k < 1.f) for (size_t i = 0; i < s.frames(); i++) { s.L[i] *= k; s.R[i] *= k; }
    return saveWav(s, path);
}

bool plainPad(const DrumKit& k, int i) {
    if (!k.sample(i) || k.sample(i)->frames() == 0 || k.soundSat[i] > 0.f || k.p(0) > 0.f) return false;
    for (float v : k.soundParam[i]) if (std::fabs(v - 0.5f) > 1e-4f) return false;
    return true;
}

// Le pad joué à fond, avec ses réglages, jusqu'au silence.
Sample padSound(DrumKit& k, int pad) {
    Sample out;
    out.sr = SR;
    k.allOff();
    float junkL[512], junkR[512];
    for (int i = 0; i < 40; i++) { std::fill(junkL, junkL + 512, 0.f); std::fill(junkR, junkR + 512, 0.f); k.renderStereo(junkL, junkR, 512); }
    k.noteOn(pad, 1.f, false, false);
    size_t loud = 0;
    while (out.L.size() < (size_t)(20 * SR)) {
        size_t at = out.L.size();
        out.L.resize(at + 512, 0.f); out.R.resize(at + 512, 0.f);
        k.renderStereo(&out.L[at], &out.R[at], 512);
        for (size_t i = at; i < at + 512; i++) if (std::fabs(out.L[i]) > 3e-5f || std::fabs(out.R[i]) > 3e-5f) loud = i + 1;
        if (at > loud + (size_t)(0.3f * SR)) break;
    }
    k.allOff();
    loud = std::max<size_t>(loud, 64);
    out.L.resize(loud); out.R.resize(loud);
    return out;
}

// Un clip seul, tel que la MPC le joue en boucle (sans le volume de la piste ni la piste master) : le premier tour
// sert d'élan, pour que la fin des notes se retrouve au début de la boucle.
Sample clipSound(Engine& e, int track, int scene) {
    Sample out;
    out.sr = SR;
    const int len = e.song.tracks[track].clips[scene].len;
    const double loop = len * SR * 60.0 / (e.song.bpm * PPQ);
    const int warm = std::max(1, (int)std::ceil(4 * SR / loop));
    // Très bas dans la sortie, le limiteur ne touche à rien ; remonté ensuite d'autant.
    const float vol = 0.1f, back = 1.f / (vol * vol * 0.9f);
    for (int i = 0; i < NTRACKS; i++) { e.song.tracks[i].volume = vol; e.song.tracks[i].mute = i != track; }
    e.stop(); e.stop();
    e.launchClip(track, scene);
    e.play();
    const size_t from = (size_t)std::llround(loop * warm), to = (size_t)std::llround(loop * (warm + 1));
    std::vector<float> buf(2 * to);
    for (size_t i = 0; i < to; i += 256) e.render(&buf[2 * i], (int)std::min<size_t>(256, to - i));
    e.stop(); e.stop();
    for (size_t i = from; i < to; i++) { out.L.push_back(buf[2 * i] * back); out.R.push_back(buf[2 * i + 1] * back); }
    return out;
}

// Durée à écrire : celle qu'on entend (basse : une note à la fois, un glissé touche la suivante).
int heardLen(const Track& tr, const Clip& c, const Note& n) {
    int len = n.len;
    if (tr.type == T_BASS) {
        int gap = bassGap(c, n), next = -1;
        for (const Note& o : c.notes) if (gap && o.tick == n.tick + gap) next = c.heard(o);
        if (gap && gap < len) len = gap;
        if (n.slide && next >= 0 && gap < n.len + std::max(STEP, c.grid)) len = next == c.heard(n) ? gap : gap + STEP / 4;
    }
    return std::max(1, std::min(len, c.len - n.tick));
}
}  // namespace

std::string exportSong(const std::string& dataDir, const std::string& name, const std::string& outDir) {
    auto ep = std::make_unique<Engine>();
    Engine& e = *ep;
    e.setSampleRate(SR);
    Song& s = e.song;
    for (Track& tr : s.tracks) for (Clip& c : tr.clips) c = Clip();
    s.arrangement.clear();
    std::string g, base = name, file;
    if (!name.empty() && name[0] == '@' && name.find('/') != std::string::npos) { g = name.substr(1, name.find('/') - 1); base = name.substr(g.size() + 2); }
    const std::string dir = dataDir + "/Groupes/" + g;
    file = g.empty() ? dataDir + "/Projets/" + name + ".mpcseq" : dir + "/Morceaux/" + base + ".mpcseq";
    std::vector<SampleRef> refs;
    if (!lib::exists(file) || !(g.empty() ? loadProject(s, file, &refs) : grp::loadSong(s, dir, base, &refs))) return "morceau illisible";
    std::vector<std::string> titles, missing;
    for (const std::string& rel : lib::listAll(dataDir + "/JossLink/Morceaux", ".json")) titles.push_back(lib::title(rel));
    setSongTitles(titles);
    loadSampleMoves(dataDir + "/Samples");
    std::map<int, std::string> padName;
    if (!g.empty()) {
        grp::Kit k;
        if (!grp::loadKit(k, dir)) return "DrumSet du groupe illisible";
        for (int i = 0; i < grp::PADS; i++) if (k.pad[i].used()) padName[i] = k.pad[i].name;
        int lost = 0;
        grp::applyKit(k, grp::loadKitSamples(k, dir, &lost), *static_cast<DrumKit*>(s.tracks[0].inst.get()));
        if (lost) missing.push_back(std::to_string(lost) + " sons du DrumSet");
    }
    for (const SampleRef& r : refs) {
        if (r.track < 0 || r.track >= NTRACKS || r.path.empty()) continue;
        SamplePtr smp = loadAudioFile(r.path);
        if (!smp) { missing.push_back(r.path); continue; }
        Instrument* in = s.tracks[r.track].inst.get();
        if (auto* dk = dynamic_cast<DrumKit*>(in)) { if (r.sound >= 0 && r.sound < DrumKit::PADS) dk->setSample(r.sound, smp); }
        else if (auto* ps = dynamic_cast<PolySynth*>(in)) ps->sample = smp;
    }

    const std::string sounds = outDir + "/Sons/", title = lib::title(base);
    if (!lib::mkdirs(outDir + "/Sons") || !copyFile(file, outDir + "/" + title + ".mpcseq")) return "écriture impossible";
    std::ostringstream o;
    o << "JossLink export 1\ntitre\t" << flat(title) << "\nbpm\t" << s.bpm << "\nsignature\t" << s.sigNum << "\t" << s.sigDen
      << "\nscenes\t" << s.scenes << "\n";
    if (!s.memo.empty()) o << "memo\t" << flat(s.memo) << "\n";
    for (int i = 0; i < s.scenes; i++) if (s.sceneRepeat[i] > 0) o << "enchaine\t" << i << "\t" << s.sceneRepeat[i] << "\t" << s.followOf(i) << "\n";
    for (int sc : s.arrangement) o << "bloc\t" << sc << "\t" << s.sceneLength(sc) << "\n";
    o << "pisteaudio\t" << s.audioDb << "\t" << (s.audioMute ? 1 : 0) << "\n";
    int nAudio = 0;
    for (const Song::AudioClip& c : s.audio) {
        SamplePtr smp = loadAudioFile(c.path);
        if (!smp || !smp->frames()) { missing.push_back(c.path); continue; }
        Sample copy = *smp;
        float db = 0.f;
        std::string wav = "Audio " + std::to_string(++nAudio) + ".wav";
        if (!writeSound(copy, sounds + wav, db)) return "écriture impossible";
        o << "audio\t" << c.step * STEP << "\t" << c.gainDb + db << "\t" << wav << "\t" << copy.frames() << "\t" << std::lround(copy.sr) << "\t" << flat(soundTitle(c.path)) << "\n";
    }
    float vol[NTRACKS];
    bool mute[NTRACKS];
    for (int t = 0; t < NTRACKS; t++) { vol[t] = s.tracks[t].volume; mute[t] = s.tracks[t].mute; }
    std::vector<Sample> mix(s.scenes);   // chaque scène, toutes pistes ensemble, pour connaître son niveau
    for (int t = 0; t < NTRACKS; t++) {
        Track& tr = s.tracks[t];
        bool any = false;
        for (int c = 0; c < s.scenes; c++) any = any || tr.clips[c].exists;
        if (!any) continue;
        o << "piste\t" << t << "\t" << tr.name << "\t" << tr.color << "\t" << vol[t] * vol[t] << "\t" << (mute[t] ? 1 : 0) << "\t" << (tr.isKit() ? 1 : 0) << "\n";
        if (auto* k = dynamic_cast<DrumKit*>(tr.inst.get())) {
            auto nameOf = [&](int i) -> std::string {
                if (t == 0 && padName.count(i) && !padName[i].empty()) return padName[i];
                return k->sample(i) ? soundTitle(k->sample(i)->path) : k->soundName(i);
            };
            // Le charley fermé (A3) coupe l'ouvert (A4). Dans Live chacun coupe l'autre : seulement s'ils sont à leur place.
            const bool hats = !k->empty(2) && !k->empty(3) && grp::standardPad(nameOf(2)) == 2 && grp::standardPad(nameOf(3)) != 2;
            for (int i = 0; i < DrumKit::PADS; i++) {
                if (k->empty(i)) continue;
                SamplePtr smp = k->sample(i);
                std::string nm = nameOf(i);
                Sample snd = plainPad(*k, i) ? *smp : padSound(*k, i);
                float db = 0.f, own = plainPad(*k, i) ? k->levelDb[i] + 20.f * std::log10(DrumKit::SAMPLE_GAIN) : 0.f;
                std::string wav = std::string(FILES[t]) + " " + std::string(1, (char)('A' + i / DrumKit::BANK)) + std::to_string(i % DrumKit::BANK + 1) + ".wav";
                if (!writeSound(snd, sounds + wav, db)) return "écriture impossible";
                o << "pad\t" << t << "\t" << i << "\t" << flat(nm) << "\t" << wav << "\t" << db + own << "\t" << snd.frames() << "\t" << std::lround(snd.sr)
                  << "\t" << (t == 0 && hats && (i == 2 || i == 3) ? 1 : 0)
                  << "\t" << (smp ? 0 : 1) << "\n";   // un son d'origine rejoué coupe le précédent ; un sample, non
            }
        }
        // Le Drum Buss et la saturation du kit n'existent pas dans Live : la batterie est alors aussi enregistrée.
        const bool audio = !tr.isKit() || (t == 0 && !s.drumBus.isDefault()) || tr.inst->p(0) > 0.f;
        for (int c = 0; c < s.scenes; c++) {
            const Clip& cl = tr.clips[c];
            if (!cl.exists || cl.len <= 0) continue;
            o << "clip\t" << t << "\t" << c << "\t" << cl.len << "\t" << cl.grid << "\t" << flat(cl.name) << "\n";
            int heard = 0;
            for (size_t i = 0; i < cl.notes.size(); i++) {
                const Note& n = cl.notes[i];
                if (n.tick < 0 || n.tick >= cl.len) continue;   // au-delà du clip : la MPC ne la joue pas
                bool later = false;
                if (tr.type == T_BASS) for (size_t j = i + 1; j < cl.notes.size(); j++) later = later || cl.notes[j].tick == n.tick;
                if (later) continue;
                int v = n.accent ? std::max(n.vel + ACCENT_VEL, tr.isKit() ? 1 : 120) : n.vel;
                o << "note\t" << n.tick << "\t" << (tr.isKit() ? std::min(cl.grid, cl.len - n.tick) : heardLen(tr, cl, n)) << "\t" << cl.heard(n) << "\t" << std::max(1, std::min(127, v)) << "\n";
                heard++;
            }
            if (!heard) continue;
            Sample snd = clipSound(e, t, c);
            if (!mute[t]) {
                Sample& m = mix[c];
                size_t had = m.frames(), n = std::max(had, snd.frames());
                m.L.resize(n); m.R.resize(n);
                for (size_t i = had; had && i < n; i++) { m.L[i] = m.L[i % had]; m.R[i] = m.R[i % had]; }
                for (size_t i = 0; i < n; i++) { m.L[i] += snd.L[i % snd.frames()] * vol[t] * vol[t]; m.R[i] += snd.R[i % snd.frames()] * vol[t] * vol[t]; }
            }
            if (!audio) continue;
            float db = 0.f;
            std::string wav = std::string(FILES[t]) + " scene " + std::to_string(c + 1) + ".wav";
            if (!writeSound(snd, sounds + wav, db)) return "écriture impossible";
            o << "son\t" << t << "\t" << c << "\t" << wav << "\t" << db << "\t" << snd.frames() << "\t" << std::lround(snd.sr) << "\n";
        }
    }
    float loud = 0.f;
    for (const Sample& m : mix) loud = std::max(loud, peakOf(m));
    // Trop fort, la MPC arrondit le son en sortie ; Live, lui, écrête : toutes les pistes baissent ensemble.
    if (loud > 0.95f) o << "baisse\t" << 20.f * std::log10(0.95f / loud) << "\n";
    for (const std::string& m : missing) o << "manque\t" << flat(m) << "\n";
    o << "fin\n";
    return writeProjectText(o.str(), outDir + "/morceau.txt") ? "" : "écriture impossible";
}

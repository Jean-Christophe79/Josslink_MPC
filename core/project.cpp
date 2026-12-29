#include "project.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {
struct Out {
    std::string s;
    __attribute__((format(printf, 2, 3))) void f(const char* fmt, ...) {
        char buf[512];
        va_list ap;
        va_start(ap, fmt);
        int n = std::vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        if (n > 0) s.append(buf, std::min(n, (int)sizeof buf - 1));
    }
};
}  // namespace

std::string projectText(const Song& song) {
    Out o;
    o.f("MPCSeq 1\nbpm %g\n", song.bpm);
    if (song.sigNum != 4 || song.sigDen != 4) o.f("sig %d %d\n", song.sigNum, song.sigDen);   // absent = 4/4
    if (song.scenes != NSCENES) o.f("scenes %d\n", song.scenes);                                // absent = 6
    for (int s = 0; s < MAX_SCENES; s++) if (song.sceneRepeat[s] > 0) o.f("follow %d %d %d\n", s, song.sceneRepeat[s], song.sceneFollow[s]);   // absent = en boucle
    if (!song.memo.empty()) o.s += "memo " + song.memo + "\n";   // note de concert (absent = aucune)
    for (const MidiMap& m : song.midiMaps) o.s += "midimap " + mapLine(m) + "\n";
    if (!song.joss.empty()) {   // morceau JossLink lié
        o.s += "joss " + song.joss + "\n";
        o.f("josshash %016llx\n", (unsigned long long)song.jossHash);
        o.f("jossrows %d\n", song.jossRows);
        if (song.jossBanks) o.s += "jossbanks 1\n";
        if (song.jossFollow) o.s += "jossfollow 1\n";
        if (!song.jossSet.empty()) o.s += "jossset " + song.jossSet + "\n";
        for (int p = 0; p < JOSS_PADS; p++) if (song.jossRow[p] >= 0) o.f("jossrow %d %d\n", p, song.jossRow[p]);
        for (auto& w : song.jossOwn) o.s += "jossown " + std::to_string(w.first) + " " + w.second + "\n";
    }
    for (const Song::AudioClip& c : song.audio) o.s += "audio " + std::to_string(c.step) + " " + std::to_string(c.gainDb) + " " + c.path + "\n";
    if (song.audioDb) o.f("audiolevel %d\n", song.audioDb);
    if (song.audioMute) o.s += "audiomute 1\n";
    if (!song.drumBus.isDefault())   // Drum Buss de la piste Drums (absent = neutre, coupé)
        for (int i = 0; i < MasterBus::COUNT; i++) o.f("bus %d %g\n", i, song.drumBus.params[i].value);
    if (!song.arrangement.empty()) {   // ligne absente des anciens fichiers : arrangement vide
        o.s += "arr";
        for (int s : song.arrangement) o.f(" %d", s);
        o.s += "\n";
    }
    for (int t = 0; t < NTRACKS; t++) {
        const Track& tr = song.tracks[t];
        o.f("track %d\nvolume %g\nmute %d\nviewBase %d\n", t, tr.volume, tr.mute ? 1 : 0, tr.viewBase);
        if (tr.inst) {
            for (size_t i = 0; i < tr.inst->params.size(); i++) o.f("param %zu %g\n", i, tr.inst->params[i].value);
            if (auto* dk = dynamic_cast<const DrumKit*>(tr.inst.get())) {
                for (int s = 0; s < DrumKit::PADS; s++) {
                    if (dk->levelDb[s]) o.f("level %d %d\n", s, dk->levelDb[s]);
                    bool custom = false;
                    for (float v : dk->soundParam[s]) if (v != 0.5f) custom = true;
                    if (custom) {
                        o.f("sound %d", s);
                        for (float v : dk->soundParam[s]) o.f(" %g", v);
                        o.f("\n");
                    }
                    if (dk->soundSat[s] > 0.f) o.f("sat %d %g\n", s, dk->soundSat[s]);
                    if (auto smp = dk->sample(s)) if (!smp->path.empty()) o.s += "sample " + std::to_string(s) + " " + smp->path + "\n";
                }
            }
            if (auto* ps = dynamic_cast<const PolySynth*>(tr.inst.get()))
                if (ps->sample && !ps->sample->path.empty()) o.s += "sample -1 " + ps->sample->path + "\n";
        }
        for (int s = 0; s < MAX_SCENES; s++) {
            const Clip& c = tr.clips[s];
            if (!c.exists) continue;
            o.s += "clip " + std::to_string(s) + " " + std::to_string(c.len) + " " + c.name + "\n";
            if (c.grid != STEP) o.s += "grid " + std::to_string(c.grid) + "\n";   // clip ternaire
            if (c.transpose) o.s += "transpose " + std::to_string(c.transpose) + "\n";
            for (const Note& n : c.notes)
                o.f("note %d %d %d %d %d %d\n", n.tick, n.len, n.pitch, n.vel, n.accent ? 1 : 0, n.slide ? 1 : 0);
        }
    }
    o.s += "end\n";
    return o.s;
}

bool writeProjectText(const std::string& text, const std::string& path) {
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = std::fflush(f) == 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

bool saveProject(const Song& song, const std::string& path) { return writeProjectText(projectText(song), path); }

static bool loadFrom(Song& song, std::istream& in, std::vector<SampleRef>* samples, bool music);

bool loadProject(Song& song, const std::string& path, std::vector<SampleRef>* samples) {
    std::ifstream in(path);
    return loadFrom(song, in, samples, false);
}

bool loadProjectText(Song& song, const std::string& text, std::vector<SampleRef>* samples) {
    std::istringstream in(text);
    return loadFrom(song, in, samples, false);
}

bool restoreProjectText(Song& song, const std::string& text) {
    std::istringstream in(text);
    return loadFrom(song, in, nullptr, true);
}

// music : seulement la musique (annuler / rétablir) ; muets et défilement restent tels quels.
static bool loadFrom(Song& song, std::istream& in, std::vector<SampleRef>* samples, bool music) {
    std::string line;
    if (!std::getline(in, line) || line.rfind("MPCSeq ", 0) != 0) return false;
    for (Track& tr : song.tracks) for (Clip& c : tr.clips) c = Clip();
    song.arrangement.clear();
    song.sigNum = 4; song.sigDen = 4;
    song.scenes = NSCENES;
    song.clearFollow();
    song.drumBus.reset();
    if (!music) { song.audio.clear(); song.audioDb = 0; song.audioMute = false; song.midiMaps.clear(); song.memo.clear(); }
    if (!music) { song.joss.clear(); song.jossHash = 0; song.jossRows = 18; song.jossBanks = false; song.jossFollow = false; song.jossOwn.clear(); song.jossSet.clear(); for (int& r : song.jossRow) r = -1; }
    Track* tr = nullptr;
    int trackIndex = -1;
    Clip* clip = nullptr;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string key;
        ss >> key;
        if (key == "bpm") ss >> song.bpm;
        else if (key == "bus") { int i; float v; if (ss >> i >> v && i >= 0 && i < MasterBus::COUNT) song.drumBus.params[i].value = v; }
        else if (key == "audio") { Song::AudioClip c; if (!music && ss >> c.step >> c.gainDb) { std::getline(ss >> std::ws, c.path); song.audio.push_back(c); } }
        else if (key == "memo") { if (!music) std::getline(ss >> std::ws, song.memo); }
        else if (key == "audiolevel") { if (!music) ss >> song.audioDb; }
        else if (key == "audiomute") { int m = 0; if (!music) { ss >> m; song.audioMute = m != 0; } }
        else if (key == "joss") { if (!music) { std::getline(ss >> std::ws, song.joss); } }
        else if (key == "jossrows") { if (!music) ss >> song.jossRows; }
        else if (key == "jossbanks") { int b = 0; if (!music && ss >> b) song.jossBanks = b != 0; }
        else if (key == "jossfollow") { int b = 0; if (!music && ss >> b) song.jossFollow = b != 0; }
        else if (key == "follow") {
            int s, n, f;
            if (ss >> s >> n >> f && s >= 0 && s < MAX_SCENES) { song.sceneRepeat[s] = std::clamp(n, 0, (int)Song::MAX_REPEAT); song.sceneFollow[s] = f >= 0 && f < MAX_SCENES ? f : (int)Song::FOLLOW_STOP; }
        }
        else if (key == "josshash") { if (!music) { std::string h; ss >> h; song.jossHash = std::strtoull(h.c_str(), nullptr, 16); } }
        else if (key == "jossset") { if (!music) std::getline(ss >> std::ws, song.jossSet); }
        else if (key == "jossown") { int k; if (!music && ss >> k) { std::string f; std::getline(ss >> std::ws, f); song.jossOwn[k] = f; } }
        else if (key == "jossrow") { int p, r; if (!music && ss >> p >> r && p >= 0 && p < JOSS_PADS) song.jossRow[p] = r; }
        else if (key == "midimap") { std::string r; std::getline(ss, r); MidiMap m; if (!music && parseMap(r, m)) song.midiMaps.push_back(m); }
        else if (key == "scenes") { int n = NSCENES; ss >> n; song.scenes = std::max(1, std::min(MAX_SCENES, n)); }
        else if (key == "sig") { int n = 4, d = 4; ss >> n >> d; if (n >= 1 && n <= 16 && (d == 4 || d == 8)) { song.sigNum = n; song.sigDen = d; } }
        else if (key == "arr") { int s; while (ss >> s) if (s >= 0 && s < MAX_SCENES) song.arrangement.push_back(s); }
        else if (key == "track") {
            ss >> trackIndex;
            tr = trackIndex >= 0 && trackIndex < NTRACKS ? &song.tracks[trackIndex] : nullptr;
            clip = nullptr;
            // Niveaux et réglages des sons : seules les valeurs changées sont écrites, le reste revient au défaut.
            // Glissé de la basse : absent des anciens fichiers → la valeur d'origine.
            if (tr) if (auto* ab = dynamic_cast<AcidBass*>(tr->inst.get())) ab->params[AcidBass::SLIDE].value = AcidBass::SLIDE_DEFAULT;
            if (tr) if (auto* dk = dynamic_cast<DrumKit*>(tr->inst.get()))
                for (int s = 0; s < DrumKit::PADS; s++) {
                    dk->levelDb[s] = 0;
                    dk->soundSat[s] = 0.f;
                    for (int k = 0; k < DrumKit::SOUND_PARAMS; k++) dk->soundParam[s][k] = 0.5f;
                }
        } else if (!tr) continue;
        else if (key == "volume") ss >> tr->volume;
        else if (key == "mute") { int m = 0; ss >> m; if (!music) tr->mute = m != 0; }
        else if (key == "viewBase") { int v = 0; ss >> v; if (!music) tr->viewBase = v; }
        else if (key == "param") {
            size_t i; float v;
            if (ss >> i >> v && tr->inst && i < tr->inst->params.size()) tr->inst->params[i].value = v;
        } else if (key == "level") {
            int s, db;
            if (auto* dk = dynamic_cast<DrumKit*>(tr->inst.get())) if (ss >> s >> db && s >= 0 && s < DrumKit::PADS) dk->levelDb[s] = db;
        } else if (key == "sat") {
            int s; float v;
            if (auto* dk = dynamic_cast<DrumKit*>(tr->inst.get())) if (ss >> s >> v && s >= 0 && s < DrumKit::PADS) dk->soundSat[s] = std::clamp(v, 0.f, 1.f);
        } else if (key == "sound") {
            int s;
            if (auto* dk = dynamic_cast<DrumKit*>(tr->inst.get()))
                if (ss >> s && s >= 0 && s < DrumKit::PADS)
                    for (int k = 0; k < DrumKit::SOUND_PARAMS; k++) { float v; if (ss >> v) dk->soundParam[s][k] = v; }
        } else if (key == "sample") {
            int s; std::string p;
            ss >> s; std::getline(ss >> std::ws, p);
            if (samples && !p.empty()) samples->push_back({trackIndex, s, p});
        } else if (key == "clip") {
            int s, len; std::string name;
            ss >> s >> len; std::getline(ss >> std::ws, name);
            if (s < 0 || s >= MAX_SCENES) { clip = nullptr; continue; }
            if (s >= song.scenes) song.scenes = s + 1;
            clip = &tr->clips[s];
            clip->exists = true; clip->len = len > 0 ? len : BAR; clip->name = name;
        } else if (key == "grid" && clip) {
            int g = STEP;
            ss >> g;
            clip->grid = validGrid(g) ? g : STEP;
        } else if (key == "transpose" && clip) {
            int v = 0;
            ss >> v;
            clip->transpose = tr->isKit() ? 0 : std::clamp(v, -Clip::MAX_TRANSPOSE, Clip::MAX_TRANSPOSE);
        } else if (key == "note" && clip) {
            Note n; int a = 0, sl = 0;
            if (ss >> n.tick >> n.len >> n.pitch >> n.vel >> a >> sl) { n.accent = a; n.slide = sl; clip->notes.push_back(n); }
        }
    }
    return true;
}

std::string musicText(const Song& song) {
    std::string all = projectText(song), out;
    size_t i = 0;
    while (i < all.size()) {
        size_t e = all.find('\n', i);
        if (e == std::string::npos) e = all.size();
        std::string line = all.substr(i, e - i);
        if (line.rfind("mute ", 0) != 0 && line.rfind("viewBase ", 0) != 0 && line.rfind("sample ", 0) != 0 && line.rfind("joss", 0) != 0 && line.rfind("audio", 0) != 0 && line.rfind("midimap", 0) != 0 && line.rfind("memo ", 0) != 0) out += line + "\n";
        i = e + 1;
    }
    return out;
}

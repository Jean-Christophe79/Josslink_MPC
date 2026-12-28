// MIDI : clavier vers la Basse et/ou le Synthé, footswitchs programmables, écran de réglage.
#include "app.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace {

const uint32_t PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A;
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, GREEN = 0x5BD16A;
const uint32_t MIDI_COLOR = 0x4FD1C5;

// Onglets
const Box TAB_TRACKS{10, 62, 200, 46}, TAB_FOOT{216, 62, 200, 46}, TAB_MAPS{422, 62, 200, 46}, B_LEARN{628, 62, 230, 46};
// Onglet Attributions : une ligne par attribution apprise
const int MAP_Y = 120, MAP_H = 56, MAP_ROWS = 10;
Box mapRow(int i) { return {10, MAP_Y + i * MAP_H, 1260, MAP_H - 6}; }
Box mapGlobal(int i) { Box r = mapRow(i); return {r.x + 860, r.y + 5, 240, r.h - 10}; }
Box mapRemove(int i) { Box r = mapRow(i); return {r.x + 1108, r.y + 5, 146, r.h - 10}; }
const Box MAP_PREV{10, 700, 160, 50}, MAP_NEXT{1110, 700, 160, 50};
// Onglet Pistes : une carte par piste (entrée, sortie)
const int CARD_X = 10, CARD_W = 890, CARD_Y = 116, CARD_H = 160, CARD_GAP = 6;
Box card(int t) { return {CARD_X, CARD_Y + t * (CARD_H + CARD_GAP), CARD_W, CARD_H}; }
Box portBox(int t, int row) { Box c = card(t); return {c.x + 130, c.y + 46 + row * 56, 340, 48}; }
Box chMinus(int t, int row) { Box c = card(t); return {c.x + 480, c.y + 46 + row * 56, 48, 48}; }
Box chValue(int t, int row) { Box c = card(t); return {c.x + 530, c.y + 46 + row * 56, 84, 48}; }
Box chPlus(int t, int row) { Box c = card(t); return {c.x + 616, c.y + 46 + row * 56, 48, 48}; }
Box lastBox(int t, int row) { Box c = card(t); return {c.x + 676, c.y + 46 + row * 56, 204, 48}; }
Box octMinus(int t) { Box b = lastBox(t, 0); return {b.x, b.y, 48, b.h}; }
Box octPlus(int t) { Box b = lastBox(t, 0); return {b.x + b.w - 48, b.y, 48, b.h}; }
const int DEV_X = 915, DEV_W = 355;
// Choix d'un appareil (par-dessus l'écran)
const int PICK_X = 240, PICK_W = 800, PICK_Y = 120, PICK_ROW = 58;
// Onglet Footswitchs
const int FS_X = 10, FS_W = 590, FS_Y = 120, FS_H = 44, FS_GAP = 6;
Box footRow(int i) { return {FS_X, FS_Y + i * (FS_H + FS_GAP), FS_W, FS_H}; }
Box learnBox(int i) { Box r = footRow(i); return {r.x + r.w - 124, r.y + 4, 118, 36}; }
const int ACT_Y = 450, ACT_W = 194, ACT_H = 36;
Box actionBox(int a) { return {FS_X + (a % 3) * (ACT_W + 4), ACT_Y + (a / 3) * (ACT_H + 4), ACT_W, ACT_H}; }
// Scène n° : − / + à côté du bouton (dernier rang)
const Box B_SC_MINUS{FS_X + 198, ACT_Y + 5 * 40, 94, 36}, B_SC_PLUS{FS_X + 296, ACT_Y + 5 * 40, 94, 36};
const Box B_LATCH{FS_X, 700, 290, 40}, B_FORGET{FS_X + 300, 700, 290, 40};

void button3d(Canvas& cv, const Box& r, const std::string& label, bool on, uint32_t onColor = 0xE8E8E8) {
    cv.focusable(r);
    cv.fill(r, on ? onColor : PANEL2);
    cv.frame(r, on ? onColor : LINE);
    cv.textCentered(r, label, 2, on ? DARK : TEXT);
}


std::string fit(const std::string& s, int maxChars) {   // coupe proprement en UTF-8
    size_t bytes = 0; int n = 0;
    while (bytes < s.size() && n < maxChars) {
        unsigned char c = (unsigned char)s[bytes];
        bytes += c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        n++;
    }
    return bytes >= s.size() ? s : s.substr(0, bytes) + "~";
}

double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

}  // namespace

// ---------------------------------------------------------------- réception

void App::setMidiPorts(const std::vector<MidiPortInfo>& infos) {
    std::vector<MidiPort> ports(infos.size());
    for (size_t i = 0; i < infos.size(); i++) {
        ports[i].name = infos[i].name; ports[i].in = infos[i].in; ports[i].out = infos[i].out;
        for (auto& old : midiPorts) if (old.name == infos[i].name) { ports[i].flash = old.flash; break; }
    }
    midiPorts = std::move(ports);
    applyMidiRoutes();
}

// Donne au moteur la sortie de chaque piste ; « MIDI » sans l'appareil branché = son interne.
void App::applyMidiRoutes() {
    for (int t = 0; t < NTRACKS; t++) {
        const MidiRoute& r = midi.route[t];
        int idx = -1;
        if (!r.out.empty())
            for (int i = 0; i < (int)midiPorts.size(); i++) if (midiPorts[i].out && midiPorts[i].name == r.out) { idx = i; break; }
        bool send = r.sound != SOUND_INTERNAL && idx >= 0;
        bool internal = r.sound != SOUND_MIDI || idx < 0;
        eng.setRoute(t, send ? idx : -1, r.outChannel - 1, internal);
    }
}

void App::midiIn(int port, const uint8_t* bytes, int len) {
    if (port < 0) return;
    while ((int)midiPorts.size() <= port) { MidiPort np; np.name = "Port " + std::to_string(midiPorts.size() + 1); midiPorts.push_back(np); }
    MidiPort& p = midiPorts[port];
    MidiMsg m;
    for (int i = 0; i < len; i++)
        if (p.parser.push(bytes[i], m)) { p.flash = 1.f; handleMidi(port, m); }
}

void App::handleMidi(int port, const MidiMsg& m) {
    {   // Dernier message reçu, pour vérifier ce qu'envoie un appareil.
        char b[96];
        int ty = m.type();
        if (ty == 0x90 && m.d2 > 0) std::snprintf(b, sizeof b, "Note %d vél. %d", m.d1, m.d2);
        else if (ty == 0x80 || ty == 0x90) std::snprintf(b, sizeof b, "Note %d relâchée", m.d1);
        else if (ty == 0xB0) std::snprintf(b, sizeof b, "CC %d = %d", m.d1, m.d2);
        else if (ty == 0xC0) std::snprintf(b, sizeof b, "PC %d", m.d1);
        else if (ty == 0xE0) std::snprintf(b, sizeof b, "Pitch bend");
        else std::snprintf(b, sizeof b, "Message %02X", m.status);
        lastMidi = std::string(b) + " · canal " + std::to_string(m.channel());
        if (port < (int)midiPorts.size()) lastMidi += "\n" + midiPorts[port].name;
    }
    if (game) return;                   // pendant le jeu, claviers et pédales ne touchent pas au morceau
    if (learnMidi(m)) return;            // apprentissage MIDI : ce message devient l'attribution
    if (applyMaps(m)) return;            // attributions apprises
    if (handleFootswitch(m)) return;
    const std::string pname = port >= 0 && port < (int)midiPorts.size() ? midiPorts[port].name : "";

    // Les pistes qui écoutent cet appareil sur ce canal.
    bool listens[NTRACKS] = {};
    bool any = false;
    for (int t = 0; t < NTRACKS; t++) {
        const MidiRoute& r = midi.route[t];
        bool dev = r.in == "*" || (!r.in.empty() && r.in == pname);
        listens[t] = dev && (r.inChannel == 0 || r.inChannel == m.channel());
        any = any || listens[t];
    }
    int ty = m.type();
    if (ty == 0xB0) {
        if (!any) return;
        if (m.d1 == 64) {                        // pédale de sustain : tient les notes du Synthé
            bool on = m.d2 >= 64;
            if (sustain && !on) {
                for (int code : sustained) {
                    int t = code / 128, p = code % 128;
                    if (!keyHeld[t][p].on) eng.liveNoteOff(t, p);
                }
                sustained.clear();
            }
            sustain = on;
        } else if (m.d1 == 120 || m.d1 == 123) {  // tout couper
            for (int t = 0; t < NTRACKS; t++) {
                if (!listens[t]) continue;
                for (auto& h : keyHeld[t]) noteEnd(h, false);
                eng.liveAllOff(t);
            }
            bassKeys.clear(); sustained.clear();
        }
        return;
    }
    bool on = ty == 0x90 && m.d2 > 0, off = ty == 0x80 || (ty == 0x90 && m.d2 == 0);
    if (!on && !off) return;
    auto target = [&](int t, int note) {
        if (track(t).isKit()) {   // note General MIDI du son, sinon do1 (36) = pad 1
            bool perc = track(t).type == T_PERC;
            for (int s = 0; s < 16; s++) if (Engine::kitNote(perc, s) == note) return s;
            if (note >= 52 && note < 36 + DrumKit::PADS) return note - 36;   // banques B à D : notes à la suite
            return ((note - 36) % 16 + 16) % 16;
        }
        return std::clamp(note + 12 * midi.route[t].octave, 0, 127);
    };
    for (int t = 0; t < NTRACKS; t++) {
        if (!listens[t]) continue;
        int p = target(t, m.d1);
        if (on) {
            if (track(t).isKit()) { if (t == selTrack && p / 16 == padBank[t]) padFlash[p % 16] = 1.f; selSound[t] = p; }
            keyOn(t, p, m.d2);
        } else if (keyHeld[t][p].on) keyOff(t, p);
    }
}

// Basse jouée en direct (clavier et pads) : les notes tenues, la dernière est celle qu'on entend.
bool App::bassPress(int pitch) {
    bassKeys.erase(std::remove(bassKeys.begin(), bassKeys.end(), pitch), bassKeys.end());
    bassKeys.push_back(pitch);
    return bassKeys.size() > 1;
}

void App::bassRelease(Held& h) {
    bool wasTop = !bassKeys.empty() && bassKeys.back() == h.pitch;
    bassKeys.erase(std::remove(bassKeys.begin(), bassKeys.end(), h.pitch), bassKeys.end());
    bool back = wasTop && !bassKeys.empty() && !repeatOn();
    if (back) eng.liveGlide(h.track, bassKeys.back());
    noteEnd(h, !back);
}

void App::keyOn(int t, int pitch, int vel) {
    Held& h = keyHeld[t][pitch];
    if (h.on) noteEnd(h);
    if (track(t).type == T_BASS) {
        noteStart(h, t, pitch, vel, bassPress(pitch));
    } else {
        noteStart(h, t, pitch, vel);
    }
}

void App::keyOff(int t, int pitch) {
    Held& h = keyHeld[t][pitch];
    if (track(t).type == T_BASS) {
        bassRelease(h);
    } else if (sustain && track(t).type == T_SYNTH) {
        noteEnd(h, false);
        sustained.push_back(t * 128 + pitch);
    } else {
        noteEnd(h);
    }
}

// ---------------------------------------------------------------- footswitchs

bool App::handleFootswitch(const MidiMsg& m) {
    int ty = m.type();
    int kind = ty == 0xB0 ? 1 : (ty == 0x90 || ty == 0x80) ? 2 : ty == 0xC0 ? 3 : 0;
    if (!kind) return false;
    bool noteOn = ty == 0x90 && m.d2 > 0;

    if (learnFoot >= 0 && (kind != 2 || noteOn)) {
        MidiConfig::Foot& f = midi.foot[learnFoot];
        f.kind = kind; f.channel = m.channel(); f.number = m.d1;
        f.pressHigh = kind != 1 || m.d2 >= 64;
        f.lastValue = kind == 1 ? m.d2 : -1;
        footFlash[learnFoot] = 1.f;
        selFoot = learnFoot;
        learnFoot = -1;
        saveMidi();
        return true;
    }
    bool matched = false;
    for (int i = 0; i < MidiConfig::NFOOT; i++) {
        MidiConfig::Foot& f = midi.foot[i];
        if (f.kind != kind || f.channel != m.channel() || f.number != m.d1) continue;
        matched = true;
        bool fire = false;
        if (kind == 1) {
            bool high = m.d2 >= 64;
            bool changed = f.lastValue < 0 || (f.lastValue >= 64) != high;
            fire = f.latch ? changed : (changed && high == f.pressHigh);
            f.lastValue = m.d2;
        } else if (kind == 2) {
            fire = noteOn;
        } else {
            fire = true;
        }
        if (fire) {
            footFlash[i] = 1.f;
            if (f.action == FA_SCENE_N) {   // lancer une scène précise (et la lecture)
                if (f.scene < eng.song.scenes) { selScene = f.scene; eng.launchScene(f.scene); if (!eng.isPlaying()) { eng.forgetPause(); eng.play(); } }
            } else footAction(f.action);
        }
    }
    return matched;
}

void App::footAction(int a) {
    switch (a) {
        case FA_PLAY_STOP: button(eng.isPlaying() ? Btn::STOP : Btn::PLAY); break;
        case FA_START: button(Btn::PLAY); break;
        case FA_STOP: button(Btn::STOP); break;
        case FA_REC: button(Btn::REC); break;
        case FA_SCENE_NEXT: selScene = std::min(eng.song.scenes - 1, selScene + 1); eng.launchScene(selScene); eng.play(); break;
        case FA_SCENE_PREV: selScene = std::max(0, selScene - 1); eng.launchScene(selScene); eng.play(); break;
        case FA_SCENE_RELAUNCH: eng.launchScene(selScene); eng.play(); break;
        case FA_STOP_ALL: eng.stopAll(); break;
        case FA_CLIP:
            if (eng.playingClip(selTrack) == selScene && eng.queuedClip(selTrack) == Engine::NONE) eng.stopClip(selTrack);
            else button(Btn::LAUNCH);
            break;
        case FA_TRACK_NEXT: button(Btn::TRACK_NEXT); break;
        case FA_TRACK_PREV: button(Btn::TRACK_PREV); break;
        case FA_METRO: button(Btn::METRO); break;
        case FA_TAP: {
            double now = nowSeconds();
            if (tapCount > 0 && now - tapTimes[std::min(tapCount, 4) - 1] > 2.0) tapCount = 0;
            if (tapCount >= 4) { std::rotate(tapTimes, tapTimes + 1, tapTimes + 4); tapTimes[3] = now; }
            else tapTimes[tapCount] = now;
            tapCount++;
            int k = std::min(tapCount, 4);
            if (k >= 2) {
                double bpm = 60.0 * (k - 1) / (tapTimes[k - 1] - tapTimes[0]);
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                eng.song.bpm = (float)std::round(std::clamp(bpm, 40.0, 250.0));
            }
            break;
        }
        case FA_SAMPLER_REC: {
            Recorder::State st = eng.recorder.state();
            if (st == Recorder::IDLE) { eng.recorder.arm(); lastRecState = Recorder::ARMED; }
            else if (st == Recorder::RECORDING) { finishRecording(); lastRecState = Recorder::IDLE; }
            else { eng.recorder.cancel(); lastRecState = Recorder::IDLE; }
            break;
        }
        default: break;
    }
}

void App::saveMidi() {
    if (midiCfgPath.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(dataDir, ec);
    midi.save(midiCfgPath);
}

// ---------------------------------------------------------------- tactile

void App::openPicker(int t, bool out) {
    pickTrack = t; pickOut = out ? 1 : 0;
    pickOptions.clear();
    pickOptions.push_back("");                        // Aucune
    if (!out) pickOptions.push_back("*");             // Toutes les entrées
    for (auto& p : midiPorts) if ((out ? p.out : p.in) && pickOptions.size() < 10) pickOptions.push_back(p.name);
    const std::string& cur = out ? midi.route[t].out : midi.route[t].in;
    if (std::find(pickOptions.begin(), pickOptions.end(), cur) == pickOptions.end()) pickOptions.push_back(cur);
}

static std::string portLabel(const std::string& name, bool out) {
    if (name.empty()) return "Aucune";
    if (name == "*" && !out) return "Toutes les entrées";
    return name;
}

void App::touchMidi(int x, int y) {
    bool changed = false;
    if (pickTrack >= 0) {   // liste des appareils ouverte
        int i = (y - PICK_Y - 60) / PICK_ROW;
        if (x >= PICK_X && x < PICK_X + PICK_W && y >= PICK_Y + 60 && i >= 0 && i < (int)pickOptions.size()) {
            (pickOut ? midi.route[pickTrack].out : midi.route[pickTrack].in) = pickOptions[i];
            if (pickOut && !pickOptions[i].empty() && midi.route[pickTrack].sound == SOUND_INTERNAL)
                midi.route[pickTrack].sound = SOUND_MIDI;   // choisir une sortie, c'est vouloir l'entendre là
            changed = true;
        }
        pickTrack = -1;
        if (changed) { saveMidi(); applyMidiRoutes(); }
        return;
    }
    if (TAB_TRACKS.contains(x, y)) { midiTab = 0; return; }
    if (TAB_FOOT.contains(x, y)) { midiTab = 1; return; }
    if (TAB_MAPS.contains(x, y)) { midiTab = 2; return; }
    if (B_LEARN.contains(x, y)) { startLearn(); view = mainView; return; }   // on va attribuer sur la Session / l'Arrangement
    if (midiTab == 2) {
        std::vector<std::pair<bool, int>> all;   // (tous les projets ?, index)
        for (int i = 0; i < (int)eng.song.midiMaps.size(); i++) all.push_back({false, i});
        for (int i = 0; i < (int)midi.maps.size(); i++) all.push_back({true, i});
        int pages = std::max(1, ((int)all.size() + MAP_ROWS - 1) / MAP_ROWS);
        mapPage = std::min(mapPage, pages - 1);
        if (MAP_PREV.contains(x, y)) { mapPage = std::max(0, mapPage - 1); return; }
        if (MAP_NEXT.contains(x, y)) { mapPage = std::min(pages - 1, mapPage + 1); return; }
        for (int r = 0; r < MAP_ROWS; r++) {
            int k = mapPage * MAP_ROWS + r;
            if (k >= (int)all.size()) break;
            bool g = all[k].first; int i = all[k].second;
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            if (mapRemove(r).contains(x, y)) {
                if (g) midi.maps.erase(midi.maps.begin() + i); else eng.song.midiMaps.erase(eng.song.midiMaps.begin() + i);
                if (g) saveMidi();
                return;
            }
            if (mapGlobal(r).contains(x, y)) {   // passer d'une liste à l'autre
                if (g) { eng.song.midiMaps.push_back(midi.maps[i]); midi.maps.erase(midi.maps.begin() + i); }
                else { midi.maps.push_back(eng.song.midiMaps[i]); eng.song.midiMaps.erase(eng.song.midiMaps.begin() + i); }
                saveMidi();
                return;
            }
        }
        return;
    }

    if (midiTab == 0) {
        for (int t = 0; t < NTRACKS; t++) {
            MidiRoute& r = midi.route[t];
            for (int row = 0; row < 2; row++) {
                if (portBox(t, row).contains(x, y)) { openPicker(t, row == 1); return; }
                int& ch = row == 0 ? r.inChannel : r.outChannel;
                int lo = row == 0 ? 0 : 1;
                if (chMinus(t, row).contains(x, y)) { ch = std::max(lo, ch - 1); changed = true; }
                if (chPlus(t, row).contains(x, y)) { ch = std::min(16, ch + 1); changed = true; }
            }
            if (lastBox(t, 1).contains(x, y)) { r.sound = (r.sound + 1) % SOUND_COUNT; changed = true; }
            if (!track(t).isKit()) {
                if (octMinus(t).contains(x, y)) { r.octave = std::max(-3, r.octave - 1); changed = true; }
                if (octPlus(t).contains(x, y)) { r.octave = std::min(3, r.octave + 1); changed = true; }
            }
        }
        if (changed) { saveMidi(); applyMidiRoutes(); }
        return;
    }

    for (int i = 0; i < MidiConfig::NFOOT; i++) {
        if (learnBox(i).contains(x, y)) { learnFoot = learnFoot == i ? -1 : i; selFoot = i; }
        else if (footRow(i).contains(x, y)) selFoot = i;
    }
    MidiConfig::Foot& f = midi.foot[selFoot];
    for (int a = 0; a < FA_COUNT; a++)
        if (actionBox(a).contains(x, y)) { f.action = a; changed = true; }
    if (f.action == FA_SCENE_N) {
        if (B_SC_MINUS.contains(x, y)) { f.scene = std::max(0, f.scene - 1); changed = true; }
        if (B_SC_PLUS.contains(x, y)) { f.scene = std::min(23, f.scene + 1); changed = true; }
    }
    if (B_LATCH.contains(x, y)) { f.latch = !f.latch; changed = true; }
    if (B_FORGET.contains(x, y)) { f = MidiConfig::Foot(); changed = true; }
    if (changed) saveMidi();
}

// ---------------------------------------------------------------- dessin

// Appareils branchés (avec leur activité) et dernier message reçu.
void App::drawDevices(int x, int y, int w) {
    cv.text(x, y, "Appareils branchés", 2, TEXT);
    y += 28;
    if (midiPorts.empty()) { cv.text(x, y + 8, "Aucun appareil MIDI", 2, DIM); y += 40; }
    for (int i = 0; i < (int)midiPorts.size() && i < 10; i++) {
        Box r{x, y, w, 38};
        cv.fill(r, PANEL);
        cv.disc(r.x + 14, r.y + r.h / 2, 6, mix(0x1E3A36, GREEN, midiPorts[i].flash));
        cv.text(r.x + 28, r.y + 6, fit(midiPorts[i].name, (w - 40) / 12), 2, TEXT);
        std::string dir = midiPorts[i].in && midiPorts[i].out ? "entrée · sortie" : midiPorts[i].in ? "entrée" : "sortie";
        cv.text(r.x + 28, r.y + 26, dir, 1, DIM);
        y += 42;
    }
    y += 10;
    cv.text(x, y, "Dernier message reçu", 2, DIM);
    Box lm{x, y + 24, w, 48};
    cv.fill(lm, PANEL);
    size_t nl = lastMidi.find('\n');
    cv.text(lm.x + 8, lm.y + 8, lastMidi.empty() ? "—" : fit(lastMidi.substr(0, nl), (w - 16) / 12), 2, TEXT);
    if (nl != std::string::npos) cv.text(lm.x + 8, lm.y + 32, fit(lastMidi.substr(nl + 1), (w - 16) / 6), 1, DIM);
}

void App::drawMidi() {
    button3d(cv, TAB_TRACKS, "Pistes", midiTab == 0, MIDI_COLOR);
    button3d(cv, TAB_FOOT, "Footswitchs", midiTab == 1, MIDI_COLOR);
    button3d(cv, TAB_MAPS, "Attributions", midiTab == 2, MIDI_COLOR);
    button3d(cv, B_LEARN, "Apprendre MIDI", learnMode, 0x4FC3F7);

    if (midiTab == 2) {
        std::vector<const MidiMap*> all; std::vector<bool> glob;
        for (auto& m : eng.song.midiMaps) { all.push_back(&m); glob.push_back(false); }
        for (auto& m : midi.maps) { all.push_back(&m); glob.push_back(true); }
        if (all.empty()) {
            cv.text(30, 150, "Aucune attribution pour l'instant.", 3, TEXT);
            cv.text(30, 210, "1. Touche « Apprendre MIDI » : les commandes s'encadrent en bleu.", 2, DIM);
            cv.text(30, 240, "2. Touche une commande (potentiomètre, réglage, mute, clip, scène, Play…).", 2, DIM);
            cv.text(30, 270, "3. Bouge un potentiomètre ou tape une touche / une pédale de ton appareil.", 2, DIM);
            cv.text(30, 300, "Elles sont gardées dans le projet (ou pour tous les projets, au choix ici).", 2, DIM);
            return;
        }
        int pages = std::max(1, ((int)all.size() + MAP_ROWS - 1) / MAP_ROWS);
        mapPage = std::min(mapPage, pages - 1);
        for (int r = 0; r < MAP_ROWS; r++) {
            int k = mapPage * MAP_ROWS + r;
            if (k >= (int)all.size()) break;
            const MidiMap& m = *all[k];
            Box row = mapRow(r);
            cv.fill(row, PANEL);
            cv.fill(row.x, row.y, 6, row.h, MIDI_COLOR);
            cv.text(row.x + 18, row.y + 15, describeMsg(m.kind, m.channel, m.number), 2, MIDI_COLOR);
            cv.textFit({row.x + 290, row.y + 2, 560, row.h - 4}, m.label, 2, TEXT);
            button3d(cv, mapGlobal(r), glob[k] ? "Tous les projets" : "Ce projet", glob[k], 0xE8C547);
            button3d(cv, mapRemove(r), "Retirer", false);
        }
        if (pages > 1) {
            button3d(cv, MAP_PREV, "◀", false); button3d(cv, MAP_NEXT, "▶", false);
            cv.textCentered({180, 700, 920, 50}, std::to_string(mapPage + 1) + " / " + std::to_string(pages), 2, DIM);
        }
        return;
    }

    if (midiTab == 0) {
        cv.text(872, 70, "D'où viennent les notes de chaque", 2, DIM);
        cv.text(872, 90, "piste, et où elle les envoie.", 2, DIM);
        for (int t = 0; t < NTRACKS; t++) {
            const Track& tr = track(t);
            const MidiRoute& r = midi.route[t];
            Box c = card(t);
            cv.fill(c, PANEL);
            cv.fill(c.x, c.y, 8, c.h, tr.color);
            cv.text(c.x + 20, c.y + 12, tr.name, 3, TEXT);
            for (int row = 0; row < 2; row++) {
                bool out = row == 1;
                const std::string& name = out ? r.out : r.in;
                bool present = name.empty() || name == "*";
                for (auto& p : midiPorts) if (p.name == name && (out ? p.out : p.in)) present = true;
                cv.text(c.x + 20, c.y + 62 + row * 56, out ? "Sortie" : "Entrée", 2, DIM);
                Box pb = portBox(t, row);
                cv.focusable(pb);
                cv.fill(pb, PANEL2); cv.frame(pb, LINE);
                std::string label = portLabel(name, out) + (present ? "" : " (débranché)");
                cv.text(pb.x + 12, pb.y + 16, fit(label, 24), 2, present ? (name.empty() ? DIM : TEXT) : 0xE8C547);
                cv.text(pb.x + pb.w - 22, pb.y + 16, "▶", 2, DIM);
                int ch = out ? r.outChannel : r.inChannel;
                button3d(cv, chMinus(t, row), "-", false);
                cv.fill(chValue(t, row), PANEL2);
                cv.textCentered({chValue(t, row).x, chValue(t, row).y + 4, chValue(t, row).w, 20}, "canal", 1, DIM);
                cv.textCentered({chValue(t, row).x, chValue(t, row).y + 20, chValue(t, row).w, 24},
                                ch == 0 ? "tous" : std::to_string(ch), 2, TEXT);
                button3d(cv, chPlus(t, row), "+", false);
            }
            // Ligne 1, à droite : octave (pistes mélodiques) ; ligne 2 : où sort le son
            if (tr.isKit()) {
                Box b = lastBox(t, 0);
                cv.text(b.x + 4, b.y + 6, "notes General MIDI", 1, DIM);
                cv.text(b.x + 4, b.y + 22, "(kick 36, snare 38…)", 1, DIM);
            } else {
                Box b = lastBox(t, 0);
                button3d(cv, octMinus(t), "-", false);
                cv.fill(b.x + 50, b.y, b.w - 100, b.h, PANEL2);
                std::string o = r.octave == 0 ? "0" : (r.octave > 0 ? "+" : "") + std::to_string(r.octave);
                cv.textCentered({b.x + 50, b.y + 4, b.w - 100, 20}, "octave", 1, DIM);
                cv.textCentered({b.x + 50, b.y + 20, b.w - 100, 24}, o, 2, TEXT);
                button3d(cv, octPlus(t), "+", false);
            }
            button3d(cv, lastBox(t, 1), soundOutName(r.sound), r.sound != SOUND_INTERNAL, MIDI_COLOR);
        }
        drawDevices(DEV_X, 120, DEV_W);
    } else {
        cv.text(872, 70, "Tous les appareils branchés", 2, DIM);
        cv.text(872, 90, "sont écoutés.", 2, DIM);
        bool blink = std::fmod(time, 0.6f) < 0.3f;
        for (int i = 0; i < MidiConfig::NFOOT; i++) {
            const MidiConfig::Foot& f = midi.foot[i];
            Box r = footRow(i);
            cv.focusable({r.x, r.y, r.w - 130, r.h});
            cv.fill(r, mix(i == selFoot ? 0x2F3B3A : PANEL, MIDI_COLOR, footFlash[i] * 0.6f));
            if (i == selFoot) cv.frame(r, MIDI_COLOR, 2);
            cv.text(r.x + 12, r.y + 14, std::to_string(i + 1), 2, MIDI_COLOR);
            std::string msg = learnFoot == i ? "Appuie sur le footswitch…" : describeMsg(f.kind, f.channel, f.number);
            cv.text(r.x + 44, r.y + 14, msg, 2, learnFoot == i ? MIDI_COLOR : (f.kind ? TEXT : DIM));
            if (learnFoot != i) cv.text(r.x + 290, r.y + 14, f.action == FA_SCENE_N ? "Scène " + std::to_string(f.scene + 1) : footActionName(f.action), 2, f.action ? TEXT : DIM);
            button3d(cv, learnBox(i), "Apprendre", learnFoot == i && blink, MIDI_COLOR);
        }
        const MidiConfig::Foot& f = midi.foot[selFoot];
        cv.text(FS_X, ACT_Y - 26, "Action du footswitch " + std::to_string(selFoot + 1), 2, TEXT);
        for (int a = 0; a < FA_COUNT; a++)
            button3d(cv, actionBox(a), a == FA_SCENE_N && f.action == a ? "Scène " + std::to_string(f.scene + 1) : footActionName(a), f.action == a, MIDI_COLOR);
        if (f.action == FA_SCENE_N) {
            button3d(cv, B_SC_MINUS, "-", false);
            button3d(cv, B_SC_PLUS, "+", false);
        }
        button3d(cv, B_LATCH, f.latch ? "À bascule" : "Momentané", f.latch, 0xE8C547);
        button3d(cv, B_FORGET, "Oublier", false);
        cv.text(FS_X, 752, "Momentané : agit à l'appui. À bascule : à chaque", 2, DIM);
        cv.text(FS_X, 774, "changement (pédales qui restent enfoncées).", 2, DIM);
        drawDevices(DEV_X - 260, 120, DEV_W + 260);
    }

    if (pickTrack >= 0) {   // choix d'un appareil
        cv.dim(0, 52, W, H - 52, 0.4f);
        cv.focusOnly();
        int h = 60 + (int)pickOptions.size() * PICK_ROW + 10;
        Box p{PICK_X, PICK_Y, PICK_W, h};
        cv.fill(p, 0x1E1E1E); cv.frame(p, track(pickTrack).color, 2);
        cv.text(p.x + 20, p.y + 20, (pickOut ? "Sortie de " : "Entrée de ") + track(pickTrack).name, 3, TEXT);
        const std::string& cur = pickOut ? midi.route[pickTrack].out : midi.route[pickTrack].in;
        for (size_t i = 0; i < pickOptions.size(); i++) {
            Box r{p.x + 10, p.y + 60 + (int)i * PICK_ROW, p.w - 20, PICK_ROW - 6};
            bool sel = pickOptions[i] == cur;
            cv.focusable(r);
            cv.fill(r, sel ? 0x2F3B3A : PANEL2);
            if (sel) cv.fill(r.x, r.y, 6, r.h, MIDI_COLOR);
            bool present = pickOptions[i].empty() || pickOptions[i] == "*";
            for (auto& pt : midiPorts) if (pt.name == pickOptions[i]) present = true;
            cv.text(r.x + 20, r.y + r.h / 2 - 10, portLabel(pickOptions[i], pickOut) + (present ? "" : " (débranché)"), 3,
                    present ? TEXT : DIM);
        }
    }
}

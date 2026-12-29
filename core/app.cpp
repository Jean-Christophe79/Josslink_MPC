#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

// Couleurs
const uint32_t BG = 0x141414, PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A;
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, RED = 0xE04848, GREEN = 0x5BD16A;

// Mise en page (écran 1280×800)
const int TOP_H = 52;

const Box R_PROJ{6, 6, 128, 40};
const Box R_PLAY{140, 6, 44, 40}, R_STOP{188, 6, 44, 40}, R_REC{236, 6, 44, 40};
// Tempo : grosses touches − / + sur toute la hauteur de la barre (pour les doigts).
const Box R_BPM_MINUS{288, 2, 66, 48}, R_BPM_VAL{357, 2, 112, 48}, R_BPM_PLUS{472, 2, 66, 48};
const Box R_METRO{546, 6, 98, 40};
const Box R_SIG{650, 2, 136, 48};   // position et signature rythmique
const Box R_TAB_SESSION{790, 6, 150, 40}, R_TAB_ARR{944, 6, 170, 40}, R_TAB_MENU{1118, 6, 152, 40};

bool isBlack(int pitch) { int n = pitch % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }

void button3d(Canvas& cv, const Box& r, const std::string& label, bool on, uint32_t onColor = 0xE8E8E8) {
    cv.focusable(r);
    cv.fill(r, on ? onColor : PANEL2);
    cv.frame(r, on ? onColor : LINE);
    cv.textCentered(r, label, 2, on ? DARK : TEXT);
}

}  // namespace

App::App(Engine& e, std::string dir) : eng(e), cv(W, H), dataDir(std::move(dir)) {
    for (int& p : sweepPos) p = -1;
    if (!dataDir.empty()) {
        samplesDir = dataDir + "/Samples";
        loadSampleMoves(samplesDir);
        midiCfgPath = dataDir + "/midi.cfg";
        midi.load(midiCfgPath);
    }
    scanLibrary();
    loadSettings();
    loadMaster();
    initProjects();
    applyMidiRoutes();
}

// ---------------------------------------------------------------- utilitaires

Clip& App::ensureClip(int t, int s) {
    Clip& c = track(t).clips[s];
    if (!c.exists) {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        c.exists = true; c.len = eng.song.barTicks(); c.notes.clear(); c.transpose = 0;
        c.name = "Clip " + std::to_string(s + 1);
    }
    return c;
}

int App::padPitch(int t, int pad) const {
    return track(t).isKit() ? padBank[t] * DrumKit::BANK + pad : track(t).viewBase + pad;
}

void App::audition(int t, int pitch, int vel, float seconds) {
    eng.liveNoteOn(t, pitch, vel);
    if (!track(t).isKit()) auditions.push_back({t, pitch, seconds});
}

// Index -1 = volume de la piste, 0.. = paramètre de l'instrument,
// 1000 + n = niveau du son n (batterie, percussions), de -20 à +6 dB ramené à 0..1,
// 2000 + k = réglage k du son sélectionné (selSound) d'une batterie.
float App::paramValue(int idx) const {
    if (idx <= VOL_IDX && idx > VOL_IDX - NTRACKS) return track(VOL_IDX - idx).volume;
    if (idx >= MASTER_IDX) return curBus().params[idx - MASTER_IDX].value;
    const Track& tr = track(selTrack);
    const auto* dk = dynamic_cast<const DrumKit*>(tr.inst.get());
    if (idx >= 2000) return dk ? dk->soundParam[selSound[selTrack]][idx - 2000] : 0.f;
    if (idx >= SAT_IDX) return dk ? dk->soundSat[idx - SAT_IDX] : 0.f;
    if (idx >= 1000) return dk ? (dk->levelDb[idx - 1000] - DrumKit::LEVEL_MIN_DB) / (float)(DrumKit::LEVEL_MAX_DB - DrumKit::LEVEL_MIN_DB) : 0.f;
    return idx < 0 ? tr.volume : tr.inst->params[idx].value;
}

void App::setParamValue(int idx, float v) {
    if (idx <= VOL_IDX && idx > VOL_IDX - NTRACKS) { track(VOL_IDX - idx).volume = dsp::clampf(v, 0.f, 1.f); return; }
    if (idx >= MASTER_IDX) {
        int k = idx - MASTER_IDX;
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto& p = curBus().params;
        float nv = p[k].isChoice() ? v : dsp::clampf(v, 0.f, 1.f);
        p[k].value = nv;
        // Comme un vrai bus : toucher un réglage alors que le master est coupé l'active.
        if (k != MasterBus::ON && p[MasterBus::ON].index() == 0) { p[MasterBus::ON].value = 1.f; say(busDrums ? "Drum Buss activé" : "Master activé", 1.2f); }
        return;
    }
    Track& tr = track(selTrack);
    auto* dk = dynamic_cast<DrumKit*>(tr.inst.get());
    if (idx >= 2000) { if (dk) dk->soundParam[selSound[selTrack]][idx - 2000] = dsp::clampf(v, 0.f, 1.f); return; }
    if (idx >= SAT_IDX) { if (dk) dk->soundSat[idx - SAT_IDX] = dsp::clampf(v, 0.f, 1.f); return; }
    if (idx >= 1000) {
        if (dk) dk->levelDb[idx - 1000] = (int)std::lround(DrumKit::LEVEL_MIN_DB + dsp::clampf(v, 0.f, 1.f) * (DrumKit::LEVEL_MAX_DB - DrumKit::LEVEL_MIN_DB));
        return;
    }
    if (idx < 0) tr.volume = dsp::clampf(v, 0.f, 1.f);
    else if (idx < (int)tr.inst->params.size()) {
        bool changed = tr.inst->params[idx].value != v;
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        tr.inst->params[idx].value = v;
        if (changed) tr.inst->paramChanged(idx);
    }
}

std::string App::paramName(int idx) const {
    if (idx >= MASTER_IDX) return curBus().params[idx - MASTER_IDX].name;
    const Track& tr = track(selTrack);
    const auto* dk = dynamic_cast<const DrumKit*>(tr.inst.get());
    if (idx >= 2000) return dk ? dk->soundParamName(selSound[selTrack], idx - 2000) : "";
    if (idx >= SAT_IDX) return "Saturation";
    if (idx >= 1000) return "Niveau";
    return idx < 0 ? "Volume" : tr.inst->paramLabel(idx);
}

std::string App::paramText(int idx) const {
    float v = paramValue(idx);
    if (idx >= MASTER_IDX) {
        std::string t = MasterBus::valueText(idx - MASTER_IDX, v);
        return t.empty() ? std::to_string((int)std::lround(v * 100)) : t;
    }
    if (idx >= 1000 && idx < SAT_IDX) {   // niveau en dB
        int db = (int)std::lround(DrumKit::LEVEL_MIN_DB + v * (DrumKit::LEVEL_MAX_DB - DrumKit::LEVEL_MIN_DB));
        return (db > 0 ? "+" : "") + std::to_string(db);
    }
    if (idx >= 0 && idx < 1000) {
        std::string t = track(selTrack).inst->valueText(idx);
        if (!t.empty()) return t;
    }
    return std::to_string((int)std::lround(v * 100));
}

bool App::paramIsChoice(int idx) const {
    if (idx >= MASTER_IDX) return curBus().params[idx - MASTER_IDX].isChoice();
    return idx >= 0 && idx < 1000 && track(selTrack).inst->params[idx].isChoice();
}

// ---------------------------------------------------------------- entrées

void App::touchDown(int x, int y) {
    if (startChoice) { touchStartChoice(x, y); return; }
    if (booting()) { skipBoot(); return; }
    if (gameTouch(x, y, 0)) return;
    if (concert && dlg.kind == Dialog::NONE) { touchConcert(x, y); return; }
    if (touchDialog(x, y)) return;
    if (learnMode && touchLearn(x, y)) return;
    if (y < TOP_H) { slGrid = false; touchTop(x, y); return; }
    if (slGrid) { if (slActive) touchSetlistGrid(x, y); else slGrid = false; return; }
    if (touchKnobs(x, y)) return;
    switch (view) {
        case V_SESSION: touchSession(x, y); break;
        case V_SAMPLER: touchSampler(x, y); break;
        case V_MIDI: touchMidi(x, y); break;
        case V_EDIT: touchEditor(x, y); break;
        case V_INST: touchInst(x, y); break;
        case V_PROJ: touchProjects(x, y); break;
        case V_MENU: touchMenu(x, y); break;
        case V_ARR: touchArrangement(x, y); break;
        case V_MASTER: touchMaster(x, y); break;
        case V_OUTS: touchOuts(x, y); break;
        case V_KIT: touchKit(x, y); break;
        case V_SMP: touchSamples(x, y); break;
        case V_DSET: touchDrumSet(x, y); break;
        default: break;
    }
}

void App::touchMove(int x, int y) {
    if (gameTouch(x, y, 1)) return;
    if (drag == D_BPM) {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        eng.song.bpm = std::round(dsp::clampf(dragBpm0 + (dragY0 - y) * 0.25f, 40.f, 250.f));
    } else if (drag == D_MARKER) {
        moveMarker(x);
    } else if (drag == D_KNOB) {
        moveKnob(y);
    } else if (drag == D_CLIP || drag == D_SCENES) {
        moveSession(x, y);
    } else if (drag == D_ARR) {
        moveArrangement(x, y);
    } else if (drag == D_SETLIST) {
        moveSetSection(x, y);
    } else if (drag == D_MENUVOL) {
        moveMenuVol(x);
    } else if (drag == D_EDIT) {
        moveEditor(x, y);
    } else if (drag == D_PARAM) {
        for (auto& row : (view == V_MASTER ? layoutMaster() : layoutParams()))
            if (row.index == dragParam)
                setParamValue(dragParam, dsp::clampf((float)(x - row.bar.x) / row.bar.w, 0.f, 1.f));
    }
}

void App::bpmStep(float d) {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    eng.song.bpm = dsp::clampf(std::round(eng.song.bpm) + d, 40.f, 250.f);
}

// − / + tenus : après 0,4 s, +1 toutes les 0,1 s ; après 1,5 s, toutes les 0,04 s ; après 3 s, de 5 en 5.
void App::updateBpmHold() {
    if (drag != D_BPM_HOLD || time < bpmNext) return;
    float held = time - bpmHoldT0;
    float step = held > 3.f ? 5.f : 1.f;
    if (step > 1.f) {   // de 5 en 5 : on se cale d'abord sur un multiple de 5
        float b = std::round(eng.song.bpm);
        float target = bpmDir > 0 ? std::floor(b / 5.f) * 5.f + 5.f : std::ceil(b / 5.f) * 5.f - 5.f;
        bpmStep(target - b);
    } else bpmStep((float)bpmDir);
    bpmNext = time + (held > 1.5f ? (held > 3.f ? 0.12f : 0.04f) : 0.1f);
}

void App::touchUp(int x, int y) {
    if (gameTouch(x, y, 2)) { drag = D_NONE; return; }
    if (drag == D_EDIT) releaseEditor(x, y);
    if (drag == D_ARR) releaseArrangement(x, y);
    if (drag == D_SCENES) releaseScenes();
    if (drag == D_CLIP) releaseClip();
    if (drag == D_SETLIST) releaseSetSection();
    drag = D_NONE; dragMarker = 0;
}

void App::touchTop(int x, int y) {
    menuOpen = false;
    if (R_PROJ.contains(x, y)) { enterMenu(SEC_SONGS); return; }
    if (R_PLAY.contains(x, y)) button(eng.isPlaying() ? Btn::STOP : Btn::PLAY);
    else if (R_STOP.contains(x, y)) button(Btn::STOP);
    else if (R_REC.contains(x, y)) button(Btn::REC);
    else if (R_BPM_MINUS.contains(x, y) || R_BPM_PLUS.contains(x, y)) {
        // Un toucher : ±1. Tenu : le tempo défile, de plus en plus vite.
        bpmDir = R_BPM_PLUS.contains(x, y) ? 1 : -1;
        bpmStep((float)bpmDir);
        drag = D_BPM_HOLD; bpmHoldT0 = time; bpmNext = time + 0.4f;
    } else if (R_BPM_VAL.contains(x, y)) {
        if (time - bpmLastTap < 0.4f) {   // double toucher : taper le tempo au pavé numérique
            bpmLastTap = -10.f;
            askNumber("Tempo (40 à 250 BPM)", std::to_string((int)std::lround(eng.song.bpm)), [this](const std::string& s) {
                int v = std::atoi(s.c_str());
                if (v < 40 || v > 250) { say("Tempo entre 40 et 250 BPM"); return; }
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                eng.song.bpm = (float)v;
            });
            return;
        }
        bpmLastTap = time;
        drag = D_BPM; dragY0 = y; dragBpm0 = eng.song.bpm;   // glisser vers le haut / le bas
    } else if (R_METRO.contains(x, y)) button(Btn::METRO);
    else if (R_SIG.contains(x, y)) chooseSignature();
    else if (R_TAB_SESSION.contains(x, y)) view = V_SESSION;
    else if (R_TAB_ARR.contains(x, y)) view = V_ARR;
    else if (R_TAB_MENU.contains(x, y)) { if (!inNav() || view == V_PROJ) enterMenu(inNav() ? SEC_SET : menuSec); }
}

void App::padBankButton(int bank) {
    if (bank < 0 || bank > 3 || game) return;
    if (dsetMode()) {
        if (bank > 1) say("Un DrumSet a 32 pads : banques A et B", 1.5f);
        else dsSelect(bank * DrumKit::BANK + dsSel % DrumKit::BANK);
        return;
    }
    const Track& tr = track(selTrack);
    if (!tr.isKit()) { say("Banques de pads : pour Drums et Percus"); return; }
    for (int p = 0; p < 16; p++) if (held[p].on) padUp(p);   // un pad tenu ne reste pas coincé
    padBank[selTrack] = bank;
    selSound[selTrack] = bank * DrumKit::BANK + selSound[selTrack] % DrumKit::BANK;
    const auto* dk = dynamic_cast<const DrumKit*>(tr.inst.get());
    int n = 0;
    if (dk) for (int i = bank * DrumKit::BANK; i < (bank + 1) * DrumKit::BANK; i++) n += !dk->empty(i);
    say(std::string("Banque ") + char('A' + bank) + (n ? " · " + std::to_string(n) + " son" + (n > 1 ? "s" : "") : " · vide"), 1.2f);
}

void App::padDown(int pad, int vel) {
    if (pad < 0 || pad > 15) return;
    if (booting()) { skipBoot(); return; }
    if (game) { gamePad(pad, true); return; }
    if (dsetMode()) { dsPadDown(pad, vel); return; }
    if (levels16 && levelsTrack != selTrack) levels16 = false;
    int pitch = levels16 ? levelsPitch : padPitch(selTrack, pad);
    if (levels16) vel = 8 + pad * 119 / 15;                     // pad 1 : très doux … pad 16 : à fond
    else if (fullLevel == 1) vel = 127;
    else if (fullLevel == 2) vel = 64;
    if (eraseHeld) {   // ERASE + pad : on n'entend rien, les coups de ce son s'effacent
        padFlash[pad] = 1.f;
        held[pad] = Held(); held[pad].on = true; held[pad].erase = true; held[pad].track = selTrack; held[pad].pitch = pitch;
        eraseSound(pitch);
        return;
    }
    if (levels16) {
        padFlash[pad] = 1.f;
        noteStart(held[pad], selTrack, pitch, vel);
        held[pad].vel = vel;
        return;
    }
    if (view == V_SAMPLER && (assignNext || removeMode) && track(selTrack).isKit()) {
        assignToPad(selTrack, pad);
        assignNext = false;
    }
    padFlash[pad] = 1.f;
    if (track(selTrack).isKit()) selSound[selTrack] = padPitch(selTrack, pad);
    int note = padPitch(selTrack, pad);
    // Basse : un pad joué pendant qu'un autre est tenu glisse vers sa note (sauf Note Repeat, qui rejoue chaque coup).
    bool legato = track(selTrack).type == T_BASS && bassPress(note) && !repeatOn();
    noteStart(held[pad], selTrack, note, vel, legato);
    held[pad].vel = vel;
}

// Joue une note (pad ou clavier MIDI) et l'enregistre dans le clip de la scène sélectionnée
// si l'enregistrement est actif. legato : basse jouée liée (glisse, et pose un slide).
void App::noteStart(Held& h, int t, int pitch, int vel, bool legato) {
    if (legato) eng.liveGlide(t, pitch); else eng.liveNoteOn(t, pitch, vel);
    h = Held(); h.on = true; h.track = t; h.scene = selScene; h.pitch = pitch; h.vel = vel;
    lastPitch[t] = pitch;

    if (!(recording && eng.isPlaying())) return;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    Clip& c = ensureClip(t, selScene);
    if (eng.playingClip(t) != selScene) { eng.launchClip(t, selScene); return; }
    int pos = eng.clipPos(t);
    if (pos < 0) return;
    int g = c.grid;   // la grille du clip (binaire ou ternaire)
    int q = ((pos + g / 2) / g) * g;
    bool ahead = q > pos;
    q %= c.len;
    Track& tr = track(t);
    if (tr.isKit()) {
        for (auto& n : c.notes)
            if (n.tick == q && n.pitch == pitch) { n.vel = vel; n.skipOnce = ahead; recAt[t] = time; return; }
    } else if (tr.type == T_BASS) {
        c.notes.erase(std::remove_if(c.notes.begin(), c.notes.end(), [&](const Note& n) { return n.tick == q; }), c.notes.end());
    }
    if (legato && tr.type == T_BASS && !c.notes.empty()) {
        // La note d'avant (la plus proche avant q, en bouclant) glisse vers celle-ci.
        Note* prev = nullptr; int best = 1 << 30;
        for (auto& o : c.notes) {
            int d = ((q - o.tick) % c.len + c.len) % c.len;
            if (d > 0 && d < best) { best = d; prev = &o; }
        }
        if (prev) prev->slide = true;
    }
    Note n; n.tick = q; n.len = tr.type == T_BASS ? 14 : g; n.pitch = pitch - c.transpose;   // clip transposé : rejouée comme on vient de l'entendre
    n.vel = vel; n.skipOnce = ahead;
    c.notes.push_back(n);
    recAt[t] = time;
    if (tr.type == T_BASS) bassFit(c, (int)c.notes.size() - 1);
    recTicks[t].push_back({q, pitch, eng.currentTick()});   // OVERDUB éteint : cette note n'est pas effacée par ce passage
    if (!tr.isKit()) { h.rec = true; h.startPos = q; h.startTick = eng.currentTick(); }
}

void App::padUp(int pad) {
    if (pad < 0 || pad > 15) return;
    if (game) gamePad(pad, false);
    Held& h = held[pad];
    if (h.on && !h.erase && track(h.track).type == T_BASS) bassRelease(h);
    else noteEnd(h);
}

void App::noteEnd(Held& h, bool silence) {
    if (!h.on) return;
    if (h.erase) { h = Held(); return; }
    if (silence) eng.liveNoteOff(h.track, h.pitch);
    if (h.rec) {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        Clip& c = track(h.track).clips[h.scene];
        int64_t dur = eng.currentTick() - h.startTick;
        int g = c.grid;
        int len = (int)((dur + g / 2) / g) * g;
        len = std::max(g, std::min(len, c.len));
        if (track(h.track).type == T_BASS && len == g) len = 14;
        bool bass = track(h.track).type == T_BASS;
        for (auto& n : c.notes) if (n.tick == h.startPos && c.heard(n) == h.pitch) { n.len = len; if (bass) n.len = bassLen(c, n); }
    }
    h = Held();
}

void App::button(Btn b) {
    if (startChoice && b == Btn::MENU) { pickStart(true); return; }
    if (booting()) { skipBoot(); return; }
    if (game) { gameButton(b); return; }
    if (concert && (b == Btn::MAIN || b == Btn::MENU)) { concert = false; return; }   // écran concert : retour
    if (b == Btn::TAP && shift) {                             // l'écran concert, avec ou sans setlist ; encore une fois : retour
        concert = !concert;
        slGrid = false; menuOpen = false;
        if (view != V_ARR) view = V_SESSION;
        return;
    }
    switch (b) {
        case Btn::PLAY: {
            if (eng.isPlaying()) break;
            if (eng.isPaused()) { eng.resume(); break; }   // après STOP : reprend là où on s'était arrêté
            if (view == V_ARR && !eng.song.arrangement.empty()) { playSongFrom(arrFrom); break; }
            bool any = false;
            for (int t = 0; t < NTRACKS; t++) any = any || eng.playingClip(t) >= 0 || eng.queuedClip(t) >= 0;
            if (!any) {
                if (recording) ensureClip(selTrack, selScene);
                eng.launchScene(selScene);
            }
            eng.play();
            break;
        }
        case Btn::STOP:   // 1er appui : arrêt sur place ; 2e : retour au début (et les clips s'arrêtent)
            if (eng.isPlaying()) eng.pause(); else eng.stop();
            break;
        case Btn::REC:
            recording = !recording;
            if (recording && view != V_SESSION && view != V_ARR && view != V_EDIT) say("REC : " + recTarget(), 2.f);   // pas de bandeau ici
            break;
        case Btn::VIEW:   // Session ↔ Arrangement
            view = view == V_ARR ? V_SESSION : V_ARR;
            break;
        case Btn::MENU:   // SHIFT : BROWSE (la bibliothèque)
            if (shift) { menuOpen = false; enterMenu(SEC_SONGS); break; }
            toggleMenu(); break;
        case Btn::TAP: footAction(FA_TAP); break;   // tap tempo
        case Btn::UNDO:   // dans le sampleur : le sample, pas le morceau
            if (view == V_SAMPLER && editSample) { undoEdit(shift); break; }
            if (dsetMode()) { dsUndoStep(shift); break; }
            if (shift) redo(); else undo();
            break;
        case Btn::SHIFT: break;   // tenu : voir setShift
        case Btn::MAIN:   // SHIFT : TRACK (réglages de la piste choisie) ; sinon retour à la vue principale où l'on était ; déjà dessus : Session ↔ Arrangement
            menuOpen = false; dlg = Dialog(); pickTrack = -1; learnFoot = -1; slGrid = false;
            if (shift) { instReturn = view == V_EDIT ? V_EDIT : mainView; view = V_INST; break; }
            if (view == V_SESSION || view == V_ARR) view = view == V_ARR ? V_SESSION : V_ARR;
            else view = mainView;
            break;
        case Btn::COPY: copyButton(); break;
        case Btn::PLAY_START:   // depuis le début : le morceau (Arrangement) ou les clips en cours repris au départ
            if ((view == V_ARR || eng.songMode()) && !eng.song.arrangement.empty()) {
                if (eng.isPlaying()) eng.stop();
                playSongFrom(0);
                break;
            }
            if (eng.isPlaying()) eng.stop();   // garde les clips en lecture
            eng.forgetPause();
            button(Btn::PLAY);
            break;
        case Btn::OVERDUB:
            overdub = !overdub;
            say(overdub ? "OVERDUB : les notes jouées s'ajoutent" : "Remplacement : l'enregistrement efface ce qui est sous la tête", 2.f);
            break;
        case Btn::NOTE_REPEAT:
            if (shift) { repeatLatch = !repeatLatch; repeatHeld = false; say(repeatLatch ? "Note Repeat bloqué (LATCH)" : "Note Repeat libéré", 1.2f); }
            else { repeatHeld = true; repeatLatch = false; }
            repeatIdx = -1;
            break;
        case Btn::FULL_LEVEL: {
            int want = shift ? 2 : 1;
            fullLevel = fullLevel == want ? 0 : want;
            say(fullLevel == 0 ? "Force de frappe normale" : fullLevel == 1 ? "FULL LEVEL : pads à fond" : "HALF LEVEL : pads à mi-force", 1.5f);
            break;
        }
        case Btn::LEVELS16:
            if (levels16) { levels16 = false; say("16 LEVELS arrêté", 1.2f); break; }
            levels16 = true; levelsTrack = selTrack;
            levelsPitch = track(selTrack).isKit() ? selSound[selTrack] : lastPitch[selTrack];
            say("16 LEVELS : " + (track(selTrack).isKit() ? std::string(track(selTrack).inst->soundName(levelsPitch)) : "note " + std::to_string(levelsPitch))
                + ", du plus doux (pad 1) au plus fort (pad 16)", 2.5f);
            break;
        case Btn::ERASE:
            eraseHeld = true;
            say("ERASE : touche un pad pour effacer ses coups", 1.5f);
            break;
        case Btn::MINUS: if (repeatOn()) { repeatRate = std::max(0, repeatRate - 1); repeatRateSay(); } else if (view == V_ARR) arrZoomStep(-1); else knobPageStep(-1); break;
        case Btn::PLUS: if (repeatOn()) { repeatRate = std::min(5, repeatRate + 1); repeatRateSay(); } else if (view == V_ARR) arrZoomStep(1); else knobPageStep(1); break;
        case Btn::METRO: eng.metronome = !eng.metronome; break;
        case Btn::LAUNCH: {
            Clip& c = track(selTrack).clips[selScene];
            if (c.exists) { eng.launchClip(selTrack, selScene); if (!eng.isPlaying()) eng.play(); }
            else eng.stopClip(selTrack);
            break;
        }
        case Btn::TRACK_PREV: selTrack = std::max(0, selTrack - 1); break;
        case Btn::TRACK_NEXT: selTrack = std::min(NTRACKS - 1, selTrack + 1); break;
        case Btn::SCENE_PREV: if (shift && slActive) { songStep(-1); break; } selScene = std::max(0, selScene - 1); break;
        case Btn::SCENE_NEXT: if (shift && slActive) { songStep(1); break; } selScene = std::min(eng.song.scenes - 1, selScene + 1); break;
        case Btn::OCT_DOWN:
        case Btn::OCT_UP: {
            Track& tr = track(selTrack);
            if (tr.isKit()) break;
            int d = b == Btn::OCT_UP ? 12 : -12;
            tr.viewBase = std::max(12, std::min(96, tr.viewBase + d));
            break;
        }
    }
}

// ---------------------------------------------------------------- boucle

void App::update(float dt) {
    time += dt;
    catalog.setBusy(startChoice || booting() || game || eng.isPlaying() || eng.recorder.state() != Recorder::IDLE);
    if (startChoice) { choiceLeft -= dt; if (choiceLeft <= 0.f) pickStart(false); return; }
    updateGame(dt);
    updateSampler(dt);
    updateSamples();
    updateDrumSet();
    updateEditor();
    updateBpmHold();
    updatePadModes();
    updateConcert();
    if (pasteMode != P_NONE && view != pasteView) pasteMode = P_NONE;   // collage abandonné en changeant de vue
    updateProjects();
    updateUndo();
    updateGroup();
    eng.holdChain = recording;   // on n'enregistre pas dans une scène qui s'en va
    if (eng.chainStopped.exchange(false)) say("Fin de l'enchaînement : Stop", 1.5f);
    updateSession();
    updateSetSection();
    updateArrangement();
    for (float& f : knobFlash) f *= std::exp(-dt * 3.f);
    for (auto& p : midiPorts) p.flash *= std::exp(-dt * 6.f);
    for (float& f : footFlash) f *= std::exp(-dt * 4.f);
    float k = std::exp(-dt * 7.f);
    for (float& f : padFlash) f *= k;
    for (int t = 0; t < NTRACKS; t++) {
        if (auto* kit = dynamic_cast<DrumKit*>(track(t).inst.get()))
            for (float& f : kit->flash) f *= k;
        meter[t] = std::max(meter[t] * std::exp(-dt * 4.f), eng.level[t]);
        eng.level[t] = 0.f;
    }
    for (size_t i = 0; i < auditions.size();) {
        auditions[i].left -= dt;
        if (auditions[i].left <= 0.f) {
            eng.liveNoteOff(auditions[i].track, auditions[i].pitch);
            auditions[i] = auditions.back(); auditions.pop_back();
        } else i++;
    }
}

uint32_t App::padColor(int pad) const {
    if (game) return gamePadColor(pad);
    const Track& tr = track(selTrack);
    // Couleurs du logo JossLink par colonne : vert, orange, orange, jaune.
    static const uint32_t COLUMN[4] = {0x70AD47, 0xED7D31, 0xED7D31, 0xFFC000};
    uint32_t c = COLUMN[pad % 4];
    if (dsetMode()) {   // le DrumSet en cours : allumés, les pads qui ont un son
        bool has = dsPads[dsSel / DrumKit::BANK * DrumKit::BANK + pad].smp != nullptr;
        return pad == dsSel % DrumKit::BANK ? mix(0x9A7E20, 0xFFFFFF, padFlash[pad]) : mix(scaleColor(c, has ? 0.35f : 0.05f), 0xFFFFFF, padFlash[pad]);
    }
    if (held[pad].on) return eraseHeld ? 0xFF3030 : 0xFFFFFF;
    float f = padFlash[pad];
    if (levels16 && levelsTrack == selTrack)   // 16 LEVELS : du sombre au clair
        return mix(scaleColor(0x4FC3F7, 0.08f + 0.9f * pad / 15.f), 0xFFFFFF, f * 0.5f);
    if (tr.isKit()) {
        int s = padPitch(selTrack, pad);
        bool empty = false;
        if (auto* kit = dynamic_cast<const DrumKit*>(tr.inst.get())) { f = std::max(f, kit->flash[s]); empty = kit->empty(s); }
        if (empty) return mix(scaleColor(c, 0.06f), c, f * 0.5f);   // banques B à D : pad sans son, presque éteint
        return mix(scaleColor(c, 0.35f), mix(c, 0xFFFFFF, 0.25f), f);
    }
    int pitch = tr.viewBase + pad;
    uint32_t base = isBlack(pitch) ? scaleColor(c, 0.1f) : scaleColor(c, 0.35f);
    if (pitch % 12 == 0) base = scaleColor(c, 0.75f);
    return mix(base, 0xFFFFFF, f);
}

bool App::buttonLit(Btn b) const {
    if (game) return b == Btn::MENU || b == Btn::MAIN || (b == Btn::PLAY && gameRunning());
    switch (b) {
        case Btn::PLAY: return eng.isPlaying();
        case Btn::REC: return recording;
        case Btn::METRO: return eng.metronome;
        case Btn::VIEW: return view == V_ARR;
        case Btn::MENU: return inMenuArea();
        case Btn::MAIN: return view == V_SESSION || view == V_ARR;
        case Btn::UNDO:
            if (view == V_SAMPLER && editSample) return shift ? !smpRedo.empty() : !smpUndo.empty();
            if (dsetMode()) return shift ? !dsRedo.empty() : !dsUndo.empty();
            return shift ? !redoStack.empty() : !undoStack.empty();
        case Btn::SHIFT: return shift;
        case Btn::COPY: return copyLit();
        case Btn::PLAY_START: return false;
        case Btn::OVERDUB: return overdub;
        case Btn::NOTE_REPEAT: return repeatOn();
        case Btn::FULL_LEVEL: return fullLevel != 0;
        case Btn::LEVELS16: return levels16;
        case Btn::ERASE: return eraseHeld;
        case Btn::MINUS: case Btn::PLUS: return view == V_ARR || knobParams().size() > 4;   // plusieurs pages de réglages
        case Btn::TAP: {   // bat la mesure pendant la lecture (temps fort plus long)
            if (!eng.isPlaying()) return false;
            int64_t t = eng.currentTick();
            int beat = eng.song.beatTicks();
            return t % beat < (t % eng.song.barTicks() < beat ? beat / 3 : beat / 6);
        }
        default: return false;
    }
}

// ---------------------------------------------------------------- dessin

void App::render() {
    if (poweringOff) {
        cv.clear(0x000000);
        cv.textCentered({0, 360, W, 80}, "Extinction…", 5, 0xE8E8E8);
        return;
    }
    if (startChoice) { drawStartChoice(); return; }
    if (booting()) { drawBoot(); return; }
    if (view == V_SESSION || view == V_ARR) mainView = view;
    if (game) { cv.focus.clear(); cv.focusModal = false; drawGame(); drawDialog(); return; }
    cv.clear(BG);
    drawTop();
    cv.focus.clear(); cv.focusModal = false;   // la barre du haut a ses boutons physiques
    if (concert) { drawConcert(); drawDialog(); return; }
    switch (view) {
        case V_SESSION: drawSession(); break;
        case V_SAMPLER: drawSampler(); break;
        case V_MIDI: drawMidi(); break;
        case V_EDIT: drawEditor(); break;
        case V_INST: drawInst(); break;
        case V_PROJ: drawProjects(); break;
        case V_MENU: drawMenu(); break;
        case V_MASTER: drawMaster(); break;
        case V_OUTS: drawOuts(); break;
        case V_KIT: drawKit(); break;
        case V_SMP: drawSamples(); break;
        case V_DSET: drawDrumSet(); break;
        default: drawArrangement(); break;
    }
    if (knobsVisible()) drawKnobs();
    if (slGrid && slActive) drawSetlistGrid();
    if (learnMode) { collectSpots(); drawLearn(); }
    drawDialog();
    if (pasteMode != P_NONE && dlg.kind == Dialog::NONE) {   // collage en attente
        static const char* WHAT[] = {"", "une case de clip", "l'endroit du bloc", "un onglet de mesure"};
        std::string s = std::string("Touche ") + WHAT[pasteMode] + " pour coller · COPY : annuler";
        int w = Canvas::textWidth(s, 2) + 40;
        Box b{(CONTENT_W - w) / 2, 742, w, 46};
        bool on = std::fmod(time, 0.8f) < 0.55f;
        cv.fill(b, 0x1E1E1E); cv.frame(b, on ? 0x4FC3F7 : 0x2A6F8A, 3);
        cv.textCentered(b, s, 2, 0xFFFFFF);
    }
    if (time < toastUntil) {   // message bref (« Annulé », « Rétabli »…)
        int w = Canvas::textWidth(toast, 3) + 60;
        Box b{(CONTENT_W - w) / 2, 360, w, 70};
        cv.fill(b, 0x1E1E1E); cv.frame(b, 0xFFD23F, 3);
        cv.textCentered(b, toast, 3, 0xFFFFFF);
    }
    drawFocus();
}

void App::topSpots() {
    learnSpot(R_PLAY, LT_BUTTON, (int)Btn::PLAY, 0, 0, "Lecture / Arrêt");
    learnSpot(R_STOP, LT_BUTTON, (int)Btn::STOP, 0, 0, "Stop");
    learnSpot(R_REC, LT_BUTTON, (int)Btn::REC, 0, 0, "Enregistrement");
    learnSpot(R_METRO, LT_BUTTON, (int)Btn::METRO, 0, 0, "Métronome");
    learnSpot(R_BPM_VAL, LT_BPM, 0, 0, 0, "Tempo (40 à 250)");
}

void App::drawTop() {
    cv.fill(0, 0, W, TOP_H, PANEL);
    cv.hline(0, TOP_H - 1, W, LINE);
    if (recording) cv.fill(0, TOP_H - 3, W, 4, 0xE03A30);
    button3d(cv, R_PROJ, "PROJETS", view == V_PROJ);

    bool playing = eng.isPlaying();
    cv.fill(R_PLAY, playing ? GREEN : PANEL2); cv.frame(R_PLAY, LINE);
    cv.triangleRight(R_PLAY.x + 15, R_PLAY.y + 10, 20, playing ? DARK : TEXT);
    cv.fill(R_STOP, PANEL2); cv.frame(R_STOP, LINE);
    cv.fill(R_STOP.x + 13, R_STOP.y + 11, 18, 18, TEXT);
    bool blink = std::fmod(time, 0.8f) < 0.4f;
    cv.fill(R_REC, recording ? (playing || blink ? RED : PANEL2) : PANEL2); cv.frame(R_REC, LINE);
    cv.disc(R_REC.x + 22, R_REC.y + 20, 9, recording ? DARK : RED);

    auto bigKey = [&](const Box& r, bool plus) {   // − / + dessinés en gros traits
        bool held = drag == D_BPM_HOLD && bpmDir == (plus ? 1 : -1);
        button3d(cv, r, "", held, 0xE8C547);
        uint32_t c = held ? DARK : TEXT;
        int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        cv.fill(cx - 14, cy - 3, 28, 6, c);
        if (plus) cv.fill(cx - 3, cy - 14, 6, 28, c);
    };
    bigKey(R_BPM_MINUS, false);
    bigKey(R_BPM_PLUS, true);
    char bpm[16]; std::snprintf(bpm, sizeof bpm, "%d", (int)std::lround(eng.song.bpm));
    cv.focusable(R_BPM_VAL);
    cv.fill(R_BPM_VAL, 0x161616); cv.frame(R_BPM_VAL, LINE);
    cv.textCentered({R_BPM_VAL.x, R_BPM_VAL.y + 2, R_BPM_VAL.w, 34}, bpm, 4, TEXT);
    cv.textCentered({R_BPM_VAL.x, R_BPM_VAL.y + 35, R_BPM_VAL.w, 12}, "BPM", 1, DIM);
    button3d(cv, R_METRO, "Métro", eng.metronome, 0xE8C547);

    // Position mesure.temps.double-croche, et la signature (toucher = la changer)
    int64_t tk = playing || eng.isPaused() ? eng.currentTick() : 0;   // à l'arrêt sur place : la position reste
    const int bar = eng.song.barTicks(), beat = eng.song.beatTicks();
    char pos[32];
    std::snprintf(pos, sizeof pos, "%d.%d.%d", (int)(tk / bar) + 1, (int)(tk % bar / beat) + 1, (int)(tk % beat / STEP) + 1);
    cv.focusable(R_SIG);
    cv.text(R_SIG.x + 4, 7, pos, 3, playing ? TEXT : eng.isPaused() ? 0xE8C547 : DIM);
    char sig[16]; std::snprintf(sig, sizeof sig, "%d/%d", eng.song.sigNum, eng.song.sigDen);
    cv.text(R_SIG.x + 4, 33, sig, 2, (eng.song.sigNum != 4 || eng.song.sigDen != 4) ? 0xE8C547 : DIM);

    button3d(cv, R_TAB_SESSION, "SESSION", view == V_SESSION || view == V_EDIT || (!dsetMode() && (view == V_INST || view == V_KIT || view == V_SMP) && instReturn != V_MENU)
                                                || (view == V_MASTER && busDrums && busReturn != V_INST));
    button3d(cv, R_TAB_ARR, "ARRANGEMENT", view == V_ARR);
    button3d(cv, R_TAB_MENU, "MENU", (inMenuArea() && view != V_PROJ && !(view == V_MASTER && busDrums && busReturn != V_INST)) || fromMenu());
}


// ---------------------------------------------------------------- signature rythmique

void App::chooseSignature() {
    static const int SIGS[][2] = {{2, 4}, {3, 4}, {4, 4}, {5, 4}, {6, 4}, {7, 4}, {5, 8}, {6, 8}, {7, 8}, {9, 8}, {11, 8}, {12, 8}};
    static const char* const HINT[] = {"2 temps (marche, polka)", "3 temps (valse)", "4 temps (binaire)", "5 temps", "6 temps", "7 temps",
                                       "5 croches", "6 croches, 2 temps pointés (ternaire)", "7 croches", "9 croches, 3 temps pointés",
                                       "11 croches", "12 croches, 4 temps pointés (shuffle, blues lent)"};
    std::vector<std::string> items;
    for (int i = 0; i < 12; i++) {
        bool cur = eng.song.sigNum == SIGS[i][0] && eng.song.sigDen == SIGS[i][1];
        items.push_back(std::string(cur ? "▶ " : "   ") + std::to_string(SIGS[i][0]) + "/" + std::to_string(SIGS[i][1]) + "   " + HINT[i]);
    }
    askList("Signature rythmique du morceau", items, [this](int i) {
        int n = SIGS[i][0], d = SIGS[i][1];
        {
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            eng.song.setSignature(n, d);
        }
        editPage = 0;
        say("Mesure en " + std::to_string(n) + "/" + std::to_string(d) + " : les clips gardent leur nombre de mesures");
    });
}

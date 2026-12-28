// MPCSeq — boutons de jeu : NOTE REPEAT (SHIFT : LATCH), FULL LEVEL (SHIFT : HALF LEVEL), 16 LEVELS, ERASE,
// et OVERDUB éteint (l'enregistrement remplace ce qui est sous la tête de lecture).
#include "app.h"
#include <algorithm>

namespace {
const int REPEAT_RATES[6] = {PPQ, PPQ / 2, PPQ / 3, PPQ / 4, PPQ / 6, PPQ / 8};
const char* const REPEAT_NAMES[6] = {"1/4", "1/8", "1/8 triolet", "1/16", "1/16 triolet", "1/32"};
}

void App::repeatRateSay() { say(std::string("Note Repeat : ") + REPEAT_NAMES[repeatRate] + "  (− / +)", 1.5f); }

void App::buttonUp(Btn b) {
    if (game) gameButtonUp(b);
    if (b == Btn::NOTE_REPEAT) { repeatHeld = false; repeatIdx = -1; }
    if (b == Btn::ERASE) {
        eraseHeld = false;
        for (auto& h : held) if (h.erase) h = Held();
    }
}

// ERASE + pad, à l'arrêt : tous les coups de ce son dans le clip choisi. En lecture : effacés au passage (sweep).
void App::eraseSound(int pitch) {
    if (eng.isPlaying() && eng.playingClip(selTrack) >= 0) return;
    Clip& c = track(selTrack).clips[selScene];
    if (!c.exists) return;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    size_t before = c.notes.size();
    c.notes.erase(std::remove_if(c.notes.begin(), c.notes.end(), [&](const Note& n) { return c.heard(n) == pitch; }), c.notes.end());
    size_t n = before - c.notes.size();
    std::string name = track(selTrack).isKit() ? track(selTrack).inst->soundName(pitch) : "cette note";
    say(n ? name + " : " + std::to_string(n) + " coup" + (n > 1 ? "s" : "") + " effacé" + (n > 1 ? "s" : "") + " · UNDO pour annuler"
          : name + " : rien à effacer", 2.f);
}

// Efface les notes du clip en lecture sur la piste t entre from (compris) et to (exclu), en bouclant.
void App::sweep(int t, int from, int to) {
    int sc = eng.playingClip(t);
    if (sc < 0 || from == to) return;
    Clip& c = track(t).clips[sc];
    if (c.len <= 0) return;
    bool replace = recording && !overdub && t == selTrack && sc == selScene;
    std::vector<int> erasePitches;
    for (auto& h : held) if (h.on && h.erase && h.track == t) erasePitches.push_back(h.pitch);
    if (!replace && erasePitches.empty()) return;
    auto inRange = [&](int tick) { return from < to ? tick >= from && tick < to : tick >= from || tick < to; };
    int64_t now = eng.currentTick();
    auto& marks = recTicks[t];
    marks.erase(std::remove_if(marks.begin(), marks.end(), [&](const RecMark& m) { return now - m.at > 2 * STEP; }), marks.end());
    c.notes.erase(std::remove_if(c.notes.begin(), c.notes.end(), [&](const Note& n) {
        if (!inRange(n.tick)) return false;
        if (std::find(erasePitches.begin(), erasePitches.end(), c.heard(n)) != erasePitches.end()) return true;
        if (!replace) return false;
        for (auto& m : marks) if (m.tick == n.tick && m.pitch == c.heard(n)) return false;   // vient d'être jouée
        return true;
    }), c.notes.end());
}

void App::updatePadModes() {
    // Sous la tête de lecture : ERASE tenu avec un pad, ou enregistrement en remplacement.
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        for (int t = 0; t < NTRACKS; t++) {
            int pos = eng.clipPos(t);
            if (pos < 0) { sweepPos[t] = -1; recTicks[t].clear(); continue; }
            if (sweepPos[t] >= 0) sweep(t, sweepPos[t], pos);
            sweepPos[t] = pos;
        }
    }
    // NOTE REPEAT : les pads tenus sont rejoués sur la grille choisie.
    if (!repeatOn()) { repeatIdx = -1; return; }
    int rate = REPEAT_RATES[repeatRate];
    int64_t idx = eng.isPlaying() ? eng.currentTick() / rate
                                  : (int64_t)(time * eng.song.bpm / 60.f * PPQ / rate);
    if (idx == repeatIdx) return;
    bool first = repeatIdx < 0;
    repeatIdx = idx;
    if (first) return;
    for (auto& h : held) {
        if (!h.on || h.erase) continue;
        int t = h.track, pitch = h.pitch, vel = h.vel;
        noteEnd(h);
        noteStart(h, t, pitch, vel);
    }
    for (int p = 0; p < 16; p++) if (held[p].on && !held[p].erase) padFlash[p] = 1.f;
}

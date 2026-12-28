#include "song.h"
#include <algorithm>

namespace {

void addStep(Clip& c, int step, int pitch, int vel = 100, bool accent = false, bool slide = false, int lenSteps = 1) {
    Note n;
    n.tick = step * STEP; n.pitch = pitch; n.vel = vel; n.accent = accent; n.slide = slide;
    n.len = lenSteps * STEP;
    c.notes.push_back(n);
}

Clip& newClip(Track& t, int scene, const char* name) {
    Clip& c = t.clips[scene];
    c.exists = true; c.len = BAR; c.name = name; c.notes.clear();
    return c;
}

}  // namespace

int Song::sceneLength(int scene) const {
    int len = 0;
    if (scene >= 0 && scene < MAX_SCENES)
        for (const Track& t : tracks) if (t.clips[scene].exists) len = std::max(len, t.clips[scene].len);
    return len > 0 ? len : barTicks();
}

void Song::setSignature(int num, int den) {
    int oldBar = barTicks();
    sigNum = num; sigDen = den == 8 ? 8 : 4;
    int bar = barTicks();
    if (bar == oldBar) return;
    for (Track& t : tracks)
        for (Clip& c : t.clips)
            if (c.exists) c.len = std::max(1, (c.len + oldBar / 2) / oldBar) * bar;
}

void makeDemoSong(Song& song) {
    song.bpm = 122.f;
    Track* t = song.tracks;

    t[0].type = T_DRUMS; t[0].name = "Drums";  t[0].color = 0xE8743B; t[0].inst.reset(new DrumKit(false));
    t[1].type = T_PERC;  t[1].name = "Percus"; t[1].color = 0xE8C547; t[1].inst.reset(new DrumKit(true));
    t[2].type = T_BASS;  t[2].name = "Basse";  t[2].color = 0x8FD14F; t[2].inst.reset(new AcidBass());
    t[3].type = T_SYNTH; t[3].name = "Synthé"; t[3].color = 0x4AA3DF; t[3].inst.reset(new PolySynth());
    t[2].viewBase = 33;  // la1
    t[3].viewBase = 48;  // do3
    t[1].volume = 0.7f;
    t[3].volume = 0.6f;

    // --- Drums ---
    {
        Clip& c = newClip(t[0], 0, "Beat 1");
        for (int s = 0; s < 16; s += 4) addStep(c, s, 0, 120);          // kick
        addStep(c, 4, 1, 110); addStep(c, 12, 1, 110);                   // snare
        for (int s = 0; s < 16; s += 2) addStep(c, s, 2, s % 4 ? 70 : 100);  // charley fermé
        addStep(c, 12, 4, 90);                                           // clap
    }
    {
        Clip& c = newClip(t[0], 1, "Beat 2");
        addStep(c, 0, 0, 120); addStep(c, 3, 0, 90); addStep(c, 8, 0, 120); addStep(c, 10, 0, 100);
        addStep(c, 4, 1, 110); addStep(c, 12, 1, 110);
        for (int s = 0; s < 16; s += 4) addStep(c, s, 2, 90);
        for (int s = 2; s < 16; s += 4) addStep(c, s, 3, 85);            // charley ouvert
        addStep(c, 7, 5, 80); addStep(c, 15, 5, 80);                     // rim
    }
    // --- Percus ---
    {
        Clip& c = newClip(t[1], 0, "Conga 1");
        addStep(c, 0, 4, 110); addStep(c, 3, 2, 90); addStep(c, 6, 3, 100);
        addStep(c, 8, 0, 95); addStep(c, 10, 1, 90); addStep(c, 11, 2, 80); addStep(c, 14, 3, 100);
        for (int s = 2; s < 16; s += 4) addStep(c, s, 9, 70);           // cabasa
        addStep(c, 4, 7, 80); addStep(c, 12, 8, 80);                     // agogo
    }
    {
        Clip& c = newClip(t[1], 1, "Timbales");
        addStep(c, 0, 11, 90);                                           // sifflet
        addStep(c, 3, 5, 100); addStep(c, 6, 6, 100); addStep(c, 7, 5, 80); addStep(c, 10, 6, 100);
        addStep(c, 8, 13, 90);                                           // quijada
        for (int s = 0; s < 16; s += 2) addStep(c, s, 10, s % 4 ? 60 : 80);  // maracas
        addStep(c, 14, 15, 80);                                          // triangle
    }
    // --- Basse acide ---
    {
        Clip& c = newClip(t[2], 0, "Acide 1");
        const int L = 14;  // portes courtes
        struct { int step, pitch; bool acc, slide; } seq[] = {
            {0, 33, true, false}, {2, 33, false, false}, {3, 45, false, true}, {4, 33, false, false},
            {6, 36, true, false}, {7, 38, false, false}, {8, 33, false, true}, {9, 40, false, false},
            {10, 33, false, false}, {12, 43, true, true}, {13, 45, false, false}, {14, 33, false, false},
            {15, 36, false, false}};
        for (auto& s : seq) {
            Note n; n.tick = s.step * STEP; n.len = L; n.pitch = s.pitch; n.vel = 100;
            n.accent = s.acc; n.slide = s.slide;
            c.notes.push_back(n);
        }
    }
    {
        Clip& c = newClip(t[2], 1, "Acide 2");
        struct { int step, pitch; bool acc, slide; } seq[] = {
            {0, 33, true, true}, {1, 45, false, false}, {2, 33, false, false}, {4, 33, true, false},
            {5, 40, false, true}, {6, 43, false, false}, {8, 33, false, false}, {10, 45, true, true},
            {11, 33, false, false}, {12, 36, false, false}, {14, 33, true, true}, {15, 38, false, false}};
        for (auto& s : seq) {
            Note n; n.tick = s.step * STEP; n.len = 14; n.pitch = s.pitch; n.vel = 100;
            n.accent = s.acc; n.slide = s.slide;
            c.notes.push_back(n);
        }
    }
    // --- Synthé ---
    {
        Clip& c = newClip(t[3], 0, "Accords");
        for (int p : {57, 60, 64}) addStep(c, 0, p, 90, false, false, 7);   // la mineur
        for (int p : {53, 57, 60}) addStep(c, 8, p, 90, false, false, 7);   // fa majeur
    }
    {
        Clip& c = newClip(t[3], 1, "Arpège");
        const int am[4] = {57, 60, 64, 69}, fa[4] = {53, 57, 60, 65};
        for (int s = 0; s < 16; s++) addStep(c, s, (s < 8 ? am : fa)[s % 4], s % 4 ? 75 : 100);
    }
}

// ---------------------------------------------------------------- basse à une voix

static int gapTo(const Clip& c, int from, int to) {
    return from < c.len && to < c.len ? ((to - from) % c.len + c.len) % c.len : to - from;
}

int bassGap(const Clip& c, const Note& n) {
    int best = 0;
    for (const Note& o : c.notes) {
        if ((o.tick < c.len) != (n.tick < c.len)) continue;   // au-delà du clip : gardée, non jouée
        int d = gapTo(c, n.tick, o.tick);
        if (d > 0 && (!best || d < best)) best = d;
    }
    return best;
}

int bassLen(const Clip& c, const Note& n) {
    int g = bassGap(c, n);
    return g && g < n.len ? g : n.len;
}

int bassFit(Clip& c, int idx) {
    if (idx < 0 || idx >= (int)c.notes.size()) return -1;
    Note n = c.notes[idx];
    std::vector<Note> out;
    for (int i = 0; i < (int)c.notes.size(); i++) {
        Note o = c.notes[i];
        if (i == idx || o.tick == n.tick) continue;
        if ((o.tick < c.len) == (n.tick < c.len)) {
            int d = gapTo(c, o.tick, n.tick);
            if (d > 0 && d < o.len) o.len = d;
        }
        out.push_back(o);
    }
    out.push_back(n);
    c.notes = std::move(out);
    c.notes.back().len = bassLen(c, c.notes.back());
    return (int)c.notes.size() - 1;
}

void Song::removeSceneFollow(int s) {
    for (int i = 0; i < MAX_SCENES; i++) {
        if (sceneRepeat[i] > 0 && sceneFollow[i] == s) { sceneRepeat[i] = 0; sceneFollow[i] = FOLLOW_STOP; }   // comme JossLink : boucle sans fin
        else if (sceneFollow[i] > s) sceneFollow[i]--;
    }
    for (int i = s; i + 1 < MAX_SCENES; i++) { sceneRepeat[i] = sceneRepeat[i + 1]; sceneFollow[i] = sceneFollow[i + 1]; }
    sceneRepeat[MAX_SCENES - 1] = 0; sceneFollow[MAX_SCENES - 1] = FOLLOW_STOP;
}

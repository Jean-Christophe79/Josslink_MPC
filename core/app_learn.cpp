// MPCSeq — apprentissage MIDI, comme dans Ableton.
//  - « Apprendre MIDI » (écran MIDI) : tout ce qui s'attribue s'encadre en bleu. On touche une commande
//    (potentiomètre, réglage, mute, clip, scène, Play / Stop / REC / Métro, tempo), puis on bouge un
//    potentiomètre ou on tape une touche / une pédale d'un appareil MIDI : l'attribution est retenue.
//  - Un réglage suit le potentiomètre (0-127) ; une note le fait basculer. Mute, clip, scène et boutons
//    agissent à l'appui (note, ou CC qui passe au-dessus de 64 : pédales).
//  - Gardé dans le projet ; l'onglet « Attributions » de l'écran MIDI les liste, et peut les garder pour
//    tous les projets (réglages MIDI).
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
const uint32_t LEARN = 0x4FC3F7, GOLD = 0xFFD23F, DARK = 0x111111;
const Box L_BAR{10, 748, 1120, 48}, L_DONE{990, 752, 134, 40}, L_FORGET{840, 752, 144, 40};

std::string shortMsg(const MidiMap& m) {
    return (m.kind == 1 ? "CC" : "N") + std::to_string(m.number) + (m.channel != 1 ? "/" + std::to_string(m.channel) : "");
}
}  // namespace

void App::startLearn() {
    learnMode = true; learnPending = false;
    say("Apprentissage MIDI : touche une commande encadrée", 2.f);
}

void App::learnSpot(const Box& b, int target, int a, int bb, int c, const std::string& label) {
    Spot s; s.box = b;
    s.target.target = target; s.target.a = a; s.target.b = bb; s.target.c = c; s.target.label = label;
    spots.push_back(s);
}

std::string App::paramLabel(int idx) {
    std::string who;
    if (idx >= MASTER_IDX) who = busDrums ? "Drum Buss" : "Master";
    else {
        const Track& tr = track(selTrack);
        who = tr.name;
        if (idx >= 2000) who = std::string(tr.inst->soundName(selSound[selTrack])) + " · " + tr.name;
        else if (idx >= 1000) who = std::string(tr.inst->soundName(idx - (idx >= SAT_IDX ? SAT_IDX : 1000))) + " · " + tr.name;
    }
    return paramName(idx) + " · " + who;
}

// Les commandes de l'écran affiché (dessinées juste avant).
void App::collectSpots() {
    spots.clear();
    topSpots();
    if (view == V_SESSION) sessionSpots();
    auto paramSpot = [&](const Box& b, int idx) {
        if (idx == NO_PARAM) return;
        int a = idx >= MASTER_IDX ? (busDrums ? -2 : -1) : selTrack;
        learnSpot(b, LT_PARAM, a, idx, idx >= 2000 ? selSound[selTrack] : 0, paramLabel(idx));
    };
    if (view == V_INST) for (auto& row : layoutParams()) paramSpot(row.area, row.index);
    if (view == V_MASTER) { paramSpot(busSwitch(), MASTER_IDX + MasterBus::ON); for (auto& row : layoutMaster()) paramSpot(row.area, row.index); }
    if (knobsVisible()) {
        std::vector<int> list = knobParams();
        int pages = ((int)list.size() + 3) / 4;
        int page = std::min(kpage(), std::max(0, pages - 1));
        for (int k = 0; k < 4; k++) {
            int pos = page * 4 + k;
            if (pos < (int)list.size()) paramSpot(knobCell(k), list[pos]);
        }
    }
}

const MidiMap* App::mapFor(const MidiMap& t) const {
    for (auto& m : eng.song.midiMaps) if (m.sameTarget(t)) return &m;
    for (auto& m : midi.maps) if (m.sameTarget(t)) return &m;
    return nullptr;
}

void App::removeMapFor(const MidiMap& t) {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    auto& a = eng.song.midiMaps;
    a.erase(std::remove_if(a.begin(), a.end(), [&](const MidiMap& m) { return m.sameTarget(t); }), a.end());
    size_t n = midi.maps.size();
    midi.maps.erase(std::remove_if(midi.maps.begin(), midi.maps.end(), [&](const MidiMap& m) { return m.sameTarget(t); }), midi.maps.end());
    if (n != midi.maps.size()) saveMidi();
}

bool App::touchLearn(int x, int y) {
    if (L_DONE.contains(x, y)) { learnMode = false; learnPending = false; say("Apprentissage MIDI terminé", 1.2f); return true; }
    if (learnPending && L_FORGET.contains(x, y) && mapFor(learnTgt)) {
        removeMapFor(learnTgt);
        say("Attribution retirée : " + learnTgt.label, 1.5f);
        learnPending = false;
        return true;
    }
    if (L_BAR.contains(x, y)) return true;
    for (int i = (int)spots.size() - 1; i >= 0; i--)
        if (spots[i].box.contains(x, y)) {
            learnTgt = spots[i].target; learnPending = true;
            return true;
        }
    return false;   // ailleurs : l'écran réagit normalement (changer de vue, de piste, de page…)
}

// Message reçu pendant qu'une commande attend : l'attribution est créée (une par commande, un message par commande).
bool App::learnMidi(const MidiMsg& m) {
    if (!learnMode || !learnPending) return false;
    int ty = m.type();
    int kind = ty == 0xB0 ? 1 : (ty == 0x90 && m.d2 > 0) ? 2 : 0;
    if (!kind) return ty == 0x80 || ty == 0x90;   // relâchement : ignoré
    MidiMap nm = learnTgt;
    nm.kind = kind; nm.channel = m.channel(); nm.number = m.d1; nm.last = -1; nm.lastT = time;
    bool global = false;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        for (auto& o : midi.maps) if (o.sameTarget(nm) || o.sameMsg(nm)) global = true;   // reste « tous les projets »
        auto& a = eng.song.midiMaps;
        a.erase(std::remove_if(a.begin(), a.end(), [&](const MidiMap& o) { return o.sameTarget(nm) || o.sameMsg(nm); }), a.end());
        auto& g = midi.maps;
        g.erase(std::remove_if(g.begin(), g.end(), [&](const MidiMap& o) { return o.sameTarget(nm) || o.sameMsg(nm); }), g.end());
        (global ? g : a).push_back(nm);
    }
    if (global) saveMidi();
    learnPending = false;
    say(describeMsg(nm.kind, nm.channel, nm.number) + " → " + nm.label, 2.f);
    return true;
}

void App::paramContext(int a, int c, const std::function<void()>& f) {
    int st = selTrack; bool bd = busDrums;
    int ss = a >= 0 && a < NTRACKS ? selSound[a] : 0;
    if (a < 0) busDrums = a == -2;
    else if (a < NTRACKS) { selTrack = a; selSound[a] = c; }
    f();
    selTrack = st; busDrums = bd;
    if (a >= 0 && a < NTRACKS) selSound[a] = ss;
}

void App::runMap(MidiMap& map, const MidiMsg& m) {
    int ty = m.type();
    bool noteOn = ty == 0x90 && m.d2 > 0;
    bool press = false;
    if (map.kind == 2) press = noteOn;
    else {
        // CC : appui quand la valeur passe au-dessus de 64, ou quand elle y est déjà mais après une pause
        // (boutons et pédales qui n'envoient que 127, sans 0 au relâchement).
        press = m.d2 >= 64 && (map.last < 64 || time - map.lastT > 0.15);
        map.last = m.d2; map.lastT = time;
    }
    switch (map.target) {
        case LT_PARAM: {
            if (map.a >= NTRACKS) return;
            if (map.kind == 2 && !noteOn) return;
            int idx = map.b;
            paramContext(map.a, map.c, [&] {
                if (idx < MASTER_IDX && idx >= 0 && idx < 1000 && idx >= (int)track(selTrack).inst->params.size()) return;
                if (paramIsChoice(idx)) {
                    int n = (int)paramRef(idx).choices.size();
                    int i = map.kind == 2 ? (paramRef(idx).index() + 1) % std::max(1, n) : std::min(n - 1, m.d2 * n / 128);
                    setParamValue(idx, (float)i);
                } else {
                    float v = map.kind == 2 ? (paramValue(idx) >= 0.5f ? 0.f : 1.f) : m.d2 / 127.f;
                    setParamValue(idx, v);
                }
            });
            break;
        }
        case LT_MUTE:
            if (press && map.a >= 0 && map.a < NTRACKS) track(map.a).mute = !track(map.a).mute;
            break;
        case LT_SCENE:
            if (press && map.a < eng.song.scenes) {
                selScene = map.a; eng.launchScene(map.a);
                if (!eng.isPlaying()) { eng.forgetPause(); eng.play(); }
            }
            break;
        case LT_CLIP:
            if (press && map.a >= 0 && map.a < NTRACKS && map.b < eng.song.scenes) {
                int t = map.a, s = map.b;
                if (eng.playingClip(t) == s && eng.queuedClip(t) == Engine::NONE) eng.stopClip(t);
                else if (track(t).clips[s].exists) { eng.launchClip(t, s); if (!eng.isPlaying()) { eng.forgetPause(); eng.play(); } }
            }
            break;
        case LT_BUTTON:
            if (!press) break;
            if ((Btn)map.a == Btn::PLAY) button(eng.isPlaying() ? Btn::STOP : Btn::PLAY);
            else button((Btn)map.a);
            break;
        case LT_BPM:
            if (map.kind == 1) {
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                eng.song.bpm = std::round(40.f + m.d2 * 210.f / 127.f);
            }
            break;
    }
}

bool App::applyMaps(const MidiMsg& m) {
    int ty = m.type();
    static int logged = 0;   // journal : ce que les appareils envoient (pour vérifier une attribution)
    if (logged < 300) { logged++; std::fprintf(stderr, "midi reçu : %02X %d %d\n", m.status, m.d1, m.d2); }
    int kind = ty == 0xB0 ? 1 : (ty == 0x90 || ty == 0x80) ? 2 : 0;
    if (!kind) return false;
    bool hit = false;
    for (auto* list : {&eng.song.midiMaps, &midi.maps})
        for (size_t i = 0; i < list->size(); i++) {
            MidiMap& map = (*list)[i];
            if (map.kind != kind || map.channel != m.channel() || map.number != m.d1) continue;
            hit = true;
            std::fprintf(stderr, "attribution : %s (valeur %d)\n", map.label.c_str(), m.d2);
            runMap(map, m);
        }
    return hit;
}

void App::drawLearn() {
    bool blink = std::fmod(time, 0.6f) < 0.35f;
    for (auto& s : spots) {
        const MidiMap* mp = mapFor(s.target);
        bool sel = learnPending && s.target.sameTarget(learnTgt);
        cv.frame(s.box, sel ? (blink ? GOLD : LEARN) : LEARN, sel ? 4 : 2);
        if (mp) {
            std::string tag = shortMsg(*mp);
            int w = Canvas::textWidth(tag, 2) + 10;
            Box t{s.box.x + s.box.w - w - 2, s.box.y + 2, w, 22};
            cv.fill(t, LEARN);
            cv.text(t.x + 5, t.y + 3, tag, 2, DARK);
        }
    }
    cv.fill(L_BAR, 0x10232B); cv.frame(L_BAR, LEARN, 2);
    std::string msg = learnPending ? learnTgt.label + " : bouge un potentiomètre ou tape une touche…"
                                   : "Apprentissage MIDI : touche une commande encadrée";
    cv.textFit({L_BAR.x + 14, L_BAR.y + 4, (learnPending && mapFor(learnTgt) ? L_FORGET.x : L_DONE.x) - L_BAR.x - 24, L_BAR.h - 8}, msg, 2, 0xFFFFFF);
    if (learnPending && mapFor(learnTgt)) {
        cv.fill(L_FORGET, 0x2C2C2C); cv.frame(L_FORGET, LEARN);
        cv.textCentered(L_FORGET, "Retirer", 2, 0xFFFFFF);
    }
    cv.fill(L_DONE, LEARN);
    cv.textCentered(L_DONE, "Terminer", 2, DARK);
}

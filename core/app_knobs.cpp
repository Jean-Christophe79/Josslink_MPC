// Les 4 potentiomètres Q-Link, à droite de l'écran : ils règlent l'instrument de la piste sélectionnée.
// Une bande en face d'eux montre les 4 paramètres (toujours en Session, séquenceur et réglages ;
// ailleurs seulement quelques secondes quand on tourne). Toucher l'en-tête change de page,
// glisser une jauge vers le haut / le bas la règle aussi au doigt.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A8A, STRIP_BG = 0x1A1A1A, CELL_BG = 0x222222;
const int STRIP_Y = 56, HEAD_H = 44, STRIP_W = App::W - App::KNOB_X;
}

// Ordre : les réglages continus d'abord (les plus utiles), puis les choix, puis le volume de la piste.
std::vector<int> App::knobParams() const {
    const Track& tr = track(selTrack);
    std::vector<int> v;
    if (view == V_MASTER) {   // piste master : une page par groupe
        for (auto& g : curGroups()) {
            for (int i : g.params) v.push_back(i);
            while (v.size() % 4) v.push_back(NO_PARAM);
        }
        return v;
    }
    // Batterie : les réglages du dernier son touché, puis son niveau et sa saturation.
    // Le volume et la saturation de tout le kit restent dans ses Réglages.
    if (const auto* dk = dynamic_cast<const DrumKit*>(tr.inst.get())) {
        int n = selSound[selTrack];
        for (int k = 0; k < dk->soundParamCount(n); k++) v.push_back(2000 + k);
        v.push_back(1000 + n);
        v.push_back(SAT_IDX + n);
        return v;
    }
    // Groupes de l'instrument : chaque groupe commence une page (cases vides pour compléter).
    auto groups = tr.inst->paramGroups();
    if (!groups.empty()) {
        for (auto& g : groups) {
            for (int i : g.params) if (i < 0 || tr.inst->paramVisible(i)) v.push_back(i);
            while (v.size() % 4) v.push_back(NO_PARAM);
        }
        return v;
    }
    for (int i = 0; i < (int)tr.inst->params.size(); i++) if (!tr.inst->params[i].isChoice() && tr.inst->paramVisible(i)) v.push_back(i);
    for (int i = 0; i < (int)tr.inst->params.size(); i++) if (tr.inst->params[i].isChoice() && tr.inst->paramVisible(i)) v.push_back(i);
    v.push_back(-1);
    return v;
}

std::vector<Instrument::Group> App::curGroups() const {
    if (view != V_MASTER) return track(selTrack).inst->paramGroups();
    std::vector<Instrument::Group> g;
    for (auto& m : curBus().groups()) {
        Instrument::Group x{m.name, {}};
        for (int i : m.params) x.params.push_back(MASTER_IDX + i);
        g.push_back(x);
    }
    return g;
}

int App::pageGroup(int page) const {
    auto groups = curGroups();
    int p = 0;
    for (int g = 0; g < (int)groups.size(); g++) {
        p += ((int)groups[g].params.size() + 3) / 4;
        if (page < p) return g;
    }
    return 0;
}

int App::groupFirstPage(int g) const {
    auto groups = curGroups();
    int p = 0;
    for (int i = 0; i < g && i < (int)groups.size(); i++) p += ((int)groups[i].params.size() + 3) / 4;
    return p;
}

bool App::knobsVisible() const {
    if (booting()) return false;
    if (view == V_SESSION || view == V_EDIT || view == V_INST || view == V_MASTER) return true;
    if (dsetMode()) return false;
    return time < knobShowUntil;
}

Box App::knobCell(int k) const {
    int top = STRIP_Y + HEAD_H + 4, h = (H - top - 4) / 4;
    return {KNOB_X, top + k * h, STRIP_W - 4, h - 6};
}

void App::knob(int k, int delta) {
    if (k < 0 || k > 3 || delta == 0) return;
    if (game) { gameKnob(k, delta); return; }
    if (dsetMode()) return;   // le morceau ne doit pas bouger pendant qu'on fait un DrumSet
    if (view == V_SAMPLER && editSample) { samplerKnob(k, delta); return; }
    if (!knobsVisible()) knobShowUntil = time + 2.5f;
    else if (view != V_SESSION && view != V_EDIT && view != V_INST) knobShowUntil = time + 2.5f;
    std::vector<int> list = knobParams();
    int pos = kpage() * 4 + k;
    if (pos >= (int)list.size() || list[pos] == NO_PARAM) return;
    int idx = list[pos];
    knobFlash[k] = 1.f;
    if (paramIsChoice(idx)) { knobChoice(k, idx, delta, 4.f); return; }
    // Continu : 1 cran = 0,5 %, accéléré quand on tourne vite (plusieurs crans à la fois).
    knobMove(k, idx, 0.005f * delta * (std::abs(delta) > 2 ? 2.f : 1.f));
}

// Un choix avance d'une case tous les « per » crans ; changer de sens repart de zéro.
void App::knobChoice(int k, int idx, int d, float per) {
    if (knobAcc[k] * d < 0.f) knobAcc[k] = 0.f;
    knobAcc[k] += d;
    const Param& p = paramRef(idx);
    int n = (int)p.choices.size();
    while (std::fabs(knobAcc[k]) >= per) {
        int dir = knobAcc[k] > 0 ? 1 : -1;
        knobAcc[k] -= per * dir;
        setParamValue(idx, (float)std::clamp(p.index() + dir, 0, n - 1));
    }
}

// Le niveau d'un son est arrondi au dB : sans valeur fine gardée à côté, un cran lent serait perdu.
void App::knobMove(int k, int idx, float dv) {
    float val = paramValue(idx);
    if (idx >= 1000 && idx < SAT_IDX && knobHeldIdx[k] == idx && std::fabs(knobHeld[k] - val) < 0.021f) val = knobHeld[k];   // un peu plus d'un demi-dB
    knobHeldIdx[k] = idx;
    knobHeld[k] = dsp::clampf(val + dv, 0.f, 1.f);
    setParamValue(idx, knobHeld[k]);
}

void App::centerKnob(int k) {
    if (!onKnobCenter || knobPort < 0) return;
    onKnobCenter(knobPort, k, KNOB_MID);
    knobWait[k] = true; knobSentAt[k] = time;
}

// Q-Link de la MPC : position 0..127, bornée. À 0 (sa position à l'allumage) il n'envoie plus rien quand on
// baisse, il fallait donc monter pour pouvoir redescendre. On n'utilise que le mouvement, et on remet le
// potard au milieu dès qu'il approche d'un bout. Si la MPC n'obéit pas, on essaie l'autre port, puis on
// revient à l'ancienne lecture (en proportion de la course restante).
void App::knobAbs(int k, int v) {
    if (k < 0 || k > 3) return;
    v = std::clamp(v, 0, 127);
    int last = knobLast[k], d = last < 0 ? 0 : v - last;
    if (knobWait[k]) {
        bool there = last < 0 ? std::abs(v - KNOB_MID) <= 16 : std::abs(v - KNOB_MID) < std::abs(v - last);
        if (there) {
            d = v - KNOB_MID;
            knobWait[k] = false; knobMiss = 0;
            if (last >= 0 && !knobOk) { knobOk = true; std::fprintf(stderr, "potards : recentrage accepté (port %d)\n", knobPort); }
        } else if (time - knobSentAt[k] > 0.15f) {
            knobWait[k] = false;
            if (!knobOk && ++knobMiss >= 2) {
                knobMiss = 0;
                std::fprintf(stderr, "potards : recentrage ignoré (port %d)\n", knobPort);
                knobPort = knobPort == 0 ? 1 : -1;
            }
        }
    }
    bool first = last < 0 && d == 0;
    knobLast[k] = v;
    if (!knobWait[k] && (v < 24 || v > 104)) centerKnob(k);
    if (!game && !(view == V_SAMPLER && editSample) && view != V_SESSION && view != V_EDIT && view != V_INST) knobShowUntil = time + 2.5f;
    if (first) { knobFlash[k] = 1.f; return; }   // premier message : on ne sait pas encore d'où il part
    if (d == 0) {                         // en butée, s'il répète la même valeur : on continue quand même
        if (v == 127) d = 1;
        else if (v == 0) d = -1;
        else return;
    }
    if (game) { gameKnob(k, d); return; }
    if (view == V_SAMPLER && editSample) { samplerKnob(k, d); return; }
    std::vector<int> list = knobParams();
    int pos = kpage() * 4 + k;
    if (pos >= (int)list.size() || list[pos] == NO_PARAM) return;
    int idx = list[pos];
    knobFlash[k] = 1.f;
    if (paramIsChoice(idx)) { knobChoice(k, idx, d, 6.f); return; }
    if (onKnobCenter && knobPort >= 0) { knobMove(k, idx, d / 127.f); return; }
    // Sans recentrage : le réglage avance en proportion de ce qui reste au potard jusqu'à sa butée. Arrivé en
    // butée, il est pile à 100 % (ou 0 %), sans saut au départ.
    float val = paramValue(idx), nv;
    if (idx >= 1000 && idx < SAT_IDX && knobHeldIdx[k] == idx && std::fabs(knobHeld[k] - val) < 0.021f) val = knobHeld[k];
    if (d > 0) nv = last < 127 && v > last ? val + (1.f - val) * (float)(v - last) / (127 - last) : val + d / 127.f;
    else nv = last > 0 && v < last ? val - val * (float)(last - v) / last : val + d / 127.f;
    if (v == 127 && d > 0 && last >= 126) nv = std::max(nv, val + 1.f / 127.f);
    knobHeldIdx[k] = idx; knobHeld[k] = dsp::clampf(nv, 0.f, 1.f);
    setParamValue(idx, knobHeld[k]);
}

void App::knobPageStep(int dir) {
    int pages = std::max(1, ((int)knobParams().size() + 3) / 4);
    kpage() = (kpage() + dir + pages) % pages;
    if (view == V_MASTER) masterGroup = pageGroup(kpage()); else instGroup[selTrack] = pageGroup(kpage());   // l'écran suit les potards
    if (view != V_SESSION && view != V_EDIT && view != V_INST) knobShowUntil = time + 2.5f;
    for (auto& f : knobFlash) f = 1.f;
}

// ---------------------------------------------------------------- molette

void App::drawFocus() {
    if (view != focusView || cv.focusModal != focusWasModal) {   // autre écran, ou fenêtre ouverte / fermée
        focusView = view; focusWasModal = cv.focusModal;
        focusIdx = 0; focusEdit = false;
    }
    focusList = cv.focus;
    if (focusList.empty()) { focusEdit = false; return; }
    focusIdx = std::clamp(focusIdx, 0, (int)focusList.size() - 1);
    if (time > focusUntil && !focusEdit) return;
    Box b = focusList[focusIdx].box;
    uint32_t c = focusEdit ? 0x4FD1C5 : 0xFFD23F;
    cv.frame(b.x - 4, b.y - 4, b.w + 8, b.h + 8, c, 4);
    if (focusEdit) cv.text(b.x, b.y - 26 < 54 ? b.y + b.h + 8 : b.y - 26, "molette : régler · appui : fini", 2, c);
}

void App::wheel(int delta) {
    if (delta == 0 || booting()) return;
    if (game && dlg.kind == Dialog::NONE) { gameWheel(delta); return; }
    if (concert && dlg.kind == Dialog::NONE) { concertWheel(delta); return; }
    bool shown = time <= focusUntil || focusEdit;
    focusUntil = time + 6.f;
    if (focusList.empty()) return;
    if (focusEdit) {   // un curseur : la molette en change la valeur
        int idx = focusList[focusIdx].param;
        if (paramIsChoice(idx)) {
            const Param& p = paramRef(idx);
            setParamValue(idx, (float)std::clamp(p.index() + (delta > 0 ? 1 : -1), 0, (int)p.choices.size() - 1));
        } else {
            setParamValue(idx, dsp::clampf(paramValue(idx) + delta * 0.01f, 0.f, 1.f));
        }
        return;
    }
    if (!shown) return;   // premier cran : on montre où on en est, sans bouger
    int n = (int)focusList.size();
    focusIdx = ((focusIdx + (delta > 0 ? 1 : -1)) % n + n) % n;
}

void App::wheelPush(bool down) {
    if (booting()) { if (down) skipBoot(); return; }
    if (game && dlg.kind == Dialog::NONE) { if (down) gamePush(); return; }
    if (concert && dlg.kind == Dialog::NONE) { if (down) concertPush(); return; }
    if (!down) {
        if (focusDown) { focusDown = false; touchUp(focusPressed.x + focusPressed.w / 2, focusPressed.y + focusPressed.h / 2); }
        return;
    }
    bool shown = time <= focusUntil || focusEdit;
    focusUntil = time + 6.f;
    if (!shown || focusList.empty()) return;
    const Canvas::Focus& f = focusList[std::clamp(focusIdx, 0, (int)focusList.size() - 1)];
    if (f.param != Canvas::NOPARAM) { focusEdit = !focusEdit; return; }
    focusPressed = f.box; focusDown = true;   // appui = toucher le centre de l'élément (tenir = appui long)
    touchDown(f.box.x + f.box.w / 2, f.box.y + f.box.h / 2);
}

bool App::touchKnobs(int x, int y) {
    if (!knobsVisible() || x < KNOB_X - 4 || y < STRIP_Y) return false;
    if (menuOpen) return false;
    if (y < STRIP_Y + HEAD_H) {   // en-tête : page suivante
        int pages = ((int)knobParams().size() + 3) / 4;
        kpage() = (kpage() + 1) % pages;
        if (view == V_MASTER) masterGroup = pageGroup(kpage()); else instGroup[selTrack] = pageGroup(kpage());
        if (time < knobShowUntil) knobShowUntil = time + 2.5f;
        return true;
    }
    for (int k = 0; k < 4; k++) {
        if (!knobCell(k).contains(x, y)) continue;
        std::vector<int> list = knobParams();
        int pos = kpage() * 4 + k;
        if (pos >= (int)list.size() || list[pos] == NO_PARAM) return true;
        drag = D_KNOB; dragKnob = k; dragKnobY0 = y; knobAcc[k] = 0.f;
        int idx = list[pos];
        dragKnobV0 = paramIsChoice(idx) ? 0.f : paramValue(idx);
        if (time < knobShowUntil) knobShowUntil = time + 2.5f;
        return true;
    }
    return true;
}

void App::moveKnob(int y) {
    if (dragKnob < 0) return;
    std::vector<int> list = knobParams();
    int pos = kpage() * 4 + dragKnob;
    if (pos >= (int)list.size() || list[pos] == NO_PARAM) return;
    int idx = list[pos];
    knobFlash[dragKnob] = 1.f;
    if (paramIsChoice(idx)) {
        // Glisser de 40 px = choix suivant
        int target = (dragKnobY0 - y) / 40;
        int done = (int)dragKnobV0;
        if (target != done) { knob(dragKnob, (target - done) * 4); dragKnobV0 = (float)target; }
        return;
    }
    setParamValue(idx, dsp::clampf(dragKnobV0 + (dragKnobY0 - y) / 300.f, 0.f, 1.f));
    if (time < knobShowUntil) knobShowUntil = time + 2.5f;
}

void App::drawKnobs() {
    const Track& tr = track(selTrack);
    std::vector<int> list = knobParams();
    int pages = ((int)list.size() + 3) / 4;
    int page = std::min(kpage(), pages - 1);
    cv.fill(KNOB_X - 4, STRIP_Y, STRIP_W + 4, H - STRIP_Y, STRIP_BG);
    // En-tête : piste et page
    Box head{KNOB_X, STRIP_Y, STRIP_W - 4, HEAD_H};
    cv.fill(head, CELL_BG);
    cv.fill(head.x, head.y, 6, head.h, tr.color);
    std::string title = view == V_MASTER ? (busDrums ? "Drum Buss" : "Master") : tr.isKit() ? tr.inst->soundName(selSound[selTrack]) : tr.name;
    auto groups = curGroups();
    if (!groups.empty()) title = groups[std::min(pageGroup(page), (int)groups.size() - 1)].name;   // « Filtre », « LFO »…
    // le titre (un nom de son peut être long) tient sur 2 lignes, sans déborder sur « 1/2 »
    int room = head.w - 20 - (pages > 1 ? Canvas::textWidth("9/9", 2) + 10 : 0);
    cv.textFit({head.x + 12, head.y + 2, room, head.h - 4}, title, 2, TEXT);
    if (pages > 1) {   // toucher l'en-tête = page suivante
        char pg[16]; std::snprintf(pg, sizeof pg, "%d/%d", page + 1, pages);
        cv.text(head.x + head.w - 8 - Canvas::textWidth(pg, 2), head.y + 15, pg, 2, tr.color);
    }
    for (int k = 0; k < 4; k++) {
        Box c = knobCell(k);
        cv.fill(c, mix(CELL_BG, tr.color, knobFlash[k] * 0.25f));
        int pos = page * 4 + k;
        if (pos >= (int)list.size() || list[pos] == NO_PARAM) continue;
        int idx = list[pos];
        std::string name = paramName(idx);
        cv.textCentered({c.x, c.y + 8, c.w, 20}, name, 2, TEXT);
        int cx = c.x + c.w / 2, cy = c.y + 34 + (c.h - 60) / 2, r = std::min(46, (c.h - 70) / 2);
        if (paramIsChoice(idx)) {
            const Param& p = paramRef(idx);
            int n = (int)p.choices.size();
            float f = n > 1 ? p.index() / (float)(n - 1) : 1.f;
            cv.gauge(cx, cy, r, r - 10, f, tr.color, 0x3A3A3A);
            cv.textCentered({c.x, cy - 8, c.w, 16}, std::to_string(p.index() + 1) + "/" + std::to_string(n), 2, DIM);
            cv.textCentered({c.x, c.y + c.h - 26, c.w, 20}, p.choices[p.index()], 2, TEXT);
        } else {
            float v = paramValue(idx);
            cv.gauge(cx, cy, r, r - 10, v, tr.color, 0x3A3A3A);
            std::string val = paramText(idx);
            cv.textCentered({c.x, cy - 10, c.w, 20}, val, val.size() > 5 ? 2 : 3, TEXT);
        }
    }
}

// Écran de la piste master (MENU → Master), comme le panneau « Piste master · Drum Buss + EQ » de JossLink :
// onglets Drum Buss, Compresseur, Boom, EQ ; les 4 potards suivent l'onglet. Un seul réglage pour
// tous les morceaux, gardé dans <données>/master.cfg.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include "project.h"

namespace {
const uint32_t PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111;
const uint32_t COL = 0x5BD16A, OFF = 0x6A6A6A, GOLD = 0xFFD23F;
const Box M_BACK{10, 62, 150, 44}, M_RESET{900, 62, 230, 44};
// Tout le traitement, quel que soit l'onglet : coupé, le son passe tel quel.
const Box M_OFF{610, 62, 130, 44}, M_ON{740, 62, 130, 44};
Box tabBox(int g, int n) { int w = (App::CONTENT_W - 20 - (n - 1) * 6) / n; return {10 + g * (w + 6), 116, w, 52}; }
void mButton(Canvas& cv, const Box& r, const std::string& label, bool on, uint32_t col, int scale = 2) {
    cv.focusable(r);
    cv.fill(r, on ? col : PANEL2); cv.frame(r, on ? col : LINE);
    cv.textCentered(r, label, scale, on ? DARK : TEXT);
}
}  // namespace

Box App::busSwitch() { return {M_OFF.x, M_OFF.y, M_OFF.w + M_ON.w, M_OFF.h}; }

void App::openBus(bool drums) {
    if (busDrums != drums) { masterGroup = 0; masterPage = 0; }
    busDrums = drums;
    if (drums && view != V_MASTER) busReturn = view;
    view = V_MASTER;
}

void App::loadMaster() {
    if (dataDir.empty()) return;
    std::ifstream in(dataDir + "/master.cfg");
    std::stringstream ss; ss << in.rdbuf();
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    eng.master.load(ss.str());
    masterSaved = eng.master.text();
}

void App::saveMaster() {
    if (dataDir.empty()) return;
    std::string t;
    { std::lock_guard<std::recursive_mutex> lk(eng.mtx); t = eng.master.text(); }
    if (t == masterSaved) return;
    if (writeProjectText(t, dataDir + "/master.cfg")) masterSaved = t;
}

std::vector<App::ParamRow> App::layoutMaster() {
    std::vector<ParamRow> rows;
    auto groups = curBus().groups();
    masterGroup = std::clamp(masterGroup, 0, (int)groups.size() - 1);
    const int X = 20, W = 1090;
    int y = 186;
    for (int k : groups[masterGroup].params) {
        const Param& p = curBus().params[k];
        ParamRow r; r.index = MASTER_IDX + k;
        if (p.isChoice()) {
            int n = (int)p.choices.size(), bw = 260;
            for (int b = 0; b < n; b++) r.buttons.push_back({X + b * (bw + 10), y + 38, bw, 60});
            r.area = {X, y, W, 104};
            y += 120;
        } else {
            r.area = {X, y, W, 100};
            r.bar = {X, y + 40, W, 48};
            y += 120;
        }
        rows.push_back(r);
    }
    return rows;
}

void App::touchMaster(int x, int y) {
    if (M_BACK.contains(x, y)) {
        if (!busDrums) view = V_MENU;
        else if (busReturn == V_INST) { selTrack = 0; view = V_INST; }
        else view = busReturn;
        return;
    }
    if (M_OFF.contains(x, y) || M_ON.contains(x, y)) { setParamValue(MASTER_IDX + MasterBus::ON, M_ON.contains(x, y) ? 1.f : 0.f); return; }
    if (M_RESET.contains(x, y)) {
        askConfirm(busDrums ? "Remettre le Drum Buss à zéro ?\nRéglages neutres, Drum Buss coupé." : "Remettre la piste master à zéro ?\nRéglages neutres, master coupé.", "Remettre à zéro", [this]() {
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            curBus().reset();
            say(busDrums ? "Drum Buss remis à zéro" : "Piste master remise à zéro");
        });
        return;
    }
    auto groups = curBus().groups();
    for (int g = 0; g < (int)groups.size(); g++)
        if (tabBox(g, (int)groups.size()).contains(x, y)) { masterGroup = g; masterPage = groupFirstPage(g); return; }
    for (auto& row : layoutMaster()) {
        if (!row.area.contains(x, y)) continue;
        if (!row.buttons.empty()) {
            for (size_t b = 0; b < row.buttons.size(); b++)
                if (row.buttons[b].contains(x, y)) setParamValue(row.index, (float)b);
        } else {
            drag = D_PARAM; dragParam = row.index;
            setParamValue(row.index, dsp::clampf((float)(x - row.bar.x) / row.bar.w, 0.f, 1.f));
        }
        return;
    }
}

void App::drawMaster() {
    const auto& P = curBus().params;
    bool on = P[MasterBus::ON].index() == 1;
    mButton(cv, M_BACK, busDrums ? (busReturn == V_INST ? "◀ Drums" : "◀ Retour") : "◀ Menu", false, COL);
    cv.fill(172, 66, 8, 36, on ? COL : OFF);
    cv.text(190, 73, busDrums ? "Drum Buss · Drums" : "Piste master", 3, TEXT);
    mButton(cv, M_OFF, "Coupé", !on, 0xC8C8C8);
    mButton(cv, M_ON, "Actif", on, COL);
    mButton(cv, M_RESET, "Remettre à zéro", false, COL);
    auto groups = curBus().groups();
    for (int g = 0; g < (int)groups.size(); g++) mButton(cv, tabBox(g, (int)groups.size()), groups[g].name, g == masterGroup, COL, 3);
    uint32_t col = on ? COL : OFF;
    for (auto& row : layoutMaster()) {
        const Param& p = P[row.index - MASTER_IDX];
        cv.text(row.area.x, row.area.y + 4, p.name, 3, TEXT);
        if (!row.buttons.empty()) {
            for (size_t b = 0; b < row.buttons.size(); b++) mButton(cv, row.buttons[b], p.choices[b], p.index() == (int)b, col, 3);
            continue;
        }
        cv.focusable(row.area, row.index);
        float v = p.value;
        std::string t = paramText(row.index);
        cv.text(row.area.x + row.area.w - Canvas::textWidth(t, 3), row.area.y + 4, t, 3, TEXT);
        cv.fill(row.bar, PANEL2);
        cv.fill(row.bar.x, row.bar.y, (int)(row.bar.w * v), row.bar.h, col);
        cv.frame(row.bar, LINE);
    }
    // Pied : état et réduction de gain du compresseur (comme l'affichage de JossLink)
    int y = 700;
    if (busDrums) {
        cv.text(20, y, on ? "Actif sur la piste Drums, enregistré avec ce morceau." : "Drum Buss coupé : toucher un réglage l'active.", 2, DIM);
        cv.text(20, y + 40, "La piste master (compresseur, EQ) : MENU → Instruments → Master.", 2, DIM);
        return;
    }
    if (!on) cv.text(20, y, "Master coupé : le son sort tel quel. Toucher un réglage l'active.", 2, DIM);
    else {
        float gr = curBus().gainReductionDb;
        cv.text(20, y, "Actif sur tous les morceaux · réduction du compresseur :", 2, DIM);
        Box m{720, y - 4, 300, 26};
        cv.fill(m, PANEL2);
        int w = (int)std::min(300.f, -gr / 20.f * 300.f);
        cv.fill(m.x + m.w - w, m.y, w, m.h, GOLD);
        char b[24]; std::snprintf(b, sizeof b, "%.1f dB", gr);
        cv.text(1030, y, b, 2, TEXT);
    }
    cv.text(20, y + 40, "Les notes envoyées en MIDI à d'autres appareils ne passent pas par le master.", 2, DIM);
}

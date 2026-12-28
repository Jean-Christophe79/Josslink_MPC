// Section Audio du menu (MENU → Audio) : chaque piste sort par le master (sorties 1-2, par défaut)
// ou par une sortie séparée de la MPC : 3-4 ou 5-6 en stéréo, 3, 4, 5 ou 6 en mono.
// Une piste envoyée ailleurs quitte le master. 5e ligne : la piste audio des morceaux JossLink. Réglage de l'appareil, gardé dans reglages.cfg.
#include "app.h"

namespace {
const uint32_t PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111;
const uint32_t COL = 0x5BD16A;
const Box O_RESET{1040, 62, 230, 56};
const int LX = 260, ROW_Y = 164, ROW_H = 100, BX = 430, BW = 113, BG_ = 8;
Box outBox(int t, int o) { return {BX + o * (BW + BG_), ROW_Y + t * ROW_H, BW, 84}; }
void oButton(Canvas& cv, const Box& r, const std::string& label, bool on, int scale = 3) {
    cv.focusable(r);
    cv.fill(r, on ? COL : PANEL2); cv.frame(r, on ? COL : LINE);
    cv.textCentered(r, label, scale, on ? DARK : TEXT);
}
}  // namespace

void App::touchOuts(int x, int y) {
    if (touchNav(x, y)) return;
    if (O_RESET.contains(x, y)) {
        for (int t = 0; t < NTRACKS; t++) eng.trackOut[t] = Engine::OUT_MASTER;
        eng.audioOut = Engine::OUT_MASTER;
        saveSettings(); say("Tout sort par le master", 1.5f);
        return;
    }
    for (int t = 0; t <= NTRACKS; t++)
        for (int o = 0; o < Engine::OUT_COUNT; o++)
            if (outBox(t, o).contains(x, y)) {
                if (t == NTRACKS) eng.audioOut = o; else eng.trackOut[t] = o;
                saveSettings();
                return;
            }
}

void App::drawOuts() {
    menuSec = SEC_AUDIO;
    drawNav();
    cv.text(LX + 6, 76, "Sorties audio de la MPC", 3, TEXT);
    oButton(cv, O_RESET, "Tout au master", false, 2);
    cv.text(BX, 134, "Master = 1-2", 2, DIM);
    cv.text(BX + 2 * (BW + BG_), 134, "stéréo", 2, DIM);
    cv.text(BX + 3 * (BW + BG_), 134, "mono", 2, DIM);
    for (int t = 0; t < NTRACKS; t++) {
        const Track& tr = track(t);
        int y = ROW_Y + t * ROW_H;
        cv.fill(LX, y, 8, 84, tr.color);
        cv.text(LX + 24, y + 30, tr.name, 3, TEXT);
        int cur = eng.trackOut[t];
        for (int o = 0; o < Engine::OUT_COUNT; o++)
            oButton(cv, outBox(t, o), Engine::outName(o), cur == o, o == 0 ? 2 : 3);
    }
    {   // piste audio des morceaux JossLink (la chanson enregistrée…)
        int y = ROW_Y + NTRACKS * ROW_H;
        cv.fill(LX, y, 8, 84, 0xB0B0B0);
        cv.text(LX + 24, y + 14, "Audio", 3, TEXT);
        cv.text(LX + 24, y + 50, "JossLink", 2, DIM);
        for (int o = 0; o < Engine::OUT_COUNT; o++)
            oButton(cv, outBox(NTRACKS, o), Engine::outName(o), eng.audioOut == o, o == 0 ? 2 : 3);
    }
    int y = 690;
    cv.text(LX + 6, y, "Sortie séparée : la piste quitte le master (compresseur et EQ compris).", 2, DIM);
    cv.text(LX + 6, y + 30, "Volume, coupure et Drum Buss de la piste s'appliquent toujours.", 2, DIM);
    cv.text(LX + 6, y + 60, "Mono : gauche et droite mélangées. Réglage gardé pour tous les morceaux.", 2, DIM);
}

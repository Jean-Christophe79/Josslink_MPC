// Écran de démarrage rétro, gros pixels, construit sur le logo JossLink
// (3 carrés vert / orange / jaune en haut et en bas, « JOSS » et « Link » à la verticale).
#include "app.h"
#include <cmath>

namespace {

const uint32_t GREEN = 0x70AD47, ORANGE = 0xED7D31, YELLOW = 0xFFC000;
const uint32_t LOGO_COLORS[3] = {GREEN, ORANGE, YELLOW};
const uint32_t STRIPES[5] = {0xE04848, 0xED7D31, 0xFFC000, 0x70AD47, 0x4AA3DF};

// Mise en page du logo, calée sur une grille de 8 pixels.
const int SQ = 128, GAP = 16, LX = 432;
const int TOP_Y = 64, TEXT_Y = 208, BOT_Y = 336;
const int JOSS_SCALE = 16, LINK_SCALE = 5;

uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }

// Carré qui apparaît en « fondu de pixels » : cases de 16 px allumées au hasard.
void dissolveSquare(Canvas& cv, int x, int y, uint32_t c, float p, int seed) {
    if (p <= 0.f) return;
    const int CELL = 16, N = SQ / CELL;
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++)
            if (p >= 1.f || (hash(seed * 977 + j * N + i) & 1023) / 1024.f < p)
                cv.fill(x + i * CELL, y + j * CELL, CELL, CELL, c);
}

// Texte tourné d'un quart de tour (lecture de haut en bas), comme « Link » sur le logo.
void verticalText(Canvas& cv, int x, int y, const std::string& s, int scale, uint32_t c) {
    int cy = y;
    for (uint32_t cp : decodeUtf8(s)) {
        const uint8_t* rows = glyphRows(cp);
        for (int r = 0; r < 7; r++)
            for (int b = 0; b < 5; b++)
                if (rows[r] & (0x10 >> b)) cv.fill(x + (6 - r) * scale, cy + b * scale, scale, scale, c);
        cy += 6 * scale;
    }
}

}  // namespace

bool App::booting() const { return startChoice || (!bootDone && time - bootT0 < BOOT_SECONDS); }

// ---------------------------------------------------------------- choix au démarrage (dual boot)

namespace {
const Box CH_SEQ{90, 250, 520, 300}, CH_AKAI{670, 250, 520, 300};
}

void App::pickStart(bool akai) {
    startChoice = false;
    bootT0 = time;            // l'animation de démarrage commence maintenant
    if (akai) switchToAkai();
}

void App::switchToAkai() {
    if (!onAkai) { say("Seulement sur la MPC", 2.f); return; }
    saveNow();
    onAkai();
}

void App::powerButton() {
    if (poweringOff) return;
    if (startChoice) pickStart(false);
    askConfirm("Éteindre la MPC ?\nLe morceau est enregistré avant.", "Éteindre", [this]() {
        if (!onPowerOff) { say("Seulement sur la MPC", 2.f); return; }
        saveNow();
        poweringOff = true;
        onPowerOff();
    });
}

void App::touchStartChoice(int x, int y) {
    if (CH_AKAI.contains(x, y)) pickStart(true);
    else pickStart(false);    // n'importe où ailleurs : MPCSeq
}

void App::drawStartChoice() {
    cv.clear(0x000000);
    for (int i = 0; i < 3; i++) {   // les carrés du logo, en petit
        cv.fill(560 + i * 56, 60, 44, 44, LOGO_COLORS[i]);
        cv.fill(560 + i * 56, 640, 44, 44, LOGO_COLORS[i]);
    }
    cv.textCentered({0, 140, W, 60}, "Démarrer sur…", 5, 0xE8E8E8);
    int left = (int)std::ceil(std::max(0.f, choiceLeft));
    cv.fill(CH_SEQ, GREEN);
    cv.textCentered({CH_SEQ.x, CH_SEQ.y + 70, CH_SEQ.w, 80}, "JossLink", 7, 0x000000);
    cv.textCentered({CH_SEQ.x, CH_SEQ.y + 190, CH_SEQ.w, 40}, "dans " + std::to_string(left) + " s", 3, 0x000000);
    // la barre se vide pendant le compte à rebours
    int bw = (int)(CH_SEQ.w * std::max(0.f, choiceLeft) / std::max(0.01f, choiceTotal));
    cv.fill(CH_SEQ.x, CH_SEQ.y + CH_SEQ.h - 16, bw, 16, YELLOW);
    cv.fill(CH_AKAI, 0x2C2C2C);
    cv.frame(CH_AKAI, 0x8A8A8A);
    cv.textCentered({CH_AKAI.x, CH_AKAI.y + 70, CH_AKAI.w, 80}, "Logiciel Akai", 5, 0xE8E8E8);
    cv.textCentered({CH_AKAI.x, CH_AKAI.y + 190, CH_AKAI.w, 40}, "ou bouton MENU", 3, 0x8A8A8A);
    cv.textCentered({0, 580, W, 30}, "Un pad ou un autre bouton : JossLink tout de suite.", 2, 0x8A8A8A);
}

void App::drawBoot() {
    float t = time - bootT0;
    cv.clear(0x000000);

    // 1. « Chargement » : bandes de couleur qui défilent, comme un vieil ordinateur 8 bits.
    if (t < 0.6f) {
        int frame = (int)(t * 30.f);
        for (int y = 0; y < H; y += 8) {
            uint32_t h = hash((uint32_t)(y / 8 + frame * 131));
            uint32_t c = STRIPES[h % 5];
            cv.fill(0, y, W, 8, (h >> 8) % 3 ? scaleColor(c, 0.25f + 0.5f * ((h >> 12) % 4) / 3.f) : 0);
        }
        return;
    }

    // 2. Les six carrés du logo, un par un.
    for (int k = 0; k < 6; k++) {
        int col = k % 3, row = k / 3;
        float p = (t - 0.6f - k * 0.12f) / 0.25f;
        dissolveSquare(cv, LX + col * (SQ + GAP), row ? BOT_Y : TOP_Y, LOGO_COLORS[col], p, k + 1);
    }

    // 3. « JOSS » lettre par lettre, puis « Link ».
    const char* joss[4] = {"J", "O", "S", "S"};
    for (int i = 0; i < 4; i++)
        if (t > 1.35f + i * 0.1f) cv.text(LX + i * 6 * JOSS_SCALE, TEXT_Y, joss[i], JOSS_SCALE, 0xFFFFFF);
    if (t > 1.8f) verticalText(cv, LX + 4 * 6 * JOSS_SCALE - JOSS_SCALE + 14, TEXT_Y - 2, "Link", LINK_SCALE, 0xFFFFFF);

    // 4. Bandes arc-en-ciel qui balaient l'écran.
    float sweep = (t - 1.9f) / 0.35f;
    if (sweep > 0.f) {
        int wpx = (int)(W * std::fmin(1.f, sweep)) / 8 * 8;
        for (int b = 0; b < 5; b++) cv.fill(0, 488 + b * 8, wpx, 8, STRIPES[b]);
    }

    // 5. Le nom, puis « PRÊT. » et le curseur qui clignote.
    if (t > 2.3f) {
        std::string name = "JossLink";
        cv.text((W - Canvas::textWidth(name, 8)) / 2, 552, name, 8, 0xFFFFFF);
    }
    if (t > 2.45f) {
        std::string sub = "Séquenceur · Sampler · MIDI";
        cv.text((W - Canvas::textWidth(sub, 3)) / 2, 632, sub, 3, 0x8A8A8A);
    }
    if (t > 2.65f) {
        std::string credit = "Une création de Jean-JC";
        cv.text((W - Canvas::textWidth(credit, 3)) / 2, 676, credit, 3, 0xFFFFFF);
    }
    if (t > 3.2f) {
        int x = LX + cv.text(LX, 736, "Prêt.", 4, YELLOW) + 8;
        if (std::fmod(t, 0.5f) < 0.25f) cv.fill(x, 736, 20, 28, YELLOW);
    }

    // Lignes de balayage discrètes, pour l'effet écran cathodique.
    uint32_t* p = cv.pixels();
    for (int y = 1; y < H; y += 2)
        for (int x = 0; x < W; x++) p[y * W + x] = scaleColor(p[y * W + x], 0.82f);
}

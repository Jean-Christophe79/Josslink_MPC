// Les trois musiciens du groupe, en gros pixels et couleurs de vieil ordinateur : ils jouent en bas de l'écran concert.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
// Palette 8 bits (27 couleurs : chaque composante à 0, 128 ou 255).
const uint32_t K = 0x000000, BBLU = 0x0000FF, RED = 0x800000,
               BRED = 0xFF0000, HOT = 0xFF0080, BMAG = 0xFF00FF, GRN = 0x008000, YEL = 0x808000,
               GRY = 0x808080, ORA = 0xFF8000, SKIN = 0xFF8080, PMAG = 0xFF80FF, BCYN = 0x00FFFF,
               BYEL = 0xFFFF00, LIME = 0x80FF00, WHT = 0xFFFFFF;
const int GW = 213, GH = 124;   // grille de gros pixels
const int NONE = -1;

struct Grid {
    int w, h;
    std::vector<int> c;
    Grid(int w_ = GW, int h_ = GH) : w(w_), h(h_), c(w_ * h_, NONE) {}
    void set(int x, int y, uint32_t col) { if (x >= 0 && y >= 0 && x < w && y < h) c[y * w + x] = (int)col; }
    int at(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h ? c[y * w + x] : NONE; }
    void rect(int x, int y, int w, int h, uint32_t col) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) set(x + i, y + j, col); }
    // Trait épais de (x0,y0) à (x1,y1).
    void line(int x0, int y0, int x1, int y1, int t, uint32_t col) {
        int n = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
        for (int k = 0; k <= n; k++) {
            int x = x0 + (n ? (x1 - x0) * k / n : 0), y = y0 + (n ? (y1 - y0) * k / n : 0);
            rect(x - t / 2, y - t / 2, t, t, col);
        }
    }
    // Tête ronde : rectangle aux coins rognés.
    void blob(int x, int y, int w, int h, uint32_t col) {
        rect(x + 2, y, w - 4, 1, col); rect(x + 1, y + 1, w - 2, 1, col);
        rect(x, y + 2, w, h - 4, col);
        rect(x + 1, y + h - 2, w - 2, 1, col); rect(x + 2, y + h - 1, w - 4, 1, col);
    }
};

// ---------------------------------------------------------------- les musiciens

// Bassiste : gros et grand, chauve, lunettes rigolotes.
void bassist(Grid& g, int cx, int fy, int f) {
    int b = f % 2;                                // tête et buste qui dodelinent
    int tap = f == 2 ? 1 : 0;                     // le pied droit bat la mesure
    // jambes (jean) et rangers
    g.rect(cx - 10, fy - 26, 8, 23, BBLU);
    g.rect(cx + 2, fy - 26 - tap, 8, 23, BBLU);
    g.rect(cx - 12, fy - 4, 10, 4, RED);
    g.rect(cx + 2, fy - 4 - tap, 10, 4, RED);
    fy -= 9;                                      // grand : le haut du corps est plus haut
    // buste rond (tee-shirt blanc, rond rouge dessus)
    int yT = fy - 37 + b;
    g.rect(cx - 11, yT, 22, 2, WHT);
    g.rect(cx - 13, yT + 2, 26, 12, WHT);
    g.rect(cx - 15, yT + 14, 30, 7, WHT);       // le ventre
    g.blob(cx - 3, yT + 4, 6, 6, BRED);
    g.rect(cx - 1, yT + 5, 2, 4, WHT);
    // tête chauve
    int yH = yT - 14;
    g.blob(cx - 7, yH, 14, 15, SKIN);
    g.rect(cx - 8, yH + 6, 1, 3, SKIN); g.rect(cx + 7, yH + 6, 1, 3, SKIN);   // oreilles
    g.rect(cx - 4, yH + 2, 3, 1, WHT);                                         // le crâne qui brille
    // lunettes rigolotes : grosses montures qui changent de couleur
    uint32_t fr = f % 2 ? BYEL : BMAG;
    g.rect(cx - 7, yH + 5, 6, 5, fr); g.rect(cx + 1, yH + 5, 6, 5, fr);
    g.rect(cx - 6, yH + 6, 4, 3, BCYN); g.rect(cx + 2, yH + 6, 4, 3, BCYN);
    g.rect(cx - 1, yH + 6, 2, 1, fr);
    g.rect(cx - 5, yH + 6, 1, 1, WHT); g.rect(cx + 3, yH + 6, 1, 1, WHT);
    // bouche : sourire, ouverte une image sur deux
    g.rect(cx - 3, yH + 11, 6, 1, RED);
    if (f == 1 || f == 3) g.rect(cx - 2, yH + 12, 4, 1, RED);
    // basse : corps rouge à la hanche, manche vers la droite
    int bx = cx - 4, by = fy - 22 + b;
    g.blob(bx - 8, by - 5, 15, 10, ORA);
    g.rect(bx - 6, by + 2, 5, 2, BYEL);
    g.rect(bx - 4, by - 2, 6, 2, K);              // micro
    g.line(bx + 5, by - 2, cx + 27, fy - 37 + b, 2, YEL);
    g.rect(cx + 26, fy - 40 + b, 4, 4, RED);      // tête du manche
    // bras droit qui pince les cordes
    int px = f % 2 ? 1 : -1;
    g.line(cx - 13, yT + 3, cx - 15, yT + 12, 4, SKIN);
    g.line(cx - 15, yT + 12, bx - 1 + px, by - 1 + (f % 2), 3, SKIN);
    g.rect(cx - 15, yT + 2, 4, 3, WHT);           // manche du tee-shirt
    // bras gauche sur le manche (la main monte et descend)
    static const int slide[4] = {0, 4, 8, 4};
    int hx = cx + 12 + slide[f], hy = fy - 29 + b - slide[f] * 10 / 22;
    g.line(cx + 12, yT + 3, cx + 17, yT + 12, 4, SKIN);
    g.line(cx + 17, yT + 12, hx, hy, 3, SKIN);
    g.rect(cx + 11, yT + 2, 4, 3, WHT);
    g.rect(hx - 1, hy - 2, 3, 3, SKIN);
}

// Chanteur : grand, brun, en kilt, crâne rasé sur les côtés, cheveux sur le dessus.
void singer(Grid& g, int cx, int fy, int f) {
    int b = f % 2;
    // rangers noires (lacets blancs), chaussettes hautes, jambes nues
    g.rect(cx - 8, fy - 6, 7, 6, K); g.rect(cx + 1, fy - 6, 7, 6, K);
    g.rect(cx - 5, fy - 5, 1, 1, WHT); g.rect(cx + 4, fy - 5, 1, 1, WHT);
    g.rect(cx - 7, fy - 15, 5, 9, WHT); g.rect(cx + 2, fy - 15, 5, 9, WHT);
    g.rect(cx - 7, fy - 15, 5, 1, BRED); g.rect(cx + 2, fy - 15, 5, 1, BRED);
    g.rect(cx - 7, fy - 24, 5, 9, SKIN); g.rect(cx + 2, fy - 24, 5, 9, SKIN);
    // kilt écossais (les plis bougent)
    int sw = f == 1 ? 1 : f == 3 ? -1 : 0;
    int kt = fy - 35 + b;
    for (int y = kt; y < fy - 23; y++) {
        int row = y - kt, half = 9 + row / 4;
        for (int x = cx - half + (row > 6 ? sw : 0); x <= cx + half + (row > 6 ? sw : 0); x++) {
            bool v = (x - cx + 40) % 5 == 0, h = row % 4 == 1;
            g.set(x, y, v && h ? K : v || h ? GRN : BRED);
        }
    }
    g.rect(cx - 2, kt + 2, 4, 4, WHT); g.rect(cx - 1, kt + 3, 2, 1, GRY);   // sporran
    // buste : veste en cuir noire ouverte, tee-shirt blanc, clous
    int yT = fy - 56 + b;
    g.rect(cx - 9, yT, 18, 21, K);
    g.rect(cx - 2, yT + 2, 4, 19, WHT);
    g.rect(cx - 9, yT, 18, 1, GRY);
    for (int k = 0; k < 4; k++) { g.set(cx - 7, yT + 3 + k * 4, GRY); g.set(cx + 6, yT + 3 + k * 4, GRY); }
    // tête (un peu levée quand il crie)
    int yH = yT - 15;
    g.rect(cx - 2, yT - 2, 4, 2, SKIN);
    g.blob(cx - 6, yH, 12, 14, SKIN);
    // côtés rasés : la peau, avec quelques points de repousse
    const int stub[5][2] = {{-5, 0}, {-6, 2}, {-5, 4}, {-6, 6}, {-5, 7}};
    for (auto& d : stub) { g.set(cx + d[0], yH + d[1], RED); g.set(cx - 1 - d[0], yH + d[1], RED); }
    g.rect(cx - 4, yH - 2, 8, 4, RED);                                      // cheveux bruns sur le dessus
    g.rect(cx - 3, yH - 3, 6, 1, RED);
    g.rect(cx - 2, yH - 4 - (f % 2), 4, 1 + (f % 2), RED);                 // la mèche qui saute
    g.rect(cx - 3, yH - 2, 1, 3, K); g.rect(cx, yH - 2, 1, 3, K); g.rect(cx + 2, yH - 1, 1, 2, K);
    // visage : sourcils, yeux, bouche qui chante
    g.rect(cx - 4, yH + 4, 3, 1, RED); g.rect(cx + 1, yH + 4, 3, 1, RED);
    g.rect(cx - 3, yH + 6, 1, 2, K); g.rect(cx + 2, yH + 6, 1, 2, K);
    if (f % 2 == 0) { g.rect(cx - 2, yH + 9, 4, 4, K); g.rect(cx - 1, yH + 11, 2, 1, BRED); }
    else g.rect(cx - 1, yH + 10, 2, 2, K);
    // bras droit : le micro à la bouche
    g.line(cx - 9, yT + 2, cx - 13, yT + 10, 4, K);
    g.line(cx - 13, yT + 10, cx - 6, yT - 2 + b, 3, K);
    g.rect(cx - 7, yT - 4 + b, 3, 3, SKIN);
    g.rect(cx - 6, yT - 1 + b, 2, 5, GRY);                                 // manche du micro
    g.blob(cx - 7, yH + 8, 4, 4, GRY);                                     // grille du micro
    g.set(cx - 6, yH + 9, WHT);
    // bras gauche : poing levé une image sur deux
    if (f % 2) {
        g.line(cx + 9, yT + 2, cx + 13, yT - 8, 4, K);
        g.line(cx + 13, yT - 8, cx + 14, yT - 17, 3, K);
        g.rect(cx + 12, yT - 21, 4, 4, SKIN);
    } else {
        g.line(cx + 9, yT + 2, cx + 13, yT + 12, 4, K);
        g.line(cx + 13, yT + 12, cx + 12, yT + 19, 3, K);
        g.rect(cx + 11, yT + 19, 3, 3, SKIN);
    }
}

// Guitariste : taille normale, tee-shirt vert, pantalon rose moulant, cheveux châtains, bouc.
void guitarist(Grid& g, int cx, int fy, int f) {
    int jump = f == 2 ? 3 : 0;                    // un petit saut
    fy -= jump;
    int b = f % 2;
    // baskets blanches, jambes moulées de rose, écartées
    g.rect(cx - 11, fy - 4, 7, 4, WHT); g.rect(cx + 5, fy - 4, 7, 4, WHT);
    g.line(cx - 7, fy - 4, cx - 4, fy - 26, 4, HOT);
    g.line(cx + 8, fy - 4, cx + 4, fy - 26, 4, HOT);
    g.rect(cx - 6, fy - 20, 1, 6, PMAG);          // reflets du tissu
    // buste, ceinture et boucle
    int yT = fy - 46 + b;
    g.rect(cx - 7, yT, 14, 20, GRN);
    g.rect(cx - 7, yT, 1, 20, LIME); g.rect(cx + 6, yT, 1, 20, GRN);
    g.rect(cx - 3, yT, 6, 1, LIME);              // col
    g.rect(cx - 7, fy - 27 + b, 14, 2, K);
    g.rect(cx - 1, fy - 27 + b, 3, 2, BYEL);
    // tête, cheveux châtains en bataille, bouc
    int yH = yT - 15;
    g.rect(cx - 2, yT - 2, 4, 2, SKIN);
    g.blob(cx - 6, yH, 12, 14, SKIN);
    g.rect(cx - 7, yH - 2, 14, 5, RED);
    g.rect(cx - 7, yH + 3, 2, 6, RED); g.rect(cx + 5, yH + 3, 2, 6, RED);
    g.set(cx - 5, yH - 3, RED); g.set(cx - 1, yH - 4, RED); g.set(cx + 3, yH - 3, RED); g.set(cx + 1, yH - 3, RED);
    g.rect(cx - 4, yH - 1, 3, 1, ORA);            // reflet
    g.rect(cx - 3, yH + 5, 2, 2, K); g.rect(cx + 1, yH + 5, 2, 2, K);
    g.rect(cx - 3, yH + 8, 6, 1, RED);            // moustache
    g.rect(cx - 3, yH + 9, 1, 3, RED); g.rect(cx + 2, yH + 9, 1, 3, RED);
    g.rect(cx - 2, yH + 10, 4, 1, K);             // bouche
    g.rect(cx - 1, yH + 12, 2, 3, RED);           // bouc pointu
    // guitare jaune : corps à la hanche, manche vers la droite
    int gx = cx - 3, gy = fy - 27 + b;
    g.blob(gx - 7, gy - 4, 13, 10, BYEL);
    g.rect(gx - 4, gy - 1, 5, 1, K); g.rect(gx - 4, gy + 2, 5, 1, K);
    g.rect(gx + 1, gy + 3, 3, 2, WHT);
    g.line(gx + 5, gy - 1, cx + 24, fy - 41 + b, 2, YEL);
    g.rect(cx + 23, fy - 44 + b, 3, 4, K);
    // bras droit : gratte (haut / bas)
    int sy = f % 2 ? 3 : -2;
    g.line(cx - 7, yT + 2, cx - 11, yT + 10, 4, SKIN);
    g.line(cx - 11, yT + 10, gx - 2, gy + sy, 3, SKIN);
    g.rect(cx - 10, yT + 1, 4, 4, GRN);          // manche courte
    g.rect(gx - 3, gy + sy - 1, 3, 3, SKIN);
    // bras gauche sur le manche
    int hx = cx + 15 + (f == 3 ? 3 : 0), hy = fy - 36 + b - (f == 3 ? 1 : 0);
    g.line(cx + 7, yT + 2, cx + 11, yT + 10, 4, SKIN);
    g.line(cx + 11, yT + 10, hx, hy, 3, SKIN);
    g.rect(cx + 6, yT + 1, 4, 4, GRN);
    g.rect(hx - 1, hy - 2, 3, 3, SKIN);
}

// ---------------------------------------------------------------- le décor


}  // namespace

// Le groupe en bas de l'écran concert : la même scène en plus petit (gros pixels de p), sur toute la largeur,
// les trois musiciens écartés, des projecteurs aux couleurs de chacun. Bouge à la croche, au tempo réglé
// (calé sur les temps pendant la lecture).
void App::drawBand(int x0, int y0, int w, int h, int p) {
    int gw = w / p, gh = h / p;
    int f = 0;                                    // à l'arrêt, le groupe attend
    float bpm = std::max(1.f, eng.song.bpm), e = bpm;
    while (e < 60.f) e *= 2.f;
    while (e > 180.f) e /= 2.f;
    if (eng.isPlaying()) f = (int)((double)eng.currentTick() * e / bpm / (PPQ / 2)) % 4;
    Grid bg(gw, gh), fg(gw, gh);
    const int fy = gh - 3;                        // les pieds sur le plancher
    const int cx[3] = {gw / 6 + 2, gw / 2, gw * 5 / 6 - 4};
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            if (y >= fy) bg.set(x, y, y == fy ? BYEL : (x + (y - fy) * 13) % 23 == 0 ? K : YEL);   // plancher ; pas de mur
        }
    bassist(fg, cx[0], fy, f);
    singer(fg, cx[1], fy, (f + 1) % 4);
    guitarist(fg, cx[2], fy, (f + 2) % 4);
    for (int k = 0; k < 4 && eng.isPlaying(); k++) {   // notes qui montent (seulement quand ça joue)
        int x = gw * (k * 2 + 1) / 8 + (k % 2 ? f : -f), y = fy - 50 - ((f + k) % 4) * 5;
        uint32_t c = k % 2 ? BYEL : BCYN;
        fg.rect(x, y, 3, 2, c); fg.rect(x + 2, y - 6, 1, 6, c); fg.rect(x + 3, y - 6, 2, 1, c);
    }
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            int c = fg.at(x, y);
            if (c == NONE) {
                if (fg.at(x - 1, y) != NONE || fg.at(x + 1, y) != NONE || fg.at(x, y - 1) != NONE || fg.at(x, y + 1) != NONE) c = (int)K;
                else c = bg.at(x, y);
            }
            if (c == NONE) continue;              // transparent : le fond de l'écran
            uint32_t col = (uint32_t)c;
            cv.fill(x0 + x * p, y0 + y * p, p, p - 1, col);
            cv.fill(x0 + x * p, y0 + y * p + p - 1, p, 1, (col >> 1) & 0x7F7F7F);
        }
}

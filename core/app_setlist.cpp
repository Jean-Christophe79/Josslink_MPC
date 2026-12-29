// Setlist en live : le bandeau du morceau en cours (Session et Arrangement), la grille de tous les
// morceaux, et le changement de morceau (◀ ▶ du bandeau, case de la grille, SHIFT + flèches de scène).
#include "app.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

const uint32_t PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A;
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A8A, GREEN = 0x5BD16A, ACCENT = 0xF0A030, ALONE = 0x4AA3E0;

const int ARROW_W = 96;
Box prevBox(const Box& b) { return {b.x, b.y, ARROW_W, b.h}; }
Box nextBox(const Box& b) { return {b.x + b.w - ARROW_W, b.y, ARROW_W, b.h}; }
Box titleBox(const Box& b) { return {b.x + ARROW_W + 6, b.y, b.w - 2 * ARROW_W - 12, b.h}; }

// Morceau seul : son titre, et « Ouvrir… ».
Box aloneOpen(const Box& b) { return {b.x + b.w - 180, b.y, 180, b.h}; }
Box aloneTitle(const Box& b) { return {b.x, b.y, b.w - 188, b.h}; }

// Grille : 4 colonnes × 4 rangées par page, sous la barre du haut.
const int G_COLS = 4, G_ROWS = 4, G_PER = G_COLS * G_ROWS;
const int G_X = 10, G_Y = 128, G_W = 1260, G_TILE_H = 140, G_GAP = 8;
const Box G_CLOSE{1070, 62, 200, 56}, G_PREV{650, 62, 200, 56}, G_NEXT{860, 62, 200, 56}, G_CONCERT{440, 62, 200, 56};
Box tileBox(int k) {
    int c = k % G_COLS, r = k / G_COLS, w = (G_W - (G_COLS - 1) * G_GAP) / G_COLS;
    return {G_X + c * (w + G_GAP), G_Y + r * (G_TILE_H + G_GAP), w, G_TILE_H};
}

void arrowButton(Canvas& cv, const Box& r, bool left, bool enabled) {
    cv.focusable(r);
    cv.fill(r, enabled ? PANEL2 : PANEL);
    cv.frame(r, LINE);
    uint32_t c = enabled ? TEXT : LINE;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, h = std::min(r.h - 20, 30);
    for (int i = 0; i < h / 2 + 1; i++) {   // triangle
        int len = (h / 2 - i) * 2 + 1, x = left ? cx + h / 4 - i : cx - h / 4 + i;   // pointe à gauche ou à droite
        cv.fill(x, cy - len / 2, 1, len, c);
    }
}

}  // namespace

// « 03_Utopie » → « Utopie » : la place dans la setlist est déjà affichée à côté
static std::string bareTitle(const std::string& rel) {
    std::string t = lib::title(rel);
    size_t k = 0;
    while (k < t.size() && std::isdigit((unsigned char)t[k])) k++;
    if (k > 0 && k < t.size() && (t[k] == '_' || t[k] == ' ' || t[k] == '-' || t[k] == '.')) {
        size_t e = k + 1;
        while (e < t.size() && t[e] == ' ') e++;
        if (e < t.size()) t = t.substr(e);
    }
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t;
}

std::string App::songTitle(int i) const {
    return i < 0 || i >= (int)slLive.songs.size() ? std::string() : bareTitle(slLive.songs[i]);
}

std::string App::openTitle() const { return slActive ? songTitle(slIdx) : bareTitle(projectName); }

// Morceau choisi (bandeau, grille, boutons) : pendant que le morceau joue il est « ensuite » (il partira
// à la fin) ; à l'arrêt il se charge tout de suite, en restant sur l'écran où l'on est.
void App::chooseSong(int n) {
    if (!slActive) return;
    if (n < 0) { say("Premier morceau de la setlist"); return; }
    if (n >= (int)slLive.songs.size()) { say("Fin de la setlist"); return; }
    slGrid = false;
    if (eng.isPlaying() && eng.songMode()) {
        if (n == slIdx) { slNext = -1; say("On reste sur « " + songTitle(n) + " »"); return; }
        slNext = n;
        say("Ensuite : " + songTitle(n));
        return;
    }
    int back = view == V_ARR ? V_ARR : V_SESSION;
    if (loadSetlistSong(n)) {
        view = back;
        say(std::to_string(n + 1) + "/" + std::to_string(slLive.songs.size()) + " · " + songTitle(n), 1.5f);
    }
}

void App::songStep(int dir) {
    int from = slNext >= 0 && eng.isPlaying() && eng.songMode() ? slNext : slIdx;
    chooseSong(from + dir);
}

void App::drawSetlistBar(const Box& b) {
    if (!slActive) {   // morceau seul
        Box t = aloneTitle(b), op = aloneOpen(b);
        cv.focusable(t);
        cv.fill(t, 0x16232E); cv.frame(t, ALONE);
        cv.text(t.x + 14, t.y + 7, "Morceau seul", 3, ALONE);
        int px = t.x + 14 + Canvas::textWidth("Morceau seul", 3) + 18;
        std::string bpm = std::to_string((int)std::lround(eng.song.bpm)) + " BPM";
        int bw = Canvas::textWidth(bpm, 2);
        cv.fitted(px, t.y + 7, t.x + t.w - px - bw - 24, openTitle(), 3, TEXT);
        cv.text(t.x + t.w - bw - 10, t.y + 10, bpm, 2, DIM);
        cv.text(px, t.y + t.h - 21, "Aucune setlist ouverte", 2, DIM);
        cv.focusable(op);
        cv.fill(op, PANEL2); cv.frame(op, LINE);
        cv.textCentered(op, "Ouvrir…", 2, TEXT);
        return;
    }
    int n = (int)slLive.songs.size();
    arrowButton(cv, prevBox(b), true, slIdx > 0 || slNext >= 0);
    arrowButton(cv, nextBox(b), false, setlistNextIndex() >= 0 || slIdx + 1 < n);
    Box t = titleBox(b);
    cv.focusable(t);
    cv.fill(t, 0x2A2416);
    cv.frame(t, ACCENT);
    // 1re ligne : position, titre, tempo ; 2e : le morceau suivant (clignote s'il a été choisi)
    std::string pos = std::to_string(slIdx + 1) + "/" + std::to_string(n);
    int px = t.x + 12;
    cv.text(px, t.y + 7, pos, 3, ACCENT);
    px += Canvas::textWidth(pos, 3) + 18;
    char bpm[16];
    std::snprintf(bpm, sizeof bpm, "%d BPM", (int)std::lround(eng.song.bpm));
    int bw = Canvas::textWidth(bpm, 2);
    bool wide = t.h >= 50;
    cv.textFit({px, t.y + 3, t.x + t.w - px - bw - 20, wide ? 28 : t.h - 6}, openTitle(), 3, TEXT);
    cv.text(t.x + t.w - bw - 10, t.y + 10, bpm, 2, DIM);
    if (wide) {
        int nx = setlistNextIndex();
        bool armed = slNext >= 0 && eng.isPlaying();
        bool blink = std::fmod(time, 0.8f) < 0.5f;
        std::string next = nx < 0 ? "Dernier morceau" : (armed ? "Ensuite : " : "Suivant : ") + songTitle(nx);
        if (!armed || blink) cv.textFit({px, t.y + t.h - 21, t.w - (px - t.x) - 10, 18}, next, 2, armed ? ACCENT : DIM);
    }
}

bool App::touchSetlistBar(const Box& b, int x, int y) {
    if (!b.contains(x, y)) return false;
    if (!slActive) { enterMenu(aloneOpen(b).contains(x, y) ? SEC_SONGS : SEC_SET); return true; }
    if (prevBox(b).contains(x, y)) songStep(-1);
    else if (nextBox(b).contains(x, y)) songStep(1);
    else { slGrid = true; slGridPage = slIdx / G_PER; }
    return true;
}

void App::drawSetlistGrid() {
    cv.fill(0, 52, W, H - 52, 0x161616);   // sous la barre du haut
    int n = (int)slLive.songs.size(), pages = std::max(1, (n + G_PER - 1) / G_PER);
    slGridPage = std::clamp(slGridPage, 0, pages - 1);
    cv.textFit({14, 62, G_CONCERT.x - 24, 56}, lib::title(slLive.name) + " : touche un morceau", 3, TEXT);
    auto btn = [&](const Box& r, const std::string& s, bool on) {
        cv.focusable(r);
        cv.fill(r, on ? PANEL2 : PANEL);
        cv.frame(r, LINE);
        cv.textCentered(r, s, 2, on ? TEXT : LINE);
    };
    if (pages > 1) {
        btn(G_PREV, "◀ Page", slGridPage > 0);
        btn(G_NEXT, "Page ▶", slGridPage + 1 < pages);
    }
    btn(G_CLOSE, "Fermer", true);
    cv.focusable(G_CONCERT);
    cv.fill(G_CONCERT, 0x4A3A10); cv.frame(G_CONCERT, 0xFFD23F);
    cv.textCentered(G_CONCERT, "Concert", 2, 0xFFD23F);
    bool playing = eng.isPlaying() && eng.songMode();
    bool blink = std::fmod(time, 0.8f) < 0.5f;
    for (int k = 0; k < G_PER; k++) {
        int i = slGridPage * G_PER + k;
        if (i >= n) break;
        Box r = tileBox(k);
        bool cur = i == slIdx, next = i == slNext && playing;
        cv.focusable(r);
        cv.fill(r, cur ? 0x2F5A35 : PANEL2);
        cv.frame(r, next && blink ? ACCENT : cur ? GREEN : LINE, next || cur ? 4 : 1);
        cv.text(r.x + 14, r.y + 12, std::to_string(i + 1), 4, cur ? GREEN : next ? ACCENT : DIM);
        if (cur) cv.text(r.x + r.w - 14 - Canvas::textWidth(playing ? "joue" : "chargé", 2), r.y + 16, playing ? "joue" : "chargé", 2, GREEN);
        else if (next) cv.text(r.x + r.w - 14 - Canvas::textWidth("ensuite", 2), r.y + 16, "ensuite", 2, ACCENT);
        cv.textFit({r.x + 14, r.y + 52, r.w - 28, r.h - 60}, songTitle(i), 3, cur ? 0xFFFFFF : TEXT);
    }
}

void App::touchSetlistGrid(int x, int y) {
    int n = (int)slLive.songs.size(), pages = std::max(1, (n + G_PER - 1) / G_PER);
    if (G_CLOSE.contains(x, y)) { slGrid = false; return; }
    if (G_CONCERT.contains(x, y)) { slGrid = false; concert = true; if (view != V_ARR) view = V_SESSION; return; }
    if (pages > 1 && G_PREV.contains(x, y)) { slGridPage = std::max(0, slGridPage - 1); return; }
    if (pages > 1 && G_NEXT.contains(x, y)) { slGridPage = std::min(pages - 1, slGridPage + 1); return; }
    for (int k = 0; k < G_PER; k++) {
        int i = slGridPage * G_PER + k;
        if (i < n && tileBox(k).contains(x, y)) { chooseSong(i); return; }
    }
}

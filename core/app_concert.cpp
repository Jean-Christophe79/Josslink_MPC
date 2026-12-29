// MPCSeq — écran concert : rien à régler, juste l'essentiel en gros, et le groupe qui joue en bas.
//  - en haut : la setlist, le tempo, la lecture ;
//  - le morceau en cours, en gros, avec son mode (Session ou Arrangement : toucher pour changer) ;
//  - dessous, la note du morceau (« en mi, penser au kazoo ») : toucher pour l'écrire, enregistrée avec lui ;
//  - à gauche, la liste des morceaux, qui défile (toucher, ou molette + appui : chargé, ou joué ensuite en lecture) ;
//  - à droite, les scènes (Session : celle qui joue en brillance ; Arrangement : la suite des scènes sur une ligne,
//    avec le curseur) ; dessous, les trois musiciens de l'écran secret, qui jouent au tempo pendant la lecture.
// PLAY, STOP, PLAY START, les pads, les footswitchs et les attributions MIDI marchent toujours.
// MAIN ou MENU : retour (entrée : SHIFT + TAP, avec ou sans setlist, ou « Concert » dans la grille des morceaux).
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
const uint32_t BG = 0x0C0C0C, TEXT = 0xF2F2F2, DIM = 0x7A7A7A, GOLD = 0xFFD23F, GREEN = 0x5BD16A,
               ORANGE = 0xED7D31, ROW = 0x1A1A1A, CUR = 0x2F5A35, BLUE = 0x4FC3F7;
uint32_t bright(uint32_t c) {   // mélange avec du blanc
    uint32_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return (r + 255) / 2 << 16 | (g + 255) / 2 << 8 | (b + 255) / 2;
}
uint32_t dark(uint32_t c) { return (c >> 1) & 0x7F7F7F; }
const Box C_MODE{24, 160, 330, 56};
const Box C_SETLIST{12, 6, 780, 60};   // le nom de la setlist : toucher pour en charger une autre
// À gauche, la liste des morceaux (une colonne, qui défile) ; à droite, les scènes puis le groupe.
const Box C_MEMO{16, 224, 780, 72};   // la note du morceau
const int L_X = 16, L_Y = 322, L_W = 780, L_H = 39, L_ROWS = 12;
const int R_X = 812, R_W = 456, R_Y = 228;
const int BAND_Y = 488, BAND_H = 312, BAND_P = 3;
Box songBox(int k) { return {L_X, L_Y + k * L_H, L_W, L_H - 4}; }
}  // namespace

// Première ligne affichée : le morceau visé (molette) ou en cours reste visible, avec une ligne d'avance.
int App::concertFirst() {
    int n = slActive ? (int)slLive.songs.size() : 0;
    int focus = time < concertCursorUntil ? concertCursor : slNext >= 0 && eng.isPlaying() && eng.songMode() ? std::max(slIdx, slNext) : slIdx;
    if (focus - 1 < concertScroll) concertScroll = focus - 1;
    if (focus + 1 >= concertScroll + L_ROWS) concertScroll = focus + 2 - L_ROWS;
    concertScroll = std::clamp(concertScroll, 0, std::max(0, n - L_ROWS));
    return concertScroll;
}

void App::drawConcert() {
    cv.fill(0, 0, W, H, BG);
    bool playing = eng.isPlaying(), paused = eng.isPaused();
    bool blink = std::fmod(time, 0.8f) < 0.5f;
    int n = slActive ? (int)slLive.songs.size() : 0;
    // en-tête : setlist, tempo, lecture
    std::string head = slActive ? lib::title(slLive.name) : "Choisir une setlist";
    cv.focusable(C_SETLIST);
    cv.fill(C_SETLIST, 0x1A1A1A);
    cv.frame(C_SETLIST, 0x3A3A3A);
    cv.textFit({C_SETLIST.x + 12, C_SETLIST.y + 4, C_SETLIST.w - 70, C_SETLIST.h - 8}, head, 4, GOLD);
    cv.textCentered({C_SETLIST.x + C_SETLIST.w - 58, C_SETLIST.y, 50, C_SETLIST.h}, "▼", 3, GOLD);
    char bpm[32]; std::snprintf(bpm, sizeof bpm, "%d BPM", (int)std::lround(eng.song.bpm));
    cv.text(820, 18, bpm, 4, TEXT);
    std::string st = playing ? "▶" : paused ? "II" : "■";
    cv.text(1180, 18, st, 4, playing ? GREEN : paused ? GOLD : DIM);
    cv.text(1040, 56, "MAIN : retour", 1, DIM);
    cv.fill(0, 72, W, 2, 0x2A2A2A);
    // le morceau en cours
    std::string title = openTitle();
    if (slActive) cv.text(24, 92, std::to_string(slIdx + 1) + "/" + std::to_string(n), 3, DIM);
    cv.textFit({slActive ? 130 : 24, 80, 1130, 72}, title, 6, TEXT);
    bool arr = view == V_ARR;
    cv.focusable(C_MODE);
    cv.fill(C_MODE, arr ? ORANGE : GREEN);
    cv.textCentered(C_MODE, arr ? "ARRANGEMENT" : "SESSION", 3, 0x111111);
    bool cursorOn = time < concertCursorUntil;
    if (cursorOn && slActive) cv.textFit({380, 164, 880, 48}, "Appuie sur la molette : " + songTitle(concertCursor), 3, BLUE);
    else if (slActive && slNext >= 0 && playing && eng.songMode())
        cv.textFit({380, 164, 880, 48}, "Ensuite : " + songTitle(slNext), 3, blink ? ORANGE : DIM);
    // la note du morceau
    const std::string& memo = eng.song.memo;
    cv.focusable(C_MEMO);
    cv.fill(C_MEMO, memo.empty() ? 0x121212 : 0x3A3110);
    cv.frame(C_MEMO, memo.empty() ? 0x2A2A2A : GOLD, memo.empty() ? 1 : 2);
    if (memo.empty()) cv.textCentered(C_MEMO, "+ Ajouter une note à ce morceau", 2, DIM);
    else cv.textFit({C_MEMO.x + 16, C_MEMO.y + 4, C_MEMO.w - 32, C_MEMO.h - 8}, memo, 4, GOLD);
    // la liste (défile)
    int first = concertFirst();
    for (int k = 0; k < L_ROWS && first + k < n; k++) {
        int i = first + k;
        Box r = songBox(k);
        bool cur = i == slIdx, next = i == slNext && playing && eng.songMode();
        cv.fill(r, cur ? CUR : ROW);
        if (next) cv.frame(r, blink ? ORANGE : 0x5A3A1A, 3);
        if (cursorOn && i == concertCursor) cv.frame(r, BLUE, 3);   // molette : le morceau visé
        char num[8]; std::snprintf(num, sizeof num, "%2d", i + 1);
        cv.text(r.x + 10, r.y + 10, num, 2, cur ? GOLD : DIM);
        cv.textFit({r.x + 56, r.y + 2, r.w - 66, r.h - 4}, songTitle(i), 3, cur ? TEXT : i < slIdx ? DIM : 0xC8C8C8);
    }
    if (!slActive) {
        cv.textFit({L_X, L_Y + 40, L_W, 40}, "Ce morceau est ouvert seul.", 3, DIM);
        cv.textFit({L_X, L_Y + 84, L_W, 40}, "Pour enchaîner : touche « Choisir une setlist » en haut.", 3, DIM);
    }
    if (first > 0) cv.text(L_X + L_W - 190, L_Y - 22, "▲ " + std::to_string(first) + " de plus", 2, GOLD);
    if (first + L_ROWS < n) cv.text(L_X + L_W - 190, L_Y + 6 + (L_ROWS - 1) * L_H, "▼ " + std::to_string(n - first - L_ROWS) + " de plus", 2, GOLD);
    // à droite : les scènes
    if (arr) drawConcertArr(); else drawConcertScenes();
    // le groupe, serré à droite sous les scènes
    drawBand(R_X, BAND_Y, R_W, BAND_H, BAND_P);
}

// Session : les scènes du morceau, celle qui joue en brillance (et celle qui va partir, qui clignote).
void App::drawConcertScenes() {
    const Song& s = eng.song;
    int ns = std::max(1, s.scenes);
    int cnt[MAX_SCENES] = {0}, que[MAX_SCENES] = {0};
    for (int t = 0; t < NTRACKS; t++) {
        int p = eng.playingClip(t), q = eng.queuedClip(t);
        if (p >= 0 && p < MAX_SCENES) cnt[p]++;
        if (q >= 0 && q < MAX_SCENES) que[q]++;
    }
    int cur = -1, best = 0, next = -1;
    for (int i = 0; i < ns; i++) { if (cnt[i] > best) { best = cnt[i]; cur = i; } if (que[i] && next < 0) next = i; }
    if (!eng.isPlaying()) cur = -1;
    cv.text(R_X, R_Y - 2, "Scènes", 2, DIM);
    int cols = ns <= 6 ? 1 : 2, rows = (ns + cols - 1) / cols;
    int top = R_Y + 22, h = std::min(40, (BAND_Y - 12 - top) / std::max(1, rows));
    int w = (R_W - (cols - 1) * 8) / cols;
    bool blink = std::fmod(time, 0.5f) < 0.3f;
    for (int i = 0; i < ns; i++) {
        Box r{R_X + (i / rows) * (w + 8), top + (i % rows) * h, w, h - 4};
        uint32_t col = App::sceneColor(i);
        bool on = i == cur, q = i == next && eng.isPlaying();
        cv.fill(r, on ? bright(col) : dark(dark(col)));
        cv.fill(r.x, r.y, 8, r.h, col);
        if (q && blink) cv.frame(r, col, 3);
        cv.textFit({r.x + 16, r.y + 2, r.w - 24, r.h - 4}, (on ? "▶ " : "") + std::string("Scène ") + std::to_string(i + 1), h >= 36 ? 3 : 2, on ? 0x111111 : 0xC8C8C8);
    }
}

// Arrangement : toutes les scènes qui s'enchaînent sur une seule ligne, à la bonne longueur, avec le curseur.
void App::drawConcertArr() {
    const Song& s = eng.song;
    cv.text(R_X, R_Y - 2, "Arrangement", 2, DIM);
    Box strip{R_X, R_Y + 24, R_W, 52};
    cv.fill(strip, ROW);
    int ne = (int)s.arrangement.size();
    if (ne == 0) { cv.textCentered(strip, "vide", 2, DIM); return; }
    int64_t total = Engine::entryStart(s, ne);
    if (total <= 0) return;
    int64_t pos = eng.songMode() && eng.isPlaying() ? eng.songTick() : -1;
    int curE = eng.songMode() && eng.isPlaying() ? eng.songEntry() : -1;
    for (int e = 0; e < ne; e++) {
        int sc = s.arrangement[e];
        int x0 = strip.x + (int)(Engine::entryStart(s, e) * strip.w / total);
        int x1 = strip.x + (int)(Engine::entryStart(s, e + 1) * strip.w / total);
        uint32_t col = App::sceneColor(sc);
        cv.fill(x0, strip.y, std::max(1, x1 - x0 - 2), strip.h, e == curE ? bright(col) : e < curE ? dark(col) : col);
        if (x1 - x0 >= 22) cv.textCentered({x0, strip.y, x1 - x0 - 2, strip.h}, std::to_string(sc + 1), 2, 0x111111);
    }
    if (pos >= 0) {   // le curseur
        int x = strip.x + (int)(std::min(pos, total) * strip.w / total);
        cv.fill(x - 2, strip.y - 8, 5, strip.h + 16, 0xFFFFFF);
    }
    // sous la ligne : où l'on en est
    std::string info;
    if (curE >= 0) {
        int bars = (int)(pos / std::max(1, s.barTicks())) + 1, nbars = (int)((total + s.barTicks() - 1) / std::max(1, s.barTicks()));
        info = "Scène " + std::to_string(s.arrangement[curE] + 1) + " · bloc " + std::to_string(curE + 1) + "/" + std::to_string(ne)
               + " · mesure " + std::to_string(bars) + "/" + std::to_string(nbars);
    } else info = std::to_string(ne) + " blocs";
    cv.textFit({R_X, strip.y + strip.h + 14, R_W, 30}, info, 2, curE >= 0 ? TEXT : DIM);
}

// À chaque morceau chargé (et en entrant) : Arrangement s'il en a un, sinon Session.
// Toucher le mode le change à la main, jusqu'au morceau suivant.
void App::updateConcert() {
    if (!concert) { concertSeen = -1; return; }
    int idx = slActive ? slIdx : 0;
    if (idx == concertSeen && projectName == concertSeenProj) return;
    concertSeen = idx; concertSeenProj = projectName;
    if (eng.isPlaying()) return;   // pendant la lecture (enchaînement), on ne change pas ce qui joue
    view = eng.song.arrangement.empty() ? V_SESSION : V_ARR;
}

// Molette : un cran = morceau suivant / précédent (cadre bleu) ; appui = choisir ce morceau.
void App::concertWheel(int delta) {
    if (!slActive || slLive.songs.empty()) return;
    int n = (int)slLive.songs.size();
    if (time >= concertCursorUntil) concertCursor = slNext >= 0 && eng.isPlaying() && eng.songMode() ? slNext : slIdx;
    if (delta) concertCursor = std::clamp(concertCursor + (delta > 0 ? 1 : -1), 0, n - 1);
    concertCursorUntil = time + 6.f;
}

void App::concertPush() {
    if (!slActive || time >= concertCursorUntil) { concertWheel(0); return; }   // 1er appui : montre le curseur
    concertCursorUntil = 0.f;
    chooseSong(concertCursor);
}

// Charger une setlist depuis l'écran concert (à l'arrêt : changer de setlist arrête tout).
void App::concertPickSetlist() {
    if (eng.isPlaying()) { say("Arrête la lecture pour changer de setlist"); return; }
    std::vector<std::string> names, shown;
    for (const std::string& g : grp::list(groupsDir)) for (const std::string& s : setsIn(g)) { names.push_back(s); shown.push_back(g + " ▸ " + lib::title(s)); }
    for (const std::string& s : setsIn("")) { names.push_back(s); shown.push_back(s); }
    if (names.empty()) { say("Aucune setlist"); return; }
    askList("Charger une setlist", shown, [this, names](int i) {
        if (i < 0 || i >= (int)names.size()) return;
        lib::Setlist s;
        if (!loadSet(s, names[i])) { say("Setlist illisible"); return; }
        if (s.name.empty()) s.name = names[i];
        startSetlist(s, 0);
        concertScroll = 0; concertCursorUntil = 0.f; concertSeen = -1;
    });
}

// La note du morceau en cours. Pas pendant qu'un arrangement joue : le morceau peut changer tout seul.
void App::concertMemo() {
    if (eng.isPlaying() && eng.songMode()) { say("Arrête la lecture pour écrire la note"); return; }
    std::string proj = projectName;
    askText("Note : " + openTitle(), eng.song.memo, [this, proj](const std::string& raw) {
        if (proj != projectName) { say("Le morceau a changé : note non enregistrée", 2.5f); return; }
        size_t a = raw.find_first_not_of(' '), b = raw.find_last_not_of(' ');
        {
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            eng.song.memo = a == std::string::npos ? std::string() : raw.substr(a, b - a + 1);
        }
        saveNow();
        say(eng.song.memo.empty() ? "Note effacée" : "Note enregistrée avec le morceau", 1.5f);
    });
    dlg.memo = true;
}

void App::touchConcert(int x, int y) {
    if (C_MEMO.contains(x, y)) { concertMemo(); return; }
    if (C_SETLIST.contains(x, y)) { concertPickSetlist(); return; }
    if (C_MODE.contains(x, y)) {   // Session ↔ Arrangement pour ce morceau
        if (view == V_ARR) view = V_SESSION;
        else if (!eng.song.arrangement.empty()) view = V_ARR;
        else say("Pas d'arrangement dans ce morceau : Session");
        return;
    }
    if (!slActive) return;
    int n = (int)slLive.songs.size(), first = concertFirst();
    for (int k = 0; k < L_ROWS && first + k < n; k++)
        if (songBox(k).contains(x, y)) { chooseSong(first + k); return; }
}

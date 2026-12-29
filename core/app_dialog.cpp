// Fenêtres par-dessus l'écran : saisie d'un nom au clavier tactile (AZERTY), confirmation, liste à choisir.
// Elles prennent tous les touchers tant qu'elles sont ouvertes ; la molette ne choisit que leurs boutons.
#include "app.h"
#include <algorithm>
#include <cmath>

namespace {
const uint32_t PANEL = 0x1E1E1E, KEY = 0x2E2E2E, LINE = 0x4A4A4A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, GOLD = 0xFFD23F, DARK = 0x111111;
const Box D_BOX{40, 70, 1200, 720};
// Clavier : 5 rangées de 10 touches (100 × 74). Codes : "Maj" majuscules, "←" effacer, " " espace, "OK".
const char* const KEYS[5][10] = {
    {"a", "z", "e", "r", "t", "y", "u", "i", "o", "p"},
    {"q", "s", "d", "f", "g", "h", "j", "k", "l", "m"},
    {"Maj", "w", "x", "c", "v", "b", "n", "é", "è", "←"},
    {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
    {"à", "ç", "-", "'", " ", "", "", ".", "_", "OK"},
};
const int KX = 90, KY = 290, KW = 106, KH = 80;
Box keyBox(int r, int c) {
    if (r == 4 && c == 4) return {KX + 4 * KW, KY + 4 * KH, 3 * KW - 8, KH - 8};   // espace large
    return {KX + c * KW, KY + r * KH, KW - 8, KH - 8};
}
const Box K_CANCEL{60, 700, 300, 70};
Box choiceBox(int i, int n) { return {250, 260 + (3 - n) * 50 + i * 104, 780, 92}; }
const Box C_YES{340, 470, 280, 80}, C_NO{660, 470, 280, 80};
const int L_Y = 160, L_H = 66, L_ROWS = 8;
// Pavé numérique : 3 × 4 touches.
const char* const NUM[4][3] = {{"7", "8", "9"}, {"4", "5", "6"}, {"1", "2", "3"}, {"←", "0", "OK"}};
Box numBox(int r, int c) { return {440 + c * 140, 260 + r * 104, 130, 94}; }
const Box N_CANCEL{60, 700, 300, 70};
// Enchaînement d'une scène
const Box F_LOOP{70, 130, 560, 76}, F_TIMES{650, 130, 560, 76};
const Box F_MINUS{400, 226, 100, 80}, F_PLUS{640, 226, 100, 80}, F_CANCEL{60, 700, 300, 70}, F_OK{920, 700, 300, 70};
Box followBox(int i, int n) {   // les scènes puis Stop
    int cols = n <= 14 ? 7 : 11, w = 1144 / cols, h = n <= 14 ? 120 : 94;
    return {70 + (i % cols) * w, 362 + (i / cols) * h, w - 8, h - 8};
}
const Box L_PREV{60, 700, 160, 70}, L_NEXT{1060, 700, 160, 70}, L_CANCEL{480, 700, 320, 70};

std::string upperFr(const std::string& k) {
    if (k == "é") return "É";
    if (k == "è") return "È";
    if (k == "à") return "À";
    if (k == "ç") return "Ç";
    if (k.size() == 1 && k[0] >= 'a' && k[0] <= 'z') return std::string(1, (char)(k[0] - 32));
    return k;
}
// Note de concert : la virgule à la place de _, et avec Maj : + / # ! ?
std::string keyText(const std::string& k, bool upper, bool memo) {
    if (memo) {
        if (k == "_") return upper ? "?" : ",";
        if (upper) {
            if (k == "-") return "+";
            if (k == "'") return "#";
            if (k == ".") return "!";
            if (k == "ç") return "/";
        }
    }
    return upper ? upperFr(k) : k;
}
const size_t TEXT_MAX = 56, MEMO_MAX = 80;   // en octets
void popChar(std::string& s) {   // retire le dernier caractère UTF-8
    if (s.empty()) return;
    size_t i = s.size() - 1;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
    s.erase(i);
}
}  // namespace

void App::askText(const std::string& title, const std::string& initial, std::function<void(const std::string&)> done) {
    dlg = Dialog(); dlg.kind = Dialog::KEYS; dlg.title = title; dlg.text = initial; dlg.onText = std::move(done);
    dlg.upper = initial.empty();
}

void App::askNumber(const std::string& title, const std::string& initial, std::function<void(const std::string&)> done) {
    dlg = Dialog(); dlg.kind = Dialog::NUMBER; dlg.title = title; dlg.text = initial; dlg.onText = std::move(done);
    dlg.upper = true;   // ici : le premier chiffre tapé remplace la valeur affichée
}

void App::askConfirm(const std::string& text, const std::string& yes, std::function<void()> done) {
    dlg = Dialog(); dlg.kind = Dialog::CONFIRM; dlg.text = text; dlg.yes = yes; dlg.onYes = std::move(done);
}

void App::askList(const std::string& title, const std::vector<std::string>& items, std::function<void(int)> done) {
    dlg = Dialog(); dlg.kind = Dialog::LIST; dlg.title = title; dlg.items = items; dlg.onPick = std::move(done);
}

// Comme le téléphone : en boucle sans fin, ou jouée N fois puis une scène (ou Stop).
void App::askFollow(int s) {
    const Song& sg = eng.song;
    dlg = Dialog(); dlg.kind = Dialog::FOLLOW; dlg.title = "Enchaînement de la scène " + std::to_string(s + 1);
    dlg.scene = s;
    dlg.loop = sg.sceneRepeat[s] <= 0;
    dlg.times = dlg.loop ? 4 : sg.sceneRepeat[s];
    dlg.follow = dlg.loop ? (s + 1 < sg.scenes ? s + 1 : -1) : sg.followOf(s);
}

void App::touchFollow(int x, int y) {
    Song& sg = eng.song;
    if (F_CANCEL.contains(x, y)) { dlg = Dialog(); return; }
    if (F_OK.contains(x, y)) {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (dlg.scene < sg.scenes) {
            sg.sceneRepeat[dlg.scene] = dlg.loop ? 0 : dlg.times;
            sg.sceneFollow[dlg.scene] = dlg.loop ? (int)Song::FOLLOW_STOP : dlg.follow;
        }
        dlg = Dialog();
        return;
    }
    if (F_LOOP.contains(x, y)) { dlg.loop = true; return; }
    if (F_TIMES.contains(x, y)) { dlg.loop = false; return; }
    int d = F_MINUS.contains(x, y) ? -1 : F_PLUS.contains(x, y) ? 1 : 0;
    if (d) { dlg.loop = false; dlg.times = std::clamp(dlg.times + d, 1, (int)Song::MAX_REPEAT); return; }
    for (int i = 0; i <= sg.scenes; i++)
        if (followBox(i, sg.scenes + 1).contains(x, y)) { dlg.loop = false; dlg.follow = i == sg.scenes ? -1 : i; return; }
}

void App::drawFollow() {
    const Song& sg = eng.song;
    auto btn = [&](const Box& b, const std::string& label, bool on, int scale = 3) {
        cv.focusable(b);
        cv.fill(b, on ? GOLD : KEY); cv.frame(b, on ? GOLD : LINE);
        cv.textCentered(b, label, scale, on ? DARK : TEXT);
    };
    uint32_t tx = dlg.loop ? 0x5A5A5A : TEXT;
    btn(F_LOOP, "En boucle sans fin", dlg.loop);
    btn(F_TIMES, "Jouer, puis enchaîner", !dlg.loop);
    cv.text(76, 256, "Nombre de fois", 3, tx);
    btn(F_MINUS, "-", false, 4); btn(F_PLUS, "+", false, 4);
    cv.textCentered({500, 226, 140, 80}, std::to_string(dlg.times), 5, tx);
    int bar = std::max(1, sg.barTicks()), len = sg.sceneLength(dlg.scene) * dlg.times;
    int bars = len / bar;
    cv.text(770, 256, "= " + std::to_string(bars) + (len % bar ? "," + std::to_string(len % bar * 10 / bar) : "") + (bars > 1 ? " mesures" : " mesure"), 3, dlg.loop ? 0x5A5A5A : GOLD);
    cv.text(76, 328, "Puis", 3, tx);
    int n = sg.scenes + 1;
    for (int i = 0; i < n; i++) {
        Box b = followBox(i, n);
        bool on = !dlg.loop && dlg.follow == (i == sg.scenes ? -1 : i);
        uint32_t col = i == sg.scenes ? 0x8A8A8A : sceneColor(i);
        cv.focusable(b);
        cv.fill(b, scaleColor(col, dlg.loop ? 0.3f : on ? 1.f : 0.55f));
        if (on) cv.frame(b, 0xFFFFFF, 4);
        if (i == sg.scenes) { cv.textCentered(b, "Stop", 3, DARK); continue; }
        int clips = 0;
        for (const Track& t : sg.tracks) clips += t.clips[i].exists;
        cv.textCentered({b.x, b.y + 4, b.w, b.h - 26}, std::to_string(i + 1), 4, DARK);
        cv.textCentered({b.x, b.y + b.h - 26, b.w, 20}, i == dlg.scene ? "elle-même" : clips ? "" : "vide", b.w > 120 ? 2 : 1, DARK);
    }
    cv.text(76, 668, "Pour les scènes lancées en Session. L'arrangement joue comme il est dessiné.", 2, DIM);
    btn(F_CANCEL, "Annuler", false);
    btn(F_OK, "OK", true);
}

void App::typeChar(uint32_t c) {
    if (dlg.kind != Dialog::KEYS && dlg.kind != Dialog::NUMBER) return;
    if (dlg.kind == Dialog::NUMBER && c >= '0' && c <= '9') {
        if (dlg.upper) { dlg.text.clear(); dlg.upper = false; }
        if (dlg.text.size() < 3) dlg.text += (char)c;
        return;
    }
    if (dlg.kind == Dialog::NUMBER && c >= 32) return;
    if (c == '\b' || c == 127) { popChar(dlg.text); dlg.upper = false; return; }
    if (c == '\r' || c == '\n') { auto f = dlg.onText; std::string t = dlg.text; dlg = Dialog(); if (f) f(t); return; }
    if (c == 27) { dlg = Dialog(); return; }
    if (c < 32 || dlg.text.size() > (dlg.memo ? MEMO_MAX : TEXT_MAX)) return;
    // encodage UTF-8
    if (c < 0x80) dlg.text += (char)c;
    else if (c < 0x800) { dlg.text += (char)(0xC0 | (c >> 6)); dlg.text += (char)(0x80 | (c & 0x3F)); }
    else { dlg.text += (char)(0xE0 | (c >> 12)); dlg.text += (char)(0x80 | ((c >> 6) & 0x3F)); dlg.text += (char)(0x80 | (c & 0x3F)); }
}

bool App::touchDialog(int x, int y) {
    if (dlg.kind == Dialog::NONE) return false;
    if (dlg.kind == Dialog::FOLLOW) { touchFollow(x, y); return true; }
    if (dlg.kind == Dialog::KEYS) {
        if (K_CANCEL.contains(x, y)) { dlg = Dialog(); return true; }
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 10; c++) {
                std::string k = KEYS[r][c];
                if (k.empty() || !keyBox(r, c).contains(x, y)) continue;
                if (k == "OK") { auto f = dlg.onText; std::string t = dlg.text; dlg = Dialog(); if (f) f(t); return true; }
                if (k == "Maj") { dlg.upper = !dlg.upper; return true; }
                if (k == "←") { popChar(dlg.text); return true; }
                if (dlg.text.size() > (dlg.memo ? MEMO_MAX : TEXT_MAX)) return true;
                dlg.text += keyText(k, dlg.upper, dlg.memo);
                dlg.upper = false;
                return true;
            }
        return true;
    }
    if (dlg.kind == Dialog::NUMBER) {
        if (N_CANCEL.contains(x, y)) { dlg = Dialog(); return true; }
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 3; c++) {
                if (!numBox(r, c).contains(x, y)) continue;
                std::string k = NUM[r][c];
                if (k == "OK") typeChar('\n');
                else if (k == "←") typeChar('\b');
                else typeChar((uint32_t)k[0]);
                return true;
            }
        return true;
    }
    if (dlg.kind == Dialog::CONFIRM) {
        if (C_YES.contains(x, y)) { auto f = dlg.onYes; dlg = Dialog(); if (f) f(); }
        else if (C_NO.contains(x, y)) dlg = Dialog();
        return true;
    }
    if (dlg.kind == Dialog::CHOICE) {
        for (int i = 0; i < (int)dlg.items.size(); i++)
            if (choiceBox(i, (int)dlg.items.size()).contains(x, y)) { auto f = dlg.onPick; dlg = Dialog(); if (f) f(i); return true; }
        return true;
    }
    // liste
    int pages = std::max(1, ((int)dlg.items.size() + L_ROWS - 1) / L_ROWS);
    if (L_CANCEL.contains(x, y)) { dlg = Dialog(); return true; }
    if (L_PREV.contains(x, y) && pages > 1) { dlg.page = std::max(0, dlg.page - 1); return true; }
    if (L_NEXT.contains(x, y) && pages > 1) { dlg.page = std::min(pages - 1, dlg.page + 1); return true; }
    if (y >= L_Y && y < L_Y + L_ROWS * L_H && x >= 60 && x < 1220) {
        int i = dlg.page * L_ROWS + (y - L_Y) / L_H;
        if (i < (int)dlg.items.size()) { auto f = dlg.onPick; dlg = Dialog(); if (f) f(i); }
    }
    return true;
}

void App::drawDialog() {
    if (dlg.kind == Dialog::NONE) return;
    cv.dim(0, 0, W, H, 0.35f);
    cv.focusOnly();
    auto btn = [&](const Box& b, const std::string& label, bool on = false, int scale = 3) {
        cv.focusable(b);
        cv.fill(b, on ? GOLD : KEY); cv.frame(b, on ? GOLD : LINE);
        cv.textCentered(b, label, scale, on ? DARK : TEXT);
    };
    if (dlg.kind == Dialog::CONFIRM) {
        Box b{200, 250, 880, 340};
        cv.fill(b, PANEL); cv.frame(b, GOLD, 3);
        // Texte sur une ou deux lignes (coupé au « \n »).
        size_t nl = dlg.text.find('\n');
        cv.textCentered({b.x, b.y + 50, b.w, 40}, dlg.text.substr(0, nl), 3, TEXT);
        if (nl != std::string::npos) cv.textCentered({b.x, b.y + 110, b.w, 40}, dlg.text.substr(nl + 1), 2, DIM);
        btn(C_YES, dlg.yes, true);
        btn(C_NO, dlg.no.empty() ? "Annuler" : dlg.no);
        return;
    }
    if (dlg.kind == Dialog::CHOICE) {
        int n = (int)dlg.items.size();
        Box b = choiceBox(0, n), z = choiceBox(n - 1, n), p{b.x - 40, b.y - 130, b.w + 80, z.y + z.h + 30 - (b.y - 130)};
        cv.fill(p, PANEL); cv.frame(p, GOLD, 3);
        cv.fitted(b.x, p.y + 30, b.w, dlg.title, 4, TEXT);
        cv.fitted(b.x, p.y + 82, b.w, dlg.text, 2, DIM);
        for (int i = 0; i < n; i++) {
            Box r = choiceBox(i, n);
            cv.focusable(r);
            cv.fill(r, i == 0 ? GOLD : KEY); cv.frame(r, i == 0 ? GOLD : LINE);
            cv.text(r.x + 24, r.y + 18, dlg.items[i], 3, i == 0 ? DARK : TEXT);
            cv.fitted(r.x + 24, r.y + 58, r.w - 48, dlg.subs[i], 2, i == 0 ? DARK : DIM);
        }
        return;
    }
    cv.fill(D_BOX, PANEL); cv.frame(D_BOX, GOLD, 3);
    cv.text(D_BOX.x + 24, D_BOX.y + 22, dlg.title, 3, GOLD);
    if (dlg.kind == Dialog::FOLLOW) { drawFollow(); return; }
    if (dlg.kind == Dialog::NUMBER) {
        Box f{440, 150, 410, 90};
        cv.fill(f, 0x0E0E0E); cv.frame(f, LINE, 2);
        // valeur d'origine en doré (elle sera remplacée au premier chiffre), sinon ce qui est tapé
        cv.textCentered(f, dlg.text.empty() ? " " : dlg.text, 5, dlg.upper ? GOLD : TEXT);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 3; c++) btn(numBox(r, c), NUM[r][c], std::string(NUM[r][c]) == "OK", 4);
        btn(N_CANCEL, "Annuler");
        return;
    }
    if (dlg.kind == Dialog::KEYS) {
        Box f{KX, 160, 10 * KW - 8, 90};
        cv.fill(f, 0x0E0E0E); cv.frame(f, LINE, 2);
        int sc = 4;   // texte long : plus petit, pour rester dans le cadre
        while (sc > 2 && Canvas::textWidth(dlg.text, sc) > f.w - 40) sc--;
        int tw = cv.text(f.x + 20, f.y + 28 + (4 - sc) * 4, dlg.text, sc, TEXT);
        if (std::fmod(time, 1.f) < 0.6f) cv.fill(f.x + 24 + tw, f.y + 22, 4, 44, GOLD);
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 10; c++) {
                std::string k = KEYS[r][c];
                if (k.empty()) continue;
                std::string label = k == " " ? "espace" : keyText(k, dlg.upper, dlg.memo);
                btn(keyBox(r, c), label, (k == "Maj" && dlg.upper) || k == "OK", k == " " || k == "OK" ? 3 : 4);
            }
        btn(K_CANCEL, "Annuler");
        cv.text(400, 724, "Molette : choisir une touche, appui = la taper.", 2, DIM);
        return;
    }
    int pages = std::max(1, ((int)dlg.items.size() + L_ROWS - 1) / L_ROWS);
    dlg.page = std::min(dlg.page, pages - 1);
    for (int r = 0; r < L_ROWS; r++) {
        int i = dlg.page * L_ROWS + r;
        if (i >= (int)dlg.items.size()) break;
        Box b{60, L_Y + r * L_H, 1160, L_H - 8};
        cv.focusable(b);
        cv.fill(b, KEY); cv.frame(b, LINE);
        cv.text(b.x + 20, b.y + b.h / 2 - 10, dlg.items[i], 3, TEXT);
    }
    if (dlg.items.empty()) cv.text(80, L_Y + 20, "(rien ici pour l'instant)", 3, DIM);
    if (pages > 1) {
        btn(L_PREV, "◀"); btn(L_NEXT, "▶");
        cv.textCentered({220, 700, 240, 70}, std::to_string(dlg.page + 1) + " / " + std::to_string(pages), 3, DIM);
    }
    btn(L_CANCEL, "Annuler");
}

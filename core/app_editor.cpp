// Séquenceur d'un clip, plein écran, sur le modèle de JossLink :
//  - grille d'une mesure (16 pas) ; 1, 2 ou 4 mesures, onglets en bas, glissement rapide = mesure voisine
//  - toucher = allumer / éteindre un pas ; glisser lentement = peindre plusieurs pas
//  - appui long puis glisser vers le haut / le bas = vélocité (la case se remplit selon la force)
//  - colonne des noms : toucher = écoute ; glisser haut / bas = faire défiler les lignes ;
//    glisser gauche / droite (batterie, percussions) = niveau du son, de -20 à +6 dB
// Et l'écran des réglages d'un instrument.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

const uint32_t PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A;
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, RED = 0xE04848;
// Couleurs de JossLink
const uint32_t GRID_BG = 0x1C1B19, LABEL_BG = 0x2C2A26, OFF_A = 0x35332F, OFF_B = 0x423F39,
               PLAYHEAD = 0x625D54, INACTIVE = 0x262420;
const uint32_t ROW_COLORS[16] = {0xD9772E, 0xC9A24A, 0xC7B98A, 0x9AA36B, 0x86A7B5, 0x9C8AA8,
                                 0xB5644E, 0xC08350, 0xB89A62, 0x6F9A8C, 0x6C86A3, 0x9A9AA8,
                                 0xB0607E, 0xC9864A, 0xA8A050, 0x7FA36A};

// Barre du haut
const Box B_BACK{10, 62, 150, 44};
const Box B_LEN[3] = {{470, 62, 92, 44}, {566, 62, 92, 44}, {662, 62, 92, 44}};
const Box B_GRID{356, 62, 108, 44};   // grille du clip : 1/16 → 1/8 T → 1/16 T
const int LEN_BARS[3] = {1, 2, 4};
const Box B_OCT_DN{760, 62, 66, 44}, B_OCT_UP{830, 62, 66, 44};
Box bankBox(int b) { return {760 + b * 35, 62, 32, 44}; }   // batterie : banques A à D à la place des octaves
const Box B_CLEAR{904, 62, 104, 44}, B_INST{1014, 62, 116, 44};
const Box B_KIT{20, 350, 520, 64};   // réglages de la batterie : reprendre les sons d'un autre morceau
const Box B_KITSET{20, 424, 520, 64};   // … ou ceux d'un DrumSet
const Box B_BUS{900, 62, 230, 44};   // réglages de la batterie : ouvrir le Drum Buss
// Grille
const int GY = 116, GB = 740;                  // haut et bas de la zone des lignes
const int TAB_Y = 746, TAB_H = 48;
// Basse et synthé, à droite des onglets : transposition du clip et Consolide
const Box B_TR_DN{650, TAB_Y, 64, TAB_H}, B_TR_VAL{718, TAB_Y, 150, TAB_H}, B_TR_UP{872, TAB_Y, 64, TAB_H}, B_CONSO{944, TAB_Y, 186, TAB_H};
int tabsRight(bool kit) { return kit ? App::CONTENT_W : B_TR_DN.x - 8; }
std::string signedText(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }
const int MEL_TOP = 96, MEL_BOT = 24;          // notes affichées (do6 … do1)
const int BASS_ROWS = 10;                      // lignes de notes de la basse (+ Accent et Slide)
const int STRIP_H = 44;

int labelW(bool kit) { return kit ? 236 : 110; }
int gridX0(bool kit) { return 10 + labelW(kit) + 6; }
// Signature du morceau, relue au début de chaque fonction de cet écran : pas par mesure (16 en 4/4, 14 en 7/8…).
// Grille du clip : gStep ticks par pas (doubles croches, ou triolets) ; gGroup : pas par temps.
int gSpb = 16, gBar = BAR, gGroup = 4, gStep = STEP;
void setGrid(const Song& s, const Clip& c) {
    gBar = s.barTicks();
    gStep = validGrid(c.grid) && gBar % c.grid == 0 ? c.grid : STEP;
    gSpb = gBar / gStep;
    gGroup = gStep == STEP ? s.groupSteps() : PPQ / gStep;
}
const char* gridName(int g) { return g == TRIPLET8 ? "1/8 T" : g == TRIPLET16 ? "1/16 T" : g == FINE12 ? "1/12" : "1/16"; }
int cellW(bool kit) { return (App::CONTENT_W - 8 - gridX0(kit)) / gSpb; }

const char* NOTE_NAMES[12] = {"do", "do#", "ré", "ré#", "mi", "fa", "fa#", "sol", "sol#", "la", "la#", "si"};
bool isBlack(int pitch) { int n = pitch % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
std::string noteName(int pitch) { return std::string(NOTE_NAMES[pitch % 12]) + std::to_string(pitch / 12 - 2); }

void button3d(Canvas& cv, const Box& r, const std::string& label, bool on, uint32_t onColor = 0xE8E8E8, int scale = 2) {
    cv.focusable(r);
    cv.fill(r, on ? onColor : PANEL2);
    cv.frame(r, on ? onColor : LINE);
    cv.textCentered(r, label, scale, on ? DARK : TEXT);
}

// Case de note : fond foncé, la couleur monte du bas selon la vélocité (comme JossLink).
void noteCell(Canvas& cv, int x, int y, int w, int h, uint32_t color, int vel, bool head) {
    cv.fill(x, y, w, h, head ? 0xBDBDBD : scaleColor(color, 0.35f));
    int fh = h * std::clamp(vel, 1, 127) / 127;
    cv.fill(x, y + h - fh, w, fh, head ? 0xFFFFFF : color);
}

}  // namespace

// ---------------------------------------------------------------- géométrie

int App::editRows() const { return track(selTrack).isKit() ? DrumKit::BANK : MEL_TOP - MEL_BOT + 1; }   // batterie : la banque affichée

int App::editRowH() const {
    const Track& tr = track(selTrack);
    if (tr.isKit()) return (GB - GY) / 6;              // 6 lignes de 104 px
    if (tr.type == T_BASS) return 52;                  // 10 lignes + Accent et Slide
    return (GB - GY) / 12;                             // une octave visible
}

int App::rowPitch(int row) const { return track(selTrack).isKit() ? padBank[selTrack] * DrumKit::BANK + row : MEL_TOP - row; }

static int visibleH(const Track& tr, int rh) {
    if (tr.type == T_BASS) return BASS_ROWS * rh;
    return tr.isKit() ? 6 * rh : 12 * rh;
}

void App::clampScroll() {
    const Track& tr = track(selTrack);
    int rh = editRowH();
    float maxS = (float)std::max(0, editRows() * rh - visibleH(tr, rh));
    editScroll[selTrack] = std::clamp(editScroll[selTrack], 0.f, maxS);
}

// ---------------------------------------------------------------- grille

// Change la grille d'un clip : chaque note va sur la case la plus proche de la nouvelle grille
// (deux notes du même son sur la même case : la plus forte reste). UNDO pour revenir.
void App::setClipGrid(Clip& c, int g) {
    if (!validGrid(g) || g == c.grid) return;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    c.len = std::max(g, (c.len + g / 2) / g * g);
    std::vector<Note> out;
    for (Note n : c.notes) {
        n.tick = (n.tick + g / 2) / g * g;
        if (n.tick >= c.len) continue;
        if (n.len != 14) n.len = std::max(g, (n.len + g / 2) / g * g);   // 14 : note courte de la basse
        auto it = std::find_if(out.begin(), out.end(), [&](const Note& o) { return o.tick == n.tick && o.pitch == n.pitch; });
        if (it == out.end()) out.push_back(n);
        else if (n.vel > it->vel) *it = n;
    }
    c.notes = out;
    c.grid = g;
}

// ---------------------------------------------------------------- transposition (basse et synthé)

void App::transposeClip(Clip& c, int by) {
    int v = by ? std::clamp(c.transpose + by, -Clip::MAX_TRANSPOSE, Clip::MAX_TRANSPOSE) : 0;
    if (v == c.transpose) { if (by) say("Transposition au maximum : " + signedText(v), 1.5f); return; }
    if (by)
        for (const Note& n : c.notes) {   // aucune note entendue ne sort de la grille
            int now = n.pitch + c.transpose, then = n.pitch + v;
            if ((by > 0 && then > MEL_TOP && now <= MEL_TOP) || (by < 0 && then < MEL_BOT && now >= MEL_BOT)) {
                say(by > 0 ? "Trop haut : une note sortirait de la grille" : "Trop bas : une note sortirait de la grille", 2.f);
                return;
            }
        }
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    c.transpose = v;
}

void App::consolidateClip(Clip& c) {
    int v = c.transpose;
    if (!v) { say("Rien à consolider : la transposition est à 0", 2.f); return; }
    for (const Note& n : c.notes)   // note posée tout au bord depuis la transposition
        if (n.pitch >= MEL_BOT && n.pitch <= MEL_TOP && (c.heard(n) < MEL_BOT || c.heard(n) > MEL_TOP)) {
            say("Impossible : une note sortirait de la grille", 2.5f);
            return;
        }
    undoCheck = 0.f; updateUndo();   // une étape à part
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        c.consolidate();
    }
    editScroll[selTrack] -= (float)(v * editRowH());   // la vue suit : les notes restent sous les yeux
    clampScroll();
    say("Consolidé : notes réécrites (" + signedText(v) + "), transposition à 0", 2.f);
}

// ---------------------------------------------------------------- toucher

void App::touchEditor(int x, int y) {
    setGrid(eng.song, track(selTrack).clips[selScene]);
    Track& tr = track(selTrack);
    Clip& c = ensureClip(selTrack, selScene);
    bool kit = tr.isKit(), bass = tr.type == T_BASS;
    int rh = editRowH();

    if (y < GY) {   // barre du haut
        if (B_BACK.contains(x, y)) view = V_SESSION;
        for (int i = 0; i < 3; i++)
            if (B_LEN[i].contains(x, y)) {
                if (selTrack == 0 && !eng.song.joss.empty() && LEN_BARS[i] * gSpb > 64) {
                    say("Trop long sur cette grille : 64 pas au plus pour JossLink", 2.5f);
                    return;
                }
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                c.len = LEN_BARS[i] * gBar;            // les notes au-delà sont gardées (non jouées)
                editPage = std::min(editPage, LEN_BARS[i] - 1);
            }
        if (B_GRID.contains(x, y)) {   // binaire → triolets de croches → triolets de doubles → binaire
            int next = c.grid == STEP ? TRIPLET8 : c.grid == TRIPLET8 ? TRIPLET16 : STEP;
            if (gBar % next != 0) next = STEP;
            if (selTrack == 0 && !eng.song.joss.empty() && c.len / next > 64) next = STEP;   // 64 pas au plus dans JossLink
            if (selTrack == 0 && jossMelody(selScene)) {
                std::string proj = projectName;
                int sc = selScene;
                askConfirm("Cette séquence a de la basse ou du synthé faits sur le téléphone.\nChanger la grille recale aussi ces notes.",
                           "Changer", [this, proj, sc, next]() {
                    if (proj == projectName && track(0).clips[sc].exists) setClipGrid(track(0).clips[sc], next);
                });
                return;
            }
            setClipGrid(c, next);
            setGrid(eng.song, c);
            say(std::string("Grille ") + gridName(next) + (next == STEP ? " (binaire)" : " (ternaire)"), 1.2f);
            return;
        }
        if (B_CLEAR.contains(x, y)) {   // tout le clip d'un coup : on demande
            size_t n = c.notes.size();
            if (!n) { say("Ce clip est déjà vide"); return; }
            std::string proj = projectName;
            int t = selTrack, sc = selScene;
            askConfirm("Effacer " + (n > 1 ? "les " + std::to_string(n) + " notes" : std::string("la note")) + " de « " + c.name + " » (" + track(t).name + ") ?\nLe clip reste, vide. UNDO les ramène.",
                       "Effacer", [this, proj, t, sc]() {
                if (proj != projectName || !track(t).clips[sc].exists) return;
                undoCheck = 0.f; updateUndo();   // une étape à part
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                track(t).clips[sc].notes.clear();
                track(t).clips[sc].transpose = 0;
            });
            return;
        }
        if (B_INST.contains(x, y)) { instReturn = V_EDIT; view = V_INST; }
        if (kit) for (int b = 0; b < 4; b++) if (bankBox(b).contains(x, y)) { padBankButton(b); return; }
        if (!kit && (B_OCT_DN.contains(x, y) || B_OCT_UP.contains(x, y))) {
            bool up = B_OCT_UP.contains(x, y);
            button(up ? Btn::OCT_UP : Btn::OCT_DOWN);   // les pads suivent
            editScroll[selTrack] += (up ? -12.f : 12.f) * rh;
            clampScroll();
        }
        return;
    }
    if (y >= TAB_Y) {   // onglets des mesures
        if (!kit && x >= tabsRight(kit)) {   // SHIFT : par octave
            if (B_TR_DN.contains(x, y)) transposeClip(c, shift ? -12 : -1);
            else if (B_TR_UP.contains(x, y)) transposeClip(c, shift ? 12 : 1);
            else if (B_TR_VAL.contains(x, y)) transposeClip(c, 0);
            else if (B_CONSO.contains(x, y)) consolidateClip(c);
            return;
        }
        int bars = std::max(1, c.len / gBar);
        int p = (x - 10) * bars / (tabsRight(kit) - 10);
        if (p < 0 || p >= bars) return;
        if (pasteMode == P_BAR) { pasteBar(p); editPage = p; return; }
        editPage = p;
        eg = EditGesture();   // appui long : menu de la mesure
        eg.kind = E_TAB; eg.step = p; eg.x0 = x; eg.y0 = y; eg.t0 = time;
        drag = D_EDIT;
        return;
    }
    int step = editPage * gSpb + (x - gridX0(kit)) / cellW(kit);
    bool inGrid = x >= gridX0(kit) && x < gridX0(kit) + gSpb * cellW(kit);

    if (bass && y >= GY + BASS_ROWS * rh) {   // rangées Accent et Slide
        if (!inGrid) return;
        bool accentRow = y < GY + BASS_ROWS * rh + 4 + STRIP_H + 2;
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        for (auto& n : c.notes)
            // La case de départ, ou n'importe quelle case couverte par une note longue.
            if (n.tick / gStep <= step && step <= (n.tick + std::max(1, bassLen(c, n)) - 1) / gStep) {
                if (accentRow) { n.accent = !n.accent; return; }
                n.slide = !n.slide;
                if (n.slide) {
                    std::string t = tr.inst->valueText(AcidBass::SLIDE);
                    if (!bassGap(c, n)) say("Slide : il faut une note après pour glisser vers elle", 2.5f);
                    else if (t == "Aucun") say("« Glissé » est sur Aucun : monte-le dans le son de la basse", 3.f);
                    else say("Glisse vers la note suivante (" + t + ")", 1.5f);
                }
                return;
            }
        return;
    }
    if (y >= GY + visibleH(tr, rh)) return;
    int row = (int)((y - GY + editScroll[selTrack]) / rh);
    if (row < 0 || row >= editRows()) return;

    eg = EditGesture();
    eg.row = row; eg.x0 = x; eg.y0 = y; eg.t0 = time;
    drag = D_EDIT;

    if (x < gridX0(kit)) {   // colonne des noms / clavier
        eg.kind = E_KEYS;
        if (kit) selSound[selTrack] = rowPitch(row);   // les potentiomètres règlent ce son
        eg.scroll0 = editScroll[selTrack];
        if (kit) {
            auto* dk = dynamic_cast<DrumKit*>(tr.inst.get());
            eg.level0 = dk ? dk->levelDb[rowPitch(row)] : 0;
            audition(selTrack, rowPitch(row), 110, 0.f);
        } else audition(selTrack, std::clamp(rowPitch(row) + c.transpose, 0, 127), 100, 0.3f);
        return;
    }
    if (!inGrid || step >= c.len / gStep) { drag = D_NONE; return; }
    eg.kind = E_CELL;
    if (kit) selSound[selTrack] = rowPitch(row);
    eg.step = eg.lastStep = step;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    eg.snapshot = c.notes;
    int pitch = rowPitch(row), tick = step * gStep;
    for (size_t i = 0; i < c.notes.size(); i++) {
        const Note& n = c.notes[i];
        bool hit = kit ? (n.pitch == pitch && n.tick == tick)
                       : (n.pitch == pitch && tick >= n.tick && tick < n.tick + std::max(bass ? bassLen(c, n) : n.len, gStep));
        if (hit) {
            eg.noteIndex = (int)i; eg.vel0 = n.vel; eg.orig = n;
            // Prise par sa fin (dernière case, ou tiers droit d'une note d'un pas) : on l'allonge ;
            // prise ailleurs : on la déplace.
            int shown = bass ? bassLen(c, n) : n.len;
            int lastStep = (n.tick + std::max(shown, gStep) - 1) / gStep;
            int inCell = (x - gridX0(kit)) % cellW(kit);
            bool single = shown <= gStep;
            eg.resizing = !kit && step == lastStep && (!single || inCell > cellW(kit) * 2 / 3);
            eg.moving = !eg.resizing;
            return;
        }
    }
    // Case vide : on pose une note tout de suite (vélocité 100, comme JossLink).
    if (bass)
        c.notes.erase(std::remove_if(c.notes.begin(), c.notes.end(), [&](const Note& n) { return n.tick == tick; }), c.notes.end());
    Note n; n.tick = tick; n.pitch = pitch; n.vel = noteVel[selTrack];
    n.len = bass ? 14 : gStep;
    c.notes.push_back(n);
    eg.noteIndex = bass ? bassFit(c, (int)c.notes.size() - 1) : (int)c.notes.size() - 1;
    eg.added = true; eg.painting = kit; eg.paintOn = true;
    if (!eng.isPlaying()) audition(selTrack, c.heard(n), 100, kit ? 0.f : 0.25f);
}

void App::moveEditor(int x, int y) {
    setGrid(eng.song, track(selTrack).clips[selScene]);
    Track& tr = track(selTrack);
    Clip& c = tr.clips[selScene];
    bool kit = tr.isKit();
    int rh = editRowH();
    int dx = x - eg.x0, dy = y - eg.y0;
    if (!eg.moved && dx * dx + dy * dy > 12 * 12) eg.moved = true;
    if (!eg.moved) return;

    if (eg.kind == E_KEYS) {
        if (!eg.levelMode && !eg.scrollMode) {
            if (kit && std::abs(dx) > std::abs(dy)) eg.levelMode = true; else eg.scrollMode = true;
        }
        if (eg.levelMode) {
            if (auto* dk = dynamic_cast<DrumKit*>(tr.inst.get()))
                dk->levelDb[rowPitch(eg.row)] = std::clamp(eg.level0 + (int)std::lround(dx * 26.0 / labelW(true)),
                                                 DrumKit::LEVEL_MIN_DB, DrumKit::LEVEL_MAX_DB);
        } else {
            editScroll[selTrack] = eg.scroll0 - dy;
            clampScroll();
        }
        return;
    }
    if (eg.kind != E_CELL || !c.exists) return;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    if (eg.velMode) {
        if (eg.noteIndex >= 0 && eg.noteIndex < (int)c.notes.size())
            c.notes[eg.noteIndex].vel = std::clamp(eg.vel0 + (eg.y0 - y) * 127 / (3 * rh), 1, 127);
        return;
    }
    int step = editPage * gSpb + std::clamp((x - gridX0(kit)) / cellW(kit), 0, gSpb - 1);
    step = std::min(step, c.len / gStep - 1);
    int pitch = rowPitch(eg.row);
    if (eg.moving) {
        // Déplacer : dans le temps (cases) et en hauteur (lignes, ou autre son pour la batterie).
        if (eg.noteIndex < 0 || eg.noteIndex >= (int)c.notes.size()) return;
        Note& n = c.notes[eg.noteIndex];
        int yy = std::clamp(y, GY, GY + visibleH(tr, rh) - 1);   // pas sur Accent / Slide
        int row = std::clamp((int)((yy - GY + editScroll[selTrack]) / rh), 0, editRows() - 1);
        int origStep = eg.orig.tick / gStep;
        int ns = std::clamp(origStep + (step - eg.step), 0, c.len / gStep - 1);
        int np = rowPitch(row);
        bool pitchChanged = np != n.pitch;
        n.tick = ns * gStep + (eg.orig.tick % gStep);
        n.pitch = np;
        if (kit) selSound[selTrack] = np;
        if (pitchChanged && !eng.isPlaying()) audition(selTrack, c.heard(n), 100, kit ? 0.f : 0.2f);
        eg.lastStep = step;
        return;
    }
    if (kit) {
        // Peindre : la première case décide (allumer ou éteindre) pour toutes celles qu'on traverse.
        if (!eg.painting) {
            eg.painting = true; eg.paintOn = false;
            if (eg.noteIndex >= 0 && eg.noteIndex < (int)c.notes.size()) c.notes.erase(c.notes.begin() + eg.noteIndex);
            eg.noteIndex = -1;
        }
        if (step == eg.lastStep) return;
        int a = std::min(step, eg.lastStep), b = std::max(step, eg.lastStep);
        for (int s = a; s <= b; s++) {
            int tick = s * gStep;
            auto it = std::find_if(c.notes.begin(), c.notes.end(), [&](const Note& n) { return n.pitch == pitch && n.tick == tick; });
            if (eg.paintOn && it == c.notes.end()) { Note n; n.tick = tick; n.pitch = pitch; n.vel = noteVel[selTrack]; n.len = gStep; c.notes.push_back(n); }
            if (!eg.paintOn && it != c.notes.end()) c.notes.erase(it);
        }
        eg.lastStep = step;
    } else if (eg.noteIndex >= 0 && eg.noteIndex < (int)c.notes.size()) {
        // Glisser à droite / à gauche depuis une note (nouvelle ou déjà posée) : elle s'allonge / se raccourcit.
        // Sa fin suit le doigt ; elle garde au moins un pas.
        Note& n = c.notes[eg.noteIndex];
        int steps = std::max(1, step - n.tick / gStep + 1);
        n.len = (tr.type == T_BASS && steps == 1) ? 14 : steps * gStep;
        if (tr.type == T_BASS) n.len = bassLen(c, n);   // s'arrête à la note suivante
        eg.lastStep = step;
    }
}

void App::releaseEditor(int x, int y) {
    setGrid(eng.song, track(selTrack).clips[selScene]);
    Track& tr = track(selTrack);
    Clip& c = tr.clips[selScene];
    bool kit = tr.isKit();
    if (eg.kind == E_CELL && c.exists && !eg.velMode) {
        int dx = x - eg.x0, dy = y - eg.y0;
        int bars = std::max(1, c.len / gBar);
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (bars > 1 && std::abs(dx) > 3.5f * cellW(kit) && std::abs(dx) > 2 * std::abs(dy) && time - eg.t0 < 0.35f) {
            // Glissement rapide : on annule la peinture et on change de mesure.
            c.notes = eg.snapshot;
            editPage = std::clamp(editPage + (dx < 0 ? 1 : -1), 0, bars - 1);
        } else if (!eg.moved && !eg.added && eg.noteIndex >= 0 && eg.noteIndex < (int)c.notes.size()) {
            c.notes.erase(c.notes.begin() + eg.noteIndex);   // simple toucher sur une note : on l'enlève
        } else if (eg.moving && eg.moved && eg.noteIndex >= 0 && eg.noteIndex < (int)c.notes.size()) {
            // Note déposée : elle remplace celle qui était à cette place (la basse ne joue qu'une note à la fois).
            Note moved = c.notes[eg.noteIndex];
            bool bass = tr.type == T_BASS;
            std::vector<Note> keep;
            for (size_t i = 0; i < c.notes.size(); i++) {
                const Note& o = c.notes[i];
                if ((int)i == eg.noteIndex) continue;
                bool clash = bass ? o.tick == moved.tick : (o.pitch == moved.pitch && o.tick == moved.tick);
                if (!clash) keep.push_back(o);
            }
            keep.push_back(moved);
            c.notes = std::move(keep);
            if (bass) bassFit(c, (int)c.notes.size() - 1);
        }
    }
    eg = EditGesture();
}

// Appelé à chaque image : un appui long (0,4 s) immobile sur une note passe en réglage de vélocité.
void App::updateEditor() {
    if (drag == D_EDIT && eg.kind == E_TAB && !eg.moved && time - eg.t0 >= 0.5f) {
        int p = eg.step;
        drag = D_NONE; eg = EditGesture();
        barMenu(p);
        return;
    }
    if (drag != D_EDIT || eg.kind != E_CELL || eg.moved || eg.velMode || eg.noteIndex < 0) return;
    if (time - eg.t0 < 0.4f) return;
    Clip& c = track(selTrack).clips[selScene];
    if (eg.noteIndex >= (int)c.notes.size()) return;
    eg.velMode = true;
    eg.vel0 = c.notes[eg.noteIndex].vel;
}

// ---------------------------------------------------------------- dessin

void App::drawEditor() {
    setGrid(eng.song, track(selTrack).clips[selScene]);
    const Track& tr = track(selTrack);
    static const Clip empty;
    const Clip& c = tr.clips[selScene].exists ? tr.clips[selScene] : empty;
    bool kit = tr.isKit(), bass = tr.type == T_BASS;
    int rh = editRowH(), cw = cellW(kit), gx = gridX0(kit), lw = labelW(kit);
    int bars = std::max(1, c.len / gBar);
    int pos = eng.playingClip(selTrack) == selScene ? eng.clipPos(selTrack) : -1;
    int headStep = pos >= 0 ? pos / gStep : -1;

    // Barre du haut
    button3d(cv, B_BACK, "◀ Session", false);
    cv.fill(172, 66, 8, 36, tr.color);
    std::string title = tr.name + " · " + (c.exists ? c.name : "(vide)");
    if (recording) drawRecTitle({168, 62, B_GRID.x - 174, 44}, title);
    else cv.textFit({190, 62, B_GRID.x - 198, 44}, title, 3, TEXT);
    button3d(cv, B_GRID, gridName(gStep), gStep != STEP, 0xB78CE0);   // nom long : sur 2 lignes, sans passer sous les boutons
    for (int i = 0; i < 3; i++)
        button3d(cv, B_LEN[i], std::to_string(LEN_BARS[i]) + " mes.", c.len == LEN_BARS[i] * gBar, tr.color);
    if (!kit) { button3d(cv, B_OCT_DN, "Oct▼", false); button3d(cv, B_OCT_UP, "Oct▲", false); }
    else {   // banques de sons A à D (comme les boutons Pad Bank) ; un point : la banque a des sons
        const auto* dkb = dynamic_cast<const DrumKit*>(tr.inst.get());
        for (int b = 0; b < 4; b++) {
            Box r = bankBox(b);
            button3d(cv, r, std::string(1, char('A' + b)), padBank[selTrack] == b, tr.color);
            if (b > 0 && dkb && dkb->bankUsed(b) && padBank[selTrack] != b) cv.fill(r.x + r.w / 2 - 3, r.y + r.h - 9, 6, 5, tr.color);
        }
    }
    button3d(cv, B_CLEAR, "Effacer", false);
    button3d(cv, B_INST, "Réglages", false);

    // Lignes visibles
    cv.fill(0, GY, CONTENT_W, GB - GY, GRID_BG);
    int visH = visibleH(tr, rh);
    float scroll = editScroll[selTrack];
    int first = (int)(scroll / rh), last = std::min(editRows() - 1, (int)((scroll + visH - 1) / rh));
    const DrumKit* dk = dynamic_cast<const DrumKit*>(tr.inst.get());
    for (int row = first; row <= last; row++) {
        int y = GY + row * rh - (int)scroll;
        int top = std::max(y, GY), bot = std::min(y + rh, GY + visH);
        if (bot <= top) continue;
        int pitch = rowPitch(row);
        uint32_t rowColor = kit ? ROW_COLORS[row % 16] : tr.color;
        // Étiquette
        if (kit) {
            int lvl = dk ? dk->levelDb[pitch] : 0;
            float fl = dk ? dk->flash[pitch] : 0.f;
            uint32_t bg = mix(LABEL_BG, rowColor, fl * 0.5f);
            cv.fill(10, top + 2, lw - 4, bot - top - 4, bg);
            int tw = (lw - 4) * (lvl - DrumKit::LEVEL_MIN_DB) / (DrumKit::LEVEL_MAX_DB - DrumKit::LEVEL_MIN_DB);
            cv.fill(10, top + 2, tw, bot - top - 4, mix(bg, rowColor, 0.33f));
            cv.fill(10, top + 2, 6, bot - top - 4, rowColor);
            if (pitch == selSound[selTrack]) cv.frame(10, top + 2, lw - 4, bot - top - 4, 0xFFFFFF, 2);
            if (y >= GY && y + rh <= GY + visH) {
                bool showLvl = lvl != 0 || (eg.kind == E_KEYS && eg.levelMode && eg.row == row);
                cv.textFit({24, y + 4, lw - 34, showLvl ? rh / 2 + 4 : rh - 8}, tr.inst->soundName(pitch), 3, pitch >= DrumKit::BANK && dk && !dk->sample(pitch) ? 0x5A5A5A : TEXT);
                if (showLvl) {
                    std::string s = (lvl > 0 ? "+" : "") + std::to_string(lvl) + " dB";
                    cv.text(24, y + rh / 2 + 12, s, 2, TEXT);
                }
            }
        } else {
            bool black = isBlack(pitch);
            cv.fill(10, top + 1, lw - 4, bot - top - 2, black ? 0x111111 : 0xBDBDBD);
            if (y >= GY && y + rh <= GY + visH)
            {
                cv.text(18, y + rh / 2 - (c.transpose ? 17 : 7), noteName(pitch), 2, black ? 0x9A9A9A : DARK);
                int h = pitch + c.transpose;   // clip transposé : dessous, la note entendue
                if (c.transpose && h >= 0 && h <= 127) cv.text(18, y + rh / 2 + 6, "> " + noteName(h), 2, black ? tr.color : scaleColor(tr.color, 0.45f));
            }
            if (pitch % 12 == 0) cv.fill(gx, bot - 1, gSpb * cw, 1, 0x6A655C);
        }
        // Cases
        for (int s = 0; s < gSpb; s++) {
            int step = editPage * gSpb + s;
            int x = gx + s * cw;
            int cy = top + 2, ch = bot - top - 4;
            if (step >= c.len / gStep) { cv.fill(x + 2, cy, cw - 4, ch, INACTIVE); continue; }
            uint32_t col = step == headStep ? PLAYHEAD : ((s / gGroup) % 2 == 0 ? OFF_A : OFF_B);
            if (!kit && isBlack(pitch)) col = scaleColor(col, 0.8f);
            cv.fill(x + 2, cy, cw - 4, ch, col);
            if (kit)
                for (const Note& n : c.notes)
                    if (n.pitch == pitch && n.tick == step * gStep) noteCell(cv, x + 2, cy, cw - 4, ch, rowColor, n.vel, step == headStep);
        }
        // Notes mélodiques : des barres sur leur durée
        if (!kit)
            for (const Note& n : c.notes) {
                if (n.pitch != pitch) continue;
                int s0 = n.tick / gStep - editPage * gSpb;
                int nl = bass ? bassLen(c, n) : n.len;   // basse : telle qu'elle est jouée, coupée par la suivante
                int s1 = (n.tick + std::max(nl, gStep) - 1) / gStep - editPage * gSpb;
                if (s1 < 0 || s0 >= gSpb) continue;
                int a = std::max(0, s0), b = std::min(gSpb - 1, s1);
                int nx = gx + a * cw + 2, nw = (b - a + 1) * cw - 4;
                if (bass && nl < gStep) nw = cw * 2 / 3;
                bool head = headStep >= 0 && headStep * gStep >= n.tick && headStep * gStep < n.tick + nl;
                noteCell(cv, nx, top + 3, nw, bot - top - 6, tr.color, n.vel, head);
                if (s1 < gSpb && nw >= 24)   // poignée : prendre ici pour allonger
                    cv.fill(nx + nw - 9, top + 3 + (bot - top - 6) / 4, 4, (bot - top - 6) / 2, 0x1A1A1A);
                if (n.accent) cv.frame(nx, top + 3, nw, bot - top - 6, 0xFFFFFF, 2);
            }
    }
    // Barre de défilement
    int total = editRows() * rh;
    if (total > visH) {
        int bh = std::max(30, visH * visH / total);
        int by = GY + (int)((visH - bh) * scroll / (total - visH));
        cv.fill(CONTENT_W - 6, GY, 6, visH, 0x262420);
        cv.fill(CONTENT_W - 6, by, 6, bh, 0x8C867B);
    }
    // Basse : rangées Accent et Slide
    if (bass) {
        const char* labels[2] = {"Accent", "Slide"};
        for (int k = 0; k < 2; k++) {
            int y = GY + BASS_ROWS * rh + 4 + k * (STRIP_H + 4);
            cv.fill(10, y, lw - 4, STRIP_H, LABEL_BG);
            cv.text(18, y + STRIP_H / 2 - 7, labels[k], 2, DIM);
            for (int s = 0; s < gSpb; s++) {
                int step = editPage * gSpb + s;
                bool on = false;
                for (const Note& n : c.notes)
                    if ((k == 0 ? n.accent : n.slide) && n.tick / gStep <= step && step <= (n.tick + std::max(1, bassLen(c, n)) - 1) / gStep) on = true;
                uint32_t col = on ? (k == 0 ? RED : 0xE8C547) : ((s / gGroup) % 2 ? OFF_B : OFF_A);
                if (step >= c.len / gStep) col = INACTIVE;
                cv.fill(gx + s * cw + 2, y, cw - 4, STRIP_H, col);
            }
        }
    }
    // Vélocité en cours de réglage
    if (eg.kind == E_CELL && eg.velMode && eg.noteIndex >= 0 && eg.noteIndex < (int)c.notes.size()) {
        int v = c.notes[eg.noteIndex].vel;
        int s = eg.step - editPage * gSpb;
        int y = GY + eg.row * rh - (int)scroll;
        Box b{gx + s * cw + cw / 2 - 40, y + rh / 2 - 22, 80, 44};
        cv.fill(b, 0x000000); cv.frame(b, 0xFFFFFF, 2);
        cv.textCentered(b, std::to_string(v), 3, TEXT);
    }
    // Onglets des mesures
    for (int p = 0; p < bars; p++) {
        int tabW = tabsRight(kit) - 10, tx = 10 + p * tabW / bars, tw = tabW / bars - 6;
        Box r{tx, TAB_Y, tw, TAB_H};
        bool any = false;
        for (const Note& n : c.notes) if (n.tick >= p * gBar && n.tick < (p + 1) * gBar) any = true;
        bool playingHere = pos >= 0 && pos / gBar == p;
        cv.fill(r, p == editPage ? 0x55514A : LABEL_BG);
        cv.textCentered(r, (tw >= 130 ? "Mesure " : "") + std::to_string(p + 1), 2, p == editPage ? 0xFFFFFF : 0x8C867B);
        if (any) cv.fill(tx + 10, TAB_Y + TAB_H / 2 - 4, 8, 8, tr.color);
        if (playingHere) cv.fill(tx, TAB_Y + TAB_H - 4, tw, 4, 0xFFFFFF);
    }
    if (!kit) {   // transposition : − valeur + et Consolide
        int v = c.transpose;
        button3d(cv, B_TR_DN, "-", false, TEXT, 3);
        button3d(cv, B_TR_UP, "+", false, TEXT, 3);
        cv.focusable(B_TR_VAL);
        cv.fill(B_TR_VAL, v ? tr.color : LABEL_BG);
        cv.textCentered({B_TR_VAL.x, B_TR_VAL.y + 4, B_TR_VAL.w, 12}, "transposer", 1, v ? DARK : DIM);
        cv.textCentered({B_TR_VAL.x, B_TR_VAL.y + 16, B_TR_VAL.w, 30}, signedText(v), 3, v ? DARK : TEXT);
        cv.focusable(B_CONSO);
        cv.fill(B_CONSO, v ? 0xE8C547 : PANEL2);
        cv.frame(B_CONSO, v ? 0xE8C547 : LINE);
        cv.textCentered(B_CONSO, "Consolide", 3, v ? DARK : 0x6A6A6A);
    }
}

// ---------------------------------------------------------------- réglages d'un instrument

std::vector<App::ParamRow> App::layoutParams() {
    std::vector<ParamRow> rows;
    Track& tr = track(selTrack);
    const int COL_X[2] = {20, 590}, CW = 520;
    auto groups = tr.inst->paramGroups();
    const int Y0 = groups.empty() ? 130 : 178;   // sous les onglets des groupes
    int col = 0, y = Y0;
    auto place = [&](int h) { if (y + h > 790 && col == 0) { col = 1; y = Y0; } };
    auto addSlider = [&](int idx) {
        place(88);
        ParamRow r; r.index = idx;
        r.area = {COL_X[col], y, CW, 84};
        r.bar = {COL_X[col], y + 34, CW, 40};
        rows.push_back(r); y += 98;
    };
    std::vector<int> list;
    if (!groups.empty()) {
        int g = std::clamp(instGroup[selTrack], 0, (int)groups.size() - 1);
        for (int i : groups[g].params) if (i < 0 || tr.inst->paramVisible(i)) list.push_back(i);
    } else {
        list.push_back(-1);
        for (int i = 0; i < (int)tr.inst->params.size(); i++) if (tr.inst->paramVisible(i)) list.push_back(i);
    }
    for (int i : list) {
        if (i < 0) { addSlider(i); continue; }
        const Param& p = tr.inst->params[i];
        if (!p.isChoice()) { addSlider(i); continue; }
        int n = (int)p.choices.size();
        int perRow = std::min(n, n > 6 ? 4 : 3);
        int lines = (n + perRow - 1) / perRow;
        place(34 + lines * 60);
        ParamRow r; r.index = i;
        int bw = (CW - (perRow - 1) * 8) / perRow;
        for (int k = 0; k < n; k++)
            r.buttons.push_back({COL_X[col] + (k % perRow) * (bw + 8), y + 34 + (k / perRow) * 60, bw, 52});
        r.area = {COL_X[col], y, CW, 34 + lines * 60};
        rows.push_back(r); y += 44 + lines * 60;
    }
    return rows;
}

Box App::instPad(int i) const { return {590 + (i % 4) * 136, 126 + (3 - i / 4) * 166, 130, 160}; }   // pad 1 en bas à gauche

Box App::instTab(int g, int n) const {
    int w = (CONTENT_W - 20 - (n - 1) * 6) / n;
    return {10 + g * (w + 6), 116, w, 52};
}

void App::touchInst(int x, int y) {
    if (B_BACK.contains(x, y)) { view = instReturn; return; }
    if (track(selTrack).type == T_DRUMS && B_BUS.contains(x, y)) { openBus(true); return; }
    if (track(selTrack).type == T_DRUMS && B_KIT.contains(x, y)) { pickKit(); return; }
    if (track(selTrack).type == T_DRUMS && B_KITSET.contains(x, y)) { pickDrumSet(); return; }
    auto groups = track(selTrack).inst->paramGroups();
    for (int g = 0; g < (int)groups.size(); g++)
        if (instTab(g, (int)groups.size()).contains(x, y)) {
            instGroup[selTrack] = g;
            knobPage[selTrack] = groupFirstPage(g);   // les potards suivent l'onglet
            return;
        }
    if (track(selTrack).isKit())
        for (int i = 0; i < DrumKit::BANK; i++)
            if (instPad(i).contains(x, y)) { openSamples(selTrack, padBank[selTrack] * DrumKit::BANK + i); return; }
    for (auto& row : layoutParams()) {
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

void App::drawInst() {
    Track& tr = track(selTrack);
    button3d(cv, B_BACK, "◀ Retour", false);
    cv.fill(172, 66, 8, 36, tr.color);
    cv.text(190, 73, "Réglages · " + tr.name, 3, TEXT);
    cv.text(590, 80, tr.isKit() ? std::string("Touche un pad à changer") : "Les pads jouent cet instrument.", 2, DIM);
    auto groups = tr.inst->paramGroups();
    for (int g = 0; g < (int)groups.size(); g++)
        button3d(cv, instTab(g, (int)groups.size()), groups[g].name, g == instGroup[selTrack], tr.color);
    const DrumKit* dk = dynamic_cast<const DrumKit*>(tr.inst.get());
    for (auto& row : layoutParams()) {
        std::string name = row.index < 0 ? (tr.isKit() ? "Volume du kit" : "Volume") : tr.inst->paramLabel(row.index);
        cv.text(row.area.x, row.area.y + 4, name, 3, TEXT);
        if (!row.buttons.empty()) {
            const Param& p = tr.inst->params[row.index];
            for (size_t b = 0; b < row.buttons.size(); b++)
                button3d(cv, row.buttons[b], p.choices[b], p.index() == (int)b, tr.color,
                         Canvas::textWidth(p.choices[b], 3) <= row.buttons[b].w - 10 ? 3 : 2);
        } else {
            cv.focusable(row.area, row.index);
            float v = paramValue(row.index);
            std::string pct = paramText(row.index);
            cv.text(row.area.x + row.area.w - Canvas::textWidth(pct, 3), row.area.y + 4, pct, 3, TEXT);
            cv.fill(row.bar, PANEL2);
            cv.fill(row.bar.x, row.bar.y, (int)(row.bar.w * v), row.bar.h, tr.color);
            cv.frame(row.bar, LINE);
        }
    }
    if (dk)
        for (int i = 0; i < DrumKit::BANK; i++) {   // les 16 pads et leur sample
            int p = padBank[selTrack] * DrumKit::BANK + i;
            Box r = instPad(i);
            bool smp = dk->sample(p) != nullptr;
            cv.focusable(r);
            cv.fill(r, mix(smp ? mix(tr.color, 0x000000, 0.6f) : PANEL2, 0xFFFFFF, padFlash[i] * 0.5f));
            cv.frame(r, LINE);
            cv.text(r.x + 8, r.y + 8, std::string(1, char('A' + p / DrumKit::BANK)) + std::to_string(i + 1), 2, DIM);
            cv.textFit({r.x + 8, r.y + 34, r.w - 14, r.h - 64}, dk->soundName(p), 2, TEXT);
            cv.text(r.x + 8, r.y + r.h - 22, smp ? "sample" : p < DrumKit::BANK ? "origine" : "vide", 1, DIM);
        }
    if (tr.type == T_DRUMS) {
        bool on = eng.song.drumBus.params[MasterBus::ON].index() == 1;
        button3d(cv, B_BUS, on ? "Drum Buss : actif" : "Drum Buss…", on, 0x5BD16A);
        button3d(cv, B_KIT, "Batterie d'un autre morceau…", false, 0xE8E8E8, 3);
        button3d(cv, B_KITSET, "Batterie d'un DrumSet…", false, 0xE8E8E8, 3);
    }
}

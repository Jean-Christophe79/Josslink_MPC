// Vue Session : 4 pistes × 6 scènes. Le ▶ d'un clip le lance, toucher le clip ouvre le séquenceur,
// toucher l'en-tête d'une piste ouvre les réglages de son instrument.
#include "app.h"
#include <algorithm>
#include <cmath>

namespace {

const uint32_t PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A;
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, GREEN = 0x5BD16A;

const int GX = 10, COL_W = 256, COL_GAP = 8;
// En setlist, le bandeau du morceau (60-116) prend la place d'une rangée : en-têtes et scènes descendent.
int HEAD_Y = 60, ROW_Y = 124, VIS = NSCENES;   // VIS : rangées de scènes visibles
const int HEAD_H = 56;
const int ROW_H = 111, SLOT_H = 103, LAUNCH_W = 70;
void layoutFor(bool setlistBar) {
    HEAD_Y = setlistBar ? 120 : 60;
    ROW_Y = setlistBar ? 184 : 124;
    VIS = setlistBar ? NSCENES - 1 : NSCENES;
}
const int SCENE_X = GX + NTRACKS * COL_W, SCENE_W = App::CONTENT_W - SCENE_X;
const int TOP_H_SESSION = 56;

const uint32_t SCENE_PAL[6] = {0x4A90D9, 0x70AD47, 0xED7D31, 0xC9A227, 0xB05FC0, 0x3DB8A8};

// Bandeau du morceau, et « Enregistrer » à sa droite (à côté de « Ouvrir… »)
const Box S_BAR{GX, 60, App::CONTENT_W - GX - 158, 54}, S_SAVE{App::CONTENT_W - 150, 60, 150, 54};

Box muteBox(int t) { int x = GX + t * COL_W, w = COL_W - COL_GAP; return {x + w - 58, HEAD_Y + 8, 50, 40}; }

std::string barsLabel(int len, int bar) {
    int bars = std::max(1, len / bar);
    return std::to_string(bars) + (bars > 1 ? " mesures" : " mesure");
}

}  // namespace

uint32_t App::sceneColor(int s) { return SCENE_PAL[((s % 6) + 6) % 6]; }

// « boucle », « ×4→3 », « ×2→■ » ; pendant la lecture : « 2/4→3 ».
std::string App::followLabel(int s) const {
    const Song& sg = eng.song;
    int n = sg.sceneRepeat[s];
    if (n <= 0) return "boucle";
    int f = sg.followOf(s), at = eng.isPlaying() && eng.chainScene() == s ? std::min(eng.chainLoop(), n) : 0;
    return (at ? std::to_string(at) + "/" : std::string("×")) + std::to_string(n) + "→" + (f < 0 ? "■" : std::to_string(f + 1));
}

// Appui long sur une scène.
void App::sceneMenu(int s) {
    const Song& sg = eng.song;
    int n = sg.sceneRepeat[s], f = sg.followOf(s);
    std::string now = n <= 0 ? "en boucle" : "× " + std::to_string(n) + ", puis " + (f < 0 ? "Stop" : "scène " + std::to_string(f + 1));
    askList("Scène " + std::to_string(s + 1), {"Enchaînement : " + now + "…", "Supprimer la scène…"}, [this, s](int i) {
        if (s >= eng.song.scenes) return;
        if (i == 0) { askFollow(s); return; }
        if (eng.song.scenes <= 1) { say("C'est la dernière scène"); return; }
        int clips = 0;
        for (int t = 0; t < NTRACKS; t++) clips += track(t).clips[s].exists;
        askConfirm("Supprimer la scène " + std::to_string(s + 1) + " ?\n" + (clips ? std::to_string(clips) +
                   (clips > 1 ? " clips supprimés" : " clip supprimé") + ", les" : "Les") + " scènes suivantes remontent.", "Supprimer",
                   [this, s] { deleteScene(s); });
    });
}

void App::openEditor(int t, int s) {
    layoutFor(topBand());
    selTrack = t; selScene = s;
    ensureClip(t, s);
    editPage = 0;
    eg = EditGesture();
    // Mélodique : on cadre l'octave jouée par les pads.
    if (!track(t).isKit()) {
        int top = std::min(96, track(t).viewBase + 11);
        editScroll[t] = (float)((96 - top) * editRowH());
    }
    clampScroll();
    view = V_EDIT;
}

// ---------------------------------------------------------------- menu du clip (appui long)

static const char* MENU_LABELS[9] = {"Ouvrir", "Copier", "Couper", "Coller", "Dupliquer",
                                               "Renommer…", "Enregistrer…", "Charger…", "Supprimer"};
static const int MENU_W = 300, MENU_ITEM_H = 58;

Box App::menuItemBox(int i) const {
    layoutFor(topBand());
    int x = GX + menuT * COL_W + 40, y = ROW_Y + (menuS - sceneTop) * ROW_H + SLOT_H / 2;
    x = std::min(x, CONTENT_W - MENU_W);
    y = std::clamp(y, TOP_H_SESSION, 795 - M_COUNT * MENU_ITEM_H - 50);
    return {x + 8, y + 46 + i * MENU_ITEM_H, MENU_W - 16, MENU_ITEM_H - 6};
}

bool App::menuItemEnabled(int i) const {
    layoutFor(topBand());
    const Clip& c = track(menuT).clips[menuS];
    switch (i) {
        case M_PASTE: return clipboardType >= 0 && (clipboardType == track(menuT).type ||
                             (track(menuT).isKit() && (clipboardType == T_DRUMS || clipboardType == T_PERC)));
        case M_DUP: {
            if (!c.exists) return false;
            for (int s = menuS + 1; s < eng.song.scenes; s++) if (!track(menuT).clips[s].exists) return true;
            return false;
        }
        case M_OPEN: case M_LOAD: return true;
        case M_SAVE: return c.exists && !clipsDir.empty();
        default: return c.exists;
    }
}

void App::menuAction(int i) {
    layoutFor(topBand());
    menuOpen = false;
    if (!menuItemEnabled(i)) return;
    Track& tr = track(menuT);
    Clip& c = tr.clips[menuS];
    auto removeClip = [&](Clip& k, int scene) {
        if (eng.playingClip(menuT) == scene || eng.queuedClip(menuT) == scene) eng.stopClip(menuT);
        k = Clip();
    };
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    switch (i) {
        case M_OPEN: openEditor(menuT, menuS); break;
        case M_COPY: clipboard = c; clipboardType = tr.type; break;
        case M_CUT: clipboard = c; clipboardType = tr.type; removeClip(c, menuS); break;
        case M_PASTE: {
            bool playing = eng.playingClip(menuT) == menuS;
            c = clipboard;
            c.exists = true;
            if (playing && c.len <= 0) eng.stopClip(menuT);
            break;
        }
        case M_DUP:
            for (int s = menuS + 1; s < eng.song.scenes; s++)
                if (!tr.clips[s].exists) {
                    tr.clips[s] = c;
                    tr.clips[s].name = c.name + " bis";
                    selScene = s;
                    break;
                }
            break;
        case M_DELETE: removeClip(c, menuS); break;
        case M_RENAME: {
            int t = menuT, s = menuS;
            askText("Nom du clip", c.name, [this, t, s](const std::string& raw) {
                std::lock_guard<std::recursive_mutex> lk2(eng.mtx);
                if (track(t).clips[s].exists) track(t).clips[s].name = lib::cleanName(raw);
            });
            break;
        }
        case M_SAVE: saveClipAs(menuT, menuS); break;
        case M_LOAD:
            if (clipsDir.empty()) break;
            clipTargetT = menuT; clipTargetS = menuS;
            libTab = 1; libPlace = LIB_CLIPS; projPage = 0;
            enterMenu(SEC_SONGS);
            break;
    }
}

// ---------------------------------------------------------------- toucher

void App::touchSession(int x, int y) {
    layoutFor(topBand());
    if (menuOpen) {
        for (int i = 0; i < M_COUNT; i++)
            if (menuItemBox(i).contains(x, y)) { menuAction(i); return; }
        menuOpen = false;   // toucher ailleurs ferme le menu
        return;
    }
    if (recording && touchRecBar(S_BAR, x, y)) return;
    if (!recording && topBand() && touchSetlistBar(S_BAR, x, y)) return;
    if (topBand() && S_SAVE.contains(x, y)) { saveButton(); return; }
    bool inTracks = x >= GX && x < GX + NTRACKS * COL_W;
    bool inScenes = x >= SCENE_X;
    if (y >= HEAD_Y && y < HEAD_Y + HEAD_H) {
        if (inTracks) {
            int t = (x - GX) / COL_W;
            if (muteBox(t).contains(x, y)) track(t).mute = !track(t).mute;
            else if (track(t).type == T_DRUMS) { selTrack = t; openBus(true); }   // Drums : le Drum Buss
            else { selTrack = t; instReturn = V_SESSION; view = V_INST; }
        } else if (inScenes) eng.stopAll();
        return;
    }
    if (y < ROW_Y) return;
    int row = (y - ROW_Y) / ROW_H, s = sceneTop + row;
    if (row < 0 || row >= VIS || s >= sessionRows() || y >= ROW_Y + row * ROW_H + SLOT_H) return;
    sceneTop0 = sceneTop;
    if (s >= eng.song.scenes) {   // ligne « + Scène » : un toucher ajoute, un glissé fait défiler
        press = ClipPress();
        press.t = -2; press.s = s; press.x0 = x; press.y0 = y; press.t0 = time;
        drag = D_SCENES;
        return;
    }
    if (inTracks) {
        int t = (x - GX) / COL_W;
        int localX = x - (GX + t * COL_W);
        if (localX >= COL_W - COL_GAP) return;
        if (pasteMode == P_CLIP) { if (pasteClipAt(t, s)) { selTrack = t; selScene = s; } return; }
        selTrack = t; selScene = s;
        Clip& c = track(t).clips[s];
        (void)c;
        if (localX < LAUNCH_W) {   // ▶ : lancé au lever du doigt (un glissé fait défiler sans rien lancer)
            press = ClipPress();
            press.t = t; press.s = s; press.x0 = x; press.y0 = y; press.t0 = time; press.launch = true;
            drag = D_CLIP;
            return;
        }
        // Double toucher : séquenceur. Sinon le clip est sélectionné, et un appui long ouvrira le menu.
        if (lastTapT == t && lastTapS == s && time - lastTapTime < 0.4f) {
            lastTapT = -1;
            openEditor(t, s);
            return;
        }
        lastTapT = t; lastTapS = s; lastTapTime = time;
        press = ClipPress();
        press.t = t; press.s = s; press.x0 = x; press.y0 = y; press.t0 = time;
        drag = D_CLIP;
    } else if (inScenes) {
        // Plus de 6 scènes : glisser la colonne des scènes fait défiler ; un simple toucher lance.
        press = ClipPress();
        press.t = -1; press.s = s; press.x0 = x; press.y0 = y; press.t0 = time;
        sceneTop0 = sceneTop;
        drag = D_SCENES;
    }
}

// Colonne des scènes relâchée sans glisser : la scène est lancée.
void App::releaseClip() {
    layoutFor(topBand());
    if (!press.launch || press.moved) return;
    int t = press.t, s = press.s;
    const Clip& c = track(t).clips[s];
    if (!c.exists) eng.stopClip(t);
    else if (eng.playingClip(t) == s && eng.queuedClip(t) == Engine::NONE) eng.stopClip(t);
    else { eng.launchClip(t, s); if (!eng.isPlaying()) eng.play(); }   // à l'arrêt : ça démarre
}

void App::releaseScenes() {
    layoutFor(topBand());
    if (press.moved) return;
    if (press.s >= eng.song.scenes) { addScene(); return; }
    selScene = press.s; lastSelScene = selScene;
    eng.launchScene(press.s);
    if (!eng.isPlaying()) eng.play();
}

int App::sessionRows() const { return eng.song.scenes + (eng.song.scenes < ADD_SCENES ? 1 : 0); }
int App::maxSceneTop() const { layoutFor(topBand()); return std::max(0, sessionRows() - VIS); }

void App::addScene() {
    layoutFor(topBand());
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    if (eng.song.scenes >= ADD_SCENES) return;
    int s = eng.song.scenes++;
    for (Track& tr : eng.song.tracks) tr.clips[s] = Clip();
    selScene = s;
    say("Scène " + std::to_string(s + 1) + " ajoutée", 1.5f);
}

// Retire une scène : ses clips disparaissent, les suivantes remontent, l'arrangement suit.
void App::deleteScene(int s) {
    layoutFor(topBand());
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    Song& sg = eng.song;
    if (s < 0 || s >= sg.scenes || sg.scenes <= 1) return;
    if (eng.songMode()) eng.stop();
    for (int t = 0; t < NTRACKS; t++) {
        int p = eng.playingClip(t), q = eng.queuedClip(t);
        if (p >= s || q >= s) eng.stopClip(t);
        for (int k = s; k + 1 < MAX_SCENES; k++) sg.tracks[t].clips[k] = std::move(sg.tracks[t].clips[k + 1]);
        sg.tracks[t].clips[MAX_SCENES - 1] = Clip();
    }
    if (eng.chainScene() >= s || eng.chainQueued() >= s) eng.cancelChain();
    sg.removeSceneFollow(s);
    std::vector<int> arr;
    for (int v : sg.arrangement) if (v != s) arr.push_back(v > s ? v - 1 : v);
    sg.arrangement = arr;
    sg.scenes--;
    selScene = std::min(selScene, sg.scenes - 1);
    lastSelScene = selScene;
    arrFrom = 0; arrSel = -1;
    say("Scène " + std::to_string(s + 1) + " supprimée", 1.5f);
}

void App::moveSession(int x, int y) {
    layoutFor(topBand());
    int dx = x - press.x0, dy = y - press.y0;
    if (dx * dx + dy * dy > 15 * 15) press.moved = true;
    // Glisser de haut en bas (sur les clips aussi) fait défiler les scènes.
    if (drag == D_CLIP && press.moved && std::abs(dy) > std::abs(dx) && maxSceneTop() > 0) {
        drag = D_SCENES; lastTapT = -1;
    }
    if (drag == D_SCENES && press.moved)
        sceneTop = std::clamp(sceneTop0 - (int)std::lround((float)dy / ROW_H), 0, maxSceneTop());
}

void App::updateSession() {
    layoutFor(topBand());
    // Appui long sur le numéro d'une scène : enchaînement, suppression.
    if (drag == D_SCENES && press.t == -1 && !press.moved && time - press.t0 >= 0.6f && press.s < eng.song.scenes) {
        drag = D_NONE;
        sceneMenu(press.s);
        return;
    }
    if (drag != D_CLIP || press.moved || press.launch || time - press.t0 < 0.5f) return;
    drag = D_NONE;
    lastTapT = -1;
    menuOpen = true; menuT = press.t; menuS = press.s;
}

// Apprentissage MIDI : mute des pistes, clips (le ▶) et scènes visibles.
void App::sessionSpots() {
    layoutFor(topBand());
    for (int t = 0; t < NTRACKS; t++) learnSpot(muteBox(t), LT_MUTE, t, 0, 0, "Mute · " + track(t).name);
    int sEnd = std::min(eng.song.scenes, sceneTop + VIS);
    for (int s = sceneTop; s < sEnd; s++) {
        int y = ROW_Y + (s - sceneTop) * ROW_H;
        for (int t = 0; t < NTRACKS; t++)
            learnSpot({GX + t * COL_W, y, COL_W - COL_GAP, SLOT_H}, LT_CLIP, t, s, 0,
                      "Clip · " + track(t).name + ", scène " + std::to_string(s + 1));
        learnSpot({SCENE_X, y, SCENE_W, SLOT_H}, LT_SCENE, s, 0, 0, "Scène " + std::to_string(s + 1));
    }
}

void App::drawSession() {
    layoutFor(topBand());
    if (recording) drawRecBar(S_BAR);
    else if (topBand()) drawSetlistBar(S_BAR);
    bool blink = std::fmod(time, 0.4f) < 0.2f;
    // La scène choisie (boutons, pédalier…) reste visible ; sinon on garde le défilement de l'utilisateur.
    selScene = std::clamp(selScene, 0, eng.song.scenes - 1);
    if (lastSelScene < 0) lastSelScene = selScene;
    if (selScene != lastSelScene || topBand() != lastBand) {   // le bandeau prend une rangée : la scène choisie reste visible
        if (topBand() != lastBand) {
            if (topBand()) bandTop = sceneTop;
            else if (bandTop >= 0 && selScene == lastSelScene) sceneTop = bandTop;
            lastBand = topBand();
        }
        if (selScene < sceneTop) sceneTop = selScene;
        if (selScene >= sceneTop + VIS) sceneTop = selScene - VIS + 1;
        lastSelScene = selScene;
    }
    sceneTop = std::clamp(sceneTop, 0, maxSceneTop());
    const int sEnd = std::min(eng.song.scenes, sceneTop + VIS);
    const bool addRow = eng.song.scenes < ADD_SCENES && eng.song.scenes < sceneTop + VIS;
    for (int t = 0; t < NTRACKS; t++) {
        const Track& tr = track(t);
        int x = GX + t * COL_W, w = COL_W - COL_GAP;
        // En-tête : toucher = réglages de l'instrument
        cv.fill(x, HEAD_Y, w, HEAD_H, t == selTrack ? 0x3A3A3A : PANEL);
        cv.fill(x, HEAD_Y, 8, HEAD_H, tr.color);
        cv.text(x + 18, HEAD_Y + 7, tr.name, 3, TEXT);
        cv.text(x + 18, HEAD_Y + 34, "réglages →", 2, DIM);
        Box mute = muteBox(t);
        cv.fill(mute, tr.mute ? PANEL2 : 0xE8C547);
        cv.textCentered(mute, tr.mute ? "M" : "ON", 2, tr.mute ? DIM : DARK);
        int mw = (int)(std::min(1.f, meter[t] * 1.5f) * (w - 8));
        cv.fill(x + 8, HEAD_Y + HEAD_H - 4, mw, 4, tr.mute ? DIM : GREEN);
        bool rec = recording && (t == selTrack || recOnTrack(t));
        if (rec) cv.frame({x, HEAD_Y, w, HEAD_H}, 0xE03A30, 4);

        for (int s = sceneTop; s < sEnd; s++) {
            const Clip& c = tr.clips[s];
            Box r{x, ROW_Y + (s - sceneTop) * ROW_H, w, SLOT_H};
            bool isPlaying = eng.playingClip(t) == s;
            bool isQueued = eng.queuedClip(t) == s;
            bool stopQueued = isPlaying && eng.queuedClip(t) == Engine::STOP;
            if (c.exists) {
                uint32_t col = isPlaying ? tr.color : scaleColor(tr.color, 0.55f);
                if (isQueued || stopQueued) col = blink ? tr.color : scaleColor(tr.color, 0.3f);
                cv.fill(r, col);
                cv.fill(x, r.y, LAUNCH_W, SLOT_H, scaleColor(col, 0.8f));
                cv.triangleRight(x + 22, r.y + SLOT_H / 2 - 15, 30, isPlaying ? 0xFFFFFF : DARK);
                cv.text(x + LAUNCH_W + 12, r.y + 14, c.name, 3, DARK);
                cv.text(x + LAUNCH_W + 12, r.y + 46, c.transpose ? std::to_string(std::max(1, c.len / eng.song.barTicks())) + " mes. " + (c.transpose > 0 ? "+" : "") + std::to_string(c.transpose)
                                                                 : barsLabel(c.len, eng.song.barTicks()), 2, scaleColor(col, 0.35f));
                // Aperçu des notes sur toute la longueur du clip
                int px0 = x + LAUNCH_W + 12, pw = w - LAUNCH_W - 24, py = r.y + 72;
                cv.fill(px0, py, pw, 14, scaleColor(col, 0.7f));
                for (const Note& n : c.notes) {
                    if (n.tick >= c.len) continue;
                    int nx = px0 + (int)((int64_t)n.tick * pw / c.len);
                    int nw = std::max(2, (int)((int64_t)std::min(n.len, c.len - n.tick) * pw / c.len) - 1);
                    if (tr.isKit()) nw = std::max(2, pw / std::max(1, c.len / c.grid) - 1);
                    cv.fill(nx, py + 2, nw, 10, scaleColor(col, 0.25f));
                }
                int pos = isPlaying ? eng.clipPos(t) : -1;
                if (pos >= 0) cv.fill(px0, py + 16, (int)((int64_t)pw * pos / c.len), 5, 0xFFFFFF);
            } else {
                cv.fill(r, PANEL);
                cv.fill(x + LAUNCH_W / 2 - 8, r.y + SLOT_H / 2 - 8, 16, 16, LINE);
                cv.text(x + LAUNCH_W + 12, r.y + SLOT_H / 2 - 7, "+ nouveau clip", 2, 0x555555);
            }
            if (rec && s == selScene) drawRecClip(r, t == selTrack);
            else if (t == selTrack && s == selScene) cv.frame(r, 0xFFFFFF, 3);
        }
    }
    // Colonne des scènes (étroite)
    cv.fill(SCENE_X, HEAD_Y, SCENE_W, HEAD_H, PANEL);
    cv.fill(SCENE_X + 10, HEAD_Y + 20, 16, 16, TEXT);
    cv.text(SCENE_X + 34, HEAD_Y + 21, "Tout", 2, TEXT);
    for (int s = sceneTop; s < sEnd; s++) {
        Box r{SCENE_X, ROW_Y + (s - sceneTop) * ROW_H, SCENE_W, SLOT_H};
        // Couleur de la scène, la même qu'en Arrangement ; claire quand elle joue.
        bool on = false, queued = eng.isPlaying() && eng.chainQueued() == s;
        for (int t = 0; t < NTRACKS; t++) on = on || (eng.isPlaying() && eng.playingClip(t) == s);
        uint32_t col = sceneColor(s);
        cv.fill(r, on ? mix(col, 0xFFFFFF, 0.35f) : queued && blink ? scaleColor(col, 0.5f) : col);
        cv.triangleRight(SCENE_X + 8, r.y + 20, 30, on ? 0xFFFFFF : DARK);
        std::string num = std::to_string(s + 1);
        cv.text(SCENE_X + SCENE_W - 8 - Canvas::textWidth(num, s + 1 >= 10 ? 3 : 4), r.y + 22, num, s + 1 >= 10 ? 3 : 4, DARK);
        std::string f = followLabel(s);
        cv.textCentered({SCENE_X, r.y + 68, SCENE_W - 4, 24}, f, Canvas::textWidth(f, 2) > SCENE_W - 10 ? 1 : 2, DARK);
        if (s == selScene) cv.frame(r, 0xFFFFFF, 3);
    }
    if (addRow) {   // case « + Scène » après la dernière
        Box r{SCENE_X, ROW_Y + (eng.song.scenes - sceneTop) * ROW_H, SCENE_W, SLOT_H};
        cv.focusable(r);
        cv.fill(r, PANEL);
        cv.frame(r, LINE);
        cv.textCentered({r.x, r.y + 18, r.w, 36}, "+", 4, TEXT);
        cv.textCentered({r.x, r.y + 60, r.w, 24}, "Scène", 2, DIM);
        cv.text(GX + 20, r.y + SLOT_H / 2 - 7, "Toucher + pour ajouter une scène (jusqu'à " + std::to_string(ADD_SCENES) + ")", 2, 0x555555);
    }
    if (sessionRows() > VIS) {   // barre de défilement des scènes
        int total = VIS * ROW_H - (ROW_H - SLOT_H);
        int h = std::max(30, total * VIS / sessionRows());
        int y = ROW_Y + (total - h) * sceneTop / std::max(1, maxSceneTop());
        cv.fill(SCENE_X + SCENE_W - 4, ROW_Y, 4, total, LINE);
        cv.fill(SCENE_X + SCENE_W - 4, y, 4, h, GREEN);
    }
    // Molette : en-têtes, puis ligne par ligne (▶ et clip de chaque piste, puis la scène).
    for (int t = 0; t < NTRACKS; t++) {
        int x = GX + t * COL_W, w = COL_W - COL_GAP;
        cv.focusable({x, HEAD_Y, w - 62, HEAD_H});
        cv.focusable(muteBox(t));
    }
    cv.focusable({SCENE_X, HEAD_Y, SCENE_W, HEAD_H});
    for (int s = sceneTop; s < sEnd; s++) {
        for (int t = 0; t < NTRACKS; t++) {
            int x = GX + t * COL_W, w = COL_W - COL_GAP, y = ROW_Y + (s - sceneTop) * ROW_H;
            cv.focusable({x, y, LAUNCH_W, SLOT_H});
            cv.focusable({x + LAUNCH_W, y, w - LAUNCH_W, SLOT_H});
        }
        cv.focusable({SCENE_X, ROW_Y + (s - sceneTop) * ROW_H, SCENE_W, SLOT_H});
    }
    if (topBand()) {
        cv.focusable(S_SAVE);
        cv.fill(S_SAVE, PANEL2); cv.frame(S_SAVE, LINE);
        cv.textCentered(S_SAVE, "Enregistrer", 2, TEXT);
    }
    if (menuOpen) {
        cv.focusOnly();
        // Assombrir le reste, encadrer le clip, puis le menu
        cv.dim(0, 52, CONTENT_W + 4, H - 52, 0.45f);
        cv.frame(GX + menuT * COL_W, ROW_Y + (menuS - sceneTop) * ROW_H, COL_W - COL_GAP, SLOT_H, 0xFFFFFF, 3);
        Box first = menuItemBox(0);
        Box panel{first.x - 8, first.y - 46, MENU_W, 46 + M_COUNT * MENU_ITEM_H + 4};
        cv.fill(panel, 0x1E1E1E);
        cv.frame(panel, track(menuT).color, 2);
        const Clip& c = track(menuT).clips[menuS];
        cv.text(panel.x + 14, panel.y + 14, c.exists ? c.name : "Case vide", 2, DIM);
        for (int i = 0; i < M_COUNT; i++) {
            Box b = menuItemBox(i);
            bool on = menuItemEnabled(i);
            if (on) cv.focusable(b);
            cv.fill(b, PANEL2);
            if (i == M_DELETE && on) cv.fill(b.x, b.y, 6, b.h, 0xE04848);
            cv.text(b.x + 20, b.y + b.h / 2 - 10, MENU_LABELS[i], 3, on ? TEXT : 0x555555);
        }
    }
}

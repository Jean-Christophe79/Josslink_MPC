// Vue Arrangement, comme le mode Song de JossLink : une ligne par scène, le temps en abscisse.
// Chaque bloc = une scène jouée ; sa largeur = son nombre de mesures (le plus long clip de la scène).
//  - plus de 8 scènes : la ligne de la scène choisie est grande, les autres fines. On choisit à gauche (toucher, ou
//    glisser de haut en bas) ou avec les boutons de scène ; on ne pose des blocs que sur la grande ligne.
//  - toucher une ligne après la fin : ajoute cette scène au bout
//  - toucher une autre ligne dans la colonne d'un bloc : remplace la scène de ce bloc
//  - toucher un bloc : le sélectionne ; double toucher : le supprime
//  - appui long sur un bloc puis glisser à gauche / droite : le déplacer ; relâché sans bouger : menu
//  - toucher la règle : point de départ de la lecture ; PLAY (ici) joue le morceau, puis s'arrête
//    (ou enchaîne le morceau suivant de la setlist).
//  - piste audio : glisser un son le déplace (calé sur la grille visible), le toucher ouvre son menu ;
//    à gauche, « Son + » pose un son et − / + règle le niveau de toute la piste.
//  - « Enregistrer » : sauvegarde tout de suite (et renvoie le morceau à JossLink).
#include "app.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace {
const uint32_t PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111;
const uint32_t GOLD = 0xFFD23F, ACCENT = 0x70AD47;
const Box A_PLAY{10, 62, 290, 52};
// Avec le bandeau du morceau en haut, « Vider » et « Enregistrer » passent en bas.
Box clearBox(bool sl) { return sl ? Box{316, 700, 200, 70} : Box{310, 62, 170, 52}; }
Box saveBox(bool sl) { return sl ? Box{526, 700, 314, 70} : Box{490, 62, 200, 52}; }
const Box A_SLBAR{310, 62, 960, 52};   // bandeau de la setlist
const int RULER_Y = 160, LANE_Y = 200, LANES_H = 6 * 70, X0 = 180, X1 = 1270;
// Lignes des scènes : 70 de haut pour 6 scènes, un peu moins jusqu'à 8. Au-delà, celle de la scène choisie est
// grande et les autres se partagent le reste. La ligne touchée reste sous le doigt quand elle grandit.
const int BIG_H = 100;
struct Rows {
    int n, sel, thin, big;   // sel : la grande ligne, -1 = toutes pareilles
    int y(int r) const { return LANE_Y + r * thin + (sel >= 0 && r > sel ? big - thin : 0); }
    int h(int r) const { return r == sel ? big : thin; }
    int bottom() const { return y(n - 1) + h(n - 1); }
    int at(int py) const { for (int r = 0; r < n; r++) if (py >= y(r) && py < y(r) + h(r)) return r; return -1; }
};
Rows rowsOf(const Song& s, int selScene) {
    int n = std::max(1, s.scenes);
    if (n <= 8) { int h = std::min(70, LANES_H / n); return {n, -1, h, h}; }
    return {n, std::clamp(selScene, 0, n - 1), (LANES_H - BIG_H) / (n - 1), BIG_H};
}
const Box A_LEFT{10, 700, 140, 70}, A_RIGHT{160, 700, 140, 70};
const Box A_ZOUT{1000, 700, 130, 70}, A_ZIN{1140, 700, 130, 70};
const Box A_AUDIO{850, 700, 140, 70};   // piste audio (morceaux JossLink) : coupée ou non
const int AUDIO_Y = 626, AUDIO_H = 66;
// Colonne de gauche de la piste audio : poser un son, niveau de la piste.
const Box AU_ADD{96, AUDIO_Y + 2, 68, 28}, AU_DOWN{10, AUDIO_Y + 34, 40, 30}, AU_UP{124, AUDIO_Y + 34, 40, 30};

// Forme d'onde des sons de la piste audio : un pic par bloc de 512 trames, calculé une fois par son.
constexpr size_t PEAK_BLOCK = 512;
const std::vector<uint8_t>& peaksOf(const Sample& s) {
    static std::map<const Sample*, std::pair<size_t, std::vector<uint8_t>>> cache;
    auto& e = cache[&s];
    if (e.first != s.frames() || e.second.empty()) {
        e.first = s.frames();
        e.second.assign(s.frames() / PEAK_BLOCK + 1, 0);
        for (size_t i = 0; i < s.frames(); i++) {
            float v = std::max(std::fabs(s.L[i]), std::fabs(s.R[i]));
            uint8_t q = (uint8_t)std::min(255.f, v * 255.f);
            uint8_t& p = e.second[i / PEAK_BLOCK];
            if (q > p) p = q;
        }
    }
    return e.second;
}

// Pas de déplacement d'un son selon le zoom : la double croche si on la voit, sinon le temps, sinon la mesure.
int audioSnap(const Song& s, float ppb) {
    int barSteps = std::max(1, s.barTicks() / STEP), beatSteps = std::max(1, PPQ / STEP);
    float pxStep = ppb / barSteps;
    return pxStep >= 10.f ? 1 : pxStep * beatSteps >= 10.f ? beatSteps : barSteps;
}

std::string stepLabel(const Song& s, int step) {
    int barSteps = std::max(1, s.barTicks() / STEP), beatSteps = std::max(1, PPQ / STEP);
    int bar = step / barSteps, inBar = step % barSteps;
    std::string t = "mesure " + std::to_string(bar + 1) + ", temps " + std::to_string(inBar / beatSteps + 1);
    if (inBar % beatSteps) t += " + " + std::to_string(inBar % beatSteps) + "/" + std::to_string(beatSteps);
    return t;
}

struct Layout { float ppb; float total; };   // pixels par mesure, mesures en tout
}  // namespace

// Échelle automatique (tout le morceau à l'écran), multipliée par 1,5 par cran de zoom.
static Layout arrLayout(const Song& s, int zoom) {
    float total = 0;
    for (int sc : s.arrangement) total += (float)s.sceneLength(sc) / s.barTicks();
    for (const Song::AudioClip& c : s.audio)   // la piste audio peut dépasser l'arrangement
        if (c.s) total = std::max(total, ((float)c.step * STEP + c.s->seconds() * s.bpm * PPQ / 60.f) / s.barTicks());
    float ppb = std::clamp((X1 - X0) / std::max(total + 2.f, 8.f), 14.f, 120.f);
    ppb = std::clamp(ppb * std::pow(1.5f, (float)zoom), 5.f, 360.f);
    return {ppb, total};
}

void App::arrZoomStep(int dir) {
    Layout L = arrLayout(eng.song, arrZoom);
    float center = arrScroll + (X1 - X0) / L.ppb / 2;   // garde le milieu de l'écran en place
    arrZoom = std::clamp(arrZoom + dir, -4, 6);
    Layout L2 = arrLayout(eng.song, arrZoom);
    float visible = (X1 - X0) / L2.ppb;
    arrScroll = std::clamp(center - visible / 2, 0.f, std::max(0.f, L2.total + 2.f - visible));
    say(arrZoom == 0 ? "Zoom : tout le morceau" : "Zoom " + std::string(arrZoom > 0 ? "+" : "") + std::to_string(arrZoom), 1.f);
}

void App::playSongFrom(int entry) {
    if (eng.song.arrangement.empty()) { say("Arrangement vide : touche une ligne pour ajouter une scène"); return; }
    arrFrom = std::clamp(entry, 0, (int)eng.song.arrangement.size() - 1);
    eng.playSong(arrFrom);
}

void App::blockMenu(int e) {
    auto& arr = eng.song.arrangement;
    if (e < 0 || e >= (int)arr.size()) return;
    arrSel = e;
    std::string title = "Bloc " + std::to_string(e + 1) + " — scène " + std::to_string(arr[e] + 1);
    askList(title, {"Dupliquer (juste après)", "◀ Avancer", "Reculer ▶", "Jouer depuis ce bloc", "Supprimer"}, [this, e](int i) {
        auto& a = eng.song.arrangement;
        if (e >= (int)a.size()) return;
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        switch (i) {
            case 0: a.insert(a.begin() + e + 1, a[e]); arrSel = e + 1; break;
            case 1: if (e > 0) { std::swap(a[e], a[e - 1]); arrSel = e - 1; } break;
            case 2: if (e + 1 < (int)a.size()) { std::swap(a[e], a[e + 1]); arrSel = e + 1; } break;
            case 3: playSongFrom(e); break;
            case 4: a.erase(a.begin() + e); arrSel = -1; arrFrom = std::min(arrFrom, std::max(0, (int)a.size() - 1)); break;
        }
    });
}

// Sons proposés pour la piste audio : ceux des morceaux JossLink (pas les sons de batterie)
// et les samples enregistrés sur la MPC.
void App::pickAudio(int bar) {
    std::vector<std::string> names, paths;
    std::string sons = jossDir().empty() ? "" : jossDir() + "/Sons";
    if (!sons.empty())
        for (const lib::Entry& e : lib::list(sons, ".flac"))
            if (!e.folder && isSongSound(sons + "/" + e.name + ".flac")) { names.push_back(e.name); paths.push_back(sons + "/" + e.name + ".flac"); }
    if (!samplesDir.empty())
        for (const lib::Entry& e : lib::list(samplesDir, ".wav")) {
            if (!e.folder) { names.push_back(e.name + "  (sample)"); paths.push_back(samplesDir + "/" + e.name + ".wav"); }
            else for (const lib::Entry& f : lib::list(samplesDir + "/" + e.name, ".wav"))   // rangés par catégorie
                if (!f.folder) { names.push_back(f.name + "  (" + e.name + ")"); paths.push_back(samplesDir + "/" + e.name + "/" + f.name + ".wav"); }
        }
    if (names.empty()) { say("Aucun son : envoie-les avec AblejossLink (Sons) ou enregistre un sample"); return; }
    askList("Son de la piste audio, à la mesure " + std::to_string(bar + 1), names, [this, paths, bar](int i) {
        say("Chargement…", 1.f);
        SamplePtr smp = loadAudioFile(paths[i]);
        if (!smp) { say("Son illisible"); return; }
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        Song::AudioClip c;
        c.path = paths[i];
        c.step = bar * eng.song.barTicks() / STEP;
        c.s = smp;
        eng.song.audio.push_back(c);
        say("« " + smp->name + " » posé à la mesure " + std::to_string(bar + 1), 2.f);
    });
}

void App::audioClipMenu(int i) {
    const Song::AudioClip& c = eng.song.audio[i];
    std::string nm = c.s ? c.s->name : lib::title(c.path);
    int bar = c.step * STEP / eng.song.barTicks();
    askList("« " + nm + " » — mesure " + std::to_string(bar + 1),
            {"Retirer de la piste audio", "◀ Une mesure plus tôt", "Une mesure plus tard ▶", "Au début du morceau", "Niveau -3 dB", "Niveau +3 dB",
             "◀ Un temps plus tôt", "Un temps plus tard ▶", "◀ Une double croche plus tôt", "Une double croche plus tard ▶"},
            [this, i](int k) {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (i >= (int)eng.song.audio.size()) return;
        Song::AudioClip& c = eng.song.audio[i];
        int barSteps = eng.song.barTicks() / STEP;
        switch (k) {
            case 0: say("« " + (c.s ? c.s->name : std::string("son")) + " » retiré", 2.f); eng.song.audio.erase(eng.song.audio.begin() + i); break;
            case 1: c.step = std::max(0, c.step - barSteps); break;
            case 2: c.step += barSteps; break;
            case 3: c.step = 0; break;
            case 4: c.gainDb = std::max(-40, c.gainDb - 3); say("Niveau " + std::to_string(c.gainDb) + " dB", 1.5f); break;
            case 5: c.gainDb = std::min(12, c.gainDb + 3); say("Niveau " + std::to_string(c.gainDb) + " dB", 1.5f); break;
            case 6: c.step = std::max(0, c.step - PPQ / STEP); break;
            case 7: c.step += PPQ / STEP; break;
            case 8: c.step = std::max(0, c.step - 1); break;
            case 9: c.step += 1; break;
        }
        if (k >= 1 && k != 4 && k != 5) { eng.resyncBacking(); say("Son : " + stepLabel(eng.song, c.step), 1.5f); }
    });
}

// Bouton « Enregistrer » (Arrangement et Session)
void App::saveButton() {
    if (projectName.empty()) { say("Aucun morceau ouvert"); return; }
    saveNow();
    say("« " + lib::title(projectName) + " » enregistré" + (eng.song.joss.empty() ? "" : " (et pour JossLink)"), 2.f);
}

void App::touchArrangement(int x, int y) {
    auto& arr = eng.song.arrangement;
    if (A_PLAY.contains(x, y)) { if (eng.isPlaying()) eng.stop(); else playSongFrom(arrFrom); return; }
    if (saveBox(topBand()).contains(x, y)) {
        saveButton();
        return;
    }
    if (clearBox(topBand()).contains(x, y)) {
        if (arr.empty()) return;
        askConfirm("Vider l'arrangement ?\nLes clips et les scènes restent (UNDO pour revenir).", "Vider", [this]() {
            eng.stop();
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            eng.song.arrangement.clear(); arrFrom = 0; arrSel = -1;
        });
        return;
    }
    if (recording && touchRecBar(A_SLBAR, x, y)) return;
    if (!recording && topBand() && touchSetlistBar(A_SLBAR, x, y)) return;
    Layout L = arrLayout(eng.song, arrZoom);
    float visible = (X1 - X0) / L.ppb;
    float maxScroll = std::max(0.f, L.total + 2.f - visible);
    if (A_ZOUT.contains(x, y)) { arrZoomStep(-1); return; }
    if (A_ZIN.contains(x, y)) { arrZoomStep(1); return; }
    if (!eng.song.audio.empty() && A_AUDIO.contains(x, y)) {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        eng.song.audioMute = !eng.song.audioMute;
        return;
    }
    if (y >= AUDIO_Y && y < AUDIO_Y + AUDIO_H) {   // piste audio
        const Song& s = eng.song;
        if (x < X0) {
            if (AU_DOWN.contains(x, y) || AU_UP.contains(x, y)) {   // niveau de toute la piste
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                int& db = eng.song.audioDb;
                db = std::clamp(db + (AU_UP.contains(x, y) ? 1 : -1), -40, 12);
                say("Piste audio : " + std::string(db > 0 ? "+" : "") + std::to_string(db) + " dB", 1.5f);
                return;
            }
            if (y < AUDIO_Y + 32) {   // « Son + » : ajouter un son, au début du bloc de départ
                float start = 0;
                for (int e = 0; e < arrFrom && e < (int)arr.size(); e++) start += (float)s.sceneLength(arr[e]) / s.barTicks();
                pickAudio((int)std::floor(start + 0.001f));
            }
            return;
        }
        float bar = arrScroll + (x - X0) / L.ppb;
        for (int i = (int)s.audio.size() - 1; i >= 0; i--) {   // le son du dessus (le dernier posé) d'abord
            const Song::AudioClip& c = s.audio[i];
            float b0 = (float)c.step * STEP / s.barTicks();
            float b1 = b0 + std::max(0.25f, (c.s ? c.s->seconds() : 0.f) * s.bpm * PPQ / 60.f / s.barTicks());
            if (bar >= b0 && bar < b1) {   // saisi : glisser = déplacer, relâcher sans bouger = menu
                ap = ArrPress(); ap.x0 = x; ap.y0 = y; ap.t0 = time; ap.audio = i; ap.step0 = c.step;
                drag = D_ARR;
                return;
            }
        }
        say(s.audio.empty() ? "Piste audio vide : touche « Son + » à gauche pour poser un son" : "Glisse un son pour le déplacer, touche-le pour son menu");
        return;
    }
    if (A_LEFT.contains(x, y)) { arrScroll = std::max(0.f, arrScroll - visible / 2); return; }
    if (A_RIGHT.contains(x, y)) { arrScroll = std::min(maxScroll, arrScroll + visible / 2); return; }
    if (y >= RULER_Y && y < LANE_Y && x >= X0) {   // règle : point de départ = bloc sous le doigt
        float bar = arrScroll + (x - X0) / L.ppb, start = 0;
        for (int e = 0; e < (int)arr.size(); e++) {
            float len = (float)eng.song.sceneLength(arr[e]) / eng.song.barTicks();
            if (bar < start + len) { arrFrom = e; return; }
            start += len;
        }
        arrFrom = std::max(0, (int)arr.size() - 1);
        return;
    }
    if (int row = rowsOf(eng.song, selScene).at(y); row >= 0) {
        ap = ArrPress(); ap.x0 = x; ap.y0 = y; ap.t0 = time; ap.row = row;
        if (x >= X0) {
            float bar = arrScroll + (x - X0) / L.ppb, start = 0;
            for (int e = 0; e < (int)arr.size(); e++) {
                float len = (float)eng.song.sceneLength(arr[e]) / eng.song.barTicks();
                if (bar >= start && bar < start + len) { if (arr[e] == ap.row) ap.entry = e; break; }
                start += len;
            }
        }
        drag = D_ARR;
    }
}

void App::updateArrangement() {
    if (ap.audio >= 0) return;
    if (drag != D_ARR || ap.moved || ap.longDone || ap.entry < 0 || time - ap.t0 < 0.5f) return;
    ap.longDone = true;   // bloc saisi : on peut le glisser ; relâché sans bouger = menu
    arrSel = ap.entry;
    if (rowsOf(eng.song, selScene).sel >= 0) selScene = ap.row;
}

void App::moveArrangement(int x, int y) {
    if (ap.audio >= 0) {   // son de la piste audio : le suit, calé sur la grille
        if (!ap.dragged && std::abs(x - ap.x0) <= 12) return;
        ap.dragged = true;
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (ap.audio >= (int)eng.song.audio.size()) return;
        Layout L = arrLayout(eng.song, arrZoom);
        int barSteps = std::max(1, eng.song.barTicks() / STEP), snap = audioSnap(eng.song, L.ppb);
        float d = (x - ap.x0) / L.ppb * barSteps;
        int st = std::max(0, ap.step0 + (int)std::lround(d / snap) * snap);
        if (snap > 1) st = std::max(0, (int)std::lround((float)st / snap) * snap);
        Song::AudioClip& c = eng.song.audio[ap.audio];
        if (st != c.step) { c.step = st; eng.resyncBacking(); }
        return;
    }
    if (ap.x0 < X0 && ap.row >= 0) {   // colonne de gauche : glisser passe d'une scène à l'autre
        int n = eng.song.scenes, dy = y - ap.y0;
        if (n <= 8 || (!ap.dragged && std::abs(dy) <= 12)) return;
        ap.dragged = true;
        selScene = std::clamp(ap.row + (int)std::lround((float)dy * n / LANES_H), 0, n - 1);
        return;
    }
    if (!ap.longDone) {
        if (std::abs(x - ap.x0) > 20 || std::abs(y - ap.y0) > 20) ap.moved = true;
        return;
    }
    auto& arr = eng.song.arrangement;
    if (ap.entry < 0 || ap.entry >= (int)arr.size()) return;
    if (std::abs(x - ap.x0) > 12) ap.dragged = true;
    if (!ap.dragged) return;
    // Place visée : le bloc sous le doigt (au-delà de la fin : la dernière place).
    Layout L = arrLayout(eng.song, arrZoom);
    float bar = arrScroll + (x - X0) / L.ppb, start = 0;
    int target = (int)arr.size() - 1;
    for (int e = 0; e < (int)arr.size(); e++) {
        float len = (float)eng.song.sceneLength(arr[e]) / eng.song.barTicks();
        if (bar < start + len) { target = e; break; }
        start += len;
    }
    if (x < X0) target = 0;
    if (target == ap.entry) return;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    int sc = arr[ap.entry];
    arr.erase(arr.begin() + ap.entry);
    arr.insert(arr.begin() + target, sc);
    if (arrFrom == ap.entry) arrFrom = target;
    ap.entry = target; arrSel = target;
}

void App::releaseArrangement(int x, int y) {
    if (ap.audio >= 0) {
        int i = ap.audio;
        ap.audio = -1;
        if (i >= (int)eng.song.audio.size()) return;
        if (!ap.dragged) { audioClipMenu(i); return; }
        say("Son : " + stepLabel(eng.song, eng.song.audio[i].step), 2.f);
        return;
    }
    if (ap.longDone) { if (!ap.dragged) blockMenu(ap.entry); return; }
    if (ap.dragged || std::abs(x - ap.x0) > 20 || std::abs(y - ap.y0) > 20) return;
    arrTap(ap.x0, ap.row);
}

int App::arrEntryAt(int x) const {
    const auto& arr = eng.song.arrangement;
    Layout L = arrLayout(eng.song, arrZoom);
    float bar = arrScroll + (x - X0) / L.ppb, start = 0;
    for (int e = 0; e < (int)arr.size(); e++) {
        float len = (float)eng.song.sceneLength(arr[e]) / eng.song.barTicks();
        if (bar < start + len) return e;
        start += len;
    }
    return -1;
}

void App::arrTap(int x, int row) {
    auto& arr = eng.song.arrangement;
    if (row < 0 || row >= eng.song.scenes) return;
    if (x < X0) { selScene = row; if (eng.song.scenes <= 8) say("Scène " + std::to_string(row + 1) + " sélectionnée"); return; }   // au-delà, la ligne grandit : un message la cacherait
    if (pasteMode == P_BLOCK) { pasteBlockAt(x); return; }
    Layout L = arrLayout(eng.song, arrZoom);
    float bar = arrScroll + (x - X0) / L.ppb, start = 0;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    // Ligne fine : elle grandit d'abord. Rien n'est posé ni remplacé tant qu'elle n'est pas grande.
    const Rows rows = rowsOf(eng.song, selScene);
    const bool thin = rows.sel >= 0 && rows.sel != row;
    if (thin) selScene = row;
    for (int e = 0; e < (int)arr.size(); e++) {
        float len = (float)eng.song.sceneLength(arr[e]) / eng.song.barTicks();
        if (bar >= start && bar < start + len) {
            if (arr[e] != row && thin) return;
            if (arr[e] != row) { arr[e] = row; arrSel = e; return; }   // autre ligne : remplace
            if (arrLastEntry == e && time - arrLastTap < 0.4f) {      // double toucher : supprime
                arr.erase(arr.begin() + e);
                arrSel = -1; arrLastEntry = -1;
                arrFrom = std::min(arrFrom, std::max(0, (int)arr.size() - 1));
                return;
            }
            arrSel = e; arrLastEntry = e; arrLastTap = time;
            return;
        }
        start += len;
    }
    if (bar >= start && !thin) { arr.push_back(row); arrSel = (int)arr.size() - 1; }   // après la fin : ajoute
}

void App::drawArrangement() {
    auto button = [&](const Box& r, const std::string& label, bool on = false, uint32_t col = TEXT) {
        cv.focusable(r);
        cv.fill(r, on ? col : PANEL2); cv.frame(r, on ? col : LINE);
        cv.textCentered(r, label, 2, on ? DARK : TEXT);
    };
    const Song& s = eng.song;
    const auto& arr = s.arrangement;
    bool songPlaying = eng.isPlaying() && eng.songMode();
    button(A_PLAY, songPlaying ? "■ Arrêter" : "▶ Jouer le morceau", songPlaying, ACCENT);
    button(clearBox(topBand()), "Vider");
    button(saveBox(topBand()), "Enregistrer");
    if (topBand()) {
        if (recording) drawRecBar(A_SLBAR);
        else drawSetlistBar(A_SLBAR);
        cv.text(14, 128, s.scenes > 8 ? "Scène à gauche : toucher ou glisser l'agrandit · touche sa grande ligne pour la poser"
                                      : "Bloc : toucher choisir, double suppr., appui long glisser · règle : départ · son audio : toucher", 2, DIM);
    } else {
        cv.text(14, 128, "Morceau « " + lib::title(projectName) + " »  —  touche une ligne pour ajouter sa scène au bout.", 2, DIM);
    }

    Layout L = arrLayout(s, arrZoom);
    float visible = (X1 - X0) / L.ppb;
    arrScroll = std::clamp(arrScroll, 0.f, std::max(0.f, L.total + 2.f - visible));
    auto barX = [&](float bar) { return X0 + (int)std::lround((bar - arrScroll) * L.ppb); };

    // Règle des mesures
    cv.fill(X0, RULER_Y, X1 - X0, LANE_Y - RULER_Y - 4, PANEL);
    int step = L.ppb >= 40 ? 1 : L.ppb >= 20 ? 2 : 4;
    for (int b = 0; b <= (int)(arrScroll + visible) + 1; b += step) {
        int x = barX((float)b);
        if (x < X0 || x > X1 - 10) continue;
        cv.vline(x, RULER_Y, 10, DIM);
        cv.text(x + 3, RULER_Y + 12, std::to_string(b + 1), 2, DIM);
    }
    // Lignes des scènes
    const Rows rows = rowsOf(s, selScene);
    for (int r = 0; r < rows.n; r++) {
        int y = rows.y(r), lh = rows.h(r), gap = lh >= 24 ? 6 : 2;
        Box lab{10, y, X0 - 16, lh - gap};
        int clips = 0;
        for (int t = 0; t < NTRACKS; t++) clips += s.tracks[t].clips[r].exists;
        cv.fill(lab, r == selScene ? 0x33302A : PANEL);
        cv.fill(lab.x, lab.y, 6, lab.h, App::sceneColor(r));
        std::string name;   // premier clip de la scène qui a un nom
        for (int t = 0; t < NTRACKS && name.empty(); t++) if (s.tracks[t].clips[r].exists) name = s.tracks[t].clips[r].name;
        if (lh >= 50) {
            cv.text(lab.x + 16, lab.y + (lh >= 60 ? 12 : 5), "Scène " + std::to_string(r + 1), 2, TEXT);
            cv.text(lab.x + 16, lab.y + (lh >= 60 ? 40 : 25), clips ? std::to_string(clips) + (clips > 1 ? " clips" : " clip") : "vide", 2, DIM);
            if (lh >= 90) cv.fitted(lab.x + 16, lab.y + 68, lab.w - 22, name, 2, DIM);
        } else {   // ligne fine
            std::string nm = std::to_string(r + 1) + " " + name;
            while (nm.size() > 4 && Canvas::textWidth(nm, 1) > lab.w - 20) nm.pop_back();
            cv.text(lab.x + 14, lab.y + (lab.h - 7) / 2, nm, 1, clips ? TEXT : DIM);
        }
        cv.fill(X0, y, X1 - X0, lh - gap, r == rows.sel ? 0x262420 : 0x1A1A1A);
        if (r == rows.sel) cv.frame({lab.x, y, X1 - lab.x, lh - gap}, App::sceneColor(r), 2);
    }
    // Blocs
    float start = 0;
    int64_t playTick = eng.songTick();
    for (int e = 0; e < (int)arr.size(); e++) {
        int sc = arr[e];
        float len = (float)s.sceneLength(sc) / s.barTicks();
        int xa = barX(start), xb = barX(start + len);
        start += len;
        if (xb <= X0 || xa >= X1) continue;
        int x = std::max(xa, X0), w = std::min(xb, X1) - x;
        if (rows.sel >= 0 && sc != rows.sel) {   // sur la grande ligne : la place de chaque bloc, à toucher pour le remplacer
            Box g{x + 1, rows.y(rows.sel) + 6, std::max(2, w - 2), rows.big - 18};
            cv.frame(g, 0x4A4A4A);
            if (g.w > 34) cv.text(g.x + 6, g.y + 8, std::to_string(e + 1), 2, 0x6A6A6A);
        }
        int lh = rows.h(sc), pad = lh >= 40 ? 4 : lh >= 24 ? 1 : 0, gap = lh >= 24 ? 6 : 2;
        Box b{x + 1, rows.y(sc) + pad, std::max(2, w - 2), lh - gap - 2 * pad};
        bool cur = songPlaying && eng.songEntry() == e;
        uint32_t col = App::sceneColor(sc);
        cv.fill(b, cur ? mix(col, 0xFFFFFF, 0.35f) : scaleColor(col, 0.75f));
        if (e == arrSel) cv.frame(b, GOLD, 3);
        else cv.frame(b, scaleColor(col, 0.45f));
        if (b.w > 34 && b.h >= 22) cv.text(b.x + 6, b.y + 8, std::to_string(e + 1), 2, DARK);
        if (e == arrFrom) cv.fill(xa, RULER_Y, 4, rows.bottom() - RULER_Y, GOLD);   // départ
    }
    if (rows.sel >= 0) {   // place libre au bout : où la scène choisie sera ajoutée
        int xa = std::max(X0, barX(start)), xb = std::min(X1, barX(start + (float)s.sceneLength(rows.sel) / s.barTicks()));
        if (xb - xa > 4) {
            Box g{xa + 1, rows.y(rows.sel) + 6, xb - xa - 2, rows.big - 18};
            cv.frame(g, App::sceneColor(rows.sel), 2);
            if (g.w >= 16) cv.textCentered(g, "+", g.w >= 30 ? 4 : 2, App::sceneColor(rows.sel));
        }
    }
    if (arr.empty()) cv.textCentered({X0, LANE_Y + LANES_H / 2 - 20, X1 - X0, 40}, "Arrangement vide", 3, DIM);
    // Tête de lecture
    if (playTick >= 0) {
        int x = barX((float)playTick / s.barTicks());
        if (x >= X0 && x < X1) cv.fill(x - 1, RULER_Y, 3, rows.bottom() - RULER_Y, 0xFFFFFF);
    }
    button(A_LEFT, "◀");
    button(A_RIGHT, "▶");
    button(A_ZOUT, "Zoom -");
    button(A_ZIN, "Zoom +");
    {
        // La piste audio sous les scènes, jouée en même temps : où chaque son commence et jusqu'où il dure.
        Box lab{10, AUDIO_Y, X0 - 16, AUDIO_H};
        cv.fill(lab, PANEL);
        cv.text(lab.x + 8, lab.y + 9, "Audio", 2, s.audioMute ? DIM : TEXT);
        cv.focusable(AU_ADD);
        cv.fill(AU_ADD, PANEL2); cv.frame(AU_ADD, LINE);
        cv.textCentered(AU_ADD, "Son +", 1, TEXT);
        for (const Box* b : {&AU_DOWN, &AU_UP}) {
            cv.focusable(*b);
            cv.fill(*b, PANEL2); cv.frame(*b, LINE);
            cv.textCentered(*b, b == &AU_UP ? "+" : "-", 2, TEXT);
        }
        std::string db = (s.audioDb > 0 ? "+" : "") + std::to_string(s.audioDb) + " dB";
        cv.textCentered({AU_DOWN.x + AU_DOWN.w, AU_DOWN.y, AU_UP.x - AU_DOWN.x - AU_DOWN.w, AU_DOWN.h}, db, 1, s.audioDb ? GOLD : TEXT);
        cv.fill(X0, AUDIO_Y, X1 - X0, AUDIO_H, 0x1A1A1A);
        if (s.audio.empty()) cv.text(X0 + 10, AUDIO_Y + 28, "Pas de piste audio. « Son + » à gauche : poser un son, joué avec l'arrangement", 1, DIM);
        for (int i = 0; i < (int)s.audio.size(); i++) {
            const Song::AudioClip& c = s.audio[i];
            float b0 = (float)c.step * STEP / s.barTicks();
            float secs = c.s ? c.s->seconds() : 0.f;
            float b1 = b0 + secs * s.bpm * PPQ / 60.f / s.barTicks();
            int xs = barX(b0);
            int xa = std::max(X0, xs), xb = std::min(X1, barX(std::max(b1, b0 + 0.25f)));
            if (xb <= xa) continue;
            bool held = drag == D_ARR && ap.audio == i;
            uint32_t bg = s.audioMute ? 0x2A2A2A : held ? 0x6A6A40 : 0x4A4A4A, wave = s.audioMute ? 0x555555 : 0xC8C8C8;
            int top = AUDIO_Y + 3, h = AUDIO_H - 6, mid = top + h / 2;
            cv.fill(xa, top, xb - xa, h, bg);
            if (c.s && c.s->frames() > 1 && b1 > b0) {   // forme d'onde
                const std::vector<uint8_t>& pk = peaksOf(*c.s);
                float framesPerPx = (float)c.s->frames() / std::max(1.f, (b1 - b0) * L.ppb);
                for (int px = xa; px < xb; px++) {
                    size_t f0 = (size_t)std::max(0.f, (px - xs) * framesPerPx), f1 = (size_t)std::max(0.f, (px - xs + 1) * framesPerPx);
                    size_t k0 = f0 / PEAK_BLOCK, k1 = std::min(pk.size() - 1, f1 / PEAK_BLOCK);
                    if (k0 >= pk.size()) break;
                    uint8_t m = 0;
                    for (size_t k = k0; k <= k1; k++) m = std::max(m, pk[k]);
                    int a = std::max(1, m * (h / 2 - 2) / 255);
                    cv.vline(px, mid - a, 2 * a, wave);
                }
            }
            cv.frame({xa, top, xb - xa, h}, held ? GOLD : 0x8A8A8A, held ? 2 : 1);
            std::string nm = c.s ? c.s->name : "absent";
            if (c.gainDb) nm += "  " + std::string(c.gainDb > 0 ? "+" : "") + std::to_string(c.gainDb) + " dB";
            while (nm.size() > 3 && Canvas::textWidth(nm, 1) > xb - xa - 12) nm.pop_back();
            if (xb - xa > 30) {
                cv.fill(xa + 3, top + 3, Canvas::textWidth(nm, 1) + 6, 12, bg);
                cv.text(xa + 6, top + 5, nm, 1, TEXT);
            }
        }
    }
    if (!s.audio.empty()) {
        cv.focusable(A_AUDIO);
        cv.fill(A_AUDIO, s.audioMute ? PANEL : 0x9A9A9A);
        cv.textCentered({A_AUDIO.x, A_AUDIO.y + 6, A_AUDIO.w, 30}, "Audio", 2, s.audioMute ? DIM : DARK);
        cv.textCentered({A_AUDIO.x, A_AUDIO.y + 36, A_AUDIO.w, 30}, s.audioMute ? "coupé" : "ON", 2, s.audioMute ? DIM : DARK);
    }
    if (!topBand()) {
        cv.text(316, 704, "Bloc : toucher choisir, double suppr.", 2, DIM);
        cv.text(316, 728, "appui long glisser · règle : départ", 2, DIM);
        cv.text(316, 752, "Son audio : glisser déplacer, toucher menu", 2, DIM);
    }
}

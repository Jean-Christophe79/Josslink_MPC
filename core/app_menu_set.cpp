// MENU → Ouvert : la setlist ouverte et ses morceaux dans l'ordre, ou le morceau ouvert seul.
// Setlist : Poignée de droite : glisser pour déplacer, toucher pour le menu
// (appui long sur la ligne : le même menu). « Volumes » : un niveau par son de batterie, commun à toute la setlist.
#include "app.h"
#include "project.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace {
const uint32_t PANEL = 0x242424, TEXT = 0xE8E8E8, DIM = 0x9A9A9A, GREEN = 0x8FD14F, RED = 0xD06060, ORANGE = 0xF0A030, BLUE = 0x4AA3E0;
const int PX = 260, PW = 1010, R_Y = 172, R_H = 79, VIS = 5;
Box row(int r) { return {PX, R_Y + r * R_H, PW, R_H - 7}; }
Box rowOpen(int r) { Box b = row(r); return {b.x + b.w - 260, b.y + 5, 140, b.h - 10}; }
Box rowGrip(int r) { Box b = row(r); return {b.x + b.w - 110, b.y + 5, 100, b.h - 10}; }
const Box S_OPT{860, 80, 150, 60}, S_CLOSE{1020, 80, 236, 60};
Box aloneRow(int i) { return {PX, 180 + i * 112, PW, 100}; }
const Box S_UP{1090, 594, 85, 72}, S_DOWN{1185, 594, 85, 72};
const Box S_ADD{PX, 694, 320, 90}, S_VOL{590, 694, 320, 90}, S_GO{920, 694, 350, 90};
// Volumes : 2 colonnes de 7
const int V_PER = 14;
Box vol(int k) { return {PX + (k / 7) * 510, 132 + (k % 7) * 79, 500, 72}; }
Box volM(int k) { Box b = vol(k); return {b.x + 270, b.y + 5, 66, 62}; }
Box volP(int k) { Box b = vol(k); return {b.x + 426, b.y + 5, 66, 62}; }
const Box V_BACK{PX, 62, 180, 56};
}  // namespace

// ---------------------------------------------------------------- la setlist montrée (slEdit)

void App::showLiveSetlist() {
    if (setlistsDir.empty()) return;
    slEdit = lib::Setlist();
    if (!slActive) return;
    lib::Setlist s;
    if (!loadSet(s, slLive.name)) s = slLive;
    slEdit = s;
    setTop = slActive ? slIdx - 2 : 0;
    readSetInfo();
}

void App::readSetInfo() {   // tempo de chaque morceau (0 : introuvable), lu dans l'en-tête de son fichier
    scanSongSets();
    setBpm.clear();
    for (const std::string& rel : slEdit.songs) {
        std::ifstream in(projectPath(rel));
        int bpm = 0;
        if (in) {
            bpm = -1;
            std::string line;
            for (int i = 0; i < 6 && std::getline(in, line); i++)
                if (line.compare(0, 4, "bpm ") == 0) bpm = (int)std::lround(std::atof(line.c_str() + 4));
        }
        setBpm.push_back(bpm);
    }
    setTop = std::clamp(setTop, 0, std::max(0, (int)slEdit.songs.size() - VIS));
}

bool App::setIsLive() const { return slActive && !slEdit.name.empty() && slLive.name == slEdit.name; }

// Avant de modifier : AblejossLink ou un autre écran a pu changer le fichier entre-temps.
bool App::setFresh() {
    lib::Setlist s;
    if (slEdit.name.empty() || !loadSet(s, slEdit.name)) { showLiveSetlist(); say("Setlist introuvable"); return false; }
    bool same = s.songs == slEdit.songs;
    slEdit = s;
    if (same) return true;
    readSetInfo();
    say("La setlist vient de changer : la voici à jour, recommence");
    return false;
}

void App::setChanged() { saveSlEdit(); readSetInfo(); }

void App::setMove(int from, int to) {
    if (from == to || !setFresh()) return;
    auto& v = slEdit.songs;
    if (from < 0 || to < 0 || from >= (int)v.size() || to >= (int)v.size()) return;
    std::string s = v[from];
    v.erase(v.begin() + from); v.insert(v.begin() + to, s);
    setChanged();
}

void App::setRowMenu(int i) {
    if (i < 0 || i >= (int)slEdit.songs.size()) return;
    askList(std::to_string(i + 1) + ". " + lib::title(slEdit.songs[i]), {"Monter", "Descendre", "Remplacer par une copie à part…", "Retirer de la setlist (le morceau est gardé)"}, [this, i](int a) {
        int n = (int)slEdit.songs.size();
        if (a == 0) { if (i > 0) setMove(i, i - 1); return; }
        if (a == 1) { if (i + 1 < n) setMove(i, i + 1); return; }
        if (a == 2) { separateCopy(i); return; }
        if (!setFresh() || i >= (int)slEdit.songs.size()) return;
        auto& v = slEdit.songs;
        if (v[i] == projectName && std::count(v.begin(), v.end(), projectName) < 2) {   // il en faut toujours un d'ouvert
            say(n > 1 ? "C'est le morceau ouvert : ouvre d'abord un autre morceau de la setlist" : "C'est son seul morceau : ferme ou supprime la setlist", 2.5f);
            return;
        }
        v.erase(v.begin() + i);
        setChanged();
    });
}

void App::setOpen(int i) {
    if (i < 0 || i >= (int)slEdit.songs.size()) return;
    if (!lib::exists(projectPath(slEdit.songs[i]))) { say("« " + lib::title(slEdit.songs[i]) + " » introuvable"); return; }
    if (setIsLive()) {
        bool queued = eng.isPlaying() && eng.songMode();
        if (i == slIdx && !queued) { view = V_SESSION; return; }
        chooseSong(i);
        if (queued) view = V_MENU;   // il partira à la fin : on reste dans la setlist
    }
}

// Un morceau partagé entre deux setlists est un seul fichier : une copie à part ne change que dans celle-ci.
void App::separateCopy(int i) {
    std::string rel = slEdit.songs[i];
    askText("Nom de la copie", lib::title(rel) + " copie", [this, i, rel](const std::string& raw) {
        std::string to = lib::cleanName(raw);
        if (to.empty()) { say("Nom vide"); return; }
        if (!groupOf(rel).empty()) to = "@" + groupOf(rel) + "/" + to;
        if (lib::exists(projectPath(to))) { say("« " + lib::title(to) + " » existe déjà"); return; }
        if (!setFresh() || i >= (int)slEdit.songs.size() || slEdit.songs[i] != rel) return;
        bool cur = rel == projectName;
        if (cur && eng.isPlaying()) { say("Arrête d'abord la musique"); return; }
        if (cur) saveNow();
        std::ifstream in(projectPath(rel));
        if (!in) { say("Morceau introuvable"); return; }
        std::string text;
        for (std::string line; std::getline(in, line);) if (line.compare(0, 4, "joss") != 0) text += line + "\n";   // plus lié au fichier JossLink
        if (!writeProjectText(text, projectPath(to))) { say("Copie impossible"); return; }
        slEdit.songs[i] = to;
        holdSet = true;
        setChanged();
        holdSet = false;
        if (cur) loadSetlistSong(i);
        openSection(SEC_SET);
        say("« " + lib::title(to) + " » remplace « " + lib::title(rel) + " » dans cette setlist", 2.f);
    });
}

void App::setOptions() {
    if (slEdit.name.empty()) return;
    std::vector<std::string> items{"Renommer…", slEdit.chain ? "Enchaîner les morceaux : oui" : "Enchaîner les morceaux : non", "Enregistrer sous un nouveau nom…", "Supprimer la setlist…"};
    askList("Setlist « " + lib::title(slEdit.name) + " »", items, [this](int a) {
        if (a == 0) {
            askText("Renommer la setlist", lib::title(slEdit.name), [this](const std::string& raw) {
                std::string t = lib::cleanName(raw), n = lib::join(lib::folderOf(slEdit.name), t);
                if (t.empty() || n == slEdit.name || !setFresh()) return;
                std::string from = setPath(slEdit.name), to = setPath(n);
                if (lib::exists(to + ".setlist")) { say("« " + t + " » existe déjà"); return; }
                bool live = setIsLive();
                if (!lib::renameFile(from + ".setlist", to + ".setlist")) { say("Renommage impossible"); return; }
                if (lib::exists(from + ".niveaux")) lib::renameFile(from + ".niveaux", to + ".niveaux");   // ses volumes suivent
                slEdit.name = n;
                if (live) { slLive.name = n; writeActiveSetlist(); }
                readSetInfo(); scanLib();
            });
        } else if (a == 1) {
            if (!setFresh()) return;
            slEdit.chain = !slEdit.chain;
            setChanged();
            say(slEdit.chain ? "À la fin d'un morceau, le suivant part sans arrêt" : "À la fin d'un morceau, le suivant est prêt et attend");
        } else if (a == 2) {   // la setlist de départ ne bouge pas ; on continue dans la nouvelle
            askText("Enregistrer la setlist sous…", lib::title(slEdit.name), [this](const std::string& raw) {
                std::string t = lib::cleanName(raw), n = lib::join(lib::folderOf(slEdit.name), t);
                if (t.empty() || !setFresh()) return;
                if (lib::exists(setPath(n) + ".setlist")) { say("« " + t + " » existe déjà"); return; }
                bool live = setIsLive();
                std::string from = setPath(slEdit.name) + ".niveaux", levels;
                if (live) syncSetlistLevels();
                lib::Setlist s = slEdit;
                s.name = n;
                if (!saveSet(s)) { say("Enregistrement impossible"); return; }
                { std::ifstream in(from); std::stringstream b; b << in.rdbuf(); levels = b.str(); }
                if (!levels.empty()) writeProjectText(levels, setPath(n) + ".niveaux");
                slEdit = s;
                if (live) { slLive.name = n; writeActiveSetlist(); }
                readSetInfo(); scanLib();
                say(live ? "« " + t + " » est ouverte, l'autre est gardée" : "« " + t + " » enregistrée", 2.5f);
            });
        } else if (a == 3) {
            std::string name = slEdit.name;
            askConfirm("Supprimer la setlist « " + lib::title(name) + " » ?\nLes morceaux restent ; la liste part dans la Corbeille.", "Supprimer", [this, name]() {
                trash(setPath(name) + ".setlist", "Setlists/" + name + ".setlist");
                if (slActive && slLive.name == name) closeSetlist();   // son morceau reste ouvert, seul
                showLiveSetlist();
                scanLib();
            });
        }
    });
}

// ---------------------------------------------------------------- toucher

void App::touchSetSection(int x, int y) {
    if (setlistsDir.empty()) return;
    if (!slActive) { touchAlone(x, y); return; }
    if (setVolumes) { touchSetVolumes(x, y); return; }
    if (S_CLOSE.contains(x, y)) { closeSetlist(); showLiveSetlist(); say("Setlist fermée : « " + openTitle() + " » reste ouvert, seul", 2.f); return; }
    if (S_OPT.contains(x, y)) { setOptions(); return; }
    int n = (int)slEdit.songs.size();
    if (n > VIS && S_UP.contains(x, y)) { setTop = std::max(0, setTop - VIS); return; }
    if (n > VIS && S_DOWN.contains(x, y)) { setTop = std::min(n - VIS, setTop + VIS); return; }
    if (S_ADD.contains(x, y)) {
        pickSong(slEdit, "Ajouter un morceau à « " + lib::title(slEdit.name) + " »", [this](const std::string& rel) {
            if (!setFresh()) return;
            if (std::find(slEdit.songs.begin(), slEdit.songs.end(), rel) != slEdit.songs.end()) return;
            slEdit.songs.push_back(rel);
            setTop = (int)slEdit.songs.size();
            setChanged();
        });
        return;
    }
    if (S_VOL.contains(x, y)) {
        if (!setIsLive() || (!inSetlistPads() && grpOpen.empty())) { say("Ouvre d'abord un morceau JossLink de cette setlist", 3.f); return; }
        setVolumes = true; setVolPage = 0;
        return;
    }
    if (S_GO.contains(x, y)) {
        if (n == 0) { say("Setlist vide : ajoute des morceaux"); return; }
        concert = true; view = V_SESSION;
        return;
    }
    for (int r = 0; r < VIS; r++) {
        int i = setTop + r;
        if (i >= n || !row(r).contains(x, y)) continue;
        if (rowOpen(r).contains(x, y)) { setOpen(i); return; }
        setDrag = SetDrag();
        setDrag.i = setDrag.to = i; setDrag.x0 = x; setDrag.y0 = y; setDrag.y = y; setDrag.t0 = time; setDrag.top0 = setTop;
        setDrag.grip = rowGrip(r).contains(x, y);
        drag = D_SETLIST;
        return;
    }
}

void App::moveSetSection(int x, int y) {
    if (setDrag.i < 0) return;
    setDrag.y = y;
    if (std::abs(y - setDrag.y0) > 14 || std::abs(x - setDrag.x0) > 14) setDrag.moved = true;
    if (!setDrag.moved) return;
    int n = (int)slEdit.songs.size();
    if (setDrag.grip) setDrag.to = std::clamp(setTop + (int)std::floor((y - R_Y) / (float)R_H), 0, n - 1);
    else setTop = std::clamp(setDrag.top0 + (int)std::lround((setDrag.y0 - y) / (float)R_H), 0, std::max(0, n - VIS));
}

void App::updateSetSection() {
    if (drag != D_SETLIST || setDrag.i < 0) return;
    if (view != V_MENU || menuSec != SEC_SET) { setDrag = SetDrag(); drag = D_NONE; return; }
    if (!setDrag.moved && !setDrag.grip && time - setDrag.t0 > 0.5f) { int i = setDrag.i; setDrag = SetDrag(); drag = D_NONE; setRowMenu(i); return; }
    // Morceau tenu près d'un bord : la liste défile.
    if (!setDrag.grip || !setDrag.moved || time < setDrag.next) return;
    int d = setDrag.y < R_Y + 20 ? -1 : setDrag.y > R_Y + VIS * R_H - 20 ? 1 : 0, n = (int)slEdit.songs.size();
    if (!d) return;
    setDrag.next = time + 0.2f;
    setTop = std::clamp(setTop + d, 0, std::max(0, n - VIS));
    setDrag.to = std::clamp(d < 0 ? setTop : setTop + VIS - 1, 0, n - 1);
}

void App::releaseSetSection() {
    SetDrag d = setDrag;
    setDrag = SetDrag();
    if (d.i < 0 || !d.grip) return;
    if (!d.moved) setRowMenu(d.i);
    else setMove(d.i, d.to);
}

// ---------------------------------------------------------------- morceau seul

void App::touchAlone(int x, int y) {
    if (aloneRow(0).contains(x, y)) renameProject(projectName);
    else if (aloneRow(1).contains(x, y)) saveCopy();
    else if (aloneRow(2).contains(x, y)) askNewSong();
    else if (aloneRow(3).contains(x, y)) openSection(SEC_SONGS);
}

void App::drawAlone() {
    Box h{PX, 64, PW, 92};
    cv.fill(h, mix(0x141414, BLUE, 0.16f)); cv.fill(h.x, h.y, 10, h.h, BLUE);
    cv.text(h.x + 26, h.y + 10, "MORCEAU SEUL", 2, BLUE);
    cv.fitted(h.x + 26, h.y + 34, PW - 50, openTitle(), 3, TEXT);
    cv.text(h.x + 26, h.y + 68, "Aucune setlist ouverte · enregistré tout seul", 2, DIM);
    static const char* const L[4][2] = {{"Renommer…", "Lui donner son nom"}, {"Enregistrer une copie…", "L'original est gardé, on continue dans la copie"},
                                        {"Nouveau morceau", "Ferme celui-ci et en ouvre un vide"}, {"Ouvrir…", "Une setlist, ou un autre morceau"}};
    for (int i = 0; i < 4; i++) {
        Box b = aloneRow(i);
        cv.focusable(b);
        cv.fill(b, PANEL); cv.fill(b.x, b.y, 8, b.h, BLUE);
        cv.text(b.x + 30, b.y + 24, L[i][0], 3, TEXT);
        cv.text(b.x + 30, b.y + 62, L[i][1], 2, DIM);
        cv.triangleRight(b.x + b.w - 44, b.y + b.h / 2 - 11, 22, DIM);
    }
    cv.textFit({PX + 6, 650, 1000, 60}, "Pour le mettre dans une setlist : ouvre la setlist, puis touche « + Ajouter un morceau ».", 2, DIM);
}

// ---------------------------------------------------------------- volumes communs

std::vector<App::SetVol> App::setVolRows() const {
    std::vector<SetVol> v;
    const auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get());
    if (dk && !grpOpen.empty()) for (int p = 0; p < DrumKit::PADS; p++) if (!dk->empty(p)) v.push_back({p, dk->levelDb[p], dk->soundName(p)});   // la batterie du groupe
    if (!dk || !grpOpen.empty() || !inSetlistPads()) return v;
    for (int p = 0; p < JOSS_PADS; p++) {
        int r = eng.song.jossRow[p];
        if (r < 0 || r >= 32) continue;
        bool seen = false;
        for (auto& x : v) seen |= x.row == r;
        if (!seen) v.push_back({r, dk->levelDb[p], dk->soundName(p)});
    }
    return v;
}

void App::touchSetVolumes(int x, int y) {
    if (V_BACK.contains(x, y)) { setVolumes = false; return; }
    auto v = setVolRows();
    int pages = std::max(1, ((int)v.size() + V_PER - 1) / V_PER);
    if (pages > 1 && S_UP.contains(x, y + 694 - 612)) { setVolPage = std::max(0, setVolPage - 1); return; }
    if (pages > 1 && S_DOWN.contains(x, y + 694 - 612)) { setVolPage = std::min(pages - 1, setVolPage + 1); return; }
    for (int k = 0; k < V_PER && setVolPage * V_PER + k < (int)v.size(); k++) {
        int d = volM(k).contains(x, y) ? -1 : volP(k).contains(x, y) ? 1 : 0;
        if (!d) continue;
        const SetVol& s = v[setVolPage * V_PER + k];
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get()))   // la suite (les autres morceaux) : syncSetlistLevels
            for (int p = 0; p < JOSS_PADS; p++)
                if ((grpOpen.empty() ? eng.song.jossRow[p] : p) == s.row) dk->levelDb[p] = std::clamp(s.db + d, (int)DrumKit::LEVEL_MIN_DB, (int)DrumKit::LEVEL_MAX_DB);
        return;
    }
}

void App::drawSetVolumes() {
    auto v = setVolRows();
    menuButton(V_BACK, "◀ Setlist", false, 2);
    cv.textFit({460, 62, 800, 56}, grpOpen.empty() ? "Volumes des Drums, communs à toute la setlist" : "Volumes des Drums, communs à tout le groupe", 3, TEXT);
    int pages = std::max(1, ((int)v.size() + V_PER - 1) / V_PER);
    setVolPage = std::min(setVolPage, pages - 1);
    for (int k = 0; k < V_PER && setVolPage * V_PER + k < (int)v.size(); k++) {
        const SetVol& s = v[setVolPage * V_PER + k];
        Box b = vol(k);
        cv.fill(b, PANEL); cv.fill(b.x, b.y, 6, b.h, track(0).color);
        cv.textFit({b.x + 18, b.y + 4, 244, b.h - 8}, s.name, 3, TEXT);
        menuButton(volM(k), "-", false, 4);
        menuButton(volP(k), "+", false, 4);
        cv.textCentered({b.x + 336, b.y, 90, b.h}, (s.db > 0 ? "+" : "") + std::to_string(s.db), 3, TEXT);
    }
    if (v.empty()) cv.text(PX + 10, 160, "Ouvre un morceau JossLink de la setlist.", 3, DIM);
    cv.text(PX + 6, 720, grpOpen.empty() ? "En dB. Un changement s'applique à tous les morceaux de la setlist." : "En dB. Un changement s'applique à tous les morceaux du groupe.", 2, DIM);
    if (pages > 1) {
        Box u = S_UP, d = S_DOWN; u.y = d.y = 694;
        menuButton(u, "◀", false, 3, setVolPage > 0);
        menuButton(d, "▶", false, 3, setVolPage + 1 < pages);
    }
}

// ---------------------------------------------------------------- dessin

void App::drawSetSection() {
    if (setlistsDir.empty()) { cv.text(PX + 10, 90, "Pas de dossier de données.", 3, DIM); return; }
    if (!slActive) { drawAlone(); return; }
    if (setVolumes) { drawSetVolumes(); return; }
    bool live = setIsLive();
    int n = (int)slEdit.songs.size();
    Box h{PX, 64, PW, 92};
    cv.fill(h, mix(0x141414, ORANGE, 0.16f)); cv.fill(h.x, h.y, 10, h.h, ORANGE);
    cv.text(h.x + 26, h.y + 10, "SETLIST OUVERTE", 2, ORANGE);
    cv.fitted(h.x + 26, h.y + 34, 560, lib::title(slEdit.name), 3, TEXT);
    cv.text(h.x + 26, h.y + 68, std::to_string(n) + (n > 1 ? " morceaux" : " morceau") + (slEdit.chain ? " enchaînés" : "") + " · enregistrée toute seule", 2, DIM);
    menuButton(S_OPT, "Options…", false, 2);
    menuButton(S_CLOSE, "Fermer la setlist", false, 2);
    setTop = std::clamp(setTop, 0, std::max(0, n - VIS));

    auto drawRow = [&](Box b, int i, bool floating) {
        const std::string& rel = slEdit.songs[i];
        int bpm = i < (int)setBpm.size() ? setBpm[i] : -1;
        bool cur = live && i == slIdx, next = live && i == slNext && eng.isPlaying();
        cv.fill(b, floating ? 0x4A4A4A : cur ? 0x33401F : PANEL);
        if (cur) cv.fill(b.x, b.y, 8, b.h, GREEN);
        cv.text(b.x + 24, b.y + b.h / 2 - 10, std::to_string(i + 1), 3, DIM);
        std::string also = setsOf(rel, slEdit.name);   // partagé : le modifier ici le change aussi là-bas
        if (also.empty()) cv.textFit({b.x + 76, b.y + 2, 410, b.h - 4}, lib::title(rel), 3, bpm == 0 ? RED : TEXT);
        else {
            cv.fitted(b.x + 76, b.y + 12, 410, lib::title(rel), 3, bpm == 0 ? RED : TEXT);
            cv.fitted(b.x + 76, b.y + 45, 540, "aussi dans " + also, 2, ORANGE);
        }
        cv.text(b.x + 496, b.y + (also.empty() ? b.h / 2 - 7 : 16), bpm == 0 ? "introuvable" : cur ? "en cours" : next ? "ensuite" : "", 2, bpm == 0 ? RED : next ? ORANGE : GREEN);
        if (bpm > 0) cv.text(b.x + 644, b.y + b.h / 2 - 7, std::to_string(bpm) + " BPM", 2, DIM);
    };
    bool moving = drag == D_SETLIST && setDrag.grip && setDrag.moved;
    for (int r = 0; r < VIS; r++) {
        int i = setTop + r;
        if (i >= n) break;
        // pendant un glissé, les autres s'écartent pour montrer la place
        if (moving) {
            if (i == setDrag.to) { cv.frame(row(r), GREEN, 2); continue; }
            int k = i;
            if (setDrag.i < setDrag.to && i >= setDrag.i && i < setDrag.to) k = i + 1;
            if (setDrag.i > setDrag.to && i > setDrag.to && i <= setDrag.i) k = i - 1;
            drawRow(row(r), k, false);
            continue;
        }
        drawRow(row(r), i, false);
        menuButton(rowOpen(r), "Ouvrir", false, 2);
        Box g = rowGrip(r);
        menuButton(g, "", false, 2);
        for (int k = 0; k < 3; k++) cv.fill(g.x + 32, g.y + g.h / 2 - 15 + k * 12, 36, 5, TEXT);
    }
    if (moving) {
        Box b = row(0);
        b.y = std::clamp(setDrag.y - b.h / 2, R_Y - 10, R_Y + VIS * R_H - b.h);
        drawRow(b, setDrag.i, true);
        cv.frame(b, 0xFFD23F, 3);
    }
    cv.textFit({PX + 6, 598, n > VIS ? 800 : 1000, 60}, "Glisse la poignée de droite pour changer l'ordre, touche-la pour retirer un morceau.", 2, DIM);
    if (n > VIS) {
        menuButton(S_UP, "▲", false, 3, setTop > 0);
        menuButton(S_DOWN, "▼", false, 3, setTop + VIS < n);
    }
    menuButton(S_ADD, "+ Ajouter un morceau", false, 2, !slEdit.name.empty());
    menuButton(S_VOL, "Volumes de la setlist", false, 2, live && (inSetlistPads() || !grpOpen.empty()));
    menuButton(S_GO, "▶ Mode concert", true, 3, n > 0);
}

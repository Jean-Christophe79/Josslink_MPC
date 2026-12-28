// MENU → Ouvrir (bouton PROJETS). Trois rubriques : Setlists, Morceaux, Clips (enregistrés seuls, rechargés dans une case).
// Règle : une setlist est ouverte, ou un morceau est ouvert seul, jamais les deux. Ouvrir ou créer un morceau ici ferme
// la setlist ; un morceau n'entre dans une setlist que depuis cette setlist, ouverte (app_menu_set.cpp).
// Rien n'est effacé pour de bon : un fichier supprimé part dans <données>/Corbeille.
#include "app.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include "project.h"

namespace {
const uint32_t PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111;
const uint32_t GOLD = 0xFFD23F, ORANGE = 0xF0A030, BLUE = 0x4AA3E0;
const char* const TYPE_NAME[4] = {"Drums", "Percus", "Basse", "Synthé"};
const int TAB_ID[3] = {2, 0, 1};   // Setlists, Morceaux, Clips
const char* const TABS[3] = {"Setlists", "Morceaux", "Clips"};
Box tabBox(int i) { return {260 + i * 206, 62, 200, 56}; }
const Box B_NEW{1000, 62, 270, 56};   // nouveau (setlist, morceau, dossier de clips) ; « Annuler » quand on charge un clip
const int LIST_Y = 166, ROW_H = 74, ROWS = 7;
const Box P_PREV{260, 700, 160, 70}, P_NEXT{1110, 700, 160, 70};
Box rowBox(int r) { return {260, LIST_Y + r * ROW_H, 1010, ROW_H - 7}; }
Box rowOpt(int r) { Box b = rowBox(r); return {b.x + b.w - 148, b.y + 5, 140, b.h - 10}; }
void libButton(Canvas& cv, const Box& r, const std::string& label, bool on = false, uint32_t col = 0xE8E8E8, int scale = 2) {
    cv.focusable(r);
    cv.fill(r, on ? col : PANEL2); cv.frame(r, on ? col : LINE);
    cv.textCentered(r, label, scale, on ? DARK : TEXT);
}
}  // namespace

void App::scanLib() {
    libRows.clear();
    if (projectsDir.empty()) return;
    scanSongSets();
    if (libTab == 2) {
        for (const lib::Entry& e : lib::list(setlistsDir, ".setlist")) {
            lib::Setlist s;
            if (e.folder) continue;
            LibRow r; r.name = r.rel = e.name;
            int n = lib::loadSetlist(s, setlistsDir + "/" + e.name + ".setlist") ? (int)s.songs.size() : 0;
            r.sub = n ? std::to_string(n) + (n > 1 ? " morceaux" : " morceau") : "vide";
            libRows.push_back(r);
        }
    } else if (libTab == 0) {
        std::map<std::string, int> same;
        std::vector<std::string> all = lib::listAll(projectsDir, ".mpcseq");
        for (const std::string& rel : all) same[lib::title(rel)]++;
        for (const std::string& rel : all) {
            LibRow r; r.rel = rel; r.name = lib::title(rel);
            std::string in = setsOf(rel);
            r.inSet = !in.empty();
            r.sub = in.empty() ? "dans aucune setlist" : "dans " + in;
            if (same[r.name] > 1 && !lib::folderOf(rel).empty()) r.sub += "  ·  dossier " + lib::folderOf(rel);   // même titre ailleurs
            libRows.push_back(r);
        }
        std::stable_sort(libRows.begin(), libRows.end(), [](const LibRow& a, const LibRow& b) { return a.name < b.name; });
    } else {
        std::string dir = libFolder.empty() ? clipsDir : clipsDir + "/" + libFolder;
        for (const lib::Entry& e : lib::list(dir, ".mpcclip")) {
            LibRow r; r.name = e.name; r.folder = e.folder; r.rel = lib::join(libFolder, e.name);
            Clip c; TrackType t;
            if (!e.folder && lib::loadClip(c, t, dir + "/" + e.name + ".mpcclip")) { r.type = t; r.sub = TYPE_NAME[t]; }
            libRows.push_back(r);
        }
        if (!libFolder.empty()) { LibRow up; up.name = "◀ Dossier parent"; up.folder = true; up.type = -2; libRows.insert(libRows.begin(), up); }
    }
    int pages = std::max(1, ((int)libRows.size() + ROWS - 1) / ROWS);
    projPage = std::min(projPage, pages - 1);
}

// Supprimer = ranger dans la Corbeille (rien n'est perdu).
void App::trash(const std::string& path, const std::string& rel) {
    std::string dest = trashDir + "/" + rel;
    lib::mkdirs(lib::folderOf(dest));
    if (lib::exists(dest)) lib::removeFile(dest);
    if (!lib::renameFile(path, dest)) lib::removeFile(path);
}

void App::updateSetlistPaths(const std::string& from, const std::string& to) {
    for (const lib::Entry& e : lib::list(setlistsDir, ".setlist")) {
        if (e.folder) continue;
        std::string p = setlistsDir + "/" + e.name + ".setlist";
        lib::Setlist s;
        if (!lib::loadSetlist(s, p)) continue;
        bool changed = false;
        for (size_t i = 0; i < s.songs.size();) {
            if (s.songs[i] == from) {
                changed = true;
                if (to.empty()) { s.songs.erase(s.songs.begin() + i); continue; }
                s.songs[i] = to;
            }
            i++;
        }
        if (changed) lib::saveSetlist(s, p);
        if (slActive && slLive.name == e.name) slLive = s;
    }
    if (slActive && slLive.songs.empty()) closeSetlist();
    syncSetlistIndex();
}

// ---------------------------------------------------------------- ouvrir : une setlist OU un morceau seul

void App::scanSongSets() {
    songSets.clear();
    for (const lib::Entry& e : lib::list(setlistsDir, ".setlist")) {
        lib::Setlist s;
        if (e.folder || !lib::loadSetlist(s, setlistsDir + "/" + e.name + ".setlist")) continue;
        for (const std::string& rel : s.songs) {
            auto& v = songSets[rel];
            if (std::find(v.begin(), v.end(), e.name) == v.end()) v.push_back(e.name);
        }
    }
}

std::string App::setsOf(const std::string& rel, const std::string& except) const {
    std::string o;
    auto it = songSets.find(rel);
    if (it != songSets.end()) for (const std::string& n : it->second) if (n != except) o += (o.empty() ? "" : ", ") + n;
    return o;
}

void App::closeSetlist() {
    if (!slActive) return;
    syncSetlistLevels();
    saveNow();
    slActive = false; slNext = -1; slGrid = false; setVolumes = false;
    slLevelsFor.clear();
    writeActiveSetlist();
}

void App::openAlone(const std::string& rel) {
    closeSetlist();
    if (rel != projectName) openProject(rel);
    view = V_SESSION;
}

void App::leaving(const std::string& what, const std::string& yes, std::function<void()> go) {
    std::string why;
    if (eng.isPlaying()) why += "La musique s'arrête. ";
    if (slActive) why += "La setlist « " + slLive.name + " » se ferme.";
    if (why.empty()) { go(); return; }
    askConfirm(what + "\n" + why + "\nTout est enregistré.", yes, std::move(go));
}

void App::askNewSong() {
    leaving("Nouveau morceau, ouvert seul ?", "Nouveau", [this]() { newProject(); });
}

void App::pickSong(const lib::Setlist& s, const std::string& title, std::function<void(const std::string&)> done) {
    std::vector<std::string> rels, items;
    scanSongSets();
    for (const std::string& p : lib::listAll(projectsDir, ".mpcseq")) {
        if (std::find(s.songs.begin(), s.songs.end(), p) != s.songs.end()) continue;   // déjà dedans : pas de doublon
        std::string in = setsOf(p, s.name);
        rels.push_back(p);
        items.push_back(lib::title(p) + (in.empty() ? "" : "   (dans " + in + ")"));
    }
    if (rels.empty()) { say("Tous les morceaux y sont déjà"); return; }
    askList(title, items, [rels, done](int i) { if (i >= 0 && i < (int)rels.size()) done(rels[i]); });
}

void App::askOpenSetlist(const std::string& name) {
    lib::Setlist s;
    if (!lib::loadSetlist(s, setlistsDir + "/" + name + ".setlist")) { say("Setlist illisible"); return; }
    if (slActive && slLive.name == name) { openSection(SEC_SET); return; }
    if (s.songs.empty()) {
        pickSong(s, "« " + name + " » est vide : son 1er morceau ?", [this, s, name](const std::string& rel) {
            lib::Setlist n = s;
            n.songs.push_back(rel);
            lib::saveSetlist(n, setlistsDir + "/" + name + ".setlist");
            askOpenSetlist(name);
        });
        return;
    }
    leaving("Ouvrir la setlist « " + name + " » ?", "Ouvrir", [this, s]() {
        int first = 0;
        while (first < (int)s.songs.size() && !lib::exists(projectPath(s.songs[first]))) first++;
        if (first == (int)s.songs.size()) { say("Aucun morceau de cette setlist n'existe plus"); return; }
        closeSetlist();
        startSetlist(s, first);
        openSection(SEC_SET);
    });
}

void App::askNewSetlist() {
    askText("Nom de la nouvelle setlist", "", [this](const std::string& raw) {
        std::string n = lib::cleanName(raw);
        if (n.empty()) { say("Nom vide"); return; }
        if (lib::exists(setlistsDir + "/" + n + ".setlist")) { say("« " + n + " » existe déjà"); return; }
        lib::Setlist s; s.name = n; s.chain = false;
        lib::saveSetlist(s, setlistsDir + "/" + n + ".setlist");
        scanLib();
        askOpenSetlist(n);
    });
}

void App::renameProject(const std::string& rel) {
    if (rel.rfind("JossLink/", 0) == 0 && lib::exists(jossDir() + "/Morceaux/" + rel.substr(9) + ".json")) { say("Morceau JossLink : renomme-le dans AblejossLink", 2.5f); return; }
    askText("Renommer le morceau", lib::title(rel), [this, rel](const std::string& raw) {
        std::string n = lib::cleanName(raw);
        if (n.empty()) { say("Nom vide"); return; }
        std::string to = lib::join(lib::folderOf(rel), n);
        if (to == rel) return;
        if (lib::exists(projectPath(to))) { say("« " + n + " » existe déjà"); return; }
        bool cur = rel == projectName;
        if (cur) saveNow();
        if (!lib::renameFile(projectPath(rel), projectPath(to))) { say("Renommage impossible"); return; }
        holdSet = true;   // le temps que la setlist prenne le nouveau nom
        if (cur) setCurrent(to);
        updateSetlistPaths(rel, to);
        holdSet = false;
        syncSetlistIndex();
        scanProjects();
        say("Renommé : « " + n + " »");
    });
}

void App::deleteProject(const std::string& rel) {
    if (rel == projectName) { say("C'est le morceau ouvert : ouvre d'abord un autre morceau."); return; }
    askConfirm("Supprimer « " + lib::title(rel) + " » ?\nIl part dans la Corbeille (récupérable) et sort des setlists.", "Supprimer",
               [this, rel]() {
                   trash(projectPath(rel), "Projets/" + rel + ".mpcseq");
                   if (rel.rfind("JossLink/", 0) == 0 && !jossDir().empty()) {   // sinon il reviendrait tout de suite
                       std::string j = "Morceaux/" + rel.substr(9) + ".json";
                       if (lib::exists(jossDir() + "/" + j)) trash(jossDir() + "/" + j, "JossLink/" + j);
                   }
                   updateSetlistPaths(rel, "");
                   scanProjects();
                   say("« " + lib::title(rel) + " » supprimé");
               });
}

// Une copie est un morceau à part : elle n'écrit pas dans le fichier JossLink de l'original.
void App::saveCopy() {
    askText("Nom de la copie", lib::title(projectName) + " copie", [this](const std::string& raw) {
        std::string to = lib::cleanName(raw);
        if (to.empty()) { say("Nom vide"); return; }
        if (lib::exists(projectPath(to))) { say("« " + to + " » existe déjà"); return; }
        saveNow();
        {
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            unlinkJoss(eng.song, false);
        }
        setCurrent(to);
        lastSavedText.clear();
        saveNow();
        scanProjects();
        say("Copie « " + to + " » ouverte, l'original est gardé", 2.f);
    });
}

void App::saveClipAs(int t, int s) {
    const Clip& c = track(t).clips[s];
    std::string initial = c.name.empty() ? track(t).name + " " + std::to_string(s + 1) : c.name;
    std::string folder = libFolder;
    askText("Enregistrer le clip sous…", initial, [this, t, s, folder](const std::string& raw) {
        std::string n = lib::cleanName(raw);
        if (n.empty()) { say("Nom vide"); return; }
        std::string path = clipsDir + "/" + lib::join(folder, n) + ".mpcclip";
        auto doIt = [this, t, s, path, n]() {
            Clip copy;
            TrackType type;
            {
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                copy = track(t).clips[s]; type = track(t).type;
                if (track(t).clips[s].name.empty()) track(t).clips[s].name = n;
            }
            copy.name = n;
            lib::mkdirs(lib::folderOf(path));
            say(lib::saveClip(copy, type, path) ? "Clip « " + n + " » enregistré" : "Erreur d'enregistrement");
        };
        if (lib::exists(path)) askConfirm("Le clip « " + n + " » existe déjà. Le remplacer ?", "Remplacer", doIt);
        else doIt();
    });
}

void App::loadClipInto(const std::string& rel) {
    int t = clipTargetT, s = clipTargetS;
    if (t < 0 || s < 0) return;
    Clip c; TrackType type;
    if (!lib::loadClip(c, type, clipsDir + "/" + rel + ".mpcclip")) { say("Clip illisible"); return; }
    Track& tr = track(t);
    bool kit = type == T_DRUMS || type == T_PERC;
    if (kit != tr.isKit()) { say(std::string("Ce clip est pour ") + TYPE_NAME[type] + " : pas pour " + tr.name); return; }
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        bool playing = eng.playingClip(t) == s;
        tr.clips[s] = c;
        if (playing) eng.launchClip(t, s);
    }
    clipTargetT = clipTargetS = -1;
    selTrack = t; selScene = s;
    view = V_SESSION;
    say("« " + c.name + " » chargé dans " + tr.name + ", scène " + std::to_string(s + 1));
}

// ---------------------------------------------------------------- setlists

void App::saveSlEdit() {
    lib::saveSetlist(slEdit, setlistsDir + "/" + slEdit.name + ".setlist");
    if (slActive && slLive.name == slEdit.name) {
        std::string cur = slIdx < (int)slLive.songs.size() ? slLive.songs[slIdx] : "";
        slLive = slEdit;
        auto it = std::find(slLive.songs.begin(), slLive.songs.end(), cur);
        slIdx = it == slLive.songs.end() ? 0 : (int)(it - slLive.songs.begin());
        slNext = -1;
        if (slLive.songs.empty()) { closeSetlist(); return; }
        writeActiveSetlist();
    }
}

static void writeActive(const std::string& dataDir, bool active, const std::string& name, int idx) {
    if (FILE* f = std::fopen((dataDir + "/setlist-courante.txt").c_str(), "w")) {
        if (active) std::fprintf(f, "%s\n%d\n", name.c_str(), idx);
        std::fclose(f);
    }
}

void App::writeActiveSetlist() { writeActive(dataDir, slActive, slLive.name, slIdx); }

void App::syncSetlistIndex() {
    if (!slActive || slLive.songs.empty() || holdSet) return;
    int was = slIdx;
    slIdx = std::clamp(slIdx, 0, (int)slLive.songs.size() - 1);
    if (slNext >= (int)slLive.songs.size()) slNext = -1;
    if (slLive.songs[slIdx] != projectName) {   // sa place dans la setlist ; s'il n'y est pas, la setlist se ferme
        auto it = std::find(slLive.songs.begin(), slLive.songs.end(), projectName);
        if (it == slLive.songs.end()) { slActive = false; slNext = -1; slGrid = false; setVolumes = false; writeActiveSetlist(); return; }   // il est seul
        slIdx = (int)(it - slLive.songs.begin());
    }
    if (slIdx != was) writeActive(dataDir, true, slLive.name, slIdx);
}

bool App::loadSetlistSong(int i) {
    if (!slActive || i < 0 || i >= (int)slLive.songs.size()) return false;
    const std::string rel = slLive.songs[i];
    if (!lib::exists(projectPath(rel))) { say("« " + rel + " » introuvable"); return false; }
    syncSetlistLevels();   // un niveau changé dans le morceau qu'on quitte : pour toute la setlist
    setlistLayout();       // pads communs (un morceau a pu changer depuis : AblejossLink)
    if (rel != projectName) openProject(rel);
    else jossPull(true);
    applySetlistLevels();
    slIdx = i; slNext = -1;
    writeActive(dataDir, true, slLive.name, slIdx);
    return true;
}

void App::startSetlist(const lib::Setlist& s, int index) {
    if (s.songs.empty()) { say("Setlist vide : ajoute des morceaux"); return; }
    if (index < 0 || index >= (int)s.songs.size() || !lib::exists(projectPath(s.songs[index]))) { say("Morceau introuvable"); return; }
    slLive = s; slActive = true;
    if (loadSetlistSong(index)) {
        view = V_ARR;
        say("Setlist « " + s.name + " » : " + std::to_string(index + 1) + "/" + std::to_string(s.songs.size()));
    }
}

int App::setlistNextIndex() const {
    if (!slActive) return -1;
    if (slNext >= 0 && slNext < (int)slLive.songs.size()) return slNext;
    return slIdx + 1 < (int)slLive.songs.size() ? slIdx + 1 : -1;
}

// Fin de l'arrangement : en setlist, le morceau suivant se charge ; il part tout seul si la setlist enchaîne.
void App::onSongFinished() {
    int n = setlistNextIndex();
    if (n < 0) { if (slActive) say("Fin de la setlist"); return; }
    if (!loadSetlistSong(n)) return;
    view = V_ARR;
    if (slLive.chain) playSongFrom(0);
    else say("Prêt : " + lib::title(slLive.songs[n]));
}

// ---------------------------------------------------------------- toucher

void App::touchLibrary(int x, int y) {
    if (projectsDir.empty()) return;
    if (touchNav(x, y)) return;
    for (int i = 0; i < 3; i++)
        if (tabBox(i).contains(x, y)) { libTab = TAB_ID[i]; projPage = 0; if (libTab != 1) clipTargetT = clipTargetS = -1; scanLib(); return; }
    if (B_NEW.contains(x, y)) {
        if (libTab == 2) askNewSetlist();
        else if (libTab == 0) askNewSong();
        else if (clipTargetT >= 0) { clipTargetT = clipTargetS = -1; view = V_SESSION; }
        else askText("Nouveau dossier de clips", "", [this](const std::string& raw) {
            std::string n = lib::cleanName(raw);
            if (n.empty()) return;
            std::string rel = lib::join(libFolder, n);
            if (lib::mkdirs(clipsDir + "/" + rel)) { libFolder = rel; projPage = 0; scanLib(); }
            else say("Création impossible");
        });
        return;
    }
    int pages = std::max(1, ((int)libRows.size() + ROWS - 1) / ROWS);
    if (P_PREV.contains(x, y)) { projPage = std::max(0, projPage - 1); return; }
    if (P_NEXT.contains(x, y)) { projPage = std::min(pages - 1, projPage + 1); return; }
    if (x < 260 || y < LIST_Y || y >= LIST_Y + ROWS * ROW_H) return;
    int r = (y - LIST_Y) / ROW_H, i = projPage * ROWS + r;
    if (i >= (int)libRows.size()) return;
    const LibRow row = libRows[i];
    bool opt = rowOpt(r).contains(x, y);
    if (libTab == 2) {   // setlists
        if (!opt) { askOpenSetlist(row.rel); return; }
        lib::Setlist s;
        if (!lib::loadSetlist(s, setlistsDir + "/" + row.rel + ".setlist")) { say("Setlist illisible"); return; }
        slEdit = s;
        setOptions();
        return;
    }
    if (libTab == 0) {   // morceaux
        if (opt) {
            std::string rel = row.rel;
            askList("« " + row.name + " »", {"Renommer…", "Supprimer…"}, [this, rel](int k) { if (k == 0) renameProject(rel); else if (k == 1) deleteProject(rel); });
            return;
        }
        if (row.rel == projectName && !slActive) { view = V_SESSION; return; }
        std::string rel = row.rel;
        leaving("Ouvrir « " + row.name + " » seul ?", "Ouvrir seul", [this, rel]() { openAlone(rel); });
        return;
    }
    // clips et leurs dossiers
    if (row.type == -2) { libFolder = lib::folderOf(libFolder); projPage = 0; scanLib(); return; }
    if (row.folder) {
        if (opt) {
            if (lib::removeDir(clipsDir + "/" + row.rel)) { scanLib(); say("Dossier « " + row.name + " » supprimé"); }
            else say("Le dossier n'est pas vide");
            return;
        }
        libFolder = row.rel; projPage = 0; scanLib();
        return;
    }
    std::string rel = row.rel, name = row.name, folder = libFolder, path = clipsDir + "/" + rel + ".mpcclip";
    if (opt) {
        askList("Clip « " + name + " »", {"Renommer…", "Supprimer…"}, [this, rel, name, folder, path](int k) {
            if (k == 1) {
                askConfirm("Supprimer le clip « " + name + " » ?\nIl part dans la Corbeille (récupérable).", "Supprimer", [this, path, rel]() {
                    trash(path, "Clips/" + rel + ".mpcclip"); scanLib();
                });
                return;
            }
            if (k != 0) return;
            askText("Renommer le clip", name, [this, path, folder](const std::string& raw) {
                std::string n = lib::cleanName(raw);
                if (n.empty()) return;
                std::string to = clipsDir + "/" + lib::join(folder, n) + ".mpcclip";
                if (lib::exists(to)) { say("« " + n + " » existe déjà"); return; }
                Clip c; TrackType t;
                if (lib::loadClip(c, t, path)) { c.name = n; if (lib::saveClip(c, t, to)) lib::removeFile(path); }
                scanLib();
            });
        });
        return;
    }
    if (clipTargetT >= 0) loadClipInto(rel);
    else say("Pour charger un clip : appui long sur une case de la Session → Charger…");
}

// ---------------------------------------------------------------- dessin

void App::drawLibrary() {
    menuSec = SEC_SONGS;
    drawNav();
    if (projectsDir.empty()) { cv.text(280, 80, "Pas de dossier de données : projets désactivés.", 3, DIM); return; }
    for (int i = 0; i < 3; i++) libButton(cv, tabBox(i), TABS[i], libTab == TAB_ID[i], GOLD, 3);
    std::string info;
    uint32_t col = DIM;
    if (libTab == 2) {
        libButton(cv, B_NEW, "+ Nouvelle setlist", true, ORANGE);
        info = "Ouvrir une setlist : on ne travaille que sur ses morceaux.";
    } else if (libTab == 0) {
        libButton(cv, B_NEW, "+ Nouveau morceau", true, BLUE);
        info = "Ouvrir un morceau ici le met seul : la setlist ouverte se ferme.";
    } else if (clipTargetT >= 0) {
        libButton(cv, B_NEW, "Annuler");
        info = "Choisis le clip à mettre dans " + track(clipTargetT).name + ", scène " + std::to_string(clipTargetS + 1);
        col = GOLD;
    } else {
        libButton(cv, B_NEW, "Nouveau dossier…");
        info = libFolder.empty() ? "Enregistrer un clip : appui long sur sa case en Session." : "Clips ▸ " + libFolder;
    }
    cv.fitted(266, 134, 1000, info, 2, col);

    int pages = std::max(1, ((int)libRows.size() + ROWS - 1) / ROWS);
    projPage = std::min(projPage, pages - 1);
    for (int r = 0; r < ROWS; r++) {
        int i = projPage * ROWS + r;
        if (i >= (int)libRows.size()) break;
        const LibRow& row = libRows[i];
        Box b = rowBox(r);
        bool cur = libTab == 2 ? slActive && row.rel == slLive.name : libTab == 0 && row.rel == projectName;
        uint32_t c = slActive ? ORANGE : BLUE;
        cv.focusable(b);
        cv.fill(b, cur ? mix(PANEL, c, 0.18f) : PANEL);
        if (cur) cv.fill(b.x, b.y, 8, b.h, c);
        bool two = !row.sub.empty();
        cv.fitted(b.x + 24, b.y + (two ? 9 : b.h / 2 - 10), 690, row.folder && row.type != -2 ? "▸ " + row.name : row.name, 3, row.folder ? GOLD : TEXT);
        if (two) cv.fitted(b.x + 24, b.y + 42, 690, row.sub, 2, row.inSet ? ORANGE : DIM);
        if (cur) cv.text(b.x + 740, b.y + b.h / 2 - 7, libTab == 2 ? "ouverte" : "ouvert", 2, c);
        if (row.type == -2) continue;
        libButton(cv, rowOpt(r), row.folder ? "Suppr." : "Options…");
    }
    if (libRows.empty()) cv.text(280, LIST_Y + 20, "Vide.", 3, DIM);
    if (pages > 1) {
        libButton(cv, P_PREV, "◀", false, TEXT, 3);
        libButton(cv, P_NEXT, "▶", false, TEXT, 3);
        cv.textCentered({625, 700, 280, 70}, std::to_string(projPage + 1) + " / " + std::to_string(pages), 3, DIM);
    }
}

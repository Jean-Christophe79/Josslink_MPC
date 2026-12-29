// MENU → Ouvrir (bouton PROJETS). D'abord la liste des groupes ; dans un groupe : son DrumSet, ses setlists, ses morceaux
// (app_group.cpp). « Anciens morceaux » : ceux d'avant les groupes. « Clips » : enregistrés seuls, rechargés dans une case.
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
const int TAB_ID[2] = {2, 0};   // Setlists, Morceaux
const char* const TABS[2] = {"Setlists", "Morceaux"};
const Box B_BACK{260, 62, 170, 56}, G_OPT{1120, 62, 150, 56}, G_KIT{260, 126, 1010, 68}, G_SET{1122, 131, 140, 58}, G_NEW{1000, 202, 270, 56};
Box tabBox(int i, bool group) { return group ? Box{260 + i * 206, 202, 200, 56} : Box{438 + i * 206, 62, 200, 56}; }
const Box B_NEW{1000, 62, 270, 56};   // nouveau (setlist, morceau, dossier de clips) ; « Annuler » quand on charge un clip
const Box B_DIR{880, 62, 114, 56};      // morceaux : nouveau dossier
const int ROW_H = 74;
int LIST_Y = 166, ROWS = 7;             // selon l'écran affiché
void layout(bool group) { LIST_Y = group ? 268 : 166; ROWS = group ? 5 : 7; }
const Box P_PREV{260, 700, 160, 70}, P_NEXT{1110, 700, 160, 70};
Box rowBox(int r) { return {260, LIST_Y + r * ROW_H, 1010, ROW_H - 7}; }
Box rowOpt(int r) { Box b = rowBox(r); return {b.x + b.w - 148, b.y + 5, 140, b.h - 10}; }
void libButton(Canvas& cv, const Box& r, const std::string& label, bool on = false, uint32_t col = 0xE8E8E8, int scale = 2) {
    cv.focusable(r);
    cv.fill(r, on ? col : PANEL2); cv.frame(r, on ? col : LINE);
    cv.textCentered(r, label, scale, on ? DARK : TEXT);
}
}  // namespace

static std::string count(int n, const std::string& one, const std::string& many) { return std::to_string(n) + " " + (n > 1 ? many : one); }

void App::openLib(LibPlace p, const std::string& group) {
    libPlace = p; libGroup = group;
    libTab = p == LIB_CLIPS ? 1 : libTab == 1 ? 0 : libTab;
    if (p != LIB_CLIPS) clipTargetT = clipTargetS = -1;
    songFolder.clear(); projPage = 0;
    scanLib();
}

void App::scanLib() {
    libRows.clear();
    if (projectsDir.empty()) return;
    if (libPlace == LIB_GROUP && !lib::exists(groupsDir + "/" + libGroup)) libPlace = LIB_TOP;
    layout(libPlace == LIB_GROUP);
    scanSongSets();
    if (libPlace == LIB_TOP) {
        for (const std::string& g : grp::list(groupsDir)) {
            grp::Kit k;
            LibRow r; r.name = r.rel = g; r.folder = true;
            r.sub = count((int)songsIn(g).size(), "morceau", "morceaux") + " · " + count((int)setsIn(g).size(), "setlist", "setlists")
                  + (grp::loadKit(k, groupsDir + "/" + g) ? " · " + std::to_string(k.count()) + " pads sur 64" : " · DrumSet illisible");
            libRows.push_back(r);
        }
        LibRow old; old.name = "Anciens morceaux"; old.type = -3;
        old.sub = count((int)songsIn("").size(), "morceau", "morceaux") + " · " + count((int)setsIn("").size(), "setlist", "setlists");
        LibRow clips; clips.name = "Clips"; clips.type = -4; clips.sub = "enregistrés seuls";
        libRows.push_back(old); libRows.push_back(clips);
    } else if (libTab == 2) {
        for (const std::string& key : setsIn(libPre())) {
            lib::Setlist s;
            LibRow r; r.rel = key; r.name = lib::title(key);
            int n = loadSet(s, key) ? (int)s.songs.size() : 0;
            r.sub = n ? std::to_string(n) + (n > 1 ? " morceaux" : " morceau") : "vide";
            libRows.push_back(r);
        }
    } else if (libPlace == LIB_GROUP) {
        for (const std::string& rel : songsIn(libGroup)) {
            LibRow r; r.rel = rel; r.name = rel.substr(libGroup.size() + 2);
            std::string in = setsOf(rel);
            r.inSet = !in.empty();
            r.sub = in.empty() ? "dans aucune setlist" : "dans " + in;
            libRows.push_back(r);
        }
    } else if (libTab == 0) {
        while (!songFolder.empty() && !lib::exists(projectsDir + "/" + songFolder)) songFolder = lib::folderOf(songFolder);
        std::string dir = songFolder.empty() ? projectsDir : projectsDir + "/" + songFolder;
        if (!songFolder.empty()) { LibRow up; up.name = songFolder.find('/') == std::string::npos ? "◀ Tous les morceaux" : "◀ Dossier parent"; up.folder = true; up.type = -2; libRows.push_back(up); }
        for (const lib::Entry& e : lib::list(dir, ".mpcseq")) {
            std::string rel = lib::join(songFolder, e.name);
            LibRow r; r.rel = rel; r.name = e.name; r.folder = e.folder;
            if (e.folder) {
                int n = (int)lib::listAll(projectsDir + "/" + rel, ".mpcseq").size();
                r.sub = (n ? std::to_string(n) + (n > 1 ? " morceaux" : " morceau") : "vide") + (rel == "JossLink" ? " · envoyés par AblejossLink" : "");
                libRows.push_back(r);
                continue;
            }
            std::string in = setsOf(rel);
            r.inSet = !in.empty();
            r.sub = in.empty() ? "dans aucune setlist" : "dans " + in;
            libRows.push_back(r);
        }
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
    if (libPlace == LIB_GROUP) {
        grp::Kit k;
        libPads = grp::loadKit(k, groupsDir + "/" + libGroup) ? k.count() : -1;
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
    for (const std::string& key : setsIn(groupOf(from))) {
        lib::Setlist s;
        if (!loadSet(s, key)) continue;
        bool changed = false;
        for (size_t i = 0; i < s.songs.size();) {
            if (s.songs[i] == from) {
                changed = true;
                if (to.empty()) { s.songs.erase(s.songs.begin() + i); continue; }
                s.songs[i] = to;
            }
            i++;
        }
        if (changed) saveSet(s);
        if (slActive && slLive.name == key) slLive = s;
    }
    if (slActive && slLive.songs.empty()) closeSetlist();
    syncSetlistIndex();
}

// ---------------------------------------------------------------- ouvrir : une setlist OU un morceau seul

void App::scanSongSets() {
    songSets.clear();
    for (const std::string& key : allSets()) {
        lib::Setlist s;
        if (!loadSet(s, key)) continue;
        for (const std::string& rel : s.songs) {
            auto& v = songSets[rel];
            if (std::find(v.begin(), v.end(), key) == v.end()) v.push_back(key);
        }
    }
}

std::string App::setsOf(const std::string& rel, const std::string& except) const {
    std::string o;
    auto it = songSets.find(rel);
    if (it != songSets.end()) for (const std::string& n : it->second) if (n != except) o += (o.empty() ? "" : ", ") + lib::title(n);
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
    if (slActive) why += "La setlist « " + lib::title(slLive.name) + " » se ferme.";
    if (why.empty()) { go(); return; }
    askConfirm(what + "\n" + why + "\nTout est enregistré.", yes, std::move(go));
}

void App::askNewSong() {
    leaving("Nouveau morceau, ouvert seul ?", "Nouveau", [this]() {
        if (view == V_PROJ ? libPlace == LIB_GROUP : !grpOpen.empty()) { newProject("@" + (view == V_PROJ ? libGroup : grpOpen)); return; }   // dans le groupe affiché, ou celui du morceau ouvert
        bool mine = view == V_PROJ && libPlace == LIB_OLD && libTab == 0 && songFolder != "JossLink" && songFolder.rfind("JossLink/", 0) != 0;
        newProject(mine ? songFolder : "");   // dans le dossier affiché
    });
}

void App::pickSong(const lib::Setlist& s, const std::string& title, std::function<void(const std::string&)> done) {
    std::vector<std::string> rels, items;
    scanSongSets();
    for (const std::string& p : songsIn(groupOf(s.name))) {   // une setlist ne mélange pas deux groupes
        if (std::find(s.songs.begin(), s.songs.end(), p) != s.songs.end()) continue;   // déjà dedans : pas de doublon
        std::string in = setsOf(p, s.name);
        rels.push_back(p);
        items.push_back(lib::title(p) + (in.empty() ? "" : "   (dans " + in + ")"));
    }
    if (rels.empty()) { say(songsIn(groupOf(s.name)).empty() ? "Ce groupe n'a pas encore de morceau" : "Tous les morceaux y sont déjà", 2.f); return; }
    askList(title, items, [rels, done](int i) { if (i >= 0 && i < (int)rels.size()) done(rels[i]); });
}

void App::askOpenSetlist(const std::string& name) {
    lib::Setlist s;
    if (!loadSet(s, name)) { say("Setlist illisible"); return; }
    if (slActive && slLive.name == name) { openSection(SEC_SET); return; }
    if (s.songs.empty()) {
        pickSong(s, "« " + lib::title(name) + " » est vide : son 1er morceau ?", [this, s, name](const std::string& rel) {
            lib::Setlist n = s;
            n.songs.push_back(rel);
            saveSet(n);
            askOpenSetlist(name);
        });
        return;
    }
    leaving("Ouvrir la setlist « " + lib::title(name) + " » ?", "Ouvrir", [this, s]() {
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
        std::string key = libPre().empty() ? n : "@" + libPre() + "/" + n;
        if (lib::exists(setPath(key) + ".setlist")) { say("« " + n + " » existe déjà"); return; }
        lib::Setlist s; s.name = key; s.chain = false;
        if (!saveSet(s)) { say("Création impossible"); return; }
        scanLib();
        askOpenSetlist(key);
    });
}

void App::renameProject(const std::string& rel) {
    if (jossSong(rel)) { say("Morceau JossLink : renomme-le dans AblejossLink", 2.5f); return; }
    askText("Renommer le morceau", lib::title(rel), [this, rel](const std::string& raw) {
        std::string n = lib::cleanName(raw);
        if (n.empty()) { say("Nom vide"); return; }
        std::string to = lib::join(lib::folderOf(rel), n);
        if (to == rel) return;
        if (lib::exists(projectPath(to))) { say("« " + n + " » existe déjà"); return; }
        if (!moveProject(rel, to)) { say("Renommage impossible"); return; }
        scanProjects();
        say("Renommé : « " + n + " »");
    });
}

bool App::jossSong(const std::string& rel) const {
    return rel.rfind("JossLink/", 0) == 0 && lib::exists(jossDir() + "/Morceaux/" + rel.substr(9) + ".json");
}

bool App::moveProject(const std::string& rel, const std::string& to) {
    bool cur = rel == projectName;
    if (cur) saveNow();
    if (lib::exists(projectPath(to)) || !lib::renameFile(projectPath(rel), projectPath(to))) return false;
    holdSet = true;   // le temps que la setlist prenne le nouveau nom
    if (cur) setCurrent(to);
    updateSetlistPaths(rel, to);
    holdSet = false;
    syncSetlistIndex();
    return true;
}

// Nouveau dossier de morceaux dans « in ». Trois niveaux au plus.
void App::askSongFolder(const std::string& in, std::function<void(const std::string&)> done) {
    if (std::count(in.begin(), in.end(), '/') >= 2) { say("Trois niveaux de dossiers au plus"); return; }
    askText(in.empty() ? "Nouveau dossier de morceaux" : "Nouveau dossier dans « " + lib::title(in) + " »", "", [this, in, done](const std::string& raw) {
        std::string n = lib::cleanName(raw), rel = lib::join(in, n);
        if (n.empty()) return;
        if (rel == "JossLink" || rel[0] == '@') { say("Ce nom est réservé"); return; }
        if (lib::exists(projectsDir + "/" + rel)) { say("« " + n + " » existe déjà"); return; }
        if (!lib::mkdirs(projectsDir + "/" + rel)) { say("Création impossible"); return; }
        done(rel);
    });
}

void App::askMoveProject(const std::string& rel) {
    if (jossSong(rel)) { say("Morceau JossLink : il se range dans AblejossLink", 2.5f); return; }
    std::vector<std::string> to, items;
    if (!lib::folderOf(rel).empty()) { to.push_back(""); items.push_back("Hors dossier"); }
    for (const std::string& f : lib::folders(projectsDir))
        if (f != lib::folderOf(rel) && f != "JossLink" && f.rfind("JossLink/", 0) != 0) { to.push_back(f); items.push_back("▸ " + f); }
    items.push_back("Nouveau dossier…");
    auto go = [this, rel](const std::string& f) {
        std::string dest = lib::join(f, lib::title(rel));
        if (lib::exists(projectPath(dest))) { say("Il y a déjà un « " + lib::title(rel) + " » à cet endroit", 2.5f); return; }
        if (!moveProject(rel, dest)) { say("Déplacement impossible"); return; }
        scanProjects();
        say("« " + lib::title(rel) + " » rangé" + (f.empty() ? " hors dossier" : " dans « " + f + " »"), 2.f);
    };
    askList("Déplacer « " + lib::title(rel) + " » vers…", items, [this, to, go](int i) {
        if (i >= 0 && i < (int)to.size()) go(to[i]);
        else if (i == (int)to.size()) askSongFolder("", go);
    });
}

void App::songFolderOptions(const std::string& rel) {
    askList("Dossier « " + lib::title(rel) + " »", {"Renommer…", "Supprimer (s'il est vide)"}, [this, rel](int k) {
        if (k == 1) {
            if (lib::removeDir(projectsDir + "/" + rel)) { scanLib(); say("Dossier « " + lib::title(rel) + " » supprimé"); }
            else say("Le dossier n'est pas vide : déplace d'abord ses morceaux", 2.5f);
            return;
        }
        if (k != 0) return;
        askText("Renommer le dossier", lib::title(rel), [this, rel](const std::string& raw) {
            std::string n = lib::cleanName(raw), to = lib::join(lib::folderOf(rel), n);
            if (n.empty() || to == rel) return;
            if (to == "JossLink" || to[0] == '@') { say("Ce nom est réservé"); return; }
            if (lib::exists(projectsDir + "/" + to)) { say("« " + n + " » existe déjà"); return; }
            std::vector<std::string> songs = lib::listAll(projectsDir + "/" + rel, ".mpcseq");
            bool cur = projectName.rfind(rel + "/", 0) == 0;
            if (cur) saveNow();
            if (!lib::renameFile(projectsDir + "/" + rel, projectsDir + "/" + to)) { say("Renommage impossible"); return; }
            holdSet = true;
            if (cur) setCurrent(to + projectName.substr(rel.size()));
            for (const std::string& s : songs) updateSetlistPaths(rel + "/" + s, to + "/" + s);
            holdSet = false;
            syncSetlistIndex();
            scanProjects();
            say("Dossier renommé : « " + n + " »");
        });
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
        std::string to = lib::cleanName(raw), in = lib::folderOf(projectName);
        if (to.empty()) { say("Nom vide"); return; }
        if (in != "JossLink" && in.rfind("JossLink/", 0) != 0) to = lib::join(in, to);   // à côté de l'original
        if (lib::exists(projectPath(to))) { say("« " + lib::title(to) + " » existe déjà"); return; }
        saveNow();
        {
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            unlinkJoss(eng.song, false);
        }
        setCurrent(to);
        lastSavedText.clear();
        saveNow();
        scanProjects();
        say("Copie « " + lib::title(to) + " » ouverte, l'original est gardé", 2.f);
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
    saveSet(slEdit);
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
    if (!lib::exists(projectPath(rel))) { say("« " + lib::title(rel) + " » introuvable"); return false; }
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
        say("Setlist « " + lib::title(s.name) + " » : " + std::to_string(index + 1) + "/" + std::to_string(s.songs.size()));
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
    layout(libPlace == LIB_GROUP);
    bool grpHere = libPlace == LIB_GROUP, top = libPlace == LIB_TOP, songs = grpHere || libPlace == LIB_OLD;
    if (!top && B_BACK.contains(x, y)) { openLib(LIB_TOP); return; }
    if (grpHere && G_OPT.contains(x, y)) { groupOptions(); return; }
    if (grpHere && G_KIT.contains(x, y)) { openGroupKit(); return; }
    for (int i = 0; songs && i < 2; i++)
        if (tabBox(i, grpHere).contains(x, y)) { libTab = TAB_ID[i]; projPage = 0; scanLib(); return; }
    bool inJoss = songFolder == "JossLink" || songFolder.rfind("JossLink/", 0) == 0;
    if (libPlace == LIB_OLD && libTab == 0 && !inJoss && B_DIR.contains(x, y)) {
        askSongFolder(songFolder, [this](const std::string& rel) { songFolder = rel; projPage = 0; scanLib(); });
        return;
    }
    if ((grpHere ? G_NEW : B_NEW).contains(x, y)) {
        if (top) askNewGroup();
        else if (libTab == 2) askNewSetlist();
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
    if (top) {
        if (row.type == -3) openLib(LIB_OLD); else if (row.type == -4) openLib(LIB_CLIPS); else openLib(LIB_GROUP, row.rel);
        return;
    }
    if (libTab == 2) {   // setlists
        if (!opt) { askOpenSetlist(row.rel); return; }
        lib::Setlist s;
        if (!loadSet(s, row.rel)) { say("Setlist illisible"); return; }
        slEdit = s;
        setOptions();
        return;
    }
    if (libTab == 0) {   // morceaux
        if (row.type == -2) { songFolder = lib::folderOf(songFolder); projPage = 0; scanLib(); return; }
        if (row.folder) {
            if (opt && !inJoss && row.rel != "JossLink") { songFolderOptions(row.rel); return; }
            songFolder = row.rel; projPage = 0; scanLib();
            return;
        }
        if (opt && !grpHere && !jossSong(row.rel)) {
            askList("« " + row.name + " »", {"Renommer…", "Déplacer dans un dossier…", "Supprimer…"}, [this, rel = row.rel](int k) {
                if (k == 0) renameProject(rel); else if (k == 1) askMoveProject(rel); else if (k == 2) deleteProject(rel);
            });
            return;
        }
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
    bool grpHere = libPlace == LIB_GROUP, top = libPlace == LIB_TOP;
    layout(grpHere);
    if (!top) libButton(cv, B_BACK, "◀ Groupes");
    for (int i = 0; (grpHere || libPlace == LIB_OLD) && i < 2; i++) libButton(cv, tabBox(i, grpHere), TABS[i], libTab == TAB_ID[i], GOLD, 3);
    if (libPlace == LIB_CLIPS) cv.text(450, 80, "Clips", 3, TEXT);
    std::string info;
    uint32_t col = DIM;
    if (top) {
        cv.text(266, 80, "Ouvrir", 3, TEXT);
        libButton(cv, B_NEW, "+ Nouveau groupe", true, ORANGE);
        info = "Un groupe : un DrumSet, et les morceaux et setlists qui s'en servent.";
    } else if (grpHere) {
        cv.fitted(450, 78, 650, libGroup, 4, TEXT);
        libButton(cv, G_OPT, "Options…");
        cv.focusable(G_KIT);
        cv.fill(G_KIT, PANEL); cv.frame(G_KIT, BLUE, 2);
        cv.text(G_KIT.x + 24, G_KIT.y + 23, "DrumSet du groupe", 3, TEXT);
        std::string n = libPads < 0 ? "illisible" : std::to_string(libPads) + " pads pris · " + std::to_string(grp::PADS - libPads) + " libres";
        cv.text(G_SET.x - 24 - Canvas::textWidth(n, 2), G_KIT.y + 26, n, 2, DIM);
        libButton(cv, G_SET, "Régler");
        libButton(cv, G_NEW, libTab == 2 ? "+ Nouvelle setlist" : "+ Nouveau morceau", true, libTab == 2 ? ORANGE : BLUE);
    } else if (libTab == 2) {
        libButton(cv, B_NEW, "+ Nouvelle setlist", true, ORANGE);
        info = "Ouvrir une setlist : on ne travaille que sur ses morceaux.";
    } else if (libTab == 0) {
        libButton(cv, B_NEW, "+ Nouveau morceau", true, BLUE);
        if (songFolder != "JossLink" && songFolder.rfind("JossLink/", 0) != 0) libButton(cv, B_DIR, "+ Dossier");
        info = "Anciens morceaux : chacun a sa batterie.";
        if (!songFolder.empty()) { info = "Morceaux ▸ " + songFolder; for (size_t i = 0; (i = info.find('/', i)) != std::string::npos;) info.replace(i, 1, " ▸ "); }
    } else if (clipTargetT >= 0) {
        libButton(cv, B_NEW, "Annuler");
        info = "Choisis le clip à mettre dans " + track(clipTargetT).name + ", scène " + std::to_string(clipTargetS + 1);
        col = GOLD;
    } else {
        libButton(cv, B_NEW, "Nouveau dossier…");
        info = libFolder.empty() ? "Enregistrer un clip : appui long sur sa case en Session." : "Clips ▸ " + libFolder;
    }
    if (!info.empty()) cv.fitted(266, 134, 1000, info, 2, col);

    int pages = std::max(1, ((int)libRows.size() + ROWS - 1) / ROWS);
    projPage = std::min(projPage, pages - 1);
    for (int r = 0; r < ROWS; r++) {
        int i = projPage * ROWS + r;
        if (i >= (int)libRows.size()) break;
        const LibRow& row = libRows[i];
        Box b = rowBox(r);
        bool cur = libTab == 2 ? slActive && row.rel == slLive.name : libTab == 0 && row.type != -2 && (row.folder ? projectName.rfind(row.rel + "/", 0) == 0 : row.rel == projectName);
        if (top) cur = row.type == -3 ? grpOpen.empty() : row.type != -4 && row.rel == grpOpen;
        uint32_t c = slActive ? ORANGE : BLUE;
        cv.focusable(b);
        cv.fill(b, cur ? mix(PANEL, c, 0.18f) : PANEL);
        if (cur) cv.fill(b.x, b.y, 8, b.h, c);
        bool two = !row.sub.empty();
        cv.fitted(b.x + 24, b.y + (two ? 9 : b.h / 2 - 10), 690, row.folder && row.type != -2 && !top ? "▸ " + row.name : row.name, 3, row.folder ? GOLD : TEXT);
        if (two) cv.fitted(b.x + 24, b.y + 42, 690, row.sub, 2, row.inSet ? ORANGE : DIM);
        if (cur) cv.text(b.x + 740, b.y + b.h / 2 - 7, top ? "ouvert ici" : libTab == 2 ? "ouverte" : row.folder ? "ouvert ici" : "ouvert", 2, c);
        if (top || row.type == -2 || (libTab == 0 && row.folder && (row.rel == "JossLink" || row.rel.rfind("JossLink/", 0) == 0))) continue;
        libButton(cv, rowOpt(r), row.folder && libTab != 0 ? "Suppr." : "Options…");
    }
    if (libRows.empty()) cv.text(280, LIST_Y + 20, grpHere ? libTab == 2 ? "Pas encore de setlist." : "Pas encore de morceau." : "Vide.", 3, DIM);
    if (pages > 1) {
        libButton(cv, P_PREV, "◀", false, TEXT, 3);
        libButton(cv, P_NEXT, "▶", false, TEXT, 3);
        cv.textCentered({625, 700, 280, 70}, std::to_string(projPage + 1) + " / " + std::to_string(pages), 3, DIM);
    }
}

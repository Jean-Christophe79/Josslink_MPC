// Choisir le sample d'un pad, un par un (réglages Drums ou Percus → toucher un pad).
// À gauche les endroits (mes DrumSets, sons JossLink, mes samples, carte SD Akai, clés USB), à droite leurs dossiers.
// Toucher un fichier l'écoute ; « Mettre sur le pad » le pose. Un sample pris hors de nos dossiers est
// d'abord copié dans <données>/Samples : la clé peut être retirée. Rien n'est jamais écrit ailleurs.
#include "app.h"
#include <algorithm>
#include <set>
#include <cmath>
#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
const uint32_t PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, GOLD = 0xFFD23F, BLUE = 0x9CC4E8;
const Box B_BACK{10, 62, 150, 44}, B_PADPREV{900, 62, 180, 44}, B_PADNEXT{1090, 62, 180, 44};
const Box B_FIND{1070, 118, 200, 48}, B_TIDY{900, 118, 160, 48};
const int LX = 300, LY = 176, LW = 970, LH = 52;
const Box B_FIRST{300, 656, 90, 60}, B_PREV{396, 656, 90, 60}, B_NEXT{640, 656, 90, 60}, B_LAST{736, 656, 90, 60};
const Box B_PUT{840, 656, 430, 60}, B_ORIGIN{10, 656, 280, 60}, B_UNDO{10, 724, 137, 60}, B_REDO{153, 724, 137, 60};
const size_t MAX_FIND = 500;
const long long MAX_BYTES = 40LL * 1024 * 1024;   // un son de batterie, pas un morceau entier
Box placeBox(int i) { return {10, 118 + i * 58, 280, 52}; }
const int MAX_PLACES = 9;
const char* const CATALOG = "#catalogue";
const char* const DRUMSETS = "#drumsets";
const Box B_NEAR{1040, 724, 230, 60}, B_RESET{890, 170, 170, 44}, B_CFIND{1070, 170, 200, 44};
// Filtres du catalogue : instrument, style, puissance, couleur, durée, attaque, ordre
const int NF = 7;
const char* const F_NAME[NF] = {"INSTRUMENT", "STYLE", "PUISSANCE", "COULEUR", "DURÉE", "ATTAQUE", "ORDRE"};
const char* const F_VAL[4][4] = {{"Toutes", "Doux", "Moyen", "Fort"}, {"Toutes", "Grave", "Médium", "Brillant"},
                                 {"Toutes", "Court", "Moyen", "Long"}, {"Toutes", "Molle", "Moyenne", "Claquante"}};
const char* const SORTS[cat::S_COUNT] = {"Plus fort", "Plus doux", "Plus aigu", "Plus grave", "Plus court", "Nom"};
Box filterBox(int k) {
    static const int X[NF + 1] = {300, 476, 632, 752, 878, 994, 1134, 1276};
    return {X[k], 114, X[k + 1] - X[k] - 6, 50};
}
int listY(bool cat) { return cat ? 224 : LY; }

void smpButton(Canvas& cv, const Box& r, const std::string& label, bool on = false, bool enabled = true) {
    cv.focusable(r);
    cv.fill(r, on ? GOLD : PANEL2); cv.frame(r, on ? GOLD : LINE);
    cv.textFit({r.x + 6, r.y + 2, r.w - 12, r.h - 4}, label, 2, on ? DARK : enabled ? TEXT : 0x5A5A5A);
}
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
bool isAudio(const std::string& n) {
    std::string e = n.size() > 5 ? lower(n.substr(n.size() - 5)) : lower(n);
    return e == ".flac" || (e.size() >= 4 && e.compare(e.size() - 4, 4, ".wav") == 0);
}
std::string stem(const std::string& path) {
    std::string t = lib::title(path);
    size_t d = t.rfind('.');
    return d == std::string::npos || d == 0 ? t : t.substr(0, d);
}
// Un dossier : sous-dossiers et fichiers audio (sans « stat » sur chacun : certains en ont des milliers).
void readDir(const std::string& dir, std::vector<std::string>& dirs, std::vector<std::string>& files) {
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.' || n.find('\n') != std::string::npos) continue;
        bool isDir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN || e->d_type == DT_LNK) {
            struct stat st;
            if (stat((dir + "/" + n).c_str(), &st) != 0) continue;
            isDir = S_ISDIR(st.st_mode) && e->d_type != DT_LNK;   // pas de boucle par un lien
        }
        if (isDir) dirs.push_back(n);
        else if (isAudio(n)) files.push_back(n);
    }
    closedir(d);
    auto less = [](const std::string& a, const std::string& b) { std::string x = lower(a), y = lower(b); return x != y ? x < y : a < b; };
    std::sort(dirs.begin(), dirs.end(), less);
    std::sort(files.begin(), files.end(), less);
}
// Faux si ce son (même nom montré, même taille) est déjà dans la liste.
bool fresh(std::set<std::string>& seen, const std::string& path) {
    if (path.find("/JossLink/Sons/") == std::string::npos) return true;
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return true;
    return seen.insert(lower(soundTitle(path)) + "|" + std::to_string((long long)st.st_size)).second;
}
std::vector<std::string> wordsOf(const std::string& s) {
    std::vector<std::string> words;
    std::string w;
    for (char c : lower(s) + " ") { if (c == ' ') { if (!w.empty()) words.push_back(w); w.clear(); } else w += c; }
    return words;
}
// Les fichiers (kind 0) dans l'ordre des noms montrés, après les dossiers.
template <class V> void byTitle(V& rows) {
    auto f = std::find_if(rows.begin(), rows.end(), [](const auto& r) { return r.kind == 0; });
    std::stable_sort(f, rows.end(), [](const auto& a, const auto& b) { return lower(a.name) < lower(b.name); });
}
bool slurpFile(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char b[65536];
    size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0) out.append(b, n);
    bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}
}  // namespace

// Pose un sample sur un pad (nul : son d'origine). Le niveau et les réglages du pad ne bougent pas.
void App::putSample(int t, int pad, SamplePtr s) {
    undoCheck = 0.f; updateUndo();   // un pad changé = une étape, même coup sur coup
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    auto* dk = dynamic_cast<DrumKit*>(track(t).inst.get());
    if (!dk || pad < 0 || pad >= DrumKit::PADS) return;
    dk->setSample(pad, s);
    // Morceau JossLink : ce choix reste quand son fichier est relu.
    if (t == 0 && !eng.song.joss.empty() && pad < JOSS_PADS) eng.song.jossOwn[eng.song.ownKey(pad)] = s ? s->path : "";
}

void App::openSamples(int t, int pad) {
    smpTrack = t; smpPad = pad;
    selTrack = t; selSound[t] = pad;
    padBank[t] = pad / DrumKit::BANK;
    smpSet = false;
    smpOpen();
    eng.liveNoteOn(t, pad, 110);
}

void App::openSetSamples() {
    smpPad = dsSel;
    smpSet = true;
    smpOpen();
}

SamplePtr App::smpCurrent() const {
    if (smpSet) return dsPads[smpPad].smp;
    auto* dk = dynamic_cast<const DrumKit*>(track(smpTrack).inst.get());
    return dk ? dk->sample(smpPad) : nullptr;
}

std::string App::smpCurrentName() const {
    if (smpSet) return dsPads[smpPad].smp ? dsPads[smpPad].label : "vide";
    return track(smpTrack).inst->soundName(smpPad);
}

void App::smpPlayPad() {
    eng.stopPreview();
    if (smpSet) dsPlay(smpPad, 110); else eng.liveNoteOn(smpTrack, smpPad, 110);
}

void App::smpOpen() {
    smpProj = projectName;
    smpSel.clear(); smpInfo.clear(); smpHeard.reset();
    view = V_SMP;
    smpAutoInst = true; smpNear.clear();
    smpPadChanged();
    if (catalog.running() && time - smpScanned > 120.f) { smpScanned = time; catalog.rescan(); }   // sons arrivés depuis
    smpScanPlaces();
    // On revient là où on était ; une clé, refermée entre-temps, est rouverte.
    std::string dir = smpDir;
    for (const SmpPlace& p : smpPlaces) {
        if (smpRoot.empty() || (p.usb.empty() ? p.root != smpRoot : p.usb != smpUsb)) continue;
        smpGoPlace(p);
        if (dir.rfind(smpRoot, 0) == 0 && lib::exists(smpInSets() && dir != smpRoot ? dsPath(smpSetOf(dir)) : dir)) { smpDir = dir; smpScan(); }
        return;
    }
    if (!smpPlaces.empty()) smpGoPlace(smpPlaces[0]);
}

void App::smpScanPlaces() {
    smpPlaces.clear();
    if (catalog.running()) smpPlaces.push_back({"Catalogue", CATALOG, ""});
    if (!dataDir.empty() && !lib::listAll(dataDir + "/DrumSets", ".zip").empty()) smpPlaces.push_back({"Mes DrumSets", DRUMSETS, ""});
    if (!jossDir().empty() && lib::exists(jossDir() + "/Sons")) smpPlaces.push_back({"Sons JossLink", jossDir() + "/Sons", ""});
    if (!samplesDir.empty()) smpPlaces.push_back({"Mes samples", samplesDir, ""});
    if (!akaiDir.empty() && lib::exists(akaiDir)) smpPlaces.push_back({"Carte SD Akai", akaiDir, ""});
    if (usbList) for (auto& u : usbList()) if ((int)smpPlaces.size() < MAX_PLACES) smpPlaces.push_back({"USB : " + u.second, "", u.first});
    smpCheck = time + 2.f;
}

void App::smpGoPlace(const SmpPlace& p) {
    std::string root = p.root;
    if (!p.usb.empty()) {
        root = usbOpen ? usbOpen(p.usb) : "";
        if (root.empty()) { say("Impossible d'ouvrir « " + p.name + " »"); return; }
        smpUsbUsed = true;
    }
    smpRoot = smpDir = root; smpUsb = p.usb;
    smpCat = root == CATALOG;
    smpFind.clear(); smpPage = 0;
    smpScan();
}

void App::smpScan() {
    smpRows.clear();
    if (smpDir.empty()) return;
    if (smpCat) {
        std::vector<cat::Row> rows = smpNear.empty() ? catalog.query(smpQ) : catalog.nearTo(smpNearF, smpNearPath, smpQ.inst, 200);
        smpRows.reserve(rows.size());
        for (auto& c : rows) { SmpRow row; row.name = soundTitle(c.path); row.path = c.path; row.inCat = true; row.c = c; smpRows.push_back(std::move(row)); }
    } else if (smpInSets()) {
        smpScanSets(wordsOf(smpFind));
    } else if (smpFind.empty()) {
        std::vector<std::string> dirs, files;
        readDir(smpDir, dirs, files);
        if (smpDir != smpRoot) smpRows.push_back({"◀ Dossier parent", lib::folderOf(smpDir), 2, false, {}});
        for (auto& n : dirs) smpRows.push_back({n, smpDir + "/" + n, 1, false, {}});
        std::set<std::string> seen;   // un même son envoyé avec plusieurs morceaux : une seule ligne
        for (auto& n : files) if (fresh(seen, smpDir + "/" + n)) smpRows.push_back({soundTitle(smpDir + "/" + n), smpDir + "/" + n, 0, false, {}});
        byTitle(smpRows);
    } else {   // recherche dans ce dossier et ceux qu'il contient : tous les mots, dans n'importe quel ordre
        std::vector<std::string> words = wordsOf(smpFind);
        std::vector<std::pair<std::string, int>> todo{{smpDir, 0}};
        std::set<std::string> seen;
        for (size_t k = 0; k < todo.size() && smpRows.size() < MAX_FIND; k++) {
            auto [dir, depth] = todo[k];
            std::vector<std::string> dirs, files;
            readDir(dir, dirs, files);
            if (depth < 8) for (auto& n : dirs) todo.push_back({dir + "/" + n, depth + 1});
            for (auto& n : files) {
                std::string l = lower(soundTitle(dir + "/" + n));
                bool all = true;
                for (auto& x : words) all = all && l.find(x) != std::string::npos;
                if (all && smpRows.size() < MAX_FIND && fresh(seen, dir + "/" + n)) smpRows.push_back({soundTitle(dir + "/" + n), dir + "/" + n, 0, false, {}});
            }
        }
    }
    int pages = std::max(1, ((int)smpRows.size() + smpRowsN() - 1) / smpRowsN());
    smpPage = std::clamp(smpPage, 0, pages - 1);
}

// ---------------------------------------------------------------- ranger « Mes samples »

// Déplace et / ou renomme un de nos samples. Les morceaux le retrouvent (movedSample) ; ce qui est en mémoire suit.
std::string App::moveSample(const std::string& from, const std::string& folder, const std::string& wanted) {
    std::string dir = samplesDir + (folder.empty() ? "" : "/" + folder), ext = from.substr(from.rfind('.')), name = lib::cleanName(wanted), to;
    if (name.empty() || !lib::mkdirs(dir)) return "";
    for (int i = 1;; i++) {
        to = dir + "/" + name + (i > 1 ? " " + std::to_string(i) : "") + ext;
        if (to == from) return from;
        if (!sampleTaken(to) || (!lib::exists(to) && !lib::exists(originalPath(to)) && movedSample(to) == from)) break;
    }
    undoCheck = 0.f; updateUndo();
    std::string o = originalPath(from), o2 = originalPath(to);
    bool orig = lib::exists(o);
    if (orig && (!lib::mkdirs(lib::folderOf(o2)) || !lib::renameFile(o, o2))) return "";
    if (!moveSampleFile(from, to)) { if (orig) lib::renameFile(o2, o); return ""; }
    std::string shown = soundTitle(to);
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto fix = [&](const SamplePtr& s) { if (s && s->path == from) { s->path = to; s->name = shown; } };
        auto all = [&](const std::vector<SamplePtr>& v) { for (auto& s : v) fix(s); };
        for (int t = 0; t < NTRACKS; t++) {
            if (auto* dk = dynamic_cast<DrumKit*>(track(t).inst.get())) for (int p = 0; p < DrumKit::PADS; p++) fix(dk->sample(p));
            if (auto* ps = dynamic_cast<PolySynth*>(track(t).inst.get())) fix(ps->sample);
        }
        for (auto& c : eng.song.audio) { fix(c.s); if (c.path == from) c.path = to; }
        for (auto& own : eng.song.jossOwn) if (own.second == from) own.second = to;
        fix(editSample); fix(smpHeard); all(smpUndo); all(smpRedo); all(kitSrc.smp);
        for (auto& u : undoStack) all(u.smp);
        for (auto& u : redoStack) all(u.smp);
        all(undoCur.smp);
    }
    if (undoReady && undoProject == projectName) undoCur = undoNow();   // ranger n'est pas une étape d'annulation
    if (smpSel == from) smpSel = to;
    return to;
}

void App::askSampleFolder(std::function<void(const std::string&)> done) {
    askText("Nouveau dossier de samples", "", [this, done](const std::string& raw) {
        std::string n = lib::cleanName(raw);
        if (n.empty()) return;
        if (lower(n) == "drumsets") { say("Ce nom est réservé aux DrumSets"); return; }
        if (!lib::mkdirs(samplesDir + "/" + n)) { say("Création impossible"); return; }
        done(n);
    });
}

// Les samples hors dossier vont chacun dans celui de leur instrument (lu dans leur nom).
void App::tidySamples() {
    std::vector<std::string> dirs, files;
    readDir(samplesDir, dirs, files);
    int done = 0, left = 0;
    for (const std::string& f : files) {
        int inst = -1, style = 0;
        cat::classify(stem(f), inst, style);
        if (inst < 0 || inst == cat::instrumentCount() - 1 || moveSample(samplesDir + "/" + f, cat::folderFor(inst), stem(f)).empty()) left++;
        else done++;
    }
    saveNow();
    if (catalog.running()) catalog.rescan();
    smpPage = 0;
    smpScan();
    say(std::to_string(done) + (done > 1 ? " samples rangés" : " sample rangé") + (left ? ", " + std::to_string(left) + (left > 1 ? " laissés (instrument inconnu)" : " laissé (instrument inconnu)") : ""), 3.f);
}

void App::tidyMenu() {
    std::vector<std::string> names, dirs, files;
    std::vector<std::function<void()>> acts;
    auto add = [&](const std::string& n, std::function<void()> f) { names.push_back(n); acts.push_back(std::move(f)); };
    auto after = [this](const std::string& to) {
        if (to.empty()) { say("Déplacement impossible"); return; }
        saveNow();
        if (catalog.running()) catalog.rescan();
        smpScan();
    };
    std::string kits = samplesDir + "/DrumSets", sel = smpSel;
    if (sel.rfind(samplesDir + "/", 0) == 0 && sel.rfind(kits + "/", 0) != 0 && lib::exists(sel)) {
        std::string name = stem(sel);
        add("Déplacer « " + name + " »…", [this, sel, name, after]() {
            std::string here = lib::folderOf(sel) == samplesDir ? "" : lib::title(lib::folderOf(sel));
            std::vector<std::string> to, items, dirs, files;
            if (!here.empty()) { to.push_back(""); items.push_back("Hors dossier"); }
            readDir(samplesDir, dirs, files);
            for (auto& d : dirs) if (d != here && d != "DrumSets") { to.push_back(d); items.push_back("▸ " + d); }
            items.push_back("Nouveau dossier…");
            auto go = [this, sel, name, after](const std::string& d) {
                std::string p = moveSample(sel, d, name);
                after(p);
                if (!p.empty()) say("« " + soundTitle(p) + " » rangé" + (d.empty() ? " hors dossier" : " dans « " + d + " »"));
            };
            askList("Déplacer « " + name + " » vers…", items, [this, to, go](int i) {
                if (i >= 0 && i < (int)to.size()) go(to[i]);
                else if (i == (int)to.size()) askSampleFolder(go);
            });
        });
        add("Renommer « " + name + " »…", [this, sel, name, after]() {
            askText("Renommer le sample", name, [this, sel, name, after](const std::string& raw) {
                std::string n = lib::cleanName(raw), dir = lib::folderOf(sel) == samplesDir ? "" : lib::title(lib::folderOf(sel));
                if (!n.empty() && n != name) after(moveSample(sel, dir, n));
            });
        });
    }
    readDir(samplesDir, dirs, files);
    if (int n = (int)files.size())
        add("Ranger par instrument (" + std::to_string(n) + " hors dossier)", [this, n]() {
            askConfirm("Ranger " + std::to_string(n) + (n > 1 ? " samples" : " sample") + " dans des dossiers Kick, Snare… ?\nTes morceaux les retrouvent tout seuls.", "Ranger", [this]() { tidySamples(); });
        });
    add("Nouveau dossier…", [this]() { askSampleFolder([this](const std::string& d) { smpDir = samplesDir + "/" + d; smpPage = 0; smpScan(); }); });
    if (smpDir != samplesDir && smpDir.rfind(kits, 0) != 0) {
        dirs.clear(); files.clear();
        readDir(smpDir, dirs, files);
        if (dirs.empty() && files.empty()) add("Supprimer ce dossier vide", [this, dir = smpDir]() {
            lib::removeDir(dir + "/.originaux");   // seulement s'ils sont vides
            if (!lib::removeDir(dir)) { say("Le dossier n'est pas vide"); return; }
            smpDir = samplesDir; smpPage = 0; smpScan();
        });
    }
    askList("Ranger mes samples", names, [acts](int i) { if (i >= 0 && i < (int)acts.size()) acts[i](); });
}

// ---------------------------------------------------------------- « Mes DrumSets »

bool App::smpInSets() const { return smpRoot == DRUMSETS; }

// Le set d'un dossier ou d'un son de « Mes DrumSets » ; vide pour tout autre chemin.
std::string App::smpSetOf(const std::string& path, int* pad) const {
    std::string root = std::string(DRUMSETS) + "/";
    if (path.rfind(root, 0) != 0) return "";
    std::string s = path.substr(root.size());
    if (!pad) return s;
    size_t cut = s.rfind('/');
    if (cut == std::string::npos) return "";
    *pad = std::atoi(s.c_str() + cut + 1);
    return *pad >= 0 && *pad < dset::PADS ? s.substr(0, cut) : "";
}

SamplePtr App::smpSetSound(const std::string& path) {
    int pad = 0;
    std::string set = smpSetOf(path, &pad), why;
    if (set.empty()) return nullptr;
    if (set != smpSetName) {
        smpSetName.clear();
        if (!dset::read(smpSetPads, dsPath(set), why)) { smpSetPads = dset::Pads(); say("« " + set + " » : " + why, 3.f); return nullptr; }
        smpSetName = set;
    }
    return smpSetPads[pad].smp;
}

// Les sets, les sons d'un set, ou la recherche : dans le set ouvert, sinon dans tous.
void App::smpScanSets(const std::vector<std::string>& words) {
    if (smpSet) dsFlush();   // le set en cours est dans la liste, à jour
    smpSetPads = dset::Pads(); smpSetName.clear();
    bool top = smpDir == smpRoot;
    std::vector<std::string> sets = top ? lib::listAll(dataDir + "/DrumSets", ".zip") : std::vector<std::string>{smpSetOf(smpDir)};
    if (!top && words.empty()) smpRows.push_back({"◀ Tous mes DrumSets", smpRoot, 2, false, {}});
    for (const std::string& set : sets) {
        std::string dir = smpRoot + "/" + set;
        if (top && words.empty()) { smpRows.push_back({set, dir, 1, false, {}}); continue; }
        for (auto& [pad, label] : dset::names(dsPath(set))) {
            std::string l = lower(label + " " + set);
            bool all = true;
            for (auto& x : words) all = all && l.find(x) != std::string::npos;
            if (all && smpRows.size() < MAX_FIND) smpRows.push_back({top ? label + "  ·  " + set + " " + dsPadName(pad) : dsPadName(pad) + "  " + label, dir + "/" + std::to_string(pad), 0, false, {}});
        }
    }
}

void App::startCatalog() {
    if (dataDir.empty()) return;
    std::vector<std::string> roots;
    if (!jossDir().empty()) roots.push_back(jossDir() + "/Sons");
    if (!samplesDir.empty()) roots.push_back(samplesDir);
    if (!akaiDir.empty()) roots.push_back(akaiDir);
    catalog.start(dataDir + "/catalogue.txt", roots);
}

// Le catalogue montre d'abord les sons du même instrument que le pad.
void App::smpPadChanged() {
    if (!smpAutoInst) return;
    int inst = -1, style = 0;
    if (smpSet || track(smpTrack).isKit()) {   // pad vide d'un DrumSet : l'instrument attendu
        cat::classify(smpSet && !smpCurrent() ? DrumKit::standardName(smpPad) : smpCurrentName(), inst, style);
        if (inst == cat::instrumentCount() - 1) inst = -1;
    }
    if (inst == smpQ.inst) return;
    smpQ.inst = inst;
    if (smpCat && smpNear.empty()) { smpPage = 0; smpScan(); }
}

// Sons qui ressemblent au sample écouté, ou sinon à celui du pad.
void App::smpFindNear() {
    if (!catalog.running()) { say("Pas de catalogue ici"); return; }
    SamplePtr s = smpHeard;
    std::string path = smpHeard ? smpSel : "";
    if (!s) { s = smpCurrent(); if (s) path = s->path; }
    if (!s) { say("Touche d'abord un sample"); return; }
    if (!catalog.features(path, smpNearF)) smpNearF = cat::analyze(*s);
    smpNear = s->name; smpNearPath = path;
    smpAutoInst = false; smpQ.inst = -1;   // tous les instruments : les bonnes surprises aussi
    if (!smpCat) for (const SmpPlace& p : smpPlaces) if (p.root == CATALOG) { SmpPlace c = p; smpGoPlace(c); return; }
    smpPage = 0;
    smpScan();
}

void App::smpFilter(int k) {
    if (k <= 1) {   // liste avec le nombre de sons
        std::vector<int> inst, style;
        catalog.counts(inst, style);
        const std::vector<int>& n = k == 0 ? inst : style;
        std::vector<int> ids{-1};
        std::vector<std::string> names{k == 0 ? "Tous les instruments" : "Tous les styles"};
        for (int i = 0; i < (int)n.size(); i++) if (n[i]) { ids.push_back(i); names.push_back(std::string(k == 0 ? cat::instrumentName(i) : cat::styleName(i)) + "  (" + std::to_string(n[i]) + ")"); }
        askList(k == 0 ? "Instrument" : "Style", names, [this, ids, k](int i) {
            if (i < 0 || i >= (int)ids.size()) return;
            if (k == 0) { smpQ.inst = ids[i]; smpAutoInst = false; } else { smpQ.style = ids[i]; smpNear.clear(); }
            smpPage = 0;
            smpScan();
        });
        return;
    }
    smpNear.clear();
    if (k == 6) smpQ.sort = (smpQ.sort + 1) % cat::S_COUNT;
    else { int* v[4] = {&smpQ.loud, &smpQ.bright, &smpQ.len, &smpQ.punch}; *v[k - 2] = (*v[k - 2] + 1) % 4; }
    smpPage = 0;
    smpScan();
}

void App::smpHear(const std::string& path) {
    struct stat st;
    smpHeard.reset(); smpSel = path; smpInfo.clear();
    SamplePtr s;
    if (!smpSetOf(path).empty()) s = smpSetSound(path);
    else {
        if (stat(path.c_str(), &st) != 0) { say("Fichier introuvable (clé retirée ?)"); smpSel.clear(); return; }
        if (st.st_size > MAX_BYTES) { smpInfo = "Trop long pour un pad (plus de 40 Mo)"; return; }
        s = loadAudioFile(path);
    }
    if (!s || s->frames() == 0) { smpInfo = "Fichier illisible"; return; }
    smpHeard = s;
    char b[64];
    std::snprintf(b, sizeof b, "%.2f s · %d Hz", s->seconds(), (int)s->sr);
    smpInfo = b;
    std::replace(smpInfo.begin(), smpInfo.end(), '.', ',');
    eng.preview(s, 0, s->frames());
}

std::string App::importSample(const std::string& path) {
    if (!dataDir.empty() && path.rfind(dataDir + "/", 0) == 0) return path;   // déjà chez nous
    if (!smpSetOf(path).empty()) {   // son d'un DrumSet
        SamplePtr s = smpSetSound(path);
        return s ? importBytes(dset::wavBytes(*s), s->name, ".wav") : "";
    }
    std::string data, t = lib::title(path);
    if (!slurpFile(path, data) || data.empty()) return "";
    return importBytes(data, lib::cleanName(stem(path)), lower(t.substr(t.rfind('.'))));
}

std::string App::importBytes(const std::string& data, std::string name, const std::string& ext) {
    if (samplesDir.empty()) return "";
    std::string there;
    int inst = -1, style = 0;
    cat::classify(name, inst, style);
    std::string cat = inst >= 0 && inst < cat::instrumentCount() - 1 ? "/" + cat::folderFor(inst) : "";   // rangé tout seul par instrument
    if (name.empty()) name = "Sample";
    if (!lib::mkdirs(samplesDir + cat)) return "";
    std::string to;
    for (const std::string& dir : {samplesDir, samplesDir + cat})   // même nom : le même fichier est repris, un autre prend « 2 », « 3 »…
        for (int i = 1;; i++) {
            to = dir + "/" + name + (i > 1 ? " " + std::to_string(i) : "") + ext;
            if (!sampleTaken(to)) break;
            std::string at = lib::exists(to) ? to : movedSample(to);
            if (slurpFile(at, there) && there == data) return at;
        }
    std::string tmp = samplesDir + "/.import.tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return "";
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), to.c_str()) != 0) { std::remove(tmp.c_str()); return ""; }
    return to;
}

bool App::smpAssign() {
    if (!smpHeard) { say("Touche d'abord un sample"); return false; }
    if (smpSet) {   // le .zip contiendra le son : rien à copier
        dsPut(smpPad, smpHeard);
        smpInfo = "Posé sur le pad";
        smpPlayPad();
        return true;
    }
    std::string path = importSample(smpSel);
    if (path.empty()) { say("Copie impossible"); return false; }
    SamplePtr s = smpHeard;
    if (path != smpSel) {
        catalog.rescan();
        s = loadAudioFile(path);
        if (!s) { say("Copie impossible"); return false; }
    }
    auto* dk = dynamic_cast<DrumKit*>(track(smpTrack).inst.get());
    if (!dk) return false;
    putSample(smpTrack, smpPad, s);
    smpInfo = path != smpSel ? "Copié dans « Mes samples" + (lib::folderOf(path) == samplesDir ? std::string() : " ▸ " + lib::title(lib::folderOf(path))) + " » et posé" : "Posé sur le pad";
    smpPlayPad();
    return true;
}

void App::updateSamples() {
    if (view != V_SMP) {   // écran quitté : les clés sont refermées
        if (!smpSetName.empty()) { smpSetName.clear(); smpSetPads = dset::Pads(); }
        if (smpUsbUsed) { smpUsbUsed = false; smpHeard.reset(); if (usbClose) usbClose(); }
        return;
    }
    // Un pad tapé sur la MPC devient le pad à changer.
    if (!smpSet && selTrack == smpTrack && selSound[smpTrack] != smpPad) { smpPad = selSound[smpTrack]; smpInfo.clear(); smpPadChanged(); }
    if (time < smpCheck) return;
    smpScanPlaces();   // clé branchée ou retirée
    if (smpCat && smpRows.empty()) smpScan();   // l'analyse avance
    if (smpUsb.empty()) return;
    for (const SmpPlace& p : smpPlaces) if (p.usb == smpUsb) return;
    say("Clé USB retirée");
    if (usbClose) usbClose();
    smpUsbUsed = false; smpUsb.clear(); smpRoot.clear(); smpDir.clear(); smpRows.clear(); smpSel.clear(); smpHeard.reset();
    if (!smpPlaces.empty()) smpGoPlace(smpPlaces[0]);
}

void App::touchSamples(int x, int y) {
    if (!smpSet && smpProj != projectName) { view = V_SESSION; return; }   // un autre morceau s'est ouvert
    if (B_BACK.contains(x, y) && smpSet) { eng.stopPreview(); view = V_DSET; return; }
    if (B_BACK.contains(x, y)) { eng.stopPreview(); saveNow(); selTrack = smpTrack; view = V_INST; return; }
    for (int d : {-1, 1})
        if ((d < 0 ? B_PADPREV : B_PADNEXT).contains(x, y)) {
            int n = smpSet ? dset::PADS : DrumKit::PADS;
            smpPad = (smpPad + d + n) % n;
            if (smpSet) dsSel = smpPad;
            else { selTrack = smpTrack; selSound[smpTrack] = smpPad; padBank[smpTrack] = smpPad / DrumKit::BANK; }
            smpInfo.clear();
            smpPadChanged();
            smpPlayPad();
            return;
        }
    for (int i = 0; i < (int)smpPlaces.size() && i < MAX_PLACES; i++)
        if (placeBox(i).contains(x, y)) { SmpPlace p = smpPlaces[i]; smpGoPlace(p); return; }
    if (B_NEAR.contains(x, y)) { smpFindNear(); return; }
    if (smpCat) {
        for (int k = 0; k < NF; k++) if (filterBox(k).contains(x, y)) { smpFilter(k); return; }
        if (B_RESET.contains(x, y)) { smpQ = cat::Filter(); smpNear.clear(); smpAutoInst = false; smpPage = 0; smpScan(); return; }
        if (B_CFIND.contains(x, y)) {
            if (!smpQ.words.empty()) { smpQ.words.clear(); smpPage = 0; smpScan(); return; }
            askText("Chercher dans le catalogue", "", [this](const std::string& s) {
                smpQ.words = lib::cleanName(s); smpNear.clear(); smpPage = 0; smpScan();
            });
            return;
        }
    } else if (smpMine() && smpFind.empty() && B_TIDY.contains(x, y)) {
        tidyMenu();
        return;
    } else if (B_FIND.contains(x, y)) {
        if (!smpFind.empty()) { smpFind.clear(); smpPage = 0; smpScan(); return; }
        askText("Chercher un sample dans « " + (smpInSets() && smpDir == smpRoot ? "Mes DrumSets" : lib::title(smpDir)) + " »", "", [this](const std::string& s) {
            smpFind = lib::cleanName(s); smpPage = 0; smpScan();
            if (!smpFind.empty() && smpRows.empty()) say("Aucun sample avec « " + smpFind + " »");
        });
        return;
    }
    int pages = std::max(1, ((int)smpRows.size() + smpRowsN() - 1) / smpRowsN()), jump = std::max(5, pages / 20);
    if (B_FIRST.contains(x, y)) { smpPage = std::max(0, smpPage - jump); return; }
    if (B_PREV.contains(x, y)) { smpPage = std::max(0, smpPage - 1); return; }
    if (B_NEXT.contains(x, y)) { smpPage = std::min(pages - 1, smpPage + 1); return; }
    if (B_LAST.contains(x, y)) { smpPage = std::min(pages - 1, smpPage + jump); return; }
    if (B_PUT.contains(x, y)) { smpAssign(); return; }
    if (B_ORIGIN.contains(x, y)) {
        if (smpSet) {
            if (!smpCurrent()) { say("Ce pad est vide", 1.2f); return; }
            dsPut(smpPad, nullptr);
            smpInfo = "Pad vidé";
            return;
        }
        if (!smpCurrent()) { say("Ce pad a déjà son son d'origine"); return; }
        putSample(smpTrack, smpPad, nullptr);
        smpInfo = "Son d'origine remis";
        smpPlayPad();
        return;
    }
    if (B_UNDO.contains(x, y)) {
        if (smpSet) dsUndoStep(false); else undo();
        return;
    }
    if (B_REDO.contains(x, y)) { if (smpSet) dsUndoStep(true); else redo(); return; }
    if (x < LX || x >= LX + LW || y < listY(smpCat) || y >= listY(smpCat) + smpRowsN() * LH) return;
    int i = smpPage * smpRowsN() + (y - listY(smpCat)) / LH;
    if (i >= (int)smpRows.size()) return;
    SmpRow r = smpRows[i];
    if (r.kind == 0) { smpHear(r.path); return; }
    std::string from = smpDir;
    smpDir = r.path; smpPage = 0;
    smpScan();
    if (r.kind == 2)   // en remontant, on retrouve le dossier d'où l'on vient
        for (size_t k = 0; k < smpRows.size(); k++) if (smpRows[k].path == from) smpPage = (int)k / smpRowsN();
}

void App::drawSamples() {
    if (!smpSet && (smpProj != projectName || !track(smpTrack).isKit())) { view = V_SESSION; drawSession(); return; }
    std::string pad = std::string(1, char('A' + smpPad / DrumKit::BANK)) + std::to_string(smpPad % DrumKit::BANK + 1);
    smpButton(cv, B_BACK, "◀ Retour");
    cv.fill(172, 66, 8, 36, smpSet ? 0xED7D31 : track(smpTrack).color);
    cv.textFit({190, 66, 700, 38}, (smpSet ? "DrumSet, pad " : "Pad ") + pad + (smpSet ? std::string(" (") + DrumKit::standardName(smpPad) + ")" : "") + " : " + smpCurrentName(), 3, TEXT);
    smpButton(cv, B_PADPREV, "◀ Pad d'avant");
    smpButton(cv, B_PADNEXT, "Pad suivant ▶");
    for (int i = 0; i < (int)smpPlaces.size() && i < MAX_PLACES; i++) {
        const SmpPlace& p = smpPlaces[i];
        smpButton(cv, placeBox(i), p.name, !smpRoot.empty() && (p.usb.empty() ? smpUsb.empty() && p.root == smpRoot : p.usb == smpUsb));
    }
    if (smpCat) {
        for (int k = 0; k < NF; k++) {
            Box b = filterBox(k);
            const int v[4] = {smpQ.loud, smpQ.bright, smpQ.len, smpQ.punch};
            std::string val = k == 0 ? (smpQ.inst < 0 ? "Tous" : cat::instrumentName(smpQ.inst)) : k == 1 ? (smpQ.style < 0 ? "Tous" : cat::styleName(smpQ.style))
                            : k == 6 ? (smpNear.empty() ? SORTS[smpQ.sort] : "Proches") : F_VAL[k - 2][v[k - 2]];
            bool on = k == 0 ? smpQ.inst >= 0 : smpNear.empty() && (k == 1 ? smpQ.style >= 0 : k < 6 && v[k - 2] > 0);
            cv.focusable(b);
            cv.fill(b, on ? 0x5A4A18 : PANEL2); cv.frame(b, on ? GOLD : LINE);
            cv.text(b.x + 8, b.y + 6, F_NAME[k], 1, on ? GOLD : DIM);
            cv.textFit({b.x + 8, b.y + 18, b.w - 12, 30}, val, 2, smpNear.empty() || k == 0 || k == 6 ? TEXT : 0x5A5A5A);
        }
        int done, total;
        catalog.progress(done, total);
        std::string n = std::to_string(smpRows.size()) + (smpRows.size() == 1 ? " son" : " sons");
        std::string head = !smpNear.empty() ? "Sons proches de « " + smpNear + " »" : smpQ.words.empty() ? n : n + " avec « " + smpQ.words + " »";
        if (done < total) head += "  ·  analyse " + std::to_string(done) + " / " + std::to_string(total) + (catalog.working() ? "" : " (en pause)");
        else if (catalog.working() && !total) head = "Parcours des dossiers…";
        cv.textFit({LX, 172, 580, 42}, head, 2, smpNear.empty() ? DIM : GOLD);
        smpButton(cv, B_RESET, "Tout montrer");
        smpButton(cv, B_CFIND, smpQ.words.empty() ? "Chercher…" : "Effacer les mots", !smpQ.words.empty());
    }
    std::string where = smpDir == smpRoot ? "" : smpDir.substr(std::min(smpDir.size(), smpRoot.size() + 1));
    for (const SmpPlace& p : smpPlaces) if (p.usb.empty() ? smpUsb.empty() && p.root == smpRoot : p.usb == smpUsb) where = p.name + (where.empty() ? "" : " ▸ " + where);
    if (!smpFind.empty()) where = "« " + smpFind + " » : " + std::to_string(smpRows.size()) + (smpRows.size() >= MAX_FIND ? " premiers samples" : " samples") + " · " + where;
    if (!smpCat) {
        bool tidy = smpMine() && smpFind.empty();
        cv.textFit({LX, 120, tidy ? 590 : 760, 46}, where, 2, DIM);
        if (tidy) smpButton(cv, B_TIDY, "Ranger…");
        smpButton(cv, B_FIND, smpFind.empty() ? "Chercher…" : "Fin de recherche", !smpFind.empty());
    }
    for (int r = 0; r < smpRowsN(); r++) {
        int i = smpPage * smpRowsN() + r;
        if (i >= (int)smpRows.size()) break;
        const SmpRow& row = smpRows[i];
        Box b{LX, listY(smpCat) + r * LH, LW, LH - 5};
        bool sel = row.kind == 0 && row.path == smpSel;
        cv.focusable(b);
        cv.fill(b, sel ? GOLD : row.kind ? 0x1F2B36 : PANEL);
        cv.frame(b, sel ? GOLD : LINE);
        if (row.inCat) {   // nom, puis instrument, style, durée et barre de puissance
            uint32_t dim = sel ? 0x4A3A08 : DIM;
            cv.textFit({b.x + 14, b.y + 2, 470, b.h - 4}, row.name, 3, sel ? DARK : TEXT);
            std::string tag = cat::instrumentName(row.c.inst);
            if (row.c.style + 1 < cat::styleCount()) tag += std::string(" · ") + cat::styleName(row.c.style);
            cv.textFit({b.x + 498, b.y + 2, 260, b.h - 4}, tag, 2, dim);
            if (row.c.done) {
                char d[24]; std::snprintf(d, sizeof d, "%.1f s", std::max(0.1f, row.c.decay));
                for (char* q = d; *q; q++) if (*q == '.') *q = ',';
                cv.text(b.x + 770, b.y + 16, d, 2, dim);
                int w = 110;
                cv.fill(b.x + 848, b.y + 18, w, 12, sel ? 0xC8A020 : 0x111111);
                cv.fill(b.x + 848, b.y + 18, (int)(w * std::clamp((row.c.loud + 36.f) / 32.f, 0.03f, 1.f)), 12, sel ? DARK : 0xE8743B);
            }
            continue;
        }
        cv.textFit({b.x + 14, b.y + 2, b.w - 28, b.h - 4}, row.kind == 1 ? "▸ " + row.name : row.name, 3, sel ? DARK : row.kind ? BLUE : TEXT);
    }
    if (smpRows.empty() && smpCat) cv.text(LX + 20, listY(true) + 20, "Aucun son avec ces filtres.", 3, DIM);
    else if (smpRows.empty()) cv.text(LX + 20, LY + 20, smpFind.empty() ? smpInSets() ? "Ce DrumSet est vide." : "Aucun sample ici (WAV ou FLAC)." : "Rien trouvé.", 3, DIM);
    int pages = std::max(1, ((int)smpRows.size() + smpRowsN() - 1) / smpRowsN());
    smpButton(cv, B_FIRST, "◀◀", false, smpPage > 0);
    smpButton(cv, B_PREV, "◀", false, smpPage > 0);
    cv.textCentered({486, 656, 154, 60}, std::to_string(smpPage + 1) + " / " + std::to_string(pages), 2, DIM);
    smpButton(cv, B_NEXT, "▶", false, smpPage + 1 < pages);
    smpButton(cv, B_LAST, "▶▶", false, smpPage + 1 < pages);
    smpButton(cv, B_PUT, "Mettre sur le pad " + pad, smpHeard != nullptr, smpHeard != nullptr);
    smpButton(cv, B_ORIGIN, !smpSet && smpKit() && smpKit()->originOf(smpPad) >= 0 ? "Son d'origine" : "Vider le pad", false, smpCurrent() != nullptr);
    smpButton(cv, B_UNDO, "Annuler", false, smpSet ? !dsUndo.empty() : !undoStack.empty());
    smpButton(cv, B_REDO, "Rétablir", false, smpSet ? !dsRedo.empty() : !redoStack.empty());
    std::string info = smpSel.empty() ? "Touche un sample pour l'écouter. Un pad tapé sur la MPC devient le pad à changer."
                                      : (smpHeard && !smpSetOf(smpSel).empty() ? smpHeard->name : soundTitle(smpSel)) + (smpInfo.empty() ? "" : "  ·  " + smpInfo);
    smpButton(cv, B_NEAR, "Sons proches", false, catalog.running() && (smpHeard || smpCurrent()));
    cv.textFit({LX, 728, 725, 50}, info, 2, smpSel.empty() ? DIM : TEXT);
}

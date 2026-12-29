// Morceaux JossLink sur la MPC (voir joss.h) : projets créés pour les morceaux reçus, batterie
// relue quand AblejossLink a changé le fichier, fichier réécrit quand la MPC change la batterie.
#include "app.h"
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include "joss.h"

namespace {
bool slurp(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream s; s << f.rdbuf();
    out = s.str();
    return true;
}
bool statOf(const std::string& path, long long& t, long long& size) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return false;
    t = (long long)st.st_mtime; size = (long long)st.st_size;
    return true;
}
// Ce que contient un morceau : notes de tous les clips, blocs d'arrangement.
struct Stats { int notes = 0, arr = 0; };
Stats statsOf(const Song& s) {
    Stats st;
    for (const Track& t : s.tracks) for (const Clip& c : t.clips) if (c.exists) st.notes += (int)c.notes.size();
    st.arr = (int)s.arrangement.size();
    return st;
}
Stats statsOf(const Json& j, const std::string& sons) {
    Song s;
    makeDemoSong(s);
    for (Track& tr : s.tracks) for (Clip& c : tr.clips) c = Clip();
    s.arrangement.clear();
    std::vector<SampleRef> refs;
    if (!joss::toSong(j, s, sons, refs)) return Stats{-1, -1};
    return statsOf(s);
}
// Grosse perte : l'arrangement disparaît, ou plus de la moitié des notes (sur un morceau qui en avait).
std::string loss(const Stats& before, const Stats& after) {
    if (after.notes < 0) return std::string();
    if (before.arr > 0 && after.arr == 0) return "l'arrangement (" + std::to_string(before.arr) + " blocs) disparaît";
    if (before.notes >= 20 && after.notes * 2 < before.notes)
        return std::to_string(before.notes) + " notes → " + std::to_string(after.notes);
    return std::string();
}
}  // namespace

// Copie d'un fichier dans <données>/Sauvegardes, avec la date : « 03_Utopie 2026-12-20 18h41.json ».
void App::backupFile(const std::string& path, const std::string& tag) {
    std::string text;
    if (dataDir.empty() || !slurp(path, text)) return;
    std::string dir = dataDir + "/Sauvegardes";
    lib::mkdirs(dir);
    char when[32];
    std::time_t now = std::time(nullptr);
    std::strftime(when, sizeof when, "%Y-%m-%d %Hh%M", std::localtime(&now));
    size_t a = path.find_last_of('/'), b = path.find_last_of('.');
    std::string base = path.substr(a == std::string::npos ? 0 : a + 1), ext;
    if (b != std::string::npos && (a == std::string::npos || b > a)) { ext = path.substr(b); base = base.substr(0, base.size() - ext.size()); }
    std::string dest = dir + "/" + base + " " + when + (tag.empty() ? "" : " " + tag) + ext;
    std::string there;
    for (int i = 2; slurp(dest, there); i++)   // déjà une copie cette minute : elle reste
        dest = dir + "/" + base + " " + when + (tag.empty() ? "" : " " + tag) + " " + std::to_string(i) + ext;
    if (!writeProjectText(text, dest)) std::fprintf(stderr, "sauvegarde impossible : %s\n", dest.c_str());
    else std::fprintf(stderr, "sauvegarde : %s\n", dest.c_str());
}

bool App::jossScan() {
    std::string root = jossDir();
    bool changed = false;
    if (root.empty() || !lib::exists(root + "/Morceaux")) return false;
    std::vector<std::string> titles;
    for (const std::string& rel : lib::listAll(root + "/Morceaux", ".json")) titles.push_back(lib::title(rel));
    setSongTitles(titles);
    // Un projet pour chaque morceau qui n'en a pas encore (les projets existants ne sont pas touchés ici).
    for (const std::string& rel : lib::listAll(root + "/Morceaux", ".json")) {
        std::string name = "JossLink/" + rel;
        if (lib::exists(projectPath(name))) continue;
        std::string text;
        Json j;
        if (!slurp(root + "/Morceaux/" + rel + ".json", text) || !Json::parse(text, j)) {
            std::fprintf(stderr, "JossLink : morceau illisible %s\n", rel.c_str());
            continue;
        }
        Song s;
        makeDemoSong(s);
        for (Track& tr : s.tracks) for (Clip& c : tr.clips) c = Clip();
        s.arrangement.clear();
        std::vector<SampleRef> refs;
        if (!joss::toSong(j, s, root + "/Sons", refs)) continue;
        // Les samples ne sont lus qu'à l'ouverture du projet : ici, seul leur chemin compte.
        if (auto* dk = dynamic_cast<DrumKit*>(s.tracks[0].inst.get()))
            for (const SampleRef& r : refs)
                if (!r.path.empty()) { auto smp = std::make_shared<Sample>(); smp->path = r.path; smp->name = soundTitle(r.path); dk->setSample(r.sound, smp); }
        s.joss = "Morceaux/" + rel + ".json";
        s.jossHash = joss::hash(text);
        lib::mkdirs(lib::folderOf(projectPath(name)));
        if (!saveProject(s, projectPath(name))) std::fprintf(stderr, "JossLink : impossible de créer %s\n", name.c_str());
        else changed = true;
    }
    // Anciennes setlists rangées dans Setlists/JossLink (invisibles : l'écran Setlists ne montre pas les dossiers).
    if (lib::exists(setlistsDir + "/JossLink")) {
        for (const lib::Entry& e : lib::list(setlistsDir + "/JossLink", ".setlist"))
            if (!e.folder) lib::removeFile(setlistsDir + "/JossLink/" + e.name + ".setlist");
        lib::removeDir(setlistsDir + "/JossLink");
    }
    // Setlists du téléphone → setlists de la MPC (même nom), refaites quand le fichier change.
    // Une setlist faite sur la MPC qui porte déjà ce nom est gardée : celle de JossLink prend « (JossLink) ».
    for (const std::string& rel : lib::listAll(root + "/Setlists", ".json")) {
        std::string src = root + "/Setlists/" + rel + ".json";
        std::string name = lib::title(rel), dst = setlistsDir + "/" + name + ".setlist";
        lib::Setlist mine;
        if (lib::loadSetlist(mine, dst)) {
            bool ours = !mine.songs.empty();
            for (const std::string& sg : mine.songs) ours = ours && sg.rfind("JossLink/", 0) == 0;
            if (!ours) dst = setlistsDir + "/" + name + " (JossLink).setlist";
        }
        long long ts, ss, td, sd;
        if (!statOf(src, ts, ss)) continue;
        if (statOf(dst, td, sd) && td >= ts) continue;
        std::string text;
        Json j;
        if (!slurp(src, text) || !Json::parse(text, j)) continue;
        lib::Setlist sl;
        sl.name = j.s("name", lib::title(rel));
        if (const Json* c = j.get("chain")) sl.chain = c->type == Json::BOOL ? c->b : c->num != 0;
        if (const Json* songs = j.get("songs"))
            for (const Json& x : songs->arr) if (x.type == Json::STR) sl.songs.push_back("JossLink/" + x.str);
        lib::mkdirs(lib::folderOf(dst));
        changed = lib::saveSetlist(sl, dst) || changed;
    }
    return changed;
}

void App::loadPadSamples(const std::vector<SampleRef>& refs) {
    for (const SampleRef& r : refs) {
        SamplePtr s = r.path.empty() ? nullptr : loadAudioFile(r.path);
        if (!r.path.empty() && !s) std::fprintf(stderr, "JossLink : sample introuvable %s\n", r.path.c_str());
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[r.track].inst.get())) dk->setSample(r.sound, s);
    }
}

static const std::string JOSS_PREFIX = "JossLink/";

// Lit la batterie d'un autre morceau (rel vide : les sons d'origine). Le morceau ouvert n'est pas touché.
bool App::readKit(const std::string& rel, KitSource& out) {
    out = KitSource();
    out.rel = rel;
    out.song.reset(new Song());
    Song& src = *out.song;
    makeDemoSong(src);
    std::vector<SampleRef> refs;
    if (!rel.empty()) {
        std::string g = groupOf(rel);
        if (!g.empty()) {   // sa batterie est celle du groupe
            grp::Kit k;
            std::string dir = groupsDir + "/" + g;
            if (!grp::loadSong(src, dir, rel.substr(g.size() + 2), nullptr) || !grp::loadKit(k, dir)) { say("Morceau illisible"); return false; }
            out.smp = grp::loadKitSamples(k, dir, &out.missing);
            if (auto* dk = dynamic_cast<DrumKit*>(src.tracks[0].inst.get())) grp::applyKit(k, out.smp, *dk);
            return out.kit() != nullptr;
        }
        if (!loadProject(src, projectPath(rel), &refs)) { say("Morceau illisible"); return false; }
        // Morceau JossLink pas encore ouvert sur la MPC, ou changé depuis : ses sons sont lus dans son fichier.
        std::string text;
        Json j;
        bool any = false;
        for (const SampleRef& r : refs) any = any || r.track == 0;
        if (!src.joss.empty() && src.joss == "Morceaux/" + rel.substr(std::min(rel.size(), JOSS_PREFIX.size())) + ".json" && slurp(jossDir() + "/" + src.joss, text)
            && (!any || joss::hash(text) != src.jossHash || src.jossRows < joss::ROWS || !src.jossBanks) && Json::parse(text, j)) {
            std::vector<SampleRef> fresh;
            if (joss::toSong(j, src, jossDir() + "/Sons", fresh)) refs = fresh;
        }
    }
    if (!out.kit()) return false;
    out.smp.assign(DrumKit::PADS, nullptr);
    for (const SampleRef& r : refs) {
        if (r.track != 0 || r.path.empty() || r.sound < 0 || r.sound >= DrumKit::PADS) continue;
        out.smp[r.sound] = loadAudioFile(r.path);
        if (!out.smp[r.sound]) { out.missing++; std::fprintf(stderr, "batterie : sample introuvable %s\n", r.path.c_str()); }
    }
    return true;
}

void App::loadAudioTrack() {
    std::vector<std::string> paths;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        for (const Song::AudioClip& c : eng.song.audio) paths.push_back(c.path);
    }
    // Le même fichier n'est lu qu'une fois ; lecture hors du verrou (un morceau entier prend un moment).
    std::vector<SamplePtr> loaded;
    for (size_t i = 0; i < paths.size(); i++) {
        SamplePtr s;
        for (size_t k = 0; k < i && !s; k++) if (paths[k] == paths[i]) s = loaded[k];
        if (!s) s = loadAudioFile(paths[i]);
        if (!s) std::fprintf(stderr, "piste audio : fichier introuvable %s\n", paths[i].c_str());
        loaded.push_back(s);
    }
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    for (size_t i = 0; i < eng.song.audio.size() && i < loaded.size(); i++)
        if (eng.song.audio[i].path == paths[i]) eng.song.audio[i].s = loaded[i];
}

// ---------------------------------------------------------------- setlist : pads et niveaux communs


void App::setlistLayout() {
    slPads = false;
    slLevelsFor.clear();
    for (int& r : slRow) r = -1;
    for (int& l : slLevel) l = 1000;
    if (!slActive || jossDir().empty()) return;
    std::vector<Json> docs;
    docs.reserve(slLive.songs.size());
    for (const std::string& rel : slLive.songs) {
        if (rel.rfind(JOSS_PREFIX, 0) != 0) continue;
        std::string text;
        Json j;
        if (slurp(jossDir() + "/Morceaux/" + rel.substr(JOSS_PREFIX.size()) + ".json", text) && Json::parse(text, j)) docs.push_back(std::move(j));
    }
    if (docs.empty()) return;
    std::vector<const Json*> ptrs;
    for (const Json& j : docs) ptrs.push_back(&j);
    joss::padLayout(ptrs, slRow);
    slPads = true;
    slSet.clear();
    for (const Json& j : docs) if (slSet.empty()) slSet = joss::drumSetOf(j);
    // Niveaux communs : ceux déjà choisis pour cette setlist, sinon ceux du premier morceau qui joue la ligne
    // (avec un DrumSet : d'abord un morceau qui l'a déjà).
    std::string setWas;
    if (!slSet.empty()) std::stable_partition(docs.begin(), docs.end(), [&](const Json& j) { return joss::drumSetOf(j) == slSet; });
    std::ifstream f(setlistsDir + "/" + slLive.name + ".niveaux");
    for (std::string line; std::getline(f, line);) {
        int r, db;
        if (line.rfind("set ", 0) == 0) setWas = line.substr(4);
        if (!line.empty() && line[0] != '#' && std::sscanf(line.c_str(), "%d %d", &r, &db) == 2 && r >= 0 && r < 32) slLevel[r] = db;
    }
    bool added = false;
    if (!slSet.empty() && slSet != setWas) {   // nouveau DrumSet : ces volumes étaient ceux des anciens sons
        for (int& l : slLevel) l = 1000;
        added = true;
    }
    for (int p = 0; p < JOSS_PADS; p++) {
        int r = slRow[p];
        if (r < 0 || slLevel[r] != 1000) continue;
        for (const Json& j : docs) {
            const Json* seqs = j.get("sequences");
            const Json* lv = seqs && seqs->isArr() && !seqs->arr.empty() ? seqs->arr[0].get("levelsDb") : nullptr;
            bool plays = false;
            if (seqs) for (const Json& sq : seqs->arr) if (const Json* st = sq.get("steps")) if (r < (int)st->arr.size() && st->arr[r].str.find('x') != std::string::npos) plays = true;
            if (!plays) continue;
            slLevel[r] = lv && r < (int)lv->arr.size() ? (int)std::lround(lv->arr[r].num) : 0;
            break;
        }
        if (slLevel[r] == 1000) slLevel[r] = 0;
        added = true;
    }
    if (added) saveSetlistLevels();
}

void App::saveSetlistLevels() {
    if (!slActive || setlistsDir.empty()) return;
    std::string out = "# niveaux communs (dB) de la setlist : ligne JossLink, niveau\n";
    if (!slSet.empty()) out += "set " + slSet + "\n";
    for (int r = 0; r < 32; r++) if (slLevel[r] != 1000) out += std::to_string(r) + " " + std::to_string(slLevel[r]) + "\n";
    writeProjectText(out, setlistsDir + "/" + slLive.name + ".niveaux");
}

bool App::inSetlistPads() const {
    if (!slActive || !slPads || eng.song.joss.empty()) return false;
    return std::find(slLive.songs.begin(), slLive.songs.end(), projectName) != slLive.songs.end();
}

void App::applySetlistLevels() {
    if (!inSetlistPads()) { slLevelsFor.clear(); return; }
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    if (auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get()))
        for (int p = 0; p < JOSS_PADS; p++) {
            int r = eng.song.jossRow[p];
            if (r >= 0 && r < 32 && slLevel[r] != 1000) dk->levelDb[p] = slLevel[r];
        }
    slLevelsFor = projectName;
}

void App::syncSetlistLevels() {
    if (slLevelsFor.empty() || slLevelsFor != projectName || !inSetlistPads()) return;
    bool changed = false;
    bool rows[32] = {};
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get());
        if (!dk) return;
        for (int p = 0; p < JOSS_PADS; p++) {
            int r = eng.song.jossRow[p];
            if (r < 0 || r >= 32 || dk->levelDb[p] == slLevel[r]) continue;
            slLevel[r] = dk->levelDb[p];
            rows[r] = changed = true;
        }
    }
    if (!changed) return;
    saveSetlistLevels();
    // Les autres morceaux JossLink de la setlist prennent ce niveau tout de suite (le téléphone aussi, à la
    // synchro) ; le morceau ouvert suit par son enregistrement habituel. Seuls les niveaux changent.
    for (const std::string& rel : slLive.songs) {
        if (rel == projectName || rel.rfind(JOSS_PREFIX, 0) != 0) continue;
        std::string path = jossDir() + "/Morceaux/" + rel.substr(JOSS_PREFIX.size()) + ".json", text;
        Json j;
        if (!slurp(path, text) || !Json::parse(text, j)) continue;
        Json* seqs = j.get("sequences");
        if (!seqs || !seqs->isArr()) continue;
        bool any = false;
        for (Json& sq : seqs->arr) {
            Json* lv = sq.get("levelsDb");
            if (!lv || !lv->isArr()) continue;
            for (int r = 0; r < 32 && r < (int)lv->arr.size(); r++)
                if (rows[r] && (int)std::lround(lv->arr[r].num) != slLevel[r]) { lv->arr[r] = Json::number(slLevel[r]); any = true; }
        }
        if (!any) continue;
        std::string out = j.dump();
        if (!text.empty() && text.back() == '\n') out += "\n";
        writeProjectText(out, path);
    }
}

void App::jossPull(bool force) {
    std::string link;
    uint64_t known;
    int fixed[JOSS_PADS];
    bool useFixed = inSetlistPads();
    if (useFixed) for (int p = 0; p < JOSS_PADS; p++) fixed[p] = slRow[p];
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        link = eng.song.joss; known = eng.song.jossHash;
        // pads pas encore ceux de la setlist : relu une fois avec eux
        if (useFixed) for (int p = 0; p < JOSS_PADS; p++) if (fixed[p] >= 0 && eng.song.jossRow[p] != fixed[p]) { known = 0; force = true; }
        if (eng.song.jossRows < joss::ROWS || !eng.song.jossBanks) { known = 0; force = true; }   // projet d'avant les kits de 32 : relu une fois
    }
    if (link.empty() || jossDir().empty()) return;
    std::string path = jossDir() + "/" + link;
    long long t, size;
    if (!statOf(path, t, size)) return;   // fichier retiré : le projet reste tel quel
    if (!force && t == jossSeenTime && size == jossSeenSize) return;
    jossSeenTime = t; jossSeenSize = size;
    std::string text;
    Json j;
    if (!slurp(path, text)) return;
    uint64_t h = joss::hash(text);
    if (h == known) {
        bool read;
        { std::lock_guard<std::recursive_mutex> lk(eng.mtx); read = eng.song.jossFollow; }
        if (!read && Json::parse(text, j)) {   // projet d'avant les enchaînements : ceux du téléphone, lus une fois
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            joss::readFollow(j, eng.song);
        }
        return;
    }
    if (!Json::parse(text, j)) { std::fprintf(stderr, "JossLink : %s illisible\n", path.c_str()); return; }
    // Protection : un fichier reçu qui viderait le morceau n'est pas pris sans demander.
    Stats before;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        before = statsOf(eng.song);
    }
    std::string why = loss(before, statsOf(j, jossDir() + "/Sons"));
    if (!why.empty() && !jossAccept) {
        {   // vu : on ne redemande pas ; « Garder » laisse la version de la MPC, qui réécrira le fichier
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            eng.song.jossHash = h;
        }
        std::fprintf(stderr, "JossLink : %s reçu, %s : on demande\n", link.c_str(), why.c_str());
        std::string proj = projectName;
        askConfirm("Le morceau reçu de JossLink est presque vide :\n" + why + ".\nGarder celui de la MPC, ou le remplacer ?",
                   "Remplacer", [this, proj]() {
            if (proj != projectName) return;
            backupFile(projectPath(projectName), "avant remplacement");
            jossAccept = true;
            {
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                eng.song.jossHash = 0;
            }
            jossPull(true);
            jossAccept = false;
        });
        dlg.no = "Garder";
        return;
    }
    if (!why.empty()) std::fprintf(stderr, "JossLink : %s remplacé (%s)\n", link.c_str(), why.c_str());
    // Nouveau DrumSet : les samples et réglages mis à la main sur les anciens sons ne vont pas aux nouveaux.
    std::string set = joss::drumSetOf(j), was;
    { std::lock_guard<std::recursive_mutex> lk(eng.mtx); was = eng.song.jossSet; }
    bool newSet = !set.empty() && set != was;
    if (newSet) {
        std::fprintf(stderr, "JossLink : %s, DrumSet « %s »\n", link.c_str(), set.c_str());
        backupFile(projectPath(projectName), "avant DrumSet");
        undoReady = false;   // historique neuf : les états d'avant ont les notes sur les anciens pads
        if (useFixed && slSet != set) { setlistLayout(); for (int p = 0; p < JOSS_PADS; p++) fixed[p] = slRow[p]; }
    }
    std::vector<SampleRef> refs;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (!joss::toSong(j, eng.song, jossDir() + "/Sons", refs, useFixed ? fixed : nullptr)) return;
        if (newSet) {
            eng.song.jossOwn.clear();
            if (auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get()))
                for (int p = 0; p < JOSS_PADS; p++) {
                    if (eng.song.jossRow[p] < 0) continue;
                    for (float& v : dk->soundParam[p]) v = 0.5f;
                    dk->soundSat[p] = 0.f;
                }
        }
        for (SampleRef& r : refs) {   // samples choisis sur la MPC : gardés
            auto w = eng.song.jossOwn.find(eng.song.ownKey(r.sound));
            if (w != eng.song.jossOwn.end()) r.path = w->second;
        }
        eng.song.jossHash = h;
        selScene = std::min(selScene, eng.song.scenes - 1);
    }
    loadPadSamples(refs);
    loadAudioTrack();
    if (useFixed) {
        if (force) applySetlistLevels();
        else {   // changé ailleurs (AblejossLink) : ses niveaux deviennent ceux de la setlist
            slLevelsFor = projectName;
            syncSetlistLevels();
        }
    }
    if (!force) say("Batterie mise à jour (JossLink)");
}

bool App::jossMelody(int scene) const {
    std::string text;
    Json j;
    return !eng.song.joss.empty() && !jossDir().empty() && slurp(jossDir() + "/" + eng.song.joss, text)
        && Json::parse(text, j) && joss::hasMelody(j, scene);
}

void App::jossPush() {
    std::string link;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        link = eng.song.joss;
    }
    if (link.empty() || jossDir().empty()) return;
    std::string path = jossDir() + "/" + link, text;
    Json j;
    if (!slurp(path, text) || !Json::parse(text, j)) return;
    std::string out;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        // Le fichier a changé ailleurs depuis la dernière lecture : il passe d'abord (jamais écrasé).
        if (joss::hash(text) != eng.song.jossHash) out.clear();
        else out = joss::fromSong(j, eng.song);
    }
    if (out.empty()) { jossPull(true); return; }
    if (!text.empty() && text.back() == '\n') out += "\n";
    if (out == text) return;
    {   // grosse perte écrite par la MPC : l'ancien fichier est gardé dans Sauvegardes
        Json nj;
        std::string why;
        if (!Json::parse(out, nj)) return;
        if (joss::melodyMoved(j, nj)) backupFile(path, "avant grille");
        why = loss(statsOf(j, jossDir() + "/Sons"), statsOf(nj, jossDir() + "/Sons"));
        if (!why.empty()) { std::fprintf(stderr, "JossLink : %s, %s\n", link.c_str(), why.c_str()); backupFile(path, "avant MPC"); }
    }
    if (!writeProjectText(out, path)) { std::fprintf(stderr, "JossLink : impossible d'écrire %s\n", path.c_str()); return; }
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        eng.song.jossHash = joss::hash(out);
    }
    long long t, size;
    if (statOf(path, t, size)) { jossSeenTime = t; jossSeenSize = size; }
}

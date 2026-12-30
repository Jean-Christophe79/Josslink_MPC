// Groupes (group.h) : <données>/Groupes/<nom>, une batterie pour tous les morceaux du répertoire.
// Un morceau du groupe s'appelle « @Tests/Utopie », une setlist « @Tests/Concert mars » ; les autres (anciens
// morceaux) gardent leur nom d'avant.
// Volumes et réglages d'un pad : communs, enregistrés tout de suite dans la batterie du groupe. Un SON changé
// alors que d'autres morceaux le jouent : on demande (seulement ce morceau, tout le groupe, annuler).
#include "app.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include "drumset.h"
#include "project.h"

namespace {
bool slurp(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream s; s << f.rdbuf();
    out = s.str();
    return true;
}
bool sameSound(const SamplePtr& a, const SamplePtr& b) {
    return a == b || (a && b && !a->path.empty() && a->path == b->path && a->frames() == b->frames());
}
std::string padName(int p) { return std::string(1, char('A' + p / DrumKit::BANK)) + std::to_string(p % DrumKit::BANK + 1); }
std::string plural(int n, const std::string& w) { return std::to_string(n) + " " + w + (n > 1 ? "s" : ""); }
}  // namespace

// ---------------------------------------------------------------- noms et chemins

std::string App::groupOf(const std::string& rel) {
    size_t i = rel.find('/');
    return rel.empty() || rel[0] != '@' || i == std::string::npos ? "" : rel.substr(1, i - 1);
}

std::string App::projectPath(const std::string& rel) const {
    std::string g = groupOf(rel);
    return g.empty() ? projectsDir + "/" + rel + ".mpcseq" : groupsDir + "/" + g + "/Morceaux/" + rel.substr(g.size() + 2) + ".mpcseq";
}

std::string App::setPath(const std::string& key) const {
    std::string g = groupOf(key);
    return g.empty() ? setlistsDir + "/" + key : groupsDir + "/" + g + "/Setlists/" + key.substr(g.size() + 2);
}

// Dans le fichier, les morceaux d'un groupe sont notés sans son nom : le répertoire peut être renommé.
bool App::loadSet(lib::Setlist& s, const std::string& key) const {
    lib::Setlist r;
    if (!lib::loadSetlist(r, setPath(key) + ".setlist")) return false;
    r.name = key;
    std::string g = groupOf(key);
    if (!g.empty()) for (std::string& x : r.songs) x = "@" + g + "/" + x;
    s = r;
    return true;
}

bool App::saveSet(const lib::Setlist& s) const {
    lib::Setlist r = s;
    std::string pre = "@" + groupOf(s.name) + "/";
    if (pre != "@/") for (std::string& x : r.songs) if (x.rfind(pre, 0) == 0) x = x.substr(pre.size());
    return lib::saveSetlist(r, setPath(s.name) + ".setlist");
}

std::vector<std::string> App::setsIn(const std::string& group) const {
    std::vector<std::string> out;
    std::string pre = group.empty() ? "" : "@" + group + "/";
    for (const lib::Entry& e : lib::list(group.empty() ? setlistsDir : groupsDir + "/" + group + "/Setlists", ".setlist")) if (!e.folder) out.push_back(pre + e.name);
    return out;
}

std::vector<std::string> App::allSets() const {
    std::vector<std::string> out = setsIn("");
    for (const std::string& g : grp::list(groupsDir)) for (const std::string& s : setsIn(g)) out.push_back(s);
    return out;
}

std::vector<std::string> App::songsIn(const std::string& group) const {
    if (group.empty()) return lib::listAll(projectsDir, ".mpcseq");
    std::vector<std::string> out = lib::listAll(groupsDir + "/" + group + "/Morceaux", ".mpcseq");
    for (std::string& s : out) s = "@" + group + "/" + s;
    return out;
}

// ---------------------------------------------------------------- la batterie du morceau ouvert

// Le morceau ouvert vient de changer : sa batterie est celle de son groupe.
void App::grpAttach() {
    std::string g = groupOf(projectName), text;
    std::fill(grpFree, grpFree + grp::PADS, -1.f);
    if (g.empty()) { grpOpen.clear(); grpSmp.clear(); grpText.clear(); return; }
    std::string dir = groupsDir + "/" + g;
    bool same = grpOk && g == grpOpen && slurp(dir + "/DrumSet.txt", text) && text == grpText;   // même groupe : déjà en mémoire
    grpOpen = g;
    if (!same) {
        grp::Kit k;
        grpOk = slurp(dir + "/DrumSet.txt", text) && grp::loadKit(k, dir);
        if (!grpOk) { say("DrumSet du groupe illisible : rien n'y sera enregistré", 4.f); return; }
        int missing = 0;
        grpKit = k; grpText = text;
        grpSmp = grp::loadKitSamples(k, dir, &missing);
        if (missing) say(plural(missing, "son") + " introuvable" + (missing > 1 ? "s" : "") + " dans le DrumSet", 3.f);
    }
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    if (auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get())) grp::applyKit(grpKit, grpSmp, *dk);
}

// Le DrumSet a changé sur la carte (AblejossLink) : il passe avant ce qu'on a en mémoire.
bool App::grpReload() {
    std::string text;
    if (grpOpen.empty() || !grpOk || !slurp(groupsDir + "/" + grpOpen + "/DrumSet.txt", text) || text == grpText) return false;
    grpAttach();
    undoReady = false;
    return true;
}

bool App::grpPadChanged(const DrumKit& dk, int p) const {
    return !sameSound(dk.sample(p), p < (int)grpSmp.size() ? grpSmp[p] : nullptr) || dk.originOf(p) != grpKit.pad[p].origin;
}

// Volumes et réglages → batterie du groupe. Un pad dont le son attend une réponse n'est pas pris.
void App::grpSave() {
    if (grpOpen.empty() || !grpOk || grpReload()) return;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get());
        if (!dk) return;
        for (int p = 0; p < grp::PADS; p++) {
            if (grpPadChanged(*dk, p)) continue;
            grp::Pad& k = grpKit.pad[p];
            k.level = dk->levelDb[p]; k.sat = dk->soundSat[p];
            for (int j = 0; j < DrumKit::SOUND_PARAMS; j++) k.par[j] = dk->soundParam[p][j];
        }
    }
    std::string dir = groupsDir + "/" + grpOpen, text = grp::kitText(grpKit);
    if (text == grpText) return;
    if (writeProjectText(text, dir + "/DrumSet.txt")) grpText = text;
    else std::fprintf(stderr, "groupe : impossible d'enregistrer %s/DrumSet.txt\n", dir.c_str());
}

// Le son d'un pad entre dans la batterie du groupe : son fichier est copié dans Sons/ s'il n'y est pas.
bool App::grpAccept(int p) {
    std::string dir = groupsDir + "/" + grpOpen;
    auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get());
    if (!dk) return false;
    SamplePtr s = dk->sample(p);   // seul cet écran change les pads : le verrou ne sert que pour poser (la musique continue pendant la copie)
    grp::Pad k;
    k.origin = dk->originOf(p);
    k.level = dk->levelDb[p]; k.sat = dk->soundSat[p];
    for (int j = 0; j < DrumKit::SOUND_PARAMS; j++) k.par[j] = dk->soundParam[p][j];
    if (s) {
        if (s->path.rfind(dir + "/Sons/", 0) != 0) {
            std::string bytes, file;
            size_t dot = s->path.rfind('.');
            std::string ext = dot == std::string::npos ? ".wav" : s->path.substr(dot);
            if (s->path.empty() || !slurp(s->path, bytes) || bytes.empty()) { bytes = dset::wavBytes(*s); ext = ".wav"; }
            file = grp::addSound(dir, s->name, ext, bytes);
            if (file.empty()) return false;
            auto mine = std::make_shared<Sample>(*s);   // l'autre reste celui de « Mes samples »
            mine->path = dir + "/Sons/" + file;
            { std::lock_guard<std::recursive_mutex> lk(eng.mtx); dk->setSample(p, mine); }
            s = mine;
        }
        k.file = s->path.substr(dir.size() + 6);
        k.name = lib::cleanName(s->name);
    } else k.name = DrumKit::originName(k.origin);
    grpKit.pad[p] = k;
    grpSmp.resize(grp::PADS);
    grpSmp[p] = s;
    return true;
}

// Ce pad retrouve le son du groupe.
void App::grpRestore(int p) {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get());
    if (!dk) return;
    const grp::Pad& k = grpKit.pad[p];
    dk->setSample(p, grpSmp[p]);
    if (dk->originOf(p) != k.origin) dk->setOrigin(p, k.origin);
    dk->levelDb[p] = k.level; dk->soundSat[p] = k.sat;
    for (int j = 0; j < DrumKit::SOUND_PARAMS; j++) dk->soundParam[p][j] = k.par[j];
}

// Un pad libre pour le nouveau son de chacun de ces pads, à sa place classique si possible ; moins : il n'y a plus la place.
std::vector<int> App::grpSpare(const std::vector<int>& pads, const int others[grp::PADS]) const {
    bool taken[grp::PADS];
    std::vector<int> to;
    auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get());
    for (int p = 0; p < grp::PADS; p++) taken[p] = others[p] > 0 || (dk && dk->sample(p));
    for (const Clip& c : eng.song.tracks[0].clips) if (c.exists) for (const Note& n : c.notes) if (n.pitch >= 0 && n.pitch < grp::PADS) taken[n.pitch] = true;
    for (int p : pads) {
        std::string name = dk ? dk->soundName(p) : "";
        if (grp::places(name).empty()) name = grpKit.pad[p].name;        // « Prise 3 » à la place d'une snare : une snare
        if (grp::places(name).empty()) name = DrumKit::standardName(p);
        int q = grp::padFor(grpKit, taken, name);
        if (q < 0) break;
        taken[q] = true;
        to.push_back(q);
    }
    return to;
}

// Seulement pour ce morceau : les sons changés vont sur des pads libres, les notes du morceau suivent.
bool App::grpAside(const std::vector<int>& pads, const int others[grp::PADS]) {
    auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get());
    std::vector<int> to = grpSpare(pads, others);
    if (!dk || to.size() < pads.size()) return false;
    for (size_t i = 0; i < pads.size(); i++) {
        int p = pads[i], q = to[i];
        {
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            dk->setSample(q, dk->sample(p));
            dk->setOrigin(q, dk->sample(p) ? -1 : dk->originOf(p));
            dk->levelDb[q] = dk->levelDb[p]; dk->soundSat[q] = dk->soundSat[p];
            for (int j = 0; j < DrumKit::SOUND_PARAMS; j++) dk->soundParam[q][j] = dk->soundParam[p][j];
        }
        if (!grpAccept(q)) { grpRestore(q); return false; }
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        grpRestore(p);
        for (Clip& c : eng.song.tracks[0].clips) for (Note& n : c.notes) if (n.pitch == p) n.pitch = q;
        if (i == 0) { selSound[0] = q; padBank[0] = q / DrumKit::BANK; }   // on voit où il est allé
        if (smpTrack == 0 && smpPad == p) smpPad = q;
    }
    return true;
}

// Sons changés depuis la dernière fois. ask faux (annuler / rétablir) : pris sans demander.
void App::grpCheck(bool ask) {
    if (grpOpen.empty() || !grpOk || grpSmp.empty()) return;
    std::vector<int> changed, busy;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get());
        if (!dk) return;
        for (int p = 0; p < grp::PADS; p++) if (grpPadChanged(*dk, p)) changed.push_back(p);
    }
    if (changed.empty()) return;
    int others[grp::PADS];
    std::string open = projectName.substr(grpOpen.size() + 2);
    if (!grp::usage(groupsDir + "/" + grpOpen, open, others)) return;
    if (ask) for (int p : changed) if (others[p] > 0 && grpKit.pad[p].used() && time >= grpFree[p]) busy.push_back(p);
    auto take = [this](const std::vector<int>& v) {
        bool ok = true;
        for (int p : v) if (!grpAccept(p)) { grpRestore(p); ok = false; }
        if (!ok) say("Copie du son impossible : le DrumSet n'a pas changé", 3.f);
        if (undoReady) undoCur = undoNow();
        saveNow();
    };
    undoCheck = 0.f; updateUndo();   // le changement est une étape d'annulation, quelle que soit la réponse
    std::vector<int> quiet;
    for (int p : changed) if (std::find(busy.begin(), busy.end(), p) == busy.end()) quiet.push_back(p);
    if (!quiet.empty()) take(quiet);
    if (busy.empty()) return;

    bool gone = false;   // un pad vidé : rien à mettre ailleurs
    int most = 0;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get());
        for (int p : busy) { gone = gone || dk->empty(p); most = std::max(most, others[p]); }
    }
    std::vector<int> spare = grpSpare(busy, others);
    bool one = busy.size() == 1, aside = !gone && spare.size() == busy.size();
    dlg = Dialog(); dlg.kind = Dialog::CHOICE;
    dlg.title = one ? "Changer « " + grpKit.pad[busy[0]].name + " » (" + padName(busy[0]) + ") ?" : "Changer " + std::to_string(busy.size()) + " sons de base ?";
    dlg.text = (one ? "Il sert aussi dans " : "Ils servent aussi dans ") + std::to_string(most) + (most > 1 ? " autres morceaux" : " autre morceau") + " du groupe « " + grpOpen + " ».";
    if (aside) {
        dlg.items.push_back("Seulement pour ce morceau");
        dlg.subs.push_back(one ? "le nouveau son va sur le pad libre " + padName(spare[0]) + ", tes notes le suivent" : "les nouveaux sons vont sur des pads libres, tes notes les suivent");
    }
    dlg.items.push_back("Pour tout le groupe");
    dlg.subs.push_back(gone ? "ce son disparaît de tous les morceaux du groupe" : "tous les morceaux du groupe changent de son");
    dlg.items.push_back("Annuler");
    dlg.subs.push_back("rien ne change");
    std::vector<int> oth(others, others + grp::PADS);
    dlg.onPick = [this, busy, aside, take, oth, proj = projectName](int i) {
        if (proj != projectName) return;
        if (!aside) i++;
        if (i == 0) {
            if (!grpAside(busy, oth.data())) { say("Plus de pad libre dans le DrumSet", 3.f); return; }
            if (undoReady) undoCur = undoNow();
            saveNow();
            say((busy.size() == 1 ? "Nouveau son sur le pad " + padName(selSound[0]) : std::to_string(busy.size()) + " sons sur des pads libres") + ", pour ce morceau", 2.5f);
        } else if (i == 1) {
            for (int p : busy) grpFree[p] = time + 120.f;   // on règle ce son : pas la même question à chaque retouche
            take(busy);
            say("Changé pour tout le groupe « " + grpOpen + " »", 2.f);
        } else {
            for (int p : busy) grpRestore(p);
            if (!undoReady) return;
            undoCur = undoNow();
            if (!undoStack.empty() && sameState(undoStack.back(), undoCur)) undoStack.pop_back();
        }
    };
}

void App::updateGroup() {
    if (grpOpen.empty() || time < grpNext || drag != D_NONE || focusDown || dlg.kind != Dialog::NONE) return;
    grpNext = time + 0.2f;
    grpCheck(true);
}

// ---------------------------------------------------------------- set envoyé par AblejossLink

// Rangé dès que la musique est arrêtée et qu'aucune question n'est ouverte. La réponse va dans <nom>.reponse,
// qu'AblejossLink attend ; l'envoi traité est effacé.
void App::groupReceive() {
    std::string in = dataDir + "/Reception";
    if (dataDir.empty() || eng.isPlaying() || dlg.kind != Dialog::NONE || drag != D_NONE || !lib::exists(in)) return;
    for (const lib::Entry& e : lib::list(in, ".rien")) {
        std::string parcel = in + "/" + e.name;
        if (!e.folder || e.name[0] == '.' || !lib::exists(parcel + "/envoi.txt")) continue;
        saveNow();   // le morceau ouvert et le DrumSet, tels qu'ils sont à l'écran
        std::string g = grp::receiveGroup(parcel), why, dir = groupsDir + "/" + g;
        if (g.empty() || g[0] == '.' || g.find('/') != std::string::npos) why = "Envoi illisible";
        else if (!lib::exists(dir + "/DrumSet.txt")) why = grp::create(groupsDir, g);
        std::vector<std::string> replaced;
        if (why.empty()) why = grp::receive(dir, parcel, [this](const std::string& p) { backupFile(p, "avant envoi"); }, &replaced);
        writeProjectText(why.empty() ? "ok\n" : why + "\n", in + "/" + e.name + ".reponse");
        for (const char* d : {"/Sons", "/Morceaux"}) {
            for (const char* x : {".flac", ".wav", ".json", ".mp3", ".aif", ".aiff"}) for (const std::string& f : lib::listAll(parcel + d, x)) lib::removeFile(parcel + d + "/" + f + x);
            lib::removeDir(parcel + d);
        }
        lib::removeFile(parcel + "/envoi.txt");
        lib::removeDir(parcel);
        // Ce qui est ouvert suit.
        if (g == grpOpen) {
            std::string open = projectName.substr(g.size() + 2);
            if (std::find(replaced.begin(), replaced.end(), open) != replaced.end()) {
                auto v = view;
                std::string name = projectName;
                projectName.clear();   // celui en mémoire est l'ancien : il ne doit pas être réécrit
                openProject(name);
                view = v;
            } else grpReload();
        }
        lib::Setlist s;
        if (slActive && groupOf(slLive.name) == g && loadSet(s, slLive.name)) { slLive = s; syncSetlistIndex(); showLiveSetlist(); }
        if (view == V_PROJ) scanProjects();
        say(why.empty() ? "Set reçu dans « " + g + " »" : why, 3.f);
        return;
    }
}

// ---------------------------------------------------------------- créer, renommer, supprimer, régler

void App::askNewGroup() {
    askText("Nom du nouveau groupe", "", [this](const std::string& raw) {
        std::string n = lib::cleanName(raw), why = grp::create(groupsDir, n);
        if (!why.empty()) { say(why, 2.5f); return; }
        openLib(LIB_GROUP, n);
        say("Groupe « " + n + " » créé");
    });
}

void App::groupOptions() {
    std::string g = libGroup;
    askList("Groupe « " + g + " »", {"Renommer…", "Supprimer…"}, [this, g](int k) {
        if (k == 0) askText("Renommer le groupe", g, [this, g](const std::string& raw) {
            std::string n = lib::cleanName(raw);
            if (n.empty() || n == g) return;
            if (lib::exists(groupsDir + "/" + n)) { say("« " + n + " » existe déjà"); return; }
            bool cur = g == grpOpen;
            if (cur && eng.isPlaying()) { say("Arrête d'abord la musique"); return; }
            if (cur) saveNow();
            if (!lib::renameFile(groupsDir + "/" + g, groupsDir + "/" + n)) { say("Renommage impossible"); return; }
            std::string song = cur ? "@" + n + projectName.substr(g.size() + 1) : "", set = cur && slActive ? "@" + n + slLive.name.substr(g.size() + 1) : "";
            libGroup = n;
            if (cur) {   // tout ce qui est en mémoire porte l'ancien chemin : le morceau est relu
                slActive = false; projectName.clear(); grpOk = false;
                openProject(song);
                lib::Setlist s;
                if (!set.empty() && loadSet(s, set)) { slLive = s; slActive = true; syncSetlistIndex(); writeActiveSetlist(); }
            }
            openLib(LIB_GROUP, n);
            say("Groupe renommé : « " + n + " »");
        });
        else if (k == 1) {
            if (g == grpOpen) { say("Un morceau de ce groupe est ouvert : ouvre d'abord un autre morceau", 2.5f); return; }
            int n = (int)songsIn(g).size();
            askConfirm("Supprimer le groupe « " + g + " » et " + (n ? n > 1 ? "ses " + std::to_string(n) + " morceaux ?" : "son morceau ?" : "son DrumSet ?") + "\nTout part dans la Corbeille (récupérable).", "Supprimer", [this, g]() {
                std::string to = trashDir + "/Groupes/" + g;
                lib::mkdirs(trashDir + "/Groupes");
                for (int i = 2; lib::exists(to); i++) to = trashDir + "/Groupes/" + g + " " + std::to_string(i);
                if (!lib::renameFile(groupsDir + "/" + g, to)) { say("Suppression impossible"); return; }
                openLib(LIB_TOP);
                say("Groupe « " + g + " » supprimé");
            });
        }
    });
}

// « Régler » : la batterie se règle depuis un morceau du groupe, avec les mêmes questions que partout.
void App::openGroupKit() {
    auto go = [this]() { selTrack = 0; padBank[0] = selSound[0] / DrumKit::BANK; instReturn = V_PROJ; view = V_INST; };
    if (grpOpen == libGroup) { go(); return; }
    std::vector<std::string> songs = songsIn(libGroup), names;
    for (const std::string& s : songs) names.push_back(lib::title(s));
    names.push_back("+ Nouveau morceau");
    askList("Régler le DrumSet depuis quel morceau ?", names, [this, songs, go, g = libGroup](int i) {
        if (i < 0 || i > (int)songs.size()) return;
        leaving("Ouvrir un morceau de « " + g + " » ?", "Ouvrir", [this, songs, go, g, i]() {
            if (i == (int)songs.size()) newProject("@" + g); else openAlone(songs[i]);
            go();
        });
    });
}

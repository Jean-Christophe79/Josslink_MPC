// Projets : un fichier par morceau dans <données>/Projets (sous-dossiers permis), enregistré tout seul
// toutes les 5 secondes s'il a changé (et à la sortie). Le chemin du projet ouvert (« Concert/Pogo »)
// est gardé dans projet-courant.txt. L'écran est dans app_library.cpp.
#include "app.h"
#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <set>
#include <sys/stat.h>
#include "project.h"

namespace {
bool exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
}  // namespace

void App::scanProjects() {
    jossScan();
    projectList = songsIn("");
    for (const std::string& g : grp::list(groupsDir)) for (const std::string& s : songsIn(g)) projectList.push_back(s);
    scanLib();
}

std::string App::uniqueName(const std::string& base) const {
    bool numbered = lib::title(base) == "Projet";
    if (!numbered && !exists(projectPath(base))) return base;
    for (int i = (numbered ? 1 : 2);; i++) {
        std::string n = base + " " + std::to_string(i);
        if (!exists(projectPath(n))) return n;
    }
}

void App::setCurrent(const std::string& name) {
    projectName = name;
    if (FILE* f = std::fopen((dataDir + "/projet-courant.txt").c_str(), "w")) { std::fprintf(f, "%s\n", name.c_str()); std::fclose(f); }
    syncSetlistIndex();
}

void App::saveNow() {
    if (dsDirty) dsFlush();
    if (projectName.empty()) return;
    grpSave();
    std::string text;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        text = projectText(eng.song);
    }
    if (text == lastSavedText) return;
    if (!eng.song.joss.empty()) {   // morceau JossLink : le fichier suit (son empreinte change)
        jossPush();
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        text = projectText(eng.song);
    }
    lib::mkdirs(lib::folderOf(projectPath(projectName)));
    std::string g = groupOf(projectName);
    bool ok;
    if (g.empty()) ok = writeProjectText(text, projectPath(projectName));
    else {
        std::string in;
        { std::lock_guard<std::recursive_mutex> lk(eng.mtx); in = grp::songText(eng.song, groupsDir + "/" + g); }
        ok = writeProjectText(in, projectPath(projectName));
    }
    if (ok) lastSavedText = text;
    else std::fprintf(stderr, "projet : impossible d'enregistrer %s\n", projectPath(projectName).c_str());
}

void App::updateProjects() {
    if (eng.songFinished.exchange(false)) onSongFinished();
    if (projectName.empty() || time - lastAutosave < 5.f) return;
    lastAutosave = time;
    // Morceaux et setlists envoyés par AblejossLink pendant que la MPC tourne : visibles tout de suite.
    if (jossScan() && view == V_PROJ) scanProjects();
    groupReceive();
    jossPull(false);
    syncSetlistLevels();
    saveNow();
    saveMaster();
}

// Remet des pistes neuves (instruments par défaut). Les clips du morceau de démo restent : à vider ou recharger.
// Coupe le lien avec un morceau JossLink (et, sauf keepAudio, la piste audio et les scènes en plus).
void App::unlinkJoss(Song& s, bool all) {
    s.joss.clear(); s.jossHash = 0; s.jossRows = 18; s.jossBanks = false; s.jossFollow = false; s.jossOwn.clear(); s.jossSet.clear();
    for (int& r : s.jossRow) r = -1;
    if (!all) return;
    s.audio.clear(); s.audioDb = 0; s.audioMute = false;
    s.scenes = NSCENES; s.sigNum = 4; s.sigDen = 4;
    s.clearFollow();
}

void App::resetSong() {
    eng.stop(); eng.stop();
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    for (Held& h : held) h = Held();
    makeDemoSong(eng.song);
    eng.song.arrangement.clear();
    eng.song.midiMaps.clear();
    eng.song.memo.clear();
    unlinkJoss(eng.song);   // un morceau neuf n'a plus rien à voir avec le morceau JossLink d'avant
    eng.setSampleRate(eng.sampleRate());
    selScene = 0; menuOpen = false; arrFrom = 0; arrSel = -1; arrScroll = 0.f;
    for (int t = 0; t < NTRACKS; t++) { selSound[t] = 0; knobPage[t] = 0; editScroll[t] = 0.f; }
}

void App::openProject(const std::string& name) {
    if (!projectName.empty()) saveNow();
    if (dlg.kind == Dialog::CHOICE) dlg = Dialog();   // question sur un son du morceau qu'on quitte : rien n'a changé
    std::vector<SampleRef> refs;
    std::string g = groupOf(name);
    resetSong();
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        if (!(g.empty() ? loadProject(eng.song, projectPath(name), &refs) : grp::loadSong(eng.song, groupsDir + "/" + g, name.substr(g.size() + 2), &refs))) {
            std::fprintf(stderr, "projet : lecture impossible de %s\n", projectPath(name).c_str());
            for (Track& tr : eng.song.tracks) for (Clip& c : tr.clips) c = Clip();
        }
        // Un morceau JossLink s'appelle « JossLink/<son fichier> ». Un projet lié au fichier d'un autre
        // (nouveau projet ou copie faits par une ancienne version) perd ce lien : il n'écrira plus dedans.
        const std::string& jl = eng.song.joss;
        if (!jl.empty()) {
            std::string own = jl.rfind("Morceaux/", 0) == 0 && jl.size() > 14 && jl.compare(jl.size() - 5, 5, ".json") == 0
                                  ? "JossLink/" + jl.substr(9, jl.size() - 14) : std::string();
            if (own != name) {
                std::fprintf(stderr, "projet : %s était lié à %s, lien retiré\n", name.c_str(), jl.c_str());
                unlinkJoss(eng.song, false);
            }
        }
    }
    for (const SampleRef& r : refs) {
        if (r.track < 0 || r.track >= NTRACKS) continue;
        SamplePtr s = loadAudioFile(r.path);
        if (!s) { std::fprintf(stderr, "projet : sample introuvable %s\n", r.path.c_str()); continue; }
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        Instrument* in = eng.song.tracks[r.track].inst.get();
        if (auto* dk = dynamic_cast<DrumKit*>(in)) { if (r.sound >= 0 && r.sound < DrumKit::PADS) dk->setSample(r.sound, s); }
        else if (auto* ps = dynamic_cast<PolySynth*>(in)) ps->sample = s;
    }
    setCurrent(name);
    grpAttach();
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        lastSavedText = projectText(eng.song);
    }
    jossSeenTime = jossSeenSize = -1;
    loadAudioTrack();
    jossPull(true);   // morceau JossLink : mis à jour s'il a changé depuis
    view = V_SESSION;
}

// Un morceau neuf est toujours seul : la setlist ouverte se ferme.
void App::newProject(const std::string& folder) {
    closeSetlist();
    saveNow();
    resetSong();
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        for (Track& tr : eng.song.tracks) for (Clip& c : tr.clips) c = Clip();
        eng.song.bpm = 120.f;
    }
    setCurrent(uniqueName(lib::join(folder, "Projet")));
    grpAttach();
    lastSavedText.clear();
    saveNow();
    view = V_SESSION;
}

void App::initProjects() {
    if (dataDir.empty()) return;   // tests sans fichiers
    projectsDir = dataDir + "/Projets";
    mkdir(projectsDir.c_str(), 0755);
    clipsDir = dataDir + "/Clips"; mkdir(clipsDir.c_str(), 0755);
    setlistsDir = dataDir + "/Setlists"; mkdir(setlistsDir.c_str(), 0755);
    trashDir = dataDir + "/Corbeille";
    groupsDir = dataDir + "/Groupes";
    if (!exists(groupsDir)) grp::create(groupsDir, "Tests");   // la première fois ; supprimé, il ne revient pas
    jossScan();
    std::string name;
    std::ifstream in(dataDir + "/projet-courant.txt");
    std::getline(in, name);
    if (!name.empty() && exists(projectPath(name))) openProject(name);
    else {
        // Premier lancement (ou projet disparu) : le morceau de démo devient un nouveau projet.
        setCurrent(uniqueName("Projet"));
        saveNow();
    }
    // Setlist en cours (live) au dernier arrêt.
    std::ifstream sl(dataDir + "/setlist-courante.txt");
    std::string slName; int idx = 0;
    if (std::getline(sl, slName) && !slName.empty() && (sl >> idx)) {
        lib::Setlist s;
        if (loadSet(s, slName) && !s.songs.empty()) {
            slLive = s; slActive = true; slIdx = std::clamp(idx, 0, (int)s.songs.size() - 1); slNext = -1;
            syncSetlistIndex();   // le morceau ouvert n'en fait pas partie : il reste seul, la setlist fermée
            // le morceau ouvert est celui de la setlist : ses pads et niveaux suivent la setlist
            if (slActive) { setlistLayout(); jossPull(true); applySetlistLevels(); }
        }
    }
    if (!grpOpen.empty()) { libPlace = LIB_GROUP; libGroup = grpOpen; }   // « Ouvrir » montre d'abord le groupe du morceau ouvert
    view = V_SESSION;
}

// ---------------------------------------------------------------- écran : voir app_library.cpp

void App::touchProjects(int x, int y) { touchLibrary(x, y); }
void App::drawProjects() { drawLibrary(); }


// ---------------------------------------------------------------- annuler / rétablir

App::UndoState App::undoNow() const {
    UndoState u;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    u.text = musicText(eng.song);
    u.own = eng.song.jossOwn;
    u.smp.resize(2 * DrumKit::PADS + 1);
    for (int t = 0; t < 2; t++)
        if (auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[t].inst.get()))
            for (int p = 0; p < DrumKit::PADS; p++) u.smp[t * DrumKit::PADS + p] = dk->sample(p);
    if (auto* ps = dynamic_cast<const PolySynth*>(eng.song.tracks[3].inst.get())) u.smp.back() = ps->sample;
    return u;
}

// Le même sample relu (même fichier, même longueur) ne compte pas comme un changement.
static bool sameSample(const SamplePtr& a, const SamplePtr& b) {
    return a == b || (a && b && !a->path.empty() && a->path == b->path && a->frames() == b->frames());
}

bool App::sameState(const UndoState& a, const UndoState& b) {
    if (a.text != b.text || a.smp.size() != b.smp.size()) return false;
    for (size_t i = 0; i < a.smp.size(); i++) if (!sameSample(a.smp[i], b.smp[i])) return false;
    return true;
}

void App::updateUndo() {
    if (projectName != undoProject || !undoReady) {   // autre projet : nouvel historique
        undoProject = projectName;
        undoStack.clear(); redoStack.clear();
        undoCur = undoNow();
        undoReady = true;
        return;
    }
    if (time < undoCheck) return;
    undoCheck = time + 0.25f;
    // Pas pendant un geste ni un potard qui tourne : un geste = une seule étape.
    bool knobMoving = false;
    for (float f : knobFlash) knobMoving = knobMoving || f > 0.5f;
    if (drag != D_NONE || knobMoving || focusDown) return;
    UndoState now = undoNow();
    if (sameState(now, undoCur)) return;
    undoStack.push_back(std::move(undoCur));
    if (undoStack.size() > 200) undoStack.erase(undoStack.begin());
    undoCur = std::move(now);
    redoStack.clear();
    // Les vieux samples gardés pour revenir en arrière prennent de la mémoire : 100 Mo au plus.
    std::set<const void*> seen;
    for (auto& p : undoCur.smp) seen.insert(p.get());
    size_t bytes = 0;
    for (int i = (int)undoStack.size() - 1; i >= 0; i--) {
        for (auto& p : undoStack[i].smp) if (p && seen.insert(p.get()).second) bytes += p->frames() * 2 * sizeof(float);
        if (bytes > 100u << 20) { undoStack.erase(undoStack.begin(), undoStack.begin() + i + 1); break; }
    }
}

void App::restoreMusic(const UndoState& st) {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    restoreProjectText(eng.song, st.text);
    for (int t = 0; t < 2; t++)
        if (auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[t].inst.get()))
            for (int p = 0; p < DrumKit::PADS; p++)
                if (dk->sample(p) != st.smp[t * DrumKit::PADS + p]) dk->setSample(p, st.smp[t * DrumKit::PADS + p]);
    if (auto* ps = dynamic_cast<PolySynth*>(eng.song.tracks[3].inst.get())) ps->sample = st.smp.back();
    if (!eng.song.joss.empty()) eng.song.jossOwn = st.own;
    undoCur = st;
}

std::string App::undoShow(const UndoState& from, const UndoState& to) {
    int first = -1, n = 0;
    for (int i = 0; i < 2 * DrumKit::PADS; i++) if (!sameSample(from.smp[i], to.smp[i])) { if (first < 0) first = i; n++; }
    if (!n) return "";
    if (n > 1) return " : " + std::to_string(n) + " sons";
    int t = first / DrumKit::PADS, p = first % DrumKit::PADS;
    selSound[t] = p; padBank[t] = p / DrumKit::BANK;
    if (view == V_SMP && !smpSet) { selTrack = smpTrack = t; smpPad = p; smpInfo.clear(); }
    if (t == selTrack) padFlash[p % DrumKit::BANK] = 1.f;
    if (!eng.isPlaying()) { eng.stopPreview(); eng.liveNoteOn(t, p, 110); }
    auto* dk = dynamic_cast<const DrumKit*>(track(t).inst.get());
    return " : " + track(t).name + " " + char('A' + p / DrumKit::BANK) + std::to_string(p % DrumKit::BANK + 1) + (dk ? " = " + std::string(dk->soundName(p)) : std::string());
}

void App::undo() {
    undoCheck = 0.f; updateUndo();   // une modification encore en attente compte d'abord
    if (undoStack.empty()) { toast = "Rien à annuler"; toastUntil = time + 1.2f; return; }
    UndoState from = undoCur, prev = undoStack.back();
    redoStack.push_back(from);
    undoStack.pop_back();
    restoreMusic(prev);
    grpCheck(false);
    std::string what = undoShow(from, prev);
    toast = "Annulé" + (what.empty() ? " (" + std::to_string(undoStack.size()) + ")" : what); toastUntil = time + (what.empty() ? 1.2f : 2.f);
}

void App::redo() {
    undoCheck = 0.f; updateUndo();
    if (redoStack.empty()) { toast = "Rien à rétablir"; toastUntil = time + 1.2f; return; }
    UndoState from = undoCur, next = redoStack.back();
    undoStack.push_back(from);
    redoStack.pop_back();
    restoreMusic(next);
    grpCheck(false);
    std::string what = undoShow(from, next);
    toast = "Rétabli" + what; toastUntil = time + (what.empty() ? 1.2f : 2.f);
}

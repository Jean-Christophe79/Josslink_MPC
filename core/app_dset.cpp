// Créer un DrumSet (MENU → Samples → « Créer un DrumSet ») : 32 pads, un son chacun, dans un seul fichier
// <données>/DrumSets/<Nom>.zip (drumset.h). Le morceau ouvert n'est pas touché : les pads de la MPC jouent le set
// (Engine::setKit), et le choix des sons se fait dans le même écran que pour un morceau (app_smp.cpp, smpSet).
// Le fichier s'enregistre tout seul. AblejossLink le prend avec « Importer un DrumSet… ».
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
const uint32_t PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, GOLD = 0xFFD23F, ORANGE = 0xED7D31;
const int PX = 810, PW = 460;
const Box B_BACK{10, 62, 150, 44}, B_NAME{1010, 62, 260, 44};
const Box B_CHOOSE{PX, 236, PW, 70}, B_LABEL{PX, 314, 226, 60}, B_MOVE{PX + 234, 314, 226, 60}, B_REMOVE{PX, 382, PW, 60};
const Box B_SONG{PX, 500, PW, 66}, B_OTHER{PX, 574, PW, 60}, B_TRASH{PX, 642, PW, 60};
const Box B_BANKA{10, 676, 190, 60}, B_BANKB{206, 676, 190, 60}, B_UNDO{402, 676, 190, 60}, B_REDO{598, 676, 190, 60};
Box padBox(int p) { return {10 + (p % 4) * 196, 118 + (3 - p / 4) * 138, 190, 132}; }   // pad 1 en bas à gauche
void setButton(Canvas& cv, const Box& r, const std::string& label, bool on = false, bool enabled = true) {
    cv.focusable(r);
    cv.fill(r, on ? GOLD : PANEL2); cv.frame(r, on ? GOLD : LINE);
    cv.textCentered(r, label, 2, on ? DARK : enabled ? TEXT : 0x5A5A5A);
}
}  // namespace

std::string App::dsPadName(int p) { return std::string(1, char('A' + p / DrumKit::BANK)) + std::to_string(p % DrumKit::BANK + 1); }
std::string App::dsPath(const std::string& name) const { return dataDir + "/DrumSets/" + name + ".zip"; }

// ---------------------------------------------------------------- ouvrir, créer

void App::openDrumSets() {
    if (dataDir.empty()) { say("Seulement sur la MPC", 2.f); return; }
    dsFlush();
    std::vector<std::string> names{"Nouveau : 32 pads vides", "Nouveau : à partir de la batterie de ce morceau"};
    std::vector<std::string> sets = lib::listAll(dataDir + "/DrumSets", ".zip");
    for (const std::string& s : sets) names.push_back(s);
    askList("DrumSet", names, [this, sets](int i) {
        if (i >= 2 && i - 2 < (int)sets.size()) { openDrumSet(sets[i - 2]); return; }
        if (i != 0 && i != 1) return;
        askText("Nom du DrumSet", i ? dset::cleanName(lib::title(projectName)) : "", [this, i](const std::string& s) {
            std::string name = dset::cleanName(s);
            if (name.empty()) { say("Donne-lui un nom"); return; }
            if (lib::exists(dsPath(name))) { say("« " + name + " » existe déjà : prends un autre nom", 3.f); return; }
            dset::Pads p;
            if (i) {
                std::lock_guard<std::recursive_mutex> lk(eng.mtx);
                p = dset::fromSong(eng.song, eng.sampleRate());
            }
            showDrumSet(name, std::move(p));
            dsDirty = dset::count(dsPads) > 0;
            dsSaveAt = time;
        });
    });
}

void App::openDrumSet(const std::string& name) {
    dset::Pads p;
    std::string why;
    if (!dset::read(p, dsPath(name), why)) { say("« " + name + " » : " + why, 3.f); return; }
    showDrumSet(name, std::move(p));
}

void App::showDrumSet(const std::string& name, dset::Pads p) {
    dsFlush();
    dsName = name; dsPads = std::move(p);
    dsUndo.clear(); dsRedo.clear();
    dsDirty = false; dsMove = -1; dsSel = 0;
    dsLoadKit();
    smpSet = true;
    view = V_DSET;
}

// Les pads du set, joués par une batterie à part.
void App::dsLoadKit() {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    if (!eng.setKit) { eng.setKit = std::make_unique<DrumKit>(false); eng.setKit->setSampleRate(eng.sampleRate()); }
    for (int p = 0; p < dset::PADS; p++) eng.setKit->setSample(p, dsPads[p].smp);
}

void App::dsPlay(int pad, int vel) {
    padFlash[pad % DrumKit::BANK] = 1.f;
    if (!dsPads[pad].smp) return;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    if (eng.setKit) eng.setKit->noteOn(pad, vel / 127.f, false, false);
}

// Pad de la MPC tapé : il joue, et devient le pad choisi.
void App::dsPadDown(int pad, int vel) {
    dsSelect(dsSel / DrumKit::BANK * DrumKit::BANK + pad);
    dsPlay(dsSel, fullLevel == 1 ? 127 : fullLevel == 2 ? 64 : vel);
}

void App::dsSelect(int p) {
    if (view == V_SMP && p != dsSel) smpInfo.clear();
    dsSel = p;
    if (view == V_SMP) { smpPad = p; smpPadChanged(); }
}

// ---------------------------------------------------------------- modifier

void App::dsChange(const dset::Pads& now) {
    dsUndo.push_back(dsPads);
    if (dsUndo.size() > 50) dsUndo.erase(dsUndo.begin());
    dsRedo.clear();
    dsPads = now;
    dsDirty = true; dsSaveAt = time + 1.5f;
    dsLoadKit();
}

void App::dsPut(int pad, SamplePtr s) {
    dset::Pads now = dsPads;
    now[pad] = dset::Pad();
    if (s) {
        std::string label = dset::cleanLabel(s->name);
        now[pad] = {label.empty() ? "Pad " + std::to_string(pad + 1) : label, s};
    }
    dsChange(now);
}

void App::dsUndoStep(bool forward) {
    auto &from = forward ? dsRedo : dsUndo, &to = forward ? dsUndo : dsRedo;
    if (from.empty()) { say(forward ? "Rien à rétablir" : "Rien à annuler", 1.2f); return; }
    to.push_back(dsPads);
    dsPads = from.back(); from.pop_back();
    dsDirty = true; dsSaveAt = time + 1.5f;
    dsMove = -1;
    smpInfo.clear();
    dsLoadKit();
}

bool App::dsFlush() {
    if (!dsDirty) return true;
    if (!dset::count(dsPads) && !lib::exists(dsPath(dsName))) { dsDirty = false; return true; }   // jamais rempli : pas de fichier
    lib::mkdirs(dataDir + "/DrumSets");
    if (dset::write(dsPads, dsPath(dsName))) { dsDirty = false; return true; }
    say("DrumSet : enregistrement impossible (plus de place ?)", 3.f);
    dsSaveAt = time + 10.f;
    return false;
}

void App::updateDrumSet() {
    if (dsDirty && time >= dsSaveAt) dsFlush();
    if ((smpSet || eng.setKit) && !dsetMode()) {   // écran quitté
        smpSet = false; dsMove = -1;
        dsFlush();
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        eng.setKit.reset();
    }
}

// Pose les sons du set dans la batterie du morceau ouvert. Les clips ne bougent pas, les pads que le set laisse vides
// non plus, sauf s'ils avaient un son d'un autre DrumSet : il s'en va (on ne mélange pas deux sets).
bool App::dsToSong(const std::string& name, const dset::Pads& pads) {
    std::vector<std::pair<int, SamplePtr>> put;
    std::string dir = samplesDir + "/DrumSets/" + name;
    if (samplesDir.empty() || !lib::mkdirs(dir)) { say("Copie impossible"); return false; }
    for (int p = 0; p < dset::PADS; p++) {
        if (!pads[p].smp) continue;
        std::string bytes = dset::wavBytes(*pads[p].smp), there, to;
        bool have = false;
        for (int k = 1; !have; k++) {   // un fichier déjà là n'est jamais remplacé : un autre morceau peut s'en servir
            to = dir + "/" + pads[p].label + (k > 1 ? " " + std::to_string(k) : "") + ".wav";
            if (!lib::exists(to)) break;
            FILE* f = std::fopen(to.c_str(), "rb");
            if (!f) continue;
            there.assign(bytes.size() + 1, 0);
            size_t n = std::fread(&there[0], 1, there.size(), f);
            std::fclose(f);
            have = n == bytes.size() && there.compare(0, n, bytes) == 0;
        }
        if (!have && !writeProjectText(bytes, to)) { say("Copie impossible"); return false; }
        SamplePtr s = loadAudioFile(to);
        if (!s) { say("Copie impossible"); return false; }
        put.push_back({p, s});
    }
    undoCheck = 0.f; updateUndo();   // tout le set = une étape d'annulation
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get());
        if (!dk) return false;
        auto set = [&](int p, SamplePtr s) {
            dk->setSample(p, std::move(s));
            dk->levelDb[p] = 0; dk->soundSat[p] = 0.f;
            for (float& v : dk->soundParam[p]) v = 0.5f;
        };
        for (int p = 0; p < DrumKit::PADS; p++) {
            SamplePtr old = dk->sample(p);
            if (old && old->path.rfind(samplesDir + "/DrumSets/", 0) == 0) set(p, nullptr);
        }
        for (auto& [p, s] : put) set(p, s);
    }
    saveNow();
    if (catalog.running()) catalog.rescan();
    selTrack = 0;
    say("Batterie : « " + name + " » · UNDO pour annuler", 3.f);
    return true;
}

void App::pickDrumSet() {
    if (!eng.song.joss.empty()) { say("Morceau JossLink : importe-le avec AblejossLink", 3.f); return; }
    if (dataDir.empty()) { say("Seulement sur la MPC", 2.f); return; }
    std::vector<std::string> sets = lib::listAll(dataDir + "/DrumSets", ".zip"), names = sets;
    names.push_back("Créer un DrumSet…");
    askList("Batterie : prendre le DrumSet…", names, [this, sets, proj = projectName](int i) {
        if (i == (int)sets.size()) { openDrumSets(); return; }
        if (i < 0 || i > (int)sets.size() || proj != projectName) return;
        dset::Pads p;
        std::string why, name = sets[i];
        if (!dset::read(p, dsPath(name), why)) { say("« " + name + " » : " + why, 3.f); return; }
        if (!dset::count(p)) { say("« " + name + " » est vide"); return; }
        bool custom = false;
        if (auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get()))
            for (int k = 0; k < DrumKit::PADS; k++) custom = custom || dk->sample(k);
        if (!custom) { dsToSong(name, p); return; }
        askConfirm("Mettre « " + name + " » sur la piste Drums ?\nLes sons des pads changent, les clips restent.", "Mettre",
                   [this, name, p, proj]() { if (proj == projectName) dsToSong(name, p); });
    });
}


// ---------------------------------------------------------------- écran

void App::touchDrumSet(int x, int y) {
    if (B_BACK.contains(x, y)) { dsFlush(); openSection(SEC_SAMPLES); return; }
    for (int i = 0; i < DrumKit::BANK; i++) {
        if (!padBox(i).contains(x, y)) continue;
        int p = dsSel / DrumKit::BANK * DrumKit::BANK + i;
        if (dsMove >= 0) {   // les deux pads échangent leurs sons
            int from = dsMove;
            dsMove = -1;
            if (p != from) { dset::Pads now = dsPads; std::swap(now[from], now[p]); dsChange(now); }
        }
        dsSelect(p);
        dsPlay(p, 110);
        return;
    }
    for (int b = 0; b < 2; b++) if ((b ? B_BANKB : B_BANKA).contains(x, y)) { dsSel = b * DrumKit::BANK + dsSel % DrumKit::BANK; return; }
    bool has = dsPads[dsSel].smp != nullptr;
    if (B_MOVE.contains(x, y)) {
        if (dsMove >= 0) dsMove = -1; else if (has) dsMove = dsSel; else say("Ce pad est vide", 1.2f);
        return;
    }
    dsMove = -1;
    if (B_UNDO.contains(x, y)) { dsUndoStep(false); return; }
    if (B_REDO.contains(x, y)) { dsUndoStep(true); return; }
    if (B_CHOOSE.contains(x, y)) { openSetSamples(); return; }
    if (B_LABEL.contains(x, y)) {
        if (!has) { say("Ce pad est vide", 1.2f); return; }
        int p = dsSel;
        askText("Nom du son, pad " + dsPadName(p), dsPads[p].label, [this, p](const std::string& s) {
            std::string label = dset::cleanLabel(s);
            if (label.empty() || !dsPads[p].smp || label == dsPads[p].label) return;
            dset::Pads now = dsPads;
            now[p].label = label;
            dsChange(now);
        });
        return;
    }
    if (B_REMOVE.contains(x, y)) { if (has) dsPut(dsSel, nullptr); else say("Ce pad est vide", 1.2f); return; }
    if (B_NAME.contains(x, y)) {
        askText("Nom du DrumSet", dsName, [this](const std::string& s) {
            std::string name = dset::cleanName(s);
            if (name.empty() || name == dsName) return;
            if (lib::exists(dsPath(name))) { say("« " + name + " » existe déjà : prends un autre nom", 3.f); return; }
            if (!dsFlush()) return;
            if (lib::exists(dsPath(dsName)) && !lib::renameFile(dsPath(dsName), dsPath(name))) { say("Impossible de renommer"); return; }
            dsName = name;
        });
        return;
    }
    if (B_OTHER.contains(x, y)) { openDrumSets(); return; }
    if (B_SONG.contains(x, y)) {
        int n = dset::count(dsPads);
        if (!n) { say("Ce DrumSet est encore vide"); return; }
        if (!eng.song.joss.empty()) { say("Morceau JossLink : importe-le avec AblejossLink", 3.f); return; }
        askConfirm("Mettre ce DrumSet dans « " + lib::title(projectName) + " » ?\n" + std::to_string(n) + (n > 1 ? " pads changent" : " pad change")
                   + " de son, les clips restent.", "Mettre", [this, proj = projectName]() { if (proj == projectName && view == V_DSET && dsToSong(dsName, dsPads)) view = V_SESSION; });
        return;
    }
    if (B_TRASH.contains(x, y)) {
        askConfirm("Supprimer le DrumSet « " + dsName + " » ?\nIl part à la Corbeille. Les morceaux gardent leurs sons.", "Supprimer", [this]() {
            std::string from = dsPath(dsName), to = trashDir + "/DrumSets/" + dsName;
            dsDirty = false;
            if (lib::exists(from)) {
                lib::mkdirs(trashDir + "/DrumSets");
                std::string dest = to + ".zip";
                for (int k = 2; lib::exists(dest); k++) dest = to + " " + std::to_string(k) + ".zip";
                if (!lib::renameFile(from, dest)) { say("Impossible de le supprimer"); return; }
            }
            openSection(SEC_SAMPLES);
        });
    }
}

void App::drawDrumSet() {
    setButton(cv, B_BACK, "◀ Retour");
    cv.fill(172, 66, 8, 36, ORANGE);
    cv.textFit({190, 66, 800, 38}, dsMove >= 0 ? "Touche le pad où mettre « " + dsPads[dsMove].label + " »" : "DrumSet : " + dsName, 3, dsMove >= 0 ? GOLD : TEXT);
    setButton(cv, B_NAME, "Renommer le set…");
    int bank = dsSel / DrumKit::BANK, n = dset::count(dsPads);
    bool blink = dsMove >= 0 && std::fmod(time, 0.8f) < 0.5f;
    for (int i = 0; i < DrumKit::BANK; i++) {
        int p = bank * DrumKit::BANK + i;
        const dset::Pad& pad = dsPads[p];
        Box r = padBox(i);
        cv.focusable(r);
        cv.fill(r, mix(pad.smp ? 0x7A4628 : 0x1E1E1E, 0xFFFFFF, padFlash[i] * 0.5f));
        bool sel = p == dsSel;
        cv.frame(r, sel || blink ? GOLD : LINE, sel ? 4 : blink ? 3 : 1);
        cv.text(r.x + 12, r.y + 12, dsPadName(p), 2, sel ? GOLD : pad.smp ? 0xD8B8A0 : 0x5A5A5A);
        if (pad.smp) cv.textFit({r.x + 12, r.y + 42, r.w - 22, r.h - 50}, pad.label, 2, TEXT);
        // L'instrument General MIDI attendu : en grand sur un pad vide, en petit au-dessus du son sinon.
        if (pad.smp) cv.textFit({r.x + 62, r.y + 8, r.w - 72, 24}, DrumKit::standardName(p), 1, 0xD8B8A0);
        else { cv.textFit({r.x + 12, r.y + 42, r.w - 22, 50}, DrumKit::standardName(p), 2, 0xC4C4C4); cv.text(r.x + 12, r.y + 104, "vide", 1, 0x5A5A5A); }
    }
    const dset::Pad& pad = dsPads[dsSel];
    cv.text(PX, 122, "Pad " + dsPadName(dsSel) + " · " + DrumKit::standardName(dsSel), 2, GOLD);
    cv.textFit({PX, 148, PW, 40}, pad.smp ? pad.label : "Vide", 3, pad.smp ? TEXT : DIM);
    if (pad.smp) {
        char b[32];
        std::snprintf(b, sizeof b, "%.2f s", pad.smp->seconds());
        for (char* q = b; *q; q++) if (*q == '.') *q = ',';
        cv.text(PX, 198, b, 2, DIM);
    }
    setButton(cv, B_CHOOSE, pad.smp ? "Changer le son…" : "Choisir un son…", !pad.smp);
    setButton(cv, B_LABEL, "Renommer…", false, pad.smp != nullptr);
    setButton(cv, B_MOVE, dsMove >= 0 ? "Annuler" : "Déplacer…", dsMove >= 0, pad.smp != nullptr);
    setButton(cv, B_REMOVE, "Vider ce pad", false, pad.smp != nullptr);
    setButton(cv, B_SONG, "Mettre dans ce morceau…", false, n > 0 && eng.song.joss.empty());
    setButton(cv, B_OTHER, "Autre DrumSet…");
    setButton(cv, B_TRASH, "Supprimer ce DrumSet…");
    setButton(cv, B_BANKA, "Banque A", bank == 0);
    setButton(cv, B_BANKB, "Banque B", bank == 1);
    setButton(cv, B_UNDO, "Annuler", false, !dsUndo.empty());
    setButton(cv, B_REDO, "Rétablir", false, !dsRedo.empty());
    cv.text(10, 758, !n ? "Tape un pad sur la MPC, puis choisis son son. Le set s'enregistre tout seul."
                        : std::to_string(n) + (n > 1 ? " sons" : " son") + " sur 32 · " + (dsDirty ? "à enregistrer…" : "enregistré") + " · dans AblejossLink : « Importer un DrumSet… »", 2, DIM);
}

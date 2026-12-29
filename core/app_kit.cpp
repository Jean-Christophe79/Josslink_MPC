// Reprendre la batterie d'un autre morceau (réglages Drums → « Batterie d'un autre morceau… ») :
// toute la batterie d'un coup, ou quelques pads. À gauche les sons de l'autre morceau, à droite les pads
// de celui-ci : toucher un son, puis le pad qui le reçoit. Les clips ne bougent jamais.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "project.h"

namespace {
const uint32_t PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, GOLD = 0xFFD23F;
const int KIT_ORIGIN = 1000;   // kitSel : remettre le son d'origine
const int L_X = 10, R_X = 660, G_Y = 196, PW = 146, PH = 100, GAP = 6;
const Box B_BACK{10, 62, 150, 44}, B_OTHER{1000, 62, 270, 44};
const Box B_BPREV{462, 150, 74, 40}, B_BNEXT{540, 150, 74, 40};
const Box B_ORIGIN{10, 650, 300, 64}, B_ALL{316, 650, 298, 64}, B_UNDO{660, 650, 146, 64}, B_REDO{812, 650, 146, 64}, B_DONE{964, 650, 304, 64};
Box padBox(int x0, int p) { return {x0 + (p % 4) * (PW + GAP), G_Y + (3 - p / 4) * (PH + GAP), PW, PH}; }   // pad 1 en bas à gauche
void kitButton(Canvas& cv, const Box& r, const std::string& label, bool on = false, bool enabled = true) {
    cv.focusable(r);
    cv.fill(r, on ? GOLD : PANEL2); cv.frame(r, on ? GOLD : LINE);
    cv.textCentered(r, label, 2, on ? DARK : enabled ? TEXT : 0x5A5A5A);
}
std::string padName(int p) { return std::string(1, char('A' + p / DrumKit::BANK)) + std::to_string(p % DrumKit::BANK + 1); }
}  // namespace

void App::pickKit() {
    if (!eng.song.joss.empty()) { say("Morceau JossLink : ses sons viennent d'AblejossLink", 2.5f); return; }
    std::vector<std::string> rels, names;
    auto add = [&](const std::string& rel) {
        if (rel == projectName || std::find(rels.begin(), rels.end(), rel) != rels.end() || !lib::exists(projectPath(rel))) return;
        std::string folder = lib::title(lib::folderOf(rel));
        rels.push_back(rel);
        names.push_back(lib::title(rel) + (folder.empty() ? "" : "  (" + folder + ")"));
    };
    rels.push_back(""); names.push_back("Sons d'origine de la MPC");
    if (slActive) for (const std::string& r : slLive.songs) add(r);   // la setlist en cours d'abord
    for (const std::string& r : songsIn(grpOpen)) add(r);
    if (!grpOpen.empty()) for (const std::string& r : songsIn("")) add(r);
    askList("Batterie : prendre les sons de…", names, [this, rels](int i) {
        if (i >= 0 && i < (int)rels.size()) openKitPads(rels[i]);
    });
}

void App::openKitPads(const std::string& rel) {
    if (!readKit(rel, kitSrc)) return;
    kitProj = projectName;
    kitSel = rel.empty() ? KIT_ORIGIN : -1;
    kitBank = 0;
    selTrack = 0;   // les pads de la MPC jouent la batterie
    view = V_KIT;
    if (kitSrc.missing) say(std::to_string(kitSrc.missing) + " son(s) introuvable(s)", 3.f);
}

App::PadSound App::padSound(int pad) const {
    PadSound p;
    p.pad = pad;
    if (auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get())) {
        p.smp = dk->sample(pad); p.origin = dk->originOf(pad);
        p.level = dk->levelDb[pad];
        p.sat = dk->soundSat[pad];
        for (int k = 0; k < DrumKit::SOUND_PARAMS; k++) p.param[k] = dk->soundParam[pad][k];
    }
    return p;
}

void App::setPadSound(const PadSound& p) {
    undoCheck = 0.f; updateUndo();   // un pad changé = une étape, même coup sur coup
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        auto* dk = dynamic_cast<DrumKit*>(eng.song.tracks[0].inst.get());
        if (!dk) return;
        dk->setSample(p.pad, p.smp);
        if (!grpOpen.empty() && !p.smp && dk->originOf(p.pad) != p.origin) dk->setOrigin(p.pad, p.origin);
        dk->levelDb[p.pad] = p.level;
        dk->soundSat[p.pad] = p.sat;
        for (int k = 0; k < DrumKit::SOUND_PARAMS; k++) dk->soundParam[p.pad][k] = p.param[k];
    }
}

void App::copyKitFrom(const std::string& rel) {
    KitSource src;
    if (readKit(rel, src)) applyKit(src);
}

// Toute la batterie : samples, niveaux, réglages des sons, volume, saturation et Drum Buss.
void App::applyKit(const KitSource& s) {
    const DrumKit* from = s.kit();
    if (!from) return;
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        Track& tr = eng.song.tracks[0];
        auto* dk = dynamic_cast<DrumKit*>(tr.inst.get());
        if (!dk) return;
        dk->allOff();
        for (int p = 0; p < DrumKit::PADS; p++) {
            dk->setSample(p, s.smp[p]);
            if (!grpOpen.empty() && !s.smp[p] && dk->originOf(p) != from->originOf(p)) dk->setOrigin(p, from->originOf(p));
            dk->levelDb[p] = from->levelDb[p];
            dk->soundSat[p] = from->soundSat[p];
            for (int k = 0; k < DrumKit::SOUND_PARAMS; k++) dk->soundParam[p][k] = from->soundParam[p][k];
        }
        for (size_t i = 0; i < dk->params.size() && i < from->params.size(); i++) dk->params[i].value = from->params[i].value;
        tr.volume = s.song->tracks[0].volume;
        for (int i = 0; i < MasterBus::COUNT; i++) eng.song.drumBus.params[i].value = s.song->drumBus.params[i].value;
    }
    saveNow();
    if (s.missing) say(std::to_string(s.missing) + " son(s) introuvable(s) : sons d'origine à la place", 3.f);
    else say(s.rel.empty() ? "Batterie : sons d'origine" : "Batterie de « " + lib::title(s.rel) + " »", 2.f);
}

void App::touchKit(int x, int y) {
    if (kitProj != projectName || !kitSrc.kit()) { view = V_SESSION; return; }   // un autre morceau s'est ouvert
    if (B_BACK.contains(x, y) || B_DONE.contains(x, y)) { saveNow(); view = V_INST; return; }
    if (B_OTHER.contains(x, y)) { pickKit(); return; }
    if (B_ORIGIN.contains(x, y)) { kitSel = kitSel == KIT_ORIGIN ? -1 : KIT_ORIGIN; return; }
    if (B_UNDO.contains(x, y)) {
        undo();
        return;
    }
    if (B_REDO.contains(x, y)) { redo(); return; }
    if (B_ALL.contains(x, y)) {
        bool custom = false;
        for (int p = 0; p < DrumKit::PADS; p++) {
            PadSound s = padSound(p);
            custom = custom || s.smp || s.level;
            for (float v : s.param) custom = custom || v != 0.5f;
        }
        std::string proj = projectName;
        auto go = [this, proj]() { if (proj == projectName) { applyKit(kitSrc); view = V_INST; } };
        if (custom) askConfirm("Remplacer toute la batterie de ce morceau ?\nSes sons et leurs réglages changent, les clips restent.", "Remplacer", go);
        else go();
        return;
    }
    if (B_BPREV.contains(x, y)) { kitBank = std::max(0, kitBank - 1); return; }
    if (B_BNEXT.contains(x, y)) { kitBank = std::min(DrumKit::PADS / DrumKit::BANK - 1, kitBank + 1); return; }
    for (int i = 0; i < DrumKit::BANK; i++) {
        if (padBox(L_X, i).contains(x, y)) {   // prendre un son (et l'écouter)
            int p = kitBank * DrumKit::BANK + i;
            if (!kitSrc.smp[p]) { say("Pas de sample ici : c'est le son d'origine de la MPC", 1.2f); return; }
            kitSel = p;
            eng.preview(kitSrc.smp[p], 0, kitSrc.smp[p]->frames());
            return;
        }
        if (!padBox(R_X, i).contains(x, y)) continue;
        int p = padBank[0] * DrumKit::BANK + i;
        if (kitSel >= 0) {   // le poser
            PadSound s;
            s.pad = p;
            for (float& v : s.param) v = 0.5f;
            if (kitSel != KIT_ORIGIN) {
                const DrumKit* from = kitSrc.kit();
                s.smp = kitSrc.smp[kitSel];
                s.level = from->levelDb[kitSel];
                s.sat = from->soundSat[kitSel];
                for (int k = 0; k < DrumKit::SOUND_PARAMS; k++) s.param[k] = from->soundParam[kitSel][k];
            }
            setPadSound(s);
            if (kitSel != KIT_ORIGIN) kitSel = -1;   // un son, un pad : le toucher suivant ne fait qu'écouter
        }
        eng.stopPreview();
        eng.liveNoteOn(0, p, 110);
        padFlash[i] = 1.f;
        selSound[0] = p;
        return;
    }
}

void App::drawKit() {
    const DrumKit* from = kitSrc.kit();
    auto* dk = dynamic_cast<const DrumKit*>(eng.song.tracks[0].inst.get());
    if (kitProj != projectName || !from || !dk) { view = V_SESSION; drawSession(); return; }
    kitButton(cv, B_BACK, "◀ Retour");
    kitButton(cv, B_OTHER, "Autre morceau…");
    std::string help = kitSel == KIT_ORIGIN ? "Touche à droite les pads à remettre d'origine."
                     : kitSel >= 0 ? "Touche à droite le pad qui reçoit « " + kitSrc.smp[kitSel]->name + " »."
                                   : "Touche un son à gauche, puis le pad à droite.";
    cv.textFit({180, 66, 800, 36}, help, 3, kitSel >= 0 ? GOLD : TEXT);
    cv.text(L_X, 126, "Sons de", 2, DIM);
    cv.textFit({L_X, 150, 440, 36}, kitSrc.rel.empty() ? "la MPC (origine)" : lib::title(kitSrc.rel), 3, TEXT);
    cv.text(R_X, 126, std::string("Tes pads · banque ") + char('A' + padBank[0]) + " (boutons Pad Bank)", 2, DIM);
    cv.textFit({R_X, 150, 600, 36}, lib::title(projectName), 3, TEXT);
    int last = 0;
    for (int p = 0; p < DrumKit::PADS; p++) if (kitSrc.smp[p]) last = p / DrumKit::BANK;
    if (last > 0) {
        cv.text(B_BPREV.x, 126, std::string("Banque ") + char('A' + kitBank), 2, DIM);
        kitButton(cv, B_BPREV, "◀", false, kitBank > 0);
        kitButton(cv, B_BNEXT, "▶", false, kitBank < last);
    }
    bool blink = std::fmod(time, 0.8f) < 0.5f;
    for (int i = 0; i < DrumKit::BANK; i++) {
        int p = kitBank * DrumKit::BANK + i;
        Box r = padBox(L_X, i);
        bool has = kitSrc.smp[p] != nullptr, sel = kitSel == p;
        cv.focusable(r);
        cv.fill(r, sel ? GOLD : has ? 0x3A5A78 : 0x1C1C1C);
        cv.frame(r, sel ? 0xFFFFFF : LINE, sel ? 3 : 1);
        cv.text(r.x + 8, r.y + 8, padName(p), 2, sel ? DARK : has ? 0xB8CCE0 : 0x505050);
        cv.textFit({r.x + 8, r.y + 34, r.w - 14, r.h - 40}, has ? kitSrc.smp[p]->name : "origine", 2, sel ? DARK : has ? TEXT : 0x505050);
        p = padBank[0] * DrumKit::BANK + i;
        r = padBox(R_X, i);
        has = dk->sample(p) != nullptr;
        cv.focusable(r);
        uint32_t base = has ? 0x7A4628 : 0x2C2C2C;
        cv.fill(r, mix(base, 0xFFFFFF, padFlash[i] * 0.6f));
        cv.frame(r, kitSel >= 0 && blink ? GOLD : LINE, kitSel >= 0 && blink ? 3 : 1);
        cv.text(r.x + 8, r.y + 8, padName(p), 2, DIM);
        cv.textFit({r.x + 8, r.y + 34, r.w - 14, r.h - 40}, dk->soundName(p), 2, TEXT);
    }
    kitButton(cv, B_ORIGIN, "Remettre d'origine", kitSel == KIT_ORIGIN);
    kitButton(cv, B_ALL, "Prendre tous les sons");
    kitButton(cv, B_UNDO, "Annuler", false, !undoStack.empty());
    kitButton(cv, B_REDO, "Rétablir", false, !redoStack.empty());
    kitButton(cv, B_DONE, "Terminé");
}

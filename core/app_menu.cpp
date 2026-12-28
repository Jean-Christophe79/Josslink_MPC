// MENU : une colonne de sections à gauche, leur contenu à droite (refonte du 27/12/2026).
//   Ouvert (app_menu_set.cpp) · Ouvrir (app_library.cpp) · Instruments · Samples · MIDI · Audio (app_outs.cpp) · Système
// Bouton MENU : ouvre la dernière section ; un 2e appui revient à la musique ; depuis un écran ouvert par le
// menu (Sampler, MIDI, Master, réglages d'une piste), il revient à la section.
#include "app.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <sys/statvfs.h>

namespace {
const uint32_t NAV = 0x1C1C1C, PANEL = 0x242424, PANEL2 = 0x303030, LINE = 0x3A3A3A, TEXT = 0xE8E8E8, DIM = 0x9A9A9A, DARK = 0x111111;
const uint32_t GOLD = 0xFFD23F;
const char* const SECTIONS[7] = {"Ouvert", "Ouvrir", "Instruments", "Samples", "MIDI", "Audio", "Système"};
const int PX = 260, PW = 1010;   // le contenu, à droite de la colonne
Box navBox(int i) { return {0, 58 + i * 105, 240, 101}; }
// Instruments
Box instRow(int t) { return {PX, 136 + t * 128, PW, 120}; }
Box instName(int t) { Box b = instRow(t); return {b.x, b.y, 230, b.h}; }
Box instVol(int t) { Box b = instRow(t); return {b.x + 240, b.y + 30, 240, 60}; }
Box instVelM(int t) { Box b = instRow(t); return {b.x + 510, b.y + 25, 70, 70}; }
Box instVelP(int t) { Box b = instRow(t); return {b.x + 690, b.y + 25, 70, 70}; }
Box instOut(int t) { Box b = instRow(t); return {b.x + 800, b.y + 25, 190, 70}; }
const Box I_MASTER{PX, 656, PW, 84};
// Samples, MIDI, Système : de grandes lignes
Box card(int i) { return {PX, 124 + i * 118, PW, 108}; }
Box midiCard(int i) { return {PX, 124 + i * 118, 480, 108}; }
const Box Y_SCAN{PX, 560, 495, 90}, Y_OFF{PX + 515, 560, 495, 90}, Y_GAME{PX, 666, PW, 78};

// Date de compilation, donnée par build_mpc.sh et build_mac.sh.
#ifndef JOSSLINK_DATE
#define JOSSLINK_DATE essai
#endif
#define JL_STR2(x) #x
#define JL_STR(x) JL_STR2(x)
std::string freeSpace(const std::string& dir) {
    struct statvfs s;
    if (dir.empty() || statvfs(dir.c_str(), &s) != 0) return "";
    char out[48];
    std::snprintf(out, sizeof out, "%.1f Go libres", (double)s.f_bavail * (double)s.f_frsize / 1e9);
    for (char* p = out; *p; p++) if (*p == '.') *p = ',';
    return out;
}
}  // namespace

// ---------------------------------------------------------------- aller et venir

bool App::fromMenu() const { return dsetMode() || ((view == V_INST || view == V_KIT || view == V_SMP) && instReturn == V_MENU); }

void App::openSection(int s) {
    menuSec = std::clamp(s, 0, (int)SEC_COUNT - 1);
    setVolumes = false;
    if (menuSec != SEC_SONGS) clipTargetT = clipTargetS = -1;
    if (menuSec == SEC_SONGS) { view = V_PROJ; scanProjects(); }
    else if (menuSec == SEC_AUDIO) view = V_OUTS;
    else { view = V_MENU; if (menuSec == SEC_SET) showLiveSetlist(); if (menuSec == SEC_SYS && !projectsDir.empty()) projectList = lib::listAll(projectsDir, ".mpcseq"); }
}

void App::enterMenu(int s) {
    if (!inMenuArea() && !fromMenu()) menuReturn = view;
    openSection(s);
}

void App::toggleMenu() {
    if (inNav()) { clipTargetT = clipTargetS = -1; view = menuReturn; }
    else enterMenu(menuSec);
}

bool App::touchNav(int x, int y) {
    for (int i = 0; i < SEC_COUNT; i++) if (navBox(i).contains(x, y)) { openSection(i); return true; }
    return false;
}

void App::drawNav() {
    cv.fill(0, 52, 240, H - 52, NAV);
    for (int i = 0; i < SEC_COUNT; i++) {
        Box b = navBox(i);
        cv.focusable(b);
        if (i == menuSec) { cv.fill(b, 0x2E2E2E); cv.fill(0, b.y, 8, b.h, GOLD); }
        cv.text(30, b.y + b.h / 2 - 11, SECTIONS[i], 3, i == menuSec ? GOLD : TEXT);
    }
}

void App::menuButton(const Box& r, const std::string& label, bool on, int scale, bool enabled) {
    if (enabled) cv.focusable(r);
    cv.fill(r, on && enabled ? GOLD : PANEL2);
    if (!on || !enabled) cv.frame(r, LINE);
    if (Canvas::textWidth(label, scale) > r.w - 10) scale = 2;
    cv.textCentered(r, label, scale, !enabled ? 0x6A6A6A : on ? DARK : TEXT);
}

// ---------------------------------------------------------------- réglages de l'appareil (reglages.cfg)

void App::loadSettings() {
    if (dataDir.empty()) return;
    std::ifstream in(dataDir + "/reglages.cfg");
    std::string key;
    auto vel = [](int v) { return std::clamp(v, 1, 127); };
    while (in >> key) {
        if (key == "velocite") { int v = 100; in >> v; for (int& n : noteVel) n = vel(v); }   // une seule pour tout (avant le 27/12/2026)
        else if (key == "velocites") { for (int& n : noteVel) { int v; if (in >> v) n = vel(v); } }
        else if (key == "sortie") {
            int t = -1, o = 0; in >> t >> o;
            if (t >= 0 && t < NTRACKS && o >= 0 && o < Engine::OUT_COUNT) eng.trackOut[t] = o;
            if (t == NTRACKS && o >= 0 && o < Engine::OUT_COUNT) eng.audioOut = o;   // piste audio
        }
        else in.ignore(1 << 16, '\n');
    }
}

void App::saveSettings() {
    if (dataDir.empty()) return;
    if (FILE* f = std::fopen((dataDir + "/reglages.cfg").c_str(), "w")) {
        std::fprintf(f, "velocite %d\nvelocites", noteVel[0]);
        for (int v : noteVel) std::fprintf(f, " %d", v);
        std::fprintf(f, "\n");
        for (int t = 0; t < NTRACKS; t++)
            if (eng.trackOut[t] != Engine::OUT_MASTER) std::fprintf(f, "sortie %d %d\n", t, eng.trackOut[t].load());
        if (eng.audioOut != Engine::OUT_MASTER) std::fprintf(f, "sortie %d %d\n", NTRACKS, eng.audioOut.load());
        std::fclose(f);
    }
}

// ---------------------------------------------------------------- sections

void App::touchMenu(int x, int y) {
    if (touchNav(x, y)) return;
    switch (menuSec) {
        case SEC_SET: touchSetSection(x, y); break;
        case SEC_INST: touchInstSection(x, y); break;
        case SEC_SAMPLES:
            if (card(0).contains(x, y)) { view = V_SAMPLER; scanLibrary(); }
            else if (card(1).contains(x, y) || card(2).contains(x, y)) {
                int t = card(1).contains(x, y) ? 0 : 1;
                instReturn = V_MENU;
                openSamples(t, selSound[t]);
            }
            else if (card(3).contains(x, y)) openDrumSets();
            break;
        case SEC_MIDI:
            for (int i = 0; i < 3; i++) if (midiCard(i).contains(x, y)) { midiTab = i; view = V_MIDI; }
            if (midiCard(3).contains(x, y)) { startLearn(); view = mainView; }   // on attribue sur la Session ou l'Arrangement
            break;
        case SEC_SYS:
            if (Y_SCAN.contains(x, y)) {
                if (!catalog.running()) say("Seulement sur la MPC", 2.f);
                else { catalog.rescan(); say("Recherche de nouveaux samples, en tâche de fond"); }
            } else if (Y_OFF.contains(x, y)) powerButton();
            else if (Y_GAME.contains(x, y)) openGame();
            break;
        default: openSection(menuSec); break;
    }
}

void App::drawMenu() {
    if (menuSec == SEC_SONGS) { openSection(menuSec); drawProjects(); return; }
    if (menuSec == SEC_AUDIO) { openSection(menuSec); drawOuts(); return; }
    drawNav();
    auto bigCard = [&](const Box& b, const std::string& title, const std::string& sub, uint32_t col) {
        cv.focusable(b);
        cv.fill(b, PANEL); cv.fill(b.x, b.y, 8, b.h, col);
        cv.text(b.x + 30, b.y + 26, title, 3, TEXT);
        cv.textFit({b.x + 30, b.y + 58, b.w - 90, 40}, sub, 2, DIM);
        cv.triangleRight(b.x + b.w - 44, b.y + b.h / 2 - 11, 22, DIM);
    };
    auto analysis = [&]() -> std::string {
        if (!catalog.running()) return "Catalogue : seulement sur la MPC";
        int d = 0, n = 0; catalog.progress(d, n);
        return d < n ? "Analyse des samples : " + std::to_string(d) + " sur " + std::to_string(n) + (eng.isPlaying() ? " (attend l'arrêt de la musique)" : "")
                     : std::to_string(n) + " samples classés dans le catalogue";
    };
    switch (menuSec) {
        case SEC_SET: drawSetSection(); break;
        case SEC_INST: drawInstSection(); break;
        case SEC_SAMPLES:
            cv.text(PX + 6, 76, "Samples", 3, TEXT);
            bigCard(card(0), "Enregistrer et découper", "Entrées audio, seuil, découpe, puis sur un pad ou le synthé", 0xED7D31);
            bigCard(card(1), "Changer les sons des Drums", "Catalogue par instrument, style et puissance, carte SD, clé USB", track(0).color);
            bigCard(card(2), "Changer les sons des Percus", "Les mêmes sources, pour les 16 pads de percussions", track(1).color);
            bigCard(card(3), "Créer un DrumSet", "Une batterie de 32 sons dans un seul fichier, pour tous tes morceaux", 0xFFD23F);
            cv.text(PX + 6, 618, analysis(), 2, DIM);
            break;
        case SEC_MIDI:
            cv.text(PX + 6, 76, "MIDI", 3, TEXT);
            bigCard(midiCard(0), "Entrées et sorties", "Appareil et canal de chaque piste", 0x4FD1C5);
            bigCard(midiCard(1), "Pédales", "Ce que fait chaque footswitch", 0x4FD1C5);
            bigCard(midiCard(2), "Attributions", "Boutons et potards déjà appris", 0x4FD1C5);
            bigCard(midiCard(3), "Apprendre", "Toucher un réglage, bouger un bouton", 0x4FC3F7);
            drawDevices(770, 128, 500);
            break;
        case SEC_SYS: {
            cv.text(PX + 6, 76, "Système", 3, TEXT);
            auto line = [&](int i, const std::string& name, const std::string& val) {
                Box b{PX, 124 + i * 84, PW, 76};
                cv.fill(b, PANEL);
                cv.text(b.x + 24, b.y + 27, name, 3, DIM);
                cv.textFit({b.x + 330, b.y + 4, b.w - 350, b.h - 8}, val, 3, TEXT);
            };
            line(0, "JossLink", "Version du " JL_STR(JOSSLINK_DATE));
            line(1, "Morceaux", std::to_string(projectList.size()) + " enregistrés" + (freeSpace(dataDir).empty() ? "" : ", " + freeSpace(dataDir)));
            line(2, "Samples", analysis());
            line(3, "Akai", "Son logiciel se choisit à l'allumage de la MPC");
            menuButton(Y_SCAN, "Chercher de nouveaux samples", false, 2);
            menuButton(Y_OFF, "Éteindre la MPC…", false, 3);
            menuButton(Y_GAME, "Jouer à Josskanoïd", false, 3);
            cv.text(PX + 6, 760, "Une création de Jean-JC", 2, DIM);
            break;
        }
        default: break;
    }
}

// ---------------------------------------------------------------- Instruments

void App::touchInstSection(int x, int y) {
    for (int t = 0; t < NTRACKS; t++) {
        if (instName(t).contains(x, y)) { selTrack = t; instReturn = V_MENU; view = V_INST; return; }
        Box v = instVol(t);
        if (Box{v.x - 8, v.y - 20, v.w + 16, v.h + 40}.contains(x, y)) { drag = D_MENUVOL; dragParam = t; moveMenuVol(x); return; }
        int d = instVelM(t).contains(x, y) ? -5 : instVelP(t).contains(x, y) ? 5 : 0;
        if (d) { noteVel[t] = std::clamp(noteVel[t] + d, 1, 127); saveSettings(); return; }
        if (instOut(t).contains(x, y)) {
            std::vector<std::string> items;
            for (int o = 0; o < Engine::OUT_COUNT; o++)
                items.push_back(std::string(eng.trackOut[t] == o ? "▶ " : "   ") + (o == 0 ? "Master (1-2)" : std::string(Engine::outName(o)) + (o <= 2 ? "  stéréo" : "  mono")));
            askList("Sortie de " + track(t).name, items, [this, t](int o) { eng.trackOut[t] = o; saveSettings(); });
            return;
        }
    }
    if (I_MASTER.contains(x, y)) openBus(false);
}

void App::moveMenuVol(int x) {
    Box v = instVol(dragParam);
    setParamValue(VOL_IDX - dragParam, dsp::clampf((float)(x - v.x) / v.w, 0.f, 1.f));
}

void App::drawInstSection() {
    cv.text(PX + 6, 76, "Instruments", 3, TEXT);
    cv.text(PX + 240, 112, "Volume", 2, DIM);
    cv.text(PX + 510, 112, "Vélocité des notes", 2, DIM);
    cv.text(PX + 800, 112, "Sortie", 2, DIM);
    for (int t = 0; t < NTRACKS; t++) {
        const Track& tr = track(t);
        Box b = instRow(t);
        cv.fill(b, PANEL); cv.fill(b.x, b.y, 8, b.h, tr.color);
        cv.focusable(instName(t));
        cv.text(b.x + 26, b.y + 24, tr.name, 3, tr.mute ? DIM : TEXT);
        cv.text(b.x + 26, b.y + 56, tr.mute ? "coupée" : tr.isKit() ? "64 pads" : tr.type == T_BASS ? "Basse acide" : "Synthé", 2, DIM);
        cv.text(b.x + 26, b.y + 88, "Régler le son ▶", 2, tr.color);
        Box g = instVol(t);
        int vol = (int)std::lround(tr.volume * 100);
        cv.focusable(g, VOL_IDX - t);
        cv.fill(g, 0x161616); cv.fill(g.x, g.y, (int)(g.w * tr.volume), g.h, tr.color); cv.frame(g, LINE);
        if (tr.volume > 0.3f) cv.text(g.x + 12, g.y + 20, std::to_string(vol), 3, DARK);
        else cv.text(g.x + g.w - 60, g.y + 20, std::to_string(vol), 3, TEXT);
        menuButton(instVelM(t), "-", false, 4);
        menuButton(instVelP(t), "+", false, 4);
        Box m = instVelM(t);
        cv.textCentered({m.x + m.w, m.y, instVelP(t).x - m.x - m.w, m.h}, std::to_string(noteVel[t]), 4, TEXT);
        menuButton(instOut(t), eng.trackOut[t] == 0 ? "Master" : Engine::outName(eng.trackOut[t]), false, 3);
    }
    cv.fill(I_MASTER, PANEL); cv.fill(I_MASTER.x, I_MASTER.y, 8, I_MASTER.h, DIM);
    cv.focusable(I_MASTER);
    cv.text(I_MASTER.x + 26, I_MASTER.y + 31, "Master", 3, TEXT);
    cv.text(I_MASTER.x + 240, I_MASTER.y + 35, eng.master.params[MasterBus::ON].index() == 1 ? "Compresseur et EQ : actifs" : "Compresseur et EQ : coupés", 2, DIM);
    cv.text(I_MASTER.x + 830, I_MASTER.y + 31, "Régler ▶", 3, TEXT);
    cv.text(PX + 6, 758, "Volume : ce morceau. Vélocité (notes posées sur la grille) et sortie : tous.", 2, DIM);
}

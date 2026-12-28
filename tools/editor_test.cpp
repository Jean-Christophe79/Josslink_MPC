// Test sans fenêtre des gestes du séquenceur : ouvrir un clip, poser / enlever un pas, vélocité,
// peindre, nombre de mesures, défilement des lignes, niveau d'un son, mesure suivante par glissement.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <cstdio>
#include "../core/app.h"

static int fails = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "ÉCHEC", what);
    if (!ok) fails++;
}

static const Note* find(const Clip& c, int pitch, int step) {
    for (auto& n : c.notes) if (n.pitch == pitch && n.tick == step * STEP) return &n;
    return nullptr;
}

int main() {
    Engine e;
    e.setSampleRate(48000);
    App app(e);
    app.skipBoot();
    Song& s = e.song;
    auto tap = [&](int x, int y) { app.touchDown(x, y); app.update(0.02f); app.touchUp(x, y); };

    auto dtap = [&](int x, int y) { tap(x, y); app.update(0.1f); tap(x, y); };
    auto hold = [&](int x, int y) { app.touchDown(x, y); for (int i = 0; i < 30; i++) app.update(0.02f); app.touchUp(x, y); };
    auto clipXY = [](int t, int sc, int& x, int& y) { x = 10 + t * 256 + 150; y = 124 + sc * 111 + 50; };
    int x, y;
    // Hauteur d'un article du menu (le menu remonte pour tenir dans l'écran)
    auto menuY = [](int sc, int item) { int y0 = std::min(124 + sc * 111 + 103 / 2, 795 - 9 * 58 - 50); return y0 + 46 + 20 + item * 58; };

    // Un seul toucher sélectionne, sans ouvrir ni créer
    clipXY(0, 2, x, y);
    tap(x, y);
    check(!s.tracks[0].clips[2].exists, "un toucher sur une case vide ne crée rien");
    // Appui long sur Beat 1 : menu ; Copier, puis Coller dans la case vide de la scène 3
    clipXY(0, 0, x, y);
    hold(x, y);
    int mx = 10 + 40 + 8 + 10;
    tap(mx, menuY(0, 1));                                        // Copier
    clipXY(0, 2, x, y);
    hold(x, y);
    tap(mx, menuY(2, 3));          // Coller
    check(s.tracks[0].clips[2].exists && s.tracks[0].clips[2].notes.size() == s.tracks[0].clips[0].notes.size(),
          "appui long : copier puis coller un clip");
    // Dupliquer la scène 3 → scène 4
    hold(x, y);
    tap(mx, menuY(2, 4));
    check(s.tracks[0].clips[3].exists, "dupliquer va dans la case libre suivante");
    // Supprimer la scène 4
    clipXY(0, 3, x, y);
    hold(x, y);
    tap(mx, menuY(3, 8));
    check(!s.tracks[0].clips[3].exists, "supprimer");
    // Coller interdit d'une batterie vers la basse
    clipXY(2, 5, x, y);
    hold(x, y);
    tap(10 + 2 * 256 + 58, 124 + 5 * 111 + 103 / 2 + 20);         // (menu remonté, on touche à côté : ferme)
    check(!s.tracks[2].clips[5].exists, "pas de collage batterie → basse");
    // Couper le clip de la scène 3, puis double toucher la case vide : nouveau clip d'une mesure, séquenceur ouvert
    clipXY(0, 2, x, y);
    hold(x, y);
    tap(mx, menuY(2, 2));
    check(!s.tracks[0].clips[2].exists, "couper vide la case");
    dtap(x, y);
    const Clip& c = s.tracks[0].clips[2];
    check(c.exists && c.len == BAR && c.notes.empty(), "double toucher : nouveau clip d'une mesure dans le séquenceur");

    // Grille batterie : x0 = 252, cellule = 54 ; lignes de 104 px à partir de y = 116
    auto cellX = [](int step) { return 252 + step * 54 + 27; };
    auto rowY = [](int row) { return 116 + row * 104 + 50; };
    tap(cellX(4), rowY(1));
    check(find(c, 1, 4) && find(c, 1, 4)->vel == 100, "toucher une case vide pose une note (vélocité 100)");
    tap(cellX(4), rowY(1));
    check(!find(c, 1, 4), "toucher la note l'enlève");

    // Appui long puis glisser vers le haut : vélocité
    tap(cellX(0), rowY(0));
    app.touchDown(cellX(0), rowY(0));
    for (int i = 0; i < 30; i++) app.update(0.02f);   // 0,6 s immobile
    app.touchMove(cellX(0), rowY(0) + 120);           // vers le bas = moins fort
    int v = find(c, 0, 0) ? find(c, 0, 0)->vel : -1;
    app.touchUp(cellX(0), rowY(0) + 120);
    check(v > 0 && v < 100 && find(c, 0, 0), "appui long + glisser vers le bas baisse la vélocité, la note reste");

    // Peindre une ligne de 4 pas en glissant lentement
    app.touchDown(cellX(8), rowY(2));
    for (int st = 9; st <= 11; st++) { app.update(0.15f); app.touchMove(cellX(st), rowY(2)); }
    app.update(0.15f);
    app.touchUp(cellX(11), rowY(2));
    check(find(c, 2, 8) && find(c, 2, 9) && find(c, 2, 10) && find(c, 2, 11), "glisser peint plusieurs pas");

    // Nombre de mesures
    tap(600, 84);
    check(c.len == 2 * BAR, "bouton 2 mesures");
    // Glissement rapide vers la gauche : mesure 2, et rien n'est peint
    size_t before = c.notes.size();
    app.touchDown(cellX(12), rowY(3));
    app.update(0.05f);
    app.touchMove(cellX(2), rowY(3));
    app.update(0.05f);
    app.touchUp(cellX(2), rowY(3));
    tap(cellX(0), rowY(3));
    check(c.notes.size() == before + 1 && find(c, 3, 16), "glissement rapide = mesure 2 (la note suivante va au pas 17)");

    // Défilement : glisser la colonne des noms vers le haut fait apparaître les sons 7 à 12
    app.touchDown(100, rowY(5));
    app.update(0.05f);
    app.touchMove(100, rowY(5) - 624);
    app.touchUp(100, rowY(5) - 624);
    tap(cellX(5), rowY(0));
    check(find(c, 6, 21) != nullptr, "défilement : la première ligne visible devient le son 7");

    // Niveau d'un son : glisser le nom vers la gauche
    auto* dk = dynamic_cast<DrumKit*>(s.tracks[0].inst.get());
    app.touchDown(200, rowY(1));
    app.update(0.05f);
    app.touchMove(20, rowY(1));
    app.touchUp(20, rowY(1));
    check(dk && dk->levelDb[7] < 0, "glisser le nom vers la gauche baisse le niveau du son");

    // Retour à la session, réglages de la basse
    tap(60, 84);
    tap(10 + 2 * 256 + 100, 80);
    check(app.screen().width() == 1280, "réglages de la basse ouverts");
    tap(60, 84);

    // Basse : une note posée puis glissée s'allonge
    dtap(10 + 2 * 256 + 150, 124 + 3 * 111 + 50);
    const Clip& b = s.tracks[2].clips[3];
    app.touchDown(126 + 2 * 62 + 30, 116 + 4 * 52 + 20);
    app.update(0.2f);
    app.touchMove(126 + 5 * 62 + 30, 116 + 4 * 52 + 20);
    app.update(0.2f);
    app.touchUp(126 + 5 * 62 + 30, 116 + 4 * 52 + 20);
    check(b.notes.size() == 1 && b.notes[0].tick == 2 * STEP && b.notes[0].len == 4 * STEP, "basse : note de 4 pas en glissant");

    // Basse : une note déjà posée, prise par sa fin (dernière case) et glissée vers la gauche, se raccourcit
    app.touchDown(126 + 5 * 62 + 30, 116 + 4 * 52 + 20);
    app.update(0.2f);
    app.touchMove(126 + 3 * 62 + 30, 116 + 4 * 52 + 20);
    app.update(0.2f);
    app.touchUp(126 + 3 * 62 + 30, 116 + 4 * 52 + 20);
    check(b.notes.size() == 1 && b.notes[0].len == 2 * STEP, "basse : note prise par sa fin, raccourcie à 2 pas");

    // Basse : la même note prise par son début et glissée : elle se déplace (2 pas à droite, 1 ligne plus bas)
    {
        int p0 = b.notes[0].pitch;
        app.touchDown(126 + 2 * 62 + 20, 116 + 4 * 52 + 20);
        app.update(0.1f);
        app.touchMove(126 + 3 * 62 + 20, 116 + 5 * 52 + 20);
        app.update(0.1f);
        app.touchMove(126 + 4 * 62 + 20, 116 + 5 * 52 + 20);
        app.update(0.3f);
        app.touchUp(126 + 4 * 62 + 20, 116 + 5 * 52 + 20);
        check(b.notes.size() == 1 && b.notes[0].tick == 4 * STEP && b.notes[0].len == 2 * STEP && b.notes[0].pitch == p0 - 1,
              "basse : note déplacée de 2 pas et d'un demi-ton, longueur gardée");
    }

    // Basse : jamais deux notes en même temps
    {
        auto X = [](int st) { return 126 + st * 62 + 20; };
        auto Y = [](int r) { return 116 + r * 52 + 20; };
        auto drag = [&](int s0, int r0, int s1, int r1) {
            app.touchDown(X(s0), Y(r0)); app.update(0.2f);
            app.touchMove(X(s1), Y(r1)); app.update(0.2f); app.touchUp(X(s1), Y(r1));
        };
        auto at = [&](int st) -> const Note* { for (auto& n : b.notes) if (n.tick == st * STEP) return &n; return nullptr; };
        s.tracks[2].clips[3].notes.clear();
        drag(0, 3, 7, 3);                                    // une note de 8 pas
        tap(X(4), Y(5));                                     // une autre posée au milieu
        check(b.notes.size() == 2 && at(0) && at(0)->len == 4 * STEP && at(4), "basse : une note posée sur une longue la raccourcit");
        tap(X(8), Y(3)); drag(4, 5, 10, 5);                  // allonger : bloquée par la suivante
        app.touchDown(X(4) + 30, Y(5)); app.update(0.2f); app.touchMove(X(10), Y(5)); app.update(0.2f); app.touchUp(X(10), Y(5));
        bool over = false;
        for (auto& n : b.notes) { int g = bassGap(b, n); over |= g && n.len > g; }
        check(!over, "basse : allonger ou déplacer ne crée pas de recouvrement");
        // Slide : toucher sous le corps d'une note longue
        s.tracks[2].clips[3].notes.clear();
        drag(0, 3, 3, 3); tap(X(4), Y(5));
        int ys = 116 + 10 * 52 + 4 + 2;
        while (ys < 116 + 10 * 52 + 200 && !at(0)->slide) { bool ac = at(0)->accent; tap(X(2), ys); if (at(0)->accent != ac) tap(X(2), ys); ys += 20; }
        check(at(0)->slide && !at(0)->accent, "basse : slide touché au milieu d'une note longue");
    }

    // Potentiomètres sur la batterie : ils règlent le dernier son touché au pad
    tap(60, 84);                                  // retour en Session
    tap(10 + 100, 80); tap(60, 84);               // réglages Drums puis retour : piste Drums sélectionnée
    app.padDown(0, 100); app.padUp(0);
    // Le bouton est physiquement à 100, le réglage à 0,5 : tourner part de 0,5, sans saut.
    app.knobAbs(0, 100);
    check(dk->soundParam[0][0] == 0.5f, "Q-Link : le premier message ne fait pas sauter la valeur");
    app.knobAbs(0, 110);
    check(std::fabs(dk->soundParam[0][0] - (0.5f + 0.5f * 10 / 27.f)) < 1e-4f, "Q-Link : part de la valeur en cours, en proportion de la course restante");
    for (int v = 111; v <= 127; v++) app.knobAbs(0, v);
    check(dk->soundParam[0][0] == 1.f, "Q-Link : en butée (127), le réglage est pile à 100 %");
    app.knobAbs(0, 40);   // redescendre : en proportion jusqu'à 0
    app.knobAbs(0, 0);
    check(dk->soundParam[0][0] == 0.f, "Q-Link : en butée (0), le réglage est pile à 0 %");
    app.knobAbs(0, 127);
    check(dk->soundParam[0][0] == 1.f, "pad Kick touché : potentiomètre du haut = Accord du kick, d'un bout à l'autre");
    app.padDown(1, 100); app.padUp(1);
    app.knobAbs(3, 64);
    for (int v = 63; v >= 0; v--) app.knobAbs(3, v);
    for (int i = 0; i < 10; i++) app.knobAbs(3, 0);
    check(dk->soundParam[1][3] == 0.f && dk->soundParam[0][3] == 0.5f, "pad Snare : 4e potentiomètre = Timbre de la snare seulement");
    check(std::string(dk->soundParamName(0, 3)) == "Descente" && std::string(dk->soundParamName(0, 4)) == "Vitesse", "kick : Descente et Vitesse");

    // Réglages extrêmes : aucun son ne doit exploser ni donner de NaN
    bool sane = true;
    std::vector<float> buf(2 * 512);
    for (float v : {0.f, 1.f}) {
        for (int t = 0; t < 2; t++) {
            auto* kit = dynamic_cast<DrumKit*>(s.tracks[t].inst.get());
            for (int i = 0; i < 16; i++) for (int k = 0; k < DrumKit::SOUND_PARAMS; k++) kit->soundParam[i][k] = v;
            for (int i = 0; i < 16; i++) {
                e.liveNoteOn(t, i, 127);
                for (int b2 = 0; b2 < 20; b2++) {
                    e.render(buf.data(), 512);
                    for (float x2 : buf) if (!std::isfinite(x2) || std::fabs(x2) > 4.f) sane = false;
                }
            }
        }
    }
    check(sane, "réglages extrêmes des 32 sons : pas de NaN ni de saturation folle");

    // Lancer une scène à l'arrêt : la lecture démarre
    e.stop(); e.stop();
    tap(1080, 124 + 2 * 111 + 50);                        // ▶ de la scène 3
    check(e.isPlaying() && e.playingClip(0) == 2, "scène lancée à l'arrêt : la lecture démarre");
    e.stop(); e.stop();
    tap(10 + 30, 124 + 50);                               // ▶ du clip Drums scène 1
    check(e.isPlaying() && e.playingClip(0) == 0, "clip lancé à l'arrêt : la lecture démarre");
    e.stop(); e.stop();

    // Molette : en Session, 1er cran = montrer ; 17 crans plus loin = ▶ de la scène 1 ; appui = lancer
    app.render();
    app.wheel(1);
    for (int i = 0; i < 17; i++) app.wheel(1);
    app.wheelPush(true); app.wheelPush(false);
    check(e.isPlaying() && e.playingClip(1) == 0, "molette : ▶ de la scène 1 choisi et lancé");
    e.stop(); e.stop();
    // Réglages des Percus (l'en-tête Drums ouvre le Drum Buss) : le 1er curseur, appui puis 5 crans = +5 %
    tap(10 + 256 + 100, 80);
    app.render();
    auto* kit0 = dynamic_cast<DrumKit*>(s.tracks[1].inst.get());
    auto snapshot = [&]() { float sum = s.tracks[1].volume; for (auto& p : kit0->params) sum += p.value; for (int n = 0; n < 16; n++) sum += kit0->levelDb[n]; return sum; };
    float before2 = snapshot();
    app.wheel(1);                                         // Retour → 1er curseur
    app.wheelPush(true); app.wheelPush(false);            // réglage
    for (int i = 0; i < 5; i++) app.wheel(1);
    app.wheelPush(true); app.wheelPush(false);            // fini
    app.wheel(1);
    app.render();
    float after = snapshot();
    check(std::fabs(after - before2) > 0.01f, "molette : un curseur réglé");
    std::printf("   (%.3f → %.3f)\n", before2, after);

    // Annuler / rétablir : ajouter deux notes, annuler deux fois, rétablir une fois
    {
        Clip& c0 = s.tracks[0].clips[0];
        app.update(0.3f);
        size_t n0 = c0.notes.size();
        { Note n; n.tick = 5 * STEP; n.pitch = 7; c0.notes.push_back(n); }
        app.update(0.3f);
        { Note n; n.tick = 9 * STEP; n.pitch = 7; c0.notes.push_back(n); }
        app.update(0.3f);
        app.button(Btn::UNDO);
        check(s.tracks[0].clips[0].notes.size() == n0 + 1, "UNDO : la dernière note ajoutée est retirée");
        app.button(Btn::UNDO);
        check(s.tracks[0].clips[0].notes.size() == n0, "UNDO encore : la précédente aussi");
        app.setShift(true); app.button(Btn::UNDO); app.setShift(false);
        check(s.tracks[0].clips[0].notes.size() == n0 + 1, "SHIFT + UNDO : rétablie");
        float bpm0 = s.bpm;
        s.bpm = bpm0 + 10;
        app.update(0.3f);
        app.button(Btn::UNDO);
        check(s.bpm == bpm0, "UNDO : le tempo revient");
    }

    std::printf(fails ? "\n%d échec(s)\n" : "\ntout est bon\n", fails);
    return fails ? 1 : 0;
}

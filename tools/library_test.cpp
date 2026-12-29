// Test de la bibliothèque et de l'arrangement : mode morceau, setlist qui enchaîne, clips enregistrés et
// rechargés, renommer / supprimer (corbeille), ancien projet sans arrangement.
// Usage : library_test <dossier vide>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include "../core/app.h"
#include "../core/library.h"
#include "../core/project.h"

static int fails = 0;
static void check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok  " : "ÉCHEC", what.c_str()); if (!ok) fails++; }
static std::string slurp(const std::string& p) { std::ifstream f(p); std::stringstream s; s << f.rdbuf(); return s.str(); }

// Joue l'audio pendant secs secondes (et fait tourner l'interface).
static void run(Engine& e, App& app, float secs) {
    std::vector<float> buf(512 * 2);
    int blocks = (int)(secs * 48000 / 512);
    for (int i = 0; i < blocks; i++) { e.render(buf.data(), 512); if (i % 8 == 0) app.update(512 * 8 / 48000.f); }
}

int main(int argc, char** argv) {
    if (argc < 2) return 1;
    std::string dir = argv[1];
    // 1. Ancien projet (sans ligne arr) : se relit avec un arrangement vide, et le fichier ne change pas.
    {
        Song s; makeDemoSong(s);
        std::string text = projectText(s);
        check(text.find("\narr") == std::string::npos, "pas de ligne « arr » quand l'arrangement est vide (fichier comme avant)");
        s.arrangement = {0, 0, 1, 2};
        std::string t2 = projectText(s);
        Song s2; makeDemoSong(s2);
        restoreProjectText(s2, t2);
        check(s2.arrangement == std::vector<int>({0, 0, 1, 2}), "arrangement relu");
        restoreProjectText(s2, text);
        check(s2.arrangement.empty(), "ancien projet : arrangement vide");
    }
    // 2. Mode morceau : scène 0 (1 mesure) deux fois puis scène 1, puis arrêt.
    {
        Engine e; e.setSampleRate(48000);
        App app(e, ""); app.skipBoot();
        {
            std::lock_guard<std::recursive_mutex> lk(e.mtx);
            for (auto& tr : e.song.tracks) for (int s = 0; s < NSCENES; s++) { tr.clips[s] = Clip(); }
            Clip c; c.exists = true; c.len = BAR; c.notes.push_back(Note());
            e.song.tracks[0].clips[0] = c;
            e.song.tracks[0].clips[1] = c;
            e.song.tracks[2].clips[1] = c; e.song.tracks[2].clips[1].notes[0].pitch = 40;
            e.song.bpm = 240;   // 1 mesure = 1 s
            e.song.arrangement = {0, 0, 1};
        }
        e.playSong(0);
        run(e, app, 0.5f);
        check(e.songMode() && e.songEntry() == 0 && e.playingClip(0) == 0 && e.playingClip(2) == -1, "bloc 1 : scène 1 (basse muette)");
        run(e, app, 1.0f);
        check(e.songEntry() == 1, "bloc 2 : encore la scène 1");
        run(e, app, 1.0f);
        check(e.songEntry() == 2 && e.playingClip(2) == 1, "bloc 3 : scène 2, la basse entre");
        int64_t st = e.songTick();
        check(st > 2 * BAR && st < 3 * BAR, "position dans le morceau : " + std::to_string(st));
        run(e, app, 1.2f);
        check(!e.isPlaying() && !e.songMode(), "fin de l'arrangement : arrêt");
        e.playSong(2);
        run(e, app, 0.3f);
        check(e.songEntry() == 2 && e.songTick() >= 2 * BAR, "jouer depuis le bloc 3");
        e.launchClip(0, 0);
        check(!e.songMode(), "lancer un clip à la main quitte le mode morceau");
        e.stop();
    }
    // 2b. Arrangement : appui long + glisser déplace un bloc ; appui long sans bouger = menu.
    {
        Engine e; e.setSampleRate(48000);
        App app(e, ""); app.skipBoot();
        {
            std::lock_guard<std::recursive_mutex> lk(e.mtx);
            for (auto& tr : e.song.tracks) for (auto& c : tr.clips) c = Clip();
            e.song.arrangement = {0, 1, 2};   // 3 blocs d'une mesure : 120 px chacun à partir de x = 180
        }
        app.touchDown(1000, 20); app.touchUp(1000, 20);   // ARRANGEMENT
        app.touchDown(240, 230);
        for (int i = 0; i < 35; i++) app.update(0.02f);
        for (int x = 250; x <= 480; x += 10) app.touchMove(x, 230);
        app.touchUp(480, 230);
        check(e.song.arrangement == std::vector<int>({1, 2, 0}), "appui long + glisser : le bloc 1 passe au bout");
        app.touchDown(180 + 60, 200 + 76 + 30);           // bloc « scène 2 », maintenant le 1er
        for (int i = 0; i < 35; i++) app.update(0.02f);
        app.touchUp(180 + 60, 200 + 76 + 30);
        app.touchDown(400, 160 + 4 * 66 + 30); app.touchUp(400, 160 + 4 * 66 + 30);   // menu : Supprimer
        check(e.song.arrangement == std::vector<int>({2, 0}), "appui long sans bouger : menu (supprimer)");
        // Zoom : un bloc d'une mesure fait 120 px ; « Zoom + » → 180 px, le bouton − de la MPC → 120 px.
        app.touchDown(1200, 735); app.touchUp(1200, 735);
        int zy = 200 + 2 * 76 + 30;   // ligne de la scène 3 (1er bloc)
        app.touchDown(180 + 150, zy); app.touchUp(180 + 150, zy);     // au-delà de 120 px : encore le bloc 1
        app.update(0.05f);
        app.touchDown(180 + 150, zy); app.touchUp(180 + 150, zy);
        { std::string a; for (int v : e.song.arrangement) a += std::to_string(v) + " "; std::printf("   arrangement : %s\n", a.c_str()); }
        check(e.song.arrangement == std::vector<int>({0}), "zoom + : le bloc s'élargit (double toucher à 150 px le supprime)");
        app.button(Btn::MINUS);
        check(app.buttonLit(Btn::MINUS), "boutons − / + allumés dans l'Arrangement (zoom)");
    }
    // 2c. Signature rythmique : 7/8 = 14 doubles-croches par mesure.
    {
        Song s; makeDemoSong(s);
        int before = s.tracks[0].clips[0].len / BAR;
        s.setSignature(7, 8);
        check(s.barTicks() == 7 * PPQ / 2 && s.stepsPerBar() == 14, "7/8 : 14 pas par mesure");
        check(s.tracks[0].clips[0].len == before * s.barTicks(), "changer de signature : le clip garde son nombre de mesures");
        std::string t = projectText(s);
        check(t.find("sig 7 8\n") != std::string::npos, "signature écrite dans le projet");
        Song s2; makeDemoSong(s2);
        restoreProjectText(s2, t);
        check(s2.sigNum == 7 && s2.sigDen == 8 && projectText(s2) == t, "signature relue");
        Song s3; makeDemoSong(s3);
        restoreProjectText(s3, t.substr(0, t.find("sig")) + t.substr(t.find('\n', t.find("sig")) + 1));
        check(s3.sigNum == 4 && s3.sigDen == 4, "sans ligne sig : 4/4 (anciens projets)");
        s.setSignature(4, 4);
        check(s.tracks[0].clips[0].len == before * BAR, "retour en 4/4 : longueurs d'origine");
    }
    {
        Engine e; e.setSampleRate(48000);
        App app(e, ""); app.skipBoot();
        {
            std::lock_guard<std::recursive_mutex> lk(e.mtx);
            e.song.bpm = 240;
            e.song.setSignature(5, 4);   // mesure = 5 noires = 1,25 s à 240
            for (auto& tr : e.song.tracks) for (auto& c : tr.clips) c = Clip();
            Clip c; c.exists = true; c.len = e.song.barTicks();
            e.song.tracks[0].clips[0] = c; e.song.tracks[0].clips[1] = c;
        }
        e.launchClip(0, 0); e.play();
        run(e, app, 0.3f);
        e.launchClip(0, 1);
        run(e, app, 0.8f);   // 1,1 s : encore la 1re mesure de 5 temps
        check(e.playingClip(0) == 0, "5/4 : le clip lancé attend la fin de la mesure de 5 temps");
        run(e, app, 0.3f);   // 1,4 s
        check(e.playingClip(0) == 1, "5/4 : il part sur le temps 1 suivant");
        e.stop();
        // Grille en 7/8 : 14 colonnes ; toucher la dernière pose une note au pas 14.
        {
            std::lock_guard<std::recursive_mutex> lk(e.mtx);
            e.song.setSignature(7, 8);
            e.song.tracks[0].clips[0].notes.clear();
        }
        app.touchDown(800, 20); app.touchUp(800, 20);   // SESSION
        for (int k = 0; k < 2; k++) { app.touchDown(10 + 150, 124 + 50); app.touchUp(10 + 150, 124 + 50); app.update(0.1f); }
        int gx = 10 + 236 + 6, cw = (1130 - 8 - gx) / 14;
        app.touchDown(gx + 13 * cw + cw / 2, 116 + 10); app.touchUp(gx + 13 * cw + cw / 2, 116 + 10);
        auto& notes = e.song.tracks[0].clips[0].notes;
        check(notes.size() == 1 && notes[0].tick == 13 * STEP, "grille 7/8 : 14 colonnes, la dernière = pas 14");
    }
    // 2c bis. Basse : réglage du glissé
    {
        auto play = [](float slide) {
            AcidBass b; b.setSampleRate(48000);
            b.params[AcidBass::SLIDE].value = slide;
            std::vector<float> out(48000 / 2, 0.f);
            b.noteOn(40, 1.f, false, true);
            b.render(out.data(), 4800);
            b.noteOn(52, 1.f, false, false);   // liée à la précédente : glisse
            b.render(out.data() + 4800, (int)out.size() - 4800);
            return out;
        };
        AcidBass d;
        check(d.valueText(AcidBass::SLIDE) == "275 ms", "basse : glissé d'origine par défaut (" + d.valueText(AcidBass::SLIDE) + ")");
        d.params[AcidBass::SLIDE].value = 0; check(d.valueText(AcidBass::SLIDE) == "Aucun", "basse : glissé à 0 = Aucun");
        d.params[AcidBass::SLIDE].value = 1; check(d.valueText(AcidBass::SLIDE) == "1000 ms", "basse : glissé au maximum = 1 s");
        auto a = play(0.f), b = play(0.72f), c = play(1.f);
        bool sameStart = std::equal(a.begin(), a.begin() + 4800, b.begin());
        check(sameStart && a != b && b != c, "basse : le glissé change la montée entre deux notes liées");
        // Notes qui se touchent, sans slide : le volume retombe (4 ms) puis une nouvelle attaque repart
        {
            AcidBass t; t.setSampleRate(48000);
            const int N = 12000;
            std::vector<float> o(N * 2, 0.f);
            t.noteOn(33, 1, false, false); t.render(o.data(), N);
            t.noteOff(33); t.noteOn(34, 1, false, false); t.render(o.data() + N, N);
            float before = 0, dip = 1, after = 0;
            for (int i = N - 960; i < N; i++) before = std::max(before, std::fabs(o[i]));
            for (int i = N + 170; i < N + 200; i++) dip = std::min(dip, std::fabs(o[i])) , dip = std::max(dip, 0.f);
            float dipPeak = 0; for (int i = N + 150; i < N + 200; i++) dipPeak = std::max(dipPeak, std::fabs(o[i]));
            for (int i = N + 200; i < N + 2400; i++) after = std::max(after, std::fabs(o[i]));
            char m[140]; std::snprintf(m, sizeof m, "basse : notes qui se touchent → creux puis nouvelle attaque (%.2f → %.3f → %.2f)", before, dipPeak, after);
            check(dipPeak < 0.1f * after && after > before, m);
        }
        Song s1; makeDemoSong(s1);
        static_cast<AcidBass*>(s1.tracks[2].inst.get())->params[AcidBass::SLIDE].value = 0.2f;
        std::string t = projectText(s1), old;
        { std::istringstream in(t); std::string l; while (std::getline(in, l)) if (l != "param 6 0.2") old += l + "\n"; }
        Song s2; makeDemoSong(s2); restoreProjectText(s2, t);
        auto* b2 = static_cast<AcidBass*>(s2.tracks[2].inst.get());
        check(std::fabs(b2->params[AcidBass::SLIDE].value - 0.2f) < 1e-6, "basse : glissé enregistré avec le morceau");
        restoreProjectText(s2, old);
        check(b2->params[AcidBass::SLIDE].value == AcidBass::SLIDE_DEFAULT, "basse : ancien morceau sans glissé → valeur d'origine");
    }
    // 2d. Piste master (Drum Buss de JossLink)
    {
        auto render = [](Engine& e, float secs) {
            std::vector<float> out((size_t)(secs * 48000) * 2);
            for (size_t i = 0; i < out.size() / 2; i += 256) e.render(&out[i * 2], (int)std::min<size_t>(256, out.size() / 2 - i));
            return out;
        };
        auto stats = [](const std::vector<float>& v, double& rms, float& peak, bool& bad) {
            double s2 = 0; peak = 0; bad = false;
            for (float x : v) { if (!std::isfinite(x)) bad = true; s2 += x * x; peak = std::max(peak, std::fabs(x)); }
            rms = 20 * std::log10(std::sqrt(s2 / v.size()) + 1e-12);
        };
        Engine a, b; a.setSampleRate(48000); b.setSampleRate(48000);
        a.launchScene(0); a.play(); b.launchScene(0); b.play();
        auto x = render(a, 3), y = render(b, 3);
        check(x == y, "master coupé : la sortie ne change pas");
        Engine c; c.setSampleRate(48000);
        auto& P = c.master.params;
        P[MasterBus::ON].value = 1; P[MasterBus::DRIVE].value = 0.6f; P[MasterBus::COMP_AMT].value = 1.f;
        P[MasterBus::BOOM].value = 0.5f; P[MasterBus::LOW].value = 0.7f; P[MasterBus::DAMP].value = 0.6f; P[MasterBus::TRANS].value = 0.8f;
        c.launchScene(0); c.play();
        auto z = render(c, 3);
        double r1, r2; float p1, p2; bool bad1, bad2;
        stats(x, r1, p1, bad1); stats(z, r2, p2, bad2);
        char line[160];
        std::snprintf(line, sizeof line, "master actif : sans NaN ni saturation (%.1f → %.1f dBFS, crête %.2f), compresseur %.1f dB",
                      r1, r2, p2, (float)c.master.gainReductionDb);
        check(!bad2 && p2 <= 1.0f && std::fabs(r2 - r1) < 12 && c.master.gainReductionDb < -0.5f, line);
        // Drum Buss sur la piste Drums seule, enregistré avec le morceau
        {
            Engine d; d.setSampleRate(48000);
            auto& B = d.song.drumBus.params;
            B[MasterBus::ON].value = 1; B[MasterBus::DRIVE].value = 0.8f; B[MasterBus::BOOM].value = 0.6f; B[MasterBus::TRANS].value = 0.9f;
            d.launchScene(0); d.play();
            auto w = render(d, 3);
            double r3; float p3; bool bad3;
            stats(w, r3, p3, bad3);
            check(!bad3 && p3 <= 1.0f && w != x, "Drum Buss actif : le son change, sans NaN ni saturation (crête " + std::to_string(p3).substr(0, 4) + ")");
            std::string t = projectText(d.song);
            Song s2; makeDemoSong(s2);
            restoreProjectText(s2, t);
            check(t.find("\nbus 1 0.8\n") != std::string::npos && s2.drumBus.params[MasterBus::DRIVE].value == 0.8f, "Drum Buss enregistré avec le morceau");
            Song s3; makeDemoSong(s3);
            check(projectText(s3).find("\nbus ") == std::string::npos, "Drum Buss neutre : rien dans le fichier (anciens projets inchangés)");
        }
        // Écran master : MENU → Master ; compresseur et EQ seulement
        std::string mdir = dir + "/m";
        mkdir(mdir.c_str(), 0755);
        Engine e; e.setSampleRate(48000);
        App app(e, mdir); app.skipBoot();
        app.button(Btn::MENU);
        app.touchDown(100, 318); app.touchUp(100, 318);   // MENU → Instruments → Master
        app.touchDown(700, 700); app.touchUp(700, 700);
        app.render();
        app.touchDown(20 + 817, 306 + 60); app.touchUp(20 + 817, 306 + 60);   // Compression à 75 %
        check(e.master.params[MasterBus::ON].index() == 1 && std::fabs(e.master.params[MasterBus::COMP_AMT].value - 0.75f) < 0.02f,
              "écran master : toucher Compression la règle et active le master");
        app.knobAbs(1, 60); app.knobAbs(1, 127);
        check(e.master.params[MasterBus::COMP_AMT].value > 0.95f, "potard 2 = Compression (page Compresseur)");
        app.button(Btn::PLUS);
        app.knobAbs(0, 0); app.knobAbs(0, 60); app.knobAbs(0, 127);
        check(e.master.params[MasterBus::LOW].value > 0.9f, "bouton + : page EQ, potard 1 = Graves");
        for (int i = 0; i < 300; i++) app.update(0.02f);
        check(slurp(mdir + "/master.cfg").find("0 1\n") != std::string::npos, "réglage du master enregistré (master.cfg)");
        Engine e2; e2.setSampleRate(48000);
        App app2(e2, mdir);
        check(e2.master.params[MasterBus::ON].index() == 1 && e2.master.params[MasterBus::COMP_AMT].value > 0.95f, "relu au redémarrage");
        // En-tête Drums (Session) → directement le Drum Buss ; toucher Drive le règle (pas le master)
        app.button(Btn::MAIN);
        app.touchDown(100, 130); app.touchUp(100, 130);                     // en-tête Drums → Drum Buss
        app.render();
        app.touchDown(20 + 545, 186 + 60); app.touchUp(20 + 545, 186 + 60);   // Drive à 50 %
        check(std::fabs(e.song.drumBus.params[MasterBus::DRIVE].value - 0.5f) < 0.02f && e.song.drumBus.params[MasterBus::ON].index() == 1
              && e.master.params[MasterBus::DRIVE].value == 0.f, "Drums → Drum Buss : Drive réglé sur la batterie, pas sur le master");
        app.touchDown(80, 84); app.touchUp(80, 84);                       // ◀ Retour
        app.render();
        app.touchDown(100, 130); app.touchUp(100, 130);
        app.touchDown(80, 84); app.touchUp(80, 84);
        check(app.showingSession(), "Drum Buss ouvert depuis la Session : ◀ Retour revient à la Session");
        app.touchDown(400, 130); app.touchUp(400, 130);                     // en-tête Percus : ses réglages, comme avant
        check(app.showingInstrument(), "en-tête Percus : toujours ses réglages");
        // Scènes : « + Scène » après la dernière, jusqu'à 24 ; défilement au doigt ; appui long = supprimer
        app.button(Btn::MAIN);
        app.render();
        auto drag = [&](int x, int y0, int y1) {
            app.touchDown(x, y0);
            for (int k = 1; k <= 6; k++) app.touchMove(x, y0 + (y1 - y0) * k / 6);
            app.touchUp(x, y1);
            app.render();
        };
        for (int k = 0; k < 30; k++) {
            for (int j = 0; j < 4; j++) drag(1080, 700, 190);                  // tout en bas
            app.touchDown(1080, 184 + 4 * 111 + 50); app.touchUp(1080, 184 + 4 * 111 + 50);   // + Scène
            app.render();
        }
        check(e.song.scenes == 24, "+ Scène : jusqu'à 24 scènes (" + std::to_string(e.song.scenes) + ")");
        for (int k = 0; k < 6; k++) drag(300, 200, 730);                       // glisser sur les clips : retour en haut
        check(app.sessionTop() == 0, "glisser sur les clips fait défiler les scènes");
        std::string name0 = e.song.tracks[0].clips[1].name;
        bool has1 = e.song.tracks[0].clips[1].exists;
        e.song.arrangement = {0, 1, 1, 5};
        app.touchDown(1080, 184 + 50);                                         // appui long sur la scène 1
        for (int k = 0; k < 40; k++) app.update(0.02f);
        app.touchUp(1080, 184 + 50);
        app.render();
        e.song.sceneRepeat[1] = 2; e.song.sceneFollow[1] = 5;                  // scène 2 : × 2, puis scène 6
        e.song.sceneRepeat[2] = 3; e.song.sceneFollow[2] = 0;                  // scène 3 : × 3, puis scène 1 (qui disparaît)
        app.touchDown(400, 160 + 66 + 25); app.touchUp(400, 160 + 66 + 25);    // menu : Supprimer la scène
        app.touchDown(480, 510); app.touchUp(480, 510);                        // confirmer
        check(e.song.sceneRepeat[0] == 2 && e.song.followOf(0) == 4 && e.song.sceneRepeat[1] == 0, "les enchaînements suivent la scène supprimée");
        e.song.clearFollow();
        check(e.song.scenes == 23 && e.song.tracks[0].clips[0].exists == has1 && e.song.tracks[0].clips[0].name == name0,
              "appui long sur une scène : supprimée, les suivantes remontent");
        check(e.song.arrangement == std::vector<int>({0, 0, 4}), "l'arrangement suit la scène supprimée");
        app.render();
    }
    // 2d bis. Sorties audio séparées (3 à 6)
    {
        auto run = [](Engine& e, bool withAux, std::vector<float>& lr, std::vector<float>& aux) {
            const int N = 256, B = 48000 * 2 / N;
            lr.assign((size_t)B * N * 2, 0.f); aux.assign((size_t)B * N * 4, 0.f);
            for (int i = 0; i < B; i++) e.render(&lr[(size_t)i * N * 2], N, withAux ? &aux[(size_t)i * N * 4] : nullptr);
        };
        auto energy = [](const std::vector<float>& v, int stride, int ch) {
            double s = 0; for (size_t i = ch; i < v.size(); i += stride) s += v[i] * v[i]; return s;
        };
        Engine a, b; a.setSampleRate(48000); b.setSampleRate(48000);
        a.launchScene(0); a.play(); b.launchScene(0); b.play();
        std::vector<float> la, xa, lb, xb;
        run(a, false, la, xa); run(b, true, lb, xb);
        check(la == lb && energy(xb, 1, 0) == 0, "sorties : tout au master par défaut, sorties 3 à 6 muettes");
        Engine c; c.setSampleRate(48000);
        for (int t = 0; t < NTRACKS; t++) c.trackOut[t] = Engine::OUT_34;
        c.trackOut[0] = Engine::OUT_5;
        c.launchScene(0); c.play();
        std::vector<float> lc, xc; run(c, true, lc, xc);
        check(energy(lc, 1, 0) < 1e-9 && energy(xc, 4, 0) > 1 && energy(xc, 4, 2) > 1 && energy(xc, 4, 3) == 0,
              "sorties : Drums sur 5, le reste sur 3-4, le master se vide");
        Engine d; d.setSampleRate(48000);
        for (int t = 0; t < NTRACKS; t++) d.trackOut[t] = Engine::OUT_6;
        d.launchScene(0); d.play();
        std::vector<float> ld, xd; run(d, false, ld, xd);
        check(ld == la, "sorties : sans canaux 3 à 6 (Mac), tout reste au master");
        // Écran : MENU → Sorties, Drums → 3, enregistré et relu
        std::string odir = dir + "/o";
        mkdir(odir.c_str(), 0755);
        Engine e; e.setSampleRate(48000);
        App app(e, odir); app.skipBoot();
        app.button(Btn::MENU);
        app.touchDown(100, 633); app.touchUp(100, 633);   // MENU → Audio
        app.render();
        app.touchDown(430 + 3 * 121 + 56, 206); app.touchUp(430 + 3 * 121 + 56, 206);   // Drums → 3
        app.touchDown(430 + 1 * 121 + 56, 306); app.touchUp(430 + 1 * 121 + 56, 306);   // Percus → 3-4
        check(e.trackOut[0] == Engine::OUT_3 && e.trackOut[1] == Engine::OUT_34 && e.trackOut[2] == Engine::OUT_MASTER,
              "écran Sorties : Drums → 3, Percus → 3-4");
        Engine e2; e2.setSampleRate(48000);
        App app2(e2, odir);
        check(e2.trackOut[0] == Engine::OUT_3 && e2.trackOut[1] == Engine::OUT_34 && e2.trackOut[3] == Engine::OUT_MASTER,
              "sorties relues au redémarrage (reglages.cfg)");
        app.touchDown(1150, 84); app.touchUp(1150, 84);   // Tout au master
        check(e.trackOut[0] == Engine::OUT_MASTER && e.trackOut[1] == Engine::OUT_MASTER, "Tout au master");
    }
    // 2f. SHIFT + TAP : l'écran concert, même sans setlist
    {
        Engine e; e.setSampleRate(48000);
        App a(e, ""); a.skipBoot();
        float bpm = e.song.bpm;
        auto combo = [&]() { a.setShift(true); a.button(Btn::TAP); a.setShift(false); a.update(0.02f); a.render(); };
        a.button(Btn::TAP);
        check(!a.concertShown(), "TAP seul : pas l'écran concert");
        combo();
        check(a.concertShown() && e.song.bpm == bpm, "SHIFT + TAP sans setlist : écran concert, tempo inchangé");
        a.button(Btn::PLAY);
        check(a.concertShown() && e.isPlaying(), "PLAY : la lecture part, l'écran concert reste");
        a.button(Btn::STOP);
        a.touchDown(600, 400); a.touchUp(600, 400); a.wheel(1); a.wheelPush(true); a.wheelPush(false); a.render();
        check(a.concertShown(), "toucher la zone vide, molette : rien ne casse");
        a.button(Btn::MAIN);
        check(!a.concertShown(), "MAIN : retour");
        combo(); combo();
        check(!a.concertShown(), "SHIFT + TAP deux fois : retour");
    }
    // 2e. Dual boot : écran de choix au démarrage
    {
        Engine e; e.setSampleRate(48000);
        App a(e, "");
        int akai = 0;
        a.onAkai = [&]() { akai++; };
        a.beginStartChoice(6.f);
        for (int i = 0; i < 250; i++) a.update(0.02f);   // 5 s
        check(a.choosingStart() && akai == 0, "choix : toujours affiché à 5 s");
        for (int i = 0; i < 60; i++) a.update(0.02f);
        check(!a.choosingStart() && a.booting() && akai == 0, "choix : MPCSeq par défaut au bout de 6 s, puis l'animation de démarrage");
        App b(e, ""); b.onAkai = [&]() { akai++; };
        b.beginStartChoice(6.f);
        b.button(Btn::MENU);
        check(akai == 1 && !b.choosingStart(), "choix : bouton MENU = logiciel Akai");
        App c(e, ""); c.onAkai = [&]() { akai++; };
        c.beginStartChoice(6.f);
        c.touchDown(900, 400); c.touchUp(900, 400);
        check(akai == 2, "choix : toucher « Logiciel Akai »");
        App d(e, ""); d.onAkai = [&]() { akai++; };
        d.beginStartChoice(6.f);
        d.padDown(3, 100); d.padUp(3);
        check(akai == 2 && !d.choosingStart() && d.booting(), "choix : un pad = MPCSeq tout de suite");
    }
    // 2f. Bouton power : « Éteindre la MPC ? »
    {
        Engine e; e.setSampleRate(48000);
        App a(e, ""); a.skipBoot();
        int off = 0;
        a.onPowerOff = [&]() { off++; };
        a.powerButton(); a.render();
        a.touchDown(800, 510); a.touchUp(800, 510);   // Annuler
        check(off == 0, "power : Annuler ne fait rien");
        a.powerButton(); a.render();
        a.touchDown(480, 510); a.touchUp(480, 510);   // Éteindre
        a.render();
        check(off == 1, "power : Éteindre lance l'extinction");
    }
    // 3. Bibliothèque : clips, setlist qui enchaîne, renommer, corbeille.
    {
        mkdir((dir + "/Projets").c_str(), 0755);
        auto makeSong = [&](const std::string& rel, int scene) {
            Song s; makeDemoSong(s);
            for (auto& tr : s.tracks) for (auto& c : tr.clips) c = Clip();
            Clip c; c.exists = true; c.len = BAR; c.notes.push_back(Note());
            s.tracks[0].clips[scene] = c;
            s.bpm = 240;
            s.arrangement = {scene};
            lib::mkdirs(lib::folderOf(dir + "/Projets/" + rel));
            saveProject(s, dir + "/Projets/" + rel + ".mpcseq");
        };
        makeSong("Concert/Un", 0);
        makeSong("Concert/Deux", 3);
        makeSong("Trois", 5);
        std::ofstream(dir + "/projet-courant.txt") << "Trois\n";
        Engine e; e.setSampleRate(48000);
        App app(e, dir); app.skipBoot();
        check(app.currentProject() == "Trois", "projet courant rouvert");
        auto all = lib::listAll(dir + "/Projets", ".mpcseq");
        check(all.size() == 3 && all[0] == "Concert/Deux", "liste des morceaux avec dossiers");
        // Clip enregistré puis rechargé ailleurs
        Clip c = e.song.tracks[0].clips[5]; c.name = "Groove";
        check(lib::saveClip(c, T_DRUMS, dir + "/Clips/Groove.mpcclip"), "clip enregistré");
        Clip back; TrackType ty;
        check(lib::loadClip(back, ty, dir + "/Clips/Groove.mpcclip") && ty == T_DRUMS && back.notes.size() == 1 && back.name == "Groove", "clip relu (type, notes, nom)");
        // Setlist : Un puis Deux, enchaînés
        lib::Setlist sl; sl.name = "Live"; sl.chain = true; sl.songs = {"Concert/Un", "Concert/Deux"};
        lib::saveSetlist(sl, dir + "/Setlists/Live.setlist");
        lib::Setlist sl2;
        check(lib::loadSetlist(sl2, dir + "/Setlists/Live.setlist") && sl2.songs == sl.songs && sl2.name == "Live", "setlist relue");
        // Ouvrir la setlist : PROJETS → Setlists, « Live »
        app.touchDown(30, 20); app.touchUp(30, 20);
        app.touchDown(500, 273); app.touchUp(500, 273);          // Anciens morceaux
        app.touchDown(500, 199); app.touchUp(500, 199);
        check(app.currentProject() == "Concert/Un", "setlist lancée : 1er morceau chargé");
        app.button(Btn::VIEW);
        app.button(Btn::PLAY);   // dans l'Arrangement : joue le morceau
        run(e, app, 0.5f);
        check(e.songMode() && e.playingClip(0) == 0, "le morceau joue son arrangement");
        run(e, app, 1.0f);
        run(e, app, 0.3f);
        check(app.currentProject() == "Concert/Deux" && e.songMode() && e.playingClip(0) == 3, "fin du morceau : la setlist enchaîne le suivant");
        run(e, app, 1.5f);
        check(!e.isPlaying(), "fin de la setlist : arrêt");
        check(slurp(dir + "/setlist-courante.txt").find("Live") == 0, "setlist en cours retenue pour le prochain démarrage");
        // Supprimer un morceau : corbeille + retiré de la setlist
        app.touchDown(30, 20); app.touchUp(30, 20);
        app.touchDown(744, 85); app.touchUp(744, 85);            // onglet Morceaux : le dossier Concert
        app.touchDown(500, 199); app.touchUp(500, 199);          // dossier Concert : retour, Deux, Un
        int bx = 1190, by = 166 + 2 * 74 + 33;
        app.touchDown(bx, by); app.touchUp(bx, by);              // Options… de Un
        app.touchDown(400, 317); app.touchUp(400, 317);          // Supprimer…
        app.touchDown(480, 510); app.touchUp(480, 510);            // confirmer
        check(!lib::exists(dir + "/Projets/Concert/Un.mpcseq") && lib::exists(dir + "/Corbeille/Projets/Concert/Un.mpcseq"),
              "supprimer : le morceau part dans la Corbeille");
        lib::Setlist sl3; lib::loadSetlist(sl3, dir + "/Setlists/Live.setlist");
        check(sl3.songs == std::vector<std::string>({"Concert/Deux"}), "supprimer : retiré de la setlist");
        // Le morceau ouvert ne peut pas être supprimé
        by = 166 + 74 + 33;
        app.touchDown(bx, by); app.touchUp(bx, by);
        app.touchDown(400, 317); app.touchUp(400, 317);
        check(lib::exists(dir + "/Projets/Concert/Deux.mpcseq"), "le morceau ouvert n'est pas supprimé");
        // Renommer « Deux » (ouvert) en « Deux bis » au clavier
        app.touchDown(bx, by); app.touchUp(bx, by);
        app.touchDown(400, 185); app.touchUp(400, 185);          // Renommer…
        for (char ch : std::string(" bis")) app.typeChar((uint8_t)ch);
        app.typeChar('\n');
        check(app.currentProject() == "Concert/Deux bis" && lib::exists(dir + "/Projets/Concert/Deux bis.mpcseq"), "renommer le morceau ouvert");
        lib::loadSetlist(sl3, dir + "/Setlists/Live.setlist");
        check(sl3.songs == std::vector<std::string>({"Concert/Deux bis"}), "renommer : la setlist suit");
    }
    std::printf(fails ? "\n%d échec(s)\n" : "\ntout est bon\n", fails);
    return fails ? 1 : 0;
}

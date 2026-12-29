// Test des projets : ta séquence sauvée se recharge à l'identique, l'enregistrement automatique,
// nouveau projet et copie. Usage : project_test <dossier vide> <fichier .mpcseq de référence>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include "../core/app.h"
#include "../core/project.h"

static int fails = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "ÉCHEC", what); if (!ok) fails++; }
static std::string slurp(const std::string& p) { std::ifstream f(p); std::stringstream s; s << f.rdbuf(); return s.str(); }

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    std::string dir = argv[1], original = slurp(argv[2]);
    mkdir((dir + "/Projets").c_str(), 0755);
    // Référence : le fichier relu puis réécrit dans le format actuel (de nouveaux réglages s'y ajoutent),
    // en vérifiant que chaque ligne de l'original y est toujours.
    std::string ref;
    {
        Song song; makeDemoSong(song);
        loadProject(song, argv[2]);
        ref = projectText(song);
        std::istringstream in(original);
        std::string line; size_t missing = 0, pos = 0;
        while (std::getline(in, line)) {
            size_t f = ref.find(line + "\n", pos);
            if (f == std::string::npos) { missing++; std::printf("   ligne perdue : %s\n", line.c_str()); } else pos = f;
        }
        check(missing == 0, "toutes les lignes de l'ancien fichier sont gardées (format actuel)");
    }
    std::string ref0 = ref; (void)ref0;
    { std::ofstream(dir + "/Projets/Séquence 1.mpcseq") << original; std::ofstream(dir + "/projet-courant.txt") << "Séquence 1\n"; }
    {
        Engine e; e.setSampleRate(48000);
        App app(e, dir);
        app.skipBoot();
        check(app.currentProject() == "Séquence 1", "au démarrage, le dernier projet est rouvert");
        check(projectText(e.song) == ref, "la séquence sauvée se recharge à l'identique (notes, réglages des sons)");
        int clips = 0; size_t notes = 0;
        for (auto& tr : e.song.tracks) for (auto& c : tr.clips) if (c.exists) { clips++; notes += c.notes.size(); }
        size_t want = 0;
        { std::istringstream in(original); std::string l; while (std::getline(in, l)) want += l.rfind("note ", 0) == 0; }
        check(clips > 0 && notes == want, "toutes les notes du fichier sont là");
        // Une modification est enregistrée toute seule
        e.song.tracks[0].clips[0].notes[0].vel = 77;
        for (int i = 0; i < 400; i++) app.update(0.02f);
        check(slurp(dir + "/Projets/Séquence 1.mpcseq").find("note 0 24 0 77") != std::string::npos, "modification enregistrée toute seule en moins de 8 s");
        e.song.tracks[0].clips[0].notes[0].vel = 120;
        app.saveNow();
        check(slurp(dir + "/Projets/Séquence 1.mpcseq") == ref, "fichier revenu à l'identique");
        // Copier, puis nouveau projet : l'original n'est pas touché
        app.touchDown(30, 20); app.touchUp(30, 20);            // PROJETS
        app.touchDown(100, 100); app.touchUp(100, 100);        // section Ouvert
        app.touchDown(600, 342); app.touchUp(600, 342);        // Enregistrer une copie… (nom proposé)
        app.typeChar('\n');
        check(app.currentProject() == "Séquence 1 copie", "copie : on travaille dans « Séquence 1 copie »");
        e.song.tracks[0].clips[0].notes.clear();
        app.saveNow();
        check(slurp(dir + "/Projets/Séquence 1.mpcseq") == ref, "l'original reste intact après la copie");
        app.touchDown(30, 20); app.touchUp(30, 20);
        app.touchDown(500, 273); app.touchUp(500, 273);          // Anciens morceaux
        app.touchDown(744, 85); app.touchUp(744, 85);          // onglet Morceaux
        app.touchDown(1130, 90); app.touchUp(1130, 90);        // + Nouveau morceau
        int any = 0; for (auto& tr : e.song.tracks) for (auto& c : tr.clips) any += c.exists;
        check(app.currentProject() == "Projet 1" && any == 0, "nouveau projet vide « Projet 1 »");
        // Rouvrir Séquence 1 depuis la liste (Projet 1, Séquence 1, Séquence 1 copie)
        app.touchDown(30, 20); app.touchUp(30, 20);
        app.touchDown(400, 166 + 74 + 33); app.touchUp(400, 166 + 74 + 33);
        check(app.currentProject() == "Séquence 1" && projectText(e.song) == ref, "rouvrir Séquence 1 depuis la liste");
    }
    {
        Engine e; e.setSampleRate(48000);
        App app(e, dir);
        check(app.currentProject() == "Séquence 1" && projectText(e.song) == ref, "après redémarrage : Séquence 1 intacte");
    }
    std::printf(fails ? "\n%d échec(s)\n" : "\ntout est bon\n", fails);
    return fails ? 1 : 0;
}

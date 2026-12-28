// Morceaux JossLink : lecture et réécriture à l'identique (dossier « … - pour JossLink » en argument).
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <string>
#include "../core/app.h"
#include "../core/engine.h"
#include "../core/joss.h"
#include "../core/json.h"
static int fails = 0;
static void check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok  " : "ÉCHEC", what.c_str()); if (!ok) fails++; }
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: joss_test dossier_jossLink dossier_tmp\n"); return 1; }
    std::string root = argv[1];
    std::string dir = root + "/Morceaux/SetList_2026";
    int n = 0, same = 0;
    DIR* d = opendir(dir.c_str());
    while (dirent* e = d ? readdir(d) : nullptr) {
        std::string f = e->d_name;
        if (f.size() < 6 || f.substr(f.size() - 5) != ".json") continue;
        std::string t = slurp(dir + "/" + f);
        Json j; bool ok = Json::parse(t, j);
        n++;
        if (!ok) { check(false, "lecture " + f); continue; }
        std::string back = j.dump();
        if (back == t || back + "\n" == t) same++;
        else {
            size_t k = 0; while (k < back.size() && k < t.size() && back[k] == t[k]) k++;
            std::printf("   différence %s à l'octet %zu : «%s» / «%s»\n", f.c_str(), k, t.substr(k, 30).c_str(), back.substr(k, 30).c_str());
        }
    }
    // Import puis export sans rien changer : le fichier doit rester le même.
    int ident = 0, notesOk = 0;
    d = opendir(dir.c_str());
    while (dirent* e = d ? readdir(d) : nullptr) {
        std::string f = e->d_name;
        if (f.size() < 6 || f.substr(f.size() - 5) != ".json") continue;
        std::string t = slurp(dir + "/" + f);
        Json j; Json::parse(t, j);
        Song song; makeDemoSong(song);
        std::vector<SampleRef> refs;
        if (!joss::toSong(j, song, root + "/Sons", refs)) { check(false, "import " + f); continue; }
        std::string back = joss::fromSong(j, song);
        if (back == t || back + "\n" == t) ident++; else std::printf("   export différent : %s\n", f.c_str());
        // Autant de notes que de cases jouées (les lignes jouées ont toutes un pad)
        int xs = 0, notes = 0;
        for (auto& sq : j.get("sequences")->arr) for (auto& r : sq.get("steps")->arr) for (char c : r.str) xs += c == 'x';
        for (auto& c : song.tracks[0].clips) notes += (int)c.notes.size();
        if (xs == notes) notesOk++; else std::printf("   %s : %d cases, %d notes\n", f.c_str(), xs, notes);
        if (f == "09_Moutons.json") {
            check(song.scenes == 6 && song.tracks[0].clips[0].name == "Intro (1/2)" && song.tracks[0].clips[0].len == 64 * STEP, "Moutons : scènes et clips");
            int ride = -1, kickSmp = 0;
            for (int p = 0; p < 16; p++) if (song.jossRow[p] == 11) ride = p;
            for (auto& r : refs) if (r.sound == 0 && r.path.find("09_Moutons - Kick.flac") != std::string::npos) kickSmp = 1;
            check(ride == 10 && refs[10].path.empty(), "Moutons : la ride (sans sample) garde le son ride de la MPC");
            check(kickSmp == 1, "Moutons : le kick du morceau sur le pad 1");
            // Modifications sur la MPC
            song.bpm = 172;
            Note nn; nn.tick = 5 * STEP; nn.pitch = 0; nn.vel = 90; song.tracks[0].clips[0].notes.push_back(nn);
            song.tracks[0].clips[1].name = "Intro bis";
            song.scenes = 7;
            Clip& c7 = song.tracks[0].clips[6]; c7.exists = true; c7.len = 32 * STEP; c7.name = "Nouvelle";
            Note n2; n2.tick = 0; n2.pitch = 1; n2.vel = 100; c7.notes.push_back(n2);
            song.arrangement = {0, 1, 2, 6};
            std::string out = joss::fromSong(j, song);
            writeProjectText(out, std::string(argv[2]) + "/moutons-mpc.json");   // pour l'essai côté AblejossLink
            Json k; bool ok = Json::parse(out, k);
            auto& sq = k.get("sequences")->arr;
            check(ok && k.i("bpm", 0) == 172 && sq[0].i("bpm", 0) == 172, "export : tempo");
            check(sq[0].get("steps")->arr[0].str[5] == 'x' && sq[1].s("name") == "Intro bis", "export : note ajoutée, nom changé");
            check(sq.size() == 7 && sq[6].s("name") == "Nouvelle" && sq[6].i("length", 0) == 32 && sq[5].i("length", 0) == 16, "export : scène 7 ajoutée (et la 6 vide)");
            check(k.get("arrangement")->arr.size() == 4, "export : arrangement");
            check(sq[2].get("steps")->dump() == j.get("sequences")->arr[2].get("steps")->dump() && !!sq[2].get("velocity") == !!j.get("sequences")->arr[2].get("velocity"), "export : séquence non touchée identique");
            Song s2; makeDemoSong(s2); std::vector<SampleRef> r2;
            joss::toSong(k, s2, root + "/Sons", r2);
            check(s2.tracks[0].clips[0].notes.size() == song.tracks[0].clips[0].notes.size() && s2.scenes == 7 && s2.bpm == 172, "réimport de l'export");
            // Le lien est gardé dans le projet
            song.joss = "Morceaux/SetList_2026/09_Moutons.json"; song.jossHash = joss::hash(t);
            std::string pt = projectText(song);
            Song s3; makeDemoSong(s3);
            restoreProjectText(s3, pt);
            check(s3.joss.empty(), "annuler ne touche pas au lien JossLink");
            std::string pp = std::string(argv[2] ? argv[2] : "/tmp") + "/moutons.mpcseq";
            writeProjectText(pt, pp);
            loadProject(s3, pp);
            check(s3.joss == song.joss && s3.jossHash == song.jossHash && s3.jossRow[10] == 11 && s3.scenes == 7, "projet : lien JossLink relu");
        }
    }
    check(ident == 14, "import puis export : " + std::to_string(ident) + "/14 fichiers identiques");
    check(notesOk == 14, "toutes les cases deviennent des notes");
    check(n == 14 && same == n, "JSON : " + std::to_string(same) + "/" + std::to_string(n) + " morceaux relus et réécrits à l'identique");
    // Sur la MPC : dossier JossLink de test (argv[3] : données préparées par le script de test)
    if (argc >= 4) {
        std::string data = argv[3];
        std::string jpath = data + "/JossLink/Morceaux/SetList_2026/09_Moutons.json";
        std::string orig = slurp(jpath);
        {
            std::ofstream f(data + "/projet-courant.txt"); f << "JossLink/SetList_2026/09_Moutons\n";
        }
        Engine e; e.setSampleRate(48000);
        App app(e, data); app.skipBoot();
        check(app.currentProject() == "JossLink/SetList_2026/09_Moutons", "MPC : le projet du morceau est créé et ouvert");
        auto* dk = dynamic_cast<DrumKit*>(e.song.tracks[0].inst.get());
        check(dk && dk->sample(0) && dk->sample(0)->frames() > 1000 && dk->sample(0)->name == "Kick", "MPC : le kick FLAC du morceau est chargé (nom court : Kick)");
        check(e.song.bpm == 170 && e.song.tracks[0].clips[3].name == "Refrain", "MPC : tempo et séquences");
        lib::Setlist sl;
        check(lib::loadSetlist(sl, data + "/Setlists/SetList_2026.setlist") && sl.songs.size() == 14 && sl.songs[8] == "JossLink/SetList_2026/09_Moutons", "MPC : setlist JossLink");
        // La MPC ajoute une note : le fichier suit
        { std::lock_guard<std::recursive_mutex> lk(e.mtx); Note n; n.tick = 3 * STEP; n.pitch = 1; n.vel = 77; e.song.tracks[0].clips[2].notes.push_back(n); }
        app.saveNow();
        std::string now = slurp(jpath);
        Json k; Json::parse(now, k);
        check(k.get("sequences")->arr[2].get("steps")->arr[1].str[3] == 'x' && now.size() > orig.size(), "MPC → fichier : la note est dans le JSON");
        // AblejossLink remplace le fichier : la batterie est relue
        writeProjectText(orig, jpath);
        for (int i = 0; i < 400; i++) app.update(0.02f);
        int notes2 = 0;
        { std::lock_guard<std::recursive_mutex> lk(e.mtx); notes2 = (int)e.song.tracks[0].clips[2].notes.size(); }
        Json o; Json::parse(orig, o);
        int xs = 0;
        for (auto& r : o.get("sequences")->arr[2].get("steps")->arr) for (char c : r.str) xs += c == 'x';
        check(notes2 == xs && slurp(jpath) == orig, "fichier → MPC : la batterie est relue, le fichier n'est pas réécrit");
        // Les autres pistes restent
        { std::lock_guard<std::recursive_mutex> lk(e.mtx); Note n; n.tick = 0; n.len = 96; n.pitch = 40; n.vel = 100; Clip& c = e.song.tracks[2].clips[0]; c.exists = true; c.len = 384; c.notes.push_back(n); }
        app.saveNow();
        writeProjectText(orig, jpath + ".x"); std::rename((jpath + ".x").c_str(), jpath.c_str());
        check(slurp(jpath) == orig, "une note de basse ne change pas le fichier JossLink");
        Song s4; makeDemoSong(s4);
        loadProject(s4, data + "/Projets/JossLink/SetList_2026/09_Moutons.mpcseq");
        check(s4.tracks[2].clips[0].exists && s4.joss == "Morceaux/SetList_2026/09_Moutons.json", "la basse est gardée dans le projet MPC");
    }
    // Piste audio (PMU : la chanson en fond), jouée en mode morceau seulement
    if (argc >= 4) {
        std::string data = argv[3];
        { std::ofstream f(data + "/projet-courant.txt"); f << "JossLink/SetList_2026/06_PMU\n"; }
        Engine e; e.setSampleRate(48000);
        App app(e, data); app.skipBoot();
        auto rms = [&](bool aux, float* auxOut) {
            std::vector<float> lr(1024), ax(2048);
            double sum = 0, sumAux = 0;
            for (int b = 0; b < 94; b++) {
                e.render(lr.data(), 512, aux ? ax.data() : nullptr);
                for (float v : lr) sum += v * v;
                for (int k = 0; k < 2048 && aux; k++) sumAux += ax[k] * ax[k];
            }
            if (auxOut) *auxOut = (float)std::sqrt(sumAux / (94 * 2048));
            return (float)std::sqrt(sum / (94 * 1024));
        };
        bool loaded = false;
        { std::lock_guard<std::recursive_mutex> lk(e.mtx); loaded = e.song.audio.size() == 1 && e.song.audio[0].s && e.song.audio[0].s->seconds() > 1; for (auto& t : e.song.tracks) t.mute = true; }
        check(loaded, "piste audio : la chanson est chargée");
        e.playSong(0);
        float a = rms(false, nullptr);
        e.stop(); e.stop();
        for (int k = 0; k < 4; k++) e.launchScene(0);
        e.play();
        float clips = rms(false, nullptr);
        e.stop(); e.stop();
        { std::lock_guard<std::recursive_mutex> lk(e.mtx); e.song.audioMute = true; }
        e.playSong(0);
        float muted = rms(false, nullptr);
        e.stop(); e.stop();
        { std::lock_guard<std::recursive_mutex> lk(e.mtx); e.song.audioMute = false; }
        e.audioOut = Engine::OUT_56;
        e.playSong(0);
        float auxR = 0, main = rms(true, &auxR);
        e.stop(); e.stop();
        e.audioOut = Engine::OUT_MASTER;
        std::printf("   piste audio : %.4f, scènes seules %.4f, coupée %.4f, sortie 5-6 : %.4f (master %.4f)\n", a, clips, muted, auxR, main);
        check(a > 0.01f && clips < 0.0001f && muted < 0.0001f, "piste audio : jouée en mode morceau, pas en lançant les scènes, et coupable");
        check(auxR > 0.005f && main < 0.0001f, "piste audio : sur une sortie séparée");
        // Départ au milieu : la chanson reprend au bon endroit
        e.playSong(2);
        rms(false, nullptr);
        e.stop(); e.stop();
    }
    std::printf(fails ? "\n%d échec(s)\n" : "\ntout est bon\n", fails);
    return fails ? 1 : 0;
}

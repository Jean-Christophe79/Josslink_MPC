// Test du MIDI sans fenêtre : décodage, clavier vers Basse / Synthé, legato, sustain,
// footswitchs (apprentissage, actions, tap tempo) et sauvegarde des réglages.
// Usage : midi_test <dossier de travail>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
#include <functional>
#include <sstream>
#include <fstream>
#include <mutex>
#include <map>
#include <deque>
#include <thread>
#include <atomic>
#include <condition_variable>
#define private public   // le test choisit la piste
#include "../core/app.h"
#undef private

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(cond, ...) do { std::printf("%s ", (cond) ? "OK   " : "ÉCHEC"); std::printf(__VA_ARGS__); std::printf("\n"); if (!(cond)) failures++; } while (0)

static void writeBmp(const std::string& path, const Canvas& c) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    int w = c.width(), h = c.height();
    uint32_t dataSize = (uint32_t)w * h * 4;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("BM", 1, 2, f); w32(54 + dataSize); w32(0); w32(54);
    w32(40); w32(w); w32((uint32_t)-h); w16(1); w16(32); w32(0); w32(dataSize); w32(2835); w32(2835); w32(0); w32(0);
    std::fwrite(c.pixels(), 4, (size_t)w * h, f);
    std::fclose(f);
}

static void tap(App& app, int x, int y) { app.touchDown(x, y); app.touchUp(x, y); }
static void send(App& app, std::vector<uint8_t> b, int port = 1) { app.midiIn(port, b.data(), (int)b.size()); }

static float renderRms(Engine& e, App& app, float sec) {
    std::vector<float> buf(512 * 2);
    double sum = 0; long n = 0;
    for (int b = 0; b < (int)(sec * 48000 / 512); b++) {
        e.render(buf.data(), 512);
        for (float v : buf) { sum += v * v; n++; }
        app.update(512 / 48000.f);
    }
    return 10.f * std::log10((float)(sum / n) + 1e-12f);
}

static bool hasNote(const Clip& c, int pitch) {
    for (auto& n : c.notes) if (n.pitch == pitch) return true;
    return false;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s dossier\n", argv[0]); return 1; }
    fs::path dir = fs::path(argv[1]) / "midi_test";
    fs::remove_all(dir);

    // --- Décodeur : running status, SysEx et horloge intercalés.
    {
        MidiParser p; MidiMsg m;
        std::vector<uint8_t> in = {0x90, 60, 100, 62, 90, 0xF8, 64, 0, 0xF0, 1, 2, 3, 0xF7, 0xB2, 64, 127, 0xC0, 5};
        std::vector<MidiMsg> got;
        for (uint8_t b : in) if (p.push(b, m)) got.push_back(m);
        bool ok = got.size() == 5 && got[1].d1 == 62 && got[2].d1 == 64 && got[2].d2 == 0 &&
                  got[3].type() == 0xB0 && got[3].channel() == 3 && got[4].type() == 0xC0 && got[4].d1 == 5;
        CHECK(ok, "décodeur : %zu messages (running status, horloge et SysEx ignorés)", got.size());
    }

    Engine e;
    e.setSampleRate(48000);
    App app(e, dir.string());
    app.skipBoot();
    // Ports : 0 = entrée virtuelle, 1 = clavier USB (entrée + sortie), 2 = boîte à rythmes (sortie seule).
    app.setMidiPorts({{"MPCSeq (entrée virtuelle)", true, false}, {"Clavier USB", true, true}, {"Boîte à rythmes", false, true}});
    const int BASS = 2, SYNTH = 3;
    auto pickRow = [](int i) { return 120 + 60 + i * 58 + 26; };   // ligne i de la liste des appareils
    auto portY = [](int t, int row) { return 116 + t * 166 + 46 + row * 56 + 24; };

    // --- Par défaut : toutes les entrées jouent le Synthé.
    app.button(Btn::MENU);
    tap(app, 100, 528); tap(app, 500, 178);              // MENU → MIDI → Entrées et sorties

    // --- Basse : entrée « Clavier USB », canal 2 ; Synthé : canal 1.
    tap(app, 300, portY(BASS, 0));                       // choix de l'entrée de la Basse
    app.render();
    writeBmp((fs::path(argv[1]) / "midi_picker.bmp").string(), app.screen());
    tap(app, 600, pickRow(3));                           // Aucune, Toutes, virtuelle, Clavier USB
    tap(app, 650, portY(BASS, 0)); tap(app, 650, portY(BASS, 0));   // canal + + → 2
    tap(app, 650, portY(SYNTH, 0));                      // canal + → 1

    app.button(Btn::PLAY);
    app.button(Btn::REC);
    renderRms(e, app, 0.3f);
    Clip& bc = e.song.tracks[BASS].clips[0];
    Clip& sc = e.song.tracks[SYNTH].clips[0];
    bc.notes.clear(); sc.notes.clear();
    send(app, {0x91, 40, 100});                          // canal 2 → basse (mi1)
    renderRms(e, app, 0.3f);
    send(app, {0x91, 43, 100});                          // jouée liée → slide sur la note d'avant
    renderRms(e, app, 0.3f);
    send(app, {0x81, 43, 0});
    send(app, {0x81, 40, 0});
    send(app, {0x90, 72, 100});                          // canal 1 → synthé
    renderRms(e, app, 0.2f);
    send(app, {0x80, 72, 0});
    CHECK(hasNote(bc, 40) && hasNote(bc, 43), "basse enregistrée depuis le clavier USB, canal 2 (%zu notes)", bc.notes.size());
    CHECK(hasNote(sc, 72) && !hasNote(bc, 72) && !hasNote(sc, 40), "canal 1 → synthé, canal 2 → basse");
    bool slide = false;
    for (auto& n : bc.notes) if (n.pitch == 40) slide = n.slide;
    CHECK(slide, "jeu lié : la 1re note de basse a un slide");
    // Les mêmes gestes aux pads : lié → slide ; détaché → pas de slide ; retour à la note tenue.
    {
        int was = app.selTrack;
        app.selTrack = BASS;
        auto pads = [&](bool legato) {
            bc.notes.clear();
            app.padDown(0, 100); renderRms(e, app, 0.3f);
            if (!legato) { app.padUp(0); renderRms(e, app, 0.1f); }
            app.padDown(5, 100); renderRms(e, app, 0.3f);
            app.padUp(5); float back = renderRms(e, app, 0.15f);
            if (legato) app.padUp(0);
            renderRms(e, app, 0.3f);
            int sl = 0; for (auto& n : bc.notes) sl += n.slide;
            bool over = false; for (auto& n : bc.notes) { int g = bassGap(bc, n); over |= g && n.len > g; }
            CHECK(bc.notes.size() == 2 && sl == (legato ? 1 : 0) && !over, "pads de basse %s : %zu notes, %d slide", legato ? "liés" : "détachés", bc.notes.size(), sl);
            return back;
        };
        pads(true); pads(false);
        // rec éteint, rien ne joue : la note tenue revient, puis tout se tait
        app.button(Btn::REC); app.button(Btn::STOP); app.button(Btn::STOP);
        app.padDown(0, 100); app.padDown(5, 100); renderRms(e, app, 0.1f); app.padUp(5);
        float back = renderRms(e, app, 0.1f); app.padUp(0); renderRms(e, app, 0.3f);
        float quiet = renderRms(e, app, 0.2f);
        CHECK(back > -45.f && quiet < -60.f, "pads de basse : retour à la note tenue (%.1f dBFS), puis silence (%.1f)", back, quiet);
        app.selTrack = was;
        app.button(Btn::PLAY); app.button(Btn::REC); renderRms(e, app, 0.1f);
    }
    size_t before = bc.notes.size();
    send(app, {0x91, 45, 100}, 0); renderRms(e, app, 0.1f); send(app, {0x81, 45, 0}, 0);
    CHECK(bc.notes.size() == before, "la basse n'écoute pas l'entrée virtuelle");
    app.button(Btn::REC);
    app.button(Btn::STOP); app.button(Btn::STOP);

    // --- Sustain sur le Synthé (les autres pistes coupées).
    for (int t = 0; t < NTRACKS; t++) e.song.tracks[t].mute = t != SYNTH;
    send(app, {0xB0, 64, 127});
    send(app, {0x90, 64, 100});
    renderRms(e, app, 0.1f);
    send(app, {0x80, 64, 0});
    float held = renderRms(e, app, 0.5f);
    send(app, {0xB0, 64, 0});
    renderRms(e, app, 2.0f);
    float released = renderRms(e, app, 0.3f);
    CHECK(held > -45.f && released < held - 30.f, "sustain : %.1f dBFS tenu, %.1f dBFS après la pédale", held, released);
    for (auto& t : e.song.tracks) t.mute = false;

    // --- Sortie : Drums → « Boîte à rythmes », canal 10 ; le son interne se tait.
    tap(app, 300, portY(0, 1));                          // choix de la sortie des Drums
    tap(app, 600, pickRow(2));                           // Aucune, Clavier USB, Boîte à rythmes
    CHECK(e.routePort(0) == 2, "Drums → port 2 (%d)", e.routePort(0));
    {
        std::vector<std::vector<uint8_t>> sent;
        double ms = 0;
        auto pump = [&]() { e.pumpMidiOut(ms, [&](int port, const uint8_t* b, int len) {
            if (port == 2) sent.push_back(std::vector<uint8_t>(b, b + len)); }); };
        pump(); sent.clear();
        for (int t = 1; t < NTRACKS; t++) e.song.tracks[t].mute = true;
        e.launchScene(0);
        e.play();
        std::vector<float> buf(480 * 2);
        double sum = 0;
        for (int k = 0; k < 200; k++) {   // 2 s
            e.render(buf.data(), 480);
            for (float v : buf) sum += v * v;
            ms += 10; pump();
        }
        e.stop(); e.stop();
        ms += 100; pump();
        int ons = 0, offs = 0; bool ch10 = true, kick = false;
        for (auto& m : sent) {
            if ((m[0] & 0xF0) == 0x90 && m[2] > 0) { ons++; kick = kick || m[1] == 36; }
            if ((m[0] & 0xF0) == 0x80) offs++;
            if ((m[0] & 0xF0) != 0xB0 && (m[0] & 15) != 9) ch10 = false;
        }
        CHECK(ons > 4 && offs == ons && ch10 && kick, "sortie MIDI : %d notes (canal 10, kick = 36), %d relâchées", ons, offs);
        CHECK(sum < 1e-6, "son interne des Drums coupé quand ils sortent en MIDI");
        for (auto& t : e.song.tracks) t.mute = false;
        // Une note jouée au clavier sur la Basse sort aussi sur son appareil.
        tap(app, 300, portY(BASS, 1));
        tap(app, 600, pickRow(1));                       // Clavier USB
        sent.clear();
        std::vector<std::vector<uint8_t>> usb;
        send(app, {0x91, 40, 100}); send(app, {0x81, 40, 0});
        e.pumpMidiOut(ms, [&](int port, const uint8_t* b, int len) { if (port == 1) usb.push_back(std::vector<uint8_t>(b, b + len)); });
        bool ok = usb.size() == 2 && usb[0][0] == 0x90 && usb[0][1] == 40 && usb[1][0] == 0x80;
        CHECK(ok, "clavier → Basse → sortie MIDI (%zu messages)", usb.size());
    }

    // --- Un appareil débranché : la piste revient au son interne.
    app.setMidiPorts({{"MPCSeq (entrée virtuelle)", true, false}, {"Clavier USB", true, true}});
    CHECK(e.routePort(0) < 0, "boîte à rythmes débranchée → Drums au son interne");
    app.setMidiPorts({{"MPCSeq (entrée virtuelle)", true, false}, {"Boîte à rythmes", false, true}, {"Clavier USB", true, true}});
    CHECK(e.routePort(0) == 1 && e.routePort(BASS) == 2, "rebranchée : retrouvée par son nom");
    app.render();
    writeBmp((fs::path(argv[1]) / "midi_view.bmp").string(), app.screen());

    tap(app, 340, 85);                                   // onglet Footswitchs
    // --- Footswitch 1 : apprentissage d'un CC, action Lecture/Arrêt, momentané.
    tap(app, 535, 120 + 22);                             // Apprendre (FS 1)
    send(app, {0xB0, 80, 127});
    tap(app, 10 + 198 + 90, 480);                                  // action « Lecture/Arrêt »
    send(app, {0xB0, 80, 0});
    bool p1 = e.isPlaying();
    send(app, {0xB0, 80, 127});
    bool p2 = e.isPlaying();
    send(app, {0xB0, 80, 0});
    send(app, {0xB0, 80, 127});
    bool p3 = e.isPlaying();
    CHECK(!p1 && p2 && !p3, "FS 1 (CC 80) : appui = lecture, appui = arrêt, relâcher ne fait rien");

    // --- Footswitch 2 : note 36 canal 10, Tap tempo à 120 BPM ; la note ne joue pas la batterie.
    tap(app, 535, 120 + 50 + 22);
    send(app, {0x99, 36, 100});
    send(app, {0x89, 36, 0});
    tap(app, 10 + 2 * 198 + 90, 450 + 3 * 40 + 18);     // « Tap tempo »
    for (int i = 0; i < 4; i++) {
        send(app, {0x99, 36, 100}); send(app, {0x89, 36, 0});
        if (i < 3) std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    CHECK(std::fabs(e.song.bpm - 120.f) <= 2.f, "FS 2 (note 36, canal 10) : tap tempo → %.0f BPM", e.song.bpm);

    // --- Footswitch 3 : pédale « à bascule » (CC 81), action Métronome.
    tap(app, 535, 120 + 100 + 22);
    send(app, {0xB0, 81, 127});
    tap(app, 10 + 198 + 90, 450 + 3 * 40 + 18);         // « Métronome »
    tap(app, 155, 720);                                  // À bascule
    bool m0 = e.metronome;
    send(app, {0xB0, 81, 0});
    bool m1 = e.metronome;
    send(app, {0xB0, 81, 127});
    bool m2 = e.metronome;
    CHECK(m1 != m0 && m2 == m0, "FS 3 à bascule : chaque changement agit");

    app.update(0.05f);
    app.render();
    writeBmp((fs::path(argv[1]) / "midi_foot.bmp").string(), app.screen());

    // --- Réglages gardés.
    std::ifstream cfg(dir / "midi.cfg");
    std::string all((std::istreambuf_iterator<char>(cfg)), {});
    CHECK(all.find("foot 0 1 1 80 1 0 1") != std::string::npos && all.find("foot 1 2 10 36 11") != std::string::npos &&
          all.find("routeIn 2 Clavier USB") != std::string::npos && all.find("routeOut 0 Boîte à rythmes") != std::string::npos,
          "midi.cfg écrit");
    Engine e2;
    App app2(e2, dir.string());
    app2.skipBoot();
    app2.midiIn(0, std::vector<uint8_t>{0xB0, 80, 127}.data(), 3);
    CHECK(e2.isPlaying(), "réglages relus au démarrage : FS 1 marche tout de suite");
    app2.setMidiPorts({{"Boîte à rythmes", false, true}});
    CHECK(e2.routePort(0) == 0, "réglages relus : Drums → boîte à rythmes");
    {   // Ancien midi.cfg (modes clavier) : relu sans erreur, pistes par défaut.
        std::ofstream old(dir / "ancien.cfg");
        old << "kbMode 4\nkbChannel 2\nsplit 60\nfoot 0 1 1 80 1 0 1\n";
        old.close();
        MidiConfig c;
        bool ok = c.load((dir / "ancien.cfg").string());
        CHECK(ok && c.route[3].in == "*" && c.route[2].in == "*" && c.route[2].inChannel == 2 && c.foot[0].number == 80,
              "ancien midi.cfg (clavier partagé, canal 2) repris : Basse et Synthé écoutent, canal 2");
        std::ofstream old2(dir / "ancien2.cfg");
        old2 << "kbMode 1\n";
        old2.close();
        MidiConfig c2;
        c2.load((dir / "ancien2.cfg").string());
        CHECK(c2.route[2].in == "*" && c2.route[3].in.empty(), "ancien mode « Basse » repris");
    }

    std::printf("\n%s (%d échec%s)\n", failures ? "ÉCHEC" : "TOUT EST BON", failures, failures > 1 ? "s" : "");
    return failures ? 1 : 0;
}

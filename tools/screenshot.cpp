// Capture de l'écran de l'application sans fenêtre (fichier BMP).
// Usage : screenshot <sortie.bmp> [piste sélectionnée 0-3] [secondes de lecture]
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../core/app.h"

static void writeBmp(const char* path, const Canvas& c) {
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    int w = c.width(), h = c.height();
    uint32_t dataSize = (uint32_t)w * h * 4;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("BM", 1, 2, f); w32(54 + dataSize); w32(0); w32(54);
    w32(40); w32(w); w32((uint32_t)-h); w16(1); w16(32); w32(0); w32(dataSize); w32(2835); w32(2835); w32(0); w32(0);
    std::fwrite(c.pixels(), 4, (size_t)w * h, f);
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s out.bmp [track] [sec]\n", argv[0]); return 1; }
    int trackSel = argc > 2 ? std::atoi(argv[2]) : 0;
    float secs = argc > 3 ? (float)std::atof(argv[3]) : 1.3f;
    Engine e;
    e.setSampleRate(48000);
    App app(e, argc > 5 ? argv[5] : "");
    app.skipBoot();
    if (const char* sg = std::getenv("SIG")) { int n = 4, d = 4; std::sscanf(sg, "%d/%d", &n, &d); e.song.setSignature(n, d); }
    if (std::getenv("NOMS")) {   // noms de sons longs (morceaux JossLink) : ils doivent tenir partout
        const char* n[] = {"CLAP DRM16", "Hihat Closed Joss", "Tom 505 Low Joss", "Snare Acoustique Ballade Rimshot", "Conga Hi", "Crash 2", "Kick", "Supercalifragilisticexpialidocious"};
        auto* dk = dynamic_cast<DrumKit*>(e.song.tracks[0].inst.get());
        for (int p = 0; p < 8 && dk; p++) { auto smp = std::make_shared<Sample>(); smp->name = n[p]; smp->L.assign(64, 0.f); smp->R.assign(64, 0.f); dk->setSample(p, smp); }
    }
    for (int i = 0; i < trackSel; i++) app.button(Btn::TRACK_NEXT);
    std::string mode0 = argc > 4 ? argv[4] : "session";
    if (mode0 == "arr") {   // Arrangement : toutes les scènes deux fois, et le morceau qui joue
        app.touchDown(1000, 20); app.touchUp(1000, 20);
        for (int k = 0; k < 2; k++) { app.touchDown(400, 80); app.touchUp(400, 80); }
        app.touchDown(500, 200 + 3 * 76 + 30); app.touchUp(500, 200 + 3 * 76 + 30);   // ligne 4 dans un bloc
    }
    if (mode0 == "arrjoss") { app.touchDown(1000, 20); app.touchUp(1000, 20); app.touchDown(150, 88); app.touchUp(150, 88); }   // Arrangement, morceau lancé
    else if (mode0 == "scenes") { app.touchDown(1080, 600); app.touchMove(1080, 300); app.touchMove(1080, 120); app.touchUp(1080, 120); app.button(Btn::PLAY); }   // Session défilée
    else app.button(Btn::PLAY);
    std::vector<float> buf(512 * 2);
    int blocks = (int)(secs * 48000 / 512);
    for (int i = 0; i < blocks; i++) {
        e.render(buf.data(), 512);
        if (i % 6 == 0) app.update(512 * 6 / 48000.f);
    }
    if (const char* b = std::getenv("BANK")) app.padBankButton(std::atoi(b));
    // Vue : "session" (défaut), "edit" (séquenceur du clip de la scène 1), "inst" (réglages)
    std::string mode = argc > 4 ? argv[4] : "session";
    int cx = 10 + trackSel * 256;
    if (mode == "edit")
        for (int k = 0; k < 2; k++) { app.touchDown(cx + 150, 124 + 50); app.touchUp(cx + 150, 124 + 50); app.update(0.1f); }
    if (mode == "reglages") app.button(Btn::MENU);
    if (mode == "proj") { app.touchDown(30, 20); app.touchUp(30, 20); }
    if (mode == "menu") { app.touchDown(cx + 150, 124 + 50); for (int k = 0; k < 40; k++) app.update(0.02f); app.touchUp(cx + 150, 124 + 50); }
    if (mode == "keys") { app.touchDown(30, 20); app.touchUp(30, 20); app.touchDown(600, 156); app.touchUp(600, 156); }
    if (mode == "setlists") { app.touchDown(30, 20); app.touchUp(30, 20); app.touchDown(100, 100); app.touchUp(100, 100); }
    if (mode == "sorties") { e.trackOut[0] = Engine::OUT_3; e.trackOut[1] = Engine::OUT_34; app.button(Btn::MENU); app.touchDown(100, 633); app.touchUp(100, 633); }
    if (mode == "concert") { app.setShift(true); app.button(Btn::TAP); app.setShift(false); }
    if (mode == "choix") { app.beginStartChoice(6.f); app.update(2.3f); }
    if (mode == "master") { app.button(Btn::MENU); app.touchDown(100, 318); app.touchUp(100, 318); app.touchDown(700, 700); app.touchUp(700, 700); app.touchDown(837, 486); app.touchUp(837, 486); }
    if (mode == "drumbus") { app.touchDown(100, 80); app.touchUp(100, 80); app.touchDown(300, 366); app.touchUp(300, 366); }
    if (mode.rfind("sl", 0) == 0) {   // setlist : slsession, slarr, slgrid (dossier de données en 5e argument)
        app.testSetlist("SetList_2026", 2);
        if (mode == "slsession" || mode == "slgrid") { app.touchDown(865, 26); app.touchUp(865, 26); }
        if (mode == "slgrid") { app.touchDown(500, 85); app.touchUp(500, 85); }
        if (mode == "slplay") { app.touchDown(1000, 20); app.touchUp(1000, 20); app.touchDown(150, 88); app.touchUp(150, 88); app.touchDown(1240, 88); app.touchUp(1240, 88); }
    }
    if (mode == "inst") { app.touchDown(cx + 100, 80); app.touchUp(cx + 100, 80); }
    app.update(0.01f);
    app.render();
    writeBmp(argv[1], app.screen());
    return 0;
}

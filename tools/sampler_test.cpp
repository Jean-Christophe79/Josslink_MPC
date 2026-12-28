// Test du sampler sans fenêtre : une fausse entrée audio passe par le seuil, l'enregistrement,
// le fichier WAV, la coupe, l'assignation à un pad et au Synthé. Écrit aussi des captures.
// Usage : sampler_test <dossier de travail>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <vector>
#include "../core/app.h"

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

// Rend `sec` secondes et renvoie le RMS (dBFS) de la sortie.
static float renderRms(Engine& e, App& app, float sec, float* diffLR = nullptr) {
    std::vector<float> buf(512 * 2);
    double sum = 0, diff = 0; long n = 0;
    for (int b = 0; b < (int)(sec * 48000 / 512); b++) {
        e.render(buf.data(), 512);
        for (int i = 0; i < 512; i++) {
            sum += buf[2 * i] * buf[2 * i] + buf[2 * i + 1] * buf[2 * i + 1];
            diff += std::fabs(buf[2 * i] - buf[2 * i + 1]);
            n += 2;
        }
        app.update(512 / 48000.f);
    }
    if (diffLR) *diffLR = (float)(diff / (n / 2));
    return 10.f * std::log10((float)(sum / n) + 1e-12f);
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s dossier\n", argv[0]); return 1; }
    fs::path dir = fs::path(argv[1]) / "Samples";
    fs::remove_all(dir);
    Engine e;
    e.setSampleRate(48000);
    App app(e, argv[1]);
    app.skipBoot();
    app.button(Btn::MENU); tap(app, 100, 423); tap(app, 700, 178);   // MENU → Samples → Enregistrer

    // --- Fausse entrée à 44,1 kHz : souffle faible, puis un coup « stéréo » (G 220 Hz, D 330 Hz).
    const float IN_SR = 44100.f;
    std::vector<float> in;
    auto push = [&](float l, float r) { in.push_back(l); in.push_back(r); };
    unsigned seed = 1;
    auto noise = [&]() { seed = seed * 1664525u + 1013904223u; return ((seed >> 9) / 4194304.f - 1.f) * 0.002f; };
    for (int i = 0; i < (int)(0.3f * IN_SR); i++) push(noise(), noise());           // -54 dB : sous le seuil
    for (int i = 0; i < (int)(0.5f * IN_SR); i++) {
        float t = i / IN_SR, env = std::exp(-t * 6.f) * 0.6f;
        push(env * std::sin(6.2831853f * 220.f * t), env * std::sin(6.2831853f * 330.f * t));
    }
    for (int i = 0; i < (int)(0.2f * IN_SR); i++) push(noise(), noise());
    auto feedAll = [&]() { for (size_t f = 0; f < in.size() / 2; f += 256) e.feedInput(&in[f * 2], (int)std::min<size_t>(256, in.size() / 2 - f), IN_SR); };

    e.feedInput(in.data(), 64, IN_SR);   // l'entrée « démarre »
    tap(app, 80, 390);                   // ● Armer
    CHECK(e.recorder.state() == Recorder::ARMED, "armé");
    feedAll();
    CHECK(e.recorder.state() == Recorder::RECORDING, "déclenché par le seuil");
    app.update(0.1f);
    app.render();
    writeBmp((fs::path(argv[1]) / "sampler_rec.bmp").string(), app.screen());
    tap(app, 160, 446);                  // ■ Stop
    CHECK(e.recorder.state() == Recorder::IDLE, "arrêté");

    fs::path f1 = dir / "Sample 001.wav";
    CHECK(fs::exists(f1), "fichier %s écrit", f1.filename().c_str());
    SamplePtr s = loadWav(f1.string());
    CHECK(s && s->sr == IN_SR, "relu, %g Hz", s ? s->sr : 0.f);
    if (!s) return 1;
    float dur = s->seconds();
    CHECK(dur > 0.70f && dur < 0.73f, "durée %.3f s (0,7 s + ~20 ms avant le seuil)", dur);
    // Le début (pré-enregistrement) est calme, l'attaque arrive vers 20 ms.
    float early = 0, att = 0;
    for (size_t i = 0; i < (size_t)(0.015f * IN_SR); i++) early = std::max(early, std::fabs(s->L[i]));
    for (size_t i = (size_t)(0.02f * IN_SR); i < (size_t)(0.03f * IN_SR); i++) att = std::max(att, std::fabs(s->L[i]));
    CHECK(early < 0.01f && att > 0.3f, "pré-enregistrement calme (%.4f), attaque présente (%.2f)", early, att);
    float lr = 0;
    for (size_t i = 0; i < s->frames(); i++) lr = std::max(lr, std::fabs(s->L[i] - s->R[i]));
    CHECK(lr > 0.1f, "stéréo conservée (écart G/D %.2f)", lr);

    // --- Coupe : on déplace le marqueur de début au milieu de la forme d'onde, puis « Couper ».
    app.touchDown(332, 200); app.touchMove(330 + 470, 200); app.touchUp(800, 200);
    tap(app, 580, 414);                  // Couper
    SamplePtr s2 = loadWav(f1.string());
    CHECK(s2 && std::fabs(s2->seconds() - dur / 2) < 0.01f, "coupé : %.3f s", s2 ? s2->seconds() : 0.f);
    tap(app, 745, 414);                  // Normaliser
    SamplePtr s3 = loadWav(f1.string());
    float pk = 0;
    for (size_t i = 0; s3 && i < s3->frames(); i++) pk = std::max({pk, std::fabs(s3->L[i]), std::fabs(s3->R[i])});
    CHECK(pk > 0.95f && pk < 0.99f, "normalisé, crête %.3f", pk);
    tap(app, 1065, 414);                 // Annuler
    SamplePtr s4 = loadWav(f1.string());
    CHECK(s4 && s2 && s4->frames() == s2->frames(), "annuler revient à la version coupée");
    tap(app, 745, 414);                  // Normaliser à nouveau (la fin d'un son qui décroît est faible)

    // --- Assignation au pad 1 de Drums (mini-pad en bas à gauche) et lecture.
    tap(app, 400, 496);                  // [Drums]
    renderRms(e, app, 0.5f);             // silence
    tap(app, 400, 750);                  // mini-pad 1 : assigne et joue
    float diff = 0;
    float rms = renderRms(e, app, 0.4f, &diff);
    CHECK(rms > -40.f, "pad 1 joue le sample : %.1f dBFS", rms);
    CHECK(diff > 0.01f, "lecture stéréo (écart G/D moyen %.3f)", diff);
    const char* nm = e.song.tracks[0].inst->soundName(0);
    CHECK(std::string(nm) == "Sample 001", "nom du pad : %s", nm);
    app.update(0.05f);
    app.render();
    writeBmp((fs::path(argv[1]) / "sampler_drums.bmp").string(), app.screen());

    // --- Synthé en mode Sample : do3 (60) = hauteur d'origine, do4 une octave au-dessus.
    tap(app, 720, 496);                  // [Synthé]
    tap(app, 540, 560);                  // Charger dans le Synthé
    CHECK(e.song.tracks[3].inst->params[0].index() == PolySynth::SND_SAMPLE, "Synthé passé sur « Sample »");
    e.liveNoteOn(3, 60, 110);
    float rs = renderRms(e, app, 0.25f);
    e.liveNoteOff(3, 60);
    renderRms(e, app, 1.0f);
    CHECK(rs > -40.f, "Synthé joue le sample : %.1f dBFS", rs);
    app.render();
    writeBmp((fs::path(argv[1]) / "sampler_synth.bmp").string(), app.screen());

    // --- Écoute de l'entrée.
    e.recorder.monitor = true;
    double sum = 0; long cnt = 0;
    std::vector<float> ob(512 * 2);
    size_t fpos = (size_t)(0.3f * IN_SR);   // début du coup
    for (int k = 0; k < 20; k++) {           // l'entrée et la sortie avancent ensemble
        size_t nIn = 470;                    // ≈ 512 × 44,1/48
        e.feedInput(&in[fpos * 2], (int)nIn, IN_SR); fpos += nIn;
        e.render(ob.data(), 512);
        for (float v : ob) { sum += v * v; cnt++; }
    }
    float rm = 10.f * std::log10((float)(sum / cnt) + 1e-12f);
    CHECK(rm > -40.f, "écoute de l'entrée : %.1f dBFS", rm);
    e.recorder.monitor = false;

    // --- La bibliothèque recharge le fichier.
    App app2(e, argv[1]);
    app2.skipBoot();
    app2.button(Btn::MENU); tap(app2, 100, 423); tap(app2, 700, 178);
    tap(app2, 100, 556);                 // 1re ligne de la bibliothèque
    app2.update(0.05f);
    app2.render();
    writeBmp((fs::path(argv[1]) / "sampler_lib.bmp").string(), app2.screen());
    CHECK(e.previewing(), "sample rechargé et en écoute");

    // --- La démo du séquenceur sonne toujours (rendu stéréo des pistes).
    std::printf("\n%s (%d échec%s)\n", failures ? "ÉCHEC" : "TOUT EST BON", failures, failures > 1 ? "s" : "");
    return failures ? 1 : 0;
}

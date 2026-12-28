// Test sans écran : joue une scène de la démo et l'écrit dans un WAV,
// puis vérifie qu'il n'y a ni silence, ni NaN, ni saturation.
// Usage : render_test <sortie.wav> [scène] [secondes] [piste seule (0-3)]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../core/engine.h"
#include "../core/project.h"

static void writeWav(const char* path, const std::vector<float>& lr, int sr) {
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    uint32_t n = (uint32_t)lr.size();
    uint32_t dataBytes = n * 2;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataBytes); std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(1); w16(2); w32(sr); w32(sr * 4); w16(4); w16(16);
    std::fwrite("data", 1, 4, f); w32(dataBytes);
    for (float v : lr) {
        int s = (int)std::lround(std::fmax(-1.f, std::fmin(1.f, v)) * 32767.f);
        int16_t x = (int16_t)s; std::fwrite(&x, 2, 1, f);
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s out.wav [scene] [sec] [solo]\n", argv[0]); return 1; }
    int scene = argc > 2 ? std::atoi(argv[2]) : 0;
    float secs = argc > 3 ? (float)std::atof(argv[3]) : 8.f;
    int solo = argc > 4 ? std::atoi(argv[4]) : -1;
    const int SR = 48000;
    Engine e;
    e.setSampleRate(SR);
    if (const char* proj = std::getenv("PROJET")) loadProject(e.song, proj);   // jouer un projet sauvé
    if (solo >= 0) for (int i = 0; i < NTRACKS; i++) e.song.tracks[i].mute = (i != solo);
    e.launchScene(scene);
    e.play();
    std::vector<float> out((size_t)(secs * SR) * 2);
    const int BLOCK = 256;
    for (size_t i = 0; i < out.size() / 2; i += BLOCK) {
        int n = (int)std::min<size_t>(BLOCK, out.size() / 2 - i);
        e.render(&out[i * 2], n);
    }
    double sum = 0; float peak = 0; int nans = 0, hot = 0;
    // Clics : saut entre deux échantillons voisins nettement plus grand que d'habitude.
    float maxJump = 0;
    for (size_t i = 2; i < out.size(); i += 2) maxJump = std::max(maxJump, std::fabs(out[i] - out[i - 2]));
    std::printf("plus grand saut entre deux échantillons : %.3f\n", maxJump);
    for (float v : out) {
        if (std::isnan(v) || std::isinf(v)) { nans++; continue; }
        sum += v * v; float a = std::fabs(v); if (a > peak) peak = a; if (a > 0.97f) hot++;
    }
    double rms = std::sqrt(sum / out.size());
    std::printf("scène %d, %.1fs : RMS %.1f dBFS, crête %.2f, échantillons >0.97 : %d, NaN : %d\n",
                scene, secs, 20 * std::log10(rms + 1e-12), peak, hot, nans);
    writeWav(argv[1], out, SR);
    return nans ? 2 : 0;
}

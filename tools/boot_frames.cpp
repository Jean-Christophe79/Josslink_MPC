// Images de l'écran de démarrage à quelques instants (BMP).
// Usage : boot_frames <dossier> [secondes…]
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../core/app.h"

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

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s dossier [secondes...]\n", argv[0]); return 1; }
    Engine e;
    App app(e);
    float now = 0.f;
    for (int i = 2; i < argc; i++) {
        float t = (float)std::atof(argv[i]);
        app.update(t - now); now = t;
        app.render();
        writeBmp(std::string(argv[1]) + "/boot_" + argv[i] + ".bmp", app.screen());
    }
    return 0;
}

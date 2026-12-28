// Vérifie le décodeur FLAC : chaque fichier .flac du dossier est comparé, échantillon par échantillon,
// au WAV produit par afconvert (même nom + .wav dans le dossier de référence).
#include <cmath>
#include <cstdio>
#include <dirent.h>
#include <string>
#include "../core/sample.h"
int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s dossier_flac dossier_wav\n", argv[0]); return 1; }
    int files = 0, fails = 0;
    DIR* d = opendir(argv[1]);
    while (dirent* e = d ? readdir(d) : nullptr) {
        std::string n = e->d_name;
        if (n.size() < 6 || n.substr(n.size() - 5) != ".flac") continue;
        auto a = loadFlac(std::string(argv[1]) + "/" + n);
        auto b = loadWav(std::string(argv[2]) + "/" + n + ".wav");
        files++;
        if (!a || !b) { std::printf("ÉCHEC lecture %s (%s)\n", n.c_str(), !a ? "flac" : "wav"); fails++; continue; }
        float worst = 0;
        size_t m = std::min(a->frames(), b->frames());
        for (size_t i = 0; i < m; i++) worst = std::fmax(worst, std::fmax(std::fabs(a->L[i] - b->L[i]), std::fabs(a->R[i] - b->R[i])));
        bool ok = a->frames() == b->frames() && worst < 1e-6f && a->sr == b->sr;
        if (!ok) { fails++; std::printf("ÉCHEC %s : %zu/%zu images, %g Hz/%g, écart %g\n", n.c_str(), a->frames(), b->frames(), a->sr, b->sr, worst); }
    }
    std::printf("%d fichiers, %d échec(s)\n", files, fails);
    return fails ? 1 : 0;
}

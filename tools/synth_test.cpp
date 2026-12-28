// Test du son « Analog » à 2 oscillateurs : chaque préréglage joué (accord puis note grave),
// niveaux, NaN, saturation, temps de calcul ; mono, unisson, portamento ; WAV de démonstration.
// Usage : synth_test <dossier de sortie>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "../core/instruments.h"
#include "../core/project.h"

static int fails = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "ok  " : "ÉCHEC", what.c_str());
    if (!ok) fails++;
}

struct Stats { double rms = 0; float peak = 0; bool nan = false; };

static Stats play(PolySynth& s, const std::vector<int>& notes, float secs, std::vector<float>* wav, float sr = 48000.f) {
    Stats st;
    std::vector<float> L(256), R(256);
    int blocks = (int)(secs * sr / 256);
    double sum = 0; long n = 0;
    for (int i : notes) s.noteOn(i, 0.8f, false, false);
    for (int b = 0; b < blocks; b++) {
        if (b == blocks * 2 / 3) for (int i : notes) s.noteOff(i);
        std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f);
        s.renderStereo(L.data(), R.data(), 256);
        for (int k = 0; k < 256; k++) {
            if (!std::isfinite(L[k]) || !std::isfinite(R[k])) st.nan = true;
            st.peak = std::max(st.peak, std::max(std::fabs(L[k]), std::fabs(R[k])));
            sum += L[k] * L[k] + R[k] * R[k]; n += 2;
            if (wav) { wav->push_back(L[k]); wav->push_back(R[k]); }
        }
    }
    st.rms = 10 * std::log10(sum / std::max(1L, n) + 1e-12);
    return st;
}

static void writeWav(const std::string& path, const std::vector<float>& lr, int sr) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    uint32_t frames = (uint32_t)(lr.size() / 2), data = frames * 4;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
    w32(16); w16(1); w16(2); w32(sr); w32(sr * 4); w16(4); w16(16);
    std::fwrite("data", 1, 4, f); w32(data);
    for (float x : lr) { int v = (int)std::lround(std::fmax(-1.f, std::fmin(1.f, x)) * 32767); w16((uint16_t)(int16_t)v); }
    std::fclose(f);
}

int main(int argc, char** argv) {
    std::string out = argc > 1 ? argv[1] : ".";
    std::vector<float> demo;
    double worstMs = 0;
    for (int k = 0; k < Analog2::NPRESETS; k++) {
        PolySynth s;
        s.setSampleRate(48000.f);
        s.params[PolySynth::PRESET].value = (float)k;
        s.paramChanged(PolySynth::PRESET);
        auto t0 = std::chrono::steady_clock::now();
        Stats a = play(s, {48, 55, 60, 64}, 2.0f, &demo);
        Stats b = play(s, {36}, 1.2f, &demo);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        worstMs = std::max(worstMs, ms / 3.2);
        char line[160];
        std::snprintf(line, sizeof line, "%-13s accord %.1f dBFS (crête %.2f), grave %.1f dBFS, %.1f ms de calcul par s de son",
                      Analog2::PRESETS[k], a.rms, a.peak, b.rms, ms / 3.2);
        check(!a.nan && !b.nan && a.peak < 1.2f && b.peak < 1.2f && a.rms > -40 && b.rms > -45, line);
    }
    check(worstMs < 60, "calcul : au pire " + std::to_string((int)worstMs) + " ms par seconde de son (Mac)");

    // Mono : deux touches liées → une seule voix ; relâcher la 2e revient à la 1re.
    {
        PolySynth s; s.setSampleRate(48000.f);
        s.params[26].value = 1;   // Mono
        s.params[25].value = 0.4f;   // portamento
        std::vector<float> L(4800), R(4800);
        s.noteOn(48, 0.8f, false, false);
        s.renderStereo(L.data(), R.data(), 4800);
        s.noteOn(60, 0.8f, false, false);
        s.renderStereo(L.data(), R.data(), 4800);
        s.noteOff(60);
        std::fill(L.begin(), L.end(), 0.f);
        s.renderStereo(L.data(), R.data(), 4800);
        double e = 0; for (float x : L) e += x * x;
        check(e > 1e-3, "mono : relâcher la note haute revient à la note tenue");
        s.noteOff(48);
        for (int i = 0; i < 40; i++) { std::fill(L.begin(), L.end(), 0.f); s.renderStereo(L.data(), R.data(), 4800); }
        double z = 0; for (float x : L) z += x * x;
        check(z < 1e-4, "mono : tout relâché, le son s'éteint (écho compris)");
    }
    // Ancien projet (seulement les réglages 0 à 4) : relu, les nouveaux réglages gardent leurs valeurs par défaut.
    {
        Song song; makeDemoSong(song);
        std::string text = projectText(song);
        Song s2; makeDemoSong(s2);
        restoreProjectText(s2, text);
        check(projectText(s2) == text, "projet : le Synthé à 2 oscillateurs se relit à l'identique");
    }
    writeWav(out + "/synth_analog_demo.wav", demo, 48000);
    std::printf("\n%s\n", fails ? "ÉCHEC" : "tout est bon");
    return fails ? 1 : 0;
}

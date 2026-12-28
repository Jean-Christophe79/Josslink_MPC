// Briques de traitement du signal, sans dépendance.
#pragma once
#include <cmath>
#include <cstdint>

namespace dsp {

constexpr float PI = 3.14159265358979f;
constexpr float TWO_PI = 6.28318530717959f;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

inline float mtof(float midi) { return 440.f * std::pow(2.f, (midi - 69.f) / 12.f); }

// tanh rapide (approximation de Padé), bornée.
inline float softclip(float x) {
    x = clampf(x, -3.f, 3.f);
    return x * (27.f + x * x) / (27.f + 9.f * x * x);
}

// Coefficient de décroissance exponentielle : env *= coef à chaque échantillon.
inline float decayCoef(float seconds, float sr) {
    if (seconds <= 0.f) return 0.f;
    return std::exp(-1.f / (seconds * sr));
}

struct Rng {
    uint32_t s = 0x1234567u;
    float next() {  // -1 .. 1
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (float)s / 2147483648.f - 1.f;
    }
};

// Correction anti-repliement pour les ondes en dents de scie / carrées.
inline float polyblep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}

struct Osc {
    float phase = 0.f;
    float saw(float freq, float sr) {
        float dt = freq / sr;
        float v = 2.f * phase - 1.f - polyblep(phase, dt);
        phase += dt; if (phase >= 1.f) phase -= 1.f;
        return v;
    }
    float square(float freq, float sr, float pw = 0.5f) {
        float dt = freq / sr;
        float v = (phase < pw ? 1.f : -1.f);
        v += polyblep(phase, dt);
        float t2 = phase - pw; if (t2 < 0.f) t2 += 1.f;
        v -= polyblep(t2, dt);
        phase += dt; if (phase >= 1.f) phase -= 1.f;
        return v;
    }
    float sine(float freq, float sr) {
        float v = std::sin(TWO_PI * phase);
        phase += freq / sr; if (phase >= 1.f) phase -= 1.f;
        return v;
    }
    // Carré « brut » (sons métalliques des charleys, où le repliement fait partie du son).
    float rawSquare(float freq, float sr) {
        float v = phase < 0.5f ? 1.f : -1.f;
        phase += freq / sr; if (phase >= 1.f) phase -= 1.f;
        return v;
    }
};

// Filtre à variable d'état (topologie TPT, stable même avec des réglages extrêmes).
struct SVF {
    float ic1 = 0.f, ic2 = 0.f, a1 = 0.f, a2 = 0.f, a3 = 0.f, k = 1.f;
    float lp = 0.f, bp = 0.f, hp = 0.f;
    void set(float fc, float q, float sr) {
        fc = clampf(fc, 10.f, sr * 0.45f);
        float g = std::tan(PI * fc / sr);
        k = 1.f / (q < 0.05f ? 0.05f : q);
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void process(float v0) {
        float v3 = v0 - ic2;
        float v1 = a1 * ic1 + a2 * v3;
        float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2;
        lp = v2; bp = v1; hp = v0 - k * v1 - v2;
    }
    void reset() { ic1 = ic2 = 0.f; }
};

// Filtre en échelle à 3 pôles (18 dB/oct) avec saturation dans la boucle :
// le caractère des basses acides. res de 0 à ~7.5 (auto-oscillation vers 8).
struct Ladder3 {
    float s[3] = {0.f, 0.f, 0.f};
    float process(float x, float fc, float res, float sr) {
        // Sur-échantillonnage x2 pour que la résonance reste stable dans les aigus.
        float g = 1.f - std::exp(-TWO_PI * clampf(fc, 20.f, sr * 0.45f) / (2.f * sr));
        for (int i = 0; i < 2; i++) {
            float in = softclip(x - res * s[2]);
            s[0] += g * (in - s[0]);
            s[1] += g * (s[0] - s[1]);
            s[2] += g * (s[1] - s[2]);
        }
        return s[2];
    }
    void reset() { s[0] = s[1] = s[2] = 0.f; }
};

// Enveloppe ADSR à segments exponentiels.
struct ADSR {
    enum Stage { OFF, ATT, DEC, SUS, REL } stage = OFF;
    float value = 0.f;
    float a = 0.01f, d = 0.2f, s = 0.7f, r = 0.2f;  // secondes / niveau
    void gateOn() { stage = ATT; }
    void gateOff() { if (stage != OFF) stage = REL; }
    float next(float sr) {
        switch (stage) {
            case OFF: value = 0.f; break;
            case ATT:
                value += (1.2f - value) * (1.f - decayCoef(a > 0.0005f ? a : 0.0005f, sr));
                if (value >= 1.f) { value = 1.f; stage = DEC; }
                break;
            case DEC:
                value = s + (value - s) * decayCoef(d, sr);
                if (std::fabs(value - s) < 0.0005f) stage = SUS;
                break;
            case SUS: value = s; break;
            case REL:
                value *= decayCoef(r > 0.002f ? r : 0.002f, sr);
                if (value < 0.0002f) { value = 0.f; stage = OFF; }
                break;
        }
        return value;
    }
    bool active() const { return stage != OFF; }
};

}  // namespace dsp

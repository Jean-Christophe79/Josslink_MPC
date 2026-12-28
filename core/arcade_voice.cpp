// Les voix du casse-briques : un petit synthétiseur de parole, comme les puces parlantes des vieilles consoles.
// Chaque phrase est une suite de sons (lettre + durée en ms). Voix graves de robot et voix féminines soufflées.
#include "arcade.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace dsp;

namespace {
const float VSR = ArcadeSound::VOICE_SR;
// Résonances de la bouche (Hz), part de cordes vocales, part de souffle, hauteur et largeur du souffle.
struct Mouth { float f1, f2, f3, voiced, noise, nf, nq; };
Mouth mouth(char c) {
    switch (c) {
        case 'j': return {280, 1750, 2300, 0.55f, 0.24f, 2500, 2.0f};
        case 's': return {350, 1600, 2600, 0.00f, 0.20f, 6000, 1.6f};
        case 'o': return {570, 940, 2500, 1.00f, 0.f, 1500, 1.f};      // Joss, encore
        case 'O': return {400, 760, 2400, 1.00f, 0.f, 1500, 1.f};      // oh
        case 'A': return {620, 980, 2450, 0.90f, 0.f, 1500, 1.f};      // an
        case 'a': return {720, 1300, 2500, 1.00f, 0.f, 1500, 1.f};
        case 'u': return {290, 760, 2200, 0.80f, 0.f, 1500, 1.f};      // le « ou » de oui
        case 'i': return {290, 2250, 3000, 0.90f, 0.f, 1500, 1.f};
        case 'e': return {400, 2050, 2650, 1.00f, 0.f, 1500, 1.f};
        case 'm': return {250, 1050, 2200, 0.45f, 0.f, 1500, 1.f};
        case 'n': return {260, 1500, 2400, 0.42f, 0.f, 1500, 1.f};
        case 'r': return {480, 1150, 2300, 0.35f, 0.22f, 1300, 1.5f};
        case 'v': return {300, 1200, 2300, 0.45f, 0.14f, 3500, 1.f};
        case 'z': return {300, 1600, 2500, 0.45f, 0.14f, 5500, 1.6f};
        case 'k': return {400, 1500, 2400, 0.00f, 0.30f, 1800, 2.5f};
        case 'h': return {520, 1100, 2500, 0.00f, 0.22f, 1300, 0.7f};  // soupir
        default:  return {450, 1100, 2400, 0.00f, 0.f, 1500, 1.f};     // silence
    }
}
struct Phrase { int say; const char* text; float hz0, hz1, bend, vibrato, breath, size; };
// size : 1 = homme, 1,17 = femme. bend : la hauteur monte (+) ou plonge (-) au milieu, en demi-tons.
const Phrase PHRASES[] = {
    {ArcadeSound::SOFT, "h140 j150 o520 s480", 205, 158, 2, 0.35f, 0.75f, 1.17f},
    {ArcadeSound::SOFT, "m420 _60 j130 o480 s420", 190, 165, 3, 0.4f, 0.60f, 1.17f},
    {ArcadeSound::SOFT, "j120 o360 s260", 92, 74, 0, 0.1f, 0.12f, 0.96f},
    {ArcadeSound::OH, "h90 O420 _70 j130 o520 s420", 250, 165, 3, 0.5f, 0.55f, 1.17f},
    {ArcadeSound::OH, "j130 o430 s260 _160 A260 k70 o330 r160", 215, 160, 2, 0.45f, 0.60f, 1.17f},
    {ArcadeSound::OH, "O300 _40 j110 o380 s240", 128, 80, 4, 0.2f, 0.12f, 1.0f},
    {ArcadeSound::YES, "u90 i300 _60 j110 o420 s300", 225, 330, 2, 0.5f, 0.35f, 1.18f},
    {ArcadeSound::YES, "O200 u90 i340 _50 j110 o460 s320", 205, 300, 4, 0.6f, 0.45f, 1.17f},
    {ArcadeSound::YES, "v80 a160 z110 i240 _40 j100 o360 s260", 215, 290, 3, 0.4f, 0.35f, 1.17f},
    {ArcadeSound::YES, "u80 i220 _40 j90 o340 s240", 105, 160, 2, 0.2f, 0.08f, 1.0f},
    {ArcadeSound::LOST, "O260 _40 n110 A420 _80 j130 o520 s420", 245, 140, -2, 0.6f, 0.50f, 1.17f},
    {ArcadeSound::LOST, "n100 A300 _60 j110 o560 s260", 120, 58, 0, 0.5f, 0.10f, 0.95f},
    {ArcadeSound::BRAVO, "m380 u80 i320 _90 j130 o520 s420", 200, 235, 4, 0.5f, 0.55f, 1.17f},
    {ArcadeSound::BRAVO, "j110 o520 s420 _80 h260", 260, 180, 4, 0.7f, 0.50f, 1.18f},
    {ArcadeSound::BRAVO, "j100 o200 s120 _50 j100 o200 s120 _50 j110 o420 s300", 96, 140, 0, 0.2f, 0.08f, 1.0f},
    {ArcadeSound::COME, "h200 j150 o560 s460 _140 j130 o420 s480", 220, 160, 3, 0.45f, 0.70f, 1.17f},
    {ArcadeSound::COME, "m320 _70 j130 o520 s380 _120 v90 i110 e300", 200, 215, 2, 0.4f, 0.60f, 1.17f},
    {ArcadeSound::BACK, "A300 k70 o360 r180 _120 j130 o560 s460", 225, 155, 3, 0.55f, 0.60f, 1.17f},
    {ArcadeSound::BACK, "j120 o620 s300 _100 A240 k60 o420 r200", 110, 62, 0, 0.4f, 0.12f, 0.95f},
};

std::vector<float> speak(const Phrase& p, uint32_t seed, float detune = 1.f) {
    struct Seg { Mouth m; int n; bool burst; };
    std::vector<Seg> segs;
    int total = 0;
    for (const char* c = p.text; *c;) {
        if (*c == ' ') { c++; continue; }
        char ph = *c++;
        int ms = (int)std::strtol(c, const_cast<char**>(&c), 10);
        segs.push_back({mouth(ph), (int)(ms * VSR / 1000.f), ph == 'k'});
        total += segs.back().n;
    }
    Rng nz; nz.s = seed * 7919u | 1u;
    std::vector<float> out((size_t)total + (size_t)(VSR * 0.12f));
    Mouth m = segs[0].m; m.voiced = m.noise = 0.f;
    SVF a, b, c3, nb;
    float ph = 0.f, tilt = 0.f, hold = 0.f, vib = 0.f;
    size_t k = 0; int left = segs[0].n;
    const float glide = 1.f - std::exp(-16.f / (0.026f * VSR));   // la bouche met 26 ms à changer de forme
    for (size_t i = 0; i < out.size(); i++) {
        while (left <= 0 && k + 1 < segs.size()) left = segs[++k].n;
        Mouth to = left > 0 ? segs[k].m : mouth('_');
        if (left > 0 && segs[k].burst && left > segs[k].n / 2) to.noise = 0.f;   // le k : un silence, puis l'éclat
        left--;
        if (i % 16 == 0) {
            float* x = &m.f1; const float* y = &to.f1;
            for (int q = 0; q < 7; q++) x[q] += (y[q] - x[q]) * glide;
            a.set(m.f1 * p.size, 6.5f, VSR); b.set(m.f2 * p.size, 9.f, VSR); c3.set(m.f3 * p.size, 9.f, VSR);
            nb.set(m.nf, m.nq, VSR);
        }
        float u = (float)i / total, s = i / VSR;
        vib = std::sin(TWO_PI * 5.4f * s) * p.vibrato * std::min(1.f, u * 1.6f);
        float hz = p.hz0 * std::pow(p.hz1 / p.hz0, std::min(1.f, u)) * std::exp2((p.bend * std::sin(PI * std::min(1.f, u * 1.3f)) + vib) / 12.f) * detune;
        ph += hz / VSR; ph -= std::floor(ph);
        // Cordes vocales : impulsion arrondie, plus douce quand la voix est soufflée ; le souffle suit l'impulsion.
        float pulse = ph < 0.6f ? std::sin(PI * ph / 0.6f) : 0.f; pulse = pulse * pulse - 0.3f;
        float src = pulse - tilt; tilt += (pulse - tilt) * (0.10f + 0.12f * (1.f - p.breath));
        float air = nz.next() * (0.35f + 0.65f * std::max(0.f, pulse + 0.3f));
        float x = (src * 2.2f * (1.f - 0.55f * p.breath) + air * p.breath * 0.42f) * m.voiced;
        a.process(x); b.process(x); c3.process(x); nb.process(nz.next() * m.noise);
        float y = a.bp * a.k * 1.6f - b.bp * b.k * 1.25f + c3.bp * c3.k * 0.8f + nb.bp * nb.k * 0.8f + src * m.voiced * 0.10f;
        // Puce parlante : peu de bits, et une valeur sur trois sautée (pas sur les « s », qui deviendraient sourds).
        if (m.voiced < 0.3f || i % 3 != 1) hold = std::round(softclip(y * 2.4f) * 40.f) / 40.f;
        out[i] = hold;
    }
    float pk = 0.01f;
    for (float v : out) pk = std::max(pk, std::fabs(v));
    size_t f = (size_t)(VSR * 0.02f);
    for (size_t i = 0; i < out.size(); i++) out[i] *= 0.85f / pk * std::min(1.f, std::min((float)i, (float)(out.size() - 1 - i)) / f);
    return out;
}
}  // namespace

void ArcadeSound::makeVoices() {
    uint32_t seed = 1;
    for (const Phrase& p : PHRASES) says[p.say].push_back(speak(p, seed++));
    // Le chœur du mode JOSS : trois femmes et le robot, un peu décalés, sur un accord mineur.
    static const Phrase CHOIR_P[2] = {{CHOIR, "j130 o900 s520", 196, 220, 3, 0.6f, 0.35f, 1.17f}, {CHOIR, "j110 o240 s130 _40 j110 o240 s130 _40 j120 o800 s500", 196, 262, 2, 0.6f, 0.35f, 1.17f}};
    for (const Phrase& base : CHOIR_P) {
        std::vector<float> mix;
        static const float SEMI[4] = {0.f, 3.f, 7.f, -12.f};
        for (int v = 0; v < 4; v++) {
            Phrase q = base;
            if (v == 3) { q.size = 0.98f; q.breath = 0.1f; }
            std::vector<float> x = speak(q, seed++, std::exp2((SEMI[v] + 0.12f * (v - 1)) / 12.f));
            size_t at = (size_t)(v * 0.017f * VSR);
            if (mix.size() < at + x.size()) mix.resize(at + x.size(), 0.f);
            for (size_t i = 0; i < x.size(); i++) mix[at + i] += x[i] * 0.42f;
        }
        for (float& x : mix) x = softclip(x * 1.2f);
        says[CHOIR].push_back(mix);
    }
}

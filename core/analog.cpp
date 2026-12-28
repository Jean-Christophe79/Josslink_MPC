// Son « Analog » du Synthé : synthé virtuel-analogique à 2 oscillateurs, dans l'esprit des petits
// synthés portables à 4 voix (et du synthé clavier de JossLink).
//   Osc 1 : scie, carré (largeur + PWM par le LFO), triangle, sinus, Supersaw (7 scies), bruit.
//   Osc 2 : scie, carré, triangle, sinus, bruit ; accord (±24 demi-tons), fin (±50 cents), niveau ;
//           synchronisé sur l'osc 1 ou multiplié par lui (anneau).
//   Filtre passe-bas 24 / 12 dB ou passe-haut, résonance, suivi du clavier, enveloppe ADSR (±).
//   Ampli ADSR, LFO (triangle, carré, scie, aléatoire) vers hauteur / filtre / forme,
//   portamento, voix poly (6), mono (dernière note) ou unisson (4 voix désaccordées), chorus, écho.
#include "instruments.h"
#include <algorithm>
#include <cstring>

using namespace dsp;

namespace {

float timeSec(float v) { return 0.001f * std::pow(10.f, v * 4.f); }   // 1 ms … 10 s
float glideSec(float v) { return 0.01f * std::pow(10.f, v * 2.3f); }  // 10 ms … 2 s
float echoSec(float v) { return 0.03f * std::pow(25.f, v); }          // 30 ms … 750 ms
float cutHz(float v) { return 30.f * std::pow(600.f, v); }            // 30 Hz … 18 kHz
int semis(float v) { return (int)std::lround((v * 2.f - 1.f) * 24.f); }
int cents(float v) { return (int)std::lround((v * 2.f - 1.f) * 50.f); }

// Écarts des 6 scies latérales de la Supersaw (proportion de la fréquence pour un désaccord de 1).
const float SUPER[6] = {-0.11002313f, -0.06288439f, -0.01952356f, 0.01991221f, 0.06216538f, 0.10745242f};
const float UNISON[4] = {-0.6f, -0.2f, 0.2f, 0.6f};   // demi-tons × désaccord (12 cents au plus)

inline float frac(float x) { return x - std::floor(x); }
inline float sawB(float ph, float dt) { return 2.f * ph - 1.f - polyblep(ph, dt); }
inline float sqrB(float ph, float dt, float pw) {
    float v = ph < pw ? 1.f : -1.f;
    v += polyblep(ph, dt);
    v -= polyblep(frac(ph - pw + 1.f), dt);
    return v;
}

}  // namespace

void Analog2::setSampleRate(float s) {
    sr = s;
    echoL.assign((size_t)(sr * 0.8f) + 4, 0.f);
    echoR.assign(echoL.size(), 0.f);
    chorus.assign(2048, 0.f);
}

Analog2::Voice* Analog2::freeVoice(int note) {
    for (auto& v : voices) if (v.on && v.note == note && v.held) return &v;   // même note : rejouée sans clic
    for (auto& v : voices) if (!v.on) return &v;
    Voice* best = nullptr;
    for (auto& v : voices) if (!v.held && (!best || v.age < best->age)) best = &v;   // la plus ancienne relâchée
    if (!best) { best = &voices[0]; for (auto& v : voices) if (v.age < best->age) best = &v; }
    return best;
}

void Analog2::start(Voice& v, int note, float vel, float detuneSemis, bool legato) {
    bool fresh = !v.on;
    v.on = true; v.held = true; v.note = note; v.vel = vel; v.age = ++counter;
    v.detune = std::pow(2.f, detuneSemis / 12.f);
    float target = mtof((float)note);
    // Portamento : on part de la dernière hauteur jouée.
    v.glide = P(25) > 0.005f && lastFreq > 0.f ? std::log2(lastFreq / target) : 0.f;
    v.freq = target;
    if (fresh) {
        v.p1 = rng.next() * 0.5f + 0.5f; v.p2 = rng.next() * 0.5f + 0.5f;
        for (float& s : v.sp) s = rng.next() * 0.5f + 0.5f;
        for (auto& f : v.f) f.reset();
    }
    if (!legato || fresh) {
        v.env.a = timeSec(P(3)); v.env.d = timeSec(P(14)); v.env.s = P(15); v.env.r = timeSec(P(4));
        v.fenv.a = timeSec(P(16)); v.fenv.d = timeSec(P(17)); v.fenv.s = P(18); v.fenv.r = timeSec(P(19));
        v.env.gateOn(); v.fenv.gateOn();
    }
}

int Analog2::mode() const { return (int)(P(26) + 0.5f); }

void Analog2::noteOn(int note, float vel) {
    int m = mode();
    if (m == 0) {   // poly
        start(*freeVoice(note), note, vel, 0.f, false);
    } else {
        held.erase(std::remove(held.begin(), held.end(), note), held.end());
        bool legato = !held.empty();
        held.push_back(note);
        int n = m == 1 ? 1 : 4;
        float spread = 0.2f + 0.8f * P(6);
        for (int i = 0; i < n; i++) start(voices[i], note, vel, m == 2 ? UNISON[i] * spread : 0.f, legato && voices[i].on);
        for (int i = n; i < POLY; i++) if (voices[i].on) voices[i].env.gateOff();
    }
    lastFreq = mtof((float)note);
}

void Analog2::noteOff(int note) {
    int m = mode();
    if (m != 0) {
        bool top = !held.empty() && held.back() == note;
        held.erase(std::remove(held.begin(), held.end(), note), held.end());
        if (top && !held.empty()) {   // une touche reste enfoncée : on y revient (glissé si portamento)
            int back = held.back();
            int n = m == 1 ? 1 : 4;
            float spread = 0.2f + 0.8f * P(6);
            for (int i = 0; i < n; i++) start(voices[i], back, voices[i].vel, m == 2 ? UNISON[i] * spread : 0.f, true);
            lastFreq = mtof((float)back);
            return;
        }
        if (!held.empty()) return;
    }
    for (auto& v : voices)
        if (v.on && v.held && v.note == note) { v.held = false; v.env.gateOff(); v.fenv.gateOff(); }
}

void Analog2::allOff() {
    for (auto& v : voices) { v.on = false; v.held = false; v.env.stage = ADSR::OFF; v.env.value = 0.f; v.fenv.stage = ADSR::OFF; }
    held.clear();
}

void Analog2::renderStereo(float* L, float* R, int n) {
    bool any = false;
    for (auto& v : voices) any = any || v.on;
    if (!any && tail <= 0) return;
    tail = any ? (int)(sr * 4.f) : tail - n;

    const int w1 = (int)(P(5) + 0.5f), w2 = (int)(P(7) + 0.5f), osMod = (int)(P(11) + 0.5f), ftype = (int)(P(12) + 0.5f);
    const int lfoW = (int)(P(20) + 0.5f);
    const float ratio2 = std::pow(2.f, semis(P(8)) / 12.f + cents(P(9)) / 1200.f);
    const float mix2 = P(10);
    const float baseCut = cutHz(P(1));
    const float q = 0.5f + P(2) * P(2) * 12.f;
    const float envOct = (P(13) * 2.f - 1.f) * 6.f;
    const float lfoRate = 0.05f * std::pow(400.f, P(21));                 // 0,05 … 20 Hz
    const float lfoPitch = P(22) * P(22) * 12.f;                           // demi-tons
    const float lfoFilt = P(23) * P(23) * 4.f;                             // octaves
    const float lfoPw = P(24) * 0.45f;
    const float glideK = P(25) < 0.005f ? 0.f : std::exp(std::log(0.01f) / (glideSec(P(25)) * sr));
    const float pw0 = 0.5f - 0.45f * P(6);
    const float detune = 0.5f * P(6) * P(6);
    const float cMid = 1.f - 0.56f * (0.3f + 0.7f * P(6)), cSide = 0.6f * (0.3f + 0.7f * P(6));
    const bool unison = mode() == 2;
    const float norm = (w1 == 4 ? 0.55f : 1.f) / (1.f + 0.6f * mix2) / (1.f + 0.08f * (q - 0.5f)) * (unison ? 0.45f : 1.f);

    if ((int)mixBuf.size() < n) mixBuf.assign(n, 0.f);
    std::fill(mixBuf.begin(), mixBuf.begin() + n, 0.f);

    const int SUB = 16;
    for (int off = 0; off < n; off += SUB) {
        int m = std::min(SUB, n - off);
        // LFO commun (un pas par petit bloc)
        lfoPh += lfoRate * m / sr;
        if (lfoPh >= 1.f) { lfoPh -= 1.f; lfoRnd = rng.next(); }
        float lfo;
        switch (lfoW) {
            case 1: lfo = lfoPh < 0.5f ? 1.f : -1.f; break;
            case 2: lfo = 1.f - 2.f * lfoPh; break;
            case 3: lfo = lfoRnd; break;
            default: lfo = lfoPh < 0.5f ? 4.f * lfoPh - 1.f : 3.f - 4.f * lfoPh; break;
        }
        float pitchMul = std::pow(2.f, lfo * lfoPitch / 12.f);
        float pw = clampf(pw0 + lfoPw * lfo, 0.04f, 0.96f);

        for (auto& v : voices) {
            if (!v.on) continue;
            float mul = pitchMul * v.detune;
            if (v.glide != 0.f) {
                mul *= std::pow(2.f, v.glide);
                float k = std::pow(glideK, (float)m);
                v.glide = std::fabs(v.glide) < 0.0005f ? 0.f : v.glide * k;
            }
            float f1 = v.freq * mul, f2 = f1 * ratio2;
            float dt1 = f1 / sr, dt2 = std::min(f2 / sr, 0.49f);
            // Filtre : coupure suivie du clavier, enveloppe et LFO (réglée par petit bloc).
            float fe = v.fenv.value;
            float key = std::pow(2.f, (v.note - 60) / 24.f);
            float fc = clampf(baseCut * key * std::pow(2.f, envOct * fe + lfoFilt * lfo), 20.f, sr * 0.45f);
            float qq = ftype == 0 ? std::sqrt(q) : q;   // 24 dB : la résonance est répartie sur deux étages
            v.f[0].set(fc, qq, sr);
            if (ftype == 0) v.f[1].set(fc, 0.7071f, sr);
            float amp = 0.2f * (0.4f + 0.6f * v.vel) * norm;
            for (int i = 0; i < m; i++) {
                // Osc 1
                float o1;
                float before = v.p1;
                switch (w1) {
                    case 1: o1 = sqrB(v.p1, dt1, pw); break;
                    case 2: o1 = v.p1 < 0.5f ? 4.f * v.p1 - 1.f : 3.f - 4.f * v.p1; break;
                    case 3: o1 = std::sin(TWO_PI * v.p1); break;
                    case 4: {
                        o1 = sawB(v.p1, dt1) * cMid;
                        float side = 0.f;
                        for (int k = 0; k < 6; k++) {
                            float d = dt1 * (1.f + SUPER[k] * detune);
                            side += sawB(v.sp[k], d);
                            v.sp[k] += d; if (v.sp[k] >= 1.f) v.sp[k] -= 1.f;
                        }
                        o1 += side * cSide;
                        break;
                    }
                    case 5: o1 = rng.next(); break;
                    default: o1 = sawB(v.p1, dt1); break;
                }
                v.p1 += dt1;
                bool wrapped = v.p1 >= 1.f;
                if (wrapped) v.p1 -= 1.f;
                // Osc 2 (synchronisé : il repart quand l'osc 1 boucle)
                float o2 = 0.f;
                if (mix2 > 0.001f) {
                    switch (w2) {
                        case 1: o2 = sqrB(v.p2, dt2, 0.5f); break;
                        case 2: o2 = v.p2 < 0.5f ? 4.f * v.p2 - 1.f : 3.f - 4.f * v.p2; break;
                        case 3: o2 = std::sin(TWO_PI * v.p2); break;
                        case 4: o2 = rng.next(); break;
                        default: o2 = sawB(v.p2, dt2); break;
                    }
                    if (osMod == 2) o2 *= o1;   // anneau
                }
                v.p2 += dt2;
                if (v.p2 >= 1.f) v.p2 -= 1.f;
                if (osMod == 1 && wrapped) v.p2 = v.p1 * (dt2 / std::max(dt1, 1e-6f));   // synchro
                (void)before;
                float o = o1 + o2 * mix2;
                // Filtre
                float y;
                v.f[0].process(o);
                if (ftype == 2) y = v.f[0].hp;
                else if (ftype == 1) y = v.f[0].lp;
                else { v.f[1].process(v.f[0].lp); y = v.f[1].lp; }
                float e = v.env.next(sr);
                v.fenv.next(sr);
                mixBuf[off + i] += y * e * amp;
            }
            if (v.env.stage == ADSR::OFF || (v.env.stage == ADSR::SUS && v.env.s <= 0.0001f && v.env.value < 0.0003f))
                v.on = false;
        }
    }

    // Chorus (deux lectures modulées en opposition) puis écho ping-pong.
    const float ch = P(27), eLvl = P(28);
    const int clen = (int)chorus.size();
    const float base = 0.006f * sr, depth = 0.0035f * sr;
    int elen = (int)echoL.size();
    int dl = std::clamp((int)std::lround(echoSec(P(29)) * sr), 1, elen - 1);
    float fb = P(30) * 0.85f;
    for (int i = 0; i < n; i++) {
        float x = mixBuf[i];
        float l = x, r = x;
        if (ch > 0.001f) {
            chorus[chW] = x;
            chPh += 0.45f / sr; if (chPh >= 1.f) chPh -= 1.f;
            float s = std::sin(TWO_PI * chPh);
            auto tap = [&](float d) {
                float p = chW - d; if (p < 0) p += clen;
                int a = (int)p; float t = p - a; int b = a + 1 == clen ? 0 : a + 1;
                return chorus[a] + (chorus[b] - chorus[a]) * t;
            };
            float yl = tap(base + depth * 0.5f * (1.f + s)), yr = tap(base + depth * 0.5f * (1.f - s));
            l = x * (1.f - 0.5f * ch) + yl * ch * 0.7f;
            r = x * (1.f - 0.5f * ch) + yr * ch * 0.7f;
            if (++chW == clen) chW = 0;
        }
        if (eLvl > 0.001f) {
            int rp = eW - dl; if (rp < 0) rp += elen;
            float el = echoL[rp], er = echoR[rp];
            echoL[eW] = l * 0.7f + er * fb;
            echoR[eW] = r * 0.3f + el * fb;
            l += el * eLvl; r += er * eLvl;
            if (++eW == elen) eW = 0;
        }
        L[i] += l; R[i] += r;
    }
}

// ---------------------------------------------------------------- préréglages

const char* const Analog2::PRESETS[Analog2::NPRESETS] = {
    "Base", "Basse ronde", "Lead scie", "Supersaw", "Nappe PWM", "Cuivres", "Cordes", "Lead sync",
    "Cloche", "Pluck", "Basse sync", "Souffle", "Wobble", "Unisson", "Sinus doux", "Arpège carré",
};

// Valeurs, dans l'ordre des réglages 1 à 30 (voir PolySynth) :
// coupure, résonance, attaque, relâche, osc1, forme1, osc2, accord2, fin2, niveau2, modulation, filtre,
// env filtre, déclin, maintien, F attaque, F déclin, F maintien, F relâche, LFO, LFO vitesse, LFO hauteur,
// LFO filtre, LFO forme, portamento, voix, chorus, écho, écho temps, écho répétitions.
static const float PRESET_VALUES[Analog2::NPRESETS][30] = {
    // coup  rés  att  rel  o1 f1   o2 acc  fin  niv  mod fil env  déc  mai  fa   fd   fs   fr   lfo vit  lh   lf   lw   por  vx ch   éc   ét   ér
    {.55f, .25f, .15f, .40f, 0, .50f, 0, .5f, .57f, .80f, 0, 0, .70f, .50f, .75f, .20f, .45f, .25f, .40f, 0, .45f, 0, 0, 0, 0, 0, .20f, 0, .45f, .30f},
    {.42f, .30f, .00f, .25f, 1, .50f, 0, .25f, .5f, .60f, 0, 0, .74f, .45f, .55f, .00f, .40f, .10f, .25f, 0, .45f, 0, 0, 0, 0, 1, 0, 0, .45f, .30f},
    {.55f, .45f, .05f, .40f, 0, .50f, 0, .5f, .58f, .90f, 0, 0, .68f, .50f, .80f, .05f, .45f, .40f, .40f, 0, .55f, .15f, 0, 0, .25f, 1, .25f, .25f, .55f, .35f},
    {.62f, .15f, .10f, .55f, 4, .60f, 0, .75f, .5f, .40f, 0, 1, .55f, .60f, .85f, .10f, .50f, .70f, .50f, 0, .45f, 0, 0, 0, 0, 0, .55f, .20f, .62f, .35f},
    {.50f, .20f, .65f, .70f, 1, .40f, 1, .5f, .55f, .70f, 0, 0, .55f, .60f, .85f, .60f, .60f, .70f, .60f, 0, .30f, 0, .10f, .70f, 0, 0, .70f, .15f, .60f, .40f},
    {.42f, .20f, .35f, .40f, 0, .50f, 0, .5f, .56f, .80f, 0, 0, .74f, .55f, .75f, .40f, .55f, .55f, .40f, 0, .55f, .05f, 0, 0, 0, 0, .30f, 0, .45f, .30f},
    {.58f, .10f, .62f, .65f, 0, .50f, 0, .75f, .54f, .60f, 0, 1, .52f, .60f, .85f, .55f, .60f, .80f, .60f, 0, .50f, .06f, 0, 0, 0, 0, .65f, .12f, .55f, .35f},
    {.50f, .35f, .02f, .35f, 0, .50f, 0, .79f, .5f, 1.f, 1, 0, .72f, .50f, .70f, .00f, .50f, .30f, .35f, 0, .40f, 0, .20f, 0, .15f, 1, .20f, .25f, .50f, .40f},
    {.80f, .10f, .00f, .70f, 3, .50f, 3, .79f, .5f, .80f, 2, 1, .50f, .65f, .00f, .00f, .55f, .00f, .60f, 0, .50f, 0, 0, 0, 0, 0, .30f, .30f, .62f, .45f},
    {.35f, .30f, .00f, .35f, 0, .50f, 1, .75f, .5f, .50f, 0, 0, .80f, .42f, .00f, .00f, .38f, .00f, .35f, 0, .50f, 0, 0, 0, 0, 0, .25f, .30f, .48f, .35f},
    {.50f, .40f, .00f, .25f, 0, .50f, 0, .62f, .5f, 1.f, 1, 0, .75f, .45f, .60f, .00f, .45f, .20f, .25f, 0, .50f, 0, .30f, 0, 0, 1, 0, 0, .45f, .30f},
    {.40f, .30f, .55f, .65f, 5, .50f, 3, .5f, .5f, .50f, 0, 0, .58f, .60f, .80f, .50f, .60f, .60f, .60f, 0, .25f, 0, .25f, 0, 0, 0, .50f, .20f, .60f, .40f},
    {.36f, .70f, .00f, .30f, 0, .50f, 1, .25f, .5f, .70f, 0, 0, .55f, .50f, .80f, .00f, .50f, .50f, .30f, 0, .55f, 0, .75f, 0, 0, 1, 0, 0, .45f, .30f},
    {.60f, .20f, .05f, .45f, 0, .70f, 0, .5f, .5f, .00f, 0, 0, .62f, .50f, .85f, .05f, .50f, .60f, .45f, 0, .45f, 0, 0, 0, .10f, 2, .30f, .15f, .55f, .35f},
    {.70f, .00f, .20f, .55f, 3, .50f, 3, 1.f, .5f, .30f, 0, 1, .50f, .60f, .80f, .20f, .50f, .80f, .50f, 0, .55f, .08f, 0, 0, 0, 0, .40f, .20f, .58f, .40f},
    {.48f, .35f, .00f, .30f, 1, .50f, 1, .75f, .5f, .50f, 0, 0, .72f, .40f, .30f, .00f, .35f, .10f, .30f, 1, .60f, 0, 0, .30f, 0, 0, .20f, .35f, .40f, .45f},
};

void Analog2::applyPreset(int k, std::vector<Param>& params, int first) {
    k = std::clamp(k, 0, NPRESETS - 1);
    // Colonne i du tableau = réglage i + 1 du Synthé (le 0 est le choix du son, jamais touché).
    for (int i = 0; i < 30; i++) {
        int idx = i + 1 + first;
        if (idx >= 0 && idx < (int)params.size()) params[idx].value = PRESET_VALUES[k][i];
    }
}

std::string Analog2::valueText(int i, float v) {
    char b[24];
    switch (i) {
        case 1: { float hz = cutHz(v); if (hz >= 1000) std::snprintf(b, sizeof b, "%.1fk", hz / 1000); else std::snprintf(b, sizeof b, "%d", (int)hz); return b; }
        case 3: case 4: case 14: case 16: case 17: case 19: {
            float s = timeSec(v);
            if (s < 1.f) std::snprintf(b, sizeof b, "%dms", (int)std::lround(s * 1000)); else std::snprintf(b, sizeof b, "%.1fs", s);
            return b;
        }
        case 8: { int s = semis(v); std::snprintf(b, sizeof b, "%s%d", s > 0 ? "+" : "", s); return b; }
        case 9: { int c = cents(v); std::snprintf(b, sizeof b, "%s%d", c > 0 ? "+" : "", c); return b; }
        case 13: { int e = (int)std::lround((v * 2.f - 1.f) * 100.f); std::snprintf(b, sizeof b, "%s%d", e > 0 ? "+" : "", e); return b; }
        case 21: { float hz = 0.05f * std::pow(400.f, v); std::snprintf(b, sizeof b, hz < 1 ? "%.2f" : "%.1f", hz); return b; }
        case 25: { if (v < 0.005f) return "non"; float s = glideSec(v); std::snprintf(b, sizeof b, "%dms", (int)std::lround(s * 1000)); return b; }
        case 29: std::snprintf(b, sizeof b, "%dms", (int)std::lround(echoSec(v) * 1000)); return b;
        default: return "";
    }
}

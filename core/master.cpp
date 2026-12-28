#include "master.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace {
const double PI = 3.14159265358979323846;
// Valeurs réelles des curseurs (0..1)
float transients(float v) { return (v - 0.5f) * 2.f; }                 // -1..+1
float boomFreq(float v) { return 30.f + 60.f * v; }                     // 30..90 Hz
float damping(float v) { return 2000.f * std::pow(10.f, v); }           // 2..20 kHz (au bout : sans filtre)
float eqDb(float v) { return (v - 0.5f) * 24.f; }                       // -12..+12 dB
}  // namespace

MasterBus::MasterBus(bool drum) : drumBus(drum) {
    params = {
        {drum ? "Drum Buss" : "Master", 0.f, {"Coupé", "Actif"}},
        {"Drive", 0.f, {}},
        {"Transients", 0.5f, {}},
        {"Compresseur", 1.f, {"Non", "Oui"}},
        {"Compression", 0.5f, {}},
        {"Boom", 0.f, {}},
        {"Boom fréq.", 25.f / 60.f, {}},
        {"Boom durée", 0.5f, {}},
        {"Damping", 1.f, {}},
        {"Graves", 0.5f, {}},
        {"Médiums", 0.5f, {}},
        {"Aigus", 0.5f, {}},
        {"Dry/Wet", 1.f, {}},
        {"Sortie", 0.5f, {}},
    };
    setSampleRate(48000.f);
}

void MasterBus::reset() {
    MasterBus fresh(drumBus);
    params = fresh.params;
}

bool MasterBus::isDefault() const {
    MasterBus fresh(drumBus);
    for (int i = 0; i < COUNT; i++) if (params[i].value != fresh.params[i].value) return false;
    return true;
}

float MasterBus::coef(double sec) const { return (float)std::exp(-1.0 / (sec * sr)); }

void MasterBus::setSampleRate(float s) {
    sr = s;
    fastA = coef(0.0005); fastR = coef(0.020);
    slowA = coef(0.015); slowR = coef(0.200);
    cAtt = coef(0.003); cRel = coef(0.060);
    dlyL.assign(std::max(1, (int)(s / 1000)), 0.f);   // anticipation du compresseur : 1 ms
    dlyR.assign(dlyL.size(), 0.f);
    dPos = 0;
    applied.clear();
}

// ---------------------------------------------------------------- filtres (formules RBJ)

float MasterBus::Biquad::run(int c, float x) {
    double y = b0 * x + b1 * x1[c] + b2 * x2[c] - a1 * y1[c] - a2 * y2[c];
    x2[c] = x1[c]; x1[c] = x; y2[c] = y1[c]; y1[c] = y;
    return (float)y;
}

void MasterBus::Biquad::set(double nb0, double nb1, double nb2, double a0, double na1, double na2) {
    b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
}

void MasterBus::Biquad::lowShelf(double sr, double f, double db) {
    double A = std::pow(10, db / 40), w = 2 * PI * f / sr, c = std::cos(w), s = std::sin(w);
    double al = s / 2 * std::sqrt(2.0), sq = 2 * std::sqrt(A) * al;
    set(A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
        (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
}

void MasterBus::Biquad::highShelf(double sr, double f, double db) {
    double A = std::pow(10, db / 40), w = 2 * PI * f / sr, c = std::cos(w), s = std::sin(w);
    double al = s / 2 * std::sqrt(2.0), sq = 2 * std::sqrt(A) * al;
    set(A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
        (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
}

void MasterBus::Biquad::peak(double sr, double f, double q, double db) {
    double A = std::pow(10, db / 40), w = 2 * PI * f / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
    set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
}

void MasterBus::Biquad::lowPass(double sr, double f, double q) {
    double w = 2 * PI * std::min(f, sr * 0.45) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
    set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
}

void MasterBus::Biquad::bandPass(double sr, double f, double q) {   // gain 1 au sommet (résonateur du Boom)
    double w = 2 * PI * f / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
    set(al, 0, -al, 1 + al, -2 * c, 1 - al);
}

void MasterBus::update() {
    applied.resize(COUNT);
    for (int i = 0; i < COUNT; i++) applied[i] = P(i);
    float low = eqDb(P(LOW)), mid = eqDb(P(MID)), high = eqDb(P(HIGH));
    if (std::fabs(low) < 0.05f) lo.flat(); else lo.lowShelf(sr, 120, low);
    if (std::fabs(mid) < 0.05f) mi.flat(); else mi.peak(sr, 1000, 0.7, mid);
    if (std::fabs(high) < 0.05f) hi.flat(); else hi.highShelf(sr, 8000, high);
    if (P(DAMP) >= 0.998f) damp.flat(); else damp.lowPass(sr, damping(P(DAMP)), 0.707);
    boomF.bandPass(sr, boomFreq(P(BOOM_FREQ)), 3 + 22 * P(BOOM_DECAY));   // durée : Q 3 à 25
}

// ---------------------------------------------------------------- traitement

void MasterBus::process(float* Lp, float* Rp, int n, int st) {
    if (params[ON].index() == 0) { gainReductionDb = 0.f; return; }
    bool changed = applied.size() != (size_t)COUNT;
    for (int i = 0; i < COUNT && !changed; i++) changed = applied[i] != P(i);
    if (changed) update();
    float drive = 1 + P(DRIVE) * 5, driveNorm = (float)(1 / std::tanh(drive * 0.5) * 0.5);
    float tr = transients(P(TRANS)), boom = P(BOOM) * 2.5f, mix = P(MIX), out = std::pow(10.f, eqDb(P(OUT)) / 20.f);
    bool comp = !drumBus && params[COMP].index() == 1;
    bool eq = !drumBus;
    if (!drumBus) { drive = 1; tr = 0; boom = 0; }   // le master : compresseur et EQ seulement
    // Compresseur à la Drum Buss, rapport 4:1 : l'intensité règle le seuil (-6 à -30 dB) et le rattrapage suit.
    double thDb = -6 - 24 * P(COMP_AMT);
    const float th = (float)std::pow(10, thDb / 20.0), makeup = (float)std::pow(10, -thDb * 0.75 * 0.6 / 20.0);
    float maxRed = 1;
    int dlen = (int)dlyL.size();
    for (int i = 0; i < n; i++) {
        float dl = Lp[i * st], dr = Rp[i * st];
        float l = dl, r = dr;
        if (drumBus && P(DRIVE) > 0.001f) {   // saturation douce, niveau à peu près conservé
            l = std::tanh(l * drive * 0.5f) * driveNorm * 2;
            r = std::tanh(r * drive * 0.5f) * driveNorm * 2;
        }
        float a = std::max(std::fabs(l), std::fabs(r));
        if (std::fabs(tr) > 0.001f) {   // transients : attaque renforcée (+) ou adoucie (−)
            envFast = a > envFast ? fastA * envFast + (1 - fastA) * a : fastR * envFast + (1 - fastR) * a;
            envSlow = a > envSlow ? slowA * envSlow + (1 - slowA) * a : slowR * envSlow + (1 - slowR) * a;
            float g = std::pow((envFast + 1e-5f) / (envSlow + 1e-5f), tr * 1.5f);
            g = std::clamp(g, 0.25f, 4.f);
            l *= g; r *= g; a *= g;
        }
        if (comp) {
            // anticipation de 1 ms : aucune crête n'échappe, l'attaque reste nette
            float pl = dlyL[dPos], pr = dlyR[dPos];
            dlyL[dPos] = l; dlyR[dPos] = r;
            dPos = (dPos + 1) % dlen;
            float a2 = a * a;   // niveau moyen (RMS) sur quelques ms
            compEnv = a2 > compEnv ? cAtt * compEnv + (1 - cAtt) * a2 : cRel * compEnv + (1 - cRel) * a2;
            float lev = std::sqrt(compEnv);
            float g = lev > th ? std::pow(lev / th, 1 / 4.f - 1) : 1.f;
            maxRed = std::min(maxRed, g);
            l = pl * g * makeup; r = pr * g * makeup;
        }
        if (boom > 0.001f) {   // résonance grave excitée par la grosse caisse
            float b = boomF.run(0, (l + r) * 0.5f) * boom;
            l += b; r += b;
        }
        if (drumBus) { l = damp.run(0, l); r = damp.run(1, r); }
        if (eq) { l = hi.run(0, mi.run(0, lo.run(0, l))); r = hi.run(1, mi.run(1, lo.run(1, r))); }
        Lp[i * st] = (dl + (l - dl) * mix) * out;
        Rp[i * st] = (dr + (r - dr) * mix) * out;
    }
    gainReductionDb = 20.f * std::log10(maxRed);
}

// ---------------------------------------------------------------- textes, groupes, fichier

std::string MasterBus::valueText(int i, float v) {
    char b[24];
    switch (i) {
        case TRANS: std::snprintf(b, sizeof b, "%+d", (int)std::lround(transients(v) * 100)); break;
        case BOOM_FREQ: std::snprintf(b, sizeof b, "%dHz", (int)std::lround(boomFreq(v))); break;
        case DAMP:
            if (v >= 0.998f) return "sans";
            std::snprintf(b, sizeof b, "%.1fk", damping(v) / 1000.f); break;
        case LOW: case MID: case HIGH: case OUT: std::snprintf(b, sizeof b, "%+.1fdB", eqDb(v)); break;
        default: return "";
    }
    return b;
}

std::vector<MasterBus::Group> MasterBus::groups() const {
    if (drumBus) return {
        {"Drum Buss", {DRIVE, TRANS, DAMP}},
        {"Boom", {BOOM, BOOM_FREQ, BOOM_DECAY}},
        {"Sortie", {MIX, OUT}},
    };
    return {
        {"Compresseur", {COMP, COMP_AMT, OUT}},
        {"EQ", {LOW, MID, HIGH, MIX}},
    };
}

std::string MasterBus::text() const {
    std::string t;
    char b[32];
    for (int i = 0; i < COUNT; i++) { std::snprintf(b, sizeof b, "%d %g\n", i, params[i].value); t += b; }
    return t;
}

void MasterBus::load(const std::string& text) {
    std::istringstream in(text);
    int i; float v;
    while (in >> i >> v) if (i >= 0 && i < COUNT) params[i].value = v;
}

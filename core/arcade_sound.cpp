// La musique et les bruitages du casse-briques (voir arcade.h).
#include "arcade.h"
#include <algorithm>
#include <cmath>

using namespace dsp;

namespace {
const float FSR = 32000.f;   // bruitages calculés une fois à l'ouverture
const int SCALES[4][7] = {{0, 3, 5, 6, 7, 10, 12}, {0, 1, 3, 5, 7, 8, 10}, {0, 3, 5, 7, 10, 12, 15}, {0, 1, 4, 5, 7, 8, 11}};

template <class F> std::vector<float> make(float secs, F f) {
    std::vector<float> v((size_t)(secs * FSR));
    for (size_t i = 0; i < v.size(); i++) {
        float t = i / FSR, end = (secs - t) * 200.f;   // 5 ms de fondu à la fin : pas de clic
        v[i] = f(t) * (end < 1.f ? end : 1.f) * std::fmin(1.f, t * 1000.f);
    }
    return v;
}
}  // namespace

ArcadeSound::ArcadeSound(float sr, uint32_t seed) {
    rng.s = seed | 1u;
    bass.setSampleRate(sr);
    bass.params[AcidBass::SLIDE].value = 0.38f;
    Rng nz;
    float ph = 0.f, lp = 0.f;
    auto sine = [&](float f) { ph += f / FSR; ph -= std::floor(ph); return std::sin(TWO_PI * ph); };
    auto sq = [&](float f) { ph += f / FSR; ph -= std::floor(ph); return ph < 0.5f ? 1.f : -1.f; };
    auto tri = [&](float f) { ph += f / FSR; ph -= std::floor(ph); return 4.f * std::fabs(ph - 0.5f) - 1.f; };
    // Pistolet laser : une chute de quatre octaves, avec un peu de carré.
    fxBuf[PEW] = make(0.28f, [&](float t) { float s = sine(180.f + 3200.f * std::exp(-t * 17.f)); return (s + (s > 0 ? 0.25f : -0.25f)) * std::exp(-t * 9.f) * 0.55f; });
    // Brique : bip de console en la, avec un éclat à l'octave.
    fxBuf[HIT] = make(0.22f, [&](float t) { return (0.6f * tri(t < 0.03f ? 1760.f : 880.f)) * std::exp(-t * 16.f); });
    fxBuf[WALL] = make(0.07f, [&](float t) { return tri(330.f) * std::exp(-t * 60.f) * 0.5f; });
    // Raquette : ressort cosmique.
    fxBuf[PADDLE] = make(0.30f, [&](float t) { return sine(170.f + 90.f * std::sin(TWO_PI * 26.f * t) * std::exp(-t * 8.f) + 260.f * t) * std::exp(-t * 11.f) * 0.8f; });
    // Explosion : bruit qui s'assombrit, plus un grave qui tombe.
    fxBuf[BOOM] = make(0.9f, [&](float t) { lp += (nz.next() - lp) * (0.02f + 0.5f * std::exp(-t * 7.f)); return softclip((lp * 2.2f + sine(30.f + 110.f * std::exp(-t * 6.f)) * 0.9f)) * std::exp(-t * 4.5f) * 0.8f; });
    // Bonus : arpège de téléporteur.
    fxBuf[BONUS] = make(0.55f, [&](float t) { static const float N[8] = {523.f, 659.f, 784.f, 1047.f, 1319.f, 1568.f, 2093.f, 2637.f}; return sq(N[std::min(7, (int)(t * 16.f))] * (1.f + 0.01f * std::sin(TWO_PI * 9.f * t))) * std::exp(-t * 3.5f) * 0.28f; });
    // Soucoupe : scie musicale de film de série B.
    fxBuf[UFO] = make(4.2f, [&](float t) { return sine(620.f + 210.f * std::sin(TWO_PI * 0.7f * t) + 34.f * std::sin(TWO_PI * 6.3f * t)) * std::fmin(1.f, t * 3.f) * std::fmin(1.f, (4.2f - t) * 3.f) * 0.32f; });
    // Niveau suivant : décollage.
    fxBuf[LEVEL] = make(1.3f, [&](float t) { return (sq(110.f * std::exp2(t * 3.f) * (1.f + 0.05f * std::sin(TWO_PI * 14.f * t))) * 0.22f + nz.next() * 0.18f * t) * std::fmin(1.f, (1.3f - t) * 5.f); });
    // Balle perdue, partie perdue : robot qui s'éteint.
    fxBuf[LOSE] = make(0.9f, [&](float t) { return sine(560.f * std::exp(-t * 2.2f) * (1.f + 0.18f * std::sin(TWO_PI * 11.f * t))) * std::exp(-t * 2.f) * 0.7f; });
    fxBuf[OVER] = make(2.2f, [&](float t) { static const float N[4] = {392.f, 370.f, 349.f, 220.f}; return (sq(N[std::min(3, (int)(t * 2.6f))] * (1.f + 0.03f * std::sin(TWO_PI * 7.f * t) * t)) * 0.3f) * std::fmin(1.f, (2.2f - t) * 1.2f); });
    makeVoices();
    // ---- La batterie : cinq sons courts, sans aucune résonance.
    auto crush = [](float x, float k) { return std::round(x * k) / k; };
    ph = 0.f;
    drumBuf[KICK] = make(0.30f, [&](float t) { float s = sine(46.f + 120.f * std::exp(-t * 34.f)); return softclip(s * 3.2f) * std::exp(-t * 9.f) + nz.next() * 0.25f * std::exp(-t * 500.f); });
    SVF sn; sn.set(1250.f, 0.9f, FSR); float p2 = 0.f;
    drumBuf[SNARE] = make(0.11f, [&](float t) { sn.process(nz.next()); p2 += 196.f / FSR; p2 -= std::floor(p2); return crush(softclip(sn.bp * 2.2f + std::sin(TWO_PI * p2) * 0.7f) * std::exp(-t * 38.f), 32.f); });
    SVF mh; mh.set(5200.f, 1.f, FSR);
    drumBuf[HAT] = make(0.035f, [&](float t) { mh.process(nz.next()); return crush(mh.hp * std::exp(-t * 130.f), 18.f); });
    float m[3] = {};
    drumBuf[CLANG] = make(0.07f, [&](float t) { static const float F[3] = {437.f, 713.f, 1129.f}; float x = 0.f; for (int i = 0; i < 3; i++) { m[i] += F[i] / FSR; m[i] -= std::floor(m[i]); x += m[i] < 0.5f ? 0.33f : -0.33f; } return x * std::exp(-t * 60.f); });
    ph = 0.f;
    drumBuf[PISTON] = make(0.15f, [&](float t) { return softclip(sine(82.f + 60.f * std::exp(-t * 40.f)) * 2.f) * std::exp(-t * 24.f); });
    // Hardcore : un sinus qui tombe, saturé trois fois ; la traîne tient presque tout le temps (0,3 s à 200 BPM).
    ph = 0.f; float dcx = 0.f, dcy = 0.f, dull = 0.f;
    drumBuf[GABBER] = make(0.29f, [&](float t) {
        float s = sine(49.f + 260.f * std::exp(-t * 48.f) + 45.f * std::exp(-t * 11.f)) + nz.next() * 0.5f * std::exp(-t * 260.f);
        s = softclip(s * 5.f + 0.25f); s = softclip(s * 3.f); s = clampf(s * 1.6f, -0.9f, 0.9f);
        float y = s - dcx + 0.996f * dcy; dcx = s; dcy = y;      // sans continu
        dull += (y - dull) * 0.094f;                             // les harmoniques du haut passent devant : il mord
        y = softclip((y + 1.6f * (y - dull)) * 0.9f);
        return y * std::fmin(1.f, 1.25f * std::exp(-t * 3.2f));
    });
    for (Hit& h : hits) h.pos = SIZE_MAX;
    newTune(1);
}

int ArcadeSound::scaleNote(int d) const {
    int oct = d / 5;
    static const int DEG[5] = {0, 1, 2, 4, 5};
    return SCALES[scale][DEG[d % 5]] + 12 * oct + (root - 31);
}

void ArcadeSound::say(Say k, float gain, float pan) {
    if (says[k].empty()) return;
    int n = (int)says[k].size(), i = pick(n);
    if (n > 1 && i == lastSay[k]) i = (i + 1) % n;            // jamais deux fois la même à la suite
    lastSay[k] = i;
    Talk& t = talk[nextTalk]; nextTalk = (nextTalk + 1) % 3;
    t.s = &says[k][i]; t.pos = 0.0;
    t.l = gain * 0.6f * (1.f - 0.5f * std::fmax(0.f, pan)); t.r = gain * 0.6f * (1.f + 0.5f * std::fmin(0.f, pan));
}

int ArcadeSound::note() {   // surtout la fondamentale, parfois la tierce, la quinte ou la septième
    float r = rnd();
    return root + (r < 0.60f ? 0 : r < 0.74f ? 3 : r < 0.84f ? 7 : r < 0.92f ? 10 : r < 0.97f ? 1 : 12);
}

void ArcadeSound::newLine() {
    static const char* const R[6] = {"x..x......x.....", "x.....x...x.....", "x.......x..x....", "x..x..x.........", "x.........x..x..", "xx.....x........"};
    const char* p = R[pick(6)];
    for (int i = 0; i < 16; i++) {
        Step& s = line[i];
        s = Step();
        if (!(s.on = p[i] == 'x')) continue;
        s.pitch = i == 0 ? root : note();
        int gap = 1; while (i + gap < 16 && p[i + gap] != 'x') gap++;
        s.slide = i + gap < 16 && gap <= 3 && rnd() < 0.35f;
        s.len = s.slide ? gap : std::min(gap, 1 + pick(4));   // de la note piquée à la longue nappe
        s.accent = rnd() < 0.25f;
    }
}

void ArcadeSound::newDrums() {
    static const char* const K[5] = {"x.........x.....", "x......x..x.....", "x..x......x.....", "x.......x.......", "x..........x...."};
    const char* k = K[pick(5)];
    bool half = rnd() < 0.45f;                    // caisse claire au 3e temps seulement
    int hatMode = pick(3);
    for (auto& r : pat) for (uint8_t& v : r) v = 0;
    for (int i = 0; i < 16; i++) {
        pat[KICK][i] = k[i] == 'x' ? (i ? 108 : 127) : 0;
        pat[SNARE][i] = (half ? i == 8 : i % 8 == 4) ? 110 : 0;
        pat[HAT][i] = hatMode == 0 ? (i % 4 == 2 ? 75 : 0) : hatMode == 1 ? (i % 2 == 0 ? (i % 4 ? 70 : 40) : 0) : 0;
    }
    if (rnd() < 0.5f) pat[CLANG][2 * pick(8) + 1] = 70;      // un seul petit accident par mesure
    if (rnd() < 0.4f) pat[PISTON][13 + pick(3)] = 85;
}

// Hardcore : un riff court et têtu, dans l'aigu de la basse acide, avec des demi-tons qui grincent.
void ArcadeSound::hardLine() {
    static const char* const R[5] = {"x.xx.x.xx.xx.x.x", "x..x..x.x..x..x.", "..x...x...x...x.", "xxx.xxx.xxx.x.x.", "x.x.xx.xx.x.xx.x"};
    static const int N[6] = {0, 0, 12, 1, 6, 3};
    const char* p = R[pick(5)];
    int a = N[pick(6)], b = N[1 + pick(5)];
    for (int i = 0; i < 16; i++) {
        Step& s = line[i];
        s = Step();
        if (!(s.on = p[i] == 'x')) continue;
        s.pitch = root + 12 + (i % 8 < 5 ? a : b);
        if (rnd() < 0.15f) s.pitch = root + 24;
        s.slide = i < 15 && p[i + 1] == 'x' && rnd() < 0.3f;
        s.accent = i % 4 == 2 || rnd() < 0.2f;
    }
}

void ArcadeSound::hardDrums() {
    for (auto& r : pat) for (uint8_t& v : r) v = 0;
    int clap = pick(3), extra = pick(4);
    for (int i = 0; i < 16; i++) {
        pat[GABBER][i] = i % 4 == 0 ? 127 : 0;
        pat[HAT][i] = i % 4 == 2 ? 127 : clap == 2 && i % 2 ? 50 : 0;
        pat[SNARE][i] = clap == 0 ? (i % 8 == 4 ? 115 : 0) : clap == 1 ? (i == 4 || i == 12 || i == 15 ? 110 : 0) : 0;
    }
    if (extra == 1) pat[GABBER][14] = 115;
    if (extra == 2) pat[GABBER][11] = 110;
    if (rnd() < 0.6f) { pat[CLANG][3] = pat[CLANG][11] = 100; pat[CLANG][6] = 80; }
}

void ArcadeSound::newTune(int level) {
    // Au hasard, mais les deux styles reviennent : on change plus souvent qu'on ne reste.
    hard = style >= 0 ? style == 1 : tunes++ == 0 ? rnd() < 0.5f : rnd() < 0.65f ? !hard : hard.load();
    for (Hit& h : hits) h.pos = SIZE_MAX;
    if (hard) {
        scale = 1;
        root = 29 + pick(5);
        bpm = 200.f;
        bass.params[0].value = rnd() < 0.5f ? 1.f : 0.f;
        hardLine();
        hardDrums();
        bar = pos = 0;
        return;
    }
    scale = pick(2);                              // les deux gammes sombres
    root = 28 + pick(6);
    bpm = std::min(112.f, 86.f + 2.f * (level - 1) + pick(8));
    bass.params[0].value = 0.f;
    newLine();
    newDrums();
    bar = pos = 0;
}

void ArcadeSound::setRunning(bool on) {
    if (on == running) return;
    running = on;
    if (!on) { if (last >= 0) bass.noteOff(last); gateLeft = -1; }
    countdown = 0.0;
}

void ArcadeSound::fx(Fx f, float gain, float pan, float semis) {
    Voice& v = voices[nextVoice];
    nextVoice = (nextVoice + 1) % 10;
    v.f = f; v.pos = 0.0; v.rate = std::exp2(semis / 12.f);
    v.l = gain * 0.55f * (1.f - 0.6f * std::fmax(0.f, pan));
    v.r = gain * 0.55f * (1.f + 0.6f * std::fmin(0.f, pan));
}

void ArcadeSound::stopFx(Fx f) { for (Voice& v : voices) if (v.f == f) v.f = -1; }

void ArcadeSound::doStep() {
    int i = pos;
    step = i;
    if (i == 0 && bar > 0) {
        if (hard) { if (bar % 32 == 0) { hardLine(); hardDrums(); } else if (bar % 8 == 0) hardLine(); }
        else if (bar % 16 == 0) { newLine(); newDrums(); }
        else if (bar % 4 == 0) for (int k = 0, s = 1 + pick(15); k < 16; k++, s = s % 15 + 1) if (line[s].on) { line[s].pitch = note(); break; }   // une note change
    }
    bool brk = bar % 8 == 7;                    // une mesure presque vide avant de repartir
    auto hit = [&](Drum d, int v) { if (v) { hits[d].pos = 0; hits[d].gain = v / 127.f; if (d == KICK || d == GABBER) duck = 1.f; } };
    if (hard && brk) {   // relance : les kicks se resserrent, la caisse claire roule à la fin
        hit(GABBER, i < 8 ? (i % 4 == 0 ? 127 : 0) : i < 12 ? (i % 2 == 0 ? 120 : 0) : 115);
        hit(SNARE, i >= 8 ? 50 + i * 4 : 0);
    } else for (int d = 0; d < DRUM_COUNT; d++) if (!brk || (d == KICK && i == 0) || (d == HAT && i < 8)) hit((Drum)d, pat[d][i]);
    if (i % 4 == 0) beat = 1.f;
    const Step& s = line[i];
    double len = 0.0;
    if (s.on) { bass.noteOn(s.pitch, 1.f, s.accent, s.slide); last = s.pitch; len = s.slide ? s.len + 0.05 : s.len - 0.3; gateLeft = -1; stepGate = len; }
    else stepGate = 0.0;
    if (++pos == 16) { pos = 0; bar++; }
}

void ArcadeSound::render(float* lr, int n, float sr) {
    int done = 0;
    while (done < n) {
        int c = std::min(n - done, 256);
        if (running) {
            if (countdown <= 0.0) {
                double stepLen = sr * 15.0 / bpm;
                doStep();
                if (stepGate > 0.0) gateLeft = (int)(stepLen * stepGate);
                countdown += stepLen * (hard ? 1.0 : step % 2 ? 0.88 : 1.12);   // lo-fi : un peu de balancement
            }
            c = std::min(c, std::max(1, (int)std::ceil(countdown)));
            countdown -= c;
        }
        if (gateLeft > 0) c = std::min(c, gateLeft);
        lfo += c / sr * 0.05f; lfo -= std::floor(lfo);
        bass.params[1].value = clampf(cutoff + (hard ? 0.16f : 0.f) + 0.07f * std::sin(TWO_PI * lfo), 0.f, 0.95f);
        bass.params[2].value = reso; bass.params[4].value = decay;
        bass.params[3].value = 0.42f; bass.params[5].value = 0.5f;
        bufB.assign(c, 0.f); bufD.assign(c, 0.f);
        bass.render(bufB.data(), c);
        static const float LV[DRUM_COUNT] = {0.95f, 0.62f, 0.34f, 0.34f, 0.55f, 1.0f};
        for (int d = 0; d < DRUM_COUNT; d++) {
            const std::vector<float>& s = drumBuf[d];
            if (hits[d].pos == SIZE_MAX) continue;
            double st = FSR / sr * (d == GABBER ? std::exp2((root - 31) / 12.0) : 1.0); size_t k = hits[d].pos;      // position en échantillons de sortie
            for (int i = 0; i < c; i++, k++) {
                double x = k * st; size_t a = (size_t)x;
                if (a + 1 >= s.size()) { k = SIZE_MAX; break; }
                bufD[i] += (s[a] + (s[a + 1] - s[a]) * (float)(x - a)) * hits[d].gain * LV[d];
            }
            hits[d].pos = k;
        }
        bool talking = false;
        for (const Talk& t : talk) talking = talking || t.s;
        const float bg = bassGain * (hard ? 0.72f : 1.f), dg = drumGain * (hard ? 0.48f : 1.f);
        const float dk = decayCoef(hard ? 0.07f : 0.13f, sr), want = last >= 0 ? mtof((float)last) : 49.f, gl = 1.f - decayCoef(0.03f, sr);
        const float subTo = gateLeft > 0 && !hard ? 1.f : 0.f, subK = 1.f - decayCoef(gateLeft > 0 ? 0.006f : 0.045f, sr);
        const float fatK = 1.f - std::exp(-TWO_PI * (hard ? 5000.f : 2200.f) / sr), loK = 1.f - std::exp(-TWO_PI * (hard ? 7500.f : 5200.f) / sr), tk = 1.f - decayCoef(0.08f, sr);
        for (int i = 0; i < c; i++) {
            // La basse acide, plus un sinus à la même hauteur ; le tout saturé ensemble : gros, gras, et audible
            // même sur de petits haut-parleurs.
            subHz += (want - subHz) * gl; subAmp += (subTo - subAmp) * subK;
            subPh += subHz / sr; if (subPh >= 1.f) subPh -= 1.f;
            float g = softclip((bufB[i] * 2.6f + std::sin(TWO_PI * subPh) * subAmp * 0.42f) * 2.8f);
            fatLp += (g - fatLp) * fatK;
            float b = fatLp * bg * (1.f - 0.75f * duck);
            duck *= dk;
            talkDuck += ((talking ? 1.f : 0.f) - talkDuck) * tk;
            // Vieil échantillonneur : 16 kHz, une dizaine de bits, aigus adoucis ; quelques poussières de vinyle.
            holdPh += 16000.f / sr;
            if (holdPh >= 1.f) { holdPh -= 1.f; hold = std::round((b + softclip(bufD[i] * 1.4f) * dg) * 420.f) / 420.f; }
            if (running && rnd() < 7.f / sr) crack = (rnd() - 0.5f) * 0.09f;
            lo1 += (hold + crack - lo1) * loK; lo2 += (lo1 - lo2) * loK; crack *= 0.6f;
            float o = lo2 * (1.f - 0.4f * talkDuck);
            lr[2 * (done + i)] += o; lr[2 * (done + i) + 1] += o;
        }
        for (Voice& v : voices) {
            if (v.f < 0) continue;
            const std::vector<float>& s = fxBuf[v.f];
            double st = v.rate * FSR / sr;
            for (int i = 0; i < c; i++) {
                size_t a = (size_t)v.pos;
                if (a + 1 >= s.size()) { v.f = -1; break; }
                float x = s[a] + (s[a + 1] - s[a]) * (float)(v.pos - a);
                lr[2 * (done + i)] += x * v.l; lr[2 * (done + i) + 1] += x * v.r;
                v.pos += st;
            }
        }
        for (Talk& t : talk) {
            if (!t.s) continue;
            const std::vector<float>& s = *t.s;
            for (int i = 0; i < c; i++, t.pos += VOICE_SR / sr) {
                size_t a = (size_t)t.pos;
                if (a + 1 >= s.size()) { t.s = nullptr; break; }
                float x = s[a] + (s[a + 1] - s[a]) * (float)(t.pos - a);
                lr[2 * (done + i)] += x * t.l; lr[2 * (done + i) + 1] += x * t.r;
            }
        }
        if (gateLeft > 0 && (gateLeft -= c) <= 0) { if (last >= 0) bass.noteOff(last); gateLeft = -1; }
        done += c;
    }
    beat = beat * std::exp(-n / sr * 6.f);
}

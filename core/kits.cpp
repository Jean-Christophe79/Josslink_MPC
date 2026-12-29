// Batterie et percussions entièrement synthétisées (style boîtes à rythmes analogiques).
#include "instruments.h"
#include <cstdio>

using namespace dsp;

namespace {

const float HAT_F[6] = {205.3f, 304.4f, 369.6f, 522.7f, 800.f, 540.f};
const float CHIME_F[6] = {2630.f, 3130.f, 3520.f, 4190.f, 4700.f, 5270.f};

const char* DRUM_NAMES[16] = {
    "Kick", "Snare", "HH fermé", "HH ouvert", "Clap", "Rim", "Tom grave", "Tom médium",
    "Tom aigu", "Crash", "Ride", "Cowbell", "Claves", "Kick long", "Snare 2", "Tambourin"};
const char* PERC_NAMES[16] = {
    "Bongo ai.", "Bongo gr.", "Conga mute", "Conga ouv.", "Conga gr.", "Timbale ai",
    "Timbale gr", "Agogo ai.", "Agogo gr.", "Cabasa", "Maracas", "Sifflet 1", "Sifflet 2",
    "Quijada", "Carillon", "Triangle"};

inline float sinp(float& ph, float f, float sr) {
    float v = std::sin(TWO_PI * ph);
    ph += f / sr; if (ph >= 1.f) ph -= 1.f;
    return v;
}
inline float sqp(float& ph, float f, float sr) {
    float v = ph < 0.5f ? 1.f : -1.f;
    ph += f / sr; if (ph >= 1.f) ph -= 1.f;
    return v;
}
// Durée au bout de laquelle une décroissance de constante tau devient inaudible (-60 dB).
inline float tail(float tau) { return tau * 6.9f + 0.01f; }

}  // namespace

void PercVoice::trigger(float v, float tm, float dm, float sr) {
    active = true; t = 0.f; vel = v; tune = tm; decay = dm;
    for (float& x : ph) x = 0.f;
    e1 = 1.f; e2 = 1.f; spark = 0.f; nextSpark = 0.f;
    f1.reset(); f2.reset();
    trEnv = 1.f; trCoef = decayCoef(0.004f, sr); lp = 0.f; lpCoef = 1.f - std::exp(-TWO_PI * 1000.f / sr);
    // Vitesse de la descente du kick : 0,5 = d'origine, 1 = très rapide (claque), 0 = lente.
    float spd = std::pow(2.f, (0.5f - speed) * 3.f);
    float tau = 0.3f;
    switch (type) {
        case S_KICK:      c1 = decayCoef(0.035f * spd, sr); tau = 0.35f * dm; break;
        case S_KICK_LONG: c1 = decayCoef(0.03f * spd, sr);  tau = 1.1f * dm; break;
        case S_SNARE:  c1 = decayCoef(0.07f, sr); tau = 0.14f * dm; f1.set(1800.f * tm, 0.7f, sr); break;
        case S_SNARE2: c1 = decayCoef(0.05f, sr); tau = 0.22f * dm; f1.set(4200.f * tm, 0.6f, sr); break;
        case S_CLAP:   tau = 0.12f * dm; f1.set(1150.f * tm, 1.6f, sr); maxT = 0.03f + tail(tau); c2 = 0; return;
        case S_RIM:    c1 = decayCoef(0.012f, sr); tau = 0.004f; f1.set(600.f, 0.7f, sr); maxT = 0.1f; c2 = decayCoef(tau, sr); return;
        case S_HH_CLOSED:  tau = 0.035f * dm; f1.set(10000.f * tm, 0.9f, sr); f2.set(7000.f * tm, 0.7f, sr); break;
        case S_HH_OPEN:    tau = 0.32f * dm;  f1.set(10000.f * tm, 0.9f, sr); f2.set(7000.f * tm, 0.7f, sr); break;
        case S_CRASH:      tau = 1.1f * dm;   f1.set(8000.f * tm, 0.6f, sr);  f2.set(4500.f * tm, 0.7f, sr); break;
        case S_RIDE:       tau = 1.4f * dm;   f1.set(6500.f * tm, 1.2f, sr);  f2.set(3500.f * tm, 0.7f, sr); break;
        case S_TAMBOURINE: tau = 0.18f * dm;  f1.set(9000.f * tm, 1.0f, sr);  f2.set(6000.f * tm, 0.7f, sr); break;
        case S_TOM_LO:  c1 = decayCoef(0.05f, sr); tau = 0.32f * dm; break;
        case S_TOM_MID: c1 = decayCoef(0.05f, sr); tau = 0.28f * dm; break;
        case S_TOM_HI:  c1 = decayCoef(0.05f, sr); tau = 0.24f * dm; break;
        case S_COWBELL: c1 = decayCoef(0.015f, sr); tau = 0.22f * dm; f1.set(1800.f * tm, 1.5f, sr); break;
        case S_CLAVES:  tau = 0.03f * dm; break;
        case S_BONGO_HI:    c1 = decayCoef(0.012f, sr); tau = 0.09f * dm; break;
        case S_BONGO_LO:    c1 = decayCoef(0.012f, sr); tau = 0.12f * dm; break;
        case S_CONGA_MUTE:  c1 = decayCoef(0.010f, sr); tau = 0.045f * dm; break;
        case S_CONGA_OPEN:  c1 = decayCoef(0.012f, sr); tau = 0.22f * dm; break;
        case S_CONGA_LO:    c1 = decayCoef(0.012f, sr); tau = 0.26f * dm; break;
        case S_TIMBALE_HI:
        case S_TIMBALE_LO:  c1 = decayCoef(0.05f, sr); tau = 0.3f * dm; f1.set(3500.f * tm, 1.0f, sr); break;
        case S_AGOGO_HI:
        case S_AGOGO_LO:    c1 = decayCoef(0.05f, sr); tau = 0.3f * dm; break;
        case S_CABASA:  tau = 0.07f * dm;  f1.set(5000.f * tm, 0.7f, sr); maxT = 0.006f + tail(tau); c2 = decayCoef(tau, sr); return;
        case S_MARACAS: tau = 0.035f * dm; f1.set(7000.f * tm, 0.7f, sr); maxT = 0.002f + tail(tau); c2 = decayCoef(tau, sr); return;
        case S_WHISTLE_SHORT: maxT = 0.12f * dm + 0.2f; return;
        case S_WHISTLE_LONG:  maxT = 0.55f * dm + 0.2f; return;
        case S_QUIJADA: tau = 0.7f * dm; f1.set(3200.f * tm, 3.0f, sr); break;
        case S_CHIME:   tau = 0.9f * dm; c1 = decayCoef(0.03f, sr); break;
        case S_TRIANGLE: c1 = decayCoef(0.3f, sr); tau = 1.0f * dm; break;
    }
    c2 = decayCoef(tau, sr);
    maxT = tail(tau);
}

// Attaque : en dessous de 0,5 l'attaque s'adoucit (jusqu'à un fondu de 12 ms), au-dessus elle claque
// (le début du son est renforcé jusqu'à ×3, avec un petit clic). Brillance : bascule grave / aigu autour de 1 kHz.
float PercVoice::process(float sr) {
    float t0 = t;
    float out = raw(sr);
    if (attack > 0.5f) {
        float n = rng.next();
        float g = (attack - 0.5f) * 2.f;
        out *= 1.f + 2.f * g * trEnv;
        out += n * g * 0.35f * trEnv * trEnv * trEnv;
    } else if (attack < 0.5f) {
        float g = (0.5f - attack) * 2.f;
        out *= 1.f - 0.6f * g * trEnv;
        float fi = 0.012f * g * g;
        if (t0 < fi) out *= t0 / fi;
    }
    trEnv *= trCoef;
    if (tone < 0.49f || tone > 0.51f) {
        lp += (out - lp) * lpCoef;
        out = 2.f * ((1.f - tone) * lp + tone * (out - lp));
    }
    return out;
}

float PercVoice::raw(float sr) {
    float out = 0.f;
    float n = rng.next();
    switch (type) {
        case S_KICK: {
            // Descente : la hauteur part de haut et tombe vers 48 Hz (0 = pas de descente, 1 = ×2)
            float f = (48.f + 260.f * sweep * e1) * tune;
            out = softclip(1.6f * sinp(ph[0], f, sr) * e2);
            // Petit coup de batte : bruit filtré (vers 3 kHz) sur 2 ms, pas de bruit blanc brut (claquait).
            if (t < 0.002f) { ph[5] += (n - ph[5]) * 0.33f; out += ph[5] * 0.35f * (1.f - t / 0.002f); }
            e1 *= c1; e2 *= c2; break;
        }
        case S_KICK_LONG: {
            float f = (44.f + 140.f * sweep * e1) * tune;
            out = softclip(1.3f * sinp(ph[0], f, sr) * e2);
            e1 *= c1; e2 *= c2; break;
        }
        case S_SNARE:
        case S_SNARE2: {
            float tone = 0.55f * sinp(ph[0], 185.f * tune, sr) + 0.45f * sinp(ph[1], 330.f * tune, sr);
            f1.process(n);
            // Timbre : plus de peau (0) ou plus de timbre / grain (1)
            float gT = std::min(1.f, 2.f * (1.f - snappy)) * (snappy < 0.5f ? 1.f + (0.5f - snappy) : 1.f);
            float gN = std::min(1.f, 2.f * snappy) * (snappy > 0.5f ? 1.f + (snappy - 0.5f) : 1.f);
            if (type == S_SNARE) out = tone * e1 * 0.6f * gT + f1.hp * e2 * 0.8f * gN;
            else                 out = tone * e1 * 0.4f * gT + f1.bp * e2 * 1.4f * gN;
            e1 *= c1; e2 *= c2; break;
        }
        case S_CLAP: {
            float env = 0.f;
            for (int k = 0; k < 3; k++) {
                float tk = t - k * 0.010f;
                if (tk >= 0.f) { float v = std::exp(-tk / 0.0035f); if (v > env) env = v; }
            }
            if (t >= 0.025f) {
                float v = 0.8f * std::exp(-(t - 0.025f) / (0.12f * decay));
                if (v > env) env = v;
            }
            f1.process(n);
            out = f1.bp * env * 2.2f; break;
        }
        case S_RIM: {
            float s = (0.6f * sinp(ph[0], 1700.f * tune, sr) + 0.5f * sinp(ph[1], 480.f * tune, sr)) * e1 + n * e2 * 0.5f;
            f1.process(s);
            out = f1.hp * 1.2f;
            e1 *= c1; e2 *= c2; break;
        }
        case S_HH_CLOSED: case S_HH_OPEN: case S_CRASH: case S_RIDE: case S_TAMBOURINE: {
            float metal = 0.f;
            for (int i = 0; i < 6; i++) metal += sqp(ph[i], HAT_F[i] * tune * 1.4f, sr);
            metal /= 6.f;
            float mix, gain = 2.5f;
            switch (type) {
                case S_CRASH: mix = metal * 0.4f + n * 0.6f; gain = 2.0f; break;
                case S_RIDE:  mix = metal * 0.8f + n * 0.2f; gain = 1.6f; break;
                case S_TAMBOURINE:
                    mix = (n * 0.6f + metal * 0.4f) * (0.55f + 0.45f * std::sin(TWO_PI * 18.f * t)); break;
                default: mix = metal * 0.7f + n * 0.3f; break;
            }
            f1.process(mix); f2.process(f1.bp);
            out = f2.hp * e2 * gain;
            e2 *= c2; break;
        }
        case S_TOM_LO: case S_TOM_MID: case S_TOM_HI: {
            float base = type == S_TOM_LO ? 95.f : (type == S_TOM_MID ? 135.f : 185.f);
            out = sinp(ph[0], base * tune * (1.f + sweep * e1), sr) * e2 + n * std::exp(-t / 0.006f) * 0.15f;
            e1 *= c1; e2 *= c2; break;
        }
        case S_COWBELL: {
            float s = 0.5f * sqp(ph[0], 540.f * tune, sr) + 0.5f * sqp(ph[1], 800.f * tune, sr);
            f1.process(s);
            out = f1.bp * (0.6f * e1 + 0.4f * e2) * 1.8f;
            e1 *= c1; e2 *= c2; break;
        }
        case S_CLAVES:
            out = sinp(ph[0], 2500.f * tune, sr) * e2 * 0.8f;
            e2 *= c2; break;
        case S_BONGO_HI: case S_BONGO_LO: case S_CONGA_MUTE: case S_CONGA_OPEN: case S_CONGA_LO: {
            float base = 410.f;
            if (type == S_BONGO_LO) base = 310.f;
            else if (type == S_CONGA_MUTE || type == S_CONGA_OPEN) base = 340.f;
            else if (type == S_CONGA_LO) base = 230.f;
            out = sinp(ph[0], base * tune * (1.f + 0.4f * sweep * e1), sr) * e2;
            out += n * std::exp(-t / 0.003f) * 0.12f;
            e1 *= c1; e2 *= c2; break;
        }
        case S_TIMBALE_HI: case S_TIMBALE_LO: {
            float f = (type == S_TIMBALE_HI ? 560.f : 400.f) * tune;
            float s = 0.6f * sinp(ph[0], f, sr) + 0.4f * sinp(ph[1], f * 1.47f, sr);
            f1.process(n);
            out = s * e2 * 0.8f + f1.bp * e1 * 0.6f;
            e1 *= c1; e2 *= c2; break;
        }
        case S_AGOGO_HI: case S_AGOGO_LO: {
            float f = (type == S_AGOGO_HI ? 920.f : 640.f) * tune;
            out = (sinp(ph[0], f, sr) + 0.45f * sinp(ph[1], f * 2.72f, sr) * e1) * e2 * 0.6f;
            e1 *= c1; e2 *= c2; break;
        }
        case S_CABASA: case S_MARACAS: {
            float att = type == S_CABASA ? 0.006f : 0.002f;
            float env;
            if (t < att) env = t / att; else { env = e2; e2 *= c2; }
            f1.process(n);
            out = f1.hp * env * 0.9f; break;
        }
        case S_WHISTLE_SHORT: case S_WHISTLE_LONG: {
            float dur = (type == S_WHISTLE_SHORT ? 0.12f : 0.55f) * decay;
            float env = t < 0.012f ? t / 0.012f : 1.f;
            if (t > dur) env *= std::exp(-(t - dur) / 0.02f);
            float f = 2400.f * tune * (1.f + 0.012f * std::sin(TWO_PI * 30.f * t));
            out = sinp(ph[0], f, sr) * env * 0.5f; break;
        }
        case S_QUIJADA: {
            float pulse = 0.5f + 0.5f * std::cos(TWO_PI * 22.f * t);
            pulse = pulse * pulse * pulse; pulse *= pulse;
            f1.process(n);
            out = (f1.bp * 3.f + sinp(ph[0], 2200.f * tune, sr) * 0.2f) * e2 * pulse;
            e2 *= c2; break;
        }
        case S_CHIME: {
            if (t >= nextSpark) {
                spark = 1.f;
                e1 = CHIME_F[(rng.s >> 8) % 6] * tune;
                nextSpark += 0.025f + 0.03f * (rng.next() * 0.5f + 0.5f);
            }
            out = (sinp(ph[0], e1, sr) * spark + sinp(ph[1], 5900.f * tune, sr) * 0.15f) * e2 * 0.4f;
            spark *= c1; e2 *= c2; break;
        }
        case S_TRIANGLE: {
            float f = 1250.f * tune;
            out = (sinp(ph[0], f, sr) + (0.5f * sinp(ph[1], f * 2.76f, sr) + 0.3f * sinp(ph[2], f * 5.4f, sr)) * e1) * e2 * 0.45f;
            e1 *= c1; e2 *= c2; break;
        }
    }
    t += 1.f / sr;
    if (t > maxT) active = false;
    return out * vel;
}

DrumKit::DrumKit(bool percussion) : perc(percussion) {
    params.push_back({"Saturation", 0.0f, {}});
    for (auto& row : soundParam) for (float& v : row) v = 0.5f;
    for (int i = 0; i < PADS; i++) setOrigin(i, i < BANK ? i : -1);
}

void DrumKit::setOrigin(int pad, int sound) {
    if (pad < 0 || pad >= PADS) return;
    origin[pad] = sound >= 0 && sound < BANK ? sound : -1;
    voices[pad] = PercVoice(); tails[pad] = PercVoice(); tailGain[pad] = 0.f;
    if (origin[pad] < 0) return;
    voices[pad].type = (SoundType)((perc ? S_BONGO_HI : S_KICK) + sound);
    voices[pad].rng.s = 0x9E3779B9u * (sound + 1);
}

const char* DrumKit::originName(int sound) { return sound >= 0 && sound < BANK ? DRUM_NAMES[sound] : ""; }

// Quatrième (et cinquième) réglage selon le son.
static int extraKind(SoundType t) {
    switch (t) {
        case S_KICK: case S_KICK_LONG: return 0;                                     // Descente, Vitesse
        case S_SNARE: case S_SNARE2: return 1;                                       // Timbre
        case S_TOM_LO: case S_TOM_MID: case S_TOM_HI: case S_BONGO_HI: case S_BONGO_LO:
        case S_CONGA_MUTE: case S_CONGA_OPEN: case S_CONGA_LO: return 2;             // Descente
        default: return 3;                                                           // Brillance
    }
}

int DrumKit::soundParamCount(int i) const {
    if (i < 0 || i >= PADS) return 0;
    if (samples[i] || origin[i] < 0) return 3;   // un sample : Accord, Attaque, Longueur
    return extraKind(voices[i].type) == 0 ? 5 : 4;
}

const char* DrumKit::soundParamName(int i, int k) const {
    static const char* BASE[3] = {"Accord", "Attaque", "Longueur"};
    if (k < 3) return BASE[k];
    switch (extraKind(voices[origin[i] < 0 ? i & (BANK - 1) : i].type)) {
        case 0: return k == 3 ? "Descente" : "Vitesse";
        case 1: return "Timbre";
        case 2: return "Descente";
        default: return "Brillance";
    }
}

// Banque A : les sons de la piste Drums. Banque B : l'instrument General MIDI de la note du pad (52 à 67, Engine::kitNote).
const char* DrumKit::standardName(int pad) {
    static const char* const B[BANK] = {"China", "Ride cloche", "Tambourin 2", "Splash", "Cowbell 2", "Crash 2", "Vibraslap", "Ride 2",
        "Bongo aigu", "Bongo grave", "Conga mute", "Conga ouverte", "Conga grave", "Timbale aiguë", "Timbale grave", "Agogo aigu"};
    return pad < 0 || pad >= 2 * BANK ? "" : pad < BANK ? DRUM_NAMES[pad] : B[pad - BANK];
}

const char* DrumKit::soundName(int i) const {
    if (i < 0 || i >= PADS) return "";
    if (samples[i]) return samples[i]->name.c_str();
    if (origin[i] >= 0) return perc ? PERC_NAMES[origin[i]] : DRUM_NAMES[origin[i]];
    static char empty[PADS][8];   // pad vide : « B1 » … « D16 »
    std::snprintf(empty[i], sizeof empty[i], "%c%d", 'A' + i / BANK, i % BANK + 1);
    return empty[i];
}

void DrumKit::noteOn(int pitch, float vel, bool accent, bool slide) {
    (void)slide;
    int i = pitch;
    if (i < 0 || i >= PADS) return;
    // Vélocité → volume comme dans Ableton (mesuré sur un Drum Rack : 0,179 dB par cran, droite en dB) :
    // 127 = 0 dB, 100 = −4,8 dB, 1 = −22,5 dB. (Avant : vélocité/127, soit −42 dB pour 1.)
    if (vel <= 0.f) return;
    vel = std::pow(10.f, VEL_DB_STEP * (std::fmin(vel, 1.f) * 127.f - 127.f) / 20.f);
    if (accent) vel *= 1.3f;
    vel *= std::pow(10.f, levelDb[i] / 20.f);
    const float* sp = soundParam[i];
    float tm = std::pow(2.f, (sp[0] - 0.5f) * 2.f);   // ±1 octave
    float dm = std::pow(2.f, (sp[2] - 0.5f) * 3.f);   // longueur ÷2,8 à ×2,8
    bool isSmp = samples[i] && samples[i]->frames() > 0;
    fadeOut(i, false);   // le son synthétisé qui sonne encore s'éteint en douceur ; les samples, eux, continuent
    if (isSmp) {
        SmpVoice* slots = smp[i];
        int live = 0, oldest = -1;
        for (int k = 0; k < SMP_SLOTS; k++)
            if (slots[k].active && !slots[k].fading) { live++; if (oldest < 0 || slots[k].age < slots[oldest].age) oldest = k; }
        if (live >= SMP_POLY && oldest >= 0) { slots[oldest].fading = true; slots[oldest].fade = 1.f; }   // trop de coups : le plus ancien s'efface
        int k = -1;
        for (int j = 0; j < SMP_SLOTS && k < 0; j++) if (!slots[j].active) k = j;
        if (k < 0) {   // tout est pris : on reprend la voix qui s'efface le plus
            k = 0;
            for (int j = 1; j < SMP_SLOTS; j++) if (slots[j].fading && (!slots[k].fading || slots[j].fade < slots[k].fade)) k = j;
        }
        SmpVoice& v = slots[k];
        v.s = samples[i]; v.pos = 0.0; v.rate = v.s->sr / sr * tm; v.gain = vel; v.active = true;
        v.fading = false; v.fade = 1.f; v.age = ++smpAge;
        // Longueur : au-dessus de 0,5 le sample joue en entier ; en dessous il s'éteint plus tôt.
        v.t = 0.f; v.fadeIn = sp[1] < 0.5f ? 0.012f * (0.5f - sp[1]) * 2.f : 0.f;
        v.decay = sp[2] < 0.5f ? 0.03f + sp[2] * 2.f : 0.f;
    } else if (origin[i] >= 0) {
        PercVoice& pv = voices[i];
        pv.attack = sp[1];
        int kind = extraKind(pv.type);
        pv.sweep = kind == 0 || kind == 2 ? sp[3] : 0.5f;
        pv.speed = kind == 0 ? sp[4] : 0.5f;
        pv.snappy = kind == 1 ? sp[3] : 0.5f;
        pv.tone = kind == 3 ? sp[3] : 0.5f;
        pv.trigger(vel, tm, dm, sr);
    }
    if (!perc && i == 2) fadeOut(3);   // le charley fermé coupe l'ouvert (en douceur)
    if (!perc && !isSmp && i != 2 && origin[i] == 2)   // celui d'origine, posé ailleurs, coupe aussi l'ouvert d'origine
        for (int k = 0; k < PADS; k++) if (origin[k] == 3 && !samples[k]) fadeOut(k);
    flash[i] = 1.f;
}

void DrumKit::fadeOut(int i, bool samplesToo) {
    if (voices[i].active) { tails[i] = voices[i]; tailGain[i] = 1.f; voices[i].active = false; }
    if (samplesToo)
        for (auto& v : smp[i]) if (v.active && !v.fading) { v.fading = true; v.fade = 1.f; }
}

void DrumKit::allOff() {
    for (auto& v : voices) v.active = false;
    for (auto& v : tails) v.active = false;
    for (auto& pad : smp) for (auto& v : pad) { v.active = false; v.fading = false; v.s.reset(); }
}

// Saturation d'un signal, d = 0..4.
static inline float saturate(float x, float d) { return d > 0.01f ? dsp::softclip(x * (1.f + d)) / (1.f + d * 0.3f) : x; }

void DrumKit::renderSample(SmpVoice& v, float own, float* L, float* R, int n) {
    float drive = p(0) * 4.f;
    const Sample& s = *v.s;
    size_t len = s.frames();
    float g = v.gain * SAMPLE_GAIN;
    const float fadeStep = 1.f / (0.006f * sr);
    for (int i = 0; i < n; i++) {
        size_t a = (size_t)v.pos;
        if (a + 1 >= len) { v.active = false; v.s.reset(); break; }
        float t = (float)(v.pos - a);
        float l = s.L[a] + (s.L[a + 1] - s.L[a]) * t;
        float r = s.R[a] + (s.R[a + 1] - s.R[a]) * t;
        l = saturate(l, own); r = saturate(r, own);
        if (drive > 0.01f) { l = dsp::softclip(l * (1.f + drive)) / (1.f + drive * 0.3f); r = dsp::softclip(r * (1.f + drive)) / (1.f + drive * 0.3f); }
        float env = 1.f;
        if (v.fadeIn > 0.f && v.t < v.fadeIn) env = v.t / v.fadeIn;
        if (v.decay > 0.f) { env *= std::exp(-v.t / v.decay); if (v.t > tail(v.decay)) { v.active = false; v.s.reset(); break; } }
        if (v.fading) {   // voix coupée : fondu de 6 ms
            env *= v.fade;
            v.fade -= fadeStep;
            if (v.fade <= 0.f) { v.active = false; v.fading = false; v.s.reset(); break; }
        }
        v.t += 1.f / sr;
        L[i] += l * g * env; R[i] += r * g * env;
        v.pos += v.rate;
    }
}

void DrumKit::renderStereo(float* L, float* R, int n) {
    render(L, n);                       // sons synthétisés (mono)
    for (int i = 0; i < n; i++) R[i] += L[i];
    for (int i = 0; i < PADS; i++)
        for (auto& v : smp[i]) if (v.active) renderSample(v, soundSat[i] * 4.f, L, R, n);
}

void DrumKit::render(float* out, int n) {
    float drive = p(0) * 4.f;
    const float fadeStep = 1.f / (0.006f * sr);   // fondu de 6 ms
    for (int s = 0; s < n; s++) {
        float sum = 0.f;
        for (int i = 0; i < PADS; i++) if (voices[i].active) {
            float x = voices[i].process(sr);
            sum += soundSat[i] > 0.f ? saturate(x * 0.5f, soundSat[i] * 4.f) * 2.f : x;
        }
        for (int i = 0; i < PADS; i++) {
            if (!tails[i].active) continue;
            float x = tails[i].process(sr);
            if (soundSat[i] > 0.f) x = saturate(x * 0.5f, soundSat[i] * 4.f) * 2.f;
            sum += x * tailGain[i];
            tailGain[i] -= fadeStep;
            if (tailGain[i] <= 0.f) tails[i].active = false;
        }
        sum *= 0.5f;
        if (drive > 0.01f) sum = softclip(sum * (1.f + drive)) / (1.f + drive * 0.3f);
        out[s] += sum;
    }
}

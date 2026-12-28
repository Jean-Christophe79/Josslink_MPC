// Synthé polyphonique (8 voix) avec quatre sons : analogique, piano électrique (FM),
// orgue (harmoniques) et cordes pincées (Karplus-Strong).
#include "instruments.h"

using namespace dsp;

enum { SND_ANALOG, SND_PIANO, SND_ORGAN, SND_PLUCK, SND_SAMPLE_ };

PolySynth::PolySynth() {
    // 0 à 4 : réglages de tous les sons (gardés à ces places : anciens projets).
    params.push_back({"Son", 0.f, {"Analog", "Piano", "Orgue", "Pincé", "Sample"}});
    params.push_back({"Coupure", 0.45f, {}});
    params.push_back({"Résonance", 0.25f, {}});
    params.push_back({"Attaque", 0.15f, {}});
    params.push_back({"Relâche", 0.40f, {}});
    // 5 à 31 : son « Analog » à 2 oscillateurs.
    params.push_back({"Osc 1", 0.f, {"Scie", "Carré", "Triangle", "Sinus", "Supersaw", "Bruit"}});
    params.push_back({"Forme 1", 0.5f, {}});
    params.push_back({"Osc 2", 0.f, {"Scie", "Carré", "Triangle", "Sinus", "Bruit"}});
    params.push_back({"Accord 2", 0.5f, {}});
    params.push_back({"Fin 2", 0.57f, {}});
    params.push_back({"Niveau 2", 0.8f, {}});
    params.push_back({"Modulation", 0.f, {"Aucune", "Sync", "Anneau"}});
    params.push_back({"Filtre", 0.f, {"Bas 24", "Bas 12", "Haut 12"}});
    params.push_back({"Env filtre", 0.7f, {}});
    params.push_back({"Déclin", 0.5f, {}});
    params.push_back({"Maintien", 0.75f, {}});
    params.push_back({"F attaque", 0.2f, {}});
    params.push_back({"F déclin", 0.45f, {}});
    params.push_back({"F maintien", 0.25f, {}});
    params.push_back({"F relâche", 0.4f, {}});
    params.push_back({"LFO", 0.f, {"Triangle", "Carré", "Scie", "Aléatoire"}});
    params.push_back({"LFO vitesse", 0.45f, {}});
    params.push_back({"LFO hauteur", 0.f, {}});
    params.push_back({"LFO filtre", 0.f, {}});
    params.push_back({"LFO forme", 0.f, {}});
    params.push_back({"Portamento", 0.f, {}});
    params.push_back({"Voix", 0.f, {"Poly", "Mono", "Unisson"}});
    params.push_back({"Chorus", 0.2f, {}});
    params.push_back({"Écho", 0.f, {}});
    params.push_back({"Écho temps", 0.45f, {}});
    params.push_back({"Écho répét.", 0.3f, {}});
    params.push_back({"Préréglage", 0.f, std::vector<std::string>(Analog2::PRESETS, Analog2::PRESETS + Analog2::NPRESETS)});
    Analog2::applyPreset(0, params);
    setSampleRate(sr);
}

std::string PolySynth::paramLabel(int i) const {
    if (i == 1 && params[0].index() != SND_ANALOG) return "Brillance";
    return params[i].name;
}

bool PolySynth::paramVisible(int i) const { return i <= 4 || params[0].index() == SND_ANALOG; }

std::string PolySynth::valueText(int i) const {
    if (params[0].index() != SND_ANALOG && i == 1) return "";
    return Analog2::valueText(i, params[i].value);
}

std::vector<Instrument::Group> PolySynth::paramGroups() const {
    if (params[0].index() != SND_ANALOG) return {};
    return {
        {"Filtre", {1, 2, 13, 12, 16, 17, 18, 19}},
        {"Oscillateurs", {5, 6, 7, 11, 8, 9, 10, 25}},
        {"Ampli", {3, 14, 15, 4, -1}},
        {"LFO", {20, 21, 22, 23, 24}},
        {"Effets", {27, 28, 29, 30}},
        {"Sons", {PRESET, 0, 26}},
    };
}

void PolySynth::paramChanged(int i) {
    if (i == PRESET) { analog.allOff(); Analog2::applyPreset(params[PRESET].index(), params); }
}

void PolySynth::setSampleRate(float s) {
    sr = s;
    analog.setSampleRate(s);
    for (auto& v : voices) v.ks.assign((size_t)(sr / 20.f) + 2, 0.f);
}

void PolySynth::noteOn(int pitch, float vel, bool accent, bool slide) {
    (void)slide;
    if (accent) vel = std::fmin(vel * 1.3f, 1.f);
    // Voix libre, sinon la plus ancienne.
    Voice* v = nullptr;
    for (auto& x : voices) if (!x.env.active()) { v = &x; break; }
    if (!v) {
        v = &voices[0];
        for (auto& x : voices) if (x.age < v->age) v = &x;
    }
    int mode = params[0].index();
    if (mode == SND_ANALOG) { analog.noteOn(pitch, vel); return; }
    v->note = pitch; v->held = true; v->age = ++counter;
    v->freq = mtof((float)pitch); v->vel = vel; v->t = 0.f;
    float att = 0.002f * std::pow(1000.f, p(3));
    float rel = 0.01f * std::pow(300.f, p(4));
    switch (mode) {
        case SND_ANALOG:
            v->env.a = att; v->env.d = 0.4f; v->env.s = 0.75f; v->env.r = rel;
            v->fenv.a = 0.002f + att * 0.5f; v->fenv.d = 0.35f; v->fenv.s = 0.25f; v->fenv.r = rel;
            break;
        case SND_PIANO:
            v->env.a = 0.002f + att * 0.2f; v->env.d = 2.5f; v->env.s = 0.f; v->env.r = rel * 0.5f + 0.05f;
            v->fm1 = v->fm2 = 0.f;
            break;
        case SND_ORGAN:
            v->env.a = 0.005f + att * 0.5f; v->env.d = 0.1f; v->env.s = 1.f; v->env.r = 0.03f + rel * 0.3f;
            break;
        case SND_SAMPLE:
            v->env.a = att; v->env.d = 0.3f; v->env.s = 1.f; v->env.r = rel;
            v->s = sample; v->spos = 0.0;
            v->srate = sample ? sample->sr / sr * std::pow(2.f, (pitch - 60) / 12.f) : 1.0;
            break;
        case SND_PLUCK: {
            v->env.a = 0.001f; v->env.d = 0.1f; v->env.s = 1.f; v->env.r = 0.08f;
            int len = (int)(sr / v->freq);
            if (len < 2) len = 2;
            if (len > (int)v->ks.size()) len = (int)v->ks.size();
            v->ksLen = len; v->ksPos = 0;
            float lpK = 0.15f + 0.85f * p(1), lp = 0.f;
            for (int i = 0; i < len; i++) { lp += (rng.next() - lp) * lpK; v->ks[i] = lp; }
            break;
        }
    }
    v->env.gateOn(); v->fenv.gateOn();
}

void PolySynth::noteOff(int pitch) {
    analog.noteOff(pitch);
    for (auto& v : voices)
        if (v.held && v.note == pitch) { v.held = false; v.env.gateOff(); v.fenv.gateOff(); }
}

void PolySynth::allOff() {
    analog.allOff();
    for (auto& v : voices) { v.held = false; v.env.stage = ADSR::OFF; v.fenv.stage = ADSR::OFF; v.env.value = 0.f; v.s.reset(); }
}

void PolySynth::renderStereo(float* L, float* R, int n) {
    if (params[0].index() == SND_ANALOG) { analog.renderStereo(L, R, n); return; }
    if (params[0].index() != SND_SAMPLE) { Instrument::renderStereo(L, R, n); return; }
    // Son « Sample » : lecture transposée, enveloppe, filtre passe-bas réglé par la brillance.
    float cut = 150.f * std::pow(130.f, p(1));
    float q = 0.6f + p(2) * 8.f;
    for (auto& v : voices) {
        if (!v.env.active()) continue;
        if (!v.s || v.s->frames() < 2) { v.env.stage = ADSR::OFF; continue; }
        const Sample& s = *v.s;
        v.filter.set(cut, q, sr); v.filterR.set(cut, q, sr);
        bool open = p(1) > 0.97f;
        for (int i = 0; i < n; i++) {
            size_t a = (size_t)v.spos;
            if (a + 1 >= s.frames()) { v.env.stage = ADSR::OFF; v.s.reset(); break; }
            float t = (float)(v.spos - a);
            float l = s.L[a] + (s.L[a + 1] - s.L[a]) * t;
            float r = s.R[a] + (s.R[a + 1] - s.R[a]) * t;
            if (!open) { v.filter.process(l); v.filterR.process(r); l = v.filter.lp; r = v.filterR.lp; }
            float e = v.env.next(sr) * v.vel * 0.8f;
            L[i] += l * e; R[i] += r * e;
            v.spos += v.srate;
        }
    }
}

void PolySynth::render(float* out, int n) {
    int mode = params[0].index();
    float bright = p(1), res = p(2);
    float baseCut = 150.f * std::pow(60.f, bright);
    float q = 0.6f + res * 8.f;
    float damp = 0.985f + 0.0145f * p(4);
    float lfoInc = 6.f / sr;
    const float orgRatio[5] = {0.5f, 1.f, 2.f, 3.f, 4.f};
    const float orgAmp[5] = {0.5f, 1.f, 0.6f, 0.3f + 0.5f * bright, 0.2f + 0.6f * bright};

    for (auto& v : voices) {
        if (!v.env.active()) continue;
        for (int i = 0; i < n; i++) {
            float e = v.env.next(sr);
            float s = 0.f;
            switch (mode) {
                case SND_ANALOG: {
                    float fe = v.fenv.next(sr);
                    if ((i & 7) == 0) v.filter.set(baseCut * (1.f + 3.f * fe), q, sr);
                    float o = 0.5f * v.o1.saw(v.freq, sr) + 0.5f * v.o2.saw(v.freq * 1.0041f, sr)
                            + 0.35f * v.o3.square(v.freq * 0.5f, sr);
                    v.filter.process(o);
                    s = v.filter.lp * 0.35f;
                    break;
                }
                case SND_PIANO: {
                    float index = (0.5f + bright * 3.f) * std::exp(-v.t / 0.6f) * v.vel;
                    float mod = std::sin(TWO_PI * v.fm2);
                    s = std::sin(TWO_PI * v.fm1 + index * mod) * 0.4f;
                    s += v.o3.sine(v.freq * 14.f, sr) * 0.12f * std::exp(-v.t / 0.04f);
                    v.fm1 += v.freq / sr; if (v.fm1 >= 1.f) v.fm1 -= 1.f;
                    v.fm2 += v.freq / sr; if (v.fm2 >= 1.f) v.fm2 -= 1.f;
                    break;
                }
                case SND_ORGAN: {
                    float vib = 1.f + 0.003f * std::sin(TWO_PI * (lfo + i * lfoInc));
                    for (int h = 0; h < 5; h++) {
                        s += std::sin(TWO_PI * v.org[h]) * orgAmp[h];
                        v.org[h] += v.freq * orgRatio[h] * vib / sr;
                        if (v.org[h] >= 1.f) v.org[h] -= 1.f;
                    }
                    s *= 0.4f / 2.6f;
                    break;
                }
                case SND_PLUCK: {
                    int nx = v.ksPos + 1; if (nx >= v.ksLen) nx = 0;
                    float y = v.ks[v.ksPos];
                    v.ks[v.ksPos] = 0.5f * (y + v.ks[nx]) * damp;
                    v.ksPos = nx;
                    s = y * 0.7f;
                    break;
                }
            }
            out[i] += s * e * v.vel;
            v.t += 1.f / sr;
        }
        // Un son percussif (piano) dont l'enveloppe est retombée libère sa voix.
        if (v.env.stage == ADSR::SUS && v.env.s <= 0.f) v.env.stage = ADSR::OFF;
    }
    lfo += lfoInc * n; if (lfo >= 1.f) lfo -= 1.f;
}

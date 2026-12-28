// Basse acide monophonique : oscillateur scie/carré, filtre 18 dB résonant,
// enveloppe de filtre, accent (qui s'accumule sur les accents rapprochés) et slide.
#include "instruments.h"

using namespace dsp;

AcidBass::AcidBass() {
    params.push_back({"Onde", 0.f, {"Scie", "Carré"}});
    params.push_back({"Coupure", 0.30f, {}});
    params.push_back({"Résonance", 0.70f, {}});
    params.push_back({"Enveloppe", 0.55f, {}});
    params.push_back({"Déclin", 0.35f, {}});
    params.push_back({"Accent", 0.60f, {}});
    params.push_back({"Glissé", SLIDE_DEFAULT, {}});   // durée du slide entre deux notes liées
}

// Glissé : 0 = aucun (saut direct, notes toujours liées), sinon 10 ms à 1 s pour faire 99 % du chemin.
float AcidBass::slideSeconds(float v) { return v < 0.005f ? 0.f : 0.01f * std::pow(10.f, v * 2.f); }

std::string AcidBass::valueText(int i) const {
    if (i != SLIDE) return "";
    float t = slideSeconds(params[SLIDE].value);
    if (t <= 0.f) return "Aucun";
    return std::to_string((int)std::lround(t * 1000.f)) + " ms";
}

void AcidBass::noteOn(int pitch, float vel, bool accent, bool slide) {
    (void)vel;
    pitchTarget = (float)pitch;
    if (!(gate && slideNext)) {      // pas de slide : on redéclenche
        // Une note sonne encore (notes qui se touchent) : elle s'éteint d'abord en 4 ms, puis la
        // nouvelle attaque (volume et filtre) repart de zéro, comme une vraie basse acide.
        porta = slideNext;           // slide puis silence : nouvelle attaque, mais la hauteur glisse
        if (amp > 0.001f) dip = std::max(1, (int)(0.004f * sr));
        else { if (!porta) pitchNow = (float)pitch; fenv = 1.f; dip = 0; }
    } else if (accent) fenv = 1.f;   // liée mais accentuée : le filtre réattaque, le volume ne coupe pas
    accentNow = accent;
    if (accent) accEnv = std::fmin(accEnv + 0.7f, 1.4f);
    slideNext = slide;
    gate = true;
    note = pitch;
}

void AcidBass::noteOff(int pitch) {
    if (pitch == note) gate = false;
}

void AcidBass::allOff() { gate = false; slideNext = porta = false; amp = 0.f; dip = 0; filter.reset(); }

void AcidBass::render(float* out, int n) {
    bool square = params[0].index() == 1;
    float cut = 40.f * std::pow(100.f, p(1));
    float res = p(2) * 7.2f;
    float envMod = p(3) * 4.5f;
    float decaySec = 0.15f * std::pow(13.f, p(4));   // le même avec accent : sinon une longue note accentuée finit plus sourde
    float fenvK = decayCoef(decaySec, sr);
    float accK = decayCoef(0.25f, sr);
    float slideT = slideSeconds(p(SLIDE));
    float glideK = slideT <= 0.f ? 1.f : 1.f - std::exp(std::log(0.01f) / (slideT * sr));
    float attK = 1.f - decayCoef(0.002f, sr);
    float relK = 1.f - decayCoef(0.008f, sr);
    float dipK = 1.f - decayCoef(0.001f, sr);
    float hpK = 1.f - decayCoef(1.f / (TWO_PI * 30.f), sr);
    float accAmt = p(5);
    float ampTo = accentNow ? 1.f + accAmt * 0.6f : 1.f;

    for (int i = 0; i < n; i++) {
        if (dip > 0) {                     // la note précédente s'éteint, puis la nouvelle démarre
            if (--dip == 0) { if (!porta) pitchNow = pitchTarget; fenv = 1.f; }
        } else pitchNow += (pitchTarget - pitchNow) * glideK;
        float f = mtof(pitchNow);
        float o = square ? osc.square(f, sr) * 0.8f : osc.saw(f, sr);

        float target = gate && dip == 0 ? 1.f : 0.f;
        amp += (target - amp) * (dip > 0 ? dipK : gate ? attK : relK);

        ampMul += (ampTo - ampMul) * attK;   // en 2 ms : pas de clic sur une note liée

        float fc = cut * std::exp2(envMod * fenv + accAmt * accEnv * 2.5f);
        fenv *= fenvK;
        accEnv *= accK;

        float y = filter.process(o, fc, res, sr) * (1.f + res * 0.15f);
        hpState += (y - hpState) * hpK;   // retire le continu
        y -= hpState;
        out[i] += softclip(y * 1.5f) * amp * ampMul * 0.55f;
    }
}

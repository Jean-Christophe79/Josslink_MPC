// Les quatre instruments de MPCSeq : batterie, percussions, basse acide, synthé.
#pragma once
#include <string>
#include <vector>
#include "dsp.h"
#include "sample.h"

struct Param {
    std::string name;
    float value = 0.5f;                  // 0..1, ou index pour un choix
    std::vector<std::string> choices;    // vide = curseur continu
    bool isChoice() const { return !choices.empty(); }
    int index() const { return (int)(value + 0.5f); }
};

class Instrument {
public:
    virtual ~Instrument() {}
    virtual void setSampleRate(float s) { sr = s; }
    virtual void noteOn(int pitch, float vel, bool accent, bool slide) = 0;
    virtual void noteOff(int pitch) { (void)pitch; }
    virtual void allOff() {}
    // Ajoute n échantillons mono dans out.
    virtual void render(float* out, int n) = 0;
    // Rendu stéréo ; L et R arrivent à zéro. Par défaut : le rendu mono dans les deux canaux.
    virtual void renderStereo(float* L, float* R, int n) {
        render(L, n);
        for (int i = 0; i < n; i++) R[i] += L[i];
    }
    // Nom d'un son (instruments à pads) ou nullptr (instruments mélodiques).
    virtual const char* soundName(int i) const { (void)i; return nullptr; }
    bool isKit() const { return soundName(0) != nullptr; }

    std::vector<Param> params;
    float p(int i) const { return params[i].value; }
    // Réglages montrés (certains n'ont de sens que pour un son), texte de la valeur ("" = pourcentage),
    // groupes (onglets de l'écran Réglages et pages des potards ; vide = tout ensemble),
    // et réaction à un changement fait à la main (préréglage).
    virtual bool paramVisible(int i) const { (void)i; return true; }
    virtual std::string valueText(int i) const { (void)i; return ""; }
    virtual std::string paramLabel(int i) const { return params[i].name; }
    struct Group { const char* name; std::vector<int> params; };   // -1 = volume de la piste
    virtual std::vector<Group> paramGroups() const { return {}; }
    virtual void paramChanged(int i) { (void)i; }

protected:
    float sr = 48000.f;
};

// ---------- Kits (batterie et percussions) ----------

enum SoundType {
    // Batterie
    S_KICK, S_SNARE, S_HH_CLOSED, S_HH_OPEN, S_CLAP, S_RIM, S_TOM_LO, S_TOM_MID, S_TOM_HI,
    S_CRASH, S_RIDE, S_COWBELL, S_CLAVES, S_KICK_LONG, S_SNARE2, S_TAMBOURINE,
    // Percussions
    S_BONGO_HI, S_BONGO_LO, S_CONGA_MUTE, S_CONGA_OPEN, S_CONGA_LO, S_TIMBALE_HI, S_TIMBALE_LO,
    S_AGOGO_HI, S_AGOGO_LO, S_CABASA, S_MARACAS, S_WHISTLE_SHORT, S_WHISTLE_LONG, S_QUIJADA,
    S_CHIME, S_TRIANGLE,
};

struct PercVoice {
    SoundType type = S_KICK;
    bool active = false;
    float t = 0.f, vel = 1.f, tune = 1.f, decay = 1.f;
    float ph[6] = {0, 0, 0, 0, 0, 0};
    float e1 = 0.f, e2 = 0.f, c1 = 0.f, c2 = 0.f;  // enveloppes et leurs coefficients
    float spark = 0.f, nextSpark = 0.f, maxT = 1.f;
    dsp::SVF f1, f2;
    dsp::Rng rng;
    // Réglages propres au son (0..1, 0,5 = son d'origine), fixés avant trigger().
    float attack = 0.5f, tone = 0.5f, sweep = 0.5f, speed = 0.5f, snappy = 0.5f;
    float trEnv = 0.f, trCoef = 0.f, lp = 0.f, lpCoef = 0.f;
    void trigger(float velocity, float tuneMul, float decayMul, float sr);
    float process(float sr);   // son + attaque et brillance
private:
    float raw(float sr);       // le son brut
};

class DrumKit : public Instrument {
public:
    // percussion = false : batterie, true : percussions latines.
    explicit DrumKit(bool percussion);
    void noteOn(int pitch, float vel, bool accent, bool slide) override;
    void allOff() override;
    void render(float* out, int n) override;
    void renderStereo(float* L, float* R, int n) override;
    const char* soundName(int i) const override;
    std::string paramLabel(int i) const override { return i == 0 ? "Saturation du kit" : params[i].name; }
    // 64 sons en 4 banques de 16 (A, B, C, D : boutons Pad Bank). La banque A a les sons d'origine
    // (synthétisés) ; B, C et D ne jouent que des samples.
    static constexpr int PADS = 64, BANK = 16;
    static const char* standardName(int pad);   // instrument General MIDI attendu sur ce pad (banques A et B)
    float flash[PADS] = {0};  // pour allumer les pads quand un son joue
    // Niveau de chaque son en dB, de -20 à +6 (0 = niveau d'origine), comme dans JossLink.
    static constexpr int LEVEL_MIN_DB = -20, LEVEL_MAX_DB = 6;
    static constexpr float VEL_DB_STEP = 0.179f;   // dB par cran de vélocité (comme Ableton)
    int levelDb[PADS] = {0};
    static constexpr float SAMPLE_GAIN = 0.7f;     // un sample joue un peu plus bas que son fichier

    // Réglages de chaque son, sur les potentiomètres : Accord, Attaque, Longueur, puis un ou deux
    // propres au son (Descente et Vitesse pour le kick, Timbre pour la caisse claire, Brillance…).
    static constexpr int SOUND_PARAMS = 5;
    float soundParam[PADS][SOUND_PARAMS];
    float soundSat[PADS] = {0};   // saturation propre à chaque son (0 = aucune), en plus de celle du kit
    int soundParamCount(int i) const;
    const char* soundParamName(int i, int k) const;

    // Un sample posé sur un pad remplace le son synthétisé (nullptr = son d'origine).
    // À appeler sous le verrou du moteur.
    void setSample(int pad, SamplePtr s) { if (pad >= 0 && pad < PADS) samples[pad] = std::move(s); }
    SamplePtr sample(int pad) const { return pad >= 0 && pad < PADS ? samples[pad] : nullptr; }
    bool bankUsed(int bank) const { for (int i = bank * BANK; i < (bank + 1) * BANK; i++) if (samples[i] || (i >= BANK && origin[i] >= 0)) return true; return false; }
    // Son d'origine (synthétisé) de chaque pad : 0 à 15, -1 = aucun. Au départ la banque A a les 16 dans l'ordre ;
    // dans la batterie d'un groupe (group.h) un son d'origine peut être posé sur n'importe quel pad.
    void setOrigin(int pad, int sound);
    int originOf(int pad) const { return pad >= 0 && pad < PADS ? origin[pad] : -1; }
    bool empty(int pad) const { return !sample(pad) && originOf(pad) < 0; }
    static const char* originName(int sound);
private:
public:
    // Samples polyphoniques : un son relancé laisse sonner les coups d'avant (jusqu'à SMP_POLY à la fois) ;
    // au-delà, le plus ancien s'éteint en douceur. Le charley fermé coupe toujours l'ouvert.
    static constexpr int SMP_POLY = 4, SMP_SLOTS = 6;
private:
    struct SmpVoice { SamplePtr s; double pos = 0.0, rate = 1.0; float gain = 0.f, t = 0.f, fadeIn = 0.f, decay = 0.f, fade = 1.f;
                      bool active = false, fading = false; uint32_t age = 0; };
    bool perc;
    PercVoice voices[PADS];
    int origin[PADS];
    SamplePtr samples[PADS];
    SmpVoice smp[PADS][SMP_SLOTS];
    uint32_t smpAge = 0;
    // Un son synthétisé relancé (ou un charley ouvert coupé) ne s'arrête pas net : l'ancienne voix s'éteint
    // en quelques millisecondes à côté de la nouvelle. Sinon : un clic à chaque coup rapproché.
    PercVoice tails[PADS];
    float tailGain[PADS] = {0};
    void fadeOut(int i, bool samplesToo = true);
    void renderSample(SmpVoice& v, float own, float* L, float* R, int n);
};

// ---------- Basse acide (monophonique, accent et slide) ----------

class AcidBass : public Instrument {
public:
    AcidBass();
    void noteOn(int pitch, float vel, bool accent, bool slide) override;
    void noteOff(int pitch) override;
    void allOff() override;
    void render(float* out, int n) override;
    // Jeu legato au clavier : glisse vers la note sans redéclencher l'enveloppe.
    void glideTo(int pitch) { pitchTarget = (float)pitch; note = pitch; gate = true; }
    std::string valueText(int i) const override;
    static constexpr int SLIDE = 6;
    static constexpr float SLIDE_DEFAULT = 0.72f;   // ≈ 275 ms : le glissé d'origine
    static float slideSeconds(float v);
private:
    dsp::Osc osc;
    dsp::Ladder3 filter;
    float pitchNow = 45.f, pitchTarget = 45.f;
    int note = -1;
    bool gate = false, slideNext = false, accentNow = false, porta = false;
    float amp = 0.f, fenv = 0.f, accEnv = 0.f, hpState = 0.f, ampMul = 1.f;
    int dip = 0;   // échantillons restants avant la nouvelle attaque (notes qui se touchent)
};

// ---------- Synthé polyphonique à 4 sons ----------

// Son « Analog » du Synthé : 2 oscillateurs, filtre, 2 enveloppes, LFO, effets (analog.cpp).
// Ses réglages sont ceux du Synthé (index 1 à 30), lus à travers P().
class Analog2 {
public:
    static constexpr int POLY = 6, NPRESETS = 16;
    static const char* const PRESETS[NPRESETS];
    explicit Analog2(const std::vector<Param>& params) : params(params) {}
    void setSampleRate(float s);
    void noteOn(int note, float vel);
    void noteOff(int note);
    void allOff();
    void renderStereo(float* L, float* R, int n);
    static void applyPreset(int k, std::vector<Param>& params, int first = 0);
    static std::string valueText(int i, float v);
private:
    struct Voice {
        bool on = false, held = false; int note = 0; unsigned age = 0;
        float vel = 1.f, freq = 440.f, detune = 1.f, glide = 0.f;
        float p1 = 0.f, p2 = 0.f, sp[6] = {0, 0, 0, 0, 0, 0};
        dsp::SVF f[2];
        dsp::ADSR env, fenv;
    };
    const std::vector<Param>& params;
    float P(int i) const { return i < (int)params.size() ? params[i].value : 0.f; }
    int mode() const;
    Voice* freeVoice(int note);
    void start(Voice& v, int note, float vel, float detuneSemis, bool legato);
    Voice voices[POLY];
    std::vector<int> held;          // mono / unisson : touches tenues (dernière = jouée)
    unsigned counter = 0;
    float sr = 48000.f, lastFreq = 0.f, lfoPh = 0.f, lfoRnd = 0.f;
    dsp::Rng rng;
    int tail = 0;
    std::vector<float> mixBuf, chorus, echoL, echoR;
    int chW = 0, eW = 0; float chPh = 0.f;
};

class PolySynth : public Instrument {
public:
    PolySynth();
    void setSampleRate(float s) override;
    void noteOn(int pitch, float vel, bool accent, bool slide) override;
    void noteOff(int pitch) override;
    void allOff() override;
    void render(float* out, int n) override;
    void renderStereo(float* L, float* R, int n) override;
    // Sample joué sur tout le clavier par le son « Sample » (do3 = hauteur d'origine).
    SamplePtr sample;   // à changer sous le verrou du moteur
    static constexpr int SND_SAMPLE = 4, PRESET = 31;
    bool paramVisible(int i) const override;
    std::string paramLabel(int i) const override;
    std::string valueText(int i) const override;
    std::vector<Group> paramGroups() const override;
    void paramChanged(int i) override;
private:
    struct Voice {
        int note = -1; bool held = false; unsigned age = 0;
        float freq = 440.f, vel = 1.f, t = 0.f;
        dsp::Osc o1, o2, o3;
        float fm1 = 0.f, fm2 = 0.f;    // phases FM
        float org[5] = {0, 0, 0, 0, 0};
        dsp::SVF filter, filterR;
        dsp::ADSR env, fenv;
        SamplePtr s; double spos = 0.0, srate = 1.0;
        std::vector<float> ks; int ksPos = 0, ksLen = 1; float ksLast = 0.f;
    };
    Voice voices[8];
    unsigned counter = 0;
    float lfo = 0.f;
    dsp::Rng rng;
    Analog2 analog{params};
};

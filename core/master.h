// Traitements repris de JossLink (MasterBus.java), en deux usages :
//  - Drum Buss, sur la piste Drums seule (réglé avec le morceau) :
//    Drive (saturation) → Transients → Boom (résonance grave) → Damping (filtre des aigus) → Dry/Wet → Sortie ;
//  - piste master, sur toute la sortie (un réglage pour tous les morceaux) :
//    Compresseur (activable) → EQ 3 bandes → Dry/Wet → Sortie.
// Les notes envoyées en MIDI à d'autres appareils ne passent pas par ici.
#pragma once
#include <atomic>
#include <string>
#include <vector>
#include "instruments.h"

class MasterBus {
public:
    enum { ON, DRIVE, TRANS, COMP, COMP_AMT, BOOM, BOOM_FREQ, BOOM_DECAY, DAMP, LOW, MID, HIGH, MIX, OUT, COUNT };
    explicit MasterBus(bool drumBus = false);
    const bool drumBus;
    std::vector<Param> params;          // valeurs 0..1 (choix : index), lues par le fil audio sous le verrou du moteur
    void setSampleRate(float s);
    void reset();                        // réglages neutres (piste coupée)
    void process(float* lr, int frames) { process(lr, lr + 1, frames, 2); }   // stéréo entrelacé, sur place
    void process(float* L, float* R, int frames, int stride);
    bool isDefault() const;
    std::atomic<float> gainReductionDb{0.f};
    static std::string valueText(int i, float v);
    struct Group { const char* name; std::vector<int> params; };
    std::vector<Group> groups() const;
    std::string text() const;            // pour master.cfg : « nom valeur » par ligne
    void load(const std::string& text);
private:
    struct Biquad {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double x1[2] = {0, 0}, x2[2] = {0, 0}, y1[2] = {0, 0}, y2[2] = {0, 0};
        float run(int ch, float x);
        void set(double nb0, double nb1, double nb2, double a0, double na1, double na2);
        void flat() { set(1, 0, 0, 1, 0, 0); }
        void lowShelf(double sr, double f, double db);
        void highShelf(double sr, double f, double db);
        void peak(double sr, double f, double q, double db);
        void lowPass(double sr, double f, double q);
        void bandPass(double sr, double f, double q);
    };
    float sr = 48000.f;
    Biquad lo, mi, hi, damp, boomF;
    std::vector<float> applied;          // réglages pour lesquels les filtres sont calculés
    float envFast = 0, envSlow = 0, compEnv = 0;
    std::vector<float> dlyL, dlyR;
    int dPos = 0;
    float fastA = 0, fastR = 0, slowA = 0, slowR = 0, cAtt = 0, cRel = 0;
    float coef(double sec) const;
    void update();
    float P(int i) const { return params[i].value; }
};

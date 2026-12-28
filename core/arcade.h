// « Josskanoïd » : casse-briques caché dans MENU → Système. Tout est fabriqué ici, sans fichier : le jeu, les
// bruitages de l'espace et la musique (basse acide et batterie tirées au hasard). Ne touche jamais au morceau.
#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include "canvas.h"
#include "engine.h"

// Musique et bruitages. render() est appelé par le fil audio, le reste sous le verrou du moteur.
class ArcadeSound : public Engine::Extra {
public:
    enum Fx { PEW, HIT, WALL, PADDLE, BOOM, BONUS, UFO, LEVEL, LOSE, OVER, FX_COUNT };
    enum Drum { KICK, SNARE, HAT, CLANG, PISTON, GABBER, DRUM_COUNT };   // batterie : peu de coups, très secs
    enum Say { SOFT, OH, YES, LOST, BRAVO, COME, BACK, CHOIR, SAY_COUNT };   // voix (arcade_voice.cpp)
    ArcadeSound(float sr, uint32_t seed);
    static constexpr float VOICE_SR = 16000.f;
    void say(Say s, float gain = 1.f, float pan = 0.f);
    void render(float* lr, int n, float sr) override;
    void fx(Fx f, float gain = 1.f, float pan = 0.f, float semis = 0.f);
    void stopFx(Fx f);
    void newTune(int level);          // autre gamme, autre ligne de basse, autre batterie
    void setRunning(bool on);         // pause : la musique s'arrête, les bruitages finissent
    int scaleNote(int degree) const;  // en demi-tons : les briques sonnent dans la gamme de la basse
    std::atomic<float> cutoff{0.42f}, reso{0.62f}, decay{0.34f};   // Q-Links 2 à 4
    std::atomic<float> bpm{92.f}, beat{0.f};                      // beat : 1 sur le temps, puis redescend
    std::atomic<int> step{0};
    struct Step { bool on = false, accent = false, slide = false; int pitch = 31, len = 1; };
    Step line[16];
    std::atomic<bool> hard{false};    // hardcore à 200 BPM ; sinon lo-fi sombre et lent
    int style = -1;                   // essais : 0 lo-fi, 1 hardcore, -1 au hasard
    float bassGain = 0.34f, drumGain = 0.74f;
private:
    void newLine();
    void makeVoices();
    int note();
    void newDrums();
    void hardLine();
    void hardDrums();
    void doStep();
    dsp::Rng rng;
    float rnd() { return rng.next() * 0.5f + 0.5f; }
    int pick(int n) { int k = (int)(rnd() * n); return k < n ? k : n - 1; }
    AcidBass bass;
    uint8_t pat[DRUM_COUNT][16] = {};
    std::vector<float> drumBuf[DRUM_COUNT];
    struct Hit { size_t pos = 0; float gain = 0.f; } hits[DRUM_COUNT];   // une voix par son
    float subPh = 0.f, subHz = 49.f, subAmp = 0.f, fatLp = 0.f;           // le grave sous la basse
    float hold = 0.f, holdPh = 0.f, lo1 = 0.f, lo2 = 0.f, crack = 0.f;     // couleur lo-fi : vieil échantillonneur et vinyle
    std::vector<std::vector<float>> says[SAY_COUNT];
    int lastSay[SAY_COUNT] = {};
    struct Talk { const std::vector<float>* s = nullptr; double pos = 0.0; float l = 0.f, r = 0.f; } talk[3];
    int nextTalk = 0; float talkDuck = 0.f;
    int tunes = 0, root = 33, scale = 0, bar = 0, pos = 0;
    bool running = true;
    double countdown = 0.0, stepGate = 0.0; int gateLeft = -1, last = -1;
    float lfo = 0.f, duck = 0.f;
    std::vector<float> fxBuf[FX_COUNT], bufB, bufD;
    struct Voice { int f = -1; double pos = 0.0; float rate = 1.f, l = 0.f, r = 0.f; } voices[10];
    int nextVoice = 0;
};

class Arcade {
public:
    Arcade(Engine& eng, int best, uint32_t seed);
    void update(float dt, bool hold);   // hold : une fenêtre est par-dessus
    void draw(Canvas& cv);
    void touch(int x, int y);
    // La raquette ne bouge qu'avec les boutons : potard 1, molette, − / + (tenus). Les pads tirent, avec le bonus LASER.
    void pad(int p, bool down);
    void wheel(int d);
    void push() { launch(); }
    void hold(int dir, bool down);      // − / + : dir -1 ou 1
    void knob(int k, int d);            // k 0 : la raquette ; 1 à 3 : filtre, résonance, déclin
    void togglePause();
    uint32_t padColor(int p) const;
    bool quit = false;
    int best = 0;
    std::shared_ptr<ArcadeSound> sound;
    enum State { READY, PLAY, OVER } state = READY;
    bool paused = false;
    int score = 0, lives = 3, level = 1;
private:
    struct Ball { float x, y, vx, vy; bool stuck; };
    struct Brick { int hp = 0; uint32_t col = 0; float flash = 0.f; int letter = -1; };   // letter : brique magique (J, O, S, S)
    struct Bonus { float x, y; int kind; };
    struct Spark { float x, y, vx, vy, life; uint32_t col; };
    struct Shot { float x, y; };
    static constexpr int COLS = 12, ROWS = 8;
    Engine& eng;
    dsp::Rng rng;
    float rnd() { return rng.next() * 0.5f + 0.5f; }
    Brick bricks[ROWS][COLS];
    std::vector<Ball> balls;
    std::vector<Bonus> bonus;
    std::vector<Spark> sparks;
    std::vector<Shot> shots;
    struct Star { float x, y, z; };
    std::vector<Star> stars;
    float px = 480.f, tx = 480.f, wide = 0.f, laser = 0.f, slow = 0.f, t = 0.f, shake = 0.f, shotWait = 0.f, dry = 0.f, joss = 0.f;
    bool letters[4] = {};               // celles déjà cassées ; les quatre : mode JOSS
    float ufoX = 0.f, ufoWait = 14.f; int ufoDir = 0;
    std::string msg; float msgT = 0.f;
    int holdDir = 0; bool padHeld[16] = {};
    float half() const { return wide > 0.f ? 105.f : 66.f; }
    float speed() const;
    bool launch();                      // reprendre, rejouer ou lancer la balle ; faux s'il n'y avait rien à faire
    void fire();
    void restart();
    void loadLevel();
    void newBall();
    bool hitBrick(float x, float y, float r);
    void breakBrick(int r, int c);
    void burst(float x, float y, uint32_t col, int n);
    void fx(ArcadeSound::Fx f, float x = 480.f, float gain = 1.f, float semis = 0.f);
    void talk(ArcadeSound::Say s, float x = 480.f, float gain = 1.f);
    void tune();
    void say(const std::string& s) { msg = s; msgT = 1.6f; }
    void step(float dt);
};

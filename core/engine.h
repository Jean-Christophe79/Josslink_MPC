// Moteur : transport, lancement des clips (quantifié à la mesure), lecture des notes, mixage.
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include "song.h"
#include "sample.h"
#include "master.h"

class Engine {
public:
    static constexpr int NONE = -2;   // rien en attente
    static constexpr int STOP = -1;   // arrêt en attente

    Engine();
    void setSampleRate(float sr);
    float sampleRate() const { return sr; }

    Song song;
    // Verrou partagé avec l'interface : toute modification du morceau se fait sous ce verrou.
    std::recursive_mutex mtx;

    // Transport
    void play();
    void stop();               // deuxième appel à l'arrêt : vide les clips en lecture
    void pause();              // arrêt sur place : resume() reprend au même endroit
    void resume();             // reprend après pause() ; sinon comme play()
    bool isPaused() const { return paused_; }
    void forgetPause() { paused_ = false; }   // le prochain play() repart du début
    bool isPlaying() const { return playing_; }
    int64_t currentTick() const { int64_t t = tick_; return t > 0 ? t - 1 : 0; }

    // Clips et scènes (lancés à la mesure suivante pendant la lecture)
    void launchClip(int track, int scene);
    void stopClip(int track);
    void launchScene(int scene);
    void stopAll();
    // Enchaînement des scènes (Song::sceneRepeat) : la scène lancée, et sa répétition en cours (1, 2…).
    int chainScene() const { return chain_; }            // -1 : aucune (clips lancés un par un, arrangement)
    int chainQueued() const { return chainQ_; }
    int chainLoop() const;
    std::atomic<bool> holdChain{false};                  // enregistrement : la scène reste en boucle
    std::atomic<bool> chainStopped{false};               // l'enchaînement vient d'arrêter la lecture (Stop)
    void cancelChain() { chain_ = -1; chainQ_ = -1; }

    // Mode morceau : joue l'arrangement depuis le bloc n° from, puis s'arrête (songFinished passe à vrai).
    void playSong(int from = 0);
    bool songMode() const { return songMode_; }
    int songEntry() const { return songEntry_; }
    int64_t songTick() const;            // position dans tout l'arrangement (ticks), -1 hors mode morceau
    static int64_t entryStart(const Song& s, int entry);   // début du bloc n° entry
    std::atomic<bool> songFinished{false};
    int playingClip(int track) const { return ts[track].playing; }
    int queuedClip(int track) const { return ts[track].queued; }
    int clipPos(int track) const;   // position dans le clip en lecture, ou -1

    // Jeu en direct depuis les pads
    void liveNoteOn(int track, int pitch, int vel);
    void liveNoteOff(int track, int pitch);
    void liveGlide(int track, int pitch);   // basse : legato vers une note (sinon simple note)
    void liveAllOff(int track);

    // ---- Sortie MIDI : chaque piste peut envoyer ses notes à un appareil (port = index de la plate-forme).
    struct MidiOut { int16_t port = 0; uint8_t len = 3; uint8_t b[3] = {0, 0, 0}; uint16_t delayMs = 0; };
    // port < 0 : pas de sortie ; channel 0..15 ; internal : le son interne joue aussi.
    void setRoute(int track, int port, int channel, bool internal);
    int routePort(int track) const { return outPort[track]; }
    bool popMidiOut(MidiOut& e);           // pour le fil d'envoi de la plate-forme (un seul lecteur)
    static int kitNote(bool perc, int sound);   // note MIDI d'un son de batterie (General MIDI)
    // Vide la file et envoie (le relâchement différé des frappes compris). À appeler souvent (~1 ms)
    // depuis un seul fil de la plate-forme ; send(port, octets, longueur).
    template <class Send> void pumpMidiOut(double nowMs, Send send) {
        MidiOut e;
        while (popMidiOut(e)) {
            if (e.delayMs) { delayed.push_back({nowMs + e.delayMs, e}); continue; }
            send(e.port, e.b, e.len);
        }
        for (size_t i = 0; i < delayed.size();) {
            if (delayed[i].first <= nowMs) {
                send(delayed[i].second.port, delayed[i].second.b, delayed[i].second.len);
                delayed[i] = delayed.back(); delayed.pop_back();
            } else i++;
        }
    }

    // Son ajouté à la sortie générale, à part du morceau et de ses effets (le jeu). À changer sous mtx.
    struct Extra { virtual ~Extra() {} virtual void render(float* lr, int frames, float sr) = 0; };
    std::shared_ptr<Extra> extra;

    MasterBus master;                      // piste master (effets sur toute la sortie interne)
    bool metronome = false;
    float level[NTRACKS] = {0, 0, 0, 0};   // crête par piste, pour les vumètres

    // Sorties audio de la MPC : chaque piste va au master (0) ou à une sortie séparée,
    // en stéréo (1 = sorties 3-4, 2 = 5-6) ou en mono (3..6 = sortie 3..6). Sortie séparée :
    // la piste ne passe plus par le master (ni ses effets). Réglage de l'appareil, pas du morceau.
    enum { OUT_MASTER = 0, OUT_34, OUT_56, OUT_3, OUT_4, OUT_5, OUT_6, OUT_COUNT };
    static const char* outName(int o);
    std::atomic<int> trackOut[NTRACKS] = {{0}, {0}, {0}, {0}};
    std::atomic<int> audioOut{0};   // la piste audio des morceaux JossLink

    // Rendu audio stéréo entrelacé. aux (facultatif) : sorties 3 à 6, 4 canaux entrelacés ;
    // sans aux, tout va au master.
    void render(float* lr, int frames, float* aux = nullptr);

    // Entrée audio (appelé par le fil d'entrée de la plate-forme) et sampler.
    Recorder recorder;
    void feedInput(const float* lr, int frames, float inputRate) { recorder.feed(lr, frames, inputRate); }
    // Écoute d'un sample (ou d'une partie) depuis l'écran Sampler.
    void preview(SamplePtr s, size_t start, size_t end);
    void stopPreview();
    bool previewing() const { return prevActive; }
    double previewPos() const { return prevPos; }
    // Batterie à part, pendant la création d'un DrumSet : elle s'ajoute au son, le morceau n'est pas touché.
    // À changer sous le verrou ; nulle le reste du temps.
    std::unique_ptr<DrumKit> setKit;

private:
    struct Active { int pitch; int64_t off; };
    struct TrackState {
        std::atomic<int> playing{-1};
        std::atomic<int> queued{NONE};
        int64_t start = 0;
        std::vector<Active> active;
        bool slide = false;     // basse : la dernière note jouée par le clip glisse vers la suivante
    };
    TrackState ts[NTRACKS];
    std::atomic<bool> songMode_{false};
    std::atomic<int> songEntry_{-1};
    int64_t songNext = 0, songOffset = 0, entryTick0 = 0;
    void songStep(int64_t t);
    std::atomic<int> chain_{-1}, chainQ_{-1};
    std::atomic<int64_t> chainStart_{0};
    void chainStep(int64_t t);
    void toScene(int sc, int64_t t);   // toutes les pistes passent à cette scène, tout de suite
    std::atomic<bool> playing_{false};
    std::atomic<bool> paused_{false};
    std::atomic<int64_t> tick_{0};
    double tickFrac = 0.0;
    float sr = 48000.f;
    std::vector<float> bufL, bufR;
    SamplePtr prevSample;
    std::atomic<bool> prevActive{false};
    std::atomic<double> prevPos{0.0};
    size_t prevEnd = 0;
    // Piste audio en lecture (mode morceau) : position de chaque son, et s'il a déjà été joué.
    struct BackVoice { bool on = false, done = false; double pos = 0.0; };
    std::vector<BackVoice> back;
    void startBacking(int64_t songT);
public:
    // Piste audio changée en cours de lecture (son déplacé) : chaque son repart du bon endroit.
    void resyncBacking() { back.clear(); }
private:
    void mixBacking(float* lr, float* aux, int n);
    float metroEnv = 0.f, metroPhase = 0.f, metroFreq = 1500.f;

    void processTick(int64_t t);
    // Toutes les notes passent par là : son interne et / ou sortie MIDI.
    void trigOn(int track, int pitch, float vel, bool accent, bool slide, bool glide = false);
    void trigOff(int track, int pitch);
    void trigAllOff(int track);
    void pushOut(int track, uint8_t status, uint8_t d1, uint8_t d2, uint16_t delayMs = 0);
    std::atomic<int> outPort[NTRACKS] = {{-1}, {-1}, {-1}, {-1}};
    std::atomic<int> outChannel[NTRACKS] = {{0}, {0}, {0}, {0}};
    std::atomic<bool> internalOn[NTRACKS] = {{true}, {true}, {true}, {true}};
    int lastOutNote[NTRACKS] = {-1, -1, -1, -1};   // basse : note MIDI tenue (legato)
    static constexpr int RING = 2048;
    MidiOut ring[RING];
    std::atomic<int> ringHead{0}, ringTail{0};
    std::vector<std::pair<double, MidiOut>> delayed;   // côté fil d'envoi seulement
    void renderChunk(float* lr, int n, float* aux);
};

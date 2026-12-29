// Samples : données audio, fichiers WAV et enregistreur depuis l'entrée audio.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct Sample {
    std::string name;            // nom affiché (= nom du fichier sans .wav)
    std::string path;            // fichier WAV associé (vide si pas encore enregistré)
    float sr = 48000.f;          // fréquence d'échantillonnage d'origine
    std::vector<float> L, R;     // toujours stéréo (un mono est dupliqué)
    size_t frames() const { return L.size(); }
    float seconds() const { return sr > 0 ? frames() / sr : 0.f; }
};
using SamplePtr = std::shared_ptr<Sample>;

// Fichiers WAV : lecture PCM 8/16/24/32 bits et flottant 32 bits, mono ou stéréo ;
// écriture en PCM 24 bits stéréo.
SamplePtr loadWav(const std::string& path);
SamplePtr parseWav(const uint8_t* data, size_t size);   // le même, déjà en mémoire
// FLAC (fichiers préparés pour JossLink), et l'un ou l'autre selon l'extension.
SamplePtr loadFlac(const std::string& path);
SamplePtr loadAudioFile(const std::string& path);   // un sample déplacé est retrouvé à sa nouvelle place
// Samples déplacés ou renommés : les morceaux gardent l'ancien chemin, ce carnet (<Samples>/.deplaces) donne le nouveau.
void loadSampleMoves(const std::string& samplesDir);
std::string movedSample(const std::string& path);       // sa place actuelle (path s'il n'a pas bougé)
bool moveSampleFile(const std::string& from, const std::string& to);   // carnet d'abord, puis fichier ; faux : rien n'a changé
// Nom montré d'un fichier audio : sans dossier ni extension. Les anciens envois d'AblejossLink mettaient le nom du
// morceau devant (JossLink/Sons/« 03_Utopie - Kick.flac ») : c'est « Kick ».
std::string soundTitle(const std::string& path);
// Son d'un DrumSet envoyé par AblejossLink, « MonSet - PAD05_Clap.flac » : son pad (0..31, -1 si ce n'en est pas un),
// le nom du set et celui du son. À garder d'accord avec DrumSet.java.
int drumSetPad(const std::string& path, std::string* set = nullptr, std::string* title = nullptr);
void setSongTitles(const std::vector<std::string>& titles);   // titres des morceaux JossLink, pour les reconnaître
bool isSongSound(const std::string& path);                    // son de piste audio : « 03_Utopie », « 03_Utopie (2) »
bool saveWav(const Sample& s, const std::string& path);

// Opérations d'édition (renvoient un nouveau sample, l'original n'est pas touché).
SamplePtr cropSample(const Sample& s, size_t start, size_t end);
// Garde [start, end[ avec un fondu d'entrée et de sortie (en échantillons). Un bord coupé dans le son a toujours au
// moins 2 ms de fondu (pas de clic) ; un bord d'origine n'est pas touché si son fondu est à 0.
SamplePtr trimSample(const Sample& s, size_t start, size_t end, size_t fadeIn, size_t fadeOut);
// Change la durée (ratio 2 = deux fois plus long) sans changer la hauteur. L'attaque du début reste intacte.
SamplePtr stretchSample(const Sample& s, double ratio);
SamplePtr normalizeSample(const Sample& s);
SamplePtr reverseSample(const Sample& s);

// Enregistreur. feed() est appelé par le fil audio d'entrée ; le reste par l'interface.
class Recorder {
public:
    enum State { IDLE, ARMED, RECORDING };
    static constexpr float MAX_SECONDS = 120.f;

    void feed(const float* lr, int frames, float inputRate);

    void arm();      // attend que le signal dépasse le seuil
    void start();    // enregistre tout de suite
    SamplePtr stop();  // termine et renvoie le sample (nullptr si rien)
    void cancel();

    State state() const { return state_; }
    float seconds() const { return rate_ > 0 ? (float)recFrames_ / rate_ : 0.f; }
    float inputRate() const { return rate_; }
    bool hasInput() const { return rate_ > 0; }

    // Réglages (lus par le fil d'entrée)
    std::atomic<float> thresholdDb{-30.f};   // seuil de déclenchement
    std::atomic<float> gainDb{0.f};          // gain numérique d'entrée
    std::atomic<int> channelMode{0};         // 0 stéréo, 1 gauche seule, 2 droite seule
    std::atomic<bool> monitor{false};        // écoute de l'entrée dans la sortie

    // Crêtes depuis la dernière lecture (l'interface les remet à zéro).
    std::atomic<float> peakL{0.f}, peakR{0.f};

    // Écoute : le fil de sortie lit ici (rééchantillonné à outRate), et ajoute à lr.
    void mixMonitor(float* lr, int frames, float outRate);

private:
    std::mutex m;
    std::atomic<State> state_{IDLE};
    float rate_ = 0.f;
    std::vector<float> recL, recR;
    size_t recFrames_ = 0;
    // Pré-enregistrement : les ~20 ms avant le dépassement du seuil.
    std::vector<float> preL, preR;
    size_t prePos = 0, preFill = 0;
    // File d'écoute (un écrivain, un lecteur).
    static constexpr size_t MON = 1 << 15;
    std::vector<float> mon = std::vector<float>(MON * 2, 0.f);
    std::atomic<size_t> monW{0}, monR{0};
    double monFrac = 0.0;
    void append(float l, float r);
};

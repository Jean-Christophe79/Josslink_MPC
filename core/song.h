// Modèle du morceau : 4 pistes fixes, chacune avec une rangée de clips (une par scène).
#pragma once
#include <cstdint>
#include <memory>
#include <map>
#include <string>
#include <vector>
#include "instruments.h"
#include "master.h"
#include "sample.h"
#include "midi.h"

constexpr int PPQ = 96;              // ticks par noire
constexpr int STEP = PPQ / 4;        // une double croche
constexpr int BAR = PPQ * 4;         // une mesure en 4/4 (signature par défaut ; sinon Song::barTicks())
constexpr int NTRACKS = 4;
constexpr int JOSS_PADS = 64;       // pads d'une batterie (4 banques de 16), comme DrumKit::PADS
constexpr int NSCENES = 6;          // scènes d'un nouveau morceau (et rangées visibles en Session)
constexpr int MAX_SCENES = 32;      // un morceau JossLink peut en avoir jusqu'à 32
constexpr int ADD_SCENES = 24;      // scènes qu'on peut ajouter soi-même en Session

enum TrackType { T_DRUMS, T_PERC, T_BASS, T_SYNTH };

struct Note {
    int tick = 0;        // début dans le clip
    int len = STEP;      // durée en ticks
    int pitch = 0;       // n° de son (kits) ou note MIDI
    int vel = 100;       // 1..127
    bool accent = false;
    bool slide = false;
    bool skipOnce = false;  // vient d'être enregistrée en avance : ne pas la rejouer tout de suite
};

struct Clip {
    bool exists = false;
    int len = BAR;
    std::string name;
    std::vector<Note> notes;
    // Grille du clip (ticks par pas) : STEP = doubles croches (binaire), TRIPLET8 = triolets de croches
    // (3 par temps), TRIPLET16 = triolets de doubles (6 par temps). Même en 4/4.
    int grid = STEP;
    // Basse et synthé : demi-tons ajoutés à la lecture. Les notes écrites ne bougent pas ; « Consolide » les réécrit.
    int transpose = 0;
    static constexpr int MAX_TRANSPOSE = 24;
    int heard(const Note& n) const { int p = n.pitch + transpose; return transpose ? (p < 0 ? 0 : p > 127 ? 127 : p) : n.pitch; }
    void consolidate() { for (Note& n : notes) n.pitch = heard(n); transpose = 0; }
};
constexpr int TRIPLET8 = PPQ / 3, TRIPLET16 = PPQ / 6;
constexpr int FINE12 = PPQ / 12;   // 12 pas par temps : binaire et ternaire mélangés (« beat » 12 de JossLink)
inline bool validGrid(int g) { return g == STEP || g == TRIPLET8 || g == TRIPLET16 || g == FINE12; }

// Basse : une seule note à la fois, la suivante coupe celle qui sonne (clip bouclé).
int bassGap(const Clip& c, const Note& n);     // ticks jusqu'à la note suivante ; 0 : aucune autre
int bassLen(const Clip& c, const Note& n);     // durée réellement jouée
// Note posée, déplacée ou allongée : raccourcit ce qu'elle recouvre et s'arrête à la suivante.
// Ne touche à aucune autre note. Renvoie sa nouvelle place dans c.notes.
int bassFit(Clip& c, int idx);

struct Track {
    TrackType type = T_DRUMS;
    std::string name;
    uint32_t color = 0xFFFFFF;
    float volume = 0.8f;
    bool mute = false;
    int viewBase = 36;   // note la plus grave affichée (pistes mélodiques)
    Clip clips[MAX_SCENES];
    std::unique_ptr<Instrument> inst;
    bool isKit() const { return type == T_DRUMS || type == T_PERC; }
};

struct Song {
    float bpm = 120.f;
    int scenes = NSCENES;   // nombre de scènes du morceau (6 par défaut, jusqu'à MAX_SCENES)
    Track tracks[NTRACKS];
    // Arrangement (comme le mode Song de JossLink) : les scènes à jouer, dans l'ordre.
    std::vector<int> arrangement;
    int sceneLength(int scene) const;
    // Enchaînement d'une scène lancée en Session (comme JossLink, « repeat » et « follow ») :
    // 0 = en boucle sans fin ; sinon jouée ce nombre de fois, puis la scène sceneFollow (-1 = Stop).
    static constexpr int FOLLOW_STOP = -1, MAX_REPEAT = 99;
    int sceneRepeat[MAX_SCENES] = {}, sceneFollow[MAX_SCENES];
    void clearFollow() { for (int s = 0; s < MAX_SCENES; s++) { sceneRepeat[s] = 0; sceneFollow[s] = FOLLOW_STOP; } }
    int followOf(int s) const { return s >= 0 && s < scenes && sceneRepeat[s] > 0 && sceneFollow[s] >= 0 && sceneFollow[s] < scenes ? sceneFollow[s] : FOLLOW_STOP; }
    void removeSceneFollow(int s);   // scène supprimée : les autres enchaînements suivent
    bool jossFollow = false;         // enchaînements lus dans le fichier JossLink (sinon : relus une fois)
    MasterBus drumBus{true};   // Drum Buss de la piste Drums (enregistré avec le morceau)
    // Signature rythmique du morceau : sigNum temps de noire (sigDen 4) ou de croche (sigDen 8).
    // Le tempo (BPM) compte toujours des noires.
    int sigNum = 4, sigDen = 4;
    // Morceau JossLink lié (voir joss.h) : chemin du fichier dans <données>/JossLink (vide : aucun),
    // empreinte de la version du fichier que le projet connaît, ligne JossLink de chaque pad Drums (-1 : aucune).
    std::string joss;
    // Piste audio d'un morceau JossLink (la chanson enregistrée, un fond…) : jouée en mode morceau,
    // chaque son à partir de son pas (double croche) depuis le début de l'arrangement.
    struct AudioClip { std::string path; int step = 0; int gainDb = 0; SamplePtr s; };
    std::vector<AudioClip> audio;
    std::string memo;                  // petite note de concert (« en mi, penser au kazoo »), une seule ligne
    std::vector<MidiMap> midiMaps;     // attributions MIDI apprises pour ce projet
    int audioDb = 0;          // niveau de toute la piste audio
    bool audioMute = false;
    uint64_t jossHash = 0;
    bool jossBanks = false;    // pads lus avec les banques B à D (sinon : relu une fois)
    int jossRows = 18;         // lignes JossLink lues à l'import (18 avant les kits de 32) : moins → relu
    int jossRow[JOSS_PADS];        // pad (0..63, banques A à D) → ligne JossLink, -1 : aucune
    // Samples choisis sur la MPC : ils passent avant ceux du fichier JossLink quand il est relu.
    // Clé : la ligne JossLink, ou 100 + pad pour un pad sans ligne. Chemin vide : son d'origine.
    std::map<int, std::string> jossOwn;
    std::string jossSet;       // DrumSet du fichier JossLink (« MonSet - PAD05_Clap ») ; vide : aucun
    int ownKey(int pad) const { return pad >= 0 && pad < JOSS_PADS && jossRow[pad] >= 0 ? jossRow[pad] : 100 + pad; }
    Song() { for (int& r : jossRow) r = -1; clearFollow(); }
    int beatTicks() const { return sigDen == 8 ? PPQ / 2 : PPQ; }
    int barTicks() const { return sigNum * beatTicks(); }
    int stepsPerBar() const { return barTicks() / STEP; }
    // Regroupement des pas pour l'affichage : par noire, ou par noire pointée en 6/8, 9/8, 12/8.
    int groupSteps() const { return sigDen == 8 && sigNum % 3 == 0 && sigNum > 3 ? 6 : 4; }
    // Change la signature ; chaque clip garde son nombre de mesures (les notes au-delà restent, non jouées).
    void setSignature(int num, int den);   // en ticks : le plus long clip de la scène (une mesure si vide)
};

// Crée les 4 pistes et un petit morceau de démonstration.
void makeDemoSong(Song& song);

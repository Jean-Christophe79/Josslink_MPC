// Entrée MIDI : décodage des octets (prises DIN ou USB), réglages du clavier et des footswitchs.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct MidiMsg {
    uint8_t status = 0, d1 = 0, d2 = 0;
    int type() const { return status & 0xF0; }        // 0x80 note off, 0x90 note on, 0xB0 CC, 0xC0 PC…
    int channel() const { return (status & 15) + 1; }  // 1 à 16
};

// Reconstitue les messages à partir d'un flux d'octets (running status, SysEx et temps réel ignorés).
class MidiParser {
public:
    bool push(uint8_t b, MidiMsg& out);
private:
    uint8_t running = 0, data[2] = {0, 0};
    int count = 0, need = 0;
    bool sysex = false;
};

// Attribution apprise (« apprentissage MIDI ») : un CC ou une note d'un appareil → une commande de MPCSeq.
enum LearnTarget { LT_PARAM, LT_MUTE, LT_SCENE, LT_CLIP, LT_BUTTON, LT_BPM, LT_COUNT };
struct MidiMap {
    int kind = 1;              // 1 = CC, 2 = note
    int channel = 1, number = 0;
    int target = LT_PARAM;
    int a = 0, b = 0, c = 0;   // PARAM : piste (-1 master, -2 Drum Buss), index, son ; MUTE : piste ;
                               // SCENE : scène ; CLIP : piste, scène ; BUTTON : bouton (Btn)
    std::string label;         // ce que l'attribution commande, en clair (« Cutoff · Basse »)
    int last = -1;             // dernière valeur reçue (non sauvegardée) : un appui = passage au-dessus de 64
    double lastT = -10.0;      // quand (secondes) : un appareil qui n'envoie que 127 compte un appui à chaque fois
    bool sameTarget(const MidiMap& o) const { return target == o.target && a == o.a && b == o.b && c == o.c; }
    bool sameMsg(const MidiMap& o) const { return kind == o.kind && channel == o.channel && number == o.number; }
};
std::string mapLine(const MidiMap& m);                  // « kind canal numéro cible a b c »
bool parseMap(const std::string& text, MidiMap& m);

// Ce qu'un footswitch déclenche.
enum FootAction {
    FA_NONE, FA_PLAY_STOP, FA_REC, FA_SCENE_NEXT, FA_SCENE_PREV, FA_SCENE_RELAUNCH, FA_STOP_ALL,
    FA_CLIP, FA_TRACK_NEXT, FA_TRACK_PREV, FA_METRO, FA_TAP, FA_SAMPLER_REC,
    FA_START, FA_STOP, FA_SCENE_N,   // Start (reprend), Stop (sur place, 2e : début), lancer la scène n° scene
    FA_COUNT
};
const char* footActionName(int a);

// Où le son d'une piste est joué.
enum SoundOut { SOUND_INTERNAL, SOUND_MIDI, SOUND_BOTH, SOUND_COUNT };
const char* soundOutName(int s);

// Entrée et sortie MIDI d'une piste, comme les instruments de JossLink.
struct MidiRoute {
    std::string in;          // "" = aucune, "*" = toutes les entrées, sinon le nom de l'appareil
    int inChannel = 0;       // 0 = tous les canaux, sinon 1 à 16
    std::string out;         // "" = aucune, sinon le nom de l'appareil
    int outChannel = 1;      // 1 à 16
    int sound = SOUND_INTERNAL;   // MIDI : si l'appareil n'est pas branché, le son interne prend le relais
    int octave = 0;          // transposition des notes reçues, -3 à +3 octaves
};

struct MidiConfig {
    static constexpr int NFOOT = 6, NROUTES = 4;
    MidiRoute route[NROUTES];
    MidiConfig();
    struct Foot {
        int kind = 0;           // 0 = non appris, 1 = CC, 2 = note, 3 = program change
        int channel = 1, number = 0;
        int action = FA_NONE;
        bool latch = false;     // footswitch « à bascule » : chaque changement compte
        bool pressHigh = true;  // CC : l'appui envoie une valeur haute (sinon basse, polarité inversée)
        int scene = 0;          // FA_SCENE_N : scène à lancer (0 = la 1re)
        int lastValue = -1;     // état courant (non sauvegardé)
    } foot[NFOOT];

    std::vector<MidiMap> maps;     // attributions gardées pour tous les projets
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

std::string describeMsg(int kind, int channel, int number);   // « CC 64 · canal 1 »

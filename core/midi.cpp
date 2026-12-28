#include "midi.h"
#include <cstdio>
#include <fstream>
#include <sstream>

bool MidiParser::push(uint8_t b, MidiMsg& out) {
    if (b >= 0xF8) return false;                         // horloge, start, stop… (pas encore utilisés)
    if (b == 0xF0) { sysex = true; running = 0; return false; }
    if (b == 0xF7) { sysex = false; return false; }
    if (b & 0x80) {
        sysex = false; count = 0; running = b;
        if (b >= 0xF0) need = b == 0xF2 ? 2 : (b == 0xF1 || b == 0xF3) ? 1 : 0;   // messages système : sautés
        else need = ((b & 0xF0) == 0xC0 || (b & 0xF0) == 0xD0) ? 1 : 2;
        if (need == 0) running = 0;
        return false;
    }
    if (sysex || running == 0) return false;
    data[count++] = b;
    if (count < need) return false;
    count = 0;
    if (running >= 0xF0) { running = 0; return false; }
    out.status = running; out.d1 = data[0]; out.d2 = need == 2 ? data[1] : 0;
    return true;
}

const char* footActionName(int a) {
    static const char* names[FA_COUNT] = {
        "Aucune", "Lecture/Arrêt", "Enregistrement", "Scène suivante", "Scène précéd.", "Relancer scène",
        "Tout arrêter", "Lancer le clip", "Piste suivante", "Piste précéd.", "Métronome", "Tap tempo",
        "Sampler ● / ■", "Start", "Stop", "Scène n°",
    };
    return a >= 0 && a < FA_COUNT ? names[a] : "?";
}

std::string mapLine(const MidiMap& m) {
    return std::to_string(m.kind) + " " + std::to_string(m.channel) + " " + std::to_string(m.number) + " " + std::to_string(m.target)
         + " " + std::to_string(m.a) + " " + std::to_string(m.b) + " " + std::to_string(m.c) + " " + m.label;
}

bool parseMap(const std::string& text, MidiMap& m) {
    std::istringstream in(text);
    MidiMap r;
    if (!(in >> r.kind >> r.channel >> r.number >> r.target >> r.a >> r.b >> r.c)) return false;
    std::getline(in >> std::ws, r.label);
    if (r.kind < 1 || r.kind > 2 || r.channel < 1 || r.channel > 16 || r.number < 0 || r.number > 127 || r.target < 0 || r.target >= LT_COUNT) return false;
    m = r;
    return true;
}

const char* soundOutName(int s) {
    static const char* names[SOUND_COUNT] = {"Son : interne", "Son : MIDI", "Son : les deux"};
    return s >= 0 && s < SOUND_COUNT ? names[s] : "?";
}

// Par défaut : le clavier (toutes les entrées) joue le synthé ; batterie et percussions sur le canal 10.
MidiConfig::MidiConfig() {
    route[0].outChannel = 10;
    route[1].outChannel = 10;
    route[3].in = "*";
}

std::string describeMsg(int kind, int channel, int number) {
    if (kind == 0) return "—";
    const char* k = kind == 1 ? "CC" : kind == 2 ? "Note" : "PC";
    return std::string(k) + " " + std::to_string(number) + " · canal " + std::to_string(channel);
}

bool MidiConfig::save(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << "# Réglages MIDI de MPCSeq\n";
    for (int t = 0; t < NROUTES; t++) {
        const MidiRoute& r = route[t];
        f << "route " << t << " " << r.inChannel << " " << r.outChannel << " " << r.sound << " " << r.octave << "\n";
        f << "routeIn " << t << " " << r.in << "\n";
        f << "routeOut " << t << " " << r.out << "\n";
    }
    for (const MidiMap& m : maps) f << "map " << mapLine(m) << "\n";
    for (int i = 0; i < NFOOT; i++) {
        const Foot& ft = foot[i];
        f << "foot " << i << " " << ft.kind << " " << ft.channel << " " << ft.number << " " << ft.action
          << " " << (ft.latch ? 1 : 0) << " " << (ft.pressHigh ? 1 : 0) << " " << ft.scene << "\n";
    }
    return (bool)f;
}

bool MidiConfig::load(const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
    maps.clear();
    std::string line;
    auto clampi = [](int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; };
    int oldMode = -1, oldChannel = 0, oldBassOct = 0, oldSynthOct = 0;   // ancien format (avant les pistes)
    bool routes = false;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        std::string key; in >> key;
        if (key == "kbMode") in >> oldMode;
        else if (key == "kbChannel") in >> oldChannel;
        else if (key == "bassOctave") in >> oldBassOct;
        else if (key == "synthOctave") in >> oldSynthOct;
        else if (key == "route") {
            routes = true;
            int t, ic, oc, snd, oct;
            if (!(in >> t >> ic >> oc >> snd >> oct) || t < 0 || t >= NROUTES) continue;
            MidiRoute& r = route[t];
            r.inChannel = clampi(ic, 0, 16); r.outChannel = clampi(oc, 1, 16);
            r.sound = clampi(snd, 0, SOUND_COUNT - 1); r.octave = clampi(oct, -3, 3);
        } else if (key == "routeIn" || key == "routeOut") {
            int t;
            if (!(in >> t) || t < 0 || t >= NROUTES) continue;
            std::string name;
            std::getline(in >> std::ws, name);
            (key == "routeIn" ? route[t].in : route[t].out) = name;
        } else if (key == "map") {
            std::string rest; std::getline(in, rest);
            MidiMap m; if (parseMap(rest, m)) maps.push_back(m);
        } else if (key == "foot") {
            int i, kind, ch, num, act, latch, high;
            if (!(in >> i >> kind >> ch >> num >> act >> latch >> high) || i < 0 || i >= NFOOT) continue;
            Foot& ft = foot[i];
            ft.kind = clampi(kind, 0, 3); ft.channel = clampi(ch, 1, 16); ft.number = clampi(num, 0, 127);
            ft.action = clampi(act, 0, FA_COUNT - 1); ft.latch = latch != 0; ft.pressHigh = high != 0;
            int sc = 0; if (in >> sc) ft.scene = clampi(sc, 0, 63);   // absent des anciens fichiers
        }
    }
    if (oldMode >= 0 && !routes) {   // le clavier joue la basse, le synthé ou les deux, comme avant
        bool bass = oldMode == 1 || oldMode == 3 || oldMode == 4, synth = oldMode != 1;
        route[2].in = bass ? "*" : ""; route[3].in = synth ? "*" : "";
        route[2].inChannel = route[3].inChannel = clampi(oldChannel, 0, 16);
        route[2].octave = clampi(oldBassOct, -3, 3); route[3].octave = clampi(oldSynthOct, -3, 3);
    }
    return true;
}

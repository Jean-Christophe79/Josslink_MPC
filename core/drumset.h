// DrumSet : une batterie complète dans un seul .zip, un son par pad : « PAD1_Grosse_caisse.wav »… « PAD32_… ».
// Le même format que « Importer un DrumSet… » d'AblejossLink (à garder d'accord avec DrumSet.java).
#pragma once
#include <array>
#include <string>
#include <utility>
#include <vector>
#include "sample.h"
#include "song.h"

namespace dset {
constexpr int PADS = 32;                       // banques A et B
constexpr size_t LABEL_MAX = 24, NAME_MAX_LEN = 30;   // en lettres
struct Pad { std::string label; SamplePtr smp; };
using Pads = std::array<Pad, PADS>;

std::string cleanLabel(const std::string& s);  // nom d'un son, tel qu'il ressortira du .zip
std::string cleanName(const std::string& s);   // nom du set = nom du fichier
int count(const Pads& p);

bool write(const Pads& p, const std::string& path);              // écrit à côté puis remplace : jamais à moitié
// Faux si le fichier n'est pas entièrement lisible ici (why dit pourquoi) : on ne l'ouvre pas, pour ne rien en perdre.
bool read(Pads& p, const std::string& path, std::string& why);
// Les pads remplis et leurs noms, sans lire les sons ; vide si le fichier n'est pas lisible ici.
std::vector<std::pair<int, std::string>> names(const std::string& path);
std::string wavBytes(const Sample& s);         // WAV 24 bits, mono si les deux côtés sont pareils

// La batterie d'un morceau telle qu'on l'entend : samples, sons d'origine joués dans ses clips, réglages et niveaux.
Pads fromSong(const Song& song, float sr);
}

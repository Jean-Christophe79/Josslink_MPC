// Morceaux JossLink (le téléphone, AblejossLink) ↔ morceaux de la MPC.
//
// Sur la MPC, les fichiers de JossLink sont rangés comme sur le téléphone, dans <données>/JossLink :
//   Morceaux/<dossier>/<morceau>.json   Sons/*.flac   Setlists/*.json
// Chaque morceau JossLink a son projet MPC (Projets/JossLink/<dossier>/<morceau>.mpcseq) qui garde
// en plus les pistes Percus, Basse et Synthé. Le projet note le fichier JossLink lié et la version
// qu'il en connaît (son empreinte) :
//   - le fichier a changé (AblejossLink l'a mis à jour) : la batterie est relue depuis le fichier ;
//   - la MPC a changé la batterie, le tempo ou l'arrangement : le fichier est réécrit, en ne
//     touchant qu'à ce qui a changé (le reste reste octet pour octet comme le téléphone l'a écrit).
//
// Correspondance : une séquence JossLink = une scène (clip de la piste Drums) ; chaque ligne de la
// séquence (un instrument du kit) = un pad de la piste Drums, avec le sample du morceau.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "json.h"
#include "project.h"
#include "song.h"

namespace joss {

constexpr int ROWS = 32;         // lignes d'une séquence JossLink (instruments du kit : 32 depuis JossLink 2026, 18 avant)
constexpr int MAX_STEPS = 64;    // pas d'une séquence

uint64_t hash(const std::string& text);   // empreinte d'un fichier (FNV-1a 64 bits)

// Met la batterie d'un morceau JossLink dans song : tempo, scènes, clips Drums, arrangement,
// niveaux et pads. Les pistes Percus, Basse et Synthé ne sont pas touchées.
// samples reçoit, pour chacun des 16 pads de la piste Drums, le sample à charger (chemin vide :
// le son d'origine du pad). sonsDir : dossier des FLAC.
// fixed : pad → ligne imposée (celle de la setlist, voir padLayout) ; une ligne jouée qui n'y est pas
// prend un pad libre.
bool toSong(const Json& j, Song& song, const std::string& sonsDir, std::vector<SampleRef>& samples,
            const int* fixed = nullptr);

// Pads communs à plusieurs morceaux (une setlist) : chaque ligne jouée dans l'un d'eux reçoit un pad,
// le même pour tous (dans JossLink, une ligne = le même instrument dans toute la setlist).
// Banque A d'abord, puis B, C, D. Rend le nombre de lignes jouées.
int padLayout(const std::vector<const Json*>& songs, int row[JOSS_PADS]);

// Nom du DrumSet posé par AblejossLink dans ce morceau (vide : aucun).
std::string drumSetOf(const Json& j);

// Enchaînements des séquences (« repeat », « follow ») → scènes du morceau.
void readFollow(const Json& j, Song& song);
// Le fichier JossLink mis à jour avec la batterie, le tempo et l'arrangement de song.
// Rien de changé : le texte rendu est le même que original (à la fin de ligne près).
std::string fromSong(const Json& original, const Song& song);

// Notes de Basse ou de Synthé (faites sur le téléphone) dans cette séquence ?
bool hasMelody(const Json& j, int scene);
// La grille d'une séquence qui en a a changé : ces notes ont été recalées.
bool melodyMoved(const Json& before, const Json& after);

}  // namespace joss

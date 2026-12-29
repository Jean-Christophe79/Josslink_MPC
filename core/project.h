// Sauvegarde et chargement d'un projet MPCSeq : un fichier texte lisible, une ligne par élément.
//
//   MPCSeq 1
//   bpm 122
//   bus <n°> <valeur>                 Drum Buss de la piste Drums (absent = neutre)
//   sig 7 8                           signature rythmique (absent = 4/4)
//   scenes 19                         nombre de scènes (absent = 6)
//   joss Morceaux/SetList/Pogo.json   morceau JossLink lié (voir joss.h), son empreinte (josshash)
//   jossrow <pad> <ligne>             et la ligne JossLink de chaque pad Drums
//   audio <pas> <dB> <chemin>         piste audio (mode morceau) ; audiolevel <dB>, audiomute 1
//   arr 0 0 1 2                       arrangement : scènes jouées dans l'ordre (facultatif)
//   track <n°>
//   volume 0.8
//   mute 0
//   viewBase 36
//   param <index> <valeur>            réglages de l'instrument
//   level <son> <dB>                  batterie, percussions
//   sound <son> <v1> <v2> … <v5>      réglages de chaque son
//   sample <son> <chemin>             sample posé sur un pad (son -1 = le synthé)
//   clip <scène> <longueur en ticks> <nom>
//   note <tick> <durée> <hauteur> <vélocité> <accent> <slide>
//   end
#pragma once
#include <string>
#include <vector>
#include "song.h"

std::string projectText(const Song& song);
bool writeProjectText(const std::string& text, const std::string& path);   // écrit d'abord un .tmp
bool saveProject(const Song& song, const std::string& path);
// Charge dans un morceau déjà créé (makeDemoSong) : les pistes et leurs instruments existent.
// Les chemins de samples sont rendus pour que l'appelant les charge (son, chemin, piste).
struct SampleRef { int track, sound; std::string path; };
bool loadProject(Song& song, const std::string& path, std::vector<SampleRef>* samples = nullptr);
// Pareil, depuis un texte déjà lu.
bool loadProjectText(Song& song, const std::string& text, std::vector<SampleRef>* samples = nullptr);
// Annuler / rétablir : remet la musique d'un texte de projectText (notes, clips, réglages, tempo),
// sans toucher aux muets, au défilement ni aux samples.
bool restoreProjectText(Song& song, const std::string& text);
// Le texte qui sert à repérer une modification (sans muets, défilement ni samples).
std::string musicText(const Song& song);

// Bibliothèque de fichiers, comme celle de JossLink : trois rubriques dans le dossier des données,
// chacune avec ses dossiers libres (un concert, les répètes…).
//   Projets/   les morceaux (.mpcseq)
//   Clips/     des clips enregistrés seuls (.mpcclip), à recharger dans n'importe quel morceau
//   Setlists/  listes ordonnées de morceaux pour le live (.setlist)
// Les chemins sont relatifs à la rubrique, en « / », sans extension : « Concert/Pogo ».
#pragma once
#include <string>
#include <vector>
#include "song.h"

namespace lib {

struct Entry { std::string name; bool folder; };
// Contenu d'un dossier : sous-dossiers d'abord, puis les fichiers de cette extension (sans elle).
std::vector<Entry> list(const std::string& dir, const std::string& ext);
// Tous les fichiers de la rubrique (chemins relatifs, dossiers compris), triés.
std::vector<std::string> listAll(const std::string& root, const std::string& ext);
// Tous les dossiers de la rubrique (chemins relatifs), triés.
std::vector<std::string> folders(const std::string& root);
bool exists(const std::string& path);
bool mkdirs(const std::string& dir);
bool removeFile(const std::string& path);
bool removeDir(const std::string& dir);    // seulement s'il est vide
bool renameFile(const std::string& from, const std::string& to);
// Nom de fichier propre : sans « / », ni caractères de contrôle, espaces en trop retirés.
std::string cleanName(const std::string& s);
std::string join(const std::string& folder, const std::string& name);   // « » + « a » = « a »
std::string folderOf(const std::string& rel);   // « Concert/Pogo » → « Concert »
std::string title(const std::string& rel);      // « Concert/Pogo » → « Pogo »

// Un clip seul, avec le type de sa piste (une batterie ne se recharge que dans une batterie…).
bool saveClip(const Clip& c, TrackType type, const std::string& path);
bool loadClip(Clip& c, TrackType& type, const std::string& path);

struct Setlist {
    std::string name;
    bool chain = true;                 // vrai : les morceaux s'enchaînent sans arrêt
    std::vector<std::string> songs;    // chemins relatifs à Projets/
};
bool saveSetlist(const Setlist& s, const std::string& path);
bool loadSetlist(Setlist& s, const std::string& path);

}  // namespace lib

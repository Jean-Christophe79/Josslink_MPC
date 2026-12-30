// Répertoire d'un groupe : une seule batterie pour tous ses morceaux.
//   <données>/Groupes/<nom>/DrumSet.txt     la batterie : 64 pads, le même son au même endroit dans tous les morceaux
//                           Sons/           les fichiers son (batterie, pistes audio, sample du synthé)
//                           Morceaux/       .mpcseq, sans la batterie (« batterie groupe »)
//                           Setlists/       .setlist, l'ordre des morceaux
// Les chemins sont écrits « @groupe/Sons/… » : le répertoire peut être renommé ou copié ailleurs.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "project.h"
#include "song.h"

namespace grp {
constexpr int PADS = 64;

struct Pad {
    std::string name;
    std::string file;          // dans Sons/ ; vide : son d'origine, ou rien
    int origin = -1;           // son d'origine (0 à 15)
    int level = 0;             // dB
    float sat = 0.f, par[5] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    bool used() const { return !file.empty() || origin >= 0; }
};
struct Kit {
    Pad pad[PADS];
    int count() const { int n = 0; for (const Pad& p : pad) n += p.used(); return n; }
};

std::string kitText(const Kit& k);
bool saveKit(const Kit& k, const std::string& dir);
bool loadKit(Kit& k, const std::string& dir);
// Pose la batterie du groupe sur la piste Drums. smp : un sample par pad (nullptr : aucun).
void applyKit(const Kit& k, const std::vector<SamplePtr>& smp, DrumKit& dk);
std::vector<SamplePtr> loadKitSamples(const Kit& k, const std::string& dir, int* missing = nullptr);

// Morceau du groupe : rien de la batterie n'est écrit dedans.
std::string songText(const Song& s, const std::string& dir);
bool saveSong(const Song& s, const std::string& dir, const std::string& rel);
bool loadSong(Song& s, const std::string& dir, const std::string& rel, std::vector<SampleRef>* refs);

// Places classiques d'un son d'après son nom, la meilleure d'abord : banque A la batterie, banque B les percussions
// General MIDI (DrumKit::standardName) ; vide : pas reconnu.
std::vector<int> places(const std::string& name);
int standardPad(const std::string& name);         // la première, -1 : pas reconnu

// Répertoire neuf dans <données>/Groupes : batterie de départ = les 16 sons d'origine, aucun morceau ni setlist.
// Vide si c'est fait, sinon pourquoi. Un répertoire existant n'est jamais touché.
std::string create(const std::string& groups, const std::string& name);
std::vector<std::string> list(const std::string& groups);
// Pads joués dans au moins un morceau du groupe : les autres sons d'origine peuvent laisser leur place.
bool playedPads(const std::string& dir, bool out[PADS]);
// Nombre de morceaux qui jouent chaque pad, sans compter except.
bool usage(const std::string& dir, const std::string& except, int out[PADS]);
// Range un son dans Sons/ (le même contenu n'y est qu'une fois) ; son nom de fichier, vide si impossible.
std::string addSound(const std::string& dir, const std::string& name, const std::string& ext, const std::string& bytes);
// Pad vide pour un nouveau son : une de ses places classiques, sinon banques C et D, puis B et A ; -1 : plein.
int padFor(const Kit& k, const bool played[PADS], const std::string& name);

// Set envoyé par AblejossLink (group_in.cpp). Vide si tout est rangé, sinon pourquoi (rien n'est alors changé, sauf
// panne d'écriture). backup : appelé avant de remplacer un fichier. replaced : morceaux remplacés.
std::string receiveGroup(const std::string& parcel);
std::string receive(const std::string& dir, const std::string& parcel, const std::function<void(const std::string&)>& backup, std::vector<std::string>* replaced);
std::string holds(const Pad& p);   // ce que tient un pad : « Snare.flac », « origine 1 » ou « libre »
}  // namespace grp

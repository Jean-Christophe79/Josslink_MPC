// Un morceau lu et rangé dans un dossier, pour être converti en projet Ableton Live par AblejossLink :
//   morceau.txt   tempo, pistes, pads, clips, notes, arrangement (une ligne par élément, champs séparés par des tabulations)
//   Sons/         un .wav par pad de batterie, et le son de la MPC de chaque clip de basse et de synthé
//   <titre>.mpcseq  le fichier d'origine
// Rien n'est écrit ailleurs. Utilisé par « mpcseq --exporter <morceau> <dossier> ».
#pragma once
#include <string>

// name : comme dans l'appli (« Titre », « Dossier/Titre », « @Groupe/Titre »). Vide si c'est fait, sinon pourquoi.
std::string exportSong(const std::string& dataDir, const std::string& name, const std::string& outDir);

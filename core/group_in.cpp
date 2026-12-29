// Set envoyé par AblejossLink dans un groupe : <données>/Reception/<nom>/
//   envoi.txt     quel groupe, quels sons sur quels pads, quels morceaux, quelle setlist (champs séparés par des tabulations)
//   Sons/         les fichiers son que le groupe n'a pas encore (N.flac, leur vrai nom est dans envoi.txt)
//   Morceaux/     N.json, des morceaux JossLink
// AblejossLink a choisi les pads et posé les questions ; ici on vérifie que rien n'a bougé depuis, puis on range tout.
// Tout est lu et contrôlé avant la première écriture : un envoi refusé ne change rien.
#include "group.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include "joss.h"
#include "library.h"
#include "sample.h"

namespace grp {
namespace {
bool slurp(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream s; s << f.rdbuf();
    out = s.str();
    return true;
}
std::vector<std::string> fields(const std::string& l) {
    std::vector<std::string> v;
    size_t a = 0;
    for (size_t b; (b = l.find('\t', a)) != std::string::npos; a = b + 1) v.push_back(l.substr(a, b - a));
    v.push_back(l.substr(a));
    return v;
}
bool plain(const std::string& n) { return !n.empty() && n[0] != '.' && n[0] != '@' && n.find('/') == std::string::npos && n.find('\n') == std::string::npos; }
std::string extOf(const std::string& f) { size_t d = f.rfind('.'); return d == std::string::npos ? "" : f.substr(d); }

struct NewPad { int pad; std::string name, sound; int origin, level; std::string was; };
struct NewSong { std::string title; bool replace; std::map<int, int> pads; std::unique_ptr<Song> song; };
}  // namespace

std::string holds(const Pad& p) { return !p.file.empty() ? p.file : p.origin >= 0 ? "origine " + std::to_string(p.origin) : "libre"; }

std::string receiveGroup(const std::string& parcel) {
    std::string text, l;
    if (!slurp(parcel + "/envoi.txt", text)) return "";
    std::istringstream in(text);
    while (std::getline(in, l)) if (l.rfind("groupe\t", 0) == 0) return l.substr(7);
    return "";
}

std::string receive(const std::string& dir, const std::string& parcel, const std::function<void(const std::string&)>& backup, std::vector<std::string>* replaced) {
    const std::string moved = "Le groupe a changé pendant l'envoi : renvoie le set";
    std::string text, l;
    if (!slurp(parcel + "/envoi.txt", text)) return "Envoi illisible";
    std::istringstream in(text);
    if (!std::getline(in, l) || l != "JossLink envoi 1") return "Envoi d'une autre version d'AblejossLink : mets les deux à jour";
    Kit kit;
    if (!loadKit(kit, dir)) return "DrumSet du groupe illisible";

    // ---- lire et contrôler
    struct NewSound { std::string at, name, label; };   // fichier dans l'envoi, nom dans les morceaux, nom à lui donner ici
    std::vector<NewSound> sounds;
    std::map<std::string, std::string> file;   // nom dans les morceaux → fichier dans Sons/ du groupe
    std::vector<NewPad> pads;
    std::vector<NewSong> songs;
    std::string setName, setMode;
    bool chain = false, end = false;
    std::vector<std::string> order;
    try {
        while (std::getline(in, l)) {
            std::vector<std::string> f = fields(l);
            const std::string& k = f[0];
            if (k == "fin") end = true;
            else if (k == "son") {
                if (!plain(f.at(1)) || !plain(f.at(2)) || !lib::exists(parcel + "/Sons/" + f[1])) return "Envoi incomplet : il manque un son";
                sounds.push_back({f[1], f[2], f.at(3)});
            } else if (k == "la") {
                if (!plain(f.at(2)) || !lib::exists(dir + "/Sons/" + f[2])) return moved;
                file[f.at(1)] = f[2];
            } else if (k == "pad") {
                NewPad p{std::stoi(f.at(1)), lib::cleanName(f.at(2)), f.at(3), std::stoi(f.at(4)), std::stoi(f.at(5)), f.at(6)};
                if (p.pad < 0 || p.pad >= PADS || (p.sound.empty() && (p.origin < 0 || p.origin >= DrumKit::BANK))) return "Envoi illisible";
                if (holds(kit.pad[p.pad]) != p.was) return moved;
                pads.push_back(p);
            } else if (k == "morceau") {
                NewSong s;
                s.title = f.at(2); s.replace = f.at(3) == "remplacer";
                if (!plain(s.title) || lib::cleanName(s.title) != s.title) return "Envoi illisible";
                bool there = lib::exists(dir + "/Morceaux/" + s.title + ".mpcseq");
                if (there != s.replace) return moved;
                std::string t;
                Json j;
                if (!slurp(parcel + "/Morceaux/" + std::to_string(std::stoi(f.at(1))) + ".json", t) || !Json::parse(t, j)) return "Morceau illisible : " + s.title;
                s.song.reset(new Song());
                Song& g = *s.song;
                makeDemoSong(g);
                int scenes = 0;
                std::vector<SampleRef> refs;
                if (s.replace) {   // Percus, Basse, Synthé et note faits sur la MPC restent : seule la batterie est refaite
                    if (!loadSong(g, dir, s.title, &refs)) return "Morceau illisible : " + s.title;
                    for (const SampleRef& r : refs) {
                        if (r.track <= 0 || r.path.empty()) continue;
                        auto smp = std::make_shared<Sample>();   // seul le chemin est réécrit : pas besoin du son
                        smp->path = r.path; smp->name = soundTitle(r.path);
                        Instrument* ins = g.tracks[r.track].inst.get();
                        if (auto* dk = dynamic_cast<DrumKit*>(ins)) dk->setSample(r.sound, smp);
                        else if (auto* ps = dynamic_cast<PolySynth*>(ins)) ps->sample = smp;
                    }
                    for (int t2 = 1; t2 < NTRACKS; t2++) for (int c = 0; c < MAX_SCENES; c++) if (g.tracks[t2].clips[c].exists) scenes = c + 1;
                } else {
                    for (Track& tr : g.tracks) for (Clip& c : tr.clips) c = Clip();
                    g.arrangement.clear();
                }
                if (!joss::toSong(j, g, dir + "/Sons", refs)) return "Morceau illisible : " + s.title;
                g.scenes = std::max(g.scenes, scenes);
                songs.push_back(std::move(s));
            } else if (k == "ligne") {
                int row = std::stoi(f.at(1)), pad = std::stoi(f.at(2));
                if (songs.empty() || pad < 0 || pad >= PADS) return "Envoi illisible";
                songs.back().pads[row] = pad;
            } else if (k == "setlist") {
                setName = f.at(1); chain = f.at(2) == "1"; setMode = f.at(3);
                if (!plain(setName) || lib::cleanName(setName) != setName) return "Envoi illisible";
                if (lib::exists(dir + "/Setlists/" + setName + ".setlist") != (setMode != "nouvelle")) return moved;
            } else if (k == "titre") order.push_back(f.at(1));
        }
    } catch (const std::exception&) { return "Envoi illisible"; }
    if (!end) return "Envoi incomplet";

    for (const NewSound& s : sounds) file[s.name] = "";
    for (const NewPad& p : pads) if (!p.sound.empty() && !file.count(p.sound)) return "Envoi incomplet : il manque un son";
    for (NewSong& s : songs) {
        Song& g = *s.song;
        for (Clip& c : g.tracks[0].clips) for (Note& n : c.notes) {
            auto it = s.pads.find(n.pitch >= 0 && n.pitch < JOSS_PADS ? g.jossRow[n.pitch] : -1);
            if (it == s.pads.end()) return "Envoi incomplet : un son de « " + s.title + " » n'a pas de pad";
            n.pitch = it->second;
        }
        for (const Song::AudioClip& a : g.audio) if (!file.count(a.path.substr(dir.size() + 6))) return "Envoi incomplet : il manque la piste audio de « " + s.title + " »";
    }

    // ---- ranger
    for (const NewSound& s : sounds) {
        std::string bytes, ext = extOf(s.name);
        if (!slurp(parcel + "/Sons/" + s.at, bytes) || bytes.empty()) return "Envoi incomplet : il manque un son";
        file[s.name] = addSound(dir, s.label, ext, bytes);
        if (file[s.name].empty()) return "Écriture impossible : plus de place sur la MPC ?";
    }
    if (!pads.empty()) {
        backup(dir + "/DrumSet.txt");
        for (const NewPad& p : pads) {
            Pad n;
            n.name = p.name; n.level = std::clamp(p.level, (int)DrumKit::LEVEL_MIN_DB, (int)DrumKit::LEVEL_MAX_DB);
            if (p.sound.empty()) n.origin = p.origin;
            else { n.file = file[p.sound]; n.origin = kit.pad[p.pad].origin; }   // le son d'origine reste dessous
            kit.pad[p.pad] = n;
        }
        if (!saveKit(kit, dir)) return "Écriture impossible : plus de place sur la MPC ?";
    }
    for (NewSong& s : songs) {
        Song& g = *s.song;
        for (Clip& c : g.tracks[0].clips) {
            // deux lignes avec le même son : un seul pad, donc une seule note (la plus forte)
            std::stable_sort(c.notes.begin(), c.notes.end(), [](const Note& a, const Note& b) { return a.tick != b.tick ? a.tick < b.tick : a.pitch != b.pitch ? a.pitch < b.pitch : a.vel > b.vel; });
            c.notes.erase(std::unique(c.notes.begin(), c.notes.end(), [](const Note& a, const Note& b) { return a.tick == b.tick && a.pitch == b.pitch; }), c.notes.end());
        }
        for (Song::AudioClip& a : g.audio) a.path = dir + "/Sons/" + file[a.path.substr(dir.size() + 6)];
        g.joss.clear(); g.jossHash = 0; g.jossRows = 18; g.jossBanks = false; g.jossFollow = false; g.jossOwn.clear(); g.jossSet.clear();   // plus de lien avec un fichier JossLink
        for (int& r : g.jossRow) r = -1;
        if (s.replace) { backup(dir + "/Morceaux/" + s.title + ".mpcseq"); if (replaced) replaced->push_back(s.title); }
        if (!saveSong(g, dir, s.title)) return "Écriture impossible : plus de place sur la MPC ?";
    }
    if (!setName.empty()) {
        std::string path = dir + "/Setlists/" + setName + ".setlist";
        lib::Setlist sl;
        sl.chain = chain;
        if (setMode == "completer") {   // l'ordre de la MPC reste ; les morceaux absents vont après celui qui les précède
            if (!lib::loadSetlist(sl, path)) return "Setlist illisible";
            for (size_t i = 0; i < order.size(); i++) {
                if (std::find(sl.songs.begin(), sl.songs.end(), order[i]) != sl.songs.end()) continue;
                bool isNew = std::any_of(songs.begin(), songs.end(), [&](const NewSong& s) { return !s.replace && s.title == order[i]; });
                if (!isNew) continue;   // retiré exprès de cette setlist : il n'y revient pas
                auto at = sl.songs.end();
                for (size_t k = i; k-- > 0;) { auto it = std::find(sl.songs.begin(), sl.songs.end(), order[k]); if (it != sl.songs.end()) { at = it + 1; break; } }
                if (at == sl.songs.end() && i == 0) at = sl.songs.begin();
                sl.songs.insert(at, order[i]);
            }
        } else sl.songs = order;
        sl.name = setName;
        sl.songs.erase(std::remove_if(sl.songs.begin(), sl.songs.end(), [&](const std::string& s) { return !lib::exists(dir + "/Morceaux/" + s + ".mpcseq"); }), sl.songs.end());
        if (setMode == "remplacer") backup(path);
        if (!lib::saveSetlist(sl, path)) return "Écriture impossible : plus de place sur la MPC ?";
    }
    return "";
}
}  // namespace grp

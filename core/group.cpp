#include "group.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <sys/stat.h>
#include "library.h"
#include "sample.h"

namespace grp {
namespace {
const char* const HERE = "@groupe/";

bool slurp(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream s; s << f.rdbuf();
    out = s.str();
    return true;
}
std::string num(float v) { char b[32]; std::snprintf(b, sizeof b, "%g", v); return b; }

// Chemins des lignes « sample » et « audio » : dir/ ↔ @groupe/
std::string swapPaths(const std::string& text, const std::string& from, const std::string& to) {
    std::string out;
    std::istringstream in(text);
    for (std::string l; std::getline(in, l); out += l + "\n") {
        if (l.rfind("sample ", 0) && l.rfind("audio ", 0)) continue;
        size_t a = l.find(' ', l.find(' ') + 1);
        if (a != std::string::npos && l[0] == 'a') a = l.find(' ', a + 1);
        if (a != std::string::npos && l.compare(a + 1, from.size(), from) == 0) l.replace(a + 1, from.size(), to);
    }
    return out;
}

}  // namespace

std::string kitText(const Kit& k) {
    std::string o = "JossLink batterie 1\n";
    for (int i = 0; i < PADS; i++) {
        const Pad& p = k.pad[i];
        if (!p.used()) continue;
        o += "pad " + std::to_string(i) + " " + p.name + "\n";
        if (p.origin >= 0) o += "origine " + std::to_string(p.origin) + "\n";   // sous le sample, s'il y en a un
        if (!p.file.empty()) o += "son " + p.file + "\n";
        if (p.level) o += "niveau " + std::to_string(p.level) + "\n";
        if (p.sat > 0.f) o += "sat " + num(p.sat) + "\n";
        if (std::any_of(p.par, p.par + 5, [](float v) { return v != 0.5f; })) {
            o += "reglages";
            for (float v : p.par) o += " " + num(v);
            o += "\n";
        }
    }
    return o + "fin\n";
}

bool saveKit(const Kit& k, const std::string& dir) { return writeProjectText(kitText(k), dir + "/DrumSet.txt"); }

bool loadKit(Kit& k, const std::string& dir) {
    std::string text, l;
    if (!slurp(dir + "/DrumSet.txt", text)) return false;
    std::istringstream in(text);
    if (!std::getline(in, l) || l.rfind("JossLink batterie ", 0)) return false;
    Kit out;
    Pad* p = nullptr;
    bool end = false;
    while (std::getline(in, l)) {
        std::istringstream ss(l);
        std::string key;
        ss >> key;
        if (key == "fin") end = true;
        else if (key == "pad") {
            int i = -1;
            ss >> i;
            p = i >= 0 && i < PADS ? &out.pad[i] : nullptr;
            if (p) std::getline(ss >> std::ws, p->name);
        } else if (!p) continue;
        else if (key == "son") std::getline(ss >> std::ws, p->file);
        else if (key == "origine") { int v; if (ss >> v && v >= 0 && v < DrumKit::BANK) p->origin = v; }
        else if (key == "niveau") ss >> p->level;
        else if (key == "sat") ss >> p->sat;
        else if (key == "reglages") for (float& v : p->par) { float x; if (ss >> x) v = x; }
    }
    if (!end) return false;   // fichier coupé : on ne s'en sert pas
    k = out;
    return true;
}

std::vector<SamplePtr> loadKitSamples(const Kit& k, const std::string& dir, int* missing) {
    std::vector<SamplePtr> out(PADS);
    if (missing) *missing = 0;
    for (int i = 0; i < PADS; i++) {
        if (k.pad[i].file.empty()) continue;
        SamplePtr s = loadAudioFile(dir + "/Sons/" + k.pad[i].file);
        if (!s) { if (missing) ++*missing; std::fprintf(stderr, "batterie : son introuvable %s\n", k.pad[i].file.c_str()); continue; }
        s->name = k.pad[i].name;
        out[i] = s;
    }
    return out;
}

void applyKit(const Kit& k, const std::vector<SamplePtr>& smp, DrumKit& dk) {
    for (int i = 0; i < PADS; i++) {
        const Pad& p = k.pad[i];
        dk.setSample(i, i < (int)smp.size() ? smp[i] : nullptr);
        if (dk.originOf(i) != p.origin) dk.setOrigin(i, p.origin);
        dk.levelDb[i] = p.level; dk.soundSat[i] = p.sat;
        for (int j = 0; j < DrumKit::SOUND_PARAMS; j++) dk.soundParam[i][j] = p.par[j];
    }
}

std::string songText(const Song& s, const std::string& dir) {
    std::string out, all = swapPaths(projectText(s), dir + "/", HERE);
    std::istringstream in(all);
    int track = -1;
    for (std::string l; std::getline(in, l);) {
        if (l.rfind("track ", 0) == 0) track = std::atoi(l.c_str() + 6);
        else if (track == 0 && (!l.rfind("sample ", 0) || !l.rfind("level ", 0) || !l.rfind("sound ", 0) || !l.rfind("sat ", 0))) continue;
        out += l + "\n";
        if (l.rfind("MPCSeq ", 0) == 0) out += "batterie groupe\n";
    }
    return out;
}

bool saveSong(const Song& s, const std::string& dir, const std::string& rel) {
    std::string path = dir + "/Morceaux/" + rel + ".mpcseq";
    return lib::mkdirs(lib::folderOf(path)) && writeProjectText(songText(s, dir), path);
}

bool loadSong(Song& s, const std::string& dir, const std::string& rel, std::vector<SampleRef>* refs) {
    std::string text;
    return slurp(dir + "/Morceaux/" + rel + ".mpcseq", text) && loadProjectText(s, swapPaths(text, HERE, dir + "/"), refs);
}

// Nom sans accents ni signes, en minuscules, entre deux espaces ; les instruments en anglais (DrumSet.english dans AblejossLink).
static std::string plainName(const std::string& name) {
    std::string n = " ";
    for (size_t i = 0; i < name.size(); i++) {
        unsigned char c = name[i], d = i + 1 < name.size() ? name[i + 1] : 0;
        if ((c == 0xCC && d >= 0x80) || (c == 0xCD && d >= 0x80 && d < 0xB0)) { i++; continue; }   // accent écrit à part (noms venus du Mac)
        if (c == 0xC3 && d >= 0x80) {
            static const char* const L = "aaaaaa ceeeeiiii nooooo  uuuuy  ";   // À à ß, puis à à ÿ
            c = d == 0xBF ? 'y' : L[(d - 0x80) % 32];
            i++;
        }
        if (std::isalnum(c) && c < 128) n += (char)std::tolower(c);
        else if (n.back() != ' ') n += ' ';
    }
    if (n.back() != ' ') n += ' ';
    static const char* const W[][2] = {{"grosse caisse", "kick"}, {"caisse claire", "snare"}, {"charleston", "hihat"}, {"charley", "hihat"},
        {"charly", "hihat"}, {"ouverte", "open"}, {"ouvert", "open"}, {"fermee", "closed"}, {"ferme", "closed"}, {"cloche", "cowbell"},
        {"tambourin", "tambourine"}, {"cymbale", "cymbal"}, {"grave", "low"}, {"aigue", "high"}, {"aigu", "high"}, {"medium", "mid"}};
    auto swap = [&n](const std::string& from, const std::string& to) {
        for (size_t at = 0; (at = n.find(from, at)) != std::string::npos; at += to.size()) n.replace(at, from.size(), to);
    };
    for (auto& w : W) swap(std::string(" ") + w[0] + " ", std::string(" ") + w[1] + " ");
    swap("bassdrum", "kick"); swap("snr", "snare");
    return n;
}

// La même règle que PrepGroup.places et AlsImport.family dans AblejossLink : changer les deux ensemble.
std::vector<int> places(const std::string& name) {
    const std::string n = plainName(name);
    auto has = [&n](std::initializer_list<const char*> words) {
        for (const char* w : words) if (n.find(w) != std::string::npos) return true;
        return false;
    };
    const bool hi = has({" hi", " ht "}), lo = has({" lo", "floor", " lt "}), mid = has({" mid", " mt "});
    if (has({"bass line", "bassline"})) return {};
    if (has({" hho ", "hihat open", "hi hat open"})) return {3};
    if (has({"vibraslap"})) return {22};
    if (has({"cowbell", " cb "})) return {11, 20};
    if ((has({"open"}) && has({"hat", "hh"})) || has({" oh ", " ohh "}) || (has({" oh"}) && has({"hat"}))) return {3};
    if (has({"hat", " hh", " chh ", " ch "})) return {2};
    if (has({"kick", " bd", "bass drum", " kik"})) return has({"long", "808"}) ? std::vector<int>{13, 0} : std::vector<int>{0, 13};
    if (has({"clap", " cp "})) return {4};
    const std::vector<int> ride = has({"bell", " cup ", "cloche"}) ? std::vector<int>{17} : std::vector<int>{10, 23};
    if (has({" ride"})) return ride;   // « Ride Stick » est une ride, pas un rim shot
    if (has({"rim", "stick", " rs "})) return {5};
    if (has({"snare", " sd", " sn "})) return has({"verb"}) ? std::vector<int>{14, 1} : std::vector<int>{1, 14};
    if (has({"crash", "splash", "china", " cy ", "cymbal"})) return has({"china", "chinese"}) ? std::vector<int>{16} : has({"splash"}) ? std::vector<int>{19} : std::vector<int>{9, 21};
    if (has({"ride", " bell"})) return ride;
    if (has({"timbale"})) return has({" lo"}) ? std::vector<int>{30} : hi ? std::vector<int>{29} : std::vector<int>{29, 30};
    if (has({"tom"}) && !has({" tom", " hitom", " hightom", " lotom", " lowtom", " midtom", " floortom"})) return {};   // « Custom »
    if (has({"tom", " lt ", " mt ", " ht "}))
        return lo ? std::vector<int>{6} : hi || has({" tom 1 "}) ? std::vector<int>{8} : mid ? std::vector<int>{7} : has({" tom 3 "}) ? std::vector<int>{6} : std::vector<int>{7, 6, 8};
    if (has({"conga"})) {
        if (has({"mute"}) || mid) return {26, 27};
        if (lo) return {28};
        return hi || has({"open"}) ? std::vector<int>{27, 26} : std::vector<int>{27, 28, 26};
    }
    if (has({"bongo"})) return lo ? std::vector<int>{25} : hi ? std::vector<int>{24} : std::vector<int>{24, 25};
    if (has({"tamb"})) return {15, 18};
    if (has({"shak", "maraca", "cabasa"})) return {};
    if (has({"clave"})) return {12};
    if (has({"agogo"})) return {31};
    return {};
}

int standardPad(const std::string& name) {
    std::vector<int> p = places(name);
    return p.empty() ? -1 : p[0];
}

std::string create(const std::string& groups, const std::string& raw) {
    std::string name = lib::cleanName(raw), dir = groups + "/" + name, tmp = groups + "/.nouveau";
    if (name.empty() || name[0] == '.') return "Il faut un nom";
    if (lib::exists(dir)) return "« " + name + " » existe déjà";
    Kit k;
    for (int i = 0; i < DrumKit::BANK; i++) { k.pad[i].origin = i; k.pad[i].name = DrumKit::originName(i); }
    for (const char* d : {"/Sons", "/Morceaux", "/Setlists"}) if (!lib::mkdirs(tmp + d)) return "Écriture impossible";
    if (!saveKit(k, tmp) || !lib::renameFile(tmp, dir)) return "Écriture impossible";   // apparaît d'un coup, complet
    return "";
}

std::vector<std::string> list(const std::string& groups) {
    std::vector<std::string> out;
    for (const lib::Entry& e : lib::list(groups, ".rien")) if (e.folder && lib::exists(groups + "/" + e.name + "/DrumSet.txt")) out.push_back(e.name);
    return out;
}

bool usage(const std::string& dir, const std::string& except, int out[PADS]) {
    std::fill(out, out + PADS, 0);
    for (const std::string& rel : lib::listAll(dir + "/Morceaux", ".mpcseq")) {
        if (rel == except) continue;
        std::string text;
        if (!slurp(dir + "/Morceaux/" + rel + ".mpcseq", text)) return false;
        std::istringstream in(text);
        bool here[PADS] = {};
        int track = -1, tick, len, p;
        for (std::string l; std::getline(in, l);)
            if (std::sscanf(l.c_str(), "track %d", &p) == 1) track = p;
            else if (track == 0 && std::sscanf(l.c_str(), "note %d %d %d", &tick, &len, &p) == 3 && p >= 0 && p < PADS) here[p] = true;
        for (int i = 0; i < PADS; i++) out[i] += here[i];
    }
    return true;
}

bool playedPads(const std::string& dir, bool out[PADS]) {
    int n[PADS];
    bool ok = usage(dir, "", n);
    for (int i = 0; i < PADS; i++) out[i] = n[i] > 0;
    return ok;
}

std::string addSound(const std::string& dir, const std::string& name, const std::string& ext, const std::string& bytes) {
    std::string base = lib::cleanName(name), sons = dir + "/Sons/", there;
    if (base.empty()) base = "Son";
    for (const std::string& f : lib::listAll(dir + "/Sons", ext)) {
        struct stat st;   // la taille d'abord : relire tous les sons du groupe pour chaque nouveau serait long
        if (stat((sons + f + ext).c_str(), &st) == 0 && (size_t)st.st_size == bytes.size() && slurp(sons + f + ext, there) && there == bytes) return f + ext;
    }
    for (int i = 1;; i++) {
        std::string f = base + (i > 1 ? " " + std::to_string(i) : "") + ext;
        if (lib::exists(sons + f)) continue;
        return lib::mkdirs(dir + "/Sons") && writeProjectText(bytes, sons + f) ? f : "";
    }
}

int padFor(const Kit& k, const bool played[PADS], const std::string& name) {
    constexpr int B = DrumKit::BANK;
    auto empty = [&](int i) { return !k.pad[i].used() && !played[i]; };
    for (int i : places(name)) if (empty(i)) return i;
    // Banques C et D d'abord : les places de A et B restent pour les instruments à venir.
    for (int i = 2 * B; i < PADS; i++) if (empty(i)) return i;
    for (int i = B; i < 2 * B; i++) if (empty(i)) return i;
    for (int i = 0; i < B; i++) if (empty(i)) return i;
    for (int i = 0; i < PADS; i++) if (k.pad[i].file.empty() && !played[i]) return i;   // plein : un son d'origine que personne ne joue
    return -1;
}
}  // namespace grp

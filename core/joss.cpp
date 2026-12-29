#include "joss.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace joss {

uint64_t hash(const std::string& text) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : text) { h ^= c; h *= 1099511628211ull; }
    return h;
}

namespace {

constexpr int DEFAULT_VEL = 100;

// Les cases d'une séquence : 0 = vide, sinon la vélocité (1..127), comme Pattern.cells dans JossLink.
struct Cells { int v[ROWS][MAX_STEPS] = {}; };

Cells readCells(const Json& seq) {
    Cells c;
    const Json* rows = seq.get("steps");
    const Json* vel = seq.get("velocity");
    if (!rows || !rows->isArr()) return c;
    for (int r = 0; r < ROWS && r < (int)rows->arr.size(); r++) {
        const std::string& line = rows->arr[r].str;
        const Json* vr = vel && vel->isArr() && r < (int)vel->arr.size() && vel->arr[r].isArr() ? &vel->arr[r] : nullptr;
        int k = 0;
        for (int s = 0; s < MAX_STEPS && s < (int)line.size(); s++) {
            char ch = line[s];
            if (ch != 'x' && ch != 'X') continue;
            int v = ch == 'X' ? 127 : DEFAULT_VEL;
            if (vr && k < (int)vr->arr.size() && vr->arr[k].type == Json::NUM) v = (int)std::lround(vr->arr[k].num);
            k++;
            c.v[r][s] = std::clamp(v, 1, 127);
        }
    }
    return c;
}

// Écrit les cases comme JossLink (Pattern.toJson) : jusqu'à la dernière ligne utilisée (au moins 18),
// de 64 « x » ou « . », et les vélocités seulement si l'une d'elles n'est pas celle par défaut.
void writeCells(Json& seq, const Cells& c) {
    Json rows = Json::array();
    bool custom = false;
    int nrows = 18;
    for (int r = ROWS - 1; r >= nrows; r--) {
        bool any = false;
        for (int s = 0; s < MAX_STEPS && !any; s++) any = c.v[r][s] > 0;
        if (any) { nrows = r + 1; break; }
    }
    for (int r = 0; r < nrows; r++) {
        std::string line(MAX_STEPS, '.');
        for (int s = 0; s < MAX_STEPS; s++) if (c.v[r][s] > 0) { line[s] = 'x'; custom = custom || c.v[r][s] != DEFAULT_VEL; }
        rows.arr.push_back(Json::string(line));
    }
    seq.set("steps", rows);
    if (!custom) { seq.erase("velocity"); return; }
    Json vel = Json::array();
    for (int r = 0; r < nrows; r++) {
        Json vr = Json::array();
        for (int s = 0; s < MAX_STEPS; s++) if (c.v[r][s] > 0) vr.arr.push_back(Json::number(c.v[r][s]));
        vel.arr.push_back(vr);
    }
    if (seq.get("velocity")) { seq.set("velocity", vel); return; }
    // Nouvelle clé : juste après « steps », à sa place dans les fichiers du téléphone.
    auto& o = seq.obj;
    auto it = std::find_if(o.begin(), o.end(), [](const std::pair<std::string, Json>& kv) { return kv.first == "steps"; });
    o.insert(it == o.end() ? o.end() : it + 1, {"velocity", vel});
}

// Son d'origine du pad Drums le plus proche d'une note General MIDI (-1 : aucun).
int padForGm(int note) {
    switch (note) {
        case 36: return 0;                       // grosse caisse
        case 38: case 40: return 1;              // caisse claire
        case 42: case 44: return 2;              // charley fermé
        case 46: return 3;                       // charley ouvert
        case 39: return 4;                       // clap
        case 37: return 5;                       // rim
        case 41: case 43: case 45: return 6;     // tom grave
        case 47: case 48: return 7;              // tom médium
        case 50: return 8;                       // tom aigu
        case 49: case 57: return 9;              // crash
        case 51: case 59: return 10;             // ride
        case 56: return 11;                      // cowbell
        case 75: return 12;                      // claves
        case 35: return 13;                      // grosse caisse 2
        case 54: return 15;                      // tambourin
        default: return -1;
    }
}

// Pas par temps d'une séquence ; absent ou inconnu = 4, comme sur le téléphone.
int beatOf(const Json& sq) {
    int b = sq.i("beat", 4);
    return b == 3 || b == 6 || b == 12 ? b : 4;
}

// Pas d'une grille dans une autre, au plus proche.
int regrid(int s, int from, int to) { return (2 * s * to + from) / (2 * from); }

// Lignes que la MPC ne joue pas : elles suivent le changement de grille.
Cells regridCells(const Cells& c, int from, int to) {
    Cells o;
    for (int r = 0; r < ROWS; r++)
        for (int s = 0; s < MAX_STEPS; s++) {
            int k = regrid(s, from, to);
            if (c.v[r][s] && k < MAX_STEPS) o.v[r][k] = std::max(o.v[r][k], c.v[r][s]);
        }
    return o;
}

// Lignes Basse et Synthé du téléphone : [[pas, longueur, note, vélocité, drapeaux], …], comptées en pas.
const char* const MELODY[2] = {"bass", "synth"};
void regridMelody(Json& sq, int from, int to) {
    for (const char* key : MELODY) {
        Json* m = sq.get(key);
        if (!m || !m->isArr()) continue;
        std::vector<Json> out;
        for (Json n : m->arr) {
            if (!n.isArr() || n.arr.size() < 3) continue;
            int s = (int)n.arr[0].num, k = regrid(s, from, to), end = regrid(s + (int)n.arr[1].num, from, to);
            if (k >= MAX_STEPS) continue;
            n.arr[0] = Json::number(k);
            n.arr[1] = Json::number(std::max(1, end - k));
            // même note au même pas : la plus forte reste
            auto it = std::find_if(out.begin(), out.end(), [&](const Json& o) { return o.arr[0].num == k && o.arr[2].num == n.arr[2].num; });
            double v = n.arr.size() > 3 ? n.arr[3].num : DEFAULT_VEL;
            if (it == out.end()) out.push_back(n);
            else if (v > (it->arr.size() > 3 ? it->arr[3].num : DEFAULT_VEL)) *it = n;
        }
        std::stable_sort(out.begin(), out.end(), [](const Json& a, const Json& b) {
            return a.arr[0].num != b.arr[0].num ? a.arr[0].num < b.arr[0].num : a.arr[2].num < b.arr[2].num;
        });
        if (out.empty()) sq.erase(key);
        else m->arr = out;
    }
}

const Json* sequences(const Json& j) {
    const Json* s = j.get("sequences");
    return s && s->isArr() ? s : nullptr;
}

}  // namespace

namespace {
// Lignes jouées au moins une fois, puis celles qui ont un sample : chacune reçoit un pad. Une ligne
// sans sample garde le son de la MPC qui lui ressemble (ride, cowbell…), sur son pad.
// row peut arriver déjà rempli (pads imposés) : seuls les pads libres sont donnés.
template <class SampleOf, class NoteOf>
void placeRows(const bool* used, SampleOf sampleOf, NoteOf noteOf, int row[JOSS_PADS]) {
    auto placed = [&](int r) { for (int p = 0; p < JOSS_PADS; p++) if (row[p] == r) return true; return false; };
    auto place = [&](int r) { for (int p = 0; p < JOSS_PADS; p++) if (row[p] < 0) { row[p] = r; return; } };
    // DrumSet : chaque son sur le pad écrit dans son nom, joué ou non
    for (int r = 0; r < ROWS; r++) {
        int p = drumSetPad(sampleOf(r));
        if (p >= 0 && row[p] < 0 && !placed(r)) row[p] = r;
    }
    for (int r = 0; r < ROWS; r++) {
        if (!used[r] || !sampleOf(r).empty() || placed(r)) continue;
        int p = padForGm(noteOf(r));
        if (p >= 0 && row[p] < 0) row[p] = r;
    }
    for (int r = 0; r < ROWS; r++) if (used[r] && !placed(r)) place(r);
    for (int r = 0; r < ROWS; r++) if (!used[r] && !placed(r) && !sampleOf(r).empty()) place(r);
}

const Json* instrumentOf(const Json& j, int r) {
    const Json* kit = j.get("kit");
    const Json* ins = kit ? kit->get("instruments") : nullptr;
    return ins && ins->isArr() && r < (int)ins->arr.size() ? &ins->arr[r] : nullptr;
}
}  // namespace

bool hasMelody(const Json& j, int scene) {
    const Json* s = sequences(j);
    if (!s || scene < 0 || scene >= (int)s->arr.size()) return false;
    for (const char* key : MELODY) {
        const Json* m = s->arr[scene].get(key);
        if (m && m->isArr() && !m->arr.empty()) return true;
    }
    return false;
}

bool melodyMoved(const Json& before, const Json& after) {
    const Json *a = sequences(before), *b = sequences(after);
    if (!a || !b) return false;
    for (size_t i = 0; i < a->arr.size() && i < b->arr.size(); i++)
        if (hasMelody(before, (int)i) && beatOf(a->arr[i]) != beatOf(b->arr[i])) return true;
    return false;
}

std::string drumSetOf(const Json& j) {
    std::string set;
    for (int r = 0; r < ROWS; r++) if (const Json* in = instrumentOf(j, r)) if (drumSetPad(in->s("sample"), &set) == r) return set;
    return std::string();
}

int padLayout(const std::vector<const Json*>& songs, int row[JOSS_PADS]) {
    bool used[ROWS] = {};
    for (const Json* j : songs) {
        const Json* seqs = j ? sequences(*j) : nullptr;
        if (!seqs) continue;
        for (const Json& sq : seqs->arr) {
            Cells c = readCells(sq);
            for (int r = 0; r < ROWS; r++) for (int s = 0; s < MAX_STEPS && !used[r]; s++) used[r] = c.v[r][s] > 0;
        }
    }
    auto sampleOf = [&](int r) {   // un son de DrumSet d'abord : il impose son pad à toute la setlist
        for (const Json* j : songs) if (const Json* in = j ? instrumentOf(*j, r) : nullptr) if (drumSetPad(in->s("sample")) >= 0) return in->s("sample");
        for (const Json* j : songs) if (const Json* in = j ? instrumentOf(*j, r) : nullptr) if (!in->s("sample").empty()) return in->s("sample");
        return std::string();
    };
    auto noteOf = [&](int r) {
        for (const Json* j : songs) if (const Json* in = j ? instrumentOf(*j, r) : nullptr) return in->i("note", -1);
        return -1;
    };
    for (int p = 0; p < JOSS_PADS; p++) row[p] = -1;
    bool onlyUsed[ROWS];
    int n = 0;
    for (int r = 0; r < ROWS; r++) { onlyUsed[r] = used[r]; n += used[r]; }
    // seulement les lignes jouées : un pad n'est pas pris par un son qu'aucun morceau ne joue
    placeRows(onlyUsed, sampleOf, noteOf, row);
    for (int p = 0; p < JOSS_PADS; p++) if (row[p] >= 0 && !used[row[p]] && drumSetPad(sampleOf(row[p])) != p) row[p] = -1;
    return n;
}

void readFollow(const Json& j, Song& song) {
    const Json* seqs = sequences(j);
    if (!seqs) return;
    for (int i = 0; i < (int)seqs->arr.size() && i < MAX_SCENES; i++) {
        song.sceneRepeat[i] = std::clamp(seqs->arr[i].i("repeat", 0), 0, (int)Song::MAX_REPEAT);
        song.sceneFollow[i] = std::clamp(seqs->arr[i].i("follow", -1), -1, MAX_SCENES - 1);
    }
    song.jossFollow = true;
}

bool toSong(const Json& j, Song& song, const std::string& sonsDir, std::vector<SampleRef>& samples, const int* fixed) {
    const Json* seqs = sequences(j);
    const Json* kit = j.get("kit");
    const Json* ins = kit ? kit->get("instruments") : nullptr;
    if (!j.isObj() || !seqs) return false;
    int nseq = std::min((int)seqs->arr.size(), MAX_SCENES);
    std::vector<Cells> cells;
    for (int i = 0; i < nseq; i++) cells.push_back(readCells(seqs->arr[i]));

    // Lignes jouées au moins une fois, puis celles qui ont un sample : chacune reçoit un pad.
    auto instrument = [&](int r) -> const Json* { return ins && ins->isArr() && r < (int)ins->arr.size() ? &ins->arr[r] : nullptr; };
    auto sampleOf = [&](int r) { const Json* in = instrument(r); return in ? in->s("sample") : std::string(); };
    bool used[ROWS] = {};
    for (const Cells& c : cells) for (int r = 0; r < ROWS; r++) for (int s = 0; s < MAX_STEPS; s++) used[r] = used[r] || c.v[r][s] > 0;
    int row[JOSS_PADS];
    for (int p = 0; p < JOSS_PADS; p++) row[p] = fixed ? fixed[p] : -1;
    if (fixed) {   // pads de la setlist : les autres pads restent libres pour ce que ce morceau joue en plus
        bool extra[ROWS] = {};
        for (int r = 0; r < ROWS; r++) extra[r] = used[r];
        placeRows(extra, [&](int) { return std::string(); }, [&](int r) { const Json* in = instrument(r); return in ? in->i("note", -1) : -1; }, row);
    } else {
        placeRows(used, sampleOf, [&](int r) { const Json* in = instrument(r); return in ? in->i("note", -1) : -1; }, row);
    }

    song.jossRows = ROWS;
    song.jossBanks = true;
    song.jossSet = drumSetOf(j);
    song.bpm = (float)std::clamp(j.d("bpm", 120), 40.0, 250.0);
    song.sigNum = 4; song.sigDen = 4;
    song.scenes = std::max(nseq, NSCENES);
    readFollow(j, song);
    Track& tr = song.tracks[0];
    for (Clip& c : tr.clips) c = Clip();
    for (int i = 0; i < nseq; i++) {
        const Json& sq = seqs->arr[i];
        Clip& c = tr.clips[i];
        c.exists = true;
        c.name = sq.s("name", "Séquence " + std::to_string(i + 1));
        // « beat » : pas par temps (4 binaire, 3 triolets de croches, 6 triolets de doubles)
        // et 12 (les deux mélangés)
        c.grid = PPQ / beatOf(sq);
        c.len = std::clamp(sq.i("length", 16), 1, MAX_STEPS) * c.grid;
        for (int p = 0; p < JOSS_PADS; p++) {
            if (row[p] < 0) continue;
            for (int s = 0; s < MAX_STEPS; s++)
                if (int v = cells[i].v[row[p]][s]) { Note n; n.tick = s * c.grid; n.len = c.grid; n.pitch = p; n.vel = v; c.notes.push_back(n); }
        }
        std::sort(c.notes.begin(), c.notes.end(), [](const Note& a, const Note& b) { return a.tick != b.tick ? a.tick < b.tick : a.pitch < b.pitch; });
    }
    song.arrangement.clear();
    if (const Json* arr = j.get("arrangement"))
        for (const Json& v : arr->arr) if (v.type == Json::NUM && v.num >= 0 && v.num < nseq) song.arrangement.push_back((int)v.num);

    // Piste audio : les sons gardent leur chemin ; l'appelant les charge.
    song.audio.clear();
    if (const Json* au = j.get("audio"))
        for (const Json& c : au->arr) {
            std::string f = c.s("file");
            if (f.empty()) continue;
            Song::AudioClip a;
            a.path = sonsDir + "/" + f;
            a.step = std::max(0, c.i("start", 0));
            a.gainDb = std::clamp(c.i("gainDb", 0), -40, 12);
            song.audio.push_back(a);
        }
    song.audioDb = std::clamp(j.i("audioLevel", 0), -40, 12);
    const Json* lv0 = nseq > 0 ? seqs->arr[0].get("levelsDb") : nullptr;
    DrumKit* dk = dynamic_cast<DrumKit*>(tr.inst.get());
    samples.clear();
    for (int p = 0; p < JOSS_PADS; p++) {
        song.jossRow[p] = row[p];
        std::string smp = row[p] >= 0 ? sampleOf(row[p]) : "";
        samples.push_back({0, p, smp.empty() ? "" : sonsDir + "/" + smp});
        if (dk) {
            int db = row[p] >= 0 && lv0 && row[p] < (int)lv0->arr.size() ? (int)std::lround(lv0->arr[row[p]].num) : 0;
            dk->levelDb[p] = std::clamp(db, (int)DrumKit::LEVEL_MIN_DB, (int)DrumKit::LEVEL_MAX_DB);
        }
    }
    return true;
}

std::string fromSong(const Json& original, const Song& song) {
    Json j = original;
    Json* seqs = j.get("sequences");
    if (!j.isObj() || !seqs || !seqs->isArr()) return original.dump();
    const Track& tr = song.tracks[0];
    const DrumKit* dk = dynamic_cast<const DrumKit*>(tr.inst.get());

    // Tempo : celui du morceau, et celui des séquences qui suivaient le tempo du morceau.
    int oldBpm = original.i("bpm", 120), bpm = (int)std::lround(song.bpm);
    if (bpm != oldBpm) {
        j.set("bpm", Json::number(bpm));
        for (Json& sq : seqs->arr) if (sq.i("bpm", oldBpm) == oldBpm && sq.get("bpm")) sq.set("bpm", Json::number(bpm));
    }

    // Niveaux : un pad réglé autrement sur la MPC donne ce niveau à sa ligne dans toutes les séquences.
    const Json* lv0 = !original.get("sequences")->arr.empty() ? original.get("sequences")->arr[0].get("levelsDb") : nullptr;
    int levelSet[ROWS];
    for (int& l : levelSet) l = 1000;
    if (dk)
        for (int p = 0; p < JOSS_PADS; p++) {
            int r = song.jossRow[p];
            if (r < 0 || r >= ROWS) continue;
            int was = lv0 && r < (int)lv0->arr.size() ? (int)std::lround(lv0->arr[r].num) : 0;
            if (dk->levelDb[p] != was) levelSet[r] = dk->levelDb[p];
        }

    // Scènes supprimées sur la MPC : les séquences en trop disparaissent (l'import donne au moins une scène par séquence).
    if (song.scenes < (int)seqs->arr.size()) seqs->arr.resize(std::max(1, song.scenes));
    // Dernière scène avec un clip Drums : les séquences manquantes sont ajoutées.
    int last = (int)seqs->arr.size() - 1;
    for (int s = 0; s < std::min(song.scenes, MAX_SCENES); s++) if (tr.clips[s].exists && s > last) last = s;
    for (int s = 0; s <= last; s++) {
        const Clip& c = tr.clips[s];
        bool isNew = s >= (int)seqs->arr.size();
        if (isNew) {
            Json sq = Json::object();
            sq.set("name", Json::string(c.exists && !c.name.empty() ? c.name : "Séquence " + std::to_string(s + 1)));
            sq.set("bpm", Json::number(bpm));
            sq.set("length", Json::number(c.exists ? std::clamp(c.len / c.grid, 1, MAX_STEPS) : 16));
            Json lv = Json::array();
            for (int r = 0; r < ROWS; r++) lv.arr.push_back(Json::number(0));
            sq.set("levelsDb", lv);
            sq.set("steps", Json::array());
            seqs->arr.push_back(sq);
        }
        Json& sq = seqs->arr[s];
        int oldBeat = beatOf(sq);
        if (c.exists) {
            if (!c.name.empty() && sq.s("name") != c.name) sq.set("name", Json::string(c.name));
            int len = std::clamp(c.len / c.grid, 1, MAX_STEPS);
            if (sq.i("length", 16) != len) sq.set("length", Json::number(len));
            int beat = PPQ / c.grid;   // grille : 4 (binaire), 3 ou 6 (ternaire), 12 (mélange) ; « beat » absent = 4
            if (oldBeat != beat) {
                sq.set("beat", Json::number(beat));
                if (!isNew) regridMelody(sq, oldBeat, beat);
            }
        }
        // Les lignes jouées par la MPC sont refaites d'après le clip ; les autres restent telles quelles.
        Cells cells = readCells(sq), before = cells;
        if (beatOf(sq) != oldBeat) cells = regridCells(cells, oldBeat, beatOf(sq));
        for (int p = 0; p < JOSS_PADS; p++) {
            int r = song.jossRow[p];
            if (r >= 0 && r < ROWS) for (int k = 0; k < MAX_STEPS; k++) cells.v[r][k] = 0;
        }
        if (c.exists)
            for (const Note& n : c.notes) {
                int p = n.pitch;
                if (p < 0 || p >= JOSS_PADS) continue;
                int r = song.jossRow[p];
                if (r < 0 || r >= ROWS || n.tick < 0 || n.tick >= c.len) continue;
                int k = (n.tick + c.grid / 2) / c.grid;
                if (k >= MAX_STEPS) continue;
                cells.v[r][k] = std::max(cells.v[r][k], std::clamp(n.vel, 1, 127));
            }
        if (isNew || std::memcmp(cells.v, before.v, sizeof cells.v) != 0) writeCells(sq, cells);
        // Enchaînement changé sur la MPC
        if (song.jossFollow) {
            int n = song.sceneRepeat[s], f = song.sceneFollow[s];
            int n0 = std::max(0, sq.i("repeat", 0)), f0 = std::max(-1, sq.i("follow", -1));
            if (n != std::min(n0, (int)Song::MAX_REPEAT) || (n > 0 && f != std::min(f0, MAX_SCENES - 1))) {
                if (n > 0) { sq.set("repeat", Json::number(n)); sq.set("follow", Json::number(f)); }
                else { sq.erase("repeat"); sq.erase("follow"); }
            }
        }
        // Niveaux changés sur la MPC
        Json* lv = sq.get("levelsDb");
        if (lv && lv->isArr())
            for (int r = 0; r < ROWS && r < (int)lv->arr.size(); r++)
                if (levelSet[r] != 1000 && (int)std::lround(lv->arr[r].num) != levelSet[r]) lv->arr[r] = Json::number(levelSet[r]);
    }

    const int nSeqs = (int)seqs->arr.size();   // seqs ne vaut plus rien dès qu'une clé est ajoutée à j
    // Piste audio : réécrite seulement si elle a changé sur la MPC (les sons de JossLink/Sons seulement,
    // un sample de la MPC n'existe pas sur le téléphone).
    {
        Json au = Json::array();
        for (const Song::AudioClip& c : song.audio) {
            size_t k = c.path.rfind("/Sons/");
            if (k == std::string::npos) continue;
            Json o = Json::object();
            o.set("file", Json::string(c.path.substr(k + 6)));
            o.set("start", Json::number(c.step));
            o.set("gainDb", Json::number(c.gainDb));
            au.arr.push_back(o);
        }
        const Json* was = original.get("audio");
        if (au.dump() != (was ? was->dump() : Json::array().dump())) {
            if (au.arr.empty()) j.erase("audio");
            else j.set("audio", au);
        }
    }
    // Niveau de toute la piste audio (absent = 0 dB).
    if (std::clamp(original.i("audioLevel", 0), -40, 12) != song.audioDb) {
        if (song.audioDb) j.set("audioLevel", Json::number(song.audioDb));
        else j.erase("audioLevel");
    }
    // Arrangement : réécrit seulement s'il a changé.
    std::vector<int> was;
    if (const Json* arr = original.get("arrangement"))
        for (const Json& v : arr->arr) if (v.type == Json::NUM) was.push_back((int)v.num);
    if (was != song.arrangement) {
        Json arr = Json::array();
        for (int s : song.arrangement) if (s >= 0 && s < nSeqs) arr.arr.push_back(Json::number(s));
        j.set("arrangement", arr);
    }
    return j.dump();
}

}  // namespace joss

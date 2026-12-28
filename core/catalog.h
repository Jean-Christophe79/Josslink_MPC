// Catalogue des samples : instrument et style lus dans les noms, puissance, couleur, durée et attaque
// mesurées dans le son. Tout se fait dans un fil de fond, à l'arrêt seulement, une fois par fichier.
#pragma once
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "sample.h"

namespace cat {

const int BANDS = 12, ENV = 6;

// Ce qui est mesuré (les 3 premières secondes suffisent pour un son de batterie).
struct Features {
    float dur = 0;       // durée du fichier, s
    float loud = -90;    // puissance : le passage de 100 ms le plus fort, comme l'oreille l'entend, dB
    float bright = 0;    // couleur : hauteur moyenne du spectre, en octaves au-dessus de 20 Hz
    float punch = 0;     // attaque : grand = claquante
    float decay = 0;     // durée utile (jusqu'à -30 dB du maximum), s
    float flat = 0;      // 0 = note, 1 = bruit
    float band[BANDS] = {};   // spectre, dB sous la bande la plus forte
    float env[ENV] = {};      // forme dans le temps, dB sous le maximum
};
Features analyze(const float* mono, size_t n, float sr, float dur);
Features analyze(const Sample& s);
bool analyzeFile(const std::string& path, Features& f);   // WAV : lit seulement le début
float distance(const Features& a, const Features& b);     // 0 = pareil ; la puissance ne compte pas

int instrumentCount();
const char* instrumentName(int i);     // le dernier : « Autre »
int styleCount();
const char* styleName(int i);          // le dernier : « Sans style »
void classify(const std::string& relPath, int& inst, int& style);
std::string folderFor(int inst);       // le dossier d'une catégorie, dans « Mes samples »

struct Item {
    std::string path;
    long long size = 0, mtime = 0;
    int inst = 0, style = 0;
    int state = 0;        // 0 à analyser, 1 analysé, 2 illisible ou trop long
    bool here = true;     // son dossier est là (carte SD présente)
    Features f;
};

enum Sort { S_LOUD = 0, S_SOFT, S_BRIGHT, S_DARK, S_SHORT, S_NAME, S_COUNT };
struct Filter {
    int inst = -1, style = -1;                   // -1 : tous
    int loud = 0, bright = 0, len = 0, punch = 0;   // 0 : tous, sinon 1, 2, 3 (tiers des sons trouvés)
    int sort = S_LOUD;
    std::string words;
};
struct Row { std::string path; int inst = 0, style = 0; bool done = false; float loud = 0, decay = 0, far = 0; };

class Catalog {
public:
    ~Catalog() { stop(); }
    void start(const std::string& file, const std::vector<std::string>& roots);
    void stop();
    void setBusy(bool b) { busy_ = b; }   // la MPC joue : l'analyse attend
    void rescan();                         // de nouveaux fichiers ?
    bool running() const { return started_; }
    bool working() const { return working_; }
    void progress(int& done, int& total) const;
    std::vector<Row> query(const Filter& f) const;
    std::vector<Row> nearTo(const Features& target, const std::string& self, int inst, size_t max) const;
    bool features(const std::string& path, Features& out) const;
    void counts(std::vector<int>& inst, std::vector<int>& style) const;
private:
    void run();
    void load();
    void save();
    void scan();
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::vector<Item> items_;
    std::string file_;
    std::vector<std::string> roots_;
    std::thread th_;
    std::atomic<bool> quit_{false}, busy_{false}, scan_{true}, working_{false};
    bool started_ = false;
};

}  // namespace cat

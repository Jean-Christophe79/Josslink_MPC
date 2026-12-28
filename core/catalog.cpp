#include "catalog.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sched.h>
#include <sys/resource.h>
#endif

namespace cat {

// ---------------------------------------------------------------- noms → instrument, style

namespace {
enum Inst { KICK, SNARE, CLAP, RIM, HH_CL, HH_OP, TOM, CRASH, RIDE, CYMBAL, COWBELL, CONGA, SHAKER, TAMB, PERC,
            BASS, GUITAR, KEYS, SYNTH, STRINGS, BRASS, WIND, VOICE, HIT, FX, LOOP, OTHER, NINST };
const char* const INST[NINST] = {"Kick", "Snare", "Clap", "Rim", "HH fermé", "HH ouvert", "Tom", "Crash", "Ride", "Cymbale",
    "Cowbell", "Conga / Bongo", "Shaker", "Tambourin", "Percus", "Basse", "Guitare", "Claviers", "Synthé", "Cordes", "Cuivres",
    "Flûte / Vent", "Voix", "Accord / Hit", "Effets", "Boucle", "Autre"};

// Mots entiers (après découpage « PSC3HatOp » → psc 3 hat op). L'ordre compte : le premier trouvé gagne.
struct Word { const char* w; int inst; };
const Word WORDS[] = {
    {"kick", KICK}, {"kicks", KICK}, {"kik", KICK}, {"kck", KICK}, {"kk", KICK}, {"bd", KICK}, {"bassdrum", KICK}, {"grosse", KICK},
    {"rim", RIM}, {"rims", RIM}, {"rimshot", RIM}, {"sidestick", RIM}, {"stick", RIM}, {"xstick", RIM},
    {"snare", SNARE}, {"snares", SNARE}, {"snr", SNARE}, {"sn", SNARE}, {"sd", SNARE}, {"caisse", SNARE},
    {"clap", CLAP}, {"claps", CLAP}, {"clp", CLAP}, {"snap", CLAP}, {"snaps", CLAP}, {"snp", CLAP},
    {"hihat", HH_CL}, {"hihats", HH_CL}, {"hat", HH_CL}, {"hats", HH_CL}, {"hh", HH_CL}, {"charley", HH_CL}, {"charleston", HH_CL}, {"ohh", HH_OP}, {"chh", HH_CL}, {"oh", HH_OP}, {"ch", HH_CL},
    {"tom", TOM}, {"toms", TOM}, {"crash", CRASH}, {"crsh", CRASH}, {"crs", CRASH}, {"splash", CRASH}, {"china", CRASH}, {"ride", RIDE}, {"rde", RIDE},
    {"cowbell", COWBELL}, {"cowb", COWBELL}, {"cowbl", COWBELL},
    {"cymbal", CYMBAL}, {"cymbals", CYMBAL}, {"cym", CYMBAL}, {"cymb", CYMBAL},
    {"conga", CONGA}, {"congas", CONGA}, {"cong", CONGA}, {"cnga", CONGA}, {"cng", CONGA}, {"bongo", CONGA}, {"bongos", CONGA}, {"bng", CONGA}, {"djembe", CONGA}, {"timbale", CONGA}, {"timbales", CONGA},
    {"shaker", SHAKER}, {"shakers", SHAKER}, {"shak", SHAKER}, {"shk", SHAKER}, {"shkr", SHAKER}, {"shake", SHAKER}, {"maraca", SHAKER}, {"maracas", SHAKER}, {"cabasa", SHAKER},
    {"tamb", TAMB}, {"tmb", TAMB}, {"tambourine", TAMB}, {"tambourin", TAMB}, {"tambo", TAMB}, {"tam", TAMB},
    {"block", PERC}, {"woodblock", PERC}, {"wood", PERC}, {"triangle", PERC}, {"tri", PERC}, {"claves", PERC}, {"clave", PERC}, {"guiro", PERC}, {"agogo", PERC}, {"gong", PERC}, {"timpani", PERC}, {"bell", PERC}, {"bells", PERC}, {"tabla", PERC}, {"udu", PERC},
    {"bass", BASS}, {"bas", BASS}, {"bss", BASS}, {"808", BASS}, {"sub", BASS}, {"basse", BASS},
    {"guitar", GUITAR}, {"guitare", GUITAR}, {"guit", GUITAR}, {"gtr", GUITAR}, {"gt", GUITAR}, {"strat", GUITAR}, {"ukulele", GUITAR}, {"saz", GUITAR}, {"flmnco", GUITAR}, {"flamenco", GUITAR}, {"banjo", GUITAR}, {"sitar", GUITAR},
    {"piano", KEYS}, {"pno", KEYS}, {"pian", KEYS}, {"keys", KEYS}, {"key", KEYS}, {"rhodes", KEYS}, {"rhds", KEYS}, {"organ", KEYS}, {"org", KEYS}, {"clav", KEYS}, {"wurli", KEYS}, {"ep", KEYS}, {"harpsichord", KEYS}, {"marimba", KEYS}, {"vibes", KEYS}, {"accordion", KEYS},
    {"string", STRINGS}, {"strings", STRINGS}, {"str", STRINGS}, {"strg", STRINGS}, {"violin", STRINGS}, {"vln", STRINGS}, {"cello", STRINGS}, {"viola", STRINGS}, {"harp", STRINGS}, {"orch", STRINGS}, {"pizz", STRINGS},
    {"brass", BRASS}, {"brs", BRASS}, {"horn", BRASS}, {"horns", BRASS}, {"trumpet", BRASS}, {"trombone", BRASS}, {"tuba", BRASS}, {"trpt", BRASS},
    {"flute", WIND}, {"flt", WIND}, {"sax", WIND}, {"clarinet", WIND}, {"oboe", WIND}, {"wind", WIND},
    {"vocal", VOICE}, {"vocals", VOICE}, {"vox", VOICE}, {"voc", VOICE}, {"voice", VOICE}, {"choir", VOICE}, {"chr", VOICE}, {"talkbox", VOICE}, {"voix", VOICE}, {"chant", VOICE},
    {"synth", SYNTH}, {"syn", SYNTH}, {"synths", SYNTH}, {"lead", SYNTH}, {"ld", SYNTH}, {"pad", SYNTH}, {"pads", SYNTH}, {"pluck", SYNTH}, {"plk", SYNTH}, {"arp", SYNTH}, {"massive", SYNTH}, {"saw", SYNTH}, {"wobble", SYNTH},
};
// Familles : prises seulement si rien de plus précis n'est trouvé.
const Word GENERIC[] = {{"perc", PERC}, {"percs", PERC}, {"prc", PERC}, {"percussion", PERC}, {"stab", HIT}, {"hits", HIT}, {"hit", HIT}, {"chord", HIT}, {"chd", HIT}, {"melodic", SYNTH}, {"inst", OTHER}};
const char* const FX_WORDS[] = {"sfx", "fx", "transition", "transitions", "scratch", "scratches", "fall", "falls", "rise", "rises", "riser", "sweep", "impact", "noise", "gun", "fusil", "shot"};
const char* const LOOP_WORDS[] = {"loop", "loops", "lp", "lps", "clips", "break", "breaks", "groove"};

struct Style { const char* name; const char* keys; };   // mots collés, séparés par des espaces
const Style STYLES[] = {
    {"Acoustic", "acoustic acoustique"}, {"Ballad", "ballad ballade"}, {"Chill Trap", "chilltrap chilledtrap"}, {"Deep House", "deephouse"}, {"Disco", "disco"},
    {"Drum & Bass", "dnb drumandbass"}, {"Dubstep", "dubstep"}, {"EDM", "edm"}, {"Funk", "funk funky"}, {"Future Bass", "futurebass"}, {"Future House", "futurehouse"},
    {"Hip-Hop", "hiphop"}, {"House", "house"}, {"Jazz", "jazz jazzy"}, {"Latin", "latin flamenco"}, {"Metal", "metal"}, {"Old Skool", "oldskool oldschool olskool"}, {"Organic House", "organichouse"},
    {"Pop", "pop"}, {"Punk", "punk"}, {"R&B", "rnb"}, {"Reggae / Dub", "reggae dub"}, {"Rock", "rock"}, {"Soul", "soul"}, {"Tech House", "techhouse"}, {"Techno", "techno"},
    {"Trap", "trap"}, {"Urban", "urban"}, {"Vintage", "vintage"}, {"Sans style", ""}};
const int NSTYLE = sizeof STYLES / sizeof STYLES[0];

std::string low(std::string s) { for (char& c : s) if ((unsigned char)c < 128) c = (char)std::tolower((unsigned char)c); return s; }
bool isUp(char c) { return c >= 'A' && c <= 'Z'; }
bool isLo(char c) { return (c >= 'a' && c <= 'z') || (unsigned char)c >= 128; }
bool isDi(char c) { return c >= '0' && c <= '9'; }

// camel : découpe aussi « HatOp », « HHCl2 »
std::vector<std::string> words(const std::string& s, bool camel) {
    std::vector<std::string> out;
    std::string w;
    auto flush = [&]() { if (!w.empty()) out.push_back(low(w)); w.clear(); };
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (!isUp(c) && !isLo(c) && !isDi(c)) { flush(); continue; }
        if (camel && !w.empty()) {
            char p = s[i - 1];
            if ((isLo(p) && isUp(c)) || (isDi(p) != isDi(c)) || (isUp(p) && isUp(c) && i + 1 < s.size() && isLo(s[i + 1]))) flush();
        }
        w += c;
    }
    flush();
    return out;
}
bool has(const std::vector<std::string>& v, const char* w) { return std::find(v.begin(), v.end(), w) != v.end(); }
template <size_t N> bool hasAny(const std::vector<std::string>& v, const char* const (&list)[N]) {
    for (const char* w : list) if (has(v, w)) return true;
    return false;
}
int specific(const std::vector<std::string>& v) {
    for (size_t i = 0; i + 1 < v.size(); i++) {   // en deux mots
        if (v[i] == "hi" && (v[i + 1] == "hat" || v[i + 1] == "hats")) return HH_CL;
        if (v[i] == "cow" && v[i + 1] == "bell") return COWBELL;
        if (v[i] == "bass" && v[i + 1] == "drum") return KICK;
        if (v[i] == "side" && v[i + 1] == "stick") return RIM;
    }
    for (const Word& w : WORDS) if (has(v, w.w)) return w.inst;
    return -1;
}
int hatKind(const std::vector<std::string>& v, int inst) {
    if (inst != HH_CL) return inst;
    for (const char* w : {"op", "open", "opn", "ouvert", "o", "ohh", "hho", "hop"}) if (has(v, w)) return HH_OP;
    return HH_CL;
}
std::string fileStem(const std::string& path) {
    size_t a = path.rfind('/');
    std::string t = a == std::string::npos ? path : path.substr(a + 1);
    size_t d = t.rfind('.');
    return d == std::string::npos || d == 0 ? t : t.substr(0, d);
}
int styleOf(const std::vector<std::string>& v) {
    auto match = [&](const std::string& s) {
        for (int i = 0; i < NSTYLE - 1; i++) {
            std::string k = std::string(" ") + STYLES[i].keys + " ";
            if (k.find(" " + s + " ") != std::string::npos) return i;
        }
        return -1;
    };
    for (size_t i = 0; i < v.size(); i++) {   // deux mots collés d'abord (« Deep House »)
        if (i + 1 < v.size()) if (int s = match(v[i] + v[i + 1]); s >= 0) return s;
        if (int s = match(v[i]); s >= 0) return s;
    }
    return -1;
}
}  // namespace

int instrumentCount() { return NINST; }
const char* instrumentName(int i) { return i >= 0 && i < NINST ? INST[i] : ""; }
int styleCount() { return NSTYLE; }
const char* styleName(int i) { return i >= 0 && i < NSTYLE ? STYLES[i].name : ""; }

std::string folderFor(int i) {
    std::string n = instrumentName(i);
    for (char& c : n) if (c == '/' || c == ':') c = '-';
    return n;
}

void classify(const std::string& path, int& inst, int& style) {
    std::string name = fileStem(path);
    std::vector<std::string> plain = words(name, false), fine = words(name, true);
    // « Style-Instrument-Nom » : le deuxième morceau dit l'instrument, le premier le style.
    std::vector<std::string> field;
    size_t a = name.find('-'), b = a == std::string::npos ? a : name.find('-', a + 1);
    if (b != std::string::npos) field = words(name.substr(a + 1, b - a - 1), true);
    inst = -1;
    if (hasAny(fine, LOOP_WORDS)) inst = LOOP;
    else if (hasAny(fine, FX_WORDS)) inst = FX;
    else if (!plain.empty() && (plain[0] == "vocal" || plain[0] == "vocals" || plain[0] == "talkbox")) inst = VOICE;   // la suite est une parole
    if (inst < 0) inst = specific(field);
    if (inst < 0) inst = specific(plain);
    if (inst < 0) inst = specific(fine);
    if (inst < 0) {   // collé en minuscules ou majuscules : « YTGCONGA1X03 »
        std::string all;
        for (auto& w : plain) all += w + " ";
        for (const Word& w : WORDS) if (std::strlen(w.w) >= 5 && all.find(w.w) != std::string::npos) { inst = w.inst; break; }
    }
    for (const Word& w : GENERIC) if (inst < 0 && has(fine, w.w)) inst = w.inst;
    std::vector<std::string> dirs;   // les dossiers, du plus proche au plus lointain
    for (size_t e = path.rfind('/'); e != std::string::npos && e > 0 && dirs.size() < 3;) {
        size_t s = path.rfind('/', e - 1);
        dirs.push_back(path.substr(s == std::string::npos ? 0 : s + 1, e - (s == std::string::npos ? 0 : s + 1)));
        e = s;
    }
    for (auto& d : dirs) if (inst < 0 && d.find("[ProjectData]") == std::string::npos) inst = specific(words(d, true));
    if (inst < 0) inst = OTHER;
    inst = hatKind(fine, inst);
    if (inst == CYMBAL) {
        if (has(fine, "crash") || has(fine, "crs") || has(fine, "crsh")) inst = CRASH;
        else if (has(fine, "ride") || has(fine, "rd") || has(fine, "rde")) inst = RIDE;
    }
    style = a == std::string::npos ? -1 : styleOf(words(name.substr(0, a), false));
    if (style < 0) style = styleOf(plain);
    for (auto& d : dirs) if (style < 0) style = styleOf(words(d, false));
    if (style < 0) style = NSTYLE - 1;
    if (dirs.size() == 1 || (dirs.size() == 2 && dirs[1].empty()))   // rangé par l'utilisateur : son choix passe avant le nom
        for (int i = 0; i < NINST; i++) if (dirs[0] == folderFor(i)) inst = i;
}

// ---------------------------------------------------------------- mesures

namespace {
void fft(std::vector<std::complex<float>>& a) {
    size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; i++) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        float ang = -2.f * (float)M_PI / len;
        std::vector<std::complex<float>> w(len / 2);
        for (size_t k = 0; k < len / 2; k++) w[k] = std::polar(1.f, ang * k);
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; k++) {
                auto u = a[i + k], v = a[i + k + len / 2] * w[k];
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
            }
    }
}
struct Biquad {
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    double run(double x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
Biquad highShelf(double sr, double f, double db) {
    double A = std::pow(10, db / 40), w = 2 * M_PI * f / sr, c = std::cos(w), al = std::sin(w) / 2 * std::sqrt(2.0), r = 2 * std::sqrt(A) * al;
    double a0 = (A + 1) - (A - 1) * c + r;
    return {A * ((A + 1) + (A - 1) * c + r) / a0, -2 * A * ((A - 1) + (A + 1) * c) / a0, A * ((A + 1) + (A - 1) * c - r) / a0,
            2 * ((A - 1) - (A + 1) * c) / a0, ((A + 1) - (A - 1) * c - r) / a0};
}
Biquad highPass(double sr, double f) {
    double w = 2 * M_PI * f / sr, c = std::cos(w), al = std::sin(w), a0 = 1 + al;   // Q = 0,5
    return {(1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - al) / a0};
}
float db10(double p) { return p > 1e-12 ? (float)(10 * std::log10(p)) : -120.f; }
}  // namespace

Features analyze(const float* x, size_t n, float sr, float dur) {
    Features f;
    f.dur = dur;
    if (n < 32 || sr < 4000) return f;
    // Enveloppe par tranches de 2 ms.
    size_t hop = std::max<size_t>(1, (size_t)(sr * 0.002f));
    std::vector<float> e;
    for (size_t i = 0; i < n; i += hop) {
        double s = 0; size_t k = std::min(hop, n - i);
        for (size_t j = 0; j < k; j++) s += (double)x[i + j] * x[i + j];
        e.push_back((float)(s / k));
    }
    size_t top = (size_t)(std::max_element(e.begin(), e.end()) - e.begin());
    double max = e[top];
    if (max < 1e-10) return f;   // silence
    size_t start = 0;
    while (start < top && e[start] < max * 1e-4) start++;                          // -40 dB : le son commence
    size_t reach = start;
    while (reach < top && e[reach] < max * 0.5) reach++;                            // -3 dB : il est là
    size_t end = e.size() - 1;
    while (end > top && e[end] < max * 1e-3) end--;                                 // -30 dB : il est fini
    f.decay = (end + 1 - start) * hop / sr;
    if (end + 1 >= e.size() && dur > n / sr) f.decay = std::max(f.decay, dur);      // encore fort à la fin des 3 s lues
    // Puissance perçue : filtre d'écoute (graves très bas atténués, aigus relevés), meilleurs 100 ms.
    Biquad sh = highShelf(sr, std::min(1681.0, sr * 0.4), 4), hp = highPass(sr, 38);
    std::vector<double> sq(n + 1, 0);
    for (size_t i = 0; i < n; i++) { double y = hp.run(sh.run(x[i])); sq[i + 1] = sq[i] + y * y; }
    size_t win = (size_t)(sr * 0.1f);
    double best = 0;
    for (size_t i = 0; i == 0 || i + win <= n; i += hop) best = std::max(best, sq[std::min(n, i + win)] - sq[i]);
    f.loud = db10(best / win);
    // Attaque : temps de montée, et pointe par rapport aux 200 ms qui suivent.
    double sum = 0; size_t cnt = 0;
    for (size_t i = start; i < e.size() && i < start + 100; i++) { sum += e[i]; cnt++; }
    float rise = (reach - start + 1) * 2.f;   // ms
    f.punch = db10(max / std::max(1e-12, sum / std::max<size_t>(1, cnt))) - 4.f * std::log2(rise / 2.f);
    // Forme dans le temps : bornes 0, 10, 30, 70, 150, 350, 800 ms après le début.
    static const int EDGE[ENV + 1] = {0, 5, 15, 35, 75, 175, 400};
    for (int k = 0; k < ENV; k++) {
        double s = 0; int c = 0;
        for (size_t i = start + EDGE[k]; i < start + EDGE[k + 1]; i++, c++) s += i < e.size() ? e[i] : 0;
        f.env[k] = std::max(-60.f, db10(s / std::max(1, c) / max));
    }
    // Spectre moyen de la première seconde, 12 bandes de 40 Hz à 16 kHz.
    const size_t N = 2048;
    std::vector<double> pw(N / 2, 0);
    std::vector<std::complex<float>> buf(N);
    size_t s0 = start * hop, lim = std::min(n, s0 + (size_t)sr);
    for (size_t p = s0; p == s0 || p + N / 2 < lim; p += N / 2) {
        for (size_t i = 0; i < N; i++) {
            float w = 0.5f - 0.5f * std::cos(2 * (float)M_PI * (i + 0.5f) / N);
            if (p == s0 && i < N / 2) w = 1.f;   // l'attaque n'est pas effacée par la fenêtre
            buf[i] = p + i < n ? x[p + i] * w : 0.f;
        }
        fft(buf);
        for (size_t k = 1; k < N / 2; k++) pw[k] += std::norm(buf[k]);
    }
    double bp[BANDS] = {}, tot = 0, cen = 0, lg = 0; int nl = 0;
    for (size_t k = 1; k < N / 2; k++) {
        double hz = (double)k * sr / N;
        if (hz < 20 || hz > 18000) continue;
        double oct = std::log2(hz / 20);
        tot += pw[k]; cen += pw[k] * oct;
        int b = std::clamp((int)std::floor(std::log2(hz / 40) / std::log2(400.0) * BANDS), 0, BANDS - 1);
        bp[b] += pw[k];
    }
    if (tot <= 0) return f;
    f.bright = (float)(cen / tot);
    double bm = *std::max_element(bp, bp + BANDS), ar = 0;
    for (int b = 0; b < BANDS; b++) f.band[b] = std::max(-60.f, db10(bp[b] / bm));
    for (size_t k = 5; k < N / 2; k++) { double hz = (double)k * sr / N; if (hz > 12000) break; lg += std::log(pw[k] + tot * 1e-9); ar += pw[k] + tot * 1e-9; nl++; }
    if (nl) f.flat = (float)std::clamp(std::exp(lg / nl) / (ar / nl), 0.0, 1.0);
    return f;
}

Features analyze(const Sample& s) {
    size_t n = std::min(s.frames(), (size_t)(s.sr * 3));
    std::vector<float> m(n);
    for (size_t i = 0; i < n; i++) m[i] = 0.5f * (s.L[i] + s.R[i]);
    return analyze(m.data(), n, s.sr, (float)s.seconds());
}

bool analyzeFile(const std::string& path, Features& f) {
    std::string l = low(path);
    if (l.size() > 5 && l.compare(l.size() - 5, 5, ".flac") == 0) {
        struct stat st;
        if (stat(path.c_str(), &st) != 0 || st.st_size > 8 * 1024 * 1024) return false;   // un morceau entier, pas un son
        SamplePtr s = loadFlac(path);
        if (!s || s->frames() < 32) return false;
        f = analyze(*s);
        return true;
    }
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    auto r16 = [](const uint8_t* p) { return (int)(p[0] | p[1] << 8); };
    auto r32 = [](const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; };
    uint8_t h[40];
    int fmt = 0, ch = 0, bits = 0; uint32_t rate = 0, len = 0;
    bool data = false, ok = std::fread(h, 1, 12, fp) == 12 && !std::memcmp(h, "RIFF", 4) && !std::memcmp(h + 8, "WAVE", 4);
    while (ok && std::fread(h, 1, 8, fp) == 8) {
        len = r32(h + 4);
        if (!std::memcmp(h, "data", 4)) { data = true; break; }
        size_t used = 0;
        if (!std::memcmp(h, "fmt ", 4) && len >= 16) {
            used = std::min<size_t>(len, 40);
            if (std::fread(h, 1, used, fp) != used) break;
            fmt = r16(h); ch = r16(h + 2); rate = r32(h + 4); bits = r16(h + 14);
            if (fmt == 0xFFFE && used >= 26) fmt = r16(h + 24);
        }
        if (std::fseek(fp, (long)(len + (len & 1) - used), SEEK_CUR) != 0) break;
    }
    bool known = (fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32);
    if (!ok || !data || !known || ch < 1 || ch > 8 || rate < 4000 || rate > 400000) { std::fclose(fp); return false; }
    long at = std::ftell(fp);
    struct stat st;
    if (fstat(fileno(fp), &st) == 0 && st.st_size > at) len = (uint32_t)std::min<long long>(len, st.st_size - at);
    size_t fr = (size_t)ch * bits / 8, total = len / fr, n = std::min<size_t>(total, (size_t)rate * 3);
    std::vector<uint8_t> d(n * fr);
    n = std::fread(d.data(), fr, n, fp);
    std::fclose(fp);
    if (n < 32) return false;
    std::vector<float> m(n);
    int use = std::min(ch, 2);
    for (size_t i = 0; i < n; i++) {
        float s = 0;
        for (int c = 0; c < use; c++) {
            const uint8_t* p = &d[i * fr + c * bits / 8];
            if (fmt == 3) { float v; std::memcpy(&v, p, 4); s += std::isfinite(v) ? v : 0.f; }
            else if (bits == 8) s += (p[0] - 128) / 128.f;
            else if (bits == 16) s += (int16_t)r16(p) / 32768.f;
            else if (bits == 24) s += (float)((int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8) / 8388608.f;
            else s += (int32_t)r32(p) / 2147483648.f;
        }
        m[i] = s / use;
    }
    f = analyze(m.data(), n, (float)rate, (float)total / rate);
    return true;
}

float distance(const Features& a, const Features& b) {
    float d = 0;
    // Spectre : les bandes presque muettes (sous -45 dB) ne départagent pas.
    for (int i = 0; i < BANDS; i++) { float x = (std::max(a.band[i], -45.f) - std::max(b.band[i], -45.f)) / 10.f; d += x * x / BANDS * 2.f; }
    for (int i = 0; i < ENV; i++) { float x = (std::max(a.env[i], -45.f) - std::max(b.env[i], -45.f)) / 10.f; d += x * x / ENV; }
    float br = a.bright - b.bright, le = std::log2(std::max(a.decay, 0.02f) / std::max(b.decay, 0.02f)), pu = (a.punch - b.punch) / 8.f;
    float fl = (std::sqrt(a.flat) - std::sqrt(b.flat)) * 2.f;
    return std::sqrt(d + br * br * 0.7f + le * le * 0.4f + pu * pu * 0.5f + fl * fl);
}

// ---------------------------------------------------------------- catalogue

static const char* HEADER = "MPCSeq catalogue 1";

void Catalog::start(const std::string& file, const std::vector<std::string>& roots) {
    if (started_) return;
    file_ = file; roots_ = roots;
    started_ = true; quit_ = false; scan_ = true;
    th_ = std::thread([this]() { run(); });
}

void Catalog::stop() {
    if (!started_) return;
    quit_ = true;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    started_ = false;
}

void Catalog::rescan() { scan_ = true; cv_.notify_all(); }

void Catalog::load() {
    std::ifstream in(file_);
    std::string line;
    if (!std::getline(in, line) || line != HEADER) return;
    std::vector<Item> v;
    while (std::getline(in, line)) {   // état taille date mesures… <tab> chemin
        size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        Item it;
        it.path = line.substr(tab + 1);
        const char* p = line.c_str();
        char* q;
        it.state = (int)std::strtol(p, &q, 10); p = q;
        it.size = std::strtoll(p, &q, 10); p = q;
        it.mtime = std::strtoll(p, &q, 10); p = q;
        float x[6 + BANDS + ENV];
        bool ok = true;
        for (float& y : x) { y = std::strtof(p, &q); ok = ok && q != p && std::isfinite(y); p = q; }
        if (!ok || it.path.empty() || it.state < 1 || it.state > 2) continue;
        it.f.dur = x[0]; it.f.loud = x[1]; it.f.bright = x[2]; it.f.punch = x[3]; it.f.decay = x[4]; it.f.flat = x[5];
        std::copy(x + 6, x + 6 + BANDS, it.f.band);
        std::copy(x + 6 + BANDS, x + 6 + BANDS + ENV, it.f.env);
        it.here = false;   // confirmé par le parcours des dossiers
        v.push_back(std::move(it));
    }
    std::lock_guard<std::mutex> lk(m_);
    items_ = std::move(v);
}

void Catalog::save() {
    std::string out = std::string(HEADER) + "\n";
    {
        std::lock_guard<std::mutex> lk(m_);
        out.reserve(items_.size() * 220);
        char b[64];
        for (const Item& it : items_) {
            if (!it.state) continue;
            std::snprintf(b, sizeof b, "%d %lld %lld", it.state, it.size, it.mtime); out += b;
            for (float x : {it.f.dur, it.f.loud, it.f.bright, it.f.punch, it.f.decay, it.f.flat}) { std::snprintf(b, sizeof b, " %.4g", x); out += b; }
            for (float x : it.f.band) { std::snprintf(b, sizeof b, " %.1f", x); out += b; }
            for (float x : it.f.env) { std::snprintf(b, sizeof b, " %.1f", x); out += b; }
            out += "\t" + it.path + "\n";
        }
    }
    std::string tmp = file_ + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return;
    bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), file_.c_str()) != 0) std::remove(tmp.c_str());
}

// Tous les fichiers audio des dossiers. Écartés : extraits de présentation des kits, et copies (même nom, même taille).
void Catalog::scan() {
    std::map<std::string, Item> old;
    {
        std::lock_guard<std::mutex> lk(m_);
        for (const Item& it : items_) old[it.path] = it;
    }
    std::vector<Item> v;
    std::set<std::string> seen;
    std::vector<std::string> missing;   // carte absente : ses mesures sont gardées pour son retour
    for (const std::string& root : roots_) {
        struct stat st;
        if (stat(root.c_str(), &st) != 0) { missing.push_back(root + "/"); continue; }
        std::vector<std::pair<std::string, int>> todo{{root, 0}};
        std::vector<std::string> files;
        for (size_t k = 0; k < todo.size() && !quit_; k++) {
            auto [dir, depth] = todo[k];
            DIR* d = opendir(dir.c_str());
            if (!d) continue;
            while (dirent* e = readdir(d)) {
                std::string n = e->d_name;
                if (n.empty() || n[0] == '.' || n == "[Previews]" || n.find('\n') != std::string::npos || n.find('\t') != std::string::npos) continue;
                std::string p = dir + "/" + n, l = low(n);
                bool isDir = e->d_type == DT_DIR;
                if (e->d_type == DT_UNKNOWN) isDir = stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
                if (e->d_type == DT_LNK) continue;
                if (isDir) { if (depth < 10) todo.push_back({p, depth + 1}); continue; }
                auto ends = [&](const char* x) { size_t z = std::strlen(x); return l.size() > z && l.compare(l.size() - z, z, x) == 0; };
                if ((ends(".wav") && !ends(".xpm.wav")) || ends(".flac")) files.push_back(p);
            }
            closedir(d);
        }
        if (quit_) return;
        // Les banques d'abord, puis les projets et les démos, qui en contiennent des copies.
        auto rank = [](const std::string& p) { return p.find("[ProjectData]") != std::string::npos ? 1 : 0; };
        std::sort(files.begin(), files.end(), [&](const std::string& a, const std::string& b) { int x = rank(a), y = rank(b); return x != y ? x < y : a < b; });
        for (const std::string& p : files) {
            if (quit_) return;
            if (stat(p.c_str(), &st) != 0) continue;
            std::string key = low(soundTitle(p));   // le même son revient dans plusieurs morceaux JossLink
            if (!seen.insert(key + "|" + std::to_string((long long)st.st_size)).second) continue;
            Item it;
            auto o = old.find(p);
            if (o != old.end() && o->second.size == (long long)st.st_size && o->second.mtime == (long long)st.st_mtime) it = o->second;
            it.path = p; it.size = st.st_size; it.mtime = st.st_mtime; it.here = true;
            classify(p.substr(root.size()), it.inst, it.style);
            v.push_back(std::move(it));
        }
    }
    for (auto& o : old)
        for (auto& r : missing) if (o.first.rfind(r, 0) == 0 && o.second.state) { o.second.here = false; v.push_back(o.second); break; }
    std::lock_guard<std::mutex> lk(m_);
    items_ = std::move(v);
}

void Catalog::run() {
#ifdef __linux__
    sched_param sp{};
    sched_setscheduler(0, SCHED_OTHER, &sp);
    setpriority(PRIO_PROCESS, 0, 19);   // sous Linux : ce fil seulement
#endif
    load();
    int unsaved = 0;
    size_t next = 0;
    while (!quit_) {
        if (busy_) {   // la MPC joue : on n'use ni le processeur ni la carte
            working_ = false;
            std::unique_lock<std::mutex> lk(m_);
            cv_.wait_for(lk, std::chrono::milliseconds(300));
            continue;
        }
        if (scan_.exchange(false)) { working_ = true; scan(); next = 0; continue; }
        std::string path;
        {
            std::lock_guard<std::mutex> lk(m_);
            while (next < items_.size() && (items_[next].state || !items_[next].here)) next++;
            if (next < items_.size()) path = items_[next].path;
        }
        if (path.empty()) {
            if (unsaved) { save(); unsaved = 0; }
            working_ = false;
            std::unique_lock<std::mutex> lk(m_);
            if (!quit_ && !scan_) cv_.wait_for(lk, std::chrono::seconds(2));
            continue;
        }
        working_ = true;
        Features f;
        bool ok = analyzeFile(path, f) && f.dur <= 60.f && f.loud > -80.f;
        {
            std::lock_guard<std::mutex> lk(m_);
            Item& it = items_[next];
            it.f = f; it.state = ok ? 1 : 2;
        }
        if (++unsaved >= 500) { save(); unsaved = 0; }
    }
    if (unsaved) save();
    working_ = false;
}

void Catalog::progress(int& done, int& total) const {
    std::lock_guard<std::mutex> lk(m_);
    done = total = 0;
    for (const Item& it : items_) if (it.here) { total++; if (it.state) done++; }
}

void Catalog::counts(std::vector<int>& inst, std::vector<int>& style) const {
    inst.assign(NINST, 0); style.assign(NSTYLE, 0);
    std::lock_guard<std::mutex> lk(m_);
    for (const Item& it : items_) if (it.here && it.state != 2) { inst[it.inst]++; style[it.style]++; }
}

bool Catalog::features(const std::string& path, Features& out) const {
    std::lock_guard<std::mutex> lk(m_);
    for (const Item& it : items_) if (it.state == 1 && it.path == path) { out = it.f; return true; }
    return false;
}

static Row rowOf(const Item& it) { Row r; r.path = it.path; r.inst = it.inst; r.style = it.style; r.done = it.state == 1; r.loud = it.f.loud; r.decay = it.f.decay; return r; }

std::vector<Row> Catalog::query(const Filter& q) const {
    std::vector<std::string> ws = words(q.words, false);
    std::vector<Row> out;
    std::lock_guard<std::mutex> lk(m_);
    std::vector<const Item*> v;
    bool measured = q.loud || q.bright || q.len || q.punch;
    for (const Item& it : items_) {
        if (!it.here || it.state == 2 || (measured && it.state != 1)) continue;
        if ((q.inst >= 0 && it.inst != q.inst) || (q.style >= 0 && it.style != q.style)) continue;
        if (!ws.empty()) {   // dans le nom, l'instrument ou le style
            std::string t = low(soundTitle(it.path)) + " " + low(INST[it.inst]) + " " + low(STYLES[it.style].name);
            bool all = true;
            for (auto& w : ws) all = all && t.find(w) != std::string::npos;
            if (!all) continue;
        }
        v.push_back(&it);
    }
    // Chaque réglage garde un tiers des sons de cette sélection : « fort » veut dire fort pour un kick, ou pour un shaker.
    std::vector<char> keep(v.size(), 1);
    auto third = [&](int want, float (*val)(const Item&)) {
        if (!want || v.empty()) return;
        std::vector<float> s;
        for (auto* p : v) s.push_back(val(*p));
        std::sort(s.begin(), s.end());
        float a = s[s.size() / 3], b = s[std::min(s.size() - 1, s.size() * 2 / 3)];
        for (size_t i = 0; i < v.size(); i++) { float x = val(*v[i]); int k = x < a ? 1 : x < b ? 2 : 3; if (k != want) keep[i] = 0; }
    };
    third(q.loud, [](const Item& i) { return i.f.loud; });
    third(q.bright, [](const Item& i) { return i.f.bright; });
    third(q.len, [](const Item& i) { return i.f.decay; });
    third(q.punch, [](const Item& i) { return i.f.punch; });
    std::vector<const Item*> k;
    for (size_t i = 0; i < v.size(); i++) if (keep[i]) k.push_back(v[i]);
    auto name = [](const Item* p) { return low(soundTitle(p->path)); };
    std::stable_sort(k.begin(), k.end(), [&](const Item* a, const Item* b) {
        if (q.sort != S_NAME) {
            if ((a->state == 1) != (b->state == 1)) return a->state == 1;   // pas encore mesurés : à la fin
            if (a->state == 1) switch (q.sort) {
                case S_LOUD: return a->f.loud > b->f.loud;
                case S_SOFT: return a->f.loud < b->f.loud;
                case S_BRIGHT: return a->f.bright > b->f.bright;
                case S_DARK: return a->f.bright < b->f.bright;
                case S_SHORT: return a->f.decay < b->f.decay;
            }
            return false;
        }
        return name(a) < name(b);
    });
    for (auto* p : k) out.push_back(rowOf(*p));
    return out;
}

std::vector<Row> Catalog::nearTo(const Features& t, const std::string& self, int inst, size_t max) const {
    std::vector<Row> out;
    {
        std::lock_guard<std::mutex> lk(m_);
        for (const Item& it : items_) {
            if (!it.here || it.state != 1 || it.path == self || (inst >= 0 && it.inst != inst)) continue;
            Row r = rowOf(it);
            r.far = distance(t, it.f);
            out.push_back(std::move(r));
        }
    }
    size_t n = std::min(max, out.size());
    std::partial_sort(out.begin(), out.begin() + n, out.end(), [](const Row& a, const Row& b) { return a.far < b.far; });
    out.resize(n);
    return out;
}

}  // namespace cat

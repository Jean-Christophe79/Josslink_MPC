// MPCSeq sur la MPC Live : écran (framebuffer), tactile (evdev), son (ALSA, chargé à l'exécution)
// et MIDI (ports du contrôleur et prises DIN). Aucune bibliothèque à installer : libasound est
// déjà sur la machine, on ne fait que la charger.
//
// Usage : mpcseq [--rot cw|ccw] [--flip-touch] [--show-touch] [--data /data/mpcseq] [--probe-pads]
//   --probe-pads : n'affiche rien, écrit les messages MIDI reçus des pads (pour repérer les notes).
#include <algorithm>
#include <atomic>
#include <mutex>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <sys/resource.h>
#include "../../core/export.h"
#include "../../core/app.h"

namespace {

std::atomic<bool> running{true};
void onSignal(int) { running = false; }

// ---------------------------------------------------------------- ALSA (chargée à l'exécution)

struct Alsa {
    void* lib = nullptr;
    int (*pcm_open)(void**, const char*, int, int) = nullptr;
    int (*pcm_set_params)(void*, int, int, unsigned, unsigned, int, unsigned) = nullptr;
    long (*pcm_writei)(void*, const void*, unsigned long) = nullptr;
    long (*pcm_readi)(void*, void*, unsigned long) = nullptr;
    int (*pcm_recover)(void*, int, int) = nullptr;
    int (*pcm_close)(void*) = nullptr;
    int (*pcm_start)(void*) = nullptr;
    const char* (*strerror)(int) = nullptr;
    int (*rawmidi_open)(void**, void**, const char*, int) = nullptr;
    long (*rawmidi_read)(void*, void*, size_t) = nullptr;
    long (*rawmidi_write)(void*, const void*, size_t) = nullptr;
    int (*rawmidi_close)(void*) = nullptr;
    int (*rawmidi_poll_count)(void*) = nullptr;
    int (*rawmidi_poll_desc)(void*, pollfd*, unsigned) = nullptr;
    // Noms des ports (facultatif : sans eux, on nomme d'après la carte).
    int (*rawmidi_info_malloc)(void**) = nullptr;
    void (*rawmidi_info_free)(void*) = nullptr;
    int (*rawmidi_info)(void*, void*) = nullptr;
    const char* (*rawmidi_info_get_subdevice_name)(void*) = nullptr;
    const char* (*rawmidi_info_get_name)(void*) = nullptr;

    bool load() {
        lib = dlopen("libasound.so.2", RTLD_NOW);
        if (!lib) { std::fprintf(stderr, "libasound introuvable : %s\n", dlerror()); return false; }
        auto sym = [&](auto& f, const char* n) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(lib, n)); return f != nullptr; };
        sym(rawmidi_info_malloc, "snd_rawmidi_info_malloc"); sym(rawmidi_info_free, "snd_rawmidi_info_free");
        sym(rawmidi_info, "snd_rawmidi_info");
        sym(rawmidi_info_get_subdevice_name, "snd_rawmidi_info_get_subdevice_name");
        sym(rawmidi_info_get_name, "snd_rawmidi_info_get_name");
        return sym(pcm_open, "snd_pcm_open") && sym(pcm_set_params, "snd_pcm_set_params") &&
               sym(pcm_writei, "snd_pcm_writei") && sym(pcm_readi, "snd_pcm_readi") &&
               sym(pcm_recover, "snd_pcm_recover") && sym(pcm_close, "snd_pcm_close") && sym(pcm_start, "snd_pcm_start") &&
               sym(strerror, "snd_strerror") && sym(rawmidi_open, "snd_rawmidi_open") &&
               sym(rawmidi_read, "snd_rawmidi_read") && sym(rawmidi_write, "snd_rawmidi_write") && sym(rawmidi_close, "snd_rawmidi_close") &&
               sym(rawmidi_poll_count, "snd_rawmidi_poll_descriptors_count") &&
               sym(rawmidi_poll_desc, "snd_rawmidi_poll_descriptors");
    }
};
Alsa alsa;
const int PCM_PLAYBACK = 0, PCM_CAPTURE = 1, FMT_S32_LE = 10, ACCESS_RW_INTERLEAVED = 3;
const int RAWMIDI_NONBLOCK = 2;
unsigned audioLatencyUs = 5000;      // tampon de sortie (~5 ms)
std::atomic<int> xruns{0};           // décrochages du son

void realtime(int cpu, int prio) {
    sched_param sp{}; sp.sched_priority = prio;
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    cpu_set_t set; CPU_ZERO(&set); CPU_SET(cpu, &set);
    pthread_setaffinity_np(pthread_self(), sizeof set, &set);
}

// Numéro de carte ALSA d'après son nom (/proc/asound/cards) : il change quand un
// clavier USB est branché au démarrage (il peut prendre la carte 0).
int cardOf(const char* name, int fallback) {
    FILE* f = std::fopen("/proc/asound/cards", "r");
    if (!f) return fallback;
    char line[256]; int found = -1;
    while (found < 0 && std::fgets(line, sizeof line, f)) {
        int c;
        if (std::sscanf(line, " %d [", &c) == 1 && std::strstr(line, name)) found = c;
    }
    std::fclose(f);
    return found < 0 ? fallback : found;
}
std::string audioDev() { return "hw:" + std::to_string(cardOf("MPC Live Audio", 0)) + ",0"; }
std::string ctlPort(int sub) { return "hw:" + std::to_string(cardOf("MPC Live Controller", 1)) + ",0," + std::to_string(sub); }

// Sortie : 6 canaux sur la MPC : 1-2 = master, 3 à 6 = sorties séparées (Engine::trackOut).
void audioOut(Engine* eng) {
    realtime(2, 80);
    void* pcm = nullptr;
    int err = alsa.pcm_open(&pcm, audioDev().c_str(), PCM_PLAYBACK, 0);
    if (err < 0) { std::fprintf(stderr, "son : ouverture impossible (%s)\n", alsa.strerror(err)); return; }
    unsigned ch = 6;
    if ((err = alsa.pcm_set_params(pcm, FMT_S32_LE, ACCESS_RW_INTERLEAVED, ch, 48000, 0, audioLatencyUs)) < 0) {
        ch = 2;
        err = alsa.pcm_set_params(pcm, FMT_S32_LE, ACCESS_RW_INTERLEAVED, ch, 48000, 0, audioLatencyUs);
    }
    if (err < 0) { std::fprintf(stderr, "son : réglage impossible (%s)\n", alsa.strerror(err)); alsa.pcm_close(pcm); return; }
    std::fprintf(stderr, "son : sortie 48 kHz, %u canaux\n", ch);
    const int N = 128;
    std::vector<float> lr(N * 2), aux(N * 4);
    std::vector<int32_t> out(N * ch, 0);
    auto s32 = [](float v) { return (int32_t)std::lrint(std::fmax(-1.f, std::fmin(1.f, v)) * 2147483392.f); };
    while (running) {
        eng->render(lr.data(), N, ch >= 6 ? aux.data() : nullptr);   // sorties 3 à 6 : canaux 3 à 6
        for (int i = 0; i < N; i++) {
            for (int c = 0; c < 2; c++) out[i * ch + c] = s32(lr[2 * i + c]);
            if (ch >= 6) for (int c = 0; c < 4; c++) out[i * ch + 2 + c] = s32(aux[4 * i + c]);
        }
        long r = alsa.pcm_writei(pcm, out.data(), N);
        if (r < 0) { xruns++; alsa.pcm_recover(pcm, (int)r, 1); }
    }
    alsa.pcm_close(pcm);
}

// Entrée (phono / ligne) pour le sampler.
void audioIn(Engine* eng) {
    realtime(3, 70);
    void* pcm = nullptr;
    int err = alsa.pcm_open(&pcm, audioDev().c_str(), PCM_CAPTURE, 0);
    if (err < 0 || alsa.pcm_set_params(pcm, FMT_S32_LE, ACCESS_RW_INTERLEAVED, 2, 48000, 0, 20000) < 0) {
        std::fprintf(stderr, "son : pas d'entrée\n");
        if (pcm) alsa.pcm_close(pcm);
        return;
    }
    const int N = 256;
    std::vector<int32_t> in(N * 2);
    std::vector<float> lr(N * 2);
    // Une entrée ne démarre toute seule que si on lit au moins un tampon entier : on la lance nous-mêmes,
    // sinon la lecture attend pour toujours (LINE IN muet dans le Sampler).
    if ((err = alsa.pcm_start(pcm)) < 0) std::fprintf(stderr, "son : l'entrée ne démarre pas (%s)\n", alsa.strerror(err));
    else std::fprintf(stderr, "son : entrée 48 kHz, 2 canaux\n");
    while (running) {
        long r = alsa.pcm_readi(pcm, in.data(), N);
        if (r < 0) {   // décrochage : remise en route
            if (alsa.pcm_recover(pcm, (int)r, 1) < 0 || alsa.pcm_start(pcm) < 0) usleep(20000);
            continue;
        }
        for (long i = 0; i < r * 2; i++) lr[i] = in[i] / 2147483648.f;
        eng->feedInput(lr.data(), (int)r, 48000.f);
    }
    alsa.pcm_close(pcm);
}

// ---------------------------------------------------------------- écran

struct Screen {
    int fd = -1;
    uint32_t* mem = nullptr;
    size_t size = 0;
    int pw = 0, ph = 0, stride = 0;   // dalle en portrait (800×1280)
    bool cw = true;                   // sens de rotation de notre image paysage

    bool open() {
        fd = ::open("/dev/fb0", O_RDWR);
        if (fd < 0) { std::perror("/dev/fb0"); return false; }
        fb_var_screeninfo v{}; fb_fix_screeninfo f{};
        ioctl(fd, FBIOGET_VSCREENINFO, &v);
        ioctl(fd, FBIOGET_FSCREENINFO, &f);
        pw = (int)v.xres; ph = (int)v.yres; stride = (int)f.line_length / 4;
        size = f.smem_len;
        mem = (uint32_t*)mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (mem == MAP_FAILED) { std::perror("mmap"); return false; }
        v.yoffset = 0;                    // on dessine dans le premier tampon
        ioctl(fd, FBIOPAN_DISPLAY, &v);
        std::fprintf(stderr, "écran : %d×%d, %d bits, pas %d\n", pw, ph, v.bits_per_pixel, stride);
        return true;
    }
    // Coordonnées de la dalle → coordonnées de l'application (1280×800).
    void toApp(int px, int py, int& x, int& y) const {
        if (cw) { x = py; y = pw - 1 - px; } else { x = ph - 1 - py; y = px; }
    }
    // Rotation par carrés de 32×32 : bien plus rapide (la mémoire cache reste utile).
    void show(const Canvas& c) {
        const uint32_t* s = c.pixels();
        int W = c.width(), H = c.height();
        int maxY = std::min(ph, W), maxX = std::min(pw, H);
        const int T = 32;
        for (int by = 0; by < maxY; by += T)
            for (int bx = 0; bx < maxX; bx += T) {
                int ey = std::min(by + T, maxY), ex = std::min(bx + T, maxX);
                for (int py = by; py < ey; py++) {
                    uint32_t* row = mem + (size_t)py * stride;
                    if (cw) for (int px = bx; px < ex; px++) row[px] = s[(size_t)(H - 1 - px) * W + py];
                    else    for (int px = bx; px < ex; px++) row[px] = s[(size_t)px * W + (W - 1 - py)];
                }
            }
    }
    void clear() { if (mem) std::memset(mem, 0, size); }
};

// ---------------------------------------------------------------- tactile

struct Touch {
    int fd = -1;
    int minX = 0, maxX = 1, minY = 0, maxY = 1;
    int x = 0, y = 0; bool down = false, wasDown = false, moved = false;
    int slot = 0, logged = 0;   // on suit le premier doigt (case 0)

    bool open() {
        fd = ::open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
        if (fd < 0) { std::perror("/dev/input/event0"); return false; }
        input_absinfo a{};
        if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &a) == 0 && a.maximum > 0) { minX = a.minimum; maxX = a.maximum; }
        else if (ioctl(fd, EVIOCGABS(ABS_X), &a) == 0) { minX = a.minimum; maxX = a.maximum; }
        if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &a) == 0 && a.maximum > 0) { minY = a.minimum; maxY = a.maximum; }
        else if (ioctl(fd, EVIOCGABS(ABS_Y), &a) == 0) { minY = a.minimum; maxY = a.maximum; }
        std::fprintf(stderr, "tactile : X %d..%d, Y %d..%d\n", minX, maxX, minY, maxY);
        return true;
    }
};

// ---------------------------------------------------------------- MIDI

struct MidiIn { void* h = nullptr; void* out = nullptr; std::string name; int port = 0; MidiParser parser; };

// Appareils MIDI externes : prises DIN A/B de la MPC et tout ce qui est branché en USB.
// Recherchés au démarrage puis toutes les 2 s (un clavier branché en cours de route apparaît).
struct ExtDev {
    std::string key, name;        // « hw:2,0,0 », « Minilab3 MIDI (USB) »
    void* in = nullptr; void* out = nullptr;
    bool dead = false;
};
struct ExtMidi {
    std::mutex mtx;               // protège devs pour le fil d'envoi ; seul le fil MIDI modifie la liste
    std::vector<ExtDev> devs;
    std::vector<std::string> failed;   // ports qu'on n'a pas pu ouvrir (signalés une fois)

    static std::string readFirstLine(const std::string& path) {
        FILE* f = std::fopen(path.c_str(), "r");
        if (!f) return "";
        char b[256] = {};
        if (!std::fgets(b, sizeof b, f)) b[0] = 0;
        std::fclose(f);
        std::string s = b;
        while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
        return s;
    }

    // Tous les ports présents : clé hw:C,D,S → (entrée ?, sortie ?).
    struct Found { std::string key, card; int sub; bool in, out; };
    static std::vector<Found> list() {
        std::vector<Found> r;
        DIR* d = opendir("/proc/asound");
        if (!d) return r;
        std::vector<int> cards;
        while (dirent* e = readdir(d)) {
            int c;
            if (std::sscanf(e->d_name, "card%d", &c) == 1) cards.push_back(c);
        }
        closedir(d);
        std::sort(cards.begin(), cards.end());
        for (int c : cards) {
            std::string dir = "/proc/asound/card" + std::to_string(c);
            for (int dev = 0; dev < 8; dev++) {
                FILE* f = std::fopen((dir + "/midi" + std::to_string(dev)).c_str(), "r");
                if (!f) continue;
                char line[256];
                std::string card;
                int nIn = 0, nOut = 0;
                bool first = true;
                while (std::fgets(line, sizeof line, f)) {
                    std::string s = line;
                    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
                    if (first) { card = s; first = false; continue; }
                    int k;
                    if (std::sscanf(line, "Input %d", &k) == 1) nIn = std::max(nIn, k + 1);
                    if (std::sscanf(line, "Output %d", &k) == 1) nOut = std::max(nOut, k + 1);
                }
                std::fclose(f);
                for (int s = 0; s < std::max(nIn, nOut); s++)
                    r.push_back({"hw:" + std::to_string(c) + "," + std::to_string(dev) + "," + std::to_string(s), card, s,
                                 s < nIn, s < nOut});
            }
        }
        return r;
    }

    static std::string niceName(const std::string& sub, const std::string& card, int s) {
        bool mpc = card.rfind("MPC", 0) == 0;
        std::string n = sub.empty() ? card + (s ? " " + std::to_string(s + 1) : "") : sub;
        if (mpc) {   // « MPC MIDI Port A » → « MIDI A (prise DIN) »
            if (n == "MPC MIDI Port A") return "MIDI A (prise DIN)";
            if (n == "MPC MIDI Port B") return "MIDI B (prise DIN)";
            return n;
        }
        return n + " (USB)";
    }

    // Ouvre les nouveaux ports, ferme ceux qui ont disparu. Vrai si la liste a changé.
    bool scan() {
        std::vector<Found> found = list();
        bool changed = false;
        std::vector<ExtDev> keep;
        for (auto& d : devs) {
            bool present = !d.dead;
            if (present) {
                present = false;
                for (auto& f : found) if (f.key == d.key) present = true;
            }
            if (present) { keep.push_back(d); continue; }
            std::fprintf(stderr, "MIDI : %s débranché\n", d.name.c_str());
            std::lock_guard<std::mutex> lk(mtx);
            if (d.in) alsa.rawmidi_close(d.in);
            if (d.out) alsa.rawmidi_close(d.out);
            changed = true;
        }
        for (auto& f : found) {
            if (f.key == ctlPort(0) || f.key == ctlPort(1)) continue;   // pads, boutons : gérés à part
            bool open = false;
            for (auto& d : keep) if (d.key == f.key) open = true;
            if (open) continue;
            ExtDev d; d.key = f.key;
            if (alsa.rawmidi_open(f.in ? &d.in : nullptr, f.out ? &d.out : nullptr, f.key.c_str(), RAWMIDI_NONBLOCK) != 0) {
                if (std::find(failed.begin(), failed.end(), f.key) == failed.end()) {
                    failed.push_back(f.key);
                    std::fprintf(stderr, "MIDI : %s (%s) impossible à ouvrir\n", f.key.c_str(), f.card.c_str());
                }
                continue;
            }
            std::string sub;
            void* h = d.in ? d.in : d.out;
            void* info = nullptr;
            if (alsa.rawmidi_info_malloc && alsa.rawmidi_info_malloc(&info) == 0) {
                if (alsa.rawmidi_info(h, info) == 0 && alsa.rawmidi_info_get_subdevice_name) {
                    const char* n = alsa.rawmidi_info_get_subdevice_name(info);
                    if (n) sub = n;
                }
                alsa.rawmidi_info_free(info);
            }
            d.name = niceName(sub, f.card, f.sub);
            std::fprintf(stderr, "MIDI : %s = %s%s%s\n", f.key.c_str(), d.name.c_str(), d.in ? " entrée" : "", d.out ? " sortie" : "");
            keep.push_back(d);
            changed = true;
        }
        if (changed) {
            // Deux appareils du même nom : on les numérote.
            for (size_t i = 0; i < keep.size(); i++) {
                int n = 1;
                for (size_t j = 0; j < i; j++) if (keep[j].name == keep[i].name) n++;
                if (n > 1) keep[i].name += " " + std::to_string(n);
            }
            std::lock_guard<std::mutex> lk(mtx);
            devs = std::move(keep);
        }
        return changed;
    }

    std::vector<App::MidiPortInfo> infos() const {
        std::vector<App::MidiPortInfo> r;
        for (auto& d : devs) r.push_back({d.name, d.in != nullptr, d.out != nullptr});
        return r;
    }

    void send(int port, const uint8_t* b, int len) {
        std::lock_guard<std::mutex> lk(mtx);
        if (port >= 0 && port < (int)devs.size() && devs[port].out && !devs[port].dead)
            if (alsa.rawmidi_write(devs[port].out, b, len) < 0) devs[port].dead = true;
    }

    void closeAll() {
        std::lock_guard<std::mutex> lk(mtx);
        for (auto& d : devs) { if (d.in) alsa.rawmidi_close(d.in); if (d.out) alsa.rawmidi_close(d.out); }
        devs.clear();
    }
};
ExtMidi ext;

// Lumières (d'après le wiki MPC-LiveXplore, identifiant MPC Live = 0x3B) :
// couleur d'un pad = SysEx sur « MPC Public », lumière d'un bouton = CC (n° = note du bouton) sur « MPC Private ».
void padLed(void* out, int pad, uint32_t rgb) {
    uint8_t m[12] = {0xF0, 0x47, 0x7F, 0x3B, 0x65, 0x00, 0x04, (uint8_t)pad,
                     (uint8_t)((rgb >> 17) & 0x7F), (uint8_t)((rgb >> 9) & 0x7F), (uint8_t)((rgb >> 1) & 0x7F), 0xF7};
    if (out) alsa.rawmidi_write(out, m, sizeof m);
}
void buttonLed(void* out, int note, int level) {   // 0 éteint … 3 plein
    uint8_t m[3] = {0xB0, (uint8_t)note, (uint8_t)level};
    if (out) alsa.rawmidi_write(out, m, sizeof m);
}

// Notes des 16 pads sur le port « MPC Public », canal 10 (relevées le 19/12/2026) :
// index = numéro du pad - 1 (pad 1 en bas à gauche, pad 16 en haut à droite).
const int PAD_NOTES[16] = {37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53};
// Potentiomètres Q-Link : position absolue 0..127 (bloquée aux deux bouts), relevé du 19/12/2026.
const int QLINK_CC[4] = {16, 17, 18, 19};   // du haut vers le bas, vérifié par Jean-JC le 19/12/2026
void qlink(App& app, int port, const MidiMsg& msg) {
    static bool seen[128] = {};
    if (!seen[msg.d1]) { seen[msg.d1] = true; std::fprintf(stderr, "nouveau cc : port %d canal %d cc %d valeur %d\n", port, msg.channel(), msg.d1, msg.d2); }
    for (int k = 0; k < 4; k++)
        if (msg.d1 == QLINK_CC[k]) {
            static int logged = 0;
            if (logged < 300) { logged++; std::fprintf(stderr, "potard %d = %d\n", k, msg.d2); }
            app.knobAbs(k, msg.d2);
        }
}

// Boutons PAD BANK A, B, C, D : notes sur le canal 1 du port public (d'après le wiki MPC-LiveXplore,
// confirmées le 20/12/2026 ; toute autre note du canal 1 est notée dans le journal « bouton canal 1 »).
const int PAD_BANK_NOTES[4] = {35, 36, 37, 38};
const int COPY_NOTE = 122;   // COPY (SHIFT : DELETE), confirmé le 20/12/2026
// Au-dessus des pads, canal 1 du port public (relevés le 20/12/2026) : appuyé / relâché.
struct PlayButton { int note; Btn btn; };
const PlayButton PLAY_BUTTONS[4] = {{11, Btn::NOTE_REPEAT}, {39, Btn::FULL_LEVEL}, {40, Btn::LEVELS16}, {9, Btn::ERASE}};

// Clés et disques USB : ouverts en lecture seule, le temps de choisir un sample. Rien n'est jamais écrit dessus,
// on peut donc les retirer à tout moment. Refermés en quittant l'écran (le logiciel Akai les retrouve libres).
struct Usb {
    const std::string base = "/run/josslink-usb";
    std::string seen;
    std::vector<std::pair<std::string, std::string>> found;

    static std::string tag(const std::string& line, const char* key) {
        std::string k = std::string(" ") + key + "=\"";
        size_t a = line.find(k);
        if (a == std::string::npos) return "";
        a += k.size();
        size_t b = line.find('"', a);
        return b == std::string::npos ? "" : line.substr(a, b - a);
    }
    static std::string blkid(const std::string& dev) {
        std::string out;
        if (FILE* f = popen(("blkid /dev/" + dev + " 2>/dev/null").c_str(), "r")) {
            char b[512];
            while (std::fgets(b, sizeof b, f)) out += b;
            pclose(f);
        }
        return out;
    }
    static bool validDev(const std::string& d) {
        if (d.size() < 3 || d.compare(0, 2, "sd")) return false;
        for (char c : d) if (!std::isalnum((unsigned char)c)) return false;
        return true;
    }
    std::vector<std::pair<std::string, std::string>> list() {
        std::vector<std::string> devs;
        if (DIR* d = opendir("/sys/class/block")) {
            while (dirent* e = readdir(d)) if (validDev(e->d_name)) devs.push_back(e->d_name);
            closedir(d);
        }
        std::sort(devs.begin(), devs.end());
        std::string all;
        for (auto& d : devs) all += d + " ";
        if (all == seen) return found;   // rien de branché ni retiré
        seen = all;
        found.clear();
        for (auto& d : devs) {
            std::string id = blkid(d), type = tag(id, "TYPE"), label = tag(id, "LABEL");
            // Formats des clés du commerce seulement : un disque système Linux (ext4) n'a rien à faire ici.
            if (type != "vfat" && type != "exfat" && type != "ntfs" && type != "hfsplus" && type != "iso9660") continue;
            long long sectors = 0;
            if (FILE* f = std::fopen(("/sys/class/block/" + d + "/size").c_str(), "r")) { if (std::fscanf(f, "%lld", &sectors) != 1) sectors = 0; std::fclose(f); }
            if (label.empty()) label = "Disque " + std::to_string((sectors * 512 + 500000000LL) / 1000000000LL) + " Go";
            found.push_back({d, label});
        }
        return found;
    }
    std::string open(const std::string& dev) {
        if (!validDev(dev)) return "";
        std::string dir = base + "/" + dev, type = tag(blkid(dev), "TYPE");
        ::mkdir(base.c_str(), 0755); ::mkdir(dir.c_str(), 0755);
        ::umount2(dir.c_str(), MNT_DETACH);
        std::string opt;
        if (type == "vfat") opt = "utf8,shortname=mixed";
        else if (type == "exfat" || type == "hfsplus" || type == "ntfs" || type == "iso9660") opt = "";
        else return "";
        if (type == "ntfs") type = "ntfs3";
        if (::mount(("/dev/" + dev).c_str(), dir.c_str(), type.c_str(), MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, opt.c_str()) != 0) {
            std::fprintf(stderr, "USB : %s (%s) : %s\n", dev.c_str(), type.c_str(), std::strerror(errno));
            return "";
        }
        return dir;
    }
    void close() {
        if (DIR* d = opendir(base.c_str())) {
            while (dirent* e = readdir(d)) if (e->d_name[0] != '.') {
                std::string dir = base + "/" + e->d_name;
                ::umount2(dir.c_str(), MNT_DETACH);
                ::rmdir(dir.c_str());
            }
            closedir(d);
        }
    }
};

int padForNote(int note) {
    for (int i = 0; i < 16; i++) if (PAD_NOTES[i] == note) return i;
    return -1;
}

}  // namespace

int main(int argc, char** argv) {
    std::string dataDir = "/data/mpcseq";
    bool cw = false, probe = false, flipTouch = false, showTouch = false, timing = false, atBoot = false;
    static std::atomic<bool> toAkai{false};
    int lastTouchX = 0, lastTouchY = 0; float touchMark = 0.f;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--rot" && i + 1 < argc) cw = std::string(argv[++i]) != "ccw";
        else if (a == "--data" && i + 1 < argc) dataDir = argv[++i];
        else if (a == "--probe-pads") probe = true;
        else if (a == "--flip-touch") flipTouch = true;
        else if (a == "--show-touch") showTouch = true;
        else if (a == "--timing") timing = true;
        else if (a == "--exporter" && i + 2 < argc) {   // un morceau pour Ableton : à côté de l'appli, sans la gêner
            setpriority(PRIO_PROCESS, 0, 19);
            std::string why = exportSong(dataDir, argv[i + 1], argv[i + 2]);
            std::printf("%s\n", why.empty() ? "ok" : why.c_str());
            return why.empty() ? 0 : 1;
        }
        else if (a == "--demarrage") atBoot = true;
    }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    if (!alsa.load()) return 1;

    // Ports du contrôleur : 0 = MPC Public, 1 = MPC Private (pads et boutons). Le reste : ExtMidi.
    std::vector<MidiIn> midi;
    std::string names[2] = {ctlPort(0), ctlPort(1)};
    const char* labels[2] = {"MPC Public", "MPC Private"};
    for (int i = 0; i < 2; i++) {
        MidiIn m; m.name = labels[i]; m.port = i;
        if (alsa.rawmidi_open(&m.h, &m.out, names[i].c_str(), RAWMIDI_NONBLOCK) == 0) midi.push_back(m);   // sortie : lumières
        else std::fprintf(stderr, "MIDI : %s indisponible\n", names[i].c_str());
    }

    if (probe) {   // repérage des pads : on affiche tout ce qui arrive, avec le port
        std::fprintf(stderr, "Tape les pads 1 à 16 dans l'ordre (Ctrl+C pour finir)\n");
        uint8_t buf[256];
        while (running) {
            for (auto& m : midi) {
                long n = alsa.rawmidi_read(m.h, buf, sizeof buf);
                if (n > 0) {
                    std::printf("%s :", m.name.c_str());
                    for (long k = 0; k < n; k++) std::printf(" %02X", buf[k]);
                    std::printf("\n");
                    std::fflush(stdout);
                }
            }
            usleep(2000);
        }
        return 0;
    }

    Engine engine;
    engine.setSampleRate(48000.f);
    App app(engine, dataDir);
    // Dual boot : lancé au démarrage par le service mpcseq, on propose MPCSeq ou le logiciel Akai.
    // /run est vidé à chaque démarrage : un redémarrage du programme (mise à jour) ne redemande pas.
    if (atBoot && access("/run/mpcseq-choisi", F_OK) != 0) {
        app.beginStartChoice(6.f);
        if (FILE* f = std::fopen("/run/mpcseq-choisi", "w")) std::fclose(f);
    }
    static Usb usb;
    usb.close();   // reste d'un arrêt brutal
    std::atexit([]() { usb.close(); });
    app.usbList = []() { return usb.list(); };
    app.usbOpen = [](const std::string& d) { return usb.open(d); };
    app.usbClose = []() { usb.close(); };
    app.startCatalog();
    // Recentrage des potards : demandé par le fil MIDI, envoyé par la boucle d'affichage, seule à écrire sur ces ports.
    static std::atomic<int> knobTo[2][4];
    for (auto& port : knobTo) for (auto& a : port) a = -1;
    app.onKnobCenter = [](int port, int k, int v) { if (port >= 0 && port < 2) knobTo[port][k] = v; };
    app.centerKnobs();
    app.onAkai = [&]() { toAkai = true; running = false; };
    app.onPowerOff = []() { std::system("systemctl --no-block poweroff"); };   // nous arrête proprement (SIGTERM)
    // Bouton power (le service Akai az01-pwrbtn garde l'extinction d'urgence par appui long).
    int powerFd = ::open("/dev/input/by-path/platform-gpio-keys-event", O_RDONLY | O_NONBLOCK);
    if (powerFd < 0) std::fprintf(stderr, "bouton power indisponible\n");
    ext.scan();
    app.setMidiPorts(ext.infos());

    Screen scr; scr.cw = cw;
    if (!scr.open()) return 1;
    Touch touch;
    touch.open();

    std::thread tOut(audioOut, &engine), tIn(audioIn, &engine);

    // Le MIDI (pads, boutons, prises DIN) a son propre fil, réveillé dès qu'un message arrive :
    // un coup de pad n'attend plus que l'écran soit dessiné. L'application est protégée par un
    // verrou que l'écran ne tient que pendant le calcul de l'image (quelques ms).
    std::mutex appMtx;
    std::thread tMidi([&]() {
        realtime(3, 75);
        std::vector<pollfd> fds;
        auto addFds = [&](void* h) {
            int n = h ? alsa.rawmidi_poll_count(h) : 0;
            if (n <= 0) return;
            std::vector<pollfd> p(n);
            alsa.rawmidi_poll_desc(h, p.data(), n);
            for (auto& d : p) fds.push_back(d);
        };
        bool rebuild = true;
        auto lastScan = std::chrono::steady_clock::now();
        uint8_t buf[256];
        while (running) {
            if (rebuild) {
                fds.clear();
                for (auto& m : midi) addFds(m.h);
                for (auto& d : ext.devs) addFds(d.in);
                rebuild = false;
            }
            int ready = poll(fds.data(), fds.size(), 100);
            // Branchements à chaud : un appareil qui apparaît ou disparaît.
            auto now = std::chrono::steady_clock::now();
            bool dead = false;
            for (auto& d : ext.devs) dead = dead || d.dead;
            if (dead || now - lastScan > std::chrono::seconds(2)) {
                lastScan = now;
                if (ext.scan()) {
                    std::lock_guard<std::mutex> lk(appMtx);
                    app.setMidiPorts(ext.infos());
                    rebuild = true;
                    continue;
                }
            }
            if (ready <= 0) continue;
            std::lock_guard<std::mutex> lk(appMtx);
            for (size_t i = 0; i < ext.devs.size(); i++) {
                ExtDev& d = ext.devs[i];
                if (!d.in || d.dead) continue;
                long n = alsa.rawmidi_read(d.in, buf, sizeof buf);
                if (n > 0) app.midiIn((int)i, buf, (int)n);
                else if (n < 0 && n != -EAGAIN) { std::lock_guard<std::mutex> lk2(ext.mtx); d.dead = true; }
            }
            for (auto& m : midi) {
                long n = alsa.rawmidi_read(m.h, buf, sizeof buf);
                if (n <= 0) continue;
                if (m.port == 1) {   // boutons de façade : une note par bouton sur le port « MPC Private »
                    {   // relevé brut des boutons (peu de trafic), pour trouver MENU et les autres
                        static int rawLogged = 0;
                        if (rawLogged < 400) {
                            rawLogged++;
                            std::fprintf(stderr, "brut port 1 :");
                            for (long k = 0; k < n; k++) std::fprintf(stderr, " %02X", buf[k]);
                            std::fprintf(stderr, "\n");
                        }
                    }
                    MidiMsg msg;
                    for (long k = 0; k < n; k++) {
                        if (!m.parser.push(buf[k], msg)) continue;
                        if (msg.type() == 0xB0) { qlink(app, 1, msg); continue; }
                        if (msg.type() != 0x90 || msg.d2 == 0) continue;
                        switch (msg.d1) {
                            case 82: app.button(Btn::PLAY); break;   // relevé le 19/12/2026
                            case 81: app.button(Btn::STOP); break;
                            case 73: app.button(Btn::REC); break;
                            case 80: app.button(Btn::OVERDUB); break;      // relevés le 20/12/2026
                            case 83: app.button(Btn::PLAY_START); break;
                            default: std::fprintf(stderr, "bouton inconnu : note %d\n", msg.d1); break;
                        }
                    }
                    continue;
                }
                if (m.port != 0) continue;
                if (std::memchr(buf, 0xF0, n)) {   // SysEx sur le port public : noté aussi
                    static int sxLogged = 0;
                    if (sxLogged++ < 100) {
                        std::fprintf(stderr, "brut port 0 :");
                        for (long k = 0; k < n && k < 48; k++) std::fprintf(stderr, " %02X", buf[k]);
                        std::fprintf(stderr, "\n");
                    }
                }
                // Pads de la MPC (pression continue ignorée pour l'instant).
                MidiMsg msg;
                for (long k = 0; k < n; k++) {
                    if (!m.parser.push(buf[k], msg)) continue;
                    if (msg.type() == 0xB0 && msg.d1 == 100) {   // grosse molette : 1 = un cran à droite, 127 = à gauche
                        app.wheel(msg.d2 < 64 ? msg.d2 : msg.d2 - 128);
                        continue;
                    }
                    if (msg.type() == 0xB0) { qlink(app, 0, msg); continue; }
                    if (msg.type() == 0xA0) continue;   // pression des pads
                    // Bouton MENU : note 123 sur le canal 1 du port public (relevé le 19/12/2026)
                    if (msg.channel() == 1 && msg.d1 == 123 && (msg.type() == 0x90 || msg.type() == 0x80)) {
                        if (msg.type() == 0x90 && msg.d2 > 0) app.button(Btn::MENU);
                        continue;
                    }
                    // UNDO : note 67 ; SHIFT : note 49, tenu (canal 1, relevés le 20/12/2026)
                    if (msg.channel() == 1 && (msg.d1 == 67 || msg.d1 == 49) && (msg.type() == 0x90 || msg.type() == 0x80)) {
                        bool down = msg.type() == 0x90 && msg.d2 > 0;
                        if (msg.d1 == 49) app.setShift(down);
                        else if (down) app.button(Btn::UNDO);
                        continue;
                    }
                    // MAIN : note 52 ; appui sur la grosse molette : note 111 (canal 1, relevés le 20/12/2026)
                    if (msg.channel() == 1 && (msg.d1 == 52 || msg.d1 == 111) && (msg.type() == 0x90 || msg.type() == 0x80)) {
                        bool down = msg.type() == 0x90 && msg.d2 > 0;
                        if (msg.d1 == 52) { if (down) app.button(Btn::MAIN); }
                        else app.wheelPush(down);
                        continue;
                    }
                    // Boutons - / + : notes 54 / 55 sur le canal 1 (relevé le 20/12/2026)
                    if (msg.channel() == 1 && (msg.d1 == 54 || msg.d1 == 55) && (msg.type() == 0x90 || msg.type() == 0x80)) {
                        Btn pm = msg.d1 == 54 ? Btn::MINUS : Btn::PLUS;
                        if (msg.type() == 0x90 && msg.d2 > 0) app.button(pm); else app.buttonUp(pm);
                        continue;
                    }
                    // PAD BANK A à D
                    if (msg.channel() == 1 && (msg.type() == 0x90 || msg.type() == 0x80)) {
                        int bank = -1;
                        for (int b = 0; b < 4; b++) if (msg.d1 == PAD_BANK_NOTES[b]) bank = b;
                        if (bank >= 0) {
                            if (msg.type() == 0x90 && msg.d2 > 0) app.padBankButton(bank);
                            continue;
                        }
                        bool known = false;
                        for (const auto& pb : PLAY_BUTTONS)
                            if (msg.d1 == pb.note) {
                                if (msg.type() == 0x90 && msg.d2 > 0) app.button(pb.btn); else app.buttonUp(pb.btn);
                                known = true;
                            }
                        if (known) continue;
                        if (msg.d1 == COPY_NOTE) {
                            if (msg.type() == 0x90 && msg.d2 > 0) app.button(Btn::COPY);
                            continue;
                        }
                        if (msg.type() == 0x90 && msg.d2 > 0 && msg.d1 != 53)
                            std::fprintf(stderr, "bouton canal 1 inconnu : note %d\n", msg.d1);
                    }
                    // Bouton TAP : note 53 sur le canal 1 du port public (relevé le 20/12/2026 ;
                    // le pad 16 a la même note, mais sur le canal 10)
                    if (msg.channel() == 1 && msg.d1 == 53 && (msg.type() == 0x90 || msg.type() == 0x80)) {
                        if (msg.type() == 0x90 && msg.d2 > 0) app.button(Btn::TAP);
                        continue;
                    }
                    int pad = padForNote(msg.d1);
                    if (pad < 0 || msg.channel() != 10) {
                        static int otherLogged = 0;
                        if (otherLogged++ < 200) std::fprintf(stderr, "port 0 autre : %02X %d %d\n", msg.status, msg.d1, msg.d2);
                    }
                    if (pad < 0 || msg.channel() != 10) continue;   // les pads parlent sur le canal 10
                    if (msg.type() == 0x90 && msg.d2 > 0) app.padDown(pad, msg.d2);
                    else if (msg.type() == 0x80 || msg.type() == 0x90) app.padUp(pad);
                }
            }
        }
    });

    // Envoi des notes vers les appareils MIDI (sortie de chaque piste), toutes les millisecondes.
    std::thread tSend([&]() {
        realtime(3, 72);
        auto t0 = std::chrono::steady_clock::now();
        while (running) {
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            engine.pumpMidiOut(ms, [&](int port, const uint8_t* b, int len) { ext.send(port, b, len); });
            usleep(1000);
        }
        // Tout couper en partant : pas de note bloquée sur les appareils.
        for (int ch = 0; ch < 16; ch++) {
            uint8_t off[3] = {(uint8_t)(0xB0 | ch), 123, 0};
            for (size_t p = 0; p < ext.devs.size(); p++) ext.send((int)p, off, 3);
        }
    });

    void* outPublic = nullptr; void* outPrivate = nullptr;
    for (auto& m : midi) { if (m.port == 0) outPublic = m.out; if (m.port == 1) outPrivate = m.out; }
    uint32_t padShown[16]; for (auto& c : padShown) c = 0xFFFFFFFF;
    int btnShown[17]; for (int& b : btnShown) b = -1;
    const int BTN_NOTES[17] = {82, 81, 73, 123, 53, 54, 55, 52, 67, 49, COPY_NOTE, 83, 80, 11, 39, 40, 9};   // PLAY, STOP, REC, MENU, TAP, -, +, MAIN, UNDO, SHIFT, COPY, PLAY START, OVERDUB, NOTE REPEAT, FULL LEVEL, 16 LEVELS, ERASE (= leur note)
    const Btn BTN_IDS[17] = {Btn::PLAY, Btn::STOP, Btn::REC, Btn::MENU, Btn::TAP, Btn::MINUS, Btn::PLUS, Btn::MAIN, Btn::UNDO, Btn::SHIFT, Btn::COPY,
                             Btn::PLAY_START, Btn::OVERDUB, Btn::NOTE_REPEAT, Btn::FULL_LEVEL, Btn::LEVELS16, Btn::ERASE};

    auto last = std::chrono::steady_clock::now();
    auto lastStats = last;
    uint32_t padNow[16]; int btnNow[17];
    int bankShown[4] = {-1, -1, -1, -1}, bankNow[4];
    while (running) {
        // On attend le tactile (ou l'image suivante), sans tourner pour rien.
        if (touch.fd >= 0) { pollfd p{touch.fd, POLLIN, 0}; poll(&p, 1, 4); } else usleep(4000);
        std::unique_lock<std::mutex> lk(appMtx);
        // Tactile
        if (touch.fd >= 0) {
            input_event ev;
            while (read(touch.fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
                if (touch.logged < 60) {   // journal des premiers événements bruts
                    std::fprintf(stderr, "évt %d %d %d\n", ev.type, ev.code, ev.value);
                    touch.logged++;
                }
                if (ev.type == EV_ABS) {
                    switch (ev.code) {
                        case ABS_MT_SLOT: touch.slot = ev.value; break;
                        case ABS_MT_TRACKING_ID: if (touch.slot == 0) touch.down = ev.value >= 0; break;
                        case ABS_MT_POSITION_X: if (touch.slot == 0) { touch.x = ev.value; touch.moved = true; } break;
                        case ABS_MT_POSITION_Y: if (touch.slot == 0) { touch.y = ev.value; touch.moved = true; } break;
                        case ABS_X: touch.x = ev.value; touch.moved = true; break;
                        case ABS_Y: touch.y = ev.value; touch.moved = true; break;
                        default: break;
                    }
                }
                else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) touch.down = ev.value != 0;
                else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                    // Le tactile parle déjà en paysage (X sur la longueur) : on le met à l'échelle
                    // de l'application, retourné si l'image est tournée dans l'autre sens.
                    // Mesuré sur la machine : les axes sont croisés. Le Y brut suit la largeur de
                    // notre écran (de droite à gauche), le X brut suit la hauteur.
                    int ax = (touch.maxY - touch.y) * App::W / std::max(1, touch.maxY - touch.minY);
                    int ay = (touch.x - touch.minX) * App::H / std::max(1, touch.maxX - touch.minX);
                    if (flipTouch) { ax = App::W - 1 - ax; ay = App::H - 1 - ay; }
                    ax = std::clamp(ax, 0, App::W - 1); ay = std::clamp(ay, 0, App::H - 1);
                    lastTouchX = ax; lastTouchY = ay; touchMark = 1.5f;
                    if (touch.down != touch.wasDown)
                        std::fprintf(stderr, "toucher %s : brut %d,%d → écran %d,%d\n", touch.down ? "appui" : "lâché",
                                     touch.x, touch.y, ax, ay);
                    if (touch.down && !touch.wasDown) app.touchDown(ax, ay);
                    else if (touch.down && touch.moved) app.touchMove(ax, ay);
                    else if (!touch.down && touch.wasDown) app.touchUp(ax, ay);
                    touch.wasDown = touch.down; touch.moved = false;
                }
            }
        }
        if (powerFd >= 0) {
            input_event pe;
            while (read(powerFd, &pe, sizeof pe) == (ssize_t)sizeof pe)
                if (pe.type == EV_KEY && pe.code == KEY_POWER && pe.value == 1) app.powerButton();
        }
        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - last).count();
        if (dt >= 1.f / 60.f) {
            last = now;
            auto t0 = std::chrono::steady_clock::now();
            app.update(dt);
            app.render();
            for (int p = 0; p < 16; p++) padNow[p] = app.padColor(p);
            for (int b = 0; b < 17; b++) btnNow[b] = app.buttonLit(BTN_IDS[b]) ? 3 : 1;
            for (int b = 0; b < 4; b++) bankNow[b] = app.currentBank() == b ? 3 : 1;
            lk.unlock();    // l'image est prête : le MIDI peut reprendre la main pendant la rotation
            auto t1 = std::chrono::steady_clock::now();
            if (showTouch && touchMark > 0.f) {   // repère du dernier toucher, pour le réglage
                touchMark -= dt;
                static Canvas tmp(App::W, App::H);
                tmp.blit(app.screen(), 0, 0);
                tmp.disc(lastTouchX, lastTouchY, 14, 0xFF00FF);
                tmp.disc(lastTouchX, lastTouchY, 5, 0xFFFFFF);
                scr.show(tmp);
            } else scr.show(app.screen());
            auto t2 = std::chrono::steady_clock::now();
            if (timing) {
                static double rSum = 0, sSum = 0, rMax = 0, sMax = 0; static int frames = 0;
                double r = std::chrono::duration<double, std::milli>(t1 - t0).count();
                double sh = std::chrono::duration<double, std::milli>(t2 - t1).count();
                rSum += r; sSum += sh; rMax = std::max(rMax, r); sMax = std::max(sMax, sh);
                if (++frames == 300) {
                    std::fprintf(stderr, "dessin %.1f ms (max %.1f), rotation %.1f ms (max %.1f)\n",
                                 rSum / frames, rMax, sSum / frames, sMax);
                    rSum = sSum = rMax = sMax = 0; frames = 0;
                }
            }
            for (int k = 0; k < 4; k++) {
                int v = knobTo[0][k].exchange(-1);
                if (v >= 0) buttonLed(outPublic, QLINK_CC[k], v);
                v = knobTo[1][k].exchange(-1);
                if (v >= 0) buttonLed(outPrivate, QLINK_CC[k], v);
            }
            // Lumières : seulement ce qui a changé.
            for (int p = 0; p < 16; p++)
                if (padNow[p] != padShown[p]) { padLed(outPublic, p, padNow[p]); padShown[p] = padNow[p]; }
            for (int b = 0; b < 17; b++)
                if (btnNow[b] != btnShown[b]) { buttonLed(outPrivate, BTN_NOTES[b], btnNow[b]); btnShown[b] = btnNow[b]; }
            for (int b = 0; b < 4; b++)
                if (bankNow[b] != bankShown[b]) { buttonLed(outPrivate, PAD_BANK_NOTES[b], bankNow[b]); bankShown[b] = bankNow[b]; }
            if (timing && now - lastStats > std::chrono::seconds(10)) {
                lastStats = now;
                std::fprintf(stderr, "son : %d décrochage(s) depuis le départ\n", xruns.load());
            }
        }
    }
    running = false;
    tOut.join(); tIn.join(); tMidi.join(); tSend.join();
    app.saveNow();
    scr.clear();
    for (int p = 0; p < 16; p++) padLed(outPublic, p, 0);
    for (int b = 0; b < 17; b++) buttonLed(outPrivate, BTN_NOTES[b], 0);
    for (int b = 0; b < 4; b++) buttonLed(outPrivate, PAD_BANK_NOTES[b], 0);
    for (auto& m : midi) { alsa.rawmidi_close(m.h); if (m.out) alsa.rawmidi_close(m.out); }
    ext.closeAll();
    if (toAkai) {
        std::fprintf(stderr, "passage au logiciel Akai\n");
        // Lancé par le service : le service démarre Akai quand on sort avec ce code.
        // Lancé à la main : on le démarre nous-mêmes.
        if (!std::getenv("INVOCATION_ID")) std::system("systemctl start acvs.service");
        return 42;
    }
    return 0;
}

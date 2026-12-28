// Sauvetage : lit le morceau dans la mémoire de MPCSeq en marche (sans l'arrêter ni le modifier)
// et l'écrit dans un fichier projet. Doit être compilé avec les mêmes sources (song.h, instruments.h,
// sample.h) et les mêmes options que le mpcseq qui tourne.
// Usage : rescue <pid> <fichier de sortie>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <sys/uio.h>
#include <unistd.h>
#define private public
#define protected public
#include "../core/song.h"
#include "../core/project.h"
#undef private
#undef protected

static pid_t pid;

static bool rd(uintptr_t addr, void* dst, size_t n) {
    iovec local{dst, n}, remote{(void*)addr, n};
    return process_vm_readv(pid, &local, 1, &remote, 1, 0) == (ssize_t)n;
}

template <class T> static T at(const unsigned char* raw, size_t off) { T v; std::memcpy(&v, raw + off, sizeof v); return v; }
static size_t offOf(const void* field, const void* base) { return (size_t)((const char*)field - (const char*)base); }

// ---- disposition des std::string, std::vector, unique_ptr et shared_ptr, apprise sur des objets locaux
static int strDataWord = -1, strSizeWord = -1, strShortData = 0, strLongFlag = 0, strShortShift = 0;
static int vecBeginWord = -1, vecEndWord = -1;

static bool calibrate() {
    std::string s(40, 'x'), sh = "ab";
    uint32_t w[8] = {};
    std::memcpy(w, &s, sizeof s);
    for (int i = 0; i < (int)(sizeof s / 4); i++) {
        if (w[i] == (uint32_t)(uintptr_t)s.data()) strDataWord = i;
        if (w[i] == 40) strSizeWord = i;
    }
    unsigned char bl = *(unsigned char*)&s, bs = *(unsigned char*)&sh;
    strLongFlag = bl & 1;
    if ((bs & 1) == strLongFlag) return false;
    strShortData = (int)(sh.data() - (const char*)&sh);
    if ((bs >> 1) == 2) strShortShift = 1; else if (bs == 2) strShortShift = 0; else return false;
    std::vector<Note> v;
    v.reserve(8);      // taille 3, place 8 : la fin et la réserve ne se confondent pas
    v.resize(3);
    uint32_t vw[3];
    std::memcpy(vw, &v, sizeof vw);
    for (int i = 0; i < 3; i++) {
        if (vw[i] == (uint32_t)(uintptr_t)v.data()) vecBeginWord = i;
        if (vw[i] == (uint32_t)(uintptr_t)(v.data() + 3)) vecEndWord = i;
        if (vw[i] == (uint32_t)(uintptr_t)(v.data() + 8) && vecEndWord == i) vecEndWord = -1;
    }
    std::unique_ptr<int> u(new int(1));
    std::shared_ptr<int> sp = std::make_shared<int>(2);
    uint32_t uw, sw;
    std::memcpy(&uw, &u, 4); std::memcpy(&sw, &sp, 4);
    return strDataWord >= 0 && strSizeWord >= 0 && vecBeginWord >= 0 && vecEndWord >= 0 &&
           uw == (uint32_t)(uintptr_t)u.get() && sw == (uint32_t)(uintptr_t)sp.get() &&
           sizeof(std::unique_ptr<Instrument>) == 4;
}

static std::string remoteString(uintptr_t addr) {
    unsigned char buf[sizeof(std::string)];
    if (!rd(addr, buf, sizeof buf)) return "";
    if ((buf[0] & 1) == strLongFlag) {
        uint32_t w[sizeof buf / 4];
        std::memcpy(w, buf, sizeof buf);
        uint32_t size = w[strSizeWord];
        if (size > 4096) return "";
        std::string out(size, '\0');
        if (size && !rd(w[strDataWord], &out[0], size)) return "";
        return out;
    }
    int size = strShortShift ? buf[0] >> 1 : buf[0];
    if (size > (int)sizeof buf - strShortData) return "";
    return std::string((const char*)buf + strShortData, size);
}

template <class T> static std::vector<T> remoteVector(const unsigned char* raw, size_t off) {
    uint32_t b = at<uint32_t>(raw, off + 4 * vecBeginWord), e = at<uint32_t>(raw, off + 4 * vecEndWord);
    std::vector<T> out;
    if (e < b || (e - b) % sizeof(T) || (e - b) / sizeof(T) > 100000) return out;
    out.resize((e - b) / sizeof(T));
    if (!out.empty() && !rd(b, out.data(), e - b)) out.clear();
    return out;
}

// Cherche le morceau : les 4 pistes ont des couleurs fixes, à un sizeof(Track) d'intervalle.
static uintptr_t findSong() {
    static Song ref;
    size_t colorOff = offOf(&ref.tracks[0].color, &ref);
    const uint32_t COLORS[4] = {0xE8743B, 0xE8C547, 0x8FD14F, 0x4AA3DF};
    std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
    std::string line;
    std::vector<uintptr_t> found;
    while (std::getline(maps, line)) {
        unsigned long a, b; char perms[5] = {};
        if (std::sscanf(line.c_str(), "%lx-%lx %4s", &a, &b, perms) != 3 || perms[0] != 'r' || perms[1] != 'w') continue;
        std::vector<uint32_t> chunk;
        for (uintptr_t p = a; p < b; p += 1 << 20) {
            size_t n = std::min<uintptr_t>(b - p, 1 << 20);
            chunk.resize(n / 4);
            if (!rd(p, chunk.data(), n)) continue;
            for (size_t i = 0; i < chunk.size(); i++) {
                if (chunk[i] != COLORS[0]) continue;
                uintptr_t addr = p + i * 4;
                bool ok = true;
                for (int t = 1; t < 4 && ok; t++) {
                    uint32_t c = 0;
                    ok = rd(addr + t * sizeof(Track), &c, 4) && c == COLORS[t];
                }
                if (!ok) continue;
                uintptr_t song = addr - colorOff;
                std::vector<unsigned char> raw(sizeof(Song));
                if (!rd(song, raw.data(), raw.size())) continue;
                float bpm = at<float>(raw.data(), offOf(&ref.bpm, &ref));
                bool types = true;
                for (int t = 0; t < 4; t++) types = types && at<int>(raw.data(), offOf(&ref.tracks[t].type, &ref)) == t;
                if (bpm >= 20.f && bpm <= 400.f && types) found.push_back(song);
            }
        }
    }
    if (found.size() != 1) { std::fprintf(stderr, "morceau trouvé %zu fois : abandon\n", found.size()); return 0; }
    return found[0];
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage : %s <pid> <sortie>\n", argv[0]); return 1; }
    pid = std::atoi(argv[1]);
    if (!calibrate()) { std::fprintf(stderr, "disposition mémoire inattendue : abandon\n"); return 1; }
    uintptr_t songAddr = findSong();
    if (!songAddr) return 1;

    static Song ref;
    std::vector<unsigned char> raw(sizeof(Song));
    if (!rd(songAddr, raw.data(), raw.size())) return 1;
    const unsigned char* R = raw.data();

    Song out;
    makeDemoSong(out);
    out.bpm = at<float>(R, offOf(&ref.bpm, &ref));
    DrumKit refKit(false);
    Param refParam;
    Sample refSample;
    for (int t = 0; t < NTRACKS; t++) {
        Track& tr = out.tracks[t];
        const Track& rt = ref.tracks[t];
        tr.volume = at<float>(R, offOf(&rt.volume, &ref));
        tr.mute = at<bool>(R, offOf(&rt.mute, &ref));
        tr.viewBase = at<int>(R, offOf(&rt.viewBase, &ref));
        for (int s = 0; s < NSCENES; s++) {
            Clip& c = tr.clips[s];
            const Clip& rc = rt.clips[s];
            c = Clip();
            c.exists = at<bool>(R, offOf(&rc.exists, &ref));
            if (!c.exists) continue;
            c.len = at<int>(R, offOf(&rc.len, &ref));
            c.name = remoteString(songAddr + offOf(&rc.name, &ref));
            c.notes = remoteVector<Note>(R, offOf(&rc.notes, &ref));
            std::printf("piste %d scène %d : « %s », %d ticks, %zu notes\n", t + 1, s + 1, c.name.c_str(), c.len, c.notes.size());
        }
        // Instrument : réglages, niveaux et réglages des sons, samples
        uint32_t instAddr = at<uint32_t>(R, offOf(&rt.inst, &ref));
        if (!instAddr) continue;
        size_t instSize = tr.isKit() ? sizeof(DrumKit) : t == 2 ? sizeof(AcidBass) : sizeof(PolySynth);
        std::vector<unsigned char> ir(instSize);
        if (!rd(instAddr, ir.data(), instSize)) continue;
        size_t paramsOff = offOf(&refKit.params, &refKit);   // même place dans tous les instruments
        std::vector<unsigned char> pr;
        {
            uint32_t b = at<uint32_t>(ir.data(), paramsOff + 4 * vecBeginWord), e = at<uint32_t>(ir.data(), paramsOff + 4 * vecEndWord);
            if (e > b && (e - b) % sizeof(Param) == 0 && (e - b) / sizeof(Param) == tr.inst->params.size()) {
                pr.resize(e - b);
                if (rd(b, pr.data(), pr.size()))
                    for (size_t i = 0; i < tr.inst->params.size(); i++)
                        tr.inst->params[i].value = at<float>(pr.data(), i * sizeof(Param) + offOf(&refParam.value, &refParam));
            }
        }
        if (auto* dk = dynamic_cast<DrumKit*>(tr.inst.get())) {
            std::memcpy(dk->levelDb, ir.data() + offOf(refKit.levelDb, &refKit), sizeof dk->levelDb);
            std::memcpy(dk->soundParam, ir.data() + offOf(refKit.soundParam, &refKit), sizeof dk->soundParam);
            for (int s = 0; s < 16; s++) {
                uint32_t sp = at<uint32_t>(ir.data(), offOf(&refKit.samples[s], &refKit));
                if (!sp) continue;
                auto smp = std::make_shared<Sample>();
                smp->path = remoteString(sp + offOf(&refSample.path, &refSample));
                smp->name = remoteString(sp + offOf(&refSample.name, &refSample));
                if (!smp->path.empty()) { dk->setSample(s, smp); std::printf("piste %d pad %d : sample %s\n", t + 1, s + 1, smp->path.c_str()); }
            }
        }
        if (auto* ps = dynamic_cast<PolySynth*>(tr.inst.get())) {
            PolySynth refSyn;
            uint32_t sp = at<uint32_t>(ir.data(), offOf(&refSyn.sample, &refSyn));
            if (sp) {
                auto smp = std::make_shared<Sample>();
                smp->path = remoteString(sp + offOf(&refSample.path, &refSample));
                if (!smp->path.empty()) ps->sample = smp;
            }
        }
    }
    if (!saveProject(out, argv[2])) { std::fprintf(stderr, "écriture impossible : %s\n", argv[2]); return 1; }
    std::printf("tempo %g — enregistré dans %s\n", out.bpm, argv[2]);
    return 0;
}

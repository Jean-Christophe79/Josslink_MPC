#include "sample.h"
#include <mutex>
#include <unistd.h>
#include <map>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <set>

// ---------------------------------------------------------------- WAV

namespace {
uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }

std::string baseName(const std::string& path) {
    size_t s = path.find_last_of('/');
    std::string n = s == std::string::npos ? path : path.substr(s + 1);
    size_t d = n.find_last_of('.');
    return d == std::string::npos ? n : n.substr(0, d);
}
}  // namespace

SamplePtr loadWav(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    std::vector<uint8_t> d;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size < 44) { std::fclose(f); return nullptr; }
    d.resize((size_t)size);
    size_t got = std::fread(d.data(), 1, d.size(), f);
    std::fclose(f);
    if (got != d.size()) return nullptr;
    SamplePtr s = parseWav(d.data(), d.size());
    if (s) { s->path = path; s->name = baseName(path); }
    return s;
}

SamplePtr parseWav(const uint8_t* d, size_t size) {
    if (size < 44 || std::memcmp(d, "RIFF", 4) || std::memcmp(d + 8, "WAVE", 4)) return nullptr;
    int fmt = 0, ch = 0, bits = 0; uint32_t rate = 0;
    const uint8_t* data = nullptr; size_t dataLen = 0;
    for (size_t off = 12; off + 8 <= size;) {
        uint32_t len = rd32(&d[off + 4]);
        const uint8_t* body = &d[off + 8];
        size_t avail = size - off - 8;
        if (!std::memcmp(&d[off], "fmt ", 4) && len >= 16) {
            fmt = rd16(body); ch = rd16(body + 2); rate = rd32(body + 4); bits = rd16(body + 14);
            if (fmt == 0xFFFE && len >= 26) fmt = rd16(body + 24);  // WAVE_FORMAT_EXTENSIBLE
        } else if (!std::memcmp(&d[off], "data", 4)) {
            data = body; dataLen = std::min<size_t>(len, avail);
        }
        off += 8 + len + (len & 1);
    }
    if (!data || ch < 1 || rate == 0) return nullptr;
    if (!(fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) && !(fmt == 3 && bits == 32)) return nullptr;

    int bps = bits / 8;
    size_t frames = dataLen / (bps * ch);
    auto s = std::make_shared<Sample>();
    s->sr = (float)rate;
    s->L.resize(frames); s->R.resize(frames);
    auto sampleAt = [&](const uint8_t* p) -> float {
        switch (bits) {
            case 8:  return (p[0] - 128) / 128.f;
            case 16: return (int16_t)rd16(p) / 32768.f;
            case 24: { int32_t v = (int32_t)(p[0] << 8 | p[1] << 16 | (uint32_t)p[2] << 24) >> 8; return v / 8388608.f; }
            default:
                if (fmt == 3) { float v; std::memcpy(&v, p, 4); return v; }
                return (int32_t)rd32(p) / 2147483648.f;
        }
    };
    for (size_t i = 0; i < frames; i++) {
        const uint8_t* p = data + i * bps * ch;
        s->L[i] = sampleAt(p);
        s->R[i] = ch > 1 ? sampleAt(p + bps) : s->L[i];
    }
    return s;
}

bool saveWav(const Sample& s, const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    uint32_t frames = (uint32_t)s.frames(), rate = (uint32_t)std::lround(s.sr);
    uint32_t dataLen = frames * 6;
    auto w32 = [&](uint32_t v) { uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; std::fwrite(b, 1, 4, f); };
    auto w16 = [&](uint16_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; std::fwrite(b, 1, 2, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataLen); std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(1); w16(2); w32(rate); w32(rate * 6); w16(6); w16(24);
    std::fwrite("data", 1, 4, f); w32(dataLen);
    std::vector<uint8_t> buf(frames * 6);
    for (uint32_t i = 0; i < frames; i++) {
        float ch[2] = {s.L[i], s.R[i]};
        for (int c = 0; c < 2; c++) {
            float v = std::fmax(-1.f, std::fmin(1.f, ch[c]));
            int32_t x = (int32_t)std::lround(v * 8388607.f);
            uint8_t* p = &buf[i * 6 + c * 3];
            p[0] = (uint8_t)x; p[1] = (uint8_t)(x >> 8); p[2] = (uint8_t)(x >> 16);
        }
    }
    bool ok = std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
    return std::fclose(f) == 0 && ok;
}

// ---------------------------------------------------------------- édition

SamplePtr cropSample(const Sample& s, size_t start, size_t end) {
    end = std::min(end, s.frames());
    start = std::min(start, end);
    auto r = std::make_shared<Sample>(s);
    r->L.assign(s.L.begin() + start, s.L.begin() + end);
    r->R.assign(s.R.begin() + start, s.R.begin() + end);
    // Petits fondus (2 ms) pour éviter les clics aux bords de la coupe.
    size_t fade = std::min<size_t>((size_t)(s.sr * 0.002f), r->frames() / 2);
    for (size_t i = 0; i < fade; i++) {
        float g = (float)i / fade;
        r->L[i] *= g; r->R[i] *= g;
        r->L[r->frames() - 1 - i] *= g; r->R[r->frames() - 1 - i] *= g;
    }
    return r;
}

SamplePtr trimSample(const Sample& s, size_t start, size_t end, size_t fadeIn, size_t fadeOut) {
    end = std::min(end, s.frames());
    start = std::min(start, end);
    auto r = std::make_shared<Sample>();
    r->name = s.name; r->path = s.path; r->sr = s.sr;
    r->L.assign(s.L.begin() + start, s.L.begin() + end);
    r->R.assign(s.R.begin() + start, s.R.begin() + end);
    size_t n = r->frames(), click = std::min<size_t>((size_t)(s.sr * 0.002f), n / 2);
    if (start > 0) fadeIn = std::max(fadeIn, click);
    if (end < s.frames()) fadeOut = std::max(fadeOut, click);
    fadeIn = std::min(fadeIn, n); fadeOut = std::min(fadeOut, n);
    for (size_t i = 0; i < fadeIn; i++) { float g = (float)i / fadeIn; r->L[i] *= g; r->R[i] *= g; }
    for (size_t i = 0; i < fadeOut; i++) { float g = (float)i / fadeOut; r->L[n - 1 - i] *= g; r->R[n - 1 - i] *= g; }
    return r;
}

// WSOLA : le son est repris par morceaux de 30 ms qui se croisent ; chaque morceau est cherché à 10 ms près, là où
// il prolonge le mieux le précédent.
SamplePtr stretchSample(const Sample& s, double ratio) {
    const size_t n = s.frames();
    auto r = std::make_shared<Sample>();
    r->name = s.name; r->path = s.path; r->sr = s.sr;
    const size_t m = std::max<size_t>(1, (size_t)std::llround(n * ratio));
    if (n < 2 || ratio <= 0) { r->L = s.L; r->R = s.R; return r; }
    const long hop = std::max<long>(32, std::lround(s.sr * 0.015)), win = hop * 2, look = std::lround(s.sr * 0.010);
    std::vector<float> mono(n), weight(m, 0.f), w(win);
    for (size_t i = 0; i < n; i++) mono[i] = s.L[i] + s.R[i];
    for (long i = 0; i < win; i++) w[i] = 0.5f - 0.5f * std::cos(2.0 * M_PI * (i + 0.5) / win);
    r->L.assign(m, 0.f); r->R.assign(m, 0.f);
    auto at = [&](long i) { return i >= 0 && i < (long)n ? mono[i] : 0.f; };
    auto match = [&](long a, long b, long step) {   // ressemblance de deux morceaux
        double xy = 0, yy = 1e-9;
        for (long i = 0; i < hop; i += step) { float x = at(a + i), y = at(b + i); xy += x * y; yy += y * y; }
        return xy / std::sqrt(yy);
    };
    long prev = 0;
    for (long k = 0; k * hop < (long)m; k++) {
        long pos = 0;
        if (k) {
            long ideal = std::lround(k * hop / ratio), next = prev + hop, best = ideal;
            double top = -1e30;
            for (long d = -look; d <= look; d += 4) { double v = match(next, ideal + d, 4); if (v > top) { top = v; best = ideal + d; } }
            long c = best;
            for (long d = c - 3; d <= c + 3; d++) { double v = match(next, d, 2); if (d == c - 3 || v > top) { top = v; best = d; } }
            pos = best;
        }
        for (long i = 0; i < win; i++) {
            size_t o = (size_t)(k * hop + i);
            if (o >= m) break;
            float g = k == 0 && i < hop ? 1.f : w[i];
            weight[o] += g;
            long q = pos + i;
            if (q >= 0 && q < (long)n) { r->L[o] += g * s.L[q]; r->R[o] += g * s.R[q]; }
        }
        prev = pos;
    }
    for (size_t i = 0; i < m; i++) if (weight[i] > 1e-3f) { r->L[i] /= weight[i]; r->R[i] /= weight[i]; }
    return r;
}

SamplePtr normalizeSample(const Sample& s) {
    float peak = 0.f;
    for (size_t i = 0; i < s.frames(); i++) peak = std::max({peak, std::fabs(s.L[i]), std::fabs(s.R[i])});
    auto r = std::make_shared<Sample>(s);
    if (peak < 1e-6f) return r;
    float g = 0.98f / peak;   // -0,2 dB
    for (size_t i = 0; i < r->frames(); i++) { r->L[i] *= g; r->R[i] *= g; }
    return r;
}

SamplePtr reverseSample(const Sample& s) {
    auto r = std::make_shared<Sample>(s);
    std::reverse(r->L.begin(), r->L.end());
    std::reverse(r->R.begin(), r->R.end());
    return r;
}

// ---------------------------------------------------------------- enregistreur

void Recorder::append(float l, float r) {
    if (recFrames_ >= recL.size()) { state_ = IDLE; return; }   // durée maximale atteinte
    recL[recFrames_] = l; recR[recFrames_] = r; recFrames_++;
}

void Recorder::feed(const float* lr, int frames, float inputRate) {
    std::lock_guard<std::mutex> lk(m);
    if (rate_ != inputRate) {
        rate_ = inputRate;
        preL.assign((size_t)(rate_ * 0.02f) + 1, 0.f);
        preR.assign(preL.size(), 0.f);
        prePos = preFill = 0;
    }
    float g = std::pow(10.f, gainDb / 20.f);
    float thr = std::pow(10.f, thresholdDb / 20.f);
    int mode = channelMode;
    bool monOn = monitor;
    float pl = peakL, pr = peakR;
    for (int i = 0; i < frames; i++) {
        float l = lr[2 * i] * g, r = lr[2 * i + 1] * g;
        if (mode == 1) r = l; else if (mode == 2) l = r;
        pl = std::max(pl, std::fabs(l)); pr = std::max(pr, std::fabs(r));
        State st = state_;
        if (st == ARMED) {
            if (std::fabs(l) >= thr || std::fabs(r) >= thr) {
                // Le seuil est franchi : on garde les ~20 ms d'avant puis on enregistre.
                state_ = RECORDING;
                size_t n = preFill, startIdx = (prePos + preL.size() - preFill) % preL.size();
                for (size_t k = 0; k < n; k++) {
                    size_t idx = (startIdx + k) % preL.size();
                    append(preL[idx], preR[idx]);
                }
                append(l, r);
            } else {
                preL[prePos] = l; preR[prePos] = r;
                prePos = (prePos + 1) % preL.size();
                if (preFill < preL.size()) preFill++;
            }
        } else if (st == RECORDING) {
            append(l, r);
        }
        if (monOn) {
            size_t w = monW.load(std::memory_order_relaxed);
            if (w - monR.load(std::memory_order_acquire) < MON) {
                mon[(w % MON) * 2] = l; mon[(w % MON) * 2 + 1] = r;
                monW.store(w + 1, std::memory_order_release);
            }
        }
    }
    peakL = pl; peakR = pr;
}

void Recorder::mixMonitor(float* lr, int frames, float outRate) {
    if (!monitor || rate_ <= 0) { monR.store(monW.load()); return; }
    size_t r = monR.load(std::memory_order_relaxed);
    size_t w = monW.load(std::memory_order_acquire);
    // Si l'écoute a pris trop de retard (horloges différentes), on rattrape.
    if (w - r > (size_t)(rate_ * 0.08f)) r = w - (size_t)(rate_ * 0.02f);
    double step = rate_ / outRate;
    for (int i = 0; i < frames; i++) {
        if (r + 1 >= w) break;
        float t = (float)monFrac;
        size_t a = r % MON, b = (r + 1) % MON;
        lr[2 * i] += mon[a * 2] + (mon[b * 2] - mon[a * 2]) * t;
        lr[2 * i + 1] += mon[a * 2 + 1] + (mon[b * 2 + 1] - mon[a * 2 + 1]) * t;
        monFrac += step;
        while (monFrac >= 1.0) { monFrac -= 1.0; r++; }
    }
    monR.store(r, std::memory_order_release);
}

void Recorder::arm() {
    std::lock_guard<std::mutex> lk(m);
    float rate = rate_ > 0 ? rate_ : 48000.f;
    recL.assign((size_t)(rate * MAX_SECONDS), 0.f);
    recR.assign(recL.size(), 0.f);
    recFrames_ = 0; preFill = 0;
    state_ = ARMED;
}

void Recorder::start() {
    arm();
    state_ = RECORDING;
}

void Recorder::cancel() {
    std::lock_guard<std::mutex> lk(m);
    state_ = IDLE;
    recFrames_ = 0;
}

SamplePtr Recorder::stop() {
    std::lock_guard<std::mutex> lk(m);
    State was = state_;
    state_ = IDLE;
    if (was == ARMED || recFrames_ == 0) { recFrames_ = 0; return nullptr; }
    auto s = std::make_shared<Sample>();
    s->sr = rate_ > 0 ? rate_ : 48000.f;
    s->L.assign(recL.begin(), recL.begin() + recFrames_);
    s->R.assign(recR.begin(), recR.begin() + recFrames_);
    recFrames_ = 0;
    std::vector<float>().swap(recL);
    std::vector<float>().swap(recR);
    return s;
}

namespace {
std::mutex titlesMtx;                 // le catalogue lit depuis son fil
std::set<std::string> songTitles;     // sans numéro devant
// « 05_Dans le cul » → « Dans le cul » ; vrai s'il y avait un numéro
bool bareSong(std::string& t) {
    size_t d = 0;
    while (d < t.size() && d < 4 && std::isdigit((unsigned char)t[d])) d++;
    if (d < 1 || d > 3 || d >= t.size() || t[d] != '_') return false;
    t.erase(0, d + 1);
    return true;
}
bool isSong(std::string t) { bareSong(t); return songTitles.count(t) > 0; }
}  // namespace

void setSongTitles(const std::vector<std::string>& titles) {
    std::lock_guard<std::mutex> lk(titlesMtx);
    songTitles.clear();
    for (std::string t : titles) { bareSong(t); songTitles.insert(t); }
}

int drumSetPad(const std::string& path, std::string* set, std::string* title) {
    std::string n = baseName(path);
    size_t i = n.rfind(" - PAD");
    if (i == std::string::npos || i == 0 || i + 9 >= n.size() || n[i + 8] != '_') return -1;
    if (!std::isdigit((unsigned char)n[i + 6]) || !std::isdigit((unsigned char)n[i + 7])) return -1;
    int pad = (n[i + 6] - '0') * 10 + n[i + 7] - '0';
    if (pad < 1 || pad > 32) return -1;
    if (set) *set = n.substr(0, i);
    if (title) *title = n.substr(i + 9);
    return pad - 1;
}

std::string soundTitle(const std::string& path) {
    std::string n = baseName(path);
    if (path.find("/JossLink/Sons/") == std::string::npos) return n;
    std::string t;
    if (drumSetPad(path, nullptr, &t) >= 0) return t;
    std::lock_guard<std::mutex> lk(titlesMtx);
    for (size_t i = n.find(" - "); i != std::string::npos; i = n.find(" - ", i + 1)) {
        std::string pre = n.substr(0, i);   // un sample peut lui-même s'appeler « Kick - doux » : seul un morceau s'enlève
        if (i + 3 < n.size() && (isSong(pre) || bareSong(pre))) return n.substr(i + 3);
    }
    return n;
}

bool isSongSound(const std::string& path) {
    std::string n = baseName(path);
    std::lock_guard<std::mutex> lk(titlesMtx);
    if (isSong(n)) return true;
    if (size_t k = n.rfind(" ("); k != std::string::npos && n.back() == ')') n.resize(k);
    else if (size_t e = n.find_last_not_of("0123456789"); e != std::string::npos && e + 1 < n.size() && n[e] == ' ') n.resize(e);
    return isSong(n);
}

namespace {
std::mutex movesMtx;
std::map<std::string, std::string> moves;   // ancien → actuel, relatifs au dossier des samples
std::string movesDir;
bool writeMoves(const std::map<std::string, std::string>& m) {
    std::string to = movesDir + "/.deplaces", tmp = to + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = true;
    for (auto& [a, b] : m) ok = std::fprintf(f, "%s\t%s\n", a.c_str(), b.c_str()) > 0 && ok;
    ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), to.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}
std::string inMoves(const std::string& path) {   // relatif, vide si ce n'est pas un de nos samples
    return !movesDir.empty() && path.rfind(movesDir + "/", 0) == 0 ? path.substr(movesDir.size() + 1) : "";
}
}  // namespace

void loadSampleMoves(const std::string& dir) {
    std::lock_guard<std::mutex> lk(movesMtx);
    movesDir = dir;
    moves.clear();
    std::ifstream in(dir + "/.deplaces");
    std::string line;
    while (std::getline(in, line)) {
        size_t t = line.find('\t');
        if (t != std::string::npos && t > 0 && t + 1 < line.size()) moves[line.substr(0, t)] = line.substr(t + 1);
    }
}

std::string movedSample(const std::string& path) {
    std::lock_guard<std::mutex> lk(movesMtx);
    auto it = moves.find(inMoves(path));
    return it == moves.end() ? path : movesDir + "/" + it->second;
}

bool moveSampleFile(const std::string& from, const std::string& to) {
    std::lock_guard<std::mutex> lk(movesMtx);
    std::string a = inMoves(from), b = inMoves(to);
    if (a.empty() || b.empty() || a == b || access(to.c_str(), F_OK) == 0 || access(from.c_str(), F_OK) != 0) return false;
    auto back = moves.find(b);
    if (back != moves.end() && back->second != a) return false;   // un autre sample a porté ce nom : des morceaux le cherchent là
    auto now = moves;
    now.erase(b);
    for (auto& m : now) if (m.second == a) m.second = b;
    now[a] = b;
    // Coupure de courant entre les deux : le fichier est encore à l'ancienne place, et c'est elle qu'on essaie d'abord.
    if (!writeMoves(now)) return false;
    if (std::rename(from.c_str(), to.c_str()) != 0) { writeMoves(moves); return false; }
    moves = now;
    return true;
}

SamplePtr loadAudioFile(const std::string& asked) {
    std::string path = asked;
    if (access(path.c_str(), F_OK) != 0) path = movedSample(asked);
    auto ends = [&](const char* e) {
        size_t n = std::strlen(e);
        if (path.size() < n) return false;
        for (size_t i = 0; i < n; i++) if (std::tolower((unsigned char)path[path.size() - n + i]) != e[i]) return false;
        return true;
    };
    SamplePtr s = ends(".flac") ? loadFlac(path) : loadWav(path);
    if (s) s->name = soundTitle(path);
    return s;
}

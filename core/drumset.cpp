#include "drumset.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include "library.h"

namespace dset {
namespace {
uint32_t crc32(const std::string& d) {
    static const std::array<uint32_t, 256> T = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : d) c = T[(c ^ b) & 255] ^ (c >> 8);
    return ~c;
}
void p16(std::string& o, uint32_t v) { o += (char)v; o += (char)(v >> 8); }
void p32(std::string& o, uint32_t v) { p16(o, v & 0xFFFF); p16(o, v >> 16); }
uint32_t g16(const std::string& d, size_t i) { return (uint8_t)d[i] | (uint32_t)(uint8_t)d[i + 1] << 8; }
uint32_t g32(const std::string& d, size_t i) { return g16(d, i) | g16(d, i + 2) << 16; }

std::string cutLetters(const std::string& s, size_t n) {   // au plus n lettres UTF-8
    size_t i = 0;
    for (size_t k = 0; i < s.size() && k < n; k++) { i++; while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) i++; }
    return s.substr(0, i);
}
std::string tidy(const std::string& s, const char* edge) {   // « _ » → espace, une seule espace à la fois, bords nets
    std::string o;
    for (char c : lib::cleanName(s)) {
        if (c == '_') c = ' ';
        if (c == ' ' && (o.empty() || o.back() == ' ')) continue;
        o += c;
    }
    size_t a = o.find_first_not_of(edge);
    if (a == std::string::npos) return "";
    o.erase(0, a);
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}
std::string trimEnd(std::string s) { while (!s.empty() && s.back() == ' ') s.pop_back(); return s; }

// « PAD5_Clap_sec.wav » → 4 et « Clap sec » ; -1 si ce n'est pas un son de DrumSet.
int parseName(const std::string& file, std::string& label) {
    size_t dot = file.rfind('.');
    std::string n = file.substr(0, dot);
    if (n.size() < 4 || std::tolower((unsigned char)n[0]) != 'p' || std::tolower((unsigned char)n[1]) != 'a' || std::tolower((unsigned char)n[2]) != 'd') return -1;
    size_t i = 3;
    while (i < n.size() && (n[i] == ' ' || n[i] == '_' || n[i] == '-')) i++;
    int v = 0, digits = 0;
    while (i < n.size() && std::isdigit((unsigned char)n[i]) && digits < 6) { v = v * 10 + n[i++] - '0'; digits++; }
    if (!digits || v < 1 || v > PADS || (i < n.size() && !std::strchr(" _.-", n[i]))) return -1;
    label = cleanLabel(n.substr(i));
    return v - 1;
}
}  // namespace

std::string cleanLabel(const std::string& s) { return trimEnd(cutLetters(tidy(s, " .-"), LABEL_MAX)); }

std::string cleanName(const std::string& s) {
    std::string o = tidy(s, " .");
    for (size_t i; (i = o.find(" - ")) != std::string::npos;) o.replace(i, 3, " ");   // « - » sépare le set du pad dans JossLink
    return trimEnd(cutLetters(o, NAME_MAX_LEN));
}

int count(const Pads& p) { int n = 0; for (const Pad& x : p) n += x.smp != nullptr; return n; }

std::string wavBytes(const Sample& s) {
    int ch = s.L == s.R ? 1 : 2;
    uint32_t rate = (uint32_t)std::lround(s.sr), len = (uint32_t)(s.frames() * 3 * ch);
    std::string o;
    o.reserve(46 + len);
    o += "RIFF"; p32(o, 36 + len + (len & 1)); o += "WAVEfmt "; p32(o, 16); p16(o, 1); p16(o, ch); p32(o, rate); p32(o, rate * 3 * ch); p16(o, 3 * ch); p16(o, 24);
    o += "data"; p32(o, len);
    for (size_t i = 0; i < s.frames(); i++)
        for (int c = 0; c < ch; c++) {
            int32_t x = (int32_t)std::lround(std::clamp((c ? s.R : s.L)[i] * 8388608.f, -8388608.f, 8388607.f));
            o += (char)x; o += (char)(x >> 8); o += (char)(x >> 16);
        }
    if (len & 1) o += '\0';
    return o;
}

bool write(const Pads& p, const std::string& path) {
    std::string tmp = path + ".tmp", dir;
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = true;
    uint32_t at = 0, n = 0;
    auto put = [&](const std::string& d) { ok = ok && std::fwrite(d.data(), 1, d.size(), f) == d.size(); at += (uint32_t)d.size(); };
    for (int i = 0; i < PADS && ok; i++) {
        if (!p[i].smp) continue;
        std::string label = p[i].label;
        std::replace(label.begin(), label.end(), ' ', '_');
        std::string name = "PAD" + std::to_string(i + 1) + (label.empty() ? "" : "_" + label) + ".wav", d = wavBytes(*p[i].smp);
        std::string h;   // commun aux deux en-têtes ; bit 11 : noms en UTF-8 ; rangé sans compression
        p16(h, 20); p16(h, 0x0800); p16(h, 0); p16(h, 0); p16(h, 0x5C21);
        p32(h, crc32(d)); p32(h, (uint32_t)d.size()); p32(h, (uint32_t)d.size()); p16(h, (uint32_t)name.size()); p16(h, 0);
        dir += "PK\x01\x02"; p16(dir, 20); dir += h; p16(dir, 0); p16(dir, 0); p16(dir, 0); p32(dir, 0); p32(dir, at); dir += name;
        put("PK\x03\x04" + h + name);
        put(d);
        n++;
    }
    std::string end;
    end += "PK\x05\x06"; p16(end, 0); p16(end, 0); p16(end, n); p16(end, n); p32(end, (uint32_t)dir.size()); p32(end, at); p16(end, 0);
    put(dir); put(end);
    ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

bool read(Pads& out, const std::string& path, std::string& why) {
    why = "fichier illisible";
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string d;
    char b[65536];
    for (size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) d.append(b, n);
    bool bad = std::ferror(f);
    std::fclose(f);
    if (bad || d.size() < 22) return false;
    size_t e = d.rfind("PK\x05\x06");
    if (e == std::string::npos || e + 22 > d.size()) return false;
    size_t at = g32(d, e + 16);
    int n = (int)g16(d, e + 10);
    Pads p;
    for (int k = 0; k < n; k++) {
        if (at + 46 > d.size() || d.compare(at, 4, "PK\x01\x02")) return false;
        uint32_t method = g16(d, at + 10), crc = g32(d, at + 16), size = g32(d, at + 20), nl = g16(d, at + 28), loc = g32(d, at + 42);
        size_t next = at + 46 + nl + g16(d, at + 30) + g16(d, at + 32);
        if (next > d.size()) return false;
        std::string name = d.substr(at + 46, nl), label;
        at = next;
        if (!name.empty() && name.back() == '/') continue;
        name = lib::title(name);
        std::string low = name;
        for (char& c : low) c = (char)std::tolower((unsigned char)c);
        int pad = parseName(name, label);
        if (pad < 0 || method != 0 || low.size() < 4 || low.compare(low.size() - 4, 4, ".wav")) { why = "fait ailleurs, pas lisible sur la MPC"; return false; }
        if (p[pad].smp || (size_t)loc + 30 > d.size()) return false;
        size_t from = (size_t)loc + 30 + g16(d, loc + 26) + g16(d, loc + 28);
        if (from + size > d.size()) return false;
        std::string w = d.substr(from, size);
        if (crc32(w) != crc) return false;
        SamplePtr s = parseWav((const uint8_t*)w.data(), w.size());
        if (!s || !s->frames()) return false;
        if (label.empty()) label = "Pad " + std::to_string(pad + 1);
        s->name = label;
        p[pad] = {label, s};
    }
    out = std::move(p);
    why.clear();
    return true;
}

std::vector<std::pair<int, std::string>> names(const std::string& path) {
    std::vector<std::pair<int, std::string>> out;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return out;
    std::string e(22, 0), d;
    bool ok = std::fseek(f, -22, SEEK_END) == 0;
    long end = ok ? std::ftell(f) : 0;
    ok = ok && std::fread(&e[0], 1, 22, f) == 22 && !e.compare(0, 4, "PK\x05\x06");
    size_t size = ok ? g32(e, 12) : 0, at = ok ? g32(e, 16) : 0;
    ok = ok && size < (1u << 20) && at + size <= (size_t)end && std::fseek(f, (long)at, SEEK_SET) == 0;
    d.resize(ok ? size : 0);
    ok = ok && std::fread(&d[0], 1, size, f) == size;
    std::fclose(f);
    for (size_t p = 0; ok && p + 46 <= d.size() && !d.compare(p, 4, "PK\x01\x02");) {
        size_t nl = g16(d, p + 28), next = p + 46 + nl + g16(d, p + 30) + g16(d, p + 32);
        if (next > d.size() || g16(d, p + 10) != 0) return {};
        std::string label;
        int pad = parseName(lib::title(d.substr(p + 46, nl)), label);
        if (pad >= 0) out.push_back({pad, label.empty() ? "Pad " + std::to_string(pad + 1) : label});
        p = next;
    }
    std::sort(out.begin(), out.end());
    return out;
}

Pads fromSong(const Song& song, float sr) {
    Pads out;
    const auto* dk = dynamic_cast<const DrumKit*>(song.tracks[0].inst.get());
    if (!dk) return out;
    bool played[DrumKit::PADS] = {}, anySample = false;
    for (int i = 0; i < DrumKit::PADS; i++) anySample = anySample || dk->sample(i);
    for (const Clip& c : song.tracks[0].clips)
        if (c.exists) for (const Note& n : c.notes) if (n.pitch >= 0 && n.pitch < DrumKit::PADS) played[n.pitch] = true;
    float peak = 0.f;
    const int N = 256;
    for (int i = 0; i < PADS; i++) {
        SamplePtr src = dk->sample(i);
        // Un son d'origine compte s'il est joué (ou si toute la batterie est d'origine).
        if (src ? src->frames() == 0 : i >= DrumKit::BANK || (anySample && !played[i])) continue;
        bool plain = src && dk->soundSat[i] == 0.f && dk->params[0].value == 0.f;
        for (int k = 0; k < 3; k++) plain = plain && dk->soundParam[i][k] == 0.5f;
        auto s = std::make_shared<Sample>();
        if (plain) { *s = *src; s->path.clear(); float g = std::pow(10.f, dk->levelDb[i] / 20.f); if (g != 1.f) { for (float& v : s->L) v *= g; for (float& v : s->R) v *= g; } }
        else {   // réglages, saturation ou son d'origine : joué à fond par une batterie à part
            DrumKit k(false);
            k.setSampleRate(sr);
            k.setSample(i, src);
            k.levelDb[i] = dk->levelDb[i]; k.soundSat[i] = dk->soundSat[i]; k.params[0].value = dk->params[0].value;
            for (int j = 0; j < DrumKit::SOUND_PARAMS; j++) k.soundParam[i][j] = dk->soundParam[i][j];
            k.noteOn(i, 1.f, false, false);
            s->sr = sr;
            size_t limit = (size_t)(sr * (src ? std::min(120.f, src->seconds() * 2.f + 0.1f) : 12.f)), last = 0;
            float L[N], R[N];
            while (s->L.size() < limit) {
                std::fill(L, L + N, 0.f); std::fill(R, R + N, 0.f);
                k.renderStereo(L, R, N);
                for (int j = 0; j < N; j++) {
                    s->L.push_back(L[j] / 0.7f); s->R.push_back(R[j] / 0.7f);   // 0,7 : gain d'un sample dans DrumKit
                    if (std::fabs(L[j]) > 2e-5f || std::fabs(R[j]) > 2e-5f) last = s->L.size();
                }
                if (!src && s->L.size() - last > (size_t)(sr * 0.3f)) break;
            }
            if (!last) continue;
            s->L.resize(last); s->R.resize(last);
        }
        for (float v : s->L) peak = std::max(peak, std::fabs(v));
        for (float v : s->R) peak = std::max(peak, std::fabs(v));
        std::string label = cleanLabel(dk->soundName(i));
        s->name = label.empty() ? "Pad " + std::to_string(i + 1) : label;
        out[i] = {s->name, s};
    }
    if (peak > 1.f)   // trop fort : tous les pads baissent ensemble, l'équilibre reste
        for (Pad& p : out) if (p.smp) { for (float& v : p.smp->L) v /= peak; for (float& v : p.smp->R) v /= peak; }
    return out;
}
}  // namespace dset

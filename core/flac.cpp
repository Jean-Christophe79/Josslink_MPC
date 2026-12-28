// Décodeur FLAC (sans bibliothèque) : lit les samples et pistes audio préparés pour JossLink
// (mêmes fichiers que sur le téléphone). Gère les sous-trames constantes, brutes, fixes et LPC,
// le codage de Rice (paramètres 4 et 5 bits, échappement), les bits perdus et la stéréo
// gauche/côté, côté/droite et milieu/côté. Les CRC ne sont pas vérifiés.
#include "sample.h"
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {
struct Bits {
    const uint8_t* p; size_t n, pos = 0;   // pos en bits
    bool bad = false;
    Bits(const uint8_t* p, size_t n) : p(p), n(n) {}
    uint32_t get(int k) {   // k ≤ 32
        uint64_t v = 0;
        for (int i = 0; i < k; i++) {
            if ((pos >> 3) >= n) { bad = true; return 0; }
            v = (v << 1) | ((p[pos >> 3] >> (7 - (pos & 7))) & 1);
            pos++;
        }
        return (uint32_t)v;
    }
    int32_t sget(int k) {   // signé, complément à deux
        if (k == 0) return 0;
        uint32_t v = get(k);
        if (k < 32 && (v & (1u << (k - 1)))) return (int32_t)(v | (~0u << k));
        return (int32_t)v;
    }
    uint32_t unary() {      // nombre de 0 avant un 1
        uint32_t q = 0;
        while (true) {
            if ((pos >> 3) >= n) { bad = true; return 0; }
            uint8_t byte = p[pos >> 3];
            int bit = (byte >> (7 - (pos & 7))) & 1;
            pos++;
            if (bit) return q;
            q++;
            if (q > (1u << 24)) { bad = true; return 0; }
        }
    }
    void align() { pos = (pos + 7) & ~size_t(7); }
};

bool residual(Bits& b, int blockSize, int order, int32_t* out) {
    int method = (int)b.get(2);
    if (method > 1) return false;
    int pbits = method == 0 ? 4 : 5, escape = method == 0 ? 15 : 31;
    int porder = (int)b.get(4);
    int parts = 1 << porder;
    int i = order;
    for (int part = 0; part < parts; part++) {
        int count = (blockSize >> porder) - (part == 0 ? order : 0);
        if (count < 0) return false;
        int k = (int)b.get(pbits);
        if (k == escape) {
            int raw = (int)b.get(5);
            for (int j = 0; j < count; j++) out[i++] = b.sget(raw);
        } else {
            for (int j = 0; j < count; j++) {
                uint32_t v = (b.unary() << k) | b.get(k);
                out[i++] = (int32_t)(v >> 1) ^ -(int32_t)(v & 1);
            }
        }
        if (b.bad || i > blockSize) return false;
    }
    return true;
}

bool subframe(Bits& b, int blockSize, int bps, int32_t* s) {
    if (b.get(1) != 0) return false;
    int type = (int)b.get(6);
    int wasted = 0;
    if (b.get(1)) { wasted = (int)b.unary() + 1; bps -= wasted; }
    if (bps <= 0 || bps > 32) return false;
    if (type == 0) {   // constante
        int32_t v = b.sget(bps);
        for (int i = 0; i < blockSize; i++) s[i] = v;
    } else if (type == 1) {   // brute
        for (int i = 0; i < blockSize; i++) s[i] = b.sget(bps);
    } else if (type >= 8 && type <= 12) {   // prédicteur fixe
        int order = type & 7;
        if (order > blockSize) return false;
        for (int i = 0; i < order; i++) s[i] = b.sget(bps);
        if (!residual(b, blockSize, order, s)) return false;
        for (int i = order; i < blockSize; i++) {
            int64_t r = s[i];
            switch (order) {
                case 1: r += s[i - 1]; break;
                case 2: r += 2 * (int64_t)s[i - 1] - s[i - 2]; break;
                case 3: r += 3 * (int64_t)s[i - 1] - 3 * (int64_t)s[i - 2] + s[i - 3]; break;
                case 4: r += 4 * (int64_t)s[i - 1] - 6 * (int64_t)s[i - 2] + 4 * (int64_t)s[i - 3] - s[i - 4]; break;
                default: break;
            }
            s[i] = (int32_t)r;
        }
    } else if (type >= 32) {   // LPC
        int order = (type & 31) + 1;
        if (order > blockSize) return false;
        for (int i = 0; i < order; i++) s[i] = b.sget(bps);
        int prec = (int)b.get(4) + 1;
        if (prec == 16) return false;
        int shift = b.sget(5);
        if (shift < 0) return false;
        int32_t coef[32];
        for (int i = 0; i < order; i++) coef[i] = b.sget(prec);
        if (!residual(b, blockSize, order, s)) return false;
        for (int i = order; i < blockSize; i++) {
            int64_t sum = 0;
            for (int j = 0; j < order; j++) sum += (int64_t)coef[j] * s[i - 1 - j];
            s[i] += (int32_t)(sum >> shift);
        }
    } else return false;
    if (b.bad) return false;
    if (wasted) for (int i = 0; i < blockSize; i++) s[i] = (int32_t)((uint32_t)s[i] << wasted);
    return true;
}
}  // namespace

SamplePtr loadFlac(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    std::vector<uint8_t> d;
    {
        uint8_t buf[65536]; size_t k;
        while ((k = std::fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + k);
        std::fclose(f);
    }
    if (d.size() < 42 || d[0] != 'f' || d[1] != 'L' || d[2] != 'a' || d[3] != 'C') return nullptr;
    size_t pos = 4;
    int rate = 0, channels = 0, bps = 0; uint64_t total = 0;
    bool last = false;
    while (!last && pos + 4 <= d.size()) {
        last = d[pos] & 0x80;
        int type = d[pos] & 0x7F;
        size_t len = (size_t)d[pos + 1] << 16 | (size_t)d[pos + 2] << 8 | d[pos + 3];
        pos += 4;
        if (pos + len > d.size()) return nullptr;
        if (type == 0 && len >= 34) {
            Bits b(d.data() + pos, len);
            b.get(16); b.get(16); b.get(24); b.get(24);
            rate = (int)b.get(20); channels = (int)b.get(3) + 1; bps = (int)b.get(5) + 1;
            total = (uint64_t)b.get(4) << 32 | b.get(32);
        }
        pos += len;
    }
    if (rate <= 0 || channels < 1 || channels > 8 || bps < 4 || bps > 32) return nullptr;
    auto s = std::make_shared<Sample>();
    s->path = path;
    size_t slash = path.find_last_of('/');
    s->name = path.substr(slash == std::string::npos ? 0 : slash + 1);
    if (s->name.size() > 5) s->name.resize(s->name.size() - 5);
    s->sr = (float)rate;
    if (total) { s->L.reserve((size_t)total); s->R.reserve((size_t)total); }
    const float scale = 1.f / (float)(1u << (bps - 1));
    std::vector<int32_t> ch[8];
    Bits b(d.data(), d.size());
    b.pos = pos * 8;
    while ((b.pos >> 3) + 2 < d.size()) {
        // synchronisation de trame : 0xFFF8 ou 0xFFF9
        size_t by = b.pos >> 3;
        if (!(d[by] == 0xFF && (d[by + 1] & 0xFE) == 0xF8)) { b.pos = (by + 1) * 8; continue; }
        size_t frameStart = b.pos;
        b.get(16);
        int bsCode = (int)b.get(4), srCode = (int)b.get(4), chCode = (int)b.get(4), ssCode = (int)b.get(3);
        b.get(1);
        // numéro de trame / d'échantillon, codé comme l'UTF-8
        uint32_t x = b.get(8);
        int extra = 0;
        if ((x & 0x80) == 0) extra = 0;
        else if ((x & 0xE0) == 0xC0) extra = 1;
        else if ((x & 0xF0) == 0xE0) extra = 2;
        else if ((x & 0xF8) == 0xF0) extra = 3;
        else if ((x & 0xFC) == 0xF8) extra = 4;
        else if ((x & 0xFE) == 0xFC) extra = 5;
        else if (x == 0xFE) extra = 6;
        else { b.pos = frameStart + 8; continue; }
        for (int i = 0; i < extra; i++) b.get(8);
        int blockSize;
        if (bsCode == 1) blockSize = 192;
        else if (bsCode >= 2 && bsCode <= 5) blockSize = 576 << (bsCode - 2);
        else if (bsCode == 6) blockSize = (int)b.get(8) + 1;
        else if (bsCode == 7) blockSize = (int)b.get(16) + 1;
        else if (bsCode >= 8) blockSize = 256 << (bsCode - 8);
        else { b.pos = frameStart + 8; continue; }
        if (srCode == 12) b.get(8); else if (srCode == 13 || srCode == 14) b.get(16);
        else if (srCode == 15) { b.pos = frameStart + 8; continue; }
        b.get(8);   // CRC-8
        int fbps = bps;
        static const int SS[8] = {0, 8, 12, 0, 16, 20, 24, 32};
        if (ssCode != 0 && ssCode != 3) fbps = SS[ssCode];
        int nch = chCode < 8 ? chCode + 1 : 2;
        if (chCode > 10 || nch != channels || b.bad) { b.pos = frameStart + 8; continue; }
        bool ok = true;
        for (int c = 0; c < nch && ok; c++) {
            ch[c].assign(blockSize, 0);
            int cb = fbps + ((chCode == 8 && c == 1) || (chCode == 9 && c == 0) || (chCode == 10 && c == 1) ? 1 : 0);
            ok = subframe(b, blockSize, cb, ch[c].data());
        }
        if (!ok) { b.pos = frameStart + 8; continue; }
        b.align();
        b.get(16);   // CRC-16
        // décorrélation stéréo
        if (chCode == 8) for (int i = 0; i < blockSize; i++) ch[1][i] = ch[0][i] - ch[1][i];
        else if (chCode == 9) for (int i = 0; i < blockSize; i++) ch[0][i] += ch[1][i];
        else if (chCode == 10)
            for (int i = 0; i < blockSize; i++) {
                int64_t mid = (int64_t)ch[0][i] * 2 | (ch[1][i] & 1), side = ch[1][i];
                ch[0][i] = (int32_t)((mid + side) >> 1); ch[1][i] = (int32_t)((mid - side) >> 1);
            }
        float fs = fbps == bps ? scale : 1.f / (float)(1u << (fbps - 1));
        for (int i = 0; i < blockSize; i++) {
            float l = ch[0][i] * fs, r = (nch > 1 ? ch[1][i] : ch[0][i]) * fs;
            s->L.push_back(l); s->R.push_back(r);
        }
        if (total && s->L.size() >= total) break;
    }
    if (total && s->L.size() > total) { s->L.resize((size_t)total); s->R.resize((size_t)total); }
    if (s->L.empty()) return nullptr;
    return s;
}

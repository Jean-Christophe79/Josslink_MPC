#include <cmath>
#include "canvas.h"
#include <algorithm>

void Canvas::clear(uint32_t c) { std::fill(px.begin(), px.end(), c); }

void Canvas::fill(int x, int y, int rw, int rh, uint32_t c) {
    int x0 = std::max(0, x), y0 = std::max(0, y);
    int x1 = std::min(w, x + rw), y1 = std::min(h, y + rh);
    for (int j = y0; j < y1; j++) {
        uint32_t* row = &px[(size_t)j * w];
        for (int i = x0; i < x1; i++) row[i] = c;
    }
}

void Canvas::dim(int x, int y, int rw, int rh, float k) {
    int x0 = std::max(0, x), y0 = std::max(0, y);
    int x1 = std::min(w, x + rw), y1 = std::min(h, y + rh);
    uint32_t m = (uint32_t)(k * 256);
    for (int j = y0; j < y1; j++) {
        uint32_t* row = &px[(size_t)j * w];
        for (int i = x0; i < x1; i++) {
            uint32_t c = row[i];
            row[i] = (((c >> 16 & 255) * m >> 8) << 16) | (((c >> 8 & 255) * m >> 8) << 8) | ((c & 255) * m >> 8);
        }
    }
}

void Canvas::gauge(int cx, int cy, int rOut, int rIn, float frac, uint32_t on, uint32_t off) {
    for (int j = cy - rOut; j <= cy + rOut; j++) {
        if (j < 0 || j >= h) continue;
        for (int i = cx - rOut; i <= cx + rOut; i++) {
            if (i < 0 || i >= w) continue;
            int dx = i - cx, dy = j - cy, d2 = dx * dx + dy * dy;
            if (d2 > rOut * rOut || d2 < rIn * rIn) continue;
            float deg = std::atan2((float)-dy, (float)dx) * 57.29578f;   // 0 = droite, 90 = haut
            float t = std::fmod(225.f - deg + 720.f, 360.f) / 270.f;     // 0 au départ de l'arc
            if (t > 1.f) continue;
            px[(size_t)j * w + i] = t <= frac ? on : off;
        }
    }
}

void Canvas::frame(int x, int y, int rw, int rh, uint32_t c, int t) {
    fill(x, y, rw, t, c);
    fill(x, y + rh - t, rw, t, c);
    fill(x, y, t, rh, c);
    fill(x + rw - t, y, t, rh, c);
}

void Canvas::triangleRight(int x, int y, int size, uint32_t c) {
    for (int j = 0; j < size; j++) {
        int half = size / 2;
        int d = j <= half ? j : size - 1 - j;
        fill(x, y + j, d + 1, 1, c);
    }
}

void Canvas::disc(int cx, int cy, int r, uint32_t c) {
    for (int j = -r; j <= r; j++)
        for (int i = -r; i <= r; i++)
            if (i * i + j * j <= r * r) fill(cx + i, cy + j, 1, 1, c);
}

std::vector<uint32_t> decodeUtf8(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp; int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; }
        else { cp = c & 0x07; n = 4; }
        for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        out.push_back(cp);
        i += n;
    }
    return out;
}

int Canvas::textWidth(const std::string& s, int scale) {
    int n = (int)decodeUtf8(s).size();
    return n ? n * 6 * scale - scale : 0;
}

void Canvas::fitted(int x, int y, int w, const std::string& s, int scale, uint32_t c) {
    std::string o = s;
    while (!o.empty() && textWidth(o == s ? o : o + "…", scale) > w) {
        while (!o.empty() && ((unsigned char)o.back() & 0xC0) == 0x80) o.pop_back();   // fin d'une lettre accentuée
        if (!o.empty()) o.pop_back();
    }
    text(x, y, o == s ? o : o + "…", scale, c);
}

int Canvas::text(int x, int y, const std::string& s, int scale, uint32_t c) {
    int cx = x;
    for (uint32_t cp : decodeUtf8(s)) {
        const uint8_t* rows = glyphRows(cp);
        for (int r = 0; r < 7; r++)
            for (int b = 0; b < 5; b++)
                if (rows[r] & (0x10 >> b)) fill(cx + b * scale, y + r * scale, scale, scale, c);
        cx += 6 * scale;
    }
    return cx - x;
}

void Canvas::textCentered(const Box& r, const std::string& s, int scale, uint32_t c) {
    int tw = textWidth(s, scale), th = textHeight(scale);
    text(r.x + (r.w - tw) / 2, r.y + (r.h - th) / 2, s, scale, c);
}

// Une lettre UTF-8 par case.
static std::vector<std::string> utf8Chars(const std::string& s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();) {
        size_t n = 1;
        unsigned char ch = (unsigned char)s[i];
        if (ch >= 0xF0) n = 4; else if (ch >= 0xE0) n = 3; else if (ch >= 0xC0) n = 2;
        out.push_back(s.substr(i, n));
        i += n;
    }
    return out;
}

// Coupe en lignes d'au plus « per » lettres, entre les mots ; un mot trop long est coupé.
static std::vector<std::string> wrapWords(const std::vector<std::string>& ch, int per) {
    std::vector<std::vector<std::string>> words(1);
    for (const std::string& c : ch) {
        if (c == " ") { if (!words.back().empty()) words.emplace_back(); }
        else words.back().push_back(c);
    }
    if (words.back().empty() && words.size() > 1) words.pop_back();
    std::vector<std::string> lines;
    std::string cur; int curN = 0;
    for (auto& w : words) {
        size_t k = 0;
        while (k < w.size()) {
            int room = per - curN - (curN > 0 ? 1 : 0);
            int left = (int)(w.size() - k);
            if (left <= room) {   // le reste du mot tient sur la ligne
                if (curN > 0) { cur += " "; curN++; }
                for (; k < w.size(); k++) { cur += w[k]; curN++; }
            } else if (curN > 0 && left <= per) {   // ligne suivante
                lines.push_back(cur); cur.clear(); curN = 0;
            } else {   // mot plus long qu'une ligne : coupé
                if (curN > 0) { cur += " "; curN++; room = per - curN; }
                if (room <= 0) { lines.push_back(cur); cur.clear(); curN = 0; continue; }
                for (int i = 0; i < room; i++, k++) { cur += w[k]; curN++; }
                lines.push_back(cur); cur.clear(); curN = 0;
            }
        }
    }
    if (curN > 0 || lines.empty()) lines.push_back(cur);
    return lines;
}

void Canvas::textFit(const Box& b, const std::string& s, int maxScale, uint32_t c, bool center) {
    std::vector<std::string> ch = utf8Chars(s);
    while (!ch.empty() && ch.back() == " ") ch.pop_back();
    std::vector<std::string> lines;
    int scale = std::max(2, maxScale);
    for (; scale >= 2; scale--) {
        int per = std::max(1, (b.w + scale) / (6 * scale));
        int maxLines = std::max(1, (b.h + 2 * scale) / (9 * scale));   // 7 de lettre + 2 d'interligne
        maxLines = std::min(maxLines, 2);
        lines = wrapWords(ch, per);
        if ((int)lines.size() <= maxLines) break;
        if (scale == 2) {   // trop long même en petit : coupé, avec un point
            lines.resize(maxLines);
            std::vector<std::string> last = utf8Chars(lines.back());
            if ((int)last.size() >= per) last.resize(per - 1);
            lines.back().clear();
            for (auto& x : last) lines.back() += x;
            lines.back() += ".";
            break;
        }
    }
    scale = std::max(scale, 2);
    int lh = 9 * scale, total = (int)lines.size() * lh - 2 * scale;
    int y = b.y + (b.h - total) / 2;
    for (const std::string& l : lines) {
        int x = center ? b.x + (b.w - textWidth(l, scale)) / 2 : b.x;
        text(x, y, l, scale, c);
        y += lh;
    }
}

void Canvas::blit(const Canvas& src, int dx, int dy) {
    for (int j = 0; j < src.h; j++) {
        int y = dy + j; if (y < 0 || y >= h) continue;
        for (int i = 0; i < src.w; i++) {
            int x = dx + i; if (x < 0 || x >= w) continue;
            px[(size_t)y * w + x] = src.px[(size_t)j * src.w + i];
        }
    }
}

uint32_t mix(uint32_t a, uint32_t b, float t) {
    if (t <= 0.f) return a;
    if (t >= 1.f) return b;
    auto ch = [&](int s) {
        float va = (float)((a >> s) & 255), vb = (float)((b >> s) & 255);
        return (uint32_t)(va + (vb - va) * t + 0.5f) << s;
    };
    return ch(16) | ch(8) | ch(0);
}

uint32_t scaleColor(uint32_t c, float k) {
    auto ch = [&](int s) {
        float v = (float)((c >> s) & 255) * k;
        if (v > 255.f) v = 255.f;
        return (uint32_t)v << s;
    };
    return ch(16) | ch(8) | ch(0);
}

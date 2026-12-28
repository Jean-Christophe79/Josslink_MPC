#include "json.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
struct Parser {
    const std::string& t;
    size_t p = 0;
    bool ok = true;
    explicit Parser(const std::string& t) : t(t) {}
    void ws() { while (p < t.size() && (t[p] == ' ' || t[p] == '\n' || t[p] == '\r' || t[p] == '\t')) p++; }
    bool lit(const char* w) {
        size_t n = 0; while (w[n]) n++;
        if (t.compare(p, n, w) != 0) return false;
        p += n; return true;
    }
    void utf8(std::string& o, unsigned c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    }
    unsigned hex4() {
        if (p + 4 > t.size()) { ok = false; return 0; }
        unsigned v = (unsigned)std::strtoul(t.substr(p, 4).c_str(), nullptr, 16);
        p += 4; return v;
    }
    bool str(std::string& o) {
        if (p >= t.size() || t[p] != '"') return false;
        p++;
        while (p < t.size() && t[p] != '"') {
            char c = t[p++];
            if (c != '\\') { o += c; continue; }
            if (p >= t.size()) return false;
            char e = t[p++];
            switch (e) {
                case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break;
                case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                case 'u': {
                    unsigned c1 = hex4();
                    if (c1 >= 0xD800 && c1 < 0xDC00 && p + 6 <= t.size() && t[p] == '\\' && t[p + 1] == 'u') {
                        p += 2; unsigned c2 = hex4();
                        c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                    }
                    utf8(o, c1); break;
                }
                default: o += e;   // \" \\ \/
            }
        }
        if (p >= t.size()) return false;
        p++;
        return true;
    }
    bool value(Json& v, int depth) {
        if (depth > 64) return false;
        ws();
        if (p >= t.size()) return false;
        char c = t[p];
        if (c == '{') {
            v = Json::object(); p++; ws();
            if (p < t.size() && t[p] == '}') { p++; return true; }
            while (true) {
                ws(); std::string k;
                if (!str(k)) return false;
                ws(); if (p >= t.size() || t[p] != ':') return false; p++;
                Json x; if (!value(x, depth + 1)) return false;
                v.obj.emplace_back(std::move(k), std::move(x));
                ws(); if (p >= t.size()) return false;
                if (t[p] == ',') { p++; continue; }
                if (t[p] == '}') { p++; return true; }
                return false;
            }
        }
        if (c == '[') {
            v = Json::array(); p++; ws();
            if (p < t.size() && t[p] == ']') { p++; return true; }
            while (true) {
                Json x; if (!value(x, depth + 1)) return false;
                v.arr.push_back(std::move(x));
                ws(); if (p >= t.size()) return false;
                if (t[p] == ',') { p++; continue; }
                if (t[p] == ']') { p++; return true; }
                return false;
            }
        }
        if (c == '"') { v = Json::string(""); return str(v.str); }
        if (lit("true")) { v = Json::boolean(true); return true; }
        if (lit("false")) { v = Json::boolean(false); return true; }
        if (lit("null")) { v = Json(); return true; }
        const char* s = t.c_str() + p; char* e = nullptr;
        double d = std::strtod(s, &e);
        if (e == s) return false;
        p += (size_t)(e - s);
        v = Json::number(d);
        return true;
    }
};

void esc(std::string& o, const std::string& s) {
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break; case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break; case '\r': o += "\\r"; break; case '\t': o += "\\t"; break;
            case '\b': o += "\\b"; break; case '\f': o += "\\f"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
                else o += (char)c;
        }
    }
    o += '"';
}
}  // namespace

bool Json::parse(const std::string& text, Json& out) {
    Parser ps(text);
    Json v;
    if (!ps.value(v, 0) || !ps.ok) return false;
    ps.ws();
    if (ps.p != text.size()) return false;
    out = std::move(v);
    return true;
}

void Json::dumpTo(std::string& o, int indent) const {
    std::string pad(indent + 2, ' '), end(indent, ' ');
    switch (type) {
        case NUL: o += "null"; break;
        case BOOL: o += b ? "true" : "false"; break;
        case NUM: {
            char buf[32];
            if (std::isfinite(num) && num == std::floor(num) && std::fabs(num) < 1e15) std::snprintf(buf, sizeof buf, "%lld", (long long)num);
            else std::snprintf(buf, sizeof buf, "%.15g", std::isfinite(num) ? num : 0.0);
            o += buf; break;
        }
        case STR: esc(o, str); break;
        case ARR:
            if (arr.empty()) { o += "[]"; break; }
            o += "[\n";
            for (size_t k = 0; k < arr.size(); k++) {
                o += pad; arr[k].dumpTo(o, indent + 2);
                o += k + 1 < arr.size() ? ",\n" : "\n";
            }
            o += end + "]"; break;
        case OBJ:
            if (obj.empty()) { o += "{}"; break; }
            o += "{\n";
            for (size_t k = 0; k < obj.size(); k++) {
                o += pad; esc(o, obj[k].first); o += ": "; obj[k].second.dumpTo(o, indent + 2);
                o += k + 1 < obj.size() ? ",\n" : "\n";
            }
            o += end + "}"; break;
    }
}

std::string Json::dump() const { std::string o; dumpTo(o, 0); return o; }

const Json* Json::get(const std::string& key) const {
    for (auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
}
Json* Json::get(const std::string& key) {
    for (auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
}
void Json::set(const std::string& key, Json v) {
    if (type != OBJ) { *this = object(); }
    if (Json* x = get(key)) { *x = std::move(v); return; }
    obj.emplace_back(key, std::move(v));
}
void Json::erase(const std::string& key) {
    for (size_t k = 0; k < obj.size(); k++) if (obj[k].first == key) { obj.erase(obj.begin() + (long)k); return; }
}
int Json::i(const std::string& key, int def) const {
    const Json* x = get(key);
    return x && x->type == NUM ? (int)std::lround(x->num) : def;
}
double Json::d(const std::string& key, double def) const {
    const Json* x = get(key);
    return x && x->type == NUM ? x->num : def;
}
std::string Json::s(const std::string& key, const std::string& def) const {
    const Json* x = get(key);
    return x && x->type == STR ? x->str : def;
}

#include "library.h"
#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <functional>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include "project.h"

namespace lib {

static bool endsWith(const std::string& s, const std::string& e) {
    return s.size() > e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

std::vector<Entry> list(const std::string& dir, const std::string& ext) {
    std::vector<Entry> dirs, files;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            struct stat st;
            if (stat((dir + "/" + n).c_str(), &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) dirs.push_back({n, true});
            else if (endsWith(n, ext)) files.push_back({n.substr(0, n.size() - ext.size()), false});
        }
        closedir(d);
    }
    auto byName = [](const Entry& a, const Entry& b) { return a.name < b.name; };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    dirs.insert(dirs.end(), files.begin(), files.end());
    return dirs;
}

static void walk(const std::string& root, const std::string& rel, const std::string& ext, std::vector<std::string>& out, int depth) {
    if (depth > 4) return;
    for (const Entry& e : list(rel.empty() ? root : root + "/" + rel, ext)) {
        std::string r = join(rel, e.name);
        if (e.folder) walk(root, r, ext, out, depth + 1);
        else out.push_back(r);
    }
}

std::vector<std::string> listAll(const std::string& root, const std::string& ext) {
    std::vector<std::string> out;
    walk(root, "", ext, out, 0);
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> folders(const std::string& root) {
    std::vector<std::string> out;
    std::function<void(const std::string&, int)> go = [&](const std::string& rel, int depth) {
        if (depth > 4) return;
        for (const Entry& e : list(rel.empty() ? root : root + "/" + rel, "/")) if (e.folder) { std::string r = join(rel, e.name); out.push_back(r); go(r, depth + 1); }
    };
    go("", 0);
    return out;
}

bool exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }

bool mkdirs(const std::string& dir) {
    std::string cur;
    std::stringstream ss(dir);
    std::string part;
    bool abs = !dir.empty() && dir[0] == '/';
    if (abs) cur = "";
    while (std::getline(ss, part, '/')) {
        if (part.empty()) continue;
        cur += (cur.empty() && !abs ? "" : "/") + part;
        if (!exists(cur) && mkdir(cur.c_str(), 0755) != 0) return false;
    }
    return true;
}

bool removeFile(const std::string& p) { return std::remove(p.c_str()) == 0; }
bool removeDir(const std::string& d) { return rmdir(d.c_str()) == 0; }
bool renameFile(const std::string& a, const std::string& b) { return std::rename(a.c_str(), b.c_str()) == 0; }

std::string cleanName(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') continue;
        o += (char)c;
    }
    size_t a = o.find_first_not_of(' '), b = o.find_last_not_of(' ');
    if (a == std::string::npos) return "";
    o = o.substr(a, b - a + 1);
    while (!o.empty() && o[0] == '.') o.erase(0, 1);   // pas de fichiers cachés
    return o.size() > 60 ? o.substr(0, 60) : o;
}

std::string join(const std::string& folder, const std::string& name) { return folder.empty() ? name : folder + "/" + name; }

std::string folderOf(const std::string& rel) {
    size_t i = rel.rfind('/');
    return i == std::string::npos ? "" : rel.substr(0, i);
}

std::string title(const std::string& rel) {
    size_t i = rel.rfind('/');
    return i == std::string::npos ? rel : rel.substr(i + 1);
}

// ---------------------------------------------------------------- clips

bool saveClip(const Clip& c, TrackType type, const std::string& path) {
    std::string t = "MPCSeq clip 1\ntype " + std::to_string((int)type) + "\nlen " + std::to_string(c.len) + "\nname " + c.name + "\n";
    if (c.transpose) t += "transpose " + std::to_string(c.transpose) + "\n";
    char buf[96];
    for (const Note& n : c.notes) {
        std::snprintf(buf, sizeof buf, "note %d %d %d %d %d %d\n", n.tick, n.len, n.pitch, n.vel, n.accent ? 1 : 0, n.slide ? 1 : 0);
        t += buf;
    }
    return writeProjectText(t, path);
}

bool loadClip(Clip& c, TrackType& type, const std::string& path) {
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line) || line.rfind("MPCSeq clip", 0) != 0) return false;
    Clip r; r.exists = true;
    int ty = 0;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string k; ss >> k;
        if (k == "type") ss >> ty;
        else if (k == "len") { ss >> r.len; if (r.len <= 0) r.len = BAR; }
        else if (k == "name") std::getline(ss >> std::ws, r.name);
        else if (k == "transpose") { int v = 0; ss >> v; r.transpose = std::max(-Clip::MAX_TRANSPOSE, std::min(Clip::MAX_TRANSPOSE, v)); }
        else if (k == "note") {
            Note n; int a = 0, s = 0;
            if (ss >> n.tick >> n.len >> n.pitch >> n.vel >> a >> s) { n.accent = a; n.slide = s; r.notes.push_back(n); }
        }
    }
    if (ty < 0 || ty > 3) return false;
    if (ty == T_DRUMS || ty == T_PERC) r.transpose = 0;
    c = r; type = (TrackType)ty;
    return true;
}

// ---------------------------------------------------------------- setlists

bool saveSetlist(const Setlist& s, const std::string& path) {
    std::string t = "MPCSeq setlist 1\nchain " + std::string(s.chain ? "1" : "0") + "\n";
    for (const std::string& x : s.songs) t += "song " + x + "\n";
    return writeProjectText(t, path);
}

bool loadSetlist(Setlist& s, const std::string& path) {
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line) || line.rfind("MPCSeq setlist", 0) != 0) return false;
    Setlist r;
    while (std::getline(in, line)) {
        if (line.rfind("chain ", 0) == 0) r.chain = line.substr(6) != "0";
        else if (line.rfind("song ", 0) == 0 && line.size() > 5) r.songs.push_back(line.substr(5));
    }
    r.name = title(path.size() > 8 ? path.substr(0, path.size() - 8) : path);
    s = r;
    return true;
}

}  // namespace lib

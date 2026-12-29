// Écran Sampler : enregistrement depuis l'entrée, édition manuelle, assignation aux pads,
// bibliothèque de fichiers WAV.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

const uint32_t PANEL = 0x222222, PANEL2 = 0x2C2C2C, LINE = 0x3A3A3A;
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A8A, DARK = 0x111111, RED = 0xE04848, GREEN = 0x5BD16A;
const uint32_t SAMPLER_COLOR = 0xD36FD8;

// Colonne de gauche : entrée et bibliothèque
const Box M_L{20, 92, 40, 240}, M_R{70, 92, 40, 240};
const Box B_THR_MINUS{130, 112, 50, 36}, B_THR_PLUS{256, 112, 50, 36};
const Box B_GAIN_MINUS{130, 180, 50, 36}, B_GAIN_PLUS{256, 180, 50, 36};
const Box B_CH[3] = {{130, 248, 56, 34}, {190, 248, 56, 34}, {250, 248, 56, 34}};
const Box B_MONITOR{130, 300, 176, 40};
const Box B_ARM{10, 366, 145, 50}, B_NOW{165, 366, 145, 50}, B_STOP{10, 424, 300, 44};
const Box B_LIB_UP{230, 502, 38, 30}, B_LIB_DOWN{272, 502, 38, 30};
const int LIB_Y = 540, LIB_ROW = 36, LIB_ROWS = 7;

// Partie droite : forme d'onde, édition, assignation
const Box WAVE{330, 90, 940, 186};
const Box OVER{330, 280, 940, 22};       // le sample entier, avec la partie montrée au-dessus
const Box Z_START{330, 336, 92, 44}, Z_END{428, 336, 72, 44}, Z_OUT{506, 336, 48, 44}, Z_IN{560, 336, 48, 44}, Z_ALL{614, 336, 72, 44};
const Box F_MINUS[2] = {{788, 336, 44, 44}, {1080, 336, 44, 44}}, F_VAL[2] = {{832, 336, 84, 44}, {1124, 336, 84, 44}},
          F_PLUS[2] = {{916, 336, 44, 44}, {1208, 336, 44, 44}};
const size_t MIN_VIEW = 64;
const size_t PEAK = 256;                 // échantillons par bloc de crêtes
const Box B_PLAY{330, 392, 170, 44}, B_CROP{510, 392, 140, 44}, B_NORM{660, 392, 170, 44},
          B_REV{840, 392, 150, 44}, B_UNDO{1000, 392, 130, 44}, B_WARP{1140, 392, 130, 44}, B_ORIG{1000, 442, 270, 40}, B_SAVE{820, 442, 170, 40};
const Box B_DEST[3] = {{330, 476, 150, 40}, {490, 476, 150, 40}, {650, 476, 150, 40}};
const int DEST_TRACK[3] = {0, 1, 3};
const int MINI_X = 330, MINI_Y = 530, MINI_W = 160, MINI_H = 58, MINI_GAP = 8;
const Box B_NEXT{1020, 530, 250, 60}, B_REMOVE{1020, 600, 250, 60};
const Box B_TO_SYNTH{330, 530, 420, 60};

void button3d(Canvas& cv, const Box& r, const std::string& label, bool on, uint32_t onColor = 0xE8E8E8) {
    cv.focusable(r);
    cv.fill(r, on ? onColor : PANEL2);
    cv.frame(r, on ? onColor : LINE);
    cv.textCentered(r, label, 2, on ? DARK : TEXT);
}

Box miniPad(int pad) {
    int row = 3 - pad / 4, col = pad % 4;
    return {MINI_X + col * (MINI_W + MINI_GAP), MINI_Y + row * (MINI_H + 6), MINI_W, MINI_H};
}

float toDb(float v) { return v > 1e-6f ? 20.f * std::log10(v) : -120.f; }
int dbToY(float db, const Box& m) {   // -60 dB en bas, 0 dB en haut
    float t = std::clamp((db + 60.f) / 60.f, 0.f, 1.f);
    return m.y + m.h - (int)(t * m.h);
}

std::string secs(float s) {
    char b[32]; std::snprintf(b, sizeof b, "%.3f s", s);
    std::string r(b);
    std::replace(r.begin(), r.end(), '.', ',');
    return r;
}

std::string msecs(float s) {
    if (s <= 0.f) return "0 ms";
    if (s >= 1.f) { char b[24]; std::snprintf(b, sizeof b, "%.2f s", s); std::string r(b); std::replace(r.begin(), r.end(), '.', ','); return r; }
    return std::to_string(std::max(1, (int)std::lround(s * 1000.f))) + " ms";
}
// Fondu : la valeur ronde suivante ou précédente, en millisecondes.
float fadeStep(float ms, int dir) {
    static const float V[] = {0, 2, 5, 10, 20, 30, 50, 75, 100, 150, 200, 300, 500, 750, 1000, 1500, 2000, 3000, 5000, 7500, 10000};
    const int n = sizeof V / sizeof *V;
    if (dir > 0) { for (float v : V) if (v > ms + 0.5f) return v; return V[n - 1]; }
    for (int i = n - 1; i >= 0; i--) if (V[i] < ms - 0.5f) return V[i];
    return 0;
}

std::string fit(const std::string& s, int maxChars) {
    std::vector<uint32_t> cps = decodeUtf8(s);
    if ((int)cps.size() <= maxChars) return s;
    // Coupe en respectant l'UTF-8.
    size_t bytes = 0; int n = 0;
    while (bytes < s.size() && n < maxChars - 1) {
        unsigned char c = (unsigned char)s[bytes];
        bytes += c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        n++;
    }
    return s.substr(0, bytes) + "~";
}

}  // namespace

// ---------------------------------------------------------------- données

void App::scanLibrary() {
    library.clear();
    if (samplesDir.empty()) return;
    std::error_code ec;
    fs::create_directories(samplesDir, ec);
    std::vector<fs::path> dirs{samplesDir};   // et les dossiers des catégories
    for (size_t d = 0; d < dirs.size(); d++) {
        for (auto& e : fs::directory_iterator(dirs[d], ec)) {
            if (e.path().filename().string()[0] == '.') continue;
            if (d == 0 && e.is_directory(ec)) { dirs.push_back(e.path()); continue; }
            if (!e.is_regular_file(ec)) continue;
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".wav") library.push_back(e.path().string());
        }
    }
    std::sort(library.begin(), library.end(), [](const std::string& a, const std::string& b) {
        std::string x = fs::path(a).stem().string(), y = fs::path(b).stem().string();
        return x != y ? x < y : a < b;
    });
    int pages = std::max(1, ((int)library.size() + LIB_ROWS - 1) / LIB_ROWS);
    libPage = std::min(libPage, pages - 1);
}

std::string App::nextSampleName() const {
    int best = 0;
    for (const auto& p : library) {
        std::string n = fs::path(p).stem().string();
        if (n.rfind("Sample ", 0) == 0) best = std::max(best, std::atoi(n.c_str() + 7));
    }
    char b[32];
    do std::snprintf(b, sizeof b, "Sample %03d", ++best);   // un numéro qui a encore un original n'est pas repris
    while (!samplesDir.empty() && sampleTaken(samplesDir + "/" + b + ".wav"));
    return b;
}

void App::notify(const std::string& msg) { samplerMsg = msg; samplerMsgTime = 3.f; }

void App::setEditSample(SamplePtr s) {
    eng.stopPreview();
    editSample = std::move(s);
    smpUndo.clear(); smpRedo.clear();
    hasOriginal = editSample && !editSample->path.empty() && lib::exists(originalPath(editSample->path));
    selStart = 0;
    selEnd = editSample ? editSample->frames() : 0;
    fadeIn = fadeOut = 0; markFocus = 1;
    viewA = 0; viewN = selEnd;
    smpPeaksOf = nullptr;
}

void App::finishRecording() {
    SamplePtr s = eng.recorder.stop();
    if (!s || s->frames() < 16) { notify("Rien n'a été enregistré"); return; }
    s->name = nextSampleName();
    if (!samplesDir.empty()) {
        s->path = (fs::path(samplesDir) / (s->name + ".wav")).string();
        if (!saveWav(*s, s->path)) notify("Impossible d'écrire " + s->path);
        else notify(s->name + " enregistré (" + secs(s->seconds()) + ")");
        scanLibrary();
    }
    setEditSample(s);
}

void App::replaceSampleEverywhere(const SamplePtr& from, const SamplePtr& to) {
    if (!from) return;
    // Le même fichier, même s'il a été relu depuis la liste
    auto same = [&](const SamplePtr& s) { return s && (s == from || (!from->path.empty() && s->path == from->path)); };
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    for (int t = 0; t < NTRACKS; t++) {
        if (auto* kit = dynamic_cast<DrumKit*>(track(t).inst.get())) {
            for (int p = 0; p < DrumKit::PADS; p++) if (same(kit->sample(p))) kit->setSample(p, to);
        } else if (auto* syn = dynamic_cast<PolySynth*>(track(t).inst.get())) {
            if (same(syn->sample)) syn->sample = to;
        }
    }
}

// Ce chemin est pris : un fichier, un original gardé, ou un sample déplacé que des morceaux cherchent encore là.
bool App::sampleTaken(const std::string& path) const {
    return lib::exists(path) || lib::exists(originalPath(path)) || movedSample(path) != path;
}

std::string App::originalPath(const std::string& path) const {
    fs::path p(path);
    return (p.parent_path() / ".originaux" / p.filename()).string();
}

namespace {
// Copie sûre : à côté, puis mise en place d'un coup.
bool copyBytes(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    if (!in) return false;
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.empty() || in.bad()) return false;
    std::string tmp = to + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), to.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}
}  // namespace

// Avant la toute première modification, le fichier de départ est mis à l'abri. Il n'est plus jamais réécrit.
bool App::keepOriginal() {
    if (editSample->path.empty()) return true;
    std::string o = originalPath(editSample->path);
    if (lib::exists(o)) { hasOriginal = true; return true; }
    lib::mkdirs(fs::path(o).parent_path().string());
    hasOriginal = copyBytes(editSample->path, o);
    return hasOriginal;
}

// Une modification : la version d'avant va dans la pile d'annulation.
void App::applyEdit(SamplePtr edited) {
    if (!editSample || !edited) return;
    if (!keepOriginal()) { notify("Original impossible à garder : rien n'est modifié"); return; }
    smpUndo.push_back(editSample);
    smpRedo.clear();
    size_t total = 0;                     // au plus 30 étapes et 200 Mo
    for (auto& s : smpUndo) total += s->frames() * 8;
    while (smpUndo.size() > 1 && (smpUndo.size() > 30 || total > 200u << 20)) { total -= smpUndo.front()->frames() * 8; smpUndo.erase(smpUndo.begin()); }
    swapEdit(edited);
}

void App::undoEdit(bool redo) {
    if (!editSample) return;
    auto& from = redo ? smpRedo : smpUndo;
    auto& to = redo ? smpUndo : smpRedo;
    if (from.empty()) {
        notify(redo ? "Rien à rétablir sur ce sample" : hasOriginal ? "Plus d'étape : essaie « Revenir à l'original »" : "Rien à annuler sur ce sample");
        return;
    }
    SamplePtr s = from.back(); from.pop_back();
    to.push_back(editSample);
    swapEdit(s);
    notify((redo ? "Rétabli : " : "Annulé : ") + secs(editSample->seconds()));
}

void App::backToOriginal() {
    if (!editSample) return;
    if (!hasOriginal) { notify("Ce sample n'a pas été modifié ici"); return; }
    std::string o = originalPath(editSample->path);
    SamplePtr s = loadWav(o);
    if (!s || (!grpFile(editSample->path) && !copyBytes(o, editSample->path))) { notify("Original illisible : rien n'est modifié"); return; }
    smpUndo.push_back(editSample);
    smpRedo.clear();
    swapEdit(s, grpFile(editSample->path));
    selStart = 0; selEnd = editSample->frames(); fadeIn = fadeOut = 0;
    setView(0, (double)selEnd);
    notify("Original retrouvé : " + secs(editSample->seconds()));
}

// Un nouveau fichier, tel qu'on l'entend (coupe et fondus compris). Le sample de départ n'est pas touché.
bool App::saveSampleTo(const std::string& wanted, int inst) {
    std::string name = lib::cleanName(wanted);
    if (!editSample || samplesDir.empty() || inst < 0 || inst >= cat::instrumentCount()) return false;
    if (name.empty()) { notify("Il faut un nom"); return false; }
    std::string dir = samplesDir + "/" + cat::folderFor(inst), file = name;
    lib::mkdirs(dir);
    auto pathOf = [&](const std::string& n) { return dir + "/" + n + ".wav"; };
    for (int i = 2; sampleTaken(pathOf(file)); i++) file = name + " " + std::to_string(i);   // jamais d'écrasement
    SamplePtr s = trimSample(*editSample, selStart, selEnd, fadeIn, fadeOut);
    s->name = file; s->path = pathOf(file);
    std::string tmp = dir + "/.sauve.tmp";
    if (!saveWav(*s, tmp) || !lib::renameFile(tmp, s->path)) { std::remove(tmp.c_str()); notify("Impossible d'écrire le fichier"); return false; }
    setEditSample(s);
    scanLibrary();
    for (size_t i = 0; i < library.size(); i++) if (library[i] == s->path) libPage = (int)i / LIB_ROWS;
    catalog.rescan();
    notify("« " + file + " » enregistré dans " + cat::instrumentName(inst));
    return true;
}

void App::saveSampleAs() {
    if (!editSample) return;
    SamplePtr was = editSample;
    askText("Nom du sample", editSample->name, [this, was](const std::string& t) {
        std::string name = lib::cleanName(t);
        if (editSample != was) return;
        if (name.empty()) { notify("Il faut un nom"); return; }
        int guess = -1, style = 0;
        cat::classify(name, guess, style);   // la catégorie que le nom laisse deviner vient en premier
        std::vector<int> ids{guess};
        for (int i = 0; i < cat::instrumentCount(); i++) if (i != guess) ids.push_back(i);
        if (guess == cat::instrumentCount() - 1) { ids.erase(ids.begin()); ids.push_back(guess); }
        std::vector<std::string> names;
        for (int i : ids) names.push_back(cat::instrumentName(i));
        askList("Catégorie de « " + name + " »", names, [this, was, name, ids](int i) {
            if (i >= 0 && i < (int)ids.size() && editSample == was) saveSampleTo(name, ids[i]);
        });
    });
}

// Remplace le sample édité par une autre version : fichier réécrit, pads mis à jour.
void App::swapEdit(SamplePtr edited, bool write) {
    eng.stopPreview();
    edited->name = editSample->name;
    edited->path = editSample->path;
    if (write && grpFile(edited->path)) {   // son du groupe : une version à part, d'autres morceaux jouent peut-être celle-ci
        std::string was = edited->path, dir = lib::folderOf(was), base = lib::cleanName(edited->name), to;
        for (int i = 2; to.empty() || lib::exists(to) || lib::exists(originalPath(to)); i++) to = dir + "/" + base + " " + std::to_string(i) + ".wav";
        if (lib::exists(originalPath(was))) copyBytes(originalPath(was), originalPath(to));
        edited->path = to;
    }
    if (write && !edited->path.empty() && !saveWav(*edited, edited->path)) notify("Impossible d'écrire le fichier");
    replaceSampleEverywhere(editSample, edited);
    bool same = editSample->frames() == edited->frames();
    editSample = edited;
    smpPeaksOf = nullptr;
    if (same) return;   // même longueur (Normaliser…) : les réglages en cours et le zoom restent
    selStart = 0;
    selEnd = editSample->frames();
    fadeIn = fadeOut = 0;
    viewA = 0; viewN = selEnd;
}

void App::assignToPad(int t, int pad) {   // pad 0..15 de la banque affichée
    auto* kit = dynamic_cast<DrumKit*>(track(t).inst.get());
    if (!kit) return;
    int s = padBank[t] * DrumKit::BANK + pad;
    if (removeMode || editSample) putSample(t, s, removeMode ? nullptr : editSample);
    std::string name = track(t).name + " pad " + char('A' + padBank[t]) + std::to_string(pad + 1);
    if (removeMode) notify(name + (kit->originOf(s) >= 0 ? " : son d'origine" : " : vide"));
    else if (editSample) notify(editSample->name + " → " + name + (trimPending() ? "  (réglages non appliqués)" : ""));
}

// ---------------------------------------------------------------- boucle

void App::updateSampler(float dt) {
    float k = std::exp(-dt * 3.f);
    inMeterL = std::max(inMeterL * k, eng.recorder.peakL.exchange(0.f));
    inMeterR = std::max(inMeterR * k, eng.recorder.peakR.exchange(0.f));
    Recorder::State st = eng.recorder.state();
    // Durée maximale atteinte : l'enregistreur s'est arrêté tout seul.
    if (lastRecState == Recorder::RECORDING && st == Recorder::IDLE) finishRecording();
    lastRecState = eng.recorder.state();
    if (samplerMsgTime > 0.f) samplerMsgTime -= dt;
}

// ---------------------------------------------------------------- zoom, marqueurs, fondus

void App::setView(double from, double count) {
    if (!editSample) return;
    double n = (double)editSample->frames();
    count = std::clamp(count, std::min(n, (double)MIN_VIEW), n);
    viewN = (size_t)count;
    viewA = (size_t)std::clamp(from, 0.0, n - count);
}

// factor < 1 : plus près. Le marqueur touché en dernier garde sa place à l'écran s'il est visible, sinon le milieu.
void App::zoomSampler(float factor) {
    if (!editSample || !viewN) return;
    double m = (double)(markFocus == 1 ? selStart : selEnd), a = (double)viewA, n = (double)viewN;
    double at = m >= a && m <= a + n ? (m - a) / n : 0.5, keep = a + at * n;
    double c = std::clamp(n * factor, std::min((double)editSample->frames(), (double)MIN_VIEW), (double)editSample->frames());
    setView(keep - at * c, c);
}

// Va voir un marqueur de près (1/20 de seconde), ou garde le zoom s'il est déjà plus fort.
void App::zoomOn(int marker) {
    if (!editSample) return;
    markFocus = marker;
    double c = std::min((double)viewN, (double)editSample->sr * 0.05);
    setView((double)(marker == 1 ? selStart : selEnd) - c / 2, c);
}

void App::setMarker(int which, double f) {
    if (!editSample) return;
    markFocus = which;
    if (which == 1) selStart = (size_t)std::clamp(f, 0.0, (double)(selEnd > 0 ? selEnd - 1 : 0));
    else selEnd = (size_t)std::clamp(f, (double)selStart + 1, (double)editSample->frames());
    size_t len = selEnd - selStart;
    fadeIn = std::min(fadeIn, len);
    fadeOut = std::min(fadeOut, len - fadeIn);
}

// Les deux fondus ne se chevauchent pas.
void App::setFade(int which, double f) {
    size_t len = selEnd - selStart, other = which == 1 ? fadeOut : fadeIn;
    (which == 1 ? fadeIn : fadeOut) = (size_t)std::clamp(f, 0.0, (double)(len - std::min(len, other)));
}

// Potards : début, fin, fondu d'entrée, fondu de sortie. Un cran = un pixel : plus on zoome, plus c'est fin.
void App::samplerKnob(int k, int d) {
    if (!editSample || !d) return;
    double step = std::max(1.0, (double)viewN / WAVE.w) * d * (std::abs(d) > 2 ? 2 : 1);
    if (k < 2) {
        setMarker(k + 1, (double)(k ? selEnd : selStart) + step);
        double m = (double)(k ? selEnd : selStart);   // la vue suit le marqueur
        if (m < viewA || m > viewA + viewN) setView(m - viewN / 2.0, (double)viewN);
    } else {
        setFade(k - 1, (double)(k == 2 ? fadeIn : fadeOut) + step);
    }
}

// Warp : la partie choisie prend une nouvelle durée, sa hauteur ne change pas. Les fondus sont faits après.
void App::warpTo(double seconds) {
    if (!editSample) return;
    size_t len = selEnd - selStart;
    double ratio = seconds * editSample->sr / std::max<size_t>(len, 1);
    if (ratio < 0.249 || ratio > 4.01) { notify("Durée possible : de " + secs(len / editSample->sr / 4) + " à " + secs(len / editSample->sr * 4)); return; }
    SamplePtr cut = trimSample(*editSample, selStart, selEnd, 0, 0);
    SamplePtr s = stretchSample(*cut, ratio);
    if (fadeIn || fadeOut) s = trimSample(*s, 0, s->frames(), fadeIn, fadeOut);
    applyEdit(s);
    selStart = 0; selEnd = editSample->frames(); fadeIn = fadeOut = 0; markFocus = 1;
    setView(0, (double)selEnd);
    notify("Nouvelle durée : " + secs(editSample->seconds()) + ". « Annuler » revient en arrière.");
}

void App::warpMenu() {
    if (!editSample) return;
    double cur = (selEnd - selStart) / (double)editSample->sr, beat = 60.0 / eng.song.bpm, bar = beat * eng.song.barTicks() / PPQ;
    std::vector<std::string> names;
    std::vector<double> to;
    auto add = [&](const std::string& n, double t) {
        if (t < cur / 4 || t > cur * 4) return;
        names.push_back(n + "   (" + secs((float)t) + ")"); to.push_back(t);
    };
    add("1/2 temps", beat / 2); add("1 temps", beat); add("2 temps", beat * 2);
    add("1 mesure", bar); add("2 mesures", bar * 2); add("4 mesures", bar * 4); add("8 mesures", bar * 8);
    add("Un peu plus court : -5 %", cur * 0.95); add("Un peu plus long : +5 %", cur * 1.05);
    add("Moitié moins long", cur / 2); add("Deux fois plus long", cur * 2);
    names.push_back("Durée exacte, en secondes…"); to.push_back(0);
    SamplePtr was = editSample;
    askList("Warp : " + secs((float)cur) + " à caler sur " + std::to_string((int)std::lround(eng.song.bpm)) + " BPM", names, [this, to, was, cur](int i) {
        if (i < 0 || i >= (int)to.size() || editSample != was) return;
        if (to[i] > 0) { warpTo(to[i]); return; }
        askText("Durée en secondes", secs((float)cur).substr(0, secs((float)cur).size() - 2), [this, was](std::string t) {
            std::replace(t.begin(), t.end(), ',', '.');
            double v = std::atof(t.c_str());
            if (editSample != was) return;
            if (v <= 0) { notify("Durée non comprise"); return; }
            warpTo(v);
        });
    });
}

// Plus bas et plus haut niveau de [a, e[ : les blocs déjà calculés quand il y en a beaucoup.
std::pair<float, float> App::peakIn(size_t a, size_t e) {
    const Sample& s = *editSample;
    if (smpPeaksOf != &s) {
        smpPeaksOf = &s;
        smpPeaks.assign(s.frames() / PEAK + 1, {0.f, 0.f});
        for (size_t i = 0; i < s.frames(); i++) {
            float v = 0.5f * (s.L[i] + s.R[i]);
            auto& p = smpPeaks[i / PEAK];
            p.first = std::min(p.first, v); p.second = std::max(p.second, v);
        }
    }
    float lo = 0.f, hi = 0.f;
    if (e - a >= 2 * PEAK) {
        for (size_t b = a / PEAK; b <= (e - 1) / PEAK && b < smpPeaks.size(); b++) { lo = std::min(lo, smpPeaks[b].first); hi = std::max(hi, smpPeaks[b].second); }
    } else {
        for (size_t i = a; i < e && i < s.frames(); i++) { float v = 0.5f * (s.L[i] + s.R[i]); lo = std::min(lo, v); hi = std::max(hi, v); }
    }
    return {lo, hi};
}

// ---------------------------------------------------------------- tactile

void App::moveMarker(int x) {
    if (!editSample || dragMarker == 0) return;
    double t = std::clamp((double)(x - WAVE.x) / WAVE.w, 0.0, 1.0);
    if (dragMarker == 3) setView(t * editSample->frames() - viewN / 2.0, (double)viewN);
    else setMarker(dragMarker, viewA + t * viewN);
}

void App::touchSampler(int x, int y) {
    Recorder& rec = eng.recorder;
    auto bump = [](std::atomic<float>& v, float d, float lo, float hi) { v = std::clamp(v.load() + d, lo, hi); };
    if (B_THR_MINUS.contains(x, y)) bump(rec.thresholdDb, -3.f, -60.f, 0.f);
    else if (B_THR_PLUS.contains(x, y)) bump(rec.thresholdDb, 3.f, -60.f, 0.f);
    else if (B_GAIN_MINUS.contains(x, y)) bump(rec.gainDb, -3.f, 0.f, 30.f);
    else if (B_GAIN_PLUS.contains(x, y)) bump(rec.gainDb, 3.f, 0.f, 30.f);
    else if (B_MONITOR.contains(x, y)) rec.monitor = !rec.monitor;
    else if (B_ARM.contains(x, y)) {
        if (rec.state() == Recorder::IDLE) { rec.arm(); lastRecState = Recorder::ARMED; }
    } else if (B_NOW.contains(x, y)) {
        if (rec.state() != Recorder::RECORDING) { rec.start(); lastRecState = Recorder::RECORDING; }
    } else if (B_STOP.contains(x, y)) {
        if (rec.state() == Recorder::RECORDING) finishRecording();
        else rec.cancel();
        lastRecState = Recorder::IDLE;
    } else if (B_LIB_UP.contains(x, y)) libPage = std::max(0, libPage - 1);
    else if (B_LIB_DOWN.contains(x, y)) {
        int pages = std::max(1, ((int)library.size() + LIB_ROWS - 1) / LIB_ROWS);
        libPage = std::min(pages - 1, libPage + 1);
    } else if (x < 320 && y >= LIB_Y && y < LIB_Y + LIB_ROWS * LIB_ROW) {
        int i = libPage * LIB_ROWS + (y - LIB_Y) / LIB_ROW;
        if (i < (int)library.size()) {
            SamplePtr s = loadWav(library[i]);
            if (s) { setEditSample(s); prevFrom = 0; eng.preview(s, 0, s->frames()); }
            else notify("Fichier illisible : " + fs::path(library[i]).filename().string());
        }
    }
    for (int c = 0; c < 3; c++) if (B_CH[c].contains(x, y)) rec.channelMode = c;
    for (int d = 0; d < 3; d++) if (B_DEST[d].contains(x, y)) { selTrack = DEST_TRACK[d]; assignNext = removeMode = false; }

    if (!editSample) return;
    if (WAVE.contains(x, y)) {
        double f = viewA + (double)(x - WAVE.x) / WAVE.w * viewN;
        dragMarker = std::fabs(f - (double)selStart) <= std::fabs(f - (double)selEnd) ? 1 : 2;
        drag = D_MARKER;
        moveMarker(x);
    } else if (Box{OVER.x, OVER.y - 2, OVER.w, OVER.h + 8}.contains(x, y)) {
        dragMarker = 3;
        drag = D_MARKER;
        moveMarker(x);
    } else if (Z_START.contains(x, y)) zoomOn(1);
    else if (Z_END.contains(x, y)) zoomOn(2);
    else if (Z_IN.contains(x, y)) zoomSampler(0.5f);
    else if (Z_OUT.contains(x, y)) zoomSampler(2.f);
    else if (Z_ALL.contains(x, y)) setView(0, (double)editSample->frames());
    else if (B_PLAY.contains(x, y)) {
        if (eng.previewing()) eng.stopPreview();
        else if (trimPending()) {   // on entend la coupe et les fondus avant de les appliquer
            SamplePtr p = trimSample(*editSample, selStart, selEnd, fadeIn, fadeOut);
            prevFrom = selStart;
            eng.preview(p, 0, p->frames());
        } else { prevFrom = 0; eng.preview(editSample, 0, editSample->frames()); }
    } else if (B_CROP.contains(x, y)) {
        if (trimPending()) {
            applyEdit(trimSample(*editSample, selStart, selEnd, fadeIn, fadeOut));
            fadeIn = fadeOut = 0;
            notify("Appliqué. « Annuler » revient en arrière.");
        } else notify("Règle d'abord le début, la fin ou un fondu");
    } else if (B_NORM.contains(x, y)) applyEdit(normalizeSample(*editSample));
    else if (B_REV.contains(x, y)) {
        applyEdit(reverseSample(*editSample));
        size_t n = editSample->frames(), a = selStart;   // la partie choisie se retourne avec le son
        selStart = n - selEnd; selEnd = n - a;
        std::swap(fadeIn, fadeOut);
    }
    else if (B_UNDO.contains(x, y)) undoEdit(false);
    else if (B_ORIG.contains(x, y)) backToOriginal();
    else if (B_SAVE.contains(x, y)) { saveSampleAs(); return; }
    if (B_WARP.contains(x, y)) { warpMenu(); return; }
    for (int i = 0; i < 2; i++) {
        float ms = (i ? fadeOut : fadeIn) / editSample->sr * 1000.f;
        int dir = F_MINUS[i].contains(x, y) ? -1 : F_PLUS[i].contains(x, y) ? 1 : 0;
        if (dir) setFade(i + 1, fadeStep(ms, dir) / 1000.0 * editSample->sr);
        else if (F_VAL[i].contains(x, y)) setFade(i + 1, 0);
    }

    bool kit = track(selTrack).isKit();
    if (kit) {
        for (int p = 0; p < 16; p++) if (miniPad(p).contains(x, y)) {
            assignToPad(selTrack, p);
            eng.liveNoteOn(selTrack, padPitch(selTrack, p), 110);
            padFlash[p] = 1.f;
        }
        if (B_NEXT.contains(x, y)) { assignNext = !assignNext; removeMode = false; }
        if (B_REMOVE.contains(x, y)) { removeMode = !removeMode; assignNext = false; }
    } else if (B_TO_SYNTH.contains(x, y)) {
        if (auto* syn = dynamic_cast<PolySynth*>(track(selTrack).inst.get())) {
            std::lock_guard<std::recursive_mutex> lk(eng.mtx);
            syn->sample = editSample;
            syn->params[0].value = (float)PolySynth::SND_SAMPLE;
            notify(editSample->name + " chargé dans le Synthé");
        }
    }
}

// ---------------------------------------------------------------- dessin

void App::drawSampler() {
    Recorder& rec = eng.recorder;
    // --- Entrée
    cv.text(12, 64, "Entrée", 2, TEXT);
    for (int c = 0; c < 2; c++) {
        const Box& m = c ? M_R : M_L;
        float lvl = c ? inMeterR : inMeterL;
        cv.fill(m, 0x101010);
        int y = dbToY(toDb(lvl), m);
        float db = toDb(lvl);
        uint32_t col = db > -3.f ? RED : db > -12.f ? 0xE8C547 : GREEN;
        cv.fill(m.x, y, m.w, m.y + m.h - y, col);
        cv.text(m.x + 14, m.y + m.h + 4, c ? "D" : "G", 2, DIM);
    }
    for (int db = 0; db >= -60; db -= 12) {
        int y = dbToY((float)db, M_L);
        cv.fill(M_L.x - 6, y, 4, 1, DIM);
        cv.fill(M_R.x + M_R.w + 2, y, 4, 1, DIM);
    }
    int ty = dbToY(rec.thresholdDb, M_L);
    cv.fill(M_L.x - 4, ty, M_R.x + M_R.w - M_L.x + 8, 2, RED);

    char b[48];
    cv.text(130, 92, "Seuil", 2, DIM);
    button3d(cv, B_THR_MINUS, "-", false); button3d(cv, B_THR_PLUS, "+", false);
    std::snprintf(b, sizeof b, "%d dB", (int)rec.thresholdDb.load());
    cv.textCentered({180, 112, 76, 36}, b, 2, TEXT);
    cv.text(130, 160, "Gain", 2, DIM);
    button3d(cv, B_GAIN_MINUS, "-", false); button3d(cv, B_GAIN_PLUS, "+", false);
    std::snprintf(b, sizeof b, "+%d dB", (int)rec.gainDb.load());
    cv.textCentered({180, 180, 76, 36}, b, 2, TEXT);
    cv.text(130, 228, "Canaux", 2, DIM);
    const char* chl[3] = {"St.", "G", "D"};
    for (int c = 0; c < 3; c++) button3d(cv, B_CH[c], chl[c], rec.channelMode == c, SAMPLER_COLOR);
    button3d(cv, B_MONITOR, "Écoute", rec.monitor, 0xE8C547);

    Recorder::State st = rec.state();
    bool blink = std::fmod(time, 0.6f) < 0.3f;
    button3d(cv, B_ARM, "● Armer", st == Recorder::ARMED && blink, RED);
    button3d(cv, B_NOW, "● Direct", st == Recorder::RECORDING, RED);
    button3d(cv, B_STOP, "■ Stop", false);
    std::string status;
    if (st == Recorder::ARMED) status = "En attente du signal…";
    else if (st == Recorder::RECORDING) {
        std::snprintf(b, sizeof b, "Enregistrement %.1f s", rec.seconds());
        status = b;
        std::replace(status.begin(), status.end(), '.', ',');
    }
    else if (!rec.hasInput()) status = "Pas d'entrée audio";
    else status = "Prêt";
    cv.text(12, 476, status, 2, st == Recorder::IDLE ? DIM : RED);

    // --- Bibliothèque
    cv.fill(10, 500, 300, 1, LINE);
    cv.text(12, 510, "Samples (" + std::to_string(library.size()) + ")", 2, TEXT);
    button3d(cv, B_LIB_UP, "▲", false); button3d(cv, B_LIB_DOWN, "▼", false);
    for (int r = 0; r < LIB_ROWS; r++) {
        int i = libPage * LIB_ROWS + r;
        if (i >= (int)library.size()) break;
        Box row{10, LIB_Y + r * LIB_ROW, 300, LIB_ROW - 4};
        bool cur = editSample && editSample->path == library[i];
        cv.fill(row, cur ? scaleColor(SAMPLER_COLOR, 0.45f) : PANEL);
        cv.text(row.x + 10, row.y + 9, fit(fs::path(library[i]).stem().string(), 23), 2, TEXT);
    }
    if (samplesDir.empty()) cv.text(12, LIB_Y + 8, "(pas de dossier)", 2, DIM);

    // --- Forme d'onde
    cv.fill(WAVE, 0x101010);
    cv.frame(WAVE, LINE);
    if (!editSample) {
        cv.text(330, 64, "Aucun sample", 2, DIM);
        cv.textCentered(WAVE, "Enregistre, ou touche un sample de la bibliothèque", 2, DIM);
    } else {
        const Sample& s = *editSample;
        cv.text(330, 64, s.name + " · " + secs(s.seconds()) + " · " + std::to_string((int)s.sr) + " Hz", 2, TEXT);
        size_t n = s.frames();
        int mid = WAVE.y + WAVE.h / 2;
        if (!viewN || viewA + viewN > n) { viewA = 0; viewN = n; }
        auto xOf = [&](double f) { return WAVE.x + (int)std::clamp((f - (double)viewA) / std::max<size_t>(viewN, 1) * WAVE.w, -4.0, WAVE.w + 4.0); };
        int x0 = xOf((double)selStart), x1 = xOf((double)selEnd), l = std::clamp(x0, WAVE.x, WAVE.x + WAVE.w), r = std::clamp(x1, WAVE.x, WAVE.x + WAVE.w);
        cv.fill(l, WAVE.y + 1, std::max(1, r - l), WAVE.h - 2, 0x2A1F2B);
        auto gainAt = [&](size_t f) {   // ce que les fondus laisseront passer
            if (f < selStart || f >= selEnd) return 1.f;
            float g = 1.f;
            if (fadeIn && f < selStart + fadeIn) g *= (float)(f - selStart) / fadeIn;
            if (fadeOut && f >= selEnd - fadeOut) g *= (float)(selEnd - f) / fadeOut;
            return g;
        };
        int half = WAVE.h / 2 - 4;
        for (int px = 0; px < WAVE.w; px++) {
            size_t a = viewA + (size_t)((double)viewN * px / WAVE.w), e = std::max(a + 1, viewA + (size_t)((double)viewN * (px + 1) / WAVE.w));
            auto [lo, hi] = peakIn(a, e);
            int y0 = mid - (int)(hi * half), y1 = mid - (int)(lo * half);
            bool in = a >= selStart && a < selEnd;
            float g = gainAt(a);
            if (g < 1.f) {
                cv.fill(WAVE.x + px, y0, 1, std::max(1, y1 - y0), 0x4A364C);
                y0 = mid - (int)(hi * g * half); y1 = mid - (int)(lo * g * half);
            }
            cv.fill(WAVE.x + px, y0, 1, std::max(1, y1 - y0), in ? SAMPLER_COLOR : 0x6A4A6C);
            if (g < 1.f) cv.fill(WAVE.x + px, WAVE.y + WAVE.h - 4 - (int)(g * (WAVE.h - 8)), 1, 3, 0xFFD23F);   // la pente du fondu
        }
        if (selStart >= viewA && selStart <= viewA + viewN) { cv.fill(std::min(l, WAVE.x + WAVE.w - 2), WAVE.y, 2, WAVE.h, GREEN); cv.fill(std::min(l, WAVE.x + WAVE.w - 12), WAVE.y, 12, 12, GREEN); }
        if (selEnd >= viewA && selEnd <= viewA + viewN) { cv.fill(std::max(r - 2, WAVE.x), WAVE.y, 2, WAVE.h, RED); cv.fill(std::max(r - 12, WAVE.x), WAVE.y, 12, 12, RED); }
        double play = eng.previewing() ? prevFrom + eng.previewPos() : -1;
        if (play >= viewA && play < viewA + viewN) cv.fill(xOf(play), WAVE.y, 2, WAVE.h, 0xFFFFFF);
        // Le sample entier : la partie montrée est claire, on la glisse
        auto ox = [&](double f) { return OVER.x + (int)(f / std::max<size_t>(n, 1) * OVER.w); };
        cv.fill(OVER, 0x101010);
        int va = ox((double)viewA), vb = std::max(va + 4, ox((double)(viewA + viewN)));
        cv.fill(va, OVER.y, vb - va, OVER.h, 0x3A3A3A);
        for (int px = 0; px < OVER.w; px++) {
            size_t a = (size_t)((double)n * px / OVER.w), e = std::max(a + 1, (size_t)((double)n * (px + 1) / OVER.w));
            auto [lo, hi] = peakIn(a, e);
            int h = std::max(1, (int)((hi - lo) * 0.5f * (OVER.h - 4)));
            cv.fill(OVER.x + px, OVER.y + OVER.h / 2 - h / 2, 1, h, a >= selStart && a < selEnd ? SAMPLER_COLOR : 0x6A4A6C);
        }
        cv.fill(std::min(ox((double)selStart), OVER.x + OVER.w - 2), OVER.y, 2, OVER.h, GREEN);
        cv.fill(std::max(ox((double)selEnd) - 2, OVER.x), OVER.y, 2, OVER.h, RED);
        cv.frame(va, OVER.y, vb - va, OVER.h, TEXT, 1);
        float sr = s.sr;
        cv.text(330, 312, "Début " + secs(selStart / sr) + "   Fin " + secs(selEnd / sr) +
                          "   Durée " + secs((selEnd - selStart) / sr), 2, DIM);
        button3d(cv, Z_START, "Début", false);
        button3d(cv, Z_END, "Fin", false);
        button3d(cv, Z_OUT, "-", false);
        button3d(cv, Z_IN, "+", false);
        button3d(cv, Z_ALL, "Tout", viewN == n, SAMPLER_COLOR);
        for (int i = 0; i < 2; i++) {
            size_t f = i ? fadeOut : fadeIn;
            cv.text(F_MINUS[i].x - (i ? 98 : 86), 340, "Fondu", 2, DIM);
            cv.text(F_MINUS[i].x - (i ? 98 : 86), 360, i ? "sortie" : "entrée", 2, DIM);
            button3d(cv, F_MINUS[i], "-", false);
            button3d(cv, F_PLUS[i], "+", false);
            cv.textCentered(F_VAL[i], msecs(f / sr), 2, f ? TEXT : DIM);
        }
    }
    bool has = editSample != nullptr;
    button3d(cv, B_PLAY, eng.previewing() ? "■ Arrêter" : "▶ Écouter", eng.previewing(), GREEN);
    button3d(cv, B_CROP, "Appliquer", trimPending(), 0xFFD23F);
    button3d(cv, B_NORM, "Normaliser", false);
    button3d(cv, B_REV, "Inverser", false);
    button3d(cv, B_UNDO, "Annuler", false);
    button3d(cv, B_WARP, "Warp…", false);
    if (has && smpUndo.empty()) { cv.fill(B_UNDO, 0x1C1C1C); cv.frame(B_UNDO, LINE); cv.textCentered(B_UNDO, "Annuler", 2, 0x5A5A5A); }
    if (has) button3d(cv, B_SAVE, "Sauver sous…", false);
    if (has && hasOriginal) button3d(cv, B_ORIG, "Revenir à l'original", false);
    if (!has) for (const Box* bx : {&B_PLAY, &B_CROP, &B_NORM, &B_REV, &B_UNDO, &B_WARP}) cv.frame(*bx, 0x1A1A1A, 3);

    // --- Assignation
    cv.text(330, 452, "Assigner à", 2, TEXT);
    for (int d = 0; d < 3; d++) {
        const Track& tr = track(DEST_TRACK[d]);
        button3d(cv, B_DEST[d], tr.name, selTrack == DEST_TRACK[d], tr.color);
    }
    const Track& tr = track(selTrack);
    if (tr.isKit()) {
        auto* kit = dynamic_cast<const DrumKit*>(tr.inst.get());
        int b0 = padBank[selTrack] * DrumKit::BANK;
        cv.text(820, 496, std::string("Banque ") + char('A' + padBank[selTrack]) + " (boutons Pad Bank)", 2, DIM);
        for (int p = 0; p < 16; p++) {
            Box r = miniPad(p);
            bool hasSmp = kit && kit->sample(b0 + p) != nullptr;
            uint32_t base = hasSmp ? scaleColor(SAMPLER_COLOR, 0.55f) : scaleColor(tr.color, 0.25f);
            cv.fill(r, mix(base, 0xFFFFFF, padFlash[p] * 0.6f));
            cv.text(r.x + 6, r.y + 6, std::string(1, char('A' + padBank[selTrack])) + std::to_string(p + 1), 1, hasSmp ? DARK : DIM);
            cv.textFit({r.x + 6, r.y + 18, r.w - 10, r.h - 19}, tr.inst->soundName(b0 + p), 2, hasSmp ? DARK : TEXT);
        }
        button3d(cv, B_NEXT, assignNext ? "Tape un pad…" : "Pad suivant", assignNext && blink, SAMPLER_COLOR);
        button3d(cv, B_REMOVE, removeMode ? "Touche un pad…" : "Son d'origine", removeMode, 0xE8C547);
        cv.text(1020, 676, "Touche un pad ici,", 2, DIM);
        cv.text(1020, 698, "ou « Pad suivant »", 2, DIM);
        cv.text(1020, 720, "puis tape un pad", 2, DIM);
        cv.text(1020, 742, "de la MPC.", 2, DIM);
    } else {
        button3d(cv, B_TO_SYNTH, "Charger dans le Synthé", false);
        auto* syn = dynamic_cast<const PolySynth*>(tr.inst.get());
        std::string cur = syn && syn->sample ? syn->sample->name : "aucun";
        cv.text(330, 610, "Sample du Synthé : " + cur, 2, TEXT);
        cv.text(330, 640, "Joué sur tout le clavier : do3 = hauteur d'origine.", 2, DIM);
        cv.text(330, 664, "Le son du Synthé passe sur « Sample » ; Attaque, Relâche", 2, DIM);
        cv.text(330, 688, "et Brillance (filtre) restent réglables dans la Session.", 2, DIM);
    }
    if (samplerMsgTime > 0.f) {
        Box m{330, 304, 940, 30};
        cv.fill(m, scaleColor(SAMPLER_COLOR, 0.35f));
        cv.text(m.x + 10, m.y + 8, samplerMsg, 2, TEXT);
    }
}

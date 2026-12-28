// Enregistrement : où vont les notes, et où l'on en est. Bandeau rouge en Session et en Arrangement (à la place
// de celui de la setlist), titre rouge dans le séquenceur, trait rouge sous la barre du haut partout ailleurs.
#include "app.h"
#include <algorithm>
#include <cmath>

namespace {
const uint32_t RED = 0xE03A30, RED_DARK = 0x5A1A16, RED_MID = 0x7A201A, WHITE = 0xFFFFFF, DARK = 0x111111;
Box addBox(const Box& b) { return {b.x + b.w - 330, b.y + 5, 150, b.h - 10}; }
Box replaceBox(const Box& b) { return {b.x + b.w - 176, b.y + 5, 170, b.h - 10}; }
}  // namespace

App::RecState App::recState() const {
    if (!recording) return REC_OFF;
    if (!eng.isPlaying()) return REC_READY;
    return eng.playingClip(selTrack) == selScene ? REC_ON : REC_WAIT;
}

const char* App::recWord() const {
    static const char* W[] = {"", "PRÊT", "ATTEND", "ENREGISTRE"};
    return W[recState()];
}

// « Basse · Scène 2 · Clip 2 »
std::string App::recTarget() const {
    const Clip& c = track(selTrack).clips[selScene];
    return track(selTrack).name + " · Scène " + std::to_string(selScene + 1) + " · " + (c.exists ? c.name : "nouveau clip");
}

std::string App::recDetail() const {
    switch (recState()) {
        case REC_READY: return "Appuie sur PLAY";
        case REC_WAIT:
            if (eng.queuedClip(selTrack) == selScene) return "Part à la prochaine mesure";
            return eng.songMode() ? "Une note quitte l'arrangement et lance ce clip" : "Joue une note : le clip partira";
        case REC_ON: {
            const Clip& c = track(selTrack).clips[selScene];
            int bar = std::max(1, eng.song.barTicks()), n = std::max(1, (c.len + bar - 1) / bar);
            std::string s = "Mesure " + std::to_string(std::max(0, eng.clipPos(selTrack)) / bar + 1) + " / " + std::to_string(n);
            for (int t = 0; t < NTRACKS; t++) if (t != selTrack && recOnTrack(t)) s += " · aussi : " + track(t).name;   // clavier MIDI sur une autre piste
            return s;
        }
        default: return "";
    }
}

// Une note vient d'être enregistrée sur cette piste (clavier MIDI, pads).
bool App::recOnTrack(int t) const { return recording && eng.isPlaying() && time - recAt[t] < 4.f && eng.playingClip(t) == selScene; }

void App::drawRecBar(const Box& b) {
    RecState st = recState();
    bool blink = std::fmod(time, 0.8f) < 0.5f;
    cv.fill(b, st == REC_ON ? RED : RED_DARK); cv.frame(b, RED, 3);
    if (st != REC_WAIT || blink) cv.disc(b.x + 26, b.y + b.h / 2, 12, WHITE);
    cv.text(b.x + 50, b.y + b.h / 2 - 11, recWord(), 3, WHITE);
    int x = b.x + 50 + Canvas::textWidth(recWord(), 3) + 20, w = addBox(b).x - 10 - x;
    cv.fitted(x, b.y + 7, w, recTarget(), 2, WHITE);
    cv.fitted(x, b.y + 30, w, recDetail(), 2, 0xFFD9D5);
    auto choice = [&](const Box& r, const char* label, bool on) {
        cv.focusable(r);
        cv.fill(r, on ? WHITE : RED_MID);
        cv.textCentered(r, label, 2, on ? DARK : WHITE);
    };
    choice(addBox(b), "Ajoute", overdub);
    choice(replaceBox(b), "Remplace", !overdub);
}

bool App::touchRecBar(const Box& b, int x, int y) {
    if (!b.contains(x, y)) return false;
    if (addBox(b).contains(x, y)) overdub = true;
    else if (replaceBox(b).contains(x, y)) overdub = false;
    return true;
}

// Le clip visé : cadre rouge et étiquette.
void App::drawRecClip(const Box& r, bool target) {
    cv.frame(r, RED, target ? 6 : 3);
    Box g{r.x + r.w - 64, r.y + r.h - 32, 58, 26};
    cv.fill(g, RED);
    cv.textCentered(g, "REC", 2, WHITE);
}

// Séquenceur : le titre du clip.
void App::drawRecTitle(const Box& b, const std::string& clip) {
    cv.fill(b, recState() == REC_ON ? RED : RED_DARK); cv.frame(b, RED, 2);
    cv.disc(b.x + 14, b.y + 14, 6, WHITE);
    cv.text(b.x + 27, b.y + 6, recWord(), 2, WHITE);
    cv.fitted(b.x + 10, b.y + 26, b.w - 16, clip, 2, 0xFFD9D5);
}

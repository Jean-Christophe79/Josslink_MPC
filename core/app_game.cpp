// Le jeu caché dans MENU → Système (arcade.h) : l'ouvrir, le fermer, lui donner les commandes de la MPC.
// La lecture est mise en pause à l'ouverture ; rien n'est joué ni enregistré dans le morceau pendant la partie.
#include "app.h"
#include "arcade.h"
#include <chrono>
#include <fstream>

void App::openGame() {
    if (game) return;
    if (eng.recorder.state() != Recorder::IDLE) { say("Enregistrement en cours"); return; }
    int best = 0;
    if (!dataDir.empty()) { std::ifstream in(dataDir + "/jeu.cfg"); in >> best; }
    uint32_t seed = (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count();
    auto g = std::make_shared<Arcade>(eng, std::max(0, best), seed);
    // Ce qui sonne ou est tenu s'arrête ; la lecture reprendra au même endroit avec PLAY.
    for (int p = 0; p < 16; p++) if (held[p].on) padUp(p);
    if (eng.isPlaying()) eng.pause();
    recording = false;
    sustain = false; sustained.clear(); bassKeys.clear();
    repeatHeld = eraseHeld = false;
    for (int t = 0; t < NTRACKS; t++) { for (auto& h : keyHeld[t]) h = Held(); eng.liveAllOff(t); }
    eng.stopPreview();
    gameBest = best;
    game = g;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    eng.extra = game->sound;
}

void App::closeGame() {
    if (!game) return;
    std::shared_ptr<Engine::Extra> old;   // libéré hors du verrou
    {
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        old.swap(eng.extra);
    }
    if (game->best > gameBest && !dataDir.empty()) std::ofstream(dataDir + "/jeu.cfg") << game->best << "\n";
    game.reset();
}

void App::updateGame(float dt) {
    if (!game) return;
    game->update(dt, dlg.kind != Dialog::NONE);
    if (game->quit) closeGame();
}

void App::drawGame() { game->draw(cv); }

void App::gameButton(Btn b) {
    switch (b) {
        case Btn::MENU: case Btn::MAIN: closeGame(); break;
        case Btn::PLAY: case Btn::STOP: case Btn::PLAY_START: game->togglePause(); break;
        case Btn::MINUS: game->hold(-1, true); break;
        case Btn::PLUS: game->hold(1, true); break;
        default: break;   // le reste ne doit rien changer au morceau
    }
}

bool App::gameTouch(int x, int y, int phase) {
    if (!game || dlg.kind != Dialog::NONE) return false;
    if (phase == 0) game->touch(x, y);
    if (game->quit) closeGame();
    return true;
}
void App::gameButtonUp(Btn b) { if (b == Btn::MINUS || b == Btn::PLUS) game->hold(b == Btn::PLUS ? 1 : -1, false); }
void App::gamePad(int pad, bool down) { game->pad(pad, down); }
void App::gameKnob(int k, int d) { game->knob(k, d); }
void App::gameWheel(int d) { game->wheel(d); }
void App::gamePush() { game->push(); }
uint32_t App::gamePadColor(int pad) const { return game->padColor(pad); }
bool App::gameRunning() const { return !game->paused; }

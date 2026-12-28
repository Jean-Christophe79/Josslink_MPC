// Le casse-briques « Josskanoïd » (voir arcade.h) : règles et dessin.
#include "arcade.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
const float FW = 960.f, FH = 800.f;                 // terrain, à gauche ; tableau de bord à droite
const float PY = 742.f, PH = 18.f, R = 9.f;         // raquette, balle
const float BW = 80.f, BH = 32.f, BY = 84.f;        // briques
const uint32_t TEXT = 0xE8E8E8, DIM = 0x8A8A9A, JGREEN = 0x70AD47, JORANGE = 0xED7D31, JYELLOW = 0xFFC000, NIGHT = 0x000000;
// Les couleurs du logo, puis les deux autres bandes de l'écran de démarrage.
const uint32_t LOGO[3] = {JGREEN, JORANGE, JYELLOW};
const uint32_t COL[6] = {JGREEN, JORANGE, JYELLOW, 0xE04848, 0x4AA3DF, 0xC8C8C8};
const uint32_t STRIPES[5] = {0xE04848, JORANGE, JYELLOW, JGREEN, 0x4AA3DF};
const char* const JOSS[4] = {"J", "O", "S", "S"};
const Box B_PAUSE{980, 560, 280, 64}, B_TUNE{980, 636, 280, 64}, B_QUIT{980, 712, 280, 72};

// Dessins des niveaux : un chiffre = une couleur, A à F = brique dure (deux coups), J O S Z = briques magiques.
const char* const LEVELS[7][8] = {
    {"111.222.333.", "111.222.333.", "............", ".J..O..S..Z.", "............", "111.222.333.", "111.222.333.", "............"},     // le logo
    {"...3....3...", "....3..3....", "...333333...", "..33B33B33..", ".3333333333.", ".3.333333.3.", ".3.3....3.3.", "....33.33..."},   // extraterrestre
    {"111111111111", "222222222222", "333333333333", "444444444444", "555555555555", "............", "............", "............"},
    {".....55.....", "....5555....", "...555555...", ".6666666666.", "BABABABABABA", ".6666666666.", "...4..4..4..", "............"},      // soucoupe
    {"1..........1", "21........12", "321......123", "4321....1234", "54321..12345", "654321123456", "............", "............"},
    {"....3333....", "..33333333..", ".3333333333.", "333DD33DD333", "333333333333", ".33DDDDDD33.", "..33333333..", "....3333...."},      // smiley
    {"A.B.C.D.E.F.", ".1.2.3.4.5.6", "A.B.C.D.E.F.", ".1.2.3.4.5.6", "A.B.C.D.E.F.", ".1.2.3.4.5.6", "............", "............"},
};
const char* const BONUS_NAME[5] = {"LARGE", "x3", "LASER", "+1", "LENT"};
const uint32_t BONUS_COL[5] = {0x4AA3DF, JYELLOW, 0xE04848, JGREEN, JORANGE};
}  // namespace

Arcade::Arcade(Engine& e, int b, uint32_t seed) : best(b), eng(e) {
    rng.s = seed * 2654435761u | 1u;
    for (int i = 0; i < 8; i++) rng.next();
    sound = std::make_shared<ArcadeSound>(eng.sampleRate(), seed ^ 0x5bd1e995u);
    sound->say(ArcadeSound::COME);           // pas encore branché au moteur : pas de verrou
    for (int i = 0; i < 110; i++) stars.push_back({rnd() * FW, rnd() * FH, 0.15f + rnd() * 0.85f});
    loadLevel();
}

void Arcade::fx(ArcadeSound::Fx f, float x, float gain, float semis) {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    sound->fx(f, gain, x / FW * 2.f - 1.f, semis);
}

void Arcade::talk(ArcadeSound::Say s, float x, float gain) {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    sound->say(s, gain, x / FW * 2.f - 1.f);
}

void Arcade::tune() {
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    sound->newTune(level);
}

float Arcade::speed() const { return std::min(760.f, 440.f + 28.f * (level - 1)) * (slow > 0.f ? 0.65f : 1.f); }

void Arcade::newBall() {
    balls.clear();
    balls.push_back({px, PY - R - 1.f, 0.f, 0.f, true});
    state = READY;
}

void Arcade::loadLevel() {
    int d = (level - 1) % 7;
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            char ch = LEVELS[d][r][c];
            Brick& b = bricks[r][c];
            b = Brick();
            if (ch == '.') continue;
            int m = ch == 'J' ? 0 : ch == 'O' ? 1 : ch == 'S' ? 2 : ch == 'Z' ? 3 : -1;
            if (m >= 0) { b.hp = 1; b.col = COL[m % 3]; b.letter = m; continue; }
            bool hard = ch >= 'A';
            b.hp = hard || (level > 7 && rnd() < 0.25f) ? 2 : 1;
            b.col = COL[hard ? ch - 'A' : ch - '1'];
        }
    if (d) for (int m = 0; m < 4; m++) {         // ailleurs, quatre briques au hasard deviennent magiques
        std::vector<Brick*> free;
        for (auto& row : bricks) for (Brick& b : row) if (b.hp > 0 && b.letter < 0) free.push_back(&b);
        if (free.empty()) break;
        Brick& b = *free[std::min(free.size() - 1, (size_t)(rnd() * free.size()))];
        b.hp = 1; b.letter = m;
    }
    for (bool& l : letters) l = false;
    bonus.clear(); shots.clear();
    slow = 0.f;
    if (joss <= 0.f) wide = laser = 0.f;
    newBall();
    say("NIVEAU " + std::to_string(level));
}

void Arcade::restart() {
    score = 0; lives = 3; level = 1; ufoDir = 0; ufoWait = 14.f; joss = 0.f;
    loadLevel();
    tune();
}

bool Arcade::launch() {
    if (paused) { togglePause(); return true; }
    if (state == OVER) { if (msgT <= 0.f) restart(); return true; }
    bool launched = false;
    for (Ball& b : balls) if (b.stuck) {
        float a = (rnd() - 0.5f) * 0.9f;
        b.stuck = false; b.vx = std::sin(a) * speed(); b.vy = -std::cos(a) * speed();
        launched = true;
    }
    if (launched) { state = PLAY; shotWait = 0.2f; fx(ArcadeSound::PEW, px, 0.7f, -5.f); }
    return launched;
}

// Seulement avec le bonus LASER (ou le mode JOSS) : deux tirs, aux bords de la raquette. Pad tenu : en rafale.
void Arcade::fire() {
    if (state != PLAY || laser <= 0.f || shotWait > 0.f) return;
    shots.push_back({px - half() + 12.f, PY - 10.f}); shots.push_back({px + half() - 12.f, PY - 10.f});
    shotWait = 0.14f;
    fx(ArcadeSound::PEW, px, 0.7f);
}

void Arcade::togglePause() { if (state != OVER) paused = !paused; }

void Arcade::touch(int x, int y) {
    if (B_QUIT.contains(x, y)) { quit = true; return; }
    if (B_PAUSE.contains(x, y)) { togglePause(); return; }
    if (B_TUNE.contains(x, y)) { tune(); say(sound->hard ? "HARDCORE !" : "LO-FI"); if (state == OVER) msgT = 0.f; return; }
    if (x >= (int)FW) return;
    launch();   // le doigt ne déplace pas la raquette et ne tire pas
}

void Arcade::hold(int dir, bool down) {
    if (down) { holdDir = dir; if (!paused) tx += 24.f * dir; }
    else if (holdDir == dir) holdDir = 0;
}
void Arcade::wheel(int d) { if (!paused) tx += 48.f * d; }

void Arcade::pad(int p, bool down) {
    if (p < 0 || p > 15) return;
    padHeld[p] = down;
    if (down && !launch()) fire();
}

void Arcade::knob(int k, int d) {
    if (k == 0) { if (!paused) tx += 11.f * d; return; }
    std::atomic<float>& v = k == 1 ? sound->cutoff : k == 2 ? sound->reso : sound->decay;
    v = std::clamp(v + d / 127.f, 0.f, k == 2 ? 0.95f : 0.8f);
}

void Arcade::burst(float x, float y, uint32_t col, int n) {
    for (int i = 0; i < n && sparks.size() < 160; i++) {
        float a = rnd() * 6.2832f, v = 60.f + 260.f * rnd();
        sparks.push_back({x, y, std::cos(a) * v, std::sin(a) * v, 0.4f + 0.5f * rnd(), col});
    }
}

void Arcade::breakBrick(int r, int c) {
    Brick& b = bricks[r][c];
    float x = (c + 0.5f) * BW, y = BY + (r + 0.5f) * BH;
    b.flash = 1.f;
    dry = 0.f;
    float note = (float)sound->scaleNote(ROWS - 1 - r + c % 3);   // dans la gamme de la basse
    if (--b.hp > 0) { fx(ArcadeSound::HIT, x, 0.7f, note - 12.f); return; }
    score += 10 * level * (joss > 0.f ? 2 : 1);
    if (b.letter >= 0) {
        letters[b.letter] = true;
        score += 100;
        burst(x, y, JYELLOW, 14);
        if (letters[0] && letters[1] && letters[2] && letters[3]) {   // JOSS ! Tout à la fois, points doublés
            for (bool& l : letters) l = false;
            joss = wide = laser = 14.f; score += 500; shake = 1.f;
            say("JOSS !"); msgT = 2.2f;
            fx(ArcadeSound::LEVEL, 480.f, 0.5f); fx(ArcadeSound::BOOM, 480.f, 0.9f);
            talk(ArcadeSound::CHOIR, 480.f, 1.2f);
            bonus.push_back({px, PY - 160.f, 1});                      // et trois balles, juste au-dessus de la raquette
        } else {                                                       // de plus en plus enjouée à chaque lettre
            int n = letters[0] + letters[1] + letters[2] + letters[3];
            talk(n == 1 ? ArcadeSound::SOFT : n == 2 ? ArcadeSound::OH : ArcadeSound::YES, x);
        }
    }
    fx(ArcadeSound::HIT, x, 0.9f, note);
    if (rnd() < 0.3f) fx(ArcadeSound::BOOM, x, 0.35f, 5.f);
    burst(x, y, b.col, 9);
    if (rnd() < 0.15f && bonus.size() < 3) { int k = (int)(rnd() * 5.f); if (k == 3 && rnd() < 0.6f) k = 1; bonus.push_back({x, y, std::min(k, 4)}); }
}

// Brique touchée par un disque : la casse (ou l'abîme).
bool Arcade::hitBrick(float x, float y, float r) {
    int c0 = std::max(0, (int)((x - r) / BW)), c1 = std::min(COLS - 1, (int)((x + r) / BW));
    int r0 = std::max(0, (int)((y - r - BY) / BH)), r1 = y + r < BY ? -1 : std::min(ROWS - 1, (int)((y + r - BY) / BH));
    for (int q = r0; q <= r1; q++)
        for (int c = c0; c <= c1; c++) {
            if (bricks[q][c].hp <= 0) continue;
            float nx = std::clamp(x, c * BW + 2.f, (c + 1) * BW - 2.f), ny = std::clamp(y, BY + q * BH + 2.f, BY + (q + 1) * BH - 2.f);
            if ((x - nx) * (x - nx) + (y - ny) * (y - ny) > r * r) continue;
            breakBrick(q, c);
            return true;
        }
    return false;
}

void Arcade::step(float dt) {
    for (Ball& b : balls) {
        if (b.stuck) { b.x = px; b.y = PY - R - 1.f; continue; }
        float v = std::hypot(b.vx, b.vy), k = speed() / std::max(1.f, v);   // vitesse du niveau
        b.vx *= k; b.vy *= k;
        float mn = speed() * 0.22f;                                         // jamais presque à l'horizontale
        if (std::fabs(b.vy) < mn) b.vy = b.vy < 0.f ? -mn : mn;
        float x0 = b.x, y0 = b.y;
        b.x += b.vx * dt;
        if (b.x < R) { b.x = R; b.vx = std::fabs(b.vx); fx(ArcadeSound::WALL, b.x); }
        else if (b.x > FW - R) { b.x = FW - R; b.vx = -std::fabs(b.vx); fx(ArcadeSound::WALL, b.x); }
        else if (hitBrick(b.x, b.y, R)) { b.x = x0; b.vx = -b.vx; }
        b.y += b.vy * dt;
        if (b.y < R) { b.y = R; b.vy = std::fabs(b.vy); fx(ArcadeSound::WALL, b.x); }
        else if (hitBrick(b.x, b.y, R)) { b.y = y0; b.vy = -b.vy; }
        if (b.vy > 0.f && b.y + R >= PY && b.y < PY + PH && std::fabs(b.x - px) < half() + R) {
            float a = std::clamp((b.x - px) / half(), -1.f, 1.f) * 1.05f;   // le bord de la raquette dévie
            b.vx = std::sin(a) * speed(); b.vy = -std::cos(a) * speed(); b.y = PY - R;
            fx(ArcadeSound::PADDLE, b.x, 0.8f, (b.x - px) / half() * 5.f);
        }
        if (ufoDir && std::fabs(b.x - ufoX) < 46.f && std::fabs(b.y - 52.f) < 26.f) {
            score += 500; b.vy = std::fabs(b.vy); ufoDir = 0;
            { std::lock_guard<std::recursive_mutex> lk(eng.mtx); sound->stopFx(ArcadeSound::UFO); }
            fx(ArcadeSound::BOOM, ufoX); burst(ufoX, 52.f, 0xFFFFFF, 30); shake = 1.f; say("SOUCOUPE +500");
        }
    }
    for (Shot& s : shots) { s.y -= 900.f * dt; if (hitBrick(s.x, s.y, 3.f)) s.y = -99.f; }
    shots.erase(std::remove_if(shots.begin(), shots.end(), [](const Shot& s) { return s.y < 0.f; }), shots.end());
}

void Arcade::update(float dt, bool hold) {
    dt = std::min(dt, 0.05f);
    t += dt;
    {
        bool run = !paused && !hold;
        std::lock_guard<std::recursive_mutex> lk(eng.mtx);
        sound->setRunning(run);
    }
    if (paused || hold) return;
    msgT = std::max(0.f, msgT - dt);
    for (float* f : {&wide, &laser, &slow, &shotWait, &joss}) *f = std::max(0.f, *f - dt);
    shake *= std::exp(-dt * 6.f);
    for (Star& s : stars) { s.y += (30.f + 150.f * s.z) * dt; if (s.y > FH) { s.y = 0.f; s.x = rnd() * FW; } }
    for (auto& row : bricks) for (Brick& b : row) b.flash *= std::exp(-dt * 9.f);
    for (Spark& s : sparks) { s.x += s.vx * dt; s.y += s.vy * dt; s.vy += 500.f * dt; s.life -= dt; }
    sparks.erase(std::remove_if(sparks.begin(), sparks.end(), [](const Spark& s) { return s.life <= 0.f; }), sparks.end());
    tx += 800.f * holdDir * dt;   // − / + tenus
    tx = std::clamp(tx, half(), FW - half());
    px += (tx - px) * (1.f - std::exp(-dt * 28.f));
    if (state == OVER) return;

    for (bool h : padHeld) if (h) { fire(); break; }
    if (state == PLAY) {
        if (ufoDir) { ufoX += ufoDir * 250.f * dt; if (ufoX < -60.f || ufoX > FW + 60.f) ufoDir = 0; }
        else if ((ufoWait -= dt) <= 0.f) {
            ufoWait = 16.f + 14.f * rnd(); ufoDir = rnd() < 0.5f ? 1 : -1; ufoX = ufoDir > 0 ? -55.f : FW + 55.f;
            fx(ArcadeSound::UFO, 480.f, 0.9f);
        }
    }
    if (state == PLAY && laser <= 0.f && (dry += dt) > 12.f) { dry = 0.f; bonus.push_back({80.f + rnd() * (FW - 160.f), 60.f, 2}); }   // rien de cassé depuis longtemps : un coup de main
    int n = std::max(1, (int)std::ceil(speed() * dt / 5.f));   // petits pas : la balle ne traverse rien
    for (int i = 0; i < n; i++) step(dt / n);

    for (size_t i = 0; i < bonus.size();) {
        Bonus& b = bonus[i];
        b.y += 210.f * dt;
        bool got = b.y > PY - 14.f && b.y < PY + PH + 14.f && std::fabs(b.x - px) < half() + 30.f;
        if (got) {
            fx(ArcadeSound::BONUS, b.x);
            score += 50;
            if (b.kind == 0) wide = 18.f;
            else if (b.kind == 1) {
                size_t m = balls.size();
                for (size_t k = 0; k < m && balls.size() < 9; k++) {
                    if (balls[k].stuck) continue;
                    Ball a = balls[k], c = a;
                    a.vx += speed() * 0.45f; c.vx -= speed() * 0.45f;
                    balls.push_back(a); balls.push_back(c);
                }
            } else if (b.kind == 2) laser = 12.f;
            else if (b.kind == 3) lives = std::min(6, lives + 1);
            else slow = 12.f;
        }
        if (got || b.y > FH) { bonus[i] = bonus.back(); bonus.pop_back(); } else i++;
    }
    balls.erase(std::remove_if(balls.begin(), balls.end(), [](const Ball& b) { return b.y > FH + 20.f; }), balls.end());
    best = std::max(best, score);
    int left = 0;
    for (auto& row : bricks) for (Brick& b : row) left += b.hp > 0;
    if (!left) {
        score += 200 * level; best = std::max(best, score);
        level++;
        loadLevel(); tune();
        fx(ArcadeSound::LEVEL, 480.f, 0.5f); talk(ArcadeSound::BRAVO);
    } else if (balls.empty()) {
        shake = 1.f;
        if (--lives > 0) { fx(ArcadeSound::LOSE, 480.f, 0.6f); talk(ArcadeSound::LOST); wide = laser = slow = joss = 0.f; bonus.clear(); newBall(); }
        else { state = OVER; fx(ArcadeSound::OVER, 480.f, 0.6f); talk(ArcadeSound::BACK); msgT = 1.2f; msg = ""; ufoDir = 0; }
    }
}

uint32_t Arcade::padColor(int p) const {
    // Les pads battent la mesure ; la rangée du haut suit la ligne de basse.
    if (padHeld[p]) return 0xFFFFFF;
    float b = paused ? 0.f : sound->beat.load();
    uint32_t c = joss > 0.f ? STRIPES[(p % 4 + p / 4 + (int)(t * 8.f)) % 5] : LOGO[(p % 4 + p / 4 + (int)(t * 1.5f)) % 3];
    if (!paused && sound->step / 4 == p % 4 && p / 4 == 3 - sound->step % 4) return JYELLOW;
    return scaleColor(c, 0.10f + 0.45f * b);
}

// ---------------------------------------------------------------- dessin

void Arcade::draw(Canvas& cv) {
    const float bt = paused ? 0.f : sound->beat.load();
    cv.clear(NIGHT);
    int sx = (int)(std::sin(t * 90.f) * shake * 9.f);
    // Le logo en ombre au fond, qui bat avec la musique ; en mode JOSS, les bandes de couleur défilent derrière.
    if (joss > 0.f) for (int i = 0; i < 10; i++) cv.fill(0, (int)(i * 80 + std::fmod(t * 160.f, 400.f)) % 800, (int)FW, 40, scaleColor(STRIPES[i % 5], 0.13f + 0.12f * bt));
    float glow = 0.10f + 0.10f * bt;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 2; j++) cv.fill(340 + i * 96, 352 + j * 204, 84, 84, scaleColor(LOGO[i], glow));
    cv.textCentered({330, 452, 300, 88}, "JOSS", 11, scaleColor(0xFFFFFF, glow));
    for (const Star& s : stars) {
        int z = s.z > 0.75f ? 3 : 2;
        cv.fill((int)s.x, (int)s.y, z, z + (int)(s.z * 5.f), scaleColor(0xFFFFFF, 0.15f + 0.6f * s.z));
    }
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            const Brick& b = bricks[r][c];
            int x = (int)(c * BW) + 2 + sx, y = (int)(BY + r * BH) + 2, w = (int)BW - 4, h = (int)BH - 4;
            if (b.hp <= 0) { if (b.flash > 0.08f) cv.frame(x, y, w, h, scaleColor(b.col, b.flash), 2); continue; }
            if (b.letter >= 0) {                                       // brique magique : noire, bord qui défile
                uint32_t g = LOGO[((int)(t * 5.f) + b.letter) % 3];
                cv.fill(x, y, w, h, 0x101010); cv.frame(x, y, w, h, g, 4);
                cv.textCentered({x, y + 1, w, h}, JOSS[b.letter], 3, 0xFFFFFF);
                continue;
            }
            uint32_t col = mix(scaleColor(b.col, 0.72f + 0.2f * bt), 0xFFFFFF, b.flash * 0.8f);
            cv.fill(x, y, w, h, col);
            cv.fill(x, y, w, 4, mix(col, 0xFFFFFF, 0.45f)); cv.fill(x, y + h - 4, w, 4, scaleColor(col, 0.5f));
            if (b.hp > 1) cv.frame(x + 3, y + 3, w - 6, h - 6, 0xFFFFFF, 3);
        }
    if (ufoDir) {
        int x = (int)ufoX;
        cv.disc(x, 46, 15, 0x4AA3DF); cv.fill(x - 26, 46, 52, 8, 0xC8C8C8); cv.fill(x - 44, 54, 88, 9, 0x8A8A8A);
        for (int i = -1; i < 2; i++) cv.fill(x + i * 28 - 4, 56, 8, 5, LOGO[((int)(t * 9.f) + i + 1) % 3]);
    }
    for (const Spark& s : sparks) if (s.x >= 0 && s.x < FW - 4) cv.fill((int)s.x, (int)s.y, 4, 4, scaleColor(s.col, std::min(1.f, s.life * 2.f)));
    for (const Shot& s : shots) cv.fill((int)s.x - 2, (int)s.y - 12, 4, 20, 0xE04848);
    for (const Bonus& b : bonus) {
        Box r{(int)b.x - 40, (int)b.y - 13, 80, 26};
        cv.fill(r, BONUS_COL[b.kind]); cv.frame(r, 0xFFFFFF, 2);
        cv.textCentered(r, BONUS_NAME[b.kind], 2, 0x111111);
    }
    int hw = (int)half(), x = (int)px + sx;
    for (int i = 0; i < 3; i++) {   // la raquette : les trois couleurs du logo
        int a = x - hw + hw * 2 * i / 3, e = x - hw + hw * 2 * (i + 1) / 3;
        cv.fill(a, (int)PY, e - a, (int)PH, LOGO[i]); cv.fill(a, (int)PY, e - a, 4, mix(LOGO[i], 0xFFFFFF, 0.5f));
    }
    if (laser > 0.f) { cv.fill(x - hw + 9, (int)PY - 10, 6, 10, 0xE04848); cv.fill(x + hw - 15, (int)PY - 10, 6, 10, 0xE04848); }
    for (const Ball& b : balls) { cv.disc((int)b.x + sx, (int)b.y, (int)R + 3, scaleColor(JYELLOW, 0.4f)); cv.disc((int)b.x + sx, (int)b.y, (int)R, 0xFFFFFF); }

    // Messages au milieu
    auto big = [&](const std::string& a, const std::string& b, uint32_t c) {
        cv.textCentered({0, 400, (int)FW, 60}, a, 7, c);
        if (!b.empty()) cv.textCentered({0, 474, (int)FW, 40}, b, 3, TEXT);
    };
    if (paused) big("PAUSE", "Touche l'écran ou un pad pour reprendre", TEXT);
    else if (state == OVER) big("PARTIE FINIE", score >= best && score > 0 ? "Record battu ! Touche l'écran ou un pad pour rejouer" : "Touche l'écran ou un pad pour rejouer", JORANGE);
    else if (msgT > 0.f) big(msg, joss > 12.f ? "Points doublés, lasers et trois balles" : "", joss > 12.f ? STRIPES[(int)(t * 12.f) % 5] : JYELLOW);
    if (state == READY && !paused) cv.textCentered({0, 560, (int)FW, 40}, "Un pad pour lancer la balle", 3, TEXT);

    // Tableau de bord
    const int X = 980;
    cv.fill((int)FW, 0, 1280 - (int)FW, (int)FH, 0x1C1C1C); cv.fill((int)FW, 0, 3, (int)FH, mix(0x3A3A3A, JYELLOW, bt * 0.8f));
    for (int i = 0; i < 3; i++) cv.fill(X + 190 + i * 30, 22, 25, 25, LOGO[i]);   // les carrés du logo
    cv.text(X, 18, "JOSS", 5, 0xFFFFFF); cv.text(X, 62, "KANOÏD", 5, 0xFFFFFF);
    for (int i = 0; i < 5; i++) cv.fill(X, 104 + i * 2, 280, 2, STRIPES[i]);
    cv.text(X, 124, "Score", 2, DIM); cv.text(X, 146, std::to_string(score), 5, TEXT);
    cv.text(X, 196, "Record " + std::to_string(best), 2, DIM);
    cv.text(X, 230, "Niveau " + std::to_string(level), 3, TEXT);
    for (int i = 0; i < lives; i++) cv.fill(X + i * 46, 268, 36, 10, JGREEN);
    for (int i = 0; i < 4; i++) {   // les lettres magiques attrapées
        Box l{X + 150 + i * 33, 222, 30, 34};
        bool on = letters[i] || joss > 0.f;
        cv.fill(l, on ? LOGO[i % 3] : 0x101010); cv.frame(l, on ? LOGO[i % 3] : 0x3A3A3A, 2);
        cv.textCentered(l, JOSS[i], 3, on ? 0x111111 : 0x5A5A5A);
    }
    // La ligne de basse, pas par pas
    char tb[32]; std::snprintf(tb, sizeof tb, "%s · %d BPM", sound->hard ? "Hardcore" : "Lo-fi", (int)std::lround(sound->bpm.load()));
    cv.text(X, 300, tb, 2, DIM);
    cv.fill(X, 322, 280, 96, 0x0C0C0C);
    for (int i = 0; i < 16; i++) {
        ArcadeSound::Step s = sound->line[i];
        int bx = X + 4 + i * 17;
        if (!paused && sound->step == i) cv.fill(bx - 1, 322, 17, 96, 0x3A3A3A);
        if (!s.on) continue;
        int y = 408 - std::clamp((s.pitch - 24) * 23 / 10, 0, 76);
        cv.fill(bx, y, 17 * s.len - (s.slide ? 0 : 6), 8, s.accent ? JORANGE : JGREEN);
    }
    cv.text(X, 432, "Potards (Q-Link)", 2, DIM);
    static const char* const KN[4] = {"Raquette", "Filtre", "Réso.", "Déclin"};
    float kv[4] = {(px - half()) / (FW - 2 * half()), sound->cutoff / 0.8f, sound->reso / 0.95f, sound->decay / 0.8f};
    for (int k = 0; k < 4; k++) {
        cv.text(X, 456 + k * 24, KN[k], 2, TEXT);
        cv.fill(X + 116, 458 + k * 24, 164, 10, 0x303030); cv.fill(X + 116, 458 + k * 24, (int)(164 * std::clamp(kv[k], 0.f, 1.f)), 10, LOGO[k % 3]);
    }
    auto btn = [&](const Box& b, const std::string& s, uint32_t c) { cv.fill(b, 0x2C2C2C); cv.frame(b, c, 2); cv.textCentered(b, s, 3, TEXT); };
    btn(B_PAUSE, paused ? "Reprendre" : "Pause", JGREEN);
    btn(B_TUNE, "Autre musique", JYELLOW);
    btn(B_QUIT, "Quitter", JORANGE);
}

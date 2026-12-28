#include "engine.h"
#include <algorithm>
#include <cmath>

Engine::Engine() {
    makeDemoSong(song);
    setSampleRate(48000.f);
}

void Engine::setSampleRate(float s) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    sr = s;
    master.setSampleRate(s);
    song.drumBus.setSampleRate(s);
    for (auto& t : song.tracks) if (t.inst) t.inst->setSampleRate(s);
    if (setKit) setKit->setSampleRate(s);
    bufL.assign(4096, 0.f); bufR.assign(4096, 0.f);
}

void Engine::play() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    if (playing_) return;
    paused_ = false;
    tick_ = 0; tickFrac = 0.0;
    for (auto& t : ts) {
        t.start = 0;
        int q = t.queued;
        if (q >= 0) t.playing = q;
        else if (q == STOP) t.playing = -1;
        t.queued = NONE;
        t.active.clear();
    }
    if (chainQ_ >= 0) { chain_ = chainQ_.load(); chainQ_ = -1; }
    chainStart_ = 0;
    playing_ = true;
}

void Engine::pause() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    if (!playing_) return;
    playing_ = false;
    paused_ = true;   // la position, les clips, le mode morceau et la piste audio sont gardés
    for (int i = 0; i < NTRACKS; i++) { trigAllOff(i); ts[i].active.clear(); }
}

void Engine::resume() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    if (playing_) return;
    if (!paused_) { play(); return; }
    paused_ = false;
    playing_ = true;
}

void Engine::stop() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    paused_ = false;
    songMode_ = false;
    back.clear();
    if (!playing_) {
        for (auto& t : ts) { t.playing = -1; t.queued = NONE; }
        chain_ = -1;
    }
    chainQ_ = -1;
    playing_ = false;
    for (int i = 0; i < NTRACKS; i++) {
        trigAllOff(i);
        ts[i].active.clear();
        ts[i].queued = NONE;
    }
}

void Engine::launchClip(int track, int scene) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    songMode_ = false;   // lancer un clip à la main reprend la main sur l'arrangement
    cancelChain();       // … et sur l'enchaînement des scènes
    if (!song.tracks[track].clips[scene].exists) { stopClip(track); return; }
    if (playing_) ts[track].queued = scene;
    else { ts[track].playing = scene; ts[track].queued = NONE; }
}

void Engine::stopClip(int track) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    songMode_ = false;
    cancelChain();
    if (playing_) ts[track].queued = STOP;
    else { ts[track].playing = -1; ts[track].queued = NONE; }
}

void Engine::launchScene(int scene) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    int was = playing_ ? chain_.load() : -1;
    for (int t = 0; t < NTRACKS; t++) launchClip(t, scene);
    if (playing_) { chain_ = was; chainQ_ = scene; }   // la scène en cours continue jusqu'à la mesure suivante
    else { chain_ = scene; chainStart_ = 0; }
}

int Engine::chainLoop() const {
    int sc = chain_;
    if (sc < 0 || !playing_) return 0;
    int64_t len = std::max(1, song.sceneLength(sc)), p = currentTick() - chainStart_;
    return p < 0 ? 1 : (int)(p / len) + 1;
}

void Engine::toScene(int sc, int64_t t) {
    for (int i = 0; i < NTRACKS; i++) {
        int want = song.tracks[i].clips[sc].exists ? sc : -1;
        if (ts[i].playing != want || want < 0) {
            if (song.tracks[i].type == T_BASS && ts[i].slide && ts[i].playing >= 0 && want >= 0) {
                // Slide en attente : la basse n'est pas coupée, elle glisse vers la première note de la scène.
                // Si la scène commence par un silence, la note s'arrête ici.
                bool first = false;
                for (const Note& n : song.tracks[i].clips[want].notes) first = first || n.tick == 0;
                if (!first) for (Active& a : ts[i].active) a.off = std::min(a.off, t);
            } else { trigAllOff(i); ts[i].active.clear(); }
        }
        ts[i].playing = want; ts[i].start = t; ts[i].queued = NONE;
    }
}

// Session : la scène lancée a été jouée le nombre de fois voulu → la suivante, ou Stop.
void Engine::chainStep(int64_t t) {
    int sc = chain_;
    if (songMode_ || sc < 0 || chainQ_ >= 0 || holdChain || sc >= song.scenes) return;
    int n = song.sceneRepeat[sc];
    int64_t len = song.sceneLength(sc), p = t - chainStart_;
    if (n <= 0 || len <= 0 || p <= 0 || p % len != 0 || p / len < n) return;
    int f = song.followOf(sc);
    if (f < 0) {
        playing_ = false; chain_ = -1; chainStopped = true;
        for (int i = 0; i < NTRACKS; i++) { trigAllOff(i); ts[i].active.clear(); ts[i].playing = -1; ts[i].queued = NONE; }
        return;
    }
    toScene(f, t);
    chain_ = f; chainStart_ = t;
}

int64_t Engine::entryStart(const Song& s, int entry) {
    int64_t t = 0;
    for (int e = 0; e < entry && e < (int)s.arrangement.size(); e++) t += s.sceneLength(s.arrangement[e]);
    return t;
}

void Engine::playSong(int from) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    if (playing_) stop();
    if (song.arrangement.empty()) return;
    cancelChain();
    from = std::max(0, std::min(from, (int)song.arrangement.size() - 1));
    for (int i = 0; i < NTRACKS; i++) { ts[i].playing = -1; ts[i].queued = NONE; }
    songMode_ = true;
    songEntry_ = from - 1;
    songNext = 0;
    songOffset = entryStart(song, from);
    songFinished = false;
    back.clear();
    play();
}

int64_t Engine::songTick() const {
    if (!songMode_ || !playing_) return -1;
    return songOffset + currentTick();
}

// Mode morceau : au bout du bloc en cours, passe au suivant (ou s'arrête à la fin).
void Engine::songStep(int64_t t) {
    if (!songMode_ || t != songNext) return;
    int e = songEntry_ + 1;
    if (e >= (int)song.arrangement.size()) {
        playing_ = false; songMode_ = false; songEntry_ = -1; back.clear();
        for (int i = 0; i < NTRACKS; i++) { trigAllOff(i); ts[i].active.clear(); ts[i].playing = -1; ts[i].queued = NONE; }
        songFinished = true;
        return;
    }
    int sc = song.arrangement[e];
    toScene(sc, t);
    songEntry_ = e;
    entryTick0 = t;
    songNext = t + song.sceneLength(sc);
}

void Engine::stopAll() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    for (int t = 0; t < NTRACKS; t++) stopClip(t);
}

int Engine::clipPos(int track) const {
    int sc = ts[track].playing;
    if (!playing_ || sc < 0) return -1;
    int len = song.tracks[track].clips[sc].len;
    if (len <= 0) return -1;
    int64_t p = currentTick() - ts[track].start;
    if (p < 0) return -1;
    return (int)(p % len);
}

void Engine::liveNoteOn(int track, int pitch, int vel) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    trigOn(track, pitch, vel / 127.f, false, false);
}

void Engine::liveNoteOff(int track, int pitch) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    trigOff(track, pitch);
}

void Engine::liveGlide(int track, int pitch) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    trigOn(track, pitch, 0.8f, false, false, true);
}

void Engine::liveAllOff(int track) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    trigAllOff(track);
}

// ---------------------------------------------------------------- sortie MIDI

int Engine::kitNote(bool perc, int sound) {
    static const int DRUMS[16] = {36, 38, 42, 46, 39, 37, 41, 45, 48, 49, 51, 56, 75, 35, 40, 54};
    static const int PERC[16] = {60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 58, 84, 81};
    if (sound >= 16) return std::min(127, 36 + sound);   // banques B à D : notes à la suite
    return (perc ? PERC : DRUMS)[sound & 15];
}

void Engine::setRoute(int track, int port, int channel, bool internal) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    if (outPort[track] >= 0 && (outPort[track] != port || outChannel[track] != channel))
        pushOut(track, 0xB0, 123, 0);   // l'ancienne sortie : tout couper
    outPort[track] = port;
    outChannel[track] = channel & 15;
    if (internalOn[track] && !internal) song.tracks[track].inst->allOff();
    internalOn[track] = internal;
}

// Écrit par le fil audio ou l'interface, toujours sous mtx : un seul écrivain à la fois.
void Engine::pushOut(int track, uint8_t status, uint8_t d1, uint8_t d2, uint16_t delayMs) {
    int port = outPort[track];
    if (port < 0) return;
    int h = ringHead.load(std::memory_order_relaxed), next = (h + 1) % RING;
    if (next == ringTail.load(std::memory_order_acquire)) return;   // plein : on perd l'événement
    MidiOut& e = ring[h];
    e.port = (int16_t)port;
    e.b[0] = (uint8_t)(status | (outChannel[track] & 15)); e.b[1] = d1 & 127; e.b[2] = d2 & 127;
    e.len = (status == 0xC0 || status == 0xD0) ? 2 : 3;
    e.delayMs = delayMs;
    ringHead.store(next, std::memory_order_release);
}

bool Engine::popMidiOut(MidiOut& e) {
    int t = ringTail.load(std::memory_order_relaxed);
    if (t == ringHead.load(std::memory_order_acquire)) return false;
    e = ring[t];
    ringTail.store((t + 1) % RING, std::memory_order_release);
    return true;
}

void Engine::trigOn(int track, int pitch, float vel, bool accent, bool slide, bool glide) {
    Track& tr = song.tracks[track];
    if (internalOn[track]) {
        if (glide) {
            if (auto* b = dynamic_cast<AcidBass*>(tr.inst.get())) b->glideTo(pitch);
            else tr.inst->noteOn(pitch, vel, accent, slide);
        } else tr.inst->noteOn(pitch, vel, accent, slide);
    }
    if (outPort[track] < 0) return;
    float v = vel * (accent ? 1.3f : 1.f);
    int note = pitch;
    if (tr.isKit()) {
        note = kitNote(tr.type == T_PERC, pitch);
        if (auto* dk = dynamic_cast<DrumKit*>(tr.inst.get())) if (pitch >= 0 && pitch < DrumKit::PADS) v *= std::pow(10.f, dk->levelDb[pitch] / 20.f);
        // Son interne coupé : les pads s'allument quand même.
        if (!internalOn[track]) if (auto* dk = dynamic_cast<DrumKit*>(tr.inst.get())) if (pitch >= 0 && pitch < DrumKit::PADS) dk->flash[pitch] = 1.f;
    }
    int mv = std::max(1, std::min(127, (int)std::lround(v * 127.f)));
    int prev = lastOutNote[track];
    if (tr.type == T_BASS && prev == note) pushOut(track, 0x80, (uint8_t)prev, 0);   // même note : on la relance
    pushOut(track, 0x90, (uint8_t)note, (uint8_t)mv);
    if (tr.isKit()) { pushOut(track, 0x80, (uint8_t)note, 0, 30); return; }   // une frappe : relâchée 30 ms après
    if (tr.type == T_BASS) {
        if (prev >= 0 && prev != note) pushOut(track, 0x80, (uint8_t)prev, 0);   // monophonique, liée : la nouvelle d'abord
        lastOutNote[track] = note;
    }
}

void Engine::trigOff(int track, int pitch) {
    Track& tr = song.tracks[track];
    if (internalOn[track]) tr.inst->noteOff(pitch);
    if (outPort[track] < 0 || tr.isKit()) return;
    if (tr.type == T_BASS) {
        if (lastOutNote[track] != pitch) return;   // déjà remplacée par une note liée
        lastOutNote[track] = -1;
    }
    pushOut(track, 0x80, (uint8_t)pitch, 0);
}

void Engine::trigAllOff(int track) {
    song.tracks[track].inst->allOff();
    if (outPort[track] >= 0) { pushOut(track, 0xB0, 123, 0); lastOutNote[track] = -1; }
}

void Engine::processTick(int64_t t) {
    songStep(t);
    if (playing_) chainStep(t);
    if (!playing_) return;
    if (songMode_ && !song.audio.empty()) startBacking(songOffset + t);
    const int bar = song.barTicks(), beat = song.beatTicks();
    if (t % bar == 0) {
        if (chainQ_ >= 0) { chain_ = chainQ_.load(); chainQ_ = -1; chainStart_ = t; }
        for (int i = 0; i < NTRACKS; i++) {
            int q = ts[i].queued;
            if (q == NONE) continue;
            if (q == STOP) {
                ts[i].playing = -1;
                trigAllOff(i);
                ts[i].active.clear();
            } else {
                ts[i].playing = q;
                ts[i].start = t;
            }
            ts[i].queued = NONE;
        }
    }
    if (metronome && t % beat == 0) {
        metroEnv = 1.f;
        // 1er temps aigu ; en 6/8, 9/8, 12/8 chaque noire pointée un peu marquée.
        int64_t inBar = t % bar;
        bool group = song.groupSteps() == 6 && inBar % (6 * STEP) == 0;
        metroFreq = inBar == 0 ? 2000.f : group ? 1650.f : 1400.f;
        metroPhase = 0.f;
    }
    for (int i = 0; i < NTRACKS; i++) {
        Track& tr = song.tracks[i];
        TrackState& st = ts[i];
        // Fins de notes
        for (size_t k = 0; k < st.active.size();) {
            if (st.active[k].off <= t) {
                trigOff(i, st.active[k].pitch);
                st.active[k] = st.active.back();
                st.active.pop_back();
            } else k++;
        }
        int sc = st.playing;
        if (sc < 0) continue;
        Clip& c = tr.clips[sc];
        if (!c.exists || c.len <= 0) { st.playing = -1; continue; }
        int pos = (int)((t - st.start) % c.len);
        for (Note& n : c.notes) {
            if (n.tick != pos) continue;
            if (n.skipOnce) { n.skipOnce = false; continue; }
            if (tr.type == T_BASS) {
                bool later = false;                    // deux notes au même départ : une seule est jouée (la dernière posée)
                for (const Note* o = &n + 1; o < c.notes.data() + c.notes.size(); o++) later |= o->tick == pos && !o->skipOnce;
                if (later) continue;
                st.active.clear();                     // monophonique : la nouvelle note remplace
            }
            const int pitch = c.heard(n);   // avec la transposition du clip
            trigOn(i, pitch, n.vel / 127.f, n.accent, n.slide);
            st.slide = n.slide;
            if (tr.isKit()) continue;
            int len = n.len;
            if (tr.type == T_BASS && n.slide) {
                // Slide : tenue jusqu'à la note suivante si moins d'un pas les sépare ; sinon le silence est
                // gardé et la suivante attaque depuis cette hauteur-ci (AcidBass::noteOn).
                int gap = bassGap(c, n), rest = c.len - pos, near = len + std::max(STEP, c.grid);
                if (gap && gap < near) len = gap + 1;
                else if ((!gap || gap >= rest) && rest < near) len = std::max(len, rest + 1);   // dernière du clip : jusqu'au bout, la scène suivante peut commencer là
            }
            st.active.push_back({pitch, t + len});
        }
    }
}

void Engine::preview(SamplePtr s, size_t start, size_t end) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    prevSample = std::move(s);
    if (!prevSample) { prevActive = false; return; }
    prevEnd = std::min(end, prevSample->frames());
    prevPos = (double)std::min(start, prevEnd);
    prevActive = prevPos < prevEnd;
}

void Engine::stopPreview() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    prevActive = false;
    prevSample.reset();
}

const char* Engine::outName(int o) {
    static const char* N[OUT_COUNT] = {"Master", "3-4", "5-6", "3", "4", "5", "6"};
    return o >= 0 && o < OUT_COUNT ? N[o] : "Master";
}

void Engine::renderChunk(float* lr, int n, float* aux) {
    if ((int)bufL.size() < n) { bufL.assign(n, 0.f); bufR.assign(n, 0.f); }
    for (int i = 0; i < NTRACKS; i++) {
        Track& tr = song.tracks[i];
        std::fill(bufL.begin(), bufL.begin() + n, 0.f);
        std::fill(bufR.begin(), bufR.begin() + n, 0.f);
        tr.inst->renderStereo(bufL.data(), bufR.data(), n);
        if (tr.type == T_DRUMS) song.drumBus.process(bufL.data(), bufR.data(), n, 1);
        float g = tr.mute ? 0.f : tr.volume * tr.volume;
        float pk = level[i];
        int o = aux ? trackOut[i].load() : OUT_MASTER;
        for (int s = 0; s < n; s++) {
            float l = bufL[s] * g, r = bufR[s] * g;
            float* a4 = aux + 4 * s;
            switch (o) {
                case OUT_34: a4[0] += l; a4[1] += r; break;
                case OUT_56: a4[2] += l; a4[3] += r; break;
                case OUT_3: case OUT_4: case OUT_5: case OUT_6: a4[o - OUT_3] += 0.5f * (l + r); break;
                default: lr[2 * s] += l; lr[2 * s + 1] += r;
            }
            float a = std::fmax(std::fabs(l), std::fabs(r)); if (a > pk) pk = a;
        }
        level[i] = pk;
    }
    if (songMode_ && playing_ && !back.empty()) mixBacking(lr, aux, n);
    if (setKit) {
        std::fill(bufL.begin(), bufL.begin() + n, 0.f);
        std::fill(bufR.begin(), bufR.begin() + n, 0.f);
        setKit->renderStereo(bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; i++) { lr[2 * i] += bufL[i]; lr[2 * i + 1] += bufR[i]; }
    }
    if (prevActive && prevSample) {
        const Sample& s = *prevSample;
        double pos = prevPos, step = s.sr / sr;
        for (int i = 0; i < n; i++) {
            size_t a = (size_t)pos;
            if (a + 1 >= prevEnd) { prevActive = false; break; }
            float t = (float)(pos - a);
            lr[2 * i] += (s.L[a] + (s.L[a + 1] - s.L[a]) * t) * 0.8f;
            lr[2 * i + 1] += (s.R[a] + (s.R[a + 1] - s.R[a]) * t) * 0.8f;
            pos += step;
        }
        prevPos = pos;
    }
    if (metroEnv > 0.0005f) {
        float k = dsp::decayCoef(0.015f, sr);
        for (int s = 0; s < n; s++) {
            float v = std::sin(dsp::TWO_PI * metroPhase) * metroEnv * 0.25f;
            metroPhase += metroFreq / sr; if (metroPhase >= 1.f) metroPhase -= 1.f;
            metroEnv *= k;
            lr[2 * s] += v; lr[2 * s + 1] += v;
        }
    }
}

void Engine::render(float* lr, int frames, float* aux) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    for (int i = 0; i < frames * 2; i++) lr[i] = 0.f;
    if (aux) for (int i = 0; i < frames * 4; i++) aux[i] = 0.f;
    int done = 0;
    while (done < frames) {
        int chunk = frames - done;
        if (playing_) {
            if (tickFrac <= 0.0) {
                processTick(tick_);
                tick_ = tick_ + 1;
                tickFrac += sr * 60.0 / (song.bpm * PPQ);
            }
            int untilTick = (int)std::ceil(tickFrac);
            if (untilTick < 1) untilTick = 1;
            if (chunk > untilTick) chunk = untilTick;
            tickFrac -= chunk;
        }
        renderChunk(lr + done * 2, chunk, aux ? aux + done * 4 : nullptr);
        done += chunk;
    }
    master.process(lr, frames);
    if (extra) extra->render(lr, frames, sr);
    recorder.mixMonitor(lr, frames, sr);
    // Limiteur doux sur la sortie générale.
    for (int i = 0; i < frames * 2; i++) lr[i] = dsp::softclip(lr[i] * 0.9f);
    if (aux) for (int i = 0; i < frames * 4; i++) aux[i] = dsp::softclip(aux[i] * 0.9f);
}

// Piste audio : un son démarre quand le morceau atteint son pas ; un départ en cours de morceau
// le reprend au bon endroit (comme sur le téléphone).
void Engine::startBacking(int64_t songT) {
    if (back.size() != song.audio.size()) back.assign(song.audio.size(), BackVoice());
    for (size_t i = 0; i < back.size(); i++) {
        BackVoice& v = back[i];
        const Song::AudioClip& c = song.audio[i];
        if (v.on || v.done || !c.s || c.s->frames() < 2) continue;
        int64_t s0 = (int64_t)c.step * STEP;
        if (songT < s0) continue;
        double pos = (double)(songT - s0) * 60.0 / (song.bpm * PPQ) * c.s->sr;
        if (pos >= c.s->frames() - 1) { v.done = true; continue; }
        v.on = true; v.pos = pos;
    }
}

void Engine::mixBacking(float* lr, float* aux, int n) {
    int o = aux ? audioOut.load() : OUT_MASTER;
    for (size_t i = 0; i < back.size() && i < song.audio.size(); i++) {
        BackVoice& v = back[i];
        const Song::AudioClip& c = song.audio[i];
        if (!v.on || !c.s) continue;
        const Sample& s = *c.s;
        float g = song.audioMute ? 0.f : std::pow(10.f, (c.gainDb + song.audioDb) / 20.f);
        double step = s.sr / sr;
        size_t len = s.frames();
        for (int k = 0; k < n; k++) {
            size_t a = (size_t)v.pos;
            if (a + 1 >= len) { v.on = false; v.done = true; break; }
            float t = (float)(v.pos - a);
            float l = (s.L[a] + (s.L[a + 1] - s.L[a]) * t) * g, r = (s.R[a] + (s.R[a + 1] - s.R[a]) * t) * g;
            float* a4 = aux ? aux + 4 * k : nullptr;
            switch (o) {
                case OUT_34: a4[0] += l; a4[1] += r; break;
                case OUT_56: a4[2] += l; a4[3] += r; break;
                case OUT_3: case OUT_4: case OUT_5: case OUT_6: a4[o - OUT_3] += 0.5f * (l + r); break;
                default: lr[2 * k] += l; lr[2 * k + 1] += r;
            }
            v.pos += step;
        }
    }
}

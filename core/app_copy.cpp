// MPCSeq — bouton COPY (SHIFT : DELETE) et menu des mesures du séquenceur.
//  - COPY copie ce qui est choisi : le clip en Session, le bloc en Arrangement, la mesure affichée dans le
//    séquenceur. Le toucher suivant (une case, un endroit de l'Arrangement, un onglet de mesure) le colle.
//    COPY de nouveau : abandon.
//  - SHIFT + COPY supprime ce qui est choisi (UNDO pour revenir en arrière).
//  - Appui long sur un onglet « Mesure N » : Copier, Coller, Effacer, Dupliquer (comme dans JossLink).
#include "app.h"
#include <algorithm>

void App::copyButton() {
    if (shift) { deleteSelected(); return; }
    if (pasteMode != P_NONE) { pasteMode = P_NONE; say("Collage annulé", 1.f); return; }
    if (view == V_SESSION) {
        const Clip& c = track(selTrack).clips[selScene];
        if (!c.exists) { say("Choisis d'abord un clip (toucher une case)"); return; }
        clipboard = c; clipboardType = track(selTrack).type;
        pasteMode = P_CLIP;
        say("Clip « " + c.name + " » copié", 1.2f);
    } else if (view == V_ARR) {
        if (arrSel < 0 || arrSel >= (int)eng.song.arrangement.size()) { say("Choisis d'abord un bloc (toucher)"); return; }
        pasteMode = P_BLOCK;
        say("Bloc " + std::to_string(arrSel + 1) + " copié", 1.2f);
    } else if (view == V_EDIT) {
        copyBar(editPage);
        pasteMode = P_BAR;
    } else { say("COPY : en Session, Arrangement ou séquenceur"); return; }
    pasteView = view;
}

void App::deleteSelected() {
    pasteMode = P_NONE;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    if (view == V_SESSION) {
        Clip& c = track(selTrack).clips[selScene];
        if (!c.exists) { say("Rien à supprimer : choisis un clip"); return; }
        if (eng.playingClip(selTrack) == selScene || eng.queuedClip(selTrack) == selScene) eng.stopClip(selTrack);
        std::string name = c.name;
        c = Clip();
        say("Clip « " + name + " » supprimé · UNDO pour annuler", 2.f);
    } else if (view == V_ARR) {
        auto& a = eng.song.arrangement;
        if (arrSel < 0 || arrSel >= (int)a.size()) { say("Rien à supprimer : choisis un bloc"); return; }
        a.erase(a.begin() + arrSel);
        say("Bloc " + std::to_string(arrSel + 1) + " supprimé · UNDO pour annuler", 2.f);
        arrSel = -1;
        arrFrom = std::min(arrFrom, std::max(0, (int)a.size() - 1));
    } else if (view == V_EDIT) {
        clearBar(editPage);
        say("Mesure " + std::to_string(editPage + 1) + " effacée · UNDO pour annuler", 2.f);
    } else say("DELETE : en Session, Arrangement ou séquenceur");
}

bool App::pasteClipAt(int t, int s) {
    Track& tr = track(t);
    bool ok = clipboardType == tr.type || (tr.isKit() && (clipboardType == T_DRUMS || clipboardType == T_PERC));
    if (!ok) { say("Ce clip ne va pas sur la piste " + tr.name); return false; }
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    bool playing = eng.playingClip(t) == s;
    tr.clips[s] = clipboard;
    tr.clips[s].exists = true;
    if (playing && tr.clips[s].len <= 0) eng.stopClip(t);
    pasteMode = P_NONE;
    say("Collé : " + tr.name + ", scène " + std::to_string(s + 1), 1.2f);
    return true;
}

// Le bloc copié est inséré après le bloc touché (ou à la fin).
void App::pasteBlockAt(int x) {
    auto& a = eng.song.arrangement;
    if (arrSel < 0 || arrSel >= (int)a.size()) { pasteMode = P_NONE; return; }
    int scene = a[arrSel];
    int e = arrEntryAt(x);
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    int at = e < 0 ? (int)a.size() : e + 1;
    a.insert(a.begin() + at, scene);
    arrSel = at;
    pasteMode = P_NONE;
    say("Bloc collé en position " + std::to_string(at + 1), 1.2f);
}

// ---------------------------------------------------------------- mesures du séquenceur

void App::copyBar(int page) {
    const Track& tr = track(selTrack);
    const Clip& c = tr.clips[selScene];
    int bar = eng.song.barTicks(), from = page * bar;
    barClip.clear();
    for (const Note& n : c.notes)
        if (n.tick >= from && n.tick < from + bar) { Note k = n; k.tick -= from; k.pitch = c.heard(n);   // telle qu'on l'entend
            barClip.push_back(k); }
    barClipKit = tr.isKit(); barClipFull = true;
    say("Mesure " + std::to_string(page + 1) + " copiée (" + std::to_string(barClip.size()) + " note" + (barClip.size() > 1 ? "s" : "") + ")", 1.2f);
}

bool App::pasteBar(int page) {
    pasteMode = P_NONE;
    const Track& tr = track(selTrack);
    if (!barClipFull) { say("Rien à coller : copie d'abord une mesure"); return false; }
    if (barClipKit != tr.isKit()) { say(barClipKit ? "Mesure de batterie : à coller sur Drums ou Percus" : "Mesure mélodique : pas sur une batterie"); return false; }
    Clip& c = ensureClip(selTrack, selScene);
    int bar = eng.song.barTicks(), from = page * bar;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    c.notes.erase(std::remove_if(c.notes.begin(), c.notes.end(), [&](const Note& n) { return n.tick >= from && n.tick < from + bar; }), c.notes.end());
    for (Note n : barClip) {
        n.tick += from; n.pitch -= c.transpose; c.notes.push_back(n);
        if (tr.type == T_BASS) bassFit(c, (int)c.notes.size() - 1);
    }
    say("Collé dans la mesure " + std::to_string(page + 1), 1.2f);
    return true;
}

void App::clearBar(int page) {
    Clip& c = track(selTrack).clips[selScene];
    int bar = eng.song.barTicks(), from = page * bar;
    std::lock_guard<std::recursive_mutex> lk(eng.mtx);
    c.notes.erase(std::remove_if(c.notes.begin(), c.notes.end(), [&](const Note& n) { return n.tick >= from && n.tick < from + bar; }), c.notes.end());
}

void App::barMenu(int page) {
    const Clip& c = track(selTrack).clips[selScene];
    int bars = std::max(1, c.len / eng.song.barTicks());
    std::vector<std::string> items = {"Copier", barClipFull ? "Coller" : "Coller (rien de copié)", "Effacer"};
    if (page + 1 < bars) items.push_back("Dupliquer dans la mesure " + std::to_string(page + 2));
    if (bars > 1) items.push_back("Copier sur toutes les mesures");
    askList("Mesure " + std::to_string(page + 1), items, [this, page, bars](int i) {
        switch (i) {
            case 0: copyBar(page); break;
            case 1: pasteBar(page); break;
            case 2: clearBar(page); say("Mesure " + std::to_string(page + 1) + " effacée · UNDO pour annuler", 2.f); break;
            default: {
                bool all = i == 4 || page + 1 >= bars;
                std::vector<Note> keep = barClip; bool keepKit = barClipKit, keepFull = barClipFull;
                copyBar(page);
                if (all) { for (int p = 0; p < bars; p++) if (p != page) pasteBar(p); say("Mesure " + std::to_string(page + 1) + " copiée sur toutes les mesures", 1.5f); }
                else { pasteBar(page + 1); editPage = page + 1; say("Mesure " + std::to_string(page + 1) + " dupliquée", 1.2f); }
                barClip = keep; barClipKit = keepKit; barClipFull = keepFull;   // le presse-papier reste celui de l'utilisateur
            }
        }
    });
}

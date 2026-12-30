// L'application : ce qui s'affiche sur l'écran 1280×800 et la réaction aux pads,
// boutons et au tactile. Indépendante de la plate-forme (simulateur Mac ou MPC).
#pragma once
#include <functional>
#include <vector>
#include "canvas.h"
#include "library.h"
#include "project.h"
#include "drumset.h"
#include "group.h"
#include "engine.h"
#include "catalog.h"
#include "midi.h"

enum class Btn {
    PLAY, STOP, REC, VIEW, METRO, LAUNCH,
    TRACK_PREV, TRACK_NEXT, SCENE_PREV, SCENE_NEXT, OCT_DOWN, OCT_UP,
    MENU, TAP, MINUS, PLUS, MAIN, UNDO, SHIFT, COPY,
    PLAY_START, OVERDUB, NOTE_REPEAT, FULL_LEVEL, LEVELS16, ERASE,
};

class Arcade;

class App {
public:
    static constexpr int W = 1280, H = 800;
    // Bande des 4 potentiomètres (Q-Link) à droite ; le reste des vues tient dans CONTENT_W.
    static constexpr int CONTENT_W = 1130, KNOB_X = 1138;

    // dataDir : dossier des données (samples WAV dans dataDir/Samples, réglages MIDI dans
    // dataDir/midi.cfg). Vide = rien n'est lu ni écrit.
    explicit App(Engine& e, std::string dataDir = "");

    // Entrées
    void touchDown(int x, int y);
    void touchMove(int x, int y);
    void touchUp(int x, int y);
    void padDown(int pad, int vel);   // pad 0 = en bas à gauche, 15 = en haut à droite
    void padUp(int pad);
    void button(Btn b);
    void padBankButton(int bank);           // boutons Pad Bank A à D de la MPC
    // ---- Apprentissage MIDI (app_learn.cpp) : toucher une commande, puis bouger un potentiomètre / taper une touche.
    struct Spot { Box box; MidiMap target; };
    std::vector<Spot> spots;                // commandes qu'on peut attribuer, à l'écran en ce moment
    bool learnMode = false, learnPending = false;
    MidiMap learnTgt;                       // la commande touchée, en attente d'un message MIDI
    void startLearn();
    void learnSpot(const Box& b, int target, int a, int bb, int c, const std::string& label);
    void collectSpots();
    void sessionSpots();
    void topSpots();
    bool touchLearn(int x, int y);
    void drawLearn();
    bool learnMidi(const MidiMsg& m);
    bool applyMaps(const MidiMsg& m);
    void runMap(MidiMap& map, const MidiMsg& m);
    void paramContext(int a, int c, const std::function<void()>& f);   // réglage d'une piste ou d'un bus précis
    std::string paramLabel(int idx);        // « Cutoff · Basse » (piste choisie)
    const MidiMap* mapFor(const MidiMap& target) const;
    void removeMapFor(const MidiMap& target);
    void buttonUp(Btn b);                   // boutons tenus : NOTE REPEAT, ERASE
    // Boutons au-dessus des pads et OVERDUB (app_padmodes.cpp)
    bool overdub = false;                   // éteint (au démarrage) : l'enregistrement remplace ce qui est sous la tête de lecture
    bool repeatHeld = false, repeatLatch = false;
    int repeatRate = 3;                     // index dans REPEAT_RATES (1/16 par défaut)
    int64_t repeatIdx = -1; float repeatT0 = 0.f;
    int fullLevel = 0;                      // 0 : force de frappe, 1 : à fond, 2 : mi-force
    bool levels16 = false; int levelsTrack = -1, levelsPitch = 0;
    bool eraseHeld = false;
    int lastPitch[NTRACKS] = {};            // dernière note jouée (16 LEVELS sur une piste mélodique)
    int sweepPos[NTRACKS];                  // ERASE / OVERDUB éteint : où en était la tête à l'image d'avant
    bool repeatOn() const { return repeatHeld || repeatLatch; }
    void updatePadModes();
    void repeatRateSay();
    void sweep(int t, int from, int to);    // efface sous la tête de lecture (ERASE, remplacement)
    struct RecMark { int tick, pitch; int64_t at; };
    std::vector<RecMark> recTicks[NTRACKS];   // notes tout juste posées : le remplacement ne les efface pas
    void eraseSound(int pitch);
    // COPY : copie ce qui est choisi (clip, bloc, mesure), le toucher suivant le colle. SHIFT + COPY : le supprime.
    enum PasteMode { P_NONE, P_CLIP, P_BLOCK, P_BAR };
    PasteMode pasteMode = P_NONE;
    int pasteView = -1;
    bool copyLit() const { return pasteMode != P_NONE; }
    int currentBank() const { return dsetMode() ? dsSel / DrumKit::BANK : padBank[selTrack]; }

    // MIDI (à appeler depuis le fil de l'interface). Port = index dans la liste donnée à setMidiPorts ;
    // le même index sert aux messages reçus (midiIn) et envoyés (Engine::popMidiOut).
    struct MidiPortInfo { std::string name; bool in = true, out = false; };
    void setMidiPorts(const std::vector<MidiPortInfo>& ports);
    void midiIn(int port, const uint8_t* bytes, int len);

    // Écran de démarrage (passé au premier toucher, pad ou bouton).
    static constexpr float BOOT_SECONDS = 7.f;
    bool booting() const;
    void skipBoot() { if (startChoice) pickStart(false); else bootDone = true; }
    // Démarrage de la MPC : choix entre MPCSeq (par défaut, au bout du compte à rebours) et le logiciel Akai.
    void beginStartChoice(float secs) { startChoice = true; choiceLeft = choiceTotal = secs; }
    bool choosingStart() const { return startChoice; }
    std::function<void(int port, int k, int v)> onKnobCenter;   // place le Q-Link k à la position v (MPC seulement)
    void centerKnobs() { for (int k = 0; k < 4; k++) centerKnob(k); }
    std::function<void()> onAkai;          // passer au logiciel Akai (fourni par la MPC ; vide sur le Mac)
    // Clés et disques USB (fournis par la MPC) : liste (identifiant, nom), ouverture en lecture seule
    // (dossier, vide si impossible), fermeture de tout ce qui a été ouvert.
    std::function<std::vector<std::pair<std::string, std::string>>()> usbList;
    std::function<std::string(const std::string&)> usbOpen;
    std::function<void()> usbClose;
    void startCatalog();                  // analyse des samples en tâche de fond (pas dans les tests)
    std::string akaiDir = "/sdcard";      // carte SD de la MPC : contenus Akai, lus seulement
    std::function<void()> onPowerOff;      // éteindre la MPC (fourni par la MPC ; vide sur le Mac)
    void powerButton();                    // appui court sur le bouton power : « Éteindre la MPC ? »
    void switchToAkai();

    // Boucle
    void update(float dt);
    void render();
    const Canvas& screen() const { return cv; }

    // Retours lumineux
    uint32_t padColor(int pad) const;
    bool buttonLit(Btn b) const;

private:
    Engine& eng;
    Canvas cv;
    enum { V_SESSION = 0, V_ARR = 1, V_SAMPLER = 2, V_MIDI = 3, V_EDIT = 4, V_INST = 5, V_PROJ = 6, V_MENU = 7, V_MASTER = 8, V_OUTS = 9, V_KIT = 10, V_SMP = 11, V_DSET = 12 };
    int view = V_SESSION;      // V_EDIT = séquenceur d'un clip, V_INST = réglages d'un instrument
    int selTrack = 0, selScene = 0;
    bool recording = false;
    float time = 0.f;
    bool bootDone = false;
    bool startChoice = false, poweringOff = false;
    float choiceLeft = 0.f, choiceTotal = 0.f, bootT0 = 0.f;
    void pickStart(bool akai);
    void drawStartChoice();
    void touchStartChoice(int x, int y);
    void drawBoot();
    float padFlash[16] = {};
    float meter[NTRACKS] = {};

    struct Held { bool on = false, rec = false, erase = false; int track = 0, scene = 0, pitch = 0, startPos = 0, vel = 100; int64_t startTick = 0; };
    Held held[16];
    void noteStart(Held& h, int t, int pitch, int vel, bool legato = false);
    void noteEnd(Held& h, bool silence = true);
    bool bassPress(int pitch);                       // basse : touche ou pad enfoncé ; vrai si joué lié
    void bassRelease(Held& h);                       // relâché : on revient en glissant à celui encore tenu
    struct Audition { int track, pitch; float left; };
    std::vector<Audition> auditions;

    enum Drag { D_NONE, D_BPM, D_BPM_HOLD, D_PARAM, D_MARKER, D_EDIT, D_CLIP, D_KNOB, D_ARR, D_SCENES, D_SETLIST, D_MENUVOL };
    Drag drag = D_NONE;
    int dragParam = -1, dragY0 = 0;
    float dragBpm0 = 0.f;
    int bpmDir = 0; float bpmHoldT0 = 0.f, bpmNext = 0.f, bpmLastTap = -10.f;   // − / + tenus ; double toucher sur la valeur
    void bpmStep(float d);
    void updateBpmHold();

    struct ParamRow { int index; Box area, bar; std::vector<Box> buttons; };
    std::vector<ParamRow> layoutParams();
    Box instTab(int g, int n) const;       // onglets des groupes de réglages

    Track& track(int t) { return eng.song.tracks[t]; }
    const Track& track(int t) const { return eng.song.tracks[t]; }
    Clip& ensureClip(int t, int s);
    int padPitch(int t, int pad) const;
    void audition(int t, int pitch, int vel, float seconds);
    float paramValue(int idx) const;
    void setParamValue(int idx, float v);

    void drawTop();

    // ---- Fenêtres par-dessus l'écran (app_dialog.cpp) : clavier, confirmation, liste à choisir.
    struct Dialog {
        enum Kind { NONE, KEYS, CONFIRM, LIST, NUMBER, FOLLOW, CHOICE } kind = NONE;   // NUMBER : pavé numérique
        std::string title, text, yes, no;   // no : texte du bouton qui refuse (« Annuler » par défaut)
        std::vector<std::string> items, subs;   // subs : CHOICE, une explication sous chaque réponse (la dernière refuse)
        int page = 0;
        bool upper = false;
        bool memo = false;                 // KEYS : note de concert (plus longue, avec , + / # ! ?)
        int scene = 0, times = 4, follow = -1;   // FOLLOW : enchaînement d'une scène
        bool loop = true;
        std::function<void(const std::string&)> onText;
        std::function<void()> onYes;
        std::function<void(int)> onPick;
    } dlg;
    void askText(const std::string& title, const std::string& initial, std::function<void(const std::string&)> done);
    void askConfirm(const std::string& text, const std::string& yes, std::function<void()> done);
    void askList(const std::string& title, const std::vector<std::string>& items, std::function<void(int)> done);
    void askNumber(const std::string& title, const std::string& initial, std::function<void(const std::string&)> done);
    void askFollow(int scene);
    void touchFollow(int x, int y);
    void drawFollow();
    void sceneMenu(int s);
    // Enregistrement (app_rec.cpp)
    enum RecState { REC_OFF, REC_READY, REC_WAIT, REC_ON };
    RecState recState() const;
    const char* recWord() const;
    std::string recTarget() const, recDetail() const;
    float recAt[NTRACKS] = {-10.f, -10.f, -10.f, -10.f};   // dernière note enregistrée, par piste
    bool recOnTrack(int t) const;
    void drawRecBar(const Box& b);
    bool touchRecBar(const Box& b, int x, int y);
    void drawRecClip(const Box& r, bool target);
    void drawRecTitle(const Box& b, const std::string& clip);
    bool topBand() const { return slActive || recording || !projectsDir.empty(); }   // Session : un bandeau au-dessus des pistes
    bool lastBand = false;
    int bandTop = -1;   // défilement d'avant le bandeau, repris quand il part
    std::string followLabel(int s) const;
public:
    static uint32_t sceneColor(int s);       // la même en Session, Arrangement et concert
private:
    bool touchDialog(int x, int y);
    void drawDialog();
    void say(const std::string& s, float secs = 2.5f) { toast = s; toastUntil = time + secs; }
public:
    // Clavier de l'ordinateur (simulateur) : texte tapé dans la fenêtre de saisie ; '\b' efface, '\n' valide.
    void typeChar(uint32_t c);
    // tests : lancer une setlist de Setlists/, passer à un morceau
    bool testSetlist(const std::string& name, int idx) { lib::Setlist s; if (!loadSet(s, name)) return false; startSetlist(s, idx); return slActive; }
    bool testSong(int idx) { return loadSetlistSong(idx); }
    bool dialogOpen() const { return dlg.kind != Dialog::NONE; }
    bool textEntryOpen() const { return dlg.kind == Dialog::KEYS || dlg.kind == Dialog::NUMBER; }
private:

    // ---- Arrangement (app_arrange.cpp), comme le mode Song de JossLink : une ligne par scène,
    // le temps en abscisse ; chaque bloc = une scène jouée.
    int arrFrom = 0;                        // bloc de départ de la lecture
    int arrSel = -1;                        // bloc sélectionné
    float arrScroll = 0.f;                  // en mesures
    int arrZoom = 0;                        // 0 = tout le morceau à l'écran ; ± crans de ×1,5
    void arrZoomStep(int dir);              // aussi les boutons − / + dans l'Arrangement
    struct ArrPress { int x0 = 0, y0 = 0, entry = -1, row = -1; float t0 = 0.f; bool moved = false, longDone = false, dragged = false;
                      int audio = -1, step0 = 0; } ap;   // audio : son de la piste audio saisi (glisser = déplacer)
    void moveArrangement(int x, int y);       // bloc saisi (appui long) : le glisser à gauche / droite
    float arrLastTap = -10.f; int arrLastEntry = -1;
    void drawArrangement();
    void touchArrangement(int x, int y);
    void releaseArrangement(int x, int y);
    void updateArrangement();
    void arrTap(int x, int row);
    void saveButton();                      // « Enregistrer », en Arrangement et en Session
    void copyButton();
    void deleteSelected();
    bool pasteClipAt(int t, int s);
    void pasteBlockAt(int x);
    int arrEntryAt(int x) const;            // bloc de l'Arrangement sous x (-1 : après la fin)
    // mesures du séquenceur (menu de l'onglet, COPY)
    std::vector<Note> barClip; bool barClipKit = false, barClipFull = false;
    void copyBar(int page);
    bool pasteBar(int page);
    void clearBar(int page);
    void barMenu(int page);
    void blockMenu(int entry);
    void playSongFrom(int entry);

    // ---- Session (app_session.cpp)
    void drawSession();
    void touchSession(int x, int y);
    void openEditor(int t, int s);
    void moveSession(int x, int y);
    void releaseScenes();
    void releaseClip();
    int maxSceneTop() const;
    int sessionRows() const;          // scènes affichées, plus la case « + Scène »
    void addScene();
    void deleteScene(int s);
    int sceneTop = 0, sceneTop0 = 0, lastSelScene = -1;   // Session : première scène affichée (défilement)
    void updateSession();
    // Toucher = sélectionner, double toucher = séquenceur, appui long = menu du clip
    struct ClipPress { int t = -1, s = -1, x0 = 0, y0 = 0; float t0 = 0.f; bool moved = false, launch = false; } press;
    float lastTapTime = -10.f;
    int lastTapT = -1, lastTapS = -1;
    bool menuOpen = false;
    int menuT = 0, menuS = 0;
    Clip clipboard;
    int clipboardType = -1;                // type de la piste copiée (-1 = rien)
    enum MenuItem { M_OPEN, M_COPY, M_CUT, M_PASTE, M_DUP, M_RENAME, M_SAVE, M_LOAD, M_DELETE, M_COUNT };
    Box menuItemBox(int i) const;
    bool menuItemEnabled(int i) const;
    void menuAction(int i);

    // ---- Séquenceur d'un clip et réglages d'un instrument (app_editor.cpp)
    int instReturn = V_SESSION;
    int busReturn = V_INST;   // Drum Buss : écran d'où on l'a ouvert (Session ou réglages Drums)
    int mainView = V_SESSION;              // dernière vue principale (Session ou Arrangement), pour MAIN            // vue où revenir après les réglages
    int editPage = 0;                      // mesure affichée (16 pas)
    float editScroll[NTRACKS] = {};        // défilement vertical des lignes, en pixels
    enum ETouch { E_NONE, E_CELL, E_KEYS, E_ACCENT, E_TAB };   // E_TAB : onglet de mesure (appui long = menu)
    struct EditGesture {
        ETouch kind = E_NONE;
        int row = -1, step = -1, x0 = 0, y0 = 0, lastStep = -1;
        float t0 = 0.f;
        bool moved = false, added = false, velMode = false, levelMode = false, scrollMode = false;
        bool painting = false, paintOn = true;
        bool moving = false, resizing = false;   // note déjà posée : la déplacer, ou tirer sa fin
        Note orig;
        int noteIndex = -1, vel0 = 100, level0 = 0;
        float scroll0 = 0.f;
        std::vector<Note> snapshot;
    } eg;
    void drawEditor();
    void touchEditor(int x, int y);
    void moveEditor(int x, int y);
    void releaseEditor(int x, int y);
    void updateEditor();
    int editRows() const;                  // nombre total de lignes de la piste
    int editRowH() const;
    int rowPitch(int row) const;           // ligne → hauteur (mélodique) ou son (kit)
    void clampScroll();
    void transposeClip(Clip& c, int by);   // boutons − / + ; by = 0 : retour à 0
    void consolidateClip(Clip& c);         // réécrit les notes telles qu'on les entend, transposition à 0
    void drawInst();
    void touchInst(int x, int y);

    // ---- MENU : colonne de sections et leur contenu (app_menu.cpp)
    int menuReturn = V_SESSION;            // vue où revient un 2e appui sur MENU
    int noteVel[NTRACKS] = {100, 100, 100, 100};   // vélocité des notes ajoutées dans la grille, par piste
    enum Section { SEC_SET, SEC_SONGS, SEC_INST, SEC_SAMPLES, SEC_MIDI, SEC_AUDIO, SEC_SYS, SEC_COUNT };
    int menuSec = SEC_SET;                 // section affichée (Morceaux = V_PROJ, Audio = V_OUTS, les autres = V_MENU)
    bool inNav() const { return view == V_MENU || view == V_PROJ || view == V_OUTS; }   // écrans avec la colonne
    bool fromMenu() const;                 // réglages d'une piste ouverts depuis le menu
    void openSection(int s);
    void enterMenu(int s);
    bool touchNav(int x, int y);
    void drawNav();
    void menuButton(const Box& r, const std::string& label, bool on, int scale = 2, bool enabled = true);
    static constexpr int VOL_IDX = -10;    // VOL_IDX - t = volume de la piste t (-1 : de la piste sélectionnée)
    void touchInstSection(int x, int y);
    void drawInstSection();
    void moveMenuVol(int x);
    // Section Ouvert (app_menu_set.cpp) : la setlist, ou le morceau seul
    struct SetDrag { int i = -1, to = -1, x0 = 0, y0 = 0, y = 0, top0 = 0; float t0 = 0.f, next = 0.f; bool grip = false, moved = false; } setDrag;
    struct SetVol { int row, db; std::string name; };
    int setTop = 0, setVolPage = 0;
    bool setVolumes = false;               // page « Volumes de la setlist »
    std::vector<int> setBpm;
    void showLiveSetlist();
    void readSetInfo();
    bool setIsLive() const;
    bool setFresh();
    void setChanged();
    void setMove(int from, int to);
    void drawAlone();
    void touchAlone(int x, int y);
    void setRowMenu(int i);
    void setOpen(int i);
    void setOptions();
    void touchSetSection(int x, int y);
    void moveSetSection(int x, int y);
    void updateSetSection();
    void releaseSetSection();
    void drawSetSection();
    std::vector<SetVol> setVolRows() const;
    void touchSetVolumes(int x, int y);
    void drawSetVolumes();
    void writeActiveSetlist();
    void toggleMenu();
    void loadSettings();
    void saveSettings();
    void drawMenu();
    void touchMenu(int x, int y);
    bool inMenuArea() const { return view == V_MENU || view == V_SAMPLER || view == V_MIDI || view == V_PROJ || view == V_MASTER || view == V_OUTS; }

    // ---- Piste master (app_master.cpp) : réglages n° MASTER_IDX + k (potards, molette, curseurs).
    static constexpr int MASTER_IDX = 3000;
    int masterGroup = 0, masterPage = 0;
    bool busDrums = false;                 // l'écran règle le Drum Buss de la piste Drums (sinon le master)
    MasterBus& curBus() { return busDrums ? eng.song.drumBus : eng.master; }
    const MasterBus& curBus() const { return busDrums ? eng.song.drumBus : eng.master; }
    void openBus(bool drums);
    static Box busSwitch();                // « Coupé / Actif » du Master et du Drum Buss, en haut de leur écran
    std::string masterSaved;
    int& kpage() { return view == V_MASTER ? masterPage : knobPage[selTrack]; }
    int kpage() const { return view == V_MASTER ? masterPage : knobPage[selTrack]; }
    std::vector<Instrument::Group> curGroups() const;   // groupes de l'écran en cours (instrument ou master)
    std::vector<ParamRow> layoutMaster();
    void drawMaster();
    void drawOuts();
    void touchOuts(int x, int y);
    void touchMaster(int x, int y);
    void loadMaster();
    void saveMaster();

    // ---- Projets (app_project.cpp) : enregistrés tout seuls toutes les 5 s s'ils ont changé,
    // et le dernier ouvert revient au démarrage.
public:
    void saveNow();
    const std::string& currentProject() const { return projectName; }
private:
    std::string projectsDir, projectName, lastSavedText;
    // Historique : chaque état de la musique repéré après une modification (toutes les 0,25 s, doigt levé).
    // Un état : la musique, et les samples posés sur les pads et le Synthé.
    struct UndoState {
        std::string text;
        std::vector<SamplePtr> smp;            // pads Drums, pads Percus, puis le Synthé
        std::map<int, std::string> own;        // Song::jossOwn
    };
    std::vector<UndoState> undoStack, redoStack;
    UndoState undoCur;
    std::string undoProject;
    bool undoReady = false;
    UndoState undoNow() const;
    static bool sameState(const UndoState& a, const UndoState& b);
    std::string undoShow(const UndoState& from, const UndoState& to);   // montre le pad changé ; son nom
    float undoCheck = 0.f, lastEditTime = -10.f;
    bool shift = false;
    // ---- Le jeu (app_game.cpp, arcade.h)
    std::shared_ptr<Arcade> game;           // ouvert : il reçoit toutes les commandes
    int gameBest = 0;
    void openGame();
    void closeGame();
    void updateGame(float dt);
    void drawGame();
    void gameButton(Btn b);
    void gameButtonUp(Btn b);
    bool gameTouch(int x, int y, int phase);   // 0 appui, 1 glissé, 2 lâché
    void gamePad(int pad, bool down);
    void gameKnob(int k, int d);
    void gameWheel(int d);
    void gamePush();
    uint32_t gamePadColor(int pad) const;
    bool gameRunning() const;
    void drawBand(int x0, int y0, int w, int h, int p);   // les trois musiciens (écran concert)
    // ---- Écran concert (app_concert.cpp) : setlist, morceaux, Session / Arrangement, et le groupe.
    bool concert = false;
    void drawConcert();
    void touchConcert(int x, int y);
    int concertCursor = 0; float concertCursorUntil = 0.f;
    void concertWheel(int delta);
    void concertPush();
    void concertPickSetlist();
    void concertMemo();                     // écrire la note du morceau
    void setClipGrid(Clip& c, int g);
    bool jossMelody(int scene) const;   // le morceau JossLink a de la basse ou du synthé dans cette séquence   // grille binaire / ternaire d'un clip (app_editor.cpp)
    void unlinkJoss(Song& s, bool all = true);
    // Protection des morceaux JossLink : un fichier qui ferait perdre l'arrangement ou la plupart des notes
    // n'est pas pris sans demander ; l'ancienne version est gardée dans <données>/Sauvegardes.
    void backupFile(const std::string& path, const std::string& tag);
    bool jossAccept = false;   // « Remplacer » choisi : la relecture passe malgré la perte
    int concertScroll = 0;
    int concertFirst();
    void drawConcertScenes();
    void drawConcertArr();
    int concertSeen = -1;                   // morceau dont le mode a été choisi (-1 : à refaire)
    std::string concertSeenProj;
    void updateConcert();
    std::string toast; float toastUntil = -1.f;
    void updateUndo();
    void restoreMusic(const UndoState& st);
    float lastAutosave = 0.f;
    int projPage = 0;
    std::vector<std::string> projectList;
    void initProjects();
    void scanProjects();
    std::string projectPath(const std::string& rel) const;
    std::string uniqueName(const std::string& base) const;
    void openProject(const std::string& name);
    void newProject(const std::string& folder = "");
    void resetSong();
    void setCurrent(const std::string& name);
    void updateProjects();
    void drawProjects();
    void touchProjects(int x, int y);

    // ---- Morceaux JossLink (app_joss.cpp, voir joss.h) : <données>/JossLink, rangé comme le téléphone.
public:
    std::string jossDir() const { return dataDir.empty() ? "" : dataDir + "/JossLink"; }
    bool jossScan();            // un projet pour chaque morceau JossLink qui n'en a pas, et les setlists (vrai : du nouveau)
    void jossPull(bool force);  // le fichier lié a changé (AblejossLink) : la batterie est relue
    void jossPush();            // la MPC a changé la batterie : le fichier lié est réécrit
private:
    long long jossSeenTime = -1, jossSeenSize = -1;   // dernier état connu du fichier lié
    void loadPadSamples(const std::vector<SampleRef>& refs);
    void loadAudioTrack();
    void pickKit();                             // « Batterie d'un autre morceau… » (réglages Drums)
    // Batterie lue dans un autre morceau : ses sons, prêts à être posés (app_kit.cpp).
    struct KitSource {
        std::string rel;                  // vide : les sons d'origine
        std::unique_ptr<Song> song;       // niveaux et réglages
        std::vector<SamplePtr> smp;       // par pad ; nul : son d'origine
        int missing = 0;
        const DrumKit* kit() const { return song ? dynamic_cast<const DrumKit*>(song->tracks[0].inst.get()) : nullptr; }
    } kitSrc;
    struct PadSound { int origin = -1; int pad = 0; SamplePtr smp; int level = 0; float sat = 0.f; float param[DrumKit::SOUND_PARAMS] = {}; };
    int kitSel = -1, kitBank = 0;               // son pris à gauche ; KIT_ORIGIN : son d'origine
    std::string kitProj;                        // le morceau qui reçoit les sons
    bool readKit(const std::string& rel, KitSource& out);
    void openKitPads(const std::string& rel);   // écran « quelques pads »
    void applyKit(const KitSource& src);        // toute la batterie
    void copyKitFrom(const std::string& rel);   // rel vide : les sons d'origine
    PadSound padSound(int pad) const;
    void setPadSound(const PadSound& p);
    // Choix du sample d'un pad, dans les dossiers (app_smp.cpp)
    struct SmpPlace { std::string name, root, usb; };   // usb : identifiant d'une clé, ouverte quand on la touche
    struct SmpRow { std::string name, path; int kind = 0; bool inCat = false; cat::Row c; };   // 0 fichier, 1 dossier, 2 dossier parent
    std::vector<SmpPlace> smpPlaces;
    std::vector<SmpRow> smpRows;

    std::string smpRoot, smpDir, smpUsb, smpFind, smpSel, smpInfo, smpProj;
    SamplePtr smpHeard;                         // le sample écouté, prêt à être posé
    int smpTrack = 0, smpPad = 0, smpPage = 0;
    float smpCheck = 0.f;
    bool smpUsbUsed = false;
    // Catalogue : recherche par instrument, style, puissance… et « Sons proches » (catalog.h)
    cat::Catalog catalog;
    cat::Filter smpQ;
    bool smpCat = false, smpAutoInst = true;    // l'instrument suit le pad tant qu'on ne l'a pas choisi
    std::string smpNear;                        // « Sons proches de… » (vide : filtres)
    std::string smpNearPath;
    cat::Features smpNearF;
    float smpScanned = -1e9f;                   // dernier parcours des dossiers demandé
    void smpPadChanged();
    void smpFindNear();
    void smpFilter(int k);
    int smpRowsN() const { return smpCat ? 8 : 9; }
    Box instPad(int i) const;                   // réglages Drums et Percus : les 16 pads de la banque
    void putSample(int t, int pad, SamplePtr s);
    void openSamples(int t, int pad);
    void smpOpen();
    // Créer un DrumSet (app_dset.cpp). smpSet : l'écran des samples choisit pour le set, pas pour le morceau.
    bool smpSet = false;
    std::string dsName;                         // nom du set = nom du fichier
    dset::Pads dsPads;
    std::vector<dset::Pads> dsUndo, dsRedo;
    int dsSel = 0, dsMove = -1;                 // pad choisi (0..31) ; pad à déplacer
    bool dsDirty = false; float dsSaveAt = 0.f;
    bool dsetMode() const { return smpSet && (view == V_DSET || view == V_SMP); }
    static std::string dsPadName(int p);
    std::string dsPath(const std::string& name) const;
    void openDrumSets();                        // liste : nouveau, ou un set déjà là
    void openDrumSet(const std::string& name);
    void showDrumSet(const std::string& name, dset::Pads p);
    void openSetSamples();                      // choisir le son du pad du set
    void dsLoadKit();
    void dsPlay(int pad, int vel);
    void dsPadDown(int pad, int vel);
    void dsSelect(int p);
    void dsChange(const dset::Pads& now);       // une étape d'annulation, puis enregistrement
    void dsPut(int pad, SamplePtr s);
    void dsUndoStep(bool forward);
    bool dsFlush();                             // écrit le .zip s'il a changé
    void pickDrumSet();                         // réglages Drums : « Batterie d'un DrumSet… »
    bool dsToSong(const std::string& name, const dset::Pads& pads);   // le set devient la batterie du morceau ouvert
    void updateDrumSet();
    void touchDrumSet(int x, int y);
    void drawDrumSet();
    const DrumKit* smpKit() const { return dynamic_cast<const DrumKit*>(track(smpTrack).inst.get()); }
    SamplePtr smpCurrent() const;               // le son du pad en cours (morceau ou set)
    std::string smpCurrentName() const;
    void smpPlayPad();
    void smpScanPlaces();
    void smpScan();
    void smpGoPlace(const SmpPlace& p);
    void smpHear(const std::string& path);
    bool smpAssign();
    // « Mes DrumSets » : endroit fait de .zip. Dossier : « #drumsets/<set> », son : « #drumsets/<set>/<pad 0..31> ».
    dset::Pads smpSetPads;                      // le set lu en dernier
    std::string smpSetName;
    bool smpInSets() const;
    std::string smpSetOf(const std::string& path, int* pad = nullptr) const;
    SamplePtr smpSetSound(const std::string& path);
    void smpScanSets(const std::vector<std::string>& words);
    // Ranger « Mes samples » : un seul niveau de dossiers
    bool smpMine() const { return !samplesDir.empty() && smpRoot == samplesDir; }
    std::string moveSample(const std::string& from, const std::string& folder, const std::string& name);   // nouveau chemin, vide si impossible
    void askSampleFolder(std::function<void(const std::string&)> done);
    void tidyMenu();
    void tidySamples();
    std::string importBytes(const std::string& data, std::string name, const std::string& ext);
    std::string importSample(const std::string& path);   // copie dans Samples/ ; vide si impossible
    void updateSamples();
    void touchSamples(int x, int y);
    void drawSamples();
    void touchKit(int x, int y);
    void drawKit();
    // Setlist de morceaux JossLink : chaque instrument au même pad et au même niveau dans tous les morceaux.
    bool slPads = false;                     // pads communs calculés pour la setlist en cours
    std::string slSet;                       // DrumSet de la setlist (vide : aucun)
    int slRow[JOSS_PADS];                    // pad → ligne JossLink commune
    int slLevel[32];                         // ligne → niveau commun (dB), 1000 : pas encore connu
    std::string slLevelsFor;                 // projet ouvert dont les niveaux suivent la setlist
    void setlistLayout();                    // pads et niveaux communs (à l'ouverture de la setlist)
    bool inSetlistPads() const;              // le projet ouvert suit les pads de la setlist
    void applySetlistLevels();               // niveaux de la setlist → pads du projet ouvert
    void syncSetlistLevels();                // un niveau changé sur un pad → toute la setlist
    void saveSetlistLevels();
    void pickAudio(int bar);     // Arrangement : poser un son sur la piste audio
    void audioClipMenu(int i);      // les sons de la piste audio du morceau (FLAC, WAV)

    // ---- Groupes (app_group.cpp) : une batterie pour tous les morceaux d'un répertoire.
    std::string groupsDir;
    static std::string groupOf(const std::string& rel);          // « @Tests/Utopie » → « Tests »
    std::string setPath(const std::string& key) const;           // sans extension
    bool loadSet(lib::Setlist& s, const std::string& key) const;
    bool saveSet(const lib::Setlist& s) const;                   // sous s.name
    std::vector<std::string> setsIn(const std::string& group) const, allSets() const, songsIn(const std::string& group) const;
    std::string grpOpen;                    // groupe du morceau ouvert (vide : ancien morceau)
    grp::Kit grpKit;                        // sa batterie, telle qu'enregistrée
    std::vector<SamplePtr> grpSmp;
    std::string grpText;                    // son fichier, tel qu'on l'a lu ou écrit
    bool grpOk = false;
    float grpNext = 0.f, grpFree[grp::PADS] = {};   // grpFree : « pour tout le groupe » déjà répondu, jusqu'à cette heure
    void grpAttach();
    bool grpReload();
    void grpSave();
    bool grpPadChanged(const DrumKit& dk, int p) const;
    bool grpAccept(int p);
    void grpRestore(int p);
    std::vector<int> grpSpare(const std::vector<int>& pads, const int others[grp::PADS]) const;
    bool grpAside(const std::vector<int>& pads, const int others[grp::PADS]);
    void grpCheck(bool ask);
    void updateGroup();
    void groupReceive();
    bool grpFile(const std::string& path) const { return !grpOpen.empty() && path.rfind(groupsDir + "/" + grpOpen + "/Sons/", 0) == 0; }
    void askNewGroup();
    void groupOptions();
    void openGroupKit();
    enum LibPlace { LIB_TOP, LIB_GROUP, LIB_OLD, LIB_CLIPS };
    LibPlace libPlace = LIB_TOP;            // MENU → Ouvrir : la liste des groupes, un groupe, les anciens morceaux, les clips
    std::string libGroup;
    int libPads = -1;                       // pads pris dans le groupe affiché (-1 : illisible)
    void openLib(LibPlace p, const std::string& group = "");
    std::string libPre() const { return libPlace == LIB_GROUP ? libGroup : ""; }

    // ---- Bibliothèque (app_library.cpp) : rubriques Morceaux, Clips, Setlists, avec dossiers.
    std::string clipsDir, setlistsDir, trashDir;
    int libTab = 2;                         // 0 morceaux, 1 clips, 2 setlists
    std::string libFolder;                  // dossier affiché (clips)
    struct LibRow { std::string name; bool folder = false; int type = -1; std::string rel, sub; bool inSet = false; };
    // Une setlist ouverte (slActive : seulement ses morceaux) OU un morceau seul. Jamais les deux.
    std::map<std::string, std::vector<std::string>> songSets;   // morceau → setlists où il est
    void scanSongSets();
    std::string setsOf(const std::string& rel, const std::string& except = "") const;   // « Concert, Répète »
    void closeSetlist();                    // le morceau reste ouvert, seul
    void openAlone(const std::string& rel); // ferme la setlist et ouvre ce morceau seul
    void leaving(const std::string& what, const std::string& yes, std::function<void()> go);   // demande si une setlist est ouverte ou si la musique joue
    void askNewSong();
    void askOpenSetlist(const std::string& name);
    void askNewSetlist();
    void pickSong(const lib::Setlist& s, const std::string& title, std::function<void(const std::string&)> done);   // morceaux qui n'y sont pas encore
    void separateCopy(int i);               // setlist : remplacer un morceau par une copie à part
    bool holdSet = false;                   // renommage en cours : la setlist ne se ferme pas
    std::vector<LibRow> libRows;
    int clipTargetT = -1, clipTargetS = -1; // « Charger un clip » : où le mettre
    lib::Setlist slEdit;                    // copie de travail : la setlist ouverte (MENU → Ouvert), ou celle des Options…
    bool slActive = false;                  // setlist en cours (live)
    lib::Setlist slLive;
    int slIdx = 0, slNext = -1;
    // Bandeau et grille de la setlist (app_setlist.cpp)
    bool slGrid = false;                    // grille de tous les morceaux ouverte
    int slGridPage = 0;
    std::string songTitle(int i) const;
    std::string openTitle() const;         // titre du morceau réellement ouvert
    void syncSetlistIndex();               // la place dans la setlist suit le morceau ouvert
    void chooseSong(int n);                 // jouer / préparer le morceau n de la setlist
    void songStep(int dir);                 // morceau précédent / suivant
    void drawSetlistBar(const Box& b);      // ou « Morceau seul »
    bool touchSetlistBar(const Box& b, int x, int y);
    void drawSetlistGrid();
    void touchSetlistGrid(int x, int y);
    void scanLib();
    std::string libRoot(int tab) const;
    void trash(const std::string& path, const std::string& rel);
    // Dossiers de morceaux. « JossLink » est tenu par AblejossLink : on n'y range rien soi-même.
    std::string songFolder;                 // dossier affiché
    bool jossSong(const std::string& rel) const;     // lié à un fichier JossLink : son nom et sa place viennent de là
    bool moveProject(const std::string& rel, const std::string& to);   // les setlists suivent
    void askMoveProject(const std::string& rel);
    void askSongFolder(const std::string& in, std::function<void(const std::string&)> done);
    void songFolderOptions(const std::string& rel);
    void renameProject(const std::string& rel);
    void deleteProject(const std::string& rel);
    void saveCopy();                        // copie du morceau seul, puis on continue dedans
    void saveClipAs(int t, int s);
    void loadClipInto(const std::string& rel);
    void saveSlEdit();
    void startSetlist(const lib::Setlist& s, int index);
    bool loadSetlistSong(int i);
    int setlistNextIndex() const;
    void onSongFinished();
    void updateSetlistPaths(const std::string& from, const std::string& to);
    void drawLibrary();
    void touchLibrary(int x, int y);

    // ---- Les 4 potentiomètres Q-Link (app_knobs.cpp)
public:
    // Potentiomètre k (0 = en haut) tourné de delta crans (+ = sens horaire).
    void knob(int k, int delta);
    // Potentiomètre k à la position v (0..127), comme les envoient les Q-Link de la MPC.
    void knobAbs(int k, int v);
    void knobPageStep(int dir);
    // Grosse molette à crans : choisir un élément de l'écran ; appui = le toucher (ou régler un curseur).
    void wheel(int delta);
    void wheelPush(bool down);
    // SHIFT tenu (SHIFT + UNDO = rétablir).
    void setShift(bool on) { shift = on; }
    bool concertShown() const { return concert; }
    int sessionTop() const { return sceneTop; }
    bool showingSession() const { return view == V_SESSION; }
    bool showingInstrument() const { return view == V_INST; }
    // Annuler / rétablir la dernière modification de la musique (notes, clips, réglages, tempo).
    void undo();
    void redo();            // boutons - / + : page de réglages précédente / suivante
private:
    int knobPage[NTRACKS] = {};
    int selSound[NTRACKS] = {};            // dernier son touché (pad ou ligne) d'une batterie, 0..63
    int padBank[NTRACKS] = {};             // banque affichée d'une batterie : 0 = A … 3 = D
    std::string paramName(int idx) const;  // -1 volume, 0.. instrument, 1000+n niveau, 2000+k son
    std::string paramText(int idx) const;  // valeur affichée (%, dB, Hz, ms, demi-tons…)
    static constexpr int SAT_IDX = 1100;       // SAT_IDX + n = saturation du son n (1000 + n = son niveau)
    static constexpr int NO_PARAM = -100000;   // case vide d'une page de potards
    int instGroup[NTRACKS] = {};           // onglet affiché dans les Réglages de l'instrument
    int pageGroup(int page) const;         // groupe de réglages d'une page de potards
    int groupFirstPage(int g) const;
    bool paramIsChoice(int idx) const;
    const Param& paramRef(int idx) const {   // un réglage à choix (instrument ou master)
        return idx >= MASTER_IDX ? curBus().params[idx - MASTER_IDX] : track(selTrack).inst->params[idx];
    }
    float knobAcc[4] = {};
    int knobLast[4] = {-1, -1, -1, -1};
    // Recentrage des Q-Link (voir knobAbs)
    static constexpr int KNOB_MID = 64;
    int knobPort = 0, knobMiss = 0;        // port essayé (0 Public, 1 Private, -1 : pas de recentrage possible)
    bool knobOk = false;                   // la MPC a obéi au moins une fois
    bool knobWait[4] = {};                 // recentrage envoyé, pas encore vu
    float knobSentAt[4] = {};
    void centerKnob(int k);
    int knobHeldIdx[4] = {NO_PARAM, NO_PARAM, NO_PARAM, NO_PARAM};   // valeur fine d'un réglage arrondi (niveau en dB)
    float knobHeld[4] = {};
    void knobMove(int k, int idx, float dv);
    void knobChoice(int k, int idx, int d, float per);
    std::vector<Canvas::Focus> focusList;  // éléments de l'écran, notés au dernier dessin
    int focusIdx = 0, focusView = -1;
    bool focusWasModal = false, focusEdit = false, focusDown = false;
    Box focusPressed;
    float focusUntil = -1.f;               // le cadre de la molette reste visible jusque-là
    void drawFocus();    // dernière position reçue des Q-Link                 // crans en attente pour les choix
    float knobFlash[4] = {};
    float knobShowUntil = -1.f;            // vues sans bande : affichage temporaire
    int dragKnob = -1, dragKnobY0 = 0;
    float dragKnobV0 = 0.f;
    std::vector<int> knobParams() const;   // paramètres dans l'ordre des potentiomètres
    bool knobsVisible() const;
    void drawKnobs();
    bool touchKnobs(int x, int y);
    void moveKnob(int y);
    Box knobCell(int k) const;

    // ---- MIDI (app_midi.cpp)
    std::string dataDir, midiCfgPath;
    MidiConfig midi;
    struct MidiPort { std::string name; bool in = true, out = false; MidiParser parser; float flash = 0.f; };
    void applyMidiRoutes();
    int midiTab = 0;                                 // écran MIDI : 0 = pistes, 1 = footswitchs, 2 = attributions
    int mapPage = 0;
    int pickTrack = -1, pickOut = 0;                 // choix d'un appareil en cours (piste, entrée / sortie)
    std::vector<std::string> pickOptions;
    void openPicker(int t, bool out);
    void drawDevices(int x, int y, int w);
    std::vector<MidiPort> midiPorts;
    Held keyHeld[NTRACKS][128];
    std::vector<int> bassKeys;                       // touches tenues sur la basse (dernière = jouée)
    bool sustain = false;
    std::vector<int> sustained;                      // notes du synthé tenues par la pédale
    int learnFoot = -1, selFoot = 0;
    float footFlash[MidiConfig::NFOOT] = {};
    std::string lastMidi;
    double tapTimes[4] = {}; int tapCount = 0;

    void handleMidi(int port, const MidiMsg& m);
    bool handleFootswitch(const MidiMsg& m);
    void footAction(int action);
    void keyOn(int t, int note, int vel);
    void keyOff(int t, int note);
    void saveMidi();
    void drawMidi();
    void touchMidi(int x, int y);

    // ---- Sampler (app_sampler.cpp)
    std::string samplesDir;
    std::vector<std::string> library;    // fichiers WAV du dossier, triés
    int libPage = 0;
    SamplePtr editSample;                // sample en cours d'édition
    std::vector<SamplePtr> smpUndo, smpRedo;   // ses versions d'avant (et celles qu'on vient d'annuler)
    bool hasOriginal = false;            // une copie de départ est gardée dans Samples/.originaux
    std::string originalPath(const std::string& path) const;
    bool sampleTaken(const std::string& path) const;
    bool keepOriginal();
    void swapEdit(SamplePtr to, bool write = true);
    void undoEdit(bool redo);
    void backToOriginal();
    void saveSampleAs();                 // nom, puis catégorie (les instruments du catalogue)
    bool saveSampleTo(const std::string& name, int inst);
    size_t selStart = 0, selEnd = 0;     // marqueurs (en échantillons)
    int dragMarker = 0;                  // 1 = début, 2 = fin, 3 = la vue (bande du sample entier)
    size_t fadeIn = 0, fadeOut = 0;      // fondus (en échantillons), gardés avec « Appliquer »
    size_t viewA = 0, viewN = 0;         // zoom : premier échantillon montré, et combien
    int markFocus = 1;                   // dernier marqueur touché : le zoom se fait autour de lui
    size_t prevFrom = 0;                 // écoute : où commence l'extrait joué
    const Sample* smpPeaksOf = nullptr;     // crêtes par blocs, pour dessiner vite un long sample
    std::vector<std::pair<float, float>> smpPeaks;
    void setView(double from, double count);
    void zoomSampler(float factor);
    void zoomOn(int marker);
    void setMarker(int which, double frame);
    void setFade(int which, double frames);
    void samplerKnob(int k, int d);
    bool trimPending() const { return editSample && (selStart > 0 || selEnd < editSample->frames() || fadeIn || fadeOut); }
    std::pair<float, float> peakIn(size_t a, size_t e);
    void warpMenu();
    void warpTo(double seconds);
    bool assignNext = false, removeMode = false;
    float inMeterL = 0.f, inMeterR = 0.f;
    Recorder::State lastRecState = Recorder::IDLE;
    std::string samplerMsg;
    float samplerMsgTime = 0.f;

    void scanLibrary();
    std::string nextSampleName() const;
    void setEditSample(SamplePtr s);
    void finishRecording();
    void applyEdit(SamplePtr edited);
    void replaceSampleEverywhere(const SamplePtr& from, const SamplePtr& to);
    void assignToPad(int track, int pad);
    void notify(const std::string& msg);
    void updateSampler(float dt);
    void drawSampler();
    void touchSampler(int x, int y);
    void moveMarker(int x);

    void touchTop(int x, int y);
    void chooseSignature();   // signature rythmique du morceau (4/4, 7/8…)
};

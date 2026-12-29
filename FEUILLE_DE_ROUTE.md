# MPCSeq — notre propre logiciel pour la MPC Live (1re génération)

*Nom provisoire. Feuille de route rédigée le 18/12/2026.*

## L'objectif

Un séquenceur complet, simple, organisé comme Ableton :

- **Vue Session** : grille de clips, 4 pistes × 8 scènes, on lance les clips et les scènes avec les pads ou l'écran tactile.
- **Vue Arrangement** : une timeline où l'on place les clips pour construire le morceau.
- **4 pistes fixes, « à l'ancienne »** :
  1. **Drums** : 16 sons de batterie analogique (kick, snare, charleys, toms, cymbales…), éditeur pas à pas.
  2. **Percus** : 16 percussions latines dans l'esprit de la TR-727 (bongos, congas, timbales, agogos, cabasa, maracas, sifflets, quijada, carillon, triangle).
  3. **Basse** : basse acide dans l'esprit de la TB-303 (scie/carré, filtre résonant 18 dB, enveloppe, accent, slide).
  4. **Synthé** : 4 sons au choix : analogique, piano électrique (FM), orgue, cordes pincées.
- Tous les sons sont **synthétisés** (aucun sample nécessaire). L'import de samples viendra plus tard.
- Le reste au minimum : tempo, métronome, quantification, volume et mute par piste, sauvegarde sur carte SD.

## Ce que l'on sait de la machine

Ces informations viennent de la rétro-ingénierie faite par la communauté, pas d'Akai.

| Élément | État |
|---|---|
| Processeur | Rockchip RK3288 (ARM 32 bits, 4 cœurs), 2 Go de RAM, 8 Go eMMC |
| Système | Linux (buildroot + systemd). Le logiciel Akai est `/usr/bin/MPC`, lancé par le service `inmusic-mpc` |
| Écran | Framebuffer, tactile ILI2116 sur `/dev/input/event0`. Une appli Qt maison y a déjà tourné. **Résolution à vérifier** |
| Pads, boutons, encodeurs | Un microcontrôleur interne vu comme une interface USB-MIDI (« MPC Live Controller », ports *Public* et *Private*). Boutons = notes, Q-Links = CC relatifs, LEDs des boutons = CC, couleurs des pads = SysEx. **Notes des 16 pads à vérifier** |
| Audio | Codec AKM AK4621 via un XMOS en USB, accessible par ALSA. **Nom de la carte à vérifier** |
| Accès root | Image de mise à jour officielle modifiée par TheKikGen (projet MPC-LiveXplore) : active SSH et le *bootstrap* |
| Bootstrap | Lance nos programmes depuis une carte SD au démarrage. **Sans la carte, la MPC redémarre normalement** |

Sources : [MPC-LiveXplore](https://github.com/TheKikGen/MPC-LiveXplore) et [MPC Live Internals](https://niklasnisbeth.gitlab.io/mpc-internals/).

## Le principe : ne jamais toucher au système Akai

1. On installe une seule fois l'image « SSH » (une mise à jour Akai officielle où seul SSH a été activé).
2. Notre logiciel vit **entièrement sur la carte SD**. Au démarrage, le bootstrap arrête le logiciel Akai et lance le nôtre.
3. On retire la carte SD : la MPC redevient une MPC normale.

La mise à jour SSH est la seule étape à risque. Le risque est faible, mais rien ne garantit une récupération si le flash rate. Il faudra d'abord **sauvegarder le contenu de la MPC** et vérifier que l'image correspond exactement à ta version de firmware.

## Les choix techniques

- **C++, sans bibliothèque externe** (même philosophie que JossLink), compilé pour ARM et lié statiquement pour éviter les problèmes de versions.
- Un **cœur commun** (séquenceur, moteur audio, interface dessinée pixel par pixel) et deux « socles » :
  - **Simulateur Mac** : une fenêtre avec l'écran de la MPC et 16 pads cliquables (ou un contrôleur MIDI branché). On y fait 90 % du développement, sans brancher la MPC.
  - **Socle MPC** : framebuffer pour l'écran, evdev pour le tactile, ALSA pour l'audio et pour la surface de contrôle (pads, boutons, LEDs).
- Projets enregistrés en fichiers texte (JSON) sur la carte SD, lisibles et récupérables.

## Les étapes

| # | Étape | Besoin de la MPC ? | Résultat visible |
|---|---|---|---|
| 1 | ✅ **Simulateur Mac + moteur** (18/12/2026) : les 4 instruments, vue Session 4 × 8, éditeurs pas à pas et piano roll, réglages, enregistrement live, métronome, morceau de démo | Non | On joue et on compose dans le simulateur |
| 1 bis | ✅ **Sampler** (19/12/2026) : onglet SAMPLER, enregistrement depuis l'entrée (seuil, gain, stéréo / G / D, écoute), édition à la main (début / fin, couper, normaliser, inverser, annuler), assignation aux pads Drums / Percus ou au Synthé (son « Sample »), bibliothèque WAV. Pas de découpage automatique | Non (entrée du Mac dans le simulateur) | On sample et on joue le sample aux pads |
| 1 ter | ✅ **Entrée MIDI** (19/12/2026) : onglet MIDI, clavier vers la Basse et/ou le Synthé (5 modes, canal, partage, octaves, legato = slide, sustain), 6 footswitchs appris d'un appui avec 12 actions au choix, réglages gardés | Non (CoreMIDI dans le simulateur) | On joue la basse et le synthé au clavier, on pilote au pied |
| 2 | **Accès à la MPC** : sauvegarde, image SSH, exploration (écran, carte son, notes des pads, LEDs) | Oui, c'est toi qui flashes, je te guide | Je me connecte en SSH et je liste ce qu'il faut |
| 3 | ✅ **MPCSeq sur la MPC** (19/12/2026) : écran, tactile, son, pads et PLAY / STOP / REC marchent, lancé à la main en SSH (le logiciel Akai arrêté jusqu'au prochain redémarrage) ; restent les lumières des pads et des boutons, et le démarrage automatique depuis la carte SD : un écran à nous, les pads qui s'allument, un son quand on tape | Oui | La MPC démarre sur notre logiciel |
| 3 bis | ✅ **Ergonomie à la JossLink** (19/12/2026) : Session 4 × 6 avec scènes étroites ; toucher un clip ouvre le séquenceur plein écran (6 lignes larges qui défilent au doigt, vélocité par appui long, peinture, 1 / 2 / 4 mesures avec onglets et glissement rapide) ; niveau de chaque son de -20 à +6 dB ; réglages des instruments dans un écran à part | Non | On compose au doigt comme sur JossLink |
| 3 ter | **Synchro avec AblejossLink** : voir plus bas | Non | Les morceaux de la setlist arrivent sur la MPC |
| 4 | **Portage du cœur** sur la MPC | Oui | Le simulateur de l'étape 1 tourne sur la machine |
| 5 | **Vue Session complète** : enregistrement live, pas à pas, piano roll, quantification, métronome, scènes | Surtout non | Utilisable pour faire des boucles |
| 6 | **Vue Arrangement** : timeline, placement et copie de clips, enregistrement de la Session vers l'Arrangement | Surtout non | Un morceau complet de bout en bout |
| 7 | **Finitions** : sauvegarde et chargement des projets, import de samples, sortie MIDI DIN (piloter la TR-626 ?), export audio | Selon le cas | Un outil du quotidien |

Les étapes 1 et 2 sont indépendantes : on peut commencer le logiciel tout de suite pendant que tu prépares la machine.

## Étape 2 : l'image SSH

Ta MPC : **firmware 3.7.0**, surface de contrôle v1.11 (relevé le 18/12/2026).

- TheKikGen ne publie des images SSH que jusqu'à la 3.4.2.13.
- Le projet [bonsaipanda/MPC-Force-SSH-Firmwares](https://github.com/bonsaipanda/MPC-Force-SSH-Firmwares) en propose une pour la 3.7.0 : `MPC-3.7.0-Gen1-mouse-ssh-update.img` (158 Mo, publiée le 24/01/2026, Google Drive). C'est l'image officielle d'Akai avec SSH et un pointeur de souris en plus, reconstruite avec l'outil `mpcimg2` de TheKikGen. Pas besoin de revenir à une ancienne version.
- **Avant de flasher**, on contrôle cette image : on extrait son système de fichiers et celui de la mise à jour officielle Akai 3.7.0 (dans Docker, avec `mpcimg2`), puis on compare fichier par fichier. On ne flashe que si les seules différences sont SSH et la souris.
- Retour en arrière : réinstaller la mise à jour officielle Akai écrase toutes les modifications.

### Contrôle fait le 18/12/2026 : image saine ✅

Les deux images sont dans `firmware/` avec leurs empreintes (`SHA256.txt`) et le rapport complet (`comparaison_3.7.0.txt`). Outils : `tools/akai_img.py` (lecture et extraction des images Akai) et `tools/ext4_diff.py` (comparaison des systèmes de fichiers).

- Même base que l'officielle (`SNAPSHOT-20260108145340`), en-têtes identiques sauf la taille et la somme de la partition. Compatible `acv8` (MPC Live I).
- Sur 11 380 fichiers, seuls 8 diffèrent, et tous concernent SSH ou la souris :
  - SSH démarré au boot, connexion root autorisée, **mots de passe vides** (`/etc/shadow`, `sshd_config`, suppression de `sshd_config.d/10-az0x.conf` qui imposait les clés) ;
  - souris : `libforce_cursor.so` (86 Ko) préchargée dans le service `acvs.service` du logiciel MPC, et `force_cursor.conf`. La bibliothèque n'utilise ni réseau ni exécution de programmes : elle dessine un curseur (DRM) et crée un appareil tactile virtuel (`/dev/uinput`).
- **Précaution** : tant que le mot de passe est vide, n'importe qui sur le même réseau peut se connecter à la MPC. Ne la brancher que sur le réseau de la maison ; on posera un mot de passe ou une clé dès la première connexion.

### Ce que ça nous apprend pour le portage

- Système Yocto/OpenEmbedded « az0x » 5.0.13 (scarthgap), glibc ≥ 2.34.
- Le logiciel Akai est lancé par `acvs.service` → `/usr/bin/az01-launch-MPC` → `/usr/bin/MPC`.
- L'écran passe par **DRM/KMS** (libdrm), pas par l'ancien framebuffer.

## À vérifier sur ta MPC avant le flash

- ✅ La **version du firmware** : 3.7.0.
- Sauvegarder les projets et samples de la MPC sur un disque.
- Une clé USB en FAT32 avec `firmware/MPC-3.7.0-Gen1-mouse-ssh-update.img` à la racine.
- La MPC connectée au Wi-Fi de la maison (pour SSH ensuite).
- La place libre sur la carte SD interne et un disque pour **sauvegarder** tes projets et samples.
- Si tu as une carte SD (ou une clé USB) libre à dédier au projet.

## Lancer le simulateur

```
./build_mac.sh
open build/MPCSeq.app
```

| Commande | Souris | Clavier |
|---|---|---|
| Lecture / arrêt | PLAY / STOP | Espace |
| Enregistrement (pendant la lecture, les pads s'enregistrent dans le clip sélectionné) | REC | Entrée |
| Pads | clic (plus haut = plus fort) | 4 rangées : `1 2 3 4` / `A Z E R` / `Q S D F` / `W X C V` |
| Changer de piste / de scène | boutons Piste, Scène | flèches |
| Lancer le clip sélectionné | Lancer | L |
| Vue Session → Arrangement → Sampler | Vue (ou les onglets en haut) | Tab |

Sur l'écran : ▶ d'un clip pour le lancer ou l'arrêter, ▶ d'une scène pour la lancer en entier, toucher un slot vide pour créer un clip, toucher la grille pour poser ou effacer des notes, glisser sur les curseurs de réglage, glisser verticalement sur le tempo. Les lancements tombent toujours sur la mesure suivante.

Outils de test (sans fenêtre) : `build/render_test sortie.wav [scène] [secondes] [piste seule]`, `build/screenshot sortie.bmp [piste]`, `build/midi_test dossier` et `build/sampler_test dossier` (enregistrement, WAV, coupe, pads, Synthé, écoute : doit finir par « TOUT EST BON »).

## Le sampler

- **Entrée** : dans le simulateur, l'entrée audio par défaut du Mac (macOS demande l'accès au micro au premier lancement). Sur la MPC, ce sera l'entrée 2 canaux `hw:0,0` : **à vérifier sur la machine** comment se choisit Phono / Ligne (commutateur en façade arrière ou réglage logiciel du codec) et si les prises jack 1/4" passent par la même entrée.
- **Enregistrer** : « ● Armer » attend que le son dépasse le seuil (ligne rouge sur les vumètres) et garde les 20 ms d'avant pour ne pas couper l'attaque ; « ● Direct » enregistre tout de suite ; « ■ Stop » termine. 2 minutes au maximum par prise.
- **Fichiers** : chaque prise devient `Sample 001.wav`, `Sample 002.wav`… (24 bits stéréo, à la fréquence de l'entrée) dans `~/Music/MPCSeq/Samples` sur le Mac. Les éditions réécrivent le fichier ; « Annuler » revient une étape en arrière. Tout WAV déposé dans ce dossier (8/16/24/32 bits, flottant, mono ou stéréo) apparaît dans la liste.
- **Éditer** : glisser les marqueurs vert (début) et rouge (fin) sur la forme d'onde, « Écouter » la sélection, « Couper » garde la sélection (avec de petits fondus de 2 ms).
- **Assigner** : choisir Drums ou Percus, puis toucher un mini-pad, ou « Pad suivant » puis taper un pad de la MPC. « Son d'origine » remet le son synthétisé. Les réglages Accord et Saturation du kit s'appliquent au sample (Longueur non : le sample joue en entier). Pour le Synthé : « Charger dans le Synthé » ; le son passe sur « Sample », joué sur tout le clavier (do3 = hauteur d'origine), avec Attaque, Relâche et Brillance.
- **Pas encore** : les assignations ne sont pas gardées à la fermeture (viendra avec la sauvegarde des projets, étape 7).

## Mesures sur la vraie machine (18/12/2026, SSH root@mpc-live, nom `mpc-live`)

| Élément | Mesuré |
|---|---|
| Système | Linux 6.6.116 PREEMPT_RT (temps réel), armv7l, 4 cœurs (2 et 3 réservés : `isolcpus=2-3`), 2 Go de RAM dont 1,3 Go libres avec le logiciel Akai lancé, glibc 2.39, BusyBox |
| Écran | DSI **800×1280 en portrait** (`/dev/dri/card0`, `/dev/fb0` virtuel 800×3840 = triple tampon) : la dalle est tournée, il faudra pivoter notre image 1280×800 de 90° |
| Tactile | `ILI2116 Touchscreen` sur `/dev/input/event0`, multipoint (ABS X/Y + MT). Les boutons de façade passent par le MIDI ; `gpio-keys` (`event1`) = bouton d'alimentation |
| Audio | carte 0 « MPC Live Audio » (`hw:0,0`), sortie **6 canaux**, entrée 2 canaux, S32_LE (24 bits utiles), 44,1 / 48 / 88,2 / 96 kHz |
| Surface de contrôle | carte 1 « MPC Live Controller » : `hw:1,0,0` MPC Public, `hw:1,0,1` MPC Private, `hw:1,0,2`/`hw:1,0,3` MIDI A/B (prises DIN) |
| Bibliothèques présentes | libasound, libdrm, libgbm, EGL, GLESv2, libstdc++ |
| Logiciel Akai | `acvs.service` → `/usr/bin/az01-launch-MPC` → `/usr/bin/MPC` (~577 Mo de mémoire) |
| Stockage | `/data` (interne, 5,9 Go libres, exécutable), `/sdcard` (SD interne, 2 Go libres), carte « MPC HACK » montée en `noexec` (on ne peut pas y lancer de programme directement : il faudra copier ou passer par le bootstrap) |

Reste à mesurer : numéros de note des 16 pads, sens de rotation de l'écran, plage du tactile.

## Accès SSH sécurisé (18/12/2026)

- Connexion : `ssh -i ~/.ssh/mpcseq_ed25519 root@mpc-live` (clé créée pour ce Mac uniquement ; l'adresse peut changer, la MPC s'annonce comme `mpc-live`).
- Clé seulement. Réglages dans `/etc/default/ssh` (`SSHD_OPTS`) et clé dans `/data/system/ssh/authorized_keys_root` : la MPC efface `/etc/ssh` à chaque démarrage (`/etc/az01/overlayfs.conf`). Marche à suivre : `docs/INSTALLATION.md`.
- Le mot de passe vide de root reste valable sur la console série interne : c'est une porte de secours en cas de problème, accessible seulement en ouvrant la machine.
- Retour en arrière complet : réinstaller une des deux images du dossier `firmware/`.


## L'entrée MIDI (clavier et footswitchs)

- **Où ça entre** : dans le simulateur, tout appareil MIDI vu par le Mac (USB, interface DIN, IAC) + une entrée virtuelle **« MPCSeq »** : dans Ableton, choisir « MPCSeq » comme sortie MIDI d'une piste pour tester sans matériel. Sur la MPC : la prise MIDI DIN (ports `hw:1,0,2` / `hw:1,0,3` « MIDI A/B ») et les claviers ou pédaliers **USB MIDI** branchés sur les prises USB-A (ils apparaissent comme de nouvelles cartes ALSA). Les ports « MPC Public / Private » (pads et boutons de la machine) ne sont pas mélangés au reste. **À vérifier sur la machine** : lequel des ports A/B correspond à la prise MIDI IN.
- **Clavier** : 5 modes — piste sélectionnée (sur Drums / Percus, do1 = pad 1), Basse, Synthé, Basse + Synthé, Partagé (basse sous la note de partage, synthé au-dessus). Canal (tous ou 1 à 16), octave de la basse et du synthé. Basse jouée liée = glissé (et slide enregistré sur la note d'avant) ; en relâchant, retour à la touche encore tenue. Pédale de sustain (CC 64) pour le Synthé. CC 120/123 coupent tout. Avec REC, le clavier s'enregistre comme les pads.
- **Footswitchs** : 6 emplacements. « Apprendre » puis appuyer sur la pédale : CC, note ou program change, avec son canal. Actions : Lecture/Arrêt, Enregistrement, Scène suivante / précédente (lancées), Relancer la scène, Tout arrêter, Lancer/arrêter le clip, Piste suivante / précédente, Métronome, Tap tempo, Sampler (armer, puis stop). Mode « Momentané » (agit à l'appui, la polarité est détectée à l'apprentissage) ou « À bascule » (pédales qui restent enfoncées). Un message appris par un footswitch ne joue pas de note.
- **Réglages** gardés dans `~/Music/MPCSeq/midi.cfg` (sur la MPC : dans notre dossier de données).
- **Pas encore** : pitch bend et molette, horloge MIDI (synchro avec une autre machine), pédaliers USB qui se font passer pour un clavier d'ordinateur (non MIDI).


## Compilateur pour la MPC (19/12/2026)

- **Zig 0.17.1** (ziglang.org, archive `zig-aarch64-macos-0.17.1.tar.xz`, 54 Mo, empreinte SHA-256 `75f1bc7a…dd8d` vérifiée = celle publiée) dans `toolchain/`. Il compile pour la MPC depuis le Mac, sans rien installer d'autre :
  `toolchain/zig-aarch64-macos-0.17.1/zig c++ -target arm-linux-gnueabihf.2.39 -mcpu=cortex_a17 -std=c++17 -O2 -s …`
- **Premier essai sur la MPC** : `hello_mpc` et `render_test` copiés dans `/data/mpcseq` (notre dossier, rien d'autre n'est touché) ; ils tournent.
- **Puissance** : le moteur calcule 20 s de musique en 3,0 s (scène 1) et 3,6 s (scène 2) sur un seul cœur, avec le logiciel Akai encore lancé, soit **15 à 18 % d'un cœur**. Même son qu'au Mac (−14,9 / −16,0 dBFS). Il reste beaucoup de marge.

## Écran de démarrage

Style rétro « 8 bits », gros pixels, construit sur le logo JossLink : bandes de chargement, les six carrés qui apparaissent en fondu de pixels, « JOSS » lettre par lettre et « Link » à la verticale, bandes arc-en-ciel, puis « Prêt. » avec un curseur qui clignote. Dure 7 s, avec le crédit « Une création de Jean-JC » ; un toucher, un pad ou un bouton le passe. Captures : `build/boot_frames dossier 0.3 1.0 1.6 3.0`.


## MPCSeq sur la MPC (19/12/2026)

- **Compiler** : `./build_mpc.sh` → `build/mpc/mpcseq` (la version MPC est `platform/mpc/main.cpp`).
- **Lancer** (en SSH, le logiciel Akai arrêté) :
  `systemctl stop acvs` puis `cd /data/mpcseq && setsid ./mpcseq > log.txt 2>&1 < /dev/null &`
  Arrêter : `kill $(pidof mpcseq)`. **Revenir au logiciel Akai** : `systemctl start acvs`, ou éteindre et rallumer la MPC (l'arrêt n'est pas permanent).
- **Écran** : `/dev/fb0`, 800×1280 en portrait, 32 bits ; notre image 1280×800 est tournée d'un quart de tour dans le sens inverse des aiguilles d'une montre (`--rot ccw`, par défaut).
- **Tactile** : `/dev/input/event0`, protocole multipoint. Axes croisés par rapport à l'écran : le Y brut (0..720) suit la largeur de droite à gauche, le X brut (0..1280) suit la hauteur. `--show-touch` affiche un repère sous le doigt.
- **Son** : ALSA `hw:0,0`, sortie 6 canaux S32 à 48 kHz (nos 2 canaux sur les sorties 1-2), entrée 2 canaux pour le sampler. libasound est chargée à l'exécution (rien à installer). Fil audio en temps réel sur le cœur 2, entrée sur le cœur 3.
- **Pads** : port « MPC Public » (`hw:1,0,0`), canal 10, avec vélocité et pression continue (aftertouch polyphonique). Notes des pads 1 à 16 : 37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53.
- **Boutons** : une note par bouton sur « MPC Private » (`hw:1,0,1`), vélocité 127 à l'appui, 0 au relâcher (ils envoient aussi un CC sur « Public »). PLAY = note 82 (CC 118), STOP = 81 (CC 117), REC = 73 (CC 119). Les autres boutons s'inscrivent dans `log.txt` (« bouton inconnu : note … ») pour les repérer.
- **Lumières** (d'après le wiki MPC-LiveXplore, identifiant MPC Live `3B`) : couleur d'un pad = `F0 47 7F 3B 65 00 04 <pad 0-15> <R> <V> <B> F7` sur « MPC Public » (composantes 0-127, pad 0 en bas à gauche) ; lumière d'un bouton = `B0 <note du bouton> <0-3>` sur « MPC Private ». Pads aux couleurs du logo JossLink par colonne : vert, orange, orange, jaune (plus vifs à la frappe, blancs tant qu'on appuie ; sur Basse et Synthé, les « do » plus clairs et les touches noires plus sombres). PLAY allumé pendant la lecture, REC quand l'enregistrement est armé.
- **À faire** : repérer les autres boutons et les encodeurs, démarrer MPCSeq tout seul au lieu du logiciel Akai (avec un moyen simple de revenir en arrière), mode repérage : `./mpcseq --probe-pads`.


## Le séquenceur, comme JossLink

| Geste | Effet |
|---|---|
| Toucher un clip en Session | le sélectionne ; le ▶ à gauche du clip le lance ou l'arrête |
| Double toucher un clip | ouvre son séquenceur (une case vide devient un clip d'une mesure) |
| Appui long sur un clip | menu : Ouvrir, Copier, Couper, Coller, Dupliquer (dans la case libre suivante), Supprimer. Coller marche entre Drums et Percus, pas entre une batterie et la basse ou le synthé |
| Toucher l'en-tête d'une piste | ouvre les réglages de son instrument (et, pour Drums / Percus, le niveau de chaque son) |
| Toucher une case | pose une note (vélocité 100) ou l'enlève |
| Glisser lentement sur une ligne | peint plusieurs pas (batterie) ; allonge la note (basse, synthé) |
| Basse, synthé : toucher une note puis glisser à droite / à gauche | allonge / raccourcit la note (sa fin suit le doigt) |
| Appui long sur une note puis glisser haut / bas | vélocité de 1 à 127 : la case se remplit selon la force |
| Glissement rapide gauche / droite | mesure suivante / précédente (ou les onglets en bas) |
| Colonne des noms : glisser haut / bas | fait défiler les lignes (6 sons visibles, ou une octave) |
| Colonne des noms : glisser gauche / droite | niveau du son, de -20 à +6 dB (batterie, percussions) |
| 1 mes. / 2 mes. / 4 mes. | longueur du clip (les notes au-delà sont gardées, pas jouées) |

Longueurs, vélocités et niveaux sont choisis pour correspondre exactement à ceux de JossLink :
1 / 2 / 4 mesures = 16 / 32 / 64 pas, vélocité 1 à 127 (100 par défaut), niveaux de -20 à +6 dB.

## Synchro avec AblejossLink (à faire)

AblejossLink prépare déjà, depuis Ableton, les morceaux et setlists de JossLink (dossiers `Morceaux`,
`Sons`, `Setlists`, et `.ablejoss-sync.json` pour la synchro à trois). Le plus simple et le plus solide :

1. **MPCSeq lit et écrit le format des morceaux JossLink** (JSON : patterns de 16 / 32 / 64 pas, `velocity`,
   `levelsDb`, kit, séquences et follow actions). Un pattern JossLink = un clip de la piste Drums ;
   les séquences du morceau = les scènes.
2. **AblejossLink voit la MPC comme un appareil de plus** : copie par SSH (ou sur la carte SD) vers
   `/data/mpcseq/JossLink/`, avec la même règle qu'avec le téléphone : on n'écrase jamais un morceau modifié
   sur la machine sans le cocher.
3. Les pistes Basse et Synthé de MPCSeq n'existent pas dans JossLink : elles sont gardées à part dans le
   même dossier du morceau et ignorées par JossLink.

Avant de commencer : la sauvegarde des projets MPCSeq (étape 7) doit exister, puisque c'est le même format.


## Les 4 potentiomètres (Q-Link)

Relevé le 19/12/2026 : port « MPC Public », canal 1, CC 16, 17, 18, 19 du haut vers le bas, position absolue 0..127
(bloquée aux deux bouts). La bande à droite de l'écran montre les 4 réglages en face des potentiomètres ;
toucher son en-tête change de page.

| Piste | Page 1 | Page 2 |
|---|---|---|
| Drums, Percus | réglages du **dernier son touché** (pad, ligne ou case du séquenceur) : Accord, Attaque, Longueur, puis Descente (kick, toms, bongos, congas), Timbre (snares) ou Brillance (les autres) | Vitesse de la descente (kick), Niveau du son, Saturation du son |
| Basse | Coupure, Résonance, Enveloppe, Déclin | Accent, Onde, Volume |
| Synthé | Brillance, Résonance, Attaque, Relâche | Son, Volume |

Attaque : sous 50 l'attaque s'adoucit, au-dessus elle claque. Descente du kick : de combien la hauteur tombe au
départ (0 = aucune), Vitesse : à quelle vitesse elle tombe. À 50, chaque son est celui d'origine.

**27/12/2026.** Un Q-Link part de 0 à l'allumage et n'envoie plus rien aux deux bouts : à 0, on ne pouvait pas baisser.
`knobAbs` n'utilise que le mouvement et remet le potard à 64 près des bouts, en renvoyant son CC à la MPC (port Public,
puis Private si elle n'obéit pas, sinon ancienne lecture ; le journal dit lequel marche). Vérifié sur la MPC le 27/12/2026 : le port Public obéit (premier cran = 63), confirmé par Jean-JC. Volume et saturation de tout le kit : seulement
dans ses Réglages. Saturation par son : `soundSat`, ligne `sat <pad> <0..1>` du projet, appliquée avant celle du kit.

## Les projets (19/12/2026)

Bouton **PROJETS** en haut à gauche. Chaque morceau est un fichier texte dans `/data/mpcseq/Projets/<nom>.mpcseq`
(sur le Mac : `~/Music/MPCSeq/Projets`), enregistré tout seul toutes les 5 secondes s'il a changé, et à la sortie.
Au démarrage, MPCSeq rouvre le dernier projet (`projet-courant.txt`). « Nouveau projet » part d'un morceau vide,
« Copier celui-ci » fait une copie et continue dans la copie (l'original ne bouge plus).

« Séquence 1 », faite avant que la sauvegarde existe, a été récupérée dans la mémoire de MPCSeq en marche
par `tools/rescue.cpp` (lecture seule, sans l'arrêter) ; une copie de secours est dans
`/data/mpcseq/Séquence 1 - sauvetage.mpcseq.bak` et dans `Projets/` sur le Mac.

## Bouton MENU et écran Réglages (19/12/2026)

MENU envoie la note 123 sur le canal 1 du port « MPC Public » (pas sur le port Private comme PLAY / STOP / REC).
Il ouvre l'écran Réglages : MIDI, Samples, Projets, Instruments (une case par piste), vélocité des notes ajoutées
(gardée dans `reglages.cfg`). Un 2e appui revient d'un sous-écran aux Réglages, puis des Réglages à la musique.
En haut : SESSION, ARRANGEMENT, MENU (les onglets SAMPLER et MIDI sont passés dans les Réglages).
Dans le simulateur : touche Échap. Prochaines étapes « comme JossLink » : mode Song, fichiers JossLink, setlists,
32 instruments et kits, sortie MIDI vers une boîte à rythme, piste audio, synthé du clavier façon JP-8000, master.

## MIDI par piste (20/12/2026)

Comme dans JossLink, chaque piste a son **entrée** (appareil + canal, ou « Toutes les entrées ») et sa **sortie** (appareil + canal), plus « Son : interne / MIDI / les deux ». Écran : MENU → MIDI, onglet **Pistes** (onglet **Footswitchs** à côté).

- Appareils trouvés seuls, branchements à chaud compris (nouvelle recherche toutes les 2 s) : prises DIN « MIDI A / B (prise DIN) » (hw:1,0,2-3) et tout appareil USB (« Minilab3 MIDI (USB) »…). Les ports Public/Private (pads, boutons) restent à part.
- Les réglages gardent le **nom** de l'appareil : débranché, la piste repasse au son interne ; rebranché, elle le retrouve.
- Drums / Percus envoient et reçoivent des notes General MIDI (kick 36, snare 38…) ; sinon do1 (36) = pad 1.
- Sortie : file sans verrou remplie par le moteur, vidée chaque milliseconde par un fil d'envoi (frappes de batterie relâchées 30 ms après) ; « tout couper » en quittant.
- midi.cfg : lignes `route` / `routeIn` / `routeOut` ; l'ancien format (modes clavier) est repris automatiquement.
- Lumière du bouton MENU : CC 123 sur « MPC Private » (même numéro que sa note), vérifiée sur la machine le 20/12/2026. Forte dans les Réglages, faible ailleurs.
- Bouton TAP : note 53, canal 1, port Public (le pad 16 a la même note mais sur le canal 10 : les pads ne répondent plus qu'au canal 10). Tap tempo ; sa lumière (CC 53 sur Private) bat la mesure. Vérifié le 20/12/2026.
- Q-Link : on n'applique que le mouvement (écart avec la position d'avant), le réglage part de sa valeur en cours, sans saut. Vérifié par Jean-JC le 20/12/2026.
- Boutons relevés le 20/12/2026 (port Public, canal 1, note-on 127 puis 0) : MAIN = 52, TAP = 53, − = 54, + = 55, appui molette = 111, MENU = 123 ; toucher les Q-Link = notes 84-87. Grosse molette = CC 100 relatif (1 = un cran à droite, 127 = à gauche). Lumière de chaque bouton = CC (même numéro) sur Private.
- MAIN : retour direct à la dernière vue principale (Session ou Arrangement). Molette : cadre jaune sur les éléments de l'écran, appui = toucher, curseurs réglables (cadre turquoise).
- Séquenceur : prendre une note par sa fin = l'allonger ; ailleurs = la déplacer (temps et hauteur, ou autre son pour la batterie).
- UNDO = note 67, SHIFT = note 49 (canal 1, Public). UNDO annule la dernière modification de la musique (notes, clips, réglages, tempo ; 200 étapes), SHIFT + UNDO rétablit. Les muets et les samples ne sont pas dans l'historique.

## Synthé « Analog » à 2 oscillateurs (20/12/2026)

Demandé comme celui de JossLink, dans l'esprit d'un petit synthé portable à 4 voix (core/analog.cpp). Osc 1 : scie, carré (largeur + PWM), triangle, sinus, Supersaw, bruit ; Osc 2 : scie, carré, triangle, sinus, bruit, accord ±24 dt, fin ±50 ct, niveau, sync ou anneau. Filtre bas 24 / bas 12 / haut 12, résonance, suivi du clavier, enveloppe ±. Ampli et filtre ADSR, LFO (triangle, carré, scie, aléatoire) vers hauteur / filtre / forme, portamento, voix poly (6) / mono / unisson, chorus, écho. 16 sons d'usine (« Préréglage »). Réglages en 6 onglets (Filtre, Oscillateurs, Ampli, LFO, Effets, Sons) ; une page de potards par groupe de 4, les potards suivent l'onglet. Les réglages 0 à 4 gardent leur place : les anciens projets se relisent (tools/project_test vérifie que chaque ancienne ligne est gardée). tools/synth_test : niveaux des 16 sons, mono, unisson, relecture.

## Bibliothèque, setlists, arrangement (20/12/2026) — repris de JossLink

- Écran PROJETS = bibliothèque à 3 rubriques (Morceaux, Clips, Setlists) avec dossiers ; nouveau, enregistrer sous, renommer (les setlists suivent), supprimer → <données>/Corbeille (récupérable), le morceau ouvert ne se supprime pas.
- Clavier AZERTY à l'écran (molette utilisable ; clavier de l'ordinateur sur le simulateur), fenêtres de confirmation et de liste (app_dialog.cpp).
- Menu d'un clip : Renommer…, Enregistrer… (Clips/), Charger… (batterie ↔ batterie, mélodique ↔ mélodique).
- Arrangement (mode Song de JossLink) : `arr` dans le projet (absent = vide, anciens fichiers inchangés) ; ligne par scène, blocs ; toucher après la fin = ajouter, autre ligne = remplacer, double = supprimer, appui long = menu ; règle = départ ; PLAY joue le morceau puis s'arrête.
- Setlists : enchaîner oui/non ; à la fin de l'arrangement le morceau suivant se charge (et part si enchaîné) ; ◀ / ▶ morceau dans l'Arrangement ; setlist en cours retenue au redémarrage (setlist-courante.txt).
- Tests : tools/library_test.
- Appui long sur un bloc puis glisser : le déplacer (relâché sans bouger : menu). Pas d'action footswitch « morceau suivant » (refusée). Zoom : boutons « Zoom - / + » ou boutons − / + de la MPC dans l'Arrangement (×1,5 par cran).

## Signature rythmique (20/12/2026)

JossLink n'en a pas (grilles de 16 pas). Par morceau : 2/4 à 7/4, 5/8, 6/8, 7/8, 9/8, 11/8, 12/8 ; ligne `sig N D` (absente = 4/4). Toucher la position en haut (sous elle : la signature) pour la choisir. La mesure = N noires ou N croches ; le BPM compte toujours des noires. Changer de signature garde le nombre de mesures de chaque clip. Suivent : lancement des clips à la mesure, métronome (temps fort aigu, noires pointées marquées en x/8 ternaire), grille du séquenceur (N pas, groupés par 4 ou par 6), Session, Arrangement, voyant TAP. Tests dans tools/library_test.

## Effets : Drum Buss et piste master (fait)
- Drum Buss (repris du MasterBus de JossLink) sur la piste Drums seule : Drive, Transients, Damping, Boom (fréq., durée), Dry/Wet, Sortie. Réglé par morceau (lignes `bus n v` du projet, absentes si neutre). Accès : réglages Drums → « Drum Buss… ».
- Piste master sur toute la sortie : compresseur (4:1, anticipation 1 ms) + EQ 3 bandes (120 Hz, 1 kHz, 8 kHz), Dry/Wet, Sortie, réduction de gain affichée. Un réglage global (master.cfg). Accès : MENU → tuile Instruments → « Master ».
- Potards, molette, +/− fonctionnent sur ces écrans ; toucher un réglage active l'effet coupé.

## Dual boot (fait, 19/12/2026)
- Au démarrage, écran « Démarrer sur… » : MPCSeq (par défaut, 6 s) ou logiciel Akai (toucher, ou bouton MENU). MENU → « Passer au logiciel Akai » depuis MPCSeq.
- Fichiers : `systeme/mpcseq.service` et `systeme/acvs-mpcseq.conf`, dans le /etc de la **partition système** (le /etc modifiable, monté sur /data, est branché trop tard pour systemd). Les supprimer = MPC d'origine ; une mise à jour du firmware les efface aussi.
- Filet : MPCSeq qui ne démarre pas, plante ou sort avec le code 42 → le logiciel Akai démarre.
- Mise à jour : `systemctl stop mpcseq`, remplacer le binaire, `systemctl start mpcseq`.

## Sorties audio séparées (fait)
- MENU → Instruments → Sorties : chaque piste va au Master (1-2, par défaut), à 3-4 / 5-6 (stéréo) ou à 3, 4, 5, 6 (mono).
- Une piste sur une sortie séparée quitte le master (compresseur, EQ) ; volume, coupure et Drum Buss restent.
- Réglage de l'appareil (reglages.cfg, lignes `sortie piste n`), pas du morceau. Sur Mac (2 canaux) tout reste au master.
- La carte son et le contrôleur sont trouvés par leur nom (/proc/asound/cards) : un clavier USB branché au démarrage ne décale plus rien.

## Synchro avec AblejossLink — côté MPC (fait)

- `/data/mpcseq/JossLink/` reprend le rangement du téléphone : `Morceaux/<dossier>/*.json`, `Sons/*.flac`, `Setlists/*.json`.
- Au démarrage et à l'ouverture de l'écran Projets, chaque morceau reçoit son projet `Projets/JossLink/<dossier>/<morceau>.mpcseq`. Chaque setlist devient `Setlists/JossLink/<nom>.setlist`.
- Correspondance :
  - une séquence = une scène (clip Drums) ;
  - une ligne jouée = un pad, avec le sample FLAC du morceau. Une ligne sans sample garde le son MPC proche (ride, cowbell…).
- La Session défile quand il y a plus de 6 scènes (jusqu'à 32).
- Aller-retour :
  - un fichier changé par AblejossLink → la batterie est relue (toutes les 5 s, et à l'ouverture) ;
  - une batterie changée sur la MPC → le JSON est réécrit en ne touchant qu'à ce qui a changé (tempo, notes, noms, longueurs, niveaux, arrangement, nouvelles scènes).
  - Percus, Basse et Synthé restent dans le projet MPC.
  - Un fichier changé ailleurs n'est jamais écrasé.
- Piste audio (`audio` du morceau) :
  - jouée en mode morceau, calée sur l'arrangement ;
  - coupable dans l'écran Arrangement ;
  - sortie au choix dans MENU → Sorties (ligne « Audio »).
- Tests : `build/flac_test`, `build/joss_test`.
- Reste : AblejossLink doit voir la MPC comme appareil (SSH), avec la même règle que pour le téléphone : rien d'écrasé sans case cochée.

## Scènes en Session (fait)
- Case « + Scène » après la dernière scène, jusqu'à 24 scènes. Les morceaux JossLink peuvent en avoir jusqu'à 32.
- Glisser de haut en bas fait défiler les scènes, sur la colonne des scènes comme sur les clips. Pour ça, ▶ lance le clip au lever du doigt.
- Appui long sur le numéro d'une scène : supprimer la scène, après confirmation. Les scènes suivantes remontent et l'arrangement suit.
- Côté JossLink, les séquences en trop disparaissent du fichier.

## AblejossLink (fait)
- « Sauvegarder l'appareil » sur une MPC copie tout son travail : Projets, Clips, Setlists, Samples, JossLink et réglages.
- Import d'Ableton : cases Arrangement et / ou Session pour chaque morceau. Les clips de Session deviennent des séquences en plus, hors arrangement.

## Setlist en live (fait)
- Les pads sont communs à toute la setlist : une ligne JossLink a le même pad dans tous les morceaux (joss::padLayout).
- Les niveaux sont aussi communs, gardés dans Setlists/<nom>.niveaux. Un niveau changé dans un morceau est écrit dans tous les morceaux JossLink de la setlist.
- Un bandeau en haut de la Session et de l'Arrangement : ◀ ▶, place, titre, tempo et morceau suivant. Toucher le titre ouvre la grille de tous les morceaux.
- SHIFT + flèches de scène : morceau précédent ou suivant. Pendant que ça joue, le morceau choisi part à la fin de celui en cours.

## À faire

## MAIN, COPY, menu des mesures (fait)
- MAIN : retour à la vue d'avant (Session ou Arrangement) ; déjà dessus, il passe de l'une à l'autre.
- COPY (note 122, confirmée le 20/12/2026) : copie le clip, le bloc ou la mesure choisis ; le toucher suivant colle. SHIFT + COPY = DELETE (UNDO pour annuler). Touche P sur le Mac.
- Séquenceur : appui long sur « Mesure N » → Copier, Coller, Effacer, Dupliquer dans la suivante, Copier sur toutes.

## Banques de pads (fait)
- 64 sons par batterie, en 4 banques de 16. A garde les sons d'origine ; B, C et D sont des pads à samples.
- Boutons Pad Bank et touches F1 à F4 sur le Mac. Les boutons A B C D sont aussi dans le séquenceur ; la banque affichée apparaît dans les réglages et dans l'échantillonneur.
- JossLink : un morceau qui a plus de 16 instruments les répartit sur les banques suivantes. Dans le projet, la ligne « jossbanks 1 » indique que c'est fait.
- Boutons Pad Bank : notes 35 à 38 sur le canal 1, confirmées le 20/12/2026.

## Tempo (fait)
- − / + : un toucher = ±1 ; tenus, le tempo défile (après 0,4 s), plus vite après 1,5 s, de 5 en 5 après 3 s. Limites 40 à 250.
- Double toucher sur la valeur : pavé numérique (le premier chiffre remplace la valeur). Glisser sur la valeur la change toujours.

## Boutons de jeu (fait, notes relevées le 20/12/2026)
- PLAY START (privé 83) : depuis le début. OVERDUB (privé 80) : allumé = ajout ; éteint (au démarrage) = l'enregistrement remplace sous la tête.
- SHIFT + MENU = BROWSE (Projets) ; SHIFT + MAIN = TRACK (réglages de la piste).
- Canal 1 public : NOTE REPEAT 11 (tenu ; SHIFT = LATCH ; − / + changent la grille 1/4 … 1/32), FULL LEVEL 39 (SHIFT = HALF), 16 LEVELS 40, ERASE 9 (tenu + pad).
- Mac : F5 à F10.

## Transport, pédalier, apprentissage MIDI (fait)
- STOP : arrêt sur place (position en jaune) ; PLAY reprend ; 2e STOP : retour au début. PLAY START : depuis le début.
- Footswitchs : nouvelles actions Start, Stop, « Scène n° » (− / + pour choisir la scène).
- Apprentissage MIDI (écran MIDI → « Apprendre MIDI ») : commandes encadrées en bleu ; toucher, puis CC ou note d'un appareil.
  Cibles : potentiomètres et réglages (piste ou bus précis), mute, clip, scène, Play/Stop/REC/Métro, tempo (40-250).
  Réglage : suit le CC ; une note le fait basculer. Les autres : à l'appui (note, ou CC qui passe 64).
  Projet : lignes « midimap kind canal n° cible a b c nom » ; « Tous les projets » : lignes « map » de midi.cfg.

## Écran concert (fait)
- SHIFT + TAP (avec ou sans setlist), ou « Concert » dans la grille des morceaux. MAIN ou MENU : retour.
- Setlist, tempo, lecture ; morceau en cours en gros ; mode Session / Arrangement (toucher pour changer) ; liste (toucher : charger, ou « ensuite » en lecture).
- En bas, les trois musiciens de l'écran secret (drawBand), à la croche au tempo réglé, calés sur les temps en lecture.
- Transport, pads, footswitchs et attributions MIDI marchent toujours.
- Liste des morceaux à gauche, qui défile (molette : cadre bleu, appui : choisir). À droite : scènes du morceau (Session, celle qui joue en brillance) ou l'arrangement sur une ligne avec le curseur. Les musiciens, sans mur, serrés en bas à droite, ne jouent que pendant la lecture.

## Batterie polyphonique (fait)
- Un sample relancé laisse sonner les coups précédents : jusqu'à 4 voix par son (6 places, le plus ancien s'efface en 6 ms au-delà). Le charley fermé coupe toujours l'ouvert. Les sons synthétisés restent à une voix.

## Protection des morceaux JossLink (fait)
- Bug corrigé : un nouveau projet (ou une copie) gardait le lien JossLink du morceau ouvert et écrasait son fichier (Utopie le 20/12). Nouveau projet et copie n'ont plus de lien ; à l'ouverture, un projet lié au fichier d'un autre perd ce lien.
- Fichier reçu qui ferait perdre l'arrangement ou plus de la moitié des notes : la MPC demande (Garder / Remplacer) ; « Remplacer » garde l'ancien projet dans <données>/Sauvegardes.
- La MPC qui écrit une telle perte dans le fichier JossLink : l'ancien fichier est gardé dans Sauvegardes.
- Écran concert : toucher le nom de la setlist (▼) pour en charger une autre (à l'arrêt).

## Grilles ternaires (fait côté MPC)
- Chaque clip a sa grille : 1/16 (binaire), 1/8 T (triolets de croches, 3 par temps), 1/16 T (6 par temps), même en 4/4. Bouton violet dans le séquenceur (les notes vont sur la case la plus proche ; UNDO pour revenir). Enregistrement et peinture suivent la grille du clip.
- Projet : ligne « grid 32 / 16 » après « clip ». JossLink : « beat » (3, 4 ou 6) dans chaque séquence, lu et écrit.

## Vélocité comme Ableton (fait)
- Batterie : volume = 0,179 dB par cran de vélocité (mesuré sur un snare d'Ableton, vélocités 100 → 1) ; 127 = 0 dB, 100 = −4,8 dB, 1 = −22,5 dB. Avant : vélocité/127 (−42 dB pour 1). Le MIDI sortant garde la vélocité brute.

## Piste audio en vue Arrangement (21 déc. 2026)
- Piste audio plus haute (66 px), avec la forme d'onde de chaque son ; les scènes passent à 70 px.
- Glisser un son le déplace, calé sur la double croche, le temps ou la mesure selon le zoom ; le toucher ouvre son menu (mesure / temps / double croche, niveau du son, retirer).
- À gauche : « Son + » pose un son, − / + règle le niveau de toute la piste (1 dB par appui, -40 à +12).
- Bouton « Enregistrer » : sauvegarde tout de suite (et renvoie le morceau à JossLink).

## Échanges JossLink corrigés (27 déc. 2026)
- Le niveau de toute la piste audio est écrit dans le morceau JossLink (`audioLevel`).
- Changer la grille d'un clip Drums recale aussi, dans le fichier, la basse et le synthé du téléphone (`bass`, `synth`) et les lignes sans pad ; question avant, copie du fichier dans Sauvegardes (« avant grille »).
- Grille de 12 pas par temps (`beat` 12) lue et réécrite. Au plus 64 pas par séquence JossLink : longueurs et grilles trop longues refusées.

## Nom du morceau et batterie d'un autre morceau (27 déc. 2026)

- Le bandeau de setlist et l'écran concert affichent le morceau réellement ouvert. Avant, ils affichaient la place
  dans la setlist : un morceau ouvert ou créé depuis PROJETS gardait le nom du précédent. Un morceau de la setlist
  ouvert par PROJETS reprend sa place ; un morceau qui n'en fait pas partie est marqué « Hors setlist ».
- Réglages Drums → « Batterie d'un autre morceau… » (`App::pickKit`, `App::copyKitFrom`) : samples, niveaux,
  réglages des sons, volume, saturation et Drum Buss. Clips, tempo et autres pistes intacts. Pas annulable par UNDO
  (confirmation si la batterie a déjà été réglée). Refusé sur un morceau JossLink : ses sons viennent d'AblejossLink.
- Quelques pads seulement (`core/app_kit.cpp`, écran `V_KIT`) : après le choix du morceau, ses sons à gauche, les pads
  du morceau ouvert à droite. Toucher un son (il s'écoute), puis le pad qui le reçoit : sample, niveau et réglages du
  son. « Remettre d'origine », « Annuler le dernier », « Prendre tous les sons » (toute la batterie, comme ci-dessus).

## Changer les samples pad par pad (27 déc. 2026)

- Réglages Drums et Percus : les 16 pads de la banque remplacent la liste des niveaux (le niveau reste au potard).
  Toucher un pad ouvre le choix du sample (`core/app_smp.cpp`, écran `V_SMP`).
- Endroits : Sons JossLink, Mes samples, Carte SD Akai (`/sdcard`), clés et disques USB. Dossiers, recherche par mots
  dans le dossier et ses sous-dossiers, écoute au toucher, « Mettre sur le pad ». WAV et FLAC, 40 Mo au plus.
- Disques Linux (ext4) non proposés : les ouvrir puis les fermer déclenche une alerte du noyau.
- Un sample pris hors de `/data/mpcseq` est copié dans `Samples/` (jamais deux fois le même). Rien n'est écrit ailleurs :
  les clés sont montées en lecture seule dans `/run/josslink-usb`, et démontées en quittant l'écran (`struct Usb`, main.cpp).
- Morceau JossLink : le choix est gardé dans le projet (`jossown <ligne> <chemin>`) et passe avant le fichier JossLink
  quand il est relu. Le téléphone ne reçoit pas ce sample.

## Catalogue des samples, étape 1 (27 déc. 2026)

- `core/catalog.cpp` : un fil de fond (priorité minimale) parcourt Sons JossLink, Mes samples et la carte SD Akai, puis
  mesure chaque fichier une seule fois. Il attend dès que la MPC joue ou enregistre. Résultats : `/data/mpcseq/catalogue.txt`.
- Instrument et style : lus dans le nom, puis les dossiers (`classify`). Puissance, couleur, durée, attaque : mesurées sur
  les 3 premières secondes (`analyze`). Écartés : « [Previews] », copies (même nom et même taille), plus de 60 s.
- Écran « Catalogue » du choix de sample : filtres (chacun garde un tiers des sons trouvés), ordre, mots, et
  « Sons proches » (`distance` : spectre, forme, attaque, durée ; pas la puissance). L'instrument suit le pad.
- Les clés USB ne sont pas cataloguées ; « Sons proches » marche quand même à partir d'un de leurs sons.
- Étape 2 prévue : étiquettes d'IA calculées sur le Mac et ajoutées au même catalogue.

## Refonte de l'interface (à partir du 27 déc. 2026)

Règle : chaque modification est proposée avec une maquette (`maquettes/`), puis faite après l'accord de Jean-JC.

1. **Nouveau MENU (fait)** : colonne de sections à gauche (`app_menu.cpp`, `openSection`). Setlist (`app_menu_set.cpp`),
   Morceaux (bouton PROJETS, `app_library.cpp`), Instruments, Samples, MIDI, Audio (`app_outs.cpp`), Système.
   Vélocité des notes posées : une par piste (`noteVel`, ligne `velocites` de reglages.cfg ; l'ancienne `velocite` est relue).
   Plus de passage à Akai dans le menu : il se choisit à l'allumage. Une setlist modifiée ailleurs entre-temps n'est jamais écrasée (`setFresh`).
2. Mixeur · 3. Session (mêmes gestes partout) · 4. Instruments et effets en bas de l'écran · 5. Barre du haut · 6. Samples et MIDI : à proposer.

## Basse : une voix et slide (27 déc. 2026)

- Une seule note à la fois : `bassFit` (song.cpp) raccourcit la note recouverte dès qu'on pose, déplace, allonge, enregistre ou colle.
  Rien n'est modifié à l'ouverture d'un morceau : les anciens recouvrements sont montrés et joués coupés (`bassLen`).
- Slide : se touche sous toute la note. Notes séparées de moins d'un pas : liées. Plus loin : silence gardé, la suivante attaque en glissant.
  « Glissé » sur Aucun = pas de glissé : un message le dit quand on pose un slide.
- En direct, pads et clavier : une note jouée pendant qu'une autre est tenue glisse, et pose un slide à l'enregistrement (`bassPress`, `bassRelease`).
- Accent : relance le filtre même sur une note liée par un slide, et garde le « Déclin » réglé.

## Scènes en couleur, enchaînements, UNDO des samples (27 déc. 2026)

- Couleur d'une scène : `App::sceneColor`, la même en Session, Arrangement et concert.
- Enchaînement (comme JossLink) : `Song::sceneRepeat` (0 = en boucle) et `sceneFollow` (-1 = Stop) ; ligne `follow` du projet, absente = en boucle.
  Lus et écrits dans les fichiers JossLink (`repeat`, `follow`). Projet d'avant : relus une fois (`jossfollow 1`).
  Moteur : `chainStep`. Un clip lancé à la main arrête l'enchaînement ; REC garde la scène en boucle (`holdChain`) ; ignoré dans l'arrangement.
  Écran : appui long sur le numéro d'une scène → `sceneMenu` → `askFollow`.
- UNDO / REDO : un état = le texte du morceau + les samples des pads et du Synthé (`UndoState`), 100 Mo de samples gardés au plus.
  Les boutons Annuler / Rétablir des écrans de samples utilisent le même historique.

## Enregistrement plus clair (27 déc. 2026, `app_rec.cpp`)

- REC allumé : bandeau rouge en Session et en Arrangement (à la place de celui de la setlist) avec la piste, la scène, le clip,
  et l'état : PRÊT (à l'arrêt), ATTEND (le clip visé ne joue pas encore), ENREGISTRE (mesure en cours). Boutons Ajoute / Remplace = touche OVERDUB.
- Session : clip visé et sa piste encadrés en rouge ; une autre piste jouée au clavier MIDI l'est aussi pendant 4 s.
- Séquenceur : titre du clip en rouge avec l'état. Partout : trait rouge sous la barre du haut.

## Une setlist OU un morceau seul (27 déc. 2026, maquette `maquettes/ouvert.png`)

- Règle : `slActive` ⇒ le morceau ouvert est `slLive.songs[slIdx]` (`syncSetlistIndex` ferme la setlist sinon). Plus de « Hors setlist ».
- MENU → Ouvert (`app_menu_set.cpp`) : la setlist et ses morceaux, ou le morceau seul. MENU → Ouvrir et PROJETS (`app_library.cpp`) :
  Setlists, Morceaux (tous, sans dossiers, avec leurs setlists), Clips.
- Ouvrir ou créer un morceau ferme la setlist (`openAlone`, `newProject`). Un morceau n'entre dans une setlist que depuis elle,
  une seule fois (`pickSong`). Le morceau ouvert ne peut pas en être retiré. Partagé : « aussi dans… », et « copie à part » (`separateCopy`).
- Les nouveaux morceaux et les copies vont à la racine de Projets. Une copie n'écrase jamais un morceau existant.
- Morceaux JossLink : se renomment dans AblejossLink ; supprimés, leur fichier part aussi à la Corbeille (sinon ils revenaient).

## Noms des samples, entrée LINE IN (27 déc. 2026)

- `soundTitle()` (sample.cpp) : nom montré d'un son, sans le nom du morceau que les anciens envois mettaient devant
  (« 03_Utopie - Kick.flac » → « Kick »). Le même son envoyé avec plusieurs morceaux n'a qu'une ligne. Fichiers non renommés.
- AblejossLink (`Sounds.java`) : un son garde son nom d'Ableton et sert à tous les morceaux. Un nom = un seul son :
  un autre son du même nom devient « Kick 2 », à la conversion, à l'envoi et à la réception. Rien n'est remplacé.
- LINE IN : l'entrée ALSA doit être lancée par `snd_pcm_start` (lectures plus petites que le tampon).

## Sampleur : zoom, fondus, Warp (27 déc. 2026)

- Zoom : `viewA` / `viewN`, touches Début, Fin, -, +, Tout, et la bande du sample entier. Potards : début, fin, fondu d'entrée, fondu de sortie (un cran = un pixel).
- Fondus : montrés et entendus tout de suite, écrits dans le fichier avec « Appliquer » (`trimSample`), comme la coupe.
- Warp (`stretchSample`, WSOLA) : durée de la partie choisie, de 1/4 à 4 fois, hauteur inchangée ; durées calées sur le tempo du morceau.
- Annulation : 30 étapes (`smpUndo` / `smpRedo`), bouton Annuler ou UNDO / SHIFT + UNDO de la MPC dans le sampleur.
- Original : copie exacte du fichier dans `.originaux` (même dossier) avant la première modification, jamais réécrite ; « Revenir à l'original ».
- « Sauver sous… » : nom, puis catégorie = instrument du catalogue. Fichier dans `Samples/<catégorie>/` ; ce dossier passe avant le nom dans `cat::classify`.
- SHIFT + TAP : toujours l'écran concert (l'image des trois punks en plein écran n'existe plus ; ses fichiers restent dans `punks/` sur la MPC).
- « Effacer » (éditeur) demande confirmation, une étape d'annulation à part.

## Jeu « Josskanoïd » (d'abord « Acide cosmique ») (27 déc. 2026)

- MENU → Système → « Jouer à Josskanoïd ». Casse-briques (`arcade.cpp`), musique et bruitages calculés sans fichier (`arcade_sound.cpp`),
  lien avec l'application (`app_game.cpp`). Basse et batterie tirées au hasard : elles évoluent toutes les 2 mesures, changent toutes les 8 et à chaque niveau.
- À l'ouverture : lecture en pause (PLAY la reprend après), REC éteint. Pendant la partie, aucune commande ni note MIDI n'atteint le morceau.
- Son : `Engine::extra`, ajouté à la sortie générale après le Master. Instruments à part, ceux du morceau ne sont pas touchés.
- Raquette : boutons seulement (potard 1, molette, − / + tenus), ni doigt ni pads. Pads : lancer la balle, puis tirer, seulement avec le bonus LASER ou en mode JOSS (pad tenu : rafale). Potards 2 à 4 : filtre, résonance, déclin. Record dans `jeu.cfg`.
- Musique : lo-fi, sombre et vide (86 à 112 BPM). 2 à 4 notes de basse par mesure (basse acide + sinus, saturés ensemble), batterie très sèche,
  aucune réverbe ni écho, couleur 16 kHz / peu de bits. Une note change toutes les 4 mesures, tout change toutes les 16. Niveaux : `bassGain`, `drumGain`.
- Deux styles tirés au hasard, qui alternent (à chaque niveau, ou bouton « Autre musique ») : le lo-fi ci-dessus, et du hardcore à 200 BPM
  (`hardLine`, `hardDrums`, kick saturé `GABBER`, relance toutes les 8 mesures).
- Voix (`arcade_voice.cpp`) : synthétiseur de parole lo-fi fait maison, phrases écrites en sons + durées (`PHRASES`), voix graves et féminines. Pas de voix enregistrée ni réaliste (choix de Jean-JC).
- Couleurs du logo JossLink. Quatre briques magiques par niveau (J, O, S, S) : les quatre cassées = mode JOSS (14 s : raquette large, lasers, trois balles, points doublés).

## Arrangement à beaucoup de scènes, Enregistrer en Session (27 déc. 2026)
- Plus de 8 scènes : la ligne de la scène choisie fait 100 px, les autres se partagent le reste (`Rows` dans app_arrange.cpp). Choisir : toucher ou glisser à gauche, toucher une ligne fine, ou boutons de scène.
- Une ligne fine touchée grandit seulement ; on pose, remplace et supprime sur la grande ligne (cases grises numérotées, « + » au bout). Jusqu'à 8 scènes : comme avant.
- « + Toutes les scènes » retiré. « Enregistrer » aussi en Session, dans le bandeau à côté de « Ouvrir… » (`saveButton`).

## Slide gardé au changement de scène (28 déc. 2026)
- `Engine::toScene` (arrangement, enchaînement) coupait la basse : le slide de la dernière note se perdait. Slide en attente → la basse n'est plus coupée et glisse vers la première note de la scène suivante (même si sa note finit moins d'un pas avant).

## Master et Drum Buss : « Coupé / Actif » en haut de l'écran (28 déc. 2026)
- Il coupe tout le traitement : sorti des onglets et des pages de potards, toujours visible à côté du titre (`busSwitch`). Toucher un réglage l'active, comme avant.

## Transposition des clips de basse et de synthé (28 déc. 2026)
- Séquenceur, en bas à droite : − / valeur / + (demi-tons, SHIFT = octave, ±24 ; toucher la valeur = 0) et « Consolide ». Propre à chaque clip (`Clip::transpose`), appliquée à la lecture : `Clip::heard(n)`. Les notes écrites ne bougent pas ; la colonne de gauche montre dessous la note entendue.
- Consolide : réécrit les notes telles qu'on les entend, transposition à 0, UNDO en une étape. Refus si une note sortirait de la grille.
- Enregistrer dans un clip transposé : la note est écrite pour rejouer la hauteur du pad. Copier une mesure garde ce qu'on entend. En Session : « 1 mes. +2 ».
- Fichiers : ligne `transpose N` après `clip` (absente si 0) ; les anciens morceaux se chargent comme avant.

## Note de concert par morceau (28 déc. 2026)
- Écran concert, sous le mode : cadre doré avec la note du morceau (« Morceau en E, penser au kazoo ») ; toucher pour l'écrire, texte vide = effacée. 80 caractères environ. Pas pendant qu'un arrangement joue.
- `Song::memo`, ligne `memo …` du projet (absente si vide) ; hors UNDO. Clavier : virgule à la place de _, et avec Maj + / # ! ? La liste passe de 14 à 12 lignes visibles.

## DrumSet : une batterie dans un .zip (28 déc. 2026)
- AblejossLink, « Importer un DrumSet… » (`DrumSet.java`, `PrepDrumSet.java`) : sons `PAD1_Nom.wav` à `PAD32_…`, correspondance ancien instrument → pad pour toute la setlist, morceaux cochés seulement, sauvegarde avant.
- Le pad voyage dans le nom du son (« MonSet - PAD05_Clap.flac »), donc rien de nouveau dans le format des morceaux. `drumSetPad()` (`sample.cpp`) le lit ; à garder d'accord avec `DrumSet.java`.
- MPC : un son de DrumSet va sur son pad, joué ou non. À l'arrivée d'un nouveau DrumSet (`Song::jossSet`), les samples et réglages de pads mis à la main sont remis à zéro (copie du projet dans `Sauvegardes`, « avant DrumSet ») et les volumes de la setlist repartent des morceaux (`set …` dans le fichier `.niveaux`).

## Créer un DrumSet sur la MPC (28 déc. 2026)
- MENU → Samples → « Créer un DrumSet » (`app_dset.cpp`) : 32 pads (banques A et B), vides ou remplis avec la batterie du morceau ouvert. Un fichier par set, `/data/mpcseq/DrumSets/<Nom>.zip`, enregistré tout seul après chaque changement et en quittant l'écran.
- `drumset.cpp` : .zip sans compression, sons `PAD5_Nom.wav` en 24 bits ; à garder d'accord avec `DrumSet.java`. Un .zip fait ailleurs (compressé, MP3) n'est pas ouvert, pour ne rien en perdre.
- Depuis un morceau (`fromSong`) : un sample sans réglage est copié tel quel ; un pad réglé, saturé ou un son d'origine est calculé comme on l'entend. Niveaux des pads compris. Les sons d'origine ne sont pris que s'ils sont joués dans un clip, ou si la batterie n'a aucun sample. Drum Buss non compris.
- Choix des sons : l'écran des samples (`smpSet`). Pendant ce temps les pads jouent le set (`Engine::setKit`) ; ni pads ni potards ne touchent au morceau. UNDO agit sur le set.
- « Mettre dans ce morceau… » (projets de la MPC seulement) : sons copiés dans `Samples/DrumSets/<Nom>/`, jamais remplacés ; une étape d'UNDO. Un morceau JossLink passe par AblejossLink.
- Réglages Drums → « Batterie d'un DrumSet… » (`pickDrumSet`), sous « Batterie d'un autre morceau… » : la même chose sans quitter les réglages ; confirmation seulement si la batterie a déjà des samples. Les sons d'un DrumSet précédent s'en vont, les autres pads restent.
- Noms standard : chaque pad d'un DrumSet montre l'instrument General MIDI attendu (`DrumKit::standardName` : banque A = la piste Drums, banque B = notes 52 à 67). Simple aide : tout son va sur tout pad ; sur un pad vide, le catalogue s'ouvre sur cet instrument.
- Choix d'un sample → « Mes DrumSets » : les sets comme des dossiers, recherche dans tous les sets. Pour un morceau, le son pris est copié dans `Samples` ; pour un autre set, il va dans son .zip.
- AblejossLink, « Importer un DrumSet… » → « Un DrumSet créé sur la MPC… » : lit la liste et le fichier par SSH, puis comme un .zip de l'ordinateur. « Sauvegarder l'appareil » emporte `DrumSets`.

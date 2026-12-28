# Josslink_MPC

**Un séquenceur qui remplace le logiciel d'origine de la MPC Live (1re génération).** Pensé comme Ableton Live (vue Session, vue Arrangement), en français, sans aucune dépendance. Il s'installe à côté du logiciel Akai : on choisit à l'allumage.

C'est le petit frère de [JossLink](https://github.com/Jean-Christophe79/JossLink) (Android) et il lit les morceaux préparés par [AblejossLink](https://github.com/Jean-Christophe79/AblejossLink) depuis Ableton Live. Sur la machine, il s'appelle simplement « JossLink » ; dans le code, son nom interne est `mpcseq`.

*English below.*

![Vue Session](docs/images/session.png)

## Fonctions

- **Session** : 4 pistes (Drums, Percus, Basse, Synthé), clips et scènes, enchaînement automatique des scènes.
- **Arrangement** : les scènes mises bout à bout, avec une piste audio en parallèle.
- **Séquenceur** au doigt : vélocité, grilles binaires et ternaires, accent et slide de la basse, transposition par clip et bouton « Consolide ».
- **Sons calculés** : batterie analogique, percussions latines, basse acide, synthé à deux oscillateurs, piano électrique, orgue, cordes.
- **Samples** : 64 pads par batterie, enregistrement par l'entrée ligne, zoom, fondus, étirement, catalogue avec recherche de sons proches.
- **Mixage** : Drum Buss, master (compresseur et EQ), sorties séparées.
- **MIDI** : entrée et sortie par piste, pédalier, apprentissage.
- **Concert** : setlists, écran épuré avec une note par morceau, et trois musiciens qui jouent.
- **Josskanoïd**, un casse-briques avec sa musique, parce que.

| Séquenceur | Arrangement | Concert |
|---|---|---|
| ![Séquenceur](docs/images/sequenceur.png) | ![Arrangement](docs/images/arrangement.png) | ![Concert](docs/images/concert.png) |

## Installer sur la MPC

Le guide complet : **[docs/INSTALLATION.md](docs/INSTALLATION.md)**. Il faut un firmware avec SSH, qui n'est pas distribué ici : son contenu appartient à inMusic. [firmware/README.md](firmware/README.md) dit où le trouver et comment le vérifier.

Testé sur une seule machine, en firmware 3.7.0. À tes risques.

## Essayer sur un Mac, sans MPC

Le simulateur affiche l'écran de la MPC et ses pads. Il faut seulement les outils de développement d'Apple.

```bash
./build_mac.sh
```

```bash
open build/MPCSeq.app
```

Les morceaux vont dans `~/Music/MPCSeq`.

## Organisation du code

| Dossier | Contenu |
|---|---|
| `core/` | Tout le logiciel : séquenceur, sons, écrans dessinés pixel par pixel. Commun au Mac et à la MPC |
| `platform/mpc/` | Écran, tactile, pads, boutons, son et MIDI de la MPC |
| `platform/mac/` | Le simulateur |
| `systeme/` | Les deux fichiers du choix au démarrage |
| `tools/` | Tests, et outils de lecture et de comparaison des images Akai |
| `FEUILLE_DE_ROUTE.md` | Journal de développement : relevés sur la machine (notes des boutons, écran, son) et choix faits |

Les tests sont compilés par `build_mac.sh`. `joss_test` et `project_test` demandent des morceaux personnels, absents du dépôt.

## Merci

[TheKikGen](https://github.com/TheKikGen/MPC-LiveXplore), pour l'exploration de la MPC et le format de ses mises à jour, [bonsaipanda](https://github.com/bonsaipanda/MPC-Force-SSH-Firmwares), pour l'image 3.7.0, et [MPC Live Internals](https://niklasnisbeth.gitlab.io/mpc-internals/).

## Licence

[MIT](LICENSE). Projet indépendant, sans lien avec Akai Professional ni inMusic. Akai et MPC sont leurs marques ; Ableton Live est celle d'Ableton AG.

---

## English

**A sequencer that replaces the stock software on the first-generation Akai MPC Live.** Session and arrangement views in the spirit of Ableton Live, synthesized drums, percussion, bass and synth, sampler, setlists, MIDI. C++17, no dependencies, French interface. It installs alongside the Akai software and you choose at power-on.

The installation guide ([docs/INSTALLATION.md](docs/INSTALLATION.md), in French) needs an SSH-enabled firmware, which is **not** distributed here because its content belongs to inMusic; [firmware/README.md](firmware/README.md) links to it. Tested on a single unit running 3.7.0. Use at your own risk. `./build_mac.sh` builds a simulator for macOS.

MIT license. Not affiliated with Akai Professional or inMusic.

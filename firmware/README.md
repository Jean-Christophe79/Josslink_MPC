# Firmware

**Aucun firmware n'est distribué ici.** Les images de mise à jour de la MPC, officielles ou modifiées, contiennent le logiciel d'Akai, © inMusic : elles se prennent chez ceux qui les publient.

| Image | Où la trouver |
|---|---|
| `MPC-3.7.0-Gen1-mouse-ssh-update.img` (3.7.0 avec SSH) | [bonsaipanda/MPC-Force-SSH-Firmwares](https://github.com/bonsaipanda/MPC-Force-SSH-Firmwares), qui explique aussi comment la fabriquer soi-même |
| `MPC-3.7.0-Gen1-update.img` (officielle) | site d'Akai ; sur Mac, l'image est dans l'application de mise à jour : `Contents/Resources/Update.img` |

- `SHA256.txt` : empreintes des deux images qui ont servi ici.
- `comparaison_3.7.0.txt` : les différences entre les deux, fichier par fichier. Seuls SSH et le pointeur de souris changent.

## Vérifier une image avant de l'installer

Mettre les deux images dans ce dossier, puis :

```bash
cd firmware
shasum -a 256 -c SHA256.txt
python3 ../tools/akai_img.py extract MPC-3.7.0-Gen1-update.img officielle.ext4
python3 ../tools/akai_img.py extract MPC-3.7.0-Gen1-mouse-ssh-update.img ssh.ext4
python3 ../tools/ext4_diff.py diff officielle.ext4 ssh.ext4
```

Le résultat doit être celui de `comparaison_3.7.0.txt`.

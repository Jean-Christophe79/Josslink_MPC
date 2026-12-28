# Installer Josslink_MPC sur une MPC Live

Testé sur **une seule machine : une MPC Live 1re génération, firmware 3.7.0**. Sur un autre modèle ou un autre firmware, rien n'est garanti.

> **À lire avant.** Installer un firmware modifié peut faire perdre la garantie et, si l'installation se passe mal, bloquer la machine. Tu le fais à tes risques. Sauvegarde d'abord tes projets et tes samples sur un disque, et ne te lance pas la veille d'un concert.

Le logiciel d'Akai reste installé : à chaque allumage, un écran propose JossLink ou Akai.

## Ce qu'il faut

- une MPC Live (1re génération) en 3.7.0, reliée au réseau de la maison ;
- une clé USB en FAT32 ;
- un ordinateur avec `ssh`. Les scripts de compilation sont faits pour un Mac Apple Silicon.

## 1. Ouvrir l'accès SSH

1. Récupère l'image 3.7.0 avec SSH et vérifie-la : voir [firmware/README.md](../firmware/README.md).
2. Copie-la à la racine de la clé USB.
3. Sur la MPC : Preferences → mise à jour → « USB Drive Update ».
4. Une fois la MPC redémarrée, connecte-toi. Son adresse est dans ses réglages réseau ; elle s'annonce aussi sous le nom `mpc-live`.

```bash
ssh root@ADRESSE_DE_LA_MPC
```

## 2. Protéger l'accès (important)

Avec cette image, **n'importe qui sur le même réseau peut entrer en administrateur, sans mot de passe**. Ne branche pas la MPC sur un réseau public (salle, café, partage de connexion) avant d'avoir fait ceci.

Sur l'ordinateur, crée une clé, puis envoie-la :

```bash
ssh-keygen -t ed25519 -f ~/.ssh/mpcseq_ed25519
```

```bash
ssh root@ADRESSE_DE_LA_MPC 'cat > /etc/ssh/authorized_keys_root && chmod 600 /etc/ssh/authorized_keys_root' < ~/.ssh/mpcseq_ed25519.pub
```

Sur la MPC, déclare la clé et redémarre SSH :

```bash
cp /etc/ssh/sshd_config /etc/ssh/sshd_config.origine
sed -i 's|^AuthorizedKeysFile.*|AuthorizedKeysFile .ssh/authorized_keys /etc/ssh/authorized_keys_%u|' /etc/ssh/sshd_config
/usr/sbin/sshd -t && systemctl restart sshd
```

**Garde cette fenêtre ouverte** et vérifie dans une autre que la clé est bien acceptée. L'option `PreferredAuthentications` est indispensable : sans elle, l'entrée sans mot de passe ferait croire que la clé marche.

```bash
ssh -v -i ~/.ssh/mpcseq_ed25519 -o IdentitiesOnly=yes -o PreferredAuthentications=publickey root@ADRESSE_DE_LA_MPC true 2>&1 | grep -E "Server accepts key|Authenticated"
```

La réponse doit contenir « Server accepts key » **et** « using "publickey" ». Si elle dit « using "none" », la clé n'a pas servi : ne va pas plus loin. Sinon, ferme l'accès sans mot de passe, sur la MPC :

```bash
sed -i 's|^PermitEmptyPasswords.*|PermitEmptyPasswords no|; s|^PasswordAuthentication.*|PasswordAuthentication no|; s|^PermitRootLogin.*|PermitRootLogin prohibit-password|' /etc/ssh/sshd_config
/usr/sbin/sshd -t && systemctl restart sshd
```

Contrôle enfin que la porte est fermée. Cette commande doit répondre « Permission denied » :

```bash
ssh -o PubkeyAuthentication=no -o PreferredAuthentications=none root@ADRESSE_DE_LA_MPC true
```

**Refais ce dernier contrôle après un redémarrage, et de temps en temps.** Le `/etc` de la MPC est une couche posée sur la partition `/data` ; sur la machine de test, ces réglages ont disparu une fois sans raison connue, et l'accès s'est rouvert.

## 3. Compiler

Le compilateur est [Zig 0.17.1](https://ziglang.org/download/). Décompresse-le dans `toolchain/`, puis :

```bash
./build_mpc.sh
```

Il peut aussi être ailleurs : `ZIG=/chemin/vers/zig ./build_mpc.sh`. Le programme est `build/mpc/mpcseq`, sans rien d'autre à copier.

## 4. Copier et essayer, sans rien installer

```bash
ssh -i ~/.ssh/mpcseq_ed25519 root@ADRESSE_DE_LA_MPC 'mkdir -p /data/mpcseq && cat > /data/mpcseq/mpcseq && chmod 755 /data/mpcseq/mpcseq' < build/mpc/mpcseq
```

Puis, sur la MPC, arrête le logiciel Akai et lance JossLink :

```bash
systemctl stop acvs
cd /data/mpcseq && setsid ./mpcseq > log.txt 2>&1 < /dev/null &
```

Écran, tactile, pads et son doivent marcher. Pour revenir à Akai, éteins et rallume : rien n'est encore permanent.

## 5. Choisir au démarrage (JossLink ou Akai)

Deux petits fichiers suffisent : `systeme/mpcseq.service` et `systeme/acvs-mpcseq.conf`. Ils vont dans le `/etc` de la **partition système**, car celui qu'on voit d'habitude est monté trop tard pour être lu au démarrage. Cette partition est en lecture seule ; on l'ouvre juste le temps de la copie.

Depuis l'ordinateur :

```bash
ssh -i ~/.ssh/mpcseq_ed25519 root@ADRESSE_DE_LA_MPC 'cat > /tmp/mpcseq.service' < systeme/mpcseq.service
```

```bash
ssh -i ~/.ssh/mpcseq_ed25519 root@ADRESSE_DE_LA_MPC 'cat > /tmp/acvs-mpcseq.conf' < systeme/acvs-mpcseq.conf
```

Sur la MPC, une ligne après l'autre, en s'arrêtant à la première erreur :

```bash
mkdir -p /tmp/racine && mount --bind / /tmp/racine
mount -o remount,rw /
mount -o remount,bind,rw /tmp/racine
R=/tmp/racine/etc/systemd/system
cp /tmp/mpcseq.service $R/mpcseq.service
mkdir -p $R/acvs.service.d && cp /tmp/acvs-mpcseq.conf $R/acvs.service.d/mpcseq.conf
ln -sf ../mpcseq.service $R/multi-user.target.wants/mpcseq.service
sync
umount /tmp/racine
mount -o remount,ro /
```

Vérifie que `grep " / " /proc/mounts` montre bien `ro`, puis redémarre. L'écran « Démarrer sur… » lance JossLink au bout de 6 secondes ; touche Akai (ou MENU) pour l'autre.

**Filet de sécurité** : si JossLink ne démarre pas ou plante, le logiciel Akai démarre à sa place.

## Mettre à jour

Copie d'abord le nouveau programme à côté de l'ancien :

```bash
ssh -i ~/.ssh/mpcseq_ed25519 root@ADRESSE_DE_LA_MPC 'cat > /data/mpcseq/mpcseq.new && chmod 755 /data/mpcseq/mpcseq.new' < build/mpc/mpcseq
```

Puis, sur la MPC, quand rien ne joue :

```bash
cd /data/mpcseq && cp -r Projets Projets.sauvegarde
systemctl stop mpcseq
cp mpcseq mpcseq.precedent && mv mpcseq.new mpcseq
systemctl start mpcseq
```

## Où sont les morceaux

Tout est dans `/data/mpcseq` : `Projets`, `Clips`, `Setlists`, `Samples`, `JossLink`. JossLink n'écrit rien dans les projets ni sur la carte SD d'Akai. Sauvegarde ce dossier avant une mise à jour du firmware.

## Tout enlever

Sauvegarde tes morceaux, puis réinstalle la mise à jour officielle d'Akai : elle remplace la partition système, donc le choix au démarrage et SSH disparaissent. Il reste `/data/mpcseq`, à supprimer avant si tu veux récupérer la place.

Pour retirer seulement le choix au démarrage, ouvre la partition comme à l'étape 5 et supprime `$R/mpcseq.service`, `$R/multi-user.target.wants/mpcseq.service` et `$R/acvs.service.d`.

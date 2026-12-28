#!/usr/bin/env python3
"""Lecteur ext4 minimal (lecture seule, sans dépendance) et comparaison de deux images.

Usage :
  ext4_diff.py diff <a.ext4> <b.ext4> [dossier_extraction]
      Liste les fichiers ajoutés, supprimés et modifiés (contenu, droits,
      propriétaire, cible de lien). Avec un dossier, y copie les deux versions
      des fichiers différents (a/… et b/…).
  ext4_diff.py cat <img.ext4> <chemin>
"""
import hashlib
import os
import stat
import struct
import sys


class Ext4:
    def __init__(self, path):
        self.f = open(path, "rb")
        sb = self.read(1024, 1024)
        if struct.unpack_from("<H", sb, 56)[0] != 0xEF53:
            raise SystemExit(f"{path} : pas un système ext2/3/4")
        self.block_size = 1024 << struct.unpack_from("<I", sb, 24)[0]
        self.inodes_per_group = struct.unpack_from("<I", sb, 40)[0]
        self.inode_size = struct.unpack_from("<H", sb, 88)[0]
        incompat = struct.unpack_from("<I", sb, 96)[0]
        self.is64 = bool(incompat & 0x80)
        self.desc_size = struct.unpack_from("<H", sb, 254)[0] if self.is64 else 32
        first_data = struct.unpack_from("<I", sb, 20)[0]
        self.gdt = (first_data + 1) * self.block_size
        self._tables = {}

    def read(self, off, n):
        self.f.seek(off)
        return self.f.read(n)

    def inode_table(self, group):
        if group not in self._tables:
            d = self.read(self.gdt + group * self.desc_size, self.desc_size)
            lo = struct.unpack_from("<I", d, 8)[0]
            hi = struct.unpack_from("<I", d, 0x28)[0] if self.is64 and self.desc_size >= 64 else 0
            self._tables[group] = (hi << 32) | lo
        return self._tables[group]

    def inode(self, num):
        g, idx = divmod(num - 1, self.inodes_per_group)
        raw = self.read(self.inode_table(g) * self.block_size + idx * self.inode_size, self.inode_size)
        mode, uid = struct.unpack_from("<HH", raw, 0)
        size = struct.unpack_from("<I", raw, 4)[0] | (struct.unpack_from("<I", raw, 108)[0] << 32)
        gid = struct.unpack_from("<H", raw, 24)[0]
        uid |= struct.unpack_from("<H", raw, 120)[0] << 16
        gid |= struct.unpack_from("<H", raw, 122)[0] << 16
        flags = struct.unpack_from("<I", raw, 32)[0]
        return {"mode": mode, "uid": uid, "gid": gid, "size": size, "flags": flags, "iblock": raw[40:100]}

    # --- contenu ---
    def _extents(self, node, out):
        magic, entries, _, depth = struct.unpack_from("<HHHH", node, 0)
        if magic != 0xF30A:
            raise ValueError("arbre d'extents invalide")
        for i in range(entries):
            e = node[12 + 12 * i: 24 + 12 * i]
            if depth == 0:
                lblk, ln, hi, lo = struct.unpack("<IHHI", e)
                uninit = ln > 32768
                if uninit:
                    ln -= 32768
                out.append((lblk, ln, (hi << 32) | lo, uninit))
            else:
                lblk, lo, hi, _ = struct.unpack("<IIHH", e)
                self._extents(self.read(((hi << 32) | lo) * self.block_size, self.block_size), out)

    def _blockmap(self, ino):
        bs = self.block_size
        ptrs = struct.unpack("<15I", ino["iblock"])
        per = bs // 4
        blocks = list(ptrs[:12])

        def indirect(b, level):
            if b == 0:
                return [0] * (per ** level)
            arr = struct.unpack(f"<{per}I", self.read(b * bs, bs))
            if level == 1:
                return list(arr)
            res = []
            for x in arr:
                res += indirect(x, level - 1)
            return res
        need = (ino["size"] + bs - 1) // bs
        for lvl, p in ((1, ptrs[12]), (2, ptrs[13]), (3, ptrs[14])):
            if len(blocks) >= need:
                break
            blocks += indirect(p, lvl)
        return blocks[:need]

    def content(self, ino):
        size, bs = ino["size"], self.block_size
        if ino["flags"] & 0x10000000:  # données en ligne
            return ino["iblock"][:size]
        buf = bytearray(size)
        if ino["flags"] & 0x80000:
            ext = []
            self._extents(ino["iblock"], ext)
            for lblk, ln, pblk, uninit in ext:
                start = lblk * bs
                if start >= size or uninit:
                    continue
                n = min(ln * bs, size - start)
                buf[start:start + n] = self.read(pblk * bs, n)
        else:
            for i, b in enumerate(self._blockmap(ino)):
                if b:
                    n = min(bs, size - i * bs)
                    buf[i * bs:i * bs + n] = self.read(b * bs, n)
        return bytes(buf)

    def symlink(self, ino):
        if ino["size"] < 60 and not ino["flags"] & 0x80000 and not ino["flags"] & 0x10000000:
            return ino["iblock"][:ino["size"]].decode(errors="replace")
        return self.content(ino).decode(errors="replace")

    def listdir(self, ino):
        data, off = self.content(ino), 0
        while off + 8 <= len(data):
            num, rec_len, name_len, _ = struct.unpack_from("<IHBB", data, off)
            if rec_len < 8:
                break
            if num:
                name = data[off + 8: off + 8 + name_len].decode(errors="replace")
                if name not in (".", ".."):
                    yield name, num
            off += rec_len

    def walk(self):
        """{chemin: (type, droits, uid, gid, taille, empreinte ou cible, n° inode)}"""
        res, stack = {}, [("", 2)]
        while stack:
            path, num = stack.pop()
            for name, child in self.listdir(self.inode(num)):
                p = f"{path}/{name}"
                ino = self.inode(child)
                mode = ino["mode"]
                kind = stat.S_IFMT(mode)
                perm = stat.S_IMODE(mode)
                if kind == stat.S_IFDIR:
                    res[p] = ("dir", perm, ino["uid"], ino["gid"], 0, "", child)
                    stack.append((p, child))
                elif kind == stat.S_IFLNK:
                    res[p] = ("lnk", perm, ino["uid"], ino["gid"], ino["size"], self.symlink(ino), child)
                elif kind == stat.S_IFREG:
                    h = hashlib.sha1(self.content(ino)).hexdigest()
                    res[p] = ("file", perm, ino["uid"], ino["gid"], ino["size"], h, child)
                else:
                    res[p] = (f"spec{kind:o}", perm, ino["uid"], ino["gid"], 0, "", child)
        return res

    def find(self, path):
        num = 2
        for part in [x for x in path.split("/") if x]:
            num = dict(self.listdir(self.inode(num)))[part]
        return self.inode(num)


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "cat":
        sys.stdout.buffer.write(Ext4(sys.argv[2]).content(Ext4(sys.argv[2]).find(sys.argv[3])))
        return
    if len(sys.argv) < 4 or sys.argv[1] != "diff":
        print(__doc__); sys.exit(1)
    A, B = Ext4(sys.argv[2]), Ext4(sys.argv[3])
    a, b = A.walk(), B.walk()
    print(f"A : {len(a)} entrées, B : {len(b)} entrées")
    added = sorted(set(b) - set(a))
    removed = sorted(set(a) - set(b))
    changed = sorted(p for p in set(a) & set(b) if a[p][:6] != b[p][:6])
    out = sys.argv[4] if len(sys.argv) > 4 else None

    def dump(fs, entries, p, side):
        if not out or entries[p][0] != "file":
            return
        dest = os.path.join(out, side + p)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as f:
            f.write(fs.content(fs.find(p)))

    print(f"\n== Ajoutés ({len(added)}) ==")
    for p in added:
        t, perm, uid, gid, size, h, _ = b[p]
        extra = f" -> {h}" if t == "lnk" else ""
        print(f"  + {p}  [{t} {perm:o} {uid}:{gid} {size} o]{extra}")
        dump(B, b, p, "b")
    print(f"\n== Supprimés ({len(removed)}) ==")
    for p in removed:
        print(f"  - {p}  [{a[p][0]}]")
        dump(A, a, p, "a")
    print(f"\n== Modifiés ({len(changed)}) ==")
    labels = ["type", "droits", "uid", "gid", "taille", "contenu/cible"]
    for p in changed:
        diffs = [f"{labels[i]}: {a[p][i] if i != 1 else oct(a[p][i])} -> {b[p][i] if i != 1 else oct(b[p][i])}"
                 for i in range(6) if a[p][i] != b[p][i] and i != 5]
        if a[p][5] != b[p][5]:
            diffs.append("contenu modifié" if a[p][0] == "file" else f"cible: {a[p][5]} -> {b[p][5]}")
        print(f"  * {p}  ({'; '.join(diffs)})")
        dump(A, a, p, "a"); dump(B, b, p, "b")


if __name__ == "__main__":
    main()

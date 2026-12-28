#!/usr/bin/env python3
"""Lecture des images de mise à jour Akai (format AZ01, MPC 3.4+).

Format (d'après mpcimg2.c de TheKikGen) : en-tête "AZ01", liste des appareils
compatibles, description, puis un bloc "PARTL" décrivant la partition rootfs
(taille compressée, nom, compression xz, SHA-1 du flux xz), le flux xz, un
alignement sur 8 octets et un marqueur "EOF" de 16 octets.

Usage :
  akai_img.py info <image>
  akai_img.py extract <image> <rootfs.ext4>     (vérifie le SHA-1 au passage)
"""
import hashlib
import lzma
import struct
import sys

PARTL_FMT = "<8sQI8sI4sII8sI20s"   # PartInfo_t de mpcimg2.c (packed)
PARTL_SIZE = struct.calcsize(PARTL_FMT)


def parse(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"AZ01":
        raise SystemExit("pas une image Akai AZ01")
    v1, v2, name_len = struct.unpack_from("<III", data, 4)
    name = data[16:16 + 24].split(b"\0")[0].decode()
    off = 16 + 24
    (count,) = struct.unpack_from("<I", data, off); off += 4
    devices = []
    for _ in range(count):
        (ln,) = struct.unpack_from("<I", data, off); off += 4
        devices.append(data[off:off + ln].decode(errors="replace")); off += 16
    (count2,) = struct.unpack_from("<I", data, off); off += 4
    usb = [struct.unpack_from("<I", data, off + 4 * i)[0] for i in range(count2)]
    off += 4 * count2
    (desc_len,) = struct.unpack_from("<I", data, off); off += 4
    desc = data[off:off + desc_len].decode(errors="replace"); off += desc_len
    partl = data.index(b"PARTL", off)
    fields = struct.unpack_from(PARTL_FMT, data, partl)
    tag, size, ptype, pname, pformat, comp, i1, i2, halgo, hlen, hcode = fields
    xz_off = partl + PARTL_SIZE
    end = xz_off + size
    end += (-end) % 8
    return {
        "data": data, "name": name, "devices": devices, "usb": usb, "desc": desc,
        "part_name": pname.split(b"\0")[0].decode(), "comp": comp.decode(errors="replace"),
        "hash_algo": halgo.split(b"\0")[0].decode(), "hash": hcode[:hlen].hex(),
        "xz_off": xz_off, "xz_size": size, "eof": data[end:end + 3] == b"EOF",
        "trailing": len(data) - (end + 16),
    }


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("info", "extract"):
        print(__doc__); sys.exit(1)
    img = parse(sys.argv[2])
    xz = img["data"][img["xz_off"]:img["xz_off"] + img["xz_size"]]
    actual = hashlib.sha1(xz).hexdigest()
    print(f"Image          : {img['name']}")
    print(f"Description    : {img['desc'].strip(chr(0))}")
    print(f"Appareils      : {', '.join(img['devices'])}")
    print(f"USB            : {', '.join(hex(u) for u in img['usb'])}")
    print(f"Partition      : {img['part_name']} ({img['comp']}), {img['xz_size']} octets compressés")
    print(f"SHA-1 annoncé  : {img['hash']}")
    print(f"SHA-1 calculé  : {actual}  {'OK' if actual == img['hash'] else 'DIFFÉRENT !'}")
    print(f"Marqueur EOF   : {'OK' if img['eof'] else 'ABSENT'} ; octets en trop après : {img['trailing']}")
    if sys.argv[1] == "extract":
        out = sys.argv[3]
        with open(out, "wb") as f:
            f.write(lzma.decompress(xz))
        print(f"Rootfs écrit   : {out}")


if __name__ == "__main__":
    main()

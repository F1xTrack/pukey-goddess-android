"""Synthetic FPakEntry + directory indices. No game data and no media decoder."""
from pathlib import Path
from struct import pack
import sys

ROOT = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Movie/"
PAYLOAD = b"\0\0\0\x08ftyp"  # Distinguishable payload marker, not a playable MP4.
MAGIC = 0x5A6F12E1


def fstr(s):
    b = s.encode("ascii") + b"\0"
    return pack("<I", len(b)) + b


def header(size, method=0, encrypted=0):
    return pack("<qqqI20sBI", 0, size, size, method, b"", encrypted, 0)


def footer(version, offset, size):
    return pack("<17xIIqq20x", MAGIC, version, offset, size) + bytes(32 * 5)


def make_v11(path):
    # This file is premarked sparse by the Windows runner.
    with path.open("r+b") as pak:
        rows = [
            ("Event/Event.mp4", 1 << 32, 8, 0, 0),
            ("Fam/STANDBY_A_TYPEA/CLIP/CLIP.mp4", 128, 8, 0, 0),
            ("Logo/Logo.mp4", 256, 8, 0, 0),
            ("Event/Literal+Plus.mp4", 384, 8, 0, 0),
            ("Fam/A/B+C.mp4", 512, 8, 0, 0),
            ("Fam/A+B/C.mp4", 640, 8, 0, 0),
            ("Logo/Compressed.mp4", 768, 8, 1, 0),
            ("Logo/Encrypted.mp4", 896, 8, 0, 1),
            ("Logo/BadHeader.mp4", 1024, 8, 0, 0),
            ("Logo/PastEof.mp4", 1152, 1 << 40, 0, 0),
            ("Logo/Overflow.mp4", (1 << 63) - 1, 8, 0, 0),
        ]
        encoded = bytearray()
        directory = bytearray(pack("<I", len(rows)))
        for name, pos, size, method, encrypted in rows:
            folder, _, file = name.rpartition("/")
            directory += fstr(ROOT + folder + "/") + pack("<I", 1) + fstr(file)
            directory += pack("<I", len(encoded))
            encoded += pack("<Iqq", (method << 23) | (encrypted << 22), pos, size)
            if method:
                encoded += pack("<q", size)
            if name != "Logo/Overflow.mp4":
                pak.seek(pos)
                pak.write(header(size + (name == "Logo/BadHeader.mp4"), method, encrypted))
                pak.write(PAYLOAD)
        pak.seek((1 << 32) + 128)
        fdi_off = pak.tell()
        pak.write(directory)
        idx_off = pak.tell()
        idx = (fstr("../../../") + pack("<IQIIqq20xI", len(rows), 0, 0, 1,
                                       fdi_off, len(directory), len(encoded)) + encoded)
        pak.write(idx)
        pak.write(footer(11, idx_off, len(idx)))
        pak.truncate()


def make_v8b(path):
    h = header(len(PAYLOAD))
    # v8B legacy index: mount, count, filename + noncompact FPakEntry.
    idx = fstr("../../../") + pack("<I", 1) + fstr(ROOT + "Logo/Logo.mp4") + h
    data = h + PAYLOAD + bytes(1024)
    path.write_bytes(data + idx + footer(8, len(data), len(idx)))


out = Path(sys.argv[1])
make_v11(out / "v11.pak")
make_v8b(out / "v8b.pak")

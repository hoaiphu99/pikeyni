"""Generates res/pikeyni.ico: a white "P" on a rounded teal square.

Run from the repository root: python res/make_icon.py
"""
import pathlib
import struct
import zlib

TEAL = (20, 110, 90)
SS = 4  # supersampling


def inside(x, y):
    """Returns None (outside), 'bg' or 'fg' for a point of the unit square."""
    r = 0.22
    cx, cy = min(max(x, r), 1 - r), min(max(y, r), 1 - r)
    if (x - cx) ** 2 + (y - cy) ** 2 > r * r:
        return None
    stem = 0.31 <= x <= 0.43 and 0.23 <= y <= 0.77
    # bowl: half ring to the right of the stem
    bx, by, outer, inner = 0.54, 0.40, 0.17, 0.065
    if x >= bx:
        d = (x - bx) ** 2 + (y - by) ** 2
        bowl = inner ** 2 <= d <= outer ** 2
    else:
        bowl = x >= 0.31 and (by - outer <= y <= by - inner or by + inner <= y <= by + outer)
    return "fg" if stem or bowl else "bg"


def png(size):
    rows = []
    for py in range(size):
        row = bytearray([0])
        for px in range(size):
            n = fg = 0
            for j in range(SS):
                for i in range(SS):
                    hit = inside((px + (i + 0.5) / SS) / size, (py + (j + 0.5) / SS) / size)
                    if hit:
                        n += 1
                        fg += hit == "fg"
            if n:
                row += bytes(round(c + (255 - c) * fg / n) for c in TEAL)
                row.append(round(255 * n / SS ** 2))
            else:
                row += bytes(4)
        rows.append(bytes(row))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    head = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head)
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def main():
    sizes = [16, 20, 24, 32, 48, 64, 256]
    images = [png(s) for s in sizes]
    header = struct.pack("<HHH", 0, 1, len(sizes))
    offset = len(header) + 16 * len(sizes)
    entries = b""
    for size, data in zip(sizes, images):
        entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    target = pathlib.Path(__file__).with_name("pikeyni.ico")
    target.write_bytes(header + entries + b"".join(images))
    print(f"wrote {target} ({target.stat().st_size} bytes)")


if __name__ == "__main__":
    main()

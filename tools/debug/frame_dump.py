#!/usr/bin/env python3
"""Read a frame dump's packets (ctr_native F12 or --frame-dump-at, platform/native_frame_dump.c).

    python3 tools/debug/frame_dump.py debug/frames/frame-000300.txt              # a count of every kind of packet
    python3 tools/debug/frame_dump.py debug/frames/frame-000300.txt --at 160,120 # the polygons over PS1 pixel (160, 120), last drawn last

--at takes the point in the PS1 picture (320 x 240 for most of the game), the drawing offset (GP0 E5) applied.
"""
from __future__ import annotations

import argparse
import sys
from collections import Counter
from pathlib import Path


def s11(v: int) -> int:
    v &= 0x7FF
    return v - 0x800 if v & 0x400 else v


def xy(word: int) -> tuple[int, int]:
    return s11(word), s11(word >> 16)


def kind(code: int) -> str:
    if 0x20 <= code < 0x40:
        return ("gouraud " if code & 0x10 else "flat ") + ("quad" if code & 0x08 else "tri") + (" textured" if code & 0x04 else "") + (" semi" if code & 0x02 else "")
    if 0x40 <= code < 0x60:
        return "line"
    if 0x60 <= code < 0x80:
        return "rect" + (" textured" if code & 0x04 else "") + (" semi" if code & 0x02 else "")
    if 0xE1 <= code <= 0xE6:
        return f"env E{code & 0xF:X}"
    return f"other {code:02x}"


def polygon(code: int, words: list[int]) -> tuple[list[tuple[int, int]], list[tuple[int, int]]] | None:
    """The vertices (and texture coordinates) of a polygon or rectangle packet."""
    if 0x20 <= code < 0x40:
        gouraud, quad, textured = code & 0x10, code & 0x08, code & 0x04
        points, uvs, i = [], [], 1
        for n in range(4 if quad else 3):
            if gouraud and n > 0:
                i += 1
            if i >= len(words):
                return None
            points.append(xy(words[i]))
            i += 1
            if textured:
                if i >= len(words):
                    return None
                uvs.append((words[i] & 0xFF, (words[i] >> 8) & 0xFF))
                i += 1
        return points, uvs
    if 0x60 <= code < 0x80 and len(words) >= 2:
        x, y = xy(words[1])
        i = 2 + (1 if code & 0x04 else 0)
        size = (code >> 3) & 3
        if size == 0:
            if i >= len(words):
                return None
            w, h = words[i] & 0xFFFF, words[i] >> 16
        else:
            w = h = (1, 8, 16)[size - 1]
        uv = [(words[2] & 0xFF, (words[2] >> 8) & 0xFF)] if code & 0x04 else []
        return [(x, y), (x + w, y), (x + w, y + h), (x, y + h)], uv
    return None


def inside(points: list[tuple[int, int]], px: float, py: float) -> bool:
    tris = [points[:3]] + ([[points[1], points[3], points[2]]] if len(points) == 4 else [])
    for a, b, c in tris:
        d1 = (px - b[0]) * (a[1] - b[1]) - (a[0] - b[0]) * (py - b[1])
        d2 = (px - c[0]) * (b[1] - c[1]) - (b[0] - c[0]) * (py - c[1])
        d3 = (px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])
        if not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0)):
            return True
    return False


def read(path: Path) -> list[tuple[int, int, list[int]]]:
    packets = []
    for line in path.read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        packets.append((int(parts[0]), int(parts[1], 16), [int(w, 16) for w in parts[3:]]))
    return packets


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("dump", type=Path, help="a frame-NNNNNN.txt")
    parser.add_argument("--at", help="X,Y in the PS1 picture: list the polygons drawn over it")
    args = parser.parse_args(argv)
    packets = read(args.dump)
    if not args.at:
        counts = Counter(kind(code) for _, code, _ in packets)
        print(f"{args.dump.name}: {len(packets)} packets")
        for name, n in counts.most_common():
            print(f"  {n:6d}  {name}")
        return 0
    px, py = (float(v) + 0.5 for v in args.at.split(","))
    ox = oy = 0
    found = 0
    for index, code, words in packets:
        if code == 0xE5 or (words and (words[0] >> 24) == 0xE5):
            word = words[0] if words and (words[0] >> 24) == 0xE5 else 0
            ox, oy = s11(word), s11(word >> 11)
        shape = polygon(code, words)
        if shape is None:
            continue
        points = [(x + ox, y + oy) for x, y in shape[0]]
        if inside(points, px, py):
            found += 1
            uv = f" uv {shape[1]}" if shape[1] else ""
            print(f"#{index} {kind(code)} {points}{uv}")
    print(f"{found} drawn over ({args.at}), offset last seen ({ox}, {oy})")
    return 0


if __name__ == "__main__":
    sys.exit(main())

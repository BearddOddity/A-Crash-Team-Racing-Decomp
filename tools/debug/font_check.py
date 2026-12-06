#!/usr/bin/env python3
"""HD text against the disc: is each rebuilt letter the disc's letter 1:1, only less pixelated?

With HD text on, the game writes every letter it draws to fonts/hd/<font>/: <hex>.disc.png (the disc's own texels,
read from VRAM as the game loaded them from the disc), <hex>.png (our HD letter, drawn from its vector outlines),
<hex>.svg (those outlines) and <hex>.crash.png (Crash-a-Like, the built-in traced font, over the same texels). This
shrinks each HD letter (ours, and Crash-a-Like's) back to one pixel a texel and compares with the disc:

    shape   texels whose cover flipped (opaque on the disc, mostly see-through in HD, or the other way)
    colour  mean RGB difference over the texels opaque in both (0-255)
    stairs  the disc's staircase notches HD left square (100% = as pixelated as the disc, 0% = all smoothed)

    python3 tools/debug/font_check.py fonts/hd/0            # every letter, worst first, and sheet.png
    python3 tools/debug/font_check.py --selftest

sheet.png: one row a letter, the disc at 8x (nearest) | Crash-a-Like | ours | our colour difference a texel
(white = 64+).
Letters come from your own disc: keep them out of the repository.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from visual_check import read_png, write_png  # noqa: E402

K, MARGIN = 8, 1  # include/platform/native_font.h: NATIVE_FONT_K, NATIVE_FONT_MARGIN


def compare(w: int, h: int, disc: bytes, hd: bytes) -> dict:
    """disc: w x h RGBA; hd: (w + 2 MARGIN) K x (h + 2 MARGIN) K RGBA."""
    hw = (w + 2 * MARGIN) * K
    flipped = colour_sum = colour_n = notches = square = 0
    errors = [0.0] * (w * h)
    for y in range(-MARGIN, h + MARGIN):
        for x in range(-MARGIN, w + MARGIN):
            on = 0 <= x < w and 0 <= y < h and disc[(y * w + x) * 4 + 3] > 0
            cover, rgb = 0, [0, 0, 0]
            for py in range((y + MARGIN) * K, (y + MARGIN + 1) * K):
                for px in range((x + MARGIN) * K, (x + MARGIN + 1) * K):
                    p = (py * hw + px) * 4
                    if hd[p + 3] >= 128:
                        cover += 1
                        rgb = [rgb[0] + hd[p], rgb[1] + hd[p + 1], rgb[2] + hd[p + 2]]
            flipped += on != (cover * 2 > K * K)
            if on and cover * 2 > K * K:
                d = disc[(y * w + x) * 4:(y * w + x) * 4 + 3]
                e = sum(abs(rgb[k] / cover - d[k]) for k in range(3)) / 3
                errors[y * w + x] = e
                colour_sum += e
                colour_n += 1

            def at(tx: int, ty: int) -> bool:
                return 0 <= tx < w and 0 <= ty < h and disc[(ty * w + tx) * 4 + 3] > 0
            # a notch: a see-through texel with two opaque sides at a corner, the other two see-through
            if not on and any(at(x + sx, y) and at(x, y + sy) and not at(x - sx, y) and not at(x, y - sy)
                              for sx in (-1, 1) for sy in (-1, 1)):
                notches += 1
                square += cover * 20 < K * K  # under 5% filled
    return {"shape": flipped, "texels": (w + 2 * MARGIN) * (h + 2 * MARGIN), "colour": colour_sum / max(1, colour_n),
            "stairs": 100.0 * square / notches if notches else 0.0, "errors": errors}


def sheet_row(w: int, h: int, disc: bytes, hd: bytes, errors: list[float], crash: bytes | None) -> tuple[int, int, bytearray]:
    hw, hh = (w + 2 * MARGIN) * K, (h + 2 * MARGIN) * K
    cols = 4
    out = bytearray(hw * cols * hh * 4)
    for py in range(hh):
        for px in range(hw):
            tx, ty = px // K - MARGIN, py // K - MARGIN
            inside = 0 <= tx < w and 0 <= ty < h
            grey = (96, 96, 96, 255)
            d = tuple(disc[(ty * w + tx) * 4:(ty * w + tx) * 4 + 4]) if inside else (0, 0, 0, 0)
            p = (py * hw + px) * 4
            cells = [d if d[3] else grey,
                     (tuple(crash[p:p + 3]) + (255,) if crash[p + 3] >= 128 else grey) if crash else (40, 40, 40, 255),
                     tuple(hd[p:p + 3]) + (255,) if hd[p + 3] >= 128 else grey]
            e = min(255, int(errors[ty * w + tx] * 4)) if inside else 0
            cells.append((e, e, e, 255))
            for i, c in enumerate(cells):
                q = (py * hw * cols + i * hw + px) * 4
                out[q:q + 4] = bytes(c)
    return hw * cols, hh, out


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("folder", type=Path, nargs="?", help="fonts/hd/<font> (the game writes it with HD text on)")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        # a 2x2 diagonal at nearest 8x: colours exact, nothing flipped, both notches still square
        disc = bytes([200, 100, 0, 255, 0, 0, 0, 0, 0, 0, 0, 0, 200, 100, 0, 255])
        hd = bytearray(4 * K * 4 * K * 4)
        for py in range(4 * K):
            for px in range(4 * K):
                tx, ty = px // K - 1, py // K - 1
                if 0 <= tx < 2 and 0 <= ty < 2:
                    hd[(py * 4 * K + px) * 4:(py * 4 * K + px) * 4 + 4] = disc[(ty * 2 + tx) * 4:(ty * 2 + tx) * 4 + 4]
        r = compare(2, 2, disc, bytes(hd))
        assert (r["shape"], r["colour"], r["stairs"]) == (0, 0.0, 100.0), r
        print("font check: selftest ok")
        return 0
    if args.folder is None or not args.folder.is_dir():
        parser.error("name the fonts/hd/<font> folder")
    rows, results = [], []
    for disc_path in sorted(args.folder.glob("*.disc.png")):
        hd_path = disc_path.with_name(disc_path.name.replace(".disc.png", ".png"))
        if not hd_path.exists():
            continue
        w, h, disc = read_png(disc_path)
        hw, hh, hd = read_png(hd_path)
        if (hw, hh) != ((w + 2 * MARGIN) * K, (h + 2 * MARGIN) * K):
            print(f"{hd_path.name}: {hw}x{hh}, not the disc letter's {w}x{h} at {K}x")
            continue
        r = compare(w, h, disc, hd)
        crash_path = disc_path.with_name(disc_path.name.replace(".disc.png", ".crash.png"))
        crash = read_png(crash_path)[2] if crash_path.exists() else None
        r["crash"] = compare(w, h, disc, crash) if crash else None
        results.append((r["shape"] * 100 + r["colour"], disc_path.name[:2], r))
        rows.append(sheet_row(w, h, disc, hd, r["errors"], crash))
    if not results:
        print(f"font check: no *.disc.png under {args.folder} (run the game with HD text on first)")
        return 2
    results.sort(reverse=True)
    print("letter   ours: flipped  colour  stairs square   Crash-a-Like: flipped  colour")
    for _, name, r in results:
        c = r["crash"]
        print(f"  {name}         {r['shape']:3d}/{r['texels']:<4d} {r['colour']:5.1f}   {r['stairs']:5.1f}%"
              + (f"                 {c['shape']:3d}/{c['texels']:<4d} {c['colour']:5.1f}" if c else "                 (none)"))
    n = len(results)
    print(f"font check, ours: {n} letters, {sum(r['shape'] for *_, r in results)} texels flipped, colour off "
          f"{sum(r['colour'] for *_, r in results) / n:.1f} on average, {sum(r['stairs'] for *_, r in results) / n:.0f}% "
          "of the stairs left square")
    crashes = [r["crash"] for *_, r in results if r["crash"]]
    if crashes:
        print(f"font check, Crash-a-Like: {len(crashes)} letters, {sum(c['shape'] for c in crashes)} texels flipped, "
              f"colour off {sum(c['colour'] for c in crashes) / len(crashes):.1f} on average")
    width = max(w for w, _, _ in rows)
    sheet = bytearray()
    height = 0
    for w, h, px in rows:
        for y in range(h):
            sheet += px[y * w * 4:(y + 1) * w * 4] + bytes((width - w) * 4)
        sheet += bytes(width * 4 * 4)
        height += h + 4
    write_png(args.folder / "sheet.png", width, height, bytes(sheet))
    print(f"font check: {args.folder / 'sheet.png'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

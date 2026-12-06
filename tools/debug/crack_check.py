#!/usr/bin/env python3
"""Crack check: where the sky (or nothing at all) shows through a thin gap between two track pieces in a frame dump,
whether the slit filler closed it, and what the pieces on each side were.

    ctr_native --demo --demo-track 14 --frame-dump-at 600,900 --frame-dump-dir debug/frames/t14
    python3 tools/debug/crack_check.py debug/frames/t14                 # every dumped frame in the folder
    python3 tools/debug/crack_check.py debug/frames --recursive --crops 8

Reads the frame dump's slit pictures (platform/native_frame_dump.c, while fill_slits is on): frame-NNNNNN-mask.png
(what drew each pixel: 0 nothing, 1 sky, an even 2..254 a grown track piece, an odd 3..253 a track piece drawn at
the PS1's corners, 255 anything else), -scene.png (before the slit filler), -filled.png (after) and .json.

A crack pixel is sky or nothing with track pieces on both sides, across, down or along a diagonal, at most --reach
PS1 pixels apart. It is "closed" when the filler changed it, "open" when it still shows. Open cracks are grouped
into spots; each spot says where on the screen it is (left edge, middle, right edge: tenths of the width), how wide
it is in PS1 pixels, what shows through (sky or nothing), whether each side was grown, and why the filler left it
(wider than 1.5 PS1 pixels, or 3 where the clear colour is black, open into the sky or wider somewhere along it,
on a slant, one piece both sides; a clear colour that isn't black is the ground colour, filled by a pass of its own).

Writes <out>/report.md and, for the biggest spots, <out>/crop-<frame>-<n>.png: the shown picture zoomed, the same
with the open crack in magenta, and the mask (green grown track, orange track at the PS1's corners, blue sky,
black nothing, grey anything else). Exit 1 when any frame has open crack pixels.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

DIRECTIONS = ((1, 0), (0, 1), (1, 1), (1, -1))  # (dx, dy): across, down and the two diagonals


def read_png(path: Path) -> np.ndarray:
    """An 8-bit RGB or RGBA PNG (any filter): an (h, w, channels) array."""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    at, idat, w, h, channels = 8, [], 0, 0, 4
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + size]
        if kind == b"IHDR":
            w, h, depth, colour = struct.unpack(">IIBB", body[:10])
            if depth != 8 or colour not in (2, 6):
                raise ValueError(f"{path}: only 8-bit RGB or RGBA is read")
            channels = 4 if colour == 6 else 3
        elif kind == b"IDAT":
            idat.append(body)
        at += 12 + size
    raw = np.frombuffer(zlib.decompress(b"".join(idat)), dtype=np.uint8).reshape(h, w * channels + 1)
    filters, rows = raw[:, 0], raw[:, 1:].astype(np.int32)
    if np.any(filters != 0):
        out = np.zeros_like(rows)
        bpp = channels
        for y in range(h):
            line, up = rows[y], (out[y - 1] if y else np.zeros(w * channels, np.int32))
            f = filters[y]
            if f == 0:
                out[y] = line
            elif f == 2:
                out[y] = (line + up) & 255
            else:
                cur = np.zeros(w * channels, np.int32)
                for x in range(w * channels):
                    a = cur[x - bpp] if x >= bpp else 0
                    b = up[x]
                    c = up[x - bpp] if x >= bpp else 0
                    if f == 1:
                        pred = a
                    elif f == 3:
                        pred = (a + b) // 2
                    else:
                        p = a + b - c
                        pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                        pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                    cur[x] = (line[x] + pred) & 255
                out[y] = cur
        rows = out
    return rows.astype(np.uint8).reshape(h, w, channels)


def write_png(path: Path, rgb: np.ndarray) -> None:
    h, w = rgb.shape[:2]
    rgba = np.dstack([rgb[:, :, :3], np.full((h, w), 255, np.uint8)])
    raw = np.hstack([np.zeros((h, 1), np.uint8), rgba.reshape(h, w * 4)]).tobytes()

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def shifted(a: np.ndarray, dx: int, dy: int, fill: int) -> np.ndarray:
    """a moved so that out[y, x] = a[y + dy, x + dx] (fill past the edge)."""
    h, w = a.shape
    out = np.full_like(a, fill)
    ys, yd = (slice(dy, h), slice(0, h - dy)) if dy >= 0 else (slice(0, h + dy), slice(-dy, h))
    xs, xd = (slice(dx, w), slice(0, w - dx)) if dx >= 0 else (slice(0, w + dx), slice(-dx, w))
    out[yd, xd] = a[ys, xs]
    return out


def is_track(mark: np.ndarray) -> np.ndarray:
    return (mark >= 2) & (mark <= 254)


def first_edge(mark: np.ndarray, dx: int, dy: int, limit: int) -> tuple[np.ndarray, np.ndarray]:
    """For each pixel, the first pixel along (dx, dy) that is neither sky nor nothing, within limit steps: its mark
    (-1 none) and the steps to it (0 none)."""
    edge_mark = np.full(mark.shape, -1, np.int16)
    edge_dist = np.zeros(mark.shape, np.int16)
    for i in range(1, limit + 1):
        m = shifted(mark, dx * i, dy * i, 1).astype(np.int16)  # past the picture's edge: as if sky
        hit = (edge_mark < 0) & (m > 1)
        edge_mark[hit] = m[hit]
        edge_dist[hit] = i
    return edge_mark, edge_dist


def find_cracks(mark: np.ndarray, scale: tuple[float, float], reach: float) -> dict[str, np.ndarray]:
    """Crack pixels: sky or nothing between two track pieces at most `reach` PS1 pixels apart along some direction.
    Also each one's narrowest width (PS1 pixels) and whether that narrowest run had a grown piece on each side."""
    bg = mark <= 1
    crack = np.zeros(mark.shape, bool)
    width = np.full(mark.shape, np.inf, np.float32)
    sides = np.zeros(mark.shape, np.int8)  # grown sides of the narrowest run: 0, 1 or 2
    same = np.zeros(mark.shape, bool)
    for dx, dy in DIRECTIONS:
        step_ps1 = float(np.hypot(dx / scale[0], dy / scale[1]))  # one step in PS1 pixels
        limit = max(2, int(np.ceil(reach / step_ps1)))
        am, ad = first_edge(mark, dx, dy, limit)
        bm, bd = first_edge(mark, -dx, -dy, limit)
        run = (ad + bd - 1).astype(np.float32) * step_ps1
        hit = bg & (ad > 0) & (bd > 0) & is_track(am) & is_track(bm) & (run <= reach)
        better = hit & (run < width)
        width[better] = run[better]
        sides[better] = ((am % 2 == 0).astype(np.int8) + (bm % 2 == 0).astype(np.int8))[better]
        same[better] = (am == bm)[better]
        crack |= hit
    return {"crack": crack, "width": width, "sides": sides, "same": same}


def label(mask: np.ndarray) -> tuple[np.ndarray, int]:
    """8-connected spots: a label per pixel (0 none) and how many."""
    try:
        from scipy import ndimage  # type: ignore
        labels, count = ndimage.label(mask, structure=np.ones((3, 3), int))
        return labels, int(count)
    except ImportError:
        pass
    labels = np.zeros(mask.shape, np.int32)
    count = 0
    h, w = mask.shape
    for y0, x0 in zip(*np.nonzero(mask)):
        if labels[y0, x0]:
            continue
        count += 1
        stack = [(y0, x0)]
        labels[y0, x0] = count
        while stack:
            y, x = stack.pop()
            for ny in (y - 1, y, y + 1):
                for nx in (x - 1, x, x + 1):
                    if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not labels[ny, nx]:
                        labels[ny, nx] = count
                        stack.append((ny, nx))
    return labels, count


# --- the slit filler (native_renderer.c ctr_fill_slits_shader), step for step, at one pixel -----------------------

def filler_edge(mark: np.ndarray, x: int, y: int, sx: int, sy: int, limit: float) -> tuple[int, int]:
    h, w = mark.shape
    for i in range(1, 65):
        if i > limit:
            break
        px, py = min(max(x + sx * i, 0), w - 1), min(max(y + sy * i, 0), h - 1)
        m = int(mark[py, px])
        if m > 1:  # neither sky nor nothing
            return m, i
    return 0, 0


def filler_track(m: int) -> bool:
    return 2 <= m <= 254


def filler_thin(mark: np.ndarray, x: int, y: int, ax: int, ay: int, limit: float) -> tuple[int, int]:
    a = filler_edge(mark, x, y, ax, ay, limit)
    b = filler_edge(mark, x, y, -ax, -ay, limit)
    if filler_track(a[0]) and filler_track(b[0]) and a[1] + b[1] - 1 <= limit:
        return a[1], b[1]
    return 0, 0


def filler_closed_end(mark: np.ndarray, x: int, y: int, ax: int, ay: int, lx: int, ly: int, limit: float) -> bool:
    h, w = mark.shape
    for _ in range(96):
        x, y = x + lx, y + ly
        if x < 0 or y < 0 or x >= w or y >= h:
            return True
        m = int(mark[y, x])
        if m > 1:
            if 0 <= y + ay < h and 0 <= x + ax < w and mark[y + ay, x + ax] <= 1:
                x, y = x + ax, y + ay
            elif 0 <= y - ay < h and 0 <= x - ax < w and mark[y - ay, x - ax] <= 1:
                x, y = x - ax, y - ay
            else:
                return filler_track(m)
        r = filler_thin(mark, x, y, ax, ay, limit)  # whole or not at all: as thin all along
        if r[0] == 0:
            return False
        step = (r[0] - r[1]) // 2
        x, y = x + ax * step, y + ay * step
    return True


def filler_marks(mark: np.ndarray, scene: np.ndarray) -> np.ndarray:
    """The mask as the filler reads it: nothing drawn (0) that doesn't show black (max channel 51 or more, the
    shader's 0.2) is the level's own ground, never filled or filled across (Turbo Track's lime green): 255 here."""
    out = mark.copy()
    out[(mark == 0) & (scene[..., :3].max(axis=-1) >= 51)] = 255
    return out


def filler_why(mark: np.ndarray, x: int, y: int, reach: tuple[float, float], reach_black: tuple[float, float],
               black: bool = False) -> str:
    """Why the slit filler leaves this crack pixel (or 'filled' when it would fill it). Sky is filled across 1.5 PS1
    px at most, nothing drawn where the clear colour is black (a black line) across 3. `mark` is the filler's view
    (filler_marks): nothing drawn in any other colour counts as anything else."""
    if mark[y, x] > 1:
        return "not a crack"
    wide_black = mark[y, x] == 0 and black
    wide = "wider than 3 PS1 px" if wide_black else "wider than 1.5 PS1 px"
    reach = reach_black if wide_black else reach
    reasons = []
    for axis in range(2):
        ax, ay = (0, 1) if axis == 0 else (1, 0)
        lx, ly = (1, 0) if axis == 0 else (0, 1)
        limit = reach[1] if axis == 0 else reach[0]
        a = filler_edge(mark, x, y, ax, ay, limit)
        b = filler_edge(mark, x, y, -ax, -ay, limit)
        if not (filler_track(a[0]) and filler_track(b[0])):
            reasons.append(wide if a[0] == 0 or b[0] == 0 else "not track both sides")
        elif a[0] == b[0]:
            reasons.append("one piece both sides")
        elif a[1] + b[1] - 1 > limit:
            reasons.append(wide)
        elif not (filler_closed_end(mark, x, y, ax, ay, lx, ly, limit) and filler_closed_end(mark, x, y, ax, ay, -lx, -ly, limit)):
            reasons.append("opens into the sky")
        else:
            return "filled"
    # Both axes failed: a crack on a slant fails both the same way.
    return reasons[0] if reasons[0] == reasons[1] else f"{reasons[0]} / {reasons[1]}"


# --- the polygons around a spot (frame-NNNNNN-drawn.txt) -------------------------------------------------------------

def read_drawn(path: Path) -> list[dict]:
    """Each polygon as drawn: packet, flags, corners as given (raw) and as placed (drawn), PS1 pixels."""
    polys = []
    if not path.is_file():
        return polys
    lines = path.read_text().splitlines()
    piece = bool(lines) and "packet piece count" in lines[0]  # dumps from before the piece column have none
    for line in lines:
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        k = 1 if piece else 0
        n = int(parts[1 + k])
        values = [float(v) for v in parts[3 + k:3 + k + 4 * n]]
        polys.append({"packet": int(parts[0]), "piece": int(parts[1]) if piece else -1, "flags": int(parts[2 + k]),
                      "raw": [(values[2 * i], values[2 * i + 1]) for i in range(n)],
                      "drawn": [(values[2 * n + 2 * i], values[2 * n + 2 * i + 1]) for i in range(n)]})
    return polys


def read_pieces(path: Path) -> dict[int, dict]:
    """frame-NNNNNN-pieces.txt: each track piece the draw loops reached, by index."""
    pieces: dict[int, dict] = {}
    if not path.is_file():
        return pieces
    names = ("piece", "block", "bit", "fill", "drawn", "shown_sides", "hidden_sides", "lonely_sides")
    for line in path.read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        row = dict(zip(names, (int(v) for v in line.split())))
        pieces[row["piece"]] = row
    return pieces


def triangles(points: list[tuple[float, float]]) -> list[tuple]:
    """A PS1 polygon's triangles: a quad's corners are 0, 1, 3, 2 around."""
    return [tuple(points[:3])] + ([(points[1], points[3], points[2])] if len(points) == 4 else [])


def point_in(points: list[tuple[float, float]], px: float, py: float) -> bool:
    for a, b, c in triangles(points):
        d1 = (px - b[0]) * (a[1] - b[1]) - (a[0] - b[0]) * (py - b[1])
        d2 = (px - c[0]) * (b[1] - c[1]) - (b[0] - c[0]) * (py - c[1])
        d3 = (px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])
        if not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0)):
            return True
    return False


def segment_distance(px: float, py: float, a: tuple[float, float], b: tuple[float, float]) -> float:
    ex, ey = b[0] - a[0], b[1] - a[1]
    length = ex * ex + ey * ey
    t = 0.0 if length == 0 else max(0.0, min(1.0, ((px - a[0]) * ex + (py - a[1]) * ey) / length))
    return float(np.hypot(px - a[0] - t * ex, py - a[1] - t * ey))


def outline(points: list[tuple[float, float]]) -> list[tuple[float, float]]:
    return [points[0], points[1], points[3], points[2]] if len(points) == 4 else list(points)


def distance_to(points: list[tuple[float, float]], px: float, py: float) -> float:
    if point_in(points, px, py):
        return 0.0
    ring = outline(points)
    return min(segment_distance(px, py, ring[i], ring[(i + 1) % len(ring)]) for i in range(len(ring)))


def explain_spot(polys: list[dict], samples: list[tuple[float, float]]) -> dict:
    """What lies around a spot: how many of its points the game's opaque track polygons cover as the game gave them
    (rounded, as the PS1 draws them) and as drawn here, how many a sky polygon covers, and the nearest opaque track
    polygons. Sky (flag 128) is left out of the track's count; a dump from before that flag counts it in."""
    solid = [p for p in polys if (p["flags"] & 6) == 6 and not p["flags"] & 128]
    sky = [p for p in polys if p["flags"] & 128]
    raw_cover = sum(1 for x, y in samples if any(point_in(p["raw"], x, y) for p in solid))
    drawn_cover = sum(1 for x, y in samples if any(point_in(p["drawn"], x, y) for p in solid))
    sky_cover = sum(1 for x, y in samples if any(point_in(p["drawn"], x, y) for p in sky))
    cx = float(np.mean([x for x, _ in samples]))
    cy = float(np.mean([y for _, y in samples]))
    near = []
    for p in solid:
        xs = [v[0] for v in p["drawn"]]
        ys = [v[1] for v in p["drawn"]]
        if min(xs) > cx + 8 or max(xs) < cx - 8 or min(ys) > cy + 8 or max(ys) < cy - 8:
            continue
        d = min(distance_to(p["drawn"], x, y) for x, y in samples)
        if d <= 2.0:
            moved = max(float(np.hypot(a[0] - b[0], a[1] - b[1])) for a, b in zip(p["raw"], p["drawn"]))
            near.append({"packet": p["packet"], "piece": p.get("piece", -1), "flags": p["flags"], "distance": round(d, 2), "moved": round(moved, 2),
                         "raw": [(round(x, 1), round(y, 1)) for x, y in p["raw"]],
                         "drawn": [(round(x, 2), round(y, 2)) for x, y in p["drawn"]]})
    near.sort(key=lambda n: n["distance"])
    shared = None
    if len(near) >= 2:
        a, b = near[0]["raw"], near[1]["raw"]
        shared = sum(1 for v in a if any(abs(v[0] - w[0]) < 0.01 and abs(v[1] - w[1]) < 0.01 for w in b))
    return {"samples": len(samples), "raw_cover": raw_cover, "drawn_cover": drawn_cover, "sky_cover": sky_cover,
            "sky_flag": any(p["flags"] & 128 for p in polys), "near": near[:6], "shared_corners": shared}


# --- one frame ------------------------------------------------------------------------------------------------------

def colour_mask(mark: np.ndarray) -> np.ndarray:
    out = np.zeros(mark.shape + (3,), np.uint8)
    out[mark == 1] = (40, 90, 255)
    track = is_track(mark)
    grown = track & (mark % 2 == 0)
    flat = track & (mark % 2 == 1)
    shade = (mark.astype(np.int32) * 37 % 96).astype(np.uint8)
    out[grown] = np.stack([shade[grown] // 2, 120 + shade[grown], shade[grown] // 2], axis=-1)
    out[flat] = np.stack([200 + shade[flat] // 2, 100 + shade[flat] // 2, np.zeros_like(shade[flat])], axis=-1)
    out[mark == 255] = (128, 128, 128)
    return out


def crop(img: np.ndarray, cx: int, cy: int, half_w: int, half_h: int) -> np.ndarray:
    h, w = img.shape[:2]
    x0, y0 = max(0, cx - half_w), max(0, cy - half_h)
    x1, y1 = min(w, cx + half_w), min(h, cy + half_h)
    return img[y0:y1, x0:x1]


def zoom(img: np.ndarray, size: int) -> np.ndarray:
    h, w = img.shape[:2]
    f = max(1, size // max(h, w))
    return np.repeat(np.repeat(img, f, axis=0), f, axis=1)


def check_frame(mask_path: Path, out: Path, reach: float, crops: int) -> dict:
    base = str(mask_path)[:-len("-mask.png")]
    meta_path = Path(base + ".json")
    meta = json.loads(meta_path.read_text()) if meta_path.is_file() else {}
    mark = read_png(mask_path)[:, :, 0]
    h, w = mark.shape
    psx_w = meta.get("psx_width") or 512
    psx_h = meta.get("psx_height") or 240
    scale = (w / psx_w, h / psx_h)
    scene = read_png(Path(base + "-scene.png"))[:, :, :3]
    filled_path = Path(base + "-filled.png")
    filled = read_png(filled_path)[:, :, :3] if filled_path.is_file() else scene

    found = find_cracks(mark, scale, reach)
    crack = found["crack"]
    changed = np.any(filled != scene, axis=-1)
    open_ = crack & ~changed
    labels, count = label(open_)
    filler_reach = (min(16.0, float(np.ceil(1.5 * scale[0]))), min(16.0, float(np.ceil(1.5 * scale[1]))))
    filler_reach_black = (min(32.0, float(np.floor(3.0 * scale[0]))), min(32.0, float(np.floor(3.0 * scale[1]))))
    fill_mark = filler_marks(mark, scene)

    spots = []
    if count:
        idx = np.nonzero(labels)
        ids = labels[idx]
        order = np.argsort(ids, kind="stable")
        ys, xs, ids = idx[0][order], idx[1][order], ids[order]
        bounds = np.flatnonzero(np.diff(ids)) + 1
        for part_y, part_x in zip(np.split(ys, bounds), np.split(xs, bounds)):
            n = len(part_x)
            x0, x1, y0, y1 = int(part_x.min()), int(part_x.max()), int(part_y.min()), int(part_y.max())
            widths = found["width"][part_y, part_x]
            sides = found["sides"][part_y, part_x]
            behind = mark[part_y, part_x]
            sample = np.linspace(0, n - 1, min(n, 9)).astype(int)
            whys: dict[str, int] = {}
            for k in sample:
                px, py = int(part_x[k]), int(part_y[k])
                if fill_mark[py, px] == 255:
                    why = "ground colour (the filler's own pass, not checked here)"
                else:
                    why = filler_why(fill_mark, px, py, filler_reach, filler_reach_black, bool(scene[py, px].max() < 51))
                whys[why] = whys.get(why, 0) + 1
            cx = (x0 + x1) / 2 / w
            spots.append({
                "pixels": n, "box": [x0, y0, x1, y1],
                "ps1": [round(x0 / scale[0], 1), round(y0 / scale[1], 1), round(x1 / scale[0], 1), round(y1 / scale[1], 1)],
                "where": "left edge" if cx < 0.1 else "right edge" if cx > 0.9 else "left" if cx < 0.3 else "right" if cx > 0.7 else "middle",
                "width_ps1": round(float(np.median(widths)), 2),
                "sides_grown": {int(k): int(v) for k, v in zip(*np.unique(sides, return_counts=True))},
                "same_piece": int(found["same"][part_y, part_x].sum()),
                "behind": "nothing" if np.mean(behind == 0) > 0.5 else "sky",
                "filler": max(whys, key=whys.get),
                # up to 12 of its own points in PS1 px, for explain_spot (dropped before the report)
                "_samples": [((int(part_x[k]) + 0.5) / scale[0], (int(part_y[k]) + 0.5) / scale[1])
                             for k in np.linspace(0, n - 1, min(n, 12)).astype(int)],
            })
        spots.sort(key=lambda s: -s["pixels"])

    polys = read_drawn(Path(base + "-drawn.txt"))
    pieces = read_pieces(Path(base + "-pieces.txt"))
    hidden = []  # pieces drawn only because of --all-pieces: hidden by the level and not filled by the rule
    if pieces:
        boxes: dict[int, list[float]] = {}
        for p in polys:
            if p.get("piece", -1) in pieces:
                xs = [v[0] for v in p["drawn"]]
                ys = [v[1] for v in p["drawn"]]
                b0 = boxes.setdefault(p["piece"], [min(xs), min(ys), max(xs), max(ys)])
                b0[:] = [min(b0[0], min(xs)), min(b0[1], min(ys)), max(b0[2], max(xs)), max(b0[3], max(ys))]
        for k, row in pieces.items():
            if row["drawn"] and not row["bit"] and not row["fill"] and k in boxes:
                box = boxes[k]
                if box[2] < 0 or box[0] > psx_w or box[3] < 0 or box[1] > psx_h:
                    continue
                hidden.append(dict(row, box=[round(v, 1) for v in box]))
        hidden.sort(key=lambda r: (r["box"][1], r["box"][0]))
    if polys and count:
        for spot in spots[:max(crops, 8)]:
            spot["explain"] = explain_spot(polys, spot["_samples"])
            for n in spot["explain"]["near"]:
                n["piece_row"] = pieces.get(n["piece"])
    for spot in spots:
        del spot["_samples"]

    tenths = np.zeros(10, int)
    if open_.any():
        cols = np.nonzero(open_)[1]
        tenths = np.bincount(np.minimum(cols * 10 // w, 9), minlength=10)
    name = Path(base).name
    for i, spot in enumerate(spots[:crops]):
        x0, y0, x1, y1 = spot["box"]
        cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
        hw, hh = max(int(20 * scale[0]), (x1 - x0) // 2 + 8), max(int(20 * scale[1]), (y1 - y0) // 2 + 8)
        hw = hh = max(hw, hh)
        shown = crop(filled, cx, cy, hw, hh)
        marked = shown.copy()
        sel = crop(open_, cx, cy, hw, hh)
        marked[sel] = (255, 0, 255)
        coloured = crop(colour_mask(mark), cx, cy, hw, hh)
        tiles = [zoom(t, 360) for t in (shown, marked, coloured)]
        th = max(t.shape[0] for t in tiles)
        tiles = [np.pad(t, ((0, th - t.shape[0]), (0, 4), (0, 0)), constant_values=32) for t in tiles]
        write_png(out / f"crop-{name}-{i}.png", np.hstack(tiles))
        spot["crop"] = f"crop-{name}-{i}.png"

    return {
        "frame": name, "level": meta.get("level"), "size": [w, h], "psx": [psx_w, psx_h],
        "crack": int(crack.sum()), "closed": int((crack & changed).sum()), "open": int(open_.sum()),
        "open_tenths": tenths.tolist(), "spots": spots, "grow": meta.get("grow", {}), "hidden_pieces": hidden,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("dumps", type=Path, help="a frame dump folder")
    parser.add_argument("--recursive", action="store_true", help="every folder below it too")
    parser.add_argument("--reach", type=float, default=3.0, help="widest gap counted as a crack, in PS1 pixels")
    parser.add_argument("--crops", type=int, default=4, help="crops per frame of its biggest open spots")
    parser.add_argument("--out", type=Path, default=None, help="default: <dumps>/crack-check")
    args = parser.parse_args(argv)

    masks = sorted(args.dumps.rglob("frame-*-mask.png") if args.recursive else args.dumps.glob("frame-*-mask.png"))
    if not masks:
        print(f"crack check: no frame-*-mask.png in {args.dumps} (dump frames with fill_slits on)", file=sys.stderr)
        return 2
    out = args.out or (args.dumps / "crack-check")
    out.mkdir(parents=True, exist_ok=True)
    results = []
    for path in masks:
        sub = out / path.parent.relative_to(args.dumps) if args.recursive else out
        sub.mkdir(parents=True, exist_ok=True)
        r = check_frame(path, sub, args.reach, args.crops)
        r["dir"] = str(path.parent.relative_to(args.dumps)) if args.recursive else "."
        results.append(r)
        print(f"{r['dir']}/{r['frame']}: {r['crack']} crack px, {r['closed']} closed, {r['open']} open in {len(r['spots'])} spot(s)")

    lines = ["# Crack check", "", f"Reach {args.reach} PS1 px. Open = crack pixels the slit filler left. Tenths: open pixels by tenth of the "
             "screen's width, left to right.", "",
             "| Frame | Level | Crack px | Closed | Open | Spots | Open by tenth | Grow: tried / grown / nothing / crowded / anchor / partial |",
             "|---|---|---|---|---|---|---|---|"]
    for r in results:
        g = r["grow"]
        grow = " / ".join(str(g.get(k, "-")) for k in ("tried", "grown", "nothing", "crowded", "anchor", "partial"))
        lines.append(f"| {r['dir']}/{r['frame']} | {r['level']} | {r['crack']} | {r['closed']} | {r['open']} | {len(r['spots'])} | "
                     f"{' '.join(str(t) for t in r['open_tenths'])} | {grow} |")
    lines += ["", "## Biggest open spots", "",
              "| Frame | Px | Where | Box (PS1 px) | Width (PS1 px) | Grown sides (0/1/2: px) | Behind | Filler | Crop |",
              "|---|---|---|---|---|---|---|---|---|"]
    spots = sorted(((r, s) for r in results for s in r["spots"]), key=lambda rs: -rs[1]["pixels"])
    for r, s in spots[:60]:
        lines.append(f"| {r['dir']}/{r['frame']} | {s['pixels']} | {s['where']} | {s['ps1']} | {s['width_ps1']} | {s['sides_grown']} | "
                     f"{s['behind']} | {s['filler']} | {s.get('crop', '')} |")
    lines += ["", "## Around the biggest spots", "",
              "PS1 covers: of up to 12 points in the spot, how many the opaque track polygons as the game gave them cover (the "
              "PS1's picture has no gap there when they do); drawn covers: the same as drawn here; sky covers: how many a sky "
              "polygon covers (sky polygons are told apart only in dumps that flag them, 128). Near: opaque track polygons "
              "within 2 PS1 px (flags 1 grown, 2 opaque, 4 track/sky, 8 precise, miss << 4, 128 sky); moved: the most a "
              "corner moved from where the game gave it.", ""]
    for r, s in spots[:24]:
        e = s.get("explain")
        if not e:
            continue
        lines.append(f"### {r['dir']}/{r['frame']} {s['where']} {s['ps1']} ({s['pixels']} px, {s['width_ps1']} PS1 px, {s['behind']})")
        sky = f"sky covers {e['sky_cover']}/{e['samples']}" if e.get("sky_flag") else "sky not told apart (old dump)"
        lines.append(f"PS1 covers {e['raw_cover']}/{e['samples']}, drawn covers {e['drawn_cover']}/{e['samples']}, {sky}, "
                     f"two nearest share {e['shared_corners']} corner(s)")
        for n in e["near"]:
            row = n.get("piece_row")
            piece = (f" piece {n['piece']} (bit {row['bit']} fill {row['fill']}, sides shown/hidden/none "
                     f"{row['shown_sides']}/{row['hidden_sides']}/{row['lonely_sides']})") if row else ""
            lines.append(f"- #{n['packet']}{piece} flags {n['flags']} at {n['distance']} px, moved {n['moved']}: given {n['raw']} drawn {n['drawn']}")
        lines.append("")
    hidden_rows = [(r, h) for r in results for h in r.get("hidden_pieces", [])]
    if hidden_rows:
        lines += ["", "## Pieces the level hides, drawn only with --all-pieces", "",
                  "Each piece on the screen whose visibility bit is off and that the hidden-piece rule (shown neighbours "
                  "across 2+ edges) leaves out: how many of its edges have a shown neighbour, a hidden one, none.", ""]
        combos: dict[str, int] = {}
        for _, h in hidden_rows:
            key = f"{h['shown_sides']}/{h['hidden_sides']}/{h['lonely_sides']}"
            combos[key] = combos.get(key, 0) + 1
        lines.append("Sides shown/hidden/none: " + ", ".join(f"{k}: {v}" for k, v in sorted(combos.items(), key=lambda kv: -kv[1])))
        lines += ["", "| Frame | Piece | Block | Sides shown/hidden/none | Box (PS1 px) |", "|---|---|---|---|---|"]
        for r, h in hidden_rows[:200]:
            lines.append(f"| {r['dir']}/{r['frame']} | {h['piece']} | {h['block']} | "
                         f"{h['shown_sides']}/{h['hidden_sides']}/{h['lonely_sides']} | {h['box']} |")
    (out / "report.md").write_text("\n".join(lines) + "\n")
    (out / "report.json").write_text(json.dumps(results, indent=1))
    print(f"crack check: {out / 'report.md'}")
    return 1 if any(r["open"] for r in results) else 0


if __name__ == "__main__":
    sys.exit(main())

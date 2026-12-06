#!/usr/bin/env python3
"""Visual check: the same replay frames drawn at the PS1's resolution and in HD, and where they differ by more than
sharpness (a seam, a gap, a wrong colour, a shifted HUD piece).

    python3 tools/debug/visual_check.py --replay debug/reports/coco.ctrreplay
    python3 tools/debug/visual_check.py --replay coco.ctrreplay --frames 300,900,1500 --scale 6 --hd-text

Testing ground: record the title screen's demo race once (ctr_native --record, touch nothing, close after the
demo race) and check every visual change against it.

Both runs play the replay with the CRT effect off, at the same window size; only --render-scale differs (and HD text
or assets when asked). Each frame's two pictures are averaged over PS1-pixel blocks, so extra sharpness cancels out;
a block whose colour still differs by more than --threshold is marked. Results in --out (default debug/visual-check):
frame-NNNNNN-marked.png (the HD picture, marked blocks in magenta) and report.txt. Exit 1 when any block is marked.
Then `python3 tools/debug/frame_dump.py <out>/hd/frame-NNNNNN.txt --at X,Y` names what was drawn there.
"""
from __future__ import annotations

import argparse
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from replay_check import default_exe  # noqa: E402


def read_png(path: Path) -> tuple[int, int, bytes]:
    """The RGBA PNGs the frame dump writes (8-bit RGBA, filter 0 rows): width, height, pixels."""
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    at, idat, w, h = 8, b"", 0, 0
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + size]
        if kind == b"IHDR":
            w, h = struct.unpack(">II", body[:8])
        elif kind == b"IDAT":
            idat += body
        at += 12 + size
    raw = zlib.decompress(idat)
    stride = w * 4 + 1
    rows = []
    for y in range(h):
        line = raw[y * stride:(y + 1) * stride]
        assert line[0] == 0, f"{path}: only unfiltered rows are read"
        rows.append(line[1:])
    return w, h, b"".join(rows)


def write_png(path: Path, w: int, h: int, rgba: bytes) -> None:
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def blocks(w: int, h: int, rgba: bytes, bw: int, bh: int) -> list[list[tuple[float, float, float]]]:
    """The mean colour of each block, bw x bh blocks across and down."""
    out = []
    for by in range(bh):
        y0, y1 = by * h // bh, (by + 1) * h // bh
        row = []
        for bx in range(bw):
            x0, x1 = bx * w // bw, (bx + 1) * w // bw
            r = g = b = 0
            for y in range(y0, y1):
                line = rgba[(y * w + x0) * 4:(y * w + x1) * 4]
                r += sum(line[0::4])
                g += sum(line[1::4])
                b += sum(line[2::4])
            n = max(1, (x1 - x0) * (y1 - y0))
            row.append((r / n, g / n, b / n))
        out.append(row)
    return out


def recorded_args(replay: Path) -> list[str]:
    """What the replay was recorded with that playback needs too (its metadata.txt): --demo."""
    meta = replay.parent / "metadata.txt"
    return ["--demo"] if meta.is_file() and " --demo" in meta.read_text(errors="replace") else []


def run(exe: Path, replay: Path, out: Path, frames: str, scale: int, extra: list[str], timeout: int) -> str:
    command = [str(exe), "--replay", str(replay.resolve()), "--replay-bypass-header", "--replay-fast", "--crt", "off",
               "--render-scale", str(scale), "--frame-dump-at", frames, "--frame-dump-dir", str(out.resolve()), *recorded_args(replay), *extra]
    done = subprocess.run(command, cwd=exe.parent, capture_output=True, text=True, errors="replace", timeout=timeout)
    return done.stdout + done.stderr


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--replay", type=Path, required=True, help="a .ctrreplay (record one: ctr_native --record)")
    parser.add_argument("--exe", type=Path, default=None, help="the ctr_native build (default: build/)")
    parser.add_argument("--frames", default=",".join(str(n) for n in range(300, 6001, 300)), help="frames to compare")
    parser.add_argument("--scale", type=int, default=4, help="the HD run's render scale")
    parser.add_argument("--threshold", type=float, default=40.0, help="0-255: how far a block's colour may differ")
    parser.add_argument("--out", type=Path, default=ROOT / "debug" / "visual-check")
    parser.add_argument("--timeout", type=int, default=1800)
    parser.add_argument("extra", nargs="*", help="more ctr_native arguments for the HD run (after --)")
    args = parser.parse_args(argv)

    exe = (args.exe or default_exe()).resolve()
    if not exe.exists():
        print(f"visual check: no ctr_native at {exe} (build it first, or pass --exe)", file=sys.stderr)
        return 2
    ps1, hd = args.out / "ps1", args.out / "hd"
    for folder in (ps1, hd):
        folder.mkdir(parents=True, exist_ok=True)
        for old in folder.glob("frame-*"):
            old.unlink()
    print("visual check: PS1 run ...")
    log = run(exe, args.replay, ps1, args.frames, 1, [], args.timeout)
    print("visual check: HD run ...")
    log += run(exe, args.replay, hd, args.frames, args.scale, args.extra, args.timeout)
    (args.out / "runs.log").write_text(log)

    report, marked_frames = [], 0
    for a in sorted(ps1.glob("frame-*.png")):
        b = hd / a.name
        if not b.exists():
            report.append(f"{a.stem}: no HD picture")
            continue
        wa, ha, pa = read_png(a)
        wb, hb, pb = read_png(b)
        if (wa, ha) != (wb, hb):
            report.append(f"{a.stem}: sizes differ ({wa}x{ha} vs {wb}x{hb}); run both at one window size")
            continue
        bw, bh = 320, 240  # PS1 pixels: finer than the game's blocks of texels, coarser than HD's extra sharpness
        ma, mb = blocks(wa, ha, pa, bw, bh), blocks(wb, hb, pb, bw, bh)
        marks = []
        for by in range(bh):
            for bx in range(bw):
                d = max(abs(ma[by][bx][k] - mb[by][bx][k]) for k in range(3))
                if d > args.threshold:
                    marks.append((d, bx, by))
        if not marks:
            report.append(f"{a.stem}: same")
            continue
        marked_frames += 1
        picture = bytearray(pb)
        for _, bx, by in marks:
            for y in range(by * hb // bh, (by + 1) * hb // bh):
                for x in range(bx * wb // bw, (bx + 1) * wb // bw):
                    i = (y * wb + x) * 4
                    picture[i:i + 3] = bytes(((picture[i] + 255) // 2, picture[i + 1] // 2, (picture[i + 2] + 255) // 2))
        write_png(args.out / f"{a.stem}-marked.png", wb, hb, bytes(picture))
        worst = sorted(marks, reverse=True)[:8]
        report.append(f"{a.stem}: {len(marks)} blocks differ; worst at PS1 "
                      + ", ".join(f"({bx},{by}) by {d:.0f}" for d, bx, by in worst))
    if not report:
        report.append("no frames dumped: is the replay shorter than --frames? see runs.log")
    (args.out / "report.txt").write_text("\n".join(report) + "\n")
    print("\n".join(report))
    print(f"visual check: {marked_frames} frame(s) with marked blocks, in {args.out}")
    return 1 if marked_frames else 0


if __name__ == "__main__":
    sys.exit(main())

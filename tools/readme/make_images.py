"""Draws the README's pictures: docs/images/banner.svg, progress.svg, ai-assisted.svg and badges/*.svg.

Every picture is drawn here: the launcher's waving checkered flag (launcher/src/flag.ts, after game/RaceFlag.c), its
menu colours (launcher/src/style.css: the ORANGE gradient, the PERIWINKLE second colour, the teal box edge), the
game's built-in HD text letters (platform/native_font_traced.inc) for the titles, Inter and JetBrains Mono for the
small print, and Anton and League Gothic (SIL Open Font License) on the AI ASSISTED label. Letters are turned into
outlines so GitHub draws them the same everywhere. The screenshots in docs/images/screens/ are taken from the game.

    pip install fonttools
    python tools/readme/make_images.py [--fonts DIR]

DIR holds Inter-BlackItalic.otf, Inter-Bold.otf, Inter-SemiBold.otf, JetBrainsMono-Bold.ttf, Anton and League Gothic (default: the
system's font folders are searched). Change the numbers in STATUS when the decompile moves, then run it again.
"""

from __future__ import annotations

import argparse
import math
import os
import sys
from pathlib import Path

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "docs" / "images"

# What the pictures say. Keep in step with README.md's "Where it stands".
STATUS = {
    "funcs": 812,
    "funcs_all": 814,
    "bytes": 337_596,
    "bytes_all": 353_780,
    "hand_asm": 77,
    "psyq": 211,
    "date": "2026-12-06",
}

FONTS = {
    "display": "Inter-BlackItalic.otf",
    "bold": "Inter-Bold.otf",
    "semi": "Inter-SemiBold.otf",
    "mono": "JetBrainsMono-Bold.ttf",
    # the AI ASSISTED label: free look-alikes of the label fonts (Impact, Compacta), SIL OFL, from Google Fonts or
    # npm's @fontsource/anton and @fontsource/league-gothic
    "label_top": ("Anton-Regular.ttf", "anton-latin-400-normal.woff2"),
    "label_band": ("LeagueGothic-Regular.ttf", "league-gothic-latin-400-normal.woff2"),
}

# launcher/src/style.css and flag.ts
ORANGE = ("#ffc800", "#ff0000")
PERI = ("#c8c8ff", "#a0a0e1")
EDGE = "#00a080"  # the box edge rgb(0, 80, 64) added twice over the flag: what it reads as on screen
TOP = (28, 48, 148)
BOTTOM = (6, 10, 44)
NAVY = "#060a2c"


# ----------------------------------------------------------------------------------------------- lettering


class Font:
    def __init__(self, path: Path):
        self.f = TTFont(str(path))
        self.cmap = self.f.getBestCmap()
        self.gs = self.f.getGlyphSet()
        self.upm = self.f["head"].unitsPerEm
        self.hmtx = self.f["hmtx"]
        kern = {}
        # simple pair kerning from GPOS is left out: Inter's spacing reads fine at these sizes
        self.kern = kern

    def width(self, text: str, size: float, spacing: float = 0.0) -> float:
        s = size / self.upm
        w = 0.0
        for ch in text:
            g = self.cmap.get(ord(ch)) or self.cmap.get(ord("?"))
            w += self.hmtx[g][0] * s + spacing
        return w - (spacing if text else 0)

    def path(self, text: str, size: float, x: float, y: float, anchor: str = "start", spacing: float = 0.0) -> str:
        """The text's outline as one SVG path's d, its baseline at y."""
        w = self.width(text, size, spacing)
        if anchor == "middle":
            x -= w / 2
        elif anchor == "end":
            x -= w
        s = size / self.upm
        pen = SVGPathPen(self.gs, ntos=lambda v: f"{v:.1f}".rstrip("0").rstrip("."))
        cx = x
        for ch in text:
            g = self.cmap.get(ord(ch)) or self.cmap.get(ord("?"))
            tp = TransformPen(pen, (s, 0, 0, -s, cx, y))
            self.gs[g].draw(tp)
            cx += self.hmtx[g][0] * s + spacing
        return pen.getCommands()


class TracedFont:
    """The game's built-in HD text letters: platform/native_font_traced.inc (quadratic contours, 1000 to the em,
    y up), the classic Crash letters HD text draws with. Spaced as the game spaces its letters: each letter's own
    box and a small gap."""

    INC = ROOT / "platform" / "native_font_traced.inc"
    GAP = 40  # font units between two letters' boxes
    SPACE = 260

    def __init__(self):
        import re
        text = self.INC.read_text(encoding="utf-8")
        body = lambda name: text.split(name, 1)[1].split("};", 1)[0]
        self.points = [(int(a), int(b)) for a, b in re.findall(r"\{(-?\d+), (-?\d+)\}", body("s_nativeFontTracedPoints"))]
        self.contours = [int(n) for n in re.findall(r"(\d+),", body("s_nativeFontTracedContours[] = {"))]
        self.letters = {}
        for row in re.finditer(r"\{(-?\d+), (-?\d+), (-?\d+), (-?\d+), (\d+), (\d+), (\d+)\}, // '(.)'", text):
            v = [int(x) for x in row.groups()[:7]]
            if v[6]:
                self.letters[row.group(8)] = v

    def _adv(self, ch: str) -> float:
        if ch == " ":
            return self.SPACE
        l = self.letters.get(ch) or self.letters.get(ch.upper())
        return (l[2] - l[0] + self.GAP) if l else self.SPACE

    def width(self, text: str, size: float, spacing: float = 0.0) -> float:
        s = size / 1000
        return sum(self._adv(c) * s + spacing for c in text) - (self.GAP * s + spacing if text else 0)

    def path(self, text: str, size: float, x: float, y: float, anchor: str = "start", spacing: float = 0.0) -> str:
        w = self.width(text, size, spacing)
        if anchor == "middle":
            x -= w / 2
        elif anchor == "end":
            x -= w
        s = size / 1000
        f = lambda v: f"{v:.1f}".rstrip("0").rstrip(".")
        out = []
        cx = x
        for ch in text:
            l = self.letters.get(ch) or self.letters.get(ch.upper())
            if ch != " " and l:
                x0, _, _, _, first, fc, nc = l
                p = first
                for k in range(nc):
                    n = self.contours[fc + k]
                    pts = [((px >> 1) - x0, py, px & 1) for px, py in self.points[p:p + n]]
                    p += n
                    X = lambda q: f(cx + q[0] * s)
                    Y = lambda q: f(y - q[1] * s)
                    # start on an on-curve point, or the midpoint of the first two
                    st = next((i for i, q in enumerate(pts) if q[2]), None)
                    if st is None:
                        a, b = pts[0], pts[1 % n]
                        start = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, 1)
                        seq = pts[1:] + pts[:1]
                    else:
                        start = pts[st]
                        seq = pts[st + 1:] + pts[:st + 1]
                    d = [f"M{X(start)} {Y(start)}"]
                    ctrl = None
                    for q in seq + ([start] if st is None else []):
                        if q[2]:
                            d.append(f"Q{X(ctrl)} {Y(ctrl)} {X(q)} {Y(q)}" if ctrl else f"L{X(q)} {Y(q)}")
                            ctrl = None
                        else:
                            if ctrl:
                                mid = ((ctrl[0] + q[0]) / 2, (ctrl[1] + q[1]) / 2)
                                d.append(f"Q{X(ctrl)} {Y(ctrl)} {X(mid)} {Y(mid)}")
                            ctrl = q
                    if ctrl:
                        d.append(f"Q{X(ctrl)} {Y(ctrl)} {X(start)} {Y(start)}")
                    out.append("".join(d) + "Z")
            cx += self._adv(ch) * s + spacing
        return "".join(out)


def find_fonts(extra: str | None) -> dict[str, Font]:
    dirs = [Path(extra)] if extra else []
    dirs += [Path("/usr/share/fonts"), Path.home() / ".fonts", Path("C:/Windows/Fonts"), Path.home() / "AppData/Local/Microsoft/Windows/Fonts"]
    out = {}
    for key, names in FONTS.items():
        names = (names,) if isinstance(names, str) else names
        hit = None
        for d in dirs:
            if not d.is_dir():
                continue
            found = [f for n in names for f in d.rglob(n)]
            if found:
                hit = found[0]
                break
        if not hit:
            sys.exit(f"{names[0]} not found: install Inter, JetBrains Mono, Anton and League Gothic, or name their folder with --fonts")
        out[key] = Font(hit)
    out["game"] = TracedFont()
    return out


# ----------------------------------------------------------------------------------------------- the flag


def rgb(c) -> str:
    return "#%02x%02x%02x" % tuple(max(0, min(255, round(v))) for v in c)


def mix(a, b, k):
    return [v + (b[i] - v) * k for i, v in enumerate(a)]


def flag(w: float, h: float, sq: float, phase: float = 0.8) -> str:
    """launcher/src/flag.ts's draw(), once, as polygons."""
    amp = sq * 0.42
    cols = math.ceil(w / sq) + 3
    rows = math.ceil(h / sq) + 3

    def at(i, j):
        a = phase + i * 0.42 + j * 0.16
        return (i * sq + amp * 0.25 * math.cos(a), j * sq + amp * math.sin(a))

    out = [f'<rect width="{w}" height="{h}" fill="{rgb(mix(TOP, BOTTOM, 0.5))}"/>']
    for j in range(-2, rows):
        for i in range(-2, cols):
            p0, p1, p2, p3 = at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)
            lit = min(1, max(0, 0.5 - (p1[1] - p0[1]) / (amp * 1.2)))
            base = mix(TOP, BOTTOM, min(1, max(0, (p0[1] + sq / 2) / h)))
            col = mix(base, (255, 255, 255), 0.06 + 0.12 * lit) if (i + j) & 1 else mix(base, (0, 0, 0), 0.42 - 0.2 * lit)
            pts = " ".join(f"{x:.1f},{y:.1f}" for x, y in (p0, p1, p2, p3))
            out.append(f'<polygon points="{pts}" fill="{rgb(col)}" stroke="{rgb(col)}" stroke-width="1"/>')
    return "\n".join(out)


def gradients() -> str:
    return (
        f'<linearGradient id="orange" x1="0" y1="0" x2="0" y2="1"><stop offset="0.24" stop-color="{ORANGE[0]}"/>'
        f'<stop offset="0.84" stop-color="{ORANGE[1]}"/></linearGradient>'
        f'<linearGradient id="peri" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{PERI[0]}"/>'
        f'<stop offset="1" stop-color="{PERI[1]}"/></linearGradient>'
        f'<linearGradient id="stripe" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="{ORANGE[0]}"/>'
        f'<stop offset="1" stop-color="{ORANGE[1]}"/></linearGradient>'
    )


def lettering(d: str, fill: str = "url(#orange)", outline: float = 6.0, shadow: bool = True) -> str:
    """The game's menu lettering: a black outline under the gradient face, and a drop shadow."""
    s = []
    if shadow:
        s.append(f'<path d="{d}" fill="#000" fill-opacity="0.55" stroke="#000" stroke-opacity="0.55" stroke-width="{outline}" stroke-linejoin="round" transform="translate({outline * 0.5:.1f} {outline * 0.6:.1f})"/>')
    s.append(f'<path d="{d}" fill="#000" stroke="#000" stroke-width="{outline}" stroke-linejoin="round"/>')
    s.append(f'<path d="{d}" fill="{fill}"/>')
    return "\n".join(s)


def box(x, y, w, h, edge=EDGE, fill_opacity=0.5, sw=3.0) -> str:
    """A menu box: it halves what is behind it, a teal edge and a shadow to its right and below."""
    return (
        f'<rect x="{x + 8}" y="{y + 8}" width="{w}" height="{h}" fill="#000" fill-opacity="0.35"/>'
        f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="#000" fill-opacity="{fill_opacity}"/>'
        f'<rect x="{x + sw / 2}" y="{y + sw / 2}" width="{w - sw}" height="{h - sw}" fill="none" stroke="{edge}" stroke-width="{sw}"/>'
    )


def svg(w, h, label, body) -> str:
    esc = label.replace("&", "&amp;").replace("<", "&lt;").replace('"', "&quot;")
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" role="img" aria-label="{esc}">\n'
        f"<title>{esc}</title>\n{body}\n</svg>\n"
    )


# ----------------------------------------------------------------------------------------------- pictures


def banner(F, title_font: str = "game") -> str:
    W, H = 1280, 640
    T = F[title_font]
    st = STATUS
    pf = 100 * st["funcs"] / st["funcs_all"]
    b = [f"<defs>{gradients()}"
         '<radialGradient id="vig" cx="0.5" cy="0.42" r="0.75"><stop offset="0.35" stop-color="#000" stop-opacity="0"/>'
         '<stop offset="1" stop-color="#000" stop-opacity="0.7"/></radialGradient>'
         '<clipPath id="all"><rect width="1280" height="640"/></clipPath></defs>',
         f'<g clip-path="url(#all)">{flag(W, H, 64)}</g>',
         f'<rect width="{W}" height="{H}" fill="url(#vig)"/>']
    # the title box
    b.append(box(140, 70, 1000, 270, fill_opacity=0.55))
    b.append(lettering(T.path("CTR NATIVE", 215 if title_font == "game" else 150, W / 2, 238 if title_font == "game" else 228, "middle", spacing=6 if title_font == "game" else 2), outline=16))
    b.append(f'<path d="{F["mono"].path("CRASH TEAM RACING  ·  DECOMPILED  ·  NATIVE ON PC", 21, W / 2, 288, "middle", spacing=3.2)}" fill="url(#peri)"/>')
    # tagline
    b.append(lettering(T.path("REBUILT FROM SOURCE. PLAYED FROM YOUR OWN DISC.", 50 if title_font == "game" else 34, W / 2, 404, "middle", spacing=1.5), outline=6))
    # three cards
    cards = [
        ("DECOMPILED", f"{st['funcs']} / {st['funcs_all']} functions", f"{pf:.2f}% OF FUNCTIONS BYTE-EXACT"),
        ("NATIVE PC", "Windows · Linux", "NO EMULATOR · SDL3 · UP TO 8X"),
        ("LAUNCHER", "Drop your disc, press Play", "RECOMPILES ON YOUR PC"),
    ]
    cw, gap, top = 316, 26, 440
    x0 = (W - (3 * cw + 2 * gap)) / 2
    for k, (head, mid, foot) in enumerate(cards):
        x = x0 + k * (cw + gap)
        b.append(box(x, top, cw, 112, fill_opacity=0.6, sw=2.5))
        b.append(lettering(T.path(head, 36 if title_font == "game" else 26, x + 22, top + 42, spacing=1), outline=5, shadow=False))
        b.append(f'<path d="{F["semi"].path(mid, 21, x + 22, top + 72)}" fill="#ffffff"/>')
        b.append(f'<path d="{F["mono"].path(foot, 12.5, x + 22, top + 96, spacing=1.6)}" fill="url(#peri)"/>')
    # footer
    b.append(f'<path d="{F["mono"].path("GPL-3.0  ·  NO GAME FILES  ·  BRING YOUR OWN DISC", 13, 40, 604, spacing=2.4)}" fill="{PERI[1]}"/>')
    b.append(f'<path d="{F["mono"].path("github.com/BearddOddity/ctr-native", 14, W - 40, 604, "end", spacing=0.4)}" fill="{PERI[0]}"/>')
    b.append(f'<rect y="{H - 6}" width="{W}" height="6" fill="url(#stripe)"/>')
    label = (f"CTR Native: Crash Team Racing, decompiled and native on PC. {st['funcs']} of {st['funcs_all']} functions "
             "byte-exact. Rebuilt from source, played from your own disc.")
    return svg(W, H, label, "\n".join(b))


def progress(F) -> str:
    W, H = 1280, 270
    st = STATUS
    pf = st["funcs"] / st["funcs_all"]
    pb = st["bytes"] / st["bytes_all"]
    b = [f"<defs>{gradients()}"
         '<pattern id="chk" width="16" height="16" patternUnits="userSpaceOnUse"><rect width="16" height="16" fill="#fff"/>'
         '<rect width="8" height="8" fill="#000"/><rect x="8" y="8" width="8" height="8" fill="#000"/></pattern></defs>',
         f'<rect width="{W}" height="{H}" fill="{NAVY}"/>',
         box(16, 16, W - 40, H - 40, fill_opacity=0.0)]
    rows = [
        ("FUNCTIONS", pf, f"{st['funcs']} / {st['funcs_all']}", f"{100 * pf:.2f}%"),
        ("BYTES", pb, f"{st['bytes']:,} / {st['bytes_all']:,}", f"{100 * pb:.2f}%"),
    ]
    bx, bw = 250, 760
    for k, (name, frac, count, pct) in enumerate(rows):
        y = 46 + k * 90
        b.append(lettering(F["game"].path(name, 42, 220, y + 33, "end", spacing=1), outline=5, shadow=False))
        b.append(f'<rect x="{bx}" y="{y}" width="{bw}" height="38" fill="#000" stroke="#0b5a4a" stroke-width="3"/>')
        b.append(f'<rect x="{bx + 4}" y="{y + 4}" width="{(bw - 8) * frac:.1f}" height="30" fill="url(#orange)"/>')
        # the checkered finish line at the bar's end, as the launcher's progress bar has
        b.append(f'<rect x="{bx + bw - 22}" y="{y + 3}" width="18" height="32" fill="url(#chk)"/>')
        b.append(f'<path d="{F["mono"].path(count, 17, bx + 14, y + 68, spacing=0.5)}" fill="{PERI[0]}"/>')
        b.append(lettering(F["game"].path(pct, 46, bx + bw + 24, y + 35, spacing=1), outline=5, shadow=False))
    note = (f"BYTE-EXACT AGAINST THE RETAIL EXE  ·  {st['hand_asm']} HAND-WRITTEN ASM ROUTINES AND {st['psyq']} "
            f"PSY-Q LIBRARY FUNCTIONS STAY AS THEY ARE  ·  {st['date']}")
    b.append(f'<path d="{F["mono"].path(note, 11.5, W / 2, H - 42, "middle", spacing=1.1)}" fill="{PERI[1]}"/>')
    label = (f"Decompile progress: {st['funcs']} of {st['funcs_all']} game functions ({100 * pf:.2f}%) and "
             f"{100 * pb:.2f}% of bytes match the retail exe")
    return svg(W, H, label, "\n".join(b))


def ai_label(F) -> str:
    """Our AI ASSISTED label, in the spirit of a parental advisory sticker: three tiers on black in a white frame,
    the middle one reversed. Anton and League Gothic stand in for the sticker's Impact and Compacta."""
    W, H = 600, 400
    top, band, bottom = "HUMAN-DIRECTED", "AI ASSISTED", "DECOMPILATION"
    A, L = F["label_top"], F["label_band"]
    inner = W - 68

    def fit(font, text, maxh, spacing):
        s = maxh
        while font.width(text, s, spacing) > inner:
            s -= 1
        return s

    b = [f'<rect width="{W}" height="{H}" fill="#fff"/>', f'<rect x="10" y="10" width="{W - 20}" height="{H - 20}" fill="#000"/>']
    s1 = fit(A, top, 170, 2)
    y1 = 40 + s1 * 0.73
    b.append(f'<path d="{A.path(top, s1, W / 2, y1, "middle", spacing=2)}" fill="#fff"/>')
    by, bh = y1 + 22, H * 0.36
    b.append(f'<rect x="10" y="{by:.0f}" width="{W - 20}" height="{bh:.0f}" fill="#fff"/>')
    s2 = fit(L, band, bh * 1.15, 3)
    b.append(f'<path d="{L.path(band, s2, W / 2, by + bh / 2 + s2 * 0.36, "middle", spacing=3)}" fill="#000"/>')
    s3 = fit(L, bottom, (H - 10 - (by + bh)) * 1.05, 3)
    b.append(f'<path d="{L.path(bottom, s3, W / 2, by + bh + (H - 10 - by - bh) / 2 + s3 * 0.36, "middle", spacing=3)}" fill="#fff"/>')
    return svg(W, H, "HUMAN-DIRECTED, AI ASSISTED DECOMPILATION", "\n".join(b))


def badge(F, left: str, right: str, accent: str = ORANGE[0]) -> str:
    h = 30
    lw = F["mono"].width(left, 11.5, 1.2) + 26
    rw = F["bold"].width(right, 13) + 26
    w = math.ceil(lw + rw)
    b = [f"<defs>{gradients()}</defs>",
         f'<rect x="0.5" y="0.5" width="{w - 1}" height="{h - 1}" rx="4" fill="{NAVY}" stroke="{EDGE}"/>',
         f'<rect x="{lw:.1f}" y="2" width="{w - lw - 2:.1f}" height="{h - 4}" rx="3" fill="#000" fill-opacity="0.55"/>',
         f'<path d="{F["mono"].path(left, 11.5, 13, 19.2, spacing=1.2)}" fill="{PERI[0]}"/>',
         f'<path d="{F["bold"].path(right, 13, lw + 13, 19.6)}" fill="{accent}"/>']
    return svg(w, h, f"{left}: {right}", "\n".join(b))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--fonts", help="the folder holding the fonts")
    a = ap.parse_args()
    F = find_fonts(a.fonts)
    st = STATUS
    files = {
        "banner.svg": banner(F),
        "progress.svg": progress(F),
        "ai-assisted.svg": ai_label(F),
        "badges/decompiled.svg": badge(F, "DECOMPILED", f"{st['funcs']} / {st['funcs_all']} functions"),
        "badges/platforms.svg": badge(F, "RUNS ON", "Windows · Linux"),
        "badges/license.svg": badge(F, "LICENSE", "GPL-3.0"),
        "badges/game-files.svg": badge(F, "GAME FILES", "none · bring your own disc"),
        "badges/launcher.svg": badge(F, "LAUNCHER", "Tauri · Bun + Rust"),
        "badges/fork.svg": badge(F, "FORK OF", "CTR-tools/ctr-native"),
        "badges/ai.svg": badge(F, "AI", "assisted", "#ffffff"),
    }
    for name, text in files.items():
        p = OUT / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8", newline="\n")
        print(f"{p.relative_to(ROOT)}  {len(text.encode()) // 1024} KB")


if __name__ == "__main__":
    main()

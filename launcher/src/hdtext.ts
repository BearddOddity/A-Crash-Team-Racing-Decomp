// HD text in the launcher's own menus: the game's big font, rebuilt smooth from the player's disc (fonts\hd\0\),
// drawn letter by letter. Each letter is the PNG the game wrote: its shape cuts the line's gradient, as the game
// tints its letters, and its own shading (the black outline, the lit face) lies over that gradient.

import type { HdFont } from "./api";

/** The lettering's line height, in em (.gt's line-height). */
const LINE = 1.12;

function num(x: number): string {
  return String(Math.round(x * 10000) / 10000);
}

/** A space's width: the font's most usual advance (the game's spaces are as wide as a letter). */
export function spaceAdvance(font: HdFont): number {
  const seen = new Map<number, number>();
  for (const l of font.letters) seen.set(l.advance, (seen.get(l.advance) ?? 0) + 1);
  let best = 0;
  let most = 0;
  for (const [a, n] of seen) if (n > most || (n === most && a < best)) [best, most] = [a, n];
  return best;
}

/** The letters' classes, one per letter: its width, and its picture placed as the game places its quad. */
export function hdStyle(font: HdFont): string {
  const height = Math.max(1, ...font.letters.map((l) => l.height));
  const u = LINE / height;
  const m = font.margin;
  const out = [`.gt.hd .hs{width:${num(spaceAdvance(font) * u)}em}`];
  for (const l of font.letters) {
    const k = l.c.toString(16);
    const pos = `left:${num(-m * u)}em;top:${num(-m * u)}em;width:${num((l.w + 2 * m) * u)}em;height:${num((l.h + 2 * m) * u)}em`;
    out.push(
      `.gt.hd .h${k}{width:${num(l.advance * u)}em}`,
      `.gt.hd .h${k}>b{${pos};-webkit-mask-image:url(${l.url});mask-image:url(${l.url})}`,
      `.gt.hd .h${k}>b::after{background-image:url(${l.url})}`,
    );
  }
  return out.join("\n");
}

/** A line's letters as HD text, or null when the font lacks one of them (then the line keeps its usual lettering). */
export function hdLetters(font: HdFont | null, text: string): string | null {
  if (!font || !text.trim()) return null;
  const have = new Set(font.letters.map((l) => l.c));
  let html = "";
  for (const ch of text) {
    if (ch === " ") {
      html += `<i class="hs"></i>`;
      continue;
    }
    const c = ch.charCodeAt(0);
    if (!have.has(c)) return null;
    html += `<i class="h${c.toString(16)}"><b></b></i>`;
  }
  return html;
}

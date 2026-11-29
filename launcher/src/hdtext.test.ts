import { describe, expect, test } from "bun:test";
import type { HdFont } from "./api";
import { hdLetters, hdStyle, spaceAdvance } from "./hdtext";

const font: HdFont = {
  scale: 8,
  margin: 1,
  letters: [
    { c: 0x41, advance: 12, height: 16, w: 11, h: 14, url: "data:image/png;base64,QQ==" },
    { c: 0x42, advance: 12, height: 16, w: 11, h: 14, url: "data:image/png;base64,Qg==" },
    { c: 0x49, advance: 7, height: 16, w: 6, h: 14, url: "data:image/png;base64,SQ==" },
  ],
};

describe("HD text in the menus", () => {
  test("a line is drawn with the game's letters only when it has every one", () => {
    expect(hdLetters(font, "AB A")).toBe(`<i class="h41"><b></b></i><i class="h42"><b></b></i><i class="hs"></i><i class="h41"><b></b></i>`);
    expect(hdLetters(font, "ABC")).toBeNull();
    expect(hdLetters(null, "A")).toBeNull();
    expect(hdLetters(font, " ")).toBeNull();
  });

  test("each letter is as wide as its advance and its picture sits where the game puts its quad", () => {
    expect(spaceAdvance(font)).toBe(12);
    const css = hdStyle(font);
    // 1.12em per 16 game pixels: 12 -> 0.84em, the margin 1 -> 0.07em, 11 + 2 -> 0.91em
    expect(css).toContain(".gt.hd .h41{width:0.84em}");
    expect(css).toContain("left:-0.07em;top:-0.07em;width:0.91em;height:1.12em");
    expect(css).toContain("mask-image:url(data:image/png;base64,SQ==)");
    expect(css).toContain(".gt.hd .hs{width:0.84em}");
  });
});

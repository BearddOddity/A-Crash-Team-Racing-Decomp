import { describe, expect, test } from "bun:test";
import type { Settings, View } from "./api";
import { BIND, CHEATS, fontRow, CHEATS_TAB, CRASH, DEFAULT_KEYS, DEFAULT_PAD, bind, bindRows, keyName, mouseName, padAxisName, padButtonName, PAD_NAMES, resetBinds, stepPad, change, fixRow, fixTab, homeRows, updateHint, newProgress, onPhase, onStage, onStep, playLabel, settingsRows, shownTabs, stepRow, stepTab, targetPct, tick } from "./menu";

const RES = [
  { w: 1280, h: 800, aspect: "16:10" },
  { w: 1920, h: 1080, aspect: "16:9" },
  { w: 2560, h: 1440, aspect: "16:9" },
];

function settings(over: Partial<Settings> = {}): Settings {
  return {
    width: 1920,
    height: 1080,
    fullscreen: false,
    widescreen: true,
    true_widescreen: true,
    hud_widescreen: true,
    vsync: true,
    frame_rate: 30,
    intscale: false,
    upscale: 0,
    sharpness: 1,
    aa: 0,
    crt: 0,
    brightness: 0,
    texfilter: false,
    dither: 1,
    texture_distance: 0,
    precise_vertices: false,
    perspective_textures: false,
    hd_skins: false,
    renderscale: 1,
    keyboard: true,
    controller: true,
    xbox: true,
    playstation: true,
    other: true,
    vibration: true,
    menu_circle_back: false,
    keys: [...DEFAULT_KEYS],
    pad: [...DEFAULT_PAD],
    fov: 90,
    camera_distance: 100,
    skip_intro: false,
    unlock_all: false,
    quit_in_menu: true,
    show_cheats: false,
    cheat_wumpa: false,
    cheat_masks: false,
    cheat_turbos: false,
    cheat_bombs: false,
    cheat_invisible: false,
    cheat_engine: false,
    cheat_icy: false,
    cheat_turbo_pads: false,
    cheat_turbo_count: false,
    cheat_one_lap: false,
    cheat_super_hard: false,
    cheat_hard_adventure: false,
    mods: [],
    skins: [],
    costume_pick: false,
    hd_text: false,
    hd_assets: false,
    hud_overlay: false,
    font: "",
    ...over,
  };
}

function view(over: Partial<View> = {}): View {
  return {
    mode: "package",
    has_source: true,
    data_root: "C:\\CTR",
    settings: settings(),
    resolutions: RES,
    disc: { state: 1, bin: "ctr.bin", title: "found", detail: "" },
    disc_source: "",
    cover_key: "",
    status: "",
    detail: "",
    phase: "idle",
    busy: false,
    has_log: false,
    has_game: false,
    mods_found: [],
    crashes: [],
    skins_found: [],
    fonts_found: [],
    hd_key: "",
    version: "1.0.0",
    update_source: "releases",
    ...over,
  };
}

describe("home menu", () => {
  test("Play turns into Cancel while building and is greyed out while racing", () => {
    expect(playLabel(view())).toBe("PLAY");
    expect(playLabel(view({ busy: true, phase: "build" }))).toBe("CANCEL");
    expect(playLabel(view({ busy: true, phase: "playing" }))).toBe("RACING");
    const racing = homeRows(view({ busy: true, phase: "playing" }));
    expect(racing[0].enabled).toBe(false);
    expect(racing.find((r) => r.id === "disc")!.enabled).toBe(false);
  });

  test("CHECK FOR UPDATE says where it looks: releases for a package, merges for a checkout", () => {
    expect(updateHint(view())).toContain("newer release");
    expect(updateHint(view({ update_source: "merges" }))).toContain("pull requests merged");
    expect(homeRows(view()).find((r) => r.id === "update")?.hint).toBe(updateHint(view()));
  });

  test("rebuild needs the source and an idle launcher; the log needs a log", () => {
    expect(homeRows(view({ has_source: false })).find((r) => r.id === "rebuild")!.enabled).toBe(false);
    expect(homeRows(view()).find((r) => r.id === "log")!.enabled).toBe(false);
    expect(homeRows(view({ has_log: true })).find((r) => r.id === "log")!.enabled).toBe(true);
  });
});

describe("moving through a menu", () => {
  const rows = homeRows(view()); // play, disc, settings, rebuild, log (off), update, quit

  test("skips a row that can't be picked and wraps at both ends", () => {
    expect(stepRow(rows, 3, 1)).toBe(5);
    expect(stepRow(rows, 6, 1)).toBe(0);
    expect(stepRow(rows, 0, -1)).toBe(6);
    expect(stepRow(rows, 5, -1)).toBe(3);
  });

  test("Demo Mode is off the home menu (the game's --demo stays)", () => {
    expect(rows.some((r) => r.id === "demo")).toBe(false);
  });

  test("the update row checks when nothing is known, and says so when one is waiting", () => {
    expect(rows.find((r) => r.id === "update")!.label).toBe("CHECK FOR UPDATE");
    expect(homeRows(view({ busy: true, phase: "build" })).find((r) => r.id === "update")!.enabled).toBe(false);
  });

  test("a selection that went out of range or onto a greyed row is moved", () => {
    expect(fixRow(rows, 99)).toBe(6);
    expect(fixRow(rows, 4)).toBe(5);
    expect(fixRow(rows, -3)).toBe(0);
    expect(fixRow([], 2)).toBe(0);
  });
});

describe("settings", () => {
  test("each tab starts with the tabs row and ends with Back", () => {
    for (const tab of [0, 1, 2, 3, 4, 5]) {
      const rows = settingsRows(view(), tab);
      expect(rows[0].kind).toBe("tabs");
      expect(rows[rows.length - 1].id).toBe("back");
      for (const r of rows) expect(r.hint.length).toBeGreaterThan(0);
    }
  });

  test("HD text is off, its guide font none, until picked", () => {
    const fonts = ["Crash-a-like.ttf", "Other.otf"];
    const row = (v: View) => fontRow(v);
    expect(settingsRows(view(), 1).find((r) => r.id === "hd_text")!.value).toBe("OFF");
    expect(row(view()).value).toBe("NONE");
    expect(row(view()).enabled).toBe(false);
    // hidden for now (beard 2026-12-05): guide font, HD assets, HD skins, the fonts folder; their settings still work
    for (const id of ["font", "openfonts", "hd_assets", "hd_skins"]) expect(settingsRows(view({ settings: settings({ hd_text: true }) }), 1).some((r) => r.id === id)).toBe(false);
    const hd = change(settings(), "hd_text", 1, RES);
    expect(hd.hd_text).toBe(true);
    expect(row(view({ settings: hd })).enabled).toBe(true);
    const built = change(hd, "font", 1, RES, [], fonts);
    expect(built.font).toBe("crash-a-like");
    expect(row(view({ settings: built })).value).toBe("CRASH-A-LIKE (BUILT IN)");
    const on = change(built, "font", 1, RES, [], fonts);
    expect(on.font).toBe("Crash-a-like.ttf");
    expect(row(view({ settings: on, fonts_found: fonts })).value).toBe("CRASH-A-LIKE");
    expect(change(on, "font", 1, RES, [], fonts).font).toBe("Other.otf");
    expect(change(hd, "font", -1, RES, [], fonts).font).toBe("Other.otf");
    expect(change(built, "font", -1, RES, [], fonts).font).toBe("");
    // a font taken out of the folder says so; with none there the choice stays none
    expect(row(view({ settings: on })).value).toBe("MISSING");
    expect(change(hd, "font", 1, RES).font).toBe("crash-a-like");
    // HD assets: their own switch, off by default
    expect(change(settings(), "hd_assets", 1, RES).hd_assets).toBe(true);
  });

  test("texture distance cycles PS1, 2X, 4X", () => {
    expect(settingsRows(view(), 1).find((r) => r.id === "texture_distance")!.value).toBe("PS1");
    expect(change(settings(), "texture_distance", 1, RES).texture_distance).toBe(1);
    expect(change(settings(), "texture_distance", -1, RES).texture_distance).toBe(2);
    expect(change({ ...settings(), texture_distance: 2 }, "texture_distance", 1, RES).texture_distance).toBe(0);
  });

  test("dithering cycles off, PS1, fine", () => {
    expect(settingsRows(view(), 1).find((r) => r.id === "dither")!.value).toBe("PS1");
    expect(change(settings(), "dither", 1, RES).dither).toBe(2);
    expect(change(settings(), "dither", -1, RES).dither).toBe(0);
  });

  test("widescreen is ON (true, the HUD in shape) or OFF (4:3)", () => {
    expect(settingsRows(view(), 0).find((r) => r.id === "widescreen")!.value).toBe("ON");
    expect(settingsRows(view(), 0).some((r) => r.id === "hud_widescreen")).toBe(false);
    const off = change(settings(), "widescreen", 1, RES);
    expect(off.widescreen).toBe(false);
    expect(settingsRows(view({ settings: off }), 0).find((r) => r.id === "widescreen")!.value).toBe("OFF");
    const on = change(settings({ widescreen: false, true_widescreen: false, hud_widescreen: false }), "widescreen", -1, RES);
    expect([on.widescreen, on.true_widescreen, on.hud_widescreen]).toEqual([true, true, true]);
  });

  test("field of view and camera distance step and stop at their ends", () => {
    expect(settingsRows(view(), 0).find((r) => r.id === "fov")!.value).toBe("90°  PS1");
    expect(change(settings(), "fov", 1, RES).fov).toBe(95);
    expect(change(settings({ fov: 120 }), "fov", 1, RES).fov).toBe(120);
    expect(change(settings({ fov: 60 }), "fov", -1, RES).fov).toBe(60);
    expect(change(settings(), "camera_distance", -1, RES).camera_distance).toBe(90);
    expect(change(settings({ camera_distance: 200 }), "camera_distance", 1, RES).camera_distance).toBe(200);
  });

  test("every extra and cheat starts off and flips", () => {
    const open = settings({ show_cheats: true });
    for (const tab of [3, 4]) {
      // QUIT in the main menu changes no gameplay: the one extra that starts on.
      for (const r of settingsRows(view(), tab).filter((r) => r.kind === "toggle" && r.id !== "show_cheats" && r.id !== "quit_in_menu")) {
        expect(r.value).toBe("OFF");
        const on = change(open, r.id, 1, RES);
        expect((on as unknown as Record<string, boolean>)[r.id]).toBe(true);
      }
    }
  });

  test("QUIT in the main menu starts on and turns off", () => {
    const r = settingsRows(view(), 3).find((r) => r.id === "quit_in_menu");
    expect(r?.value).toBe("ON");
    expect(change(settings(), "quit_in_menu", 1, RES).quit_in_menu).toBe(false);
  });

  test("the Cheats tab opens only while Show cheats in Extras is on, and folding it away turns the cheats off", () => {
    expect(shownTabs(settings())).toEqual([0, 1, 2, 3, 5, 6]);
    expect(settingsRows(view(), 3).find((r) => r.id === "show_cheats")!.value).toBe("OFF");
    expect(stepTab(settings(), 3, 1)).toBe(5);
    expect(stepTab(settings(), 5, -1)).toBe(3);
    expect(stepTab(settings(), 5, 1)).toBe(6);
    expect(fixTab(settings(), CHEATS_TAB)).toBe(3);
    const open = change(settings(), "show_cheats", 1, RES);
    expect(shownTabs(open)).toEqual([0, 1, 2, 3, 4, 5, 6]);
    expect(stepTab(open, 3, 1)).toBe(CHEATS_TAB);
    expect(fixTab(open, CHEATS_TAB)).toBe(CHEATS_TAB);
    const on = change(change(open, "cheat_icy", 1, RES), "cheat_one_lap", 1, RES);
    expect([on.cheat_icy, on.cheat_one_lap]).toEqual([true, true]);
    const folded = change(on, "show_cheats", 1, RES);
    expect(folded.show_cheats).toBe(false);
    for (const c of CHEATS) expect(folded[c]).toBe(false);
    expect(change(folded, "show_cheats", 1, RES).cheat_icy).toBe(false);
  });

  test("the Crashes tab lists each report newest first, opens one with Enter and says when there are none", () => {
    expect(settingsRows(view(), 6).map((r) => [r.id, r.enabled])).toEqual([
      ["tabs", true],
      ["opencrashes", true],
      ["nocrashes", false],
      ["back", true],
    ]);
    const crash = { file: "crash-2026-12-05_04-12-33.txt", when: "2026-12-05 04:12:33", version: "v1", summary: "Access violation in X", code: "", fix: "" };
    const rows = settingsRows(view({ crashes: [crash] }), 6);
    expect(rows[2]).toMatchObject({ id: CRASH + crash.file, kind: "action", label: "2026-12-05 04:12:33", enabled: true });
    expect(rows[2].hint).toBe("Access violation in X. v1. Enter opens the report.");
    // A report with an error code shows it beside the time, and what to try first.
    const coded = { ...crash, summary: "The 60 FPS smoother read memory that wasn't there, while loading the main menu.", code: "60FPS-READ", fix: "Set Display > FRAME RATE back to 30, then play again." };
    const codedRows = settingsRows(view({ crashes: [coded] }), 6);
    expect(codedRows[2].label).toBe("2026-12-05 04:12:33  60FPS-READ");
    expect(codedRows[2].hint).toBe(
      "The 60 FPS smoother read memory that wasn't there, while loading the main menu. Set Display > FRAME RATE back to 30, then play again. v1. Enter opens the report.",
    );
    expect(rows[2].hint).toContain("Access violation in X");
    expect(stepTab(settings(), 5, 1)).toBe(6);
    expect(stepTab(settings(), 6, 1)).toBe(0);
  });

  test("mods are offered by folder, turn on in the order picked and a gone one can be turned off", () => {
    const v = view({ mods_found: ["HD Karts", "Night"], settings: settings({ mods: ["Gone"] }) });
    const rows = settingsRows(v, 5);
    expect(rows[1].id).toBe("openmods");
    expect(rows.filter((r) => r.kind === "toggle").map((r) => [r.label, r.value])).toEqual([
      ["HD KARTS", "OFF"],
      ["NIGHT", "OFF"],
      ["GONE", "MISSING"],
    ]);
    const night = change(v.settings, "mod:Night", 1, RES);
    expect(night.mods).toEqual(["Gone", "Night"]);
    expect(change(night, "mod:hd karts", 1, RES).mods).toEqual(["Gone", "Night", "hd karts"]);
    expect(change(night, "mod:gone", 1, RES).mods).toEqual(["Night"]);
    expect(v.settings.mods).toEqual(["Gone"]);
  });

  test("a skin is tried on per racer, Original takes it off, and only one per racer is on", () => {
    const found = [
      { folder: "Gold", character: "crash", name: "Gold Crash" },
      { folder: "Robot", character: "crash", name: "Robo Crash" },
      { folder: "Pink", character: "coco", name: "Pink Coco" },
    ];
    const v = view({ skins_found: found, settings: settings({ skins: ["Pink", "Gone"] }) });
    const rows = settingsRows(v, 5);
    expect(rows.find((r) => r.id === "costume_pick")!.value).toBe("OFF");
    expect(change(v.settings, "costume_pick", 1, RES, found).costume_pick).toBe(true);
    expect(settingsRows(view(), 5).some((r) => r.id === "costume_pick")).toBe(false);
    expect(rows.filter((r) => r.id.startsWith("skin")).map((r) => [r.id, r.label, r.value])).toEqual([
      ["skin:crash", "CRASH SKIN", "ORIGINAL"],
      ["skin:coco", "COCO SKIN", "PINK COCO"],
      ["skingone:Gone", "GONE", "MISSING"],
    ]);
    const gold = change(v.settings, "skin:crash", 1, RES, found);
    expect(gold.skins).toEqual(["Pink", "Gone", "Gold"]);
    const robot = change(gold, "skin:crash", 1, RES, found);
    expect(robot.skins).toEqual(["Pink", "Gone", "Robot"]);
    expect(change(robot, "skin:crash", 1, RES, found).skins).toEqual(["Pink", "Gone"]);
    expect(change(v.settings, "skin:crash", -1, RES, found).skins).toEqual(["Pink", "Gone", "Robot"]);
    expect(change(v.settings, "skin:coco", 1, RES, found).skins).toEqual(["Gone"]);
    expect(change(v.settings, "skingone:gone", 1, RES, found).skins).toEqual(["Pink"]);
  });

  test("upscaling holds pixel-perfect and FSR's sharpness; vibration only with controllers", () => {
    const row = (s: Settings) => settingsRows(view({ settings: s }), 1).find((r) => r.id === "upscale")!.value;
    expect(row(settings())).toBe("SHARP PIXELS");
    const pp = change(settings(), "upscale", 1, RES);
    expect([pp.upscale, pp.intscale, row(pp)]).toEqual([0, true, "PIXEL-PERFECT"]);
    const smooth = change(pp, "upscale", 1, RES);
    expect([smooth.upscale, smooth.intscale]).toEqual([1, false]);
    const soft = change(smooth, "upscale", 1, RES);
    expect([soft.upscale, soft.sharpness, row(soft)]).toEqual([2, 0, "FSR 1 SOFT"]);
    expect(row(settings({ upscale: 2, sharpness: 1 }))).toBe("FSR 1");
    const sharp = change(settings({ upscale: 2, sharpness: 1 }), "upscale", 1, RES);
    expect([sharp.sharpness, row(sharp)]).toEqual([2, "FSR 1 SHARP"]);
    expect(change(sharp, "upscale", 1, RES).upscale).toBe(0);
    expect(settingsRows(view(), 0).some((r) => r.id === "intscale")).toBe(false);
    expect(settingsRows(view(), 1).some((r) => r.id === "sharpness")).toBe(false);
    const off = settingsRows(view({ settings: settings({ controller: false }) }), 2);
    expect(off.find((r) => r.id === "vibration")!.enabled).toBe(false);
    for (const id of ["xbox", "playstation", "other"]) expect(off.some((r) => r.id === id)).toBe(false);
  });

  test("PS1 wobble effect: off keeps the fix on, on brings the wobble and warping back", () => {
    const fixed = settings({ precise_vertices: true, perspective_textures: true });
    const row = (s: Settings) => settingsRows(view({ settings: s }), 1).find((r) => r.id === "wobble")!.value;
    expect(row(fixed)).toBe("OFF");
    const wobble = change(fixed, "wobble", 1, RES);
    expect([wobble.precise_vertices, wobble.perspective_textures, row(wobble)]).toEqual([false, false, "ON"]);
    const back = change(wobble, "wobble", -1, RES);
    expect([back.precise_vertices, back.perspective_textures]).toEqual([true, true]);
    for (const id of ["precise_vertices", "perspective_textures"]) expect(settingsRows(view(), 1).some((r) => r.id === id)).toBe(false);
  });

  test("the resolution shows its aspect and steps through the list, wrapping", () => {
    expect(settingsRows(view(), 0).find((r) => r.id === "resolution")!.value).toBe("1920 × 1080  16:9");
    const up = change(settings(), "resolution", 1, RES);
    expect([up.width, up.height]).toEqual([2560, 1440]);
    const wrapped = change(up, "resolution", 1, RES);
    expect([wrapped.width, wrapped.height]).toEqual([1280, 800]);
  });

  test("a size set by hand moves onto the list's first or last entry", () => {
    const odd = settings({ width: 1000, height: 700 });
    expect(settingsRows(view({ settings: odd }), 0).find((r) => r.id === "resolution")!.value).toBe("1000 × 700");
    expect(change(odd, "resolution", 1, RES).width).toBe(1280);
    expect(change(odd, "resolution", -1, RES).width).toBe(2560);
  });

  test("choices wrap, brightness stops at its ends, toggles flip", () => {
    expect(change(settings({ upscale: 2, sharpness: 2 }), "upscale", 1, RES).upscale).toBe(0);
    expect(change(settings({ crt: 0 }), "crt", -1, RES).crt).toBe(3);
    expect(change(settings({ brightness: 2 }), "brightness", 1, RES).brightness).toBe(2);
    expect(change(settings({ brightness: -2 }), "brightness", -1, RES).brightness).toBe(-2);
    expect(change(settings({ renderscale: 1 }), "renderscale", -1, RES).renderscale).toBe(1);
    expect(change(settings({ renderscale: 7 }), "renderscale", 1, RES).renderscale).toBe(8);
    expect(change(settings({ renderscale: 8 }), "renderscale", 1, RES).renderscale).toBe(0);
    expect(change(settings({ renderscale: 0 }), "renderscale", 1, RES).renderscale).toBe(0);
    expect(change(settings({ renderscale: 0 }), "renderscale", -1, RES).renderscale).toBe(8);
    expect(change(settings(), "vsync", 1, RES).vsync).toBe(false);
    expect(change(settings(), "frame_rate", 1, RES).frame_rate).toBe(60);
    expect(change({ ...settings(), frame_rate: 60 }, "frame_rate", -1, RES).frame_rate).toBe(30);
  });

  test("the keyboard comes back on rather than leaving nothing to drive with", () => {
    const padOnly = change(settings(), "keyboard", 1, RES);
    expect(padOnly.keyboard).toBe(false);
    const neither = change(padOnly, "controller", 1, RES);
    expect(neither.controller).toBe(false);
    expect(neither.keyboard).toBe(true);
  });

  test("a change never touches the settings it was given", () => {
    const s = settings();
    change(s, "fullscreen", 1, RES);
    expect(s.fullscreen).toBe(false);
  });
});

describe("progress bar", () => {
  test("an update's stage creeps toward its end, the next stage carries on from there", () => {
    const p = newProgress();
    onPhase(p, "update", 0);
    onStage(p, 20, 94, 90, 0);
    expect(targetPct(p, 0)).toBeCloseTo(20);
    const atExpected = targetPct(p, 90_000);
    expect(atExpected).toBeGreaterThan(80);
    expect(atExpected).toBeLessThan(94);
    expect(targetPct(p, 3_600_000)).toBeLessThan(94);
    onStage(p, 96, 100, 2, 100_000);
    expect(targetPct(p, 100_000)).toBeCloseTo(96);
  });

  test("Play waits while an update runs", () => {
    const v = { busy: true, phase: "update" } as unknown as View;
    expect(playLabel(v)).toBe("UPDATING");
  });

  test("configure fills the first 6%, the build the rest", () => {
    const p = newProgress();
    onPhase(p, "configure", 0);
    onStep(p, 1, 2, 0);
    expect(targetPct(p, 0)).toBeCloseTo(3);
    onPhase(p, "build", 0);
    onStep(p, 50, 100, 0);
    expect(targetPct(p, 0)).toBeCloseTo(53);
  });

  test("a long step creeps toward the next one but never reaches it", () => {
    const p = newProgress();
    onPhase(p, "build", 0);
    onStep(p, 1, 10, 0);
    const at = 6 + 9.4;
    const next = 6 + 18.8;
    const later = targetPct(p, 60_000);
    expect(later).toBeGreaterThan(at);
    expect(later).toBeLessThan(next);
    expect(targetPct(p, 600_000)).toBeLessThan(next);
  });

  test("the bar eases forward and never goes back", () => {
    const p = newProgress();
    onPhase(p, "build", 0);
    onStep(p, 80, 100, 0);
    let shown = 0;
    for (let i = 0; i < 200; i++) shown = tick(p, 0);
    expect(shown).toBeGreaterThan(80);
    onStep(p, 10, 100, 1); // a step count that went back (another target started)
    expect(tick(p, 1)).toBeGreaterThanOrEqual(shown);
  });

  test("launching and playing show a full bar", () => {
    const p = newProgress();
    onPhase(p, "playing", 0);
    expect(targetPct(p, 0)).toBe(100);
  });
});

describe("binding pages", () => {
  test("browser keys, mouse buttons and pad buttons come out as the game names them", () => {
    expect(keyName("KeyC")).toBe("C");
    expect(keyName("Digit7")).toBe("7");
    expect(keyName("ShiftLeft")).toBe("Left Shift");
    expect(keyName("Numpad8")).toBe("Keypad 8");
    expect(keyName("ArrowUp")).toBe("Up");
    expect(keyName("Semicolon")).toBe("Semicolon");
    expect(keyName("F5")).toBe("F5");
    for (const kept of ["AltLeft", "MetaLeft", "F11", "Escape"]) expect(keyName(kept)).toBeUndefined();
    expect(mouseName(0)).toBe("Mouse Left");
    expect(mouseName(4)).toBe("Mouse X2");
    expect(padButtonName(0)).toBe("south");
    expect(padButtonName(6)).toBe("lefttrigger");
    expect(padAxisName(0, -0.9)).toBe("-leftx");
    expect(padAxisName(3, 0.9)).toBe("+righty");
  });

  test("a key another button had moves to that button's old key", () => {
    const s = bind(settings(), "keys", 0, "X"); // cross gets square's key
    expect(s.keys[0]).toBe("X");
    expect(s.keys[1]).toBe("C");
    const none = bind(s, "keys", 2, "none");
    expect(none.keys[2]).toBe("none");
    expect(none.keys.filter((k) => k === "none").length).toBe(1);
    expect(resetBinds(none, "keys").keys).toEqual(DEFAULT_KEYS);
    expect(settings().pad).toEqual(DEFAULT_PAD);
  });

  test("left and right step a pad row through every pad button, swapping too", () => {
    const s = stepPad(settings(), 0, 1); // south -> east, which circle had
    expect(s.pad[0]).toBe("east");
    expect(s.pad[2]).toBe("south");
    const back = stepPad(settings(), 0, -1); // south wraps to none
    expect(back.pad[0]).toBe(PAD_NAMES[PAD_NAMES.length - 1][0]);
  });

  test("rows: 16 buttons, put back and back; off under Controls greys them", () => {
    const rows = bindRows(view(), "pad", 3);
    expect(rows.length).toBe(18);
    expect(rows[0].id).toBe(`${BIND}0`);
    expect(rows[0].value).toBe("BOTTOM BUTTON  A");
    expect(rows[3].value).toBe("PRESS A BUTTON");
    expect(bindRows(view(), "keys")[4].value).toBe("LEFT SHIFT");
    expect(bindRows(view(), "keys")[0].kind).toBe("bind");
    const off = bindRows(view({ settings: settings({ keyboard: false }) }), "keys");
    expect(off.filter((r) => r.enabled).map((r) => r.id)).toEqual(["bindback"]);
    const controls = settingsRows(view(), 2).map((r) => r.id);
    expect(controls).toContain("bindkeys");
    expect(controls).toContain("bindpad");
  });
});

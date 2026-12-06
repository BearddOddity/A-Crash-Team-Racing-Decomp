// What each menu holds and how it moves: no DOM here, so bun test can hold it to the rules.

import type { Phase, Resolution, Settings, Skin, View } from "./api";

/** bind: a key binding, its value shown with no arrows (left and right change nothing). */
export type RowKind = "action" | "toggle" | "choice" | "tabs" | "bind";

export interface Row {
  id: string;
  kind: RowKind;
  label: string;
  /** a toggle's ON/OFF, a choice's current value */
  value?: string;
  enabled: boolean;
  hint: string;
}

export const TABS = ["DISPLAY", "GRAPHICS", "CONTROLS", "EXTRAS", "CHEATS", "MODS", "CRASHES"];
/** A crash report row's id: this, then its file name in crashes\. */
export const CRASH = "crash:";
/** CHEATS' place in TABS: it is there only while SHOW CHEATS (in Extras) is on. */
export const CHEATS_TAB = 4;

/** The tabs this player sees, by their place in TABS: CHEATS folds away while SHOW CHEATS is off. */
export function shownTabs(s: Settings): number[] {
  return TABS.map((_, k) => k).filter((k) => k !== CHEATS_TAB || s.show_cheats);
}

/** The tab `dir` steps from `tab` among the shown ones, wrapping; a tab that folded away steps from Extras. */
export function stepTab(s: Settings, tab: number, dir: number): number {
  const shown = shownTabs(s);
  const at = shown.indexOf(tab);
  const from = at < 0 ? shown.indexOf(CHEATS_TAB - 1) : at;
  return shown[(((from + dir) % shown.length) + shown.length) % shown.length];
}

/** `tab` if it is shown, else Extras (where SHOW CHEATS lives). */
export function fixTab(s: Settings, tab: number): number {
  return shownTabs(s).includes(tab) ? tab : CHEATS_TAB - 1;
}

/** The twelve cheats, as the game reads them ([extras] cheat_<name>). */
export const CHEATS = [
  "cheat_wumpa",
  "cheat_masks",
  "cheat_turbos",
  "cheat_bombs",
  "cheat_invisible",
  "cheat_engine",
  "cheat_icy",
  "cheat_turbo_pads",
  "cheat_turbo_count",
  "cheat_one_lap",
  "cheat_super_hard",
  "cheat_hard_adventure",
] as const;

/** UPSCALING's choices: the scaler, with pixel-perfect (integer scale) and FSR's sharpness folded in. */
export const UPSCALE = ["SHARP PIXELS", "PIXEL-PERFECT", "SMOOTH", "FSR 1 SOFT", "FSR 1", "FSR 1 SHARP"];
export const SHARPNESS = ["LOW", "MEDIUM", "HIGH"];
export const ANTIALIASING = ["OFF", "FXAA"];
export const CRT = ["OFF", "SCANLINES", "CURVED CRT", "TUBE TV"];
export const DITHER = ["OFF", "PS1", "FINE"];
const DITHER_HINT = [
  "No dithering: smooth colour gradients with no pattern over them.",
  "The PlayStation's own dither pattern, the size of its pixels.",
  "The same pattern on your screen's own pixels: barely visible at high resolutions.",
];
/** TEXTURE DISTANCE: how far away the track keeps its sharp textures ([graphics] texture_distance). */
export const TEXTURE_DISTANCE = ["PS1", "2X", "4X"];
const TEXTURE_DISTANCE_HINT = [
  "The PlayStation's: further away the track changes to blurrier textures and simpler pieces, as it did in 1999.",
  "The track keeps its sharp textures twice as far away before it changes to the blurrier ones.",
  "The track keeps its sharp textures four times as far away: sharp almost as far as you can see. The most polygons.",
];
export const BRIGHTNESS = ["DARKER", "DARK", "NORMAL", "BRIGHT", "BRIGHTER"];
export const MAX_RENDER_SCALE = 8;
/** WIDESCREEN is ON (true widescreen, the HUD keeping its shape) or OFF (4:3) (beard 2026-12-05: stretched and the
 *  widescreen HUD left the menu). */
const WIDESCREEN_HINT = [
  "The original 4:3 picture, with bars at the sides of a wider screen.",
  "Fills the screen without stretching: the race shows more to the left and right. The lap count, map and the rest keep their PlayStation shape in their corners.",
];

/** The guide font built into the game (Crash-a-Like's traced letters). */
export const BUILT_IN_FONT = "crash-a-like";

/** A guide font file's menu name: its name without the extension; "" is none. */
export function fontLabel(font: string): string {
  if (font === BUILT_IN_FONT) return "CRASH-A-LIKE (BUILT IN)";
  return font === "" ? "NONE" : font.replace(/\.(ttf|otf|ttc)$/i, "").toUpperCase();
}

export function upscaleIndex(s: Settings): number {
  if (s.upscale === 2) return 3 + Math.min(2, Math.max(0, s.sharpness));
  if (s.upscale === 1) return 2;
  return s.intscale ? 1 : 0;
}

/** PS1 WOBBLE EFFECT: ON when the fix (precise vertices, perspective textures) is off. */
export function wobbleOn(s: Settings): boolean {
  return !s.precise_vertices && !s.perspective_textures;
}
export const FOV = { min: 60, max: 120, step: 5, ps1: 90 };
export const CAMERA_DISTANCE = { min: 50, max: 200, step: 10, ps1: 100 };

export function fovLabel(n: number): string {
  return n === FOV.ps1 ? `${n}°  PS1` : `${n}°`;
}

export function cameraDistanceLabel(n: number): string {
  return n === CAMERA_DISTANCE.ps1 ? `${n}%  PS1` : `${n}%`;
}

/** Internal resolutions in menu order: 1X (the PS1's) to 8X, then NATIVE (0: the screen's own size). */
export const RENDER_SCALES = [1, 2, 3, 4, 5, 6, 7, 8, 0];

export function renderScaleLabel(n: number): string {
  if (n === 0) return "NATIVE";
  return n <= 1 ? "1X  PS1" : `${n}X`;
}

const UPSCALE_HINT = [
  "Sharp pixels: the original PlayStation picture, every pixel kept square and crisp.",
  "Sharp pixels, every scanline the same height where your screen size allows it exactly. It never zooms, shrinks or cuts the picture.",
  "Smooth: the picture is scaled up with bilinear filtering. Softer edges, no blocky pixels.",
  "AMD FSR 1: edge-aware upscaling to your resolution, sharpened lightly.",
  "AMD FSR 1: edge-aware upscaling to your resolution, then contrast-adaptive sharpening. The crispest picture at 1440p.",
  "AMD FSR 1, sharpened hard.",
];

export function playLabel(v: View): string {
  if (v.busy && v.phase === "update") return "UPDATING";
  if (v.busy && v.phase === "playing") return "RACING";
  if (v.busy && v.phase === "launch") return "STARTING";
  return v.busy ? "CANCEL" : "PLAY";
}

/** What CHECK FOR UPDATE does, by where it looks (launcher.ini [update] source). */
export function updateHint(v: View): string {
  return v.update_source === "merges"
    ? "Check GitHub for pull requests merged since your game's source was made, and take them in: the next Play rebuilds the game with them. Roll back from here too."
    : "Check GitHub for a newer release of CTR Launcher and take it in: the launcher and the game's source, then the next Play rebuilds the game. Your settings, saves and disc stay. Roll back from here too.";
}

export function homeRows(v: View): Row[] {
  // racing, or an update at work (it can't be cancelled halfway: Play waits for it)
  const racing = v.busy && (v.phase === "playing" || v.phase === "launch" || v.phase === "update");
  const updateAvailable = v.update?.available === true;
  return [
    { id: "play", kind: "action", label: playLabel(v), enabled: !racing, hint: "" },
    { id: "disc", kind: "action", label: "CHOOSE DISC", enabled: !v.busy, hint: "" },
    { id: "settings", kind: "action", label: "SETTINGS", enabled: true, hint: "" },
    { id: "rebuild", kind: "action", label: "REBUILD FROM SCRATCH", enabled: !v.busy && v.has_source, hint: "" },
    { id: "log", kind: "action", label: "SHOW LOG", enabled: v.has_log, hint: "" },
    { id: "update", kind: "action", label: updateAvailable ? "UPDATE AVAILABLE" : "CHECK FOR UPDATE", enabled: !v.busy, hint: updateAvailable ? "Click to take it in." : updateHint(v) },
    { id: "quit", kind: "action", label: "QUIT", enabled: true, hint: "" },
  ];
}

/** A mod's row id: this, then its folder name. */
export const MOD = "mod:";
/** A racer's skin row id: this, then the racer's own name; a skin whose folder is gone: SKIN_GONE, then the folder. */
export const SKIN = "skin:";
export const SKIN_GONE = "skingone:";

/** The 16 racers a skin can dress, by the game's own names, in its order (platform/native_skins.c). */
export const CHARACTERS = ["crash", "cortex", "tiny", "coco", "ngin", "dingo", "polar", "pura", "pinstripe", "papu", "roo", "joe", "ntropy", "pen", "fake", "oxide"];
export const RACER_NAMES: Record<string, string> = {
  crash: "CRASH",
  cortex: "CORTEX",
  tiny: "TINY",
  coco: "COCO",
  ngin: "N. GIN",
  dingo: "DINGODILE",
  polar: "POLAR",
  pura: "PURA",
  pinstripe: "PINSTRIPE",
  papu: "PAPU PAPU",
  roo: "RIPPER ROO",
  joe: "KOMODO JOE",
  ntropy: "N. TROPY",
  pen: "PENTA PENGUIN",
  fake: "FAKE CRASH",
  oxide: "N. OXIDE",
};

const same = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();

/** The skin a racer wears: the last one on for it, as the game reads the list. */
export function wornSkin(s: Settings, found: Skin[], character: string): Skin | undefined {
  let worn: Skin | undefined;
  for (const folder of s.skins) {
    const k = found.find((f) => same(f.folder, folder));
    if (k && k.character === character) worn = k;
  }
  return worn;
}

export function resolutionIndex(s: Settings, list: Resolution[]): number {
  return list.findIndex((r) => r.w === s.width && r.h === s.height);
}

function resolutionLabel(s: Settings, list: Resolution[]): string {
  const r = list[resolutionIndex(s, list)];
  return `${s.width} × ${s.height}` + (r ? `  ${r.aspect}` : "");
}

const onOff = (b: boolean) => (b ? "ON" : "OFF");

function toggle(id: keyof Settings, label: string, s: Settings, hint: string, enabled = true): Row {
  return { id, kind: "toggle", label, value: onOff(Boolean(s[id])), enabled, hint };
}

/** GUIDE FONT: hidden for now (beard 2026-12-05), with HD assets, HD skins and the fonts folder; their settings still work. */
export function fontRow(v: View): Row {
  const s = v.settings;
  const font = s.font;
  const missing = font !== "" && font !== BUILT_IN_FONT && !v.fonts_found.some((f) => same(f, font));
  let hint: string;
  if (missing) hint = `fonts\\${font} is not there any more, so each letter keeps its own shape. Left or right picks another.`;
  else if (font === BUILT_IN_FONT) hint = "Every letter takes the curves of Crash-a-Like, traced from its font file. Close to the disc's, but not the same shapes.";
  else if (font !== "") hint = `Every letter takes the curves of fonts\\${font}, in your disc letters' colours.`;
  else hint = "None: each letter rebuilt from your disc's own pixels, the most faithful. Left and right pick a font to guide the curves.";
  return { id: "font", kind: "choice", label: "GUIDE FONT", value: missing ? "MISSING" : fontLabel(font), enabled: s.hd_text, hint };
}

export function settingsRows(v: View, tab: number): Row[] {
  const s = v.settings;
  const rows: Row[] = [
    { id: "tabs", kind: "tabs", label: TABS[tab], enabled: true, hint: s.show_cheats ? "Left and right switch between Display, Graphics, Controls, Extras, Cheats, Mods and Crashes." : "Left and right switch between Display, Graphics, Controls, Extras, Mods and Crashes." },
  ];
  if (tab === 0) {
    rows.push(
      {
        id: "resolution",
        kind: "choice",
        label: "RESOLUTION",
        value: resolutionLabel(s, v.resolutions),
        enabled: true,
        hint: "The game's window: 16:9, 16:10, 4:3 or 21:9. A size set by hand in ctr_native.ini stays until you pick another.",
      },
      toggle("fullscreen", "FULLSCREEN", s, "The whole screen, no window border. Alt + Enter switches while you play."),
      toggle("widescreen", "WIDESCREEN", s, WIDESCREEN_HINT[s.widescreen ? 1 : 0]),
      toggle("vsync", "VSYNC", s, "No tearing: every frame waits for the screen's refresh."),
      {
        id: "frame_rate",
        kind: "choice",
        label: "FRAME RATE",
        value: s.frame_rate >= 60 ? "60 FPS" : "30 FPS",
        enabled: true,
        hint:
          s.frame_rate >= 60
            ? "Smoother motion: a picture halfway between each two of the game's own is shown in between. The game itself still runs at the PlayStation's speed, so races, racers and the race clock are unchanged. Menus and pauses stay at 30."
            : "The PlayStation's 30 frames a second. 60 FPS shows a picture in between each two, without speeding the game up.",
      },
      {
        id: "fov",
        kind: "choice",
        label: "FIELD OF VIEW",
        value: fovLabel(s.fov),
        enabled: true,
        hint: "How wide the race camera sees. 90° is the PlayStation's; wider shows more of the track around you.",
      },
      {
        id: "camera_distance",
        kind: "choice",
        label: "CAMERA DISTANCE",
        value: cameraDistanceLabel(s.camera_distance),
        enabled: true,
        hint: "How far behind your kart the race camera sits. 100% is the PlayStation's.",
      },
    );
  } else if (tab === 1) {
    rows.push(
      {
        id: "renderscale",
        kind: "choice",
        label: "INTERNAL RESOLUTION",
        value: renderScaleLabel(s.renderscale),
        enabled: true,
        hint: "Clarity only: the 3D is drawn with this much more detail. The picture and HUD stay the same size. 2X and up are sharper and cost more. Native uses every pixel of your screen.",
      },
      { id: "upscale", kind: "choice", label: "UPSCALING", value: UPSCALE[upscaleIndex(s)], enabled: true, hint: UPSCALE_HINT[upscaleIndex(s)] },
      { id: "aa", kind: "choice", label: "ANTI-ALIASING", value: ANTIALIASING[s.aa], enabled: true, hint: "FXAA smooths jagged polygon edges." },
      {
        id: "crt",
        kind: "choice",
        label: "CRT EFFECT",
        value: CRT[s.crt],
        enabled: true,
        hint: "The look of a 1999 TV. Scanlines draws its lines; Curved CRT adds an aperture mask, a gently curved picture and darker corners, still filling the screen. Tube TV is the whole TV: each line drawn as its beam did (thin where dark, wide and glowing where bright) through an aperture grille, on a curved glass screen with black around it.",
      },
      { id: "brightness", kind: "choice", label: "BRIGHTNESS", value: BRIGHTNESS[s.brightness + 2], enabled: true, hint: "Lifts or lowers the whole picture." },
      toggle("texfilter", "TEXTURE FILTER", s, "Smooths the 3D textures (the PlayStation drew them unfiltered)."),
      { id: "dither", kind: "choice", label: "DITHERING", value: DITHER[s.dither], enabled: true, hint: DITHER_HINT[s.dither] },
      {
        id: "texture_distance",
        kind: "choice",
        label: "TEXTURE DISTANCE",
        value: TEXTURE_DISTANCE[s.texture_distance] ?? TEXTURE_DISTANCE[0],
        enabled: true,
        hint: TEXTURE_DISTANCE_HINT[s.texture_distance] ?? TEXTURE_DISTANCE_HINT[0],
      },
      {
        id: "wobble",
        kind: "toggle",
        label: "PS1 WOBBLE EFFECT",
        value: onOff(wobbleOn(s)),
        enabled: true,
        hint: "The PlayStation's shaky 3D: every point rounded to a whole pixel (walls and karts shake as they move) and textures laid flat on the screen (the road bends as you drive past). Off keeps them steady.",
      },
      toggle("hd_text", "HD TEXT", s, "The game's own letters rebuilt smooth and drawn at your screen's full size (the 3D too, unless HUD overlay is on): the same shapes, colours and outline as the PlayStation's, without the square pixels. The launcher's menus use them too once the game has run."),
      toggle("hud_overlay", "HUD OVERLAY", s, "The HUD drawn on its own at your screen's full size, laid over the 3D: sharp at any internal resolution, and the 3D keeps the resolution you picked. The same HUD, only crisper. Off draws it into the picture as the PlayStation did. Not with the CRT look."),
    );
  } else if (tab === 3) {
    rows.push(
      toggle("skip_intro", "SKIP INTRO", s, "Straight to the title screen: no Sony voice, no copyright hold, and the Naughty Dog crate cut short."),
      toggle("unlock_all", "UNLOCK EVERYTHING", s, "Every hidden character, Turbo Track, the locked battle arenas and the scrapbook, as the game's own unlock codes give them. Saved with your profile, as theirs are."),
      toggle("quit_in_menu", "QUIT IN MAIN MENU", s, "Adds QUIT below the game's own main menu rows, so you can close the game from the title screen with the pad. Picking it closes the game as closing its window does."),
      toggle(
        "show_cheats",
        "SHOW CHEATS",
        s,
        s.show_cheats
          ? "The Cheats tab is open, next to this one. Turning this off folds it away and turns every cheat off."
          : "Opens a Cheats tab next to this one with the game's cheat codes, each a toggle of its own. While it is folded away every cheat is off.",
      ),
    );
  } else if (tab === 4) {
    rows.push(
      toggle("cheat_wumpa", "99 WUMPA FRUIT", s, "Every kart starts each race with 99 Wumpa fruit, so every weapon is its juiced-up version. The game turns this one off in Adventure and Time Trial."),
      toggle("cheat_masks", "INFINITE MASKS", s, "An Aku Aku or Uka Uka mask whenever you want one. The game turns this one off in Adventure and Time Trial."),
      toggle("cheat_turbos", "INFINITE TURBOS", s, "Turbo boosts in your item slot that never run out. The game turns this one off in Adventure and Time Trial."),
      toggle("cheat_bombs", "INFINITE BOMBS", s, "Bombs in your item slot that never run out. The game turns this one off in Adventure and Time Trial."),
      toggle("cheat_invisible", "INFINITE INVISIBILITY", s, "The invisibility item that never runs out."),
      toggle("cheat_engine", "SUPER ENGINE", s, "Every kart gets a faster engine. The game turns this one off in Adventure and Time Trial."),
      toggle("cheat_icy", "ICY TRACKS", s, "Every track is as slippery as ice."),
      toggle("cheat_turbo_pads", "SUPER TURBO PADS", s, "Turbo pads boost harder."),
      toggle("cheat_turbo_count", "TURBO COUNTER", s, "Your turbo boosts are counted on the HUD."),
      toggle("cheat_one_lap", "ONE LAP RACES", s, "Every race is a single lap."),
      toggle("cheat_super_hard", "SUPER HARD", s, "The toughest AI the game has."),
      toggle("cheat_hard_adventure", "HARD ADVENTURE", s, "Harder AI in Adventure mode."),
    );
  } else if (tab === 5) {
    rows.push({
      id: "openmods",
      kind: "action",
      label: "OPEN MODS FOLDER",
      enabled: true,
      hint: "Each mod is a folder in here, holding the files it replaces as CTR-tools names them (or bigfile\\NNN.bin), or a skin: a mod.ini with kind = skin and character = crash, and its model.ctr. Your disc is never changed: a mod you turn on is read over it while you play, a later one winning, and with every mod off you play the original.",
    });
    for (const name of v.mods_found) {
      const on = s.mods.some((m) => m.toLowerCase() === name.toLowerCase());
      rows.push({ id: MOD + name, kind: "toggle", label: name.toUpperCase(), value: onOff(on), enabled: true, hint: `Loads the files in mods\\${name} over the disc's.` });
    }
    for (const name of s.mods.filter((m) => !v.mods_found.some((f) => f.toLowerCase() === m.toLowerCase())))
      rows.push({ id: MOD + name, kind: "toggle", label: name.toUpperCase(), value: "MISSING", enabled: true, hint: `mods\\${name} is not there any more. Turn it off to forget it.` });
    if (v.skins_found.length > 0)
      rows.push(
        toggle(
          "costume_pick",
          "COSTUMES IN GAME",
          s,
          "On the character select screen, L1 and R1 (Shift on the keyboard) try on every skin in your mods folder for the racer you highlight, Original among them. Each player picks their own.",
        ),
      );
    for (const character of CHARACTERS.filter((c) => v.skins_found.some((k) => k.character === c))) {
      const on = wornSkin(s, v.skins_found, character);
      rows.push({
        id: SKIN + character,
        kind: "choice",
        label: `${RACER_NAMES[character]} SKIN`,
        value: on ? on.name.toUpperCase() : "ORIGINAL",
        enabled: true,
        hint: on
          ? `${RACER_NAMES[character]} wears ${on.name} (mods\\${on.folder}). Original puts the disc's ${RACER_NAMES[character]} back.`
          : `${RACER_NAMES[character]} as the disc has them. Left and right try on a skin from your mods folder.`,
      });
    }
    for (const name of s.skins.filter((m) => !v.skins_found.some((k) => k.folder.toLowerCase() === m.toLowerCase())))
      rows.push({ id: SKIN_GONE + name, kind: "toggle", label: name.toUpperCase(), value: "MISSING", enabled: true, hint: `The skin in mods\\${name} is not there any more. Turn it off to forget it.` });
  } else if (tab === 6) {
    rows.push({
      id: "opencrashes",
      kind: "action",
      label: "OPEN CRASH FOLDER",
      enabled: true,
      hint: "Each time the game crashes it saves a report here (what went wrong, where, the level, its last log lines) and a minidump beside it. Send the newest one along when you report a crash.",
    });
    if (v.crashes.length === 0)
      rows.push({ id: "nocrashes", kind: "action", label: "NO CRASHES YET", enabled: false, hint: "" });
    for (const c of v.crashes)
      rows.push({
        id: CRASH + c.file,
        kind: "action",
        label: c.code ? `${c.when}  ${c.code}`.toUpperCase() : c.when.toUpperCase(),
        enabled: true,
        hint: `${c.summary.replace(/\.$/, "")}. ${c.fix ? c.fix + " " : ""}${c.version}. Enter opens the report.`,
      });
  } else if (tab === 2) {
    rows.push(
      toggle("keyboard", "KEYBOARD & MOUSE", s, "Arrows steer · C gas · X brake · V item · Shift hop · Enter start · Space select, unless you bind them otherwise below."),
      toggle("controller", "CONTROLLERS", s, "Any gamepad, up to four players: Xbox, PlayStation, Switch, 8BitDo, the Steam Controller (no Steam needed), sticks, wheels and USB pads. Plug one in any time."),
      toggle("vibration", "VIBRATION", s, "Rumble on pads that have it.", s.controller),
      {
        id: "menu_circle_back",
        kind: "choice",
        label: "MENU BUTTONS",
        value: s.menu_circle_back ? "MODERN" : "PS1",
        enabled: true,
        hint: s.menu_circle_back
          ? "Modern: in menus ✕ (A) confirms and ○ (B) goes back. Races never change."
          : "PS1: in menus ✕ (A) and ○ (B) both confirm, △ (Y) and □ (X) go back, as on the disc. Races never change.",
      },
      { id: "bindkeys", kind: "action", label: "BIND KEYBOARD & MOUSE", enabled: s.keyboard, hint: "Pick the key or mouse button for each PlayStation button." },
      { id: "bindpad", kind: "action", label: "BIND CONTROLLER", enabled: s.controller, hint: "Pick the pad button for each PlayStation button: any pad, the Steam Controller's back grips and stick directions too. Every pad plugged in uses the same." },
    );
  }
  rows.push({ id: "back", kind: "action", label: "BACK", enabled: true, hint: "Back to Play. Settings are saved as you change them." });
  return rows;
}

/** The next selectable row from `sel` going `dir`, wrapping like the game's menus; `sel` when there is none. */
export function stepRow(rows: Row[], sel: number, dir: 1 | -1): number {
  for (let i = 1; i <= rows.length; i++) {
    const at = (((sel + dir * i) % rows.length) + rows.length) % rows.length;
    if (rows[at].enabled) return at;
  }
  return sel;
}

/** `sel` kept in range and on a selectable row. */
export function fixRow(rows: Row[], sel: number): number {
  if (rows.length === 0) return 0;
  const at = Math.min(Math.max(sel, 0), rows.length - 1);
  return rows[at].enabled ? at : stepRow(rows, at, 1);
}

function wrap(i: number, n: number): number {
  return ((i % n) + n) % n;
}

/** A toggle flipped or a choice moved by `dir`; something always drives the kart. */
export function change(s: Settings, id: string, dir: 1 | -1, list: Resolution[], skins: Skin[] = [], fonts: string[] = []): Settings {
  const n: Settings = { ...s };
  switch (id) {
    case "resolution": {
      const at = resolutionIndex(s, list);
      const next = at < 0 ? (dir > 0 ? 0 : list.length - 1) : wrap(at + dir, list.length);
      n.width = list[next].w;
      n.height = list[next].h;
      break;
    }
    case "upscale": {
      const at = wrap(upscaleIndex(s) + dir, UPSCALE.length);
      n.upscale = at <= 1 ? 0 : at === 2 ? 1 : 2;
      n.intscale = at === 1;
      if (at >= 3) n.sharpness = at - 3;
      break;
    }
    case "wobble": {
      const on = !wobbleOn(s);
      n.precise_vertices = !on;
      n.perspective_textures = !on;
      break;
    }
    case "sharpness":
      n.sharpness = wrap(s.sharpness + dir, SHARPNESS.length);
      break;
    case "aa":
      n.aa = wrap(s.aa + dir, ANTIALIASING.length);
      break;
    case "menu_circle_back":
      n.menu_circle_back = !s.menu_circle_back;
      break;
    case "dither":
      n.dither = wrap(s.dither + dir, DITHER.length);
      break;
    case "texture_distance":
      n.texture_distance = wrap(s.texture_distance + dir, TEXTURE_DISTANCE.length);
      break;
    case "frame_rate":
      n.frame_rate = s.frame_rate >= 60 ? 30 : 60;
      break;
    case "crt":
      n.crt = wrap(s.crt + dir, CRT.length);
      break;
    case "brightness":
      n.brightness = Math.min(2, Math.max(-2, s.brightness + dir));
      break;
    case "widescreen":
      // ON is true widescreen with the HUD in shape, always
      n.widescreen = !s.widescreen;
      n.true_widescreen = true;
      n.hud_widescreen = true;
      break;
    case "fov":
      n.fov = Math.min(FOV.max, Math.max(FOV.min, s.fov + dir * FOV.step));
      break;
    case "camera_distance":
      n.camera_distance = Math.min(CAMERA_DISTANCE.max, Math.max(CAMERA_DISTANCE.min, s.camera_distance + dir * CAMERA_DISTANCE.step));
      break;
    case "font": {
      const options = ["", BUILT_IN_FONT, ...fonts];
      const at = options.findIndex((f) => same(f, s.font));
      n.font = at < 0 ? options[dir > 0 ? Math.min(1, options.length - 1) : 0] : options[wrap(at + dir, options.length)];
      break;
    }
    case "renderscale":
      {
        const at = Math.max(0, RENDER_SCALES.indexOf(s.renderscale));
        n.renderscale = RENDER_SCALES[Math.min(RENDER_SCALES.length - 1, Math.max(0, at + dir))];
      }
      break;
    default: {
      if (id.startsWith(SKIN)) {
        const character = id.slice(SKIN.length);
        const options = [undefined, ...skins.filter((k) => k.character === character)];
        const worn = wornSkin(s, skins, character);
        const at = Math.max(0, options.findIndex((k) => k?.folder === worn?.folder));
        const next = options[wrap(at + dir, options.length)];
        n.skins = s.skins.filter((m) => !skins.some((k) => k.character === character && same(k.folder, m)));
        if (next) n.skins.push(next.folder);
        break;
      }
      if (id.startsWith(SKIN_GONE)) {
        n.skins = s.skins.filter((m) => !same(m, id.slice(SKIN_GONE.length)));
        break;
      }
      if (id.startsWith(MOD)) {
        const name = id.slice(MOD.length);
        const on = s.mods.some((m) => m.toLowerCase() === name.toLowerCase());
        n.mods = on ? s.mods.filter((m) => m.toLowerCase() !== name.toLowerCase()) : [...s.mods, name];
        break;
      }
      const key = id as keyof Settings;
      if (typeof s[key] === "boolean") (n as unknown as Record<string, boolean>)[key] = !s[key];
      // A folded-away Cheats tab is no cheats: nothing the player can't see changes their race.
      if (id === "show_cheats" && !n.show_cheats) for (const c of CHEATS) n[c] = false;
    }
  }
  if (!n.keyboard && !n.controller) n.keyboard = true;
  return n;
}

// ---------------------------------------------------------------------------------------------------------
// The progress bar: copy, configure (the first 6%), then the build's steps, with a gentle creep while one
// long step runs (main.c alone takes a while) so the bar never looks stuck. Update and Roll Back send stages
// instead (`at` -> `to` over about `secs`), and the bar creeps across each one the same way.

export interface Progress {
  phase: Phase;
  done: number;
  total: number;
  stepTick: number;
  avgStepMs: number;
  shown: number;
  /** the update stage under way: from `at` toward `to` percent, expected to take `stageMs` */
  at: number;
  to: number;
  stageMs: number;
}

export function newProgress(phase: Phase = "idle"): Progress {
  return { phase, done: 0, total: 0, stepTick: 0, avgStepMs: 400, shown: 0, at: 0, to: 0, stageMs: 0 };
}

export function targetPct(p: Progress, now: number): number {
  switch (p.phase) {
    case "copy":
      return p.total > 0 ? (100 * p.done) / p.total : 0;
    case "configure":
      return 6 * (p.total > 0 ? p.done / p.total : 0);
    case "build": {
      if (p.total <= 0) return 6;
      const base = 6 + (94 * p.done) / p.total;
      const next = 6 + (94 * Math.min(p.done + 1, p.total)) / p.total;
      let f = (now - p.stepTick) / (p.avgStepMs * 3 + 1);
      f = f / (1 + f); // approaches 1, never reaches it
      return base + (next - base) * 0.9 * f;
    }
    case "update": {
      // about 90% of the way at the expected time, never all the way until the next stage says so
      const f = p.stageMs > 0 ? 1 - Math.exp((-2.3 * (now - p.stepTick)) / p.stageMs) : 0;
      return p.at + (p.to - p.at) * 0.97 * f;
    }
    case "launch":
    case "playing":
    case "done":
      return 100;
    default:
      return p.shown;
  }
}

export function onStep(p: Progress, done: number, total: number, now: number): void {
  if (p.phase === "build" && done > p.done && p.done > 0) {
    const ms = (now - p.stepTick) / (done - p.done);
    p.avgStepMs = p.avgStepMs * 0.8 + ms * 0.2;
  }
  if (done !== p.done || total !== p.total) p.stepTick = now;
  p.done = done;
  p.total = total;
}

export function onStage(p: Progress, at: number, to: number, secs: number, now: number): void {
  p.phase = "update";
  p.at = at;
  p.to = to;
  p.stageMs = Math.max(secs, 0.1) * 1000;
  p.stepTick = now;
}

export function onPhase(p: Progress, phase: Phase, now: number): void {
  p.phase = phase;
  p.stepTick = now;
  p.done = 0;
  p.total = 0;
  if (phase === "copy" || phase === "configure" || phase === "update") p.shown = 0;
  if (phase === "update") p.at = p.to = p.stageMs = 0;
}

/** One animation tick: the bar eases toward where the work is, and never goes back. */
export function tick(p: Progress, now: number): number {
  const target = Math.max(targetPct(p, now), p.shown);
  p.shown += (target - p.shown) * 0.25;
  if (target - p.shown < 0.05) p.shown = target;
  return p.shown;
}

// ---------------------------------------------------------------------------------------------------------
// Bindings: the BIND KEYBOARD & MOUSE and BIND CONTROLLER pages. The game reads them as [input] key_<button>
// and pad_<button> (platform/native_input.c); the names here are the ones it knows.

/** The PlayStation buttons, in the game's order (g_nativeConfigBindNames). */
export const BINDS = ["cross", "square", "circle", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select", "up", "down", "left", "right"];
const BIND_LABELS = ["CROSS  GAS", "SQUARE  BRAKE", "CIRCLE  ITEM", "TRIANGLE", "L1  HOP", "R1  HOP", "L2", "R2", "L3", "R3", "START  PAUSE", "SELECT", "UP", "DOWN", "LEFT  STEER", "RIGHT  STEER"];
/** The game's own keys and pad buttons, as it has them with nothing bound. */
export const DEFAULT_KEYS = ["C", "X", "V", "Z", "Left Shift", "Right Shift", "Left Ctrl", "Right Ctrl", "[", "]", "Return", "Space", "Up", "Down", "Left", "Right"];
export const DEFAULT_PAD = ["south", "west", "east", "north", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "leftstick", "rightstick", "start", "back", "dpup", "dpdown", "dpleft", "dpright"];

/** Every pad binding the game reads, in the order left and right step through them, and how it reads on screen.
 *  By where a button sits, so any pad works: Xbox, PlayStation, Switch, Steam Controller (its back grips are the
 *  paddles), 8BitDo, and generic pads SDL lays out the same way. */
export const PAD_NAMES: [string, string][] = [
  ["south", "BOTTOM BUTTON  A"],
  ["east", "RIGHT BUTTON  B"],
  ["west", "LEFT BUTTON  X"],
  ["north", "TOP BUTTON  Y"],
  ["leftshoulder", "LB  L1"],
  ["rightshoulder", "RB  R1"],
  ["lefttrigger", "LT  L2"],
  ["righttrigger", "RT  R2"],
  ["leftstick", "LEFT STICK PRESS"],
  ["rightstick", "RIGHT STICK PRESS"],
  ["back", "BACK  SELECT"],
  ["start", "START"],
  ["guide", "HOME BUTTON"],
  ["dpup", "D-PAD UP"],
  ["dpdown", "D-PAD DOWN"],
  ["dpleft", "D-PAD LEFT"],
  ["dpright", "D-PAD RIGHT"],
  ["misc1", "SHARE  CAPTURE"],
  ["leftpaddle1", "LEFT BACK GRIP"],
  ["rightpaddle1", "RIGHT BACK GRIP"],
  ["leftpaddle2", "LEFT BACK GRIP 2"],
  ["rightpaddle2", "RIGHT BACK GRIP 2"],
  ["touchpad", "TOUCHPAD PRESS"],
  ["-leftx", "LEFT STICK LEFT"],
  ["+leftx", "LEFT STICK RIGHT"],
  ["-lefty", "LEFT STICK UP"],
  ["+lefty", "LEFT STICK DOWN"],
  ["-rightx", "RIGHT STICK LEFT"],
  ["+rightx", "RIGHT STICK RIGHT"],
  ["-righty", "RIGHT STICK UP"],
  ["+righty", "RIGHT STICK DOWN"],
  ["none", "NONE"],
];

export type BindKind = "keys" | "pad";

/** A browser's KeyboardEvent.code as SDL names the key (the game's SDL_GetScancodeFromName); undefined: not one
 *  the game can be given. ';' and '#' start a comment in the ini file, so those two go by name. */
const CODE_NAMES: Record<string, string> = {
  Enter: "Return",
  Escape: "Escape",
  Backspace: "Backspace",
  Tab: "Tab",
  Space: "Space",
  Minus: "-",
  Equal: "=",
  BracketLeft: "[",
  BracketRight: "]",
  Backslash: "\\",
  Semicolon: "Semicolon",
  Quote: "'",
  Backquote: "`",
  Comma: ",",
  Period: ".",
  Slash: "/",
  IntlBackslash: "NonUSBackslash",
  CapsLock: "CapsLock",
  PrintScreen: "PrintScreen",
  ScrollLock: "ScrollLock",
  Pause: "Pause",
  Insert: "Insert",
  Home: "Home",
  PageUp: "PageUp",
  Delete: "Delete",
  End: "End",
  PageDown: "PageDown",
  ArrowRight: "Right",
  ArrowLeft: "Left",
  ArrowDown: "Down",
  ArrowUp: "Up",
  NumLock: "Numlock",
  NumpadDivide: "Keypad /",
  NumpadMultiply: "Keypad *",
  NumpadSubtract: "Keypad -",
  NumpadAdd: "Keypad +",
  NumpadEnter: "Keypad Enter",
  NumpadDecimal: "Keypad .",
  ContextMenu: "Application",
  ShiftLeft: "Left Shift",
  ShiftRight: "Right Shift",
  ControlLeft: "Left Ctrl",
  ControlRight: "Right Ctrl",
};

/** Keys the game keeps for itself: Alt (Alt + Enter, and Alt silences the keyboard), the Windows key, F11 (full
 *  screen) and Escape (cancels a binding here). */
export const RESERVED_KEYS = ["AltLeft", "AltRight", "MetaLeft", "MetaRight", "OSLeft", "OSRight", "F11", "Escape"];

export function keyName(code: string): string | undefined {
  if (RESERVED_KEYS.includes(code)) return undefined;
  let m = /^Key([A-Z])$/.exec(code);
  if (m) return m[1];
  m = /^Digit([0-9])$/.exec(code);
  if (m) return m[1];
  m = /^Numpad([0-9])$/.exec(code);
  if (m) return `Keypad ${m[1]}`;
  m = /^F([0-9]{1,2})$/.exec(code);
  if (m && Number(m[1]) >= 1 && Number(m[1]) <= 24) return `F${m[1]}`;
  return CODE_NAMES[code];
}

/** A mouse button (MouseEvent.button) as the game names it. */
export function mouseName(button: number): string | undefined {
  return ["Mouse Left", "Mouse Middle", "Mouse Right", "Mouse X1", "Mouse X2"][button];
}

/** A pad's button (the browser's standard layout) or a stick pushed past half way, as the game names it. */
export function padButtonName(index: number): string | undefined {
  return ["south", "east", "west", "north", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "back", "start", "leftstick", "rightstick", "dpup", "dpdown", "dpleft", "dpright", "guide"][index];
}
export function padAxisName(axis: number, value: number): string | undefined {
  const name = ["leftx", "lefty", "rightx", "righty"][axis];
  return name ? `${value < 0 ? "-" : "+"}${name}` : undefined;
}

export function bindLabel(kind: BindKind, name: string): string {
  if (kind === "pad") return PAD_NAMES.find(([n]) => same(n, name))?.[1] ?? name.toUpperCase();
  if (same(name, "none")) return "NONE";
  if (same(name, "semicolon")) return ";";
  return name.toUpperCase();
}

/** The binding page's title. */
export function bindTitle(kind: BindKind): string {
  return kind === "keys" ? "KEYBOARD & MOUSE" : "CONTROLLER";
}

/** `listening`: the button whose key or pad button is being waited for. */
export function bindRows(v: View, kind: BindKind, listening = -1): Row[] {
  const s = v.settings;
  const list = kind === "keys" ? s.keys : s.pad;
  const on = kind === "keys" ? s.keyboard : s.controller;
  const rows: Row[] = BINDS.map((b, i) => {
    const wait = i === listening;
    const value = wait ? (kind === "keys" ? "PRESS A KEY" : "PRESS A BUTTON") : bindLabel(kind, list[i] ?? "none");
    const hint = wait
      ? kind === "keys"
        ? "Press the key or mouse button for it. Delete leaves it with none, Esc keeps what it had."
        : "Press the button on your pad, or push a stick. Esc keeps what it had. A pad the launcher can't read (a Steam Controller with Steam closed) picks with left and right instead."
      : kind === "keys"
        ? "Enter (or a click), then the key or mouse button. A key another button had moves to that button's old key."
        : "Enter, then the pad button; or left and right step through every button there is, back grips and stick directions too. One another button had moves to that button's old one.";
    return { id: `${BIND}${i}`, kind: kind === "keys" ? "bind" : "choice", label: BIND_LABELS[i], value, enabled: on, hint };
  });
  const what = kind === "keys" ? "keys" : "pad buttons";
  rows.push({ id: "bindreset", kind: "action", label: "PUT THE GAME'S OWN BACK", enabled: on, hint: `Every button back on the game's own ${what}.` });
  rows.push({ id: "bindback", kind: "action", label: "BACK", enabled: true, hint: on ? "Back to Controls. Bindings are saved as you change them." : `${kind === "keys" ? "The keyboard" : "Controllers"} is off under Controls.` });
  return rows;
}

/** A binding row's id: this, then the button's place in BINDS. */
export const BIND = "bind:";

/** `name` bound to button `i`; a button that had it takes `i`'s old binding, so nothing is lost or doubled. */
export function bind(s: Settings, kind: BindKind, i: number, name: string): Settings {
  const list = [...(kind === "keys" ? s.keys : s.pad)];
  const old = list[i];
  if (!same(name, "none")) {
    const j = list.findIndex((n, k) => k !== i && same(n, name));
    if (j >= 0) list[j] = old;
  }
  list[i] = name;
  return kind === "keys" ? { ...s, keys: list } : { ...s, pad: list };
}

/** Left or right on a pad row: the next pad button in PAD_NAMES (swapping as `bind` does). */
export function stepPad(s: Settings, i: number, dir: 1 | -1): Settings {
  const at = PAD_NAMES.findIndex(([n]) => same(n, s.pad[i] ?? "none"));
  return bind(s, "pad", i, PAD_NAMES[wrap(Math.max(at, 0) + dir, PAD_NAMES.length)][0]);
}

export function resetBinds(s: Settings, kind: BindKind): Settings {
  return kind === "keys" ? { ...s, keys: [...DEFAULT_KEYS] } : { ...s, pad: [...DEFAULT_PAD] };
}

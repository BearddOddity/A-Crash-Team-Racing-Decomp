// The launcher's Rust side (src-tauri/src/main.rs), or a stand-in when the page runs in a plain browser
// (`bun run dev`, the screenshots): demo.ts plays a disc and a build so every screen can be seen.

import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";
import { getCurrentWebview } from "@tauri-apps/api/webview";
import { open } from "@tauri-apps/plugin-dialog";

export type Phase = "idle" | "copy" | "configure" | "build" | "launch" | "playing" | "done" | "failed" | "update";

export interface Settings {
  width: number;
  height: number;
  fullscreen: boolean;
  widescreen: boolean;
  /** with widescreen: the 3D sees more to the sides (true) or the 4:3 picture is stretched (false) */
  true_widescreen: boolean;
  /** with true widescreen: the HUD keeps its shape, each piece in its corner (false: stretched with the picture) */
  hud_widescreen: boolean;
  vsync: boolean;
  /** frames a second: 30 (the PlayStation's) or 60 (an in-between picture; the game itself still runs at 30) */
  frame_rate: number;
  intscale: boolean;
  upscale: number;
  sharpness: number;
  aa: number;
  crt: number;
  brightness: number;
  texfilter: boolean;
  /** 0 off, 1 the PS1's, 2 fine (on the screen's own pixels) */
  dither: number;
  /** How far the level keeps its sharp textures: 0 the PlayStation's, 1 twice, 2 four times as far. */
  texture_distance: number;
  /** each 3D point where the 3D puts it, not rounded to a whole PS1 pixel (no vertex wobble) */
  precise_vertices: boolean;
  /** textures laid on in perspective, not flat on the screen (no texture warping) */
  perspective_textures: boolean;
  /** a skin's HD model (model_hd.glb) drawn in place of its PS1 model, where it has one */
  hd_skins: boolean;
  /** internal resolution: the 3D at the PlayStation's size times this, 1 to 8 */
  renderscale: number;
  keyboard: boolean;
  controller: boolean;
  xbox: boolean;
  playstation: boolean;
  /** pads SDL has no layout for (generic USB pads, sticks, wheels) get a standard one */
  other: boolean;
  vibration: boolean;
  menu_circle_back: boolean;
  /** keyboard and mouse bindings, one per BINDS button (menu.ts): an SDL key name, "Mouse Left" .. "Mouse X2", or "none" */
  keys: string[];
  /** pad bindings, one per BINDS button: a PAD_NAMES name (where the button sits: south, leftshoulder, +leftx...) */
  pad: string[];
  /** the race camera's field of view in degrees, 60 to 120 (90 = the PS1's) */
  fov: number;
  /** the race camera's distance behind the kart in percent, 50 to 200 */
  camera_distance: number;
  /** Extras: off unless the player turns them on (ctr_native.ini's [extras], platform/native_extras.c) */
  skip_intro: boolean;
  unlock_all: boolean;
  /** QUIT in the game's main menu: on by default */
  quit_in_menu: boolean;
  /** The Cheats tab is there only while this is on (the launcher's own; off folds it away and turns every cheat off). */
  show_cheats: boolean;
  cheat_wumpa: boolean;
  cheat_masks: boolean;
  cheat_turbos: boolean;
  cheat_bombs: boolean;
  cheat_invisible: boolean;
  cheat_engine: boolean;
  cheat_icy: boolean;
  cheat_turbo_pads: boolean;
  cheat_turbo_count: boolean;
  cheat_one_lap: boolean;
  cheat_super_hard: boolean;
  cheat_hard_adventure: boolean;
  /** mods the game reads, folder names under the data folder's mods\, in order (a later one wins) */
  mods: string[];
  /** skins put on their racers, folder names under mods\ (mod.ini kind = skin), in order (a later one wins) */
  skins: string[];
  /** L1 / R1 on the character select screen tries on every skin found for the highlighted racer */
  costume_pick: boolean;
  /** HD text: the game's own letters rebuilt smooth at a high resolution */
  hd_text: boolean;
  /** HD assets: the HUD's art (portraits, place numbers, icons) rebuilt the same way, apart from HD text */
  hd_assets: boolean;
  hud_overlay: boolean;
  /** HD text's guide font: a font file in the data folder's fonts\ whose curves the letters take; "crash-a-like" = the built-in traced one; "" = none, each letter its disc shape */
  font: string;
}

/** a skin folder under mods\: a racer's model in place of the disc's while it is on */
export interface Skin {
  folder: string;
  /** the game's own name for the racer: crash, cortex, ... */
  character: string;
  name: string;
}

export interface Resolution {
  w: number;
  h: number;
  aspect: string;
}

export interface DiscInfo {
  /** 0 none yet, 1 CTR NTSC-U, 2 a disc image whose region could not be read, 3 refused */
  state: number;
  bin: string;
  title: string;
  detail: string;
}

export interface UpdateInfo {
  available: boolean;
  current_version: string;
  latest_version: string;
  release_notes: string;
  download_url: string;
  /** whether a rollback to the previous version is possible */
  can_rollback: boolean;
  /** the version that would be restored on rollback */
  rollback_version: string;
  /** launcher.ini's [update] source: "releases" (a published release: the launcher and the game's source, a
   * package's default) or "merges" (merged pull requests into the game's source, a developer's checkout) */
  source: "merges" | "releases";
  /** whether the launcher starts again after an install (a new launcher: a release, or merges that changed
   * launcher\ and are built on this PC) */
  restart: boolean;
  /** whether it starts again after a rollback (the launcher an update replaced comes back) */
  rollback_restart: boolean;
  /** merges: the commit a new launcher is built from on this PC; empty when the launcher stays as it is */
  launcher_version: string;
}

/** One crash the game (or the launcher, when the game wrote none) saved a report for. */
export interface Crash {
  /** the report's file name in crashes\ */
  file: string;
  /** "2026-12-05 04:12:33", this PC's time */
  when: string;
  version: string;
  /** what went wrong and where, in one line */
  summary: string;
  /** the error code to quote ("60FPS-READ", "NO-DISC"); "" in a report from before 2026-12-05 */
  code: string;
  /** what to try; "" as code */
  fix: string;
}

export interface View {
  mode: "package" | "dev" | "prebuilt";
  has_source: boolean;
  data_root: string;
  settings: Settings;
  resolutions: Resolution[];
  disc: DiscInfo;
  disc_source: string;
  cover_key: string;
  status: string;
  detail: string;
  phase: Phase;
  busy: boolean;
  has_log: boolean;
  has_game: boolean;
  /** the mod folders found under the data folder's mods\ */
  mods_found: string[];
  /** the skin folders found under mods\, by racer */
  skins_found: Skin[];
  /** the font files found in the data folder's fonts\ */
  fonts_found: string[];
  /** the game's crash reports, newest first (data folder's crashes\) */
  crashes: Crash[];
  /** changes when the game writes its rebuilt letters again (HD text on); empty with none */
  hd_key: string;
  version: string;
  /** where CHECK FOR UPDATE looks (launcher.ini [update] source): published releases (a package's default) or
   *  pull requests merged into master (a developer's checkout) */
  update_source: "merges" | "releases";
  /** update information from GitHub */
  update?: UpdateInfo;
}

/** One of the game's letters, rebuilt smooth from the player's disc (fonts/hd/0/). */
export interface HdLetter {
  /** the byte it is drawn for */
  c: number;
  /** game pixels to the next letter */
  advance: number;
  /** the line's height, game pixels */
  height: number;
  /** the letter's texels; its picture is (w + 2 margin) x (h + 2 margin) of them */
  w: number;
  h: number;
  /** the PNG, as a data URL */
  url: string;
}

export interface HdFont {
  scale: number;
  margin: number;
  letters: HdLetter[];
}

export type LauncherEvent =
  | { kind: "status"; status: string }
  | { kind: "detail"; detail: string }
  | { kind: "phase"; phase: Phase }
  | { kind: "step"; done: number; total: number }
  /** a stage of Update or Roll Back: the bar moves from `at` toward `to` (percent) over about `secs` */
  | { kind: "stage"; at: number; to: number; secs: number }
  | { kind: "done"; ok: boolean };

export type DropKind = "over" | "drop" | "leave";

export interface Backend {
  view(): Promise<View>;
  coverImage(): Promise<string | null>;
  chooseDisc(path: string): Promise<View>;
  setCover(path: string): Promise<View>;
  saveSettings(settings: Settings): Promise<View>;
  /** demo: the game starts its title screen's demo race at once */
  start(play: boolean, clean: boolean, demo?: boolean): Promise<void>;
  cancel(): Promise<void>;
  showLog(): Promise<void>;
  openMods(): Promise<View>;
  openFonts(): Promise<View>;
  /** opens one crash report (by its file name in crashes\) */
  openCrash(file: string): Promise<void>;
  /** opens the crashes folder: the reports and their minidumps */
  openCrashes(): Promise<void>;
  /** the game's rebuilt letters, or null (HD text off, or the game has not written them yet) */
  hdLetters(): Promise<HdFont | null>;
  quit(): Promise<void>;
  pickDisc(): Promise<string | null>;
  pickCover(): Promise<string | null>;
  checkUpdate(): Promise<UpdateInfo>;
  /** installs the update; says what happened */
  installUpdate(): Promise<string>;
  rollbackUpdate(): Promise<string>;
  /** starts the launcher now in place (after an update or rollback) and closes this one */
  restartLauncher(): Promise<void>;
  onEvent(cb: (e: LauncherEvent) => void): void;
  onConfirmClose(cb: () => void): void;
  onDrop(cb: (kind: DropKind, paths: string[]) => void): void;
}

function picked(v: unknown): string | null {
  return typeof v === "string" && v ? v : null;
}

function tauriBackend(): Backend {
  return {
    view: () => invoke<View>("launcher_view"),
    coverImage: () => invoke<string | null>("cover_image"),
    chooseDisc: (path) => invoke<View>("choose_disc", { path }),
    setCover: (path) => invoke<View>("set_cover", { path }),
    saveSettings: (settings) => invoke<View>("save_settings", { settings }),
    start: (play, clean, demo = false) => invoke<void>("start", { play, clean, demo }),
    cancel: () => invoke<void>("cancel"),
    showLog: () => invoke<void>("show_log"),
    openMods: () => invoke<View>("open_mods"),
    openFonts: () => invoke<View>("open_fonts"),
    openCrash: (file: string) => invoke<void>("open_crash", { file }),
    openCrashes: () => invoke<void>("open_crashes"),
    hdLetters: () => invoke<HdFont | null>("hd_letters"),
    quit: () => invoke<void>("quit"),
    checkUpdate: () => invoke<UpdateInfo>("check_update"),
    installUpdate: () => invoke<string>("install_update"),
    rollbackUpdate: () => invoke<string>("rollback_update_cmd"),
    restartLauncher: () => invoke<void>("restart_launcher"),
    pickDisc: async () =>
      picked(
        await open({
          title: "Your Crash Team Racing disc image (.cue, .bin or .iso)",
          multiple: false,
          directory: false,
          filters: [{ name: "PS1 disc image", extensions: ["cue", "bin", "img", "iso"] }],
        }),
      ),
    pickCover: async () =>
      picked(
        await open({
          title: "A cover picture",
          multiple: false,
          directory: false,
          filters: [{ name: "Pictures", extensions: ["png", "jpg", "jpeg", "webp", "bmp", "gif"] }],
        }),
      ),
    onEvent: (cb) => void listen<LauncherEvent>("launcher", (e) => cb(e.payload)),
    onConfirmClose: (cb) => void listen("confirm-close", () => cb()),
    onDrop: (cb) =>
      void getCurrentWebview().onDragDropEvent((e) => {
        const p = e.payload;
        if (p.type === "drop") cb("drop", p.paths);
        else if (p.type === "leave") cb("leave", []);
        else cb("over", []);
      }),
  };
}

export async function backend(): Promise<Backend> {
  if ("__TAURI_INTERNALS__" in window) return tauriBackend();
  const { demoBackend } = await import("./demo");
  return demoBackend(new URLSearchParams(location.search));
}

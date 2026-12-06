// A stand-in for the Rust side when the page runs in a plain browser: a disc that is found, a build that
// counts its steps, a game that "runs" for a moment. For `bun run dev` and the screenshots only.
//   ?disc=0      no disc yet          ?phase=build&pct=42   mid-build        ?page=settings&tab=1

import type { Backend, LauncherEvent, Phase, Settings, View } from "./api";
import { DEFAULT_KEYS, DEFAULT_PAD } from "./menu";

const RESOLUTIONS = [
  { w: 1280, h: 800, aspect: "16:10" },
  { w: 1280, h: 960, aspect: "4:3" },
  { w: 1366, h: 768, aspect: "16:9" },
  { w: 1440, h: 900, aspect: "16:10" },
  { w: 1600, h: 900, aspect: "16:9" },
  { w: 1680, h: 1050, aspect: "16:10" },
  { w: 1920, h: 1080, aspect: "16:9" },
  { w: 1920, h: 1200, aspect: "16:10" },
  { w: 2560, h: 1080, aspect: "21:9" },
  { w: 2560, h: 1440, aspect: "16:9" },
];

const FOUND = {
  state: 1,
  bin: "D:\\Games\\PS1\\Crash Team Racing (USA)\\Crash Team Racing (USA).bin",
  title: "Crash Team Racing (NTSC-U) found",
  detail: "SCUS-94426 \u00B7 487 MB \u00B7 Crash Team Racing (USA).bin",
};

export function demoBackend(q: URLSearchParams): Backend {
  const listeners: ((e: LauncherEvent) => void)[] = [];
  const settings: Settings = {
    width: 1920,
    height: 1080,
    fullscreen: false,
    widescreen: true,
    true_widescreen: true,
    hud_widescreen: true,
    vsync: true,
    frame_rate: 30,
    intscale: false,
    upscale: 2,
    sharpness: 1,
    aa: 1,
    crt: 0,
    brightness: 0,
    texfilter: false,
    dither: 1,
    texture_distance: 0,
    precise_vertices: true,
    perspective_textures: true,
    hd_skins: false,
    renderscale: 2,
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
  };
  const hasDisc = q.get("disc") !== "0";
  const v: View = {
    mode: "package",
    has_source: true,
    data_root: "C:\\Games\\CTR Launcher",
    settings,
    resolutions: RESOLUTIONS,
    disc: hasDisc ? { ...FOUND } : { state: 0, bin: "", title: "", detail: "" },
    disc_source: hasDisc ? "D:\\Games\\PS1\\Crash Team Racing (USA)" : "",
    cover_key: "",
    status: hasDisc ? "Ready" : "Waiting for your disc",
    detail: hasDisc ? "Press Play: the game is recompiled from source, then it starts." : "",
    phase: "idle",
    busy: false,
    has_log: true,
    has_game: true,
    mods_found: ["HD Karts", "Night Tracks"],
    crashes: [
      {
        file: "crash-2026-12-05_04-12-33.txt",
        when: "2026-12-05 04:12:33",
        version: "ctr-native (demo)",
        summary: "The game's own code (CTR_CycleTex_AllModels) read memory that wasn't there, while loading the intro.",
        code: "GAME-READ",
        fix: "If it happens again at the same spot, put the settings you changed back one at a time (Display > FRAME RATE, FIELD OF VIEW and WIDESCREEN, Graphics > PS1 WOBBLE EFFECT, your mods) to find the one, and send this report along.",
      },
    ],
    skins_found: [{ folder: "Gold Crash", character: "crash", name: "Gold Crash" }, { folder: "Pink Coco", character: "coco", name: "Pink Coco" }],
    fonts_found: ["Crash-a-like.ttf"],
    hd_key: "",
    version: "1.0.0",
    update_source: q.has("merges") ? "merges" : "releases",
  };
  let timer = 0;
  const send = (e: LauncherEvent) => {
    if (e.kind === "status") v.status = e.status;
    if (e.kind === "detail") v.detail = e.detail;
    if (e.kind === "phase") v.phase = e.phase;
    listeners.forEach((l) => l(e));
  };
  const phase = (p: Phase) => send({ kind: "phase", phase: p });

  function build(play: boolean, from = 0) {
    v.busy = true;
    const total = 486;
    let done = from;
    phase("build");
    send({ kind: "status", status: "Recompiling the game from source" });
    timer = window.setInterval(() => {
      done = Math.min(total, done + 3);
      send({ kind: "step", done, total });
      send({ kind: "detail", detail: `Step ${done} of ${total} \u00B7 ${done < total ? "MM_TrackSelect.c" : "linking ctr_native.exe"}` });
      if (done >= total) {
        clearInterval(timer);
        if (play) {
          phase("playing");
          send({ kind: "status", status: "Playing" });
          send({ kind: "detail", detail: "The launcher comes back when you quit the game." });
          timer = window.setTimeout(() => finish(true, "Thanks for playing", "Press Play to race again."), 2500);
        } else finish(true, "The game is rebuilt", "Press Play to start it.");
      }
    }, 40);
  }

  function finish(ok: boolean, status: string, detail: string) {
    v.busy = false;
    send({ kind: "status", status });
    send({ kind: "detail", detail });
    phase(ok ? "done" : "failed");
    send({ kind: "done", ok });
  }

  if (q.get("phase") === "build") {
    window.setTimeout(() => build(true, Math.round((486 * Number(q.get("pct") ?? 40)) / 100)), 50);
  }

  return {
    view: async () => structuredClone(v),
    coverImage: async () => q.get("cover"),
    chooseDisc: async () => {
      v.disc = { ...FOUND };
      v.status = "Ready";
      return structuredClone(v);
    },
    setCover: async () => structuredClone(v),
    saveSettings: async (s) => {
      v.settings = { ...s };
      return structuredClone(v);
    },
    start: async (play) => build(play),
    cancel: async () => {
      clearInterval(timer);
      finish(false, "Stopped", "The build was cancelled.");
    },
    showLog: async () => {},
    openMods: async () => structuredClone(v),
    openFonts: async () => structuredClone(v),
    openCrash: async () => {},
    openCrashes: async () => {},
    hdLetters: async () => null,
    quit: async () => {},
    pickDisc: async () => "D:\\Games\\PS1\\Crash Team Racing (USA)\\Crash Team Racing (USA).cue",
    pickCover: async () => null,
    // ?update=1 shows a newer release waiting, ?rollback=1 a kept earlier one; ?merges=1 merged pull requests
    // instead (launcher.ini's [update] source = merges), ?launcher=1 merges that change the launcher too (built on
    // this PC)
    checkUpdate: async () =>
      !q.has("merges") && !q.has("launcher")
        ? {
            available: q.has("update"),
            current_version: "1.0.0",
            latest_version: q.has("update") ? "1.0.1" : "1.0.0",
            release_notes: q.has("update") ? "Settings page fits; update and rollback work." : "",
            download_url: q.has("update") ? "https://example.invalid/CTR-Launcher.zip" : "",
            can_rollback: q.has("rollback"),
            rollback_version: q.has("rollback") ? "0.9.0" : "",
            source: "releases",
            restart: true,
            rollback_restart: true,
            launcher_version: "",
          }
        : {
            available: q.has("update") || q.has("launcher"),
            current_version: "8f816232328c",
            latest_version: q.has("update") ? "5d1e0a9b7c42" : "8f816232328c",
            release_notes: q.has("update")
              ? "#30 Update takes merged pull requests\n#29 No vertex wobble, no texture warping (opt-in)"
              : q.has("launcher")
                ? "#32 Launcher: the game's version from git, Update logged, UI fixes"
                : "",
            download_url: "",
            can_rollback: q.has("rollback"),
            rollback_version: q.has("rollback") ? "102f578fa126" : "",
            source: "merges",
            restart: q.has("launcher"),
            rollback_restart: q.has("rollback") && q.has("launcher"),
            launcher_version: q.has("launcher") ? (q.has("update") ? "5d1e0a9b7c42" : "8f816232328c") : "",
          },
    installUpdate: async () => {
      // the stages a launcher rebuild sends, sped up
      const stages: [string, number, number, number][] = [
        ["Looking for merges", 0, 5, 1],
        ["Getting the launcher's packages", 8, 12, 1],
        ["Building the launcher's window", 12, 20, 1],
        ["Compiling the new launcher", 20, 94, 6],
        ["Putting the new launcher in", 96, 100, 1],
      ];
      for (const [status, at, to, secs] of stages) {
        listeners.forEach((l) => l({ kind: "status", status: `${status}...` }));
        listeners.forEach((l) => l({ kind: "stage", at, to, secs }));
        await new Promise((r) => setTimeout(r, secs * 1000));
      }
      return q.has("launcher")
        ? q.has("update")
          ? "Updated to 5d1e0a9b7c42, new launcher: restarting"
          : "New launcher built: restarting"
        : "Updated to 5d1e0a9b7c42: Play rebuilds the game";
    },
    rollbackUpdate: async () => "Back to 102f578fa126: Play rebuilds the game",
    restartLauncher: async () => {},
    onEvent: (cb) => void listeners.push(cb),
    onConfirmClose: () => {},
    onDrop: () => {},
  };
}

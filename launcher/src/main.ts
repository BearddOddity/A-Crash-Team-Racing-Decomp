// The launcher's window: the cover on the left, and on the right a menu in the game's own style. Arrows,
// Enter and Esc move through it as in the game, so does a pad (D-pad, Cross/A, Circle/B, L1/R1), and the
// mouse picks a row by pointing at it.

import "./style.css";
import { backend, type Backend, type HdFont, type LauncherEvent, type View } from "./api";
import { Flag } from "./flag";
import { hdLetters, hdStyle } from "./hdtext";
import { change, fixRow, homeRows, newProgress, onPhase, onStage, onStep, settingsRows, shownTabs, stepRow, stepTab, fixTab, TABS, CRASH, tick, type Row, type RowKind } from "./menu";
import { BIND, bind, bindRows, bindTitle, keyName, mouseName, padAxisName, padButtonName, resetBinds, stepPad, type BindKind } from "./menu";

const $ = (id: string) => document.getElementById(id)!;
const stage = $("stage");
const right = $("right");
const flag = new Flag($("flag") as HTMLCanvasElement);
const progress = newProgress();

let api: Backend;
let v: View;
let page: "home" | "settings" | "binds" = "home";
/** The binding page shown (page "binds"), its selected row, and the button waiting for a key or pad button
 *  (-1: none), given up after LISTEN_MS. */
let bindKind: BindKind = "keys";
const bindSel: Record<BindKind, number> = { keys: 0, pad: 0 };
let listening = -1;
let listenTimer = 0;
const LISTEN_MS = 6000;
/** A pad button that bound something is still down: nothing on the pad counts until every button is let go. */
let padQuiet = false;
/** A mouse button that bound something: its click is not a click on a row. */
let eatClick = false;
let tab = 0;
let homeSel = 0;
const tabSel = TABS.map(() => 1);
let rows: Row[] = [];
let coverKey = "-";
let hdKey = "";
let hdFont: HdFont | null = null;
let lastMouse = "";

interface Dialog {
  title: string;
  text: string;
  rows: Row[];
  sel: number;
  pick: (id: string) => void;
}
let dialog: Dialog | null = null;

const ARROW_L = `<svg viewBox="0 0 20 20"><polygon points="15,2 3,10 15,18" fill="url(#og)" stroke="#000" stroke-width="3" stroke-linejoin="round"/></svg>`;
const ARROW_R = `<svg viewBox="0 0 20 20"><polygon points="5,2 17,10 5,18" fill="url(#og)" stroke="#000" stroke-width="3" stroke-linejoin="round"/></svg>`;

function esc(s: string): string {
  return s.replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]!);
}

/** Lettering the game's way: an outlined line whose fill is a gradient (the ::after holds the fill), or with
 *  HD text on, the game's own letters rebuilt from the disc. */
function gt(text: string, cls = ""): string {
  const hd = hdLetters(hdFont, text);
  return `<span class="gt${hd ? " hd" : ""} ${cls}" data-text="${esc(text)}">${hd ?? esc(text)}</span>`;
}

/** Takes the game's rebuilt letters when they change (HD text turned on or off, or the game wrote them again). */
async function syncHd(key: string) {
  if (key === hdKey) return;
  hdKey = key;
  hdFont = key ? await api.hdLetters().catch(() => null) : null;
  if (key !== hdKey) return;
  let style = document.getElementById("hdStyle");
  if (!style) {
    style = document.createElement("style");
    style.id = "hdStyle";
    document.head.appendChild(style);
  }
  style.textContent = hdFont ? hdStyle(hdFont) : "";
  for (const el of document.querySelectorAll<HTMLElement>("#cover .gt, #coverLink .gt, .coverTitle .gt")) setGT(el, el.dataset.text ?? "");
  renderPage();
  if (dialog) drawDialog();
}

/** Shrinks a line of lettering until it fits `max` pixels, as the game squeezes long names. */
function fit(el: HTMLElement | null, max: number, min = 12) {
  if (!el) return;
  el.style.fontSize = "";
  let size = parseFloat(getComputedStyle(el).fontSize);
  while (el.scrollWidth > max && size > min) {
    size -= 1;
    el.style.fontSize = `${size}px`;
  }
}

function layout() {
  const z = Math.min(innerWidth / 1120, innerHeight / 700);
  stage.style.zoom = String(z);
  document.documentElement.style.setProperty("--z", String(z));
  stage.style.left = `${(innerWidth - 1120 * z) / 2 / z}px`;
  stage.style.top = `${(innerHeight - 700 * z) / 2 / z}px`;
}

// ------------------------------------------------------------------------------------------------- the cover

async function showCover() {
  if (v.cover_key === coverKey) return;
  coverKey = v.cover_key;
  const wanted = Boolean(v.cover_key || new URLSearchParams(location.search).get("cover"));
  const url = wanted ? await api.coverImage() : null;
  const box = $("cover");
  if (url) {
    box.innerHTML = `<img alt="Cover" src="${esc(url)}">`;
    setGT($("coverLink").firstElementChild as HTMLElement, "CHANGE COVER");
  } else {
    box.innerHTML = `<div class="placeholder"><span class="big">${gt("CTR")}</span>${gt("YOUR COVER HERE", "peri")}<span class="small">Drop a picture of your game's cover on the window, or click to pick one.</span></div>`;
    setGT($("coverLink").firstElementChild as HTMLElement, "ADD COVER");
  }
}

function setGT(el: HTMLElement, text: string) {
  const hd = hdLetters(hdFont, text);
  el.classList.toggle("hd", hd !== null);
  if (hd) el.innerHTML = hd;
  else el.textContent = text;
  el.dataset.text = text;
}

async function pickCover() {
  const path = await api.pickCover();
  if (path) await useCover(path);
}

async function useCover(path: string) {
  try {
    v = await api.setCover(path);
    await showCover();
  } catch (e) {
    say(String(e));
  }
}

// ------------------------------------------------------------------------------------------------- the pages

function renderPage() {
  if (page === "home") {
    right.innerHTML = `
      <section class="box" id="discBox">
        <div class="boxTitle">${gt("YOUR DISC")}</div><div class="rule"></div>
        <div class="discBody" id="discBody"></div>
      </section>
      <section class="box" id="menuBox"><div class="menu"><div class="hilite" id="hilite"></div><div id="rows"></div></div></section>
      <section class="box" id="statusBox">
        <div class="statusLine"><span id="status"></span><span class="pct" id="pct"></span></div>
        <div class="track"><div class="fill" id="fill"></div><div class="finish"></div></div>
        <div class="small" id="detail"></div>
      </section>`;
    $("discBox").addEventListener("click", () => void chooseDisc());
  } else {
    right.innerHTML = `
      <section class="box settings" id="settingsBox">
        <div class="boxTitle">${gt(page === "binds" ? `BIND ${bindTitle(bindKind)}` : "SETTINGS")}</div><div class="rule"></div>
        <div class="menu"><div class="hilite" id="hilite"></div><div id="rows"></div></div>
        <div class="more" id="more">${ARROW_R}</div>
      </section>
      <section class="box" id="hintBox">
        <div class="small" id="hint"></div>
        <div class="small faint keys">${page === "binds" ? "↑ ↓ choose &middot; Enter bind &middot; Esc back &middot; PgUp PgDn keyboard / controller" : "↑ ↓ choose &middot; ← → change &middot; Enter select &middot; Esc back &middot; PgUp PgDn tabs"}</div>
      </section>`;
    document.querySelector("#settingsBox .menu")?.addEventListener("scroll", moreCue);
  }
  const list = $("rows");
  list.addEventListener("mousemove", (e) => pointAt(e as MouseEvent));
  list.addEventListener("click", (e) => void clickRow(e as MouseEvent));
  update();
}

/** The tab row's font size that fits its names in this PC's font (0 = not measured yet), and for how many:
 *  CHEATS opening or folding away measures again. */
let tabSize = 0;
let tabCount = 0;

function fitTabs(): void {
  const t = document.querySelector<HTMLElement>("#rows .tabs");
  if (!t) return;
  if (t.children.length !== tabCount) {
    tabCount = t.children.length;
    tabSize = 0;
  }
  if (!tabSize) {
    let size = 16;
    t.style.fontSize = `${size}px`;
    while (t.scrollWidth > t.clientWidth && size > 10) {
      size -= 0.5;
      t.style.fontSize = `${size}px`;
    }
    tabSize = size;
  }
  t.style.fontSize = `${tabSize}px`;
}

// A font that arrives late changes the widths: measure again.
void document.fonts?.ready.then(() => {
  tabSize = 0;
  fitTabs();
});

function rowHtml(r: Row, i: number, sel: number): string {
  const cls = ["row", r.enabled ? "" : "off", i === sel ? "sel" : ""].join(" ");
  if (r.kind === "tabs") {
    const names = shownTabs(v.settings).map((k) => `<span data-tab="${k}">${gt(TABS[k], k === tab ? "" : "gray")}</span>`).join("");
    return `<div class="${cls}" data-i="${i}"><span class="arrow l">${ARROW_L}</span><span class="tabs">${names}</span><span class="arrow r">${ARROW_R}</span></div>`;
  }
  let value = "";
  if (r.value !== undefined) {
    const vcls = !r.enabled ? "gray" : r.kind === "toggle" ? (r.value === "ON" ? "green" : "peri") : "peri";
    // left and right flip a toggle too, so it gets the same arrows as a choice; a key binding has none
    const arrows = r.enabled && r.kind !== "bind";
    value = `<span class="value">${arrows ? `<span class="arrow l">${ARROW_L}</span>` : ""}${gt(r.value, vcls)}${arrows ? `<span class="arrow r">${ARROW_R}</span>` : ""}</span>`;
  }
  return `<div class="${cls}" data-i="${i}">${gt(r.label, r.enabled ? "" : "gray")}${value}</div>`;
}

function currentSel(): number {
  return page === "home" ? homeSel : page === "binds" ? bindSel[bindKind] : tabSel[tab];
}

function setSel(i: number) {
  if (page === "home") homeSel = i;
  else if (page === "binds") bindSel[bindKind] = i;
  else tabSel[tab] = i;
}

function pageRows(): Row[] {
  if (page === "home") return homeRows(v);
  if (page === "binds") return bindRows(v, bindKind, listening);
  return settingsRows(v, tab);
}

function update() {
  if (!v) return;
  void syncHd(v.hd_key);
  document.body.classList.toggle("busy", v.busy);
  flag.fast = v.busy && (v.phase === "copy" || v.phase === "configure" || v.phase === "build" || v.phase === "update");
  if (page === "settings") tab = fixTab(v.settings, tab);
  rows = pageRows();
  const sel = fixRow(rows, currentSel());
  setSel(sel);
  $("rows").innerHTML = rows.map((r, i) => rowHtml(r, i, sel)).join("");
  fitTabs();
  placeHilite();

  if (page === "home") {
    const d = v.disc;
    const body = $("discBody");
    $("discBox").classList.toggle("off", v.busy);
    if (d.state === 0) {
      body.innerHTML = `<div class="line">${gt("DROP YOUR CTR DISC HERE")}</div>
        <div class="small">The folder with your .bin/.cue or .iso, or the file itself. Or click here to pick it.</div>
        <div class="small faint">CTR Native plays the NTSC-U disc, SCUS-94426, copied with raw 2352-byte sectors.</div>`;
    } else {
      const cls = d.state === 1 ? "green" : d.state === 3 ? "red" : "";
      body.innerHTML = `<div class="line">${gt(d.title.toUpperCase(), cls)}</div>
        <div class="small">${esc(d.detail)}</div>
        <div class="small faint ellipsis">${esc(v.disc_source || d.bin)}</div>`;
    }
    fit(body.querySelector(".line .gt"), 480);
    const failed = v.phase === "failed";
    const done = v.phase === "done" || v.phase === "playing" || v.phase === "launch";
    $("status").innerHTML = gt((v.status || " ").toUpperCase(), failed ? "red" : v.phase === "done" ? "green" : "");
    fit($("status").firstElementChild as HTMLElement, 400);
    $("detail").textContent = v.detail;
    $("fill").className = `fill ${failed ? "gray" : done ? "green" : ""}`;
    drawProgress();
  } else {
    $("hint").textContent = rows[sel]?.hint ?? "";
  }
  if (dialog) drawDialog();
}

/** The selected row's highlight: one bar per menu that moves, so its pulse never restarts. */
function placeHilite() {
  const bar = $("hilite");
  // Both menus use 38px rows: the home menu's seven rows (with CHECK FOR UPDATE) fit above the status box.
  const h = 38;
  bar.style.top = `${10 + currentSel() * h}px`;
  bar.style.height = `${h}px`;
  // A long tab (CHEATS) scrolls inside its box: keep the chosen row in sight.
  ($("rows").children[currentSel()] as HTMLElement | undefined)?.scrollIntoView({ block: "nearest" });
  moreCue();
}

/** A tab with more rows than its box (GRAPHICS, CHEATS) shows an arrow at the box's foot: down while rows
 *  are hidden below, up once only rows above are. Nothing said there were more, and BACK sat out of sight. */
function moreCue() {
  const box = document.getElementById("settingsBox");
  const menu = box?.querySelector<HTMLElement>(".menu");
  if (!box || !menu) return;
  const below = menu.scrollTop + menu.clientHeight < menu.scrollHeight - 1;
  const above = menu.scrollTop > 1;
  box.classList.toggle("moreBelow", below);
  box.classList.toggle("moreAbove", above && !below);
}

function drawProgress() {
  if (page !== "home") return;
  const pct = progress.shown;
  const fill = $("fill");
  fill.style.width = `${pct.toFixed(2)}%`;
  fill.classList.toggle("none", pct <= 0);
  const showPct = v.phase !== "idle" && v.phase !== "failed" && (v.busy || v.phase === "done");
  $("pct").innerHTML = showPct ? gt(`${Math.round(pct)}%`) : "";
}

function animate() {
  const now = performance.now();
  const before = progress.shown;
  tick(progress, now);
  if (progress.shown !== before) drawProgress();
  requestAnimationFrame(animate);
}

function say(text: string) {
  v.status = text;
  v.detail = "";
  if (page === "home") update();
}

// ------------------------------------------------------------------------------------------------- actions

async function chooseDisc() {
  if (v.busy) return;
  const path = await api.pickDisc();
  if (path) await useDisc(path);
}

async function useDisc(path: string) {
  try {
    v = await api.chooseDisc(path);
    progress.shown = 0;
    if (page !== "home") {
      page = "home";
      renderPage();
    } else update();
    await showCover();
  } catch (e) {
    say(String(e));
  }
}

async function startTask(play: boolean, clean: boolean, demo = false) {
  try {
    await api.start(play, clean, demo);
    v.busy = true;
    v.phase = "idle";
    v.status = play ? "Getting ready" : "Rebuilding the game";
    v.detail = "";
    progress.shown = 0;
    onPhase(progress, "idle", performance.now());
    update();
  } catch (e) {
    say(String(e));
  }
}

/** `how`: Enter or a click on the row (ok), or left / right (or a click on an arrow). */
async function activate(r: Row, dir: 1 | -1, how: "ok" | "step" = "ok") {
  if (!r.enabled) return;
  if (r.id.startsWith(CRASH)) return void api.openCrash(r.id.slice(CRASH.length)).catch((e) => say(String(e)));
  switch (r.id) {
    case "play":
      if (v.busy) return void api.cancel();
      if (v.disc.state !== 1 && v.disc.state !== 2) return void chooseDisc();
      return void startTask(true, false);
    case "demo":
      if (v.disc.state !== 1 && v.disc.state !== 2) return void chooseDisc();
      return void startTask(true, false, true);
    case "disc":
      return void chooseDisc();
    case "settings":
      page = "settings";
      return renderPage();
    case "rebuild":
      return void startTask(false, true);
    case "log":
      return void api.showLog().catch((e) => say(String(e)));
    case "openmods":
      try {
        v = await api.openMods();
        update();
      } catch (e) {
        say(String(e));
      }
      return;
    case "opencrashes":
      return void api.openCrashes().catch((e) => say(String(e)));
    case "openfonts":
      try {
        v = await api.openFonts();
        update();
      } catch (e) {
        say(String(e));
      }
      return;
    case "quit":
      return askQuit();
    case "update":
      return void checkAndInstallUpdate();
    case "back":
      page = "home";
      return renderPage();
    case "bindkeys":
    case "bindpad":
      return openBinds(r.id === "bindkeys" ? "keys" : "pad");
    case "bindback":
      return closeBinds();
    case "bindreset":
      return void saveBinds(resetBinds(v.settings, bindKind));
    case "tabs":
      tab = stepTab(v.settings, tab, dir);
      return update();
    default:
      if (r.id.startsWith(BIND)) {
        const i = Number(r.id.slice(BIND.length));
        // left and right step a pad row through every pad button; Enter (or a click) waits for one
        if (bindKind === "pad" && how !== "ok") return void saveBinds(stepPad(v.settings, i, dir));
        return listen(i);
      }
      if (r.kind === "toggle" || r.kind === "choice") {
        v.settings = change(v.settings, r.id, dir, v.resolutions, v.skins_found, v.fonts_found);
        update();
        v = await api.saveSettings(v.settings);
        update();
      }
  }
}

// ------------------------------------------------------------------------------------------------- bindings

function openBinds(kind: BindKind) {
  bindKind = kind;
  stopListening();
  page = "binds";
  renderPage();
}

function closeBinds() {
  stopListening();
  page = "settings";
  renderPage();
}

function listen(i: number) {
  stopListening();
  listening = i;
  listenTimer = window.setTimeout(() => {
    stopListening();
    update();
  }, LISTEN_MS);
  update();
}

function stopListening() {
  listening = -1;
  window.clearTimeout(listenTimer);
}

/** The button being listened for gets `name`. */
function bound(name: string) {
  const i = listening;
  stopListening();
  if (i < 0) return;
  void saveBinds(bind(v.settings, bindKind, i, name));
}

async function saveBinds(s: typeof v.settings) {
  v.settings = s;
  update();
  try {
    v = await api.saveSettings(v.settings);
  } catch (e) {
    say(String(e));
  }
  update();
}

function askQuit() {
  if (!v.busy || v.phase === "playing") return void api.quit();
  openDialog("STOP THE BUILD?", "The game is still being rebuilt. Quitting stops the compiler; the next Play carries on.", [
    { id: "stay", kind: "action", label: "KEEP BUILDING", enabled: true, hint: "" },
    { id: "quit", kind: "action", label: "STOP AND QUIT", enabled: true, hint: "" },
  ], (id) => {
    if (id === "quit") void api.quit();
  });
}

async function checkAndInstallUpdate() {
  const before = { status: v.status, detail: v.detail };
  try {
    say("Checking for updates...");
    const info = await api.checkUpdate();
    const merges = info.source === "merges";
    // Rollback is offered whenever an earlier source or launcher was kept, update or not; a note (why an
    // update waits, GitHub not reached) is shown too.
    if (!info.available && !info.can_rollback && !info.release_notes) {
      say(merges ? `Up to date with master (${info.current_version})` : `You have the newest release (${info.current_version})`);
      return;
    }
    const rows: Row[] = [{ id: "cancel", kind: "action" as RowKind, label: "CANCEL", enabled: true, hint: "" }];
    if (info.available) {
      const label = !merges ? "DOWNLOAD AND INSTALL" : info.launcher_version && info.latest_version === info.current_version ? "BUILD IT" : "TAKE THEM IN";
      rows.push({ id: "install", kind: "action" as RowKind, label, enabled: true, hint: "" });
    }
    if (info.can_rollback) {
      // the version is in the dialog's text: a commit's 12 digits on the button ran past the dialog's edge
      rows.push({ id: "rollback", kind: "action" as RowKind, label: "ROLL BACK", enabled: true, hint: "" });
    }
    const notes = info.release_notes.length > 400 ? `${info.release_notes.slice(0, 400)}...` : info.release_notes;
    // Merges that change launcher\ build a new launcher on this PC (a few minutes), which then restarts.
    const rebuilds = merges && info.launcher_version !== "";
    const sourceToo = info.latest_version !== info.current_version;
    const then = rebuilds
      ? `The launcher builds itself again on this PC (a few minutes), then restarts${sourceToo ? "; the next Play rebuilds the game" : ""}.`
      : !merges
        ? "The new launcher and the game's source go in, then the launcher restarts and the next Play rebuilds the game. Your settings, saves and disc stay."
        : info.restart
          ? "The launcher restarts once it is in."
          : "The next Play rebuilds the game with it.";
    const back = info.rollback_restart
      ? info.rollback_version === info.current_version
        ? "Rolling back puts the launcher it replaced back, and restarts."
        : `Rolling back puts the source from ${info.rollback_version} and the launcher it replaced back, and restarts.`
      : `Rolling back puts the source from ${info.rollback_version} back. The next Play rebuilds the game with it.`;
    const text = info.available
      ? merges
        ? rebuilds && !sourceToo
          ? `Your launcher is older than your game's source (${info.current_version}). These changed it:${notes ? `\n\n${notes}` : ""}\n\n${then}`
          : `Merged into master since your game's source (${info.current_version}):${notes ? `\n\n${notes}` : ""}\n\n${then}`
        : `Version ${info.latest_version} is available (you have ${info.current_version}). ${then}${notes ? `\n\n${notes}` : ""}`
      : merges
        ? `${notes || `The game's source is up to date (master's ${info.current_version}).`}${info.can_rollback ? `\n\n${back}` : ""}`
        : `You have the newest release (${info.current_version}). Rolling back puts ${info.rollback_version} back (the launcher and the game's source it replaced) and restarts.${notes ? `\n\n${notes}` : ""}`;
    const title = info.available ? (merges ? (rebuilds && !sourceToo ? "NEW LAUNCHER" : "NEW MERGES") : "NEW RELEASE") : merges ? "GAME SOURCE" : "RELEASE";
    // The check is over and the dialog tells the rest: the status box goes back to what it said (it read
    // "Checking for updates..." until something else was done).
    v.status = before.status;
    v.detail = before.detail;
    if (page === "home") update();
    openDialog(title, text, rows, (id) => {
      const doing = rebuilds ? "Building the new launcher..." : merges ? "Taking the merges in..." : "Downloading the update...";
      if (id === "install") void runUpdate(doing, info.restart, () => api.installUpdate());
      if (id === "rollback") void runUpdate("Rolling back...", info.rollback_restart, () => api.rollbackUpdate());
    });
  } catch (e) {
    say(String(e));
  }
}

/** Installs or rolls back and says what happened; a new launcher (a release, or one built here) then starts in
 *  place of this one. */
async function runUpdate(doing: string, restart: boolean, work: () => Promise<string>) {
  // The bar shows the update's stages (the launcher sends them as it goes), Play waits until it's over.
  v.busy = true;
  v.phase = "update";
  onPhase(progress, "update", performance.now());
  say(doing);
  try {
    const done = await work();
    v.busy = false;
    v.phase = "done";
    progress.shown = 100;
    say(done);
    if (restart) {
      setTimeout(() => {
        say("Restarting...");
        void api.restartLauncher().catch((e) => {
          v.phase = "failed";
          say(String(e));
        });
      }, 1200);
    }
  } catch (e) {
    v.busy = false;
    v.phase = "failed";
    say(String(e));
  }
}

// ------------------------------------------------------------------------------------------------- dialog

function openDialog(title: string, text: string, list: Row[], pick: (id: string) => void) {
  dialog = { title, text, rows: list, sel: 0, pick };
  drawDialog();
}

function drawDialog() {
  const m = $("modal");
  if (!dialog) {
    m.hidden = true;
    m.innerHTML = "";
    document.body.classList.remove("dialog");
    return;
  }
  const d = dialog;
  m.hidden = false;
  document.body.classList.add("dialog");
  m.innerHTML = `<section class="box">
      <div class="boxTitle">${gt(d.title)}</div><div class="rule"></div>
      <div class="small" style="padding:12px 26px 0;white-space:pre-line;max-height:180px;overflow-y:auto">${esc(d.text)}</div>
      <div class="menu"><div class="hilite" style="top:${10 + d.sel * 42}px;height:42px"></div>
      ${d.rows.map((r, i) => `<div class="row${i === d.sel ? " sel" : ""}" data-i="${i}">${gt(r.label)}</div>`).join("")}</div>
    </section>`;
  m.querySelectorAll<HTMLElement>(".row").forEach((el) => {
    el.addEventListener("mouseenter", () => {
      if (dialog && dialog.sel !== Number(el.dataset.i)) {
        dialog.sel = Number(el.dataset.i);
        drawDialog();
      }
    });
    el.addEventListener("click", () => closeDialog(Number(el.dataset.i)));
  });
}

function closeDialog(pick: number | null) {
  const d = dialog;
  dialog = null;
  drawDialog();
  if (d && pick !== null) d.pick(d.rows[pick].id);
}

// ------------------------------------------------------------------------------------------------- input

type Control = "up" | "down" | "left" | "right" | "ok" | "back" | "prev" | "next";

function control(c: Control) {
  if (listening >= 0) {
    // Esc gives up on the binding; nothing else moves while one is waited for
    if (c === "back") {
      stopListening();
      update();
    }
    return;
  }
  if (dialog) {
    if (c === "up" || c === "down") {
      dialog.sel = stepRow(dialog.rows, dialog.sel, c === "up" ? -1 : 1);
      drawDialog();
    } else if (c === "ok") closeDialog(dialog.sel);
    else if (c === "back") closeDialog(null);
    return;
  }
  const sel = currentSel();
  const r = rows[sel];
  switch (c) {
    case "up":
    case "down":
      setSel(stepRow(rows, sel, c === "up" ? -1 : 1));
      return update();
    case "left":
    case "right":
      if (r && (r.kind === "choice" || r.kind === "toggle" || r.kind === "tabs")) void activate(r, c === "left" ? -1 : 1, "step");
      return;
    case "ok":
      if (r) void activate(r, 1);
      return;
    case "back":
      if (page === "binds") closeBinds();
      else if (page === "settings") {
        page = "home";
        renderPage();
      }
      return;
    case "prev":
    case "next":
      if (page === "binds") openBinds(bindKind === "keys" ? "pad" : "keys");
      else if (page === "settings") {
        tab = stepTab(v.settings, tab, c === "prev" ? -1 : 1);
        update();
      }
  }
}

const KEYS: Record<string, Control> = {
  ArrowUp: "up",
  ArrowDown: "down",
  ArrowLeft: "left",
  ArrowRight: "right",
  Enter: "ok",
  " ": "ok",
  Escape: "back",
  Backspace: "back",
  PageUp: "prev",
  PageDown: "next",
  q: "prev",
  e: "next",
};

window.addEventListener("keydown", (e) => {
  if (listening >= 0) {
    e.preventDefault();
    if (e.repeat) return;
    if (e.code === "Escape") return control("back");
    if (bindKind !== "keys") return;
    if (e.code === "Delete") return bound("none");
    const name = keyName(e.code);
    if (name) bound(name);
    return;
  }
  const c = KEYS[e.key];
  if (!c || e.altKey || e.ctrlKey || e.metaKey) return;
  e.preventDefault();
  control(c);
});

function pointAt(e: MouseEvent) {
  const key = `${e.clientX},${e.clientY}`;
  if (key === lastMouse) return;
  lastMouse = key;
  const el = (e.target as HTMLElement).closest<HTMLElement>(".row");
  if (!el) return;
  const i = Number(el.dataset.i);
  if (rows[i]?.enabled && i !== currentSel()) {
    setSel(i);
    $("rows")
      .querySelectorAll(".row")
      .forEach((n, k) => n.classList.toggle("sel", k === i));
    placeHilite();
    if (page === "settings") $("hint").textContent = rows[i].hint;
  }
}

// While a key binding waits, a mouse button is the binding, and its click is not a click on a row.
window.addEventListener(
  "mousedown",
  (e) => {
    if (listening < 0 || bindKind !== "keys") return;
    const name = mouseName(e.button);
    if (!name) return;
    e.preventDefault();
    e.stopPropagation();
    eatClick = true;
    bound(name);
  },
  true,
);
window.addEventListener("contextmenu", (e) => {
  if (page === "binds") e.preventDefault();
});
window.addEventListener(
  "click",
  (e) => {
    if (!eatClick) return;
    eatClick = false;
    e.preventDefault();
    e.stopPropagation();
  },
  true,
);
// the middle and side buttons send no click, so nothing is left to eat
window.addEventListener("mouseup", (e) => {
  if (e.button !== 0) eatClick = false;
});

async function clickRow(e: MouseEvent) {
  const target = e.target as HTMLElement;
  const el = target.closest<HTMLElement>(".row");
  if (!el) return;
  const r = rows[Number(el.dataset.i)];
  if (!r) return;
  const tabEl = target.closest<HTMLElement>("[data-tab]");
  if (r.kind === "tabs" && tabEl) {
    tab = Number(tabEl.dataset.tab);
    return update();
  }
  const arrow = target.closest(".arrow");
  await activate(r, target.closest(".arrow.l") ? -1 : 1, arrow ? "step" : "ok");
}

// A pad: the D-pad or left stick, Cross/A, Circle/B, L1/R1; held directions repeat like the game's menus.
const held = new Map<Control, number>();
let polling = false;

/** A pad button or a stick past half way, as the game names it, when one is down (standard layout only). */
function padPressed(): string | undefined {
  for (const p of navigator.getGamepads?.() ?? []) {
    if (!p || p.mapping !== "standard") continue;
    const b = p.buttons.findIndex((x) => x.pressed);
    if (b >= 0 && padButtonName(b)) return padButtonName(b);
    const a = p.axes.findIndex((x) => Math.abs(x) > 0.6);
    if (a >= 0 && padAxisName(a, p.axes[a])) return padAxisName(a, p.axes[a]);
  }
  return undefined;
}

/** Anything down on any pad (any layout). */
function padAnyDown(): boolean {
  for (const p of navigator.getGamepads?.() ?? []) {
    if (p && (p.buttons.some((x) => x.pressed) || p.axes.some((x) => Math.abs(x) > 0.55))) return true;
  }
  return false;
}

function pollPads(t: number) {
  // A binding: the first pad button pressed after every button was let go (the one that asked to bind is
  // still down at first); and what bound it does nothing more until it is let go.
  if (padQuiet || listening >= 0) {
    const down = padAnyDown();
    if (!down) padQuiet = false;
    else if (listening >= 0 && bindKind === "pad" && !padQuiet) {
      const name = padPressed();
      if (name) {
        padQuiet = true;
        bound(name);
      }
    }
    held.clear();
    requestAnimationFrame(pollPads);
    return;
  }
  const now: Partial<Record<Control, boolean>> = {};
  for (const p of navigator.getGamepads?.() ?? []) {
    if (!p) continue;
    const b = (i: number) => Boolean(p.buttons[i]?.pressed);
    const x = p.axes[0] ?? 0;
    const y = p.axes[1] ?? 0;
    now.up ||= b(12) || y < -0.55;
    now.down ||= b(13) || y > 0.55;
    now.left ||= b(14) || x < -0.55;
    now.right ||= b(15) || x > 0.55;
    now.ok ||= b(0) || b(9);
    now.back ||= b(1);
    now.prev ||= b(4);
    now.next ||= b(5);
  }
  for (const c of ["up", "down", "left", "right", "ok", "back", "prev", "next"] as Control[]) {
    if (!now[c]) {
      held.delete(c);
      continue;
    }
    const due = held.get(c);
    const repeats = c === "up" || c === "down" || c === "left" || c === "right";
    if (due === undefined) {
      held.set(c, t + 350);
      control(c);
    } else if (repeats && t >= due) {
      held.set(c, t + 110);
      control(c);
    }
  }
  requestAnimationFrame(pollPads);
}

window.addEventListener("gamepadconnected", () => {
  if (!polling) {
    polling = true;
    requestAnimationFrame(pollPads);
  }
});

// ------------------------------------------------------------------------------------------------- events

function onEvent(e: LauncherEvent) {
  const now = performance.now();
  switch (e.kind) {
    case "status":
      v.status = e.status;
      break;
    case "detail":
      v.detail = e.detail;
      break;
    case "phase":
      v.phase = e.phase;
      // a run the launcher didn't start from this window (a build on its way when it opened) is still a run
      if (e.phase !== "idle" && e.phase !== "done" && e.phase !== "failed") v.busy = true;
      onPhase(progress, e.phase, now);
      break;
    case "step":
      onStep(progress, e.done, e.total, now);
      return;
    case "stage":
      onStage(progress, e.at, e.to, e.secs, now);
      return;
    case "done":
      v.busy = false;
      if (e.ok) progress.shown = 100;
      void api.view().then((nv) => {
        v = nv;
        update();
      });
      break;
  }
  if (page === "home") update();
  else {
    tab = fixTab(v.settings, tab);
    rows = pageRows();
  }
}

async function main() {
  layout();
  window.addEventListener("resize", () => {
    layout();
    if (dialog) drawDialog();
  });
  api = await backend();
  v = await api.view();
  const q = new URLSearchParams(location.search);
  if (q.get("page") === "settings") {
    page = "settings";
    tab = fixTab(v.settings, Number(q.get("tab") ?? 0) % TABS.length);
  }
  homeSel = v.disc.state === 1 || v.disc.state === 2 ? 0 : 1;
  api.onEvent(onEvent);
  api.onConfirmClose(askQuit);
  api.onDrop((kind, paths) => {
    document.body.classList.toggle("dropping", kind === "over");
    if (kind !== "drop") return;
    for (const p of paths) {
      if (/\.(png|jpe?g|webp|bmp|gif)$/i.test(p)) void useCover(p);
      else if (!v.busy) void useDisc(p);
    }
  });
  $("cover").addEventListener("click", () => void pickCover());
  $("coverLink").addEventListener("click", () => void pickCover());
  // the game writes its letters while it runs: look again when the window comes back
  window.addEventListener("focus", () => void api.view().then((nv) => void syncHd(nv.hd_key)).catch(() => {}));
  renderPage();
  void syncHd(v.hd_key);
  await showCover();
  requestAnimationFrame(animate);
}

void main();

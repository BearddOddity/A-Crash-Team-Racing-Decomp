//! CTR Launcher: the left side shows the game's cover, the right side is a menu in the game's own style.
//! Play puts the player's own disc where the game reads it, recompiles CTR Native from source with the
//! compiler bundled beside the launcher, and starts it with the settings in ctr_native.ini.
//!
//! The window (../src, Bun and TypeScript) draws everything; this side does the work and owns the files.

#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod cover;
mod crashes;
mod disc;
mod hdtext;
mod ini;
mod merges;
mod paths;
mod rebuild;
mod recipe;
mod settings;
mod tasks;
mod update;
mod webview;

use serde::Serialize;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{Emitter, Manager, State};

use disc::DiscInfo;
use ini::Ini;
use paths::{Mode, Paths};
use settings::{Resolution, Settings, RESOLUTIONS};
use tasks::{Job, Phase, Worker};
use update::UpdateInfo;

pub struct Inner {
    pub settings: Settings,
    pub disc: DiscInfo,
    pub disc_source: String,
    pub cover_path: String,
    pub status: String,
    pub detail: String,
    pub phase: Phase,
}

pub struct Shared {
    pub paths: Paths,
    pub inner: Mutex<Inner>,
    pub busy: AtomicBool,
    pub cancel: AtomicBool,
    pub job: Job,
}

type App = Arc<Shared>;

/// Everything the window shows, in one answer.
#[derive(Serialize)]
struct View {
    mode: Mode,
    has_source: bool,
    data_root: String,
    settings: Settings,
    resolutions: &'static [Resolution],
    disc: DiscInfo,
    disc_source: String,
    cover_key: String,
    status: String,
    detail: String,
    phase: Phase,
    busy: bool,
    has_log: bool,
    has_game: bool,
    /// Every time the game crashed, newest first (crashes\ in the data folder).
    crashes: Vec<crashes::Crash>,
    /// The mod folders under the data folder's mods\.
    mods_found: Vec<String>,
    /// The skin folders under mods\, each with the racer it dresses.
    skins_found: Vec<settings::Skin>,
    /// The font files in the data folder's fonts\.
    fonts_found: Vec<String>,
    /// Changes when the game writes its rebuilt letters again (HD text on); empty with none.
    hd_key: String,
    version: &'static str,
    /// Where CHECK FOR UPDATE looks (launcher.ini `[update] source`): "releases" or "merges".
    update_source: &'static str,
}

fn view(app: &Shared) -> View {
    let inner = app.inner.lock().unwrap();
    View {
        mode: app.paths.mode,
        has_source: app.paths.src_root.is_some(),
        data_root: app.paths.data_root.display().to_string(),
        settings: inner.settings.clone(),
        resolutions: &RESOLUTIONS,
        disc: inner.disc.clone(),
        disc_source: inner.disc_source.clone(),
        cover_key: cover::key(&inner.cover_path),
        status: inner.status.clone(),
        detail: inner.detail.clone(),
        phase: inner.phase,
        busy: app.busy.load(Ordering::SeqCst),
        has_log: app.paths.newest_log().is_some(),
        has_game: app.paths.game_exe().is_some(),
        crashes: crashes::list(&crashes::dir(&app.paths.data_root)),
        mods_found: settings::find_mods(&app.paths.mods_dir()),
        skins_found: settings::find_skins(&app.paths.mods_dir()),
        fonts_found: settings::find_fonts(&app.paths.fonts_dir()),
        hd_key: if inner.settings.hd_text { hdtext::key(&app.paths.fonts_dir()) } else { String::new() },
        version: env!("CARGO_PKG_VERSION"),
        update_source: update::source_named(&app.paths).name(),
    }
}

fn save_launcher_paths(app: &Shared, inner: &Inner) {
    let mut ini = Ini::load(&app.paths.launcher_ini);
    ini.set("launcher", "disc", &app.paths.to_saved(&inner.disc_source));
    ini.set("launcher", "cover", &app.paths.to_saved(&inner.cover_path));
    let _ = ini.save(&app.paths.launcher_ini);
}

#[tauri::command]
fn launcher_view(app: State<'_, App>) -> View {
    view(&app)
}

#[tauri::command]
fn cover_image(app: State<'_, App>) -> Option<String> {
    let path = app.inner.lock().unwrap().cover_path.clone();
    if path.is_empty() {
        return None;
    }
    cover::data_url(Path::new(&path)).ok()
}

#[tauri::command]
fn choose_disc(app: State<'_, App>, path: String) -> Result<View, String> {
    if app.busy.load(Ordering::SeqCst) {
        return Err("Wait for the game to finish building first.".into());
    }
    let path = path.trim().trim_matches('"').to_string();
    let (info, image) = disc::choose(Path::new(&path));
    {
        let mut inner = app.inner.lock().unwrap();
        if inner.cover_path.is_empty() {
            if let Some(image) = image.filter(|p| cover::data_url(p).is_ok()) {
                inner.cover_path = image.display().to_string();
            }
        }
        inner.status = if info.playable() { "Ready".into() } else { String::new() };
        inner.detail = if info.playable() { "Press Play: the game is recompiled from source, then it starts.".into() } else { String::new() };
        inner.phase = Phase::Idle;
        inner.disc = info;
        inner.disc_source = path;
        save_launcher_paths(&app, &inner);
    }
    Ok(view(&app))
}

#[tauri::command]
fn set_cover(app: State<'_, App>, path: String) -> Result<View, String> {
    if !path.is_empty() {
        cover::data_url(Path::new(&path))?;
    }
    {
        let mut inner = app.inner.lock().unwrap();
        inner.cover_path = path;
        save_launcher_paths(&app, &inner);
    }
    Ok(view(&app))
}

#[tauri::command]
fn save_settings(app: State<'_, App>, settings: Settings) -> View {
    let mut s = settings;
    s.tidy();
    let mut ini = Ini::load(&app.paths.game_ini);
    s.save(&mut ini);
    settings::write_mods_folder(&mut ini, &s, &app.paths.mods_dir());
    settings::write_fonts_folder(&mut ini, &app.paths.fonts_dir());
    let _ = ini.save(&app.paths.game_ini);
    app.inner.lock().unwrap().settings = s;
    view(&app)
}

/// What the mods folder holds, written there the first time it is opened (never over the player's own).
const MODS_README: &str = "\
Crash Team Racing mods
======================

Every mod is opt-in: turn it on in the launcher's Settings > Mods. Your disc is never changed:
a mod is read beside it while you play, and with every mod off you play the original game.

A mod that replaces files: a folder in here holding them, named as CTR-tools extracts them
(bigfile.txt in this folder lists the names), or bigfile\\NNN.bin by BIGFILE index.
Turned-on mods load in order, a later one winning.

A skin or costume: a folder in here holding
  mod.ini     kind = skin
              character = crash   (crash, cortex, tiny, coco, ngin, dingo, polar, pura,
                                   pinstripe, papu, roo, joe, ntropy, pen, fake, oxide)
              name = Gold Crash
  model.ctr   the racer's model, as CTR-tools writes a .ctr
Pick it per racer in Settings > Mods; Original puts the disc's racer back.
With Costumes in game on, L1 / R1 on the character select screen tries every skin on too.
";

#[tauri::command]
fn open_mods(app: State<'_, App>) -> Result<View, String> {
    let dir = app.paths.mods_dir();
    std::fs::create_dir_all(&dir).map_err(|e| format!("Could not make the mods folder: {e}"))?;
    let readme = dir.join("README.txt");
    if !readme.exists() {
        let _ = std::fs::write(&readme, MODS_README);
    }
    // The game reads it from where the launcher says, wherever the build runs from.
    let mut ini = Ini::load(&app.paths.game_ini);
    ini.set("mods", "mods_dir", &dir.display().to_string());
    let _ = ini.save(&app.paths.game_ini);
    open_with_default(&dir).map_err(|e| format!("Could not open the mods folder: {e}"))?;
    Ok(view(&app))
}

/// What the fonts folder holds, written there the first time it is opened (never over the player's own).
const FONTS_README: &str = "\
Crash Team Racing in-game fonts
===============================

HD text (Settings > Graphics) rebuilds the game's own letters smooth at your resolution, from
your disc. A guide font makes their curves smoother still: put a TrueType or OpenType font
(.ttf, .otf or .ttc) in this folder, such as \"Crash-a-like\" from dafont.com, and pick it under
Guide font. A letter takes the guide's curves only where the guide's letter has the same shape
as the disc's; every other keeps its own. No font comes with the game: use one you are allowed to.

hd\\ holds the rebuilt letters the game writes for the launcher's own menus. They are made
from your disc: keep them to yourself.
";

/// The game's rebuilt letters for the menus' lettering (HD text on and the game has written them).
#[tauri::command]
fn hd_letters(app: State<'_, App>) -> Option<hdtext::HdFont> {
    if !app.inner.lock().unwrap().settings.hd_text {
        return None;
    }
    hdtext::read(&app.paths.fonts_dir(), hdtext::MENU_FONT)
}

#[tauri::command]
fn open_fonts(app: State<'_, App>) -> Result<View, String> {
    let dir = app.paths.fonts_dir();
    std::fs::create_dir_all(&dir).map_err(|e| format!("Could not make the fonts folder: {e}"))?;
    let readme = dir.join("README.txt");
    if !readme.exists() {
        let _ = std::fs::write(&readme, FONTS_README);
    }
    let mut ini = Ini::load(&app.paths.game_ini);
    settings::write_fonts_folder(&mut ini, &dir);
    let _ = ini.save(&app.paths.game_ini);
    open_with_default(&dir).map_err(|e| format!("Could not open the fonts folder: {e}"))?;
    Ok(view(&app))
}

#[tauri::command]
fn start(handle: tauri::AppHandle, app: State<'_, App>, play: bool, clean: bool, demo: bool) -> Result<(), String> {
    if app.busy.compare_exchange(false, true, Ordering::SeqCst, Ordering::SeqCst).is_err() {
        return Err("Already working.".into());
    }
    app.cancel.store(false, Ordering::SeqCst);
    {
        let mut inner = app.inner.lock().unwrap();
        inner.phase = Phase::Idle;
        inner.status = if play { "Getting ready".into() } else { "Rebuilding the game".into() };
        inner.detail = String::new();
    }
    let shared = Arc::clone(&app);
    let worker = Worker::new(handle, shared);
    std::thread::spawn(move || worker.run(play, clean, demo));
    Ok(())
}

#[tauri::command]
fn cancel(app: State<'_, App>) {
    if app.busy.load(Ordering::SeqCst) {
        app.cancel.store(true, Ordering::SeqCst);
        app.job.kill();
    }
}

#[tauri::command]
fn show_log(app: State<'_, App>) -> Result<(), String> {
    let log = app.paths.newest_log().ok_or("There is no log yet.")?;
    open_with_default(&log).map_err(|e| format!("Could not open the log: {e}"))
}

/// One crash's report, in the PC's text editor.
#[tauri::command]
fn open_crash(app: State<'_, App>, file: String) -> Result<(), String> {
    let path = crashes::report_path(&crashes::dir(&app.paths.data_root), &file).ok_or("That report is not there any more.")?;
    open_with_default(&path).map_err(|e| format!("Could not open the report: {e}"))
}

/// The crashes folder: the reports and the minidumps beside them.
#[tauri::command]
fn open_crashes(app: State<'_, App>) -> Result<(), String> {
    let dir = crashes::dir(&app.paths.data_root);
    std::fs::create_dir_all(&dir).map_err(|e| format!("Could not make the crashes folder: {e}"))?;
    open_with_default(&dir).map_err(|e| format!("Could not open the crashes folder: {e}"))
}

fn open_with_default(path: &Path) -> std::io::Result<()> {
    if cfg!(windows) {
        std::process::Command::new("explorer").arg(path).spawn().map(|_| ())
    } else if cfg!(target_os = "macos") {
        std::process::Command::new("open").arg(path).spawn().map(|_| ())
    } else {
        std::process::Command::new("xdg-open").arg(path).spawn().map(|_| ())
    }
}

#[tauri::command]
fn quit(handle: tauri::AppHandle, app: State<'_, App>) {
    if app.busy.load(Ordering::SeqCst) {
        app.cancel.store(true, Ordering::SeqCst);
        app.job.kill();
    }
    handle.exit(0);
}

/// The update work blocks (HTTP, git, file copies): it runs on tauri's blocking pool, never on the async
/// runtime itself, where reqwest's blocking client would panic.
async fn blocking<T: Send + 'static>(f: impl FnOnce() -> Result<T, String> + Send + 'static) -> Result<T, String> {
    tauri::async_runtime::spawn_blocking(f)
        .await
        .map_err(|e| format!("the update stopped: {e}"))?
}

fn set_status(app: &App, status: &str) {
    let mut inner = app.inner.lock().unwrap();
    inner.status = status.into();
    inner.detail = String::new();
}

#[tauri::command]
async fn check_update(app: State<'_, App>) -> Result<UpdateInfo, String> {
    let paths = app.paths.clone();
    let log = paths.log_dir.clone();
    let got = blocking(move || update::check(&paths)).await;
    match &got {
        Ok(i) => webview::note(
            &log,
            &format!(
                "update check ({}): on {}, newest {}, {}{}",
                i.source,
                i.current_version,
                if i.latest_version.is_empty() { "?" } else { &i.latest_version },
                if i.available { "an update to take" } else { "nothing new" },
                if i.can_rollback { format!(", rollback to {}", i.rollback_version) } else { String::new() }
            ),
        ),
        Err(e) => webview::note(&log, &format!("update check failed: {e}")),
    }
    got
}

/// Update or Roll Back on tauri's blocking pool, telling the window each stage for its progress bar; the
/// phase is `update` while it runs, then done or failed.
async fn run_update(handle: tauri::AppHandle, app: &App, what: &str, work: fn(&Paths) -> Result<String, String>) -> Result<String, String> {
    // Busy while it runs (a launcher rebuild takes minutes): Play waits, and so does a second update.
    if app.busy.compare_exchange(false, true, Ordering::SeqCst, Ordering::SeqCst).is_err() {
        return Err(format!("Wait until the build or the race is over, then {what}"));
    }
    let paths = app.paths.clone();
    let log = paths.log_dir.clone();
    send(&handle, app, tasks::Event::Phase { phase: Phase::Update });
    let shared = Arc::clone(app);
    let h = handle.clone();
    let done = blocking(move || {
        let _report = update::report_to(move |st| {
            send(&h, &shared, tasks::Event::Status { status: format!("{}...", st.status) });
            send(&h, &shared, tasks::Event::Stage { at: st.at, to: st.to, secs: st.secs });
        });
        work(&paths)
    })
    .await;
    app.busy.store(false, Ordering::SeqCst);
    webview::note(&log, &match &done {
        Ok(d) => format!("{what}: {d}"),
        Err(e) => format!("{what} failed: {e}"),
    });
    send(&handle, app, tasks::Event::Phase { phase: if done.is_ok() { Phase::Done } else { Phase::Failed } });
    let text = match &done {
        Ok(d) => d.clone(),
        Err(e) => e.clone(),
    };
    set_status(app, &text);
    done
}

/// An event for the window, kept in the view too (a page drawn again shows the same).
fn send(handle: &tauri::AppHandle, app: &Shared, event: tasks::Event) {
    {
        let mut inner = app.inner.lock().unwrap();
        match &event {
            tasks::Event::Status { status } => inner.status = status.clone(),
            tasks::Event::Phase { phase } => inner.phase = *phase,
            _ => {}
        }
    }
    let _ = handle.emit("launcher", event);
}

/// Installs the update (launcher.ini's source: the game's source, or the launcher) and says what happened.
#[tauri::command]
async fn install_update(handle: tauri::AppHandle, app: State<'_, App>) -> Result<String, String> {
    run_update(handle, &app, "update", update::apply).await
}

#[tauri::command]
async fn rollback_update_cmd(handle: tauri::AppHandle, app: State<'_, App>) -> Result<String, String> {
    run_update(handle, &app, "roll back", update::rollback).await
}

/// After an update or a rollback: starts the launcher now in place (the new one) and closes this one.
#[tauri::command]
fn restart_launcher(handle: tauri::AppHandle, app: State<'_, App>) -> Result<(), String> {
    if app.busy.load(Ordering::SeqCst) {
        return Err("Wait until the build or the race is over".into());
    }
    webview::note(&app.paths.log_dir, "restarting into the new launcher");
    update::relaunch()?;
    handle.exit(0);
    Ok(())
}

/// launcher.ini, ctr_native.ini and the disc already placed in assets\ (an earlier run, a checkout).
fn load(paths: Paths, work_area: (i32, i32)) -> Shared {
    let launcher = Ini::load(&paths.launcher_ini);
    let settings = Settings::load(&Ini::load(&paths.game_ini), settings::default_resolution(work_area.0, work_area.1));
    let disc_source = paths.from_saved(&launcher.get("launcher", "disc").unwrap_or_default());
    let mut cover_path = paths.from_saved(&launcher.get("launcher", "cover").unwrap_or_default());

    let placed = paths.assets().join("ctr-u.bin");
    let source = Path::new(&disc_source);
    let disc = if !disc_source.is_empty() && source.exists() {
        disc::choose(source).0
    } else if placed.is_file() {
        disc::analyze_bin(&placed)
    } else {
        DiscInfo::default()
    };

    if cover_path.is_empty() || !Path::new(&cover_path).is_file() {
        let names = ["cover.png", "cover.jpg", "cover.jpeg", "cover.webp", "cover.bmp", "cover.gif"];
        cover_path = names
            .iter()
            .flat_map(|n| [paths.data_root.join(n), paths.assets().join(n)])
            .find(|p| p.is_file())
            .map(|p| p.display().to_string())
            .unwrap_or_default();
    }

    let (status, detail) = if disc.playable() {
        ("Ready".to_string(), "Press Play: the game is recompiled from source, then it starts.".to_string())
    } else {
        ("Waiting for your disc".to_string(), String::new())
    };
    Shared {
        paths,
        inner: Mutex::new(Inner { settings, disc, disc_source, cover_path, status, detail, phase: Phase::Idle }),
        busy: AtomicBool::new(false),
        cancel: AtomicBool::new(false),
        job: Job::new(),
    }
}

fn exe_dir() -> PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(Path::to_path_buf))
        .unwrap_or_else(|| PathBuf::from("."))
}

fn main() {
    let dir = exe_dir();
    // Started by an update: waits for the old launcher and its window to be gone first (update::init).
    let restarted = update::init();
    let paths = Paths::find(&dir);
    // launcher.ini names where CHECK FOR UPDATE looks: published releases for a package, merged pull requests for a
    // developer's checkout, unless it says otherwise.
    update::source(&paths);
    // The window needs WebView2: Windows' own, else the one in webview2\ beside the launcher (webview.rs).
    // After an update the log goes on, so what the update did and how the restart went are read together.
    match &restarted {
        Some(line) => webview::note(&paths.log_dir, line),
        None => webview::new_log(&paths.log_dir),
    }
    let setting = Ini::load(&paths.launcher_ini).get("window", "webview2").unwrap_or_default();
    let picked = webview::prepare(&dir, &setting, &paths.log_dir);
    webview::note(&paths.log_dir, &format!("window: {}", picked.describe()));
    // Portable: the window's data beside the launcher, not in %LOCALAPPDATA%.
    let beside = webview::keep_data_beside(&paths.data_root);
    if !beside {
        webview::note(&paths.log_dir, "window data: this folder can't be written to, so WebView2 keeps it in %LOCALAPPDATA%");
    }
    // Tauri makes %LOCALAPPDATA%\<identifier> for any window not given a data folder of its own, so the window is
    // given that same folder (tauri.conf.json's main window has "create": false and is made in run's setup).
    let data_dir = (cfg!(windows) && beside).then(|| webview::data_folder(&paths.data_root));
    let log_dir = paths.log_dir.clone();
    let error = match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| run(paths, data_dir))) {
        Ok(Ok(())) => return,
        Ok(Err(e)) => e.to_string(),
        Err(panic) => panic
            .downcast_ref::<String>()
            .cloned()
            .or_else(|| panic.downcast_ref::<&str>().map(|s| s.to_string()))
            .unwrap_or_else(|| "it stopped".to_string()),
    };
    webview::note(&log_dir, &format!("the window could not start: {error}"));
    // Just after an update the old window's WebView2 can still be letting go: one more start, a moment later,
    // in a process of its own (a window's event loop can't be made twice in one).
    let args: Vec<String> = std::env::args().collect();
    if restarted.is_some() && !args.iter().any(|a| a == update::RETRIED) {
        std::thread::sleep(std::time::Duration::from_secs(2));
        let again = [update::AFTER_UPDATE.to_string(), std::process::id().to_string(), update::RETRIED.to_string()];
        if update::exe_path().and_then(|exe| update::relaunch_at(&exe, &again)).is_ok() {
            webview::note(&log_dir, "starting the window once more");
            std::process::exit(1);
        }
    }
    // Without a window there is nowhere else to say it: a plain Windows message box, and the log.
    webview::message_box(&webview::missing_text(&picked, &error));
    std::process::exit(1);
}

fn run(paths: Paths, data_dir: Option<PathBuf>) -> tauri::Result<()> {
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .setup(move |app| {
            // The game's window sizes are screen pixels, not the desktop's scaled ones: the physical work area.
            let work = app
                .primary_monitor()
                .ok()
                .flatten()
                .map(|m| (m.work_area().size.width as i32, m.work_area().size.height as i32))
                .unwrap_or((1920, 1040));
            app.manage::<App>(Arc::new(load(paths.clone(), work)));
            let config = app.config().app.windows.iter().find(|w| w.label == "main").cloned().ok_or("tauri.conf.json has no main window")?;
            let mut window = tauri::WebviewWindowBuilder::from_config(app.handle(), &config)?;
            if let Some(dir) = &data_dir {
                window = window.data_directory(dir.clone());
            }
            window.build()?;
            Ok(())
        })
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { api, .. } = event {
                let app = window.state::<App>();
                let building = app.busy.load(Ordering::SeqCst) && app.inner.lock().unwrap().phase != Phase::Playing;
                if building {
                    // The window asks first, in the game's style, then calls quit.
                    api.prevent_close();
                    let _ = window.emit("confirm-close", ());
                }
            }
        })
        .invoke_handler(tauri::generate_handler![
            launcher_view,
            cover_image,
            choose_disc,
            set_cover,
            save_settings,
            open_mods,
            open_fonts,
            hd_letters,
            start,
            cancel,
            show_log,
            open_crash,
            open_crashes,
            quit,
            check_update,
            install_update,
            rollback_update_cmd,
            restart_launcher
        ])
        .run(tauri::generate_context!())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn loads_with_nothing_there() {
        let dir = std::env::temp_dir().join(format!("ctr-launcher-load-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let shared = load(Paths::find(&dir), (1920, 1040));
        let inner = shared.inner.lock().unwrap();
        assert_eq!(inner.disc.state, 0);
        assert_eq!(inner.status, "Waiting for your disc");
        assert_eq!((inner.settings.width, inner.settings.height), (1600, 900));
        drop(inner);
        let _ = std::fs::remove_dir_all(&dir);
    }
}

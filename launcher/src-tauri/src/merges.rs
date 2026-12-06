//! Update from merged pull requests: what CHECK FOR UPDATE does for a developer's git checkout (launcher.ini
//! `[update] source = merges`; `releases`, a package's default, is update.rs).
//!
//! What changes is the game's source: Play recompiles the game from it, so a pull request merged into master
//! on GitHub (BearddOddity/ctr-native) reaches the player at their next Play. When the source is a git checkout
//! and the merges changed launcher\, the launcher is built again on this PC and takes the running one's place
//! (rebuild.rs; Bun and Rust needed), and Rollback brings the one it replaced back.
//!
//! Two kinds of source:
//!   a package's source\ (a copy; BUILD_ID names the commit it came from): GitHub's zip of master's newest
//!     commit is downloaded, the files a package carries (package_windows.py's SOURCE_PATHS) are taken out
//!     into source.new\ and checked (a ctr-native source, with a build recipe this launcher reads), then
//!     swapped in. The source it replaced stays as source.backup\ for Rollback.
//!   a git checkout (a developer's, or a package whose source\ is a clone): fast-forwarded to the remote's
//!     master with git, only while it is on master and holds no commit master lacks. The commit it was on
//!     is noted in the checkout's git folder (ctr-launcher-rollback) for Rollback, `git reset --keep`.
//!
//! A file whose bytes are the same keeps its time and every changed one is newer than the last build, so
//! the next Play recompiles only what the merges changed (recipe.rs `fresh`); a rollback the same way.
//!
//! Everything here blocks (HTTP, git, file copies): main.rs runs it on tauri's blocking pool.
//! `CTR_LAUNCHER_GITHUB_API` replaces https://api.github.com (tests, a mirror).

use serde::Deserialize;
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::Command;

use crate::paths::{looks_like_source, Mode, Paths};
use crate::rebuild;
use crate::recipe::Recipe;
use crate::update::stage;
use crate::update::{client, UpdateInfo, OLD_REPO_NAMES, REPO_NAME, REPO_OWNER};

/// The branch pull requests merge into.
pub const BRANCH: &str = "master";

/// package_windows.py's SOURCE_PATHS: what a package's source\ holds (a test keeps the two the same). A path
/// ending in / is a folder and everything under it.
pub const SOURCE_PATHS: &[&str] = &[
    "CMakeLists.txt",
    "main.c",
    "LICENSE",
    "THIRD_PARTY_NOTICES.md",
    "README.md",
    "tools/launcher/build-recipe.json",
    "game/",
    "include/",
    "platform/",
    "externals/SDL/",
    "externals/cgltf/",
    "externals/stb/",
];

const ROLLBACK_NOTE: &str = "ctr-launcher-rollback";
const RECIPE: &str = "tools/launcher/build-recipe.json";

fn api() -> String {
    std::env::var("CTR_LAUNCHER_GITHUB_API")
        .ok()
        .map(|s| s.trim().trim_end_matches('/').to_string())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "https://api.github.com".to_string())
}

fn repo(api: &str) -> String {
    format!("{api}/repos/{REPO_OWNER}/{REPO_NAME}")
}

fn short(sha: &str) -> String {
    sha.trim().chars().take(12).collect()
}

fn carried(rel: &str) -> bool {
    SOURCE_PATHS.iter().any(|p| rel == *p || (p.ends_with('/') && rel.starts_with(p)))
}

enum Tree {
    /// A package's source\ folder, a copy.
    Copy(PathBuf),
    /// A git checkout.
    Git(PathBuf),
}

fn tree(paths: &Paths) -> Result<Tree, String> {
    let src = paths
        .src_root
        .clone()
        .ok_or("This launcher has no game source to update: it plays the ctr_native.exe beside it")?;
    if src.join(".git").exists() {
        return Ok(Tree::Git(src));
    }
    if paths.mode != Mode::Package {
        return Err(format!("{} is neither a package's source\\ nor a git checkout: update it by hand", src.display()));
    }
    Ok(Tree::Copy(src))
}

fn info(current: &str, (can_rollback, rollback_version): (bool, String)) -> UpdateInfo {
    let current = if current.is_empty() { "unknown".to_string() } else { short(current) };
    UpdateInfo {
        available: false,
        current_version: current.clone(),
        latest_version: current,
        release_notes: String::new(),
        download_url: String::new(),
        can_rollback,
        rollback_version,
        source: "merges".into(),
        restart: false,
        rollback_restart: false,
        launcher_version: String::new(),
    }
}

/// What the update menu shows. Rollback is reported even when GitHub can't be reached.
pub fn check(paths: &Paths) -> Result<UpdateInfo, String> {
    match tree(paths)? {
        Tree::Copy(src) => copy_check(&src, &api()),
        Tree::Git(dir) => git_check(paths, &dir),
    }
}

/// Takes master's newest commit into the source. Returns what to tell the player.
pub fn apply(paths: &Paths) -> Result<String, String> {
    match tree(paths)? {
        Tree::Copy(src) => copy_apply(&src, &api()),
        Tree::Git(dir) => git_apply(paths, &dir),
    }
}

/// Puts the source the last update replaced back (and the launcher, when that update rebuilt it).
pub fn rollback(paths: &Paths) -> Result<String, String> {
    match tree(paths)? {
        Tree::Copy(src) => copy_rollback(&src),
        Tree::Git(dir) => git_rollback(paths, &dir),
    }
}

// ------------------------------------------------------------------------------------------- the notes

/// One line per merged pull request ("#29 No vertex wobble"), newest first; with none, each commit's first
/// line. `messages` are whole commit messages, newest first.
pub fn notes(messages: &[String]) -> String {
    const MAX: usize = 12;
    let mut prs = Vec::new();
    let mut commits = Vec::new();
    for m in messages {
        let mut lines = m.lines().map(str::trim);
        let subject = lines.next().unwrap_or("");
        if let Some(rest) = subject.strip_prefix("Merge pull request #") {
            let number: String = rest.chars().take_while(char::is_ascii_digit).collect();
            let title = lines.find(|l| !l.is_empty()).unwrap_or("").to_string();
            prs.push(if title.is_empty() { format!("#{number}") } else { format!("#{number} {title}") });
        } else if !subject.is_empty() && !subject.starts_with("Merge branch ") && !subject.starts_with("Merge remote-tracking ") {
            commits.push(subject.to_string());
        }
    }
    let list = if prs.is_empty() { commits } else { prs };
    let mut out: Vec<String> = list.iter().take(MAX).cloned().collect();
    if list.len() > MAX {
        out.push(format!("and {} more", list.len() - MAX));
    }
    out.join("\n")
}

// ---------------------------------------------------------------------------------- a package's source\

#[derive(Deserialize)]
struct Commit {
    sha: String,
    commit: CommitBody,
}

#[derive(Deserialize)]
struct CommitBody {
    message: String,
}

#[derive(Deserialize)]
struct Compare {
    status: String,
    #[serde(default)]
    commits: Vec<Commit>,
}

fn get_json<T: serde::de::DeserializeOwned>(url: &str) -> Result<T, String> {
    let response = client()?
        .get(url)
        .header("Accept", "application/vnd.github+json")
        .send()
        .map_err(|e| format!("Could not reach GitHub: {e}"))?;
    if !response.status().is_success() {
        return Err(format!("GitHub answered {}", response.status()));
    }
    response.json().map_err(|e| format!("GitHub's answer could not be read: {e}"))
}

/// The commit a package's source came from: its BUILD_ID, without the "-dirty" a package made from a
/// changed checkout carries. Empty when unknown.
fn build_id(src: &Path) -> String {
    let id = fs::read_to_string(src.join("BUILD_ID")).unwrap_or_default();
    let id = id.trim().trim_end_matches("-dirty");
    if id == "unknown" || !id.chars().all(|c| c.is_ascii_hexdigit()) {
        return String::new();
    }
    id.to_ascii_lowercase()
}

fn sibling(src: &Path, what: &str) -> PathBuf {
    let name = src.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_else(|| "source".into());
    src.with_file_name(format!("{name}.{what}"))
}

fn copy_backup(src: &Path) -> (bool, String) {
    let backup = sibling(src, "backup");
    if !looks_like_source(&backup) {
        return (false, String::new());
    }
    let id = build_id(&backup);
    (true, if id.is_empty() { "the previous source".into() } else { short(&id) })
}

fn copy_check(src: &Path, api: &str) -> Result<UpdateInfo, String> {
    let current = build_id(src);
    let mut info = info(&current, copy_backup(src));
    let latest: Commit = match get_json(&format!("{}/commits/{BRANCH}", repo(api))) {
        Ok(c) => c,
        Err(e) if info.can_rollback => {
            info.release_notes = e;
            return Ok(info);
        }
        Err(e) => return Err(e),
    };
    info.latest_version = short(&latest.sha);
    info.download_url = format!("{}/zipball/{}", repo(api), latest.sha);
    if !current.is_empty() && latest.sha.to_ascii_lowercase().starts_with(&current) {
        return Ok(info);
    }
    info.available = true;
    if current.is_empty() {
        info.release_notes = notes(&[latest.commit.message]);
        return Ok(info);
    }
    match get_json::<Compare>(&format!("{}/compare/{current}...{}", repo(api), latest.sha)) {
        Ok(c) if c.status == "ahead" => {
            let messages: Vec<String> = c.commits.into_iter().rev().map(|c| c.commit.message).collect();
            info.release_notes = notes(&messages);
        }
        Ok(c) if c.status == "identical" => info.available = false,
        Ok(c) => {
            // "behind" or "diverged": this source has commits master doesn't (a package made from a branch).
            let messages: Vec<String> = c.commits.into_iter().rev().map(|c| c.commit.message).collect();
            info.available = false;
            info.release_notes = format!(
                "This source ({}) has changes {BRANCH} doesn't have yet, so Update leaves it as it is until they are merged.{}",
                short(&current),
                if messages.is_empty() { String::new() } else { format!(" {BRANCH} has:\n\n{}", notes(&messages)) }
            );
        }
        // GitHub doesn't know this source's commit: it was packaged from one never pushed.
        Err(_) => {
            info.release_notes = format!(
                "GitHub doesn't know this source's commit ({}); updating replaces it with {BRANCH}.\n\n{}",
                short(&current),
                notes(&[latest.commit.message])
            )
        }
    }
    Ok(info)
}

fn copy_apply(src: &Path, api: &str) -> Result<String, String> {
    stage("Looking for merges", 0, 10, 3);
    let info = copy_check(src, api)?;
    if !info.available {
        return Err(if info.release_notes.is_empty() { "The game's source is up to date".into() } else { info.release_notes });
    }
    // Downloaded beside the source, not in %TEMP%: a portable package writes nothing outside its folder.
    let zip_path = sibling(src, "download.zip");
    let new = sibling(src, "new");
    let _ = fs::remove_dir_all(&new);
    stage("Downloading the game's source", 10, 70, 20);
    let result = download(&info.download_url, &zip_path)
        .and_then(|_| {
            stage("Unpacking the game's source", 70, 95, 5);
            unpack(&zip_path, &new)
        })
        .and_then(|_| fs::write(new.join("BUILD_ID"), format!("{}\n", info.latest_version)).map_err(|e| e.to_string()))
        .and_then(|_| usable(&new))
        .and_then(|_| {
            stage("Putting the new source in", 95, 100, 2);
            keep_times(src, &new);
            swap_in(src, &new)
        });
    let _ = fs::remove_file(&zip_path);
    if result.is_err() {
        let _ = fs::remove_dir_all(&new);
    }
    result.map(|_| format!("Updated to {}: Play rebuilds the game", info.latest_version))
}

fn download(url: &str, to: &Path) -> Result<(), String> {
    let mut response = client()?.get(url).send().map_err(|e| format!("Failed to start the download: {e}"))?;
    if !response.status().is_success() {
        return Err(format!("Download failed: {}", response.status()));
    }
    let mut file = fs::File::create(to).map_err(|e| format!("Failed to save the download: {e}"))?;
    std::io::copy(&mut response, &mut file).map_err(|e| format!("Failed to save the download: {e}"))?;
    Ok(())
}

/// GitHub's zip of a commit holds one folder (owner-repo-sha); the files a package carries come out of it.
fn unpack(zip_path: &Path, to: &Path) -> Result<(), String> {
    let file = fs::File::open(zip_path).map_err(|e| format!("Failed to open the download: {e}"))?;
    let mut archive = zip::ZipArchive::new(file).map_err(|e| format!("The download is not a zip: {e}"))?;
    let mut count = 0;
    for i in 0..archive.len() {
        let mut entry = archive.by_index(i).map_err(|e| format!("Failed to read the zip: {e}"))?;
        if entry.is_dir() {
            continue;
        }
        let Some(name) = entry.enclosed_name().map(Path::to_path_buf) else { continue };
        let parts: Vec<String> = name.components().skip(1).map(|c| c.as_os_str().to_string_lossy().into_owned()).collect();
        let rel = parts.join("/");
        if rel.is_empty() || !carried(&rel) {
            continue;
        }
        let out = to.join(&rel);
        if let Some(dir) = out.parent() {
            fs::create_dir_all(dir).map_err(|e| format!("Failed to unpack the source: {e}"))?;
        }
        let mut f = fs::File::create(&out).map_err(|e| format!("Failed to unpack the source: {e}"))?;
        std::io::copy(&mut entry, &mut f).map_err(|e| format!("Failed to unpack the source: {e}"))?;
        count += 1;
    }
    if count == 0 {
        return Err("The download held no game source".into());
    }
    Ok(())
}

/// A source this launcher can build: ctr-native's, with a build recipe of the format it reads.
pub(crate) fn usable(src: &Path) -> Result<(), String> {
    if !looks_like_source(src) {
        return Err("The download is not ctr-native's source".into());
    }
    Recipe::load(&src.join(RECIPE)).map(|_| ()).map_err(|e| format!("This launcher can't build the newest source ({e}): it needs a newer launcher"))
}

fn files(root: &Path) -> Vec<PathBuf> {
    let mut out = Vec::new();
    let mut stack = vec![root.to_path_buf()];
    while let Some(dir) = stack.pop() {
        let Ok(entries) = fs::read_dir(&dir) else { continue };
        for e in entries.flatten() {
            let p = e.path();
            match e.file_type() {
                Ok(t) if t.is_dir() => stack.push(p),
                Ok(t) if t.is_file() => out.push(p.strip_prefix(root).map(Path::to_path_buf).unwrap_or(p)),
                _ => {}
            }
        }
    }
    out
}

pub(crate) fn same_bytes(a: &Path, b: &Path) -> bool {
    let (Ok(ma), Ok(mb)) = (fs::metadata(a), fs::metadata(b)) else { return false };
    if ma.len() != mb.len() {
        return false;
    }
    let (Ok(mut fa), Ok(mut fb)) = (fs::File::open(a), fs::File::open(b)) else { return false };
    let (mut ba, mut bb) = (vec![0u8; 64 * 1024], vec![0u8; 64 * 1024]);
    loop {
        let (Ok(na), Ok(nb)) = (fa.read(&mut ba), fb.read(&mut bb)) else { return false };
        if na != nb || ba[..na] != bb[..nb] {
            return false;
        }
        if na == 0 {
            return true;
        }
    }
}

fn set_time(p: &Path, t: std::time::SystemTime) {
    if let Ok(f) = fs::File::options().write(true).open(p) {
        let _ = f.set_modified(t);
    }
}

/// Each file of `new` that `old` holds with the same bytes takes old's time, so the build sees it unchanged.
pub(crate) fn keep_times(old: &Path, new: &Path) {
    for rel in files(new) {
        let (o, n) = (old.join(&rel), new.join(&rel));
        if same_bytes(&o, &n) {
            if let Ok(t) = fs::metadata(&o).and_then(|m| m.modified()) {
                set_time(&n, t);
            }
        }
    }
}

/// Each file of `now` that `before` doesn't hold with the same bytes is made newer than any build.
fn touch_changed(before: &Path, now: &Path) {
    let t = std::time::SystemTime::now();
    for rel in files(now) {
        if !same_bytes(&before.join(&rel), &now.join(&rel)) {
            set_time(&now.join(&rel), t);
        }
    }
}

/// source\ -> source.backup\, source.new\ -> source\; on failure source\ is put back.
pub(crate) fn swap_in(src: &Path, new: &Path) -> Result<(), String> {
    let backup = sibling(src, "backup");
    if backup.exists() {
        fs::remove_dir_all(&backup).map_err(|e| format!("Failed to remove the older backup {}: {e}", backup.display()))?;
    }
    fs::rename(src, &backup).map_err(|e| format!("Failed to move the source aside (a file in it open?): {e}"))?;
    if let Err(e) = fs::rename(new, src) {
        let _ = fs::rename(&backup, src);
        return Err(format!("Failed to put the new source in place: {e}"));
    }
    Ok(())
}

pub(crate) fn copy_rollback(src: &Path) -> Result<String, String> {
    let backup = sibling(src, "backup");
    if !looks_like_source(&backup) {
        return Err("No earlier source to roll back to".into());
    }
    let (_, version) = copy_backup(src);
    let gone = sibling(src, "rolled");
    let _ = fs::remove_dir_all(&gone);
    fs::rename(src, &gone).map_err(|e| format!("Failed to move the source aside (a file in it open?): {e}"))?;
    if let Err(e) = fs::rename(&backup, src) {
        let _ = fs::rename(&gone, src);
        return Err(format!("Failed to put the earlier source back: {e}"));
    }
    touch_changed(&gone, src);
    let _ = fs::remove_dir_all(&gone);
    Ok(format!("Back to {version}: Play rebuilds the game"))
}

// ------------------------------------------------------------------------------------------ a git checkout

#[cfg(windows)]
pub(crate) fn no_window(cmd: &mut Command) {
    use std::os::windows::process::CommandExt;
    cmd.creation_flags(0x0800_0000);
}

#[cfg(not(windows))]
pub(crate) fn no_window(_cmd: &mut Command) {}

/// The game's build id when its source is a git checkout, as CMakeLists.txt makes it: the first 12 digits of
/// HEAD (read from .git itself, so git need not be installed), "-dirty" when git says a tracked file changed.
/// None when the source is no checkout (a package's copy: its BUILD_ID names the commit).
pub fn checkout_id(src: &Path) -> Option<String> {
    let head = head_commit(src)?;
    let dirty = git_status(src, &["diff", "--quiet"]) == Some(1);
    Some(format!("{}{}", &head[..12], if dirty { "-dirty" } else { "" }))
}

/// HEAD's commit, from the files in .git: a folder, or a worktree's "gitdir:" file; a branch's ref loose or
/// in packed-refs (a worktree keeps those in its commondir).
fn head_commit(src: &Path) -> Option<String> {
    let dot = src.join(".git");
    let dir = if dot.is_dir() {
        dot
    } else {
        let text = fs::read_to_string(&dot).ok()?;
        let p = PathBuf::from(text.trim().strip_prefix("gitdir:")?.trim());
        if p.is_absolute() { p } else { src.join(p) }
    };
    let common = match fs::read_to_string(dir.join("commondir")) {
        Ok(c) => {
            let p = PathBuf::from(c.trim());
            if p.is_absolute() { p } else { dir.join(p) }
        }
        Err(_) => dir.clone(),
    };
    let head = fs::read_to_string(dir.join("HEAD")).ok()?;
    let head = head.trim();
    let sha = match head.strip_prefix("ref:") {
        None => head.to_string(),
        Some(name) => {
            let name = name.trim();
            match fs::read_to_string(dir.join(name)).or_else(|_| fs::read_to_string(common.join(name))) {
                Ok(s) => s.trim().to_string(),
                Err(_) => fs::read_to_string(common.join("packed-refs")).ok()?.lines().find_map(|l| {
                    let mut it = l.split_whitespace();
                    let sha = it.next()?;
                    (it.next()? == name).then(|| sha.to_string())
                })?,
            }
        }
    };
    (sha.len() >= 12 && sha.bytes().all(|b| b.is_ascii_hexdigit())).then(|| sha.to_ascii_lowercase())
}

/// git's exit code (`merge-base --is-ancestor`, `diff --quiet`: 0 yes, 1 no), None when it can't run.
pub(crate) fn git_status(dir: &Path, args: &[&str]) -> Option<i32> {
    let mut cmd = Command::new("git");
    cmd.arg("-C").arg(dir).args(args).env("GIT_TERMINAL_PROMPT", "0").stdout(std::process::Stdio::null()).stderr(std::process::Stdio::null());
    no_window(&mut cmd);
    cmd.status().ok()?.code()
}

pub(crate) fn git(dir: &Path, args: &[&str]) -> Result<String, String> {
    let mut cmd = Command::new("git");
    cmd.arg("-C").arg(dir).args(args).env("GIT_TERMINAL_PROMPT", "0");
    no_window(&mut cmd);
    let out = cmd
        .output()
        .map_err(|e| format!("The game's source is a git checkout, and git could not be started ({e}): put git on PATH"))?;
    if !out.status.success() {
        let err = String::from_utf8_lossy(&out.stderr).trim().to_string();
        return Err(if err.is_empty() { format!("git {} failed", args.join(" ")) } else { format!("git {}: {err}", args[0]) });
    }
    Ok(String::from_utf8_lossy(&out.stdout).trim().to_string())
}

/// The remote that is github.com/BearddOddity/A-Crash-Team-Racing-Decomp, or the same repository under an old name
/// (any remote name, https or ssh), else origin.
fn remote(dir: &Path) -> Result<String, String> {
    let list = git(dir, &["remote", "-v"])?;
    let wants: Vec<String> = std::iter::once(REPO_NAME)
        .chain(OLD_REPO_NAMES.iter().copied())
        .map(|name| format!("{REPO_OWNER}/{name}").to_ascii_lowercase())
        .collect();
    let mut names = Vec::new();
    for line in list.lines() {
        let parts: Vec<&str> = line.split_whitespace().collect();
        if parts.len() < 3 || parts[2] != "(fetch)" {
            continue;
        }
        let url = parts[1].to_ascii_lowercase();
        let url = url.trim_end_matches('/').trim_end_matches(".git");
        if wants.iter().any(|w| url.ends_with(w.as_str())) {
            return Ok(parts[0].to_string());
        }
        names.push(parts[0].to_string());
    }
    if names.iter().any(|n| n == "origin") {
        return Ok("origin".into());
    }
    Err(format!("This checkout has no remote for github.com/{REPO_OWNER}/{REPO_NAME}"))
}

fn rollback_note(dir: &Path) -> Option<PathBuf> {
    git(dir, &["rev-parse", "--absolute-git-dir"]).ok().map(|d| PathBuf::from(d).join(ROLLBACK_NOTE))
}

/// What the last update left for Rollback: the commit before it, the one it went to, and whether it rebuilt
/// the launcher (its "launcher" word; the launcher it replaced is CTR Launcher.exe.backup).
struct Noted {
    before: String,
    after: String,
    launcher: bool,
}

fn git_noted(dir: &Path) -> Option<Noted> {
    let text = fs::read_to_string(rollback_note(dir)?).ok()?;
    let mut it = text.split_whitespace();
    let (before, after) = (it.next()?.to_string(), it.next()?.to_string());
    Some(Noted { before, after, launcher: it.next() == Some("launcher") })
}

fn write_note(dir: &Path, before: &str, after: &str, launcher: bool) {
    if let Some(note) = rollback_note(dir) {
        let _ = fs::write(note, format!("{before} {after}{}\n", if launcher { " launcher" } else { "" }));
    }
}

/// Rollback is offered while the checkout is still on the commit the last update took it to.
fn git_backup(dir: &Path, head: &str) -> (bool, String) {
    match git_noted(dir) {
        Some(n) if n.after == head => (true, short(&n.before)),
        _ => (false, String::new()),
    }
}

/// The running launcher, when Update keeps it in step with the source: a package's CTR Launcher.exe (not a
/// developer's build in target\).
fn package_exe(paths: &Paths) -> Option<PathBuf> {
    if paths.mode != Mode::Package {
        return None;
    }
    crate::update::exe_path().ok()
}

/// Whether the launcher in the checkout at `target` differs from the running one, and Update can build it:
/// then the update is available, restarts the window, and its notes are what changed the launcher.
fn launcher_look(paths: &Paths, dir: &Path, target: &str, info: &mut UpdateInfo) -> bool {
    let Some(own) = rebuild::BUILT_FROM else { return false };
    if package_exe(paths).is_none() {
        return false;
    }
    let Some(changes) = rebuild::behind(dir, own, target) else { return false };
    if rebuild::tools().is_none() {
        let why = "The launcher changed too. Building it needs Bun and Rust on this PC, so it stays as it is.";
        info.release_notes = if info.release_notes.is_empty() { why.into() } else { format!("{}\n\n{why}", info.release_notes) };
        return false;
    }
    info.available = true;
    info.restart = true;
    info.launcher_version = short(target);
    if info.release_notes.is_empty() {
        info.release_notes = notes(&changes);
    }
    true
}

/// The check, and master's newest commit it fetched (when it is one to take).
fn git_look(dir: &Path) -> Result<(UpdateInfo, String), String> {
    let head = git(dir, &["rev-parse", "HEAD"])?;
    let mut info = info(&head, git_backup(dir, &head));
    let fetched = remote(dir).and_then(|r| git(dir, &["fetch", "--quiet", "--no-tags", &r, BRANCH])).and_then(|_| git(dir, &["rev-parse", "FETCH_HEAD"]));
    let latest = match fetched {
        Ok(l) => l,
        Err(e) if info.can_rollback => {
            info.release_notes = e;
            return Ok((info, String::new()));
        }
        Err(e) => return Err(e),
    };
    info.latest_version = short(&latest);
    if latest == head {
        return Ok((info, latest));
    }
    let log = git(dir, &["log", "--format=%B%x1e", &format!("HEAD..{latest}")])?;
    let messages: Vec<String> = log.split('\x1e').map(|m| m.trim().to_string()).filter(|m| !m.is_empty()).collect();
    if messages.is_empty() {
        // master is behind this checkout: nothing new to take.
        return Ok((info, latest));
    }
    let list = notes(&messages);
    let branch = git(dir, &["symbolic-ref", "--short", "-q", "HEAD"]).unwrap_or_default();
    if branch != BRANCH {
        let on = if branch.is_empty() { "on no branch".to_string() } else { format!("on branch {branch}") };
        info.release_notes = format!("The game's source is {on}. Update follows {BRANCH}, so it leaves this checkout as it is: switch it to {BRANCH} to take these.\n\n{list}");
        return Ok((info, latest));
    }
    if git(dir, &["merge-base", "--is-ancestor", "HEAD", &latest]).is_err() {
        info.release_notes = format!("This checkout has commits {BRANCH} doesn't, so Update leaves it as it is: merge {BRANCH} yourself to take these.\n\n{list}");
        return Ok((info, latest));
    }
    info.available = true;
    info.release_notes = list;
    Ok((info, latest))
}

fn git_check(paths: &Paths, dir: &Path) -> Result<UpdateInfo, String> {
    let (mut info, latest) = git_look(dir)?;
    let target = if info.available { latest } else { git(dir, &["rev-parse", "HEAD"])? };
    launcher_look(paths, dir, &target, &mut info);
    // Rollback brings back the launcher the last update replaced, when it rebuilt one.
    if info.can_rollback && git_noted(dir).is_some_and(|n| n.launcher) {
        info.rollback_restart = package_exe(paths).is_some_and(|exe| crate::update::rollback_info(&exe).0);
    }
    Ok(info)
}

/// Fast-forwards the checkout to master's newest commit, then rebuilds the launcher when that changed it.
fn git_apply(paths: &Paths, dir: &Path) -> Result<String, String> {
    stage("Looking for merges", 0, 5, 3);
    let (mut info, latest) = git_look(dir)?;
    let source = info.available;
    let head = git(dir, &["rev-parse", "HEAD"])?;
    let target = if source { latest.clone() } else { head.clone() };
    let launcher = launcher_look(paths, dir, &target, &mut info);
    if !source && !launcher {
        return Err(if info.release_notes.is_empty() { "The game's source is up to date".into() } else { info.release_notes });
    }
    // A launcher-only update keeps the source's own way back (the commit before the last update).
    let before = match git_noted(dir) {
        Some(n) if !source && n.after == head => n.before,
        _ => head.clone(),
    };
    if source {
        stage("Taking the merges in", 5, if launcher { 8 } else { 100 }, 2);
        git(dir, &["merge", "--ff-only", "--quiet", &latest])?;
        write_note(dir, &before, &latest, false);
    }
    if launcher {
        let exe = package_exe(paths).ok_or("This launcher is not a package's")?;
        let built = rebuild::build(dir, &target, &paths.log_dir.join("launcher-build.log"));
        let done = built.and_then(|b| rebuild::install(&exe, &b, &short(rebuild::BUILT_FROM.unwrap_or_default())));
        if let Err(e) = done {
            return Err(if source { format!("Updated to {}, launcher not rebuilt: {e}", short(&latest)) } else { e });
        }
        write_note(dir, &before, &target, true);
        return Ok(if source { format!("Updated to {}, new launcher: restarting", short(&latest)) } else { "New launcher built: restarting".into() });
    }
    Ok(format!("Updated to {}: Play rebuilds the game", short(&latest)))
}

/// Puts the commit before the last update back, and the launcher it replaced when it rebuilt one.
fn git_rollback(paths: &Paths, dir: &Path) -> Result<String, String> {
    let head = git(dir, &["rev-parse", "HEAD"])?;
    let Some(n) = git_noted(dir) else { return Err("No earlier source to roll back to".into()) };
    if n.after != head {
        return Err("The checkout has moved since the last update: roll it back with git".into());
    }
    let exe = package_exe(paths).filter(|exe| n.launcher && crate::update::rollback_info(exe).0);
    if n.before != head {
        git(dir, &["reset", "--keep", "--quiet", &n.before])?;
    }
    if let Some(note) = rollback_note(dir) {
        let _ = fs::remove_file(note);
    }
    if let Some(exe) = exe {
        crate::update::rollback_at(&exe).map_err(|e| format!("Back to {}, but {e}", short(&n.before)))?;
        return Ok(format!("Back to {} and the old launcher: restarting", short(&n.before)));
    }
    Ok(format!("Back to {}: Play rebuilds the game", short(&n.before)))
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;
    use std::io::Write;
    use std::net::TcpListener;

    fn temp(name: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("ctr-merges-test-{}-{}", name, std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn head_commit_read_from_git_files() {
        const SHA: &str = "88cc1770123456789abcdef0123456789abcdef0";
        let src = temp("head");
        assert_eq!(head_commit(&src), None, "no .git: a package's copy");
        let git = src.join(".git");
        fs::create_dir_all(git.join("refs/heads")).unwrap();
        fs::write(git.join("HEAD"), "ref: refs/heads/master\n").unwrap();
        fs::write(git.join("packed-refs"), format!("# pack-refs with: peeled\n{SHA} refs/heads/master\n")).unwrap();
        assert_eq!(head_commit(&src).as_deref(), Some(SHA), "a packed ref");
        let loose = SHA.replace("88cc", "99dd");
        fs::write(git.join("refs/heads/master"), format!("{loose}\n")).unwrap();
        assert_eq!(head_commit(&src).as_deref(), Some(loose.as_str()), "a loose ref outranks the packed one");
        fs::write(git.join("HEAD"), format!("{}\n", SHA.to_uppercase())).unwrap();
        assert_eq!(head_commit(&src).as_deref(), Some(SHA), "detached");
        // A worktree: .git is a file naming its folder, whose commondir holds the refs.
        let wt = temp("head-worktree");
        let own = git.join("worktrees/wt");
        fs::create_dir_all(&own).unwrap();
        fs::write(own.join("HEAD"), "ref: refs/heads/master\n").unwrap();
        fs::write(own.join("commondir"), "../..\n").unwrap();
        fs::write(wt.join(".git"), format!("gitdir: {}\n", own.display())).unwrap();
        assert_eq!(head_commit(&wt).as_deref(), Some(loose.as_str()));
        fs::write(git.join("HEAD"), "ref: refs/heads/gone\n").unwrap();
        assert_eq!(head_commit(&src), None, "a branch with no commit yet");
        let _ = fs::remove_dir_all(&src);
        let _ = fs::remove_dir_all(&wt);
    }

    #[test]
    fn source_paths_are_the_packages() {
        let py = fs::read_to_string(Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tools/launcher/package_windows.py")).unwrap();
        let start = py.find("SOURCE_PATHS = [").unwrap();
        let end = start + py[start..].find(']').unwrap();
        let listed: Vec<&str> = py[start..end].split('"').skip(1).step_by(2).collect();
        assert_eq!(listed, SOURCE_PATHS);
    }

    #[test]
    fn notes_list_merged_pull_requests() {
        let m = |s: &str| s.to_string();
        let msgs = [
            m("Merge pull request #29 from BearddOddity/claude/ctr-precise-geometry\n\nNo vertex wobble, no texture warping (opt-in)"),
            m("No vertex wobble, no texture warping (opt-in)\n\nbody"),
            m("Merge pull request #28 from BearddOddity/claude/launcher-update-rollback\n\nLauncher: update and rollback"),
        ];
        assert_eq!(notes(&msgs), "#29 No vertex wobble, no texture warping (opt-in)\n#28 Launcher: update and rollback");
        assert_eq!(notes(&[m("Fix a thing\n\nwhy"), m("Merge branch 'master' into x")]), "Fix a thing");
        let many: Vec<String> = (0..15).map(|i| format!("Merge pull request #{i} from a/b\n\nT{i}")).collect();
        assert!(notes(&many).ends_with("#11 T11\nand 3 more"));
    }

    /// A small ctr-native source: what looks_like_source and Recipe::load want.
    pub(crate) fn write_source(dir: &Path, main: &str) {
        fs::create_dir_all(dir.join("tools/launcher")).unwrap();
        fs::create_dir_all(dir.join("game")).unwrap();
        fs::write(dir.join("CMakeLists.txt"), "project(CTR-Native C)\n").unwrap();
        fs::write(dir.join("main.c"), main).unwrap();
        fs::write(dir.join("game/a.c"), "int a;\n").unwrap();
        let recipe = fs::read_to_string(Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tools/launcher/build-recipe.json")).unwrap();
        fs::write(dir.join(RECIPE), recipe).unwrap();
    }

    /// GitHub's zip of a commit: one top folder, the repo's files (more than a package carries).
    fn github_zip(main: &str) -> Vec<u8> {
        let dir = temp(&format!("zipsrc-{}", main.len()));
        write_source(&dir, main);
        let mut buf = std::io::Cursor::new(Vec::new());
        {
            let mut z = zip::ZipWriter::new(&mut buf);
            let o = zip::write::FileOptions::default();
            for rel in files(&dir) {
                let rel = rel.to_string_lossy().replace('\\', "/");
                z.start_file(format!("BearddOddity-ctr-native-abc1234/{rel}"), o).unwrap();
                z.write_all(&fs::read(dir.join(&rel)).unwrap()).unwrap();
            }
            z.start_file("BearddOddity-ctr-native-abc1234/launcher/package.json", o).unwrap();
            z.write_all(b"{}").unwrap();
            z.finish().unwrap();
        }
        let _ = fs::remove_dir_all(&dir);
        buf.into_inner()
    }

    /// Serves GitHub's API for one repo on localhost: the newest commit, a compare and the zip.
    fn serve(latest: &'static str, compare: &'static str, zip: Vec<u8>, n: usize) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = listener.local_addr().unwrap().port();
        std::thread::spawn(move || {
            for stream in listener.incoming().take(n) {
                let mut s = stream.unwrap();
                let mut req = [0u8; 4096];
                let len = s.read(&mut req).unwrap_or(0);
                let head = String::from_utf8_lossy(&req[..len]).to_string();
                let path = head.split_whitespace().nth(1).unwrap_or("").to_string();
                let (ctype, body) = if path.ends_with("/commits/master") {
                    ("application/json", format!(r#"{{"sha":"{latest}","commit":{{"message":"Merge pull request #30 from a/b\n\nNewest"}}}}"#).into_bytes())
                } else if path.contains("/compare/") {
                    ("application/json", compare.as_bytes().to_vec())
                } else if path.contains("/zipball/") {
                    ("application/zip", zip.clone())
                } else {
                    let _ = s.write_all(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    continue;
                };
                let _ = write!(s, "HTTP/1.1 200 OK\r\nContent-Type: {ctype}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.len());
                let _ = s.write_all(&body);
            }
        });
        format!("http://127.0.0.1:{port}")
    }

    const NEW: &str = "abc1234def567890abc1234def567890abc12345";
    const AHEAD: &str = r#"{"status":"ahead","commits":[
        {"sha":"1","commit":{"message":"Merge pull request #29 from a/b\n\nOlder"}},
        {"sha":"2","commit":{"message":"Merge pull request #30 from a/b\n\nNewest"}}]}"#;

    #[test]
    fn a_packages_source_updates_then_rolls_back() {
        let root = temp("copy");
        let src = root.join("source");
        write_source(&src, "int main(void) { return 0; }\n");
        fs::write(src.join("BUILD_ID"), "0123456789ab\n").unwrap();
        let old_time = std::time::SystemTime::UNIX_EPOCH + std::time::Duration::from_secs(1_000_000_000);
        set_time(&src.join("game/a.c"), old_time);
        set_time(&src.join("main.c"), old_time);
        let api = serve(NEW, AHEAD, github_zip("int main(void) { return 1; }\n"), 5);

        let info = copy_check(&src, &api).unwrap();
        assert!(info.available);
        assert!(!info.restart);
        assert_eq!((info.current_version.as_str(), info.latest_version.as_str()), ("0123456789ab", "abc1234def56"));
        assert_eq!(info.release_notes, "#30 Newest\n#29 Older");

        copy_apply(&src, &api).unwrap();
        assert_eq!(build_id(&src), "abc1234def56");
        assert!(fs::read_to_string(src.join("main.c")).unwrap().contains("return 1"));
        assert!(!src.join("launcher").exists(), "only what a package carries");
        // the unchanged file keeps its time, the changed one is new
        assert_eq!(fs::metadata(src.join("game/a.c")).unwrap().modified().unwrap(), old_time);
        assert!(fs::metadata(src.join("main.c")).unwrap().modified().unwrap() > old_time);
        assert!(!sibling(&src, "new").exists());
        assert_eq!(copy_backup(&src), (true, "0123456789ab".to_string()));

        let before = std::time::SystemTime::now();
        copy_rollback(&src).unwrap();
        assert_eq!(build_id(&src), "0123456789ab");
        assert!(fs::read_to_string(src.join("main.c")).unwrap().contains("return 0"));
        assert!(fs::metadata(src.join("main.c")).unwrap().modified().unwrap() >= before - std::time::Duration::from_secs(2));
        assert_eq!(fs::metadata(src.join("game/a.c")).unwrap().modified().unwrap(), old_time);
        assert_eq!(copy_backup(&src), (false, String::new()));
        assert!(copy_rollback(&src).is_err());
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn a_source_from_a_branch_or_up_to_date_is_left_alone() {
        let root = temp("branch");
        let src = root.join("source");
        write_source(&src, "x");
        fs::write(src.join("BUILD_ID"), "0123456789ab-dirty\n").unwrap();
        let api = serve(NEW, r#"{"status":"diverged","commits":[{"sha":"1","commit":{"message":"Merge pull request #30 from a/b\n\nNewest"}}]}"#, Vec::new(), 2);
        let info = copy_check(&src, &api).unwrap();
        assert!(!info.available);
        assert!(info.release_notes.contains("#30 Newest"), "{}", info.release_notes);

        fs::write(src.join("BUILD_ID"), format!("{}\n", short(NEW))).unwrap();
        let api = serve(NEW, AHEAD, Vec::new(), 1);
        let info = copy_check(&src, &api).unwrap();
        assert!(!info.available);
        assert!(copy_apply(&src, "http://127.0.0.1:1").is_err());
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn a_download_this_launcher_cant_build_changes_nothing() {
        let root = temp("bad");
        let src = root.join("source");
        write_source(&src, "int main(void) { return 0; }\n");
        fs::write(src.join("BUILD_ID"), "0123456789ab\n").unwrap();
        let mut buf = std::io::Cursor::new(Vec::new());
        {
            let mut z = zip::ZipWriter::new(&mut buf);
            z.start_file("top/main.c", zip::write::FileOptions::default()).unwrap();
            z.write_all(b"new").unwrap();
            z.finish().unwrap();
        }
        let api = serve(NEW, AHEAD, buf.into_inner(), 3);
        assert!(copy_apply(&src, &api).is_err());
        assert!(fs::read_to_string(src.join("main.c")).unwrap().contains("return 0"));
        assert!(!sibling(&src, "new").exists() && !sibling(&src, "backup").exists());
        let _ = fs::remove_dir_all(&root);
    }

    fn sh(dir: &Path, args: &[&str]) -> String {
        let out = Command::new("git")
            .arg("-C")
            .arg(dir)
            .args(["-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false"])
            .args(args)
            .output()
            .unwrap();
        assert!(out.status.success(), "git {:?}: {}", args, String::from_utf8_lossy(&out.stderr));
        String::from_utf8_lossy(&out.stdout).trim().to_string()
    }

    #[test]
    fn the_remote_is_found_by_the_new_name_and_the_old_one() {
        if Command::new("git").arg("--version").output().is_err() {
            eprintln!("no git: skipped");
            return;
        }
        let root = temp("remote-names");
        let src = root.join("source");
        fs::create_dir_all(&src).unwrap();
        sh(&src, &["init", "-q"]);
        sh(&src, &["remote", "add", "origin", "https://github.com/someone/elsewhere.git"]);
        sh(&src, &["remote", "add", "beard", "https://github.com/BearddOddity/A-Crash-Team-Racing-Decomp.git"]);
        assert_eq!(remote(&src).unwrap(), "beard");
        sh(&src, &["remote", "remove", "beard"]);
        sh(&src, &["remote", "add", "old", "git@github.com:BearddOddity/ctr-native.git"]);
        assert_eq!(remote(&src).unwrap(), "old");
        sh(&src, &["remote", "remove", "old"]);
        assert_eq!(remote(&src).unwrap(), "origin");
    }

    #[test]
    fn a_git_checkout_fast_forwards_then_rolls_back() {
        if Command::new("git").arg("--version").output().is_err() {
            eprintln!("no git: skipped");
            return;
        }
        let root = temp("git");
        // GitHub's repo, as a folder whose path ends the way the real one's address does
        let hub = root.join("BearddOddity/ctr-native");
        fs::create_dir_all(&hub).unwrap();
        sh(&hub, &["init", "-q", "-b", BRANCH]);
        write_source(&hub, "v1");
        sh(&hub, &["add", "-A"]);
        sh(&hub, &["commit", "-q", "-m", "first"]);
        let src = root.join("source");
        sh(&root, &["clone", "-q", "-o", "fork", hub.to_str().unwrap(), src.to_str().unwrap()]);
        sh(&src, &["remote", "add", "upstream", root.join("elsewhere").to_str().unwrap()]);
        // a developer's checkout (Mode::Dev): the launcher running is no package's, so only the source moves
        let paths = Paths::find(&src);
        assert_eq!(paths.mode, Mode::Dev);

        let info = git_check(&paths, &src).unwrap();
        assert!(!info.available && !info.can_rollback);

        fs::write(hub.join("main.c"), "v2").unwrap();
        sh(&hub, &["commit", "-q", "-am", "Merge pull request #31 from a/b\n\nTwo"]);
        let info = git_check(&paths, &src).unwrap();
        assert!(info.available, "{}", info.release_notes);
        assert_eq!(info.release_notes, "#31 Two");
        let first = sh(&src, &["rev-parse", "HEAD"]);
        assert_eq!(info.current_version, short(&first));

        git_apply(&paths, &src).unwrap();
        assert_eq!(fs::read_to_string(src.join("main.c")).unwrap(), "v2");
        let info = git_check(&paths, &src).unwrap();
        assert!(!info.available);
        assert_eq!((info.can_rollback, info.rollback_version.clone()), (true, short(&first)));

        git_rollback(&paths, &src).unwrap();
        assert_eq!(fs::read_to_string(src.join("main.c")).unwrap(), "v1");
        assert!(!git_check(&paths, &src).unwrap().can_rollback);

        // on another branch, or with a commit of its own: left as it is
        sh(&src, &["checkout", "-q", "-b", "mine"]);
        let info = git_check(&paths, &src).unwrap();
        assert!(!info.available && info.release_notes.contains("branch mine"), "{}", info.release_notes);
        assert!(git_apply(&paths, &src).is_err());
        sh(&src, &["checkout", "-q", BRANCH]);
        fs::write(src.join("game/a.c"), "mine").unwrap();
        sh(&src, &["commit", "-q", "-am", "mine"]);
        let info = git_check(&paths, &src).unwrap();
        assert!(!info.available && info.release_notes.contains("commits master doesn't"), "{}", info.release_notes);
        let _ = fs::remove_dir_all(&root);
    }
}

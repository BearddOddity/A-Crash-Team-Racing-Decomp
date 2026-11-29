//! Update and rollback for CTR Launcher, from one of two places (launcher.ini `[update] source`):
//!
//!   merges     (the default, saved there on first start) merges.rs: the pull requests merged into master
//!              come into the game's source, and the next Play rebuilds the game with them.
//!   releases   (for later) this file: a published release replaces the launcher itself.
//!
//! In merges mode the launcher changes too, built on this PC from the merged source (rebuild.rs).
//!
//! Releases: asks GitHub for the fork's latest release (BearddOddity/ctr-native), and when its tag is
//! newer than this launcher's version (Cargo.toml / tauri.conf.json), downloads the release's
//! CTR-Launcher*.zip (what `package_windows.py --zip` writes), takes `CTR Launcher.exe` out of it
//! and puts it in place of this one. The launcher it replaced is kept beside it as
//! `CTR Launcher.exe.backup` (with its version in `.backup.version`).
//!
//! Rollback: puts that backup back in place. Only the launcher itself changes; the game, its
//! source, settings and memory cards are left alone.
//!
//! A release is offered only when it is not a draft or a pre-release, its tag is a newer version
//! (`v1.0.1` after 1.0.0), and it has a .zip holding `CTR Launcher.exe`.
//!
//! Everything here blocks (reqwest's blocking client, file copies), so the commands in main.rs run
//! these functions on tauri's blocking pool. Calling the blocking client straight from an async
//! command panics: it starts its own runtime inside tauri's.
//!
//! `CTR_LAUNCHER_UPDATE_URL` replaces the GitHub address of the release (for testing a release
//! before it is published, or a local server).

use serde::{Deserialize, Serialize};
use std::cmp::Ordering;
use std::path::{Path, PathBuf};
use std::sync::OnceLock;

use crate::ini::Ini;
use crate::merges;
use crate::paths::Paths;

pub const REPO_OWNER: &str = "BearddOddity";
pub const REPO_NAME: &str = "ctr-native";
pub const CURRENT_VERSION: &str = env!("CARGO_PKG_VERSION");

#[derive(Debug, Serialize, Deserialize, Clone, PartialEq)]
pub struct UpdateInfo {
    pub available: bool,
    pub current_version: String,
    pub latest_version: String,
    pub release_notes: String,
    pub download_url: String,
    /// Whether a rollback is available (previous version backed up)
    pub can_rollback: bool,
    /// The version that would be restored on rollback
    pub rollback_version: String,
    /// Where the update comes from: "merges" (the game's source) or "releases" (the launcher).
    pub source: String,
    /// Whether the launcher starts again after an install (a new launcher: a release, or merges that changed
    /// launcher\ and are built on this PC).
    pub restart: bool,
    /// Whether it starts again after a rollback (the launcher an update replaced comes back).
    #[serde(default)]
    pub rollback_restart: bool,
    /// Merges: the commit a new launcher is built from on this PC (empty: the launcher stays as it is).
    #[serde(default)]
    pub launcher_version: String,
}

/// launcher.ini's `[update] source`.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Source {
    Merges,
    Releases,
}

/// The update source launcher.ini names; with none, merges, written there so the default is saved.
pub fn source(launcher_ini: &Path) -> Source {
    let mut ini = Ini::load(launcher_ini);
    match ini.get("update", "source") {
        Some(v) if v.trim().eq_ignore_ascii_case("releases") => Source::Releases,
        Some(_) => Source::Merges,
        None => {
            ini.set("update", "source", "merges");
            let _ = ini.save(launcher_ini);
            Source::Merges
        }
    }
}

/// What the update menu shows, from launcher.ini's source.
pub fn check(paths: &Paths) -> Result<UpdateInfo, String> {
    match source(&paths.launcher_ini) {
        Source::Merges => merges::check(paths),
        Source::Releases => check_for_update(),
    }
}

/// Installs the update; returns what to tell the player.
pub fn apply(paths: &Paths) -> Result<String, String> {
    match source(&paths.launcher_ini) {
        Source::Merges => merges::apply(paths),
        Source::Releases => apply_update().map(|_| "Update installed. Restarting...".to_string()),
    }
}

pub fn rollback(paths: &Paths) -> Result<String, String> {
    match source(&paths.launcher_ini) {
        Source::Merges => merges::rollback(paths),
        Source::Releases => rollback_update().map(|_| "Rolled back. Restarting...".to_string()),
    }
}

#[derive(Deserialize)]
struct GitHubRelease {
    tag_name: String,
    #[serde(default)]
    body: Option<String>,
    #[serde(default)]
    assets: Vec<GitHubAsset>,
    #[serde(default)]
    prerelease: bool,
    #[serde(default)]
    draft: bool,
}

#[derive(Deserialize)]
struct GitHubAsset {
    name: String,
    browser_download_url: String,
}

/// Where the running launcher was started from, taken at start-up: after an update renames the
/// running file aside, `current_exe` could name the moved file instead of the launcher's place.
static EXE_PATH: OnceLock<PathBuf> = OnceLock::new();

/// Call first thing at start-up: remembers where the launcher lives and removes the launcher an
/// earlier update or rollback moved aside.
pub fn init() {
    if let Ok(exe) = std::env::current_exe() {
        let _ = std::fs::remove_file(old_path(&exe));
        let _ = EXE_PATH.set(exe);
    }
}

pub fn exe_path() -> Result<PathBuf, String> {
    match EXE_PATH.get() {
        Some(p) => Ok(p.clone()),
        None => std::env::current_exe().map_err(|e| format!("Failed to get current exe path: {}", e)),
    }
}

fn release_url() -> String {
    std::env::var("CTR_LAUNCHER_UPDATE_URL")
        .ok()
        .filter(|s| !s.trim().is_empty())
        .unwrap_or_else(|| format!("https://api.github.com/repos/{}/{}/releases/latest", REPO_OWNER, REPO_NAME))
}

pub(crate) fn client() -> Result<reqwest::blocking::Client, String> {
    reqwest::blocking::Client::builder()
        .user_agent("CTR-Launcher")
        .timeout(std::time::Duration::from_secs(300))
        .build()
        .map_err(|e| format!("Failed to create HTTP client: {}", e))
}

fn fetch_release(url: &str) -> Result<GitHubRelease, String> {
    let response = client()?
        .get(url)
        .header("Accept", "application/vnd.github+json")
        .send()
        .map_err(|e| format!("Could not reach GitHub: {}", e))?;

    if response.status() == reqwest::StatusCode::NOT_FOUND {
        return Err("No release has been published yet".into());
    }
    if !response.status().is_success() {
        return Err(format!("GitHub answered {}", response.status()));
    }
    response.json().map_err(|e| format!("Failed to read the release: {}", e))
}

/// Semantic-version order: "1.0.1" > "1.0.0" > "1.0.0-beta.2" > "1.0.0-beta.1"; a leading v is
/// ignored, and so is build metadata after "+".
fn compare_versions(a: &str, b: &str) -> Ordering {
    fn split(v: &str) -> (Vec<u64>, Option<String>) {
        let v = v.trim().trim_start_matches(['v', 'V']);
        let v = v.split('+').next().unwrap_or("");
        let (core, pre) = match v.split_once('-') {
            Some((c, p)) => (c, Some(p.to_string())),
            None => (v, None),
        };
        (core.split('.').map(|s| s.parse().unwrap_or(0)).collect(), pre)
    }
    let (ac, ap) = split(a);
    let (bc, bp) = split(b);
    for i in 0..ac.len().max(bc.len()) {
        let o = ac.get(i).unwrap_or(&0).cmp(bc.get(i).unwrap_or(&0));
        if o != Ordering::Equal {
            return o;
        }
    }
    match (ap, bp) {
        (None, None) => Ordering::Equal,
        (None, Some(_)) => Ordering::Greater,
        (Some(_), None) => Ordering::Less,
        (Some(a), Some(b)) => {
            let (ai, bi): (Vec<&str>, Vec<&str>) = (a.split('.').collect(), b.split('.').collect());
            for i in 0..ai.len().max(bi.len()) {
                let o = match (ai.get(i), bi.get(i)) {
                    (None, None) => Ordering::Equal,
                    (None, Some(_)) => Ordering::Less,
                    (Some(_), None) => Ordering::Greater,
                    (Some(x), Some(y)) => match (x.parse::<u64>(), y.parse::<u64>()) {
                        (Ok(x), Ok(y)) => x.cmp(&y),
                        (Ok(_), Err(_)) => Ordering::Less,
                        (Err(_), Ok(_)) => Ordering::Greater,
                        (Err(_), Err(_)) => x.cmp(y),
                    },
                };
                if o != Ordering::Equal {
                    return o;
                }
            }
            Ordering::Equal
        }
    }
}

pub(crate) fn backup_path(exe: &Path) -> PathBuf {
    exe.with_file_name(format!("{}.backup", file_name(exe)))
}

pub(crate) fn backup_version_path(exe: &Path) -> PathBuf {
    exe.with_file_name(format!("{}.backup.version", file_name(exe)))
}

fn old_path(exe: &Path) -> PathBuf {
    exe.with_file_name(format!("{}.old", file_name(exe)))
}

fn file_name(exe: &Path) -> String {
    exe.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_else(|| "CTR Launcher.exe".into())
}

pub(crate) fn rollback_info(exe: &Path) -> (bool, String) {
    if !backup_path(exe).is_file() {
        return (false, String::new());
    }
    let version = std::fs::read_to_string(backup_version_path(exe))
        .map(|s| s.trim().to_string())
        .ok()
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "the previous version".to_string());
    (true, version)
}

/// Puts `new_exe` where the running launcher is. Windows will not let a running exe be written
/// over, but it does let it be renamed: the running one moves aside (removed at the next start, see
/// `init`) and the new one is copied in. On failure the running one is put back.
pub(crate) fn swap_exe(exe: &Path, new_exe: &Path) -> Result<(), String> {
    let old = old_path(exe);
    let _ = std::fs::remove_file(&old);
    std::fs::rename(exe, &old).map_err(|e| format!("Failed to move the running launcher aside: {}", e))?;
    if let Err(e) = std::fs::copy(new_exe, exe) {
        let _ = std::fs::remove_file(exe);
        let _ = std::fs::rename(&old, exe);
        return Err(format!("Failed to replace the launcher: {}", e));
    }
    Ok(())
}

/// What the update menu shows. Rollback is reported even when the release check fails (offline,
/// nothing published), so a launcher that was updated can always be rolled back.
pub fn check_for_update() -> Result<UpdateInfo, String> {
    check_at(&exe_path()?, &release_url(), CURRENT_VERSION)
}

fn check_at(exe: &Path, url: &str, current: &str) -> Result<UpdateInfo, String> {
    let (can_rollback, rollback_version) = rollback_info(exe);
    let mut info = UpdateInfo {
        available: false,
        current_version: current.to_string(),
        latest_version: current.to_string(),
        release_notes: String::new(),
        download_url: String::new(),
        can_rollback,
        rollback_version,
        source: "releases".into(),
        restart: true,
        rollback_restart: true,
        launcher_version: String::new(),
    };
    let release = match fetch_release(url) {
        Ok(r) => r,
        Err(e) if info.can_rollback => {
            info.release_notes = e;
            return Ok(info);
        }
        Err(e) => return Err(e),
    };
    if release.prerelease || release.draft {
        return Ok(info);
    }
    let asset = release
        .assets
        .iter()
        .find(|a| a.name.ends_with(".zip") && a.name.contains("CTR-Launcher"))
        .or_else(|| release.assets.iter().find(|a| a.name.ends_with(".zip")));
    info.latest_version = release.tag_name.trim_start_matches(['v', 'V']).to_string();
    info.release_notes = release.body.unwrap_or_default();
    info.download_url = asset.map(|a| a.browser_download_url.clone()).unwrap_or_default();
    // A newer release with nothing to download is not one we can offer.
    info.available = compare_versions(&info.latest_version, current) == Ordering::Greater && !info.download_url.is_empty();
    Ok(info)
}

pub fn apply_update() -> Result<(), String> {
    apply_at(&exe_path()?, &release_url(), CURRENT_VERSION)
}

fn apply_at(exe: &Path, url: &str, current: &str) -> Result<(), String> {
    let info = check_at(exe, url, current)?;
    if !info.available {
        return Err("No update available".into());
    }
    let stamp = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
    let temp_dir = std::env::temp_dir().join(format!("ctr-launcher-update-{}-{}", std::process::id(), stamp));
    let _ = std::fs::remove_dir_all(&temp_dir);
    std::fs::create_dir_all(&temp_dir).map_err(|e| format!("Failed to create temp dir: {}", e))?;
    let result = download_and_swap(&info, exe, &temp_dir);
    let _ = std::fs::remove_dir_all(&temp_dir);
    result
}

fn download_and_swap(info: &UpdateInfo, exe: &Path, temp_dir: &Path) -> Result<(), String> {
    let zip_path = temp_dir.join("update.zip");
    let mut response = client()?
        .get(&info.download_url)
        .send()
        .map_err(|e| format!("Failed to start the download: {}", e))?;
    if !response.status().is_success() {
        return Err(format!("Download failed: {}", response.status()));
    }
    {
        let mut file = std::fs::File::create(&zip_path).map_err(|e| format!("Failed to create zip file: {}", e))?;
        std::io::copy(&mut response, &mut file).map_err(|e| format!("Failed to save the download: {}", e))?;
    }

    // Only the launcher comes out of the zip: the package's game source and compiler stay as they are.
    let zip_file = std::fs::File::open(&zip_path).map_err(|e| format!("Failed to open zip file: {}", e))?;
    let mut archive = zip::ZipArchive::new(zip_file).map_err(|e| format!("The download is not a zip: {}", e))?;
    let index = (0..archive.len())
        .find(|&i| {
            archive
                .by_index(i)
                .ok()
                .and_then(|f| f.enclosed_name().and_then(|p| p.file_name().map(|n| n == "CTR Launcher.exe")))
                .unwrap_or(false)
        })
        .ok_or("The update has no CTR Launcher.exe in it")?;
    let new_exe = temp_dir.join("CTR Launcher.exe");
    {
        let mut entry = archive.by_index(index).map_err(|e| format!("Failed to read the zip: {}", e))?;
        let mut out = std::fs::File::create(&new_exe).map_err(|e| format!("Failed to unpack the launcher: {}", e))?;
        std::io::copy(&mut entry, &mut out).map_err(|e| format!("Failed to unpack the launcher: {}", e))?;
    }

    std::fs::copy(exe, backup_path(exe)).map_err(|e| format!("Failed to back up the current launcher: {}", e))?;
    let _ = std::fs::write(backup_version_path(exe), &info.current_version);
    swap_exe(exe, &new_exe)
}

pub fn rollback_update() -> Result<(), String> {
    rollback_at(&exe_path()?)
}

pub(crate) fn rollback_at(exe: &Path) -> Result<(), String> {
    let backup = backup_path(exe);
    if !backup.is_file() {
        return Err("No earlier launcher to roll back to".into());
    }
    swap_exe(exe, &backup)?;
    // The backup is used up: a second rollback would only restore the same file again.
    let _ = std::fs::remove_file(&backup);
    let _ = std::fs::remove_file(backup_version_path(exe));
    Ok(())
}

/// Starts the launcher now at `exe` (the new one after an update or rollback). The caller exits.
pub fn relaunch() -> Result<(), String> {
    let exe = exe_path()?;
    let dir = exe.parent().map(Path::to_path_buf).unwrap_or_else(|| PathBuf::from("."));
    std::process::Command::new(&exe)
        .current_dir(dir)
        .spawn()
        .map(|_| ())
        .map_err(|e| format!("Failed to start the launcher again: {}", e))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    #[test]
    fn test_version_comparison() {
        let gt = |a, b| compare_versions(a, b) == Ordering::Greater;
        assert!(gt("1.0.1", "1.0.0"));
        assert!(gt("1.1.0", "1.0.9"));
        assert!(gt("2.0.0", "1.9.9"));
        assert!(!gt("1.0.0", "1.0.0"));
        assert!(!gt("1.0.0", "1.0.1"));
        assert!(gt("v1.0.0", "0.9.9"));
        assert!(gt("1.0.0", "1.0.0-beta.7"));
        assert!(gt("1.0.0-beta.10", "1.0.0-beta.9"));
        assert!(!gt("1.0.0-beta.1", "1.0.0"));
        assert_eq!(compare_versions("v1.0", "1.0.0+abc"), Ordering::Equal);
    }

    fn temp(name: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("ctr-update-test-{}-{}", name, std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        dir
    }

    /// A zip like the package's: a folder holding the launcher and something else.
    fn package_zip(exe_bytes: &[u8]) -> Vec<u8> {
        let mut buf = std::io::Cursor::new(Vec::new());
        {
            let mut z = zip::ZipWriter::new(&mut buf);
            let o = zip::write::FileOptions::default();
            z.start_file("CTR-Launcher/README.txt", o).unwrap();
            z.write_all(b"readme").unwrap();
            z.start_file("CTR-Launcher/CTR Launcher.exe", o).unwrap();
            z.write_all(exe_bytes).unwrap();
            z.finish().unwrap();
        }
        buf.into_inner()
    }

    /// Serves /release (the JSON) and /CTR-Launcher.zip on localhost, as GitHub would, for `n` requests.
    fn serve(release: impl Fn(u16) -> String + Send + 'static, zip: Vec<u8>, n: usize) -> u16 {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = listener.local_addr().unwrap().port();
        std::thread::spawn(move || {
            for stream in listener.incoming().take(n) {
                let mut s = stream.unwrap();
                let mut req = [0u8; 4096];
                let len = s.read(&mut req).unwrap_or(0);
                let head = String::from_utf8_lossy(&req[..len]).to_string();
                let (ctype, body) = if head.starts_with("GET /CTR-Launcher.zip") {
                    ("application/zip", zip.clone())
                } else if head.starts_with("GET /release") {
                    ("application/json", release(port).into_bytes())
                } else {
                    let _ = s.write_all(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    continue;
                };
                let _ = write!(s, "HTTP/1.1 200 OK\r\nContent-Type: {}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", ctype, body.len());
                let _ = s.write_all(&body);
            }
        });
        port
    }

    fn release_json(tag: &str) -> impl Fn(u16) -> String {
        let tag = tag.to_string();
        move |port| {
            format!(
                r#"{{"tag_name":"{tag}","name":"x","body":"notes","prerelease":false,"draft":false,
                   "assets":[{{"name":"CTR-Launcher.zip","browser_download_url":"http://127.0.0.1:{port}/CTR-Launcher.zip","size":1}}]}}"#
            )
        }
    }

    #[test]
    fn update_then_rollback_round_trip() {
        let dir = temp("round");
        let exe = dir.join("CTR Launcher.exe");
        std::fs::write(&exe, b"launcher 1.0.0").unwrap();
        // check, then apply (check + download)
        let port = serve(release_json("v1.0.1"), package_zip(b"launcher 1.0.1"), 3);
        let url = format!("http://127.0.0.1:{port}/release");

        let info = check_at(&exe, &url, "1.0.0").unwrap();
        assert!(info.available);
        assert_eq!(info.latest_version, "1.0.1");
        assert!(!info.can_rollback);

        apply_at(&exe, &url, "1.0.0").unwrap();
        assert_eq!(std::fs::read(&exe).unwrap(), b"launcher 1.0.1");
        assert_eq!(std::fs::read(backup_path(&exe)).unwrap(), b"launcher 1.0.0");
        assert_eq!(rollback_info(&exe), (true, "1.0.0".to_string()));
        assert_eq!(std::fs::read(old_path(&exe)).unwrap(), b"launcher 1.0.0");

        rollback_at(&exe).unwrap();
        assert_eq!(std::fs::read(&exe).unwrap(), b"launcher 1.0.0");
        assert!(!backup_path(&exe).exists());
        assert_eq!(rollback_info(&exe), (false, String::new()));
        assert!(rollback_at(&exe).is_err());
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn nothing_offered_for_the_same_version_or_a_prerelease() {
        let dir = temp("same");
        let exe = dir.join("CTR Launcher.exe");
        std::fs::write(&exe, b"x").unwrap();
        let port = serve(release_json("v1.0.0"), Vec::new(), 1);
        let info = check_at(&exe, &format!("http://127.0.0.1:{port}/release"), "1.0.0").unwrap();
        assert!(!info.available);
        assert!(apply_at(&exe, "http://127.0.0.1:1/none", "1.0.0").is_err());
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn rollback_still_offered_when_github_cannot_be_reached() {
        let dir = temp("offline");
        let exe = dir.join("CTR Launcher.exe");
        std::fs::write(&exe, b"new").unwrap();
        std::fs::write(backup_path(&exe), b"old").unwrap();
        std::fs::write(backup_version_path(&exe), "1.0.0").unwrap();
        let info = check_at(&exe, "http://127.0.0.1:1/release", "1.0.1").unwrap();
        assert!(!info.available);
        assert!(info.can_rollback);
        assert_eq!(info.rollback_version, "1.0.0");
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn a_zip_without_the_launcher_changes_nothing() {
        let dir = temp("nolauncher");
        let exe = dir.join("CTR Launcher.exe");
        std::fs::write(&exe, b"launcher 1.0.0").unwrap();
        let mut buf = std::io::Cursor::new(Vec::new());
        {
            let mut z = zip::ZipWriter::new(&mut buf);
            z.start_file("other.txt", zip::write::FileOptions::default()).unwrap();
            z.write_all(b"x").unwrap();
            z.finish().unwrap();
        }
        let port = serve(release_json("v2.0.0"), buf.into_inner(), 2);
        let err = apply_at(&exe, &format!("http://127.0.0.1:{port}/release"), "1.0.0").unwrap_err();
        assert!(err.contains("no CTR Launcher.exe"), "{err}");
        assert_eq!(std::fs::read(&exe).unwrap(), b"launcher 1.0.0");
        assert!(!backup_path(&exe).exists());
        let _ = std::fs::remove_dir_all(&dir);
    }
}

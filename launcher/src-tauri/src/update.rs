//! Update checking and installation for CTR Launcher.
//! Checks GitHub for latest release on the default branch.

use serde::{Deserialize, Serialize};
use std::path::PathBuf;
use tauri::{AppHandle, State};

use crate::{App};

const REPO_OWNER: &str = "BearddOddity";
const REPO_NAME: &str = "ctr-native";
const CURRENT_VERSION: &str = env!("CARGO_PKG_VERSION");

#[derive(Debug, Serialize, Deserialize, Clone)]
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
}

#[derive(Deserialize)]
struct GitHubRelease {
    tag_name: String,
    name: String,
    body: String,
    assets: Vec<GitHubAsset>,
    prerelease: bool,
    draft: bool,
}

#[derive(Deserialize)]
struct GitHubAsset {
    name: String,
    browser_download_url: String,
    size: u64,
}

async fn fetch_latest_release() -> Result<GitHubRelease, String> {
    let url = format!(
        "https://api.github.com/repos/{}/{}/releases/latest",
        REPO_OWNER, REPO_NAME
    );

    let client = reqwest::blocking::Client::builder()
        .user_agent("CTR-Launcher")
        .build()
        .map_err(|e| format!("Failed to create HTTP client: {}", e))?;

    let response = client
        .get(&url)
        .send()
        .map_err(|e| format!("Failed to fetch release info: {}", e))?;

    if !response.status().is_success() {
        return Err(format!("GitHub API error: {}", response.status()));
    }

    let release: GitHubRelease = response
        .json()
        .map_err(|e| format!("Failed to parse release JSON: {}", e))?;

    Ok(release)
}

fn version_gt(a: &str, b: &str) -> bool {
    let parse_ver = |v: &str| {
        v.trim_start_matches('v')
            .split('.')
            .map(|s| s.parse::<u32>().unwrap_or(0))
            .collect::<Vec<_>>()
    };
    let a_parts = parse_ver(a);
    let b_parts = parse_ver(b);
    let max_len = a_parts.len().max(b_parts.len());
    for i in 0..max_len {
        let a = a_parts.get(i).copied().unwrap_or(0);
        let b = b_parts.get(i).copied().unwrap_or(0);
        if a > b {
            return true;
        }
        if a < b {
            return false;
        }
    }
    false
}

fn backup_path(exe_dir: &std::path::Path) -> PathBuf {
    exe_dir.join("CTR Launcher.exe.backup")
}

fn has_backup(exe_dir: &std::path::Path) -> bool {
    backup_path(exe_dir).exists()
}

fn read_backup_version(exe_dir: &std::path::Path) -> String {
    // Try to extract version from backup file properties or use a sidecar file
    let version_file = exe_dir.join("CTR Launcher.exe.backup.version");
    if version_file.exists() {
        std::fs::read_to_string(version_file).unwrap_or_else(|_| "previous".to_string())
    } else {
        "previous version".to_string()
    }
}

fn write_backup_version(exe_dir: &std::path::Path, version: &str) {
    let version_file = exe_dir.join("CTR Launcher.exe.backup.version");
    let _ = std::fs::write(version_file, version);
}

pub async fn check_for_update() -> Result<UpdateInfo, String> {
    let release = fetch_latest_release().await?;

    if release.prerelease || release.draft {
        return Ok(UpdateInfo {
            available: false,
            current_version: CURRENT_VERSION.to_string(),
            latest_version: CURRENT_VERSION.to_string(),
            release_notes: String::new(),
            download_url: String::new(),
            can_rollback: false,
            rollback_version: String::new(),
        });
    }

    let latest_version = release.tag_name.trim_start_matches('v').to_string();
    let current_version = CURRENT_VERSION.to_string();

    let available = version_gt(&latest_version, &current_version);

    let asset = release
        .assets
        .iter()
        .find(|a| a.name.ends_with(".zip") && a.name.contains("CTR-Launcher"))
        .or_else(|| release.assets.iter().find(|a| a.name.ends_with(".zip")));

    let download_url = asset.map(|a| a.browser_download_url.clone()).unwrap_or_default();

    let exe_path = std::env::current_exe()
        .map_err(|e| format!("Failed to get current exe path: {}", e))?;
    let exe_dir = exe_path.parent().ok_or("Failed to get exe directory")?;
    let can_rollback = has_backup(exe_dir);
    let rollback_version = if can_rollback { read_backup_version(exe_dir) } else { String::new() };

    Ok(UpdateInfo {
        available,
        current_version,
        latest_version,
        release_notes: release.body,
        download_url,
        can_rollback,
        rollback_version,
    })
}

pub async fn apply_update(_handle: AppHandle, app: &State<'_, App>) -> Result<(), String> {
    let update_info = check_for_update().await?;

    if !update_info.available {
        return Err("No update available".into());
    }

    if update_info.download_url.is_empty() {
        return Err("No download asset found for the latest release".into());
    }

    let exe_path = std::env::current_exe()
        .map_err(|e| format!("Failed to get current exe path: {}", e))?;

    let exe_dir = exe_path
        .parent()
        .ok_or("Failed to get exe directory")?
        .to_path_buf();

    let temp_dir = std::env::temp_dir().join(format!("ctr-launcher-update-{}", std::process::id()));
    std::fs::create_dir_all(&temp_dir).map_err(|e| format!("Failed to create temp dir: {}", e))?;

    let zip_path = temp_dir.join("update.zip");

    let client = reqwest::blocking::Client::builder()
        .user_agent("CTR-Launcher")
        .build()
        .map_err(|e| format!("Failed to create HTTP client: {}", e))?;

    let mut response = client
        .get(&update_info.download_url)
        .send()
        .map_err(|e| format!("Failed to start download: {}", e))?;

    if !response.status().is_success() {
        return Err(format!("Download failed: {}", response.status()));
    }

    let mut file = std::fs::File::create(&zip_path)
        .map_err(|e| format!("Failed to create zip file: {}", e))?;

    std::io::copy(&mut response, &mut file)
        .map_err(|e| format!("Failed to write zip file: {}", e))?;

    let extract_dir = temp_dir.join("extracted");
    std::fs::create_dir_all(&extract_dir).map_err(|e| format!("Failed to create extract dir: {}", e))?;

    let zip_file = std::fs::File::open(&zip_path)
        .map_err(|e| format!("Failed to open zip file: {}", e))?;

    let mut archive = zip::ZipArchive::new(zip_file)
        .map_err(|e| format!("Failed to read zip archive: {}", e))?;

    archive
        .extract(&extract_dir)
        .map_err(|e| format!("Failed to extract zip: {}", e))?;

    let new_exe = find_launcher_exe(&extract_dir)
        .ok_or("Could not find launcher executable in update package")?;

    let backup_exe = backup_path(&exe_dir);
    std::fs::copy(&exe_path, &backup_exe)
        .map_err(|e| format!("Failed to backup current launcher: {}", e))?;

    // Save current version for potential rollback
    write_backup_version(&exe_dir, &update_info.current_version);

    std::fs::copy(&new_exe, &exe_path)
        .map_err(|e| format!("Failed to replace launcher: {}", e))?;

    let _ = std::fs::remove_dir_all(&temp_dir);

    let mut inner = app.inner.lock().unwrap();
    inner.status = "Update installed. Restart to apply.".into();
    inner.detail = String::new();
    inner.phase = crate::tasks::Phase::Idle;

    Ok(())
}

pub async fn rollback_update(_handle: AppHandle, app: &State<'_, App>) -> Result<(), String> {
    let exe_path = std::env::current_exe()
        .map_err(|e| format!("Failed to get current exe path: {}", e))?;

    let exe_dir = exe_path
        .parent()
        .ok_or("Failed to get exe directory")?
        .to_path_buf();

    let backup_exe = backup_path(&exe_dir);
    if !backup_exe.exists() {
        return Err("No backup found to roll back to".into());
    }

    // Copy backup over current exe
    std::fs::copy(&backup_exe, &exe_path)
        .map_err(|e| format!("Failed to restore backup: {}", e))?;

    let mut inner = app.inner.lock().unwrap();
    inner.status = "Rolled back to previous version. Restart to apply.".into();
    inner.detail = String::new();
    inner.phase = crate::tasks::Phase::Idle;

    Ok(())
}

fn find_launcher_exe(dir: &PathBuf) -> Option<PathBuf> {
    for entry in walkdir::WalkDir::new(dir) {
        let entry = entry.ok()?;
        if entry.file_name() == "CTR Launcher.exe" {
            return Some(entry.path().to_path_buf());
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_version_comparison() {
        assert!(version_gt("1.0.1", "1.0.0"));
        assert!(version_gt("1.1.0", "1.0.9"));
        assert!(version_gt("2.0.0", "1.9.9"));
        assert!(!version_gt("1.0.0", "1.0.0"));
        assert!(!version_gt("1.0.0", "1.0.1"));
        assert!(version_gt("1.0.0", "0.9.9"));
    }
}
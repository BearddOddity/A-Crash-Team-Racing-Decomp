//! The launcher rebuilding itself on this PC (beard 2026-11-28: launcher changes come with Update, built here,
//! no waiting for GitHub to build them).
//!
//! In merges mode, when the game's source is a git checkout of ctr-native (launcher\ is in it) and launcher\
//! changed between the commit this launcher was built from (`BUILT_FROM`, build.rs) and the one Update takes
//! the source to, Update builds the launcher there as package_windows.py does (`bun install`, then `bun run
//! build`), keeps the running one as `CTR Launcher.exe.backup` for Roll Back, puts the new one in its place
//! (update.rs `swap_exe`: a copy, never a link) and the window starts again.
//!
//! It needs Bun and Rust on this PC (a developer's). A player's package has no launcher\ in its source copy
//! and no tools: its launcher changes come with Releases, later. Every command's output goes to
//! logs\launcher-build.log.

use std::fs;
use std::io::{BufRead, BufReader, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::mpsc;
use std::time::SystemTime;

use crate::merges::{git, git_status, no_window};
use crate::update::stage;

/// The commit this launcher was built from (build.rs: CTR_LAUNCHER_COMMIT, else git's HEAD), when known.
pub const BUILT_FROM: Option<&str> = option_env!("CTR_LAUNCHER_COMMIT");

/// What the launcher's build reads from the checkout: a change anywhere in here rebuilds it.
pub const LAUNCHER: &str = "launcher";

/// Where `bun run build` leaves the launcher, from the checkout's root.
const BUILT: &str = "launcher/src-tauri/target/release/ctr-launcher.exe";

/// Bun, and the folder Cargo is in when it is not on PATH already.
#[derive(Debug, Clone)]
pub struct Tools {
    pub bun: PathBuf,
    pub cargo: PathBuf,
}

fn exe(name: &str) -> String {
    if cfg!(windows) {
        format!("{name}.exe")
    } else {
        name.to_string()
    }
}

/// `name` on PATH, else in the folder its installer uses (~/.bun/bin, ~/.cargo/bin).
fn find(name: &str, home_dir: &str) -> Option<PathBuf> {
    let file = exe(name);
    let on_path = std::env::var_os("PATH").into_iter().flat_map(|p| std::env::split_paths(&p).collect::<Vec<_>>());
    let home = std::env::var_os("USERPROFILE").or_else(|| std::env::var_os("HOME")).map(PathBuf::from);
    let installed = home.map(|h| h.join(home_dir));
    on_path.chain(installed).map(|d| d.join(&file)).find(|p| p.is_file())
}

/// Bun and Cargo, when this PC has both.
pub fn tools() -> Option<Tools> {
    Some(Tools { bun: find("bun", ".bun/bin")?, cargo: find("cargo", ".cargo/bin")? })
}

/// The launcher a checkout at `target` builds differs from this one: `target` holds `own` (the commit this
/// launcher came from) and launcher\ changed since. The commit messages that changed it come back, newest
/// first, merges into master as one each (for the notes). None: nothing to rebuild, or it can't be told
/// (this launcher's commit unknown or not in the checkout, a branch master doesn't hold).
pub fn behind(dir: &Path, own: &str, target: &str) -> Option<Vec<String>> {
    if own.is_empty() || target.is_empty() || target.starts_with(own) || own.starts_with(target) {
        return None;
    }
    git_status(dir, &["merge-base", "--is-ancestor", own, target]).filter(|c| *c == 0)?;
    git_status(dir, &["diff", "--quiet", own, target, "--", LAUNCHER]).filter(|c| *c == 1)?;
    let log = git(dir, &["log", "--first-parent", "--format=%B%x1e", &format!("{own}..{target}"), "--", LAUNCHER]).unwrap_or_default();
    Some(log.split('\x1e').map(|m| m.trim().to_string()).filter(|m| !m.is_empty()).collect())
}

/// Builds the launcher in the checkout `dir`, at its commit `commit`; returns the new exe. Output goes to `log`.
pub fn build(dir: &Path, commit: &str, log: &Path) -> Result<PathBuf, String> {
    let tools = tools().ok_or("Building the launcher needs Bun and Rust on this PC")?;
    let launcher = dir.join(LAUNCHER);
    if !launcher.join("package.json").is_file() {
        return Err(format!("{} has no launcher to build", dir.display()));
    }
    if let Some(parent) = log.parent() {
        let _ = fs::create_dir_all(parent);
    }
    let started = SystemTime::now();
    // How long Cargo took last time (the log about to be started again says), for the progress bar.
    let cargo_secs = fs::read_to_string(log).ok().and_then(|l| cargo_time(&l)).unwrap_or(150);
    let _ = fs::write(log, format!("Building the launcher from {commit} in {}\n", launcher.display()));
    // Cargo's folder goes on PATH for Tauri's CLI, which runs `cargo build` itself.
    let mut path: Vec<PathBuf> = tools.cargo.parent().map(Path::to_path_buf).into_iter().collect();
    path.extend(tools.bun.parent().map(Path::to_path_buf));
    path.extend(std::env::var_os("PATH").map(|p| std::env::split_paths(&p).collect::<Vec<_>>()).unwrap_or_default());
    let path = std::env::join_paths(path).map_err(|e| e.to_string())?;
    let steps: [(&[&str], &str, u8, u8, u32); 2] = [
        (&["install", "--frozen-lockfile"], "Getting the launcher's packages", 8, 12, 5),
        (&["run", "build"], "Building the launcher's window", 12, 20, 10),
    ];
    for (args, what, at, to, secs) in steps {
        stage(what, at, to, secs);
        let mut out = fs::OpenOptions::new().append(true).open(log).map_err(|e| format!("Can't write {}: {e}", log.display()))?;
        let mut cmd = Command::new(&tools.bun);
        cmd.args(args)
            .current_dir(&launcher)
            .env("PATH", &path)
            .env("CTR_LAUNCHER_COMMIT", commit)
            .stdin(Stdio::null())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped());
        no_window(&mut cmd);
        let mut child = cmd.spawn().map_err(|e| format!("Bun could not be started ({e})"))?;
        // Both streams, line by line, into the log; Cargo's lines move the progress bar on.
        let (tx, rx) = mpsc::channel::<String>();
        let readers: Vec<_> = [child.stdout.take().map(|o| Box::new(o) as Box<dyn std::io::Read + Send>), child.stderr.take().map(|e| Box::new(e) as Box<dyn std::io::Read + Send>)]
            .into_iter()
            .flatten()
            .map(|stream| {
                let tx = tx.clone();
                std::thread::spawn(move || {
                    for line in BufReader::new(stream).split(b'\n').map_while(Result::ok) {
                        if tx.send(String::from_utf8_lossy(&line).trim_end_matches('\r').to_string()).is_err() {
                            break;
                        }
                    }
                })
            })
            .collect();
        drop(tx);
        let mut compiling = false;
        for line in rx {
            let _ = writeln!(out, "{line}");
            let t = line.trim_start();
            if !compiling && t.starts_with("Compiling ") {
                compiling = true;
                stage("Compiling the new launcher", 20, 94, cargo_secs);
            } else if t.starts_with("Finished ") {
                stage("Compiling the new launcher", 94, 96, 2);
            }
        }
        for r in readers {
            let _ = r.join();
        }
        let status = child.wait().map_err(|e| format!("Bun stopped ({e})"))?;
        if !status.success() {
            return Err(format!("bun {} failed: see logs\\launcher-build.log", args.join(" ")));
        }
    }
    let built = dir.join(BUILT);
    let fresh = fs::metadata(&built).and_then(|m| m.modified()).map(|t| t >= started).unwrap_or(false);
    if !fresh || !looks_like_exe(&built) {
        return Err(format!("The build left no new launcher at {}", built.display()));
    }
    Ok(built)
}

/// How long Cargo took, from its "Finished `release` profile [...] target(s) in 1m 28s" line (seconds).
fn cargo_time(log: &str) -> Option<u32> {
    let line = log.lines().rev().find(|l| l.trim_start().starts_with("Finished "))?;
    let when = line.rsplit(" in ").next()?.trim();
    let mut secs = 0f64;
    for part in when.split_whitespace() {
        if let Some(m) = part.strip_suffix('m') {
            secs += m.parse::<f64>().ok()? * 60.0;
        } else if let Some(s) = part.strip_suffix('s') {
            secs += s.parse::<f64>().ok()?;
        } else {
            return None;
        }
    }
    (secs >= 1.0).then(|| secs.round() as u32)
}

/// A Windows program (MZ) of a launcher's size, not a half-written file.
fn looks_like_exe(path: &Path) -> bool {
    let mut head = [0u8; 2];
    let len = fs::metadata(path).map(|m| m.len()).unwrap_or(0);
    len > 1_000_000 && fs::File::open(path).and_then(|mut f| std::io::Read::read_exact(&mut f, &mut head)).is_ok() && &head == b"MZ"
}

/// Puts `built` in place of the running launcher `exe`; the running one is kept as its backup (with `own`, the
/// version Roll Back names). The window starts again afterwards (update::relaunch).
pub fn install(exe: &Path, built: &Path, own: &str) -> Result<(), String> {
    stage("Putting the new launcher in", 96, 100, 2);
    fs::copy(exe, crate::update::backup_path(exe)).map_err(|e| format!("Failed to back up the current launcher: {e}"))?;
    let _ = fs::write(crate::update::backup_version_path(exe), own);
    crate::update::swap_exe(exe, built)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn run(dir: &Path, args: &[&str]) -> String {
        let out = Command::new("git").current_dir(dir).args(args).output().unwrap();
        assert!(out.status.success(), "git {args:?}: {}", String::from_utf8_lossy(&out.stderr));
        String::from_utf8_lossy(&out.stdout).trim().to_string()
    }

    #[test]
    fn behind_only_when_launcher_changed_on_the_way_to_target() {
        if Command::new("git").arg("--version").output().is_err() {
            return;
        }
        let dir = std::env::temp_dir().join(format!("ctr-rebuild-test-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(dir.join("launcher")).unwrap();
        run(&dir, &["init", "-q", "-b", "master"]);
        run(&dir, &["config", "user.email", "t@example.invalid"]);
        run(&dir, &["config", "user.name", "t"]);
        fs::write(dir.join("launcher/a.ts"), "1").unwrap();
        fs::write(dir.join("game.c"), "1").unwrap();
        run(&dir, &["add", "."]);
        run(&dir, &["commit", "-q", "-m", "first"]);
        let built = run(&dir, &["rev-parse", "HEAD"]);
        fs::write(dir.join("game.c"), "2").unwrap();
        run(&dir, &["commit", "-qam", "game only"]);
        let game_only = run(&dir, &["rev-parse", "HEAD"]);
        assert_eq!(behind(&dir, &built, &game_only), None, "only the game changed");
        assert_eq!(behind(&dir, &built, &built), None, "the same commit");
        run(&dir, &["checkout", "-qb", "pr"]);
        fs::write(dir.join("launcher/a.ts"), "2").unwrap();
        run(&dir, &["commit", "-qam", "Launcher: tabs fit"]);
        let pr = run(&dir, &["rev-parse", "HEAD"]);
        run(&dir, &["checkout", "-q", "master"]);
        run(&dir, &["merge", "-q", "--no-ff", "pr", "-m", "Merge pull request #32 from a/b\n\nLauncher fixes"]);
        let merged = run(&dir, &["rev-parse", "HEAD"]);
        let notes = behind(&dir, &built, &merged).expect("launcher changed");
        assert_eq!(crate::merges::notes(&notes), "#32 Launcher fixes");
        assert_eq!(behind(&dir, &pr, &merged), None, "built from the pull request: the merge changes nothing in launcher\\");
        assert_eq!(behind(&dir, &merged, &built), None, "an older target");
        assert_eq!(behind(&dir, "0123456789abcdef0123456789abcdef01234567", &merged), None, "a commit the checkout lacks");
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn cargo_time_reads_the_last_build() {
        assert_eq!(cargo_time("x\n    Finished `release` profile [optimized] target(s) in 1m 28s\n"), Some(88));
        assert_eq!(cargo_time("    Finished `release` profile [optimized] target(s) in 41.37s"), Some(41));
        assert_eq!(cargo_time("Building the launcher from abc\n"), None);
    }

    #[test]
    fn install_keeps_the_running_launcher_for_roll_back() {
        let dir = std::env::temp_dir().join(format!("ctr-rebuild-install-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let exe = dir.join("CTR Launcher.exe");
        let built = dir.join("built.exe");
        fs::write(&exe, "old").unwrap();
        fs::write(&built, "new").unwrap();
        install(&exe, &built, "8aa145005abc").unwrap();
        assert_eq!(fs::read_to_string(&exe).unwrap(), "new");
        assert_eq!(fs::read_to_string(crate::update::backup_path(&exe)).unwrap(), "old");
        assert_eq!(crate::update::rollback_info(&exe), (true, "8aa145005abc".to_string()));
        assert_eq!(fs::read_to_string(&built).unwrap(), "new", "copied, the build's own file left as it was");
        let _ = fs::remove_dir_all(&dir);
    }
}

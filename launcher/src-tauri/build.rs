//! Tauri's build, and the commit this launcher is built from (CTR_LAUNCHER_COMMIT, read by rebuild.rs): Update
//! rebuilds the launcher when launcher\ changed since then. Given by the environment (Update's own rebuild
//! passes it), else git's HEAD; none when neither is there.

use std::process::Command;

fn git(args: &[&str]) -> Option<String> {
    let out = Command::new("git").args(args).output().ok()?;
    out.status.success().then(|| String::from_utf8_lossy(&out.stdout).trim().to_string()).filter(|s| !s.is_empty())
}

fn main() {
    println!("cargo:rerun-if-env-changed=CTR_LAUNCHER_COMMIT");
    let given = std::env::var("CTR_LAUNCHER_COMMIT").ok().map(|s| s.trim().to_string()).filter(|s| !s.is_empty());
    let commit = given.or_else(|| {
        let head = git(&["rev-parse", "HEAD"])?;
        // Built again when HEAD moves: the files git keeps it in (only those that exist, or cargo would
        // run this every time).
        let mut watch = vec!["HEAD".to_string(), "packed-refs".to_string()];
        watch.extend(git(&["symbolic-ref", "-q", "HEAD"]));
        for name in watch {
            if let Some(path) = git(&["rev-parse", "--git-path", &name]).filter(|p| std::path::Path::new(p).exists()) {
                println!("cargo:rerun-if-changed={path}");
            }
        }
        Some(head)
    });
    if let Some(commit) = commit {
        println!("cargo:rustc-env=CTR_LAUNCHER_COMMIT={commit}");
    }
    tauri_build::build()
}

//! The crash log: every time the game crashed, newest first, from the data folder's crashes\.
//!
//! The game writes a report there itself when it crashes (platform/native_crash.c: crash-<date>_<time>.txt, a .dmp
//! beside it, and one line in crashes.txt). The launcher adds what only it saw: the game's console output (game.log)
//! at the end of that report, or a report of its own when the game ended with an error code and wrote none (killed,
//! or a crash too early or too hard for the game to report).

use serde::Serialize;
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::SystemTime;

/// The newest reports the Crashes tab shows (the game keeps 30).
pub const SHOWN: usize = 30;
/// crashes.txt is cut back to this many lines when it grows past twice as many.
const INDEX_KEEP: usize = 200;

#[derive(Serialize, Clone, Debug, PartialEq)]
pub struct Crash {
    /// The report's file name in crashes\.
    pub file: String,
    /// "2026-12-05 04:12:33", the PC's local time.
    pub when: String,
    /// The game's version and build.
    pub version: String,
    /// What went wrong and where, in one line.
    pub summary: String,
}

pub fn dir(data_root: &Path) -> PathBuf {
    data_root.join("crashes")
}

/// One line of crashes.txt: when, version, summary, file, tab-separated.
fn parse(line: &str) -> Option<Crash> {
    let mut f = line.trim_end_matches(['\r', '\n']).split('\t');
    let (when, version, summary, file) = (f.next()?, f.next()?, f.next()?, f.next()?);
    if file.contains(['/', '\\']) || !file.starts_with("crash-") {
        return None;
    }
    Some(Crash { file: file.into(), when: when.into(), version: version.into(), summary: summary.into() })
}

/// The crashes whose report is still there (the game removes the oldest), newest first.
pub fn list(dir: &Path) -> Vec<Crash> {
    let Ok(text) = fs::read_to_string(dir.join("crashes.txt")) else { return Vec::new() };
    let mut out: Vec<Crash> = text.lines().filter_map(parse).filter(|c| dir.join(&c.file).is_file()).collect();
    out.reverse();
    out.truncate(SHOWN);
    out
}

/// A crash the game reported after `since` (the game was started then).
pub fn reported_since(dir: &Path, since: SystemTime) -> Option<Crash> {
    list(dir).into_iter().find(|c| {
        fs::metadata(dir.join(&c.file)).and_then(|m| m.modified()).map(|t| t >= since).unwrap_or(false)
    })
}

/// The report file for `name` (a name from `list`, never a path).
pub fn report_path(dir: &Path, name: &str) -> Option<PathBuf> {
    if name.contains(['/', '\\']) || name.contains("..") || !name.starts_with("crash-") {
        return None;
    }
    let p = dir.join(name);
    p.is_file().then_some(p)
}

/// The end of the game's console output, for a report.
fn tail(text: &str, max: usize) -> &str {
    if text.len() <= max {
        return text;
    }
    let mut at = text.len() - max;
    while !text.is_char_boundary(at) {
        at += 1;
    }
    &text[at..]
}

/// The game's console output (game.log) added to the end of its own report.
pub fn attach_console(dir: &Path, crash: &Crash, game_log: &Path) {
    let Ok(log) = fs::read(game_log) else { return };
    let text = String::from_utf8_lossy(&log);
    if let Ok(mut f) = fs::OpenOptions::new().append(true).open(dir.join(&crash.file)) {
        let _ = write!(f, "\n---- the game's console output (logs\\game.log) ----\n{}\n", tail(&text, 32 * 1024));
    }
}

/// "0xC0000005 (access violation)" for an exit code.
pub fn exit_text(code: i32) -> String {
    let known = match code as u32 {
        0xC0000005 => " (access violation)",
        0xC00000FD => " (stack overflow)",
        0xC0000409 => " (stack buffer overrun or fast fail)",
        0xC000001D => " (illegal instruction)",
        0xC0000094 => " (divide by zero)",
        0xC0000135 => " (a DLL it needs is missing)",
        0xC0000142 => " (a DLL failed to start)",
        0xE0000CA1 => " (abort)",
        3 => " (abort)",
        _ => "",
    };
    if code < 0 || code as u32 > 0xFFFF {
        format!("exit code {:#010X}{known}", code as u32)
    } else {
        format!("exit code {code}{known}")
    }
}

/// A report of the launcher's own when the game ended with `code` and wrote none.
pub fn record_exit(dir: &Path, code: i32, ran_secs: u64, game_log: &Path, now: (String, String)) -> Option<Crash> {
    let (when, stamp) = now;
    fs::create_dir_all(dir).ok()?;
    let log = fs::read(game_log).map(|b| String::from_utf8_lossy(&b).into_owned()).unwrap_or_default();
    let version = log
        .lines()
        .find_map(|l| l.strip_prefix("[CTR Native] Version: "))
        .unwrap_or("unknown")
        .trim()
        .to_string();
    let summary = format!("The game stopped with {} after {ran_secs} s and left no report of its own", exit_text(code));
    let file = format!("crash-{stamp}.txt");
    let body = format!(
        "CTR Native crash report (written by the launcher)\nsummary: {summary}\nwhen: {when}\nversion: {version}\n\
         what: {}\nwhere: unknown: the game wrote no report (killed, or it stopped before it could)\n\
         \n---- the game's console output (logs\\game.log) ----\n{}\n",
        exit_text(code),
        tail(&log, 32 * 1024)
    );
    fs::write(dir.join(&file), body).ok()?;
    let crash = Crash { file, when, version, summary };
    append_index(dir, &crash);
    Some(crash)
}

fn append_index(dir: &Path, c: &Crash) {
    let path = dir.join("crashes.txt");
    let line = format!("{}\t{}\t{}\t{}\n", c.when, c.version, c.summary.replace(['\t', '\n'], " "), c.file);
    if let Ok(mut f) = fs::OpenOptions::new().create(true).append(true).open(&path) {
        let _ = f.write_all(line.as_bytes());
    }
    // Keep the list from growing for ever: the reports it names are pruned by the game anyway.
    if let Ok(text) = fs::read_to_string(&path) {
        let lines: Vec<&str> = text.lines().collect();
        if lines.len() > 2 * INDEX_KEEP {
            let kept = lines[lines.len() - INDEX_KEEP..].join("\n") + "\n";
            let _ = fs::write(&path, kept);
        }
    }
}

/// The PC's local time now: ("2026-12-05 04:12:33", "2026-12-05_04-12-33"), as the game names its reports.
pub fn now() -> (String, String) {
    let (y, mo, d, h, mi, s) = local_now();
    (format!("{y:04}-{mo:02}-{d:02} {h:02}:{mi:02}:{s:02}"), format!("{y:04}-{mo:02}-{d:02}_{h:02}-{mi:02}-{s:02}"))
}

#[cfg(windows)]
fn local_now() -> (u16, u16, u16, u16, u16, u16) {
    use windows_sys::Win32::System::SystemInformation::GetLocalTime;
    // SAFETY: GetLocalTime only fills the struct it is given.
    let t = unsafe {
        let mut t = std::mem::zeroed();
        GetLocalTime(&mut t);
        t
    };
    (t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond)
}

/// Off Windows (dev runs): UTC, from the days since 1970 (Howard Hinnant's civil_from_days).
#[cfg(not(windows))]
fn local_now() -> (u16, u16, u16, u16, u16, u16) {
    let secs = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0) as i64;
    let (days, rem) = (secs.div_euclid(86400), secs.rem_euclid(86400));
    let z = days + 719468;
    let era = z.div_euclid(146097);
    let doe = z - era * 146097;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = yoe + era * 400 + i64::from(m <= 2);
    (y as u16, m as u16, d as u16, (rem / 3600) as u16, (rem % 3600 / 60) as u16, (rem % 60) as u16)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn temp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("ctr-crashes-{name}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn lists_newest_first_and_only_reports_still_there() {
        let d = temp("list");
        fs::write(
            d.join("crashes.txt"),
            "2026-12-01 01:00:00\t0.1 (a)\taccess violation in A, level 1\tcrash-2026-12-01_01-00-00.txt\n\
             2026-12-02 02:00:00\t0.1 (b)\taccess violation in B, level 2\tcrash-2026-12-02_02-00-00.txt\n\
             2026-12-03 03:00:00\t0.1 (c)\tgone\tcrash-2026-12-03_03-00-00.txt\n\
             bad line\n\
             2026-12-04 04:00:00\t0.1 (d)\tsneaky\t..\\..\\x.txt\n",
        )
        .unwrap();
        fs::write(d.join("crash-2026-12-01_01-00-00.txt"), "a").unwrap();
        fs::write(d.join("crash-2026-12-02_02-00-00.txt"), "b").unwrap();
        let l = list(&d);
        assert_eq!(l.iter().map(|c| c.file.as_str()).collect::<Vec<_>>(), ["crash-2026-12-02_02-00-00.txt", "crash-2026-12-01_01-00-00.txt"]);
        assert_eq!(l[0].summary, "access violation in B, level 2");
        assert!(report_path(&d, "..\\x.txt").is_none());
        assert!(report_path(&d, "crash-2026-12-01_01-00-00.txt").is_some());
        let _ = fs::remove_dir_all(&d);
    }

    #[test]
    fn writes_its_own_report_when_the_game_wrote_none() {
        let d = temp("own");
        let log = d.join("game.log");
        fs::write(&log, "[CTR Native] Starting...\n[CTR Native] Version: 0.1.0 (abc)\nlast words\n").unwrap();
        let c = record_exit(&d.join("crashes"), 0xC0000005u32 as i32, 66, &log, ("2026-12-05 04:12:33".into(), "2026-12-05_04-12-33".into())).unwrap();
        assert_eq!(c.version, "0.1.0 (abc)");
        assert!(c.summary.contains("0xC0000005 (access violation)"));
        let l = list(&d.join("crashes"));
        assert_eq!(l, vec![c.clone()]);
        let body = fs::read_to_string(d.join("crashes").join(&c.file)).unwrap();
        assert!(body.contains("last words"));
        let _ = fs::remove_dir_all(&d);
    }

    #[test]
    fn exit_codes_read_well() {
        assert_eq!(exit_text(0xC0000005u32 as i32), "exit code 0xC0000005 (access violation)");
        assert_eq!(exit_text(1), "exit code 1");
    }

    #[test]
    fn a_time_comes_out_whole() {
        let (when, stamp) = now();
        assert_eq!(when.len(), 19);
        assert_eq!(stamp.len(), 19);
        assert!(!stamp.contains(':'));
    }
}

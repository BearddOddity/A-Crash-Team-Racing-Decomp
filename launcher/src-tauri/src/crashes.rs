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
    /// The error code to quote ("60FPS-READ", "NO-DISC"); empty in a report of a game from before 2026-12-05.
    pub code: String,
    /// What to try; empty as `code`.
    pub fix: String,
}

pub fn dir(data_root: &Path) -> PathBuf {
    data_root.join("crashes")
}

/// One line of crashes.txt: when, version, summary, file, then the error code and what to try (both since
/// 2026-12-05), tab-separated.
fn parse(line: &str) -> Option<Crash> {
    let mut f = line.trim_end_matches(['\r', '\n']).split('\t');
    let (when, version, summary, file) = (f.next()?, f.next()?, f.next()?, f.next()?);
    if file.contains(['/', '\\']) || !file.starts_with("crash-") {
        return None;
    }
    let (code, fix) = (f.next().unwrap_or(""), f.next().unwrap_or(""));
    Some(Crash { file: file.into(), when: when.into(), version: version.into(), summary: summary.into(), code: code.into(), fix: fix.into() })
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

/// What the game's ending with `code` after `ran_secs` means, in words a player reads.
#[derive(Clone, Debug, PartialEq)]
pub struct ExitWords {
    /// The error code to quote: "NO-DISC", "CRASH-MEMORY".
    pub code: String,
    /// What happened, as a sentence.
    pub what: String,
    /// What to try, as a sentence.
    pub fix: String,
    /// The game never got going (no folder, no disc, no window): not a crash.
    pub start: bool,
}

const SEND: &str = "If it keeps happening, send the newest report under Settings > Crashes along.";

/// The words for an exit code: the game's own when it can't start (include/platform/native_exit.h: keep the two
/// the same), Windows' for a crash the game could not report itself.
pub fn exit_words(code: i32, ran_secs: u64) -> ExitWords {
    let w = |c: &str, what: &str, fix: &str, start: bool| ExitWords { code: c.into(), what: what.into(), fix: fix.into(), start };
    match code {
        -1 => {
            return w("KILLED", "The game was ended from outside it (Task Manager, or another program).", "Press Play to start it again.", false)
        }
        // Older builds ended every failed start with 1; Task Manager's End task ends a game with 1 too.
        1 if ran_secs < 15 => {
            let fix = "Show log has what it said. If it names missing files, choose your disc again with CHOOSE DISC.";
            return w("START-FAILED", "The game stopped as it started.", fix, true);
        }
        1 => {
            let what = "The game was ended with exit code 1 (Task Manager's End task does that).";
            return w("ENDED", what, "Press Play to start it again. Show log has what it said.", false);
        }
        _ => {}
    }
    match code as u32 {
        20 => w(
            "NO-FOLDER",
            "The game couldn't find or open its own folder.",
            "Unpack the launcher's zip again into a folder you can write to, then press Play.",
            true,
        ),
        21 => w(
            "NO-DISC",
            "The game couldn't read the files it needs from your disc.",
            "Choose your disc again with CHOOSE DISC (the whole .cue and .bin, or the .iso), then press Play.",
            true,
        ),
        22 => w(
            "NO-WINDOW",
            "The game couldn't open its window: it needs OpenGL 3.3 from your graphics driver.",
            "Update your graphics driver, then press Play again. Show log says which step failed.",
            true,
        ),
        23 => w("BAD-OPTION", "The game was started with an option it couldn't use.", "Show log names the option.", true),
        24 => w(
            "WRONG-DISC",
            "The game plays only Crash Team Racing NTSC-U (SCUS-94426), and the disc in its assets folder is not that one.",
            "Choose your CTR disc again with CHOOSE DISC, then press Play. Show log names the disc it found.",
            true,
        ),
        3 | 0xE0000CA1 | 0xC0000409 => w("CRASH-ABORT", "The game stopped itself when it found something wrong.", SEND, false),
        0xC0000005 => w("CRASH-MEMORY", "The game crashed: it used memory that wasn't there.", SEND, false),
        0xC00000FD => w("CRASH-STACK", "The game crashed: it ran out of stack.", SEND, false),
        0xC0000094 | 0xC000008E => w("CRASH-DIV0", "The game crashed: it divided by zero.", SEND, false),
        0xC000001D | 0xC0000096 => w("CRASH-CPU", "The game crashed: your processor met an instruction it doesn't run.", SEND, false),
        0xC0000006 => {
            w("CRASH-DISK", "The game crashed: part of it could not be read from the drive.", "Check the drive the game is on, then press Play again.", false)
        }
        0xC0000017 => w("NO-MEMORY", "Windows ran out of memory for the game.", "Close other programs, then press Play again.", true),
        0xC0000135 => w(
            "NO-DLL",
            "Windows couldn't start the game: a DLL it needs is missing.",
            "Press REBUILD FROM SCRATCH, or unpack the launcher's zip again.",
            true,
        ),
        0xC0000142 => {
            w("DLL-FAILED", "Windows couldn't start the game: a DLL it needs failed to start.", "Restart the PC, then press Play again.", true)
        }
        0xC000013A => w("CLOSED", "The game was closed from its console window (or with Ctrl+C).", "Press Play to start it again.", false),
        _ => ExitWords {
            code: format!("EXIT-{}", if code < 0 || code as u32 > 0xFFFF { format!("{:08X}", code as u32) } else { code.to_string() }),
            what: format!("The game stopped with {}.", exit_text(code)),
            fix: "Show log has what it said.".into(),
            start: false,
        },
    }
}

/// The launcher's status and detail lines once the game ended with `code` after `ran_secs`, with the report it
/// left: the game's own (`game_wrote`), or the launcher's (`record_exit`).
pub fn after_exit(code: i32, ran_secs: u64, crash: Option<&Crash>, game_wrote: bool) -> (String, String) {
    let words = exit_words(code, ran_secs);
    let full = "Settings > Crashes has the full report.";
    match crash {
        // The game's own report (2026-12-05 on): its own words.
        Some(c) if game_wrote && !c.code.is_empty() => (format!("The game crashed: {}", c.code), format!("{} {} {full}", c.summary, c.fix)),
        // A report of a game from before then: what it said, and the exit code's words.
        Some(c) if game_wrote => {
            (format!("The game crashed: {}", words.code), format!("{}. {} {full}", c.summary.trim_end_matches('.'), words.fix))
        }
        _ => {
            let head = if words.start {
                "The game couldn't start"
            } else if matches!(words.code.as_str(), "CLOSED" | "KILLED" | "ENDED") {
                "The game was closed"
            } else {
                "The game crashed"
            };
            let tail = if crash.is_some() { format!(" {full}") } else { String::new() };
            (format!("{head}: {}", words.code), format!("{} {}{tail}", words.what, words.fix))
        }
    }
}

/// A report of the launcher's own when the game ended with `code` and wrote none.
pub fn record_exit(dir: &Path, code: i32, ran_secs: u64, game_log: &Path, now: (String, String)) -> Option<Crash> {
    let (when, stamp) = now;
    fs::create_dir_all(dir).ok()?;
    let log = fs::read(game_log).map(|b| String::from_utf8_lossy(&b).into_owned()).unwrap_or_default();
    let game = log
        .lines()
        .find_map(|l| l.strip_prefix("[CTR Native] Version: "))
        .unwrap_or("unknown")
        .trim()
        .to_string();
    // Marked as the launcher's, so a later look tells it from the game's own.
    let version = format!("{game} (launcher's report)");
    let words = exit_words(code, ran_secs);
    let file = format!("crash-{stamp}.txt");
    let body = format!(
        "CTR Native crash report (written by the launcher: the game wrote none)\nerror code: {}\nwhat happened: {}\nwhat to try: {}\n\n\
         when: {when}\nversion: {game}\nwhat: {} after {ran_secs} s\nwhere: unknown: the game wrote no report (it could not start, was \
         ended, or stopped before it could)\n\n---- the game's console output (logs\\game.log) ----\n{}\n",
        words.code,
        words.what,
        words.fix,
        exit_text(code),
        tail(&log, 32 * 1024)
    );
    fs::write(dir.join(&file), body).ok()?;
    let crash = Crash { file, when, version, summary: words.what, code: words.code, fix: words.fix };
    append_index(dir, &crash);
    Some(crash)
}

fn append_index(dir: &Path, c: &Crash) {
    let path = dir.join("crashes.txt");
    let clean = |t: &str| t.replace(['\t', '\n'], " ");
    let line = format!("{}\t{}\t{}\t{}\t{}\t{}\n", c.when, clean(&c.version), clean(&c.summary), c.file, clean(&c.code), clean(&c.fix));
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
        assert_eq!(l[0].code, "");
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
        assert_eq!(c.version, "0.1.0 (abc) (launcher's report)");
        assert_eq!(c.code, "CRASH-MEMORY");
        assert!(c.summary.contains("memory that wasn't there"));
        let l = list(&d.join("crashes"));
        assert_eq!(l, vec![c.clone()]);
        let body = fs::read_to_string(d.join("crashes").join(&c.file)).unwrap();
        assert!(body.contains("last words"));
        assert!(body.contains("error code: CRASH-MEMORY"));
        assert!(body.contains("exit code 0xC0000005 (access violation) after 66 s"));
        let (status, detail) = after_exit(0xC0000005u32 as i32, 66, Some(&c), false);
        assert_eq!(status, "The game crashed: CRASH-MEMORY");
        assert!(detail.ends_with("Settings > Crashes has the full report."));
        let _ = fs::remove_dir_all(&d);
    }

    #[test]
    fn reads_the_games_error_code_and_advice() {
        let d = temp("words");
        fs::write(
            d.join("crashes.txt"),
            "2026-12-05 13:18:49\t0.1.0 (02a456c)\tThe 60 FPS smoother read memory that wasn't there, while loading the main menu.\t\
             crash-2026-12-05_13-18-49.txt\t60FPS-READ\tSet Display > FRAME RATE back to 30, then play again.\n",
        )
        .unwrap();
        fs::write(d.join("crash-2026-12-05_13-18-49.txt"), "x").unwrap();
        let l = list(&d);
        assert_eq!(l.len(), 1);
        assert_eq!(l[0].code, "60FPS-READ");
        let (status, detail) = after_exit(0xC0000005u32 as i32, 9, Some(&l[0]), true);
        assert_eq!(status, "The game crashed: 60FPS-READ");
        assert_eq!(
            detail,
            "The 60 FPS smoother read memory that wasn't there, while loading the main menu. Set Display > FRAME RATE back to 30, then play again. \
             Settings > Crashes has the full report."
        );
        // A game from before then: its summary, the exit code's words.
        let old = Crash {
            file: "crash-x.txt".into(),
            when: "w".into(),
            version: "0.1.0 (a)".into(),
            summary: "access violation in X, level 3".into(),
            code: "".into(),
            fix: "".into(),
        };
        let (status, detail) = after_exit(0xC0000005u32 as i32, 9, Some(&old), true);
        assert_eq!(status, "The game crashed: CRASH-MEMORY");
        assert!(detail.starts_with("access violation in X, level 3. If it keeps happening"));
        let _ = fs::remove_dir_all(&d);
    }

    #[test]
    fn a_start_that_failed_says_why() {
        let (status, detail) = after_exit(21, 2, None, false);
        assert_eq!(status, "The game couldn't start: NO-DISC");
        assert!(detail.contains("CHOOSE DISC"));
        assert_eq!(after_exit(22, 1, None, false).0, "The game couldn't start: NO-WINDOW");
        assert_eq!(after_exit(20, 1, None, false).0, "The game couldn't start: NO-FOLDER");
        assert_eq!(after_exit(1, 3, None, false).0, "The game couldn't start: START-FAILED");
        assert_eq!(after_exit(1, 300, None, false).0, "The game was closed: ENDED");
        assert_eq!(after_exit(0xC000013Au32 as i32, 300, None, false).0, "The game was closed: CLOSED");
        assert_eq!(exit_words(0xC00000FDu32 as i32, 5).code, "CRASH-STACK");
        assert_eq!((exit_words(24, 1).code.as_str(), exit_words(24, 1).start), ("WRONG-DISC", true));
        assert_eq!(exit_words(77, 5).code, "EXIT-77");
        assert_eq!(exit_words(0xC0001234u32 as i32, 5).code, "EXIT-C0001234");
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

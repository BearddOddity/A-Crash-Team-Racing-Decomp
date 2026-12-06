//! The player's disc: a folder, a .cue, or the image itself (.bin, .img or .iso) -> the raw image, and whether it
//! is CTR NTSC-U. The name doesn't decide: a raw .iso (2352-byte sectors, as many rippers write them) plays like a
//! .bin; a cooked one (2048-byte sectors) is refused with the reason.
//! Only Crash Team Racing goes through (beard 2026-12-06): the serial number its SYSTEM.CNF boots must be one of
//! CTR's (CTR_SERIALS), and the program it names must be on the disc. A disc whose serial can't be read is refused.
//! The image is only read (a few sectors), never changed.

use serde::Serialize;
use std::fs;
use std::io::{Read, Seek, SeekFrom};
use std::path::{Path, PathBuf};

pub const SECTOR_RAW: u64 = 2352;
pub const SECTOR_COOKED: u64 = 2048;
/// The file names a disc image goes by.
pub const DISC_EXTS: [&str; 3] = ["bin", "img", "iso"];
const SYNC: [u8; 12] = [0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00];
const MIN_SIZE: u64 = 16 * 1024 * 1024;

/// Crash Team Racing's releases, by the serial number their SYSTEM.CNF boots, and the region each is (beard
/// 2026-12-06: the launcher takes only these). CTR Native's code is the NTSC-U release's, so only PLAYS plays; the
/// others are named, so the player is told which one they have. Keep the same list in the game
/// (include/platform/native_disc_serial.h), which checks the disc again when it starts.
pub const CTR_SERIALS: [(&str, &str); 6] = [
    ("SCUS-94426", "NTSC-U"),
    ("SCES-02105", "PAL"),
    ("SCPS-10118", "NTSC-J"),
    ("SCPS-45470", "NTSC-J"),
    ("SCPS-91230", "NTSC-J"),
    ("SCPS-91328", "NTSC-J"),
];
/// The one release CTR Native plays.
pub const PLAYS: &str = "SCUS-94426";

/// "NTSC-U", "PAL" or "NTSC-J" for one of CTR's serials, None for any other.
pub fn ctr_release(serial: &str) -> Option<&'static str> {
    CTR_SERIALS.iter().find(|(s, _)| s.eq_ignore_ascii_case(serial)).map(|(_, r)| *r)
}

#[derive(Serialize, Clone, Debug, Default, PartialEq)]
pub struct DiscInfo {
    /// 0 none yet, 1 CTR NTSC-U, 3 refused. (2, a disc whose region could not be read, is no longer given: such a
    /// disc is refused.)
    pub state: u8,
    pub bin: String,
    pub title: String,
    pub detail: String,
}

impl DiscInfo {
    pub fn playable(&self) -> bool {
        self.state == 1 || self.state == 2
    }
}

/// Whether the image has raw MODE2/2352 sectors: the ISO 9660 volume descriptor behind a sync pattern at sector 16.
fn is_raw(f: &mut fs::File) -> bool {
    let mut head = [0u8; 30];
    f.seek(SeekFrom::Start(SECTOR_RAW * 16)).and_then(|_| f.read_exact(&mut head)).is_ok() && head[..12] == SYNC && &head[25..30] == b"CD001"
}

/// One sector's 2048 bytes of data (MODE2 Form 1) in a raw image whose one data track starts at byte 0.
fn read_sector(f: &mut fs::File, lba: u32) -> Option<Vec<u8>> {
    let mut sector = vec![0u8; SECTOR_COOKED as usize];
    f.seek(SeekFrom::Start(lba as u64 * SECTOR_RAW + 24)).ok()?;
    f.read_exact(&mut sector).ok()?;
    Some(sector)
}

/// The first `limit` bytes (at most) of a file at `lba` of `size` bytes.
fn read_extent(f: &mut fs::File, lba: u32, size: u32, limit: usize) -> Option<Vec<u8>> {
    let want = (size as usize).min(limit);
    let mut out = Vec::with_capacity(want);
    let mut at = lba;
    while out.len() < want {
        let sector = read_sector(f, at)?;
        let take = (want - out.len()).min(sector.len());
        out.extend_from_slice(&sector[..take]);
        at = at.checked_add(1)?;
    }
    Some(out)
}

/// The root directory's files: (name without ";1", in upper case) -> (first sector, size).
fn root_files(f: &mut fs::File) -> Option<Vec<(String, u32, u32)>> {
    let pvd = read_sector(f, 16)?;
    if pvd[0] != 1 || &pvd[1..6] != b"CD001" {
        return None;
    }
    let root = &pvd[156..156 + 34];
    let lba = u32::from_le_bytes(root[2..6].try_into().ok()?);
    let size = u32::from_le_bytes(root[10..14].try_into().ok()?);
    // A root directory of more than 64 KiB is no PlayStation disc's.
    let dir = read_extent(f, lba, size, 64 * 1024)?;
    let mut files = Vec::new();
    for sector in dir.chunks(SECTOR_COOKED as usize) {
        let mut i = 0;
        while i + 33 < sector.len() {
            let len = sector[i] as usize;
            if len < 34 || i + len > sector.len() {
                break; // the rest of this sector is padding
            }
            let rec = &sector[i..i + len];
            let name_len = rec[32] as usize;
            if rec[25] & 2 == 0 && 33 + name_len <= len {
                let name = String::from_utf8_lossy(&rec[33..33 + name_len]).to_ascii_uppercase();
                let name = name.split(';').next().unwrap_or("").to_string();
                let lba = u32::from_le_bytes(rec[2..6].try_into().ok()?);
                let size = u32::from_le_bytes(rec[10..14].try_into().ok()?);
                files.push((name, lba, size));
            }
            i += len;
        }
    }
    Some(files)
}

/// SYSTEM.CNF's BOOT line ("BOOT = cdrom:\SCUS_944.26;1") -> the program's file name ("SCUS_944.26").
pub fn boot_name(cnf: &[u8]) -> Option<String> {
    let text = String::from_utf8_lossy(cnf);
    for line in text.lines() {
        let line = line.trim();
        let Some(rest) = line.get(..4).filter(|k| k.eq_ignore_ascii_case("BOOT")).map(|_| line[4..].trim_start()) else { continue };
        let Some(rest) = rest.strip_prefix('=').map(str::trim_start) else { continue };
        let lower = rest.to_ascii_lowercase();
        let Some(colon) = lower.find(':').filter(|&c| lower[..c].starts_with("cdrom")) else { continue };
        let path = rest[colon + 1..].split(|c: char| c == ';' || c.is_whitespace()).next().unwrap_or("");
        let name = path.rsplit(['\\', '/']).next().unwrap_or("");
        if !name.is_empty() && name.len() < 32 {
            return Some(name.to_ascii_uppercase());
        }
    }
    None
}

/// A boot program's file name -> its serial number: four letters, then five digits ("SCUS_944.26" -> "SCUS-94426").
pub fn serial_of(boot: &str) -> Option<String> {
    let letters: String = boot.chars().take(4).collect();
    if letters.len() != 4 || !letters.chars().all(|c| c.is_ascii_alphabetic()) {
        return None;
    }
    let rest = boot.get(4..)?.strip_prefix(['_', '-'])?;
    let digits: String = rest.chars().filter(|c| *c != '.').collect();
    (digits.len() == 5 && digits.chars().all(|c| c.is_ascii_digit())).then(|| format!("{}-{digits}", letters.to_ascii_uppercase()))
}

/// What a disc image boots: the program SYSTEM.CNF names, its serial number, and whether that program is on the
/// disc as a PlayStation program ("PS-X EXE" at its start).
#[derive(Debug, Default, PartialEq)]
pub struct Boot {
    pub name: String,
    pub serial: String,
    pub program_there: bool,
}

/// Reads the image's raw sectors and its boot program. (raw, None) when the serial can't be read.
pub fn read_boot(path: &Path) -> (bool, Option<Boot>) {
    let Ok(mut f) = fs::File::open(path) else { return (false, None) };
    if !is_raw(&mut f) {
        return (false, None);
    }
    let boot = (|| {
        let files = root_files(&mut f)?;
        let (_, lba, size) = files.iter().find(|(n, _, _)| n == "SYSTEM.CNF")?.clone();
        let name = boot_name(&read_extent(&mut f, lba, size, 4096)?)?;
        let serial = serial_of(&name)?;
        let program_there = files
            .iter()
            .find(|(n, _, _)| *n == name)
            .and_then(|&(_, lba, size)| read_extent(&mut f, lba, size, 8))
            .is_some_and(|head| head == b"PS-X EXE");
        Some(Boot { name, serial, program_there })
    })();
    (true, boot)
}

fn file_name(p: &Path) -> String {
    p.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default()
}

pub fn analyze_bin(bin: &Path) -> DiscInfo {
    let size = fs::metadata(bin).map(|m| m.len()).unwrap_or(0);
    let mut info = DiscInfo { bin: bin.to_string_lossy().into_owned(), ..Default::default() };
    if size < MIN_SIZE {
        info.state = 3;
        info.title = "That file is too small to be a disc image".into();
        info.detail = info.bin.clone();
        return info;
    }
    let (raw, boot) = read_boot(bin);
    if !raw || size % SECTOR_RAW != 0 {
        info.state = 3;
        if is_cooked_iso(bin, size) {
            info.title = "This copy has 2048-byte sectors (a cooked .iso)".into();
            info.detail = "It leaves out the disc's music, voice and video sectors, which the game plays. Copy \
                your disc again as raw sectors: BIN/CUE (MODE2/2352), or an .iso of 2352-byte sectors."
                .into();
        } else {
            info.title = "Not a raw (2352-byte sector) disc image".into();
            info.detail = "Copy your disc as BIN/CUE (MODE2/2352), or an .iso of 2352-byte sectors.".into();
        }
        return info;
    }
    let mb = size / (1024 * 1024);
    info.state = 3;
    let Some(boot) = boot else {
        info.title = "This disc's serial number couldn't be read".into();
        info.detail = format!(
            "CTR Native plays only Crash Team Racing, and checks the serial number on the disc ({PLAYS}). Copy your \
            disc again as BIN/CUE (MODE2/2352). \u{00B7} {}",
            file_name(bin)
        );
        return info;
    };
    match ctr_release(&boot.serial) {
        Some(_) if boot.serial == PLAYS && boot.program_there => {
            info.state = 1;
            info.title = "Crash Team Racing (NTSC-U) found".into();
            info.detail = format!("{PLAYS} \u{00B7} {mb} MB \u{00B7} {}", file_name(bin));
        }
        Some(_) if boot.serial == PLAYS => {
            info.title = "This copy of CTR is incomplete or changed".into();
            info.detail = format!("Its SYSTEM.CNF names {}, but that program is not on the disc. Copy your disc again.", boot.name);
        }
        Some(region) => {
            let which = if region == "PAL" { "the PAL" } else { "a Japanese" };
            info.title = format!("This is {which} release of CTR ({})", boot.serial);
            info.detail = format!("CTR Native plays the NTSC-U disc ({PLAYS}) only. Use that release.");
        }
        None => {
            info.title = "This disc is not Crash Team Racing".into();
            info.detail = format!("Its serial number is {}. CTR Native plays only Crash Team Racing ({PLAYS}).", boot.serial);
        }
    }
    info
}

/// An ISO 9660 image of 2048-byte sectors: its volume descriptor ("\x01CD001") right at sector 16.
fn is_cooked_iso(path: &Path, size: u64) -> bool {
    let mut head = [0u8; 6];
    let at = SECTOR_COOKED * 16;
    size % SECTOR_COOKED == 0
        && fs::File::open(path)
            .and_then(|mut f| {
                f.seek(SeekFrom::Start(at))?;
                f.read_exact(&mut head)
            })
            .is_ok()
        && &head == b"\x01CD001"
}

/// A .cue -> the first FILE "x.bin" it names, beside it.
pub fn bin_from_cue(cue: &Path) -> Option<PathBuf> {
    let text = fs::read(cue).ok()?;
    let text = String::from_utf8_lossy(&text);
    for line in text.lines() {
        let t = line.trim_start();
        if t.len() >= 4 && t[..4].eq_ignore_ascii_case("FILE") {
            let rest = &t[4..];
            let a = rest.find('"')?;
            let b = rest[a + 1..].find('"')? + a + 1;
            let bin = cue.parent().unwrap_or(Path::new(".")).join(&rest[a + 1..b]);
            return bin.is_file().then_some(bin);
        }
    }
    None
}

pub fn has_ext(p: &Path, exts: &[&str]) -> bool {
    p.extension().and_then(|e| e.to_str()).is_some_and(|e| exts.iter().any(|x| x.eq_ignore_ascii_case(e)))
}

pub const IMAGE_EXTS: [&str; 6] = ["png", "jpg", "jpeg", "bmp", "gif", "webp"];

#[derive(Default, Debug)]
pub struct Scan {
    pub bin: Option<PathBuf>,
    size: u64,
    named: bool,
    raw: bool,
    pub image: Option<PathBuf>,
    image_score: u8,
    seen: usize,
}

/// The folder and two levels below: the best disc image (a raw-sized one first, then a name with CTR or Crash,
/// then the biggest; a cooked one only when nothing else is there, so the player is told why) and the best cover
/// picture (a "front" or "cover" one first).
pub fn scan_folder(dir: &Path, depth: u32, best: &mut Scan) {
    let Ok(entries) = fs::read_dir(dir) else { return };
    for entry in entries.flatten() {
        best.seen += 1;
        if best.seen > 4000 {
            return;
        }
        let path = entry.path();
        let Ok(meta) = entry.metadata() else { continue };
        if meta.is_dir() {
            if depth > 0 {
                scan_folder(&path, depth - 1, best);
            }
            continue;
        }
        let name = file_name(&path);
        let lower = name.to_ascii_lowercase();
        if has_ext(&path, &DISC_EXTS) {
            let size = meta.len();
            let named = lower.contains("ctr") || lower.starts_with("crash");
            let raw = size % SECTOR_RAW == 0;
            if size >= MIN_SIZE && (raw, named, size) > (best.raw, best.named, best.size) {
                best.bin = Some(path);
                best.size = size;
                best.named = named;
                best.raw = raw;
            }
        } else if has_ext(&path, &IMAGE_EXTS) {
            let score = if lower.contains("front") || lower.contains("cover") { 2 } else { 1 };
            if score > best.image_score {
                best.image = Some(path);
                best.image_score = score;
            }
        }
    }
}

/// What the player dropped or picked -> the disc it holds, and a cover picture found beside it.
pub fn choose(path: &Path) -> (DiscInfo, Option<PathBuf>) {
    let mut image = None;
    let bin = if path.is_dir() {
        let mut best = Scan::default();
        scan_folder(path, 2, &mut best);
        image = best.image;
        best.bin
    } else if has_ext(path, &["cue"]) {
        bin_from_cue(path)
    } else if path.is_file() {
        Some(path.to_path_buf())
    } else {
        None
    };
    match bin {
        Some(bin) => (analyze_bin(&bin), image),
        None => (
            DiscInfo {
                state: 3,
                title: "No disc image there".into(),
                detail: "Drop the folder holding your CTR disc image (.bin/.cue or .iso), or the file itself.".into(),
                ..Default::default()
            },
            image,
        ),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// One ISO 9660 directory record.
    fn record(lba: u32, size: u32, flags: u8, name: &[u8]) -> Vec<u8> {
        let len = 33 + name.len() + (name.len() + 1) % 2;
        let mut r = vec![0u8; len];
        r[0] = len as u8;
        r[2..6].copy_from_slice(&lba.to_le_bytes());
        r[10..14].copy_from_slice(&size.to_le_bytes());
        r[25] = flags;
        r[32] = name.len() as u8;
        r[33..33 + name.len()].copy_from_slice(name);
        r
    }

    fn put(data: &mut [u8], lba: u64, bytes: &[u8]) {
        let at = (lba * SECTOR_RAW + 24) as usize;
        data[at..at + bytes.len()].copy_from_slice(bytes);
    }

    /// A raw image laid out like a PlayStation disc: the volume descriptor at sector 16, the root directory at 18,
    /// SYSTEM.CNF (booting `id`) at 24 and that program at 25 ("PS-X EXE" when `program`). An empty `id`: no
    /// SYSTEM.CNF at all.
    fn disc_with(id: &str, sectors: u64, program: bool) -> Vec<u8> {
        let mut data = vec![0u8; (SECTOR_RAW * sectors) as usize];
        let s16 = (SECTOR_RAW * 16) as usize;
        data[s16..s16 + 12].copy_from_slice(&SYNC);
        let mut pvd = vec![0u8; 2048];
        pvd[0] = 1;
        pvd[1..6].copy_from_slice(b"CD001");
        pvd[6] = 1;
        pvd[156..190].copy_from_slice(&record(18, 2048, 2, b"\0"));
        put(&mut data, 16, &pvd);
        let mut dir = [record(18, 2048, 2, b"\0"), record(18, 2048, 2, b"\x01")].concat();
        if !id.is_empty() {
            let cnf = format!("BOOT = cdrom:\\{id};1\r\nTCB = 4\r\nEVENT = 10\r\n");
            dir.extend(record(24, cnf.len() as u32, 0, b"SYSTEM.CNF;1"));
            dir.extend(record(25, 2048, 0, format!("{id};1").as_bytes()));
            put(&mut data, 24, cnf.as_bytes());
            if program {
                put(&mut data, 25, b"PS-X EXE");
            }
        }
        put(&mut data, 18, &dir);
        data
    }

    fn image_with(id: &str, sectors: u64) -> Vec<u8> {
        disc_with(id, sectors, true)
    }

    #[test]
    fn reads_serial_numbers() {
        assert_eq!(serial_of("SCUS_944.26").as_deref(), Some("SCUS-94426"));
        assert_eq!(serial_of("SCES_021.05").as_deref(), Some("SCES-02105"));
        assert_eq!(serial_of("scps_454.70").as_deref(), Some("SCPS-45470"));
        assert_eq!(serial_of("PSX.EXE"), None);
        assert_eq!(serial_of("SCUS_944.2"), None);
        assert_eq!(boot_name(b"BOOT = cdrom:\\SCUS_944.26;1\r\nTCB = 4\r\n").as_deref(), Some("SCUS_944.26"));
        assert_eq!(boot_name(b"boot=cdrom0:SCUS_944.26;1").as_deref(), Some("SCUS_944.26"));
        assert_eq!(boot_name(b"BOOT = cdrom:\\EXE\\SCUS_944.26;1").as_deref(), Some("SCUS_944.26"));
        assert_eq!(boot_name(b"TCB = 4\r\nBOOTX = cdrom:\\SCUS_944.26;1"), None);
        // beard's list (2026-12-06): every one is CTR, only the NTSC-U one plays.
        for serial in ["SCUS-94426", "SCPS-45470", "SCPS-10118", "SCPS-91328", "SCPS-91230", "SCES-02105"] {
            assert!(ctr_release(serial).is_some(), "{serial}");
        }
        assert_eq!(ctr_release("SCES-02105"), Some("PAL"));
        assert_eq!(ctr_release("SLUS-00594"), None);
    }

    #[test]
    fn takes_only_ctr() {
        let dir = std::env::temp_dir().join(format!("ctr-launcher-serials-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let sectors = MIN_SIZE / SECTOR_RAW + 1;
        let try_disc = |name: &str, data: Vec<u8>| {
            let path = dir.join(name);
            fs::write(&path, data).unwrap();
            analyze_bin(&path)
        };
        assert_eq!(try_disc("usa.bin", image_with("SCUS_944.26", sectors)).state, 1);
        for (id, serial) in [("SCPS_101.18", "SCPS-10118"), ("SCPS_454.70", "SCPS-45470"), ("SCPS_912.30", "SCPS-91230"), ("SCPS_913.28", "SCPS-91328")] {
            let info = try_disc("jp.bin", image_with(id, sectors));
            assert_eq!((info.state, info.title.clone()), (3, format!("This is a Japanese release of CTR ({serial})")));
        }
        let other = try_disc("other.bin", image_with("SLUS_005.94", sectors));
        assert_eq!((other.state, other.title.as_str()), (3, "This disc is not Crash Team Racing"));
        assert!(other.detail.contains("SLUS-00594"), "{other:?}");
        // No SYSTEM.CNF: refused (it played as "region not read" before), even with the serial's name in its sectors.
        let mut unread = disc_with("", sectors, true);
        let fake = b"BOOT = cdrom:\\SCUS_944.26;1\r\n";
        let at = (SECTOR_RAW * 30) as usize;
        unread[at..at + fake.len()].copy_from_slice(fake);
        let unread = try_disc("unread.bin", unread);
        assert_eq!((unread.state, unread.title.as_str()), (3, "This disc's serial number couldn't be read"));
        // SYSTEM.CNF says SCUS-94426, but its program isn't there.
        let gone = try_disc("gone.bin", disc_with("SCUS_944.26", sectors, false));
        assert_eq!((gone.state, gone.title.as_str()), (3, "This copy of CTR is incomplete or changed"));
        assert!(!gone.playable());
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn reads_the_boot_name_and_region() {
        let dir = std::env::temp_dir().join(format!("ctr-launcher-disc-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(dir.join("sub")).unwrap();
        let sectors = MIN_SIZE / SECTOR_RAW + 1;
        fs::write(dir.join("sub").join("Crash Team Racing.bin"), image_with("SCUS_944.26", sectors)).unwrap();
        fs::write(dir.join("other.bin"), image_with("SCES_021.05", sectors)).unwrap();
        fs::write(dir.join("front.jpg"), b"x").unwrap();
        fs::write(dir.join("game.cue"), "FILE \"other.bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n").unwrap();

        let (info, image) = choose(&dir);
        assert_eq!(info.state, 1, "{info:?}");
        assert!(info.bin.ends_with("Crash Team Racing.bin"));
        assert_eq!(image.as_deref(), Some(dir.join("front.jpg").as_path()));

        let (pal, _) = choose(&dir.join("game.cue"));
        assert_eq!((pal.state, pal.title.as_str()), (3, "This is the PAL release of CTR (SCES-02105)"));

        fs::write(dir.join("small.bin"), b"tiny").unwrap();
        assert_eq!(choose(&dir.join("small.bin")).0.state, 3);
        assert_eq!(choose(&dir.join("missing")).0.title, "No disc image there");
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn takes_a_raw_iso_and_explains_a_cooked_one() {
        let dir = std::env::temp_dir().join(format!("ctr-launcher-iso-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        // Laid out like a download: the .iso two folders down, its raw 2352-byte sectors under an .iso name.
        let inner = dir.join("CTR - Crash Team Racing (USA) (ISO) - 1").join("CTR - Crash Team Racing (USA) (ISO)");
        fs::create_dir_all(&inner).unwrap();
        let iso = inner.join("CTR - Crash Team Racing (USA) (ISO).iso");
        fs::write(&iso, image_with("SCUS_944.26", MIN_SIZE / SECTOR_RAW + 1)).unwrap();
        assert_eq!(choose(&iso).0.state, 1);
        let (info, _) = choose(&dir);
        assert_eq!(info.state, 1, "{info:?}");
        assert!(info.bin.ends_with("(ISO).iso"));

        // A cooked copy: 2048-byte sectors, the volume descriptor right at sector 16.
        let cooked_dir = dir.join("cooked");
        fs::create_dir_all(&cooked_dir).unwrap();
        let mut data = vec![0u8; (MIN_SIZE / SECTOR_COOKED * SECTOR_COOKED + SECTOR_COOKED * 4) as usize];
        if data.len() as u64 % SECTOR_RAW == 0 {
            data.extend_from_slice(&[0u8; SECTOR_COOKED as usize]);
        }
        let at = (SECTOR_COOKED * 16) as usize;
        data[at..at + 6].copy_from_slice(b"\x01CD001");
        fs::write(cooked_dir.join("ctr.iso"), &data).unwrap();
        let (cooked, _) = choose(&cooked_dir);
        assert_eq!(cooked.state, 3);
        assert!(cooked.title.contains("2048-byte sectors"), "{cooked:?}");
        // Beside a raw image, the raw one is taken.
        fs::copy(&iso, cooked_dir.join("zz.bin")).unwrap();
        assert_eq!(choose(&cooked_dir).0.state, 1);
        let _ = fs::remove_dir_all(&dir);
    }
}

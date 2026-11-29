//! HD text's letters for the launcher's own menus: the game writes its big font's letters, rebuilt smooth from the
//! player's disc, to fonts\hd\0\ (platform/native_font.c: <hex byte>.png and letters.ini); the window draws its
//! lettering with them once they are there. They come from the player's disc, so they never leave this PC.

use std::path::{Path, PathBuf};

use serde::Serialize;

/// The game's font the menus use: its big one.
pub const MENU_FONT: u32 = 0;
/// A letter file bigger than this is not read (the biggest the game writes is well under it).
const MAX_PNG: u64 = 1 << 20;

#[derive(Serialize, Clone, Debug, PartialEq)]
pub struct HdLetter {
    /// the byte the game draws it for (ASCII)
    pub c: u32,
    /// how far the next letter starts, in game pixels
    pub advance: i32,
    /// the line's height, in game pixels
    pub height: i32,
    /// the letter's texels across and down (its PNG is (w + 2 margin) * scale pixels across)
    pub w: i32,
    pub h: i32,
    /// the PNG, as a data URL
    pub url: String,
}

#[derive(Serialize, Clone, Debug, PartialEq)]
pub struct HdFont {
    pub scale: i32,
    pub margin: i32,
    pub letters: Vec<HdLetter>,
}

pub fn font_dir(fonts_dir: &Path, font: u32) -> PathBuf {
    fonts_dir.join("hd").join(font.to_string())
}

/// A key that changes when the game writes its letters again, so the window asks for them only then; empty with none.
pub fn key(fonts_dir: &Path) -> String {
    let list = font_dir(fonts_dir, MENU_FONT).join("letters.ini");
    match std::fs::metadata(&list) {
        Ok(m) => {
            let t = m.modified().ok().and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()).map(|d| d.as_millis());
            format!("{}|{}", m.len(), t.unwrap_or(0))
        }
        Err(_) => String::new(),
    }
}

fn is_png(bytes: &[u8]) -> bool {
    bytes.starts_with(&[0x89, b'P', b'N', b'G', b'\r', b'\n', 0x1a, b'\n'])
}

/// letters.ini's lines: "41 = advance height w h" under [letters], scale and margin under [font].
pub fn read(fonts_dir: &Path, font: u32) -> Option<HdFont> {
    use base64::Engine;
    let dir = font_dir(fonts_dir, font);
    let text = std::fs::read_to_string(dir.join("letters.ini")).ok()?;
    let (mut scale, mut margin) = (0, 0);
    let mut section = String::new();
    let mut letters = Vec::new();
    for line in text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with(';') || line.starts_with('#') {
            continue;
        }
        if line.starts_with('[') && line.ends_with(']') {
            section = line[1..line.len() - 1].trim().to_ascii_lowercase();
            continue;
        }
        let Some((k, v)) = line.split_once('=') else { continue };
        let (k, v) = (k.trim(), v.trim());
        match section.as_str() {
            "font" => match k {
                "scale" => scale = v.parse().unwrap_or(0),
                "margin" => margin = v.parse().unwrap_or(0),
                _ => {}
            },
            "letters" => {
                let Ok(c) = u32::from_str_radix(k, 16) else { continue };
                let n: Vec<i32> = v.split_whitespace().filter_map(|x| x.parse().ok()).collect();
                if c > 0xff || n.len() != 4 || n.iter().any(|&x| x <= 0 || x > 256) {
                    continue;
                }
                let png = dir.join(format!("{c:02x}.png"));
                if std::fs::metadata(&png).map(|m| m.len() > MAX_PNG).unwrap_or(true) {
                    continue;
                }
                let Ok(bytes) = std::fs::read(&png) else { continue };
                if !is_png(&bytes) {
                    continue;
                }
                letters.push(HdLetter {
                    c,
                    advance: n[0],
                    height: n[1],
                    w: n[2],
                    h: n[3],
                    url: format!("data:image/png;base64,{}", base64::engine::general_purpose::STANDARD.encode(&bytes)),
                });
            }
            _ => {}
        }
    }
    if scale <= 0 || margin < 0 || letters.is_empty() {
        return None;
    }
    Some(HdFont { scale, margin, letters })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_the_letters_the_game_wrote() {
        let root = std::env::temp_dir().join(format!("ctr-hdtext-test-{}", std::process::id()));
        let dir = font_dir(&root, MENU_FONT);
        std::fs::create_dir_all(&dir).unwrap();
        assert_eq!(key(&root), "");
        assert_eq!(read(&root, MENU_FONT), None);
        let png = [0x89, b'P', b'N', b'G', b'\r', b'\n', 0x1a, b'\n', 0, 0];
        std::fs::write(dir.join("41.png"), png).unwrap();
        std::fs::write(dir.join("42.png"), b"not a png").unwrap();
        std::fs::write(
            dir.join("letters.ini"),
            "; written by the game\n[font]\nscale = 8\nmargin = 1\n[letters]\n41 = 12 16 11 14\n42 = 12 16 11 14\n43 = 12 16 11 14\nzz = 1 2 3 4\n",
        )
        .unwrap();
        let font = read(&root, MENU_FONT).unwrap();
        assert_eq!((font.scale, font.margin), (8, 1));
        // B's file is no PNG and C has none: only A
        assert_eq!(font.letters.len(), 1);
        assert_eq!((font.letters[0].c, font.letters[0].advance, font.letters[0].w), (0x41, 12, 11));
        assert!(font.letters[0].url.starts_with("data:image/png;base64,"));
        assert_ne!(key(&root), "");
        let _ = std::fs::remove_dir_all(&root);
    }
}

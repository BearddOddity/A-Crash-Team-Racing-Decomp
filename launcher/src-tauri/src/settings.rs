//! The game's settings, as ctr_native.ini holds them (platform/native_config.c reads the same keys and words).

use serde::{Deserialize, Serialize};

use crate::ini::Ini;

pub const UPSCALE: [&str; 3] = ["sharp", "smooth", "fsr"];
pub const SHARPNESS: [&str; 3] = ["low", "medium", "high"];
pub const ANTIALIASING: [&str; 2] = ["off", "fxaa"];
pub const CRT: [&str; 4] = ["off", "scanlines", "curved", "true"];
pub const DITHER: [&str; 3] = ["off", "ps1", "fine"];
/// How far the level keeps its sharp textures, [graphics] texture_distance: the PS1's, twice, four times.
pub const TEXTURE_DISTANCE: [&str; 3] = ["ps1", "2x", "4x"];

/// The PlayStation buttons a binding names, in the game's order (g_nativeConfigBindNames): [input] key_<b>, pad_<b>.
pub const BINDS: [&str; 16] =
    ["cross", "square", "circle", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select", "up", "down", "left", "right"];
/// The game's built-in keys (platform/native_input.c), as SDL names them.
pub const DEFAULT_KEYS: [&str; 16] = [
    "C", "X", "V", "Z", "Left Shift", "Right Shift", "Left Ctrl", "Right Ctrl", "[", "]", "Return", "Space", "Up", "Down",
    "Left", "Right",
];
/// The game's built-in pad buttons, by where they sit.
pub const DEFAULT_PAD: [&str; 16] = [
    "south", "west", "east", "north", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "leftstick",
    "rightstick", "start", "back", "dpup", "dpdown", "dpleft", "dpright",
];
/// Every pad binding the game reads (platform/native_input.c NativeInput_ParsePadBind), "none" for nothing.
pub const PAD_NAMES: [&str; 32] = [
    "south", "east", "west", "north", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "leftstick",
    "rightstick", "back", "start", "guide", "dpup", "dpdown", "dpleft", "dpright", "misc1", "leftpaddle1",
    "rightpaddle1", "leftpaddle2", "rightpaddle2", "touchpad", "-leftx", "+leftx", "-lefty", "+lefty", "-rightx",
    "+rightx", "-righty", "+righty", "none",
];

/// A key binding the game can be handed: an SDL key name or "Mouse ..." (the launcher's page writes those), or
/// "none"; nothing the ini line could break on. The game itself says when a name is no key.
pub fn is_key_bind(v: &str) -> bool {
    !v.is_empty() && v.len() < 32 && v.chars().all(|c| (' '..='~').contains(&c) && c != ';' && c != '#') && v.trim() == v
}

fn pad_bind(v: &str) -> Option<&'static str> {
    PAD_NAMES.iter().find(|n| n.eq_ignore_ascii_case(v.trim())).copied()
}

#[derive(Serialize, Clone, Copy, Debug, PartialEq)]
pub struct Resolution {
    pub w: i32,
    pub h: i32,
    pub aspect: &'static str,
}

pub const RESOLUTIONS: [Resolution; 10] = [
    Resolution { w: 1280, h: 800, aspect: "16:10" },
    Resolution { w: 1280, h: 960, aspect: "4:3" },
    Resolution { w: 1366, h: 768, aspect: "16:9" },
    Resolution { w: 1440, h: 900, aspect: "16:10" },
    Resolution { w: 1600, h: 900, aspect: "16:9" },
    Resolution { w: 1680, h: 1050, aspect: "16:10" },
    Resolution { w: 1920, h: 1080, aspect: "16:9" },
    Resolution { w: 1920, h: 1200, aspect: "16:10" },
    Resolution { w: 2560, h: 1080, aspect: "21:9" },
    Resolution { w: 2560, h: 1440, aspect: "16:9" },
];

/// The game's own limit (NATIVE_CONFIG_MAX_RENDER_SCALE).
pub const MAX_RENDER_SCALE: i32 = 8;

/// The race camera's field of view in degrees (NATIVE_CONFIG_FOV_*): the PS1's 90 by default.
pub const FOV: (i32, i32, i32) = (60, 120, 90);
/// The race camera's distance behind the kart in percent (NATIVE_CONFIG_CAMERA_DISTANCE_*).
pub const CAMERA_DISTANCE: (i32, i32, i32) = (50, 200, 100);

#[derive(Serialize, Deserialize, Clone, Debug, PartialEq)]
pub struct Settings {
    pub width: i32,
    pub height: i32,
    pub fullscreen: bool,
    pub widescreen: bool,
    /// With widescreen: the 3D sees more to the sides; false stretches the 4:3 picture.
    pub true_widescreen: bool,
    /// with true widescreen: the HUD keeps its shape, each piece in its corner (or stretches with the picture)
    pub hud_widescreen: bool,
    pub vsync: bool,
    /// Frames a second, [video] frame_rate: 30 (the PlayStation's) or 60 (an in-between picture, the game still at 30).
    pub frame_rate: u32,
    pub intscale: bool,
    pub upscale: usize,
    pub sharpness: usize,
    pub aa: usize,
    pub crt: usize,
    pub brightness: i32,
    pub texfilter: bool,
    pub dither: usize,
    /// How far the level keeps its sharp textures: 0 the PS1's distances, 1 twice, 2 four times as far.
    pub texture_distance: usize,
    /// The 3D's points where the 3D puts them, not rounded to whole pixels (no vertex wobble).
    pub precise_vertices: bool,
    /// Textures laid on in perspective (no texture warping).
    pub perspective_textures: bool,
    /// Skins' HD models (model_hd.glb) drawn where a skin has one.
    pub hd_skins: bool,
    /// Internal resolution: the 3D drawn at the PlayStation's size times this, 1 (its own) to 8.
    pub renderscale: i32,
    pub keyboard: bool,
    pub controller: bool,
    pub xbox: bool,
    pub playstation: bool,
    /// Pads SDL has no layout for (generic USB pads, sticks, wheels) get a standard one.
    pub other: bool,
    pub vibration: bool,
    /// Opt-in: in menus ○ (B) goes back and only ✕ (A) confirms. Off: the PS1's menus.
    #[serde(default)]
    pub menu_circle_back: bool,
    /// Keyboard and mouse bindings, one per BINDS button: an SDL key name, "Mouse Left" .. "Mouse X2", or "none".
    #[serde(default)]
    pub keys: Vec<String>,
    /// Pad bindings, one per BINDS button: one of PAD_NAMES.
    #[serde(default)]
    pub pad: Vec<String>,
    pub fov: i32,
    pub camera_distance: i32,
    /// Mods the game reads, folder names under the data folder's mods\, in order (a later one wins).
    pub mods: Vec<String>,
    /// Skins put on their racers, folder names under mods\ (mod.ini kind = skin), in order (a later one wins).
    pub skins: Vec<String>,
    /// Costumes on the character select screen: L1 / R1 tries on every skin found for the highlighted racer.
    pub costume_pick: bool,
    /// HD text: the game's own letters rebuilt smooth at a high resolution (platform/native_font.c).
    #[serde(default)]
    pub hd_text: bool,
    /// HD assets: the HUD's art (portraits, place numbers, icons) rebuilt the same way, apart from HD text.
    #[serde(default)]
    pub hd_assets: bool,
    pub hud_overlay: bool,
    /// HD text's guide font: a TrueType / OpenType file in the data folder's fonts\ whose curves the rebuilt letters
    /// take where they match (the player's own); empty = each letter's own shape.
    #[serde(default)]
    pub font: String,
    /// Extras, off unless the player turns them on: [extras] in ctr_native.ini (platform/native_extras.c).
    pub skip_intro: bool,
    pub unlock_all: bool,
    /// QUIT at the foot of the game's main menu: on unless the player turns it off.
    pub quit_in_menu: bool,
    /// The launcher's own: the Cheats tab is there only while this is on (the game never reads it).
    pub show_cheats: bool,
    pub cheat_wumpa: bool,
    pub cheat_masks: bool,
    pub cheat_turbos: bool,
    pub cheat_bombs: bool,
    pub cheat_invisible: bool,
    pub cheat_engine: bool,
    pub cheat_icy: bool,
    pub cheat_turbo_pads: bool,
    pub cheat_turbo_count: bool,
    pub cheat_one_lap: bool,
    pub cheat_super_hard: bool,
    pub cheat_hard_adventure: bool,
}

/// The biggest windowed size that fits the screen's work area with its title bar, not 21:9 or 4:3.
pub fn default_resolution(work_w: i32, work_h: i32) -> (i32, i32) {
    RESOLUTIONS
        .iter()
        .rev()
        .find(|r| r.w <= work_w && r.h + 40 <= work_h && r.aspect != "21:9" && r.aspect != "4:3")
        .map(|r| (r.w, r.h))
        .unwrap_or((RESOLUTIONS[0].w, RESOLUTIONS[0].h))
}

/// A mod is a folder right under mods\: no path, nothing the game's list splits on.
pub fn is_mod_name(name: &str) -> bool {
    !name.is_empty()
        && name != "."
        && !name.contains("..")
        && !name.chars().any(|c| matches!(c, '/' | '\\' | ':' | ',' | ';' | '#' | '\r' | '\n'))
}

/// A font is a .ttf, .otf or .ttc file right under fonts\: no path.
/// The guide font built into the game: Crash-a-Like's traced letters (platform/native_font_traced.inc).
pub const BUILT_IN_FONT: &str = "crash-a-like";

pub fn is_font_name(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    is_mod_name(name) && [".ttf", ".otf", ".ttc"].iter().any(|ext| lower.ends_with(ext) && lower.len() > ext.len())
}

/// The font files under `dir`, sorted by name.
pub fn find_fonts(dir: &std::path::Path) -> Vec<String> {
    let Ok(entries) = std::fs::read_dir(dir) else { return Vec::new() };
    let mut fonts: Vec<String> = entries
        .flatten()
        .filter(|e| e.path().is_file())
        .filter_map(|e| e.file_name().into_string().ok())
        .filter(|n| is_font_name(n))
        .collect();
    fonts.sort_by_key(|n| n.to_lowercase());
    fonts
}

/// Where the game finds the font named in [graphics] font.
pub fn write_fonts_folder(ini: &mut Ini, dir: &std::path::Path) {
    ini.set("graphics", "fonts_dir", &dir.display().to_string());
}

/// The 16 racers a skin can dress, by the game's own names (platform/native_skins.c), in its order.
pub const CHARACTERS: [&str; 16] = [
    "crash", "cortex", "tiny", "coco", "ngin", "dingo", "polar", "pura", "pinstripe", "papu", "roo", "joe", "ntropy",
    "pen", "fake", "oxide",
];

/// A skin folder found under mods\: a racer's model in place of the disc's, while it is turned on.
#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct Skin {
    /// the folder's name, as [mods] skins lists it
    pub folder: String,
    /// the racer it dresses, one of CHARACTERS
    pub character: String,
    /// mod.ini's name, else the folder's
    pub name: String,
}

/// mod.ini's kind, character and name, lowercased but the name.
fn read_mod_ini(dir: &std::path::Path, folder: &str) -> Option<(String, String, String)> {
    let text = std::fs::read_to_string(dir.join(folder).join("mod.ini")).ok()?;
    let (mut kind, mut character, mut name) = (String::new(), String::new(), String::new());
    for line in text.lines() {
        let line = line.trim();
        if line.starts_with(';') || line.starts_with('#') {
            continue;
        }
        let Some((k, v)) = line.split_once('=') else { continue };
        let v = v.trim().to_string();
        match k.trim().to_ascii_lowercase().as_str() {
            "kind" => kind = v.to_ascii_lowercase(),
            "character" => character = v.to_ascii_lowercase(),
            "name" => name = v,
            _ => {}
        }
    }
    Some((kind, character, name))
}

fn is_skin_kind(kind: &str) -> bool {
    kind == "skin" || kind == "costume"
}

/// mod.ini's skin: kind = skin (or costume), character = one of CHARACTERS.
fn read_skin(dir: &std::path::Path, folder: &str) -> Option<Skin> {
    let (kind, character, name) = read_mod_ini(dir, folder)?;
    if !is_skin_kind(&kind) || !CHARACTERS.contains(&character.as_str()) {
        return None;
    }
    Some(Skin { folder: folder.to_string(), character, name: if name.is_empty() { folder.to_string() } else { name } })
}

fn mod_folders(dir: &std::path::Path) -> Vec<String> {
    let Ok(entries) = std::fs::read_dir(dir) else { return Vec::new() };
    let mut mods: Vec<String> = entries
        .flatten()
        .filter(|e| e.path().is_dir())
        .filter_map(|e| e.file_name().into_string().ok())
        .filter(|n| is_mod_name(n))
        .collect();
    mods.sort_by_key(|n| n.to_lowercase());
    mods
}

/// The mod folders under `dir` that replace the disc's files (no skin, a broken one either), sorted.
pub fn find_mods(dir: &std::path::Path) -> Vec<String> {
    mod_folders(dir).into_iter().filter(|m| !read_mod_ini(dir, m).is_some_and(|(kind, _, _)| is_skin_kind(&kind))).collect()
}

/// Where the game finds the mods, and the costumes it offers on the select screen: every skin found there now,
/// when the player turned the costume pick on, else none.
pub fn write_mods_folder(ini: &mut Ini, s: &Settings, dir: &std::path::Path) {
    ini.set("mods", "mods_dir", &dir.display().to_string());
    let costumes: Vec<String> =
        if s.costume_pick { find_skins(dir).into_iter().map(|k| k.folder).collect() } else { Vec::new() };
    ini.set("mods", "costumes", &costumes.join(", "));
}

/// The skin folders under `dir`, sorted by racer (the game's order), then by name.
pub fn find_skins(dir: &std::path::Path) -> Vec<Skin> {
    let mut skins: Vec<Skin> = mod_folders(dir).iter().filter_map(|m| read_skin(dir, m)).collect();
    skins.sort_by_key(|s| (CHARACTERS.iter().position(|c| *c == s.character), s.name.to_lowercase()));
    skins
}

fn choice(ini: &Ini, section: &str, key: &str, words: &[&str], default: usize) -> usize {
    ini.get(section, key)
        .and_then(|v| words.iter().position(|w| w.eq_ignore_ascii_case(v.trim())))
        .unwrap_or(default)
}

impl Settings {
    /// Any of the twelve cheats on.
    pub fn any_cheat(&self) -> bool {
        self.cheat_wumpa
            || self.cheat_masks
            || self.cheat_turbos
            || self.cheat_bombs
            || self.cheat_invisible
            || self.cheat_engine
            || self.cheat_icy
            || self.cheat_turbo_pads
            || self.cheat_turbo_count
            || self.cheat_one_lap
            || self.cheat_super_hard
            || self.cheat_hard_adventure
    }

    pub fn load(ini: &Ini, default: (i32, i32)) -> Settings {
        let mut s = Settings {
            width: ini.get_int("video", "width", default.0 as i64) as i32,
            height: ini.get_int("video", "height", default.1 as i64) as i32,
            fullscreen: ini.get_bool("video", "fullscreen", false),
            widescreen: ini.get_bool("video", "widescreen", true),
            true_widescreen: ini.get_bool("video", "true_widescreen", true),
            hud_widescreen: ini.get_bool("video", "hud_widescreen", true),
            vsync: ini.get_bool("video", "vsync", true),
            frame_rate: if ini.get_int("video", "frame_rate", 30) >= 60 { 60 } else { 30 },
            intscale: ini.get_bool("graphics", "integer_scale", false),
            upscale: choice(ini, "graphics", "upscale", &UPSCALE, 0),
            sharpness: choice(ini, "graphics", "sharpness", &SHARPNESS, 1),
            aa: choice(ini, "graphics", "antialiasing", &ANTIALIASING, 0),
            crt: choice(ini, "graphics", "crt", &CRT, 0),
            brightness: ini.get_int("graphics", "brightness", 0) as i32,
            texfilter: ini.get_bool("graphics", "texture_filter", false),
            dither: choice(ini, "graphics", "dither", &DITHER, 1),
            texture_distance: choice(ini, "graphics", "texture_distance", &TEXTURE_DISTANCE, 0),
            precise_vertices: ini.get_bool("graphics", "precise_vertices", true),
            perspective_textures: ini.get_bool("graphics", "perspective_textures", true),
            hd_skins: ini.get_bool("graphics", "hd_skins", false),
            renderscale: match ini.get("graphics", "render_scale") {
                Some(v) if v.trim().eq_ignore_ascii_case("native") => 0,
                _ => ini.get_int("graphics", "render_scale", 1) as i32,
            },
            keyboard: ini.get_bool("input", "keyboard", true),
            controller: ini.get_bool("input", "controller", true),
            xbox: ini.get_bool("input", "xbox", true),
            playstation: ini.get_bool("input", "playstation", true),
            other: ini.get_bool("input", "other", true),
            vibration: ini.get_bool("input", "vibration", true),
            menu_circle_back: ini.get_bool("input", "menu_circle_back", false),
            keys: BINDS
                .iter()
                .enumerate()
                .map(|(i, b)| ini.get("input", &format!("key_{b}")).map(|v| v.trim().to_string()).unwrap_or(DEFAULT_KEYS[i].into()))
                .collect(),
            pad: BINDS
                .iter()
                .enumerate()
                .map(|(i, b)| ini.get("input", &format!("pad_{b}")).map(|v| v.trim().to_string()).unwrap_or(DEFAULT_PAD[i].into()))
                .collect(),
            fov: ini.get_int("camera", "fov", FOV.2 as i64) as i32,
            camera_distance: ini.get_int("camera", "camera_distance", CAMERA_DISTANCE.2 as i64) as i32,
            mods: ini
                .get("mods", "mods")
                .map(|v| v.split(',').map(|m| m.trim().to_string()).filter(|m| is_mod_name(m)).collect())
                .unwrap_or_default(),
            skins: ini
                .get("mods", "skins")
                .map(|v| v.split(',').map(|m| m.trim().to_string()).filter(|m| is_mod_name(m)).collect())
                .unwrap_or_default(),
            costume_pick: ini.get_bool("mods", "costume_pick", false),
            hd_text: ini.get_bool("graphics", "hd_text", false),
            hd_assets: ini.get_bool("graphics", "hd_assets", false),
            hud_overlay: ini.get_bool("graphics", "hud_overlay", false),
            font: ini.get("graphics", "font").map(|v| v.trim().to_string()).unwrap_or_default(),
            skip_intro: ini.get_bool("extras", "skip_intro", false),
            unlock_all: ini.get_bool("extras", "unlock_all", false),
            quit_in_menu: ini.get_bool("extras", "quit_in_menu", true),
            show_cheats: false,
            cheat_wumpa: ini.get_bool("extras", "cheat_wumpa", false),
            cheat_masks: ini.get_bool("extras", "cheat_masks", false),
            cheat_turbos: ini.get_bool("extras", "cheat_turbos", false),
            cheat_bombs: ini.get_bool("extras", "cheat_bombs", false),
            cheat_invisible: ini.get_bool("extras", "cheat_invisible", false),
            cheat_engine: ini.get_bool("extras", "cheat_engine", false),
            cheat_icy: ini.get_bool("extras", "cheat_icy", false),
            cheat_turbo_pads: ini.get_bool("extras", "cheat_turbo_pads", false),
            cheat_turbo_count: ini.get_bool("extras", "cheat_turbo_count", false),
            cheat_one_lap: ini.get_bool("extras", "cheat_one_lap", false),
            cheat_super_hard: ini.get_bool("extras", "cheat_super_hard", false),
            cheat_hard_adventure: ini.get_bool("extras", "cheat_hard_adventure", false),
        };
        s.show_cheats = ini.get_bool("extras", "show_cheats", s.any_cheat());
        if s.width < 320 || s.height < 240 {
            s.width = default.0;
            s.height = default.1;
        }
        s.tidy();
        s
    }

    /// Values a hand edit or an old file could hold, put back in range; something always drives the kart.
    pub fn tidy(&mut self) {
        if !self.show_cheats {
            // A folded-away Cheats tab is no cheats: nothing the player can't see changes their race.
            self.cheat_wumpa = false;
            self.cheat_masks = false;
            self.cheat_turbos = false;
            self.cheat_bombs = false;
            self.cheat_invisible = false;
            self.cheat_engine = false;
            self.cheat_icy = false;
            self.cheat_turbo_pads = false;
            self.cheat_turbo_count = false;
            self.cheat_one_lap = false;
            self.cheat_super_hard = false;
            self.cheat_hard_adventure = false;
        }
        if self.upscale >= UPSCALE.len() {
            self.upscale = 0;
        }
        if self.sharpness >= SHARPNESS.len() {
            self.sharpness = 1;
        }
        if self.aa >= ANTIALIASING.len() {
            self.aa = 0;
        }
        if self.crt >= CRT.len() {
            self.crt = 0;
        }
        self.frame_rate = if self.frame_rate >= 60 { 60 } else { 30 };
        if self.dither >= DITHER.len() {
            self.dither = 1;
        }
        if self.texture_distance >= TEXTURE_DISTANCE.len() {
            self.texture_distance = 0;
        }
        if !(-2..=2).contains(&self.brightness) {
            self.brightness = 0;
        }
        // 0 = native: the screen's own size.
        if self.renderscale != 0 {
            self.renderscale = self.renderscale.clamp(1, MAX_RENDER_SCALE);
        }
        self.fov = self.fov.clamp(FOV.0, FOV.1);
        self.camera_distance = self.camera_distance.clamp(CAMERA_DISTANCE.0, CAMERA_DISTANCE.1);
        if self.width < 320 || self.height < 240 {
            self.width = RESOLUTIONS[0].w;
            self.height = RESOLUTIONS[0].h;
        }
        self.mods.retain(|m| is_mod_name(m));
        let mut seen = std::collections::HashSet::new();
        self.mods.retain(|m| seen.insert(m.to_lowercase()));
        self.skins.retain(|m| is_mod_name(m));
        let mut seen = std::collections::HashSet::new();
        self.skins.retain(|m| seen.insert(m.to_lowercase()));
        if !self.font.is_empty() && self.font != BUILT_IN_FONT && !is_font_name(&self.font) {
            self.font.clear();
        }
        if !self.keyboard && !self.controller {
            self.keyboard = true;
        }
        // The pad-family switches left the menu (beard 2026-12-05): every pad is opened, so none stays off unseen.
        self.xbox = true;
        self.playstation = true;
        self.other = true;
        // Widescreen is ON or OFF (beard 2026-12-05): ON is true widescreen with the HUD in shape; stretched is gone.
        self.true_widescreen = true;
        self.hud_widescreen = true;
        self.keys.resize(BINDS.len(), String::new());
        for (i, k) in self.keys.iter_mut().enumerate() {
            if !is_key_bind(k) {
                *k = DEFAULT_KEYS[i].into();
            }
        }
        self.pad.resize(BINDS.len(), String::new());
        for (i, p) in self.pad.iter_mut().enumerate() {
            *p = pad_bind(p).unwrap_or(DEFAULT_PAD[i]).into();
        }
    }

    pub fn save(&self, ini: &mut Ini) {
        let b = |v: bool| if v { "1" } else { "0" };
        ini.set("video", "width", &self.width.to_string());
        ini.set("video", "height", &self.height.to_string());
        ini.set("video", "fullscreen", b(self.fullscreen));
        ini.set("video", "widescreen", b(self.widescreen));
        ini.set("video", "true_widescreen", b(self.true_widescreen));
        ini.set("video", "hud_widescreen", b(self.hud_widescreen));
        ini.set("input", "keyboard", b(self.keyboard));
        ini.set("input", "controller", b(self.controller));
        ini.set("input", "xbox", b(self.xbox));
        ini.set("input", "playstation", b(self.playstation));
        ini.set("input", "other", b(self.other));
        ini.set("input", "vibration", b(self.vibration));
        ini.set("input", "menu_circle_back", b(self.menu_circle_back));
        for (i, name) in BINDS.iter().enumerate() {
            ini.set("input", &format!("key_{name}"), self.keys.get(i).map_or(DEFAULT_KEYS[i], |k| k.as_str()));
            ini.set("input", &format!("pad_{name}"), self.pad.get(i).map_or(DEFAULT_PAD[i], |p| p.as_str()));
        }
        ini.set("video", "vsync", b(self.vsync));
        ini.set("video", "frame_rate", if self.frame_rate >= 60 { "60" } else { "30" });
        ini.set("graphics", "upscale", UPSCALE[self.upscale]);
        ini.set("graphics", "sharpness", SHARPNESS[self.sharpness]);
        ini.set("graphics", "antialiasing", ANTIALIASING[self.aa]);
        ini.set("graphics", "crt", CRT[self.crt]);
        ini.set("graphics", "brightness", &self.brightness.to_string());
        ini.set("graphics", "texture_filter", b(self.texfilter));
        ini.set("graphics", "dither", DITHER[self.dither]);
        ini.set("graphics", "texture_distance", TEXTURE_DISTANCE[self.texture_distance]);
        ini.set("graphics", "precise_vertices", b(self.precise_vertices));
        ini.set("graphics", "perspective_textures", b(self.perspective_textures));
        ini.set("graphics", "hd_skins", b(self.hd_skins));
        ini.set("graphics", "integer_scale", b(self.intscale));
        ini.set("graphics", "hd_text", b(self.hd_text));
        ini.set("graphics", "hd_assets", b(self.hd_assets));
        ini.set("graphics", "hud_overlay", b(self.hud_overlay));
        ini.set("graphics", "font", &self.font);
        let scale = if self.renderscale == 0 { "native".to_string() } else { self.renderscale.to_string() };
        ini.set("graphics", "render_scale", &scale);
        ini.set("camera", "fov", &self.fov.to_string());
        ini.set("camera", "camera_distance", &self.camera_distance.to_string());
        ini.set("mods", "mods", &self.mods.join(", "));
        ini.set("mods", "skins", &self.skins.join(", "));
        ini.set("mods", "costume_pick", b(self.costume_pick));
        ini.set("extras", "skip_intro", b(self.skip_intro));
        ini.set("extras", "unlock_all", b(self.unlock_all));
        ini.set("extras", "quit_in_menu", b(self.quit_in_menu));
        ini.set("extras", "show_cheats", b(self.show_cheats));
        ini.set("extras", "cheat_wumpa", b(self.cheat_wumpa));
        ini.set("extras", "cheat_masks", b(self.cheat_masks));
        ini.set("extras", "cheat_turbos", b(self.cheat_turbos));
        ini.set("extras", "cheat_bombs", b(self.cheat_bombs));
        ini.set("extras", "cheat_invisible", b(self.cheat_invisible));
        ini.set("extras", "cheat_engine", b(self.cheat_engine));
        ini.set("extras", "cheat_icy", b(self.cheat_icy));
        ini.set("extras", "cheat_turbo_pads", b(self.cheat_turbo_pads));
        ini.set("extras", "cheat_turbo_count", b(self.cheat_turbo_count));
        ini.set("extras", "cheat_one_lap", b(self.cheat_one_lap));
        ini.set("extras", "cheat_super_hard", b(self.cheat_super_hard));
        ini.set("extras", "cheat_hard_adventure", b(self.cheat_hard_adventure));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trip_and_defaults() {
        let ini = Ini::parse("");
        let mut s = Settings::load(&ini, (1920, 1080));
        assert_eq!((s.width, s.height, s.widescreen, s.sharpness), (1920, 1080, true, 1));
        s.upscale = 2;
        s.crt = 2;
        s.brightness = -1;
        s.renderscale = 12; // a hand edit past the game's limit
        s.keyboard = false;
        s.controller = false;
        s.tidy();
        assert!(s.keyboard);
        assert_eq!(s.renderscale, 8);
        let mut out = Ini::parse("[graphics]\n; kept\n");
        s.save(&mut out);
        assert_eq!(out.get("graphics", "upscale").as_deref(), Some("fsr"));
        assert_eq!(out.get("graphics", "crt").as_deref(), Some("curved"));
        assert_eq!(out.get("graphics", "render_scale").as_deref(), Some("8"));
        assert!(out.text().contains("; kept"));
        assert_eq!(out.get("extras", "unlock_all").as_deref(), Some("0"));
        assert_eq!(out.get("extras", "quit_in_menu").as_deref(), Some("1"));
        assert_eq!(out.get("camera", "fov").as_deref(), Some("90"));
        assert_eq!(out.get("video", "frame_rate").as_deref(), Some("30"));
        s.frame_rate = 144; // a hand edit: one of the two rates
        s.tidy();
        assert_eq!(s.frame_rate, 60);
        s.skip_intro = true;
        s.fov = 300; // a hand edit past the end
        s.tidy();
        assert_eq!(s.fov, 120);
        s.show_cheats = true;
        s.cheat_one_lap = true;
        assert!(s.precise_vertices && s.perspective_textures && !s.hd_skins);
        assert_eq!(out.get("graphics", "texture_distance").as_deref(), Some("ps1"));
        s.precise_vertices = false;
        s.texture_distance = 2;
        s.save(&mut out);
        assert_eq!(out.get("graphics", "texture_distance").as_deref(), Some("4x"));
        assert_eq!(out.get("extras", "skip_intro").as_deref(), Some("1"));
        assert_eq!(out.get("graphics", "precise_vertices").as_deref(), Some("0"));
        assert_eq!(out.get("graphics", "perspective_textures").as_deref(), Some("1"));
        assert_eq!(out.get("extras", "cheat_one_lap").as_deref(), Some("1"));
        assert_eq!(out.get("video", "frame_rate").as_deref(), Some("60"));
        assert_eq!(Settings::load(&out, (1, 1)), s);
    }

    #[test]
    fn cheats_hide_behind_their_toggle() {
        // An ini from before the toggle with a cheat on keeps it shown and on.
        let s = Settings::load(&Ini::parse("[extras]\ncheat_icy = 1\n"), (1920, 1080));
        assert!(s.show_cheats && s.cheat_icy);
        // None on: hidden.
        let s = Settings::load(&Ini::parse("[extras]\nunlock_all = 1\n"), (1920, 1080));
        assert!(!s.show_cheats);
        // Hidden by hand with one on: hidden means off.
        let mut s = Settings::load(&Ini::parse("[extras]\nshow_cheats = 0\ncheat_icy = 1\n"), (1920, 1080));
        assert!(!s.show_cheats && !s.cheat_icy);
        s.show_cheats = true;
        s.cheat_one_lap = true;
        s.tidy();
        let mut out = Ini::parse("");
        s.save(&mut out);
        assert_eq!(out.get("extras", "show_cheats").as_deref(), Some("1"));
        assert_eq!(out.get("extras", "cheat_one_lap").as_deref(), Some("1"));
        s.show_cheats = false;
        s.tidy();
        s.save(&mut out);
        assert_eq!(out.get("extras", "cheat_one_lap").as_deref(), Some("0"));
    }

    #[test]
    fn mods_round_trip_and_stay_folder_names() {
        let ini = Ini::parse("[mods]\nmods = HD Karts, ..\\evil, Night, HD Karts\n");
        let mut s = Settings::load(&ini, (1920, 1080));
        assert_eq!(s.mods, vec!["HD Karts", "Night"]);
        s.mods.push("hd karts".into());
        s.mods.push("../up".into());
        s.tidy();
        assert_eq!(s.mods, vec!["HD Karts", "Night"]);
        let mut out = Ini::parse("");
        s.save(&mut out);
        assert_eq!(out.get("mods", "mods").as_deref(), Some("HD Karts, Night"));
        let dir = std::env::temp_dir().join(format!("ctr-mods-test-{}", std::process::id()));
        std::fs::create_dir_all(dir.join("b mod")).unwrap();
        std::fs::create_dir_all(dir.join("A")).unwrap();
        std::fs::write(dir.join("bigfile.txt"), "000=x").unwrap();
        assert_eq!(find_mods(&dir), vec!["A", "b mod"]);
        std::fs::create_dir_all(dir.join("Gold")).unwrap();
        std::fs::write(dir.join("Gold").join("mod.ini"), "; mine\nkind = Skin\ncharacter = Crash\nname = Gold Crash\n").unwrap();
        std::fs::create_dir_all(dir.join("Pink")).unwrap();
        std::fs::write(dir.join("Pink").join("mod.ini"), "kind=costume\ncharacter=coco\n").unwrap();
        std::fs::create_dir_all(dir.join("Spyro")).unwrap();
        std::fs::write(dir.join("Spyro").join("mod.ini"), "kind=skin\ncharacter=spyro\n").unwrap();
        assert_eq!(find_mods(&dir), vec!["A", "b mod"]);
        let skins = find_skins(&dir);
        assert_eq!(skins.iter().map(|s| (s.folder.as_str(), s.character.as_str(), s.name.as_str())).collect::<Vec<_>>(),
            vec![("Gold", "crash", "Gold Crash"), ("Pink", "coco", "Pink")]);
        let mut s = Settings::load(&Ini::parse("[mods]\nskins = Gold, Gold, ../x\n"), (1920, 1080));
        s.tidy();
        assert_eq!(s.skins, vec!["Gold"]);
        let mut out = Ini::parse("");
        write_mods_folder(&mut out, &s, &dir);
        assert_eq!(out.get("mods", "costumes").as_deref(), Some(""));
        s.costume_pick = true;
        s.save(&mut out);
        write_mods_folder(&mut out, &s, &dir);
        assert_eq!(out.get("mods", "costumes").as_deref(), Some("Gold, Pink"));
        assert!(Settings::load(&out, (1920, 1080)).costume_pick);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn font_is_off_by_default_and_stays_a_file_name() {
        let mut s = Settings::load(&Ini::parse(""), (1920, 1080));
        assert_eq!(s.font, "");
        assert!(!s.hd_text);
        assert!(!s.hd_assets);
        s.font = BUILT_IN_FONT.into();
        s.tidy();
        assert_eq!(s.font, BUILT_IN_FONT);
        s.font.clear();
        s.hd_text = true;
        let mut out = Ini::parse("");
        s.save(&mut out);
        assert_eq!(out.get("graphics", "font").as_deref(), Some(""));
        s.font = "Crash-a-like.ttf".into();
        s.tidy();
        s.save(&mut out);
        assert_eq!(out.get("graphics", "font").as_deref(), Some("Crash-a-like.ttf"));
        assert_eq!(Settings::load(&out, (1920, 1080)).font, "Crash-a-like.ttf");
        assert_eq!(out.get("graphics", "hd_text").as_deref(), Some("1"));
        assert!(Settings::load(&out, (1920, 1080)).hd_text);
        for bad in ["..\\x.ttf", "C:\\Windows\\Fonts\\arial.ttf", "notes.txt", ".ttf"] {
            s.font = bad.into();
            s.tidy();
            assert_eq!(s.font, "", "{bad}");
        }
        let dir = std::env::temp_dir().join(format!("ctr-fonts-test-{}", std::process::id()));
        std::fs::create_dir_all(dir.join("sub.ttf")).unwrap();
        for f in ["b.OTF", "a.ttf", "README.txt", "c.ttc"] {
            std::fs::write(dir.join(f), "x").unwrap();
        }
        assert_eq!(find_fonts(&dir), vec!["a.ttf", "b.OTF", "c.ttc"]);
        write_fonts_folder(&mut out, &dir);
        assert_eq!(out.get("graphics", "fonts_dir"), Some(dir.display().to_string()));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn bindings_round_trip_and_fall_back_to_the_games_own() {
        let mut s = Settings::load(&Ini::parse(""), (1920, 1080));
        assert_eq!(s.keys, DEFAULT_KEYS.map(String::from));
        assert_eq!(s.pad, DEFAULT_PAD.map(String::from));
        s.keys[0] = "Mouse Left".into();
        s.keys[1] = "none".into();
        s.keys[2] = "bad;key".into();
        s.pad[4] = "LeftPaddle1".into();
        s.pad[5] = "nonsense".into();
        s.keys.truncate(3);
        s.tidy();
        assert_eq!((s.keys[0].as_str(), s.keys[1].as_str(), s.keys[2].as_str()), ("Mouse Left", "none", "V"));
        assert_eq!(s.keys.len(), 16);
        assert_eq!((s.pad[4].as_str(), s.pad[5].as_str()), ("leftpaddle1", "rightshoulder"));
        let mut out = Ini::parse("");
        s.save(&mut out);
        assert_eq!(out.get("input", "key_cross").as_deref(), Some("Mouse Left"));
        assert_eq!(out.get("input", "key_l1").as_deref(), Some("Left Shift"));
        assert_eq!(out.get("input", "pad_l1").as_deref(), Some("leftpaddle1"));
        assert_eq!(out.get("input", "pad_right").as_deref(), Some("dpright"));
        assert_eq!(Settings::load(&out, (1920, 1080)), s);
    }

    #[test]
    fn pad_families_are_always_on() {
        let s = Settings::load(&Ini::parse("[input]\nxbox = 0\nother = 0\n"), (1920, 1080));
        assert!(s.xbox && s.playstation && s.other);
        let s = Settings::load(&Ini::parse("[video]\nwidescreen = 1\ntrue_widescreen = 0\nhud_widescreen = 0\n"), (1920, 1080));
        assert!(s.widescreen && s.true_widescreen && s.hud_widescreen);
    }

    #[test]
    fn default_fits_the_screen() {
        assert_eq!(default_resolution(1920, 1040), (1600, 900));
        assert_eq!(default_resolution(2560, 1400), (1920, 1200));
        assert_eq!(default_resolution(1024, 700), (1280, 800));
    }
}

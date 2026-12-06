#ifndef NATIVE_CONFIG_H
#define NATIVE_CONFIG_H

// Player settings for the native build: window size, presentation aspect and
// which input devices the game listens to. They are read from ctr_native.ini
// (the CTR Launcher writes it) and can be overridden on the command line.

#define NATIVE_CONFIG_FILE_NAME   "ctr_native.ini"
#define NATIVE_CONFIG_MIN_WIDTH   320
#define NATIVE_CONFIG_MIN_HEIGHT  240
#define NATIVE_CONFIG_MAX_WIDTH   7680
#define NATIVE_CONFIG_MAX_HEIGHT  4320
#define NATIVE_CONFIG_MAX_RENDER_SCALE 8
// render_scale = native (0): the 3D at the size the frame is shown at on the screen.
#define NATIVE_CONFIG_RENDER_SCALE_NATIVE 0

// The PlayStation buttons a binding names, in g_nativeConfigBindNames' order.
#define NATIVE_CONFIG_BIND_COUNT  16
#define NATIVE_CONFIG_BIND_LENGTH 32

extern const char *const g_nativeConfigBindNames[NATIVE_CONFIG_BIND_COUNT];

struct NativeConfig
{
	int width;
	int height;
	int fullscreen;
	// 1: the PSX frame fills the window's aspect (16:9, 16:10). 0: 4:3, pillarboxed.
	int widescreen;
	// With widescreen: 1 (true widescreen) the 3D sees more to the sides instead of the 4:3 picture being
	// stretched; 0 stretches it as before.
	int trueWidescreen;
	// With true widescreen: the HUD keeps its shape (1) or is stretched with the 4:3 picture (0).
	int hudWidescreen;
	// Render layers not drawn, e.g. "hud" or "hud,sky" (platform/native_layers.h). Empty: all drawn.
	char hideLayers[64];
	int keyboard;
	int controller;
	// Controller families the game opens when controller support is on.
	int xboxControllers;
	int playstationControllers;
	// Pads SDL has no layout for (generic USB pads, sticks, wheels): opened with a standard layout guessed.
	int otherControllers;
	// Opt-in: in menus, Circle (B on an Xbox layout) goes back as Triangle does, so only Cross (A) confirms (1);
	// 0, the default, keeps the PS1's menus, where Circle confirms too. Racing never changes.
	int menuCircleBack;
	int vibration;
	// Bindings (the launcher's Controls > Bind pages): what each PlayStation button is on the keyboard or mouse
	// (key_<button>, an SDL key name such as "Left Shift", or "Mouse Left" .. "Mouse X2") and on a pad
	// (pad_<button>: south, east, west, north, leftshoulder, lefttrigger, +leftx, ...), the buttons in
	// g_nativeConfigBindNames' order. "none" binds nothing; empty (not in the file) keeps the built-in key.
	// platform/native_input.c reads them.
	char keyBinds[NATIVE_CONFIG_BIND_COUNT][NATIVE_CONFIG_BIND_LENGTH];
	char padBinds[NATIVE_CONFIG_BIND_COUNT][NATIVE_CONFIG_BIND_LENGTH];

	// Graphics: how the PSX frame reaches the window.
	int vsync;
	// Frames shown a second: 30 (the PlayStation's) or 60. At 60 an in-between picture is drawn between two of the
	// game's own frames (platform/native_smooth.c); the game itself still runs 30 times a second, so races, racers
	// and the race clock keep the PlayStation's speed. Off (30) by default.
	int frameRate;
	int upscale;      // NATIVE_UPSCALE_*
	int sharpness;    // FSR sharpening: 0 low, 1 medium, 2 high
	int antialias;    // NATIVE_AA_*
	int crt;          // NATIVE_CRT_*
	int textureFilter; // bilinear texture filtering in 3D (the PSX had none)
	int brightness;   // -2 .. 2
	int integerScale; // whole-number scaling only (sharp pixels, bars around)
	int dither;       // NATIVE_DITHER_*
	// The PS1's GTE rounds every 3D point to a whole pixel and its GPU lays textures flat on the screen. 1 here
	// keeps each point where the 3D puts it (no vertex wobble) / lays textures on in perspective (no texture
	// warping). Both off by default: only how the frame looks changes, never what the game does.
	int preciseVertices;
	int perspectiveTextures;
	// How far away the level keeps its sharp textures (beard 2026-12-05 "texture render distance"): the PS1's
	// distances, or twice or four times as far before it changes to its far pieces and blurrier textures (one
	// player; game/MAIN/MainFrame_RenderFrame.c). More polygons, more sharp texture. The PS1's by default.
	int textureDistance; // NATIVE_TEXTURE_DISTANCE_*
	// Thin slits of sky between two track pieces closed at more pixels than the PS1's (platform/native_renderer.c's
	// NativeRenderer_FillSlits): holes in the levels themselves, which the PS1 shows too (beard 2026-12-02: on in
	// HD). 0 shows them as the disc does.
	int fillSlits;
	// HD skins (platform/native_hd_skins.c): a worn skin's model_hd.glb, a modern mesh with full-size textures, is
	// read and drawn in place of its .ctr. Off by default.
	int hdSkins;
	// Internal resolution: the 3D is drawn at the PSX display size times this (1 = the PlayStation's own), or at
	// the screen's own size with NATIVE_CONFIG_RENDER_SCALE_NATIVE.
	int renderScale;

	// Extras (the launcher's Extras tab): opt-in changes to how the game plays. All off by default, so the
	// game plays as the disc does. platform/native_extras.c applies them.
	int skipIntro; // boot past the Naughty Dog crate and the "Sony Computer Entertainment presents" voice
	int unlockAll; // every character, track, battle arena and the scrapbook, as the game's own unlock codes do
	int cheats;    // NATIVE_CHEAT_* bits: the game's own main-menu cheat codes, always on
	// A QUIT row at the foot of the title screen's main menu that closes the game, as closing its window does.
	// PC only, and on by default (it changes no race or menu the PS1 has: the row is added below them).
	int quitInMenu;
	// --demo (the launcher's DEMO MODE): the title screen's demo race starts as soon as the main menu is up, with
	// no 30 second wait and no Oxide intro first. Command line only, never saved; recorded with a replay.
	int demo;
	// With --demo: the demo playground (platform/native_extras.c). --demo-loop starts it on: no 60 second cut, each
	// race runs to the end and the next track follows. --demo-track N (0-17, the game's level order; 18-22 the
	// adventure hubs, Gem Stone Valley to Citadel City, toured spot by spot) goes there first; -1 keeps the
	// game's own pick. Command line only, never saved.
	int demoLoop;
	int demoTrack;
	// --hidden: no window on the screen and no sound (SDL's dummy audio driver), for tools that run the game and
	// read its frames (RenderDoc captures, frame dumps). Command line only, never saved.
	int hidden;

	// Camera (Display tab). The race camera's horizontal field of view in degrees for one player, the PS1's
	// 90 by default (split screen views scale with it), and its distance behind the kart in percent.
	int fov;
	int cameraDistance;

	// Mods (platform/native_mods.c): the folders under mods/ to read, comma separated, a later one winning.
	// Empty: the game reads only the disc.
	char mods[512];
	// Where the mod folders are: mods/ beside the game by default; the launcher names its data folder's.
	char modsDir[512];
	// Skins (platform/native_skins.c): the skin folders under mods/ to put on their racers, comma separated.
	char skins[512];
	// Costumes: skin folders read too, worn only when picked on the character select screen.
	char costumes[1024];
	// HD text (platform/native_font.c): the game's own letters rebuilt smooth at a high resolution. Off by default.
	int hdText;
	// HD assets: the HUD's art (portraits, place numbers, icons) rebuilt the same way as HD text. Off by default,
	// apart from HD text.
	int hdAssets;
	// HUD overlay (platform/native_renderer.c): the HUD drawn at the screen's own size and laid over the 3D, which
	// keeps its render scale. Off by default.
	int hudOverlay;
	// HD text's guide font: a TrueType / OpenType file in fontsDir (or a path) whose curves the rebuilt letters take
	// where they match. Empty: each letter's own shape alone.
	char font[512];
	// Where the fonts are: fonts/ beside the game by default; the launcher names its data folder's.
	char fontsDir[512];
};

#define NATIVE_CONFIG_FOV_DEFAULT 90
#define NATIVE_CONFIG_FOV_MIN     60
#define NATIVE_CONFIG_FOV_MAX     120
#define NATIVE_CONFIG_CAMERA_DISTANCE_MIN 50
#define NATIVE_CONFIG_CAMERA_DISTANCE_MAX 200

// The game's main-menu cheat codes, by their ctr_native.ini key (cheat_<name>).
enum
{
	NATIVE_CHEAT_WUMPA,      // 99 Wumpa fruit
	NATIVE_CHEAT_MASKS,      // infinite Aku Aku / Uka Uka masks
	NATIVE_CHEAT_TURBOS,     // infinite turbo boosts
	NATIVE_CHEAT_BOMBS,      // infinite bombs
	NATIVE_CHEAT_INVISIBLE,  // infinite invisibility
	NATIVE_CHEAT_ENGINE,     // super engine
	NATIVE_CHEAT_ICY,        // icy tracks
	NATIVE_CHEAT_TURBO_PADS, // super turbo pads
	NATIVE_CHEAT_TURBO_COUNT, // the turbo counter on the HUD
	NATIVE_CHEAT_ONE_LAP,    // one-lap races
	NATIVE_CHEAT_SUPER_HARD, // super hard AI
	NATIVE_CHEAT_HARD_ADV,   // harder adventure AI
	NATIVE_CHEAT_COUNT
};

extern const char *const g_nativeCheatKeys[NATIVE_CHEAT_COUNT];

enum
{
	NATIVE_UPSCALE_SHARP,  // nearest neighbour: the original pixels
	NATIVE_UPSCALE_SMOOTH, // bilinear
	NATIVE_UPSCALE_FSR,    // AMD FidelityFX Super Resolution 1 (EASU + RCAS)
};

enum
{
	NATIVE_DITHER_OFF,
	NATIVE_DITHER_PS1,  // the PlayStation's 4x4 pattern, one step per PS1 pixel
	NATIVE_DITHER_FINE, // the same pattern on the screen's own pixels
};

enum
{
	NATIVE_TEXTURE_DISTANCE_PS1, // the PlayStation's
	NATIVE_TEXTURE_DISTANCE_2X,  // twice as far
	NATIVE_TEXTURE_DISTANCE_4X,  // four times as far
};

enum
{
	NATIVE_AA_OFF,
	NATIVE_AA_FXAA,
};

enum
{
	NATIVE_CRT_OFF,
	NATIVE_CRT_SCANLINES,
	NATIVE_CRT_CURVED, // scanlines, a shadow mask, curvature and a vignette
	NATIVE_CRT_TRUE,   // "Tube TV" (ini: true): a TV's beam, an aperture grille, glow, a curved screen with black around it
};

extern struct NativeConfig g_nativeConfig;

void NativeConfig_SetDefaults(struct NativeConfig *config);
// Returns 1 when the file was read, 0 when it is missing or unreadable.
int NativeConfig_LoadFile(struct NativeConfig *config, const char *path);
int NativeConfig_ParseText(struct NativeConfig *config, const char *text);
// Returns the value of --config, or NULL.
const char *NativeConfig_PathFromArgs(int argc, char **argv);
// Applies --width N, --height N, --resolution WxH, --fullscreen, --windowed,
// --widescreen, --no-widescreen, --no-keyboard, --no-controller, --no-xbox, --no-playstation,
// --vsync, --no-vsync, --upscale sharp|smooth|fsr, --aa off|fxaa, --crt off|scanlines|curved|true, --render-scale N.
void NativeConfig_ApplyArgs(struct NativeConfig *config, int argc, char **argv);
// CTR_NATIVE_WIDTH, _HEIGHT, _FULLSCREEN (1/0), _ASPECT ("16:9", "4:3"), _KEYBOARD, _GAMEPAD, _RENDER_SCALE.
void NativeConfig_ApplyEnv(struct NativeConfig *config);
void NativeConfig_Clamp(struct NativeConfig *config);

#endif

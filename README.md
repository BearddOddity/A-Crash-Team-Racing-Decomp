<p align="center">
  <img src="docs/images/banner.svg" alt="CTR Native: Crash Team Racing, decompiled and native on PC. Rebuilt from source, played from your own disc." width="100%">
</p>

<h3 align="center">Crash Team Racing, rebuilt from source as a native PC game.</h3>

<p align="center">
  C decompiled from the PlayStation original, recompiled for Windows and Linux,<br>
  and played from a disc you own. No emulator, and no game files in the repo.
</p>

<p align="center">
  <a href="#where-it-stands"><img src="docs/images/badges/decompiled.svg" height="28" alt="Decompiled: 812 of 814 functions"></a>
  <a href="docs/BUILDING.md"><img src="docs/images/badges/platforms.svg" height="28" alt="Runs on Windows and Linux"></a>
  <a href="LICENSE"><img src="docs/images/badges/license.svg" height="28" alt="License: GPL-3.0"></a>
  <br>
  <a href="#play-it"><img src="docs/images/badges/game-files.svg" height="28" alt="Game files: none, bring your own disc"></a>
  <a href="docs/LAUNCHER.md"><img src="docs/images/badges/launcher.svg" height="28" alt="Launcher: Tauri, Bun and Rust"></a>
  <a href="#credits"><img src="docs/images/badges/fork.svg" height="28" alt="Fork of CTR-tools/ctr-native"></a>
  <a href="AI_DISCLOSURE.md"><img src="docs/images/badges/ai.svg" height="28" alt="AI-assisted"></a>
  <br>
  <a href="#virus-scan"><img src="https://github.com/BearddOddity/A-Crash-Team-Racing-Decomp/actions/workflows/virus-scan.yml/badge.svg?branch=master" height="20" alt="Virus scan (ClamAV), last run on master"></a>
  <a href="https://github.com/BearddOddity/A-Crash-Team-Racing-Decomp/releases/latest"><img src="https://img.shields.io/badge/VirusTotal-every%20release-394EFF?logo=virustotal&logoColor=white" height="20" alt="VirusTotal: every release is scanned, its report is at the end of the release notes"></a>
</p>

<p align="center">
  <a href="#play-it"><b>Play it</b></a> ·
  <a href="#whats-new-on-pc">What's new on PC</a> ·
  <a href="#where-it-stands">Where it stands</a> ·
  <a href="#the-launcher">Launcher</a> ·
  <a href="#build-it-yourself">Build it</a> ·
  <a href="#repository-layout">Layout</a> ·
  <a href="#docs">Docs</a> ·
  <a href="#credits">Credits</a>
</p>

---

**CTR Native** is Crash Team Racing (PS1, 1999) as a native PC program. The game's code is C, decompiled from the
retail PlayStation executable by the [CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK) community and carried
on in [CTR-tools/ctr-native](https://github.com/CTR-tools/ctr-native), which this repository is a fork of. Here
that C is compiled for x86 PCs with SDL3, while a platform layer stands in for the PlayStation's GPU, GTE, sound,
CD drive and pads. The game reads its levels, music and video straight from your own disc image.

This fork finishes the byte-matching decompile and builds out the PC side: a launcher in the game's own menu style
that recompiles the game on your PC, HD text, high resolutions, widescreen, 60 fps pictures and more. Every
addition is **opt-in**. With everything off, the game plays exactly like the original.

> [!IMPORTANT]
> **Bring your own disc.** This repository holds no game files: no disc image, executable, music, textures or
> cover art. You need your own NTSC-U retail copy of Crash Team Racing (`SCUS-94426`), as a raw `.bin` (or raw
> `.iso`) image. The disc is only read and never changed.

## Play it

1. Download **CTR Launcher** from the [newest release](https://github.com/BearddOddity/A-Crash-Team-Racing-Decomp/releases/latest):
   the launcher, this source and its own compiler in one zip of about 70 MB. Unzip it anywhere and start
   `CTR Launcher.exe`. Nothing is installed: everything it writes stays in its folder. It needs 64-bit Windows 10 or
   11 with Microsoft Edge WebView2, which Windows 11 and updated Windows 10 already have.
2. Drop your disc image (`.bin`, its `.cue`, a raw `.iso` or the folder) on the window.
3. Press **Play**. The launcher compiles the game from source on your PC, then starts it. Later Plays only
   recompile what changed.

On Linux, or to build without the launcher, see [Build it yourself](#build-it-yourself).

## Virus scan

Every push to `master`, every pull request and every release is scanned for viruses with
[ClamAV](https://www.clamav.net): the whole repository with its submodules, and the newest release's files with
their zip opened. A weekly run repeats the scan with that day's signatures, since a file can be flagged later than
it was added. Each run's summary names the engine and signature version it used:
[virus scan runs](https://github.com/BearddOddity/A-Crash-Team-Racing-Decomp/actions/workflows/virus-scan.yml). The badge at the
top shows the last run on `master`.

Each release's files also go to [VirusTotal](https://www.virustotal.com), where about 70 antivirus engines scan
them. How many engines flagged each file, and a link to its full report, are added to the end of that release's
notes ([newest release](https://github.com/BearddOddity/A-Crash-Team-Racing-Decomp/releases/latest)).

## What's new on PC

<table>
<tr>
<td width="50%" valign="top">

**Picture**
- Any resolution, with internal rendering up to **8x** the PS1's
- **Widescreen**: true 16:9 3D view and a 16:9 HUD
- **60 fps pictures**: a frame between each two of the game's own. Race, racer and game speed never change
- **No vertex wobble and no texture warping**
- Texture distance up to 4x: sharp textures further down the track
- FSR 1 upscaling, FXAA, dither control
- CRT looks: scanlines, curved, and a Tube TV with its border
- Track seams and slits filled above the PS1's resolution
- VSync

</td>
<td width="50%" valign="top">

**Text, HUD and extras**
- **HD text**: the game's own letters rebuilt smooth at 8x, same shapes, colours and outline
- **HD HUD**: portraits, place numbers and icons rebuilt the same way
- Field of view and camera distance
- Extras: skip the intro, unlock everything, and cheats on their own tab
- Mods and character skins from a `mods` folder, never over the original
- Keyboard, mouse and every common pad, rebindable, no Steam needed
- Crash log tracker in the launcher, with plain error codes

</td>
</tr>
</table>

<table>
<tr>
<td width="50%"><img src="docs/images/screens/title-menu.webp" alt="The title screen at 1920x1080 with the main menu in HD text"><br><sub><b>HD text</b> · the main menu's letters rebuilt smooth</sub></td>
<td width="50%"><img src="docs/images/screens/race-hud.webp" alt="A race on Crash Cove at sunset with the HD HUD: time, weapon, wumpa, lap, place and map"><br><sub><b>HD HUD</b> · Crash Cove in 16:9 at 4x internal resolution</sub></td>
</tr>
<tr>
<td width="50%"><img src="docs/images/screens/track-select.webp" alt="The Select Level menu with Crash Cove highlighted, its preview and track map"><br><sub><b>Menus</b> · the track list in HD text</sub></td>
<td width="50%"><img src="docs/images/screens/race-drift.webp" alt="Sliding through a beach turn on Crash Cove with the full HUD"><br><sub><b>Racing</b> · true widescreen with a 16:9 HUD</sub></td>
</tr>
</table>

<sub>Captured from this repository's master at 1920x1080: render scale 4x, FSR, FXAA, HD text and HD HUD on.</sub>

Each setting is in the launcher's Settings and in [`ctr_native.ini`](docs/SETTINGS.md).

## Where it stands

<p align="center">
  <img src="docs/images/progress.svg" alt="Decompile progress: 812 of 814 game functions (99.75%) and 95.43% of bytes match the retail exe" width="100%">
</p>

| | |
|---|---|
| **Byte-matching decompile** | **812 of 814** game functions compile to the retail executable's exact bytes (95.43% of its bytes) with the original PS1 compiler (GCC 2.8.1 + maspsx). Rebuilt with them, the exe hashes the same as the disc's. Left: `CAM_SkyboxGlow` and `BOTS_ThTick_Drive`. |
| **Not counted, by design** | 77 routines Naughty Dog wrote by hand in assembly and 211 functions from Sony's Psy-Q libraries stay as they are. |
| **PC port** | Every function has C, the last two included, so the whole game compiles and runs natively: logic at the PS1's 30 Hz, about 0.4 ms of work per frame, no AddressSanitizer findings, replays play back with no divergence. |
| **Open** | 32-bit build only for now (64-bit needs the host-pointer audit in [MEMORY_MODEL.md](docs/MEMORY_MODEL.md)). |

The byte-matching work runs through [Revenant SDK](https://github.com/BearddOddity/Revenant-SDK), with this
repository's sources as its guide. `tools/matching/` holds the matching targets and the lock that keeps every
matched function matched (`python3 tools/check.py` runs every check).

## The launcher

The launcher is drawn in the game's own menu style: the waving checkered flag, the boxes with their teal edge and
shadow, the orange lettering and the pulsing highlight. The left side shows a picture of your cover if you add
one (none is shipped).

<table>
<tr>
<td width="50%"><img src="docs/images/screens/launcher-home.webp" alt="The launcher's home screen: your disc found, Play, Choose Disc, Settings and the progress bar"><br><sub><b>Home</b> · disc found, ready to Play</sub></td>
<td width="50%"><img src="docs/images/screens/launcher-settings.webp" alt="The launcher's Settings, Display tab: resolution, fullscreen, widescreen, VSync, frame rate, field of view"><br><sub><b>Settings</b> · Display, Graphics, Controls, Extras, Mods, Crashes</sub></td>
</tr>
</table>

It is a Tauri app: the window is TypeScript built with Bun, and the work (the disc check, settings, the build,
starting the game) is Rust. The package carries its own trimmed compiler (llvm-mingw cut to the files the build
reads), so a player installs nothing. **Check for Update** takes in the newest release (the launcher and the game's
source) and rebuilds; **Roll back** puts the earlier one back. Details: [docs/LAUNCHER.md](docs/LAUNCHER.md).

## Build it yourself

```
scripts/build.sh             # Linux (32-bit: see docs/BUILDING.md for the packages)
scripts\build-msvc.bat       # Windows, MSVC x86
scripts\build.bat            # Windows, MinGW i686
```

On Windows the builds that work today use clang-cl in Visual Studio's x86 environment (`vcvars32`) with CMake and
Ninja: the game's GCC statement expressions stop plain MSVC. `CMakePresets.json` has the shared configurations.
Put your disc at `assets/ctr-u.bin` beside the build. Everything else is in
[docs/BUILDING.md](docs/BUILDING.md) and [docs/RUNNING.md](docs/RUNNING.md).

## Repository layout

```
ctr-native/
├── game/          the game: C decompiled from the PS1 executable, one file or folder per system
├── platform/      the PC side: renderer, GTE, sound, disc, pads, memory cards, settings, PC features
├── include/       headers for both, with platform/ for the PC layer's
├── main.c         the program's entry point: builds game/ and platform/ as one unit
├── launcher/      CTR Launcher: Rust (Tauri) and TypeScript (Bun), in the game's menu style
├── tests/         unit tests ctest runs, under the sanitizers too
├── tools/         check.py (every check), matching/, launcher/ packaging, debug/ picture tools
├── scripts/       one-command builds: build.sh, build-msvc.bat, build.bat, match.sh
├── metadata/      the retail exe's map: matching manifest, match lock, symbols, disc layout
├── docs/          how it builds, runs and is checked
└── externals/     vendored third-party code: SDL3, stb, cgltf and the PS1 compiler chain
```

Each folder has a short README of its own.

## Docs

| Doc | What's in it |
|---|---|
| [BUILDING.md](docs/BUILDING.md) | Toolchains, presets, clean builds, the architecture |
| [RUNNING.md](docs/RUNNING.md) | The disc image, and extracted files for development and modding |
| [LAUNCHER.md](docs/LAUNCHER.md) | The launcher, its package, its compiler, updates and WebView2 |
| [SETTINGS.md](docs/SETTINGS.md) | Every `ctr_native.ini` key, environment variable and command-line flag, and the error codes |
| [REPLAYS.md](docs/REPLAYS.md) | Bug report folders and replays |
| [REGRESSION.md](docs/REGRESSION.md) | The checks every change runs |
| [MEMORY_MODEL.md](docs/MEMORY_MODEL.md), [LAYERS.md](docs/LAYERS.md), [OVERLAYS.md](docs/OVERLAYS.md), [DATA_SECTIONS.md](docs/DATA_SECTIONS.md) | How the PS1's memory, overlays and data map onto a PC |

## Credits

CTR Native stands on years of other people's work. Thank you to all of them.

**The decompile and the port this fork comes from**
- **[CTR-tools/ctr-native](https://github.com/CTR-tools/ctr-native)**: the original native PC port, which this
  repository is forked from. Its platform layer, build and structure are the base of everything here.
- **[CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK)** and the **[CTR-tools](https://github.com/CTR-tools)**
  community: the decompilation of the game's code into C, function by function, by hand.
- **[psx-modding-toolchain](https://github.com/mateusfavarin/psx-modding-toolchain)** by mateusfavarin: the
  build and modding toolchain CTR-ModSDK grew up on.
- **[CTR-tools](https://github.com/DCxDemo/CTR-tools)** by DCxDemo: the tools that read CTR's files (levels,
  models, the BIGFILE), and the names the mods folder uses.

**Code this repository carries** (licenses in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md))
- [PsyCross](https://github.com/OpenDriver2/PsyCross) by the REDRIVER2 Project: the starting point of the PS1
  hardware layer (GPU, GTE, SPU, CD and pad interfaces).
- [PSn00bSDK](https://github.com/Lameguy64/PSn00bSDK) by Lameguy64: PS1 types, constants and inline helpers.
- [SDL3](https://github.com/libsdl-org/SDL): windows, input, audio. Compiled in statically.
- [maspsx](https://github.com/mkst/maspsx), GCC 2.8.1 for PSX and GNU Binutils: the original compiler chain
  the byte matching uses.
- [AMD FidelityFX Super Resolution 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR), [cgltf](https://github.com/jkuhlmann/cgltf)
  and [stb](https://github.com/nothings/stb) (`stb_truetype`, `stb_image`).
- The built-in HD text letters are traced from the **Crash-a-Like** font by Aryel Filipe.

**Tools this fork is built with**
- [Revenant SDK](https://github.com/BearddOddity/Revenant-SDK): byte matching against the retail exe.
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) by Martin Storsjö: the compiler the launcher ships.
- [Tauri](https://tauri.app), [Bun](https://bun.sh) and [Rust](https://www.rust-lang.org): the launcher.
- [Inter](https://rsms.me/inter/) and [JetBrains Mono](https://www.jetbrains.com/lp/mono/) (SIL OFL) in the README's pictures.

## AI assistance

<p align="center">
  <a href="AI_DISCLOSURE.md"><img src="docs/images/ai-assisted.svg" alt="HUMAN-DIRECTED, AI ASSISTED DECOMPILATION" width="300"></a>
</p>

This fork is developed with AI assistance. Its maintainer directs the work and reviews and merges every pull
request; Claude writes much of the code, tools and docs. For the decompile, the original compiler is the judge:
a function counts only when it compiles to the retail exe's exact bytes. The full notice is in
[AI_DISCLOSURE.md](AI_DISCLOSURE.md).

## License

CTR Native is free software under the [GNU General Public License v3.0](LICENSE). Third-party code keeps its own
license, listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

CTR Native is a fan project. It is not affiliated with, authorised or endorsed by Sony Interactive Entertainment,
Naughty Dog or Activision. *Crash Team Racing* and *Crash Bandicoot* are trademarks of their owners. This
repository holds source code only: no game binaries, assets or disc images. Use it only with a copy of the game
you own.

<p align="center"><sub><b>CTR Native</b> · Crash Team Racing, decompiled and native on PC · Built for preservation, modding and play</sub></p>

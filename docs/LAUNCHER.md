# CTR Launcher

The player front end: drop your own disc, press Play, and the game is recompiled from this source and started.

`CTR Launcher.exe` is a player front end in the game's own menu style: boxes with
the game's edge colour and drop shadow, its orange lettering, the pulsing row
highlight and a waving checkered flag behind them (drawn from `game/RECTMENU.c`
and the game's colour table; no game art, font or logo). The left side shows a
cover picture the player picks (none is shipped). The right side takes the
player's own disc image (drop the `.bin`, its `.cue`, an `.iso` or the folder
on the window, or pick Choose Disc; the launcher judges the file by its sectors,
not its name: raw 2352-byte sectors play, a cooked 2048-byte `.iso` is refused
with the reason, since it lacks the music, voice and video sectors) and has
Play, which recompiles the game and starts
it with a progress bar per build step. Settings has three tabs: Display,
Graphics and Controls. Arrows, Enter and Esc, a pad, or the mouse drive it.

Only Crash Team Racing builds and plays. The launcher reads the serial number
the disc's `SYSTEM.CNF` boots and checks that the program it names is on the
disc. It knows every CTR release (NTSC-U `SCUS-94426`, PAL `SCES-02105`, NTSC-J
`SCPS-10118`, `SCPS-45470`, `SCPS-91230`, `SCPS-91328`), and only the NTSC-U one
plays: the others are named and refused, and so are other games and discs whose
serial can't be read. It reads the disc again on Play and Rebuild, and the game
checks it once more when it starts (exit code 24, `WRONG-DISC`).

It is a Tauri app in `launcher/`: the window is TypeScript built with Bun
(`launcher/src`), the work (disc check, settings, the build, starting the game)
is Rust (`launcher/src-tauri`). Windows 10 and 11 ship the WebView2 runtime it
draws with.

```
cd launcher
bun install
bun run dev        # the window in a browser, with a stand-in for the Rust side
bun test           # the menus and the progress bar
bun run app        # the real app (tauri dev)
bun run build      # src-tauri/target/release/ctr-launcher.exe
cd src-tauri && cargo test
```

Run from a checkout, it builds into `build-launcher/` with CMake and keeps its
settings beside the checkout. Make the self-contained package (the launcher,
this source under `source/` and its own compiler under `compiler/`, nothing to
install for the player):

```
python tools/launcher/package_windows.py --zip
```

Check for Update looks where `launcher.ini` says, under `[update]`:

- `source = releases`, a package's default: the newest published GitHub release
  of BearddOddity/A-Crash-Team-Racing-Decomp whose tag is a newer version than this launcher
  (`v1.0.1` after 1.0.0; drafts and pre-releases are never offered). Its
  `CTR-Launcher*.zip` (what `package_windows.py --zip` writes) brings the new
  `CTR Launcher.exe` (and `WebView2Loader.dll`), the game's `source/` and, when
  its `compiler/COMPILER.json` differs, its `compiler/`. The launcher restarts,
  and the next Play recompiles only what changed. Settings, memory cards, logs,
  mods, fonts and the disc stay. What it replaced is kept (`CTR Launcher.exe.backup`,
  `source.backup/`, `compiler.backup/`) and Roll back puts it back.
- `source = merges`, the default when the source is a git checkout: the pull
  requests merged into `master` since the game's source was made are listed,
  and taking them in updates the source, so the next Play rebuilds the game with
  them (only what they changed is recompiled). A package's `source/` is replaced
  by master's newest commit, the old one kept as `source.backup/`; a source that
  is a git checkout is fast-forwarded with git, only while it is on `master` with
  no commits of its own. Roll back puts the earlier source back. When the source
  is a git checkout and the merges changed `launcher/`, the launcher builds
  itself again there (Bun and Rust on that PC, as `package_windows.py` builds it;
  the output goes to `logs/launcher-build.log`), takes the running one's place
  and restarts; the one it replaced is kept as `CTR Launcher.exe.backup` and
  comes back with Roll back.

A `launcher.ini` that already names a source keeps it.

## Making a release

A release's tag is the version of the launcher in it, so Update knows the
launcher it installed is that release. Releases are made on GitHub's machines by
`.github/workflows/release.yml`, never from a PC:

1. Set the new version in `launcher/src-tauri/Cargo.toml`,
   `launcher/src-tauri/tauri.conf.json` and `launcher/package.json`, and merge it.
2. Run the **release** workflow on `master` (Actions > release > Run workflow),
   or push the tag `v<version>`. It checks the three versions agree, builds the
   package as `package_windows.py --no-webview2 --zip` does (never a cover),
   tests that zip on a fresh Windows machine, scans it on VirusTotal (with the
   `VT_API_KEY` secret) and leaves a draft release `v<version>` holding
   `CTR-Launcher-v<version>.zip` and its notes (`tools/launcher/release-notes.md`).
   Running it again replaces that draft.
3. Read the draft and press **Publish release**. Publishing runs the virus scan,
   virustotal and package test workflows on the published zip, and Check for
   Update offers it to every packaged launcher.

The package carries no CMake and no Ninja. Play runs
`tools/launcher/build-recipe.json`: every compile, the SDL archive and the link,
written from `CMakeLists.txt` by `tools/launcher/recipe.py generate` with the
`{src}`, `{build}` and `{build_id}` of the machine left as placeholders. The
launcher runs its steps several at once and skips a step whose command and files
didn't change since it last ran.

`compiler/` is made for this port. The packager builds the packaged source once
from the recipe with the whole llvm-mingw (the version pinned in the script),
notes every header and library the build reads, and copies only those, plus
clang, lld, llvm-ar and the DLLs they load, out of llvm-mingw's Windows release:
about 160 MB (50 MB zipped) where llvm-mingw, CMake and Ninja were over 700 MB.
It then builds the game again from scratch with only that, so a missing file
stops the packaging rather than a player's first Play. Each llvm-mingw archive's
sha256 is pinned in `tools/launcher/toolchain.lock.json`; a mismatch stops.
Off Windows the packager also takes llvm-mingw for that machine to run the
builds.

The window is Microsoft Edge WebView2. Windows 11 has it and so do most Windows
10 PCs, but not all (LTSC, PCs kept offline), so the package carries Microsoft's
WebView2 Fixed Version runtime in `webview2/`: download it from
<https://developer.microsoft.com/microsoft-edge/webview2/> (Fixed Version, x64)
and pass the `.cab` with `--webview2` (a later run keeps it). The launcher uses
Windows' own copy when there is one (Windows Update keeps it current) and the
bundled one otherwise, or always with `webview2 = bundled` under `[window]` in
`launcher.ini`; `logs/launcher.log` says which. If neither is there it says why
in a Windows message box instead of closing silently. `--no-webview2` makes a
package that needs WebView2 on the PC. Last, the packager reads every program in
the package and the game it just built for the DLLs they load, and stops on any
that is neither Windows' own nor in the package (a Visual C++ runtime, say), so
the player needs nothing but 64-bit Windows 10 or 11 and their own disc.

`--no-compiler` leaves `compiler/` out; `--launcher-exe` takes a
launcher built elsewhere. The zip never holds a disc image, a build, saves or
settings. `--cover my-cover.png` puts your own picture of the cover in the
package as `cover.png`, which the launcher shows until another is picked. Its
slot is 418 x 474 (shown larger on a bigger window: 836 x 948 stays sharp full
screen). The picture is never committed; keep it out of a package you share.

When a change to `CMakeLists.txt` (or a source added or removed) changes the
build, write the recipe again and commit it:

```
python tools/launcher/recipe.py generate --toolchain <llvm-mingw for this machine>
```

`tools/check.py` compares it with `CMakeLists.txt` when `CTR_LLVM_MINGW` names an
llvm-mingw (CI does), with the CMake version the recipe was written with
(`CTR_CMAKE` names another CMake than PATH's).

The disc is never changed: it is hard linked (or, on another drive, copied) to
`assets/ctr-u.bin`, and a different file already there is renamed `.oldN`.
Logs go to `logs/build.log` and `logs/game.log`.

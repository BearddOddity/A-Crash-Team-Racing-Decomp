#!/usr/bin/env python3
"""Checks a CTR Launcher package on a fresh Windows machine (the package-test workflow): that it needs nothing
outside its own folder but Windows itself and Windows' WebView2 runtime, and names no folder of the PC that built it.

    python tools/launcher/test_package_windows.py <the zip, or a folder holding one>

1. Unzips it into a new folder whose path has a space in it.
2. What a release must not carry (a cover picture, settings, disc files, logs) is not there, and what Play needs is.
3. Every program and DLL in it loads only DLLs beside it or Windows' own, looked up in this Windows' System32
   (SysWOW64 for a 32-bit one).
4. The game builds from source\\ with compiler\\ alone, with only Windows' folders on PATH and none of the
   machine's tool settings, as on a player's PC.
5. The built game starts: with no disc it ends with one of its own exit codes, never a missing DLL or a crash.
6. The launcher starts from the folder: its log names the WebView2 it drew with, WebView2 keeps its data in
   webview-data\\ beside it, and nothing of the launcher's appears under %LOCALAPPDATA% or %APPDATA%.

Windows only. Exits 1 with every problem listed.
"""

from __future__ import annotations

import os
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import recipe  # noqa: E402

# The game's own exit codes for a start it can't finish (include/platform/native_exit.h).
GAME_EXITS = {20: "NO-FOLDER", 21: "NO-DISC", 22: "NO-WINDOW", 23: "BAD-OPTION", 24: "WRONG-DISC"}
# A player's environment: Windows' own variables and nothing a developer's tools set (INCLUDE, LIB, CC, RUSTUP...).
KEEP_ENV = {"systemroot", "windir", "systemdrive", "temp", "tmp", "userprofile", "username", "userdomain",
            "homedrive", "homepath", "localappdata", "appdata", "programdata", "programfiles", "programfiles(x86)",
            "programw6432", "commonprogramfiles", "commonprogramfiles(x86)", "commonprogramw6432", "allusersprofile",
            "public", "computername", "comspec", "pathext", "os", "number_of_processors", "processor_architecture",
            "processor_identifier", "processor_level", "processor_revision"}
NOT_IN_A_RELEASE = ["launcher.ini", "ctr_native.ini", "assets", "fonts", "logs", "build", "webview-data", "crashes",
                    "memcards", "mods", "debug"]
NEEDED = ["CTR Launcher.exe", "README.txt", "compiler/bin", "source/tools/launcher/build-recipe.json",
          "source/main.c"]
DISC_EXTS = {".bin", ".cue", ".iso", ".img", ".chd", ".pbp", ".ecm"}


def player_env() -> dict[str, str]:
    env = {k: v for k, v in os.environ.items() if k.lower() in KEEP_ENV}
    root = env.get("SystemRoot", r"C:\Windows")
    env["PATH"] = os.pathsep.join([rf"{root}\System32", root, rf"{root}\System32\Wbem"])
    return env


def unpack(given: Path) -> Path:
    zips = [given] if given.is_file() else sorted(given.glob("*.zip"))
    if len(zips) != 1:
        raise SystemExit(f"want one package zip, found {len(zips)} in {given}")
    dest = Path(tempfile.mkdtemp(prefix="ctr package ", dir=os.environ.get("RUNNER_TEMP")))
    with zipfile.ZipFile(zips[0]) as z:
        z.extractall(dest)
    tops = [p.parent for p in dest.rglob("CTR Launcher.exe")]
    if len(tops) != 1:
        raise SystemExit(f"want one CTR Launcher.exe in {zips[0].name}, found {len(tops)}")
    print(f"unpacked {zips[0].name} ({zips[0].stat().st_size / 1e6:.0f} MB) into {tops[0]}")
    return tops[0]


def check_contents(pkg: Path) -> list[str]:
    problems = [f"the package carries {n}, which a release must not" for n in NOT_IN_A_RELEASE if (pkg / n).exists()]
    for p in pkg.iterdir():
        if p.stem.lower() == "cover" or p.suffix.lower() in DISC_EXTS:
            problems.append(f"the package carries {p.name}, which a release must not (cover and disc stay the player's)")
    problems += [f"the package lacks {n}" for n in NEEDED if not (pkg / n).exists()]
    return problems


def is_32bit(path: Path) -> bool:
    data = path.read_bytes()[:4096]
    if data[:2] != b"MZ":
        return False
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    return struct.unpack_from("<H", data, pe + 4)[0] == 0x14C


def check_imports(programs: list[Path], pkg: Path) -> list[str]:
    root = Path(os.environ.get("SystemRoot", r"C:\Windows"))
    problems = []
    for prog in programs:
        system = root / ("SysWOW64" if is_32bit(prog) else "System32")
        beside = {p.name.lower() for p in prog.parent.iterdir()}
        for dll in recipe.pe_imports(prog):
            low = dll.lower()
            if low in beside or low.startswith(("api-ms-win-", "ext-ms-win-")) or (system / dll).is_file():
                continue
            problems.append(f"{prog.relative_to(pkg)} loads {dll}: "
                            f"not beside it and not in this Windows' {system.name}")
    print(f"imports: {len(programs)} programs and DLLs checked")
    return problems


def build_game(pkg: Path) -> tuple[Path | None, list[str]]:
    plan = recipe.load(pkg / "source" / "tools" / "launcher" / "build-recipe.json")
    build = pkg / "build"
    lines: list[str] = []
    saved = dict(os.environ)
    os.environ.clear()
    os.environ.update(player_env())
    started = time.monotonic()
    try:
        ok = recipe.run_recipe(plan, pkg / "compiler", pkg / "source", build, log=lines.append)
    finally:
        os.environ.clear()
        os.environ.update(saved)
    print(f"game build: {'done' if ok else 'FAILED'} in {time.monotonic() - started:.0f} s")
    game = build / "ctr_native.exe"
    if not ok or not game.is_file():
        return None, ["the game didn't build with the package's compiler alone:"] + lines[-30:]
    return game, []


def start_game(game: Path) -> list[str]:
    try:
        done = subprocess.run([str(game), "--hidden"], cwd=game.parent, env=player_env(), timeout=120,
                              capture_output=True, text=True, errors="replace")
    except subprocess.TimeoutExpired:
        return ["the game with no disc was still running after 120 s"]
    code = done.returncode & 0xFFFFFFFF
    if code in GAME_EXITS:
        print(f"game start with no disc: exit {code} {GAME_EXITS[code]}, as it should")
        return []
    tail = (done.stdout + done.stderr).strip().splitlines()[-15:]
    return [f"the game with no disc ended with 0x{code:08X} ({code}), not one of its own exit codes"] + tail


def app_folders() -> set[Path]:
    found = set()
    for var in ("LOCALAPPDATA", "APPDATA"):
        base = os.environ.get(var)
        if base and Path(base).is_dir():
            found |= {p for p in Path(base).iterdir() if "ctr" in p.name.lower()}
    return found


def start_launcher(pkg: Path) -> list[str]:
    before = app_folders()
    log = pkg / "logs" / "launcher.log"
    proc = subprocess.Popen([str(pkg / "CTR Launcher.exe")], cwd=pkg, env=player_env())
    problems = []
    try:
        deadline = time.monotonic() + 60
        text = ""
        while time.monotonic() < deadline and proc.poll() is None:
            text = log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
            if "window:" in text:
                break
            time.sleep(1)
        time.sleep(15)  # WebView2 makes its data folder as the page loads
        text = log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
        print("launcher.log:\n  " + "\n  ".join(text.strip().splitlines()[-20:] or ["(none)"]))
        if proc.poll() is not None:
            problems.append(f"the launcher closed by itself (exit {proc.returncode & 0xFFFFFFFF:#x})")
        if "window:" not in text:
            problems.append("the launcher's log never named the WebView2 it drew with")
        if not (pkg / "webview-data").is_dir():
            problems.append("WebView2 kept no data in webview-data\\ beside the launcher")
        for folder in sorted(app_folders() - before):
            inside = sorted(str(p.relative_to(folder)) for p in folder.rglob("*"))
            problems.append(f"the launcher wrote outside its folder: {folder} "
                            f"({len(inside)} entries{': ' + ', '.join(inside[:8]) if inside else ''})")
    finally:
        subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"], capture_output=True)
    if not problems:
        print("launcher: started from its folder, WebView2 data beside it, nothing written elsewhere")
    return problems


def main() -> int:
    if os.name != "nt":
        raise SystemExit("this test runs on Windows (the package-test workflow)")
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    pkg = unpack(Path(sys.argv[1]))
    problems = check_contents(pkg)
    programs = [p for p in pkg.rglob("*") if p.suffix.lower() in (".exe", ".dll") and p.is_file()]
    problems += check_imports(programs, pkg)
    game, more = build_game(pkg)
    problems += more
    if game is not None:
        problems += check_imports([game], pkg)
        problems += start_game(game)
    problems += start_launcher(pkg)
    if problems:
        print(f"\n{len(problems)} problem(s):")
        for p in problems:
            print(f"  - {p}")
        return 1
    print("\nThe package needs nothing outside its folder but Windows and its WebView2.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

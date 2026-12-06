"""Tests for package_windows.py: WebView2 in the package, and the check that nothing outside it is needed."""

import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import package_windows as pkg  # noqa: E402
from test_recipe import tiny_pe  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)


def carried(rel: str) -> bool:
    return any(rel == p or (p.endswith("/") and rel.startswith(p)) for p in pkg.SOURCE_PATHS)


class PackageTests(unittest.TestCase):
    def test_every_included_file_is_in_the_package(self):
        """Play builds the game from source\\ alone: a header the game includes from outside SOURCE_PATHS (the
        externals/stb and externals/cgltf ones were) stops the player's first build."""
        missing = []
        for top in ("main.c", "game", "include", "platform"):
            path = ROOT / top
            files = [path] if path.is_file() else [f for f in path.rglob("*") if f.suffix in (".c", ".h", ".inc")]
            for f in files:
                for name in INCLUDE.findall(f.read_text(encoding="utf-8", errors="replace")):
                    # As the compiler looks: beside the including file, then the include path (CMakeLists.txt).
                    hit = next((c for c in (f.parent / name, ROOT / "include" / name) if c.is_file()), None)
                    if hit is None:
                        continue  # a system header, or one the build writes
                    rel = hit.resolve().relative_to(ROOT.resolve()).as_posix()
                    if not carried(rel):
                        missing.append(f"{f.relative_to(ROOT).as_posix()} includes {rel}")
        self.assertEqual(missing, [], "add these to SOURCE_PATHS here and in launcher/src-tauri/src/merges.rs")

    def test_run_files_stay_out_of_the_zip(self):
        for made in ["assets/ctr-u.bin", "build/ctr_native.exe", "logs/game.log", "memcards/card1.mcd",
                     "mods/a/b.bin", "fonts/hd/x.ttf", "debug/perf/summary.txt", "crashes/crashes.txt",
                     "webview-data/EBWebView/lockfile", "source.backup/main.c", "source.new/main.c",
                     "source.download.zip", "update-download-12-34/x.zip", "ctr_native.ini", "launcher.ini",
                     "CTR Launcher.exe.backup", "CTR Launcher.exe.backup.version", "CTR Launcher.exe.old",
                     "WebView2Loader.dll.old", "source.rolled/main.c", "compiler.backup/COMPILER.json",
                     "compiler.rolled/bin/clang.exe",
                     "webview2/.ctr-launcher-acl"]:
            self.assertTrue(pkg.run_only(Path(made)), made)
        for shipped in ["CTR Launcher.exe", "WebView2Loader.dll", "README.txt", "source/main.c",
                        "source/externals/stb/stb_truetype.h", "compiler/bin/clang.exe",
                        "webview2/msedgewebview2.exe"]:
            self.assertFalse(pkg.run_only(Path(shipped)), shipped)

    def test_only_windows_dlls_and_neighbours(self):
        with tempfile.TemporaryDirectory() as d:
            prog = Path(d) / "a.exe"
            prog.write_bytes(tiny_pe(["KERNEL32.dll", "api-ms-win-crt-heap-l1-1-0.dll", "libLLVM-19.dll",
                                      "VCRUNTIME140.dll", "WebView2Loader.dll"]))
            self.assertEqual(pkg.foreign_dlls(prog, {"libllvm-19.dll"}), ["VCRUNTIME140.dll", "WebView2Loader.dll"])

    def test_audit_names_what_is_missing(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d)
            (out / "compiler" / "bin").mkdir(parents=True)
            (out / "CTR Launcher.exe").write_bytes(tiny_pe(["USER32.dll", "ole32.dll"], 0x8664))
            (out / "compiler" / "bin" / "clang.exe").write_bytes(tiny_pe(["libLLVM-19.dll", "KERNEL32.dll"], 0x8664))
            (out / "compiler" / "bin" / "libLLVM-19.dll").write_bytes(tiny_pe(["ntdll.dll"], 0x8664))
            game = out / "ctr_native.exe"
            game.write_bytes(tiny_pe(["OPENGL32.dll", "msvcp140.dll"]))
            self.assertEqual(pkg.audit(out, game),
                             ["ctr_native.exe loads msvcp140.dll, which Windows doesn't have and the package doesn't carry"])
            game.write_bytes(tiny_pe(["OPENGL32.dll", "WINMM.DLL"]))
            self.assertEqual(pkg.audit(out, game), [])

    def test_webview2_from_a_folder(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            got = d / "download" / "Microsoft.WebView2.FixedVersionRuntime.142.0.3595.94.x64"
            got.mkdir(parents=True)
            (got / "msedgewebview2.exe").write_bytes(tiny_pe(["KERNEL32.dll"], 0x8664))
            (got / "EBWebView").mkdir()
            out = d / "out"
            out.mkdir()
            # The folder itself, or the one holding it (as it unpacks), both work.
            self.assertEqual(pkg.place_webview2(out, str(d / "download"), d / "cache", True), "142.0.3595.94")
            self.assertEqual(pkg.place_webview2(out, str(got), d / "cache", True), "142.0.3595.94")
            self.assertTrue((out / "webview2" / "msedgewebview2.exe").is_file())
            self.assertTrue((out / "webview2" / "EBWebView").is_dir())
            # A later run without --webview2 keeps it.
            self.assertEqual(pkg.place_webview2(out, None, d / "cache", True), "142.0.3595.94")

    def test_webview2_must_be_there_and_x64(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            with self.assertRaises(SystemExit) as stop:
                pkg.place_webview2(d / "out", None, d / "cache", True)
            self.assertIn("--no-webview2", str(stop.exception))
            (d / "rt").mkdir()
            (d / "rt" / "msedgewebview2.exe").write_bytes(tiny_pe([], 0x14C))
            with self.assertRaises(SystemExit) as stop:
                pkg.place_webview2(d / "out", str(d / "rt"), d / "cache", True)
            self.assertIn("x64", str(stop.exception))

    def test_package_readme_formats(self):
        text = pkg.README.format(cover=pkg.COVER_NONE, webview2=pkg.WEBVIEW2_GIVEN.format(version="142.0"))
        self.assertIn("webview2\\ holds Microsoft's own copy", text)
        self.assertIn(".iso", text)
        self.assertNotIn("{", text)


class LauncherEnv(unittest.TestCase):
    def test_build_paths_are_written_as_names(self):
        env = pkg.launcher_env({"CARGO_HOME": "/home/some one/.cargo", "RUSTFLAGS": "-C debuginfo=0"})
        flags = env["CARGO_ENCODED_RUSTFLAGS"].split("\x1f")
        self.assertEqual(flags[:2], ["-C", "debuginfo=0"])
        self.assertIn(f"--remap-path-prefix={Path('/home/some one/.cargo').resolve()}=cargo", flags)
        self.assertIn(f"--remap-path-prefix={pkg.ROOT}=ctr-native", flags)

    def test_encoded_flags_already_set_are_kept(self):
        env = pkg.launcher_env({"CARGO_ENCODED_RUSTFLAGS": "-Cfoo=a b\x1f-Cbar", "RUSTFLAGS": "ignored"})
        flags = env["CARGO_ENCODED_RUSTFLAGS"].split("\x1f")
        self.assertEqual(flags[:2], ["-Cfoo=a b", "-Cbar"])
        self.assertEqual(len(flags), 4)


if __name__ == "__main__":
    unittest.main()

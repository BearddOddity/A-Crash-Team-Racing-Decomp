# scripts/

One-command builds. Each runs from the repository root, wherever you call it from.

| Script | Does |
|---|---|
| `build.sh` | Linux: configure, build and test (32-bit, `build/`) |
| `build-msvc.bat` | Windows: MSVC x86 preset (`build-msvc-x86/`) |
| `build.bat` | Windows: MinGW i686 (`build/`) |
| `match.sh` | the byte-matching tool (`tools/matching/match.py`) |
| `package-linux.sh` | a Linux release archive of the last `build.sh` build |

Players don't need any of these: the launcher builds the game itself. Details: [docs/BUILDING.md](../docs/BUILDING.md).

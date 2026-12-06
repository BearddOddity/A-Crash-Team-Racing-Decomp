<!-- The notes of every release: .github/workflows/release.yml puts the version where {version} is. -->

**CTR Launcher for Windows**: the launcher, the game's source and its own compiler in one folder. Bring your own NTSC-U Crash Team Racing disc (`SCUS-94426`). No game files are included.

### Play
1. Download `CTR-Launcher-v{version}.zip` below and unzip it anywhere: a games folder, another drive, a USB stick. Nothing is installed.
2. Start `CTR Launcher.exe` and drop your disc image on the window: the `.bin`, its `.cue`, a raw `.iso`, or the folder holding it.
3. Press **Play**. The first Play compiles the game on your PC (about a minute), then starts it.

Needs 64-bit Windows 10 or 11 with Microsoft Edge WebView2. Windows 11 and updated Windows 10 already have it. If a PC lacks it, the launcher says so: install the WebView2 Runtime from Microsoft.

### Portable
Everything the launcher and game write stays inside the folder: settings, memory cards, logs, crash reports and the window's own data. To remove it, delete the folder.

### Only CTR
The launcher and the game check the disc's serial number. Only the NTSC-U release (`SCUS-94426`) plays. The PAL and Japanese releases are named and refused, and so is any other disc.

### Updates
**Settings > Check for Update** offers the next release when there is one. It swaps in the new launcher, source and compiler, keeps your settings and memory cards, and can roll back.

### Checked for this release
- **Fresh Windows** (the **package test** workflow): this zip, unpacked on a clean Windows machine with only Windows on its PATH. Checked there:
  - every program loads only Windows' own DLLs or ones beside it;
  - the game builds with the zip's compiler alone, and starts;
  - the launcher writes nothing outside its folder.
- **Virus scans**: ClamAV over the repository and this zip (the **virus scan** workflow), and VirusTotal's antivirus engines on this zip (the table at the end of these notes).
- **Nothing that isn't ours**: no cover art, disc data, fonts or settings are in the zip.

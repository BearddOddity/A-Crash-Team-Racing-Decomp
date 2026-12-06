# game/

The game itself: C decompiled from Crash Team Racing's PlayStation executable (NTSC-U, `SCUS_944.26`), one file or
folder per system, named as the CTR-ModSDK decompile names them (`CAM`, `COLL`, `LOAD`, `MAIN`, `Vehicle`, `UI`, ...).

- **Byte-matching.** Built with the PS1's own compiler (GCC 2.8.1 + maspsx), these files give the retail exe's exact
  bytes. `tools/matching/` proves it, and `metadata/retail/ntsc-u-926/match_lock.json` holds the proof.
- **Native.** The same files build for PC (`main.c` includes them through `game_unity.h`). PC-only code sits behind
  `#ifdef CTR_NATIVE`, so the PS1 build never changes.
- **Overlays.** `221`-`233` are the overlay binaries the game swaps in from the disc (end-of-race menus, the track
  renderers for 1-4 players, ...): [docs/OVERLAYS.md](../docs/OVERLAYS.md).
- `zGlobal_*.c` are the executable's data sections: [docs/DATA_SECTIONS.md](../docs/DATA_SECTIONS.md).

Rule of this fork: the game's own logic is never changed. Every PC addition is opt-in and lives in `platform/`.

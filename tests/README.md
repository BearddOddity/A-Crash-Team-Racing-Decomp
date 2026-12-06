# tests/

Unit tests of the PC layer, each a small program `ctest` runs (`CMakeLists.txt` lists them). They need no disc.
`python3 tools/check.py --sanitize` runs them again under AddressSanitizer and UndefinedBehaviorSanitizer (and
LeakSanitizer on Linux).

| Test | Checks |
|---|---|
| `native_config_test.c` | `ctr_native.ini` reading and writing |
| `native_mods_test.c`, `native_hd_skins_test.c` | mods folders, skins and HD skins |
| `native_font_test.c` | HD text letters |
| `native_crash_words_test.c` | crash error codes and their advice |
| `native_disc_serial_test.c` | the disc's serial number (only CTR plays) |
| `native_precise_test.c`, `native_track_vis_test.c` | precise vertices and track visibility |
| `gte_gpl_shift_regression.c`, `prim_arena_test.c`, `visibility_raw_copy_regression.c`, `particle_renderer_smoke.c` | regressions found and fixed before |

All the checks: [docs/REGRESSION.md](../docs/REGRESSION.md).

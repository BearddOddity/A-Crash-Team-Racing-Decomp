# platform/

The PC side: everything that stands in for the PlayStation, plus the opt-in PC features. All of it is C17, built into
the game through `main.c`.

| Area | Files |
|---|---|
| PS1 hardware and SDK | `native_gpu*.c`, `native_gte_core.c`, `gte_*.c`, `native_libgpu.c`, `native_libgte.c`, `native_libspu.c`, `native_libpad.c`, `native_libapi.c`, `native_libetc.c`, `native_cd.c`, `native_memory.c` |
| Picture | `native_renderer.c` (OpenGL 3.3), `native_glad.c`, `native_layers.c`, `native_smooth.c` (60 fps pictures), `native_hd_*.c` (HD skins), `native_font*.c` (HD text) |
| Sound | `native_audio.c` (SPU voices, reverb, CD-XA music) |
| Disc and files | `native_assets.c`, `native_disc_image.c`, `native_disc_serial.c` (only CTR plays), `native_mods.c`, `native_skins.c` |
| Input and saves | `native_input.c`, `native_memcard*.c`, `native_savestate.c`, `native_checkpoint*.c`, `native_state.c` |
| Settings and extras | `native_config.c` (`ctr_native.ini`), `native_extras.c` (cheats, unlocks) |
| Reports and checks | `native_crash*.c` (crash reports and error codes), `native_log.c`, `native_perf.c`, `native_frame_dump.c`, `native_replay_scheduler.c` |
| Window | `native_platform.c` (SDL3 window, frame loop) |

Their headers are in [`include/platform/`](../include/platform). Settings: [docs/SETTINGS.md](../docs/SETTINGS.md).

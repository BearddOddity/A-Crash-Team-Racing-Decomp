# Replays

Use this for bug reports in internal builds.

## Quick State

- `F5`: save `debug/states/quick.ctrstates`
- `F8`: load `debug/states/quick.ctrstates`

## Record

```sh
build/ctr_native --record
```

Windows: use `build\ctr_native.exe` instead.

Normal saves live in `memcards/slot0`.

When recording starts, the CTR save files from `memcards/slot0` and `slot1` are copied to `memcard.seed`. The game records with a writable copy named `memcard.recording`, so saves and ghosts made while recording stay in the report.

To choose when recording starts:

```sh
build/ctr_native --record --toggle
```

- Press `F9` to start.
- Press `F10` to stop.

For more detailed reports:

```sh
build/ctr_native --record --detailed
```

You can combine both:

```sh
build/ctr_native --record --toggle --detailed
```

## Play Back

Use the command written in that folder's `metadata.txt`.

It looks like:

```sh
build/ctr_native --replay "debug/reports/20260605/ctr-123456/input.ctrreplay"
```

Playback creates a fresh writable `memcard.playback` from `memcard.seed` every run and does not touch your real saves.

If a developer asks you to bypass header identity checks:

```sh
build/ctr_native --replay "debug/reports/20260605/ctr-123456/input.ctrreplay" --replay-bypass-header
```

## Regression Check

Every replay you keep is a regression test. Playback compares the game's state each frame, so a change that alters
gameplay shows as `divergence at replay frame N`:

```sh
python3 tools/replay_check.py --replays debug/reports
```

It plays each `*.ctrreplay` with `--replay-bypass-header` (the replay names the build that recorded it) and
`--replay-fast`: VBlanks are emitted as fast as the host runs, while game time stays the replay's, so a replay takes
seconds instead of minutes. The last lines of a playback give the throughput:

```text
[CTR Replay] replay finished after 5400 frames
[CTR Replay] 12.40 s wall, 435.5 game frames/s (unthrottled)
```

Run it with a sanitizer build (`tools/check.py --sanitize --replays debug/reports`) to catch memory errors and leaks
as well. Replays come from your own copy of the game: keep them out of the repository.

## Replays From Another Build

A replay starts from the checkpoint taken when recording began (`state.ctrstates`), which holds the game's memory as
it was, function pointers included: thread ticks, driver states, menu callbacks. Another build (a newer commit, the
sanitizer build) has its functions and data elsewhere, so each checkpoint also carries the function map of the build
that wrote it (`platform/native_function_map.inc`: every game function by a hash of its name). Restoring turns each
stored function address into this build's address of the same function, and each data pointer into the same offset
of the same region. When the build differs the log says what that took:

```text
[CTR State] checkpoint from another build or load address: 412 function pointer(s) in fields and 96 in static data found by name, 0 not a game function (code anchor shift), 0 pointer(s) outside every region
```

A pointer it could not translate (a platform callback, a pointer outside every region) is named under that line with
its address, and `tools/replay_check.py` prints those lines under the replay. Run `python3 tools/gen_function_map.py`
after adding or removing a game function (`tools/check.py` fails while the map is out of date).

Checkpoints are version 6 from the function map on: a replay recorded by an older build says `invalid rolling
checkpoints`. Record it again.

## Visual Check

A replay also checks the picture. `tools/debug/visual_check.py` plays one twice, at the PlayStation's resolution and in HD
(`--render-scale`, CRT off), dumps the same frames from both and marks where they differ by more than sharpness: a
seam or gap in the track, a HUD piece out of place, a wrong colour.

```sh
python3 tools/debug/visual_check.py --replay debug/reports/coco.ctrreplay --scale 6
python3 tools/debug/visual_check.py --replay debug/reports/coco.ctrreplay -- --hd-text   # HD text on in the HD run
```

**Testing ground: the game's own demo.** Left alone on the title screen, the game plays a race by itself.
`--demo` (the launcher's DEMO MODE) starts that race as soon as the main menu is up. Record it once
(`ctr_native --record --demo`, touch nothing, close the game when the race ends) and it is the same race every time,
with no driving needed: the replay to check every visual change against. The tools add `--demo` back on playback
(its `metadata.txt` says it was recorded with it).

**Demo playground.** In a `--demo` game, keys turn the demo into a test ground for the AI and the tracks, with
nobody driving. Nothing changes until one is pressed. Then the 60 second cut is off: each race runs to its end and
the next track follows, with the next line-up of racers. Each new race goes the game's own way: back through the
title screen for a moment, then the demo race, as the 60 second cut does. Pad buttons still leave the demo, as on the PS1.

| Key | Does |
| --- | --- |
| `Page Down` / `Page Up` | next / previous track (all 18, Turbo Track and Slide Coliseum too), then the 5 adventure hubs |
| `Home` | same track again, next line-up of racers |
| `Tab` | camera follows the next racer (in a hub: the next spot) |
| `End` | track-side cameras / chase camera |

`--demo-loop` starts with the playground on; `--demo-track N` (0-17: Dingo Canyon, Dragon Mines, Blizzard Bluff,
Crash Cove, Tiger Temple, Papu's Pyramid, Roo's Tubes, Hot Air Skyway, Sewer Speedway, Mystery Caves, Cortex
Castle, N. Gin Labs, Polar Pass, Oxide Station, Coco Park, Tiny Arena, Slide Coliseum, Turbo Track) races there
first. 18-22 are the adventure hubs (Gem Stone Valley, N. Sanity Beach, The Lost Ruins, Glacier Park, Citadel
City): no AI drives there, so the kart is set down on the hub's ground spot by spot (one per 8192-unit square) and
turned a quarter round each second, the camera behind it looking all round; the log names each spot
(`demo hub spot N/M at x y z`). With `--demo-loop` the next hub follows the last spot. Replays do not record the
keys: record the plain `--demo` for a replay to check against.

`--hidden` runs the game with no window and no sound, for tools that only read its frames, e.g. a RenderDoc
pass over every track: `renderdoccmd capture -w ctr_native.exe --hidden --demo --demo-track N`.

Results land in `debug/visual-check`: `report.txt`, and `frame-NNNNNN-marked.png` with the differing blocks in
magenta. `F12` in a game dumps the next frame the same way (`debug/frames`). To see what was drawn at a marked spot:

```sh
python3 tools/debug/frame_dump.py debug/visual-check/hd/frame-000900.txt --at 160,180
```

# tools/

| Path | What |
|---|---|
| `check.py` | every regression check in one command (`--sanitize` adds the sanitizer build): [docs/REGRESSION.md](../docs/REGRESSION.md) |
| `replay_check.py` | plays recorded replays back and fails on a changed result: [docs/REPLAYS.md](../docs/REPLAYS.md) |
| `gen_function_map.py` | writes `platform/native_function_map.inc`, so replays and save states carry across builds |
| [`matching/`](matching) | the byte-matching pipeline: builds `game/` with the PS1 compiler and compares it to the retail exe |
| [`launcher/`](launcher) | the launcher's package (`package_windows.py`), its compiler cut and its build recipe |
| [`debug/`](debug) | picture tools: frame dumps (`frame_dump.py`), track cracks (`crack_check.py`), HD vs PS1 (`visual_check.py`), HD text (`font_check.py`) |
| [`hooks/`](hooks) | the git pre-commit hook (`git config core.hooksPath tools/hooks`) |
| `fonts/`, `readme/` | the built-in HD letters (`trace_guide.py`) and the README's pictures (`make_images.py`) |

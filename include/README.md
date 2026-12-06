# include/

Headers for the game and the PC layer.

- **The game's headers** (`common.h`, `namespace_*.h`, `game_layouts.h`, `regionsEXE.h`, `functions.h`, `ctr_*.h`):
  its structs, globals and function declarations, as the decompile names them.
- **[`platform/`](platform)**: the PC layer's headers, one per `platform/native_*.c`.
- **`psx/`** and **`psn00bsdk/`**: PlayStation SDK types, GTE macros and inline helpers
  ([PSn00bSDK](https://github.com/Lameguy64/PSn00bSDK), license in its folder).

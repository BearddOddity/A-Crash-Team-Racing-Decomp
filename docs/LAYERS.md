# Render layers

Every polygon of a frame belongs to one layer:

| Layer | What |
|---|---|
| `hud` | HUD, menus, text, 3D wumpa counter, start lights, split-screen lines, checkered flag |
| `track` | level geometry (DrawLevelOvr) |
| `sky` | sky box, sky glow, screen clear |
| `models` | karts, characters, objects (RenderBucket), tires, shadows |
| `effects` | weather, particles, stars, confetti, fades, heat warp |

**Off by default.** Nothing hidden, no view picked: the frame is drawn as the disc draws it.
The PS1 build is unchanged (`NATIVE_LAYER_MARK` is nothing there; the match lock passes).

## Use

- **F6**: cycle views. normal, tinted (hud yellow, track green, sky blue, models red, effects pink), each layer alone, no HUD.
- **ctr_native.ini**: `hide_layers = hud` (or `hud,sky`) hides those layers every frame.

## How a polygon's layer is known

No game logic changes. The game builds a frame's polygons one phase at a time into its polygon memory
(`MainFrame_RenderFrame`). `NATIVE_LAYER_MARK(layer)` at each phase notes where that phase's polygons start
(`platform/native_layers.c`). The GPU walk (`platform/native_gpu.c`) looks a packet's address up in those marks.
Anything the walk reaches through the HUD's own list (the first 6 entries of the frame's OT) is the HUD,
wherever it was made (so the HUD's 3D models count as HUD).

Hidden polygons are made zero size, so draw order and batching stay as they are.

## Next

- HUD drawn into its own screen-size target, laid over the 3D: crisp at any render scale.
- Per-layer mod hooks (replace, filters).
- Layer ids in the F12 frame dump.

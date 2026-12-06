# Game settings

Everything the game reads at start: `ctr_native.ini`, environment variables and the command line. The launcher's Settings pages write the same file.

The game reads `ctr_native.ini` beside its data (the launcher writes it), then
`CTR_NATIVE_*` environment variables, then the command line. Hand edits work:

```
[video]
width = 1920
height = 1080
fullscreen = 0
widescreen = 1        ; 0 = 4:3 pillarboxed
vsync = 1
frame_rate = 30       ; 60 = a picture halfway between each two of the game's own; the game still runs at 30 (race speed and clock unchanged)
[graphics]
upscale = fsr         ; sharp | smooth | fsr
sharpness = medium    ; low | medium | high (FSR only)
antialiasing = fxaa   ; off | fxaa
crt = off             ; off | scanlines | curved | true (Tube TV)
brightness = 0        ; -2 .. 2
texture_filter = 0    ; bilinear filtering in 3D
precise_vertices = 1  ; 1 = no vertex wobble (3D points not rounded to whole pixels); 0 = PS1 wobble
perspective_textures = 1 ; 1 = no texture warping (textures laid on in perspective); 0 = PS1 warping
fill_slits = 1        ; 1 = thin slits of sky between two track pieces (holes in the levels, the PS1 shows them too) closed above the PS1's resolution; 0 = shown
hd_skins = 0          ; 1 = a worn skin's model_hd.glb (high-poly mesh, full-size textures) is drawn in its place
integer_scale = 0     ; same-height scanlines, only where they fill the window exactly (never zooms or cuts)
hd_text = 0           ; 1 = the disc's own letters rebuilt smooth at 8x (same shapes, colours, outline), drawn at the screen's size
hd_assets = 0         ; 1 = the HUD's art (portraits, place numbers, icons) rebuilt the same way; apart from hd_text; also drawn at the screen's size
font =                ; HD text's letters: empty or crash-a-like = the classic Crash font (built in); disc = each letter from the disc's own pixels; or a .ttf / .otf in fonts_dir
fonts_dir = fonts     ; where the fonts are (the launcher names its data folder's fonts\)
[input]
keyboard = 1
controller = 1
xbox = 1
playstation = 1
other = 1             ; pads SDL has no layout for (generic USB pads, sticks, wheels): a standard layout
menu_circle_back = 0  ; 1 = in menus Circle (B) goes back and only Cross (A) confirms; 0 = the PS1's (Circle confirms too)
vibration = 1
; Bindings (the launcher's Controls > Bind pages), one per PlayStation button: cross square circle triangle
; l1 r1 l2 r2 l3 r3 start select up down left right. Left out = the game's own key or pad button.
key_cross = C         ; an SDL key name (C, Left Shift, Keypad 8, Semicolon, Hash), Mouse Left / Right / Middle / X1 / X2, or none
key_l1 = Left Shift
pad_cross = south     ; by where it sits: south east west north, leftshoulder rightshoulder lefttrigger righttrigger,
pad_l1 = leftpaddle1  ; leftstick rightstick back start guide misc1, dpup dpdown dpleft dpright, leftpaddle1 rightpaddle1
pad_right = +leftx    ; leftpaddle2 rightpaddle2 (back grips: a Steam Controller's L4/R4), touchpad, a stick's half
                      ; (-leftx = left stick left, +lefty = down), or none. Every pad plugged in uses the same.
```

Command line: `--config FILE`, `--width N`, `--height N`, `--resolution WxH`,
`--fullscreen`, `--windowed`, `--widescreen`, `--no-widescreen`, `--vsync`,
`--no-vsync`, `--frame-rate 30|60`, `--upscale sharp|smooth|fsr`, `--aa off|fxaa`,
`--crt off|scanlines|curved|true`, `--no-keyboard`, `--no-controller`, `--no-xbox`,
`--no-playstation`, `--no-other-pads`, `--menu-circle-back`. Environment: `CTR_NATIVE_WIDTH`, `_HEIGHT`, `_FULLSCREEN`,
`_ASPECT` (`4:3`, `16:9`, `16:10`), `_KEYBOARD`, `_GAMEPAD`.

Controllers need no Steam. SDL reads Xbox pads (XInput, Windows.Gaming.Input), DualShock 3/4 and DualSense,
Switch Pro, Joy-Cons and Switch 2 pads, 8BitDo, Stadia, Luna, the Steam Controller (both models, USB,
Bluetooth or the dongle) and the Steam Deck over HID, and every other pad through DirectInput. A pad none of
those know gets a standard layout (`other`); a `gamecontrollerdb.txt` (SDL's format) in the folder the game
starts in or beside the exe maps one by hand. With Steam open, Steam Input owns the Steam Controller and gives
the game its own virtual pad, which works the same.

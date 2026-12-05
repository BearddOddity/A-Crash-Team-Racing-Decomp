#ifndef CTR_NATIVE_SMOOTH_H
#define CTR_NATIVE_SMOOTH_H

// 60 fps without a faster game (platform/native_smooth.c): [video] frame_rate = 60 draws one in-between picture
// between two of the game's own frames. The game still runs 30 times a second.

struct GameTracker;
struct GamepadSystem;

// Set while the in-between picture is drawn: everything it changes is put back after, and it makes no sound.
extern int g_nativeSmoothPass;

// Before the game's frame is drawn: draws and shows the picture halfway between the last frame and this one.
void NativeSmooth_Frame(struct GameTracker *gGT, struct GamepadSystem *gGamepads);
// After the game's frame is drawn: keeps where everything was, for the next in-between picture.
void NativeSmooth_Capture(struct GameTracker *gGT);

#endif

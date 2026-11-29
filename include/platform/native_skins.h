#ifndef PLATFORM_NATIVE_SKINS_H
#define PLATFORM_NATIVE_SKINS_H

// Skins and costumes: a character's kart and driver model taken from a mod folder instead of the disc, only for the
// skins ctr_native.ini's [mods] skins turns on (none by default, so the game draws its own). The disc is never
// changed: the skin is read beside it, and turned off the character is the original again.
//
// A skin is a folder in mods/ (ctr_native.ini's mods_dir) holding
//   mod.ini     kind = skin, character = crash (the game's own name for one of the 16 racers: crash, cortex, tiny,
//               coco, ngin, dingo, polar, pura, pinstripe, papu, roo, joe, ntropy, pen, fake, oxide), name = ...
//   model.ctr   the model, as CTR-tools writes a .ctr (or <character>.ctr)
//   model_hd.glb  optional, read only with [graphics] hd_skins on: the same racer as a modern mesh (mod.ini's
//               hd = <file> names another; hd_unit = Blender units per CTR unit, 0.01 by default). See
//               native_hd_skins.h. A skin may have only this: the disc's model is then kept under it.
// [mods] skins are worn from the start (a later one for the same racer wins); [mods] costumes are read too but worn
// only when a player picks one on the character select screen (L1 / R1 cycles Original and the racer's skins).

#define NATIVE_SKINS_CHARACTERS 16
#define NATIVE_SKINS_MAX 64
#define NATIVE_SKINS_LABEL_BYTES 24

// Reads [mods] skins and costumes and loads each skin's model. Logs what it found.
void NativeSkins_Init(void);
// The racer's model to draw: its skin when one is on for character `name` (the disc's model `disc` there too, its id
// and name copied onto the skin), else `disc`. Both are struct Model *.
void *NativeSkins_ForModel(const char *name, void *disc);
// 1 when a skin is on for character `name`.
int NativeSkins_Wears(const char *name);
// How many skins character `name` has to pick from (worn or not).
int NativeSkins_Costumes(const char *name);
// Puts on the racer's next skin (dir 1) or the one before (-1), Original among them. 1 when it has any.
int NativeSkins_Cycle(const char *name, int dir);
// What the racer wears, as the game's font draws it ("GOLD CRASH", "ORIGINAL"); NULL when it has no skins.
const char *NativeSkins_WornLabel(const char *name);
// The HD model the racer's worn skin has, or NULL (none, or [graphics] hd_skins off). A struct NativeHdSkin.
const struct NativeHdSkin *NativeSkins_WornHd(const char *name);
// How many characters have a skin on.
int NativeSkins_Count(void);
// The character index (0..15, the order above) a name is, or -1.
int NativeSkins_CharacterIndex(const char *name);
// Relocates a .ctr file read whole (bytes, size) in place: 1 when it is a well-formed model file, its model at *model.
int NativeSkins_Relocate(unsigned char *bytes, unsigned int size, void **model);

#endif

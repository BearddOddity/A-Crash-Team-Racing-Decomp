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
// One skin per character: a later one in the list wins.

#define NATIVE_SKINS_CHARACTERS 16

// Reads [mods] skins and loads each skin's model. Logs what it found.
void NativeSkins_Init(void);
// The racer's model to draw: its skin when one is on for character `name` (the disc's model `disc` there too, its id
// and name copied onto the skin), else `disc`. Both are struct Model *.
void *NativeSkins_ForModel(const char *name, void *disc);
// 1 when a skin is on for character `name`.
int NativeSkins_Wears(const char *name);
// How many characters have a skin on.
int NativeSkins_Count(void);
// The character index (0..15, the order above) a name is, or -1.
int NativeSkins_CharacterIndex(const char *name);
// Relocates a .ctr file read whole (bytes, size) in place: 1 when it is a well-formed model file, its model at *model.
int NativeSkins_Relocate(unsigned char *bytes, unsigned int size, void **model);

#endif

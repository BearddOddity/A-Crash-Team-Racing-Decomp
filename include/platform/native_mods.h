#ifndef PLATFORM_NATIVE_MODS_H
#define PLATFORM_NATIVE_MODS_H

// Mods: files that take the place of BIGFILE.BIG's own, read from mods/<mod>/ (ctr_native.ini's mods_dir), as CTR-tools
// (github.com/BearddOddity/CTR-tools) extracts and rebuilds them. Only the mods ctr_native.ini's [mods] enabled
// names are read, in that order (a later one wins), so with none the game reads only the disc.
//
// A mod's file is found by the path <mods_dir>/bigfile.txt gives its BIGFILE index ("042=levels\tracks\...\data.lev",
// the CTR-tools file list the launcher puts there), or by its index alone: mods/<mod>/bigfile/042.bin.

#define NATIVE_MODS_MAX_ENTRIES 1024

// Reads [mods] enabled and finds every file the mods replace. Logs what it found.
void NativeMods_Init(void);
// 1 and the file's size when a mod replaces BIGFILE entry `index`.
int NativeMods_Size(int index, unsigned int *size);
// Reads the replacing file into dst (size bytes, as NativeMods_Size gave). 1 on success.
int NativeMods_Read(int index, void *dst, unsigned int size);
// How many BIGFILE entries mods replace.
int NativeMods_Count(void);

#endif

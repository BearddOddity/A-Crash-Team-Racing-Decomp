#ifndef PLATFORM_NATIVE_MEMORY_H
#define PLATFORM_NATIVE_MEMORY_H

#include <macros.h>

void Platform_ConfigureMempackArena(void);
void Platform_RepairResidentPointers(s32 activeMempackIndex);
void *Platform_GetMempackBacking(void);
int Platform_GetMempackBackingSize(void);

// Extended primitive memory (native only; platform/native_memory.c says how it works).
struct PrimMem;
void NativePrimMem_ConfigureFromArgs(int argc, char **argv);
void NativePrimMem_Bind(struct PrimMem *primMem);
u32 NativePrimMem_LinkBytes(const struct PrimMem *primMem);
void NativePrimMem_NoteFrame(const struct PrimMem *primMem);
void NativePrimMem_Report(void);

// Extended clip memory (native only; platform/native_memory.c says how it works).
u8 *NativeClipMem_Bind(s32 player, s32 numPlayers, u8 *retailBuffer, u32 retailBytes);
u32 NativeClipMem_Bytes(const u8 *start, u32 retailBytes);
void NativeClipMem_NoteUse(u32 usedBytes, u32 retailBytes);
void NativeClipMem_NoteDropped(void);
void NativeClipMem_Report(void);

#endif

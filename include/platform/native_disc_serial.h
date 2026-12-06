#ifndef NATIVE_DISC_SERIAL_H
#define NATIVE_DISC_SERIAL_H

// The disc's serial number, from the BOOT line of its SYSTEM.CNF ("BOOT = cdrom:\SCUS_944.26;1" -> SCUS-94426), and
// whether it is Crash Team Racing (beard 2026-12-06: only CTR's serial numbers build and play). CTR Native's code is
// the NTSC-U release's, so only NATIVE_DISC_SERIAL_PLAYS plays; the other releases are named so the player is told
// which one they have. Keep the list the same as the CTR Launcher's (launcher/src-tauri/src/disc.rs, CTR_SERIALS).
// Nothing here reads a file, so tests/native_disc_serial_test.c runs it alone.

#include <stddef.h>

#define NATIVE_DISC_SERIAL_PLAYS "SCUS-94426"
#define NATIVE_DISC_SERIAL_SIZE  16

// SYSTEM.CNF's bytes -> the boot program's file name in upper case ("SCUS_944.26", at most 31 characters) and its
// serial number ("SCUS-94426"). 0 when there is no BOOT line, or the name is no serial (four letters, then five
// digits).
int NativeDiscSerial_FromSystemCnf(const unsigned char *data, size_t size, char *bootName, size_t bootNameSize, char *serial,
                                   size_t serialSize);

// "NTSC-U", "PAL" or "NTSC-J" for one of CTR's serial numbers, NULL for any other.
const char *NativeDiscSerial_CtrRelease(const char *serial);

#endif

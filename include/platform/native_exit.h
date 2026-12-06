#ifndef NATIVE_EXIT_H
#define NATIVE_EXIT_H

// The game's exit codes when it can't start (main.c). The CTR Launcher reads them and says what went wrong and what
// to try (launcher/src-tauri/src/crashes.rs, exit_words): keep the two lists the same. A crash ends the game with
// Windows' own exception code (0xC0000005, ...) once its report is written (platform/native_crash.c). Codes 1 to 3
// are left alone: older builds ended every failed start with 1, and the C runtime's abort() ends with 3.
enum NativeExit
{
	NATIVE_EXIT_OK = 0,
	NATIVE_EXIT_NO_FOLDER = 20, // the game's own folder could not be found or entered
	NATIVE_EXIT_NO_DISC = 21,   // the disc's files are missing or unreadable
	NATIVE_EXIT_NO_WINDOW = 22, // no window or no OpenGL 3.3 (the graphics driver)
	NATIVE_EXIT_BAD_OPTION = 23, // a command-line option the game could not use
	NATIVE_EXIT_WRONG_DISC = 24  // not Crash Team Racing NTSC-U by its serial number (NativeAssets_CheckDisc)
};

#endif

#ifndef NATIVE_CRASH_H
#define NATIVE_CRASH_H

// Crash reports (platform/native_crash.c). When the game crashes it writes crashes/crash-<date>_<time>.txt beside its
// settings file: what went wrong, the function it was in and the calls that led there (by name), the game's state
// (level, mode, frame), the settings and the log's last lines; on Windows a .dmp minidump beside it, and one line per
// crash in crashes/crashes.txt, the list the CTR Launcher's Crashes tab reads. The newest 30 reports are kept.
// Each report opens with an error code to quote (60FPS-READ: what crashed, then how), what happened and what to try,
// in words a player reads (native_crash_words.c); crashes.txt carries them too.

// First thing in main: catches a crash from then on. `argc`/`argv` name the settings file (--config).
void NativeCrash_Install(int argc, char **argv);

// Where the reports go once the game knows (the settings file's folder); before that, the current folder's crashes\.
void NativeCrash_SetConfigPath(const char *configPath);

// The newest report this run wrote, or "" (for the log's last line).
const char *NativeCrash_LastReport(void);

#endif

/* Felix ScreenMates Revived: our winmm.dll, loaded by the unchanged BRISCOLA.EXE (The Felix ScreenMates, AdTools
   1999) from its own folder. */
#pragma once
#include <windows.h>

/* log.c: felix_log.txt next to the game. FELIX_LOG_LEVEL=0 off, 1 (default) important, 2 debug, 3 trace. */
extern int g_log_level;
void log_open(void);
void log_line(const char *fmt, ...);
#define log_debug(...) do { if (g_log_level >= 2) log_line(__VA_ARGS__); } while (0)
#define log_trace(...) do { if (g_log_level >= 3) log_line(__VA_ARGS__); } while (0)

/* main.c */
extern char g_dir[MAX_PATH];            /* game folder, with a trailing backslash */
extern char g_ini[MAX_PATH];            /* our settings: FelixScreenMates.ini in the game folder */
void hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig);
void game_path(char *out, const char *name);  /* name relative to the game folder -> full path */

/* winmm_fwd.c (generated) */
void winmm_forward_init(HMODULE sys);

/* system.c: the game keeps its settings in its folder and never writes to Windows (registry, Program Files,
   Start menu, VirtualStore) */
void system_install_hooks(HMODULE exe);

/* screen.c: the mate's windows become per-pixel transparent layered windows, and the game sees a screen made
   smaller by the scale factor, so the mate is drawn larger on high resolution screens */
void screen_install_hooks(HMODULE exe);

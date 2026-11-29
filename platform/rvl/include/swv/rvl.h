/* platform/rvl: extras beyond the lead's contract (swv/platform.h).
 * Everything here is C linkage. See docs/rvl_platform.md. */
#ifndef SWV_RVL_H
#define SWV_RVL_H
#include <stddef.h>
#include "swv/platform.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- OS / scheduler ---------------------------------------------------
 * Adopt the calling host thread as the Wii main thread (priority 16) and
 * start the interrupt dispatcher and timer threads. Idempotent. The first
 * OS call that needs a current thread does this lazily, but boot should
 * call it explicitly from the process main thread. */
void swv_os_init(void);

/* Scheduling point for long-running platform/game loops: delivers pending
 * interrupt callbacks and yields to a higher-priority ready thread.
 * Cheap (one atomic load) when nothing is pending. */
void swv_sched_check(void);

/* 1 if the calling host thread is a Wii thread (OSCreateThread'ed or the
 * adopted main thread). */
int swv_is_wii_thread(void);

/* Ticks (bus clock / 4 = 60.75 MHz) since swv_os_init, monotonic. */
long long swv_ticks_now(void);

/* Power / reset buttons: queue the game's OSSetPowerCallback /
 * OSSetResetCallback callback as an interrupt (e.g. on window close). */
void swv_os_press_power(void);
void swv_os_press_reset(void);

/* What OSRestart / OSShutdownSystem / OSReturnToMenu / OSReturnToDataManager
 * do. kind: 0 shutdown, 1 restart (code in arg), 2 return to menu,
 * 3 return to data manager. Default handler: exit(0). The handler must not
 * return (if it does, the process exits). */
typedef void (*swv_exit_handler)(int kind, unsigned arg);
void swv_os_set_exit_handler(swv_exit_handler fn);

/* OSReport sink: 0 = quiet, 1 = stdout (default). SWV_OSREPORT=0 env too. */
void swv_os_set_report(int enabled);

/* ---- memory map ------------------------------------------------------- */
/* 1 once swv_mem_init() succeeded. */
int swv_mem_mapped(void);

/* ---- DVD ---------------------------------------------------------------
 * Resolve a disc path (as the game passes it; case-insensitive, leading
 * '/' optional, relative to the DVD current dir) to a host path.
 * Returns 1 and writes a NUL-terminated host path if it names a file,
 * 0 otherwise. Usable from any host thread (CRI, audio). */
void swv_set_dcflush_hook(void (*fn)(const void *, unsigned int));
int  swv_dvd_resolve(const char *disc_path, char *host_path, size_t n);
/* Same for an entry number (DVDConvertPathToEntrynum / DVDFileInfo.startAddr). */
int  swv_dvd_entry_host_path(int entrynum, char *host_path, size_t n);
/* Number of FST entries (root included) after DVDInit, 0 before. */
int  swv_dvd_entry_count(void);
/* Log every DVDOpen/DVDConvertPathToEntrynum lookup (default: failures only;
 * SWV_DVD_LOG=1 env too). */
void swv_dvd_set_log(int all);

/* ---- per-user folder and NAND ------------------------------------------
 * Everything the game keeps per user is in one folder (UTF-8 paths):
 * swv_user_set_dir (the game's --user-dir), else $SWV_USER_DIR, else
 * %APPDATA%\SakuraWarsV on Windows, $XDG_DATA_HOME/SakuraWarsV
 * (~/.local/share/SakuraWarsV) on Linux; its sub-folders are save/ (NAND),
 * config/ and cache/ (aurora's userPath / cachePath) and logs/ (the log file
 * when the program's folder cannot be written). docs/options.md, "Where the
 * game keeps things". Set before the first swv_user_dir / NANDInit call.
 * swv_user_subdir: <user>/<name>, created; writes it to out (n bytes) and
 * returns its length. */
void        swv_user_set_dir(const char *path);
const char *swv_user_dir(void);
size_t      swv_user_subdir(const char *name, char *out, size_t n);

/* Save directory: swv_nand_set_root (the game's --save DIR), else
 * $SWV_SAVE_DIR, else <user>/save. The title's NAND home dir maps to <root>/,
 * /tmp to <root>/tmp/, anything else to <root>/nand/<path>. Call before
 * NANDInit. */
void        swv_nand_set_root(const char *path);
const char *swv_nand_root(void);

/* ---- SC (system configuration) -----------------------------------------
 * Language: Wii ids (0 JP, 1 EN, 2 DE, 3 FR, 4 ES, 5 IT, 6 NL, ...), default 1
 * (env SWV_LANGUAGE). SCGetAspectRatio always reports 4:3 (the game never asks).
 * Sound mode: 0 mono, 1 stereo (default), 2 surround. */
void swv_sc_set_language(int lang);
void swv_sc_set_sound_mode(int mode);

#ifdef __cplusplus
}
#endif
#endif

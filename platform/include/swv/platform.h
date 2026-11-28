/* Cross-layer contract between the PC platform layers (rvl/os, gfx, snd, boot).
 * Owned by the lead; change only by agreement. Everything is C linkage. */
#ifndef SWV_PLATFORM_H
#define SWV_PLATFORM_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---- memory map (platform/rvl) ---------------------------------------
 * Must run first in the process, before aurora/Dawn/SDL allocate address
 * space. Maps MEM1 at 0x80000000 (24 MB) and MEM2 at 0x90000000 (64 MB),
 * zeroes them, and sets up the OS low-memory globals (bus clock at
 * 0x800000F8, etc.) and retail arena bounds. Returns 0 on success. */
int  swv_mem_init(void);

/* Adopt the calling (process main) thread as the Wii main thread and start
 * the interrupt/timer threads. Boot must call this on the main thread right
 * after swv_mem_init(), before any other platform call. */
void swv_os_init(void);

/* ---- scheduler (platform/rvl) ---------------------------------------
 * Wii threads are host threads, but only the holder of the run token
 * executes game code, and the token follows Wii priority rules.
 * Platform code that blocks on a host primitive (vsync/present, audio
 * device, file I/O, sleeping) must bracket the wait: */
void swv_sched_leave(void);   /* give up the token: other Wii threads may run */
void swv_sched_enter(void);   /* get it back (may wait for higher-priority threads) */
void swv_sched_check(void);   /* preemption point: run posted irq work, yield to higher prio */

/* Equivalent of OSDisableInterrupts/OSRestoreInterrupts for host code that
 * delivers "interrupt" work (VI retrace callbacks, alarms, DVD/NAND
 * callbacks, AX frame callbacks). Callbacks run with this held, on the
 * thread that holds the run token. */
int  swv_irq_disable(void);
void swv_irq_restore(int level);

/* Queue a callback to run "in interrupt context" at the next scheduling
 * point of the token holder (safe to call from any host thread). */
void swv_irq_post(void (*fn)(void *), void *arg);

/* ---- game data (platform/rvl) ---------------------------------------
 * Root directory containing DISK1/ (the disc's files/ dir). Lookups below
 * it are case-insensitive. */
void        swv_set_data_root(const char *path);
const char *swv_data_root(void);
/* Optional overlay tree: a file below it replaces the root's file of the same relative path (the installed
 * files of the other game version, docs/options.md). NULL or "" = none. Set before the game starts. */
void        swv_set_data_overlay(const char *path);
/* Resolve a disc path (any case, with or without leading '/') to a host
 * path under the data root. Returns 0 on success. */
int         swv_dvd_resolve(const char *disc_path, char *out, size_t out_size);

/* Cache maintenance hook (platform/rvl): DCFlushRange/DCStoreRange[NoSync]
 * call it so the GX bridge can drop textures built from that memory.
 * Boot registers swv_gfx_invalidate_range after swv_gfx_init(). */
void swv_set_dcflush_hook(void (*fn)(const void *addr, unsigned int len));

/* ---- graphics (platform/gfx, see platform/gfx/include/swv/gfx.h) ------
 * Boot order: aurora_initialize (emulateXfb = true, vsync = false) ->
 * swv_gfx_init() -> swv_set_dcflush_hook(swv_gfx_invalidate_range).
 * VI, KPAD/WPAD, TPL and MTX live in swv_gfx, not swv_rvl. */

/* ---- per-frame hooks (platform/gfx, called from VIWaitForRetrace) ---- */
void swv_frame_present(void);   /* aurora_end_frame + aurora_update + begin next */

/* ---- audio (platform/snd) ---------------------------------------------- */
int  swv_audio_init(void);      /* opens SDL3 audio; mixes snd + CRI (swv_cri_audio_pull) */
void swv_audio_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif

/* swv_gfx: the game-ABI GX / VI / TPL / MTX / KPAD-WPAD bridge to aurora (workstream F).
 *
 * The game links against the Wii-ABI SDK symbols defined by libswv_gfx (GXInitTexObj with a 32-byte
 * GXTexObj, KPADRead with 0xB0-byte samples, 3-argument GXSetArray, ...). aurora's own SDK symbols are
 * renamed to aurora_<name> in copies of its archives (platform/gfx/tools/aurora_rename.py), so the final
 * link must use those copies (the swv_aurora::* targets, or SWV_AURORA_RENAMED_LIBS) instead of aurora::*.
 * See docs/gfx_bridge.md.
 *
 * Everything here is PC-side API for the boot code (workstream G) and the RVL layer (workstream E).
 * Game code never includes this header. */
#ifndef SWV_GFX_H
#define SWV_GFX_H
#ifdef __cplusplus
extern "C" {
#endif

/* Call once on the main thread right after aurora_initialize() and before the game's first GX call.
 * Opens the first aurora frame (aurora_begin_frame), records the GX thread and starts the VI clock.
 * Requirements on the AuroraConfig passed to aurora_initialize: emulateXfb = true (the game clears the
 * EFB with a GXCopyTex right after GXCopyDisp, so presenting the EFB shows black), vsync = false
 * (VIWaitForRetrace paces at 59.94 Hz itself). Returns 0 on success. */
int swv_gfx_init(void);

/* Texture-memory invalidation: call from DCFlushRange / DCFlushRangeNoSync / DCStoreRange /
 * DCInvalidateRange (workstream E). Marks every texture object and TLUT whose data overlaps
 * [addr, addr+len) as modified so aurora re-reads (re-hashes) it at its next GXLoadTexObj/GXLoadTlut.
 * Cheap if nothing overlaps; safe from any thread. */
void swv_gfx_invalidate_range(const void *addr, unsigned int len);

/* Window close / quit request (AURORA_EXIT from aurora_update inside VIWaitForRetrace).
 * If a callback is set it is called (on the main thread, holding the run token) and VIWaitForRetrace
 * returns normally afterwards; route it to the game's power callback (OSSetPowerCallback).
 * Without a callback the process exits with status 0. */
void swv_gfx_set_exit_callback(void (*cb)(void));
int  swv_gfx_exit_requested(void);

/* Called on the GX thread right after each aurora_end_frame (frame = number of frames presented so
 * far, starting at 1). The boot code uses it for --frames / --screenshot. */
void swv_gfx_set_present_hook(void (*fn)(unsigned frame));

/* Frame pacing knobs (default 59.94 Hz, i.e. 1001/60000 s per retrace). hz <= 0 disables the limiter
 * (VIWaitForRetrace then returns as soon as the frame is presented; the retrace counter still counts
 * presented frames). */
void swv_gfx_set_retrace_rate(double hz);

/* Reads an EFB copy (a GXCopyTex destination) back into its main-memory buffer, in the layout the Wii's
 * GXCopyTex writes. The copies live on the GPU, so this is asynchronous: call it once per frame from the GX
 * thread until it returns non-zero. 1: `dest` now holds the texels; -1: `dest` is not a live copy or the readback
 * is unavailable; 0: pending. (Game side: HyTexCapture_Update, the Cameratron photos.) */
int swv_gfx_copy_readback(void *dest);

/* Screenshot: saves the next frame the game shows (the EFB at its next GXCopyDisp, at the internal render
 * resolution, without letterbox bars) as a PNG file. Asynchronous: the GPU readback arrives a few frames later
 * and the file is written by a helper thread ("[swv_gfx] screenshot PATH (WxH) ok" on stderr). GX thread only
 * (e.g. the present hook: a request made in the hook for frame F captures frame F+1). Returns 0 if accepted.
 * No X11 / external tool involved: works on every platform and backend except Null. */
int swv_gfx_screenshot(const char *path);
/* Screenshots requested but not yet written to disk (wait for 0 before exiting the process). */
int swv_gfx_screenshots_pending(void);

/* Statistics for debugging overlays / logs. */
typedef struct SwvGfxStats {
    unsigned int frames;          /* frames presented */
    unsigned int prims;           /* primitives forwarded to aurora */
    unsigned int prims_forced;    /* primitives closed early (short vertex data) */
    unsigned int fifo_dropped;    /* FIFO bytes written outside GXBegin (dropped) */
    unsigned int texobj_rebuilds; /* GXTexObj side entries rebuilt from the game record */
    unsigned int tex_invalidations;
} SwvGfxStats;
void swv_gfx_get_stats(SwvGfxStats *out);

#ifdef __cplusplus
}
#endif
#endif

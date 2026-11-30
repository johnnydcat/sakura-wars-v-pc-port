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

/* Call once before aurora_initialize(): pipeline compile threads, the time draws may wait per frame for a pipeline
 * that is not compiled yet, and the stamp of the pipeline caches (platform/gfx/src/pso.cpp; SWV_PSO_THREADS,
 * SWV_PSO_WAIT, SWV_TRACE=pso). */
void swv_gfx_pipeline_setup(void);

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

/* The host's user interface (the port's settings screen, drawn with aurora's Dear ImGui). `fn` is called on the GX
 * thread once per presented frame, while aurora's ImGui frame is open and right before aurora_end_frame; it may
 * issue ImGui calls. A non-zero return holds the game: VIWaitForRetrace does not return, the last picture of the
 * game is presented again every 1/60 s and `fn` is called for each of those passes, until it returns 0. The
 * present hook runs for those passes too (the frame number goes on); the VI retrace clock does not advance.
 * Not called with the Null backend's missing ImGui context: check ImGui::GetCurrentContext() in `fn`. */
void swv_gfx_set_ui_callback(int (*fn)(void));

/* Settings the port's options screen changes while the game runs (docs/options.md). Without a call the
 * environment variables decide (SWV_RENDER_SCALE, SWV_SOFT_ADDITIVE), as before.
 * swv_gfx_set_render_scale: N = N x 640x480, 0 = the window's size, -1 = automatic, -2 = unset.
 * swv_gfx_set_soft_additive: 1 = soft glow edges, 0 = as on the Wii, -1 = unset. */
void swv_gfx_set_render_scale(int n);
void swv_gfx_set_soft_additive(int on);
/* "Lighting" (docs/deviations/README.md entries 1 and 14): 1 = Corrected (soft glow edges, the PS2's glare of
 * glare mode 0), 0 = Wii original, -1 = unset (SWV_LIGHTING, else SWV_SOFT_ADDITIVE, else Corrected).
 * swv_gfx_set_soft_additive is the same switch under its old name. swv_gfx_lighting: what is in effect.
 * Game side (the game code declares these itself, GX thread): swv_gfx_ps2_glare_request: this frame has a glare
 * of mode 0 (records the PS2's frame alpha from now on, while requested every frame); swv_gfx_ps2_glare_active:
 * non-zero while that alpha is recorded (the glare may then run mode 0); swv_gfx_ps2_fba: the draws from now on
 * had the PS2's FBA set (1) or not (0); swv_gfx_ps2_copy_alpha: the next GXCopyTex keeps that alpha;
 * swv_gfx_ps2_glare_allow: the scene is one whose glare was compared with the PS2 (1, the main menu) or not (0);
 * with SWV_PS2_GLARE=menu (dev) requests are honoured only then; by default they are honoured in every scene. */
void swv_gfx_set_lighting(int on);
int swv_gfx_lighting(void);
void swv_gfx_ps2_glare_request(void);
int swv_gfx_ps2_glare_active(void);
void swv_gfx_ps2_fba(int fba);
void swv_gfx_ps2_copy_alpha(void);
void swv_gfx_ps2_glare_allow(int on);
/* Text edges (docs/deviations/README.md entry 11): 1 = above 640x480 the font's glyph textures are drawn with
 * sharp alpha edges, 2 = the same and outlines are solid (swv_gfx_text_outline_solid: the game's text draw then
 * makes the copies of an outline opaque, sixteen on a circle), 0 = filtered as on the Wii, -1 = unset
 * (SWV_TEXT_EDGES decides; default 2).
 * Game side (the game code declares these itself): swv_gfx_glyph_texture registers the texel buffers of the
 * font's glyph textures (bytes 0 when one is freed); only textures whose data lies in one of them are treated.
 * swv_gfx_text_edges_active: non-zero while they are (setting on, render size above 640x480).
 * swv_gfx_text_outline: the text quads drawn from now on are (1) or are not (0) copies of an outline style; their
 * edge is put at a lower alpha, so that the copies join into one outline (GX thread, while drawing). */
void swv_gfx_set_text_edges(int on);
void swv_gfx_glyph_texture(const void *data, unsigned int bytes);
int swv_gfx_text_edges_active(void);
int swv_gfx_text_outline_solid(void);
void swv_gfx_text_outline(int outline);
/* The start-up check of the sharp text edges (text_test.cpp, docs/gfx_bridge.md): a test card drawn through the
 * same shader path inside the game's first GXInit and read back a few frames later. 1 = passed, 0 = pending or not
 * run, -1 = failed (text is drawn as Original for this run, whatever the setting), 2 = skipped (SWV_TEXT_TEST=off).
 * SWV_TEXT_TEST=PATH.png writes the card (Original / Sharp / Outline at 4.5x and 1.5x). */
int swv_gfx_text_edges_check(void);

/* Input for the host's UI. swv_input_poll: reads the emulated Wii Remote of channel 0 the way the game does
 * (keyboard, mouse, gamepad and injected input merged) and returns its held buttons (WPAD_BUTTON_* bits); the
 * Nunchuk stick goes to *sx / *sy (-1..1, up positive) when not NULL. For use while the game is held and does
 * not read the pad itself. swv_input_last_hold: the buttons of the game's own last read (no read is made).
 * swv_input_suppress_until_release: the game sees no buttons until every button has been released once, so
 * that the press that closed the UI does not also act in the game. */
unsigned swv_input_poll(float *sx, float *sy);
/* Stick dead zone setting (docs/options.md, "Controller"): a fraction 0..0.5 = radial dead zone with rescaling on
 * the Nunchuk stick (and the same value as aurora's per-axis cut on the pointer stick); negative = standard,
 * aurora's own handling unchanged. swv_input_stick_monitor: the newest Nunchuk stick sample before (raw[2]) and
 * after (out[2]) the dead zone. swv_input_stick_hw: the first gamepad's left stick as SDL reports it (returns 0
 * without a gamepad). swv_input_stick_clicks_held: both stick buttons of a gamepad are down. */
void swv_input_set_stick_deadzone(float dz);
void swv_input_stick_monitor(float *raw, float *out);
int swv_input_stick_hw(float *xy);
int swv_input_stick_clicks_held(void);
/* Map walking setting (docs/options.md, deviation 12): 1 = free (the host on the free-movement maps follows the
 * stick in every direction, one round dead zone), 0 = original (the game's per-axis dead zone, as on the Wii).
 * Read by the game (decomp AmvPuppet_UpdatePad) every frame. */
void swv_input_set_map_walk_free(int on);
int swv_input_map_walk_free(void);
unsigned swv_input_last_hold(void);
void swv_input_suppress_until_release(void);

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

/* Tile stitching (stitch.cpp; game side: DivCg_Draw, docs/deviations/README.md entry 3). A picture drawn as a
 * mosaic of separately textured tiles shows the tile grid when it is rendered larger than on the Wii, because
 * the linear filter cannot blend across a tile border. swv_gfx_stitch_build copies every tile with a one-texel
 * border taken from the tiles next to it in the picture (matched by position: same `group`, same texel pitch,
 * aligned texel grids; the tile's own edge texel elsewhere). Tiles with `backdrop` set belong to a picture this
 * one is laid over or set into: they get no copy and only lend texels, and only where the edge texel and the
 * lent texel are both opaque (`opaque`). List the picture's own tiles first. The copy of tile i is
 * swv_gfx_stitch_images(handle)[i]: a GX image in the tile's format (CI8 or RGBA8) of (w+2) x (h+2) texels to draw with texture coordinates
 * 1/(w+2) .. (w+1)/(w+2), or NULL if the tile was left out (group < 0, no data, empty rectangle). The images
 * stay valid until three frames after swv_gfx_stitch_free.
 * swv_gfx_stitch_enabled: non-zero while the picture is rendered larger than 640x480 (and SWV_TILE_STITCH is
 * not 0); the game draws its own tiles otherwise. Game code declares these itself. */
typedef struct swv_stitch_tile {
    const unsigned char *data; /* GX CI8 image (8x4 blocks), sw texels wide; GX RGBA8 with bpp = 32 */
    unsigned short sw;         /* width of that image */
    unsigned short sx, sy;     /* where the tile starts in it (0, 0 for an image that is one tile) */
    unsigned short w, h;       /* size of the tile in texels */
    int group;                 /* tiles of one group share a palette; texels are never taken across groups */
    float x0, y0, x1, y1;      /* the rectangle the tile covers in the picture (texel 0,0 at x0,y0) */
    int backdrop;              /* non-zero: a tile of another picture in the same place */
    const unsigned char *opaque; /* 256 flags by texel value: non-zero = opaque (NULL: no texels across pictures) */
    const float *poly;         /* NULL, or npoly corners (x, y): the part of the rectangle that is drawn, as a
                                * triangle fan round the first corner */
    int npoly;
    int bpp;                   /* 32: `data` is a GX RGBA8 image (4x4 blocks) and so is the copy; opacity is the
                                * texel's alpha, `opaque` is not used. Anything else: CI8 */
} swv_stitch_tile;
int swv_gfx_stitch_enabled(void);
void *swv_gfx_stitch_build(const swv_stitch_tile *tiles, int n);
/* The backdrop changed: redo the border texels that do not come from the picture itself, in place. `tiles` as
 * for the build, with the backdrop tiles of now. Returns 0 if the picture's tiles differ from the build's. */
int swv_gfx_stitch_refresh(void *handle, const swv_stitch_tile *tiles, int n);
const unsigned char *const *swv_gfx_stitch_images(void *handle);
void swv_gfx_stitch_free(void *handle);
unsigned swv_gfx_stitch_frame(void); /* frames presented so far (to tell which pictures are on screen together) */
int swv_gfx_stitch_owns(const void *data); /* is `data` one of the stitched copies */
/* DEV: a piece of a picture is drawn from the game's own texture although stitching is on (logged once per piece
 * with SWV_TRACE=gx). why: 0 not an upright, evenly mapped cut of whole texels, 1 no copy, 2 a tile without a
 * copy. xyuv: ncorners times x, y, u, v. */
void swv_gfx_stitch_fallback(int why, const void *key, int idx, int piece, const float *xyuv, int ncorners, int texW,
                             int texH);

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

/* swv_cri: host-side interface of the PC replacement for the CRI middleware (ADX, ADXF/AFS, Sofdec).
 *
 * The game itself only uses the CRI API (see swv/cri_api.h). This header is for the port's platform code:
 * where the disc files are, how the audio backend gets PCM, and how the CRI server runs.
 * See docs/cri.md for the design and the threading model. */
#ifndef SWV_CRI_H
#define SWV_CRI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- files ---- */
/* Host directory that game paths are relative to. The game opens "DISK1/SOUND/BGM/BGM001.adx", so this is
 * the directory that contains DISK1 (an extracted disc's DATA/files). Default: $SWV_DISC_ROOT, else ".". */
void swv_cri_set_root(const char *host_dir);
const char *swv_cri_get_root(void);
/* Optional second tree that is looked at first: a file that exists below it replaces the file of the same game
 * path below the root (the installed files of the other game version, docs/options.md). NULL or "" = none.
 * Set it before the game opens files: an open file is not affected, and results are cached per path. */
void swv_cri_set_overlay_root(const char *host_dir);
/* Resolves a game path to a host path (case-insensitive fallback). Returns 1 if the file exists. */
int swv_cri_resolve_path(const char *cri_path, char *out, int out_size);

/* ---- audio output ----
 * The backend (platform/snd, on SDL3 audio) calls swv_cri_audio_pull from its audio thread. Output is interleaved stereo
 * int16 at swv_cri_audio_get_rate() Hz; every ADXT and movie voice is resampled and mixed into it.
 * Always fills `frames` frames (silence when nothing plays) and returns frames. */
void swv_cri_audio_set_rate(int hz); /* default 48000; call before playback starts */
int swv_cri_audio_get_rate(void);
int swv_cri_audio_pull(int16_t *out, int frames);
/* Master gain applied after mixing (linear, default 1.0). */
void swv_cri_audio_set_master_gain(float gain);
/* Volume categories (the port's volume settings, docs/options.md). Every voice belongs to one; a category's gain
 * (linear, default 1.0) is applied per voice in the mixer and ramped over 20 ms when it changes. At 1.0 the mix
 * is exactly what it is without this setting. Movies are MOVIE; an ADXT player has the category the host gives
 * it with swv_cri_adxt_set_category (the game's voice players and its BGM player), NONE (always 1.0) until then. */
enum { SWV_CRI_CAT_NONE = 0, SWV_CRI_CAT_VOICE = 1, SWV_CRI_CAT_MUSIC = 2, SWV_CRI_CAT_MOVIE = 3, SWV_CRI_CAT_COUNT = 4 };
void swv_cri_audio_set_category_gain(int category, float gain);
void swv_cri_adxt_set_category(void *adxt, int category);
/* Holds (1) or releases (0) every movie: picture clock and sound stop together, the game's own pause state is
 * kept. For a host that stops the game loop (the port's settings screen). */
void swv_cri_hold_movies(int on);

/* ---- server ----
 * Background work (file reads for ADXF, ADX decode-ahead, SFD demux and MPEG decode) runs on one server
 * thread that the library starts on the first ADXT_Init / mwPlyInitSfdFx / ADXF_* use.
 * swv_cri_set_threaded(0) before any of these disables the thread; then the host must call
 * swv_cri_server_exec() regularly (the tests do this to run deterministically).
 * When no audio backend pulls (no swv_cri_audio_pull for 0.25 s), the server consumes voices in real time,
 * so sounds still end and movies still advance during bring-up without audio. */
void swv_cri_set_threaded(int on);
void swv_cri_server_exec(void);  /* one server pass on the calling thread */
void swv_cri_server_stop(void);  /* joins the server thread (call at shutdown) */

/* ADXM_WaitVsync & co. call this. Default: sleep 1/60 s. The platform layer can install VIWaitForRetrace. */
void swv_cri_set_vsync_func(void (*fn)(void));
/* Clock used for movie timing and the idle audio drain (default: monotonic wall clock). Tests install a
 * virtual clock. Seconds. */
void swv_cri_set_time_func(double (*fn)(void));
/* Log sink (default: stderr). */
void swv_cri_set_log_func(void (*fn)(const char *msg));

/* ---- movie frame output ----
 * fn_80255344 / mwPlyGetCurFrm frames are written into the game's buffer as GX_TF_RGBA8 4x4 tiles, which is
 * what the Wii SFX converter produced and what the game hands to its texture. Set 0 to get linear RGBA8
 * (row pitch = the pitch given to MWSFSFX_SetOutBufSize) instead, e.g. for a renderer that does not
 * decode GX texture layouts. */
void swv_cri_set_movie_gx_tiled(int on);

#ifdef __cplusplus
}
#endif

#endif

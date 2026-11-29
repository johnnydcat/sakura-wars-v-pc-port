/* swv_snd: PC replacement for nw4r::snd (wave-sound player) and the AX/AI/MIX calls of the game.
 * See docs/sound.md. The game reaches it through the CodeWarrior-mangled nw4r symbols declared in
 * swv/snd_nw4r_api.h; this header is the host-side interface (audio backend, tests). */
#ifndef SWV_SND_H
#define SWV_SND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Output format of the nw4r mixer: interleaved stereo int16 at this rate. */
#define SWV_SND_RATE 48000

/* Renders `frames` frames of the nw4r voices into `out` (overwrites it). Advances voices, envelopes, the
 * AxManager volume ramps and posts the game's AX callback (one 3 ms AX frame = 144 output frames).
 * Called by the SDL3 backend (swv_audio_init) or by tests. Thread-safe. Returns frames. */
int swv_snd_mix(int16_t *out, int frames);

/* The attack table of nw4r's EnvGenerator: 128 big-endian floats as in main.dol at 0x803D5410 (the game objects
 * define it as swv_snd_attack_table_be, platform/compat/src/swv_snd_tables.c; tests read it from a main.dol). It is
 * game data and not part of this library; it must be set before the first sound starts (a sound started without
 * it stops the program with a message). Returns 0, or -1 (and keeps nothing) when the bytes are not such a table,
 * e.g. the zeros of a build with placeholder asset includes. docs/sound.md, "Envelope tables". */
int swv_snd_set_attack_table(const unsigned char *be);

/* Host volumes (the port's volume settings, docs/options.md), linear, default 1.0, ramped over 20 ms when
 * changed; at 1.0 the output is exactly what it is without them. swv_snd_set_gain: the nw4r sounds (everything
 * the game plays from its sound archive). swv_audio_set_master_gain: the whole output of the SDL stream, the
 * CRI part (voices, music, movies) included. */
void swv_snd_set_gain(float gain);
void swv_audio_set_master_gain(float gain);

/* When nothing calls swv_snd_mix for 0.25 s (no audio device), SoundArchivePlayer::Update renders the
 * elapsed wall-clock time into a scratch buffer so that sounds still finish and fades still complete.
 * Default on; tests that render offline turn it off. */
void swv_snd_set_idle_drain(int on);

/* Where log lines go (default stderr). Set SWV_SND_LOG=0 in the environment to silence it. */
void swv_snd_set_log_func(void (*fn)(const char *msg));

/* Debug/test introspection. */
int swv_snd_active_voices(void);   /* AX voices in use */
int swv_snd_active_sounds(void);   /* nw4r sounds alive (attached to a player) */

/* Host path that DvdSoundArchive::Open resolved last (empty if none). */
const char *swv_snd_archive_path(void);

/* Audio device (implemented in sdl_audio.cpp; also declared in swv/platform.h). */
int  swv_audio_init(void);
void swv_audio_shutdown(void);
/* Number of times the SDL stream callback ran, and frames delivered (for the playback test). */
uint64_t swv_audio_callback_count(void);
uint64_t swv_audio_frames_delivered(void);
/* 0 = nw4r + CRI (default), 1 = nw4r only (tests without CRI playback). */
void swv_audio_set_cri_enabled(int on);

#ifdef __cplusplus
}
#endif
#endif

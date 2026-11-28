// SDL3 audio output: one 48 kHz stereo S16 stream whose callback mixes the nw4r voices (swv_snd_mix) and
// the CRI replacement's voices (swv_cri_audio_pull).
#include <SDL3/SDL.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "snd_engine.h"
#include "swv/cri.h"
#include "swv/snd.h"

namespace {
SDL_AudioStream* g_stream = nullptr;
std::atomic<uint64_t> g_callbacks{0}, g_frames{0};
std::atomic<bool> g_cri{true};
std::atomic<float> g_masterTarget{1.0f};
float g_masterCur = 1.0f;  // audio thread only
bool g_initedSubsystem = false;

bool TraceAudio() {
    static const bool on = [] {
        const char* t = std::getenv("SWV_TRACE");
        return t && (std::strstr(t, "audio") || std::strstr(t, "all"));
    }();
    return on;
}

void SDLCALL StreamCallback(void*, SDL_AudioStream* stream, int additional, int) {
    g_callbacks.fetch_add(1);
    int frames = additional / 4;
    static thread_local std::vector<int16_t> a, b;
    while (frames > 0) {
        int n = frames > 1024 ? 1024 : frames;
        a.resize(size_t(n) * 2);
        swv_snd_mix(a.data(), n);
        if (g_cri.load()) {
            b.resize(size_t(n) * 2);
            swv_cri_audio_pull(b.data(), n);
            for (int i = 0; i < n * 2; i++) {
                int v = int(a[size_t(i)]) + int(b[size_t(i)]);
                a[size_t(i)] = int16_t(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
            }
        }
        const float tgt = g_masterTarget.load();
        if (g_masterCur != 1.0f || tgt != 1.0f) {  // master volume; untouched samples while it is exactly 1.0
            const float step = 1.0f / (0.02f * float(SWV_SND_RATE));
            for (int i = 0; i < n; i++) {
                if (g_masterCur < tgt) g_masterCur = g_masterCur + step > tgt ? tgt : g_masterCur + step;
                else if (g_masterCur > tgt) g_masterCur = g_masterCur - step < tgt ? tgt : g_masterCur - step;
                for (int c = 0; c < 2; c++) {
                    const long v = lrintf(float(a[size_t(i) * 2 + c]) * g_masterCur);
                    a[size_t(i) * 2 + c] = int16_t(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
                }
            }
        }
        if (TraceAudio()) {
            // SWV_TRACE=audio: per second, the peak level of the nw4r part and of the mixed output
            static thread_local int peakSnd = 0, peakOut = 0, acc = 0;
            for (int i = 0; i < n * 2; i++) {
                const int o = a[size_t(i)] < 0 ? -a[size_t(i)] : a[size_t(i)];
                if (o > peakOut) peakOut = o;
            }
            acc += n;
            if (acc >= 48000) {
                std::fprintf(stderr, "[audio] 1 s: output peak %d (%.1f dBFS), %d sounds, %d voices\n", peakOut,
                             peakOut ? 20.0 * std::log10(peakOut / 32768.0) : -99.0, swv_snd_active_sounds(),
                             swv_snd_active_voices());
                peakSnd = peakOut = acc = 0;
            }
            (void)peakSnd;
        }
        SDL_PutAudioStreamData(stream, a.data(), n * 4);
        g_frames.fetch_add(uint64_t(n));
        frames -= n;
    }
}
}  // namespace

extern "C" {

int swv_audio_init(void) {
    if (g_stream) return 0;
    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            swvsnd::Log("SDL audio init failed: %s", SDL_GetError());
            return -1;
        }
        g_initedSubsystem = true;
    }
    swv_cri_audio_set_rate(SWV_SND_RATE);
    SDL_AudioSpec spec;
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    spec.freq = SWV_SND_RATE;
    g_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, StreamCallback, nullptr);
    if (!g_stream) {
        swvsnd::Log("SDL_OpenAudioDeviceStream failed: %s (running without audio output)", SDL_GetError());
        return -1;
    }
    SDL_AudioDeviceID dev = SDL_GetAudioStreamDevice(g_stream);
    SDL_AudioSpec dspec;
    int sampleFrames = 0;
    if (SDL_GetAudioDeviceFormat(dev, &dspec, &sampleFrames))
        swvsnd::Log("audio: %s, device %d Hz %d ch, buffer %d frames (driver %s)",
                    SDL_GetAudioDeviceName(dev) ? SDL_GetAudioDeviceName(dev) : "?", dspec.freq, dspec.channels,
                    sampleFrames, SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
    SDL_ResumeAudioStreamDevice(g_stream);
    return 0;
}

void swv_audio_shutdown(void) {
    if (g_stream) {
        SDL_DestroyAudioStream(g_stream);
        g_stream = nullptr;
    }
    if (g_initedSubsystem) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_initedSubsystem = false;
    }
}

uint64_t swv_audio_callback_count(void) { return g_callbacks.load(); }
uint64_t swv_audio_frames_delivered(void) { return g_frames.load(); }
void swv_audio_set_cri_enabled(int on) { g_cri.store(on != 0); }
void swv_audio_set_master_gain(float gain) { g_masterTarget.store(gain < 0 ? 0 : (gain > 4.0f ? 4.0f : gain)); }

}  // extern "C"

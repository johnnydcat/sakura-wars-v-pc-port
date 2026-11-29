// Mixer, AX voices, envelopes and the BasicSound state machine.
#include "snd_engine.h"

#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cstring>

#include "swv/platform.h"
#include "swv/snd.h"

namespace swvsnd {

// nw4r EnvGenerator tables (docs/sound.md, "Envelope tables").
//
// Sustain limit in tenths of a dB for sustain level i: the level is an amplitude i/127 and the limit its square in
// dB, 20*log10((i/127)^2) = 40*log10(i/127), rounded to the nearest tenth of a dB. For i = 0 and 1 (where that would
// be -inf and -84.1 dB) the table holds -72.3 and -72.2 dB. Computed here; equal to the game's table (main.dol 0x803D5310)
// in all 128 entries, with at least 0.003 between every value and a rounding boundary.
//
// Attack factor per millisecond for attack value i: not a formula over the whole range (the top 19 entries are a
// tuned curve), so it is not in this repository. The game objects carry it (platform/compat/src/swv_snd_tables.c,
// an asset include written from the player's main.dol) and the host hands it over with swv_snd_set_attack_table
// before the audio starts.
static int16_t kSustainTable[128];
static float kAttackTable[128];
static bool g_attackSet = false;

static bool InitSustainTable() {
    kSustainTable[0] = -723;
    kSustainTable[1] = -722;
    for (int i = 2; i < 128; i++) kSustainTable[i] = int16_t(lround(400.0 * log10(double(i) / 127.0)));
    return true;
}
[[maybe_unused]] static const bool g_sustainInit = InitSustainTable();

static void (*g_logFn)(const char*) = nullptr;

void Log(const char* fmt, ...) {
    static int enabled = -1;
    if (enabled < 0) {
        const char* e = getenv("SWV_SND_LOG");
        enabled = !(e && e[0] == '0');
    }
    if (!enabled && !g_logFn) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_logFn) g_logFn(buf);
    else fprintf(stderr, "[snd] %s\n", buf);
}

Engine& E() {
    static Engine* e = new Engine();  // never destroyed: the audio thread may outlive static destructors
    return *e;
}

int64_t NowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// ---------------------------------------------------------------------------------------------------
// Envelope (nw4r EnvGenerator)

void Envelope::Init() {
    if (!g_attackSet) {
        Log("FATAL: the envelope attack table was not set (swv_snd_set_attack_table)");
        abort();
    }
    attack = kAttackTable[127];
    hold = 0;
    decay = 65535.0f;
    sustain = 127;
    release = 65535.0f;
    value = -904.0f;
    status = ATTACK;
    holdCounter = 0;
}
void Envelope::SetAttack(int v) { attack = kAttackTable[v & 0x7F]; }
void Envelope::SetHold(int v) { hold = uint16_t(((v + 1) * (v + 1)) / 4); }
static float DecayRate(int v) {
    if (v == 0x7F) return 65535.0f;
    if (v == 0x7E) return 24.0f;
    if (v < 0x32) return (float(v * 2 + 1) / 128.0f) / 5.0f;
    return (60.0f / float(0x7E - v)) / 5.0f;
}
void Envelope::SetDecay(int v) { decay = DecayRate(v & 0x7F); }
void Envelope::SetRelease(int v) { release = DecayRate(v & 0x7F); }
void Envelope::Update(int ms) {
    switch (status) {
    case ATTACK:
        for (int i = ms; i > 0; i--) {
            value *= attack;
            if (value > -0.03125f) {
                value = 0.0f;
                status = HOLD;
                holdCounter = hold;
                return;
            }
        }
        break;
    case HOLD:
        if (ms < holdCounter) {
            holdCounter = uint16_t(holdCounter - ms);
        } else {
            ms -= holdCounter;
            holdCounter = 0;
            status = DECAY;
        }
        if (status != DECAY) break;
        [[fallthrough]];
    case DECAY: {
        float limit = float(kSustainTable[sustain]);
        value -= decay * float(ms);
        if (value < limit) {
            value = limit;
            status = SUSTAIN;
        }
        break;
    }
    case RELEASE: value -= release * float(ms); break;
    default: break;
    }
}
float Envelope::GetDb() const {
    if (status != ATTACK || attack != 0.0f) return value / 10.0f;
    return 0.0f;
}

// nw4r Util::CalcVolumeRatio: dB -> amplitude, clamped to [-90.4, 6] dB with -90.4 being silence.
static float DbToRatio(float db) {
    if (db <= -90.4f) return 0.0f;
    if (db > 6.0f) db = 6.0f;
    return powf(10.0f, db / 20.0f);
}

// nw4r Util::CalcPanRatio with the PanCurve options; x in [-1, 1] (-1 = this side fully).
static float PanRatio(float x, int curve) {
    if (x < -1.0f) x = -1.0f;
    if (x > 1.0f) x = 1.0f;
    float u = (x + 1.0f) * 0.5f;
    int kind = curve / 3;          // 0 sqrt, 1 sincos, 2 linear
    bool centerZero = (curve % 3) != 0;
    bool zeroClamp = (curve % 3) == 2;
    if (curve < 0 || curve > 8) kind = 0, centerZero = zeroClamp = false;
    auto f = [&](float t) -> float {
        switch (kind) {
        case 1: return cosf(t * 1.5707964f);
        case 2: return 1.0f - t;
        default: return sqrtf(1.0f - t);
        }
    };
    float v = f(u);
    if (centerZero) v /= f(0.5f);
    float hi = zeroClamp ? 1.0f : 2.0f;
    return v < 0 ? 0 : (v > hi ? hi : v);
}

static MoveValue& MV(SwvSndMoveValue& m) { return *reinterpret_cast<MoveValue*>(&m); }
static_assert(sizeof(MoveValue) == sizeof(SwvSndMoveValue), "MoveValue layout");

// ---------------------------------------------------------------------------------------------------
// Voices

static void VoiceKill(Voice& v) {
    if (!v.active) return;
    if (v.owner && v.owner->voice >= 0 && &E().voices[v.owner->voice] == &v) v.owner->voice = -1;
    v.owner = nullptr;
    v.active = false;
    v.done = true;
    E().axVoicesUsed -= v.axVoices;
    v.axVoices = 0;
}

static int VoiceAlloc(int axCount, int priority) {
    Engine& e = E();
    while (e.axVoicesUsed + axCount > kMaxAxVoices) {
        int best = -1;
        for (int i = 0; i < kMaxAxVoices; i++) {
            Voice& v = e.voices[i];
            if (!v.active) continue;
            if (v.priority > priority) continue;
            if (best < 0 || v.priority < e.voices[best].priority ||
                (v.priority == e.voices[best].priority && v.serial < e.voices[best].serial))
                best = i;
        }
        if (best < 0) return -1;
        VoiceKill(e.voices[best]);
    }
    for (int i = 0; i < kMaxAxVoices; i++) {
        if (!e.voices[i].active) {
            e.axVoicesUsed += axCount;
            return i;
        }
    }
    return -1;
}

// Keeps at least kTaps/2 samples ahead of p (and kTaps/2 - 1 behind) in the sample buffer.
// 16-tap Lanczos (a = 8) interpolator, 1024 phases: exact at 1:1, about 43 dB against an ideal
// resampler on a 16 kHz voice. Every wave in the archive is at or below the output rate (no decimation).
static constexpr int kTaps = 16, kPhases = 1024;

static void VoiceRefill(Voice& v) {
    int drop = v.p - (kTaps / 2 - 1);
    if (drop > 0) {
        for (int c = 0; c < v.wave.channels; c++)
            std::memmove(v.smp[c], v.smp[c] + drop, sizeof(float) * size_t(v.fill - drop));
        v.fill -= drop;
        v.p -= drop;
        if (v.realEnd != 0x7FFFFFFF) v.realEnd -= drop;
    }
    int n = Voice::kSmpCap - v.fill;
    int16_t tmp[Voice::kSmpCap];
    int real = n;
    for (int c = 0; c < v.wave.channels; c++) {
        real = v.rd[c].Read(tmp, n);
        float* d = v.smp[c] + v.fill;
        for (int i = 0; i < n; i++) d[i] = float(tmp[i]) * (1.0f / 32768.0f);
    }
    if (real < n && v.realEnd == 0x7FFFFFFF) v.realEnd = v.fill + real;
    v.fill += n;
}

static bool VoiceStart(Voice& v, const WaveDesc& wave, uint32_t startOffset) {
    v.wave = wave;
    for (int c = 0; c < wave.channels; c++) {
        v.rd[c].Start(&v.wave, c, startOffset);
        for (int i = 0; i < kTaps / 2 - 1; i++) v.smp[c][i] = 0;
    }
    v.fill = kTaps / 2 - 1;
    v.p = v.fill;  // the first output sample is the wave's first sample
    v.realEnd = 0x7FFFFFFF;
    v.frac = 0;
    VoiceRefill(v);
    for (int c = 0; c < 2; c++) v.gL[c] = v.gR[c] = v.tL[c] = v.tR[c] = 0;
    v.paused = false;
    v.released = false;
    v.done = false;
    v.active = true;
    return true;
}

// One 3 ms AX frame: volume ramps of the AxManager, envelopes, mixer gain targets, the game's AX callback.
static void AxCallbackTrampoline(void*) {
    Engine& e = E();
    e.axCallbackPosted.store(false);
    void (*cb)(void) = e.axCallback;
    if (cb && e.axInit) cb();
}

static void AxFrameTick() {
    Engine& e = E();
    SwvSndAxManager& ax = e.ax;
    MV(ax.mMasterVolume).Update();
    MV(ax.mVolumeForReset).Update();
    MV(ax.mMainOutVolume).Update();
    for (int i = 0; i < 3; i++) {
        MV(ax.mAuxFadeVolume[i]).Update();
        MV(ax.mAuxUserVolume[i]).Update();
    }
    float master = MV(ax.mMasterVolume).Get();
    if (master < 0) master = 0;
    float reset = MV(ax.mVolumeForReset).Get();
    reset = reset < 0 ? 0 : (reset > 1 ? 1 : reset);
    float mainOut = MV(ax.mMainOutVolume).Get();
    float global = master * reset * mainOut;
    bool mono = ax.mOutputMode == 3;

    for (Voice& v : e.voices) {
        if (!v.active) continue;
        for (int c = 0; c < 2; c++) {
            v.gL[c] = v.tL[c];
            v.gR[c] = v.tR[c];
        }
        if (v.paused) continue;
        v.env.Update(kAxFrameMs);
        float ve = DbToRatio(v.env.GetDb());
        if (v.env.status == Envelope::RELEASE && ve == 0.0f) {
            VoiceKill(v);
            continue;
        }
        float send = v.mainSend + 1.0f;
        send = send < 0 ? 0 : (send > 1 ? 1 : send);
        float vol = v.volume * ve * global * send;
        for (int c = 0; c < v.wave.channels; c++) {
            float l, r;
            if (v.wave.channels > 1 && v.panMode == 1) {  // PAN_MODE_BALANCE
                l = c == 0 ? PanRatio(v.pan, v.panCurve) : 0.0f;
                r = c == 1 ? PanRatio(-v.pan, v.panCurve) : 0.0f;
            } else {
                float vp = v.wave.channels == 2 ? (c == 0 ? -1.0f : 1.0f) : 0.0f;
                l = PanRatio(v.pan + vp, v.panCurve);
                r = PanRatio(-(v.pan + vp), v.panCurve);
            }
            if (mono) l = r = 0.5f * (l + r);
            float tl = vol * l, tr = vol * r;
            if (tl > 1.99f) tl = 1.99f;  // AX mixer volume range (u16, 0x8000 = 1.0)
            if (tr > 1.99f) tr = 1.99f;
            v.tL[c] = tl;
            v.tR[c] = tr;
        }
    }
    e.axTickPending = true;  // posted by FlushAxCallback once E().m is released
}

// Delivers the game's AX callback (AXRegisterCallback) "in interrupt context" through swv_irq_post: at most
// one outstanding post, so a busy main thread does not build up a queue. Call without holding E().m (the
// IRQ lock must never be taken inside it).
void FlushAxCallback() {
    Engine& e = E();
    if (!e.axTickPending.exchange(false)) return;
    if (e.axCallback && e.axInit && !e.axCallbackPosted.exchange(true)) swv_irq_post(AxCallbackTrampoline, nullptr);
}

static int g_axPhase = 0;

static float g_sinc[kPhases + 1][kTaps];
static void InitSinc() {
    static bool done = false;
    if (done) return;
    const double pi = 3.14159265358979323846, a = kTaps / 2;
    for (int ph = 0; ph <= kPhases; ph++) {
        double frac = double(ph) / kPhases, sum = 0;
        double h[kTaps];
        for (int j = 0; j < kTaps; j++) {
            double t = double(j - (kTaps / 2 - 1)) - frac;
            double x = pi * t, w = pi * t / a;
            double s = t == 0 ? 1.0 : sin(x) / x;
            double win = fabs(t) >= a ? 0.0 : (t == 0 ? 1.0 : sin(w) / w);
            h[j] = s * win;
            sum += h[j];
        }
        for (int j = 0; j < kTaps; j++) g_sinc[ph][j] = float(h[j] / sum);
    }
    done = true;
}

static void RenderVoice(Voice& v, float* out, int n, int phase) {
    double step = double(v.pitch) * double(v.wave.sampleRate) / double(kOutRate);
    if (!(step > 0)) step = 0;
    if (step > 8.0) step = 8.0;
    const int nch = v.wave.channels;
    const float inv = 1.0f / float(kAxFrameSamples);
    for (int k = 0; k < n; k++) {
        if (v.p >= v.realEnd) {
            VoiceKill(v);
            return;
        }
        if (v.p + kTaps / 2 >= v.fill) VoiceRefill(v);
        float t = float(phase + k + 1) * inv;
        const float* h = g_sinc[int(v.frac * kPhases + 0.5)];
        float accL = 0, accR = 0;
        for (int c = 0; c < nch; c++) {
            const float* x = v.smp[c] + v.p - (kTaps / 2 - 1);
            float y = 0;
            for (int j = 0; j < kTaps; j++) y += h[j] * x[j];
            float gl = v.gL[c] + (v.tL[c] - v.gL[c]) * t;
            float gr = v.gR[c] + (v.tR[c] - v.gR[c]) * t;
            accL += y * gl;
            accR += y * gr;
        }
        out[2 * k] += accL;
        out[2 * k + 1] += accR;
        v.frac += step;
        int adv = int(v.frac);
        v.frac -= adv;
        v.p += adv;
    }
}

void MixLocked(float* out, int frames) {
    Engine& e = E();
    InitSinc();
    std::memset(out, 0, sizeof(float) * 2 * size_t(frames));
    int i = 0;
    while (i < frames) {
        if (g_axPhase == 0) AxFrameTick();
        int n = kAxFrameSamples - g_axPhase;
        if (n > frames - i) n = frames - i;
        for (Voice& v : e.voices)
            if (v.active && !v.paused) RenderVoice(v, out + 2 * i, n, g_axPhase);
        g_axPhase += n;
        if (g_axPhase >= kAxFrameSamples) g_axPhase = 0;
        i += n;
    }
}

// ---------------------------------------------------------------------------------------------------
// Sounds (BasicSound + WsdPlayer behaviour)

static Voice* SoundVoice(Sound* s) {
    if (s->voice < 0) return nullptr;
    Voice& v = E().voices[s->voice];
    if (!v.active || v.owner != s) {
        s->voice = -1;
        return nullptr;
    }
    return &v;
}

void SoundShutdown(Sound* s) {
    if (!s->inUse) return;
    if (Voice* v = SoundVoice(s)) {
        if (v->paused || s->fadeOutFlag) {
            // a paused voice would never get through its release; a faded-out one is silent already
            VoiceKill(*v);
        } else {
            v->owner = nullptr;
            v->released = true;
            v->env.status = Envelope::RELEASE;
            if (!v->releasePriorityFix) v->priority = 1;
        }
    }
    s->voice = -1;
    if (s->handle) {
        if (*s->handle == uint32_t(uintptr_t(s))) *s->handle = 0;
        s->handle = nullptr;
    }
    s->inUse = false;
    s->id = 0xFFFFFFFF;
    s->playerActive = false;
    s->startFlag = s->startedFlag = false;
}

static void SoundUpdateParam(Sound* s) {
    Voice* v = SoundVoice(s);
    if (!v) return;
    float volume = s->initVolume * s->extVolume.Get() * s->fade.Get() * s->pauseFade.Get();
    float pan;
    if (s->wsInfo.pan <= 1) pan = (float(s->wsInfo.pan) - 63.0f) / 63.0f;
    else pan = (float(s->wsInfo.pan) - 64.0f) / 63.0f;
    v->volume = volume;
    v->pan = pan;
    v->pitch = s->wsInfo.pitch;
    v->mainSend = float(s->wsInfo.mainSend) / 127.0f - 1.0f;
    v->panMode = s->panMode;
    v->panCurve = s->panCurve;
}

static bool SoundStartVoice(Sound* s, uint32_t startOffset) {
    int ax = s->wave.channels;
    int prio = s->channelPriority;
    int idx = VoiceAlloc(ax, prio);
    if (idx < 0) return false;
    Voice& v = E().voices[idx];
    v.axVoices = ax;
    v.serial = E().serial++;
    v.priority = prio;
    v.releasePriorityFix = s->releasePriorityFix != 0;
    v.owner = s;
    v.env.Init();
    v.env.SetAttack(s->note.attack);
    v.env.SetHold(s->note.hold);
    v.env.SetDecay(s->note.decay);
    v.env.SetSustain(s->note.sustain);
    v.env.SetRelease(s->note.release);
    VoiceStart(v, s->wave, startOffset);
    s->voice = idx;
    s->wavePlayFlag = true;
    SoundUpdateParam(s);
    return true;
}

// BasicSound::Update, once per SoundArchivePlayer::Update.
void SoundUpdate(Sound* s) {
    // WsdPlayer::Update (sound-thread side in nw4r): the player ends when its channel has ended.
    if (s->playerStarted && s->pauseState != Sound::PAUSE_PAUSED && s->wavePlayFlag && !SoundVoice(s))
        s->playerActive = false;

    bool playerStartFlag = false;
    if (!s->startedFlag) {
        if (!s->startFlag) return;
        playerStartFlag = true;
    }
    if (!s->playerActive) {
        SoundShutdown(s);
        return;
    }
    switch (s->pauseState) {
    case Sound::PAUSE_PAUSING: s->pauseFade.Update(); break;
    case Sound::PAUSE_UNPAUSING:
        s->pauseFade.Update();
        s->fade.Update();
        s->extVolume.Update();
        break;
    case Sound::PAUSE_NORMAL:
        s->fade.Update();
        s->extVolume.Update();
        break;
    default: break;
    }
    SoundUpdateParam(s);
    if (s->fadeOutFlag && s->fade.Finished()) {
        s->fadeOutFlag = false;
        if (Voice* v = SoundVoice(s)) v->volume = 0;
        SoundShutdown(s);
        return;
    }
    if (playerStartFlag) {
        s->playerStarted = true;
        if (SoundStartVoice(s, s->startOffset)) {
            s->startedFlag = true;
            s->startFlag = false;
            if (s->pauseState == Sound::PAUSE_PAUSED) {
                if (Voice* v = SoundVoice(s)) v->paused = true;
            }
        } else {
            SoundShutdown(s);
            return;
        }
    }
    if (s->pauseState == Sound::PAUSE_PAUSING) {
        if (s->pauseFade.Finished()) {
            if (Voice* v = SoundVoice(s)) v->paused = true;
            s->pauseState = Sound::PAUSE_PAUSED;
        }
    } else if (s->pauseState == Sound::PAUSE_UNPAUSING) {
        if (s->pauseFade.Finished()) s->pauseState = Sound::PAUSE_NORMAL;
    }
    if (s->unPauseFlag) {
        if (Voice* v = SoundVoice(s)) v->paused = false;
        s->unPauseFlag = false;
    }
}

void InvalidateRange(const uint8_t* b, const uint8_t* e) {
    Engine& en = E();
    auto in = [&](const uint8_t* p) { return p && p >= b && p < e; };
    if (PlayerState* ps = en.player) {
        for (auto& a : ps->groupAddr)
            if (in(a)) a = nullptr;
        for (auto& a : ps->groupWaveAddr)
            if (in(a)) a = nullptr;
    }
    for (Sound& s : en.sounds) {
        if (!s.inUse) continue;
        if (in(s.fileAddr) || in(s.wave.dataBegin)) {
            if (Voice* v = SoundVoice(&s)) VoiceKill(*v);
            s.playerActive = false;
            s.fileAddr = nullptr;
        }
    }
    for (Voice& v : en.voices)
        if (v.active && (in(v.wave.dataBegin) || (v.wave.dataEnd > b && v.wave.dataBegin < e))) VoiceKill(v);
}

}  // namespace swvsnd

using namespace swvsnd;

extern "C" {

int swv_snd_set_attack_table(const unsigned char* be) {
    if (!be) return -1;
    float t[128];
    for (int i = 0; i < 128; i++) {
        const uint32_t w = uint32_t(be[i * 4]) << 24 | uint32_t(be[i * 4 + 1]) << 16 | uint32_t(be[i * 4 + 2]) << 8 |
                           uint32_t(be[i * 4 + 3]);
        std::memcpy(&t[i], &w, 4);
    }
    // the shape of the table (a zero-filled placeholder or a wrong byte range fails here): factors in (0, 1),
    // falling with the attack value, and 0 (instant attack) at 127
    if (!(t[127] == 0.0f)) return -1;
    for (int i = 0; i < 127; i++) {
        if (!(t[i] > 0.0f && t[i] < 1.0f) || (i > 0 && !(t[i] < t[i - 1]))) return -1;
    }
    std::lock_guard<std::recursive_mutex> lk(E().m);
    std::memcpy(kAttackTable, t, sizeof t);
    g_attackSet = true;
    return 0;
}

// Host volume of the nw4r sounds (the port's "Sound effects" setting): target and the value reached so far, ramped
// over 20 ms of output. At exactly 1.0 the samples take the same path as before the setting existed.
static std::atomic<float> g_hostGainTarget{1.0f};
static float g_hostGainCur = 1.0f;  // audio thread only
void swv_snd_set_gain(float gain) { g_hostGainTarget.store(gain < 0 ? 0 : (gain > 4.0f ? 4.0f : gain)); }

int swv_snd_mix(int16_t* out, int frames) {
    if (!out || frames <= 0) return 0;
    static thread_local std::vector<float> tmp;
    tmp.resize(size_t(frames) * 2);
    {
        std::lock_guard<std::recursive_mutex> lk(E().m);
        MixLocked(tmp.data(), frames);
    }
    FlushAxCallback();
    const float tgt = g_hostGainTarget.load();
    if (g_hostGainCur != 1.0f || tgt != 1.0f) {
        const float step = 1.0f / (0.02f * float(SWV_SND_RATE));
        float cur = g_hostGainCur;
        for (int i = 0; i < frames; i++) {
            if (cur < tgt) cur = cur + step > tgt ? tgt : cur + step;
            else if (cur > tgt) cur = cur - step < tgt ? tgt : cur - step;
            tmp[size_t(i) * 2] *= cur;
            tmp[size_t(i) * 2 + 1] *= cur;
        }
        g_hostGainCur = cur;
    }
    for (int i = 0; i < frames * 2; i++) {
        float x = tmp[size_t(i)] * 32768.0f;
        int v = int(lrintf(x));
        out[i] = int16_t(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
    }
    E().lastPullNs.store(NowNs());
    return frames;
}

void swv_snd_set_idle_drain(int on) { E().idleDrain.store(on != 0); }
void swv_snd_set_log_func(void (*fn)(const char*)) { g_logFn = fn; }

int swv_snd_active_voices(void) {
    std::lock_guard<std::recursive_mutex> lk(E().m);
    return E().axVoicesUsed;
}
int swv_snd_active_sounds(void) {
    std::lock_guard<std::recursive_mutex> lk(E().m);
    int n = 0;
    for (auto& s : E().sounds) n += s.inUse;
    return n;
}

}  // extern "C"

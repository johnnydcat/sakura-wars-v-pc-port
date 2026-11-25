// Internal state of swv_snd: archive, heap, players, sounds (the BasicSound replacement) and AX voices.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "snd_adpcm.h"
#include "snd_format.h"
#include "swv/snd.h"
#include "swv/snd_nw4r_api.h"

namespace swvsnd {

constexpr int kOutRate = SWV_SND_RATE;
constexpr int kAxFrameMs = 3;
constexpr int kAxFrameSamples = kOutRate * kAxFrameMs / 1000;  // 144
constexpr int kMaxAxVoices = 96;                                // AX_MAX_VOICES

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// nw4r MoveValue<float,int>
struct MoveValue {
    float origin = 0, target = 0;
    int frame = 0, counter = 0;
    void Init(float v) { origin = target = v; frame = counter = 0; }
    float Get() const { return counter >= frame ? target : origin + (target - origin) * float(counter) / float(frame); }
    void SetTarget(float t, int frames) { origin = Get(); target = t; frame = frames; counter = 0; }
    void Update() { if (counter < frame) counter++; }
    bool Finished() const { return counter >= frame; }
};

// nw4r EnvGenerator (ADSR in 0.1 dB steps; Update takes milliseconds)
struct Envelope {
    enum { ATTACK, HOLD, DECAY, SUSTAIN, RELEASE };
    int status = ATTACK;
    float value = -904.0f;
    float decay = 65535.0f, release = 65535.0f, attack = 0.0f;
    uint8_t sustain = 127;
    uint16_t hold = 0, holdCounter = 0;
    void Init();
    void SetAttack(int v);
    void SetHold(int v);
    void SetDecay(int v);
    void SetSustain(int v) { sustain = uint8_t(v & 0x7F); }
    void SetRelease(int v);
    void Update(int ms);
    float GetDb() const;
};

struct Sound;

// One AX voice (a mono or stereo wave channel set).
struct Voice {
    bool active = false;
    bool paused = false;
    bool released = false;  // in the release phase (the sound let go of it)
    bool done = false;      // finished; the game side reaps it
    int axVoices = 0;       // 1 or 2
    uint32_t serial = 0;    // allocation order (oldest first when stealing)
    int priority = 0;
    bool releasePriorityFix = false;
    Sound* owner = nullptr;
    WaveDesc wave;
    ChannelReader rd[2];
    // decoded samples per channel (float), the interpolation position p + frac, and where the data ends
    static constexpr int kSmpCap = 512 + 8;
    float smp[2][kSmpCap];
    int fill = 0, p = 0;
    int realEnd = 0x7FFFFFFF;  // index in smp of the first sample past the data (once the reader ended)
    double frac = 0;
    // parameters (game thread)
    float volume = 1, pan = 0, pitch = 1, mainSend = 0;
    int panMode = 0, panCurve = 0;
    Envelope env;
    // mixer gains (per channel, left/right): current and target for the 3 ms ramp
    float gL[2] = {0, 0}, gR[2] = {0, 0}, tL[2] = {0, 0}, tR[2] = {0, 0};
};

// The BasicSound replacement. Game code holds pointers to these (SoundHandle::mSound).
struct Sound {
    enum { PAUSE_NORMAL, PAUSE_PAUSING, PAUSE_PAUSED, PAUSE_UNPAUSING };
    uint32_t magic = 0;
    bool inUse = false;
    uint32_t id = 0xFFFFFFFF;
    int playerId = 0;
    int priority = 0;  // player priority used for the player's priority list
    uint32_t serial = 0;
    uint32_t* handle = nullptr;  // the attached nw4r::snd::SoundHandle (game memory)
    bool startFlag = false, startedFlag = false, fadeOutFlag = false, unPauseFlag = false;
    bool playerActive = false;   // BasicPlayer::IsActive (WsdPlayer active)
    bool playerStarted = false;  // BasicPlayer::IsStarted
    bool wavePlayFlag = false;   // a voice was started for it
    int pauseState = PAUSE_NORMAL;
    MoveValue fade, pauseFade, extVolume;
    float initVolume = 1.0f;
    // data
    WsdSoundInfo wsInfo;
    WsdNoteInfo note;
    WaveDesc wave;
    uint8_t panMode = 0, panCurve = 0, channelPriority = 64, releasePriorityFix = 0;
    const uint8_t* fileAddr = nullptr;  // RWSD image (for invalidation)
    uint32_t startOffset = 0;           // in samples
    int voice = -1;
};
constexpr uint32_t kSoundMagic = 0x53574E44;  // 'SWND'

struct ArchiveState {
    uint32_t magic = 0;
    Archive arc;
    std::string hostPath;
    FILE* fp = nullptr;
    std::mutex fileMutex;
    bool headerLoaded = false;
    bool ReadAt(uint64_t off, void* dst, size_t n);
};

struct HeapState {
    uint32_t magic = 0;
    uint8_t* base = nullptr;
    uint32_t size = 0;
    uint32_t used = 0;
    std::vector<uint32_t> marks{0};  // marks[k] = used when SaveState returned k
};

struct PlayerState {
    uint32_t magic = 0;
    ArchiveState* arc = nullptr;
    std::vector<const uint8_t*> groupAddr, groupWaveAddr;
    std::vector<int> playableCount;  // per player
};

struct Engine {
    std::recursive_mutex m;
    SwvSndAxManager ax{};
    bool soundSystemInit = false;
    bool axInit = false;
    void (*axCallback)(void) = nullptr;
    void (*aiDmaCallback)(void) = nullptr;
    std::atomic<bool> axCallbackPosted{false};
    std::atomic<bool> axTickPending{false};
    uint16_t auxReturn[3] = {0x8000, 0x8000, 0x8000};
    PlayerState* player = nullptr;  // the (single) SoundArchivePlayer that is set up
    std::vector<Sound> sounds;      // pool (fixed after Setup)
    Voice voices[kMaxAxVoices];
    int axVoicesUsed = 0;
    uint32_t serial = 1;
    std::atomic<int64_t> lastPullNs{0};
    std::atomic<bool> idleDrain{true};
    int64_t lastDrainNs = 0;
};

Engine& E();
int64_t NowNs();

// engine operations (caller holds E().m unless noted)
void MixLocked(float* out, int frames);
void FlushAxCallback();  // without E().m held
void SoundShutdown(Sound* s);
void InvalidateRange(const uint8_t* begin, const uint8_t* end);

// host files
std::string ResolveDataPath(const char* gamePath);

}  // namespace swvsnd

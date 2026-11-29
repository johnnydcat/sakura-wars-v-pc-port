// The nw4r::snd entry points the game calls (CodeWarrior-mangled names, C linkage) on top of the engine.
// See swv/snd_nw4r_api.h for the signatures and docs/sound.md for the behaviour.
#include <cstdlib>
#include <cstring>
#include <new>
#ifdef _WIN32
#include <chrono>
#include <thread>
#endif

#include "swv/u8path.h"
#include "snd_engine.h"
#include "swv/platform.h"
#include "swv/snd.h"
#include "swv/snd_nw4r_api.h"

static_assert(sizeof(void*) == 4, "swv_snd stores host pointers in 4-byte game slots (i686 only)");
static_assert(sizeof(SwvSndAxManager) == 0x100, "AxManager size");
static_assert(offsetof(SwvSndAxManager, mMasterVolume) == 0x1C, "AxManager::mMasterVolume");
static_assert(offsetof(SwvSndAxManager, mResetReadyCounter) == 0x50, "AxManager layout");
static_assert(offsetof(SwvSndAxManager, mEffectProcessTick) == 0xF4, "AxManager layout");

using namespace swvsnd;

namespace {

constexpr uint32_t kArcMagic = 0x53574152;   // 'SWAR' at DvdSoundArchive+0 (where the vptr was)
constexpr uint32_t kPlayerMagic = 0x53575350; // 'SWSP' at SoundArchivePlayer+0
constexpr uint32_t kHeapMagic = 0x53574850;   // 'SWHP' at SoundHeap+0

std::string g_lastPath;

struct ObjSlot {
    uint32_t magic;
    void* state;
};

template <class T>
T* StateOf(const void* self, uint32_t magic) {
    if (!self) return nullptr;
    const ObjSlot* o = static_cast<const ObjSlot*>(self);
    if (o->magic != magic || !o->state) return nullptr;
    T* t = static_cast<T*>(o->state);
    return t->magic == magic ? t : nullptr;
}

using Lock = std::lock_guard<std::recursive_mutex>;

void AxManagerInitLocked() {
    SwvSndAxManager& ax = E().ax;
    if (ax.mInitialized) return;
    std::memset(&ax, 0, sizeof ax);
    ax.mOutputMode = 0;  // SCGetSoundMode() == stereo
    auto init = [](SwvSndMoveValue& m, float v) { m.mOrigin = m.mTarget = v; m.mFrame = m.mCounter = 0; };
    init(ax.mMasterVolume, 1.0f);
    init(ax.mMainOutVolume, 1.0f);
    init(ax.mVolumeForReset, 1.0f);
    for (int i = 0; i < 3; i++) {
        init(ax.mAuxFadeVolume[i], 1.0f);
        init(ax.mAuxUserVolume[i], 1.0f);
    }
    ax.mInitialized = 1;
}

Sound* SoundFromPtr(const void* p) {
    if (!p) return nullptr;
    auto& pool = E().sounds;
    if (pool.empty()) return nullptr;
    const Sound* s = static_cast<const Sound*>(p);
    if (s < pool.data() || s >= pool.data() + pool.size()) return nullptr;
    if ((reinterpret_cast<uintptr_t>(s) - reinterpret_cast<uintptr_t>(pool.data())) % sizeof(Sound)) return nullptr;
    if (!s->inUse || s->magic != kSoundMagic) return nullptr;
    return const_cast<Sound*>(s);
}

// SoundArchivePlayer::detail_GetFileAddress / GetFileWaveDataAddress through the loaded groups.
bool FileAddress(PlayerState* ps, uint32_t fileId, const uint8_t** file, size_t* fileSize, const uint8_t** wave,
                 size_t* waveSize) {
    const Archive& a = ps->arc->arc;
    if (fileId >= a.files.size()) return false;
    for (const FilePos& fp : a.files[fileId].pos) {
        if (fp.groupId >= a.groups.size() || !ps->groupAddr[fp.groupId]) continue;
        const GroupInfo& g = a.groups[fp.groupId];
        if (fp.index >= g.items.size()) continue;
        const GroupItem& it = g.items[fp.index];
        *file = ps->groupAddr[fp.groupId] + it.offset;
        *fileSize = it.size;
        *wave = ps->groupWaveAddr[fp.groupId] ? ps->groupWaveAddr[fp.groupId] + it.waveDataOffset : nullptr;
        *waveSize = it.waveDataSize;
        return true;
    }
    return false;
}

int CountPlayerSounds(int playerId, Sound** lowest) {
    int n = 0;
    *lowest = nullptr;
    for (Sound& s : E().sounds) {
        if (!s.inUse || s.playerId != playerId) continue;
        n++;
        if (!*lowest || s.priority < (*lowest)->priority ||
            (s.priority == (*lowest)->priority && s.serial < (*lowest)->serial))
            *lowest = &s;
    }
    return n;
}

void* HeapAlloc(HeapState* h, uint32_t size) {
    // nw4r FrameHeap::Alloc: a block header, 32-byte alignment
    uint32_t start = (h->used + 0x20 + 31) & ~31u;
    uint32_t end = start + ((size + 31) & ~31u);
    if (end > h->size || end < start) return nullptr;
    h->used = end;
    return h->base + start;
}

void StopAllSounds() {
    for (Sound& s : E().sounds)
        if (s.inUse) SoundShutdown(&s);
}

void IdleDrain() {
    Engine& e = E();
    if (!e.idleDrain.load()) return;
    int64_t now = NowNs();
    int64_t last = e.lastPullNs.load();
    if (now - last < 250000000LL) {
        e.lastDrainNs = now;
        return;
    }
    int64_t from = e.lastDrainNs > last ? e.lastDrainNs : last;
    if (from == 0) from = now;
    int64_t dt = now - from;
    if (dt > 500000000LL) dt = 500000000LL;
    int frames = int(dt * kOutRate / 1000000000LL);
    static std::vector<float> scratch;
    while (frames > 0) {
        int n = frames > 4096 ? 4096 : frames;
        scratch.resize(size_t(n) * 2);
        MixLocked(scratch.data(), n);
        frames -= n;
    }
    e.lastDrainNs = now;
}

}  // namespace

namespace swvsnd {
void SoundUpdate(Sound* s);
}

extern "C" {

const char* swv_snd_archive_path(void) { return g_lastPath.c_str(); }

// ---- DvdSoundArchive ------------------------------------------------------------------------------

void* __ct__Q34nw4r3snd15DvdSoundArchiveFv(void* self) {
    std::memset(self, 0, SWV_SND_DVDSOUNDARCHIVE_SIZE);
    auto* st = new ArchiveState();
    st->magic = kArcMagic;
    ObjSlot* o = static_cast<ObjSlot*>(self);
    o->magic = kArcMagic;
    o->state = st;
    return self;
}

void* __dt__Q34nw4r3snd15DvdSoundArchiveFv(void* self, int32_t del) {
    (void)del;  // the game's objects are embedded (-1); nothing to free on the game side
    if (ArchiveState* st = StateOf<ArchiveState>(self, kArcMagic)) {
        Lock lk(E().m);
        if (E().player && E().player->arc == st) {
            StopAllSounds();
            E().player->arc = nullptr;
        }
        if (st->fp) fclose(st->fp);
        st->magic = 0;
        delete st;
        static_cast<ObjSlot*>(self)->state = nullptr;
    }
    return self;
}

int32_t Open__Q34nw4r3snd15DvdSoundArchiveFPCc(void* self, const char* path) {
    ArchiveState* st = StateOf<ArchiveState>(self, kArcMagic);
    if (!st || !path) return 0;
    std::string host = ResolveDataPath(path);
    if (host.empty()) {
        Log("DvdSoundArchive::Open: '%s' not found under '%s'", path, swv_data_root() ? swv_data_root() : "");
        return 0;
    }
    FILE* fp = swv::upath::fopen(host, "rb");  // UTF-8 name (swv/u8path.h)
    if (!fp) return 0;
    uint8_t hdr[0x28];
    if (fread(hdr, 1, sizeof hdr, fp) != sizeof hdr || !st->arc.ParseHeader(hdr, sizeof hdr)) {
        Log("DvdSoundArchive::Open: '%s' is not an RSAR", host.c_str());
        fclose(fp);
        return 0;
    }
    {
        std::lock_guard<std::mutex> lk(st->fileMutex);
        if (st->fp) fclose(st->fp);
        st->fp = fp;
    }
    st->hostPath = host;
    g_lastPath = host;
    // mFileReader.mHeader (native byte order): the game reads infoSize at +0x124
    uint8_t* o = static_cast<uint8_t*>(self) + 0x108;
    const uint32_t f[10] = {0x52534152, 0xFEFF0000u | st->arc.version, st->arc.fileSize, 0x00400003u,
                            st->arc.symbOffset, st->arc.symbSize, st->arc.infoOffset, st->arc.infoSize,
                            st->arc.fileOffset, st->arc.fileImageSize};
    std::memcpy(o, f, sizeof f);
    Log("sound archive %s: v%x.%x, INFO 0x%x bytes", host.c_str(), st->arc.version >> 8, st->arc.version & 0xFF,
        st->arc.infoSize);
    return 1;
}

int32_t LoadHeader__Q34nw4r3snd15DvdSoundArchiveFPvUl(void* self, void* buffer, uint32_t size) {
    ArchiveState* st = StateOf<ArchiveState>(self, kArcMagic);
    if (!st || !st->fp || !buffer || size < st->arc.infoSize) return 0;
    uint8_t* buf = static_cast<uint8_t*>(buffer);
    if (!st->ReadAt(st->arc.infoOffset, buf, st->arc.infoSize)) return 0;
    std::string err;
    Archive parsed = st->arc;  // keep the header fields
    if (!parsed.ParseInfo(buf, st->arc.infoSize, &err)) {
        Log("LoadHeader: bad INFO block (%s)", err.c_str());
        return 0;
    }
    Lock lk(E().m);
    st->arc = std::move(parsed);
    st->headerLoaded = true;
    Log("sound archive: %zu sounds, %zu players, %zu files, %zu groups", st->arc.sounds.size(),
        st->arc.players.size(), st->arc.files.size(), st->arc.groups.size());
    return 1;
}

int32_t IsAvailable__Q34nw4r3snd12SoundArchiveCFv(void* self) {
    ArchiveState* st = StateOf<ArchiveState>(self, kArcMagic);
    return st && st->headerLoaded ? 1 : 0;
}

// ---- SoundArchivePlayer ---------------------------------------------------------------------------

void* __ct__Q34nw4r3snd18SoundArchivePlayerFv(void* self) {
    std::memset(self, 0, SWV_SND_SOUNDARCHIVEPLAYER_SIZE);
    auto* ps = new PlayerState();
    ps->magic = kPlayerMagic;
    ObjSlot* o = static_cast<ObjSlot*>(self);
    o->magic = kPlayerMagic;
    o->state = ps;
    // the SoundStartable base at +0xC points back at the same state
    ObjSlot* st = reinterpret_cast<ObjSlot*>(static_cast<uint8_t*>(self) + 0xC);
    st->magic = kPlayerMagic;
    st->state = ps;
    return self;
}

void* __dt__Q34nw4r3snd18SoundArchivePlayerFv(void* self, int32_t del) {
    (void)del;
    if (PlayerState* ps = StateOf<PlayerState>(self, kPlayerMagic)) {
        Lock lk(E().m);
        if (E().player == ps) {
            StopAllSounds();
            E().player = nullptr;
        }
        ps->magic = 0;
        delete ps;
        static_cast<ObjSlot*>(self)->state = nullptr;
        reinterpret_cast<ObjSlot*>(static_cast<uint8_t*>(self) + 0xC)->state = nullptr;
    }
    return self;
}

uint32_t GetRequiredMemSize__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchive(void*, const void*) {
    return 64;  // state lives in host memory; the game allocates this much and passes it to Setup
}

uint32_t GetRequiredStrmBufferSize__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchive(void*, const void*) {
    return 32;  // no streams in this archive (nw4r: strmChannelCount * 0xA000)
}

int32_t Setup__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchivePvUlPvUl(void* self, const void* arcObj,
                                                                                 void*, uint32_t, void*, uint32_t) {
    PlayerState* ps = StateOf<PlayerState>(self, kPlayerMagic);
    ArchiveState* as = StateOf<ArchiveState>(arcObj, kArcMagic);
    if (!ps || !as || !as->headerLoaded) return 0;
    Lock lk(E().m);
    Engine& e = E();
    AxManagerInitLocked();
    ps->arc = as;
    ps->groupAddr.assign(as->arc.groups.size(), nullptr);
    ps->groupWaveAddr.assign(as->arc.groups.size(), nullptr);
    ps->playableCount.clear();
    for (const PlayerInfo& p : as->arc.players) ps->playableCount.push_back(int(p.playableSoundCount));
    if (e.player && e.player != ps) Log("SoundArchivePlayer::Setup: a second player replaces the first");
    StopAllSounds();
    size_t pool = as->arc.playerInfo.waveSoundCount ? as->arc.playerInfo.waveSoundCount : 64;
    if (e.sounds.size() < pool) {
        // the pool must not move once pointers are handed out: only grow it while nothing is alive
        e.sounds = std::vector<Sound>(pool);
        for (Sound& s : e.sounds) s.magic = kSoundMagic;
    }
    e.player = ps;
    Log("SoundArchivePlayer::Setup: %zu wave sound instances, player 0 plays %d", e.sounds.size(),
        ps->playableCount.empty() ? 0 : ps->playableCount[0]);
    return 1;
}

int32_t IsLoadedGroup__Q34nw4r3snd18SoundArchivePlayerCFUl(const void* self, uint32_t groupId) {
    PlayerState* ps = StateOf<PlayerState>(self, kPlayerMagic);
    if (!ps) return 0;
    Lock lk(E().m);
    return groupId < ps->groupAddr.size() && ps->groupAddr[groupId] ? 1 : 0;
}

int32_t LoadGroup__Q34nw4r3snd18SoundArchivePlayerFUlPQ34nw4r3snd22SoundMemoryAllocatableUl(void* self,
                                                                                            uint32_t groupId,
                                                                                            void* heapObj,
                                                                                            uint32_t blockSize) {
    (void)blockSize;
    PlayerState* ps = StateOf<PlayerState>(self, kPlayerMagic);
    HeapState* hs = StateOf<HeapState>(heapObj, kHeapMagic);
    if (!ps || !ps->arc) return 0;
    uint8_t* blk;
    uint8_t* wav = nullptr;
    GroupInfo g;
    {
        Lock lk(E().m);
        if (groupId >= ps->groupAddr.size()) return 0;
        if (ps->groupAddr[groupId]) return 1;
        if (!hs) return 0;
        g = ps->arc->arc.groups[groupId];
        uint32_t saved = hs->used;
        blk = static_cast<uint8_t*>(HeapAlloc(hs, g.size));
        if (blk && g.waveDataSize) wav = static_cast<uint8_t*>(HeapAlloc(hs, g.waveDataSize));
        if (!blk || (g.waveDataSize && !wav)) {
            hs->used = saved;
            Log("LoadGroup(%u): sound heap full (needs 0x%x + 0x%x, free 0x%x)", groupId, g.size, g.waveDataSize,
                hs->size - saved);
            return 0;
        }
    }
    // file I/O outside the lock and outside the run token
    swv_sched_leave();
    bool ok = ps->arc->ReadAt(g.offset, blk, g.size);
    if (ok && wav) ok = ps->arc->ReadAt(g.waveDataOffset, wav, g.waveDataSize);
    swv_sched_enter();
    Lock lk(E().m);
    if (!ok) {
        Log("LoadGroup(%u): read error", groupId);
        return 0;
    }
    ps->groupAddr[groupId] = blk;
    ps->groupWaveAddr[groupId] = wav;
    return 1;
}

void Update__Q34nw4r3snd18SoundArchivePlayerFv(void* self) {
    PlayerState* ps = StateOf<PlayerState>(self, kPlayerMagic);
    if (!ps) return;
    {
        Lock lk(E().m);
        IdleDrain();
        for (Sound& s : E().sounds)
            if (s.inUse) SoundUpdate(&s);
    }
    FlushAxCallback();
}

int32_t detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
    void* self, void* handlePtr, uint32_t soundId, const SwvSndStartInfo* info) {
    enum { OK = 0, LOW_PRIORITY = 1, INVALID_SOUNDID = 3, NOT_DATA_LOADED = 4, NOT_AVAILABLE = 6,
           NOT_ENOUGH_INSTANCE = 9, INVALID_PARAMETER = 10, UNKNOWN = 255 };
    PlayerState* ps = StateOf<PlayerState>(self, kPlayerMagic);
    uint32_t* handle = static_cast<uint32_t*>(handlePtr);
    if (!handle) return INVALID_PARAMETER;
    Lock lk(E().m);
    Engine& e = E();
    if (!ps || !ps->arc || e.player != ps) return NOT_AVAILABLE;
    // SoundHandle::DetachSound
    if (*handle) DetachSound__Q34nw4r3snd11SoundHandleFv(handle);
    const Archive& a = ps->arc->arc;
    if (soundId >= a.sounds.size()) return INVALID_SOUNDID;
    const SoundInfo& si = a.sounds[soundId];
    int playerPriority = si.playerPriority;
    uint32_t playerId = si.playerId;
    uint32_t startOffset = 0;
    int startOffsetType = 0;
    if (info) {
        if (info->enableFlag & 1) {
            startOffsetType = info->startOffsetType;
            startOffset = uint32_t(info->startOffset);
        }
        if (info->enableFlag & 4) playerPriority = info->playerPriority;
        if (info->enableFlag & 2) playerId = info->playerId;
    }
    int prio = playerPriority < 0 ? 0 : (playerPriority > 127 ? 127 : playerPriority);
    if (playerId >= ps->playableCount.size()) return INVALID_PARAMETER;
    int playable = ps->playableCount[playerId];
    Sound* lowest;
    int count = CountPlayerSounds(int(playerId), &lowest);
    if (playable == 0) return LOW_PRIORITY;  // SoundPlayer::detail_CanPlaySound
    if (count >= playable && lowest && prio < lowest->priority) return LOW_PRIORITY;
    if (si.type != SOUND_TYPE_WAVE) return INVALID_SOUNDID;

    // instance (SoundInstanceManager::Alloc)
    Sound* s = nullptr;
    for (Sound& c : e.sounds)
        if (!c.inUse) { s = &c; break; }
    if (!s) {
        Sound* low = nullptr;
        for (Sound& c : e.sounds)
            if (!low || c.priority < low->priority || (c.priority == low->priority && c.serial < low->serial)) low = &c;
        if (!low || low->priority > prio) return NOT_ENOUGH_INSTANCE;
        SoundShutdown(low);
        s = low;
    }
    // SoundPlayer::detail_AppendSound: make room on the player
    while ((count = CountPlayerSounds(int(playerId), &lowest)) >= playable) {
        if (!lowest || prio < lowest->priority) return UNKNOWN;
        SoundShutdown(lowest);
    }
    *s = Sound{};
    s->magic = kSoundMagic;
    s->inUse = true;
    s->id = soundId;
    s->playerId = int(playerId);
    s->priority = prio;
    s->serial = e.serial++;
    s->fade.Init(0.0f);
    s->fade.SetTarget(1.0f, 1);
    s->pauseFade.Init(1.0f);
    s->extVolume.Init(1.0f);
    s->playerActive = true;

    // WaveSound::Prepare
    const uint8_t *file = nullptr, *wave = nullptr;
    size_t fileSize = 0, waveSize = 0;
    if (!FileAddress(ps, si.fileId, &file, &fileSize, &wave, &waveSize)) {
        SoundShutdown(s);
        return NOT_DATA_LOADED;
    }
    std::string err;
    if (!ReadWaveSound(file, fileSize, wave, waveSize, si.subNo, &s->wsInfo, &s->note, &s->wave, &err)) {
        Log("StartSound(%u): wave sound %d of file %u: %s", soundId, si.subNo, si.fileId, err.c_str());
        SoundShutdown(s);
        return UNKNOWN;
    }
    if (startOffset) {
        // ms, or samples; the tick type means 0 for wave sounds (PrepareWaveSoundImpl)
        uint32_t off = startOffsetType == 0   ? uint32_t(uint64_t(startOffset) * s->wave.sampleRate / 1000)
                       : startOffsetType == 2 ? startOffset
                                              : 0;
        if (off > s->wave.loopEnd) {
            SoundShutdown(s);
            return UNKNOWN;
        }
        s->startOffset = off;  // WsdPlayer passes it to Channel::Start
    }
    s->fileAddr = file;
    s->initVolume = si.volume / 127.0f;
    s->panMode = si.panMode;
    s->panCurve = si.panCurve;
    s->channelPriority = si.channelPriority;
    s->releasePriorityFix = si.releasePriorityFix;
    // SoundHandle::detail_AttachSound
    s->handle = handle;
    *handle = uint32_t(uintptr_t(s));
    // StartPrepared: the voice starts on the next Update
    s->startFlag = true;
    return OK;
}

// ---- SoundHeap -----------------------------------------------------------------------------------

void* __ct__Q34nw4r3snd9SoundHeapFv(void* self) {
    std::memset(self, 0, SWV_SND_SOUNDHEAP_SIZE);
    auto* hs = new HeapState();
    hs->magic = kHeapMagic;
    ObjSlot* o = static_cast<ObjSlot*>(self);
    o->magic = kHeapMagic;
    o->state = hs;
    return self;
}

void* __dt__Q34nw4r3snd9SoundHeapFv(void* self, int32_t del) {
    (void)del;
    if (HeapState* hs = StateOf<HeapState>(self, kHeapMagic)) {
        Lock lk(E().m);
        if (hs->base) InvalidateRange(hs->base, hs->base + hs->size);
        hs->magic = 0;
        delete hs;
        static_cast<ObjSlot*>(self)->state = nullptr;
    }
    return self;
}

int32_t Create__Q34nw4r3snd9SoundHeapFPvUl(void* self, void* base, uint32_t size) {
    HeapState* hs = StateOf<HeapState>(self, kHeapMagic);
    if (!hs || !base) return 0;
    Lock lk(E().m);
    if (hs->base) InvalidateRange(hs->base, hs->base + hs->size);
    uintptr_t b = (uintptr_t(base) + 3) & ~uintptr_t(3);
    uintptr_t end = uintptr_t(base) + size;
    if (b > end) return 0;
    hs->base = reinterpret_cast<uint8_t*>(b);
    hs->size = uint32_t(end - b);
    hs->used = 0;
    hs->marks.assign(1, 0);
    return 1;
}

int32_t SaveState__Q34nw4r3snd9SoundHeapFv(void* self) {
    HeapState* hs = StateOf<HeapState>(self, kHeapMagic);
    if (!hs || !hs->base) return -1;
    Lock lk(E().m);
    hs->marks.push_back(hs->used);
    return int32_t(hs->marks.size() - 1);
}

void LoadState__Q34nw4r3snd9SoundHeapFi(void* self, int32_t level) {
    HeapState* hs = StateOf<HeapState>(self, kHeapMagic);
    if (!hs || !hs->base || level < 0) return;
    Lock lk(E().m);
    if (size_t(level) >= hs->marks.size()) return;
    uint32_t to = level == 0 ? 0 : hs->marks[size_t(level)];
    if (to < hs->used) InvalidateRange(hs->base + to, hs->base + hs->used);
    hs->used = to;
    hs->marks.resize(size_t(level) + 1);
    if (level == 0) hs->marks[0] = 0;
}

// ---- SoundHandle / BasicSound --------------------------------------------------------------------

void DetachSound__Q34nw4r3snd11SoundHandleFv(void* handlePtr) {
    uint32_t* h = static_cast<uint32_t*>(handlePtr);
    if (!h) return;
    Lock lk(E().m);
    if (Sound* s = SoundFromPtr(reinterpret_cast<void*>(uintptr_t(*h)))) {
        if (s->handle == h) s->handle = nullptr;
    }
    *h = 0;
}

void Stop__Q44nw4r3snd6detail10BasicSoundFi(void* p, int32_t fadeFrames) {
    Lock lk(E().m);
    Sound* s = SoundFromPtr(p);
    if (!s) return;
    if (fadeFrames == 0 || !s->playerActive || !s->playerStarted || s->pauseState == Sound::PAUSE_PAUSED) {
        SoundShutdown(s);
        return;
    }
    int frames = int(float(fadeFrames) * s->fade.Get());
    s->fade.SetTarget(0.0f, frames);
    s->priority = 0;  // SetPlayerPriority(0)
    s->pauseState = Sound::PAUSE_NORMAL;
    s->unPauseFlag = false;
    s->fadeOutFlag = true;
}

void Pause__Q44nw4r3snd6detail10BasicSoundFbi(void* p, int32_t flag, int32_t fadeFrames) {
    Lock lk(E().m);
    Sound* s = SoundFromPtr(p);
    if (!s) return;
    if (flag & 0xFF) {
        switch (s->pauseState) {
        case Sound::PAUSE_NORMAL:
        case Sound::PAUSE_PAUSING:
        case Sound::PAUSE_UNPAUSING: {
            int frames = int(float(fadeFrames) * s->pauseFade.Get());
            if (frames <= 0) frames = 1;
            s->pauseFade.SetTarget(0.0f, frames);
            s->pauseState = Sound::PAUSE_PAUSING;
            s->unPauseFlag = false;
            break;
        }
        default: break;
        }
    } else {
        switch (s->pauseState) {
        case Sound::PAUSE_PAUSING:
        case Sound::PAUSE_PAUSED:
        case Sound::PAUSE_UNPAUSING: {
            int frames = int(float(fadeFrames) * (1.0f - s->pauseFade.Get()));
            if (frames <= 0) frames = 1;
            s->pauseFade.SetTarget(1.0f, frames);
            s->pauseState = Sound::PAUSE_UNPAUSING;
            s->unPauseFlag = true;
            break;
        }
        default: break;
        }
    }
}

int32_t IsPause__Q44nw4r3snd6detail10BasicSoundCFv(const void* p) {
    Lock lk(E().m);
    Sound* s = SoundFromPtr(p);
    if (!s) return 0;
    return s->pauseState == Sound::PAUSE_PAUSING || s->pauseState == Sound::PAUSE_PAUSED;
}

void SetVolume__Q44nw4r3snd6detail10BasicSoundFfi(void* p, int32_t frames, float volume) {
    Lock lk(E().m);
    Sound* s = SoundFromPtr(p);
    if (!s) return;
    if (volume < 0.0f) volume = 0.0f;
    s->extVolume.SetTarget(volume, frames);
}

// ---- SoundSystem ---------------------------------------------------------------------------------

void InitSoundSystem__Q34nw4r3snd11SoundSystemFll(int32_t, int32_t) {
    Lock lk(E().m);
    AxManagerInitLocked();
    E().soundSystemInit = true;
}

void WaitForResetReady__Q34nw4r3snd11SoundSystemFv(void) {
    // nw4r waits for the reset fade (PrepareReset) to reach 0; give a running mixer up to ~50 ms
    for (int i = 0; i < 50; i++) {
        {
            Lock lk(E().m);
            SwvSndMoveValue& m = E().ax.mVolumeForReset;
            if (m.mCounter >= m.mFrame) break;
            if (NowNs() - E().lastPullNs.load() > 250000000LL) break;
        }
#ifdef _WIN32
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
#else
        struct timespec ts = {0, 1000000};
        nanosleep(&ts, nullptr);
#endif
    }
}

// ---- AxManager ----------------------------------------------------------------------------------

SwvSndAxManager* GetInstance__Q44nw4r3snd6detail9AxManagerFv(void) {
    Lock lk(E().m);
    AxManagerInitLocked();
    return &E().ax;
}

int32_t GetOutputMode__Q44nw4r3snd6detail9AxManagerFv(SwvSndAxManager* self) {
    return self ? self->mOutputMode : E().ax.mOutputMode;
}

void SetOutputMode__Q44nw4r3snd6detail9AxManagerFQ34nw4r3snd10OutputMode(SwvSndAxManager* self, int32_t mode) {
    Lock lk(E().m);
    (self ? self : &E().ax)->mOutputMode = mode;
}

void SetMasterVolume__Q44nw4r3snd6detail9AxManagerFfi(SwvSndAxManager* self, int32_t frames, float volume) {
    Lock lk(E().m);
    SwvSndAxManager* ax = self ? self : &E().ax;
    if (volume < 0.0f) volume = 0.0f;
    MoveValue& mv = *reinterpret_cast<MoveValue*>(&ax->mMasterVolume);
    mv.SetTarget(volume, (frames + 2) / 3);
}

void ClearEffect__Q44nw4r3snd6detail9AxManagerFQ34nw4r3snd6AuxBusi(SwvSndAxManager* self, int32_t bus,
                                                                    int32_t fadeFrames) {
    Lock lk(E().m);
    SwvSndAxManager* ax = self ? self : &E().ax;
    if (bus < 0 || bus > 2) return;
    MoveValue& mv = *reinterpret_cast<MoveValue*>(&ax->mAuxFadeVolume[bus]);
    float v = mv.Get();
    mv.origin = v;
    mv.target = 0.0f;
    mv.frame = fadeFrames == 0 ? 0 : (fadeFrames + 2) / 3;
    mv.counter = 0;
}

void PrepareReset__Q44nw4r3snd6detail9AxManagerFv(SwvSndAxManager* self) {
    Lock lk(E().m);
    SwvSndAxManager* ax = self ? self : &E().ax;
    MoveValue& mv = *reinterpret_cast<MoveValue*>(&ax->mVolumeForReset);
    mv.SetTarget(0.0f, 3);
}

}  // extern "C"

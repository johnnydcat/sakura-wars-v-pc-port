/* The nw4r::snd entry points the game calls, as implemented by swv_snd, with their CodeWarrior-mangled
 * names (the game references them under these names as C symbols; see docs/sound.md).
 *
 * PC calling convention: `this` first, then the integer/pointer arguments, then the float arguments
 * (the order the PPC passed them in GPRs and FPRs; the same convention as the decomp's TARGET_PC
 * definitions, e.g. SetMasterVolume(AxManager*, int frames, float volume)). Every C++ `bool` result is
 * returned as a full int, because the game reads the whole register. */
#ifndef SWV_SND_NW4R_API_H
#define SWV_SND_NW4R_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Sizes of the objects the game embeds (GnkMsManager +0x154 / +0x2E0 / +0x3CC). */
#define SWV_SND_DVDSOUNDARCHIVE_SIZE    0x18C
#define SWV_SND_SOUNDARCHIVEPLAYER_SIZE 0xEC  /* its SoundStartable base is at +0xC */
#define SWV_SND_SOUNDHEAP_SIZE          0x2C
#define SWV_SND_DVDSOUNDARCHIVE_INFOSIZE_OFFSET 0x124 /* mFileReader.mHeader.infoSize, read by the game */

/* nw4r::snd::SoundStartable::StartInfo */
typedef struct SwvSndStartInfo {
    uint32_t enableFlag;      /* 1 start offset, 2 player id, 4 player priority */
    int32_t startOffsetType;  /* 0 ms, 1 tick, 2 sample */
    int32_t startOffset;
    uint32_t playerId;
    int32_t playerPriority;
    int32_t voiceOutCount;
} SwvSndStartInfo;

/* nw4r::snd::detail::MoveValue<float,int> and the part of nw4r::snd::detail::AxManager the game reads. */
typedef struct SwvSndMoveValue {
    float mOrigin, mTarget;
    int32_t mFrame, mCounter;
} SwvSndMoveValue;
typedef struct SwvSndAxManager {
    int32_t mOutputMode;                 /* 0x00: 0 stereo, 1 surround, 2 DPL2, 3 mono */
    void *mZeroBufferAddress;            /* 0x04 */
    uint8_t mCallbackList[0xC];          /* 0x08 */
    void (*mNextAxRegisterCallback)(void); /* 0x14 */
    uint8_t mInitialized;                /* 0x18 */
    uint8_t mUpdateVoicePrioFlag;        /* 0x19 */
    uint8_t pad1A[2];
    SwvSndMoveValue mMasterVolume;       /* 0x1C (the game reads +0x20/+0x24/+0x28) */
    SwvSndMoveValue mMainOutVolume;      /* 0x2C */
    SwvSndMoveValue mVolumeForReset;     /* 0x3C */
    void (*mOldAidCallback)(void);       /* 0x4C */
    volatile int32_t mResetReadyCounter; /* 0x50 */
    SwvSndMoveValue mAuxFadeVolume[3];   /* 0x54 */
    SwvSndMoveValue mAuxUserVolume[3];   /* 0x84 */
    uint8_t mFxList[3][0xC];             /* 0xB4 */
    void *mAuxCallback[3];               /* 0xD8 */
    void *mAuxCallbackContext[3];        /* 0xE4 */
    uint8_t mAuxCallbackWaitCounter[3];  /* 0xF0 */
    uint8_t padF3;
    uint32_t mEffectProcessTick[3];      /* 0xF4 */
} SwvSndAxManager; /* 0x100 */

/* nw4r::snd::DvdSoundArchive */
void   *__ct__Q34nw4r3snd15DvdSoundArchiveFv(void *self);
void   *__dt__Q34nw4r3snd15DvdSoundArchiveFv(void *self, int32_t del);
int32_t Open__Q34nw4r3snd15DvdSoundArchiveFPCc(void *self, const char *path);
int32_t LoadHeader__Q34nw4r3snd15DvdSoundArchiveFPvUl(void *self, void *buffer, uint32_t size);
int32_t IsAvailable__Q34nw4r3snd12SoundArchiveCFv(void *self);

/* nw4r::snd::SoundArchivePlayer */
void    *__ct__Q34nw4r3snd18SoundArchivePlayerFv(void *self);
void    *__dt__Q34nw4r3snd18SoundArchivePlayerFv(void *self, int32_t del);
uint32_t GetRequiredMemSize__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchive(void *self, const void *arc);
uint32_t GetRequiredStrmBufferSize__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchive(void *self, const void *arc);
int32_t  Setup__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchivePvUlPvUl(void *self, const void *arc, void *buf, uint32_t size, void *strmBuf, uint32_t strmSize);
int32_t  IsLoadedGroup__Q34nw4r3snd18SoundArchivePlayerCFUl(const void *self, uint32_t groupId);
int32_t  LoadGroup__Q34nw4r3snd18SoundArchivePlayerFUlPQ34nw4r3snd22SoundMemoryAllocatableUl(void *self, uint32_t groupId, void *heap, uint32_t blockSize);
void     Update__Q34nw4r3snd18SoundArchivePlayerFv(void *self);
/* `self` is the SoundStartable base (player + 0xC); `handle` is a 4-byte nw4r::snd::SoundHandle. */
int32_t  detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(void *self, void *handle, uint32_t soundId, const SwvSndStartInfo *info);

/* nw4r::snd::SoundHeap */
void   *__ct__Q34nw4r3snd9SoundHeapFv(void *self);
void   *__dt__Q34nw4r3snd9SoundHeapFv(void *self, int32_t del);
int32_t Create__Q34nw4r3snd9SoundHeapFPvUl(void *self, void *base, uint32_t size);
int32_t SaveState__Q34nw4r3snd9SoundHeapFv(void *self);
void    LoadState__Q34nw4r3snd9SoundHeapFi(void *self, int32_t level);

/* nw4r::snd::SoundHandle / detail::BasicSound (the handle holds the BasicSound pointer) */
void    DetachSound__Q34nw4r3snd11SoundHandleFv(void *handle);
void    Stop__Q44nw4r3snd6detail10BasicSoundFi(void *sound, int32_t fadeFrames);
void    Pause__Q44nw4r3snd6detail10BasicSoundFbi(void *sound, int32_t flag, int32_t fadeFrames);
int32_t IsPause__Q44nw4r3snd6detail10BasicSoundCFv(const void *sound);
void    SetVolume__Q44nw4r3snd6detail10BasicSoundFfi(void *sound, int32_t frames, float volume);

/* nw4r::snd::SoundSystem */
void InitSoundSystem__Q34nw4r3snd11SoundSystemFll(int32_t soundThreadPriority, int32_t dvdThreadPriority);
void WaitForResetReady__Q34nw4r3snd11SoundSystemFv(void);

/* nw4r::snd::detail::AxManager */
SwvSndAxManager *GetInstance__Q44nw4r3snd6detail9AxManagerFv(void);
int32_t GetOutputMode__Q44nw4r3snd6detail9AxManagerFv(SwvSndAxManager *self);
void    SetOutputMode__Q44nw4r3snd6detail9AxManagerFQ34nw4r3snd10OutputMode(SwvSndAxManager *self, int32_t mode);
void    SetMasterVolume__Q44nw4r3snd6detail9AxManagerFfi(SwvSndAxManager *self, int32_t frames, float volume);
void    ClearEffect__Q44nw4r3snd6detail9AxManagerFQ34nw4r3snd6AuxBusi(SwvSndAxManager *self, int32_t bus, int32_t fadeFrames);
void    PrepareReset__Q44nw4r3snd6detail9AxManagerFv(SwvSndAxManager *self);

/* RVL SDK AX / AI / MIX as the game calls them */
void AIInit(void *stack);
void *AIRegisterDMACallback(void *callback);
void AXInit(void);
void AXQuit(void);
void *AXRegisterCallback(void *callback);
uint16_t AXGetAuxAReturnVolume(void);
uint16_t AXGetAuxBReturnVolume(void);
uint16_t AXGetAuxCReturnVolume(void);
void AXSetAuxAReturnVolume(uint16_t v);
void AXSetAuxBReturnVolume(uint16_t v);
void AXSetAuxCReturnVolume(uint16_t v);
void MIXInit(void);
void MIXUpdateSettings(void);

#ifdef __cplusplus
}
#endif
#endif

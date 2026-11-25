// Big-endian readers for the NW4R sound formats used by the game: RSAR (sound archive), RWSD (wave sound
// data), RWAR (wave archive) and RWAV (wave). Layouts follow nw4r 1.x as used by this game (RSAR v1.4).
// All parsing works on raw big-endian bytes; nothing is byte-swapped in place.
#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace swvsnd {

inline uint32_t be32(const void* p) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    return (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
}
inline uint16_t be16(const void* p) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    return uint16_t((b[0] << 8) | b[1]);
}
inline float bef32(const void* p) {
    uint32_t u = be32(p);
    float f;
    __builtin_memcpy(&f, &u, 4);
    return f;
}

enum SoundType { SOUND_TYPE_INVALID = 0, SOUND_TYPE_SEQ = 1, SOUND_TYPE_STRM = 2, SOUND_TYPE_WAVE = 3 };

struct SoundInfo {
    uint32_t nameId = 0xFFFFFFFF;
    uint32_t fileId = 0;
    uint32_t playerId = 0;
    uint8_t volume = 127;
    uint8_t playerPriority = 64;
    uint8_t type = 0;
    uint8_t remoteFilter = 0;
    uint8_t panMode = 0;
    uint8_t panCurve = 0;
    uint8_t actorPlayerId = 0;
    uint32_t userParam[2] = {0, 0};
    // WAVE sound info
    int32_t subNo = 0;
    uint32_t allocTrack = 0;
    uint8_t channelPriority = 64;
    uint8_t releasePriorityFix = 0;
    bool has3d = false;
};

struct PlayerInfo {
    uint32_t nameId = 0xFFFFFFFF;
    uint32_t playableSoundCount = 0;
    uint32_t heapSize = 0;
};

struct FilePos { uint32_t groupId, index; };

struct FileInfo {
    uint32_t fileSize = 0;
    uint32_t waveDataSize = 0;
    int32_t entryNum = 0;
    std::string extPath;
    std::vector<FilePos> pos;
};

struct GroupItem {
    uint32_t fileId, offset, size, waveDataOffset, waveDataSize;
};

struct GroupInfo {
    uint32_t nameId = 0xFFFFFFFF;
    int32_t entryNum = 0;
    std::string extPath;
    uint32_t offset = 0, size = 0, waveDataOffset = 0, waveDataSize = 0;  // absolute in the .brsar
    std::vector<GroupItem> items;
};

struct ArchivePlayerInfo {
    uint16_t seqSoundCount = 0, seqTrackCount = 0, strmSoundCount = 0, strmTrackCount = 0,
             strmChannelCount = 0, waveSoundCount = 0, waveTrackCount = 0;
};

// The parsed RSAR header area (INFO and, if loaded, SYMB). Host-side copies.
struct Archive {
    uint16_t version = 0;
    uint32_t fileSize = 0;
    uint32_t symbOffset = 0, symbSize = 0, infoOffset = 0, infoSize = 0, fileOffset = 0, fileImageSize = 0;
    std::vector<SoundInfo> sounds;
    std::vector<PlayerInfo> players;
    std::vector<FileInfo> files;
    std::vector<GroupInfo> groups;
    uint32_t bankCount = 0;
    ArchivePlayerInfo playerInfo;
    std::vector<std::string> strings;  // SYMB string table (empty if SYMB not parsed)

    // Parses the 0x28-byte file header. Returns false if it is not an RSAR.
    bool ParseHeader(const uint8_t* hdr, size_t size);
    // Parses an INFO block image (starting at the 'INFO' magic).
    bool ParseInfo(const uint8_t* info, size_t size, std::string* err);
    // Parses a SYMB block image (string table only).
    bool ParseSymb(const uint8_t* symb, size_t size);
    const char* String(uint32_t id) const {
        return id < strings.size() ? strings[id].c_str() : nullptr;
    }
};

// ---- RWSD ----
struct WsdSoundInfo {
    float pitch = 1.0f;
    uint8_t pan = 64, surroundPan = 0, fxSendA = 0, fxSendB = 0, fxSendC = 0, mainSend = 127;
};
struct WsdNoteInfo {
    int32_t waveIndex = 0;
    uint8_t attack = 127, decay = 127, sustain = 127, release = 127;
    uint16_t hold = 0;
    uint8_t originalKey = 60, volume = 127, pan = 64, surroundPan = 0;
    float pitch = 1.0f;
};

// ---- RWAV / decoded wave description ----
enum WaveFormat { WAVE_PCM8 = 0, WAVE_PCM16 = 1, WAVE_ADPCM = 2 };

struct WaveChannel {
    const uint8_t* data = nullptr;  // first byte of this channel's sample data
    int16_t coef[16] = {};
    uint16_t gain = 0, predScale = 0;
    int16_t yn1 = 0, yn2 = 0;
    uint16_t loopPredScale = 0;
    int16_t loopYn1 = 0, loopYn2 = 0;
};

struct WaveDesc {
    int format = WAVE_ADPCM;
    bool loop = false;
    int channels = 0;
    uint32_t sampleRate = 0;
    uint32_t loopStart = 0;  // in samples
    uint32_t loopEnd = 0;    // in samples: one past the last sample played (nw4r: GetSample(loopEnd addr) + 1)
    WaveChannel ch[2];
    const uint8_t* dataBegin = nullptr;  // lowest data address of all channels (for invalidation)
    const uint8_t* dataEnd = nullptr;
};

// Converts an AX/DSP address (relative to 0) to a sample index, like AxVoice::GetSampleByDspAddress.
uint32_t DspAddressToSample(uint32_t addr, int format);

// Reads wave sound `index` (RSAR subNo), note 0, from an RWSD image. `waveData` is the wave data block
// loaded for the file (an RWAR when the RWSD has no WAVE block). Returns false on malformed data.
bool ReadWaveSound(const uint8_t* rwsd, size_t rwsdSize, const uint8_t* waveData, size_t waveDataSize,
                   int index, WsdSoundInfo* info, WsdNoteInfo* note, WaveDesc* wave, std::string* err);
// Number of wave sounds in an RWSD image (0 if invalid).
int RwsdSoundCount(const uint8_t* rwsd, size_t size);
// Reads an RWAV wave info (pointer at the WaveInfo struct, i.e. INFO block + 8). `dataBase` is the base for
// location type 0 (nullptr: relative to the RWAV, as nw4r does for RWAR members).
bool ReadWaveInfo(const uint8_t* waveInfo, const uint8_t* dataBase, WaveDesc* wave);

}  // namespace swvsnd

#include "snd_format.h"

#include <cstring>

namespace swvsnd {
namespace {

// Bounds-checked view of a big-endian image.
struct View {
    const uint8_t* p;
    size_t n;
    bool ok(size_t off, size_t len) const { return off <= n && len <= n - off; }
};

// nw4r Util::DataRef: u8 refType, u8 dataType, u16 reserved, u32 value. refType 1 = offset from `base`.
// Returns the offset of the target inside `v`, or SIZE_MAX.
size_t RefOff(const View& v, size_t baseOff, size_t refOff) {
    if (!v.ok(refOff, 8)) return SIZE_MAX;
    uint8_t type = v.p[refOff];
    uint32_t value = be32(v.p + refOff + 4);
    if (type != 1) return SIZE_MAX;  // addresses only exist after relocation in memory
    size_t off = baseOff + value;
    if (off >= v.n) return SIZE_MAX;
    return off;
}

}  // namespace

uint32_t DspAddressToSample(uint32_t addr, int format) {
    switch (format) {
    case WAVE_ADPCM: return (addr / 16) * 14 + (addr % 16) - 2;
    case WAVE_PCM16:
    case WAVE_PCM8:
    default: return addr;
    }
}

bool Archive::ParseHeader(const uint8_t* h, size_t size) {
    if (size < 0x28 || std::memcmp(h, "RSAR", 4) != 0 || be16(h + 4) != 0xFEFF) return false;
    version = be16(h + 6);
    fileSize = be32(h + 8);
    symbOffset = be32(h + 0x10);
    symbSize = be32(h + 0x14);
    infoOffset = be32(h + 0x18);
    infoSize = be32(h + 0x1C);
    fileOffset = be32(h + 0x20);
    fileImageSize = be32(h + 0x24);
    return true;
}

bool Archive::ParseInfo(const uint8_t* info, size_t size, std::string* err) {
    View v{info, size};
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    if (!v.ok(0, 0x38) || std::memcmp(info, "INFO", 4) != 0) return fail("INFO magic");
    const size_t base = 8;
    auto table = [&](size_t tblOff, std::vector<size_t>* out) -> bool {
        out->clear();
        if (tblOff == SIZE_MAX || !v.ok(tblOff, 4)) return false;
        uint32_t count = be32(v.p + tblOff);
        if (count > 1000000 || !v.ok(tblOff + 4, size_t(count) * 8)) return false;
        out->reserve(count);
        for (uint32_t i = 0; i < count; i++) out->push_back(RefOff(v, base, tblOff + 4 + i * 8));
        return true;
    };
    auto str = [&](size_t off) -> std::string {
        if (off == SIZE_MAX) return {};
        size_t e = off;
        while (e < v.n && v.p[e]) e++;
        return std::string(reinterpret_cast<const char*>(v.p + off), e - off);
    };
    std::vector<size_t> ents;

    // sounds
    if (!table(RefOff(v, base, base + 0x00), &ents)) return fail("sound table");
    sounds.assign(ents.size(), SoundInfo{});
    for (size_t i = 0; i < ents.size(); i++) {
        size_t o = ents[i];
        if (o == SIZE_MAX || !v.ok(o, 0x2C)) return fail("sound entry");
        SoundInfo& s = sounds[i];
        s.nameId = be32(v.p + o);
        s.fileId = be32(v.p + o + 4);
        s.playerId = be32(v.p + o + 8);
        s.has3d = RefOff(v, base, o + 0xC) != SIZE_MAX && be32(v.p + o + 0x10) != 0;
        s.volume = v.p[o + 0x14];
        s.playerPriority = v.p[o + 0x15];
        s.type = v.p[o + 0x16];
        s.remoteFilter = v.p[o + 0x17];
        s.userParam[0] = be32(v.p + o + 0x20);
        s.userParam[1] = be32(v.p + o + 0x24);
        s.panMode = v.p[o + 0x28];
        s.panCurve = v.p[o + 0x29];
        s.actorPlayerId = v.p[o + 0x2A];
        if (s.type == SOUND_TYPE_WAVE) {
            size_t w = RefOff(v, base, o + 0x18);
            if (w == SIZE_MAX || !v.ok(w, 0xC)) return fail("wave sound info");
            s.subNo = int32_t(be32(v.p + w));
            s.allocTrack = be32(v.p + w + 4);
            s.channelPriority = v.p[w + 8];
            s.releasePriorityFix = v.p[w + 9];
        }
    }
    // banks (count only)
    if (table(RefOff(v, base, base + 0x08), &ents)) bankCount = uint32_t(ents.size());
    // players
    if (!table(RefOff(v, base, base + 0x10), &ents)) return fail("player table");
    players.assign(ents.size(), PlayerInfo{});
    for (size_t i = 0; i < ents.size(); i++) {
        size_t o = ents[i];
        if (o == SIZE_MAX || !v.ok(o, 0xC)) return fail("player entry");
        players[i].nameId = be32(v.p + o);
        players[i].playableSoundCount = v.p[o + 4];
        players[i].heapSize = be32(v.p + o + 8);
    }
    // files
    if (!table(RefOff(v, base, base + 0x18), &ents)) return fail("file table");
    files.assign(ents.size(), FileInfo{});
    for (size_t i = 0; i < ents.size(); i++) {
        size_t o = ents[i];
        if (o == SIZE_MAX || !v.ok(o, 0x1C)) return fail("file entry");
        FileInfo& f = files[i];
        f.fileSize = be32(v.p + o);
        f.waveDataSize = be32(v.p + o + 4);
        f.entryNum = int32_t(be32(v.p + o + 8));
        if (be32(v.p + o + 0x10) != 0 || v.p[o + 0xC] == 1) {
            size_t po = RefOff(v, base, o + 0xC);
            if (po != SIZE_MAX && be32(v.p + o + 0x10) != 0) f.extPath = str(po);
        }
        std::vector<size_t> pos;
        if (table(RefOff(v, base, o + 0x14), &pos)) {
            for (size_t p : pos) {
                if (p == SIZE_MAX || !v.ok(p, 8)) continue;
                f.pos.push_back({be32(v.p + p), be32(v.p + p + 4)});
            }
        }
    }
    // groups
    if (!table(RefOff(v, base, base + 0x20), &ents)) return fail("group table");
    groups.assign(ents.size(), GroupInfo{});
    for (size_t i = 0; i < ents.size(); i++) {
        size_t o = ents[i];
        if (o == SIZE_MAX || !v.ok(o, 0x28)) return fail("group entry");
        GroupInfo& g = groups[i];
        g.nameId = be32(v.p + o);
        g.entryNum = int32_t(be32(v.p + o + 4));
        if (be32(v.p + o + 0xC) != 0) g.extPath = str(RefOff(v, base, o + 8));
        g.offset = be32(v.p + o + 0x10);
        g.size = be32(v.p + o + 0x14);
        g.waveDataOffset = be32(v.p + o + 0x18);
        g.waveDataSize = be32(v.p + o + 0x1C);
        std::vector<size_t> items;
        if (!table(RefOff(v, base, o + 0x20), &items)) return fail("group item table");
        for (size_t it : items) {
            if (it == SIZE_MAX || !v.ok(it, 0x14)) return fail("group item");
            g.items.push_back({be32(v.p + it), be32(v.p + it + 4), be32(v.p + it + 8), be32(v.p + it + 0xC),
                               be32(v.p + it + 0x10)});
        }
    }
    // SoundArchivePlayerInfo
    size_t pi = RefOff(v, base, base + 0x28);
    if (pi != SIZE_MAX && v.ok(pi, 14)) {
        playerInfo.seqSoundCount = be16(v.p + pi);
        playerInfo.seqTrackCount = be16(v.p + pi + 2);
        playerInfo.strmSoundCount = be16(v.p + pi + 4);
        playerInfo.strmTrackCount = be16(v.p + pi + 6);
        playerInfo.strmChannelCount = be16(v.p + pi + 8);
        playerInfo.waveSoundCount = be16(v.p + pi + 10);
        playerInfo.waveTrackCount = be16(v.p + pi + 12);
    }
    return true;
}

bool Archive::ParseSymb(const uint8_t* symb, size_t size) {
    View v{symb, size};
    if (!v.ok(0, 0x1C) || std::memcmp(symb, "SYMB", 4) != 0) return false;
    size_t base = 8;
    size_t tbl = base + be32(v.p + base);
    if (!v.ok(tbl, 4)) return false;
    uint32_t count = be32(v.p + tbl);
    if (!v.ok(tbl + 4, size_t(count) * 4)) return false;
    strings.resize(count);
    for (uint32_t i = 0; i < count; i++) {
        size_t o = base + be32(v.p + tbl + 4 + i * 4);
        if (o >= v.n) continue;
        size_t e = o;
        while (e < v.n && v.p[e]) e++;
        strings[i].assign(reinterpret_cast<const char*>(v.p + o), e - o);
    }
    return true;
}

bool ReadWaveInfo(const uint8_t* wi, const uint8_t* dataBase, WaveDesc* w) {
    *w = WaveDesc{};
    w->format = wi[0];
    if (w->format > WAVE_ADPCM) return false;
    w->loop = wi[1] != 0;
    w->channels = wi[2];
    w->sampleRate = (uint32_t(wi[3]) << 16) + be16(wi + 4);
    uint8_t locType = wi[6];
    w->loopStart = DspAddressToSample(be32(wi + 8), w->format);
    w->loopEnd = DspAddressToSample(be32(wi + 0xC), w->format) + 1;
    uint32_t chTbl = be32(wi + 0x10);
    uint32_t dataLoc = be32(wi + 0x14);
    if (w->channels < 1 || w->sampleRate == 0) return false;
    const uint8_t* base;
    if (locType == 0) base = dataBase ? dataBase + dataLoc : wi + dataLoc + 8;  // as WaveFileReader
    else return false;  // absolute addresses: never in files
    int nch = w->channels > 2 ? 2 : w->channels;
    size_t bytes;
    switch (w->format) {
    case WAVE_ADPCM: bytes = (size_t(w->loopEnd) + 13) / 14 * 8; break;
    case WAVE_PCM16: bytes = size_t(w->loopEnd) * 2; break;
    default: bytes = w->loopEnd; break;
    }
    for (int c = 0; c < nch; c++) {
        const uint8_t* ci = wi + be32(wi + chTbl + c * 4);
        WaveChannel& ch = w->ch[c];
        ch.data = base + be32(ci);
        uint32_t adpcmOff = be32(ci + 4);
        if (adpcmOff && w->format == WAVE_ADPCM) {
            const uint8_t* a = wi + adpcmOff;
            for (int k = 0; k < 16; k++) ch.coef[k] = int16_t(be16(a + k * 2));
            ch.gain = be16(a + 0x20);
            ch.predScale = be16(a + 0x22);
            ch.yn1 = int16_t(be16(a + 0x24));
            ch.yn2 = int16_t(be16(a + 0x26));
            ch.loopPredScale = be16(a + 0x28);
            ch.loopYn1 = int16_t(be16(a + 0x2A));
            ch.loopYn2 = int16_t(be16(a + 0x2C));
        }
        if (!w->dataBegin || ch.data < w->dataBegin) w->dataBegin = ch.data;
        if (!w->dataEnd || ch.data + bytes > w->dataEnd) w->dataEnd = ch.data + bytes;
    }
    if (w->channels > 2) w->channels = 2;
    return true;
}

int RwsdSoundCount(const uint8_t* rwsd, size_t size) {
    View v{rwsd, size};
    if (!v.ok(0, 0x20) || std::memcmp(rwsd, "RWSD", 4) != 0) return 0;
    size_t data = be32(rwsd + 0x10);
    if (!v.ok(data, 0xC)) return 0;
    return int(be32(rwsd + data + 8));
}

bool ReadWaveSound(const uint8_t* rwsd, size_t rwsdSize, const uint8_t* waveData, size_t waveDataSize, int index,
                   WsdSoundInfo* info, WsdNoteInfo* note, WaveDesc* wave, std::string* err) {
    View v{rwsd, rwsdSize};
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    if (!v.ok(0, 0x20) || std::memcmp(rwsd, "RWSD", 4) != 0) return fail("RWSD magic");
    uint16_t version = be16(rwsd + 6);
    size_t data = be32(rwsd + 0x10);
    size_t waveBlk = be32(rwsd + 0x18);
    if (!v.ok(data, 0xC) || std::memcmp(rwsd + data, "DATA", 4) != 0) return fail("RWSD DATA");
    size_t base = data + 8;
    uint32_t count = be32(rwsd + base);
    if (index < 0 || uint32_t(index) >= count || !v.ok(base + 4, size_t(count) * 8)) return fail("wsd index");
    size_t wsd = RefOff(v, base, base + 4 + size_t(index) * 8);
    if (wsd == SIZE_MAX || !v.ok(wsd, 0x18)) return fail("wsd ref");

    *info = WsdSoundInfo{};
    size_t wi = RefOff(v, base, wsd);
    if (wi != SIZE_MAX && v.ok(wi, 0xA)) {
        if (version >= 0x0101) {
            info->pitch = bef32(rwsd + wi);
            info->pan = rwsd[wi + 4];
            info->surroundPan = rwsd[wi + 5];
        }
        if (version >= 0x0102) {
            info->fxSendA = rwsd[wi + 6];
            info->fxSendB = rwsd[wi + 7];
            info->fxSendC = rwsd[wi + 8];
            info->mainSend = rwsd[wi + 9];
        }
    }
    size_t nt = RefOff(v, base, wsd + 0x10);
    if (nt == SIZE_MAX || !v.ok(nt, 4) || be32(rwsd + nt) == 0) return fail("note table");
    size_t ni = RefOff(v, base, nt + 4);
    if (ni == SIZE_MAX || !v.ok(ni, 0x14)) return fail("note info");
    *note = WsdNoteInfo{};
    note->waveIndex = int32_t(be32(rwsd + ni));
    note->attack = rwsd[ni + 4];
    note->decay = rwsd[ni + 5];
    note->sustain = rwsd[ni + 6];
    note->release = rwsd[ni + 7];
    note->hold = be16(rwsd + ni + 8);
    note->originalKey = rwsd[ni + 0xC];
    note->volume = rwsd[ni + 0xD];
    if (version >= 0x0101) {
        note->pan = rwsd[ni + 0xE];
        note->surroundPan = rwsd[ni + 0xF];
        note->pitch = bef32(rwsd + ni + 0x10);
    }

    // Wave: from the RWSD's own WAVE block, or from the RWAR in the wave data block.
    if (waveBlk == 0) {
        if (!waveData || waveDataSize < 0x20 || std::memcmp(waveData, "RWAR", 4) != 0) return fail("RWAR magic");
        View a{waveData, waveDataSize};
        size_t tabl = be32(waveData + 0x10);
        size_t dat = be32(waveData + 0x18);
        if (!a.ok(tabl, 0xC) || !a.ok(dat, 8)) return fail("RWAR blocks");
        uint32_t n = be32(waveData + tabl + 8);
        if (note->waveIndex < 0 || uint32_t(note->waveIndex) >= n) return fail("wave index");
        size_t item = tabl + 0xC + size_t(note->waveIndex) * 12;
        if (!a.ok(item, 12)) return fail("RWAR item");
        size_t rwav = dat + be32(waveData + item + 4);
        if (!a.ok(rwav, 0x20) || std::memcmp(waveData + rwav, "RWAV", 4) != 0) return fail("RWAV magic");
        size_t infoBlk = rwav + be32(waveData + rwav + 0x10);
        if (!a.ok(infoBlk, 0x24)) return fail("RWAV info");
        if (!ReadWaveInfo(waveData + infoBlk + 8, nullptr, wave)) return fail("RWAV wave info");
    } else {
        if (!v.ok(waveBlk, 0xC)) return fail("WAVE block");
        const uint8_t* wb = rwsd + waveBlk;
        size_t wiOff;
        if (version >= 0x0101) {
            uint32_t n = be32(wb + 8);
            if (note->waveIndex < 0 || uint32_t(note->waveIndex) >= n) return fail("wave index");
            wiOff = waveBlk + be32(wb + 0xC + note->waveIndex * 4);
        } else {
            wiOff = waveBlk + be32(wb + 8 + note->waveIndex * 4);
        }
        if (!v.ok(wiOff, 0x1C)) return fail("wave info");
        if (!waveData) return fail("no wave data");
        if (!ReadWaveInfo(rwsd + wiOff, waveData, wave)) return fail("wave info");
    }
    return true;
}

}  // namespace swvsnd

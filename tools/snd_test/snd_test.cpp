// snd_test: checks for swv_snd (platform/snd) on the real sound archive.
//
//   snd_test info   ROOT                    archive summary and a survey of every wave sound
//   snd_test list   ROOT [first [count]]    sound table (id, label, file, wave format...)
//   snd_test decode ROOT OUTDIR N|id,id..   decode sounds to WAV with our DSP-ADPCM decoder and compare them
//                                           with FFmpeg (the raw ADPCM is wrapped in a BRSTM for it)
//   snd_test api    ROOT OUTDIR             drive the nw4r entry points like GnkMsManager does, mix offline
//   snd_test play   ROOT id [id..]          play sounds on the audio device through SDL3 (swv_audio_init)
//
// ROOT is the directory that contains DISK1 (the disc's files/). `api` and `play` start sounds and need the envelope
// attack table, which is game data: it is read from the main.dol named by SWV_MAIN_DOL (e.g. the decomp's
// orig/SAKENS/sys/main.dol), docs/sound.md "Envelope tables".
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "snd_adpcm.h"
#include "snd_engine.h"
#include "snd_format.h"
#include "swv/platform.h"
#include "swv/snd.h"
#include "swv/snd_nw4r_api.h"

using namespace swvsnd;

static const char* kArchivePath = "DISK1/SOUND/SE/sakurav.brsar";
static int g_fail = 0;

static void Check(bool ok, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("  [%s] ", ok ? "ok" : "FAIL");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    if (!ok) g_fail++;
}

// ---------------------------------------------------------------------------------------------------
// Direct archive access (independent of the nw4r API layer)

struct Disc {
    Archive arc;
    FILE* f = nullptr;
    std::string path;
    std::map<uint32_t, std::pair<std::vector<uint8_t>, std::vector<uint8_t>>> groupCache;

    bool Open(const char* root) {
        swv_set_data_root(root);
        path = ResolveDataPath(kArchivePath);
        if (path.empty()) return false;
        f = fopen(path.c_str(), "rb");
        if (!f) return false;
        uint8_t h[0x28];
        if (fread(h, 1, sizeof h, f) != sizeof h || !arc.ParseHeader(h, sizeof h)) return false;
        std::vector<uint8_t> info(arc.infoSize), symb(arc.symbSize);
        if (!Read(arc.infoOffset, info.data(), info.size())) return false;
        std::string err;
        if (!arc.ParseInfo(info.data(), info.size(), &err)) {
            fprintf(stderr, "INFO: %s\n", err.c_str());
            return false;
        }
        if (arc.symbSize && Read(arc.symbOffset, symb.data(), symb.size())) arc.ParseSymb(symb.data(), symb.size());
        return true;
    }
    bool Read(uint64_t off, void* dst, size_t n) {
        if (fseeko(f, off_t(off), SEEK_SET)) return false;
        return fread(dst, 1, n, f) == n;
    }
    const std::pair<std::vector<uint8_t>, std::vector<uint8_t>>* Group(uint32_t g) {
        auto it = groupCache.find(g);
        if (it != groupCache.end()) return &it->second;
        if (groupCache.size() > 8) groupCache.clear();
        const GroupInfo& gi = arc.groups[g];
        auto& e = groupCache[g];
        e.first.resize(gi.size);
        e.second.resize(gi.waveDataSize);
        if (!Read(gi.offset, e.first.data(), gi.size) ||
            (gi.waveDataSize && !Read(gi.waveDataOffset, e.second.data(), gi.waveDataSize))) {
            groupCache.erase(g);
            return nullptr;
        }
        return &e;
    }
    // Locates the RWSD and wave data of a sound through the first group that holds its file.
    bool SoundData(uint32_t id, const uint8_t** rwsd, size_t* rwsdSize, const uint8_t** wave, size_t* waveSize,
                   uint32_t* groupOut = nullptr) {
        const SoundInfo& s = arc.sounds[id];
        if (s.fileId >= arc.files.size()) return false;
        for (const FilePos& p : arc.files[s.fileId].pos) {
            if (p.groupId >= arc.groups.size()) continue;
            const GroupInfo& g = arc.groups[p.groupId];
            if (p.index >= g.items.size()) continue;
            auto* gd = Group(p.groupId);
            if (!gd) return false;
            const GroupItem& it = g.items[p.index];
            *rwsd = gd->first.data() + it.offset;
            *rwsdSize = it.size;
            *wave = gd->second.empty() ? nullptr : gd->second.data() + it.waveDataOffset;
            *waveSize = it.waveDataSize;
            if (groupOut) *groupOut = p.groupId;
            return true;
        }
        return false;
    }
    const char* Name(uint32_t id) {
        const char* n = arc.String(arc.sounds[id].nameId);
        return n ? n : "?";
    }
};

static bool OpenDisc(Disc& d, const char* root) {
    if (!d.Open(root)) {
        fprintf(stderr, "cannot open %s under %s\n", kArchivePath, root);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------
// WAV / BRSTM writers

static void PutLE32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; i++) v.push_back(uint8_t(x >> (8 * i))); }
static void PutLE16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); }

static bool WriteWav(const std::string& path, const int16_t* pcm, size_t frames, int channels, int rate) {
    std::vector<uint8_t> h;
    h.insert(h.end(), {'R', 'I', 'F', 'F'});
    PutLE32(h, uint32_t(36 + frames * channels * 2));
    h.insert(h.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    PutLE32(h, 16);
    PutLE16(h, 1);
    PutLE16(h, uint16_t(channels));
    PutLE32(h, uint32_t(rate));
    PutLE32(h, uint32_t(rate * channels * 2));
    PutLE16(h, uint16_t(channels * 2));
    PutLE16(h, 16);
    h.insert(h.end(), {'d', 'a', 't', 'a'});
    PutLE32(h, uint32_t(frames * channels * 2));
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    fwrite(h.data(), 1, h.size(), f);
    fwrite(pcm, 2, frames * channels, f);
    fclose(f);
    return true;
}

static void PutBE32(std::vector<uint8_t>& v, size_t at, uint32_t x) {
    for (int i = 0; i < 4; i++) v[at + i] = uint8_t(x >> (24 - 8 * i));
}
static void PutBE16(std::vector<uint8_t>& v, size_t at, uint16_t x) { v[at] = uint8_t(x >> 8); v[at + 1] = uint8_t(x); }

// Wraps the raw DSP-ADPCM channels of `w` (one pass, up to loopEnd) into a single-block BRSTM, so that an
// independent decoder (FFmpeg's brstm demuxer + adpcm_thp) can decode exactly the same bits.
static std::vector<uint8_t> MakeBrstm(const WaveDesc& w) {
    const int nch = w.channels;
    const uint32_t samples = w.loopEnd;
    const uint32_t used = (samples + 13) / 14 * 8;
    const uint32_t padded = (used + 31) & ~31u;
    const size_t headOff = 0x40;
    const size_t headSize = 0x80 + size_t(nch) * 0x38 + 0x20;  // generous, 32-aligned below
    const size_t headSizeA = (headSize + 31) & ~size_t(31);
    const size_t adpcOff = headOff + headSizeA;
    const size_t adpcSize = (8 + size_t(nch) * 4 + 31) & ~size_t(31);
    const size_t dataOff = adpcOff + adpcSize;
    const size_t dataSize = 0x20 + size_t(padded) * nch;
    std::vector<uint8_t> b(dataOff + dataSize, 0);
    std::memcpy(&b[0], "RSTM", 4);
    PutBE16(b, 4, 0xFEFF);
    PutBE16(b, 6, 0x0100);
    PutBE32(b, 8, uint32_t(b.size()));
    PutBE16(b, 0xC, 0x40);
    PutBE16(b, 0xE, 2);
    PutBE32(b, 0x10, uint32_t(headOff));
    PutBE32(b, 0x14, uint32_t(headSizeA));
    PutBE32(b, 0x18, uint32_t(adpcOff));
    PutBE32(b, 0x1C, uint32_t(adpcSize));
    PutBE32(b, 0x20, uint32_t(dataOff));
    PutBE32(b, 0x24, uint32_t(dataSize));
    // HEAD: three DataRefs (relative to HEAD+8): stream info, track table, channel table
    size_t h = headOff;
    std::memcpy(&b[h], "HEAD", 4);
    PutBE32(b, h + 4, uint32_t(headSizeA));
    const uint32_t r1 = 0x18, r2 = 0x50, r3 = 0x60;
    PutBE32(b, h + 0x08, 0x01000000); PutBE32(b, h + 0x0C, r1);
    PutBE32(b, h + 0x10, 0x01000000); PutBE32(b, h + 0x14, r2);
    PutBE32(b, h + 0x18, 0x01000000); PutBE32(b, h + 0x1C, r3);
    size_t si = h + 8 + r1;
    b[si + 0] = 2;  // ADPCM
    b[si + 1] = 0;  // no loop: decode one pass
    b[si + 2] = uint8_t(nch);
    PutBE16(b, si + 4, uint16_t(w.sampleRate));
    PutBE32(b, si + 8, 0);                              // loop start
    PutBE32(b, si + 0xC, samples);                      // total samples
    PutBE32(b, si + 0x10, uint32_t(dataOff + 0x20));    // absolute data offset
    PutBE32(b, si + 0x14, 1);                           // blocks
    PutBE32(b, si + 0x18, padded);                      // block size
    PutBE32(b, si + 0x1C, samples);                     // samples per block
    PutBE32(b, si + 0x20, used);                        // last block used bytes
    PutBE32(b, si + 0x24, samples);                     // last block samples
    PutBE32(b, si + 0x28, padded);                      // last block padded size
    PutBE32(b, si + 0x2C, samples);                     // ADPC interval
    PutBE32(b, si + 0x30, 4);                           // ADPC bytes per entry
    size_t tt = h + 8 + r2;
    b[tt] = 1;  // one track
    b[tt + 1] = 0;
    PutBE32(b, tt + 4, 0x01000000);
    PutBE32(b, tt + 8, r2 + 0xC);
    b[tt + 0xC] = uint8_t(nch);
    b[tt + 0xD] = 0;
    b[tt + 0xE] = 1;
    size_t ct = h + 8 + r3;
    b[ct] = uint8_t(nch);
    for (int c = 0; c < nch; c++) {
        uint32_t chInfo = r3 + 4 + uint32_t(nch) * 8 + uint32_t(c) * 0x38;
        PutBE32(b, ct + 4 + c * 8, 0x01000000);
        PutBE32(b, ct + 8 + c * 8, chInfo);
        size_t ci = h + 8 + chInfo;
        PutBE32(b, ci, 0x01000000);
        PutBE32(b, ci + 4, chInfo + 8);
        const WaveChannel& ch = w.ch[c];
        for (int k = 0; k < 16; k++) PutBE16(b, ci + 8 + k * 2, uint16_t(ch.coef[k]));
        PutBE16(b, ci + 8 + 0x20, ch.gain);
        PutBE16(b, ci + 8 + 0x22, ch.predScale);
        PutBE16(b, ci + 8 + 0x24, uint16_t(ch.yn1));
        PutBE16(b, ci + 8 + 0x26, uint16_t(ch.yn2));
        PutBE16(b, ci + 8 + 0x28, ch.loopPredScale);
        PutBE16(b, ci + 8 + 0x2A, uint16_t(ch.loopYn1));
        PutBE16(b, ci + 8 + 0x2C, uint16_t(ch.loopYn2));
    }
    // ADPC: history at the start of each block (one block: the initial history)
    std::memcpy(&b[adpcOff], "ADPC", 4);
    PutBE32(b, adpcOff + 4, uint32_t(adpcSize));
    for (int c = 0; c < nch; c++) {
        PutBE16(b, adpcOff + 8 + c * 4, uint16_t(w.ch[c].yn1));
        PutBE16(b, adpcOff + 10 + c * 4, uint16_t(w.ch[c].yn2));
    }
    std::memcpy(&b[dataOff], "DATA", 4);
    PutBE32(b, dataOff + 4, uint32_t(dataSize));
    PutBE32(b, dataOff + 8, 0x18);
    for (int c = 0; c < nch; c++) std::memcpy(&b[dataOff + 0x20 + size_t(c) * padded], w.ch[c].data, used);
    return b;
}

// Decodes one pass of every channel (no looping), interleaved.
static std::vector<int16_t> DecodeAll(const WaveDesc& w, bool round = true) {
    std::vector<int16_t> out(size_t(w.loopEnd) * w.channels);
    WaveDesc nl = w;
    nl.loop = false;
    std::vector<int16_t> tmp(w.loopEnd);
    for (int c = 0; c < w.channels; c++) {
        ChannelReader r;
        r.round = round;
        r.Start(&nl, c, 0);
        r.Read(tmp.data(), int(w.loopEnd));
        for (uint32_t i = 0; i < w.loopEnd; i++) out[size_t(i) * w.channels + c] = tmp[i];
    }
    return out;
}

static bool RunFfmpeg(const std::string& in, int channels, std::vector<int16_t>* out) {
    std::string cmd = "ffmpeg -v error -nostdin -i '" + in + "' -f s16le -acodec pcm_s16le -";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return false;
    out->clear();
    int16_t buf[4096];
    size_t n;
    while ((n = fread(buf, 2, 4096, p)) > 0) out->insert(out->end(), buf, buf + n);
    return pclose(p) == 0;
}

// ---------------------------------------------------------------------------------------------------
// info / list

static const char* FmtName(int f) { return f == WAVE_ADPCM ? "ADPCM" : f == WAVE_PCM16 ? "PCM16" : "PCM8"; }

static int CmdInfo(const char* root) {
    Disc d;
    if (!OpenDisc(d, root)) return 1;
    Archive& a = d.arc;
    printf("%s\n  RSAR v%d.%d, %u bytes; SYMB 0x%x, INFO 0x%x @0x%x, FILE 0x%x @0x%x\n", d.path.c_str(), a.version >> 8,
           a.version & 0xFF, a.fileSize, a.symbSize, a.infoSize, a.infoOffset, a.fileImageSize, a.fileOffset);
    printf("  %zu sounds, %u banks, %zu players, %zu files, %zu groups, %zu strings\n", a.sounds.size(), a.bankCount,
           a.players.size(), a.files.size(), a.groups.size(), a.strings.size());
    const ArchivePlayerInfo& pi = a.playerInfo;
    printf("  SoundArchivePlayerInfo: seq %u/%u tracks, strm %u/%u/%u ch, wave %u sounds/%u tracks\n", pi.seqSoundCount,
           pi.seqTrackCount, pi.strmSoundCount, pi.strmTrackCount, pi.strmChannelCount, pi.waveSoundCount,
           pi.waveTrackCount);
    for (size_t i = 0; i < a.players.size(); i++)
        printf("  player %zu '%s': playable %u, heap %u\n", i, a.String(a.players[i].nameId) ? a.String(a.players[i].nameId) : "?",
               a.players[i].playableSoundCount, a.players[i].heapSize);
    std::map<int, int> types, vols, prios, panModes, panCurves, has3d;
    for (auto& s : a.sounds) {
        types[s.type]++;
        prios[s.playerPriority]++;
        panModes[s.panMode]++;
        panCurves[s.panCurve]++;
        vols[s.volume]++;
        has3d[s.has3d]++;
    }
    auto dump = [](const char* n, std::map<int, int>& m) {
        printf("  %s:", n);
        int k = 0;
        for (auto& e : m) {
            if (k++ == 12) { printf(" ..."); break; }
            printf(" %d:%d", e.first, e.second);
        }
        printf("\n");
    };
    dump("sound types", types);
    dump("player priority", prios);
    dump("volume", vols);
    dump("pan mode", panModes);
    dump("pan curve", panCurves);
    dump("3D param", has3d);
    uint64_t gsize = 0, gwave = 0, maxg = 0;
    for (auto& g : a.groups) {
        gsize += g.size;
        gwave += g.waveDataSize;
        maxg = std::max<uint64_t>(maxg, uint64_t(g.size) + g.waveDataSize);
    }
    printf("  groups: %.1f MB of RWSD, %.1f MB of wave data, largest group %.2f MB\n", gsize / 1048576.0,
           gwave / 1048576.0, maxg / 1048576.0);

    // survey of every wave sound, group by group
    std::map<int, int> rwsdVer, fmts, chans, rates, loops, wsPan, wsPitch, notePan, noteVol, notePitch, adsr, mainSend,
        histNZ, waveBlock, fx;
    int ok = 0, bad = 0, dataRule = 0, inBounds = 0;
    std::vector<uint8_t> seen(a.sounds.size(), 0);
    uint64_t totalSamples = 0;
    for (uint32_t id = 0; id < a.sounds.size(); id++) {
        if (a.sounds[id].type != SOUND_TYPE_WAVE) continue;
        const uint8_t *rwsd, *wave;
        size_t rs, ws;
        if (!d.SoundData(id, &rwsd, &rs, &wave, &ws)) { bad++; continue; }
        WsdSoundInfo wi;
        WsdNoteInfo ni;
        WaveDesc w;
        std::string err;
        if (!ReadWaveSound(rwsd, rs, wave, ws, a.sounds[id].subNo, &wi, &ni, &w, &err)) {
            if (bad++ < 5) printf("  sound %u: %s\n", id, err.c_str());
            continue;
        }
        ok++;
        rwsdVer[be16(rwsd + 6)]++;
        waveBlock[be32(rwsd + 0x18) != 0]++;
        fmts[w.format]++;
        chans[w.channels]++;
        rates[int(w.sampleRate)]++;
        loops[w.loop]++;
        wsPan[wi.pan]++;
        wsPitch[wi.pitch != 1.0f]++;
        mainSend[wi.mainSend]++;
        fx[wi.fxSendA + wi.fxSendB + wi.fxSendC != 0]++;
        notePan[ni.pan]++;
        noteVol[ni.volume]++;
        notePitch[ni.pitch != 1.0f]++;
        adsr[(ni.attack != 127) | ((ni.decay != 127) << 1) | ((ni.sustain != 127) << 2) | ((ni.release != 127) << 3)]++;
        histNZ[w.ch[0].yn1 != 0 || w.ch[0].yn2 != 0]++;
        totalSamples += w.loopEnd;
        // the RWAV data rule: channel 0 data == DATA block + 8 of its RWAV (checked via the RWAR)
        if (wave && be32(rwsd + 0x18) == 0) {
            size_t tabl = be32(wave + 0x10), dat = be32(wave + 0x18);
            size_t rwav = dat + be32(wave + tabl + 0xC + size_t(ni.waveIndex) * 12 + 4);
            const uint8_t* rw = wave + rwav;
            const uint8_t* dataBlk = rw + be32(rw + 0x18);
            if (w.ch[0].data == dataBlk + 8 && std::memcmp(dataBlk, "DATA", 4) == 0) dataRule++;
            if (w.dataEnd <= wave + ws && w.dataBegin >= wave) inBounds++;
        }
    }
    printf("  wave sounds parsed: %d ok, %d failed; %.1f M samples in all\n", ok, bad, totalSamples / 1e6);
    printf("  channel data at RWAV DATA+8: %d/%d; wave data inside the group's RWAR: %d/%d\n", dataRule, ok, inBounds, ok);
    dump("RWSD version", rwsdVer);
    dump("RWSD has WAVE block", waveBlock);
    dump("format (0 PCM8,1 PCM16,2 ADPCM)", fmts);
    dump("channels", chans);
    dump("sample rate", rates);
    dump("loop", loops);
    dump("wsd pan", wsPan);
    dump("wsd pitch != 1", wsPitch);
    dump("wsd main send", mainSend);
    dump("wsd fx send != 0", fx);
    dump("note pan", notePan);
    dump("note volume", noteVol);
    dump("note pitch != 1", notePitch);
    dump("ADSR != 127 (bits A,D,S,R)", adsr);
    dump("initial history != 0", histNZ);
    return bad ? 1 : 0;
}

static int CmdList(const char* root, int first, int count) {
    Disc d;
    if (!OpenDisc(d, root)) return 1;
    int last = std::min<int>(int(d.arc.sounds.size()), first + count);
    printf("%6s %-28s %4s %5s %4s %5s %2s %6s %8s %4s %3s %3s\n", "id", "label", "file", "group", "sub", "fmt", "ch", "rate",
           "samples", "loop", "vol", "pri");
    for (int id = first; id < last; id++) {
        const SoundInfo& s = d.arc.sounds[id];
        const uint8_t *rwsd, *wave;
        size_t rs, ws;
        uint32_t g = 0;
        WsdSoundInfo wi;
        WsdNoteInfo ni;
        WaveDesc w;
        std::string err;
        bool ok = d.SoundData(id, &rwsd, &rs, &wave, &ws, &g) && ReadWaveSound(rwsd, rs, wave, ws, s.subNo, &wi, &ni, &w, &err);
        if (ok)
            printf("%6d %-28s %4u %5u %4d %5s %2d %6u %8u %4d %3u %3u\n", id, d.Name(id), s.fileId, g, s.subNo,
                   FmtName(w.format), w.channels, w.sampleRate, w.loopEnd, w.loop, s.volume, s.playerPriority);
        else
            printf("%6d %-28s %4u  (%s)\n", id, d.Name(id), s.fileId, err.c_str());
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------------
// decode + compare with FFmpeg

static int CmdDecode(const char* root, const char* outdir, const char* sel) {
    Disc d;
    if (!OpenDisc(d, root)) return 1;
    std::vector<uint32_t> ids;
    if (strchr(sel, ',') || std::string(sel).find_first_not_of("0123456789") != std::string::npos) {
        for (const char* p = sel; *p;) {
            ids.push_back(uint32_t(strtoul(p, const_cast<char**>(&p), 0)));
            while (*p == ',') p++;
        }
    } else {
        int n = atoi(sel);
        std::vector<uint32_t> waves;
        for (uint32_t i = 0; i < d.arc.sounds.size(); i++)
            if (d.arc.sounds[i].type == SOUND_TYPE_WAVE) waves.push_back(i);
        for (int k = 0; k < n && !waves.empty(); k++) ids.push_back(waves[size_t(k) * waves.size() / size_t(n)]);
    }
    int same = 0, diff = 0, errs = 0, stereo = 0, looped = 0, maxDiff = 0, loopOk = 0, ctxRound = 0, ctxTrunc = 0, ctxTotal = 0;
    double snrMin = 1e9;
    uint64_t samples = 0;
    for (uint32_t id : ids) {
        const uint8_t *rwsd, *wave;
        size_t rs, ws;
        WsdSoundInfo wi;
        WsdNoteInfo ni;
        WaveDesc w;
        std::string err;
        if (id >= d.arc.sounds.size() || !d.SoundData(id, &rwsd, &rs, &wave, &ws) ||
            !ReadWaveSound(rwsd, rs, wave, ws, d.arc.sounds[id].subNo, &wi, &ni, &w, &err)) {
            printf("  %u: cannot read (%s)\n", id, err.c_str());
            errs++;
            continue;
        }
        if (w.format != WAVE_ADPCM) {
            printf("  %u: not ADPCM\n", id);
            continue;
        }
        std::vector<int16_t> mine = DecodeAll(w);
        std::vector<int16_t> trunc = DecodeAll(w, false);
        std::string base = std::string(outdir) + "/" + std::to_string(id);
        WriteWav(base + ".wav", mine.data(), w.loopEnd, w.channels, int(w.sampleRate));
        std::vector<uint8_t> brstm = MakeBrstm(w);
        FILE* f = fopen((base + ".brstm").c_str(), "wb");
        fwrite(brstm.data(), 1, brstm.size(), f);
        fclose(f);
        std::vector<int16_t> ref;
        if (!RunFfmpeg(base + ".brstm", w.channels, &ref)) {
            printf("  %u: ffmpeg failed\n", id);
            errs++;
            continue;
        }
        stereo += w.channels == 2;
        looped += w.loop;
        samples += w.loopEnd;
        // (a) with the rounding term off, our decoder must equal FFmpeg's adpcm_thp bit for bit
        size_t firstDiff = SIZE_MAX;
        for (size_t i = 0; i < std::min(ref.size(), trunc.size()); i++)
            if (ref[i] != trunc[i]) { firstDiff = i; break; }
        if (firstDiff == SIZE_MAX && ref.size() == trunc.size()) {
            same++;
        } else {
            diff++;
            printf("  %u (%s): truncating decode differs from FFmpeg: ours %zu values, ffmpeg %zu, first at %zu\n", id,
                   d.Name(id), trunc.size(), ref.size(), firstDiff);
        }
        // (b) the hardware-exact (rounding) decode vs FFmpeg's truncating one: small drift only
        double sig = 0, err2 = 0;
        int md = 0;
        for (size_t i = 0; i < std::min(ref.size(), mine.size()); i++) {
            int e = int(mine[i]) - int(ref[i]);
            md = std::max(md, std::abs(e));
            sig += double(mine[i]) * mine[i];
            err2 += double(e) * e;
        }
        maxDiff = std::max(maxDiff, md);
        // (c) loops: the second pass (after the jump with the loop context) must repeat the first pass
        if (w.loop && w.loopStart < w.loopEnd) {
            bool same2 = true;
            for (int c = 0; c < w.channels; c++) {
                ChannelReader r;
                r.Start(&w, c, 0);
                uint32_t len = w.loopEnd - w.loopStart;
                std::vector<int16_t> a(w.loopEnd), b(len);
                r.Read(a.data(), int(w.loopEnd));
                r.Read(b.data(), int(len));
                for (uint32_t i = 0; i < len; i++)
                    if (b[i] != a[w.loopStart + i]) { same2 = false; break; }
            }
            loopOk += same2;
            // which rounding did the encoder assume? its loop context is its own decode at loopStart-1/-2
            if (w.loopStart >= 2) {
                bool mr = true, mt = true;
                for (int c = 0; c < w.channels; c++) {
                    const WaveChannel& ch = w.ch[c];
                    size_t i1 = size_t(w.loopStart - 1) * w.channels + c, i2 = size_t(w.loopStart - 2) * w.channels + c;
                    mr = mr && mine[i1] == ch.loopYn1 && mine[i2] == ch.loopYn2;
                    mt = mt && trunc[i1] == ch.loopYn1 && trunc[i2] == ch.loopYn2;
                }
                ctxRound += mr;
                ctxTrunc += mt;
                ctxTotal++;
            }
            if (!same2) printf("  %u: second loop pass differs from the first\n", id);
        }
        if (sig > 0) snrMin = std::min(snrMin, err2 > 0 ? 10 * log10(sig / err2) : 200.0);
    }
    printf("rounding decode vs FFmpeg: max |difference| %d LSB, worst SNR %.1f dB\n", maxDiff, snrMin);
    printf("loops: %d/%d second passes identical to the first\n", loopOk, looped);
    printf("loop contexts (encoder's history at loopStart) reproduced: rounding decode %d/%d, truncating decode %d/%d\n",
           ctxRound, ctxTotal, ctxTrunc, ctxTotal);
    printf("decode: %zu sounds (%d stereo, %d looped, %.2f M samples per channel): %d bit-identical to FFmpeg (truncating mode), %d differ, "
           "%d errors\n",
           ids.size(), stereo, looped, samples / 1e6, same, diff, errs);
    return (diff || errs || loopOk != looped) ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------------
// API test: the GnkMsManager call sequence, offline mixing

struct Game {
    std::vector<uint8_t> mgr = std::vector<uint8_t>(0x7A0, 0);  // GnkMsManager
    std::vector<uint8_t> info, mem, strm;
    std::vector<uint8_t> heapMem;
    uint32_t handles[8] = {};
    void* arc() { return &mgr[0x154]; }
    void* player() { return &mgr[0x2E0]; }
    void* startable() { return &mgr[0x2EC]; }
    void* heap() { return &mgr[0x3CC]; }
};

static std::vector<int16_t> g_out;  // everything mixed during the API test (for listening)

static void RunFrames(Game& g, int frames, std::vector<int16_t>* capture = nullptr) {
    int16_t buf[800 * 2];
    for (int i = 0; i < frames; i++) {
        Update__Q34nw4r3snd18SoundArchivePlayerFv(g.player());
        swv_snd_mix(buf, 800);  // 48000 / 60
        g_out.insert(g_out.end(), buf, buf + 1600);
        if (capture) capture->insert(capture->end(), buf, buf + 1600);
    }
}

static double Rms(const std::vector<int16_t>& v, size_t from = 0, size_t to = SIZE_MAX) {
    to = std::min(to, v.size());
    double s = 0;
    for (size_t i = from; i < to; i++) s += double(v[i]) * v[i];
    return to > from ? sqrt(s / double(to - from)) : 0;
}

static int g_axCalls = 0;
static void TestAxCallback() { g_axCalls++; }

static int CmdApi(const char* root, const char* outdir) {
    Disc d;  // for picking sounds and reference decodes
    if (!OpenDisc(d, root)) return 1;
    swv_snd_set_idle_drain(0);
    Game g;
    printf("init (GnkMsManager_ctor order):\n");
    __ct__Q34nw4r3snd15DvdSoundArchiveFv(g.arc());
    __ct__Q34nw4r3snd18SoundArchivePlayerFv(g.player());
    __ct__Q34nw4r3snd9SoundHeapFv(g.heap());
    AIInit(nullptr);
    AXInit();
    MIXInit();
    AXRegisterCallback(reinterpret_cast<void*>(&TestAxCallback));
    InitSoundSystem__Q34nw4r3snd11SoundSystemFll(3, 4);
    SwvSndAxManager* ax = GetInstance__Q44nw4r3snd6detail9AxManagerFv();
    Check(GetOutputMode__Q44nw4r3snd6detail9AxManagerFv(ax) == 0, "output mode stereo (0)");
    printf("setup (GnkMsManager_SetupSoundArchive order):\n");
    Check(Open__Q34nw4r3snd15DvdSoundArchiveFPCc(g.arc(), kArchivePath) == 1, "DvdSoundArchive::Open");
    uint32_t infoSize = *reinterpret_cast<uint32_t*>(&g.mgr[0x278]);
    Check(infoSize == d.arc.infoSize, "GnkMsManager+0x278 (DvdSoundArchive+0x124) = INFO size 0x%x", infoSize);
    g.info.resize(infoSize);
    Check(LoadHeader__Q34nw4r3snd15DvdSoundArchiveFPvUl(g.arc(), g.info.data(), infoSize) == 1, "LoadHeader");
    uint32_t t1 = GetRequiredMemSize__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchive(g.player(), g.arc());
    uint32_t t2 = GetRequiredStrmBufferSize__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchive(g.player(), g.arc());
    g.mem.resize(t1);
    g.strm.resize(t2);
    Check(Setup__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchivePvUlPvUl(g.player(), g.arc(), g.mem.data(), t1,
                                                                                    g.strm.data(), t2) == 1,
          "SoundArchivePlayer::Setup (mem %u, strm %u)", t1, t2);
    Check(IsAvailable__Q34nw4r3snd12SoundArchiveCFv(g.arc()) == 1, "SoundArchive::IsAvailable");
    g.heapMem.resize(14 << 20);  // MemMap region 11 "Static SE"
    Check(Create__Q34nw4r3snd9SoundHeapFPvUl(g.heap(), g.heapMem.data(), uint32_t(g.heapMem.size())) == 1,
          "SoundHeap::Create (14 MB)");

    // pick a group with a mono non-looping sound and a looping one if possible
    const Archive& a = d.arc;
    int level0 = SaveState__Q34nw4r3snd9SoundHeapFv(g.heap());
    Check(level0 == 1, "SaveState -> %d", level0);
    // the sound used for the level checks: first wave sound of group 0's first file
    // a group (that fits the 14 MB heap) with a short mono non-48k sound, a looping sound and a stereo one
    uint32_t grp = 0, sid = UINT32_MAX, sidLoop = UINT32_MAX, sidStereo = UINT32_MAX;
    for (uint32_t gi = 0; gi < a.groups.size(); gi++) {
        if (uint64_t(a.groups[gi].size) + a.groups[gi].waveDataSize > (8u << 20)) continue;
        uint32_t cs = UINT32_MAX, cl = UINT32_MAX, cst = UINT32_MAX;
        for (uint32_t id = 0; id < a.sounds.size(); id++) {
            const SoundInfo& s = a.sounds[id];
            if (s.type != SOUND_TYPE_WAVE || s.fileId >= a.files.size() || a.files[s.fileId].pos.empty()) continue;
            if (a.files[s.fileId].pos[0].groupId != gi) continue;
            const uint8_t *rwsd, *wave;
            size_t rs, ws;
            WsdSoundInfo wi;
            WsdNoteInfo ni;
            WaveDesc w;
            std::string err;
            if (!d.SoundData(id, &rwsd, &rs, &wave, &ws) || !ReadWaveSound(rwsd, rs, wave, ws, s.subNo, &wi, &ni, &w, &err))
                continue;
            if (cs == UINT32_MAX && !w.loop && w.channels == 1 && w.loopEnd > w.sampleRate / 4 &&
                w.loopEnd < w.sampleRate * 3 && w.sampleRate != kOutRate)
                cs = id;
            if (cl == UINT32_MAX && w.loop && w.loopEnd > 4000) cl = id;
            if (cst == UINT32_MAX && w.channels == 2 && !w.loop && w.loopEnd > 4000) cst = id;
        }
        if (cs != UINT32_MAX && (sid == UINT32_MAX || (sidLoop == UINT32_MAX && cl != UINT32_MAX))) {
            grp = gi;
            sid = cs;
            sidLoop = cl;
            sidStereo = cst;
        }
        if (sid != UINT32_MAX && sidLoop != UINT32_MAX && sidStereo != UINT32_MAX) break;
    }
    if (sid == UINT32_MAX) { printf("no suitable sound found\n"); return 1; }
    printf("group %u (%s), sound %u '%s', looping %d, stereo %d\n", grp, a.String(a.groups[grp].nameId) ? a.String(a.groups[grp].nameId) : "?",
           sid, d.Name(sid), int(sidLoop), int(sidStereo));

    printf("start before LoadGroup:\n");
    SwvSndStartInfo si{};
    si.enableFlag = 4;
    si.playerPriority = 64;
    int r = detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
        g.startable(), &g.handles[0], sid, &si);
    Check(r == 4 && g.handles[0] == 0, "StartSound without data -> START_ERR_NOT_DATA_LOADED (%d)", r);

    printf("load:\n");
    Check(IsLoadedGroup__Q34nw4r3snd18SoundArchivePlayerCFUl(g.player(), grp) == 0, "IsLoadedGroup before = 0");
    Check(LoadGroup__Q34nw4r3snd18SoundArchivePlayerFUlPQ34nw4r3snd22SoundMemoryAllocatableUl(g.player(), grp, g.heap(), 0) == 1,
          "LoadGroup(%u)", grp);
    Check(IsLoadedGroup__Q34nw4r3snd18SoundArchivePlayerCFUl(g.player(), grp) == 1, "IsLoadedGroup after = 1");

    // reference: our decode of the sound, resampled by FFmpeg (soxr) to 48 kHz
    const uint8_t *rwsd, *wave;
    size_t rs, ws;
    WsdSoundInfo wi;
    WsdNoteInfo ni;
    WaveDesc w;
    std::string err;
    d.SoundData(sid, &rwsd, &rs, &wave, &ws);
    ReadWaveSound(rwsd, rs, wave, ws, a.sounds[sid].subNo, &wi, &ni, &w, &err);
    std::vector<int16_t> dec = DecodeAll(w);
    std::string refIn = std::string(outdir) + "/api_ref_in.wav";
    WriteWav(refIn, dec.data(), w.loopEnd, 1, int(w.sampleRate));
    std::vector<int16_t> ref48;
    {
        std::string cmd = "ffmpeg -v error -nostdin -i '" + refIn + "' -af aresample=48000:resampler=soxr -f s16le -";
        FILE* p = popen(cmd.c_str(), "r");
        int16_t b[4096];
        size_t n;
        while (p && (n = fread(b, 2, 4096, p)) > 0) ref48.insert(ref48.end(), b, b + n);
        if (p) pclose(p);
    }

    printf("play one sound to its end (%u samples at %u Hz, pitch %.3f, pan %u, vol %u, curve %u):\n", w.loopEnd, w.sampleRate,
           wi.pitch, wi.pan, a.sounds[sid].volume, a.sounds[sid].panCurve);
    g_axCalls = 0;
    r = detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
        g.startable(), &g.handles[0], sid, &si);
    Check(r == 0 && g.handles[0] != 0, "StartSound -> 0, handle set");
    Check(IsPause__Q44nw4r3snd6detail10BasicSoundCFv(reinterpret_cast<void*>(uintptr_t(g.handles[0]))) == 0, "IsPause = 0");
    std::vector<int16_t> cap;
    double secs = double(w.loopEnd) / (w.sampleRate * wi.pitch);
    int frames = int(secs * 60) + 30;
    int endFrame = -1;
    for (int f = 0; f < frames; f++) {
        RunFrames(g, 1, &cap);
        if (endFrame < 0 && g.handles[0] == 0) endFrame = f;
    }
    Check(endFrame >= 0, "handle cleared when the sound ended (frame %d, expected ~%.0f)", endFrame, secs * 60);
    Check(g_axCalls >= frames, "AX callback delivered %d times over %d mix calls (coalesced: at most one pending post)", g_axCalls, frames);
    // compare: the output is the mono wave panned to both channels; fit the gain on the left channel
    auto fitGain = [&](const std::vector<int16_t>& out, double* snrOut) {
        std::vector<float> L;
        for (size_t i = 0; i < out.size(); i += 2) L.push_back(out[i]);
        size_t best = 0;
        double bestc = -1;
        size_t n = std::min<size_t>(ref48.size(), 48000);
        for (size_t off = 0; off < 3000 && off + n < L.size(); off++) {
            double c = 0;
            for (size_t i = 0; i < n; i += 4) c += L[off + i] * ref48[i];
            if (c > bestc) { bestc = c; best = off; }
        }
        double num = 0, den = 0;
        size_t m = std::min(ref48.size(), L.size() - best);
        for (size_t i = 0; i < m; i++) { num += L[best + i] * double(ref48[i]); den += double(ref48[i]) * ref48[i]; }
        double gain = den > 0 ? num / den : 0;
        double err2 = 0, sig = 0;
        for (size_t i = 0; i < m; i++) {
            double e = L[best + i] - gain * ref48[i];
            err2 += e * e;
            sig += gain * ref48[i] * gain * ref48[i];
        }
        *snrOut = err2 > 0 ? 10 * log10(sig / err2) : 99;
        return gain;
    };
    float pan = wi.pan <= 1 ? (wi.pan - 63.0f) / 63.0f : (wi.pan - 64.0f) / 63.0f;
    const double expect = a.sounds[sid].volume / 127.0 * sqrt(1.0 - (pan + 1.0) / 2.0) * std::min(1.0f, wi.mainSend / 127.0f);
    {
        double snr;
        double gain = fitGain(cap, &snr);
        printf("  output vs FFmpeg/soxr 48 kHz reference: fitted gain %.4f (expected %.4f), SNR %.1f dB\n", gain, expect, snr);
        Check(fabs(gain - expect) < 0.01 * expect && snr > 20, "level within 1%%, SNR > 20 dB against soxr (filter shapes differ)");
        WriteWav(std::string(outdir) + "/api_single.wav", cap.data(), cap.size() / 2, 2, kOutRate);
    }
    {
        uint32_t h = 0;
        detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
            g.startable(), &h, sid, &si);
        SetVolume__Q44nw4r3snd6detail10BasicSoundFfi(reinterpret_cast<void*>(uintptr_t(h)), 0, 0.5f);
        cap.clear();
        RunFrames(g, frames, &cap);
        double snr;
        double gain = fitGain(cap, &snr);
        Check(fabs(gain - 0.5 * expect) < 0.01 * expect && h == 0, "SetVolume(0.5, 0): fitted gain %.4f (expected %.4f)", gain,
              0.5 * expect);
    }

    // a 48 kHz wave goes through the interpolator unchanged: left = channel 0 x gain (dual pan, stereo)
    {
        uint32_t id48 = UINT32_MAX, g48 = 0;
        for (uint32_t id = 0; id < a.sounds.size() && id48 == UINT32_MAX; id++) {
            const SoundInfo& s = a.sounds[id];
            if (s.fileId >= a.files.size() || a.files[s.fileId].pos.empty()) continue;
            const uint8_t *r2, *w2;
            size_t rs2, ws2;
            WsdSoundInfo wi2;
            WsdNoteInfo ni2;
            WaveDesc wv;
            uint32_t gg;
            if (!d.SoundData(id, &r2, &rs2, &w2, &ws2, &gg) || !ReadWaveSound(r2, rs2, w2, ws2, s.subNo, &wi2, &ni2, &wv, &err))
                continue;
            if (wv.sampleRate == 48000 && !wv.loop && wv.loopEnd > 4800 && wv.loopEnd < 480000 &&
                uint64_t(a.groups[gg].size) + a.groups[gg].waveDataSize < (6u << 20)) {
                id48 = id;
                g48 = gg;
                w = wv;
            }
        }
        if (id48 != UINT32_MAX &&
            LoadGroup__Q34nw4r3snd18SoundArchivePlayerFUlPQ34nw4r3snd22SoundMemoryAllocatableUl(g.player(), g48, g.heap(), 0)) {
            std::vector<int16_t> d48 = DecodeAll(w);
            r = detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
                g.startable(), &g.handles[2], id48, &si);
            cap.clear();
            RunFrames(g, int(w.loopEnd / 800) + 3, &cap);
            float vol = a.sounds[id48].volume / 127.0f;
            int maxErr = 0;
            size_t cnt = 0;
            for (size_t i = 2 * kAxFrameSamples; i < w.loopEnd && 2 * i < cap.size(); i++, cnt++) {  // after the start ramp
                float x = float(d48[i * w.channels]) / 32768.0f * vol * (w.channels == 2 ? 1.0f : 0.70710677f);
                int e = std::abs(int(cap[2 * i]) - int(lrintf(x * 32768.0f)));
                maxErr = std::max(maxErr, e);
            }
            Check(r == 0 && cnt > 0 && maxErr <= 1, "48 kHz sound %u (%d ch): output = decode x %.3f within %d LSB over %zu samples",
                  id48, w.channels, vol, maxErr, cnt);
            Check(g.handles[2] == 0, "and it ended");
        }
    }

    printf("pause / resume:\n");
    uint32_t pick = sidLoop != UINT32_MAX ? sidLoop : sid;
    r = detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
        g.startable(), &g.handles[1], pick, &si);
    void* snd = reinterpret_cast<void*>(uintptr_t(g.handles[1]));
    // the game's "start paused" pattern: StartSound then Pause(1, 0) before the next Update
    Pause__Q44nw4r3snd6detail10BasicSoundFbi(snd, 1, 0);
    Check(IsPause__Q44nw4r3snd6detail10BasicSoundCFv(snd) == 1, "IsPause after Pause(1,0)");
    cap.clear();
    RunFrames(g, 20, &cap);
    Check(Rms(cap, 1600 * 2) < 1.0, "paused sound is silent (rms %.2f)", Rms(cap, 1600 * 2));
    Check(g.handles[1] != 0, "paused sound keeps its handle");
    Pause__Q44nw4r3snd6detail10BasicSoundFbi(snd, 0, 0);
    cap.clear();
    RunFrames(g, 10, &cap);
    Check(Rms(cap) > 50.0, "resumed sound is audible (rms %.1f)", Rms(cap));
    Check(IsPause__Q44nw4r3snd6detail10BasicSoundCFv(snd) == 0, "IsPause = 0 after resume");

    printf("stop with fade:\n");
    if (g.handles[1]) {
        Stop__Q44nw4r3snd6detail10BasicSoundFi(snd, 30);
        int f = 0;
        while (g.handles[1] && f < 200) { RunFrames(g, 1); f++; }
        Check(g.handles[1] == 0 && f >= 28 && f <= 33, "Stop(30) fades out and clears the handle after %d frames", f);
    }

    printf("player limit (playable %u):\n", a.players[0].playableSoundCount);
    int lim = int(a.players[0].playableSoundCount);
    std::vector<uint32_t> hs(size_t(lim) + 2, 0);
    for (int i = 0; i < lim + 2; i++) {
        si.playerPriority = 64;
        detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
            g.startable(), &hs[size_t(i)], pick, &si);
    }
    RunFrames(g, 1);
    int alive = 0;
    for (auto h : hs) alive += h != 0;
    Check(alive == lim && hs[0] == 0 && hs[1] == 0 && hs[size_t(lim) + 1] != 0,
          "%d of %d alive, the two oldest were evicted", alive, lim + 2);
    // a lower-priority sound cannot evict
    uint32_t low = 0;
    si.playerPriority = 10;
    r = detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
        g.startable(), &low, pick, &si);
    Check(r == 1 && low == 0, "lower priority start -> START_ERR_LOW_PRIORITY (%d)", r);
    si.playerPriority = 64;
    for (auto& h : hs) DetachSound__Q34nw4r3snd11SoundHandleFv(&h);
    Check(swv_snd_active_sounds() == lim, "DetachSound leaves the sounds playing (%d)", swv_snd_active_sounds());

    printf("master volume (AxManager fields the game reads):\n");
    SetMasterVolume__Q44nw4r3snd6detail9AxManagerFfi(ax, 300, 0.0f);
    Check(ax->mMasterVolume.mTarget == 0.0f && ax->mMasterVolume.mFrame == 100 && ax->mMasterVolume.mCounter == 0,
          "SetMasterVolume(300 ms, 0): target 0, 100 AX frames");
    RunFrames(g, 20);  // 333 ms
    Check(ax->mMasterVolume.mCounter >= ax->mMasterVolume.mFrame, "fade done after 20 game frames (counter %d)",
          ax->mMasterVolume.mCounter);
    cap.clear();
    RunFrames(g, 3, &cap);
    Check(Rms(cap) < 1.0, "master volume 0 silences the voices (rms %.2f)", Rms(cap));
    SetMasterVolume__Q44nw4r3snd6detail9AxManagerFfi(ax, 0, 1.0f);
    AXSetAuxAReturnVolume(0x1234);
    Check(AXGetAuxAReturnVolume() == 0x1234, "aux return volume store");
    SetOutputMode__Q44nw4r3snd6detail9AxManagerFQ34nw4r3snd10OutputMode(ax, 3);
    Check(GetOutputMode__Q44nw4r3snd6detail9AxManagerFv(ax) == 3, "SetOutputMode(mono)");
    SetOutputMode__Q44nw4r3snd6detail9AxManagerFQ34nw4r3snd10OutputMode(ax, 0);

    if (sidStereo != UINT32_MAX) {
        printf("stereo wave:\n");
        uint32_t h = 0;
        r = detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
            g.startable(), &h, sidStereo, &si);
        Check(r == 0, "StartSound(stereo %u)", sidStereo);
        RunFrames(g, 30);
        Stop__Q44nw4r3snd6detail10BasicSoundFi(reinterpret_cast<void*>(uintptr_t(h)), 0);
        RunFrames(g, 1);
        Check(h == 0, "Stop(0) clears the handle at once");
    }

    printf("heap state:\n");
    Check(swv_snd_active_sounds() > 0, "sounds playing before LoadState (%d)", swv_snd_active_sounds());
    LoadState__Q34nw4r3snd9SoundHeapFi(g.heap(), level0);
    Check(IsLoadedGroup__Q34nw4r3snd18SoundArchivePlayerCFUl(g.player(), grp) == 0, "LoadState(%d) unloads the group", level0);
    RunFrames(g, 2);
    Check(swv_snd_active_sounds() == 0 && swv_snd_active_voices() == 0, "sounds on freed data stopped (%d sounds, %d voices)",
          swv_snd_active_sounds(), swv_snd_active_voices());

    printf("teardown (GnkMsManager_dtor order):\n");
    __dt__Q34nw4r3snd9SoundHeapFv(g.heap(), -1);
    __dt__Q34nw4r3snd18SoundArchivePlayerFv(g.player(), -1);
    __dt__Q34nw4r3snd15DvdSoundArchiveFv(g.arc(), -1);
    PrepareReset__Q44nw4r3snd6detail9AxManagerFv(ax);
    WaitForResetReady__Q34nw4r3snd11SoundSystemFv();
    AIRegisterDMACallback(nullptr);
    AXQuit();
    Check(true, "done");
    WriteWav(std::string(outdir) + "/api_all.wav", g_out.data(), g_out.size() / 2, 2, kOutRate);
    printf("api: %d failure(s); output in %s/api_*.wav\n", g_fail, outdir);
    return g_fail ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------------
// play through SDL3

static int CmdPlay(const char* root, int argc, char** argv) {
    Disc d;
    if (!OpenDisc(d, root)) return 1;
    Game g;
    __ct__Q34nw4r3snd15DvdSoundArchiveFv(g.arc());
    __ct__Q34nw4r3snd18SoundArchivePlayerFv(g.player());
    __ct__Q34nw4r3snd9SoundHeapFv(g.heap());
    AXInit();
    InitSoundSystem__Q34nw4r3snd11SoundSystemFll(3, 4);
    Open__Q34nw4r3snd15DvdSoundArchiveFPCc(g.arc(), kArchivePath);
    g.info.resize(d.arc.infoSize);
    LoadHeader__Q34nw4r3snd15DvdSoundArchiveFPvUl(g.arc(), g.info.data(), d.arc.infoSize);
    g.mem.resize(64);
    g.strm.resize(32);
    Setup__Q34nw4r3snd18SoundArchivePlayerFPCQ34nw4r3snd12SoundArchivePvUlPvUl(g.player(), g.arc(), g.mem.data(), 64,
                                                                             g.strm.data(), 32);
    g.heapMem.resize(14 << 20);
    Create__Q34nw4r3snd9SoundHeapFPvUl(g.heap(), g.heapMem.data(), uint32_t(g.heapMem.size()));
    if (swv_audio_init() != 0) {
        printf("play: swv_audio_init failed\n");
        return 1;
    }
    swv_audio_set_cri_enabled(1);  // the real output path: nw4r + swv_cri_audio_pull
    double total = 0;
    for (int i = 0; i < argc; i++) {
        uint32_t id = uint32_t(atoi(argv[i]));
        if (id >= d.arc.sounds.size()) continue;
        const SoundInfo& s = d.arc.sounds[id];
        if (s.fileId >= d.arc.files.size() || d.arc.files[s.fileId].pos.empty()) continue;
        uint32_t grp = d.arc.files[s.fileId].pos[0].groupId;
        LoadState__Q34nw4r3snd9SoundHeapFi(g.heap(), 0);
        if (!LoadGroup__Q34nw4r3snd18SoundArchivePlayerFUlPQ34nw4r3snd22SoundMemoryAllocatableUl(g.player(), grp, g.heap(), 0)) {
            printf("  %u: LoadGroup(%u) failed\n", id, grp);
            continue;
        }
        uint32_t h = 0;
        int r = detail_StartSound__Q34nw4r3snd14SoundStartableFPQ34nw4r3snd11SoundHandleUlPCQ44nw4r3snd14SoundStartable9StartInfo(
            g.startable(), &h, id, nullptr);
        printf("  playing %u '%s' (group %u): result %d\n", id, d.Name(id), grp, r);
        uint64_t f0 = swv_audio_frames_delivered();
        auto t0 = std::chrono::steady_clock::now();
        int frames = 0;
        do {
            Update__Q34nw4r3snd18SoundArchivePlayerFv(g.player());
            std::this_thread::sleep_for(std::chrono::microseconds(16667));
            frames++;
        } while (h != 0 && frames < 60 * 4);
        if (h) Stop__Q44nw4r3snd6detail10BasicSoundFi(reinterpret_cast<void*>(uintptr_t(h)), 10);
        for (int k = 0; k < 15; k++) {
            Update__Q34nw4r3snd18SoundArchivePlayerFv(g.player());
            std::this_thread::sleep_for(std::chrono::microseconds(16667));
        }
        double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        total += dt;
        printf("    %.2f s wall, %llu frames delivered to SDL (%.0f Hz effective)\n", dt,
               (unsigned long long)(swv_audio_frames_delivered() - f0), (swv_audio_frames_delivered() - f0) / dt);
    }
    printf("play: %llu SDL callbacks, %llu frames in %.2f s\n", (unsigned long long)swv_audio_callback_count(),
           (unsigned long long)swv_audio_frames_delivered(), total);
    bool ok = swv_audio_callback_count() > 0 && swv_audio_frames_delivered() > uint64_t(total * 40000);
    swv_audio_shutdown();
    __dt__Q34nw4r3snd9SoundHeapFv(g.heap(), -1);
    __dt__Q34nw4r3snd18SoundArchivePlayerFv(g.player(), -1);
    __dt__Q34nw4r3snd15DvdSoundArchiveFv(g.arc(), -1);
    printf("play: %s\n", ok ? "ok" : "FAIL (device did not consume audio in real time)");
    return ok ? 0 : 1;
}

// The 512 bytes at 0x803D5410 of the dol (its section table maps the address to a file offset).
static bool LoadAttackTable() {
    const char* path = getenv("SWV_MAIN_DOL");
    if (!path || !*path) {
        fprintf(stderr, "snd_test: set SWV_MAIN_DOL to a main.dol of the game (the envelope attack table is read from it)\n");
        return false;
    }
    FILE* f = fopen(path, "rb");
    std::vector<unsigned char> d;
    if (f) {
        unsigned char buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n);
        fclose(f);
    }
    auto be32 = [&](size_t o) {
        return o + 4 <= d.size() ? uint32_t(d[o]) << 24 | uint32_t(d[o + 1]) << 16 | uint32_t(d[o + 2]) << 8 | d[o + 3] : 0u;
    };
    const uint32_t addr = 0x803D5410, size = 0x200;
    for (int i = 0; d.size() >= 0x100 && i < 18; i++) {
        const uint32_t off = be32(i * 4), a = be32(0x48 + i * 4), sz = be32(0x90 + i * 4);
        if (sz && addr >= a && addr + size <= a + sz && size_t(off) + (addr - a) + size <= d.size()) {
            if (swv_snd_set_attack_table(&d[off + (addr - a)]) == 0) return true;
            break;
        }
    }
    fprintf(stderr, "snd_test: %s: no envelope attack table at 0x%08X (not the game's main.dol?)\n", path, addr);
    return false;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: snd_test info|list|decode|api|play ROOT ...\n");
        return 2;
    }
    std::string cmd = argv[1];
    const char* root = argv[2];
    if (cmd == "info") return CmdInfo(root);
    if (cmd == "list") return CmdList(root, argc > 3 ? atoi(argv[3]) : 0, argc > 4 ? atoi(argv[4]) : 50);
    if (cmd == "decode" && argc > 4) return CmdDecode(root, argv[3], argv[4]);
    if ((cmd == "api" || cmd == "play") && !LoadAttackTable()) return 2;
    if (cmd == "api" && argc > 3) return CmdApi(root, argv[3]);
    if (cmd == "play") {
        swv_set_data_root(root);
        return CmdPlay(root, argc - 3, argv + 3);
    }
    fprintf(stderr, "bad command\n");
    return 2;
}

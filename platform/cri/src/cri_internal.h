// Internal declarations shared by the swv_cri implementation files.
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "swv/cri.h"
#include "swv/cri_codec.h"

namespace swvcri {

// ---- logging / errors --------------------------------------------------------------------------
void log(const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
// Reports an error the way the CRI library does: through the ADXM_SetCbErr callback (if any) and the log.
void report_error(const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

// ---- host files -------------------------------------------------------------------------------
// Maps a game path ("DISK1/SOUND/BGM/BGM001.adx", optionally "dev:" prefixed, '\\' separators) to a host
// path below the configured root. Falls back to a case-insensitive search. Returns false if not found.
bool resolve_path(const char* cri_path, std::string& host_path);

class File {
public:
    File() = default;
    ~File() { close(); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    bool open(const std::string& host_path);
    void close();
    bool is_open() const { return fp_ != nullptr; }
    int64_t size() const { return size_; }
    // Reads up to n bytes at absolute offset off. Thread-safe per File (internal mutex).
    size_t read_at(int64_t off, void* buf, size_t n);

private:
    FILE* fp_ = nullptr;
    int64_t size_ = 0;
    int64_t pos_ = -1;
    std::mutex m_;
    bool repaired_ = false;        // chunk_repair.cpp: the file is served from mem_
    std::vector<uint8_t> mem_;
};

// chunk_repair.cpp: chunk files whose chunk alignment a data mod has broken (the undub's renamed text tables)
bool chunk_repair_candidate(const uint8_t* head, size_t headLen, uint64_t fileSize);
bool chunk_repair(const uint8_t* data, size_t n, std::vector<uint8_t>& out, unsigned* pads);

// A byte range of a host file (a whole file, or one AFS entry). Shared so that ADXF/ADXT/mwPly handles
// can reference the same opened AFS archive.
struct FileRange {
    std::shared_ptr<File> file;
    int64_t offset = 0;
    int64_t length = 0;
    size_t read(int64_t off, void* buf, size_t n) {
        if (off < 0 || off >= length) return 0;
        if ((int64_t)n > length - off) n = (size_t)(length - off);
        return file->read_at(offset + off, buf, n);
    }
};

// Opens a game path as a FileRange covering the whole file.
bool open_range_fname(const char* cri_path, FileRange& out);
// Opens file flid of AFS partition ptid (loaded by ADXF_LoadPartition*).
bool open_range_afs(int ptid, int flid, FileRange& out);

// ---- server -----------------------------------------------------------------------------------
// Anything that needs background work (file reads, decoding) registers itself. serve() is called from
// the server thread (or swv_cri_server_exec) with the server lock held, never with the registry lock.
class Servable {
public:
    virtual ~Servable() = default;
    virtual void serve() = 0;
};
void server_add(const std::shared_ptr<Servable>& s);
void server_remove(Servable* s);
void server_wake();
// The CRI "server lock" (SVM_Lock / ADXM_Lock): while the game holds it, no server pass runs.
std::recursive_mutex& svm_lock();
// Starts the server thread if swv_cri_set_threaded(1) (the default) and it is not running.
void server_ensure_started();
bool server_threaded();  // swv_cri_set_threaded setting

// Wall clock in seconds (monotonic).
double now_seconds();

// ---- mixer ------------------------------------------------------------------------------------
// One playing sound. The producer (server thread) appends PCM, the consumer (swv_cri_audio_pull) mixes.
class Voice {
public:
    Voice(int channels, int rate, int capacity_frames);
    int channels() const { return nch_; }
    int rate() const { return rate_; }

    // producer side
    int free_frames();                                   // frames that fit
    int queued_frames();                                 // frames waiting
    void push(const int16_t* pcm, int frames);           // interleaved, channels() wide
    void set_eos(bool e);                                // no more data will be pushed (until clear())
    void clear();                                        // drop queued data, reset counters

    // control (any thread)
    void set_volume_db10(int v);                         // CRI units: 0 = 0 dB, -960 = -96 dB
    void set_pan(int ch, int pan);                       // -15..15, -128 = auto
    void set_paused(bool p);
    void set_active(bool a);                             // inactive voices are not mixed nor drained
    void set_category(int c);                            // SWV_CRI_CAT_*: which host volume applies
    int category();

    // status
    bool drained();                                      // eos and everything consumed
    int64_t consumed_frames();                           // source frames played so far
    bool paused();

    // consumer side (called by the mixer with the mixer lock held)
    // catgain: per-output-frame gain of this voice's category (the host volume, ramped), or nullptr for 1.0
    void mix_into(float* out, int frames, int out_rate, const float* catgain);

private:
    void update_gains_locked();
    std::mutex m_;
    int nch_, rate_;
    std::vector<int16_t> ring_;
    int cap_ = 0, rd_ = 0, count_ = 0;
    bool eos_ = false, paused_ = false, active_ = false;
    int vol_ = 0;
    int pan_[2] = {-128, -128};
    float gain_[2][2] = {{1, 0}, {0, 1}};                // [src ch][L/R]
    double frac_ = 0.0;                                  // resampler position between ring frames
    int16_t prev_[2] = {0, 0};                           // last frame consumed (interpolation)
    int16_t pprev_[2] = {0, 0};                          // the one before
    int64_t consumed_ = 0;
    int category_ = 0;
};
void mixer_add(const std::shared_ptr<Voice>& v);
void mixer_remove(Voice* v);
// true if swv_cri_audio_pull was called recently (an audio backend is consuming)
bool mixer_is_live();
void mixer_idle_drain();

}  // namespace swvcri

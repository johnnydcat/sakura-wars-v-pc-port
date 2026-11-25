// SFD (Sofdec) = MPEG-1 program stream: video in 0xE0+ch (MPEG-1 video), ADX audio in 0xC0+ch,
// a Sofdec header in private stream 2 (0xBF), padding (0xBE).
#pragma once

#include <functional>

#include "adx.h"
#include "cri_internal.h"

#include "pl_mpeg.h"

namespace swvcri {

class PsDemux {
public:
    using ReadFn = std::function<size_t(int64_t off, void* buf, size_t n)>;
    void open(ReadFn read, int64_t size);
    // Next PES packet of any stream. pts in 90 kHz units or -1. data stays valid until the next call.
    bool next(uint8_t& sid, const uint8_t*& data, size_t& len, int64_t& pts);
    bool eof() const { return eof_; }
    int64_t position() const { return base_ + (int64_t)pos_; }

private:
    bool ensure(size_t n);  // at least n bytes from pos_ in buf_
    ReadFn read_;
    int64_t size_ = 0, base_ = 0;  // base_ = file offset of buf_[0]
    std::vector<uint8_t> buf_;
    size_t pos_ = 0;
    bool eof_ = false;
};

class SfdStream {
public:
    SfdStream();
    ~SfdStream();
    SfdStream(const SfdStream&) = delete;
    SfdStream& operator=(const SfdStream&) = delete;

    bool open(PsDemux::ReadFn read, int64_t size, bool video, bool audio, int vch, int ach);
    void close();

    // Next picture (display order) or nullptr at the end.
    plm_frame_t* decode_video();
    int frames_decoded() const { return nframes_; }
    double fps() const;
    int width() const;
    int height() const;
    bool video_ended() const { return video_ended_; }

    // Decodes audio, demuxing more as needed. Returns frames (0 = starved for good, i.e. ended).
    int decode_audio(int16_t* out, int frames);
    bool audio_has_header() const { return adec_.has_header(); }
    const swv_adx_info& audio_info() const { return adec_.info(); }
    bool audio_ended() const { return adec_.finished() || (dmx_.eof() && adec_.buffered() < 36); }
    // Demuxes until the audio header is known (or `limit` packets / EOF). Returns has_header.
    bool prime_audio(int limit = 64);
    bool has_video_stream() const { return saw_video_; }
    bool has_audio_stream() const { return saw_audio_; }

private:
    static void load_cb(plm_buffer_t* b, void* user);
    bool pump();  // demux one packet; false at EOF
    PsDemux dmx_;
    plm_buffer_t* vbuf_ = nullptr;
    plm_video_t* vdec_ = nullptr;
    AdxStreamDecoder adec_;
    bool want_v_ = false, want_a_ = false;
    int vch_ = 0, ach_ = 0;
    int nframes_ = 0;
    bool video_ended_ = false, wrote_video_ = false;
    bool saw_video_ = false, saw_audio_ = false;
};

void yuv_from_plm(const plm_frame_t* f, int index, double fps, swv_yuv_frame* out);

}  // namespace swvcri

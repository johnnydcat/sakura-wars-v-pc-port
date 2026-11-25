// ADX decoding (CRI 4-bit ADPCM). Own implementation.
#pragma once

#include <functional>

#include "cri_internal.h"

namespace swvcri {

// Decodes one channel block (2-byte big-endian scale + 32 nibbles for the standard 18-byte block).
// hist: [0] = previous sample, [1] = the one before. Writes samples to out[i * stride].
// Returns false for an end-of-stream marker block (scale & 0x8000).
bool adx_decode_block(const uint8_t* blk, int block_size, const int coef[2], int32_t hist[2], int16_t* out,
                      int stride);

// Random-access decoder over a byte source (file range or memory). Handles looping.
class AdxDecoder {
public:
    using ReadFn = std::function<size_t(int64_t off, void* buf, size_t n)>;

    // Reads and parses the header. loop_mode: SWV_ADX_LOOP_*.
    bool open(ReadFn read, int64_t size, int loop_mode);
    const swv_adx_info& info() const { return info_; }
    void set_loop_mode(int m) { loop_mode_ = m; }
    // Interleaved PCM, returns frames (0 = end of data).
    int read(int16_t* out, int frames);
    uint64_t decoded() const { return decoded_; }
    bool at_end() const { return ended_; }

private:
    bool fill_block();  // decodes the next block (all channels) into blk_pcm_
    ReadFn read_;
    int64_t size_ = 0;
    swv_adx_info info_{};
    int loop_mode_ = SWV_ADX_LOOP_HEADER;
    uint32_t next_block_ = 0;     // index of the next block to decode
    uint32_t sample_ = 0;         // sample index of blk_pcm_[blk_pos_]
    int blk_pos_ = 0, blk_len_ = 0;
    int16_t blk_pcm_[2 * 64]{};
    int32_t hist_[2][2]{};
    uint64_t decoded_ = 0;
    bool ended_ = false;
    std::vector<uint8_t> blkbuf_;
};

// Push decoder for an ADX elementary stream arriving in pieces (Sofdec audio packets).
// A new header (0x80 0x00 at a block boundary after the end marker) restarts the decoder.
class AdxStreamDecoder {
public:
    void reset();
    void push(const uint8_t* data, size_t n);
    // Decodes up to `frames`; returns frames produced (0 if starved or finished).
    int decode(int16_t* out, int frames);
    bool has_header() const { return have_hdr_; }
    const swv_adx_info& info() const { return info_; }
    bool finished() const { return finished_; }  // end marker / total samples reached
    size_t buffered() const { return fifo_.size() - rd_; }

private:
    void compact();
    std::vector<uint8_t> fifo_;
    size_t rd_ = 0;
    bool have_hdr_ = false, finished_ = false;
    swv_adx_info info_{};
    int32_t hist_[2][2]{};
    uint32_t sample_ = 0;
    int16_t blk_pcm_[2 * 64]{};
    int blk_pos_ = 0, blk_len_ = 0;
};

}  // namespace swvcri

// ADX header parsing and ADPCM decoding.
//
// Format (all big-endian):
//   0x00 u16 0x8000            0x02 u16 header size - 4 (data starts at this + 4; "(c)CRI" sits just before)
//   0x04 u8 encoding (3)       0x05 u8 block size (18)   0x06 u8 bits (4)   0x07 u8 channels
//   0x08 u32 sample rate       0x0C u32 total samples    0x10 u16 high-pass cutoff (Hz)
//   0x12 u8 version (3 / 4)    0x13 u8 flags (8/9 = encrypted)
//   v3: loop info at 0x18 (flag, start sample, start byte, end sample, end byte)
//   v4: 0x14..0x23 history / padding, loop info at 0x24 (same five words)
// Each block: u16 scale, then 32 signed 4-bit deltas (high nibble first); channels' blocks interleave.
// sample = (delta * scale << 12 + c1 * s[-1] + c2 * s[-2]) >> 12, with c1/c2 derived from the cutoff.
#include "adx.h"

#include <math.h>
#include <string.h>

namespace swvcri {

static inline uint32_t be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static inline uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }

static void calc_coefs(int cutoff, int rate, int coef[2]) {
    // Same derivation as CRI's encoder (a second-order high-pass predictor); rounding as in FFmpeg.
    const double kSqrt2 = 1.41421356237309504880, kPi = 3.14159265358979323846;
    double a = kSqrt2 - cos(2.0 * kPi * cutoff / rate);
    double b = kSqrt2 - 1.0;
    double c = (a - sqrt((a + b) * (a - b))) / b;
    coef[0] = (int)lrintf((float)(c * 2.0 * 4096));
    coef[1] = (int)lrintf((float)(-(c * c) * 4096));
}

bool adx_decode_block(const uint8_t* blk, int block_size, const int coef[2], int32_t hist[2], int16_t* out,
                      int stride) {
    int scale = be16(blk);
    if (scale & 0x8000) return false;
    int32_t s1 = hist[0], s2 = hist[1];
    const int n = (block_size - 2) * 2;
    for (int i = 0; i < n; i++) {
        int byte = blk[2 + (i >> 1)];
        int d = (i & 1) ? (byte & 0xF) : (byte >> 4);
        d = (d ^ 8) - 8;  // sign-extend 4 bits
        int32_t s0 = (d * scale * 4096 + coef[0] * s1 + coef[1] * s2) >> 12;
        if (s0 > 32767) s0 = 32767;
        if (s0 < -32768) s0 = -32768;
        s2 = s1;
        s1 = s0;
        out[i * stride] = (int16_t)s0;
    }
    hist[0] = s1;
    hist[1] = s2;
    return true;
}

}  // namespace swvcri

using namespace swvcri;

extern "C" int swv_adx_parse_header(const uint8_t* b, size_t len, swv_adx_info* info) {
    if (len < 0x14) return -1;
    if (b[0] != 0x80 || b[1] != 0x00) return 0;
    swv_adx_info h{};
    h.data_offset = be16(b + 2) + 4;
    h.encoding = b[4];
    h.block_size = b[5];
    h.bits = b[6];
    h.channels = b[7];
    h.sample_rate = (int)be32(b + 8);
    h.total_samples = be32(b + 12);
    h.highpass = be16(b + 16);
    h.version = b[18];
    h.flags = b[19];
    if (h.encoding != 3 || h.bits != 4 || h.block_size < 3 || h.channels < 1 || h.channels > 2 ||
        h.sample_rate <= 0 || h.data_offset < 0x14)
        return 0;
    if (h.flags == 8 || h.flags == 9) return 0;  // encrypted: not used on this disc
    if (len < (size_t)h.data_offset) return -1;
    if (memcmp(b + h.data_offset - 6, "(c)CRI", 6) != 0) return 0;

    size_t loop_at = 0;
    if (h.version == 3) loop_at = 0x18;
    else if (h.version == 4) loop_at = 0x24;
    if (loop_at && (size_t)h.data_offset - 6 >= loop_at + 0x14) {
        h.loop_enabled = be32(b + loop_at) != 0;
        h.loop_start = be32(b + loop_at + 4);
        h.loop_end = be32(b + loop_at + 12);
        if (h.loop_end > h.total_samples || h.loop_start >= h.loop_end) h.loop_enabled = 0;
    }
    calc_coefs(h.highpass, h.sample_rate, h.coef);
    *info = h;
    return 1;
}

namespace swvcri {

// ------------------------------------------------------------------------------- AdxDecoder
bool AdxDecoder::open(ReadFn read, int64_t size, int loop_mode) {
    read_ = std::move(read);
    size_ = size;
    loop_mode_ = loop_mode;
    uint8_t hdr[4096];
    size_t n = read_(0, hdr, sizeof hdr);
    if (swv_adx_parse_header(hdr, n, &info_) != 1) return false;
    blkbuf_.resize((size_t)info_.block_size * info_.channels);
    next_block_ = 0;
    sample_ = 0;
    blk_pos_ = blk_len_ = 0;
    memset(hist_, 0, sizeof hist_);
    decoded_ = 0;
    ended_ = false;
    return true;
}

bool AdxDecoder::fill_block() {
    const int nch = info_.channels, bs = info_.block_size;
    const int spb = (bs - 2) * 2;
    int64_t off = info_.data_offset + (int64_t)next_block_ * bs * nch;
    if (read_(off, blkbuf_.data(), blkbuf_.size()) != blkbuf_.size()) return false;
    for (int c = 0; c < nch; c++)
        if (!adx_decode_block(&blkbuf_[(size_t)c * bs], bs, info_.coef, hist_[c], blk_pcm_ + c, nch)) return false;
    sample_ = next_block_ * (uint32_t)spb;
    next_block_++;
    blk_pos_ = 0;
    blk_len_ = spb;
    return true;
}

int AdxDecoder::read(int16_t* out, int frames) {
    const int nch = info_.channels;
    const int spb = (info_.block_size - 2) * 2;
    int done = 0;
    int guard = 0;
    while (done < frames && !ended_) {
        bool hdr_loop = loop_mode_ != SWV_ADX_LOOP_NONE && info_.loop_enabled;
        bool file_loop = loop_mode_ == SWV_ADX_LOOP_FILE && !info_.loop_enabled;
        uint32_t end = hdr_loop ? info_.loop_end : info_.total_samples;
        uint32_t cur = sample_ + (uint32_t)blk_pos_;
        if (blk_len_ > 0 && cur >= end) {
            if (hdr_loop || file_loop) {
                if (++guard > 4) { ended_ = true; break; }  // degenerate loop
                uint32_t ls = hdr_loop ? info_.loop_start : 0;
                if (file_loop) memset(hist_, 0, sizeof hist_);
                next_block_ = ls / (uint32_t)spb;
                if (!fill_block()) { ended_ = true; break; }
                blk_pos_ = (int)(ls % (uint32_t)spb);
                continue;
            }
            ended_ = true;
            break;
        }
        if (blk_pos_ >= blk_len_) {
            if (!fill_block()) {
                // Ran out of data before total_samples: loop if asked to, else stop.
                if ((hdr_loop || file_loop) && blk_len_ > 0) { sample_ = end; blk_pos_ = 0; blk_len_ = 1; continue; }
                ended_ = true;
                break;
            }
            continue;
        }
        guard = 0;
        int n = frames - done;
        if (n > blk_len_ - blk_pos_) n = blk_len_ - blk_pos_;
        if ((uint32_t)n > end - cur) n = (int)(end - cur);
        memcpy(out + (size_t)done * nch, blk_pcm_ + (size_t)blk_pos_ * nch, (size_t)n * nch * sizeof(int16_t));
        blk_pos_ += n;
        done += n;
    }
    decoded_ += (uint64_t)done;
    return done;
}

// ------------------------------------------------------------------------- AdxStreamDecoder
void AdxStreamDecoder::reset() {
    fifo_.clear();
    rd_ = 0;
    have_hdr_ = finished_ = false;
    memset(hist_, 0, sizeof hist_);
    sample_ = 0;
    blk_pos_ = blk_len_ = 0;
}

void AdxStreamDecoder::compact() {
    if (rd_ > 65536 && rd_ * 2 > fifo_.size()) {
        fifo_.erase(fifo_.begin(), fifo_.begin() + (ptrdiff_t)rd_);
        rd_ = 0;
    }
}

void AdxStreamDecoder::push(const uint8_t* data, size_t n) {
    if (finished_) return;
    compact();
    fifo_.insert(fifo_.end(), data, data + n);
}

int AdxStreamDecoder::decode(int16_t* out, int frames) {
    if (!have_hdr_) {
        size_t avail = buffered();
        if (avail < 4) return 0;
        int r = swv_adx_parse_header(&fifo_[rd_], avail, &info_);
        if (r < 0) return 0;
        if (r == 0) { finished_ = true; return 0; }
        rd_ += (size_t)info_.data_offset;
        have_hdr_ = true;
    }
    const int nch = info_.channels, bs = info_.block_size, spb = (bs - 2) * 2;
    int done = 0;
    while (done < frames && !finished_) {
        if (blk_pos_ >= blk_len_) {
            if (sample_ >= info_.total_samples) { finished_ = true; break; }
            if (buffered() < (size_t)bs * nch) break;
            const uint8_t* p = &fifo_[rd_];
            bool ok = true;
            for (int c = 0; c < nch && ok; c++)
                ok = adx_decode_block(p + (size_t)c * bs, bs, info_.coef, hist_[c], blk_pcm_ + c, nch);
            if (!ok) { finished_ = true; break; }  // end marker
            rd_ += (size_t)bs * nch;
            blk_pos_ = 0;
            blk_len_ = spb;
            if (sample_ + (uint32_t)spb > info_.total_samples) blk_len_ = (int)(info_.total_samples - sample_);
            sample_ += (uint32_t)blk_len_;
            continue;
        }
        int n = frames - done;
        if (n > blk_len_ - blk_pos_) n = blk_len_ - blk_pos_;
        memcpy(out + (size_t)done * nch, blk_pcm_ + (size_t)blk_pos_ * nch, (size_t)n * nch * sizeof(int16_t));
        blk_pos_ += n;
        done += n;
    }
    return done;
}

}  // namespace swvcri

// ------------------------------------------------------------------------------- C API
struct swv_adx {
    AdxDecoder dec;
    FileRange range;
    const uint8_t* mem = nullptr;
    size_t mem_size = 0;
};

extern "C" swv_adx* swv_adx_open_file(const char* host_path, int loop_mode) {
    auto f = std::make_shared<File>();
    if (!f->open(host_path)) return nullptr;
    swv_adx* h = new swv_adx;
    h->range.file = f;
    h->range.length = f->size();
    FileRange* r = &h->range;
    if (!h->dec.open([r](int64_t off, void* buf, size_t n) { return r->read(off, buf, n); }, r->length, loop_mode)) {
        delete h;
        return nullptr;
    }
    return h;
}

extern "C" swv_adx* swv_adx_open_mem(const void* data, size_t size, int loop_mode) {
    swv_adx* h = new swv_adx;
    h->mem = (const uint8_t*)data;
    h->mem_size = size;
    swv_adx* hp = h;
    auto rd = [hp](int64_t off, void* buf, size_t n) -> size_t {
        if (off < 0 || (size_t)off >= hp->mem_size) return 0;
        if (n > hp->mem_size - (size_t)off) n = hp->mem_size - (size_t)off;
        memcpy(buf, hp->mem + off, n);
        return n;
    };
    if (!h->dec.open(rd, (int64_t)size, loop_mode)) {
        delete h;
        return nullptr;
    }
    return h;
}

extern "C" const swv_adx_info* swv_adx_get_info(const swv_adx* h) { return h ? &h->dec.info() : nullptr; }
extern "C" int swv_adx_read(swv_adx* h, int16_t* out, int frames) { return h ? h->dec.read(out, frames) : 0; }
extern "C" uint64_t swv_adx_tell(const swv_adx* h) { return h ? h->dec.decoded() : 0; }
extern "C" void swv_adx_close(swv_adx* h) { delete h; }

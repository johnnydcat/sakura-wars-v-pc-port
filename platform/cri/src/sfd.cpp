// SFD demuxer (MPEG-1/2 program stream), video via pl_mpeg, ADX audio via AdxStreamDecoder.
#include "sfd.h"

#include <string.h>

#include <algorithm>

namespace swvcri {

// ------------------------------------------------------------------------------------ PsDemux
void PsDemux::open(ReadFn read, int64_t size) {
    read_ = std::move(read);
    size_ = size;
    base_ = 0;
    buf_.clear();
    pos_ = 0;
    eof_ = false;
}

bool PsDemux::ensure(size_t n) {
    if (buf_.size() - pos_ >= n) return true;
    // drop consumed bytes, then read more
    if (pos_ > 0) {
        buf_.erase(buf_.begin(), buf_.begin() + (ptrdiff_t)pos_);
        base_ += (int64_t)pos_;
        pos_ = 0;
    }
    while (buf_.size() < n) {
        int64_t at = base_ + (int64_t)buf_.size();
        if (at >= size_) return false;
        size_t want = 64 * 1024;
        if (want < n - buf_.size()) want = n - buf_.size();
        size_t old = buf_.size();
        buf_.resize(old + want);
        size_t got = read_(at, buf_.data() + old, want);
        buf_.resize(old + got);
        if (got == 0) return false;
    }
    return true;
}

static int64_t read_pts(const uint8_t* p) {
    return ((int64_t)((p[0] >> 1) & 7) << 30) | ((int64_t)p[1] << 22) | ((int64_t)(p[2] >> 1) << 15) |
           ((int64_t)p[3] << 7) | (int64_t)(p[4] >> 1);
}

bool PsDemux::next(uint8_t& sid, const uint8_t*& data, size_t& len, int64_t& pts) {
    for (;;) {
        if (!ensure(4)) { eof_ = true; return false; }
        const uint8_t* b = &buf_[pos_];
        if (!(b[0] == 0 && b[1] == 0 && b[2] == 1)) {  // resync
            pos_++;
            continue;
        }
        uint8_t code = b[3];
        if (code == 0xBA) {  // pack header
            if (!ensure(14)) { eof_ = true; return false; }
            b = &buf_[pos_];
            if ((b[4] & 0xC0) == 0x40) pos_ += 14 + (b[13] & 7);  // MPEG-2
            else pos_ += 12;                                      // MPEG-1
            continue;
        }
        if (code == 0xB9) {  // program end (concatenated streams continue after it)
            pos_ += 4;
            continue;
        }
        if (code < 0xBB) {  // not a system/PES start code: keep scanning
            pos_ += 3;
            continue;
        }
        if (!ensure(6)) { eof_ = true; return false; }
        b = &buf_[pos_];
        size_t plen = ((size_t)b[4] << 8) | b[5];
        if (!ensure(6 + plen)) { eof_ = true; return false; }
        b = &buf_[pos_];
        pos_ += 6 + plen;
        if (code == 0xBB || code == 0xBE || code == 0xBF || code == 0xBC) continue;  // system hdr/padding/private2/map
        // PES header
        const uint8_t* p = b + 6;
        const uint8_t* e = p + plen;
        pts = -1;
        if (p < e && (p[0] & 0xC0) == 0x80) {  // MPEG-2 PES
            if (e - p < 3) continue;
            int flags = p[1], hl = p[2];
            if ((flags & 0x80) && hl >= 5) pts = read_pts(p + 3);
            p += 3 + hl;
        } else {
            while (p < e && *p == 0xFF) p++;
            if (p < e && (*p & 0xC0) == 0x40) p += 2;
            if (p < e && (*p & 0xF0) == 0x20) { if (e - p >= 5) pts = read_pts(p); p += 5; }
            else if (p < e && (*p & 0xF0) == 0x30) { if (e - p >= 10) pts = read_pts(p); p += 10; }
            else if (p < e && *p == 0x0F) p++;
        }
        if (p > e) continue;
        sid = code;
        data = p;
        len = (size_t)(e - p);
        return true;
    }
}

// ---------------------------------------------------------------------------------- SfdStream
SfdStream::SfdStream() = default;
SfdStream::~SfdStream() { close(); }

void SfdStream::close() {
    if (vdec_) plm_video_destroy(vdec_);  // destroys vbuf_ too (destroy_when_done)
    vdec_ = nullptr;
    vbuf_ = nullptr;
    adec_.reset();
}

bool SfdStream::open(PsDemux::ReadFn read, int64_t size, bool video, bool audio, int vch, int ach) {
    close();
    dmx_.open(std::move(read), size);
    want_v_ = video;
    want_a_ = audio;
    vch_ = vch;
    ach_ = ach;
    nframes_ = 0;
    video_ended_ = !video;
    saw_video_ = saw_audio_ = false;
    if (video) {
        vbuf_ = plm_buffer_create_with_capacity(256 * 1024);
        plm_buffer_set_load_callback(vbuf_, &SfdStream::load_cb, this);
        vdec_ = plm_video_create_with_buffer(vbuf_, 1);
    }
    return true;
}

bool SfdStream::pump() {
    uint8_t sid;
    const uint8_t* d;
    size_t n;
    int64_t pts;
    if (!dmx_.next(sid, d, n, pts)) {
        if (vbuf_) plm_buffer_signal_end(vbuf_);
        return false;
    }
    if (sid >= 0xE0 && sid <= 0xEF) {
        saw_video_ = true;
        if (want_v_ && vbuf_ && sid == 0xE0 + vch_) {
            plm_buffer_write(vbuf_, const_cast<uint8_t*>(d), n);
            wrote_video_ = true;
        }
    } else if (sid >= 0xC0 && sid <= 0xDF) {
        saw_audio_ = true;
        if (want_a_ && sid == 0xC0 + ach_) adec_.push(d, n);
    }
    return true;
}

void SfdStream::load_cb(plm_buffer_t* b, void* user) {
    (void)b;
    SfdStream* s = (SfdStream*)user;
    s->wrote_video_ = false;
    while (!s->wrote_video_)
        if (!s->pump()) break;
}

plm_frame_t* SfdStream::decode_video() {
    if (!vdec_ || video_ended_) return nullptr;
    plm_frame_t* f = plm_video_decode(vdec_);
    if (!f) {
        video_ended_ = true;
        return nullptr;
    }
    nframes_++;
    return f;
}

double SfdStream::fps() const {
    double r = vdec_ ? plm_video_get_framerate(vdec_) : 0.0;
    return r > 0 ? r : 29.97;
}
int SfdStream::width() const { return vdec_ ? plm_video_get_width(vdec_) : 0; }
int SfdStream::height() const { return vdec_ ? plm_video_get_height(vdec_) : 0; }

bool SfdStream::prime_audio(int limit) {
    for (int i = 0; i < limit && !adec_.has_header(); i++) {
        int16_t tmp[2];
        adec_.decode(tmp, 0);  // parses the header if buffered
        if (adec_.has_header()) break;
        if (!pump()) break;
    }
    int16_t tmp[2];
    adec_.decode(tmp, 0);
    return adec_.has_header();
}

int SfdStream::decode_audio(int16_t* out, int frames) {
    if (!want_a_) return 0;
    int done = 0;
    int nch = adec_.has_header() ? adec_.info().channels : 1;
    while (done < frames) {
        int n = adec_.decode(out + (size_t)done * nch, frames - done);
        if (adec_.has_header()) nch = adec_.info().channels;
        done += n;
        if (done >= frames || adec_.finished()) break;
        if (n == 0 && !pump()) break;
    }
    return done;
}

void yuv_from_plm(const plm_frame_t* f, int index, double fps, swv_yuv_frame* o) {
    o->width = (int)f->width;
    o->height = (int)f->height;
    o->y = f->y.data;
    o->cb = f->cb.data;
    o->cr = f->cr.data;
    o->y_stride = (int)f->y.width;
    o->c_stride = (int)f->cb.width;
    o->index = index;
    o->time = fps > 0 ? index / fps : 0;
}

}  // namespace swvcri

using namespace swvcri;

// ----------------------------------------------------------------------------- colour convert
static inline uint8_t clamp8(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

template <typename Put>
static void convert(const swv_yuv_frame* f, int dw, int dh, Put put) {
    const int w = f->width < dw ? f->width : dw;
    const int h = f->height < dh ? f->height : dh;
    for (int y = 0; y < h; y++) {
        const uint8_t* yr = f->y + (size_t)y * f->y_stride;
        const uint8_t* cbr = f->cb + (size_t)(y >> 1) * f->c_stride;
        const uint8_t* crr = f->cr + (size_t)(y >> 1) * f->c_stride;
        for (int x = 0; x < w; x++) {
            int Y = (yr[x] - 16) * 76309;  // 1.164 * 65536
            int cb = cbr[x >> 1] - 128, cr = crr[x >> 1] - 128;
            int r = (Y + 104597 * cr + 32768) >> 16;
            int g = (Y - 25675 * cb - 53279 * cr + 32768) >> 16;
            int b = (Y + 132201 * cb + 32768) >> 16;
            put(x, y, clamp8(r), clamp8(g), clamp8(b));
        }
    }
}

extern "C" void swv_yuv_to_rgba(const swv_yuv_frame* f, uint8_t* dst, int pitch, int dw, int dh) {
    for (int y = 0; y < dh; y++) memset(dst + (size_t)y * pitch, 0, (size_t)dw * 4);
    convert(f, dw, dh, [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
        uint8_t* p = dst + (size_t)y * pitch + (size_t)x * 4;
        p[0] = r;
        p[1] = g;
        p[2] = b;
        p[3] = 255;
    });
}

extern "C" void swv_yuv_to_gx_rgba8(const swv_yuv_frame* f, uint8_t* dst, int dw, int dh) {
    const int tw = (dw + 3) / 4, th = (dh + 3) / 4;
    memset(dst, 0, (size_t)tw * th * 64);
    convert(f, dw, dh, [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
        uint8_t* t = dst + ((size_t)(y >> 2) * tw + (size_t)(x >> 2)) * 64;
        int i = ((y & 3) << 2) | (x & 3);
        t[i * 2] = 255;
        t[i * 2 + 1] = r;
        t[32 + i * 2] = g;
        t[32 + i * 2 + 1] = b;
    });
}

// --------------------------------------------------------------------------------- probe
extern "C" int swv_sfd_probe(const uint8_t* buf, size_t len, swv_sfd_info* info) {
    memset(info, 0, sizeof *info);
    static const double rates[16] = {0, 24000.0 / 1001, 24, 25, 30000.0 / 1001, 30, 50, 60000.0 / 1001, 60,
                                     0, 0, 0, 0, 0, 0, 0};
    PsDemux d;
    d.open(
        [buf, len](int64_t off, void* out, size_t n) -> size_t {
            if (off < 0 || (size_t)off >= len) return 0;
            if (n > len - (size_t)off) n = len - (size_t)off;
            memcpy(out, buf + off, n);
            return n;
        },
        (int64_t)len);
    uint8_t sid;
    const uint8_t* p;
    size_t n;
    int64_t pts;
    while ((!info->has_video || !info->has_audio) && d.next(sid, p, n, pts)) {
        if (sid >= 0xE0 && sid <= 0xEF && !info->has_video) {
            for (size_t i = 0; i + 8 <= n; i++) {
                if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 && p[i + 3] == 0xB3) {
                    info->width = (p[i + 4] << 4) | (p[i + 5] >> 4);
                    info->height = ((p[i + 5] & 0xF) << 8) | p[i + 6];
                    info->fps = rates[p[i + 7] & 0xF];
                    info->has_video = 1;
                    break;
                }
            }
        } else if (sid >= 0xC0 && sid <= 0xDF && !info->has_audio) {
            swv_adx_info ai;
            if (swv_adx_parse_header(p, n, &ai) == 1) {
                info->has_audio = 1;
                info->audio_rate = ai.sample_rate;
                info->audio_channels = ai.channels;
            }
        }
    }
    return info->has_video || info->has_audio;
}

// ---------------------------------------------------------------------------------- C API
struct swv_sfd {
    FileRange range;
    SfdStream s;
    swv_sfd_info info{};
    int frame_index = 0;
};

extern "C" swv_sfd* swv_sfd_open(const char* host_path, int streams, int vch, int ach) {
    auto f = std::make_shared<File>();
    if (!f->open(host_path)) return nullptr;
    swv_sfd* h = new swv_sfd;
    h->range.file = f;
    h->range.length = f->size();
    {
        std::vector<uint8_t> head((size_t)std::min<int64_t>(f->size(), 256 * 1024));
        size_t got = f->read_at(0, head.data(), head.size());
        swv_sfd_probe(head.data(), got, &h->info);
    }
    FileRange* r = &h->range;
    h->s.open([r](int64_t off, void* buf, size_t n) { return r->read(off, buf, n); }, r->length,
              (streams & SWV_SFD_VIDEO) != 0, (streams & SWV_SFD_AUDIO) != 0, vch, ach);
    if (streams & SWV_SFD_AUDIO) {
        if (h->s.prime_audio()) {
            h->info.has_audio = 1;
            h->info.audio_rate = h->s.audio_info().sample_rate;
            h->info.audio_channels = h->s.audio_info().channels;
        }
    }
    return h;
}

extern "C" const swv_sfd_info* swv_sfd_get_info(const swv_sfd* s) { return s ? &s->info : nullptr; }

extern "C" int swv_sfd_next_frame(swv_sfd* s, swv_yuv_frame* out) {
    if (!s) return 0;
    plm_frame_t* f = s->s.decode_video();
    if (!f) return 0;
    if (s->info.fps <= 0) s->info.fps = s->s.fps();
    yuv_from_plm(f, s->frame_index++, s->s.fps(), out);
    return 1;
}

extern "C" int swv_sfd_read_audio(swv_sfd* s, int16_t* out, int frames) {
    return s ? s->s.decode_audio(out, frames) : 0;
}

extern "C" void swv_sfd_close(swv_sfd* s) { delete s; }

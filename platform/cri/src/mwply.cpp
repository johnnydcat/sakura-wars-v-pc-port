// Sofdec mwPly: movie players. The server demuxes and decodes ahead (MPEG-1 frames into a small queue,
// ADX audio into a mixer Voice); mwPlyGetCurFrm hands out the frame due at the playback clock, and
// fn_80255344 converts it into the game's texture buffer (GX RGBA8 tiles by default).
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <deque>
#include <map>

#include "sfd.h"
#include "swv/cri_api.h"

using namespace swvcri;

namespace {

std::atomic<bool> g_gx_tiled{true};
std::atomic<int> g_cond61{0};

struct Frame {
    std::vector<uint8_t> y, cb, cr;
    int w = 0, h = 0, ys = 0, cs = 0;
    double t = 0;  // display time (s) on the player clock
    int no = 0;    // picture number since start (all entries)
    int file = 0;  // which entry of the seamless list it belongs to (counts on through a loop)
    int fno = 0;   // picture number within that entry
    void copy_from(const plm_frame_t* f) {
        w = (int)f->width;
        h = (int)f->height;
        ys = (int)f->y.width;
        cs = (int)f->cb.width;
        y.assign(f->y.data, f->y.data + (size_t)f->y.width * f->y.height);
        cb.assign(f->cb.data, f->cb.data + (size_t)f->cb.width * f->cb.height);
        cr.assign(f->cr.data, f->cr.data + (size_t)f->cr.width * f->cr.height);
    }
    void to_yuv(swv_yuv_frame* o) const {
        o->width = w;
        o->height = h;
        o->y = y.data();
        o->cb = cb.data();
        o->cr = cr.data();
        o->y_stride = ys;
        o->c_stride = cs;
        o->time = t;
        o->index = no;
    }
};

struct Entry {
    int kind = 0;  // 0 file name, 1 AFS, 2 memory
    std::string fname;
    int ptid = 0, flid = 0;
    const uint8_t* mem = nullptr;
    int32_t size = 0;
};

constexpr int kQueue = 4;

}  // namespace

struct swv_mwply_obj : public Servable {
    std::mutex m;
    MWSFD_CRPRM prm{};
    std::atomic<int> stat{MWE_PLY_STAT_STOP};
    int ach = 0, vch = 0, vol = 0;
    bool paused = false;       // effective: game_pause || the host's hold (swv_cri_hold_movies)
    bool game_pause = false;   // what the game asked for with mwPlyPause
    bool loop = false;

    std::vector<Entry> entries;
    size_t cur = 0;
    bool stopping = false;

    // current entry
    FileRange range;
    std::unique_ptr<SfdStream> sfd;
    bool cur_v_done = true, cur_a_done = true, has_audio = false, has_video = false;
    double entry_base = 0;  // clock time where the current entry starts
    int entry_frames = 0;
    double fps = 29.97;
    int width = 0, height = 0;
    int afreq = 0, anch = 0;
    bool all_decoded = false;

    // frames
    std::deque<std::unique_ptr<Frame>> queue;
    std::unique_ptr<Frame> held;
    std::vector<std::unique_ptr<Frame>> pool;
    int next_no = 0;
    int file_no = 0;  // entries opened since start, minus one (MWS_FRM.x38 of their pictures)
    double last_shown_t = -1;

    // audio
    std::shared_ptr<Voice> voice;
    std::vector<int16_t> tmp;

    // clock
    bool clock_on = false;
    double wall0 = 0, pause_t0 = 0, paused_total = 0;
    // Audio drives the clock while it has data: t = consumed / rate + audio_off. When the audio of the
    // current entry has run out (shorter than the video, or between seamless entries), the clock
    // extrapolates from wall time (extrap) and audio_off is re-based when audio resumes.
    double audio_off = 0;
    bool extrap = false;
    double ext_t0 = 0, ext_w0 = 0;
    int64_t pushed = 0;        // audio frames pushed since start
    int64_t entry_aframes = 0; // audio frames of the current entry

    int out_pitch = 0, out_height = 0;

    void serve() override;
    void teardown_locked();
    bool open_entry_locked(size_t i);
    void start_locked();
    double wall_locked() const;
    double clock_locked();
    std::unique_ptr<Frame> get_frame() {
        if (pool.empty()) return std::make_unique<Frame>();
        auto f = std::move(pool.back());
        pool.pop_back();
        return f;
    }
};

namespace {
std::mutex g_p_m;
std::map<swv_mwply_obj*, std::shared_ptr<swv_mwply_obj>> g_players;

std::shared_ptr<swv_mwply_obj> lookup(MWPLY h) {
    std::lock_guard<std::mutex> lk(g_p_m);
    auto it = g_players.find(h);
    return it == g_players.end() ? nullptr : it->second;
}
}  // namespace

double swv_mwply_obj::wall_locked() const {
    if (!clock_on) return 0;
    double now = paused ? pause_t0 : now_seconds();
    return now - wall0 - paused_total;
}

double swv_mwply_obj::clock_locked() {
    if (!clock_on) return 0;
    double w = wall_locked();
    if (!(has_audio && voice)) return w;
    double at = (double)voice->consumed_frames() / voice->rate() + audio_off;
    bool starved = voice->queued_frames() == 0 && (cur_a_done || all_decoded);
    if (!extrap) {
        if (!starved) return at;
        extrap = true;
        ext_t0 = at;
        ext_w0 = w;
        return at;
    }
    double t = ext_t0 + (w - ext_w0);
    if (voice->queued_frames() > 0 && !starved) {  // audio is back: continue from here
        extrap = false;
        audio_off = t - (at - audio_off);
    }
    return t;
}

void swv_mwply_obj::teardown_locked() {
    sfd.reset();
    range = FileRange();
    for (auto& f : queue) pool.push_back(std::move(f));
    queue.clear();
    if (held) pool.push_back(std::move(held));
    if (voice) {
        voice->set_active(false);
        voice->clear();
    }
    clock_on = false;
    paused_total = 0;
    audio_off = 0;
    extrap = false;
    pushed = 0;
    entry_aframes = 0;
    next_no = 0;
    file_no = 0;
    entry_base = 0;
    entry_frames = 0;
    all_decoded = false;
    cur_v_done = cur_a_done = true;
    last_shown_t = -1;
}

bool swv_mwply_obj::open_entry_locked(size_t i) {
    sfd.reset();
    range = FileRange();
    if (i >= entries.size()) return false;
    const Entry& e = entries[i];
    PsDemux::ReadFn rd;
    int64_t size = 0;
    if (e.kind == 2) {
        const uint8_t* p = e.mem;
        size_t n = (size_t)e.size;
        rd = [p, n](int64_t off, void* buf, size_t len) -> size_t {
            if (off < 0 || (size_t)off >= n) return 0;
            if (len > n - (size_t)off) len = n - (size_t)off;
            memcpy(buf, p + off, len);
            return len;
        };
        size = (int64_t)n;
    } else {
        bool ok = e.kind == 0 ? open_range_fname(e.fname.c_str(), range) : open_range_afs(e.ptid, e.flid, range);
        if (!ok) {
            report_error("E1122630 mwPly: can't open '%s' (pt %d fl %d)", e.fname.c_str(), e.ptid, e.flid);
            return false;
        }
        if (const char* tr = getenv("SWV_CRI_LOG"); tr && *tr == '1')
            log("movie start: %s (pt %d fl %d)", e.fname.c_str(), e.ptid, e.flid);
        FileRange r = range;
        rd = [r](int64_t off, void* buf, size_t len) mutable -> size_t { return r.read(off, buf, len); };
        size = r.length;
    }
    // probe the head for size / audio
    std::vector<uint8_t> head((size_t)(size < 256 * 1024 ? size : 256 * 1024));
    size_t got = rd(0, head.data(), head.size());
    swv_sfd_info inf;
    swv_sfd_probe(head.data(), got, &inf);
    sfd = std::make_unique<SfdStream>();
    sfd->open(rd, size, true, true, vch, ach);
    has_video = inf.has_video != 0;
    cur_v_done = !has_video;
    if (inf.has_video) {
        width = inf.width;
        height = inf.height;
        if (inf.fps > 0) fps = inf.fps;
    }
    bool a = sfd->prime_audio(256);
    cur_a_done = !a;
    if (a) {
        const swv_adx_info& ai = sfd->audio_info();
        if (!voice || voice->channels() != ai.channels || voice->rate() != ai.sample_rate) {
            if (voice) mixer_remove(voice.get());
            voice = std::make_shared<Voice>(ai.channels, ai.sample_rate, ai.sample_rate);  // 1 s ahead
            mixer_add(voice);
            voice->set_volume_db10(vol);
            voice->set_paused(paused);
            voice->set_category(SWV_CRI_CAT_MOVIE);
        }
        voice->set_eos(false);
        if (i == 0 || !has_audio) has_audio = true;
        afreq = ai.sample_rate;
        anch = ai.channels;
    }
    entry_frames = 0;
    entry_aframes = 0;
    return true;
}

void swv_mwply_obj::start_locked() {
    teardown_locked();
    has_audio = false;
    stopping = false;
    cur = 0;
    if (entries.empty() || !open_entry_locked(0)) {
        stat = MWE_PLY_STAT_ERROR;
        return;
    }
    if (voice && has_audio) voice->clear();
    stat = MWE_PLY_STAT_PREP;
    server_wake();
}

void swv_mwply_obj::serve() {
    std::lock_guard<std::mutex> lk(m);
    int st = stat.load();
    if (st != MWE_PLY_STAT_PREP && st != MWE_PLY_STAT_PLAYING) return;

    // video: keep the queue filled (at most two pictures per pass to bound the time the lock is held)
    for (int k = 0; k < 2 && sfd && !cur_v_done && (int)queue.size() < kQueue; k++) {
        plm_frame_t* f = sfd->decode_video();
        if (!f) {
            cur_v_done = true;
            break;
        }
        auto fr = get_frame();
        fr->copy_from(f);
        fr->t = entry_base + entry_frames / fps;
        fr->no = next_no++;
        fr->file = file_no;
        fr->fno = entry_frames;
        entry_frames++;
        queue.push_back(std::move(fr));
    }
    // audio
    if (sfd && !cur_a_done && voice) {
        int free = voice->free_frames();
        int nch = voice->channels();
        while (free >= 1024) {
            int want = free < 4096 ? free : 4096;
            tmp.resize((size_t)want * nch);
            int n = sfd->decode_audio(tmp.data(), want);
            if (n <= 0) {
                cur_a_done = true;
                break;
            }
            voice->push(tmp.data(), n);
            pushed += n;
            entry_aframes += n;
            free -= n;
        }
    }
    // entry finished: continue with the next one (seamless list / loop)
    if (sfd && cur_v_done && cur_a_done && !all_decoded) {
        double len = entry_frames / fps;
        if (voice && has_audio && (double)entry_aframes / voice->rate() > len)
            len = (double)entry_aframes / voice->rate();
        size_t next = cur + 1;
        if (next >= entries.size() && loop && !stopping) next = 0;
        if (next < entries.size() && !stopping) {
            entry_base += len;
            cur = next;
            file_no++;
            if (!open_entry_locked(cur)) all_decoded = true;
            else if (voice && has_audio && !cur_a_done) {
                // pad with silence so that the next entry's audio starts with its first picture
                double t_now = clock_locked();
                double audio_end = extrap || !clock_on ? t_now : (double)pushed / voice->rate() + audio_off;
                if (audio_end < t_now) audio_end = t_now;
                int pad = (int)((entry_base - audio_end) * voice->rate());
                if (pad > voice->free_frames()) pad = voice->free_frames();
                if (pad > 0) {
                    std::vector<int16_t> z((size_t)pad * voice->channels(), 0);
                    voice->push(z.data(), pad);
                    pushed += pad;
                }
            }
        } else {
            all_decoded = true;
            sfd.reset();
        }
        if (all_decoded && voice) voice->set_eos(true);
    }
    // state
    if (st == MWE_PLY_STAT_PREP) {
        bool v_ready = !has_video || !queue.empty() || cur_v_done;
        bool a_ready = !has_audio || !voice || voice->queued_frames() >= voice->rate() / 5 || cur_a_done;
        if (v_ready && a_ready) {
            clock_on = true;
            wall0 = now_seconds();
            paused_total = 0;
            if (paused) pause_t0 = wall0;
            if (voice && has_audio) voice->set_active(true);
            st = MWE_PLY_STAT_PLAYING;
        }
    } else if (st == MWE_PLY_STAT_PLAYING && all_decoded && queue.empty() && !held) {
        bool a_end = !has_audio || !voice || voice->drained();
        double t = clock_locked();
        bool v_end = t >= last_shown_t + 1.0 / fps;  // last picture has been on screen for its duration
        if (a_end && v_end) {
            if (voice) voice->set_active(false);
            st = MWE_PLY_STAT_PLAYEND;
        }
    }
    stat = st;
}

// ---------------------------------------------------------------------------------- API
extern "C" {

void mwPlyInitSfdFx(MWSFD_INIT_PRM* iprm) { server_ensure_started(); }

void mwPlyFinishSfdFx(void) {
    std::vector<MWPLY> all;
    {
        std::lock_guard<std::mutex> lk(g_p_m);
        for (auto& kv : g_players) all.push_back(kv.first);
    }
    for (MWPLY h : all) mwSfdDestroy(h);
}

void fn_80253774(int32_t v) { g_cond61 = v; }
int32_t fn_80253784(void) { return g_cond61.load(); }

int32_t mwPlyCalcWorkCprmSfd(MWSFD_CRPRM* cprm) { return 0x40; }  // buffers are allocated internally

void fn_80251710(void (*mallocfn)(void*, void*), void (*freefn)(void*, void*), void* obj) {}

MWPLY mwPlyCreateSfd(MWSFD_CRPRM* cprm) {
    auto o = std::make_shared<swv_mwply_obj>();
    if (cprm) o->prm = *cprm;
    {
        std::lock_guard<std::mutex> lk(g_p_m);
        g_players[o.get()] = o;
    }
    server_add(o);
    return o.get();
}
MWPLY fn_80250A2C(MWSFD_CRPRM* cprm) { return mwPlyCreateSfd(cprm); }

void mwSfdDestroy(MWPLY h) {
    auto o = lookup(h);
    if (!o) return;
    {
        std::lock_guard<std::mutex> lk(o->m);
        o->teardown_locked();
        o->stat = MWE_PLY_STAT_STOP;
        if (o->voice) mixer_remove(o->voice.get());
        o->voice.reset();
    }
    server_remove(o.get());
    std::lock_guard<std::mutex> lk(g_p_m);
    g_players.erase(h);
}
void mwPlyDestroy(MWPLY h) { mwSfdDestroy(h); }

static void start_single(MWPLY h, Entry e, bool lp) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->entries.clear();
    o->entries.push_back(std::move(e));
    o->loop = lp;
    o->start_locked();
}

void mwPlyStartFname(MWPLY h, const char* fname) {
    Entry e;
    e.fname = fname ? fname : "";
    start_single(h, e, false);
}
void mwPlyStartFnameLp(MWPLY h, const char* fname) {
    Entry e;
    e.fname = fname ? fname : "";
    start_single(h, e, true);
}
void mwPlyStartAfs(MWPLY h, int32_t ptid, int32_t flid) {
    Entry e;
    e.kind = 1;
    e.ptid = ptid;
    e.flid = flid;
    start_single(h, e, false);
}
void fn_8024DB5C(MWPLY h, int32_t ptid, int32_t flid) {
    Entry e;
    e.kind = 1;
    e.ptid = ptid;
    e.flid = flid;
    start_single(h, e, true);
}
void fn_80252708(MWPLY h, void* addr, int32_t size) {
    Entry e;
    e.kind = 2;
    e.mem = (const uint8_t*)addr;
    e.size = size;
    start_single(h, e, false);
}

void mwPlyEntryFname(MWPLY h, const char* fname) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    Entry e;
    e.fname = fname ? fname : "";
    o->entries.push_back(e);
}

void mwPlyEntryAfs(MWPLY h, int32_t ptid, int32_t flid) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    Entry e;
    e.kind = 1;
    e.ptid = ptid;
    e.flid = flid;
    o->entries.push_back(e);
}

void mwPlyStartSeamless(MWPLY h) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->start_locked();
}

void mwPlyReleaseSeamless(MWPLY h) {}  // entries are kept until the next start; nothing to release

void mwPlySetLpFlg(MWPLY h, int32_t sw) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->loop = sw != 0;
}

void mwPlyStop(MWPLY h) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->teardown_locked();
    o->entries.clear();
    o->stat = MWE_PLY_STAT_STOP;
}
void fn_80252AF8(MWPLY h) { mwPlyStop(h); }

int32_t mwPlyGetStat(MWPLY h) {
    auto o = lookup(h);
    return o ? o->stat.load() : MWE_PLY_STAT_STOP;
}
int32_t fn_80253370(MWPLY h) { return mwPlyGetStat(h); }

namespace {
std::atomic<bool> g_host_hold{false};
void apply_pause_locked(swv_mwply_obj* o) {
    bool p = o->game_pause || g_host_hold.load();
    if (p == o->paused) return;
    double now = now_seconds();
    if (p) o->pause_t0 = now;
    else if (o->clock_on) o->paused_total += now - o->pause_t0;
    o->paused = p;
    if (o->voice) o->voice->set_paused(p);
}
}  // namespace

void mwPlyPause(MWPLY h, int32_t sw) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->game_pause = sw != 0;
    apply_pause_locked(o.get());
}

// Host side (swv/cri.h): hold every movie (picture clock and sound) while the port's settings screen holds the
// game, so that a movie neither runs on unseen nor has to catch up afterwards. Independent of the game's own
// mwPlyPause state, which is restored when the hold ends.
extern "C" void swv_cri_hold_movies(int on) {
    g_host_hold = on != 0;
    std::vector<std::shared_ptr<swv_mwply_obj>> list;
    {
        std::lock_guard<std::mutex> lk(g_p_m);
        for (auto& kv : g_players) list.push_back(kv.second);
    }
    for (auto& o : list) {
        std::lock_guard<std::mutex> lk(o->m);
        apply_pause_locked(o.get());
    }
}

void mwPlyGetTime(MWPLY h, int32_t* ncount, int32_t* tscale) {
    if (ncount) *ncount = 0;
    if (tscale) *tscale = 1;
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    if (o->stat.load() != MWE_PLY_STAT_PLAYING && o->stat.load() != MWE_PLY_STAT_PLAYEND) return;
    // milliseconds: the game computes ncount * 1000 / tscale in 32 bits
    if (ncount) *ncount = (int32_t)(o->clock_locked() * 1000.0);
    if (tscale) *tscale = 1000;
}

void mwPlySetOutVol(MWPLY h, int32_t vol) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->vol = vol;
    if (o->voice) o->voice->set_volume_db10(vol);
}

int32_t mwPlyGetOutVol(MWPLY h) {
    auto o = lookup(h);
    if (!o) return 0;
    std::lock_guard<std::mutex> lk(o->m);
    return o->vol;
}

void mwPlySetAudioCh(MWPLY h, int32_t ch) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->ach = ch < 0 ? 0 : ch & 31;
}
void fn_802551EC(MWPLY h, int32_t ch) { mwPlySetAudioCh(h, ch); }
void fn_80254798(MWPLY h, int32_t ch) { mwPlySetAudioCh(h, ch); }

void mwPlySetVideoCh(MWPLY h, int32_t ch) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->vch = ch < 0 ? 0 : ch & 15;
}

void fn_802536D4(MWPLY h, float nsec) {}
void fn_80255130(MWPLY h, void* work, int32_t wksize, int32_t ch) {}
void fn_802551AC(MWPLY h) {}
int32_t fn_802551E0(void) { return 0x2CEA0; }

static void fill_hdrinf(MWSFD_HDRINF* hi, bool v, bool a, int w, int hgt, double fps, int afreq, int anch) {
    memset(hi, 0, sizeof *hi);
    hi->mode = v && a ? 1 : v ? 3 : a ? 2 : 0;
    hi->valid = hi->mode != 0;
    hi->width = w;
    hi->height = hgt;
    hi->picrate = (int32_t)lround(fps * 1000.0);
    hi->fxtype = 0x11;
    hi->afreq = afreq;
    hi->ach = a ? anch : 0;
}

void mwPlyGetHdrInf(const void* buf, int32_t bsize, MWSFD_HDRINF* hi) {
    if (!hi) return;
    memset(hi, 0, sizeof *hi);
    if (!buf || bsize <= 0) return;
    swv_sfd_info inf;
    swv_sfd_probe((const uint8_t*)buf, (size_t)bsize, &inf);
    fill_hdrinf(hi, inf.has_video != 0, inf.has_audio != 0, inf.width, inf.height, inf.fps, inf.audio_rate,
                inf.audio_channels);
}

void mwPlyGetPlayingHdrInf(MWPLY h, MWSFD_HDRINF* hi) {
    if (!hi) return;
    memset(hi, 0, sizeof *hi);
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    fill_hdrinf(hi, o->has_video, o->has_audio, o->width, o->height, o->fps, o->afreq, o->anch);
}

void mwPlyGetCurFrm(MWPLY h, MWS_FRM* frm) {
    if (!frm) return;
    auto o = lookup(h);
    if (!o) {  // invalid handle: the library clears the whole object
        memset(frm, 0, sizeof *frm);
        return;
    }
    // No picture due: like the library, only bufadr is cleared and the rest keeps the last picture's values.
    // GnuMovie_Phase2Pre (movie subtitles, vibration) reads frmno / x38 / x3C every game frame, also on frames
    // without a new picture; zeroing them made it re-print the line and clear it in turn (flicker).
    frm->bufadr = nullptr;
    std::lock_guard<std::mutex> lk(o->m);
    if (o->stat.load() != MWE_PLY_STAT_PLAYING) return;
    if (!o->held) {
        if (o->paused && o->last_shown_t >= 0) return;
        double t = o->clock_locked();
        // drop pictures whose successor is already due
        while (o->queue.size() >= 2 && o->queue[1]->t <= t) {
            o->pool.push_back(std::move(o->queue.front()));
            o->queue.pop_front();
        }
        if (o->queue.empty() || o->queue.front()->t > t + 0.002) return;
        if (o->queue.front()->t <= o->last_shown_t) {  // already shown (should not happen)
            o->pool.push_back(std::move(o->queue.front()));
            o->queue.pop_front();
            return;
        }
        o->held = std::move(o->queue.front());
        o->queue.pop_front();
        o->last_shown_t = o->held->t;
        server_wake();
    }
    Frame* f = o->held.get();
    frm->bufadr = f;
    frm->fmt = 0;
    frm->width = f->w;
    frm->height = f->h;
    frm->fps = (int32_t)lround(o->fps * 1000.0);
    frm->time = (int32_t)lround(f->t * 1000.0);
    frm->tunit = 1000;
    frm->frmno = f->no;
    // the library's seamless-list fields (mwPlyGetCurFrm, fn_8024BF14): x38 = which file of the list, x3C = the
    // picture number within it. GnuMovie_Phase2Pre uses them for a movie of two files (the gallery's two-part
    // entries): the subtitle track of file x38 at frame x3C.
    frm->x38 = f->file;
    frm->x3C = f->fno;
}

void mwPlyRelCurFrm(MWPLY h) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    if (o->held) o->pool.push_back(std::move(o->held));
}

void MWSFSFX_SetOutBufSize(MWPLY h, int32_t pitch, int32_t height) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->out_pitch = pitch;
    o->out_height = height;
}

void fn_80255344(MWPLY h, MWS_FRM* frm, void* outbuf) {
    auto o = lookup(h);
    if (!o || !frm || !outbuf) return;
    std::lock_guard<std::mutex> lk(o->m);
    Frame* f = (Frame*)frm->bufadr;
    if (!f || f != o->held.get()) return;  // only the held frame is valid
    swv_yuv_frame y;
    f->to_yuv(&y);
    int dw = o->out_pitch > 0 ? o->out_pitch / 4 : f->w;
    int dh = o->out_height > 0 ? o->out_height : f->h;
    if (g_gx_tiled.load()) swv_yuv_to_gx_rgba8(&y, (uint8_t*)outbuf, dw, dh);
    else swv_yuv_to_rgba(&y, (uint8_t*)outbuf, dw * 4, dw, dh);
}

int32_t mwPlyGetNumTotalFrm(MWPLY h) {
    auto o = lookup(h);
    if (!o) return 0;
    std::lock_guard<std::mutex> lk(o->m);
    return o->next_no;
}

void swv_cri_set_movie_gx_tiled(int on) { g_gx_tiled = on != 0; }

}  // extern "C"

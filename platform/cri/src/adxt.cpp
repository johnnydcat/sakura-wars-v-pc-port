// ADXT: ADX playback handles. Each handle decodes ahead on the server thread into a mixer Voice.
#include <stdlib.h>
#include <string.h>

#include <map>

#include "adx.h"
#include "swv/cri_api.h"

using namespace swvcri;

struct swv_adxt_obj : public Servable {
    std::mutex m;
    int maxnch = 2;
    std::atomic<int> stat{ADXT_STAT_STOP};
    int vol = 0;
    int pan[2] = {ADXT_PAN_AUTO, ADXT_PAN_AUTO};
    bool pause = false;
    int category = SWV_CRI_CAT_NONE;  // swv_cri_adxt_set_category: which volume setting applies
    bool lpflg = true;      // header loop points honoured (ADXT default)
    bool file_loop = false; // *Lp start functions: restart the file at its end
    int32_t err = 0;
    // source
    FileRange range;
    const uint8_t* mem = nullptr;
    size_t memlen = 0;
    AdxDecoder dec;
    bool dec_done = false;
    std::shared_ptr<Voice> voice;
    std::vector<int16_t> tmp;

    void serve() override;
    void stop_locked();
    void start_locked(bool loop_file);
};

namespace {
std::mutex g_t_m;
std::map<swv_adxt_obj*, std::shared_ptr<swv_adxt_obj>> g_handles;
int g_init_cnt = 0;

// SWV_CRI_LOG=1: one line per started stream with the volume category of its player (dev)
bool trace_starts() {
    static const bool on = [] {
        const char* e = getenv("SWV_CRI_LOG");
        return e && *e == '1';
    }();
    return on;
}
const char* cat_name(int c) {
    return c == SWV_CRI_CAT_VOICE ? "voice" : c == SWV_CRI_CAT_MUSIC ? "music" : c == SWV_CRI_CAT_MOVIE ? "movie" : "none";
}

std::shared_ptr<swv_adxt_obj> lookup(ADXT h) {
    std::lock_guard<std::mutex> lk(g_t_m);
    auto it = g_handles.find(h);
    return it == g_handles.end() ? nullptr : it->second;
}

int loop_mode(const swv_adxt_obj& o) {
    if (o.file_loop) return SWV_ADX_LOOP_FILE;
    return o.lpflg ? SWV_ADX_LOOP_HEADER : SWV_ADX_LOOP_NONE;
}
}  // namespace

void swv_adxt_obj::stop_locked() {
    if (voice) {
        voice->set_active(false);
        voice->clear();
    }
    range = FileRange();
    mem = nullptr;
    dec_done = false;
    stat = ADXT_STAT_STOP;
}

void swv_adxt_obj::start_locked(bool loop_file) {
    file_loop = loop_file;
    AdxDecoder::ReadFn rd;
    int64_t size;
    if (mem) {
        const uint8_t* p = mem;
        size_t n = memlen;
        rd = [p, n](int64_t off, void* buf, size_t len) -> size_t {
            if (off < 0 || (size_t)off >= n) return 0;
            if (len > n - (size_t)off) len = n - (size_t)off;
            memcpy(buf, p + off, len);
            return len;
        };
        size = (int64_t)n;
    } else {
        FileRange r = range;
        rd = [r](int64_t off, void* buf, size_t len) mutable -> size_t { return r.read(off, buf, len); };
        size = r.length;
    }
    if (!dec.open(rd, size, loop_mode(*this)) || dec.info().channels > maxnch) {
        err = -1;
        stat = ADXT_STAT_ERROR;
        report_error("E02080801 ADXT: not a playable ADX stream");
        return;
    }
    const swv_adx_info& in = dec.info();
    if (!voice || voice->channels() != in.channels || voice->rate() != in.sample_rate) {
        if (voice) mixer_remove(voice.get());
        voice = std::make_shared<Voice>(in.channels, in.sample_rate, in.sample_rate / 2);  // 0.5 s ahead
        mixer_add(voice);
    }
    voice->set_category(category);
    voice->clear();
    voice->set_volume_db10(vol);
    voice->set_pan(0, pan[0]);
    voice->set_pan(1, pan[1]);
    voice->set_paused(pause);
    voice->set_active(false);
    dec_done = false;
    stat = ADXT_STAT_PREP;
    server_wake();
}

void swv_adxt_obj::serve() {
    std::lock_guard<std::mutex> lk(m);
    int st = stat.load();
    if (st != ADXT_STAT_PREP && st != ADXT_STAT_PLAYING && st != ADXT_STAT_DECEND) return;
    const int nch = dec.info().channels;
    if (!dec_done) {
        int free = voice->free_frames();
        while (free >= 1024) {
            int want = free < 4096 ? free : 4096;
            tmp.resize((size_t)want * nch);
            int n = dec.read(tmp.data(), want);
            if (n <= 0) {
                dec_done = true;
                voice->set_eos(true);
                break;
            }
            voice->push(tmp.data(), n);
            free -= n;
        }
    }
    if (st == ADXT_STAT_PREP && (dec_done || voice->queued_frames() >= dec.info().sample_rate / 10)) {
        voice->set_active(true);
        st = ADXT_STAT_PLAYING;
    }
    // The real ADXT streams through a small buffer, so "decode end" comes shortly before the end of playback and a
    // clip is in PLAYING for most of its length. Our decoder runs ahead (a short voice clip is fully decoded on the
    // first serve), so report DECEND only once less than ~0.1 s is left: the game waits for PLAYING (3) before it
    // starts a voiced message (AdvMessage_CmdPrint) and otherwise waits forever.
    if (st == ADXT_STAT_PLAYING && dec_done && voice->queued_frames() <= dec.info().sample_rate / 10) {
        st = ADXT_STAT_DECEND;
    }
    if (st == ADXT_STAT_DECEND && voice->drained()) {
        voice->set_active(false);
        st = ADXT_STAT_PLAYEND;
    }
    stat = st;
}

extern "C" {

void ADXT_Init(void) {
    std::lock_guard<std::mutex> lk(g_t_m);
    g_init_cnt++;
    server_ensure_started();
}

void ADXT_Finish(void) {
    {
        std::lock_guard<std::mutex> lk(g_t_m);
        if (g_init_cnt > 0) g_init_cnt--;
        if (g_init_cnt > 0) return;
    }
    ADXT_DestroyAll();
}

int32_t ADXT_CalcWorkSize(int32_t maxnch, int32_t sj_bufsize, int32_t svrfreq) { return 64; }

ADXT ADXT_Create(int32_t maxnch, void* work, int32_t worksize) {
    // The work area is not needed (buffers are allocated internally); the game's area stays unused.
    auto o = std::make_shared<swv_adxt_obj>();
    o->maxnch = maxnch < 1 ? 1 : maxnch;
    {
        std::lock_guard<std::mutex> lk(g_t_m);
        g_handles[o.get()] = o;
    }
    server_add(o);
    return o.get();
}

void ADXT_Destroy(ADXT h) {
    auto o = lookup(h);
    if (!o) return;
    {
        std::lock_guard<std::mutex> lk(o->m);
        o->stop_locked();
        if (o->voice) mixer_remove(o->voice.get());
        o->voice.reset();
    }
    server_remove(o.get());
    std::lock_guard<std::mutex> lk(g_t_m);
    g_handles.erase(h);
}

void ADXT_DestroyAll(void) {
    std::vector<ADXT> all;
    {
        std::lock_guard<std::mutex> lk(g_t_m);
        for (auto& kv : g_handles) all.push_back(kv.first);
    }
    for (ADXT h : all) ADXT_Destroy(h);
}

static void start_fname(ADXT h, const char* fname, bool lp) {
    auto o = lookup(h);
    if (!o || !fname) {
        report_error("E02080807 adxt_StartFnameRange: parameter error");
        return;
    }
    std::lock_guard<std::mutex> lk(o->m);
    o->stop_locked();
    if (!open_range_fname(fname, o->range)) {
        o->err = -1;
        o->stat = ADXT_STAT_ERROR;
        report_error("E8101202 ADXT: can't open '%s'", fname);
        return;
    }
    if (trace_starts()) log("ADXT start (%s player): %s%s", cat_name(o->category), fname, lp ? " (loop)" : "");
    o->start_locked(lp);
}

void ADXT_StartFname(ADXT h, const char* f) { start_fname(h, f, false); }
void ADXT_StartFnameRange(ADXT h, const char* f) { start_fname(h, f, false); }
void ADXT_StartFnameRangeLp(ADXT h, const char* f) { start_fname(h, f, true); }
void ADXT_StartFnameLp(ADXT h, const char* f) { start_fname(h, f, true); }

static void start_afs(ADXT h, int32_t ptid, int32_t flid, bool lp) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->stop_locked();
    if (!open_range_afs(ptid, flid, o->range)) {
        o->err = -1;
        o->stat = ADXT_STAT_ERROR;
        report_error("E8101202 adxt_StartAfs: can't open partition %d file %d", ptid, flid);
        return;
    }
    if (trace_starts()) log("ADXT start (%s player): AFS partition %d entry %d", cat_name(o->category), ptid, flid);
    o->start_locked(lp);
}

void ADXT_StartAfs(ADXT h, int32_t ptid, int32_t flid) { start_afs(h, ptid, flid, false); }
void fn_8022FEF4(ADXT h, int32_t ptid, int32_t flid) { start_afs(h, ptid, flid, false); }
void ADXT_StartAfsLp(ADXT h, int32_t ptid, int32_t flid) { start_afs(h, ptid, flid, true); }

void ADXT_StartMem(ADXT h, void* dat, int32_t len) {
    auto o = lookup(h);
    if (!o || !dat || len <= 0) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->stop_locked();
    o->mem = (const uint8_t*)dat;
    o->memlen = (size_t)len;
    o->start_locked(false);
}
void ADXT_StartMem2(ADXT h, void* dat, int32_t len) { ADXT_StartMem(h, dat, len); }

void ADXT_Stop(ADXT h) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->stop_locked();
}

int32_t ADXT_GetStat(ADXT h) {
    auto o = lookup(h);
    return o ? o->stat.load() : -1;
}

void ADXT_GetTime(ADXT h, int32_t* ncount, int32_t* tscale) {
    if (ncount) *ncount = 0;
    if (tscale) *tscale = 1;
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    int st = o->stat.load();
    if (!o->voice || st < ADXT_STAT_PLAYING || st > ADXT_STAT_PLAYEND) return;
    if (ncount) *ncount = (int32_t)o->voice->consumed_frames();
    if (tscale) *tscale = o->voice->rate();
}

int32_t ADXT_GetTimeSfreq(ADXT h) { return ADXT_GetSfreq(h); }

#define GETINFO(expr)                                  \
    auto o = lookup(h);                                \
    if (!o) return 0;                                  \
    std::lock_guard<std::mutex> lk(o->m);              \
    if (o->stat.load() == ADXT_STAT_STOP) return 0;    \
    return (int32_t)(expr);

int32_t ADXT_GetNumSmpl(ADXT h) { GETINFO(o->dec.info().total_samples) }
int32_t ADXT_GetSfreq(ADXT h) { GETINFO(o->dec.info().sample_rate) }
int32_t ADXT_GetNumChan(ADXT h) { GETINFO(o->dec.info().channels) }
int32_t ADXT_GetDecNumSmpl(ADXT h) { GETINFO(o->dec.decoded()) }

void ADXT_SetOutVol(ADXT h, int32_t vol) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->vol = vol;
    if (o->voice) o->voice->set_volume_db10(vol);
}

int32_t ADXT_GetOutVol(ADXT h) {
    auto o = lookup(h);
    if (!o) return 0;
    std::lock_guard<std::mutex> lk(o->m);
    return o->vol;
}

void ADXT_SetOutPan(ADXT h, int32_t ch, int32_t p) {
    auto o = lookup(h);
    if (!o || ch < 0 || ch > 1) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->pan[ch] = p;
    if (o->voice) o->voice->set_pan(ch, p);
}

int32_t ADXT_GetOutPan(ADXT h, int32_t ch) {
    auto o = lookup(h);
    if (!o || ch < 0 || ch > 1) return 0;
    std::lock_guard<std::mutex> lk(o->m);
    return o->pan[ch];
}

void ADXT_SetOutBalance(ADXT h, int32_t bal) {}

void ADXT_Pause(ADXT h, int32_t sw) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->pause = sw != 0;
    if (o->voice) o->voice->set_paused(o->pause);
}

int32_t ADXT_GetStatPause(ADXT h) {
    auto o = lookup(h);
    if (!o) return 0;
    std::lock_guard<std::mutex> lk(o->m);
    return o->pause ? 1 : 0;
}

void ADXT_SetLpFlg(ADXT h, int32_t flg) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->lpflg = flg != 0;
    if (o->stat.load() != ADXT_STAT_STOP) o->dec.set_loop_mode(loop_mode(*o));
}

int32_t ADXT_GetLpCnt(ADXT h) { return 0; }
void ADXT_SetSvrFreq(ADXT h, int32_t f) {}
void ADXT_SetDefSvrFreq(int32_t f) {}
void ADXT_SetLnkSw(ADXT h, int32_t sw) {}
void ADXT_SetReloadSct(ADXT h, int32_t n) {}
void ADXT_SetAutoRcvr(ADXT h, int32_t r) {}

int32_t ADXT_IsCompleted(ADXT h) { return ADXT_GetStat(h) == ADXT_STAT_PLAYEND; }
int32_t ADXT_IsReadyPlyStart(ADXT h) { return ADXT_GetStat(h) >= ADXT_STAT_PLAYING; }

int32_t ADXT_GetErrCode(ADXT h) {
    auto o = lookup(h);
    if (!o) return 0;
    std::lock_guard<std::mutex> lk(o->m);
    return o->err;
}

void ADXT_ClearErrCode(ADXT h) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->err = 0;
}

void ADXT_ExecServer(void) {
    if (!server_threaded()) swv_cri_server_exec();
}
void ADXT_ExecFsSvr(void) { ADXT_ExecServer(); }
void ADXT_ExecHndl(ADXT h) {
    auto o = lookup(h);
    if (o) o->serve();
}
void ADXT_TermSupply(ADXT h) {}

}  // extern "C"

// Host side (swv/cri.h): the role the game gives this player (its voice players, its BGM player), so that the
// port's volume settings follow the game's own grouping.
extern "C" void swv_cri_adxt_set_category(void* adxt, int category) {
    auto o = lookup((ADXT)adxt);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    o->category = category;
    if (o->voice) o->voice->set_category(category);
}

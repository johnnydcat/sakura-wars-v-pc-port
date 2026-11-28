// ADXF: sector-based asynchronous file reads and AFS partitions.
//
// The game's file layer (IzAdxFile) uses ADXF for every disc file: ADXF_Open / ADXF_OpenAfs, then
// ADXF_ReadNw32 (fn_8022BEFC) with polling of ADXF_GetStat. Reads run on the CRI server thread in chunks;
// the status is an atomic, so polling never blocks on a read in progress.
#include <stdlib.h>
#include <string.h>

#include <map>

#include "afs.h"
#include "swv/cri_api.h"

using namespace swvcri;

namespace {

constexpr int kSct = 2048;
constexpr int kChunkSct = 64;  // sectors read per server step (128 KiB)

struct Partition {
    std::atomic<int> stat{0};  // 0 = never loaded
    std::atomic<int> reading_polls{0};  // ADXF_GetPtStat answers "reading" this many more times (see there)
    std::shared_ptr<AfsArchive> afs;
    std::string fname;
};
std::mutex g_pt_m;
Partition g_pt[256];

}  // namespace

bool swvcri::open_range_afs(int ptid, int flid, FileRange& out) {
    if (ptid < 0 || ptid >= 256) return false;
    std::lock_guard<std::mutex> lk(g_pt_m);
    auto& p = g_pt[ptid];
    if (!p.afs) return false;
    return p.afs->range(flid, out);
}

struct swv_adxf_obj : public Servable {
    std::mutex m;
    FileRange r;
    int32_t fsize_sct = 0;
    int32_t pos = 0;  // sectors
    std::atomic<int> stat{ADXF_STAT_STOP};
    // request in progress
    uint8_t* buf = nullptr;
    int32_t req_sct = 0, done_sct = 0;
    int32_t last_read = 0;
    void serve() override;
};

namespace {
std::mutex g_f_m;
std::map<swv_adxf_obj*, std::shared_ptr<swv_adxf_obj>> g_files;

std::shared_ptr<swv_adxf_obj> lookup(ADXF h) {
    std::lock_guard<std::mutex> lk(g_f_m);
    auto it = g_files.find(h);
    return it == g_files.end() ? nullptr : it->second;
}

ADXF make_handle(FileRange&& r) {
    auto o = std::make_shared<swv_adxf_obj>();
    o->r = std::move(r);
    o->fsize_sct = (int32_t)((o->r.length + kSct - 1) / kSct);
    {
        std::lock_guard<std::mutex> lk(g_f_m);
        g_files[o.get()] = o;
    }
    server_add(o);
    return o.get();
}
}  // namespace

void swv_adxf_obj::serve() {
    std::lock_guard<std::mutex> lk(m);
    if (stat.load() != ADXF_STAT_READING) return;
    int32_t n = req_sct - done_sct;
    if (n > kChunkSct) n = kChunkSct;
    int64_t off = (int64_t)(pos + done_sct) * kSct;
    size_t want = (size_t)n * kSct;
    size_t got = r.read(off, buf + (size_t)done_sct * kSct, want);
    if (got < want) {
        int64_t remain = r.length - off;
        if ((int64_t)got < remain && remain > 0) {  // short read inside the file: I/O error
            stat = ADXF_STAT_ERROR;
            report_error("ADXF: read error at %lld", (long long)off);
            return;
        }
        memset(buf + (size_t)done_sct * kSct + got, 0, want - got);  // past EOF: zero the sector tail
    }
    done_sct += n;
    if (done_sct >= req_sct) {
        pos += req_sct;
        last_read = req_sct;
        buf = nullptr;
        stat = ADXF_STAT_READEND;
    }
}

extern "C" {

ADXF ADXF_Open(const char* fname, void* atr) {
    if (!fname) return nullptr;
    FileRange r;
    if (!open_range_fname(fname, r)) {
        report_error("E9081001 ADXF_Open: can't open file '%s'", fname);
        return nullptr;
    }
    return make_handle(std::move(r));
}

ADXF ADXF_OpenAfs(int32_t ptid, int32_t flid) {
    FileRange r;
    if (!open_range_afs(ptid, flid, r)) {
        report_error("E9081002 ADXF_OpenAfs: can't open partition %d file %d", ptid, flid);
        return nullptr;
    }
    return make_handle(std::move(r));
}

void ADXF_Close(ADXF h) {
    auto o = lookup(h);
    if (!o) return;
    {
        std::lock_guard<std::mutex> lk(o->m);  // waits for a chunk in progress
        o->stat = ADXF_STAT_STOP;
        o->buf = nullptr;
    }
    server_remove(o.get());
    std::lock_guard<std::mutex> lk(g_f_m);
    g_files.erase(h);
}

void ADXF_CloseAll(void) {
    std::vector<ADXF> all;
    {
        std::lock_guard<std::mutex> lk(g_f_m);
        for (auto& kv : g_files) all.push_back(kv.first);
    }
    for (ADXF h : all) ADXF_Close(h);
}

int32_t fn_8022B43C(ADXF h) { return lookup(h) ? 1 : 0; }

int32_t ADXF_ReadNw32(ADXF h, int32_t nsct, void* buf) {
    auto o = lookup(h);
    if (!o || !buf || nsct < 0) return -3;
    std::lock_guard<std::mutex> lk(o->m);
    if (o->stat.load() == ADXF_STAT_READING) return -1;
    int32_t left = o->fsize_sct - o->pos;
    if (nsct > left) nsct = left < 0 ? 0 : left;
    o->buf = (uint8_t*)buf;
    o->req_sct = nsct;
    o->done_sct = 0;
    if (nsct == 0) {
        o->last_read = 0;
        o->stat = ADXF_STAT_READEND;
        return 0;
    }
    o->stat = ADXF_STAT_READING;
    server_wake();
    return nsct;
}
int32_t fn_8022BEFC(ADXF h, int32_t nsct, void* buf) { return ADXF_ReadNw32(h, nsct, buf); }
int32_t ADXF_ReadNw(ADXF h, int32_t nsct, void* buf) { return ADXF_ReadNw32(h, nsct, buf); }

void ADXF_Stop(ADXF h) {
    auto o = lookup(h);
    if (!o) return;
    std::lock_guard<std::mutex> lk(o->m);
    if (o->stat.load() == ADXF_STAT_READING) {
        o->pos += o->done_sct;
        o->last_read = o->done_sct;
        o->buf = nullptr;
        o->stat = ADXF_STAT_STOP;
    }
}

int32_t ADXF_GetStat(ADXF h) {
    auto o = lookup(h);
    return o ? o->stat.load() : -3;
}

int32_t ADXF_Seek(ADXF h, int32_t p, int32_t type) {
    auto o = lookup(h);
    if (!o) return -3;
    std::lock_guard<std::mutex> lk(o->m);
    if (o->stat.load() == ADXF_STAT_READING) return -1;
    int32_t base = type == 1 ? o->pos : type == 2 ? o->fsize_sct : 0;
    int32_t np = base + p;
    if (np < 0) np = 0;
    if (np > o->fsize_sct) np = o->fsize_sct;
    o->pos = np;
    return np;
}

int32_t ADXF_Tell(ADXF h) {
    auto o = lookup(h);
    if (!o) return -3;
    std::lock_guard<std::mutex> lk(o->m);
    return o->pos;
}

int32_t ADXF_GetFsizeSct(ADXF h) {
    auto o = lookup(h);
    return o ? o->fsize_sct : -3;
}

int32_t ADXF_GetFsizeByte(ADXF h) {
    auto o = lookup(h);
    return o ? (int32_t)o->r.length : -3;
}

int32_t ADXF_GetNumReqSct(ADXF h, int32_t* seekpos) {
    auto o = lookup(h);
    if (!o) return -3;
    std::lock_guard<std::mutex> lk(o->m);
    if (seekpos) *seekpos = o->pos;
    return o->req_sct;
}

int32_t ADXF_GetNumReadSct(ADXF h) {
    auto o = lookup(h);
    if (!o) return -3;
    std::lock_guard<std::mutex> lk(o->m);
    return o->stat.load() == ADXF_STAT_READING ? o->done_sct : o->last_read;
}

// ----------------------------------------------------------------------------- partitions
// Loading reads the AFS table synchronously (a few hundred KiB at most): the partition can be used on return.
// The status still reads "reading" for the next two polls, see ADXF_GetPtStat.
int32_t ADXF_LoadPartitionNw(int32_t ptid, const char* fname, void* dir, void* ptinfo) {
    if (ptid < 0 || ptid >= 256 || !fname) return -3;
    std::string host;
    auto f = std::make_shared<File>();
    auto afs = std::make_shared<AfsArchive>();
    bool ok = resolve_path(fname, host) && f->open(host) && afs->open(f);
    std::lock_guard<std::mutex> lk(g_pt_m);
    auto& p = g_pt[ptid];
    p.fname = fname;
    if (const char* tr = getenv("SWV_CRI_LOG"); tr && *tr == '1') log("AFS partition %d: %s -> %s", ptid, fname, host.c_str());
    if (!ok) {
        p.afs.reset();
        p.stat = ADXF_STAT_ERROR;
        report_error("E9081003 ADXF_LoadPartition: can't load AFS '%s' as partition %d", fname, ptid);
        return -1;
    }
    p.afs = afs;
    p.stat = ADXF_STAT_READEND;
    p.reading_polls = 2;
    return 0;
}

int32_t ADXF_LoadPartition(int32_t ptid, const char* fname, void* dir, void* ptinfo) {
    return ADXF_LoadPartitionNw(ptid, fname, dir, ptinfo);
}

int32_t ADXF_LoadPartitionFromAfsNw(int32_t set_ptid, int32_t rd_ptid, int32_t rd_flid, void* ptinfo) {
    // An AFS nested in another AFS: open it as a sub-range.
    FileRange r;
    if (set_ptid < 0 || set_ptid >= 256 || !open_range_afs(rd_ptid, rd_flid, r)) return -3;
    // AfsArchive needs a File; nested archives are not used on this disc, so report an error.
    std::lock_guard<std::mutex> lk(g_pt_m);
    g_pt[set_ptid].stat = ADXF_STAT_ERROR;
    report_error("ADXF_LoadPartitionFromAfsNw: nested AFS not supported");
    return -1;
}

int32_t ADXF_GetPtStat(int32_t ptid) {
    if (ptid < 0 || ptid >= 256) return -3;
    int s = g_pt[ptid].stat.load();
    // A load is never finished at the first poll on the Wii, and the game relies on it: GnkMsManager's voice
    // setup marks the voices ready when it sees its partition *still loading* one frame after the request
    // (decomp gnk_ms_manager.cpp, GnkMsManager update, case 1), and the movie list of the gallery waits for that
    // mark before it plays anything (LdMovieViewer_CmdExecute, GnkMsIsVoiceReady). With a status that was final
    // at once the mark was never set and no movie of the gallery started.
    if (s == ADXF_STAT_READEND) {
        int n = g_pt[ptid].reading_polls.load();
        while (n > 0 && !g_pt[ptid].reading_polls.compare_exchange_weak(n, n - 1)) {}
        if (n > 0) return ADXF_STAT_READING;
    }
    return s == 0 ? ADXF_STAT_STOP : s;
}

int32_t ADXF_GetPtinfoSize(int32_t ptid) {
    if (ptid < 0 || ptid >= 256) return -3;
    std::lock_guard<std::mutex> lk(g_pt_m);
    return g_pt[ptid].afs ? g_pt[ptid].afs->count() : 0;
}

void ADXF_StopPtLd(void) {}

int32_t ADXF_GetFnameRangeEx(int32_t ptid, int32_t flid, char* fname, void** dir, int32_t* ofst, int32_t* fnsct) {
    if (ptid < 0 || ptid >= 256) return 0;
    std::lock_guard<std::mutex> lk(g_pt_m);
    auto& p = g_pt[ptid];
    const AfsEntry* e = p.afs ? p.afs->entry(flid) : nullptr;
    if (!e) return 0;
    if (fname) strcpy(fname, p.fname.c_str());
    if (dir) *dir = nullptr;
    if (ofst) *ofst = (int32_t)(e->offset / kSct);
    if (fnsct) *fnsct = (int32_t)((e->size + kSct - 1) / kSct);
    return 1;
}

int32_t ADXF_GetFnameRange(int32_t ptid, int32_t flid, char* fname, int32_t* ofst, int32_t* fnsct) {
    return ADXF_GetFnameRangeEx(ptid, flid, fname, nullptr, ofst, fnsct);
}

}  // extern "C"

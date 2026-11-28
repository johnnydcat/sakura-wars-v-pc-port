/* DVD over the extracted disc directory (platform_spec §3).
 *
 * DVDInit indexes the tree below swv_data_root() (the disc's files/ dir, which
 * holds DISK1/) the way the disc's FST is built: a pre-order walk, entries of
 * a directory sorted by case-insensitive name, root = entry 0. Lookups are
 * case-insensitive. DVDFileInfo keeps the game's 0x3C layout; startAddr holds
 * the entry number and length the file size.
 *
 * Asynchronous reads run FIFO on one worker host thread and complete as
 * interrupts (swv_irq_post). Synchronous reads run on the caller with the run
 * token released. Reads may run up to 31 bytes past EOF (the game rounds
 * lengths up to 32); the tail is zero-filled and the requested length is
 * reported, as the drive would have read the next sectors. */
#include "rvl_internal.h"
#include "fs_util.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Entry {
    std::string name;   /* host name (UTF-8) */
    std::string lname;  /* ASCII-lowercased name */
    bool dir;
    u32 parent;
    u32 next;           /* dir: index after its last descendant */
    std::string host;   /* full host path */
    u64 size;
};

struct Req {
    DVDCommandBlock *cb;
    DVDFileInfo *fi;    /* non-null for file reads */
    DVDCBCallback cbCallback;
    u32 entry;
    u64 offset;
    void *addr;
    u32 length;
    s32 result;
};

std::mutex g_idxM;      /* index (built once, read-only afterwards) */
std::vector<Entry> g_fst;
std::unordered_map<std::string, u32> g_byPath; /* lowercase relative path -> entry */
u32 g_curDir = 0;
std::string g_root;
bool g_rootSet = false;
int g_logAll = -1;
DVDDiskID g_diskId = {{'S', 'A', 'K', 'E'}, {'N', 'S'}, 0, 0, 0, 0, {}, 0x5D1C9EA3u, 0};

/* async worker */
/* never destroyed: the worker waits on these at exit (glibc's
 * pthread_cond_destroy would block on the waiter) */
std::mutex &g_qM = *new std::mutex;
std::condition_variable &g_qCv = *new std::condition_variable, &g_doneCv = *new std::condition_variable;
std::deque<Req *> g_queue;
Req *g_current = nullptr;
bool g_workerStarted = false;
std::vector<DVDCommandBlock *> g_syncReads; /* synchronous reads in progress (on their callers) */

bool busy_with(DVDCommandBlock *cb) { /* g_qM held; cb == nullptr: any */
    if (g_current && (!cb || g_current->cb == cb)) return true;
    for (DVDCommandBlock *b : g_syncReads)
        if (!cb || b == cb) return true;
    return false;
}

/* DVDCancel / DVDCancelAll return only once no read for the block is still
 * writing into game memory (the game frees buffers right after cancelling). */
void wait_not_busy(std::unique_lock<std::mutex> &l, DVDCommandBlock *cb) {
    if (!busy_with(cb)) return;
    l.unlock();
    swv_sched_leave();
    l.lock();
    g_doneCv.wait(l, [cb] { return !busy_with(cb); });
    l.unlock();
    swv_sched_enter();
    l.lock();
}

/* host file cache */
std::mutex g_ioM;
struct OpenFile { u32 entry; FILE *f; u64 lastUse; };
std::vector<OpenFile> g_files;
u64 g_useClock = 0;

/* The disc FST sorts names case-insensitively by their UPPER-case form
 * ('_' sorts after letters), checked against the game's sys/fst.bin. */
std::string upper(std::string s) {
    for (char &c : s)
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    return s;
}

std::string lower(std::string s) {
    for (char &c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

bool log_all() {
    if (g_logAll < 0) {
        const char *e = getenv("SWV_DVD_LOG");
        g_logAll = (e && *e == '1') ? 1 : 0;
    }
    return g_logAll == 1;
}

void walk(const fs::path &dir, u32 self, const std::string &rel) {
    std::vector<std::pair<std::string, bool>> kids;
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code ec2;
        bool isDir = it->is_directory(ec2);
        kids.emplace_back(swvfs::s(it->path().filename()), isDir);
    }
    std::sort(kids.begin(), kids.end(), [](const auto &a, const auto &b) {
        std::string la = upper(a.first), lb = upper(b.first);
        return la != lb ? la < lb : a.first < b.first;
    });
    for (auto &k : kids) {
        Entry e;
        e.name = k.first;
        e.lname = lower(k.first);
        e.dir = k.second;
        e.parent = self;
        e.next = 0;
        fs::path p = dir / swvfs::p(k.first);
        e.host = swvfs::s(p);
        std::error_code ec3;
        e.size = e.dir ? 0 : (u64)fs::file_size(p, ec3);
        u32 idx = (u32)g_fst.size();
        std::string r = rel.empty() ? e.lname : rel + "/" + e.lname;
        g_fst.push_back(e);
        if (!g_byPath.count(r)) g_byPath[r] = idx; /* case-only duplicates: first wins */
        if (k.second) walk(p, idx, r);
        g_fst[idx].next = (u32)g_fst.size();
    }
}

std::string g_overlay;

/* Relative path of entry e with the names as they are on disk (the overlay tree is written by the installer with
 * the same names as the root tree). */
std::string rel_path_exact(u32 e) {
    std::string r;
    while (e != 0) {
        r = r.empty() ? g_fst[e].name : g_fst[e].name + "/" + r;
        e = g_fst[e].parent;
    }
    return r;
}

void build_index_locked() {
    g_fst.clear();
    g_byPath.clear();
    g_curDir = 0;
    Entry root{"", "", true, 0, 1, g_root, 0};
    g_fst.push_back(root);
    if (g_root.empty() || !fs::is_directory(swvfs::p(g_root))) {
        SWV_LOG("DVD: data root '%s' is not a directory (swv_set_data_root / SWV_DATA_ROOT)", g_root.c_str());
        return;
    }
    walk(swvfs::p(g_root), 0, "");
    g_fst[0].next = (u32)g_fst.size();
    /* Overlay tree (swv_set_data_overlay): a file that exists there under the same relative path replaces the
     * root's file (host path and size). Files that exist only in the overlay are not added: the two game
     * versions have the same file list. */
    if (!g_overlay.empty() && fs::is_directory(swvfs::p(g_overlay))) {
        size_t n = 0;
        for (auto &kv : g_byPath) {
            Entry &e = g_fst[kv.second];
            if (e.dir) continue;
            fs::path p = swvfs::p(g_overlay) / swvfs::p(rel_path_exact(kv.second));
            std::error_code ec;
            if (fs::is_regular_file(p, ec)) {
                e.host = swvfs::s(p);
                e.size = (u64)fs::file_size(p, ec);
                n++;
            }
        }
        if (log_all()) SWV_LOG("DVD: %zu files taken from the overlay %s", n, g_overlay.c_str());
    }
    if (log_all()) SWV_LOG("DVD: indexed %zu entries below %s", g_fst.size(), g_root.c_str());
}

std::string rel_path_of(u32 e) {
    std::string r;
    while (e != 0) {
        r = r.empty() ? g_fst[e].lname : g_fst[e].lname + "/" + r;
        e = g_fst[e].parent;
    }
    return r;
}

/* Resolve a disc path to an entry number, -1 if absent. */
s32 resolve_locked(const char *path) {
    if (!path) return -1;
    std::vector<std::string> parts;
    if (path[0] != '/' && path[0] != '\\' && g_curDir != 0) {
        std::string cur = rel_path_of(g_curDir);
        size_t s = 0;
        while (s <= cur.size()) {
            size_t e = cur.find('/', s);
            if (e == std::string::npos) e = cur.size();
            if (e > s) parts.push_back(cur.substr(s, e - s));
            s = e + 1;
        }
    }
    std::string comp;
    for (const char *p = path;; ++p) {
        char c = *p;
        if (c == '/' || c == '\\' || c == 0) {
            if (comp == "..") {
                if (!parts.empty()) parts.pop_back();
            } else if (!comp.empty() && comp != ".") {
                parts.push_back(lower(comp));
            }
            comp.clear();
            if (!c) break;
        } else {
            comp += c;
        }
    }
    if (parts.empty()) return 0;
    std::string key;
    for (auto &s : parts) key += (key.empty() ? "" : "/") + s;
    auto it = g_byPath.find(key);
    return it == g_byPath.end() ? -1 : (s32)it->second;
}

void ensure_index() {
    std::lock_guard<std::mutex> l(g_idxM);
    if (g_fst.empty()) {
        if (!g_rootSet) {
            const char *e = getenv("SWV_DATA_ROOT");
            if (e) g_root = e;
            g_rootSet = true;
        }
        build_index_locked();
    }
}

FILE *file_for(u32 entry) {
    /* g_ioM held */
    for (auto &f : g_files)
        if (f.entry == entry) {
            f.lastUse = ++g_useClock;
            return f.f;
        }
    FILE *f = swvfs::open(swvfs::p(g_fst[entry].host), "rb");
    if (!f) return nullptr;
    if (g_files.size() >= 16) {
        auto lru = std::min_element(g_files.begin(), g_files.end(),
                                    [](const OpenFile &a, const OpenFile &b) { return a.lastUse < b.lastUse; });
        fclose(lru->f);
        g_files.erase(lru);
    }
    g_files.push_back(OpenFile{entry, f, ++g_useClock});
    return f;
}

/* The actual read. Returns the DVD result (bytes or -1). */
s32 host_read(u32 entry, u64 offset, void *addr, u32 length) {
    if (entry >= g_fst.size() || g_fst[entry].dir) return DVD_RESULT_FATAL_ERROR;
    const Entry &e = g_fst[entry];
    u64 avail = offset < e.size ? e.size - offset : 0;
    u32 n = (u32)std::min<u64>(avail, length);
    if (offset + length > e.size + 31) {
        SWV_LOG("DVD: read of %s at 0x%llx+0x%x runs %llu bytes past EOF (size 0x%llx); zero-filled", e.host.c_str(),
                (unsigned long long)offset, length, (unsigned long long)(offset + length - e.size),
                (unsigned long long)e.size);
    }
    if (n) {
        std::lock_guard<std::mutex> l(g_ioM);
        FILE *f = file_for(entry);
        if (!f) {
            SWV_LOG("DVD: cannot open %s", e.host.c_str());
            return DVD_RESULT_FATAL_ERROR;
        }
#ifdef _WIN32
        if (_fseeki64(f, (long long)offset, SEEK_SET) != 0) return DVD_RESULT_FATAL_ERROR;
#else
        if (fseeko(f, (off_t)offset, SEEK_SET) != 0) return DVD_RESULT_FATAL_ERROR;
#endif
        if (fread(addr, 1, n, f) != n) {
            SWV_LOG("DVD: short read of %s", e.host.c_str());
            return DVD_RESULT_FATAL_ERROR;
        }
    }
    if (n < length) memset((u8 *)addr + n, 0, length - n);
    return (s32)length;
}

/* interrupt-context completion */
void complete_irq(void *p) {
    Req *r = (Req *)p;
    DVDCommandBlock *cb = r->cb;
    s32 res = r->result;
    if (res == DVD_RESULT_CANCELED) {
        cb->state = DVD_STATE_CANCELED;
    } else if (res < 0) {
        cb->state = DVD_STATE_FATAL_ERROR;
    } else {
        cb->state = DVD_STATE_END;
        cb->transferredSize = (u32)res;
    }
    DVDFileInfo *fi = r->fi;
    DVDCBCallback cbcb = r->cbCallback;
    delete r;
    if (fi) {
        if (fi->callback) fi->callback(res, fi);
    } else if (cbcb) {
        cbcb(res, cb);
    }
}

void worker_main() {
    std::unique_lock<std::mutex> l(g_qM);
    for (;;) {
        g_qCv.wait(l, [] { return !g_queue.empty(); });
        Req *r = g_queue.front();
        g_queue.pop_front();
        g_current = r;
        r->cb->state = DVD_STATE_BUSY;
        l.unlock();
        s32 res = host_read(r->entry, r->offset, r->addr, r->length);
        l.lock();
        if (r->result != DVD_RESULT_CANCELED) r->result = res; /* DVDCancel during the read */
        g_current = nullptr;
        g_doneCv.notify_all();
        swv_irq_post(complete_irq, r);
    }
}

void ensure_worker() {
    std::lock_guard<std::mutex> l(g_qM);
    if (g_workerStarted) return;
    g_workerStarted = true;
    std::thread(worker_main).detach();
}

void log_lookup(const char *what, const char *path, s32 e) {
    if (e < 0) {
        SWV_LOG("DVD: %s(\"%s\"): not found", what, path ? path : "(null)");
    } else if (log_all()) {
        SWV_LOG("DVD: %s(\"%s\") -> %d %s", what, path, (int)e, g_fst[e].host.c_str());
    }
}

void init_fileinfo(DVDFileInfo *fi, u32 entry) {
    memset(&fi->cb, 0, sizeof fi->cb);
    fi->cb.state = DVD_STATE_END;
    fi->startAddr = entry;
    fi->length = (u32)g_fst[entry].size;
    fi->callback = nullptr;
}

/* Cancel helper: removes queued requests matching pred; returns how many. g_qM held. */
template <class P> int cancel_queued(P pred) {
    int n = 0;
    for (auto it = g_queue.begin(); it != g_queue.end();) {
        if (pred(*it)) {
            Req *r = *it;
            it = g_queue.erase(it);
            r->result = DVD_RESULT_CANCELED;
            swv_irq_post(complete_irq, r);
            ++n;
        } else {
            ++it;
        }
    }
    return n;
}

struct CancelAllCb { DVDCBCallback cb; DVDCommandBlock *blk; };
DVDCommandBlock g_cancelAllBlock;

} // namespace

extern "C" {

/* ---- contract: data root ------------------------------------------------- */
void swv_set_data_root(const char *path) {
    std::lock_guard<std::mutex> l(g_idxM);
    g_root = path ? path : "";
    g_rootSet = true;
    if (!g_fst.empty()) build_index_locked(); /* re-index if DVDInit already ran */
}
void swv_set_data_overlay(const char *path) {
    std::lock_guard<std::mutex> l(g_idxM);
    g_overlay = path ? path : "";
    if (!g_fst.empty()) build_index_locked();
}
const char *swv_data_root(void) {
    std::lock_guard<std::mutex> l(g_idxM);
    if (!g_rootSet) {
        const char *e = getenv("SWV_DATA_ROOT");
        if (e) g_root = e;
        g_rootSet = true;
    }
    return g_root.c_str();
}

void swv_dvd_set_log(int all) { g_logAll = all ? 1 : 0; }

int swv_dvd_resolve(const char *disc_path, char *host, size_t n) {
    ensure_index();
    std::lock_guard<std::mutex> l(g_idxM);
    s32 e = resolve_locked(disc_path);
    if (e <= 0 || g_fst[e].dir) return 0;
    if (host && n) snprintf(host, n, "%s", g_fst[e].host.c_str());
    return 1;
}
int swv_dvd_entry_host_path(int entry, char *host, size_t n) {
    ensure_index();
    std::lock_guard<std::mutex> l(g_idxM);
    if (entry < 0 || (size_t)entry >= g_fst.size()) return 0;
    if (host && n) snprintf(host, n, "%s", g_fst[entry].host.c_str());
    return 1;
}
int swv_dvd_entry_count(void) {
    std::lock_guard<std::mutex> l(g_idxM);
    return (int)g_fst.size();
}

/* ---- DVD API ------------------------------------------------------------- */
void DVDInit(void) {
    ensure_index();
    ensure_worker();
}

s32 DVDConvertPathToEntrynum(const char *path) {
    ensure_index();
    std::lock_guard<std::mutex> l(g_idxM);
    s32 e = resolve_locked(path);
    log_lookup("DVDConvertPathToEntrynum", path, e);
    return e;
}

BOOL DVDFastOpen(s32 entry, DVDFileInfo *fi) {
    ensure_index();
    std::lock_guard<std::mutex> l(g_idxM);
    if (entry < 0 || (size_t)entry >= g_fst.size() || g_fst[entry].dir) return 0;
    init_fileinfo(fi, (u32)entry);
    return 1;
}

BOOL DVDOpen(const char *path, DVDFileInfo *fi) {
    ensure_index();
    std::lock_guard<std::mutex> l(g_idxM);
    s32 e = resolve_locked(path);
    log_lookup("DVDOpen", path, e);
    if (e < 0 || g_fst[e].dir) return 0;
    init_fileinfo(fi, (u32)e);
    return 1;
}

BOOL DVDClose(DVDFileInfo *fi) {
    (void)fi;
    return 1;
}

BOOL DVDReadAsyncPrio(DVDFileInfo *fi, void *addr, s32 length, s32 offset, DVDCallback cb, s32 prio) {
    (void)prio;
    ensure_worker();
    swv_sched_check();
    if (fi->startAddr >= g_fst.size()) return 0;
    Req *r = new Req{&fi->cb, fi, nullptr, fi->startAddr, (u64)(u32)offset, addr, (u32)length, 0};
    fi->callback = cb;
    fi->cb.command = 1; /* READ */
    fi->cb.offset = (u32)offset;
    fi->cb.length = (u32)length;
    fi->cb.addr = addr;
    fi->cb.transferredSize = 0;
    {
        std::lock_guard<std::mutex> l(g_qM);
        fi->cb.state = DVD_STATE_WAITING;
        g_queue.push_back(r);
    }
    g_qCv.notify_one();
    return 1;
}

s32 DVDReadPrio(DVDFileInfo *fi, void *addr, s32 length, s32 offset, s32 prio) {
    (void)prio;
    if (fi->startAddr >= g_fst.size()) return DVD_RESULT_FATAL_ERROR;
    fi->cb.command = 1;
    fi->cb.offset = (u32)offset;
    fi->cb.length = (u32)length;
    fi->cb.addr = addr;
    fi->cb.transferredSize = 0;
    fi->cb.state = DVD_STATE_BUSY;
    {
        std::lock_guard<std::mutex> l(g_qM);
        g_syncReads.push_back(&fi->cb);
    }
    swv_sched_leave(); /* a synchronous read is a scheduling point */
    s32 res = host_read(fi->startAddr, (u64)(u32)offset, addr, (u32)length);
    {
        std::lock_guard<std::mutex> l(g_qM);
        g_syncReads.erase(std::find(g_syncReads.begin(), g_syncReads.end(), &fi->cb));
    }
    g_doneCv.notify_all();
    swv_sched_enter();
    fi->cb.state = res < 0 ? DVD_STATE_FATAL_ERROR : DVD_STATE_END;
    if (res >= 0) fi->cb.transferredSize = (u32)res;
    return res;
}

/* GameCube-style names */
BOOL DVDReadAsync(DVDFileInfo *fi, void *addr, s32 length, s32 offset, DVDCallback cb) {
    return DVDReadAsyncPrio(fi, addr, length, offset, cb, 2);
}
s32 DVDRead(DVDFileInfo *fi, void *addr, s32 length, s32 offset) { return DVDReadPrio(fi, addr, length, offset, 2); }

s32 DVDGetCommandBlockStatus(const DVDCommandBlock *cb) {
    std::lock_guard<std::mutex> l(g_qM);
    return cb->state;
}
s32 DVDGetFileInfoStatus(const DVDFileInfo *fi) { return DVDGetCommandBlockStatus(&fi->cb); }
u32 DVDGetTransferredSize(DVDFileInfo *fi) { return fi->cb.transferredSize; }

s32 DVDGetDriveStatus(void) {
    std::lock_guard<std::mutex> l(g_qM);
    return (busy_with(nullptr) || !g_queue.empty()) ? DVD_STATE_BUSY : DVD_STATE_END;
}

BOOL DVDCancelAsync(DVDCommandBlock *cb, DVDCBCallback cancelCb) {
    {
        std::lock_guard<std::mutex> l(g_qM);
        cancel_queued([cb](Req *r) { return r->cb == cb; });
        if (g_current && g_current->cb == cb) g_current->result = DVD_RESULT_CANCELED;
    }
    if (cancelCb) {
        struct C { DVDCBCallback f; DVDCommandBlock *b; };
        swv_irq_post([](void *p) { C c = *(C *)p; delete (C *)p; c.f(0, c.b); }, new C{cancelCb, cb});
    }
    swv_sched_check();
    return 1;
}

s32 DVDCancel(DVDCommandBlock *cb) {
    std::unique_lock<std::mutex> l(g_qM);
    cancel_queued([cb](Req *r) { return r->cb == cb; });
    if (g_current && g_current->cb == cb) g_current->result = DVD_RESULT_CANCELED;
    wait_not_busy(l, cb);
    l.unlock();
    swv_sched_check();
    return 0;
}

BOOL DVDCancelAllAsync(DVDCBCallback cb) {
    {
        std::lock_guard<std::mutex> l(g_qM);
        cancel_queued([](Req *) { return true; });
        if (g_current) g_current->result = DVD_RESULT_CANCELED;
    }
    if (cb) swv_irq_post([](void *p) { ((DVDCBCallback)p)(0, &g_cancelAllBlock); }, (void *)cb);
    swv_sched_check();
    return 1;
}

s32 DVDCancelAll(void) {
    std::unique_lock<std::mutex> l(g_qM);
    cancel_queued([](Req *) { return true; });
    if (g_current) g_current->result = DVD_RESULT_CANCELED;
    wait_not_busy(l, nullptr);
    l.unlock();
    swv_sched_check();
    return 0;
}

/* ---- directories ---------------------------------------------------------- */
BOOL DVDEntrynumIsDir(s32 entry) {
    std::lock_guard<std::mutex> l(g_idxM);
    return entry >= 0 && (size_t)entry < g_fst.size() && g_fst[entry].dir;
}

BOOL DVDFastOpenDir(s32 entry, DVDDir *dir) {
    ensure_index();
    std::lock_guard<std::mutex> l(g_idxM);
    if (entry < 0 || (size_t)entry >= g_fst.size() || !g_fst[entry].dir) return 0;
    dir->entryNum = (u32)entry;
    dir->location = (u32)entry + 1;
    dir->next = g_fst[entry].next;
    return 1;
}

BOOL DVDOpenDir(const char *path, DVDDir *dir) {
    s32 e = DVDConvertPathToEntrynum(path);
    return e >= 0 && DVDFastOpenDir(e, dir);
}

BOOL DVDReadDir(DVDDir *dir, DVDDirEntry *de) {
    std::lock_guard<std::mutex> l(g_idxM);
    u32 loc = dir->location;
    if (loc <= dir->entryNum || loc >= dir->next || loc >= g_fst.size()) return 0;
    de->entryNum = loc;
    de->isDir = g_fst[loc].dir;
    de->name = (char *)g_fst[loc].name.c_str();
    dir->location = g_fst[loc].dir ? g_fst[loc].next : loc + 1;
    return 1;
}

BOOL DVDCloseDir(DVDDir *dir) {
    (void)dir;
    return 1;
}
void DVDRewindDir(DVDDir *dir) { dir->location = dir->entryNum + 1; }

BOOL DVDChangeDir(const char *path) {
    s32 e = DVDConvertPathToEntrynum(path);
    std::lock_guard<std::mutex> l(g_idxM);
    if (e < 0 || !g_fst[e].dir) return 0;
    g_curDir = (u32)e;
    return 1;
}

BOOL DVDConvertEntrynumToPath(s32 entry, char *path, u32 maxlen) {
    std::lock_guard<std::mutex> l(g_idxM);
    if (entry < 0 || (size_t)entry >= g_fst.size() || !maxlen) return 0;
    std::string r;
    for (u32 e = (u32)entry; e != 0; e = g_fst[e].parent) r = "/" + g_fst[e].name + r;
    if (r.empty() || g_fst[entry].dir) r += "/";
    snprintf(path, maxlen, "%s", r.c_str());
    return r.size() < maxlen;
}

BOOL DVDGetCurrentDir(char *path, u32 maxlen) { return DVDConvertEntrynumToPath((s32)g_curDir, path, maxlen); }

/* ---- drive -------------------------------------------------------------- */
DVDDiskID *DVDGetCurrentDiskID(void) { return &g_diskId; }
BOOL DVDCheckDisk(void) { return 1; }
BOOL DVDResetRequired(void) { return 0; }
void DVDReset(void) {}
void DVDPause(void) {}
void DVDResume(void) {}
void DVDSetAutoFatalMessaging(BOOL) {}
void DVDSetAutoInvalidation(BOOL) {}
BOOL DVDCompareDiskID(const DVDDiskID *a, const DVDDiskID *b) {
    return memcmp(a->gameName, b->gameName, 4) == 0 && memcmp(a->company, b->company, 2) == 0;
}

} // extern "C"

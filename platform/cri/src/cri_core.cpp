// Core services: logging, path resolution, host files, the server thread, timing.
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>

#include "swv/u8path.h"
#include <thread>
#include <unordered_map>

#include "cri_internal.h"

namespace fs = std::filesystem;

namespace swvcri {

// ----------------------------------------------------------------------------------------- log
static void (*g_log_fn)(const char*) = nullptr;
void (*g_err_fn)(void* obj, const char* msg) = nullptr;  // set by ADXM_SetCbErr (adxm.cpp)
void* g_err_obj = nullptr;

void log(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_log_fn) g_log_fn(buf);
    else fprintf(stderr, "[cri] %s\n", buf);
}

void report_error(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_log_fn) g_log_fn(buf);
    else fprintf(stderr, "[cri] error: %s\n", buf);
    if (g_err_fn) g_err_fn(g_err_obj, buf);
}

static double (*g_time_fn)(void) = nullptr;
double now_seconds() {
    if (g_time_fn) return g_time_fn();
    using namespace std::chrono;
    static const steady_clock::time_point t0 = steady_clock::now();
    return duration<double>(steady_clock::now() - t0).count();
}

// --------------------------------------------------------------------------------------- paths
static std::mutex g_path_m;
static std::string g_root;
static bool g_root_set = false;
static std::unordered_map<std::string, std::string> g_path_cache;

static const std::string& root_locked() {
    if (!g_root_set) {
        g_root = swv::upath::env("SWV_DISC_ROOT");
        if (g_root.empty()) g_root = ".";
        g_root_set = true;
    }
    return g_root;
}

static std::string normalize(const char* p) {
    std::string s(p ? p : "");
    // device prefix ("cdrom:", "gc:", ...): a colon before the first separator, longer than a drive letter
    size_t colon = s.find(':');
    size_t sep = s.find_first_of("/\\");
    if (colon != std::string::npos && (sep == std::string::npos || colon < sep) && colon != 1) s.erase(0, colon + 1);
    for (char& c : s)
        if (c == '\\') c = '/';
    while (!s.empty() && s[0] == '/') s.erase(0, 1);
    // collapse "//" and "./"
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '/' && !out.empty() && out.back() == '/') continue;
        out += s[i];
    }
    while (out.size() >= 2 && out[0] == '.' && out[1] == '/') out.erase(0, 2);
    return out;
}

static bool ieq(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    return true;
}

static std::string g_overlay;  // swv_cri_set_overlay_root: looked at before the root ("" = none)

// One tree: the exact path, else a case-insensitive walk.
static bool resolve_in(const std::string& root, const std::string& rel, std::string& host) {
    std::error_code ec;
    // UTF-8 names throughout (swv/u8path.h: the data folder may be below a user name outside the ANSI code page)
    fs::path direct = swv::upath::path(root + "/" + rel);
    if (fs::is_regular_file(direct, ec)) {
        host = swv::upath::str(direct);
        return true;
    }
    fs::path cur = swv::upath::path(root);
    size_t start = 0;
    while (start <= rel.size()) {
        size_t end = rel.find('/', start);
        std::string comp = rel.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!comp.empty()) {
            fs::path exact = cur / swv::upath::path(comp);
            if (fs::exists(exact, ec)) cur = exact;
            else {
                bool found = false;
                for (auto& de : fs::directory_iterator(cur, ec)) {
                    if (ieq(swv::upath::str(de.path().filename()), comp)) {
                        cur = de.path();
                        found = true;
                        break;
                    }
                }
                if (!found) return false;
            }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (!fs::is_regular_file(cur, ec)) return false;
    host = swv::upath::str(cur);
    return true;
}

bool resolve_path(const char* cri_path, std::string& host) {
    std::string rel = normalize(cri_path);
    if (rel.empty()) return false;
    std::lock_guard<std::mutex> lk(g_path_m);
    auto it = g_path_cache.find(rel);
    if (it != g_path_cache.end()) {
        host = it->second;
        return true;
    }
    const std::string& root = root_locked();
    if (!g_overlay.empty() && resolve_in(g_overlay, rel, host)) {
        if (const char* tr = getenv("SWV_CRI_LOG"); tr && *tr == '1') log("from the overlay: %s", rel.c_str());
        g_path_cache[rel] = host;
        return true;
    }
    if (resolve_in(root, rel, host)) {
        g_path_cache[rel] = host;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------- File
bool File::open(const std::string& host_path) {
    close();
    fp_ = swv::upath::fopen(host_path, "rb");
    if (!fp_) return false;
#if defined(_WIN32)
    _fseeki64(fp_, 0, SEEK_END);
    size_ = _ftelli64(fp_);
#else
    fseeko(fp_, 0, SEEK_END);
    size_ = (int64_t)ftello(fp_);
#endif
    pos_ = -1;
    // A chunk file whose chunk alignment a data mod has broken is served repaired (chunk_repair.cpp). Only
    // files whose size is not a multiple of 16 are looked at; no intact chunk file of the game is one.
    if (size_ % 16 != 0 && size_ >= 32 && size_ <= (64 << 20)) {
        uint8_t head[16];
        rewind(fp_);
        if (fread(head, 1, sizeof head, fp_) == sizeof head && chunk_repair_candidate(head, sizeof head, (uint64_t)size_)) {
            std::vector<uint8_t> raw((size_t)size_), fixed;
            unsigned pads = 0;
            rewind(fp_);
            if (fread(raw.data(), 1, raw.size(), fp_) == raw.size() && chunk_repair(raw.data(), raw.size(), fixed, &pads)) {
                static std::mutex logM;
                static std::vector<std::string> logged;
                {
                    std::lock_guard<std::mutex> lk(logM);
                    if (std::find(logged.begin(), logged.end(), host_path) == logged.end()) {
                        logged.push_back(host_path);
                        log("%s: chunk alignment repaired (%u unpadded text table%s, 0x%zx -> 0x%zx bytes)",
                            host_path.c_str(), pads, pads == 1 ? "" : "s", raw.size(), fixed.size());
                    }
                }
                mem_.swap(fixed);
                repaired_ = true;
                size_ = (int64_t)mem_.size();
            }
        }
    }
    return true;
}

void File::close() {
    if (fp_) fclose(fp_);
    fp_ = nullptr;
    size_ = 0;
    repaired_ = false;
    std::vector<uint8_t>().swap(mem_);
}

size_t File::read_at(int64_t off, void* buf, size_t n) {
    std::lock_guard<std::mutex> lk(m_);
    if (!fp_ || off < 0 || off >= size_) return 0;
    if (repaired_) {
        size_t r = (size_t)std::min<int64_t>((int64_t)n, size_ - off);
        memcpy(buf, mem_.data() + off, r);
        return r;
    }
    if (pos_ != off) {
#if defined(_WIN32)
        if (_fseeki64(fp_, off, SEEK_SET) != 0) return 0;
#else
        if (fseeko(fp_, (off_t)off, SEEK_SET) != 0) return 0;
#endif
    }
    size_t r = fread(buf, 1, n, fp_);
    pos_ = off + (int64_t)r;
    return r;
}

bool open_range_fname(const char* cri_path, FileRange& out) {
    std::string host;
    if (!resolve_path(cri_path, host)) return false;
    auto f = std::make_shared<File>();
    if (!f->open(host)) return false;
    out.file = f;
    out.offset = 0;
    out.length = f->size();
    return true;
}

// -------------------------------------------------------------------------------------- server
static std::recursive_mutex g_svm;
static std::mutex g_reg_m;
static std::vector<std::weak_ptr<Servable>> g_servables;
static std::mutex g_wake_m;
static std::condition_variable g_wake_cv;
static bool g_wake = false;
static std::thread g_thread;
static std::atomic<bool> g_thread_run{false};
static std::atomic<bool> g_threaded{true};
static std::mutex g_thread_m;

std::recursive_mutex& svm_lock() { return g_svm; }

static void default_vsync() { std::this_thread::sleep_for(std::chrono::microseconds(16667)); }
void (*g_vsync_fn)(void) = default_vsync;

void server_add(const std::shared_ptr<Servable>& s) {
    {
        std::lock_guard<std::mutex> lk(g_reg_m);
        g_servables.push_back(s);
    }
    server_ensure_started();
    server_wake();
}

void server_remove(Servable* s) {
    std::lock_guard<std::mutex> lk(g_reg_m);
    for (size_t i = 0; i < g_servables.size(); i++) {
        auto sp = g_servables[i].lock();
        if (!sp || sp.get() == s) {
            g_servables.erase(g_servables.begin() + (ptrdiff_t)i);
            i--;
        }
    }
}

void server_wake() {
    std::lock_guard<std::mutex> lk(g_wake_m);
    g_wake = true;
    g_wake_cv.notify_one();
}

static void server_pass() {
    std::vector<std::shared_ptr<Servable>> list;
    {
        std::lock_guard<std::mutex> lk(g_reg_m);
        for (size_t i = 0; i < g_servables.size(); i++) {
            auto sp = g_servables[i].lock();
            if (sp) list.push_back(std::move(sp));
            else {
                g_servables.erase(g_servables.begin() + (ptrdiff_t)i);
                i--;
            }
        }
    }
    std::lock_guard<std::recursive_mutex> lk(g_svm);
    mixer_idle_drain();
    for (auto& s : list) s->serve();
}

static void server_main() {
    while (g_thread_run.load()) {
        server_pass();
        std::unique_lock<std::mutex> lk(g_wake_m);
        g_wake_cv.wait_for(lk, std::chrono::milliseconds(4), [] { return g_wake || !g_thread_run.load(); });
        g_wake = false;
    }
}

bool server_threaded() { return g_threaded.load(); }

void server_ensure_started() {
    if (!g_threaded.load()) return;
    std::lock_guard<std::mutex> lk(g_thread_m);
    if (g_thread_run.load()) return;
    g_thread_run = true;
    g_thread = std::thread(server_main);
}

}  // namespace swvcri

using namespace swvcri;

extern "C" {

void swv_cri_set_root(const char* host_dir) {
    std::lock_guard<std::mutex> lk(g_path_m);
    g_root = host_dir ? host_dir : ".";
    g_root_set = true;
    g_path_cache.clear();
}

void swv_cri_set_overlay_root(const char* host_dir) {
    std::lock_guard<std::mutex> lk(g_path_m);
    g_overlay = host_dir ? host_dir : "";
    g_path_cache.clear();
}

const char* swv_cri_get_root(void) {
    std::lock_guard<std::mutex> lk(g_path_m);
    return root_locked().c_str();
}

int swv_cri_resolve_path(const char* cri_path, char* out, int out_size) {
    std::string h;
    if (!resolve_path(cri_path, h)) return 0;
    if (out && out_size > 0) {
        strncpy(out, h.c_str(), (size_t)out_size - 1);
        out[out_size - 1] = 0;
    }
    return 1;
}

void swv_cri_set_threaded(int on) { g_threaded = on != 0; }

void swv_cri_server_exec(void) { server_pass(); }

void swv_cri_server_stop(void) {
    std::lock_guard<std::mutex> lk(g_thread_m);
    if (!g_thread_run.load()) return;
    g_thread_run = false;
    server_wake();
    if (g_thread.joinable()) g_thread.join();
}

void swv_cri_set_vsync_func(void (*fn)(void)) { g_vsync_fn = fn ? fn : default_vsync; }
void swv_cri_set_log_func(void (*fn)(const char*)) { g_log_fn = fn; }
void swv_cri_set_time_func(double (*fn)(void)) { g_time_fn = fn; }

}  // extern "C"

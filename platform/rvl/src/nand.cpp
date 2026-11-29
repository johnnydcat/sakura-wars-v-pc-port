/* NAND over a per-user save directory (platform_spec §7), and the per-user
 * folder that holds it (swv_user_dir: docs/options.md, "Where the game keeps
 * things").
 *
 * The title's home dir (/title/00010000/53414b45/data) maps to <root>/, so the
 * game's files keep their names (savefile.dat, banner.bin); /tmp maps to
 * <root>/tmp/ (emptied by NANDInit, as the Wii clears /tmp at boot) and any
 * other absolute path to <root>/nand/<path>.
 *
 * Every operation completes synchronously on the caller; the ...Async forms
 * then queue their callback as an interrupt (the game resets its done flag
 * before each request, so completion before the call returns is fine). */
#include "rvl_internal.h"
#include "fs_util.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

const char kHomeDir[] = "/title/00010000/53414b45/data"; /* title id "SAKE" */

std::mutex g_m;
std::string g_user;        /* the per-user folder (UTF-8); "" until first asked for */
std::string g_root;        /* the save folder (UTF-8) */
bool g_rootDefault = false; /* g_root is <user>/save (neither --save nor SWV_SAVE_DIR) */
std::string g_cwd = kHomeDir;
bool g_inited = false;
std::vector<FILE *> g_fds; /* fileDescriptor = index + 1 */

#ifdef _WIN32
const char kSep[] = "\\";
#else
const char kSep[] = "/";
#endif

/* An environment variable as UTF-8 ("" if unset or empty). Windows: from the
 * process environment block (GetEnvironmentVariableW), so that a user name
 * outside the ANSI code page survives; the CRT's _wgetenv is no good in a
 * program with a narrow main, as it converts the ANSI copy back. */
std::string env_u8(const char *name) {
#ifdef _WIN32
    std::wstring w(name, name + strlen(name));
    std::wstring v(32768, L'\0');
    const DWORD n = GetEnvironmentVariableW(w.c_str(), v.data(), (DWORD)v.size());
    if (n == 0 || n >= v.size()) return std::string();
    v.resize(n);
    return swvfs::s(fs::path(v));
#else
    const char *v = getenv(name);
    return v && *v ? std::string(v) : std::string();
#endif
}

/* SWV_USER_DIR, else %APPDATA%\SakuraWarsV (Windows), $XDG_DATA_HOME/SakuraWarsV,
 * ~/.local/share/SakuraWarsV (Linux). Everything per-user is in sub-folders. */
std::string default_user_dir() {
    if (std::string e = env_u8("SWV_USER_DIR"); !e.empty()) return e;
#ifdef _WIN32
    if (std::string a = env_u8("APPDATA"); !a.empty()) return a + "\\SakuraWarsV";
#else
    if (std::string x = env_u8("XDG_DATA_HOME"); !x.empty()) return x + "/SakuraWarsV";
    if (std::string h = env_u8("HOME"); !h.empty()) return h + "/.local/share/SakuraWarsV";
#endif
    return "SakuraWarsV";
}

const std::string &user_locked() {
    if (g_user.empty()) g_user = default_user_dir();
    return g_user;
}

std::string default_root() {
    if (std::string e = env_u8("SWV_SAVE_DIR"); !e.empty()) return e;
    g_rootDefault = true;
    return user_locked() + kSep + "save";
}

void ensure_root_locked() {
    if (g_root.empty()) g_root = default_root();
    std::error_code ec;
    static bool checked = false;
    if (!checked) {
        checked = true;
        /* the layout before session 24 kept the save directly in the per-user
         * folder: say once that it is not read (nothing is moved or deleted) */
        fs::path old = swvfs::p(user_locked()) / "savefile.dat";
        if (g_rootDefault && !fs::exists(swvfs::p(g_root), ec) && fs::is_regular_file(old, ec))
            SWV_LOG("NAND: saves are read from %s now; %s (the old place) is not used: move savefile.dat and "
                    "banner.bin into %s to keep that save", g_root.c_str(), swvfs::s(old).c_str(), g_root.c_str());
    }
    fs::create_directories(swvfs::p(g_root), ec);
    fs::create_directories(swvfs::p(g_root) / "tmp", ec);
}

/* Normalize a NAND path against the current dir; "" on overflow/invalid. */
std::string nand_abs(const char *path) {
    std::string in = path ? path : "";
    std::string full = (!in.empty() && in[0] == '/') ? in : g_cwd + "/" + in;
    std::vector<std::string> parts;
    size_t s = 0;
    while (s <= full.size()) {
        size_t e = full.find('/', s);
        if (e == std::string::npos) e = full.size();
        std::string c = full.substr(s, e - s);
        if (c == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!c.empty() && c != ".") {
            parts.push_back(c);
        }
        s = e + 1;
    }
    std::string r;
    for (auto &p : parts) r += "/" + p;
    return r.empty() ? "/" : r;
}

fs::path host_of(const std::string &abs) {
    ensure_root_locked();
    fs::path root = swvfs::p(g_root);
    std::string home = kHomeDir;
    if (abs == home) return root;
    if (abs.compare(0, home.size() + 1, home + "/") == 0) return root / swvfs::p(abs.substr(home.size() + 1));
    if (abs == "/tmp") return root / "tmp";
    if (abs.compare(0, 5, "/tmp/") == 0) return root / "tmp" / swvfs::p(abs.substr(5));
    return root / "nand" / swvfs::p(abs.substr(1));
}

FILE *fd_file(const NANDFileInfo *info) {
    if (!info) return nullptr;
    s32 fd = info->fileDescriptor;
    if (fd <= 0 || (size_t)fd > g_fds.size()) return nullptr;
    return g_fds[fd - 1];
}

/* ---- operations (g_m held), return NAND results ------------------------- */
s32 op_open(const char *path, NANDFileInfo *info, u8 mode) {
    fs::path p = host_of(nand_abs(path));
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return NAND_RESULT_NOEXISTS;
    const char *m = mode == 1 ? "rb" : "r+b"; /* NAND open never creates or truncates */
    FILE *f = swvfs::open(p, m);
    if (!f) return NAND_RESULT_ACCESS;
    size_t slot = 0;
    while (slot < g_fds.size() && g_fds[slot]) ++slot;
    if (slot == g_fds.size()) g_fds.push_back(nullptr);
    g_fds[slot] = f;
    memset(info, 0, sizeof *info);
    info->fileDescriptor = (s32)slot + 1;
    info->origFd = -1;
    snprintf(info->origPath, sizeof info->origPath, "%s", nand_abs(path).c_str());
    info->accType = mode;
    info->stage = 2;
    return NAND_RESULT_OK;
}

s32 op_close(NANDFileInfo *info) {
    FILE *f = fd_file(info);
    if (!f) return NAND_RESULT_INVALID;
    fclose(f);
    g_fds[info->fileDescriptor - 1] = nullptr;
    info->fileDescriptor = -1;
    info->stage = 0;
    return NAND_RESULT_OK;
}

s32 op_read(NANDFileInfo *info, void *buf, u32 len) {
    FILE *f = fd_file(info);
    if (!f) return NAND_RESULT_INVALID;
    if (info->accType == 2) return NAND_RESULT_ACCESS;
    return (s32)fread(buf, 1, len, f);
}

s32 op_write(NANDFileInfo *info, const void *buf, u32 len) {
    FILE *f = fd_file(info);
    if (!f) return NAND_RESULT_INVALID;
    if (info->accType == 1) return NAND_RESULT_ACCESS;
    size_t n = fwrite(buf, 1, len, f);
    fflush(f);
    return n == len ? (s32)n : NAND_RESULT_UNKNOWN;
}

s32 op_seek(NANDFileInfo *info, s32 off, s32 whence) {
    FILE *f = fd_file(info);
    if (!f) return NAND_RESULT_INVALID;
    int w = whence == 0 ? SEEK_SET : whence == 1 ? SEEK_CUR : SEEK_END;
    if (fseek(f, off, w) != 0) return NAND_RESULT_INVALID;
    return (s32)ftell(f);
}

s32 op_length(NANDFileInfo *info, u32 *len) {
    FILE *f = fd_file(info);
    if (!f) return NAND_RESULT_INVALID;
    long cur = ftell(f);
    fseek(f, 0, SEEK_END);
    long end = ftell(f);
    fseek(f, cur, SEEK_SET);
    if (len) *len = (u32)end;
    return NAND_RESULT_OK;
}

s32 op_create(const char *path, bool dir) {
    fs::path p = host_of(nand_abs(path));
    std::error_code ec;
    if (fs::exists(p, ec)) return NAND_RESULT_EXISTS;
    if (!fs::is_directory(p.parent_path(), ec)) {
        /* the home dir and /tmp always exist; nested user dirs must be created first */
        if (p.parent_path() != swvfs::p(g_root) && p.parent_path() != swvfs::p(g_root) / "tmp")
            return NAND_RESULT_NOEXISTS;
        fs::create_directories(p.parent_path(), ec);
    }
    if (dir) return fs::create_directory(p, ec) ? NAND_RESULT_OK : NAND_RESULT_ACCESS;
    FILE *f = swvfs::open(p, "wb");
    if (!f) return NAND_RESULT_ACCESS;
    fclose(f);
    return NAND_RESULT_OK;
}

s32 op_delete(const char *path) {
    fs::path p = host_of(nand_abs(path));
    std::error_code ec;
    if (!fs::exists(p, ec)) return NAND_RESULT_NOEXISTS;
    fs::remove_all(p, ec);
    return ec ? NAND_RESULT_ACCESS : NAND_RESULT_OK;
}

s32 op_move(const char *path, const char *destDir) {
    fs::path src = host_of(nand_abs(path));
    std::error_code ec;
    if (!fs::exists(src, ec)) return NAND_RESULT_NOEXISTS;
    fs::path dd = host_of(nand_abs(destDir));
    if (!fs::is_directory(dd, ec)) return NAND_RESULT_NOEXISTS;
    fs::path dst = dd / src.filename();
    if (fs::exists(dst, ec)) {
        if (fs::equivalent(src, dst, ec)) return NAND_RESULT_OK;
        fs::remove_all(dst, ec); /* replace, as the atomic-save pattern expects */
    }
    fs::rename(src, dst, ec);
    return ec ? NAND_RESULT_ACCESS : NAND_RESULT_OK;
}

s32 op_status(const char *path, NANDStatus *st) {
    fs::path p = host_of(nand_abs(path));
    std::error_code ec;
    if (!fs::exists(p, ec)) return NAND_RESULT_NOEXISTS;
    if (st) {
        st->ownerId = 0x1000;
        st->groupId = 0x4E53; /* maker "NS" */
        st->attribute = 0;
        st->permission = 0x30 | 0x0C | 0x03; /* owner/group/other read-write */
    }
    return NAND_RESULT_OK;
}

void post_cb(NANDCallback cb, s32 result, NANDCommandBlock *block) {
    if (block) block->callback = cb;
    if (!cb) return;
    struct C { NANDCallback cb; s32 res; NANDCommandBlock *blk; };
    swv_irq_post([](void *p) { C c = *(C *)p; delete (C *)p; c.cb(c.res, c.blk); }, new C{cb, result, block});
    swv_sched_check();
}

#define NAND_SYNC(expr)                     \
    do {                                    \
        std::lock_guard<std::mutex> l(g_m); \
        return (expr);                      \
    } while (0)
#define NAND_ASYNC(expr)                        \
    do {                                        \
        s32 r_;                                 \
        {                                       \
            std::lock_guard<std::mutex> l(g_m); \
            r_ = (expr);                        \
        }                                       \
        post_cb(cb, r_, block);                 \
        return NAND_RESULT_OK;                  \
    } while (0)

} // namespace

extern "C" {

void swv_nand_set_root(const char *path) {
    std::lock_guard<std::mutex> l(g_m);
    g_root = path ? path : "";
    g_rootDefault = false;
}
void swv_user_set_dir(const char *path) {
    std::lock_guard<std::mutex> l(g_m);
    g_user = path ? path : "";
}
const char *swv_user_dir(void) {
    std::lock_guard<std::mutex> l(g_m);
    return user_locked().c_str();
}
size_t swv_user_subdir(const char *name, char *out, size_t n) {
    std::string d;
    {
        std::lock_guard<std::mutex> l(g_m);
        d = user_locked() + kSep + (name ? name : "");
    }
    std::error_code ec;
    fs::create_directories(swvfs::p(d), ec);
    if (out && n) snprintf(out, n, "%s", d.c_str());
    return d.size();
}
const char *swv_nand_root(void) {
    std::lock_guard<std::mutex> l(g_m);
    if (g_root.empty()) g_root = default_root();
    return g_root.c_str();
}

s32 NANDInit(void) {
    std::lock_guard<std::mutex> l(g_m);
    ensure_root_locked();
    if (!g_inited) {
        g_inited = true;
        std::error_code ec;
        fs::path tmp = swvfs::p(g_root) / "tmp";
        for (auto it = fs::directory_iterator(tmp, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::error_code ec2;
            fs::remove_all(it->path(), ec2);
        }
        g_cwd = kHomeDir;
    }
    return NAND_RESULT_OK;
}

s32 NANDGetHomeDir(char *path) {
    strcpy(path, kHomeDir);
    return NAND_RESULT_OK;
}
s32 NANDGetCurrentDir(char *path) {
    std::lock_guard<std::mutex> l(g_m);
    snprintf(path, NAND_MAX_PATH, "%s", g_cwd.c_str());
    return NAND_RESULT_OK;
}
s32 NANDChangeDir(const char *path) {
    std::lock_guard<std::mutex> l(g_m);
    std::string a = nand_abs(path);
    std::error_code ec;
    if (!fs::is_directory(host_of(a), ec)) return NAND_RESULT_NOEXISTS;
    g_cwd = a;
    return NAND_RESULT_OK;
}

/* synchronous */
s32 NANDOpen(const char *path, NANDFileInfo *info, u8 mode) { NAND_SYNC(op_open(path, info, mode)); }
s32 NANDClose(NANDFileInfo *info) { NAND_SYNC(op_close(info)); }
s32 NANDRead(NANDFileInfo *info, void *buf, u32 len) { NAND_SYNC(op_read(info, buf, len)); }
s32 NANDWrite(NANDFileInfo *info, const void *buf, u32 len) { NAND_SYNC(op_write(info, buf, len)); }
s32 NANDSeek(NANDFileInfo *info, s32 off, s32 whence) { NAND_SYNC(op_seek(info, off, whence)); }
s32 NANDGetLength(NANDFileInfo *info, u32 *len) { NAND_SYNC(op_length(info, len)); }
s32 NANDCreate(const char *path, u8 perm, u8 attr) { (void)perm; (void)attr; NAND_SYNC(op_create(path, false)); }
s32 NANDCreateDir(const char *path, u8 perm, u8 attr) { (void)perm; (void)attr; NAND_SYNC(op_create(path, true)); }
s32 NANDDelete(const char *path) { NAND_SYNC(op_delete(path)); }
s32 NANDMove(const char *path, const char *destDir) { NAND_SYNC(op_move(path, destDir)); }
s32 NANDGetStatus(const char *path, NANDStatus *st) { NAND_SYNC(op_status(path, st)); }
s32 NANDCheck(u32 blocks, u32 inodes, u32 *answer) {
    (void)blocks;
    (void)inodes;
    if (answer) *answer = 0; /* enough space */
    return NAND_RESULT_OK;
}
s32 NANDGetType(const char *path, u8 *type) {
    std::lock_guard<std::mutex> l(g_m);
    std::error_code ec;
    fs::path p = host_of(nand_abs(path));
    if (!fs::exists(p, ec)) return NAND_RESULT_NOEXISTS;
    if (type) *type = fs::is_directory(p, ec) ? 2 : 1;
    return NAND_RESULT_OK;
}

/* asynchronous: complete now, callback as an interrupt */
s32 NANDOpenAsync(const char *path, NANDFileInfo *info, u8 mode, NANDCallback cb, NANDCommandBlock *block) {
    NAND_ASYNC(op_open(path, info, mode));
}
s32 NANDCloseAsync(NANDFileInfo *info, NANDCallback cb, NANDCommandBlock *block) { NAND_ASYNC(op_close(info)); }
s32 NANDReadAsync(NANDFileInfo *info, void *buf, u32 len, NANDCallback cb, NANDCommandBlock *block) {
    NAND_ASYNC(op_read(info, buf, len));
}
s32 NANDWriteAsync(NANDFileInfo *info, const void *buf, u32 len, NANDCallback cb, NANDCommandBlock *block) {
    NAND_ASYNC(op_write(info, buf, len));
}
s32 NANDSeekAsync(NANDFileInfo *info, s32 off, s32 whence, NANDCallback cb, NANDCommandBlock *block) {
    NAND_ASYNC(op_seek(info, off, whence));
}
s32 NANDGetLengthAsync(NANDFileInfo *info, u32 *len, NANDCallback cb, NANDCommandBlock *block) {
    NAND_ASYNC(op_length(info, len));
}
s32 NANDCreateAsync(const char *path, u8 perm, u8 attr, NANDCallback cb, NANDCommandBlock *block) {
    (void)perm;
    (void)attr;
    NAND_ASYNC(op_create(path, false));
}
s32 NANDCreateDirAsync(const char *path, u8 perm, u8 attr, NANDCallback cb, NANDCommandBlock *block) {
    (void)perm;
    (void)attr;
    NAND_ASYNC(op_create(path, true));
}
s32 NANDDeleteAsync(const char *path, NANDCallback cb, NANDCommandBlock *block) { NAND_ASYNC(op_delete(path)); }
s32 NANDMoveAsync(const char *path, const char *destDir, NANDCallback cb, NANDCommandBlock *block) {
    NAND_ASYNC(op_move(path, destDir));
}
s32 NANDGetStatusAsync(const char *path, NANDStatus *st, NANDCallback cb, NANDCommandBlock *block) {
    NAND_ASYNC(op_status(path, st));
}
s32 NANDCheckAsync(u32 blocks, u32 inodes, u32 *answer, NANDCallback cb, NANDCommandBlock *block) {
    (void)blocks;
    (void)inodes;
    if (answer) *answer = 0;
    post_cb(cb, NAND_RESULT_OK, block);
    return NAND_RESULT_OK;
}

/* Banner header as the Wii writes it (big-endian 'WIBN', UTF-16BE comments). */
void NANDInitBanner(NANDBanner *b, u32 flag, const u16 *title, const u16 *comment) {
    memset(b, 0, sizeof *b);
    b->signature = __builtin_bswap32(0x5749424Eu);
    b->flag = __builtin_bswap32(flag);
    const u16 *src[2] = {title, comment};
    for (int k = 0; k < 2; ++k) {
        if (!src[k]) continue;
        for (int i = 0; i < 32 && src[k][i]; ++i) b->comment[k][i] = __builtin_bswap16(src[k][i]);
    }
}

void NANDSetUserData(NANDCommandBlock *block, void *data) { block->userData = data; }
void *NANDGetUserData(const NANDCommandBlock *block) { return block->userData; }

} // extern "C"

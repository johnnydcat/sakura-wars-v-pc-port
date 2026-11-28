// SakuraWarsV-setup-VERSION-windows-x64.exe: the whole Windows installer as one program (docs/installer.md,
// "The Windows package: one program").
//
// This launcher is the start of the file; the installer's folder (swv-install.exe, gui\, python\, payload\ with the
// bundled LLVM, licences\, README.txt) follows it, every file compressed on its own (raw deflate), then an index and
// a 128-byte trailer. installer/package.py writes all of that and reads it back for its checks.
//
// On a run the folder is unpacked once into %LOCALAPPDATA%\SakuraWarsV-installer\<build id> (the build id names
// the content: a hash of the index, which holds every file's SHA-256) and used from there:
//   no arguments              the installer's window (python\pythonw.exe gui\swv_install_gui.py)
//   --gui [ARGS]              the window, with ARGS for it (--selftest SCRIPT)
//   --setup-extract DIR       unpack everything into DIR (a folder like the old zip package) and stop
//   --setup-info              print the cache folder and the build id
//   --setup-clean             delete the cache folder (all builds) and stop
//   anything else             swv-install.exe with these arguments (the command line; --help lists them)
//
// Unpacking: into <build id>.tmp-<process id>, every file checked against its SHA-256, then renamed to <build id>
// with a list of the files (.complete). Two instances at once: one rename wins, the other uses its result. A later
// run checks that every file is there with its size and unpacks again what is missing (a cache partly deleted).
// Other builds' folders are deleted after a successful unpack. Paths are wide (UTF-8 user names) and \\?\ long.
//
// Console: this is a console program, so that the command line behaves like any other (output in the window it was
// started from, which waits for it, exit code). Started by a double-click it has a console of its own: that is shown
// only while the first run unpacks (with progress) and hidden otherwise.
//
// Built by installer/package.py with clang-cl + lld-link (the same cross toolchain as swv-install.exe). Uses
// installer/src/crypto.c for SHA-256. The deflate decoder below is ours (RFC 1951; in the manner of zlib's puff.c).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../src/crypto.h"

#define TRAILER_SIZE 128
static const char k_magic[8] = {'S', 'W', 'V', 'S', 'F', 'X', '0', '1'};

#include "inflate.h"  // inflate_raw(): raw deflate (RFC 1951), ours

// ---------------------------------------------------------------- the package in this file
typedef struct {
  wchar_t* path;  // relative, backslashes
  uint64_t offset, csize, usize;
  uint32_t flags;
  uint8_t sha[32];
} entry;
static entry* g_e;
static uint32_t g_n;
static uint64_t g_payload, g_total;
static char g_build[17];
static HANDLE g_self;
static wchar_t g_exe[32768], g_exedir[32768];

static void say(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fflush(stderr);
}
static int g_own_console;  // started by a double-click: the console is ours
static void fail(const wchar_t* msg) {
  if (g_own_console) {
    ShowWindow(GetConsoleWindow(), SW_HIDE);
    MessageBoxW(NULL, msg, L"Sakura Wars V (PC port): setup", MB_OK | MB_ICONERROR);
  } else
    fwprintf(stderr, L"SakuraWarsV-setup: %ls\n", msg);
  exit(1);
}
static uint64_t rd64(const uint8_t* p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int read_at(uint64_t off, void* buf, size_t n) {
  LARGE_INTEGER li;
  li.QuadPart = (LONGLONG)off;
  if (!SetFilePointerEx(g_self, li, NULL, FILE_BEGIN)) return 0;
  uint8_t* p = (uint8_t*)buf;
  while (n) {
    DWORD chunk = n > (1u << 30) ? (1u << 30) : (DWORD)n, got = 0;
    if (!ReadFile(g_self, p, chunk, &got, NULL) || got == 0) return 0;
    p += got;
    n -= got;
  }
  return 1;
}

static void open_package(void) {
  GetModuleFileNameW(NULL, g_exe, 32768);
  wcscpy(g_exedir, g_exe);
  wchar_t* sl = wcsrchr(g_exedir, L'\\');
  if (sl) *sl = 0;
  g_self = CreateFileW(g_exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
  if (g_self == INVALID_HANDLE_VALUE) fail(L"cannot read this program's own file");
  LARGE_INTEGER size;
  GetFileSizeEx(g_self, &size);
  uint8_t t[TRAILER_SIZE];
  if (size.QuadPart < TRAILER_SIZE || !read_at((uint64_t)size.QuadPart - TRAILER_SIZE, t, TRAILER_SIZE) || memcmp(t, k_magic, 8))
    fail(L"this program is incomplete (the download was cut short?): its package is missing. Download it again.");
  // trailer: magic, payload offset, index offset, index size, total unpacked size, file count, format, index SHA-256
  g_payload = rd64(t + 8);
  uint64_t ioff = rd64(t + 16), isize = rd64(t + 24);
  g_total = rd64(t + 32);
  g_n = rd32(t + 40);
  uint8_t* idx = (uint8_t*)malloc((size_t)isize);
  if (!idx || !read_at(g_payload + ioff, idx, (size_t)isize)) fail(L"cannot read this program's package index");
  sha256_ctx c;
  uint8_t h[32];
  sha256_init(&c);
  sha256_update(&c, idx, (size_t)isize);
  sha256_final(&c, h);
  if (memcmp(h, t + 48, 32)) fail(L"this program's package is damaged (its index does not match its SHA-256). Download it again.");
  for (int i = 0; i < 8; i++) snprintf(g_build + 2 * i, 3, "%02x", h[i]);
  g_e = (entry*)calloc(g_n, sizeof(entry));
  const uint8_t* p = idx;
  for (uint32_t i = 0; i < g_n; i++) {
    uint32_t plen = rd32(p);
    p += 4;
    int wn = MultiByteToWideChar(CP_UTF8, 0, (const char*)p, (int)plen, NULL, 0);
    g_e[i].path = (wchar_t*)calloc((size_t)wn + 1, sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, (const char*)p, (int)plen, g_e[i].path, wn);
    for (wchar_t* q = g_e[i].path; *q; q++) if (*q == L'/') *q = L'\\';
    p += plen;
    g_e[i].offset = rd64(p); g_e[i].csize = rd64(p + 8); g_e[i].usize = rd64(p + 16); g_e[i].flags = rd32(p + 24);
    memcpy(g_e[i].sha, p + 28, 32);
    p += 60;
  }
  free(idx);
}

// ---------------------------------------------------------------- unpacking
static void longpath(const wchar_t* in, wchar_t* out, size_t n) {
  if (!wcsncmp(in, L"\\\\?\\", 4)) _snwprintf(out, n, L"%ls", in);
  else if (!wcsncmp(in, L"\\\\", 2)) _snwprintf(out, n, L"\\\\?\\UNC\\%ls", in + 2);
  else _snwprintf(out, n, L"\\\\?\\%ls", in);
  out[n - 1] = 0;
}
static void mkdirs(const wchar_t* dir) {
  static wchar_t tmp[32768];
  wcsncpy(tmp, dir, 32767);
  tmp[32767] = 0;
  for (wchar_t* p = tmp + 7; *p; p++)  // after \\?\X:\ (or the UNC prefix)
    if (*p == L'\\') { *p = 0; CreateDirectoryW(tmp, NULL); *p = L'\\'; }
  CreateDirectoryW(tmp, NULL);
}
static int64_t file_size(const wchar_t* path) {
  WIN32_FILE_ATTRIBUTE_DATA a;
  if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return -1;
  return (int64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
}
// unpacks entry i into root (a \\?\ path); 0 on success, else a message
static const wchar_t* unpack_one(const wchar_t* root, uint32_t i) {
  static wchar_t dst[32768], part[32768];
  entry* e = &g_e[i];
  _snwprintf(dst, 32768, L"%ls\\%ls", root, e->path);
  wchar_t* sl = wcsrchr(dst, L'\\');
  *sl = 0;
  mkdirs(dst);
  *sl = L'\\';
  uint8_t* in = (uint8_t*)malloc((size_t)e->csize + 1);
  uint8_t* out = (uint8_t*)malloc((size_t)e->usize + 1);
  if (!in || !out) return L"not enough memory to unpack";
  if (!read_at(g_payload + e->offset, in, (size_t)e->csize)) return L"cannot read this program's package";
  int ok = e->flags & 1 ? (e->csize == e->usize ? (memcpy(out, in, (size_t)e->usize), 0) : -1)
                        : inflate_raw(in, (size_t)e->csize, out, (size_t)e->usize);
  free(in);
  if (ok != 0) { free(out); return L"this program's package is damaged (a file does not unpack). Download it again."; }
  sha256_ctx c;
  uint8_t h[32];
  sha256_init(&c);
  sha256_update(&c, out, (size_t)e->usize);
  sha256_final(&c, h);
  if (memcmp(h, e->sha, 32)) { free(out); return L"this program's package is damaged (a file has the wrong SHA-256). Download it again."; }
  _snwprintf(part, 32768, L"%ls.part", dst);
  HANDLE f = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (f == INVALID_HANDLE_VALUE) { free(out); return L"cannot write into the installer's cache folder"; }
  uint64_t left = e->usize;
  const uint8_t* p = out;
  while (left) {
    DWORD chunk = left > (1u << 30) ? (1u << 30) : (DWORD)left, put = 0;
    if (!WriteFile(f, p, chunk, &put, NULL) || put != chunk) { CloseHandle(f); free(out); DeleteFileW(part); return L"writing the installer's cache failed (is the disk full?)"; }
    p += put;
    left -= put;
  }
  CloseHandle(f);
  free(out);
  if (!MoveFileExW(part, dst, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(part); return L"cannot write into the installer's cache folder"; }
  return NULL;
}
static void progress(uint64_t done, int shown) {
  static unsigned last = 101;
  unsigned pct = (unsigned)(100 * done / (g_total ? g_total : 1));
  if (shown && pct != last) say("\r  unpacking the installer (first start only): %3u%%", pct);
  last = pct;
}
static void remove_tree(const wchar_t* dir) {
  // (recursive: its buffers are on the heap, not on the stack)
  wchar_t* pat = (wchar_t*)malloc(2 * 32768 * sizeof(wchar_t));
  if (!pat) return;
  wchar_t* p = pat + 32768;
  _snwprintf(pat, 32768, L"%ls\\*", dir);
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(pat, &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
      _snwprintf(p, 32768, L"%ls\\%ls", dir, fd.cFileName);
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) remove_tree(p);
      else { SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL); DeleteFileW(p); }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  free(pat);
  RemoveDirectoryW(dir);
}

static wchar_t g_base[32768], g_cache[32768];
static void cache_paths(void) {
  wchar_t* la = NULL;
  wchar_t base[32768];
  if (SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la) == S_OK) {
    _snwprintf(base, 32768, L"%ls\\SakuraWarsV-installer", la);
    CoTaskMemFree(la);
  } else {
    DWORD n = GetTempPathW(32768, base);
    _snwprintf(base + n, 32768 - n, L"SakuraWarsV-installer");
  }
  longpath(base, g_base, 32768);
  wchar_t b[32];
  MultiByteToWideChar(CP_UTF8, 0, g_build, -1, b, 32);
  _snwprintf(g_cache, 32768, L"%ls\\%ls", g_base, b);
}

// every file of the index there with its size? Returns the number missing (repairs them when fix is set).
static uint32_t check_cache(const wchar_t* root, int fix) {
  wchar_t p[32768];
  uint32_t missing = 0;
  for (uint32_t i = 0; i < g_n; i++) {
    _snwprintf(p, 32768, L"%ls\\%ls", root, g_e[i].path);
    if (file_size(p) == (int64_t)g_e[i].usize) continue;
    missing++;
    if (fix) {
      const wchar_t* err = unpack_one(root, i);
      if (err) fail(err);
    }
  }
  return missing;
}

static void unpack_all(const wchar_t* root, int shown) {
  uint64_t done = 0;
  for (uint32_t i = 0; i < g_n; i++) {
    const wchar_t* err = unpack_one(root, i);
    if (err) { remove_tree(root); fail(err); }
    done += g_e[i].usize;
    if ((i & 63) == 0) progress(done, shown);
  }
  progress(g_total, shown);
  if (shown) say("\n");
}

static void ensure_cache(int shown) {
  static wchar_t marker[32768];
  _snwprintf(marker, 32768, L"%ls\\.complete", g_cache);
  if (file_size(marker) >= 0) {
    uint32_t m = check_cache(g_cache, 0);
    if (m == 0) return;
    if (shown) say("  repairing the installer's cache (%u files missing)\n", m);
    check_cache(g_cache, 1);
    return;
  }
  mkdirs(g_base);
  ULARGE_INTEGER avail;
  if (GetDiskFreeSpaceExW(g_base, &avail, NULL, NULL) && avail.QuadPart < g_total + (64ull << 20)) {
    wchar_t msg[1024];
    _snwprintf(msg, 1024, L"Not enough free space to unpack the installer: %.0f MB needed in %ls, %.0f MB free.\n"
               L"Free some space on that drive and start it again.", (double)g_total / 1e6, g_base + 4, (double)avail.QuadPart / 1e6);
    fail(msg);
  }
  static wchar_t tmp[32768];
  _snwprintf(tmp, 32768, L"%ls.tmp-%lu", g_cache, (unsigned long)GetCurrentProcessId());
  remove_tree(tmp);
  mkdirs(tmp);
  unpack_all(tmp, shown);
  static wchar_t tm[32768];
  _snwprintf(tm, 32768, L"%ls\\.complete", tmp);
  HANDLE f = CreateFileW(tm, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f != INVALID_HANDLE_VALUE) {
    char line[128];
    DWORD put;
    int n = snprintf(line, sizeof line, "build %s, %u files\r\n", g_build, (unsigned)g_n);
    WriteFile(f, line, (DWORD)n, &put, NULL);
    CloseHandle(f);
  }
  if (!MoveFileExW(tmp, g_cache, 0)) {
    if (file_size(marker) < 0) {  // a folder without its list (a clean-up that was cut short): replaced
      remove_tree(g_cache);
      if (MoveFileExW(tmp, g_cache, 0)) goto moved;
    }
    remove_tree(tmp);  // another instance was quicker: use its folder
    if (file_size(marker) < 0) fail(L"cannot set up the installer's cache folder");
  }
moved:
  // older builds' folders: no longer needed (one still in use stays, quietly)
  static wchar_t pat[32768], p[32768], b[32];
  MultiByteToWideChar(CP_UTF8, 0, g_build, -1, b, 32);
  _snwprintf(pat, 32768, L"%ls\\*", g_base);
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(pat, &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || !wcscmp(fd.cFileName, b)) continue;
      if (wcsstr(fd.cFileName, L".tmp-")) continue;  // perhaps another instance unpacking now
      _snwprintf(p, 32768, L"%ls\\%ls", g_base, fd.cFileName);
      remove_tree(p);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
}

// ---------------------------------------------------------------- start
// the command line after this program's own name, exactly as given
static const wchar_t* args_after_name(void) {
  const wchar_t* c = GetCommandLineW();
  if (*c == L'"') {
    c++;
    while (*c && *c != L'"') c++;
    if (*c) c++;
  } else
    while (*c && *c != L' ' && *c != L'\t') c++;
  while (*c == L' ' || *c == L'\t') c++;
  return c;
}

int wmain(int argc, wchar_t** argv) {
  DWORD pids[2];
  // nobody else on this console, and it has a window: started by a double-click (under Wine from a Unix shell the
  // list has only this program too, but there is no console window)
  g_own_console = GetConsoleProcessList(pids, 2) == 1 && GetConsoleWindow() != NULL;
  open_package();
  cache_paths();
  const wchar_t* rest = args_after_name();
  if (argc >= 2 && !wcscmp(argv[1], L"--setup-info")) {
    wprintf(L"build %hs, %u files, %.0f MB unpacked\ncache: %ls\n", g_build, (unsigned)g_n, (double)g_total / 1e6, g_cache + 4);
    return 0;
  }
  if (argc >= 2 && !wcscmp(argv[1], L"--setup-clean")) {
    remove_tree(g_base);
    wprintf(L"deleted %ls\n", g_base + 4);
    return 0;
  }
  if (argc >= 2 && !wcscmp(argv[1], L"--setup-extract")) {
    if (argc < 3) fail(L"--setup-extract needs a folder");
    wchar_t full[32768], root[32768];
    GetFullPathNameW(argv[2], 32768, full, NULL);
    longpath(full, root, 32768);
    mkdirs(root);
    unpack_all(root, 1);
    wprintf(L"unpacked %u files into %ls\n", (unsigned)g_n, full);
    return 0;
  }
  int gui = argc < 2 || !wcscmp(argv[1], L"--gui");
  if (g_own_console && gui) {
    wchar_t marker[32768];
    _snwprintf(marker, 32768, L"%ls\\.complete", g_cache);
    if (file_size(marker) >= 0) ShowWindow(GetConsoleWindow(), SW_HIDE);  // nothing to show: no window flashes
    else SetConsoleTitleW(L"Sakura Wars V (PC port): setup");
  }
  ensure_cache(!gui || g_own_console);
  if (g_own_console) ShowWindow(GetConsoleWindow(), SW_HIDE);

  // what the installer needs to know about this program: where a key file may lie, and its name for the
  // command line the window shows
  SetEnvironmentVariableW(L"SWV_KEY_DIR", g_exedir);
  const wchar_t* base = wcsrchr(g_exe, L'\\');
  SetEnvironmentVariableW(L"SWV_INSTALLER_PROG", base ? base + 1 : g_exe);
  wchar_t dir[32768];
  wcscpy(dir, g_cache + 4);  // without \\?\: Python and swv-install get a normal path
  static wchar_t cmd[65536], exe[32768];
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof si);
  si.cb = sizeof si;
  if (gui) {
    const wchar_t* more = argc >= 2 ? args_after_name() + wcslen(L"--gui") : L"";
    _snwprintf(exe, 32768, L"%ls\\python\\pythonw.exe", dir);
    _snwprintf(cmd, 65536, L"\"%ls\" -I \"%ls\\gui\\swv_install_gui.py\"%ls", exe, dir, more);
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) fail(L"the installer's window could not be started");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
  }
  _snwprintf(exe, 32768, L"%ls\\swv-install.exe", dir);
  _snwprintf(cmd, 65536, L"\"%ls\" %ls", exe, rest);
  if (!CreateProcessW(exe, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) fail(L"swv-install.exe could not be started");
  CloseHandle(pi.hThread);
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  if (g_own_console) { // double-clicked with arguments (a file dropped on it): let the window be read
    ShowWindow(GetConsoleWindow(), SW_SHOW);
    fprintf(stderr, "\nPress Enter to close this window.");
    getchar();
  }
  return (int)code;
}

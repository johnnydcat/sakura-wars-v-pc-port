#ifndef _WIN32
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#endif
#include "plat.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
// ============================================================================ Windows
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>

static wchar_t* widen(const char* s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  wchar_t* w = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)(n + 1));
  MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  return w;
}
// A UTF-8 path for a Win32 file function: UTF-16, and from 240 characters on the \\?\ form (made absolute, '/'
// turned into '\\' by GetFullPathNameW), so that MAX_PATH (260) does not limit a deep installation folder.
static wchar_t* widen_path(const char* s) {
  wchar_t* w = widen(s);
  size_t n = wcslen(w);
  if (n < 240 || !wcsncmp(w, L"\\\\?\\", 4)) return w;
  DWORD need = GetFullPathNameW(w, 0, NULL, NULL);
  if (!need) return w;
  wchar_t* full = (wchar_t*)malloc(sizeof(wchar_t) * (need + 8));
  DWORD got = GetFullPathNameW(w, need, full + 8, NULL);
  if (!got || got >= need) { free(full); return w; }
  wchar_t* f = full + 8;
  wchar_t* out = (wchar_t*)malloc(sizeof(wchar_t) * (got + 16));
  if (f[0] == L'\\' && f[1] == L'\\') swprintf(out, got + 16, L"\\\\?\\UNC\\%ls", f + 2);
  else if (f[1] == L':') swprintf(out, got + 16, L"\\\\?\\%ls", f);
  else { free(out); free(full); return w; }
  free(full);
  free(w);
  return out;
}
static void narrow(const wchar_t* w, char* out, size_t n) {
  if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL) && n) out[0] = 0;
}

FILE* plat_fopen(const char* path, const char* mode) {
  wchar_t *wp = widen_path(path), *wm = widen(mode);
  FILE* f = _wfopen(wp, wm);
  free(wp); free(wm);
  return f;
}
int plat_fseek64(FILE* f, uint64_t off) { return _fseeki64(f, (long long)off, SEEK_SET); }
static DWORD attrs(const char* path) {
  wchar_t* w = widen_path(path);
  DWORD a = GetFileAttributesW(w);
  free(w);
  return a;
}
int64_t plat_file_size(const char* path) {
  wchar_t* w = widen_path(path);
  WIN32_FILE_ATTRIBUTE_DATA d;
  BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &d);
  free(w);
  if (!ok || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return -1;
  return (int64_t)((uint64_t)d.nFileSizeHigh << 32 | d.nFileSizeLow);
}
int64_t plat_mtime(const char* path) {
  wchar_t* w = widen_path(path);
  WIN32_FILE_ATTRIBUTE_DATA d;
  BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &d);
  free(w);
  if (!ok) return -1;
  uint64_t t = (uint64_t)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
  return (int64_t)(t / 10000000ULL);
}
int plat_is_dir(const char* path) {
  DWORD a = attrs(path);
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static int mkdir1(const char* path) {
  wchar_t* w = widen_path(path);
  BOOL ok = CreateDirectoryW(w, NULL);
  free(w);
  return ok || GetLastError() == ERROR_ALREADY_EXISTS ? 0 : -1;
}
int plat_remove_file(const char* path) {
  wchar_t* w = widen_path(path);
  BOOL ok = DeleteFileW(w);
  free(w);
  return ok ? 0 : -1;
}
int plat_rename(const char* from, const char* to) {
  wchar_t *a = widen_path(from), *b = widen_path(to);
  BOOL ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
  free(a); free(b);
  return ok ? 0 : -1;
}
int plat_copy_file(const char* from, const char* to) {
  wchar_t *a = widen_path(from), *b = widen_path(to);
  BOOL ok = CopyFileW(a, b, FALSE);
  free(a); free(b);
  return ok ? 0 : -1;
}
int plat_chmod_exec(const char* path) { (void)path; return 0; }
void plat_list_dir(const char* dir, void (*cb)(const char*, int, void*), void* u) {
  char pat[PATH_MAX_LEN];
  snprintf(pat, sizeof pat, "%s\\*", dir);
  wchar_t* w = widen_path(pat);
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(w, &fd);
  free(w);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    char name[1024];
    narrow(fd.cFileName, name, sizeof name);
    if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
    cb(name, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, u);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}
int64_t plat_free_space(const char* dir) {
  wchar_t* w = widen(dir);
  ULARGE_INTEGER avail;
  BOOL ok = GetDiskFreeSpaceExW(w, &avail, NULL, NULL);
  free(w);
  return ok ? (int64_t)avail.QuadPart : -1;
}
int plat_cpu_count(void) {
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  return (int)si.dwNumberOfProcessors;
}
double plat_now(void) { return (double)GetTickCount64() / 1000.0; }
void plat_exe_dir(char* out, size_t n) {
  wchar_t w[2048];
  GetModuleFileNameW(NULL, w, 2048);
  wchar_t* s = wcsrchr(w, L'\\');
  if (s) *s = 0;
  narrow(w, out, n);
}
void plat_abspath(const char* in, char* out, size_t n) {
  wchar_t* w = widen(in);
  wchar_t full[2048];
  if (!GetFullPathNameW(w, 2048, full, NULL)) wcscpy(full, w);
  free(w);
  narrow(full, out, n);
}
int plat_find_program(const char* name, char* out, size_t n) {
  wchar_t* w = widen(name);
  wchar_t full[2048];
  DWORD r = SearchPathW(NULL, w, L".exe", 2048, full, NULL);
  free(w);
  if (!r) return 0;
  narrow(full, out, n);
  return 1;
}
void plat_init_console(void) {
  SetConsoleOutputCP(CP_UTF8);
  setvbuf(stdout, NULL, _IONBF, 0);
}

// Appends one argument to a command line with the quoting rules of CommandLineToArgvW / the MSVC runtime.
static void append_arg(wchar_t** buf, size_t* len, size_t* cap, const char* arg) {
  wchar_t* w = widen(arg);
  size_t need = wcslen(w) * 2 + 4;
  if (*len + need >= *cap) {
    *cap = (*len + need) * 2;
    *buf = (wchar_t*)realloc(*buf, *cap * sizeof(wchar_t));
  }
  wchar_t* o = *buf + *len;
  if (*len) *o++ = L' ';
  int quote = !*w || wcspbrk(w, L" \t\"") != NULL;
  if (quote) *o++ = L'"';
  for (const wchar_t* p = w;; p++) {
    size_t bs = 0;
    while (*p == L'\\') { p++; bs++; }
    if (!*p) {
      for (size_t i = 0; i < (quote ? bs * 2 : bs); i++) *o++ = L'\\';
      break;
    }
    if (*p == L'"') {
      for (size_t i = 0; i < bs * 2 + 1; i++) *o++ = L'\\';
    } else {
      for (size_t i = 0; i < bs; i++) *o++ = L'\\';
    }
    *o++ = *p;
  }
  if (quote) *o++ = L'"';
  *o = 0;
  *len = (size_t)(o - *buf);
  free(w);
}

plat_proc plat_spawn(const char* const* argv, const char* cwd, const char* out_path, const char* const* extra_env) {
  size_t len = 0, cap = 1024;
  wchar_t* cmd = (wchar_t*)malloc(cap * sizeof(wchar_t));
  cmd[0] = 0;
  for (int i = 0; argv[i]; i++) append_arg(&cmd, &len, &cap, argv[i]);
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  memset(&si, 0, sizeof si);
  si.cb = sizeof si;
  HANDLE out = INVALID_HANDLE_VALUE;
  if (out_path) {
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    wchar_t* wo = widen_path(out_path);
    out = CreateFileW(wo, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wo);
    if (out == INVALID_HANDLE_VALUE) { free(cmd); return 0; }
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out;
    si.hStdError = out;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  } else {
    // inherit our own standard handles, also when they are pipes (a front end reading --porcelain output, which a
    // child such as the undub builder writes to as well)
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  }
  // extra_env entries are "NAME=value": set in our own environment (the installer is single-threaded and the
  // values are harmless for later children), inherited by the child.
  if (extra_env)
    for (int i = 0; extra_env[i]; i++) {
      char name[256];
      const char* eq = strchr(extra_env[i], '=');
      if (!eq || (size_t)(eq - extra_env[i]) >= sizeof name) continue;
      memcpy(name, extra_env[i], (size_t)(eq - extra_env[i]));
      name[eq - extra_env[i]] = 0;
      wchar_t *wn = widen(name), *wv = widen(eq + 1);
      SetEnvironmentVariableW(wn, wv);
      free(wn); free(wv);
    }
  wchar_t* wcwd = cwd ? widen(cwd) : NULL;
  BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, 0, NULL, wcwd, &si, &pi);
  free(wcwd);
  free(cmd);
  if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
  if (!ok) return 0;
  CloseHandle(pi.hThread);
  return (plat_proc)pi.hProcess;
}
int plat_wait_any(plat_proc* procs, int n, int* exit_code, double timeout_s) {
  HANDLE h[MAXIMUM_WAIT_OBJECTS];
  if (n > MAXIMUM_WAIT_OBJECTS) n = MAXIMUM_WAIT_OBJECTS;
  for (int i = 0; i < n; i++) h[i] = (HANDLE)procs[i];
  DWORD r = WaitForMultipleObjects((DWORD)n, h, FALSE, timeout_s < 0 ? INFINITE : (DWORD)(timeout_s * 1000));
  if (r >= WAIT_OBJECT_0 + (DWORD)n) return -1;
  int i = (int)(r - WAIT_OBJECT_0);
  DWORD code = 1;
  GetExitCodeProcess(h[i], &code);
  CloseHandle(h[i]);
  *exit_code = (int)code;
  return i;
}
void plat_kill(plat_proc p) {
  TerminateProcess((HANDLE)p, 1);
  CloseHandle((HANDLE)p);
}

int plat_pick_file(const char* title, int any_file, char* out, size_t n) {
  wchar_t file[2048] = L"";
  wchar_t* wt = widen(title);
  OPENFILENAMEW ofn;
  memset(&ofn, 0, sizeof ofn);
  ofn.lStructSize = sizeof ofn;
  ofn.lpstrFilter = any_file ? L"All files\0*.*\0" : L"Wii disc images (*.wbfs;*.iso;*.ciso)\0*.wbfs;*.iso;*.ciso\0All files\0*.*\0";
  ofn.lpstrFile = file;
  ofn.nMaxFile = 2048;
  ofn.lpstrTitle = wt;
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  BOOL ok = GetOpenFileNameW(&ofn);
  free(wt);
  if (!ok) return 0;
  narrow(file, out, n);
  return 1;
}
int plat_pick_dir(const char* title, char* out, size_t n) {
  wchar_t* wt = widen(title);
  BROWSEINFOW bi;
  memset(&bi, 0, sizeof bi);
  bi.lpszTitle = wt;
  bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
  CoInitialize(NULL);
  PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
  free(wt);
  if (!pidl) return 0;
  wchar_t path[MAX_PATH];
  BOOL ok = SHGetPathFromIDListW(pidl, path);
  CoTaskMemFree(pidl);
  if (!ok) return 0;
  narrow(path, out, n);
  return 1;
}
void plat_default_dest(char* out, size_t n) {
  wchar_t* w = NULL;
  char base[2048] = "C:\\Games";
  if (SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &w) == S_OK) {
    narrow(w, base, sizeof base);
    CoTaskMemFree(w);
  }
  snprintf(out, n, "%s\\SakuraWarsV", base);
}
int plat_stdin_is_terminal(void) {
  // a console, not merely a character device: _isatty is also true for NUL
  DWORD mode;
  return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != 0;
}
void plat_stdin_echo(int on) {
  HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
  DWORD mode;
  if (!GetConsoleMode(h, &mode)) return;
  SetConsoleMode(h, on ? mode | ENABLE_ECHO_INPUT : mode & ~(DWORD)ENABLE_ECHO_INPUT);
}
const char* plat_getenv(const char* name) {
  // the wide environment, as UTF-8 (getenv() converts to the ANSI code page: a non-ASCII path would be lost)
  static char out[8][PATH_MAX_LEN];
  static int slot;
  wchar_t* w = widen(name);
  wchar_t val[32768];
  DWORD n = GetEnvironmentVariableW(w, val, 32768);
  free(w);
  if (n == 0 || n >= 32768) return NULL;
  char* o = out[slot++ & 7];
  narrow(val, o, PATH_MAX_LEN);
  return o;
}
void plat_unsetenv(const char* name) {
  wchar_t* w = widen(name);
  SetEnvironmentVariableW(w, NULL);
  _wputenv_s(w, L"");
  free(w);
}
int plat_started_from_gui(void) {
  DWORD list[2];
  return GetConsoleProcessList(list, 2) <= 1;
}

#else
// ============================================================================ POSIX
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

FILE* plat_fopen(const char* path, const char* mode) { return fopen(path, mode); }
int plat_fseek64(FILE* f, uint64_t off) { return fseeko(f, (off_t)off, SEEK_SET); }
int64_t plat_file_size(const char* path) {
  struct stat st;
  if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return -1;
  return (int64_t)st.st_size;
}
int64_t plat_mtime(const char* path) {
  struct stat st;
  return stat(path, &st) == 0 ? (int64_t)st.st_mtime : -1;
}
int plat_is_dir(const char* path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
static int mkdir1(const char* path) { return mkdir(path, 0755) == 0 || errno == EEXIST ? 0 : -1; }
int plat_remove_file(const char* path) { return unlink(path); }
int plat_rename(const char* from, const char* to) { return rename(from, to); }
int plat_chmod_exec(const char* path) { return chmod(path, 0755); }
int plat_copy_file(const char* from, const char* to) {
  FILE *a = fopen(from, "rb"), *b = a ? fopen(to, "wb") : NULL;
  if (!a || !b) { if (a) fclose(a); return -1; }
  char buf[65536];
  size_t r;
  int rc = 0;
  while ((r = fread(buf, 1, sizeof buf, a)) > 0)
    if (fwrite(buf, 1, r, b) != r) { rc = -1; break; }
  fclose(a);
  if (fclose(b) != 0) rc = -1;
  return rc;
}
void plat_list_dir(const char* dir, void (*cb)(const char*, int, void*), void* u) {
  DIR* d = opendir(dir);
  if (!d) return;
  struct dirent* e;
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    char p[PATH_MAX_LEN];
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    cb(e->d_name, lstat(p, &st) == 0 && S_ISDIR(st.st_mode), u);
  }
  closedir(d);
}
int64_t plat_free_space(const char* dir) {
  struct statvfs sv;
  if (statvfs(dir, &sv) != 0) return -1;
  return (int64_t)sv.f_bavail * (int64_t)sv.f_frsize;
}
int plat_cpu_count(void) {
  long n = sysconf(_SC_NPROCESSORS_ONLN);
  return n > 0 ? (int)n : 1;
}
double plat_now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}
void plat_exe_dir(char* out, size_t n) {
  ssize_t r = readlink("/proc/self/exe", out, n - 1);
  if (r <= 0) { snprintf(out, n, "."); return; }
  out[r] = 0;
  char* s = strrchr(out, '/');
  if (s) *s = 0;
}
void plat_abspath(const char* in, char* out, size_t n) {
  if (in[0] == '/') { snprintf(out, n, "%s", in); return; }
  char cwd[PATH_MAX_LEN];
  if (!getcwd(cwd, sizeof cwd)) snprintf(cwd, sizeof cwd, ".");
  snprintf(out, n, "%s/%s", cwd, in);
}
int plat_find_program(const char* name, char* out, size_t n) {
  if (strchr(name, '/')) {
    snprintf(out, n, "%s", name);
    return access(name, X_OK) == 0;
  }
  const char* path = getenv("PATH");
  if (!path) path = "/usr/local/bin:/usr/bin:/bin";
  while (*path) {
    const char* e = strchr(path, ':');
    size_t l = e ? (size_t)(e - path) : strlen(path);
    if (l && l + strlen(name) + 2 < n) {
      memcpy(out, path, l);
      snprintf(out + l, n - l, "/%s", name);
      if (access(out, X_OK) == 0 && !plat_is_dir(out)) return 1;
    }
    path += l + (e ? 1 : 0);
  }
  return 0;
}
void plat_init_console(void) { setvbuf(stdout, NULL, _IONBF, 0); }

extern char** environ;
plat_proc plat_spawn(const char* const* argv, const char* cwd, const char* out_path, const char* const* extra_env) {
  pid_t pid = fork();
  if (pid < 0) return 0;
  if (pid == 0) {
    if (cwd && chdir(cwd) != 0) _exit(126);
    if (out_path) {
      int fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
      if (fd < 0) _exit(126);
      dup2(fd, 1);
      dup2(fd, 2);
      close(fd);
    }
    if (extra_env)
      for (int i = 0; extra_env[i]; i++) putenv((char*)extra_env[i]);
    execvp(argv[0], (char* const*)argv);
    fprintf(stderr, "cannot run %s: %s\n", argv[0], strerror(errno));
    _exit(127);
  }
  return (plat_proc)pid;
}
int plat_wait_any(plat_proc* procs, int n, int* exit_code, double timeout_s) {
  double end = plat_now() + timeout_s;
  for (;;) {
    for (int i = 0; i < n; i++) {
      int st;
      pid_t r = waitpid((pid_t)procs[i], &st, WNOHANG);
      if (r == (pid_t)procs[i]) {
        *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
        return i;
      }
    }
    if (timeout_s >= 0 && plat_now() > end) return -1;
    struct timespec ts = {0, 2000000};
    nanosleep(&ts, NULL);
  }
}
void plat_kill(plat_proc p) {
  kill((pid_t)p, SIGKILL);
  waitpid((pid_t)p, NULL, 0);
}

static int run_capture(const char* cmd, char* out, size_t n) {
  FILE* p = popen(cmd, "r");
  if (!p) return 0;
  if (!fgets(out, (int)n, p)) out[0] = 0;
  int rc = pclose(p);
  out[strcspn(out, "\r\n")] = 0;
  return rc == 0 && out[0];
}
static int have_display(void) { return getenv("DISPLAY") || getenv("WAYLAND_DISPLAY"); }
int plat_pick_file(const char* title, int any_file, char* out, size_t n) {
  char prog[PATH_MAX_LEN], cmd[1024];
  if (!have_display()) return 0;
  if (plat_find_program("zenity", prog, sizeof prog)) {
    snprintf(cmd, sizeof cmd, "zenity --file-selection --title='%s'%s 2>/dev/null", title,
             any_file ? "" : " --file-filter='Wii disc images | *.wbfs *.iso *.ciso'");
    return run_capture(cmd, out, n);
  }
  if (plat_find_program("kdialog", prog, sizeof prog)) {
    snprintf(cmd, sizeof cmd, "kdialog --title '%s' --getopenfilename .%s 2>/dev/null", title,
             any_file ? "" : " 'Wii disc images (*.wbfs *.iso *.ciso)'");
    return run_capture(cmd, out, n);
  }
  return 0;
}
int plat_pick_dir(const char* title, char* out, size_t n) {
  char prog[PATH_MAX_LEN], cmd[1024];
  if (!have_display()) return 0;
  if (plat_find_program("zenity", prog, sizeof prog)) {
    snprintf(cmd, sizeof cmd, "zenity --file-selection --directory --title='%s' 2>/dev/null", title);
    return run_capture(cmd, out, n);
  }
  if (plat_find_program("kdialog", prog, sizeof prog)) {
    snprintf(cmd, sizeof cmd, "kdialog --title '%s' --getexistingdirectory . 2>/dev/null", title);
    return run_capture(cmd, out, n);
  }
  return 0;
}
void plat_default_dest(char* out, size_t n) {
  const char* home = getenv("HOME");
  snprintf(out, n, "%s/Games/SakuraWarsV", home ? home : ".");
}
int plat_stdin_is_terminal(void) { return isatty(0); }
void plat_stdin_echo(int on) {
  struct termios tio;
  if (tcgetattr(0, &tio) != 0) return;
  if (on) tio.c_lflag |= ECHO;
  else tio.c_lflag &= ~(tcflag_t)ECHO;
  tcsetattr(0, TCSANOW, &tio);
}
void plat_unsetenv(const char* name) { unsetenv(name); }
const char* plat_getenv(const char* name) { return getenv(name); }
int plat_started_from_gui(void) { return 0; }
#endif

// ============================================================================ common
int plat_mkdirs(const char* path) {
  char tmp[PATH_MAX_LEN];
  snprintf(tmp, sizeof tmp, "%s", path);
  size_t len = strlen(tmp);
  for (size_t i = 1; i < len; i++) {
    if (tmp[i] == '/' || tmp[i] == '\\') {
      if (i == 2 && tmp[1] == ':') continue; // "C:\"
      char c = tmp[i];
      tmp[i] = 0;
      mkdir1(tmp);
      tmp[i] = c;
    }
  }
  return mkdir1(tmp) == 0 && plat_is_dir(tmp) ? 0 : -1;
}

struct rm_ctx { const char* dir; };
static void rm_cb(const char* name, int is_dir, void* u);
int plat_remove_tree(const char* path) {
  struct rm_ctx c = {path};
  plat_list_dir(path, rm_cb, &c);
#ifdef _WIN32
  wchar_t* w = widen_path(path);
  BOOL ok = RemoveDirectoryW(w);
  free(w);
  return ok ? 0 : -1;
#else
  return rmdir(path);
#endif
}
static void rm_cb(const char* name, int is_dir, void* u) {
  struct rm_ctx* c = (struct rm_ctx*)u;
  char p[PATH_MAX_LEN];
  snprintf(p, sizeof p, "%s%c%s", c->dir, PATH_SEP, name);
  if (is_dir) plat_remove_tree(p);
  else plat_remove_file(p);
}

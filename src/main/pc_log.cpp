// The log file (docs/options.md, "Log file"): everything the program writes to stdout and stderr -- the port's own
// lines, aurora's, SDL's and the game's -- also goes to sakurawars5.log, so that a run started from a menu or a
// shortcut (no terminal; on Windows the console window closes with the game) still leaves its log behind.
//
// stdout and stderr (fds 1 and 2) are both replaced by one pipe, so the file has every line in the order it was
// written; a thread copies what arrives to the original stderr (else the original stdout, if there was one) and to
// the file. stdout is made line-buffered (Windows: unbuffered) so that the game's lines arrive in order with the
// rest. The previous run's file is kept as sakurawars5.1.log. The file stops growing at 64 MB (a line says so).
// At a normal exit log_finish() drains the pipe; on a crash signal (POSIX) or an unhandled exception / abort
// (Windows) the handler drains what is still in the pipe before the process dies.
#include "pc_log.h"
#include "pc_fs.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#define swv_dup _dup
#define swv_dup2 _dup2
#define swv_read _read
#define swv_write _write
#define swv_close _close
#define SWV_FILENO(f) _fileno(f)
#else
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#define swv_dup dup
#define swv_dup2 dup2
#define swv_read read
#define swv_write write
#define swv_close close
#define SWV_FILENO(f) fileno(f)
#endif

namespace swvpc {
namespace {
constexpr long long kMaxBytes = 64ll << 20;
int g_outFd = -1, g_errFd = -1;      // the descriptors of stdout / stderr (1, 2)
int g_origOut = -1, g_origErr = -1;  // what they were before (-1: nothing)
int g_copyTo = -1;                   // where the thread copies to: the original stderr, else stdout (-1: nowhere)
int g_pipeRead = -1;                 // read end of the pipe that is now stdout and stderr
std::thread* g_thread = nullptr;     // never destroyed: joined by log_finish (also at exit())
int g_file = -1;  // the log file
std::mutex g_fileMutex;
std::atomic<long long> g_written{0};
std::atomic<bool> g_capped{false};
std::string g_path;

void write_all(int fd, const char* p, long n) {
  while (n > 0) {
    const auto w = swv_write(fd, p, static_cast<unsigned>(n));
    if (w <= 0) {
      return;
    }
    p += w;
    n -= w;
  }
}

// Async-signal-safe apart from the lock (not taken in the crash handlers).
void forward(const char* buf, long n, bool lock = true) {
  if (g_copyTo >= 0) {
    write_all(g_copyTo, buf, n);
  }
  if (g_file >= 0 && !g_capped.load(std::memory_order_relaxed)) {
    std::unique_lock<std::mutex> lk(g_fileMutex, std::defer_lock);
    if (lock) {
      lk.lock();
    }
    if (g_written.fetch_add(n) + n > kMaxBytes) {
      g_capped = true;
      static const char note[] = "\n[log] the log file reached 64 MB: the rest of this run is not written to it\n";
      write_all(g_file, note, sizeof note - 1);
      return;
    }
    write_all(g_file, buf, n);
  }
}

void pump() {
  char buf[4096];
  for (;;) {
    const auto n = swv_read(g_pipeRead, buf, sizeof buf);
    if (n <= 0) {
      break;
    }
    forward(buf, n);
  }
}

// What is still in the pipe, without blocking (crash handlers).
void drain_now() {
  if (g_pipeRead < 0) {
    return;
  }
  char buf[4096];
  for (int rounds = 0; rounds < 256; ++rounds) {
#ifdef _WIN32
    DWORD avail = 0;
    if (!PeekNamedPipe(reinterpret_cast<HANDLE>(_get_osfhandle(g_pipeRead)), nullptr, 0, nullptr, &avail, nullptr) ||
        avail == 0) {
      return;
    }
    const auto n = swv_read(g_pipeRead, buf, avail < sizeof buf ? avail : sizeof buf);
#else
    pollfd p{g_pipeRead, POLLIN, 0};
    if (poll(&p, 1, 0) <= 0 || !(p.revents & POLLIN)) {
      return;
    }
    const auto n = swv_read(g_pipeRead, buf, sizeof buf);
#endif
    if (n <= 0) {
      return;
    }
    forward(buf, n, false);
  }
}

void crash_line(const char* line, int n) {
  std::fflush(stdout);
  std::fflush(stderr);
  drain_now();
  forward(line, n, false);
}

#ifdef _WIN32
LONG WINAPI on_unhandled(EXCEPTION_POINTERS* ep) {
  char line[96];
  const int n = std::snprintf(line, sizeof line, "[log] unhandled exception 0x%08lx at %p\n",
                              ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0ul,
                              ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr);
  crash_line(line, n);
  return EXCEPTION_CONTINUE_SEARCH;
}
void on_abort(int) {
  static const char line[] = "[log] abort\n";
  crash_line(line, sizeof line - 1);
  std::signal(SIGABRT, SIG_DFL);
  std::raise(SIGABRT);
}
#else
void on_fatal(int sig) {
  char line[64];
  const int n = std::snprintf(line, sizeof line, "[log] fatal signal %d\n", sig);
  crash_line(line, n);
  std::signal(sig, SIG_DFL);
  std::raise(sig);
}
#endif

bool open_file(const std::string& path) {
#ifdef _WIN32
  g_file = _wopen(ufs::path(path).c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
  g_file = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
#endif
  return g_file >= 0;
}

// Gives the C stream `f` a descriptor of its own if it has none (a Windows program started without a console).
int stream_fd(FILE* f) {
#ifdef _WIN32
  if (_fileno(f) < 0) {
    std::freopen("NUL", "w", f);
  }
#endif
  return SWV_FILENO(f);
}

// Puts one pipe under stdout and stderr; its thread copies to the original stream and to the file.
void tee() {
  g_outFd = stream_fd(stdout);
  g_errFd = stream_fd(stderr);
  if (g_outFd < 0 || g_errFd < 0) {
    return;
  }
  int fds[2];
#ifdef _WIN32
  if (_pipe(fds, 64 * 1024, _O_BINARY | _O_NOINHERIT) != 0) {
#else
  if (pipe2(fds, O_CLOEXEC) != 0) {
#endif
    return;
  }
  std::fflush(stdout);
  std::fflush(stderr);
  g_origOut = swv_dup(g_outFd);
  g_origErr = swv_dup(g_errFd);
  g_copyTo = g_origErr >= 0 ? g_origErr : g_origOut;
  swv_dup2(fds[1], g_outFd);
  swv_dup2(fds[1], g_errFd);
  swv_close(fds[1]);
#ifdef _WIN32
  SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(g_outFd)));
  SetStdHandle(STD_ERROR_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(g_errFd)));
#endif
  g_pipeRead = fds[0];
  g_thread = new std::thread(pump);
}
}  // namespace

std::string log_start(const std::string& path) {
  if (path.empty() || g_file >= 0) {
    return g_path;
  }
  // keep the previous run's log: NAME.log -> NAME.1.log
  std::string old = path;
  const auto dot = old.rfind(".log");
  old = dot != std::string::npos && dot + 4 == old.size() ? old.substr(0, dot) + ".1.log" : old + ".1";
  ufs::remove(old);
  ufs::rename(path, old);
  if (!open_file(path)) {
    std::fprintf(stderr, "[log] cannot write %s: %s (no log file this run)\n", path.c_str(), std::strerror(errno));
    return "";
  }
  g_path = path;
  // stdout reaches the pipe line by line, like a terminal; stderr at once. The Windows CRT buffers both fully when
  // they are not a console and has no line buffering: both unbuffered there.
  std::fflush(stdout);
  std::fflush(stderr);
#ifdef _WIN32
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::setvbuf(stderr, nullptr, _IONBF, 0);
#else
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
#endif
  tee();
  if (g_thread == nullptr) {
    swv_dup2(g_file, 2);  // no pipes: the file alone takes stderr
  }
  std::atexit(log_finish);
#ifdef _WIN32
  SetUnhandledExceptionFilter(on_unhandled);
  std::signal(SIGABRT, on_abort);
#else
  for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) {
    std::signal(sig, on_fatal);
  }
#endif
  const std::time_t now = std::time(nullptr);
  char when[64] = "";
  std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
  std::fprintf(stderr, "[log] %s, log file %s (the previous run's: %s)\n", when, path.c_str(), old.c_str());
  return g_path;
}

const std::string& log_path() { return g_path; }

void log_finish() {
  if (g_file < 0) {
    return;
  }
  std::fflush(stdout);
  std::fflush(stderr);
  // both streams back to their originals (or closed): the pipe's last writers go away, the thread reads to the end
  if (g_pipeRead >= 0) {
    for (const auto& [fd, orig] : {std::pair{g_outFd, g_origOut}, std::pair{g_errFd, g_origErr}}) {
      if (orig >= 0) {
        swv_dup2(orig, fd);
      } else {
        swv_close(fd);
      }
    }
    if (g_thread != nullptr && g_thread->joinable()) {
      g_thread->join();
    }
    swv_close(g_pipeRead);
    g_pipeRead = -1;
  }
  std::lock_guard<std::mutex> lk(g_fileMutex);
  swv_close(g_file);
  g_file = -1;
}

}  // namespace swvpc

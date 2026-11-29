// Test of platform/include/swv/u8path.h, the port's UTF-8 file-name helpers (run by installer/tests/selftest.py on
// Linux; the same program built for Windows checks the UTF-16 conversion and the \\?\ long-path form, e.g. under
// Wine: docs/bringup.md, "Session 25 — paths").
//   u8path_test DIR VAR   DIR: an existing folder to work in; VAR: an environment variable the caller set to
//                         kEnvValue below (the value is not passed as an argument: Windows' narrow argv is ANSI)
// Prints one line per check; exit status 0 when all pass.
#include "swv/u8path.h"

#include <cstdio>
#include <cstring>
#include <string>

static const char kEnvValue[] = "C:\\Users\\J\xc3\xb6rg\xe6\xa1\x9c\\AppData";  // C:\Users\Jörg桜\AppData

static int g_failed = 0;
static void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) {
    ++g_failed;
  }
}

static bool write_file(const std::string& name, const char* text) {
  FILE* f = swv::upath::fopen(name, "wb");
  if (!f) {
    return false;
  }
  const size_t n = std::strlen(text);
  const bool ok = std::fwrite(text, 1, n, f) == n;
  return std::fclose(f) == 0 && ok;
}

static std::string read_file(const std::string& name) {
  FILE* f = swv::upath::fopen(name, "rb");
  if (!f) {
    return "<none>";
  }
  char buf[256];
  const size_t n = std::fread(buf, 1, sizeof buf, f);
  std::fclose(f);
  return std::string(buf, n);
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: u8path_test DIR VAR\n");
    return 2;
  }
  namespace u = swv::upath;
  const std::string base = argv[1];
  // a name outside every single ANSI code page (Latin, Cyrillic, Japanese), with a space
  const std::string dir = base + "/J\xc3\xb6rg \xe6\xa1\x9c \xd0\x94";  // "Jörg 桜 Д"
  check(u::make_dirs(dir + "/sub"), "make_dirs with a non-ASCII name");
  check(u::is_dir(dir), "is_dir on it");
  const std::string file = dir + "/sub/\xc3\xa4\xe6\xa1\x9c.txt";  // "ä桜.txt"
  check(write_file(file, "hello"), "fopen(wb) a non-ASCII file name");
  check(u::exists(file) && u::file_size(file) == 5, "exists / file_size");
  check(read_file(file) == "hello", "fopen(rb) reads it back");
  const std::string renamed = dir + "/sub/\xd0\xa4\xd0\xb0\xd0\xb9\xd0\xbb.txt";  // "Файл.txt"
  check(u::rename(file, renamed) == 0 && !u::exists(file) && u::exists(renamed), "rename");
  check(u::str(u::path(renamed)).find("\xd0\xa4\xd0\xb0\xd0\xb9\xd0\xbb.txt") != std::string::npos,
        "str(path(s)) keeps the name");
  check(u::remove(renamed) == 0 && !u::exists(renamed), "remove");

  // beyond MAX_PATH (260): 6 levels of 50 characters
  std::string deep = dir;
  for (int i = 0; i < 6; ++i) {
    deep += "/" + std::string(45, static_cast<char>('a' + i)) + "_\xe6\xa1\x9c";  // + "_桜"
  }
  check(deep.size() > 300, "deep path is " + std::to_string(deep.size()) + " bytes");
  check(u::make_dirs(deep), "make_dirs beyond 260 characters");
  const std::string deepFile = deep + "/long_\xc3\xbc.bin";
  check(write_file(deepFile, "deep") && read_file(deepFile) == "deep", "write and read a file beyond 260 characters");
  // a long path joined with '/' after it has become \\?\ (what the case-insensitive data lookups do)
  const std::string again = u::str(u::path(deep)) + "/long_\xc3\xbc.bin";
  check(read_file(again) == "deep", "a joined '/' name below a long (prefixed) path");

  check(u::env(argv[2]) == kEnvValue, std::string("env(") + argv[2] + ") is the UTF-8 value");
  std::printf(g_failed ? "u8path_test: %d failed\n" : "u8path_test: all passed\n", g_failed);
  return g_failed ? 1 : 0;
}

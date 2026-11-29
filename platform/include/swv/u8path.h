// File names in the port are UTF-8 strings everywhere (std::string / const char*), on every system. Linux takes
// them as they are (bytes). On Windows the C library's narrow functions (fopen, stat, rename, getenv) and a
// std::filesystem::path made from a narrow string use the ANSI code page instead, which cannot name a folder such
// as C:\Users\<a name outside that code page>\...; so every file call goes through these helpers, which convert
// to UTF-16 at the Win32 boundary. Long paths: a path of 240 characters or more is given the \\?\ prefix (made
// absolute first), so the 260-character MAX_PATH limit does not apply to the files the game opens.
// docs/windows_build.md, "File names". Header only (C++17 and later); C code has installer/src/plat.c.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace swv::upath {

#ifdef _WIN32
inline std::wstring widen(const std::string& s) {
  if (s.empty()) {
    return std::wstring();
  }
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

inline std::string narrow(const std::wstring& w) {
  if (w.empty()) {
    return std::string();
  }
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

// The \\?\ form of a long path (drive or UNC); short paths and relative ones that stay short are unchanged.
inline std::wstring long_form(const std::wstring& w) {
  if (w.rfind(L"\\\\?\\", 0) == 0) {  // already long: '/' is not a separator there, so a joined "/name" is fixed
    std::wstring r = w;
    for (size_t i = 4; i < r.size(); ++i) {
      if (r[i] == L'/') {
        r[i] = L'\\';
      }
    }
    return r;
  }
  if (w.size() < 240) {
    return w;
  }
  const DWORD n = GetFullPathNameW(w.c_str(), 0, nullptr, nullptr);
  if (n == 0) {
    return w;
  }
  std::wstring full(n, L'\0');
  const DWORD m = GetFullPathNameW(w.c_str(), n, full.data(), nullptr);
  if (m == 0 || m >= n) {
    return w;
  }
  full.resize(m);
  if (full.rfind(L"\\\\", 0) == 0) {
    return L"\\\\?\\UNC\\" + full.substr(2);
  }
  if (full.size() >= 3 && full[1] == L':') {
    return L"\\\\?\\" + full;
  }
  return w;
}
#endif

// UTF-8 string -> path (Windows: UTF-16, long paths prefixed) and back.
inline std::filesystem::path path(const std::string& s) {
#ifdef _WIN32
  return std::filesystem::path(long_form(widen(s)));
#else
  return std::filesystem::path(s);
#endif
}

inline std::string str(const std::filesystem::path& p) {
#ifdef _WIN32
  return narrow(p.native());
#else
  return p.string();
#endif
}

inline FILE* open(const std::filesystem::path& p, const char* mode) {
#ifdef _WIN32
  const std::wstring m(mode, mode + std::strlen(mode));
  return ::_wfopen(p.c_str(), m.c_str());
#else
  return std::fopen(p.c_str(), mode);
#endif
}

inline FILE* fopen(const std::string& name, const char* mode) { return open(path(name), mode); }

inline int remove(const std::string& name) {
  std::error_code ec;
  return std::filesystem::remove(path(name), ec) && !ec ? 0 : -1;
}

// Replaces `to` if it exists (as rename() does on POSIX).
inline int rename(const std::string& from, const std::string& to) {
  std::error_code ec;
  std::filesystem::rename(path(from), path(to), ec);
  return ec ? -1 : 0;
}

inline bool is_dir(const std::string& name) {
  std::error_code ec;
  return !name.empty() && std::filesystem::is_directory(path(name), ec);
}

inline bool exists(const std::string& name) {
  std::error_code ec;
  return !name.empty() && std::filesystem::exists(path(name), ec);
}

// Size of a regular file, -1 if there is none.
inline long long file_size(const std::string& name) {
  std::error_code ec;
  const auto p = path(name);
  if (name.empty() || !std::filesystem::is_regular_file(p, ec)) {
    return -1;
  }
  const auto n = std::filesystem::file_size(p, ec);
  return ec ? -1 : static_cast<long long>(n);
}

inline bool make_dirs(const std::string& name) {
  std::error_code ec;
  std::filesystem::create_directories(path(name), ec);
  return std::filesystem::is_directory(path(name), ec);
}

// An environment variable as UTF-8 ("" if unset). Windows: from the process environment block
// (GetEnvironmentVariableW): the CRT's getenv is ANSI, and its _wgetenv converts the ANSI copy back in a program
// with a narrow main, which loses the characters.
inline std::string env(const char* name) {
#ifdef _WIN32
  const std::wstring w(name, name + std::strlen(name));
  std::wstring v(32768, L'\0');
  const DWORD n = GetEnvironmentVariableW(w.c_str(), v.data(), static_cast<DWORD>(v.size()));
  if (n == 0 || n >= v.size()) {
    return std::string();
  }
  v.resize(n);
  return narrow(v);
#else
  const char* v = std::getenv(name);
  return v ? std::string(v) : std::string();
#endif
}

}  // namespace swv::upath

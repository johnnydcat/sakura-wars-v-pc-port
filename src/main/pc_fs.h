// File names in the port's own code (src/main) are UTF-8 on every system, like the platform layers'
// (platform/rvl/src/fs_util.h) and aurora's. On Windows the C library's narrow functions (fopen, stat, rename)
// take the ANSI code page instead, which cannot name a folder such as C:\Users\<a name outside that code page>:
// these go through the wide functions there. Elsewhere they are the plain ones.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace swvpc::ufs {

inline std::filesystem::path path(const std::string& s) {
#ifdef _WIN32
  return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
  return std::filesystem::path(s);
#endif
}

inline std::string str(const std::filesystem::path& p) {
#ifdef _WIN32
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
#else
  return p.string();
#endif
}

inline FILE* fopen(const std::string& name, const char* mode) {
#ifdef _WIN32
  const std::wstring m(mode, mode + std::strlen(mode));
  return ::_wfopen(path(name).c_str(), m.c_str());
#else
  return std::fopen(name.c_str(), mode);
#endif
}

inline int remove(const std::string& name) {
#ifdef _WIN32
  return ::_wremove(path(name).c_str());
#else
  return std::remove(name.c_str());
#endif
}

inline int rename(const std::string& from, const std::string& to) {
#ifdef _WIN32
  return ::_wrename(path(from).c_str(), path(to).c_str());
#else
  return std::rename(from.c_str(), to.c_str());
#endif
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

// An environment variable ("" if unset). Windows: from the process environment block (GetEnvironmentVariableW;
// the CRT's _wgetenv converts its ANSI copy back in a program with a narrow main, which loses the characters).
inline std::string env(const char* name) {
#ifdef _WIN32
  const std::wstring w(name, name + std::strlen(name));
  std::wstring v(32768, L'\0');
  const unsigned long n = ::GetEnvironmentVariableW(w.c_str(), v.data(), static_cast<unsigned long>(v.size()));
  if (n == 0 || n >= v.size()) {
    return std::string();
  }
  v.resize(n);
  return str(std::filesystem::path(v));
#else
  const char* v = std::getenv(name);
  return v ? std::string(v) : std::string();
#endif
}

}  // namespace swvpc::ufs

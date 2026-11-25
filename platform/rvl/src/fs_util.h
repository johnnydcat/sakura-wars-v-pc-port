/* UTF-8 std::string <-> std::filesystem::path, and fopen on a UTF-8 path. */
#ifndef SWV_RVL_FS_UTIL_H
#define SWV_RVL_FS_UTIL_H
#include <cstdio>
#include <filesystem>
#include <cstring>
#include <string>

namespace swvfs {
namespace fs = std::filesystem;
inline fs::path p(const std::string &s) {
#ifdef _WIN32
#if __cplusplus >= 202002L
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
#else
    return fs::path(s);
#endif
}
inline std::string s(const fs::path &path) {
#ifdef _WIN32
    auto u = path.u8string();
    return std::string(u.begin(), u.end());
#else
    return path.string();
#endif
}
inline FILE *open(const fs::path &path, const char *mode) {
#ifdef _WIN32
    std::wstring m(mode, mode + strlen(mode));
    return _wfopen(path.c_str(), m.c_str());
#else
    return fopen(path.c_str(), mode);
#endif
}
} // namespace swvfs
#endif

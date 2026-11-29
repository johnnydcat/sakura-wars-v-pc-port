/* UTF-8 std::string <-> std::filesystem::path, and fopen on a UTF-8 path: the
 * shared helpers of swv/u8path.h (Windows: UTF-16 at the API, long paths). */
#ifndef SWV_RVL_FS_UTIL_H
#define SWV_RVL_FS_UTIL_H
#include "swv/u8path.h"

namespace swvfs {
namespace fs = std::filesystem;
inline fs::path p(const std::string &s) { return swv::upath::path(s); }
inline std::string s(const fs::path &path) { return swv::upath::str(path); }
inline FILE *open(const fs::path &path, const char *mode) { return swv::upath::open(path, mode); }
} // namespace swvfs
#endif

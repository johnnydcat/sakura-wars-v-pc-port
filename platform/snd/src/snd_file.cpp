// Host file access for the sound archive: game paths are resolved below swv_data_root() with a
// case-insensitive match per path component (the disc's names are mixed case, the game's are not).
#ifdef _WIN32
#include <filesystem>
#include <string.h>
#include <sys/stat.h>
#define strcasecmp _stricmp
#define fseeko _fseeki64
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#else
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#endif

#include <cstring>
#include <string>

#include "snd_engine.h"
#include "swv/platform.h"
#include "swv/u8path.h"

namespace swvsnd {

// UTF-8 names (swv/u8path.h): the data folder may be below a user name outside the ANSI code page
static bool IsDir(const std::string& p) { return swv::upath::is_dir(p); }
static bool Exists(const std::string& p) { return swv::upath::exists(p); }

std::string ResolveDataPath(const char* gamePath) {
    const char* root = swv_data_root();
    std::string cur = (root && root[0]) ? root : ".";
    // strip an Izumi-style device prefix ("def+") and leading slashes
    const char* p = gamePath;
    if (const char* plus = strchr(p, '+')) {
        if (plus - p <= 8 && !strchr(p, '/')) p = plus + 1;
    }
    while (*p == '/' || *p == '\\') p++;
    std::string rest = p;
    size_t i = 0;
    while (i <= rest.size()) {
        size_t j = rest.find_first_of("/\\", i);
        if (j == std::string::npos) j = rest.size();
        std::string comp = rest.substr(i, j - i);
        i = j + 1;
        if (comp.empty() || comp == ".") {
            if (j >= rest.size()) break;
            continue;
        }
        std::string direct = cur + "/" + comp;
        if (Exists(direct)) {
            cur = direct;
        } else {
            bool found = false;
#ifdef _WIN32
            std::error_code ec;
            for (std::filesystem::directory_iterator it(swv::upath::path(cur), ec), end; !ec && it != end; it.increment(ec)) {
                std::string name = swv::upath::str(it->path().filename());
                if (strcasecmp(name.c_str(), comp.c_str()) == 0) {
                    cur += "/";
                    cur += name;
                    found = true;
                    break;
                }
            }
#else
            if (DIR* d = opendir(cur.c_str())) {
                while (dirent* de = readdir(d)) {
                    if (strcasecmp(de->d_name, comp.c_str()) == 0) {
                        cur += "/";
                        cur += de->d_name;
                        found = true;
                        break;
                    }
                }
                closedir(d);
            }
#endif
            if (!found) return std::string();
        }
        if (j >= rest.size()) break;
        if (!IsDir(cur)) return std::string();
    }
    return cur;
}

bool ArchiveState::ReadAt(uint64_t off, void* dst, size_t n) {
    std::lock_guard<std::mutex> lk(fileMutex);
    if (!fp) return false;
    #ifdef _WIN32
    if (fseeko(fp, (__int64)off, SEEK_SET) != 0) return false;
#else
    if (fseeko(fp, off_t(off), SEEK_SET) != 0) return false;
#endif
    return fread(dst, 1, n, fp) == n;
}

}  // namespace swvsnd

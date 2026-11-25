// Host file access for the sound archive: game paths are resolved below swv_data_root() with a
// case-insensitive match per path component (the disc's names are mixed case, the game's are not).
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#include <cstring>
#include <string>

#include "snd_engine.h"
#include "swv/platform.h"

namespace swvsnd {

static bool IsDir(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
static bool Exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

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
    if (fseeko(fp, off_t(off), SEEK_SET) != 0) return false;
    return fread(dst, 1, n, fp) == n;
}

}  // namespace swvsnd

#include "afs.h"

#include <string.h>

namespace swvcri {

static inline uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

bool AfsArchive::open(const std::shared_ptr<File>& f) {
    file_ = f;
    entries_.clear();
    uint8_t hdr[8];
    if (f->read_at(0, hdr, 8) != 8 || memcmp(hdr, "AFS\0", 4) != 0) return false;
    uint32_t n = le32(hdr + 4);
    if (n == 0 || n > 0x100000) return false;
    std::vector<uint8_t> tbl((size_t)n * 8 + 8);
    if (f->read_at(8, tbl.data(), tbl.size()) != tbl.size()) return false;
    entries_.resize(n);
    uint32_t first = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        entries_[i].offset = le32(&tbl[i * 8]);
        entries_[i].size = le32(&tbl[i * 8 + 4]);
        if (entries_[i].offset && entries_[i].offset < first) first = entries_[i].offset;
        if ((int64_t)entries_[i].offset + entries_[i].size > f->size()) return false;
    }
    uint32_t nt_off = le32(&tbl[(size_t)n * 8]), nt_size = le32(&tbl[(size_t)n * 8 + 4]);
    if ((nt_off == 0 || nt_size == 0) && first != 0xFFFFFFFFu && first >= 8) {
        uint8_t alt[8];
        if (f->read_at(first - 8, alt, 8) == 8) {
            nt_off = le32(alt);
            nt_size = le32(alt + 4);
        }
    }
    if (nt_off && nt_size >= n * 0x30u && (int64_t)nt_off + nt_size <= f->size()) {
        std::vector<uint8_t> nt((size_t)n * 0x30);
        if (f->read_at(nt_off, nt.data(), nt.size()) == nt.size()) {
            for (uint32_t i = 0; i < n; i++) {
                const uint8_t* e = &nt[i * 0x30];
                memcpy(entries_[i].name, e, 32);
                entries_[i].name[32] = 0;
                snprintf(entries_[i].mtime, sizeof entries_[i].mtime, "%04u-%02u-%02u %02u:%02u:%02u",
                         le16(e + 32) % 10000u, le16(e + 34) % 100u, le16(e + 36) % 100u, le16(e + 38) % 100u,
                         le16(e + 40) % 100u, le16(e + 42) % 100u);
            }
        }
    }
    return true;
}

bool AfsArchive::range(int i, FileRange& out) const {
    const AfsEntry* e = entry(i);
    if (!e) return false;
    out.file = file_;
    out.offset = e->offset;
    out.length = e->size;
    return true;
}

}  // namespace swvcri

using namespace swvcri;

struct swv_afs {
    AfsArchive a;
};

extern "C" swv_afs* swv_afs_open(const char* host_path) {
    auto f = std::make_shared<File>();
    if (!f->open(host_path)) return nullptr;
    swv_afs* h = new swv_afs;
    if (!h->a.open(f)) {
        delete h;
        return nullptr;
    }
    return h;
}

extern "C" int swv_afs_count(const swv_afs* a) { return a ? a->a.count() : 0; }

extern "C" int swv_afs_entry(const swv_afs* a, int i, uint32_t* offset, uint32_t* size, char* name, char* mtime) {
    const AfsEntry* e = a ? a->a.entry(i) : nullptr;
    if (!e) return 0;
    if (offset) *offset = e->offset;
    if (size) *size = e->size;
    if (name) memcpy(name, e->name, 33);
    if (mtime) memcpy(mtime, e->mtime, 20);
    return 1;
}

extern "C" uint32_t swv_afs_read(swv_afs* a, int i, uint32_t off, void* buf, uint32_t n) {
    FileRange r;
    if (!a || !a->a.range(i, r)) return 0;
    return (uint32_t)r.read(off, buf, n);
}

extern "C" void swv_afs_close(swv_afs* a) { delete a; }

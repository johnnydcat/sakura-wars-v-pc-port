// AFS archive reader.
//   0x00 "AFS\0"   0x04 u32 file count n   0x08 n x {u32 offset, u32 size}   (little-endian)
//   then {u32 name table offset, u32 size} - right after the entries, or in the last 8 bytes before the
//   first file. Name table: n x 0x30 {char name[32]; u16 y, mo, d, h, mi, s; u32 (copy of a table word)}.
#pragma once

#include "cri_internal.h"

namespace swvcri {

struct AfsEntry {
    uint32_t offset = 0, size = 0;
    char name[33] = {0};
    char mtime[20] = {0};
};

class AfsArchive {
public:
    bool open(const std::shared_ptr<File>& f);
    int count() const { return (int)entries_.size(); }
    const AfsEntry* entry(int i) const { return (i >= 0 && i < count()) ? &entries_[(size_t)i] : nullptr; }
    const std::shared_ptr<File>& file() const { return file_; }
    bool range(int i, FileRange& out) const;

private:
    std::shared_ptr<File> file_;
    std::vector<AfsEntry> entries_;
};

}  // namespace swvcri

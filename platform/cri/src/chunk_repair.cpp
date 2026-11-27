/* Repair of chunk files whose chunk alignment a data mod has broken (docs/deviations/README.md, entry 5).
 * Used by File (cri_core.cpp): the game reads its data files through ADXF.
 *
 * The game's chunk files (tag[4], u32 body size, u32 header size, u32 flags; little-endian) keep every chunk at
 * a multiple of 16 bytes: the game steps from a chunk to its sibling with (end + 15) & ~15 (GnuChunk_Next) and
 * sums 16-rounded chunk sizes. The original tools pad the body of a chunk for that.
 *
 * The fan undub's rename pass (namefix.py) rewrites text tables (GTPA chunks) of 42 files and stores them with
 * the body padded to 4 only, so every chunk after such a table sits 4, 8 or 12 bytes off. The Wii program does
 * not take that either: in Dolphin the undub image logs the same "[Error][SLG][Garden] Fail _solveArmsR()" at
 * the start of every battle and goes on without the garden's resources.
 *
 * chunk_repair() puts the missing padding back: zero bytes after a GTPA chunk that starts aligned and ends
 * unaligned, with the sizes and child-offset tables of the enclosing chunks adjusted. Nothing else is touched;
 * a file without such a GTPA chunk comes back unchanged (the 12 unaligned MRS_*_DUMMY*.GRD files of the retail
 * disc do). The result is used only if every chunk of it is aligned. */
#include "cri_internal.h"

#include <cstring>
#include <vector>

namespace swvcri {

namespace {

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;

u32 rd32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
void wr32(u8 *p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

struct View {
    const u8 *b;
    size_t n;
};

/* a chunk header at o that lies within [o, end) */
bool hdr_ok(const View &v, size_t o, size_t end) {
    if (o + 16 > end) return false;
    for (int i = 0; i < 4; i++) {
        u8 c = v.b[o + i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c == ' ' || c == '_')) return false;
    }
    u64 size = rd32(v.b + o + 4), hsz = rd32(v.b + o + 8);
    return hsz >= 16 && hsz <= 0x1000 && o + hsz + size <= end;
}

/* directory chunk (flags bit 31; header: u32 count at 0x10, u32 table offset at 0x14, offsets relative to
 * the chunk): fills offs and returns true if the table is consistent */
bool dir_kids(const View &v, size_t o, std::vector<u32> &offs) {
    u32 size = rd32(v.b + o + 4), hsz = rd32(v.b + o + 8), flags = rd32(v.b + o + 12);
    if (!(flags & 0x80000000u) || hsz < 0x20) return false;
    u32 n = rd32(v.b + o + 16), toff = rd32(v.b + o + 20);
    if (n == 0 || n > 0x10000 || (u64)toff + 4ull * n > hsz) return false;
    size_t end = o + hsz + size, cur = o + hsz;
    offs.resize(n);
    for (u32 i = 0; i < n; i++) {
        u32 x = rd32(v.b + o + toff + 4 * i);
        if (o + (u64)x < cur || !hdr_ok(v, o + x, end)) return false;
        offs[i] = x;
        cur = o + x + rd32(v.b + o + x + 8) + rd32(v.b + o + x + 4);
    }
    return true;
}

/* body that is exactly a sequence of chunks */
bool seq_kids(const View &v, size_t start, size_t end, std::vector<size_t> &kids) {
    kids.clear();
    size_t o = start;
    while (o < end) {
        if (!hdr_ok(v, o, end)) return false;
        kids.push_back(o);
        o += rd32(v.b + o + 8) + rd32(v.b + o + 4);
    }
    return true;
}

struct Repair {
    View in;
    std::vector<u8> out;
    unsigned pads = 0;

    void put(size_t from, size_t to) { out.insert(out.end(), in.b + from, in.b + to); }
    void pad() {
        size_t k = (16 - out.size() % 16) % 16;
        if (k) {
            out.insert(out.end(), k, 0);
            pads++;
        }
    }

    /* Copies the chunk at o. Returns true if it ends unaligned because of a GTPA chunk at its very end that
     * was left unpadded (the caller pads behind it); with padEnd the padding goes into this chunk's own body,
     * as in the original files. */
    bool emit(size_t o, bool padEnd, int depth) {
        u32 size = rd32(in.b + o + 4), hsz = rd32(in.b + o + 8);
        size_t start = out.size(), body0 = o + hsz, end = body0 + size;
        bool tail = false;
        put(o, body0);
        std::vector<u32> offs;
        std::vector<size_t> kids;
        if (depth < 16 && dir_kids(in, o, offs)) {
            size_t cur = body0;
            std::vector<u32> moved(offs.size());
            for (size_t i = 0; i < offs.size(); i++) {
                if (tail) pad();
                put(cur, o + offs[i]);
                moved[i] = (u32)(out.size() - start);
                cur = o + offs[i] + rd32(in.b + o + offs[i] + 8) + rd32(in.b + o + offs[i] + 4);
                tail = emit(o + offs[i], false, depth + 1);
            }
            if (tail && (cur < end || padEnd)) {
                pad();
                tail = false;
            }
            put(cur, end);
            u32 toff = rd32(in.b + o + 20);
            for (size_t i = 0; i < moved.size(); i++) wr32(&out[start + toff + 4 * i], moved[i]);
        } else if (depth < 16 && size >= 16 && seq_kids(in, body0, end, kids)) {
            for (size_t i = 0; i < kids.size(); i++) tail = emit(kids[i], i + 1 < kids.size() || padEnd, depth + 1);
        } else {
            put(body0, end);
            if (!memcmp(in.b + o, "GTPA", 4) && start % 16 == 0 && out.size() % 16 != 0) {
                if (padEnd)
                    pad();
                else
                    tail = true;
            }
        }
        wr32(&out[start + 4], (u32)(out.size() - start - hsz));
        return tail;
    }
};

/* every chunk at a multiple of 16, the file a whole chunk sequence of a multiple of 16 bytes */
bool chunk_aligned(const View &v, size_t o, int depth) {
    if (o % 16) return false;
    u32 size = rd32(v.b + o + 4), hsz = rd32(v.b + o + 8);
    std::vector<u32> offs;
    std::vector<size_t> kids;
    if (depth >= 16) return true;
    if (dir_kids(v, o, offs)) {
        for (u32 x : offs)
            if (!chunk_aligned(v, o + x, depth + 1)) return false;
    } else if (size >= 16 && seq_kids(v, o + hsz, o + hsz + size, kids)) {
        for (size_t k : kids)
            if (!chunk_aligned(v, k, depth + 1)) return false;
    }
    return true;
}

bool top_chunks(const View &v, std::vector<size_t> &top) {
    size_t o = 0;
    top.clear();
    while (hdr_ok(v, o, v.n)) {
        top.push_back(o);
        o += rd32(v.b + o + 8) + rd32(v.b + o + 4);
    }
    return !top.empty() && o == v.n;
}

} // namespace

/* Cheap test on a file's size and first 16 bytes: can this be a chunk file that needs the repair? */
bool chunk_repair_candidate(const uint8_t *head, size_t headLen, uint64_t fileSize) {
    if (fileSize % 16 == 0 || fileSize < 32 || fileSize > (64u << 20) || headLen < 16) return false;
    View v{head, 16};
    for (int i = 0; i < 4; i++) {
        u8 c = head[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c == ' ' || c == '_')) return false;
    }
    u64 size = rd32(v.b + 4), hsz = rd32(v.b + 8);
    return hsz >= 16 && hsz <= 0x1000 && hsz + size <= fileSize;
}

/* Returns true and fills out (pads = number of paddings inserted) if data is a chunk file with unpadded GTPA
 * chunks and the repaired file is fully aligned; false if the file is to be used as it is. */
bool chunk_repair(const uint8_t *data, size_t n, std::vector<uint8_t> &out, unsigned *pads) {
    View v{data, n};
    std::vector<size_t> top;
    if (n < 32 || !top_chunks(v, top)) return false;
    Repair r;
    r.in = v;
    r.out.reserve(n + 64);
    for (size_t o : top) r.emit(o, true, 0);
    if (r.pads == 0) return false;
    View w{r.out.data(), r.out.size()};
    std::vector<size_t> top2;
    if (w.n % 16 != 0 || !top_chunks(w, top2)) return false;
    for (size_t o : top2)
        if (!chunk_aligned(w, o, 0)) return false;
    out.swap(r.out);
    if (pads) *pads = r.pads;
    return true;
}

} // namespace swvcri

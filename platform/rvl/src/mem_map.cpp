/* The Wii address map in the host process (PLAN decision 2b, platform_spec §2).
 *
 * MEM1 is mapped at 0x80000000 (24 MB) and MEM2 at 0x90000000 (64 MB), both
 * fixed, as early as possible: a priority-101 constructor runs before every
 * default-priority static constructor of the executable and long before
 * main() starts SDL/Dawn/the GPU driver. The OS low-memory globals the game
 * reads (bus clock at 0x800000F8) and the retail arena bounds are set here.
 *
 * Values in low memory are stored in host byte order: the PC build of the game
 * reads them with native loads. */
#include "rvl_internal.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <sys/mman.h>
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
#endif

namespace {

constexpr uintptr_t kMem1Base = 0x80000000u;
constexpr uint32_t kMem1Size = 0x01800000u;   /* 24 MB */
constexpr uintptr_t kMem2Base = 0x90000000u;
constexpr uint32_t kMem2Size = 0x04000000u;   /* 64 MB */

/* Retail arena bounds the game assumes (text_8004C920.cpp range check). */
constexpr uint32_t kMem1ArenaLo = 0x80760720u;
constexpr uint32_t kMem1ArenaHi = 0x817E3840u;
constexpr uint32_t kMem2ArenaLo = 0x90000800u;
constexpr uint32_t kMem2ArenaHi = 0x93E00800u;

int g_state = 0;   /* 0 not tried, 1 mapped, -1 failed */
uint32_t g_mem1Lo = kMem1ArenaLo, g_mem1Hi = kMem1ArenaHi;
uint32_t g_mem2Lo = kMem2ArenaLo, g_mem2Hi = kMem2ArenaHi;

inline void put32(uint32_t addr, uint32_t v) { *(volatile uint32_t *)(uintptr_t)addr = v; }

#ifndef _WIN32
void dump_overlaps(uintptr_t lo, uintptr_t hi) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        unsigned long a, b;
        if (sscanf(line, "%lx-%lx", &a, &b) == 2 && a < hi && b > lo)
            fprintf(stderr, "[rvl]   occupied: %s", line);
    }
    fclose(f);
}
#endif

bool map_fixed(uintptr_t base, uint32_t size, const char *name) {
#ifdef _WIN32
    void *p = VirtualAlloc((LPVOID)base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (p == (void *)base) return true;
    DWORD err = GetLastError();
    if (p) VirtualFree(p, 0, MEM_RELEASE);
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((LPCVOID)base, &mbi, sizeof mbi))
        fprintf(stderr, "[rvl]   region at %p: state 0x%lx, allocation base %p, size 0x%lx\n", (void *)base,
                (unsigned long)mbi.State, mbi.AllocationBase, (unsigned long)mbi.RegionSize);
    fprintf(stderr,
            "[rvl] FATAL: cannot map %s at 0x%08lx (+0x%x): VirtualAlloc error %lu. A 32-bit exe must be linked "
            "/LARGEADDRESSAWARE (-Wl,--large-address-aware) to reach addresses above 2 GB.\n",
            name, (unsigned long)base, size, (unsigned long)err);
    return false;
#else
    void *p = mmap((void *)base, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == (void *)base) return true;
    int err = errno;
    if (p != MAP_FAILED) munmap(p, size); /* old kernel: flag ignored, got a hint mapping elsewhere */
    fprintf(stderr, "[rvl] FATAL: cannot map %s at 0x%08lx (+0x%x): %s\n", name, (unsigned long)base, size,
            p == MAP_FAILED ? strerror(err) : "kernel placed the mapping elsewhere (MAP_FIXED_NOREPLACE unsupported?)");
    dump_overlaps(base, base + size);
    return false;
#endif
}

void unmap(uintptr_t base, uint32_t size) {
#ifdef _WIN32
    (void)size;
    VirtualFree((LPVOID)base, 0, MEM_RELEASE);
#else
    munmap((void *)base, size);
#endif
}

void init_lomem() {
    /* OSBootInfo (0x80000000) */
    memcpy((void *)kMem1Base, "SAKENS", 6);        /* DVDDiskID: game "SAKE", maker "NS" (disc boot.bin) */
    put32(0x80000018, 0x5D1C9EA3u);                /* Wii disc magic */
    put32(0x8000001C, 0);                          /* GameCube magic */
    put32(0x80000020, 0x0D15EA5Eu);                /* boot magic */
    put32(0x80000024, 1);                          /* boot info version */
    put32(0x80000028, kMem1Size);                  /* physical MEM1 size */
    put32(0x8000002C, 1);                          /* console type: nonzero = retail hardware */
    put32(0x80000030, kMem1ArenaLo);               /* arena lo */
    put32(0x80000034, kMem1ArenaHi);               /* arena hi */
    put32(0x80000038, 0);                          /* FST location: none (DVD is file based) */
    put32(0x8000003C, 0);                          /* FST max length */
    put32(0x800000CC, 0);                          /* TV mode: NTSC */
    put32(0x800000E4, 0);                          /* __OSCurrentThread (mirrored by the scheduler) */
    put32(0x800000F0, kMem1Size);                  /* simulated memory size */
    put32(0x800000F8, SWV_BUS_CLOCK);              /* __OSBusClock: 243 MHz, read 58x by the game */
    put32(0x800000FC, SWV_CORE_CLOCK);             /* __OSCoreClock: 729 MHz */
    /* Wii (0x80003100+) */
    put32(0x80003118, kMem2Size);                  /* physical MEM2 size */
    put32(0x8000311C, kMem2Size);                  /* simulated MEM2 size */
    put32(0x80003120, (uint32_t)(kMem2Base + kMem2Size)); /* end of MEM2 usable by the PPC */
    put32(0x80003124, kMem2ArenaLo);               /* MEM2 arena lo */
    put32(0x80003128, kMem2ArenaHi);               /* MEM2 arena hi */
    put32(0x80003138, 0x11);                       /* Hollywood revision */
    put32(0x80003140, 0x00240000u);                /* IOS version (IOS36-like) */
}

void require_mapped(const char *fn) {
    if (g_state == 0) swv_mem_init();
    if (g_state != 1) {
        fprintf(stderr, "[rvl] FATAL: %s called but MEM1/MEM2 are not mapped (swv_mem_init failed)\n", fn);
        abort();
    }
}

} // namespace

extern "C" {

int swv_mem_init(void) {
    if (g_state != 0) return g_state == 1 ? 0 : -1;
    if (!map_fixed(kMem1Base, kMem1Size, "MEM1")) {
        g_state = -1;
        return -1;
    }
    if (!map_fixed(kMem2Base, kMem2Size, "MEM2")) {
        unmap(kMem1Base, kMem1Size);
        g_state = -1;
        return -1;
    }
    /* fresh anonymous mappings are zero-filled */
    init_lomem();
    g_state = 1;
    return 0;
}

int swv_mem_mapped(void) { return g_state == 1; }

void swv_lomem_set_current_thread(OSThread *t) {
    if (g_state == 1) put32(0x800000E4, (uint32_t)(uintptr_t)t);
}

/* ---- arenas ------------------------------------------------------------ */
void *OSGetMEM1ArenaLo(void) { require_mapped(__func__); return (void *)(uintptr_t)g_mem1Lo; }
void *OSGetMEM1ArenaHi(void) { require_mapped(__func__); return (void *)(uintptr_t)g_mem1Hi; }
void *OSGetMEM2ArenaLo(void) { require_mapped(__func__); return (void *)(uintptr_t)g_mem2Lo; }
void *OSGetMEM2ArenaHi(void) { require_mapped(__func__); return (void *)(uintptr_t)g_mem2Hi; }
void OSSetMEM1ArenaLo(void *p) { g_mem1Lo = (uint32_t)(uintptr_t)p; if (g_state == 1) put32(0x80000030, g_mem1Lo); }
void OSSetMEM1ArenaHi(void *p) { g_mem1Hi = (uint32_t)(uintptr_t)p; if (g_state == 1) put32(0x80000034, g_mem1Hi); }
void OSSetMEM2ArenaLo(void *p) { g_mem2Lo = (uint32_t)(uintptr_t)p; if (g_state == 1) put32(0x80003124, g_mem2Lo); }
void OSSetMEM2ArenaHi(void *p) { g_mem2Hi = (uint32_t)(uintptr_t)p; if (g_state == 1) put32(0x80003128, g_mem2Hi); }
/* the GameCube-style arena is MEM1 */
SWV_WEAK void *OSGetArenaLo(void) { return OSGetMEM1ArenaLo(); }
SWV_WEAK void *OSGetArenaHi(void) { return OSGetMEM1ArenaHi(); }
SWV_WEAK void OSSetArenaLo(void *p) { OSSetMEM1ArenaLo(p); }
SWV_WEAK void OSSetArenaHi(void *p) { OSSetMEM1ArenaHi(p); }

static void *alloc_lo(uint32_t *lo, uint32_t size, uint32_t align) {
    if (!align) align = 32;
    uint32_t p = (*lo + align - 1) & ~(align - 1);
    *lo = (p + size + align - 1) & ~(align - 1);
    return (void *)(uintptr_t)p;
}
static void *alloc_hi(uint32_t *hi, uint32_t size, uint32_t align) {
    if (!align) align = 32;
    uint32_t p = (*hi - size) & ~(align - 1);
    *hi = p;
    return (void *)(uintptr_t)p;
}
void *OSAllocFromMEM1ArenaLo(u32 size, u32 align) { require_mapped(__func__); return alloc_lo(&g_mem1Lo, size, align); }
void *OSAllocFromMEM1ArenaHi(u32 size, u32 align) { require_mapped(__func__); return alloc_hi(&g_mem1Hi, size, align); }
void *OSAllocFromMEM2ArenaLo(u32 size, u32 align) { require_mapped(__func__); return alloc_lo(&g_mem2Lo, size, align); }
void *OSAllocFromMEM2ArenaHi(u32 size, u32 align) { require_mapped(__func__); return alloc_hi(&g_mem2Hi, size, align); }
SWV_WEAK void *OSAllocFromArenaLo(u32 size, u32 align) { return OSAllocFromMEM1ArenaLo(size, align); }
SWV_WEAK void *OSAllocFromArenaHi(u32 size, u32 align) { return OSAllocFromMEM1ArenaHi(size, align); }

/* address translation: identity mapping of the cached mirrors */
SWV_WEAK u32 OSCachedToPhysical(const void *p) { return (u32)(uintptr_t)p & 0x3FFFFFFFu; }
SWV_WEAK void *OSPhysicalToCached(u32 pa) { return (void *)(uintptr_t)(pa | 0x80000000u); }
SWV_WEAK void *OSPhysicalToUncached(u32 pa) { return (void *)(uintptr_t)(pa | 0x80000000u); }
SWV_WEAK void *OSCachedToUncached(const void *p) { return (void *)p; }
SWV_WEAK void *OSUncachedToCached(const void *p) { return (void *)p; }
SWV_WEAK u32 OSGetPhysicalMemSize(void) { return kMem1Size; }
u32 OSGetPhysicalMem2Size(void) { return kMem2Size; }
u32 OSGetConsoleSimulatedMemSize(void) { return kMem1Size; }
u32 OSGetConsoleSimulatedMem2Size(void) { return kMem2Size; }

} // extern "C"

/* Map as early as possible. Shared libraries' constructors (libc, libstdc++,
 * libvulkan loader...) run earlier, but none of them reserves large ranges. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((constructor(101))) static void swv_mem_early_ctor(void) {
    const char *e = getenv("SWV_MEM_NO_EARLY_MAP");
    if (e && *e == '1') return;
    swv_mem_init();
}
#endif

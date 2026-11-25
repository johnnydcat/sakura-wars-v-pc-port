/* MEM frame heap and unit heap, written for the PC against the decomp's
 * Petari-derived heapCommon.h (the exp heap, heap list and allocator are the
 * decomp's own src/RVL_SDK/mem files, compiled unchanged). The decomp's
 * mem_frameHeap.c is from a different SDK header set (ogws) and has no unit
 * heap, so these follow the RVL SDK behaviour instead:
 *   frame heap: allocate from the head (align > 0) or tail (align < 0), free
 *     head/tail/all, record/restore named states, adjust, resize the last head
 *     block;
 *   unit heap: fixed-size blocks in a free list.
 * Compiled with platform/rvl/shim first on the include path. */
#include "revolution/mem/allocator.h"
#include "revolution/mem/heapCommon.h"
#include "revolution/mem/expHeap.h"

s32 __abs(s32 x) { return x < 0 ? -x : x; }

#define MEM_FRMHEAP_SIGNATURE 0x46524D48u /* 'FRMH' */
#define MEM_UNTHEAP_SIGNATURE 0x554E5448u /* 'UNTH' */
#define MEM_FRMHEAP_FREE_HEAD 1
#define MEM_FRMHEAP_FREE_TAIL 2
#define MEM_FRMHEAP_FREE_ALL 3

typedef struct MEMiFrmHeapState {
    u32 tagName;
    void *headAllocator;
    void *tailAllocator;
    struct MEMiFrmHeapState *pPrevState;
} MEMiFrmHeapState;

typedef struct MEMiFrmHeapHead {
    void *headAllocator;
    void *tailAllocator;
    MEMiFrmHeapState *pState;
} MEMiFrmHeapHead;

static MEMiFrmHeapHead *frm(MEMHeapHandle h) { return (MEMiFrmHeapHead *)AddU32ToPtr(h, sizeof(MEMiHeapHead)); }

MEMHeapHandle MEMCreateFrmHeapEx(void *start, u32 size, u16 opt) {
    void *end = RoundDownPtr(AddU32ToPtr(start, size), 4);
    start = RoundUpPtr(start, 4);
    if (GetUIntPtr(start) > GetUIntPtr(end) ||
        GetOffsetFromPtr(start, end) < sizeof(MEMiHeapHead) + sizeof(MEMiFrmHeapHead))
        return NULL;
    MEMiHeapHead *h = (MEMiHeapHead *)start;
    MEMiFrmHeapHead *f = frm(h);
    MEMiInitHeapHead(h, MEM_FRMHEAP_SIGNATURE, AddU32ToPtr(f, sizeof(MEMiFrmHeapHead)), end, opt);
    f->headAllocator = h->heapStart;
    f->tailAllocator = h->heapEnd;
    f->pState = NULL;
    return h;
}

void *MEMDestroyFrmHeap(MEMHeapHandle h) {
    MEMiFinalizeHeap(h);
    return h;
}

void *MEMAllocFromFrmHeapEx(MEMHeapHandle h, u32 size, int align) {
    MEMiFrmHeapHead *f = frm(h);
    void *mem = NULL;
    if (size == 0) size = 1;
    size = RoundUp(size, 4);
    LockHeap(h);
    if (align >= 0) {
        if (align < 4) align = 4;
        void *p = RoundUpPtr(f->headAllocator, align);
        void *e = AddU32ToPtr(p, size);
        if (GetUIntPtr(e) <= GetUIntPtr(f->tailAllocator)) {
            FillAllocMemory(h, f->headAllocator, GetOffsetFromPtr(f->headAllocator, e));
            f->headAllocator = e;
            mem = p;
        }
    } else {
        int a = -align;
        if (a < 4) a = 4;
        void *p = RoundDownPtr(SubU32ToPtr(f->tailAllocator, size), a);
        if (GetUIntPtr(p) >= GetUIntPtr(f->headAllocator) && GetUIntPtr(p) <= GetUIntPtr(f->tailAllocator)) {
            FillAllocMemory(h, p, GetOffsetFromPtr(p, f->tailAllocator));
            f->tailAllocator = p;
            mem = p;
        }
    }
    UnlockHeap(h);
    return mem;
}

void MEMFreeToFrmHeap(MEMHeapHandle h, int mode) {
    MEMiFrmHeapHead *f = frm(h);
    LockHeap(h);
    if (mode & MEM_FRMHEAP_FREE_HEAD) {
        f->headAllocator = h->heapStart;
        f->pState = NULL;
    }
    if (mode & MEM_FRMHEAP_FREE_TAIL) {
        f->tailAllocator = h->heapEnd;
        f->pState = NULL;
    }
    UnlockHeap(h);
}

u32 MEMGetAllocatableSizeForFrmHeapEx(MEMHeapHandle h, int align) {
    MEMiFrmHeapHead *f = frm(h);
    u32 r = 0;
    align = __abs(align);
    if (align < 4) align = 4;
    int lv = OSDisableInterrupts();
    void *p = RoundUpPtr(f->headAllocator, align);
    if (GetUIntPtr(p) <= GetUIntPtr(f->tailAllocator)) r = GetOffsetFromPtr(p, f->tailAllocator);
    OSRestoreInterrupts(lv);
    return r;
}

BOOL MEMRecordStateForFrmHeap(MEMHeapHandle h, u32 tag) {
    MEMiFrmHeapHead *f = frm(h);
    BOOL ok = FALSE;
    LockHeap(h);
    void *old = f->headAllocator;
    void *p = RoundUpPtr(f->headAllocator, 4);
    void *e = AddU32ToPtr(p, sizeof(MEMiFrmHeapState));
    if (GetUIntPtr(e) <= GetUIntPtr(f->tailAllocator)) {
        MEMiFrmHeapState *s = (MEMiFrmHeapState *)p;
        f->headAllocator = e;
        s->tagName = tag;
        s->headAllocator = old;
        s->tailAllocator = f->tailAllocator;
        s->pPrevState = f->pState;
        f->pState = s;
        ok = TRUE;
    }
    UnlockHeap(h);
    return ok;
}

BOOL MEMFreeByStateToFrmHeap(MEMHeapHandle h, u32 tag) {
    MEMiFrmHeapHead *f = frm(h);
    BOOL ok = FALSE;
    LockHeap(h);
    MEMiFrmHeapState *s = f->pState;
    if (tag != 0)
        while (s && s->tagName != tag) s = s->pPrevState;
    if (s) {
        f->headAllocator = s->headAllocator;
        f->tailAllocator = s->tailAllocator;
        f->pState = s->pPrevState;
        ok = TRUE;
    }
    UnlockHeap(h);
    return ok;
}

u32 MEMAdjustFrmHeap(MEMHeapHandle h) {
    MEMiFrmHeapHead *f = frm(h);
    u32 r = 0;
    LockHeap(h);
    if (GetUIntPtr(f->tailAllocator) == GetUIntPtr(h->heapEnd)) {
        h->heapEnd = f->headAllocator;
        f->tailAllocator = f->headAllocator;
        r = GetOffsetFromPtr(h, h->heapEnd);
    }
    UnlockHeap(h);
    return r;
}

u32 MEMResizeForMBlockFrmHeap(MEMHeapHandle h, void *block, u32 size) {
    MEMiFrmHeapHead *f = frm(h);
    u32 r = 0;
    size = RoundUp(size, 4);
    LockHeap(h);
    if (GetUIntPtr(block) < GetUIntPtr(f->headAllocator) && GetUIntPtr(block) >= GetUIntPtr(h->heapStart)) {
        void *e = AddU32ToPtr(block, size);
        if (GetUIntPtr(e) <= GetUIntPtr(f->tailAllocator)) {
            f->headAllocator = e;
            r = size;
        }
    }
    UnlockHeap(h);
    return r;
}

/* ---- unit heap ---------------------------------------------------------- */
typedef struct MEMiUntHeapMBlockHead { struct MEMiUntHeapMBlockHead *pMBlkHdNext; } MEMiUntHeapMBlockHead;
typedef struct MEMiUntMBlockList { MEMiUntHeapMBlockHead *head; } MEMiUntMBlockList;
typedef struct MEMiUntHeapHead {
    MEMiUntMBlockList mbFreeList;
    u32 mBlkSize;
} MEMiUntHeapHead;

static MEMiUntHeapHead *unt(MEMHeapHandle h) { return (MEMiUntHeapHead *)AddU32ToPtr(h, sizeof(MEMiHeapHead)); }

MEMHeapHandle MEMCreateUnitHeapEx(void *start, u32 size, u32 unitSize, int align, u16 opt) {
    if (align < 4) align = 4;
    void *end = RoundDownPtr(AddU32ToPtr(start, size), 4);
    start = RoundUpPtr(start, 4);
    unitSize = RoundUp(unitSize, align);
    MEMiHeapHead *h = (MEMiHeapHead *)start;
    MEMiUntHeapHead *u = unt(h);
    void *first = RoundUpPtr(AddU32ToPtr(u, sizeof(MEMiUntHeapHead)), align);
    if (GetUIntPtr(first) > GetUIntPtr(end)) return NULL;
    u32 n = GetOffsetFromPtr(first, end) / unitSize;
    if (n == 0) return NULL;
    void *last = AddU32ToPtr(first, n * unitSize);
    MEMiInitHeapHead(h, MEM_UNTHEAP_SIGNATURE, first, last, opt);
    u->mBlkSize = unitSize;
    u->mbFreeList.head = (MEMiUntHeapMBlockHead *)first;
    MEMiUntHeapMBlockHead *b = u->mbFreeList.head;
    for (u32 i = 0; i + 1 < n; ++i) {
        b->pMBlkHdNext = (MEMiUntHeapMBlockHead *)AddU32ToPtr(b, unitSize);
        b = b->pMBlkHdNext;
    }
    b->pMBlkHdNext = NULL;
    return h;
}

void *MEMDestroyUnitHeap(MEMHeapHandle h) {
    MEMiFinalizeHeap(h);
    return h;
}

void *MEMAllocFromUnitHeap(MEMHeapHandle h) {
    MEMiUntHeapHead *u = unt(h);
    LockHeap(h);
    MEMiUntHeapMBlockHead *b = u->mbFreeList.head;
    if (b) {
        u->mbFreeList.head = b->pMBlkHdNext;
        FillAllocMemory(h, b, u->mBlkSize);
    }
    UnlockHeap(h);
    return b;
}

void MEMFreeToUnitHeap(MEMHeapHandle h, void *block) {
    if (!block) return;
    MEMiUntHeapHead *u = unt(h);
    LockHeap(h);
    MEMiUntHeapMBlockHead *b = (MEMiUntHeapMBlockHead *)block;
    b->pMBlkHdNext = u->mbFreeList.head;
    u->mbFreeList.head = b;
    UnlockHeap(h);
}

u32 MEMCountFreeBlockForUnitHeap(MEMHeapHandle h) {
    MEMiUntHeapHead *u = unt(h);
    u32 n = 0;
    LockHeap(h);
    for (MEMiUntHeapMBlockHead *b = u->mbFreeList.head; b; b = b->pMBlkHdNext) ++n;
    UnlockHeap(h);
    return n;
}

u32 MEMCalcHeapSizeForUnitHeap(u32 unitSize, u32 unitNum, int align) {
    if (align < 4) align = 4;
    return sizeof(MEMiHeapHead) + sizeof(MEMiUntHeapHead) + (align - 4) + unitNum * RoundUp(unitSize, align);
}

/* ---- allocators for the frame and unit heaps ----------------------------- */
static void *AllocatorAllocForFrmHeap_(MEMAllocator *a, u32 size) {
    return MEMAllocFromFrmHeapEx((MEMHeapHandle)a->pHeap, size, (int)a->heapParam1);
}
static void AllocatorFreeForFrmHeap_(MEMAllocator *a, void *p) { (void)a; (void)p; }
static void *AllocatorAllocForUnitHeap_(MEMAllocator *a, u32 size) {
    MEMiUntHeapHead *u = unt((MEMHeapHandle)a->pHeap);
    return size > u->mBlkSize ? NULL : MEMAllocFromUnitHeap((MEMHeapHandle)a->pHeap);
}
static void AllocatorFreeForUnitHeap_(MEMAllocator *a, void *p) { MEMFreeToUnitHeap((MEMHeapHandle)a->pHeap, p); }

void MEMInitAllocatorForFrmHeap(MEMAllocator *a, MEMHeapHandle h, int align) {
    static const MEMAllocatorFunc f = {AllocatorAllocForFrmHeap_, AllocatorFreeForFrmHeap_};
    a->pFunc = &f;
    a->pHeap = h;
    a->heapParam1 = (u32)align;
    a->heapParam2 = 0;
}
void MEMInitAllocatorForUnitHeap(MEMAllocator *a, MEMHeapHandle h) {
    static const MEMAllocatorFunc f = {AllocatorAllocForUnitHeap_, AllocatorFreeForUnitHeap_};
    a->pFunc = &f;
    a->pHeap = h;
    a->heapParam1 = 0;
    a->heapParam2 = 0;
}

/* exp-heap entry points the decomp's mem_expHeap.c does not include */
u16 MEMSetGroupIDForExpHeap(MEMHeapHandle h, u16 id) {
    MEMiExpHeapHead *e = (MEMiExpHeapHead *)AddU32ToPtr(h, sizeof(MEMiHeapHead));
    u16 old = e->groupID;
    e->groupID = id;
    return old;
}
u32 MEMGetSizeForMBlockExpHeap(const void *block) {
    return ((const MEMiExpHeapMBlockHead *)SubU32ToPtr((void *)block, sizeof(MEMiExpHeapMBlockHead)))->blockSize;
}
u32 MEMGetTotalFreeSizeForExpHeap(MEMHeapHandle h) {
    MEMiExpHeapHead *e = (MEMiExpHeapHead *)AddU32ToPtr(h, sizeof(MEMiHeapHead));
    u32 n = 0;
    LockHeap(h);
    for (MEMiExpHeapMBlockHead *b = e->mbFreeList.head; b; b = b->next) n += b->blockSize;
    UnlockHeap(h);
    return n;
}

// tools/rvl_test: tests for platform/rvl (workstream E). Run: build-rvl/platform/rvl/rvl_test/rvl_test
// Optional env: SWV_TEST_DISC=<dir with DISK1/> (else SWV_DATA, else ../SakuraWarsVWii/DATA/files relative to the
//               working directory, i.e. next to the port when run from its root; no disc: those tests SKIP),
//               SWV_TEST_FST=<sys/fst.bin> to compare entry numbers with the real disc FST.
#include "rvl_types.h"
#include "swv/rvl.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

extern "C" {
BOOL OSCreateThread(OSThread *, void *(*)(void *), void *, void *, u32, OSPriority, u16);
s32 OSResumeThread(OSThread *);
s32 OSSuspendThread(OSThread *);
void OSCancelThread(OSThread *);
void OSExitThread(void *);
BOOL OSJoinThread(OSThread *, void **);
BOOL OSIsThreadTerminated(OSThread *);
OSThread *OSGetCurrentThread(void);
void OSYieldThread(void);
void OSSleepTicks(OSTime);
void OSInitThreadQueue(OSThreadQueue *);
void OSSleepThread(OSThreadQueue *);
void OSWakeupThread(OSThreadQueue *);
BOOL OSSetThreadPriority(OSThread *, OSPriority);
OSThread *OSSetIdleFunction(void (*)(void *), void *, void *, u32);
OSThread *OSGetIdleThread(void);
void OSInitMutex(OSMutex *);
void OSLockMutex(OSMutex *);
void OSUnlockMutex(OSMutex *);
BOOL OSTryLockMutex(OSMutex *);
void OSInitCond(OSCond *);
void OSWaitCond(OSCond *, OSMutex *);
void OSSignalCond(OSCond *);
void OSInitMessageQueue(OSMessageQueue *, OSMessage *, s32);
BOOL OSSendMessage(OSMessageQueue *, OSMessage, s32);
BOOL OSJamMessage(OSMessageQueue *, OSMessage, s32);
BOOL OSReceiveMessage(OSMessageQueue *, OSMessage *, s32);
void OSCreateAlarm(OSAlarm *);
void OSSetAlarm(OSAlarm *, OSTime, OSAlarmHandler);
void OSSetPeriodicAlarm(OSAlarm *, OSTime, OSTime, OSAlarmHandler);
void OSCancelAlarm(OSAlarm *);
void OSSetAlarmUserData(OSAlarm *, void *);
void *OSGetAlarmUserData(const OSAlarm *);
int OSDisableInterrupts(void);
int OSRestoreInterrupts(int);
OSTime OSGetTime(void);
OSTick OSGetTick(void);
void *OSGetMEM1ArenaLo(void);
void *OSGetMEM1ArenaHi(void);
void *OSGetMEM2ArenaLo(void);
void *OSGetMEM2ArenaHi(void);
void OSSetMEM1ArenaLo(void *);
void OSSetMEM2ArenaLo(void *);
void DVDInit(void);
BOOL DVDOpen(const char *, DVDFileInfo *);
BOOL DVDFastOpen(s32, DVDFileInfo *);
BOOL DVDClose(DVDFileInfo *);
s32 DVDConvertPathToEntrynum(const char *);
s32 DVDReadPrio(DVDFileInfo *, void *, s32, s32, s32);
BOOL DVDReadAsyncPrio(DVDFileInfo *, void *, s32, s32, DVDCallback, s32);
s32 DVDGetCommandBlockStatus(const DVDCommandBlock *);
s32 DVDCancel(DVDCommandBlock *);
s32 DVDCancelAll(void);
s32 NANDInit(void);
s32 NANDGetHomeDir(char *);
s32 NANDCreateAsync(const char *, u8, u8, NANDCallback, NANDCommandBlock *);
s32 NANDOpenAsync(const char *, NANDFileInfo *, u8, NANDCallback, NANDCommandBlock *);
s32 NANDWriteAsync(NANDFileInfo *, const void *, u32, NANDCallback, NANDCommandBlock *);
s32 NANDReadAsync(NANDFileInfo *, void *, u32, NANDCallback, NANDCommandBlock *);
s32 NANDCloseAsync(NANDFileInfo *, NANDCallback, NANDCommandBlock *);
s32 NANDMoveAsync(const char *, const char *, NANDCallback, NANDCommandBlock *);
s32 NANDGetStatusAsync(const char *, NANDStatus *, NANDCallback, NANDCommandBlock *);
s32 NANDDeleteAsync(const char *, NANDCallback, NANDCommandBlock *);
s32 NANDCheckAsync(u32, u32, u32 *, NANDCallback, NANDCommandBlock *);
s32 NANDCreate(const char *, u8, u8);
void NANDInitBanner(NANDBanner *, u32, const u16 *, const u16 *);
void *MEMCreateExpHeapEx(void *, u32, u16);
void MEMInitAllocatorForExpHeap(void *, void *, int);
void *MEMAllocFromAllocator(void *, u32);
void MEMFreeToAllocator(void *, void *);
u32 MEMGetAllocatableSizeForExpHeapEx(void *, int);
void *MEMAllocFromExpHeapEx(void *, u32, int);
void MEMFreeToExpHeap(void *, void *);
void *MEMCreateFrmHeapEx(void *, u32, u16);
void *MEMAllocFromFrmHeapEx(void *, u32, int);
BOOL MEMRecordStateForFrmHeap(void *, u32);
BOOL MEMFreeByStateToFrmHeap(void *, u32);
void *MEMCreateUnitHeapEx(void *, u32, u32, int, u16);
void *MEMAllocFromUnitHeap(void *);
u32 MEMCountFreeBlockForUnitHeap(void *);
void *__construct_new_array(void *, void *(*)(void *, short), void *(*)(void *, short), u32, u32);
void __destroy_new_array(void *, void *(*)(void *, short));
void __construct_array(void *, void *(*)(void *, short), void *(*)(void *, short), u32, u32);
void __destroy_arr(void *, void *(*)(void *, short), u32, u32);
s32 __ptmf_test(const void *);
u32 __cvt_fp2unsigned(f64);
extern u32 lbl_803C9750[4];
s32 HBMCalc(const void *);
s32 HBMGetSelectBtnNum(void);
u8 SCGetLanguage(void);
u8 SCGetAspectRatio(void);
u8 SCGetSoundMode(void);
}

namespace {
int g_fail = 0, g_pass = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (c) ++g_pass;                                                      \
        else { ++g_fail; fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } \
    } while (0)

const OSTime kTicksPerMs = 243000000 / 4 / 1000;
OSTime ms(double v) { return (OSTime)(v * kTicksPerMs); }

double now_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
void host_spin_ms(double v) { /* burn CPU without any SDK call */
    double t = now_ms() + v;
    while (now_ms() < t) {}
}

std::string g_log;
void L(const char *s) { g_log += s; }

struct Thr {
    OSThread t;
    u8 stack[4096];
};
Thr *new_thr() { return new Thr(); }

void *noop_main(void *) { return nullptr; }

/* ---- memory map ---------------------------------------------------------- */
void test_memmap() {
    printf("[memmap]\n");
    CHECK(sizeof(void *) == 4);
    CHECK(swv_mem_init() == 0);
    CHECK(swv_mem_mapped());
    CHECK(*(volatile u32 *)0x800000F8 == 243000000u);
    CHECK(*(volatile u32 *)0x800000FC == 729000000u);
    CHECK(*(volatile u32 *)0x80000028 == 0x01800000u);
    CHECK(memcmp((void *)0x80000000, "SAKENS", 6) == 0);
    /* game-style tick math */
    CHECK((*(u32 *)0x800000F8 / 4) / 1000 == 60750u);
    CHECK(OSGetMEM1ArenaLo() == (void *)0x80760720 && OSGetMEM1ArenaHi() == (void *)0x817E3840);
    CHECK(OSGetMEM2ArenaLo() == (void *)0x90000800 && OSGetMEM2ArenaHi() == (void *)0x93E00800);
    /* whole ranges writable */
    volatile u32 *a = (volatile u32 *)0x817FFFFC, *b = (volatile u32 *)0x93FFFFFC, *c = (volatile u32 *)0x90000000;
    *a = 0x11223344u;
    *b = 0x55667788u;
    *c = 0x99AABBCCu;
    CHECK(*a == 0x11223344u && *b == 0x55667788u && *c == 0x99AABBCCu);
    /* the game's MEM1/MEM2 pointer range check (text_8004C920.cpp) */
    u8 *p1 = (u8 *)OSGetMEM1ArenaLo() + 0x100, *p2 = (u8 *)OSGetMEM2ArenaLo() + 0x100;
    CHECK(!((p1 < (u8 *)0x80760720 || p1 > (u8 *)0x817E3840) && (p1 < (u8 *)0x90000800 || p1 > (u8 *)0x93E00800)));
    CHECK(!((p2 < (u8 *)0x80760720 || p2 > (u8 *)0x817E3840) && (p2 < (u8 *)0x90000800 || p2 > (u8 *)0x93E00800)));
#ifdef __linux__
    std::ifstream maps("/proc/self/maps");
    std::string line;
    bool m1 = false, m2 = false;
    while (std::getline(maps, line)) {
        if (line.rfind("80000000-81800000", 0) == 0) m1 = true;
        if (line.rfind("90000000-94000000", 0) == 0) m2 = true;
    }
    CHECK(m1 && m2);
    printf("  MEM1 80000000-81800000 %s, MEM2 90000000-94000000 %s in /proc/self/maps\n", m1 ? "mapped" : "MISSING",
           m2 ? "mapped" : "MISSING");
#endif
}

/* ---- scheduler ------------------------------------------------------------ */
void *log_main(void *arg) {
    L((const char *)arg);
    return nullptr;
}

void test_priority() {
    printf("[priority]\n");
    g_log.clear();
    Thr *lo = new_thr(), *hi = new_thr();
    CHECK(OSCreateThread(&lo->t, log_main, (void *)"L", lo->stack + 4096, 4096, 20, 0));
    CHECK(OSCreateThread(&hi->t, log_main, (void *)"H", hi->stack + 4096, 4096, 10, 0));
    CHECK(OSGetCurrentThread()->priority == 16);
    OSResumeThread(&lo->t); /* lower priority: must not run yet */
    L("a");
    OSResumeThread(&hi->t); /* higher priority: runs inside OSResumeThread */
    L("b");
    OSSleepTicks(ms(2)); /* main blocks: L runs */
    L("c");
    CHECK(g_log == "aHbLc");
    printf("  order: %s (expected aHbLc)\n", g_log.c_str());
    void *v = (void *)1;
    CHECK(OSJoinThread(&lo->t, &v) && v == nullptr);
    CHECK(OSJoinThread(&hi->t, nullptr));
    CHECK(OSIsThreadTerminated(&lo->t));
    delete lo;
    delete hi;
}

void *rr_main(void *arg) {
    for (int i = 0; i < 3; ++i) {
        L((const char *)arg);
        OSYieldThread();
    }
    return nullptr;
}

void test_round_robin() {
    printf("[round robin]\n");
    g_log.clear();
    Thr *a = new_thr(), *b = new_thr();
    OSCreateThread(&a->t, rr_main, (void *)"A", a->stack + 4096, 4096, 16, 0);
    OSCreateThread(&b->t, rr_main, (void *)"B", b->stack + 4096, 4096, 16, 0);
    OSResumeThread(&a->t);
    OSResumeThread(&b->t);
    CHECK(g_log.empty()); /* equal priority: no preemption of main */
    for (int i = 0; i < 4; ++i) {
        L("m");
        OSYieldThread();
    }
    OSJoinThread(&a->t, nullptr);
    OSJoinThread(&b->t, nullptr);
    printf("  order: %s (expected mABmABmABm)\n", g_log.c_str());
    CHECK(g_log == "mABmABmABm");
    delete a;
    delete b;
}

std::atomic<int> g_counter{0};
std::atomic<bool> g_stop{false};
OSMutex g_mtx;
void *busy_main(void *) {
    while (!g_stop) {
        OSLockMutex(&g_mtx); /* scheduling point */
        g_counter++;
        OSUnlockMutex(&g_mtx);
    }
    return nullptr;
}

void test_preempt_at_block() {
    printf("[preemption at block / exclusivity]\n");
    OSInitMutex(&g_mtx);
    g_counter = 0;
    g_stop = false;
    Thr *t = new_thr();
    OSCreateThread(&t->t, busy_main, nullptr, t->stack + 4096, 4096, 25, 0);
    OSResumeThread(&t->t);
    CHECK(g_counter == 0); /* lower priority: not running while main runs */
    double t0 = now_ms();
    OSSleepTicks(ms(5)); /* main blocks: the busy thread runs; main preempts it on wake */
    double slept = now_ms() - t0;
    int c1 = g_counter;
    host_spin_ms(20); /* main holds the token: the busy thread must not advance */
    int c2 = g_counter;
    printf("  slept %.2f ms, busy thread ran %d iterations, then %d while main spun\n", slept, c1, c2 - c1);
    CHECK(c1 > 0);
    CHECK(c2 == c1);
    CHECK(slept >= 4.9 && slept < 50);
    g_stop = true;
    OSJoinThread(&t->t, nullptr);
    delete t;
}

/* GnkBatchThread pattern: same priority as main, self-suspends, resumed every frame */
int g_jobs = 0;
OSThread *g_batch;
void *batch_main(void *) {
    for (;;) {
        g_jobs++;
        OSSuspendThread(g_batch);
    }
    return nullptr;
}

void test_suspend_resume() {
    printf("[suspend/resume: batch thread pattern]\n");
    Thr *t = new_thr();
    g_batch = &t->t;
    g_jobs = 0;
    OSCreateThread(&t->t, batch_main, nullptr, t->stack + 4096, 4096, 16, 1);
    for (int frame = 0; frame < 5; ++frame) {
        OSResumeThread(&t->t); /* ready, equal priority: runs when main blocks */
        CHECK(g_jobs == frame);
        OSResumeThread(&t->t); /* resume on a ready thread only decrements (clamped) */
        OSSleepTicks(ms(1));   /* "vsync": the batch job runs once */
        CHECK(g_jobs == frame + 1);
    }
    CHECK(t->t.suspend == 1);
    OSCancelThread(&t->t);
    CHECK(OSIsThreadTerminated(&t->t));
    OSSleepTicks(ms(1));
    delete t;
}

OSMutex g_pm;
OSThread *g_low;
s32 g_lowPrioWhileBlocked = -1;
void *pi_low(void *) {
    OSLockMutex(&g_pm);
    L("l");
    OSSleepTicks(ms(3)); /* high thread arrives and blocks on the mutex */
    g_lowPrioWhileBlocked = g_low->priority;
    L("u");
    OSUnlockMutex(&g_pm); /* high runs at once */
    L("e");
    return nullptr;
}
void *pi_high(void *) {
    L("h");
    OSLockMutex(&g_pm);
    L("H");
    OSUnlockMutex(&g_pm);
    return nullptr;
}

void test_mutex_inherit() {
    printf("[mutex + priority inheritance]\n");
    g_log.clear();
    OSInitMutex(&g_pm);
    Thr *lo = new_thr(), *hi = new_thr();
    g_low = &lo->t;
    OSCreateThread(&lo->t, pi_low, nullptr, lo->stack + 4096, 4096, 20, 0);
    OSCreateThread(&hi->t, pi_high, nullptr, hi->stack + 4096, 4096, 12, 0);
    OSResumeThread(&lo->t);
    OSSleepTicks(ms(1)); /* low locks and sleeps */
    OSResumeThread(&hi->t); /* high (12) preempts main, blocks on the mutex */
    OSJoinThread(&hi->t, nullptr);
    OSJoinThread(&lo->t, nullptr);
    printf("  order: %s, low's priority while high waited: %d (expected 12), after: %d\n", g_log.c_str(),
           (int)g_lowPrioWhileBlocked, (int)lo->t.priority);
    CHECK(g_log == "lhuHe");
    CHECK(g_lowPrioWhileBlocked == 12);
    CHECK(lo->t.priority == 20);
    CHECK(!OSTryLockMutex(&g_pm) || (OSUnlockMutex(&g_pm), true));
    delete lo;
    delete hi;
}

OSMutex g_cm;
OSCond g_cv;
int g_ready = 0;
void *cond_main(void *) {
    OSLockMutex(&g_cm);
    while (!g_ready) OSWaitCond(&g_cv, &g_cm);
    L("w");
    OSUnlockMutex(&g_cm);
    return nullptr;
}

void test_cond() {
    printf("[cond]\n");
    g_log.clear();
    OSInitMutex(&g_cm);
    OSInitCond(&g_cv);
    g_ready = 0;
    Thr *t = new_thr();
    OSCreateThread(&t->t, cond_main, nullptr, t->stack + 4096, 4096, 10, 0);
    OSResumeThread(&t->t); /* runs, waits */
    CHECK(g_log.empty());
    OSLockMutex(&g_cm);
    g_ready = 1;
    OSSignalCond(&g_cv); /* waiter needs the mutex: still blocked */
    CHECK(g_log.empty());
    OSUnlockMutex(&g_cm); /* now it runs */
    CHECK(g_log == "w");
    OSJoinThread(&t->t, nullptr);
    delete t;
}

/* ---- message queues ------------------------------------------------------- */
OSMessageQueue g_mq;
OSMessage g_mqBuf[2];
std::vector<int> g_got;
void *consumer(void *) {
    for (int i = 0; i < 6; ++i) {
        OSMessage m;
        OSReceiveMessage(&g_mq, &m, 1);
        g_got.push_back((int)(intptr_t)m);
    }
    return nullptr;
}

void test_msgq() {
    printf("[message queue]\n");
    OSInitMessageQueue(&g_mq, g_mqBuf, 2);
    OSMessage m;
    CHECK(!OSReceiveMessage(&g_mq, &m, 0)); /* empty, no block */
    CHECK(OSSendMessage(&g_mq, (OSMessage)1, 0));
    CHECK(OSSendMessage(&g_mq, (OSMessage)2, 0));
    CHECK(!OSSendMessage(&g_mq, (OSMessage)3, 0)); /* full */
    CHECK(OSReceiveMessage(&g_mq, &m, 0) && m == (OSMessage)1);
    CHECK(OSJamMessage(&g_mq, (OSMessage)9, 0));
    CHECK(OSReceiveMessage(&g_mq, &m, 0) && m == (OSMessage)9);
    CHECK(OSReceiveMessage(&g_mq, &m, 0) && m == (OSMessage)2);
    g_got.clear();
    Thr *t = new_thr();
    OSCreateThread(&t->t, consumer, nullptr, t->stack + 4096, 4096, 20, 0); /* lower priority consumer */
    OSResumeThread(&t->t);
    for (int i = 1; i <= 6; ++i) OSSendMessage(&g_mq, (OSMessage)(intptr_t)i, 1); /* blocks when full */
    OSJoinThread(&t->t, nullptr);
    bool ok = g_got.size() == 6;
    for (int i = 0; ok && i < 6; ++i) ok = g_got[i] == i + 1;
    CHECK(ok);
    delete t;
}

/* ---- sleep / wakeup / cancel / idle ---------------------------------------- */
OSThreadQueue g_tq;
int g_woken = 0;
void *sleeper(void *) {
    OSSleepThread(&g_tq);
    g_woken++;
    return nullptr;
}
void *forever(void *) {
    OSThreadQueue q;
    OSInitThreadQueue(&q);
    for (;;) OSSleepThread(&q);
    return nullptr;
}
int g_idleRuns = 0;
void idle_fn(void *p) {
    g_idleRuns++;
    OSSleepTicks(ms(1));
    *(int *)p = 42;
}

void test_queues_cancel() {
    printf("[thread queues, cancel, idle function]\n");
    OSInitThreadQueue(&g_tq);
    g_woken = 0;
    Thr *a = new_thr(), *b = new_thr(), *c = new_thr();
    OSCreateThread(&a->t, sleeper, nullptr, a->stack + 4096, 4096, 10, 0);
    OSCreateThread(&b->t, sleeper, nullptr, b->stack + 4096, 4096, 11, 0);
    OSResumeThread(&a->t);
    OSResumeThread(&b->t);
    CHECK(g_woken == 0 && g_tq.head == &a->t && g_tq.tail == &b->t); /* priority-ordered queue */
    OSWakeupThread(&g_tq); /* both higher priority: they run now */
    CHECK(g_woken == 2);
    OSJoinThread(&a->t, nullptr);
    OSJoinThread(&b->t, nullptr);
    /* cancel a thread blocked forever */
    OSCreateThread(&c->t, forever, nullptr, c->stack + 4096, 4096, 10, 0);
    OSResumeThread(&c->t);
    CHECK(c->t.state == 4);
    OSCancelThread(&c->t);
    CHECK(OSIsThreadTerminated(&c->t));
    void *v;
    CHECK(OSJoinThread(&c->t, &v)); /* joinable and moribund */
    /* cancel a sleeping thread (its timer must not fire later) */
    Thr *d = new_thr();
    OSCreateThread(&d->t, [](void *) -> void * { OSSleepTicks(ms(20)); g_woken = 100; return nullptr; }, nullptr,
                   d->stack + 4096, 4096, 10, 1);
    OSResumeThread(&d->t);
    OSCancelThread(&d->t);
    OSSleepTicks(ms(30));
    CHECK(g_woken == 2);
    /* idle function: runs once at priority 31, then the idle thread is gone */
    int out = 0;
    static u8 idleStack[4096];
    CHECK(OSSetIdleFunction(idle_fn, &out, idleStack + 4096, 4096) != nullptr);
    CHECK(OSGetIdleThread() != nullptr);
    for (int i = 0; i < 100 && OSGetIdleThread(); ++i) OSSleepTicks(ms(1));
    CHECK(OSGetIdleThread() == nullptr && out == 42 && g_idleRuns == 1);
    /* cancel through OSSetIdleFunction(0,...) while it is sleeping */
    out = 0;
    OSSetIdleFunction(idle_fn, &out, idleStack + 4096, 4096);
    OSSleepTicks(ms(0.2)); /* idle thread starts and sleeps */
    OSSetIdleFunction(nullptr, nullptr, nullptr, 0);
    CHECK(OSGetIdleThread() == nullptr);
    OSSleepTicks(ms(3));
    CHECK(out == 0);
    delete a;
    delete b;
    delete c;
    delete d;
}

/* ---- alarms and interrupts ------------------------------------------------- */
std::atomic<int> g_alarmHits{0};
double g_alarmAt = 0;
int g_alarmThreadOk = 0;
void alarm_handler(OSAlarm *a, OSContext *) {
    g_alarmHits++;
    g_alarmAt = now_ms();
    if (OSGetAlarmUserData(a) == (void *)0x1234) g_alarmThreadOk++;
    /* interrupt context: interrupts are masked */
    int lv = OSDisableInterrupts();
    if (lv == 0) g_alarmThreadOk++;
    OSRestoreInterrupts(lv);
}

void test_alarms() {
    printf("[alarms]\n");
    OSAlarm a, p;
    OSCreateAlarm(&a);
    OSSetAlarmUserData(&a, (void *)0x1234);
    g_alarmHits = 0;
    g_alarmThreadOk = 0;
    double t0 = now_ms();
    OSSetAlarm(&a, ms(10), alarm_handler);
    while (g_alarmHits == 0 && now_ms() - t0 < 500) OSSleepTicks(ms(0.5));
    double dt = g_alarmAt - t0;
    printf("  one-shot 10 ms alarm fired after %.2f ms\n", dt);
    CHECK(g_alarmHits == 1 && dt >= 9.9 && dt < 40);
    CHECK(g_alarmThreadOk == 2);
    CHECK(a.handler == nullptr);
    /* periodic */
    OSCreateAlarm(&p);
    g_alarmHits = 0;
    t0 = now_ms();
    OSSetPeriodicAlarm(&p, OSGetTime(), ms(5), alarm_handler);
    OSSleepTicks(ms(52));
    OSCancelAlarm(&p);
    int n = g_alarmHits;
    OSSleepTicks(ms(15));
    printf("  periodic 5 ms alarm: %d hits in 52 ms, %d after cancel\n", n, g_alarmHits - n);
    CHECK(n >= 9 && n <= 11);
    CHECK(g_alarmHits == n);
    /* cancel before firing */
    g_alarmHits = 0;
    OSSetAlarm(&a, ms(5), alarm_handler);
    OSCancelAlarm(&a);
    OSSleepTicks(ms(10));
    CHECK(g_alarmHits == 0);
}

std::atomic<int> g_irqRan{0};
void irq_cb(void *) { g_irqRan++; }

void test_irq() {
    printf("[interrupts]\n");
    g_irqRan = 0;
    int lv = OSDisableInterrupts();
    CHECK(lv == 1);
    std::thread([] { swv_irq_post(irq_cb, nullptr); }).join(); /* posted from a host thread */
    host_spin_ms(5);
    swv_sched_check();
    CHECK(g_irqRan == 0); /* masked */
    OSRestoreInterrupts(lv); /* delivered on re-enable */
    CHECK(g_irqRan == 1);
    /* blocking with interrupts disabled releases them (IzVIWaitRetraceCount) */
    lv = OSDisableInterrupts();
    std::thread([] { swv_irq_post(irq_cb, nullptr); }).join();
    OSSleepTicks(ms(2)); /* main blocks: dispatcher delivers */
    CHECK(g_irqRan == 2);
    CHECK(OSDisableInterrupts() == 0); /* still disabled after waking */
    OSRestoreInterrupts(lv);
    /* host thread excludes interrupt work with swv_irq_disable */
    g_irqRan = 0;
    std::atomic<bool> held{false}, release{false};
    std::thread h([&] {
        int l = swv_irq_disable();
        held = true;
        while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        swv_irq_restore(l);
    });
    while (!held) std::this_thread::yield();
    swv_irq_post(irq_cb, nullptr);
    std::thread([&] { std::this_thread::sleep_for(std::chrono::milliseconds(10)); release = true; }).detach();
    double t0 = now_ms();
    OSSleepTicks(ms(1)); /* dispatcher waits for the host thread's irq lock */
    while (g_irqRan == 0 && now_ms() - t0 < 500) OSSleepTicks(ms(1));
    CHECK(g_irqRan == 1 && now_ms() - t0 >= 8);
    h.join();
}

/* swv_sched_leave/enter: what the VI layer does around vsync */
void test_leave_enter() {
    printf("[swv_sched_leave/enter]\n");
    g_counter = 0;
    g_stop = false;
    OSInitMutex(&g_mtx);
    Thr *t = new_thr();
    OSCreateThread(&t->t, busy_main, nullptr, t->stack + 4096, 4096, 30, 0);
    OSResumeThread(&t->t);
    int lv = OSDisableInterrupts(); /* IzVIWaitRetraceCount disables interrupts across the wait */
    swv_sched_leave();
    std::this_thread::sleep_for(std::chrono::milliseconds(10)); /* host wait (present) */
    int c1 = g_counter;
    swv_sched_enter();
    int c2 = g_counter;
    host_spin_ms(5);
    CHECK(c1 > 0);
    CHECK(g_counter == c2);
    CHECK(OSDisableInterrupts() == 0);
    OSRestoreInterrupts(lv);
    g_stop = true;
    OSJoinThread(&t->t, nullptr);
    delete t;
}

void test_time() {
    printf("[time]\n");
    OSTime a = OSGetTime();
    double t0 = now_ms();
    OSSleepTicks(ms(20));
    OSTime b = OSGetTime();
    double dt = now_ms() - t0;
    double rate = (double)(b - a) / (dt / 1000.0);
    printf("  timebase %.3f MHz (expected 60.750)\n", rate / 1e6);
    CHECK(std::fabs(rate - 60750000.0) < 60750000.0 * 0.01);
    CHECK(a > (OSTime)60750000 * 3600 * 24 * 365 * 20); /* epoch 2000: > 20 years */
    /* the (0, x) split-argument leftover sleeps x ticks, not x << 32 */
    t0 = now_ms();
    OSSleepTicks((OSTime)ms(2) << 32);
    CHECK(now_ms() - t0 < 100);
    (void)OSGetTick();
}

/* ---- DVD ------------------------------------------------------------------- */
std::string g_disc;
std::atomic<int> g_dvdCb{0};
s32 g_dvdRes = 0;
void dvd_cb(s32 res, DVDFileInfo *) {
    g_dvdRes = res;
    g_dvdCb++;
}

void test_dvd() {
    printf("[dvd]\n");
    if (!std::filesystem::is_directory(g_disc + "/DISK1")) {
        printf("  SKIP: no disc files at %s\n", g_disc.c_str());
        return;
    }
    swv_set_data_root(g_disc.c_str());
    DVDInit();
    std::string host = g_disc + "/DISK1/firstread.bin";
    std::ifstream f(host, std::ios::binary);
    std::vector<char> ref((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    DVDFileInfo fi;
    memset(&fi, 0xCD, sizeof fi);
    CHECK(DVDOpen("/DISK1/FIRSTREAD.BIN", &fi));
    CHECK(fi.length == ref.size());
    printf("  /DISK1/FIRSTREAD.BIN -> entry %u, %u bytes\n", fi.startAddr, fi.length);
    u32 rounded = (fi.length + 31) & ~31u;
    std::vector<u8> buf(rounded + 64, 0xEE);
    CHECK(DVDReadPrio(&fi, buf.data(), rounded, 0, 2) == (s32)rounded); /* up to 31 bytes past EOF */
    CHECK(memcmp(buf.data(), ref.data(), ref.size()) == 0);
    bool tailZero = true;
    for (u32 i = (u32)ref.size(); i < rounded; ++i) tailZero &= buf[i] == 0;
    CHECK(tailZero && buf[rounded] == 0xEE);
    CHECK(DVDGetCommandBlockStatus(&fi.cb) == 0);
    /* async, callback as an interrupt */
    std::vector<u8> buf2(rounded);
    g_dvdCb = 0;
    CHECK(DVDReadAsyncPrio(&fi, buf2.data(), 0x40, 0x20, dvd_cb, 2));
    for (int i = 0; i < 1000 && !g_dvdCb; ++i) OSSleepTicks(ms(0.1));
    CHECK(g_dvdCb == 1 && g_dvdRes == 0x40 && memcmp(buf2.data(), ref.data() + 0x20, 0x40) == 0);
    CHECK(DVDGetCommandBlockStatus(&fi.cb) == 0 && fi.cb.transferredSize == 0x40);
    DVDClose(&fi);
    /* path forms */
    s32 e = DVDConvertPathToEntrynum("DISK1/firstread.bin");
    CHECK(e == (s32)fi.startAddr);
    CHECK(DVDConvertPathToEntrynum("disk1\\FirstRead.bin") == e);
    CHECK(DVDConvertPathToEntrynum("/DISK1/./SOUND/../firstread.bin") == e);
    CHECK(DVDConvertPathToEntrynum("/DISK1/nope.bin") == -1);
    CHECK(DVDConvertPathToEntrynum("/") == 0);
    CHECK(DVDFastOpen(e, &fi) && fi.length == ref.size());
    char hp[512];
    CHECK(swv_dvd_resolve("DISK1/SOUND/SE/SAKURAV.BRSAR", hp, sizeof hp));
    /* DVDCancelAll returns only after a synchronous read in another thread stopped writing
       (the game frees the idle loader's buffers right after DVDCancelAll) */
    {
        static DVDFileInfo bfi;
        static std::vector<u8> big(16u << 20);
        static std::atomic<int> readDone{0};
        static Thr *rt = new_thr();
        CHECK(DVDOpen("DISK1/SOUND/SE/sakurav.brsar", &bfi));
        readDone = 0;
        OSCreateThread(&rt->t, [](void *) -> void * {
            DVDReadPrio(&bfi, big.data(), (s32)big.size(), 0, 2);
            readDone = 1;
            return nullptr;
        }, nullptr, rt->stack + 4096, 4096, 31, 0);
        OSResumeThread(&rt->t);
        OSSleepTicks(ms(0.05)); /* the reader starts its host read */
        DVDCancelAll();
        std::ifstream bf(hp, std::ios::binary);
        std::vector<char> tail(64);
        bf.seekg((std::streamoff)big.size() - 64);
        bf.read(tail.data(), 64);
        CHECK(memcmp(big.data() + big.size() - 64, tail.data(), 64) == 0); /* read finished before cancel returned */
        OSJoinThread(&rt->t, nullptr);
        CHECK(readDone == 1);
    }
    CHECK(sizeof(DVDFileInfo) == 0x3C);

    /* entry numbers against the disc's real FST */
    const char *fstEnv = getenv("SWV_TEST_FST");
    std::string fst = fstEnv ? fstEnv : g_disc + "/../sys/fst.bin";
    std::ifstream ff(fst, std::ios::binary);
    if (!ff) {
        printf("  (no %s: FST order not compared)\n", fst.c_str());
        return;
    }
    std::vector<u8> d((std::istreambuf_iterator<char>(ff)), std::istreambuf_iterator<char>());
    auto be = [&](size_t o) { return (u32)d[o] << 24 | (u32)d[o + 1] << 16 | (u32)d[o + 2] << 8 | d[o + 3]; };
    u32 n = be(8);
    size_t strOff = (size_t)n * 12;
    std::vector<std::pair<std::string, u32>> stack;
    int checked = 0, bad = 0, nonAscii = 0;
    for (u32 i = 1; i < n; ++i) {
        while (!stack.empty() && stack.back().second <= i) stack.pop_back();
        u32 w0 = be(i * 12), nx = be(i * 12 + 8);
        std::string name((const char *)&d[strOff + (w0 & 0xFFFFFF)]);
        std::string path;
        for (auto &s : stack) path += "/" + s.first;
        path += "/" + name;
        bool ascii = true;
        for (unsigned char ch : path) ascii &= ch < 0x80;
        if (w0 >> 24) stack.push_back({name, nx});
        if (!ascii) { ++nonAscii; continue; } /* Shift-JIS on disc, UTF-8 on the host */
        ++checked;
        s32 got = DVDConvertPathToEntrynum(path.c_str());
        if (got != (s32)i) {
            if (bad++ < 5) printf("  FST mismatch: %s disc %u ours %d\n", path.c_str(), i, (int)got);
        }
    }
    printf("  FST: %d paths compared with %s, %d mismatches (%d non-ASCII names skipped), %d entries ours vs %u disc\n",
           checked, fst.c_str(), bad, nonAscii, swv_dvd_entry_count(), n);
    CHECK(bad == 0);
    CHECK((u32)swv_dvd_entry_count() == n);
}

/* ---- NAND ------------------------------------------------------------------ */
std::atomic<int> g_nandDone{0};
s32 g_nandRes;
void nand_cb(s32 r, NANDCommandBlock *) {
    g_nandRes = r;
    g_nandDone = 1;
}
s32 wait_nand() {
    for (int i = 0; i < 1000 && !g_nandDone; ++i) OSSleepTicks(ms(0.1));
    return g_nandDone ? g_nandRes : -9999;
}
#define NAND_CALL(expr) (g_nandDone = 0, g_nandRes = -128, (expr) == 0 ? wait_nand() : -9998)

void test_nand(const std::string &saveRoot) {
    printf("[nand]\n");
    std::filesystem::remove_all(saveRoot);
    swv_nand_set_root(saveRoot.c_str());
    CHECK(NANDInit() == 0);
    char home[64];
    CHECK(NANDGetHomeDir(home) == 0);
    printf("  home %s -> %s\n", home, swv_nand_root());
    NANDCommandBlock blk;
    NANDFileInfo fi;
    NANDStatus st;
    std::string savePath = std::string(home) + "/savefile.dat";
    std::vector<u8> data(0x72A0);
    for (size_t i = 0; i < data.size(); ++i) data[i] = (u8)(i * 7 + 3);
    /* the game's atomic save: /tmp, write, close, move home */
    CHECK(NAND_CALL(NANDGetStatusAsync(savePath.c_str(), &st, nand_cb, &blk)) == NAND_RESULT_NOEXISTS);
    CHECK(NAND_CALL(NANDCreateAsync("/tmp/savefile.dat", 0x30, 0, nand_cb, &blk)) == 0);
    CHECK(NAND_CALL(NANDCreateAsync("/tmp/savefile.dat", 0x30, 0, nand_cb, &blk)) == NAND_RESULT_EXISTS);
    CHECK(NAND_CALL(NANDOpenAsync("/tmp/savefile.dat", &fi, 2, nand_cb, &blk)) == 0);
    CHECK(NAND_CALL(NANDWriteAsync(&fi, data.data(), (u32)data.size(), nand_cb, &blk)) == (s32)data.size());
    CHECK(NAND_CALL(NANDCloseAsync(&fi, nand_cb, &blk)) == 0);
    CHECK(NAND_CALL(NANDMoveAsync("/tmp/savefile.dat", home, nand_cb, &blk)) == 0);
    CHECK(std::filesystem::file_size(saveRoot + "/savefile.dat") == data.size());
    CHECK(!std::filesystem::exists(saveRoot + "/tmp/savefile.dat"));
    /* second save overwrites */
    data[0] ^= 0xFF;
    CHECK(NANDCreate("/tmp/savefile.dat", 0x30, 0) == 0);
    CHECK(NAND_CALL(NANDOpenAsync("/tmp/savefile.dat", &fi, 2, nand_cb, &blk)) == 0);
    CHECK(NAND_CALL(NANDWriteAsync(&fi, data.data(), (u32)data.size(), nand_cb, &blk)) == (s32)data.size());
    CHECK(NAND_CALL(NANDCloseAsync(&fi, nand_cb, &blk)) == 0);
    CHECK(NAND_CALL(NANDMoveAsync("/tmp/savefile.dat", home, nand_cb, &blk)) == 0);
    /* load */
    CHECK(NAND_CALL(NANDGetStatusAsync(savePath.c_str(), &st, nand_cb, &blk)) == 0);
    std::vector<u8> back(data.size());
    CHECK(NAND_CALL(NANDOpenAsync(savePath.c_str(), &fi, 1, nand_cb, &blk)) == 0);
    CHECK(NAND_CALL(NANDReadAsync(&fi, back.data(), (u32)back.size(), nand_cb, &blk)) == (s32)back.size());
    CHECK(NAND_CALL(NANDCloseAsync(&fi, nand_cb, &blk)) == 0);
    CHECK(back == data);
    u32 answer = 99;
    CHECK(NAND_CALL(NANDCheckAsync(10, 2, &answer, nand_cb, &blk)) == 0 && answer == 0);
    /* banner */
    static NANDBanner banner;
    const u16 title[] = {'S', 'a', 'k', 'u', 'r', 'a', 0};
    NANDInitBanner(&banner, 0x10, title, title);
    CHECK(memcmp(&banner.signature, "WIBN", 4) == 0 && banner.comment[0][0] == 0x5300);
    CHECK(NANDCreate("banner.bin", 0x30, 0) == 0); /* relative to the home dir */
    CHECK(std::filesystem::exists(saveRoot + "/banner.bin"));
    CHECK(NAND_CALL(NANDDeleteAsync(savePath.c_str(), nand_cb, &blk)) == 0);
    CHECK(NAND_CALL(NANDDeleteAsync(savePath.c_str(), nand_cb, &blk)) == NAND_RESULT_NOEXISTS);
    CHECK(NAND_CALL(NANDOpenAsync(savePath.c_str(), &fi, 1, nand_cb, &blk)) == NAND_RESULT_NOEXISTS);
}

/* ---- MEM ------------------------------------------------------------------- */
void test_mem() {
    printf("[mem heaps: IzSys_Boot sequence]\n");
    u8 alloc1[16], alloc2[16];
    void *lo = OSGetMEM1ArenaLo(), *hi = OSGetMEM1ArenaHi();
    u32 size = (u32)((u8 *)hi - (u8 *)lo);
    void *h1 = MEMCreateExpHeapEx(lo, size, 4);
    CHECK(h1 == lo);
    OSSetMEM1ArenaLo(hi);
    MEMInitAllocatorForExpHeap(alloc1, h1, 32);
    u32 s1 = MEMGetAllocatableSizeForExpHeapEx(h1, 4);
    void *b1 = MEMAllocFromAllocator(alloc1, s1);
    printf("  MEM1 heap %p: allocatable 0x%x, block %p\n", h1, s1, b1);
    CHECK(b1 != nullptr && ((uintptr_t)b1 & 31) == 0 && s1 > 0xFA8F40);
    lo = OSGetMEM2ArenaLo();
    hi = OSGetMEM2ArenaHi();
    size = (u32)((u8 *)hi - (u8 *)lo);
    void *h2 = MEMCreateExpHeapEx(lo, size, 4);
    OSSetMEM2ArenaLo(hi);
    MEMInitAllocatorForExpHeap(alloc2, h2, 32);
    u32 s2 = MEMGetAllocatableSizeForExpHeapEx(h2, 4);
    void *b2 = MEMAllocFromAllocator(alloc2, s2);
    printf("  MEM2 heap %p: allocatable 0x%x, block %p\n", h2, s2, b2);
    CHECK(b2 != nullptr && ((uintptr_t)b2 & 31) == 0 && s2 > 0x3423900);
    MEMFreeToAllocator(alloc2, b2);
    /* general exp-heap behaviour on a sub-range */
    void *e = MEMCreateExpHeapEx(b2, 0x10000, 4);
    void *x = MEMAllocFromExpHeapEx(e, 100, 32), *y = MEMAllocFromExpHeapEx(e, 100, -32);
    CHECK(x && y && x < y && ((uintptr_t)x & 31) == 0 && ((uintptr_t)y & 31) == 0);
    u32 before = MEMGetAllocatableSizeForExpHeapEx(e, 4);
    MEMFreeToExpHeap(e, x);
    MEMFreeToExpHeap(e, y);
    CHECK(MEMGetAllocatableSizeForExpHeapEx(e, 4) > before);
    /* frame and unit heaps */
    void *fh = MEMCreateFrmHeapEx((u8 *)b2 + 0x20000, 0x1000, 0);
    void *f1 = MEMAllocFromFrmHeapEx(fh, 0x100, 32);
    CHECK(MEMRecordStateForFrmHeap(fh, 1));
    void *f2 = MEMAllocFromFrmHeapEx(fh, 0x100, 4);
    CHECK(MEMFreeByStateToFrmHeap(fh, 1));
    void *f3 = MEMAllocFromFrmHeapEx(fh, 0x100, 4);
    CHECK(f1 && f2 && f3 && f3 < f2); /* the state record itself was freed too */
    void *uh = MEMCreateUnitHeapEx((u8 *)b2 + 0x30000, 0x1000, 0x40, 32, 0);
    u32 nfree = MEMCountFreeBlockForUnitHeap(uh);
    void *u1 = MEMAllocFromUnitHeap(uh);
    CHECK(u1 && ((uintptr_t)u1 & 31) == 0 && MEMCountFreeBlockForUnitHeap(uh) == nfree - 1);
}

/* ---- runtime / misc ---------------------------------------------------------- */
int g_ctors = 0, g_dtors = 0;
std::vector<int> g_dtorOrder;
void *ctor_fn(void *p, short) { *(int *)p = ++g_ctors; return p; }
void *dtor_fn(void *p, short) { g_dtorOrder.push_back(*(int *)p); ++g_dtors; return p; }

void test_runtime() {
    printf("[runtime, hbm, sc]\n");
    alignas(8) u8 block[16 + 5 * 8];
    g_ctors = g_dtors = 0;
    g_dtorOrder.clear();
    void *arr = __construct_new_array(block, ctor_fn, dtor_fn, 8, 5);
    CHECK(arr == block + 16 && ((u32 *)block)[0] == 8 && ((u32 *)block)[1] == 5 && g_ctors == 5);
    __destroy_new_array(arr, dtor_fn);
    CHECK(g_dtors == 5 && g_dtorOrder.front() == 5 && g_dtorOrder.back() == 1); /* reverse order */
    u8 a2[3 * 12];
    __construct_array(a2, ctor_fn, dtor_fn, 12, 3);
    __destroy_arr(a2, dtor_fn, 12, 3);
    CHECK(g_ctors == 8 && g_dtors == 8);
    u32 pmf[3] = {0, 0, 0};
    CHECK(__ptmf_test(pmf) == 0 && __ptmf_test(lbl_803C9750) == 0);
    pmf[2] = 0x80001234;
    CHECK(__ptmf_test(pmf) == 1);
    CHECK(__cvt_fp2unsigned(-1.5) == 0 && __cvt_fp2unsigned(3.99) == 3 && __cvt_fp2unsigned(3e9) == 3000000000u &&
          __cvt_fp2unsigned(5e9) == 0xFFFFFFFFu);
    CHECK(HBMCalc(nullptr) == 0 && HBMGetSelectBtnNum() == 0);
    CHECK(SCGetLanguage() == 1 && SCGetAspectRatio() == 0 && SCGetSoundMode() == 1);
}

} // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    swv_os_init(); /* adopt main as the priority-16 Wii main thread */
    const char *disc = getenv("SWV_TEST_DISC");
    if (!disc || !*disc) disc = getenv("SWV_DATA");
    g_disc = disc && *disc ? disc : "../SakuraWarsVWii/DATA/files";
    std::string saveRoot = (argc > 1 ? std::string(argv[1]) : std::filesystem::temp_directory_path().string()) +
                           "/swv_rvl_test_save";
    test_memmap();
    test_time();
    test_priority();
    test_round_robin();
    test_preempt_at_block();
    test_suspend_resume();
    test_mutex_inherit();
    test_cond();
    test_msgq();
    test_queues_cancel();
    test_alarms();
    test_irq();
    test_leave_enter();
    test_dvd();
    test_nand(saveRoot);
    test_mem();
    test_runtime();
    printf("\n%d checks passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

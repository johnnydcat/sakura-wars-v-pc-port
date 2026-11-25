/* Wii threads on host threads under one run token (platform_spec §1.3,
 * docs/rvl_platform.md "Scheduler").
 *
 * Every OSThread is a host thread, but only the token holder (g_run) executes
 * Wii code. The token follows the RVL OS rules, ported from the SDK
 * (decomp src/RVL_SDK/os/OSThread.c, OSMutex.c, OSMessage.c):
 *   - strict priorities 0 (highest) .. 31, no time slicing;
 *   - FIFO among equal priorities; a thread that blocks, yields or is
 *     preempted goes to the tail of its priority's run queue;
 *   - suspend counts, thread queues (OSSleepThread/OSWakeupThread), mutexes
 *     with priority inheritance, join, cancel, detach.
 * The scheduler state lives inside the game's OSThread/OSMutex/... structs
 * (Wii layout), guarded by one host mutex K. A per-thread condition variable
 * hands the token over.
 *
 * Interrupts: OSDisableInterrupts takes a global "irq lock" (a flag owned by
 * one host thread at a time); interrupt work (swv_irq_post) runs with it held
 * on the CPU holder: the token holder at its next scheduling point, or the
 * dispatcher thread when every Wii thread is blocked. Blocking releases the
 * caller's irq lock and retakes it before returning, as the Wii saves the
 * interrupt state per thread.
 *
 * Preemption is cooperative: a wakeup from interrupt context (alarm, DVD,
 * NAND, VI, swv_sched_enter) that makes a higher-priority thread ready takes
 * effect at the token holder's next SDK call (every OS lock/irq/time call is
 * a check point) or blocking call. */
#include "rvl_internal.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csetjmp>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <process.h>
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

namespace {

constexpr u16 ST_READY = 1, ST_RUNNING = 2, ST_WAITING = 4, ST_MORIBUND = 8;
constexpr u32 kMagic = 0x53575654u; /* 'SWVT' in OSContext.gpr[0], host record in gpr[1] */
constexpr size_t kHostStack = 1u << 20; /* game-supplied stacks are ignored (platform_spec §1.2) */

struct HostThread;

struct SleepEntry {
    std::chrono::steady_clock::time_point when;
    HostThread *h;
    u64 gen;
};

struct HostThread {
    OSThread *t = nullptr;
    std::condition_variable cv;
    void *(*func)(void *) = nullptr;
    void *arg = nullptr;
    std::jmp_buf jb;
    bool has_jb = false;
    bool cancelled = false;     /* the OSThread was cancelled/exited: never run Wii code again */
    bool is_main = false;
    int leave_depth = 0;        /* swv_sched_leave nesting */
    bool left = false;          /* the outermost leave released the token */
    bool leave_irq = false;     /* irq lock held when it left */
    u64 sleep_gen = 0;          /* OSSleepTicks generation (0 = not sleeping) */
};

struct IrqItem {
    void (*fn)(void *);
    void *arg;
    OSAlarm *alarm;             /* alarm firing: fn is unused */
    OSAlarmHandler handler;
};

/* Never destroyed: host threads may still wait on these at exit. */
struct Globals {
    std::mutex K;
    OSThreadQueue runQueue[32] = {};
    u32 runQueueBits = 0;
    OSThread *run = nullptr;            /* token holder (state RUNNING) */
    bool dispatchBusy = false;          /* the dispatcher thread holds the CPU */
    int schedDisable = 0;
    OSThreadQueue active = {};          /* nextActive/prevActive */
    std::condition_variable dispatchCv;
    std::deque<IrqItem> irqQ;
    /* timer */
    std::condition_variable timerCv;
    OSAlarm *alarmHead = nullptr;       /* sorted by fire */
    std::vector<SleepEntry> sleeps;
    u64 sleepGen = 0;
    /* irq lock */
    std::mutex irqM;
    std::condition_variable irqCv;
    bool irqHeld = false;
    /* main thread */
    OSThread mainThread = {};
    HostThread *mainHost = nullptr;
    std::atomic<bool> inited{false};
    std::chrono::steady_clock::time_point t0;
    OSTime timeOffset = 0;              /* OSGetTime() = timeOffset + ticks since t0 */
    OSThread idleThread = {};
};
Globals &G = *new Globals;

std::atomic<bool> g_irqPending{false};
std::atomic<bool> g_hint{false};

thread_local HostThread *t_self = nullptr;
thread_local bool t_irqOff = false; /* this host thread holds the irq lock */
thread_local bool t_inIrq = false;  /* running interrupt callbacks */

using Lock = std::unique_lock<std::mutex>;

/* ---- clock ------------------------------------------------------------- */
/* 60.75 MHz = 243 ticks per 4000 ns */
inline s64 ns_to_ticks(s64 ns) { return ns / 4000 * 243 + ns % 4000 * 243 / 4000; }
inline s64 ticks_to_ns(s64 t) { return t / SWV_TIMER_CLOCK * 1000000000LL + (t % SWV_TIMER_CLOCK) * 1000000000LL / SWV_TIMER_CLOCK; }
s64 now_ticks() {
    return ns_to_ticks(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - G.t0).count());
}
std::chrono::steady_clock::time_point ticks_to_tp(OSTime osTime) {
    return G.t0 + std::chrono::nanoseconds(ticks_to_ns(osTime - G.timeOffset));
}

/* ---- irq lock ---------------------------------------------------------- */
void irq_acquire() {
    std::unique_lock<std::mutex> l(G.irqM);
    G.irqCv.wait(l, [] { return !G.irqHeld; });
    G.irqHeld = true;
}
void irq_release() {
    {
        std::lock_guard<std::mutex> l(G.irqM);
        G.irqHeld = false;
    }
    G.irqCv.notify_one();
}

/* ---- host record ------------------------------------------------------- */
inline HostThread *host_of(OSThread *t) {
    if (!t || t->context.gpr[0] != kMagic) return nullptr;
    return (HostThread *)(uintptr_t)t->context.gpr[1];
}
inline void bind_host(OSThread *t, HostThread *h) {
    t->context.gpr[0] = kMagic;
    t->context.gpr[1] = (u32)(uintptr_t)h;
}
inline void unbind_host(OSThread *t, HostThread *h) {
    if (host_of(t) == h) t->context.gpr[0] = 0, t->context.gpr[1] = 0;
}

/* ---- queues (SDK macros) ----------------------------------------------- */
void enqueue_tail(OSThreadQueue *q, OSThread *t) {
    OSThread *p = q->tail;
    if (!p) q->head = t; else p->next = t;
    t->prev = p;
    t->next = nullptr;
    q->tail = t;
}
void dequeue_item(OSThreadQueue *q, OSThread *t) {
    OSThread *n = t->next, *p = t->prev;
    if (!n) q->tail = p; else n->prev = p;
    if (!p) q->head = n; else p->next = n;
}
OSThread *dequeue_head(OSThreadQueue *q) {
    OSThread *t = q->head;
    if (!t) return nullptr;
    OSThread *n = t->next;
    if (!n) q->tail = nullptr; else n->prev = nullptr;
    q->head = n;
    return t;
}
void enqueue_prio(OSThreadQueue *q, OSThread *t) {
    OSThread *n = q->head;
    while (n && n->priority <= t->priority) n = n->next;
    if (!n) {
        enqueue_tail(q, t);
    } else {
        t->next = n;
        OSThread *p = n->prev;
        n->prev = t;
        t->prev = p;
        if (!p) q->head = t; else p->next = t;
    }
}
void active_add(OSThread *t) {
    OSThread *p = G.active.tail;
    if (!p) G.active.head = t; else p->nextActive = t;
    t->prevActive = p;
    t->nextActive = nullptr;
    G.active.tail = t;
}
void active_remove(OSThread *t) {
    OSThread *n = t->nextActive, *p = t->prevActive;
    if (!n) G.active.tail = p; else n->prevActive = p;
    if (!p) G.active.head = n; else p->nextActive = n;
    t->nextActive = t->prevActive = nullptr;
}
bool is_active(OSThread *t) {
    if (t->state == 0) return false;
    for (OSThread *a = G.active.head; a; a = a->nextActive)
        if (a == t) return true;
    return false;
}
void mutexq_tail(OSMutexQueue *q, OSMutex *m) {
    OSMutex *p = q->tail;
    if (!p) q->head = m; else p->next = m;
    m->prev = p;
    m->next = nullptr;
    q->tail = m;
}
void mutexq_remove(OSMutexQueue *q, OSMutex *m) {
    OSMutex *n = m->next, *p = m->prev;
    if (!n) q->tail = p; else n->prev = p;
    if (!p) q->head = n; else p->next = n;
}

/* ---- run queue --------------------------------------------------------- */
void set_run(OSThread *t) {
    t->queue = &G.runQueue[t->priority];
    enqueue_tail(t->queue, t);
    G.runQueueBits |= 1u << (31 - t->priority);
}
void unset_run(OSThread *t) {
    OSThreadQueue *q = t->queue;
    if (!q) return;
    dequeue_item(q, t);
    if (!q->head) G.runQueueBits &= ~(1u << (31 - t->priority));
    t->queue = nullptr;
}
inline int highest_ready() { return G.runQueueBits ? __builtin_clz(G.runQueueBits) : 32; }
OSThread *dequeue_highest() {
    if (!G.runQueueBits) return nullptr;
    int p = __builtin_clz(G.runQueueBits);
    OSThreadQueue *q = &G.runQueue[p];
    OSThread *t = dequeue_head(q);
    if (!q->head) G.runQueueBits &= ~(1u << (31 - p));
    t->queue = nullptr;
    return t;
}

/* ---- priority inheritance (SDK) ---------------------------------------- */
s32 effective_priority(OSThread *t) {
    s32 prio = t->base;
    for (OSMutex *m = t->mutexQueue.head; m; m = m->next) {
        OSThread *b = m->queue.head;
        if (b && b->priority < prio) prio = b->priority;
    }
    return prio;
}
OSThread *set_effective_priority(OSThread *t, s32 prio) {
    switch (t->state) {
    case ST_READY:
        if (t->queue) {
            unset_run(t);
            t->priority = prio;
            set_run(t);
        } else {
            t->priority = prio;
        }
        break;
    case ST_WAITING:
        if (t->queue) {
            dequeue_item(t->queue, t);
            t->priority = prio;
            enqueue_prio(t->queue, t);
        } else {
            t->priority = prio;
        }
        if (t->mutex) return t->mutex->thread;
        break;
    case ST_RUNNING:
        g_hint = true;
        t->priority = prio;
        break;
    }
    return nullptr;
}
void update_priority(OSThread *t) {
    do {
        if (t->suspend > 0) break;
        s32 prio = effective_priority(t);
        if (t->priority == prio) break;
        t = set_effective_priority(t, prio);
    } while (t);
}
void promote_thread(OSThread *t, s32 prio) {
    do {
        if (t->suspend > 0 || t->priority <= prio) break;
        t = set_effective_priority(t, prio);
    } while (t);
}

/* ---- token handoff ----------------------------------------------------- */
void grant(OSThread *n) {
    n->state = ST_RUNNING;
    G.run = n;
    swv_lomem_set_current_thread(n);
    if (HostThread *h = host_of(n)) h->cv.notify_one();
}

/* Run queued interrupt work. Caller holds K and the CPU, not the irq lock. */
void drain_irqs(Lock &lk) {
    while (!G.irqQ.empty()) {
        std::deque<IrqItem> q;
        q.swap(G.irqQ);
        g_irqPending = false;
        lk.unlock();
        irq_acquire();
        bool wasIn = t_inIrq, wasOff = t_irqOff;
        t_inIrq = true;
        t_irqOff = true;
        OSContext ctx = {};
        for (IrqItem &e : q) {
            if (e.alarm) e.handler(e.alarm, &ctx);
            else e.fn(e.arg);
        }
        t_inIrq = wasIn;
        t_irqOff = wasOff;
        irq_release();
        lk.lock();
    }
    g_irqPending = false;
}

/* The CPU holder gives the CPU away: deliver interrupts, then hand the token to
 * the highest ready thread (possibly the caller itself) or go idle. */
void hand_off(Lock &lk) {
    if (!G.irqQ.empty()) drain_irqs(lk);
    if (OSThread *n = dequeue_highest()) {
        grant(n);
    } else {
        G.run = nullptr;
        swv_lomem_set_current_thread(nullptr);
        if (!G.irqQ.empty()) G.dispatchCv.notify_one();
    }
}

/* When nobody holds the CPU, hand it out; otherwise flag a pending preemption. */
void kick(Lock &) {
    if (!G.run && !G.dispatchBusy) {
        if (!G.irqQ.empty()) G.dispatchCv.notify_one();
        else if (OSThread *n = dequeue_highest()) grant(n);
    } else {
        g_hint = true;
    }
}

[[noreturn]] void exit_host_thread(Lock &lk, HostThread *h) {
    lk.unlock();
    if (h->has_jb) std::longjmp(h->jb, 1);
    /* the adopted main thread has no trampoline: park it */
    for (;;) {
#ifdef _WIN32
        Sleep(INFINITE);
#else
        pause();
#endif
    }
}

void wait_token(Lock &lk, HostThread *h) {
    h->cv.wait(lk, [&] { return G.run == h->t || h->cancelled; });
    if (h->cancelled) exit_host_thread(lk, h);
}

/* Caller (the token holder) has already changed its own state (waiting,
 * suspended, ready-at-tail...). Give the token away and wait for it. */
void block(Lock &lk) {
    HostThread *h = t_self;
    bool hadIrq = t_irqOff;
    if (hadIrq) {
        t_irqOff = false;
        irq_release();
    }
    hand_off(lk);
    if (G.run != h->t) wait_token(lk, h);
    if (hadIrq) {
        lk.unlock();
        irq_acquire();
        t_irqOff = true;
        lk.lock();
    }
}

/* __OSReschedule / SelectThread(yield) for the calling thread. */
void reschedule(Lock &lk, bool yield = false) {
    HostThread *h = t_self;
    if (!h || t_inIrq || G.run != h->t) {
        kick(lk);
        return;
    }
    OSThread *self = h->t;
    if (self->state == ST_RUNNING) {
        if (G.schedDisable > 0) return;
        int hp = highest_ready();
        if (yield ? hp > self->priority : hp >= self->priority) return;
        self->state = ST_READY;
        set_run(self);
    }
    block(lk);
}

/* OSSleepThread for the calling thread (K held). */
void sleep_on(Lock &lk, OSThreadQueue *q) {
    OSThread *self = t_self->t;
    self->state = ST_WAITING;
    self->queue = q;
    enqueue_prio(q, self);
    block(lk);
}

void wakeup_queue(OSThreadQueue *q) {
    while (OSThread *t = dequeue_head(q)) {
        t->state = ST_READY;
        t->queue = nullptr;
        if (t->suspend <= 0) set_run(t);
    }
}

void unlock_all_mutex(OSThread *t) {
    while (OSMutex *m = t->mutexQueue.head) {
        mutexq_remove(&t->mutexQueue, m);
        m->count = 0;
        m->thread = nullptr;
        wakeup_queue(&m->queue);
    }
}

void cancel_sleep(HostThread *h) {
    if (!h->sleep_gen) return;
    h->sleep_gen = 0;
    for (size_t i = 0; i < G.sleeps.size(); ++i)
        if (G.sleeps[i].h == h) {
            G.sleeps.erase(G.sleeps.begin() + i);
            break;
        }
}

/* ---- thread internals -------------------------------------------------- */
s32 resume_locked(OSThread *t) {
    s32 old = t->suspend--;
    if (t->suspend < 0) {
        t->suspend = 0;
    } else if (t->suspend == 0) {
        switch (t->state) {
        case ST_READY:
            t->priority = effective_priority(t);
            set_run(t);
            break;
        case ST_WAITING:
            if (t->queue) {
                dequeue_item(t->queue, t);
                t->priority = effective_priority(t);
                enqueue_prio(t->queue, t);
            } else {
                t->priority = effective_priority(t);
            }
            if (t->mutex) update_priority(t->mutex->thread);
            break;
        }
    }
    return old;
}

s32 suspend_locked(OSThread *t) {
    s32 old = t->suspend++;
    if (old == 0) {
        switch (t->state) {
        case ST_RUNNING:
            g_hint = true;
            t->state = ST_READY;
            break;
        case ST_READY:
            unset_run(t);
            break;
        case ST_WAITING:
            if (t->queue) {
                dequeue_item(t->queue, t);
                t->priority = 32;
                enqueue_tail(t->queue, t);
            }
            if (t->mutex) update_priority(t->mutex->thread);
            break;
        }
    }
    return old;
}

void timer_main();
void dispatcher_main();

void start_host_thread(void (*fn)(void *), void *arg, const char *name) {
#ifdef _WIN32
    (void)name;
    struct Tramp { void (*fn)(void *); void *arg; };
    Tramp *tp = new Tramp{fn, arg};
    HANDLE th = (HANDLE)_beginthreadex(
        nullptr, (unsigned)kHostStack,
        [](void *p) -> unsigned {
            Tramp t = *(Tramp *)p;
            delete (Tramp *)p;
            t.fn(t.arg);
            return 0;
        },
        tp, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!th) {
        SWV_LOG("FATAL: cannot create host thread %s", name);
        abort();
    }
    CloseHandle(th);
#else
    struct Tramp { void (*fn)(void *); void *arg; char name[16]; };
    Tramp *tp = new Tramp{fn, arg, {}};
    strncpy(tp->name, name, sizeof tp->name - 1);
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, kHostStack);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_t th;
    int rc = pthread_create(
        &th, &a,
        [](void *p) -> void * {
            Tramp t = *(Tramp *)p;
            delete (Tramp *)p;
#ifdef __linux__
            pthread_setname_np(pthread_self(), t.name);
#endif
            t.fn(t.arg);
            return nullptr;
        },
        tp);
    pthread_attr_destroy(&a);
    if (rc) {
        SWV_LOG("FATAL: cannot create host thread %s (%d)", name, rc);
        abort();
    }
#endif
}

void globals_locked() {
    if (G.inited) return;
    G.t0 = std::chrono::steady_clock::now();
    /* OSGetTime counts from 2000-01-01 00:00 local time, like the Wii RTC */
    time_t now = time(nullptr);
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &now);
    long gmtoff = 0;
    {
        TIME_ZONE_INFORMATION tz;
        DWORD r = GetTimeZoneInformation(&tz);
        gmtoff = -(long)(tz.Bias + (r == TIME_ZONE_ID_DAYLIGHT ? tz.DaylightBias : 0)) * 60;
    }
#else
    localtime_r(&now, &lt);
    long gmtoff = lt.tm_gmtoff;
#endif
    s64 secs = (s64)now + gmtoff - 946684800LL;
    G.timeOffset = secs * (s64)SWV_TIMER_CLOCK;
    start_host_thread([](void *) { dispatcher_main(); }, nullptr, "rvl-irq");
    start_host_thread([](void *) { timer_main(); }, nullptr, "rvl-timer");
    G.inited = true;
}

void ensure_globals() {
    if (G.inited) return;
    Lock lk(G.K);
    globals_locked();
}

/* Adopt the calling thread as the default (main) thread: priority 16, detached. */
void adopt_main_locked(Lock &lk) {
    globals_locked();
    HostThread *h = new HostThread;
    h->is_main = true;
    OSThread *t = &G.mainThread;
    h->t = t;
    bind_host(t, h);
    t->state = ST_RUNNING;
    t->attr = 1;
    t->priority = t->base = 16;
    t->suspend = 0;
    t->val = (void *)-1;
    active_add(t);
    G.mainHost = h;
    t_self = h;
    if (!G.run && !G.dispatchBusy) {
        G.run = t;
        swv_lomem_set_current_thread(t);
    } else {
        t->state = ST_READY;
        set_run(t);
        wait_token(lk, h);
    }
}

/* The calling Wii thread, adopting the process main thread on first use.
 * nullptr for other host threads. */
HostThread *self_or_adopt() {
    if (t_self) return t_self;
    Lock lk(G.K);
    if (!G.mainHost) {
        adopt_main_locked(lk);
        return t_self;
    }
    return nullptr;
}

[[noreturn]] void not_a_wii_thread(const char *fn) {
    SWV_LOG("FATAL: %s called from a host thread that is not a Wii thread", fn);
    abort();
}

/* ---- dispatcher and timer threads -------------------------------------- */
void dispatcher_main() {
    Lock lk(G.K);
    for (;;) {
        G.dispatchCv.wait(lk, [] { return !G.irqQ.empty() && !G.run && !G.dispatchBusy; });
        G.dispatchBusy = true;
        drain_irqs(lk);
        G.dispatchBusy = false;
        if (!G.run) {
            if (OSThread *n = dequeue_highest()) grant(n);
        }
    }
}

void post_locked(const IrqItem &it) {
    G.irqQ.push_back(it);
    g_irqPending = true;
    if (!G.run && !G.dispatchBusy) G.dispatchCv.notify_one();
}

void insert_alarm(OSAlarm *a) {
    OSAlarm *prev = nullptr, *n = G.alarmHead;
    while (n && n->fire <= a->fire) prev = n, n = n->next;
    a->prev = prev;
    a->next = n;
    if (n) n->prev = a;
    if (prev) prev->next = a; else G.alarmHead = a;
}
void remove_alarm(OSAlarm *a) {
    if (a->prev) a->prev->next = a->next; else if (G.alarmHead == a) G.alarmHead = a->next;
    if (a->next) a->next->prev = a->prev;
    a->prev = a->next = nullptr;
}
bool alarm_armed(OSAlarm *a) {
    for (OSAlarm *n = G.alarmHead; n; n = n->next)
        if (n == a) return true;
    return false;
}

void timer_main() {
    Lock lk(G.K);
    for (;;) {
        auto next = std::chrono::steady_clock::time_point::max();
        if (G.alarmHead) next = ticks_to_tp(G.alarmHead->fire);
        for (const SleepEntry &s : G.sleeps)
            if (s.when < next) next = s.when;
        if (next == std::chrono::steady_clock::time_point::max()) G.timerCv.wait(lk);
        else G.timerCv.wait_until(lk, next);

        auto now = std::chrono::steady_clock::now();
        OSTime nowT = G.timeOffset + now_ticks();
        /* sleeps: resume the sleeper directly (interrupt-context work under K) */
        bool woke = false;
        for (size_t i = 0; i < G.sleeps.size();) {
            SleepEntry s = G.sleeps[i];
            if (s.when <= now) {
                G.sleeps.erase(G.sleeps.begin() + i);
                if (s.h->sleep_gen == s.gen) {
                    s.h->sleep_gen = 0;
                    if (!s.h->cancelled && is_active(s.h->t)) {
                        resume_locked(s.h->t);
                        woke = true;
                    }
                }
            } else {
                ++i;
            }
        }
        if (woke) kick(lk);
        /* alarms: queue the handler as an interrupt */
        while (G.alarmHead && G.alarmHead->fire <= nowT) {
            OSAlarm *a = G.alarmHead;
            remove_alarm(a);
            OSAlarmHandler hnd = a->handler;
            if (a->period > 0) {
                s64 n = (nowT - a->start) / a->period + 1;
                a->fire = a->start + n * a->period;
                insert_alarm(a);
            } else {
                a->handler = nullptr;
            }
            if (hnd) post_locked(IrqItem{nullptr, nullptr, a, hnd});
        }
    }
}

} // namespace

/* ======================================================================= */
extern "C" {

void swv_os_init(void) { self_or_adopt(); }
void swv_os_lazy_init(void) { self_or_adopt(); }
int swv_is_wii_thread(void) { return t_self != nullptr; }
long long swv_ticks_now(void) {
    ensure_globals();
    return now_ticks();
}
OSTime swv_os_time_offset(void) {
    ensure_globals();
    return G.timeOffset;
}

void swv_sched_check(void) {
    HostThread *h = t_self;
    if (!h || t_inIrq || t_irqOff) return;
    if (!g_irqPending.load(std::memory_order_relaxed) && !g_hint.load(std::memory_order_relaxed)) return;
    Lock lk(G.K);
    g_hint = false;
    if (G.run != h->t) return;
    if (!G.irqQ.empty()) drain_irqs(lk);
    reschedule(lk);
}

/* ---- contract: scheduler ------------------------------------------------ */
void swv_sched_leave(void) {
    HostThread *h = t_self;
    if (!h) return;
    if (h->leave_depth++ > 0) return;
    if (t_inIrq) return; /* interrupt handlers keep the CPU (left stays false) */
    Lock lk(G.K);
    if (G.run != h->t) return; /* called from interrupt context or while not holding the token */
    h->leave_irq = t_irqOff;
    if (t_irqOff) {
        t_irqOff = false;
        irq_release();
    }
    OSThread *self = h->t;
    self->state = ST_WAITING; /* blocked in host code; queue stays NULL */
    self->queue = nullptr;
    h->left = true;
    hand_off(lk);
}

void swv_sched_enter(void) {
    HostThread *h = t_self;
    if (!h) return;
    if (h->leave_depth <= 0) return;
    if (--h->leave_depth > 0) return;
    Lock lk(G.K);
    if (h->cancelled) exit_host_thread(lk, h);
    if (!h->left) return; /* leave was a no-op */
    h->left = false;
    OSThread *self = h->t;
    if (self->state == ST_WAITING && !self->queue) {
        self->state = ST_READY;
        if (self->suspend <= 0) set_run(self);
        kick(lk);
    }
    wait_token(lk, h);
    if (h->leave_irq) {
        h->leave_irq = false;
        lk.unlock();
        irq_acquire();
        t_irqOff = true;
    }
}

/* ---- contract: interrupts ---------------------------------------------- */
int OSDisableInterrupts(void) {
    if (t_irqOff) return 0;
    swv_sched_check(); /* interrupts are about to be masked: deliver what is pending */
    irq_acquire();
    t_irqOff = true;
    return 1;
}
int OSEnableInterrupts(void) {
    if (!t_irqOff) return 1;
    if (t_inIrq) return 0; /* stay masked inside interrupt handlers */
    t_irqOff = false;
    irq_release();
    swv_sched_check();
    return 0;
}
int OSRestoreInterrupts(int level) {
    if (level) return OSEnableInterrupts();
    if (t_irqOff) return 0;
    irq_acquire();
    t_irqOff = true;
    return 1;
}
int swv_irq_disable(void) { return OSDisableInterrupts(); }
void swv_irq_restore(int level) { OSRestoreInterrupts(level); }

void swv_irq_post(void (*fn)(void *), void *arg) {
    ensure_globals();
    Lock lk(G.K);
    post_locked(IrqItem{fn, arg, nullptr, nullptr});
}

/* ---- threads ------------------------------------------------------------ */
static void thread_trampoline(void *p) {
    HostThread *h = (HostThread *)p;
    t_self = h;
    {
        Lock lk(G.K);
        h->cv.wait(lk, [&] { return G.run == h->t || h->cancelled; });
        if (h->cancelled) {
            lk.unlock();
            delete h;
            return;
        }
    }
    if (setjmp(h->jb) == 0) {
        h->has_jb = true;
        void *r = h->func(h->arg);
        extern void OSExitThread(void *);
        OSExitThread(r);
    }
    /* longjmp from OSExitThread / cancellation: K is not held */
    t_self = nullptr;
    delete h;
}

BOOL OSCreateThread(OSThread *t, void *(*func)(void *), void *param, void *stack, u32 stackSize, OSPriority prio,
                    u16 attr) {
    self_or_adopt();
    if (prio < 0 || prio > 31) return 0;
    HostThread *h = new HostThread;
    h->func = func;
    h->arg = param;
    h->t = t;
    {
        Lock lk(G.K);
        memset(&t->context, 0, sizeof t->context);
        bind_host(t, h);
        t->state = ST_READY;
        t->attr = attr & 1;
        t->priority = t->base = prio;
        t->suspend = 1;
        t->val = (void *)-1;
        t->queue = nullptr;
        t->next = t->prev = nullptr;
        t->mutex = nullptr;
        t->joinQueue.head = t->joinQueue.tail = nullptr;
        t->mutexQueue.head = t->mutexQueue.tail = nullptr;
        t->stackBegin = stack;
        t->stackEnd = (u8 *)stack - stackSize;
        t->error = 0;
        t->specific[0] = t->specific[1] = nullptr;
        active_add(t);
    }
    char name[16];
    snprintf(name, sizeof name, "wii-p%d", (int)prio);
    start_host_thread(thread_trampoline, h, name);
    return 1;
}

void OSExitThread(void *val) {
    HostThread *h = self_or_adopt();
    if (!h) not_a_wii_thread(__func__);
    if (t_irqOff) {
        t_irqOff = false;
        irq_release();
    }
    Lock lk(G.K);
    OSThread *self = h->t;
    if (self->attr & 1) {
        active_remove(self);
        self->state = 0;
    } else {
        self->state = ST_MORIBUND;
        self->val = val;
    }
    unlock_all_mutex(self);
    wakeup_queue(&self->joinQueue);
    cancel_sleep(h);
    h->cancelled = true;
    unbind_host(self, h);
    hand_off(lk);
    exit_host_thread(lk, h);
}

void OSCancelThread(OSThread *t) {
    HostThread *me = self_or_adopt();
    Lock lk(G.K);
    HostThread *h = host_of(t);
    switch (t->state) {
    case ST_READY:
        if (t->suspend <= 0) unset_run(t);
        break;
    case ST_RUNNING:
        break;
    case ST_WAITING:
        if (t->queue) {
            dequeue_item(t->queue, t);
            t->queue = nullptr;
        }
        if (t->suspend <= 0 && t->mutex) update_priority(t->mutex->thread);
        break;
    default:
        return;
    }
    if (t->attr & 1) {
        active_remove(t);
        t->state = 0;
    } else {
        t->state = ST_MORIBUND;
    }
    unlock_all_mutex(t);
    wakeup_queue(&t->joinQueue);
    if (h) {
        cancel_sleep(h);
        h->cancelled = true;
        unbind_host(t, h);
        if (h == me) {
            if (t_irqOff) {
                t_irqOff = false;
                irq_release();
            }
            hand_off(lk);
            exit_host_thread(lk, h);
        }
        h->cv.notify_one();
    }
    reschedule(lk);
}

BOOL OSJoinThread(OSThread *t, void **val) {
    HostThread *h = self_or_adopt();
    if (!h) not_a_wii_thread(__func__);
    Lock lk(G.K);
    if (!(t->attr & 1) && t->state != ST_MORIBUND && t->joinQueue.head == nullptr) {
        sleep_on(lk, &t->joinQueue);
        if (!is_active(t)) return 0;
    }
    if (t->state == ST_MORIBUND) {
        if (val) *val = t->val;
        active_remove(t);
        t->state = 0;
        return 1;
    }
    return 0;
}

void OSDetachThread(OSThread *t) {
    Lock lk(G.K);
    t->attr |= 1;
    if (t->state == ST_MORIBUND) {
        active_remove(t);
        t->state = 0;
    }
    wakeup_queue(&t->joinQueue);
    reschedule(lk);
}

s32 OSResumeThread(OSThread *t) {
    self_or_adopt();
    Lock lk(G.K);
    s32 old = resume_locked(t);
    reschedule(lk);
    return old;
}

s32 OSSuspendThread(OSThread *t) {
    self_or_adopt();
    Lock lk(G.K);
    s32 old = suspend_locked(t);
    reschedule(lk);
    return old;
}

BOOL OSIsThreadSuspended(OSThread *t) { return t->suspend > 0; }
BOOL OSIsThreadTerminated(OSThread *t) { return t->state == ST_MORIBUND || t->state == 0; }

OSThread *OSGetCurrentThread(void) {
    HostThread *h = self_or_adopt();
    return h ? h->t : nullptr;
}

void OSYieldThread(void) {
    HostThread *h = self_or_adopt();
    if (!h) return;
    Lock lk(G.K);
    if (G.run != h->t) return;
    if (!G.irqQ.empty() && !t_irqOff) drain_irqs(lk);
    reschedule(lk, true);
}

s32 OSDisableScheduler(void) {
    Lock lk(G.K);
    return G.schedDisable++;
}
s32 OSEnableScheduler(void) {
    Lock lk(G.K);
    return G.schedDisable--;
}

BOOL OSSetThreadPriority(OSThread *t, OSPriority prio) {
    if (prio < 0 || prio > 31) return 0;
    Lock lk(G.K);
    if (t->base != prio) {
        t->base = prio;
        update_priority(t);
        reschedule(lk);
    }
    return 1;
}
OSPriority OSGetThreadPriority(OSThread *t) { return t->base; }

void OSInitThreadQueue(OSThreadQueue *q) { q->head = q->tail = nullptr; }

void OSSleepThread(OSThreadQueue *q) {
    HostThread *h = self_or_adopt();
    if (!h) not_a_wii_thread(__func__);
    if (t_inIrq) {
        SWV_LOG("OSSleepThread called in interrupt context: ignored");
        return;
    }
    Lock lk(G.K);
    sleep_on(lk, q);
}

void OSWakeupThread(OSThreadQueue *q) {
    Lock lk(G.K);
    wakeup_queue(q);
    reschedule(lk);
}

void *OSGetThreadSpecific(s32 i) {
    HostThread *h = self_or_adopt();
    return (h && i >= 0 && i < 2) ? h->t->specific[i] : nullptr;
}
void OSSetThreadSpecific(s32 i, void *p) {
    HostThread *h = self_or_adopt();
    if (h && i >= 0 && i < 2) h->t->specific[i] = p;
}

s32 OSCheckActiveThreads(void) {
    Lock lk(G.K);
    s32 n = 0;
    for (OSThread *a = G.active.head; a; a = a->nextActive) ++n;
    return n;
}

/* Idle function: the SDK runs it once on a detached priority-31 thread. */
OSThread *OSSetIdleFunction(void (*fn)(void *), void *param, void *stack, u32 stackSize) {
    if (fn) {
        if (G.idleThread.state == 0) {
            OSCreateThread(&G.idleThread, (void *(*)(void *))fn, param, stack, stackSize, 31, 1);
            OSResumeThread(&G.idleThread);
            return &G.idleThread;
        }
    } else if (G.idleThread.state != 0) {
        OSCancelThread(&G.idleThread);
    }
    return nullptr;
}
OSThread *OSGetIdleThread(void) { return G.idleThread.state != 0 ? &G.idleThread : nullptr; }

/* ---- sleeping ----------------------------------------------------------- */
void OSSleepTicks(OSTime ticks) {
    /* m2c leftover: OSSleepTicks(0, t) passed (hi, lo) halves; on i386 that
     * arrives as lo = 0, hi = t, i.e. t << 32 ticks (hours). Undo it. */
    if (ticks >= (1LL << 32) && (ticks & 0xFFFFFFFFLL) == 0) {
        static bool warned;
        if (!warned) {
            warned = true;
            SWV_LOG("OSSleepTicks(0x%llx): split (hi, lo) argument, using hi as the tick count", (long long)ticks);
        }
        ticks >>= 32;
    }
    HostThread *h = self_or_adopt();
    if (!h) {
        auto ns = ticks_to_ns(ticks > 0 ? ticks : 0);
#ifdef _WIN32
        Sleep((DWORD)(ns / 1000000));
#else
        struct timespec ts = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
        nanosleep(&ts, nullptr);
#endif
        return;
    }
    Lock lk(G.K);
    if (G.run != h->t) return;
    OSThread *self = h->t;
    h->sleep_gen = ++G.sleepGen;
    auto when = std::chrono::steady_clock::now() + std::chrono::nanoseconds(ticks_to_ns(ticks > 0 ? ticks : 0));
    G.sleeps.push_back(SleepEntry{when, h, h->sleep_gen});
    G.timerCv.notify_one();
    suspend_locked(self);
    reschedule(lk);
    cancel_sleep(h); /* woken early by OSResumeThread */
}

/* ---- mutexes ------------------------------------------------------------ */
void OSInitMutex(OSMutex *m) {
    m->queue.head = m->queue.tail = nullptr;
    m->thread = nullptr;
    m->count = 0;
}

void OSLockMutex(OSMutex *m) {
    HostThread *h = self_or_adopt();
    if (!h) not_a_wii_thread(__func__);
    swv_sched_check();
    Lock lk(G.K);
    OSThread *self = h->t;
    for (;;) {
        OSThread *owner = m->thread;
        if (!owner) {
            m->thread = self;
            m->count++;
            mutexq_tail(&self->mutexQueue, m);
            break;
        } else if (owner == self) {
            m->count++;
            break;
        } else {
            self->mutex = m;
            promote_thread(owner, self->priority);
            sleep_on(lk, &m->queue);
            self->mutex = nullptr;
        }
    }
}

void OSUnlockMutex(OSMutex *m) {
    HostThread *h = self_or_adopt();
    if (!h) not_a_wii_thread(__func__);
    Lock lk(G.K);
    OSThread *self = h->t;
    if (m->thread == self && --m->count == 0) {
        mutexq_remove(&self->mutexQueue, m);
        m->thread = nullptr;
        if (self->priority < self->base) self->priority = effective_priority(self);
        wakeup_queue(&m->queue);
        reschedule(lk);
    }
}

BOOL OSTryLockMutex(OSMutex *m) {
    HostThread *h = self_or_adopt();
    if (!h) not_a_wii_thread(__func__);
    Lock lk(G.K);
    OSThread *self = h->t;
    if (!m->thread) {
        m->thread = self;
        m->count++;
        mutexq_tail(&self->mutexQueue, m);
        return 1;
    }
    if (m->thread == self) {
        m->count++;
        return 1;
    }
    return 0;
}

void OSInitCond(OSCond *c) { c->head = c->tail = nullptr; }

void OSWaitCond(OSCond *c, OSMutex *m) {
    HostThread *h = self_or_adopt();
    if (!h) not_a_wii_thread(__func__);
    Lock lk(G.K);
    OSThread *self = h->t;
    if (m->thread != self) return;
    s32 count = m->count;
    m->count = 0;
    mutexq_remove(&self->mutexQueue, m);
    m->thread = nullptr;
    if (self->priority < self->base) self->priority = effective_priority(self);
    wakeup_queue(&m->queue); /* no switch: we go to sleep right after */
    sleep_on(lk, c);
    /* relock (OSLockMutex without the K drop) */
    for (;;) {
        OSThread *owner = m->thread;
        if (!owner) {
            m->thread = self;
            mutexq_tail(&self->mutexQueue, m);
            break;
        }
        self->mutex = m;
        promote_thread(owner, self->priority);
        sleep_on(lk, &m->queue);
        self->mutex = nullptr;
    }
    m->count = count;
}

void OSSignalCond(OSCond *c) { OSWakeupThread(c); }

/* ---- message queues ----------------------------------------------------- */
void OSInitMessageQueue(OSMessageQueue *mq, OSMessage *buf, s32 count) {
    mq->sendQueue.head = mq->sendQueue.tail = nullptr;
    mq->recvQueue.head = mq->recvQueue.tail = nullptr;
    mq->buffer = buf;
    mq->capacity = count;
    mq->front = 0;
    mq->size = 0;
}

BOOL OSSendMessage(OSMessageQueue *mq, OSMessage msg, s32 flags) {
    HostThread *h = self_or_adopt();
    Lock lk(G.K);
    while (mq->capacity <= mq->size) {
        if (!(flags & 1) || !h || t_inIrq) return 0;
        sleep_on(lk, &mq->sendQueue);
    }
    mq->buffer[(mq->front + mq->size) % mq->capacity] = msg;
    mq->size++;
    wakeup_queue(&mq->recvQueue);
    reschedule(lk);
    return 1;
}

BOOL OSJamMessage(OSMessageQueue *mq, OSMessage msg, s32 flags) {
    HostThread *h = self_or_adopt();
    Lock lk(G.K);
    while (mq->capacity <= mq->size) {
        if (!(flags & 1) || !h || t_inIrq) return 0;
        sleep_on(lk, &mq->sendQueue);
    }
    mq->front = (mq->front + mq->capacity - 1) % mq->capacity;
    mq->buffer[mq->front] = msg;
    mq->size++;
    wakeup_queue(&mq->recvQueue);
    reschedule(lk);
    return 1;
}

BOOL OSReceiveMessage(OSMessageQueue *mq, OSMessage *msg, s32 flags) {
    HostThread *h = self_or_adopt();
    Lock lk(G.K);
    while (mq->size == 0) {
        if (!(flags & 1) || !h || t_inIrq) return 0;
        sleep_on(lk, &mq->recvQueue);
    }
    if (msg) *msg = mq->buffer[mq->front];
    mq->front = (mq->front + 1) % mq->capacity;
    mq->size--;
    wakeup_queue(&mq->sendQueue);
    reschedule(lk);
    return 1;
}

/* ---- alarms ------------------------------------------------------------- */
void OSCreateAlarm(OSAlarm *a) {
    a->handler = nullptr;
    a->tag = 0;
}

static void set_alarm(OSAlarm *a, OSTime fire, OSTime period, OSTime start, OSAlarmHandler h) {
    Lock lk(G.K);
    if (alarm_armed(a)) remove_alarm(a);
    a->handler = h;
    a->period = period;
    a->start = start;
    a->fire = fire;
    if (period > 0) {
        OSTime now = G.timeOffset + now_ticks();
        if (a->fire < now) a->fire = start + ((now - start) / period + 1) * period;
    }
    insert_alarm(a);
    G.timerCv.notify_one();
}

void OSSetAlarm(OSAlarm *a, OSTime tick, OSAlarmHandler h) {
    ensure_globals();
    set_alarm(a, G.timeOffset + now_ticks() + tick, 0, 0, h);
}
void OSSetAbsAlarm(OSAlarm *a, OSTime time, OSAlarmHandler h) {
    ensure_globals();
    set_alarm(a, time, 0, 0, h);
}
void OSSetPeriodicAlarm(OSAlarm *a, OSTime start, OSTime period, OSAlarmHandler h) {
    ensure_globals();
    set_alarm(a, start + period, period, start, h);
}

void OSCancelAlarm(OSAlarm *a) {
    Lock lk(G.K);
    if (alarm_armed(a)) remove_alarm(a);
    a->handler = nullptr;
}

void OSCancelAlarms(u32 tag) {
    if (!tag) return;
    Lock lk(G.K);
    for (OSAlarm *a = G.alarmHead; a;) {
        OSAlarm *n = a->next;
        if (a->tag == tag) {
            remove_alarm(a);
            a->handler = nullptr;
        }
        a = n;
    }
}

BOOL OSCheckAlarmQueue(void) { return 1; }
void OSSetAlarmTag(OSAlarm *a, u32 tag) { a->tag = tag; }
void OSSetAlarmUserData(OSAlarm *a, void *data) { a->userData = data; }
void *OSGetAlarmUserData(const OSAlarm *a) { return a->userData; }

/* ---- time --------------------------------------------------------------- */
SWV_WEAK OSTime OSGetTime(void) {
    ensure_globals();
    swv_sched_check();
    return G.timeOffset + now_ticks();
}
SWV_WEAK OSTick OSGetTick(void) { return (OSTick)OSGetTime(); }
SWV_WEAK OSTime OSGetSystemTime(void) { return OSGetTime(); }
SWV_WEAK OSTime OSGetNativeTime(void) { return OSGetTime(); }

} // extern "C"

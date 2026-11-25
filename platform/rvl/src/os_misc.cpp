/* OS odds and ends: reporting, reset/power callbacks and the exit paths,
 * calendar time, the IPL font, cache ops (no-ops), SC (system config). */
#include "rvl_internal.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace {
int g_report = -1; /* -1: not decided yet (env SWV_OSREPORT) */
swv_exit_handler g_exitHandler = nullptr;
void (*g_resetCb)(void) = nullptr;
void (*g_powerCb)(void) = nullptr;

int sc_env(const char *name, int def) {
    const char *e = getenv(name);
    return (e && *e) ? atoi(e) : def;
}
int g_scLanguage = -1, g_scAspect = -1, g_scSound = -1;
OSFontHeader *g_font = nullptr; /* last OSInitFont buffer */

bool report_on() {
    if (g_report < 0) g_report = sc_env("SWV_OSREPORT", 1) ? 1 : 0;
    return g_report != 0;
}

[[noreturn]] void do_exit(int kind, unsigned arg) {
    static const char *names[] = {"OSShutdownSystem", "OSRestart", "OSReturnToMenu", "OSReturnToDataManager"};
    SWV_LOG("%s(%u): leaving the game", names[kind & 3], arg);
    fflush(stdout);
    if (g_exitHandler) g_exitHandler(kind, arg);
    exit(0);
}

void call_reset(void *) { if (g_resetCb) g_resetCb(); }
void call_power(void *) { if (g_powerCb) g_powerCb(); }

/* --- the IPL font: an ANSI header with a blank I4 sheet ----------------- */
constexpr u16 kFontCell = 16;
constexpr u16 kSheetW = 256, kSheetH = 256;            /* 16 x 16 cells */
constexpr u32 kSheetSize = (u32)kSheetW * kSheetH / 2; /* I4 */
} // namespace

extern "C" {

void swv_os_set_report(int enabled) { g_report = enabled ? 1 : 0; }
void swv_os_set_exit_handler(swv_exit_handler fn) { g_exitHandler = fn; }
void swv_os_press_power(void) { swv_irq_post(call_power, nullptr); }
void swv_os_press_reset(void) { swv_irq_post(call_reset, nullptr); }

/* ---- reporting ---------------------------------------------------------- */
SWV_WEAK void OSVReport(const char *fmt, va_list ap) {
    if (!report_on()) return;
    vfprintf(stdout, fmt, ap);
    fflush(stdout);
}
SWV_WEAK void OSReport(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    OSVReport(fmt, ap);
    va_end(ap);
}
SWV_WEAK void OSPanic(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[rvl] OSPanic in %s:%d: ", file ? file : "?", line);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    abort();
}
/* OSFatal(GXColor fg, GXColor bg, const char *msg): GXColor is 4 bytes by value */
SWV_WEAK void OSFatal(u32 fg, u32 bg, const char *msg) {
    (void)fg;
    (void)bg;
    fprintf(stderr, "[rvl] OSFatal: %s\n", msg ? msg : "");
    abort();
}
void OSRegisterVersion(const char *id) {
    if (getenv("SWV_OS_VERBOSE")) SWV_LOG("OSRegisterVersion: %s", id ? id : "");
}

/* ---- reset / power ------------------------------------------------------ */
typedef void (*OSResetCallback)(void);
typedef void (*OSPowerCallback)(void);
OSResetCallback OSSetResetCallback(OSResetCallback cb) {
    OSResetCallback old = g_resetCb;
    g_resetCb = cb;
    return old;
}
OSPowerCallback OSSetPowerCallback(OSPowerCallback cb) {
    OSPowerCallback old = g_powerCb;
    g_powerCb = cb;
    return old;
}
BOOL OSGetResetButtonState(void) { return 0; }
BOOL OSGetResetSwitchState(void) { return 0; }
u32 OSGetResetCode(void) { return 0; }
void OSRestart(u32 resetCode) { do_exit(1, resetCode); }
void OSShutdownSystem(void) { do_exit(0, 0); }
void OSReturnToMenu(void) { do_exit(2, 0); }
void OSReturnToDataManager(void) { do_exit(3, 0); }
void OSResetSystem(int reset, u32 resetCode, BOOL forceMenu) {
    (void)forceMenu;
    do_exit(reset ? 1 : 0, resetCode);
}
void OSRebootSystem(void) { do_exit(1, 0); }

/* ---- calendar time (SDK OSTime.c semantics) ----------------------------- */
SWV_WEAK void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime *td) {
    const s64 tps = SWV_TIMER_CLOCK;
    s64 secs = ticks / tps;
    s64 rem = ticks % tps;
    if (rem < 0) {
        rem += tps;
        secs -= 1;
    }
    td->usec = (int)(rem * 1000000 / tps % 1000);
    td->msec = (int)(rem * 1000 / tps);
    time_t t = (time_t)(secs + 946684800LL); /* OSTime counts local time from 2000-01-01 */
    struct tm tm;
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    td->sec = tm.tm_sec;
    td->min = tm.tm_min;
    td->hour = tm.tm_hour;
    td->mday = tm.tm_mday;
    td->mon = tm.tm_mon;
    td->year = tm.tm_year + 1900;
    td->wday = tm.tm_wday;
    td->yday = tm.tm_yday;
}
SWV_WEAK OSTime OSCalendarTimeToTicks(OSCalendarTime *td) {
    struct tm tm = {};
    tm.tm_sec = td->sec;
    tm.tm_min = td->min;
    tm.tm_hour = td->hour;
    tm.tm_mday = td->mday;
    tm.tm_mon = td->mon;
    tm.tm_year = td->year - 1900;
#ifdef _WIN32
    s64 secs = (s64)_mkgmtime(&tm);
#else
    s64 secs = (s64)timegm(&tm);
#endif
    secs -= 946684800LL;
    return secs * (s64)SWV_TIMER_CLOCK + (s64)td->msec * (SWV_TIMER_CLOCK / 1000) +
           (s64)td->usec * (SWV_TIMER_CLOCK / 1000000);
}

/* ---- IPL font -------------------------------------------------------------
 * The game reads OSFontHeader fields (cell and sheet sizes, format) and
 * texture coordinates from OSGetFontTexture for its debug text. We provide a
 * consistent ANSI header with a blank sheet: debug text draws invisible. */
u16 OSGetFontEncode(void) { return 0; /* ANSI (non-Japanese console) */ }
u16 OSSetFontEncode(u16 enc) { (void)enc; return 0; }

BOOL OSInitFont(OSFontHeader *font) {
    if (!font) return 0;
    g_font = font;
    memset(font, 0, sizeof *font);
    font->fontType = 0;
    font->firstChar = 0x20;
    font->lastChar = 0xFF;
    font->invalChar = 0x20;
    font->ascent = 13;
    font->descent = 3;
    font->width = kFontCell;
    font->leading = 0;
    font->cellWidth = kFontCell;
    font->cellHeight = kFontCell;
    font->sheetSize = kSheetSize;
    font->sheetFormat = 0; /* GX_TF_I4 */
    font->sheetColumn = kSheetW / kFontCell;
    font->sheetRow = kSheetH / kFontCell;
    font->sheetWidth = kSheetW;
    font->sheetHeight = kSheetH;
    font->widthTable = 0x30;                             /* 224 width bytes after the header */
    font->sheetImage = 0x200;                            /* offset of the sheet in the buffer */
    font->sheetFullSize = kSheetSize;
    font->c0 = 0; font->c1 = 0xFF; font->c2 = 0; font->c3 = 0xFF;
    u8 *base = (u8 *)font;
    memset(base + font->widthTable, kFontCell / 2, 0x100 - 0x20);
    memset(base + font->sheetImage, 0, kSheetSize);      /* 0x200 + 0x8000 fits the game's 0x20000 buffer */
    return 1;
}

BOOL OSLoadFont(OSFontHeader *font, void *tmp) { (void)tmp; return OSInitFont(font); }

/* OSGetFontTexture(string, &image, &x, &y, &width): returns the next character. */
char *OSGetFontTexture(const char *s, void **image, s32 *x, s32 *y, s32 *width) {
    unsigned c = (unsigned char)*s;
    if (c) s++;
    if (c < 0x20) c = 0x20;
    unsigned idx = c - 0x20;
    unsigned cols = kSheetW / kFontCell;
    if (image) *image = g_font ? (u8 *)g_font + 0x200 : nullptr;
    if (x) *x = (s32)((idx % cols) * kFontCell);
    if (y) *y = (s32)((idx / cols % (kSheetH / kFontCell)) * kFontCell);
    if (width) *width = kFontCell / 2;
    return (char *)s;
}
char *OSGetFontWidth(const char *s, s32 *width) {
    if (*s) s++;
    if (width) *width = kFontCell / 2;
    return (char *)s;
}

/* ---- fast cast / paired-single setup: nothing to do on x86 --------------- */
void OSInitFastCast(void) {}

/* ---- cache (Other RVL SDK): coherent on PC ------------------------------- */
/* Memory is coherent on PC, but the GX bridge caches textures uploaded from
 * game memory: a flush/store tells it the range may have been rewritten. */
static void (*s_dc_flush_hook)(const void *, unsigned int);
extern "C" void swv_set_dcflush_hook(void (*fn)(const void *, unsigned int)) { s_dc_flush_hook = fn; }
static inline void dc_notify(void *a, u32 n) { if (s_dc_flush_hook && n) s_dc_flush_hook(a, n); }
SWV_WEAK void DCFlushRange(void *a, u32 n) { dc_notify(a, n); }
SWV_WEAK void DCFlushRangeNoSync(void *a, u32 n) { dc_notify(a, n); }
SWV_WEAK void DCStoreRange(void *a, u32 n) { dc_notify(a, n); }
SWV_WEAK void DCStoreRangeNoSync(void *a, u32 n) { dc_notify(a, n); }
SWV_WEAK void DCInvalidateRange(void *, u32) {}
SWV_WEAK void DCTouchRange(void *, u32) {}
SWV_WEAK void DCZeroRange(void *addr, u32 n) {
    uintptr_t a = (uintptr_t)addr & ~(uintptr_t)31;
    uintptr_t e = ((uintptr_t)addr + n + 31) & ~(uintptr_t)31;
    memset((void *)a, 0, e - a);
}
void DCEnable(void) {}
void DCDisable(void) {}
void DCFreeze(void) {}
void DCUnfreeze(void) {}
void DCFlushRangeInternal(void *, u32) {}
SWV_WEAK void ICInvalidateRange(void *, u32) {}
void ICFlashInvalidate(void) {}
void ICEnable(void) {}
void ICDisable(void) {}
void ICSync(void) {}
void PPCSync(void) {}
void OSSync(void) {}
static u8 g_lockedCache[16 * 1024] __attribute__((aligned(32)));
SWV_WEAK void LCEnable(void) {}
SWV_WEAK void LCDisable(void) {}
SWV_WEAK void *LCGetBase(void) { return g_lockedCache; }
SWV_WEAK void LCLoadBlocks(void *dst, void *src, u32 n) { memcpy(dst, src, n * 32); }
SWV_WEAK void LCStoreBlocks(void *dst, void *src, u32 n) { memcpy(dst, src, n * 32); }
SWV_WEAK u32 LCLoadData(void *dst, void *src, u32 n) { memcpy(dst, src, n); return (n + 31) / 32; }
SWV_WEAK u32 LCStoreData(void *dst, void *src, u32 n) { memcpy(dst, src, n); return (n + 31) / 32; }
SWV_WEAK u32 LCQueueLength(void) { return 0; }
SWV_WEAK void LCQueueWait(u32) {}
SWV_WEAK void LCFlushQueue(void) {}

/* ---- SC (system configuration) ------------------------------------------ */
void swv_sc_set_language(int lang) { g_scLanguage = lang; }
void swv_sc_set_aspect(int wide) { g_scAspect = wide ? 1 : 0; }
void swv_sc_set_sound_mode(int mode) { g_scSound = mode; }

void SCInit(void) {}
u32 SCCheckStatus(void) { return 0; /* SC_STATUS_OK */ }
u8 SCGetLanguage(void) {
    if (g_scLanguage < 0) g_scLanguage = sc_env("SWV_LANGUAGE", 1); /* 1 = English */
    return (u8)g_scLanguage;
}
u8 SCGetAspectRatio(void) {
    if (g_scAspect < 0) g_scAspect = sc_env("SWV_ASPECT", 1) ? 1 : 0; /* 1 = 16:9 */
    return (u8)g_scAspect;
}
u8 SCGetSoundMode(void) {
    if (g_scSound < 0) g_scSound = sc_env("SWV_SOUND_MODE", 1); /* 1 = stereo */
    return (u8)g_scSound;
}
u8 SCGetProgressiveMode(void) { return 1; }
u8 SCGetEuRgb60Mode(void) { return 0; }
u8 SCGetScreenSaverMode(void) { return 0; }

} // extern "C"

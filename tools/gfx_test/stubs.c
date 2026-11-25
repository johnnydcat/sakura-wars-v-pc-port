/* gfx_test stubs: the platform.h scheduler/IRQ contract (workstream E implements it for real), the OS
 * cache calls, and the few game helpers the converter TUs (text_80398158.c, text_80399ADC.c) reference. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "swv/gfx.h"
#include "swv/platform.h"

/* ---- platform.h (E) */
static int s_irq;
void swv_sched_leave(void) {}
void swv_sched_enter(void) {}
int swv_irq_disable(void) { return s_irq++; }
void swv_irq_restore(int level) { s_irq = level; }
void swv_irq_post(void (*fn)(void *), void *arg) { fn(arg); }

/* ---- OS cache (E): forward flushes to the texture invalidation hook */
void DCFlushRange(void *p, uint32_t n) { swv_gfx_invalidate_range(p, n); }
void DCFlushRangeNoSync(void *p, uint32_t n) { swv_gfx_invalidate_range(p, n); }
void DCStoreRange(void *p, uint32_t n) { swv_gfx_invalidate_range(p, n); }
void DCInvalidateRange(void *p, uint32_t n) { (void)p, (void)n; }

/* ---- game helpers used by the converter */
static uint8_t s_scratch[1024 * 1024] __attribute__((aligned(32)));
int32_t IzScratch_GetBase(void) { return (int32_t)(uintptr_t)s_scratch; }
void IzStdMemcpy(void *d, const void *s, uint32_t n) { memcpy(d, s, n); }
void IzStdMemZero(void *d, uint32_t n) { memset(d, 0, n); }
void HyReportError(int32_t a, int32_t b) { fprintf(stderr, "gfx_test: HyReportError(%d, %#x)\n", a, b); }
int32_t IzChunk_GetMagic(int32_t *p) { return *p; } /* native load; the game compares with SWV_FOURCC */
uint8_t *IzChunk_GetData(uint8_t *p) {
    uint32_t off;
    memcpy(&off, p + 8, 4);
    return p + off;
}
int32_t IzTexInfo_InitFromHtsfImage(void *a, int32_t b, void *c) {
    (void)a, (void)b, (void)c;
    fprintf(stderr, "gfx_test: HTSF image chunks not handled\n");
    return 0;
}
void *IzVideo_GetRenderMode(void) { return 0; }
float IzVideo_GetFbWidth(void) { return 640.0f; }
float IzVideo_GetFbHeight(void) { return 480.0f; }
uint8_t gIzVideo[0x40];

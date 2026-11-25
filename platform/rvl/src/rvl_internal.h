/* Internal interfaces between the platform/rvl TUs. */
#ifndef SWV_RVL_INTERNAL_H
#define SWV_RVL_INTERNAL_H
#include "rvl_types.h"
#include "swv/rvl.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Wii timebase: bus clock 243 MHz, ticks = bus / 4. */
#define SWV_BUS_CLOCK   243000000u
#define SWV_CORE_CLOCK  729000000u
#define SWV_TIMER_CLOCK (SWV_BUS_CLOCK / 4u)

/* Weak definitions for symbols aurora also defines (OSReport, OSGetTime, DC*,
 * ...): if both libraries end up linked, aurora's strong copy wins instead of
 * a duplicate-symbol error. COFF weak support is patchy, so not on Windows. */
#if defined(__ELF__)
#define SWV_WEAK __attribute__((weak))
#define SWV_WEAK_REF __attribute__((weak))
#else
#define SWV_WEAK
#define SWV_WEAK_REF
#endif

#define SWV_LOG(...) do { fprintf(stderr, "[rvl] " __VA_ARGS__); fputc('\n', stderr); } while (0)

/* os_sched.cpp */
void swv_os_lazy_init(void);
OSTime swv_os_time_offset(void);      /* OSGetTime() - swv_ticks_now() */

/* mem_map.cpp */
void swv_lomem_set_current_thread(OSThread *t);

#ifdef __cplusplus
}
#endif
#endif

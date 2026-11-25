/* platform/rvl shim: the minimal "revolution/os.h" the decomp's MEM sources
 * (src/RVL_SDK/mem, headers in include/sdk/rvl/revolution/mem) need, instead
 * of the full SDK OS header chain. OSMutex has the Wii layout (0x18). */
#ifndef SWV_SHIM_REVOLUTION_OS_H
#define SWV_SHIM_REVOLUTION_OS_H
#include "revolution/types.h"
#ifdef __cplusplus
extern "C" {
#endif
struct OSThread;
typedef struct OSThreadQueue { struct OSThread *head, *tail; } OSThreadQueue;
typedef struct OSMutex {
    OSThreadQueue queue;
    struct OSThread *thread;
    s32 count;
    struct OSMutex *next, *prev;
} OSMutex;
void OSInitMutex(OSMutex *);
void OSLockMutex(OSMutex *);
void OSUnlockMutex(OSMutex *);
int OSDisableInterrupts(void);
int OSRestoreInterrupts(int);
void OSReport(const char *, ...);
#ifdef __cplusplus
}
#endif
#endif

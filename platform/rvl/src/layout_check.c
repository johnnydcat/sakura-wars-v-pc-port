/* Compile-time check that the PC mirrors in rvl_types.h match the layouts the
 * game is compiled against: the decomp's include/revolution/os.h and nand.h,
 * built like the game TUs (clang -m32 -malign-double, TARGET_PC). This TU
 * includes only the decomp headers; it produces no code. */
#include <stddef.h>
#include "revolution/os.h"
#include "revolution/nand.h"

#if !defined(__i386__) || !defined(__clang__) && !defined(__GNUC__)
#error "layout check expects i686 clang/gcc"
#endif

#define CHECK(expr) _Static_assert(expr, #expr)

/* must match rvl_types.h */
CHECK(sizeof(OSContext) == 0x2C8);
CHECK(sizeof(OSThread) == 0x318);
CHECK(offsetof(OSThread, state) == 0x2C8);
CHECK(offsetof(OSThread, flags) == 0x2CA);
CHECK(offsetof(OSThread, suspend) == 0x2CC);
CHECK(offsetof(OSThread, priority) == 0x2D0);
CHECK(offsetof(OSThread, base) == 0x2D4);
CHECK(offsetof(OSThread, val) == 0x2D8);
CHECK(offsetof(OSThread, queue) == 0x2DC);
CHECK(offsetof(OSThread, next) == 0x2E0);
CHECK(offsetof(OSThread, prev) == 0x2E4);
CHECK(offsetof(OSThread, joinQueue) == 0x2E8);
CHECK(offsetof(OSThread, mutex) == 0x2F0);
CHECK(offsetof(OSThread, mutexQueue) == 0x2F4);
CHECK(offsetof(OSThread, nextActive) == 0x2FC);
CHECK(offsetof(OSThread, prevActive) == 0x300);
CHECK(offsetof(OSThread, stackBegin) == 0x304);
CHECK(offsetof(OSThread, stackEnd) == 0x308);
CHECK(offsetof(OSThread, error) == 0x30C);
CHECK(offsetof(OSThread, specific) == 0x310);
CHECK(sizeof(OSMutex) == 0x18);
CHECK(offsetof(OSMutex, thread) == 0x08);
CHECK(offsetof(OSMutex, count) == 0x0C);
CHECK(offsetof(OSMutex, next) == 0x10);
CHECK(sizeof(OSThreadQueue) == 0x8);
CHECK(sizeof(OSMessageQueue) == 0x20);
CHECK(offsetof(OSMessageQueue, buffer) == 0x10);
CHECK(offsetof(OSMessageQueue, size) == 0x1C);
CHECK(sizeof(OSAlarm) == 0x30);
CHECK(offsetof(OSAlarm, fire) == 0x08);
CHECK(offsetof(OSAlarm, prev) == 0x10);
CHECK(offsetof(OSAlarm, period) == 0x18);
CHECK(offsetof(OSAlarm, start) == 0x20);
CHECK(offsetof(OSAlarm, userData) == 0x28);
CHECK(sizeof(NANDFileInfo) == 0x8C);
CHECK(sizeof(NANDStatus) == 0x8);
CHECK(sizeof(NANDCommandBlock) == 0xBC);
CHECK(offsetof(NANDCommandBlock, callback) == 0x4);
CHECK(sizeof(NANDBanner) == 0xF0A0);

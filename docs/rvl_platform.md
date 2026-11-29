# Workstream E: the Revolution OS platform layer (`platform/rvl`)

Status (2026-11-25): `libswv_rvl.a` implements OS (threads, scheduler, interrupts, mutex/cond,
message queues, alarms, time, arenas, misc), DC* cache ops, DVD over the extracted disc, NAND over a
save directory, SC, MEM heaps, the CodeWarrior runtime helpers and HBM stubs. Every symbol of these
groups in `docs/unresolved_symbols.txt` is defined (see "Symbol coverage"). `tools/rvl_test`
passes 151/151 checks, including 40 sequential and 28 parallel repeat runs.

Later state (2026-11-27): the game runs on this layer (`docs/bringup.md`). Of the "Open problems" at the end,
1 and 2 are fixed in the decomp under `TARGET_PC`, 3 is done (`swv/platform.h` declares the three functions),
and the Windows paths of 6 build with clang-cl, run under Wine and, since session 21 of `docs/bringup.md`, on one
real Windows PC (`docs/windows_build.md` says what that covers). The per-user folder (`save`, `config`, `cache`,
`logs`) dates from session 24 and the UTF-8 / UTF-16 file names from session 25 (sections "DVD" and "NAND, SC, HBM" below).

Build (from PORT):

```
cmake -B build-rvl -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake -DSWV_WITH_AURORA=OFF
ninja -C build-rvl rvl_test
./build-rvl/platform/rvl/rvl_test/rvl_test [scratch-dir]
```

`platform/rvl/CMakeLists.txt` also builds standalone (`cmake -S platform/rvl ...`, C++17).
The test reads the disc from `SWV_TEST_DISC` (else `SWV_DATA`, else `../SakuraWarsVWii/DATA/files` relative to
the working directory; without a disc the DVD checks are skipped) and compares entry numbers with `SWV_TEST_FST` (default `<disc>/../sys/fst.bin`).

## Files

| File | Contents |
|---|---|
| `include/swv/rvl.h` | public extras beyond the platform contract (`swv/platform.h`): `swv_os_init`, `swv_sched_check`, `swv_dvd_resolve`, `swv_nand_set_root`, SC config, exit/power hooks |
| `src/rvl_types.h` | the Wii structs the game shares with us (OSThread 0x318, OSMutex 0x18, OSMessageQueue 0x20, OSAlarm 0x30, DVDFileInfo 0x3C, NANDFileInfo 0x8C, NANDBanner 0xF0A0, ...) with `static_assert`s |
| `src/layout_check.c` | compiled like a game TU (`-malign-double`, `TARGET_PC`) against the decomp's `include/revolution/os.h` and `nand.h`; asserts the same offsets as `rvl_types.h` (it fails without `-malign-double`) |
| `src/mem_map.cpp` | `swv_mem_init`, low-memory globals, MEM1/MEM2 arenas, address translation |
| `src/os_sched.cpp` | run-token scheduler, threads, interrupts, mutex, cond, message queues, alarms, sleep, time |
| `src/os_misc.cpp` | OSReport/OSPanic/OSFatal, reset/power callbacks, OSRestart & co, calendar time, IPL font, DC/IC/LC cache ops, SC |
| `src/dvd.cpp` | DVD on the extracted `files/` directory |
| `src/nand.cpp` | NAND on the save directory |
| `src/fs_util.h` | UTF-8 file names for `dvd.cpp` / `nand.cpp`: aliases of `platform/include/swv/u8path.h` (Windows: UTF-16 at the API, `\\?\` for long paths; session 25) |
| `src/rvl_internal.h` | internal interfaces between the TUs |
| `src/hbm_stub.c` | Home Button Menu stubs |
| `src/runtime.c` | CW runtime: array new/delete, PTMF, global destructor chain, `__cvt_fp2unsigned`, 64-bit helpers |
| `src/mem_heap_ext.c` + decomp `src/RVL_SDK/mem/{mem_expHeap,mem_heapCommon,mem_list,mem_allocator}.c` | MEM heaps (below) |
| `shim/` | minimal `revolution/os.h`, `<mem.h>`, `<cstddef>` for the decomp MEM sources only |

### Struct layouts and `-malign-double`

The platform TUs are **not** compiled with `-malign-double`: glibc's `struct stat` (and similar) would
change layout under it. Instead `rvl_types.h` marks every 8-byte member that the PPC EABI aligns to 8
with `alignas(8)` (only `OSAlarm.fire/period/start` and `OSContext`), and `layout_check.c` proves
that the game's view (decomp headers + `-malign-double`) has the same offsets. OSContext is opaque to
us except `gpr[0..1]`, which hold a magic and the pointer to the host-side thread record.

## Memory map

`swv_mem_init()` maps MEM1 at `0x80000000` (24 MB) and MEM2 at `0x90000000` (64 MB):
`mmap(MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE)` on Linux, `VirtualAlloc(MEM_RESERVE|MEM_COMMIT)`
at the fixed address on Windows (the exe must be linked `/LARGEADDRESSAWARE`;
the error message says so). It runs from a `constructor(101)` in `mem_map.cpp`, before every
default-priority static constructor and long before `main` starts SDL/Dawn. `main` calls it again
(idempotent; returns 0 or -1). On failure it prints the overlapping `/proc/self/maps` lines (or
`VirtualQuery` info) and returns -1; `OSGetMEM*Arena*` then abort with a message.
`SWV_MEM_NO_EARLY_MAP=1` disables the constructor.

**Result on this machine** (Arch, x86-64 kernel, `-m32` process): both ranges map;
`/proc/self/maps` shows `80000000-81800000` and `90000000-94000000`; the whole of both ranges is
writable; the game's pointer-range check (`text_8004C920.cpp`) classifies arena pointers correctly.

Low-memory globals (host byte order, because the PC game reads them natively):

| Address | Value | |
|---|---|---|
| 0x80000000 | `"SAKENS"`, disc 0, version 0 | DVDDiskID (disc `boot.bin`) |
| 0x80000018 / 1C | 0x5D1C9EA3 / 0 | Wii / GC disc magic |
| 0x80000020 / 24 | 0x0D15EA5E / 1 | boot magic, version |
| 0x80000028 | 0x01800000 | physical MEM1 size |
| 0x8000002C | 1 | console type (nonzero = hardware) |
| 0x80000030 / 34 | 0x80760720 / 0x817E3840 | arena lo / hi (updated by `OSSetMEM1ArenaLo/Hi`) |
| 0x80000038 / 3C | 0 | FST (none: DVD is file based) |
| 0x800000CC | 0 | TV mode NTSC |
| 0x800000E4 | current OSThread* | mirrored at every token handoff |
| 0x800000F0 | 0x01800000 | simulated memory size |
| **0x800000F8** | **243000000** | bus clock, read 58x by the game (`OSSleepTicks` conversions, nw4r alarms) |
| 0x800000FC | 729000000 | core clock |
| 0x80003118 / 1C | 0x04000000 | MEM2 physical / simulated size |
| 0x80003120 | 0x94000000 | end of MEM2 |
| 0x80003124 / 28 | 0x90000800 / 0x93E00800 | MEM2 arena lo / hi |
| 0x80003138 / 40 | 0x11 / 0x00240000 | Hollywood revision, IOS version |

The game reads only 0x800000F8 (grep of `src/auto`, `src/Izumi`); the rest is for SDK-derived code.
Arenas: MEM1 `[0x80760720, 0x817E3840)`, MEM2 `[0x90000800, 0x93E00800)` (platform_spec §2.3). With
the decomp's exp heap, `IzSys_Boot`'s sequence gets 0x10830C0 bytes of MEM1 and 0x3DFFFA0 of MEM2,
32-byte aligned, more than `GnkMemMap` needs (0xFA8F40 / 0x3423900).

## Scheduler

Every `OSThread` is a host thread (1 MB host stack; the game's stack argument is recorded in
`stackBegin/stackEnd` but not used). Only the holder of the **run token** runs Wii code. The
scheduler is a port of the SDK's `OSThread.c`/`OSMutex.c`/`OSMessage.c` logic operating on the game's
own structs (state, suspend count, priority/base, run and wait queues through `next/prev`, join
queue, mutex queue, active list), guarded by one host mutex. Handing the token over is a condition
variable notify. Semantics:

- **Strict priorities** 0 (highest) to 31, no time slicing. The highest-priority ready thread gets
  the token whenever the holder blocks, yields or makes a higher-priority thread ready.
- **FIFO among equals**: a thread that blocks, yields or is preempted goes to the tail of its
  priority's run queue; `OSYieldThread` rotates equal priorities, never yields to lower ones.
  Test: main and two priority-16 threads yielding give `mABmABmABm`.
- **Immediate switches** from the holder's own calls: `OSResumeThread`, `OSWakeupThread`,
  `OSUnlockMutex`, `OSSendMessage`, `OSSetThreadPriority`, ... switch inside the call when they make a
  higher-priority thread ready (test: resuming a priority-10 thread from main runs it before
  `OSResumeThread` returns; resuming a priority-20 one does not; order `aHbLc`).
- **Cooperative preemption** for wakeups from interrupt context (alarm, sleep expiry, DVD/NAND/VI
  callbacks, `swv_sched_enter`): they flag a pending preemption, taken at the holder's next
  **check point**: every `OSLockMutex`, `OSDisableInterrupts`, `OSRestoreInterrupts(1)`,
  `OSGetTime`, DVD/NAND call, or `swv_sched_check()`. The check costs two relaxed atomic loads
  when nothing is pending. Test: a priority-25 thread spinning on `OSLockMutex` is preempted when
  main's 5 ms sleep ends, and makes zero progress while main then spins 20 ms without SDK calls.
- **Suspend/resume** as the SDK: counts, `OSResumeThread` on a running or ready thread only
  decrements (clamped at 0). The GnkBatchThread pattern (same priority as main, self-suspend,
  resumed every frame) runs exactly one job per main-thread block.
- **Sleeping**: `OSSleepTicks` suspends the caller and a timer thread resumes it at the deadline
  (the SDK uses an alarm the same way). `OSSleepThread`/`OSWakeupThread` use priority-ordered queues.
  A sleep of `t << 32` ticks with a zero low word is treated as `t` (logged once): that is how the
  m2c leftover `OSSleepTicks(0, t)` arrives on i386 (at the time still present unguarded in
  `auto/text_801F11C8.cpp`, which declared `OSSleepTicks(s32, s32)`; fixed in the decomp since).
- **Mutexes** with the SDK's priority inheritance (test: a priority-12 thread blocking on a mutex
  held by a priority-20 one raises the owner to 12; it drops back to 20 on unlock; order `lhuHe`),
  recursive counts, `OSTryLockMutex`, unlock-all on exit/cancel. `OSInitCond/OSWaitCond/OSSignalCond`.
- **Message queues**: `OSInitMessageQueue`, `OSSendMessage`, `OSJamMessage`, `OSReceiveMessage`,
  blocking and non-blocking.
- **Exit, join, detach, cancel**: `OSExitThread` (also when the entry function returns),
  `OSJoinThread`, `OSDetachThread`, `OSCancelThread` of self, of a ready/suspended thread, of a thread
  blocked in a Wii wait, sleeping, or blocked in host code between `swv_sched_leave/enter` (it exits
  when it comes back). A cancelled thread leaves through `longjmp` to its trampoline (no unwinding,
  as on the Wii) and never runs Wii code again; its sleep timer is removed.
- `OSSetIdleFunction`/`OSGetIdleThread` as the game's SDK: the function runs once on a detached
  priority-31 thread; `OSSetIdleFunction(0, ...)` cancels it.
- `OSDisableScheduler/OSEnableScheduler` suppress voluntary switches of the running thread
  (blocking still blocks).
- **Main thread**: `swv_os_init()` adopts the calling thread as the default thread (priority 16,
  detached). The first scheduling-relevant OS call adopts lazily, so boot must make sure that is the
  process main thread (call `swv_os_init()` first). Blocking OS calls from other host threads abort
  with a message; non-blocking ones (wakeups, resumes, sends) are treated as interrupt context.

### Interrupts

- `OSDisableInterrupts/OSEnableInterrupts/OSRestoreInterrupts` = `swv_irq_disable/restore`: a global
  "irq lock" owned by one host thread at a time; the interrupt state is per thread, as on the Wii.
- `swv_irq_post(fn, arg)` (any host thread) queues interrupt work. It runs **on the CPU holder with
  the irq lock held**: the token holder at its next check point while it has interrupts enabled
  (immediately on `OSRestoreInterrupts(1)`), or, when every Wii thread is blocked, a dispatcher host
  thread that takes the CPU, runs the callbacks, then hands the token to the highest ready thread.
  Inside callbacks `OSDisableInterrupts` returns 0 and nothing reschedules until they finish.
- Every blocking point releases the caller's irq lock and retakes it before returning, so
  `IzVIWaitRetraceCount` (interrupts disabled across `VIWaitForRetrace`) works. Tested both through
  `OSSleepTicks` and through `swv_sched_leave/enter`.
- A host thread holding `swv_irq_disable` delays interrupt delivery until it restores (tested).

### `swv_sched_leave/enter` (contract)

`leave` makes the caller "blocked in host code" (state WAITING, no queue), releases its irq lock and
hands the token on; `enter` makes it ready again and waits for the token (a higher-priority returning
thread preempts the holder at its next check point). Nested pairs count; inside interrupt callbacks
and on non-Wii threads both are no-ops. DVD synchronous reads and DVD cancel waits use them.

### Alarms and time

- `OSCreateAlarm`, `OSSetAlarm`, `OSSetAbsAlarm`, `OSSetPeriodicAlarm`, `OSCancelAlarm`,
  `OSCancelAlarms(tag)`, `OSSetAlarmTag`, `OSSet/GetAlarmUserData`. A timer host thread keeps the
  game's alarms in a sorted list through their own `prev/next` fields and posts the handler as an
  interrupt; a one-shot alarm's `handler` is cleared when it fires, periodic ones re-arm on the
  period grid. Measured: 10 ms one-shot fires after 10.0-10.1 ms; a 5 ms periodic alarm hits 10 times
  in 52 ms, none after cancel.
- `OSGetTime` = ticks since 2000-01-01 00:00 local time (Wii RTC epoch) at **bus clock / 4 = 60.75 MHz**
  (measured 60.751 MHz); `OSGetTick` its low word; `OSTicksToCalendarTime/OSCalendarTimeToTicks`.

## DVD

- Root: `swv_set_data_root(path)` (or `SWV_DATA_ROOT`), the directory that holds `DISK1/`.
  `DVDInit` indexes it once. The game executable always sets it (`--data`, `SWV_DATA`, `sakurawars5.ini`),
  so `SWV_DATA_ROOT` matters only for stand-alone tools. The game reads its data files through CRI's ADXF
  (`docs/cri.md`), not through this API.
- Overlay (session 13 of `docs/bringup.md`, the two installed game versions): `swv_set_data_overlay(path)`
  names a second tree; a file that exists there under the same relative path replaces the root's (host path and
  size) when the index is built; files only in the overlay are not added. `src/main/main.cpp` sets it from
  `overlay=` in `sakurawars5.ini` (`docs/options.md`); `platform/cri` has the same for its own lookups.
- **Entry numbers follow the disc FST**: pre-order walk, root = 0, names sorted case-insensitively
  by their **upper-case** form (`_` sorts after letters). Checked against the disc's `sys/fst.bin`:
  all 3453 ASCII paths get the same entry numbers, 3455 entries on both sides (the one Shift-JIS
  name, a `.lnk` file, is UTF-8 on the host and skipped).
- Lookups are case-insensitive; a leading `/` is optional, `\`, `//`, `.` and `..` are handled,
  relative paths use the `DVDChangeDir` directory. Failed lookups are always logged; `SWV_DVD_LOG=1`
  logs every lookup. `swv_dvd_resolve()` gives other layers (CRI, audio) the same resolver.
- `DVDFileInfo` is the game's 0x3C layout: `startAddr` = entry number, `length` = file size (at
  +0x34, where `IzfsFile` reads it), command block state/transferred size maintained.
- `DVDReadPrio` (sync) reads on the caller with the token released. `DVDReadAsyncPrio` queues to one
  FIFO worker thread (priority ignored); completion is an interrupt that sets the block state and calls
  the callback with the length. Reads may run up to 31 bytes past EOF (zero-filled, requested length
  reported); further is zero-filled with a warning.
- `DVDCancel`, `DVDCancelAsync`, `DVDCancelAll`, `DVDCancelAllAsync`: queued requests complete with
  -3 (CANCELED); the sync forms wait until no read for the block (or any read) is still writing
  into game memory, including synchronous reads on other threads (the game frees the idle loader's
  buffers right after `DVDCancelAll`; tested with a 16 MB read).
- Also: `DVDFastOpen`, `DVDConvertPathToEntrynum`, `DVDClose`, `DVDGetCommandBlockStatus`,
  `DVDGetFileInfoStatus`, `DVDGetTransferredSize`, `DVDGetDriveStatus` (busy while a read is in
  flight), directory API (`DVDOpenDir/FastOpenDir/ReadDir/CloseDir/RewindDir/ChangeDir/
  GetCurrentDir/ConvertEntrynumToPath`), disk ID and drive stubs.

## NAND, SC, HBM

- Per-user folder (`swv_user_dir()`, session 24): `swv_user_set_dir()` (the game's `--user-dir DIR`), else
  `$SWV_USER_DIR`, else `$XDG_DATA_HOME/SakuraWarsV` (`~/.local/share/SakuraWarsV`), `%APPDATA%\SakuraWarsV` on
  Windows (read with `GetEnvironmentVariableW`, kept as UTF-8). `swv_user_subdir("config" | "cache" | "logs")`
  makes and returns a sub-folder of it (aurora's `userPath`, `cachePath`, the log fallback; `src/main/main.cpp`).
- NAND root: `swv_nand_set_root()` (the game's `--save DIR`), else `$SWV_SAVE_DIR`, else `<per-user folder>/save`.
  Only with the default root: if `save` does not exist yet and `savefile.dat` sits directly in the per-user folder
  (the layout before session 24), one `[rvl] NAND:` line says that this file is not used and where to move it;
  nothing is moved. The title home dir
  `/title/00010000/53414b45/data` is the root itself, so the game's `savefile.dat` and `banner.bin`
  keep their names; `/tmp` is `<root>/tmp` (emptied by `NANDInit`, as the Wii does at boot); other
  absolute paths go to `<root>/nand/...`.
- All `NAND*Async` calls the game uses plus their synchronous forms, `NANDSeek/GetLength/CreateDir/
  GetType/ChangeDir/GetCurrentDir`. Operations complete on the caller; the callback is queued as an
  interrupt (delivered before the call returns when interrupts are enabled). Results follow the SDK
  (`-6` EXISTS, `-12` NOEXISTS, bytes for read/write). `NANDMove` replaces an existing target, which
  the game's /tmp-then-move save relies on. `NANDCheckAsync` reports enough space.
  `NANDInitBanner` writes the Wii format (BE `WIBN`, flag, UTF-16BE comments).
- SC: `SCInit`, `SCCheckStatus` (0), `SCGetLanguage` (1 English; `SWV_LANGUAGE` or
  `swv_sc_set_language`, the game's `--lang N`), `SCGetAspectRatio` (0 = 4:3, fixed; the game never
  calls it), `SCGetSoundMode` (1 stereo; `SWV_SOUND_MODE`),
  `SCGetProgressiveMode` (1), `SCGetEuRgb60Mode`, `SCGetScreenSaverMode`.
- HBM: stubs. `HBMCalc` returns 0 and `HBMGetSelectBtnNum` returns `HBM_SELECT_HOMEBTN` (0), so when
  the player opens the menu the game's `GnkHbm` code immediately takes its "closed, back to the game"
  path (`homebutton.cpp`, case 0: volumes, pads and DPD restored).

## MEM

The decomp's MEM sources are portable and compiled unchanged: `mem_expHeap.c`,
`mem_heapCommon.c`, `mem_list.c`, `mem_allocator.c` (the game's four symbols plus the rest of the exp
heap API). They use bitfields, but only internally, so the x86 bit order does not matter. The
decomp's `mem_frameHeap.c` belongs to a different header set (ogws) and there is no unit heap, so
`mem_heap_ext.c` reimplements the frame heap (head/tail allocation, free modes, record/free by
state, adjust, resize) and the unit heap, plus their allocators, on the same `heapCommon.h`.
Because the heaps sit at the Wii addresses with the Wii header sizes, the game's
`MEMGetAllocatableSizeForExpHeapEx(h, 4)` then `MEMAllocFromAllocator(align 32)` sequence succeeds
exactly as on the Wii (the first block lands on 0x80760780).

## Runtime, OS misc

- `__construct_array`, `__destroy_arr`, `__construct_new_array`, `__destroy_new_array` (CW 16-byte
  header `{size, count}`; frees through the game's `GnkDeleteArray`, a weak reference),
  `__ptmf_test`/`__ptmf_cmpr` on the 12-byte CW PMF, `lbl_803C9750` (= `__ptmf_null`, 16 zero bytes),
  `__register_global_object`/`__destroy_global_chain` (not run at exit: the game never exits through
  main), `__cvt_fp2unsigned(double)` with CW saturation, 64-bit div/mod/shift/convert helpers.
- `OSReport/OSVReport` (stdout; `SWV_OSREPORT=0` silences), `OSPanic/OSFatal` (abort), `OSRegisterVersion`
  (logged with `SWV_OS_VERBOSE` set).
- `OSSetResetCallback/OSSetPowerCallback`; `swv_os_press_power/reset()` queue them as interrupts
  (G: call on window close). `OSRestart/OSShutdownSystem/OSReturnToMenu/OSReturnToDataManager`
  call `swv_os_set_exit_handler`'s handler, default `exit(0)`.
- IPL font: `OSGetFontEncode` = 0 (ANSI, so the game carves 0x20000 for it), `OSInitFont` writes a
  consistent ANSI header (16x16 cells, 256x256 I4 sheet at +0x200) with a **blank** sheet, and
  `OSGetFontTexture/OSGetFontWidth` return matching coordinates: the debug font draws invisible.
- `OSInitFastCast` empty; DC/IC/LC cache operations are no-ops (`DCZeroRange` zeroes).

## Symbol coverage (groups owned by E)

Checked with `nm` on `libswv_rvl.a` against `docs/unresolved_symbols.txt`; libc and toolchain
symbols against `/usr/lib32/libc.so.6`, `libm.so.6`, `libstdc++.so.6` and the 32-bit `libgcc.a`:

| Group | Symbols | in libswv_rvl | host libs / linker | missing |
|---|---|---|---|---|
| OS | 38 | 38 | 0 | 0 |
| Other RVL SDK (DC*) | 4 | 4 | 0 | 0 |
| DVD | 9 | 9 | 0 | 0 |
| NAND/CNT/ARC | 12 | 12 | 0 | 0 |
| SC | 4 | 4 | 0 | 0 |
| MEM | 4 | 4 | 0 | 0 |
| HBM | 12 | 12 | 0 | 0 |
| C++ / CW runtime | 10 | 8 | 2 (`__cxa_guard_*`, libstdc++) | 0 |
| libc / MSL_C | 28 | 0 | 28 (glibc/libm, incl. `bcmp`) | 0 |
| toolchain | 3 | 0 | 3 (`__stack_chk_fail` glibc, `__udivdi3` libgcc, `_GLOBAL_OFFSET_TABLE_` linker) | 0 |

Linking `build/libswv_game.a` (whole archive) with `libswv_rvl.a` gives no duplicate definitions.

Overlap with aurora: symbols aurora also defines (`OSReport`, `OSVReport`, `OSPanic`, `OSFatal`,
`OSGetTime`, `OSGetTick`, `OSGetSystemTime`, `OSTicksToCalendarTime`, `OSCalendarTimeToTicks`, DC/IC/LC,
`OSGetArenaLo/Hi`, `OSAllocFromArena*`, address translation) are **weak** here (ELF), so aurora's copy
wins if both end up in the link instead of failing. aurora's DVD (`lib/dolphin/dvd`) defines the same
DVD names with the 0x40 `DVDFileInfo`: keep `AURORA_ENABLE_DVD=OFF`.

## Test results (`tools/rvl_test`, 151 checks, all pass)

```
[memmap]      MEM1 80000000-81800000 mapped, MEM2 90000000-94000000 mapped in /proc/self/maps
[time]        timebase 60.751 MHz (expected 60.750)
[priority]    order: aHbLc (expected aHbLc)
[round robin] order: mABmABmABm (expected mABmABmABm)
[preemption at block / exclusivity]  slept 5.06 ms, busy thread ran ~198000 iterations, then 0 while main spun
[suspend/resume: batch thread pattern]
[mutex + priority inheritance]  order: lhuHe, low's priority while high waited: 12 (expected 12), after: 20
[cond] [message queue] [thread queues, cancel, idle function]
[alarms]      one-shot 10 ms alarm fired after 10.01 ms; periodic 5 ms alarm: 10 hits in 52 ms, 0 after cancel
[interrupts]  masked delivery, delivery on restore, release across a block, host-thread swv_irq_disable
[swv_sched_leave/enter]
[dvd]         /DISK1/FIRSTREAD.BIN -> entry 84, 682896 bytes; FST: 3453 paths compared, 0 mismatches
[nand]        home /title/00010000/53414b45/data -> <scratch>/swv_rvl_test_save; atomic save, reload, overwrite
[mem heaps: IzSys_Boot sequence]  MEM1 allocatable 0x10830c0 at 0x80760780, MEM2 0x3dfffa0 at 0x90000860
[runtime, hbm, sc]
151 checks passed, 0 failed
```

Repeated 40 times sequentially and 28 times as parallel runs (16 and 12 at once) without a failure.

## Open problems / requests

1. **`__cvt_fp2unsigned` ABI (A2; fixed since: the decomp declares it `(f64)` under `TARGET_PC`).** Its real signature takes a `double` (fp1), and that is what
   `libswv_rvl` implements. About 20 game TUs declare it with an **`f32`** parameter
   (`u8/s32/u32 __cvt_fp2unsigned(f32)`, e.g. `text_8002A794.cpp`, `text_800A8DE0.c`,
   `text_80205688.cpp`); on i386 those calls push 4 bytes instead of 8, so the function reads garbage.
   Fix in the decomp under `TARGET_PC`: declare it `(f64)` (the float argument is then promoted), or
   replace the calls with a cast. A few `__cvt_fp2unsigned();` calls with no argument (m2c dropped the
   implicit fp1: `text_80399D0C.c`, `text_80386300.c`, `text_803866D0.c`, `text_8039CDAC.c`,
   `text_80372610.c`, `text_8039ADDC.c`, `text_803914D0.c`) are broken on PC whatever we do.
2. **`OSSleepTicks(0, t)` (A2; fixed since under `TARGET_PC`)**: `auto/text_801F11C8.cpp` had 5 unguarded
   split-argument calls with an `(s32, s32)` prototype. Our heuristic makes them sleep `t` ticks, but they should be fixed
   like the others.
3. **Contract** (done: all three are in `swv/platform.h` now): `swv_os_init()` (adopt the process main
   thread, start the dispatcher and timer) was not in `swv/platform.h`; the PC entry (workstream G, `src/main/main.cpp`) must call it first on the main thread (it is in `swv/rvl.h`). Lazy
   adoption works but would adopt the wrong thread if a host thread made the first blocking OS call.
   Suggest adding it, `swv_sched_check()` and `swv_dvd_resolve()` to the contract.
4. **IzThread free-after-finish race (Wii-faithful).** `IzThread_dtor` frees the 0x318-byte OSThread
   as soon as the job sets its finished flag, while the thread may still be on its way into
   `OSExitThread` (which touches the struct). The Wii has the same window; it matters only if the
   freed memory is reused before the thread gets the token again.
5. **Preemption latency**: wakeups from interrupt context take effect at the token holder's next check
   point. A long CPU loop without SDK calls (for example HyLoader chunk setup) delays a returning
   higher-priority thread; add `swv_sched_check()` in such loops if it causes hitches.
6. **Windows**: the `VirtualAlloc`, thread and file paths were written without a Windows toolchain;
   since built with clang-cl, run under Wine and on one real Windows PC (`docs/windows_build.md`). Weak
   aliases are ELF-only (on Windows, keep aurora's duplicates out of the link). The exe needs
   `/LARGEADDRESSAWARE`.
7. Not implemented: ARC (U8 archives; used only by HBM, which is stubbed), CNT, OSFatal's screen,
   a visible debug font (the IPL font sheet is blank), `__destroy_global_chain` at exit (on purpose).

# Platform layer spec (workstream D → E, F, G)

This is the analysis behind [sdk_surface.md](sdk_surface.md), with the design for the PC platform
layer. Each claim cites the decomp file (and function) it comes from. Paths are relative to
`sakura-wars-so-long-my-love-sakens/src/` unless marked `aurora:` (the aurora clone at `f77492f`,
`lib/` or `include/`) or `disc:` (`SakuraWarsVWii/DATA/files/DISK1`). Line numbers are from the
`pc-port` working tree on 2026-11-25. That tree was being edited at the same time (workstream A), so the numbers drift; the
function names do not. **Inference** marks a conclusion that is not read directly from code.

**Later state (2026-11-27).** This is the design document written before the platform layer existed; it is
kept as written. The layer was built along these lines, with the following differences in names and places
(the per-layer documents are authoritative):

| Here | As built |
|---|---|
| `platform/rvl/vi.cpp`, `kpad.cpp`, `mtx_alias.c`, `platform/gx/` | `platform/gfx/` (`vi.cpp`, `input.cpp`, `mtx.cpp`, `gx_*.cpp`, `tpl.cpp`): [gfx_bridge.md](gfx_bridge.md) |
| `platform/rvl/` `mem.cpp`, `os_sync.cpp`, `os_alarm.cpp`, `sc.cpp`, `mem_heap.c` | `mem_map.cpp`, `os_sched.cpp`, `os_misc.cpp`, `mem_heap_ext.c` + the decomp's MEM sources: [rvl_platform.md](rvl_platform.md) |
| `audio_mixer.cpp`, `snd_wave/` (audio option B, §5) | `platform/snd/` (option B was taken): [sound.md](sound.md); CRI in `platform/cri/`: [cri.md](cri.md) |
| `platform/boot/main.cpp`, `swv_game_main(0, NULL)`, `swv_dvd_init`, `swv_nand_init` | `src/main/main.cpp`; `swv_game_main(1, {"main.dol"})`; `swv_set_data_root` + `swv_cri_set_root`, `swv_nand_set_root` (boot order in the header of `main.cpp` and in [bringup.md](bringup.md)) |
| `SWV_LE32()`, `SWV_MAGIC()`, `pc_xform.py` rules for swaps and pipe stores (§8, §10) | `SWV_SWAP32/16(x, expr)`, `SWV_FOURCC(c)` in the decomp's `include/common.h`, applied by `tools/swap_rewrite.py`, `tools/fourcc_rewrite.py`, `tools/gfx_test/wgpipe_rewrite.py`; the bus-clock reads stay as they are (MEM1 is mapped): [compat_notes.md](compat_notes.md) |
| NAND under `<userPath>/save/` (§7) | the save directory itself is the title's home dir (`--save DIR`, `SWV_SAVE_DIR`, default the `save` sub-folder of the per-user folder `~/.local/share/SakuraWarsV` / `%APPDATA%\SakuraWarsV`; aurora's `userPath` is the `config` sub-folder: [options.md](options.md), "Where the game keeps things") |
| `HBMGetSelectBtnNum` returns -1 (§10) | returns `HBM_SELECT_HOMEBTN` (0), "back to the game" |
| Input: device by what is connected (§6) | always Wii Remote + Nunchuk, fed by keyboard, mouse and gamepad: [controls.md](controls.md) |

One inference below turned out wrong and is marked in place (§4.2): EFB copy destinations are read by the CPU
in one case, the Cameratron photos ([gfx_bridge.md](gfx_bridge.md)).

---

## 0. Findings that change the plan

1. **Endianness is not free.** Besides the ~990 `__lwbrx`-family accesses, the game byte-swaps
   little-endian disc data with **shift expressions written out in C**: 749 32-bit swap idioms
   in 124 files, plus 13 16-bit ones. On x86 they swap a value that is already correct. The game
   also reads chunk magics with native loads and compares them to big-endian FourCC constants:
   188 comparisons in 42 files. Every chunk loader therefore fails on PC until both are fixed.
   Details and fixes in §8.
2. **ABI leftovers from m2c.** About 390 calls pass arguments implicitly through r3–r7 (they are
   written with zero arguments), 7 calls split a u64 into two s32, and about 20 GX colour calls
   pass a pointer where the API takes the struct by value. They compile cleanly and fail at run
   time. Workstream A has started fixing them under `#ifdef TARGET_PC`. §8.4 has a way to find all of
   them.
3. **Several aurora types are larger than the Wii ones the game embeds:** `GXTexObj`,
   `GXTlutObj`, `DVDFileInfo`, `KPADStatus`. aurora's `GXSetArray` signature differs, and aurora
   requires `GXEnd`, which the game never calls. Each needs a shim (sdk_surface.md, "Mismatches
   between aurora and the game's ABI").
4. **The game depends on Wii priority scheduling.** It has one main thread (priority 16), a batch
   worker at the same priority, a loader at priority 31 and an idle-function thread. Use **host
   threads with one run token that follows the Wii rules** (§1), not free-running threads.
5. **Audio is simpler than expected.** All 13,470 sounds in `sakurav.brsar` are WAVE sounds
   (RWSD and RWAR, DSP-ADPCM). There are no sequences, no banks and no streams. A small custom
   player for the ~40 nw4r::snd entry points the game calls is much cheaper than porting nw4r::snd
   with big-endian-aware file access plus a software AX (§5).
6. **Map MEM1 and MEM2 at their Wii addresses** (0x80000000 and 0x90000000) in the 32-bit process.
   This makes the 58 `*(u32*)0x800000F8` reads work, and it makes the game's "is this a MEM1/MEM2
   pointer" range checks work. §2.

---

## 1. Threads and scheduling

### 1.1 Inventory

| Thread | Created at | Priority | What it does |
|---|---|---|---|
| main | SDK default thread (`RVL_SDK/os/OSThread.c:126`, `priority = base = 16`) | 16 | `GnkMainLoop` (`auto/text_800117D0.c`). Blocks in `VIWaitForRetrace` (`IzFrame_End`, `auto/text_8039AA1C.c`) and in `OSSleepTicks` polling loops |
| GnkBatchThread (an `IzThread`) | `GnkBatchQueue_Init` → `IzThread_ctor(p,arg1,arg2,16)` (`auto/text_8000D868.cpp`) → `IzThread_Create` → `OSCreateThread(...,prio,1)` (`auto/text_80381C84.cpp:505`) | **16** (same as main) | `GnkBatchThread_Run`: run one job (`->v01()`), then `OSSuspendThread(self)` in a loop. Main resumes it every frame (`GnkBatchQueue_Update` → `IzThread_Resume`; `GnkRootTask_Frame` → `GnkBatchUpdate`) |
| HyLoader | `HyLoader_StartThread` (`auto/text_80372610.c`): `OSCreateThread(gHyLoaderThread, HyLoader_ThreadMain, 0, stack+0xC3D70, 0xC3D70, 0x1F, 1)` | **31** | Polls a 512-entry queue (`gHyLoaderQueue`). Runs `HyModel_SetupChunk` and `HyTexUnit_SetupChunk`, sets a ready flag, sleeps 10 ms (`OSSleepTicks(10*(bus/4/1000))`). Main publishes queue entries (`HyLoader_QueueModel`/`QueueTexture`: payload first, then `active=1/2`) and polls readiness with `while(!ready) OSSleepTicks(...)` |
| idle-function thread | `SysSoundGroupLoader_Phase2Pre` → `OSSetIdleFunction(SysSoundGroupLoader_IdleLoad, ..., lbl_8043A210+0x1000, 0x1000)` (`auto/text_8000D224.cpp`). The SDK creates a detached thread at priority 31 (`RVL_SDK/os/OSThread.c:688-699`) | 31 | Runs `GnkMsLoadGroup` once (DVD reads), then exits. Main polls `OSGetIdleThread()==0` for completion. It cancels with `DVDCancelAll(); OSSetIdleFunction(0,...)` (that is, `OSCancelThread`) in the loader's destructor |
| nw4r SoundThread | `InitSoundSystem(3,4)` (`auto/gnk_ms_manager.cpp:1170`) → `nw4r/snd/snd_SoundThread.cpp:70` | 3 | Woken by a message that the AX callback sends (`snd_SoundThread.cpp:95-106`). Exists only with audio option A |
| nw4r TaskThread | `nw4r/snd/snd_TaskThread.cpp:49` | 4 | Loads sound data (`OSSleepThread`/`OSWakeupThread` in `snd_TaskManager.cpp`). Option A only |
| CRI threads | `CRI/text_80248F88.c:258` (plus 8 `OSSetThreadPriority` calls and `OSDisableScheduler`) | various | Replaced by workstream C |
| HBM AX thread | `HBM/homebutton/HBMAxSound.cpp:335` | — | Dropped |

The game code calls `OSCreateThread` in only 2 places: HyLoader and IzThread. The only `IzThread`
users are the two `GnkBatchQueue` sites (`text_8000D868.cpp`, `GnkBatchQueue_Init` and
`GnkBatchQueue_Cancel`, both priority 0x10).

### 1.2 What the game relies on

- **No time slicing, and strict priority.** The batch thread has the same priority as main, so
  it runs only while main is blocked (in its retrace wait or an `OSSleepTicks`). A retrace does
  not preempt it. The loader and idle threads (priority 31) run only when main and batch are both
  blocked. **Inference:** main-thread code between two blocking calls is atomic with respect to
  all other game threads, and the game shares state on that basis. Examples: the loader queue is
  published without locks (`HyLoader_QueueModel`); `IzThread` start/finish flags are plain
  read-modify-writes (`IzThread_SetFinished`: `f68 |= 1`, `text_80381C84.cpp`). The heaps
  (`IzMalloc`) are shared by main, loader and batch.
- **Self-suspend and resume across threads:** `GnkBatchThread_Run` → `IzThread_Suspend(self)`.
  Main calls `OSResumeThread` on it every frame. `OSResumeThread` on a running or ready thread
  only decrements the suspend count.
- **Polling with sleeps.** 56 `OSSleepTicks` calls in 27 files are `while(!X_IsReady()) OSSleepTicks(1 µs … 10 ms)`
  (for example `auto/text_8015EFD8.cpp`, `auto/text_8001E134.cpp`, `auto/text_80198E78.cpp`).
  No busy-wait loop lacks a sleep. A search for `while(...);` found only list walks.
- **Interrupts disabled across a blocking wait.** `IzVIWaitRetraceCount` (`text_8039AA1C.c:116`)
  does `level=OSDisableInterrupts(); while(VIGetRetraceCount()<n) VIWaitForRetrace(); OSRestoreInterrupts(level);`.
  On the Wii, sleeping thread switches context and the interrupt state is per thread, so this is
  legal.
- **Cancel.** `OSCancelThread` is used on the idle thread (through `OSSetIdleFunction(0,…)`) and on
  `IzThread`s in their destructor (`text_80381C84.cpp`, `IzThread_dtor`).
- **Callers allocate the objects with Wii sizes:** `OSThread` 0x318 bytes
  (`GnkMalloc(0x318)` in `IzThread_ctor`; `u8 gHyLoaderThread[792]`), `OSMutex` 0x18 (the game's
  `IzMutex` wraps one: `auto/text_8037CE98.c`), `OSMessageQueue` 0x20, `OSAlarm` 0x30,
  `OSThreadQueue` 8 (`include/revolution/os.h`). The game also hands over stacks (`OSCreateThread`
  stack arguments, the 4 KB idle stack `lbl_8043A210`). **Ignore those stacks** and give every host
  thread at least 256 KB of its own: our replacement code runs on them, and 4 KB is too small.
- **VI retrace callbacks:** the game registers none. It has no `VISetPre/PostRetraceCallback`; the
  "retrace callback" in `IzVideo_CallRetraceCallback` is game-internal and called from
  `IzFrame_End`. **Alarms:** the game creates none. nw4r creates some (RemoteSpeaker,
  `auto/text_8029D120.c`), and so do HBM and CRI.
- **Asynchronous callbacks into game code:** `IzfsFile_ReadCallback` (DVD; it sets a global to 2,
  `auto/text_803815AC.cpp:67`) and the `GnuNand_*Callback`s (set `gGnuNandDone`/`gGnuNandResult`,
  `auto/text_800B1700.c`). Both callers reset the flag **before** issuing the request, so completing
  synchronously inside the call is also correct. `GnkMsUpdateMixSettings` is registered with
  `AXRegisterCallback` (`gnk_ms_manager.cpp:1170`); it only calls `MIXUpdateSettings`.

### 1.3 Recommendation: host threads with one run token

Each `OSThread` is a host thread (`std::thread`/pthread/Win32). Exactly one game thread holds the
**run token** at any time. The scheduler implements the RVL rules:

- **Scheduling points** are every blocking or yielding SDK entry: `OSSleepTicks`, `OSSleepThread`,
  `OSSuspendThread(self)`, a contended `OSLockMutex`, `OSReceiveMessage(BLOCK)`, `OSJoinThread`,
  `VIWaitForRetrace`, synchronous `DVDRead*`, `NAND*` (synchronous forms), thread exit, and
  `OSYieldThread`. At a scheduling point the token goes to the highest-priority ready thread,
  FIFO among equal priorities. A thread blocks on its own condition variable until it is given
  the token.
- **Wakeups from interrupt context**: DVD, NAND and AX completion, alarm expiry, retrace ticks.
  These come from host worker threads. They mark threads ready, and if a ready thread outranks
  the token holder they set `g_need_resched`. The holder yields at its next SDK call; every
  `OS*`/`DVD*`/`VI*` entry checks the flag. This is **cooperative preemption**. The Wii preempts
  immediately, but within the game the only effect is latency. Example: main wakes on a retrace
  while HyLoader is inside `HyModel_SetupChunk`, and main runs at HyLoader's next 10 ms sleep.
  **Inference:** acceptable, because HyLoader chunk setup is CPU work in the millisecond range.
  If it causes hitches, add `swv_sched_check()` calls inside long loader loops.
- **Interrupt lock.** `OSDisableInterrupts`/`OSRestoreInterrupts` take a global recursive mutex
  (`g_irq_lock`). Every interrupt-context callback (DVD/NAND completion, alarm handler, AX/AI
  callbacks) runs on its worker thread **while holding `g_irq_lock`**, so code that disables
  interrupts to guard against callbacks keeps working. Every blocking scheduling point **saves the
  caller's lock depth, releases the lock completely, blocks, then reacquires it to the same
  depth**. That reproduces the Wii behaviour that `IzVIWaitRetraceCount` relies on.
- **`OSCancelThread(t)`:** if `t` is blocked in our code, mark it cancelled and wake it; it exits
  through `pthread_exit`/`ExitThread` (no unwinding, as on the Wii) and releases the token. If
  `t == self`, exit immediately.
- **Thread objects:** store a 32-bit handle (an index into a host table) in the game's 0x318-byte
  `OSThread` and keep all host state in the side table. Mirroring `state` and `priority` at their
  Wii offsets (`include/revolution/os.h`) is cheap insurance: the game appears to use only the
  functions, but this was not checked exhaustively. Mutex, queue and message queue are implemented *inside* the Wii
  structs (owner, count, wait list). That is safe because all game threads run under the token.
- **The main thread** is the process main thread, which SDL/aurora need. `aurora_update()` and
  frame submission happen only there, inside `VIWaitForRetrace` (§9).
- **Audio threads.** With option B (§5) nw4r's priority-3/4 threads do not exist. The audio mixer
  is our own host thread (SDL audio callback) and never takes the token. With option A, nw4r's
  SoundThread and TaskThread must run **outside** the token, free-running and guarded only by
  their mutexes and `g_irq_lock`. Under the token they would starve while main renders 16–33 ms
  between blocking points. **Inference:** this is safe for nw4r, which already locks around game
  API calls (48 `OSLockMutex` and 85 `OSUnlockMutex` call sites in nw4r) because on the Wii it can
  preempt main at any instruction.

Why not free host threads with a plain big lock: that lets the loader and batch threads run in
parallel with main, which breaks the atomicity in §1.2. Why not fibers: fibers give exactly the
same semantics for game threads (one host thread multiplexes them). They need ucontext or Win32
fibers on i686 and make blocking host calls awkward. Either works; the token design is easier to
debug, because every game thread appears as a real thread in gdb and VS.

**Timing.** The tick rate is the Wii's: bus clock 243 MHz, ticks = bus/4. The game converts with
`*(u32*)0x800000F8/4` (§2). aurora's `OSGetTime`/`OSGetTick` already use 243 MHz/4 when built with
`REVOLUTION` (aurora `include/dolphin/os.h:100-108`; our `cmake/aurora.cmake` sets `AURORA_RVL=ON`),
so `OSGetTime` can come from aurora. `OSSleepTicks(t)` sleeps the host thread for `t` ticks
(monotonic clock) and releases the token.

---

## 2. Memory

### 2.1 How the game gets memory

- `IzSys_Boot` (`auto/text_8039FE3C.c:311`) runs `DVDInit(); VIInit(); VIWaitForRetrace();`. It
  then takes the **entire** MEM1 arena and the **entire** MEM2 arena. For each, it calls
  `MEMCreateExpHeapEx(lo, hi-lo, 4)`, moves the arena low pointer to `hi`
  (`OSSetMEM1ArenaLo(hi)`/`OSSetMEM2ArenaLo(hi)`), and allocates everything still free
  (`MEMGetAllocatableSizeForExpHeapEx` → `MEMAllocFromAllocator`) into `gIzMem1Base/Size` and
  `gIzMem2Base/Size`. It carves the debug font out of MEM2: 0x120000 bytes if
  `OSGetFontEncode()==1`, 0x20000 otherwise.
- `GnkMemMapInit`/`GnkMemMapSetup` (`auto/text_8000F60C.c`) cut those blocks into 22 fixed regions
  (`GnkMemMapNames`: Stack, Free, Buffer, ..., GX_FIFO, Wii Heap, Kernel Reserved, User1–4).
  Regions 1, 10, 11 and 17–21 (Free 0x16BD000, Main Heap 0xE66500, Static SE 0xE00000, Kernel
  Reserved 0x100000, ...) go to MEM2. The rest go to MEM1. **Total MEM1 0xFA8F40 (15.66 MB), MEM2
  0x3423900 (52.14 MB).** `firstread.bin` is loaded into region 1 (`GnkFirstRead_Phase2Pre`,
  `auto/text_80010514.cpp`). The video buffers, GX FIFO and XFBs are carved out in `IzVideo_Init`
  (`text_8039FE3C.c:367`).
- The game makes no other SDK allocations. `MEM*` is used only for the setup above (and by nw4r and
  HBM).

### 2.2 Absolute addresses

| Address | Uses | Meaning |
|---|---|---|
| `*(u32*)0x800000F8` | 58 (27 files), all in `OSSleepTicks` conversions | `__OSBusClock` (243,000,000) |
| `0x80760720`–`0x817E3840`, `0x90000800`–`0x93E00800` | `auto/text_8004C920.cpp:211` (`AbkAction…`): `if ((a < 0x80760720 \|\| a > 0x817E3840) && (a < 0x90000800 \|\| a > 0x93E00800)) sum += float…` | **decides whether a field holds a pointer or a float, by address range.** **Inference:** these are the retail MEM1 and MEM2 arena bounds |
| `0x8000C000` | `GnuParts_Init` (`auto/text_800B6370.cpp`, `fF0 = 0x8000C000`) | **Inference:** a flag word, not a dereferenced address |
| `0x80202020`, `0xCC000000` | `HyDebugViewer_SetBgColor`, `HyDebugViewer_ctor` | colours |
| `0x90000000` | `GnkMemMapPrint` (printing only); `arg0->f4 \|= 0x90000000` (`text_803B1DF0.cpp`, flags) | — |
| `0xCC008000` | 220 stores in 10 files | GX write-gather pipe (§4) |
| `0xCD000000` | `volatile u32 __IPCRegs[8] : 0xCD000000;` declared in 7 Izumi files, **never used** | drop the declaration |

There are no uses of the uncached mirrors (`0xC0000000`/`0xD0000000`) and no
`OSCachedToPhysical`/`OSPhysicalToCached` calls in game code. The game calls `DCFlushRange`,
`DCStoreRange` and `DCInvalidateRange` only for GPU and DMA coherency (for example `IzMesh_Submit`
flushes vertex arrays, `text_80388D7C.c`). They are no-ops on PC; aurora's are empty
(`lib/dolphin/os/OSCache.cpp:19-23`).

### 2.3 Recommended scheme

1. **Reserve fixed host ranges at startup**, before SDL, Dawn or the GPU drivers map anything:
   MEM1 at `0x80000000` with size `0x01800000`, and MEM2 at `0x90000000` with size `0x04000000`.
   On Linux use `mmap(addr, len, RW, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE)`. A 32-bit
   process on an x86-64 kernel has nearly 4 GB, and both ranges are normally free. On Windows use
   `VirtualAlloc(addr, len, MEM_RESERVE|MEM_COMMIT, PAGE_READWRITE)`. The exe **must be linked
   large-address-aware** (`-Wl,--large-address-aware` / `/LARGEADDRESSAWARE`), or nothing above
   2 GB exists.
2. Write the OS globals the game reads: `*(u32*)0x800000F8 = 243000000`, `*(u32*)0x800000FC = 729000000`
   (core clock), and `0x80000028` = physical memory size (24 MB). Set aurora's `OSBaseAddress` to
   `0x80000000` so that aurora's `__OSBusClock` macro (`include/dolphin/os.h:96`) agrees.
3. Set the arenas to the retail bounds the game assumes: MEM1 `[0x80760720, 0x817E3840)` (16.51 MB)
   and MEM2 `[0x90000800, 0x93E00800)` (62.0 MB). Both exceed the GnkMemMap totals (15.66 and
   52.14 MB). `OSGetMEM{1,2}Arena{Lo,Hi}` and `OSSetMEM{1,2}ArenaLo` read and write these.
4. Pass `mem1Size = mem2Size = 0` in `AuroraConfig` and do **not** call aurora's `OSInit`. On
   Windows aurora's `GuardGCMemory` (`lib/dolphin/os/OSMemory.cpp:70-90`, `GUARD_MEMORY 1`)
   reserves 0x80000000–0x817FFFFF and 0x90000000–0x93FFFFFF as `PAGE_NOACCESS`. Because it runs
   only from aurora's `OSInit`, our mappings stay valid, and if it did run after us its
   `VirtualAlloc` would just fail and log.
5. **Fallback** if the fixed mapping fails: map anywhere, log a warning, and patch
   `text_8004C920.cpp:211` under `TARGET_PC` to test against the real arena bounds. The
   `0x800000F8` reads must then go through a macro (`pc_xform.py` can rewrite
   `*(u32*)0x800000F8` → `SWV_BUS_CLOCK`). Recommendation: do the macro rewrite anyway, because
   it removes a hard dependency, and keep the fixed mapping for the range checks.

Statics (`.data`/`.bss`, including some large buffers such as `lbl_805106A0[307200]`, the BLC work
area, `text_8037F9D0.c`) live in the host image. Only the arena-allocated heaps need the fixed
addresses.

---

## 3. File I/O

### 3.1 Call path

- Game → `IzFile` (`IzFile_ctor`/`IzFile_Read`) → factory (`auto/text_8037A0D0.cpp`): mode 0
  creates `IzfsFile` (0xC4 bytes, DVD); modes 1 and 2 create `IzAdxFile` (0x9C bytes, CRI ADXF/AFS,
  workstream C).
- `IzfsFile` (`auto/text_803815AC.cpp`) is a polled state machine. `IzfsFile_Open` →
  `DVDOpen(path, &f84)`. `IzfsFile_GetSize` reads `fB8`, which is `DVDFileInfo.length` at +0x34.
  `IzfsFile_Read` → `DVDReadAsyncPrio(&f84, buf, (size+0x1F)&~0x1F, 0, IzfsFile_ReadCallback, 2)`.
  Only one read is in flight at a time, through the global flag `lbl_80570AA0` (0 idle, 1
  pending, 2 done). It reads **whole files, length rounded up to 32**.
- Debug host loader `GnkDebugHstFileLoad` (`auto/text_8000E97C.c`): `DVDOpen`, then
  `DVDReadPrio(file, buf, (file[13]+31)&~31, 0, 2)` on a stack `u32 file[16]`.
- Paths: the game uses both `"DISK1/SOUND/SE/sakurav.brsar"` and `"/DISK1/SOUND/BGM"`, upper-case
  `"FIRSTREAD.BIN"` (main's `GnkSystemParam`, `auto/text_8000B448.c`), while the disc file is
  `DISK1/firstread.bin`. The Izumi file system also adds device prefixes such as `"def+"`
  (`lbl_803B4040`, `text_80010514.cpp`). The DVD root is `files/`, which contains `DISK1/`,
  `opening.bnr` and `dmy16mb.bin`.
- `SysGetRootDir` (`auto/text_8000D224.cpp:884`) uses `argv[2]` when `GnkGetArgc() > 2`. **The PC
  main must pass a Wii-like argc/argv** (argc ≤ 1), not the host's.
- nw4r (`DvdSoundArchive` via `ut::DvdFileStream`) uses `DVDFastOpen`, `DVDConvertPathToEntrynum`,
  `DVDReadAsyncPrio`, `DVDCancel`. CRI uses `DVDOpen` and `DVDReadAsyncPrio`. Both are replaced
  (§5, C).

### 3.2 Alignment

The game rounds lengths up to 32 bytes and allocates 32-byte-aligned buffers (`IzAlloc32`). The PC
needs no alignment. It must, however, **accept reads that run up to 31 bytes past EOF**:
zero-fill the tail and report the requested length. On the Wii the drive reads the following
sectors.

### 3.3 Pointer fix-up in place (confirmed)

Loaded files are relocated in place with 32-bit pointer slots:

- `IzChunk_ApplyPof0` (`auto/text_8039AEA4.c:47`) walks a `POF0` offset table (1-, 2- or 4-byte
  variable-length deltas, `type = b & 0xC0`). For each slot `u32 *slot = &words[index]` it does
  `if (swap) *slot = bswap32(*slot); if (*slot) *slot += base;`. `IzChunk_Relocate` finds the POF0
  chunk at `arg0 + swap(f4) + swap(f8)`, checks `IzChunk_GetMagic(p) == 0x504F4630`, applies the
  table, and sets `fC |= 0x100` (the "relocated" flag). `IzChunk_RelocateTo` re-bases.
- `IzPof0Relocate` (`auto/text_803764B0.c:79`) and `IzPof0Apply` (called from
  `auto/text_800233DC.cpp`, ABRS/ABDA) use the same encoding. `AbsAsd_Relocate` and the other
  `Abs*_Relocate` functions (`auto/text_800C3114.cpp:1350+`) swap fields in place with
  `SwapWordAD508` and add `(u32)arg0`. `HyMorphMotionData_Relocate` is in `text_8038E1F4.c`.
- So pointer slots are **4-byte values added to a base address**, which is why the PLAN chose
  i686. On PC the `swap` step has to become a no-op (§8).

### 3.4 Recommendation

**Read from the extracted `files/` directory** (`platform/rvl/src/dvd.cpp`). Aurora's nod DVD is not
usable as is: `AURORA_ENABLE_DVD=OFF` in our build (Rust i686 not installed, per
`docs/aurora_build.md`), and its `DVDFileInfo` layout differs (sdk_surface.md, "Mismatches between
aurora and the game's ABI").

- At startup, index the tree under the data root. Map lower-cased normalized paths to host paths
  and assign entry numbers in FST order (sorted, directories first). Normalization: strip a leading
  `/`, turn `\` into `/`, collapse `//`, resolve relative to the current DVD directory (root). Use
  the same index for `DVDConvertPathToEntrynum` and `DVDFastOpen`.
- `DVDFileInfo` stays **0x3C** bytes: `startAddr` = entry number, `length` = file size. Keep the
  host `FILE*` in a side table keyed by the `DVDFileInfo*` (or by entry number plus offset, opening
  per read). Set `cb.state` (busy/idle) so that `DVDGetCommandBlockStatus` works.
- Asynchronous reads run on one DVD worker host thread (FIFO, `prio` ignored). The callback runs
  under `g_irq_lock` with `result = length`; then wake any thread waiting in the synchronous form.
  `DVDCancel`/`DVDCancelAll` drop queued requests (callback with -3). `DVDGetDriveStatus` returns 0.
- Expose `swv_dvd_resolve(const char* path, char* host, size_t n)` for workstream C (AFS/SFD/ADX)
  and audio (brsar), so that all readers share one case-insensitive resolver.
- Log every `DVDOpen` path during bring-up; Izumi device prefixes may need stripping.
- Reading a disc image (ISO/RVZ through nod) can be added later behind the same API (workstream H).

---

## 4. Graphics specifics (workstream F)

### 4.1 How vertices are emitted

1. **Raw write-gather stores: 220 stores on 214 lines in 10 files.** These are the SDK inlines
   `GXPosition*`/`GXColor*`/`GXTexCoord*` expanded by m2c. There is no header macro: each store is
   written as `*(volatile T *)0xCC008000 = v;`. By type: `f32` 61, `s16` 85, `u8` 68, `u16` 5,
   `u32` 1. Files: `text_80019544.c` (36, `WdcError_Draw`), `text_800E1BD0.c` (36, loading
   screen), `text_8039F0B8.c` (36, debug font), `text_803866D0.c` (32), `text_803926FC.c` (26),
   `homebutton.cpp` (16), `text_80388D7C.c` (13: `IzMesh_Emit*Index16`, `fn_8038BBFC`),
   `text_800E0908.cpp` (9), `text_80399D0C.c` (5), `text_803AA360.c` (5, the display-list builder).
2. **Indexed vertex arrays:** `IzMesh_Submit` (`text_80388D7C.c`) uses
   `GXSetArray(POS/NRM/CLR0/TEX0/TEX1, ptr, stride 16/16/4/8/8)` with `GX_INDEX16` descriptors,
   then `GXBegin` and per-vertex u16 indices through `IzMesh_Emit*Index16` function pointers.
   These are all 5 `GXSetArray` calls in the game. The arrays are CPU-built in a ring scratch
   buffer (`IzScratch_AllocRing`) and flushed with `DCFlushRange`.
3. **Display lists built at run time:** `IzDList_BuildIndexed` (`text_803AA360.c`) does
   `GXBeginDisplayList(scratch, 0x100000)`, sets the vertex format, `GXBegin(GX_TRIANGLES, …)`,
   writes u16 indices through the pipe, calls `GXEndDisplayList()`, and **memcpys** the result into
   `IzAlloc32(size)`. `IzMesh_Submit` then uses `GXCallDisplayList(unk30, unk2c)` when
   `lbl_8056FB14` is set. These are the only `GXCallDisplayList` and `GX*DisplayList` sites. No
   display list comes from disc data.
4. The game has **17 `GXBegin` sites and no `GXEnd`**, which is an inline no-op on the Wii.

### 4.2 What F must build

| Item | Problem | Fix |
|---|---|---|
| WG pipe stores | no address to trap | `tools/pc_xform.py` rule: `*(volatile T*)0xCC008000 = e;` becomes `SWV_WGP_<T>(e);`. `u8/s8` → `GXCmd1u8`, `u16/s16` → `GXCmd1u16`, `u32` → `GXCmd1u32`, `f32` → `GXParam1f32` (aurora `lib/dolphin/gx/GXVert.cpp:242-253`; these write big-endian into aurora's FIFO, `lib/gx/fifo.hpp`) |
| `GXEnd` | aurora's next `GXBegin` fails `CHECK(!sInBegin)` (`GXVert.cpp:15`), and draws are not finalized | **Automatic GXEnd:** our `GXBegin` wrapper computes the vertex size from the current VCD/VAT (`GXGetVtxDesc`/`GXGetVtxAttrFmt` are implemented in aurora `GXGet.cpp`: INDEX8=1, INDEX16=2, DIRECT = comp size × count, matrix-index attributes 1), sets `remaining = nVerts * vsize`, and the `SWV_WGP_*` macros and `GXPosition*`-family calls decrement it and call aurora's `GXEnd()` at 0. Assert if any other GX call arrives with `remaining > 0`. This also covers the display-list builder and `IzMesh_Submit`'s function-pointer emitters. The alternative, adding `GXEnd()` by hand at all 17 sites, misses the emitter-loop cases. |
| `GXSetArray` | game uses the Wii form `(attr, data, stride)` | `GXSetArray(attr, data, stride)` shim → aurora `GXSetArray(attr, data, size, stride, /*le*/true)`. For the size: change the 5 `IzMesh_Submit` calls under `TARGET_PC` to pass `count*stride` (the function knows `arg0->count`) |
| `GXTexObj`/`GXTlutObj` | aurora's are 64/40 bytes under `TARGET_PC`, the game's are 32/12 | Game-facing `GXInitTexObj*`, `GXInitTlutObj`, `GXLoadTexObj`, `GXLoadTlut` and `GXGetTexObj*` use a **32-byte Wii-compatible record**: Wii `mode0/mode1/image0/image3` bit layout; on i686 the raw pointer can go in `image3`'s slot, plus fmt, tlut name and flags. `GXLoadTexObj(obj, map)` decodes it into a stack aurora `GXTexObj` and calls aurora's `GXInitTexObj`+`GXInitTexObjLOD`+`GXLoadTexObj`. aurora hashes texture contents (`lib/gx/texture.cpp:277`), so rebuilding each call is correct. Cache it if profiling says so |
| Texture data byte order | the game converts HTEX (PS2 GS-swizzled) textures **on the CPU at load**, into GX tiled formats in memory (`IzTexInfo_InitFromHtsf` → `IzTexInfo_InitFromHtsfImage`/`IzTexInfo_InitFromPvrt`, `IzTexConv_ConvertImage`/`IzTexConv_ConvertClut`, `auto/text_80398158.c`). Formats: RGBA8 (6), RGB5A3 (4), C8 (9), C4 (8) (`IzTexInfo_InitFromPs2`). Texels and TLUT entries are stored with **native u16/u32 stores** (`IzTexConv_PutRGB5A3`: `arg0[arg1] = out`; RGBA8 AR/GB planes `plane1/plane2[16]`). On PC these come out little-endian, and aurora decodes GX textures as big-endian | Under `TARGET_PC`, store byte-swapped in `IzTexConv_PutRGB5A3`, `IzTexConv_PutRGBA8`, the RGBA8 plane writes in `IzTexConv_ConvertImage` and the CLUT writer `IzTexConv_ConvertClut` (all in `text_80398158.c`); also check the PVRT path in `text_803A1100.c`. 8-bit and 4-bit index data is byte-addressed and fine |
| TPL | 32 `.tpl` on disc plus 7 embedded `Loading_0x_tpl` arrays (`text_800E1BD0.c`), all **big-endian** (magic `0020AF30`) | `TPLBind` byte-swaps the TPL descriptor tables (header, image and palette headers) **in place** and turns offsets into pointers; leave texel data big-endian for aurora. `TPLGet` returns the descriptor. `TPLGetGXTexObjFromPalette` is HBM-only. The embedded arrays are non-const `u8` (writable), so in-place binding works |
| Vertex colour arrays | aurora's `fetch_rgba8` reads **bytes** regardless of `le` (`lib/gx/shader.cpp:1948`). If the game builds colours with u32 stores (`0xRRGGBBAA`), they come out byte-reversed on PC | **Verify** with the first model render. If wrong, swap in the builder of `colors` (`text_80388D7C.c`, near lines 1228-1253 and 644) under `TARGET_PC` |
| GX colour arguments | game prototypes pass **pointers** where the API takes GXColor by value: `GXSetTevColor(s32, void*)`, `GXSetTevKColor(s32, s32*)` (`IzFrame_Begin`), `GXSetCopyClear(void*, u32)`, `GXInitLightColor(void*, void*)` (CW passes aggregates by reference, so these matched on the Wii) | fix the prototypes and calls (§8.4); otherwise the pointer bits become the colour |
| `GXGetDither` | not in aurora | track the last `GXSetDither` value |
| `GXEurgb60Hz480IntDf` | missing in aurora | copy the RVL definition |
| EFB copies | `GXCopyTex` (9), `GXSetTexCopySrc/Dst` (9 each), `GXCopyDisp` (4) | aurora handles copies on the GPU, keyed by the dest pointer. Formats used: `GX_TF_RGBA8` (6, `text_803866D0.c:104`), `GX_CTF_A8` (0x27, `text_80399D0C.c:265`), plus runtime `p->f14`/`gIzVideo[2]`. `GX_CTF_A8` is supported (`lib/gfx/tex_copy_conv.cpp:356`). Uses: render-to-texture (`HySystem_EndRenderTexture`, `text_80372610.c`), screen effects (`IzScreenFx`, `text_803866D0.c`), and an every-frame full-EFB copy with clear (`IzGxCopyEfbToTexture`, `text_80386300.c:157-180`, called from `IzFrame_End` right after `GXCopyDisp(…, 0)`; that copy is also what clears the EFB). **Inference:** no CPU readback; no code was found reading copy destinations on the CPU. Verify `HyTexCapture_UpdateAll` (`text_80372610.c`, `HySystem_EndFrame`). *(Later: wrong for `HyTexCapture`, which copies the destination for the Cameratron photos; solved with `swv_gfx_copy_readback`.)* |
| Copy filter, gamma, Y scale | aurora stubs (`GXFrameBuffer.cpp:203-230`) | fine |
| Display-list size | aurora's DL encoding may be larger than the hardware's. The builder gives it 0x100000 bytes of scratch, then `IzAlloc32(rv)` + memcpy | fine as long as `GXEndDisplayList` returns aurora's size; assert `rv <= 0x100000` |
| Direct GPU register writes | none besides the WG pipe. The game calls neither `GXSetMisc`, `GXPeek*`/`GXPoke*` nor `GXSetDrawSync`. `GXInit(fifo, size)` gets a game buffer (`IzVideo_Init`), which aurora ignores |
| Paired singles | `OSInitFastCast` (inline `mtspr` GQR asm, `text_80372610.c`) and nw4r math `psq_*` blocks | A already has C versions under `TARGET_PC`; `OSInitFastCast` becomes empty |

Formats and features used that aurora supports: TEV with konst colours and swap tables, alpha
compare, fog (`GXSetFog` ×5), z-modes, `GXSetZCompLoc`, `GXSetPixelFmt`, lights (`GXInitLight*`,
`GXLoadLightObjImm`; aurora's `GXLightObj` is 64 bytes like the Wii's, `GXStruct.h:81`), texture
matrices, `GXSetTexCoordGen2`, indexed and direct vertices, display lists. Indirect texturing is
used only by HBM. `GXSetZTexture` is aurora-stub but used only by nw4r and HBM.

---

## 5. Audio

### 5.1 What the game uses

- Sound effects go through **nw4r::snd** with `DISK1/SOUND/SE/sakurav.brsar` (597 MB, big-endian
  `RSAR FEFF v1.4`). The game's API boundary is `GnkMsManager` (`auto/gnk_ms_manager.cpp`), plus
  `DetachSound` in 10 files, `BasicSound::Pause/IsPause` (`text_801A0478.cpp`) and the AxManager
  master volume (`homebutton.cpp`, `text_800E15CC.cpp`). The full list is in sdk_surface.md
  ("nw4r usage by the game").
- **Content survey of the brsar**: a parser of the INFO block, run on the disc file, found
  13,470 sounds, **all of type WAVE (3)**: no SEQ, no STRM. It found 0 banks, 1 player, 352 files
  and 355 groups. A magic scan of the first 128 MB of the FILE block found 152 RWSD, 153 RWAR and
  1,494 RWAV, **all DSP-ADPCM (format 2)**, 1,054 mono and 440 stereo, and no RBNK or RSTM. So the
  sequence engine (MmlParser, SeqPlayer, SeqTrack, Bank, Lfo...) and the stream player are dead
  weight for this game.
- Init (`gnk_ms_manager.cpp:1170`): `AIInit(0); AXInit(); MIXInit(); AXRegisterCallback(GnkMsUpdateMixSettings);`
  then `InitSoundSystem(3,4)`. If the AxManager output mode is 2 (nw4r `OUTPUT_MODE_DPL2`), it
  switches to 0 (stereo). `GnkMsManager_SetOutputMode` toggles between 3 (mono) and 0.
  Setup: `DvdSoundArchive::Open("DISK1/SOUND/SE/sakurav.brsar")`, `LoadHeader`,
  `SoundArchivePlayer::Setup` with the sizes from `GetRequiredMemSize`/`GetRequiredStrmBufferSize`,
  and `SoundHeap::Create` over MemMap region 11 ("Static SE", 14 MB). Groups are loaded with
  `LoadGroup` (in the idle-function thread, §1.1) and the heap is managed with `SaveState`/`LoadState`.
- BGM and voices are **ADX through CRI** (`/DISK1/SOUND/BGM`, `VOICE/*.afs`, `DISK1/SOUND/ADXARMS`),
  and movies are Sofdec (`.sfd`). Both belong to workstream C. CRI drives AX voices directly
  (`AXAcquireVoice`, `AXSetVoice*`, `MIX*`). The game itself touches AX only as described below.
- Direct AX/AI/MIX use by the game: init and quit (`GnkPrepareReset`, `text_800117D0.c`:
  `AIRegisterDMACallback(0); AXQuit();`), `MIXUpdateSettings` in its AX callback, and saving and
  restoring the aux return volumes around HBM (`homebutton.cpp:455-503`).
- `SCGetSoundMode` is called only by nw4r (`SoundSystem`, `text_802A7840.c`) and HBM.

### 5.2 Options and effort

**Option A: compile nw4r::snd from the decomp, plus a software AX.** Size **L–XL** (4–6
person-weeks).
- 35 named TUs in `src/nw4r/snd` plus 12 m2c-C TUs in `src/auto` (AxManager, SoundArchiveFileReader,
  SoundHeap, SoundPlayer, SoundSystem, WaveFileReader, SeqPlayer...). The file readers access
  big-endian RSAR/RWSD/RWAR/RWAV structures directly; in the m2c-C TUs that means raw-offset
  fields (`text_802A2530.c`, `text_802AFB70.c`). Each access needs a BE read, through BE wrapper
  types in the C++ headers and hand edits in the C TUs. 37 references go to
  `Util::GetDataRefAddressImpl` alone.
- A software AX: AXPB voice state, DSP-ADPCM with loop/predictor context, sample-rate conversion,
  volume envelopes, LPF/biquad, 3 aux buses, an AX frame callback every 3 ms (the RVL frame;
  **inference** from SDK behaviour), AI DMA callback, `AXRmt*`/`WPAD` speaker stubs, and
  physical-address voice pointers (`OSCachedToPhysical`; easy with §2's fixed mapping).
- It needs nw4r's priority-3 and priority-4 threads free-running (§1.3) and alarms.
- Benefit: bit-for-bit nw4r behaviour (priorities, envelopes, player heaps).

**Option B (recommended): replace nw4r::snd with a thin wave-sound player.** Size **M–L** (2–3
person-weeks).
- Implement the ~40 nw4r::snd symbols the game calls, with the **same mangled names and object
  sizes**: `DvdSoundArchive` (embedded at `GnkMsManager+0x154`), `SoundArchivePlayer` (+0x2E0),
  `SoundHeap` (+0x3CC), and `SoundHandle` (one pointer). Keep real state behind a pointer if it does
  not fit. Before fixing layouts, audit inline nw4r accesses in game code (`SoundHandle` and
  `BasicSound` fields read directly: `gnk_ms_manager.cpp`, `text_801A0478.cpp`, `text_800D7E74.cpp`).
- Parse the RSAR big-endian with a reader helper: SYMB (names, if needed), INFO sound, wave-sound,
  group and file tables, and the FILE block offsets. `LoadGroup` reads the group's RWSD/RWAR file
  images from the brsar into the `SoundHeap` memory (MemMap region 11) or into host memory;
  `SaveState`/`LoadState` become a stack of loaded groups.
- RWSD gives per-sound wave index, pitch, pan, volume and ADSR; RWAR/RWAV gives DSP-ADPCM data
  (coefficients, loop start/end, predictor/scale). The decoder is about 100 lines; the format is
  public.
- Mixer: our own host audio thread feeding an SDL3 audio stream (aurora already links SDL3), at
  32 kHz or 48 kHz with linear or polyphase SRC. Implement player priority and voice limits
  roughly, plus `SetVolume`/`Pause`/`Stop(fadeFrames)` fades. **Share this mixer with workstream C
  (ADX/SFD audio)**, which needs an output too.
- AX/AI/MIX become stubs (`AXRegisterCallback`: call the callback from the mixer every 5 ms; the
  aux return volume getters and setters store values).
- Risk: game-side assumptions about nw4r internals (inline accesses). That is the audit above.

---

## 6. Input

- `IzKPad` (`auto/text_8037F9D0.c`): `WPADRegisterAllocator(IzKPadAlloc, IzKPadFree)`,
  `WPADRegisterBLCWorkarea(lbl_805106A0)` (balance board, ignore), `KPADInit`,
  `KPADSetControlDpdCallback(0, IzKPadDpdCallback)`, `KPADSetPosParam(0, 0.1, 1.0)`, then
  `KPADDisableDPD` on every channel. Each frame it calls
  `KPADReadEx(chan, &f490[chan][0], 16, &err[chan])` with **0xB0-byte samples**
  (`include/revolution/kpad.h:80`; `S8037FB84`, `text_8037F9D0.c:26`), and
  `KPADEnable/DisableStickCrossClamp` plus `KPADSetFSStickClamp(0,-128)` by mode. It acts on
  `wpad_err` (+0x5D). On error 0 it calls `WPADDisconnect` for channels ≥ 1.
- Devices: `dev_type` 0 (Wii Remote alone; buttons 0x800/0x400/0x200/0x100/0x10/0x1000/0x8000
  mapped to game bits), 1 (**Nunchuk**: also Z 0x2000, C 0x4000) and 2 (**Classic Controller**:
  `fB0` = `ex_status.cl.hold`). See `text_8037F9D0.c`, around line 760+: `switch` on the device type.
- **Pointer (DPD/IR):** off by default. `IzKPadSetDPD` (`text_8037F9D0.c`, called from
  `text_8037EDD0.cpp:427`) enables it per context; `IzKPadAveragePointer` reads `pos`. Motion
  (`acc`) is copied into the game's pad record, but no gesture use was found (**inference**).
  Rumble: `WPADControlMotor` (`text_800117D0.c`, `text_800BC65C.cpp`), `WPADIsMotorEnabled`.
  `WPADProbe` is used for connection checks (`text_800E15CC.cpp`, `text_800DCE94.cpp`).
  `PAD` (GameCube) is never called.
- aurora coverage: WPAD/KPAD emulate core, Nunchuk (FS) and Classic (aurora
  `lib/revolution/wpad/provider.cpp`, `classicButtons`, `WPAD_DEV_FREESTYLE`), a mouse-driven IR
  pointer (`map_pointer`, `PointerChanged`) and accelerometer data (`raw.core.accX`, `kpad.cpp:112`).
  **Gaps:** `KPADReadEx` and `KPADSetControlDpdCallback` are missing, `KPADEnable/DisableStickCrossClamp`
  are missing, and aurora's `KPADStatus` is 0x84 bytes, not 0xB0.
- **E implements** `KPADReadEx`/`KPADRead`: call aurora `KPADRead` into a temporary 0x84-byte
  array, then copy the fields into the 0xB0-byte layout (same offsets up to 0x84; zero the rest),
  set `*err`, and return the count. `KPADSetControlDpdCallback` stores the callback and calls it
  with `(chan, 0)` on enable or disable. The stick clamp functions set flags.

---

## 7. Saves (NAND) and SC

- **NAND** (`GnuNand_*`, `auto/text_800B1700.c`): `NANDInit`, then `NANDGetHomeDir(gGnuNandPath)`
  (the title data directory). Files: **`banner.bin`** (`lbl_803B91E0.s1F`) and **`savefile.dat`**
  (main's `lbl_803DDBD8`). The save table `lbl_803DDBE8` (`auto/text_8000B5C4.c`) lists
  `savefile.dat` with size 0x72A0 (29,344 bytes), and 0x53100 next to an id 2 entry
  (**inference**: an aggregate size). Saving is atomic: `NANDCreateAsync("/tmp/<name>", perm 0x30)`,
  `NANDOpenAsync(…,2)`, `NANDWriteAsync`, `NANDCloseAsync`, then
  `NANDMoveAsync("/tmp/<name>", homeDir)`. Loading uses `NANDGetStatusAsync`, `NANDOpenAsync(…,1)`
  and `NANDReadAsync`. `NANDDeleteAsync` and `NANDCheckAsync` (free-space check) are also used.
  Every operation is asynchronous with a callback that sets `gGnuNandDone`/`gGnuNandResult`; the
  flags are reset before each call, so synchronous completion is fine.
- Banner: `GnuNand_MakeBanner` → `NANDInitBanner(banner, flags, title, subtitle)`, a 0x6000-byte
  banner texture and N × 0x1200-byte icons (RGB5A3 192×64 and 48×48; `NANDBanner` 0xF0A0 bytes,
  `include/revolution/nand.h:73-80`, signature `WIBN`). The images come from TPLs
  (`SYSTEM/ICONDATA*.tpl`).
- **E implements** NAND over a host directory: `<userPath>/save/` for the home dir and
  `<userPath>/save/tmp/` for `/tmp`. Complete each operation synchronously and invoke the callback
  before returning, or on the DVD worker; both are safe (see above). `NANDFileInfo` and
  `NANDCommandBlock` keep the decomp header layout (`include/revolution/nand.h:9-64`) with the
  host FILE handle in a side table. `NANDCheckAsync` reports success. `NANDInitBanner` fills the
  header as on the Wii (BE `WIBN` signature, UTF-16BE comment) so that a banner written on PC
  matches the Wii format.
- **Save compatibility (for I):** `savefile.dat` is written natively. If the game's save struct is
  native-endian rather than LE like the disc data, Wii and PC saves differ in byte order
  (**inference**; check `SysSaveLoadManager` before promising import/export).
- **SC:** `SCGetLanguage` is called by the game 3 times: the wrist-strap warning picks a localized
  TPL (`WdcError`, `text_80019544.c:88`), and `text_800E0908.cpp:404` switches over Wii language
  ids 0–7 and 9. Return a config value, default **1 (English)**. `SCGetSoundMode` returns 1
  (stereo). `SCInit` and `SCCheckStatus` (nw4r only) return done. The game reads **no aspect
  ratio** (`SCGetAspectRatio` is never called) and no progressive or EURGB60 flags. Video mode comes
  from `VIGetTvFormat` (8 calls; 1 = PAL scales by 1.2, `text_800E0908.cpp:106`; return 0 = NTSC)
  and `VIGetScanMode` (`text_8039C770.c:76`; 2 = progressive selects the progressive render mode).

---

## 8. Endianness and ABI leftovers

### 8.1 Disc formats (survey)

Size check on the disc (u32 at +4 compared with the file size, as LE and as BE), plus header dumps:

| Ext | Count | Magic (bytes as stored) | Byte order |
|---|---|---|---|
| abr / bfX / bf1 / dia / abd | 1358 / 72 / 19 / 15 / 548 | `ABRS`, `ABDA`, `HSPR` | **LE** (size and header size LE; multi-chunk containers) |
| urs | 297 | `URES` | LE |
| msb / msX | 280 / 43 | `MSCR` | LE (msX body LZ-compressed, unpacked by `GnkDecrypt`; corrected in session 12) |
| htx | 123 | `HTEX` (sub-chunks `HTSF`, `GBIX`, `PVRT`) | LE header; texel data is PS2 GS-swizzled bytes |
| arm | 69 | `SASN` | LE |
| asd | 47 | `ABST` | LE |
| cnk / CNK | 40 / 1 | `GLIP` | LE |
| amf | 32 | `AMMP` | LE |
| gdr / gdn / gde | 28 / 28 / 3 | `GDEN` | LE |
| g3r / g3n | 27 / 27 | `GRO3` | LE |
| bin | 26 | `GHSL`, `GFRD` (`firstread.bin`) | LE |
| bs1 | 15 | `BS1 ` | LE |
| GRD / DAT | 12 / 1 | `MPLN` | LE |
| gtp | 2 | `GTPA` | LE |
| afs | 2 | `AFS\0` | LE (CRI) |
| adx | 49 | `80 00 …` | **BE** (ADX header; CRI, workstream C) |
| sfd | 146 | MPEG-PS `000001BA` | BE by nature (C) |
| **tpl** | 32 | `0020AF30` | **BE** (Wii) |
| **brsar** | 1 | `RSAR FEFF` | **BE** (Wii) |
| arc, csv | 11, 2 | U8 `55AA382D`, UTF-16BE BOM | **BE** (HBM only) |
| IRX / IMG / bflist / xls / bat / lnk / ico / txt | — | ELF, … | PS2 or dev leftovers, not read by the Wii build (**inference**; `GnkIopModuleTable` names IRX files but nothing loads them) |

So everything except TPL, brsar, HBM, ADX and SFD is little-endian, with ASCII FourCC magics.

### 8.2 Leftovers in game code (must fix before boot)

| Pattern | Count | Example | Fix |
|---|---|---|---|
| `__lwbrx/__lhbrx/__stwbrx/__sthbrx` | 987 lines, 218 files | `IzChunk_GetData` (`text_8039AEA4.c:149`) | done: `pc_compat.h` makes them native loads and stores |
| **32-bit byte swap written as shifts** | **749 idioms, 124 files** | `IzChunk_Relocate`, `IzChunk_ApplyPof0` (`text_8039AEA4.c`); `ABDA_SWAP32` (`text_8005C558.c:111`); `AbkGetABRSChunk` (`text_800233DC.cpp`); `IzPof0Relocate` (`text_803764B0.c`); `GnkDecryptChunk` (`text_8000D868.cpp`); `SwapU32p_8004747C` (`text_80030460.c`); `SwapWordAD508` (`text_800C3114.cpp`); top file `text_8016C240.cpp` (44 lines) | identity on PC. Add a `pc_xform.py` rule that recognizes the m2c forms (`(x>>24)\|((x>>8)&0xFF00)\|(x<<24)\|((x<<8)&0xFF0000)` and the `<<24&0xFF000000` ordering) and wraps them as `SWV_LE32(x)` (bswap on Wii, identity on PC). Rewrite the file-local swap helpers (`SwapU32*`, `SwapF32*`, `SwapWord*`, `ABDA_SWAP*`) by hand. Review the 16-bit forms (13 in 5 files) by hand |
| **FourCC compared after a native load** | **188 compares, 42 files** (none in reversed order) | `IzChunk_GetMagic` returns `*arg0` (`text_8039AEA4.c:143`), compared to `0x504F4630` 'POF0'; `arg0->f0 != 0x41425253` 'ABRS' (`text_800233DC.cpp`); `switch(*(u32*)arg0[1]) case 0x484D444C` 'HMDL' (`Izumi/text_8035F2E4.c`, `HyModel_SetupChunk`); multi-char `'HTSF'/'GBIX'/'PVRT'` (`text_80398158.c`, `IzTexInfo_InitFromHtsf`); `GnuChunk_Find(…, 0x47545041)` (`text_800E3D24.cpp`) | make magic **loads** big-endian on PC: patch the central helpers (`IzChunk_GetMagic`, `GnuChunk_Find`/`GnuChunk_GetChild` comparisons) and wrap the direct `->f0 ==` sites with `SWV_MAGIC(x)` (= `__builtin_bswap32` on PC). The constants stay. Most frequent: ABDA 13, GRO3/ABRS/HSPR/EOFC 7, NULL 6, GTPA/HMDL/POF0/HBSP/HTEX 5 |
| Native u16/u32 stores of GX texture data | `IzTexConv_*` (`text_80398158.c`) | see §4 | store big-endian |
| Bitfields | 98 declarations, about 15 files (`include/cls/SysCoop.h`: "b0 = 0x80000000"; `text_800C3114.cpp` `TaskFlags`; `text_803B0BC0.cpp`, `text_803B0DFC.cpp`, `text_803B1DF0.cpp`, …) | `SysCoop.h:5` | CW allocates bitfields MSB-first, GCC and Clang on x86 LSB-first. The game mixes bitfield and mask access (`f4 & 0x80000000`). Under `TARGET_PC`, **reverse the member order** of each such struct so the masks match on native u32s |
| Big-endian structured data emitted as `u8[]` | 135 non-zero `u8` arrays, about 27.5 KB (TPLs excluded) | `lbl_803B3560…lbl_803B3800` in `text_8000B448.c`: `{0,0,0,1, 2,128 (=640), 1,192 (=448), 63,128,0,0 (=1.0f), …}` sequence or screen parameters read as u32/f32 | convert to typed initializers, or byte-swap at startup, for arrays accessed as multi-byte. Pure byte tables (`GnkEncryptTable`, `AbkRandomTable`, strings) stay as they are. Write a script to list each array's access widths |
| Word ↔ byte aliasing | 1 (`((u8*)&color)[3]=…`, `homebutton.cpp:935`) | — | review |

### 8.3 Big-endian data the game parses itself

TPL (through `TPLBind`), the NAND banner (writes), and nothing else in game code. nw4r parses the
brsar (§5) and HBM parses U8/BRLYT/BRLAN (dropped).

### 8.4 ABI leftovers (not endianness, same urgency)

| Hazard | Evidence | Effect on i686 |
|---|---|---|
| Implicit register arguments | about 390 zero-argument calls to functions defined with parameters, in about 124 files (my regex count; it includes some `#else` branches A has already split), for example `SlgUnitGaran1001_ctor` → `SlgUnit_ctor();` (`text_800FBB48.c:81`), `GetInstance__…AxManagerFv(); PrepareReset__…();` (`GnkPrepareReset`, `text_800117D0.c`), `IzStdMemcpy();` (`IzStdMemcpyStore`, `text_80398158.c`). Also through casts: `((void*(*)(void*))IzFileBase_ctor)(arg0)` drops the path arguments (`IzfsFile_ctor`, `text_803815AC.cpp:76`) | callee reads garbage |
| u64 split into two s32 | `OSSleepTicks(s32,s32)` with calls `OSSleepTicks(0, x)`: 7 sites (`text_801F3EF4.cpp` 3, `text_801F11C8.cpp` 3, `text_80165764.c` 1) | cdecl puts the low word first, so the sleep becomes `x<<32` ticks: a hang |
| Aggregate passed by pointer | GX colour functions declared with pointer parameters (§4.2); about 20 call sites | wrong colours or a crash |
| `OSInitFont()` called without its buffer argument | `IzSys_Boot` (`text_8039FE3C.c`) | our stub must ignore its argument |
| PPC `va_list` | `*(s32*)__va_arg(ap,1)` (`text_8008EE00.cpp:118`) | rewrite to `va_arg` |

**Recommendation (for A, and as a G gate):** generate a header of true prototypes. Take them from
the definitions in the game TUs, plus the decomp's `include/revolution/*.h` for the SDK. Force-include
it in a "check" build. Then C++ TUs error on conflicting `extern "C"` declarations, and C TUs
built with `-Werror=deprecated-non-prototype -Werror=incompatible-function-pointer-types
-Werror=int-conversion` flag zero-argument and too-few-argument calls. This turns the runtime bugs
into a compile-error list.

---

## 9. Boot sequence and main loop

`main(argc, argv)` (`auto/text_8000B448.c:222`):

1. `GnkSetSystemParam(GnkSystemParam)`: title strings, `GnkSequenceTable`, the IOP module table
   (PS2 leftover), `"FIRSTREAD.BIN"`.
2. `IzSys_Boot()`: `DVDInit`, `VIInit`, `VIWaitForRetrace`, the MEM1/MEM2 heaps (§2),
   `OSInitFont`, `IzVideo_ConfigureRenderMode()` (`VIGetTvFormat`/`VIGetScanMode` →
   `GXNtsc480IntDf`/`GXPal528IntDf`/`GXEurgb60Hz480IntDf`).
3. `GnkMemMapInit(); GnkMemMapPrint(); SysReservedInit();`, then it fills `lbl_8043A1C8` with region
   addresses and sizes.
4. `GnkMainLoop(argc, argv)` (`auto/text_800117D0.c:108`). In a loop: `GnkInit(sp8)`, which leads
   (through `GnkMiyakoInit` → `HySystem_Init` → `IzGfx_Init`; the call chain is an **inference**) to
   `IzVideo_Init` (`GXInit`, `GXCopyDisp`, `VISetNextFrameBuffer`, `VIFlush`, **100 ×
   `VIWaitForRetrace`**, `text_8039FE3C.c:437`), then `GnkInitResetCallbacks`
   (`OSSetResetCallback`/`OSSetPowerCallback`), `GnkHbmCreate`, `WdcCreate` (wrist-strap
   warning), `SysNowLoadingCreate`, `GnkRootInit`. Per frame:
   ```
   if (!GnkHbmIsActive() && !WdcIsActive()) { GnkBeginFrame(); if (!GnkRootTask_Frame()) GnkRequestSequenceEnd(); }
   GnkHbmUpdate(); WdcUpdate(); SysNowLoadingExec();
   GnkEndFrame();                      // HyPerfMeter_Draw; GnkAdxUpdate; HySystem_EndFrame
   GnkCheckRestart(); GnkCheckShutdown(); GnkCheckReturnToMenu(); GnkCheckReturnToDataManager();
   ```
   `GnkBeginFrame` (`auto/text_8001595C.cpp:261`): `HySystem_BeginFrame`, `GnkPadUpdate` (KPAD),
   `GnkFileUpdate`. `GnkRootTask_Frame` runs the task phases and draws, and ends with
   `GnkBatchUpdate` (it resumes the batch thread).
5. **Frame pacing** is in `HySystem_EndFrame` (`text_80372610.c`) → `IzFrame_End(gHyDisplay.f4 - 1)`
   (`text_8039AA1C.c:134`):
   `GXCopyDisp(xfb[cur], 0); GXSetZMode; IzGxCopyEfbToTexture(); GXDrawDone(); [VISetBlack(0) once]; VISetNextFrameBuffer(xfb[cur]); IzVIWaitRetraceCount(last + interval); VIFlush(); VIWaitForRetrace(); IzVideo_CallRetraceCallback(); last = VIGetRetraceCount();`
   followed by `IzFrame_FlipXfb()`. The game therefore runs at 60/`interval` Hz from the VI retrace
   count; **inference:** `gHyDisplay.f4` is 1 or 2, giving 60 or 30 fps.

### PC hook-in (G and E)

- PC `main` (`platform/boot/main.cpp`; with aurora's `#define main aurora_main` the game's `main`
  would clash, so rename it: compile `text_8000B448.c` with `-Dmain=swv_game_main`):
  1. Parse PC options (data path, language, window).
  2. `swv_mem_init()` (§2), before anything that maps memory.
  3. `aurora_initialize(argc, argv, &cfg)` with `mem1Size = mem2Size = 0`, `vsync = false` (we pace),
     and `gxProcessingMode = GX_PROCESSING_THREAD`.
  4. `swv_os_init()` (scheduler; adopt the main thread as `OSThread` priority 16), `swv_dvd_init(root)`,
     `swv_nand_init(savedir)`, `swv_audio_init()`.
  5. `swv_game_main(0, NULL)`. Use a Wii-like argc: `SysGetRootDir` reads `argv[2]` when argc > 2.
  6. When it returns, or on `OSShutdownSystem`/`OSRestart`, call `aurora_shutdown()` and exit.
- **VI glue** (`platform/rvl/vi.cpp`):
  - `VISetNextFrameBuffer(fb)` and `VIFlush()` set `pending_present = true`.
  - The retrace counter is emulated: `count = floor((now - t0) / 16.6833 ms)` (59.94 Hz).
    `VIGetRetraceCount` returns it.
  - `VIWaitForRetrace()`: (a) if `pending_present`, call `aurora_end_frame()` then
    `aurora_begin_frame()` and clear the flag; (b) pump `aurora_update()` events (on `AURORA_EXIT`
    call the registered power callback, so `GnkCheckShutdown` exits cleanly; pause handling); (c)
    give up the run token and sleep until the counter passes its value at entry; (d) reacquire.
    Calls made before the first `VIFlush` (the 100-retrace warm-up) only wait.
  - If `aurora_begin_frame()` returns false (minimized), keep the game blocked inside
    `VIWaitForRetrace`, pumping events, until it returns true. **Verify** whether aurora accepts GX
    commands outside a begun frame; if it does not, the very first `aurora_begin_frame()` must run
    before `swv_game_main`.
  - `VISetBlack` keeps a flag (presenting black until it is cleared is optional). `VIGetTvFormat`
    returns 0. `VIGetScanMode` returns 2 (progressive).
- **Order constraint:** the game issues GX commands (in `IzVideo_Init`) before its first
  `VIWaitForRetrace` present, so call `aurora_begin_frame()` once right after `aurora_initialize`.

---

## 10. Task list

Sizes: **S** ≤ 2 days, **M** ≤ 1 week, **L** ≥ 2 weeks. P0 blocks the title screen.

### Cross-cutting (assign to A, or to G as a boot gate)

| P | Task | Size |
|---|---|---|
| P0 | `tools/pc_xform.py`: rules for the 32-bit swap idioms → `SWV_LE32()`, `*(volatile T*)0xCC008000 = e` → `SWV_WGP_T(e)`, `*(u32*)0x800000F8` → `SWV_BUS_CLOCK`. Hand-fix the file-local swap helpers and the 16-bit idioms (§8.2) | M |
| P0 | FourCC native-load compares → `SWV_MAGIC()` at the 188 sites, and patch `IzChunk_GetMagic`/`GnuChunk_*` (§8.2) | M |
| P0 | Prototype-check build and fixes: implicit arguments, the `OSSleepTicks(0,x)` sites, GX colour pointer arguments, `__va_arg` (§8.4) | L |
| P1 | Reverse bitfield order under `TARGET_PC` (98 declarations) | S |
| P1 | Typed re-emission of big-endian `u8[]` data (about 135 arrays; script plus review) | M |

### Workstream E: RVL platform layer (`platform/rvl/`)

| P | File | Functions | Size |
|---|---|---|---|
| P0 | `mem.cpp` | `swv_mem_init` (fixed mappings, low-memory globals, `OSBaseAddress`); `OSGetMEM{1,2}Arena{Lo,Hi}`, `OSSetMEM{1,2}ArenaLo` | S |
| P0 | `os_sched.cpp` | run-token scheduler; `OSCreateThread`, `OSResumeThread`, `OSSuspendThread`, `OSCancelThread`, `OSExitThread`, `OSJoinThread`, `OSIsThreadTerminated`, `OSGetCurrentThread`, `OSGet/SetThreadPriority`, `OSYieldThread`, `OSSleepTicks`, `OSInitThreadQueue`, `OSSleepThread`, `OSWakeupThread`, `OSSetIdleFunction`, `OSGetIdleThread`, `OSDisable/EnableScheduler`; `swv_sched_check` | L |
| P0 | `os_sync.cpp` | `OSInitMutex`, `OSLockMutex`, `OSUnlockMutex`, `OSTryLockMutex`; `OSInitMessageQueue`, `OSSendMessage`, `OSReceiveMessage`, `OSJamMessage`; `OSDisableInterrupts`/`OSRestoreInterrupts` (`g_irq_lock` with depth save and restore at scheduling points) | M |
| P1 | `os_alarm.cpp` | `OSCreateAlarm`, `OSSetAlarm`, `OSSetPeriodicAlarm`, `OSCancelAlarm`, `OSSet/GetAlarmUserData` (timer thread; handlers under `g_irq_lock`). Needed by nw4r (option A) and CRI if C keeps them | S |
| P0 | `os_misc.cpp` | `OSSetResetCallback`, `OSSetPowerCallback`, `OSRestart`, `OSShutdownSystem`, `OSReturnToMenu`, `OSReturnToDataManager`, `OSRegisterVersion`; `OSInitFont`/`OSGetFontEncode` (0)/`OSGetFontTexture` stubs; `OSInitFastCast` empty | S |
| P0 | `dvd.cpp` | path index (case-insensitive), `DVDInit`, `DVDOpen`, `DVDFastOpen`, `DVDConvertPathToEntrynum`, `DVDClose`, `DVDReadPrio`, `DVDReadAsyncPrio`, `DVDCancel(All)(Async)`, `DVDGetCommandBlockStatus`, `DVDGetDriveStatus`, `DVDGetTransferredSize`; worker thread; reads past EOF zero-fill; `swv_dvd_resolve` | M |
| P1 | `nand.cpp` | `NANDInit`, `NANDGetHomeDir`, `NAND{Open,Close,Read,Write,Create,Delete,Move,GetStatus,Check}Async`, `NANDInitBanner` | M |
| P1 | `sc.cpp` | `SCInit`, `SCCheckStatus`, `SCGetLanguage` (config), `SCGetSoundMode` | S |
| P0 | `vi.cpp` | `VIWaitForRetrace`, `VIGetRetraceCount`, `VISetNextFrameBuffer`, `VIFlush`, `VISetBlack`, `VIGetScanMode`, `VIGetTvFormat` (frame present and pacing, §9); wrap aurora `VIInit`/`VIConfigure` | M |
| P1 | `kpad.cpp` | `KPADReadEx`/`KPADRead` (0xB0 adapter), `KPADSetControlDpdCallback`, `KPADEnable/DisableStickCrossClamp`; `WPADRegisterBLCWorkarea` stub | S |
| P1 | `mem_heap.c` | `MEM*` exp and frame heap: compile `src/RVL_SDK/mem/*.c` from the decomp, or a minimal version (§2.1) | S |
| P1 | `mtx_alias.c` | `PSMTX*`/`PSVEC*`/`PSQUAT*` → `C_*` wrappers; implement `PSMTX44Scale`, `C_MTX44Inverse` | S |
| P1 | `runtime.c` (or `platform/compat`) | `__cvt_fp2unsigned`, `__cvt_ull_flt`, `__cvt_sll_flt`, `__shl2i`, `__mod2i`, `__construct_array`, `__destroy_arr`, `__construct_new_array`, `__destroy_new_array` (CW 16-byte header), `__ptmf_test`, `__register_global_object` | S |
| P1 | `audio_mixer.cpp` | host mixer thread on an SDL3 audio stream, shared with C; `AXInit`/`AXQuit`/`AXRegisterCallback` (5 ms tick), AX aux-volume store, `AIInit`/`AIRegisterDMACallback`/`MIX*` stubs | M |
| P1 | `snd_wave/` (option B) | RSAR BE reader, group loader, RWSD/RWAR/DSP-ADPCM, the ~40 `nw4r::snd` symbols with matching mangled names and object sizes; audit inline accesses first | L |
| P2 | `hbm_stub.c` | `HBMCreate`, `HBMInit`, `HBMCalc`, `HBMDraw`, `HBMGetSelectBtnNum` (-1), `HBMIsReassignedControllers`, `HBMSetAdjustFlag`, `HBM{Create,Delete,Update}Sound`, `HBMDelete`, `HBMStartBlackOut` | S |

### Workstream F: GX specifics (`platform/gx/`)

| P | File | Work | Size |
|---|---|---|---|
| P0 | `gx_wgpipe.h/.cpp` | `SWV_WGP_U8/S8/U16/S16/U32/F32` → aurora `GXCmd1u8/u16/u32`, `GXParam1f32`; byte-counting auto-`GXEnd` (wrap `GXBegin`; vertex size from `GXGetVtxDesc`/`GXGetVtxAttrFmt`) | M |
| P0 | `gx_texobj.cpp` | 32-byte `GXTexObj` and 12-byte `GXTlutObj` records; `GXInitTexObj`, `GXInitTexObjCI`, `GXInitTexObjLOD`, `GXInitTexObjFilter`, `GXInitTexObjWrapMode`, `GXInitTexObjTlut`, `GXInitTexObjUserData`, `GXGetTexObj*`, `GXLoadTexObj`, `GXInitTlutObj`, `GXLoadTlut` → aurora | M |
| P0 | `gx_shims.cpp` | 3-argument `GXSetArray` (+ the 5 size-passing edits in `IzMesh_Submit`); `GXGetDither`; `GXEurgb60Hz480IntDf`; game-prototype fixes for the GX colour functions | S |
| P0 | game edits (`text_80398158.c`, `text_803A1100.c`) | big-endian stores of converted texels and CLUTs under `TARGET_PC` | S |
| P0 | `tpl.cpp` | `TPLBind` (in-place BE→native descriptor swap plus pointer fix-up), `TPLGet`, `TPLGetGXTexObjFromPalette` | S |
| P1 | validation | vertex colour byte order (`IzMesh` colour arrays); display-list size assert; EFB copy paths (`HySystem_EndRenderTexture`, `IzScreenFx`, `HyTexCapture`); A8 copy; first model, font and movie frames, compared against Dolphin screenshots | M |

### Workstream G: boot (`platform/boot/`)

| P | Work | Size |
|---|---|---|
| P0 | `main.cpp`: init order in §9 (mem → aurora → os → dvd/nand/audio → `swv_game_main(0,NULL)`); rename the game's `main`; config (data root, language, save dir) | S |
| P0 | Boot through `IzSys_Boot` → `GnkMemMapInit` → `IzVideo_Init` (100 retraces) → WDC strap screen (TPL plus FIFO quads) → `GnkFirstRead` (firstread.bin GFRD relocation) → title. Fix crashes iteratively; log every `DVDOpen`, chunk magic and `POF0` application | L |
| P0 | Gate: run the prototype-check build (§8.4) and the endianness transforms before chasing crashes | — |
| P1 | Threads bring-up: HyLoader, GnkBatch and idle loader under the scheduler; watch for missed wakeups and starvation with a per-thread state dump on a hotkey | M |
| P2 | Frame pacing and a 30 fps check (`gHyDisplay.f4`); minimize and focus behaviour; clean exit through the power callback | S |

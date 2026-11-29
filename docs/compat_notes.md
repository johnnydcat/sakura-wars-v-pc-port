# Workstream A: compat notes (game code on i686 Clang)

Status (2026-11-25): all 643 game TUs (`src/auto` 632, `src/auto_data` 3, `src/Izumi` 8) compile into
`libswv_game.a` with **0 errors** (clang 23, `-m32`, Debug and Release). The decomp's matching build
(`ninja` in the decomp) still prints `build/SAKENS/main.dol: OK` with every edit applied (checked after each
pass). Unresolved symbols: `docs/unresolved_symbols.txt` (540).
A2 (C++ ABI, 2026-11-25): the game's C++ classes use mwcc's object model on the PC (no clang `virtual`; section 9);
pointers to member functions are mwcc's 12-byte PTMF; the ldscript.tpl aliases resolve; unresolved symbols: 459,
all platform/library/CW-runtime (the "other" groups are empty).

Later state (2026-11-27): this is the workstream's report from before the first link; counts and "open" items
are of that date. Since then the decomp edits were committed on `pc-port`, the game links with no undefined
symbol against `platform/{rvl,gfx,snd,cri}` (`docs/unresolved_symbols.txt` is a snapshot from before those
existed), and many more `TARGET_PC` fixes were made during bring-up (`docs/bringup.md`). `include/common.h` in
the decomp gained further helper macros of the same "identical tokens for mwcc" kind: `SWV_U16PAIR`,
`SWV_DATA_CONST`, `SWV_U64_LO` / `SWV_U64_HI` / `SWV_U64_HALVES`, `SWV_W64LO` / `SWV_W64HI`. The normal
build directory is now `build-g` (with aurora); `build` in the commands below stands for whichever build
directory is used. Scan tools written later (`indirect_call_scan.py`, `narrow_return_scan.py`,
`localsize_scan.py`, `bitfield_scan.py`, `fcscan.py`, `be_tables.py`, ...) are described in `tools/`'s README and
in `bringup.md`.

Build: `cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake -DSWV_WITH_AURORA=OFF`
then `ninja -C build swv_game`. The decomp's `ninja` must have run once (dtk extracts
`build/SAKENS/include/assets/*.inc`, which some TUs `#include`).

## 1. Build setup (`cmake/game.cmake`)

| Setting | Why |
|---|---|
| sources: glob of the three game dirs (CONFIGURE_DEPENDS) | 643 objects = the `game` lib of `configure.py` |
| include order: `platform/compat/include`, `DECOMP/include`, `DECOMP/build/SAKENS/include`, `DECOMP/src` | the compat `stdarg.h` replaces the decomp's CW one (same guard `STDARG_H`) |
| `-include platform/compat/pc_compat.h` | CW intrinsics etc. (section 2) |
| `TARGET_PC=1` (PUBLIC define, same spelling as aurora's) | guards the decomp edits |
| `-malign-double` (PRIVATE, game TUs only) | PPC EABI aligns `double`/`long long`/`OSTime` struct members to 8; i386 SysV Linux only with this flag. Not applied to aurora or anything sharing structs with libc. A platform TU that shares an SDK struct with s64/f64 members (OSAlarm, OSThread, ...) must use the same layout (flag or `alignas(8)`). |
| `-fno-strict-aliasing -fwrapv` | decomp type-puns freely and relies on wrapping arithmetic |
| `-fno-strict-return` (C++) | ~290 `M2C_UNK` functions fall off their end; at -O2 clang otherwise treats that path as unreachable, drops branches and even the `ret` (verified with a test case) |
| `-fno-delete-null-pointer-checks` | `&p->f != 0` style tests in decomp code |
| `-fcommon` (C) | tentative definitions (`u8 X_vtbl[];`) merge as with mwcc |
| `-fms-compatibility` (C++) | mwcc C++ converts function pointers to `void *` implicitly (the C vtable arrays); clang does it under MSVC compat. Checked: does not define `_MSC_VER`, no layout change (no `-mms-bitfields`) |
| `-fno-exceptions`, `-fno-rtti` (C++) | as `-Cpp_exceptions off -RTTI off` |
| C as gnu99, C++ as gnu++17; `-Wno-register` | not C23 (`f()` must stay unprototyped in C) |
| warnings kept as warnings: implicit-function-declaration, implicit-int, int-conversion, incompatible-(function-)pointer-types, return-mismatch | mwcc accepted these; the remaining ones are listed by `SWV_STRICT_PROTOTYPES` |
| `-Wno-unknown-pragmas -Wno-ignored-pragmas -Wno-pragma-pack -Wno-varargs` | CW pragmas; `__builtin_va_start(ap, 0)` |
| option `SWV_STRICT_PROTOTYPES` (default OFF) | makes implicit / unprototyped / int-conversion / incompatible library redeclarations / return-mismatch errors in C TUs: a mechanical list (e.g. `cmake -B build/strict ... -DSWV_STRICT_PROTOTYPES=ON`). Current counts: 546 unprototyped calls with args, ~365 conflicting `()` declarations, 70 library redeclarations, 71 int-conversion, 42 return-mismatch, 14 implicit declarations (nw4r init calls with int/pointer args: harmless on i386) |
| `platform/compat/src/swv_layout_check.c` (in `swv_game`) | 63 `_Static_assert`s: the 42 `size 0x..` SDK structs of `include/revolution/*.h`, `OSAlarm` (0x30, offsets 0x18/0x28: proves `-malign-double`), 13 game class sizes (`GnkTask` 0x34, `AbkPlayer` 0xD0, `IzStrIter` 0x2DC, ...), `IzFile` pointer-field offsets. Without `-malign-double` `WUDCB`/`OSAlarm` fail |
| `platform/compat/src/swv_cxx_layout_check.cpp` (A2, generated) + `swv_cxx_layout_cross.inc` | 92 + 12 `static_assert`s: the C++ classes of the decomp headers against mwcc's numbers (section 9.6) |
| `build/swv_game_gen/swv_cxx_thunks.c` (A2, generated from `ldscript.tpl` by `tools/ldscript_aliases.py`) | the 13 mwcc virtual-base / this-adjusting thunks the game's vtables name (section 9.4) |

Top-level `CMakeLists.txt`: unchanged by A (it already includes `cmake/game.cmake`; the aurora include is
guarded by `SWV_WITH_AURORA`; `-DSWV_WITH_AURORA=OFF` works).

## 2. `platform/compat/pc_compat.h` mappings

| CW construct | PC mapping |
|---|---|
| `__lwbrx/__lhbrx(base, off)`, `__stwbrx/__sthbrx(v, base, off)` | native (LE) 32/16-bit load/store via `memcpy` (unaligned and aliasing safe) |
| `__cntlzw(x)` | `x ? __builtin_clz(x) : 32` |
| `__rlwinm(x,sh,mb,me)`, `__rlwnm`, `__rlwimi(a,b,sh,mb,me)` | rotate + PPC (MSB-0) mask, wrap-around masks handled |
| `__abs`, `__labs` | builtins |
| `__fabs(f)`, `__fnabs(f)`, `__fsel`, `__fsels` | builtins / compare-select |
| `__frsqrte(x)`, `__fres(x)` | full precision `1/sqrt(x)`, `1/x` (hardware gives 5/12-bit estimates; callers refine with Newton steps, which converge immediately) |
| `__alloca` | `__builtin_alloca` |
| `__builtin_va_info(&ap)` (CW's va_start) | `__builtin_va_start(ap, 0)` (i386 ignores the 2nd operand for codegen). `va_list` is the native one (`compat/include/stdarg.h`). `__builtin_c23_va_start` does **not** exist outside C23: an earlier version silently became an implicit external function in 3 TUs, caught by the symbol list |
| `__dcbf/__dcbst/__dcbi` | no-op; `__dcbz` = memset 32; `__dcbt` = prefetch; `__sync/__eieio` = full fence; `__isync` no-op |
| `__declspec(section "...")` | dropped (placement only served matching). `.ctors` entries are rewritten by `tools/pc_xform.py` to `__attribute__((used, section(".init_array")))` |
| `__inline` | `inline` |
| (A2) `SWV_CSYM("name")`, `SWV_PLACE(p) T(...)` | asm-label binding of a private C++ declaration to a game C symbol; placement new without `<new>` (section 9.2) |
| `register` | accepted (`-Wno-register` in C++) |
| CW `asm { }` / `asm` functions | not mapped; the 6 sites got C equivalents in the decomp (section 4.1) |
| `#pragma ...` (push/pop, global_optimizer, force_active, opt_*, dont_inline, cplusplus) | ignored (warnings silenced); `cplusplus` handled by pc_xform |
| asserts | `sizeof(void*)==4`, `sizeof(long)==4`, 8-byte `long long`/`double`, 8-aligned `double`/`long long` in structs, signed plain `char` (as mwcc) |

`platform/compat/include/stdarg.h`: native `va_list`, `va_start/va_arg/va_end/va_copy`.

## 3. `tools/pc_xform.py` (build-time transform, decomp sources untouched)

Applied to 115 TUs (51 mixed C/C++ + 64 with only `.ctors` entries) found by `--scan` at configure time; output in `build/swv_game_gen/`; `#line` keeps diagnostics on
the original files.
- **Mixed C/C++ TUs**: 51 `.c` files switch mwcc to C++ with `#pragma cplusplus on` (directly or through
  `ActorSpawnVt.h`, `Actor801CD6E4.h`, `Actor801A3E10.h`). Clang can't switch language, so these are compiled as
  C++ and the regions mwcc compiled as C are wrapped in `extern "C" { }` (keeping C symbol names). A file-scope
  `const` object definition in a C region gets `extern` (C++ would make it internal). Pragmas inside a function
  body are deferred to the end of the enclosing scope. `#pragma push/pop` save/restore the mode. The pragma line
  is replaced by a comment plus the brace on the same line, so line numbers stay 1:1. Consequence: all C code in
  those files must also be valid C++ (most of the decomp edits in them are `PC_CAST`s).
- **`.ctors` entries** (static-initialiser pointers, 73 sites) -> `.init_array`.

## 4. Decomp edits (branch `pc-port`; not committed at the time, committed since)

516 files: 506 in `src/auto`, 8 in `src/Izumi`, `include/common.h`, `include/nw4r_math_inl.h`
(+16.6k/-1.8k lines; `.decomp.wtf.json` and `progress/` were already modified/untracked and are untouched).
Every change is one of:
- `#ifdef TARGET_PC` new `#else` original `#endif` (3,457 guards), or `#ifndef TARGET_PC` around a removed line;
- a macro that expands to exactly the original tokens for mwcc (defined in `include/common.h`, only under
  `TARGET_PC` do they differ): `PC_CAST(T)` (974 uses: an explicit conversion C++ needs, `(T)` on PC, nothing for
  mwcc), `SWV_SWAP32(x, expr)` (599), `SWV_SWAP16(x, expr)` (15), `SWV_FOURCC(c)` (315).

  Deviation from "guard every edit with #ifdef": these macros are guards in effect (mwcc's preprocessed output
  is token-identical, the SHA-1 check passes), and per-expression `#ifdef` blocks at ~1,900 sites would have
  duplicated whole lines. Say if you prefer full `#ifdef` blocks; it can be scripted.
- 4 files have extra parentheses from `PC_CAST(T)(expr)` that mwcc sees as `(expr)` (text_80165764.c:639/641,
  text_801B5E54.cpp:284, text_80382E3C.c:432); same code, SHA-1 passes.

`include/common.h` (guarded): `PC_CAST`, `SWV_SWAP32/16`, `SWV_FOURCC`; `NULL` is `0` in C++ on PC. A2 added (section 9):
`SWV_VFN`, `swv_id`, `swv_vdelete_`, `swv_ptmf`, `swv_pmf<>` (PC C++ only) and `SWV_VDELETE(p)`, which is
`delete (p)` for mwcc (411 sites; the added parentheses change no code, SHA-1 passes).

### 4.1 Inline asm replaced by C (TARGET_PC branch)
| Site | Original | PC code |
|---|---|---|
| `include/nw4r_math_inl.h` `nw4r_ps_f32_to_u16` / `nw4r_ps_u16_to_f32` / `nw4r_FAbs` | `psq_st/psq_l` via GQR3 (u16, scale 0), `fabs` | saturating truncating cast to u16 (Dolphin's quantiser semantics), `(f32)u16`, `fabsf` |
| `text_802932CC.c` `fn_802932D0` (nw4r FrSqrt) | `frsqrte` + Newton step | `r=1/sqrtf(x); (r*0.5)*(3-(r*r)*x)` |
| `text_80293300.c` `Lock__Q34nw4r2ut2LCFv` (= SinCosFIdx) | paired-single table lookup | scalar C with the same reduction/lerp |
| `text_802935B0.c` `MTX34RotXYZFIdx`, `MTX44Identity` | paired-single matrix build | scalar C, products/sums in the asm's order (verified term by term) |
| `text_80372610.c`, `text_80381440.c` `OSInitFastCast` | `mtspr` GQR2-5 | empty |
| `text_803A1100.c` `IzVec_Normalize` | VEC3LenSq paired-single | `z*z + x*x + y*y` |
| `src/Izumi/*` (7 files) `volatile u32 __IPCRegs[8] : 0xCD000000;` | CW absolute-address variable | `extern volatile u32 __IPCRegs[8];` (unused by the game; platform may define it) |
| PPC `va_list` structs (`text_8000EBB0.c` x2, `text_8039F0B8.c`, `text_80063CA8.cpp`, `text_8008EE00.cpp` `__va_arg`) | `{gpr,fpr,...}` typedef + `__builtin_va_info` | native `__builtin_va_list` |

### 4.2 Compile fixes (no behaviour change)
C++ conversions in the 51 mixed TUs and the .cpp files (`void*`->`T*`, int->pointer/enum, NULL), declarations made
to agree with definitions (mwcc tolerated conflicting local `()`/wrong-type prototypes; in C++ `extern "C"`
overloads conflict), jump-over-initialisation in `switch` (braces), CW lvalue casts (`x = (T*)p = ...`),
`extern "C" static inline`, tentative array definitions made `extern`, block-scope `struct T *` parameter types
(local types in C++) given file-scope forward declarations.

### 4.3 Semantic fixes (the game would misbehave on x86 without them)
Three rounds; every register value was checked against the original asm (`build/SAKENS/asm`). Per-site lists are
in the appendix. Categories and counts:

1. **Dropped register-passed args** (mwcc passed what was left in r3..r10/f1..f8): ~650 call sites fixed. Main
   patterns: pass-through constructors (`X_ctor(this)` forwarding r4..r7 to `SlgUnit_ctor`, `SlgUnitStateBase_ctor`
   and the state ctors, `AbkAction_ctor`, `GnkTask_ctor2(this, parent)`, `GnuWipe_ctor`, `LdViewerBase_ctor`,
   `MrsResObject_ctor` ...); tail-call thunks dropping arg1 (`*_dtorThunk`, `*_OnMessageThunk`, `*_Kill`,
   `Phase*`); r3 = previous call's result (`IzMtx_Identity(HyEnv_GetMatrix(env))`,
   `McSave(GnkGetBufferHeap())`, `MrsGetUnit()` results); f1 = previous float (`IzFtoU(AbkAction_GetLocalTime())`,
   `IzVec_Lerp(..., AbkCalcEase())`, `IzVec_Scale(..., IzSinIdx())`). Including the reported
   `MlSfdControl_Pause(arg0, sw)` -> `mwPlyPause(handle, sw)` (`text_803B1DF0.cpp:494`). The scan
   `tools/proto_mismatch.py DECOMP --calls` now reports 19 hits, all verified false positives (declaration lists
   parsed as calls in text_8002AEFC.c, text_80038B54.cpp, text_8007CB78.c, text_801D2668.cpp; an unused param in
   text_801C1D1C.c).
2. **Argument order / class mismatches** (PPC int and float registers are independent; i386 is positional):
   e.g. `IzDbgPrint(fmt, x, y)` vs `(f32 x, f32 y, fmt, ...)` (30 sites, text_80366F68.c),
   `SlgArmsSprite_SetAction` (~50 sites), `fn_80023768`, `IzColor_Lerp`, `HyPose_CalcMotionBlend`,
   `HyPrim_AddBatchSprite`, `SlgSound_Play`; stale leading `this` before float args (`AbkAction101_RandRange`,
   `fn_800415F4` 25 sites, `IzView_SetScreenSize`, `IzFRand`, `fn_8038C79C`); `SlgGrid_FindFreePos` callers
   using a 7-parameter prototype for an 11-parameter definition (the f32 landed in the wrong slot); u64 split in
   two words (`OSSleepTicks(0, x)` 7 sites, `MrsPad_IsTrigger(0, mask)` ~15 sites, `__cvt_ull_flt`,
   `HySetDefaultTexWrap64`); float vs double (`IzFtoU` unified as `u32 IzFtoU(f64)` everywhere; `f64 sqrt(f32)`,
   `atan2(f32,f32)`, `acos(f32)`, `floor(f32)` and the game's `asin` symbol, which is `b __ieee754_atan2`).
   **Tool: `tools/abi_check.py build`** compiles every TU to LLVM IR with the PC flags and compares every call with
   the definition (argument classes, sret, float return). It found 237 mismatches + 38 return mismatches; **now 0**.
3. **Struct returns**: mwcc passes a struct-return pointer in r3, so casting a `void f(out, a, b)` to
   `struct V4 (*)(a, b)` worked; on i386 the callee of an sret call must pop the hidden pointer (`ret $4`), the
   `void` one doesn't -> esp drifts 4 bytes per call. Fixed ~60 sites (`V4_Add/Sub/Scale` helpers in ~14 files,
   `ScrReadFlag` 17 sites in text_80209388.c, `IzVec_*`/`HyVecToAnglesV` in text_801B7410.c / 801AE04C.c ...).
   IR check: 0 remaining.
4. **Float results**: functions defined `void` that tail-call a float function (callers read f1), now return f32:
   `IzVec2_Length`, `HyLight_GetRangeNear/Far`, `GnkMsGetBGMVolume`; callers declaring float functions as int
   (`IzPointSegmentDistance`, `fn_8015A540`, `IzF32ToU32`, `HyObject_GetFrameCount`): on i386 that also leaks the
   x87 stack (st0 never popped). IR check: 0 remaining.
5. **Result of tail calls**: `void` wrappers whose r3 the callers use, now returning it (`HyPose_GetSize`,
   `IzLineIsParallel`, `MrsUnitManager_Create`, `AmvMap_GetCollisionNo`, `IzHslElement_AddChild`, the
   `ScrFlag_*` save wrappers, `IzStrLen/IzStrCpy/IzStrCmp`, ...). Integer results of `void` functions are not
   checked mechanically (the decomp's `M2C_UNK` makes that noisy; see open problems).
6. **Stack buffers too small for the callee's output**: `text_801E234C.cpp` `sp8` (4 bytes for a 16-byte vector),
   `text_801F3EF4.cpp:1085` `f32 v[3]` for 16 bytes.
7. **Byte order** (section 5).

## 5. Endianness (PLAN decision 2)
- `__lwbrx` & co.: native loads (pc_compat).
- **Open-coded byte swaps** -> `SWV_SWAP32(x, expr)` / `SWV_SWAP16`: identity on PC, exact original tokens for mwcc.
  Done by `tools/swap_rewrite.py` (all `|`-combinations of the 4 shift/mask terms, any grouping, mask before or
  after the shift, same operand): **594 32-bit swaps** (incl. the `ABDA_SWAP32` macros and the named helpers
  `SwapU32_*`/`Swap32_*` built on them) **+ 15 16-bit swaps** (by hand-checked regex). The named helpers built on
  `__lwbrx` (`SwapU32p_8004747C`, `SwapF32p_8004747C`, `SwapFloatAD508`, ...) are identity already. The u64 helpers
  that also exchange the two words (`SwapU64` / `SwapU64Tmp` text_803A36C0.c, `SwapU64LocalA` text_803A1100.c,
  text_80388290.c, text_8039593C.c) return `v` on PC.
  Remaining `<<24`/`>>24` lines: ~250, by inspection colour packing/unpacking and flag tests, not swaps; needs a
  review only where a packed colour is stored for the GPU (workstream F).
- **FourCC compares** -> `SWV_FOURCC(c)` (`__builtin_bswap32` on PC, constant expression): `tools/fourcc_rewrite.py`
  wrapped **188** `==`/`!=`/`case` sites (matches workstream D's count) **+ 127** constants that the code
  byte-reverses with `__lwbrx`/`SwapTag()` before comparing (`t = 'SLHB'; key = __lwbrx(&t, 0);`, the
  `SwapTag('...')` tables in text_80147DFC/8015EFD8/801558B4/801B5E54/...: on PC the plain load leaves the
  constant unreversed, so it must be reversed). Not rewritten: 677 FourCC-looking constants passed as arguments
  or stored (`x->f = 0x...`; `fourcc_rewrite.py --list` prints them). The helper functions that compare a loaded
  tag with a *parameter* (`GnuChunk_Find`/`GnuChunk_GetChild` and the like: `GnuChunk_Find(..., 0x47545041)`) are
  not handled yet: either wrap those argument constants or byte-reverse the load in the helper.
- Already fixed in passing: bitfield order `Color8007` (text_80079480.cpp:169) and the BE bitfields in
  text_80079480.cpp ~1193, text_801A27D4.cpp:260; byte-of-word reads text_80363E1C.c:236/242; low word of an s64
  text_800B1700.c:406/632; text_800147A0.c u64 `{hi,lo}` view.
- **(d) not fixed, list only**:
  - bitfields, MSB-first on mwcc, LSB-first on x86 (and the game mixes field and mask access):
    - `include/cls/SysCoop.h (9): 6,7,8,9,10,11,12,13,14`
    - `src/auto/text_80009D9C.cpp (2): 595,596`
    - `src/auto/text_80076DB4.cpp (6): 79,80,81,82,83,84`
    - `src/auto/text_800AED0C.cpp (3): 159,160,161`
    - `src/auto/text_800C3114.cpp (12): 524,525,526,527,528,529,530,531,532,2137,2138,2139`
    - `src/auto/text_800CA060.cpp (5): 345,346,347,348,349`
    - `src/auto/text_800CF5F4.cpp (9): 94,95,96,97,98,99,100,101,102`
    - `src/auto/text_800D1A60.cpp (9): 114,115,116,117,118,119,120,121,122`
    - `src/auto/text_800D7E74.cpp (3): 1390,1391,1392`
    - `src/auto/text_801A0478.cpp (5): 480,481,482,483,484`
    - `src/auto/text_801E0474.cpp (3): 91,92,93`
    - `src/auto/text_803B0058.cpp (8): 41,42,43,44,45,46,47,48`
    - `src/auto/text_803B0BC0.cpp (8): 39,40,41,42,43,44,45,46`
    - `src/auto/text_803B0DFC.cpp (8): 217,218,219,220,221,222,223,224`
    - `src/auto/text_803B1DF0.cpp (8): 162,163,164,165,166,167,168,169`
  - u32 arrays holding big-endian text (ASCII/Shift-JIS bytes as words; wrong byte order on LE if read as bytes or
    u16), found by `bescan` (38 arrays; plus workstream D's ~135 non-zero `u8[]` tables read as words):
    - `auto/text_8006F940.cpp:940` `lbl_803E7D70` (n=6 ascii=5 sjis=0)
    - `auto/text_8006F940.cpp:941` `lbl_803E7D88` (n=4 ascii=4 sjis=0)
    - `auto/text_8006F940.cpp:943` `lbl_803E7DD4` (n=5 ascii=5 sjis=0)
    - `auto/text_8006F940.cpp:944` `lbl_803E7DE8` (n=6 ascii=6 sjis=0)
    - `auto/text_80071708.c:1556` `lbl_803E804C` (n=9 ascii=0 sjis=8)
    - `auto/text_80071708.c:1557` `lbl_803E8070` (n=19 ascii=0 sjis=18)
    - `auto/text_80071708.c:1559` `lbl_803E80C0_part` (n=15 ascii=0 sjis=14)
    - `auto/text_80071708.c:1561` `lbl_803E8100_part` (n=17 ascii=0 sjis=16)
    - `auto/text_80071708.c:1563` `lbl_803E8148_part` (n=15 ascii=0 sjis=14)
    - `auto/text_80071708.c:1564` `lbl_803E8184` (n=19 ascii=0 sjis=17)
    - `auto/text_80071708.c:1565` `lbl_803E81D0` (n=58 ascii=17 sjis=33)
    - `auto/text_80071708.c:1566` `lbl_803E82D0` (n=6 ascii=5 sjis=0)
    - `auto/text_80071708.c:1567` `lbl_803E82E8` (n=4 ascii=4 sjis=0)
    - `auto/text_8007F45C.cpp:750` `lbl_803E8E54` (n=5 ascii=4 sjis=0)
    - `auto/text_8008E224.c:404` `lbl_803EA488` (n=3 ascii=3 sjis=0)
    - `auto/text_8008E224.c:405` `lbl_803EA494` (n=3 ascii=3 sjis=0)
    - `auto/text_8008E224.c:415` `lbl_803EA52C` (n=3 ascii=3 sjis=0)
    - `auto/text_8008E224.c:416` `lbl_803EA538` (n=4 ascii=4 sjis=0)
    - `auto/text_8008E224.c:417` `lbl_803EA548` (n=4 ascii=4 sjis=0)
    - `auto/text_8008E224.c:418` `lbl_803EA558` (n=4 ascii=4 sjis=0)
    - `auto/text_8009253C.cpp:30` `lbl_803B8678` (n=5 ascii=2 sjis=0)
    - `auto/text_8009253C.cpp:31` `lbl_803B868C` (n=5 ascii=2 sjis=0)
    - `auto/text_80095508.cpp:401` `lbl_803EAB98` (n=5 ascii=5 sjis=0)
    - `auto/text_80095508.cpp:402` `lbl_803EABAC` (n=7 ascii=6 sjis=0)
    - `auto/text_80095508.cpp:403` `MrsUnitManagerStrings` (n=12 ascii=11 sjis=0)
    - `auto/text_80095508.cpp:404` `lbl_803EABF8` (n=4 ascii=3 sjis=0)
    - `auto/text_80095508.cpp:405` `lbl_803EAC08` (n=4 ascii=3 sjis=0)
    - `auto/text_800B8F94.c:1948` `GnuTextHankakuKanaTable` (n=32 ascii=0 sjis=32)
    - `auto/text_800DA24C.cpp:862` `lbl_803ED6C8` (n=8 ascii=3 sjis=0)
    - `auto/text_8015EFD8.cpp:1160` `lbl_803C0608` (n=4 ascii=2 sjis=0)
    - `auto/text_801CE104.cpp:647` `lbl_803C4D00` (n=15 ascii=7 sjis=0)
    - `auto/text_8036A04C.c:164` `HyErrorMessages` (n=111 ascii=56 sjis=0)
    - `auto/text_8039FE3C.c:921` `lbl_803DB890` (n=10 ascii=8 sjis=0)
    - `auto/text_803AA360.c:3141` `IzZenkakuAsciiTable` (n=48 ascii=0 sjis=48)
    - `auto/text_803AA360.c:3150` `IzZenkakuKanaTable` (n=32 ascii=0 sjis=32)
    - `auto/text_803AF7D8.cpp:332` `lbl_803DBE38` (n=13 ascii=12 sjis=0)
    - `auto/text_803AF7D8.cpp:336` `lbl_803DBE70` (n=20 ascii=14 sjis=0)
    - `auto/text_803B1DF0.cpp:910` `lbl_803DC210` (n=494 ascii=366 sjis=0)
  - u64 overlaid as `u32 w[2]` with w[0] = high: text_80372610.c:210, 310.
  - `f54_b` first byte of an s32 used as alpha: text_803926FC.c:170, 1065; `((u8*)&color)[3]`: homebutton.cpp:935.
  - texture conversion stores (`IzTexConv_*`, text_80398158.c ~815-826) and the RSAR reader in text_802A2530.c
    (big-endian file read natively) -> workstreams F / sound.

## 6. Hardware and absolute addresses (left as is, by decision)

(Workstream A left these as they were. The write-gather FIFO stores below were rewritten afterwards in the decomp
under `TARGET_PC` by workstream F, `tools/gfx_test/wgpipe_rewrite.py`: `docs/gfx_bridge.md`, "Vertex stream".)

- GX write-gather FIFO `*(volatile T *)0xCC008000 = v` (workstream F redirects; aurora's `GXWGFifo` also points
  there), 214 writes in 10 files (line numbers as of now):
  - `src/auto/homebutton.cpp (16): 956,957,958,959,960,961,962,963,964,965,966,967,968,969,970,971` (A2 shifted these)
  - `src/auto/text_80019544.c (36): 248,249,250,252,253,254,255,256,257,258,259,260,262,263,264,265,266,267,268,269,270,272,273,274,275,276,277,278,279,280,282,283,284,285,286,287`
  - `src/auto/text_800E0908.cpp (9): 41,42,43,45,46,47,48,49,50`
  - `src/auto/text_800E1BD0.c (36): 239,240,241,243,244,245,246,247,248,249,250,251,253,254,255,256,257,258,259,260,261,263,264,265,266,267,268,269,270,271,273,274,275,276,277,278`
  - `src/auto/text_803866D0.c (32): 163,164,165,166,167,168,169,170,171,172,173,174,175,176,177,178,179,180,181,182,193,194,195,196,197,198,199,200,201,202,203,204`
  - `src/auto/text_80388D7C.c (13): 1358,1362,1366,1370,1457,1459,1460,1464,1465,1466,1467,1471,1472`
  - `src/auto/text_803926FC.c (26): 1709,1710,1711,1713,1714,1715,1716,1718,1719,1734,1736,1737,1752,1753,1754,1757,1758,1759,1760,1769,1770,1771,1773,1774,1775,1776`
  - `src/auto/text_80399D0C.c (5): 173,174,175,178,179`
  - `src/auto/text_8039F0B8.c (36): 140,141,142,143,144,145,146,147,148,150,151,152,153,154,155,156,157,158,160,161,162,163,164,165,166,167,168,170,171,172,173,174,175,176,177,178`
  - `src/auto/text_803AA360.c (5): 571,574,577,580,583` (A2 shifted these; line numbers of the bus-clock list below
    predate A2's edits, which added lines to ~280 files)
- `0xCC000000` stored as a value: text_80366F68.c:543.
- OS bus clock `*(u32 *)0x800000F8` (58 reads in 30 files; MEM1 will be mapped at 0x80000000, decision 2b):
  - `src/auto/text_80009D9C.cpp (1): 877`
  - `src/auto/text_8001E134.cpp (4): 1209,1214,1285,1336`
  - `src/auto/text_800554BC.cpp (1): 112`
  - `src/auto/text_800AC25C.c (2): 256,512`
  - `src/auto/text_800ADEE0.cpp (1): 369`
  - `src/auto/text_800BC65C.cpp (1): 334`
  - `src/auto/text_800BE6E0.cpp (1): 90`
  - `src/auto/text_800CC838.cpp (1): 198`
  - `src/auto/text_800E3D24.cpp (1): 480`
  - `src/auto/text_800EC200.cpp (1): 514`
  - `src/auto/text_8014EDB0.c (1): 2532`
  - `src/auto/text_8015EFD8.cpp (4): 421,431,462,471`
  - `src/auto/text_80165764.c (1): 385`
  - `src/auto/text_8018507C.cpp (1): 595`
  - `src/auto/text_80188938.cpp (2): 561,570`
  - `src/auto/text_80189FE0.c (2): 1341,1344`
  - `src/auto/text_8018F848.cpp (4): 370,372,375,377`
  - `src/auto/text_80191708.cpp (3): 253,256,260`
  - `src/auto/text_80193FC0.cpp (2): 271,274`
  - `src/auto/text_80198E78.cpp (2): 182,183`
  - `src/auto/text_801A3E10.cpp (2): 1377,1386`
  - `src/auto/text_801B9E38.cpp (4): 277,279,588,598`
  - `src/auto/text_801D2668.cpp (1): 850`
  - `src/auto/text_801E40BC.cpp (1): 46`
  - `src/auto/text_801F11C8.cpp (3): 1402,1405,1441`
  - `src/auto/text_801F3EF4.cpp (3): 492,499,506`
  - `src/auto/text_8029D120.c (2): 811,823`
  - `src/auto/text_802A7840.c (1): 118`
  - `src/auto/text_80372610.c (3): 702,740,744`
  - `src/auto/text_80381C84.cpp (2): 833,842`
- Arena range check `text_8004C920.cpp:211` (MEM1/MEM2 bounds): unchanged (decision 2b).
- `HyDebugViewer_SetBgColor((void *)0x80202020)` (text_80017464.cpp:160) is a colour, not an address.

## 7. Open problems (not solved here; 5 was solved by workstream E, `platform/rvl/src/runtime.c`)
1. *(solved by A2, section 9)* **C++ object layout and vtables differ from mwcc.** mwcc puts the vptr after the data of the class that
   introduces the first virtual (`GnkTaskV`: f0..fC, vptr at 0x10); Itanium/clang put it at offset 0 (verified:
   `offsetof(f0)` = 4). Sizes stay equal, offsets of the leading members shift by 4. The game's vtables are C arrays
   in mwcc layout (`{0, 0, slot0, ...}`, slots at +8) installed by C code at fixed offsets; the C++ view structs
   (`GnkTaskV`, `ActorSpawnVt`, `Obj80406E20V`, `V4`, `VSaveManager`, `VFileSys`, ... ~540 virtual-bearing structs
   in ~200 TUs, ~520 `->mXXXXXXXX()` calls) dispatch with clang's vtable layout -> wrong slot / wrong this.
   Needs a TARGET_PC replacement of virtual dispatch (e.g. generated inline members that index the CW table at
   the mwcc vptr offset), not flags. `delete (GnkTaskV *)p` sites (text_80144264, 803AEA3C, 800A2FC0) likewise.
2. *(solved by A2, section 9.3)* **Member-function pointers**: mwcc PMFs are 12 bytes `{delta, vtbl slot, fn}`, Itanium 8 bytes. Raw PMF tables
   and a struct member (`text_80061188.cpp` ~565-700, `text_80092DF0.c` ~753, `text_800D7E74.cpp:100/323/349`
   (changes that struct's size), `text_8007BEA0.cpp:104`); `__ptmf_test` is CW runtime.
3. *(solved by A2, section 9.4)* **CW-mangled aliases**: `ldscript.tpl` aliases ~55 C names to mwcc-mangled C++ symbols
   (`SlgGameInfo_ctor = __ct__13Owner80168DACFv`, `MlSfdPlayer_AllocThunk = "@24@352@slot8__..."`, ...). Clang
   emits Itanium names, so these appear as unresolved (`AmvWorld_ctor`, `SlgGameInfo_ctor`, `MlSfd*Thunk`,
   `fn_80293760` = `AxManager80293760` ctor, ...). Needs a generated alias object (`.set C, _ZN...`), and for the
   virtual-base thunks, real thunks. The 53 unresolved Itanium symbols are view-class methods/vtables referenced
   because clang emits vtables for classes with constructors.
4. *(solved by A2, section 9.4: they are ldscript aliases of text_8039AEA4.c's `sakens_8039B1FC_b0..b6`)* **Data not in C**: 8 `lbl_8056E0xx`/`lbl_8056E4xx`... BSS objects (text_8039AEA4.c's .bss range,
   `lbl_8056E020` = GX render state 0x400 bytes) are still dtk-asm data in the decomp (data 94.6% done); define
   them for the PC (sized per `symbols.txt`).
5. **CW runtime**: `__construct_array`, `__destroy_arr`, `__construct_new_array`, `__destroy_new_array` (CW 16-byte
   header), `__ptmf_test`, `__register_global_object`, `__cvt_fp2unsigned`, `__cvt_ull_flt` must be provided
   (workstream E, `runtime.c`); `__cxa_guard_*` come from the host C++ runtime.
6. **Remaining unprototyped calls**: 546 calls through `()` declarations in C TUs (`SWV_STRICT_PROTOTYPES` lists
   them). The IR check proves their argument classes now match the definitions, so they are ABI-correct;
   prototyping them is hygiene.
7. **Integer results of `void` functions** (~8,800 IR call sites, mostly `M2C_UNK` declarations whose value is
   discarded) are not audited; the ones found in review were fixed (section 4.3.5).
8. Decomp-side oddities noticed: `text_800F2FF8.c:744`, `text_801180C4.cpp:655` pass `(s32)gSlgWork->f64`
   without `&` to `SlgUnits_FindByCharId`; `SlgGrid_FindFreePos` (text_8014233C.cpp:554) and `IzColl_TestModel`
   (text_80383FE0.c:378) have spurious parameters (callers pad with zeros on PC); `HyObject_UpdatePose`
   (text_8036A5C0.c) reads `self->f4C` where the asm uses `obj`; HBM data is big-endian.
9. The game's `main` is `int main(int, char **)` on PC (text_8000B448.c); aurora maps `main` -> `aurora_main`.
10. Warnings (Release, 7.3k): `-Wmicrosoft-cast` 4.5k (fptr->void* in vtable arrays), `-Wdeprecated-non-prototype`
    913, `-Wtautological-pointer-compare` 691, `-Wvexing-parse` 316 (`M2C_UNK f();` in C++), `-Wreturn-type`
    291 (see `-fno-strict-return`), `-Wtentative-definition-array` 155, `-Wint-conversion` 75,
    `-Wincompatible-library-redeclaration` 70, smaller: typedef-redefinition, return-mismatch, writable-strings,
    microsoft-goto, array-bounds (14: worth a look), return-stack-address (1).

## 8. Tools (PORT/tools)
| Tool | Purpose |
|---|---|
| `pc_xform.py` | build-time transform (section 3) |
| `swap_rewrite.py [--apply] FILES` | wraps open-coded 32-bit swaps in `SWV_SWAP32` |
| `fourcc_rewrite.py [--apply] [--list] FILES` | wraps FourCC compares in `SWV_FOURCC` |
| `proto_mismatch.py DECOMP [--calls]` | declarations / calls with fewer args than the definition (text scan, PC view) |
| `abi_check.py BUILD` | whole-game IR call-vs-definition ABI check (args, sret, float returns) |
| `unresolved_symbols.py LIB OUT --decomp DECOMP` | `docs/unresolved_symbols.txt` (CW demangler, grouped by the decomp library that defines each symbol) |
| `cxx_abi_scan.py BUILD OUT.json` (A2) | libclang inventory of the game's C++ classes (fields, bases, virtuals, `delete`s) |
| `cxx_vconvert.py model/probe/pcprobe/asserts/apply` (A2) | mwcc object model: verify against mwcc, convert the sources, check the PC layout, generate the asserts (section 9) |
| `sdk_sigs.py DECOMP OUT.json` (A2) | argument classes of the decomp's real SDK/MSL/CRI/HBM/runtime definitions, for `abi_check.py --defs` (9.9) |
| `abi_check.py BUILD [--O0] [--platform] [--defs F] [--skip RE]` (A2 options) | `--O0`: sees calls -O3 inlines away (9.5); `--platform`/`--defs`: calls into the PC platform layer / the real SDK (9.9) |
| `ldscript_aliases.py DECOMP OUT.c [--lib LIB]` (A2) | classify the ldscript.tpl aliases, generate the thunks, check that every C name is defined |

Re-run after decomp changes: `ninja -C build swv_game && python3 tools/abi_check.py build` (expect 0; section 9.7 for
the C++ checks) and the
decomp's `ninja` (expect `main.dol: OK`).

## 9. C++ ABI (workstream A2)

The game's C++ (the 51 mixed TUs and the `.cpp` files) is mostly *view* classes: C++ shapes of objects that C code
constructs, whose vtables are the game's C arrays (`void *GnkTask_vtbl[14] = {0, 0, &GnkTask_dtor, ...}`) stored by C
constructors (`arg0->f10 = GnkTask_vtbl`). C++ code calls through them with real `virtual` methods
(`((GnkTaskV *)p)->m803ABC68()`, `delete (GnkTaskV *)p`). Besides the views there are 8 real C++ constructors
(mwcc-compiled, aliased to C names in ldscript.tpl), one class family with a virtual base (`VBase803B.h`, present
only to make mwcc emit the thunks the game's vtables name), and pointers to member functions in ~60 files.
Clang's Itanium layout differs in all of these, so on the PC **no game class uses C++ `virtual`**.

### 9.1 mwcc's object model (verified)
- **vptr placement**: a class whose first base is not polymorphic gets its own vptr *where its first virtual function
  is declared* (after the bases and the data members declared before it; e.g. `GnkTaskV` f0..fC, vptr 0x10, f14..);
  a class whose first base is polymorphic shares that base's vptr. Itanium: offset 0.
- **vtable**: `{0, 0, slot0, ...}`, the vptr points at the array start, slot k at +8+4k. A class's vtable *block* is
  its primary base's block (or the 8-byte header), then the blocks of its other polymorphic bases (the secondary
  vtables, reached through those bases' vptrs, with this-adjusting thunks), then one slot per virtual it declares that
  does not override a primary-block slot, in declaration order. So an override of a secondary-base virtual gets a new
  slot *after* the secondary blocks (`SlgUnit`: slots 17/18 at 0x4C/0x50) and calls through the derived class use it.
- **one destructor slot**, the deleting destructor `dtor(this, s32 flag)`; `delete p` = `if (p) vt[slot](p, 1)`.
- **PTMF** (runtime ptmf.c): 12 bytes `{this_delta, vtbl_offset (-1: not virtual), func | vptr offset}`;
  `__ptmf_scall`: `this += delta; f = vtbl_offset < 0 ? func : *(*(this + func) + vtbl_offset)`.
- **thunks** (`ldscript.tpl` `"@D@V@f"`): `this + *(this + V) - D`, `"@D@f"`: `this - D`, then `b f`.

Proof: `tools/cxx_vconvert.py probe` appends probe functions to every TU that defines a polymorphic class
(`void p(X *x, T0 a0) { x->m(a0); }` for every virtual of every class, `delete x` for destructors, and
`unsigned l[] = {sizeof(X), &((X*)0)->field..., base offsets}`), compiles them with the decomp's own mwcc command,
and decodes mwcc's code (`lwz r12, VP(r3); lwz r12, SLOT(r12); addi r3, r3, ADJ`). Result: **337 classes (all
polymorphic game classes that are not local to a function) in 192 TUs, 2,804 virtual calls: vptr offset, slot and
this-adjustment of every call equal the model; 0 mismatches.**

### 9.2 The conversion (decomp sources, `#ifdef TARGET_PC`; `tools/cxx_vconvert.py apply`, scripted)
Input: `tools/cxx_abi_scan.py` (libclang over the PC compile commands) lists every polymorphic class, its members
in order with their source extents, and every `delete`. Each run of consecutive virtual declarations becomes
```
#ifdef TARGET_PC
    void *swv_vt_GnkTaskV; /* mwcc vptr: vtable {0, 0, slot0, ...} */      <- only in the class that introduces it
    void swv_vdtor(s32 flag) { SWV_VFN(swv_vt_GnkTaskV, 0x8, void (*)(void *, s32))((void *)this, flag); }
    void m803ABC60() { return SWV_VFN(swv_vt_GnkTaskV, 0xC, void (*)(void *))((void *)this); }
    ...
#else
    virtual ~GnkTaskV();                                /*  0: ... */   <- the original lines, untouched
    virtual void m803ABC60();                               /*  1 */
#endif
```
`SWV_VFN(vptr, offset, fn type)` (`include/common.h`, TARGET_PC only) loads the slot from the game's array and the
call passes `this` explicitly (cdecl, like the C functions in the arrays; also right for MinGW, where member functions
would be thiscall). Inherited methods dispatch through the base's inline member: C++'s static base conversion gives
the same this-adjustment mwcc applies, and the base's member reads the base's own vptr (a secondary vtable).
`delete p` -> `SWV_VDELETE(p)` (mwcc: `delete (p)`; PC: `if (p) p->swv_vdtor(1)`): **411 sites**; all deleted
types have a virtual destructor. `Obj80406E20V` (SlgUnit) also gets the implicit destructor's dispatcher (both
its bases have one; mwcc's implicit virtual destructor reuses the primary slot).
Counts: **342 classes** (337 + 5 local classes) in 196 files (12 headers, 184 sources), 332 declaration runs, 2,826 dispatchers.
mwcc output is unchanged (`main.dol: OK`).

Constructors (hand-written, TARGET_PC), with the C names ldscript.tpl gives them:
| class | PC |
|---|---|
| `Actor801A3E10` (= `SlgUnit_ctor`), `Base801CD6E4` (= `SlgHsl_ctor`), `Task801474CC` (= `SlgThinkBase_ctor`), `Base800177E8` (= `GnkTask_ctor2`), `AxFxList80293760` (= `fn_80293970`/`fn_80293990`) | inline constructor calling the C function through an `SWV_CSYM` declaration (`pc_compat.h`; avoids conflicting `extern "C"` redeclarations). `Base800177E8(s32 parent)`: mwcc passes the derived constructor's arg1 on in r4 (asm of `AmvWorld_ctor`) |
| `Actor801A3494`, `Actor801AC8C0`, `Actor8012DE60`, `Owner80168DAC`, `Owner801B49EC`, `Task8010E278`, `Lwma801FB044`, `AxManager80293760` | the compiler's vtable stores written out at the start of the body (`swv_vt_ActorA801A3E10 = SlgMassUnit_vtbl; swv_vt_ActorB801A3E10 = vtbl + 0x38`; the secondary offset is the model's block offset), and the C entry point (`SlgMassUnit_ctor`, `SlgUnitInfo_ctor`, `fn_80293760`, ...) as an `extern "C"` wrapper `return SWV_PLACE(p) T(args);` (mwcc constructors return `this`; callers use it) |

`include/VBase803B.h` (virtual base) is `#ifndef TARGET_PC` in its 3 TUs: nothing calls those classes; they exist
for mwcc's thunks, which the PC generates (9.4).

### 9.3 Pointers to member functions
Every PMF type is `swv_ptmf` (common.h: mwcc's 12-byte PTMF, `explicit operator bool` = `__ptmf_test`, `==`/`!=` =
`__ptmf_cmpr`) under TARGET_PC: 79 declaration lines in 58 files (`typedef void (PmfObj::*Pmf)();` in ~30 TUs,
members such as `void (StateObj34::*state)();`, locals, `(void (C::**)())` casts), rewritten by a regex pass with
per-line `#ifdef`. The 10 calls `(obj->*pmf)(args)` are `swv_pmf<R(A...)>::call(obj, pmf, args)` (the runtime's
`__ptmf_scall`). The 15 structs with PMF members have mwcc's sizes again (`ScriptCommand5720` 0x2C0 instead of
0x2BC; `Obj803ED5A4` in text_800D7E74.cpp; checked, 9.6). The PMF data tables (`{0, -1, fn}` words) and the C code that
copies them were already right. `lbl_803C9750` (= `__ptmf_null`, 12 zero bytes) and `__ptmf_test` stay with the CW
runtime (workstream E); their layout is `swv_ptmf`.

### 9.4 ldscript.tpl aliases (`tools/ldscript_aliases.py`, 55 aliases)
| kind | n | PC |
|---|---|---|
| thunk `"@D@V@f"` | 13 | generated i386 thunks (`build/swv_game_gen/swv_cxx_thunks.c`, part of `swv_game`, regenerated from ldscript.tpl by cmake): rewrite the first stack argument, tail-jump to the C function `f` is aliased to |
| C name = C++ constructor | 8 | `extern "C"` wrappers (9.2) |
| C++ ctor/dtor = C function | 9 | inline TARGET_PC constructors/destructor (6, 9.2); 3 VBase803B destructors: not needed |
| `__vt__X = Y_vtbl` | 7 | explicit vptr stores (9.2) |
| `lbl_8056E020..lbl_8056E678 = sakens_8039B1FC_b0..b6` | 7 | `__attribute__((alias))` next to the definitions in text_8039AEA4.c (made real definitions, in address order) |
| VBase803B member = C function | 6 | not needed (only mwcc's own vtables used them) |
| `__dl__FPv = GnkDelete`, nw4r `@LOCAL@`/`@GUARD@` statics | 5 | not needed by the game (no `delete` reaches operator delete; the statics belong to nw4r) |
`ldscript_aliases.py DECOMP OUT.c --lib build/libswv_game.a` prints the table and checks that every C name the PC
must provide is defined (0 missing).

### 9.5 Calls hidden from the -O3 check (`abi_check.py --O0`)
At -O3 a call to a function defined in the same TU is often inlined and disappears from the IR (the inlined body then
reads an undefined argument), so `tools/abi_check.py` now has a `--O0` mode (it rewrites the compile commands
itself). It found:
- 72 game thunks `X_dtorThunk(s32 arg0) { ((T (*)(s32))X_dtor)(arg0 - 0x34); }`: mwcc's `subi r3, r3, 0x34;
  b X_dtor` passes r4 (the delete flag, the message) through; the C version dropped it, so a `delete` through a
  secondary base never freed. Fixed (TARGET_PC `(s32 arg0, s32 arg1)`, forwarded), plus
  `SlgArmsAreaCorDiagram_SelectArea_thunk`.
- 47 mismatched calls in 27 functions (follow-up pass), each checked against the asm:
  - **18 real bugs** (the callee reads the argument): `AbkAction103/105/120/122_CalcExit` (`(void)` tail calls
    `b X_FreeWork`: now `(arg0, arg1)` forwarded), `AbkPlayer_GetSceneRootMatrix/HyObject` (r4 = scene id passes
    through to `FindScene`; callers already pass it), `AbsMessageCallback` (callee takes r3-r5 and its `bctr` hands
    f1 on to `SlgEvent_SimpleNoticeCallback(s32, s32, s32, f32)`: now `(s32, s32, s32, f32)`, the call site passed the
    float in the 2nd slot), `SlgUnitCursor_OnMsg32` (r3), `fn_801BF10C` (r3/r4 to `fn_801BEDF0`),
    `GnkAssistPermanence_Phase2Pre` (`GnkSetNextSequence(fn_8000D5A4())`: r3 = the previous result),
    `GnuWipe_Prepare/Update` (r3), `IzCurve_EvalChannels` (`IzCurve_Eval(curve, index, time, scale)`: int/float
    order), `fn_800E9D58` (`LdPotInput_ApplyPassword(arg0)`), `MrsPlnAction_GetAction/IsWaitPending` (r3/r4 to
    `FindInfo`; callers pass both), `MrsIsScriptRunning` (r3 = `MrsGetUnit(0x115)`).
  - 9 harmless (the callee never reads the missing trailing parameter: `*_LoadKey` floats, `*_Release(arg0, unused)`,
    `GnuFileCache_FinishRequest` arg2, `GnuText_AddTextInfo` arg2, ...): the PC call passes 0 so both modes are clean.
- **Both modes report 0** (`abi_check.py build`, `abi_check.py build --O0`).

### 9.6 Layout proof
- `tools/cxx_vconvert.py pcprobe` compiles the same layout probes with clang against the converted sources and
  compares them with mwcc's numbers: **351 classes (the 337 polymorphic ones + 14 with PMF members), 1,434 values
  (sizes, every named field offset, base offsets, the vptr offset), 0 mismatches.** (After the nw4r::snd TUs left
  `swv_game`: 339 classes, 1,406 values, 0 mismatches; the 12 in those TUs are skipped.)
- `platform/compat/src/swv_cxx_layout_check.cpp` (generated by `cxx_vconvert.py asserts` from the mwcc probe):
  92 `static_assert`s for the 17 classes in decomp headers (`GnkTaskV` 0x34 / vptr 0x10, `Obj80406E20V` (SlgUnit)
  0x2F64 with vptrs 0x10 and 0x34, `Actor801A3E10` 0x4CC, `Base801CD6E4` 0x7AC, `ActorSpawnVt`, `Sub34V`, the
  IzBase/Abk families, ...), and `swv_cxx_layout_cross.inc`: 12 hand-written checks against the C views and the
  decomp's comments (`sizeof(GnkTaskV) == sizeof(GnkTask) == 0x34` "alloc size 0x34", vptr == cls `f10`, SlgUnit's
  second vptr == cls `f34`, "0x4CC bytes", "0x7AC bytes", `sizeof(swv_ptmf) == 12`).

### 9.7 Re-running
The conversion reads the *unconverted* sources; on converted ones `apply` finds nothing to do. After decomp changes
that add C++ classes or virtuals: `cxx_abi_scan.py build scan.json; cxx_vconvert.py apply scan.json` (new classes
only), then `cxx_vconvert.py probe scan.json probe.json` (mwcc; needs a scan of the unconverted state for the class
list, kept in `build-a2/a2/scan_pre_conversion.json` with its probe) and `pcprobe scan.json probe.json build`.

### 9.8 Open points
- Copying a view object (`*a = *b`) copies the explicit vptr; mwcc's implicit assignment does not. No such copies
  were seen.
- The PC dispatch casts slots to cdecl function pointers; the game's vtable entries are C functions (cdecl). nw4r
  classes (include/sdk) are not converted: they belong to the library replacement.
- Remaining unresolved CW runtime (provided since by `platform/rvl/src/runtime.c`): `__construct_array`, `__destroy_arr`, `__construct_new_array`,
  `__destroy_new_array`, `__ptmf_test`, `lbl_803C9750` (`__ptmf_null`), `__register_global_object`,
  `__cvt_fp2unsigned` (workstream E).
- `__stack_chk_fail` / `_GLOBAL_OFFSET_TABLE_` references: the toolchain builds PIE with the stack protector by
  default; to be decided (`-fno-pie -fno-stack-protector`?).

### 9.9 Follow-up pass: SDK / runtime / middleware signatures (A2)
`tools/sdk_sigs.py DECOMP OUT.json` reads the decomp's real library definitions (RVL_SDK, MSL_C, CRI, HBM, the CW
runtime; libclang with each file's own mwcc include paths) and `abi_check.py --platform --defs OUT.json` checks every
game call against the PC platform layer's definitions (swv_rvl, swv_rvl_mem, swv_cri, swv_snd) and, for the rest,
against those. GX/VI/TPL/MTX/KPAD/WPAD go through the graphics bridge, which adapts several of them to the game's own
prototypes (e.g. `GXInitLightDistAttn(obj, fn, dist, bright)`), so they are checked by F's
`tools/gfx_test/sdk_abi_check.py build build-gfx32` instead (`--skip '^(GX|VI|TPL|PSMTX|MTX|VEC|KPAD|WPAD)'`).
All three report 0 (`abi_check` also with `--O0`). Fixed:
- **`__cvt_fp2unsigned(f64)`** (runtime.c takes a double): 29 `(f32)` declarations in 22 files. The no-argument
  calls are all in mwcc-only (`#else`) branches; the PC branches already pass f1.
- **The game's libm wrapper names are shifted** (the decomp named them by file, but the code says otherwise:
  `w_asin.c`'s `asin` is `b __ieee754_atan2`, whose body calls `atan`; `w_atan2.c`'s `atan2` is
  `b __ieee754_fmod`; `w_fmod.c`'s `fmod` is `b __ieee754_log`). Call sites confirm it (`asin(y, sqrt(x*x+z*z))` =
  pitch, `t = atan2(t, period); if (t < 0) t += period` = fmod). On the PC the host libm would compute the wrong
  function, so the game's **`asin(a, b)` calls are `atan2(a, b)` and its `atan2(a, b)` calls are `fmod(a, b)`** with
  `f64` prototypes: 67 lines in 32 files + 3 cast calls (`text_801353AC.c`, `text_8005F7B0.c`); A's earlier
  `f64 atan2(f64, f64)` declarations for the game's `atan2` got a `fmod` one next to them. `acos` and `pow`/`sqrt`
  (`(f32)` prototypes: 3 + 1 fixed) are what they say.
- `OSSleepTicks(0, t)` split-u64 calls in `text_801F11C8.cpp` (3 calls + the `(s32, s32)` prototype).
- GX (F's list, checked against the asm; 13 sites, `sdk_abi_check` 13 -> 0): colours passed by pointer where the bridge
  takes `GXColor` by value: `pc_compat.h` `swv_gxcolor` + `swv_gxcolor_mem(p)` (bytes the game filled) and
  `swv_gxcolor_be(v)` (a colour held as the integer 0xRRGGBBAA, e.g. `lbl_8056FBE8 = 0x40000000`, whose LE memory
  bytes are reversed): `GXSetCopyClear` (WdcError_Check), `GXSetTevColor` (homebutton.cpp: also the alpha byte store
  `((u8*)&color)[3]` -> `(color & ~0xFF) | a`; text_803926FC.c), `GXSetTevKColor` x3 (IzFrame_Begin),
  `GXInitLightColor` x4 (HyLoadLights). `GXInitTexObjLOD` in `WdcError_InitTexObj`/`SysStrap_InitTexObj`:
  (obj, min, mag, min_lod f1, max_lod f2, bias f3, bias_clamp r6 = 0, edge_lod r7, aniso r8) in the definition's order.
- HTX converter byte order (`text_80398158.c`, the fix proposed in `docs/gfx_bridge.md` applied, TARGET_PC): RGBA8 load/store,
  RGB5A3 and 16-bit CLUT stores big-endian.
- Sound (S): the 12 nw4r::snd TUs that `swv_snd` replaces are excluded from `swv_game` (`SWV_GAME_EXCLUDED_TUS` in
  `cmake/game.cmake`; llvm-nm: the 21 symbols the rest of the game took from them are all exported by
  `libswv_snd.a`, no duplicate definitions); `GnkMsManager_LoadGroup` passes the group id to `IsLoadedGroup`
  (r4, asm); `GnkMsSetSoundVolume[Now]` / `GnkMsManager_SetSoundVolume[Now]` forward the volume (f1) to
  `SetVolume__...Ffi(sound, frames, volume)` as `snd_nw4r_api.h` declares it.
- Unresolved symbols after this pass: 365 (nw4r 32, all from swv_snd; `swv_wgp_*` counted under GX).

## Appendix: per-site semantic fixes (helper reports, condensed; line numbers as reported)

### Round 1, batch 0

Batch 0: 39 OK. Semantic: AbkDelete(void)->(void*) in 8002F87C:67/105,80036588:99/157,80043C04:35/74,80046BC0:98/139,80048D20:87/134,80050900:72/135,8005B918:91/155,8005D16C:79/142. 800147A0:432/435 GnkPadClient_RecordFrame(arg0). 80024D4C:492/497/812 IzKeyCurve_Eval/IzStdMemcpy protos. 80063CA8:194-209 PPC va_list struct -> native. 8006A228 MrsCore_ctor/MrsFlagLogView_ctor forward parent r4 to GnkTask_ctor2. 800A2FC0: ScrFlag_Save*/Load*/Get*SaveSize/CheckSaveData were void tail-calls whose s32 result callers use -> return it; ScrSystem_GetBinaryName/Signature forward r4 + return; GnuFileCache_FindEntry/RemoveRequest pass arg0/arg1; GnuCcol_SelectGroup(arg0,u32 group); CipherStore_GetCount(&f34,arg1); IzMemCopy proto. 800A8DE0:290 CipherValue_Init(arg0); :405 CipherStore_GetCount pass-through. 800D4234:430/538 McSave(GnkGetBufferHeap()). dtorThunks forward arg1: 800F1EBC:117, 8013E184:549/559, 80195B7C:152. SlgUnit_ctor(arg0): 80119E18:367, 8013A74C:118, 8013E184:355. 801228C0:433 SlgUnitSubaru_OnMessage pass-through; :1326 thunk arg1. 8013FA10:437 SlgUnitAhab_Phase3Pre(arg0); :461 SlgUnit_OnMessage(arg0,arg1). 8036E288:286 HyPrim_BeginPacket(a0,a1) returns NewPacket. 8039F67C:19/126 IzAtan2Idx(f32,f32) (float promotion). 803AEA3C IzHslElement_AddChild returns child. 803B1DF0 MlSfdControl_Pause sw (coordinator). 801CDD3C:41/122 HyEnv_CommitAttr(void*). 801CCFB4/801CD6E4 fn_801C113C(void*).
Xform workaround: pragma cplusplus inside functions: 80144264 SlgGridDistCalc_Run, 803AEA3C IzHslElement_dtor, 800A2FC0 ScrHandle_ExecInstruction/ScrProcess_ctor/fn_800A73C4: guarded pragma before fn + extern "C" on def.
Needed elsewhere: 8039E270:429 IzStdMemcpy(void){memcpy();} -> (d,s,n); 8039DF18:63 IzAtan2Idx asin()->atan2; 80017464:215 GnkTask_ctor2 IzTask_ctor2(arg0,parent); 80213264:444/508 ScrFlag_GetGameSaveSize()/GetSystemSaveSize() need ScrFlag* (r3 prob ScrFlag_Get()).
Risky: byteswaps 8035DB80:200, 80024D4C:~585 abda_swap32s, 800A2FC0 ~3280 GnuCcol_Setup in-place swap via __lwbrx (incl f32), ~3460-3500 GnuChunk sizes; 80144264. C++ delete (GnkTaskV*)p in former C fns: 80144264, 803AEA3C, 800A2FC0 ScrProcess_ctor/ScrHandle_CreateChild -> needs CW vtable dtor. 8017A33C:103/113 Variant_ctor/dtor declared as data arrays. Tentative defs u8 X_vtbl[]; -> using -fcommon.

### Round 1, batch 1

Batch 1: 39 OK. Extra parens from PC_CAST(T)(expr) at 80165764:639/641, 801B5E54:284, 80382E3C:432 (CW sees (expr)).
Semantic: 800067A0 fn_80007BA4(s32) forwards; AbkControl_ctor GnkTask_ctor2(arg0,arg1), AbkHeapInit(GnkGetEffectHeap()), AbkActionFactory_ctor/AbkLightServer_ctor/AbkSetLightServer(var_r3); GetOutputMode(GetInstance()). gnk_ms_manager IzAfsPartitionLoadNw(o), LoadState(arg0+0x3CC,arg1). 8001E134 AbkData_HasChunk/GetChunkId pass r4 + return u32. AbkDelete(void*) in 9 Abk files. AbkAction{204,61,28,26,44,603}_ctor -> AbkAction_ctor(arg0..arg3). atan2 (f32,f32)->(f64,f64) 8002EFBC,800447F0,8005A500. 80049324 IzFtoU(GetLocalTime()). Float args: 80041AA0 IzVec_Lerp proto; 800447F0 IzVec3i_Lerp(...,AbkCalcEase()); 8005A500 IzVec_Lerp(...,AbkCalcEase()); 8005DF04 IzVec_Scale(...,IzSinIdx()). 80071708 MrsMessage_Release(arg0). 800850CC MrsScene_CountActivePlanes(MrsGetUnit(0x105)), MrsBgm_GetPlayingBGM(MrsGetUnit(0x120)), MrsPad_Is*(u64 mask from __shl2i in r3:r4), GnkDelete(arg0). 800AA45C GnuCod_SetBaseMatrix(arg0,arg1). 800C0510 GnuWipeLine_ctor forwards 4. 5-arg ctor forwarding: 800FD364, 80108338, 8010EEB8, 8010C708, 801341DC, 8013CCF0, 80193AF0 (SlgUnitStateEndTurn_ctor). Thunks arg1: 80108338, 8010EEB8, 801341DC, 8010C708, 8013CCF0, 80193AF0. Others: 801341DC SlgUnit_SlotB4(arg0,arg1), SlgUnitStateLockon_Slot5C(arg0); 8010C708 StateAtkSpecial_ctor/Phase1Pre(arg0), Slot4C(arg0); 8013CCF0 SlgUnit_OnMessage(arg0,arg1); 80193AF0 Phase4Pre(arg0); 8015EFD8 SlgArmsSimpleWindow_ctor 3 args, UpdateTargets->SetTargets; 80373770 IzChunk_GetMagic(IzChunk_GetData(arg2)); 8039E270 IzMtx_Copy(arg0,arg1) x5, IzMtx_Identity(arg0)->PSMTXIdentity, IzMtx_SetIdentity(arg0). 80165764 OSSleepTicks((s64)x). 80366F68 30 IzDbgPrint calls reordered to (f32 x, f32 y, fmt, ...) per def 8039F0B8:37. 802A2530 nw4r SoundArchive wrappers forward r4/r5 + return; OSInitMutex(arg0); libc protos. Linkage: gHyDisplay (80372610), gSlgMain (80165764) extern "C".
Elsewhere: 8014233C:546 SlgGrid_FindFreePos def has 10 ints + f32 angle but real 6 ints + f32 -> angle slot wrong on PC. 80381440:115 IzFtoU(void) -> u32(f32). 801A21C8:57 fn_8000798C(). IzDbgPrint fmt-first decls in 801D0128:452, 800ADB50:34. SlgArmsBase_ctor(arg0) 1 arg (real 3) in 80147DFC, 8015D690, 8016678C, 80161938, 801499A8. V4_Scale casts IzVec_Scale to struct-returning fn type (801B0EA0:318, 801BAF78:149, 801CCFB4, 801CC8E8, 801C8D28, 801978CC, 801BC2B8, 801CD6E4): i386 sret callee pops hidden ptr -> stack off by 4.
Risky: C++ CW-layout virtual structs VFileSys/VStream3BF0/VRequest3BF0 802A2530:48-89, InitHeap726DC 80372610. Bitfields 800AED0C:156-161, 80366F68:51. u64 as u32 w[2] (w[0]=high) 80372610:210/310. RSAR reader 802A2530 reads BE data natively. 800E0908:41-50 FIFO; 80366F68:543 0xCC000000.

### Round 1, batch 2

Batch 2: 40 files OK. Semantic: 80061188 CollHit* wrappers pass-through 4 args; CollHitLineMesh/LineCapsule/MeshCapsule/CapsuleSphere pass r5/r6; CollMeshHitCallback fn decl. 80066FA4 GnkDebugLight_GetLight(arg0,arg1) x6. 800B3FA8:378 GnuValue_NotEquals pass-through. 800B8F94 GnuTextParts_RemoveBuf(arg0,arg1). 800D7E74 McSave(GnkGetBufferHeap()). SlgUnit derived ctors forward 5 params (801006E8,801045C4,801078EC,801156CC,8011D700,801353AC,8013B4D8). Thunks forward arg1 (IwaCan_OnMessageThunk, Kusakage2004_dtorThunk, ...StateLockon_dtorThunk, Ukikumo4006_dtorThunk/_OnMessageThunk, Char20003_dtorThunk). 801353AC GeneStateGenerate* pass chain; charThink(arg0). 8019F928 IzMtx_Identity(HyEnv_GetMatrix(env)). 801E0474 SetFrame(part, HySprite_GetAnimEndOf()) f32 ret; SetFrame(p->f98, 0.0f). 801E234C sp8 -> f32[4] (16-byte out param overflowed 4-byte slot). 801078EC IzTask_Phase2Pre(0).
Risky: PMF tables (CW 12-byte PMF vs Itanium 8): 80061188 ~565-700, 80092DF0 ~753, 800D7E74:100/323/349 (struct member Pmf f34 changes layout), 8007BEA0:104. 800F2FF8:744 / 801180C4:655 pass (s32)gSlgWork->f64 without & (possible decomp bug).
Follow-ups: SlgUnit_ctor forwarding elsewhere; SlgUnitStateBase_ctor 5 args via 1-arg cast (text_80194B70:79); stub defs with (void): IzMtx_SetIdentity, IzStdMemcpy (8039E270), IzFtoU (80381440), IzTask_Phase2Pre.
pc_xform: nested comment fixed (now //); pragmas inside function bodies emit braces inside function (worked around in 801353AC ~633, 80092DF0 ~753, 8029F370:223 with TARGET_PC branches).

### Round 1, batch 3

Batch 3: 40 OK. AbkAction_ctor(arg0..3): 80031164:~116, 80034410:163/270, 800374D8:139, 80043F84:173/391, 80044F64:62, 8004989C:153, 80054184:174, 80057B30:126, 8005E3B4:131. SlgUnit_ctor 5-arg: 800F2BCC, 80102CBC, 8010F954, 801125B8, 80128778 (Tn2God, Tenkafubu, Taiga), 8013E738 QuickSand, 80111B10 Tn2Tail. State ctors 5-arg: 800F2BCC Char500StateMove, 80111B10 Tn2Tail Lockon/AtkNormal, 80128778 Taiga AtkNormal(2)/AtkSpecial, 801125B8 TenkafubuStateDestroy, 80189FE0 StateAtkCoop, 80195D74 StateBase. Thunks arg1: 801474CC, 80111B10, 8013E738 x3, 80195D74, 801BC2B8, 8018C9F0, 801963BC. Kill/Phase wrappers: 80128778, 801125B8, 80195D74, 8018C9F0, 801963BC. Forwarders: 800C7EB0 SysCaution_Phase3Pre, 800374D8 AbkAction100_CalcExit, 80034410 AbkAction620_OnMessage, 80057B30:212 fn_80058134, 8007E81C MrsRender_Release, 80111B10 Tn2Tail_SlotB4/Phase1Pre, 801BC2B8 OnMsg3, 80388D7C IzMesh_SubmitThunk / IzModel_BeginDraw->IzLight_SetViewMtx(arg0), 803A36C0 IzVu_EndStrip/ProcessVertex, 8037A490 IzFileBase_Fail, 801EE264 AmvEvent_ctor->GnkTask_ctor2(arg0,arg1), 800BF600 GnuWipeCircle_ctor 4 args, GetThinkCost thunks 8010F954/801125B8/8013E738. 801A21C8 fn_801A21C8/SlgGetTrust return tail result; 801BD224:305. 8039FE3C IzGfx_Init->IzVideo_Init(3 args), IzMtx_BillboardXZ(arg0,arg1), OSInitFont(gIzDbgFontHeader). Floats: IzVec_Lerp(...,AbkCalcEase()) 800374D8/80043F84/80047CB0/8004989C; IzFtoU 800374D8:~700/707, 8004989C:346/347; 80128778 ~1789 IzFRand(f) (pointer first); 800E8938 AbkPlayer_ctor(p,1.0f) x2; 80189FE0 fn_8018C6A8() x3. Struct returns -> out ptr: 801BC2B8 V4_Add/Scale/Sub, 80195D74 V4_Sub, 801BD224 fn_801BD908, 80189FE0:~922 HyVecToAnglesV. 800C7EB0/8007E81C IzMtx_Identity(HyEnv_GetMatrix(p)). 80398158 IzStdMemcpyStore r3-r5. 8008EE00 __va_arg -> va_arg.
Remaining: 80192BB8:187 SlgUnitStateDestroy_ctor, 8018D934:276 SlgUnitStateAtkSpecial_ctor, 8013FA10:382 SlgUnitAhab_ctor; 8000B448:18 SlgSeq_Create(). Risky: 80388D7C:1358-1370,1454-1469 FIFO; bus clock 800AC25C:256/512, 80189FE0:~1341, 8018F848:362-369; 80398158:~815-826 texture tiling byte order; 800E8938:91 bitfield.

### Round 1, batch 4

Batch 4: 40 OK (8014EDB0, 801B7410 needed xform brace-depth deferral, implemented).
Semantic: AbkAction*_ctor -> AbkAction_ctor(arg0..arg3) in 80028B0C,8002FB00,8003FA48,80045810,80047A64,8004B040,80059E94,8005F7B0,8002CD30; 80047824:79 AbkAction42_ctor 4 params. Thunks forward: 8003FA48 fn_80040420->IzVec_Length(r3), fn_80041558->IzVec_Sub(r3-r5), fn_8004157C->IzVec_Cross(r3-r5); 800B1700:828 GnuNand_EndAccess(arg0); 80104E44 Kill x2 r3, Thinker_GetThinkCost/IsThinkEnabled r3/r4, OnMessageThunk r4; 8010B43C GetThinkCost; dtor/msg thunks arg1: 800F0E94, 8012B734, 80133BF4 x2, 8014EDB0 x2. SlgUnit_ctor 5-arg forwarding: 80102848,80104E44,8010B43C,8011B450,8012B734,80133BF4,8013DED0,800F0E94. StateAtkNormal_ctor()/AtkSpecial/Destroy ctor() calls now pass args. 8010B43C:730 Phase1Pre(arg0); 8011B450:475 SlgUnit_Slot60(arg0). 80363E1C HyFont_ParseAsciiHeader(arg0,arg1), HyGlyphCache_NextFrame(HyFont_Get()). 80082D1C:342 IzMtx_Identity(HyEnv_GetMatrix(env)). 800ED830:140 LettersToBytes r5. 80168DAC SlgGameInfo_Release(arg0), fn_80169C08(arg0). 801B7410:669 fn_801B7A40(arg0,arg1). 8017EEB0:432/~667 fn_801C113C(...). 801F0B34 AmvGetPlaceIndex(arg0) x3. 801F99C4 AmvConductor_GetMapType/GetAreaID/AmvCTron_Load/Unload(MrsGetUnit()), IsLoaded(p), GnkDelete(arg0). GnkTask_ctor2(arg0,r4): 801D73BC:62, 80163DF0:98, 801A27D4. 80079480 MrsPalette_ctor void (r3 = this), GnuParts_SetParent 2 args. 801E4380:2623/2626 IzVec_Copy extra arg. 803926FC IzStdMemcpy proto. 8039DF18 IzAtan2Idx(f32 y,f32 x)->atan2. IzFtoU(f32): 80045810, 8005BF7C, 8002FB00. atan2(f64,f64): 8002FB00:221, 8005F7B0:120. 801B7410 struct-return of IzVec_Add/HyVecToAnglesV -> explicit out-pointer (575,771,913,1014,1378) (i386 sret ABI).
BE fixes already: 80079480:169 Color8007 bitfield order reversed on PC; :~1193 bitfield done -> f4|=0x8000; 801A27D4:260 bitfield -> mask; 80363E1C:236/242 ((u8*)&table)[i] -> shift; 800B1700:406/632 low word of s64 -> (s32).
Risky: 803926FC:1700-1767 26 FIFO writes; 8014EDB0:~2444, 80198E78:174-175 bus clock; 803926FC:170/1065 f54_b MSB byte alpha; 80363E1C:~774-776,~821 font header manual swaps; 8014EDB0 __lwbrx of constant tags. 80381440:115 IzFtoU(void) needs PC def.

### Round 1, batch 5

Batch 5: 41 OK. Semantic: 8035F2E4 HyMotion_CalcNode 5th f32 param (f1) + r6 passed to IzMotion_EvalNode. 8000B5C4:1245 SysSaveCalcChecksum(arg0). AbkDelete(void*) protos in 80030978,80043004,800451CC,80048414,8004A7BC,800558BC,800564BC,800582EC,8005FB88. 800558BC fn_80055B7C(arg0). 800BFEDC GnuWipeFade_Prepare forwards arg0 to GnuWipe_NextState. 803A2EE8 IzVu_IsValidPrimSetup(arg0). 80174E00 fn_80175938(coll), SlgCollision_Kill passes arg0. 8029D120 OnUpdateFrameSoundThread(this)->Update. 8013953C KodokuGene OnMessage(arg0,arg1), fn_8013A178(arg0), StateEndTurn_Phase1Pre(arg0), StateEndTurn_ctor 5 args. Thunks forward arg1: 800F0BA0, 800FBF54 x2, 80106484 x4, 80115F28 x5, 8011FEEC, 8012BCAC, 8014EA08, 80174E00 x3, 8010106C, 80132A84 x3, 8013743C, 801913E0, 801978CC, 800F2FF8, 8013953C. Ctor forwarding r4-r7 to SlgUnit_ctor / state base ctors: 800F0BA0, 800F2FF8, 800FBF54, 8010106C, 80106484, 80115F28, 8011FEEC, 8012BCAC, 80132A84, 8013743C, 8013953C, 8014EA08, 801978CC, 801913E0.
Remaining elsewhere: SlgUnitStateEndTurn_ctor (80193AF0), StateDestroy_ctor (80192BB8), StateAtkSpecial_ctor (8018D934), StateGenerate_ctor (80194B70), SlgArmsProtectsHelpMeBase_ctor (8015D690), SlgUnitChar10008_ctor (8013A74C), SlgUnitEntAx_ctor (800F5190); decls 8013843C:766, 800F2BCC:263; 8011D700:491 SlgUnitStateMove_ctor() now 5 args. 8039E270:59 IzMtx_Identity(void*), :429 IzStdMemcpy.
Risky: data-before-virtual C++ structs: 800F2FF8:231-249 Unk4CC, 8013953C:265 V4, 80213264:122 VSaveManager, 8007CB78:86-118 Base8007E/Node8007E. Shift byteswaps: ABDA_SWAP32 in 80030978,80043004,80048414,8004A7BC,800558BC,800564BC,800582EC,8005FB88; 8007CB78:81 ChunkSwap32,~646,~667; 801682DC:336-346; 801D2668:129 BSWAP32; 80213264:129 swapSaveWord,:431,:495; 803A1100:191-205 SwapU32/SwapS16/SwapU64LocalA, :740-748, IzSwap*Vec4Array, HyModelData_Swap*/HyBspData_Swap* :841-1128; 803A2EE8:34 SwapU16. 801D2668:~840 0x800000F8.

### Round 1, batch 6

Batch 6: 41 OK. Semantic: 8009A154:472/482/514 ScrBinaryList_GetSignature/CheckSignature forward r3/r4 to FindData. dtorThunk/OnMessageThunk arg1 forward: 800F13D0:362, 800FD7E8:637/659, 801AE04C:1171. 8012D81C:189 SlgUnitChar10023_ctor 5 params. 80192420:100 SlgUnitStateCaptainCommand_ctor 5 params; SlgUnitStateBase_Phase3Pre(arg0). 801AE04C:355/652/852 cursor ctors get arg1; :587/629/999/1024 fn_801C113C(result of SlgUnits_FindById). 801C8D28:1056 fn_801C113C(arg0), :1531 SlgGetCharCategory(arg0). 801F3EF4:1106 fn_801F552C forwards arg1. Izumi/8035FB58:353 HyPerfMeter_DrawScale(arg0). Izumi/80361024:1543/1560/1577 HyEnv_Clear2/AddGlareFilter/Clear forward 2/5/2 args; :1951 HyEnv_GetVolumeFlags forwards. 8037D4C8:448/467/486 IzHeapArea_Check(arg0,arg1).
Float/libc: IzFtoU = s32(f64) (b __cvt_fp2unsigned): 80030460:241/253, 80046704:222/234, 8005D6C8:296/307, 80042AF4:251/263 (value left in f1 now passed). game 'asin' symbol is b __ieee754_atan2 called with 2 floats: 8005E9F0:286, 801AE04C:820 -> atan2. 8003C6F8 acos(f32)->f64; 801BE824:1282 floor(f32)->f64; 800BE6E0 strlen; 803AA360 memcpy; 801F3EF4:484/491/498 OSSleepTicks split s64 (0,x) halves -> (s64)x.
Other: 801F3EF4:986/1092 IzVec_Copy extra arg dropped; 801F3EF4:1085 fn_801F54A4 writes 16 bytes into f32[3] -> v[4].
Risky: explicit LE->BE byte swaps `(raw>>24)|...` (SwapU32-style) in 80009D9C,8003C6F8,8005E9F0,8005D6C8,80029178,8005A1D0,80030460,8009A154,80042AF4,80046704,803B0BC0,8004FE04,803AA360,80057188 - wrong on PC if data native LE. 0x800000F8 bus clock reads 80009D9C:865,800BE6E0:82,801B9E38:277/279/588/598,801F3EF4.
Cross-batch: ScrBinaryList_GetSignature(void) decls 80098F00:780, 8009A680:236; 800A2FC0:1183 r4 unknown. IzFtoU(void*,void*,f64) in 80032E5C,8004DA24,8004E940; IzFtoU() in 80030978.

### Round 1, batch 7

Batch 7: 40 OK. Protos: AbkDelete(void*) 8 files; Variant_dtor array->fn 4 files; HyDrawAxisCirclesDefault 6633C; GnkDebugScreen_* 68988; MrsBlink_Get* x5, MrsGrLoader_Release 76DB4; SlgUnits_FindEntryById/SlgUnit_DeleteAbk 1B9B68/1A31F0; SlgEvent_SwapScriptHeader 1836DC; fn_801A64EC 1C5960/1C1D1C; SlgMapSys_CreateKind0Parts 8507C; IzPadServer_DeleteRecord (was array) 7F9D0; IzTask_Phase2Pre DA50. Too few args: 8009D888 ScrCoreCmd_LabelJump/Process pass arg0, GnkDelete(arg0); 800D6868 McSave(GnkGetBufferHeap()); thunks arg1: 800F0508, 800FFD04 x2, 80106F00 x4, 801195C4, 801300FC, 8013DA50 x2, 801407F4, 8014C320, 800FE48C x2, 8013843C, 801180C4, 80125270 x6, slg_event_scr_inst_sys x2, 80179580 x2. Ctor 5-arg forwarding: 800F0508, 800FE48C, 800FFD04, 80106F00, 801180C4, 801195C4, 801300FC, 8013843C, 8013DA50, 801407F4, 80125270; 76DB4 GnkTask_ctor2(arg0,arg1) x2; AbkAction_ctor 4 args: 8002AC78, 800316E0, 8004380C, 80045D64, 80048B28. Kill/Phase2Pre pass arg0: 80106F00, 801180C4, 801195C4, 800FE48C, 80125270. 800FE48C SlgUnit_RestoreMotion(GetHeldUnit()), ThinkCtrl(arg0,arg1); 8013DA50/8013843C SlgUnit_OnMessage(arg0,arg1). 8009A680 ScrHandle_ReadFlag(arg0,temp,arg2,arg3), MrsDebugFlagEditor_UpdateHandle(arg0). 80017464 HyDebugViewer_Create(var_r3), IzTask_ctor/ctor2(arg0,arg1) (GnkTask_ctor/ctor2 now (this,parent)). 801A31F0 SlgUnit_LoadState(arg0,arg1). 801836DC AdvLogWin_ResetLog(MrsGetUnit(0x1003)). 801C5960 OnMsg3/OnMsg8 pass SlgUnitSys*, fn_801C355C(arg0). 801C1D1C SlgUnitSys_IsUnitStaticLoaded(arg0). 80383FE0 IzPose_ApplyNodeLinks(arg3,arg1,arg2), IzGx_ClearEfbIfPass(pass). 801180C4 IzMtx_Identity(HyEnv_GetMatrix()), AtkSpecial_Kill(arg0). 80125270 fn_801C113C(arg0). Float: 8009D888 ScrCoreCmd_Random IzFtoI(IzFRand(IzItoF(v))); 8005C558 IzVec_Lerp proto; 80125270 IzPointSegmentDistance returns f32 (x87). Other: 8000B448 main -> int main(int,char**); 8018507C CW lvalue casts x6; extern "C" static inline -> static inline.
Risky: 8018507C:595 bus clock; 80017464:~262 ABDA_SWAP32 tags; thunk dtors drop return value.

### Round 2, batch 0

R2 batch0: 39 OK. Izumi/80360E08 HyDbgPrint_SetColor/SetSize (s32) forward; HyError proto x3. 8000EEEC SysBportControl_ctor GnkTask_ctor2(arg0,arg1). 800147A0 GnkPadClient_ctor/_ctor2 IzPadClient_ctor(arg0,arg1); fn_80014B64(arg0); GetButtonAxis IzPadClient_GetAxisF(arg0, low word of u64). AbkAction_ctor 4 args: 80024D4C, 800299FC x2, 800416C4, 800451CC, 8004A7BC. 800299FC fn_80022E1C proto. 8004A7BC RandomizeParams(arg0). IzFtoU(f64) 800451CC, 8004A7BC. 8005AC64 IzVec_Lerp(...,t from AbkCalcEase) prototyped. 8006F940 MrsFaceObj_ctor(this,arg1). IzMtx_Identity(HyEnv_GetMatrix()) 80078A28, 800ADB50, 800CC838, 801FB044. 80078A28 MrsRender_Render(MrsGetUnit()). 800E927C AbkPlayer_ctor(p,1.0f). SlgUnit-derived ctors 5 args: 800F0654, 800FBDE4, 80101978, 801143CC, 80116D8C, 8012C514, 8013B974, 80140A2C. State ctors 5 args: 800F0654, 8012C514 x2, 80101978 Recover, 801143CC/80116D8C Destroy, 8019291C Counterattacked (+Kill), 80193EFC ExternOperated. 8012C514 Lockon_Slot5C(arg0). Thinker tail calls 80101978, 801143CC, 8013B974. 8013743C SlgUnit_DisableCollision(arg0), OnMessage(arg0,arg1). 8013B974 fn_801BC04C(arg0) f32. 8014B318 thunks forward arg1 + return. GnkTask_ctor2(arg0,arg1) 801682DC, 801F72B8. 8019E8AC SlgMovie_ctor(this,arg1), GnkMsSetMovieEnv(GnkEnvGetLast()). r3=MrsGetUnit(): 8019FD04 fn_802065C0, 801D0128 AdvCameraPicture_EndCapture, 801F72B8 AmvConductor_Start/IsExit/GetModulePlace, 80209388 AdvWLips_CheckDl. 80209388: 17 `t = ScrReadFlag(a,b)` (Variant struct return via sret) -> ScrReadFlag(&t,a,b) (i386 sret callee-pop drift). 802AB770 fn_802AB7A0(s32,s32) forwards + returns. 80388290 HyModelData_BindBsp(s32*,u8*) returns HyBspData_Bind; IzCurve_EvalChannels proto (2 floats). 80388D7C GX decls. 8039E270 IzStdMemcpy(d,s,n).
Risky: struct-returning decls of void IzVec_* functions (sret) in 801B0EA0, 801BD224, 801AB1EC, 801AE04C, 801BAF78, 801CCFB4, 801C8D28, 801978CC, 801CD6E4, 801BC2B8, 801CC8E8, 801A6BC8, 801AC8C0, 8018D934, 801B7410. 800147A0 u64 overlaid {hi,lo} (BE-specific).

### Round 2, batch 1

R2 batch1: 43 files. Izumi/8035F2E4 HyError proto; :138 HyBase_AllocContainer(this,size); :217/:227 HyModel_Enable/DisableNodeCallback pass r4/r5. GnkTask_ctor2(arg0,arg1): 8000CD24:563, 800160D8:239, 80063CA8:98, 801F0194:89. AbkAction_ctor 4 args: 80030978:122, 80043300:112, 80046BC0:133, 800558BC:100, 8005D6C8:156, 80054184:175 proto. RandomizeParams(arg0) 80046BC0:177, 8005D6C8:205. 8009C45C:278 ScrHandle_ReadFlag r5/r6; ScrInst_WriteFlag thunk forwards r4-r6. IzMtx_Identity(HyEnv_GetMatrix()) 800BF080:170, 800E3D24:526, 801D2668:795. 800CF5F4:270/573 AdvSound_SetBgmVolume(MrsGetUnit(0x100f), f). 800D4234:1106/1114/1123/1167 r3=GetSaveData(). Derived SlgUnit ctors 5-arg: 800F5190:169, 800FAAD8:125, 800FAF68:187, 80104418:93, 8010A540:167, 8012C060:106, 8013FA10:389, 800EF448:366, 8012B42C:118. State ctors 5 args: 800F5190:400/495/630, 801045C4:347/398/450, 8010A540:279, 800FAF68:528, 8018C8FC:32, 80195B7C:80. ThinkCost/IsThinkEnabled (arg0,arg1): 800EF448:814/823, 800F5190:970, 8013FA10:806. OnMessage/Broadcast thunks: 800EF448:933/938, 800F5190:365/1140, 8012B42C:170. 801045C4:367 Lockon_Phase2Pre(arg0). SlgArmsSituation/Tactics_ctor 3 args 80161938:256, 8016678C:220; 8016678C:456/473/490 Phase*(arg0). 80188938:332 IsAreaMoveResLoaded(arg0->f4C) + GetAreaEntry. Kill wrappers 8018C8FC:42, 80195B7C:95. Struct-return V4_Add/Sub/Scale -> out ptr: 801978CC:184, 801BAF78:151, 801CD6E4:110. 8029D120:132 fn_8029D1A0 forwards r4/r5. 8036E288:477/482 HyPrim_AddBatchVertex(Mtx) (s32,f32x5)/(s32,s32,f32x5); :488 HyPrim_AddBatchSprite reorders (f32x9,s32x3) per callers (x86 stack order != PPC reg assignment); :784 HyScreen_IsSphereVisible(arg0, mtx, centre, f32 radius) (def had (HyScreen*, f32) - radius read from wrong slot). 8036F634:196/201 pass weight/blend f1/f2. 80398158:366 IzClutInfo_InitFromPs2 forwards r5. IzFtoU(f64) 80030978:230/237, 80046BC0:248/254.
Remaining elsewhere: struct-return V4_* casts in 801CCFB4, 801CC8E8, 801C8D28, 801B0EA0:318.

### Round 2, batch 2

R2 batch2: all OK. Izumi/8035FB58:386 __cvt_ull_flt() -> (f32)IzGetTimerClock() (u64 in r3:r4). gnk_ms_manager:1142 GnkTask_ctor2(arg0,arg1). 80010514:265 fn_8037C1B8(fn_8000D6C8()), :363 IzFileServer_Unassign(arg0), :387 GnkTask_ctor2. 80015480:192 GnkPermanence_ctor(this,arg1). AbkAction_ctor 4 args: 8002F87C:102, 80042AF4:119, 80046704:125, 80048D20:123, 8005D16C:128, 8005FB88:109. RandomizeParams(arg0) 80046704:166, 8005D16C:177. IzFtoU(f64) 80048D20:256/257, 8005D16C:275/282. 800988B0:81 MrsTextObj_ctor(this,arg1). 80098F00:331 GnkDelete(arg0), :340 ScrMesMark_ClearEntry(arg0,arg1), :434 GetEnd(arg0). 8009A680:258 GnkTask_ctor2, :580 IzMtx_Identity(HyEnv_GetMatrix()). 800B8218:193 HySprite_SetAnim(f48,arg1). 800DA24C:689 IzMtx_Identity(...). SlgUnit derived ctors 5 args: 800F1AC0:70, 800F6F60:226, 800F92E0:408, 80108880:222, 8011F83C:146, 8013A974:157. 800F2FF8:416 SlgUnitEnt_Phase3Pre(arg0), :1039 BeginTurn_Phase1Pre(arg0). State ctors 5-arg: 800F6F60:454/511/587, 800F92E0:597/769/902 + Recover, 801006E8:372, 8011B450:512, 8011F83C:292, 80108880:341. ThinkCtrl tail calls: 800F92E0:975 EvaluateTarget(arg0..2), 80108880:921, 8013A974:471 GetThinkCost. 8014796C:95 SlgArmsAcrobata_ctor(this,arg1). 80147DFC:163 AreaCorDiagram_ctor 3 args, :207/217/229/236/243 pass arg0. 801558B4:306/333 Phase3Pre/Post(arg0). 80175DA4:185 IzLineIsParallel(arg0,arg1). Kill/thunks: 80194B70:103/162, 80194D98:129, 80199648:142/156/388 (Recover_ctor 5 args), 80199E2C:74/83/95/106 (Stay_ctor 5 args, fn_801C0CC0(arg0->f4C)). 801AB1EC:966 IzVec_Copy(&q,arg1). 801CC8E8:109 V4_Add/Scale/Sub out ptr. 801D6E34:51 GnkTask_ctor2(arg0,owner). 801FF814:331 AdvFace_PrintStatus(this,arg1). 802A6A80:26/35 nw4r thunks forward + return. 8038D268:355 HyModelData_Destroy(arg0). 803926FC GX protos. 8039FE3C:513 fn_80383F70 decl.
Caused: SlgUnitStateRecover_ctor 5 args, 80101978:378 passes 1. Risky: 803767F0:384 IzLineIsParallel void but result used; sret V4_* in 801BAF78, 801CCFB4, 801C8D28, 801978CC, 801CD6E4, 801BC2B8:145, 801B0EA0:318; IzFtoU(f32) decls 80045D64, 8002FB00, 8005BF7C, 8004989C, 80045810, 800374D8. fn_802A6A90 references CW-mangled detail_SetupSound__... symbol (C++ owner Itanium-mangled).

### Round 2, batch 3

R2 batch3: 40 OK. 8000B5C4 GnuNand_IsBusy(GnuNand_Get()); SysSaveLoadBase_Phase1Pre(arg0)->RunCmd. 8001595C GnkRootTask_ctor GnkTask_ctor(arg0,arg1). AbkAction_ctor 4 args: 8002AEFC x2, 80030460, 80043004, 8004FE04, 800564BC, 800582EC. 80045D64 IzFtoU(GetLocalTime(arg0)), IzFtoU(other->f30). 800564BC fn_80056CC4(arg0). 800582EC IzMtx_Inverse(arg0->f114,arg1), CalcExit(arg0)->FreeWork. 80061188 CollSetPositionMesh(arg0,arg1)->IzMtx_SetTrans. 800822E8 GnuWipeManager_StartOut(Get()), SetSpeed(.., MrsGetFadeSpeed() f32). 8009A154 ScrBinaryList_ctor(arg0,arg1). 800A2FC0 ScrFlag_InitMesMark/GetMesMark (returns s32), ScrSystem_AddBinary/ReleaseBinary/UnregisterModule forward. 800B8F94 GnuText_RemoveBuf(arg0,arg1). 800DF8CC fn_80169F08(SysGameInfo_GetData()). 800F1BF4/800F1EBC DoukokuG/H ctors 5 args, OnMessage(arg0,arg1). 8010106C GetThinkCost. 801078EC Kusakage2004 state ctors 5 args. 8011A4D4 SlgUnitShot_ctor GnkTask_ctor2(arg0,arg1), SlgUnit_GetFieldData(arg0->f48). 801228C0 Subaru + 4 state ctors 5 args, Phase2Pre(arg0) x2. 80125270 StateMove_Phase1Pre(arg0). 8013A74C Char10008_ctor 5 args, OnMessage. 8013E184 Char20032 ctors, OnMessage, StateDestroy_Kill. 8014EA08 Phase2Pre(arg0). 801550FC GnkTask_ctor2, IzMtx_Identity(HyEnv_GetMatrix()). 80174E00 SlgCollision_ctor GnkTask_ctor2; AddObject/RemoveObject forward r4, AddObject returns. 80187714 SlgMapCollision_Load(arg0,arg1)->GnuCcol_Setup. 80192BB8 Destroy_Phase4Pre(arg0), dtor_thunk arg1, SlgUnitStateDestroy_ctor 5 args. 80195064 SlgUnitStateHelpMe_ctor 5 args. 801B447C SlgGrid_FindFreePos 11 args (f32 slot). 801CCFB4 V4_Add/Sub/Scale out ptr. 801E234C AmvCamera_ctor GnkTask_ctor2. 80200D74 MrsResObjFactory_ctor(GnkNew()). 80213264 ScrFlag_GetGameSaveSize/GetSystemSaveSize(ScrFlag_Get()). 8036A5C0 HyAlloc(HyPose_GetSize(arg0->f40)), HyObject_UpdatePose(arg0) x3. 8039099C IzCurve_EvalChannels proto. 8039759C HySprData_SwapData(IzChunk_GetData()). 803A1100 DCInvalidateRange proto.
Follow-ups: SlgUnitStateDestroy_ctor 1 arg in 80133BF4:287, 8013B4D8:236. HyPose_GetSize (8036F634:131) void on PC but tail-returns IzPose_CalcSize. IzFtoU decl types inconsistent. struct-return casts in 801BD224, 801BAF78, 801C8D28, 801CC8E8, 80195D74, 801CD6E4, 801978CC, 801B7410, 801BC2B8.

### Round 2, batch 4

R2 batch4: 40 OK. Izumi/8035DB80 HySetNodeCallback(arg0) forwards. Izumi/8035E494 HyError proto; HyCamera_SetUp(this,arg1)->IzVec_Copy; GetViewMatrixPtr UpdateMatrix(arg0); ApplyMotion/ApplyMotionMatrix pass frame (f1 from GetFrame). Izumi/8035EFEC protos; HyColl_SetFirstHitOnly/SetBackfaceCull/SetMargin(f32)/fn_8035F1A0 thunks forward; IsFirstHitOnly/GetBackfaceCull return. 8000F1B0 GnkTask_ctor2(arg0,arg1). AbkAction_ctor 4 args: 80029178, 80041D64, 80048414, 80055D68, 80057188 x2, 8005F184. 80055D68/80057188 fn_800560E0/fn_80057884(arg0). 80080D2C MrsShakeEntry_Restore(arg0). 800ADEE0, 800EAD3C AbkPlayer_ctor(p,1.0f). 800D7E74 AdvSuspend_LoadGame(GetAdvGameWork()). 800F13D0 DoukokuE ctors 5 args. 800F2020 DoukokuI ctors, OnMessage(arg0,arg1), Slot64(arg0), StateBase_Kill(arg0), SlotB4(arg0,arg1), StateMove/AtkNormal/Destroy ctors 5 args. 800FBF54 Garan1007StateDestroy_Kill(arg0). 80106484 Lockon_Phase2Pre(arg0), AtkNormal_Kill(arg0). 80115F28 OnMessage(arg0,arg1), Ukikumo4017StateDestroy_Kill. 80119E18 Ukikumo4003 ctors 5 args. 80132168 Char10001 ctors, Lockon_Slot5C(arg0). 80137D1C SlgUnitHell_ctor 5 args, GetThinkCost. GnkTask_ctor2(arg0,arg1): 8014233C, 8016F164, 801F3EF4, 801FC3FC, 801FE5A8 (AdvDebug_ctor(this,arg1)). 801FE5A8 MrsUnitManager_PrintStatus(MrsUnitManager_Get()), GnkFileChangeDisk(GnuValue_GetInt()), LdEbgPrintDebug(GnuValue_GetInt()). 80153758/8015D690 SlgArmsBase_Phase3Pre/Post(arg0); SlgArmsProtectsHelpMeBase_ctor (T*,s32x4); SlgArmsProtects_ctor (T*,s32,s32). 801929E8 SlgUnitStateDamage_ctor 5 args, thunk r4. 80193FC0 Phase4Pre(arg0). 801A60F4 SlgGrid_FindFreePos 7-param proto put f32 angle in arg6 slot on x86 -> 11-param call with zeros. 801B2EB4 IzMtx_Copy/Concat protos. 801C8D28 V4_Add/Scale/Sub out ptr. 801D1C10 fn_802065C0(MrsGetUnit(0x1000)). 801F3EF4 IzVec_Scale(arg1,arg1,f). 803698A0 HyLightMotionData_Eval(...,frame). 8039593C IzCurve_EvalChannels proto (2 f32). 80399D0C/8039F0B8 GX protos.
Caused: SlgUnitStateDamage_ctor 5 args; 8011D700:421 GeminiStateDamage passes 1. Risky: ~21 struct-return casts `(struct X (*)(...))` in 16 files (sret callee-pop drift); 801B447C:212/239 SlgGrid_FindFreePos 7-param proto bug; s16 GetThinkCost return extension.

### Round 2, batch 5

R2 batch5: 83 sites/40 files fixed. 80009D9C:403/412 GnkMsSetAdxList(SysReservedGetAddr(3/4)); :926/974 AbkPlayer_ctor(AbkNew(),1.0f). 8000D224:705 GnkTask_ctor2(arg0,arg1). 800117D0:375 PrepareReset(GetInstance()); WPADControlMotor/AIRegisterDMACallback protos. 80016F70:126 IzMemSetDefaultHeap(GnkGetMainHeap()). 800171F8 IzMemSetDebugFlags etc protos. AbkAction_ctor 4 args: 80036588:149, 80043C04:68, 8004A2A4:112, 8005A1D0:124, 8005E9F0:106. 8004A2A4:154 RandomizeParams(arg0). 8005C558:354 IzFtoU(GetLocalTime(arg0)). 8005E9F0:300 IzMtx_Inverse(sp80,arg1). 8006A228:471 MrsUnitManager_Create(arg0). 800A8DE0:145 CipherValue_SetRaw(arg0,arg1)->Cipher_Encode. 800C1374:318, 800EB9F4:200 AbkPlayer_ctor(p,1.0f); 800E728C:204, 800EB9F4:319 IzMtx_Identity(HyEnv_GetMatrix()). 800F7F44 EntHead ctor forwarding (410,636,747,827). 5-arg ctors: 800FBB48:81, 800FD7E8:240/337, 80111190:186, 801308FC:305, 8012D81C:257, 8011D700:491/513/552, 801308FC:986. 8011D700:411/485/502/962 pass arg0. SlgUnit_OnMessage(arg0,arg1): 80111190:285, 801156CC:143, 8012DE60:623. GetThinkCost(arg0,arg1): 8012DE60:1382, 801308FC:1078. 801499A8:246 thunk r4, :258 SlgArmsAreaView_ctor 3 args. 80165764:235, 801F11C8:264 GnkTask_ctor2(arg0,arg1). 8018D934:638 Phase4Pre(arg0), :1108 thunk. 80192420:134 CaptainCommand_Kill(arg0). 8019A0C4:118 thunk. 8019AFF0:137/150 AbkLightServer_Push/Pop(AbkGetLightServer()). 801AE04C:457/461/953/958 struct-return -> out ptr casts. 801BE204:191 thunk; SlgUnitStateBase_RequestState forwards r4-r7+f1. 801CE104:485 GnuChunkDecoder_GetSize(self). 802A7840:60/71 Init/Setup(GetInstance()). 8036FAFC:148 HySprite_ctor(arg0,s32), :301 FindNode returns, :306 GetNodeCount returns. 80381440:45 IzStrCmp returns strcmp, :117 IzFtoU(f64), IzStrLen/IzStrCpy return. 803866D0:149-184 GX protos. 8039ADDC:22 IzF32ToU32(f32).
Cross-file: IzFtoU f32 vs f64 inconsistent (f32 decls: 80045D64,80049324,8002FB00,8004989C,8005BF7C,8009A680,800374D8,80045810,gnk_ms_manager,Izumi/80361024,Izumi/8035FB58); 3-arg IzFtoU(obj,other,f) forms in 8004DA24,8004E940,80032E5C,80034B20,8004EE54,8004DFDC,80030978,8005B918,80046BC0,8004A7BC,8005D16C,800451CC,80048D20. MrsUnitManager_Create (80095508:331) void but result stored in 8006A228. SlgArmsAreaCorDiagram_Procedure_thunk maybe.

### Round 3, batch 0

R3 batch0: Izumi/8035FB58:413 HyPerfMeter_GetElapsed IzFtoU u32(f64); GetElapsed returns u32. 8002CD30:155 fn_8002EAE4(lo,hi) stale obj dropped (6 sites). 80046BC0:354 IzVec_Scale(...,IzSinIdx()). AbkAction_ctor 4 args: 8004C55C:100, 8004DA24:127, 8004E940:129. 8004DA24:80/240 fn_80023768 order. 8005FFA0:157/200 fn_8036B2B4 extras dropped. 8009802C:112 MrsSpriteObj_ctor(this,arg1). 800BE6E0:58 GnuWipeTexture_ctor 4 args. 800C015C:75 GnuWipeColorFade_ctor 4 args; :103 Prepare(arg0)->NextState. 800D4234:235/472 SysAfterEnding/SysAfterLongday_ctor (this,arg1). 800E2E9C:65/392/443 MrsPad_IsTrigger(0x200020ULL). 800EC200:234/237/818 GetDigitCount(GetDataSize(arg0)). 801353AC:901 FindFreePos padded. 8014233C:894/896 SlgCollisionObj_AddToCell/RemoveFromCell(arg1,e). 8014EDB0 SlgArmsSprite_SetAction 11 decls + 11 calls reordered. 8018F848:242 StateAtkUnion_ctor, 80193FC0:218 StateFriendCounter_ctor 5 args. 801AB1EC:834 IzFAbs(IzVecDistance()). 801BD224:878 SlgSound_Play order per asm. 801C1D1C:1118/1149 SlgGarden_Release(s32, 0). 8037E0B4:584 IzKeyCurve_EaseTime(f,f,f) words dropped.

### Round 3, batch 1

R3 batch1: Izumi/8035DB80:385/400 HySetDefaultTexWrap64((s64)mode) (s64 param, r3:r4); :363 fn_8039D30C f64 proto. Izumi/80361024:2044/2096-2104 IzFtoU u32(f64) + casts. 80028CB8:222 AbkAction625 AbkAction_ctor 4 args. 80032E5C:405/415 HyObject_SetFrame/SetMorphFrame(obj,f32) stale r4 dropped. 80036588:350 IzMtx_Inverse(m,arg1). 8003FA48:537 RANGE macro fn_800415F4(lo,hi) stale arg0 dropped (25 sites). 8004B64C:53/193 fn_80023768 (mode,value,min,max) reordered. 8005F184:269/307 fn_8036B2B4 extra word+float dropped. MrsPad_IsTrigger(u64) from (0,x) split: 80095DDC:79/104, 800E728C:73/450/505, 801DEE7C:137/173/175/181. 80097850:115 MrsEffectObj_ctor(this,arg1). 800E57D4:87 LdEbg_ctor, 800E728C:147 LdPhotoViewer_ctor (this,arg1)->LdViewerBase_ctor. 800EF448:593, 8013CCF0:438 SlgGrid_FindFreePos full shape. 801228C0:789 AtkNormal2_Phase1Pre(arg0); :1206 AtkSpecial_ctor 5 args. 80156ED0:299/467/476 fn_8015A0F0 reordered (self,s32,s32,f32). 80194B70:95 SlgUnitStateGenerate_ctor 5 args. 801AC8C0:664 SlgFreeCursor_ctor(this,arg1); :610/1050 Phase3Pre(arg0). 801CDD3C:131/137 IzColor_Lerp(0, c, f) order. 8036A5C0:1364/1366 HyPose_CalcMotionBlend/CalcLocalMotionBlend interleaving fixed per asm. 803815AC:72 IzfsFile_ctor(this,a1,a2)->IzFileBase_ctor.
Caused: SlgUnitStateGenerate_ctor 5 args: 80116D8C, 801180C4, 8010F954 still 1 arg.

### Round 3, batch 2

R3 batch2: 58+3 sites. 80034B20:515/527 fn_8038C79C stale gHyCurrentEnv dropped (f32x3). 80048414:234 IzVec_Lerp proto (t promoted). 8004A2A4:213/222 IzFtoU(f64), (other->f30). 8004D0E8:94 AbkAction_ctor 4 args. 8004D408:83/247 fn_80023768 order. 8005D6C8:392 IzVec_Scale(...,IzSinIdx()). 800822E8:141/161 GnuWipeColorFade_SetParam int first. MrsPad_IsTrigger(u64): 80091F3C:149/214, 800E6A88:38/257/332. 800E22D4/800E6A88 _IsWipeBusy return IsBusy(GnuWipeManager_Get()). LdBromideViewer/LdMovieViewer/LdPotMenu_ctor (this,arg1). 800F7F44:594 SlgUnit_OnMessage(arg0,arg1). SlgGrid_FindFreePos padded: 8010C708:417, 80116D8C:533. 8014B3A8/8014C320 SlgArmsSprite_SetAction 21 calls reordered via guarded macro (def (o,a,b,c,f0,f1)). 8015C634 Obj803EC4A8_DrawRange reordered via guarded macro. 8014C320:423 SlgArmsHelpMe_ctor 5-arg cast. 5-arg state ctors: 80188938 AreaMove, 80198840 MyturnStay, 80198E78 Protect. 80198840:213/224 IzFRand(1.0f) (stale actor dropped, f32 proto). IzColor_Lerp order: 8019E8AC:238/322, 8019F928:123/130. 80372610:245/486/498 IzView_SetScreenSize(f32,f32) (dropped &gHyDisplay). 8010C708 Tn2StateAtkSpecial_ctor 5 args; 80116D8C Ukikumo4014StateGenerate 5 args.
Wrong defs: 8014233C:554 FindFreePos; 800233DC:251/276 atan2(f32,f32), asin(f32,f32) (game 'asin' = atan2 tail call).

### Round 3, batch 3

R3 batch3: 80038B54 fn_800398CC 12 AbkAction101_RandRange(this,lo,hi) -> PC thunk dropping this (def (f32,f32)). 8004A7BC, 8004B040 IzVec_Scale(&v,&f54,IzSinIdx()) f1. 8004BA20 AbkAction701_ctor 4 args; CalcPost fn_80023768(mode,value,min,max). 8005B918 IzFtoU(other->f30). 8005F7B0 fn_8036B2B4 (r3,r4,f1,f2). MrsPad_IsTrigger(u64): 800E3D24 x2, 80209388. 800EE378 LdSoundViewer_ctor(this,arg1). SlgGrid_FindFreePos full shape: 800F2FF8:956, 800FE48C:576, 80108880:842/855/868, 8013953C:960. 800FFD04 fn_801B444C(void*,s32,f32) stale r5 dropped x2. 80102CBC IwaB AtkNormal/AtkSpecial ctors forward 5. 801746AC SlgCameraSys_Procedure_thunk forwards arg1. 8018D934 SlgUnitStateAtkSpecial_ctor, 80191708 SlgUnitStateBoot_ctor 5 args. 80195B7C HyObject_GetFrameCount/GetMorphFrameCount return f32 (declared s32), IzFRand(f32). 801A6BC8 fn_801A73DC IzColor_Lerp(c1,c2,alpha). 801E4380 AmvConductor_GetHostCharID -> GetCharID(GetHostPuppet(arg0)); GetMapCollisionNo(this,pos) forwards r4. 80382E3C IzColl_TestModel padded (QueryCapsule/Segment/Sphere).
Caused: StateAtkSpecial_ctor 5 args: 801228C0, 801125B8, 80104E44, 8011B450 x2, 8011D700:1016, 8010C708. AmvConductor_GetMapCollisionNo(this,pos): 801F3EF4 (SetPosXYZ/SetPos/SetPlace ~929) pass 1. Wrong defs: 8014233C:554 SlgGrid_FindFreePos spurious arg6-9; 80383FE0:378 IzColl_TestModel spurious arg2-7; 801F11C8:663 AmvMap_GetCollisionNo void but tail-returns.

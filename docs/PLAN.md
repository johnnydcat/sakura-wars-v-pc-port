# Sakura Wars V (Wii) — PC port plan

Source: the matching decompilation in `../sakura-wars-so-long-my-love-sakens`
(16,498/16,498 functions, ~400k lines of game code in `src/auto`).
Targets: Windows and Linux.

## Architecture decisions (2026-11-25)

1. **32-bit x86 (i686) build on both platforms.**
   Disc files hold 32-bit pointer slots that are fixed up in place, e.g. `URES`
   at +0xC holds `0x80000000`-style values. The decomp's struct layouts are also
   pinned by explicit padding (`u8 p12[0x429F6]`), so an LP64 build would break
   thousands of layouts. With ILP32 the layouts stay as they are. 32-bit
   binaries run fine on 64-bit Windows and Linux; Linux needs lib32 GPU
   drivers.
2. **The disc data is little-endian, but the game code assumes a big-endian
   CPU.** The data comes from the PS2 original (ASCII magics, LE fields), so x86
   reads it natively, provided every place that undoes the Wii's byte order is
   neutralised under `TARGET_PC`:
   - `__lwbrx`/`__lhbrx`/`__stwbrx`/`__sthbrx` (~990 uses): native load/store
     in `pc_compat.h`.
   - Named swap helpers (`SwapU32_xxxxxxxx`, `SwapF32p_xxxxxxxx`, …) and
     byte swaps written out as shifts (~749 in 124 files): identity on PC.
   - FourCC compares against multi-char constants
     (`switch (*(u32*)c) { case 'ABRS': }`, ~188 in 42 files): wrap the
     constant in `SWV_FOURCC('ABRS')`, which is a `__builtin_bswap32` on PC and
     identity on Wii. It stays a constant expression, so `case` labels work.
   - Bitfields (~98) and BE `u8[]` tables read as u32/f32 (~135): audit one
     by one.
   Big-endian *data* exists only in the Wii-specific layers (brsar, TPL, HBM,
   ADX/SFD, GX display lists), which are replaced or byte-swapped at load.
   The HTX→GX texture converter's 16/32-bit stores must produce the byte order
   our GX layer expects. See `docs/platform_spec.md` §8.
2b. **The Wii address map is reproduced.** MEM1 is reserved at `0x80000000`
   (24 MB) and MEM2 at `0x90000000` (64 MB) with fixed mappings at startup
   (`mmap MAP_FIXED_NOREPLACE` / `VirtualAlloc`). The arena and heaps come from
   there, so code that range-checks pointers (`text_8004C920.cpp`) and reads OS
   low-memory globals (bus clock at `0x800000F8`, 58 reads) works unchanged.
   The Windows exe is linked `/LARGEADDRESSAWARE`.
3. **Rendering, input and windowing: [aurora](https://github.com/encounter/aurora)** (MIT).
   It provides GX on WebGPU/Dawn (Vulkan, D3D12, Metal), VI, PAD, WPAD/KPAD,
   CARD, DVD (nod) and SDL3. Prebuilt Dawn exists only for 64-bit, so Dawn is
   built from source (`AURORA_DAWN_PROVIDER=vendor`) for i686.
4. **Game code is compiled unchanged where possible.** A force-included
   `pc_compat.h` maps CodeWarrior-isms (intrinsics, `asm`, `#pragma`s,
   `__declspec(section)`) to GCC/Clang. Changes that can't be avoided are made
   in the decomp repo on branch `pc-port`, guarded by `#ifdef TARGET_PC`, so
   the matching Wii build keeps working.
5. **The Wii platform libraries are replaced, not compiled:** RVL_SDK,
   MetroTRK, Runtime.PPCEABI.H, MSL_C (use the host libc), and HBM (Home Button
   Menu, stubbed or reimplemented as a pause overlay). nw4r::ut/snd are either
   adapted (with BE-aware reads) or replaced by a thin sound backend.
6. **CRI middleware is replaced:** ADXT/ADXF (ADX streaming, AFS archives) and
   Sofdec `mwPly*` (`.sfd`, MPEG-1/2 plus ADX) get a PC implementation of the
   same API: an ADX decoder, an AFS reader, and an SFD demuxer with an MPEG
   video decoder.

## Workstreams

| # | Workstream | Output |
|---|---|---|
| A | Compile the game code for i686 with Clang/GCC (`cmake/game.cmake`, `platform/compat/`) | every game TU compiles; list of unresolved symbols |
| B | Aurora + Dawn i686 build (`extern/aurora`) | `simple` example runs as 32-bit on Linux |
| C | CRI replacement (`platform/cri/`) | ADX/AFS/SFD decode verified on disc files |
| D | SDK surface inventory (`docs/sdk_surface.md`) | every external symbol the game calls, mapped to aurora / implement / stub |
| E | RVL platform layer: OS (threads, mutexes, alarms, heaps, time), DVD-on-files, NAND→save dir, SC, TPL, VI glue, AX software mixer | `platform/rvl/` |
| F | GX specifics: direct FIFO writes (`GXWGFifo`), display lists, EFB copies, PS2-swizzled HTX textures | renders in game |
| G | Boot: `main()` → game init → first frame; fix crashes iteratively | title screen |
| H | Windows build (i686 MinGW or clang-cl), packaging, game-data path / disc image loading | release artifacts |
| I | Polish: widescreen, resolution, input remapping, save compatibility | |

A–D run in parallel first; E–G depend on A and D.

## Known hazards (counts in `src/auto`)

- `__lwbrx` and friends: ~990 → native load (free on LE)
- PPC hardware register addresses `0xCC00xxxx`/`0xCD00xxxx`: 215 uses; most are inlined GX FIFO writes
- absolute `0x80xxxxxx` pointers: 61 (OS low-memory globals) → map to emulated globals
- `__cntlzw` 70, `__fabs`/`__frsqrte`/`__fres` 21 → builtins
- `DCFlush`/`DCInvalidate` 40 → no-ops
- inline `asm`: 13 lines in 6 files → rewrite in C
- `OSCreateThread`: 5 sites → host threads (or cooperative threads, if the game relies on priority scheduling)

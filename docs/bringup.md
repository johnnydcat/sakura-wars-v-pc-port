# Workstream G: boot and bring-up log

Running log of the PC bring-up of the real executable (`sakurawars5`): each crash or bug with its root cause, the
fix and the layer, and the milestones reached. Screenshots contain game art and are kept only in the session
scratchpad, never in the repo.

## Build and run

```sh
cmake -B build-g -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchain-i686-linux.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build-g sakurawars5          # the first build also builds Dawn (~4 min, 1.6 GB under build-g/_deps)
build-g/sakurawars5 [--data DIR] [--save DIR] [--frames N] [--screenshot F:PATH] [--screenshot-every N:DIR]
                    [--input F:BUTTONS[:LEN]] [--fast] [--null] [--lang N]
```

* Data root: `--data DIR`, else `$SWV_DATA`, else `data=` in `sakurawars5.ini` (working directory or next to the
  executable), else the CMake cache value `SWV_DEFAULT_DATA_ROOT` (default `../SakuraWarsVWii/DATA/files`).
* `--frames N` exits after N presented frames; `--screenshot F:PATH` / `--screenshot-every N:DIR` save the window
  (ImageMagick `import`, X11); `--input 2500:a:8` holds Wii Remote A from frame 2500 for 8 frames (names `a b 1 2
  plus minus home up down left right z c`, joined with `+`, or a hex KPAD mask). Together they make headless-ish
  automated runs: `--frames 4200 --input 2500:a:8 --screenshot-every 300:/tmp/shots`.
* `SWV_TRACE=input` logs KPAD reads whose buttons change, `SWV_TRACE=gx` prints a 120-frame draw summary
  (primitives per vertex format/type, display-list calls, texture loads per format), `SWV_TRACE=audio` the
  output peak level per second (`all` enables everything). Existing switches: `SWV_DVD_LOG=1`, `SWV_OSREPORT=0`,
  `SWV_SND_LOG=0`, `SWV_LANGUAGE`, `SWV_SAVE_DIR`.

## PC entry (`src/main/main.cpp`)

Order: `swv_mem_init` (already run by the `constructor(101)` in `platform/rvl/src/mem_map.cpp`; called again,
idempotent) → `swv_os_init` (this thread becomes the Wii main thread) → options, data root → `swv_set_data_root` +
`swv_cri_set_root` → `swv_os_set_exit_handler` → `aurora_initialize` (`emulateXfb = true`, `vsync = false`,
`GX_PROCESSING_THREAD`, `mem1Size = mem2Size = 0`, 640x480) → `swv_gfx_init` →
`swv_set_dcflush_hook(swv_gfx_invalidate_range)` → `swv_gfx_set_exit_callback` (window close → `swv_os_press_power`,
the game's power callback, which ends in `OSShutdownSystem` → our exit handler) → `swv_audio_init` (the CRI server
starts on the game's first CRI call) → `swv_game_main(1, {"main.dol"})` on the main thread. Exit:
`swv_cri_server_stop`, `swv_audio_shutdown`, `_exit` (other Wii threads may still be parked in the scheduler; the
game never returns from `main` on the Wii).

The decomp's PC `main` is renamed `swv_game_main` (`text_8000B448.c`, TARGET_PC branch). `swv_gfx` got
`swv_gfx_set_present_hook` (called after each `aurora_end_frame`) and `swv_input_inject` (scripted buttons ORed
into channel 0, used by `--input`).

## Link

`CMakeLists.txt` adds `sakurawars5`: `swv_game` as a whole archive (every TU of the Wii executable, including those
reached only through `.ctors`/vtables) + `swv_gfx swv_snd swv_cri swv_rvl`; aurora only through `swv_gfx`'s renamed
`swv_aurora::*` archives. `-no-pie -Wl,--no-undefined`, no `--unresolved-symbols` tricks. Result: **clean link, no
undefined symbols, no duplicate definitions** (the linker would report both). The only symbol of
`docs/unresolved_symbols.txt` no library covered was `fn_802930B4` (nw4r::db::Warning, decomp `src/CRI`); it is now a
stderr warning printer in `platform/rvl/src/runtime.c`.

## Milestones

| # | Milestone | Evidence (scratchpad `boot/`) |
|---|---|---|
| 1 | links | `build-g/sakurawars5`, ELF 32-bit, `--no-undefined` |
| 2 | reaches `main`, `IzSys_Boot`, MEM1/MEM2 heaps, `GnkMemMapInit` | log: `Mem1:80760720 817E3840 1083120 16MB` |
| 3 | first `GXInit` and frames: the "Loading" indicator (TPL) | `m0_first_frame_loading.png` |
| 4 | permanence tasks (First Read, script system, sound archive, NAND, save manager, ADV system) | log |
| 5 | wrist-strap / caution screen (TPL + Diamante animation), 59.94 Hz | `m1_wrist_strap.png` |
| 6 | save check: "There is no game file ... create a new game file?" (game font text), A accepted, save created | `m2_no_save_prompt.png`, log `GameFileCreate > Success` |
| 7 | attract/opening sequence starts (character title cards) | `m3_opening_rosita.png` |
| 8 | opening movie (Sofdec through `swv_cri`, subtitles, movie audio) | `m4_opening_movie.png`, `m_opening_montage.png`, `SWV_TRACE=audio` peaks -3..-7 dBFS |
| 9 | title screen with BGM (`GnkMsPlayBGM Id[28]`, ADX through `swv_cri`, audio peaks around -5 dBFS) | `m5_title.png` |
| 10 | title → attract loop (second attract movie) → title; A on the second title pass (the logo is skippable only after one full pass, `lbl_8056FEE8`) opens the main menu with its BGM (`GnkMsPlayBGM Id[4]`) | `m7_attract_movie2_montage.png`, `m8_main_menu_montage.png` |
| 11 | second boot finds and loads the save (`DataExistCheck > OK`, `CmdMcLoad`) | log |
| 12 | caution window and main menu items render (3D-model UI fixed) | `n1_caution.png`, `n2_main_menu.png` |
| 13 | main menu accepts input; New Game → "Game data loaded" → new-game sequence (`AdvSequence`, MARS memory map, script load) | `n3_menu_loaded_montage.png`, log `MARS:Script :0x90020980-...` |
| 14 | first ADV scene: intro still, background, Shinjiro/Sakura busts, portrait, message text in the game font, scene BGM (`BGM046`), lip/eye animation | `n4_adv_intro.png`, `n5_first_adv_text.png` |
| 15 | dialogue advances with A (Sakura's lines, portrait switches) | `n6_adv_dialogue_montage.png`, `n6_adv_sakura_line.png` |
| 16 | voice: Sakura's first line plays voice 15000 (`GnkMsPlayVoiceById` → AFS partition 0 file 509 through `swv_cri`); `SWV_TRACE=audio` output rises from about -8 dBFS (BGM) to -1..-2 dBFS while it plays | gdb `dprintf` log (scratchpad `g45.out`) |
| - | not reached: first SLG battle (stretch) | |

Automated sequence used (fresh `--save` dir, realtime): `--input 2500:a:8 --input 3000:a:8` (create the save file),
then A every 400 frames from 9200 (second title pass → main menu → New Game → ADV text pages); the ADV scene
starts around frame 13000.

## Fixed: 3D-model UI was invisible (second session)

Root cause: **virtual calls whose float argument travelled in f1 on the PPC**. `AbkAction_RunCalc` calls the
action vtable slots as `(this, s32 matrix, f32 dt)` (r3, r4, f1); 48 `AbkActionN_Calc*/Draw*` implementations are
defined `(this, f32 dt)`. On the PPC the float still arrived in f1; on i386 they read the matrix pointer's stack
slot as `dt` (-0.0), so every keyframe colour animation stayed at its first key: the fade-in alpha of every
Diamante model stayed 0, `IzMaterial_Apply` rejected the meshes (alpha 0 after `IzColorMod_Apply*`) and no model was
drawn. Found with gdb hardware watchpoints: material alpha ← `HyAttr_ApplyModelState` override colour ←
`AbkObject.f44` ← `AbkAction204_CalcPost` ← the per-channel key state whose time never advanced. Fix: the 48
definitions take `(this, s32 swv_r4, f32 dt)` on the PC. The colours were not a byte-order problem; vertex/material
colours render correctly (caution window, `n1_caution.png`).

## Other open issues
* 223 functions still fall off their end (`-Wreturn-type`, list in the scratchpad `retcls.txt` method:
  `tools/abi_check.py`-style IR + asm classification); most results are unused. `--void-results` leaves 4
  (`SlgUnit_DeleteAbk`, `SysSaveLoadBase_StartCmd`, `fn_801CAC58`, nw4r `LC::Lock`): battle code / unused.
* `-Wuninitialized` lists ~80 "may be uninitialised" sites (mostly loop false positives); the definite ones in boot
  code are fixed.
* The rest of `fourcc_rewrite.py --list` (store-only tags never compared) is consistent as is; constants passed to
  helpers other than `GnuChunk_Find*` are not audited.
* u64 pad-mask views: fixed in the title/caution/menu files and, in the third pass, every `f4C/f54/f5C/f64` u32 view
  of a pad client that a grep for mask tests found (`SysMainMenu`, `SysEyecatch`, `MrsPad`, `text_80017464`,
  `text_80009D9C`, `text_800635A4`, `text_801E0474`, `text_801F11C8`, `text_80069C8C`, `text_800C7EB0`,
  `text_801F3EF4`, `text_80366F68`); views reached through other casts may remain.
* Pre-swapped constants (`f8 = 0x10000000`, `fC = 1` relocation flags) were fixed where found; a generic scan is
  still missing.

* The message window frame behind the ADV text looks mostly transparent in screenshots (only a dark disc behind the\n  portrait); not compared against the Wii yet.\n* `(KSAT)/Vib Chunk not set` from `GnuMovie_AddMovie` before the ADV scene (harmless so far).\n
## Bugs fixed (by category)

All decomp edits are under `#ifdef TARGET_PC` or exact-token macros (`SWV_SWAP32/16`, `SWV_FOURCC`,
`SWV_U16PAIR`, `SWV_DATA_CONST`); the matching build stays `bcac2ab28662d7cb7460a520d5e90cf8e5d4aa60`.

### Byte order: swaps the A-pass tools missed (decomp)
* Multi-statement byte swaps (`x = (r<<8)&0xFF0000 | r<<24; x = (x&~0xFF00)|...`), the `__rlwimi`/`__rlwinm` swap
  idioms and casted variants: 18 + 21 + ~20 sites (`GnuChunk_Find/FindNth/GetChild/FindById`, `GnuGro3_*`,
  `AbkAction300/301/701_CalcPost`, `MrsParts` chunk helpers, `SlgGarden_solve*`, `HyObjManager_CloneChunk`,
  `AdvSuspend` save words, ...). Found with an IR scan for `llvm.bswap` (the optimiser recognises every full swap
  idiom) and fixed with `SWV_SWAP32(x, expr)` or a PC override `x = raw;`. Symptom: `GnkFirstRead` copied chunk
  children from garbage offsets (crash), chunk lookups failed.
* 16-bit swaps: `ABDA_SWAP16` (3 files) and `GnuChunk_IsCompressed` → `SWV_SWAP16`. Symptom: compressed ABRS
  chunks were treated as raw ("Not found POF0").
* `GnuChunk_Find(..., 'GTPA')`-style helpers compare a loaded tag with a BE-order constant parameter: the helper
  compares `SWV_FOURCC(arg)` on the PC (all callers pass constants).
* Stored magics that the code compares with `SWV_FOURCC` (heap magic `IZHB`, save-chunk tags `SPER`/`SFLG`/
  `GCAR`/..., `!USE`/`FREE`, `__lwbrx(&tag)` tag keys, file-local `swap32(const)` helpers, `AbkData_SetResource`
  type tags, `IzFourCC(const)` compares): wrapped consistently. Symptom: "Illegal heap area", every `new` failed.
* Pre-swapped constants: chunk headers written as `f8 = 0x10000000` (the LE header size 16) and the
  "relocated" flag `fC = 1` (LE 0x100) → `SWV_FOURCC(0x10000000)` / `0x100` on PC. Symptom: save-file builder
  wrote past its buffer; GTPA string tables relocated twice.
* BE text held in `u32` arrays (32 arrays: format strings, SJIS tables, error strings) → `SWV_FOURCC(...)` per
  word. Symptom: `printf` of `"1meM X%"`.
* BE structured data in `u8[]` (sequence parameter blocks, pad button maps, pad axis calibration, float tables;
  43 arrays): `tools/be_tables.py` + `tools/be_tables.txt` re-emit the initialiser with each field reversed.
  Symptom: frame interval 0x01000000 → `IzVIWaitRetraceCount` waited forever.
* Tables whose first word is read as two u16 (`{u16 id; u16 flags}`): script command tables (core/Mrs/Amv/Adv/Slg),
  MrsUnit/Adv module tables, pause-id lists → `SWV_U16PAIR(x)` (swaps halves on PC). Symptom: script modules
  hashed command 0x9000 instead of 0, corrupting a vtable; `MrsGetUnit(0x105)` not found.
* Bitfields (mwcc allocates MSB-first): every bitfield group is declared in reverse order on the PC
  (`tools/bitfield_reverse.py`, 22 groups incl. `include/cls/SysCoop.h`). Symptom: `SysDiamantePlayer` set
  "ready" in bit 0 while its owner polled `f4 & 0x20000000`.

### Return values that lived in r3 (decomp)
* `void` functions whose result callers use (`p = IzTaskSystem_ctor(p)`, `GnkMs*` wrappers, `HyPrimList_AllocMem`,
  `CollQuery_Begin`, ...): `tools/abi_check.py --void-results` (new option) lists them; the PPC asm decides what r3
  held (arg0, a call's result, a tail call); 169 functions fixed (`void *` on PC), chains followed to a fixpoint.
* Functions called through tables (`GnkPermanenceTable`, sequence/module tables, `AbkActionFactory_Register`,
  `MrsResObjFactory_Register`): 71 + 141 `*_Create` functions now return the new object, as r3 did.
* Non-void functions that fall off their end (`-Wreturn-type`, 289): 66 automatic fixes from the asm (e.g.
  `GnkTask_New` returned whatever eax held), the rest listed for later (most are never read).

### Other decomp fixes
* `const` tables that mwcc placed in `.data` and `*_SInit` ctors fill at startup: clang drops stores to const
  objects → `SWV_DATA_CONST` (empty on PC). Symptom: MrsUnit command PMFs all zero, crash in `swv_pmf::call`.
* Uninitialised values that came from registers: `GnkDebugBgColor_ctor` (r4-r6 passed through),
  `GnkDebugMenu_Activate` (read before assignment).
* Stack buffer overflow: `IzBitReader_Read4Words` writes 4 words into a 1-word local (`GnuChunk_GetDecodedSize`).

### 64-bit values split into two 32-bit halves (decomp)
* Pad button state: `IzPadServer` builds the u64 raw buttons as two s32 halves `f10` (high) / `f14` (low) that
  `IzPadClient` reads as one u64 → the halves are declared in LE order on the PC. The u64 pad masks
  (`f48` hold, `f50` trigger, `f58` release, `f60` repeat) are read by some views as u64 and by others as u32 halves
  (`f4C`/`f54`/`f64` = low words on the Wii): `SWV_U64_LO(field)`, `SWV_U64_HALVES(hi, lo)`, `f48_w[SWV_W64LO]`.
  The button-map tables are u64 pairs (`be_tables.txt`: `8*`). Symptom: A was ignored on the title screen.
* `MrsPad` (the script/ADV pad) maps buttons with `lbl_803B86E8`, `{source u64, result u64}` pairs written as
  `u32` `{hi, lo}` words, and seeds its stick axes from `lbl_803B8778` (`{hi, lo}` axis masks); the title's axis
  setup writes `maskPos_w[0]`/`[1]`. On the PC the pairs are stored `{lo, hi}` and the indices are
  `SWV_W64HI/LO`. Symptom: A produced 0x10 instead of the decide bit 0x01000000, so ADV text never advanced.
* `lbl_803DDBE8` (the save file description: u64 save size, s64 banner size) as `void *[]` with {hi, lo} words: the
  banner was written with 0 bytes and the next boot reported "no game file".

* `MrsPlane_CommandTable` and `MrsScene_CommandTable` were declared `extern const` (missed by the first
  `SWV_DATA_CONST` pass): their SInit PTMF stores were dropped, the first plane command after New Game
  dispatched a zero PTMF (`{0, 0, 0}` is "virtual, slot 0" in the mwcc layout) and crashed. A scan of every
  `*SInit` store target against `const` definitions finds no others.

* `IzString_Find` kept a 16-byte iterator on the stack, but the SJIS reader writes `f10` (the character kind): on
  the PPC that hit a dead frame slot, on i386 the stack protector aborted the first ADV `Print` instruction
  ("stack smashing detected"). The PC iterator has the fifth word. The other stack iterators are 0x14+ bytes.

### Strings addressed as "table + ROM offset" (decomp)
* Some functions reach the file's strings as `(char *)SomeCommandTable + 0x228`, relying on the ROM `.data` layout;
  the PC linker places those objects elsewhere. `MrsScript_load/run` looked the script node up by the element name
  `CommandTable + 0xA8` ("ScriptFile") and read garbage, so no script loaded after New Game
  ("Script Binary Id not Found", printed as garbage). Fixed on the PC by rebuilding a string pool at the ROM offsets
  (`text_8008D290.cpp`) or re-basing on the object that really holds the strings (`MrsMessage` → `lbl_803E81D0`,
  `MrsMemory_PrintArea` → `MrsMemoryAreaNames`/`CommandTable.fmt*`, `text_801DF408.cpp` → `lbl_803C5908`).
  Found by a scan for `var = (char *)label; ... var + off` with `off` >= the symbol size in `symbols.txt`.
* `MrsMemoryAreaNames` "Free Area" words and the `ASVG`/`ASVS` save-chunk tags, `SLHU` key, `MLOG` header size
  stores: `SWV_FOURCC` (pre-swapped constants stored and later compared through the macro). Symptom: "SystemFile
  Error" on every load after the menu fix (`ASVS` written LE, compared BE).

### Save data
* The u64/s64 sizes in the save-file description were word-swapped (see above); after the fix the banner is written
  (0x72A0 bytes) and the next boot loads the save.

### Platform
* `fn_802930B4` (nw4r::db::Warning) implemented (`platform/rvl/src/runtime.c`).
* `swv_gfx`: present hook, scripted input, `SWV_TRACE=input` / `gx`; `swv_snd`: `SWV_TRACE=audio`.

## Tools added
* `tools/abi_check.py --void-results`; `tools/be_tables.py` (+ `be_tables.txt`); `tools/bitfield_reverse.py`.
* Bring-up scripts kept in the session scratchpad (not in the repo): IR scans for `llvm.bswap`/16-bit rotates, an asm
  r3 classifier (what a `void`/falling-off function left in r3: arg0, a call's result, a tail call), the mechanical
  fixers built on it, and gdb command files.

## Check tools (end of session 3)
* `tools/abi_check.py build-g`: 0; `--O0`: 0.
* `tools/gfx_test/sdk_abi_check.py build-g build-g`: 0 mismatched calls (129 bridge functions, 1111 sites);
  `build build-gfx32`: 0 (1257 sites).
* `tools/rvl_test`: 151/151.
* Matching build: `build/SAKENS/main.dol` = `bcac2ab28662d7cb7460a520d5e90cf8e5d4aa60`.

# Workstream G: boot and bring-up log

**What this is.** The development log of the PC bring-up of the game's executable (`sakurawars5`), written session
by session while the port was being made, with automated assistance (coding agents doing runs and analysis,
decisions taken by the project). Each crash or bug is recorded with its root cause, the fix and the layer it was
fixed in, together with the milestones reached. It is kept in the repository because those root causes explain
much of the code; it is not a user guide.

**How to read it.** The sessions are in chronological order and earlier sections are not rewritten: where a later
section fixes, replaces or contradicts something, **the later section is right**, and statements such as "not
tested" or "not run" are true as of their session only (a few are annotated "[later: ...]"). The current state of
the port is in [README.md](../README.md) ("Status") and the status section of [PLAN.md](PLAN.md); game coverage
(every game sequence and how it was run) is the coverage table in "Session 10 — cov"; the state at the first
release is in the [last section](#after-session-25-state-at-the-first-release).

Screenshots contain game art and were kept only in the session scratchpad, never in the repository; file names
of captures and run scripts mentioned below refer to that scratchpad and are not part of the repository unless a
repository path is given.

Paths in this log are placeholders, not real locations: `<scratchpad>` ("the scratchpad") and `<scratch>` are
temporary directories of a working session, outside the repository; relative paths such as
`../SakuraWarsVWii/DATA/files` start at the port checkout, which sits next to the decompilation and the extracted
disc in one workspace folder; `~` is the home directory. "Report" / "Request" / "Decision" introduce what came
from play-testing and from the project's decisions.

## Index

- [Build and run](#build-and-run): build commands, data root, basic options and trace switches
- [PC entry (`src/main/main.cpp`)](#pc-entry-srcmainmaincpp)
- [Link](#link)
- [Milestones](#milestones): boot to the end of episode 2 (sessions 1-3)
- [Fixed: 3D-model UI was invisible (second session)](#fixed-3d-model-ui-was-invisible-second-session)
- [Other open issues](#other-open-issues): as of session 3
- [Bugs fixed (by category)](#bugs-fixed-by-category)
- [Tools added](#tools-added)
- [Check tools (end of session 3)](#check-tools-end-of-session-3)
- [Fixed: ADV message window missing after New Game (stale EFB copy)](#fixed-adv-message-window-missing-after-new-game-stale-efb-copy)
- [First SLG battle (dev route, `--sequence`)](#first-slg-battle-dev-route---sequence)
- [Fifth pass: collapsed SLG models, autobattle, stack-local scan](#fifth-pass-collapsed-slg-models-autobattle-stack-local-scan)
- [Session 6 (interrupted)](#session-6-interrupted): mid-battle event hang, B in lock-on
- [Session 7](#session-7): first battle playable to the end, headless runs
- [Session 8 — ai](#session-8--ai): CPU units never attacked
- [Session 8 — r2d](#session-8--r2d): 2D rendering reports: palettes, aspect ratio, transitions, tile seams
- [Session 8 — r3d (3D battle rendering: booster flames, afterimage flash, reflectivity)](#session-8--r3d-3d-battle-rendering-booster-flames-afterimage-flash-reflectivity)
- [Session 8 — inp (Options softlock, gamepad)](#session-8--inp-options-softlock-gamepad)
- [Session 8 — wavy ("wavy horizontal line across the centre" of the cockpit CGs)](#session-8--wavy-wavy-horizontal-line-across-the-centre-of-the-cockpit-cgs)
- [Session 8 — radio (radio-effect portraits: no bug, the PC picture equals the Wii's)](#session-8--radio-radio-effect-portraits-no-bug-the-pc-picture-equals-the-wiis)
- [Session 8 — ep2 (episode 2 bring-up: Cameratron, free-movement map, sanitizer pass)](#session-8--ep2-episode-2-bring-up-cameratron-free-movement-map-sanitizer-pass)
- [Session 8 — b2 (battle 2002, end of episode 2)](#session-8--b2-battle-2002-end-of-episode-2): the first-turn stall, fixed
- [Session 9 — ep3 (episode 3 to the end by scouts: ADV input screens, pointer, four decomp fixes)](#session-9--ep3-episode-3-to-the-end-by-scouts-adv-input-screens-pointer-four-decomp-fixes)
- [Session 9 — dref (PC against Dolphin, like for like; results-screen question)](#session-9--dref-pc-against-dolphin-like-for-like-results-screen-question)
- [Session 10 — win (Windows build refresh, portable screenshots, packaging)](#session-10--win-windows-build-refresh-portable-screenshots-packaging): screenshots without ImageMagick from here on
- [Session 10 — inst (the release artifact: an installer that builds the game from the user's disc image)](#session-10--inst-the-release-artifact-an-installer-that-builds-the-game-from-the-users-disc-image)
- [Session 10 — cov (game-wide coverage: win cheat, Continue / Load / options, bosses under ASan)](#session-10--cov-game-wide-coverage-win-cheat-continue--load--options-bosses-under-asan): coverage table of every game sequence
- [Session 10 — undub (the fan undub image: battle crash, movie subtitles)](#session-10--undub-the-fan-undub-image-battle-crash-movie-subtitles): ends with the rebuilt undub image
- [Session 11 — key (the installer no longer contains the Wii common key)](#session-11--key-the-installer-no-longer-contains-the-wii-common-key)
- [Session 12 — b9](#session-12--b9): battle 2009 won, mission 2010 rules, statues / stick LIPS / sequence 1007 against Dolphin
- [Session 13 — opt](#session-13--opt): the PC settings screen, volumes, two installed game versions
- [Session 14 — seam](#session-14--seam): tile grid on 2D pictures above 640x480; tiles stitched with their neighbours' texels
- [Session 15 — save](#session-15--save): the save format, `tools/save_unlock.py`, the gallery viewers of the Free & Easy Day (four fixes)
- [Session 15 — seam2](#session-15--seam2): the rest of the 2D screens at 6x and 3x; battle still scene and face / body joins stitched, sprite edges, the GX survey tool
- [Session 15 — read](#session-15--read): read marks ("skip read text") checked: not lost on PC; the play-through save under test had been started at `--sequence 2001`
- [Session 16 — seam3](#session-16--seam3): text log, 3D maps and models above 640x480: no seam, the 3D textures equal Dolphin's at 6x; the sprite-edge code is limited to orthographic draws
- [Session 17 — sub](#session-17--sub): undub movie subtitles: flicker and the gallery's missing subtitles fixed (one cause, `mwPlyGetCurFrm`); the soft outline at 6x is the Wii's look
- [Session 18 — font](#session-18--font): sharp text edges above 1x (deviation 11): shader edge on the font's alpha, outline copies joined; setting "Text edges"
- [Session 18 — gui](#session-18--gui): the installer's window (tkinter wizard around `swv-install --porcelain`), the undub made from the PS2 discs into the overlay (= the image's overlay, file for file), added later or removed; Python bundled per platform
- [Session 19 — walk](#session-19--walk): "free movement is locked to 8 directions": the Wii walks the same way (the game's own per-axis dead zone), no port bug; Dolphin and PC tables, the walk probe; then (decision) the "Map walking: Free" setting, default on (deviation 12), and a round Standard stick dead zone
- [Session 20 — release](#session-20--release): the Windows installer as one program (own self-extracting launcher), the release pipeline (`.gitlab-ci.yml`, `tools/ci_build.sh`), packaging from a clean clone without any game file (placeholder asset includes), static SDL 3 on Linux, version stamps
- [Session 21 — win2](#session-21--win2): the first run on real Windows: text broken with Sharp (a float -> `s8` conversion in the decomp's palette code, vectorised with saturation by the Windows compiler; not Direct3D), the window at the top left with its title bar off-screen (position 0,0 given to aurora); window placement and restore, log file `sakurawars5.log`, start-up check of the text edges, `[display]` summary lines
- [Session 22 — pso](#session-22--pso): "black for a few seconds" on the first 3D scene on Direct3D 12: aurora skipped draws whose render pipeline was still compiling; draws now wait (per render pass, budget per frame), four compile threads, a shipped pre-warm list (`platform/gfx/pso_list.txt`, 688 configurations) compiled in the background from start-up, the pipeline-cache stamp
- [Session 23 — vk](#session-23--vk): Vulkan the Windows default (decision), then Direct3D 12, then Direct3D 11, chosen by the port (aurora-0007: the port's order, no Null fallback, adapter filter, set-up errors fail the attempt, one Dawn cache per backend); "Graphics backend" row; reasons in the log; `backend_auto_avoid=` after a device loss / crash / unfinished start; clean message and exit status 4 when nothing works (Vulkan and Direct3D 11 later confirmed on real Windows: see the last section)
- [Session 24 — dirs](#session-24--dirs): one per-user folder instead of two (`SakuraWarsV` with `save`, `config`, `cache`, `logs`), `--user-dir` / `SWV_USER_DIR`; file names UTF-8 with the wide Windows functions (non-ASCII user names)
- [Session 25 — paths](#session-25--paths): every file name UTF-8 inside, UTF-16 at the Windows API (`swv/u8path.h`), long paths with `\\?\`; the game data, the overlay, screenshots and the installation under non-ASCII and long paths; installation folders over 150 characters refused
- [After session 25 (state at the first release)](#after-session-25-state-at-the-first-release): real Windows (one PC), the pipeline on GitLab's runners
- [Session 26 — tables](#session-26--tables): the sound envelope tables out of the repository (sustain by formula, attack from the player's dol as a tenth asset include), the save tool's gallery lists read at run time, the inventory of game-derived data; no playthrough statements in the status texts
- [Session 27 — outline](#session-27--outline): a third Text edges choice and the new default, "Sharp, solid outline": opaque outline copies, sixteen on a circle (movie subtitles)

## Build and run

```sh
cmake -B build-g -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchain-i686-linux.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build-g sakurawars5          # the first build also builds Dawn (~4 min, 1.6 GB under build-g/_deps)
build-g/sakurawars5 [--data DIR] [--save DIR] [--frames N] [--screenshot F:PATH] [--screenshot-every N:DIR]
                    [--input F:BUTTONS[:LEN]] [--fast] [--null] [--lang N]
```

* Data root: `--data DIR`, else `$SWV_DATA`, else `data=` in `sakurawars5.ini` (working directory or next to the
  executable), else the CMake cache value `SWV_DEFAULT_DATA_ROOT` (default `../SakuraWarsVWii/DATA/files`).
* `--frames N` exits after N presented frames; `--screenshot F:PATH` / `--screenshot-every N:DIR` save the game
  picture (GPU readback since Session 10 — win; before that ImageMagick `import` of the X11 window); `--input 2500:a:8` holds Wii Remote A from frame 2500 for 8 frames (names `a b 1 2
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
| 17 | episode 1 played through with scripted A (opening movie, New York ADV scenes, LIPS choices answered by default) to the end-of-episode save; the save list and overwrite work | `q1_ep1_scene.png`, `q2_ep1_save_list.png` |
| 18 | loading that save from the main menu (Load Game → slot 1 → intermission menu → Resume) starts episode 2; ADV message windows (frame, portrait, LIPS choice box) render there | `q3_load_list.png`, `q4_intermission.png`, `p1_ep2_window.png`, `p1_ep2_window_lips.png` |
| 19 | episode 2 continues past the voiced lines (ADXT fix) into the AMV free-movement map: 3D New York street renders, map loads, Gemini/Sunnyside scenes follow | `r1_ep2_amv_map.png`, `r2_ep2_montage.png` |
| 20 | episode 2 played to its end (stage play, night AMV map) and its end-of-episode save; no battle in episodes 1-2 | `r3_ep2_to_end_montage.png`, `r4_ep2_amv_night_map.png` |
| - | not reached: first SLG battle (not in episodes 1-2; scripted A taps loop on the end-of-episode save prompt, so each further episode needs a save/load hop) | |

Automated sequences (realtime; `--input-every F:N:BUTTONS[:LEN]` repeats a press). New game, fresh `--save` dir: `--input 2500:a:8 --input 3000:a:8` (create the save file),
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

* ~~ADV message window in episode 1 (new game): only the portrait ring is visible~~ Fixed, see "Fixed: ADV
  message window missing after New Game (stale EFB copy)" at the end of this file.
* `SWV_DUMP_PRIMS=N` (platform/gfx) logs every primitive of presented frame N (type, vertex count/size, first
  vertices) for draw debugging.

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

* `(KSAT)/Vib Chunk not set`: `GnuMovie_SetHsl` and `text_801D2668` test the `GHSL` tag with mwcc's compare idiom
  `(u32)(*p + 0xB8B80000) != 0x534C` (a pre-swapped constant the FourCC scans did not see), so the movie
  vibration HSL was never registered. On the PC they compare `SWV_FOURCC(0x4748534C)`. Once the path ran, its
  one-word `sp8` HSL node (two words written) smashed the stack; the PC local has two words. A grep for
  `+/-/^ 0xXXXX0000) !=/== 0xYYYY` finds no other sites.

* `HyEnv_AddEntry` writes the draw-list sort key as two u32 words (`f0` = type/layer/pass, `f4` = 0) that
  `HyEnv_RenderEntries` completes and `HyEnv_QuickSort` compares as one u64 (`key & 0xFFFFFF0000000000 | depth`).
  On the PC the layer word landed in the low half and was overwritten by the depth, so entries sorted by depth
  only. The PC writes the high word (`f4`).
* Battle pad views: `SlgPadSys` copies the client masks into u64 `f78/f80/f88/f90`; five sites read the low
  word through a u32 `f7C`/`f84` view (`text_801978CC`, `text_80189FE0`, `text_8014C320`, `text_80157C6C`,
  `text_8015B674`) → `SWV_U64_LO`. A scan of every `gSlgPadSys->fXX` access against the field's declared type
  finds no other 32-bit views.
* `MrsPad`/title pad u64 views found by a wider scan (`text_800D1A60`, `text_801ED068`, `text_80187CF0`);
  the `AdvStickLips` `f54` flags in `text_801DB44C` are the minigame's own state, not pad masks.

* `MrsEnvFade_Phase3Pre` builds the fade quad colour through a function-local bitfield union
  (`struct { u32 a : 8; u32 b : 8; u32 lo : 16; }`) that the bitfield pass had missed (one line, inside a
  function): the fade level went into the low (blue) byte and the alpha byte stayed 0, so screen fades did not
  show. Reversed on the PC; a grep for bitfields in files without a `TARGET_PC` block finds no others.
  (Long all-black stretches seen in some long runs were screenshots of an occluded window while a second game
  instance was running: `import -window` captures black for covered areas. Run one instance at a time.)

* Stack locals smaller than what is written into them (the PPC frame had a free slot after them, i386's stack
  protector aborts): `AmvConductor_IsPuppetNear` / `fn_801F7588` / `fn_801F73D8` / `fn_801F5408` (3-word positions filled
  by the 4-word `AmvPuppet_GetPos` / `AmvConductor_GetHostPos`), `text_803767F0` (a 16-byte copy into `f32[3]`), `GnuMovie_SetHsl` (one-word HSL node).
  Symptom: "stack smashing detected" when episode 2 entered the AMV free-movement map.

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
* `swv_cri` ADXT reported DECEND as soon as a short voice clip was fully decoded (on the first service pass, before
  the game ever saw PLAYING). `AdvMessage_CmdPrint` waits for `GnkMsIsVoicePlaying` (stat == PLAYING) before it
  shows a voiced line, so episode 2 stalled on an empty message window after the first LIPS choice. DECEND is now
  reported only when less than ~0.1 s of audio is left, as with the real streaming decoder.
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

## Fixed: ADV message window missing after New Game (stale EFB copy)

Symptom: after New Game the ADV message window (frame, body and gold ring) was not drawn; only the portrait was.
After Load Game the same windows rendered. This happens in any episode: loading the early episode-1 save
(`save_ep1`, 00:11) also showed the window. So the trigger was the New Game path, not the episode.

Evidence:
* `SWV_DUMP_PRIMS` now also logs every pass-through GX call of the frame with its arguments, plus each
  `GXLoadTexObj`/`GXLoadTlut` (data pointer, size, format, TLUT entries). A New Game frame and a Load frame
  with the window were compared. The GX calls for the window are identical: two TLUT loads, the 256x256 C8
  texture on maps 0/1, the same four TEV stages, blend, z mode, alpha compare and konst colours, and the same
  quads (white, z -552). Only the texture's address differs (New Game `0x911ee880`, Load `0x9110d880`).
* gdb on `GXCopyTex` (New Game run): the prologue's glare filter (`HyEnv_GlareFilterCallback` →
  `IzGlare_Draw`, frames 10800-10951, the cherry-blossom scene) copies the EFB into heap buffers `0x911ce800`,
  `0x911de840` and `0x911ee880` every frame. At frame 11029 the loader thread builds the window texture
  (`GnuTexture_Phase2Pre` → `HyTexture_ctor` → `HyTexUnit_ctor2` → `IzStdMemcpyStore` → `DCStoreRange
  0x911ee450+0x10440`) in the freed glare buffer: its TLUTs are at `0x911ee480`/`0x911ee680` and its texels at
  `0x911ee880`.
* aurora keeps every EFB copy keyed only by its destination pointer (`g_gxState.copyTextures`) and never drops
  it. `resolve_sampled_textures` then treated the C8 window texture as a palette lookup of the old glare copy
  (`resolve_dynamic_palette_texture`), so the quads were drawn with stale, transparent texels. The Load path
  never runs the glare filter, so nothing is left at those addresses.

Fix (platform layer, `platform/gfx`): the bridge records each `GXCopyTex` destination and its size (from
`GXSetTexCopyDst`). A DC flush or store that overlaps a recorded destination (`swv_gfx_invalidate_range`)
means the CPU has rewritten that memory, so the copy is marked stale. The bridge then calls aurora's
`GXDestroyCopyTex` on the GX thread, before the next `GXLoadTexObj` or at present, outside display-list
recording. A new `GXCopyTex` to the same address cancels a pending eviction. This matches the hardware, where
the CPU's writes replace the copied texels. Files: `platform/gfx/src/gx_bridge.cpp` (`GXSetTexCopyDst`,
`GXCopyTex`, GX call trace in `PASS`), `gx_texobj.cpp` (`tex_note_copy`, stale-copy eviction, load traces),
`gx_vertex.cpp` (`dump_prims_now` exported, `vtx_in_display_list`), `bridge.hpp`. No decomp change; the
matching build is unchanged. The run logs `GX: EFB copy at 0x911ce800/0x911de840/0x911ee880 dropped`
once each after the prologue. The window renders from its first line ("(Wow, so that's Sakura Shinguji...)").
The Load path is unchanged.

Other instances of the bug class (a GPU-side cache keyed by a game address that outlives the memory):
* The bridge's `GXTexObj`/`GXTlutObj` side tables are keyed by address too, but they compare a snapshot of
  the object bytes and are re-versioned by `GXInvalidateTexAll` every frame (aurora then re-hashes the
  data), so they are safe.
* Vertex arrays are re-emitted after each frame begins.
* aurora's pointer-keyed texture replacements are not used.
* Not covered: a copy buffer reused by data that arrives without any DC flush or store (for example a DVD
  read, which the game prepares with `DCInvalidateRange`; that call is not hooked, because games call it on
  copy buffers before reading them). No such case has been seen.

Screenshot tooling: `import -window` of a covered window is black, and another agent's game window was
covering this one. The scratchpad's `w1/redirect.py PID` composite-redirects the game's X window (offscreen
backing pixmap, `XCompositeRedirectWindow`), so screenshots work while other windows cover it.
`w1/run.sh LOG ARGS...` wraps a run with it. New Game sequence (fresh save dir): `--input 2500:a:8 --input
3000:a:8 --input-every 9200:400:a`; the first ADV window appears around frame 14000.

Checks: `tools/abi_check.py build-w1` 0, `--O0` 0; `tools/gfx_test/sdk_abi_check.py build-w1 build-w1` 0
mismatched calls (129 bridge functions, 1111 sites).

## First SLG battle (dev route, `--sequence`)

No usable built-in jump: `DISK1/TEST` holds only `test.msb`, and the debug sequence-select menu in
`GnkAssistPermanence` (`text_800160D8.cpp`) was not used (it needs the debug permanence). `--sequence N` (DEV, `main.cpp`) lets
New Game start ADV sequence 1010 as usual, then after 120 frames does `GnkSetNextSequence(N)` +
`GnkChangeSequence()`, the soft change an ADV script uses to hand over to a battle. 2001 = first battle
(Liberty Island, `slg_ev0101`). The ADV start is needed. The SLG entries 2001-2004 in `GnkSequenceTable`
carry memmap 0 and inherit the ADV memory layout. Started straight from the title, they run under the title
layout: the HyObjManager heap is too small (2 MB event sub-heap from `SlgEvent_AllocAbrHeaps`),
`HyObjManager_CloneChunk` fails, and `Cannot attach resource: Abr = slg_ev0101_01_000.abr` loops.

Run (fresh save dir): `--input 2500:a:8 --input 3000:a:8`, A every 400 frames from 9200 to 11600, A every 60
frames from 12000 to 21600 (opening event dialogue), `--sequence 2001`. The player turn
(`MYTURN_STAY`) starts around frame 22000. `--key F:NAME[:LEN]` (new) pushes SDL key events. aurora binds
WASD to the Nunchuk stick (the default device without a gamepad), which `--input` cannot express.

Fixes on the way (decomp, all PC-only):
* `SlgSeq_Create` (`text_801A21C8.c`) was `void`; the sequence table reads r3 (the PPC tail call returned
  `SlgRoot_Create`'s object). Same class as "Return values that lived in r3".
* `AbkLightServer_PushLight`/`PopLight` (`text_80022370.cpp`): `HyLight_GetColor`/`GetColor2` copy 16 bytes
  (RGBA) into a `f32 vec[3]` → `__stack_chk_fail`. `vec[4]` on PC.
* Hy desc table (`text_803A9750.c`, `lbl_803DB9D8`..`lbl_803DBC38`): word 2 is two u16s (`HyDescTable_Select`
  reads `u16 f8` = layer count) → `SWV_U16PAIR`. Without it the count read 0/garbage and `IzMaterial_Apply`
  dereferenced a NULL texture layer in the opening event.
* FourCC node tags passed through `__lwbrx(&tag, 0)` (54 sites in the SLG files `text_8014B318.c` ..
  `text_8015EFD8.cpp`, `text_8007CB78.c`, `text_801E0474.cpp`: `SLTB`, `SLTC`, `SLKA`, `AGSK`, `ADCA`, ...):
  the constant is written as a PPC-order word, so the byte-reversed load gave the wrong key on x86 →
  `SWV_FOURCC(...)`. Symptom: `HySprData_FindNode` returned -1, `SlgArmsSprite_CoordinateSprite` crashed on a
  NULL bone when the battle UI appeared.

State reached: opening event plays through with models, BGM and dialogue. Player turn (`MYTURN_STAY`) has
the ARMS gauge and the command wheel. The stick (`--key F:W:LEN`) enters `MOVE`; the unit moves and the move
gauge drains.

Fixed (fourth pass): MOVE did not translate the unit. The stick, `SlgPadSys_CalcStick`, the camera-relative
direction and dt were all correct (instrumented: `dir = (0, 0, -5)` per frame, `dt = 1`). The movement was
zeroed in the collision step: `fn_801C92AC` → `fn_801BB434` → `CollQuery_Begin` hit a capsule with a NaN
normal and depth, and the NaN then spread to every unit's `f3BC`. Cause: `CollSphereCapsule`
(`text_80061188.cpp`) passes `&sp98` to `IzPointSegmentDistance`, which reads `{start, direction}` as one
32-byte block. On the PPC `sp98` (start) and `spA8` (direction) were adjacent in the frame; on the PC they are
separate locals → on PC they are one `Vec4 swv_seg[2]`. Class: stack locals the original laid out
contiguously and passed as one block.

FourCC scan (fourth pass, scratchpad `tools/fcscan.py`): every 8-hex-digit constant with 4 printable bytes
(at least 2 letters) in `src/`, classified by context. Wrapped in `SWV_FOURCC`: 664. Raw: 365 stores (344
are `->f0 = 'XXXX'` object signatures set in ctors), 83 call arguments (`GnuChunk_Find`/`FindNth` 66, which
swap inside the helper on the PC; `IzFourCC` 9 type tags stored raw in MlSfd objects; `swap32` 6, which
swaps on the PC), 52 table entries (text tables, MSL/HBM/CRI data, `GnuChunk_Find` casts), 10 raw compares
(9 in `CRI/`, which the PC build does not compile; 1 in the non-PC branch of an `#ifdef`). Cross-check:
no constant is stored raw and compared wrapped, or the other way round. Byte-reversed loads
(`__lwbrx(&v, 0)`, 728 sites): every one whose variable is assigned a constant now gets a `SWV_FOURCC`
value, apart from data loads. One remaining bug fixed: `text_8016678C.cpp` (`for (id = 'SLSA'; ...; id += 2)
tag = id;` → `SWV_FOURCC(id)`, the same tags as the already-wrapped site in that file). The other
`__lwbrx(&tag, 0)` helpers (`SwapTag`, `SwapInitTag`, `swap32`, `SwapId48220`) only ever receive
`SWV_FOURCC` arguments.

Fixed (fourth pass): `ATK_NORMAL` → `*** stack smashing detected ***` in `SlgUnit_OnMsg16` (`text_801BC2B8.c`).
The file declares `S3_801AE0DC HyVecToAnglesV(void *)`, a struct return, and calls it through a cast,
`((void (*)(void *, void *))HyVecToAnglesV)(out, v)`. LLVM folds the cast back into a direct call and keeps the
declaration's `sret`. On i386 the caller then expects the callee to pop the hidden pointer (`ret $4`) and
re-subtracts 4 from `esp`; the real `void HyVecToAnglesV(out, v)` does a plain `ret`, so `esp` ended 4 bytes
low, and the canary check and return address were read from the wrong slots. On the PC the declaration is
now `void HyVecToAnglesV(void *, void *)` in `text_801BC2B8.c`, `text_801AE04C.c` (2) and
`text_80189FE0.c`; `text_801B7410.c` already had it. Mechanical check over the PC binary
(`objdump -d`): a `call X` followed by `sub $0x4,%esp` with no push after it, where `X` never does
`ret $4`. Before the fix this found 4 game call sites (all `HyVecToAnglesV`), after it 0. The reverse check
(callee does `ret $4`, caller does not compensate) finds only aurora/xxhash tail calls.

## Fifth pass: collapsed SLG models, autobattle, stack-local scan

### Fixed: SLG unit models collapsed / not animating (KFMO channel mask)
`HyMotionData_Load` (`text_8038DC78.cpp`) converts each node track's 64-bit channel mask with the Wii idiom
`r.w[1] = __lwbrx(&w[0]); r.w[0] = __lwbrx(&w[1]); p->f0 = r.q` (a full 8-byte reverse on the Wii). On the PC
`__lwbrx` is a plain load, so this only exchanged the two halves: the mask `0xefe0000000000000` (x y z, rot x y z,
scale x y z) became `0x00000000efe00000`. `IzCurve_EvalChannels` walks the mask from bit 63, so every channel
landed 32 floats further on (in the following nodes' slots) and each node kept its zero/identity defaults.
Units drew in a folded, partly-underground pose. Fix: on PC, store the u64 unchanged. Logged with a TEMP print of
the masks at load (before: `00000000efe00000`/`00000000ef000000`, after: the high bits).
Scan (`grep` for `w[1] = __lwbrx` / `w[0] = __lwbrx` recombinations): 7 sites. 5 are the `SwapU64*` helpers,
already identity on PC. The 2 in `text_803AA360.c` split the result back into two u32 (`IzVu_ConvertGsAlpha(x, y)`),
which gives the right halves on PC as well. This one was the only site that stores the recombined u64.

### Dev option `--autobattle` (`src/main/dev_autobattle.cpp`)
Input only: each presented frame it reads the battle from the game's own structures and returns buttons plus a
Nunchuk stick that main.cpp feeds through the `--input` path (`swv_input_inject`) and the new
`swv_input_inject_stick` (platform/gfx/src/input.cpp: overrides `ex_status.fs.stick` on channel 0). It never
writes game memory. The offsets it reads are documented at the top of the file:
- `gSlgWork` +0x228: unit list; +0x3B4: unit count; +0x30AC: last stick direction in world space.
- Unit +0x90: index; +0x94: character id (100 and above are enemies); +0xBC: position; +0x400: the current state
  task, whose +0x50 is the state id (`SlgUnitStateNames`).
Behaviour:
- The player unit in MYTURN_STAY / MOVE / LOCKON steers toward the nearest enemy not in DESTROY. The camera yaw is
  calibrated from the game's own stick → world mapping, and the unit detours sideways when it is stuck.
- Within 32 units it presses A (lock-on), then A again in LOCKON to attack.
- A LOCKON that does not resolve in 4 s, a lock-on that never comes, or 15 s in one state: give up and end the
  turn with - (the ARMS command menu: Return / End Turn / Information / Situation; it opens in MYTURN, LOCKON and
  MOVE, `SlgArmsCommandMenu_PadProc` trigger 0x80080 = Minus / Classic X), then Down + A ("End Turn"). + is the
  system pause menu (Option / Discontinue / Help / Resume).
- Units seen in DESTROY are no longer targets, though they stay in the list for a while. Before this,
  pressing A next to a destroyed unit locked on to self with "Healing", and A does nothing on a full-HP target:
  `fn_801A4B90`-style LOCKON handler, case 4 requires HP < max.
- When no player unit is active (events, messages, enemy turns, ADV), it presses A every ~0.7 s, from sequence
  1000 on.
- Every 120 frames it logs a unit table (`[auto] ...`).
Usage, fresh save:
`--input 2500:a:8 --input 3000:a:8 --input 9200:a:8 ...` (New Game) `--autobattle --sequence 2001`.

### Static scan: stack locals smaller than what the callee touches (`scratchpad/tools/localsize_scan.py`)
Generalises the `CollSphereCapsule` finding:
1. IR of all 634 game TUs (`-O1 -fno-inline -emit-llvm -S`, same flags otherwise).
2. A per-function, per-pointer-parameter summary of the bytes accessed at constant offsets: loads, stores,
   constant memcpy/memset, i8/typed GEPs, ptrtoint round trips, and calls through the callee's summary, iterated to
   a fixpoint. Local-linkage callees are skipped, since -O1 may rewrite their signatures.
3. Each call that passes an alloca (+ constant offset) smaller than the callee's extent is reported.

Before: 28 findings in 17 functions; the old `CollSphereCapsule` is detected. After the fixes: 0. Fixed, all on PC
only:
- **Two locals that the Wii frame laid out back to back, read as one block.** On PC they are now one array or
  struct with `#define` aliases:
  - `CollSphereCapsule`
  - `IzCollObbCapsule` (copy1/copy2)
  - `fn_801ABB94` (q2/v line)
  - `fn_801AC0AC` (m18/m28 line)
  - the five `*_CheckCollision*` functions, where `info` + `work` form one 0x88-byte SlgCollisionObj: Meteorite,
    QuickSand, Garan1005, IwaB, Sagiitta.
- **Locals one element short.**
  - `SlgUnitIwaCan_OnMessage` and `SlgUnitIwaCanStateLockon_Phase2Pre`: `f32 sp8[2]` → `[3]`.
  - `SlgUnitTn2GodStateGenerate_GenerateUnit` and the two `Ukikumo` generate ctors: `s32 rot[3]` → `[4]`, since
    GenerateUnit reads a Vec4.
  - `MrsMosaic_Phase3Pre`: `u8 obj[0x14]` → `0x18`, since GnuEnvChange uses f14.
  - `HyDrawArrowDir`: `M2C_UNK sp8` → `f32[3]`.
  - `fn_8013F7CC`: `{a, b}` → `{a, b, c}`, for IzMtx_Get/SetTrans.

### "A turn can't be ended" (user report) — controls, not a port bug so far
- The ARMS turn menu (Return / End Turn / Information / Situation) is opened by **Minus** (Classic: X):
  `SlgArmsCommandMenu_PadProc`, trigger mask 0x80080, accepted in MYTURN, LOCKON and MOVE.
- **Plus** opens the system pause menu (Option / Discontinue / Help / Resume).
- Button mapping checked: `IzPadServer_MapButtons`, with the PC u64 word order of its button state at 0x10. Nunchuk
  layout: A → 0x10, B → 0x20, 1 → 0x10000, 2 → 0x20000, + → 0x40000, − → 0x80000, C → 0x40, Z → 0x200; game masks
  0x100010 / 0x200020 are A / B for remote | classic.
- Lock-on without an enemy in range selects your own unit with "Healing". The LOCKON input handler (case 4) only
  requests RECOVER if the target's HP is below max, and B is not handled there. So A appears to do nothing on a
  healthy unit; Minus → End Turn gets out.

### State of the first battle (fifth pass)
`--autobattle` plays several rounds:
- Player turns: move, lock-on, attack, end turn.
- Enemy turns: BOOT / GUARD / YELL / END_TURN.
- Damage, and DESTROY with the unit pulled out.
- Attack and guard effects.

Open: the mid-battle event (`slg_ev0102.asd`, `slg_ev_00_rache.msb`, the boss Garan appears and hits Subaru)
reaches a message window with Ratchet's portrait and no text, then holds on Subaru's damaged STAR for as long as
the run lasts (16k+ frames). Effects keep animating, and the Abk players keep running (looping, `lim -1`). A
presses do nothing.
- The script contains the LIPS choices ("(Save the Captain!)", "I can't abandon my teammates!", ...) and
  `PadWait`, `ClearClick`, `GetClickCountAll`.
- So this is probably a LIPS / timed-choice prompt whose UI or input never comes up: possibly the pointer-click
  kind, or the analog kind.
- B in LOCKON, checked against the PPC asm of the unit input handler `fn_801A4B90` (text_801A3E10.cpp). All its
  pad tests load the low word of the u64 trigger/hold masks (`lwz 0x84` / `0x7c`, the PC's native u64 low half,
  as the decomp has it):
  - trigger bits 1/2: wheel up/down;
  - trigger bits 4/8: switch target;
  - 0x200040: YELL;
  - 0x300: GUARD;
  - A 0x100010: confirm, refused while B (hold 0x20) is held.
  
  There is no B-trigger test (`rlwinm …,26,26` appears only on the hold word), so B is not a cancel on the Wii
  either; it is the dash modifier. The way out of a lock-on is the stick (RequestState MOVE, if the move gauge
  allows) or Minus → End Turn. See docs/controls.md for the default keyboard and gamepad bindings.

## Session 6 (interrupted)

Stopped for a machine reboot. Nothing from this session is committed. Decomp: no changes (all TEMP
instrumentation removed). Port: this section, `docs/controls.md`, and the helper scripts in `tools/` listed
below.

### Mid-battle event hang (`slg_ev0102.asd`, first battle, sequence 2001): established so far
- **Trigger.** It fires mid-battle at ~frame 30000 in two `--autobattle` runs (A6, A8). The battle's path is
  timing-dependent: in another run it had not fired by frame 37000.
- **What happens.** At the event start:
  - all units are released;
  - `slg_ev_00_rache.msb` (MSCR script + strings) and `slg_ev0102.asd` load;
  - "(PILM)/MARS:Lipsync id'2001' read succeed";
  - BGM 10 starts.
  The event then plays: Garan appears, Cheiron says "What is that?!", and Subaru's STAR is hit.
- **The hang.** At ~34200 a message window opens with a portrait (brown-haired character) and **no text**. The
  scene then holds on Subaru's damaged STAR indefinitely (16k+ frames). Effects keep animating, and A presses
  do nothing.
- **Abk players are not what blocks it.** All are looping with no time limit (`lim -1`) and no pending event
  callbacks; a temporary print in `AbkPlayer_Update` showed this.
- **The SLG event-script layer is not waiting either** (`SlgEventScrInst*`). A gdb dprintf trace over all 143
  `SlgEventScrInst*` functions showed only the usual per-frame polls (CheckState, GetActive*, ...) and no Abs
  wait commands.
  - Caveat: in that gdb run the event itself had not fired yet, so this must be re-done while hung.
- **The msb** contains the LIPS choice texts ("(Save the Captain!)", "I can't abandon my teammates!", ...) and
  script function names `PadWait`, `ClearClick`, `GetClickCountAll`, `GetClickCountPackage`. Candidates:
  - a click/mash or pointer LIPS waiting for input that the PC never delivers (pointer/IR or shake);
  - or the message whose text failed to load or look up. Point raised in review: the text should appear *before* any
    choice, so the empty window is itself a symptom.
- **Not yet done.** Identify the pending MSCR command. A per-instruction trace was being run when the session
  stopped. The place to hook it is `ScrHandle_ExecInstruction` (decomp `text_800A2FC0.c`), right after
  `p->f298 = value;`. Print `code`, `value` and the command name at `*(u8 **)((u8 *)p + 0x2B0) + 0xC`, gated on
  `gGnkSequenceId >= 2000`. This logs each script instruction once when it starts; the last one logged before the
  hang is the pending command.

### B in LOCKON: settled from the PPC asm (`fn_801A4B90`, text_801A3E10.cpp)
All pad tests in the unit input handler read the low word of the u64 pad masks (`lwz 0x84` trigger, `lwz 0x7c`
hold), the same as the decomp's u64 tests on PC:
- trigger bits 2 / 1: rotate the action wheel (D-pad);
- 8 / 4: switch target;
- 0x200040: YELL;
- 0x300: GUARD;
- A 0x100010: confirm, refused while hold 0x20 (B) is held;
- the stick: back to MOVE when the move gauge allows.

There is no B-trigger test on the Wii either (`rlwinm …,26,26` occurs only on the hold word), so B is the dash
modifier, not cancel. The turn menu is Minus (Classic X). The button mapping per device is checked in
`IzPadServer_MapButtons`, including the PC word order of its u64 state at 0x10. See `docs/controls.md` (new) for
the full default keyboard and gamepad mapping and the battle roles.

### State of the other items
- **Motion-mask fix.** Committed earlier (`HyMotionData_Load`). The episode 2 3D map and the event models were
  NOT yet re-checked after it.
- **ASan pass.** The CMake options exist (`SWV_GAME_EXTRA_FLAGS`, `SWV_EXE_EXTRA_LINK_FLAGS`). `build-asan` was
  configured and then deleted, never built.
- **Battle completion.** Not reached: it is blocked by the event hang.

### Resuming (commands)
Helper scripts are now in the repo:
- `tools/localsize_scan.py`: stack-local-size scan over LLVM IR. To make the IR: take the `swv_game` compile
  commands from `ninja -C build-g -t commands sakurawars5`, replace `-O2 -g` with
  `-O1 -fno-inline-functions -fno-inline -g0 -emit-llvm -S`, and send `-o` to `DIR/NNNN.ll`. Then run
  `python3 tools/localsize_scan.py DIR`. Expected result: 0 findings.
- `tools/fcscan.py`: FourCC constant classifier over `src/`.
- `tools/dev_runs/`:
  - `runlong.sh NAME FRAMES SHOT_EVERY ARGS...`: fresh save; screenshots and log in `$SWV_RUN_DIR`, default
    `/tmp/swv_runs` (the script's default).
  - `runsave.sh`
  - `gslg3.sh NAME FRAMES GDBSCRIPT ARGSFILE [ARGS]`: gdb run, adds `--sequence 2001`.
  - `redirect.py` / `w1_run.sh`: composite-redirect so a covered window still screenshots (removed since:
    screenshots are read back from the GPU).
  - `dectex.py`
  - `g10.gdb`: dprintf on all `SlgEventScrInst*` functions.
  - Input files:
    - `args40.txt`: New Game, A until frame 16000.
    - `argsb.txt`: New Game, A until frame 11600.
    - `argse.txt`: argsb + A every 60 frames to 22400.
    - `argsf.txt`: argsb + autobattle, with the tutorial prompt answered "No thanks".

Reproduce the hang (~9 min real time):
`tools/dev_runs/runlong.sh A 45000 600 $(cat tools/dev_runs/argsb.txt) --autobattle --sequence 2001`
Then look for `ev0102` in `$SWV_RUN_DIR/A.log`, and for the frozen view of Subaru's STAR in `shots_A/` from
~frame 34000.

Next steps, in order:
1. Add the ScrHandle_ExecInstruction trace above and reproduce. Find the pending MSCR command and why its message
   text is empty: the message id or label lookup in the msb, FourCC or offset handling, or a dropped argument.
   Compare with the ADV LIPS path, which works in episode 2.
2. If it is a click/mash LIPS, check its input path on PC (pointer/IR, shake) through the bridge.
3. Finish the battle, then the results screen, then back to ADV.
4. Re-check the episode 2 3D map and event model animation.
5. ASan: `cmake -S . -B build-asan -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchain-i686-linux.cmake
   -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DSWV_GAME_EXTRA_FLAGS=-fsanitize=address;-fsanitize-recover=address;
   -fno-omit-frame-pointer" -DSWV_EXE_EXTRA_LINK_FLAGS=-fsanitize=address`. Run with
   `ASAN_OPTIONS=halt_on_error=0`. This rebuilds Dawn etc.; build-g is 3 GB.

## Session 7

Started from `6a8fd26` (port) / `0c3ee4b18` (decomp `pc-port`) after the reboot. Scratchpad run dir:
`$SWV_RUN_DIR = <scratchpad>/runs`. Nothing is committed in this session (commits are made after review).

### `--autobattle` fixes (dev tool, input only)
Two ways the autoplay stalled the first battle before the event was ever reached (seen in runs A1/A2):
- **Blind End Turn sequence.** Minus / Down / A on a fixed 150-frame cycle landed on "Information" once and then
  sat in the Information window for 15k frames. It now reads the turn menu (`gSlgUnitSys->f80`,
  `SlgArmsCommandMenu`: `+0x4C` state, 0 closed / 4 selecting; `+0x50` cursor, 2 = End Turn, the case that calls
  `SlgUnit_RequestState(unit, 5 /*END_TURN*/)` in `SlgArmsCommandMenu_Decide`): Minus while closed, Up/Down until
  the cursor is on End Turn, A; B if a child window is open.
- **Message window over a MYTURN unit.** After a kill the unit is back in MYTURN while its "Yeah! I did it!" line
  waits for A. The autoplay only pressed A when no player unit was in control, so the line stayed up; with the
  menu-aware End Turn, Minus then opened the message log instead. It now tests the message unit's busy bit
  (`MrsGetUnit(0x1000)->f4 & 0x80000000`, the same test `AdvScrInst_Print` waits on) and only presses A while
  it is set. The `[auto]` line logs `mes` and `menu state/cursor`.
- **Camera yaw calibration.** `SlgPadSys_CalcStick` only re-derives the world direction at `gSlgWork+0x30AC` when
  the stick starts, stops or turns by more than a threshold; otherwise the value is the latched previous one.
  Sampling it every frame gave a random yaw and the unit ran in circles for 12k frames (run A3). Now only the
  frame after a released → pushed transition is a sample, and the stick is released for 2 frames in every 45.
- A unit that gets nowhere for 40 s of its turn ends the turn.
- **`--fast-from F[:HZ]`** (main.cpp): frame-scheduled `--input` start at 60 Hz, then HZ frames per second. With
  no limiter the game mostly spins (movies, voices and loads take real time: 1500 fps, 70k frames without
  progress); 300 Hz plays the battle about 5x faster. Reproduce command used from here on (hang at ~frame 35500,
  5.5 min): `tools/dev_runs/runlong.sh A 42000 600 $(cat tools/dev_runs/argsf.txt) --sequence 2001 --fast-from
  16000:300` (`argsf.txt` answers the tutorial prompt "No thanks"; with the default answer the tutorial movies
  play first).
- Process control: the game's `comm` is not `sakurawars5`, so `pkill -x` does nothing and `pkill -f sakurawars5`
  also kills the calling shell; `pkill -f '^build-g/sakurawars5'` works. Two instances ran at once for a while
  because of this (they share the save dir and the screenshots of the covered one are black).

### Fixed: mid-battle event hang (`slg_ev0102.asd`) — Abk player callback called through mismatched pointer types
**Pending command.** Per-instruction trace (TEMP `OSReport` in `ScrInst_Init`, removed): the last instruction
started by the event script before the hold is `slgAbsSynch` (code 0x4211), after `Face`, `Print` x5, `Meswin`,
`slgAbsSynch`, `slgSysSeLinkSimpleNotice`, `slgSysVibrationPlay`. So the script is not in a LIPS or pad wait
(`PadWait`, `ClearClick`, `GetClickCount*` are just names in the script's shared function table); it waits for
the scene (`.asd`) timeline to reach synch point 16. The empty message window is the `Meswin` that the script
issued before the synch: the next `Print` comes after it.

**What the scene was waiting for.** `AbsManager_Synch` is a rendezvous: the script marks its side, the scene
timeline (`fn_800C6EC8`, text_800C3114.cpp) marks the other when it reaches a type-13 item with the same id. TEMP
print of the item that blocks the timeline:
`scene 13 link 0 item 0/2 type 10 f14=0 f18=0 flags=30000026 msg=3,0`. Type 10 waits for an Abk *message* with
`gAbsMessageArg1 == 0 && gAbsMessageArg2 == 0`. The last message received was `(3, 0)`, and 3 is not an argument
at all: it is the *kind* code that `AbkAction606_CalcUpdate` (the Abk "message" action) passes first.

**Root cause.** The Abk player callback (`AbkPlayer +0x84`, installed by `AbsPlayer_Start` with
`AbsMessageCallback`; scenes and actions reach it as `->f74` of the player's sub-object at +0x10) has five call
sites. On the Wii all pass `r3 = kind, r4 = a, r5 = b, f1 = time`. The decomp typed the pointer differently at
each:

| site | pointer type in the decomp | PC before | 
|---|---|---|
| `AbkAction606_CalcUpdate` (text_800500B0.c), kind 3: timeline message | `(f32, s32, s32, s32)` | callee saw `(bits(time), 3, a)`, so `Arg1 = 3`, `Arg2 = a` |
| `AbkScene_CreateObjectTree` (text_8001BB20.cpp), kind 2: object created | `(f32, s32, s32, s32)` | same shift |
| `AbkPlayer_CreateScene` (text_8001A024.cpp), kind 1: scene created | `(s32, s32, f32, s32)` | `Arg2 = bits(time)` |
| `AbkPlayer_Update` (text_8001A024.cpp), kind 0: timed event | `(s32, s32, s32)` | ints right, notice time = stack garbage |
| `AbkAction603_CalcUpdate` (text_80050468.c) | `(s32, s32, s32, f32)` | correct (fixed in an earlier pass) |

The callee is `AbsMessageCallback(s32, s32, s32, f32)` (the signature an earlier pass gave it on PC because its
`bctr` hands f1 on to `SlgEvent_SimpleNoticeCallback`). `tools/abi_check.py` only sees direct calls, so the four
pointer types were never compared with it. Checked against the PPC asm of all four sites (`li r3, kind`,
`lwz r4/r5`, `lfs f1`, `mtctr r12; bctrl`). Fix (decomp, `#ifdef TARGET_PC`): all four call
`((void (*)(s32, s32, s32, f32))cb)(kind, a, b, time)`. The other two functions ever stored in that field,
`AmvMap_AbkCallback(u32 kind, s32 a)` (the episode 2 map: kind 3 plays SE 0x4E57 / sets conductor flag 0x15) and
`SlgUnitAbk_CallbackThunk(s32, s32, s32)`, take the same leading ints; before the fix `AmvMap_AbkCallback` could
never see kind 3 either, so the map's message-triggered SE and flag were dead on PC.

**Why LIPS looked like a suspect and was not.** ADV LIPS in episode 2 goes through `AdvScrInst_Lips` and never
touches Abs messages; nothing here depends on the pointer or a shake.

**New scan: `tools/indirect_call_scan.py BUILD_DIR`** (class: *indirect call whose pointer type disagrees with
the functions stored in the pointer*). -O0 IR of all 633 game TUs; every indirect call site (1002; 31 pass a
float/64-bit value) against every address-taken definition (4588), by argument class, in two domains (vtable
dispatch wrappers vs. functions in global tables; other sites vs. functions whose address is taken in code).
- A: address-taken function with a float parameter that no site of its domain can call correctly.
- B: site passing a float that no function of its domain reads from that slot.
- C: review list of the raw callbacks with a float parameter (5: `AbsMessageCallback`,
  `SlgEvent_SimpleNoticeCallback`, three `IzVu_*ToF32` converters). A site that *drops* the float is not
  detectable by signature, so these are checked by hand and recorded in `REVIEWED_C`.

Before the fix: A 0, **B 3** (the two `fwww` sites and the `wwfw` site), plus the dropped-float site found by
reading the remaining sites of the same field. After: **A 0, B 0, C 0**. The 81 vtable functions with a float
(`(this, s32, f32)`, the `AbkAction*_Calc*` family fixed in session 2) all have matching dispatch wrappers.

### Battle 2001 after the fix (task 2)
With the callback fix the event plays through (scenes 13..18, synch ids up to 23; `[abs] message(3, 0, 0, …)` now
arrives as kind 3 with `(0, 0)`), Ratchet's lines print, and the battle resumes with Subaru and Cheiron as
controllable units and a joint-attack tutorial.

More `--autobattle` work was needed to get through the ground phase (all input only):
- **"End Turn" greyed out.** `SlgArmsCommandMenu` disables it (`+0x194[2] = 1`) while the unit is in MOVE with
  unit flag `+0xAC & 0x400` (standing where it may not stop, e.g. overlapping another unit). The autoplay closes
  the menu with B and backs away from the nearest unit for 90 frames, then tries again.
- **Blocked before leaving MYTURN.** The map has a raised platform and stairs. Pushing straight into a wall never
  enters MOVE, which the first version took for "move gauge empty". Now any 20 frames of pushed stick without
  movement start a detour (90 degrees off the target direction, 45 more each time it is blocked again; the side
  alternates and the length doubles from 60 to 480 frames while detours bring it no closer). Eight blocked
  directions in a row end the turn.
- **Unit indices are reused.** The event releases and re-creates the units; a new enemy got the index of one
  seen in DESTROY earlier and was ignored as dead for 67k frames. The dead table is keyed by index + object
  pointer + character id and cleared when the unit list is empty.
- `SWV_AUTO_VERBOSE=1` logs the controlled unit every 6 frames (`[autov]`: state, position, buttons, stick, yaw,
  target distance).

Ground phase result (run C4, `--fast-from 16000:600`, ~400-500 fps): all 12 ground enemies destroyed by frame
~60000; the phase-end event follows (monitor screen with Ratchet, the STAR's transformation, Garan around the
Statue of Liberty), then the **aerial phase** starts at ~64400 with a "would you like some advice for flying and
fighting in the air?" prompt and the flight tutorial. Units now: 3 STARs, the boss as 8 parts (character ids
1000..1008 at (100, -800)) and flying enemies (id 106).

Aerial phase, state reached (not finished):
- Run C4 (no cheats, 300k frames): 3 boss parts (ids 1001, 1002, 1003) and one flying enemy destroyed, then no
  further kills from ~frame 155k to 300k.
- Run D (`--god --attack 10`, as asked for in review; 240k frames): ground phase done at ~78k, aerial from 81.6k, the same
  three boss parts gone by 129k, then no further kills for 110k frames. Left: ids 1000, 1008, 1004, 1005, 1006,
  all at (100, -800).
- The autoplay steers in the ground plane toward the unit position and locks on within 32 units. The remaining
  parts share one position inside the boss's hull, so the STARs circle it at 600-800 units and never come within
  the lock-on distance it assumes; it does not handle altitude or the flight lock-on range. Nothing in the logs
  points at a port bug here (states, turns, damage and events keep running; no error output), but that is not
  shown either: **victory, the results screen and the return to ADV were not reached.**
- Screenshots of run D are black (another window covered the game); the kept ones are from C4. New helper
  `tools/dev_runs/runredir.sh` wraps a run with `redirect.py` so this cannot happen again.
- Seen on the way: the message window's portrait disc is plain blue for the radio lines in the phase-end event
  and the flight-advice prompt (`battle_aerial_72000.png`). Not investigated; it may be intended (no portrait for
  a radio voice) or a missing texture.

### Running without the desktop: `tools/dev_runs/runheadless.sh`
During the session the developer's desktop was in use by a person playing; the automated window got minimised and every
`import -window` failed (`screenshot ... (FAILED)`: a minimised or covered window cannot be captured, and
`redirect.py` does not help for an unmapped window). Automated runs now go to a headless weston + Xwayland
display (`weston --backend=headless --renderer=gl --xwayland`, display `:1`; a second one on `:2` allows two runs
at once) with `SDL_AUDIODRIVER=dummy`, from a private copy of the executable so `build-g` can be rebuilt while a
run is going. Vulkan (radv) works there through DRI3. Plain `Xvfb` does not: Dawn picks another adapter and dies
with "Produced invalid SPIRV". `runredir.sh` (redirect.py wrapper) was kept for runs on the real desktop (removed since).

### Reaching episode 2 for the regression check
- Episode 1 with `--autobattle` (A through the text; `--fast-from 12500:300`) ends at the intermission menu
  (sequence 100, "Eyecatch Interface": Save / Condition / Friendship / Option / Go to Title / Resume) at about
  frame 99k. The autoplay does not act there (sequence < 1000), so nothing was saved.
- Shorter: `--sequence 1020` ("Adv # 2 - 1") from New Game. Episode 2 then starts with default flags; its first
  scene has the LIPS choice "do you know how to use the Cameratron? If not, I'd be happy to show you!". The
  autoplay's A (every 44 frames) confirms the first option, and the tutorial that follows is interactive (stick,
  zoom, focus, shot in turn; "Hellooo? That's a different button entirely!"): two scout runs sat in it. The
  autoplay now leaves A alone while the LIPS unit (`MrsGetUnit(0x1002)`, busy bit) is active, so timed choices
  run out as they did with the slow A taps of the earlier sessions; after 3000 frames it presses A anyway.

### Session 7 end state (wrapped up on request)
- **Regression check of the motion-mask fix in the story: NOT done.** Episode 2 was reached three times
  (`--sequence 1020`), but each run stopped in the Cameratron tutorial of its first scene, before the
  free-movement map or any event model. The autoplay got two additions for it, neither of which gets through:
  it leaves A alone while the LIPS unit is busy (the tutorial started anyway: "Okay, sure!"), and it cycles the
  Cameratron's controls while camera unit 0x1009 is busy (the camera view does move, the tutor keeps repeating
  "Use the Control Stick to move the Cameratron" / "That's a different button entirely!"). Both are unproven
  dev-tool code. What was seen of 3D models this session is battle-only: ground units, the event models of
  `slg_ev0102` and of the phase-end event, and the flying STARs are upright and animate in the kept frames.
  Next: answer the Cameratron LIPS with the second option by a timed `--input` (real-time start), or play the
  tutorial by hand once and keep the save.
- **Battle 2001 by autoplay: not finished** (last run F, `--god --attack 10`, 420k frames: boss parts 1000, 1004,
  1005, 1006 left; kills at 93k, 97k, 177k, 192k, 260k, 314k after adding a lock-on attempt from a distance when
  blocked). A 1.5M-frame run was started and stopped at the wrap-up. Reported since: the battle has
  been played to its end by hand on this build.
- **ASan pass: not started** (no `build-asan` dir exists).
- No temporary tracing is left in the decomp (`grep -rn TEMPTRACE src include` = 0). Decomp changes of this
  session: the four call sites in `text_8001A024.cpp`, `text_8001BB20.cpp`, `text_800500B0.c`.
- Kept screenshots (scratchpad `runs/keep/`): `battle_C_60000.png`, `battle_C2_100800_subaru.png`,
  `battle_phase_end_event_62400.png`, `battle_aerial_72000.png`, `battle_boss_88800.png`,
  `battle_F_aerial_300000.png`, `ep1_intermission_menu.png`; `runs/after_event_40200.png`, `runs/hang_36000.png`.

## Session 8 — ai

### Fixed: CPU units (enemies and CPU-controlled allies) never attacked — narrow return value read as a full word
**Symptom** (battle 2001, user report): enemies and the allies before they become controllable only guard / yell /
end their turn; on the Wii they move to a target and attack.

**Trace** (TEMP `OSReport` in `fn_801C6F0C` and `SlgThinkCtrl_SelectTarget`, text_801C61A4.cpp, removed): the target
list is filled (`f280` = 4..8 entries with sane scores), `SlgThinkCtrl_SelectTarget` finds a cell and a path
(`result=1`, `found->fC == 1`), `CanSelect(3)` is 1 — and the attack think is still not added, so the code falls
through to `block_123` (YELL / GUARD by percentage) and END_TURN.

**Root cause.** The test is `(u32)value >= self->SelectCost(3)`: vtable slot 0x54 of the think controller, read as
`u32` (PPC: `bctrl; cmplw r28, r3`). The function in the slot, `SlgThinkCtrl_GetThinkCost`, is declared `s16`. mwcc
returns a narrow integer extended to all of r3 (`li r3, 1`). i386 clang only defines the low half in the callee
(`mov $0x1, %ax`) and leaves the extension to a call site that knows the type is narrow; this call site reads the
whole of eax, whose high half is stale. The cost of an attack was therefore some huge number and `value >= cost`
never held. (Costs 5 and 7, guard and yell, come from a `movswl` load + `idiv` and happened to be whole.)

**Fix** (decomp, `#ifdef TARGET_PC`): `SlgThinkCtrl_GetThinkCost` returns `s32` on PC. That covers the vtable call
and the Thinker overrides that forward to it declared `M2C_UNK`/`s32` (Doukoku1Custom1, Ahab, Tn2, EntAx); the
overrides that declare it `s16` keep working (they truncate and extend).

**New scan: `tools/narrow_return_scan.py BUILD_DIR`** (class: *definition returns i1/i8/i16, a caller reads i32*;
neither `abi_check.py` nor `indirect_call_scan.py` distinguishes integer widths). -O0 IR of all game TUs:
D = direct calls that use a wide result of a narrow-returning function, I = narrow-returning functions whose
address is taken (vtables, tables: review by hand). Before: `SlgThinkCtrl_GetThinkCost` (I), plus **D 26 / I 1**
elsewhere, all fixed the same way (definition returns the full word on PC):

| function | was | call sites reading a word | effect on PC before |
|---|---|---|---|
| `IzPadClient_GetRawAxis` (text_8037EDD0.cpp; also `IzPadClient_vtbl` slot) | `s16` | `GnkPadClient_GetAxis` (returns it as s32), `GnkPadClient_Update` (casts to s16: fine) | real: PPC `lha` sign-extends, PC emitted `movzwl`, so a negative raw axis came back as 65xxx from `GnkPadClient_GetAxis` |
| `IzPadClient_GetDeviceType` (same file) | `u8` | `MrsPad_GetDeviceType`, text_801732D0.c (SLG pad) | latent (callee happened to `movzbl`) |
| `IzTexInfo_GetWidth` / `_GetHeight` (text_80398158.c) | `u16` | 18 sites (Abk actions 611/613, MrsFaceObjParts_Draw, HyTexUnit_*, HySystem_BeginRenderTexture, ...) | latent (`movzwl`) |
| `HyCallback_RegisterRetrace` (text_80370188.c) | `u16` | `GnkVSyncInit` | latent |
| `AmvEvent_GetEventCount` (text_801EE264.cpp) | `u8` | `AmvConductor_SaveHsl` | latent |

After: **D 0, I 0**; `abi_check.py --O0` 0, `indirect_call_scan.py` A 0 / B 0 / C 0. `main.dol` sha1 unchanged.

**Verified** (`--sequence 2001 --autobattle --god`, no `--attack`; runs f3 and g1, 36k / 42k frames):
- `[SLG][State]`: CPU allies (units 1-3, chars 3/6/7) go BEGIN_TURN → MOVE → LOCKON → ATK_NORMAL / ATK_SPECIAL and
  destroy enemies; enemies (chars 100/102, units 6, 8, 9, 10, 11, 12) go LOCKON → ATK_NORMAL, units 10 and 11 with
  MOVE first. GUARD still occurs when no target can be reached from a cell in move range
  (`SlgThinkCtrl_SelectTarget` returns 0). Before the fix: 0 attack states for any unit but the player's.
- `[cheat] hit: char 100/102 -> char 1/3/6/7, HP change -10..-19 -> 0`: 21 lines per run; the player unit's HP
  field stays 88 for the whole run, so god mode's zero-damage path works for enemy hits.
- Frames (every 40): enemy turn camera, the 1-2-3 hit counter of its normal attack, ranged hits on the player unit,
  a melee enemy next to the player's STAR.
- The player unit (autoplay: MOVE, LOCKON, ATK_NORMAL, ATK_SPECIAL from the wheel) behaves as before. The wheel's
  Healing / Defense / Joint entries were not exercised by the autoplay.
- Not compared in Dolphin (the cause is unambiguous in the PPC asm).

Dev-run note: the fixed `--input` times of `tools/dev_runs/argsf.txt` for the "advice?" prompt miss when the machine
is loaded (the prompt came 250 frames early and autoplay's A took "Please do!", twice). Robust variant used here:
`--autobattle-quiet 13900:2100` plus, every 60 frames from 13900 to 15940, `down`, `down` (+12), `a` (+24).

## Session 8 — r2d

2D / story-scene rendering (play-test reports A–F, episode 1). Nothing committed. Run dir: `<scratchpad>/runs_r2d`
(scripts in `runs_r2d/scripts`, own headless weston displays). Decomp `main.dol` SHA-1 unchanged
(`bcac2ab2…`), `build-g` builds.

Reproduction without the battle: the "translucent characters after the battle" scenes are simply the first
*night* scenes of the episode. `--sequence 1013` (argsb inputs, `--autobattle --fast-from 12000:300`) shows the
garden party from frame ~12600; `--sequence 1011` has a CG with its transitions (CG out at ~13460).

### D + C: `MrsPalette_Apply` read the R,G,B,A palette bytes as a native word (decomp, fixed)
ADV planes (standing characters, CGs, close-ups) tint their 256-colour palette on the CPU before
`HyPaletteUnit_SetColors`: `MrsPalette_Apply` (text_80092DF0.c), modes 1 (per-channel gamma + gain: the night
tint), 2 (negative), 3/5/6 (grey / tinted grey), 4 (flat). Palette entries are `R,G,B,A` bytes in memory
(`HyPaletteUnit_SetColors` reads them bytewise), and the function loads each as a `u32` and uses
`c >> 24` = R … `c & 0xFF` = A (preserved). On x86 the word is `A,B,G,R`: the tint tables were applied to
A, B, G and R was kept. Night tint → alpha scaled by the red gain (0.47): **translucent characters (D)**;
negative → alpha inverted, red kept: **Ratchet red on cyan (C)**.
Fix (`#ifdef TARGET_PC`): `MRSPAL_BE()` = `__builtin_bswap32` on every entry load and store of modes 1–6.
Verified: 1013 garden party, Sunnyside and Ratchet opaque with the blue night tint (frames 12600–13500); the
mid-battle close-up of Ratchet is a clean negative (blue hair, pale background; run B5 frame 46080).
The same class in `GnuWipeTexture_Update` (`f274[...] = r << 24`, a palette built as words for
`HyPaletteUnit_SetColors`) was **not** changed: no texture wipe occurs in episode 1 (all `MrsWipe` there are
type 1, fade), so it could not be checked; on the Wii that word is `[r,0,0,0]` = R, on x86 it lands in A.

### GS ALPHA / CLAMP words of model materials were read in the wrong word order (decomp, fixed) — SHARED, affects 3D
`IzVu_SetGsAlpha` / `IzVu_SetGsClamp` (text_803A36C0.c) take the PS2 GS register as a `u64` and index its
`u32 w[2]` view with `w[0]` = high word. `SwapU64` is the identity on PC, so `w[0]` is the low word there:
`IzVu_ConvertGsAlpha(high, low)` got the halves exchanged, no `case` ever matched and **every model material
fell to the default blend (SRCALPHA, INVSRCALPHA)**; `IzVu_SetGsClamp` took WMT from the high word, so the
T wrap mode was always table[0]. Fix: `w[SWV_W64HI]`, `w[SWV_W64LO]`. This changes blending (additive etc.) and
T wrapping of all `IzModel` materials, including the 3D battle (r3d's area); battle frames of run B5 look
plausible (glows/explosions additive), no regression seen in ~70k frames.

### F: aspect ratio (platform/gfx/src/vi.cpp, main.cpp)
The game configures a 640x480 EFB/XFB (`VIConfigure` with the unmodified NTSC mode, `GXSetDispCopySrc
0,0,640,480`, Y scale 1) and draws into the viewport `0,16,640,448`: the 16-line bars above and below are part
of the picture, and the display is 4:3. aurora already letterboxes/pillarboxes and maps the pointer through
the same rectangle (`AURORA_VIEWPORT_FIT`, `wpad::map_pointer`), but only once a policy has been set; without
it the content framebuffer takes the window's shape (stretch). `swv_gfx_init` now calls
`AuroraSetViewportPolicy(AURORA_VIEWPORT_FIT)`. New dev option `--window WxH`. Verified by screenshots at
1236x1010 (picture 1236x927, centred) and 1400x600 (800x600, centred); `--screenshot*` unchanged. The pointer
mapping was read in the code only, not exercised.

### A: CG / pose transitions (aurora patch `cmake/patches/aurora-0003-exact-efb-copy-rect.patch`)
All `MrsWipe` of 1011–1013 are `GnuWipeFade`: after `Capture` the wipe draws **the previous frame** (the
per-frame EFB copy of `IzGxCopyEfbToTexture`, 640x448 from y=16) as a full-screen quad, opaque while the scene
is rebuilt and then with a per-frame alpha ratio: a feedback loop, not a stored snapshot. It must map 1:1.
At a content scale that is not an integer (any window but 640x480 multiples) aurora copied the enclosing
integer rectangle (`floor`/`ceil` of the scaled source) into a texture of the rounded size, e.g. 867 rows
into 865 at 1236x927: every iteration shrinks the held picture towards the centre (measured with the wipe
alpha forced to 255 in gdb: after ~14 iterations a strip of the new scene shows at the top). Before the
aspect fix the window's two axes had different scales, each with its own rounding; the reported "squish at the
centre" was not reproduced in exactly their window state, only this mechanism at 1236x1010 with FIT. Fix: `GXCopyTex` passes the unrounded rectangle,
the resolve samples exactly it (filtered blit when it is fractional). Same test after the fix: the held CG
stays put (top rows unchanged). At 640x480 the path is byte-identical (integer rect, plain copy).
Not emulated and not checked in Dolphin: the original's "goes off up left". A plausible source is the
console's pixel-centre offset in such a 1:1 feedback loop (from memory: GX samples slightly off the texel
centres, so each iteration shifts the old picture by a fraction of a pixel); here the fade is stationary.

### B: radio portraits (NOT fixed)
The portrait disc of radio lines is: a lit model with a 16x16 texture, material (0,0x33,0x66,0xff) — the
portrait sprite (128x128 C8) — a noise model (64x64 C4, material alpha 0x7f) — a scan-line model
(32x32 C4 with a 16-entry RGB5A3 palette: indices 14/15 = opaque grey/white lines, entries 0–13 opaque black;
material (0,0x4c,0x99,0xff)). All are drawn with (SRCALPHA, INVSRCALPHA); the last one is opaque and covers
the portrait. Ruled out: the palette fix above (other path), the GS ALPHA word order (still normal blend
after the fix: the register probably has a FIX value, which the game's own switch does not match either),
the 16-bit CLUT conversion (`IzTexConv_ConvertClut` is endian-correct; TLUT and texels dumped). Open
candidates: the draw order / Abk depth of the scan-line layer against the portrait (`AbkScene_Draw`,
`depth = attr.f42 + scene->f90->f38`; the three effect layers come from `AdvSetFaceEffect`, kinds 1–3), or an
Abk alpha track of that model that is not applied (its material alpha is a constant 0xff here).
Tools left for this: `kill -USR1 <pid>` dumps the GX state of the next two frames (main.cpp), the dump now
prints projection / position / texture matrices, whole palettes of ≤16 entries and the first tile of small
C4 textures; `runs_r2d/scripts/watch_blue.py` sends the signal when the blue disc is on screen (the event
frame is not deterministic).

### E: tile seams in a larger window (NOT fixed, narrowed down)
Reproduced at 1236x1010 in the "Taiga carries Ratchet" CG (run B6, frame 48900): one-pixel lines exactly on
the 64-texel tile borders (window x = 123.6·n), not at 640x480. The seam pixel is about a 50 % mix of the tile
and whatever lies below, i.e. the tile edge is half transparent there; the tiles are separate 64x64 C8
textures drawn with uv 0..1, linear filter, CLAMP (bridge and aurora sampler checked), no MSAA. Not found:
where the edge alpha comes from at fractional scales. The GS CLAMP fix above does not touch these (2D planes
do not use model materials).

## Session 8 — r3d (3D battle rendering: booster flames, afterimage flash, reflectivity)

Reference: Dolphin on a headless weston display, private user dir, pipe input (`Pipes/pipe1`, needs
`[Input] BackgroundInput = True`), GDB stub (`[General] GDBPort`, start with `-d`). There is a save on the image, so
A-mashing lands in ADV 1011; writing `gGnkNextSequenceId` (0x8056EC68) = 2001 and `GnkAssistPermanence +0x60` = 1
(`gGnkRootTask`(0x8056FD14)`->f44`) through the stub jumps to the first battle, like `--sequence`. Scripts are in the
scratchpad only (`runs_r3d/dstart.sh, gdbd.py, dbattle.sh`). Dolphin's stub: `m`/`M`/`Z0` work, a reply may be
preceded by a stale `T05` stop packet.

### 1. Booster flames replaced by a disc — FIXED (root cause: big-endian f32 vectors kept as C strings)
The flame is an Abk effect (model objects with actions 62/150/205...). Action 150 (billboard, `fn_8005EB34`,
text_8005E9F0.c) rotates the object so that its forward axis `lbl_803B7BA8` faces the camera. That constant is
`u8[16] = "\0\0\0\0\0\0\0\0?\200"`, i.e. the BE bytes of `{0, 0, 1.0f, 0}`; on x86 it read as a denormal, the
quaternion was garbage/identity and every billboarded effect quad kept its model orientation (flame cards seen
face-on as discs behind the nozzles, glow cards edge-on). `tools/be_tables.py` only knows `{...}` initialisers, so
string-initialised byte arrays were never audited. Fix (decomp, `#ifdef TARGET_PC`, LE byte order):
`lbl_803B7BA8` (text_8005E9F0.c, action 150), `lbl_803B7AF8`/`lbl_803B7B08` (text_80029178.c, action 612),
`lbl_803B7B58` (text_80038B54.cpp, action 101), `GnkDebugCameraUpVector` (text_8006633C.cpp),
`lbl_803BC268` (text_800F0654.cpp, `{0, 0, 146.0f, 0}`), and the BE s32 momlist id lists `lbl_803B9FB0`/`lbl_803B9FD4`
(text_800D1A60.cpp, read by `fn_800D8C1C` until -1: on PC the loop never found its ids/terminator).
Scan used: every `u8/char name[] = "..."` with control bytes (30 hits, 6 binary) and every unconverted
`u8 name[] = {...}` whose BE words look like floats/small ints (3 hits, 2 real). Verified: PC frames while a unit
moves now show the orange glow at the nozzles instead of discs, same look as Dolphin's dash frames.
Not a cause (checked): draw mode 4 / `f90 = 30` items are skipped by `IzMaterial_Apply` on the Wii too
(breakpoint at 0x80389E78 hit in Dolphin; `fn_8038A7F0` is not reached there either).

### 2. Afterimage white flash — NOT root-caused by me
Nothing in the colour paths I checked is wrong (GXSetChanMatColor/AmbColor/TevColor/TevKColor values and byte order
in the dump are sane; K0/K1/K3 = ffff0000/0000ffff/40000000 equal the Wii's RAM). r2d's `IzVu_SetGsAlpha` fix
(every IzModel material used to fall back to SRCALPHA/INVSRCALPHA) changes exactly this kind of effect; frames of
Subaru's moves from a build with it show bright white-violet translucent copies, but I did not get a matching
Dolphin capture of Subaru's dash, so this is unconfirmed.

### 3. Reflectivity — no difference found in the scene compared
Same view (tutorial prompt, three STARs) in Dolphin and on PC with the current tree: env-map strength is the same
to the eye. Checked: env texture (C8 + RGB5A3 TLUT) decodes to the same image as Dolphin's dump; K3.r = 0x40 on
both; forcing K3 = 0 / 0xff gives the same no-env / full-chrome pictures on both; aurora's generated shader is
`mix(prev, env, K3.r)` with texgen NRM * TEXMTX5 as programmed. The reported shots predate r2d's blend fix; the aerial
phase (shot 006) was not re-checked.

### Dev tooling added (small, platform/gfx + src/main; shared GX state handling is not changed)
- `SWV_DUMP_PRIMS=N-M` (frame range); `swv_gfx_dump_request(n)` / `swv_gfx_dump_active()`.
- `SWV_DUMP_STATE=NAME:K[:CHARA[:TIMES[:FROM]]]` (--autobattle): when a unit has been in SLG state NAME for K
  frames, dump two frames of GX state and save `dump_NNNNN.png` in the --screenshot-every dir.
- `SWV_DUMP_TEX=DIR`: with a dump active, write raw texel/TLUT data of every loaded texture (decode offline);
  16-bit TLUTs print their first 24 entries.

### r2d, second pass (Dolphin as reference)
Dolphin runs from `runs_r2d/dscripts` (own headless weston, own user dir, GDB stub on 23947; `drun1011.sh`
continues the save into sequence 1011 with frame dumping, `dbattle.sh` / `dradio.sh` jump to 2001 through the
stub the way r3d's scripts do). `dscripts/ghost.py` fits `frame = a*shift(CG, dx, dy) + (1-a)*scene` per frame.

- **A, drift: there is none on the Wii.** Frame dumps of the 1011 CG crossfade at internal resolution 1x and
  2x: the outgoing CG stays at dx = dy = 0 for the whole fade (alpha 1.00, 0.84, 0.69, 0.54, 0.39, 0.29, 0.19,
  0.05 per two frames). PC, same fit at 640x480 and at 1236x1010: dx = dy = 0 as well. (Reported since: the up-left
  drift is the PS2 version's.) Nothing was added for it.
- **E and the "wavy horizontal line across the centre" of event CGs: atlas bleed.** `DivCg_Draw` draws an event
  CG as quads that each sample one 64-texel cell of 256x256 atlases (uv in steps of 0.25); the cells of an
  atlas are unrelated parts of the picture, and the quads are 64 x 68.57 logical pixels (448 lines stretched to
  480). With the linear filter a cell's edge pixels reach into the neighbouring cell: weight 3 % at 640x480
  (vertical only), 27 % at 2x, more above: a line on every cell border, strongest on the horizontal ones.
  (The list's own `HyPrim_SetTexFilter(0)` / `SetTexWrap(3)` do not help: `HyPrimList_Draw` applies state
  nodes to the objects bound before and then binds the new texture with the defaults.) Fix, decomp
  `text_800AC25C.c` under `TARGET_PC`: `DivCg_InsetCellUV_PC` pulls each quad's texture coordinates in by
  `0.5 - 0.5 * k / s` texels (k = texels per logical pixel, s = `swv_gfx_content_scale()`, new in
  platform/gfx/src/vi.cpp), i.e. exactly the distance the edge pixel centre moved outwards; nothing at 640x480.
- **Internal resolution = integer multiple of 640x480** (platform/gfx/src/vi.cpp `update_render_scale`,
  `VISetFrameBufferScale(N)`, N = smallest multiple that covers the 4:3 picture, at most 6; `SWV_RENDER_SCALE=N`
  fixes it, `=0` restores "render at the window's size"). Reason: the ADV fades feed the previous frame back
  through a 640x448 EFB copy; at an integer scale that copy is 1:1 (plain texture copy), at a fractional one it
  is a filtered resample every frame. Trade-off: the picture is rendered at N x and scaled once to the window
  (supersampled, marginally softer than rendering at the exact window size; up to 2.25x the pixels).
- **B: one more word-order bug on the blend path** (`fn_8039B674`, text_8039AEA4.c): the attribute's blend
  mode is stored as an `s64` at +0x28 and read by `IzMaterial_Apply` as the word at +0x2C (the low half on the
  Wii). On PC the reader got 0, so `HySetBlendMode(0)` (normal blend) replaced the object's blend mode for every
  model drawn with the "blend override" attribute. Fixed by storing the two words in the Wii's order. SHARED:
  affects all Abk models with that attribute, 3D effects included. With it the two radio overlay models are
  additive (as their data says) and the portrait shows through; RAM compare with Dolphin at the same addresses:
  the overlay textures and palettes are identical on both.
  Still different from Dolphin (`runs_r2d/dref/radio_dolphin.png`): there the portrait is clean on a dark-blue
  to white gradient, here it is washed with blue (0x004c99 added over the whole disc). Not resolved.

## Session 8 — inp (Options softlock, gamepad)

### Fixed: no input in Options, in the in-game system menu and five more screens — pad masks read through the wrong half (decomp)

User report: "entering the options menu softlocks the game" (main menu → Option). Same bug class as the
title-screen one of the earlier sessions ("64-bit values split into two 32-bit halves"): the pad client keeps
its button masks as u64 (`f48` hold, `f50` trigger, `f58` release, `f60` repeat) and many screens read the
low word through a 32-bit view at +4 (`f4C` / `f54` / `f64`). On the PC that is the high word, so the screen
sees no button at all: it cannot be navigated and cannot be left. The earlier grep only found tests written on
the access itself; these seven copy the word into a local first:

| file | screen | effect on the PC before |
|---|---|---|
| `text_800CF5F4.cpp` `SysOption_State3` | Options (main menu, intermission, in-game) | softlock: no cursor, no Back |
| `text_800DA24C.cpp` `SysStartMenu_State2` | in-game system menu (Plus: Option / Discontinue / Help / Resume) | softlock in ADV and battle |
| `text_800CA060.cpp` `SysCoop_Phase2Pre` | `SysCoop` screen, left/right | ignored (by reading the code; screen not reached) |
| `text_800E0908.cpp` `SysStrap_Phase2Pre` | wrist-strap screen, "any button" skips | buttons did not skip it (by the code; a stick push did in a run) |
| `text_800EB9F4.cpp` `LdPot_Phase2Pre`, `text_800E8938.cpp` `LdPotHelp_Phase2Pre` | `LdPot` menu and its help (Free & Easy Day) | no input (by the code; not reached) |
| `text_800DF564.cpp` `SysBlackout_Phase2Pre` | `SysBlackout` (movie pause) | no input (by the code; not reached) |
| `text_801E0474.cpp` `AmvCTron_UpdateInput` (3 sites) | Cameratron shutter / zoom buttons | ignored (probably why the episode 2 Cameratron tutorial "sat" in Session 7; not re-run) |

All are `SWV_U64_LO(...)` at the read (identity in the Wii build; `main.dol` still matches). Scan used
(scratchpad, not kept): every `local = ...->f4C|f54|f5C|f64;` whose local is then tested against a button mask
within 25 lines, minus the lines that already use `SWV_U64_*`; after the fixes it lists only non-pad fields
(`text_801BE824`, `text_801C8D28`, `text_801DB44C`: unit / minigame state). The repeat pair of the
Cameratron (`f60` and `f64` both tested with the same bit) is symmetric and needs nothing.

Options keeps its values in script flags (group 0, 0xB4..: `SysOptionSet*` → `ScrWriteFlag`); `SysOption`
itself never writes the save file (no save call in `text_800CF5F4.cpp`; `savefile.dat` is byte-identical after
changing options on the main menu), so the values live in the session and go to disk with the next game save.
Not compared with the Wii.

Verified with frame sequences (scratchpad `runs_inp/`): main menu → Option → Text Speed Fast, Text Advance Auto
→ B → main menu → Option again shows both (`m7_c.png`); ADV: Plus → Option → Text Advance Auto → B → B → the
text goes on, second visit shows Auto (`a3_c.png`); battle 2001, first player turn: Plus → Option → two
settings → B → B → back in the battle, Minus opens the turn menu (`b3_c.png`).

### Gamepad

- The play-tester's controller: at the time of the check the kernel had no gamepad at all (`/proc/bus/input/devices`,
  `lsusb`: nothing; no Xbox device in the journal since boot; the paired Bluetooth "Xbox Wireless Controller"
  was `Connected: no`). Nothing in the game could have seen it. The game's own path was therefore tested with a
  virtual Xbox 360 pad through `/dev/uinput` (writable for the logged-in user; scratchpad `runs_inp/vpad.py`).
- SDL (system lib32 SDL3) enumerates it, aurora adds it to port 0, buttons / sticks / triggers / hot-plug all
  arrive. On the headless test display the window never has the focus and SDL then drops gamepad input:
  the tests set `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1`. Not set by default.
- **Device policy changed** (platform/gfx/src/input.cpp): the old rule "gamepad connected → Wii Remote +
  Classic Controller" would have killed the keyboard and mouse the moment a pad was detected, because the
  game's classic mapping (`IzPadServer_MapButtons` case 2) reads only the classic buttons (plus HOME) and
  aurora binds the keyboard to the remote and Nunchuk only. Now the device is always Remote + Nunchuk; aurora
  already merges keyboard, mouse and the port's gamepad into one control set and has gamepad bindings for the
  remote and the Nunchuk. `cmake/patches/aurora-0004-gamepad-b-on-east.patch` puts B on East (it was only on
  the right trigger; East was "shake", now on the left stick click). Table in docs/controls.md.
  `SWV_WPAD_DEVICE=classic` still forces the Classic Controller (untested).
- New `[input]` line at startup and on every connect / disconnect: gamepads SDL sees (name, vid:pid),
  joysticks without a gamepad mapping, and the emulated device. `SWV_TRACE=input` now also shows the Nunchuk
  stick and the pointer.
- Verified by trace and frames: pad A opens the main menu, pad D-pad and keyboard arrows move the same cursor,
  pad B leaves Options (`m7`); A / B / right trigger / LT (Z) / LB (C) / Start / Back / Guide / X / Y / D-pad /
  left stick / right stick (pointer) produce the expected remote data (`g2`..`g4`, `m3` logs); unplug → keyboard
  works → replug → pad works again (`g5`).
- Not tested (needs a person): a real controller, rumble, the shake bindings, whether the stick feel (dead
  zone) is good in battle.

### Dev options added (src/main)

- `--screenshot-every N:DIR[:FROM]`: screenshots only from frame FROM. An `import` blocks the game for
  100 ms or more; dense screenshots from frame 0 slow the run so much that the real-time movies end at other
  frame numbers and frame-scheduled `--input` misses (title: 8100 vs 10500).
- `--autobattle-until-myturn`: the autoplay stops when a player unit is first in control; frame numbers from
  1000000 in `--input`, `--key`, `--frames` and FROM count from that frame. The first player turn of battle
  2001 came at 26160, 29279 and (tutorial played) later in three runs with `--fast-from 16000:300`.
  `--input 1000100:plus:8 --input 1000300:a:8 ...` is the battle Options test above.
- `--key` cannot drive the bridge's X = B key: that one is read from `SDL_GetKeyboardState`, which pushed
  events do not change. Use `--input F:b`.
- A virtual pad's presses are real time: one that falls into a screenshot (frame multiple of N) can be lost.
  Verified (r2d): the same battle event at 2x internal / 640x480 window: grid lines on every 64-pixel cell
  border before (run B13), none after (B15, B18); at 1236x1010 none in any of the event CGs (B19; B6 is the
  "before"); at 1434x1076 with and without the integer scale none (B22 / B21); 640x480 unchanged (B20). Triangle
  cells get the same inset. The reported "wavy line across the centre" was not reproduced as such on a cockpit
  CG; the cell borders of these CGs are the only lines found.

## Session 8 — wavy ("wavy horizontal line across the centre" of the cockpit CGs)

Result: **not a port bug; the Wii draws the same thing.** Nothing in the scaling path (exact EFB copy rectangle,
aspect fit, integer render scale, final scale-to-window pass) is involved: the line is there at 640x480 too, and in
Dolphin. Default rendering is unchanged; an opt-in softening was added (`SWV_SOFT_ADDITIVE=1`).

Reproduce (no battle needed, deterministic, about 4 minutes): New Game with `tools/dev_runs/argsf.txt`,
`--sequence 2001 --autobattle-until 13550 --frames 14000 --screenshot-every 10:DIR:13700` holds the event CG
"Ratchet in the cockpit" (on screen from about frame 13250) with its message window. `--window 2000x1076` for the
enlarged case. Difference of two frames 40 apart, times 20, shows the moving outline.

What the scene is: one event CG (108 tiles of 64x64 C8, one palette; `DivCg_Draw`), and over it eight Abk effect
models (display lists, so `SWV_DUMP_PRIMS` shows only their state): the lamp glows (material colours 4cccff, 4cff4c,
cccc99) and one large glow over the lower half, material `99ccff` with alpha `0x5b` at the dumped frame, a 128x128
C8 texture of a soft-edged rounded rectangle (alpha 0, 3, 3, 7, 13, 15, 19 ... 145 from the edge inwards), model
scale about 2.1. All of them: blend (SRCALPHA, ONE), no depth write, alpha test `GX_GREATER 8`, like every blended
object of the game.

The line: the alpha test discards the glow where texture alpha x material alpha <= 8/255, i.e. the outer part of
the soft edge. Where the test starts to pass, the glow jumps from nothing to 9/255 of its colour: (5, 7, 9) on
`99ccff`, measured exactly so in the frame (screenshot minus the CG rebuilt from the dumped tiles: 0/0/0 up to the
outline, then 5/7/9, 5/7/9, 6/8/9 ...). The models' material alpha and scale pulse, so the outline moves in and
out by a few lines: the "seam above the shoulders that moves up and down". Its top edge is at y = 245..250 of 480.

Dolphin (r2d's capture `runs_r2d/dol2/b_0084..0093.png`, native resolution) has the same outline with the same
step (0/0/0 then 5/7/9, 5/7/9, 6/8/10), the same rows changing over time (y = 245..250) and the same lamp glows;
the PC picture at 640x480 differs from it by 0.7 levels per channel on average. The earlier build (lead's run V1)
has it as well. It was probably not noticed before Session 8 because the two blend word-order fixes made these
models additive only then, and because it is a 2-3 % step that a small or soft picture hides.

`SWV_SOFT_ADDITIVE=1` (platform/gfx/src/gx_bridge.cpp, off by default because it is not what the Wii draws): the
alpha test "GREATER r (r <= 16), AND, ALWAYS" is replaced by ALWAYS while the blend is (SRCALPHA, ONE) and depth
write is off. The glow then fades out through its whole soft edge (1/2/2, 2/2/3 ... 5/7/9 over about 25 lines)
and the outline is gone at 640x480 and at 2000x1076. It applies to every additive draw of the game (3D effects
too: their faintest fringe, below 3.5 %, becomes visible); only the cockpit scene was looked at with it.

## Session 8 — radio (radio-effect portraits: no bug, the PC picture equals the Wii's)

Nothing changed in either tree. Run dir `<scratchpad>/runs_radio` (own weston displays, own Dolphin user dir, stub port 24011).

- **The earlier "Dolphin reference" was not a radio line.** The portrait disc's background is itself a face effect:
  `AdvFace_CmdFaceLoad` stores an effect id per face slot (`AdvMessage +0xD4[slot]`), `AdvSetFaceEffect(self, slot)`
  looks that id up in the HSL and starts the three Abk layers (kinds 1-3). Ids seen in 2001: 0 (plain), 1 / 4 / 10 / 13
  (the ordinary gradient / dark backgrounds) and **17 = radio** (Sunnyside and the bridge crew, first at ~f34700 of the
  `--autobattle` run). `runs_r2d/dref/radio_dolphin.png` and the right half of `cmp_radio.png` are id 0/1 lines (Shinjiro
  in his STAR), which is why they have natural colours.
- **Like-for-like:** the effect id was forced to 17 on the same opening line on both sides (Dolphin: breakpoint at
  `AdvSetFaceEffect` 0x80208E28, write `r3+0xD4` through the stub; PC: gdb `break AdvSetFaceEffect` + `set var
  arg0->fD4[arg1] = 17`, `runs_radio/scripts/g2.gdb`). Both show the same pale-blue monochrome portrait with moving
  scan lines (`runs_radio/cmp_like.png`: left PC, right Dolphin; top one frame, bottom the mean over the animation).
  Per-pixel min/max over the animation agree (e.g. cheek: R 175 on both, G 172-211 vs 174-212); mean of the crop
  (109.8, 120.8, 137.3) Dolphin vs (110.0, 122.6, 140.0) PC with 24 vs 5 samples of the moving bands.
- **GX state per layer is the same** (Dolphin: breakpoints on the GX setters, logging args; PC: SIGUSR1 dump):
  background `GXSetBlendMode(1,4,5)` amb/mat 003366FF, 5 TEV stages; portrait `(1,4,5)`, 4 stages; noise `(1,4,1)`
  004C997F, 5 stages; scan lines `(1,4,1)` 004C99FF, 3 stages; `GXSetAlphaCompare(4,8,0,7,0)` for all; no
  `GXSetDstAlpha`. So r2d's two word-order fixes had already made this effect correct.
- Dolphin stub notes: only one client connection per Dolphin start (a reconnect is refused); `g` returns only the GPRs,
  take pc from the stop reply (`40:`) and lr with `p43`; a breakpoint hit costs ~0.25 s, so trace narrow sets
  (`dscripts/gdbd.py`, command `trace FILE NCOPYDISP LIST SKIP`; the message window is drawn at the very end of a
  frame, after the 3D pass).

## Session 8 — ep2 (episode 2 bring-up: Cameratron, free-movement map, sanitizer pass)

Run dir: `<scratchpad>/runs_ep2` (own headless weston displays, `run.sh` / `grun.sh` / `mont.sh`). Nothing
committed. Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`).

### How far episode 2 gets (autoplay, `--sequence 1020` from New Game)
`--autostart 600 --autobattle --god --attack 10 --sequence 1020` (run r20, 420k frames, one process): Cameratron
tutorial and first photo → ADV scenes → rooftop-garden map → Harlem map → jazz bar photo → area map → Midtown →
`TimeUp` module → night scenes → intermission menu (f99156) → Resume → part 2 (1021, second free movement) →
intermission (f138543) → part 3 (1022) → intermission (f174978) → part 4 (1023: daytime "Back Alley" map,
evidence photos) → intermission (f232641) → part 5 (1024: the trial, the anime cutscene, the launch movie), where
the run's frame limit ended it inside the launch movie. A scout started at 1024 went on to the intermission
after that movie (f195765) and stopped there (it ran the build without the "continue without saving" answer).
No hang, crash or softlock in the story parts. Not reached in one piece: the battle and 1025.

**Open: battle 2002 does not start** (`--sequence 2002`, started directly, as 2001 is). The map and units load
(unit slots up to 77), the gauge comes up, the log ends with `[SLG][Think] Start thundercloud.` and all units
stay in STAY for 45k frames (the screen shows the player's STAR standing, no HUD; A does nothing). The first
turn is the map gimmick's (`SlgThinkThundercloud`, text_8013A974.cpp). Established with gdb: the think object is
created (`fn_801C6F0C` → `SlgThinkManager_AddThink` → `fn_801C7EB0(ctl, 8)`), but
`SlgThinkThundercloud_Phase2` is never entered, so neither is `SlgUnit_CreateAbkFromDesc(…, 0x2968)` /
`SlgUnit_IsAbkFinished`. Next step: the state of that unit's `SlgThinkCtrl_Phase2Pre` (text_801C61A4.cpp, `f48`
5..7: the manager's 0x10000000 flag, `fn_801C128C(unit)`), and whether the direct start skips a set-up the
story does (`gSlgFlag->f240/f244` select the cloud's phase). Not known whether it also stalls when reached
through 1024.

### Fixed: Cameratron tutorial "sat" — it was the autoplay, plus the `inp` pad fix
The tutorial runs four `AdvCamera` "exec" steps, each with a check script (`CameraTutorialCheck_N`) and a mask of
controls that end the step with "that's a different button" (`AdvCamera +4`: 0x10 stick, 0x40 zoom, 0x80 focus,
0x20 shot). Step 1 wants a face in the viewfinder: `AdvCameraCollision_GetRate(20 | 19, rect 1)`; the view
starts at (-1000, 2000, zoom 360), Ratchet's face is at about (-900, 500). The old autoplay cycled all controls,
so every step failed on the first refused one. New autoplay (dev_autobattle.cpp): does only what the step
allows, in the order stick (to `SWV_AUTO_CAM=X,Y[,Z]`, default 0,0) → zoom (target or a full sweep) → focus
ring to 0 with + / − → Z. With it the tutorial passes at once on the current tree (frames: "Oh! Now I can see
you!" … "Now just snap the picture").

### Fixed: crash on the first photo — HTSF header written with reversed magics (decomp)
`IzHtsf_Build` (text_8039FE3C.c) builds the little-endian "HTSF"/"PVRT" chunk of a captured texture with
`a = SWV_FOURCC(...); out[0] = __lwbrx(&a, 0)`. `__lwbrx` is a plain load on the PC, so `SWV_FOURCC` reversed the
bytes a second time ("FSTH"). `HyTexUnit_ctor2` rejected the chunk (`HyError(3, 0x1D)`), `HyTexSurface_ctor`
failed, `HyTexture_ctor2` left a NULL unit and `HyTexture_IsReady` dereferenced it (SIGSEGV in
`AdvCameraPicture_CmdCapture`; on the Wii address 0xE4 is readable). Fix: the unreversed constants under
`TARGET_PC`.

### Fixed: photos were garbage / black — EFB copy readback + loader race (platform/gfx + decomp)
- The photo is the ADV render target copied to the CPU (`HyTexCapture` → `IzHtsf_Build` memcpy of the
  `GXCopyTex` destination), composed once more with zoom/blur and captured again. aurora keeps copies on the
  GPU, so the buffer held stale heap bytes. New `swv_gfx_copy_readback(dest)` (gx_texobj.cpp, swv/gfx.h) uses
  aurora's own asynchronous readback (`AuroraReadbackCaptureCopies` / `AuroraReadbackGet`, result in the Wii's
  tiled RGBA8 layout); `HyTexCapture_Update` (text_8037059C.cpp, `TARGET_PC`) stays queued until it returns
  non-zero (1-2 frames). No aurora patch needed.
- `AdvCameraPicture_CmdCapture` case 4 draws the first snapshot one frame after queuing its texture for the
  loader thread (10 ms poll). At 60 Hz the loader gets its turn in the retrace wait; with the limiter off or F7
  fast-forward it has not run, and the composed photo is black. PC: wait for the unit's ready flag (+0xE4).
- Verified by frames: the shot of Ratchet's face shows in the viewfinder and in the photo frame afterwards
  (run c7, 300 Hz). The green flash at the shutter is the game's (`AdvCameraIf_DrawOverlay` tint 0x208020).
  Not checked: photos after save/load (`AdvCameraPicture_SaveFilm`), the album screen.

### Sanitizer pass: ASan works; three findings (class: *locals assumed adjacent on the stack*)
`runs_ep2/sanbuild.py OUT FLAGS -- LINKFLAGS` recompiles only the 635 game TUs + `src/main` with extra flags and
links them against build-g's existing platform / aurora / Dawn archives (no second Dawn build; 2 min, 250 MB).
ASan on i386 does not collide with MEM1/MEM2 at 0x80000000 / 0x90000000 (shadow is 0x20000000-0x3FFFFFFF).
Flags used: `-fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer -mllvm -asan-globals=0`
(globals off: the split decomp data would drown the output), `ASAN_OPTIONS=halt_on_error=0:detect_leaks=0:
detect_stack_use_after_return=0`. The game's own heaps are invisible to it; it covers stack and libc heap.
build-g already has a stack protector (distribution clang default).
Battle 2001 (ground + aerial phase, 260k frames):
1. `IzVif_ConvertChain` (text_803AA360.c): `u8 buffer[0x4000]; state;` are two locals, but
   `IzVif_ExecuteConvert` unpacks to `state + 0x70` (the original is one object). clang -O2 happened to put them
   in that order (state at esp+0x14, buffer at +0x84); any other layout writes 16 KB over the frame (ASan
   build: crash at the first model). PC: one struct.
2. `fn_801B8264` (text_801B7410.c, SLG unit ground query): `HyColl_QuerySegment(&p0)` reads the segment
   `{p0, p1}`; `p1` was a separate local. PC: `seg_pc[2]`. In build-g the second point was whatever followed
   `p0`.
3. `MrsScrCmd_SetPlanePalette` (text_800850CC.c): `MrsPalette_Setup` copies 0x20 bytes of a 0x1C-byte record
   (also on the Wii). PC: padded.
After the fixes the same route reports nothing else, and episode 2 parts 1-2 (`--sequence 1020`, 150k frames:
tutorial, photo, three maps, two intermissions) report nothing. The episode 1 ADV route was not run under ASan. Not statically scannable (the pointer reaches the reader
through integer casts and struct fields); run the ASan build over new routes.

### Autoplay additions (dev, input only; src/main)
- `--autostart [HZ]`: New Game without frame-scheduled input (sets the "logos seen" flag `lbl_8056FEE8`, A every
  90 frames until a game sequence runs; then HZ). Game sequence at frame ~2000 instead of 12000.
- Free-movement map walker (`amv_step`): floor attributes via `AmvMap_GetCollisionNo` on a 6-unit grid,
  flood fill, BFS path to the nearest untried place (code / 10; x01..x89 events, x90.. area map, x50 passages),
  A there; event puppets (code 9000+); area map (`AmvWorld`: cursor +0xA4, mask +0xB4) to the next unwalked
  area; all walked → start over, until the clock's `TimeUp` module runs. `SWV_AUTO_AMV_SHOTS=N[:EVERY]` saves
  `burst_NNNNNN.png` for the first N frames of each walk.
- Intermission menu (sequence 100): finds `SysEyecatch` by its vtable, moves to Resume, answers the "not yet
  saved, continue anyway?" window with Yes.
- Unit limit 64 → 256 (battle 2002 uses slots up to 77; the autoplay saw no units).

### Animation regression check (HyMotionData_Load channel mask)
`SWV_AUTO_AMV_SHOTS=150:3` bursts (run w1): the host running on the rooftop-garden map (24 consecutive samples,
enlarged) and on the Harlem street (24 samples): upright, a run cycle with alternating legs and arms, moving
along the path. 400/600-frame stills of Harlem with Ratchet as companion and of the daytime Back Alley map: both
models upright, poses differ between stills (no burst of the companion walking was looked at). The ADV scenes of
episode 2 use 2D busts; battle 2002's STAR stands upright in its idle pose (the battle does not start, above).

### Known, not fixed (episode 2)
- Battle 2002 stalls at its first turn (above).
- Photos: after save/load and the album screen are unchecked; the readback needs aurora's readback support on the
  GPU in use (`swv_gfx_copy_readback` returns -1 otherwise and the photo is the stale buffer, as before).
- Movies cannot be skipped by the autoplay (A); at 600 Hz the cutscene + launch movie cost ~100k frames.
- The autoplay lets timed LIPS run out and presses A on the rest; stick / click-count LIPS did not block the
  route taken, but were not exercised on purpose.
- `/tmp` quota: dense screenshots of several parallel runs hit EDQUOT once (some PNGs of that minute are
  truncated).

## Session 8 — b2 (battle 2002, end of episode 2)

Run dir: `<scratchpad>/runs_b2` (own headless weston displays; `run.sh` / `grun.sh` / `mont.sh` as in `runs_ep2`).
Nothing committed. Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`).

### Fixed: battle 2002 stalled at its first turn — a unit's own think was created and thrown away (decomp)
**Not a dev-shortcut artifact.** Reached through the story (`--sequence 1024`: trial → cutscene → launch movie →
intermission → battle at f216600) the old build stalls the same way as with `--sequence 2002`.

**Trace** (gdb, `runs_b2/g1.gdb`): `SlgThinkThundercloud_ctor` runs from `SlgThinkManager_AddThink(…, 8)`, and the
next `SlgThinkManager_Phase2` finds an empty list (`f2C == NULL`), sets "done" (0x08000000), the controller goes
to `f48 = 8`, and the unit (index 20, char 30000) sits in BOOT for ever: nothing ever requests its END_TURN.

**Root cause.** `fn_801C7EB0` (text_801C61A4.cpp), the function behind `SlgThinkManager_AddThink`:
```
r3 = this->vtbl[0x4C](this, id)   ; CreateThink of the unit's thinker class, r3/r4 passed through
if (r3 != 0) return r3            ; (b .L_801C7EF4 keeps r3)
return SlgThinkCtrl_CreateThinkNode(this, id)
```
The decomp's matching form is `void` with `ret = v17(); if (ret != 0) ret = 0; else CreateThinkNode(...)`, and
the PC variant written from it called the slot with `this` only and **returned 0 when the override had made a
think**. So every think made by a unit's own thinker class was constructed (its ctor log line appears), leaked,
and never run; the id the override saw was whatever was on the stack (the thundercloud's think was built during
the `AddThink(8)` call from the stale 0xA of the call before). The common thinks (begin turn, move, attack, guard,
yell, end turn) come from `SlgThinkCtrl_CreateThinkNode` and were unaffected, which is why battle 2001's grunts
worked. Affected: all 20 `*Thinker_CreateThink` overrides — the map gimmicks (Thundercloud, QuickSand, Meteorite,
Train1, Hell, Kodoku) and the boss parts (Garan arms / revolver of battle 2001, Kusakage and its tail here,
Doukoku, Tn2, Ahab, Akagi, Ukikumo, Tenkafubu, Yubirobo, EntAx). A unit whose only think is its own never ends
its turn (this stall); a boss just never used its special attack.

**Fix** (`TARGET_PC`): the slot is called `(this, id)` and a non-zero result is returned.
Not caught by the scans: the call is indirect, the base slot function is `SlgThinkCtrl_CreateThink(void)`, and
the arguments are integers (`indirect_call_scan.py` matches float/64-bit classes). No mechanical rule found for
"passes r4 through to a `bctrl`" that does not also list every two-parameter function calling a one-parameter
virtual; the other thinker slots (0x50 IsThinkEnabled, 0x54 GetThinkCost, 0x58 EvaluateTarget) were read by hand
and pass their arguments.

**Verified** (`--autostart 600 --autobattle --god --attack 10 --sequence 2002`, runs d2..d11; and through the
story, run s5): `[SLG][Think] Start thundercloud.` / `End thundercloud.` every round (16 in d11), all units take
turns, frames show the lightning strike on the yard, HUD, attacks. Later in the battle `Start Train1`,
`Start Kusakage Custom 1`, `Start Kusakage Tail` appear (the boss's own thinks).

### Fixed: crash in the boss phase — matrix local 4 bytes short (decomp)
`*** stack smashing detected ***` when the boss's right arm (char 2002) first locks on. gdb:
`SlgUnitKusakageRightArmStateLockon_Phase2Pre` (text_80106F00.c): `u8 sp8[0x2c]` is handed to
`IzMtx_SetIdentity` / `IzMtx_Copy` (3x4 matrix, 0x30 bytes; the PPC frame has the room). Same in
`SlgUnitKusakageLeftArmStateLockon_Phase2Pre` (text_80106484.c). PC: `u8 sp8[0x30]`. The path only became
reachable with the think fix above.
`tools/localsize_scan.py` had 0 findings because the bytes are written by `PSMTXIdentity` / `PSMTXCopy`, which are
platform code and not in the game IR. The scan now seeds the extents of the SDK math functions the game calls
(`SDK_EXTENTS`: Mtx 0x30, Mtx44 0x40, Vec 0xC, Quaternion 0x10): before the fix **4 findings** (exactly these two
functions), after: 0.

### Fixed: AreaMove put units at garbage positions — three bitfields the reversal pass had missed (decomp)
Battle 2002 has three ground fields plus the boss's. Every AreaMove logged `[Error][SLG][Unit] Fail in
AreaMove().`; the unit then took whatever was in `f474..f480` (usually a sane stale position, in run s4
`x = -3.9e33` and `z = NaN` for two STARs, which never came back). `SlgGrid_FindFreePos` →
`SlgGrid_FindFreeArea` marks searched cells with `cell->bits.visited = 1` (`struct { u32 highFlags:13;
u32 visited:1; u32 lowFlags:18; }`, text_8014233C.cpp) and tests them with masks. mwcc allocates from the MSB
(visited = 0x00040000); clang put it at 0x2000, which is inside the "must be clear" mask 0x2127, so every cell
failed once visited. Bitfield order is a known class (`tools/bitfield_reverse.py`), but the earlier check only
looked at files without any `TARGET_PC` block. New `tools/bitfield_scan.py DECOMP_DIR` lists bitfields outside
`TARGET_PC` conditionals in the game sources: **3 before, 0 after**:
- `T_fn_8014342C_cell` (above);
- `T_fn_80369160_state.f4D_b` `{ u8 upper:5; u8 mode:3; }` (text_80366F68.c, `HyDebugViewer_DrawTexture`: debug
  only);
- `Hdr { s32 pad; u32 hi:16; u32 lo:16; }` in `ScrProcess_Save` (text_800A2FC0.c): the script process's save
  record got the wrong half of the word at +4. Saves written by earlier PC builds carry that wrong value.
Verified: no `Fail in AreaMove` in d10/d11/s5 (6+ moves each), units arrive next to the exit of the new field.

### Dev tools (input only / cheats; src/main)
- `dev_cheats.cpp`: unit limit 64 → 256. With 78 units `--god` / `--attack` silently did nothing and the
  player's STAR was destroyed (the battle restarted from its first turn at f78000 in run d2).
- Autoplay targets: only units of the enemy side (`unit +0x48 == 1`, the test of `fn_801C1CD4`) in the unit's own
  field (`+0x454`). Before, any character id >= 100 counted, and the nearest "enemy" was a map object.
- Area exits: with no enemy left in the field, walk to the nearest exit that leads to a field with enemies and
  pick "AreaMove" (menu cursor 0). Exits are floor polygons whose collision attribute is in the exit table
  (`gSlgWork->f50 +0x44/+0x48`, 0x9C-byte entries: `+0x80` field, `+0x84` attribute = destination field); found
  by the same vertical ray as `SlgUnit_GetAreaEntry`, sampled once per field.
- Grid path: breadth-first search over the field's `SlgGrid` (the CPU units' planning grid: bit 0 floor, bit 1
  obstacle, `+8` floor height) from the target, walking down the distance gradient; a height step of more than
  one cell is not passable (stairs yes, the side of a staircase or a balcony edge no). `SWV_AUTO_GRID=1` prints
  the grid. Field 0 of battle 2002 has two staircases to a gallery; without this the units ran into its wall.
- `[auto]` unit entries now show side and field (`s1 a0`).
- Three loops the autoplay could sit in for 30k+ frames, all seen in field 0 or the flight phase of battle 2002:
  a hop (JUMP) of the unit in control no longer restarts its turn bookkeeping (a STAR out of move gauge hopped
  at the foot of the stairs for ever, the 40 s limit never ran out); when "End Turn" is disabled far from where
  the turn began (standing on the stairs) the unit walks back there instead of away from the nearest unit; an
  enemy next to the unit that A does not lock on to (an escort in the flight phase) is skipped for the turn
  instead of ending the turn; 10 s on the grid path without getting closer switches to the straight line for
  the rest of the turn.
- Cameratron: the default view target is now (-900, 500) instead of (0, 0). The `ep2` runs that passed the
  tutorial had `SWV_AUTO_CAM=-900,500` set (`runs_ep2/multi.sh`); without it the autoplay parked the view at the
  middle of the scene and the tutorial's first step ("a face in the frame") never ended (run e1: 93k frames;
  the same with `--sequence 1020`, run c1). With the new default: steps advance at once (run c2).

### How far the game gets now
`--autostart 600 --autobattle --god --attack 10 --sequence 1024` (run s5, one process): trial, cutscene, launch
movie, intermission (f220361) → battle 2002: opening event `slg_ev0201`, three fields cleared with AreaMoves,
`slg_ev0202` (the boss Kusakage appears, flight phase over the elevated railway), boss destroyed, `slg_ev0203`
(f339600) → ADV after the battle (1025) → eyecatch logo, the episode's photo montage, next-episode preview
("Rosita in Spirit") → intermission (f356050) → Resume → **episode 3** starts (street scenes, free movement).
The direct start (`--sequence 2002`, run d11) ends the battle at f155000 and goes the same way.
No results screen was seen between `slg_ev0203` and the ADV scene at the 1200-frame sampling.

**Battle 2001 by autoplay can now finish** (run e1; a second run, f2, circled the last two boss parts for 200k
frames as in the earlier sessions, so it is not reliable),
(run e1, `--autostart 600 --autobattle --god --attack 10 --sequence
2001`): ground phase, aerial phase, boss destroyed at ~f153000, `slg_ev0104`, the episode 1 epilogue and
preview, intermission (f173036) → Resume → episode 2. The earlier sessions' autoplay circled the boss for 400k+
frames: it steered at hull parts that are not on the enemy side.

Scans after the changes: `abi_check.py build-g` 0, `--O0` 0; `indirect_call_scan.py` 1002 sites, A 0 / B 0 / C 0;
`narrow_return_scan.py` D 0 / I 0; `localsize_scan.py` 0; `bitfield_scan.py` 0. Note: the IR-based scans write
their IR to the temp dir; with `/tmp` at its quota two runs silently analysed fewer TUs (854 / 860 indirect
sites instead of 1002). Compare the site count with the known one before trusting a 0.

### Episode 3 (first look) and open points
- Episode 3 plays by autoplay from the intermission: the opening anime cutscene, ADV scenes, a second
  intermission (s5 f435501), a LIPS choice, then the free-movement map around the mansion ("To Revue Facilities"
  sign, clock HUD). There both runs (s5 from f477000, d11 from f260000) walk between places 6000..6050 of area 5
  with the clock at 1620 for 40k frames: the map walker finds no untried target (`target -2`). Not looked into
  (autoplay or game; the picture is fine).
- The CG of the stage shoot-out stayed up for at least 14400 frames at 600 Hz in s5 (three samples) before the
  story went on; it may be a timed sequence. Not looked into.
- Seen in battle 2002, not compared with the Wii (kept: `runs_b2/keep/b2002_fields_d11_39600-72000.png`):
  a player's STAR drawn translucent with dash afterimages while behind the staircase of field 0 (probably the
  game's own fade of occluded units); one camera position inside a wall during an enemy's turn (a blue
  rectangle fills the view); black frames with only the "AreaMove" label during the field change (probably the
  fade). The boss phase is very dark (night, over the railway).
- The boss was destroyed with `--attack 10` after one part (char 2002); its other parts and the longer phases of
  the fight were not exercised. The CreateThink fix changes what every boss does (own attacks now run), so
  later battles reach code that never ran on PC: expect more of the "first reached" class there.
- No results screen was seen after either battle at the sampling used.
- `/tmp` quota: the session's scratchpad is at the quota (25 GB, mostly earlier agents' run dirs); a run that
  takes dense screenshots can hit EDQUOT.

### b2 wrap-up
- Autoplay: with the ARMS command menu open behind a message window (Information / Situation), A re-opened the
  entry for ever; B closes the child window now.
- Final autoplay build: battle 2002 direct start finished in runs d15 (f134683 at the intermission), d16
  (`slg_ev0203` reached) and under ASan (run a4, intermission at f111272); battle 2001 finished in run f4
  (intermission f173906, then episode 2 up to the Cameratron tutorial's later steps, where it was stopped).
- ASan (recipe of the `ep2` section) over battle 2002 from start to the intermission after it: no report.

## Session 9 — ep3 (episode 3 to the end by scouts: ADV input screens, pointer, four decomp fixes)

Run dir: `<scratchpad>/runs_ep3` (own headless weston displays; `run.sh` / `grun.sh` / `mont.sh` / `sanrun.sh` as
before, `st2.sh` prints the state of several runs). Nothing committed. Decomp `main.dol` SHA-1 unchanged
(`bcac2ab2…`). Method: one autoplay run per game sequence (`--autostart 600 --autobattle --god --attack 10
--sequence N` for N = 1030..1035, 1040, 1050, 1060, 1074, 2003..2014), each running on through the intermissions
into the following sequences; `[auto] fN game sequence A -> B` lines (new) show the chain.

### Where the story goes (sequence chains seen, one process each)
- Episode 3: 1030 → 1031 → 1032 → 1033 → battle 2003 → 1034 → battle 2004 → eyecatch, "NEXT CHAPTER 4" preview →
  the opening of episode 4 ("Hamlet in Central Park"). 1030 from New Game reaches battle 2003 at f270000 and the
  episode-4 scenes before f400000 (run p30); the same under ASan from 2003 (run a03): no report.
- Episode 4: 1040 → 1041 → 1042 → battle 2005 (run p40; the battle, an objective mission "destroy the toxin
  spots", went through its `slg_ev_04_3x` events in run b05 and was still going at the frame limit).
- Episode 5: 1050 → 1051 → 1052 → 1053 → battle 2006 (run p50). Episode 6: 1060 → 1061 → 1062 … (run p60, at
  the frame limit). 1074 → 1075 → battle 2009; battle 2008 → 1074; battle 2012 → battle 2013; battle 2014 (the
  last one: "defeat Nobunaga") → ending CGs → 1081 → 1082 (the epilogue's free movement). No crash or hang in
  any of them after the fixes below. Not started from: 1043, 1054, 1063, 1070-1073, 1076, 1080, 1100.
- Battles 2003, 2004, 2008, 2014 are finished by the autoplay. 2006 (carry the stone bodies) and 2010 (protect
  the engines) are objective missions: the autoplay only fights, the mission fails (`slg_ev_05_17`, "total
  failure … retreat") and the game restarts it, as designed. 2007, 2009, 2011 (several areas, split party) and
  2005 run without error but were not finished in 200k-400k frames. 2012 finishes once the in-battle analog
  LIPS is driven (below) and goes on to 2013, which was not finished either.

### The episode 3 map "stall": the autoplay
The theatre (area 5) has a door place (605) to the grounds (area 4), where the host arrives standing in place 505,
the door back. The walker pressed A in every untried place it stood in, so it went straight back and then had
nothing left ("wandering"). Now: the first place the host is in after an area change is skipped (the code at
conductor +0x514 only appears after the first steps), and when nothing untried is left the walker starts over
instead of wandering. The stage shoot-out CG (and a white screen in 1034) are audio waits: `ADV SE Request` /
a non-looping `GnkMsPlayBGM`, 4-10 s of real time each at 120 Hz and at 600 Hz alike, with no input unit busy.

### Fixed: crash in battle 2003 — `IzVec_Add` call inherited `sret` from a declaration (decomp)
SIGSEGV (`movaps (%esp)`, stack 4 off) in `fn_801BD908` (text_801BD224.cpp) on the first attack of the Doukoku-B
unit: `((void (*)(void *, const struct V4 *, s32))IzVec_Add)(&ret, …)` under `TARGET_PC`, in a TU that also
declares `struct V4 IzVec_Add(const struct V4 *, s32)`. With opaque pointers the cast's IR type equals the
declaration's (`void (ptr, ptr, i32)`), so LLVM reads the call's parameter attributes from the declared callee:
`sret`, i.e. "the callee pops the hidden pointer" (`add $0xc` instead of `add $0x10` after three pushes + pad).
The other ten TUs with the same declaration cast to `(void *, const void *, const void *)`, a different IR type,
and are fine. Fix: the same cast here. `tools/abi_check.py` now reports a declaration with `sret` whose
definition has none when the TU calls it without `sret` through a cast of the same IR type: **1 before, 0 after**
(-O2 and `--O0`).

### Fixed: point-and-click screens had no clickable areas — "MCCI" magic compared as a number (decomp)
`MrsClickLayer_GetMapId` (text_80082D1C.cpp) checks the click map chunk with `arg2->f0 != 0x4D434349U`: bytes
"MCCI" in the file, so 0x4943434D on x86; every hit test returned 0xFF → "no area" (63). `AdvClick` (searching
the warehouse in episode 3, the photo shop) then never accepts A: the story cannot go on by hand, and the
autoplay's A at the screen centre sat there for 100k+ frames. PC: `SWV_FOURCC(…)`. `tools/fcscan.py` had the
class, but its regex wanted a word boundary after eight hex digits and so skipped constants with a `U` suffix;
fixed, the `compare` list of the game code is now clean. Verified by frames: photos are picked ("Oh, that's
Ratchet's picture!"), the warehouse search finds its seven areas (keep/photo_shop_click_fixed_p34.png).

### Fixed: the pointer reached only the middle of the screen (platform/gfx/src/input.cpp)
The game maps KPAD `pos` with `x = 200 * pos.x + 320`, `y = 200 * pos.y + 280` (`IzKPadAveragePointer`): a real
remote's `pos` runs past ±1 (`AdvClick` tests x < -160 and x > 800). aurora gives the mouse / right stick as
-1..1 over the picture, so the cursor covered x 120..520, y 80..480 and was not under the mouse. The bridge now
rescales (`pos.x * 1.6`, `pos.y * 1.2 - 0.2`): the cursor is where the mouse is and reaches the edges (and the
scroll zones outside 140..500 / 140..340). `swv_input_inject_pointer` (dev) drives it from the autoplay.

### Fixed: stick-LIPS dials were empty — part tags not byte-swapped (decomp)
`AdvStickLips_SInit` (text_801DB44C.cpp) stores `swap32('SLPL')` / `'SLPR'` as the node tags of six parts;
`swap32` is `__lwbrx` (a plain load on PC) and the constants were not wrapped, unlike every other tag table.
The gesture icons (turn arrows, wiggles) inside the two dials were not attached. PC: `SWV_FOURCC(value)`.
Before/after: empty dials in run p31 (f127800), icons in keep/stick_lips_icons_and_gestures_1033.png.

### Fixed: crash at the start of battle 2010 — an index byte-swapped as if it were file data (decomp)
SIGSEGV in `SlgArmsSprite_CoordinateSprite` (node index -1, `bone->f98` NULL). `fn_801490C0`
(text_80147DFC.cpp, the area diagram's "you are here" marker) builds a node tag as `e->w[2] + __lwbrx(index)`:
on the Wii the swap moves the area index into the tag's top byte ("GEAA" + n → "GEAC"); on PC `__lwbrx` is a
load, the index was added to the low byte ("IEAA"), no such node. PC: `__builtin_bswap32`. This is the reverse
of the usual case (a swap that is *not* an endian conversion of data); the other tag arithmetic in the SLG HUD
uses shifts (`k += 0x1000000`, `(count - 1) << 24`) and is the same on both. A heuristic pass over the 761
`__lwbrx(&local)` sites (operand assigned from a constant / from memory / from a computed value) found no other
computed value that is then used as a tag; the 208 "value" hits are the swap helpers' own bodies, float
reinterpretations and the HTSF header writer.

### ADV input screens (decomp unit table text_80200D74.cpp; details in docs/controls.md)
`MrsGetUnit(0x1002)`, which the autoplay took for "the LIPS unit", is `AdvFace` (the portrait). The real ones:
nlips 0x1004 (timed choice), select 0x1007 (untimed choice), alips 0x1005 (analog gauge), slips 0x100C (two
stick gestures at once: Nunchuk stick + D-pad), click 0x100A (pointer), wlips 0x1006 (an outer countdown, no
input), stick 0x1008 (debug stand-in). None reads acceleration: the game's pad client has no such query, so
there are no shake / swing inputs anywhere. All are reachable with keyboard + mouse and with a gamepad.
The autoplay drives them from their state (command name at unit +0x7C, step +0x58; `SWV_AUTO_ADV_DEBUG=1`
prints busy units): choices rotate with the number of times the same texts were seen (a shop menu "Buy / Talk /
Leave" otherwise loops for ever), the gauge is held up to the top level on every third visit, click screens
are scanned with `MrsClickLayer_HitTestScene` and each area clicked in turn, stick gestures are played from
the gesture records (+0xE4 stick, +0x150 D-pad). LIPS inside battle events are handled too: battle 2012's
`slg_ev0810` repeats an analog LIPS until the gauge is pushed to the top (7 s of Up).

### Defects seen, not fixed (kept pictures in `runs_ep3/keep/`)
- Epilogue (1082) and other "find the right person" maps: the walker revisits places and the clock (1200) does
  not move; it does not find what the script waits for. Autoplay, not checked by hand.
- Objective battles (2006, 2010; partly 2005, 2007, 2009, 2011): not finishable by the autoplay
  (b2006_objective_mission_retry.png, b2007_multi_area.png, b2009_multi_area.png).
- Stick LIPS: only the D-pad side was seen succeeding (the scenes reached had "n" on the stick side each time a
  pair was scored); with the D-pad a 337.5° arc only completes on the full turn (8 directions).
- Not compared with the Wii: all pictures of this section. At contact-sheet size nothing looked broken in the
  ADV scenes, maps, battles 2003-2014 and the ending CGs.

## Session 9 — dref (PC against Dolphin, like for like; results-screen question)

Run dir `<scratchpad>/runs_dref` (own weston displays, two private Dolphin user dirs, stub ports 24177 / 24178);
pairs kept in `runs_dref/keep/` (PC | Dolphin | abs diff x4, PC run with `SWV_SOFT_ADDITIVE=0 SWV_RENDER_SCALE=1`).
Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`), build-g builds.

### Is there a results screen after a battle? No (battle 2001 finished in Dolphin)
From the last blow to the next ADV scene the Wii shows: white flash, the boss falling into the bay, the bridge
monitor (CONDITION RED → GREEN), the night scene with Ratchet on the roof, the victory-pose CG, fade to black,
then sequence 1013 (Little Lip Theater, daytime). No score, rank, trust or bonus screen anywhere in between. The
PC shows the same scenes in the same order (`keep/b2001_battle_end_dolphin_vs_pc.png`; single pairs
`b2001_end_*.png`, `adv1013_theater_day.png`, mean abs difference 0.5–1.1 levels).
Code side: there is no result class in the SLG code; a battle ends when its event script (`slg_ev0104` here) runs
the `slgSysEndSlg(next)` instruction, which is `GnkSetNextSequence(next)` + `GnkChangeSequence()`
(slg_event_scr_inst_sys.cpp); the sequence table has no entry between the SLG and ADV ids.
Not done: battle 2002 was not finished in Dolphin (the same mechanism, `slg_ev0203` → 1025, by the code only).
Caveat: the Dolphin battle was shortened by injected kills (below), the events after them are the game's own.

### How the Dolphin battle was driven (scripts in `runs_dref/dscripts`)
- `gdbd.py` keeps the one stub connection and executes `cmds.py` (re-read for every command, so commands can be
  added while Dolphin runs). `drive.py SEQ` plays: A through text, LIPS panels found in the screenshot (third
  choice for the tutorial question), End Turn from the Minus menu (menu state/cursor from RAM as the autoplay
  reads them).
- Kills: breakpoint at `SlgUnitSys_Phase1Pre` (0x801C20F4), set pc = `SlgUnitSys_AddKill` (0x801AF86C), r3 = the
  unit system, r4 = attacker, r5 = target, lr = the breakpoint address, continue; then write
  `gSlgWork->f10 = 2`, which makes `SlgUnitSys_Phase2Post` run the game's own damage review (`fn_801B05AC`):
  camera on each unit, DESTROY, pull-out, and the stage events that depend on it. Without the review the kills
  stay queued (`unit->fA4 & 0x8000`) and the turn order stalls in END_TURN.
- Do it during the player's turn only and not while the flight tutorial runs. Several boss parts in DESTROY at
  once hung the game twice (pc in `IzPose_ApplyNodeLinks`); killing only the boss body (char 1000, unit 3; it is
  not on the enemy side until its parts are gone, `AddKill` does not care) at the third player turn of the
  flight phase ends the battle cleanly. Emulation speed 2.0 and `CPUThread = False` (dual core crashed once in
  an exception handler after a sequence jump). Jump only after the save's ADV sequence (>= 1010) is running.
- PC twin: `runs_dref/killall.gdb` (SIGUSR2 → at the next `SlgUnitSys_Phase1Pre` call `SlgUnitSys_AddKill` for
  every enemy-side unit and set `f10 = 2`); battle 2001 ends at f100200 that way.

### Fixed (decomp, `TARGET_PC`): NULL read in the DESTROY Abk callback
`fn_80193834` (text_80192BB8.cpp) reads `gSlgUnitStateDestroy->f4`; the global is the one "current DESTROY
state" and is cleared when any DESTROY state ends. With several units in DESTROY in the same frames (only seen
with the kill-all hook above) the callback of the others read address 4 → SIGSEGV. PC: NULL check. The game's
own review destroys one unit at a time, so normal play does not get there; what the Wii does was not established.

### Comparisons
| Scene | Result |
|---|---|
| Title, main menu, intermission menu | same layers and colours (animated stars / ring colour / cursor differ in time) |
| ADV day (1023 room + standing sprite, 1013 theatre), ADV night (1021 street, event CG), message text | same, 0.4–0.9 levels |
| Battle 2001 ground phase, event camera, flight phase (HUD, lock-on rings, thruster glow), ending | same, 0.2–0.5 levels |
| Battle 2002 opening (lightning flash = whole screen light blue), field with message window, LINK panel | same, 0.3–0.6 levels |
| 2002 (a) translucent STAR with afterimages | Wii draws the same swirl of translucent copies on Subaru's turn cut-in and attack; it is her effect, not an occlusion fade. Same unit and state, not the same frame |
| 2002 (b) camera looking at a blue rectangle | the thundercloud's turn: its camera looks straight up at the sky between the walls. Yard field like for like: same. The roofed field of b2's frame was not reproduced in Dolphin |
| 2002 (c) black frames with only "AreaMove" | same on the Wii (a run of black frames with the label between take-off and landing) |
| 2002 (d) dark boss phase | not compared (boss phase not reached in Dolphin) |
| Turn-start portrait cut-in after ~16 s without input | same |
| Free-movement map (1023, "Shinjiro's Place") | **different, open**: static parts differ by 2.9 levels (battles: 0.2); the Wii picture is slightly softer |

### Open: free-movement map is slightly sharper than on the Wii
The map's glow pass (AMV) copies the frame to a 640x448 texture, builds a 64x64 blurred glow, then **redraws
the whole frame from that texture** and adds the glow. The best fit of the Dolphin frame is the PC frame sampled
0.10–0.15 pixel to the right/down (2.85 → 2.03); battle frames fit best at 0.05. That is what a GX pixel centre
of 7/12 instead of 1/2 gives (1/12 pixel for the scene, another 1/12 for the 1:1 linear-filtered redraw):
Dolphin applies that offset, aurora does not. Not changed: it is a rasteriser-wide change in aurora, and the
remaining 2.0 levels are not explained by the fit (edge coverage, or a glow difference of about -0.8 levels that
shows in the block means), so this is a hypothesis, not a root cause.
`GXSetCopyFilter` is a no-op in aurora and the game sets the mode's vfilter for every copy. Dolphin was run with
its default settings (as far as I know the copy filter is off by default there; not checked), so these
comparisons say nothing about the deflicker blur of a real console.

## Session 10 — win (Windows build refresh, portable screenshots, packaging)

Details and the list of what only real Windows can confirm: `docs/windows_build.md`.

- **Windows build:** main `0d28a0b` + working tree compiles for `i686-pc-windows-msvc` (clang-cl, lld-link, xwin)
  with 0 errors; nothing in the decomp or the platform layers needed a Windows fix. The old build directory
  (`<scratch>/build-win32`, in an older working tree) was reused: remove its `CMakeCache.txt`, configure
  with `-S <main tree> -B <that dir>` and the toolchain file; Dawn's objects stay valid. The worktree's own
  sources there are stale and unused. Its old cache is kept as `CMakeCache.txt.worktree`.
- **SDL3 is now static on Windows** (`cmake/aurora.cmake`: vendor + static). The prebuilt `SDL3.dll` imported
  `VCRUNTIME140.dll` (VC++ redistributable). The exe now ships with `webgpu_dawn.dll` only.
- **Screenshots are portable** (`platform/gfx/src/screenshot.cpp`, `swv_gfx_screenshot`): GPU readback of the EFB
  at `GXCopyDisp` + `stb_image_write`, no `import`, no X11. What changes for automated runs:
  - the file is the game's 4:3 picture at the internal resolution (640x480 x render scale: a 1236x1010 window
    gives 1280x960), no letterbox bars;
  - a covered, minimised or second window no longer gives black pictures, so several instances can run on one
    display, and `redirect.py` / `w1_run.sh` are no longer needed for that;
  - `frame_NNNNN.png` is exactly presented frame N (the old method was 0-2 frames late);
  - files appear a few frames after the request (log line `[swv_gfx] screenshot PATH (WxH) ok`), written by a
    helper thread; `--frames N` waits for them;
  - verified on Linux against the old method: pixel-identical static frames, and frame-exact in a fade
    (`docs/windows_build.md`, "Screenshots").
- **Under wine 11.22** (Vulkan → RADV, headless weston): `--autostart 600 --autobattle --god --attack 10
  --sequence 2001 --frames 9000` reaches the battle tutorial with the same scenes as Linux; wasapi audio device
  opens; saves go to `%APPDATA%\SakuraWarsV`; `sakurawars5.ini` (`data=`, new: `backend=`) is found next to the
  exe. D3D12 (vkd3d: no shared fences) and D3D11 (wine's FXC) still do not work under wine.
- **Packaging:** `tools/package_windows.sh`, `tools/package_linux.sh` → `dist/` (gitignored), no game data.
  build-g is a RelWithDebInfo dev build with the developer's data path compiled in: package a Release build
  configured with `-DSWV_DEFAULT_DATA_ROOT=` instead.
- Not done: no run on real Windows; no D3D backend has drawn a frame anywhere.

## Session 10 — inst (the release artifact: an installer that builds the game from the user's disc image)

Design, options considered, results and open policy questions: `docs/installer.md`. New files only:
`installer/src/` (`swv_install.c`, `disc.c`, `crypto.c`, `plat.c`: the installer, plain C, no dependencies),
`installer/win/` (`game_stub.c`, `host_glue.c`), `installer/package.py` (builds the artifacts into `dist/`).
No change to game logic, platform layers, cmake files or the decomp.

- **What ships / what is derived.** Shipped: the platform part prebuilt, the game's *source* (dependency
  closure of the decomp, 865 files, with `pc_xform.py` / `ldscript_aliases.py` already applied), on Windows a
  compiler. Derived on the user's machine from the disc image: the data tree, `main.dol`, the 9 asset includes
  (58,656 bytes of the dol's `.data`; the only thing the PC build takes from the original executable, checked
  with `ninja -t deps` and with the preprocessor), the game objects, the link.
- **Windows without Microsoft libraries on the user's side:** prebuilt `sakurawars5.exe` (platform + static CRT,
  exports 364 symbols) + `swvgame.dll` linked by the user with `lld-link /dll /noentry /nodefaultlib` against
  the exe's own import library. Cross-boundary data and function addresses go through `__imp__` slots by a
  force-included macro header; static constructors of the DLL are run from the exe's `.CRT$XCU` table at their
  old position. Game TUs need `/GS- /Zc:threadSafeInit-`; with `-fno-ident /Brepro` the objects are
  bit-identical between the official Windows clang under Wine and the Linux cross compiler.
- **Linux:** system clang; platform part as two `ld -r` objects (26.9 MB); libraries linked by soname.
- **Disc reader:** own code for ISO / WBFS / CISO, Wii partition decryption, FST. Byte-identical to
  `dtk disc extract` on the retail WBFS and on the undub ISO.
- **Results:** `dist/SakuraWarsV-installer-linux-i686.tar.xz` 7.2 MB, `...-windows-x86.zip` 81.4 MB. Install
  from the retail `.wbfs`: Linux 40 s, Windows installer under Wine 117 s. Both installed games and `build-g`
  go through the same scenes in `--autostart 600 --autobattle --sequence 2001 --frames 6000` (first four
  sampled frames pixel-identical in all three).
- **Findings for others:**
  - The undub image's `main.dol` is patched (100 bytes: a movie-subtitle draw routine + one vtable slot), so it
    is not a data-only mod. The installer accepts it with a warning (the bytes the build uses are original).
  - With the undub's data the PC game segfaults at the start of the first battle in
    `SlgArmsSystem_CreateResourceInGarden` after `[Error][SLG][Garden] Fail _solveArmsN()`; retail data is fine.
  - `--null` still needs a window system (SDL dummy video is rejected by aurora: "Error initializing graphics
    for surface type 0"), so the installer's test run can show a window briefly and is skipped without a display.
  - `sakurawars5.ini`'s `data=` is resolved against the working directory, not the exe's folder, so the
    installer writes an absolute path and an installed folder is not relocatable without editing that line.
  - `lld-link` binds a `.def` export `floor` to the C++ overload `?floor@@YAOO@Z` when the CRT archive is not yet
    loaded; name the CRT libs explicitly.
- **Untested:** real Windows (dialogs, loader, antivirus), other distributions / clang versions, `.ciso` and
  split WBFS, disk-full paths.

## Session 10 — cov (game-wide coverage: win cheat, Continue / Load / options, bosses under ASan)

Run dir: `<scratchpad>/runs_cov` (own headless weston displays; `run.sh` / `grun.sh` / `sanrun.sh` / `mont.sh` as
before, `st3.sh` prints the sequence chain of several runs, `disc.sh` drives a Discontinue, `g_scr.gdb` prints
each distinct call of the SLG script instructions that test something, `g_old.gdb` writes a suspend save the way
old PC builds did). Nothing committed. Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`), build-g builds.

### Win cheat (F9, `--win-battle [TURN]`; src/main/dev_cheats.cpp)
Described in docs/controls.md. It is the game's own instant-death path: `SlgUnitSys_AddKill(unitSys, unit,
unit, 0)` + battle mode 2 (`gSlgWork->f10`), which is what the script instruction `slgUnitDamageInstantDeath`
does (decomp text_8017EEB0.cpp), one unit per damage review, called between two frames (`on_present`).
What had to be learned to make it safe (each was a stall of a run before the rule existed):
- **Not while an event is loading.** `gSlgWork->f4` is set only once an event runs; from `slgSysExecEvent`
  until then (its script and cut-in files are read in real time) only `gSlgMain->f98->f64` says so. A kill in
  that window left the unit in DESTROY for ever (battle 2002, 255 frames after the kill before).
- **Not with the turn menu open** (`gSlgUnitSys->f80` state != 0): the event the kill starts then sits on its
  first message behind the menu (battle 2012).
- **Only in the area of the unit in control.** A unit destroyed in another area never leaves DESTROY (2002,
  2004, 2005). Play cannot do that either. Not established: whether the script instruction can (it has no area
  test); no stage was seen using it across areas.
- 90 frames of "player in control" before each kill, so the stage script gets to start what the last one
  triggered.

### Fixed: boot crash with suspend data ("Discontinue") — chunk tag written as a number (decomp)
After Plus → Discontinue → Yes the game saved, went back to the title and died; every later start died too
(SIGSEGV in `ScrFlag_CheckSaveData(NULL)` from `fn_802141F4`, the boot-time check of the suspend area).
`ScrFlag_Save` (text_800A2FC0.c) stores its chunk tag with `arg2->f0 = 0x53504552` ("SPER" on the Wii, bytes
"REPS" on x86), while `GnuChunk_Find` compares bytes (`SWV_FOURCC`). The game save and the system save are read
by offset and never look the tag up, which is why Load Game worked; the suspend check and `AdvSuspend_CmdLoad`
(text_80213264.c) search for it. PC: the tag is written as bytes; both readers also accept the reversed tag, so
a save file that already holds suspend data from an older PC build boots and continues (verified with exactly
such a file: `keep_save_suspend_adv`), and a missing chunk fails the check instead of crashing.
`fcscan.py` did not have it: the constant is stored, not compared.

### Fixed: Continue crashed in the scene's planes — HSL node split with `>> 32` (decomp)
`[HSL] Not Data` x9, then SIGSEGV in `IzHslNode_GetChildNamed` from `MrsPlane_loadhsl`. `MrsScene_loadhsl`
(text_8007F45C.cpp) hands each plane its HSL node, two pointers {node, string table}, as
`f88 = v >> 32; f8C = (u32)v` of the u64 view: first word / second word only on a big-endian host. The plane
got {string table, node}. PC: the two members by name. Class "64-bit value viewed as two halves"; the other
`>> 32` sites of the game code are button masks and IDs already handled (grep, 8 sites).
With both fixes Continue works from ADV (the scene, portrait and text of the suspend point come back, the
story goes on into the Cameratron tutorial; `keep/continue_from_old_suspend_save_fixed.png`) and from a
battle (2002, first player turn: `[SLG][Flag] Resume start.`, units, HUD, the thundercloud event follow;
`keep/continue_from_battle_suspend_2002.png`). Discontinue is refused while a battle event talks (the entry
does nothing during the tutorial dialogue of 2001), as designed.

### Old saves: the `ScrProcess_Save` "status" value (decomp, tolerant load)
Builds before decomp c6fadab9b wrote the high half of the process flags (always 0x2000 = "active", never
0x1000) instead of the low half (0x1000 started, 0x2000 stop requested, 0x4000 delete when finished; a saved
running thread has 0x5000). `ScrProcess_Run` only runs a process with 0x1000. A save with the old value was
made with gdb (`g_old.gdb`: 25 processes, 0x5000 → 0x2000, `keep_save_suspend_oldstatus`): Continue from it
went the same way as from the new one for 20k frames (same choices at the same frames) even before any change,
so the scene tested does not depend on those flags. The loader now maps "0x2000 without 0x1000" to 0x5000
(`ScrProcess_ctor2`, PC only; a started thread always has 0x1000, so a real value is never hit); same result
after it. Not shown: a scene where the old value does break something.

### Fixed: `MrsSmooth_Phase3Pre` read past a local (decomp; ASan, battle 2008)
`HyEnv_Clear` copies four floats from its argument; the function passes `&sp8` of two 8-byte locals that are
adjacent only in the PPC frame ({f94, 1, f94, 1} at sp+8, checked in the asm). PC: one `f32[4]`. Class "locals
assumed adjacent" (ep2). Before: floats 3-4 of the clear were whatever followed on the stack.

### Bosses and gimmicks under ASan (`--god --win-battle N`, no `--attack`)
Own thinks seen running (log `[SLG][Think] Start …`): 2001 boss parts (standard attack / guard thinks, 4-5
rounds), 2002 `thundercloud` x11, `Train1` x12, `Kusakage Custom 1` x8, `Kusakage Tail` x8; later battles
`Meteorite` x20, `QuickSand` x10, `akagi` x18, `generate unit` x11, `Tenkafubu Custom 1` x10 (2014).
ASan: 2001 start → sequence 1021, 2002 start → boss phase, 2008 → 1074, 2014 → epilogue 1082: one report
(above), fixed; second pass with the fix over 2004 / 2005 / 2007 / 2008 / 2013: see the table. No `[Error]`
line other than the known `ROFS work is not enough`, no unit at a NaN position in any dump.

### Main menu features
| Feature | Result |
|---|---|
| Load Game (save made at an intermission by this build) | works: title → list → slot → intermission menu → Resume → next sequence (`m_ld1`), also with a save holding a Cameratron photo (1021 → 1022) |
| Save at the intermission menu | works on a fresh arrival; after Load Game the Save entry is disabled by the game (`SysEyecatch` f54) until the next intermission: design, not a bug |
| Continue (ADV and battle) | fixed, see above |
| Options across a restart | work: Text Speed Fast / Text Advance Auto set from the in-game system menu, saved at the next intermission, shown after restart + Load (`keep/options_persist_after_restart.png`). They live in the game save (inp), so they persist with a save, not on their own |
| The Free & Easy Day (sequence 1100) | starts; intro, choice, password screen (digits, Decision, "Password is invalid" for a wrong one), the Littlelip Theater gallery menu (cursor moves, B leaves with the closing line, back to the title). All tiles are locked in every save made here, so the viewers behind them (photo, event CG, movie, sound) were **not** exercised |
| Intermission: Condition / Friendship / Option | Friendship and Option screens open and close; Condition not opened |
| Photos | the Cameratron photo survives save → load and suspend → Continue without error; no screen that shows a stored photo was reached (album / viewer: open) |

### Dev aids added (src/main; input only unless noted)
- `--win-battle [TURN]`, F9 (writes game state by design: the cheat).
- `--autostart`: with a save present it loads slot 1 and stops at the intermission menu; `SWV_AUTO_TITLE=N`
  picks a main menu item (finds `SysMainMenu` by its vtable; item list +0x60, cursor +0x1C, input state =
  `SysMainMenu_State3` sub-state 6).
- `SWV_AUTO_SAVE=1`: Save at every intermission menu (slot under the cursor), then Resume.
- `SWV_AUTO_CHOICE=N`: start of the rotation in story choices.
- `SWV_AUTO_OBJECT=CHAR`, `SWV_AUTO_GOAL=X,Z`: objective missions (below).
- `SWV_SCRIPT_LOG=1`: the game's script log channel (`GnkLogPuts` channel 4, off in the release table). Only
  instructions of the outermost call level print their call text; nested ones print the result only. Not
  understood; `runs_cov/g_scr.gdb` (gdb breakpoints with Python) was used instead.
- Battle autoplay: three loops fixed. (1) A child window of the turn menu that the game itself opens wants A
  (Stratagem choice of 2004, a Situation screen shown by an event in 2006 / 2010); B only made the game open it
  again. Now B for the first three windows / 900 frames, then A, alternating. (2) The game opens the turn menu
  by itself when a unit can do nothing more ("Auto open"); the autoplay's lock-on A then picked the entry under
  the cursor. It closes the menu first. (3) The win cheat's kills cannot hit an open menu (above).

### Objective missions
What each one checks was read with `g_scr.gdb` (script instruction calls) and the event texts.
- **2006** (stone bodies, units 5-7, char 20003): the stage polls `slgUnitCheckIntersectPrimCol(statue, 2)`: a
  statue touching collision shape 2 of the hall, a capsule from (-40, 10, 459.5) to (40, 10, 459.5) (the deck
  entrance behind the start positions; read in gdb), is delivered. Enemy carriers (char 116) grab one with their
  attack and walk off; losing one is `slg_ev_05_17` and a restart. A STAR does not pick a statue up: A does not
  lock on to it (tried at 29 units, four presses, several units); **contact pushes it**. **Won by the rules**
  (run ob10: `SWV_AUTO_OBJECT=20003 SWV_AUTO_GOAL=0,452`, the win cheat clearing the enemies first): the
  autoplay stands behind a statue as seen from the entrance and walks at the entrance; `slg_ev_05_13` ran three
  times ("Here's the second body!", "We managed to save all of the stone women!"), then `slg_ev_05_middle`
  (the boss appears), `middle2`, the boss phases (two cheat kills), `slg_ev_05_ending` → 1054 → 1060
  (`keep/b2006_statues_pushed.png`, `keep/b2006_statues_delivered_to_boss.png`). Whether pushing is the Wii's
  mechanic too (rather than a carry that does not happen here) was **not** checked against Dolphin: open.
- **2009** (four robot generators, char 10017, one in each of areas 1-4, while the theatre takes damage every
  round: `slg_ev_08_21..23`, then a restart): with the cheat from turn 1 the enemies of each area go down and
  three generators were destroyed; the autoplay never entered area 3 in 50 rounds. Its exit map puts all four
  exits of area 0 at one position for this stage (`[auto] area exit 0..3: field 0 … pos 0,0,140`): autoplay,
  open. With a TURN gate the mission fails and restarts before the gate is reached. The run ended at its frame limit
  after 77 rounds (the theatre did not fall: the cheat keeps the areas the units are in empty).
- **2010** (protect the engines): won with the cheat from turn 1 (84 units over several areas, the autoplay's
  AreaMoves between them) → 2011. Not shown: a win by fighting alone; the engines being destroyed is the
  `slg_ev_09_*` failure path, seen in ep3.
- **2011** (barriers are map objects, char 20046, side 2; then the door): `SWV_AUTO_OBJECT=20046` + `--attack 10`
  + the cheat → 2012. The objects take lock-on and attacks like enemies.
- **2005** (toxin spots): the spots are enemy-side units; the cheat alone ends it (17 units) → 1043.

### Coverage table (this session unless noted; "cheat" = `--god --win-battle [N]`, autoplay does the rest)
| Sequence | Reached from | Ends in | Result |
|---|---|---|---|
| 1 title / main menu | boot, 1082, Discontinue, 1100 | 1010, 100 (Load), 1900 (Continue), 1100 | ok |
| 100 intermission menu | every episode part | next sequence | ok (Save, Option, Friendship, Resume used) |
| 1010-1012 | New Game | 2001 | ok (sessions 1-7) |
| 2001 | 1012 | 1013 | ok: cheat (18 units in three phases, boss body last); ASan with 4-5 boss rounds: no report |
| 1013 | 2001 | 100 → 1020 | ok |
| 1020-1024 | 1013 | 2002 | ok (ep2, b2; 1020 → 1021 → 1022 again here) |
| 2002 | 1024 | 1025 → 100 → 1030 | ok: cheat + AreaMoves; ASan through the boss phase (Kusakage thinks x8): no report |
| 1030-1033 | 1025 | 2003 | ok (ep3) |
| 2003 | 1033 | 100 → 1034 | ok |
| 1034 | 2003 | 2004 | ok (ep3) |
| 2004 | 1034 | 1035 → 100 → 1040 | ok after the autoplay fix (Stratagem window); ASan: no report |
| 1040-1042 | 1035 | 2005 | ok (ep3) |
| 2005 | 1042 | 1043 → 100 | ok: cheat; ASan over 30 events (not to the end): no report |
| 1043 | 2005 | 100 → 1050 | ok |
| 1050-1053 | 1043 | 2006 | ok (1053 → 2006: ep3) |
| 2006 | 1053 | 1054 → 100 → 1060 | ok: statues pushed to the deck entrance by the autoplay, enemies and boss by the cheat |
| 1054 | `--sequence` | 100 → 1060 | ok |
| 1060-1062 | 1054 | 100 → 2007 | ok |
| 2007 | 1062 | 1063 | ok: cheat (22 units) |
| 1063 | 2007 | 100 → 1070 | ok |
| 1070-1073 | 1063 | 100 → 2008 | ok |
| 2008 | 1073 | 100 → 1074 | ok; ASan: one report, fixed, clean on the second pass |
| 1074-1075 | 2008 | 2009 | ok (ep3) |
| 2009 | 1075 | (1076) | **open**: autoplay does not reach area 3 |
| 1076 | `--sequence` | 100 → 1080 | ok |
| 1080 | 1076 | 100 → 2010 | ok |
| 2010 | 1080 | 100 → 2011 | ok: cheat |
| 2011 | 2010 | 100 → 2012 | ok: cheat + object targets |
| 2012 | 2011 | 100 → 2013 | ok (in-battle analog LIPS: ep3) |
| 2013 | 2012 | 100 → 2014 | ok; ASan: no report |
| 2014 | 2013 | 1081 → 100 → 1082 | ok; ASan (Tenkafubu thinks x10): no report |
| 1081-1082 | 2014 | credits → 1 (title) | ok: the walker finds the scene now (ep3's restart rule); `keep/epilogue_1082_to_credits.png` |
| 1100 Free & Easy Day | main menu item 4 | 1 | ok as far as a locked gallery goes |
| 1900 Resume | main menu Continue | the suspended sequence | fixed (two decomp bugs) |
| 1005, 1006 | `--sequence` only (debug entries) | 1005 stays; 1006 → 100 → 1011 | ran, not looked at further |
| 1007 "Adv TokyoGameShow" | `--sequence` only | - | crashes: `AmvEvent_SetupEventPuppets` walks a NULL HSL node after `script: Stack Under Flow`. No menu leads there; not fixed |

### Open
- 2006: the pushing mechanic against the Wii.
- 2009: autoplay exit map; a win was not produced.
- Destroying a unit in another area leaves it in DESTROY (the cheat avoids it). What the Wii does: not checked.
- Free & Easy Day viewers and any album screen: nothing unlocked in the saves made here.
- `SWV_SCRIPT_LOG`: nested calls print no call text.
- Not compared with the Wii: every picture of this section. Screens seen for the first time on PC and looking
  right at contact-sheet size: Continue screen, Discontinue windows, Friendship chart, Stratagem window,
  Situation screen, password pad, gallery menu, staff credits.

## Session 10 — undub (the fan undub image: battle crash, movie subtitles)

Run dir `<scratchpad>/runs_undub` (`keep/`: comparison frames and Dolphin logs; `scripts/`: the checks named
below). Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`), build-g builds. The image tested is
an undub test image, SHA-1 `6b6a95e9…`, which is the reference build of the undub repo's current `patcher/`.

### What the undub image changes
Every file of the image was compared with the retail tree (byte compare; `changed.tsv`): **328 data files +
`main.dol`** differ, none is added or removed. 113 movies (`DISK1/MOVIE`, same Sofdec format: MPEG-1 640x448 +
ADX 48 kHz stereo), `VOICE/vl0.afs` and `vl1.afs` (same entry counts, all ADX v4 / type 3; a few more 22.05 and
44.1 kHz mono entries), `firstread.bin` (the movie subtitle text: 437 entries, empty strings in retail), 156
files under `SLG` (event scripts, gardens, info panels, units), 43 under `MARS`, 8 `IF`, 4 `LONGDAY`, 2 `ADV`.
(The undub's recipe lists 522 files; 193 of its "merged" outputs are byte-identical to the retail files.)

### The battle crash: defective data on the image, the Wii crashes the same way
- **Root cause.** The undub's rename pass (`namefix.py`, its build step 1b) rewrites text tables (GTPA chunks)
  in 42 files — all 24 `SLG/Sxx/slg_garden_*.gdr`, 15 `SLG/ARMS/slg_infomation_*.arm`, 3 LONGDAY `*.bf1` — and
  stored the rebuilt chunk padded to 4 bytes. The game needs every chunk on a multiple of 16: `GnuChunk_Next`
  steps to the sibling with `(end + 15) & ~15`, and several loaders sum 16-rounded sizes. In
  `slg_garden_00_00.gdr` the GTPA grows from 0x9D10 to 0xA1B4 bytes, the next chunk (`ARMS`) sits at 0x35564,
  `GnuChunk_Next` lands on 0x35570 inside it, `SlgGarden_solveArmsR` does not find the `ARMS` tag, the garden's
  ARMS `GnuGro3` stays NULL and `SlgArmsSystem_CreateResourceInGarden` reads `->g3enCount` (offset 0x68) from it.
- **Wii side (Dolphin 2609b, undub ISO, GDB-stub jump to sequence 2001 as in session 9 dref):** the same two
  log lines `Fail _solveArmsR()` / `Fail _solveArmsN()`, then with `Core.MMU = True`: `Unhandled Exception 2`,
  SRR0 `0x80165AA0` (`lwz r0,0x68(r4)`, r4 = 0, `SlgArmsSystem_CreateResourceInGarden`+0xC), DAR `0x68`, LR
  `0x8019BFE4` (`SlgMain_Phase2Pre`), back chain `fn_801C55D4`, `IzTask_WalkPhase2`. With Dolphin's default
  (MMU off) the NULL read returns memory contents, the game logs `CreateResourceInGarden() The number of
  resources is different.(Gro3=0. Define=11` and goes on without those resources ("Invalid read from
  0x00000068, PC = 0x80165aa0" is Dolphin's warning for it). Retail image, same jump, MMU on: no error. So the
  PC segfault was the faithful result; nothing in the port was wrong. Logs: `keep/dolphin_*_2001.log`.
- **Fix at the source (undub repo, uncommitted there):** `namefix.fix_file` pads the rebuilt GTPA body to 16
  when the original chunk ended on 16; `chunks.misaligned()` + a check in `tests/check_build.py`; NOTES §9.
  The fixed `fix_file` gives 42 of 42 fully aligned files. Proof with one corrected file
  (`slg_garden_00_00.gdr` = the image's file with its GTPA padded, what the fixed build produces): Dolphin with
  MMU on, booted from an extracted tree, starts battle 2001 with no error (`keep/dolphin_undub_fixedgdr_*`);
  the PC game too, without its repair triggering. The patcher kit (`patcher/`, recipe hashes, reference ISO
  SHA-1) has to be regenerated with the PS2 discs; that was not possible here.
- **Port: workaround for the existing image** (`platform/cri/src/chunk_repair.cpp`, used by `File::open` in
  `cri_core.cpp`; the game reads all data files through ADXF, the DVD API is not used for them). A file whose
  size is not a multiple of 16 and that starts with a chunk header is parsed (directory chunks by their offset
  table, chunk sequences), zero padding is inserted behind each GTPA chunk that starts aligned and ends
  unaligned, sizes and offset tables of the enclosing chunks are adjusted, and the result is used only if every
  chunk of it is aligned. One log line per file (`[cri] …: chunk alignment repaired`). Retail: an offline run
  over the whole retail tree changes 0 of 3,100 chunk files (46 files have a size that is not a multiple of 16;
  12 of them are chunk files, the unaligned `MARS/GR/dummy/*.GRD`, which have no GTPA and stay as they are); the
  C++ and the Python prototype (`scripts/repair.py`, `crcmp.py`) agree on every file of both trees. Listed as
  deviation 5. A first version in `platform/rvl/src/dvd.cpp` was dropped: that path is never taken.

### Movie subtitles (the undub's dol patch)
- **Wii.** The program keeps the PS2 subtitle runner: `GnuMovie` (vtable `0x803EC7C0`, one per playing movie),
  `GnuMovie_AddMovie` finds the movie's track in the GHSL script of `firstread.bin` child GSTR by `movieId`,
  `GnuMovie_Phase2Pre` picks the `Text` entry for the current movie frame, fills the text buffer `f108`
  (`GnuTextGtpaInitParam` / `GnuTextGtpaPrint`: position, colours, outline come from the entry's 19 parameters)
  and sets flag 0x2000, clears it at the entry's end frame. The draw slot (7, `GnuMovie_Phase3Pre`) is an empty
  function, and retail text is empty. `dolpatch.py` writes 29 instructions into zero padding at `0x80005AB4`
  and points slot 7 there; disassembled, it is
  `if ((f4 & 0x2000) && f108) { GnuEnvChange e(3, 0x64, 1, 1); IzMtx_Identity(HyEnv_GetMatrix(gHyCurrentEnv));
  GnuTextBuf_Draw(f108); }` — the body of `LdPhotoViewer_Phase3Pre` with this object's flag and buffer. All
  movies with a track in the script get subtitles (435 text lines).
- **PC.** The same body in `GnuMovie_Phase3Pre` under `TARGET_PC` (decomp `src/auto/text_800BC65C.cpp`), enabled
  by a flag that `GnuMovie_SetHsl` sets when the movie text table has at least one non-empty string (a read-only
  scan; log line `[GnuMovie] the movie text table has subtitle text`). One binary: retail data draws nothing.
- **Verified.** New Game, movie mv1000: subtitle lines appear and change with the movie, same position and
  style as Dolphin running the undub image (`keep/subtitles_dolphin_vs_pc.png`). Retail data, same frames: no
  subtitle; frames without a subtitle are pixel-identical between retail and undub data, frames with one differ
  only inside the subtitle box (315x39 pixels at 159,361).

### Audio and play checks with undub data
- Movie audio: the game's output captured with `SDL_AUDIODRIVER=disk` correlates 1.0000 with FFmpeg's decode of
  the undub's mv1000 audio track (0.12 with the retail track), gain 0.794, the same gain as retail data against
  the retail track; no clipped samples.
- Voices: breakpoints on the ADXT start calls give the AFS entries (opening scene vl0 509–517, sequence 1013
  vl0 498–504); the capture matches FFmpeg's decode of the undub entries (0.82–0.95 over the speech, music
  playing under it; 0.00 against the retail entries), gain 0.7.
- `--autostart 600 --autobattle --god --attack 10 --sequence 2001 --frames 40000`: undub and retail data go
  through the same tutorial steps and fights, exit 0, no error line besides the one both have
  (`ROFS work is not enough`); sequence 2002 (another repaired garden) starts and plays; sequence 1013 plays.
- Not verified: the LONGDAY viewers and the battle info panels in play (their files repair to aligned files
  offline), the 25 largest changed movies (not extracted, disk quota), anything past episode 1 with undub data.
- Seen, not followed up: in battle 2001 some tutorial prompts show a PlayStation controller with undub data
  where retail shows the Wii Remote (`keep/battle2001_undub_top_retail_bottom.png`): the undub took that
  picture from the PS2 disc. Data of the image, the same on the Wii presumably; not checked in Dolphin.

### Installer
`installer/src/swv_install.c`: a known dol patch gets a note instead of the warning; `installer/package.py`:
manifest text for the undub dol and a README paragraph; `docs/installer.md` updated. `dist/` was not rebuilt.

### Addendum: the undub image was rebuilt (corrected reference `bc8462d8…`)
The undub repo's fix was built with both PS2 discs (`build.py`, `make_kit.py`, `apply_undub.py` end to end) and
the undub test image replaced: old SHA-1 `6b6a95e9…` (defective), new
`bc8462d844c1ec7c16c60eb492e9f7456398ecc3`, same size. Only the 42 files (plus FST / H3 / TMD) differ. With the
new image: Dolphin with MMU on starts battle 2001 without error; the PC game logs no
`chunk alignment repaired` line (the repair in `platform/cri/src/chunk_repair.cpp` stays for images built with
the first kit). `fix_alignment.py` in the undub repo turns an old image into the new one without the PS2 discs.

### Addendum 2: the PlayStation controller in the tutorial prompts (undub reference `b9fbf3bd…`)
The prompts are movies (`DISK1/MOVIE/mv2600..mv2622`, a battle clip with the controller diagram in the picture),
not textures. The undub build had replaced four of the Wii's clips (mv2604, mv2606, mv2607, mv2618) by the PS2
ones, and the Wii-only mv3320 by the PS2 file of that name (a copy of mv3220). The undub now keeps those five
Wii files (its NOTES section 10); the undub test image was replaced again: old SHA-1 `bc8462d8…`, new
`b9fbf3bd687fae1b4048f74f7b303d21a66a9156`. Only the five movies (plus FST / H3 / TMD) differ, `main.dol` is
unchanged. PC game with the new data, `--autostart 600 --autobattle --sequence 2001`: Wii Remote + Nunchuk in the
attack tutorial (f20000–f30000), no `chunk alignment repaired` line, opening movie subtitles drawn.

### Addendum 3: mv3320 with the Japanese sound track (undub reference `e84946a9…`, optional third disc)
mv3320 is not a Wii-only movie: the Japanese PS2 release (SLPM-67009) has it, the US PS2 discs carry a wrong copy
of mv3220 under that name, and the Wii restored it with a new sound track. The undub kit now takes an optional
`--jpn-disc` and then builds mv3320 from the Wii video packs and the Japanese release's sound packs (its NOTES
section 10b). Two undub references exist since: `b9fbf3bd…` (two discs, unchanged) and
`e84946a9408b0cdabdc4c34b8fe19e70569c5678` (three discs); they differ in `DISK1/MOVIE/mv3320.sfd` only, `main.dol`
is the same. The undub test image was replaced by the second one (old SHA-1 `b9fbf3bd…`). PC game, build-g
unchanged, a scratch data tree with the new file in the place of mv1000, `--autostart`: the movie plays from the
first to the last frame at its rate (the same screenshots as with the retail mv3320 put there), and the sound
output captured with `SDL_AUDIODRIVER=disk` correlates 1.0000 with FFmpeg's decode of the Japanese track (0.73
with the retail track), gain 0.794, no drift. The scene itself (late in the game) was not played.

## Session 11 — key (the installer no longer contains the Wii common key)

Decision (user): the installer must ask for the Wii common key, as the undub kit's `fix_alignment.py` does; the
key must not be in the repository, the artifacts, logs, docs or test scripts in any form. Details:
`docs/installer.md`, section 3 "The Wii common key" and "Session 11" under Results.

- `installer/src/disc.c` has no key any more. `disc_open` reads the unencrypted headers only; `disc_unlock`
  takes the key from the caller, decrypts the title key and requires the partition's boot header to decrypt to
  the disc's game ID.
- `swv-install` takes the key from `--common-key HEX32`, `--common-key-file PATH`, `WII_COMMON_KEY`,
  `common-key.bin` / `common-key.txt` next to the program, or a prompt with hidden input (terminal; on Windows
  the console window, also after a double-click). It checks it against the SHA-256 in
  `installer/src/key_fingerprint.h` before any work and never stores, prints or logs it. No key and no
  terminal: exit code 1 with the list of ways.
- `installer/keyscan.py` + `installer/src/keyscan.c`: a scan that finds the key in files without knowing it
  (hash of every 16-byte window and of every text spelling against the fingerprint; self test on a random
  value each run). Modes `tree`, `history`, `paths`. `installer/package.py` runs it over everything it ships
  and fails on a hit.
- Both artifacts rebuilt and tested (Linux natively, Windows under Wine) with every input method, a wrong key
  and no key. The working tree and both artifacts scan clean.
- **Open, before the first push:** the key is still in the git history, in the commits that contain the
  earlier `installer/src/disc.c` (`python3 installer/keyscan.py history` lists them). That history has to be
  rewritten; it was not done in this session.

## Session 12 — b9

Run dir: `<scratchpad>/runs_b9` (own headless weston displays, own Dolphin user dir, stub port 24391; `run.sh`,
`q.gdb` + `pq.sh` = a running PC game under gdb that executes a Python file on SIGUSR2, `g_scr2.gdb` = script
instruction calls with results, `dscripts/` = the dref Dolphin scripts plus `d2006.py`, `d_slips.py`,
`tools/msx_unpack.py`). Evidence in `runs_b9/keep/`. Nothing committed. **No decomp change in this session**
(`main.dol` SHA-1 `bcac2ab2…`, `indirect_call_scan.py`: 1002 sites, A/B/C 0): every open point turned out to be
the autoplay or the game's own behaviour, the same on the Wii. Changed: `src/main/dev_autobattle.cpp`,
`src/main/main.cpp` (dev tooling only), `docs/controls.md` (three new dev switches).

### Battle 2009 (four generators): won. The autoplay sampled too small an area for exits
- The "four exits of area 0 at one position" is not a defect: the position in an exit record (`gSlgWork->f50`,
  entries of 0x9C bytes) is where the unit **arrives**, and all four generator areas are entered at (0, 0, 140).
  The eight records were dumped from Dolphin and from the PC at the first player turn and compared word by word
  (`keep/b2009_exit_table_*.txt`): equal, except the fourth component of the 4-float rows (+0x3C, +0x4C, …,
  never written, heap garbage on both). The area diagram in the HUD is the same picture
  (`keep/b2009_first_turn_pc_vs_dolphin.png`).
- Cause: `slg_exits` looked for exit floor polygons on a fixed square of ±402 units. The hub of this stage is
  1312 x 2080 units and its exit to area 3 lies around (50, -630). Now the field's own grid gives the area
  (`SlgMapSys_GetFieldGrid`: origin, cell size, cell counts; 6-unit steps, wider on huge fields): 7346 exit
  cells instead of 1982.
- Result (run w1, `--autostart 600 --autobattle --god --win-battle --sequence 2009`): generators (char 10017)
  destroyed in areas 1, 4, 2, 3 (units 6, 9, 7, 8, at f13172 / f24223 / f49885 / f62545), events
  `slg_ev_08_11..15`, `slg_ev_08_ending` (the meteor CGs), then 2009 → 1076 → 100 → 1080 → 100 → 2010 in the same
  process (`keep/b2009_ending_sheet.png`). Stage 2009 has no boss unit. Its clock (the theatre taking damage,
  `slg_ev_08_21..23`) did not come up in that six-round win; in a second run with the final build (w3, seven
  rounds, generators at f30605 / f49967 / f62629 / f81110) `slg_ev_08_21` ran once between the first and the
  second generator and `slg_ev_08_ending` started (frame limit before the sequence change).
- **A unit destroyed in another area stays in DESTROY on the Wii too.** Dolphin and PC, same stage, first player
  turn, same injection (`SlgUnitSys_AddKill(unitSys, 0, 27, 0)` + `gSlgWork->f10 = 2`; unit 27 is in area 1, the
  unit in control in area 0): on both the unit goes to state 21 with flags +0xA4 = EC080040, +0xAC = 0x40 and is
  still there a minute later, the player's unit stays in control. So the win cheat's rule (only the current
  area) matches the game; nothing to fix.

### Mission 2010 (protect the Ahab): rules read from the run, won without the cheat in round 1
What the stage is (script calls from `g_scr2.gdb`, `keep/b2010_script_calls.txt`; unit life is the s16 at unit
+0x6E, maximum +0x6C, which is what `slgUnitGetLife` returns; the autoplay's status line prints it now):
- Three areas. Unit 44 (char 20027, area 0, life 675 of 1300) and unit 45 (char 20030, area 1, 550 of 1300) are
  the two main engines, unit 46 (char 20031, area 2, 750 of 750) is the steam valve. Dolphin has the same
  three values at the first player turn (RAM at unit +0x6C).
- Char 10023 (six each in areas 0 and 1 at the start, more from the generators every round) is a bomb: its
  think picks the engine of its area (`[SLG][Think] Target candidacy unit id: 44`), walks there, attacks once and
  destroys itself; the engine loses 125. The valve is hit by ordinary attacks of the area-2 enemies (about 60-100
  each). The script polls `slgUnitGetLife(44 / 45 / 46)` and the destroy counts every frame.
- Fail: the valve destroyed → `slg_ev_09_20` ("A steam valve was destroyed!"), or both engines destroyed →
  `slg_ev_09_19` at the first ("there's only one engine left"), `slg_ev_09_22` at the second ("All the engines
  are lost"); either way the stage restarts with the lives reset (seen: 675 / 550 / 750 again). Both paths ran
  (`keep/b2010_fail_engine_life.txt`: plain `--god` autoplay, engines at 175 / 175 after the first enemy phase,
  both gone in the second; run p4: the valve).
- Win: six ascents (the "Ahab rise" think and a pair of `slg_ev_09_12` each: 2000 … 7000 feet), with
  `slg_ev_09_middle` after the fourth and `slg_ev_09_ending` after the sixth, then 100 → 2011.
- **Won** (runs p3 and p5: `SWV_AUTO_PRIORITY=10023 --god --attack 10 --win-battle 2`; p4 with `--win-battle 3`
  after one failed attempt and restart): round 1 is played without the cheat. `keep/b2010_win_engine_life.txt`:
  in the first enemy phase four bombs take engine 44 from 675 to 175 and three take 45 from 550 to 175, the valve
  goes 750 → 571; in round 2 engine 45 is destroyed (`slg_ev_09_19`); 44 (175) and the valve (571) survive the
  remaining rounds while bombs keep being generated (18 of the 59 cheat kills are bombs); six ascents, middle,
  ending, 2011. `--god` does not protect the engines (it covers character ids below 100 only).
- Not achieved: a win with no instant kills at all. The autoplay with `SWV_AUTO_PRIORITY=10023 --god --attack 10`
  alone loses both engines within three rounds: it does not split the units between the areas or stand in the bombs' way.
  That is the autoplay, not the mission. `SWV_AUTO_PRIORITY=CHAR[,CHAR…]` (new) makes enemies of those ids the
  first targets.
- The trace script: gdb breakpoints with Python on every polled instruction leave 3-10 frames per second, so the
  polled ones are sampled in bursts of 40 hits after each unit turn (`SlgThinkBeginTurn_ctor` and three more as
  pacers). The stage scripts (`slg_bs1_NN.bs1`, chunk `MSCR`) are byte code; there is no disassembler, the rules
  above are from calls and results.

### Battle 2006 statues: pushing is the Wii's mechanic too, there is no carry for the player
Dolphin, sequence 2006 by the sequence jump, enemies removed with the dref kill + review, a STAR put next to
statue 5 (unit position written through the stub; the hall has a balcony rail between the start and the statue
and the stub driver has no path finding):
- Walking into the statue moves it: STAR from (8, -149) towards +z, statue from (0, -11) to (-19.6, 46.0) over
  seven polls, always about 29 units ahead of the STAR, until a floor step stops it
  (`keep/b2006_dolphin_push_sequence.png`).
- A next to it (28.8 units, four presses): no lock-on (the unit stays in state 6), statue flag +0xAC stays 0.
- PC, same start, `S` held: the statue is pushed from (0, -11) to (-9.1, 3.7) and then slides off to the side
  as the STAR passes (it came in 8 units off centre, the Dolphin walk was steered to the centre). Same
  mechanic; the two walks were not the same input, so the distances are not comparable. Nothing to fix.

### Stick LIPS: both dials score on PC, mapping as on the Wii, every gesture type completes
- Mapping (decomp `AdvStickLips_CmdLips`, text_801DB44C.cpp, device types 0 / 1): left dial record (unit +0xD0)
  = Nunchuk stick, right dial record (+0x13C) = D-pad as an 8-way stick (diagonals 0.707). Dolphin, sequence
  1033, first stick LIPS, each gesture played with one input only (`keep/slips_dolphin_stick_vs_dpad.log`):
  `n.arl` D-pad only → right record done, gauge 0.498 → 0.518; `alr.n` stick only → left record done
  (flags E8010000, the PC's value), 0.501 → 0.521; then `n.alu`, `ard.n`, `n.hll`, `hrr.n` the same way. The PC
  plays the same six pairs with the same gains (0.500 → 0.521 → 0.542 …).
- PC, injected stick + D-pad (`keep/slips_pc_inject_*.log`) and **keyboard events** (`SWV_AUTO_SLIPS=keys`, new:
  W A S D and the arrow keys as SDL key events through aurora's bindings, `keep/slips_pc_keys_*.log`): the
  stick dial completes and scores alone (`alr.n`, `ard.n`, `hrr.n` in 1033) and together with the D-pad dial
  (1041: `hlu.hru`, `hlr.hrl`, `9ru.9ru`, `9lu.9lu`, `d.d`, `u.u`, `9rd.9rd`, gauge to 1.0), with both kinds of
  input. The autoplay prints one line per scored pair now. The earlier "only the D-pad side was seen scoring"
  was the scenes that had been looked at, plus one autoplay defect: an analog arc stopped on the exact end
  angle, which after the float round trip is one unit short for `ard` and `arl`; it now turns 11 degrees past
  the end (done is the end and up to 45 degrees beyond).
- Gesture types in the data. The story scripts are `MARS/SCRIPT/*.msX`, LZ-compressed chunks (flag 0x400,
  `GnuLzDecoder`: inverted bytes, 8 KiB window; not encrypted as `docs/platform_spec.md` says);
  `runs_b9/tools/msx_unpack.py` unpacks them. 16 story scripts (s0103 … s0703) and `test.msX` hold about 100 gesture
  strings, "left.right|left.right|…". Of the 32 gestures only `aru` is never used; `hru`, `hld`, `alu` occur on
  the D-pad dial only and `hrd`, `ald`, `alr` on the stick dial only. The families: holds `u d l r`,
  quarter turns `9r* 9l*`, half turns `hr* hl*`, 337.5-degree arcs `ar* al*`, wiggles `t y`, free turns `R L`.
  31 different pairs ask for both dials at once (`d.d` 33 times, `u.u` 25, `l.r` 16, `d.u` 15, `9rd.9rd` 12, …).
- `SWV_SLIPS_SELFTEST=1` (new) runs the game's recognizer (`fn_801DD7E4`) over all 32 table entries with a
  smooth analog turn, 45-degree steps (keys rolled over neighbours, a D-pad) and 90-degree steps with gaps (one
  key at a time): 96 of 96 complete (`keep/slips_selftest.txt`). So keyboard W A S D + arrows and gamepad left
  stick + D-pad can do every gesture. A digital direction finishes the 337.5-degree arcs on the full turn.
- Not tested: a physical gamepad (the injected stick enters at KPAD, below aurora's gamepad binding).

### Debug sequence 1007 ("Adv TokyoGameShow"): fails on the Wii in the same place
Dolphin, sequence jump to 1007: the trade-show demo runs (Japanese text; room scene, a LIPS, theatre, street, the
area map, `keep/seq1007_dolphin_runs.png`) and freezes when an area is entered on the map: the main thread
never leaves `IzHsl_ParseElement` ← `IzHslNode_GetChildCount` ← `AmvEvent_SetupEventPuppets+0x220` ←
`fn_801EC6F0` ← `AmvConductor_Phase2Pre` (`keep/seq1007_dolphin_backtrace.txt`), the picture stays on the map.
That is the PC's call chain; there the NULL node is a segmentation fault instead of an endless walk through
low memory. The PC log before it: `[AMV] EVE Version Disagree. K[502031] D[-1]`, `AMConductor : Run Module
[1_701_NW]`, `script: Stack Under Flow`: the demo's map data does not fit the final game. Not a port bug, not
changed; no menu leads there.

### Open
- 2010 by fighting alone (autoplay tactics).
- 2009: the later steps of the theatre-damage clock (`slg_ev_08_22`, `_23`) and the failure they lead to.
- 2006: a like-for-like push (same input on both sides).
- `README.md` / `docs/PLAN.md` still say 2009 was not won; `docs/platform_spec.md` calls msX "encrypted".

## Session 13 — opt

Request: an expanded options menu with fullscreen / windowed, English / Japanese audio and text, and
separate volumes. Design and user description: `docs/options.md`. Run dir `<scratchpad>/runs_opt` (own headless
weston display, 1280x720; `run.sh` / `seq.sh` start a private copy of the binary, `xshot.sh` captures the
game's window from the X side, `scripts/` has the analysis scripts named below). Nothing committed. Decomp
`main.dol` SHA-1 unchanged (`bcac2ab2…`), build-g builds; `abi_check.py --platform`, `indirect_call_scan.py`,
`narrow_return_scan.py`, `bitfield_scan.py`: no findings.

### What was found first

- **The Options screen is baked art.** `SysOption` plays `IF/ECATCH/option.dia` through the animation player;
  rows, values and highlights are animation tracks (`AbkPlayer_SetCurrentMomlistId` with ids `0xB + row`,
  `0x1F + row`, `0x26`, `0x29`, `0x2A`), no text is drawn at run time. New rows are not possible without new
  art, so the port's settings are a screen of their own (`src/main/pc_options.cpp`, Dear ImGui draw lists).
- **The game's sound grouping**: `GnkMsManager` creates three ADX players, two for voices (`f450[0..1]`) and
  one for BGM (`f680`); everything from the sound archive goes through one nw4r player (`SE_PLAYER`); movies
  have their own sound track. With `SWV_CRI_LOG=1` the opening shows it: `BGM028`, `BGM004`, `BGM046`, `BGM047`,
  `BGM045`, `BGM050` start on the music player, voice-archive entries 509… on the voice players.
- **What the undub image changes** (current image `e84946a9…` against the retail disc, every file compared):
  325 data files: 110 movies, `vl0.afs` / `vl1.afs`, and 213 others. By chunk type of the difference: 125
  files differ in a script chunk (`MSCR`: instructions and text together), 48 in a text table (`GTPA`), 21 in
  textures (`HTSF`), 13 in a battle-map script (`GHSL`), 5 in a raw tail (`option.dia`, `saveload.dia`,
  `continue.dia`, `tcvr.bin`, `MRS_GRBIND.DAT`), 1 in `ABRS`. `firstread.bin` differs in one `GTPA` only (the
  movie subtitle table). Files that carry both "text" and "voice" matter: every script file (lines and the
  voice entry each plays), every movie (picture and sound). That, and the decision taken on it, is why the
  version is one switch (`docs/options.md`, B.2). Script: `scripts/chunkdiff.py`, list in `chunkdiff.txt`.
- Files of the other version that are read at boot and kept (log of an undub run, `from the overlay:` lines
  before the title): `firstread.bin`, `VOICE/vl0.afs` (its table), `IF/CAUTION/mccheck.gtp`. Hence "takes effect
  at the next start".

### What was built

| Part | Where |
|---|---|
| settings file, overrides, installed-data description, overlay check | `src/main/pc_settings.cpp` |
| the screen, the label on the game's Options screen, fullscreen switch | `src/main/pc_options.cpp` |
| options, hotkeys (event watch: F1, Esc, F11, Alt+Enter), dev options `--mouse`, `--resize`, `--exec`, `--key alt+…` | `src/main/main.cpp` |
| UI callback and hold loop, run-time render scale / glow setters, `window resized` log | `platform/gfx/src/vi.cpp`, `gx_bridge.cpp` |
| emulated-remote poll for the UI, suppress-until-release | `platform/gfx/src/input.cpp` |
| overlay root in the file layer; volume categories; movie hold; `SWV_CRI_LOG` | `platform/cri/src/cri_core.cpp`, `mixer.cpp`, `adxt.cpp`, `mwply.cpp`, `adxf.cpp` |
| overlay in the DVD index | `platform/rvl/src/dvd.cpp` |
| effects and master gain | `platform/snd/src/snd_engine.cpp`, `snd_sdl.cpp` |
| second image, overlay extraction by content, list, ini | `installer/src/swv_install.c`, `installer/package.py` |
| decomp (`TARGET_PC`): `swv_pc_options_screen()` in `SysOption_State3`; `swv_cri_adxt_set_category` in the `GnkMsManager` constructor | `src/auto/text_800CF5F4.cpp`, `src/auto/gnk_ms_manager.cpp` |

### Bugs met on the way (all in the new code)

- The press that opened the screen closed it again: a pad read between two samples returns none, which looked
  like "released". The poll keeps the last sample, and the screen waits for three reads without a button.
- The left mouse button is also the remote's A: a click on the label confirmed the row under the game's cursor,
  and a click inside the screen confirmed the selected row. The game's Options screen takes no input while the
  button is down on the label; inside the screen A is ignored while the mouse button is down.
- A pointer resting over the panel selected its row when the screen opened; only a pointer that moves selects.
- The dev autoplay (`--autostart`, `--autobattle`) pressed A in the screen; it injects nothing while it is open.

### Verification

All from frame sequences and captures in `<scratchpad>/runs_opt`; the screen is drawn over the game's picture
by aurora, so `--screenshot` (the game's frame buffer) does not show it and the window was captured from the X
server instead (`--exec F:xshot.sh`).

| What | How | Result |
|---|---|---|
| open from the main menu's Options screen, keyboard | `t4`: Tab on the Options screen, mouse on a bar, click on Close, click on the label, B, B | opens, Music 74 % by mouse, closes, label click opens, B closes, B leaves Options (`t4/m.png`) |
| gamepad | `g1`: virtual Xbox pad (uinput; `scripts/vpadd.py`), Back, D-pad, left stick, A, B | Back opens, D-pad / stick move and change (Voices 85 %, Master 45 % with auto-repeat), B closes, B leaves Options (`g1/m.png`) |
| ADV scene | `adv1`: Plus → Option → Tab → Voices 90 % → B, B, B → text goes on; then F1 in the middle of a line | every step as expected; with F1 the half-typed line stays as it is and continues after closing (`adv1/m.png`) |
| battle 2001, first player turn | `bat1`: the same path, then F1 / Esc | as expected, the battle goes on (`bat1/m.png`) |
| movie held | `hold1`: F1 for 180 frames during the opening movie, audio captured | the movie's sound stops and resumes 2.944 s later, correlation 1.000 with the movie track before and after, nothing skipped |
| fullscreen | `f1`, `f4`, `f6` | F11, Alt+Enter and the row set and clear `_NET_WM_STATE_FULLSCREEN`; started with `fullscreen=1` the 1280x720 output shows the 960x720 picture with black bars; a run-time resize to 1200x600 and 640x700 keeps 4:3 and the panel stays centred in the picture (`f6/m.png`). **Not shown here:** 4:3 after a run-time switch. This weston marks the window fullscreen without resizing it (SDL reports no size change) and scales the old 800x600 surface to the output, so the capture is stretched; the resize path itself works (`f6`). Needs a look on a real desktop |
| rows | `d1`, `d2` | Internal resolution 1x: frame buffer 1280x960 → 640x480 when the screen closes; Glow edges, VSync toggle; Defaults resets display and volumes and keeps unknown ini lines and comments |
| persistence | `p1` → `p2` | Music 60 % and Game version Undub are in the ini after closing; the next start uses them (`p_sheet.png`) |
| volumes independent | captures of the opening with one setting at 50 % each (`volume_results.txt`, `scripts/gains.py`: each source is located by cross-correlation with FFmpeg's decode, gain = projection) | default: music 0.794, movie 0.794, voices 0.707. Voices 50 %: voices 0.35, music and movie unchanged. Music 50 %: music 0.397, rest unchanged. Movies 50 %: movie 0.397, rest unchanged. Master 50 %: all halved. Sound effects: with the other three at 0 only effects are left; at 40 % the same events have gain 0.400 against 100 % (correlation 1.000) and the whole capture's RMS ratio is 0.400; with effects at 50 % music, movie and voices are unchanged |
| defaults, sound | the CRI and nw4r test tools built from the previous commit and from this tree, same commands (`cri_test adxt` BGM050 and BGM003 with loop, `cri_test movie` mv0002, `snd_test api`) | all 6 output files byte-identical (`off-base.sha` = `off-new.sha`) |
| defaults, picture | the build before this work and the new one, `--autostart`, screenshots every 150 frames to 2700 | 15 of 18 frames pixel-identical; the other three (1500, 1650, 1800: the animated title) differ by the same amount between two runs of the old build |
| game version | `u2` (ini with both versions, `--game-version undub`), sound captured | log: `game version: Undub`, `the movie text table has subtitle text`; the opening movie correlates 1.000 with the undub's mv1000 track (0.18 with the retail one), voice entries 509–516 match the undub archive (median gain 0.703) and not the retail one; with the US release (`v_def`) it is the other way round |
| version on screen | `n1013_us` / `n1013_undub`, sequence 1013 with paced presses | identical dialogue up to the character movie, which has subtitles only in the undub (`n1013_pairs.png`). A line with a changed *name* was not caught on screen; that the scripts differ is shown by the data (`scripts/sdiff.py` on `s0102.msX`: "photos" → "bromides" from string 113 on) and by the `from the overlay:` log lines |
| incomplete overlay | `brk`: one overlay file removed, ini asks for the undub | `game_version=undub is not available (a file of the other version is missing …)`, the US release runs, the row is greyed out with the reason (`brk/greyed.png`) |
| installer | `inst/t1.log` … `inst/final.log` | `docs/installer.md`, "Two game versions in one installation" |

The scratch installation needed 4.0 GB for the overlay while the tests ran (above the 3 GB the run dir was meant
to stay under); the movies except mv1000 were deleted afterwards (`inst/PRUNED.txt`), so that overlay is
incomplete now.

### Release artifacts

`tools/build_release.sh linux` and `windows`, then `installer/package.py linux` and `windows`: both archives in
`dist/` were rebuilt (all checks of `package.py` pass). The Linux archive was unpacked and run end to end
against the scratch installation (compile, link, test run: `inst/final.log`). The Windows archive was built
only: not run under Wine in this session.

### Open

- Fullscreen switched at run time on a real desktop (see the table).
- The Windows build of all of this: built, not run.
- An installation with the undub as the base and the US release as the overlay: same code, not run.
- A suspended scene ("Discontinue") made with one version and continued with the other.
- The screen in a window lower than about 420 pixels.

### Addendum: HOME opens the settings, stick dead zone, both versions in the developer build

Three follow-ups from play-testing. Decomp `main.dol` SHA-1 unchanged; build-g builds.

**HOME.** What the game did with HOME on the PC, from the code (`GnkHbm_Calc`, decomp `src/auto/homebutton.cpp`):
with the menu allowed it stops rumble, remembers and mutes the volumes, pauses BGM, voices and sounds, starts
the menu, and because the stubbed menu reports "closed" at once, undoes all of it in the same call; with the
menu forbidden (`GnkHbm_SetIconEnable`) it fades the "not available" icon in and out. Nothing else reads the
button. The allowed case now calls `swv_pc_home_button()` and skips the rest; the forbidden case is untouched.
Before the game has loaded its HOME menu data (strap screen, first logos) the button does nothing, as before.
Second gamepad way for systems that keep the Guide button: both stick buttons held for 30 frames
(`swv_input_stick_clicks_held`). Label on the game's Options screen and the panel footer name HOME / F1.
Run `h1` (virtual pad, input trace): Guide at frames 700 and 800 (strap screen) reaches the game as HOME
(`hold=8000`) and nothing opens; Guide at 1500 opens, at 1600 closes; Backspace opens and closes; both stick
buttons held 0.9 s open, and again close. **Not tested:** a physical controller's Guide button (whether the
desktop passes it on), and the forbidden case with its icon (not reached in a run).

**Stick dead zone.** Before: aurora cuts each gamepad axis below 8000/32767 (24.4 %) and passes the rest
unscaled; nothing else on the way to the game; the game's pad client then ignores each axis below 48/128 and
takes 64/128 as a direction (`IzPadAxis_ToButtons`, set up in `text_800147A0.c`). New setting `stick_deadzone`:
`standard` (default, nothing changed, aurora's profile not touched) or 0–50 % radial with rescaling on the
Nunchuk stick, the same percentage per axis on the pointer stick (`platform/gfx/src/input.cpp`). The panel's
"Controller" row shows the stick live. Run `z1` (virtual pad held at a drift of 0.15 / 0.10; `z1/m.png`):
Standard → game 0.00 / 0.00; 0 % → the drift passes; 10 % → 0.06 (expected (0.155 - 0.1) / 0.9); 20 % → 0;
full right at 20 % → 1.00; full diagonal → 0.71 / 0.71; half right → 0.37 (expected 0.375). In that run an axis
that did not move after the setting changed kept its old result until it moved (aurora evaluates an axis on
change): noted as a limitation. `SWV_SLIPS_SELFTEST=1` with 30 %: 0 of 96 combinations fail, as before (the
self-test feeds the game's recognizer directly, so this only shows nothing else broke).
Battle 2001 by the autoplay (its stick input goes through the dead zone), `--god --attack 10`, 45,000 frames,
Standard against 30 % (`bzstd`, `bz30`): in both the player unit goes through MYTURN, MOVE, ATK_NORMAL and
END_TURN and is logged at 5 different positions. That is a coarse check (the autoplay pushes the stick fully);
fine movement with a dead zone needs a hand on a stick.

**Both versions in the developer build.** The installer was run with `--data` on the extracted retail tree and
a `--dest` outside the repositories (`<work folder>/undub-overlay`): it wrote the overlay there (326 files
with the stray shortcut, `docs/installer.md`; 3.8 GB) and nothing into the retail tree. `build-g/sakurawars5.ini`
(ignored by git) got the three lines `data=`, `data_version=us`, `overlay=`; the settings already in that file
were kept. `detect_data` now uses `data_version=` / `overlay=` only while the data root in use is the one
`data=` names, so `--data`, `SWV_DATA` and the copies the `tools/dev_runs` scripts start elsewhere behave as
before. Checked with a private copy of the binary: started in `build-g` it finds the ini and reports the other
version as installed; started from the port root (no ini next to the copy) it uses the build's default root
with one version. With a copy of that ini: Game version → Undub in the screen, restart: `game version: Undub`,
subtitles on, opening movie correlation 1.000 with the undub track (0.18 retail), voices match the undub
archive (median gain 0.704); back to US release in the screen, restart: movie 1.000 with the retail track
(`dev_switch.txt`).

`dist/`: the Linux archive was rebuilt after these changes; the Windows archive is from before them (stale).

### Addendum 2: HOME everywhere, Alt+Enter, Exit game

After a test by hand on a real desktop (Guide button, F11, fine stick movement and the version switch
work there). Decomp `main.dol` SHA-1 unchanged; build-g builds; `abi_check.py --platform`: 0.

**HOME is never refused.** A play-test showed the Wii's "HOME not available" icon when pressing HOME in the opening
movie and wanted that logic gone. `GnkHbm_Calc` now treats HOME as not pressed on the PC (one line,
`TARGET_PC`), so neither the menu path nor the icon path can start, and the earlier hook (`swv_pc_home_button`)
is gone; the port reads the HOME bit of the pad the game reads and opens its screen (`pc_options.cpp`,
`ui_frame`). The flags behind "allowed / forbidden" (`GnkHbmEnable` / `Disable` / `Block`, called from the save
screens among others) are still set by the game and no longer read by anything that acts.
Run `e_movie_hold`: Backspace (HOME) 23 s into the opening movie opens the screen; closed 180 frames later, the
movie's sound resumes 3.008 s later with correlation 1.000 before and after, no icon in the frames
(`e_movie_hold/m.png`).

**Saving while the screen is open.** NAND operations are synchronous in the port, so the screen can only hold
the game between two of them. New dev option `--save-test pause|exit[:N]` opens the screen two frames after the
game raises its "no reset now" flag for the N-th save. `sv_pause` (the intermission save after sequence 1021,
`SWV_AUTO_SAVE=1`): opened at frame 27797 with the flag up, closed 180 frames later, the save finished 9 frames
after that, the autoplay went on (`back from Save`, `Resume`). The save file loads: `DataBrokenCheck > OK`, Load
Game reaches the intermission menu (`sv_load.png`). The same with the very first save of a run (the file's
creation at boot): `sv_pause_boot`.

**Exit game** (request): a third button with a question (No selected). Yes writes the ini, closes the
screen and calls what the window's close button calls. The game's own shutdown check (`GnkCheckShutdown`) does
nothing while the "no reset now" flag is up, so an exit during a save waits for it. Runs, each ending with
`OSShutdownSystem(0)` and exit status 0: title screen (`e1`, with the question answered No first; `e1/m.png`),
opening movie (`e_movie`), ADV scene (`e_adv`), battle 2001 at the first player turn (`e_bat`), intermission
save (`sv_exit`: exit asked for at frame 27990 with the flag up, the save finished at 27999, then the
shutdown; the file loads, `sv_load.png`), and the boot-time save (`sv_exit_boot`, loads).

**Alt+Enter.** Reported as not working on the real desktop (X11, IceWM, US layout) while F11 works. Not
reproduced: on an Xvfb display with IceWM and real X key events (XTEST: `scripts/xkey.py`; a uinput keyboard
would have typed into the desktop session, so it was not used), the previous code already switched on Left
Alt+Enter. IceWM has no binding for it and no input method is running, so the cause on the reporting machine is
not known. Hardened anyway (`on_sdl_event` in `main.cpp`): Alt is taken from the key event's modifier bits
(Alt or AltGr), from the Alt keys' own press / release events by position, and from the keyboard state; Enter,
the second Return code and keypad Enter count; a second Alt+Enter within 0.6 s is ignored (a focus change
during the switch can deliver the held Enter again, which would switch straight back); a log line
`[boot] Alt+Enter: window / fullscreen` says that the chord was seen. Run `ak4` (real X events): Left Alt+Enter,
Right Alt+Enter, Left / Right Alt+keypad Enter and a 1.2 s hold each switch exactly once; with
`SWV_TRACE=input` (new line `the game is given hold=…`) the game gets Plus only for the plain Enter pressed at
the end, never for an Alt+Enter. If it still fails on the desktop, the log tells which part: no `Alt+Enter`
line means the key never arrived.

`dist/`: both archives are from before this addendum (stale).

## Session 14 — seam

Report, internal resolution 6x: "while it is more slight, there is still visible seams/blocking on large
background images", with three screenshots (an event CG of the first battle, and two frames of the pan over the
theatre front). Result: fixed for every picture drawn by `DivCg_Draw`, which is every 2D picture of the story
parts; 640x480 output is unchanged. Deviation 3 is rewritten; design in `docs/gfx_bridge.md`, "Textures: tile
stitching". Run dir `<scratchpad>/runs_seam` (own headless weston; `scripts/` has the helpers named below).
Nothing committed. Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`); `abi_check.py` (also `--platform`),
`indirect_call_scan.py`, `narrow_return_scan.py`, `bitfield_scan.py`, `gfx_test/sdk_abi_check.py`: no findings;
`localsize_scan.py` on the two changed files: 0.

### What the seams were

Measured in the reported 3840x2880 screenshots (mean absolute colour step between two neighbouring pixel rows or
columns, in 8-bit levels, against the same between the rows / columns around them):

| Screenshot | Lines | Step on the line | Elsewhere |
|---|---|---|---|
| event CG | rows 479 + 384 n, columns 383 + 384 n: every 64 logical pixels both ways | 2.2 to 11 | 0.4 to 1.8 |
| theatre pan (two frames) | rows every 384 (64 logical), columns 767 + 768 n (128 logical: this background has half the horizontal texel density) | 7 to 23 | 0.8 to 2.2 |

The lines run the whole length of the picture and vanish only where the art is flat. They are not lighter or
darker lines, not a repeated or missing texel and not a level difference between tiles: across a border the
profile is a flat run of half a texel, one full texel step, and another flat half texel (`59 59 59 59 59 59 | 52
52 52 52 52 52` where the picture has a slope of about one level per pixel everywhere else). That is a clamped
texture edge on both sides: each tile is filtered on its own and nothing blends across the cut.

### Cause

`DivCg_Draw` (decomp `text_800AC25C.c`) draws all story pictures: backgrounds, event CGs, standing characters,
faces. The art is 256x256 CI8 pages of 64x64 cells (some pages 128 wide, some pictures 64 texels across 128
pixels). Two ways of drawing, chosen per picture:

1. all strips are quads: `IzTex_Split4x4` rearranges each page into sixteen tile images, and every tile is bound
   as a texture of its own (`HyPrimList_Draw` node 8), clamped, linear filter, texture coordinates 0..1. This is
   the common case (every picture of sequences 1010, 1011 and the start of chapter 2). The session 8 fix did not
   touch it: there was no bleed to remove, but the clamp gives exactly the profile above;
2. a strip with an odd vertex count exists: strips are drawn out of the whole pages. This is the case session 8
   looked at (the first battle's event CGs); its texture-coordinate inset removed the bleed from the unrelated
   neighbouring cell and left the same clamped profile.

A third source, same look: faces. An event CG has holes where the faces are and each face (one picture per
expression, another for the mouth) is a separate `DivCg` object with the same palette object, drawn in the same
place; standing characters likewise. Their outlines were tile borders with nothing across them, a visible
rectangle round a face at 6x.

Checked and not involved: the scale used (`swv_gfx_content_scale()` is the render size / 640: 6 with
`render_scale=6` in a 640x480 window); vertex positions (neighbouring quads share exact coordinates, multiples
of 64 and of 480/7); palettes (one 32-bit palette per picture, as two IA8 tables); the final scale to the
window (the screenshots are readbacks of the internal picture and show the grid already). Other draw paths
(title, main menu, Options, battle interface, movies) use single textures: no grid there (detector below).
Dolphin was not needed.

### Fix

Above 640x480 every tile is drawn from a copy with a one-texel border holding the texels that lie next to it in
the picture; texture coordinates leave the border out, so the tile's own texels land where they did and the
filter finds the true neighbour. Parts:

- `platform/gfx/src/stitch.cpp` (new; `swv_gfx_stitch_*` in `swv/gfx.h`): builds the copies from a list of
  tiles (texel rectangle, palette group, rectangle in the picture, optional fan outline, opacity table,
  own / backdrop). Neighbours are found by position; a texel is taken only from a tile with the same palette,
  texel pitch and grid alignment, from another picture only where both texels are opaque; otherwise the tile's
  own edge repeats (the clamp). `swv_gfx_stitch_refresh` redoes only the border texels that come from other
  pictures.
- decomp `text_800AC25C.c` (`TARGET_PC`): `DivCg_Stitch_PC` keeps the copies per object and picture number
  (dropped in `DivCg_dtor`), passes the pictures with the same palette object drawn in the last four presented
  frames as backdrop, and refreshes when that set changes. `DivCg_DrawGrid` (way 1) and the strip loop (way 2:
  any strip whose corners sit where its texture coordinates say, i.e. rectangles and the fans with an extra
  corner on an edge that these pictures contain) emit the new list node instead of the tile / page binding.
  `DivCg_InsetCellUV_PC` stays for strips that fit neither.
- decomp `text_803926FC.c` (`TARGET_PC`): list node 0x58 (`HyPrimList_AddStitchTile_PC`), handled in
  `HyPrimList_Draw` like the tile node with the copy as the image; without an image it binds the page again.
- `SWV_TILE_STITCH=0` turns it off (`docs/controls.md`); `SWV_TRACE=gx` logs builds and refreshes.

Three things found on the way: the palette a unit is drawn with is the palette object's, not the unit's own
record (`HyTexUnit_InitTexObj`'s choice had to be repeated; the bound pointers at unit + 0x14 are not set yet at
the first draw); story scenes inside a battle draw their pictures only every second presented frame, so "drawn
last frame" had to become "in the last four frames"; and the odd strips of way 2 are fans round the *centre* of
a cell with one extra corner on an edge, not cut-off cells.

Cost at 6x over the first 8800 frames of a New Game (`SWV_TRACE=gx`): 83 builds, 0.8 ms on average (a 108-tile
background; 6 to 8 ms for the very first picture), and 413 refreshes of 0.28 ms, at most 0.6 ms (lip movement
changes the set of pictures every few frames).

### Detector

`scripts/seamdet.py IMAGE...` (in the run dir): for each boundary between two pixel rows (columns) the mean
absolute colour difference across it, divided by the median of the 51 boundaries around it; then, for tile
pitches of 16 to 137 logical pixels and every phase, the median of that ratio on the grid lines ("seam energy")
against the median on all other lines. A grid of clamped tiles at Nx gives about N or more; a picture without
one gives 1 to 2 for whatever grid scores best (often an edge of the message window, up to 3.5).
`--pair BEFORE AFTER` measures AFTER on the grid found in BEFORE.

Seam energy, rows / columns. "Before" is the build of HEAD `0d1dbfd`. Frames up to 12000 of a New Game run
(`scripts/adv.sh`) show the same picture in both builds and are measured on the same grid; the later ones
differ in timing between any two runs and are measured each on its own best grid.

| Scene | 6x before | 6x after | 3x before | 3x after | 2x before | 2x after |
|---|---|---|---|---|---|---|
| battle event CG of screenshot 1 (reported file: 5.37 / 4.74) | 5.37 / 5.41 | 0.96 / 0.95 | | | | |
| theatre pan, three frames (reported files: 6.12 / 12.17, 6.53 / 15.85) | 5.96 to 6.45 / 11.7 to 17.5 | 1.17 to 1.27 / 1.17 to 1.36 | 3.05 to 3.49 / 5.8 to 9.4 | 1.27 to 1.39 / 1.29 to 1.44 | 2.27 to 2.49 / 4.6 to 6.6 | 1.36 to 1.42 / 1.37 to 1.64 |
| event CG of sequence 1010 (two faces set in) | 5.70 / 5.08 | 0.94 / 1.01 | 2.93 / 3.02 | 0.96 / 1.11 | 1.98 / 2.22 | 1.01 / 1.29 |
| daytime background alone | 6.64 / 26.81 | 1.07 / 1.82 | 3.66 / 14.03 | 1.21 / 1.89 | 2.83 / 8.63 | 1.37 / 2.00 |
| room with a standing character | 5.67 / 6.42 | 0.97 / 1.18 | 2.58 / 3.24 | 0.92 / 1.08 | 2.17 (window edge) / 2.66 | 2.17 / 1.13 |
| title, main menu | 1.2 to 2.6 in both builds (no `DivCg` picture: no stitch activity in the trace, Options included) | | | | | |

The 1.8 to 2.0 left in the columns of the background alone is the picture (a wall edge on a border): the
profile across it is a straight ramp. Non-integer scale (`--window 1000x700 --set render_scale=0`, render size
933x700, 1.46x): the background alone 1.70 / 6.39 before, 1.07 / 2.06 after; the theatre pan 1.47 to 1.74 /
3.44 to 4.87 before, 1.31 to 1.45 / 1.36 to 1.59 after; at that scale the other scenes do not rise above the
message window's edges in either build. Fifty frames of chapter 2 story scenes at 6x
(`scripts/bat.sh`, unthrottled, so not the same frames in the two builds): before, median 6.7 / 7.1 and every
frame above 3; after, median 1.36 / 1.45, maximum 2.5 (the choice bars).

### 640x480 is unchanged

At 640x480 `swv_gfx_stitch_enabled()` is 0: no copies are made, no node 0x58 is queued, and both ways of drawing
run the code they ran before (way 2 still calls `DivCg_InsetCellUV_PC`, which does nothing at 1x for a picture
shown at its own size). Checks, on pictures drawn the first way:
`SWV_DUMP_PRIMS` of the same frame of the 1010 event CG in both builds: every primitive, texture and palette
line equal (1183 lines; the new build's run has four more, one 16x16 texture with its two palette tables: the
blinking wait mark of the message window). Screenshots of two runs side by side at 1x: see the table below; a
frame differs between the builds only where two runs of the *same* build differ as well (movie frames and pans
a frame apart, lip and eye positions, the title's sparkles: voices and movies keep real time, so runs drift
against each other).

| Frame of the New Game run | Old build against new, differing pixels (of 307200) | Old build against itself (second run) |
|---|---|---|
| 1560, 1600, 1640: title | 2431, 2145, 708 (sparkles) | 2228, 2114, 1535 |
| 3000: opening movie | 0 | 0 |
| 5400: event CG with two faces | 7044, all inside the two faces (lip movement) | 5132, same place |
| 6000: background alone | 0 | 0 |
| 8700: room, standing character | 2449, the eyes (blink) | 1104, same place |
| 12000: movie | 16889 (a frame apart) | 111013 |
| 16500, 21000: movie, chapter title | 0, 0 | 0, 286708 |
| 25200 to 25500: theatre pan | about 279000 (pan a frame apart) | about 283000 |
| 25650, 27900: characters with message window | 65053, 56660 | 106221, 124833 |

Battle and movies: one unthrottled 6x run of the final build through battle 2001 (`scripts/bat.sh`, 49 frames
6000 apart; contact sheet `keep/sheet_final_6x_battle_ch2.png` in the run dir, with the 6x story frames in
`keep/sheet_final_6x_adv.png`): 3D battle, interface, attack movies and the event CGs in between look as
before; seam energy median 1.69 / 1.43, and the four frames above 3 are interface rows and a nearly black frame.
`SWV_TILE_STITCH=0` at 6x gives the old build's picture exactly (background frame 6000: 0 differing pixels).

Fades: frames 5840 to 6015 of the same run (message window closing, the event CG cross-fading into the next
background) at 3x, every 5 frames, both builds: phase correlation between the builds and against the 1x frames
is (0, 0) throughout, so nothing moves or shrinks; the differences are the grid lines (0.2 to 0.4 % of the
pixels above 8 levels). Movie frames at 6x are identical in both builds (0 differing pixels in three frames).

### Run helpers (run dir `scripts/`)

`run.sh NAME BIN FRAMES EVERY[:FROM] ARGS...` (private binary copy, own ini, screenshots); `adv.sh NAME BIN
SCALE WINDOW` (New Game with the autoplay at 60 fps, fixed list of frames: title, movie, event CG, backgrounds,
theatre pan, standing characters); `bat.sh` / `hunt.sh` (battle 2001 with the win cheat, unthrottled; `hunt.sh`
runs `watch_keep.py`, which deletes every screenshot that does not look like a reference picture: unthrottled
runs do not repeat their frame numbers, and 6x screenshots are 7 MB each); `seamdet.py`.

### Open

- A strip of way 2 that is not an evenly mapped fan keeps the inset. Whether the game has such strips was not
  searched for; the first battle's event CGs have none.
- Pictures of different palettes never lend each other texels, and a soft (transparent) edge keeps the clamp:
  that is intended (a character's outline over a background), not a gap.
- With `render_scale=0` the pictures are filtered correctly but the frame is still resampled by the fades'
  feedback copy (deviation 2), as before.

## Session 15 — save

The save file's format, a tool that opens the gallery of "The Free & Easy Day in N.Y." in a save, and the
gallery's viewers, which had never run on PC. Run dir `<scratchpad>/runs_save` (own headless weston, own save
folders and ini; `run.sh`, `vrun.sh`, `gvrun.sh`, `ebg.sh`, `mvrun.sh` + `movies.py`, `work/mvcheck.py`; contact
sheets `sheet_*.png`). Nothing committed. Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`), build-g builds.

### The save format and the tool

`docs/save_format.md` has all of it: the scrambling of `savefile.dat` (key byte + three substitution tables of
the game), the layout (header, system data, 48 slots, suspend data), the two checksums, the value cipher of the
flag stores, and which system flags the game sets for an ending, an event picture, a bromide, a password
reward. `tools/save_unlock.py` edits those flags (`--show`, `--all`, `--routes`, `--cg`, `--movies`,
`--bromides`, `--extras`, `--dry-run`); it keeps a timestamped copy of the file first. Things worth knowing:

- PC and Wii files have the same layout but the game's own numbers are in host byte order; the tool reads both.
- The gallery is not a menu: with a cleared save sequence 1100 is a free-movement day in the theater, and the
  viewers hang off map events (`longest.msX`; `SetupExtra(type, param)` + `Extra()`). Uncleared, the day is only
  a room with the password screen and the bromide album.
- "Cleared" is one flag (`s[16]`) plus one bit per ending in `s[17]`; there are six endings, and three more
  bits for episode 8 events that add photo partners. Event pictures are "seen" bits set by the picture loader;
  movies are not registered at all (12 of 40 hang on the ending bits); the 30 password bromides and two album
  pages can only come from passwords.
- Not unlockable by flags: the photo album (Cameratron photos are stored scenes).

### How the viewers were driven

The uncleared day offers "Browse photos" (`SetupExtra(2)`) two A presses into the room. `gvrun.sh` runs that
under gdb with one breakpoint at `AdvExtra_CmdSetup` that rewrites the unit's two command arguments (+0x38 type,
+0x3C parameter), so the same entry opens any viewer: 0/1..7 the seven picture lists, 1 the photo album, 2
bromides, 3 the Juke Box, 4/0 movies, 4/1 Super Attacks. Input is frame-scheduled (`--input`). Two rules learnt:
with `--fast` the frame at which the room's choice appears moves by a few hundred frames between runs (loads
take wall time), so anything that must not get a stray A is run at 60 Hz, where it was stable (choice gone by
frame 2650, list ready by 2700); and movies run on the wall clock, so their runs are 60 Hz runs with waits
computed from the files' lengths (`ffprobe`). The real way in was run once with the autoplay
(`--autostart --autobattle`, `SWV_AUTO_TITLE=4 SWV_AUTO_CHOICE=1`): room → "Go to the theater" → map → places
502, 505, 604, 601 → "View the photos" → the first picture list.

### Fixed: every second event picture locked, plane and title exchanged (decomp, text_800E57D4.cpp)

The seven picture lists are 14-byte items of seven big-endian `s16`, kept in the source as `u32` words. On a
little-endian host the `s16` view of a word has its halves exchanged: item 0 read {plane, id, x, title, ...},
and every odd item started one `s16` early, at the previous item's last field (0), so its "seen" id was 0:
locked. With every picture bit set, 23 of 50 pictures of the first list cycled. PC: the words' halves change
places (`EW()` around each constant; the Wii build sees the plain constant).

### Fixed: movie list items read wrong (decomp, text_800E6A88.cpp)

Same class: 8-byte items {`s16` movie, `s16` second movie, `s8` flag, `s8` bit, `s8` disc, pad} as two words.
Unswapped, the two movies of an item were exchanged, the lock test read flag 0 / the wrong bit and no disc
number was right. PC: first word's halves exchanged, second word byte-reversed (`MA()`, `MB()`).

### Fixed: no movie of the gallery ever started (platform/cri/src/adxf.cpp)

`LdMovieViewer_CmdExecute` waits for `GnkMsIsVoiceReady()` before it plays. That mark is set by `GnkMsManager`'s
voice setup one frame after it asked for its AFS partition, **if the partition is then still loading**
(`IzAfsPartition_IsNotLoading(...) == 0`, gnk_ms_manager.cpp, update case 1): on the Wii a partition load is
never done within a frame. `ADXF_LoadPartitionNw` here is synchronous and `ADXF_GetPtStat` said "done" at once,
so the mark stayed 0 for the whole run; nothing else reads it. Now the status reads "reading" for the two polls
after a load. Found with gdb: viewer state 12, units 0x100F / 0x120 idle, `GnkMsIsVoiceReady()` 0.

### Fixed: passwords converted with scrambled digit tables (decomp, text_800ED830.c)

The password <-> bytes conversion uses the decimal digits of 16^k as byte strings; 17 of those tables are kept
as words. PC: byte-reversed words (`DW()`). Check: `LdPotInput_ApplyPassword` called from gdb with two codes
made by a re-implementation of the format (bromide 1; every field set) returns 1, a code with one symbol
changed returns 0. Before the fix a valid code could not pass (the digits it was converted with were out of order within each word); that was read from the code, not run on an old build. Not done: typing a code
on the pad and getting its reward from the script.

### Verification (on copies of a play-through save, `save_unlock.py --all`)

| What | Result |
|---|---|
| Bromides | 59 pictures cycle in the big viewer, 8 list pages with thumbnails and titles (`sheet_bromides.png`) |
| Event pictures | lists 1-7: every tile unlocked, every picture shows in the big viewer (50 / 30 / 25 / 23 / 23 / 24 / 22), list pages with titles, B back to the room (`sheet_ebg1..7.png`) |
| Movies, US and undub | all 40 entries (45 movie files) start in list order, each stays on screen for its length (two-part entries play both parts) and the list comes back after each; 60 Hz runs of 46 min, a screenshot every 5 s (`sheet_movies_*.png`, `work/mvcheck_*.txt`); undub: all 45 files come from the overlay |
| Super Attacks, US and undub | all 26 entries start in list order and stay on screen for their length, back to the list each time (`sheet_attacks_*.png`); undub: 27 movie files taken from the overlay |
| Juke Box | all 36 pieces start (`BGM001`..`BGM036` in the stream log), 6 pages (left / right) |
| Photo album | opens empty ("Now Printing", 1/1) and closes; not seen with photos in it |
| Cleared day, real path | title card, the visit, room, theater map, "View the photos" opens the first picture list |
| Leaving | "Go to sleep" → the day's save question → the game rewrites the file: flags and slot intact, back to the title |
| Main game | Load Game lists the play-through save's slot and loads it to the intermission menu; the main menu shows the six heroines |
| 3x internal resolution | one picture list looked at (`SWV_RENDER_SCALE=3`): no tile seams in the samples taken |

### Open

- The photo album with photos; a photo outing; the quiz; the costume event; a password typed on the pad.
- Second-play-through scenes that `s[16]` enables in the story (Ratchet as partner in episode 7): read from the
  scripts, not played.
- An observation, not followed up: in the play-through save the read marks of `s0101.msx` are all 0 (278 messages)
  and `s0102` / `s0103` have no record, while battle event scripts and `s0104` are marked. A Wii save at the same
  point has them. Either those scenes were played before the system data was first saved, or read marks of
  story scripts are lost somewhere on PC ("skip read text" would be what suffers). Answered in "Session 15 — read": not lost.
- Windows: the decomp fixes are constants and the cri fix is portable C++; not built there this session.

## Session 15 — read

Question from the save session: the play-through save (episode 2) has a record for `s0101.msx` with no message
marked and none for `s0102` / `s0103`, while a Wii save at a similar point has all three. Are read marks lost on
PC ("skip read text" skips only marked text)? **No.** Run dir `<scratchpad>/runs_read` (own weston, save folders,
ini; `run.sh`, `grun.sh` + `marks.gdb` (breakpoints on `ScrMesMark_*` / `AdvSuspend_*System`), `skip.gdb`,
`work/editmarks.py`). No decomp change; nothing committed.

### How the game keeps them

Read from the decomp (`text_80098F00.c` `ScrMesMark_*`, `text_800A2FC0.c` `ScrFlag_*MesMark` / `ScrFlag_Save`,
`text_80205688.cpp` `AdvMessage_CmdPrint`, `text_8008F6C4.c` `MrsIsSkip`, `text_8021213C.cpp`); written up in
`docs/save_format.md` ("Read marks"). In short: one list in a 0x5000-byte work area for the whole session; a
record (name, signature, message count, bitmap) is appended when a script file is first loaded; a message's
bit is set when its print finishes (bytes, bit `n & 7` of byte `n >> 3`, no word access, so nothing for the byte
order to break); every write of `savefile.dat` stores the list with the system data, and reading the system data
at start-up replaces it. Skip works only after a clear (`s[16]`), with the option "message skip" (default 4:
read text while the button is held).

### What was run (PC, `--autostart --autobattle --fast`, own save folders)

| Run | Result |
|---|---|
| New Game, sequence 1010 to the first intermission, Save | `s0101.msx` 133 of 278 marked: 0-20, 29-59, 72-104, 120-135, 185-199, 214-217, 238-247, 275-277 (the autoplay's branch). The Dolphin saves of earlier sessions (Wii game, other LIPS answers) have 132 with the same block structure |
| that save → restart → Load Game → 1011 → Save | `s0101` still 133, `s0102.msx` 339 of 1343; gdb counted 339 `ScrMesMark_Set` calls for it, one per message shown. The two system-data builds at start-up (`AdvSuspend_SaveSystem` before the load) do not touch the file (byte-identical after 600 frames) |
| New Game with `--sequence 2001`, battle by `--win-battle`, 1013, Save at the episode 2 intermission | `s0101.msx` record with 0 of 278, no `s0102` / `s0103`, then the battle event scripts and `s0104.msx` 24 of 24: **the play-through save, record for record** (gdb: `s0101` is loaded and its record added at the start of 1010, then the dev option switches to 2001 before any message) |
| cleared copy of the first save (`s[16] = 1`, option "message skip" = 1, bits 29-40 cleared), New Game again | marked messages are skipped (no voice, 12-30 frames each against 50-120 with skip off), messages 29-40 are shown and voiced exactly as with skip off (`skip1.txt` / `skip0.txt`) |
| the same save played to the next Save | 29-40 marked again, plus the messages of the branches taken this time (167 of 278): the game re-marks text whenever it is shown |

Expected state from the Wii: a Wii save made in Dolphin (episode 1, 1:19:00) has `s0101` 130,
`s0102` 301, `s0103` 479 marked and no battle records yet, the same shape as the PC runs. A Dolphin run of the
same autoplay route was not made (the Wii has no autoplay; the branches differ with the answers). The Dolphin saves
made by earlier sessions show a jump of their own (`s0102` with 0 marks, no `s0103`, then the battle).

### The play-through save

Its records say how it was made: `s0101` loaded but not one message finished, `s0102` / `s0103` never loaded,
an episode-2 slot at 0:20:45 play time. That is a game started with `--sequence 2001` (or New Game at 1010 left
by a dev jump before the first message), most likely from when battle 2001 was first played by hand (Session 7);
with an ordinary New Game
the first write of the file is at the intermission after `s0101`, with its messages marked. The marks of a
story played before that boot without a save never reached the file. They cannot be repaired: the game derives
nothing from flags or progress, it only sets a bit when a message is shown. Playing those scenes again marks
them (the next save keeps them); setting bits with a tool would mark text as read that was not.

`tools/save_unlock.py`: `--show` now lists the read-mark records, `--marks` the message numbers.
Dev aid fixed: with `SWV_AUTO_SAVE=1`, after Load Game the intermission's Save entry is disabled by the game and
the autoplay chose it again every 120 frames forever; now a Save that does not open the save screen is tried
four times ("Save not available") and the autoplay resumes. And the
"already saved at this menu" pointer is forgotten outside sequence 100: the next intermission's menu object can
sit at the same address, and the autoplay then resumed without saving (`src/main/dev_autobattle.cpp`).
Side note: `s0103.msx` has 1699 messages in the US data and 1698 in that Wii save (made from other data:
the undub overlay replaces `s0103`; not checked which) with the same signature, so a switch of game version keeps the record and its
bits, which then belong to shifted messages after the first difference. Not followed up.

## Session 15 — seam2

Follow-up of session 14, whose "not covered" list was (1) every screen that is not a `DivCg` picture beyond
title, main menu and Options, and (2) the pieces of `DivCg` pictures that the stitcher refuses. Both were gone
through at 6x and 3x over the whole game. Result: three more things fixed (the still scene behind battle events,
the joins between a character's face and body, sprite edges next to another sprite in their atlas), no strip of
any picture drawn falls back to the inset, and no other screen kind shows a seam. 640x480 output is unchanged.
Deviation 3 is extended; design in `docs/gfx_bridge.md` ("Textures: tile stitching", "Textures: sprite edges").
Run dir `<scratchpad>/runs_seam2` (own headless weston; `scripts/` has the helpers named below, `keep/` the
crops). Nothing committed. Decomp `main.dol` SHA-1 unchanged (`bcac2ab2…`); `abi_check.py` (also
`--platform`), `indirect_call_scan.py` (1002 sites), `narrow_return_scan.py`, `bitfield_scan.py`,
`gfx_test/sdk_abi_check.py` (138 bridge functions, 1131 sites): no findings; `localsize_scan.py` on the two
`DivCg` / `HyPrimList` files: 0.

### Method

Looking at screenshots does not scale to a whole game, and a detector that only sees pictures cannot tell a
seam from a drawn line (session 14's detector scores the message window's edges as high as a real grid once
all periods are tried, see below). So the survey works on what is drawn:

- `SWV_DUMP_VERTS=1` (new) adds every vertex of each immediate primitive to a frame dump, and who drew it.
  `tools/dev_runs/gxsurvey.py` replays the dump's GX state (matrices, projection, texture and palette loads),
  finds the textured upright rectangles, and for each edge of each rectangle that is magnified at the render
  scale works out from the texel data (`SWV_DUMP_TEX`; decoders for the GX formats) what the linear filter
  blends in there: nothing (clamped edge, or the rectangle beside it continues the texture, or the texels
  beyond the edge equal what the neighbour shows: a stitched tile), the texels of an atlas neighbour (`bleed`,
  with the mean step outwards and, for comparison, inwards), the far edge of a repeating texture (`wrap`), or a
  clamped edge against another texture's clamped edge (`abut`: a tile border). Tile periods are therefore not
  assumed: any two rectangles that meet are found, whatever their size.
- `scripts/surv.sh` runs one game sequence unthrottled with the autoplay and sends the game `SIGUSR1` every few
  seconds; each dump (two frames: GX calls, textures, 6x pictures) is analysed and deleted at once
  (`scripts/ana.py`: the survey records, a thumbnail, 100 % crops round the worst new edges, and the picture
  test below). `scripts/all.sh` does that for the 53 story and battle sequences (1010 to 1082, 2001 to 2014,
  battles with `--god --win-battle 2`), six or seven at a time; menus and the gallery have runs of their own
  (below). `scripts/agg.py` / `cmp.py` / `sheet.py` / `paths.py` group the records by class and texture, compare
  two surveys, make contact sheets of the crops and name the draw paths (`addr2line` on the return addresses).
- The picture test (kept as a second opinion for what the survey cannot see: 3D, rotated quads): session 14's
  ratio profile, searched for a regular grid of any whole period from 8 logical pixels up (plus n x 480/7) with
  at least four lines, and per 160-pixel block for the known pitches.
- Before / after on one scene: `SWV_SPRITE_CLAMP_TEST=10,2.5,alt` runs the sprite code in every second frame
  only, and a dump is two consecutive frames, so `ana.py` cuts the same place out of both (`ab/`).

Sample: 5615 dumped frames at 6x with the build of HEAD `ff29912` plus the dump code ("before",
990232 textured quads, of which 769316 upright rectangles), 4320 at 6x and
3085 at 3x with the final build, 422 at 3x before on sequences 2001, 1011, 1020, 1021; every
sequence of the coverage table was entered by at least one run (the runs chain on through the intermission
menu). Menus (89 frames at 6x): logos, strap screen, title, main menu, Load Game list, intermission menu,
Condition, Friendship chart, Options, the Free & Easy Day room, password pad. Gallery (293 frames at 6x, with
the `save` agent's unlocked save and its way in, a gdb breakpoint that rewrites the arguments of
`AdvExtra_CmdSetup`): the seven event-picture lists and the bromides, every second picture or so in the big
viewer, and the list pages.

### Draw paths

Named from the return addresses in the dumps. Nearly everything 2D ends in the `HyPrim` lists, so the last
column says who fills them.

| Draw path (GX side) | Filled by | What | Texture use |
|---|---|---|---|
| `HyPrimList_DrawTexVertsProj` ← `HyPrimList_Draw` ← `HyPrim_DrawCallback` | `DivCg_Draw` | story backgrounds, event CGs, standing characters and faces, gallery pictures, bromides; the still scene behind battle events | stitched copies (66x66, 34x34, 34x66 CI8; 66x66 / 34x34 RGBA8 since this session) |
| same | `GnuText` | all text | glyph cells of a 512x128 CI4 atlas, drawn at 0.75 |
| same, and `HySprite_DrawCallback` | `GnuSprite` / `GnuSpriteParts` (the `.bfX` interface files) | message window, portraits and their frames, name plates, LIPS windows and gauges, clock, place-name plates, Cameratron frame, battle HUD, turn menu, area diagram, menus | sub-rectangles of 256x256 (some 512x512, 128x128, 64x64) CI8 / CI4 atlases, clamped; sprite edge code since this session |
| `HyPrimList_DrawTexVertsProj` ← `HyEnv_PrimCallback` | movie player (`MlSfdDraw`), screen effects, `GnuWipe*` | movie frames, wipes, fades | one whole 640x448 RGBA8 texture per quad (a movie frame is a single texture); 512x512 CI8 wipe patterns |
| `HyPrimList_DrawTexVerts` ← `HyPrimList_Draw` (`HyPrim_DrawCallback`, `HyEnv_PrimCallback`), `HyPrimList_DrawSprite` | `Abk` effect models, particles, 3D markers | battle and map effects, damage numbers, cursors | whole 16x16 to 128x128 textures, mostly in perspective or rotated |
| `IzGlare_DrawTexQuad` | glare filter | bloom chain of the 3D scenes | whole 64x64 / 128x128 / 640x448 RGBA8 render targets |
| `IzScreenFx_DrawQuad` | stencil volumes | shadows | whole 640x448 I8 |
| `HyEnv_RenderToTexture` → the `HyPrim` paths | Cameratron viewfinder | the scene rendered into a 256x256 RGBA8 texture, shown with moving texture coordinates | stitched tiles inside, one clamped quad outside |
| `IzMesh_Draw` (display lists) | 3D models | battle, free-movement maps, 3D menus | repeating / clamped model textures in perspective: not a 640x480-only matter, outside this survey |
| `SysStrap_Phase3Pre` | strap screen | 640x480 CI8, one quad | whole texture |

### Findings and fixes

**1. The still scene behind battle events (fixed).** While a story event runs inside a battle (tutorial
panels, dialogue with portraits, every battle), the 3D scene is frozen: the frame buffer is copied to a
320x448 RGBA8 texture, which becomes a `DivCg` picture of 64x64 tiles (32x32 in the bottom rows) drawn at
128 x 68.6 pixels per tile. `DivCg_Stitch_PC` only took CI8 pages, so these tiles were drawn clamped: at 6x a
grid of flat 6-pixel bands 768 pixels apart horizontally (twelve render pixels per texel) over the whole
picture behind the message window. The survey found it as `abut` edges between 64x64 RGBA8 textures (mean step
across the border up to 21 levels against 2 to 4 inside); `SWV_TRACE=gx` had no fallback line because the whole
picture had no copy (that case is logged now: `stitch fallback (no copy ...) piece -1632` = format 6, 32 bits).
Fix: `stitch.cpp` copies RGBA8 tiles as well (`bpp` in the tile record; 4x4 blocks of A R / G B pairs; opacity
from the texel's alpha), `DivCg_StitchFormat_PC` lets them through, and because such a picture can get new
texels in the same pages, a hash of the pages is kept with the copies and they are made again when it changes.

**2. Face against body (fixed).** A standing character is two or more pictures side by side: the body's tiles
and, in the gap they leave, the face (one picture per expression and mouth shape). Session 14 let a picture
take border texels from another one only where both texels are opaque, which is right where they overlap (a
face over the hole of an event CG) and wrong where they do not: an outline that crosses from one picture's
tile into the other's (hair, a collar, the jaw line) kept the clamp on the opaque side and got a half-texel
notch. Before: 13510 tile edges whose border texels were not what the tile next to them shows, in 2201 of the 5615 frames (mean difference up to 12.6 levels; one measured join: step across the border 16.0 levels against 4.7 six pixels beside it). Fix (`neighbour_texel`): if the other picture has no tile under the edge
texel itself, the pictures are side by side there and its texel is taken whatever it is. After:
639 such edges in 45 of 4320 frames (the measured join: 3.3 against 4.9); what is left are frames in which the two pictures are not on one texel grid (a character
moving in or bobbing: the face is placed a fraction of a texel off the body's grid for those frames, so there
is no neighbour texel to take) and cross-fades between two gallery pictures.

**3. Sprite edges (fixed where it showed).** With the survey's `bleed` records sorted by size, the edges fall
into the three kinds listed in `docs/gfx_bridge.md`. Visible lines at 6x: the lit segments of the stick LIPS
window's gauge (a dark line along the top of every segment: step 177 levels to the row beyond, 54 to the next
row inside),
the portrait frame's medal (a line from the piece above it in a 64x64 atlas), single glyphs whose cell touches
the next glyph. Not visible, and correctly so: the portraits, which are packed
pieces of one drawing with a row of surroundings round each piece (step outwards 13, inwards 11: the same
picture going on), and every edge towards transparent texels. `sprite_clamp.cpp` keeps an edge inside its
sprite only in the first case; the test and its thresholds are in `docs/gfx_bridge.md`. A first version that
treated every atlas edge that way was wrong: it put clamp seams into the packed portraits, which is how the
surroundings rows were found.

**4. Nothing falls back.** `swv_gfx_stitch_fallback` logs each piece of a picture drawn without a copy while
stitching is on. Over all runs of both builds (every picture drawn in about 40000 stitch builds, sampled or
not, the gallery's 197 event pictures and 59 bromides included): no strip that "is not an upright, evenly
mapped cut of whole texels", no tile without a copy; the only lines were the RGBA8 pictures of finding 1 before
their fix. The inset path (`DivCg_InsetCellUV_PC`) is therefore not reached by anything seen; it stays as the
fallback. Not searched: the picture files themselves (they sit in the packed scene archives; the strips of a
picture that no run draws were not read).

### Table

"Step" is the survey's figure at 6x: the largest mean colour step (8-bit levels, colour times alpha) that the
filter gets wrong on an edge of that kind, before → after; for stitched tiles the mismatch between the border
texels and the neighbour. 3x in brackets where measured before.

| Screen | Draw path | Stitched / kept inside? | Step at 6x, before → after | Status |
|---|---|---|---|---|
| Story backgrounds, event CGs (story parts, battles, gallery lists 1-7, bromides), title cards, next-episode and eyecatch pictures | `DivCg_Draw`, CI8 | stitched (session 14) | tile borders inside a picture: none in either build (1.5 million tile edges checked against their neighbours before, 1.1 million after) | ok |
| Standing characters and the faces set into event CGs: joins between two pictures | `DivCg_Draw`, two pictures | stitched across pictures; side-by-side rule new | up to 12.6 on 13510 edges in 2201 of 5615 frames → 639 edges in 45 of 4320 frames (3x: 1278 edges in 195 of 422 frames → 166 in 11 of 3085); one join measured: 16.0 across the border against 4.7 beside it → 3.3 against 4.9 | fixed; rest open (pictures off each other's texel grid, overlap cases the survey cannot judge) |
| Still scene behind battle story events and tutorials | `DivCg_Draw`, RGBA8 capture | not stitched → stitched | 21.2 in every such frame (39 of 5615; 3x: 21.2 in 40 of 422) → none; picture test rows / columns 5.64 / 5.29 → 1.08 / 0.86 | fixed |
| Message window, name plates, portraits and their frame | `GnuSprite` | atlas; portraits packed with surroundings (left alone); medal piece kept inside | medal 91.3 → 9.1; portraits 5.3 → 5.3 (right as it is) | fixed / ok |
| LIPS: timed bar, choice lists, analog gauge, stick LIPS (dials and segment gauge), click screens | `GnuSprite` | atlas; lit gauge segment kept inside | segment top edge 73.7 (step 177 outwards, 54 inwards) → kept inside; frames in which a segment grows (crop at half a texel) keep 33.5 | fixed |
| Text: messages, choices, menus, plates | `GnuText`, 512x128 CI4 atlas at 0.75 | glyph cells; single edges kept inside | towards empty cells only (up to 21, a fade); the few cell edges with the next glyph's ink beyond them are kept inside | ok |
| Free-movement map: clock, place-name plates, area map, markers (2D); the map itself is 3D | `GnuSprite`; models | atlas | fades, and steps below 5 | ok |
| Cameratron: frame, buttons, viewfinder, photo frame | `GnuSprite`; viewfinder = scene rendered to a 256x256 texture, one quad | stitched tiles inside the viewfinder | frame: fades only; the viewfinder quad ends beyond the rendered picture at a fraction of a texel (40 to 81 against the unused rows, at every resolution) | ok |
| Logos, strap screen, title, main menu, Load Game list, intermission menu, Condition, Friendship chart, Options, password pad | `GnuSprite`, whole textures, 3D menu models | atlas | nothing above 2.6 except fades | ok |
| Battle interface: gauges, action wheel, unit panels, portraits, area diagram, turn menu, Situation / Stratagem windows, tutorial panels, cut-in portraits | `GnuSprite`, `Abk` | atlas | up to 27 on thin bars whose own rows differ as much (105 outwards against 137 inwards): no line visible; fades | ok |
| Damage numbers, cursors, hit and booster effects | `Abk`, sprites in perspective or rotated | whole small textures | not upright rectangles: outside the test; picture test: nothing | ok (not measured edge by edge) |
| Movies (opening, attack and event movies, credits) | `MlSfdDraw` through `HyPrim`: one 640x448 RGBA8 texture, one quad | single texture | no edge inside the picture; none found | ok |
| Fades, wipes, glare, shadows | `GnuWipe*`, `IzGlare`, `IzScreenFx` | whole render targets | none | ok |
| Gallery (Free & Easy Day): list pages, big viewer, bromide frame | `DivCg_Draw`, `GnuSprite` | stitched | no fallback; mismatches only in one cross-fade frame between two pictures (10.9, 18 edges) | ok |
| Text log, photo album with photos, minigame-like events not on the autoplay's route | `GnuText`, `GnuSprite` (same paths) | | not opened | not looked at |

### The picture test

Session 14's detector with every period allowed: over the 5615 before frames the best "grid"
has a median energy of 3.8 and is above 4 in 2462 frames, almost always four lines 108 logical pixels apart in
the rows (letterbox edges and the message window): it cannot be used without knowing where tiles could be.
Asking for six lines or more leaves 42 frames above 3: 28 flat frames (a fade to white or black, where the
measure degenerates), 3 drawn stripes (the flag of a title card, a fence), and 11 battle frames with seven
lines 64 pixels apart in the rows, energy 3.7 to 6.7: the still scene of finding 1, which the pictures do show.
After: the flat frames and the stripes, no battle frame. The free-movement maps and the battles themselves (3D)
show no grid in either build.

### 640x480 is unchanged; the switches

Both new pieces of code sit behind `swv_gfx_stitch_enabled()`, which is 0 at 640x480. Checked on New Game at
60 fps, old build against new at 1x: `SWV_DUMP_PRIMS` of frame 5400 (event CG with two faces) equal line by
line (1019 primitive, texture and palette lines; one heap address differs, a font page), the screenshot of
that frame equal (0 of 307200 pixels); frames 1600, 3000, 6000, 8700 differ between the builds exactly as two
runs of the new build differ from each other (2223 / 2051, 219299 / 193293, 274347 / 277678, 16655 / 16655
pixels: title sparkles, movie and pan a frame apart, a blink). With `SWV_TILE_STITCH=0` at 6x the new build draws what the old build draws with the same switch (frame 6000, background alone: 0 of 11059200 pixels differ); `SWV_SPRITE_CLAMP=0` turns the sprite part off alone (no constant-coordinate pieces in the dumps).

### Run helpers (run dir `scripts/`)

`surv.sh NAME BIN SCALE WALLSEC DUMPDT ARGS...` (survey of one run; `surv2.sh` the same at 60 fps for
frame-scheduled input, `survg.sh` under gdb for the gallery), `all.sh SURVEY SCALE WALLSEC DUMPDT JOBS SEQ...`,
`ana.py`, `gxsurvey.py` (also `tools/dev_runs/`), `cls.py` (the classes), `agg.py`, `cmp.py BEFORE AFTER`,
`sheet.py`, `paths.py SURVEY BINARY`, `gal.sh`, `one.sh` (New Game at 60 fps, fixed frames), `seamdet.py`.

### Open

- A face a fraction of a texel off the body's grid (above): inherent in two pictures filtered separately; the
  Wii shows the same join whenever the offset is not whole.
- Sprite edges that blend with a foreign texel across a small step stay as they are (the test wants a step of
  more than 10 levels and 2.5 times the step inwards plus 10). The largest left in the survey: thin bars of the
  battle unit panel (step 105 outwards against 137 inwards, no visible line).
- Animated crops (a gauge segment growing, a window opening) end at a fraction of a texel and are not touched;
  they blend at 640x480 too.
- Not opened by any run: the text log, the photo album with photos in it, whatever the autoplay's choices do
  not lead to. They use the paths of the table (`GnuText`, `GnuSprite`, `DivCg`).
- (Not a defect: the darker margin round the Cameratron viewfinder's picture is its focus rectangle; 640x480
  shows it too.)
- 3D-mapped textures (maps, models) were not surveyed: their filtering does not change character at 640x480.
- The picture files were not scanned offline for strips the stitcher would refuse (finding 4).

## Session 16 — seam3

Request: look at the text log, the 3D maps and the model textures for stitching (the three areas session
15 left unopened). Result: no seam or filtering defect in any of them; one guard added so that the sprite-edge
code can never touch a 3D draw (it never had, measured). 640x480 output is unchanged. Run dir
`<scratchpad>/runs_seam3` (own headless weston; `scripts/` has the helpers named below, `keep/` the crops).
Nothing committed. The decomp was not changed.

### Text log (message backlog)

Opened with **Minus** (`MrsPad_IsTrigger(0x82000)`, remote Minus → 0x80000 in `IzPadServer_MapButtons`) while
a message waits for input with the window fully shown (`AdvMessage`, text_80205688.cpp, state 10: the message
window fades out and the log unit 0x1003, `AdvLogWin`, gets command 0x10031000 "display"); Minus or A closes
it, D-pad Up / Down and the stick (W / S) scroll it smoothly (by fractions of a line). Driven at 60 fps from a
New Game (`--autostart --autobattle --autobattle-quiet 5400:1500 --input 5800:minus --input 5880:up:30 --input
5940:down:30 --key 6000:W:30 --key 6060:S:30`: the log opens at frame ~5810 with five entries of sequence 1010,
the same frames at every scale). Surveyed with `SWV_DUMP_VERTS` + `gxsurvey.py`: frames 5870/5871 (open, still)
at 6x and 3x, 5892/5893 (scrolling) at 6x and at `render_scale=0` in a 1000x700 window (1.46x).

What is drawn: a background of 22 whole 128x128 CI8 tiles (the clock pattern), the frame and its ornaments and
scroll bar (128x128 / 256x256 CI8 atlases), name plates and the selection bar (pieces of one 256x256 atlas), the
text (the 512x128 CI4 glyph atlas at 0.75). No scissor: the lines leaving at the top fade out by vertex alpha.
Survey: every edge with a step above 5 levels faces transparent texels (fades: glyph cells up to 21, frame
pieces up to 39) or is the background tiles meeting each other (`abut` with step 0.00: the pattern continues
across, so the clamp is invisible). The only edges between two opaque pieces are two sides of the selection
bar (5.3 levels, the same as the step inside). 3x and 1.46x: none. Contrast-boosted 6x picture: no line on the
tile grid. Crops: `keep/lg6_*.png`, `keep/lg_namebar_1x_3x_6x.png`. Nothing to fix.

### 3D: what the game asks for

Every texture of the 3D scenes is set up by `HyTev_SetupTexture` (decomp `text_803926FC.c`): no mipmaps,
`GXInitTexObjLOD(linear, linear, 0, 0, 0, bias clamp, edge LOD, GX_ANISO_1)`, wrap repeat or clamp per axis
from the material (`HySetTexWrap`). The few other `GXInitTexObj*` callers are 2D or render targets (glare,
screen effects, TPL error screens, the debug font). So mip levels, LOD bias, edge LOD and anisotropy cannot
differ from the Wii: there are none to use. Checked at run time: `scripts/surv.sh` (as session 15's, plus a
`[gx] GXCallDisplayList` line in dumps, new) and `scripts/ana3d.py` (texture objects sampled by each draw in a
perspective projection) over 215 dumped frames at 6x of sequences 1020, 1030 (with battle 2003), 1082 and
battle 2008 (`--god --win-battle 2`), 146 of them with 3D, 29190 3D draws: three sampler states only, all
without mipmaps, linear min / mag, LOD 0..0, bias 0, anisotropy 1 (repeat / repeat, clamp / clamp, and the
glare chain's render targets). aurora maps that to linear filtering, no mipmap filter, LOD clamp 0, anisotropy
1 (`TextureBind::get_descriptor`). Above 640x480 such a texture is magnified more and minified less, the
same as in Dolphin at the same internal resolution.

### 3D against Dolphin at 6x

Dolphin 2609b, private user dir, GDB stub, `InternalResolution = 6`, on a weston with **`--shell=kiosk`
--width=3840 --height=2880**: the kiosk shell makes the render window fullscreen at 0,0, so a grab of the
window (`dscripts/xgrab.py`, XGetImage through ctypes; ImageMagick's `import` fails on windows of that size)
is the internal picture 1:1. (With the desktop shell the window was placed partly off screen.) The save on the
image was continued with A presses and the jump through the stub (`dscripts/g.sh "seq N"`, session 8's
recipe); `dscripts/tomap.sh` presses A until the free-movement map's clock is on screen.

| Scene | PC 6x against Dolphin 6x (mean abs difference, 8-bit levels; horizontal gradient energy PC / Dolphin) | Crops (1x enlarged, PC 6x, Dolphin 6x) |
|---|---|---|
| 1023 "Shinjiro's Place" map, start of the first walk (same camera, shift 0,0) | brick wall 0.92 (1.092 / 1.091), road 1.10, fence 0.88 (2.101 / 2.103), sky 0.69; bush (alpha-tested foliage) 1.49 (4.36 / 4.07, leaves move); café with people and flags 5.7 (animation) | `keep/map1023_{wall,fence,cafe,tree}_1x_pc6_dol6.png` |
| battle 2001, the four STARs on the deck (same frame) | purple STAR 0.83 (3.87 / 3.89), red STAR 1.03 (3.98 / 3.98), sky 0.09 | `keep/b2001_star_{purple,red}_1x_pc6_dol6.png` |

No seam between meshes or UV islands, no wrap / clamp difference, the same edges on alpha-tested foliage and
the fence, no z-fighting in either, and the same sharpness. What the 6x picture shows that 640x480 hides
(magnified texels on close surfaces, hard alpha-test edges on leaves) is the art, the same on Dolphin.

### The 2D code never touches 3D

`SWV_TRACE=gx` counts (new, dev only): quads the sprite-edge code changed while a perspective projection was
set, and primitives that sample a stitched copy in a perspective projection, from a display list or with
indexed vertices (`clamp_audit_prim`, logged as `stitched copy in a 3D draw`). Over all runs of this session
at 6x (5160 + 42 periods of 120 frames: the surveys above, battle 2001 at 60 fps): 0 and 0. The sprite-edge
code did accept a perspective quad that faces the camera squarely (equal w at its corners), which no draw of
the game produced; it now requires an orthographic projection (`sprite_clamp.cpp`; the trace line counts such
quads as "in a perspective projection"), as `docs/gfx_bridge.md` already said.

### 640x480 is unchanged; the switches

Build before (HEAD `2e201ca`) against after, same inputs at 60 fps: 1x text-log run, frames 5300, 5870, 5950:
0 of 307200 pixels differ (two runs of the old build: 0 as well); 1x and 6x battle 2001, frames 6500 and 9000:
0 differing pixels (frame 4500, an animation, differs as two runs of one build do). 6x text log frame 5870:
0 of 11059200 pixels differ, also with `SWV_SPRITE_CLAMP=0` in both; the switch still changes 74022 pixels.

### Run helpers (run dir `scripts/`, `dscripts/`)

`run.sh NAME BIN SCALE FRAMES ARGS...` (60 fps New Game with the autoplay, own save and ini), `surv.sh` +
`ana3d.py` + `agg3d.py` (3D sampler survey), `cand.py` (gxsurvey records that could be a visible line: opaque on
both sides), `cmp3.py` (1x / PC 6x / Dolphin 6x crops), `pxcmp.py`; Dolphin: `dstart.sh` (kiosk weston),
`gdbd.py` / `g.sh` (stub), `tomap.sh`, `xgrab.py`, `dshot.sh`.

### Open

- The theatre grounds of episode 3 and the epilogue map were seen in the sampled dumps only (the sampler states
  above), not compared with Dolphin; they are drawn by the same code with the same states.
- Shimmer of thin geometry (fence bars, cables) while the camera moves: no anti-aliasing on either side; not
  measured frame by frame.


## Session 17 — sub

Three reports about the movie subtitles of the undub version (subtitles: "Session 10 — undub"). Two of
them had one cause in the port's Sofdec player, fixed in `platform/cri/src/mwply.cpp`; the third is the look of
the Wii's own text at 6x. Run dir `<scratchpad>/runs_sub` (own headless weston, own ini / save folders, a copy of
the play-through save with `s[16]` cleared for the gallery; `keep/` has the crops and sheets named below). The decomp
was not changed. Nothing committed.

### Flicker after a line (and no subtitles in the gallery): `mwPlyGetCurFrm` cleared the frame object

`GnuMovie_Phase2Pre` runs every game frame and reads the movie position from the frame object that
`MlSfdControl_FetchFrame` fills with `mwPlyGetCurFrm` (control +0x80): `frmno` for a movie of one file, and for
a movie of two files (seamless list) `x38` = which file and `x3C` = the picture number in that file. It looks
up the subtitle entry for that position; a higher entry index than last frame's prints the line again
(`GnuTextGtpaInitParam` + `GnuTextGtpaPrint`, which also restart the text buffer's fade), otherwise the line is
cleared once its end frame has passed.

- The library (`mwPlyGetCurFrm` / `fn_8024BF14`, decomp `CRI/text_8024BC74.c`) clears only `bufadr` when no
  picture is due and leaves every other field as the last picture set it; it clears the whole object only for
  an invalid handle. The port's `mwPlyGetCurFrm` cleared all of it. The movies are 29.97 fps and the game runs
  at 60, so every second game frame read position 0, which has no entry (index -1), and the next frame's real
  position counted as a new line: the line was printed again every second frame. While a line is due nothing
  shows (the reprint restarts its fade, which these lines do not use); once its end frame has passed, the frames
  at the real position cleared it and the frames after a position-0 frame printed it again, so between the end
  of a line and the start of the next it blinked (one frame on, three off). That is the "flicker after a line
  has been on screen a while".
- `x38` / `x3C` were never filled (always 0). In the story every movie is played alone, so only `frmno` is used.
  The gallery plays two-part entries as one seamless list (`GnkMsManager_AddMovie`: 1000+1001, 1002+1003,
  1007+1008, 1009+1024, 1010+1011, all on the first page of the list), and then the subtitles are looked up at
  file 0, frame 0 for the whole movie: none. The other entries on the first page (1004, 1005, 1006) did show
  theirs; the opening (0) has none in the table (its text is in the picture).

Fix: when no picture is due only `bufadr` is cleared; each decoded picture carries the index of its file in the
list (counting on through a loop, as the library's `x38` does) and its number within that file, handed out as
`x38` and `x3C` (`docs/cri.md`). Nothing else in the game reads these fields differently: the library's own
behaviour.

### Verification

- Story, New Game, mv1000 (the first movie after New Game; lines from frame ~2900 at 60 fps), every frame from
  2650 to 5500 at 1x, subtitle band cropped as the frames come (`scripts/shrink.py`) and a line detector on it
  (`scripts/subsig3.py`: light grey glyph fill next to its dark outline). Before: after each line's end frame
  the line comes and goes in runs of 1-4 frames (28 runs shorter than 10 frames between 2850 and 3400). After:
  the movie's lines are on for 248, 188, 116 and 451 frames with 30, 374 and 140 frames without text between
  them, and no run shorter than 10 frames.
- Dolphin 2609b, undub ISO, New Game, the same movie with frame dumping at 1x (cropped the same way): the
  same pattern, the gap after the first line included (Dolphin's dump has about 30 pictures a second here: 128,
  100, 60, 264 frames on, 15, 190, 70 off). So the Wii also takes the line away at its end frame; nothing else
  is to be matched.
- 6x: a screenshot of every frame at 3840x2880 exhausts the 32-bit program's address space for readback
  buffers (Dawn: `vkMapMemory failed`; dev screenshots only), so 6x was checked under gdb with a breakpoint on
  `GnuMovie_Phase3Pre` that logs the "line showing" flag of every frame (`g_p3.gdb`), and screenshots every 30
  frames: the build before toggles it in runs of 1-12 frames after each line, the fixed build has four clean
  runs; the sheet `keep/sheet_p3fix6.png` shows the lines.
- The gallery (copy of the play-through save, the movie list opened as in session 15), every entry played to its end
  at 60 Hz under gdb (`g_sub.gdb`: the movies added, every printed line, and at the end of each movie the number
  of `Text` entries of each track it found, `GnuMovie_FindFrameIndex(..., 0x7FFFFFFF, "Text")`);
  `scripts/vcheck.py` compares. The story's mv1000 prints its 5 lines (entries 0-4), the gallery's 1000+1001 the
  same 5 and then the 14 of mv1001. Fixed build: all 40 entries (45 files) print exactly as many lines as their
  tracks have entries, each once (`r_vfix.log`; 1007, 1117 and the opening have no track). Build before: the
  five two-part entries print none, every single-file entry prints its lines hundreds of times (113 to 2171
  prints: the reprint every second frame). Band crops every 30 frames show the lines of both parts
  (`keep/viewer_1000_1001_bands_fixed.png`).

### The Wii and the gallery

The undub's dol patch only adds the draw (the same body as on PC); the lookup is the game's own and the Wii's
library fills `x38` / `x3C`, so the Wii undub shows the two-part entries' subtitles in the gallery. Not run in
Dolphin (it would need the gallery opened on the Wii side); argued from the library code above.

### Open

- The sharper-text options above, if one is wanted (decided in session 18).
- 6x was not captured at every frame (see above); the flag log covers it.

### The "fuzzy outline" at 6x: the Wii's text, the same in Dolphin

How the line is drawn (`GnuTextBuf_DrawText`, decomp `text_800B8F94.c`): each character is a quad out of the
game font (512x128 CI4 atlas, a cell of 20x24 texels drawn as a 15x18 rectangle at 640x480, so 0.75 texels per
pixel at 1x and 4.5 pixels per texel at 6x), linear filter. The outline is not in the font: the outline style of
the subtitle entries (table `lbl_803B9588`, style 2) draws the glyph eight more times, offset by 2 pixels
(640x480 units, `glyph->f14`) in the eight directions, in RGB 0x181818 at alpha 0xB3, and the white glyph on
top; no EFB copy. Where several of the translucent copies overlap the outline is darker, so it is banded, and
at 6x each copy has the soft edge of a 4.5x bilinear magnification. Measured (frame 3000 of the story movie,
same line): PC 6x and Dolphin 6x put the text on the same pixels (best shift 0,0), the same edge sharpness
(horizontal gradient energy 4.55 / 4.64 over the line), and the difference image shows only the movie picture
behind the translucent outline (Dolphin's movie frame was a different one) (`keep/glyph_M_1x_pc6x_dolphin6x.png`,
`keep/word_pc6x_dolphin6x_absdiff3x.png`). The offsets scale with the resolution (they are in the projection's
units), texel centres line up (the quads sit on .5 positions like the rest of the 2D), so there is no port
defect here.

One port difference exists, from deviation 3 (sprite edges): where a glyph reaches the bottom of its cell (the
descender of "p"), the sprite-edge code keeps the neighbouring cell's texels out, so the outline ends there
with a straight edge; Dolphin, like the PC with `SWV_SPRITE_CLAMP=0`, fades it out with a faint trace of the
cell below (`keep/descender_pc6x_clampon_clampoff_dolphin6x.png`, 802 pixels of the frame differ). That makes
the PC slightly crisper, not softer; left as it is.

Not changed (it would change the look): ways to a sharper outline at high resolution would be a deliberate
deviation with a switch, 1x unchanged: (a) sharpen the alpha of glyph textures above 1x (a steeper ramp around
alpha 0.5 after the bilinear lookup, for the font atlas only), which gives hard glyph edges and a cleaner,
still banded outline; (b) draw the outline copies at a fraction of the offset per render pixel step to fill the
band evenly (changes the outline's shape); (c) a high-resolution font from outside the disc, which the port
does not have. Open: a choice between them (made in session 18).

## Session 18 — font

Decision after session 17: at high internal resolution the text, and most of all the subtitle outline,
looks fuzzy; of the three ways offered, (a) "sharpen the font texture's edges above 1x". Done as deviation 11,
default on, setting "Text edges: Sharp / Original" (`text_edges=`, `SWV_TEXT_EDGES`). Design:
`docs/gfx_bridge.md`, "Textures: text edges". Run dir `<scratchpad>/runs_font` (own headless weston, own ini copied
from the play-tester's, and own save folders; `keep/` has the crops named below, `scripts/` the helpers). Decomp `main.dol`
SHA-1 unchanged (`bcac2ab2…`); `abi_check.py`: 0. Nothing committed.

### What the game's text is

One font (`HyFont`), two CI4 textures (the 512x128 ASCII atlas, the glyph cache), white with an alpha ramp; the
glyphs use 4 of the 16 levels (0, 1/3, 0.6, 1: 2-bit art). Drawn by `GnuText` only, one triangle strip per glyph
quad, two samples of the texture per pixel (two IA8 TLUTs; the coverage is the alpha of the map-1 sample). Outline
styles (`lbl_803B9588`): none; one shadow copy (+1,+1 or 0,+1: messages and choices have a light one); four or
eight copies at 2 pixels (subtitles: eight, RGB 0x181818 at alpha 0xB3, then the glyph in 0xD8D8D8). Not text:
title and main menu, Options, name plates of the message window, the battle interface (pictures; unchanged).

### Candidates, compared on crops

First offline (`scripts/sim.py`, `sim2.py`, `sim3.py`: the real atlas from a texture dump, drawn at 4.5 pixels per
texel with the eight outline copies), then in the game at 6x on the first subtitle line of mv1000 (frame 3000 of a
New Game at 60 fps), Original against each:

| Candidate | Glyph | Outline |
|---|---|---|
| point sampling (dev mode `SWV_TEXT_EDGES=point`) | blocky, texel squares and the 2-bit levels visible | blocky |
| one-time 4x upscale (bicubic, edge squeezed), modelled offline | same shapes as the shader edge, edge still ~1 pixel soft; needs replacement textures that follow the glyph cache | same stripes as below |
| shader edge on the alpha, bilinear (chosen) | crisp, the font's shapes, weight kept (edge at alpha 0.5) | **striped**: strokes ~1.5 texels wide, copies 2.67 texels apart, so the background shows between the hard-edged copies |
| shader edge, bicubic (Catmull-Rom, 16 taps) | curves very slightly rounder, otherwise the same | same |

So the edge alone did not give the evenly dark outline that was expected: the copies separate. Two ways to join
them were tried: a lower threshold for the copies (0.25: helps, stripes remain where the gap is wider than the ramp),
and widening each copy by a distance (maximum of eight samples at radius d texels, then the 0.5 edge): d = 0 stripes,
0.5 joined, 0.6 and 0.75 joined and visibly heavier. Mean brightness of the subtitle band (6x, same movie frame;
lower = more dark ink): Original 186.0, Dolphin 6x 185.9, edge only 188.0, d 0.5 174.8, 0.6 173.1, 0.75 170.8.
Taken: d = 0.5 for outline copies (styles with two or more copies), plain edge for glyphs and single shadow copies.
Copies have to be told apart explicitly: the text draw (decomp `TARGET_PC`) marks them with list node 0x59 between
runs of quads; a classification by colour inside the bridge was written first and dropped, because each quad is its
own primitive and the first copy of a glyph cannot be told from a glyph without looking ahead.

### Verification

- Crops, each with 1x, 3x Original / Sharp, a 1000x750 window (`render_scale=0`, 1.5625x) Original / Sharp, 6x
  Original / Sharp and Dolphin 6x: subtitle word (`keep/sub_word_1x_3x_wnd_6x_dolphin.png`, whole line
  `keep/sub_line_6x_orig_sharp_dolphin.png`), message window line (`keep/adv_line_1x_3x_wnd_6x_dolphin.png`),
  choice list of sequence 1011 (`keep/choice_1x_3x_wnd_6x.png`, no Dolphin capture), text log with a name
  (`keep/log_1x_3x_wnd_6x_dolphin.png`). Dolphin 2609b, undub image, `InternalResolution = 6`, kiosk weston
  (session 16's method), New Game with A pressed through, then Minus: the message line lies on the same pixels as
  the PC's Original at 6x (best shift 0,0, mean difference 0.4 levels over the line).
- 1x: the setting changes nothing. Frames 3000 (subtitle) and 5870 (text log) of the build before and the new one,
  Sharp and Original: 0 of 307200 pixels differ; 5650 / 5790 differ only in the faces (blinks, the same between two
  runs of one build). A 1x dump of frame 3000 has no text-edge command; the list nodes are not made at 1x.
- Nothing but text changes. In battle 2001 at 6x (frames 6500, 9000; 3D units, glows, the message window), Original
  against Sharp: 6500 differs only in the message's first word, 9000 only in the message text and the rotating
  star icon, which also differs between two Original runs (1.85 million pixels elsewhere in another pair of runs:
  timing). Text log at 6x: differing pixels only inside the text lines and names; the "A" icons, frame, tiles and
  name bars are equal. From the GX dumps (`scripts/edgecheck.py`: replays the text-edge state and the TEV orders):
  the only texture ever drawn with the treatment is the 512x128 CI4 font texture (subtitle frame 477 primitives,
  battle and ADV frames: all text). The 3D free-movement map was not reached in these runs (same code path: a draw
  is treated only if a map it samples holds a registered font texture).
- Cost: 2000 frames unthrottled at 6x with the text log open (the most text on screen): 4.17 / 4.34 ms per frame
  Original, 4.29 / 4.16 ms Sharp (two runs each, alternating): within the noise. The shader work is on text pixels only.
- PC settings screen: the row shows between Glow edges and VSync with its help text
  (`keep/pc_settings_text_edges_row.png`); changing it writes `text_edges=original` to the ini.

### Open

- The outline is a little darker than on the Wii on average (the stripes between the copies are filled); the
  outer rim, where one copy alone covers, keeps the Wii's 70 % and reads as a lighter edge. If the
  outline is found too heavy, the widening (0.5 texel, `aurora-0005`) is the knob.
- The 2-bit glyph art shows as slight facets on curves at 6x (bilinear edge); the bicubic variant was not worth its
  16 taps on the crops.
- `tools/gfx_test` links prebuilt aurora archives (`build-aurora32`) that do not have the new aurora function; it
  needs those rebuilt with the patch before it links again (not tried).

## Session 18 — gui

Request: a GUI installer like the Sakura Wars 1 port's, with the undub installable together with the
port or separately later (as the English there). Design, protocol, page flow, user guide and results:
[installer.md](installer.md), section 7. In short:

- `installer/gui/` (`swv_install_gui.py`, `swv_engine.py`): a tkinter wizard (Checks, Task, Game disc, Undub,
  Wii common key, Destination, Summary, Install, Done) that runs `swv-install --porcelain` and shows its JSON
  lines; tasks new / add the other version / remove it / repair or update / uninstall. `--selftest SCRIPT`
  drives it for tests.
- `swv-install` (installer version 2): `--porcelain`, `--cancel-file`, `--common-key-stdin` (the key typed into
  the window goes through a pipe only), `--check-disc --header-only`, `--check-key`, `--check-tools`, `--status`,
  `--remove-version`, `--start-version`, `--ps2-disc` / `--jpn-disc`; `DEST/.swv-install/installed.txt` so that
  adding or removing a version does not rebuild the game; error codes. Windows `plat_spawn` passes its own
  standard handles to children (the undub builder writes to the same pipe).
- `installer/undub/swv_undub.py`: the undub from PS2 disc 2 (+ the Japanese release) with the undub patcher's
  `recipe.json`, `lib/` and patches (vendored at packaging time from a pinned commit, `b91202bb` now), the
  installed US files as the Wii-side inputs, no `wit`, no ISO, no `main.dol` patch; worker processes; resumable.
  Its overlay equals the one the engine makes from the undub image, file for file, in all four variants tried
  (with and without the Japanese release; Linux and Wine).
- Packaging: `package.py` stages the GUI, python-build-standalone 20261110 (CPython 3.12.16 with Tcl/Tk) and the
  undub builder; Linux `install-gui` (the system's Python with tkinter if there is one, else the bundled one),
  Windows `SakuraWarsV-setup.exe` (`installer/win/gui_launcher.c`). All content checks pass on the new files.
  `--reuse-payload` packages a new GUI around an earlier staged payload (used now: the platform sources were
  being changed by the font session).

Tests: Linux from the packaged artifact (new US install with cancel and resume, undub added from the image,
new install with the undub from the discs, remove, repair, uninstall with the `.desktop` entry, the failure
tour, clang missing), Windows package under Wine (failure tour, new install with a working start-menu `.lnk`,
the undub from the discs added); `--game-version undub` on the installation made from the discs draws mv1000's
subtitles. Not run: real Windows, other distributions. Run dir: `<scratchpad>/runs_gui` (own weston displays
`:1` (pixman, GUI) and `:2` (GL, game), private Wine prefix, `t_scenario.py`, `run_gui.sh`, `run_wine.sh`,
`ovl_compare.py`); downloads in `<scratch>/gui-dl`.

### The Linux installer as an AppImage; SmartScreen note (decisions)

- `package.py linux` now makes `dist/SakuraWarsV-installer-x86_64.AppImage` (30.0 MB) the SW1 way: pinned
  appimagetool 1.9.1 and type2 runtime 20251108 (given to `package.py`, SHA-256 checked), AppDir with `AppRun`,
  a `.desktop` file and an icon drawn by `package.py`, the staged tree under `opt/swv-installer`. No arguments:
  the window (system Python with tkinter, else the bundled one, as decided); arguments: `swv-install`. A key
  file next to the AppImage is found (`SWV_KEY_DIR`); `--status DIR` is accepted. The `.tar.xz` is made only
  with `--tarball`. All checks run on the AppDir and on the unpacked file. `dist/SHA256SUMS` is written.
- Tested from the AppImage alone in an empty folder (own weston `:3`/`:4`): GUI new US install with a
  `.desktop` entry (with FUSE); the undub from the discs added through the GUI with FUSE taken away (`PATH`
  without `fusermount`: the runtime refuses and names `--appimage-extract-and-run`, which then works;
  it leaves its unpacked copy in `/tmp`, deleted by hand); remove and add again (both variants) and a new US
  install on the command line, relative paths, a wrong `common-key.txt` next to the AppImage found and refused;
  GUI uninstall (folder and entry removed); the game started after the AppImage had exited, no `.mount_` path
  in the installation. Payload still the session-12 one (`--reuse-payload`).
- README, the Windows installer's README and installer.md: SmartScreen ("More info" > "Run anyway"; unblocking
  the zip avoids it; `swv-install.exe` as the command-line alternative; no `install.ps1`, Wine has no
  PowerShell to test it with) and how to check the download against `SHA256SUMS`.

## Session 19 — walk

Report: on the free-movement maps (the theatre in "The Free & Easy Day in N.Y.") the host walks in 8
directions only, though a slight push walks slowly, so the stick is read as analog. Reporter's set-up: Xbox controller,
`stick_deadzone=5` in the ini. Result: **the Wii does the same**; the quantisation is the game's own and the
PC gives the game the same values. Nothing in the game or the bridge was changed. Decomp untouched.

### What the game does (decomp text_801F3EF4.cpp, PPC asm checked)

`AmvPuppet_UpdatePad` (0x801F6468): `+0xAC` = ±1 if D-pad up/down (low word of the hold mask, bits 8/4) else 0,
then `+= IzPadClient_GetAxisRawF(pad, 1)`; `+0xB0` the same with bits 1/2 and axis 0. The stick's own direction
bits (`IzPadAxis_ToButtons`) go to the *high* word of the mask on both machines (Dolphin RAM: `f4C` = 0x80000000 /
0x40000000 with the stick right / left, never 1/2/4/8), so the stick adds no digital ±1. The move
(`fn_801F5948`, state 1): `dir = camRight * x + camForward * y`; length ≥ 0.93 runs (speed 2), ≥ 0.2 walks (0.5),
the direction is normalised: an atan2-free 360-degree vector. What makes it 8-way is the axis value itself:
`IzPadAxis_ToButtons` sets `raw = value = 0` when |raw| ≤ `deadZone` (48 of 128, `text_800147A0.c`), *per axis*,
before `IzPadAxis_CalcFloat` scales raw to the float the puppet reads. So any component below 37.5 % is dropped:
at full deflection the walk snaps to the axis within about 22 degrees of it and follows the stick only between
22 and 68 degrees of each quadrant; at three quarters only around the diagonals; at half deflection only the four
axes (the diagonal components are both under 37.5 %). Also by design: 22 / 68 degrees at full deflection walk
(length 0.92 < 0.93) instead of running. The KPAD stick reaches the game as `(s16)(128 * stick)`
(`IzPadServer_MapSticks`); the game never sets a stick clamp (`f30B0` stays 0). The battle stick uses its own pad
client with dead zone 0 (`SlgPadSys_ctor`, text_80187CF0.cpp): analog, not affected. `IzPadClient_GetRawAxis`'s
session-8 fix returns the s16 field sign-extended: negative values are right.

### Evidence: Dolphin and PC, same stick vectors

Dolphin 2609b (headless, own weston and user dir, GDB stub; the image's save, sequence 1031 written through the
stub, A until `AmvPuppet_UpdatePad` is hit; the Nunchuk stick through the pipe, `SET MAIN`): host puppet
(`r3` of that breakpoint) and pad client 0 read through the stub while the stick is held. PC: new dev probe
`SWV_WALK_PROBE` (src/main/dev_autobattle.cpp, docs/controls.md), `--autostart 600 --autobattle --sequence 1031`,
the same map; `inject` = the dev KPAD injection, `vpad` = an SDL virtual gamepad inside the process (SDL → aurora's
binding and its 24.4 % per-axis cut → the bridge's dead zone → KPAD), with `stick_deadzone` standard and 5 (the
reporter's). Dolphin's pipe input is scaled by Dolphin's stick emulation, so its rows are given by the KPAD value the
game got (raw of 128). "heading" = direction of the game's move input (`atan2(+0xB0, +0xAC)`; 0 = right, 90 =
forward); the walked heading from the position agrees wherever the host was not sliding along a wall.

| KPAD stick (angle, length) | Wii (Dolphin): raw x, y → heading, speed | PC inject, standard | PC vpad, standard | PC vpad, 5 % |
|---|---|---|---|---|
| 15°, 1.0 | 123, 0 → 0°, run | 123, 0 → 0°, run | 123, 0 → 0°, run | 123, 0 → 0°, run |
| 22°, 1.0 | 118, 0 → 0°, walk | 118, 0 → 0°, walk | 118, 0 → 0°, walk | 118, 0 → 0°, walk |
| 25°, 1.0 | 115, 54 → 25.2°, run | 116, 54 → 25.0°, run | 115, 54 → 25.2°, run | 115, 54 → 25.2°, run |
| 30°, 1.0 | 111, 63 → 29.6°, run | 110, 64 → 30.2°, run | 109, 64 → 30.4°, run | 109, 64 → 30.4°, run |
| 45°, 1.0 | 90, 90 → 45°, run | 90, 90 → 45°, run | 90, 90 → 45°, run | 90, 90 → 45°, run |
| 60°, 1.0 | 64, 110 → 59.8°, run | 63, 110 → 60.2°, run | 63, 109 → 60.0°, run | 63, 109 → 60.0°, run |
| 68°, 1.0 | 0, 118 → 90°, walk | 0, 118 → 90°, walk | 0, 118 → 90°, walk | 0, 118 → 90°, walk |
| 100°, 1.0 | 0, 126 → 90°, run | 0, 126 → 90°, run | 0, 126 → 90°, run | 0, 126 → 90°, run |
| 135° / 225° / 315°, 1.0 | ±90, ±90 → 135 / 225 / 315°, run | same | same | same |
| 30°, 0.88 (Dolphin pipe 0.5) | 96, 55 → 29.8°, walk | — | — | — |
| 30°, 0.75 | — | 83, 0 → 0°, walk | 82, 0 → 0°, walk | (same) |
| 45°, 0.75 | — | 67, 67 → 45°, walk | 68, 68 → 45°, walk | (same) |
| 60°, 0.75 | — | 0, 83 → 90°, walk | 0, 82 → 90°, walk | (same) |
| 45°, 0.5 | — | 0, 0 → stands | 0, 0 → stands | (same) |
| any of 15–68°, 0.4 | — | 0, 0 → stands | 0, 0 → stands | (same) |

(Dolphin's pipe saturates the KPAD stick at 0.75 of the pipe range, so its 0.75 and 1.0 rows are both full
deflection; the rows the two sides share are identical to the raw unit, the rest follow the same rule.) Speed: `+0xD8`
2.0 / 0.5 on both. Keyboard: W A S D are ±1 per axis, i.e. 8 directions, as before. Logs:
`<scratchpad>/runs_walk/dw1.txt` (Dolphin), `pi_std2/`, `pv_std/`, `pv_5/` (`run.log`), `tools/ana.py`,
`tools/dana.py`, `dscripts/` (`dstart.sh`, `gdbd.py` + `cmds.py` `host` / `samp`, `dwalk.py`).

### What is still different from a Wii (not changed)

aurora's KPAD clamp is per axis (square) with no radial dead zone and full scale at the physical maximum (71 of
71); the SDK's own KPAD clamps the Nunchuk stick to a circle with a radial dead zone and saturates before the
end of travel (defaults believed to be 15..71 raw units; not verified here, Dolphin's emulated stick is not a
measurement of a real Nunchuk). So the same *physical* push may give a slightly longer vector on a Wii, which
widens the band around the diagonals a little. That does not change the snapping, which is the game's.

### Proposal (not implemented): optional 360-degree free movement

A PC setting (off by default, a deviation entry): in `AmvPuppet_UpdatePad` under `TARGET_PC`, read the axes
before the game's dead zone (`IzPadClient_GetRawAxis` / 128 through `IzPadClient_MapAxis`) and apply one radial
dead zone of the same 37.5 % instead of the per-axis one, keeping the vector's angle and length (walk below 0.93,
run above, as now); the D-pad's ±1 stays. Only the host's walk on the maps changes; menus, LIPS, the Cameratron
and battles read other paths. Risks: it is not the Wii's feel (the snap helps to walk straight along streets and
into doors; with 360 degrees a stick held slightly off drifts into walls, which the game's collision slide
mostly absorbs), the 22 / 68-degree walk quirk disappears, and a radius-based run threshold makes the run start
a little later on diagonals than now. Needs a decision (taken: addendum below).

### Not tested

A physical controller (the virtual SDL gamepad covers SDL → aurora → bridge, not a device's own calibration);
the Free & Easy Day theatre itself (same `AmvPuppet` code; the tests used the episode 3 theatre grounds of
1031); a real Wii.

### Addendum: "Map walking: Free (360°)", default on (decision)

**Game side** (decomp, `TARGET_PC`; `main.dol` SHA-1 unchanged `bcac2ab2…`). `IzPadClient_Update`
(text_8037EDD0.cpp) keeps each axis's raw value before `IzPadAxis_ToButtons` cuts it, in the axis record's unused
last word (`rawPC`, cls/IzPadClient.h; centre while the axis is off, reset with the axis). `AmvPuppet_UpdatePad`
(text_801F3EF4.cpp): with the setting on, the host reads axes 1 / 0 from `rawPC` (through `IzPadClient_MapAxis`)
and applies one round dead zone of the axes' own 48 of 128: length ≤ 48 → 0, else the vector unchanged (raw /
128, the value `GetAxisRawF` gives). Rescale: none, by choice. At the edge the length jumps from 0 to 0.375 exactly
as the per-axis cut does along an axis today, which is above the game's walk threshold (0.2) and below the run
threshold (0.93), so a part push walks and a full push runs as on the Wii, and along the axes the values are
bit for bit the old ones. Off ("Original"): the two original lines. D-pad ±1 unchanged. Scans after the change:
`narrow_return_scan` D 0 / I 0, `abi_check` 0, `indirect_call_scan` A 0 / B 0 / C 0, `bitfield_scan` 0,
`proto_mismatch` nothing new.

**Port side.** `swv_input_set_map_walk_free` / `swv_input_map_walk_free` (platform/gfx/src/input.cpp, swv/gfx.h;
logs `[input] map walking: ...` on a change), setting `map_walk=free|original` (pc_settings), PC settings row
"Map walking: Free (360°) / Original (Wii)" under Controller, `--set map_walk=...`, `SWV_MAP_WALK=free|original|0`.
The game reads it every frame: in a run that flipped it between two turns of a stick circle (dev
`SWV_WALK_TOGGLE`), the first turn gave 109 different headings and no walk frames, the second (Original) 58 and 25
walk frames (the 22 / 68-degree quirk). Screen: `runs_walk/ui/ui_free.png`, `ui_orig.png`; choosing Original
wrote `map_walk=original` to the run's ini.

**Standard stick dead zone made round.** The first Free run through the virtual gamepad still snapped at part
deflection: at 0.75 the 15° push arrived as (0.71, 0.00), because aurora's Standard cut (24.4 %, without rescale)
is per axis and dropped the 0.19 component before the game. "Standard" now sets the controller profile's left
dead zone to 0 and the bridge drops the Nunchuk stick while its length is ≤ the profile's former value (24.4 %),
passing it unchanged beyond: outside that circle and along the axes the values are exactly the old ones; only
small components of an off-axis push are now kept. The settings panel draws a circle for it. Custom percentages
are unchanged. Menus and choices are decided by the game's own 37.5 % per-axis threshold, far above this; battle
movement (game dead zone 0) now also keeps the small component.

**Table** (vpad = SDL virtual gamepad through aurora and the bridge, Standard; heading of the game's move input,
speed `+0xD8`; every 15° measured, a selection shown; Free with 5 % and with the dev injection agree within 1°):

| stick | Original (Wii) | Free |
|---|---|---|
| 15°, 1.0 | 0°, run | 14.6°, run |
| 30°, 1.0 | 30.4°, run | 30.4°, run |
| 75°, 1.0 | 90°, run | 75.4°, run |
| 105° / 165° / 195° / 255° / 285° / 345°, 1.0 | 90 / 180 / 180 / 270 / 270 / 0°, run | 104.6 / 165.4 / 194.6 / 255.4 / 284.6 / 345.4°, run |
| 15° / 30° / 60° / 75°, 0.75 | 0 / 0 / 90 / 90°, walk | 15.3 / 30.3 / 59.7 / 74.7°, walk |
| 120° / 150° / 210° / 240°, 0.75 | 90 / 180 / 180 / 270°, walk | 120.3 / 149.7 / 210.3 / 239.7°, walk |
| 15° / 30° / 45° / 60°, 0.5 | 0 / 0 / stands / 90°, walk | 14.7 / 30.2 / 45.0 / 59.8°, walk |
| axes (0 / 90 / 180 / 270°), any | same | same |

The walked heading (from the position) equals the input heading wherever the host was not sliding along a wall.
A full push runs at every angle with Free (circle run: 479 of 479 moving frames at speed 2.0; Original: 34 frames
walk). **Original reproduces the earlier table exactly** (`fi_oo` against session 19's `pi_std2`: identical input
rows; `fv_orig` against `pv_std` on the common angles: identical).

**Circle and walls** (`SWV_WALK_CIRCLE=240:1:6`, new probe mode: two turns of the stick, a screenshot every 6
frames): Free walks round arcs, Original straight segments with corners; on both the host meets the theatre
facade and runs along it, and the position never reverses between frames (0 reversals in 480 frames each: no
jitter). Pictures `runs_walk/circle_free.png`, `circle_original.png`, paths `circle_paths.png`. The autoplay's
map walker (which steers with arbitrary stick angles) on 1031 with Free: 11 places reached, areas 5 → 4 → 3
through their passages, no stall.

**Untouched elsewhere:** `SWV_SLIPS_SELFTEST=1`: 0 of 96 combinations fail. Cameratron (1020): the autoplay's
viewfinder moves and the tutorial and first photo pass, the run goes on to the map. Battle 2001 (`--god --attack
10`, 40,000 frames): the tutorial's movement step, moves and the 1-2-3 attack chain, frames in `runs_walk/bat3.png`.
Keyboard W A S D: digital, unchanged (8 directions).

**Not tested:** a physical controller; the Free & Easy Day theatre itself (same code); a doorway in the strict
sense (passages between areas were walked by the autoplay; the circle runs hit walls, not a door frame).

## Session 20 — release

Requests: "make it so the Windows package is a plain exe instead of the zip, like the Sakura Wars 1 PC port"
and "make it so that the installer will build in the repo on a pipeline to create releases". Design and use:
[installer.md](installer.md), "The Windows package: one program"; [release.md](release.md).

- **One Windows program**: `SakuraWarsV-setup-VERSION-windows-x64.exe` (99.5 MB): `installer/win/setup_launcher.c`
  + the staged folder, each file raw-deflated, an index with per-file SHA-256, a trailer. Our own inflate
  (`installer/win/inflate.h`). Unpacked once to `%LOCALAPPDATA%\SakuraWarsV-installer\<build id>`; later starts
  check sizes and repair; no arguments = the window, arguments = `swv-install`; `--setup-info/-clean/-extract`.
  `package.py` unpacks the result again in Python and checks it like the folder.
- **Pipeline**: `checks` on every push (byte-compile, `bash -n`, `keyscan.py tree`, `installer/tests/selftest.py`);
  on a protected `v*` tag or a web pipeline `linux` / `windows` (`tools/ci_build.sh`), `sums`, then on a tag
  `upload` (generic package registry) and `release` (glab). Pins in `installer/pins.py` (decomp `9802fa8b02`,
  undub `b91202bb`, every downloaded file by SHA-256; `installer/fetch_deps.py`), Arch image by digest, packages
  from the Arch Linux Archive of 2026-11-22.
- **Without the game**: `installer/placeholder_assets.py` writes zero asset includes; `ASSETS_SHA1` is a constant;
  the object hash leaves out the two asset units (`objects_sha256_skip`). With placeholders the Windows reference
  hash is `1c84b68d…`, the same as from the developer's build with the real includes, and a Wine installation from
  the fresh-clone package reports "bit-identical".
- **Fresh-clone proof** (port `main` 02d5426 cloned from GitLab + this change applied; decomp from its pinned commit;
  `env -i` with PATH/HOME/LANG only; the declared downloads; Windows with the existing xwin splat): Linux 5 min 13 s
  build + 53 s packaging, Windows 6 min 42 s + 75 s. Linux: the 634 game objects of an installation from the
  fresh-clone AppImage are identical to those from the normally built AppImage; `payload/src`, `tus.txt`, the flags
  and the manifest's game entries are identical; the game runs the same (frames 300-1200 and 2100 pixel-identical,
  the rest the same scenes in another animation phase, as in earlier comparisons).
- **Found by the clean build**: on a *first* configure aurora builds zlib and libpng shared on Windows
  (`BUILD_SHARED_LIBS` not yet defined), so the fresh exe needed `libpng16.dll` and the installed game did not start
  (0xC0000135). The developer's build directory had been reconfigured and never showed it. Fixed in
  `cmake/aurora.cmake`; `package.py` now fails when a shipped Windows program imports a DLL that is neither
  Windows' nor shipped. Also: static SDL 3 needs glibc-2.38 names (`strlcpy` & co., `__isoc23_wcstol`), now in
  `installer/linux/glibc_compat.c`; and `swv-install` reads `SWV_KEY_DIR` / `TEMP` from the wide environment
  (a non-ASCII folder lost them).
- **SDL 3** is linked statically into the Linux platform part in release builds (built without libdecor: no 32-bit
  libdecor on the build machine). The installed game needs no SDL 3 package.
- **Versions**: `--release` / the tag's version / `0.0.0+<commit>`: file names, `swv-install --version`, the window's
  title, the README, `installed_with=` in the ini, `release=` in `installed.txt`.
- Wine tests (private prefix, own weston; the program in a folder named `Setup Ordner äöü`): first start unpacks
  (~9 s) and the GUI tour; US installation (bit-identical, test run passed, start-menu entry); the undub from the
  discs added; cached starts 0.2 s; 15 files deleted from the cache repaired; two instances at once (one rename
  wins); `--setup-clean`; a wrong `common-key.txt` next to the program is found. Under Wine started from a Unix
  shell the program believes it has a console of its own and asks for Enter at the end of a command-line run.
- Not exercised: a GitLab runner (images, caches, job token, upload, release) [later: the pipeline ran on GitLab's runners, checks, linux, windows and sums passed; upload and release have not run, see the last section], xwin's licence step, real Windows
  (SmartScreen, antivirus, the console when double-clicked) [later: the installer ran on one real Windows PC], a non-ASCII user profile folder, another distribution.

## Session 21 — win2

Two reports from the first run on real Windows (installer package of session 20): "it has some issues with
sharp text" (two screenshots: message window and movie subtitle as faint broken fragments), and "the window is
stuck in the top left, and I can't move the window (can't even see the taskbar). The window being in the top left
is also something in Linux". Answers to follow-up questions: "Text edges: Original" fixes the text; display
scaling 100 %, 1920x1080; no title bar, the black area is only the 640x480 picture. Later request: a log file on
Linux too. Run dir `<scratchpad>/runs_win2` (own headless weston for Linux runs, a second weston with `--debug` for
screenshots of a Wine virtual desktop, Xvfb + IceWM for window placement, a private Wine prefix). Decomp: one
change under `TARGET_PC`, `main.dol` SHA-1 unchanged (`bcac2ab2…`).

### A. The text: a compiler difference, not the shader

- **Not reproduced on Linux at first** (3x, 6x, 2x, a 640x480 window at 6x): fine. So the D3D path was suspected
  (candidate 1 of the first analysis). Dawn's `tint` was built from the Dawn tree of the build (scratch dir, target `tint`),
  aurora got a dev dump of its generated shaders (`AURORA_DUMP_WGSL`, aurora-0005), and the two text shaders were
  translated to FXC-HLSL, DXC-HLSL and SPIR-V: all valid, derivatives at the top level, nothing suspicious. The
  shader was nevertheless rewritten to take no derivative of a sampled value (the alpha and its gradient from the
  four texels of the bilinear footprint, only the texture coordinate differentiated): same output on Vulkan
  (6x / 3x crops of a subtitle and a message line, at most a few levels on edge pixels), and a start-up check was
  added (below).
- **Reproduced under Wine with the Windows build on Vulkan**: at 2x (1280x960 window) and at 6x the message text
  was exactly the reported picture, and "Original" was visibly lighter than on Linux. So: not Direct3D, but the
  Windows build. The shaders dumped under Wine were byte-identical to Linux's; the font texture
  (`SWV_DUMP_TEX`) was identical; the alpha TLUT (`SWV_DUMP_PRIMS`) was not: Linux `00ff 0fff ... 75ff 87ff 97ff
  ... edff ffff`, Windows `... 75ff 7fff 7fff ...`. The palette source (`gHyFontPalettes`, printed from both builds)
  was identical. A print in decomp `HyPaletteUnit_SetColors` showed the loop itself producing 0x7F: it converts
  the PS2 alpha (0x80 = opaque) with `(s8)(255 * a / 128)`, undefined in C for 128..255. The Linux build (and the
  Wii: `fctiwz` + `stb`) keep the low byte; clang-cl vectorised the loop with `cvttps2dq` / `packssdw` /
  `packsswb`, which saturate to 127. The font's alpha thus reached only 0.5: Original drew the text at half
  strength, and Sharp, which puts the edge at alpha 0.5, drew only the few spots above it.
- **Fix**: decomp `src/auto/text_8036C1D8.cpp`, `TARGET_PC`: `(u8)(s32)(...)`. Under Wine at 6x the message line
  is then as dark and as crisp as on Linux with Sharp, and Original matches Linux's Original
  (`wine/f6s_msg.png`, `wine/f6o_msg.png`). A scan of all Windows game objects for vectorised float -> 8/16-bit
  conversions found eight other functions, all exact for in-range values (list in `docs/gfx_bridge.md`).
- **Guards**: (1) the start-up check (`platform/gfx/src/text_test.cpp`): a test card drawn offscreen inside the
  game's first `GXInit` through the same shader, read back and compared; failure or no result: Original for the run.
  Verified to fail and fall back with a deliberately broken shader (checkerboard holes: `sharp wrong 9499`), and to
  pass on Linux and under Wine. It tests the shader, not the game's palette, so it would not have caught this bug;
  (2) the palette guard in `gx_texobj.cpp`: a glyph texture whose IA8 palette does not reach alpha 0xC0 is drawn
  without the edge. Verified with the unfixed decomp under Wine: `the font palette in TLUT 1 reaches alpha 0x7f
  only: drawn as Original`, text faint but whole. (3) The PC settings row shows "Sharp (failed check: Original)"
  after a failed check.

### B. The window

- **Cause** (proved): `main.cpp` built `AuroraConfig cfg{}` and never set `windowPosX/Y`, so aurora created the
  window at 0,0 (it treats only negative values as "let the system place it"). SDL positions are those of the client
  area: on Windows the title bar was above the screen and the window could not be grabbed; on X11 the window manager
  honoured the program position (IceWM, `place/old.png`: the frame's title bar off the top). The default size was
  640x480.
- **Fix** (`src/main/main.cpp` `plan_window`, `pc_settings.*`, `pc_options.cpp`): SDL's video subsystem is started
  before aurora so the displays can be asked; first start: the largest 4:3 size in 160x120 steps within 90 % of the
  primary display's usable area, centred there; later starts: `window=` and the new `window_pos=` (recorded each
  frame while windowed and not maximised; not on Wayland), moved onto the usable area of the nearest display so that
  the title bar is visible and nothing is under the task bar, shrunk if larger than that area. Negative positions
  (a display left of the primary) are applied right after creation. Log line `[boot] window: ...`.
- **Tests**: Xvfb 1920x1080 + IceWM (task bar 37 px; `--null`): first start 1120x840 centred at 400,121 with
  title bar, task bar visible; second start restored at the same place; `window_pos=-500,2000` moved to 0,203;
  `window=3000x2000` shrunk to 1280x960. Weston (whose X window manager places windows itself): 1280x960, placed by
  weston. Wine virtual desktop 1920x1080, Windows build, Vulkan: first start 1280x960 centred at 320,80 with its
  caption, restored at the next start; at 150 % (`LogPixels` 144) the display scale is reported 1.50, the window
  is 1280x960 pixels with a larger caption and the picture fills it (`wine/w5_a_small.png`, `wine/w6_a_small.png`,
  final build `wine/fin_desk_small.png`).

### Logs

- `sakurawars5.log` (`src/main/pc_log.cpp`): stdout and stderr through one pipe into the original stream and the
  file, in order; the previous run's as `sakurawars5.1.log`; 64 MB cap; crash signals / unhandled exceptions drain
  the pipe first (`kill -SEGV`: the file ends with `[log] fatal signal 11`). Next to `sakurawars5.ini`, else in the
  save folder; `--log FILE|off`, `SWV_LOG`. On Windows stdout and stderr are made unbuffered (the CRT buffers both
  fully when they are not a console: the first Windows test had 117 game lines before the first stderr line).
- `[display]` lines at start and at frame 120: backend, adapter (from aurora's log, now routed through a log callback
  that prints the same lines), window size in window units and pixels, display scale, position, fullscreen, render
  size and setting, text edges and the check's result.

### Verification

- 640x480 unchanged: frames 3000 and 5650 at 1x, Sharp and Original, pixel-identical to the build before (a second
  run of the old build differs in the same movie frame by the same few levels; the star icon animates).
- Sharp / Original at 6x against the build before: text identical within edge levels (Sharp) and identical
  (Original); only the rotating star differs.
- Three game instances started at once from this session's run script lost their screenshots and parts of their
  logs (files empty or cut, exit status 0); the build from before the session does the same in that test, and one
  instance at a time never did. Not investigated further (the run script / display, not the port); the comparison
  runs above were made one at a time.

### Open

- [later: answered in sessions 22, 23 and the last section] Which backend real Windows picks (D3D12 first, then D3D11 / Vulkan) and whether the Direct3D path draws the text
  edge right: the start-up check answers this in the log (`start-up check passed` / `FAILED`) and `--text-test
  card.png` saves the card.
- `sakurawars5.exe` is still a console program (a console window opens when started from the start menu).
- New decomp pin needed in `installer/pins.py` for the palette fix to reach installed games.

## Session 22 — pso

Report (real Windows, Quadro T2000, Direct3D 12 picked by Dawn, 6x in a 1120x840 window): "when first loading a
3D space (namely the first battle with sequence 2001), the screen was black for a few seconds, before everything
came in ... seems to only happen on first load". The log: `No bundled initial pipeline cache found`, backend
D3D12, the 600-frame line over the battle's first load at 50.6 fps (60 elsewhere), no error. Run dir
`<scratchpad>/runs_pso` (own headless weston, private HOME / XDG folders per run, so aurora's per-user caches and
the Mesa shader cache start empty; a private Wine prefix). No decomp change. Details and the design:
`docs/gfx_bridge.md`, "Pipelines and caches".

### Mechanism (proved on Vulkan, inferred for D3D12)

- aurora (`lib/gfx/pipeline_cache.cpp`) builds one render pipeline per new GX state combination on **one** worker
  thread and, at encode time, **skips** every draw whose pipeline is not ready (`get_pipeline` fails;
  `gx::render` returns). It remembers the configurations in the per-user `pipeline_cache.db`, compiles all of them
  in the background at the next start, and Dawn keeps the compiled code in `dawn_cache.db`: hence "only on first
  load". A bundled `initial_pipeline_cache.db` next to the program is merged in at start if present (none shipped).
- Measured with a dev trace (`SWV_TRACE=pso`, new) and the old behaviour (`SWV_PSO_WAIT=0 SWV_PSO_THREADS=1`), empty
  caches, battle 2001 from New Game (`--autostart 60 --autobattle --sequence 2001`), 640x480, every frame saved
  from 2150: the first 3D frame (2192) needed 45 new pipelines; 349 draws were skipped in it and 25-54 in each of
  the next frames to 2236 (0.73 s); the frames show the city lights without sky, water and statue and no fade-in
  (`m_b0.png`). 13 ms per pipeline on RADV (31 ms max); 86 pipelines and 1363 skipped draws by frame 2400. Even
  the logos and menus skip a few draws on their first frames. Windows build under Wine (Vulkan): the same, frames
  2191-2240 (`m_wb0.png`).
- D3D12 (not runnable here, from Dawn's code and our build's cache): no DXC in the build
  (`DAWN_USE_BUILT_DXC=OFF` forces `use_dxc` off), so every pipeline is two FXC compiles
  (`d3dcompiler_47.dll`, `D3DCOMPILE_OPTIMIZATION_LEVEL0`, IEEE strictness) on aurora's single thread; FXC is far
  slower than RADV for aurora's large generated shaders, so the 45 pipelines of that frame take seconds: the
  reported black screen. The 50.6 fps fits a CPU-bound compile running beside the game. Dawn caches the FXC output
  in `dawn_cache.db`.

### What was done

1. aurora patch `aurora-0006-pipeline-wait-stats.patch`: draws record the pipelines that were not ready; before
   the render pass goes to the render worker, the recording thread waits for all of them, up to a budget per frame
   (`AuroraSetPipelineWaitBudget`; port default 1000 ms, `SWV_PSO_WAIT`). Waiting per pass rather than per draw
   lets them compile in parallel; first version (per draw): 465 + 214 ms for battle 2001's first two frames,
   per pass: 162 + 72 ms. Compile threads configurable (`AuroraSetPipelineThreads`; port: half the processors,
   1..4, `SWV_PSO_THREADS`). Statistics (`AuroraGetPipelineStats`). The cache stamp
   (`AuroraSetPipelineCacheStamp`): per-user cache emptied when written by a build with another stamp; a
   bundled list used only with the same stamp.
2. `platform/gfx/src/pso.cpp`: setup before `aurora_initialize`, log lines `[gfx] pipelines: ...`,
   `[gfx] pipeline warm-up done ...`, `[gfx] frame F: waited X ms for N pipelines` (+ budget ends, skipped draws),
   a 600-frame summary, and the `pso` trace channel.
3. The pre-warm list: `tools/dev_runs/pso_coverage.sh` (34 autoplay runs: title, New Game at 1x and 2x, Free & Easy
   Day, battles 2001-2014, the ADV parts between them; win cheat; 60000 frames each at 600 Hz; 5 at a time, about
   25 min) and `tools/pso_list.py collect` made `platform/gfx/pso_list.txt`: 688 configurations (684 GX, 4 clear),
   158 KB of text (rows as differences from a reference struct). The build turns it into
   `initial_pipeline_cache.db` (2.8 MB, the same bytes in build-g and build-release-windows); `package.py` puts it
   in `payload/runtime/` and checks it (only aurora's tables, every row a configuration, no run of 8 printable
   bytes; the list's longest is 0). Every one of the 34 coverage runs, from empty caches with the wait: 0 draws
   skipped, 0 budget ends, at most 2.0 s of waiting over a whole battle on Vulkan.
4. Stamp `gx13-16815366dc73de41` (aurora's `GXPipelineConfigVersion` 13 and a hash of the three headers that
   define the configurations), the same on Linux and Windows; battle 2001's rows under Wine and on Linux are
   byte-identical (89 of 89).
5. Not done: DXC (would be a much longer Dawn build and two DLLs to ship; left as a decision), FXC
   `d3d_skip_shader_optimizations` (unmeasurable here), holding the previous picture while pipelines are missing
   (the wait makes it unnecessary in every measured case; a frame whose budget runs out still shows what is ready,
   and says so in the log).

### Verification

- Linux / Vulkan, empty caches, with the list: battle 2001 waits 0 ms and skips nothing; the fade-in of the first
  5 s rises without a single drop in mean brightness (largest frame-to-frame drop 0.11 of 255, the scene's own
  motion; `m_f1.png`). Without the list but with the wait: 0 skipped, 234 ms of hitch on the first frame
  (`m_a2.png`). Wine / Windows build, empty caches: the same three cases (`m_wb0.png`, `m_wa0.png`, `m_wf1.png`).
  Second Wine run: everything compiled from `dawn_cache.db` before the first frame.
- Start-up: the list (688 pipelines) is compiled in 1.7 s on 4 threads before the second frame; wall time to
  frame 120 4.28 s with the list, 4.32 s without (three runs each); 59.9 fps over frames 600-1200 in both.
- 640x480, the new build against the old behaviour (`SWV_PSO_WAIT=0 SWV_PSO_THREADS=1`, no list): title frames
  3000 and 5650 and ADV 1010 frames 1850 and 1890 pixel-identical (AE 0). Two instances started at the same time
  again wrote empty screenshots (as in session 21); one at a time is fine.
- Stale cases: a list with another stamp is ignored by the game (`... is for other pipeline configurations ...: not
  used`), not built (`pso_list.py build --if-current`: warning) and refused by `package.py` (`--no-pso-list` ships
  none); a per-user cache with another stamp is emptied once (`... emptied`) and refilled.
- `installer/tests/selftest.py` passes; the stage / check code of `package.py` was run on its own (no package was
  built). `tools/build_release.sh windows` prints `llvm-ar: error: No such file or directory` for a thin test
  archive inside Dawn's DXC sources (`third_party/directx-shader-compiler/src/test/Object/Inputs/thin-path.a`):
  harmless and older than this session.

### For the Windows test

With the new build the first battle should appear at once or after a short pause, never black or half drawn. In
`sakurawars5.log`: `Seeded pipeline cache from ... (688 rows merged ...)`, then `[gfx] pipelines: 688 known
configurations ...`, `[gfx] pipeline warm-up done at frame F (X s) ... slowest Z ms` (how long FXC takes on that
machine), any `[gfx] frame F: waited X ms for N pipelines` lines around the first battle and the
`[gfx] pipelines at frame ...` summaries. To repeat a first run, delete `pipeline_cache.db` and `dawn_cache.db`
(and their `-wal` / `-shm`) in `%APPDATA%\Sakura Wars V`.

## Session 23 — vk

Decision: "Make Vulkan the Windows default with the fallback and settings row." Context: on the
real Windows test PC (Quadro T2000) Dawn picked Direct3D 12, which works but compiles each pipeline with FXC twice; Vulkan is
what every test used. Run dir `<scratchpad>/runs_vk` (own headless weston with `--debug` for captures, private
HOME / XDG folders, `--config` / `--save` / `--log` per run, a private Wine prefix). No decomp change.

### How aurora chose before

`aurora_initialize` tried `desiredBackend`, then its built-in list: on Windows D3D12, Vulkan, D3D11, **Null**. Null
always succeeds, so a machine where nothing worked got a black window. `webgpu::initialize` asks Dawn for the
high-performance adapter of one backend type and refuses a CPU adapter (WARP, llvmpipe); errors reported while
it sets up the device were only logged, so a half-working backend could pass. Dawn loads `vulkan-1.dll` with
`LoadLibraryExA` at run time (`src/dawn/common/DynamicLib.cpp`): a missing one is `Windows Error: 126`, never a
system dialog; neither the exe nor `webgpu_dawn.dll` imports it. Dawn's cache keys contain the adapter info
(backend, vendor, device, driver), the features and the toggles; aurora prunes every row of `dawn_cache.db` that a
run did not use once its warm-up is done.

### What was done

1. `cmake/patches/aurora-0007-backend-order.patch`: `AuroraConfig::backendOrder` / `backendOrderCount` (exactly
   these, in this order; none works: `aurora_initialize` returns backend `BACKEND_AUTO` and no window instead of
   aborting), `adapterFilter` (the port refuses an adapter with a reason), a WebGPU error while an attempt sets
   up fails that attempt, one Dawn cache file per backend (`dawn_cache.db` Vulkan, `dawn_cache_d3d12.db`,
   `dawn_cache_d3d11.db`; reopened when a failed attempt had opened another), `aurora_test_force_device_loss()`.
2. `src/main/pc_backend.cpp` (new): the order (Windows: Vulkan, D3D12, D3D11; a chosen backend first, then the
   rest; Linux: Vulkan), the reason of each failed attempt from aurora's / Dawn's log lines, the line
   `[display] backend: Vulkan unavailable (...), using Direct3D 12; setting automatic; adapter ...`, the adapter
   filter (Automatic refuses Microsoft's Vulkan-on-D3D12 layer "Dozen"), `backend_auto_avoid=` (device lost or
   WebGPU error before frame 600 on an automatic backend, a crash inside a backend's start (Windows unhandled
   exception filter during `aurora_initialize`), or the start marker `sakurawars5.starting` left by a run that never
   reached frame 600), fatal aurora messages turned into a log line + dialog + exit status 4 instead of an abort
   (a second thread reporting a fatal error at the same time is parked so its abort cannot cut the first short),
   "nothing works" as a dialog + exit status 4. `SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX)` at
   start. Test switches `SWV_BACKEND_TEST_FAIL`, `SWV_BACKEND_TEST_LOST`.
3. Setting `backend=` is now a field of `pc_settings` (`auto|vulkan|d3d12|d3d11|null`, old spellings accepted,
   `--set`, `SWV_BACKEND` as overrides that are not written back). Row "Graphics backend" in Display: Windows
   Automatic / Vulkan / Direct3D 12 / Direct3D 11, the value followed by what this run uses ("Automatic  (using
   Vulkan)", "Direct3D 12  (failed; using Vulkan)", "Vulkan  (next start)"), help with the adapter and the reason
   of a fallback; Linux: "Vulkan", greyed. A change forgets `backend_auto_avoid=`. In a 640x480 window the panel's
   line height shrinks so the added row fits.
4. Decision on a forced backend: tried first, then the others, with a visible note (row, help, log); a black or
   failed start is worse, and the user might not reach the screen to undo the setting.
5. README texts (`tools/package_common.sh`, `tools/package_windows.sh`, `installer/package.py`): no more
   `backend=vulkan` as a work-around; the installer writes no `backend=` line (it never did; it keeps a user's line).

### Verification

| What | Result |
|---|---|
| Linux, defaults | `order: Vulkan`, `[display] backend: Vulkan; setting automatic; adapter AMD Radeon RX 7900 GRE (RADV NAVI31)` |
| Linux 640x480, `render_scale=1`, against the release build of the commit before (`build-release-linux`) | title frames 3000 / 5650 and `--autostart 600` frames 1850 / 1890: AE 0 |
| Linux row | greyed "Vulkan", help names the adapter; the panel fits a 640x480 window (capture `l2_panel.png`) |
| Linux `--set backend=d3d12`, `SWV_BACKEND=bogus`, `--set backend=xx`, `backend=VK` in the file, `--null` | "not part of this build: using the automatic order"; warning and ignored; exit 2 as for any invalid `--set`; read as vulkan, rewritten canonically, overrides not written; Null as before |
| Linux `SWV_BACKEND_TEST_FAIL=vulkan` | `none could be started: Vulkan unavailable (disabled for a test ...)`, exit 4 |
| Wine, Automatic | Vulkan, `--autostart 600 --sequence 2001 --frames 3000`: battle 2001 drawn (`w1_2400.png`, `w1_2990.png`), exit 0 |
| Wine, `vulkan-1.dll` disabled (`WINEDLLOVERRIDES=vulkan-1=d`) | `Vulkan unavailable (no Vulkan driver installed: vulkan-1.dll not found), Direct3D 12 unavailable (D3D12CreateDevice failed with E_FAIL ...)`, then Direct3D 11: either a crash inside Wine's device creation (`Direct3D 11 crashed while starting (exception 0xc0000005)`, recorded, exit 4; before the filter: winedbg hung) or a start and `WebGPU error 2: FXC compile failed` at the first pipeline (`the game stops`, exit 4) |
| Wine, + `SWV_BACKEND_TEST_FAIL=d3d11` | `none could be started: ...` and the dialog listing the three reasons (`w6_dialog.png`), exit 4 |
| Wine, `backend=d3d12` | `Direct3D 12 unavailable (D3D12 create fence handle failed with E_NOTIMPL ...), using Vulkan`; row "Direct3D 12  (failed; using Vulkan)" with the reason in the help (`w7_panel.png`); with `vulkan-1.dll` disabled the same clean end as Automatic |
| Wine, row | `backend_auto_avoid=d3d11` + Right on the row: `backend=vulkan` saved, the avoid line removed (`w8_panel_*.png`) |
| Wine, `SWV_BACKEND_TEST_LOST=300` | `Vulkan failed at frame 300 (Device lost: ...)`, `backend_auto_avoid=vulkan`, exit 4; next start: order D3D12, D3D11, Vulkan (D3D11 crashed, recorded); the next: D3D12 fails, Vulkan used "although it failed at an earlier start", at frame 600 `Vulkan works again: no longer tried last` |
| Wine, killed at frame ~150 | next start: `the last start on Vulkan ended before its first 600 frames ...: Vulkan is tried last` |
| caches | the Wine prefix has `dawn_cache.db` and `dawn_cache_d3d11.db`; the Vulkan warm-up after the Direct3D 11 runs and after the failed D3D12 attempts took 1.2 s of compile time (cached) against 5.7 s for the first run |

### Not verified

- Vulkan on real Windows hardware has not been run by anyone; Direct3D 12 is confirmed on one NVIDIA
  machine. [later: Vulkan and Direct3D 11 confirmed on that machine; see the last section] The fallback on a real machine without a Vulkan driver, Dozen, and two-GPU laptops were reasoned from
  Dawn's code (adapter sorting, `EnumAdapterByGpuPreference`), not run.
- What to send: the `[display] backend setting: ...` and `[display] backend: ...` lines of `sakurawars5.log`, the
  `[display] start:` line, `[gfx] pipeline warm-up done ...` (Vulkan compile time against the D3D12 numbers of
  session 22), any `[display] the game stops` line, and `backend_auto_avoid=` if it appears in `sakurawars5.ini`.
- Direct3D 12 / 11 now only run when Vulkan cannot; to compare, `backend=d3d12` (row or ini).

## Session 24 — dirs

Request: "I don't want two different directories in the AppData folder (one for save data and
one for the other game data). Instead make it so they share 1 folder, but have different sub folders to designate
their contents. Don't worry about migrating current installs, as this isn't public yet." Run dir
`<scratchpad>/runs_dirs` (own headless weston, a private HOME per run, a private Wine prefix). No decomp change.

### Before

Two per-user folders: the saves in `%APPDATA%\SakuraWarsV` (`$XDG_DATA_HOME/SakuraWarsV`, `~/.local/share/SakuraWarsV`;
`platform/rvl/src/nand.cpp`), and aurora's `input.json` and caches (`pipeline_cache.db`, `dawn_cache*.db`) in
`%APPDATA%\Sakura Wars V` (`SDL_GetPrefPath(nullptr, appName)`, aurora's default for `userPath` and `cachePath`).
The log fell back to the save folder.

### Now

| Sub-folder of `%APPDATA%\SakuraWarsV` / `$XDG_DATA_HOME/SakuraWarsV` / `~/.local/share/SakuraWarsV` | Holds | Override |
|---|---|---|
| (the folder itself) | | `--user-dir DIR`, `SWV_USER_DIR` (new) |
| `save` | `savefile.dat`, `banner.bin`, `tmp` | `--save DIR`, `SWV_SAVE_DIR` (unchanged meaning: the folder with `savefile.dat`) |
| `config` | `input.json` (aurora's `userPath`; the port turns `imgui.ini` off) | |
| `cache` | `pipeline_cache.db`, `dawn_cache.db`, `dawn_cache_d3d12.db`, `dawn_cache_d3d11.db` (aurora's `cachePath`) | |
| `logs` | `sakurawars5.log` when the folder of `sakurawars5.ini` cannot be written | `--log`, `SWV_LOG` |

`sakurawars5.ini`, the log and the `sakurawars5.starting` marker stay with the program, as before (there is no
fallback for the ini: if the program's folder cannot be written the settings last for the run, as before). Linux
caches stay in the one folder rather than `$XDG_CACHE_HOME` (the request was one folder). Table for players:
`docs/options.md`, "Where the game keeps things".

- `platform/rvl`: `swv_user_set_dir`, `swv_user_dir`, `swv_user_subdir` (`swv/rvl.h`, `nand.cpp`); the save root
  defaults to `<user>/save`. No migration: with the default root, a `savefile.dat` directly in the per-user folder
  and no `save` folder yet give one line, `[rvl] NAND: saves are read from .../save now; .../savefile.dat (the old
  place) is not used: move savefile.dat and banner.bin into .../save to keep that save`. Nothing is moved.
- `src/main/main.cpp`: `cfg.userPath` / `cfg.cachePath` = `<user>/config`, `<user>/cache`, made before
  `aurora_initialize` (aurora `strdup`s both and joins with `/`; it creates no folder itself); `--user-dir`; log
  fallback `<user>/logs`; a `[boot] per-user folder: ... (saves: ...)` line.
- Non-ASCII paths on Windows: the env vars were read with `getenv` (ANSI code page: `C:\users\Jörg桜` became
  `Jörg?`, an invalid name, so **nothing** was written: no save, no caches). The first try with `_wgetenv` gave the
  same `?`: in a program with a narrow `main` the CRT builds its wide environment from the ANSI copy. Now
  `GetEnvironmentVariableW` (`nand.cpp`, `src/main/pc_fs.h`), the command line from `CommandLineToArgvW`, the
  program's folder from `GetModuleFileNameW`, and the port's file calls on the settings file, the marker and the log
  (`fopen`/`rename`/`remove`/`_open`/`stat`) through `pc_fs.h`'s wide versions; all paths UTF-8, as in
  `platform/rvl` and aurora. Still ANSI: the movie and sound readers (`cri_core.cpp`, `snd_nw4r.cpp`, `snd_file.cpp`)
  on the data folder (`docs/windows_build.md`, "Not verified", item 8).
- `swv-install`'s test run passes `--user-dir BUILD/verify-user` instead of `--save` (before, aurora's folder of the
  player was created by it).
- Text: the installer window (`user_dir()`, `save_dir()`; Done and Uninstall pages), `tools/package_common.sh`
  (README "Where things are stored", options), `tools/save_unlock.py` (SAVEDIR example `.../SakuraWarsV/save`),
  `tools/dev_runs/pso_coverage.sh` + `tools/pso_list.py` + `docs/release.md` (coverage runs now `--user-dir RUN/user`,
  lists collected from `RUN/user/cache/pipeline_cache.db`), README.md, docs/options.md, controls.md, windows_build.md,
  save_format.md, rvl_platform.md, platform_spec.md, aurora_build.md, gfx_bridge.md, installer.md.

### Verification

| What | Result |
|---|---|
| Linux, fresh private HOME, game copied to its own folder, `--autostart --frames 1500` | only `~/.local/share/SakuraWarsV` with `save/{savefile.dat,banner.bin,tmp}`, `config/input.json`, `cache/{pipeline_cache,dawn_cache}.db`; no `Sakura Wars V` folder; ini and log next to the program |
| Linux, second run | warm-up 0.9 s of compile time (first run 5.6 s), slowest pipeline 3 ms (33 ms): the caches were used |
| Linux `XDG_DATA_HOME`, `SWV_USER_DIR`, `--user-dir`, `--save`, `SWV_SAVE_DIR` + `SWV_USER_DIR` | each where it says; with `--save` / `SWV_SAVE_DIR` no `save` sub-folder is made |
| Linux old layout (`savefile.dat` directly in the folder) | the `[rvl] NAND:` line once, a new save made in `save/`, the old file untouched |
| Linux, program folder read-only | `[log] cannot write ...`, log in `logs/sakurawars5.log`, `[settings] cannot write ...: the settings last for this run only` |
| `tools/save_unlock.py ~/.local/share/SakuraWarsV/save --show` (private HOME) | reads the new save |
| Wine 11.22, prefix made with the user `Jörg桜` (`%APPDATA%` = `C:\users\Jörg桜\AppData\Roaming`), Vulkan | `C:\users\Jörg桜\AppData\Roaming\SakuraWarsV` with `save`, `config`, `cache` and the right files; nothing else in the prefix; second run 1.4 s compile time against 4.9 s |
| Wine, program in `spiel_桜ü`, `SWV_USER_DIR=Z:\...\ud_ß桜`, `--save Z:\...\sv_é桜` | ini and log written in `spiel_桜ü`, config/cache in `ud_ß桜`, save in `sv_é桜` |
| Wine, read-only program folder + old layout in a non-ASCII `SWV_USER_DIR` | log in `logs`, the `NAND:` line |
| `installer/tests/selftest.py` | all passed |
| installer window, Done page (`--selftest`, screenshots) | Linux: `Saves: ~/.local/share/SakuraWarsV/save ... Controller bindings and shader caches are next to it, in ...`; the Windows wording with `APPDATA=C:\Users\Jörg桜\...` shows the name intact |

For an installation made before this session (by hand, nothing migrates): move `savefile.dat` and `banner.bin` from
`%APPDATA%\SakuraWarsV` into `%APPDATA%\SakuraWarsV\save`, move `input.json` from `%APPDATA%\Sakura Wars V` into
`%APPDATA%\SakuraWarsV\config` if bindings were changed, and delete `%APPDATA%\Sakura Wars V` (its caches are
rebuilt; or move its `*.db` files into `%APPDATA%\SakuraWarsV\cache` to keep them). Linux: the same under
`~/.local/share`.

## Session 25 — paths

Decision: "Yes, fix the non-ASCII path issue." (the item session 24 left open: the movie and sound
readers opened the data files in the ANSI code page). Run dirs `<scratchpad>/runs_dirs` and test installs in
`<scratch>/gui-tests` (deleted afterwards): own headless weston, private Wine prefixes, the Windows setup program
built with `package.py windows --out` into the test folder. No decomp change.

### Found

A sweep of every file call in the port (`platform/rvl`, `platform/cri`, `platform/snd`, `platform/gfx`, `src/main`,
the vendored stb / pl_mpeg, `installer/`):

| Where | What was narrow | Effect on Windows with a non-ASCII path |
|---|---|---|
| `platform/cri/src/cri_core.cpp` | `fopen`, `std::filesystem::path(narrow)`, `.string()` in the case-insensitive lookup, `getenv("SWV_DISC_ROOT")` | movies, ADX music, AFS voices not found below a data folder such as `C:\Users\Jörg桜\...` |
| `platform/snd/src/snd_file.cpp`, `snd_nw4r.cpp` | `stat`, `directory_iterator(narrow)`, `.string()`, `fopen` | no sound effects (the `.brsar`) |
| `platform/gfx/src/screenshot.cpp` (+ the text test card), `gx_texobj.cpp` (DEV dumps) | `stbi_write_png(char*)` (stb's `fopen`), `fopen`, `getenv` | screenshots into such a folder not written |
| `platform/rvl/src/dvd.cpp` | `getenv("SWV_DATA_ROOT")` | (only that variable; the DVD tree itself was UTF-8 already) |
| `src/main` | `fopen` of the F8 probe, `MessageBoxA` with the data path, `_putenv_s` for `--text-test` | wrong characters in the dialog; the test card path mangled |
| `installer/src/plat.c` | (wide and UTF-8 since session 6) only no `\\?\` for long paths | — |

pl_mpeg's file functions are not used (the movie reader feeds it from memory); aurora and SDL take UTF-8.

### Done

- **One convention** (`docs/windows_build.md`, "File names"): UTF-8 everywhere inside, UTF-16 at the Win32 call,
  through the new header `platform/include/swv/u8path.h` (`swv::upath`: `path`, `str`, `open`, `fopen`, `remove`,
  `rename`, `is_dir`, `exists`, `file_size`, `make_dirs`, `env`, `widen`, `narrow`); `platform/rvl/src/fs_util.h`
  and `src/main/pc_fs.h` became aliases of it; `platform/cri` got `platform/include` on its include path. Every
  place in the table uses it; screenshots go through `stbi_write_png_to_func` into a wide-opened file; error dialogs
  are `MessageBoxW`; `--text-test` is passed on with `SetEnvironmentVariableW`.
- **Long paths**: `swv::upath::path` makes a path of 240+ characters `\\?\` (absolute, backslashes; a `/name`
  joined to an already prefixed path is fixed up); `installer/src/plat.c` got the same (`widen_path`) for all its
  file calls. Working directories and program starts cannot use it, so `swv-install` refuses (Windows) an
  installation folder over 150 UTF-16 units (`DEST_MAX_UNITS`); the deepest file of an installation is 60
  characters below it (`data/files/DISK1/SLG/UNIT/...`, `.swv-install/build/obj/...`), the setup program's cache
  83 below `%LOCALAPPDATA%\SakuraWarsV-installer`.
- Files written: `sakurawars5.ini` (`data=`, `overlay=`), `swv-overlay.txt`, `installed.txt`, `install.log` were
  UTF-8 already (checked in the test installs: `data=C:\users\Jörg桜\...` as UTF-8 bytes); the start-menu `.lnk`
  carries the Unicode path.
- Tests: `installer/tests/u8path_test.cpp`, run by `selftest.py` on Linux (section 6).

### Verification

| What | Result |
|---|---|
| `selftest.py` (Linux) | all passed, with the new u8path test (non-ASCII names, rename, a 414-byte path, the environment) |
| `u8path_test.exe` (clang-cl) under Wine, profile `Jörg桜` | all passed (the same checks through UTF-16 and `\\?\`) |
| Wine prefix user `Jörg桜` (not in any single ANSI code page): setup program from `setup 桜.exe`, image `Disc 桜 ü\Sakura Wii ディスク.wbfs`, key file `C:\users\Jörg桜\Schlüssel 桜.txt`, default folder `C:\users\Jörg桜\AppData\Local\SakuraWarsV` | installed in 66 s (cache unpacked below the non-ASCII `%LOCALAPPDATA%`, 634 units compiled, objects bit-identical to the reference, test run passed) |
| the same + `--ps2-disc 'Disc 桜 ü\PS2 ディスク 2.iso'` | undub made into `data\undub-files` (324 files, `complete=324`) |
| that game, `--autostart`, 12,500 frames, SDL disk audio | title, New Game, movies mv0000 and mv1000 from the non-ASCII data folder; audio mean RMS 0.0870, 184 of 207 s above 0.01, against 0.0875 / 187 of 211 s for the Linux build from an ASCII path; `--screenshot` into `Bilder_桜\film_ä.png` written |
| `--game-version undub --autostart 600`, frame 11205 | `game version: Undub ... 324 files in C:\users\Jörg桜\...\undub-files`, mv1000 with its subtitle ("Mother...here I am, in the Imperial capital of Tokyo!") |
| Wine prefix user `Müller` (code page 1252, the common case): custom folder `C:\Spiele 桜 Ünï\Сакура Войны V` (three scripts, spaces), `--keep-build` | installed in 55 s, test run passed; `--autostart 600 --autobattle --god --attack 10 --sequence 2001`: battle 2001 drawn, sound in the capture (peaks 0.41, 11 sharp onsets in 37 s), the same 66 game-side `Unit Id not found` lines as the Linux run; a relative `--screenshot` into the non-ASCII working directory written; log and ini there |
| Repair (the setup program again with the image, same folder) | 3,384 files kept (sizes checked), test run passed, 14 s |
| Uninstall (the installer window, `--gui --selftest`) | a start-menu entry made for the folder, then Uninstall: folder and entry gone (`result={'uninstalled': True}`) |
| an installation folder of 156 characters | refused before anything is written, with the reason |
| the release exe under Wine with a 336-character data root (non-ASCII components) | sound archive, ADX music and movies load |
| Linux: game copied to `linref2_ü`, data through a folder named `データ_ü`; game from an ASCII folder (per-user folder layout of session 24) | both as before |

Not verified: real Windows [later: the port ran on one real Windows PC; a non-ASCII profile and paths over 260 characters still only under Wine] (Wine has no MAX_PATH limit of its own, so the `\\?\` paths ran but the limit they
avoid was never hit; a real 260-character failure was not reproduced); the F8 key itself (an injected `--key` does
not reach the keyboard state F8 reads; the same file calls are used by `--screenshot`).

Incident: one Linux reference run started `build-g/sakurawars5` through a symbolic link, so the program found the
developer's own `build-g/sakurawars5.ini` (it looks next to the resolved executable) and appended `window=800x600` and
`window_pos=38,59` to it and wrote `build-g/sakurawars5.log`. Both lines were removed again (the log said the
file had no `window=` before: "first start: chosen from the display") and the new log deleted; later runs used
copies of the executable.

## After session 25 (state at the first release)

State as of 2026-11-29, before the first public release; it supersedes the "not verified" notes of the sessions
above where they differ.

- **Real Windows: one PC** (Windows, NVIDIA Quadro T2000). The installer (the one setup program) works there and
  the installed game runs. Vulkan, the Windows default since session 23 and chosen automatically there, is
  confirmed, and so is Direct3D 11. Direct3D 12 ran the game on that PC before the pipeline changes of session 22
  (the reports of sessions 21 and 22) and has not been run again since.
- **Not seen on real hardware**: the automatic fallback from a machine without Vulkan (only under Wine, session
  23); AMD or Intel graphics on Windows; any other Windows version; a Windows profile with a non-ASCII name, and
  paths over 260 characters (both only under Wine, sessions 24 and 25).
- **Pipeline**: the GitLab pipeline has run successfully on GitLab's hosted runners (`checks`, `linux`, `windows`,
  `sums`). `upload` and `release` have never run: there is no release tag yet. Pipelines run only for a tag or a
  pipeline started by hand, not for an ordinary push (`.gitlab-ci.yml`, `docs/release.md`).
- **The decompilation repository is public** now, so the port's pipeline fetches it without any job-token
  allowlist (session 20 assumed a private decomp).

## Session 26 — tables

Decisions: (a) the two game-derived tables in `platform/snd/src/snd_tables.inc` (nw4r EnvGenerator, main.dol
0x803D5310 and 0x803D5410) must not be in the repository or in the prebuilt parts of the packages: "Get the
tables from the user disc"; the same for any other data copied from the game or its SDK. (b) "Don't include that
section": no statements about a person's playthrough in the status texts. Run dir `<scratchpad>/runs_tables`,
test installs in `<scratch>/gui-tests` (deleted afterwards), own headless weston, private Wine prefix, packages
with `--out` / `--work` in the run dir. Decomp: one change in `config/SAKENS/config.yml` (below); `main.dol`
SHA-1 unchanged (`bcac2ab2…`) after `ninja`.

### The two tables

- **Sustain** (128 × s16, tenths of a dB): `round(400 × log10(i / 127))` for i = 2..127, −723 and −722 for i = 0
  and 1, equals the dol in all 128 entries; the closest value is 0.003 from a rounding boundary. Computed in
  `snd_engine.cpp` at start-up; no data.
- **Attack** (128 × f32): entries 0..108 are `((255 − i) / 256)^(1/5)` to within one float step (37 differ in the
  last bit), entries 109..126 a tuned curve (as factors `t / 256` raised to 1/5: t = 143, 137, 132, ...). Not a
  formula, so it comes from the disc: a tenth asset include, `assets/lbl_803D5410.inc`, added to the decomp's
  `config.yml` `extract:` list. Every consumer of that list picks it up unchanged: dtk in a developer checkout,
  `installer/placeholder_assets.py` (zeros), `package.py`'s `assets.txt` and `swv-install`'s writer. A new game unit
  of the port, `platform/compat/src/swv_snd_tables.c`, includes it as `swv_snd_attack_table_be[512]`;
  `src/main/main.cpp` hands it to the new `swv_snd_set_attack_table()` before the window opens. That converts
  the big-endian floats and checks the shape (0 < f < 1 and falling for 0..126, 0 at 127): zeros from placeholder
  includes are refused, and the program stops with a message (`[boot] the sound envelope table in the game
  objects is not the one of main.dol ...`; on Windows also a dialog). On Windows the symbol crosses from
  `swvgame.dll` to the host through the generated import header like the other host -> game symbols (36 now).
  The old literals were checked first: each equals the dol's float bit for bit.
- Build flows: developer (`build-g`: dtk writes the include, `cmake/game.cmake` compiles the new unit into
  `swv_game`); installer (the include is written from the player's dol with the other nine, compiled into the game
  objects on both platforms; `assets_sha1` now covers 10 ranges, `ASSETS_SHA1` `b25a6312…`;
  `objects_sha256_skip` finds the new unit by its include: `44,266,633`); placeholders (`ci_build.sh`: the unit
  compiles from zeros, is left out of the object hash like the two picture units, and the reference links).
- `package.py` scans every artifact for the table (SHA-256 of its first 16 bytes in both byte orders,
  `SND_TABLE_SHA256_16`, with the same scanner as the key) and, with real includes, checks that the fingerprints
  belong to the include. Proven on known files: the BE fingerprint hits `build-g/sakurawars5` (game objects) and
  the `.inc`, the LE one hits the old `libswv_snd.a` (where the platform part used to carry it); the new
  `libswv_snd.a` and both new packages are clean. `snd_test api` / `play` read the table from `SWV_MAIN_DOL`.
- **Not taken**: a table symbol of the decomp's game objects. The tables are defined only in
  `src/auto/text_8029B7C0.c`, one of the 12 nw4r::snd units the port leaves out (and `package.py` does not ship).

### Other game- or SDK-derived data in the port repository

Searched: `platform/`, `src/`, `tools/`, `installer/`, `cmake/`, tests (comments naming the game or the dol,
`0x80…` addresses, every numeric list of 8 or more values outside `extern/`).

| What | Origin | Done |
|---|---|---|
| `tools/save_unlock.py` `EBG_IDS`: 197 event picture ids of the seven gallery lists | the game's table `lbl_803BB5B8` and its seven lists (`text_800E57D4.cpp`) | removed; read at run time like the scrambling tables (decomp source, `main.dol`, or the game program: the table is found by its pointer to the string `LD_EBG_OTHER.BF1`; ELF, PE and dol address maps). Same 197 ids from all three, from the installed Linux `sakurawars5` and from `swvgame.dll`; `--all` on a save writes a byte-identical file to the old tool's. `swvgame.dll` added to the default places (the split Windows build has the game there, not in the exe) |
| pan curves (`snd_engine.cpp` `PanRatio`) | nw4r's tables were checked to be `sqrt(1−u)`, `cos(u·π/2)`, `1−u` | already formulas |
| decay rates, −90.4 dB floor, −0.03125 attack end, hold `(v+1)²/4` | nw4r's EnvGenerator code (constants of the algorithm, not tables) | kept |
| `mem_map.cpp` low-memory boot values (magics, clocks, arena bounds) | the Wii's documented OS globals, the game's arena from its own layout | kept (hardware/OS interface values) |
| `installer/` SHA-1 / SHA-256 values (dol, file list, asset ranges, key fingerprint) | hashes of the player's data | kept (hashes, not data) |
| `crypto.c` SHA-256 constants, `inflate.h` DEFLATE tables, `third_party/` (stb, pl_mpeg) | public standards / open source | kept |
| `sfd.cpp` MPEG frame rates, dev-tool lists in `dev_autobattle.cpp` | MPEG standard / written for the port | kept |
| `docs/deviations/compare_native_boosted.png` | a cropped screenshot (README names it) | unchanged; not in packages |

### Sound bit-identity

- The engine's envelope values (a scratch program against the new `libswv_snd.a`, table from the retail dol):
  attack factors and sustain limits equal the old literals in all 256 entries; zeros are refused.
- `snd_test api` (offline mix through the nw4r entry points) built from HEAD and from this tree: the three WAV
  files are byte-identical, and so is the report.
- Game captures (battle 2001, `--autostart --autobattle --sequence 2001 --frames 7000`, `SDL_AUDIODRIVER=disk`,
  `--null` on the headless display, no gamepad): the capture is not reproducible run to run even with the same
  binary (the audio thread meets the game frames at a different 1024-sample block), so each 1-s window of one
  capture is matched against the other within ±2 s (1-s windows above a level; median normalised correlation,
  windows that are bit-exact after the shift). Full mix, three old and two new runs: old vs old 0.950 to 1.000
  median (17 to 58 bit-exact of 95), old vs new 0.900 to 1.000 (9 to 58), new vs new 1.000 (40). The shifts are
  whole 1024-sample blocks in every pair. Sound effects only (voices, music, movies at 0; 65 to 68 windows): old
  vs old median 1.000 (23 bit-exact), new vs new 1.000 (29), old vs new 1.000 in all four pairs (23 to 36). No
  difference beyond what two runs of the same binary show.
- Windows flow under Wine (the installed games of the HEAD package and of the new package, sound effects only,
  disk driver set in the prefix, see below): old vs old median 1.000 (21 bit-exact of 70), new vs new 1.000 (25),
  old vs new 1.000 in all four pairs (20 to 33); new Windows vs new Linux 1.000 (21).

### Packages, installations, clean clone

| Test | Result |
|---|---|
| `package.py linux` and `windows` with `--out` / `--work` in the run dir | both pass every content check, the key scan and the new table scan; manifest `assets_sha1=b25a6312…`, `objects_sha256_skip=44,266,633`; Windows: host -> game symbols 36, game objects SHA-256 (without the 3 asset units) `4ea9f1b5…` |
| AppImage, installed from the retail `.wbfs` (CLI, `--common-key-file`) | "10 asset includes written from main.dol (59168 bytes)", 635 units compiled, test run passed; `save_unlock.py --show --tables-from` the installed `sakurawars5`: 197 of 197 pictures known |
| Windows setup program under Wine 11.22 (private prefix), same image | "bit-identical to the tested build (`4ea9f1b5…`)", test run passed; the package of HEAD (`b3d0dd8`) installed beside it reports the **same** object hash, so the other 632 game units are unchanged; `--tables-from swvgame.dll` works |
| where the table is (BE / LE fingerprint) | installed Linux `sakurawars5` and `swvgame.dll`: BE (game objects); old host `sakurawars5.exe` (HEAD package): LE (the platform part carried it); new host `sakurawars5.exe`, new `swv_platform.o`: neither |
| `tools/ci_build.sh linux` from a clone of the port (HEAD + this change; `extern/aurora` cloned at its pinned commit) in an empty folder, `env -i` (PATH, HOME, LANG), decomp from a local clone with the `config.yml` change committed there (`pins.py` of the copy pointed at that commit), undub and downloads local; no network: the copy's `ci_build.sh` passes `--deps-from` with the developer's `build-release-linux` (and SDL's source from `build-release-windows`) | placeholders "10 files, 59168 bytes of zeros", release build and packaging pass in 385 s, reference link ok, every check passes; the AppImage installs from the retail image and its test run passes |
| `installer/tests/selftest.py`, `keyscan.py tree`, `py_compile` of the changed scripts | pass |

Found on the way (not changed here):

- `build-release-linux` has `AURORA_SDL3_PROVIDER=system` in its cache (set before release builds linked SDL 3
  statically; a cache entry is not overwritten), so locally made AppImages link `libSDL3.so.0` dynamically
  (`payload/link.rsp`), unlike the pipeline's (static, 34.6 MB `swv_platform.o` against 26.9 MB). Reconfigure that
  directory with `-DAURORA_SDL3_PROVIDER=vendor -DAURORA_SDL3_LINKAGE=static` (needs SDL's source) before making
  release packages locally.
- Wine drops `SDL_*` variables from the environment of a Windows program (`wine cmd /c set` shows `SWV_TRACE`,
  not `SDL_AUDIODRIVER`), so `SDL_AUDIODRIVER=disk` does nothing there and the game opens the default device. Set
  them in the prefix instead (`wine reg add 'HKCU\Environment' /v SDL_AUDIODRIVER /d disk`), and turn the prefix's
  sound off (`HKCU\Software\Wine\Drivers` `Audio=""`) for headless runs. Incident: before that was known, one
  capture run under Wine (about 20 s of the title and the battle start) and the two installers' 600-frame test runs
  played through the machine's default audio device. Second incident: one `wine reg add` was run without the
  `winemenubuilder.exe=d` override, and Wine rewrote six existing `wine-extension-*.desktop` file associations of
  the user's desktop (and re-exported their icons) to point at the private prefix; the `Exec=` lines were set
  back to the user's own prefix. Every Wine call needs that override.

## Session 27 — outline

Request after the 1.0 release: the border of the movie subtitles should be solid; at 6x with Sharp text it shows
as eight overlapping translucent stamps (darker where they overlap, lumpy rim). That is the game's outline method
(session 17), only made visible by the sharp edges.

- **Tried** (environment switch, first subtitle line of mv1000 at 6x, `--autostart 60`, frame 3000): (1) the eight
  copies opaque: one colour, the rim still shows the eight stamps; (2) opaque and sixteen copies on a circle of the
  same radius: an even border with a round rim. (2) was chosen by the owner, opaque accepted. Not built: a border
  that stays 70 % translucent without overlaps (needs the outline as one shape, in the shader or off screen).
- **Done.** `text_edges` has a third value `solid` ("Sharp, solid outline" in the PC settings, `SWV_TEXT_EDGES=solid`;
  first with Sharp as the default, then, on the owner's word, solid as the default; an ini that says
  `text_edges=sharp` keeps Sharp). `Settings::textEdges` is an int (0 / 1 / 2); the bridge answers
  `swv_gfx_text_outline_solid()`; the change is in the decomp's `GnuTextBuf_DrawText` (`TARGET_PC`), with the
  vertex buffers of `GnuTextBuf_Draw` and `GnuTextParts_Draw` doubled while it is on. Styles with two or more
  copies other than the eight-copy one (style 3, four diagonal copies) only become opaque. Design:
  `docs/gfx_bridge.md`, "Solid outline"; deviation 11.
- **Checked.** 6x crops of the line, Sharp against solid (workspace `subtitle-outline-experiment/`, not in the
  repository). At 3x with the ini value, every frame from 2600 to 3260 of the opening movie: each subtitle line
  appears and disappears within one frame (dark pixels of the band 0 to 35273 and back), so the overlaps a
  translucent fade would show do not occur there. Log: `text edges sharp, solid outline (check: passed)`. Wii
  `main.dol` SHA-1 unchanged (`bcac2ab2…`).
- **Not checked.** Text of the four-copy style or outlined text that fades (none was found on screen in these
  runs); the gallery's movie viewer (same draw); Windows.

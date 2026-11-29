# CRI middleware replacement (`platform/cri`, workstream C)

`swv_cri` is a static library that replaces the CRI middleware linked into the Wii executable
(ADX 9.44 / Sofdec, "Wii build of Oct 28 2009"). It covers ADXT (ADX playback), ADXF (sector file
access and AFS partitions) and Sofdec `mwPly*` (`.sfd` movies). It exports the same C symbols the game
calls, so the game code compiles unchanged against it. Codecs are its own code (ADX, AFS, program-stream
demux), except MPEG-1 video, which comes from vendored [pl_mpeg](https://github.com/phoboslab/pl_mpeg)
(MIT, single header, `third_party/pl_mpeg/pl_mpeg.h`, with a one-line fix marked `swv_cri patch`).

```
platform/cri/
  include/swv/cri.h        host side: disc root, audio pull, server control, hooks
  include/swv/cri_api.h    the game-facing CRI API (C linkage)
  include/swv/cri_codec.h  stand-alone ADX / AFS / SFD decoders, YUV->RGBA (tools, tests)
  src/                     implementation (see "Design"); chunk_repair.cpp: section 3, last item
  third_party/pl_mpeg/     MPEG-1 video decoder
tools/cri_test/            test tool (decodes real disc files)
```

Build (i686, standalone; the top-level project also picks it up via `platform/CMakeLists.txt`):

```
cmake -S platform/cri -B build-cri -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchain-i686-linux.cmake
ninja -C build-cri            # libswv_cri.a + cri_test/cri_test
```

From the top level, `-DSWV_WITH_AURORA=OFF -DSWV_CRI_BUILD_TESTS=ON` also builds the tool. Both
configurations were built and run as 32-bit (i686, clang).

## 1. API surface the game uses

All call sites are in eight files of `src/auto`: `gnk_ms_manager.cpp` (BGM and streamed sound through ADXT),
`text_80375B94.cpp` and `text_80376110.c` (`IzAdx*`: CRI init, AFS partitions),
`text_803750B8.cpp` (`IzAdxFile`: **the game's general disc file reader is built on ADXF**),
`text_8037BF84.cpp` (`IzFileServer`: ROFS volume mounting), `text_803AF7D8.cpp`, `text_803B0DFC.cpp`,
`text_803B1DF0.cpp` and `text_803B0058.cpp` (`MlSfd*`: movies), plus `text_8000E97C.c`,
`text_80010514.cpp` and `text_80381440.c`. The game declares every prototype locally, with `s32` for
handles. It **never reads fields of CRI objects** (ADXT_OBJ, MWPLY_OBJ and the rest stay opaque), and it
references no CRI data symbols, so the replacement keeps none of the CRI struct layouts. The only layouts
that matter are the caller-allocated output structs (`MWS_FRM` 0xA8, `MWSFD_HDRINF` 0x48, `MWSFD_CRPRM`
0x4C, `MWSFD_INIT_PRM` 0x20), and `cri_api.h` mirrors them.

Many CRI functions are still called by address (`fn_XXXXXXXX`). The library exports them under those
names. The table gives the CRI role each one was identified as, from its body in `src/CRI`.

| Area | Functions the game calls | Notes |
|---|---|---|
| Setup | `ADXT_Init`, `ADXT_Finish`, `ADXM_SetCbErr`, `fn_80249794` (ADXWII_SetupDvdFs), `fn_80249700` (ADXM_SetupThrd), `fn_80249608` (ADXM_ShutdownThrd), `fn_8022FEB0` (sets an ADXT global to -1) | `IzAdxInit` / `IzAdxFinish` |
| Server | `fn_80248F7C` (ADXM_ExecMain, once per frame from `IzAdxUpdate`), `fn_80248F78` / `fn_8024D4C4` (wait for vsync), `fn_80248F80` / `fn_80248F84` (SVM lock and unlock around a DVD read) | |
| ROFS | `fn_8028C410` (ROFS_Init), `fn_8028B574` (ROFS_Finish), `fn_80229AA0` / `fn_80229AB8` (add/remove ROFS device), `fn_80229AC4` / `fn_80229B9C` (mount/unmount a volume image), `ROFS_IsExistFile` | Volume images (`DISK%d_IMAGE/layer%d.cvm`) belong to the PS2-style image mode. The Wii disc uses `DISK1/` directories. |
| ADXT | `ADXT_Create(2, work, size)`, `ADXT_StartFnameRange`, `ADXT_StartFnameRangeLp`, `fn_8022FEF4` (ADXT_StartAfs), `ADXT_Stop`, `ADXT_GetStat` (waits for 0/3/5), `ADXT_SetOutVol`, `ADXT_GetOutVol`, `ADXT_SetOutPan` (0 or -128 = auto), `ADXT_Pause`, `ADXT_GetStatPause` | File names are game paths such as `DISK1/SOUND/BGM/BGM001.adx`, built with `"%s/%s"`. `StartFnameRange` is StartFname with the range 0..0xFFFFF sectors. |
| ADXF | `ADXF_Open(fname, dir)`, `ADXF_OpenAfs(ptid, flid)`, `fn_8022B43C` (open finished), `fn_8022BEFC` (ADXF_ReadNw32, sectors), `ADXF_GetStat` (1 stop, 2 reading, 3 end, 4 error), `ADXF_Seek` (sectors), `ADXF_GetFsizeSct`, `ADXF_Close`, `ADXF_LoadPartitionNw(ptid, fname, 0, ptinfo)`, `ADXF_GetPtStat` | Asynchronous: the game issues a read and polls the status each frame. |
| Sofdec setup | `mwPlyInitSfdFx(&{vfreq, ?, 2, 0})`, `mwPlyFinishSfdFx`, `fn_80253774` / `fn_80253784` (SFD_Set/GetCond 0x3D) | `MlSfdSystem` |
| Sofdec create | `mwPlyGetHdrInf(buf, size, &hdr)` (the game reads the head of the file itself), `mwPlyCalcWorkCprmSfd`, `fn_80251710` (set malloc callbacks), `fn_80250A2C` (create), `mwSfdDestroy` | `crprm.mode/max_width/max_height` come from `hdr.mode/width/height` |
| Sofdec play | `mwPlyStartFname`, `mwPlyStartFnameLp`, `mwPlyStartAfs`, `fn_8024DB5C` (StartAfsLp), `fn_80252708` (StartMem), `mwPlyEntryFname` / `mwPlyEntryAfs`, `mwPlySetLpFlg`, `mwPlyStartSeamless`, `mwPlyReleaseSeamless`, `fn_80252AF8` (RequestStop), `fn_80253370` (GetStat: 0 stop, 1 prep, 2 playing, 3 end, 4 error), `mwPlyPause`, `mwPlyGetTime`, `mwPlySetOutVol` (-960..0) | |
| Sofdec audio | `mwPlySetAudioCh`, `mwPlySetVideoCh`, `fn_802551EC` / `fn_80254798` (channel for the AHX / sub-stream audio types), `fn_802536D4(ply, 1.0f)` (input buffering), `fn_80255130` / `fn_802551AC` / `fn_802551E0` (attach/detach AHX, AHX work size 0x2CEA0) | The game chooses ADX, AHX or sub-stream audio per movie. Every movie on the disc has ADX audio. |
| Frames | `mwPlyGetCurFrm`, `mwPlyRelCurFrm`, `mwPlyGetPlayingHdrInf` (reads width/height), `MWSFSFX_SetOutBufSize(ply, width*4, height)`, `fn_80255344(ply, &frm, buf)` | See below |

**How movie frames reach the screen.** CRI does not draw. Every frame, `MlSfdControl_FetchFrame` takes
the current frame (`mwPlyGetCurFrm`), sets the output size, clears its 0x12C000-byte buffer (640x480x4)
and calls `fn_80255344`. On the Wii that is the SFX converter `fn_80249E70`, a paired-single YUV to
**GX_TF_RGBA8 4x4-tile** converter. The game then flushes the buffer and points its texture at it
(`HyTexUnit_SetMemoryRef`, a `HyTexSurface` created with the movie's width and height). The replacement
writes the same GX RGBA8 tile layout (64-byte tiles: 16 A/R pairs, then 16 G/B pairs), so the game's
texture path works unchanged on a GX emulation such as aurora. `swv_cri_set_movie_gx_tiled(0)` switches
the output to linear RGBA8 instead.

**What CRI did on the Wii (not reproduced).** CRI ran its own OS threads (`adxm_vsync_proc`,
`adxm_fs_proc`, `adxm_mwidle_proc`, `adxm_safe_proc`) with priority tricks for locking (`adxm_lock`
raises the caller's priority). Audio went to AX voices through the AXRNA renderer ("AXRNA Ver.1.15"), and
disc access went through the gcCi/mfCi/ROFS devices of CVFS.

## 2. Formats found on the disc

* **ADX** (49 files in `SOUND/{BGM,ADXBGM,ADXARMS}`, plus 6471 entries in the two voice AFS):
  every one is encoding type 3 (standard 4-bit ADPCM), 18-byte blocks (32 samples), version 4,
  flags 0 (**no encryption**), high-pass cutoff 500 Hz.
  BGM is stereo 44100 Hz, and 39 of the 43 files carry header loop points, e.g. BGM003 loops over
  [249888, 10440192). `ADXBGM/open.adx` and `ADXARMS` are stereo 48000 Hz without loops. The voices are
  mono 48000 Hz, except 4 stereo entries and 5 mono entries at 22050 Hz in `vl1.afs`.
  `SOUND/VOICE` is empty.
* **AFS** (`VOICE/vl0.afs` with 3194 entries and `vl1.afs` with 3277): `"AFS\0"`, count, (offset, size)
  pairs with 2 KiB-aligned offsets, then a name table of 0x30-byte records (name, mtime). The names are
  truncated (`000001.a`). Every entry is an ADX file.
* **SFD** (146 files, 3.2 GB): an MPEG-1 program stream. MPEG-1 pack headers; system header; a Sofdec
  header in private stream 2 (0xBF); padding (0xBE). **Video: MPEG-1** (`0xE0`), 640x448 (112 files)
  or 320x448 (34 files), 29.97 fps (one file is 30 fps). **Audio: ADX in `0xC0`**: a complete ADX stream
  (header, blocks, end marker) split across the PES packets, stereo, 48000 Hz (125) or 44100 Hz (13).
  8 movies (`mv2500`-`mv2507`) have no audio. There is no AHX, no alpha channel and no MPEG-2.
  Because the video is MPEG-1, pl_mpeg is enough; libavcodec is not needed.
* One `.brsar` (`SOUND/SE/sakurav.brsar`) belongs to nw4r and is not handled here.

## 3. Design

* **Paths** (`cri_core.cpp`). Game paths are relative to a root set with `swv_cri_set_root`
  (default: `$SWV_DISC_ROOT`, else `.`; the game executable always sets it, from `--data` / `SWV_DATA` /
  `sakurawars5.ini`, so the variable matters only for stand-alone tools). The root is the directory that **contains** `DISK1`, i.e. an
  extracted disc's `DATA/files`. A `dev:` prefix is stripped and `\` becomes `/`. If the exact path
  doesn't exist, a case-insensitive lookup runs. Results are cached.
* **ADX** (`adx.cpp`). Header parser (v3/v4 loop info); block decoder with the CRI prediction
  coefficients derived from the cutoff (`c = (a - sqrt((a+b)(a-b)))/b`, coef1 = 2c·4096, coef2 = -c²·4096).
  Two front ends:
  `AdxDecoder` (random access, used for files, AFS entries and memory, with sample-accurate header loops
  or whole-file loops) and `AdxStreamDecoder` (push, for the audio packets of a movie).
  The public pull API `swv_adx_*` returns int16 at the file's rate.
* **AFS** (`afs.cpp`): table and name table. Entries become `FileRange`s on a shared file.
* **SFD** (`sfd.cpp`). `PsDemux` handles MPEG-1/2 packs and PES with PTS parsing, and resyncs on
  garbage. `SfdStream` feeds the selected video channel into pl_mpeg through its buffer load callback,
  and the selected audio channel into `AdxStreamDecoder`; demuxing for either stream feeds the other.
  BT.601 limited-range YUV is converted to linear RGBA or GX RGBA8 tiles.
* **Mixer** (`mixer.cpp`). Every ADXT handle and every movie owns a `Voice`: a PCM ring at the source rate
  with volume in CRI units (0.1 dB, 0 .. -960), pan per channel (-15..15, -128 = auto) and pause.
  `swv_cri_audio_pull(int16_t* out, int frames)` resamples each voice (4-point cubic) and mixes into
  interleaved stereo int16 at `swv_cri_audio_get_rate()` (48000 by default). The SDL3 backend only has
  to call this from its stream callback; the library itself does not link SDL.
* **ADXT** (`adxt.cpp`). Start opens the source and parses the header, then sets PREP (2). The server
  decodes up to 0.5 s ahead into the voice. After 0.1 s is buffered the voice starts and the state becomes
  PLAYING (3), then DECEND (4) at the end of the data and PLAYEND (5) once the voice has drained. Header
  loop points are honoured by default (`ADXT_SetLpFlg`); the `*Lp` start functions loop the whole file
  when there are no loop points. `ADXT_GetTime` is played samples / rate.
* **ADXF** (`adxf.cpp`). Open is synchronous, and `fn_8022B43C` returns 1 immediately. Reads are queued
  and done by the server in 128 KiB steps; bytes past EOF in the last sector are zeroed. The status is
  atomic, so polling never blocks. `ADXF_LoadPartitionNw` reads the AFS table synchronously and the
  partition is usable on return; `ADXF_GetPtStat` still answers "reading" for the next two polls, because the
  game's voice setup only marks the voices ready when it has seen the partition loading (the gallery's movie
  list waits for that mark; `docs/bringup.md`, session 15). A partition is shared by `ADXF_OpenAfs`, `ADXT_StartAfs` and
  `mwPlyStartAfs`.
* **mwPly** (`mwply.cpp`). The server decodes up to 4 pictures and 1 s of audio ahead. The movie clock
  follows the audio voice (played samples), so A/V sync follows real audio output. When a movie has no
  audio, or its audio is shorter than the video, the clock runs on wall time and re-bases when audio
  resumes. Seamless lists (`mwPlyEntry*` + `StartSeamless`) and loop mode continue on one timeline; each
  entry starts at max(video, audio) length of the previous one, with the audio gap padded with silence.
  `mwPlyGetCurFrm` returns the picture due at the clock and drops late ones. When no picture is due it
  clears only `bufadr` and leaves the other fields as the last picture set them, as the library does
  (`fn_8024BF14` in the decomp's `CRI/text_8024BC74.c`); besides `frmno` (pictures since start) it fills
  `x38` (which file of a seamless list) and `x3C` (picture number within that file). `GnuMovie_Phase2Pre`
  (movie subtitles) reads these every game frame (`docs/bringup.md`, session 17). `fn_80255344` converts
  only the frame currently held. `mwPlyGetTime` returns milliseconds (`tscale` 1000), because the
  game computes `ncount * 1000 / tscale` in 32 bits.
* Work areas passed by the game (`ADXT_Create`, `mwPlyCalcWorkCprmSfd` and `MWSFD_CRPRM.work`) are not
  used. Buffers are allocated internally, and `mwPlyCalcWorkCprmSfd` asks for only 0x40 bytes.
* **Chunk-alignment repair** (`chunk_repair.cpp`, called from `File::open` in `cri_core.cpp`; added for the
  fan undub image, `docs/deviations/README.md` entry 5). A file whose size is not a multiple of 16 and that
  starts with a chunk header is read whole; zero padding is put back behind each GTPA chunk that starts
  aligned and ends unaligned, the sizes and offset tables of the enclosing chunks are adjusted, and the result
  is served from memory if every chunk of it is aligned (log line `[cri] …: chunk alignment repaired`). It
  changes no retail file and no file of an undub image built with the corrected kit. This is the right layer
  because the game reads all its data files through ADXF (section 1).

* **Host additions for the PC settings** (`docs/options.md`; all in `swv/cri.h`):
  `swv_cri_set_overlay_root(dir)`: a second tree that `resolve_path` looks at first (the installed files of the
  other game version); `swv_cri_audio_set_category_gain(cat, gain)` and `swv_cri_adxt_set_category(adxt, cat)`:
  every mixer voice belongs to a volume category (movies: `MOVIE`; an ADXT player: what the game's sound manager
  says it is, `VOICE` or `MUSIC`), whose gain is applied per voice and ramped over 20 ms; at exactly 1.0 the
  voice is mixed by the unchanged code path; `swv_cri_hold_movies(on)`: pauses every movie (clock and sound)
  on top of the game's own pause state, for the time the settings screen holds the game.
  `SWV_CRI_LOG=1` logs each started stream with its category, each AFS partition's host file and each file
  taken from the overlay.

## 4. Threading model

* **One server thread** ("CRI server") does all background work: ADXF reads, ADX decode-ahead, SFD demux
  and MPEG decode. It starts on first use (`ADXT_Init`, `mwPlyInitSfdFx`, `fn_80249700`, or any handle
  creation), runs a pass every 4 ms or as soon as it is woken (start or read requests, audio pulls), and
  is joined by `swv_cri_server_stop()` at process exit. `swv_cri_set_threaded(0)` disables it; then
  `ADXM_ExecMain` (`fn_80248F7C`, called by the game once per frame) or `swv_cri_server_exec()` runs the
  passes. The tests use that mode with a virtual clock (`swv_cri_set_time_func`).
* **Handles** live in registries (one mutex each) as `shared_ptr`. A handle is the object's address, and
  every API call validates it through the registry, so stale or garbage handles are ignored rather than
  dereferenced. Every object has its own mutex. Game threads hold it only for short state changes.
  The server holds it while it decodes that object; to bound this, a pass decodes at most 2 pictures and
  0.5 s of audio per player and 128 KiB per ADXF read.
* Lock order: SVM lock → registry → object → voice → (mixer). The **SVM lock** (`fn_80248F80/84`, a
  recursive mutex) is held by the server for a whole pass, so a game thread that takes it (as
  `GnkDebugHstFileLoad` does) keeps the server out, as on the Wii.
* **Audio thread**: `swv_cri_audio_pull` takes only the mixer lock and each voice's ring lock (both held
  only for copies and mixing, never for I/O or decoding). The server refills the rings.
* Status reads (`ADXT_GetStat`, `ADXF_GetStat`, `mwPlyGetStat`) are atomics and never wait for the
  server.
* **Without an audio backend** (the stand-alone tools; the game pulls through `platform/snd`'s SDL3 stream,
  `docs/sound.md`): if `swv_cri_audio_pull` hasn't been called for 0.25 s, the server drains the
  voices in real time. Sounds still reach PLAYEND and movies still advance, so the game doesn't hang
  waiting for a voice line to finish during bring-up without sound.
* Callbacks: `ADXM_SetCbErr`'s function is called from the thread that hit the error (the server for
  read errors). Nothing else calls back into the game.

## 5. Test results (`tools/cri_test`, i686 build, run on the developer's own disc image)

Outputs went to the session scratchpad, not the repo. Reference decodes are FFmpeg's.

| Test | Result |
|---|---|
| `adx2wav` on **all 49** `.adx` files vs `ffmpeg -i x.adx -f s16le` | **49/49 bit-identical** over the full length (FFmpeg emits the padding samples of the last block; we stop at `total_samples`) |
| ADX from AFS (`vl0.afs` entry 0, mono 48 kHz) | bit-identical to FFmpeg |
| Header survey of all 6471 AFS entries | all ADX type 3 v4, unencrypted |
| Loop seam (BGM003, 240 s rendered, loop end at 236.7 s) | continuous. The jump step is 7 against steps of up to 10 just before it; after the first block the output matches the first pass to within 10 LSB. |
| `afs list` / `extract` | 3194 + 3277 entries with names and mtimes; extraction is byte-exact |
| `sfd` on **all 146** movies: picture count vs FFmpeg packet count | **146/146 equal** (e.g. mv0000: 3090). This needed the pl_mpeg fix: upstream drops the last picture of streams that end in B-pictures. |
| `sfd` audio track vs `ffmpeg -map 0:a` | **138/138 bit-identical** (the 8 others have no audio) |
| Pictures vs FFmpeg rgb24 (PSNR) | 57-67 dB (mv0002 frames 1, 2, 614), about 45 dB mid-stream (mv0000 #1500, mv1015 #2000, mv2200 #300). The decode matches; the differences come from chroma upsampling (nearest, against FFmpeg's interpolation) and the RGB rounding. |
| Decode speed | a full 640x448 movie decodes at about 1.3 ms per picture (mv0002: 615 pictures + audio in 0.8 s) |
| `adxt` (ADXT API → mixer → 48 kHz WAV), BGM050 (8.85 s) | states 3 → 4 at 8.38 s → 5 at 8.86 s; `ADXT_GetTime` ends at 390430/44100. Mixer SNR against an FFmpeg/soxr 48 kHz resample of the same decode: 34.6 dB (the cubic interpolator; see the gaps below). `*Lp` keeps playing past the end. |
| `adxf` (ADXF_Open + 32-sector ReadNw32 polling, threaded) on `firstread.bin` and `mv2504.sfd` | **identical to the host file**; Seek+Read also matches |
| `adxf-afs` (LoadPartitionNw + OpenAfs + read) | partition ready, entry identical to direct extraction |
| `movie` (the game's exact call sequence: GetHdrInf, CalcWork, create, SetAudioCh/VideoCh, StartFname, GetCurFrm at 50 Hz, SetOutBufSize, `fn_80255344` into a 0x12C000 buffer, de-tiled for checking), mv0002 | every one of the 615 pictures shown once, in order; PLAYEND at 20.53 s (audio 20.52 s); de-tiled frames give the same PSNR against FFmpeg as the direct conversion (59.54 / 57.06 dB) |
| `movie` seamless `mv2000,mv2001` | 976 = 391 + 585 pictures; PLAYEND at 32.58 s (13.05 + 19.53) |
| `movie` video-only `mv2504` / 30 fps `mv2200` | 15 / 470 pictures; end at 0.51 s / 15.69 s |
| Threaded mode (`CRI_TEST_THREADED=1`: real server thread, real time) | same results for movie and adxt |
| ASan + UBSan build (i686): movie (seamless, threaded), video-only, adxf-afs, adxt, sfd | no reports |

Example commands (`R` = the directory that contains `DISK1`):

```
cri_test adx2wav $R/DISK1/SOUND/BGM/BGM003.adx out.wav [loop_seconds]
cri_test afs list $R/DISK1/VOICE/vl0.afs 10
cri_test sfd $R/DISK1/MOVIE/mv0002.sfd out 3 [audio_seconds] [first_frame]
cri_test adxt $R DISK1/SOUND/BGM/BGM050.adx out.wav 15 [loop]
cri_test adxf $R DISK1/firstread.bin
cri_test adxf-afs $R DISK1/VOICE/vl1.afs 100 out.adx
cri_test movie $R DISK1/MOVIE/mv2000.sfd,DISK1/MOVIE/mv2001.sfd out 3 60
```

## 6. Remaining gaps and notes for other workstreams

* **Decomp bug to fix (workstream A; fixed since under `TARGET_PC`, as proposed here):** `MlSfdControl_Pause` (`text_803B1DF0.cpp`) is declared with one
  parameter and calls `mwPlyPause(temp)` without the switch argument. On PPC the caller's `r4` passed
  through (`gnk_ms_manager.cpp` calls `MlSfdControl_Pause(h, sw)`); on x86 the argument would be stack
  garbage. Give it `(S803B25D8 *arg0, s32 sw)` and call `mwPlyPause(temp, sw)`. The other local
  prototypes (`s32` for handles, extra or missing `void` parameters such as `fn_80229AA0(s32)`) are
  harmless under cdecl.
* **Texture path (workstream F; done, `docs/gfx_bridge.md` "Textures: invalidation"):** movie frames are GX_TF_RGBA8 tiles in game memory that change every
  frame behind the same texture (`HyTexUnit_SetMemoryRef` + `DCFlushRangeNoSync`). The GX layer has to
  re-upload such textures when the game flushes them (or each frame for this surface).
* **Audio backend (SDL3; done in `platform/snd/src/snd_sdl.cpp`):** call `swv_cri_audio_set_rate(device_rate)` before playback, and then
  `swv_cri_audio_pull` from the stream callback. The resampler is a cubic interpolator (about 35 dB
  against a high-quality resample on 44.1 → 48 kHz BGM). If that is not good enough, open the device at
  44.1 kHz for BGM-heavy scenes or use SDL3's per-stream resampling (a per-voice stream API would be a
  small change).
* ROFS/CVM volume images are not supported (`fn_80229AC4` fails and logs): the Wii disc doesn't use them.
  `ROFS_IsExistFile` checks the host file.
* AHX audio, MPEG-2 video, alpha movies, ADX encryption, ADX types 2/4, 3+ channel ADX and nested AFS
  partitions are not implemented. None of them occurs on this disc.
* Not exercised by the stand-alone tests: `mwPlyStartFnameLp` / `mwPlySetLpFlg(1)` looping, `StartMem`
  sources, pause and resume during movies (implemented, but only seamless, single, video-only and
  threaded playback were tested). The running game has since played movies, BGM and voices through this
  library on Linux (`docs/bringup.md`); which of these three paths it takes was not recorded. Windows: the
  library builds with clang-cl and runs in the game under Wine and on one real Windows PC
  (`docs/windows_build.md`); since session 25 of `docs/bringup.md` its file names are UTF-8, opened through
  `swv/u8path.h` (UTF-16 at the Windows API), so a data folder below a non-ASCII user name works (tested under
  Wine).
* `fn_8022FEB0`'s global and the SFD condition 0x3D are stored and returned but have no effect.
  `ADXT_SetOutBalance`, `ADXT_SetSvrFreq` and similar tuning calls are accepted and ignored.
* `fn_80249608` (ADXM_ShutdownThrd) does not stop the server, because mwPly and ADXF use it too. The host
  calls `swv_cri_server_stop()` at exit.

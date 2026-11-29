# Workstream S: sound (`platform/snd`, `swv_snd`)

Status (2026-11-25): `libswv_snd.a` provides every nw4r::snd and AX/AI/MIX symbol the game references
(45 of 45, checked with `llvm-nm` against `libswv_game.a`), plays the game's sound archive through SDL3, and
mixes the CRI replacement (`swv_cri_audio_pull`) into the same output. Tests: `tools/snd_test` (section 6).

Two changes outside `platform/snd` are needed before the game links against it. They are in A2's area
(section 3).

Later state (2026-11-27): both changes are made (`SWV_GAME_EXCLUDED_TUS` in `cmake/game.cmake`; the three call
sites in the decomp under `TARGET_PC`), and the game plays its sound effects, BGM, voices and movie audio
through this library (`docs/bringup.md`). `SWV_TRACE=audio` prints the output peak level once per second.
On Windows the library builds with clang-cl (`snd_file.cpp` has a `std::filesystem` path), opens a WASAPI
device under Wine and plays on one real Windows PC (`docs/windows_build.md`). Since session 25 of
`docs/bringup.md` the archive is found and opened through `swv/u8path.h` (UTF-8 names, UTF-16 at the Windows API),
so a data folder with non-ASCII characters works (tested under Wine).

## 1. Design

nw4r::snd is **replaced** by a thin wave-sound player, not compiled (option B in platform_spec §5). The
archive (`DISK1/SOUND/SE/sakurav.brsar`) contains only WAVE sounds, so a player for RWSD/RWAR/RWAV with
DSP-ADPCM covers all of it. It exports the same CodeWarrior-mangled names the game calls and keeps the
object sizes the game embeds. Its state lives in host memory behind a pointer stored in the game's object.

```
game code ──(CW-mangled C symbols)──> snd_nw4r.cpp  DvdSoundArchive / SoundArchivePlayer / SoundHeap /
                                                    SoundHandle / BasicSound / SoundSystem / AxManager
                                       snd_ax.cpp   AXInit, AXRegisterCallback, aux return volumes, AI*, MIX*
                                       snd_engine.cpp  sounds (BasicSound state machine), 96 AX voices,
                                                    ADSR envelopes, pan/volume, 48 kHz mixer
                                       snd_format.cpp  big-endian RSAR / RWSD / RWAR / RWAV readers
                                       snd_adpcm.cpp   DSP-ADPCM decoder + loop-aware channel reader
                                       snd_file.cpp    case-insensitive path resolution under swv_data_root()
SDL3 audio thread ── snd_sdl.cpp: swv_snd_mix() + swv_cri_audio_pull() -> SDL_AudioStream (48 kHz S16 stereo)
```

Build: `platform/CMakeLists.txt` now adds `snd` after `cri rvl compat`. Standalone build with the tests:

```
cmake -S platform/snd -B <dir> -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake
ninja -C <dir>          # libswv_snd.a, snd_test/snd_test
```

SDL3: the library links `${AURORA_SDL3_TARGET}` when aurora is part of the build. Otherwise it uses
`find_package(SDL3)`, which finds the system lib32-sdl3, the same library aurora uses on Linux
(`AURORA_SDL3_PROVIDER=system`, `AURORA_SDL3_TARGET=SDL3::SDL3`). There is never a second SDL. The library
also links `swv_cri` (it adds `platform/cri` itself when built standalone).

Platform functions used (from `platform/rvl`, `swv/platform.h`): `swv_data_root`, `swv_irq_post`,
`swv_sched_leave`/`swv_sched_enter`. The test tool provides stand-ins (`tools/snd_test/platform_stubs.cpp`).

## 2. The game's references and the layouts

### 2.1 Symbols

The game references nw4r and the SDK under their **CodeWarrior** names, as C symbols
(`__ct__Q34nw4r3snd18SoundArchivePlayerFv`, ...). No Itanium `_ZN4nw4r` names appear. `swv_snd` defines
them `extern "C"` with those exact names. `swv/snd_nw4r_api.h` declares all of them with their PC
signatures.

| Group | Symbols | Callers |
|---|---|---|
| DvdSoundArchive | ctor, dtor, `Open(const char*)`, `LoadHeader(void*, u32)`, `SoundArchive::IsAvailable` | gnk_ms_manager |
| SoundArchivePlayer | ctor, dtor, `GetRequiredMemSize`, `GetRequiredStrmBufferSize`, `Setup`, `IsLoadedGroup`, `LoadGroup`, `Update`, `SoundStartable::detail_StartSound(handle, id, StartInfo*)` | gnk_ms_manager |
| SoundHeap | ctor, dtor, `Create`, `SaveState`, `LoadState` | gnk_ms_manager |
| SoundHandle / BasicSound | `DetachSound` (10 files), `Stop(int)`, `Pause(bool,int)`, `IsPause`, `SetVolume(float,int)` | gnk_ms_manager, text_801A0478, 8 dtors |
| SoundSystem | `InitSoundSystem(long,long)`, `WaitForResetReady` | gnk_ms_manager, text_800117D0 |
| AxManager | `GetInstance`, `GetOutputMode`, `SetOutputMode`, `SetMasterVolume(float,int)`, `ClearEffect(AuxBus,int)`, `PrepareReset` | gnk_ms_manager, homebutton, text_800067A0, text_800117D0, text_800E15CC |
| AX / AI / MIX | `AIInit`, `AIRegisterDMACallback`, `AXInit`, `AXQuit`, `AXRegisterCallback`, `AX{Get,Set}Aux{A,B,C}ReturnVolume`, `MIXInit`, `MIXUpdateSettings` | gnk_ms_manager, text_800117D0, homebutton |

That is 32 nw4r symbols and 13 SDK ones. The other 71 nw4r and 10 AX names in `unresolved_symbols.txt`
(SeqTrack, FrameHeap, LinkListImpl, DvdLockedFileStream, `AXSetMode`, `AXGetAuxACallback`, ...) are
referenced **only** by the nw4r m2c TUs in `src/auto`, so they disappear once those TUs are dropped
(section 3).

PC calling convention: `this` first, then the integer and pointer arguments, then the floats (the PPC
GPR/FPR split, which is also how the decomp's TARGET_PC definitions are written, e.g.
`SetMasterVolume(AxManager*, int frames, float volume)`). Every C++ `bool` result is returned as a full
`int`, because the game reads the whole register (a `bool` return on i386 only sets AL).

### 2.2 Objects and fields the game touches

| Object | Where | Size | What the game reads or writes | What swv_snd keeps there |
|---|---|---|---|---|
| DvdSoundArchive | GnkMsManager+0x154 | 0x18C | reads **+0x124** (`mFileReader.mHeader.infoSize`, as `GnkMsManager.f278`) to size the LoadHeader buffer | +0 magic, +4 state pointer; +0x108..0x12F the RSAR header fields in native byte order (so +0x124 = INFO size) |
| SoundArchivePlayer | GnkMsManager+0x2E0 | 0xEC | nothing; `SoundStartable` base passed as +0xC (`f2EC`) | +0 and +0xC: magic + state pointer |
| SoundHeap | GnkMsManager+0x3CC | 0x2C | nothing | +0 magic + state pointer; the memory given to `Create` (MemMap region 11, 14 MB) holds the loaded group data, as on the Wii |
| SoundHandle | 4-byte members of many game objects; `GnkMsManager.f418[8]` | 4 | reads the sound pointer (`*handle`; `GnkMsManager_IsSoundFree` tests `*handle == 0`) and passes it to Stop/Pause/IsPause/SetVolume | the `BasicSound` pointer (a `swvsnd::Sound` in a host pool); set to 0 when the sound ends, as nw4r's `DetachGeneralHandle` does |
| AxManager | `GetInstance()` | 0x100 | reads `mMasterVolume` (MoveValue at +0x1C: target +0x20, frame +0x24, counter +0x28) in homebutton.cpp and text_800E15CC.cpp | a real C struct with nw4r's layout (`SwvSndAxManager`, static_asserted); the mixer advances the volume ramps every 3 ms AX frame |
| StartInfo | stack of GnkMsManager_StartSound | 0x18 | `enableFlag = 4` (player priority), `playerPriority` | read |

The A2 vtable change does not matter here. The game never makes virtual calls into these nw4r objects, and
the replacement has no vtables in game memory. Everything game-visible is a POD field or a pointer.
`swv_snd` is i686-only, because it stores host pointers in 4-byte game slots (static_assert).

## 3. Needed outside platform/snd (A2: `cmake/game.cmake`, decomp `pc-port`) — both done since

1. **Drop the nw4r::snd m2c TUs from `swv_game`**: `text_80293760` (AxManager), `text_8029B7C0`,
   `text_8029D120`, `text_8029F370`, `text_802A2530`, `text_802A4370`, `text_802A6A80`, `text_802A6DE0`,
   `text_802A7840`, `text_802AB770`, `text_802AF6C0`, `text_802AFB70`. They define 20 of the symbols above
   (GetInstance/SetMasterVolume/.../DetachSound/detail_StartSound/LoadHeader/...). Left in, the archive's
   own members win or clash. Keep the nw4r **math/ut** TUs (`text_80293270`, `text_8029327C`,
   `text_802932C0`, `text_802932CC`, `text_80293300`, `text_802935B0`). None of them references the
   dropped ones (checked). With these dropped, no symbol of `libswv_snd.a` collides with the rest of the
   game library (checked with llvm-nm).
2. **Three call sites lose an argument on PC** (the PPC passed it through in a register):
   - `GnkMsManager_LoadGroup` (gnk_ms_manager.cpp ~2246): `IsLoadedGroup(arg0 + 0x2E0)` is missing the
     group id. It must be `IsLoadedGroup(arg0 + 0x2E0, arg1)`. As it is, the id comes from stack garbage, so
     groups can be loaded twice or skipped.
   - `GnkMsManager_SetSoundVolumeNow` / `GnkMsManager_SetSoundVolume` (~2314/2322) call
     `SetVolume(sound, frames)` without the volume (f1 on the PPC). Their callers pass it:
     `GnkMsSetSoundVolumeNow(s32 handle, f32 vol)` and `GnkMsSetSoundVolume(s32 handle, s32 frames, f32 vol)`
     (text_801A0478.cpp:633/651). The wrappers in gnk_ms_manager.cpp (~1034/1040) drop it. On PC the chain
     should forward the float, ending in `SetVolume__...Ffi(sound, frames, vol)`.

## 4. Behaviour

### 4.1 Archive and data

- `Open` resolves the game path below `swv_data_root()`. It skips leading `/` and an Izumi device prefix,
  and matches each path component case-insensitively. Then it reads the 0x28-byte RSAR header with host
  file I/O (`fopen`/`fseeko`). This does **not** go through the DVD layer (`platform/rvl/src/dvd.cpp`). The
  archive is one 597 MB file read at random offsets from the loader thread, and plain reads keep it simple.
  Both layers use the same root, so they find the same files.
- `LoadHeader` reads the INFO block into the game's buffer, as nw4r does, and parses it into host tables:
  sounds, players, files and their group positions, groups and their items, and SoundArchivePlayerInfo.
  SYMB (labels) is parsed only by the test tool.
- `LoadGroup(id, heap)` does what nw4r's SoundArchiveLoader does. It allocates the group's file block and
  wave-data block from the SoundHeap (frame-heap rules: 32-byte alignment plus a 32-byte block header) and
  reads both with two reads. File I/O runs outside the engine lock and between `swv_sched_leave/enter`.
  It returns 0 when the heap is full (nothing is left allocated). A file's address is looked up through its
  group positions (first loaded group wins), as `detail_GetFileAddress` does, so
  `START_ERR_NOT_DATA_LOADED` (4) is returned for sounds whose group is not loaded.
- `SaveState`/`LoadState` follow nw4r FrameHeap levels. `SaveState` returns 1, 2, ...; `LoadState(n)` frees
  everything allocated after the n-th save, and `LoadState(0)` clears the heap. Freed ranges are
  invalidated the way nw4r's dispose callbacks do it: group addresses are cleared, and sounds and voices
  that use the data stop at once.

Survey of the archive (`snd_test info`): 13,470 sounds, all WAVE; 1 player (`SE_PLAYER`, 8 playable
sounds, no player heap); 352 files and 355 groups (largest group 5.8 MB; 564 MB of wave data in all). The
SoundArchivePlayerInfo has 64 wave sounds, which sets the size of the sound instance pool. Every RWSD is
version 1.3 without a WAVE block (waves come from the group's RWAR). Every wave is DSP-ADPCM: 1,059 mono and
12,411 stereo; 160 looping; rates 8000 (35), 16000 (1,059), 44100 (11,958) and 48000 (418). 11,956 of the
sounds are 512-sample placeholders; 1,514 hold real audio (206 M samples per channel). All sounds use
volume 96, player priority 64, pan mode 0 (dual) and pan curve 0 (sqrt). The RWSD values are all defaults:
pan 64, pitch 1, main send 127, no fx sends, and ADSR 127/127/127/127. Every sound has a 3D parameter
block, but the game never uses Sound3D. Every channel's data starts at its RWAV's DATA block + 8, as
`WaveFileReader::GetWaveDataAddress` computes it.

### 4.2 Sounds (BasicSound / WsdPlayer behaviour)

`detail_StartSound` follows `SoundArchivePlayer::detail_SetupSoundImpl` and `PrepareWaveSoundImpl`:

- It detaches the handle's previous sound (that sound keeps playing).
- It takes the priority and player from StartInfo when flags 4 and 2 are set, else from the sound info.
- Player check (`detail_CanPlaySound`): it returns LOW_PRIORITY (1) when the player is full and the new
  priority is below the lowest playing one.
- Instance: it allocates from the 64-entry pool. When the pool is full it evicts the lowest-priority,
  oldest sound if that sound's priority is not higher (else NOT_ENOUGH_INSTANCE, 9).
- `detail_AppendSound`: while the player holds `playable` sounds, the lowest-priority, oldest one is shut
  down. On equal priority the new sound wins.
- It reads the RWSD wave sound (subNo, note 0) and its RWAV, sets the initial volume (volume/127), the pan
  mode and curve, and the channel priority, then attaches the handle (`*handle = sound`).
  `StartPrepared`: the voice starts on the next `Update`.

`SoundArchivePlayer::Update` (the game calls it once per frame, twice when pausing) runs
`BasicSound::Update` for every sound. That covers the fade, pause-fade and external volume MoveValues
(units are **game frames**, i.e. Update calls, as in nw4r), starting the voice, the PAUSING → PAUSED and
UNPAUSING → NORMAL transitions, and the end of fade-outs. A sound whose voice has ended (or was stolen) is
shut down: the handle is set to 0 and the sound is removed from its player. Then:

- `Stop(0)` (or stopping a sound that has not started or is paused) shuts it down at once. `Stop(n)` fades
  over n×(current fade volume) frames.
- `Pause(1, n)` fades to 0 over at least 1 frame and then pauses the voice. `Pause(0, n)` resumes. This
  supports the game's pattern of starting a sound and calling `Pause(1, 0)` before the next Update
  (text_801A0478.cpp:568). The voice starts paused and silent.
- `SetVolume(v, frames)` sets the external volume ramp.
- A shut-down sound's voice goes into the envelope release (release 127, so it ends within one AX frame)
  and no longer counts for the player, as nw4r's `Channel::Release` does.

### 4.3 Voices and mixing

- At most **96 AX voices** (a stereo wave takes 2). When they are all in use, the lowest-priority, oldest
  voice with priority ≤ the new one is stolen; released voices drop to priority 1 (nw4r `PRIORITY_RELEASE`).
- Every **3 ms AX frame** (144 output samples) the mixer advances the AxManager MoveValues (master, main
  out, reset and aux fades; `SetMasterVolume(ms)` counts `(ms + 2) / 3` frames, as nw4r does) and each
  voice's EnvGenerator (nw4r's ADSR, with the game's attack and sustain tables, Update(3); see "Envelope tables"
  below). It then
  computes new target gains, which are ramped linearly over the frame, as AX does:
  `gain = initVolume × extVolume × fade × pauseFade × env(dB→ratio) × master × resetVolume × mainOut ×
  clamp(1 + mainSend)`, times the pan ratio.
- Pan follows nw4r `Voice::CalcMixParam`. Mono waves use the sound pan; stereo waves in dual mode put
  channel 0 at −1 + pan and channel 1 at +1 + pan; balance mode is supported too. The curves are sqrt,
  sin/cos and linear with the 0 dB and clamp variants. The raw tables were checked against the game's
  .rodata: sqrt(1−u), cos(u·π/2), 1−u, so a centred mono sound gets 0.707 on each side. Output mode 3
  (mono) mixes L and R to (L + R)/2 on both sides. Modes 1 and 2 (surround, DPL2) are mixed as stereo.
- Resampling to 48 kHz uses a **16-tap Lanczos (a = 8) interpolator** with 1024 phases. It is exact at 1:1
  (48 kHz waves come out unchanged) and about 43 dB from an ideal polyphase resampler on a 16 kHz voice.
  Every wave in the archive is at or below 48 kHz and the pitch is always 1, so the mixer never decimates.
- Not implemented, because the archive and the game don't use them: aux effects (every fx send is 0; the
  game only calls `ClearEffect`, which runs the AxManager fade state), LPF/biquad, the remote speaker,
  Sound3D, sequences and streams (`START_ERR_INVALID_SOUNDID` for non-WAVE types), and player heaps.

### Envelope tables

nw4r's EnvGenerator uses two 128-entry tables of the game's program (main.dol `.rodata`, decomp
`src/auto/text_8029B7C0.c`, one of the 12 nw4r::snd units the port replaces). Neither is in this repository:

- **Sustain** (s16, tenths of a dB, 0x803D5310): computed by `snd_engine.cpp` at start-up. The sustain level is
  an amplitude i/127 and the table its square in dB, `round(400 × log10(i / 127))` for i = 2..127; for i = 0 and 1
  (where that would be −∞ and −84.1 dB) the table holds −723 and −722. This reproduces all 128 values of the dol (checked
  against the retail `main.dol`; every value is at least 0.003 away from a rounding boundary, so the C library's
  `log10` cannot change a result).
- **Attack** (f32, a factor per millisecond, 0x803D5410): not a formula over the whole range. Entries 0..108 are
  `((255 − i) / 256)^(1/5)` to within one float step (37 of them differ in the last bit from that formula in
  float), and entries 109..126 follow a tuned curve, so the table is taken from the player's disc: it is the tenth asset include (`assets/lbl_803D5410.inc`, the decomp's `config.yml` `extract:` list),
  which dtk writes in a developer checkout and `swv-install` writes from the player's `main.dol`
  (`docs/installer.md`). `platform/compat/src/swv_snd_tables.c`, a unit of the game objects, defines it as
  `swv_snd_attack_table_be` (512 bytes as in the dol); `src/main/main.cpp` passes it to
  `swv_snd_set_attack_table()` before anything else starts. That function converts the big-endian floats and
  checks the shape (0 < factor < 1 and falling for 0..126, 0 at 127). A build made with placeholder asset
  includes (zeros) fails that check and stops at start with a message; a sound started without the table stops
  the program (`FATAL: the envelope attack table was not set`). On Windows the host takes the symbol from
  `swvgame.dll` through the import table like the other game symbols it uses (`docs/installer.md`).
  `snd_test api` and `snd_test play` read the table from the dol named by `SWV_MAIN_DOL`.

The prebuilt platform part (Linux `swv_platform.o`, Windows `sakurawars5.exe`) therefore holds neither table;
`installer/package.py` scans every artifact for the attack table in both byte orders (SHA-256 fingerprints of its
first 16 bytes, `SND_TABLE_SHA256_16`). Checked in session 26 ("tables", `docs/bringup.md`): the engine's
envelope values equal the old built-in literals in all 256 entries, and `snd_test api` writes byte-identical
files before and after the change.

### 4.4 AX / AI / MIX

`AXInit`/`AXQuit` set a flag. `AXRegisterCallback` and `AIRegisterDMACallback` store the callback and
return the previous one. The aux return volumes are stored and read back (default 0x8000), which is all
the HBM save/restore needs. `MIXInit`/`MIXUpdateSettings` do nothing. The callback the game registers
(`GnkMsUpdateMixSettings`, which only calls `MIXUpdateSettings`) is delivered through `swv_irq_post` with
at most one post outstanding: one call per mix pass of the audio thread (about every 21 ms with SDL's
1024-frame buffer) instead of every 3 ms. `PrepareReset` fades the reset volume to 0 in 3 AX frames.
`WaitForResetReady` waits up to 50 ms for that fade (it returns at once when no audio device is running).

### 4.5 Output, threads, locks

- `swv_audio_init()` opens the default playback device as an `SDL_AudioStream` (48 kHz, S16, stereo) and
  calls `swv_cri_audio_set_rate(48000)`. The stream callback renders in chunks of up to 1024 frames:
  `swv_snd_mix` (nw4r voices) plus `swv_cri_audio_pull` (ADX and movie audio), summed and clamped. If the
  device cannot be opened, it logs and returns −1, and the game runs without sound.
- **Idle drain**: if nothing has called `swv_snd_mix` for 0.25 s (no audio device), `Update` renders the
  elapsed wall-clock time (at most 0.5 s per call) into a scratch buffer. Sounds still end, handles clear
  and master-volume fades finish, so the game cannot wait forever on a sound during bring-up. The CRI
  library has the same rule.
- One recursive engine mutex protects the sounds, voices, heaps and AxManager writes. The audio thread
  holds it for one mix pass. It is never held across file I/O, `swv_sched_leave/enter`, or
  `swv_irq_post` (the AX callback is posted after the lock is released, so the IRQ lock is never taken
  inside it). Game memory (the handles) is written only from game threads (Update, StartSound, Stop,
  LoadState, DetachSound). The audio thread only touches host-side state.
- Logging: lines start with `[snd]` on stderr. `SWV_SND_LOG=0` silences them, and
  `swv_snd_set_log_func` redirects them.

### 4.6 Host volumes (PC settings)

`swv_snd_set_gain(g)` scales the nw4r mix (the "Sound effects" setting) and `swv_audio_set_master_gain(g)` the
sum of the nw4r and CRI parts in the SDL callback ("Master"); both ramp over 20 ms and do nothing at all while
they are exactly 1.0, so the default output is unchanged (`docs/options.md`, "B.3 Volume"; the voice, music
and movie gains are in the CRI mixer, `docs/cri.md`).

## 5. DSP-ADPCM decoder

`snd_adpcm.cpp`, written for this port: 8-byte frames (predictor/scale byte, 14 nibbles, high nibble
first), `s = clamp16((nibble·2^scale·2048 + 0x400 + c1·h1 + c2·h2) >> 11)`. At the loop end it jumps to
loopStart with the RWAV's loop context (loop_yn1/yn2), as the DSP does for non-stream voices. DSP nibble
addresses are converted to samples like `AxVoice::GetSampleByDspAddress` (`addr/16·14 + addr%16 − 2`,
end = GetSample(loopEnd) + 1). PCM8 and PCM16 (big-endian) are handled as well, but the archive has none.

## 6. Verification

Run on the developer's own disc image (`R = .../SakuraWarsVWii/DATA/files`). Outputs went to the session scratchpad, never
the repo.

| Test | Result |
|---|---|
| `snd_test info`: parse all 13,470 sounds (RSAR → group → RWSD → RWAR → RWAV) | 13,470/13,470 parsed; channel data at DATA+8 for 13,470/13,470; all wave data inside the group's RWAR |
| `snd_test decode` against **FFmpeg** (`brstm` demuxer + `adpcm_thp`; each wave's raw ADPCM, coefficients and history are wrapped in a 1-block BRSTM) on all 1,514 real sounds plus sound 0 (456 stereo, 160 looping, 206 M samples per channel) | **1,515/1,515 bit-identical** with the rounding term off. FFmpeg's THP decoder truncates (`>> 11` without +0x400), so this proves frame layout, nibble order, predictor and scale selection, coefficients, history and channel handling |
| Rounding: which variant matches the encoder | the encoder's loop contexts (loop_yn1/yn2 = its own decode at loopStart−1/−2) are reproduced by the **rounding** decoder for **118/118** looping waves with loopStart ≥ 2, and by the truncating one for 6/118. +0x400 is therefore what the data was encoded for (and is what Dolphin, vgmstream and Nintendo's DSPADPCM tool do). The rounding decode drifts from FFmpeg's by up to 7,591 LSB, which is FFmpeg's error |
| Loops | 160/160: the second pass after the loop jump equals the first pass sample for sample |
| All 13,470 sounds against FFmpeg (`decode R OUT 13470`) | **13,470/13,470 bit-identical** (truncating mode), 12,411 stereo, 212 M samples per channel |
| `snd_test api`: the GnkMsManager call sequence (ctor order, Open → +0x278 = INFO size → LoadHeader → Setup → heap Create → SaveState → LoadGroup → StartSound → Update/mix at 60 Hz → dtors) | 38 checks pass: NOT_DATA_LOADED before LoadGroup; the handle is set, then cleared when the sound ends (frame 157 for a 156-frame sound); `Pause(1,0)` right after the start gives silence and keeps the handle; resume is audible; `SetVolume(0.5, 0)` halves the fitted gain (0.2671 against 0.2673); `Stop(30)` clears the handle after 30 frames; player limit 8 (10 starts leave 8 alive and evict the 2 oldest; a lower priority gets LOW_PRIORITY); DetachSound keeps sounds playing; `SetMasterVolume(300 ms, 0)` gives frame = 100 and silence after 20 frames; output mode; aux volumes; `LoadState(1)` unloads the group and stops every sound and voice |
| Level and resampling | a 48 kHz stereo sound (3151) comes out as decode × 96/127 on the left with **0 LSB** error over 378k samples. A 16 kHz mono sound (11) gives a fitted gain of 0.5343 against the expected 0.5345 (96/127 × 0.707 sqrt pan) and 24 to 28 dB SNR against FFmpeg/soxr. That gap is filter shape: against scipy's polyphase resampler it is 43 dB, and with the interpolation modelled exactly it is 82 dB |
| **SDL3 playback** (`snd_test play R 11 3151 14`) on the real device, with `swv_cri_audio_pull` mixed in | PipeWire, a USB audio interface, 48000 Hz, 1024-frame buffer: 138,240 / 205,824 / 204,800 frames in 2.88 / 4.28 / 4.27 s (48,013 to 48,042 Hz effective, i.e. real time); 536 callbacks |
| ASan + UBSan (i686) on api, decode and play | clean (after removing a left shift of a negative nibble) |

Commands (`R` is the directory that contains `DISK1`; `OUT` is a scratch directory):

```
snd_test info   R                 # summary and survey
snd_test list   R [first [count]] # sound table
snd_test decode R OUT 1500        # 1500 evenly spaced sounds, or a comma-separated id list
snd_test api    R OUT             # nw4r API sequence, writes OUT/api_*.wav (needs SWV_MAIN_DOL)
snd_test play   R 11 3151 14      # plays on the default device (needs SWV_MAIN_DOL)
```

## 7. Open problems

1. **The A2 items in section 3** (drop the 12 TUs, fix IsLoadedGroup and the SetVolume float). The game does
   not link correctly without them. Done since.
2. Not tested inside the game at the time of writing (G); it runs in the game now. Watch the log for `LoadGroup ... sound heap full`, which would mean the
   heap accounting differs from nw4r's, and for `StartSound(...)` errors.
3. The AX callback runs at the audio-callback rate (about 21 ms), not every 3 ms. The game's callback only calls
   MIXUpdateSettings, so this is harmless; anything else registered later would see the same cadence.
4. Surround/DPL2 output modes are mixed as stereo. The game switches DPL2 to stereo anyway.
5. Windows (H): `snd_file.cpp` used `dirent`/`strcasecmp`/`fseeko` only. It has an `_WIN32` path now
   (`std::filesystem`, `_stricmp`) and builds with clang-cl (`docs/windows_build.md`); file names go through
   `swv/u8path.h` since session 25.
6. Latency: SDL picks the device buffer (1024 frames ≈ 21 ms here) plus up to one game frame before a
   started sound is heard (nw4r starts voices on the next Update as well).

# The save file (`savefile.dat`)

What the game keeps in its save folder, how the file is put together, which flags of its "system" part open
what in "The Free & Easy Day in N.Y.", and what `tools/save_unlock.py` changes. Everything here was read from
the decompilation (file names below are its `src/auto/` files) and checked against real files: saves written by
this port and a Wii save from Dolphin's NAND folder decode with the same layout and pass every checksum.

The save folder (`--save DIR`, default `~/.local/share/SakuraWarsV/save` on Linux, `%APPDATA%\SakuraWarsV\save`
on Windows; [rvl_platform.md](rvl_platform.md), "NAND"; [options.md](options.md), "Where the game keeps things") holds two files: `banner.bin` (the Wii save banner, not
read back by the game) and `savefile.dat`, 0x53100 bytes, always rewritten as a whole.

**The PC file is not the Wii file.** The layout is the same, but every value the game stores as a number
(header words, flag values, slot headers) is in the byte order of the machine: big-endian on the Wii,
little-endian in this port. The chunk headers are little-endian on both. A Wii `savefile.dat` copied into the
PC save folder is rejected (version word), and the other way round.

## 1. Scrambling

The first four bytes are plain (`u16` version 27, `u16` 6). Byte 4 is a key byte, chosen at random at every
save; bytes 5..0x530FF are scrambled with it (`GnkEncrypt` / `GnkDecrypt`, `text_8000D868.cpp`):

```
encrypt (n = 0x530FB bytes p[0..n-1] starting at file offset 5, key k = byte 4):
    for i = 1 .. n-1:  p[i] = p[i] + k + (i & 0xFF) + p[i-1]      (mod 256, p[i-1] already updated)
    for i = 0 .. n-1:  p[i] = T[i % 3][p[i]]
decrypt: the inverse table first, then the sums undone from the end
```

`T` is `GnkEncryptTable`, three permutations of 0..255 (0x300 bytes, followed in the game by the inverse
tables). The tables are game data: `save_unlock.py` reads them at run time from the game executable, a Wii
`main.dol` or the decompilation's source, and has no copy.

## 2. Layout (after unscrambling)

| Offset | Size | Content |
|---|---|---|
| 0x00000 | 2+2 | version 27, 6 (`SysSaveBuildGameFile`, `text_8000B5C4.c`) |
| 0x00004 | 8 | random bytes (byte 4 = the scrambling key) |
| 0x0000C | 4 | checksum: the sum of the 0x530F0 bytes from 0x10 on, as unsigned bytes (`SysSaveCalcChecksum`) |
| 0x00010 | 2 (+2) | system part version, 1 |
| 0x00014 | 0x10 | random bytes |
| 0x00024 | 0xD3A0 | **system data**: chunk `ASVS` (section 3); the unused rest is filler |
| 0x0D3C4 | 48 x 0x11CC | **save slots** (section 4) |
| 0x42A04 | 0x106F0 | **suspend data** ("Discontinue" / Continue) |
| 0x530F4 | 1 | slot saved last |
| 0x530F5 | 11 | filler up to 0x53100 |

Filler is whatever the buffer held (`SysHeapAllocRandom` fills it with one random byte value); it is part of
the checksum.

The game accepts a file when (`SysMemCardCheckGameFile`): the version is 27, the checksum matches, the system
chunk is `ASVS` and its flag stores verify, every used slot holds an `ASVG` chunk whose flag store verifies,
and the suspend data, if used, verifies. A file that fails is reported as damaged.

### Chunks

A chunk is `{4 tag bytes, u32 body size, u32 header size (0x10), u32 0}`, the two sizes little-endian on both
platforms (`GnuChunk`). Chunks are nested: the body starts `header size` bytes after the tag.

## 3. The system data (`ASVS`)

Written by `AdvSuspend_SaveSystem` (`text_80213264.c`), read by `AdvSuspend_LoadSystem`:

```
ASVS
  SPER                      script flags (ScrFlag_Save, text_800A2FC0.c)
    SFLG                    the flag stores (ScrFlagStore_Save, text_8009AFF8.c)
      {s32 dir offset 0x10, s32 stores 2, s32 offset of the string list, s32 strings}
      2 x {s32 offset of the GCAR chunk, s32 store id, s32 values, s32 0}
      GCAR  store 0: 256 values   "system flags", s[0]..s[255] below
      GCAR  store 3:  64 values   message window defaults and option values
      string list (flag values that are strings; none in practice)
    SMMK                    read marks: one record per script that was loaded
  APIC                      the photo album (Cameratron photos), section 6
```

Offsets in the `SFLG` body are relative to its start. The game has five flag stores (`ScrFlag_Setup` in
`text_80200D74.cpp`: 0 system 256, 1 game 256, 2 and 4 temporary, 3 defaults 64); the system data holds 0 and 3,
a save slot holds 1, the suspend data 1, 4 and 2.

### A flag store (`GCAR`, `CipherStore_Save`, `text_800A8DE0.c`)

After the chunk header: `s32 store id, s32 count, u32 key, u32 sum`, then `count` values of 8 bytes:

```
u32 stored      value + mask(key, salt)   (mod 2^32)
u16 type        0xE6CD integer, 0xEFE8 float (the value is the float's bit pattern), 0x59EF raw
u16 salt        random per value, fixed when the store is created
```

`sum` is the sum of the `count` stored words (mod 2^32); the game refuses the store if it does not match
("save data changed by illigal access"), unless the stored sum is 0. The mask:

```
seed = key + (salt | salt << 16)
a = seed * 37 + 24414;   b = a * 37 + 24414        (mod 2^32)
mask = (F(a) & 0xFFFF0000) | (F(b) >> 16)
F(x) = x rounded to a 32-bit float and back to an integer (0xFFFFFFFF if the float is 2^32)
```

The key is a random number of the session that wrote the file; at load every value is re-keyed to the running
game's key (`CipherValue_Rekey`). To change a value, keep its salt and the store's key, store
`value + mask` with type 0xE6CD and correct `sum`.

### Read marks (`SMMK`, `ScrMesMark_*`, `text_80098F00.c`)

Records of `{char name[0x18], u32 script id, s32 messages, s32 record size, bitmap}`, one bit per message of
that script that was shown; the list ends at a record of size 0. Used only to let read text be skipped. Nothing
in the gallery depends on it. `save_unlock.py --show` lists the records, `--marks` also the message numbers.

- **The list in memory.** `AdvInit` gives `ScrMesMark` a fixed work area (`SysReservedGetAddr(0)`, 0x5000
  bytes; "Message Mark Full!!" when a new record would not fit). The list lives there for the whole session and
  is never cleared by a scene, a battle or a New Game; only reading the system data replaces it.
- **A record per script.** Whenever a script file is loaded (`ScrSystem_AddBinary`: story `sNNNN.msx`, battle
  event `slg_ev_*.msb`, `longest.msx`, ...) `ScrMesMark_Add` appends a record for it unless one with that name
  exists: the name (at most 23 characters), the script's signature, its message count, the size
  `((count + 7) / 8 + 0x27) & ~3`, the bitmap all 0 ("Message Mark Add." / `USE` / `WORK` in the log). A record
  whose name matches but whose signature does not (a changed script) is removed ("Script Changed! Message Mark
  Erased."). Records are in the order the scripts were first loaded.
- **A mark per message.** `AdvMessage_CmdPrint` (`text_80205688.cpp`) handles one message of a script. When it
  starts it looks up the message's bit (`ScrFlag_GetMesMark`) and stores it as option value 0x12 ("this text has
  been read"); when the message is finished (state 41, also when it was skipped) it sets the bit
  (`ScrFlag_SetMesMark`): bit `n & 7` of byte `n >> 3` of the bitmap for message `n`. Bytes, so the order is the
  same on both machines; the record's three numbers are in host byte order like everything else.
- **Saved and loaded with the system data only.** Every write of `savefile.dat` (a save, the suspend, the
  file's creation) writes the whole list as it is in memory (`ScrFlag_SaveSystem`: descriptor with the mark flag
  set; the save slots and the suspend data do not carry marks). Reading the system data at start-up
  (`AdvSuspend_LoadSystem`) replaces the list with the saved one. Messages shown after the last write are lost
  if the game is left without saving, as on the Wii.
- **Skip.** `MrsIsSkip` (`text_8008F6C4.c`) uses the option "message skip" (option value 3, default 4) only
  when the game has been cleared (`s[16] > 0`): 1 skips read text by itself, 2 all text, 4 read text while the
  skip button is held, 5 all text while it is held; 0, 3, 6 and an uncleared game never skip. "Read" is the
  value 0x12 above, so only messages whose bit is set are skipped by 1 and 4.
  `AdvSequence_Phase2Pre` sets value 0x12 to 1 at the start of every story sequence of a cleared game, but each
  numbered message overwrites it with its own bit, so that default only reaches text printed without a message
  number.

Checked on PC (session 15 "read"): a New Game played to the first intermission marks exactly the messages
shown (`s0101.msx` 133 of 278 with the autoplay's choices; a Dolphin run of the Wii game with other choices,
132); a save → restart → Load Game → next part → save keeps them and adds `s0102.msx`. A game started with the
dev option `--sequence 2001` loads `s0101.msx` before it jumps (a record with no bit set) and never loads
`s0102`/`s0103`; its saves have no marks for those scenes.

## 4. A save slot

`{u16 1, u8 used, u8 episode, s8 icon, u8 flag, s32 play time in seconds}`, then at +0xC an `ASVG` chunk of at
most 0x11C0 bytes (`SysSavePlayFile`, `AdvSuspend_SaveGame`): `SPER` > `SFLG` with flag store 1 (the 256 game
flags `g[]`: trust, story position, chosen partner, ...), then `APIC` with photo list 2. The suspend record is
`{u16 0x11, u8 used, s8 episode, s8 type, u8 kind, s32 play time, s32 sequence}` and 0x106E0 bytes of state.
`save_unlock.py` reads only the slot headers and writes none of this.

## 5. System flags: what "cleared" and the gallery are made of

`s[n]` is value n of store 0. Flags are set by the game's scripts (`MARS/SCRIPT/*.msX`; `Or(s[n], mask)`) and
by a few places in the code; "who sets it" names the script function or C function.

### Clearing the game

There is one ending script, `s0803.msX`. After the ending movie and the credits its `main` does, with `g[16]`
the partner chosen in episode 7 (3..7; anything else counts as Gemini):

```
s[16] = 1
s[17] |= bit of the partner
if g[114] == 1: s[17] |= 0x40      if g[130] == 1: s[17] |= 0x80      if g[146] == 1: s[17] |= 0x100
if g[17] > s[20]: s[20] = g[17]
if (s[17] & 0x3F) == 0x3F: GrandEnding(); s[19] = 1
AfterEnding()                       -> SysAfterEnding (text_800D4234.cpp): s[184] = 1, offers to keep
                                       "clear data", saves the system data
```

| `s[17]` bit | Recorded for | Opens |
|---|---|---|
| 0 | ending with Gemini | ending movie 1018 and movie 9; Gemini's pictures; Gemini as photo partner |
| 1 | ending with Cheiron | movies 1019, 10; her pictures; photo partner |
| 2 | ending with Rosita | movies 1020, 11; ... |
| 3 | ending with Diana | movies 1021, 12; ... |
| 4 | ending with Subaru | movies 1022, 13; ... |
| 5 | ending with Ratchet | movies 1023, 14; ... |
| 6 | Ratchet's free-time event of episode 8 seen (`g[114]`) | Ratchet as photo partner (bit 5 does too) |
| 7 | Cherry's event of episode 8 seen (`g[130]`) | Cherry as photo partner |
| 8 | Anri's event of episode 8 seen (`g[146]`) | Anri as photo partner |

So the game has six endings. The main menu shows the heroine of every recorded ending around its
entries (`SysMainMenu`, bits 0..5).

| Flag | Meaning | Set by |
|---|---|---|
| `s[0]` | "clear data" kept: New Game then asks whether to start with it | `SysSaveClearData` (with `s[144..159]`: episode, highest trust of five heroines, ten pair values) |
| `s[16]` | the game was cleared. Free & Easy Day becomes the full day; movies and read scenes can be skipped | `s0803:main` |
| `s[17]` | table above | `s0803:main` |
| `s[19]` | all six endings seen | `s0803:main` |
| `s[20]` | highest episode value of a play-through at its end | `s0803:main`, `SysSetMaxEpisode` |
| `s[56]` | a story block was started (Free & Easy Day without it only offers the password screen) | `SetBlock` (scripts) |
| `s[184]` | the notice after the first ending was shown | `SysAfterEnding_ctor` |

### The Free & Easy Day (`longest.msX`, game sequence 1100)

The main menu entry is always there. The script picks one of three forms: not played at all (`s[56] == 0`):
password screen, bromides, leave; played but not cleared: the room with "Go to Romando" (password screen),
"Browse photos" (bromides), "Go to sleep"; cleared (`s[16] == 1`): a visit by Cherry and Anri, then the room with
"Go to Romando" / "Go to the theater" / "Go to sleep", and the theater on the free-movement map:

| Place | What | Viewer (`SetupExtra`) | Locks |
|---|---|---|---|
| Drink Bar | photo outing; "Browse the photo album" | photo album (1) | partners by `s[17]`; the album entry needs `s[100]` (set when a photo was put in) |
| floor 5 | "Browse photos" | bromides (2) | per bromide, below |
| floor 5 | the quiz | - | 10 right answers give bromide bit 13 and `s[55]` |
| floor 5 | "Listen to music" | sound (3): 36 pieces | none |
| floor 6 | "View the movies" / "View the photos" | movies (4, 0): 40 entries; pictures "other" (0, 1): 50 | movies: 12 by `s[17]`; pictures per picture |
| Rooftop Garden | six spots, one per heroine | pictures (0, 2..7): 30, 25, 23, 23, 24, 22 | the spot needs her `s[17]` bit (0..5); then per picture |
| floor 6 | costume change | - | `s[54]` |
| floor 6 | "View your Super Attacks" | attacks (4, 1): 26 entries | 7 by `s[50]` |

**Event pictures.** A picture with id N (3000..4999) is "seen" when bit `(N-3000) % 32` of
`s[192 + (N-3000) / 32]` is set. The loader sets it whenever such a picture is loaded (`MrsGrSetEbgSeen`,
`text_80076DB4.cpp`); nothing else is needed. The seven lists (197 entries, 194 different ids) are in
`text_800E57D4.cpp` and, as ids, in `save_unlock.py`.

**Movies** (`LdMovieViewer`, `text_800E6A88.cpp`). No movie is registered when it is played. 28 of the 40
entries are always open; entries 16-21 (ending movies 1018..1023) and 35-40 (movies 9..14) need `s[17]` bit
0..5. Super Attack list: 19 always open; 2340, 2360, 2380, 2400, 2420, 2440 need `s[50]` bits 2..7 and 2450
bit 1, set by the battle code when that joint attack is used (`fn_801C12AC`, `text_801BE824.cpp`).

**Bromides** (`LdBromideViewer`, `text_800E22D4.cpp`; 59 pictures on 8 pages). `s[51]` bits 0..28: the 29
bromides of the story (bits 0..6 the theater shop, 7..12 one event per episode, 13 the quiz, 14..22 the
"Imperial" set, 23..28 the "Chat Noir" set; `SetBromide(mask)` in the scripts). `s[52]` bits 0..29: thirty
bromides that only a password gives. Pages 3-6 appear when any `s[52]` bit is set, page 7 when `s[32]`, page 8
when `s[34]`.

**Passwords** (`LdPot*`; "Go to Romando"). A 12-symbol code carries a bromide number (1..30, or 31 = all), six
ringtone bits and four single flags; a correct one sets, through the script: `s[52]` bits, `s[36]` (ringtones,
bits 0..5), `s[32]` (Imperial photos on sale; bromide page 7), `s[34]` (Chat Noir photos on sale; page 8),
`s[33]` (an "Episode 0" flag), `s[54]` (the costume event). The 16-symbol code the screen issues encodes
`s[17]`, `s[20] >= 9`, `s[56]`; the game itself never reads one back. Code: bit fields (layouts in
`text_800EC200.cpp`), one checksum byte (the folded byte sum is 0xFF), the bytes as a decimal number, each
digit d shown as symbol `(d+1)^7 mod 11`.

Other flags the Free & Easy Day writes (`s[64..99]`: visit counters and "already announced" marks, `s[38]`,
`s[39]`, `s[57]`) only choose between first-time and repeat dialogue.

## 6. The photo album (`APIC`)

`{u32 table size, u32 count, u8 slot[count]}` and one `GHSL` chunk per photo, at most 0x400 bytes each
(`AdvCameraPicture_SaveFilm`, `text_801D2668.cpp`). A photo is a description of the scene (camera, poses), not
a picture; the game draws it again. The system data holds the album (40 photos), a slot the 3 photos of the
story. Photos get into the album on a photo outing of the cleared Free & Easy Day. They cannot be made from
flags, so `save_unlock.py` leaves the album as it is.

## 7. `tools/save_unlock.py`

A testing aid: it was written to reach the gallery viewers of the Free & Easy Day (which open only after the
game has been finished) to test the port's movie and picture viewers. It edits your own save file, keeps a
backup, and contains nothing of the game: the scrambling tables and the event picture lists of the seven galleries
(the table `lbl_803BB5B8` of `text_800E57D4.cpp`, 197 picture ids) are read at run time from your game program
(`sakurawars5`, `swvgame.dll`), `main.dol` or the decompilation (section 1).

```
tools/save_unlock.py SAVEDIR --show                      what the save holds (flags, slots, read marks per script)
tools/save_unlock.py SAVEDIR --marks                     the same, with the numbers of the read messages
tools/save_unlock.py SAVEDIR --all [--dry-run]           everything below
tools/save_unlock.py SAVEDIR --routes all|NAME,...  --cg  --movies  --bromides  --extras
```

SAVEDIR is the folder with `savefile.dat`: by default `~/.local/share/SakuraWarsV/save` on Linux,
`%APPDATA%\SakuraWarsV\save` on Windows (e.g. `tools/save_unlock.py ~/.local/share/SakuraWarsV/save --show`).

| Option | Flags set (only bits that are missing; a value is never lowered) |
|---|---|
| `--routes` | `s[17]` bits of the named endings / events (`all`: 0x1FF); `s[16] = 1`; `s[56] = 1`; `s[184] = 1`; `s[20]` at least 8; `s[19] = 1` when all six endings are then recorded |
| `--cg` | the 194 picture bits in `s[192..202]`, `s[224]`, `s[226]`, `s[227]` |
| `--movies` | `s[17]` bits 0..5 (with what `--routes` adds for them) and `s[50]` bits 1..7 |
| `--bromides` | `s[51] \|= 0x1FFFFFFF`, `s[52] \|= 0x3FFFFFFF`, `s[32] = 1`, `s[34] = 1`, `s[55] = 1` |
| `--extras` | `s[36] \|= 0x3F`, `s[54] = 1`, `s[33] = 1` |

Not set, on purpose: `s[0]` and `s[144..159]` (clear data: it would make New Game offer a carry-over of
values no play-through produced), the visit counters, the photo album and `s[100]`. Save slots, suspend data,
options (store 3), read marks and all other flags are written back unchanged; the tool checks that before it
writes. It makes `savefile.dat.bak-YYYYMMDD-HHMMSS` next to the file first and does nothing without it; copying
that file back over `savefile.dat` reverts the change. The scrambling key byte and the file's random header
bytes are kept, so only the system flags' bytes and the two checksums differ before scrambling.

What changes outside the gallery once `s[16]` is set (the same as after a real clear; the save slots are not
touched, but a game continued from them reads the flag):

- The main menu shows the six heroines around its entries (seen).
- "The Free & Easy Day in N.Y." is the cleared version: title card, the visit, the theater (seen).
- Every story script copies `s[16]` to `g[7]` when it starts (`InitGame`) and a few scenes test it: the
  second-play-through content. The clearest case is episode 7 (`s0701`..`s0707`), where Ratchet can be
  chosen as the partner only with `g[7] == 1` (and enough trust); `s0101`, `s0102`, `s0401`, `s0403`, `s0601`
  have smaller differences. A play-through continued from a slot gets these from then on. (Read from the
  scripts, not played.)
- Read text can be skipped (the message skip option does nothing before a clear) and movies can be skipped
  (`Movie()` takes `s[16]` as "may be skipped"). Which text counts as read is the read marks (section 3):
  `AdvSequence_Phase2Pre` sets the "already read" value for sequences 1000..1099 when `s[16] > 0`, but every
  numbered message replaces it with its own mark (seen: unmarked messages of `s0101` are shown and voiced with
  skip on, marked ones are skipped).
- The pause menu's explanation page is its cleared variant (`SysStartMenu`; read from the code).

New Game stays the ordinary New Game (no clear data, so no carry-over question), and the save slots load as
before (seen: the list, the slot, the intermission menu).

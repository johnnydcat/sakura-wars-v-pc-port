# PC settings

Request (owner, verbatim): *"Regarding the PC port, I want the options menu to be expanded. Some options I want
are: 1. Fullscreen/Windowed 2. English/Japanese audio/text 3. Volume settings (separate for Voice/Music/Sound
Effects)"*. On the second point, later: *"Original names (from PS2 disc 2) + JP audio (and cutscenes) + subtitled
movies are a package deal. It's either the original names + JP audio + subtitles, or standard Wii retail."*

This file has two parts: what the settings are and how to use them, then how they were designed and why.

## For players

### Where they are

The game's own Options screen (main menu → Option; while playing: Plus → Option) is unchanged: text speed, text
advance, sound (stereo / mono), voice on / off, rumble, Cameratron ringtone. Those belong to the game and are
stored with its save, as on the Wii.

The port's settings are a second screen, **PC Settings**. Open it

- from the game's Options screen with **Minus** (Tab on the keyboard, Back / View on a gamepad), or by clicking
  the "PC settings" label in the lower left corner of that screen;
- with **F1** at any time.

The game is held while the screen is open: nothing moves, timers do not run, movies stop with their sound;
music and voices that are already playing go on, so a volume change is heard at once. Close it with B (X on the
keyboard, right mouse button), Esc, F1, Minus, the "Close" button or a click outside the panel.

| Input | Keyboard | Gamepad | Mouse |
|---|---|---|---|
| select a row | Up / Down (arrows or W / S) | D-pad or left stick | move over it |
| change it | Left / Right | D-pad or left stick | click the value (left quarter: back), drag a volume bar |
| confirm (buttons; next value) | Space | A | click |
| close | X, Esc, F1, Tab, Enter | B, Back, Start | right button, click outside |

### The settings

| Row | Values | Default | Notes |
|---|---|---|---|
| Display mode | Windowed / Fullscreen | Windowed | Fullscreen is a borderless window of the desktop's size; the desktop's resolution is not changed and the picture keeps its 4:3 shape (bars at the sides). **F11** and **Alt+Enter** switch at any time. The window's size is remembered |
| Internal resolution | Automatic, 1x … 6x | Automatic | the resolution the game is rendered at before it is scaled to the window, in multiples of 640x480. Automatic: the smallest multiple that covers the picture. 1x is the Wii's ([deviation 2](deviations/README.md)) |
| Glow edges | Soft / As on the Wii | Soft | [deviation 1](deviations/README.md) |
| VSync | Off / On | Off | off: the game paces itself at 59.94 frames per second, as before |
| Master | 0–100 % | 100 % | everything |
| Voices | 0–100 % | 100 % | what the game plays on its two voice players: the spoken lines of story scenes and battles |
| Music | 0–100 % | 100 % | what the game plays on its music player |
| Sound effects | 0–100 % | 100 % | everything from the game's sound archive: menu and battle sounds, jingles |
| Movies | 0–100 % | 100 % | the sound track of the animated movies (voices, music and effects in one track) |
| Game version | US Wii release / Undub | what was installed first | see below. Takes effect at the next start |
| Defaults | | | display and volume rows back to the defaults; the game version is left alone |

100 % is exactly the game's own level: at the defaults the sound output is sample for sample what it was
before these settings existed. The volumes only turn down.

### Game version: US Wii release or Undub

Two versions of the game data can be installed side by side, and this row chooses between them:

- **US Wii release**: the disc as sold. English voices, the names of the English dub, movies without subtitles.
- **Undub**: the data of an undub image (`sakura-wars-v-wii-undub`): Japanese voices, Japanese sound in the
  movies, the characters' original names in text and artwork, and subtitles in the movies.

It is one switch, a package: voices, names and subtitles are not selectable separately (why: "Design", below).
The row can be changed only when both versions are installed, which means running the installer with both
disc images, together or one after the other ([installer.md](installer.md)):

    swv-install --disc US-IMAGE --undub-disc UNDUB-IMAGE --dest FOLDER

With one image installed the row shows that version and is greyed out, and its description says how to add the
other. The change takes effect the next time the game is started (the screen says so); nothing changes in the
running game. Save games do not depend on the version: a save made with one loads with the other.

### Where the settings are kept

In `sakurawars5.ini`, the file that also names the data folder: the one in the folder the game is started from,
else the one next to the program (an installed game has it there); `--config FILE` names another. The game
rewrites the file when a setting is changed in the screen, when the display mode is switched with F11 /
Alt+Enter, and at exit if the window was resized. Lines it does not know are kept. If the file cannot be
written the settings last for the run, and the log says so.

| Key | Values | Meaning |
|---|---|---|
| `fullscreen` | `0`, `1` | display mode |
| `window` | `WxH` | size of the window when not fullscreen |
| `render_scale` | `auto`, `1`…`8`, `0` | internal resolution; `0` = the window's own size (not offered in the screen) |
| `soft_glow` | `0`, `1` | glow edges |
| `vsync` | `0`, `1` | |
| `volume_master`, `volume_voice`, `volume_music`, `volume_sfx`, `volume_movie` | `0`…`100` | per cent |
| `game_version` | `us`, `undub` | the version to use; ignored (with a log line) when that version is not installed |
| `data`, `data_version`, `overlay` | | written by the installer: the data folder, which version it holds (`us`, `undub`), and the folder with the other version's files. Not settings; do not edit by hand |

A key that is absent has its default. For one run, a value can be overridden without changing the file:
`--fullscreen`, `--windowed`, `--window WxH`, `--game-version us|undub`, or `--set KEY=VALUE` for any key above;
the environment variables `SWV_RENDER_SCALE`, `SWV_SOFT_ADDITIVE` and `SWV_GAME_VERSION` do the same. An
overridden value is shown in the screen and is written to the file only if it is then changed there.

## Design

### A. Where the options live

**The game's Options screen cannot take new rows.** `SysOption` (decomp `src/auto/text_800CF5F4.cpp`) does not
draw text: the screen is one pre-rendered animation, `IF/ECATCH/option.dia`, played by the game's animation
player. Every row is a set of animation tracks ("momlist" ids `0xB + row`, `0x1F + row`), each value and each
highlight state is a frame of art in that file, the cursor positions are tracks 4, 6 and 7, and "Default" and
"Back" are tracks `0x29` and `0x2A` (`fn_800D0DDC`, `fn_800D0A24`, `fn_800D0CD0`). The menu model behind it
(`SysOption_CreateMenu`) has exactly the nine entries the art has. A tenth row would need new art in the
game's style and edits to a data file of the disc, which the port neither has nor ships. Text drawn over the
screen at run time with another font would be a foreign body in the middle of baked artwork.

| Considered | Verdict |
|---|---|
| New rows or a "PC" page inside `SysOption` | not possible without new art in `option.dia`; rejected |
| A second game screen built from the game's menu classes and font renderer | the game's menus are all art-driven (`.dia`); its text renderer draws message-window text, not widgets. A lot of new game-side code under `TARGET_PC` for a weaker result |
| **A port screen drawn with aurora's Dear ImGui, opened from the game's Options screen and by F1** | **chosen** |

aurora ships Dear ImGui (1.91.9) and renders it over the picture at the window's resolution, so the screen is
sharp at any window size and independent of the game's internal resolution. Only ImGui's draw lists are used:
the panel, rows, bars and text are drawn by `src/main/pc_options.cpp` itself, in its own colours, with ImGui's
built-in font at whole multiples of its 13-pixel size (the largest multiple that fits the 4:3 picture, so the
text is never blurred). No game art, no font file.

**Input.** The screen does not use ImGui's keyboard / gamepad navigation. It reads the same emulated Wii Remote
the game reads (`swv_input_poll` in `platform/gfx/src/input.cpp`), so every device and binding that works in
the game works here, with the game's meanings: D-pad / stick, A, B. The mouse is taken from ImGui (position,
left button), plus Esc and F1 from the SDL event stream. The left mouse button is also the remote's A; inside
the screen it acts only through the pointer.

**Holding the game.** While the screen is open, `swv_frame_present` (`platform/gfx/src/vi.cpp`) does not return
to the game: it presents the game's last picture again every 1/60 s with the screen on top (aurora keeps the
XFB), and moves the VI clock on by the time spent, so the game sees no jump in its retrace counter. The game
therefore reads no input and no timer runs (a timed choice cannot run out behind the screen). Movies are held
with it (`swv_cri_hold_movies`: picture clock and sound together, the game's own pause state is kept);
streamed music and voices keep playing. When the screen closes, the game gets no buttons until all have been
released once, so the press that closed it does not act in the game. The frame buffer keeps its size while
the game is held (a change of the internal resolution, or of the window by going fullscreen, is applied to the
game's frame buffer when the screen closes), so the picture behind the panel stays.

**Reaching it from the game's Options screen.** One hook in `SysOption_State3` (`TARGET_PC`): each frame the
screen takes input it calls `swv_pc_options_screen()`. The port then draws its "PC settings" label in the
empty lower left corner of that screen, and opens the PC settings on Minus or on a click on the label; the
hook's return value makes the game's screen skip its own input for that frame. Nothing else of the game is
touched; the Wii build is unchanged (`main.dol` matches).

**Persistence.** Per installation, in `sakurawars5.ini` (above). The game's own options stay in the save.
`src/main/pc_settings.cpp`.

### B.1 Display

Fullscreen is SDL's desktop fullscreen (`SDL_SetWindowFullscreen` with no fullscreen mode set: a borderless
window of the desktop's size). The 4:3 letterboxing is aurora's viewport policy, as before. Internal resolution
and glow edges were environment variables only (`SWV_RENDER_SCALE`, `SWV_SOFT_ADDITIVE`); they are settings now
and can be changed while the game runs (`swv_gfx_set_render_scale`, `swv_gfx_set_soft_additive`); the variables
still work and win over the file. VSync is aurora's `aurora_enable_vsync`.

### B.2 Game version

**What differs.** The current undub image differs from the retail disc in 325 data files (found by comparing
every file of the two images; plus `main.dol`, which the port does not use):

| What | Files | Carries |
|---|---|---|
| `DISK1/MOVIE/*.sfd` | 110 | picture and sound in one file. Most are the Wii picture with the Japanese sound track; some are the whole PlayStation 2 movie |
| `DISK1/VOICE/vl0.afs`, `vl1.afs` | 2 | every voiced line |
| story and battle scripts (`MARS/SCRIPT/*.msX`, `SLG/**/slg_ev*.msb`, `slg_bs*.bs`; chunk `MSCR`) | 125 | the scene's instructions and its text in one chunk: which lines exist, what they say, which voice entry each plays |
| text tables (chunk `GTPA`: battle info panels, gardens, gallery titles, message log, `firstread.bin`) | 48 | text. In `firstread.bin` the only difference is the movie subtitle table |
| textures (chunk `HTSF`: unit turn banners, `e03.htx`, `opt_vr.bin`, `trustchart.dia`) | 21 | names drawn as art |
| battle map scripts (`slg_garden_*.gdn`, chunk `GHSL`) | 13 | script data |
| `option.dia`, `saveload.dia`, `continue.dia`, `tcvr.bin`, `MRS_GRBIND.DAT`, `MRS_EFF0003.bfX` | 6 | art and bind tables |

**Why one switch.** The owner asked for a package, and the data says the same. A "voices" and a "text" setting
would have to cut through files that hold both: a script file carries the lines *and* the voice entry each one
plays (in one scene the Japanese version drops a line, so its script is shorter); a movie carries picture and
sound; names are also in textures. Any mixed combination would be a version that never existed on a disc and
was never tested by anyone. So the port uses either the pure retail tree or the complete set of the undub's
files. There is no key that mixes them.

**Data layout: a base tree and an overlay.** Two full trees would cost 12 GB; the two versions share 3,059 of
3,384 files. So an installation has

    data/files/            the base: the complete tree of the image that was installed first
    data/undub-files/      the overlay: only the files of the other version that differ (4.0 GB), same paths
                           (data/us-files/ when the base is the undub)
    data/undub-files/swv-overlay.txt     the overlay's file list

and `sakurawars5.ini` names them: `data=`, `data_version=us|undub`, `overlay=`. When the version in use is not
the base's, every file open looks in the overlay first: `resolve_path` in `platform/cri/src/cri_core.cpp` (the
game reads its data through the CRI file layer: ADXF, ADXT, Sofdec), and the DVD index in
`platform/rvl/src/dvd.cpp` (not used by the game for data, kept consistent). The sound archive is read
directly and is the same file in both versions.

**All or nothing.** The overlay is used only if it is complete. The installer writes `swv-overlay.txt` last,
with one line per file (size and path) and a closing `complete=N`; the game checks at start-up that the list
is there, belongs to this base (`version=`, `base=`), is closed, and that every file exists with its size. If
anything is missing the other version is not offered: the row is greyed out with the reason, and a
`game_version=` that asks for it is ignored with a log line. A half-copied overlay is never half applied.

**When the switch takes effect: at the next start.** The version is fixed when the program starts. Reasons:
`firstread.bin` (which holds the movie subtitle text) and the table of the voice archive are read once at
boot and kept; scripts and text tables are loaded per scene and stay in memory; movies and voices are streamed
from files that stay open while they play. Switching the file source in a running game would mix the versions
until everything had been reloaded, and at the title screen the boot-time files would still be the old ones.
A restart is the one point where the whole set changes together. The settings screen therefore lets the row
be changed anywhere (it is only a stored value) and says "takes effect the next time the game is started".

**Subtitles** follow the data, as before ([deviation 5](deviations/README.md)): the undub's `firstread.bin` has
the subtitle text, the retail one has none.

**Saves.** A save holds flags, progress and photos, no text and no file names, so it is the same for both
versions. (A suspended scene from "Discontinue" resumes in the script of the version that is running; the two
versions' scripts differ in one known scene by one line. Not tested across versions.)

**Defaults.** The version in use is the base's unless the setting names the other one. A retail installation
behaves exactly as before; an undub-only installation too.

### B.3 Volume

**The game's own grouping is used**, not file names:

| Setting | What it scales | How the port knows |
|---|---|---|
| Voices | the two ADX players `GnkMsManager` creates for voices (`f450[0..1]`: `GnkMsPlayVoice`, `GnkMsPlayVoiceById`; the game's own "Voice ON / OFF" option and `GnkMsSetVoiceVolume` act on these) | the manager's constructor tells the CRI layer which player is which (`swv_cri_adxt_set_category`, `TARGET_PC` in `gnk_ms_manager.cpp`) |
| Music | the one ADX player it creates for BGM (`f680`: `GnkMsPlayBGM`, `GnkMsSetBGMMasterVolume`) | the same call |
| Sound effects | every sound started from the sound archive `sakurav.brsar` (`GnkMsStartSound`: `SysRequestAdvSE`, `SysSE_Play`, the battle sound requests). The archive has one player, `SE_PLAYER`, and is identical in the retail and the undub image, i.e. it holds no dubbed speech | all of `platform/snd`'s nw4r mixer |
| Movies | the ADX sound track of Sofdec movies | every movie voice of `platform/cri` |
| Master | the final mix | |

A movie's track is voices, music and effects already mixed, so none of the three sliders would be honest for
it; it has its own. What the game plays through its voice players counts as voice even if a particular file is
not speech (the game's "Voice OFF" silences the same set).

**Where the gain is applied.** In the mixers, per source, before the sum: in the CRI mixer each voice is
multiplied by its category's gain (`platform/cri/src/mixer.cpp`), the nw4r mix by the effects gain
(`swv_snd_mix`), the sum by the master gain (`platform/snd/src/snd_sdl.cpp`). A change is ramped linearly over
20 ms of output, so it cannot click. The game's own volume calls (fades, the Voice option, movie volume) work
as before underneath.

**At 100 % nothing changes.** While a gain is exactly 1.0 (and not ramping) the samples take the same code
path as before: no multiplication is done at all. The offline renders of the CRI and nw4r test tools are
byte-identical between the previous build and this one (see "Verification").

### Installer

`swv-install` takes a second image (`--undub-disc`, or `--disc` twice; either order). It identifies each image
(US release: original `main.dol` and file list; undub: the known patched `main.dol`), extracts the base tree
as before, and for the other image compares every file with the base file byte by byte and stores the ones
that differ in the overlay folder, with the list. No list of names is built in. An existing installation
keeps its base: giving it the other image later adds the overlay (and an overlay that no longer matches, for
example from an older undub image, is replaced: files that are not part of the new one are removed). Details:
[installer.md](installer.md).

### What is not done

- Rebinding keys, widescreen, a HOME menu: not part of this request.
- "Window size" as an internal resolution (`render_scale=0`) is not in the screen: it brings back the seams
  deviation 2 describes. The ini key and `SWV_RENDER_SCALE=0` still select it.
- The screen has one layout; in a window lower than about 420 pixels the panel is taller than the picture.
- Switching to fullscreen while the game runs was tested on a headless display only, whose window manager does
  not resize the window (the picture is then stretched by that compositor). Starting in fullscreen and resizing
  the window at run time both keep the 4:3 picture there; a real desktop has not been looked at.
- The Windows build has the same code; it was built, not run.
- Real Japanese-language text (from the Japanese PlayStation 2 release) is not wanted (owner) and not
  supported.

## Verification

See `docs/bringup.md`, "Session 13 — opt".

# Changelog

Release notes for players. Each release is published at
<https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/releases> with its two installers and `SHA256SUMS`;
the release text repeats the section below with the two SHA-256 values. Developer details are in
[docs/bringup.md](docs/bringup.md) and the commit history.

## Unreleased

- **Lighting: no more veil over the lava field** (battle 7). With *Corrected*, a stencil effect wiped the
  information the PS2 glare uses to pick its glow sources, so the whole picture glowed. Now only the lava does,
  as measured on the PS2 version.
- Ratchet's unit no longer draws a few attachments at an undefined position in the first battle (nothing was
  visible; the battle now plays out identically on every run).
- **Fixed: Subaru's second normal attack used wrong timing data.** Three of its tables (damage delays by
  distance, range limits, the centre of the area attack) were read from the wrong place, so hits and their
  effects could land too early or at once. Present since 1.0; the Wii version is not affected.
- **Six more reads of the same kind made safe** (found by a check of the whole game for code that only works
  with the Wii's memory layout): two error messages that showed the wrong text, and four that happened to work.
  Nothing a player would have seen.
- **Fixed: a rare crash while shaders are compiled** (the program ended at an unpredictable point, more
  likely early in a session or when a new scene loads). Present since 1.0.
- **Lighting: the PS2 version's glare.** The ring of lights around the main menu now glows and
  trails as in the PS2 version, and the same glare is back in the few other scenes whose data asks for it (the
  fog map, some battle maps and events; only the main menu was compared with the PS2). The Wii version leaves that glare out: its frame buffer has no alpha channel,
  and the glare needs one to pick its glow sources. The PC setting "Glow edges" becomes **"Lighting"**, with
  *Corrected* (the default: soft glow edges as before, plus this glare) and *Wii original* (both off, as the Wii
  draws). An existing `sakurawars5.ini` keeps its choice: `soft_glow=0` reads as Wii original, and the file is
  rewritten with `lighting=`. See [deviations 1 and 14](docs/deviations/README.md).

## 1.0.2 (2026-11-29)

- **Windows downloads.** The installer is also published as a plain `.zip` (unpack, start
  `SakuraWarsV-setup.cmd`), and the Windows programs now carry version information and an icon. Reason: a few
  heuristic virus scanners flagged the 1.0.1 setup program (4 of 67 on VirusTotal, generic labels only; not
  Microsoft Defender), as they tend to with unsigned programs that unpack themselves.

## 1.0.1 (2026-11-29)

- **Text edges: Sharp, solid outline.** A third choice for "Text edges" in the PC settings (HOME or F1). The
  border of the movie subtitles becomes one even, opaque dark border with a round rim, instead of the eight
  translucent overlapping copies the game draws, which show as stamps at high resolution. It is the new
  default; an existing `sakurawars5.ini` keeps what it says (`text_edges=sharp`), so pick it in the settings
  or use Defaults there. See [deviation 11](docs/deviations/README.md).

## 1.0 (2026-11-29): first release

The first public release of the PC port of *Sakura Wars: So Long, My Love* (Wii, US release). It contains nothing
of the game: the installer builds the game on your computer from your own disc image, and asks for the Wii common
key, which is not included.

### What you get

- **Installers**: `SakuraWarsV-setup-VERSION-windows-x64.exe` (64-bit Windows 10 / 11) and
  `SakuraWarsV-setup-VERSION-x86_64.AppImage` (64-bit Linux). Both open a window that leads through the steps; with
  arguments they are the command-line installer (`--help`). Installing again continues an interrupted
  installation, repairs one, or updates it after a new release.
- **The game**, native on Windows and Linux, from the title to the credits.
- **Display**: any window size, fullscreen (F11, Alt+Enter), internal resolution up to 6x 640x480, soft glow
  edges, sharp text edges, 2D pictures without tile seams at high resolution, VSync. Windows: Vulkan by default,
  Direct3D 12 or Direct3D 11 when Vulkan cannot start (chosen automatically, or in the settings).
- **Input**: keyboard, mouse and gamepad at the same time, as a Wii Remote + Nunchuk; free 360-degree walking on
  the maps (or the Wii's own handling); a stick dead zone setting.
- **PC Settings** (HOME = Backspace or the gamepad's Guide button, or F1): display, graphics backend, volumes for
  voices, music, sound effects and movies, controller, game version, Exit game.
- **Undub**: the fan undub (Japanese voices, original names, subtitled movies) can be installed with the game or
  added later, from an undub image or made from your PS2 disc 2 "Japanese Voice Over" (SLUS-21930, optionally with
  the Japanese release SLPM-67009). Both versions can be installed side by side and switched in the settings.
- One per-user folder for saves, controller bindings and shader caches (`%APPDATA%\SakuraWarsV`,
  `~/.local/share/SakuraWarsV`); the settings file `sakurawars5.ini` and the log `sakurawars5.log` are in the
  installation folder.
- No wrist-strap screen at start-up and no HOME Button Menu; the full list of deliberate differences from the Wii,
  each with a way back where possible, is in `DEVIATIONS.md` in the installation folder.

### Tested

- Linux: one machine (Arch Linux, AMD GPU). Every part of the game has been run, most battles by an automatic
  player.
- Windows: one PC (NVIDIA Quadro T2000) with Vulkan and Direct3D 11, and under Wine.

### Known issues

- Most later scenes have not been compared with the Wii.
- On Windows a console window with the log opens next to the game.
- The Windows installer is not code-signed: SmartScreen may warn ("More info", then "Run anyway"). Check the
  download against `SHA256SUMS`.
- Untested: AMD and Intel GPUs on Windows, Windows user names with non-ASCII characters on real Windows, other Linux
  distributions, rumble, the Classic Controller mode.
- Linux, GNOME on Wayland: the game window has no title bar.
- RVZ / WIA / GCZ images must be converted to ISO first (Dolphin can do it).
- Not done: widescreen, rebinding the controls in the game, the Wii's HOME Button Menu.

Report problems at <https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues> with `sakurawars5.log`
(and `install.log` for installation problems), your system and your GPU.

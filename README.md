# Sakura Wars V — PC port

A native Windows and Linux port of the Wii release of *Sakura Wars: So Long, My Love* (US release, game ID
`SAKENS`), built from its matching decompilation,
[sakura-wars-v-decomp](https://gitlab.com/johnny-d-cat-group/sakura-wars-v-decomp), with
[aurora](https://github.com/encounter/aurora) for graphics, input and windowing. It is not an emulator: the game's
own code, compiled for the PC, runs on a replacement of the Wii's system libraries and middleware.

**Status: playable.** Every part of the game from the title to the credits has been run on Linux, most battles by
an automatic player with testing cheats. Linux has been tested on one machine (Arch Linux), Windows on one PC and
under Wine. See [Status](#status) and [Known issues](#known-issues).

This is a fan project. It is not affiliated with or endorsed by SEGA, Red Entertainment, NIS America or Nintendo.

## No game files

This repository holds no file of the game: no program code in compiled form, no data, no art, no sound, no text
(beyond a few words quoted in the development notes), and no keys. The same holds for the release packages: an
installer brings this port's code, the decompilation's *source*, a compiler where one is needed, and builds the
game on your computer from **your own** disc image. You need:

- your own dump of the US Wii disc (`.iso`, `.wbfs` or `.ciso`);
- the Wii common key, which every Wii console has built in. It is not included anywhere; the installer asks for it,
  checks it, uses it to read your image and never stores it.

What the installer takes from your disc image: the game's data files (`files/`, about 6 GB, copied as they are)
and, from the game's program `main.dol`, ten byte ranges that the build compiles into the game: nine pictures
(the loading screens and two more) and one 512-byte volume-envelope table of the Wii's sound library. Each is
checked against a hash in the installer before it is used (the hash, not the data, is in the package). The
second envelope table the sound player needs is computed from its formula.

The one game picture in the repository is a cropped, brightness-boosted screenshot in
[docs/deviations/](docs/deviations/README.md) that documents a deliberate difference from the Wii; packages do
not include it.

## Features

- Runs natively on 64-bit Windows 10 / 11 and on 64-bit x86 Linux (the game itself is a 32-bit program, as the
  Wii's data structures require).
- Any window size, fullscreen (F11 or Alt+Enter), internal resolution from the Wii's 640x480 up to 6x, with fixes
  for what a higher resolution shows (tile seams in 2D pictures, sharp text edges).
- Keyboard, mouse and gamepad, all at once, as one Wii Remote + Nunchuk; the pointer follows the mouse or the right
  stick.
- A **PC Settings** screen (HOME = Backspace or the gamepad's Guide button, or F1): display mode, internal
  resolution, glow edges, text edges, VSync, graphics backend (Windows: Vulkan, Direct3D 12 or Direct3D 11,
  chosen automatically by default), volumes for voices, music, sound effects and movies, a stick dead zone, map
  walking (free 360 degrees or as on the Wii), game version, and Exit game.
- **Undub support**: the fan undub ([sakura-wars-v-wii-undub](https://gitlab.com/johnny-d-cat-group/sakura-wars-v-wii-undub):
  Japanese voices, the original names, subtitled movies) can be installed with the game or added later, from an
  undub image or made by the installer from your PlayStation 2 disc 2. Both versions can be installed side by
  side and switched in the PC settings.
- A graphical installer for both systems; the same program is a command-line installer.

Where the port deliberately differs from the Wii release, and how to get the original behaviour back:
[docs/deviations/README.md](docs/deviations/README.md).

## Status

- **Game coverage.** Every game sequence from the title to the credits has been run on Linux, the battles mostly
  by an automatic player with the win cheat, and every battle has been won at least once. Most later scenes have
  not been compared with the Wii side by side. The coverage table is in
  [docs/bringup.md](docs/bringup.md) ("Session 10 — cov").
- **Linux** (a 32-bit x86 game on 64-bit x86 Linux): developed and tested on one machine, Arch Linux with an AMD
  GPU (Vulkan through RADV). No other distribution has been tried.
- **Windows** (a 32-bit x86 game, cross-compiled from Linux): run on one real Windows PC (NVIDIA Quadro T2000),
  where the installer works and the game runs on Vulkan (the default, chosen automatically) and on Direct3D 11.
  Direct3D 12 ran the game there before later pipeline changes and has not been run since. Not tried on real
  Windows: AMD or Intel GPUs, other Windows installations, a user name with non-ASCII characters (tested under
  Wine only), and the automatic fallback on a machine without a Vulkan driver.
- **Gamepads**: tested with an Xbox controller. Rumble and the Classic Controller mode are untested.

Details: [docs/PLAN.md](docs/PLAN.md) (status), [docs/windows_build.md](docs/windows_build.md) (what is still open on
Windows).

### Known issues

- `sakurawars5.exe` is a console program: started from the start menu, a console window with the log opens next
  to the game window.
- The Windows setup program is not code-signed, so SmartScreen may warn the first time (see below).
- Linux: the game is built without libdecor, so on GNOME under Wayland its window has no title bar; X11 and other
  compositors are not affected.
- The first time a scene is drawn on a new computer its shaders are compiled. The game compiles the ones it knows
  in the background from start-up, so this is normally not visible; a scene may still pause briefly on a slow
  machine, above all on Direct3D 12.
- Alt+Enter was reported not to switch to fullscreen on one X11 desktop (F11 works); it could not be reproduced.
- In a window lower than about 440 pixels the PC Settings panel is taller than the picture.
- Not done: widescreen, rebinding the controls in the game, the Wii's HOME Button Menu (HOME opens the PC
  settings instead).
- Disc images in RVZ, WIA or GCZ format must be converted to ISO first (Dolphin: right-click the game > Convert
  File... > ISO). `.ciso` and split `.wbfs` files are implemented but untested.

## Requirements

| | Windows | Linux |
|---|---|---|
| System | 64-bit Windows 10 or 11 | 64-bit x86 Linux with glibc 2.34 or newer and 32-bit (multilib) libraries; FUSE to start the AppImage (or `--appimage-extract-and-run`) |
| Graphics | a GPU with Vulkan, Direct3D 12 or Direct3D 11 drivers | a 32-bit Vulkan driver and the 32-bit Vulkan loader |
| To build the game | nothing: the installer brings its own compiler | clang (only clang 23 has been tried) and the 32-bit C/C++ runtime and libraries: zlib, zstd, libpng, FreeType, X11 / Wayland and sound libraries. The installer checks this first and names the packages for Arch, Debian / Ubuntu and Fedora |
| Disk space | about 6.5 GB (10.6 GB with the undub) | the same |
| Your files | your dump of the US Wii disc (`.iso`, `.wbfs` or `.ciso`), the Wii common key; for the undub, an undub image or the PS2 disc 2 "Japanese Voice Over" (SLUS-21930) as an ISO, optionally the Japanese PS2 release (SLPM-67009) for one movie's sound track | the same |

## Installing

Releases are at <https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/releases>. Each release has these
downloads and a checksum file; no download contains anything of the game:

- **Windows:** `SakuraWarsV-setup-VERSION-windows-x64.exe`, one program (about 100 MB). The same installer as a
  plain archive: `SakuraWarsV-setup-VERSION-windows-x64.zip` (unpack it anywhere and start `SakuraWarsV-setup.cmd`
  inside), for whoever prefers not to run a program that unpacks itself.
- **Linux:** `SakuraWarsV-setup-VERSION-x86_64.AppImage`, one file (about 30 MB).
- `SHA256SUMS`: compare a download with it before running it (Linux: `sha256sum -c SHA256SUMS`; Windows,
  PowerShell: `Get-FileHash SakuraWarsV-setup-VERSION-windows-x64.exe`, and compare by eye).

### With the window

1. **Start it.** Windows: double-click the `.exe`. The program is not code-signed (that needs a paid certificate
   tied to a verified identity), so SmartScreen may say "Windows protected your PC": choose "More info", then
   "Run anyway". The first start unpacks it once (about 270 MB, a few seconds) to
   `%LOCALAPPDATA%\SakuraWarsV-installer`. Linux: make the AppImage executable (`chmod +x`, or the file manager's
   properties) and start it; without FUSE, start it with `--appimage-extract-and-run`.
   **Antivirus:** a few scanners that judge by guesswork flag the Windows setup program as "generic" or "unsafe"
   (4 of 67 on VirusTotal for 1.0.1; Microsoft Defender and the other well-known ones do not). The reasons are its
   shape, not its content: it is unsigned and new, it carries a packed folder that it unpacks and starts, and that
   folder holds a compiler. The `.zip` is the same installer without the self-unpacking part; everything is built
   from this repository by its pipeline, and `SHA256SUMS` tells a real download from a changed one.
2. **Checks**: what the computer needs (Windows: nothing; Linux: clang and the 32-bit libraries, with the package
   names when something is missing).
3. **Task**: new installation; or, for an existing one, add the other version, remove it, repair / update, or
   uninstall.
4. **Game disc**: your image of the US disc.
5. **Undub** (optional): none, an undub image, or "make it from my discs" (the PS2 disc 2 ISO, optionally the
   Japanese release ISO).
6. **Wii common key**: paste it (the input is hidden) or choose a key file. It is checked at once and never stored
   or logged.
7. **Destination**: the folder (default `%LOCALAPPDATA%\SakuraWarsV` on Windows, `~/Games/SakuraWarsV` on Linux),
   a start-menu / applications-menu entry, which version to start with.
8. **Install**: extracting the data, compiling the game (a few minutes), a short test run. Cancel is safe:
   installing again continues where it stopped. The log is also written to `install.log` in the folder.

The installed game does not need the installer afterwards. Run the installer again to add the undub later, to
repair an installation, or after a new release (Task "Repair or update").

### On the command line

The same program with arguments is the command-line installer, written `swv-install` here (Linux:
`./SakuraWarsV-setup-VERSION-x86_64.AppImage --help`; Windows: `SakuraWarsV-setup-VERSION-windows-x64.exe --help` in a
command prompt or PowerShell):

```sh
swv-install --disc PATH/TO/IMAGE --dest FOLDER [--undub-disc UNDUB-IMAGE | --ps2-disc PS2-DISC2.iso [--jpn-disc JAPAN.iso]]
swv-install --dest FOLDER --ps2-disc PS2-DISC2.iso        # add the undub to an installation later (no Wii image, no key)
swv-install --dest FOLDER --status | --remove-version | --start-version us|undub
```

The key comes from `--common-key HEX32`, `--common-key-file PATH`, the environment variable `WII_COMMON_KEY`, a
`common-key.bin` / `common-key.txt` file next to the program (or the AppImage), or a prompt. The window's Summary
page shows the command line for what was chosen. How the installer works and what it was tested with:
[docs/installer.md](docs/installer.md).

### Where things are kept

| What | Windows | Linux |
|---|---|---|
| the game, its data, `sakurawars5.ini` (the settings) and `sakurawars5.log` (the log) | the installation folder | the installation folder |
| saves (`save`), controller bindings (`config`), shader caches (`cache`) | `%APPDATA%\SakuraWarsV\` | `~/.local/share/SakuraWarsV/` (`$XDG_DATA_HOME/SakuraWarsV`) |

Details, and the options that move them: [docs/options.md](docs/options.md), "Where the game keeps things".

### Uninstalling

Run the installer and choose "Uninstall", or delete the installation folder yourself (and the start-menu entry,
if you made one). That removes the game and its settings; your saves stay in the per-user folder above until you
delete it. On Windows the installer's unpacked copy can be removed with
`SakuraWarsV-setup-VERSION-windows-x64.exe --setup-clean` (or by deleting `%LOCALAPPDATA%\SakuraWarsV-installer`).

## Playing

Keyboard, mouse and a gamepad all act as one Wii Remote + Nunchuk:

| Keyboard / mouse | Gamepad | Wii |
|---|---|---|
| Space, left mouse button | A | A (confirm, attack) |
| X, right mouse button | B, right trigger | B (cancel, dash) |
| W A S D | left stick | Nunchuk stick |
| arrow keys | D-pad | D-pad |
| Left Shift / E | left trigger / LB | Z (guard) / C (yell) |
| Tab / Enter | Back / Start | − (battle turn menu) / + (system menu) |
| Backspace, F1 | Guide (or both stick buttons held) | HOME: the PC settings |
| mouse | right stick | pointer |
| F11, Alt+Enter | | window / fullscreen |

All bindings, the story input screens, the testing hotkeys and every option and environment variable:
[docs/controls.md](docs/controls.md). The PC settings: [docs/options.md](docs/options.md).

## Reporting problems

Please open an issue at <https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues> with:

- `sakurawars5.log` from the installation folder (and `sakurawars5.1.log` if the problem was in the run before);
- `install.log` from the installation folder, if the problem is with installing;
- the system (Windows version, or Linux distribution) and the GPU;
- what you did, and a screenshot (F8 saves one) if it is something on the screen.

Do not attach game files or disc images, and never the Wii common key.

## Building from source

You need this repository with its submodule (`git submodule update --init --recursive`) and the decompilation's
`pc-port` branch checked out next to it as `../sakura-wars-so-long-my-love-sakens` (elsewhere:
`-DSWV_DECOMP_DIR=...`), built once with its own `ninja` from your `main.dol` (a few game sources include
textures that its build extracts). To run the game you need the disc's extracted `files` folder.

```sh
# Linux (Arch Linux's multilib layout; packages: docs/aurora_build.md)
cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchain-i686-linux.cmake \
      -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSWV_DEFAULT_DATA_ROOT=/path/to/files
ninja -C build sakurawars5          # the first build also builds Dawn
build/sakurawars5 --data /path/to/files

# Windows, cross-compiled from Linux with clang-cl and an xwin splat (docs/windows_build.md)
cmake -S . -B build-win32 -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-windows-clangcl.cmake
ninja -C build-win32 sakurawars5
```

The release packages are built by the GitLab pipeline ([`.gitlab-ci.yml`](.gitlab-ci.yml)) on a protected `v*`
tag, from a clean checkout with no disc; `tools/ci_build.sh linux|windows` does the same locally. How a release is
cut: [docs/release.md](docs/release.md). Contributing: [CONTRIBUTING.md](CONTRIBUTING.md).

## How the repositories fit together

| Repository | What |
|---|---|
| [sakura-wars-v-decomp](https://gitlab.com/johnny-d-cat-group/sakura-wars-v-decomp) | the matching decompilation of the Wii `main.dol`. Branch `main`: the decompilation; branch `pc-port`: the same plus the changes the PC needs, all under `TARGET_PC`, so the Wii build stays byte-identical ([its docs/pc_port.md](https://gitlab.com/johnny-d-cat-group/sakura-wars-v-decomp/-/blob/pc-port/docs/pc_port.md)) |
| this repository | the platform layers that replace the Wii's SDK and middleware, the build, the installer, the tools and the documentation. Its build compiles the decompilation's game code |
| [sakura-wars-v-wii-undub](https://gitlab.com/johnny-d-cat-group/sakura-wars-v-wii-undub) | the undub patcher for the Wii disc. The installer carries a pinned copy of its patcher to make the undub from the PS2 discs |

A release pins the decompilation and the undub by commit (`installer/pins.py`). The installer ships the
decompilation's source and this port's prebuilt platform part; on your computer it extracts the disc, compiles the
game code and links it with the platform part.

## Documentation

| File | Content |
|---|---|
| [CHANGELOG.md](CHANGELOG.md) | release notes |
| [docs/controls.md](docs/controls.md) | bindings, hotkeys, every command-line option and environment variable |
| [docs/options.md](docs/options.md) | the PC settings screen, the settings file, where the game keeps things; design |
| [docs/deviations/README.md](docs/deviations/README.md) | deliberate differences from the Wii release, and how to turn them off |
| [docs/installer.md](docs/installer.md) | the installer: design, results, open policy questions |
| [docs/release.md](docs/release.md) | how the packages are built and published |
| [docs/windows_build.md](docs/windows_build.md) | the Windows build, Wine and real-Windows results |
| [docs/save_format.md](docs/save_format.md) | the save file, and `tools/save_unlock.py` (a testing aid) |
| [docs/aurora_build.md](docs/aurora_build.md) | building aurora and Dawn for 32-bit |
| [docs/compat_notes.md](docs/compat_notes.md) | compiling the game code with Clang: ABI and language differences |
| [docs/gfx_bridge.md](docs/gfx_bridge.md), [docs/rvl_platform.md](docs/rvl_platform.md), [docs/sound.md](docs/sound.md), [docs/cri.md](docs/cri.md) | the platform layers |
| [docs/platform_spec.md](docs/platform_spec.md), [docs/sdk_surface.md](docs/sdk_surface.md), [docs/unresolved_symbols.txt](docs/unresolved_symbols.txt) | design-time inventories of what the game needs from the platform |
| [docs/PLAN.md](docs/PLAN.md) | the plan from the first day, with a current status section |
| [docs/bringup.md](docs/bringup.md) | the development log: every bug, its cause and its fix, session by session (later sections supersede earlier ones) |
| [tools/README.md](tools/README.md) | the check, rewrite and test tools |

## Repository layout

| Path | What |
|---|---|
| `src/main/` | the PC entry point, the settings file and the PC settings screen, the graphics backend choice, the log, development cheats and the automatic player |
| `platform/compat/` | `pc_compat.h`, force-included into every game source (CodeWarrior to Clang), and layout checks |
| `platform/rvl/` | replacement of the Wii SDK: OS, threads, DVD on files, NAND as a save folder, heaps |
| `platform/gfx/` | bridge from the game's GX / VI / pad calls to aurora; screenshots; the pipeline pre-warm list |
| `platform/snd/` | sound: the nw4r sound archive player and the mixer, on SDL audio |
| `platform/cri/` | replacement of the CRI middleware: ADX, AFS, Sofdec movies |
| `cmake/` | toolchain files, the game and aurora build, the release settings, patches applied to aurora and Dawn |
| `extern/aurora/` | aurora (submodule); it shows as modified after configuring because the patches are applied in place |
| `installer/` | `swv-install` (C), the graphical installer (Python / tkinter), `package.py` (builds the release packages), the pins |
| `tools/` | check and rewrite tools for the decompilation, test programs, the release build scripts |
| `docs/` | the documents above |

## Licence and third-party code

- **The port's own code and documents** (everything in this repository not listed below) are released under
  [CC0 1.0 Universal](LICENSE). The decompilation is a separate repository, also CC0 1.0.
- **The game** is not part of this repository or of the packages. It belongs to its rights holders; you need your
  own disc.
- **Third-party code keeps its own licence:**

  | Part | Where | Licence |
  |---|---|---|
  | aurora | submodule `extern/aurora` | MIT (`extern/aurora/LICENSE`) |
  | pl_mpeg | `platform/cri/third_party/pl_mpeg/pl_mpeg.h` | MIT (notice at the top of the header) |
  | stb_image_write | `platform/gfx/third_party/stb/stb_image_write.h` | public domain or MIT (text at the end of the header) |
  | patches to aurora and Dawn | `cmake/patches/` | changes to those projects, under their licences (aurora: MIT; Dawn: BSD 3-Clause) |
  | Dawn (with abseil, SPIRV-Tools, SPIRV-Headers, the Vulkan headers and utility libraries), SDL 3, fmt, xxHash, Tracy, Dear ImGui, SQLite; on Windows also zlib, zstd, libpng, FreeType | not in the repository: fetched by aurora's build at configure time, linked into the platform part | each its own |
  | zlib, zstd, libpng, FreeType, the Vulkan loader on Linux | system libraries, linked dynamically | each its own |
  | libstdc++ (GNU C++ runtime) | linked statically into the Linux platform part of a release | GPL-3.0 with the GCC Runtime Library Exception |
  | clang and lld-link (LLVM) | bundled in the Windows installer | Apache-2.0 with LLVM exception |
  | Python with Tcl/Tk (python-build-standalone) | bundled in both installers, used only by the installer | the PSF licence and those of its parts |
  | the AppImage runtime | the start of the Linux installer file | MIT (with the licences of what it links) |
  | the undub patcher's code and recipe | bundled in both installers (`payload/undub`) | CC0 1.0 (the undub repository's licence) |

  Every package carries the licence texts it needs in `licences/` (`installer/package.py` collects them).

## Acknowledgements

- [aurora](https://github.com/encounter/aurora) by encounter and contributors: GX, input and windowing on
  WebGPU, which this port is built on.
- [Dawn](https://dawn.googlesource.com/dawn) (WebGPU), [SDL](https://www.libsdl.org/), [Dear ImGui](https://github.com/ocornut/imgui)
  (the PC Settings screen), [pl_mpeg](https://github.com/phoboslab/pl_mpeg) (movies),
  [stb](https://github.com/nothings/stb) (screenshots), and the other libraries in the table above.
- The decompilation was built with [decomp-toolkit](https://github.com/encounter/decomp-toolkit),
  [dtk-template](https://github.com/encounter/dtk-template), [objdiff](https://github.com/encounter/objdiff) and
  [decompdecomp](https://github.com/n-delic/decompdecomp).
- [LLVM](https://llvm.org/) (clang, lld), [xwin](https://github.com/Jake-Shadle/xwin),
  [python-build-standalone](https://github.com/astral-sh/python-build-standalone) and
  [AppImage](https://appimage.org/) for building and packaging.
- [Dolphin](https://dolphin-emu.org/), against which the port's picture and behaviour were compared.

*Sakura Wars* is a trademark of SEGA. Wii is a trademark of Nintendo. All other trademarks belong to their owners.
This project is not affiliated with or endorsed by SEGA, Red Entertainment, NIS America or Nintendo.

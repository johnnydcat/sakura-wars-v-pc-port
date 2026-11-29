# Sakura Wars V — PC port

A native Windows/Linux port of *Sakura Wars: So Long, My Love* (Wii, US release, game ID `SAKENS`), built from
the matching decompilation and [aurora](https://github.com/encounter/aurora).

This repository holds the PC side only: the platform layers that replace the Wii's SDK and middleware, the build
system, the installer and the tools. The game's program is compiled from the decompilation
(`sakura-wars-so-long-my-love-sakens`, branch `pc-port`), which is a separate repository.

**No game data and no game code is distributed.** Not here and not in a release: you need your own disc image.
The installer extracts the data from it and builds the game on your machine.

## Status

Work in progress. See [docs/PLAN.md](docs/PLAN.md) for a summary and [docs/bringup.md](docs/bringup.md) for
the log.

- Linux (i686 binary on x86-64): every game sequence from the title to the credits has been run, the battles
  mostly by an automatic player with the win cheat. Episode 1 has been played by hand. Most later scenes have
  not been compared with the Wii.
- Windows (32-bit x86): builds, and runs under Wine. **It has never been run on real Windows**
  ([docs/windows_build.md](docs/windows_build.md) lists what that leaves open).
- The fan undub image (Japanese voices) is supported, movie subtitles included.
- PC settings screen (HOME / a gamepad's Guide button, or F1): window / fullscreen, internal resolution,
  separate volumes for voices, music, sound effects and movies, a stick dead zone, and the choice between the
  US Wii release and the undub when both images were installed ([docs/options.md](docs/options.md)).
- Not done: widescreen, input remapping, the Wii's HOME menu.

## Installing (users)

A release is one download per platform with everything the installer needs, its own Python included; nothing is
downloaded while installing:

- **Linux:** `SakuraWarsV-setup-VERSION-x86_64.AppImage`, one file (a 64-bit program that builds the 32-bit game).
  Make it executable (`chmod +x`) and start it. Without FUSE, start it with `--appimage-extract-and-run` (the
  unpacked copy, about 130 MB, stays in `$TMPDIR/appimage_extracted_*` and can be deleted afterwards). The
  installed game does not need the AppImage afterwards.
- **Windows:** `SakuraWarsV-setup-VERSION-windows-x64.exe`, one program (64-bit Windows 10 or 11; it builds the
  32-bit game). Double-click it. The first start unpacks it once (about 270 MB, a few seconds) into
  `%LOCALAPPDATA%\SakuraWarsV-installer`; `--setup-clean` deletes that again. It is not code-signed (signing needs a
  paid certificate tied to a verified identity), so SmartScreen may show "Windows protected your PC" the first
  time: choose "More info", then "Run anyway".
- **Is it the real download?** Compare its SHA-256 with the `SHA256SUMS` published with the release
  (`sha256sum -c SHA256SUMS`; on Windows, PowerShell: `Get-FileHash SakuraWarsV-setup-VERSION-windows-x64.exe`).

**With the window (recommended).** Start the AppImage or the Windows program without arguments. A wizard leads through the steps: what the computer needs (Linux: clang and
the 32-bit libraries, with the package names when something is missing; Windows: nothing, a compiler is
bundled), new installation or a change to an existing one, the disc image (your own dump of the US disc as
`.iso`, `.wbfs` or `.ciso`; RVZ/WIA/GCZ: convert to ISO with Dolphin first), the undub, the Wii common key, the
folder, then the installation with progress, Cancel (installing again continues where it stopped) and a log.
About 6.5 GB of disk space is needed, 10.6 GB with the undub.

**The undub** (`sakura-wars-v-wii-undub`: Japanese voices, original names, subtitled movies) can be installed
with the game or added later by running the installer again ("Add the other version"), from either source:
an undub **image** made with the undub patcher, or **made from your discs** — the PS2 disc 2 "Japanese Voice
Over" (SLUS-21930) ISO, optionally the Japanese PS2 release (SLPM-67009) for one movie's sound track — with
the patcher's own recipe, every file checked against the undub's reference, no `wit` and no ISO. The game's PC
settings then switch between the US release and the undub. The installer can also remove the undub again,
repair an installation or rebuild it after a new release, and explain uninstalling (deleting the folder).

**The Wii common key** is needed to read the image. It is not included; the window asks for it (hidden input,
or a key file), checks it at once and never stores or logs it.

**Without the window**, the same program does the work: on Linux the AppImage with arguments
(`./SakuraWarsV-setup-VERSION-x86_64.AppImage --help`), on Windows the setup program with arguments, in a command
prompt or PowerShell (`SakuraWarsV-setup-VERSION-windows-x64.exe --help`); both are written `swv-install` below:

```sh
swv-install --disc PATH/TO/IMAGE --dest FOLDER [--undub-disc UNDUB-IMAGE | --ps2-disc PS2-DISC2.iso [--jpn-disc JAPAN.iso]]
swv-install --dest FOLDER --ps2-disc PS2-DISC2.iso        # add the undub to an installation later (no Wii image, no key)
swv-install --dest FOLDER --status | --remove-version | --start-version us|undub
```

or start it without arguments and it asks. The key comes from `--common-key HEX32`, `--common-key-file PATH`,
the environment variable `WII_COMMON_KEY`, a `common-key.bin` / `common-key.txt` file next to the program (or the
AppImage), or a
prompt. `swv-install --help` lists the options; the window's Summary page shows the command line for what was
chosen.

How the installer works, and what it was tested with: [docs/installer.md](docs/installer.md).

## Building (developers)

You need:

- this repository with its submodule: `git submodule update --init --recursive`;
- the decompilation checked out next to it as `../sakura-wars-so-long-my-love-sakens` on branch `pc-port`
  (elsewhere: `-DSWV_DECOMP_DIR=...`), built once with its own `ninja`, because a few game sources include
  assets that its build extracts from your disc (`build/SAKENS/include/assets`);
- the disc's extracted `files` directory (the one that contains `DISK1`) to run the game.

### Linux (32-bit, on an x86-64 host)

The toolchain file is written for Arch Linux's multilib layout: clang, lld, cmake, ninja, python and the
`lib32-*` packages of glibc, SDL3, the Vulkan loader, zlib, zstd, libpng and FreeType
([docs/aurora_build.md](docs/aurora_build.md)).

```sh
cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchain-i686-linux.cmake \
      -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSWV_DEFAULT_DATA_ROOT=/path/to/files
ninja -C build sakurawars5          # the first build also builds Dawn
build/sakurawars5                   # or: build/sakurawars5 --data /path/to/files
```

### Windows (cross-compiled from Linux)

clang-cl and lld-link against an [xwin](https://github.com/Jake-Shadle/xwin) splat of the Microsoft CRT and SDK:

```sh
cmake -S . -B build-win32 -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-windows-clangcl.cmake
ninja -C build-win32 sakurawars5
```

Prerequisites, running under Wine and the list of things only real Windows can confirm:
[docs/windows_build.md](docs/windows_build.md).

### Release artifacts

```sh
tools/build_release.sh linux      # -> build-release-linux/
tools/build_release.sh windows    # -> build-release-windows/  (cross build, needs the xwin splat)
python3 installer/fetch_deps.py --dir DOWNLOADS      # the pinned downloads (installer/pins.py), checked by SHA-256
python3 installer/package.py linux --downloads DOWNLOADS
python3 installer/package.py windows --downloads DOWNLOADS
```

`tools/build_release.sh` is the release configuration: `Release`, no default data root, and no path of the
build machine in any object, Dawn and the other fetched dependencies included (`cmake/release.cmake`).
`installer/package.py` then builds the installer archives into `dist/` from those directories
([docs/installer.md](docs/installer.md), "Release builds" and "How to rebuild the artifacts"). It refuses to
finish if game data, game art, compiled game code, the Wii common key, or the home directory or user name of
whoever packages is in the output.

`tools/package_linux.sh` and `tools/package_windows.sh` make folders with the compiled game for your own
testing (`dist/dev-only/`). Those are not release artifacts.

Releases are built by the pipeline ([`.gitlab-ci.yml`](.gitlab-ci.yml)) on a protected `v*` tag, from a clean
checkout with no disc (placeholder asset includes), and published as a GitLab release with `SHA256SUMS`;
`tools/ci_build.sh linux|windows` does the same locally. How to cut a release and what to set up once:
[docs/release.md](docs/release.md).

## Playing

Keyboard, mouse and a gamepad all act as one Wii Remote + Nunchuk. Bindings, the story input screens, the
testing hotkeys (F5 to F9) and a reference of every option and environment variable:
[docs/controls.md](docs/controls.md). HOME (Guide, Backspace) or F1 opens the PC settings, F11 or Alt+Enter
switch to fullscreen:
[docs/options.md](docs/options.md). Saves, the input bindings and the shader caches are in one per-user folder,
`%APPDATA%\SakuraWarsV` on Windows, `~/.local/share/SakuraWarsV` on Linux (sub-folders `save`, `config`, `cache`,
`logs`); the settings file `sakurawars5.ini` and the log are next to the program: docs/options.md, "Where the game
keeps things".

Where the port deliberately differs from the Wii release (internal resolution, soft glow edges, input devices,
undub support, no HOME menu, the PC settings with volumes and the choice of game version) and how to get the original behaviour: [docs/deviations/README.md](docs/deviations/README.md).

## Repository layout

| Path | What |
|---|---|
| `src/main/` | the PC entry point, the settings file and the PC settings screen, development cheats and the automatic player |
| `platform/compat/` | `pc_compat.h`, force-included into every game source (CodeWarrior to Clang), and layout checks |
| `platform/rvl/` | replacement of the Wii SDK: OS, threads, DVD on files, NAND as a save folder, heaps |
| `platform/gfx/` | bridge from the game's GX/VI/pad calls to aurora; screenshots |
| `platform/snd/` | sound: the nw4r sound archive player and the mixer, on SDL audio |
| `platform/cri/` | replacement of the CRI middleware: ADX, AFS, Sofdec movies |
| `cmake/` | toolchain files, the game and aurora build, the release settings, patches applied to aurora and Dawn |
| `extern/aurora/` | aurora (submodule); it shows as modified after configuring because the patches are applied in place |
| `installer/` | `swv-install` and `package.py`, which builds the release archives |
| `tools/` | check and rewrite tools for the decompilation, test programs, the release build script ([tools/README.md](tools/README.md)) |
| `docs/` | the documents below |

## Documents

| File | Content |
|---|---|
| [docs/PLAN.md](docs/PLAN.md) | the plan from the start of the project, with a status section |
| [docs/bringup.md](docs/bringup.md) | chronological log of the bring-up: every bug, its cause and its fix |
| [docs/controls.md](docs/controls.md) | bindings, options, hotkeys, environment variables |
| [docs/options.md](docs/options.md) | the PC settings screen: what it offers, the settings file, the design (display, two game versions, volumes) |
| [docs/deviations/README.md](docs/deviations/README.md) | deliberate differences from the Wii release |
| [docs/installer.md](docs/installer.md) | the installer: design, results, open policy questions |
| [docs/windows_build.md](docs/windows_build.md) | Windows build, Wine results, packaging, CI |
| [docs/aurora_build.md](docs/aurora_build.md) | building aurora and Dawn for 32-bit |
| [docs/compat_notes.md](docs/compat_notes.md) | compiling the game code with Clang: ABI and language differences |
| [docs/gfx_bridge.md](docs/gfx_bridge.md), [docs/rvl_platform.md](docs/rvl_platform.md), [docs/sound.md](docs/sound.md), [docs/cri.md](docs/cri.md) | the platform layers |
| [docs/platform_spec.md](docs/platform_spec.md), [docs/sdk_surface.md](docs/sdk_surface.md), `docs/unresolved_symbols.txt` | design-time inventories of what the game needs from the platform |

## Licences and third-party code

- **The port's own code and documents** (everything in this repository that is not listed below) are released
  under [CC0 1.0 Universal](LICENSE), like the decompilation.
- **The game is not part of this repository**: no game code, no game data, no art, no keys. The decompilation
  is a separate repository with its own licence file (CC0 1.0); the game itself belongs to its owners, and you
  need your own disc.
- **Third-party code keeps its own licence:**

  | Part | Where | Licence |
  |---|---|---|
  | aurora | submodule `extern/aurora` | MIT (`extern/aurora/LICENSE`) |
  | pl_mpeg | `platform/cri/third_party/pl_mpeg/pl_mpeg.h` | MIT (notice at the top of the header) |
  | stb_image_write | `platform/gfx/third_party/stb/stb_image_write.h` | public domain or MIT (text at the end of the header) |
  | patches to aurora and Dawn | `cmake/patches/` | changes to those projects, under their licences (aurora: MIT; Dawn: BSD 3-Clause) |
  | Dawn (with abseil, SPIRV-Tools, SPIRV-Headers, the Vulkan headers and utility libraries), fmt, xxHash, Tracy, Dear ImGui, SQLite; on Windows also SDL3, zlib, zstd, libpng, FreeType | not in the repository: aurora's build fetches them at configure time (`<build>/_deps/*-src`, each with its licence file) | each its own |
  | SDL3, the Vulkan loader, zlib, zstd, libpng, FreeType on Linux | system libraries (`lib32-*`), linked dynamically | each its own |
  | libstdc++ (GNU C++ runtime) | the release machine's static library, linked into the Linux installer's platform object | GPL-3.0 with the GCC Runtime Library Exception |
  | clang and lld-link | bundled in the Windows installer only | Apache-2.0 with LLVM exception |

- `installer/package.py` puts the licence texts into every release archive (`licences/`): this port's `LICENSE`,
  the decompilation's, aurora's, those of the fetched dependencies it finds, the pl_mpeg and stb_image_write
  notices, and LLVM's for the Windows installer. That collection still needs a manual pass before a release
  ([docs/installer.md](docs/installer.md)).

*Sakura Wars* is a trademark of SEGA. This project is not affiliated with or endorsed by SEGA, Red Entertainment
or NIS America.

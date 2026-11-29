# Shared by tools/package_windows.sh and tools/package_linux.sh (sourced, not run); installer/package.py takes
# the README text of an installed game from pkg_readme.
#
# DEVELOPMENT ONLY. The folders these two scripts make contain the COMPILED GAME (the game's program as machine
# code). They are for handing a test build to another machine of your own. They are NOT release artifacts and
# must not be published: a release is the installer, which contains no game code (installer/package.py,
# docs/installer.md). Output goes to dist/dev-only/, every folder gets a NOT-FOR-RELEASE.txt, and no archive
# is made.
# A package holds the program, the libraries it needs, and text. It never holds game data or game art:
# the user points the program at files extracted from their own disc.

PORT_ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

die() { echo "package: $*" >&2; exit 1; }

# pkg_dev_only OUT: mark the folder as what it is
pkg_dev_only() {
  cat > "$1/NOT-FOR-RELEASE.txt" <<'TXT'
DEVELOPMENT BUILD - NOT FOR RELEASE

This folder contains the compiled game (the game's program as machine code). It was made by
tools/package_linux.sh / tools/package_windows.sh for testing on the developer's own machines.
Do not publish it. What gets released is the installer (installer/package.py), which contains no game code
and builds the game from the user's own disc image.
TXT
  echo "package: DEVELOPMENT ONLY: $1 contains compiled game code. Not a release artifact; do not publish." >&2
  echo "package:                   (a release is made by installer/package.py, docs/installer.md)" >&2
}

# pkg_docs OUT: text documentation only (the image under docs/deviations is a game screenshot and stays out)
pkg_docs() {
  local out=$1
  cp "$PORT_ROOT/docs/controls.md" "$out/CONTROLS.md"
  cp "$PORT_ROOT/docs/options.md" "$out/OPTIONS.md"
  # drop image links: the pictures are not shipped
  grep -v '^!\[' "$PORT_ROOT/docs/deviations/README.md" > "$out/DEVIATIONS.md"
  local lic
  for lic in "$PORT_ROOT/LICENSE" "$PORT_ROOT/extern/aurora/LICENSE"; do
    [ -f "$lic" ] || continue
    case "$lic" in */extern/aurora/*) cp "$lic" "$out/LICENSE-aurora.txt" ;; *) cp "$lic" "$out/LICENSE.txt" ;; esac
  done
  return 0
}

# pkg_check_no_game_data OUT: refuse to finish if anything that looks like game data or a picture got in
pkg_check_no_game_data() {
  local out=$1 bad
  bad=$(find "$out" -type f \( -iname '*.iso' -o -iname '*.wbfs' -o -iname '*.rvz' -o -iname '*.dol' -o -iname '*.png' \
        -o -iname '*.jpg' -o -iname '*.tpl' -o -iname '*.brsar' -o -iname '*.sfd' -o -iname '*.adx' -o -iname '*.afs' \
        -o -iname 'savefile.dat' -o -iname 'banner.bin' \) -print)
  [ -z "$bad" ] || die "game data / images must not be packaged: $bad"
}

# pkg_check_paths FILE...: a build embeds the paths it was built in (__FILE__ in Dawn's error messages, the
# default data root). Tell the packager when those contain their home directory.
pkg_check_paths() {
  local f n warned=0
  for f in "$@"; do
    n=$(strings -a "$f" | grep -c -F "$HOME/" || true)
    if [ "${n:-0}" -gt 0 ]; then
      echo "package: NOTE: $(basename "$f") contains $n string(s) with your home directory path ($HOME/...)." >&2
      warned=1
    fi
  done
  if [ $warned = 1 ]; then
    echo "package:       These are source-file names in diagnostic messages and the default data root." >&2
    echo "package:       tools/build_release.sh builds without them (cmake/release.cmake)." >&2
  fi
}

# pkg_readme PLATFORM(windows|linux) > README.txt
pkg_readme() {
  local platform=$1 exe ini_example user nl
  if [ "$platform" = windows ]; then
    exe=sakurawars5.exe
    ini_example='data=D:\Games\SakuraWarsV\DATA\files'
    user='%APPDATA%\SakuraWarsV'
  else
    exe=sakurawars5
    ini_example='data=/home/you/SakuraWarsV/DATA/files'
    user='$XDG_DATA_HOME/SakuraWarsV, else ~/.local/share/SakuraWarsV'
  fi
  cat <<TXT
Sakura Wars V: So Long, My Love -- PC port ($platform, 32-bit x86)
======================================================================

This is an unofficial fan port of the Wii game's program code, not affiliated with or endorsed by SEGA, Red
Entertainment, NIS America or Nintendo. It contains NO game data: no disc image, no graphics, no sound, no
text. You need your own copy of the Wii disc (the US release, "Sakura Wars: So Long, My Love", game ID SAKENS)
and must extract its files yourself.
Project page: https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port

1. Getting the data from your own disc
--------------------------------------
Dump your disc (for example with a Wii and CleanRip), then extract the dump's file system. Dolphin can do it:
right-click the game -> Properties -> Filesystem -> right-click "Disc" -> "Extract Entire Disc...".
The result contains a folder DATA/files (older tools: just "files") with DISK1 inside it.
That "files" folder is the data root.

2. Telling the program where the data is
----------------------------------------
Create a text file sakurawars5.ini next to $exe (or in the folder you start it from) with one line:

    $ini_example

Alternatives: start it as "$exe --data DIR", or set the environment variable SWV_DATA=DIR.
Order of precedence: --data, SWV_DATA, sakurawars5.ini. The program only reads from that folder.

3. Starting
-----------
TXT
  if [ "$platform" = windows ]; then
    cat <<'TXT'
Double-click sakurawars5.exe or use the start-menu entry if the installer made one (a console window with the log opens next to the game
window), or start it from a command prompt to pass options. Needs 64-bit Windows 10 or 11 (the game is a 32-bit
program) and a GPU with Vulkan, Direct3D 12 or Direct3D 11 drivers. Keep webgpu_dawn.dll (and any other .dll in this folder) next to the exe.
No Visual C++ redistributable is needed.

Everything the program prints is also written to sakurawars5.log in this folder (the previous run's is kept as
sakurawars5.1.log). If something goes wrong, please report it with that file (see "Status, reporting problems" below):
it names the graphics backend and adapter, the window and display sizes, and the result of the start-up check
of the text edges.

Graphics: the game draws with Vulkan if the GPU driver provides it, else with Direct3D 12, else Direct3D 11; it
chooses by itself and the log says which one it uses and why ("[display] backend: ..."). If the picture is wrong
or the game stops with a graphics error, choose another one in PC Settings (F1) -> Display -> Graphics backend
(takes effect at the next start), or add a line to sakurawars5.ini

    backend=d3d12          (or vulkan, d3d11; auto = the default)

A chosen backend is tried first; if it cannot start, the others are tried.
TXT
  else
    cat <<'TXT'
Run ./sakurawars5 from a terminal. It is a 32-bit (i686) program and needs, as 32-bit libraries:
  * a 32-bit Vulkan driver for your GPU and the 32-bit Vulkan loader
      Arch:          lib32-vulkan-icd-loader + lib32-vulkan-radeon | lib32-vulkan-intel | lib32-nvidia-utils
      Debian/Ubuntu: dpkg --add-architecture i386; libvulkan1:i386 mesa-vulkan-drivers:i386 (or the NVIDIA i386 libs)
      Fedora:        vulkan-loader.i686 mesa-vulkan-drivers.i686
  * the 32-bit libc (SDL 3 and the C++ runtime are built into a release build; a development build also needs
    32-bit SDL 3: Arch lib32-sdl3, elsewhere libSDL3.so.0 for i386, and the 32-bit libstdc++)
  * 32-bit zlib, zstd, libpng and FreeType
      Arch:          lib32-zlib lib32-zstd lib32-libpng lib32-freetype2
      Debian/Ubuntu: zlib1g:i386 libzstd1:i386 libpng16-16:i386 libfreetype6:i386
"ldd ./sakurawars5" shows anything that is missing. Starting the program shows whether the 32-bit Vulkan driver
works: sakurawars5.log names the adapter ("[display] backend: Vulkan; ... adapter ..."). The log is written next
to sakurawars5.ini (the previous run's is kept as sakurawars5.1.log). X11 and Wayland both work (through SDL).
TXT
  fi
  cat <<TXT

4. Where things are stored
--------------------------
Per-user folder: $user, with
  save/         the save data (savefile.dat, banner.bin); --save DIR or SWV_SAVE_DIR use another folder
  config/       input.json (input bindings of the graphics layer)
  cache/        pipeline_cache.db, dawn_cache*.db: the shader caches (safe to delete while the game is not running)
  logs/         sakurawars5.log, only when the program's folder cannot be written
  --user-dir DIR or SWV_USER_DIR use another per-user folder.
PC settings:    sakurawars5.ini (the file with the data= line): display mode, window size, volumes, game version.
                The game writes it when you change something in its PC settings screen.
Screenshots:    F8 writes sakurawars5_NNN.png into the folder the program was started from.
Log:            sakurawars5.log next to sakurawars5.ini (else in logs/ of the per-user folder); the previous run's is
                sakurawars5.1.log. "--log FILE" or "--log off" to change that.
Nothing is written into the data folder.

5. Controls (summary; CONTROLS.md has everything)
-------------------------------------------------
The game sees a Wii Remote + Nunchuk. Keyboard, mouse and a gamepad all work at the same time.

  Keyboard / mouse                      Gamepad (Xbox names)         Wii input   Use
  Space, left mouse button              A                            A           confirm, advance text, attack
  X, right mouse button                 B, right trigger             B           cancel in menus, hold to dash in battle
  W A S D                               left stick                   stick       move
  Arrow keys                            D-pad                        D-pad       menu cursor; battle: action wheel / target
  Left Shift                            left trigger                 Z           guard
  E                                     LB                           C           yell
  Tab                                   Back / View                  Minus       battle turn menu (End Turn)
  Enter                                 Start / Menu                 Plus        system menu
  Backspace                             Guide                        HOME        PC settings (open / close)
  1 / 2                                 X / Y                        1 / 2
  mouse position                        right stick                  pointer
  Q, middle mouse button                left stick click             shake

  F7 fast-forward (4x) on/off, F8 screenshot. F5 / F6 / F9 are testing cheats (god mode, attack x10, win battle).
  F1 PC settings (as HOME; on a gamepad also: hold both stick buttons), F11 or Alt+Enter fullscreen / window.

6. PC settings
--------------
The game's own Options screen (main menu > Option, or Plus > Option while playing) has the Wii's options: text
speed, sound, voice, rumble. The port's settings are a screen of their own, "PC Settings": open it from that
Options screen with Minus or a click on the "PC settings" label there, or at any time with HOME (the Guide
button of a gamepad, Backspace on the keyboard), F1, or both stick buttons of a gamepad held for half a
second. The game is held while it is open. It has:

  Display     Windowed / Fullscreen (borderless, the desktop's resolution; also F11 or Alt+Enter), internal
              resolution, glow edges (soft / as on the Wii), text edges (sharp / original), VSync, graphics
              backend (Windows: Automatic, Vulkan, Direct3D 12 or Direct3D 11; at the next start)
  Volume      Master, Voices, Music, Sound effects, Movies: 0 to 100 %; 100 % is the game's original level
  Controller  Stick deadzone: Standard, or 0 to 50 % (for sticks that drift), with a live view of the stick;
              Map walking: Free (360 degrees) or Original (Wii)
  Game        Game version: "US Wii release" or "Undub" (Japanese voices, the characters' original names and
              subtitled movies, as one package). Both can be chosen only when both were installed: run the
              installer again and add the undub (from an undub image or made from the PS2 disc 2), or the US
              release to an undub installation. The change takes effect at the next start. Save games work
              with both.
              Defaults, Close, and Exit game (quits after a question; a save that is being written is
              finished first)

Everything is kept in sakurawars5.ini; OPTIONS.md describes the keys and what each setting does.

7. Options
----------
  --data DIR        data root (see 2)
  --save DIR        save folder (the one with savefile.dat)
  --user-dir DIR    per-user folder (see 4)
  --window WxH      window size for this run (default: the size it had last time; at the first start chosen
                    to fit the desktop)
  --fullscreen, --windowed, --game-version us|undub, --set KEY=VALUE
                    a setting of sakurawars5.ini for this run only
  --lang N          system language reported to the game
  --log FILE|off    the log file (default sakurawars5.log next to sakurawars5.ini)
  --help            prints the names of all options; the development ones are explained in CONTROLS.md
Environment variables: SWV_DATA, SWV_SAVE_DIR, SWV_USER_DIR, SWV_BACKEND (auto|vulkan|d3d12|d3d11), SWV_RENDER_SCALE=N (internal
resolution N x 640x480; default: fitted to the window), SWV_SOFT_ADDITIVE=0, SWV_WPAD_DEVICE=core|nunchuk|classic.

8. Differences from the Wii version
-----------------------------------
The port aims to look and behave like the Wii release. The deliberate differences (higher internal resolution,
soft glow edges, sharp text edges, stitched picture tiles, combined input devices, no HOME Button Menu, no
wrist-strap screen, free map walking, the PC settings screen with its volume controls, the choice between two
installed game versions, support for the fan undub's data) and how to get the original behaviour where that is
possible are listed in DEVIATIONS.md (docs/deviations/README.md in the source tree, which also has a comparison
picture).

9. Status, reporting problems
-----------------------------
Work in progress; expect bugs. Every part of the game from the title to the credits has been run on Linux, the
battles mostly by an automatic player with testing cheats. Played by a person: episode 1 from start to finish,
parts of episode 2 and the gallery of the Free & Easy Day. Most later scenes have not been compared with the
Wii. Linux was tested on one machine (Arch Linux); Windows on one PC (Windows, NVIDIA GPU) and under Wine.

Please report problems at https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues with:
  * sakurawars5.log (and sakurawars5.1.log if the problem was in the run before), from the game's folder
  * install.log from the game's folder, if the problem is with the installation
  * the system (Windows version or Linux distribution) and the GPU
  * what you did, and a screenshot (F8) if it is something on the screen
Do not attach game files or disc images, and never the Wii common key.
TXT
}

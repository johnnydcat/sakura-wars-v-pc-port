# Releases: how the installer packages are built and published

The release artifacts are two programs, both made by `installer/package.py` (docs/installer.md):

| File | What |
|---|---|
| `SakuraWarsV-setup-VERSION-windows-x64.exe` | the Windows installer, one program (64-bit: its Python and LLVM are 64-bit; it builds the 32-bit game) |
| `SakuraWarsV-setup-VERSION-windows-x64.zip` | the same Windows installer as a plain archive (the folder the program unpacks, with `SakuraWarsV-setup.cmd` to start the window); added after 1.0.1 because a few heuristic virus scanners flag self-unpacking unsigned programs |
| `SakuraWarsV-setup-VERSION-x86_64.AppImage` | the Linux installer (64-bit; it builds the 32-bit game with the system's clang) |
| `SHA256SUMS` | the SHA-256 of all three |

They are built by the pipeline (`.gitlab-ci.yml`) on a release's tag, from a clean checkout, with no disc and no
file of the game anywhere. The same steps run on a developer's machine with `tools/ci_build.sh linux|windows`.
Releases are published at <https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/releases> (none yet).

State (2026-11-29): the pipeline has run successfully on GitLab's hosted runners (`checks`, `linux`, `windows` and
`sums`, from a manual run); `upload` and `release` have never run, because no release tag has been pushed yet.

## Cutting a release

1. Everything the release is built from must be pushed: the port's `main`, and the commits named in
   `installer/pins.py` (`DECOMP_COMMIT_FULL` on the decomp's `pc-port`, `UNDUB_COMMIT_FULL` on the undub's `main`).
   When the port needs a newer decomp or undub, push that first, then change the pin in `installer/pins.py` (one line
   each) and commit that with the port. An ordinary push to a branch starts no pipeline at all: jobs run only for
   a tag or for a pipeline started by hand.

   Before tagging, check that the pipeline pre-warm list is current for the tree (section "Pipeline pre-warm
   list" below): `python3 tools/pso_list.py check platform/gfx/pso_list.txt --stamp-file build-g/pso_stamp.txt`.
   If it reports another stamp, regenerate the list (needs the game data, about half an hour) and commit it;
   the pipeline itself cannot (it has no game), and `package.py` refuses a stale list.

2. Try it: CI/CD > Pipelines > Run pipeline (on `main`). The jobs `linux`, `windows` and `sums` build both packages
   and keep them as artifacts for 30 days (version `0.0.0+<commit>`); nothing is published.
3. Tag: `git tag v0.1.0 && git push origin v0.1.0` (or Code > Tags > New tag). A tag that looks like a version
   (`v0.1`, `v1.2.3`, `v1.0-rc1`) and is **protected** starts the release pipeline: both packages are built, named
   with the version without its `v` (`SakuraWarsV-setup-0.1.0-...`), uploaded with `SHA256SUMS` to the project's
   package registry (Deploy > Package registry, package `sakura-wars-v-setup`), and a GitLab release is made with
   links to the three files. An unprotected tag, or one that does not look like a version, runs only the checks.
4. Check it: download the two files and `SHA256SUMS` from the release page and run `sha256sum -c SHA256SUMS`
   (Windows, PowerShell: `Get-FileHash SakuraWarsV-setup-0.1.0-windows-x64.exe` and compare by eye). The release
   notes should repeat the two SHA-256. Their text comes from the version's section of `CHANGELOG.md` (pasted into
   the release's description by hand; the pipeline's description is a short fixed text).

The version is stamped into the packages: `swv-install --version`, the installer's window title, the README inside
the package, `installed_with=` in the installed game's `sakurawars5.ini` and `release=` in its
`.swv-install/installed.txt`. A build without a tag is `0.0.0+<10-digit commit>`.

## Project settings, once, by hand

1. **Protect the release tags**: Settings > Repository > Protected tags: `v*`, allowed to create: Maintainers.
2. **The decomp and the undub**: both repositories are public
   (<https://gitlab.com/johnny-d-cat-group/sakura-wars-v-decomp>,
   <https://gitlab.com/johnny-d-cat-group/sakura-wars-v-wii-undub>), so the pipeline needs no access rights to them.
   (While the decomp was private the port project had to be on its job-token allowlist; `DECOMP_SOURCE` in
   `.gitlab-ci.yml` still fetches it through the job-token URL, which also works for a public project, and could
   now be removed so that `DECOMP_URL` from `installer/pins.py` is used.)
3. **Accept Microsoft's licence for the Windows build, if you do**: Settings > CI/CD > Variables: add
   `ACCEPT_MICROSOFT_LICENCE` = `yes` (not protected-only if you want manual pipelines on `main` to build Windows
   too). The Windows build compiles the platform part against Microsoft's C runtime and Windows SDK headers and
   libraries, which `xwin` downloads from Microsoft; that download is under Microsoft's licence
   (https://go.microsoft.com/fwlink/?LinkId=2086102). Without the variable the `windows` job stops with that message
   and the release has no Windows package. (What ends up in the package of Microsoft's: the static C runtime linked
   into `sakurawars5.exe`, which the licence allows to redistribute as part of a program, and the VC++ runtime DLLs
   of the bundled Python, as python-build-standalone ships them.)
4. **Job time**: Settings > CI/CD > General pipelines > Timeout: at least 3 h (the jobs ask for `timeout: 3h`; a cold
   build of Dawn is the long part, below).
5. **Runners**: the package jobs ask for GitLab's hosted `saas-linux-large-amd64` (8 vCPU). If the namespace may not
   use it, change `tags:` in `.package` to `saas-linux-medium-amd64` (or remove `tags` for the default small runner:
   then a cold build will probably need more than 3 h; the second run, with the cache, much less).

Nothing else: the pipeline needs no secret, no key and no game file. The job token it uses is GitLab's own.

## Pipeline history

The repository's first pipeline ran on 2026-11-28 for `02d5426` with an older `.gitlab-ci.yml` (checks and the
platform build only, no packaging). The file described here has since run successfully on GitLab's hosted runners
(a manual pipeline: `checks`, `linux`, `windows`, `sums`). The release-only jobs `upload` and `release` have not run
yet: the first protected `v*` tag will be their first run, so check the release page and the package registry
afterwards.

## How the pipeline builds without the game (the hard parts)

### No disc: placeholder asset includes

Three of the game's translation units `#include` ten byte ranges of the original `main.dol` (seven loading-screen
pictures and two more, 58,656 bytes, and the sound library's 512-byte envelope attack table), which the decomp's own build writes from the player's dol to
`build/SAKENS/include/assets/*.inc`. A clean checkout has none, so neither the port's build nor `package.py`'s
reference compile could run. `installer/placeholder_assets.py DECOMP` writes files of the same names and sizes that
hold zeros (sizes and names from the decomp's public `config/SAKENS/config.yml` and `symbols.txt`; nothing of the
dol), and `PLACEHOLDER.txt` next to them. It refuses to overwrite real ones.

What that changes, and what it does not:

- The platform part (what ships prebuilt), the game's sources and lists (what the player compiles), the content
  checks: the same as with real includes. The game objects built with placeholders are only the packager's
  reference (they are never shipped; a game built with them stops at start, because the sound player checks the envelope
  table, `docs/sound.md`).
- `assets_sha1` in the payload's `manifest.txt` (the SHA-1 of the real byte ranges, which lets `swv-install` accept
  a modified dol whose build inputs are the original bytes) is a constant in `package.py` (`ASSETS_SHA1`); a build
  with real includes computes it and fails if it differs. A hash of the player's data, not the data.
- The object hash of the Windows installer (`objects_sha256`: "the compiled game code is bit-identical to the tested
  build") now leaves out the translation units that include the asset data (`objects_sha256_skip`, found by the
  dependency scan: 3 of 635); the dol bytes they are built from are checked by `assets_sha1` instead. So the check
  stays meaningful (632 units, bit for bit) and is the same whether the packager had the dol or not. The trade-off:
  a compiler difference that shows only in those three units would not be seen by the hash (the test run would).
- Nothing else of the reference compile is committed: the boundary symbols it finds are computed again in every
  packaging run from the placeholder build (they are names, the same with any include content).

### The sources

| What | Where it comes from | Pinned by |
|---|---|---|
| the decomp | `DECOMP_URL` at `DECOMP_COMMIT_FULL` (public; the pipeline's `DECOMP_SOURCE` fetches it with the job token) | commit, `installer/pins.py` |
| the undub patcher (vendored into the packages) | `UNDUB_URL` at `UNDUB_COMMIT_FULL` | commit, `installer/pins.py` |
| aurora | the submodule `extern/aurora` (GitHub, upstream `main`) | commit, in this repository |
| Dawn, SDL3 (the platform part's dependencies) | aurora's CMake (`AuroraDawnProvider.cmake`, `AuroraSDL3Provider.cmake`): GitHub archives | commit / tag (no file hash: GitHub archives are made on request, their bytes are not guaranteed) |
| SQLite, Dear ImGui | `cmake/aurora.cmake`, aurora's CMake | URL + SHA-256 |
| fmt, xxHash, Tracy | aurora's CMake | git tag |
| Python with Tk, LLVM for Windows, appimagetool, AppImage runtime, xwin, the licence texts | `installer/fetch_deps.py` | URL + SHA-256, `installer/pins.py` |
| Microsoft's CRT and Windows SDK | `xwin --accept-license splat` (only with `ACCEPT_MICROSOFT_LICENCE=yes`) | xwin's own manifest (the current Visual Studio release's); not pinned further |
| the build image and its packages | `archlinux:base-20261122...` by digest; packages from the Arch Linux Archive snapshot of 2026-11-22 | digest, date |

`installer/fetch_deps.py --dir DIR` downloads (or checks) every file; a developer can name a folder of earlier
downloads. `package.py --downloads DIR` takes them from there.

### Windows: cross-built on Linux, as the developers do

The Windows job is a Linux job that cross-compiles with clang-cl and lld-link against the `xwin` splat
(docs/windows_build.md), the same as every Windows build of the port so far. Chosen over GitLab's hosted Windows
runner (the Sakura Wars 1 port's way) because it is the build that has actually been made and tested many times
(the Windows runner would need a Visual Studio Build Tools based build of Dawn, aurora and the port that has never
been tried), it runs in the same pinned image as the Linux job, it is reproducible (the objects of the game built
by the bundled compiler are bit-identical across machines), and it needs no Windows-only packaging tool (the one
program is our own self-extracting format, built on Linux). The price: accepting Microsoft's licence for xwin is
the project's explicit act (`ACCEPT_MICROSOFT_LICENCE`), and the splat is whatever Microsoft serves on the day of a
cold cache (cached afterwards, per pins).

### Linux: which machine builds, and SDL3

Considered: building the Linux platform part in an old distribution (Debian 12) so that the glibc baseline becomes a
build fact. Not chosen: Debian 12's clang is 14, too old for Dawn's C++20 (it would need LLVM's apt repository and a
newer CMake: more moving parts that were not tried, and no container runtime here to try them). Kept: Arch Linux,
the development distribution, pinned by image digest and package snapshot, and `package.py`'s enforced symbol
baseline (glibc 2.34 by symbol name, its own C++ runtime; docs/installer.md, "glibc / libstdc++ baseline").

**SDL3** (the open decision of session 12): release builds now link SDL 3 (aurora's pinned tag 3.4.20, from
source) **statically** into the platform part (`cmake/aurora.cmake`, `SWV_RELEASE_BUILD` on Linux). The installed
game then needs no SDL 3 package at all. That is the choice that runs on the widest set of current distributions:
Debian 12, Ubuntu 22.04 and 24.04 have no SDL 3 package, and distributions that do may have an older one than the
headers the port was built with. SDL loads X11, Wayland, PulseAudio / PipeWire / ALSA and Vulkan with `dlopen`, so
the game uses what the desktop has; the preflight's package hint names those 32-bit libraries instead of SDL 3.
Known gap: the build machine has no 32-bit libdecor, so SDL is built without libdecor (on GNOME under Wayland the
window has no server-side decorations; X11 and other compositors are unaffected). Developer builds (`build-g`)
keep the system's SDL 3.

### Durations

Measured on the development machine (16 threads, NVMe), `tools/ci_build.sh` from a fresh clone, no cache, no
ccache: Linux 5 min 13 s for the release build (2,331 steps, Dawn included) + 53 s packaging; Windows 6 min 42 s
build + 75 s packaging (two reference compiles of the game with the cross compiler). Each build folder is about
1.8 GB. An 8-vCPU hosted runner should need two to three times that, plus the downloads (Dawn's source archive,
SDL3, LLVM ~280 MB, the Python archives ~60 MB, xwin's Microsoft files ~700 MB on Windows). With the cache
(dependency sources, ccache, downloads) later runs are much shorter.

## Pipeline pre-warm list

`platform/gfx/pso_list.txt` lists the render-pipeline configurations the game uses (GX render state only, no game
data; `docs/gfx_bridge.md`, "Pipelines and caches"). The build and `package.py` turn it into
`initial_pipeline_cache.db`, which the game compiles in the background at start, so that a first run on a new
machine (above all on Direct3D 12) does not show black or half-drawn scenes while shaders compile. It is made by a
developer from coverage runs and committed; the release pipeline only converts it (no game file needed).

It must be regenerated when the **pipeline stamp** changes: an aurora update or a patch that changes
`lib/gx/pipeline.hpp`, `lib/gx/gx.hpp` or `lib/gfx/clear.hpp` (the build prints `swv: pipeline cache stamp ...`,
`<build>/pso_stamp.txt`; the build then warns "the pre-warm list must be regenerated" and makes no `.db`, and
`package.py` stops). It is worth regenerating as well after changes that make the game draw differently (new
render settings, new shader options), which add configurations the list does not have yet. Commands (Linux,
build-g current, game data at `$SWV_DATA`):

```sh
cmake --build build-g                                       # pso_stamp.txt and the game of the current tree
SWV_DATA=/path/to/files tools/dev_runs/pso_coverage.sh      # 34 autoplay runs, PSO_JOBS (4) at a time, ~30 min
python3 tools/pso_list.py collect platform/gfx/pso_list.txt \
    "${SWV_RUN_DIR:-/tmp/swv_runs}"/pso/*/user/cache/pipeline_cache.db --stamp-file build-g/pso_stamp.txt
python3 tools/pso_list.py check platform/gfx/pso_list.txt --stamp-file build-g/pso_stamp.txt
git add platform/gfx/pso_list.txt
```

`pso_coverage.sh` runs the title, New Game (render scale 1 and 2, i.e. without and with the text edges), the
Free & Easy Day, every battle 2001-2014 and the ADV parts between them with the autoplay and the win cheat, each
from empty caches in its own folders; `--merge platform/gfx/pso_list.txt` on `collect` keeps rows of the old list
when it has the same stamp. Release notes: say whether the list was regenerated for the release.

## Developer equivalents

```sh
tools/ci_build.sh linux                      # what the pipeline's linux job does (downloads into .ci/)
XWIN_DIR=~/.cache/xwin-x86 tools/ci_build.sh windows
DOWNLOADS=/path/to/downloads tools/ci_build.sh linux   # earlier downloads, each checked by SHA-256
python3 installer/tests/selftest.py          # the checks job's tests
```

The usual developer flow (`tools/build_release.sh` with the real asset includes, then `installer/package.py`) is
unchanged; `package.py --downloads DIR` replaces the separate `--python-archive`, `--llvm-win`, ... options.

"""Everything a release is built from that is not in this repository, in one place: name, URL, SHA-256.

installer/fetch_deps.py downloads (or checks) the files; installer/package.py checks them again where it takes
them; the pipeline takes the source commits from here (tools/ci_build.sh reads them with a one-line Python call). To move
to a newer one, change its line here (and its SHA-256), nothing else.

Not here, because the port's build pins them itself: the aurora submodule (its commit in this repository) and what
CMake fetches for it (cmake/aurora.cmake and extern/aurora/cmake/*.cmake: Dawn by commit archive, SDL3 by
commit/tag archive, SQLite and Dear ImGui by URL + SHA-256, fmt / xxHash / Tracy by git tag).
"""

# ---- sources (pushed commits of public repositories)
DECOMP_URL = "https://gitlab.com/johnny-d-cat-group/sakura-wars-v-decomp.git"
DECOMP_COMMIT_FULL = "bde3826e80fefdbda1632b18a0684aa69de63211"   # branch pc-port (pushed)
UNDUB_URL = "https://gitlab.com/johnny-d-cat-group/sakura-wars-v-wii-undub.git"
UNDUB_COMMIT_FULL = "b91202bbbfd6c18da9ea6234c815f2151bedcc4d"    # branch main (pushed)

# ---- files: key -> (file name, URL, SHA-256)
PBS_RELEASE = "20261110"
_PBS = f"https://github.com/astral-sh/python-build-standalone/releases/download/{PBS_RELEASE}/"
_PBS_RAW = f"https://raw.githubusercontent.com/astral-sh/python-build-standalone/{PBS_RELEASE}/"
FILES = {
    # Python with Tcl/Tk for the installer's window (python-build-standalone; SHA-256 from the release's SHA256SUMS)
    "python-linux": ("cpython-3.12.16+20261110-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz",
                     _PBS + "cpython-3.12.16%2B20261110-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz",
                     "6a9e62dad033790aef722dbd370e0ce76ce17b73627ba3ae679f537049350b39"),
    "python-windows": ("cpython-3.12.16+20261110-x86_64-pc-windows-msvc-install_only_stripped.tar.gz",
                       _PBS + "cpython-3.12.16%2B20261110-x86_64-pc-windows-msvc-install_only_stripped.tar.gz",
                       "355ee61b8207b91574491b1c6dc9b0ebb4408fc56bfafe498f3ef439314b52dc"),
    # the compiler the Windows installer bundles (LLVM's own release; SHA-256 = GitHub's digest of the asset)
    "llvm-windows": ("clang+llvm-23.1.5-x86_64-pc-windows-msvc.tar.zst",
                     "https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.5/clang%2Bllvm-23.1.5-x86_64-pc-windows-msvc.tar.zst",
                     "b2be33385ddc86e83511417a060de927ae8b09d1f3017cc3cdce5c73cd5029d7"),
    "llvm-licence": ("LLVM-23.1.5-LICENSE.TXT", "https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-23.1.5/LICENSE.TXT",
                     "8d85c1057d742e597985c7d4e6320b015a9139385cff4cbae06ffc0ebe89afee"),
    # the AppImage (the same releases as the Sakura Wars 1 port's packaging)
    "appimagetool": ("appimagetool-1.9.1-x86_64.AppImage",
                     "https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage",
                     "ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"),
    "appimage-runtime": ("appimage-runtime-20251108-x86_64",
                         "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64",
                         "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"),
    "appimage-runtime-licence": ("appimage-runtime-20251108-LICENSE",
                                 "https://raw.githubusercontent.com/AppImage/type2-runtime/20251108/LICENSE",
                                 "aa154fc9070614bbe7921f89db11efd1dba7a1f3a41685958110e2230f9c0ca1"),
    # xwin, which downloads Microsoft's CRT and Windows SDK for the Windows cross build (only when the Microsoft
    # licence has been accepted: .gitlab-ci.yml, ACCEPT_MICROSOFT_LICENCE)
    "xwin": ("xwin-0.10.0-x86_64-unknown-linux-musl.tar.gz",
             "https://github.com/Jake-Shadle/xwin/releases/download/0.10.0/xwin-0.10.0-x86_64-unknown-linux-musl.tar.gz",
             "d870eb4b2f390878af6da1ccd3cf321d22fcb72720984853b4be732ae597fc88"),
}
# the licences of what is linked into that Python, from the project's repository at the release's tag, and Tk's own
_PBS_LICENCES = {
    "LICENSE.bdb.txt": "3bdff06e69991c94664f2ef5c5f8096f60b7dbec071756ea6cc26b445e06ec5b",
    "LICENSE.bzip2.txt": "1f38bbc7caacafd65169276d759c0d88c991b753b643ce35d0e45ea1971dd441",
    "LICENSE.expat.txt": "122f2c27000472a201d337b9b31f7eb2b52d091b02857061a8880371612d9534",
    "LICENSE.libX11.txt": "2daec087a88e7c9b8082557cdeebad5bbb8155a4137472f0b22e269cd99d0c1e",
    "LICENSE.libXau.txt": "56abe29bb1d9806a9e04fa9f80fed2c0f18027594df3f098148d814aef6bddfa",
    "LICENSE.libedit.txt": "29cea33c32bbc9785142386377915612a2fa786482c46843383384aded2e09b1",
    "LICENSE.libffi.txt": "deaf3a42effb551a5b140fa9afefed183a27f1341c6d1bf430d106a5e6931fc0",
    "LICENSE.liblzma.txt": "9a4062de0a2c388a98cf35a35d348b62fa97c838a71c3c28ee1a2d7d0a565b02",
    "LICENSE.libuuid.txt": "122ee1f7e258f2c3c0e538a75c037684f420454bf3850ddc74ce750bbf5fe86b",
    "LICENSE.libxcb.txt": "c5ffbfeaa501071ceeb97b7de2c0d703fdaa35de01c0fb6cbac1c28453a3e9fd",
    "LICENSE.mpdecimal.txt": "669512af7219f58be03a398766d7c9da11a3b3df9d3f05cb74c5ceca25c8da3b",
    "LICENSE.ncurses.txt": "87a4c4442337b8968ef956031c406b74f9cb7149b7ba87311bdaba534816201c",
    "LICENSE.openssl-3.txt": "7d5450cb2d142651b8afa315b5f238efc805dad827d91ba367d8516bc9d49e7a",
    "LICENSE.sqlite.txt": "38bef3d28b24f145ea293bd3b6eb4b20396982abc8303128fb493986ea5bc719",
    "LICENSE.tcl.txt": "c0a69a2bfd757361ec7e6143973b103c90409316b49e9c88db26ad6388e79f16",
    "LICENSE.tix.txt": "3ac5cdd0bef6c43ce34c6a7ced452081d9e5a0bf94082b9f9147d23ec9e214f5",
    "LICENSE.zlib-ng.txt": "6c9f0d975b41afaa34d22f55bb8986ce69e5cb7ad327cb2b28820cd425edf5ee",
    "LICENSE.zlib.txt": "e32ff4e00d9d94930537635291da39e7e612703334bf6fde8c7f1686fe8a45a2",
    "LICENSE.zstd.txt": "7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8",
}
for _name, _sha in _PBS_LICENCES.items():
    FILES["pbs-licence:" + _name] = (_name, _PBS_RAW + _name, _sha)
FILES["pbs-licence:tk-9.0.4-license.terms"] = ("tk-9.0.4-license.terms", "https://raw.githubusercontent.com/tcltk/tk/core-9-0-4/license.terms",
                                               "2cde822b93ca16ae535c954b7dfe658b4ad10df2a193628d1b358f1765e8b198")
LLVM_WINDOWS_DIR = "clang+llvm-23.1.5-x86_64-pc-windows-msvc"   # the archive's top folder (fetch_deps.py unpacks part of it)

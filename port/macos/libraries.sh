#!/bin/sh
# port/macos/libraries.sh: the libraries of a release, built from their own release archives for older systems.
#
#   sh port/macos/libraries.sh SDL3-N.tar.gz sdl2-compat-N.tar.gz ffmpeg-N.tar.xz WORK OUT
#
# Build SDL and FFmpeg for the minimum macOS in lowest_system.py. Homebrew's run only on the macOS version they were
# made for or a later one, and its FFmpeg brings a dozen more libraries. This FFmpeg has only the game's decoders (LGPL).
# Get the archives from their projects' release pages and check them first. Nothing is fetched here.
# WORK has to be new or empty. OUT gets the libraries, their licenses and notes.
# Then run python3 port/macos/bundle.py --libraries OUT.
#
# Install cmake, ninja and molten-vk with Homebrew. bundle.py checks the minimum system of the copied MoltenVK too.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
stop() { echo "libraries.sh: $*" >&2; exit 1; }
[ $# -eq 5 ] || stop "usage: libraries.sh SDL3-N.tar.gz sdl2-compat-N.tar.gz ffmpeg-N.tar.xz WORK OUT"
for archive in "$1" "$2" "$3"; do [ -f "$archive" ] || stop "not there: $archive"; done
MACOS=$(python3 "$here/lowest_system.py")
export MACOS
mkdir -p "$4" "$5"
[ -z "$(ls -A "$4")" ] || stop "the work folder is not empty: $4"
work=$(cd "$4" && pwd)
out=$(cd "$5" && pwd)

# cmake's build of one archive: NAME ARCHIVE OPTIONS...
build() {
    name=$1 archive=$2
    shift 2
    mkdir "$work/$name"
    tar -xzf "$archive" -C "$work/$name" --strip-components=1
    { cmake -S "$work/$name" -B "$work/$name-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOS" -DCMAKE_INSTALL_PREFIX="$work/installed" "$@" &&
        cmake --build "$work/$name-build" -j 4 && cmake --install "$work/$name-build"; } > "$work/$name.log" 2>&1 ||
        { tail -n 20 "$work/$name.log" >&2; stop "$name does not build (its output: $work/$name.log)"; }
    cp "$work/$name/LICENSE.txt" "$out/$name-licence.txt"
}
build SDL3 "$1" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
# sdl2-compat needs the SDL3 we just installed under WORK.
build sdl2-compat "$2" -DCMAKE_PREFIX_PATH="$work/installed" -DSDL2COMPAT_TESTS=OFF
# sdl2-compat looks for SDL3 beside itself under the unversioned name.
cp -L "$work/installed/lib/libSDL3.0.dylib" "$out/libSDL3.dylib"
cp -L "$work/installed/lib/libSDL2-2.0.0.dylib" "$out/"
# The decoder build reads the exported MACOS target and checks for unexpected dependencies.
sh "$here/../library/film_decoder_build.sh" mac "$3" "$work/ffmpeg" "$out" --jobs 4
moltenvk=${HOMEBREW_PREFIX:-/opt/homebrew}/opt/molten-vk
cp -L "$moltenvk/lib/libMoltenVK.dylib" "$out/"
cp "$moltenvk/LICENSE" "$out/MoltenVK-licence.txt" 2>/dev/null || stop "no licence text of MoltenVK in $moltenvk"
ls "$out"

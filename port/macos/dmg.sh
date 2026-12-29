#!/bin/sh
# port/macos/dmg.sh VERSION: the disk image testers download, from the application bundle.py made
# (build/port/macos/Halo 2 Enhanced.app). The image holds no game files. Build in a folder whose path says nothing about
# you: paths can end up inside programs.
set -e
cd "$(dirname "$0")/../.."
version=${1:?usage: dmg.sh VERSION}
app="build/port/macos/Halo 2 Enhanced.app"
llvm=$(brew --prefix llvm@22)/bin
stage=build/port/macos/dmg
image=build/port/macos/halo2-enhanced-mac-arm64-$version.dmg
rm -rf "$stage"
mkdir -p "$stage"
cp -R "$app" "$stage/"
copy="$stage/Halo 2 Enhanced.app"
# debug information is large and names the folders of the Mac that built it
"$llvm/llvm-strip" --strip-debug "$copy/Contents/Resources/game.elf"
for f in "$copy/Contents/MacOS/loader" "$copy/Contents/MacOS/xiso" "$copy/Contents/MacOS/options" \
    "$copy/Contents/MacOS/Halo 2 Enhanced"; do
    strip -S "$f"
done
for f in "$copy"/Contents/Frameworks/*.dylib "$copy/Contents/MacOS/loader" "$copy/Contents/MacOS/xiso" "$copy/Contents/MacOS/options" "$copy"; do
    codesign --force --sign - "$f" 2>/dev/null
done
codesign --verify --deep --strict "$copy"
# no path with the builder's name in it: a source file's own path (__FILE__) lies in the game's texts, and in the names
# the compiler gives those texts
named=$(LC_ALL=C grep -rlaF -e "$HOME/" -e "Users?1$(id -un)?1" "$copy" || true)
if [ -n "$named" ]; then
    echo "dmg.sh: these hold the path of your home folder; build in another one, such as /Users/Shared/halo2-port:" >&2
    echo "$named" >&2
    exit 1
fi
ln -s /Applications "$stage/Applications"
cp LICENSE "$stage/LICENSE.txt"
system=$(plutil -extract LSMinimumSystemVersion raw "$copy/Contents/Info.plist")
cat > "$stage/READ ME FIRST.txt" <<END
Halo 2 Enhanced for Mac, test build $version. Very early: expect faults.

WHAT YOU NEED
- An Apple Silicon Mac (M1 or later) with macOS $system or later.
- Your own copy of Halo 2 for the original Xbox: the disc image (ISO), or a folder with default.xbe and maps.
  Nothing of the game is in this download, and we can't help anyone find it.
- About 5 GB of free room if you use an ISO (the game is copied out of it once).

HOW TO START
1. Drag "Halo 2 Enhanced" onto Applications.
2. Open it. macOS will refuse the first time, because the app is not notarised by Apple. Then open
   System Settings, Privacy & Security, scroll down and choose "Open Anyway".
   If it still will not start: in Terminal, xattr -dr com.apple.quarantine "/Applications/Halo 2 Enhanced.app"
3. Choose your disc image or game folder when it asks.

CONTROLS
A DualSense over USB works (cross = A, circle = B, Options = Start), or keyboard and mouse.
Full screen: Option+Return.

WHAT TO EXPECT
A window before the game has the choices: the picture's size, 60 or 120 frames a second, and the preset "OG Xbox", which
is the game as it was on the Xbox. 120 needs a display that can show it and a fast Mac.
New, and off until you choose them in that window: stencil shadows, brighter gunfire and plasma, and a longer draw distance. Stencil
shadows are the newest and least tried: in some cutscenes faces turn very dark, edges can look jagged, and crowded fights
can drop frames.
In the campaign's pause menu, FIELD OF VIEW goes from 70 to 110 with left and right (not with "OG Xbox"). For that alone, take "Halo 2 Port". The two keep their saves and settings apart.
Every campaign level has been started on one Mac (M3 Pro) by a script. Only the first ones have been played by hand.
System link is new: it has been tried between copies on one Mac, not yet between two computers.
The first visit to a place can stutter while shaders are made. The first start can take half a minute.

REPORTING
Say your Mac's model and macOS version, and attach
~/Library/Application Support/Halo 2 Enhanced/logs/halo2.log
(read it first: it holds the path of your game folder, which may include your user name).

SOURCE AND LICENCES
The port is GPL-3.0-or-later (LICENSE.txt). It is not affiliated with Microsoft or Bungie.
Source: https://github.com/Scarlet-Noble/halo2-enhanced
END
if [ -f "$copy/Contents/Resources/film-decoder.txt" ]; then # bundle.py --libraries
    cat >> "$stage/READ ME FIRST.txt" <<END
The app carries these libraries under their own licences, which are in its folder Contents/Resources (SDL3 and
sdl2-compat: zlib; MoltenVK: Apache 2.0; FFmpeg: LGPL 2.1 or later). FFmpeg's source is attached to the same release.
END
else
    cat >> "$stage/READ ME FIRST.txt" <<END
The app carries these libraries, built by Homebrew, under their own licences (FFmpeg, x264 and x265: GPL;
LAME and mpg123: LGPL). Their source is attached to the same release.
END
fi
for l in "$copy"/Contents/Frameworks/*.dylib; do basename "$l"; done >> "$stage/READ ME FIRST.txt"
rm -f "$image"
hdiutil create -quiet -volname "Halo 2 Enhanced" -srcfolder "$stage" -format UDZO "$image"
echo "$image"
shasum -a 256 "$image"

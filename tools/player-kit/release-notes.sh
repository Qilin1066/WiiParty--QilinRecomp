#!/bin/sh
# The text of a release's page, the same whichever system's workflow makes
# the release first (one download per system):
#   tools/player-kit/release-notes.sh <version>
set -eu
version=$1
cat <<TEXT
Wii Party in one download for each system. You need your own copy of the game, the USA release, revision 0 (SUPE01). Another region or revision (Europe, Japan, Korea) is recognised but can't be built yet: it needs a library plan of its own (see the README). The disc can be an image (.rvz, .wia, .wbfs, .iso, .gcz or .ciso) or the folder you extracted it into with Dolphin (the one holding sys and files). The download reads .rvz and .wia itself; for the encrypted .wbfs, .iso, .gcz and .ciso, the launcher on Windows downloads Dolphin's disc tool once and runs it in the background; on Linux it uses an installed Dolphin; on a Mac, convert the image to .rvz in Dolphin first, or extract the disc there. Nothing is uploaded. On Linux, those four need an installed Dolphin (Flatpak or your distribution's package), or convert the image to .rvz once (Dolphin: right-click the game, Convert File). Choose it in the launcher, or drag it onto the window, and it builds the game from it: its first build compiles all of the game's code, the board games and every minigame, which takes a while (see the README). No game data is in the downloads.

| System | Download |
|---|---|
| Windows | WiiParty--QilinRecomp-$version-windows-x64.zip |
| Linux | WiiParty--QilinRecomp-$version-linux-x86_64.tar.gz, -linux-arm64.tar.gz |
| Mac (and iPad through it) | WiiParty--QilinRecomp-$version-macos.dmg |
| Android (experimental, ARM64) | WiiParty--QilinRecomp-$version-android.apk |

On Windows: unzip it, open the folder and double-click Play Wii Party.

On Linux: unpack it and double-click Play Wii Party. The arm64 tarball is for ARM computers such as a Raspberry Pi 4 or 5 (64-bit Raspberry Pi OS only).

On a Mac (macOS 14.5 or newer, Apple silicon or Intel): open the dmg and drag Wii Party onto Applications, then open it. The app isn't signed by an Apple developer account, so the first time macOS stops it: open System Settings, Privacy & Security, click Open Anyway beside the app's name and confirm; macOS asks only once. The game is compiled with Apple's own compiler: if the Mac doesn't have Apple's command line tools yet, the app offers Apple's installer.

On Android (experimental: Android 13 or newer, an ARM64 phone or tablet with a Vulkan 1.3 driver): install the APK on the phone (Android asks you to allow installs from your browser or file manager), choose your extracted disc's folder (the one holding sys and files; the app takes an extracted folder only) and tap Build game: the phone builds the game from your disc with the compiler the app carries, which takes a while and needs several GB of free space. Then tap Play.

Changes: CHANGELOG.md.
TEXT

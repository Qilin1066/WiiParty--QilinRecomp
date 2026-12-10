#!/bin/sh
# The text of a release's page, the same whichever system's workflow makes
# the release first (one download per system):
#   tools/player-kit/release-notes.sh <version>
set -eu
version=$1
cat <<TEXT
Wii Party in one download for each system. You need your own copy of the game (the USA release, revision 0: SUPE01), as a disc image (.wbfs, .iso or .rvz) that your own Dolphin unpacks, or extracted into a folder with Dolphin (Properties, Filesystem, Extract Entire Disc). Choose it in the launcher, or drag it onto the window, and it builds the game from it: its first build compiles all of the game's code, the board games and every minigame, which takes a while (see the README). No game data is in the downloads.

| System | Download |
|---|---|
| Windows | WiiParty--QilinRecomp-$version-windows-x64.zip |
| Linux | WiiParty--QilinRecomp-$version-linux-x86_64.tar.gz, -linux-arm64.tar.gz |
| Mac (and iPad through it) | WiiParty--QilinRecomp-$version-macos.dmg |

On Windows: unzip it, open the folder and double-click Play Wii Party.

On Linux: unpack it and double-click Play Wii Party. The arm64 tarball is for ARM computers such as a Raspberry Pi 4 or 5 (64-bit Raspberry Pi OS only).

On a Mac (macOS 14.5 or newer, Apple silicon or Intel): open the dmg and drag Wii Party onto Applications, then open it. The app isn't signed by an Apple developer account, so the first time macOS stops it: open System Settings, Privacy & Security, click Open Anyway beside the app's name and confirm; macOS asks only once. The game is compiled with Apple's own compiler: if the Mac doesn't have Apple's command line tools yet, the app offers Apple's installer.

Changes: CHANGELOG.md.
TEXT

# WiiParty--QilinRecomp

A static recompilation of **Wii Party** (Nintendo / NDcube, 2010), disc `SUPE01` (USA, revision 0), into portable C++23 with a Vulkan 1.3 renderer, for 64-bit Windows, Linux and macOS on x86-64 or ARM64, and for the iPad through the Mac download. The executable is `wiiparty`. Any GPU with a Vulkan 1.3 driver is in scope, down to the Raspberry Pi 4 and 5 at the game's native resolution (Mesa 24.3+). Macs run it through MoltenVK.

It is one of the QilinRecomp Wii projects and started from the runtime of the family's Wii Sports / Wii Play / Wii Sports Resort project, which it shares: the recompiler, the Revolution SDK's natives (OS, DVD, NAND, VI, WPAD, AX/DSP sound), the GX renderer, input, Miis, settings and the menu.

> **No game data is included, and none ever will be.** You need your own copy of Wii Party: the USA release, as a disc image (`.rvz`, `.wia`, `.wbfs`, `.iso`, `.gcz`, `.ciso`) or extracted from your disc. The tools read `main.dol` and the disc's files from a path you give them; nothing here decrypts a disc.

## Your disc

**Expanded disc inputs.** RVZ and WIA support bzip2 compression, and the launcher accepts the extracted `DATA` folder or `sys/main.dol`. A later `SUPE01` revision can use the supported build when its `main.dol` matches exactly. Other executables and regional builds need their own library plans.

WIA and RVZ images support bzip2 compression.

Point the launcher at the extracted folder with `sys/` and either `files/` or `root/`, or its enclosing folder if the data is in `DATA/`.

Another revision of a supported disc ID can use the existing build if its `main.dol` matches exactly. This verifies the executable. Other disc files in that revision may differ. For a different executable, the plan generator accepts the extracted release with `identify_libraries.py --alternate`. It records that executable's hash in the plan, which the lifter checks before using it.

| Game | Release | Disc ID | Revision | `main.dol` SHA-256 | Standing |
|---|---|---|---|---|---|
| Wii Party | USA | `SUPE01` | 0 | `f8f46694f942ded88fa6952ca5f93701100d304d63407978d4c700c1bdceab6c` (SHA-1 `93b41984897b3f1622dcf56a56d89b56a85bb47f`) | supported: played and checked here |
| Wii Party | Europe, Japan, Korea (`SUPP01`, `SUPJ01`, `SUPK01`), or a revision with a different executable | | any | | not officially supported, and not buildable yet: it needs a library plan of its own (its `main.dol` and its REL modules); please report yours with its SHA-256 |

No Wii Party build is described from a decompilation.

The supported releases are the ones played and checked here. Another region or revision of the same game is not refused from its image's header: it is unpacked, and `qilin identify` then names it with its `main.dol`'s SHA-256 and says whether every SDK function the game needs was found in it by its shape. It can't be built until it has a library plan of its own (`data/SUPP01_00/plan.tsv` for a European revision 0, covering its REL modules too (they still use the supported build's plan)); with one it would be an **experimental** build: the game's description with that build's own addresses, and what is known only of the supported build (control and engine addresses found by hand) off until found. Please report such a disc, with the SHA-256 identify gives, in an issue. Once a plan for it is in `data/<ID>_<revision>/`, `qilin identify` accepts that disc (`"checked": false`), and the downloads lift it with it: their lift step takes the plan of `main.dol`'s own build from the kit's plans (`qilin lift --plans`), and `qilin lift` refuses the supported build's plan for any other build.

- **Saves:** one folder whatever the disc's region, in the game's data folder (below, "Settings"): `nand/title/00010000/53555045`, for `SUPE`, `SUPP`, `SUPJ` and `SUPK` alike, so a save carries over between regions; the game is still told its own home. Whether another region's game accepts a USA save is still to confirm.
- **Another region's console:** the console the game sees follows its disc's region: the product area (Japan 0, USA 1, Europe 2, Korea 7), and on a European disc a EuRGB60 console (`SCGetEuRgb60Mode` 1, `VIGetTvFormat` EuRGB60 and the low-memory video mode (`0x800000CC`) is 5, EuRGB60), so it runs at 60 Hz like the others. The languages offered are the game's description's (USA: English, French, Spanish); a disc of another region gets its region's (Europe: English, German, French, Spanish, Italian, Dutch; Japan: Japanese; Korea: Korean).
- **File types:** a disc image (`.rvz`, `.wia`, `.wbfs`, `.iso`, `.gcz` or `.ciso`), or the folder you extracted the disc into with Dolphin (the one holding `sys` and `files`). Nothing to install, and nothing is uploaded.
- **How they are read:** `.rvz` and `.wia` images keep the game's data unencrypted, and this download reads them itself; for the encrypted ones (`.wbfs`, `.iso`, `.gcz`, `.ciso`), which this project never decrypts, the launcher downloads Dolphin's disc tool once (Dolphin 2609 from dolphin-emu.org, checked against its SHA-256 and kept in `qilin/tools` in your data folder for every QilinRecomp game) and runs it in the background, Dolphin being free software under the [GPL, version 2 or later](https://github.com/dolphin-emu/dolphin/blob/master/COPYING) ([source](https://github.com/dolphin-emu/dolphin)) and no part of this download. That is on Windows. On Linux, which has no Dolphin download to fetch, those four need an installed Dolphin (Flatpak or your distribution's package). On a Mac, whose Dolphin comes without the disc tool, convert the image to `.rvz` once (Dolphin: right-click the game, Convert File), or extract the disc in Dolphin; both work on Linux too.
- **From your own console:** dump your disc with your Wii as in [Dolphin's guide to ripping games](https://dolphin-emu.org/docs/guides/ripping-games/) (Dolphin's Properties, Info tab, shows the disc's ID and revision).
- **Checking a dump:** the launcher checks it when you choose it, and so can you, in the download folder: `kit\qilin.exe identify <image or folder> --json --build "Wii Party (USA)"` (`kit/qilin` on Linux and macOS). An image is checked by its disc header (ID and revision), the unpacked disc by `sys/main.dol`'s SHA-256 (above). The right disc says `This is Wii Party (USA), disc SUPE01 revision 0: the right disc.`; anything else says what it is and what is needed, for example a European disc's folder says `This is Wii Party (Europe and Australia), disc SUPP01 revision 0, main.dol SHA-256 … (SHA-1 …): a build that isn't officially supported (this project supports Wii Party (USA), disc SUPE01 revision 0).`, then whether its SDK was found and the library plan it needs

## Status

**Early: the menus work and a first minigame plays to its end; most of the game isn't checked yet.**

| Part | State |
|---|---|
| Recompiler: Broadway decoder, function discovery, lifter, differential test | ✅ the family's Wii tools |
| `main.dol`: library plan (`data/SUPE01/plan.tsv`), SDK symbols | ✅ lifted whole (7,459 functions); 200 of the SDK functions the runtime replaces are found |
| Relocatable modules (`files/rel/*.rel.lz`: the scenes, the menus, ~100 minigames) | ✅ all 115 lift (206,097 functions, no stubs), each at a place of its own; linked natively by OSLink ([docs/modules.md](docs/modules.md)) |
| Boot to the title screen and menus | ✅ safety screen, title screen, the host's introduction, the main menu, Minigames → Free Play: players, Miis, CPU skill, minigame type, the 4 Player list, the instructions |
| Minigames, party modes | ✅ Derby Dash (mg400) and Flap Hurdles (mg405, which rewinds processes to checkpoints: [coroutines.cpp](party/src/coroutines.cpp)) play through to their podiums; Free Play's other minigames run to their results in a scripted sweep (`tools/check/minigame_sweep.py`), apart from two Pair puzzles that wait for both players. Board Game Island plays its first minigame and the board's turns (the dice, Challenge Time) and Globe Trot starts its first minigame (scripted, 2026-12-18); the other party modes are in development. A build has the modules `QILIN_PARTY_MODULES` names (all of them by default) and says which one the game wanted if it lacks it |
| Miis (the family's collection as the console's Mii database) | ✅ the starter Miis on the title screen, in Mii selection, as CPU players and as jockeys in Derby Dash; 🔧 a player's own Miis are experimental |
| Sound, input (pointer, motion, up to four players) | ✅ the pointer and buttons drive the menus (scripted, PARTY_POINTER/PARTY_INPUT); 🔧 sound plays (music-like in a PARTY_WAV capture, not listened to); motion in a minigame not checked |
| Player downloads, launcher | ✅ Windows, Linux and macOS downloads (the launcher builds the game on your computer from your own disc); 🔧 Android experimental |
| CI | 🔧 the base's workflows, warnings as errors; the game-specific jobs to adapt |

## Features

What the runtime offers (from the family's Wii runtime; each still to be checked with Wii Party):

**Picture**

- **Ultrawide:** the game's own 16:9 and beyond it, 21:9, 32:9 or the screen's own, with the HUD at the edges, in the middle or stretched, and moved in from the screen's edges by up to a quarter each way if you like.
- **Higher resolution:** the game drawn at 1x to 8x the Wii's native size, or at whatever fills the screen line for line.
- **Anti-aliasing and upscaling:** multisample anti-aliasing (MSAA, 2x, 4x or 8x: polygons' and alpha-tested cut-outs' edges smoothed), SMAA, AMD FSR 1 upscaling with adjustable sharpening, and AMD FSR 3 (temporal anti-aliasing and upscaling of the 3D scene, and its frame generation for the pictures between frames) at internal resolutions of 2x and up.
- **Sharper textures and colour:** anisotropic filtering up to 16x, and 24-bit colour in place of the console's 18-bit dither.
- **Texture packs:** replacement textures as PNG files at any size, with a dump of the game's own to start from.
- **Picture size and look:** whole multiples for the sharpest picture, fit or fill, and an optional CRT look.

**Performance**

- **High frame rates:** your display's own refresh (120, 144 Hz and above) or unlimited, with pictures drawn between the game's frames; the game's timing stays its own 60 steps a second.
- **Low-end hardware:** a Raspberry Pi 4 or 5 is the reference, at the console's own picture size.

**Play**

- **Controls:** the Wii Remote's pointer and motion (and the Nunchuk) from a mouse, a keyboard and any gamepad, including its motion sensors where it has them, or a real Wii Remote. Virtual inputs are rebound by pressing them in the settings menu.
- **Players:** up to four, each on a controller of their own.
- **Sound device:** the output chosen in the menu.
- **Save protection:** up to five earlier copies of each changed save, restored from the menu.
- **Settings menu:** in the game (F1 or Esc), pausing it, for every option above.
- **Platforms:** Windows, Linux on x86-64 and ARM64, macOS on Apple silicon and Intel, iPad through the Mac download, and experimental Android (ARM64): an APK that builds the game on the phone, or (the older way) a personal APK built on your PC.

In F1, tick **Original** to compare the original picture with your current display settings. Untick it to restore your settings.

## Playing

On a gamepad, the right stick turns the virtual Wii Remote. The left stick controls the Nunchuk. The Recentre binding resets the remote's direction and can be assigned to a controller button in F1. The Nunchuk checkbox plugs or unplugs the virtual attachment when the menu closes.

For a real Wii Remote on desktop, connect it through the operating system's Bluetooth settings, then press a button to join. F1 shows the controller and whether MotionPlus is detected. Pointing uses a powered sensor bar. The remote's own buttons, infrared dots, motion and physical Nunchuk feed the game directly, and rumble goes back to the remote.

### The downloads

Each [release](https://github.com/Qilin1066/WiiParty--QilinRecomp/releases) has a download for Windows (`WiiParty--QilinRecomp-<version>-windows-x64.zip`), Linux (`...-linux-x86_64.tar.gz`, `...-linux-arm64.tar.gz`) and macOS (`...-macos.dmg`). None holds any of the game: unpack it, open **Play Wii Party**, and choose your disc image (`.rvz` or `.wia`, read by the launcher itself; `.wbfs`, `.iso`, `.gcz` or `.ciso`, unpacked by Dolphin's disc tool, which it downloads once) or the folder you extracted the disc into (the one holding `sys` and `files`; if Dolphin made a `DATA` folder inside the one you picked, that `DATA` folder). You can also choose `sys/main.dol` inside the extracted folder. The launcher checks that it is Wii Party (USA, `SUPE01`, revision 0) and says so if it is another release or revision, then builds the game from it on your computer, once: about 10 minutes on a fast 8-core PC, half an hour or more on a slower one, and 3 GB of free space. Then click Play. The README in each download has the details (updates, removing a game, where the logs are).

To build it from the source instead, see [Building](#building), or on Windows double-click **`Play Wii Party.bat`** (it needs Visual Studio 2022 with "Desktop development with C++"), and on Linux or macOS run `./party.sh party`. Given a folder by hand, `wiiparty` also takes the one holding the disc's `DATA` folder, and says which folder it needs when it isn't given one with `sys/main.dol`.

### Android

**On Android, on the phone itself** (experimental; Android 13 or newer, an ARM64 phone or tablet with a Vulkan 1.3 driver): no PC build is needed. Download `WiiParty--QilinRecomp-<version>-android.apk` from the release and open it on the phone to install it (Android asks you to allow installs from your browser or file manager). The phone's build lifts `main.dol` and every module in `files/rel`, as the PC's does. In the app, choose your extracted disc's folder, the one holding `sys` and `files`; it is copied into the app and checked. Then tap **Build game**: the phone recompiles the game from your disc and compiles it with the compiler the app carries, which takes a while and needs several GB of free space. Then tap **Play**. The app also takes an `.rvz` or `.wia` disc image (**Choose a disc image**), which it unpacks itself; from a `.wbfs` or `.iso` image, extract the whole disc with Dolphin on a computer (right-click the game, *Properties*, the *Filesystem* tab, right-click the disc, *Extract Entire Disc*) and copy that folder to the phone. A copy or build goes on with the screen off or another app open, and a build that was interrupted carries on where it stopped. **Export saves** writes your saves, Miis and settings to a zip where you choose, and **Import saves** puts them back: do the first before uninstalling the app or changing phones. The APK is signed with the project's own key, the same in every release, so a newer release installs over it and keeps your saves. If you installed the earlier on-device preview APK (the `android-on-device-preview.1` release), uninstall it first: it was signed with another key, and Android won't install over it.

**The older way, with a PC:** an experimental Android download (as Mario Kart: Double Dash!! QilinRecomp's), `WiiParty--QilinRecomp-<version>-android-setup-windows-x64.zip`, builds a personal app from your own extracted disc on a Windows PC: extract it, open **Set up Wii Party for Android.exe**, choose the disc's folder (the one holding `sys` and `files`) and click **Create Android app**. The setup downloads Python, Java and the Android build tools it needs from their official sources, lifts `main.dol` and every module in `files/rel` with the game's plan, and builds `WiiParty-Android.apk`. Copy it and the disc's folder to the phone, install it, choose that folder in the app and tap **Play**. `...-android-arm64.zip` builds the same on Windows, Linux or macOS by hand ([Android instructions](tools/player-kit/android/README.txt)). No game code or playable app is in the downloads.

**Android disclaimer:** the phone needs a GPU driver with **Vulkan 1.3**. This ARM64 build is experimental. The touch controls can be switched off in the app, for a controller. A touch on the picture points the Wii Remote there and presses A (the overlay's **Tap** switches to pointing only). The overlay has the remote's A, B, 1, 2, −, Home and +, a stick that is the remote's cross pad (the Nunchuk's, with C, Z and its thrust, when the Nunchuk is set to always), and the desktop's motion keys: **Swing** (drag the way to swing, let go to strike), **Tilt** (hold to twist or tilt), Thrust, Flick, Shake, Sideways and Recentre. **Settings** opens the settings menu, which takes touch. One player plays by touch; others need controllers. **Back** opens the settings menu too (Quit the game is there). The game's reset and restoring a save close the game and bring you back to the app's screen; tap **Play** to start it again.

### Controls

The Wii Remote's pointer and motion are mapped to what you have: the mouse and keyboard, a gamepad's sticks, buttons and motion sensors, or a real Wii Remote. The settings menu's Controls page lists every input and rebinds each by pressing it. The defaults (gamepad buttons by an Xbox pad's names; on a Switch Pro Controller, Joy-Cons or a GameCube-style pad, A, B, X and Y are the buttons printed with those letters, and on a PlayStation pad they go by place: A is cross, B circle, X square, Y triangle):

| Wii Remote | Gamepad | Keyboard and mouse |
|---|---|---|
| Pointer | right stick (or the controller's motion sensors) | the mouse |
| A | A | left mouse button, Space |
| B | B | right mouse button, Left Shift |
| 1, 2 | X, Y | 1, 2 |
| +, − | Start, Back | Return, Backspace |
| Home | Guide, or LB + Start | H |
| Cross pad | D-pad (and the left stick, without a Nunchuk; held sideways, the left stick tilts and turns the remote) | arrow keys |
| Swing left, right, up, down | LB + D-pad left, right, up, down | J, L, I, K |
| Thrust; Nunchuk thrust | R3; none | U; O |
| Flick up, shake | none; RB | Y, G |
| Twist left, right | LT, RT | Q, E (and the mouse wheel) |
| Tilt forward, back | | F, V |
| Hold sideways (switch) | LB | Tab |
| Point at the middle (recentre) | L3 | middle mouse button, R |
| Nunchuk C, Z | | C, Z |
| Nunchuk stick | left stick (with a Nunchuk plugged in) | W, A, S, D |

Escape, F1, F3, F9 and F11 are kept for the program (below) and can't be bound. Two pad buttons held together are bound as `pad:LB+Up` in `wiiparty.ini`; a button that starts a chord (LB, Start, Back) waits a quarter of a second, or until it is let go, before it counts alone, so LB + Up swings without turning the remote sideways and Back + Start opens the settings without a − or + reaching the game.

### Settings

F1 or Esc (on a controller, Back and Start together) opens the settings menu over the paused game; closing it saves.

- **Controls:** every input of the Wii Remote and Nunchuk, rebound by pressing it; controller assignments per player; stick and trigger thresholds, pointer dead zone, rumble strength, volume and background muting, and the sound device (from the next start).
- **Display:** full screen (also F11 or Alt+Enter) and which display; picture size, smooth or sharp, SMAA, AMD FSR 1 with its sharpness, plain or a CRT look; vsync; internal resolution, anisotropic filtering, MSAA anti-aliasing (off, 2x, 4x or 8x); the graphics device; texture packs. F3 shows the frame rate, F9 captures the next frames for a bug report. 24-bit colour is enabled by default.
- **Game:** the Wii settings the game reads (language, widescreen or 4:3, mono or stereo). Previous saves lists up to five earlier copies of each changed save file ([recovery details](docs/reliability-and-recovery.md)).

The settings (`wiiparty.ini`, editable by hand), the saves (`nand/`), the pipeline cache and the log live in `qilin/wiiparty` in your per-user application data (Windows: `%LOCALAPPDATA%\qilin\wiiparty`), or in `PARTY_SAVE_DIR` when it is set, or `QILIN_SAVE_DIR` (the launcher's): the download's launcher gives it `<its folder>/wiiparty`. Send a capture (F9) or `wiiparty.log` with any bug report.

If something goes wrong, [docs/troubleshooting.md](docs/troubleshooting.md) says what helps.

### Texture packs

Replacement textures, as PNG files, drawn in place of the game's own at any size. To make a pack, set `texture_dump = true` in `wiiparty.ini` (or tick **Dump textures** on the menu's Display page), play the parts you want to change, copy the files you want from `textures/dump` to `textures/load` in the data folder, edit them keeping their names, and start the game. A file's name is the texture's identity, `<hash>_<format>_<width>x<height>.png`, the same scheme as Billy Hatcher QilinRecomp's. Packs made for the Dolphin emulator (files named `tex1_...`) work as they are, if their pictures are PNG files. **Reload texture pack** on the Display page reads the folder again while the game runs.

## Building

The whole project (recompiler, runtime and generated code) is C++23. You need CMake 3.25 or newer and one of:

| Compiler | Minimum | Notes |
|---|---|---|
| GCC | 14 | Debian 13 / Raspberry Pi OS (Trixie) and Ubuntu 24.04 (`g++-14`) have it |
| Clang | 19 | Older Clang can't use libstdc++'s `std::expected` |
| Apple Clang | Xcode 16 | |
| MSVC | Visual Studio 2022 17.10 | or Visual Studio 2026 |

CMake stops with a message if the compiler is older or the target is 32-bit. It fetches the rest at pinned versions and builds it in: SDL3, the Vulkan headers, volk, Dear ImGui, and the few source files of SMAA and AMD FSR 1 that the picture's passes are built from (pinned in `host/shaders/post/third_party.txt`). Running needs a Vulkan 1.3 driver.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

That builds the recompiler, the runtime and the tests, which need no game files. To build the game, extract the disc first (Dolphin: *Extract Entire Disc*) and give CMake its `main.dol`; the modules are read from the same disc's `files/rel`:

```sh
cmake -S . -B build-game -DCMAKE_BUILD_TYPE=Release -DQILIN_PARTY_DOL="<disc>/sys/main.dol"
cmake --build build-game --parallel --target wiiparty
build-game/wiiparty "<disc>"
```

With Visual Studio's generator (Windows) add `--config Release` to the build, and the program is in `build-game\Release\`. Or let a script do all of it: on Windows double-click `Play Wii Party.bat` (it asks for the extracted disc's folder the first time, builds, and starts the game; `Update.bat` gets the latest code and rebuilds), and on Linux or macOS run `./party.sh party` (`./party.sh --help` for its options). Each remembers the disc, and takes the folder Dolphin's *Extract Entire Disc* made (or the `DATA` folder in it).

All of the game's modules lift to about 1.2 GB of C++, which takes a long time to compile. `-DQILIN_PARTY_MODULES="boot;loading;menu;..."` builds only the ones named (the module's file name in `files/rel`); a module the game loads that isn't built stops it with a message naming it.

`-DQILIN_SANITIZE=address,undefined` builds with the sanitizers (GCC, Clang). CI builds and tests on every platform in the Status table (graphics tests under Xvfb and Mesa on Linux), runs the scheduler, save and audio tests under ASan/UBSan and the decoder sweep, and checks the committed SPIR-V shaders against their sources.

**Raspberry Pi 4** (4 GB or more, 64-bit Raspberry Pi OS based on Debian 13 "Trixie"):

```sh
sudo apt install git cmake make g++-14 libx11-dev libxext-dev libwayland-dev libxkbcommon-dev libegl-dev \
                 libasound2-dev libpulse-dev libudev-dev libdbus-1-dev
git clone https://github.com/Qilin1066/WiiParty--QilinRecomp && cd WiiParty--QilinRecomp
```

then build as above. Set the internal resolution to 1x, keep vsync on, and play full screen (F11). `tools/check/arm64_build.sh` cross-builds everything for the Pi's Cortex-A72.

## Using the recompiler

Extract `main.dol` from your disc first (`docs/dol-analysis.md` says how).

```sh
build/qilin info     path/to/main.dol [--json info.json]   # SHA-256, supported build, entry point, sections, BSS
build/qilin insns    path/to/main.dol [-o listing.txt]     # every word of the code, decoded
build/qilin cfg      path/to/main.dol [--json cfg.json]    # function discovery and control flow, summary
build/qilin coverage path/to/main.dol [--list]             # every word: code, padding, dead or unknown (exit 3 if any unknown)
build/qilin suspects path/to/main.dol                      # functions with problems, and rejected starts, for review
build/qilin lift     path/to/main.dol -o generated         # every function as C++ (or a stub saying why not); keep out of git
build/qilin lift-rel path/to/main.dol --rel <disc>/files/rel --module mg100 -o generated/rel/mg100  # one module, at its place
build/qilin identify <disc image or extracted disc folder> [--json]  # which game, disc and build it is, in words (or JSON)
build/qilin --version
```

`python3 tools/analysis/identify_libraries.py` and `hardware_access.py` list the libraries in a `main.dol` and every hardware access, `tools/check/verify_decoder.py` compares the decoder with GNU objdump over the game's code (or `--sweep` over the encoding space, which CI runs). Their output is derived from the game: don't commit it.

## Layout

| Path | What |
|---|---|
| `recomp/src/` | Recompiler: `dol` loader, `rel` (modules: LZ11, layout, linker), `sha256`, `decoder` (Broadway), `cfg` (function discovery and control flow), `lift` (the lifter), `main` (the `qilin` CLI) |
| `recomp/tests/` | Unit tests on synthetic inputs; `difftest/`: the lifter's differential test |
| `runtime/` | The guest CPU state, the 4 GB guest address space, system and error reporting for lifted code |
| `host/` | The platform layer: window, Vulkan, audio, paths, shaders |
| `party/` | The game's runtime: boot, modules, OS, DVD, VI, NAND, WPAD, GX front end and renderer, sound, settings and the menu |
| `data/SUPE01/` | `plan.tsv`: the lift / replace / drop plan for each library range |
| `tools/check/` | Decoder, picture and timing checks; the ARM64 cross-build |
| `tools/analysis/` | Library identification, hardware access, replacement checks, profiling and FIFO-log tools |
| `tools/player-kit/` | The Windows, Linux and macOS downloads, the iOS kit the Mac download carries, and the experimental Android kit (`android/`, `android-builder/`): packaging, checks, README templates; `launcher/` is the players' launcher |
| `third_party/fsr3/` | AMD FidelityFX SDK v2.4.0's licence (MIT), for FSR 3's passes compiled into `host/src/fsr3/` |
| `third_party/rhf/` | The Rhythm Heaven Fever decomp's symbols and splits (CC0), for the libraries the games share with it |
| `docs/` | Roadmap and design targets, prior art, naming, analysis and status notes |

## Versions and changes

Releases are tagged `vX.Y.Z` on GitHub, and every release is recorded in [`CHANGELOG.md`](CHANGELOG.md). The version lives in one place, `project(... VERSION ...)` in `CMakeLists.txt`, and `qilin --version` prints it. A minor bump (0.**x**) marks a milestone and a patch bump (0.x.**y**) a fix. 1.0.0 will be the first build that plays the whole game.

## Licence

All rights reserved. No licence is granted for this project's own code or documentation: nobody may use, copy, change or distribute it without the owner's explicit written permission ([LICENSE](LICENSE)). Previously released versions remain subject to the licenses under which they were distributed. `third_party/ogws/`, `third_party/rhae/` and `third_party/rhf/` (symbols and splits from the Wii Sports, Wii Play and Rhythm Heaven Fever decompilations) keep their own licence, CC0 1.0 (the `LICENSE` in each). The glyphs of the system font the runtime makes for the game (`party/src/rom_font.cpp`, standing in for the console's boot ROM font) are Daniel Hepper's font8x8, public domain. The dependencies CMake fetches keep theirs: SDL3 (zlib), the Vulkan headers (Apache-2.0 or MIT), volk (MIT), Dear ImGui (MIT), SMAA (MIT) and AMD FidelityFX FSR 1 (MIT); each download carries them under `LICENSES/`, with its compiler's (llvm-mingw, zig) and, on macOS, MoltenVK's. AMD FSR 3's passes in `host/src/fsr3/` keep their licence, MIT (`third_party/fsr3/LICENSE.txt`).

Wii Party, its code and data, belong to Nintendo and are not covered by anything here: you need your own copy, and nothing built from it may be shared.

This is an unofficial fan project, not affiliated with or endorsed by Nintendo. Nintendo, Wii and Wii Party are trademarks of Nintendo; they are used here only to name the game this project works with. The repository and its downloads carry no Nintendo artwork, logos, code or data.

## Design targets

- **Efficiency and reliability come first.** Every choice is judged by whether it makes the game cheaper to run on low-end hardware, with a Raspberry Pi 4-class board as the reference, and whether it fails loudly instead of misbehaving quietly.
- **Static recompilation, PowerPC to C++, compiled ahead of time.** No interpreter and no JIT. Hand-written C++ can override any lifted function.
- **Vulkan 1.3 only**, with a small baseline feature set, so one render path runs everywhere. GX is translated at API level.
- **One game, the family's runtime:** the SDK's natives and the renderer are the family's; Wii Party's own engine (NDcube's) is lifted, modules included.
- **Ground truth is Dolphin** running the original game.

See [`docs/`](docs/) for the roadmap and the analysis notes. Before changing anything, read [docs/shared-lessons.md](docs/shared-lessons.md): how faults are found, how improvements are judged, and what each fault taught, for all 18 sister ports.

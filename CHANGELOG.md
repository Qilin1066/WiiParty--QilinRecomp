# Changelog

All notable changes to this project are recorded here, newest first. Past entries are never rewritten.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html):

- **0.x.y** while the recompilation is being built. A **minor** bump (0.**x**) is a milestone, for example a game starting. A **patch** bump (0.x.**y**) is a fix.
- **1.0.0** will be the first build that plays Wii Party end to end.

Each release is a git tag (`vX.Y.Z`) with a matching GitHub release, which carries the downloads.

This project started from the QilinRecomp Wii runtime (WiiSports-WiiPlay--QilinRecomp, its `main` of 2026-12-10). The entries below the first heading of `[Unreleased]` are that project's history, kept for the runtime they describe. The version is set once, in `project(... VERSION ...)` in `CMakeLists.txt`, and `qilin --version` prints it.

## [Unreleased]

- This update builds the whole game once more, as at the first start; your saves and settings stay as they are.
- A data folder deep in others on Windows (some 150 characters and more) no longer keeps every save after the first from being written.
- "Restore and restart" in the middle of a save lets the game finish it first.
- Android: uninstalling the app offers to keep your saves.
- Settings cut short by a power cut or a full disk come back as they were at the last good start.
- If the drive or network folder with the game's files goes away, the game waits, says so, and goes on when it is back.
- A screenshot with little graphics memory left is left out; it could end the game.
- A short lack of memory while the compiled shaders are saved no longer ends the game.
- A key or stick that hangs as the settings menu closes no longer keeps all others from working.
- Rumble: a controller that is taken away while it rumbles stops, and short knocks are no longer lost.
- Closing the window over the settings menu in full screen keeps full screen for the next start.
- Android: the Settings button over the game is in your language.
- Pictures between the game's frames come evenly on displays of 90, 144 or 165 Hz. A graphics card that can't manage all of them draws fewer, evenly spaced, before it gives them up.
- Phones and tablets that get hot or save their battery (on an iPad: Low Power Mode) leave out the pictures between the game's frames.
- Sound: "Sound off" in the settings, and a key or button of your choice for it (Controls page).
- Sound for one ear, unequal ears or a quiet evening: the same sound on both sides (mono), a balance, and a night mode that makes loud moments quieter and quiet ones louder. All are off until you choose them.
- Display page: brightness, contrast, gamma and saturation, and a help for colour blindness in three kinds. Untouched, the picture is exactly as before.
- Three presets on the Display page: Light, Balanced and Best. They leave vsync as you set it. "Least delay" sets what makes your presses show soonest.
- "Test the controllers" on the Controls page shows what each controller sends, and its battery. Every button can be tried: the controllers leave the menu alone meanwhile, and B (Circle) held for a second ends the test.
- F3 says whether the graphics card or the processor holds the frame rate back.
- Android: choose where each touch control sits before playing.
- Android: the phone itself can rumble while you play by touch (off unless you choose it).
- The open settings menu asks much less of the graphics card while nothing changes.
- New shaders are saved as the settings menu opens and at the end, less often in play, and the window closes at once when you quit.
- Graphics memory of AMD FSR, SMAA and the pictures between frames is given back a few seconds after you switch them off.
- A little less work for the graphics card where the game copies its picture; the picture is the same.
- Texture packs: PNG files are read by a faster way. Screenshots and dumped textures no longer hold up the game.
- A troubleshooting page (docs/troubleshooting.md): what the launcher's and the game's messages mean and what helps.
- Android: with another app's window or a floating panel in front, a touch on the game makes it go on. It stood still or took no control for as long as the other window was there. A game paused like that now says so on the picture, and it no longer pauses before its first picture.
- Android: the phone's status and navigation bars no longer lie over the game.
- Android: coming back to the game from another app shows the picture again on phones whose graphics driver reports the old window in an unusual way. The game could end there.
- Android and iPad: memory only kept for later is given back when the system runs short of memory.
- When the graphics driver stops, the log says the reason the driver gives, where it gives one.
- Something the game asks to draw without saying where is left out, and the log says so. It ended the game.
- Another version of the disc: where the recompiler can't read a `switch` in the game's code, the game is built with every place it may go to, and build.log names it. Such a place could end the game.
- Sound: when the system changes to another playback device (a Bluetooth headset connecting), the game no longer stands still until that one is open.
- Steam Deck: in game mode F11 leaves the game over the whole screen, and the screen's refresh rate is left to game mode.
- Setting the game up in Recomp Launcher, or with `--setup`, says before the disc is unpacked, not minutes later, that Vulkan 1.3 or room on the drive is missing. A folder with too long a path is named as the reason when a build fails.
- Recomp Launcher no longer asks for another disc when the drive is too full to unpack the one you chose, or when Dolphin's disc tool couldn't be downloaded: it says so.
- Linux: started by a program that is an AppImage, the launcher no longer takes that program's libraries for a missing graphics driver.
- Linux: the game is compiled for one C library version (2.35) instead of your system's own. It keeps starting after Bazzite, Silverblue or SteamOS go back to an earlier image, and inside a Flatpak's or Steam's container.
- Linux on ARM64: the game is compiled for every ARM64 processor, not for the one yours is known as. Where the system doesn't offer all that processor's instructions (some Snapdragons), such a game ends with "illegal instruction".
- Linux and Steam Deck: the downloads read Nintendo's Switch 2 controllers by USB cable, with their motion (they need the system's libusb, and leave to open the controller, which the `steam-devices` rules give).
- The launcher says where the unpacked disc and the compiled files go as you choose your disc, and lets you pick another folder there.
- Reports leave out your account name in Windows' short form (`ALICES~1`), where the home folder is reached by a link, and where the name has accents, too.
- When the game froze and Windows closed it, the launcher says so.
- "This download is incomplete" is said only when a file is gone. A file that an antivirus holds for a moment is waited for.
- The launcher starts faster from FAT and exFAT drives (many USB sticks and cards): the game's files are no longer read whole each time.
- Files that Finder or Explorer leave in the download's folder no longer have the game built again.
- The first press of Enter, or of a controller's A, does what the menu's highlighted button says, in its questions too, and a key held since the game answers nothing. It did nothing where a mouse or the program itself had opened the question. The same goes for the launcher.
- Deleting a Mii on the Miis page: "Keep it" comes first and is the highlighted answer, so a second press by mistake keeps the Mii.
- Steam Deck: in game mode the full screen box in the menu shows and keeps your setting for the desktop, and no longer touches the picture.
- A real Wii Remote's pointer moves up when you point up. It went down instead, with the sensor bar above or below the screen; the mouse and other controllers were right.
- The Miis' eyes, mouths and eyebrows are always their own: now and then a Mii could have grey scribbles for eyes, another Mii each time, and more often on a slow graphics card.
- In a picture wider than the game's own, the hand is where you point: the mouse, a touch, a controller or a real Wii Remote. It was drawn, and it chose, nearer the middle than that. The main menu's panels and buttons have their own shape there too: they were stretched.
- Launcher 48: moving the files folder, or unpacked discs, to another place no longer loses the rest of a file the drive couldn't read to its end. Such a file stays where it is, and the launcher names it.

## [0.4.0] - 2026-12-27

- The settings menu and the hint at the start call Back and Start by the names on your controller: View and Menu, or Create and Options, instead of an Xbox 360 controller's.
- Android: the app speaks German, French, Spanish and Italian as well as English: your phone's language, or the one chosen for the app in Android's settings.
- Scenes with many objects ask less of the processor and the graphics card, with the same pictures: what the objects of a picture have in common (lights, matrices, colours) is sent to the graphics card once instead of once for each.
- The settings menu, its notices and its questions speak German, French, Spanish and Italian as well as English: your system's language, or the one you choose under "The menu's language" on the Game page. If a wording reads wrong in your language, tell us and it is corrected.
- Long texts and buttons in the settings menu stay inside the window, on small screens too.
- Phones and tablets: the settings menu leaves out what only a computer has (full screen, the choice of display, refresh rates of monitors, other windows).
- When the graphics driver stops or restarts (a driver update, a graphics card overheating, the PC woken from sleep), the game goes on where it was, each player with the same controller. It ended, and what wasn't saved was lost. While the driver is away (an update can take a minute), the window waits for it and can be closed. If it happens three times within two minutes, the game ends and says why.
- Windows: a texture pack's picture in a folder with half a character in its name (rare) is passed over; it ended the game.
- The game needs a little less of the processor, with the same pictures and sound: models that don't change are prepared once and kept, the console's matrix routines run faster, and the game's drawing commands take a shorter way to the graphics processor. Preparing a picture full of Miis takes about half the time (0.5 ms, where it was 1.1 ms).
- The first time you start the game, its language is your system's, if your disc has it. It was always English. A language you have chosen stays.
- Android: a new installation pauses the game while another app is in front: in split screen, under the notifications, on a call's screen. It goes on when you are back. "Pause when another app is in front" in the menu turns this on or off.
- Steam Deck: in game mode the game starts full screen. Its small window was enlarged and blurred.
- When the game stops with an error, the launcher offers "Save crash report": one file with the logs and your newest F9 capture, to send with a report. Nothing is sent by itself.
- Android: another game's disc image (.iso, .rvz) is refused after its first bytes, with the code on its disc. It was copied whole first.
- Android: "Remove the game from this device" frees the space of the disc's copy and the build. Your saves stay.
- Sound: on a Bluetooth headset whose microphone is in use, and other devices of a low sample rate, music and voices no longer have a harsh hiss or ringing over them. Every other device sounds exactly as before.
- "Previous saves" lists each copy under the date it was made on, also after your computer's clock was ahead and then set right.
- When another program (a virus scanner, a cloud folder, a backup) holds several of your saves, the message names them, those very deep in folders too. Of more than three it names two and says how many more there are.
- An extracted disc whose sys/boot.bin another program (a virus scanner, a cloud folder) holds is named as that. The file was called missing or damaged.
- A disc image that is empty, or that another program (a virus scanner, a download still running) has open, is named as that. It was called no Wii disc image. If main.dol can't be read, the message says why.
- After later updates the game is built again only when its code has changed. This update builds it once more.
- The launcher's download line and building time are wholly in German, French, Spanish and Italian. The time left was in English.
- The launcher calls a disc image damaged only when it is. A full drive or a folder that can't be written to is named for what it is.
- Windows: a download or update in the launcher that breaks off goes on where it stopped. It began again from the start.
- The launcher finishes an update that was cut off (a power cut, say) the next time you start it, and its leftover folder of over 1 GB is removed. A "Play ..." file to start is always there.
- The launcher waits longer for an antivirus that is still reading the game it has just built, and tries once more when one is in the way, where the build used to fail.
- The launcher says so when its folder is on a drive that was taken out during a build, or when the drive with the temporary files is the full one.
- Linux, Steam Deck, Mac and Android: on a device busy with other programs the game's work goes first, as it already did on Windows. On Android the system is also told how much time the game's pictures need, so that it gives them fast enough processor cores.
- Building leaves less on the disk: the recompiled code goes once the game is built (not on a Mac), and on Linux no second copy of it stays in your home folder.
- "Room on the disk" in the launcher also shows the download itself and what updates that didn't finish left beside it, which can be removed there.
- The launcher's line on which file to choose is in German, French, Spanish and Italian too.
- Windows: the game starts a little sooner.
- Windows: a disc in a very deep folder (paths of more than 260 characters) can be built and played. The launcher finds its files there, on a network drive too.
- Windows: a file with half a character in its name (rare) no longer ends the program when it lies beside a disc, and one in the data folder's old place no longer keeps the saves from being taken over.
- Linux: building the game takes a quarter to a third less time, less memory, and several GB less room. It could need far more than the 3 GB of free space the launcher asks for.
- Mac: Apple's Metal accepts the game's shader again. It had refused it, and nothing was drawn.
- Mac: textures seen from far away have the detail the game asks for, and the texture LOD bias setting works. Metal ignored both.
- A picture the game draws first and then lays over the scene, such as a shadow, can no longer go missing on an NVIDIA graphics card.
- Android: a phone that goes off just after copying or building no longer leaves half a game that counts as ready. A game that isn't whole is built again, and the old copy goes only once the new one is safely stored.
- Android: when memory is short and Android ends a part of the build, that part is started again, up to twice, instead of the whole build stopping.
- Android: a copy or a build that was cut off is told of when you next open the app.
- Android: in split screen or an upright window the touch buttons are as wide as a thumb, at the size you chose. They had shrunk to half of that. Tilt, Tap, Thrust, Flick, Shake, Sideways and Recentre are behind a More button there.
- Android: plain messages, with what to do, when the game has to be built first, when an SD card or USB drive is taken out during a copy, and when the phone doesn't give the app its storage. In that case the app asked for the game again; it now says that your game is still there.
- Android: after later updates of the app only what they changed is compiled again, not all of the game. The compiled files (hundreds of MB) stay on the phone for this while it has 2 GB free, and go when a new copy of the game needs the room.
- Android: up to six of the game's files are compiled at once, as far as the phone's memory allows. Many phones compiled only one or two at a time.
- Android: a saves file that was cut off while it was copied is always refused, and your saves stay as they are. One cut exactly between two files was taken for whole, and only the saves before the cut came back.
- Android: the screen is asked for the rate of the game's pictures. A 90 Hz screen can then show each for the same time.
- Android: graphics work that can wait stays off the phone's fastest cores, which are left to the game.
- The download has the full licence texts of the Vulkan headers.
- The screen may turn off, as in other programs, once the game has been paused and untouched for a minute: its menu is open or it waits behind another window. The game kept it lit, on a phone until the battery was empty. The game and its sound wait where they were.
- Mac: for a `.wbfs`, `.iso`, `.gcz` or `.ciso` image the launcher says what works: convert it to `.rvz` in Dolphin, or extract the disc there. It downloaded Dolphin for its disc tool, which the Mac version doesn't have, and then blamed the internet connection.
- The launcher's Update button finishes (launcher 43): the new version was put in place, but the launcher then stayed at "Unpacking and installing..." for good. 0.3.0 still does that when it updates to this version: end it (on Windows with Task Manager; restarting the computer does it too), then start the launcher again, and the new version is there.
- Saves: a save that a virus scanner, a cloud program or a backup has open is waited for (two seconds at most). If it is still held then, the game says on screen which file it is, and nothing writes over it, moves it or deletes it before the game has read it: your save stays as it is, and is there again at the next start. Before, a game could take it for damaged and make a new one over it.
- Miis: the Mii collection the games share is no longer set aside as damaged, with starter Miis put in its place, because another program had it open as the game started.
- Phones, tablets and iPads: leaving the game for another app or the home screen stops it properly again. The picture, the sound and the game's time stand still, after a save under way is finished (three seconds at most), your settings are written at once, and the game goes on where it was when you come back. The system's message that the app is leaving didn't reach the game before.
- Android: closing the app from the list of recent apps gives the game up to five seconds to finish what it is writing, also a save it was in the middle of.
- The launcher (now version 42), on Linux: started from another launcher that is an AppImage, the build and the game no longer get that program's own libraries; the bundled compiler ignores a developer's include and library settings; when the system's security rules (SELinux, AppArmor) refuse to start the compiler, the message says so; on Bazzite and Fedora Atomic it suggests rpm-ostree for Vulkan, and a disc kept in the download folder is found again after the folder is moved.
- Plainer words for discs of another region or revision: they aren't officially supported, and the message says what is known of them.
- RecompLauncher shows a plain disc image (.iso) that matches Redump's record of the USA disc as verified.

## [0.3.0] - 2026-12-25

- Closing the window, the menu's Quit and Ctrl+C no longer end in a crash report in Wii Party: the game's own shut-down cancels its main thread, which was taken for an error.
- Android: importing saves is all or nothing. If the phone runs full or a file can't be replaced half-way, the saves you had are put back, and a folder where a save belongs is left alone; Undo also takes away the files the import had added.
- A frame no longer hangs now and then when the game changes a texture while it is being read.
- Saves: a disk that fills up while a save is being finished is told to the game as a full console.
- Sound: a buffer the game starts or changes is met on time even while the processor rests.
- A crash while files are being written can no longer hang the program: the wait for them ends after its two seconds in any case.
- Starting the game again (a reset, a change of settings) also works from a long path on a network folder, and where the console window's output can't be handed on.
- Texture packs: Reload also finds newly added files with Dolphin's names (`tex1_...`).
- A copied disc image without its file ending is recognised by its contents.
- Short timed waits of the game are no longer mistaken for idling. (It takes effect when the game is built again.)
- Saves: a save that a backup program or a virus scanner is reading, or that the game itself still has open, can be replaced (Windows); the save failed.
- Saves: a full disk is told to the game as a full console, so it shows its own message. When the disk has no room for the copy kept before each save, older copies make room and the save goes on.
- Saves: besides the five newest copies of each save, the last one of each of up to seven days before is kept (settings menu, Game page).
- Saves: the copy just chosen for a restore can no longer be removed by a save made in the same moment.
- The game asking for the console's clock offset (SCGetCounterBias) no longer has four bytes of its memory overwritten.
- A save or settings call with a wrong address is refused, as on the console, where it could write over the program's own memory.
- The game no longer ends when the computer refuses it a thread for a moment: it asks again for up to five seconds.
- An interrupt nobody handles, a write to the sound chip's read-only bits and the sound clock's own interrupt no longer stop the game.
- A thread put to sleep or ended from an interrupt's work leaves when that work is over, as on the console; interrupts could stay off for the rest of the run.
- The game's date goes on after a pause or the computer's sleep of a minute or more (it stayed behind by that time).
- Signing out of Windows or shutting it down ends the game as closing its window does, its save, settings and compiled shaders kept; Windows ended it on the spot.
- A crash waits up to two seconds for a save, a settings file or a picture still being written.
- A window the graphics driver refuses for a moment (the screen changing mode, another program full screen, the driver starting again) is asked for again, for up to ten seconds; the game ended.
- A graphics card another program has filled is asked again for three seconds before the game ends, and what the picture can do without (FSR 3's images, a second copy of the frame) is left out where there is no room.
- Android: a build or copy goes on at full speed with the screen off, can be stopped (what is compiled is kept), and a notification says when it is done.
- Android: the touch controls step aside while a controller plays (the next touch brings them back), and have a size and a strength of their own in the app. A finger that aims no longer keeps other fingers off the buttons.
- Android: importing saves keeps the ones it replaces, which "Undo the last import" puts back; an import that fails half way changes nothing.
- Android: the app says why a game that stopped by itself did, waits for a folder still being fetched from cloud storage, says when a file came through short, keeps its screen clear of the system's bars on Android 15, and says so on a device with no file picker.
- Saves are written on a thread of their own, so the game doesn't stop while the disk takes one. `PARTY_SAVE_THREAD=0` writes them on the game's thread as before.
- The disc is read on a thread of its own, so a slow disk no longer holds up the picture. `PARTY_DVD_THREAD=0` reads as before.
- Closing the window, Ctrl+C or signing out lets the game's save in progress finish before the program ends.
- A save file that can't be written (a read-only file, a full disk) is said on screen and in the log.
- Sound comes back by itself when its device stops answering, stops and starts without a click, and never waits for the device on the game's thread.
- A crash from a C++ error, or from running out of memory or threads, is written to the log with its reason and shown in a message.
- A graphics card that runs short of memory, or a driver that fails to start, is answered with a smaller load, another card or a message that says why, where the game just ended. The menu says which card was chosen and why another wasn't.
- AMD FSR 1 no longer darkens the picture's border, and very large pictures are averaged when shown smaller.
- Back + Start opens the menu without either button reaching the game.
- Controllers: a pad's extra buttons (paddles, touchpad, misc) can be bound, and on Linux a controller this account may not read is named in the menu and the log.
- F12 (or "Save a screenshot" in the menu) saves the picture as a PNG in `screenshots`; the menu also opens the data folder and copies the details a report needs.
- Settings: the window's size and place are kept, `wiiparty.ini` edited while the game runs is kept beside the new one as `wiiparty.ini.edited`, and the log lists the computer and the settings that differ from the defaults. New settings: pause when the computer has slept (on), and pause while another window has the focus (off).
- The recompiler bounds a jump table by the check that really guards it, and recognises more of the game's waiting loops.
- The settings menu has a size of its own (Menu size, 75% to 200%), "Try it" beside the rumble strength, "Low-end" and "Desktop" buttons that set the picture for a weak or a strong device at once, and a button that puts the picture's settings back. "Back to the defaults" for the controls asks first.
- Frame rate: a number of your own (61 to 1000 pictures a second), to save power or suit a variable refresh screen.
- The Wii Remote's speaker volume and rumble, as the HOME Menu sets them, are kept for the next start (`wii-remote.txt` in the data folder, where the sensor bar's place and the pointer's sensitivity can be set too).
- The game also pauses when the screen goes dark: some laptops stay half awake with their lid closed.
- Texture packs made for the Dolphin emulator (files named `tex1_...`) can be put in `textures/load` as they are, if their pictures are PNG files.
- The recompiler sees more of the game's waiting loops, those with a time limit among them, so the processor rests there. (It takes effect when the game is built again.)
- Building with Visual Studio compiles as many files at once as the memory holds, for computers with 8 GB.
- The log says what the program was doing when the game draws nothing for 10 seconds, and again after a minute.
- Android: a controller's rumble works; the app hadn't asked for the permission it needs.
- Two graphics cards in one computer each keep their own compiled pipelines, instead of throwing away the other's at every change.
- Without a graphics driver (the processor draws), the log says so and why the game is slow, and a slow frame no longer ends it.
- Smooth frame rates: a zoom cut or a change of draw distance is no longer blended into a swelling picture. Pictures drawn after the game read the depth buffer keep their colours.
- The picture is sharp again in places where it is shown at exactly its own size.
- Disc images: a cut-short GameCube ISO and a damaged GCZ block are named before anything is unpacked wrongly.
- Downloads: the Windows one is unpacked and run on Windows before it is published, every download is checked for a missing header, the Android app's libraries for the page size new phones need, and the Android download waits up to three hours for its release. The READMEs say what to do about Windows 11's Smart App Control, USB sticks on Linux and a Steam Deck.
- Building the project: a refused download is tried again three times, its SHA-256 checked as before.
- Android: several files are compiled at once, as many as the phone's memory allows; a build that was interrupted carries on where it stopped; a copy or build goes on with the screen off or another app open.
- Android: "Export saves" and "Import saves" put the saves, Miis and settings in one zip and back.
- Android: an `.rvz` or `.wia` disc image can be chosen directly, and too little free space is said before a copy or build starts.
- The launcher is new (40): the big files can go to another folder or drive, split disc images are joined, the window speaks German, French, Spanish and Italian, and a stopped download goes on where it was. The first start after this update compiles the game once in full.
- LICENSE says it plainly: nobody may use, copy, change or distribute this project without its owner's written permission.
- Pictures between frames: a model stretched at an angle to its own axes keeps its size as it turns. Its matrix was blended number by number, which shrinks what turns between two of the game's frames (by 1% at 16 degrees, by half at 120); it is now split into a rotation and a stretch, as in Mario Kart: Double Dash, where players saw it on the karts' wheels. Not seen in this game here.
- The mouse cursor hides after three seconds without the mouse over the game's window, and comes back when it moves, clicks or scrolls, or leaves the window.
- The floating-point estimates (`fres`, `frsqrte`, `ps_res`, `ps_rsqrte`), `stfs` and `psq_st`'s conversions, `lfs` of a NaN, the 25-bit rounding and the single multiply-add's one rounding are now the author's own code, from AV-Flipper QilinRecomp, in place of code adapted from Dolphin (GPL-2.0-or-later); the `frsqrte` test values from Dolphin's unit tests are replaced by Andrew Church's, on which no copyright is claimed (`docs/prior-art.md`). Compared bit for bit with the old code, everything gives the same results but one case, where the old one was wrong: a single multiply-add with a double operand whose terms nearly cancel and leave a result exactly half way between two singles was sometimes rounded to the wrong neighbour. Releases before this one contain the old code.
- The graphics shaders, the recorder's lights, viewport, depth range and fog terms, and the table that makes logic operations by blending are now the author's own code, from Billy Hatcher QilinRecomp and AV-Flipper QilinRecomp, in place of versions that may have been adapted from Dolphin's (GPL-2.0-or-later; `docs/prior-art.md`). Releases before this one contain the old code. The render test checks them case by case.
- Pictures that may change with it: indirect textures in the 5-, 4- and 3-bit formats take the offset from the high bits of each byte and the bump alpha from the low ones, as the console's library documents them; a Z texture is the last texture stage's; a mirrored viewport (a negative width or height) lands exactly where the plain one does, no longer a sixth of a console pixel off; 16-bit depth copies put their two bytes where a texture of the kind reads them; a second texture matrix applies to coordinates of every kind; and on graphics cards without logic operations, those made by blending are right for black and white in all but two cases (or-reverse and nand).
- A copy of the frame buffer in RGB565 or RGB5A3 has exactly the colours of a texture with the same bits: the top bits repeated below, no longer the nearest fraction of 31 or 63 (one step of 255 in some values).
- A half-size copy with the vertical filter on keeps each line it reads inside the copied area, so its first and last rows are filtered as the rest. The box of four pixels could reach a line too far there.
- The sound mixer (`party/src/ax.cpp`) is new: written on 24 December 2026 from a specification grounded in the games' own sound microcode, by an author who hadn't seen the old file, which followed Dolphin's (`docs/prior-art.md`). On made-up sounds and lists it gives the microcode's output bit for bit. What can sound different:
  - without a `dsp_coef.bin`, sounds played at another pitch than they were recorded at are converted with a filter table of the project's own, where they were interpolated linearly: less dull, with less false high sound;
  - with the console set to surround, the surround is taken from the left and added to the right, as the microcode does; it was taken from both;
  - a sound whose volume ramps on a bus is mixed there also when only the ramp is asked for, on the main buses and the Wii Remotes'; it was left out;
  - the Wii Remotes' speakers: their sound is always converted with the first of the DSP's three filters, not with the one the voice chose;
  - a voice's time delay between left and right (up to 1 ms) is played, where it was left out;
  - a voice louder than full volume is no longer clipped by itself, only in the final mix;
  - volume changes of the whole mix and of the effects step as the microcode's do (a unit or two of the output), and the compressor starts at its threshold, not just above it.

  Only the microcodes of Wii Party (which Wii Sports Resort shares) and of Wii Sports and Wii Play are known now; four older ones are dropped, and any other stops the game with its hash. New test `party_ax_test`. Releases before this one contain the old mixer.
- The DSP's mailboxes, the ROM's loader and the control register (`party/src/dsp.cpp`) are new too, written the same way from libogc's facts; nothing should sound different. New test `party_dsp_control_test`.
- F9's capture no longer holds the picture up: the frames were made into PNGs one at a time between captured frames (up to a few hundred ms each at 1080p) and the archive written and synced on the thread that presents. They are now encoded and written on a file thread of its own, and the banner saying where the capture went comes when it is done. The ways out (closing the window, the game powering off or restarting, a fatal error) wait for it.
- Pressing F3 or F11 (or Alt+Enter) in play, and closing the settings menu, no longer stall the picture while the settings file is synced to the disk: it is written on the same file thread, in the order asked, so the newest settings are the ones kept, and a failed write is still said on screen.
- Graphics: recording a frame for the GPU takes about a fifth less CPU time, with the pictures unchanged: the title screen's Miis (40,000 vertices) from 3.43 to 2.72 million CPU cycles a frame, the first title frame from 0.28 to 0.26 (captured frames, `--bench-record`). The frame's vertex and index arrays make room inline; a primitive's vertex decoder is kept while no CP register changes, and only its arrays are worked out again when only their addresses change; a layout whose arrays every index fits decodes without checking each index; display lists have a command loop of their own; the check code is out of the per-primitive path. `--bench-record` also prints the recording thread's CPU time, which other programs' load moves less than the clock's times.
- Pipelines: the ones first met in the last 20 s before the program ends (window closed, quit from the menu, the game ending itself) are now written to pipelines.keys too, and compiled ahead at the next start instead of on the drawing thread. The end's save also waits for a periodic save under way, so the two can no longer write the file at once and lose a batch.
- Loading: a read the game waits for (DVDReadPrio) now waits its turn in the drive, as the console's does: the asynchronous reads ahead of it (the one running, and those waiting of the same or a better priority) end, and their callbacks run, before it returns. It returned at once, with those reads still busy and their callbacks yet to run.
- Loading: the disc's files stay open while reads follow one another (the eight used last, all closed once the disc has been idle for 2 s), instead of each read opening its file again: a menu route's 116 reads opened 127 files, where they opened 185. Each slow read (100 ms and more) is logged with its opening and reading time; `PARTY_DVD_TRACE=1` logs every read. Asynchronous reads end in the console's drive order (by priority, the read under way first) rather than in the order asked. `PARTY_DVD_KEEP_OPEN=0` and `PARTY_DVD_PRIORITY=0` give the old behaviour.
- Loading: a second read of a file whose asynchronous read had not yet ended first ends the earlier one, with its callback, as Wii Fit's does. The earlier callback was dropped, and a game waiting for it waited for good.
- Picture: the TEV shaders' SPIR-V is valid: a local array in the vertex shader's lighting and the fragment shader's four TEV registers had the state block's array types, whose ArrayStride SPIR-V allows only in blocks, so the Vulkan validation layers rejected every gx shader module (VUID-StandaloneSpirv-None-10684) and a strict driver could refuse them. The render test now runs with 0 validation errors.
- Picture: an indirect texture matrix's scale (GXSetIndTexMtx) is read in all six of its bits. The top bit was dropped, so a scale of 2^15 or more drew as about 2^-17 (no offset) and the largest scales wrapped; scales of 2^24 and up now leave no offset in the coordinate's 24 bits, as on the console. Also, the 5-, 4- and 3-bit indirect formats take the offset from each component's low bits and the bump alpha from the bits above them, as the console does. They were the other way round, which gave coarse offsets and a wrong bump alpha. And an indirect stage set to take the level of detail from its unmodified coordinate (GXSetTevIndirect's utc_lod, as GXSetTevIndTile sets it) now does. It took it from the offset coordinate, so a tiled or warped texture could pick a blurrier mip level. The first use of each indirect set-up is logged ("gx: indirect: ..."). `party_render_test` checks all three.
- Picture: fog range adjustment follows the SDK's table: each entry is the factor on the fog's distance at 32, 64 ... 320 pixels from the centre column (256 = 1), read nearest the centre first. It was read the other way round, at a quarter of its value and against the viewport's width, which left the screen's edges almost unfogged. `party_render_test` checks it.
- Picture: each display list is copied as the game sends the call to it, and the GPU thread draws the copy. The GPU thread can be a frame behind, and a list the game had freed by then (its memory cleared or used again at a scene change) was read as it was being cleared: the game stopped with "unknown command", or drew the wrong thing. `PARTY_GPU_COPY_LISTS=0` reads them from memory as before.
- Testing: reading a picture back (picture hashes, frame dumps, `PARTY_STEP`) keeps one buffer in host-cached memory instead of making a new write-combined one each time: a hashed replay's game waited 15.9 ms a frame for it, now under 2 ms.
- Testing: scripted runs drive all four Wii Remotes (`PARTY_INPUT3/4`, `PARTY_POINTER3/4`, `3 `/`4 ` step lines), and a `PARTY_STEP` pause no longer shows as a slow frame in the frame-times line.
- Testing: frame dumps (`PARTY_DUMP`) and `PARTY_STEP`'s pictures are written by a thread of their own, so a slow disk no longer stops input, drawing and presenting; `PARTY_STEP` carries on through lines already written without pausing (scripted stretches run about three times faster) and gives each picture's hash in its state file.
- Picture: dithering in the six-bit colour mode comes after fog, as the console's pixel engine does it (fog washed the pattern out); a matrix index past the 64 rows wraps instead of reading past the shader's matrix memory; the second texture transform applies to regular texture coordinates only, not to emboss or colour ones.
- Controllers: swing with LB and the D-pad, and press Home with LB + Start where the Guide button is taken by the system or Steam; two pad buttons held together can be bound as `pad:LB+Up`. Settings files with the old default Home and swing bindings take the new ones.
- Controllers: Back + Start (the settings menu) no longer gives the game a − or + on the way, and LB no longer turns the remote sideways on the way to a swing.
- Testing: `PARTY_STEP` runs the game in steps driven from a file (input, how far to run, a picture at each pause), for reaching deep scenes in a scripted run; the watchdog names the main loop's step when it stalls.
- Hear each Wii Remote's speaker from its own side, left to right by player (`speaker_spread`, on by default; Settings: "Each remote from its side"), so the House Party games that ask which remote made a sound can be played by ear.
- Sound: a voice reading samples outside memory plays silence instead of stopping the game, a voice list that loops back on itself no longer freezes the game, and every queued DSP mail raises its own interrupt.
- Picture: GX interrupts already pending fire when the game turns them on, and stale display lists, matrix loads and palette loads are skipped or wrapped instead of stopping the game; a frame buffer past the end of memory shows black.
- Keep a flick or shake made in the same moment a swing is let go: it follows the swing instead of being lost.
- Launcher: Stop ends the compiler, the recompiler's steps and the linker at once (they ran to the end), and a failed file stops compiles started just after it too.
- Launcher: Stop reaches Dolphin's unpacking, and leftover folders of interrupted Dolphin downloads are removed after a day.
- Launcher (Linux, macOS): keep the folder lock where other users of the computer can't take or block it.

- Report crashes and stack overflows on guest threads (fibers) instead of exiting silently, and give each fiber stack a guard page with room for the report.
- Launcher: let an update check be stopped, handle split WBFS images (.wbf1 and on) as one disc, and stop re-reading a whole disc image to check it after unpacking or when it is chosen again.
- Launcher: keep build.log and compiler errors under long data-folder paths, and catch working folders one character too long for Windows.
- Keep the game's output in the launcher's logs after a reset, restart from long install paths, and stop a profiling timer killing the restarted game on Linux and macOS.
- Save settings through a symlinked file to the file it points at, publish captures on drives without hard links, and skip a file whose name a capture archive can't hold instead of failing the capture.
- Stop two players being saved on one controller when the Second player mode changes.
- Recompiler: unpack discs into folders past 260 characters on Windows.
- Keep the locked cache, DCZeroRange and the UART log inside guest memory for any address alias.

- Load textures into TMEM ahead of use (GX preloads) instead of stopping the game, and read preloaded textures and palettes from it.
- Fix AX SUB_TO_LR mixing the wrong sign into one channel and remote speakers mixing voices that only had a ramp bit set.
- Draw small 3D views (picture-in-picture, minigame previews) at their shape and in place in a wide frame.
- Recompiler: call code in another loaded module through the dispatcher instead of leaving the caller a stub.
- Stop a reconnected controller replaying its last swing.
- Keep unsaved Mii edits on Restore and restart, and keep a copy of the game's Mii database whenever it differs from the shared one.
- Give each controller its own Wii Remote by default, with shake, sideways, recentre and twist on the pad; a held Shake keeps shaking and quick presses queue up.
- Let a Wii Remote the game disconnects come back with a button press, and report real controllers' battery levels.
- Fix several GX accuracy issues: logic-op blending, CP register aliases, the BP mask, blend subtract, Z24 depth, clear colours per EFB format and EFB peeks and pokes.
- Stop the game far less often on bad textures, palettes, display lists, EFB copies and unknown NAND/SC calls.
- Check RVZ, WIA and GCZ images more strictly and extract them with the right free-space estimate.
- Fix NANDMove onto an existing file, AX ramps and command lists, DVD read bounds and OSInitMutex on a held mutex.
- Fix launcher updates, PATH lookup, wget redirects and typed disc paths; Alt+keypad Enter toggles full screen.
- Recompiler: resolve switch tables whose table base is in the second register of the load.
- Let minigames hand GX and the DSP their own static data (vertex arrays, display lists, textures, samples) from the module space.
- Keep EFB copies honest: drop copies written over by a newer one, bound how many are kept, and stop crashes on copies outside memory; count XFB lines as the SDK does and leave texture copies without gamma.
- Skip, rather than stop on, bad vertex indices and texture formats.
- Launcher: install every file an update carries, offer Stop while unpacking and identifying, check free space before an update, reuse disc hashes during builds, stop the other compiles when one fails, and say why a folder can't be locked.
- Display: turning vsync off where only vsync exists no longer raises latency; covered windows stop rendering; keep the sRGB colour space; moving to another monitor in full screen works on X11, Wayland and macOS.
- Save the Miis page's changes when the menu closes or the game quits; keep Mii names to ten characters in the field.
- A remote the game switches off with a button held stays off until a fresh press.

## [0.2.7] - 2026-12-22

- Expand Wii disc inputs and graphics controls.
- Improve ARM64 and sanitizer build reliability.
- Redact local profile paths in crash reports and GPU captures.

## [0.2.6] - 2026-12-19

- Reduce overhead in rendering, audio, input and runtime scheduling.
- Fix resource allocation the first time MSAA is used.

## [0.2.5] - 2026-12-18

- Add the supported Wii Party disc ID to the launcher regression test's disc fixture.

## [0.2.4] - 2026-12-18

- Run the Android JVM tests on Java 17 in Windows CI.

## [0.2.3] - 2026-12-18

- Fix compiler compatibility for the Windows UTF-16 path fallback.

## [0.2.2] - 2026-12-18

### Fixed

- Startup audio initialization can read the Wii sample counter at the expected interval, avoiding repeated retries caused by Windows sleep granularity.
- Tests: `qilin_padtest` runs on SDL's offscreen video driver by default, so a plain `ctest` on a desktop shows no window and takes no focus (skipped, exit 77, where Vulkan has no `VK_EXT_headless_surface`, as with most Windows drivers); a real window only with `QILIN_WINDOW_TESTS=1` or `QILIN_REQUIRE_GRAPHICS`, which CI's Test steps set.
- Launcher: choosing or dropping the disc's `sys` folder or its `sys/main.dol` is taken for the disc's folder (`input_inside` in `kit/game.txt`); it was refused with "That's a file, not a folder".
- **Android: Back opens the settings menu** (Quit the game is there) instead of being taken by SDL as a key, and the game's ending is waited for: closing the game gives it up to 5 s to write its pipeline cache and last saves (SDL waits 1 s), and Play waits for the last run's process before starting a new one. The game runs in a process of its own in the PC-built APK too, so its reset, restoring a save or a second **Play** bring you back to the app's screen instead of closing the app.
- **Android: building and copying say what went wrong, and keep the screen on**: a failed build step says what the tool said (the disc check's own answer, the step's last line, a compiler stopped by Android for memory) instead of "failed (3)"; errors are never an empty dialog or a Java class name, and a full phone says so. The disc is told before its gigabytes are copied, and the room for them is checked first, with the copy's progress out of its size. The screen stays on during a copy or build, and the work and its result survive the screen being re-created.
- **Android: the overlay's Tap setting is no longer reset by the launcher** (each process kept its own copy of the settings file, and changing "Use touch controls" wrote a stale Tap back); the touch switch reaches the game with it. A copy left by an import the app was closed during (gigabytes) is cleared at the app's start. A second finger on the picture while another holds a control reaches the game (aiming or Tap-A while holding B or the stick).
- **The menus run at a full 60 frames a second, where they fell to 20 or 30**: after each `longjmp` (the game's processes switching, many times a frame in the menus) the runtime made a map of every saved `setjmp` point's process to find the processes nothing needed any more, and with the thousands of points the menus' processes leave, that was 60% of the game thread's time (the game's threads at 98% of every retrace). It now keeps each process's count of points as they come and go. Measured on the main menu and Free Play's screens: 25 to 30 frames a second before, 60 after, the game's threads at 17 to 26% of a retrace.
- **A save restore that fails no longer stops the game at every start**: the error is shown on screen and in the log, and the game starts with the save as it was (it stopped at each start until the request was found and deleted by hand). A restored Mii database is now the one the games share, not put back by the shared copy at the next start.
- **A real Wii Remote's battery is shown as it is** (the HOME Menu's bars and the game's low-battery warning), from SDL's reading of it, where every remote was full; a real Nunchuk that hasn't reported yet reads at rest (1 g), not falling; a swing straight sideways no longer reads as nothing.
- **The settings file is read when an editor saved it as UTF-16 (Notepad's "Unicode") or with old Mac line ends**, where every line was refused; an unreadable old `settings.ini` no longer stops the game (it is said, and the defaults are used); a controller place the Second player setting doesn't use no longer gets the file refused for naming a used place's controller. A Widescreen ticked in the menu no longer widens a 4:3 picture before the next start.
- The Wii Remote's connection is taken at the game's next safe point when it sets its connect callback, as a raised interrupt line is, not at the poll clock's next tick (on Wii Sports, sharing this runtime, the wait now and then crashed the start).
- The log no longer says the PC was asleep at a start that merely took a few seconds (settings, Miis and shaders loading on a busy computer).
- Controllers and the menu: with one player and a chosen controller unplugged, every controller plays instead of none; triggers bound to twist give their analog level; rumble stops when the game closes itself and when it disconnects a remote; only the controller places in use are shown, and two controllers with the same name are numbered; the Close button says Start closes the menu too; Quit the game asks first; a key kept for the program says so when you try to bind it; a long notice wraps; the texture LOD bias slider moves with a controller or the keys; the sound devices are read again each time the list opens (a headset plugged in later is there); the language list shows the language the game uses; Restore and restart works when the settings can't be saved; settings changed in the open menu are saved when the window is closed; a frame capture says when Original was ticked; Original says its 1x resolution comes at the next start; aspect ratios narrower than the console's say so, and "Auto" is the window's shape.
- A disc file cut short (an extraction or copy interrupted) fails at once with its sizes and "extract the disc again", instead of seconds of retries blamed on the drive; a missing or short `fst.bin` says the same.
- Saves: a file left in the flash's `/tmp` is removed at start, as the console does; `/tmp` files and empty new files no longer take places in the save history (an empty copy pushed a real save out, and restoring it wiped the save); a read error on one file no longer fails every later read; a create, folder or open that fails is reported as a failed save; a read-only save can be replaced and restored; closing an unchanged file no longer fails when its unused copy can't be removed; names Windows reads as devices (CON, NUL, COM1) or that end in a dot or space are refused.
- Robustness: a `dsp_coef.bin` of the wrong size is said and not used as filter taps; a Mii file over 4 MB isn't read whole; the guest time base no longer overflows after about 900 days; a main thread cancelling itself is reported; the poll clock idles while the game is paused in the menu; long debug output is logged in pieces; an idle timer's handle is closed; a texture pack's replacement counts against the texture cache at its real size and is limited to 8192 a side; FSR 3 undoes a half-made setup and its frame generation no longer shows a stale picture; a non-number frame-pacing speed no longer upsets the retrace clock; a file name Windows can't give in UTF-8 no longer stops texture dumping or logging; SDL's sound system is started and stopped by one thread at a time; a controller-history file a cut write left is removed after an hour.
- The graphics driver is told the game's own name, where it was told this was Wii Play; the Mii page and the log say the Miis are shared by the QilinRecomp Wii games on this computer, not "all three games".
- `wiiparty` names an option it doesn't know instead of taking it for the disc's folder. `qilin` says which command it didn't know, `--help` exits 0, `identify` without `--json` answers in words, a folder given with a trailing slash extracts, extraction errors give the real reason, a worker's failure is reported, a command line Windows can't pass as UTF-8 is said, an output named as the input is refused, a short `boot.bin` or a bad plan line is said, and an unknown revision is "unknown", not -1.
- Building: `party.sh` takes the disc's `sys` folder or the folder holding Dolphin's `DATA`, says which folder is missing, refuses another game's or region's disc before the build (not at its end), and checks for git and make first and for a clone before updating; `tools/build-party.ps1` (the Play and Update .bat files) asks again when the remembered disc has moved instead of stopping, finds a disc in a folder whose name has brackets, takes Dolphin's `DATA` folder, refuses another disc before the build, passes a disc at a drive's root correctly, finds Visual Studio 2026 and needs the C++ tools 17.10 or newer, and lets one build run at a time; the README says where the Release build lands, how the scripts take the disc, and lists `make`. `party_shell_syntax_test`, `party_powershell_syntax_test`.
- Packages: the Mac app's minimum macOS is 14.5, as its README says; the licence list calls this project's licence what it is; Android tag builds check the tag matches the version; the Android kit test reads the kit's `--plans` steps (it failed every kit); the shader scripts' new files get an ordinary file mode, not 0600 (`party_shader_build_test`).
- `replay_check.py` refuses `--times 0`, a folder against a file, and missing hash files. It and `minigame_sweep.py` no longer need a save made by hand: without `--save` (or given an empty folder) they make one by the game's own first start, pressing OK on "New save data has been created", and play the scenes from it.
- `minigame_sweep.json` names the two Pair places the sweep left without a module, Blastronauts (`mg224`) and Banana Blockade (`mg213`), and expects them only to run: they are puzzles with no time limit that wait for both players to move, so they never ended in a scripted run (they run, their timers going, with nothing stuck). The README's Status says which party modes were played.

## [0.2.1] - 2026-12-18

### Fixed

- Reduce menu slowdowns by tracking saved coroutine contexts per emulated process.

- **The first start no longer stops at a black screen after the safety screen** (or any later save, after a party game, could): the game's save thread sets a busy flag, writes and clears it, while the main thread waits a retrace at a time to see the flag set and then cleared. Here a save was written at once, so a save made within one retrace left the main thread waiting for good, with the sound playing on and nothing drawn. It happened every time under `PARTY_REPLAY` (the scripted runs and `replay_check.py`/`minigame_sweep.py` from a new save), and could in real time on a fast disk. A synchronous NAND write now takes the time the console's flash would (a millisecond and 2 MB a second), its thread sleeping meanwhile so the others run. `party_nand_test`.

## [0.2.0] - 2026-12-17

- **The first build is shorter on most PCs**: the launcher now runs up to twice as many compilers at once where memory was what held it back (each compiler was assumed to need 1,200 MB; measured on all 1,008 lifted files it peaks at 140 MB typically and 420 MB for the largest, so it now assumes 600), the header every lifted file includes no longer pulls in all of `<immintrin.h>` (about 6% less compiler work; the game's code comes out byte for byte the same), a rebuild with the same download and disc skips the lift (`qilin lift`/`lift-rel --stamp`, kept outside `gen/`), and `lift-rel` removes module files and folders an earlier lift wrote and this one didn't, which would otherwise be compiled and linked again.
- Tests no longer fail only because other builds are loading the computer: the guest clock's four-reader test waits with atomic wait/notify instead of spinning with yields (10 to 80 s under load, past its 30 s limit; now about 1 s); the thread model's safe-point checks loop until the alarm's thread has run (up to 30 s) instead of a fixed 100 ms; the periodic-backlog check bounds the next firing by times read before and after it instead of one read late; the thread tests' limit is 300 s (0.3 s idle, 107 s measured with every core busy); the GPU test waits up to 30 s for the renderer thread instead of 200 tries of 10 ms (limit 120 s).
- **The saves go where the launcher's data folder is** (`QILIN_SAVE_DIR`): with the launcher's save folder moved (its `QILIN_SAVE_DIR`), its own state and the build went there but Wii Party still wrote its saves, settings and log to `%LOCALAPPDATA%\qilin\...`, as it read only `PARTY_SAVE_DIR`. The game now takes `PARTY_SAVE_DIR` if set, else `QILIN_SAVE_DIR` (the folder the launcher passes), else the per-user folder, as Punch-Out!!, Mario Kart: Double Dash!! and Billy Hatcher do. The Miis stay in `miis` beside the game's folder, as in the default place. `qilin_paths_launcher_test` checks the folder `QILIN_SAVE_DIR` names is the one used, and that `PARTY_SAVE_DIR` wins over it.
- Disc images need nothing installed. `qilin extract` reads `.rvz` and `.wia` images itself, into the same folder Dolphin's Extract Entire Disc makes (checked byte for byte on Wii Sports: 121 files). For `.wbfs`, `.iso`, `.gcz` and `.ciso`, whose game data is encrypted (this project still decrypts nothing), the launcher downloads Dolphin's disc tool once, Dolphin 2609 from dolphin-emu.org checked against its SHA-256 and kept in `qilin/tools` for every QilinRecomp game, and runs it in the background. A Dolphin you show it or have installed is still used (offline, and on Linux, which has no Dolphin download to fetch); it is also found in a Dolphin folder unzipped into Downloads, the Desktop or Documents, and in winget's packages. The first screen no longer warns about Dolphin, and `qilin identify` says how each format is read. In RecompLauncher a new optional Dolphin row passes an installed Dolphin (`--dolphin=`), for an offline computer or Linux: before, a disc image there failed whenever Dolphin wasn't in one of a few fixed places, with advice to drag Dolphin onto a window RecompLauncher doesn't show.
- `qilin identify` reads a disc image's header (ISO, WBFS, CISO, WIA and RVZ) and names what it is: the right disc, another revision, another region or another game, with its disc ID, revision and format; a folder holding an image says to choose the image or extract it. The launcher's font no longer falls back to a clipped one when started from Git Bash (Windows' folder is asked of Windows). RecompLauncher's manifest takes disc images: it took only folders.
- The launcher says plainly which discs work and what they need: an unsupported disc image or file is named with its game, disc ID, region, revision and format before anything is unpacked or built, a wrong file type says which types this download reads, and the identify answer for an unchanged file is kept, so a restart doesn't check the disc again.
- The README has a "Your disc" section near the top: the exact release, disc ID and revision, the file types and what each needs, how to dump your own disc, and how a dump is checked.
- Android: after each rotation, resize or return to the app the swapchain is no longer rebuilt three more times (each with a wait for the GPU, a visible hitch): with the identity pre-transform Android calls every frame suboptimal, which is what is wanted.
- **Less time preparing each frame for the GPU**: Wii Party's own vertex layouts (the Miis, the boards, the minigames) now have their own fast decoders, which takes Flap Hurdles from about 7 ms a frame to under 3 ms, and Derby Dash and the board from about 4 ms to 2.5.
- **On Windows the game runs at above-normal priority**, so another program's busy threads (a build, a download) don't take the cores the game's threads and its drawing wait for. `PARTY_PRIORITY=normal` leaves it normal. From Mario Kart: Double Dash!! QilinRecomp.
- **Smoother when the GPU is slow for a frame**: three frames can be in flight instead of two, so one slow frame no longer holds up the game (`PARTY_GPU_SLOTS=2` for the old two). From Punch-Out!! QilinRecomp.
- **Frames are shown at the retrace they are ready for**: a retrace that came while the main thread waited for the next frame used to be shown up to 5 ms late.
- **Saves and settings that can't be written are said on screen**, with the file and what to do, and on Windows a fatal error is also shown in a message box when the game was started without a console (from Explorer, a shortcut or the Play .bat). From Wii Fit QilinRecomp.
- **The launcher's Volume slider works**: it wrote the volume where the game doesn't read it.
- **The shader cache is kept when it grew while being saved**, instead of being compiled again at the next start, and leftover temporary copies of it (left by a game closed while saving, each as large as the cache) are removed at start-up once an hour old.
- **A reset on Linux works** when the game was started by name from `PATH` or moved after it started; `docs/runtime.md` builds Wii Party (it gave Wii Sports' and Wii Play's commands); the clock no longer fails on a system time the C library can't convert.
- **Groundwork for other regions and revisions of Wii Party**, as in Wii Sports and Wii Play: `qilin lift` now finds the SDK functions and variables the runtime uses in the main.dol it is given by their shape (`recomp/src/sdk_match.hpp`; `qilin sdk <main.dol>` prints what it finds), so a build this project has never seen gets its own addresses rather than the USA disc's. The shapes are lengths, hashes of masked code and distances, made from the committed table by `tools/analysis/sdk_fingerprints.py`; no code is copied. On the USA disc what the lift finds is the committed table exactly, every row. A build that isn't it is taken unchecked, lifting stops naming every function the game needs that wasn't found, and `__start`'s shape gives such a build's start-up addresses. The functions only Wii Party's runtime replaces (`DCTouchRange`, `OSSwitchFiber`, `__setjmp`, `longjmp`, `OSLink`, ...: fourteen, named by their USA addresses in the code before) are in the SDK table now, found the same way.
- **The program records the build it was lifted from** (`build_record.cpp`), and the runtime chooses its description by it: by main.dol's SHA-256 (the supported USA disc, unchanged), then its SHA-1 or the disc's ID and revision (a build described without its disc: none yet), else the game's own description with the build's own addresses, taken unchecked. Start-up says which. Another build still needs its own library plan before it can be built: `qilin lift` says so rather than lifting it with the USA disc's plan. KPAD's channels (the aiming height) are in the description now, not a table in `wpad.cpp`.
- **A save carries over between regions**: the NAND title folders of Wii Party's American, European, Japanese and Korean discs are one folder in the data folder, the USA disc's (`nand/title/00010000/53555045`; `docs/runtime.md`).
- **The console's region is the disc's**: product area, and on a European disc a 60 Hz EuRGB60 console; a disc of another region gets that region's languages when its description doesn't list its own.
- **`qilin identify` names another region or revision** instead of refusing it outright: any other disc of Wii Party as unchecked, with its main.dol's SHA-256 and whether every SDK function and variable the game needs was found in it by its shape (`qilin sdk`'s match). Each needs a library plan of its own (`data/<ID>_<revision>/plan.tsv`): until it has one it can't be built yet (exit 3); with one, and its SDK found, it is accepted unchecked (`"checked": false` and its `"plan"` in the JSON). A disc image of the same game in another region or revision is no longer refused before it is unpacked, so its folder is checked and its SHA-256 can be reported.
- The downloads lift each build with its own library plan: `qilin lift --plans <folder>` (and `lift-rel`) takes the plan of `main.dol`'s own build, `<ID>.tsv` for a supported disc or `<ID>_<revision>.tsv` for another region's or revision's (the plan `qilin identify` names), the kits carry every plan of their games, and the Android builds (on the PC and on the phone) do the same. A build lifted with a plan of its own is no longer refused as if it had been given the supported build's. `qilin identify` names an unknown `main.dol` by its SHA-1 as well as its SHA-256. A supported disc of the same game from another region is the right disc for that game's download (`--build` names the USA one), lifted with its own plan.
- The README's "Settings" says where the launcher keeps the game's data (`QILIN_SAVE_DIR`, `<its folder>/wiiparty`).
- **The README's "Your disc" says what other releases get**: the supported and unchecked releases, the save folder for every region, and the console another region's disc gets (product area, EuRGB60 at 60 Hz, its region's languages).
- The launcher: a build that fails because the drive filled up says so, naming the drive and its free space (it said only "failed (exit code 1)", with "No space left on device" in build.log), and its text wraps only between words (a file type such as `.wbfs` was split as "(." and "wbfs").
- Windows: the data folder's `.lock` file is no longer left behind after the game closes. It is deleted when it is let go, by the game or by Windows however the game ends, as in Billy Hatcher; a player took the one left there for a sign the game hadn't closed properly.
- Choosing the folder Dolphin's Extract Entire Disc was given (the one holding `DATA`) works: the launcher uses the `DATA` folder in it, rather than asking for it.
- The launcher says how long the first build takes for this game, as the README does: about 10 minutes on a fast 8-core PC, half an hour or more on a slower one (it said "a few minutes, up to 15 on a slower computer", as for every game).
- Android: every release now has an APK (`-android.apk`) that builds the game on the phone from your own extracted disc, with no PC needed. It's signed with the same key every release, so updates install over it; the earlier on-device preview APK must be uninstalled first. CI builds the APK and runs its on-device toolchain (the recompiler on a tiny program, then zig's compiler and linker with the game's runtime) in an Android emulator before each release. The PC-assisted Android setup stays, as the older way.

## [0.1.8] - 2026-12-16

### Changed

- **The build's version and platform are now the first line of every log and crash report**, and of what is printed before the game starts: a mistake on the command line, or the game already running.
- **Faster start-up**: the game reads only the head of each of its 115 modules when it starts (4 KiB each), not all 29.6 MB of them.
- **The disc folder is found from what the player gives** (the folder holding `DATA`, or `sys`), and otherwise a message says which folder to give; another region's or revision's disc is named as such, not reported as a checksum mismatch.
- **Help that describes Wii Party**: the Nunchuk and motion help in the settings menu and in `wiiparty.ini` was Wii Sports's, Resort's and Wii Play's; the README lists the default controls and the downloads, and no longer shows a garbled "1?". The log says when the language chosen in `[console] language` isn't on the disc, and which one the game reads instead.

### Fixed

- **The settings menu now takes controller and keyboard input every time it is opened, not only the first time** (issue #11 of Toy Commander QilinRecomp, the same menu): from the second visit on its window opened without focus, so only the mouse could move in it.
- **A and B (and X and Y) swapped on a Switch Pro Controller or Joy-Cons** (#7 of Rhythm Heaven Fever QilinRecomp, the same input code): SDL3 names a pad's face buttons by place (bottom, right, left, top), and the host took them as an Xbox pad's A, B, X, Y, so the Switch's button printed A was the Wii Remote's B. `pad:A`, `pad:B`, `pad:X` and `pad:Y` now mean the buttons printed with those letters wherever SDL reports all four (`SDL_GetGamepadButtonLabel`: Switch Pro, Joy-Cons, GameCube-style pads; asked again when SDL remaps a pad); Xbox and PlayStation pads are unchanged. The saved bindings keep their names, so on the defaults a Nintendo pad is now right with nothing to do; only someone who swapped `pad:A` and `pad:B` by hand in `wiiparty.ini` to work around this has to undo it (Controls page, back to the defaults). `qilin_face_buttons_test`.
- **Smoother pictures on Windows with vsync**: the pictures between the game's frames were timed one refresh late when the display's vertical blank was still ahead.
- **The game's processes switch with their numbers intact**: a switch between the scenes' and minigames' processes saved and put back some floating-point registers with the PC's conversions, not the Wii's, which could change their values.
- **Controllers and sound**: a controller that can't be opened is reported once, not over and over (and again once it is plugged back in); a chosen sound device that is busy or falls quiet is tried again less and less often, so the sound no longer swaps between it and the default every couple of seconds. The log's speaker report covers all four remotes, not only the first two.

## [0.1.7] - 2026-12-15

- Include the runtime and player-kit fixes integrated on main since the last release candidate.

### Wii Party

- **Experimental Android (ARM64) download** (Mario Kart: Double Dash!! QilinRecomp's design, as Wii Sports and Wii Play QilinRecomp's): `...-android-arm64.zip`, the runtime (`lib/libwii_android_kit.a`, `lib/libwiiparty.a`) with an SDL3 Gradle app, and `...-android-setup-windows-x64.zip`, a Windows setup (**Set up Wii Party for Android.exe**) that downloads the build tools, recognises the game from the player's extracted disc with `qilin identify`, runs `game.txt`'s steps (`qilin lift` of main.dol, then `qilin lift-rel --module all` of the modules) with the kit's plan and builds a personal APK (`build-apk.py`, `WiiParty-Android.apk`, `io.github.qilin1066.wiiparty`), saves it or installs it over USB. Android 13+, ARM64 and Vulkan 1.3; the app copies the disc's folder in from the phone's storage. Touch controls on SDL's touch pointer: a touch points and presses A (or only points), the remote's buttons, a stick (the cross pad, or the Nunchuk's when one is plugged in) and the desktop's motion keys as buttons (Swing, Tilt, Thrust, Flick, Shake, Sideways, Recentre); a Settings button opens the settings menu, which takes touch. The download carries no game code. `party_touch_test`, `party_android_builder_test`, `party_android_touch_layout_test` (with a JDK), and CI's cross-build, link check and synthetic APK (`player-kit-android.yml`).
- **One game: Wii Party (USA, `SUPE01`, revision 0)**, `wiiparty`, its data in `qilin/wiiparty`. The runtime is `party/` (namespace `party`, variables `PARTY_*`). Wii Sports's, Wii Play's and Wii Sports Resort's descriptions, plans and game-specific input (Golf, Boxing's Nunchuk, Charge!) are gone; the data folder of the base's v0.17.0 is no longer moved.
- **The library plan and SDK symbols** (`data/SUPE01/plan.tsv`, `party/src/sdk_symbols.inc`, one column): Wii Party's SDK is December 2009's, as Wii Sports Resort's; `tools/analysis/sdk_symbols.py` matches Resort's functions against it (200 found). DBInit is optional at boot (Wii Party's start-up calls OSInit in its place). The native memory helpers know Wii Party's `memcpy`, `__fill_mem`, `strlen`, `memcmp` and `strncmp`.
- **Relocatable modules** ([docs/modules.md](docs/modules.md)): `files/rel/*.rel.lz` (the scenes, menus and minigames) are lifted each at a place of its own in a module space at `0x82000000` (`recomp/src/rel.*`, `qilin lift-rel`), and the runtime's OSLink links the module the game loads there (`party/src/modules.cpp`). `QILIN_PARTY_MODULES` chooses the modules built in. All 115 lift with no stubs.
- **The engine's processes** (`party/src/coroutines.cpp`): Wii Party runs its scenes as cooperative processes, each on a guest stack of its own, switched with setjmp and longjmp. Both are native: each process runs on a host fiber (`qilin/rt/fiber.hpp`, from 18 Wheeler QilinRecomp), a longjmp to a suspended process switches to its fiber, one to a jmp_buf the game rewrote (a new process) starts a fiber at its LR. The game boots through the safety screen to the title screen, with the starter Miis.
- **Setjmps told apart by a serial** in the jmp_buf's unused word (+0x10), which travels with the jmp_bufs the game copies (mg405 keeps a stack of process states); a fiber keeps one resume point and is freed once nothing can resume it. `PARTY_TRACE_JMP=1` logs every switch. With it the game runs through the main menu and Minigames → Free Play to a minigame: Derby Dash (mg400) plays to its podium. 
- **Fibers of our own on every platform, saved and put back** (`qilin/rt/fiber.hpp`): Windows x64 switches with the same few lines as the other platforms (inline for Clang and MinGW, `runtime/src/fiber_win64.asm` for MSVC), so a suspended fiber is wholly its stack; `Fiber::save` and `Fiber::restore` copy it out and back. A process resumed at a point its fiber ran on from (mg405 rewinding to a checkpoint) gets the host stack saved when it was last resumed there; saved stacks whose serial is nowhere in guest memory are let go. Flap Hurdles plays to its podium. `qilin_fiber_test` (also under TSan in CI).
- **The text encoding converter lifted**: what the plan took for WiiConnect24 at `80170E30`-`80174470` is revolution/enc (no IOS), which mr011 and mr083 call.
- **`PARTY_WAV=<file>`**: the game's sound to a WAV file when no sound device is open (headless and offscreen runs), to check it.
- **Deterministic replays, hash for hash** (`PARTY_REPLAY=1`, `PARTY_PICTURE_HASHES`, `tools/check/replay_check.py`): the time base becomes the guest's alone (a fixed date, a step at each reading, a jump to the next timer whenever every thread waits, a microsecond's step in a polling loop), the GPU's commands are decoded on the guest's thread, the shaders are the ubershader alone, and the scripted input is sampled at each retrace; the game runs as fast as the host takes it. `PARTY_PICTURE_HASHES=<file>` (the family's `MKDD_PICTURE_HASHES`) hashes every frame's picture and every retrace's sound, by retrace; `PARTY_REPLAY_RETRACES=n` ends a run at retrace n. The same script twice gives the same file: Derby Dash and Flap Hurdles from the title screen to their podiums (25,000 and 30,000 retraces) match line for line, run alone or side by side. `replay_check.py` runs the scenes in `replay_scenes.json` and compares two runs or two builds.
- **A guest thread ended in a process** (OSExitThread, or a cancel, on one of the engine's process fibers) unwinds on the thread's own stack: the fiber hands the exception over (it stopped the program, "an exception left a fiber").
- **Registers a callee gives back aren't read again** (`recomp/src/lift.cpp`, `preserved_gprs`): a callee that saves r14-r31 in its frame before it, or anything it calls, changes them, and restores them before every return, returns them as they went: the caller still writes them back (the callee stores them) but reads none of them after the call. 2,615 of main.dol's 2,921 functions that save such registers give them back. `qilin_seqtest`'s callees now save registers in frames of their own (0 failing of 2,500 programs; a callee that returns one changed fails several). The lifted C++ is 1.3% smaller (the reloads of r28-r31 a third fewer), and the replays' hashes are unchanged.
- **`qilin lift-rel --module all`**: every module at once on all cores, each into a folder named after it, copies of another once, and `modules.cpp` listing them: Wii Party's 106 in 38 s (one at a time, about 13 minutes). For the player kit, which builds the modules on the player's computer.
- **Free Play's minigames, every 4 Player one and most of the rest, play to their results** (`tools/check/minigame_sweep.py`, `minigame_sweep.json`): all 35 4 Player minigames (Derby Dash, Flap Hurdles, mg422, mg433, ...), the five 1 vs 3, ten of the eleven 1 vs 1 (the eleventh, mg112, takes turns with the player) and the first five Pair tiles, played from the title screen with a script under `PARTY_REPLAY`, ran to their results with no fix needed. Seven of them first ask each player to point at their Mii and press A, which the sweep does.
- **The rest of Pair, and every minigame's Mii check**: the sweep points at the Mii and presses A for every tile, and lists both pages of Pair: 73 of the 75 places play to their results (mg224 and mg213 run but wait for something the script doesn't do; the last two places are empty).
- **CI on macOS, the sanitizers and the downloads**: the runtime's one `std::format` (the running thread's description) is `snprintf` (macOS 10.15 and iOS 16 have no `to_chars` of floats), and `lift-rel --module all` joins `std::thread`s (Apple's libc++ has no `std::jthread`). Under ASan the fibers turn off its use-after-return check, whose fake stack a fiber put back can't have; under TSan `qilin_fiber_test` only switches (its record of each fiber's calls isn't on the stack). The player kit's scripts and `party.sh` are executable, and the launcher test runs `party.sh party`.
- **The downloads are Wii Party's** (`tools/player-kit`): `WiiParty--QilinRecomp-<version>-<system>`, `Play Wii Party`, one game (`wiiparty`, disc SUPE01 revision 0). The launcher's build has a second step, `qilin lift-rel --module all`, so the board games and every minigame are built on the player's computer too. A build needs 3 GB free (`build_space_mb`; the lifted C++ is 1.15 GB, llvm-mingw's objects 0.6 GB). The first build takes 10 minutes on an 8-core Ryzen 7 5800X (all 1,007 files with llvm-mingw's Clang 23 at -O2, 16 at a time, 159 minutes of compiler time); MSVC takes 80 minutes for the same code. The READMEs, release notes and the downloads' checks say so.

### Added

- **AMD FSR 3** (FidelityFX Super Resolution 3.1.6, from AMD's FidelityFX SDK v2.4.0, MIT; `third_party/fsr3`): temporal anti-aliasing and upscaling of the 3D scene, in MSAA's place, before the HUD and the EFB copies that read it (`[display] fsr3 = off | native | quality | balanced | performance`, and the settings menu's AMD FSR 3 list; off by default). Each mode is offered only where what FSR 3 is given is at least twice the console's 640x528: `internal_scale` 2 for native, 3 for quality, 4 for balanced and performance; below that the menu greys it with the scale to raise to, and MSAA is used. The scene's draws are jittered by AMD's Halton sequence (and, upscaling, drawn smaller into the EFB's corner); the lens comes from the XF projection, and the motion vectors from every 3D draw drawn again with its position matrices as the frame before had them (the camera is in each one), paired as the pictures between frames pair them. Frame generation (`fsr3_frame_generation`) gives FSR 3's made frames as the pictures between frames, with `frame_rate = display` or `unlimited`. `docs/enhancements.md`, C. AMD's passes are compiled once with DXC by `tools/fsr3_sdk.py` (pinned files and SHA-256s), and the motion shader by `tools/build_shaders.py`.
- **Multisample anti-aliasing** (Billy Hatcher's design, renderer, shaders and setting): `[display] msaa = off, 2, 4 or 8` and *Anti-aliasing (MSAA)* on the Display page, at most what the GPU has, changed while a game runs (from the next frame); off by default and in the original and low-end presets, 4x in `desktop`. The draws go into multisampled twins of the EFB's colour and depth; each pass that a copy or a pixel-format conversion follows resolves into the EFB at its end (colour averaged, depth from sample 0), so the games' copies (the frame buffer, effect and shadow textures, depth copies) read the picture as without. Cut-outs' edges are smoothed too: a draw whose alpha test can drop pixels makes the test for each sample (`gx.frag`'s COVERAGE modules, no device feature needed). Pipelines carry the sample count in their keys (`pipelines.keys` and its header are unchanged). Pictures between frames draw into twins of their own, and the EFB kept as a frame starts is kept as samples. Off draws exactly as before (the plain shader modules are byte for byte the same). `party_render_test` checks a diagonal edge and an alpha-test edge (hard at 1x, mixed at 4x) and the picture carried over a change both ways; `PARTY_MSAA=n` runs the whole suite multisampled.
- **SMAA and AMD FSR 1** (Billy Hatcher's and Mario Kart's passes, `host/src/post.cpp`): `[display] smaa`, `fsr` and `sharpness` (0-100), and the Display page's *SMAA anti-aliasing*, *AMD FSR 1 upscaling* and *FSR sharpness*. SMAA runs at the picture's own size; FSR scales it up to the size it is shown at where that is larger (not at whole multiples), and is greyed out on a graphics device whose queue has no compute shaders. Both are off by default and in the original and low-end presets. Their authors' sources are fetched pinned at configure time (`host/shaders/post/third_party.txt`) and their licences go into every download's `LICENSES/`.
- **The HUD moved in from the screen's edges** (Simpsons Road Rage's design, on the GameCube/Wii family's HUD placement): `[display] hud_placement = original|custom` with `hud_inset_x` and `hud_inset_y` (0-25 percent), and the Display page's *HUD placement* with its two sliders and *Reset to original*. Parts at the sides of the view move in by the horizontal inset, those also at the top or bottom by the vertical one; the middle stays. It works at the console's own shape as well as on a wider picture.
- **The sound device** (Billy Hatcher's): `[controls] sound_device`, a playback device by its name, and the Controls page's *Sound device* list, from the next start. One that isn't connected, or won't open, plays on the system's default, as before. `qilin_audio_callback_test` plays through a named device and a missing one.

### Changed

- Launcher 16 (`tools/player-kit/launcher/`): the same launcher folder as every sister project, the union of their copies. Wii Play's DolphinTool unpacking (`dolphin_images`) is kept as it was; new from the sisters: Metropolis Street Racer's bounded file reads and safer program swaps, Road Rage's parser tests, and optional `game.txt` features (image extraction by the kit, shader preparation, a disc library scan, a crash report, Windows data beside the launcher), all off here. ADOPTING.md lists the keys.
- **Performance: primitives of one state joined into one draw** (`recorder.cpp`, from Mario Kart: Double Dash!! QilinRecomp, as in Wii Play and Wii Fit QilinRecomp): a primitive straight after a draw with nothing written meanwhile that the state reads, the same vertex layout and the same matrix row is added to that draw as an indexed triangle list instead of making a draw of its own. A pipe flush, a palette load, an EFB copy or a primitive with nothing to draw ends the join; `PARTY_JOIN=0` draws each alone. The new-save message's frame (`PARTY_DFF`, `party_gpu_test --bench-dff`): 120 draws become 65, recording 0.096 ms becomes 0.086 ms, the pictures the same byte for byte at 1x and 3x; in Wii Fit's busier frames 1,848 draws became 255 and recording 1.02 ms 0.78 ms.
- **A frame's draw states kept in shared blocks** (`gx::States`, from Mario Kart: Double Dash!! QilinRecomp, as in Wii Play and Wii Fit QilinRecomp): each state is 256-byte blocks, and a new one shares every block of the state before that nothing was written to, copying only the matrix words and BP registers written, instead of a whole ~5 KB state per change (that frame's 65 states take 19 KB). `PARTY_CHECK_DECODE=1` checks the shared states against states built whole.

### Fixed

- **Two copies of the game on one data folder** (as Mario Kart: Double Dash and Billy Hatcher QilinRecomp): they overwrote each other's saves, settings, pipeline cache and log. A lock file in the data folder is taken at start; a second copy says so and closes (exit code 3). The game's reset starts the new copy after letting go of it. Not on iPadOS/iOS. `qilin_folder_lock_test`.
- **An unplugged sound device is noticed** (as Billy Hatcher QilinRecomp's): a device chosen by name that was unplugged went quiet with no error, and the game stayed silent until it restarted. When its callback has been silent for a second while the game kept playing, the system's default device is opened through the existing retry. `qilin_audio_callback_test` stops a device and checks it recovers.
- **No click when the sound runs dry or its queue is trimmed** (Mario Kart: Double Dash's and Billy Hatcher's `AudioTransitions`): the device is given everything it asks for, what the queue lacks as silence, and each such edge is ramped over 2 ms; continuous sound passes through bit for bit. `qilin_audio_transition_test`.
- **The pipeline cache is written safely and a failed save is retried** (Punch-Out!! QilinRecomp's `host/cache_file`): it was written through a fixed `.tmp` file with no sync before the rename, so a crash or power cut mid-save could leave a broken cache. `qilin_cache_file_test`.
- **A D-pad press could be taken for another controller's stick** when one player reads every controller: the directions the stick alone presses were worked out from the sums, where the test was always true, so a press under a Nunchuk was dropped.
- **Even frames on 300, 360 and 480 Hz displays** (Billy Hatcher's and Mario Kart's `host/pacing.hpp`): fullscreen could pick such a mode as one that shows the game's frames evenly, but the retraces locked only to multiples of 60 Hz up to 4, so they ran free on it and frames landed unevenly. Both now use the same test, multiples up to 8 of 59.94 or 60 Hz within half a percent. Away from such a display the game still runs at its free 60 Hz. `qilin_frame_times_test` checks the rates.
- **Guest memory on 16 KB pages** (from Mario Kart: Double Dash QilinRecomp): the ranges made usable are aligned to the system's page size, not 4 KB, as `mprotect` needs on Apple silicon and some Android devices.
- **`rt::fatal`'s message callback is read once, atomically** (from Mario Kart: Double Dash and Billy Hatcher QilinRecomp): a fatal error can happen on any thread, and the plain pointer was read twice.
- **A signalling NaN keeps its bits when a single becomes a double** (from Billy Hatcher QilinRecomp): `to_d` tests the bits for a NaN instead of comparing the float with itself, which can quiet it.
- **With MSAA on, dots of the wrong colour along texture seams** (from Mario Kart: Double Dash QilinRecomp). A partly covered pixel was shaded at its centre, which can lie past the triangle's edge, so its texture coordinates ran past the edge. Multisampled draws now interpolate their colours and texture coordinates at the centroid (a SPIR-V decoration added as the shader modules are made); with MSAA off the shaders are byte for byte as before. `party_render_test` checks a texture seam (196 wrong pixels at 4x without the fix, none with).

## [0.1.2] - 2026-12-14

- Fix Windows launchers reporting a complete player kit as incomplete
- Fix a compiler error in the desktop launcher build
- Keep guest clock readings consistent across pauses
- Preserve Wii audio DMA timing across rate changes
- Keep Wii Remote speaker playback synchronized
- Guard deferred Wii Remote interrupts across disconnects
- Keep Nintendo save restores verifiable and retryable
- Handle long Windows launcher input and tool paths
- Fix Windows launcher reopening player kit files
- Publish display state only after a successful present
- Recover playback across audio device and queue changes
- Keep Nintendo save restores from replaying after a committed replacement
- Keep the active Android game intact until its replacement is ready
- Recover Android on-device builds and serialize game imports
- Preserve offscreen frame dump runs and validate capture output
- Record diagnostics only for successfully presented frames
- Preserve pending F9 reports on exit and track accepted presents
- Finish F9 reports with the readable frames collected
- Keep settings navigation in focus and consume picture preview presses
- Route Escape to active settings widgets and reset menu state between visits
- Track settings shortcuts in event order and honor binding deadlines
- Keep settings menus usable after resizing, reopening and controller changes
- Fix Vulkan settings menu initialization and format recovery
- Select a compute-capable Vulkan queue from complete device lists
- Use FSR only for supported viewport upscaling

## [0.1.1] - 2026-12-14

### Fixed

- Fixed Windows launchers reporting a complete player kit as incomplete when opening the icon object or another file with an extended-length path.

## [0.2.4] - 2026-12-08

### Fixed

- Keep compiler cache entries separate when source paths, compiler arguments, or environment overrides differ.
- Preserve complete launcher records during concurrent writes. Keep both streams when child output and errors share a log.
- Validate update names and sizes, honor cancellation before unpacking, and preserve files when a new launcher name is already in use.

## [0.2.3] - 2026-12-07

### Fixed

- Corrected function-pointer discovery for loop-invariant register bases.
- Fixed controller hot swapping, native Wii input handling, and enhanced rendering.

### Changed

- Updated the project code and documentation notices to all rights reserved.

## [0.2.2] - 2026-12-06

### Fixed
- **Disc images unpacked onto a full drive**: DolphinTool reports success even when its writes fail, so a nearly full drive gave empty `sys/main.dol` and missing game files, which 0.2.1 blamed on Dolphin. The launcher now checks for room before unpacking (about the image's size), uses a `QilinRecomp discs` folder beside the image when the data folder's drive is too full, says so plainly if the drive fills up anyway, and tries once more when an unpacking is incomplete for another reason.

## [0.2.1] - 2026-12-06

### Fixed
- **A disc image that Dolphin's DolphinTool unpacks wrongly** (some Dolphin builds leave a WBFS's `sys` files empty and miss game files, yet report success) is now named as that, with what to do: update Dolphin, or extract the disc in Dolphin itself (*Extract Entire Disc*) and choose that folder. An empty `sys/main.dol` is caught too.

## [0.2.0] - 2026-12-06

### Added
- **Disc images in the launcher**: choose or drop a `.wbfs`, `.iso`, `.rvz`, `.wia`, `.gcz` or `.ciso` instead of an extracted folder. The player's own Dolphin unpacks it (`DolphinTool extract`, the game partition) into the launcher's data folder, once per image, and every file is checked against the disc's file table; the launcher finds Dolphin where it installs, on PATH or as a Flatpak, or is shown it once (`Dolphin.exe`, its folder, `Dolphin.app`). No disc reader or console key is in the downloads: reading the disc stays Dolphin's. Extracted folders are taken as before.

## [0.1.0] - 2026-12-06

### Added
- **The project**: Wii Sports (`RSPE01`), Wii Play (`RHAE01`) and Wii Sports Resort (`RZTE01`), USA, revision 1, recompiled into portable C++23 with a Vulkan 1.3 renderer, as three executables (`wiisports`, `wiiplay`, `wiisportsresort`) on one shared runtime (`party/`), for the engine they share (RP, on EGG and the Revolution SDK).
- **The recompiler and runtime of the family's Wii recompilations**: the Broadway decoder, function discovery, the lifter and its differential and sequence tests; the GX front end and Vulkan renderer, OS, DVD, VI, NAND, AX/DSP sound, input, the settings menu with its display options, texture packs, save protection and frame pacing.
- **Player downloads for all three games**, each its own download for Windows, Linux (x86-64 and ARM64) and macOS (with the iPad kit), built by `tools/player-kit` and attached to one release; the players' launcher (copied from Toy Commander's) identifies the disc with `qilin identify` before building.
- **CI** for Linux (GCC 14, Clang 19, x86-64 and ARM64), macOS (Apple silicon and Intel) and Windows, with sanitizer, ThreadSanitizer and AVX2 lifted-code jobs, and workflows for the downloads.
- **Analysis under way** of the three `main.dol` files: Wii Sports and Wii Play share one Revolution SDK build (2007), Wii Sports Resort's is the 2009 one and needs Wii MotionPlus.

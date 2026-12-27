# Keen Memories

Plays your own copy of Commander Keen 4 on today's computers. Unofficial fan project.

Runs the original DOS program (EGA version 1.4) in an app for Windows, macOS, Linux, the Steam Deck and the browser.
The game logic is the original machine code, instruction by instruction.
Only the PC around it is replaced: DOS, the EGA card, the keyboard, the timer and the sound chips.

No game files are included, neither here nor in the finished app, and nothing derived from them may be committed.
The app gets the game when it starts for the first time.

[How the game works](docs/how-the-game-works.md) describes the rules, physics, timings, enemies and levels.

## Play

**[Play in the browser](https://varnholt.github.io/keen-memories/)**, on a computer, tablet or phone. The page has about 45 MB.

Or download the app:

| System | File |
| --- | --- |
| Windows | [Keen4-windows.zip](https://github.com/varnholt/keen-memories/releases/download/latest/Keen4-windows.zip) |
| macOS 11 or newer, Apple and Intel | [Keen4-macos.zip](https://github.com/varnholt/keen-memories/releases/download/latest/Keen4-macos.zip) |
| Linux and Steam Deck | [Keen4-linux.tar.gz](https://github.com/varnholt/keen-memories/releases/download/latest/Keen4-linux.tar.gz) |
| Browser, without internet | [Keen4.html](https://github.com/varnholt/keen-memories/releases/download/latest/Keen4.html), save it and open it with a double click |

Unpack the file and start `Keen4`. The files are always built from the newest version of the code.
Linux needs to be about as new as Ubuntu 24.04.

The Mac app is not registered with Apple, so macOS blocks the first start. Allow it under
System Settings, Privacy & Security, "Open Anyway".

## Building

You need Python 3, Git, CMake, Ninja and clang.

1. `python tools/prepare.py` gets the libraries.
2. `cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++`
3. `cmake --build build --target player`

The finished folder is `Keen4`. It can be copied anywhere. Saved games, settings and screenshots go to
its `save` folder, on a Mac to `Library/Application Support/Keen Memories`. To share the app, leave out `save` and the `KEEN4E.EXE` and `.CK4` files in `game`.

## First start

The original game files are not in the finished folder. The first start shows a screen with two choices:

- "Download and play" gets the shareware game (0.6 MB). This uses `curl`, which Windows, macOS and SteamOS bring along.
- "Use my own copy" takes the zip file, or `KEEN4E.EXE` with the other files next to it. They can also be dropped onto the window.

The files are recognized by their content and kept in the `game` folder. Only version 1.4 EGA works.
A web page may not download from other sites by itself, so in the browser the player downloads the zip and opens it.

### In the browser

With Emscripten: `emcmake cmake -S . -B build/web -G Ninja`, then `cmake --build build/web --target player`.
The result is one file, `build/web/Keen4.html`, that opens with a double click. The browser keeps the saved games.

### On the Steam Deck

On Linux and macOS, leave out the two compiler options in step 2. On Linux, SDL needs its development packages first, listed in `.github/workflows/build.yml`.

To play on the Deck:

1. In desktop mode, copy `Keen4-linux.tar.gz` to the Deck and unpack it in the home folder.
2. In Steam, choose "Add a Non-Steam Game", then "Browse", and pick the file `Keen4` in the unpacked folder.
3. Start it from the library in gaming mode. It opens in full screen. Touch the screen to see the menu bar.

### On GitHub

Every push builds all versions. Those of the main branch replace the downloads and the online version under "Play".
Those of a pull request are at the bottom of the run's page under "Artifacts".
Each build plays the game's demos and must draw exactly the same pictures as the reference.
The files contain nothing of the original game.

## Extras

Everything is in the menu bar at the top. In full screen, move the mouse to see it.

- Cheats: god mode, jumping in mid-air, walking through walls, endless ammo and lives, gems, wetsuit, level choice
- Quick save (F8), quick load (F12), rewind, pause, and fast forward while Tab is held
- Widescreen 16:9, can be switched off in the View menu: shows more of the level at the sides, nothing is stretched. Enemies wake up a little
  earlier, so that none stands still in view. Menus and the title keep their original size.
- Smooth motion, can be switched off in the View menu: the original moves everything 35 times a second. This draws the
  positions in between, for every picture of the screen. Speed and rules stay the same; the picture is about 30 ms later.
- Colours: the original EGA ones, a VGA look, two richer sets, or your own set, edited while the game runs. The dots in the
  scenery can be blended: they are read as light and shadow between the drawn lines. The drawings stay the original ones.
- Touch buttons for tablets and phones, switched on in the Controls menu
- Full screen (F11), 4:3 or square pixels, smooth picture, screenshots
- Volume, and gamepad support
- Music played with real instruments, or as on the AdLib card (Sound menu). Each instrument can be changed.

## How it works

| Part | Purpose |
| --- | --- |
| `tools/prepare.py` | gets the libraries, and the game for tests |
| `runtime/cpu.h` | registers, flags and the meaning of each instruction |
| `runtime/program.c` | unpacks the original program into memory |
| `runtime/machine.c` | clock, interrupts, keyboard and sound ports |
| `runtime/video.c` | the EGA card |
| `runtime/wide.c` | the 16:9 picture, drawn from the level, tiles and sprites in the game's memory |
| `runtime/blend.c` | finds dotted patterns in the scenery and blends them |
| `runtime/worker.c` | does this on another processor core, so that no picture has to wait for it |
| `runtime/processor.c` | the processor: carries out the original program |
| `runtime/dos.c` | the DOS services the game uses |
| `runtime/player.cpp` | window, sound, controls and the menu bar |
| `runtime/setup.cpp` | the first screen, when the original game is missing |
| `runtime/game_files.cpp` | finds the game files in a zip or folder and checks them |
| `runtime/inflate.c` | unpacks zip files |
| `runtime/cheats.cpp` | the cheats |
| `runtime/colours.cpp` | the colour sets and their editor |
| `runtime/touch.cpp` | the touch buttons |
| `runtime/band.cpp` | the music with real instruments |

Everything runs on one virtual clock, so the same key presses always give the same pictures.

## Running without a window

`cmake -S . -B build/test -DBUILD_PLAYER=OFF` (plus the options above) builds only `headless`. It plays
scripted key presses as fast as the PC allows and saves pictures.

## Known gaps

- The PC speaker is not tested. The game itself sees no mouse or joystick; a gamepad is turned into key presses.
- Sound has not been compared with a real AdLib card.
- Timing assumes a fast 386. Original hardware was slower in busy scenes.

## Licence and credits

The code is under the MIT licence, see [LICENSE](LICENSE). The libraries keep their own licences:

| Library | Licence |
| --- | --- |
| [SDL](https://github.com/libsdl-org/SDL) | zlib |
| [Dear ImGui](https://github.com/ocornut/imgui), with the font Roboto | MIT, Apache 2.0 |
| [Nuked OPL3](https://github.com/nukeykt/Nuked-OPL3) | LGPL 2.1 |
| [TinySoundFont](https://github.com/schellingb/TinySoundFont) | MIT |
| [GeneralUser GS](https://github.com/mrbumpy409/GeneralUser-GS) | its own, free to use and share |

Commander Keen is a trademark of its owner. This project is not connected to id Software or Microsoft, and not approved by them.

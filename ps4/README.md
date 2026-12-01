# reVC on the PS4

GTA: Vice City (reVC) as homebrew for a jailbroken PS4 (GoldHEN; built with the OpenOrbis toolchain). You need your
own copy of the PC game: its files are copied to the console, nothing of the game is in the package.

**Status (2026-12-01): builds and packages; not run on a console yet.** Expect a first round of fixes from the log.

## What you need on the console

| What | Where | Notes |
|---|---|---|
| `IV0000-REVC00001_00-REVCPS4000000000.pkg` | install it (GoldHEN's package installer) | `ps4/build/pkg/` after building |
| **Either** the two PC disc images (`.iso`, any names) | `/data/GTAVC/`, `/data/pkg/`, `/data/`, or a USB drive (top level or `GTAVC/`) | installed by the game itself at its first start (below) |
| **or** the PC game's installed files: `data/`, `models/`, `Audio/`, `anim/`, `movies/`, `TEXT/`, `txd/`... | `/data/GTAVC/` | from your Steam / Rockstar Launcher / disc install. Without `data/gta_vc.dat` and `models/gta3.img` (and no disc images) the game shows a notification and closes |
| `libScePigletv2VSH.sprx`, `libSceShaccVSH.sprx` | `/data/self/system/common/lib/` | Sony's OpenGL ES library and its shader compiler (retail firmware lacks the compiler). Not distributed here: the same pair other GLES homebrew uses (the Super Mario 64 port, RetroArch). Ship of Harkinian's PS4 install guide lists sizes and hashes |

Copy everything over GoldHEN's FTP server (port 2121) in **binary** mode; a text-mode transfer corrupts the `.sprx`
files. reVC's own files (updated text, fonts, DualShock 4 button graphics: `gamefiles/` in this repository) are in the
package and copied into `/data/GTAVC` at start.

`/data/GTAVC` also gets `reVC.ini` (settings), `userfiles/` (saves) and **`reVC.log`** - everything the game prints, the
first thing to read when something goes wrong.

## Installing from the disc images

With the two PC discs' images in `/data/GTAVC` and no game files yet, the first start installs the game itself
(`src/skel/sdl2/ps4_install.cpp`): the boot splash stays up and notifications count up to 100%. Disc 1's InstallShield
cabinets (data1.hdr / data1.cab / data2.cab, read inside the image through libunshield's file callbacks - no
temporary copies) give the "App Executables" file group, which is the game folder (840 MB); disc 2's `Audio/` (the
radio stations, cutscene audio) is copied next to it. Afterwards the images can be deleted (1.3 GB).

Checked on the build machine (`ps4/tools/install_test.cpp`, the same code): all 1,324 files from disc 1 identical to
`unshield x`'s, all 99 audio files identical to disc 2's, 16 s on an M-series Mac.

## Controls (GTA V's layout, the default)

| DualShock 4 | On foot | Driving |
|---|---|---|
| R2 | Fire | Accelerate |
| L2 | Aim / lock on | Brake / reverse |
| R1 / L1 | Next / previous weapon | Handbrake / look left |
| Cross | Sprint | - |
| Square | Jump | Look right (with L1: look behind) |
| Circle | - | Drive-by fire (with L1 / Square) |
| Triangle | Enter vehicle | Exit vehicle |
| L3 / R3 | Crouch / look behind | Horn / sub-missions |
| D-pad | Move (up: answer phone) | Right: radio station |
| Touchpad / Options | Camera view / pause menu | |

Every binding can be changed in the game's Controller Setup menu. Button prompts show DualShock 4 buttons.

## PS4 Settings

Pause menu → Options → **PS4 Settings** (kept in `reVC.ini` under `[PS4]`):

| Setting | Choices (default first) | What it does |
|---|---|---|
| Controls layout | GTA V, Classic | GTA V's layout above, or the original PS2-style one. Changing it resets the pad's bindings to that layout's defaults |
| Light bar | Wanted level / health, Off | Flashes red and blue while the police are after you, otherwise green (full health) to red (low) |
| Vibration | Normal, Strong, Off | The game's rumble (crashes, gunfire, explosions) on the DualShock 4 |
| Frame rate | 30 FPS, 60 FPS, Unlocked | The game's frame limiter. Vice City was made for 30: some physics may act up above it (reVC's own to-do list) |

## Building (macOS or Linux)

```
export OO_PS4_TOOLCHAIN=<OpenOrbis PS4Toolchain release>   # remembered in ps4/build after the first run
brew install llvm lld                                       # macOS; Linux: clang + lld 19 or newer
python3 ps4/build.py [--icon IMAGE --background IMAGE]      # OpenAL Soft + mpg123 for the PS4, reVC, the .pkg
python3 ps4/build.py --clean                                # everything from scratch
```

The icon (512x512 tile) and background (1920x1080) can be any image; they're remembered. The repository ships no game
artwork: without them the tile is reVC's logo.

## How it works

- **Toolchain** (`ps4-openorbis.cmake`): Homebrew LLVM with OpenOrbis's libc (musl headers), libc++ 11, system
  library stubs and link.x; the ELF laid out as OpenOrbis's samples (no INTERP), made eboot.bin by create-fself with
  the program auth id and auth info Piglet needs; the package category `gde` for the same reason.
- **Graphics** (`vendor/librw/src/gl/gl3ps4.cpp`, `LIBRW_PS4` in `gl3device.cpp`): librw's GL3 driver on Piglet's
  OpenGL ES 2.0, through EGL. Module loading, the Piglet memory configurations and the swap interval follow Ship of
  Harkinian's PS4 port (MIT). The game renders at 320x180 and scales to 1280x720 for native VideoOut.
- **Installer**: zlib 1.3.1 and unshield 1.6.2 (MIT) for disc 1's cabinets.
- **Sound**: OpenAL Soft 1.23.1 with its SDL2 backend on OpenOrbis's SDL2 (PS4 audio driver); mpg123 1.32.10 for the
  MP3 radio. Both built by `build.py` into `ps4/deps/sysroot`.
- **Input** (`src/skel/sdl2/ps4.cpp`): the DualShock 4 through scePad into the SDL2 skeleton's CapturePad; the layout
  in `ControllerConfig.cpp` (`__PS4__`).
- **Files** (`compat/ps4_paths.c`): the console's file calls fail on relative paths, while the game chdir()s and
  opens "models/gta3.img". The executable is linked with `--wrap` for fopen / open / stat / chdir / getcwd and the
  rest, so every caller (the game, mpg123) resolves against a current directory kept there, starting at /data/GTAVC.
- **`struct stat`** (`compat/ps4_fixups.h`, force-included): OpenOrbis declares mode_t as 32 bits, the kernel uses 16,
  so sizes read wrong (Ship of Harkinian found it).
- **Exit**: `sceSystemServiceLoadExec("exit")` - returning from main crashes a PS4 app.

## Things to check on the console first

1. The log reaches `[ps4] EGL ...` with a GL version - Piglet and the shader compiler loaded.
2. No `NO SHADER COMPILER` line - else the two .sprx files are missing or corrupted.
3. Memory: if `eglGetDisplay failed with that configuration` for every entry, the C heap needs moving out of flexible
   memory (Ship of Harkinian's Ps4Heap.c approach).
4. Frame rate and audio.

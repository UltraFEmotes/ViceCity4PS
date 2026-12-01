# ViceCity4PS

**GTA: Vice City running natively on a jailbroken PS4** - not emulated: the reverse-engineered game ([reVC](https://github.com/mrxenginner/reVC)) built for the console with the [OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) toolchain, drawing through the PS4's own OpenGL ES library (Piglet) via [librw](https://github.com/aap/librw).

Tested on a PS4 on firmware **13.50 with GoldHEN**. It boots, installs itself from your PC discs, and plays the story at 60-120 fps at 720p.

> You need your own copy of GTA: Vice City for PC. This repository has **no game data** and none of Sony's files.

## Progress

Rough estimates as of 2026-12-02, from playing it on the console.

| Area | Done | State |
|---|---:|---|
| Booting and packaging | ![95%](https://progress-bar.xyz/95/) | Fake package installs and runs as an app; logs to `/data/GTAVC` |
| Installing the game | ![95%](https://progress-bar.xyz/95/) | Installs itself from the two PC disc images (or copied game files) on first start |
| Rendering | ![85%](https://progress-bar.xyz/85/) | World, characters, cars, HUD, cutscenes all draw correctly. Cutscene lighting uses a workaround; the colour filter runs in its Simple mode |
| Performance | ![85%](https://progress-bar.xyz/85/) | 60-120 fps at 720p (the menu at the 120 cap). 1080p not tried yet |
| Memory | ![80%](https://progress-bar.xyz/80/) | Graphics in their own 512 MiB video pool; no more slow picture decay. A small leftover still under watch |
| Audio | ![90%](https://progress-bar.xyz/90/) | Radio, speech, effects and cutscene audio play |
| Controls and aiming | ![85%](https://progress-bar.xyz/85/) | DualShock 4 with a GTA V layout or the classic one, GTA V-style aiming (zoom, over the shoulder, aim assist, hit markers, recoil), vibration, light bar, right-stick car camera, PlayStation button prompts that follow the layout, circle to go back |
| VC4PS Settings and cheats | ![85%](https://progress-bar.xyz/85/) | The port's own settings page (layout, aiming, button icons, light bar, vibration, frame rate, FPS counter, vehicle camera) and a cheat menu: player, world, and your vehicle (flying, on water, nitro, indestructible, battering ram, ...) |
| Stability | ![65%](https://progress-bar.xyz/65/) | Plays for long stretches. A recurring crash inside Piglet's draw (a program's pixel stage null) is being worked around; each crash's kernel report is read |
| Saving and loading | ![40%](https://progress-bar.xyz/40/) | Saving reported not working; the save path is fixed for the PS4 and each attempt logged, not confirmed yet |
| **Overall** | ![82%](https://progress-bar.xyz/82/) | **Playable** |

## What's next

**Fixes**
- Random crashes in Piglet's draw: a program whose pixel stage is null. Most came through the PS2 alpha-test emulation's double draw, which is off on the PS4 now - to be confirmed in play
- Saving (the path fixed, the result logged - to be confirmed)
- Skipping a cutscene crashes the game
- Cutscene characters lit properly by the room's lamps, instead of the minimum-light workaround
- The sniper scope and the drunk / blur effects copy the screen, which is very slow on the PS4: they need a GPU-side version
- Confirm saving and loading on the console
- Remove the diagnostics that are only there for bring-up (per-frame counters, lighting readouts)

**Features**
- Moving while aiming a scope (the sniper rifle)
- Tuning the GTA V aiming with play (snap, friction, zoom, recoil)
- More VC4PS settings: resolution (720p / 1080p), colour filter, rim lighting, touchpad action, deadzones and camera sensitivity
- 1080p
- A release package and a simpler install guide

**Not possible**: real PS4 trophies. Homebrew can't sign a trophy set, and on firmware 13.50 the console refuses unsigned ones - even OpenOrbis's own trophy sample (tested: registration fails with `0x80551626` / `0x80551685`).

## Installing

The full guide is [ps4/README.md](ps4/README.md). In short:

1. A jailbroken PS4 with GoldHEN (FTP server on).
2. Sony's Piglet library and shader compiler (`libScePigletv2VSH.sprx`, `libSceShaccVSH.sprx`) in `/data/self/system/common/lib/` - the same pair other OpenGL ES homebrew uses. Not included here.
3. Your two GTA: Vice City PC disc images (`.iso`) in `/data/GTAVC/`, or the game's installed files.
4. Install the package and start it. The first start installs the game from the discs.

## Building

macOS or Linux, with the [OpenOrbis PS4 toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) and Homebrew's LLVM:

```
export OO_PS4_TOOLCHAIN=/path/to/OpenOrbis/PS4Toolchain
python3 ps4/build.py          # dependencies, the game, the .pkg in ps4/build/pkg/
```

## What it took

The things that cost the most to find, for anyone porting OpenGL ES games to the PS4:

- **A package background (`pic1.png`) covers Piglet's picture**: sound, black screen. Ship no background.
- Piglet needs the application category **`gde`**; as a game (`gd`) it refuses to start. An application gets 768 MiB of direct memory.
- Reading the screen back (`glReadPixels`, screen copies) goes through the CPU at ~0.34 µs a pixel: never do it per frame.
- OpenGL ES 2 rules Piglet enforces: internal format = format, no 24-bit textures, no `GL_TEXTURE_MAX_LEVEL`, 256 vertex uniform vectors, freed buffers must not be touched by the GPU.

The details are in the commit messages and in the comments of `vendor/librw/src/gl/gl3ps4.cpp` and `src/skel/sdl2/ps4.cpp`.

## Credits

- [reVC](https://github.com/mrxenginner/reVC) - the reverse-engineered GTA: Vice City (its original README: [README-reVC.md](README-reVC.md))
- [librw](https://github.com/aap/librw) by aap - the RenderWare reimplementation
- [OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) - the PS4 toolchain and its Piglet sample
- Ship of Harkinian's and Spyro's PS4 ports - Piglet's memory set-ups and what Piglet needs on newer firmware
- [unshield](https://github.com/twogood/unshield) and zlib - the disc installer

## Legal

This is a fan project with no affiliation with Rockstar Games, Take-Two Interactive or Sony. It contains no game assets: you must own GTA: Vice City. Licensed as reVC is: [LICENSE.md](LICENSE.md); librw under its own [licence](vendor/librw/LICENSE).

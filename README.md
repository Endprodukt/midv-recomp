<p align="center"><img src="pc/assets/launcher-logo.png" alt="MidV Recomp - V-Unit Recompiler" width="460"></p>

# MidV Recomp

<a href="https://recomplauncher.com/game/midv-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Nine arcade racers as standalone programs for Windows and Linux: Cruis'n USA, Cruis'n World, Off Road Challenge, Cruis'n
Exotica, California Speed, the three San Francisco Rush games and CART Fury. No emulator: the original programs are translated to C++
and compiled, with a new renderer, widescreen, force feedback and online play around them.

## Download

| | |
| --- | --- |
| **Windows** 10 / 11 (64 bit) | [MidV-Recomp-0.10.0-Windows-x64.zip](https://github.com/Endprodukt/midv-recomp/releases/download/v0.10.0/MidV-Recomp-0.10.0-Windows-x64.zip) (254 MB) |
| **Linux, Steam Deck** | [MidV-Recomp-0.10.0-Linux-x64.tar.gz](https://github.com/Endprodukt/midv-recomp/releases/download/v0.10.0/MidV-Recomp-0.10.0-Linux-x64.tar.gz) (244 MB) |
| **HD textures** (optional) | [one pack per game](#games), or [all on one page](https://github.com/Endprodukt/midv-recomp/releases/tag/hd-textures) |

You need your own ROMs (none are included) and a graphics card with OpenGL 4.5 or Vulkan.
[What is new](https://github.com/Endprodukt/midv-recomp/releases/latest)

## Install

1. Unpack the package anywhere.
2. Put your MAME ROM sets into the `roms` folder. Some games also need their hard disk (CHD): beside the zip, or in a
   folder as MAME has it (`roms/sfrush/sfrush.chd`).
3. Start `MidV Recomp Launcher`, bind your wheel or pad under **Controls** and press **PLAY**.

**HD textures:** unpack the game's texture zip into the same folder, tick **Use replacement textures** on the launcher's page
**Video**, save, start the game.

**Updates:** from 0.8 on the launcher tells you about a new version and installs it if you say yes.

**Steam Deck:** add `MidV Recomp Launcher` to Steam as a non-Steam game. Not tried on a real Deck yet
([more](pc/docs/release/README-Linux.txt), [tell us how it runs](https://github.com/Endprodukt/midv-recomp/issues/new?title=Linux%3A%20)).

## Games

| Game | Version | ROM set | Hard disk | HD textures |
| --- | --- | --- | --- | --- |
| Cruis'n USA | 4.5 | `crusnusa.zip` |  | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Cruisn-USA.zip) 287&nbsp;MB |
| Cruis'n World | 2.5, 2.4, 1.3 | `crusnwld.zip` |  | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Cruisn-World.zip) 752&nbsp;MB |
| Off Road Challenge | 1.63 | `offroadc.zip` |  | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Off-Road-Challenge.zip) 511&nbsp;MB |
| Cruis'n Exotica | 2.4 | `crusnexo.zip` |  | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Cruisn-Exotica.zip) 1.08&nbsp;GB |
| California Speed | 2.1a | `calspeed.zip` | `calspeed.chd` | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-California-Speed.zip) 281&nbsp;MB |
| San Francisco Rush (beta) | 1.06 | `sfrush.zip` | `sfrush.chd` | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-San-Francisco-Rush.zip) 315&nbsp;MB |
| San Francisco Rush The Rock (beta) | 1.2 | `sfrushrk.zip` | `sfrushrk.chd` | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-San-Francisco-Rush-The-Rock.zip) 496&nbsp;MB |
| San Francisco Rush 2049 (beta) | Special Edition 1.00<br>1.04 | `sf2049se.zip`<br>`sf2049.zip` | `sf2049se.chd`<br>`sf2049.chd` | [Download](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-San-Francisco-Rush-2049.zip) 474&nbsp;MB |
| CART Fury (beta, new) | 1.00 | `cartfury.zip` | `cartfury.chd` |  |

Other versions do not run, Rush 2049's Tournament Edition neither. The Rush texture packs need MidV Recomp 0.8 or newer.

> **The three San Francisco Rush games are beta.** They are playable but not tested much yet. Please
> [tell us what works and what does not](https://github.com/Endprodukt/midv-recomp/issues/new?title=Rush%20beta%3A%20).

> **CART Fury is new and beta: please test it.** Every report helps, also when all works:
> [tell us how it runs](https://github.com/Endprodukt/midv-recomp/issues/new?title=CART%20Fury%3A%20).

| | |
| --- | --- |
| ![Cruis'n USA](pc/docs/images/cruisn-usa.jpg) | ![Cruis'n World](pc/docs/images/cruisn-world.jpg) |
| ![Cruis'n Exotica](pc/docs/images/cruisn-exotica.jpg) | ![California Speed](pc/docs/images/california-speed.jpg) |
| ![Off Road Challenge](pc/docs/images/off-road-challenge.jpg) | ![San Francisco Rush](pc/docs/images/san-francisco-rush.jpg) |
| ![San Francisco Rush The Rock](pc/docs/images/san-francisco-rush-the-rock.jpg) | ![San Francisco Rush 2049 Special Edition](pc/docs/images/san-francisco-rush-2049.jpg) |
| ![CART Fury](pc/docs/images/cart-fury.jpg) | |

| ![The launcher](pc/docs/images/launcher.png) | ![Big Picture](pc/docs/images/big-picture.jpg) |
| --- | --- |

## Features

- Up to 8x the arcade's resolution, supersampling, real widescreen (16:9, 21:9)
- Longer draw distance (not in California Speed), full-detail cars and scenery, better shadows, bezels
- Wheels, pedals, shifters, pads and keyboard, freely bound; force feedback as in the arcade or a fuller one
- Races against other players, online or at home
- Big Picture menu for gamepad and TV, settings also inside the running game
- Operator settings and DIP switches in the menu; lamp outputs for MameHooker and Hook Of The Reaper
- Two presets: **Original** (as the cabinet) and **Modern** (everything on); every option has its own switch

Cruis'n USA, World and Off Road Challenge show about 29 pictures a second in a race, as the originals do
([why not 60](pc/docs/SIXTY_HZ.md)). California Speed and the Rush games go up to 60.

## Online play

Open **Multiplayer** in the launcher or in a running game. Press **Open a public room**, or **Join** behind a room in the list.
No code, no port forwarding. The host starts the game for everyone and can change the game between races. For friends only
there are private rooms with a password. Voice chat can be switched on there (off by default). Every player chooses a track, one of the choices is drawn. Two players in Cruis'n USA, up to four in the others; everyone needs the same
version of MidV Recomp.

**Still open for testing:** one race between two homes has worked so far. Please
[tell us how it went](https://github.com/Endprodukt/midv-recomp/issues/new?title=Online%20test%3A%20), also when it worked.
Step by step, and help when it does not connect: [ONLINE.md](pc/docs/ONLINE.md).

## How the HD textures were made

The textures were exported from the games, sorted into photos and drawings, enlarged with AI models (mostly four times; photos
with 4x-PBRify_UpscalerV4 by Kim2091, drawings with 4xHDcube4), corrected in colour and at the edges and packed into one file per
game. Nothing was redrawn by hand. [Build your own pack](pc/docs/TEXTURES.md)

## How accurate is it?

The software renderer's picture was compared with MAME's, pixel by pixel, for the eight games before CART Fury: of 178,800 pictures, 4 differ.
The graphics card's picture differs in single pixels and small steps of colour.
Measurements and their limits: [ACCURACY.md](pc/docs/ACCURACY.md).

## Building

Visual Studio 2022, CMake 3.20 or newer and your ROM sets; the libraries are in the repository.

```
cmake -S pc -B pc/build -DCRUISN_ROMS=<folder with the ROM zips>
cmake --build pc/build --config Release
```

[Linux](pc/docs/LINUX.md) - [how the recompilation works](pc/docs/RECOMPILATION.md) - [state and open work](pc/docs/STATUS.md).
[`original-source/`](original-source) is Cruis'n USA's original source code of 1994, unchanged.

Bugs and pull requests: [issues](https://github.com/Endprodukt/midv-recomp/issues). Please include your graphics card, the renderer
and your `midvunit.ini`.

## Credits

- **Cruis'n USA** and **Cruis'n World** were created by **Eugene Jarvis** and his teams at **TV Games, Inc.** and
  **Midway Games** under licence from **Nintendo**; **Off Road Challenge** and **Cruis'n Exotica** are by **Midway
  Games**, **California Speed**, **San Francisco Rush**, **San Francisco Rush The Rock** and **San Francisco Rush 2049** by **Atari Games**, **CART Fury Championship Racing** by **Midway Games**.
- **[historicalsource](https://github.com/historicalsource/cruisin-usa)** preserved and published Cruis'n USA's
  TMS320C31 assembly source. This repository is a fork of it.
- **[MAME](https://www.mamedev.org)** - **Aaron Giles** and the MAME contributors. Their V-Unit, Zeus and Seattle drivers, CPU cores,
  Voodoo and DCS audio emulation are the foundation of the hardware side and the reference the recompiled code is tested against.
- **[Dear ImGui](https://github.com/ocornut/imgui)**, **[miniz](https://github.com/richgel999/miniz)**,
  **[volk](https://github.com/zeux/volk)** and the Khronos **Vulkan headers**.
- **[kristenadd](https://github.com/kristenadd/midv-recomp)** - the lean code generator for California Speed, the Rush games and CART Fury.
- Windows version by **Endprodukt**, 2026, written with [Claude Code](https://claude.com/claude-code).

## Licence

- The code in `pc/` is under the **BSD 3-Clause** licence, like the MAME code it builds on: see [LICENSE](LICENSE).
- Third-party libraries keep their own licences: [pc/docs/release/LICENSES.txt](pc/docs/release/LICENSES.txt).
- The games are **not** covered by any of this. The source code in `original-source/` is (c) 1994 TV Games, Inc.; ROMs,
  names and artwork belong to their owners, and no ROM is distributed here.

This is a fan project, not affiliated with or endorsed by Midway, Nintendo or their successors.

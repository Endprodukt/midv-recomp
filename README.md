<p align="center"><img src="pc/assets/launcher-logo.png" alt="MidV Recomp - V-Unit Recompiler" width="460"></p>

# MidV Recomp

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Cruis'n USA, Cruis'n World and Off Road Challenge** - Midway's V-Unit arcade racers of 1994, 1996 and 1997 - as
standalone Windows programs, statically recompiled from the original ROMs.

No emulator runs underneath: the programs of both of the board's processors (the TMS320C31 that runs the game and the
ADSP-2105 of the DCS sound board) are translated to C++ and compiled when the package is built. A game runs that code
and nothing else - no interpreter, no translation at run time. The game logic is still the original, instruction for
instruction; around it are a GPU renderer, widescreen, force feedback and a launcher.

> **Work in progress.** All three games are playable from coin to credits, but expect rough edges.
> You need your own ROM sets - none are included.

| | |
| --- | --- |
| ![Cruis'n USA](pc/docs/images/cruisn-usa.jpg) | ![Cruis'n World](pc/docs/images/cruisn-world.jpg) |
| ![Off Road Challenge](pc/docs/images/off-road-challenge.jpg) | ![The launcher](pc/docs/images/launcher.png) |

*Cruis'n USA, Cruis'n World and Off Road Challenge in the "Modern" preset at 16:9, and the launcher.*

## Games

| Game | Version | State |
| --- | --- | --- |
| Cruis'n USA | 4.5 | all 14 tracks and the full "Cruise the USA" tour |
| Cruis'n World | 2.4, 2.5 | all tracks and the world tour to the ending |
| Off Road Challenge | 1.63 | playable, the newest and least tested ([status](pc/docs/OFFROAD_STATUS.md)) |
| War Gods | 11-07-1996 | started (December 2026): attract mode and fights, two players; the fighting game of the V-Unit |

## Quick start

1. Download the package from [Releases](https://github.com/Endprodukt/midv-recomp/releases) and unpack it anywhere.
2. Put your own `crusnusa.zip`, `crusnwld.zip` and / or `offroadc.zip` (MAME ROM sets) into the `roms` folder. War Gods:
   `wargods.zip` there, and its hard disk image as MAME keeps it, `roms/wargods/wargods_11-07-1996.chd`.
3. Run `MidV Recomp Launcher.exe` and press **PLAY**. Bind your wheel, pedals or pad under **Controls**.

Windows 10 / 11 (64 bit) and a graphics card with OpenGL 4.5 or Vulkan.

**With [RecompLauncher](https://recomplauncher.com):** the package carries a `recomplauncher.json`. The launcher shows
the four games as four tiles, asks for each game's ROM set (the zip stays where it is) and, for War Gods, for its hard
disk image `wargods_11-07-1996.chd` when it is not in the folder `wargods` beside the zip. Its setup step
(`MidV Recomp Launcher.exe --prepare`, no window) checks every copy against MAME's set: the ROMs by their CRC, War Gods'
disk by its SHA1, and names a wrong one. The games start with
`MidV Recomp Launcher.exe --play usa|world|offroad|wargods --rom <zip>` (War Gods also `--disk=<chd>`), straight into
the game. Video settings are on each game's page; saves stay in `nvram` beside the programs, and the launcher's save
backups copy them.

## Main features

**Picture**
- OpenGL and Vulkan at up to 8x the arcade's 512x400, with supersampling
- Real widescreen (16:9, 21:9): the 3D view is widened, not stretched
- Draw distance from 25 % to 600 %, full-detail models at any distance
- Soft shadows, exact polygon corners, cars hidden correctly behind ground and scenery
- Texture packs (upscaled replacements of the games' pictures; [how to build one](pc/docs/TEXTURES.md))
- Analog controls with a live response graph each (Controls > Analog): deadzone, full point and linearity for the
  accelerator and brake (pedals or triggers); for a controller stick direct or relative steering (the stick turns the
  wheel, which stays where it is when let go) with sensitivity and linearity; wheels stay 1:1
- Bezels: a frame of your choice beside the picture (a PNG with a transparent screen, as RetroArch overlays; put it in
  `bezels` beside the programs and pick it per game on the Video page) - for 4:3 on a wide display, or 16:9 on 21:9
- Two presets: **Original** (the cabinet's picture and pace, nothing added) and **Modern** (every enhancement on) -
  each enhancement is also its own switch

**Game**
- Steady timing without the cabinet's slowdowns, or the machine's own timing
- Display sync (optional, off by default): the board's 57.9 Hz follows your display, every picture is shown equally long; the game then runs a few percent faster
- Rubber banding of the opponents adjustable from none to 150 %
- Operator settings and DIP switches in the menu, no service menu needed

**Controls**
- Keyboard, pads, DirectInput wheels, pedals and shifters, several devices at once, free binding
- Force feedback: *Vanilla* (exactly what the arcade computes) or *Modern* (built from the game's car physics:
  kerbs, collisions, surfaces, landings ...)
- Options menu inside the game; cabinet lamps as outputs for MameHooker and Hook Of The Reaper

**Not finished**
- Linked play (cabinet to cabinet) is work in progress; the online part is switched off in this version
- More than the games' own ~29 pictures a second: see below

## How accurate is it?

Measured, not estimated - the tests are in the repository ([`pc/tools/mamecmp`](pc/tools/mamecmp),
[`pc/tools/ident`](pc/tools/ident)).

**The picture against MAME.** MAME 0.289 runs a game, every access of its program to the video hardware is recorded,
and the recording is fed to this project's video hardware. With the software renderer (the "Original" preset):

| Game | Frames compared | Frames that differ from MAME |
| --- | --- | --- |
| Cruis'n USA 4.5 - boot, attract mode, a race on each of the 14 tracks | 36,800 | **0** |
| Cruis'n World 2.4 and 2.5 - boot, attract mode, a race | 25,200 | **0** |
| Off Road Challenge 1.63 - boot, attract mode, a race on each of the 6 tracks | 20,800 | 1 |

That one frame is two lines of boot text in another colour for a single frame (a palette written in mid-frame).
OpenGL and Vulkan at the arcade's own resolution differ from that reference in **0.05 to 0.1 % of the pixels** of a
race picture: single texels of large near polygons, small differences of colour; nothing missing or displaced.

**The recompiled code against the interpreters.** A test tool runs each game twice - once on MAME's CPU
interpreters, once on the recompiled code - and compares the machine's memory and the sound output:
**bit for bit the same** in all 13 test cases (5,000 frames each, all three games, several settings).

**Nothing but recompiled code.** In 130 test runs across the four program versions, no block was entered that the
recompiled module lacks and no instruction was interpreted; a game program has no interpreter to fall back on.

**Limits of these tests:** the enhancements (widescreen, draw distance, soft shadows ...) have no counterpart in
MAME and are not part of the comparison; races were compared for their first 80 seconds; "the same as MAME" is not
"the same as the cabinet" where MAME itself differs from the hardware. Details:
[pc/docs/GRAPHICS.md](pc/docs/GRAPHICS.md) ("Against MAME"), [pc/docs/RECOMPILATION.md](pc/docs/RECOMPILATION.md).

## For developers: the 60 Hz problem

The games compute a new picture every second refresh in a race (about 29 a second). We tried two ways to show more;
neither is good enough, and both are **out of the launcher** for now. The code of both is still in the tree.

**1. Pictures in between** (`pc/src/machine/vunit_interp.cpp`, `--interpolate 1`)

Three generations: pairing finished 2D polygons on the screen; moving each object's projected points; and finally
the method of [konami-viper-recomp](https://github.com/spita90/konami-viper-recomp) and
[VCThunder](https://github.com/mourix/VCThunder) - a second machine runs the game's own drawing routine again with
every object half a step back.

- *What works:* the second run with nothing changed reproduces the game's polygons exactly (10 million per game, 0
  different); frame pacing is clean; most of the picture moves at every refresh.
- *Why it is out:* it was never free of small glitches when played. The HUD, particles, smoke and model-swap
  animations stay at the game's rate; objects new in the picture are not on their way; where two things swap their
  drawing order, the wrong one can be in front for a picture. Other projects accept exactly these leftovers.

**2. The game's own rate, doubled** (`MidVUnit::native_rate`, `--native-rate 1`, Cruis'n USA only)

The way of [gauntletdarkleg](https://github.com/meathax/gauntletdarkleg): Cruis'n USA scales movement by the time a
frame took (`NFRAMES`), so the frame governor is answered after one vblank instead of two. Processes that move things
on the road run every frame; everything else (texts, timers, sequences) is held to its original pace.

- *What works:* every refresh is a real game picture; race clock, countdown and checkpoints match the original.
- *Why it is out:* the game is only mostly delta-timed. A reading of the original source found about 30 places that
  act once per call instead of per time - gravity, slide recovery, the opponents' steering, camera smoothing,
  effects. The handling changes. Each place would need its own correction, measured against the original.

**Not tried:** correcting those ~30 places one by one. Cruis'n World and Off Road Challenge were measured at a frame per
vblank (12 December 2026, PERFORMANCE.md): World keeps its pace, Off Road's truck gathers speed twice as fast. The full account with measurements: [pc/docs/GRAPHICS.md](pc/docs/GRAPHICS.md) (pictures in between),
[pc/docs/PERFORMANCE.md](pc/docs/PERFORMANCE.md) (native rate), [pc/docs/STATUS.md](pc/docs/STATUS.md) (what four
other projects do).

## Building

Visual Studio 2022, CMake 3.20 or newer and your ROM sets (the recompiler reads them); all libraries are in the
repository.

```
cmake -S pc -B pc/build -DCRUISN_ROMS=<folder with the ROM zips>
cmake --build pc/build --config Release
```

The Windows program lives in [`pc/`](pc). [`original-source/`](original-source) is Cruis'n USA's original 1994 source
code, unchanged - the reference for every patch. More: [how the recompilation works](pc/docs/RECOMPILATION.md),
[state and open work](pc/docs/STATUS.md).

Bug reports and pull requests are welcome: [issues](https://github.com/Endprodukt/midv-recomp/issues). Please
include your graphics card, the renderer and your `midvunit.ini`.

## Credits

- **Cruis'n USA** and **Cruis'n World** were created by **Eugene Jarvis** and his teams at **TV Games, Inc.** and
  **Midway Games** under licence from **Nintendo**; **Off Road Challenge** is by **Midway Games**.
- **[historicalsource](https://github.com/historicalsource/cruisin-usa)** preserved and published Cruis'n USA's
  TMS320C31 assembly source. This repository is a fork of it.
- **[MAME](https://www.mamedev.org)** - **Aaron Giles** and the MAME contributors. Their V-Unit driver, CPU cores and
  DCS audio emulation are the foundation of the hardware side and the reference the recompiled code is tested against.
- **[Dear ImGui](https://github.com/ocornut/imgui)**, **[miniz](https://github.com/richgel999/miniz)**,
  **[volk](https://github.com/zeux/volk)** and the Khronos **Vulkan headers**.
- Windows version by **Endprodukt**, 2026, written with [Claude Code](https://claude.com/claude-code).

## Licence

- The code in `pc/` is under the **BSD 3-Clause** licence, like the MAME code it builds on: see [LICENSE](LICENSE).
- Third-party libraries keep their own licences: [pc/docs/release/LICENSES.txt](pc/docs/release/LICENSES.txt).
- The games are **not** covered by any of this. The source code in `original-source/` is (c) 1994 TV Games, Inc.; ROMs,
  names and artwork belong to their owners, and no ROM is distributed here.

This is a fan project, not affiliated with or endorsed by Midway, Nintendo or their successors.

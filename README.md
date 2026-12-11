# MidV Recomp

**Cruis'n USA, Cruis'n World and Off Road Challenge** - Midway's V-Unit arcade racers of 1994, 1996 and 1997 - as
standalone Windows programs, statically recompiled from the original ROMs.

No emulator runs underneath: the programs of both of the board's processors (the TMS320C31 that runs the game and the
ADSP-2105 of the DCS sound board) are translated to C++ and compiled when the package is built. A game runs that code
and nothing else - no interpreter, no translation at run time. The game logic is still the original, instruction for
instruction; around it are a GPU renderer, widescreen, force feedback and a launcher.

> **Work in progress.** All three games are playable from coin to credits, but expect rough edges.
> You need your own ROM sets - none are included.

## Games

| Game | Version | State |
| --- | --- | --- |
| Cruis'n USA | 4.5 | all 14 tracks and the full "Cruise the USA" tour |
| Cruis'n World | 2.4, 2.5 | all tracks and the world tour to the ending |
| Off Road Challenge | 1.63 | playable, the newest and least tested ([status](pc/docs/OFFROAD_STATUS.md)) |

## Quick start

1. Download the package from [Releases](https://github.com/Endprodukt/midv-recomp/releases) and unpack it anywhere.
2. Put your own `crusnusa.zip`, `crusnwld.zip` and / or `offroadc.zip` (MAME ROM sets) into the `roms` folder.
3. Run `MidV Recomp Launcher.exe` and press **PLAY**. Bind your wheel, pedals or pad under **Controls**.

Windows 10 / 11 (64 bit) and a graphics card with OpenGL 4.5 or Vulkan.

## Main features

**Picture**
- OpenGL and Vulkan at up to 8x the arcade's 512x400, with supersampling
- Real widescreen (16:9, 21:9): the 3D view is widened, not stretched
- Draw distance from 25 % to 600 %, full-detail models at any distance
- Soft shadows, exact polygon corners, cars hidden correctly behind ground and scenery
- Texture packs (upscaled replacements of the games' pictures; [how to build one](pc/docs/TEXTURES.md))
- Two presets: **Original** (the cabinet's picture and pace, nothing added) and **Modern** (every enhancement on) -
  each enhancement is also its own switch

**Game**
- Steady timing without the cabinet's slowdowns, or the machine's own timing
- Display sync: the board's 57.9 Hz follows your display, every picture is shown equally long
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

**Not tried:** correcting those ~30 places one by one, and anything for Cruis'n World and Off Road Challenge at their
own rate. The full account with measurements: [pc/docs/GRAPHICS.md](pc/docs/GRAPHICS.md) (pictures in between),
[pc/docs/PERFORMANCE.md](pc/docs/PERFORMANCE.md) (native rate), [pc/docs/STATUS.md](pc/docs/STATUS.md) (what four
other projects do).

## Building

Visual Studio 2022, CMake 3.20 or newer and your ROM sets (the recompiler reads them); all libraries are in the
repository.

```
cmake -S pc -B pc/build -DCRUISN_ROMS=<folder with the ROM zips>
cmake --build pc/build --config Release
```

The Windows program lives in [`pc/`](pc); everything else in this repository is Cruis'n USA's original 1994 source
code, unchanged - the reference for every patch. More: [how the recompilation works](pc/docs/RECOMPILATION.md),
[state and open work](pc/docs/STATUS.md).

Bug reports and pull requests are welcome: [issues](https://github.com/Endprodukt/midv-recomp/issues). Please
include your graphics card, the renderer and your `cruisn.ini`.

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
- The games are **not** covered by any of this. The source code in this repository is (c) 1994 TV Games, Inc.; ROMs,
  names and artwork belong to their owners, and no ROM is distributed here.

This is a fan project, not affiliated with or endorsed by Midway, Nintendo or their successors.

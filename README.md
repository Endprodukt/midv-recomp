# MidV Recomp

Cruis'n USA, Cruis'n World and Off Road Challenge - Midway's V-Unit arcade racers of 1994, 1996 and 1997 - as standalone
Windows programs. The games' original programs are recompiled:
the code of both of the board's processors, written as C++ from the ROMs and compiled, comes with the package, and that
code is what runs - with a GPU renderer, real widescreen, force feedback, texture packs and an options menu built
around it. You bring the ROM sets; no MAME installation needed.

**What this is, and what it is not.** The arcade board (Midway V-Unit) has two processors: a TMS320C31 that runs the
game and an ADSP-2105 on the DCS sound board. Neither is interpreted: their programs are translated to x86-64 code
from the ROMs you bring - the game program as a whole when it is loaded (about 33,000 blocks in 30 ms), the sound
program and what cannot be found ahead when it is first reached. Every instruction a game executes runs as translated
code (counted: 100 % of both programs, both games). The translated code calls a runtime library for the
processors' own arithmetic (the TMS320's floating point format; the ADSP's ALU, multiplier and shifter), which is
computed bit-exactly with integers, and for access to the board's hardware. The instruction semantics come from
MAME's CPU cores; their interpreters remain in the source as the reference, and a test tool runs both and compares
memory and sound output bit for bit. The game programs themselves do not use them.
The rest of the board - video hardware, inputs, the sound converter - is not a program that could be translated; it
is re-implemented as native code (after MAME's driver) that the translated program reaches through the same registers.
The package contains the games' programs in recompiled form (the `modules` folder), not the ROMs: graphics, sound and
data come from the ROM sets you bring, and a recompiled block is only used where your ROM holds the same code. It is a
recompilation of the original programs, not a source port and not a decompilation: the game's logic is
still the original, instruction for instruction, including its timing (the original machine's slowdowns are an option).
Native are the parts around the game: the renderer that draws the board's polygons on the GPU, input, force
feedback, sound output and the menus. Changes to the game itself (widescreen, draw distance, fixes) are small
patches of the original program, made before it is translated.

**Recompiled, and ready when it starts.** Both processors' programs are written as C++ from the ROMs (one function
per block, about 34,000 for the game and 2,800 for the sound program of a version) and compiled when the package is
built, the way the Namco System 22 recompilations work. The package brings them as one module per version (`modules`:
Cruis'n USA 4.5, Cruis'n World 2.4 and 2.5, Off Road Challenge 1.63), and a game loads its module when it starts - no waiting. In a race none of
the blocks the game runs is translated on your machine any more; the translator described above remains for what a
module does not cover. The result is bit for bit the same as the interpreters. See
[pc/tools/recomp/README.md](pc/tools/recomp/README.md).

> **Work in progress.** Both games are playable from coin to credits, but expect rough edges - Cruis'n World is new
> in version 0.2 and has been tested far less than Cruis'n USA. Please [report them](#help-wanted).

## Quick start

1. Download `Cruis'n Windows.zip` from [Releases](https://github.com/Endprodukt/midv-recomp/releases) and unpack it anywhere.
2. Get your own `crusnusa.zip`, `crusnwld.zip` and / or `offroadc.zip` (the MAME ROM sets; Off Road Challenge, Midway's
   third game on this board, is new: [pc/docs/OFFROAD_STATUS.md](pc/docs/OFFROAD_STATUS.md)). **They are not included.** Merged,
   non-merged and split sets work (a split clone's zip needs the parent's zip beside it). The program runs Cruis'n USA
   4.5 and Cruis'n World 2.4 or 2.5 (chosen in the launcher); it checks the set and says what is missing.
3. Run `MidV Recomp Launcher.exe`, point it to the zip when asked, press **PLAY USA**, **PLAY WORLD** or **PLAY OFF ROAD**. The `Cruis'n USA.exe` and `Cruis'n World.exe` executables start their games directly.
4. Setup controls and enjoy!

Needs Windows 10 / 11 (64 bit) and a graphics card with OpenGL 4.5. Wheels, pedals, shifters and pads are bound under
**Controls**.

## Status

**Works**

- Cruis'n USA: all 14 tracks and the complete "Cruise the USA" tour, with sound; high scores and operator settings are saved
- Cruis'n World 2.4 and 2.5 (2.4 is the more tested one): all tracks and the complete world tour to the ending
- OpenGL and Vulkan renderer at up to 8x the arcade resolution, in 4:3, 16:9 and 21:9
- Keyboard, Xbox pads with rumble, DirectInput wheels, pedals and shifters, several devices at once
- Force feedback on wheels
- Options menu inside the game, usable with keyboard, pad or wheel alone

**Does not work yet**

- Link play (Head 2 Head): the network transport is missing
- Cruis'n World on Fanatec wheels: one report of no force feedback where Cruis'n USA has it; not reproduced yet
- Known picture faults are listed in [pc/docs/WORLD_STATUS.md](pc/docs/WORLD_STATUS.md) ("Known problems")
- Higher frame rates: a race is drawn at the arcade's rate of about 29 pictures per second; there is no 60 fps mode

## What this version adds

**Picture**

- GPU rendering at 1x-8x of the arcade's 512x400, FXAA, optional texture filtering
- Real widescreen: the 3D view is widened and the game's culling extended instead of stretching the image; the HUD
  can stay in the centre or move to the edges
- Draw distance from 25 % to 400 %
- Soft shadows in place of the arcade's dithered ones (the original style is selectable)
- Display sync: the game follows the display's refresh, so every picture is shown equally long - no judder from the
  board's 57.9 Hz
- Low input lag: the graphics driver stays at most one frame behind the game
- Window, borderless or fullscreen on any monitor; the CPU renderer is the pixel-exact reference
- Texture packs: the games' pictures are exported as PNGs, and an upscaled set (one BC7 pack file per game, with
  mipmaps and anisotropic filtering) is drawn in their place - car colours, fades and animated palettes included.
  No pack is shipped; how to build one: [pc/docs/TEXTURES.md](pc/docs/TEXTURES.md)
- Full detail at any distance: the games' level of detail (cruder far cars, in World a simpler far road) can be turned off
- Optional corrections of faults the cabinet has too: wrong pixels in World's skies, stray pixels beside wing mirrors,
  wheels showing through the car body

**Game**

- Native schedule: no emulated clock while the game runs. After each vblank the translated program runs until it waits
  for the next one (its own wait loops, found by the original source's names in USA and by pattern in World),
  and gets the vblanks a picture asks for, so the arcade's slowdowns in busy scenes are gone (`steady_cadence = false`
  in `cruisn.ini` for the original machine, slowdowns included)
- Rubber banding of the opponents adjustable from none to 150 %
- Operator adjustments (difficulty, start time, free play, MPH / KPH ...) and DIP switches edited in the menu, no
  service menu needed
- Power-up tests skipped on request

**Controls**

- Free binding of keys, buttons, hats and axes per device; dead zones, steering range, keyboard steering tuning
- Shifter modes: sticky, toggling, sequential, H-pattern
- Force feedback in two modes: *Vanilla* sends exactly the force the arcade computes; *Modern* builds it from the
  game's car physics - aligning torque, kerbs, bumps, collisions from every side, roadside objects, off-road surface,
  spin-outs, landings, engine, understeer - each adjustable, the one-off effects also in their length

**Menu and cabinet**

- A launcher, and the same options inside the game (`P` or the pad's Home button). Most changes apply at once, so
  force feedback or picture settings can be tried without leaving the race
- Cabinet lamps and wheel motor as outputs for MameHooker (Windows messages) and Hook Of The Reaper (TCP)
- Hotkeys: `F3` anti-aliasing, `F4` shadows, `F5` / `F6` resolution, `F7` texture filter, `F8` VSync, `F9` scaling,
  `F2` test menu

**Under the hood**

- Both processors' programs (TMS320C31, ADSP-2105 of the DCS sound board) translated to x86 code when the ROMs are
  loaded, block linked to block; instruction semantics and the reference interpreters from MAME's cores; V-Unit video
  after MAME's driver, all built into the one program; WASAPI audio
- Changes to the game are small patches in the RAM copy of the program, located by instruction pattern with the
  original source as the reference; the ROM files stay untouched
- Built-in profiling; the measurements behind the timing decisions are in [pc/docs/PERFORMANCE.md](pc/docs/PERFORMANCE.md)

## Help wanted

This program has been tested on very few machines, so every other setup is news. Please open an
[issue](https://github.com/Endprodukt/midv-recomp/issues) for

- crashes, hangs, graphics or sound faults (track, place and a screenshot help a lot)
- wheels, pedals, shifters and pads: what works, what does not, how the force feedback feels
- performance on your hardware, especially AMD and Intel graphics and displays above 60 Hz
- differences to the real cabinet

Include your graphics card, the renderer and your `cruisn.ini`. Pull requests are welcome too.

## Building

Visual Studio 2022 and CMake 3.20 or newer; all libraries are in the repository.

```
cmake -S pc -B pc/build
cmake --build pc/build --config Release
```

The Windows program lives in [`pc/`](pc). Everything else in this repository is the game's original 1994 source code, unchanged.

## Credits

- **Cruis'n World** (1996) was created by **Eugene Jarvis** and his team at **Midway Games** under licence from **Nintendo**.
- **Cruis'n USA** was created by **Eugene Jarvis** and the team at **TV Games, Inc.**, built and published by
  **Midway Manufacturing Company** under licence from **Nintendo**. Logo and cabinet artwork (signed Youssi) are theirs.
- **[historicalsource](https://github.com/historicalsource/cruisin-usa)** preserved and published the game's
  TMS320C31 assembly source. This repository is a fork of it; the source was the reference for every fix, the
  widescreen, the draw distance and the force feedback.
- **[MAME](https://www.mamedev.org)** - **Aaron Giles** and the MAME contributors. Their V-Unit driver, TMS3203x and
  ADSP-21xx CPU cores and DCS audio emulation are the foundation of the hardware side. Without their decades of
  documenting this board none of this would exist.
- **[Dear ImGui](https://github.com/ocornut/imgui)** by Omar Cornut (menus),
  **[miniz](https://github.com/richgel999/miniz)** by Rich Geldreich (zip, PNG),
  **[volk](https://github.com/zeux/volk)** by Arseny Kapoulkine and the Khronos **Vulkan headers**.
- Windows version by **Endprodukt**, 2026, written with [Claude Code](https://claude.com/claude-code).

## Licence

- The code in `pc/` is under the **BSD 3-Clause** licence, like the MAME code it builds on: see [LICENSE](LICENSE).
- Third-party libraries keep their own licences: [pc/docs/release/LICENSES.txt](pc/docs/release/LICENSES.txt).
- The game is **not** covered by any of this. Its source code in this repository is © 1994 TV Games, Inc.; its ROMs,
  name and artwork belong to their owners, and no ROM is distributed here.

This is a fan project, not affiliated with or endorsed by Midway, Nintendo or their successors.

# Cruis'n USA and Cruis'n World for Windows

Midway's arcade racers of 1994 and 1996 as standalone Windows programs. It is an emulator made for these two games: the
original arcade programs run on an emulation of their board (Midway V-Unit), with a GPU renderer, real widescreen,
force feedback, texture packs and an options menu built around them. No MAME installation needed.

**What this is, and what it is not.** The game's own program runs on an emulation of its TMS320C31 processor and its
DCS sound board (the CPU cores come from MAME). The main processor's program is translated to x86 code: the whole program
when it is loaded, the rest block by block as it runs (dynamic recompilation). About 96 % of the instructions a race
executes run as translated code; floating point arithmetic and hardware access call a runtime library, and the
interpreter remains as the reference that the translation is checked against, bit for bit. The sound processor is
interpreted. So this is not a source port and not a decompilation, and not a static
recompilation in the strict sense either: it is emulation.
Native are the parts around the game: the renderer that draws the board's polygons on the GPU, input, force
feedback, sound output and the menus. Changes to the game itself (widescreen, draw distance, fixes) are small
patches of the original program in memory.

> **Work in progress.** Both games are playable from coin to credits, but expect rough edges - Cruis'n World is new
> in version 0.2 and has been tested far less than Cruis'n USA. Please [report them](#help-wanted).

## Quick start

1. Download `Cruis'n Windows.zip` from [Releases](https://github.com/Endprodukt/cruisin-usa-pc/releases) and unpack it anywhere.
2. Get your own `crusnusa.zip` and / or `crusnwld.zip` (the MAME ROM sets). **They are not included.** The set must be
   complete for the revision chosen in the launcher; the program checks it and says what is missing.
3. Run `Cruis'n Launcher.exe`, point it to the zip when asked, press **PLAY USA** or **PLAY WORLD**. The `Cruis'n USA.exe` and `Cruis'n World.exe` executables start their games directly.
4. Setup controls and enjoy!

Needs Windows 10 / 11 (64 bit) and a graphics card with OpenGL 4.5. Wheels, pedals, shifters and pads are bound under
**Controls**.

## Status

**Works**

- Cruis'n USA: all 14 tracks and the complete "Cruise the USA" tour, with sound; high scores and operator settings are saved
- Cruis'n World (all seven revisions boot; 2.4 is the tested one): all tracks and the complete world tour to the ending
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

- Steady cadence: the emulated CPU gets the time a picture needs, so the arcade's slowdowns in busy scenes are gone
  (can be turned off in `cruisn.ini` for the original machine, slowdowns included)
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

- Emulation of the board: TMS320C31 (MAME's core, translated to x86 code) and DCS sound (ADSP-2105, MAME's core), V-Unit video after
  MAME's driver, all built into the one program; WASAPI audio
- Changes to the game are small patches in the RAM copy of the program, located by instruction pattern with the
  original source as the reference; the ROM files stay untouched
- Built-in profiling; the measurements behind the timing decisions are in [pc/docs/PERFORMANCE.md](pc/docs/PERFORMANCE.md)

## Help wanted

This program has been tested on very few machines, so every other setup is news. Please open an
[issue](https://github.com/Endprodukt/cruisin-usa-pc/issues) for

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

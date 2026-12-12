# MidV Recomp: state and what is open

Short and current; the long accounts are in the other files of this folder (GRAPHICS.md, PERFORMANCE.md,
RECOMPILATION.md, WORLD_STATUS.md, OFFROAD_STATUS.md, NETWORK.md, TEXTURES.md). Remove what is done.

## State (11 December 2026)

- Three games (Cruis'n USA 4.5, Cruis'n World 2.4 / 2.5, Off Road Challenge 1.63), recompiled modules, launcher,
  OpenGL / Vulkan / software renderer, presets "Original" and "Modern".
- **Static only**: a game program runs its version's module and nothing else. Without the module it does not start;
  `--translator 1` and `--interpret-missing 1` are gone. The module check in `recomp.log` says 0 for every draw
  distance of the launcher (it said 28 / 31 with "Modern"). RECOMPILATION.md, "Static only, and a module for every
  draw distance". The translator and the interpreters are the headless tool's (recompiler, tests).
- **No option for more than the games' own pictures** (11 December 2026, late; the user: "alle optionen im bezug auf
  60hz erstmal raus. auch nicht nur ausgrauen sondern komplett raus"). "Pictures in between" and "Full frame rate in
  races" are out of the launcher, the ini (not written, not read) and the presets; `kInterpolateAvailable = false`.
  The code of both stays (`vunit_interp.cpp`, `MidVUnit::native_rate`), `--interpolate 1` and `--native-rate 1` on a
  game program still work for development. Why each failed: the pictures in between were never clean for the user
  (GRAPHICS.md); the native rate changes the handling in about 30 places (PERFORMANCE.md). Display sync and
  "Game timing" are not 60 Hz options and stay.
- **Linked play is marked work in progress** on the launcher's Network page, and its "Online" part is greyed out
  (`page_network`, `BeginDisabled`; the user: until they have tested it themselves). The local network part works as before.
- **Linked play, what a game reads from the link** (11 December 2026, NETWORK.md "What a game reads"): Cruis'n USA
  and Cruis'n World read everything that arrived since their last read as one packet, instead of the newest only.
  With MAME's way a linked race did not start in 4 of 6 runs with 20 to 170 ms between two games on this PC; now in
  11 of 11. Four cabinets of Cruis'n World hold together up to 200 / 400 ms with bursts of 150 ms; Off Road
  Challenge's four take half a minute longer to find each other there. Open: above about 200 ms one way the game's own 30 frames run out; not played by people; "Online" stays
  greyed out until the user has tried it.
- **Each game has its logo** (12 December 2026; the user sent the pictures): `world-logo.png` (scaled to 600 px) and
  `offroad-logo.png` beside `logo.png`, resources WORLD_LOGO / OFFROAD_LOGO / USA_LOGO (`game_logo`, launcher.cpp). The
  menu over a game shows that game's logo (before: only Cruis'n USA had one, World and Off Road showed none); Home
  shows the game's logo when its starter started the program, the V-Unit logo otherwise. Checked: the pause window of
  all three games (`--pause-at --pause-shot`). Not captured: Home and the menu drawn into the game's own window
  (OpenGL; same function), no capture exists for those.
- **One program, three starters** (12 December 2026; the user asked for a smaller package): `MidV Recomp Launcher.exe`
  holds the launcher, the games and every picture once. `Cruis'n USA.exe`, `Cruis'n World.exe` and `Off Road
  Challenge.exe` are starters of about 160 KB (`src/platform/game_starter.cpp`) that start it with `--app usa|world|offroad`
  in front of their own arguments, wait for it, return its exit code, and end it when they are ended (one job). `--app`
  sets what CRUISN_APP_KIND set at build time before (`g_app_kind`): the game, a bare `--play`, the window's icon,
  Cruis'n USA's logo, the desktop shortcut (to the starter). Before, each of the four programs was 15 MB, 11.7 MB of it
  pictures, Off Road Challenge's twice. Checked: the three starters with `--play` and `--shot` show their game, the
  window has the game's icon, the game ends with its starter, the launcher alone opens Home. Side effects: the
  firewall asks once (one program listens); in the taskbar a game shows as MidV Recomp Launcher's window group, and
  pinning that pins the launcher, not the game (not handled).
- **RecompLauncher** (12 December 2026; the user asked for it, following elripalda/RecompLauncher `docs/ADD-SUPPORT.md`):
  `recomplauncher.json` at the top of the repository, copied beside the programs by every build (CMakeLists.txt, kept
  by `bundle.cmake`). Three games in one package (`games`), each with its MAME zip as its input, started as
  `MidV Recomp Launcher.exe --play usa|world|offroad --rom <zip>` (new: the launcher's program takes `--play <game>`
  and goes straight into that game; the game programs' bare `--play` is unchanged). Saves: `nvram/*.nv` per game;
  settings: seven `[video]` keys of `cruisn.ini`. Under RecompLauncher (`RECOMPLAUNCHER=1`) the first start does not
  ask about a desktop shortcut. No self-update exists to turn off. Badge in the README (the project is not in the
  catalog yet, so it links to recomplauncher.com). Checked: the schema (0 errors), the three games started that way
  from a copy of the package with a ROM path with spaces, the launcher alone still opens Home. Not checked: the
  RecompLauncher program itself (not installed here), the first start without a configuration (it would run with
  force feedback on), the shortcut question's absence. **For the next release:** name the zip
  `MidV-Recomp-<version>-Windows-x64.zip` (the launcher picks a file by "Windows" and "x64"), and keep
  `recomplauncher.json` at its top beside the programs.
- **Off Road Challenge, every track to the finish** (12 December 2026, OFFROAD_STATUS.md): the autopilot steers now
  (`machine/offroad_pilot.h`: it follows the trail of the opponents' trucks). One race on each of the six tracks
  reached the finish and the next race in the headless tool with the translator, with the module, and in the game
  program: 18 of 18, no stop. Open: driven at 4:3 and the original's settings only; Baja and Ol' South with 1 to 2
  seconds left on the clock.
- **Loading picture**: the game that is loaded decides it (`Splash::show`, `OFFROAD_BACKGROUND` in every program);
  Off Road Challenge started from the launcher's program showed Cruis'n USA's. `assets/offroad-splash.png` is the
  picture the user sent. The resource is in all four programs (since 12 December 2026 in the one program); the loading window itself was not captured.
- **The picture against MAME**: the software renderer is MAME's to the pixel in about 82,800 frames of all three
  games (one frame of boot text differs by a palette's timing); OpenGL and Vulkan at 1x differ in 0.05 to 0.1 % of
  the pixels after a shader fault was corrected (every polygon a row and a column short). GRAPHICS.md, "Against
  MAME"; the test: `tools/mamecmp`.


## Known problems

- OpenGL / Vulkan at 1x: single texels of large near polygons differ from the software renderer (0.05 to 0.1 % of a
  race picture, small differences of colour). Not looked for a cause.
- The headless tool's Cruis'n USA shows U10 to U13 red in the power-on test (the program is patched in RAM), and
  `MachineInputs::dsw` has "motion" on although its comment says off (12 seconds more boot without fast boot).
- Pictures in between: what is not on its way is listed at the end of GRAPHICS.md (new objects, particles, World's
  far ROM-list things, the HUD); whether the user still sees the faults of 30 November is open.
- Picture faults of Cruis'n World: WORLD_STATUS.md, "Known problems". Off Road Challenge: OFFROAD_STATUS.md.

- The translator's code generator and the interpreter's loop are still linked into the game programs (one source of
  the cores for all programs); a game program cannot reach them. Taking them out of the binary needs the cores built
  a second time without them.

## Open

- More pictures a second: out for now by the user's decision; do not bring an option back unasked.
- Cruis'n World's other tracks against MAME in a race (the track must be chosen by the wheel in `record.lua`; a poke
  loads the wrong textures).
- The 0.05 to 0.1 % of OpenGL / Vulkan at 1x, if the graphics renderers are to be exact too.
- Committed and pushed to `origin/main` on 11 December 2026 (`17ff4f2` and what follows it).

## How four other projects get more pictures a second (read on GitHub, 11 December 2026)

Read before any new work on 60 pictures a second. None of them is "uncapped" by running the game faster without
limit; three kinds:

| Project | Game logic | Extra pictures |
| --- | --- | --- |
| spacestate1/namco22-decompile (0.11.1) | unchanged, 59.9 Hz (the games run at 60 by themselves) | System 22: the finished picture shown again. System 23 host (`tc2/src/tc2_render.c`), above 100 a second only: the render list's entries (matrices) of frame N moved back towards N-1, paired by model / priority in list order, half a frame of delay |
| spita90/konami-viper-recomp (0.24.7) | unchanged, 29 a second; "60 fps is not realistic" without halving every constant | the game's own flush routine run again in a sandbox with each object's matrix part of the way (`runtime/interp.c`); pairing by the command after the matrix, 98 % paired; HUD, particles, textures at the game's rate; one game frame + a vsync of delay; taken out of one game (Xtrial) whose wheels jerked |
| mourix/VCThunder (0.5) | unchanged, 30 a second | all of the game's memory blended halfway to the tick before, the game's own draw run on it, memory put back (`src/drawreplay.c`); words matched by address; HUD, particles, water at 30; half a tick of delay; called "especially heavy" by its author |
| meathax/gauntletdarkleg | **changed to 60 while a level is played**: the game is delta-timed and waits for `g_minFieldsPerFrame` = 2 fields; the port writes 1 and doubles the emulated CPU clock (`runtime/game_rate.h`). Menus, demos, replays, netplay stay at 30; a governor goes back to 30 when the PC is too slow | above 60 and at 30: the scene graph read from the game's RAM, objects paired by node address, matrices blended, particles computed again from their age, HUD from the newer frame, one logic frame of delay (`runtime/scene/scene_interp.cpp`) |

What it means here:

- Only Gauntlet has native 60, and only because its game is delta-timed with one word that sets the rate. Cruis'n
  USA is built the same way: `FRAMRATE` (CUSA.ASM `MWAIT0`) is the minimum of vblanks per frame, and movement is
  scaled by `NFRAMES`. That is the withdrawn `smooth_frames` (PERFORMANCE.md, "Smooth frames"): it ran, and what broke
  was the process dispatcher (`NEXTPRC`, MPROC.ASM) counting every `SLEEP n` per game frame - countdown, texts and
  attract sequences twice as fast. Gauntlet names the same class of fault ("118 functions count fields") and solves
  it by keeping 60 to the levels and by its clock words. The open question for native 57.9 here is therefore
  narrow: make `SLEEP` and the other per-frame counters count vblanks, in the race only. World and Off Road Challenge:
  whether their loops have such a word is not looked up.
- Every interpolating project accepts what we tried to remove: HUD, particles and animated textures at the game's
  rate, unpaired objects not moved, a delay of half a frame to a frame, and a few per cent of objects not paired. Our
  `tween` is Viper's and VCThunder's method (the game's own draw routine run again); it is not behind them in kind.

## To continue

- The game's original 1994 source was moved from the repository's root to `original-source/` on 11 December 2026
  (the user: the file list on GitHub was too long). Older texts that say "the repository's root" mean that folder.

- The newest sources are in the worktree `F:\cruisin-usa-pc\.claude\worktrees\disable-60hz-issues-f3f288`
  (branch `claude/disable-60hz-issues-f3f288`): the same commit as `origin/main` since 11 December 2026, with its build tree.
  It was copied on 11 December 2026 from the worktree `reverent-hamilton-5d3b48`, which is one day's work behind now.
  The main folder is on an October branch. A fresh worktree starts from an old commit: copy from the newest one.
- Build: `cmake -S pc -B pc/build -DCRUISN_ROMS=D:/Mame/roms -DCRUISN_MODULES="4.5;world-2.4;world-2.5;offroad-1.63"`
  (Zig 0.17.1 in `pc/third_party/zig`), then `cmake --build pc/build --config Release` (15 minutes the first time;
  a change to `midvunit.h`, the CPU cores or the headless tool makes the four modules again, 10 minutes). The package
  goes to `CRUISN_RELEASE_DIR`. A game program started from `pc/build/bin/Release` takes the modules of
  `pc/build/modules`; copied anywhere else it needs a `modules` folder beside it.
- Tests: `tools/ident/identity.sh` (translated code against the interpreters), `tools/ident/coverage.sh` (modules),
  `tools/mamecmp/compare.sh` (the picture against MAME's). A game program for a test gets its own ini (`--ini`:
  window, `[audio] volume = 0`, `[ffb] enabled = false`, `[game] rom_folder`).
- Shaders: after a change to `src/video/shader_src.h` run `python pc/tools/compile_shaders.py` (glslang in
  `F:\_ref\glslang_dl\bin`) so that Vulkan gets it too.

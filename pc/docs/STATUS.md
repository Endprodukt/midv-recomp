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
  force feedback on), the shortcut question's absence. Released in v0.4.0 (12 December 2026) as `MidV-Recomp-0.4-Windows-x64.zip`, 61 MB, with
  `recomplauncher.json` at its top beside the programs; keep that name pattern for later releases.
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
- Cruis'n Exotica (`crusnexo`, ROMs in `D:/mame/roms`), started 14 December 2026 in worktree
  `cruisn-exotica-recompile-d4159a` (uncommitted). Board: Midway Zeus 2 - TMS320C32 at 60 MHz, Zeus 2 graphics,
  DCS2 sound on an ADSP-2104, Midway I/O ASIC + serial PIC, FireWire link (TSB12LV01A + IBM21S851), M48T35 clock.
  - State: runs MAME-exact headless (`exotica_headless`, interpreter, about 2x real time). Checked against the user's
    MAME (`F:/mame/mamenewtest.exe`, 27 Sep 2026 = source f27c1282a1d) with a copy of `D:/mame/nvram/crusnexo`:
    - attract mode, 6,000 frames (105 s): all 28 pictures (every 60 frames to 600, then every 300) bit-identical;
      main RAM (0x40000 words) identical in all 60 samples, every 50 frames to 3,000;
    - played, 12,000 frames (3.5 min; `--inputs` script: coins, start, a race on Mars to the results and Continue,
      wheel, gas, brake, shifter, view buttons, radio; MAME plays the same file through a Lua read tap): all 40
      pictures (every 300 frames) and all 24 RAM samples (every 500) identical.
    A fresh NVRAM stops at the wheel calibration, in MAME too.
  - Time is MAME's own: `src/emu/mame_sched.{h,cpp}` (attotime, timers, timeslices, quanta, exec devices with
    MAME's queued input lines, pulse_input_line, suspend/reset, eat_cycles, abort_timeslice) and
    `src/emu/mame_screen.h` (screen_device's timing: vpos, time_until_pos, VBLANK timers, configure, partial
    updates). Every timer MAME runs for crusnexo is there (sound manager 50 Hz, timekeeper second, PHY reset, PIC2
    time-write window, Zeus int/vsync timers, screen, DCS sample/SPORT0/internal timers, line queues and pulses),
    devices in MAME's order (C32, then ADSP). This is what made it exact: before, the sound board was advanced to
    the CPU's time on every access and the demo picked another car from frame ~3,050.
  - Files (all new, beside the V-Unit's): `src/machine/midzeus2.{h,cpp}` (the board: memory map, ROMs of all six
    MAME revisions from the merged zip, I/O ASIC, PIC, timekeeper, FireWire link and PHY, disk ASICs, lamps,
    analog), `src/video/zeus2.{h,cpp}` (generated from MAME's `src/devices/video/zeus2.*` by
    `python tools/port_zeus2.py F:/mame src/video`; every replacement checks its count, so a changed MAME source
    stops the script instead of producing a wrong port; MAME's timer and XTAL lines stay as they are),
    `src/video/zeus2_compat.h` (rectangle, rgb_t, bilinear filter, poly_manager as MAME's), `src/video/zeus2_host.h`
    (attotime, XTAL, emu_timer and the screen from `src/emu`), `src/main_zeus2_headless.cpp` (`--nvram DIR`,
    `--every N`, `--dump-ram FROM EVERY DIR`, `--inputs FILE`). CMake: library `machine_zeus2`, program
    `exotica_headless`. The cores got `icount_ptr()` for the scheduler.
  - `src/audio/dcs2.{h,cpp}` are copied from the War Gods worktree (`disable-60hz-issues-f3f288`, uncommitted there)
    and extended additively: `Dcs2::Variant::Rom2104` (ADSP-2104, ROM boot, SDRC EPROM banking, no polling speedup
    as MAME's crusnexo has none) and `Dcs2::attach(scheduler, host)` (MAME's scheduling; without it War Gods' cycle
    model is unchanged). `adsp2100.h` got the same `set_ireg_state` as in War Gods. Merging both branches will
    conflict in these files: take this version.
  - Shifter: IN1 bits 8-11 active low (neutral 0x0f00), as the MAME build we compare against reads them; MAME's
    newer source (hshift_helper, PR 16770) has them active high with DIP SW1-4 off. Which one real cabinets had is
    not documented anywhere (manual 16-40077: gear wires to a black "Gear Ground", no NO/NC; research 14 Dec).
    Check with the user's real shifter before the GUI.
  - Research for hardware facts beyond MAME (14 Dec 2026): no Zeus 2 datasheet, schematics or measurements are on the
    web; everything newer comes from 2026 MAME PRs, all already in `F:/mame`. Checked here: the C32 timer's period
    register and TINT (MAME has neither) do not matter for Exotica - it sets timer 0 to period 0xffffffff with GO
    and HLD and enables only INT0/INT1 (IE = 3), so the counter wraps at 2^32 exactly as MAME's truncated count.
    Left as MAME on purpose: disk ASIC JR id 0xa0 (real chips are rev A8 or AB; the game tests only the high
    nibble), the PIC answering 0xff while a clock-write command waits for its next nibble (PR 16607, unmerged, seen
    on mk4's PIC; only the operator's Set Time/Date could need it - unverified for Exotica's PIC).
  - Recompiled like the other games (14 Dec 2026): `cruisn_mkmodule --generator exotica_headless ... --rom
    crusnexo.zip --ver exotica-2.4` makes `exotica-2.4.dll` (both programs, main CPU 13,087 blocks, sound 4,430;
    about 100 s; the build does it with `CRUISN_MODULES` containing `exotica-2.4`, not packaged until there is a game
    program). `exotica_headless` takes `RECOMP_DLL=<module> STATIC=2` (strict: a block the module lacks prints
    `STOPPED`), `JIT`/`DCSJIT`, and `RECOMP_OUT` for the generator. Strict from the module, nothing translated or
    interpreted, still identical to MAME: the played 12,000 frames (24 RAM samples, 40 pictures) and the fresh-NVRAM
    run through the wheel calibration to the board test (29 pictures, every 50 frames from 1,000 to 2,400).
    Two faults of the sound translator found on the way and fixed in the shared cores:
    - a latch write is MAME's `synchronize`, a timer at once that ends the timeslice: a translated block went on to
      its end, the sound CPU answered the host a few instructions early, and after the calibration the board test
      showed U2 red (MAME: green). `exec_device::breakptr` (the ADSP's `m_jit_break = 2`) now makes the block leave
      after that instruction, in the translator and in the recompiled code alike;
    - the sound program boots again (ROM page 0 to internal RAM; it loads a second stage from page 2 to 0x3980,
      8 bytes per instruction, then the main program): a block's DO-UNTIL loop-end marks depended on what had run
      before, so the module's block at 0x40 did not fit after a reboot. `recomp_write` now marks every address any
      DO UNTIL names (MAME tests the loop end at every instruction; an extra test does nothing).
    Speed with the module: 8.5x real time in the calibration, 2.4x in the played run (races are the Zeus renderer).
  - Game program (14 Dec 2026): `src/main_zeus2_win.cpp` (`exotica_run`), entered from WinMain with `--app exotica`
    (starter `Cruis'n Exotica.exe`, icon `assets/exotica.ico`, a plain original picture) or `--play exotica`, or the
    launcher's "Play Exotica" (Home). The module `modules/exotica-2.4.dll` runs static and strict, as the other games';
    without it a message and the end. GDI picture at the chosen aspect (4:3 the cabinet's; HALFTONE with smooth output), F11 / Alt+Enter fullscreen, F12
    screenshot, Esc quits. Paced at the board's 57.13 Hz (1142 frames in 19.8 s measured). Sound: DCS2 stereo through
    `AudioOut::push_stereo` (new; mono callers unchanged). Inputs through Controls: the V-Unit actions map to SYSTEM/IN1
    (coins, start, test, service, volume, radio, views 1-3), new actions `view4` and the keypad (`keypad0`-`9`, `_hash`,
    `_star`, on the number pad by default); gear, wheel and pedals as MachineInputs. Force feedback: the wheel motor byte
    (signed, -40..+37 in a race) to `Controls::ffb_update`, the same format as WHLCTLZ. Save: folder
    `nvram/cruisn_exotica_2_4/` (nvram, m48t35, ioasic, as MAME's). Without one the program does what a new cabinet's
    owner does once: the wheel calibration with the extremes (wheel 0x10/0xf0, pedals 0/0xff), the board test, then saves.
    Test switches: `--shot PNG --shot-frames N` (unpaced), `--frames N` (paced), `--inputs FILE` (headless grammar),
    `--nvram DIR`. Checked: the played script through the program, frame 3000 identical to MAME; first start without a
    save (board test all green, then attract); window capture from the starter.
  - RELEASE: not packaged. This branch and the War Gods branch (`disable-60hz-issues-f3f288`) both change the launcher
    program; a build of either one copies its own `MidV Recomp Launcher.exe` into RELEASE. On 14 Dec a build here did that
    and was put back (launcher, README.txt, recomplauncher.json from the War Gods tree). This build tree now packages
    into a scratch folder (`-DCRUISN_RELEASE_DIR=...`). Exotica goes into RELEASE once the two branches are merged.
    Conflicts to expect at the merge: `src/audio/dcs2.*` (both add it), settings (game ids), launcher Home, starters, `recomplauncher.json`.
  - Pictures (14 Dec, the user's): loading background `assets/exotica-splash.png` (the cabinet's marquee), launcher logo
    `assets/exotica-logo.png`, desktop icon `assets/exotica.ico` / `exotica-icon.png` (the wheel logo). The splash shows
    while the board powers up (fast boot: up to 4000 frames run unpaced until the first colourful picture after frame 300).
    Measured: start to the first game picture 4.7 s, the power-up 3.7 s of it (about 1440 frames). Shorter would need
    the self-test cut out of the program - not done (MAME-exact).
  - In-game menu (14 Dec): with OpenGL the options menu over the game (GameMenu as overlay, as the V-Unit games); with
    Vulkan and the CPU renderer the launcher's pause window (`pause_window_run`) over the frozen picture: Continue, Save,
    Return to attract (save, reload, reset, power-up), Exit. Test switches `--pause-at N`,
    `--pause-do continue|attract|exit|controls` (controls: that page, then exit), `--pause-shot PNG`; all checked. The
    keypad and View 4 are bindable on the Controls page (keyboard and controller; hidden in the V-Unit games' pause menu). Volume, latency, aspect and HUD placement
    apply on return; internal resolution, supersampling and the picture look apply at once (OpenGL / Vulkan); aspect and
    widescreen with the GPU from the next start (as main_win.cpp). Texture filtering and perspective correction do not
    apply: the Zeus 2 always filters bilinearly and divides per pixel.
  - Internal resolution on the GPU (14 Dec, user: "nur mit Vulkan oder OpenGL", as the other games): the renderer
    setting chooses. CPU: MAME's picture through GDI (widescreen from the display buffer below). OpenGL / Vulkan: the
    board's frame buffer is still drawn by MAME's rasterizer (the game sees MAME's machine; tests and the CPU picture
    unchanged), and every polygon, clear and texture write is also handed to `Zeus2Gpu` (`src/video/zeus2_gpu.*`, via
    `zeus2_gpu_sink` in zeus2.h) which batches them to the backend: `IVideoBackend::zeus_waveram / zeus_palette /
    zeus_draw / zeus_clear / zeus_blit` (gl_backend.cpp, vk_backend.cpp), drawn on the V-Unit pages at `internal_scale`
    (with supersampling, `render_scale`) with the shaders `kZeusVert` / `kZeusFrag` (shader_src.h; SPIR-V via
    tools/compile_shaders.py): MAME's rules per pixel - 24-bit depth (LEQUAL, test/write per polygon, depth-clear and
    floor), the five texel layouts read from waveram 0 as an R32UI texture, bilinear palette colours, transparent texel
    discards, embedded alpha, RGB555 direct, the blend with the polygon's own source/destination factors (dual-source
    blending, Vulkan needs `dualSrcBlend`). Palettes go into a ring of 4096 rows. The two frame buffers (rows 0 and 400)
    are two pages; the displayed one (zeusbase 0x38) is latched at the end of each machine frame and shown by the present
    pass (aspect, integer scale, picture tube). Screens the host writes pixel by pixel (power-up tests) are laid over the
    page from the CPU picture. HUD to the screen edges as on the CPU. Checked: 1x against the CPU picture of the same
    run, 99.3-100 % of pixels within 8 levels (attract, race, 2D screens; the rest float rounding of the blends);
    4x 21:9 in OpenGL and Vulkan, 5500 frames in 37.6 s unpaced without display sync (about 2.5x real time);
    the pause menu over OpenGL, continue / exit in both. `--shot` with a GPU renderer also writes `<shot>.cpu.png`
    and prints `video: <backend>, <scale>x` to stderr. The power-up behind the loading picture draws nothing on the GPU
    (attached afterwards; attaching sends all of waveram).
  - Widescreen with the CPU renderer (14 Dec, `src/video/zeus2.cpp`, settings `aspect` + `widescreen_hack`, HUD placement `hud`): polygons are
    drawn a second time on a display buffer, clipped `wide_margin_for()` columns (86 for 16:9,
    192 for 21:9) beyond the render window; clears and the
    host's frame writes go to both. The game culls generously: the sides are full of world. During a race (RAM 0x78 = 1)
    the 2D polygons (depth test off, render reg 0x14 bit 0x20, or depth 0) in the outer thirds move to the edges by
    margin x spread. Margin 0 leaves MAME's path untouched: the comparison run (28 pictures to frame 6000, module,
    static) is 100 % identical to MAME after the change; with 16:9 the 4:3 middle is identical too (99.98 % in one
    picture: polygons crossing the old edge are rasterized from the wider clip). Headless switches `WIDE=<columns>`,
    `HUD=<spread>`.
  - Force feedback (14 Dec, `src/machine/zeus2_telemetry.*` -> `Telemetry` -> FfbModern, as USA / World): see
    "Exotica force feedback" below. Headless `TLOG=<every>[,<from>]` prints telemetry and FfbModern's output.
  - Force feedback strength of its own (14 Dec): `[ffb] strength_exotica` and a fourth slider on the Force feedback page
    (before, Exotica silently used USA's: `S.ffb.game` was not set for it).
  - Cabinet outputs (14 Dec, Outputs page, as the V-Unit games): `Outputs::start(cfg, names, count)` takes a game's own
    list; Exotica sends MAME's crusnexo names - `lamp0..7`, `digit0..6` (the tachometer's digits, 4-6 used), `led0..31`
    (its LEDs, 0-23 used) - and `WHEEL MOTOR`, game name `crusnexo` unless another is set. Checked over the network
    output: `mame_start = crusnexo`, the digits and LEDs change through a race.
  - Draw distance, what is known (14 Dec): the object loop at 6860 (2.4) tests depth + radius against the word at 67DA
    (204,800; copies at 18D1, 14132, 14552) and then a 5000-entry 1/z table (index z >> 4, clamped) for the screen test.
    Raising 67DA (and all copies) to 300-400 % changes nothing: no object in the list lies beyond about 206,000, so an
    earlier stage chooses what is in the list - most likely by track sections, as the V-Unit games do. That stage is
    still to be found; the far limit at 67DA and the 1/z table will have to move with it.
  - Bezel: the bezel support lives in the War Gods worktree (`video/bezel.*`, `[video] bezel_usa/world/offroad/wargods`);
    at the merge Exotica needs `bezel_exotica` and the frame drawn by its present path.
  - Not done: draw distance (see above; it already draws far) and with it the fade-in at the draw distance (the V-Unit games fade the extra band
    they draw beyond the setting; without that band a fade would shorten what is seen). With widescreen the game still
    leaves out what lies outside its own 4:3 view at the far edges (a hill cut off at the side, seen at 21:9), nicer shadows (Exotica draws its own; no replacement made), per-game settings in the
    launcher (the user plans a rework for more games), lamps/tachometer LEDs on screen, the link between cabinets
    (FireWire answers as an unconnected node), the "Play Exotica" button only checked in code, not clicked. Sound is not
    compared with MAME yet (RAM and timing being identical, the DSP's output should be). The launcher's ROM-folder
    browse title names only three zips.
  - Exotica force feedback: player car record at RAM 0x11400 (word addresses): +00..02 position; +04..0C 3x3 matrix
    (column 0 the car's right, column 2 its front; heading atan2(M02, M00) grows to the right, Telemetry y_rot is its
    negative); +1E + 8 i five points (centre, RF, LF, LR, RR as USA): +0..2 position, +3 suspension (negative =
    compressed), +5 the same limited, +7 ground polygon (0 = in the air; polygon word +14 the surface: 0x300 road, 0x310
    roadside, 0x900 Mars ground); +4E front wheel angle (radians, + left); +53 mph; +5B collision state (7 car knock,
    1 spin with +5C the turn left); +61 gear; +62 rpm 0..47; +83..85 world velocity per frame; +9D flags (0x20 sliding,
    0x1 wheelspin, 0x400 shift). RAM 0x78 = 1 while a race runs. Wall and rail hits: a jump in the car-frame velocity
    above 12 a frame with no collision state (20 frames' quiet after a spin ends). Side of a road exit from which
    wheels left the road. Checked on Hong Kong (car knock, spins, rail scrapes, kerbs) and Mars (jumps, landings).
  - MAME source in `F:/mame` (the user's fork, upstream merged 14 December 2026, not built or pushed).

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

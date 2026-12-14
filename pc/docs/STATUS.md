# MidV Recomp: state and what is open

Short and current; the long accounts are in the other files of this folder (GRAPHICS.md, PERFORMANCE.md,
RECOMPILATION.md, WORLD_STATUS.md, OFFROAD_STATUS.md, NETWORK.md, TEXTURES.md). Remove what is done.

## State (14 December 2026)

- Five games in one package since the merge of 14 December: Cruis'n USA, Cruis'n World, Off Road Challenge, War Gods
  (V-Unit family, Seattle board) and Cruis'n Exotica (Zeus 2 board), each with its starter, module and launcher button.
  The entries below from before that date speak of three games.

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
  (GRAPHICS.md); the native rate changed the handling in about 30 places (PERFORMANCE.md; corrected below). Display sync and
  "Game timing" are not 60 Hz options and stay.
- **Linked play is marked work in progress** on the launcher's Network page, and its "Online" part is greyed out
  (`page_network`, `BeginDisabled`; the user: until they have tested it themselves). The local network part works as before.
- **Linked play, what a game reads from the link** (11 December 2026, NETWORK.md "What a game reads"): Cruis'n USA
  and Cruis'n World read everything that arrived since their last read as one packet, instead of the newest only.
  With MAME's way a linked race did not start in 4 of 6 runs with 20 to 170 ms between two games on this PC; now in
  11 of 11. Four cabinets of Cruis'n World hold together up to 200 / 400 ms with bursts of 150 ms; Off Road
  Challenge's four take half a minute longer to find each other there. Open: above about 200 ms one way the game's own 30 frames run out; not played by people; "Online" stays
  greyed out until the user has tried it.
- **World and Off Road at a frame per vblank, measured** (12 December 2026, PERFORMANCE.md, "Cruis'n World and Off
  Road Challenge at a frame per vblank"): both have a frame time step like USA's NFRAMES (World D4C1, 52 readers; Off
  Road 1C849, 136). Forced to a picture per vblank (a try, taken out again), World's car keeps its pace (5 to 13 %
  behind), Off Road's truck accelerates twice as fast (same top speed, same way per vblank at the same speed); both
  start the race about 95 vblanks early. Nothing is in the program; the 60 Hz options stay out.
- **Cruis'n USA at a frame per vblank, corrected place by place** (12 December 2026, PERFORMANCE.md, "The places
  corrected"): 33 hooks (`nr_find_sites`, `nr_correct`; slots 80 to 119) for the player's car, the camera, the
  opponents, the traffic, the train and falling signs; smoke, sparks, a shaking tree, a coconut and the helicopter
  are back at the game's own pace. Same scripted drive, four tracks: the car 20 to 80 units from the original's at
  vblank 200 (283 before), the opponents' mean speed +0.5 % (-9 % before). Still only `--native-rate 1` /
  `NATIVERATE=1`; not in the launcher or the ini. Open: animals, COMMDRNE, sound lock-outs and the train's horn by
  calls; not played by hand.
  Flicker fixed the same day (the user: "FREE GAME FOR 1ST PLACE" at the start): texts added by a process at the
  original's pace count their life in its frames (TEXT_ADD, ISFROZEN), and the tyre smoke runs every vblank with its
  steps corrected (its puffs were cut flat at every other vblank). The pink in the shift gate is not a fault: an
  opponent's red car seen through it.
  Turns smoothed the same day (the user: "Drehungen so sprunghaft"): the camera's matrix for the drawing is made from
  its angles exactly instead of in 1/1024 turn steps (DIRQ, put back after it; 40 sites now, every slot from 80 to 119 taken).
- **HD texture packs for War Gods and Off Road Challenge** (13 and 14 December 2026, the user's request; TEXTURES.md,
  "War Gods' pack" and "Completeness check and three faults it found"):
  - **Method.** 4x, PBRify V4 / HDcube4 / HDcube-Alpha, built with `mkpack.py --each`. The pack carries fingerprints,
    and the game finds a picture by its texels where the export never saw it (`TexRepl::find_by_content`).
  - **Faults fixed on 14 December.** Two in the export (one-colour pictures with holes; a second place deleted the
    shared file), one in `merge.py` (parts left out), two in the lookup (256-place limit; first group instead of
    best).
  - **War Gods:** 832 MB. 99.976 to 100.000 % in the attract mode and four tours; the rest is one-colour rectangles.
  - **Off Road Challenge** (new): 511 MB. 100.000 % in all of these:
    - the attract mode and normal races;
    - races won or placed 2nd to 4th (the opponents held back);
    - standard and alternative vehicles;
    - a linked game of three cabinets.

    Every texture block in the ROM was measured as loaded (TEXTURES.md, "what the first export never showed").
    **Track menu tiles striped** (14 December, the user: Mojave and El Paso): TexRepl::lookup added up the areas of a
    group's places; with `--each` packs nested pictures (part_of) share a group and overlap, so six 72-column pictures
    "covered" the 128-column tile and it was drawn from another picture's atlas rows. Now the union of the parts is
    counted. Checked: the game program's track menu with the RELEASE pack is clean. Not checked here: REPLMISS
    coverage over the Off Road tour (groups that reached 100 % only by double counting are now missed, as they should be).
    **Stutter with the pack at a War Gods fight's start and at "PROVE YOURSELF!"** (14 December, the user): every write
    to texture RAM changed tex_gen, and every change made TexRepl decide every rectangle and check every place again.
    While War Gods loads a fight that is every picture: 8 to 10 pictures of 200 to 280 ms each (headless `PACE=3
    SLOWMS=12`, Ahau Kin's tour). Now each texture row keeps the stamp of its last write (MidVUnit tells TexRepl::
    rows_written at the four places it writes texture RAM): a place is hashed again, and a rectangle decided again, only
    when its own rows were written; a rectangle's hash is shared by the places on it; a rectangle with much to check
    (hundreds of places, every fight's own, up to 18 million texels) has its places hashed on threads that stay
    (TexRepl::HashPool). Same replacements polygon for polygon (the headless counts every 600 frames unchanged).
    Measured in the game program (the user's settings, attract fights, `--perf`): the game's own two slow pictures at a
    fight's start are 34 and 38 to 46 ms without the pack, 30 to 34 and 63 to 68 ms with it - one picture about 25 ms
    longer, instead of seconds. Fatality: no slow picture left.
  - **Not done:**
    - Neither pack is in git; they live in the texwork folder.
    - Neither was played by hand; only headless runs and game-program shots.
    - USA and World: their packs are not on this PC, and their exports from before 14 December lost pictures
      through the export fault. Redo them if wanted.
- **OPEN: War Gods stops after a fatality with blood** (found 14 December 2026 by the texture export): headless
  `WGTOUR=3 WGHEAP=1 WGBLOOD=1 WM=256 WMPAGE=1` (Pagan's tour), the fight against fighter 5: "FATALITY!" at frame
  ~38,000, then from frame 38,580 the game draws nothing more (`quads=0`; the CPU runs on, pc changes), the picture
  stands. Repeatable to the frame. The floor is full of blood drops at that point. The same tour without blood (`WGBLOOD=0`) and
  the other 18 tours (with and without blood) ran to the end.
  Not yet known:
  - whether it needs "More polygon memory" (`WGHEAP`);
  - what MAME does there.
- **Ghost inputs with a Switch Pro Controller** (GitHub issue 6, 12 December 2026): not changed yet. Likely cause:
  Steam (or another tool) puts the controller in its full report mode, which Windows' DirectInput driver reads as
  random input; a pad without the Xbox layout steers the launcher's menu by its hat (`Controls::menu_nav`). Questions
  for the reporter (Steam running? joy.cpl moving by itself?) given to the user; possible fix: skip a Nintendo
  DirectInput device (VID 057E) while it is also present as an XInput pad.
- **The game opened on the second monitor** (GitHub issue 7, 13 December 2026: "will not play on my main monitor when
  hooked up to a dual monitor setup"). With no monitor ever chosen (`monitor = 0`, `monitor_device` empty: the
  defaults) `find_monitor` (platform/monitors.cpp) took the first monitor Windows lists, which need not be the main
  one. Now that case is the main display; a monitor chosen in the launcher (device name) wins as before. Built into
  RELEASE at 23:13; this PC has one monitor, so the two-monitor case itself is NOT tested (the game still starts on the one).
- **Cruis'n USA's ending with the President played twice as fast** (GitHub issue 5, 12 December 2026; "plays correctly
  on 0.1"). The hot tub scene (HOTTUB.ASM) sets no governor (FRAMRATE 0) and counts its sequences in game frames; the
  emulated CPU finished a frame in one vblank (as in MAME). Up to 0.1 it took two by chance: the game read every DIP
  switch as 0, "link present" (DIP_COMMP), and did a link's work each frame; the switch reading was corrected on 27
  November (released with 17ff4f2). Found by bisecting v0.1 to v0.3 with the headless tool (the ending reached with
  TRACK=13 USA=1 AUTOPILOT=1). **Now, by the user's decision (12 December: "das von Version 0.1 auf das Ende, NUR
  ENDE"):** the ending has 0.1's pace, two vblanks a picture throughout, and nothing else is changed. The game waits
  for the drawing hardware at the top of its main loop (CUSA.ASM MAINLOOP: DMA_WT); in the ending (BONUS_WAVE 14,
  RACE_MODE RM_SINGLE, MINFIN | MWATER in _MODE, FRAMRATE 0) it is reported busy until the vblank after the page swap
  (io_read FIFO_STATUS; in the native schedule the program is held there). Measured: 2 vblanks for every picture of
  both camera moves, in both schedules and with the module; 0.4: 1.
  Tried first and taken out again: the board's drawing time (50 ns a pixel, World's figure) wherever FRAMRATE is 0.
  It gave the ending 2 vblanks in its main part (668,000 pixels a picture) but 3 and 4 mixed in the zoom out to the
  credits (950,000 to 1,050,000 pixels), which the user saw as "hakelig"; the figure is not known for this board, and
  it also slowed the attract mode's logos and tables.
  What else 0.1 had from the same cause (measured, headless): the other screens without governor after a race also
  2 vblanks instead of 1 (0.4: 80 % 1), and in the race 8 % of the pictures 3 vblanks instead of 2 (0.4: 1 %). Those
  stay as in 0.4. To see the ending in the game program: `--app usa --autoplay --autopilot --track 13 --usa-tour` (the
  last leg as part of the tour; `--usa-tour` is a test switch like the headless tool's USA=1).
- **Cruis'n World: a dark dot on the road beside the rev counter** (the user, 12 December 2026): one solid texel in
  the top left corner of the rev counter's picture (texture 0E4A, texel 0,0), in the game's data and there at the
  arcade's settings too (PIXWHY=420,290). `clean_cutouts` now leaves it out: the picture itself reaches its
  rectangle's edges, so no single box does it - a keyed picture of the 2D routine with one lone texel in a corner
  (beside 400 texels or more) is drawn twice, once without the corner's row and once that row without the corner
  (`cutout_clip`, hud; gpu_add_quad). Checked in the game program, OpenGL, 4:3 and 21:9: the dot is gone, the rev
  counter whole. The CPU renderer of the headless tool does not take that path (as for the cars' cut-outs).
- **HUD at the edges: "0" and "N" in the picture at the start** (the user, 12 December 2026): the speed and the gear
  slide in with their panels (4.5: from x -94 and 602) and were placed as moving text, at their 4:3 places beside the
  panels already at the edges. A narrow moving string (at most 48 pixels) in the HUD's rows in the left or right third
  now goes to its corner on the way (`text_begin`); the track's name is not narrow.
- **Bezels** (12 December 2026, asked for by players; the user: also 16:9 on a 21:9 display, and one has to know which
  bezel is for which game): a frame around the picture where the window is wider than it. A PNG with a transparent
  screen in the middle (RetroArch overlays, The Bezel Project) in the folder `bezels` beside the programs, chosen per
  game on the Video page (`bezel_usa`, `bezel_world`, `bezel_offroad`; a preview and whether its screen fits the aspect
  setting), also from the menu over the game. The screen is found in the picture (`video/bezel.cpp`), the bezel scaled
  so that it lies exactly on the picture of the aspect setting - any resolution and display shape - and cut off at the
  window's edge; in 16:9 / 21:9 the menus' 4:3 picture is shown inside it. A screen of another shape than the picture
  (more than 4 % off) is not shown (noted in recomp.log). Drawn before the picture, laid on black: no reflections over
  the picture (Vulkan would need a new shader, and no shader compiler is installed). OpenGL and Vulkan with the present
  pass, the CPU renderer through GDI (drawn once per window size). Not part of the presets. Checked: USA in OpenGL,
  Vulkan and CPU at 4:3 in a 16:9 window, 16:9 in a 21:9 window, a 4:3 menu inside a 16:9 bezel, World in Vulkan, the
  wrong shape refused - the bezel's screen edge within a pixel of the picture's in every renderer. Off Road Challenge
  not run with one (the same code). No bezels come with the package (Midway's artwork).
- **Controller stick steering** (12 December 2026, the user, from players: "a controller steers like a self-centring
  wheel", "controller de-centering"): Controls > Analog, "Controller stick steering". Direct (the stick's position is the
  wheel's, as before) or Relative (the stick turns the wheel, the further the faster; let go, it stays, or returns at
  "Return to centre"); sensitivity and linearity (exponent 1 + (100 - x) / 50) with a graph of the response and the
  stick's push on it live. ini [analog] stick_mode/stick_sensitivity/stick_linearity/stick_return; the defaults are the old
  behaviour. Applies to an Xbox pad's left stick and a bound axis of a device that is not a DirectInput driving device
  (DeviceInfo::wheel); wheels stay 1:1. Under the options menu the relative wheel holds (the stick moves the cursor).
  The graph spans the stick left to right with the push live on it, and a bar under it shows the wheel (relative: worked
  out in the launcher from the stick, so it shows in the game's menu too). Shown: both modes, with a faked push. **Not tried with a controller in hand** (none here): the feel of the defaults for the
  relative mode (a quarter second to full lock at 100 %) is a guess; a wheel that Windows does not call a driving device
  would get the stick settings (harmless at the defaults).
- **Analog page rebuilt: steering, accelerator, brake** (12 December 2026, the user): each with its source (what works
  it now, Bind... / Clear as on Bindings), its settings, a response graph with the input live on it and a bar with what
  goes to the game - wheels, pedals, sticks and triggers alike. Accelerator and brake have their own deadzone ("starts
  at"), "full at" and linearity (`pedal_response`; ini accel_*/brake_*; the old pedal_deadzone is read into both). The
  Xbox triggers now get the pedal deadzone too (2 % by default; before: none). Shown with faked axis values (a wheel and
  pedals, a relative pad stick, a shaped accelerator); not tried with the devices in hand.
  **The Analog page takes the sticks off the menu navigation** (menu_nav(false); the d-pad still moves it), so trying a
  stick there does not move the cursor. Not tried with a controller in hand. (A second source per axis, and a stick or
  trigger in the buttons column, were built and taken out again on the user's word, 12 December 2026: one axis each,
  bound at the top of Bindings; the buttons column takes buttons only.)
- **The Xbox pad's d-pad gave no diagonals** (found 13 December 2026, the user: a jump forward in War Gods did not
  work): devices.cpp turned the four d-pad buttons into one hat direction, the first held. Now two held directions give
  the diagonal (4500 ...), which counts for both bindings (pov_matches). Not tried with a pad here.
- **War Gods move lists: a fifth of the window's height wide** (13 December 2026, the user: in 21:9 they covered the
  wide picture up to 4:3). Before: the whole room beside the 4:3 picture.
- **Pad defaults for every game and PlayStation pads** (13 December 2026, the user). Racing games: left stick steers,
  RT / LT accelerator / brake (both unbound defaults, as before), X A Y B gears 1-4, RB / LB shift up / down, Back coin,
  Start start, Home menu, d-pad up / right / down views 1-3, d-pad left radio (the user chose: the d-pad does not steer).
  Neutral has no pad button now. Buttons "Pad: racing defaults" / "Pad: War Gods defaults" on the Controls page set one
  game's pad bindings alone. A DualShock 4 (054C:05C4 / 09CC / 0BA0) or DualSense (0CE6 / 0DF2) over DirectInput is read
  as an Xbox pad (devices.cpp: buttons, sticks, L2 / R2 as lt / rt; base name "XInput", so every Xbox binding and
  default works with it; its own name in a capture). Not tried: no PlayStation pad here (the layout is the one both
  report under DirectInput, from their documentation, not measured); Steam Input / DS4Windows make them Xbox pads anyway.
  Other pads (Switch Pro, generic) bind button by button as before. The user's own ini keeps its wheel bindings.
- **The settings file is midvunit.ini** (13 December 2026, the user; cruisn.ini before). At the start an install with
  only cruisn.ini gets it renamed, its .bak too (main_win.cpp; tried in a copy of the package). bundle.cmake keeps both
  names, recomplauncher.json points at midvunit.ini.
- **Display sync off by default and in no preset** (13 December 2026, the user: with it the game does not run at its
  own speed). Both presets set it off; the checkbox stays ("changes the game's speed"). An existing ini keeps the value it
  has until the user switches it or picks a preset. Without it a 60 Hz display shows about every thirteenth game picture
  for three refreshes instead of two (the 29 November finding).
- **Frame pacing explained in the launcher** (12 December 2026, the user): a line "Display sync and VSync together (?)"
  at the top of Frame pacing with a table of what each combination does (`pacing_help`, launcher.cpp).
  **Variable refresh (G-Sync, FreeSync): no support of its own.** The driver's VRR applies to the window as to any other
  program; with display sync on, the swap then follows no fixed rate and the game falls back to its own clock at the
  display's reported rate (main_win.cpp, sync_clock: "variable refresh with the window in front"). Not tested on a VRR
  display (none here). Idea, not built: with VRR the cabinet's own 57.9 Hz would be smooth as well (VSync on, display
  sync off) - a check that recognises VRR could choose that by itself.
- **A recompiled module holds only the hooks set in the run that made it** (found 12 December 2026): the hooks that
  `setup_*_hooks` sets only when an option is on were missing in the modules, so the option did nothing in a game
  started with modules (the subpixel sky shift among them). The run that makes the modules now has `subpixel` and
  `idle_skip` on (main_headless.cpp). **Open:** the wide picture's margin and a draw distance above 100 % patch the
  program as well, and a module made with them does not hold the program of other settings ("no recompiled code for
  address 0000D0"); their hooks (USA clipl/side, World reject/clipl/objinit, Off Road reject/left/win/anchor) are
  still not in the modules. Fix: set those hooks always and let their handlers ask the option.
- **The package goes into `F:\cruisin-usa-pc\RELEASE` only** (12 December 2026, the user: "immer dahin, immer"):
  `CRUISN_RELEASE_DIR` is no longer a cache setting (pc/CMakeLists.txt); a worktree's build had kept its own RELEASE
  from an old cache.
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
- **RecompLauncher: setup step, copy check, War Gods' disk** (13 December 2026, the user asked for save backups, a setup
  step and a check of the player's copy, after a second read of the SDK docs). `prepare`: `MidV Recomp Launcher.exe
  --prepare --check-usa=<zip> --check-world=<zip> --check-offroad=<zip> --check-wargods=<zip> --disk=<chd>` (each one
  argument, left out by the launcher when that input is empty). No window: it loads each copy as the game does
  (`load_roms`, every ROM by its CRC from rom_crcs.h, the revision the ini names) and for War Gods checks u41.rom /
  u2.rom against MAME's CRCs and the disk's header SHA1 against MAME's DISK_IMAGE (all three revisions known: a disk of
  another revision is named). Prints `progress` lines; a wrong copy prints `wrong-input <input> <reason>` and exits 2.
  New input `wargodsdisk` (role other, optional, .chd): only when the disk is not in `wargods/` beside the zip; passed to
  the game as `--disk=<chd>` (`MidVUnit::wargods_disk`). Arguments of the form `--key=value` are read now (also quoted as
  a whole). Saves were already right (`nvram/*.nv` per game, the ini kept as `config`). No `dumps`: a MAME zip's own CRC
  depends on how it was packed, and the guide allows only verified values; the check is the setup step instead. No
  `check.ids` either (the guide's arcade ID is the set's name; how strictly that is matched is not documented).
  Our launcher names the CHD wherever it names wargods.zip (folder dialog titles, the ROM lines on Home, the game
  program's "ROM set needed" box). Checked (RELEASE build of 13 December, 12:39): the schema (0 errors); the step with the
  user's MAME sets (read-only): all four pass; none given: "Nothing to check"; the 08-15-1996 disk for the 11-07 set,
  crusnusa.zip as World, wargods.zip as USA, a .chd as the zip: each refused with its reason and exit 2; a zip in a
  folder with spaces and no disk beside it: refused for the disk, passed with `--disk=`. War Gods started that way
  (`--play wargods --rom <zip with spaces> --disk=<chd>`) to its title screen; Cruis'n USA without the new arguments
  as before. Not checked: RecompLauncher itself, the new launcher lines on Home (not looked at in a window).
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
- **War Gods** (the user, 12 December 2026: the last V-Unit game, as accurate as possible). The machine runs it
  (`pc/src/machine/wargods.cpp`, `--ver wargods` = MAME's wargods, the disk `wargods/wargods_11-07-1996.chd` beside
  `wargods.zip`; `wargods-1996-08-15` and `wargods-1995-12-11` the other two disks). Parts, each after MAME:
  - the disk: `pc/src/machine/ata_disk.cpp` (MAME's ATA hard disk, PIO, its busy times; libchdr from the Konami Viper
    recomp in `pc/third_party/libchdr`, its miniz renamed in `libchdr_static.c`; `pc/tools/chdinfo` reads a CHD).
    Sectors the game writes stay in memory and go into the save file (`WGNV`, the PIC's 256 bytes, then the sectors).
  - the I/O ASIC (midwayic.cpp: locked until 0xe2, the ports, the UART loopback, the sound ports, the PIC2 with game 452,
    MAME's date of the driver - 12/11/1995 - and init_wargods' NVRAM default), 0x9d0000 misc, the palette at 0x9c0000,
    RAM at 0xc00000, the XF1 copy of fast RAM over RAM 0.
  - the sound: `pc/src/audio/dcs2.cpp` (DCS2 with the ADSP-2115, the SDRC, 2 MB DRAM, MAME's HLE transfers, stereo).
  - Against MAME (12 December): the boot ROM's self-tests, the disk check and the attract screens are pixel for pixel
    MAME's; 1788 pictures of 5 1/2 minutes compared, every scene that is the same scene is identical. The sound's
    waveform correlates 0.998 with MAME's recording at the same level. Two differences, both MAME's speedups: MAME's
    sound board eats cycles when it polls (0x3839) and its DRAM self-test takes 3.08 s instead of the 1.05 s every
    instruction takes - everything after the boot is 124 frames later in MAME; and MAME's attract-mode fights then go
    their own way (the game's chance and its disk loads depend on the timing; the main CPU's idle speedup at 0x2f4c
    and the eaten cycles of an empty sound latch are MAME's too). `wargods_mame_speedups` / headless `WGMAME=1` has two
    of them for comparisons (it changes nothing measurable). Interpreter and translator give the same pictures and
    sound (6000 frames with a fight).
  - A game is played headless with `--press coin@2400+6 --press start@2500+6 --press start@2800+6
    --press start@3100+6` (character select, round 1 at about frame 3600).
  - Recompiled module: `wargods` is in `CRUISN_MODULES` (an existing build folder: `cmake -DCRUISN_MODULES=...;wargods`,
    the list is cached). The generator run (recomp_make.cpp, `NOAHEAD=1`) watches the attract mode to frame 20000, then
    plays a fight to 26000. The game loads code from its disk over code and data it had, and its data is full of words
    that read as calls and returns: the code search of the racing games took all 128K words for code (113,000 blocks,
    231 MB). `recomp_memory_only` (tms320c3x.h, set by wargods.cpp) makes it take only what ran, the stretches with a
    return near it, and the blocks made where code was at the time: 55 MB. Not strict: what the module lacks is
    translated. Measured: interpreter, translator and module give the same RAM and sound (5000 frames with a fight,
    identity.sh's case); in a fight 1 block of 79 million entered was translated at run time, in 20000 frames of the
    attract mode 0.03 % of the instructions; the game program's fight run: 0 translated.
  - The game program and the launcher (12 December): `War Gods.exe` (a starter, `--app wargods`), `--play wargods`, Home's
    "Play War Gods" (checks `wargods.zip` and the disk), its own logo, icon and loading picture (the user's pictures, 12 December, `pc/assets/wargods-*`; the launcher background is new too), `[dip] switches_wargods` (resolution, blood, graphics, coinage source and coinage, test
    switch), `bezel_wargods`, `textures/wargods/`, `nvram/wargods.nv` (the machine's WGNV file; not a CMOS: Game settings
    says to use the game's menu). Controls: the group "WarGods" in actions.def (p1_/p2_ up down left right
    button1..6, MAME's keys, named by what they do since 13 December - high / low punch, high / low kick, block, 3D -
    with a second binding each for block and 3D; "Start player 2" is with "Start player 1" under Operator, hidden for
    the racing games. P1's Xbox pad (the user, 13 December): X high punch, A low punch, Y high kick, B low kick, RB and
    RT block, LB and LT 3D, d-pad and left stick move, right stick button the fatality, Home the menu. The triggers can
    be bound as buttons now ("XInput | lt" / "rt", pressed at a third; the capture takes one pulled past half), and the
    Controls page names an Xbox pad's buttons (A, RB, Home ...). An ini saved before keeps its bindings: the button
    "Xbox pad: War Gods defaults" on the Controls page sets War Gods' pad bindings alone. Not tried with a pad in hand
    here: the triggers, the second buttons and the new button; the game program starts and runs with them); the Controls page shows
    either the racing games' bindings or War Gods' (Analog and Force feedback only for the racing games). Sound: stereo
    (`AudioOut::push_stereo`). Off for War Gods: force feedback, steady cadence / native schedule (schedule 0), draw
    distance, HUD placement, depth / car corrections, telemetry, linked play. Without a
    module it runs translated (recomp.log says so). Tested: attract, coin + start by keyboard to a fight, return to attract,
    the save written at the end; the three racing games still race.
  - Fast boot and enhancements (12 December, evening):
    - War Gods draws each picture over two frames, after the vblank: `quads_last_frame` is 1 (the clear) when a frame
      ends. `quads_frame_before` has the whole frame before; the fast boot (main_win.cpp boot_to_attract) ends at the
      attract mode's first picture, frame 1620 of the power-up (self-tests, disk check, the game loaded): 2.8 s. Before,
      it ran its 6000 frames to the end and skipped into the attract mode.
    - War Gods reads its pictures back (the power-up test of the video RAM and the drawing hardware): the polygons are
      drawn into the video RAM also with a graphics card's renderer, and NORASTER does not apply to it. Without that
      a headless test without drawing went another way (title screen instead of the fight), and so did the identity
      case and the module generator's run until then.
    - The polygons' points (quad_points, War Gods branch): x, y and depth, three floats each, in the game's RAM; AR3
      points at the last corner, the others are found near it by their pixel. In a fight 99.99-100 % of the polygons
      (--subpixel-log 1). With them War Gods has the texture's perspective and the exact corners (Modern). The rest of
      Modern that applies: 4x resolution, supersampling, the modern shadow (transparent instead of the dithered mesh),
      display sync.
    - Draw distance, LOD, car and scene depth, HUD placement: racing games only.
  - The wide picture (12 December, night; "Real widescreen", Modern on, Original off; OpenGL and Vulkan): the projection
    (809835, in the CPU's own RAM) already draws everything it projects, centred at x 256. The routine that sorts the
    polygons (8098AD) throws away a polygon beyond the last column (the float at RAM 30CB, 511.0) or left of 0 (the
    sign of its smallest x, `LDF R1,R1` at 8098D8 and 80990C, four and three corners). MidVUnit::wargods_wide
    (wargods.cpp) sets 30CB to 511 + margin and puts `CMPF -2^k,R1` (the next power of two at or above the margin) in
    place of the two `LDF`s, word-checked, every frame (the code is loaded from the disk), through
    tms320c3x_device::poke_code so that the translated blocks are made again; without a margin the game's own words
    stay. The 2D screens stay 4:3 between black margins (no pillarbox needed); the selection screen's tunnel fills
    the width by itself. Pictures: walls, columns and candles in both margins of a fight at 16:9.
    **Objects popping in** (13 December, the user at 21:9: candles, scenery): before its polygons are made, each object's
    bounding sphere (radius +20) is projected by BB10 (from the class handlers BB41, BB75, BBAA, BC01) and the object
    left out when its right edge is left of 0 or its left edge right of the view's last column (view struct at
    ($30C9): +1A 511, +1C centre 256) - the margins got their objects late. The projected radius (BB2B, `MPYF R0,R2`)
    now gets the margin added: `CALL` to three words at CEFF00 (`MPYF R0,R2` / `ADDF margin,R2` / `RETS`, RAM the game
    does not use; a short float, exact up to 255), word-checked every frame, the game's word back without a margin. R2
    is the vertical test's radius too: a few objects more pass at the top and bottom, clipped as drawn. Checked
    (headless, margin 192, one fight): 279 of 1906 pictures have more polygons, up to 41, none fewer; the game program
    at 21:9 starts and fights. Not checked: a picture-exact before/after in the game program (two runs there are not
    frame-identical).
    **Old pictures smeared in the margins** (14 December, the user at 21:9, the reactor arena): the game never clears
    the picture. Each fight picture begins with two flat rectangles (top y 0..150, bottom y 203..399; vertex blocks at
    ($30D4) / ($30D6), right corners written every picture at 0DD0A from the view's +1A) and the arena's panorama strip
    between them (0DD2E, pieces of 256 texels from column 0 to 511; piece count made at the fight's start, 0DCC9). All
    three spanned x 0..511 only, so the margins kept what was drawn before. wargods_wide now, word-checked, the
    game's words back without a margin: 0DD0A `CALL` CEFF40 (the view's last column + margin), the left corners set to
    -margin; 0DD52 `CALL` CEFF30 (the strip starts at -margin, its first texel and texture moved back round the
    cylinder, the end moved out by the margin), 0DD98 BLO -> BLT (the column is below 0 at first); 0DCCA `CALL` CEFF20
    (enough pieces for the wider picture). Logged at 192: strip x -192..703 in four pieces continuing the texture cycle,
    rectangles -192..703. Checked: the game program at 21:9 and 16:9 (reactor and jungle arenas, attract fights), clean
    margins; headless whole tours at margin 0, 128 and 192 (12 fights each, no stop).
    **Candles on the floor gone in the left margin** (14 December, the user: the cathedral's candles): flat pictures that
    face the camera go through a test of their own (RAM code 0BCB3): per polygon its smallest x against ($30CB), already
    moved out, and its largest against 0 (0BD0D `LDF R2,R2` before BLT). wargods_wide puts `CMPF -2^k,R2` there, as at
    8098D8. Logged (Ahau Kin's tour, the cathedral, 700 pictures): candles reached x 700 on the right and stopped at
    -10 on the left before; now 5 to 7 a picture in the left margin, down to -250.
  - Move lists (12 December, night; `[video] move_lists`, Modern on, Original off; the launcher's Video page, OpenGL
    only, drawn with the in-game menu's ImGui layer, GameMenu::move_lists): in a fight a panel at each edge of the
    window: the fighter's portrait and his special moves, the auto combo (B, F, HP; HK for Ahau Kin and CY-5) and
    its finish with them (the name was taken out on the user's word: the game's bar shows it; called "Auto combo" only
    since 14 December, the user: "da ist nichts slow"). Each player's panel only while a person plays
    him: none in the attract mode's fights (14 December, the user: "nur in-game"; there both blocks' +8 are 1). From the game's RAM (MidVUnit::wargods_fighters, measured with
    headless runs of one and two players and each fighter picked): a block of 0x1C words per player at 2AF5 / 2B11,
    +0 a tag 0x10nn, +1 the fighter (0 Warhead, 1 Tak, 2 Voodoo, 3 Pagan, 4 Kabuki Jo, 5 Vallah, 6 Ahau Kin, 7
    Anubis, 8 CY-5, 9 Maximus; the bosses 10, 11 get no panel), +8 1 = the computer; a round is on while RAM 3A04 is 1
    (0 on the title, selection, the picture before a fight, biographies, high scores; the blocks keep their values
    after a fight). The portraits are taken from the selection screen's textures as it draws them (80 x 80 polygons
    at x 136/216/296, y 40/120/200/280; MidVUnit::wargods_note_portrait), not shipped; kept in
    `nvram/wargods-portraits.png` for the next start. The moves, fatalities and combos (13 December, the user's
    pick) are from Patrick McCarron's arcade move list (GameFAQs "War Gods - Move List and Guide" 1.35, for version
    1.0), the names in our words; its fatality keys agree with the game's move tables. A panel taller than the window
    is drawn smaller as a whole (the largest size that fits); Anubis' and Pagan's lists are the longest. Test: `--window-shot <png> --window-shot-at <frames>` reads the window with the panels
    (PrintWindow gives white for OpenGL); the game program's `--press` knows p2up..p2b6, the headless one p1/p2
    up/down/left/right/b1..b6 and start2.
  - One-button fatalities (13 December; `[game] wargods_fatality_button`, Modern on, Original off; Game settings
    page, with the two buttons' bindings there as on the Controls page - any key or controller button; defaults
    "P1 fatality" C / right stick click, "P2 fatality" Y): at "PROVE YOURSELF!" the fighter does his
    fatality from any distance - all ten fighters checked, as player 1 and as player 2 (headless `--press p1fat@F`).
    How (wargods.cpp, measured in the game's code): RAM 3A5B / 3A5C point to the players' input blocks; +49 is the
    fighter's move table (standing / crouching / air lists of key and entry list; key = attack buttons newly pressed:
    1 HP, 2 LP, 8 HK, 10 LK; walker at 9B91), an entry is up to four condition routines and a move. The fatality entry
    begins with 535E (RAM 324B, set during "PROVE YOURSELF!") and does move 101E; its other conditions are the
    distance (RAM 3241 against a range at 5324..532F) and the joystick and button patterns (matcher at 5472 on the
    input ring). The button keeps only the first condition of that entry and presses its key every 8 frames until
    the fighter's move (+41 -> +33 >> 16) is 101E or "PROVE YOURSELF!" ends; then the entry is restored. Other
    findings: P2's health is at its object +68 (4096 full; POKE it to 1 for a quick finish in tests), RAM 2F49 is
    0 while player 1 stands on the left, the buttons are 1 HK, 2 HP, 3 block, 4 LK, 5 LP, 6 3D.
  - **Blood stays on the floor** (13 December, the user; `[game] wargods_blood_stays`, Modern on, Original off; Game
    settings page; headless `WGBLOOD=1`; MidVUnit::wargods_blood): before the program makes its object pool, the pool
    is moved to CF0000 (the game fills C00000..C7FFFF only - checked in fights; the attract mode is not checked) and
    made 496 objects, the most the program's own words can make (64E8 / 64F0 / 64F1 changed; their size and offset
    are 16-bit numbers with a sign; one word more is cleared, a mark that tells the pool was made again - it is for
    every fight, from F1E9, not between the rounds of a fight: measured, the splats lie through all its rounds). Up to
    436 splats are kept (40 until the user's "DEUTLICH mehr", 300 until "noch mehr ... verschwindet zu früh", both
    13 December). A splat - an object whose script is a drop's (three pictures of one image, two of another, the command
    F290), on its last picture - is kept: its picture's time pushed every frame, not counted in 365B, and its polygon
    (23 words in the polygon heap, pointing into itself; the object's +B and +D point into it) copied to CF8000 + 32 x
    its index, the pointers moved, and the heap block freed (its in-use bit ($2FAA) cleared; E9F1 ignores a block
    outside the heap, so the later delete frees nothing). **The game sees a pool of 60**: the free list is cut to
    60 - ($365B) every frame, the rest set aside and given back. Without this the game had more than 60 objects in
    bursts of drops, and 6945 (60 - ($365B), the room left) went below 0: Maximus' fatality columns did not come (the
    user, 13 December; reproduced in their second fight, Voodoo's stage; with the pool moved but 60 objects they came, with
    62 they did not). Before the polygons were moved out the heap held the splats; moved with only +B, the object's +D
    still pointed into the freed block and big wrong triangles were drawn. Checked: 22000 frames, three fights, three
    fatalities with their columns, no wrong triangles; free list = 60 - ($365B) at every dump; the game's clock with 70
    splats kept runs as fast as without (500 against 488 ticks in 500 frames). Not checked: 300 at once (the most seen
    was about 70), the attract mode's use of C80000+. The game's timing changes with it (not an identity case). Takes
    effect from the program's next start.
    **More, and not taken back** (13 December, second round): (1) with its free list empty the game makes room by
    deleting the oldest object of the list at ($364C) with flag 80 (6507 -> 6591) - that was the kept splats, 24 and
    26 at once in a fight. A kept splat loses flag 80, so the game takes its own short-lived objects, as in its pool of
    60. (2) Two more splats around each one the game throws (kWgBloodExtra): the object copied to a set-aside one, moved
    120..300 on the floor (+10 x, +12 z; the splat's object radius +20 is 476) and scaled 70..130 % (+1F, +20), its own
    polygon slot, appended to the two lists every splat is in (measured: its class's list - entry named by +6 in the
    table at ($306E), linked by +0 - and the list at ($364C), linked by +4). Checked: 22000 frames, three fights: kept
    up to 436, none taken back, the game's clock one tick a frame, Maximus' columns there (sheet in the session).
    The splats' places are not checked against the arena's walls (a splat may lie a little outside the floor).
    **OPEN: blood in the air beyond a platform's edge** (14 December, the user: an arena with an abyss around it). Kept
    splats (and the extra ones around them) lie at y 0 wherever a drop landed, also beyond the platform. Not solved yet:
    the platform's outline is not found. Tried: the fighters' objects (block ($3A5B) +41, +10/+12) and the splats do not
    seem to share one frame (fight 2 of Kabuki Jo's tour: fighters x -9640 .. 4000 at z 0, splats x -22495 .. -5409);
    the arena's own geometry is not among the pool's objects.
    **No blood kept in the game program** (14 December, the user: "bleibt schon wieder kein blut liegen"; headless was
    fine): main_win.cpp set wargods_blood_stays / wargods_more_polygon_memory only in its main loop, after the fast boot
    had already made the game's pool of 60 - the hook saw it made and stayed off. Now set before the first frame too.
    Checked in the game program: splats lie through the attract fights in the reactor and jungle arenas.
    Checked after the user's "Objekte fehlen beim Fatality" (13 December): with and without the blood the pictures differ
    only in the splats (pixel difference at frame 8500, Maximus' fatality in the cathedral). The black walls with free
    standing vases and statues in the Egyptian arena (Voodoo) are the original's: MAME with the same inputs shows them
    at the same place (mame.exe, its own cfg / nvram / snap folders in the scratchpad). The object cull's margin
    (WM=255) does not fill them: their cause is elsewhere, not found.
    **Maximus' fatality columns missing in the cathedral** (the user, 13 December, again; fixed: "More polygon memory",
    `[game] wargods_more_polygon_memory`, Modern on, Original off; Game settings page; headless `WGHEAP=1`;
    MidVUnit::wargods_heap): the two columns are one object (class word +8 = xx0000BD; moving its +10 moves both). In the
    cathedral the fatality made all its objects but this one, with the blood off too (the game as the original). Cause:
    an object is copied from its model at 67E4 with a block of the polygon heap for its polygons, and is not made when no
    free block is big enough (6807 / 681E). The heap (descriptor RAM 46; malloc E9B9, free E9F1) is made at E981 from
    what the loader leaves of RAM 0 after a fight's models (2FA5 .. 2FA6 up to 20000): 17150 words in Ahau Kin's
    cathedral, 22300 in Voodoo's arena - the columns did not fit. The setting makes it at CD0000 .. CE0000 (64K words, RAM
    the game does not use: C00000 .. C7FFFF only, in fights and 20000 frames of attract mode): E985 (LDI ($2FA5),R0) a
    CALL to five words at CEFF10 that load both ends, E989 (LDI ($2FA6),R0) LDI R1,R0. Checked: the cathedral's fatality
    with its columns (blood off and on), Voodoo's too, 22000 frames with three fights and the blood, the attract mode with
    the setting picture for picture the same as without (36 pictures). Not checked against MAME: its fight went another
    way. Takes effect when the game makes its heap (each fight).
    **Blood and "More polygon memory" together reset the board between fights** (found 13 December with `WGTOUR`,
    fixed the same day; the user: the two belong together). (1) wargods_blood copied a splat's polygon out of the heap
    only when the heap lay in RAM 0; with the heap at CD0000 the splats kept their heap blocks and the picture fell apart
    (1 x 1 px) at the second fight; it now reads the heap wherever it is. (2) The pool's making (64E2) sets the count
    365B and the list ($364C) to 0 first, then clears the objects and the mark; a frame ended in between, the cleared
    kept splats were counted back one by one (365B = 305), the next fight's loader wrote its code (E776 .. 1FCEF) while
    the scene hook RAM 44A3 = CED6 still ran (CEF1 -> F052, overwritten) and the program left its code at 72. Now
    nothing is done while the list is empty and nothing counted with splats kept, and in the frame the mark is gone only
    the lists are let go. Checked: the run that reset (`WGTOUR=9`, the old energies) goes on to the third fight; whole
    games with both on for fighters 9 (Maximus), 3 and 6, and with the blood alone for 0 (Warhead), no reset; the
    fatalities with the blood come (pictures; the `WGTOUR` log line "fatality by" does not see them with the blood).
    **Texture export of the whole game** (13 December, the user's request): headless `WGTOUR=<fighters>` plays War Gods
    through (main_headless.cpp; player 1's energy +68 of the block at RAM ($3A5B) kept at 7 x 4096, the opponent's at 1; the cursor RAM 2A2A / 2A2C; the one-button fatality at "PROVE YOURSELF!").
    One process per fighter (a new game after an ending picked the wrong one): 0..9 with `WGHEAP=1 WGBLOOD=0 WM=256
    WMPAGE=1 EXPORT=RELEASE/textures/wargods/dump EXPORTVAR=1`, the user's 458 pictures copied in first. All ten
    fighters did their fatality (6 to 19 times), all twelve opponents were fought (Exor 10 times). Vallah loses to
    Grox with 16 x and with 7 x the same way (her hits do not take his last point; why she loses is not found); the
    run goes on with Warhead after the continue. 3791 pictures, 34 MB. Fights won on time have no "PROVE YOURSELF!": a few
    fatalities did not come where the opponent fell away (CY-5, the bosses).
    Measured before (the mechanism): a hit throws drops,
    each one an object of the game's pool (60 objects of 0x42 words at RAM ($365C) = 16EB, in use counted at 365B -
    40 to 50 in a fight; made at 64F9, deleted by the animator) with a polygon block in the polygon heap (descriptor
    RAM 46..49; heap blocks linked, bit 24 = in use; malloc E9B9, free E9F1). Its animation script (RAM C7A356 in the
    disk-loaded RAM at C00000: frame entries of image + duration << 24 + flags) shows the drop (texture 3786, palette
    3000) three times, then the splat (37AB) twice; the last entry has the command F290, which sets the object's flag
    800 (RAM 3645), and the animator (6C05) deletes the object when that frame's time is up - a splat lies for about
    four game ticks. Keeping splats needs objects: the pool is too small to keep them as they are (the game's own
    limits at 64E8 size F78 / RC 3B, 6945 3C, 67ED 3D). Headless `HIRAMDUMP=<file>` writes the RAM at C00000.
  - Open: the move lists with Vulkan and the CPU renderer (they have no ImGui layer over the game); the moves not
    checked on the cabinet's program one by one; the sound CPU is translated, not recompiled (Dcs2 has no module); the other two
    disks only loaded, not compared with MAME;
    the launcher's Home page and pad input not looked at by eye; the fatality bindings on the Game settings page not
    looked at by eye (PrintWindow gives the launcher white) and the fatality button not pressed in the game program.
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
  - Merged with War Gods (14 Dec, the user's request): branch `claude/cruisn-exotica-recompile-d4159a` holds the Exotica
    commit, a commit of the War Gods worktree's state (`disable-60hz-issues-f3f288`, made without touching that worktree)
    and the merge. Game numbers now: `kGameWarGods = 3`, `kGameExotica = 4`; starters `g_app_kind` 4 War Gods, 5 Exotica
    (icons 5 / 6). `src/audio/dcs2.*` is Exotica's version (War Gods' 2115 path kept, `Dcs2(rom, words)`); DCS2 and
    `emu/mame_sched.cpp` live in the `machine` library, `machine_zeus2` links it. The package goes to RELEASE again.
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
  - Transparent texture edges (14 Dec): MAME drops a pixel when any of the four filtered texels is the transparent
    colour, which cuts one texel off every transparent edge (on the right and bottom, several pixels where magnified) and
    left the car select's data (a 2-texel-stroke font, 7-row glyphs drawn 6 pixels high) unreadable, in MAME as here.
    Now (zeus2.cpp render_poly_8bit, kZeusFrag alike) such a pixel is drawn when the texel under the sample is opaque or
    the opaque texels' filter weights reach 0.4, in their colour; of the variants tried (half, a quarter, any, texel
    under the sample alone, rounded) only this reads every character right. MAME comparison of the attract run since:
    frames up to 1200 still 100 %, later ones 95-99 %, the differences only at transparent edges. The dark purple boxes
    around the logos and lamp glows are the game's own colour (palette entry 1 = RGB555 0x0401, (8,0,8), index 0 being
    the transparent one), drawn the same in MAME - not a missing transparency.
  - Near-black boxes (14 Dec): the Exotica logo palette has no true black at all - its darkest entries are (8,0,8),
    (8,0,16), (8,8,8), (16,0,8): the art converter keeps every opaque colour off 0x0000, the transparent value - so the
    boxes around logos and the ground of additive lamp glows come out as a 3 % purple, invisible on the cabinet's tube.
    A global "true black" (every channel <= 12 shown as black) was tried and taken out the same day: near-black is
    real dark detail elsewhere - Exotica's night road (41 % of a race picture), War Gods' star field and stone, Off
    Road's garage; USA and World pictures had none. Open: a targeted version (Exotica's 2D overlays and additive
    blends only), if the user wants it.
  - Draw distance, what is known (14 Dec): the object loop at 6860 (2.4) tests depth + radius against the word at 67DA
    (204,800; copies at 18D1, 14132, 14552) and then a 5000-entry 1/z table (index z >> 4, clamped) for the screen test.
    Raising 67DA (and all copies) to 300-400 % changes nothing: no object in the list lies beyond about 206,000, so an
    earlier stage chooses what is in the list - most likely by track sections, as the V-Unit games do. That stage is
    still to be found; the far limit at 67DA and the 1/z table will have to move with it.
  - Shifter, DIP switches, Game settings (14 Dec, the user: "man muss einen Dip-Switch umschalten, damit man den
    Schalthebel bekommt"). The board reported the H shifter's four switches active low (an older MAME). With the
    polarity DIP switch off the game then sees all four gears at once, takes the shifter for wrongly wired and offers
    only AUTO on its TRANS SELECT screen. Now active high, as MAME's crusnexo (hshift_helper) and the cabinet: the game
    offers MANUAL (and preselects it), gears 1-4 work. Steering on that screen picks A or M. The attract run is still
    28 of 28 MAME-identical. The race script `drive1` now starts in MANUAL and stays in neutral; the old race comparison
    against `mamenewtest.exe` (built from a source that still had them active low) no longer applies to the race.
    The DIP switches are `[dip] switches_exotica`, default 0xFBFF: dedicated and sit down (the user: the force feedback
    needs both; MAME's default 0xFFFF is stand up, the headless tool keeps it) (MAME's DS1 list on the launcher's DIP page, given to the board at
    start; headless `--dips <hex>`). The operator adjustments are `[adjustments_exotica] adj_<n>`: the game's own
    numbers (each ADJUSTMENTS MENU entry loads its number before the routines D909 / D92A). They live in the
    timekeeper's RAM at 4n, four bytes with the highest first (`MidZeus2::adjustment` / `set_adjustment`), and the game
    program writes them before each start. Ranges and factory values come from the table at A106F1; the game puts a
    value out of range back at its start. Numbers: 1C free play, 1D first place free race, 1E difficulty, 1F initial
    time, 20 checkpoint bonus, 21 attract sounds, 22 initial entry, 23 minimum volume, 25 keypad, 26 manual trans
    disable, 27 KMH, 28 roadkill, 29 ending, 2A girls, 2B high score reset, 2F max credits, 30 multiplayer free race,
    31 wheel power. Pricing and calibration stay in the game's own menu. Not checked by clicking: the launcher pages
    themselves; checked headless: the gears and the transmission screen.
  - Headless test scripts: the masks of `--inputs` are hex (`SYSTEM 10` is the test switch, `IN1 100` gear 1).
  - Bezel (14 Dec, after the merge): `[video] bezel_exotica`, a fifth row on the launcher's bezel list; drawn by the
    OpenGL / Vulkan backend as for the other games (the software picture of Exotica has none).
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

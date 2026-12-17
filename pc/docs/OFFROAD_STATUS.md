# Off Road Challenge: status and how to continue

State of 26 November 2026. Off Road Challenge (Midway, 1997; MAME set `offroadc`) is the third game of the programs:
`Off Road Challenge.exe`, "Play Off Road" in the launcher, a recompiled module of its own. Offered: revision 1.63
(`offroad-1.63`); the machine and the test tool also load 1.5, 1.4, 1.3, 1.1 and 1.0 (`offroad-1.5` ...), with nothing
of what is listed under "found in 1.63" below.

## The board (from MAME's driver, `src/mame/midway/midvunit.cpp`, read at tag mame0260)

The V-Unit board of Cruis'n World, with one difference. All of it is in `MidVUnit` under `m_offroad`:

| | Off Road Challenge | Cruis'n World | Cruis'n USA |
| --- | --- | --- | --- |
| program ROMs u10-u13 | 4 x 1 MB | 4 x 1 MB | 4 x 512 KB |
| image ROMs u14-u25 | 3 banks of 4 MB from 0x400000 | the same | 4 banks of 2 MB from 0x200000 |
| A-D converter data | bits 16-23 (`m_adc_shift` 16) | the same | bits 24-31 |
| control register 0x994000 | bit 11 sound reset, bit 9 watchdog | the same | bits 1 and 3 |
| security PIC (0x991030 bit 15, 0x996000) | yes, game number 230 | yes, 450 | none |
| protection device 0x9d0000 | **none** | yes | none |
| DIP switches 0x992000 | read from the upper half of the word | lower half | lower half |

The serial number is 230123456 (MAME: "valid values are 230 or 234"); the service menu shows ID 230. MAME's defaults for
the DIP switches are 0xFFFD (link off, girls and road kill present, USA coinage). With the link switched on the game
waits for the other cabinets at its start; link play is not implemented.

ROM names and CRCs of all six revisions: `rom_crcs.h` (taken from the set itself).

## The program

Another program than the two Cruis'n games: none of the instruction patterns that find their routines matches. Its
variables are addressed with DP = 1 (`($C0DC)` in the disassembly is RAM word 0x1C0DC), its I/O through DP = 0x98 / 0x99.
It is half as large again as Cruis'n World's (code up to about 0xF400), which showed a bug of the translator that the
other games never reached: when the code buffer is full the cache is emptied, and the run loop went on writing
through a pointer into the emptied table (`tms320c3x.cpp`, fixed: the slot is looked up again after every compile).

### Found in 1.63

| | where | how it was found |
| --- | --- | --- |
| mode word | RAM 0x1C0DC: 6 start-up, 0 logos and title, 1 demo race, 7 high scores, 2 selection screens and continue, 3 race, 4 end of race | RAM dumps of fourteen moments compared (`MidVUnit::offroad_mode`) |
| 2D routine (HUD, texts, sky) | F280-F29B: copies 16 prepared words to the drawing hardware | the code address of every polygon of a picture (`RECTLOG`, `RECTALL`) |
| sky | 256 px squares from the 2D routine, four columns of two, a panorama that repeats | the same |
| object test against the picture's edges | 1C48 and 2582 (sphere, projected) | disassembly from the polygon routines back |
| corner flags | 1ED7 and 1F17: -16 .. 528 | the same |
| polygon tests | nine routines: all corners left of 0 (signs), right of RAM 0x11235 (= 511) | the same |
| CMOS | cells of four words as in Cruis'n World, checksum in cell 53 over cells 0-46 | the routines at ED3D-EDA8, and the service menu |
| adjustments | cells 28-41 and 45 (table in `launcher.cpp`, `offroad_adjustments`) | each entry of the ADJUSTMENT MENU changed once by scripted inputs, the saved CMOS compared |
| calibration | cells 1-7 (`default_offroad_nvram.h`) | the game's own CALIBRATE CONTROLS run with scripted inputs |
| the truck | from 0x1C0FD: position (3 words), 1C102 speed (152 at full speed in fourth gear), 1C121 grip (1 .. 0.4 sliding) | the variables logged over a drive (`PEEKLOG`) |
| the wheels | 0x1C128 + 26 * wheel: +1 suspension travel (-12 at rest, -32 pressed in, +10 hanging out), +6..8 position, +17 ground (0 asphalt, 3 track, 6 beside it, 8 grass, 7 / 10 / 11: see Force feedback) | the same |
| far limits | 0x11221 = 47296 (objects), 0x11223 = 63680 (corners), copied to 1B724 / 1B725 at 1820; the 1/z table (504 / z) is in ROM at 0xCB0FC8, 63680 entries | disassembly |

## What is done

- **Runs**: boot, attract mode, truck / transmission / track selection, race, continue screen; sound; the service
  menu (test button). Checked in the test tool (pictures) and in the game program.
- **Starts ready to play**: `default_offroad_nvram.h` is the CMOS the game sets up itself, with the controls calibrated
  to what the input layer delivers (the factory values expect pedals of 0x60..0xAF: the first third of the travel did
  nothing) and free play on. `prepare_version_nvram` keeps the calibration fixed and applies the launcher's settings.
- **Launcher**: ROM zip on the Home page, "Play Off Road", the Game page with thirteen operator adjustments, the DIP
  page with the game's own switches. `cruisn.ini`: `rom_offroad`, `[dip] switches_offroad`, `[adjustments_offroad]`.
- **Widescreen (16:9, 21:9)**: the 3D world fills the picture in the demo race, the race and its end; everything else
  is the 4:3 picture between bars (`offroad_shown`). Game side: `apply_offroad_rom_patches` and the hooks of
  `setup_offroad_hooks`; the sky is repeated into the margins (`offroad_sky`). Checked at 21:9 at the start line of El
  Paso: ground, banners and trucks reach the picture's edges.
- **HUD placement**: rank, race time and course map go to the left edge, clock, nitro bottles and rev counter to the
  right, the speed stays in the middle (`gpu_add_quad`, the launcher's HUD setting).
- **Draw distance** (the video setting, 25 to 400 %): found the way Cruis'n World's was - not the far limit, but what
  switches the objects on. The track's pieces and the scenery are switched on and off by their depth in front of the
  camera (19FD / 19E0, limits 2,377,764 and 2,579,236 at 0x11209 / 0x11207); raising the far limit alone changes almost
  nothing, because what lies beyond is not on the draw list at all. `apply_offroad_rom_patches` scales those two, the
  far limits (0x11221, 0x11223) and gives the projection a longer 1/z table: the original (63,680 entries, 504 / (z + 1))
  is in ROM with no room behind it, so the machine maps a longer one on a page of its own at 0x500000
  (`offroad_z_table`). The CPU gets the same headroom as in the other games while a scene is drawn. Checked: one
  moment of El Paso at 100 / 200 / 400 %: 661 / 757 / 776 polygons, a mountain at the horizon that the original leaves
  out, in the right proportions; the truck is at the same place after 3400 frames (the game's speed is unchanged).
- **Recompiled module**: `modules\offroad-1.63.dll`, made by the build like the others (`CRUISN_MODULES`).
- **Texture packs**: `textures/offroad/` (dump and replace), as for the other games. No pack exists.
- **Force feedback**: the modern effects, from the truck's own data (`offroad_telemetry`, and the Off Road part of
  `FfbModern::frame`). The steering force itself is the game's own wheel motor signal, with the effects on top
  (`Telemetry::game_force`); silent in the attract mode. Since 27 November 2026 that signal's strength is the
  "Self-aligning torque" setting (it had none: with that and "Self-centring" at 0 the wheel still centred at the
  game's full force - a tester with a direct-drive wheel), and above 60 % of the wheel's force it is pressed together
  to end at 80 %, so that a hit on top of it is not cut off at the limit (the same tester: collisions missing most of
  the time). Built, not felt on a wheel; which game the tester played was not said. State of 27 November 2026, after the user's report that hits
  did not tear the wheel to their side and that the rumble was the same on every ground:
  - **The truck's values** (record at 1C0E1, see the table above): +22 the acceleration sideways, positive to the
    right - below 1 in a drive, also with the wheel turned, 15 to 35 when a wall or a truck meets it; +38 along its
    length (-4 to -9 in a hit from the front); +3A / +3B the speed forwards and sideways, +3C the speed; flags
    0x40000 against a wall or a truck, 0x10000 run into something. The earlier version took +21 for the speed (it is
    the speed along the world's z axis) and the *change* of +22 as the push, with the sign the wrong way round.
  - **Hits**: when the sideways acceleration jumps above 5 (or the truck is stopped from the front), a knock, and the
    wheel is torn towards what was hit: pushed to the right means the wall or the truck is on the left. While the
    truck grinds along it (flag 0x40000) the wheel stays held that way and shakes.
  - **The ground**: the wheel record's +17 is the kind of the polygon under the wheel (written at 2BFD). Seven kinds on
    the six tracks, each with its own strength, pitch, hardness and weight (`offroad_ground`, telemetry.cpp): 0 asphalt
    (almost nothing), 3 the track's dirt, 6 the loose ground beside it (coarse, heavy), 8 grass (soft), 7 water (a slow
    swell, heavy), 10 planks (a hard even clatter), 11 gravel (a sharp rattle). 0, 3, 6 and 8 were seen in pictures;
    7, 10 and 11 are read from the game's own tables for the dust and the sound of each kind and not seen. With one
    front wheel on heavier ground the wheel is drawn to that side.
  - **The ground moves the wheel** (the user: no power steering in the dirt - bumps and waves must take the wheel
    along, not only shake it): a force that follows the two front wheels' suspension from picture to picture - to
    the side of the wheel that is pressed in faster, a little to the side of the one that stands deeper - smoothed
    over 35 ms, up to 0.85 of the full force (`m_terrain`). The setting "Bumps" scales it, two and a half times as
    strongly as in the Cruis'n games (its default is 30 %); the knocks at ruts are twice as strong as before.
  - **Hits stand out** (the user: they were lost under the ground's effects): 1.6 times what the setting "Collisions"
    gives the Cruis'n games, a longer pull to the side hit, and for a third of a second the
    ground's vibration and the terrain force are held down to 20 %. A hit counts from a sideways acceleration of 3.5.
  - **Turning in the air**: the truck's angles are +25 nod, +26 turn, +27 roll (2^32 to a full turn; the turn falls
    to the left). With all four wheels hanging, a turn of more than 0.03 rad a picture is given as a spin (the wheel is
    thrown against it and held, as in the Cruis'n games), a roll or nod of more than 0.06 as the somersault (the wheel
    torn from side to side). The limits are set by reckoning: no roll in the air was produced in the test tool.
  - The same terrain force is in Cruis'n USA and Cruis'n World now, from the two front points' height above the road,
    milder (at most half the force). In a drive of Cruis'n USA it moved the wheel in 151 of 2900 pictures (up to
    0.43); in Cruis'n World the game's own suspension values do not move on its roads, so there is nothing to feel.
  - Kept: the wheel torn by ruts, bumps and landings (the suspension's travel), the slide rumble from the grip.
  - By speed (all three games, `sv` in `FfbModern`): the ground, ruts, bumps, kerbs, roadside objects and walls are
    15 % of their strength at walking pace and all of it at full speed, and a knock is duller when slow (its pitch
    55 to 100 %). Hits go by the truck's acceleration, landings by the fall. In the Cruis'n games the ground beside
    the road was 9 to 35 Hz with a second, higher tone: now 5 to 17 Hz and one tone with a slow unevenness (the
    user found it too quick and too sharp for grass).
  - Measured in the test tool (`TLOG`: line `TO`, the effects alone without the game's force): the truck steered into
    the wall on the left of track 0 - sideways acceleration +26, the force on the wheel -0.48 to -0.86 (to the left)
    for the first five pictures, then -0.3 to -0.6 while it grinds along; steered to the right, the signs the other
    way round. The ground on the way there: 0.13 on the track, 0.20 with one wheel beside it (and a pull of 0.45 to
    that side), 0.27 beside it. A hit by another truck was not produced in the tool. Not felt on a wheel by me.
  The strength can be set for each game (`[ffb] strength_usa / strength_world / strength_offroad`, the launcher's FFB page).
  14 December 2026 (the user: the wheel sometimes pulls hard and long to one side, "als wäre die Mitte nicht richtig"):
  the ground force's lean part (left against right front suspension, a slope across the track) was held for as long as
  the slope lasted - on the six tracks with the autopilot its mean was up to 0.07 to one side and it held 0.3 to 0.44 for
  seconds. `FfbModern` now takes the lean only as it changes (`m_lean_ref` follows it in about 0.9 s): the means are
  0.00 to 0.02, the ground's knocks and waves (the push part) are as lively as before (standard deviation of the change
  per sample unchanged within 3 %). Headless `TLOG` prints `terr=` (that part) and `dyl=` (left front suspension).
- **Screens**: the entry of the initials and "game over" are mode 4 like the end of a race; a race scene is on only
  while the second state word (0x1BE1C) is 0x10 (`offroad_race_scene`). Before that fix they were shown wide with the
  HUD placement applied (the user's screenshot of the name entry). Checked for "game over"; the name entry itself was
  not reached in a test.
- **The depth of the polygons, perspective-correct textures** (27 November 2026): the projected points are x, y and
  a third word in the CPU's RAM, written by one of seven loops (1DA0 .. 1F00). All of them work out a point's depth,
  but the three for an object wholly in view (1E20, 1E40, 1E80) did not store it: the word kept what an earlier object
  had put there, and a sixth of the polygons came with corners whose depths did not belong together.
  `offroad_depth_points` (rom_patches.cpp, `RomPatchOptions::depth_points`) makes those loops store it too - one
  instruction more per point, in the padding before each loop; the loop for small far objects (1DE0) stores it as a
  float, which `MidVUnit::quad_z` reads as well. 87.5 % of the polygons of the 3D world have a depth now, 0.3 % with
  corners more than 3 times apart (large ground polygons). The textures follow it as in the Cruis'n games: banners
  and the grandstand at El Paso's start line are right.
  28 November 2026: the depth near the camera is 504 / the game's factor, not the index itself (`offroad_depth`; the
  table at CB0FC7 is 504 / z only from z = 504 on). 29 November 2026: the ground right at the camera (polygons sent
  from 29A2, halved on the screen, no depth) gets its depth back from the object's projected points
  (`MidVUnit::pieces_flush`; docs/GRAPHICS.md, "The ground and the walls right at the camera").
- **Exact polygon corners** (29 November 2026, `offroad_points`, docs/GRAPHICS.md): the projection loops' floats are
  computed again by hooks at the fourteen loops that project points (the game overwrites them with whole pixels),
  for both of its lists of points; 99.7 to 100 % of the corners of the 3D world's polygons are at their exact place.
- **Fade at the draw distance**: by the object (its depth less its radius, RAM 0x1120C -> word 0xB and 0x1B70C), not
  by the polygon: what stands at this game's limit is large (the mountains), and faded polygon by polygon half a
  mountain was gone. The fade costs no distance (docs/GRAPHICS.md).
- **Draw distance, corrected** (28 November 2026, evening; the user: scenery "shoots in", and it belongs to the
  600 %). Three things, all in the program (`apply_offroad_rom_patches`, `setup_offroad_hooks`, `offroad_window`):
  - *The switching distances are squares.* The word an object's distance is kept in (0xA, written at E036) is the
    square of the distance in units of 32, with the sign of the depth; the limits at 0x11209 / 0x11207 are 1542 and
    1606 squared - on at 49,344 units, off at 51,392, just beyond the far limit of 47,296. They had been multiplied
    by the setting, not by its square: at 600 % objects came on at 2.45 times the original distance. Now by the
    square, and at least as far as the far limit is at the picture's corner (the game switches on by distance and
    leaves out by depth; in the margins of a 21:9 picture the two differ by a quarter).
  - *The scenery's window.* A track is a row of pieces (table at (B4B4), four words each; El Paso has 59, each
    17,000 to 20,000 units long, 30 to 120 objects). The scenery of a piece is made when the piece comes into a
    window around the player's piece and dropped when it leaves (9B63 / 9B82 ahead, 9BA4 / 9BC2 behind), and the
    window is a number each piece has for itself: two ahead in most of El Paso. Nothing outside it exists, whatever
    the distances are - that is why 400 % showed hardly more than 200 % (776 against 757 polygons, above). Hooks at
    the four places make the window as long as the pieces whose border lies within the switching distance (and 15 %
    more for what stands beside the track), ahead and behind alike: the game keeps one piece on the side the player
    is not driving to, and a truck that had spun round and faced forwards again got the scenery of twenty pieces at
    once.
  - *The pool.* The objects' records come from one list of 1,200, and the allocator does not look whether one is
    left. 1,200 are seven to ten pieces of El Paso. As for the Cruis'n games' object lists, 5,957 more are linked
    behind them when a scene is set up (the upper half of the second RAM bank, which no game uses). A piece is only
    taken while 350 stay free.
  The fade by time that was laid over the pop-in on the same morning (`offroad_fade_in`) is withdrawn.
  - *What lies behind the camera* is switched off 4,096 units behind it (the limits beside the two distances: the
    square of the distance less the radius, which a mountain's radius of 20,000 does not fit): 50,000 and 60,000
    units now, with a wide picture or a longer draw distance. A mountain in the left margin was gone from one
    picture to the next.
    This broke the drawing order of the trucks until 29 November 2026 (the user: a truck seen through a hill, and
    the original does not do that). What stands on the ground is painted after an anchor among the pieces of ground:
    a truck's is chosen in every picture (E734..E75E: of the pieces of its stretch whose sphere it stands in, the
    one with the smallest distance word - negative behind the camera), a thing that stands still keeps the two it
    was given and takes the one with the smaller word (1B13, 1B53). The game relies on what is behind the camera
    being switched off; left on, a large piece of terrain 20,000 units behind became the anchor of the trucks ahead
    and they were painted after all the ground in front. Hooks at the three places (`setup_offroad_hooks`): an
    object the game itself would have switched off (word plus radius at or below -16,384) is no anchor. Test:
    `--interp-order 1` (docs/GRAPHICS.md); El Paso 27 pictures / 90 % of a truck before, 10 / 33 % after, the
    original's settings 7 / 33 %.
  Measured (the user's settings: 21:9, 600 %, a race driven by the test's autopilot; `--interp-new 1`):
  El Paso, the pieces of track ahead that have their scenery: 2 before, 28 to 29 now; polygons a picture about 600
  before, 4,000 to 7,400 now; the farthest polygon at 90,000 units before, at 308,000 now (the far limit). Pictures
  in which 12 or more objects of the scenery appeared inside the picture at once: three in 2,000 before (68, 123 and
  65 objects, at 60,000 to 90,000 units), none now; what is new in a picture now is at the far limit and fades in
  (85 to 100 % of it), at the picture's side, or a piece of ground that comes over a crest. All six tracks, 3,600
  frames each, and El Paso at 200 % and 100 % and a track in 4:3: no stop, no block missing in the module. The
  bursts that remain in the count are the camera's swing round the truck at the start of a race and turns.
  The game's speed is not touched: 27 seconds of El Paso and of Mojave at 8x with supersampling, a new frame at
  every display refresh, no frame late. Not played by hand; no display looked at.
- **Pictures in between** (docs/GRAPHICS.md): this game begins its next picture before the finished one goes on
  display, and a wheel is an object of its own whose polygons go round - both were wrong in the first version (the
  opponents' wheels torn and off the trucks in Mojave) and are handled now.
- **Level of detail** (the launcher's "full models" and the draw distance): objects with flag 0x20 are drawn from a
  cruder model far ahead along the track, at two thresholds per kind of object (six words at 0x1122A: 7168 / 9216,
  11264 / 13312, 4096 / 9216; the object loop at 1C61). "Full models" puts them out of reach, a longer draw distance
  moves them out with it. Measured over 6000 frames of a drive: 1.02 million polygons as it is, 2.11 million with full
  models, 1.49 million at 400 %.
  Checked again 16 December 2026 (`NOLOD=1`, Mojave with the autopilot): the log names the patch, the pictures are the
  same until the race and then differ only in the far band (rows 166 to 200). The launcher's help names Off Road now.
- **Native schedule**: the game programs' default (see below).
- **Hand-written routines**: three of the game's process system (`c3x_native.ipp`: a new process, and the two that put
  the running process to sleep), found by hash, every call checked against the program's code in `coverage.sh`. The
  game has no matrix routines like the Cruis'n games' (much of it is compiled C).
- **Tracks and trucks for tests**: the chosen track is RAM 0x1BECF (0 to 5: Mojave, El Paso, Vegas, Pikes Peak,
  Ol' South, Baja - the names the game shows in "Prepare to race"), the transmission 0x1BED0 (2: automatic), the truck
  0x1BED2..4 (0 to 7; 7 is a "Midway" monster truck). The game program: `--track n`, and `--autopilot` chooses the
  automatic transmission and steers; the headless tool: `TRACK=n AUTOPILOT=1` (`AP_LOG=n` a line every n frames).
  `coverage.sh` drives all six tracks and three trucks; `identity.sh` has a drive on track 2.
- **The autopilot** (12 December 2026, `machine/offroad_pilot.h`): the telemetry has no line to follow, so the way is
  taken from the opponents, whom the game drives along the track. The trucks' records (0xBC words from 1C0E1, the
  player first, count at 1C881) hold the position at +1C (x) and +1E (z) and the heading at +26 (2^32 a turn; the
  direction of travel is (sin, cos) of it). A truck that passes the end of the trail lengthens it; the player's truck
  is steered at a point of the trail 1,500 units plus 25 frames of its speed ahead, and lifts off where the trail ends
  sooner. A truck that stands for two seconds backs up for one. It drives every track to the finish (below).
- **Widescreen on every track**: 21:9 at 400 % draw distance, one picture of each of the six tracks ten seconds into
  a drive (sky, ground and HUD reach the edges; the truck leaves the track in them, as nobody steers).
- **Icon and loading picture**: the user's pictures (27 November 2026): `assets/offroad-splash.png` as it came,
  `assets/offroad-icon-source.png` (with transparency) made into `offroad.ico` by `tools/make_offroad_art.py`. The same
  script makes the launcher's logo from the user's `assets/vunit-logo.png` ("V-Unit Recompiler"), on white.
- **Rubber band** (27 November 2026): found and adjustable, `rubberband_offroad` in `cruisn.ini`, "Rubber banding" on
  the launcher's Game page (None, 25, 50, 100, 150 %), as in the Cruis'n games.
  - The trucks are records of 0xBC words from RAM 1C0E1, the player first (8 in a race, count at 1C881): +0 flags,
    +9 the drive value (throttle, 0 to 1), +15h the position along the track, +21h the speed, +3Ah the speed the
    throttle routine compares, +12h a word whose bits 16 to 23 are an opponent's throttle step (0 to 255), +19h its
    place in the order of the trucks (table at the pointer in 1D0E1).
  - An opponent's throttle (B58C..B632): the step goes up by 8 or by 1 or down by 1 a frame, by its speed against the
    truck's ahead of it in that order (below 98 %, above 102 %) and against a limit (136.9); the drive value is
    step / 255 * a factor that all opponents share (RAM 1D0B0) * a term for the steering, at most 1.
  - **The rubber band is that factor** (B742, called every frame from B785): in a race
    `factor = (factor + low + span * t) / 2` with `t = (player - last - 3200) / (first - last + 6400)`, the positions
    of the player, the first and the last truck - 0 with the player at the back of the field, 1 at its front, and below
    0 without a bound when the player falls behind the field. `low = 0.75 + 0.2 d^2`, `span = 0.27 - 0.17 d^2` (B3BB),
    d the difficulty (RAM 1C0B8, 0.4 in a first race: 0.782 and 0.243). Outside a race the factor is 1.
  - The setting (`offroad_rubberband`, rom_patches.cpp) scales span and keeps the factor of a player in the middle of
    the field (t = 0.5): four instructions of B3BB get the numbers as immediates. 100 % leaves the program as it is.
  - Measured in a race in which the player's truck stops moving 55 seconds in (nobody steers), the factor and the
    leader's lead 50 seconds later: 150 % 0.29 and 159,000; 100 % 0.36 and 199,000; 50 % 0.69 and 318,000; 0 % 0.903
    all race long and 468,000. Not measured with the player in the lead (the test drive never is), and not played.
  - What it does not touch: the opponents' steering, the regulation against the truck ahead, the difficulty d itself
    (the game changes it at 64BD..65C6; not looked into), and whatever the player's truck gets (its power factor is
    39.11 instead of 27.38 with flag 0x01000000 set; not looked into).

- **The speed and gear displays** (27 November 2026): their dark background is a checkerboard in the picture itself
  (every other texel see-through), not a dithered box like the course map's. With modern shadows the renderer draws
  such a part of a 2D picture as an even darkening (`kQuadFrag`, bit 16 of the texture base; all three games). Seen in
  a picture at 8x: even, with one dotted line left at the board's rim.
  **Redone on 29 November 2026** (the user: "bei den Tachoanzeigen sind die Schatten immer noch nicht sauber, zumindest
  nicht mit den weichen Schatten"; their own screenshots showed it: a fine raster in both panels and a row of bright
  dots along their rim). The first version drew the dark colour in every other *rendered* pixel and relied on the
  picture being scaled down to the window by exactly two - at any other ratio the pattern stays - and it left every
  texel beside the frame as it was. Now:
  - the machine looks at the picture once (`MidVUnit::board_picture`: solid texels with see-through neighbours and
    their like across a corner, 24 or more of one colour at one kind of place) and tells the renderer in the texture
    base: bit 16 the picture has a board, bit 17 where its solid texels lie ((column + row) & 1), bits 18 to 25 their
    texel;
  - the shader decides texel by texel what is board (`board`, `board_solid`, `board_gap` in `kQuadFrag`): solid texels
    at such a place with three see-through neighbours (the frame may touch one side; the artwork's three stray
    texels of another colour too), the see-through ones between them (two solid sides, one of them the board's), and
    a see-through texel at a solid place that is enclosed by those (the artwork leaves one out in the speed
    display's top left corner);
  - a texel of the board is the board's colour at half strength, **blended** over what is behind - the pattern's
    average at any size, nothing of the pattern left. A run of such pictures is drawn with blending in both renderers
    (`draw()` in `gl_backend.cpp`, `quad_pass` and `m_pipe_quad_blend` in `vk_backend.cpp`); everything else is drawn
    as before. With the texture filter the outline goes by the weights, like every keyed picture's.
  Checked: Off Road Challenge El Paso at 4x unfiltered and at the user's settings (6x, supersampling 2, texture
  filter), enlarged - no raster, no dots at the rim; OpenGL and Vulkan the same in all 12.9 million pixels. Only two
  pictures are marked in a run through attract mode, the menus and a race (the two displays); none in Cruis'n USA and
  Cruis'n World, whose speed and rev displays have no darkened panel (their dithered boxes - elapsed time, course map -
  go through the shadow pass as before). `shadows = original` is untouched: nothing is marked.
  Not looked at: a texture pack's replacement of these two pictures (the board is then taken from the original's
  texels, the rest from the pack; no pack was at hand that replaces them).
- **The sky between its whole pixels** (29 November 2026, part of "Exact polygon corners"): the sky's routine
  (1.63: E228..) makes the heading and the pitch whole numbers before it places the tiles; hooks at E234, E24D and
  E27C keep what is cut off, `offroad_sky_shift` moves the tiles' corners by it (the copies in a wide picture's
  margins too). Measured in GRAPHICS.md. Hook slots 21 to 23; the waits therefore end at slot 20 (1.63 has ten).
  Not in 1.0 (the routine is another there). The camera's roll never occurred in the test races: that part of
  the sum is not seen working.
- **Linked play**: docs/NETWORK.md.

## Not done, plainly

1. **Rubber band**: done, see above. Open there: played by nobody; the game's own change of the difficulty.
2. **Force feedback, what is still missing**: a slip force of our own (the speed sideways is known now, +3B, and
   not used for one), which of wall, truck and object a hit was, gear and engine speed; the ground kinds 7, 10 and 11
   are named from the game's tables, not seen. Not felt on a wheel by me.
3. **Not played by hand**: nothing of this page. Whole races to the finish, the results, the entry of initials and the
   speed shop were seen with the autopilot (12 December 2026, below), at 4:3 and the original's settings. The widescreen
   was not looked at in tunnels and water, at the end-of-race screens or at 32:9; the selection rooms stay 4:3.
4. **Draw distance**: up to 600 % (650 % with the fade). All six tracks were driven for 14,000 frames at 650 %
   without a reset or a crash; the farthest polygon reaches 77,000 to 193,000 by track. On track 1 a pale blue flat
   surface ends in a straight edge in the left part of the picture ten seconds into the drive (seen at 21:9 with 400 %
   and with 600 %): not looked into - water, or a polygon that is cut.
5. **The polygons without a depth** (12 %: the near-clipped ones and those of other senders than 1F80 / 1FC0) are
   drawn as on the board; the other six places that send polygons were not looked at.
6. **Other revisions than 1.63**: boot only; no mode word, so no widescreen and no HUD placement there (the game
   programs offer 1.63 only).
7. **Autopilot that follows the track**: done on 12 December 2026 (it follows the opponents' trail). It drives slowly
   (5th to 8th of 8) and reached the last checkpoint of Baja and the finish of Ol' South with one or two seconds
   left: with another truck or more weight it may run out of time.
8. Link play (as for the other games).
9. **Drawing order at a crest**: the game paints a truck after the piece of ground it stands on, so for two to four
   pictures two to five rows of its wheels show over the crest it has just driven behind (the original's settings
   too: `--interp-order 1`, El Paso 7 pictures in 3,600 frames, tracks 3 and 4 about 20). Since 29 November 2026 the
   option "Hide cars behind ground and scenery" tests the opponents' trucks, their wheels and their dust against the
   ground painted before them (docs/GRAPHICS.md); without it the game's own picture. Not handled, no case seen: a thing that stands
   still whose ONLY anchor is an object behind the camera that the game would have switched off (the game would not
   draw the thing at all then; with a wide picture or a longer draw distance it is painted after that anchor).

**The native schedule**: the main loop sets a word when a frame's work is done (DC62) and waits until the vertical
interrupt has cleared it (DC42, DC7A); the interrupt counts the vblanks since the last picture, and swaps the pages and
clears the word once the drawing is done and the count has reached the rate the game asks for (EB39..EB47, the rate in
RAM 0x115A4, the count of the last frame in 0x195A8 as the frame's time step). So the program runs from one wait to the
next without time slices (`setup_offroad_hooks`: the ten wait loops hold the program, `m_sync_ready`), a frame never
takes longer than the game asks for, and the game's speed stays (the time step is the vblanks counted). Main CPU
0.75 -> 0.66 ms per frame over 4000 frames.

## Tools (headless)

```
cruisn_headless --rom D:/Mame/roms/offroadc.zip --ver offroad-1.63 --frames 3400 --autoplay --gear 2500=1 --gear 2800=2
```

`DEFAULT_NV=1` the CMOS template (free play); `--press test@1400+10` the service menu (`voldn` / `volup` move and
change, `test` accepts, `service` goes back; the game saves when the menu is left); `--axis w|a|b@frame=value`;
`PEEKLOG=10,1C0DC` the mode word; `RECTLOG=<frame> RECTALL=1` every polygon of two frames with the code that sent it;
`SPWATCH=1 MEMWATCH=<address>` who writes a RAM word; `OFFROADHOOK_LOG=1`, `ROMPATCH_LOG=1` with `WM=<margin>` what
the widescreen found. A crash now names the host function and the game's block (`SetUnhandledExceptionFilter` in
`main_headless.cpp`).

## Reported on 29 November 2026 (package of 14:27), open

From the user's screenshots (`D:\MidwayVUnit\screenshots\frame_0023.png`, `0024`, `0026`; 6x, 21:9, 500 %, the
cabinet's timing):

1. **A wooden bar in the air over a crest, and a second later a brown wedge from the top of the picture down to
   the truck** (race time 1'46", 5th of 8; flat ground with grass and saguaros). Looks like the crossbar of a gate
   whose posts are not drawn, and then one of its polygons with a corner in the wrong place as the truck passes
   under it. **Not reproduced**: the autopilot leaves every track within 40 seconds (Mojave: into the canyon), with
   the cabinet's timing sooner, so no test run gets there. Candidates, none checked: the exact corners of a polygon
   the game cuts at the near plane (`quad_points`, the pieces); the patch that keeps objects behind the camera on
   (`kOffBehind`). To do: the track's name from the user, then a run with `--subpixel 0` and one without the patch.
2. **A truck painted over the truck in front of it** (a blue one standing on the bonnet of the yellow one beside
   the player). The depth test did not look at anything nearer than 1,400 units - a limit meant for the truck one
   drives, which is never among the tested runs. Lowered to 300 (`car_tested`). **Not shown to help**: 300 pictures
   of the six tracks' starts are the same to the pixel with it, and a truck is still only hidden by polygons that
   lie wholly in front of all of it - two trucks side by side overlap in depth. A real answer is the trucks'
   depth against each other by the pixel, which is not done.
3. **The autopilot** (`--autopilot`) does not hold the road in Off Road Challenge: every scan of this game covers
   the first 30 to 40 seconds of a track and no more. **Done on 12 December 2026**: it drives every track to the
   finish now; the wooden bar of point 1 has not been looked for with it yet.

## 30 November 2026

Open since the morning of 30 November: `--tween-test 1 --tween-log 1 --track 0` to `--shot-frames 2600` reports 923
polygons of the second run that are not the first run's, all between machine frames 2973 and 3273 (GRAPHICS.md,
the tween's open points). Present in the package of 01:16 as well; the shorter runs of the night had not reached
those frames.

- **A mountain's polygon that vanished (wide picture).** `dma_trigger` drops Cruis'n USA's wrapped sky picture (wider
  than 400 pixels, texture corners 0,0 to 255,255); the test ran for Off Road Challenge too and dropped a polygon of
  the mountains with those corners whenever it grew wider than 400 pixels. Now Cruis'n USA alone. Found by the
  tween's acceptance test (GRAPHICS.md, "The game draws the picture in between itself").
- **Pictures in between:** the game draws them itself now (the drawing routine at 1BDB run a second time with the
  matrices part of the way; an object is known by its record in AR6). GRAPHICS.md, the same section; what is open
  is listed there.

## 12 December 2026: every track driven to the finish

The user: "Teste alle Strecken von Off Road Challenge einmal komplett durch." With the new autopilot (above), one race
on each of the six tracks from the start to the results, three ways: the headless tool with the translator, the
headless tool with the recompiled module as the game programs run it (`RECOMP_DLL=… STATIC=2 JIT=1 STEADY=3`), and
the game program itself (`--ini <test ini> --autoplay --autopilot --track n --shot … --shot-frames 2700 --shot-step
300 --shot-seq 30`: OpenGL, 1x, 4:3, the original's settings, real time). A picture every five seconds of each race.

| Track | Race time, place (module, headless) | Game program |
| --- | --- | --- |
| 0 Mojave | 2'03"86, 5th | 2'00"73, 7th, initials asked ("New hot driver") |
| 1 El Paso | 1'55"53, 6th | 1'52"00, initials asked |
| 2 Vegas | 2'14"83, 6th | 6th, 106 mph |
| 3 Pikes Peak | 1'47"48, 7th | finished, speed shop next |
| 4 Ol' South | 2'18"16, 7th | 8th, 98 mph |
| 5 Baja | 2'07"66, 5th | 5th, 103 mph |

- All 18 races reached the finish and the "Race again" screen; the game then went on through initials, speed shop and
  track choice to the next race. No stop, 0 blocks missing in the module, the game program at 57.93 frames a second.
- No truck stood still in a race (speed below 5 only after the finish line). The autopilot's truck rolled over on
  Pikes Peak and drove along the rail beside the water on Vegas; it got going again each time.
- Seen in the 151 pictures of the module's runs: no missing ground, no stray polygon, no dropped scenery. Near the
  camera the foliage of Ol' South and Baja is large coarse texels - the game's own textures, not compared with MAME.
- Close: Baja's last checkpoint was reached with 1 second left, Ol' South's finish with 2.
- Not done: the widescreen, a longer draw distance and the user's settings were not driven to the finish; nothing
  was compared with MAME; the gate of "Reported on 29 November" point 1 was not looked for.

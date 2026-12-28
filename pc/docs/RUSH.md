# San Francisco Rush and San Francisco Rush The Rock (Atari Games, 1996 / 1997) in MidV Recomp

25 December 2026 (the user: "Wir wollen als naechstes San Francisco Rush hinzufuegen. Vollstaendiger decomp. Alle
Funktionen von MidV unterstuetzen", "Natuerlich auch Support fuer The Rock", "verbessertes FFB, das auf das Original
aufbaut, Internal resolution, Weitsicht").

Both run on the Flagstaff board, the sister of California Speed's Seattle: the same class
(`src/machine/seattle.*`, `SeattleBoard::Flagstaff`) with what differs. The two games are the same sources built by two
compilers; what the PC version reads and changes in them is one table of addresses each (`src/machine/rush.h`, `rush.cpp`).

ROMs: MAME's `sfrush.zip` (1.06) and `sfrushrk.zip` (1.2) in the ROM folder, each with its hard disk beside it as MAME
keeps it: `sfrush/sfrush.chd`, `sfrushrk/sfrushrk.chd`.

## The board (after MAME's williams/seattle.cpp and shared/cage.cpp)

- QED R5000 at 200 MHz (California Speed: 150), 3dfx Voodoo 1 with **two** texture units of 4 MB, the same IDE disk,
  Galileo and I/O ASIC. The ASIC's register shuffle, the PIC's type number and year, The Rock's XOR of 05h on what is
  written to the PIC: `Seattle::kGameSets`.
- No widget board: the analog inputs are read at CS2 (AN4 gas, AN5 brake, AN6 clutch, AN7 the wheel, 10h to F0h), the
  Ethernet chip (SMC91C94) hangs on the bus at C00000h of CS3, where the widget board is otherwise, with an interrupt of its own, the lamps (two banks of
  eight) and the wheel's motor on a wheel board behind the ASIC's auxiliary output (`wheel_board_w`).
- **Sound: Atari's CAGE** (`src/audio/cage.*`): a TMS320C31 at 33.8688 MHz - the V-Unit games' main processor, so its
  core and its recompiler serve here too -, 64K words of RAM, a boot ROM, 8 MB of sound ROM, four channels out of the
  serial port by DMA. The chip's internal boot loader is written in C++ (no image of its ROM needed; compared with
  MAME's `c31boot.bin`). Front and rear speaker of each side are mixed to stereo.

## Programs and integration

- `San Francisco Rush.exe`, `San Francisco Rush The Rock.exe`: starters (`--app rush`, `--app rock`; `--play rush|rock`).
  Launcher: "Play", the game selector, ROM rows with the CHD, DIP switches (Rush 0x0002 the boot ROM's test; The Rock
  0x0040 the same and 0x0001 calibration at every start), Game options, bezel, textures, force feedback, rooms.
- The game program is California Speed's (`src/main_seattle_win.cpp`): window, pace (60.39 Hz), renderers, pause menu,
  screenshots, test switches. Saves: the folders `nvram/sfrush_1_06` and `nvram/sfrushrk_1_2` (`nvram`, `ioasic`, `disk.dif`).
- Outputs: `lamp0` to `lamp15` and `WHEEL MOTOR`, game names `sfrush` and `sfrushrk`. In a race lamp 4 and 5 were seen to change.
- The logos and loading pictures are the user's (25 December 2026). The icons are put together from them, the R of the
  logo and the car: `assets/rush-icon.png` and `assets/rock-icon.png`, made into the `.ico` by `tools/make_rush_art.py`.

**Controls.** The gas starts a game and confirms every choice, as the attract mode says; in the attract mode START does
it too. In the race START is the cabinet's **Abort** button (it puts the car back on the road), which also has a binding
of its own since 25 December 2026: **Abort (Rush)** (End; no pad button by default). New bindings: **Clutch** (Space; an
analog pedal can be bound) and **Reverse** (N; pad: the right stick's button). Views 1 to 3, the radio button is the
music. **No keypad and no track buttons:** MAME and the game's own switch test list four more inputs, "Track 1" to
"Track 4" (IN1 bits 4 to 7). They were bound to keypad 1 to 4 and shown in the two games' menu, which looked like a
keypad cut off after four keys; the user, 25 December 2026: "Rush hat sowas nicht". Measured: a press of any of them
on the track selection changes nothing, in a race the picture differs by a few thousand scattered pixels afterwards and
nothing a player sees. They are bound to nothing now and the menu lists no keypad for these two games (input scripts
can still press them). Gears 1 to 4 with any of the four shifter types; the games also shift
without the clutch (a little slower: measured 210 against 216 of the test's speed units 700 frames after the start).

**Selection by keys and d-pad** (`rush_wheel_choice`): WheelSection (which keeps its half choice until the wheel is
clearly past the next) and RawWheelSection are hooked at their entries; the choice is read from the game's words. The
tracks are ten sections of the wheel, several to a track: there the track number itself counts. One entry a press
both ways through tracks, cars and gearbox in both games.

**First start.** As in USA, World and Off Road the game program puts a clean save in when there is none, or when neither
copy of its record adds up (`src/machine/default_rush_nvram.h`: the save the games make themselves, no records, no audits,
with free play on), so the launcher's game options count from the first start on. The calibration is fixed: at every
start the record gets pedals of 00 to FF and a wheel of 10 to F0, what the input layer delivers. (The games' own
measurement gave 12 to F0: the wheel's middle was read as -19 of 2048 instead of 0.) The power-up's wheel test ("TESTING
STEERING WHEEL", 180 pictures of motor to each side at every start, about 1,100 frames in Rush) measures nothing more; with "Hide the
power-up tests" on it is left out (`skip_wheel_test`: a0 set at the routine's entry, the way the game itself calls it for
a new calibration). Without a save's travel, as in the headless tool without `--pc-save`, the power-up asks for every
pedal once ("PRESS GAS TO CALIBRATE"); the board then gives it pedals that go down and up (`rush_pedal`).
Note: a CMOS of FFs has the right parity for The Rock's record; `rush_options::read` does not take it for a save.

## The modules (docs/RECOMPILATION.md, tools/recomp/README.md)

`sfrush-1.06.dll` and `sfrushrk-1.2.dll`: the R5000's program and the CAGE's, strict. New in the finder: jump tables just
past the end of the known code (The Rock's number output), and a second picture of the memory at an earlier time
(`--snapshot-at 200`, Rush only: the board's boot program lies where the game is loaded later).

Checked over 24,000 frames with everything off and with everything on: see "Tests".

## Names

Rush's disk holds the game's program as an ELF file with its symbol table (3,060 names), The Rock's has none for the
program that runs. `tools/rush_syms.py` reads the first and carries the names over to the second by the code. The
addresses in `rush.h` were found that way. (No list of names is kept in the repository.)

## The enhancements

Each with its switch, on in "Modern", off in "Original" (then the board runs as MAME's).

- **Widescreen** (`hook_rush_windows`): before MB_DrawList the slopes of the window's sides and the cosines the clipping
  takes are widened; centre and scale stay, so the middle is the cabinet's picture. In the race, its demo and its count-down;
  the selection screens stay 4:3.
- **HUD at the edges** (`VoodooGpu::set_blit_hud`): the HUD is drawn like the world. Its pictures are told by their shape
  (halves of a rectangle on whole pixels at one depth); times and the frame with the cars around go left, time left,
  place, map and gear right; words in the middle stay together.
- **Draw distance** up to 600 % (`hook_rush_clipped`): every object has a distance of its own (its record's first word);
  one nearer than that times the setting is taken as within reach. The list for sorted objects holds 999: see "Tests".
  What comes into view there fades in (`distance_fade`, `hook_rush_draw`): GRAPHICS.md, "The fade at the draw distance".
- **Full detail** (`hook_rush_level`): do_obj_level's choice is always the nearest level.
- **A picture every frame** (`full_rate`, `rush_frame`): the games show each picture for two refreshes at least
  (`vid_fields`); in the race it is one, and the processor runs at four times its speed so that they keep it. Outside
  the race the rate is the game's. **The count-down is left at the game's rate** (25 December, the user: "Das
  Einzählen ... ist kein richtiges 3-to-1 Go"): its camera flight and the digits' flashes are counted in pictures, so
  with a picture every frame they ran twice as fast - each digit flashed 4 frames on, 4 off, six times in place of
  three, and the flight ended about 40 frames early. Now the digits are 8 on, 8 off three times, as at the board's
  rate (headless, digit timelines of both rates; Rush 2049 and its Special Edition likewise, `r49_frame`).
  **The attract mode's demo races** get the race's board speed where the picture is changed (wide, further, full
  detail) - at the board's plain speed they gave a picture every 2 to 6 frames (the user, 25 December: "Attract ...
  laeuft nicht besonders fluessig"); with `full_rate` they
  get a picture every frame too (`Seattle::every_picture`; the user, the same evening), but the first 2.5 s behind a high
  score table: its letters fly in by the picture. Cars' way over speed times time 1.00 at both rates.
- **The HUD at the screen's edges** (`set_blit_hud`, voodoo_gpu.cpp) goes by the game's own HUD word
  (`RushAddrs::hud_blit`, `Seattle::rush_hud`), not by `demo_game`: that is also set behind the attract mode's tables
  and text screens, and the high score table was torn at 21:9. The first track's map reaches below the others' -
  narrow things in the map's columns from line 100 up go with it.
- **Speakers** (`src/audio/surround.h`; `Seattle::on_audio_n`, `audio_layout`; `[audio]`; Rush 2049 too). The CAGE has four
  channels, in MAME's order front right, rear left, front left, rear right (MAME marks that order as taken from another
  driver; left and right were not checked by ear). The seat's speaker has no channel: the game's speaker test plays it by
  sending the same bass to all four (82 % of its energy below 120 Hz), so the cabinet's amplifier must make it of them.
  Rush 2049 has five (its manual: a pair above the monitor, a pair in the headrest, a woofer in the seat's back on a line
  of its own). **Stereo:** volume (0 to 200 %) and place (left, both, right) for each; the start values are the mix as it
  always was (front and rear of a side at half each; Rush 2049: all summed) - and as MAME plays it on two speakers.
  **Surround:** front and rear pair on their channels of a 5.1 stream, the centre silent, the subwoofer channel from
  Rush 2049's woofer or from the four through a low-pass at 120 Hz (our choice; the amplifier's value is not known).
  Rush 2049's woofer channel is no bass channel: 60 % of its energy lies above 120 Hz, about 12 dB louder than the front
  pair in a race; "Woofer: bass only" puts it through the same low-pass and gives stereo its width back.
  **Against MAME** (26 December 2026, the user: "nicht gut verteilt im stereo ... bitte genau auf mame level bringen"):
  every channel's level and place equals MAME's in all four games (its wav and ours correlated channel by channel), and
  two things were worse than MAME: the change to the device's rate was linear (13 dB down at 31 kHz's top; now a 128 tap
  windowed sinc, `src/audio/resampler.h`, -104 dB error at 8 kHz) and there was no 20 Hz high-pass. What the user
  heard in 2049 is the cabinet's mix folded to two speakers, in MAME alike: so by default (Modern; not Original) the woofer
  is bass only and the music louder (`[audio] woofer_bass_only`, `music_volume`: 140 % since 28 December, "sehr laut" at the
  200 % before; the old key `music_level` counts when it is not that 200; `Dcs2::music_level` scales the
  word after the host's command 5513h, at most 1FFh: 200h wraps to silence). In a race the music rises, at 200 %, from 26 to 8 dB below
  the rest to 7 below to 4 above (Special Edition), side against middle from -21 to -10 dB.
  Tests: `--audio-n`, `--mix`, `--mix-out` of the headless tool.
- **The bonnet in View 2, widescreen** (`Seattle::hook_rush_bonnet`): the player's car is a list of objects (800DA508 +
  114h a car, The Rock 8010C740: the body, the bonnet, the wheels' parts); while one of them is drawn the window's record has
  the cabinet's view again (+14, +24) and its horizontal scale (+3C) times the picture's widening. Widening the object's
  matrix instead looks the same but loses faces: the engine finds the ones turned away with it. Part of widescreen.
- **The announcer at the start** (`Seattle::rush_full_announcer`, San Francisco Rush alone; `[game] rush_full_announcer`):
  game() stops his comment four seconds after "go" (800287DC compares the race's time with 4001 ms), a comment takes 8.2
  to 9.5 s. On, the comparison sees 0 until 12 s. The Rock stores "none" as its announcer, so the setting is not there.
- **The car selection's lamps** (`Seattle::rush_view_lamps`; `[game] rush_view_lamps` / `rock_view_lamps`; Modern on, Original
  off): with the music button held CarSel acts on View 2 (computer cars) and View 3 (gFeedbackLevel), but calls
  BlinkUnlessPressed (Rush 8004B524, The Rock 80050D68: a0 the lamp's bit, a1 the button's) for View 1 and View 2. The
  sources' slip by one button, it seems: in a tournament, where View 2 is not to act, it leaves out View 1's lamp. The hook at that
  function moves lamp and button on by one; its other callers use the start and music lamps only. Test: `--view-lamps`.
- **The announcer's level** (`Seattle::set_rush_announcer_level`; `[game] rush_announcer_level` / `rock_announcer_level`): every
  sample of the sound ROMs has a description of 16h words (Rush EF8000 on), its word +0Ch points to the table of 128
  gains by volume that all share (Rush EFB9B7, The Rock EFC8E3). The descriptions of the race's speech get a table of
  their own, times the level, at C00000, where the ROM space is empty; the sound program is not touched. Commands to
  descriptions, Rush: 80A1/80A3/80A5 the comments EF8BF2 on, 80A7-80B9 the laps to go EF9238 on, 809A EF8A92, 8089 EF8302;
  The Rock: 80A2-80AA EF9096 on, 8095 EF8A50, 8084 EF8318. Tests: `--announcer-level` of the headless tool.
- **Whole cars in rays of light** (`Seattle::rush_solid_first`, `hook_rush_sort`; `[game] rush_solid_first` /
  `rock_solid_first`): on the first track the rays of light at the tunnel's openings cut the cars away for a few
  pictures where one lies between the camera and a car; only the rear window stayed. The game draws objects with
  see-through parts after the world, the farthest middle first, and the cars are among them. A ray's middle lies
  beside the road and further away than the car's, so the ray comes first, writes its depth, and the car behind it
  fails the depth test. **MAME 0.289 shows the same** (25 December, a run driven to the same place; the keys in its
  RAM are ours to the digit, the depth bias is 0 for ray and car), so it is the game's order, not a fault of this
  board; a real cabinet was not looked at. With the switch on (AddSortObject) cars that are not see-through
  themselves are drawn before the other sorted objects, and the ray is laid over them.
- **The car's colour with View 3** (`Seattle::colour_pick`, `hook_rush_car_sel`, `hook_rush_model`; `[game]
  rush_colour_pick` / `rock_colour_pick`; the user: "mit View drei in der Autoauswahl die Autofarbe ... nur fuer
  Singleplayer"): a cabinet's colour is its place among linked ones, and the place cannot be changed once a game has
  begun. So the car files' names are changed: the chosen colour and the cabinet's own swap, no two cars of a race get
  the same. Each press takes the next of the eight, the cars on the pads are loaded again over themselves (no new
  picture for 5 refreshes, The Rock 7), the next game begins with the cabinet's colour. Off while cabinets are
  linked. With the music button held View 3 sets the wheel's force, as before. With the switch on the selection's
  cars are loaded with room behind each (a car's eight files differ in size): the memory's layout is another one.
- Internal resolution, supersampling, no dither, texture filter, bezel, smooth output, texture export and replacement
  (`textures/rush`, `textures/rock`): the Voodoo renderer's, as in California Speed.

## Force feedback

The original is good and stays the steering feel: ModelSteerForce makes the motor's byte from a physical model of the
car (the front tyres' self-aligning torque, less friction and damping). **Original** gives exactly that. **Modern** puts on
top of it (`src/machine/rush_telemetry.*`, read from the model's record): the ground under each tyre (earth and grass,
water: grain, drag, a pull to the side that is off), bumps from the load on the wheels, sliding, hits and rubbing with
their direction, take-off and landing (the wheel goes light in the air), wrecks, engine and gear shifts. Each effect has
its slider on the force feedback page.

The game's force centres the wheel; our self-centring spring is not added to it (it was until 26 December 2026, up to a
quarter of the wheel's force on top of the game's 62 %).

**The road's waves** (26 December 2026, the user: "sowas wie Bodenwellen spuert man nicht"). The game's force is made
from the front tyres' torque alone (swtorque in ModelSteerForce), so a crest or a dip that takes both front wheels alike
is not in it, and our own rule for the ground, made for Off Road Challenge, needs a change of some 500 pounds within a
frame. The model does have the road's shape: the disk's program (`tools/rush_syms.py`; forces1, dotireforce, tiresurf)
keeps how far each tyre's spring is pressed in at model +650 (feet, right front first; Rush 2049 +658, its Special
Edition +65C). While the car drives, the load on the wheels is 5 to 45 % off its mean in half of the frames, 40 to
100 % in a tenth. From it (`front_springs` in rush_telemetry.cpp, `m_wave` in ffb_modern.cpp, all four programs):

- the front wheels' load against its mean of the last second and a half presses the wheel to one side in a dip and lets
  it off over a crest, to the side whose spring was pressed in further as the wave began;
- one front spring worked harder than the other turns the wheel to its side;
- an edge in the road too small for the knocks is a light tap.

Measured over eight drives (two a program; the pilot or an input script), at strength 50 and the default "Bumps" of 30 %:
the new part is 3 to 9 % of the wheel's force in the stronger tenth of the frames, 17 % at most, and next to nothing on
a flat road. It scales with "Bumps" and stays off in the air, in a wreck and in **Original**. Not felt on a wheel yet.

Seen in test drives by the values: road, earth and air in Rush, road, earth, water and air in The Rock. **Not felt on a
real wheel yet.**

Under the game's own force the common sizes of engine and road grain were far below feeling (25 December 2026, the user:
"ich spuere in SF Rush keine Motor-Effekte oder Untergrund-Effekte"; by replay at the user's strengths 0.46 % and
0.27 % of the wheel): in the Rush games they are six times as strong (ffb_modern.cpp, `t.game_force`), about 2.6 % and
1.7 %. The gear change's jolt plays through neutral there - with an H-pattern shifter the stick passes neutral between
two gears, and the jolt had waited for a gear and never came.

The engine was still "nicht oder kaum spuerbar" (26 December 2026, ClubSport V2.5 at 40 to 50 %): 2.6 to 2.9 % of the wheel
at 31 to 47 Hz. In the Rush games it now makes up for the strength (`FfbModernConfig::strength`, from 25 % up), gives way
less to other effects, and runs at 10 to 28 Hz: at 45 % strength 4 % idling, 6 % driving, 10 % pulling away and revving
(computed with the effects' code, engine on and off). Slider "Engine" as before; the other games unchanged. **Not felt on
a wheel yet.**

## Game options (`src/machine/rush_options.h`)

The service menu's Game and Coin options on the launcher's Game page, in The Rock also difficulty and laps of each of
its seven tracks. The save is California Speed's kind (a record with a Hamming code, two copies) of another size. All
fields compared with the saves both games make themselves; every option changed at once is kept by the games and shows
(Japanese texts, a green car, one lap).

## Linked play

Two to four cabinets, by room (home network and internet), by the permanent local network and by `--link`, on the
transport California Speed has (NETWORK.md). The game would link eight; a room here holds four, as for the other games.

- The cabinet's place is its **car colour**: with a link the number goes into what set_gthisnode reads (`link_node`), the
  option in the save stays. The Ethernet address comes from the serial number, a different one each.
- **Frames wait outside the chip** (`Seattle::ether_wire`): with four cabinets more frames came at once than the chip has
  buffers; it reported an overrun, The Rock switched its receiver off and saw nobody all race. Now a frame goes in while
  four buffers are free, the rest a moment later. California Speed uses it too (four cabinets race together as before).

## The textures on the disk

The user, 26 December 2026: "guck ob das auf einmal geht statt alles spielen zu muessen". It does:
`tools/texpack/rush_textures.py <disk.img> <folder>` writes every texture of Rush, The Rock or Rush 2049 from the disk, under
the names the game's own export gives them, in under a minute (its head describes the disk's file system and the lists; the
image: `chdman extracthd`). Each texture is on the disk as the board reads it, with its size, format, registers and colour table.
Rush 2,657 textures, The Rock 3,841, Rush 2049 3,583 (both versions together); the films' frames apart, in `movies/`.

Checked against exports of running games (two autopilot runs each of Rush and The Rock, one race each of the two Rush
2049): 1,924 pictures under the same name and equal to the pixel, none different. What such an export has beyond them is no
texture of the disk: the same memory read as format 0 by the TMU that is not in use (noise), places of 1 x 1, and
two pictures of 256 x 256 (one black, one noise) that belong to no list. Not in the export: Track 8 of The Rock (its lists are empty) and Rush 2049's films 6 and 31 (640 wide,
cut up by the program).

## Tests

All hidden, on one PC, force feedback off.

- The module against the interpreter: equal pictures and memory. Against MAME: docs/GRAPHICS.md, "Against MAME: the other boards".
- California Speed after the changes: 6,000 frames equal to main's build, picture by picture.
- Both renderers and the software picture; 4:3, 16:9, 21:9; pause menu; back to the attract mode; quick start (5 s behind
  the loading picture); bezel; outputs read over the network; the switches one by one.
- Textures: about 470 pictures a game exported in one long run, all of them at once from the disk (below, "The textures
  on the disk"); inverted copies show everywhere; a pack made with `tools/texpack/mkpack_cs.py` works.
- Links: two and four cabinets in both games, one common race; two game programs started as by a room.
- Timing at 21:9, draw distance 600 %, a picture every frame: mostly 12 to 16.6 ms a frame on the development PC.

**The long runs** (`calspeed_headless --autopilot`, module strict: a missing block would stop the program; whole
races one after the other with GAME OVER, initials and selection):

| | frames | blocks missing | sound program without a block | instructions interpreted | sorted objects, most at once (of 999) |
| --- | --- | --- | --- | --- | --- |
| Rush, as the board | 24,000 | 0 | 0 | 661 | - |
| Rush, 21:9, 600 %, full detail, every frame | 24,000 | 0 | 0 | 4,052 | 176 |
| The Rock, as the board | 24,000 | 0 | 0 | 779,332 | - |
| The Rock, 21:9, 600 %, full detail, every frame | 21,300 (ended by the clock) | 0 | not read | 3.0 million | 240 |

The interpreted instructions are the rest of a block after a store that goes to a device by a way the recompiler's own run
had not seen (`Mips3::resume`; in The Rock one store into the Voodoo's registers at 80091B7C): of some ten thousand million,
and with the same result. A recompiler's run with a race in it would take them into the module.

## Performance (25 December 2026; the user: "Guck wo beide Spiele eventuell noch Performance bieten, damit sie auf lower end laufen")

**Measured** with the game program hidden and unpaced, the autopilot's run of 5,000 frames (about 3,670 race frames in
Rush, 3,420 in The Rock), force feedback and sound output off. The slower PC is this one's slow cores: the process held
on the E cores of the i5-13600K by its affinity, where the machine takes about twice as long as on the fast ones.
Figures are the machine's time for the 5,000 frames, four runs side by side, old and new program in the same batch.

**Where a race frame's time goes** (`--profile`, a picture every frame, slow cores, before): the game's own code only a
fifth; the Voodoo about 45 % (register writes through the FIFO, the triangle's set-up, the GPU renderer's part 15 %),
the sound processor 8 % (Rush) to 11 % (The Rock), run loop and block search 9 %. Rush draws through Glide
(`_grDrawTriangleNonAA`, `grSstConfigPipeline`), with a new NCC table for nearly every object.

**Changed** (pictures, block counts and the headless tool's picture and RAM numbers the same as before, see below):

1. **The key of a lookup row** (`row_key`, voodoo_gpu.cpp): the renderer looks each triangle's 256 lookup values up among
   the rows the backend holds. The key was made byte by byte (FNV), some hundred times a frame: 6 % of the machine on
   the slow cores. Now four sums side by side, eight bytes a step; rows are still compared value by value.
2. **The NCC table** (`rasterizer_palette::compute_ncc`): the same 256 values, sixteen at a time (the pack with
   unsigned saturation is MAME's clamp). 1.8 % to 0.4 %.
3. **The chip's own picture is not copied out while the GPU renderer draws** (`screen_device::copy_frame`, set with
   `set_software_raster`): three passes over the picture a frame (the pens, the screen's copy, the board's) for a
   buffer nobody draws into or looks at. The power-up and the service mode (TEST) draw and copy as before.
4. **Blended triangles of a batch** (`m_blend_boxes`): the box round each is kept and compared first; the sides are
   tested only where the boxes meet. 2.5 % to 1.6 %.

| slow cores, machine seconds for 5,000 frames (race frames over 16.6 ms) | Rush before | Rush now | The Rock before | The Rock now |
| --- | --- | --- | --- | --- |
| 4:3, draw distance 100 %, a picture every frame | 49.6 (527) | 44.4 (318) | 49.5 (19) | 45.5 (3) |
| Modern: 21:9, 400 %, full detail, a picture every frame | 91.6 (3,570) | 79.6 (3,038) | 76.5 (2,679) | 69.4 (2,270) |

On the fast cores Modern with Vulkan at 4x: 49.5 to 44.3 s and 42.7 to 39.3 s; race frames over 16.6 ms in Rush 55 to 10.
California Speed has the same code: 10.8 to 10.2 s.

**What the options cost** (slow cores, now; each beside 4:3, 100 %, a picture every frame = 44.5 s Rush, 45.7 s The Rock):

| | Rush | over 16.6 ms | The Rock | over 16.6 ms |
| --- | --- | --- | --- | --- |
| the game's own rate (30 pictures) | 27.2 s | 0 | 27.8 s | 0 |
| full detail | 47.6 s | 358 | 47.2 s | 10 |
| 21:9 | 46.7 s | 380 | 45.6 s | 3 |
| draw distance 200 % | 54.8 s | 712 | 52.1 s | 330 |
| draw distance 600 % | 73.6 s | 2,233 | 56.6 s | 836 |
| Modern (21:9, 400 %, full detail) | 82.8 s | 2,950 | 69.8 s | 2,292 |
| Modern at the game's own rate | 45.3 s | - | 40.9 s | - |

**Every step of the draw distance draws more** (25 December, the objects the game tests in 3,000 frames of the attract mode,
by how far away they are as a multiple of their own distance; counted with a temporary log):

| | within 1x (always drawn) | to 2x | to 3x | to 4x | to 5x | to 6x | beyond |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Rush | 178,948 | +122,559 | +138,639 | +157,216 | +54,454 | +47,020 | 361,164 |
| The Rock | 224,672 | +194,896 | +149,296 | +160,508 | +67,240 | +39,463 | 83,925 |
| Rush 2049 1.04 | 128,265 | +89,640 | +63,264 | +19,873 | +17,963 | +12,187 | 8,808 |
| Rush 2049 SE | 24,901 | +14,693 | +23,188 | +12,031 | +3,062 | +1,210 | 915 |

So the **draw distance** is what costs (Rush 600 %: 2,622 triangles a frame against 1,482, two thirds more time),
then the **picture every frame** (it doubles the drawing); full detail and the wide picture are a few per cent. A PC
half as fast as this one's fast cores nearly holds 60 pictures with the draw distance at 100 % (Rush: one race frame in
eleven longer than 16.6 ms, The Rock none to speak of), and any draw distance at the game's own rate (a frame with a
picture and one without share 33 ms there).

**Tried and not kept:** the sound program's idle loop taken to the end of its time slice (MAME's speedup eats 100
cycles a pass; 1,350 passes a frame): the loop counts its passes and does work every so many - the game then took
another course (block counts and pictures differed).
**Left:** the sound processor's real work (the mixing, about half of its cycles), the FIFO's path of a register write
(MAME's, about 30 ns a write on the slow cores), the run loop's step from block to block. Not measured: the GPU's
own time on a weak card (a run through the Intel UHD 770's Vulkan driver did not tell which card had drawn).

**Checked:** old against new program, a picture every 250 frames - Rush and The Rock in OpenGL 1x and in Vulkan 4x at
21:9 with 400 % and full detail, California Speed at 1x and at 21:9 2x: 120 pictures, none differs, the same block
counts. The headless tool (the chip's own rasteriser): 3,000 frames of each of the three games, picture and RAM
numbers of every frame equal. TEST pressed in a race: the service menu, pictures equal. A normal start behind the
loading picture: attract mode as before.

### Supersampling at the user's screen (25 December 2026; the user: "ab 4 mal internal upscale kackt das spiel komplett ab in der performance")

The user's log: San Francisco Rush, OpenGL, "4x", fullscreen 3440 x 1440, draw distance 400 %: 425 of 542 race frames
took more than 33 ms. The cause is Supersampling (on in "Modern"): above 1x it renders at up to twice the window's
rows, at most twice the setting, so on 1440 rows 2x is 4x, 3x is 6x and **4x and above are 8x** - a page of 4096 x 3072
(4:3) or 7168 x 3072 (21:9). The machine's own time does not change (about 10 ms); the graphics card's does, and all of
it is in the triangles' pixels (the OpenGL phase timers, now in the Seattle program's `--perf` record too: latch,
present and upload stay under 0.1 ms). Every one of Rush's triangles has the Voodoo's blend switched on, so each pixel
also reads the page. Hidden, window 3440 x 1440, autopilot race, RTX 3060 (median / 90th percentile, ms; the PC was
in use, so the slow shares are rough):

| setting | rendered | graphics card | whole frame |
|---|---|---|---|
| OpenGL 4x, supersampling, 4:3 | 8x | 13.5 / 22.3 | 24.6 / 39.0 |
| OpenGL 4x, supersampling, 21:9 | 8x | 26.7 / 33.3 | 38.6 / 65.0 |
| Vulkan 4x, supersampling, 4:3 | 8x | 12.2 / 26.3 | 17.7 / 33.0 |
| OpenGL 4x, no supersampling, 4:3 | 4x | 4.7 / 14.9 | 16.7 / 21.7 |
| OpenGL 4x, no supersampling, 21:9 | 4x | 5.0 / 7.1 | 16.7 / 17.4 |
| Vulkan 4x, no supersampling, 21:9 | 4x | 8.0 / 12.0 | 16.6 / 17.6 |
| OpenGL 3x, supersampling, 4:3 | 6x | 6.1 / 7.8 | 16.7 / 19.2 |
| Vulkan 3x, supersampling, 21:9 | 6x | 12.3 / 19.6 | 16.7 / 18.1 |

Nothing is capped: the setting does what it says, and a stronger card carries it. What changed: the Video page shows
under "Supersampling" what the game will render at on the chosen window ("on 1440 rows: rendered at 8x, 4 times the
pixels of 4x"), its help and the release README say that these games are the ones to switch it off for first, and
Rush 2049's scale is counted with its own 480 rows (below). **Open, the user's call:** whether Supersampling should be
off, or limited, in the Voodoo-board games by default.

### A second run (26 December 2026; the user: "weil ich die Performance immer noch nicht so gut finde")

Measured hidden at the user's settings (Vulkan 4x, no supersampling, 21:9, window 3440 x 1440, draw distance 400 %, a
picture every frame), unpaced, 2,500 frames, one game at a time, RTX 3060, fast cores; the race's frames, in ms.
"Processor" is the machine and the handing over of the picture:

| | processor mean | 95 % / 99 % | over 16.6 | graphics card median / 95 % |
|---|---|---|---|---|
| Rush before | 12.11 | 14.8 / 15.6 | 0 of 1,223 | 7.6 / 12.7 |
| Rush now | 10.87 | 13.4 / 14.1 | 0 | 3.9 / 7.0 |
| The Rock before | 9.82 | 12.9 / 13.6 | 0 of 994 | 7.7 / 11.7 |
| The Rock now | 8.89 | 11.7 / 12.3 | 0 | 6.1 / 8.8 |
| Rush 2049 SE before | 10.99 | 14.0 / 15.1 | 2 of 396 | 6.6 / 7.2 |
| Rush 2049 SE now | 9.97 | 12.9 / 13.8 | 1 | 4.4 / 5.4 |
| Rush 2049 1.04 before | 12.32 | 17.5 / 20.1 | 51 of 381 | 7.7 / 9.5 |
| Rush 2049 1.04 now | 10.95 | 15.3 / 16.5 | 3 | 5.6 / 7.4 |

1. **One draw for many triangles** (`VoodooGpu::triangle`, `solid`, `over_batch`). These games switch the Voodoo's blend on for
   every triangle, and the shader blended them all, reading the page: one over another had to wait for a draw of its own,
   240 draws a picture in Rush, each a render pass with barriers. Now (a) a triangle whose alpha is 255 all over reads
   nothing (the same picture to the bit; 240 to 101), and (b) with "Smooth colours" (`no_dither`) the graphics card's own
   blend does "alpha, one minus alpha", in the triangles' order: 2 draws a picture. **(b) rounds differently:** against the
   program before, 9 to 24 % of a race picture's pixels are off by one or two steps of 255, 0.03 % by three to seven (California Speed with
   its texture pack 1 %), none by more, no drift (mean 0.02 to 0.06 steps). With the Voodoo's dithered colours (Original) the shader blends as before and
   the pictures are the same to the bit.
2. **"Is the Voodoo still busy?"** (`exec_device::local_before`): asked at every register write; compared in cycles now, not
   by working out the time.
3. **A known NCC table by its twelve registers** (`VoodooGpu::lut_row`), not by its 256 colours.
4. **Rush 2049:** the sound program's bank switch sets the bank's own pages only; hunks of the disk image read in a row are decoded
   ahead on a thread (`ChdReader::start_ahead`): the mean is the same, the longest one in a hundred frames 17.8 to 16.0 ms
   (1.04, three and four runs, none overlapping).

**Tried and not kept:** the whole program optimised at link time (/GL): 2 % in Rush, nothing in Rush 2049.
**What is left** is spread thin (game code 40 %, the FIFO 10 %, the sound program 6 to 8 %); the draw distance stays the first
thing to take down. A thread of its own for the renderer's part would take about a tenth off (not built).

**Checked:** headless, five programs (Rush, The Rock, both Rush 2049, California Speed), 2,700 frames each: picture and memory
numbers of every frame and the sound equal. Real program, old against new, 6 to 10 pictures a case: Vulkan and OpenGL
at 4x, supersampling at 16:9, California Speed with its texture pack (rounding as above); dithered colours, 1x at 4:3
(equal). Vulkan's validation layer with the synchronization check: no message. Not played by hand.

## Open

- Not played by hand: no real wheel, pad, pedals or screen; not over the internet or between two PCs.
- The Rock's and Rush's tracks: the autopilot drives the one the wheel points at; not every track was driven to the finish.
- Only MAME's parent sets. The Rock's two "Wavenet" sets (`sfrushrkw`, `sfrushrkwo`) are not supported.
- The films' frames are not in the texture packs (TEXTURES.md, "The Rush games' packs").

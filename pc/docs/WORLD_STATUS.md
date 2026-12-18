# Cruis'n World: status and how to continue

Branch `codex/cruisn-world-boot`. Cruis'n USA must not change; everything here is World-only.
Background: [WORLD_BOOT.md](WORLD_BOOT.md), [WORLD_DISTANCE.md](WORLD_DISTANCE.md), [WORLD_FFB_MAP.md](WORLD_FFB_MAP.md).

## State (4 October 2026)

Where the program is: every build puts the package (the program and the three starters, the modules, the documents) into `RELEASE/` in
the repository's main folder, fresh - see the comment in `pc/CMakeLists.txt`. `pc/build/bin/Release/` keeps the
development tools and test output. Both folders are ignored by git.

Works: all seven revisions boot; 2.4 plays (CPU, OpenGL, Vulkan), sound, per-version saves, launcher with separate
USA / World programs, draw distance up to 400 %, real widescreen (16:9, 21:9) with the HUD at the edges.

## What was wrong, and what was done

- **The game scrambles its own memory when its code is patched.** World guards its program with a checksum. When the sum
  is wrong, a process writes a random value to a random word of the 7,000 words of game state every 35 frames. Every code
  patch set it off (the first draw-distance patches did): the car's road friction became 1.0 and the car stood still in
  Hawaii's tunnel ("invisible wall", piece 193), polygons turned to garbage, the game hung minutes later, and very likely
  the garbled menus and the picture that jumped sideways. `world_code_checksum()` in `rom_patches.cpp` ends that process
  at once (found by pattern in all seven revisions). **Any new World code patch depends on it.**
- **Crash in attract mode.** A fault of the game itself: the routine that prints the start / credits line makes one text
  object and sets the palette of two; the second pointer is left over from other code. When it pointed into the program
  (the tyre-flame script) the entry of the flame animation was overwritten, and the next burn-out wrote over the interrupt
  vectors. `world_attract_text_palette()` (2.5, 2.4, 2.3, 2.0, 1.9, 1.7; not 1.3). 60,000 frames of attract run clean;
  before, the board died at frame 10,940 every time.
- **A wild program no longer ends the PC program.** `tms320c3x_device::crashed` + `MidVUnit::run_frame`: the board
  resets, as the cabinet's watchdog does.
- **Draw distance** (see WORLD_DISTANCE.md): besides the scrambler, the section loader ran past the end of the track's
  section list (it ends with FFFFFFFF, which the original never reaches) and allocated objects until none were left
  (Hawaii, piece 334). The loader now returns at the end mark (hook in `setup_world_feedback_hooks`). Above 100 % the CPU
  clock is raised as for USA (`update_clock`), otherwise the race clock runs slower than the picture.
- **Widescreen**: the polygon clipper is USA's code word for word (`widescreen()` applies); the object rejection has no
  free instruction slot in World, so the margin is added to the projected radius by a hook. `world_shown()` /
  `hud_shown()` / `in_race()` read World's mode and flags words (mode 2 attract, 3 selection and garage, 4 race; flags 8
  countdown, 4 race, 2 demo race). Menus and the garage stay 4:3.
- **Force feedback**: the common code reads the same telemetry as USA; steering, slip, speed, revs, surface ids and the
  distance to the road centre were compared between the games with one steering script and agree. Two World fields were
  wrong: "bump" (+0x4C is a latched "big car hit" flag, now reported as 0: with it every loss of speed counted as a
  collision) and the wall hit (the hook sat on the sound of the camera view buttons; it now sits on the guard-rail
  contact of the player's car, not found in 1.3).
- A save that cannot be prepared or read no longer stops the start. Test switches that poke USA addresses leave World
  alone. Headless runs use a fixed clock (World seeds its random numbers from the real-time clock), so they repeat exactly.

- **Widescreen screens**: the selection screens stay 4:3 behind black bars, and so does the garage (the room is only as
  wide as the 4:3 picture), including the drive out of it, which is race mode already (found by the selectable cars' object
  ids 0x481..0x484 on the active list, `run_frame`). The race is wide.
- **Sky and sea in widescreen**: the backdrop is three 256-pixel tiles of a six-picture panorama placed by the heading, three
  more for the sea, and a plain box. Three tiles cover the arcade's 512 pixels wherever the row starts, not a wide picture:
  the part they missed kept an old picture (right edge in 21:9, depending on the heading). The routine has no room for
  more tiles (positions and picture table are followed by other data), so `MidVUnit::world_backdrop` continues the row:
  tiles before the first and after the third with the panorama's previous / next picture, the box made longer; it works
  for the rolled row as well. Hawaii and England, 21:9 and 16:9, whole races: covered in every picture.
- **Dots in the sky**: single dark blue pixels in the clouds (Hawaii) are wrong texels of the sky pictures in the ROM (the
  loader copies them as they are, they sit in different ROM byte lanes; MAME shows them at the same places).
  `MidVUnit::sky_cleanup` replaces a texel of a sky rectangle that is clearly darker than all eight neighbours by its
  left neighbour, once per picture. Setting `clean_sky` (launcher: Video), default on.
- **Blue lines across the road ("seams")**: a distant road is made of strips one pixel high and a hundred wide, slightly
  slanted; under the hardware's fill rule two of them can leave a row uncovered (CPU renderer: a line one pixel high, as
  on the board). The GPU shader's seam border only grew the first / last row and the row ends, which does nothing for
  a nearly horizontal slanted edge. It now also accepts a point covered by the row half a pixel above or below
  (`shader_src.h`, both GPU backends). 40 Hawaii frames at 2x: none left (before: in every frame looked at). GPU time at
  8x unchanged (2.5 ms per frame in both builds).
- **Cost of the emulation**: half of all instructions of a race picture were the main loop's wait for the page swap,
  which is also its sort: it bubble-sorts the object list and keeps passing over the sorted list until the vblank
  interrupt (2.4: 63E0..63FF). The hook skips the time slice once the list is sorted (identical game state), and above
  100 % sorts the list itself instead of by dozens of emulated passes. Main CPU per frame, headless, whole run: 400 %
  4.17 -> 2.54 ms, 100 % 1.60 -> 1.16 ms. The two plain wait loops are skipped as well.

- **Ground missing when the race starts** (every track; also in MAME, not on the cabinet). The car leaves the garage of
  the car selection for a fixed number of game pictures (51) but drives by the clock. The board's drawing hardware needs
  time for the garage's pictures (2,000 large polygons, 0.7 to 1 million pixels), and World's main loop waits for it:
  FIFO_STATUS, 980082h, "FIFO not empty" and "DMA is plotting" (named in VUNIT.EQU of the USA source; World 2.4:
  556B..5572). MAME answers "idle" always, and so did this program: garage pictures of two vblanks instead of three,
  the car only two thirds of the way to the road when the garage is taken away, and no ground under the camera for 24
  vblanks. `MidVUnit::blit_account` gives the drawing a time (pixels inside 512 x 400 times `world_draw_ns`, default
  50 ns, cruisn.ini `[game]`; 0 = as before) and reports the status during that drive. The car now goes through the door
  onto the road and the cut is seamless: Hawaii, Australia, Moscow in the window (4:3 and 21:9, 100 % and 400 %).
  Races and menus are not touched: with one time per pixel the heaviest race pictures (Hawaii, New York) would take
  three vblanks too, and whether the board does that is not known. Proof of the mechanism: `CPUDIV=3,2300,2700` (longer
  pictures by a slower CPU) closes the gap as well.
- **Rubber banding** (checked 4 October 2026, it was right): the table has ten racers of four words (acceleration, relativity, two ids; 2.4: ROM C10F48); the patch scales the ten relativity values by the setting and keeps their ratios (1.0, and 0.35 / 0.30 for two racers), as the USA patch does. The racer's init copies the value to +26h of its process, and World's power routine (2.4: 5185..51B9) is USA's GETPOWER word for word: correction by the distance to the player (0.1 / 0.2 to 0.4, plus up to 0.15 while the player leads) times relativity, plus 1. Measured in a Hawaii race for the nine opponents: 0 % -> power factor exactly 1.0 once the start's random boost (1.20 to 1.25, not part of the rubber band) has run out; 50 % 0.8 to 1.2; 100 % 0.6 to 1.4; 150 % 0.4 to 1.47. The table is found in all seven revisions. A new value applies from the next race. cruisn.ini accepts up to 300, where the factor can become negative (-0.17 measured): the launcher's steps end at 150.
- **Missing ground, second take (no slow pictures)**: the drive out of the garage is USA's MOVELOOP (2.4: 689D..68B3): it
  ends when the car is within 700 units of its starting place; a counter beside it removes the garage after 52 pictures
  regardless. On the board 52 garage pictures are 156 vblanks and the car needs about 130, so the counter never fires; with
  pictures of two vblanks it fired after 104. `world_garage_timeout` (rom_patches.cpp) sets the counter to 78 pictures, the
  same time. The picture cadence stays at two vblanks (the drawing-time model made the garage run at three, which the user
  saw as stutter); `world_draw_ns` is now 0 by default and remains as an option (it switches the patch off).
- **Smears at the horizon in the margins (Japan and other tracks without a sea)**: the sky ends at y = 166 there and only
  the landscape covers the rest; in the margins it does not everywhere, and what is not drawn keeps an old picture.
  `world_backdrop` now puts a strip with the tile's last texel row under every tile of an upright row.
- **Car hits felt weaker than in USA**: World uses the car's "spin" word (+4Ah) also as a timer after a knock (6..15,
  counted down, no rotation). The force feedback took that for a spin: aligning torque off and no sideways kick for the
  very hit. Telemetry now reports a spin only for the value 1 (the car really turns). Mean peak force in the 12 frames
  after a car hit, one autopilot race: 0.47 -> 0.57.
- **Both processors' programs are translated** (25 November 2026; both games): no interpreter in the game programs any
  more, `cpu_jit` is gone from cruisn.ini. See [RECOMPILATION.md](RECOMPILATION.md) (state, tests, what is next).
- **Stutter at the initials screen and at the next track** (GPU): see PERFORMANCE.md, "The polygon pass: shade only
  what is seen". Applies to both games (OpenGL); the shown picture is bit-identical to before.
- **Finish in wide** like USA, 4:3 from the open tour map on (`world_shown`, `hud_shown`).
- **Vulkan has the same GPU measures** (crop, outline, occluders), pictures bit-identical; see PERFORMANCE.md,
  "The same for Vulkan".
- **Systematic pass (4 October, evening)**: baseline of both games measured (PERFORMANCE.md, last chapter); the fast
  boot no longer feeds the GPU (Vulkan boot 1.78 -> 1.37 s); the rest documented, not changed.
- **"Choose transmission" garbled at a draw distance above 100 %** (title and both signs showed a wall texture; reported
  several times, never reproduced until the wheel was turned in the race selection). Cause: with a longer draw distance
  the CPU clock is raised (x3 at 400 %), and for World that applied to the whole run. The game begins to load the chosen
  track's textures in the background as soon as the race is picked; at three times the clock it got so far during the
  transmission screen that it wrote over that screen's own sheet (strip rows 14654..). Only with a race other than the
  ones at the ends of the wheel's travel - which is why every scripted run, with the wheel at rest, was right. The clock
  is now raised only while a race scene is on (modes 4, 2, 5), not in the selection screens (`MidVUnit::update_clock`).
  Checked: seven wheel positions at 400 %, all with the right sheet (before: four of seven wrong); the user's own export
  of that session contains the wrong sheet with the same hash the test produced.
- **HUD panels with modern shadows** (6 October; both games). The boxes behind the elapsed time and the course map are
  dithered (a checkerboard of black) like the shadows; with `shadows = modern` they now go through the shadow pass and
  darken evenly, with the shadows' strength and softness. `original` keeps the checkerboard, `off` too (they are not
  shadows). OpenGL and Vulkan pixel-identical.
- **Dark dots in the air beside a car's wing mirror** (reported 6 October; with and without a texture pack, on the
  cabinet's picture too). The mirror's polygon reads a rectangle of the car's sheet that catches the edge of the parts
  next to it. `clean_cutouts` (`[video]`, launcher: Video, on by default; GPU backends): for a keyed polygon of a car
  the solid texels of its rectangle are grouped, groups of less than a twelfth of the largest are taken as not its
  own, and the polygon is drawn only inside the box around the others (`MidVUnit::cutout_clip`; the box travels in the
  high halves of `GpuQuad::flags` and `pixdata`). Removes the dots that stand clear of the mirror (19 pixels of a 4x
  picture of the Venom). OPEN: dots right at the mirror's outline lie inside that box and stay; they would need a mask
  per texel. USA's first race: no pixel changed. Off: the picture as before, pixel for pixel.
- **Option "Sort car parts by depth"** (`car_depth` in `[video]`, launcher: Video; off by default; both games; GPU
  backends only; 6 October). The games paint a car as one polygon list in a fixed order - far wheels, body, near wheels -
  so a wheel shows over the body when the car rolls on a kerb or spins. That is the cabinet's behaviour (the user's photo
  of a cabinet shows it; the back-face test and the polygon list were checked: nothing is missing), a few pixels wide
  there and a wide band at 8x. With the option the parts of one car hide each other by the depth the game computes
  itself: when a polygon arrives, the object loop's registers still point at its four entries in the projected point
  list (x, y, z each); if those are the polygon's corners and the object's class is a car (100h / 200h), their z is its
  depth (`MidVUnit::car_quad_z`). Such polygons are drawn per car with a depth test of their own
  (`IVideoBackend::draw_depth`: the page's depth buffer is emptied in the car's rectangle, used, emptied again; a
  fragment shader without early tests, so that see-through texels write no depth). Keyed polygons are taken 30 units
  nearer: the number plate lies 9 units inside the bumper and relied on being painted later. Between objects the
  painter's order stays. Not covered: polygons that pass the game's near clipper (a car right at the camera).
  7 October: the user's "number plates missing" - the blue coupé's plate (an opaque picture a few units inside the
  rear face, painted eighteen polygons after it) got no shift and was lost; the Venom's and the Humvee's were fine.
  Now every polygon also lies one unit nearer than the one before it (the drawing order itself as a little depth; a car
  of ninety polygons spans ninety units, still less than a wheel's distance from the body). Checked: the three cars
  with and without the option, USA's first race.
  15 December: the user's "KING" plate showing only "KI" (World, blue coupé; it reads "KIND", with or without a
  texture pack, only with `car_depth`). The plate lies 12 units inside the rear face, and the face's right half is the
  polygon only four places before it. Now each polygon is tested against every earlier one whose screen box overlaps
  it, at a 5 x 5 grid of points over it; only points strictly inside the earlier quad count. If, at all such points, it
  lies less than 60 units behind the earlier one's plane as that plane was before any label lift, it is a label on that
  polygon and is lifted to 3 units in front of the earlier one's plane as it is now (lifted labels on labels follow;
  planes in 1/z, refitted after every lift; `MidVUnit::car_planes`). The original paints the later polygon over the
  earlier one anyway; a wheel lies 180 to 300 units behind the body and is not touched. Earlier tries that extrapolated
  planes to the corners lifted whole faces through shared edges and left a stripe or some frames hidden. Checked: the
  plate in 72 frames over two starts (all full), USA and World spins (`--swerve`, no wheel through a body), Off Road's
  truck at the start.
- **A black block around the trophy girl at the first place** (reported 7 October; World, with a texture pack). The
  export never saw her frames drawn with the key (no export run came first), so their pictures were written opaque, and
  drawn with the key over the race scene the black surround came with them - in the frames whose picture was opaque,
  the others were fine. The pack now flags such pictures and the game keys them by the original's texels (TEXTURES.md,
  "Pictures the export never saw with the key"); both packs rebuilt. Found with the place forced to 1 (see Tools).
  Checked: World (Venom, Germany, 40 pictures off / on at 8x with the pack), USA's first race, OpenGL and Vulkan
  pixel-identical with the option on and off.
- **Cruis'n USA's sky** (6 October). The same kind of panorama as World's (INFIN.ASM: six pictures sky1..sky6, strip rows
  854 + j * 256, twelve drawn side by side). Two things:
  - *Grey smear in the widescreen margin* (with or without a texture pack): where the row of points wraps round, the game
    draws one sky picture backwards, from x = 1564 to x = 284, stretched over five others. On the cabinet that lies
    beyond the right edge; in the margin it covered the sky. With a margin such a picture (a sky picture more than 400
    pixels wide) is not drawn (`MidVUnit::dma_trigger`, USA and widescreen only). Checked: 24 pictures of the first race
    in 21:9.
  - *Seams in the pack*: `sky_seams.py --base 854`; step across a seam 3.1 -> 1.4 of 255 (1.1 inside a picture).
- **Sky seams in a texture pack** (6 October). World's sky is one panorama of six pictures for all 14 tracks (the same
  texels, a palette per track; strip rows 1221 + j * 256), drawn side by side; in the strip they lie below each other,
  so the upscaler saw each alone and the seams showed. `tools/texpack/sky_seams.py` upscales every page again with 48
  texels of its real left and right neighbour: the step across a seam went from 7.0 to 1.6 of 255 (1.5 between two
  columns inside a picture). Run it after `upscale.py`, before `mkpack.py`.
- **Force feedback: length of the one-off effects** (6 October; both games). Impact kick, kerb tug, bumps, collisions,
  roadside objects and landing have a length in milliseconds beside their strength (launcher: Force feedback; ini:
  `impact_ms` ... `landing_ms` in `[ffb_modern]`): the time until the effect has faded to a tenth. The defaults (290,
  255, 190, 190, 190, 330) are the lengths the effects had, so nothing changes until a value is changed. Continuous
  effects (aligning torque, surface, engine, spin) have none.
- **Launcher**: the fifteen "custom pricing" adjustments are no longer listed for Cruis'n World.
- Open: two small rectangles (strip rows 14640..14651, palette 3700h) are drawn with texels no exported picture has; not
  yet identified. `--repl-miss` (game) / `REPLMISS=1` (headless) list such rectangles on stderr.
- **ROM check** (6 October; both games). Every ROM file that is loaded is compared with the CRC-32 and size of the chosen
  version's (`src/machine/rom_crcs.h`, 100 entries from complete merged MAME sets: program ROMs u10..u13 per version,
  graphics and sound ROMs per game). A set that holds another version's program ROMs, or another game's, is refused
  with a message that names the version it is ("this ROM set does not hold version world-2.4: ... it is the ROM of
  version world-2.5"). Checked: all 14 versions from the merged sets load; a split parent, a split clone, a clone zip
  with another version's ROMs under its names, World's set as USA.
- **Sky back to the original after the garage, with a texture pack** (6 October). The sky clean-up (`clean_sky`, on by
  default) changes a sky picture's texels when a race view first shows it; a pack's picture is chosen by its texels, and
  the pack was made from an export without the clean-up. The export is now also run with it (`CLEANSKY=1`), the pack
  holds both states (15 more pictures), and the clean-up does all pictures of the panorama at once (an exported picture
  can span two of them; cleaned one by one, the mixed state matched neither). Headless with the clean-up on: all 14
  tracks 100 %; on the GPU: England in 21:9.
- **Texture packs: everything replaced** (5 October, evening). The replacement is chosen by the texels alone and the
  palette in use is applied as a per-texel colour difference on the HD picture (tachometer, engines, fades, car colours
  animate as the original); the atlas is laid out like the strip, with a 4-texel tolerance at the pictures' edges; the
  export writes a picture that never rests after 10 seconds (the tunnel). Both games exported again from scratch.
  Headless: all 14 World tracks 100.0 % of the textured polygons replaced, USA 99.99 %. See `TEXTURES.md`.
- **Option "Full detail at any distance"** (`no_lod` in `[video]`, launcher: Video; off by default; both games;
  5 October). World has three switches by distance, all in the object loop: the cars' cruder models beyond 10000 and
  15000 (2.4: 94..9B), the rigid reading of a far car (4B9), and - what one sees - a cruder polygon list for the road's
  pieces and the scenery beyond a distance set per track (15000 or 20000; 62C): the far road is a plain dark surface
  until it comes near. The option removes all three (`no_lod` / `world_no_lod` in rom_patches.cpp). Keeping only the
  cars' full model without the second change gives a striped band across the sky: the full model read as a rigid one
  (that is what the old note "forcing the nearest LOD made distant objects read beyond their model" had seen).
  USA has only the cars' models (8000 / 15000), already switched off from a draw distance of 200 % on.
  Cost in World: 76 -> 126 polygons per logged picture on Hawaii's first stretch. Checked: all 14 World tracks 9000
  frames at 400 % with the JIT, no reset; pictures of Hawaii, England, Japan; USA's first race.
- **"Choose transmission" garbled, second cause** (5 October; Germany, England, France, Italy, at any draw distance and
  with or without a texture pack). The clock rule of the entry below was only half of it: these four tracks have so many
  textures that the end of their set lies on the selection screens' sheet (strip rows 14654 to about 14800: the title
  and the top of both signs), and the game loads the track in the background from the moment the race is picked: 185
  vblanks later the sheet was overwritten, at the normal clock. Counting the board's drawing time in the menus moves that
  to 380 to 475 vblanks, still inside the screen's ten seconds; whether the board shows it is not known. While the selection
  is on (mode 3), a word of the strip that was written since the selection began is no longer overwritten: the second
  write is held and done when the selection ends, before the track is drawn (`MidVUnit::sel_hold`; `NOSELHOLD=1` in the
  headless program switches it off). Checked: eleven wheel positions (all races reachable by the wheel) through the full
  countdown, the garage and the start of the race, at 400 %; Germany in the game with the pack on the GPU.
- **Texture packs in BC7** (5 October). `replace/pack.ctp`, built by `tools/texpack/mkpack.py`: a quarter of the graphics memory
  (World 3.1 GB -> 784 MB, USA 1.2 GB -> 288 MB), half the disk space, no decoding. Both games are exported whole and
  upscaled 4x (World 808 pictures, USA 423). With a pack the car's shadow was missing (fixed). See `TEXTURES.md`.
- **Texture packs: atlas, a folder per game** (5 October). Replacement pictures share layers instead of taking one
  each: a full 4x pack loads (416 pictures: 19 layers, 1.2 GB; before, 64 pictures). `texture_pack_mb` limits the memory,
  a larger pack is loaded at half its scale. Export and packs live in `textures/usa/...` and `textures/world/...`; the
  old `textures/dump` and `textures/replace` are not read. OpenGL and Vulkan give the same picture, pixel for pixel.
  See `TEXTURES.md`.
- **Texture export rebuilt**: one file per picture (its own size, its palette), `pictures.txt` says where it sits, and
  the replacement is chosen by place and palette; both games. See docs/TEXTURES.md.

## Cruis'n USA at 400 %: where the time goes (not changed)

Track 1, 400 %: 1.89 million instructions per picture (100 %: 0.73 million), 4.0 ms of host time per frame (100 %: 2.0).
By address: display routine 0x100..0x1FF 29 %, polygon output 0x500..0x5FF 23 %, ZSORT 0x7100.. 11 %, collision 0x2100.. 9 %.
That is real work of the game, not waiting. What could be done, in order of effort: sort the object list on the host as
World does above 100 % (about a tenth); a faster interpreter dispatch (PERFORMANCE.md, third pass: 36 % of the
interpreter's time is dispatch); the display routine in native code (half of everything, a project of its own).

## Defaults changed (26 November 2026)

- Free play is on by default (cell 26 of the CMOS template, and a save without a setting of the launcher's Game page
  follows): `default_world_nvram.h`, `nvram_manager.cpp`.
- All games: the force feedback's direction is the other way round by default; "Invert direction" stays unticked and
  turns it back (`controls.cpp`). A configuration that had the box ticked to correct the old default has to untick it.
- All games: the texture export options are off by default (`export_variants` was on).

## Known problems

| Problem | What is known |
| --- | --- |
| Pictures in between: the wheels of every car stepped 30 times a second under a body that moved 60 times | Done 30 November 2026: the tween took the wheels' loop (580) wrongly - four points a run, the 1/z table in AR0 (GRAPHICS.md, "Reported on 30 November 2026, morning"). |
| Landscape cut off in the widescreen margins | Hills end with a vertical edge 80 to 110 pixels left of the 4:3 picture (Japan); sub-objects of the terrain are rejected there. The object rejection hook adds the margin for one routine only. |
| Stutter when the initials roller comes down and when the next tour stage starts | Found in a `--perf` recording of the user (fullscreen, 8x, 21:9): the polygon pass took 20 to 23 ms there. The graphics card clocks down at our small load, and these scenes shaded several pages of hidden and unseen pixels. The OpenGL backend now shades only what is seen (PERFORMANCE.md, last chapter): initials and logo at most 8 ms in the test run. Still up to 20 ms: the first pictures of the countdown over the new track. To be confirmed by the user. |
| Hawaii, the tunnel under the sea, with a long draw distance | Done 29 November 2026: the added look-ahead ends where the game switches between the world above the water and the one below, and the wide picture's strip of ground below the backdrop is not laid under water (WORLD_DISTANCE.md, last section). Checked on 2.4 by pictures; the patterns are found in all seven versions, but only 2.4 was looked at. |
| The sky moved in whole arcade pixels | Done 29 November 2026, part of "Exact polygon corners" (GRAPHICS.md, "The sky between its whole pixels"). With the camera rolled each corner's own fraction, up to half a pixel, is not followed. |
| Wide picture: a car taken for the ground | The strip laid below the sky takes the largest coloured polygon low beside the road as the ground's texture; where nothing coloured is beside the road a car alongside can win after half a second (seen in Hawaii's tunnel, where the strip is now off). Not looked for on other tracks. |
| A dark dot in Hawaii's sky | One texel at game x = 336 in a frame at 8x although the sky clean-up is on; not looked into. |
| World: wide / 4:3 changes | Wide in mode 4 with the countdown or race flag, in demo races, and at the finish (mode 5, flag 2) as long as the race scene is drawn, as in USA; 4:3 once the tour map is open (the game then draws the map alone; the sign is the backdrop routine, `m_bd_frame`). The HUD stays at the edges through the finish. The result texts slide in from the page edges while the map unfolds and stand in the map afterwards. |
| Texture packs | One file per game (`pack.ctp`, BC7, with mipmaps since 6 October; sampled trilinear with the 16x anisotropic filter). Graphics memory at 4x: World 651 MB, USA 291 MB. Open: a few rectangles no exported picture covers (World 2, USA 6, Hawaii 6); dots right at the outline of a wing mirror; OpenGL and Vulkan differ slightly where a pack's texture is shown smaller. See docs/TEXTURES.md. |
| World 1.3 | Offered in the launcher since 18 December 2026 (the user), with its module `world-1.3.dll` (in `CRUISN_MODULES`). Checked headless with the module: 30,000 frames, coins, races through several tracks at 400 % draw distance and 21:9 margin, attract in between, no stop. Still: no attract text fix (its pattern is not in 1.3; the attract ran clean), no wall hit hook for the force feedback (patterns differ). |
| Backgrounds at 21:9 and 400 % (user report 7 October; whole tour looked through at 2x, a picture every 300 frames) | FIXED: the band of vertical stripes below the sky in the margins (the sky tile's last texel row stretched downwards; now one plain box per tile in the mean colour of that row over the panorama, `world_backdrop`). CHANGED: the object test keeps objects 608 px beyond the margin (ground pieces whose sphere is smaller than the piece; +3 % polygons in Japan; in the pictures compared it changed one corner only, so most missing ground has another cause). FIXED (7 October, evening): the vertical line in the sky where two panorama pictures meet - the artwork itself does not fit at two of the six joints (a cloud simply ends). Without a pack `MidVUnit::sky_join` levels the texels at the joints (part of `clean_sky`); for a pack `sky_seams.py` levels the pages before upscaling (TEXTURES.md). Checked on Japan at 21:9, both ways; with the pack a hairline remains at 3x magnification. FIXED (7 October, night): ground and hills ending with a straight edge in the LEFT margin (Italy, Germany, Japan). The polygon clipper, which cuts every polygon wider or taller than 2,047 px (the ground near the camera), drops a polygon and each piece whose corners are all left of x = 0 - the sign bit, where the right edge is a constant that was already moved by the margin. A hook at the two branches takes the flag back unless all corners are left of the margin too (`clipl_pc`, found by pattern). Checked: Italy (the wedge is gone in the two pictures that had it), Germany and Japan looked through. This is also the old "Landscape cut off in the widescreen margins" entry. OPEN: China - behind the wall the hills end left and right of the 4:3 picture; the object log shows nothing rejected there, so it looks like the end of the track's scenery, not proven; a dark square behind the flag girl at the race start (the game draws that picture dithered and unkeyed - the software renderer shows a dark box too; with modern shadows it becomes an even dark square. Whether the cabinet shows it is not known). |
| "The place number flickers black after the initials" (reported 7 October) | Not reproduced. Looked at, frame by frame at 2x with the user's settings and the place forced to 1: the result map before the initials (the "1st" slides in and stands), the map after them, the roller; `WIDELOG` shows no wide / 4:3 change in those phases (mode 5 flags 2 -> 2002 -> 2000, mode 7, mode 5 flags 0, mode 3). Needs: which screen, 8x fullscreen or windowed, with or without the pack. |

## Tools (headless, World 2.4 unless noted)

`cruisn_headless --rom crusnwld.zip --ver world-2.4 --frames N` with `DEFAULT_NV=1`. Coins at 1500-1590 and start every
200 frames from 1700 reach a race at about frame 2470. `AUTOPILOT=1` drives; `WORLDTRACK=<0..13>` picks the track
(Germany, England, France, Italy, Florida, Moscow, China, Mexico, Japan, New York, Hawaii, Egypt, Africa, Australia).

- `DD=<percent>`, `WM=<margin px>` (192 = 21:9), `NORASTER=1` (fast: no pictures), `ROMPATCH_LOG=1`, `WORLDHOOK_LOG=1`
- `SHOTEVERY` / `SHOTFROM` / `SHOTDIR` (short directory names: long paths fail silently)
- `WORLDROAD=<frame>` road streamer per frame (piece, contact pieces, loaded range); `TLOG=<every>[,<from>]` everything
  the force feedback reads and its output (works for USA too: compare the games)
- `PEEKLOG=<every>,<hex>,...` RAM words, ROM from C00000; `CALLWATCH=<pc>` registers at an address
- `PIXWHY=<x>,<y>,<frame>` which polygon, texel and palette colour make a pixel; `TEXWHY=<hex texel>` who writes a byte
  of the texture RAM; `WORLDOBJ=<frame>,...` object ids on the active list and whether the view counts as wide
  (`WM=192 WMPAGE=1`); `RECTLOG=<frame>` the wide textured quads of two frames with the code address; `CPUDIV=<n>,<from>,<to>` the main CPU n times slower in those frames; `BLITNS=<ns>` the drawing time per pixel (off in the headless tool unless given); `BLITLOG=<frame>` pixels and polygons per frame; `CPUDIV=<n>,<from>,<to>` the main CPU n times slower in those frames; `BLITNS=<ns>` the drawing time per pixel (off in the headless tool unless given), `BLITLOG=<frame>` pixels and polygons per frame; `CLEANSKY=1`; `CPUTIME=1` host time of the emulation; `NOIDLESKIP=1` without the wait hooks
- the profiling build (`build_prof`, `PCPROF=<prefix>`) works for World: instructions per picture and by address
- with `SPWATCH=1`: `MEMWATCH=<hex>[,<frame>]` (+ `MEMWATCH_DUMP=<n>`) who writes a word, `STEPLOG=<lo>,<hi>,<frame>`
  single steps, `VECWATCH_N=<n>` changes of the interrupt vectors
- GUI: `"Cruis'n World.exe" --autoplay --shot f.png --shot-frames A --shot-seq N --shot-step S` saves the internal picture
  (the whole wide page, without the 4:3 mask of the menus - the margins there are stale, the player sees black bars);
  `--autopilot --track <0..13>` drives a chosen track (2.4); `--press name@frame+dur` (coin, start, test, view1..3,
  radio; the headless grammar, frames of the autoplay) and `--menu-wheel <0..255>` choose the car (view1 / view2 held
  from 480 for 900 frames = the other sets, view3 presses from 600 = the colour); `--poke EBC0=1,D03A=1,1F006=1
  --poke-from 3000` forces the first place (World 2.4: the words that hold the player's place, 1-based; found with
  WORDFIND) - the trophy girl, the tour going on without a continue. `WIDELOG=<frame>` (environment; headless too) a
  line per picture: mode, flags, backdrop age, `world_shown`, the quads of the 2D routine and those covering the whole
  4:3 picture. `CARZLOG=1` with `--shot` and `--car-depth`: every polygon of every car in the next three pictures with
  flags, texture window and the corners' depth. Headless: `WORDFIND=f1:v1,f2:v2,...` (hex values) the RAM words that
  hold those values after those frames - to find a game variable from what the HUD shows.
- MAME only as a second opinion (`mame -video none -autoboot_script x.lua`); the cabinet is the reference.

- `REALCLOCK=1`: the host's time instead of the fixed one (the game seeds its random numbers from the clock; the game
  itself always runs this way). `--axis w@<frame>=<0..255>` turns the wheel: needed to pick another race than the default.
- `EXPORT=<folder>` (+ `EXPORTVAR=1`): the texture export without a GPU, at full speed; the files and `pictures.txt` are
  the game's.

## Next

1. User test of the current build: transmission selection, ground lines, widescreen in menus and garage, wheel feel.
2. HUD placement details in widescreen (flag girl, results screens), 16:9 check on all screens.
3. Recompilation: done for both processors, 100 % of the executed instructions (RECOMPILATION.md). Next of this kind
   is listed there: the sound CPU's memory access and arithmetic written out, ADDF / SUBF.
4. Replace the gear-display hacks; World 1.3 patterns.

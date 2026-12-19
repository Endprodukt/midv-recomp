# California Speed (Atari Games / Midway, 1998) in MidV Recomp

The Seattle board after MAME's `seattle.cpp` (src/machine/seattle.*): QED R5000 at 150 MHz (src/cpu/mips3/), Galileo
GT64010, the IDE disk from MAME's CHD (src/machine/chd_reader.*, pci_ide.*), 3dfx Voodoo 1 (src/video/voodoo/, MAME's
rasterizer ported), DCS2 sound on the ADSP-2115 (src/audio/dcs2.*), the I/O ASIC and the widget board. MAME-exact: the
same scheduler (src/emu/mame_sched.h); boot, loading and the attract mode give MAME's pictures and the same sound and
disk traffic.

ROMs: MAME's `calspeed.zip` (2.1a) in the ROM folder and its hard disk `calspeed/calspeed.chd` beside it, as MAME keeps
them (`calspeed_chd_path`, settings.h).

## Programs and integration (17 December 2026)

- `California Speed.exe`: a starter like the other games' (`--app calspeed`), icon `assets/calspeed.ico`.
- The launcher: "Play California Speed", the game selector, ROM rows with the CHD, DIP switches (boot ROM test 0x0040,
  Obsidian manufacturing test 0x0010), bezel, texture replacement switch, force feedback strength. The launcher's
  pictures (`calspeed-logo.png`, `calspeed-splash.png`, the icon) are made from the game's own attract title by
  `tools/make_calspeed_art.py` (placeholders until there is a marquee).
- The game program: `calspeed_run` (src/main_seattle_win.cpp). Window and window modes, the pace by the Voodoo's
  refresh (60.39 Hz), sound, controls, outputs (lamp0..7, WHEEL MOTOR; game name `calspeed`), the pause menu, F12
  screenshots, the fast power-up ("hide the power-up tests": the board's tests run at full speed behind the loading
  picture until the first picture with colour), test switches as Exotica's (`--shot`, `--shot-frames`, `--shot-every`,
  `--frames`, `--inputs`, `--nvram`, `--hidden`, `--pause-at/-do/-shot`).
- The save: the folder `nvram/calspeed_2_1a` - `nvram` (the CMOS), `ioasic` (the PIC's memory) and `disk.dif` (the
  sectors the game wrote to its disk; MAME writes them into a diff CHD).
- RecompLauncher: input `calspeed`, game `calspeed` (`--play calspeed --rom {input:calspeed}`).

Inputs as MAME's calspeed: SYSTEM coin 1 0x01, coin 2 0x02, start 0x04, test 0x10, service 0x40, volume down 0x800 /
up 0x1000; IN1 radio 0x02, views 1-3 0x10/0x20/0x40, the gear in bits 12-15; AN0 the wheel (0x10..0xf0), AN1 gas, AN2
brake. A game costs three credits on the factory settings.

The MIPS program runs from `modules/calspeed-2.1a.dll`, static and strict (`mips3_recomp_attach`, tools/recomp/README.md):
6000 frames with coin-up, track and car selection and a race: 0 blocks missing, 0 instructions interpreted (89 s wall,
the interpreter 154 s). The PC version's changes are PC hooks (`Mips3::add_pc_hook`) at the entries of the game's
functions, the same with the module and the interpreter.

Checked headless (`--hidden`, an ini with `[ffb] enabled = false`): the attract mode as in calspeed_headless; three
coins, start, track and car selection and a race with gas, steering and brake (frames 1900..6000).

## The game's code (2.1a, found in RAM after loading)

- **Projection** `0x80024A10` (`set_projection`): f12 the horizontal slope (tan of half the field of view, 1.0: 90
  degrees), f14 near, a2 far (float bits), a3 the x offset, 16(sp) the y offset, 20(sp) the width (512), 24(sp) the
  height (384). It writes the block at `0x806DD538`: +0 x slope, +4 y slope (0.75), +8 / +C 1/(slope^2+1) for x / y,
  +10 near (-1), +14 far (-524288), +18 / +1C scale x / y (256), +20 / +24 centre x / y (256, 192). The game calls it
  at the start of every 3D picture.
- **Vertex transform and screen test** `0x8004E344` (the object loop) and `0x8004E5xx`: view-space x, y, z (z negative
  into the screen), outcodes against x slope * z, y slope * z, near and far; screen x = -x / z * scale x + centre x,
  snapped by adding and subtracting 1048576. Polygons are clipped by the game; the Voodoo's clip rectangle is 0..512.
- **Widescreen** (to be wired in as a PC hook, mips3): at the entry of `set_projection` multiply f12 and the width at
  20(sp) by A = (shown aspect) / (4/3) and take (A - 1) * width / 2 from the x offset (a3). Scale, centre and the
  vertical slope stay as they were; the game then sends x from 256 - 256 A to 256 + 256 A. Tried in a test tool (16:9,
  A = 4/3): triangles from -85.3 to 597.4, the game runs on. The GPU renderer draws the margins.
- **Objects**: `draw_object` `0x8004EF44` (a0 the object - a "Polyset" node of the scene, a1 its position) sets the
  current object (`0x806DD4F0`: +0x70 the number of points, +0x7C the number of polygon lists, +0x80 the lists, 12 bytes
  each) and asks `0x8004C4C8` whether it is seen: its bounding sphere (radius at +0x34) against the view's planes
  (`0x80052754`), which take the slopes and 1/(slope^2+1) of the projection block - so the widescreen change widens this
  test too - and the near and far planes (far -524288). No distance limit was found: what is drawn is what the track
  has loaded. Doubling the float constants the code loads by absolute address (129090, 13771, 7950, 3421) changed
  nothing measurable. A draw distance setting has nothing to lengthen unless the track's loading is found.
- **The cars' level of detail**: `draw_car` `0x8004F214` (a0 the car's record): up to four levels at +0x40 + 0x40 i
  (+0 the body, +4 / +8 two more models), the level's distance at +0x7C + 0x40 i (the player's car 165, 246, 301, 3000;
  the others about 196..554 and 4300). It takes the first level whose distance lies beyond the car's depth (+0x1A0);
  read from each car's file at loading (`0x80023D9C`, "Too Many LOD Levels In Car"). `Seattle::hook_draw_car` makes the
  first level's distance endless while `no_lod` is on and gives the game's own back when it is off.
- **The car** (force feedback, src/machine/seattle_telemetry.cpp): the pointer at `0x80491740` (0x804B0A80), the race
  flag `0x806E3EF4` (`SeattleTelemetry::kRaceFlag`: 1 from the start lights to the race's end, 0 in the attract
  mode and its demo races, the menus and the car and transmission selection; `0x800FA528`, used until 18 Dec 2026,
  stayed 0 in every race, so the Modern force feedback, the HUD spread and the overclock never came on); the record's layout is written at the top of seattle_telemetry.cpp. Checked on a drive: speed
  against the dashboard (180 mph at frame 3700), steering left raises the heading, right lowers it, sand (kind 0x08)
  and grass (0x02) beside the road, a spin and three knocks.

## The GPU renderer (src/video/voodoo_gpu.*, 17 December 2026)

`VoodooGpu` is the Voodoo's draw sink (src/video/voodoo/voodoo_sink.h): MAME's rasterizer still draws the frame buffer
(the game and the comparisons with MAME see the same machine), and every triangle, fastfill and LFB write is drawn
again by the video backend (OpenGL and Vulkan, `voodoo_*` in video_backend.h) at the internal resolution, on pages of
its own: one per colour buffer, one depth buffer. `kVoodooFrag` (shader_src.h) is MAME's pixel pipeline per pixel: the
planes from vertex A as the rasterizer iterates them, the TMUs' memory as a texture (every format, the palette and NCC
lookups, point and bilinear filtering, the LOD, the texture combine), the colour combine, chroma key, alpha mask and
alpha test, the depth (Z or W, the bias), the fog table, the blend; the depth test and the write masks are the
GPU's. The CPU's LFB pixels are put on the page from the frame buffer in drawing order, and the picture goes through
the Voodoo's gamma table (`clutData`) as MAME's screen update does it.

- Use: `vgpu.set_margin(m); vgpu.texrepl.configure(cfg); vgpu.attach(backend); vgpu.texrepl.load(backend);
  voodoo.set_draw_sink(&vgpu);` then at each frame's end `vgpu.latch(voodoo, w, h)` before `backend->present`. Above
  1x the bilinear filter takes all 8 bits of its fractions and the LOD the finer pixels'.
- Widescreen: triangles over the whole 4:3 picture without depth test (backdrops) and the clip rectangle when it is the
  whole screen reach over the margins; what the game sends beyond 0..512 (the `set_projection` hook above) is drawn
  there. `set_hud_spread` / `set_hud_shown`: the 2D pieces in the outer thirds move out while the game program says a
  race's HUD is up.
- Textures: export to `textures/calspeed/dump` (`tex_<hash>.png` of LOD 0 as the rasterizer decodes it, the hash of the
  texels, format, size and the palette or NCC table, written once unchanged for 30 frames; `pictures.txt` lists place,
  format and size), replacement from `textures/calspeed/replace` (any size, own mipmaps; the texture's own texels keep
  the chroma key).
- Test: `calspeed_headless --gpu S [--gpu-margin M] [--gpu-backend gl|vk] [--gpu-dump DIR] [--gpu-replace DIR]` in a
  window that is never shown; each shot writes `csgpu_<frame>.png` and the difference to the machine's picture. At 1x,
  every 300th frame of 0..5400 (boot, attract, race, high scores): mean difference 0.0..2.3 of 255, at most 0.01 % of
  the pixels more than 24 apart, OpenGL and Vulkan alike. 2x / 4x: sharper edges and textures, 2D text and HUD in place.
- Blend (17 Dec): the shader blends as MAME's `alpha_blend`, reading the page from a copy made before each blended
  draw (`GpuVoodooBatch::dst_*`; VoodooGpu starts a new batch when a blended triangle's box overlaps the batch's, so
  stacked layers see each other): the destination as RGB565, the alpha dither subtraction, the (a + 1) / 256 steps,
  the result dithered to RGB565 (4x4 / 2x2, per arcade pixel, so the same at any scale). This is the violet, grainy
  dust and tyre trails; at frame 4500 of the test race the dust area (x 180-215, y 315-335) differs from the CPU
  picture by 0.29 of 255 on average (10.3 before), OpenGL and Vulkan alike.
- Not as the Voodoo (with no_dither off): no dithering of what is drawn without the blend (the GPU keeps 8 bits a channel there; the
  destination is read back as the nearest RGB565), the stipple's rotation by column, depth
  compared with `zaColor` (`depth_source_compare`) not done, LFB writes of depth not drawn, a fastfill clears colour and
  alpha together in Vulkan.

## The game program's enhancements (17 December 2026, checked headless)

- GPU renderer (OpenGL, Vulkan) in `calspeed_run`: internal resolution and supersampling as the other games, the
  margins of 16:9 / 21:9 with "real widescreen" (`wide_margin_for`: 86 / 192 columns, the game's projection widened by
  `Seattle::set_wide_columns`), HUD spread while the race flag (0x806E3EF4) is 1, texture export / replacement under
  textures/calspeed, bezel, the options menu over the game (OpenGL) or in its window (Vulkan, CPU). Checked: 16:9 and
  21:9 races (the world fills the margins), 182 textures exported, the pause menu.
- Black margins for 4:3 pictures (18 Dec 2026, the user): in 16:9 / 21:9 the title, the high scores, the logos, the
  menus and the boot and service screens (pictures the CPU writes, LFB) kept the last 3D picture's sides or the grey of
  the game's fill in the margins. A shown page with no triangle in the margins since its last fill over the whole width
  or its last 2D picture over the screen (`VoodooGpu::latch`, `m_margin_drawn`) has its margins made black after the
  gamma table (`voodoo_latch` black_margin, in the latch shader of OpenGL and Vulkan): the game's own black is a dark
  grey (28) through that table, in MAME too.
- No LOD (`[video] no_lod`, `--no-lod 0|1`, `--no-lod-from <frame>` for tests): every car at its first model and at
  any distance (past the last level the game drew none). More cars and detail cost the board's CPU more than its frame
  (40 % fewer pictures at the board's clock): `Seattle::auto_overclock` gives the MIPS twice its instructions while a
  race runs with a change on (`Mips3::overclock_q4`: each block's cycles partly back to the slice; 1.5 times was enough).
  With the change on the game's timing shifts a little (the chip has more to draw), as any extra drawing would.
- Speed (race, 16:9 2x, no_lod, overclock): the machine 8.9 ms a frame (was 19 ms). Found with a sampling profiler:
  - the GPU renderer compared the whole 4 MB of texture memory at every texture upload (60 % of the time): the device
    now says which rows a write lands in (`voodoo_draw_sink::texture_written`), only those are compared;
  - the board's own rasteriser draws nothing once the game runs with the GPU renderer
    (`voodoo1_device::set_software_raster`, pixels still counted for the chip's timing; the power-up's self test reads
    its pictures back, so it draws until the game's first picture with colour). 4500 frames: pictures identical.
- 4x / 8x at 21:9 (race): 9.2 / 14.8 ms a frame unpaced, of it the present (GPU) about 1 / 6 ms.
- The blended dust and tyre trails: the shader blends as MAME does, in RGB565 with the dither (see the GPU section).
- Smooth colours (`[video] no_dither`, Modern on, Original off; launcher "Corrections to the original picture";
  `--no-dither 0|1` for tests; GPU only): the blend at 8 bits a channel (no RGB565, no dither subtraction, no dither
  of the result) and the LOD's dither replaced by its mean (120); triangle word 62 bit 0, `VoodooGpu::set_smooth`.
  Measured at 4x in a race: the dot pattern on blended surfaces (the car's grilles, dust) gone, the 16x16 block
  averages 0.2 / 255 from the dithered picture; Vulkan and OpenGL identical.
- The sound program (DCS2's ADSP-2115) static and strict from the same module since 17 Dec evening (the recompiler
  writes `p_dcs_*.cpp` as for Exotica; `Seattle::dcs()`; recomp.log's end line counts its blocks). Checked:
  calspeed_headless interpreted against `RECOMP_DLL=... STATIC=2`, 3600 frames into a race, frame and RAM hashes
  identical; 6000 frames in the game program: 20693 blocks from the module, none translated or interpreted.
- Calibration: the game calibrates at every power-up ("PRESS GAS / BRAKE TO CALIBRATE", "TESTING STEERING WHEEL",
  hidden behind the loading picture) and keeps nothing of it: a fresh save with and without the pedals pressed in
  that time gave identical CMOS and PIC files and the same speed at half throttle. The wheel stands at the centre
  during it (no input is read then) and the force feedback starts after it. Nothing to add.

- Widescreen fixes (17 Dec, late; the user: "HUD zur Seite", "Striche am Boden", "Schnittkanten auf der Map"):
  - HUD spread: the game draws its HUD with the depth test on and "always" (fbzMode 0x0B07F9), its world with "less";
    only those triangles move to the edges. Without the depth test (0x0A0321) it draws the tyre tracks and dust on the
    road: moved as "HUD" they were the dark wedges and bars in the margins - they stay where they are now.
  - Seams on the map and selection screens: the game lays the tiles of a picture a fraction of a pixel apart; at 1x the
    Voodoo's coverage closes the gap, above 1x it was a line. A 2D triangle (drawn over everything, axis-parallel
    sides) is put on the pixels the Voodoo covers (MAME's round_coordinate), and its values are taken inside them
    (triangle words 62 bits 1-21, 63; the shader clamps). Pixel values are taken half a pixel of the page before the
    centre (half an arcade pixel before), the y origin's direction respected. Only 2D: a 3D triangle snapped alone
    left small gaps beside its neighbours ("kleine Striche überall", fixed the same evening).
  - Checked: map frame 2300 at 1x (identical to before), 2x, 3x, 4x, 8x, 4:3 / 16:9 / 21:9, supersampling, OpenGL and
    Vulkan (3x: at most 3 / 255 apart, 8x identical): no seam lines; race frames 4000 / 6000 at 16:9 and 21:9: tracks
    whole, HUD at the edges.
- Speed of the GPU renderer (race, unpaced, vsync off, 21:9): 411 triangles and 138 draws a frame (recomp.log's
  "graphics" line). The machine 4.8 ms a frame; the GPU's own time almost all in the Voodoo shader: 12 ms at 8x,
  about 1.7 ms at 3x. A blended draw no longer copies the page under it in OpenGL (`glTextureBarrier`, the page read in
  place; the triangles of a draw never cover one pixel twice - tested exactly per triangle now, not by the box: a
  quad's two halves stay in one draw): 8x present 51 -> 43 s over 9700 frames, pictures identical. Vulkan (17 Dec,
  late): no copy either - the Voodoo pages have a render pass of their own (`voodoo_render_pass`) with the page also
  the subpass's input attachment (`subpassLoad` in kVoodooFrag, layout general throughout); 8x 21:9 present over 6000
  race frames 19.6 -> 16.4 s (OpenGL 21.9 s), pictures identical to before and to OpenGL (race 8x, map 3x).

- Depth floor (17 Dec, night; PERFORMANCE.md "Both renderers"): kVoodooFrag writes each pixel's depth itself, so the
  card ran the whole Voodoo pipeline for pixels the depth test then threw away. Now each triangle carries the depth no
  pixel of it is nearer than (`VoodooGpu::triangle`: from the W or Z plane at the corners, a pixel and a half of slope
  and two steps to spare; 0 where the depth is not monotonic), the vertex shader gives it as the triangle's depth and
  the fragment shader promises not to go below it (`layout(depth_greater)`, and `max()` with it): hidden pixels are
  dropped before the shader. 8x race, 6000 frames: 107 -> 123 frames a second in OpenGL, 113 -> 129 in Vulkan;
  pictures identical at 1x, 3x 4:3 and 8x in both.

## Service mode (18 December 2026)

TEST (SYSTEM 0x10) brought a grey screen that stayed - in MAME too with some saves, about 9 s with MAME's own. The
service mode's wait for the beam (`0x800A6A58`) reads vRetrace twice and goes on only when the two reads differ past
line 388. MAME counts 2 cycles for the read: a loop of 10 cycles, a line of exactly 600 loops, and every change of line
fell between two loops, never between the two reads, until an interrupt moved the phase. The read now takes 100
cycles (`voodoo1_device::set_vretrace_cycles`, about 0.7 us: R5000, GT-64010, PCI, the Voodoo): the test menu is up
about 8 s after TEST, with any save and also pressed right after the power-up. The other places that read vRetrace
(the power-up's frame measurement) run as before; attract mode and races checked.
`calspeed_headless --test-at N [--test-len K] [--nvram DIR]` replays it.

In the game program the screen still stayed black after TEST (the user, 18 Dec 2026: "das testmenü kommt immer noch
nicht ... dann schwarzes bild"): the headless tool always rasterises, the game program switches the board's
rasteriser off once the game runs (the GPU draws). The service menu's tests read the chip's pictures back, as the
power-up's do. Now TEST switches it on again (`calspeed_run`, the press of SYSTEM 0x10), off again once the game's
colourful pictures are back. Checked in the game program (Vulkan, the user's settings): TEST held 3 s in the attract -
black for about 4 s, then the SELF TEST menu; a press of 0.1 s - a dark picture for a moment, then the attract again
(the game wants it held, as the user says the original does). Before: black with any length.

Then START on ADJUST VOLUME stopped the game (the user, 18 Dec 2026: "the sound program's code at 03C4 has no block in
the module"): the module's run (`platform/recomp_make.cpp`) went only through the boot and the attract, and the service
menu's tests run code of the sound program the game never runs otherwise (the test tones, the DCS's own self tests:
about 400 blocks). The run now takes a tour of the menu from frame 2400 (`calspeed_headless --service-tour F`, 8200
frames): ADJUST VOLUME (both volumes up and down, saved), SOUND TESTS: the speaker test and the hardware test ("All tests
passed"). The hardware test boots the sound board with its own tests: the search for the sound program's code in memory
(`adsp21xx_device::recomp_follow`) runs before the tour as well, or the module lacked code a race runs (03C1, seen in
the first try). Checked strict (STATIC=2) with the new module: a race to 6000 frames, the tour with MAME's save and the
factory one, START on ADJUST VOLUME, 12000 frames of attract, the STATISTICS pages - nothing translated, nothing
missing. The other menu items (options, controls, memory, disk, network, clock, monitor tests) were not run strict. In
the menu IN1 0x10 (ROAD CAM) moves up, 0x40 down, 0x02 (RADIO) goes back.

## Game options in the launcher (18 December 2026)

The launcher's Game page for California Speed has the GAME OPTIONS and COIN OPTIONS of the service menu (free play,
prices, difficulty, people, girls, language, movie, speed display, steering feedback, high score clearing, contest,
unit number for link). `[adjustments_calspeed]` keeps them by name; the game program writes them into the save's CMOS
before each start (`machine/calspeed_options.h`, also the layout):

- The adjustments are one record of 0x5C bytes, at CMOS word 0 and again at word 100, one byte a word, with a Hamming
  code over them (8007D04C reads it, 8007B648 loads the RAM copy at 80485978). Adjustment n (8007BA24, table at
  800EE328) is a run of nibbles of the record read as one little-endian number: 20 the coin options, 22 the game
  options, each a word of bit fields. The menu tables name each field by a byte before its title (first bit * 8 +
  width) and mark the factory value with "*".
- Checked headless: the options written into a save decode in both copies with the new values and the rest unchanged;
  with free play set the attract mode shows FREE PLAY. A new save has no record before the game's first start: the
  options go in at the start after.
- `calspeed_headless --options key=value,...` writes them for tests, `--nvram-out DIR` keeps the save at the end,
  `--inputs FILE` replays an input script (the game program's format).

## Linked play (18 December 2026)

The widget board's Ethernet (SMC91C94) is the chip of MAME's, on the room's transport of the other games: see
NETWORK.md, "California Speed". Two linked boards reached a linked race in the test tool and as two game programs.

## Open

- Speed at 8x: the Voodoo shader (MAME's rasteriser per pixel) is the cost for the pixels that are seen; the game draws much blended over itself
  (about 200 draws a frame). Each draw is still a render pass of its own in Vulkan: draws to one page could share
  one pass (a self-dependency barrier before a blended draw), not measured as worth it yet.

- Draw distance for the world: the game has no distance limit for objects (far plane 524288, the object test uses only
  the projection's slopes); what is drawn is what the track has loaded. Cars: no_lod draws them at any distance. A
  longer view of the scenery would need the track's loading, not found.
- Linked play: tested on one PC only (NETWORK.md). Two PCs and more than two cabinets are not tried; a ping above about
  300 ms does not link (the game's own start messages give up).
- The launcher's Game page for California Speed was built and not looked at (tests stay headless).
- Stutter (the user, 18 Dec 2026: "selbst bei einmal in Widescreen hatte ich schon Stottern"; Vulkan 1x 21:9
  fullscreen, vsync): not missing static code (recomp.log: 0 interpreted, 0 missing) and not the machine (8-12 ms a race
  frame, 10 % 12-16 ms, none over the 16.6 ms budget). The pace: the board runs at 60.39 Hz, a 60 Hz display a little
  slower; paced by the board's clock with VSync, the FIFO swapchain filled up and the loop's frames came 10 and 22 ms
  apart in turn. Now (the user: "können wir das Spiel nicht auf 60 Hertz machen ... das sind 0,6 %"): with VSync on and
  a display within 1.5 % of the board's rate one game frame per refresh, the swap is the pace, the sound played at the
  same factor (the game 0.6 % slower at 60 Hz); other rates (120, 144 Hz) and a swap that does not wait keep the board's
  clock (recomp.log "pace:" lines). In Vulkan each present waits until the picture before it is on the display
  (VK_KHR_present_wait, `IVideoBackend::set_pace_by_display`), which also measures it. Measured, 4600 frames with the
  user's settings (race part, 1763 pictures): Vulkan fullscreen every picture on the display for exactly one refresh
  (1763 of 1763), the loop 12-19 ms; Vulkan in a window 1759 of 1763. recomp.log keeps three race lines at the end of
  each run (the machine's and the loop's frame times, the refreshes each picture stayed up in Vulkan).
- OpenGL in exclusive fullscreen still alternates 10 / 22 ms (133 of 1763 race frames over 33 ms); in a window or
  borderless OpenGL is even (1 refresh a picture). The Windows compositor's refresh count says nothing in Vulkan or
  exclusive fullscreen (it reported 2 and 3 refreshes a picture while the pictures came at 60 a second).
- The volume settings and the calibration stay in the game's own menus (not in the launcher's options).
- The module is made by the build only with `CRUISN_ROMS` set (calspeed in the default `CRUISN_MODULES`).
- The force feedback's values are tuned by the recorded drive only, not on a wheel: the heights of the wheels above
  the ground (`susp_dy`, times 8) and the knock threshold (a change of velocity of 10 a frame) may need adjusting.
- The game's own wheel motor (output mode 4) goes to the force feedback inverted (`wheel_force`, MAME's `~byte`): its
  byte grows towards the side the wheel is turned to (measured: wheel right +84, left -86); sent as it was, the menus'
  centring threw the wheel to the stops (the user, 18 Dec 2026). Its scale against the other games is not compared.

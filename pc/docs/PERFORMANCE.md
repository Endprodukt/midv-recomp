# Performance notes

California Speed (the Seattle board) has its own account: CALSPEED.md, "Performance" (18 December 2026).

Measure with `cruisn_usa.exe --perf` (writes `perf.log` next to the exe every 5 s and shows the line in the title bar):
fps, frame avg/max, 1 % / 0.1 % low, emulation time split (main CPU / sound DSP / feeding the GPU), present time,
GPU time (Vulkan timestamps), draws and quads per frame, and the slowest frames. `--bench` runs frames back to back (no pacing).
`cruisn_headless` with `NORASTER=1 CPUTIME=1` is a CPU-only benchmark of the interpreter, `PROFILE=1` a sampling profiler.

Findings and changes (RTX 3060, 8x internal resolution, 21:9, FXAA):

| Problem | Cost | Change |
|---|---|---|
| debug `getenv()` calls for every drawn quad (5 per quad) | ~2-3 ms per frame of the ~7 ms emulation time | removed |
| game idles in a polling loop and in a "sort objects until the interrupt" loop | ~30 % of all time slices | recognised by instruction pattern, rest of the slice skipped (`MidVUnit::setup_idle_hooks`) |
| game code in the CPU's internal RAM went through the slow bus path | ~5 % | mapped as a fast page |
| Vulkan waited for the GPU at the end of every frame | 3-10 ms CPU stall | two frames in flight (command buffer, fence and buffer halves per frame) |
| latch copy of all 512 page rows | ~20 % of the copy | only the visible rows |
| shadow mask pass cleared the whole mask image | bandwidth | render area limited to the shadow bounding box |

Measured: emulation 7-9 ms -> ~2.5 ms per frame in the same race; Vulkan with VSync on reaches the display rate.
Whole-program optimisation (/GL /LTCG) was tried and gave nothing.
The game logic is tied to the arcade's 57.9 Hz frame clock (time step based on the vblank count); it was not changed.

## Smooth frames (withdrawn; experimental `--smooth 1` only)

**Not usable as it is:** the process dispatcher (MPROC.ASM `NEXTPRC`) counts every `SLEEP n` down by one per game frame, not by
the vblanks that passed, and ~290 SLEEP calls plus other per-frame counters time the game's sequences. With a frame per vblank
they all run twice as fast (race start countdown, text, attract sequences). A correct 57 fps display needs the game to keep running at
its own rate and the host to interpolate between game frames. The option was removed from the launcher and the ini file.

The main loop (CUSA.ASM `MAINLOOP`) waits until `INFRAMES >= FRAMRATE` before it requests the page swap, and the swap itself waits for
the next vblank, so FRAMRATE is "minimum vblanks per frame - 1". Races (`INIT_GAMELEG`) and the head-to-head logo set it to 2, the
selection screens to 1; in both cases the arcade CPU also needs more than one vblank per frame. Every movement is scaled by
`NFRAMES` (vblanks since the last frame), so the option rewrites all `LDI 1/2,R0 / STI R0,(FRAMRATE)` to 0 (the attract mode's value;
the address is taken from the MWAIT0 loop) and runs the emulated CPU at twice the clock (`cpu_overclock = 2`).

| Screen | Original | Smooth |
|---|---|---|
| race | 28.5 fps (NFRAMES always 2) | 57 fps (NFRAMES always 1) |
| car / track selection | ~19 fps | 57 fps |

Same autoplay start, speed after 100/200/300/400/500 frames: 33.9/110.2/175.1/223.1/261.3 original, 33.3/109.2/173.6/221.3/259.9
smooth (the remaining difference is the coarser original step). Cost: +0.75 ms CPU per frame. The modern force feedback skips calls
in which the game state did not change and normalises its per-frame thresholds to two vblanks, so it feels the same at either rate.

## A game frame per vblank in races (`MidVUnit::native_rate`, a try of 11 December 2026)

The way meathax/gauntletdarkleg gets its 60 (STATUS.md, "How four other projects ..."): the game's own rate is raised
where the game is timed by the time a frame took, and nothing is drawn in between. Cruis'n USA 4.5 only so far;
`--native-rate 1` on a game program, `NATIVERATE=1` in the headless tool (out of the launcher and the ini since
11 December 2026, STATUS.md). It needs the native schedule (`steady_cadence` 3), which the game program then uses.

What is done, all in the machine (no patch of the program):

- **The governor** (`sync_governor`): in a race (`_MODE`'s main mode MGAME, FRAMRATE 1 to 4) the game is let past
  `MWAIT0` at once, over its own comparison with FRAMRATE. The page swap that follows takes the next vblank: one
  vblank a frame instead of FRAMRATE + 1, and NFRAMES is 1.
- **The processes** (what broke "Smooth frames" above): hooks at `PRC_SLEEP`, `EXEC` and `DISPPRCX` of MPROC.ASM put
  the processes into two kinds by the address they wake at.
  - Fast: the "SLEEP 1" loops that move what is on the road - the player's car, the opponents, the traffic of all
    kinds, a car's body and wheels, what a collision sends flying, a falling sign, the animals, the train (40 wake
    addresses of PLYR, RACER, DRONES, SIGMA, RHO, COMMDRNE, UTIL, COLLA, ROADKILL and RROAD.ASM; the list is in
    `setup_idle_hooks`). They run every frame and see NFRAMES = 1. Smoke and sparks, a shaking tree, a falling coconut
    and the helicopter were in it and are not since 12 December 2026: they count their steps in calls (below).
  - All others - 224 of the program's 277 SLEEP calls: texts, timers, the HUD, sequences, the scenery's watcher - are
    held to the game's own pace: a SLEEP of n lasts n x (FRAMRATE + 1) frames, and the process sees
    NFRAMES = FRAMRATE + 1 when it runs. The same vblanks and the same steps as in the original; they move at 29 a
    second as before.
  The default is "slow", so a process nobody looked at keeps its pace instead of running twice as fast.
- The interrupt's own counters (the race clock, the countdown) count vblanks anyway.

Measured with the headless tool (`NATIVERATE=1`, `STATELOG`, `SHOTEVERY=1`; autopilot, San Francisco and two more
tracks):

- pictures: in the original every second vblank's picture is the one before (0 pixels changed), with the option
  every picture is new (about 50 % of the pixels changed at each vblank, 24 in a row); the player's car's position
  changes in 300 of 300 vblanks instead of 150;
- the pace: race clock and countdown equal at every compared vblank of 6500 (the checkpoints fall on the same
  vblanks while the drive is the same); the player's speed and way within 2 to 4 % of the original's over the first
  700 vblanks (the race starts about 4 vblanks earlier), after that the two drives are different drives (the
  autopilot meets the traffic differently). A race's end and the screens after it come as in the original (US 101:
  finish at vblank 9780 / 9880).
- the game program: static, 0 blocks missing, with the hooks in the modules.

Found by the user on the first drive (11 December 2026): "SAFETY MAT ACTIVATED" flashed twice a second. PLMOTION
(MOTION.ASM, called by the player's process, a fast one) asks the motion platform's controller every 30th frame; the
board's stand-in answers "V$00", on which the game sets WAITTIK to 2 and MOTION_SAFETY_ON, and clears both when
WAITTIK - NFRAMES is 0 - in the same call at two vblanks a frame, one frame later at one, and HUD.ASM shows the
message in between. With the option the stand-in answers "V$06" (nothing stopped) and the game does not start the
wait. Seen with the headless tool and the user's save file: the message in every 30th of 64 pictures before, in none
of 600 after. This is the kind of fault the next paragraph warns of.

The others of its kind, from a reading of the source the same day (about 30 places). Each does something once a
call that the original does once every two vblanks:

- the cars: CAR_ROAD_COLL (COLLA.ASM 288) and GETSPD in the air (PLYR.ASM 1955) add the fall's speed to the height
  once a call - twice the gravity, shorter jumps; GETDIR (PLYR.ASM 1773, 1784) turns the way of travel towards the
  body by a fixed share a call - less slide; CARSPIN's timed spin (1811) adds its angle once a call - twice the
  turn; SOFTCURB's clamps (2935, 2972), the upshift's jolt (682), the drones' wall loss (2722);
- opponents and traffic: RACER_LP's steering clamp (RACER.ASM 511), GETRDOFFSET (1521), GETPOWER's CATCHTIME and
  SURGETIME counted in calls (1024, 1098); the traffic's throttle and weaving (RHO.ASM 355, 591, SIGMA.ASM 242,
  443); the train's speed (RROAD.ASM 279); the helicopter (CHOPPER.ASM 186, 1024, 1211);
- the camera: its smoothing (PLYR.ASM 927, 1248, 3552), ZOOMUP (2477);
- effects and sounds: smoke, sparks, explosions an animation step a call (SMOKE.ASM 79, 610, DRONES.ASM 1053,
  1447), falling signs and coconuts (COLLA.ASM 1846, DRONES.ASM 1600), lock-out times of sounds (PLYR.ASM 3204,
  RACER.ASM 1903), the wheel's curb kick (3073).

### The places corrected (12 December 2026)

`MidVUnit::nr_find_sites` hooks 33 of them (hook slots 80 to 119; each found by its source label and checked by its
instruction word, 4.4 and 4.5), `nr_correct` changes a register there, only while the process runs at NFRAMES = 1.
The rules: a share per call s becomes s^(1/F) (F = FRAMRATE + 1, 2 in races), a step per call step / F, a linear
follower gets the input gain that keeps its steady state, a count of calls and a chance per call go at every F-th
vblank only, and what the original finds at its steps (COLSCC's hits, CURBCOL's wall) is looked for at those vblanks
only.

- the player's car: GETDIR's recovery and momentum, CARSPIN, the suspension (PC2B), the fall in the air (GETSPD),
  the upshift's jolt (PLYRSPD, PLYRSPD01), SOFTCURB's two clamps, LEAN's two followers, COLSCC and CURBCOL0 at the
  original's vblanks, and a lead for the way of travel (PLYRSPD + 77, DRONEGO + 19: the original moves by the turn
  it made in the frame before; at a vblank a step that turn is half as old);
- the camera: CAMROT's clamp, CAM3RD's and CAMAVG's smoothing, ZOOMUP and ZOOMUP1;
- opponents and traffic: RACER_LP's steering clamp, GETRDOFFSET's braking behind the player, CATCHTIME, SURGETIME and
  SIGMA's DELTA_PSTAT counted at every second vblank, RHO's chances to change its weave (RANDPER 100 / 200), its
  weave's step (III4), the throttle's 1 % a call (RHO, SIGMA);
- the train's speed (RROAD: up or down about 1 % a call), a falling sign (SIGNFALL: its turn a call).

Measured with the headless tool (`RACEAXIS`: the same wheel, throttle and brake for both runs, given from the
vblank the car first moves; `RAOFF=1` for the native run, whose car moves a vblank later; four drives, San Francisco
and two other tracks; the native run read a vblank later):

| | before | after |
|---|---|---|
| the player's car: distance to the original's on the same drive, vblank 240 of San Francisco (straight, full throttle) | 283 | 35 |
| ...at vblank 200, four drives | | 20 to 80 |
| ...at vblank 600, the three drives without a hit the other run did not have | | 120 to 1,040 |
| ...heading: San Francisco drive, the vblank from which it differs by more than 0.05 | 480 | 840 |
| the opponents' mean speed against the original's, four drives | -9.0 % (-5 to -11) | +0.5 % (-4 to +4) |
| the original run (no option) | | byte for byte the same log as before |

One drive (track 7) hits an object by the road at vblank 330 in the native run and not in the original's, 70
units apart; after that the two are other drives. The opponents' single paths are not comparable: their power changes come from
the random numbers, which the processes now draw in another order.

Not corrected, plainly: the animals (ROADKILL.ASM) and COMMDRNE's cars were not read place by place; the train's
horn (a chance per call: twice as often), lock-out times of sounds (PLYR.ASM 3204, RACER.ASM 1903) and the wheel's
curb kick (3073) run by calls; the helicopter, sparks, a shaking tree and a falling coconut move at the
game's own 29 steps a second, so they step against a camera that moves every vblank. Nothing was played by hand.

Flicker found by the user the same day ("FREE GAME FOR 1ST PLACE" at the start of a race), and what the search for
more of it found (the headless tool, a picture each vblank from the start, cells of the picture that go up and down
from vblank to vblank):

- texts: TEXT_ADD gives a text its life in frames (TEXT_TIKS, counted down once a frame by the text loop). A process
  at the original's pace that adds a text for one frame each call (BONUS.ASM BLINK_FREEBE) had it seen at every other
  vblank only. Now a text added from such a process (NFRAMES above 1 there) counts a tik at every F-th time it is
  drawn (TEXT_ADD + 15, ISFROZEN + 4): 182 vblanks in a row, as in the original. (Its life times F at TEXT_ADD was
  tried first: then two copies were there at once, and the old one's shadow lay over the new one's white face.)
- the tyre smoke: at the original's pace its puffs, placed in the world behind the car, stood still for a vblank
  while the camera went on, and were cut flat at every other vblank. SMOKE_PROC is in the fast list again (0x84FF), its
  puffs' next picture, its count to the next puff and the next puff at every F-th vblank only (SMPUFFLP1 + 3,
  SMOKE_CONT), its drift of 50 back a call by 50 / F (SMOKE_PUFFLP + 18); the move itself was by NFRAMES already.
  Smoke on the screen at the start, mean size: 2507 pixels in the original, 2479 now.
- not a fault: the shift gate turned pink for a while, for 8 vblanks here and 16 in the original. The gate is see-through, and
  the pink is an opponent's red car beside the player's (a Corvette that rams it), which moves smoothly from vblank to
  vblank; it is there for another time because the opponents drive other paths here (see above).
- turns (the user: "Drehungen so sprunghaft", as if the world moved much coarser behind): the camera's matrix is made
  from its angles with _SINE / _COSI (MATH.ASM), which round an angle to 1/1024 of a turn. In a bend the original
  turns 3 to 4 of those steps a frame; at a frame per vblank it is 1.8 a vblank, so 1 and 2 by turns, and the world
  on the screen moved by half a step and a whole one in turn (scripted turn, world shift per vblank: -4.4 -7.9 -4.4
  -8.2 -7.6 -4.7). Now DIRQ (the drawing, entry) gets the matrix from the angles exactly where the game's is the
  rounded one FIND_MATRIX makes (not a camera that smooths its matrix), and the game's own is put back when DIRQ
  returns (MWAIT + 19, CUSA.ASM): the game goes on with it, and with the exact one left in place the drive was another
  one. Same turn now: -6.8 -6.8 -6.2 -7.8 -6.9 -6.2. The sky (INFINITY, before DIRQ) is not changed; it has its own
  shift by a part of a pixel. (On the way: `c3x_float` gave wrong words for negative numbers; it is right now, and
  its other users pass positive ones only.)

The player's drive and the original run are byte for byte as before these four (the camera's place, angles and
matrix outside the drawing checked vblank by vblank).
Cruis'n World and Off Road Challenge: below; linked play: the option is off there.

### Cruis'n World and Off Road Challenge at a frame per vblank (measured 12 December 2026)

The question: are the other two games timed by the time a frame took, like Cruis'n USA? Read from the program
(RAM dumps of 2.4 and 1.63, `romdis`), then measured with a try that was taken out again.

- **Cruis'n World 2.4** has USA's NFRAMES: the main loop (5552) takes the vblanks since the last frame from D4C2,
  clears it and keeps them in **D4C1**, which 52 places of the program read (FLOAT, ADDI, SUBI, MPYF). The loop waits
  at 5576 for one vblank and then for the page swap, which the interrupt makes at the next: two vblanks a frame.
- **Off Road Challenge 1.63** decides in the vblank interrupt (EB39..EB47): the pages are swapped once the frame is
  drawn and the vblanks since the last swap (195A7) have reached the rate the game sets (**115A4**: 2 in a race, 1
  elsewhere); their number goes to 195A8 and from there to **1C849**, the frame's time step, read at 136 places.
- **The try** (headless tool, static modules, native schedule, autopilot, Off Road on Mojave): World with the wait at
  5576 passed over, Off Road with 115A4 = 1 (`POKE=115A4=1`). Both then make a new picture at every vblank (359 new
  positions of the player's car in 360 vblanks, against 179) and the time step reads 1 instead of 2.
- **The pace**, from the first vblank the car moves, way (game units) and speed after 30 / 60 / 120 / 240 vblanks:

| | way | speed |
|---|---|---|
| World, original | 834 / 2,832 / 10,133 / 37,133 | 30 / 58 / 107 / 187 |
| World, a frame per vblank | 747 / 2,633 / 9,244 / 33,711 | 28 / 56 / 93 / 176 |
| Off Road, original | 549 / 1,935 / 6,767 / 23,030 | 32 / 59 / 101 / 166 |
| Off Road, a frame per vblank | 973 / 3,559 / 11,657 / 34,238 | 66 / 102 / 165 / 198 |

- **World** keeps its pace: the car moves and gathers speed by time (5 to 13 % behind, cause not looked for).
- **Off Road** moves by time - at the same speed the same way per vblank (240 to 360: 22,321 against 23,877) - but the
  truck **gathers speed twice as fast**: its acceleration is added once a frame. The top speed is the same.
- **Both** start the race about 95 vblanks earlier: something before the start (intro, countdown) counts frames.
- Not measured: the race clock, the opponents, anything per-frame inside the processes (as USA's 30 places). One
  drive each, the autopilot's (it does not drive the same way twice when the pace differs).

So World could take USA's way with the same kind of corrections; Off Road needs at least the truck's acceleration
corrected, and a reading of where else it counts frames.

## Game cadence with a longer draw distance (`MidVUnit::update_clock`)

A longer draw distance keeps several times more scenery alive; the emulated CPU then needs 4 vblanks per game frame instead of 2
(measured: 14 instead of 28.5 game frames per second with 400 %). Everything the game counts in frames (ready - set - go, the flag
girl, logos, the end of a race) runs at half speed and the picture stutters. The CPU clock therefore follows the situation, decided
once per frame: x3 (x2 below 300 %) where the game's own governor limits the frame rate anyway (FRAMRATE >= 1: races, attract
drive), 1 + 0.25 per 100 % where it does not, x1 while no scenery is loaded. Page flips per 120 vblanks, original / 400 % before /
400 % now: race 60 / 30 / 60, first selection screen 59 / 35 / 58, end of race 40 / 40 / 40, attract drive 40 / 30 / 40.

## Frame pacing (`[video] display_sync`)

The machine draws 57.9 pictures per second. On a 60 Hz display that means a repeated picture about twice a second with VSync, or
tearing and a `Sleep(1)`-grained wait without. Display sync computes exactly one game frame per display refresh (per two or three
on faster displays) when the display rate is within 6 % of a multiple of 57.9 Hz; the game then runs at the display's pace (+3.6 % at
60 Hz, sound included). Off by default and in both presets since 13 December 2026 (the user: the game is then not at its
own speed). Without it the wait is now exact (sleep, then spin for the last 2 ms): frame times 16.65 +- 0.2 ms.

## Multithreading

Per-frame work (bench, race, 1x CPU): main CPU interpreter 1.29 ms, sound DSP 0.64 ms, GPU feed 0.08 ms, present 0.06 ms; the GPU
itself runs asynchronously (two frames in flight). Already on their own threads before this change: audio output, force feedback
(250 Hz), the GPU driver.

| Area | Share | Parallel? | Verdict |
|---|---|---|---|
| main CPU (TMS320C31 interpreter) | ~60 % | no: one instruction stream, every memory access can depend on the last | stays serial |
| sound DSP (ADSP-2105) | ~30 % | yes: the main CPU only writes command bytes and the reset line, it never reads the board back except "latch full" before a write | **worker thread** |
| software rasteriser (CPU renderer only) | ~0.4 ms | only with deferred drawing; the game reads video RAM back | not worth it |
| GPU feed / present | < 0.2 ms | already asynchronous | nothing to do |
| texture export (PNG encoding) | several ms per new block, hitches | yes, fire and forget | **writer thread** |
| replacement pack loading (PNG decode, resample) | startup, ~1.5 s for 60 x 1024 px | yes, per file | **parallel at startup** |
| per-frame telemetry / FFB synthesis | microseconds | | not worth it |

### 1. Sound DSP worker (`src/machine/dcs_worker.{h,cpp}`)

`MidVUnit::sync_dcs` still computes the DSP's time slice after every main CPU slice exactly as before, but hands it to a persistent
worker through a single-producer / single-consumer ring (atomic indices, no lock). Before anything that needs the board itself
(command byte with its latch check, reset, end of frame) the main thread drains the ring and then uses the board directly. The DSP
therefore sees the same operations in the same order: the sound output is bit-identical (same SHA-256 of a 6000-frame WAV with and
without the worker). The worker spins briefly while slices are coming and sleeps on a condition variable between frames; its PCM output
is buffered and handed to the audio callback on the main thread at the end of the frame (the same frame as before, so no added
latency). `drain()` runs the remaining slices itself when the worker is not inside one, so a sleeping worker never holds up a frame.
Switch: `[game] dsp_thread = -1/0/1` (auto = 4+ hardware threads), `--dcs-thread`.

**Default: off.** In back-to-back runs it is a clear gain (below), and in a paced headless run (one frame per 17.27 ms) no frame is slow
after start-up. In the app with VSync, however, single frames still take 15-18 ms of emulation every few seconds (one Windows scheduler
quantum: max frame 33 ms instead of 22 ms, 1 % low ~30 fps instead of ~46 fps). Until that interaction with the app's other threads
(audio output, force feedback, GPU driver) is understood, the inline path stays the default; the frame time at 57 Hz is far below the
budget either way (~2-3 ms of 17.3 ms).

| Measurement (i5-13600K) | Off | On |
|---|---|---|
| headless, wall time per frame | 2.19 ms | 1.63 ms |
| app `--bench`, frame time | 2.20 ms (454 fps) | 2.01 ms (499 fps) |
| app `--bench --smooth 1`, frame time | 3.35 ms (299 fps) | 2.77 ms (361 fps) |
| 1 % low (bench) | 191 fps | 193 fps |

### 2. Texture export writer

`TexRepl::write_dump` converts the block on the emulation thread and posts it to one persistent writer thread (mutex + condition
variable, only touched when a new block is exported). Same files as before (identical file names, no duplicates); the destructor
waits until everything is written.

### 3. Replacement pack loading

Decoding and resampling are independent per file and run on up to 8 threads for the duration of the load (startup only, no threads
per frame). 60 textures at 1024 px: 1497 ms on one core, 529 ms on four, 275 ms on all.

## Frame time spikes (October 2026)

Question: why does the port still hitch now and then, at a high internal resolution and a long draw distance, although the
average frame takes a few milliseconds? Measured in the real app, paced, with the user's configuration (RTX 3060, i5-13600K,
3440x1440 at 60 Hz, OpenGL, 6x internal resolution, 21:9, draw distance 300 %, modern shadows, display sync), an autopilot
driving one race per run on Chicago, LA Freeway, San Francisco and Golden Gate Park.

### The tools

`--perf` now records every displayed frame (`FrameProf` in `src/perf.h`): frame time, window messages, input, emulation split
into main CPU / sound DSP / GPU hand-over, force feedback, pacing wait, present with the swap call on its own, GPU time (OpenGL
timer query, Vulkan timestamps), queued audio, polygons, draw calls, the game's mode, whether a new game picture was shown,
the emulated clock and game pictures that were late. A frame over the limit (`--perf-spike <ms>`, default 1.5 x median) goes to
`perf_spikes.log` with the eight frames before and six after it; at the end the log gets the percentiles, the phase averages
and maxima and the cadence of the game's pictures. `--perf-csv <file>` writes every frame, `--perf-seconds <n>` ends the run,
`--track <n>` and `--autopilot` (with `--autoplay`) pick and drive a race. The headless tool has `NFLOG=1` (vblanks per game
frame), `QUADSTAT=1` (screen area of the polygons and of their bounding boxes) and `SURFLOG`.

What counts is not the frame time of the host but the interval between two new game pictures on the display: the game draws
a picture every second refresh (28.9 per second on the machine, 30 with display sync at 60 Hz).

### Findings, by weight

| # | Cause | Kind | Effect before | Change |
|---|---|---|---|---|
| 1 | Soft shadows: every pixel of a shadow batch's rectangle read the mask 49 times, at the full internal resolution | GPU, in traffic and with cars near the camera | GPU time up to 22 ms at 6x: runs of pictures 3 refreshes apart (LA Freeway: 11 in 92 s, audio buffer down to 0) | mask at no more than twice the arcade resolution, blurred there, read once per page pixel: GPU max 11.9 ms, no late picture |
| 2 | Display sync was paced by a timer set to the nominal refresh rate, not by the display | pacing | timer and display drift against each other; every 15-20 s they cross and pictures are shown for 10 and 22 ms in turn for a moment | the buffer swap's wait for the vblank is the pace; the clock only takes over when the swap turns out not to wait |
| 3 | The emulated CPU did not finish a game frame within its two vblanks | game cadence (emulated time) | pictures 3 vblanks apart: at the original draw distance up to 7 % of a race's frames (San Francisco 272 of 3700; the machine does the same), at 400 % 5 % on San Francisco even at three times the clock | `MidVUnit::catch_up`: a frame that is due and would be late gets the instructions it still needs, in no emulated time (reworked in the second pass, see the audit below; the first version acted before every vblank within 10 ms of host time). All 14 tracks at 100 / 300 / 400 %: 1-3 slow frames per race (the start). The frames after the finish line stay at 3 vblanks: there the game sets its governor to that |
| 4 | Chicago did not start as a single race with a draw distance above 100 % | bug found on the way | the car never left the garage (the wider object window put other streets' road pieces under it) | the original window applies until the race mode is set |
| 5 | One stall of 50-70 ms about 30 s after the game window opens | OpenGL driver (NVIDIA), once per start | one picture 5 refreshes late | found in the second pass (below): the driver's reaction to the first new thread in the process; taken before the first frame now |
| 6 | Vulkan backend: stalls of 45-65 ms inside the polygon hand-over, in bursts | backend | not smooth at 6x | found and fixed in the second pass (below): `vkWaitForFences` at a frame's first upload |

Not a cause (measured): window messages (avg 0.03 ms, max 2.8), input polling (avg 0.08, max 4.4 once), force feedback and
outputs (0.00), sound DSP (0.8, max 3.1), GPU hand-over (0.00, max 0.3), allocations in the frame loop (none: the polygon
lists are reserved once), texture replacement and export (inactive unless used), release flags (`/O2 /Oi`, whole program
optimisation measured earlier: no gain).

### After (same runs, 92 s of race each)

| Track | pictures | at 2 refreshes | 3 refreshes | off the 33.4 ms pace by > 3 ms | emulation max | GPU max |
|---|---|---|---|---|---|---|
| Chicago 300 % | 2755 | 2750 | 2 | 1.2 % | 10.7 ms | 14.6 ms |
| LA Freeway 300 % | 2758 | 2756 | 0 | 1.5 % | 10.3 ms | 12.5 ms |
| San Francisco 300 % | 2757 | 2753 | 0 | 0.9 % | 10.7 ms | 10.9 ms |
| Golden Gate Park 300 % | 2758 | 2755 | 0 | 0.2 % | 9.8 ms | 10.8 ms |
| San Francisco 400 % | 2757 | 2753 | 1 | 0.3 % | 10.7 ms | 10.1 ms |
| Chicago 400 % | 2757 | 2755 | 0 | 1.1 % | 10.6 ms | 13.7 ms |

(Each run also contains the one driver stall of finding 5.) Before, with the old shadows: LA Freeway 11 pictures at 3
refreshes, 2.5 % off pace, GPU max 22.4 ms.

### Where the time goes now

Per display frame: main CPU 3.5-5.9 ms on average, up to 10-12 ms in the frame that computes a game picture and about
0.4 ms in the other one; sound DSP 0.8 ms; everything else on the host below 0.2 ms. The game is CPU-bound on the emulated
side (the interpreter), GPU-bound only through the shadow pass that is now gone, and was pacing-bound through the timer.
With the internal resolution at 3x instead of 6x the GPU time barely changed before the shadow fix, which is what pointed at
the shadow pass instead of the polygons.

### Left as it is, with reasons

* Polygons are drawn as their bounding rectangles and cut to shape in the fragment shader. The polygons cover 62-84 % of
  those rectangles (QUADSTAT), so drawing the polygon's outline instead would save a fifth to a third of the fragment work.
  The GPU has room at 6x on this card; at 8x or on a weaker card it would be the next thing to do.
* `[game] steady_cadence = false` restores the machine's own slowdowns.

## Second pass: timing audit, the two stalls, polygons, scaling (October 2026)

A critical look at the first pass. Nothing here speeds up the emulated hardware; where the port deviates from the machine it
says so. All numbers are from this machine (RTX 3060, i5-13600K, 3440x1440 at 60 Hz) and the configuration named above.

### New tools

* `src/calltrace.h`: every OpenGL / Vulkan call and the buffer swap is timed; a call over the limit (`--call-ms`, default 2) is
  logged with frame, time since the start, function, duration, render phase, the phase's object and data size, and the call's
  arguments (`perf_calls.log`, `--call-log <file>`).
* `src/platform/stall_watch.{h,cpp}`: a watcher thread that sleeps on a timer the frame loop pushes back every frame. When a
  frame is overdue (`--stall-ms`, default 28) it stops the frame loop's thread for a moment, walks its stack (module + nearest
  export per frame), does the same once for every other thread of the process, and lists threads and modules that have
  appeared since. `THREADAT=<frame>,..` starts a do-nothing thread in those frames (to reproduce the driver stall below).
* `STATELOG=<csv>` in the headless tool: every `STATEEVERY` vblanks the emulated cycles, executed instructions, pictures,
  mode, the game's timers, its random number, the player's car and hashes of the work RAM, to compare runs bit by bit.
* `QUADSTAT=1` / `POLYLOG=<csv>` in the headless tool: per game picture the polygons by shape and, for 1x to 8x, the pixels
  of their bounding rectangles and of the polygons themselves, computed with the fragment shader's own coverage rules.
* The profiler's own logs are now written at the end of the run. One of the stalls it reported was its own `fflush`.

### 1. Timing audit of the steady cadence

What the first pass did was too much. It gave the CPU extra instructions before *every* vblank and limited them by host time.
That kept the cadence, but it moved a frame's work in front of the frame's first vblank (the interrupt's side effects were
then seen a vblank later by code that used to run after it), and its result depended on how fast the host was. The audit
below showed the difference from frame 2050 on, in the countdown before the first race.

`MidVUnit::catch_up` now acts only on a game frame that is due at this vblank (INFRAMES >= FRAMRATE) and has not asked for
its page swap yet, i.e. a frame the machine would deliver a vblank late. It runs the instructions that frame still needs (at
most four vblanks' worth, counted in instructions) while the emulated clock stands still. A frame that is in time is not
touched. With a draw distance above 100 % the fixed clock of the section "Game cadence with a longer draw distance" applies
again (x2, x3 from 300 %), because the frames there are late by more than a rescue should cover.

The questions, with the measurements (headless, default save file, autopilot, the same inputs every run, 10 500 vblanks,
draw distance 100 %, state logged every 25 vblanks; `--steady 0 / 1 / 2`):

| | machine timing | steady cadence (due frames) | first version (every vblank) |
|---|---|---|---|
| **Golden Gate Park**: frames of 3 vblanks in the race | 1 | 0 | 0 |
| instructions executed | 4 522 856 721 | 4 536 551 024 (+0.30 %) | 5 753 843 190 (+27.2 %) |
| emulated cycles | 4 522 837 209 | 4 522 666 720 (-0.004 %) | 4 523 074 746 (+0.005 %) |
| state (RAM hashes) first differs from the machine at vblank | | 7150 (the frame the machine delivers late) | 2050 |
| at vblank 5000: random number, car position | C4065DFD, (-561257, 5326, 373236) | identical | 377881BE, (-652777, 3656, 507783) |
| at vblank 10 000: game timer / pictures shown | 2.248636 / 4436 | 2.248636 / 4439 | 2.249221 / 4301 |
| **San Francisco**: frames of 3 vblanks in the race | 270 | 0 | 0 |
| instructions executed | 4 523 222 682 | 4 965 715 736 (+9.8 %) | 6 168 368 675 (+36.4 %) |
| state first differs at vblank | | 2050 (the machine is already late before the start) | 2050 |
| game timer per 2500 vblanks (5000 minus 2500) | 0.730947 | 0.730947 | 0.730947 |
| at vblank 10 000: pictures shown | 4097 | 4304 | 4295 |

* **Is the emulated clock faster?** No. Emulated time only advances in `run_cpu`, by the same cycles per scanline as before;
  the rescue runs with the clock stopped. The cycle totals agree to 0.004 % (a time slice ends on an instruction boundary).
  Sound board, A-D converter and the CPU's timer registers read that clock.
* **More emulated work per real second?** More instructions, yes: 0.3 % (Golden Gate Park) to 9.8 % (San Francisco) at the
  original draw distance, all of them in frames that would have been late. That is the one deviation, and it is deliberate.
* **Do gameplay, AI, physics, timers or random numbers run faster?** Timers: no. The vblank interrupt counts INFRAMES, the
  one-second timer, the race countdown and GAME_TIMER, the same number of times per second (the table's game timer per 2500
  vblanks). Physics and AI: the game scales every movement by NFRAMES, the vblanks the last frame took, so a stretch that the
  machine integrates as one step of 3 vblanks is integrated as steps of 2: the same race time, a slightly different
  trajectory. Random numbers are drawn per game frame, so their sequence, and with it the traffic, differs from the first
  rescued frame on. Until then the run is bit-identical to the machine (Golden Gate Park: 7150 vblanks, two minutes).
* **Interrupt order?** Unchanged in a frame that is in time. In a rescued frame the vblank interrupt comes after the frame's
  work instead of in the middle of it, which is where it comes in every frame that is in time.
* **Extra emulated time?** None: no vblank and no cycle is added.
* **Deterministic?** Yes: two runs of each mode are identical in every logged value. The limit is counted in instructions;
  host time no longer enters (the 10 ms budget is gone).
* **Same race duration?** Yes: the race clock ticks per vblank. The San Francisco race *starts* six vblanks (0.1 s) earlier,
  because the machine is slow in the frames before the green light as well.
* **CPU cycle counts used for timing?** The two timer registers of the TMS320C31 (the game uses them for its own profiling
  record only), the sound board's command timing and the A-D converter. All read emulated time; none sees the rescue.

So the steady cadence is not the machine: it is the machine without its own slowdowns. `[game] steady_cadence = false`
(`--steady 0`) is the machine exactly as it is, slow frames included (San Francisco: 7 % of the race's frames).

Cadence with the reworked rescue, all 14 tracks, frames of 3 or more vblanks in 12 000 vblanks: 100 %: 476, 300 %: 420,
400 %: 428, of which 460 / 396 / 400 are LA Freeway's frames after the finish line (there the game sets its governor to 3
vblanks; that is the machine's pace, not a slowdown). Every other track: 1 to 3 per race. Stability: all 14 tracks at 100 %
and 400 % and the whole tour (14 legs) at 100 / 300 / 400 % run through without a reset.

### 2. The OpenGL stall (one frame of 50 to 100 ms, about 30 s after the start)

**The call that blocks is `SwapBuffers`.** Every other OpenGL call of the frame returns in microseconds (376 000 calls
timed per run; apart from the swap, which waits for the display, none takes 2 ms after the first frames).

**What it waits for** (stall watch, the stacks at the moment of the stall):

    frame loop:     SwapBuffers > OPENGL32!wglSwapBuffers > nvoglv64!DrvSwapLayerBuffers > WaitForSingleObject
    driver thread:  nvoglv64!DrvSwapLayerBuffers > ... > win32u!NtGdiDdDDIWaitForSynchronizationObjectFromCpu

The NVIDIA driver runs OpenGL on a thread of its own; the application's swap waits for that thread, and that thread waits in
the kernel for a GPU synchronisation object (D3DKMTWaitForSynchronizationObjectFromCpu) for four to six refreshes.

**What triggers it** is not anything the game does, and not a timer of ours (nothing in the port runs on a 30 s or
1800-frame period). It is the first thread that starts in the process after the driver has begun to present:

| Run | Result |
|---|---|
| as before | `SwapBuffers` 70 to 100 ms at 27.5 s, in every run; at that moment two Windows thread pool workers appear in the process (every run, to within 10 ms) |
| a do-nothing thread started in frame 600 (`THREADAT=600,900`) | the stall is in frame 600; none at frame 900, none at 27.5 s |
| the same in frame 5 | the stall is in frame 7 (52 to 55 ms); none later |
| an idle thread that exists from the first frame on | no stall at 27.5 s (the thread pool workers still appear) |
| a thread started before the video backend exists | stall at 27.5 s as before |
| a polling stall watcher (the first version of the tool) | no stall: the tool's own thread had triggered it in the first frames |

So about 30 s after the start Windows starts thread pool workers in the process (for whom was not determined: they were
idle again within 15 ms), the driver reacts to the first new thread it sees, once, and the reaction costs one swap of 50 to
100 ms. Independent of window mode, sound, force feedback and the game's state, as found in the first pass; not present with
Vulkan.

**Change:** `driver_warmup` in `main_win.cpp` starts a thread that does nothing, keeps it alive across six presents of the
first picture, and ends it, right before the frame loop begins (after the loading picture has gone, with the swap interval
set; earlier, behind the loading picture, it has no effect). The driver's reaction happens there, on a still picture.
`--no-warmup` leaves it out. After: no frame over 29 ms in three races of 82 s, every game picture two refreshes after the
one before (Chicago 2457 of 2457, LA Freeway 2457 of 2457, San Francisco 2456 of 2456).

What the driver does in that wait is not known; trigger, call and wait are measured.

### 3. Vulkan

**The call that blocks is `vkWaitForFences`**, in `begin_cb()` at the first upload of a game frame (the palette), where the
backend waited for the fence of the frame submitted two presents earlier before reusing that frame's buffers:

    Chicago, 6x, 62 s of race: 333 waits of more than 20 ms in the palette upload, 39 in the polygon hand-over;
    average 39 ms, longest 59 ms; `vkQueuePresentKHR`, `vkAcquireNextImageKHR` and `vkQueueSubmit` never over 2 ms.
    Game pictures: 408 after 1 refresh, 1188 after 2, 124 after 3, 136 after 4. 38 % off the pace by more than 3 ms.

With a FIFO swapchain neither acquire nor present waits for the display on this driver; the wait is deferred into the
semaphore the frame's command buffer needs for its swapchain image, and so into that frame's fence. With two frames queued
the fence was released in bursts: nothing for seven frames, then 40 to 60 ms, in the middle of the emulated frame. No
`vkDeviceWaitIdle` or other global wait is in the frame path, and the forced mid-frame submits (a per-frame buffer running
full) are instrumented and do not appear among the slow calls. The implicit layers on this machine (RivaTuner, OBS) are not involved:
the same with `VK_LOADER_LAYERS_DISABLE=~implicit~`.

Measured alternatives (Chicago, 6x, 42 s of race, 1256 pictures):

| Where the wait is | pictures at 2 refreshes | longest frame | emulation over 12 ms |
|---|---|---|---|
| at the next-but-one frame's first upload (before) | 824 | 66 ms | 1554 frames |
| after present, for the frame before (two in flight) | 828 | 61 ms | 52 |
| after present, for this frame (none in flight) | 1243 | 54 ms | 1 |
| **in present, before acquiring: the frame before** (now) | **1254** | **30 ms** | 1 |

**Change:** `present()` waits for the previous frame's fence before it acquires the next image. The wait is then the
frame's pace (it ends with the display's vblank, once per frame, in the present phase); the GPU still renders one frame
while the CPU emulates the next. After: LA Freeway 2456 of 2457 pictures at 2 refreshes, San Francisco 400 % 2458 of 2458.
(`set_debug(16)` / `--gl-debug 16` restores the old behaviour for comparison.)

### 4. How the polygons are drawn, and what it costs

Both GPU backends draw one instance per hardware polygon: four vertices that span the polygon's bounding rectangle (grown by
one arcade pixel above 1x), and a fragment shader that decides per pixel whether it belongs to the polygon.

**Why rectangles.** The V-Unit's rasteriser is not a triangle rasteriser. It walks the polygon scanline by scanline, takes
the leftmost and rightmost edge crossing of each line, interpolates the texture coordinates along those two edges and then
linearly across the line, and fills the pixels whose centre lies in between, with its own rule for which edge pixels count.
A GPU's triangles interpolate over the plane of each triangle and use the top-left rule: a quad split into two triangles
gets a different texture mapping (the kink along the diagonal) and different edge pixels. So the fragment shader repeats
the hardware's walk for its own pixel (`scan()` in `shader_src.h`), and the geometry only has to *cover* the polygon. The
bounding rectangle is the simplest cover: no CPU work per polygon, one instanced draw call per page.

**What shapes there are** (race pictures, at 1x; share of the polygons / of the rectangles' pixels / how much of its
rectangles the shape fills):

| Shape | Chicago | LA Freeway | San Francisco |
|---|---|---|---|
| axis-parallel rectangle | 13 % / 31 % / 100 % | 9 % / 42 % / 100 % | 22 % / 47 % / 100 % |
| triangle (two corners equal, or three in line) | 14 % / 39 % / 9 % | 21 % / 11 % / 16 % | 10 % / 8 % / 25 % |
| convex quad | 18 % / 28 % / 64 % | 31 % / 46 % / 60 % | 17 % / 44 % / 76 % |
| concave quad | 0.3 % / 0.0 % / 15 % | 0.6 % / 0.1 % / 14 % | 0.3 % / 0.1 % / 23 % |
| self-crossing ("bowtie") | 0.1 % / 0.0 % / 6 % | 0.2 % / 0.1 % / 6 % | 0.2 % / 0.1 % / 12 % |
| no area (a line or a point: far objects) | 54 % / 1.8 % / 7 % | 38 % / 0.8 % / 24 % | 51 % / 1.3 % / 8 % |

(draw distance 300 %; at 100 % the shares of the pixels are the same within two points and the polygons without area are
35 / 21 / 27 % of the polygons.) Not all polygons are convex, but the ones that are not are at most 1.4 % of the polygons and 0.1 to
0.2 % of the pixels. The hardware's walk fills them from the leftmost to the rightmost crossing, so on the machine, too,
they are filled as if convex per scanline.

**The measurement** (`QUADSTAT=1`, `POLYLOG=<csv>`: one line per game picture with the polygon count, the shapes, and
rectangle and polygon pixels for 1x to 8x). Averages per race picture, in megapixels, page 896 x 512 arcade pixels (21:9):

| | polygons per picture | rectangles 1x / 6x / 8x | polygons 1x / 6x / 8x | discarded at 6x | polygons / rectangles (average; per picture min .. median) |
|---|---|---|---|---|---|
| Chicago 100 % | 2206 | 2.15 / 82.9 / 147.3 | 1.14 / 41.8 / 74.2 | 41.1 | 50 % (25 .. 49 %) |
| Chicago 300 % | 5000 | 2.20 / 86.7 / 154.2 | 1.16 / 42.6 / 75.8 | 44.1 | 49 % (28 .. 48 %) |
| Chicago 400 % | 5340 | 2.23 / 87.8 / 156.0 | 1.16 / 42.6 / 75.7 | 45.2 | 48 % (25 .. 48 %) |
| LA Freeway 100 % | 2262 | 1.61 / 63.4 / 112.7 | 1.16 / 42.5 / 75.5 | 20.9 | 67 % (53 .. 68 %) |
| LA Freeway 300 % | 5003 | 1.64 / 66.2 / 117.7 | 1.17 / 42.9 / 76.3 | 23.3 | 65 % (52 .. 66 %) |
| LA Freeway 400 % | 5922 | 1.65 / 66.9 / 119.0 | 1.18 / 43.4 / 77.2 | 23.5 | 65 % (53 .. 66 %) |
| San Francisco 100 % | 3464 | 1.42 / 56.7 / 100.8 | 1.17 / 42.8 / 76.1 | 13.9 | 76 % (50 .. 78 %) |
| San Francisco 300 % | 9012 | 1.46 / 60.9 / 108.2 | 1.19 / 43.9 / 78.0 | 17.0 | 72 % (49 .. 74 %) |
| San Francisco 400 % | 11621 | 1.49 / 63.3 / 112.6 | 1.21 / 44.5 / 79.1 | 18.8 | 70 % (48 .. 72 %) |

What follows from it:

* The polygons themselves cover the picture 3.2 times (1.15 Mpx of 0.36 visible), and that number hardly moves with the
  draw distance: what a longer draw distance adds is small on the screen. **The draw distance is paid for by the emulated
  CPU (2.4 to 3.4 times the polygons at 400 %), not by the GPU's pixels (polygons +2 to +4 %, rectangles +6 to +12 %).**
* The pixel work grows with the square of the internal resolution, and the share that is discarded is the same at every
  resolution above 1x (at 1x it is 3 to 10 points lower: no dilation border).
* Chicago is the worst case because of its triangles: 14 % of the polygons, 39 % of all shaded pixels, of which 91 % are
  thrown away. Long thin triangles (the diagonal of a rectangle) are what a bounding rectangle fits worst.

**Could the polygon's outline be drawn instead?** Yes, without touching the result: the fragment shader would still decide
every pixel, the geometry would only stop offering pixels that cannot belong. For that the cover must be conservative: the
convex hull of the four corners (not the polygon: concave and self-crossing ones are filled across), grown by one arcade
pixel (half a pixel of dilation above 1x, the hardware's inclusive right and bottom edge pixels, rounding to pixel
centres), and clamped to the page like the rectangle is now.

* Triangulation: the hull of four points is a triangle or a quad, i.e. 3 to 4 corners, 1 or 2 triangles; grown by a pixel
  with square corners it has at most 8. It can be built in the vertex shader from the same instance data (no CPU cost, no
  change to the draw calls) or on the CPU (four cross products and a sort per polygon; not measured, an estimate is well under 0.1 ms for 5000).
* Transparency, order and edges: unaffected. There is no depth buffer: the order is the order of the instances, and it
  stays one instance per polygon. Transparent texels and the dither pattern are `discard`s in the fragment shader, the edge
  rules are its scanline test; a tighter cover changes none of these, as long as it is a cover. The risk is exactly there:
  a hull that is too tight by a fraction of a pixel drops edge pixels, visible as seams between road pieces. It would have
  to be verified by comparing pictures pixel by pixel against the rectangle version (the headless tool can do that).
* What it would save: the discarded pixels above, 14 to 45 Mpx per picture at 6x (a quarter to a half of the fragments),
  minus the grown border. In time it is less than that share, because a discarded pixel is the cheap kind: it runs the
  scanline test and stops, it does not read the texture, the palette or a replacement. What the GPU's time per megapixel
  actually is, the scaling runs below show.

The renderer has not been changed.

### 5. Scaling: internal resolution 1x to 8x, draw distance 100 / 300 / 400 %

63 races in the real app (OpenGL, fullscreen 3440x1440, 21:9, modern shadows, display sync, autopilot; 33 s of race each,
about 957 game pictures), on LA Freeway, Chicago and San Francisco.

**How the GPU's time is measured, and why it has to be read with the clock.** The first pass measured one timer query from
swap to swap. That also counts the time the GPU waits for the CPU to hand over the next call, so it read 10 ms per picture
at 1x, where the GPU has next to nothing to do. `--perf` now puts a query around each render phase's own calls (polygons,
shadows, latch, present, uploads; columns `g_*` of the csv). And the GPU does not run at a fixed speed: the driver clocks it
to the load. During these runs `nvidia-smi` showed 210 MHz at 1x, about 450 MHz at 3x, 900 MHz at 6x and 1000 to 1150 MHz
at 8x, of 2160 MHz, at 28 to 40 % utilisation in every case and 17 to 37 W. So a phase's milliseconds are milliseconds at
that clock (the same present pass takes 8.4 ms at 1x and 1.2 ms at 8x), and the measure of how much of the card is used is
utilisation times clock: the column "load at full clock".

The columns: emulation per game picture (two display frames; in brackets the longest single frame, which has to fit into
one refresh of 16.7 ms); GPU time per picture by phase; the GPU's state; game pictures that did not come two refreshes
after the one before; 1 % and 0.1 % low of the picture rate (30 is perfect); the longest interval between two pictures
(33.4 ms is perfect).

**LA Freeway, draw distance 100 %** (2201 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 4.1 (3.7) + 1.5 ms | 0.7 + 0.6 + 0.4 + 8.4 = 10.2 (12.3 / 13.4) ms | 37 %, 210 MHz, 17 W: 4 % | 0 of 957 | 27.5 / 27.4 fps | 36.5 ms |
| 2x | 4.3 (3.9) + 1.6 ms | 1.6 + 0.7 + 1.1 + 7.2 = 10.6 (15.2 / 16.2) ms | 36 %, 379 MHz, 18 W: 6 % | 2 of 955 | 24.9 / 19.8 fps | 50.4 ms |
| 3x | 4.1 (4.0) + 1.5 ms | 2.6 + 0.6 + 1.2 + 4.4 = 8.8 (18.0 / 19.2) ms | 35 %, 451 MHz, 19 W: 7 % | 2 of 955 | 24.3 / 20.0 fps | 50.0 ms |
| 4x | 4.1 (5.2) + 1.5 ms | 3.7 + 0.6 + 1.6 + 4.3 = 10.2 (19.8 / 21.1) ms | 33 %, 525 MHz, 20 W: 8 % | 2 of 955 | 24.9 / 20.3 fps | 49.2 ms |
| 5x | 4.1 (4.3) + 1.5 ms | 4.9 + 0.5 + 2.1 + 4.4 = 12.0 (15.7 / 18.7) ms | 39 %, 615 MHz, 21 W: 11 % | 0 of 957 | 28.6 / 28.3 fps | 35.3 ms |
| 6x | 4.2 (3.9) + 1.6 ms | 4.7 + 0.4 + 2.5 + 4.1 = 11.7 (16.6 / 20.7) ms | 36 %, 907 MHz, 24 W: 15 % | 0 of 957 | 27.7 / 24.9 fps | 40.1 ms |
| 8x | 4.0 (3.7) + 1.5 ms | 7.4 + 0.3 + 1.3 + 1.3 = 10.2 (20.6 / 29.6) ms | 32 %, 969 MHz, 35 W: 14 % | 1 of 955 | 25.7 / 20.3 fps | 49.2 ms |

**LA Freeway, draw distance 300 %** (4728 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 8.4 (10.0) + 1.6 ms | 0.8 + 1.0 + 0.4 + 8.3 = 10.6 (13.0 / 16.1) ms | 38 %, 210 MHz, 17 W: 4 % | 0 of 957 | 27.5 / 27.4 fps | 36.6 ms |
| 2x | 8.2 (10.0) + 1.6 ms | 1.5 + 0.9 + 1.0 + 6.2 = 9.7 (14.9 / 16.6) ms | 35 %, 391 MHz, 18 W: 6 % | 3 of 955 | 24.4 / 20.0 fps | 50.0 ms |
| 3x | 8.1 (9.7) + 1.5 ms | 2.6 + 0.9 + 1.2 + 4.4 = 9.1 (18.9 / 26.3) ms | 32 %, 475 MHz, 19 W: 7 % | 4 of 955 | 22.6 / 17.9 fps | 56.0 ms |
| 4x | 8.6 (9.8) + 1.6 ms | 3.9 + 0.8 + 1.6 + 4.2 = 10.6 (20.5 / 22.2) ms | 36 %, 531 MHz, 20 W: 9 % | 1 of 956 | 25.8 / 19.9 fps | 50.2 ms |
| 5x | 8.2 (11.4) + 1.6 ms | 4.7 + 0.7 + 2.2 + 4.4 = 12.1 (18.4 / 22.0) ms | 39 %, 668 MHz, 21 W: 12 % | 0 of 957 | 28.6 / 28.5 fps | 35.1 ms |
| 6x | 8.1 (10.2) + 1.5 ms | 4.7 + 0.5 + 2.0 + 3.2 = 10.4 (16.9 / 24.7) ms | 33 %, 949 MHz, 26 W: 14 % | 0 of 958 | 26.3 / 25.0 fps | 40.0 ms |
| 8x | 8.0 (9.4) + 1.5 ms | 7.7 + 0.5 + 1.2 + 1.2 = 10.6 (21.5 / 31.5) ms | 34 %, 1024 MHz, 35 W: 16 % | 0 of 957 | 26.3 / 25.4 fps | 39.3 ms |

**LA Freeway, draw distance 400 %** (5653 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 9.3 (9.8) + 1.6 ms | 0.8 + 1.0 + 0.4 + 8.3 = 10.7 (13.1 / 13.9) ms | 39 %, 211 MHz, 17 W: 4 % | 0 of 958 | 27.5 / 27.4 fps | 36.5 ms |
| 2x | 9.2 (9.9) + 1.5 ms | 1.6 + 0.9 + 0.9 + 6.2 = 9.8 (15.3 / 16.9) ms | 33 %, 404 MHz, 18 W: 6 % | 2 of 957 | 24.4 / 18.8 fps | 53.2 ms |
| 3x | 9.6 (9.8) + 1.6 ms | 2.6 + 0.8 + 1.2 + 4.3 = 9.0 (18.2 / 23.8) ms | 27 %, 463 MHz, 19 W: 6 % | 4 of 955 | 22.4 / 17.8 fps | 56.1 ms |
| 4x | 9.3 (10.3) + 1.6 ms | 3.9 + 0.8 + 1.5 + 4.2 = 10.6 (20.4 / 28.1) ms | 34 %, 522 MHz, 20 W: 8 % | 3 of 956 | 23.6 / 18.2 fps | 55.0 ms |
| 5x | 9.3 (10.2) + 1.5 ms | 4.7 + 0.7 + 2.2 + 4.4 = 12.0 (14.4 / 19.2) ms | 39 %, 670 MHz, 21 W: 12 % | 0 of 956 | 28.6 / 28.5 fps | 35.0 ms |
| 6x | 9.5 (9.8) + 1.6 ms | 4.7 + 0.5 + 2.2 + 3.6 = 11.1 (15.5 / 22.2) ms | 35 %, 950 MHz, 25 W: 15 % | 0 of 957 | 26.9 / 25.4 fps | 39.4 ms |
| 8x | 9.3 (10.4) + 1.5 ms | 8.6 + 0.5 + 1.2 + 1.2 = 11.5 (27.6 / 31.4) ms | 32 %, 1018 MHz, 35 W: 15 % | 1 of 957 | 25.9 / 20.5 fps | 48.7 ms |

**Chicago, draw distance 100 %** (1866 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 4.3 (6.6) + 1.6 ms | 0.7 + 0.5 + 0.3 + 8.4 = 10.1 (12.3 / 13.7) ms | 37 %, 210 MHz, 17 W: 4 % | 0 of 956 | 27.5 / 27.4 fps | 36.5 ms |
| 2x | 4.3 (5.8) + 1.6 ms | 1.7 + 0.6 + 1.0 + 7.4 = 10.9 (15.2 / 19.3) ms | 37 %, 397 MHz, 18 W: 7 % | 0 of 956 | 27.0 / 25.0 fps | 39.9 ms |
| 3x | 4.3 (5.7) + 1.6 ms | 2.9 + 0.5 + 1.1 + 4.4 = 9.0 (17.4 / 18.1) ms | 28 %, 457 MHz, 19 W: 6 % | 5 of 952 | 21.6 / 18.0 fps | 55.4 ms |
| 4x | 4.4 (6.3) + 1.6 ms | 4.2 + 0.5 + 1.3 + 4.2 = 10.3 (19.2 / 21.9) ms | 34 %, 518 MHz, 20 W: 8 % | 0 of 956 | 26.8 / 25.7 fps | 38.9 ms |
| 5x | 4.2 (5.6) + 1.5 ms | 5.4 + 0.5 + 1.9 + 4.3 = 12.1 (17.2 / 19.5) ms | 39 %, 617 MHz, 21 W: 11 % | 0 of 956 | 28.5 / 27.7 fps | 36.1 ms |
| 6x | 4.2 (6.2) + 1.6 ms | 5.2 + 0.4 + 2.1 + 3.8 = 11.6 (17.5 / 20.2) ms | 36 %, 922 MHz, 24 W: 15 % | 0 of 956 | 27.7 / 25.7 fps | 39.0 ms |
| 8x | 4.3 (6.0) + 1.6 ms | 7.6 + 0.3 + 1.2 + 1.2 = 10.2 (21.1 / 31.1) ms | 32 %, 1147 MHz, 36 W: 17 % | 1 of 954 | 25.6 / 20.0 fps | 49.9 ms |

**Chicago, draw distance 300 %** (4440 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 8.5 (10.3) + 1.6 ms | 0.9 + 0.9 + 0.4 + 8.2 = 10.5 (12.8 / 14.1) ms | 38 %, 210 MHz, 17 W: 4 % | 0 of 957 | 27.5 / 27.2 fps | 36.7 ms |
| 2x | 8.3 (9.8) + 1.6 ms | 1.7 + 0.8 + 0.9 + 6.4 = 10.0 (15.4 / 16.0) ms | 34 %, 408 MHz, 18 W: 6 % | 2 of 956 | 24.3 / 20.0 fps | 50.1 ms |
| 3x | 8.7 (10.1) + 1.6 ms | 2.9 + 0.8 + 1.0 + 4.3 = 9.1 (17.8 / 23.3) ms | 28 %, 486 MHz, 19 W: 6 % | 6 of 954 | 21.9 / 17.9 fps | 55.9 ms |
| 4x | 8.6 (10.1) + 1.6 ms | 4.5 + 0.8 + 1.4 + 4.1 = 10.8 (19.3 / 21.6) ms | 35 %, 510 MHz, 20 W: 8 % | 0 of 957 | 26.9 / 25.7 fps | 38.8 ms |
| 5x | 8.5 (10.0) + 1.6 ms | 5.4 + 0.7 + 1.9 + 4.3 = 12.4 (19.2 / 21.0) ms | 39 %, 662 MHz, 21 W: 12 % | 0 of 958 | 28.4 / 27.9 fps | 35.8 ms |
| 6x | 8.8 (10.6) + 1.7 ms | 5.3 + 0.5 + 1.9 + 3.4 = 11.1 (18.6 / 23.5) ms | 35 %, 940 MHz, 26 W: 15 % | 0 of 957 | 26.6 / 25.4 fps | 39.4 ms |
| 8x | 8.5 (10.7) + 1.6 ms | 8.4 + 0.4 + 1.1 + 1.1 = 11.1 (27.7 / 30.6) ms | 30 %, 1137 MHz, 37 W: 16 % | 0 of 957 | 26.8 / 26.0 fps | 38.4 ms |

**Chicago, draw distance 400 %** (4843 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 8.0 (10.6) + 1.5 ms | 0.9 + 1.1 + 0.4 + 8.3 = 10.8 (13.1 / 17.0) ms | 38 %, 212 MHz, 17 W: 4 % | 0 of 957 | 27.4 / 27.3 fps | 36.7 ms |
| 2x | 8.3 (10.1) + 1.6 ms | 1.7 + 0.9 + 0.9 + 5.9 = 9.6 (15.1 / 19.8) ms | 33 %, 396 MHz, 18 W: 6 % | 0 of 956 | 26.8 / 25.7 fps | 38.9 ms |
| 3x | 8.2 (10.2) + 1.6 ms | 2.9 + 0.9 + 1.0 + 4.2 = 9.2 (17.9 / 24.5) ms | 31 %, 464 MHz, 19 W: 7 % | 4 of 955 | 23.0 / 18.2 fps | 54.9 ms |
| 4x | 8.0 (10.8) + 1.6 ms | 4.6 + 0.9 + 1.4 + 4.1 = 11.0 (20.6 / 25.2) ms | 36 %, 508 MHz, 20 W: 8 % | 1 of 957 | 26.1 / 20.1 fps | 49.6 ms |
| 5x | 8.6 (10.1) + 1.7 ms | 5.3 + 0.8 + 1.9 + 4.2 = 12.3 (19.3 / 21.4) ms | 39 %, 686 MHz, 21 W: 12 % | 0 of 957 | 28.5 / 27.8 fps | 36.0 ms |
| 6x | 8.2 (10.2) + 1.6 ms | 5.4 + 0.6 + 1.7 + 2.9 = 10.5 (19.7 / 24.2) ms | 32 %, 946 MHz, 27 W: 14 % | 0 of 957 | 26.6 / 25.6 fps | 39.0 ms |
| 8x | 8.1 (10.1) + 1.6 ms | 9.2 + 0.6 + 1.1 + 1.1 = 12.0 (25.9 / 30.5) ms | 33 %, 1099 MHz, 37 W: 16 % | 0 of 958 | 26.7 / 26.1 fps | 38.3 ms |

**San Francisco, draw distance 100 %** (3275 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 5.3 (5.3) + 1.5 ms | 0.7 + 0.4 + 0.4 + 8.4 = 10.0 (12.3 / 13.5) ms | 36 %, 210 MHz, 17 W: 4 % | 0 of 955 | 27.6 / 27.4 fps | 36.4 ms |
| 2x | 5.3 (5.7) + 1.5 ms | 1.7 + 0.5 + 1.1 + 8.3 = 11.8 (14.0 / 15.2) ms | 40 %, 346 MHz, 17 W: 6 % | 1 of 956 | 26.6 / 20.2 fps | 49.5 ms |
| 3x | 5.4 (5.2) + 1.6 ms | 2.4 + 0.4 + 1.1 + 4.7 = 8.7 (16.9 / 17.5) ms | 31 %, 443 MHz, 19 W: 6 % | 2 of 955 | 24.0 / 18.2 fps | 54.8 ms |
| 4x | 5.4 (5.3) + 1.6 ms | 3.2 + 0.4 + 1.4 + 4.4 = 9.5 (19.4 / 20.3) ms | 32 %, 530 MHz, 19 W: 8 % | 0 of 956 | 26.4 / 25.7 fps | 39.0 ms |
| 5x | 5.6 (5.3) + 1.6 ms | 5.3 + 0.4 + 1.9 + 4.3 = 12.0 (13.7 / 19.0) ms | 39 %, 488 MHz, 21 W: 9 % | 0 of 956 | 28.6 / 28.3 fps | 35.3 ms |
| 6x | 5.4 (5.5) + 1.6 ms | 4.9 + 0.3 + 2.5 + 4.5 = 12.3 (13.9 / 18.8) ms | 39 %, 763 MHz, 22 W: 14 % | 3 of 956 | 24.8 / 12.0 fps | 83.5 ms |
| 8x | 5.3 (4.9) + 1.5 ms | 6.3 + 0.2 + 1.4 + 1.5 = 9.4 (19.5 / 21.1) ms | 28 %, 1004 MHz, 34 W: 13 % | 0 of 956 | 26.8 / 26.2 fps | 38.1 ms |

**San Francisco, draw distance 300 %** (8640 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 12.2 (10.0) + 1.7 ms | 0.9 + 0.6 + 0.3 + 8.3 = 10.3 (12.7 / 13.7) ms | 37 %, 210 MHz, 17 W: 4 % | 0 of 958 | 27.5 / 27.2 fps | 36.8 ms |
| 2x | 11.9 (10.6) + 1.6 ms | 1.7 + 0.6 + 1.0 + 7.4 = 10.8 (14.4 / 15.3) ms | 38 %, 380 MHz, 18 W: 6 % | 0 of 957 | 27.6 / 27.2 fps | 36.8 ms |
| 3x | 11.8 (12.1) + 1.6 ms | 2.6 + 0.5 + 1.1 + 4.6 = 8.9 (17.5 / 18.2) ms | 31 %, 452 MHz, 19 W: 6 % | 3 of 954 | 23.3 / 18.2 fps | 55.1 ms |
| 4x | 11.6 (9.7) + 1.6 ms | 3.6 + 0.5 + 1.4 + 4.3 = 9.9 (20.2 / 21.6) ms | 33 %, 532 MHz, 20 W: 8 % | 3 of 955 | 23.2 / 17.9 fps | 55.8 ms |
| 5x | 12.1 (10.0) + 1.6 ms | 5.3 + 0.5 + 1.9 + 4.3 = 12.0 (13.8 / 19.5) ms | 39 %, 543 MHz, 21 W: 10 % | 0 of 957 | 28.3 / 27.8 fps | 35.9 ms |
| 6x | 12.0 (10.2) + 1.6 ms | 4.8 + 0.4 + 2.5 + 4.5 = 12.3 (13.7 / 17.8) ms | 39 %, 856 MHz, 22 W: 16 % | 0 of 958 | 28.4 / 27.9 fps | 35.8 ms |
| 8x | 12.1 (10.1) + 1.6 ms | 7.3 + 0.3 + 1.3 + 1.3 = 10.2 (25.5 / 29.0) ms | 31 %, 1014 MHz, 34 W: 14 % | 0 of 958 | 26.6 / 25.8 fps | 38.8 ms |

**San Francisco, draw distance 400 %** (11002 polygons per picture)

| internal | emulation: main CPU avg (longest frame) + sound | GPU per picture: polygons + shadows + latch + present = total (p99 / max) | GPU busy, clock, power: load at full clock | pictures off the 2-refresh pace | 1 % / 0.1 % low | longest interval |
|---|---|---|---|---|---|---|
| 1x | 14.4 (11.1) + 1.6 ms | 1.0 + 0.6 + 0.3 + 8.3 = 10.4 (12.8 / 14.2) ms | 38 %, 210 MHz, 17 W: 4 % | 0 of 957 | 27.4 / 26.7 fps | 37.5 ms |
| 2x | 13.9 (10.1) + 1.6 ms | 1.8 + 0.6 + 0.9 + 7.3 = 10.8 (14.5 / 15.1) ms | 37 %, 383 MHz, 18 W: 6 % | 2 of 956 | 25.7 / 20.8 fps | 48.1 ms |
| 3x | 14.6 (10.8) + 1.7 ms | 2.7 + 0.5 + 1.0 + 4.5 = 8.8 (17.6 / 18.4) ms | 29 %, 468 MHz, 19 W: 6 % | 2 of 956 | 25.0 / 20.0 fps | 50.1 ms |
| 4x | 14.2 (10.1) + 1.6 ms | 3.7 + 0.5 + 1.4 + 4.3 = 9.9 (20.2 / 21.9) ms | 32 %, 553 MHz, 20 W: 8 % | 1 of 957 | 25.5 / 20.3 fps | 49.2 ms |
| 5x | 14.3 (10.6) + 1.6 ms | 5.3 + 0.5 + 1.9 + 4.3 = 12.0 (13.6 / 14.3) ms | 39 %, 554 MHz, 21 W: 10 % | 0 of 957 | 28.8 / 27.9 fps | 35.8 ms |
| 6x | 13.9 (9.9) + 1.6 ms | 4.9 + 0.4 + 2.5 + 4.5 = 12.3 (13.7 / 13.8) ms | 39 %, 861 MHz, 22 W: 15 % | 0 of 957 | 28.7 / 27.6 fps | 36.3 ms |
| 8x | 14.8 (11.1) + 1.7 ms | 6.6 + 0.3 + 1.3 + 1.3 = 9.5 (19.7 / 21.3) ms | 28 %, 1056 MHz, 35 W: 13 % | 0 of 956 | 26.7 / 25.9 fps | 38.5 ms |

Not in the tables: the emulation cannot be split into road, objects and traffic. The game computes all three in one pass
over its object list, and the port has no symbols for the game program; it would take a profile of the emulated program by
address (the headless tool samples it, `PCHIST=1`) mapped onto the routines of the source. What the tables do show is the
sum, and that it follows the polygon count.

What the matrix says:

* **The emulated CPU** costs 4 to 5 ms per picture at 100 %, 8 to 9.5 ms at 300 and 400 % on LA Freeway and Chicago, 12 and
  14.4 ms on San Francisco, independent of the internal resolution. The frame that computes a picture takes up to 10 to
  12 ms of its 16.7 ms. That is the tighter of the two limits: a host with two thirds of this CPU's single-thread speed
  would start to miss refreshes at 300 % on San Francisco.
* **The GPU** is never the limit on this card. Its load, at full clock, goes from 3.6 % at 1x to 14 to 16 % at 6x and 8x.
  The polygons are the part that grows (0.7 to 1.0 ms per picture at 1x, 4.7 to 5.4 ms at 6x, 6.4 to 9.2 ms at 8x, each at that
  resolution's clock); the shadows are 0.3 to 1.1 ms since the first pass; latch and present together 9 ms at 1x and 2.4 ms at 8x, falling
  as the clock rises. The draw distance moves the GPU's numbers by a few percent, as the polygon statistics predicted.
* *(Corrected in the third pass: the late pictures are tied to periodic dips of the GPU's clock, not to its changes as
  such, and the swap call is not the display. See there.)*
* **What is left is pacing, and it is not the same at every resolution.** Game pictures that came a refresh late, of about
  8600 per resolution: 1x: 0, 2x: 12, 3x: 32, 4x: 11, 5x: 0, 6x: 3 (one stall, below), 8x: 3. The late pictures at 2x to
  4x come every 2 to 4 seconds or a multiple of that, in a present that takes one refresh longer, and the GPU time of the
  frames after such a present is twice or half what it was before: the driver has changed the GPU's clock. At 2x to 4x the
  load sits where the driver keeps switching between power states (the clock samples spread over 300 to 650 MHz); at 1x
  it stays in the lowest state and from 5x on it stays up. `glFinish` or `glFlush` before the swap does not change it
  (`--gl-debug 1 / 2`: 6 and 2 late pictures of 955 against 3). This is the driver's power management ("Power management
  mode" in the NVIDIA control panel; "Prefer maximum performance" for `cruisn_usa.exe` is the setting that holds the clock).
  The port does not touch driver settings.
* **The stall of section 2 came back once in the 63 runs** (San Francisco, 6x, 100 %: 66 ms at 27.5 s). The warm-up takes the
  driver's reaction in the other 62, and did in all runs before; why it did not in that one is not known.
* At 8x a display frame takes 29 ms now and then, every 2.4 s in some runs, without a game picture being late: the swap's
  return drifts against the display's vblank while the pictures stay on their refreshes.

So, for 4x, 6x and 8x on this machine: neither CPU nor GPU limits the frame rate. The CPU has a factor of 1.4 to 4 in hand
depending on track and draw distance, the GPU a factor of 6. Where pictures are late, it is the hand-over to the display.

### Next, in order of what the measurements say matters

1. **GPU power states at 2x to 4x** (0.1 to 0.4 % of the pictures late): a driver setting, see above. Nothing in the port
   should try to hold the GPU's clock up with artificial load.
2. **The interpreter's worst frame** (10 to 12 ms of 16.7): the only place where a slower host would lose refreshes. A
   profile of the interpreter on San Francisco at 400 % would be the starting point; nothing has been changed here.
3. **The warm-up's one miss in 63**: an idle thread that stays for the whole session had no miss in a dozen runs either; with as
   few events as this, telling the two apart needs a few hundred starts.
4. **A tighter cover for the polygons** (section 4): saves a quarter to a half of the fragments, which on this card is a
   saving on 16 % load. Worth it for integrated graphics, not here; needs a pixel-exact comparison first.
5. **Vulkan** now paces as evenly as OpenGL (one frame of 45 ms in three races). OpenGL stays the default; the per-phase GPU
   times are OpenGL only so far (Vulkan reports the frame's total, which is a true GPU time there: one command buffer).
6. **The steady cadence's default** is a decision, not a measurement: on, the machine's own slow frames are gone and the
   run differs from the machine from the first rescued frame; off, it is the machine exactly.

## Third pass: the remaining late pictures, input lag, the CPU's worst case, weaker hosts (October 2026)

No general optimisation round. What was left after the second pass, looked at one by one. Two statements of the second pass
are corrected here: the late pictures at 2x to 4x are tied to the GPU's clock, but not in the way described there, and the
"present margin" could not be judged from the swap call at all.

### New in the tools

* `--perf-csv` now carries the frame's timeline on the performance counter: top of the frame loop (the inputs are read
  there), emulation done, present called, swap called, swap returned, and the moment the GPU had finished the frame (a
  `GL_TIMESTAMP` query after the frame's last call, tied to the performance counter once when profiling starts). The GPU's
  time by phase is attached to the frame it belongs to. `<csv>.vblank` holds the display's vblanks on the same clock
  (`platform/vblank_clock`: a thread in `D3DKMTWaitForVerticalBlankEvent`).
* From these: **display cadence** (the first vblank after the GPU had finished the frame that shows a game picture; the
  driver's own swap waits for that vblank), **present margin** (how long before that vblank the GPU was finished) and
  **latency** (from the top of the frame loop to that vblank). This is what can be seen from inside the process; the
  moment the panel actually changes is one scan-out later and is not measured.
* Test switches (never set by the launcher): `--gl-debug 1 / 2 / 64 / 128` (glFinish, glFlush, extra GPU load, frame-ahead
  limit off), `--pace 1 / 2` (pace by the vblank itself, with or without presenting unchanged pictures),
  `--fake-refresh <hz>`, `--cpu-slow <factor>`, `--warmup-kind <n>`, `--pause-at <frame>`.
* Headless, profiling build (`cmake -DC3X_PROFILE=ON`): `PCPROF=<prefix>` writes the instructions per game picture and by
  address, `PCDUMP=<picture>,..` the same for single pictures, `PCTAG=<pc>,<lo>,<hi>` splits the display routine's
  instructions by the class of the object being displayed. `PROFILE=1` (normal build) samples the host.

### 1. "Cruise the USA" at two thirds of the frame rate (a fault of the game)

Reported as stutter at the start of US 101 when reached in the tour, not when chosen directly. Cause: the frame governor.
`INIT_GAMELEG` sets FRAMRATE to 2 (a picture every 3 vblanks at best), and `ALL_JOINUP` sets it to 1 for the race. Every
way into a race runs through both, except the next leg of the tour started from the map screen (`BONUS.ASM`: `CLRI R0 /
STI R0,@DID_TIMED_OUT / CALL INIT_GAMELEG / DIE`). So every leg after the first runs at 19.3 instead of 28.9 pictures per
second, on the machine as well (measured with the machine's timing, `--steady 0`: 200 of 200 frames at 3 vblanks from the
second leg on).

`rom_patches.cpp: cruise_leg_rate` rewrites those four words in the RAM copy to `CALL INIT_GAMELEG / LDI 1,R0 / STI
R0,@FRAMRATE / DIE` (the two instructions it replaces are redundant: INIT_GAMELEG clears DID_TIMED_OUT itself). After: legs
0 to 3 of the tour, 100 % and 300 %: every frame at 2 vblanks. With `steady_cadence = false` the patch is not applied: that
setting stays the machine as it is.

### 2. The late pictures at 2x to 4x: what the GPU's clock has to do with them

The second pass blamed "clock changes". Sampling the clock through the driver (NVML, every 16 ms) did not confirm it: of
9 late pictures in three races none was within 250 ms of a sampled change, and 27 sampled changes had no late picture.
The driver's reading is too coarse and too late. The frames themselves are a better clock: the present pass (the final
blit) of a frame that draws no polygons does the same work every time, so its GPU time is the inverse of the GPU's speed.

Seen that way (Chicago, 3x, 42 s of race per run):

* Every 2.0 s the GPU runs 2 to 3.9 times slower for a few frames, then returns: 19 or 20 such dips per run, 2.0 s apart
  with a deviation of a tenth. The driver tries a lower clock, finds it too low and goes back.
* **All late pictures are at a dip**: 5 of 5, 3 of 3, 4 of 4, 6 of 6 in four runs (of different variants below), while the dips' windows (ten frames
  either side) cover 24 % of the race. About one dip in four costs a picture one refresh.
* At 5x and 6x there are no dips and no late pictures. At 1x the GPU stays in its lowest state.
* Cause or coincidence: with extra GPU load (`--gl-debug 1088`: the present pass four more times, for measuring only) the
  clock stays up, the GPU's time per frame *falls* (3.5 ms instead of 5.1 ms in the median) and no picture is late.

So the trigger is the driver's periodic step down, at loads low enough for it to try. What then makes a picture late is
not simply that the GPU's work no longer fits (it takes 10 to 13 ms in a dip, of 16.7; the same GPU times at 6x cost
nothing). In the runs with a one-frame queue, where it can be told apart, the lost refresh was at the frame in which the
GPU's time halved again (3 of 3): the way back up, not the slow frames.

**Can the port avoid it without a driver profile and without burning GPU time?** Tried, each measured on the display
side:

| Variant (Chicago, 3x) | pictures off the pace | present margin min / median | latency |
|---|---|---|---|
| as before | 5 of 1253 (4, 6 in other runs) | 6.4 / 11.8 ms | 80 ms |
| glFinish before the swap | 1 to 6 | | |
| the frame before finished before the swap (the limit of section 3) | 3 of 1253 | 6.3 / 12.0 ms | 47 ms |
| pace by the vblank, present every refresh | 26 of 1250 | 0.3 / 11.9 ms | 67 ms |
| pace by the vblank, present new pictures only | 74 and 84 of 1255 | 0.0 / 12.1 ms | 33 ms |
| extra GPU load (not a solution) | 2 of 1256 | 6.3 / 11.6 ms | 33 ms |

None of the clean ones removes the dips' cost. Presenting only new pictures looked perfect by the swap call (0 late) and
was the worst on the display: the GPU then finishes around the vblank, sometimes before and sometimes after it. That is
the reason the display-side numbers were built. **Answer: no.** The port can make the dips rarer only by the load it has
anyway: from 5x on (on this card) they do not occur, and 1x is below them.

### 3. Frame queue, present margin, input lag

The timeline of a frame showed something the frame times had hidden: **the NVIDIA OpenGL driver ran four frames behind
the game.** Its thread executes a frame's calls, then waits in its own swap for the vblank; the game's thread meanwhile
hands over further frames and its `SwapBuffers` returns as soon as there is room in that queue.

    as before, 6x:  GPU finished a frame 62.5 ms (median) after its swap was called: 3 or 4 vblanks later
                    from the top of the frame loop (inputs read) to the vblank that shows the picture: 80 ms

Consequences: more than 30 ms of input lag that buy nothing; swap calls that return at times unrelated to the display (the
alternating 11 / 22 ms frame times of the second pass, harmless in themselves); and at 8x, where the GPU's work per frame
is longest, frames whose work ended right on the vblank:

    Chicago 8x, as before: pictures on the display after 1 / 2 / 3 vblanks: 14 / 1227 / 14 (2.2 % off the pace),
    present margin: minimum 0.06 ms, 13 pictures under 2 ms. By the swap call: 1255 of 1255 on the pace.

The second pass' scaling table, which judged by the swap call, did not see these.

**Change (`[video] frame_ahead_limit`, default on; launcher: "Low input lag"):** before a frame is swapped, the GPU must
have finished the frame before it (`glFenceSync` after each frame, `glClientWaitSync` on the previous one before the
swap). The driver is then at most one frame behind. The Vulkan backend has had the same rule since the second pass.

| 75 s per run, OpenGL, 300 % | pictures off the pace on the display | present margin min / 1st percentile / median | latency median |
|---|---|---|---|
| Chicago 8x | 0 of 1707 (before: 28 of 1255) | 6.6 / 8.7 / 13.2 ms (before: 0.06 / 1.6 / 13.6) | 48.7 ms (before 81.5) |
| LA Freeway 8x | 1 of 1706 | 7.3 / 8.5 / 13.1 ms | 48.5 ms |
| San Francisco 8x | 0 of 1707 | 2.5 / 3.7 / 9.5 ms | 44.7 ms |
| Chicago 6x | 0 of 1707 | 7.7 / 9.0 / 11.6 ms | 46.3 ms (before 79.5) |
| LA Freeway 6x | 1 of 1706 | 8.4 / 9.0 / 11.4 ms | 46.0 ms |
| San Francisco 6x | 0 of 1707 | 5.2 / 6.3 / 7.8 ms | 43.2 ms (before 76.3) |
| Chicago 3x | 4 of 1704 (the dips of section 2) | 6.3 / 7.6 / 11.6 ms | 47.4 ms |
| LA Freeway 4x | 5 of 1700 | 0.8 / 7.0 / 11.6 ms | 46.9 ms |
| San Francisco 2x | 1 of 1704 | 5.2 / 5.8 / 8.0 ms | 43.5 ms |

**The margin of a normal frame** is therefore 8 to 13 ms of the 16.7 ms refresh; the first percentile is 6 to 9 ms
(San Francisco at 8x: 3.7 ms, the tightest case measured). Of the remaining 46 ms of latency, 33 are two refreshes: the
driver executes a frame's calls after the swap before it has returned at a vblank, and shows the result at the vblank
after that. The rest is the emulation and the place of the swap call inside its refresh. Waiting for the GPU to finish
*this* frame before going on would take another refresh off, at the price of the CPU standing still while the GPU works;
not done.

### 4. San Francisco at 400 %: where the emulated CPU's instructions go

Profiling build, autopilot, 3280 race pictures; every executed instruction counted by address, and inside the display
routine by the class of the object being displayed. Routines are the call targets of the disassembly; the names come from
the game's source by matching the code (`DIRQ.ASM`, `COLLA.ASM`, the sort in the background module).

| per game picture | 100 % | 400 % |
|---|---|---|
| instructions: median / 99th percentile / maximum | 0.72 / 1.00 / 1.09 million | 2.21 / 2.60 / 2.89 million |
| display (transform, clip, hand polygons to the video hardware) | 52 % | 66 % |
| ...of which objects of class 4 (the track's scenery: buildings) | 28 % | 40 % |
| ...road pieces | 14 % | 19 % |
| ...traffic and racers / player's car / trees and signs | 7 / 2 / 1 % | 5 / 1 / 2 % |
| collision (cars against road pieces and objects: `_obj_coll`, the scans) | 28 % | 16 % |
| sorting the object list by distance (ZSORT) | 7 % | 10 % |
| waiting (delay loop, video FIFO) | 3 % | 2.5 % |
| everything else (game logic, sound commands, text, interrupt) | 10 % | 5 % |

The two halves of the display routine: transforming the vertices (`DISPLAY` / `VECTOR_TRANSFORMATION`, 33 % of all
instructions at 400 %) and clipping and plotting the polygons (`PLOTPOLY`, 29 %).

**What the longer draw distance buys is scenery**: three times the instructions, and the growth is almost entirely the
display of buildings and road, most of it for polygons that end up as a line or a point on the screen (58 % of the
polygons have no area, section 4 of the second pass): 0.38 million instructions per picture become 1.29 million. The
collision code grows by half (0.20 to 0.31 million), the sort from 0.05 to 0.19 million.

**A normal picture and the slowest one** (400 %):

| | median picture (no. 1701) | slowest picture (no. 2393) | difference |
|---|---|---|---|
| instructions | 2 211 491 | 2 889 249 | +677 758 |
| display | 78.2 % = 1.73 million | 66.3 % = 1.92 million | +187 000 |
| ...buildings / road / traffic | 60.9 / 12.3 / 2.4 % | 48.3 / 11.0 / 3.8 % | |
| sort | 12.0 % = 265 000 | 16.0 % = 462 000 | +197 000 |
| collision | 5.2 % = 115 000 | 12.2 % = 352 000 | +237 000 |
| everything else, waiting | 4.6 % | 5.5 % | +57 000 |

The slowest picture is not slow because more is drawn (+11 %). Two things come together in it: the collision code runs
(it is 5 % of the median picture and 16 % of the average one; `_obj_coll` alone is 140 000 instructions more), and the sort has more to do: ZSORT is a bubble sort over the list of active objects, cheap while the
list stays in order and expensive in the pictures in which many objects change their order, with three times the objects
in the list at 400 %. The second slowest picture (no. 2032) is of the other kind: 14 071 polygons, display +380 000.

So the worst frame at 400 % is: the scenery's display as the base load, plus collision and sort in the same picture. With
the clock at x3 these 2.9 million instructions are what `catch_up` has to fit before the vblank.

### 5. Where the interpreter spends the host's time

Sampling profile of the same run (10 386 samples), with the instruction counts of the profiling build:

* TMS320C31 interpreter 79.9 % of the host's time, sound DSP (ADSP-2105) 13.8 %, everything else 6.3 %.
* 5.64 ns per emulated instruction back to back (177 million per second). In the paced app the same work takes about
  7.4 ns: the core does not stay at full clock between the frames.
* **Dispatch: 36 % of the interpreter's time, 2.0 ns per instruction** (the run loop and `execute_one`): by source line,
  the indirect call through the table of 2048 handlers 15 %, the repeat-block check 7 %, the hook filter and comparison
  6 %, opcode fetch and cycle count 3.5 %, loop condition 2 %, trace flag 1.6 %.
* The floating point helpers (`mpyf`, `addf`, `subf`, `int2float`, `float2int`: the DSP's own format, computed bit-exactly
  with integers) 19.5 %.
* The rest is the handlers themselves:

| function | host time (interpreter = 100 %) | calls | ns per call |
|---|---|---|---|
| run (the loop) + execute_one | 36.0 % | 10.6 billion | 2.0 |
| mpyf (helper of the multiply instructions) | 7.5 % | | |
| addf (helper) | 5.9 % | | |
| ldi_ind | 4.2 % | 869 million | 2.9 |
| subf (helper) | 4.1 % | | |
| mpyf3stf | 2.6 % | 307 million | 5.1 |
| ldi_dir | 2.1 % | 377 million | 3.3 |
| lsh_imm | 2.1 % | 566 million | 2.2 |
| fixsti | 2.0 % | 323 million | 3.8 |
| mpyaddf_0 | 1.9 % | 197 million | 5.7 |
| subf3_indind | 1.6 % | 281 million | 3.4 |
| brcd_imm / brc_imm | 1.1 / 0.9 % | 470 / 627 million | 1.4 / 0.8 |

(the handlers' ns per call are without the helpers they call and without the dispatch.) No memory wrapper, bounds check or
endian conversion shows up: memory is reached through a page table of host pointers, one load and one test per access;
the only diagnostic in the loop is the trace flag.

**One change, measured:** the hook filter looked at the low 8 bits of the program counter; with 14 hooks one instruction
in 18 passed it and was compared with all hooks. It now looks at 12 bits. San Francisco 400 %, 8000 vblanks, three runs
each: 37.36 / 37.58 / 37.90 s before, 37.01 / 37.27 / 37.31 s after: **1.1 % faster, about the size of the run-to-run
spread**. Cycles, instructions and RAM hashes of the two builds are identical.

**Would a faster dispatch be worth it?**

(estimates from the shares above, not measured:)

| Option | what it could remove | realistic gain (interpreter) | risk |
|---|---|---|---|
| computed goto / threaded handlers | part of the indirect call (15 %) | 3 to 6 % | MSVC has no computed goto: a second compiler (clang-cl) for the release, or a giant switch; debugging unchanged |
| decode cache (handler pointer per address) | the table index, 1 to 2 % | 1 to 2 % | code is in RAM and patched at start: needs invalidation; small |
| folding the per-instruction checks (repeat block, hooks, trace) into one test | up to 10 % | 4 to 8 % | the repeat-block end test is part of the CPU's semantics: has to stay exact; medium |
| basic-block cache or JIT | most of the 36 % and some of the helpers | 1.3 to 2 times | interrupts are taken between instructions at exact cycle counts, delayed branches and repeat blocks carry state across instructions, hooks stop at single addresses: all of that has to be reproduced; large, and the hardest to keep bit-identical |
| host floating point for the DSP's floats (`USE_FP` exists in the source) | most of the 19.5 % | 10 to 15 % | not bit-exact: rejected |

Nothing here is needed on this machine (the worst frame takes 12 ms of 16.7). For a host half as fast the third row is
the place to start; a JIT is not justified by these numbers.

### 6. The OpenGL warm-up: the mechanism, and a warm-up that checks itself

A thread is started in a chosen frame of the race ("probe"); if the swap stalls there, the warm-up before had not taken
the driver's reaction. 6x, the frame-ahead limit on:

| Before the first frame | probe stalls |
|---|---|
| nothing (`--no-warmup`) | 4 of 4 |
| presents only, no thread | 6 of 6 |
| a work item for the thread pool, then presents | 8 of 8 |
| a thread that ends at once, then presents | 0 of 8 |
| a thread kept alive across the presents (the version of the second pass) | 0 of 12 |
| three threads kept alive | 0 of 8 |

(From the second pass: a thread started before the video backend exists, or behind the loading picture, does not help
either.) So it is the *creation* of a thread, seen by the driver once it presents for real: a new thread attaches to every
DLL of the process, the driver's among them. Work handed to threads that already exist does nothing, which is also why
the stall waited for the thread pool to *grow* at 30 s. How long the thread lives and how many there are does not matter.

The driver's reaction can be seen while it happens: the present right after the thread has started takes 50 to 79 ms
instead of at most two refreshes. That makes a warm-up possible that does not hope: after four presents (the first
presents have a long one of their own, with or without a thread), threads are started, one per three presents, until two
in a row have caused no long present. In 36 of 36 starts: reaction at the first thread, the next two clean, no stall at
the probe. Cost: thirteen presents of the first picture, about a quarter of a second. Why the single thread of the second
pass missed once in 63 runs was not found; the new version would have started another thread in that case, and says in
`--warmup-log` what it saw.

### 7. Other display rates

The game is never made faster or slower than the display sync's rule allows: one emulated vblank per `k` refreshes when
the display's rate is within 6 % of `k` times the machine's 57.93 Hz, the machine's own clock otherwise. Nothing in the
emulator knows the display's rate; the steady cadence counts emulated vblanks.

| Display | k | game speed | game pictures |
|---|---|---|---|
| 60 Hz (59.94) | 1 | 1.036 (1.035) | every 2 refreshes |
| 120 Hz | 2 | 1.036 | every 4 |
| 144 Hz | no sync (2.49 times the machine's rate) | 1.000, machine clock | every 5, now and then 4 |
| 165 Hz | 3 | 0.950 | every 6 |
| 180 / 240 / 360 Hz | 3 / 4 / 6 | 1.036 | every 6 / 8 / 12 |
| 50, 75, 90, 100 Hz | no sync | 1.000 | uneven (2 or 3 refreshes per emulated vblank) |

One assumption of 60 Hz was in it and is gone: the loop counted *presents* to find the refresh in which the next emulated
frame is due. On a 60 Hz display that is every pass. On a faster display the pass that computes a game picture can take
longer than a refresh (10 ms against 8.3 ms at 120 Hz); the present then comes a refresh later, and counting presents the
loop never made up for it. Measured with a simulated display (`--fake-refresh`, VSync off, a wait for the next tick of a
clock at that rate after every present; this display runs at 60 Hz only):

| simulated rate | before: emulated vblanks per second, speed | now |
|---|---|---|
| 60 Hz | 60.00, 1.036 | 60.00, 1.036 |
| 120 Hz | 53.13, **0.917** | 60.02, 1.036 (959 of 959 pictures after 4 refreshes) |
| 144 Hz | 57.93, 1.000 | 57.93, 1.000 |
| 165 Hz | 47.69, **0.823** | 54.78, 0.946 |
| 240 Hz | 50.07, **0.864** | 60.02, 1.036 (942 of 959 pictures after 8 refreshes) |

The emulated frame is now due after `k` passes as before, or earlier when `k - 0.5` refreshes of time have passed since
the last one was started. At 60 Hz nothing changes (time alone is not enough there: the passes do not begin at even
distances, and a rule by time only skipped frames, 29 of 1692 pictures late in a test). Not tested on a real display of those rates. Known limits: the display's rate is read once at the start
(a window moved to another display keeps the old rule until the next start), and a variable-refresh display is treated
as its maximum rate.

### 8. A slower host

`--cpu-slow <n>`: after every emulated frame the loop spins until n times the frame's emulation time has passed (main
CPU, sound DSP and the hand-over to the driver alike). 6x, 70 s per run, on the display side:

| | emulation x 1 | x 2 | x 3 |
|---|---|---|---|
| San Francisco 100 % | | | 0 of 1555 pictures off the pace |
| Chicago 300 % | | 0 of 1557 | 249 of 1418 (18 %) |
| LA Freeway 300 % | | | 173 of 1460 (12 %) |
| San Francisco 300 % | 0 of 1557 | 6 of 1555 (0.4 %) | 685 of 1181 (58 %), the game slows down, the sound runs dry |
| San Francisco 400 % | | 88 of 1522 (6 %) | |

* **The CPU breaks the cadence first**, in the frame that computes a game picture: at half this CPU's speed everything up
  to 300 % still holds and San Francisco at 400 % begins to fail; at a third 300 % fails on every track and 100 % holds.
  (The paced app already runs the interpreter at about three quarters of its back-to-back speed, section 5.)
* **The GPU**: its load at full clock is 16 % at 6x and 4 % at 1x on this card (second pass). A card half as fast changes
  nothing. Integrated graphics of a tenth of this card's speed would be at its limit around 3x and comfortable at 1x and
  2x; there the polygons' bounding rectangles (a quarter to a half of the fragments are thrown away) become worth
  cutting. That is derived from the load, not measured on such a card.
* The frame-ahead limit makes the game wait for the GPU when the GPU is slower than the display, instead of queueing
  frames: on a weak GPU the frame rate then follows the GPU directly.

So on weaker hardware the order is: (1) the interpreter's worst frame at draw distances above 100 %, (2) the GPU's
fragment load at internal resolutions above 2x to 3x on integrated graphics. At the original draw distance and 1x to 2x a
host a third as fast as this one keeps the cadence.

### Answers, in short

1. **GPU clock and the late pictures at 2x to 4x:** yes, but not through "changes" as such: the driver steps the clock
   down every 2.0 s at these loads, and every late picture (18 of 18) lies in such a dip. With the load held up there are
   none.
2. **Without a driver profile:** not by pacing; four variants measured, none removes it, two make it worse. Not needed at
   1x and from 5x on.
3. **Present margin:** 8 to 13 ms of 16.7 ms for a normal frame, 6 to 9 ms at the first percentile (3.7 ms in the
   tightest case). The larger finding on the way: the driver ran four frames behind; limited to one, the input lag falls
   from 80 to 46 ms and the pictures at 8x come on time.
4. **San Francisco 400 %:** the display of the scenery (61 % of a normal picture's instructions); the slowest picture is
   that plus collision and sort in the same picture, not more polygons.
5. **The interpreter:** 36 % dispatch, 20 % float helpers, the rest handlers; 5.6 ns per instruction.
6. **The warm-up:** thread creation is the trigger; the warm-up now repeats until the driver no longer reacts: 36 of 36.
   A proof for all cases it is not.
7. **Weaker hardware:** the CPU first (interpreter, draw distance above 100 %), then fragments on integrated graphics.

## Native blocks for the main CPU (JIT), stage 1 - 4 October 2026

`src/cpu/tms320c3x/tms320c3x_jit.cpp`. Straight runs of instructions are compiled into x86-64 code that sets the program
counter and the cycle count and calls the interpreter's own handler with the opcode as a constant; the fetch, the table
lookup and the run loop's checks are gone. Off by default (`jit_enabled`; headless: `JIT=1`), not offered in the program.

What it keeps, by construction and by test: the same instructions in the same number per time slice (a block only runs
when the slice has room for it), hooks (a block ends before a hooked address), repeat blocks and RPTS (the run loop's
test is emitted after every instruction), changed code (a block is only run while memory holds the opcodes it was made
from). USA, track 1, 400 %, 9,000 frames with the autopilot: every telemetry line and every frame log line identical to
the interpreter's.

What it does not do yet: be faster. 4.27 ms per frame against 4.20: the handlers are the work, and what the blocks save in
dispatch they spend on their own checks. The gain has to come from stage 2, native code for the frequent instructions
instead of calls. By the first byte of the opcode (USA, 400 %): 08 (LDI) 18.6 %, 6A (conditional branches) 9.3 %, 04
(compares) 6.2 %, 01 6.1 %, 09 5.6 %, 0A (multiplies) 5.4 %, 05 (FIX / FLOAT) 5.0 %, 26 and 24 (three-operand float)
7.0 %, 15 (STI) 3.0 %; about 25 instruction types make 85 %. Each has to produce the interpreter's result and status
flags bit for bit; the comparison above is the test for every one of them.

## Native blocks, stage 2 - 4 October 2026

Five steps, each compared with the interpreter before the next (see the test below). Still off by default; in the program
`cpu_jit = true` under `[game]` in cruisn.ini or `--jit 1`, headless `JIT=1` (`JIT=2`: calls of the handlers only).

1. **Checks only where an instruction can tell.** Every instruction has a class (`jit_class`): *plain* (registers and
   constants, an ordinary destination), *memory* (may reach the bus, whose handlers read the program counter and the cycle
   count and may end the time slice), *special* (names ST, IE, IF, IOF, BK, SP, RS, RE, RC: an interrupt may be taken, a
   repeat mode may begin) and *flow* (ends the block). Plain instructions get neither a program counter nor a check; their
   cycles are subtracted in one go before the next instruction that could see the count.
2. **x86 code instead of calls** for the integer instructions between registers and constants (LDI, ADDI, SUBI, CMPI, AND,
   OR, XOR, ANDN, NOT, TSTB, LSH by a constant, the three-operand register forms, NOP) and the conditional branch. The
   flags are computed as the handlers' macros do. ADDI and SUBI with overflow mode set at run time call the handler.
3. **Delayed branches with their three instructions in the block.** 4.7 % of the instructions are delayed branches, and
   the handler ran the three after each of them through the interpreter: 14 % that never saw a block. Now the branch
   decides, the three are compiled like any others, then the program counter is set. Only when the three are plain or
   memory instructions, so nothing in them can take the interrupt a delayed branch holds back.
4. **Memory operands**: direct and indirect (displacement, IR0, IR1, pre- and post-modify; not the circular forms) for the
   same integer instructions and STI. The page's host pointer is looked up as RMEM / WMEM do; a page without one (the
   board's I/O) goes to the handler before anything has been changed.
5. **From block to block.** The blocks of a race are 3 to 6 instructions long, so the way from one to the next counts as
   much as what is in them. After a block the run loop goes straight to the next one when it would have got there with
   nothing else to do (time left, no repeat block, no hook, already compiled, unchanged). This step alone turned the
   attract mode from 9 % slower to 27 % faster.

Main CPU, ms per frame, interpreter -> blocks (headless, 9,000 / 7,000 frames, autopilot):

| | interpreter | blocks | |
|---|---|---|---|
| USA track 1, 400 % | 4.09 | 3.23 | -21 % |
| USA track 6, 100 % | 1.60 | 1.32 | -17 % |
| USA attract | 1.75 | 1.28 | -27 % |
| World England, 400 % | 2.36 | 1.95 | -17 % |
| World Hawaii, 100 % | 1.17 | 1.00 | -15 % |

**The test** (`jitfull.ps1` in the session's scratch files; the same can be done by hand with `JIT=0` / `JIT=1`,
`TLOG`, `RAMDUMP`): in all five runs every telemetry and frame log line is identical and the whole RAM at the end is
identical, byte for byte. It is sensitive: a wrong branch target in step 3 changed the logs within the first seconds.

**What is left, and what is not to be had.** By count (USA, 400 %): about 45 % of the instructions are now x86 code, 35 %
are floating point (ADDF, MPYF, SUBF3, FLOAT, FIX and the parallel multiply-and-store forms), the rest is spread thin
(MPYI, ASH, LDIcond, PUSH / POP, calls and returns, DBcond). The floating point is the larger part of the time and stays
with the handlers: the C3x format (32-bit mantissa, 8-bit exponent, its own rounding and flags) has to be computed in
integer steps to be bit-identical, and code written out by hand would be the same steps the compiler already made of the
handlers. Host floating point would be faster and not identical. So this road ends at roughly a quarter to a third less
CPU time, not at a multiple. A multiple needs whole routines of the game replaced by host code, as the sort in World was
(4.17 -> 2.54 ms).

Known gap: an instruction that overwrites a later instruction of its own block runs the old one once (the block is
checked against memory when it is entered, not in between). Neither game does it in the tested runs; the interpreter
remains the reference and the default.

## Native blocks, stage 3, and the program translated ahead - 5 October 2026

The blocks are the default now (`cpu_jit = true`; `false` is the interpreter, which stays the reference).
(25 November 2026: the option is gone from the game programs, see the last chapter.)

**More instructions as x86 code**: LDIcond with a register or a constant (all conditions, through the condition table),
MPYI (24-bit operands, 64-bit product, V / LV when it does not fit; overflow mode calls the handler), ASH by a constant,
STF and LDF with direct and indirect operands and LDF between registers (FP2LONG / LONG2FP and the N and Z flags), PUSH,
POP, PUSHF, POPF (as `*++SP(1)` and `*SP--(1)` through the same memory path). About 55 % of the executed instructions
are x86 code now; the rest is floating point arithmetic and the instructions that end a block other than the two
branches.

**Translated ahead** (`jit_precompile`): when the game's program is in memory - the machine has found its hooks - every
place a block can start at is collected over the whole code area (the word after each instruction that ends a block, the
target of each branch and call with a fixed address, the vectors, the hooks) and compiled at once: 33,000 blocks in
25 ms for USA, 22,000 in 17 ms for World. Words that are data give blocks that never run. What cannot be found that way
(jumps through registers and tables to other places, repeat blocks, code the game brings in later) is compiled when it is
first reached, as before: about 5,000 blocks over a session. `NOAHEAD=1` in the headless tool turns it off.
This is the nearest thing to a static recompilation these programs allow without giving up exactness: the translation is
made from the program as it is in memory, patches included, and every block is still checked against memory when it is
entered, so a game that rewrites its code is followed.

Main CPU, ms per frame, interpreter -> blocks (same five runs as above, logs and RAM identical in all of them):

| | interpreter | blocks | |
|---|---|---|---|
| USA track 1, 400 % | 4.09 | 3.08 | -25 % |
| USA track 6, 100 % | 1.60 | 1.27 | -20 % |
| USA attract | 1.69 | 1.28 | -24 % |
| World Hawaii, 100 % | 1.18 | 0.96 | -19 % |

(World England at 400 % was measured while the machine was busy: 2.46 -> 2.35; the run before gave 2.36 -> 1.95.)

## Native blocks, stage 4: nearly the whole program as translated code - 5 October 2026

Measured share of the executed instructions that are x86 code of their own (not a call of the interpreter's handler),
`JITSTAT=1`: **USA 96.4 %, World 2.4 96.1 %, World 1.3 95.5 %** (before this stage: 55 %).

What was added, each step compared with the interpreter before the next:

- **A cheaper way from block to block.** A sampling profile showed the run loop itself at 13 % of the host time: every block
  was compared with memory, word by word, each time it was entered. Now every write to a page that blocks have run from is
  counted (`WMEM`; the blocks' own stores to such pages go through the handlers), and a block is only compared again when
  its page's count has moved.
- **Memory instructions keep their books on the bus path only.** The cycle count and the program counter are brought up to
  date, and the time slice's end is tested, only when the operand is not plain memory and the handler has to ask the bus.
- **Floating point.** ADDF, SUBF, MPYF, CMPF, FLOAT and FIX with register, constant and memory operands, the three-operand
  forms with one or two memory operands: the operands are put where the handlers put them (LONG2FP / SHORT2FP written out)
  and the interpreter's arithmetic routine is called directly. The arithmetic itself stays the interpreter's C++: the C3x
  format has to be computed in integer steps to be exact, and that code is the runtime library of the translation.
- **Parallel instructions.** MPYF3 || ADDF3 / SUBF3 (all eight operand orders) and the operation || STF / STI pairs
  (MPYF3, ADDF3, SUBF3, LDF, FLOAT, FIX, LDI), with the handlers' order of the two register updates.
- **What ends a block.** BR, CALL, RETScond, DBcond, DBcondD (with its three instructions, like the delayed branches) and
  RPTB; LDFcond between registers; ASH and LSH by a register (the handlers' macros as routines of their own); NOP with an
  indirect operand.

What still calls a handler (about 4 %): instructions that name ST, IE, IF, IOF, BK, SP, RS, RE, RC, the circular addressing
forms, ABSF / NEGF / RND and a few rare forms, branches through registers, RPTS, IDLE.

Main CPU, ms per frame, interpreter -> blocks. Logs and the whole RAM identical in all eight runs (the five from above,
USA track 9 for 14,000 frames, a World tour with a stage change for 13,000 frames, World 1.3):

| | interpreter | blocks | |
|---|---|---|---|
| USA track 1, 400 % | 4.27 | 2.59 | -39 % |
| USA track 9, 400 % | 3.48 | 2.07 | -41 % |
| USA track 6, 100 % | 1.66 | 1.10 | -34 % |
| USA attract | 1.75 | 1.14 | -35 % |
| World England, 400 % | 2.59 | 1.65 | -36 % |
| World tour, 400 %, 21:9 | 2.32 | 1.45 | -37 % |
| World Hawaii, 100 % | 1.23 | 0.82 | -34 % |
| World 1.3 | 1.17 | 0.79 | -32 % |

(The machine was not idle during these runs; the ratios repeat, the absolute times move by a tenth.)

**Where the time is now** (sampling profile, USA at 400 %): the sound board's CPU (ADSP-2105, an interpreter) about 17 % of
the process, the floating point routines about 20 %, the translated code about 15 %, the run loop under 10 %. The next
step of this kind would be the same translation for the ADSP-2105; for the main CPU what is left is small.

## The sound board's CPU: wait loops counted, not executed - 5 October 2026

A profile of the ADSP-2105 (`DCSPROF=1` in the headless tool: executed instructions by address) shows that it never
rests: 172,696 instructions per frame, its whole clock. 42 % of them in USA (57 % in World) are two loops of three
instructions at 011B and 0121 of the DCS program: copy the play pointer (I7, which the sound output moves) to AR, compare,
jump back. The program waits there until enough of its output buffer has been played.

`adsp21xx_device::run` now recognises such a loop when it is taken: a short backward jump whose loop body only moves
between registers and computes in the ALU / MAC (nothing that reaches memory or has a side effect, no counter condition,
no DO UNTIL end inside). Such a body can change the core registers and ASTAT only; when those are, after one pass, what
they were before it, every further pass of the time slice is the same pass again - interrupts are taken and the host
moves the pointer between slices only. The passes that fit into the slice are subtracted from the cycle count instead of
executed; the remainder of a pass that does not fit runs as always. The time the CPU has is the same to the cycle.

Verified: the complete sound output (4.8 million samples in USA, 4.3 million in World: checksum printed by the headless
tool) and the main CPU's RAM at the end are identical with and without it (`DCSNOSKIP=1`).

| sound CPU, ms per frame | every pass executed | wait loops counted | |
|---|---|---|---|
| USA | 0.79 | 0.54 | -31 % |
| World | 0.76 | 0.40 | -47 % |

**What is left there.** About 108,000 (USA) / 74,000 (World) instructions per frame of real decoding work, interpreted
at about 5 ns each by one large switch. A translation to x86 like the main CPU's is possible; it is a second translator
(another instruction set: ALU / MAC / shifter with their status rules, the address generators with modulo addressing,
DO UNTIL loops with their stacks), and what it could still save is about 0.3 ms per frame.

## The polygon pass: shade only what is seen (OpenGL) - 4 October 2026

**What the user saw.** A short stutter when the initials screen appears and when the next track of the tour opens
(fullscreen 3440x1440, 8x, 21:9). A `--perf` recording of such a session shows it on the GPU: the polygon pass took 20 to
23 ms for the initials screen, for the next track's logo and for the first pictures of the countdown, and those game
pictures stayed three refreshes instead of two.

**Two causes.**
1. The graphics card clocks down. The same 299 quads of the initials screen cost 20.0, 16.6, 13.9, 11.6 and finally
   10.4 ms in the recording, in steps over 0.7 s. A race at these settings is 2 to 5 ms of GPU work per 33 ms; at that
   load the card sits in a low power state and needs a few tenths of a second to leave it. With the GPU kept busy
   (`--gl-debug 15424`: 60 extra window passes per frame, for measuring only) the same scenes cost a fifth. This cannot
   be switched off from the program (and driver settings are the user's). What can be done is to ask less of the card.
2. These scenes shaded far more than is seen. A quad was drawn as its bounding box over the whole page (896 x 512 arcade
   pixels at 21:9, of which 512 x 400 are shown in a 4:3 scene), the fragment shader worked out the edges for every pixel
   of the box, and every layer was shaded in full although the next one covered it: the next track's logo is a cleared
   page, four black triangles of page size and the logo; the countdown that follows is the whole race scene and then
   the same four triangles over all of it.

**What was done** (`gl_backend.cpp`, `shader_src.h`, `MidVUnit::gpu_flush_quads`):
- *Only the shown part of the page.* The rows below the picture are never drawn (scissor), and while the 4:3 picture is
  shown the margins are left out too. The page remembers that it was drawn this way and is then shown as 4:3 whatever is
  asked at that moment; the latch copies only that part.
- *The outline, not the box.* The vertex shader hands on the distance to each edge of a convex quad (pushed out by 1.5
  pixels, more than the shader's border can reach); a pixel outside is dropped before any edge is worked out. The pixel
  positions the shader computes with are untouched, so the picture is the same bit for bit. (Cutting the box with clip
  planes saves more, but the positions interpolated over the cut polygon differ in the last bit and tip pixels that sit
  exactly on an edge or a texel border: 100 to 300 pixels per picture at 2x, 1 to 3 thousand at 1x. Not used.)
- *What a later quad hides is not shaded.* Each quad's place in the drawing order is its depth. The machine now hands
  over a picture's quads and shadow passes together (`IVideoBackend::occlude`, then the draws in the game's order). The
  large opaque quads (no texture, or one without transparent texels; not dithered; convex) first write their place into
  a depth buffer, for the part they cover for certain (outline pulled in by 1.5 pixels, as clip planes). Then everything
  is painted in order with the depth test before the shader (`early_fragment_tests`, no depth written): a pixel passes
  only where no such quad with a later place lies. Same picture, the hidden pixels cost nothing. (Simply drawing in
  reverse order with the depth test does nothing on this driver: a shader that discards gets its depth test late.)

**Verified.** 40 pictures each of the attract mode and a played race start, new against the previous commit: Cruis'n
World at 1x, 2x and 3x, Cruis'n USA at 1x and 2x - the shown picture is identical in all 200 (in 4:3 scenes the margins
of the page, which are not shown, differ: they are no longer drawn). Vulkan against the previous commit: identical.

Polygon pass, autopilot tour (Hawaii, initials, next track), 8x, 21:9, 400 %, FXAA, modern shadows, in a window:

| ms, median (max) | before | now | GPU kept busy: before | now |
|---|---|---|---|---|
| initials screen | 10.5 (22.5) | 6.2 (8.0) | 6.3 | 1.0 |
| next track's logo | 7.8 (21.9) | 5.3 (6.1) | 4.0 | 0.8 |
| countdown over the new track | 10.3 (22.4) | 8.2 (23.7) | 9.5 | 2.1 |
| race | 6.6 (12.2) | 5.4 (20.4) | 4.1 | 2.8 |

The columns "GPU kept busy" are the work itself; the others are what the card makes of it at the clock it chooses, and
they vary from run to run (the card clocks lower when it has less to do, so the median hardly moves).

**Open.** The first pictures of the countdown still reach 20 ms on a card that has just idled through the logo, and
single race pictures do too (one in twenty takes 8 ms and more even with the GPU kept busy, before and after: 743 and
386 of 7,200). The Vulkan backend has the outline test only; margins and hidden pixels are still shaded there. Whether
the user's stutter is gone has to be seen on the user's display.

## The same for Vulkan - 4 October 2026

The three measures of the chapter above (only the shown part of the page; the outline, not the box; what a later quad
hides is not shaded) are in the Vulkan backend too: a depth attachment in the page render pass, an occluder pipeline
(depth only, no colour) and the quad pipeline with the depth test before the shader. The occluder's outline is tested
in its fragment shader in both backends now (OpenGL used clip planes before: gone). Pictures bit-identical to the
commit before: Cruis'n World 1x and 2x, Cruis'n USA 1x and 2x, soft shadows, each 40 pictures.

One thing was different in Vulkan: copying only the shown part of the page (an image copy with an offset) took 3.5 ms
at 8x where the whole page takes 0.3 - not the fast path on this driver (RTX 3060). The page is copied whole; the
margins that were not drawn are simply not shown.

Vulkan has no timers per pass, only the GPU time of the whole frame, and at this load that is mostly the card's clock
state. Autopilot tour, 8x, 21:9, 400 %, drawing frames, median (99th percentile, maximum):

| ms | commit before | now |
|---|---|---|
| initials screen | 0.96 (6.05, 6.74) | 1.98 (7.13, 7.26) |
| next track's logo | 0.81 (6.43, 6.43) | 1.77 (7.87, 7.87) |
| countdown over the new track | 0.58 (7.60, 7.60) | 1.13 (1.26, 1.26) |
| race | 1.22 (1.40, 3.66) | 1.25 (2.05, 4.74) |

The heavy pictures of the countdown are gone (7.6 to 1.3 ms); the race is the same; the 2D scenes read 0.4 to 1 ms
higher at a level of 1 to 2 ms. On the selection screen (8x): commit before 1.13 ms, now 1.56; with the depth test
switched off 1.64, with depth test and occluders off 1.40 - so the extra is not those two, and it is within what two runs
differ by. Not isolated further; nothing of it is visible.

## A systematic pass over both games - 4 October 2026

Asked for: better speed, less memory or shorter loading with the game unchanged, each change measured and compared with
the version before. Everything below is on the usual machine (RTX 3060, display 60 Hz), the user's settings unless said
otherwise: 8x, 21:9, draw distance 400 %, FXAA, soft shadows, JIT.

### Where the time goes (baseline, `--perf`, 60 s of an autopilot race)

| per displayed frame, average / maximum ms | Cruis'n USA (track 1) | Cruis'n World (Hawaii) |
|---|---|---|
| main CPU (translated to x86) | 4.17 / 8.49 | 2.17 / 8.08 |
| sound CPU (on its own thread) | 0.70 / 1.60 | 0.50 / 5.54 |
| handing polygons to the driver ("gpu feed") | 0.01 / 0.39 | 0.29 / 6.41 |
| the pacing wait (display sync) | 11.43 | 13.28 |
| present | 0.11 / 0.92 | 0.14 / 2.27 |
| frames over 20 ms | 0 | 0 |
| draw calls per game picture | 1 - 17 | about 440 - 620 (soft shadows: each car's shadow is its own three passes between the polygons) |

Headless, CPU only (`jbench.ps1`, best of one round): USA 400 % 2.62 ms per game frame (interpreter 4.33), World 100 %
0.84 ms (1.22).

**Loading.** The arcade's power-up tests run unseen behind the loading picture: USA 1355 frames in 1.37 s (1.0 ms a
frame), World 208 frames in 0.87 s (4.2 ms a frame: the program is being copied and checked, nothing is translated
yet). With Vulkan USA took 1.78 s. The ROMs (two zip files, 16 MB each) and the OpenGL set-up are a few tenths more.

**Memory.** The emulator itself is small: 50 MB headless, 97 MB with the CPU renderer. With a GPU renderer the working
set is 166 MB at 1x and 8x alike; the private commit is 220 MB at 1x and 956 MB at 8x / 21:9, which is the driver's
copy of the page images (7168 x 4096 pixels, two pages, the display copy, two depth buffers). Measured on the way: the
test build had a replacement pack of 175 pictures in `textures/replace`, and that alone was 1 GB on load and 1.1 GB
more on the GPU upload - every picture takes a whole layer of the pack's finest size (docs/TEXTURES.md, limitation 1).
An atlas is the fix; not done here.

### What was changed

1. **No GPU work for frames nobody sees** (`MidVUnit::gpu_hidden` / `gpu_show`). During the fast boot every frame
   still uploaded the CPU-drawn page (about 1 MB a frame, 1.3 GB in all) and latched a picture for a display that
   showed the loading screen. Now the hidden frames only note what they changed, and the first attract picture is sent
   once. USA on Vulkan: boot 1.78 s -> 1.37 s; on OpenGL 1.37 -> 1.38 s (the driver did that work on its own thread);
   World 0.87 -> 0.89 s (noise). Pictures of the attract mode and the first race identical to the commit before, both
   games (40 each).
2. **The boot's time is in the `--perf` summary** ("fast boot: N frames in X s").

### Looked at and not changed

- **The World draw calls** (440 - 620 a picture with soft shadows): a shadow is drawn where the game draws it, between
  the polygons under and over it, so the quads before and after it are separate batches. Drawing all shadows in one
  pass would need their place in the order kept by depth, as the occluders do now: a larger change than this pass
  allows. Cost today: 0.3 ms of CPU a frame on average, 6 ms once in 60 s.
- **The main CPU at 400 %**: 4 ms a frame of translated code; the next step is the display routine in native code
  (section "Cruis'n USA at 400 %"), not a small change.
- **Depth buffers at 8x** (234 MB of private commit since the occluders): commit, not resident memory; a 16 bit depth
  buffer would halve it at the price of a clear every 15 pictures. Not worth the change.
- **The game's own cadence at 400 %** (USA: one picture in twenty takes three refreshes) is the emulated CPU's clock,
  section "Game cadence with a longer draw distance"; not a host bottleneck.

### Tests run

Pictures of both games against the commit before (above); the JIT identity test (`jitfull.ps1`: five races of both
games, telemetry lines and the RAM at the end, translated against interpreted): all five identical, USA track 1 at 400 % 4.16 -> 2.52 ms a frame, England at
400 % 2.46 -> 1.53 ms.

## Native blocks, stage 5: MPYF written out, and where the main CPU's time is now - 4 October 2026

A sampling profile of the headless emulator with the translated code (USA track 1 at 400 %, 976 samples; World
Hawaii at 400 %, 813):

| share of the process | USA | World |
|---|---|---|
| the translated code itself | 23 % | 21 % |
| the run loop around the blocks (`tms320c3x_device::run`) | 13 % | 11 % |
| the floating point routines the blocks call: `mpyf` / `addf` / `subf` / `int2float` / `float2int` / `fixsti` | 9.4 / 7.9 / 5.7 / 3.4 / 0.6 / 4.3 % | 9.7 / 7.6 / 5.7 / 1.6 / 0.6 / 3.1 % |
| the sound CPU (its own thread in the game) | 10 % | 12 % |
| the rest (handlers still called, the machine, the raster) | 15 % | 20 % |

So about 40 % of the main CPU's time is the C3x floating point arithmetic, done bit-exactly with integers.

**MPYF is now written out** (`emit_mpyf` in `tms320c3x_jit.cpp`): the interpreter's algorithm instruction for
instruction - the zero operands, the 24 x 24 bit product, the normalisation, under- and overflow, the flags - in the
block instead of a call of the routine. `JITFLOAT=0` (headless) keeps the call, for comparison. Identity test: five
races of both games, telemetry and RAM identical. Gain: USA track 1 at 400 %, 2.354 -> 2.318 ms a frame (1.5 %).

**What that says.** The call was not the cost; the arithmetic is. Writing ADDF and SUBF out the same way would give
the same little. A real gain needs a *cheaper bit-exact algorithm* for the three routines - fewer data-dependent
branches (the normalisation by `lzcnt` and shifts without the case split, the over- and underflow folded into one
compare each), which is a rewrite of the routines themselves, to be proved against the present ones on all edge cases
and some hundred million random operands, and then used by the interpreter and written out by the translator alike.
Estimated at 10 - 20 % of the main CPU's time. Not started.

**And what it means for the user's settings.** The main CPU takes 2.3 - 4.2 ms of a 16.7 ms frame; the GPU at 8x
takes 5 ms in the median and 12 ms at the 99th percentile. More native code moves the first number; what decides
whether a frame is late at 8x is the second.

## Both programs fully translated - 25 November 2026

Asked for: no interpreter in the game. Design and tests: [RECOMPILATION.md](RECOMPILATION.md). Headless, 6000 frames of
an autopilot race, `CPUTIME=1` (ms over the run; i5-13600K):

| | main CPU interpreted | translated | sound CPU interpreted | translated |
|---|---|---|---|---|
| USA track 1, 100 % | 12327 (2.05 a frame) | 7191 (1.20) | 3752 | 3263 |
| USA track 1, 400 % | 27818 (4.64) | 14566 (2.43) | 3813 | 3250 |
| World Hawaii, 100 % | 7805 (1.30) | 4698 (0.78) | 2840 | 2624 |
| World Hawaii, 400 % | 14933 (2.49) | 8340 (1.39) | 2823 | 2593 |

(The sound CPU's interpreter was 3250 ms in USA before its loop was split into routines for the translator; the
translated code is as fast as that interpreter was.)

**The steps, USA track 1 at 100 %, main CPU:**

| | ms | instructions the interpreter still ran |
|---|---|---|
| the blocks as they were (stage 5) | 7630 | 207 million of 1990 million: 111 outside the program RAM (the routines in the CPU's own RAM), 84 after delayed branches, 11 at the ends of time slices |
| everything in blocks | 7800 | 0 |
| ...and block linked to block | 7190 | 0 |

Putting the last tenth of the instructions into blocks cost time at first: the run loop, not the interpreter, was the
expensive part (15 % of the process in the sampling profile: look the block up, compare its page count, test the repeat
mode, the hooks, the cycle count - 330 million times). With a block's end jumping to the next block's entry
(`m_jit_entry`) the run loop is entered 42 million times; most of what is left is the end of a time slice (12 million
one-step blocks) and repeat blocks whose first pass finds a block that was not cut for them (22 million).

**In the game** (`--perf`, window, OpenGL, 2x, 21:9, draw distance 400 %, USA track 1, autopilot): 60.0 fps, main CPU
3.1 to 4.5 ms and sound CPU 0.65 to 0.74 ms per displayed frame in the race, no frame over 17.2 ms.

**Translation time.** The game program: 33,016 blocks in 30 ms when the program is in memory. The sound program:
about 5,500 blocks over the first seconds (8,300 in 6000 frames: the DCS program loads code and tables into the same
memory, and a block that finds its words changed is made again).

## A tester's report: "scenery stutters in Cruis'n USA, not in Off Road Challenge" - 28 November 2026

The report: the car is fine, the scenery moves in steps, a headache; perspective-correct textures on or off makes no
difference; not in Off Road Challenge. The tester's display rate and settings are not known.

Measured here (60 Hz display, package of 27 November, defaults, autopilot race), **no fault found**:

- Pictures per display frame (`--perf`): Cruis'n USA in the race 1714 of 1715 pictures after 2 display frames; Off Road
  Challenge 2066 of 2071. With `--fake-refresh 144` both games alike: a picture every 5 refreshes, now and then 4 (no
  display sync at 144 Hz, see "Other display rates").
- The game's own time step (headless, `NFLOG=1 STEADY=3`): NFRAMES 2 in every race frame.
- 80 consecutive frames of each game (`--shot-seq 80`), mean change from one picture to the next: Cruis'n USA 10 to 16
  grey levels, evenly, no alternation of large and small steps, the same with `--steady 0`; Off Road Challenge 2 to 7.

So the pacing is even, and what differs is how far the scenery moves between two pictures: both games draw 28.5 to 30
pictures a second, and Cruis'n USA's roadside moves three to four times as far per picture as Off Road Challenge's.
That is the arcade game; on a large or fast display it reads as steps. My reading, not confirmed with the tester.
What would change it is more pictures: the game at one picture per vblank ("Smooth frames" above, withdrawn because the
game's sequences then run twice as fast) or pictures between the game's. The latter was built the same day at the
user's request: GRAPHICS.md, "Pictures in between" (`[video] interpolate`, on by default, all three games).

**Its cost, and the schedule** (28 November 2026, after the user's report of 48.7 frames a second in Cruis'n World in
fullscreen at 8x, 21:9, 600 %). In the first version the frame that showed a picture in between had, one after the
other on this thread and then on the renderer: the game's own work for the next picture (8 ms), the matching
(4.9 ms), the picture in between (a whole scene) and, because any write to the video RAM or palette hands pending
polygons to the renderer, the game's next scene as well - and the frame after had nothing. Now the matching and the
picture in between are done a vblank ahead, at the line the picture is taken at and before the game works
(`MidVUnit::run_frame`, `interp_match`): one scene for the renderer per refresh, and it works while the game does.
Numbers: GRAPHICS.md, "Pictures in between". `recomp.log` has this thread's time for both after every session.
Still to ask the tester: the display's rate (50 / 75 / 100 / 144 Hz get no display sync and uneven pictures) and the
"pace:" line of `recomp.log`.

**The evening's changes and their cost** (28 November 2026). Three things came on top: under the moved polygons of a
picture in between the new picture's solid polygons are laid, so that a gap shows no backdrop (two depth-only passes
and one pass that is shaded in the gaps only, GRAPHICS.md); Off Road Challenge has its scenery up to the draw
distance (four to ten times the polygons at 600 %: 4,000 to 7,400 a picture in El Paso); Cruis'n USA keeps the verge
beside the road in the margins. Same measurement as above (8x with supersampling, the user's settings, a window, 27
seconds of a race): a new frame at every refresh in all three games (Cruis'n World 2,457 of 2,457, Cruis'n USA 2,458
of 2,458, Off Road Challenge 2,449 of 2,449 in El Paso); frames over 1.25 x the median time: Cruis'n World 248 of
1,598 with 99 % below 24.5 ms - as before these changes - and none in the other two. Fullscreen is still not measured.

## A new option that cost the frame rate: the shadows' depth test - 29 November 2026

Reported by the user for the package of 10:17: the whole surroundings moved "ruckelig, in größeren Abständen".
Not what I looked at first (the sky's place between whole pixels, the evenness of saved pictures - all even): the
pictures were right and did not reach the display in time. `scene_depth` (docs/GRAPHICS.md, "Cars behind the
ground and the scenery") tested every piece of shadow against every painted polygon.

| Cruis'n World, Hawaii, the user's settings (8x, 21:9, 600 %, pictures in between), 110 s | main thread per displayed frame | gpu feed | a picture in between, drawing | refreshes per presented frame: 0 / 2 / 3 / 4+ |
|---|---|---|---|---|
| without the option (two runs) | 9.0 ms | 0.4 ms | 1.0 ms | 2 to 4 / 3 to 4 / 0 to 1 / 0 to 3 |
| the first version | 14.5 ms | 3.2 ms | 5.7 ms | 13 / 13 / 2 / 2 |
| with the cells (`painted_index`; three runs, the last from the package) | 9.5 ms | 0.7 ms | 1.5 ms | 2 to 5 / 1 to 3 / 1 to 2 / 1 to 2 |

How it was found: the user's own `recomp.log` (55.58 game frames a second in World, "drawing 3.00 ms a picture"
where the session before had 0.47), then `--perf` with and without `--scene-depth 0`, then counters around
`car_draw` and `shadow_hidden` (570,000 calls of the latter in 1,000 frames, 5 s).

For the next option: `perf_spikes.log`'s line "on the display: refreshes per presented frame" is the measure. The
loop's own frame times alternate between a game picture (about 20 ms: the program, the matching) and a picture in
between (1.5 ms) and say little by themselves; "1 % low" in `perf.log` was 44 fps in a run that missed 2 refreshes
of 6,353. What remains in World at these settings without the option: three or four loop iterations of 25 to 28 ms
in a minute of racing (the game's picture and the matching together; "finding the polygons", longest 18 to 23 ms).
Not looked into.

## The HUD's blended panels, and a slow run found beside them - 29 November 2026 (evening)

The package of 20:21 draws Off Road Challenge's speed and gear panels blended (OFFROAD_STATUS.md, "The speed and gear
displays"). Cost, from a copy of `RELEASE`, 90 s each, the user's rendering settings (6x, supersampling 2, texture
filter, pictures in between, OpenGL; FFB off), `perf_spikes.log`, refreshes off the pace:

| | settings file | off the pace |
|---|---|---|
| Off Road Challenge, El Paso | test file with the user's `[video]` | 0 of 5,148 |
| Cruis'n World | the same | 4 of 5,156 |
| Cruis'n USA | the user's own (window) | 0 of 5,158 |
| Cruis'n USA, `--track 1` | the user's own | 4 of 5,157 |
| Cruis'n USA, `--track 1` | the user's own, `steady_cadence = true` | 4 of 5,159 |

All three: 0 blocks missing in the module.

**Open, found on the way, not caused by this change** (the package of 19:25 does exactly the same): Cruis'n USA with
`--track 1` and the *test* settings file (the user's `[video]` section, everything else on its defaults - no
`dsp_thread = 0`, no `fast_boot`, no `[controls]`) was far off the pace: refreshes per presented frame 0:798 1:2837
2:802 3:108 4+:110, `perf.log` 44 to 55 frames a second, "emu" 17 to 21 ms a frame of which "cpu" 10 to 12 ms,
7,300 to 9,500 polygons a frame. With the user's own file the same track has 5,680 polygons a frame and "cpu" 7 ms.
`steady_cadence` and the draw distance (500 / 600 %) were ruled out as the difference. Not looked into further:
which default it is, where on the track the 9,500 polygons are, and whether a player meets that place.

## Both renderers, all five games - 17 December 2026 (night)

A pass over OpenGL and Vulkan in every game, as California Speed's before it (docs/CALSPEED.md): where the time
goes, what can be had, which renderer is ahead. RTX 3060, the user's `[video]` section in a hidden 1280 x 960 window
with internal resolution 8x and supersampling off (their 4x with supersampling at 1440 lines is 8x), 21:9, draw distance
400 %, modern shadows, replacement textures, vsync off.

**The measure.** Game frames a second with nothing holding the game back (`--bench` on the V-Unit games, `--shot` on
Exotica and California Speed), over the same scripted run, with a picture at fixed frames from every run. At 8x the
V-Unit games and California Speed are limited by the graphics card in such a run, so the number moves with the
renderer's cost; 58 a second is what the game needs. Two other measures were tried and dropped:
* OpenGL's timer queries per phase (`--perf-csv`, g_poly / g_shadow): with hundreds of short scopes a picture they
  under-count (Cruis'n World with modern shadows "7.9 ms", with the arcade's shadows "11.7 ms" - the opposite of
  what the frame rate says).
* `nvidia-smi`'s load at the game's own pace: not comparable between the two interfaces (Cruis'n World OpenGL 68 %,
  Vulkan 39 %, at the same throughput) and it moves with the card's clock (Exotica runs at half clock).

| frames a second, 8x | OpenGL before | OpenGL now | Vulkan before | Vulkan now |
|---|---|---|---|---|
| Cruis'n USA | 189 | 189 | 187 | 187 |
| Cruis'n World | 155 | 165 | 146 | 155 |
| Off Road Challenge | 211 | 219 | 204 | 217 |
| Cruis'n Exotica | 127 | 128 | 120 | 121 |
| California Speed | 107 | 123 | 113 | 129 |

**What was changed** (all pictures of these runs identical before and after, both renderers; also California Speed at
1x 21:9 and 3x 4:3, Cruis'n World at 1x, Off Road at 3x 4:3; every run 0 blocks missing):
* California Speed, both renderers: hidden pixels are dropped before the shader runs (CALSPEED.md, "Depth floor").
  Present 20.4 -> 13.2 s (OpenGL), 15.7 -> 9.2 s (Vulkan) over 6000 frames.
* California Speed, Vulkan: a blended draw reads the page as its input attachment instead of a copy (earlier the same day).
* V-Unit games, both renderers: a batch of shadow quads that cover no pixel (all corners in one row or column: a car's
  shadow at the end of the draw distance) no longer runs the three shadow passes (`IVideoBackend::shadows_empty`).
  52 of 259 shadow batches in a Cruis'n World race picture.
* Exotica's program writes the "ended after N frames ... in the machine ... in the present" line California Speed's has.

**What was measured and left** (so that nobody tries it again without a new idea):
* The occluder pass (`occlude`) pays: without it Cruis'n USA 162 instead of 189, World 133 instead of 160.
* A tighter cover than the bounding rectangle (section 4 above): a rectangle with half as much area again costs 7 %
  (USA 189 -> 176, World 160 -> 149), so the outline instead of the rectangle would give 3 to 7 %. But the picture
  changes with the rectangle (0.45 to 0.8 % of the pixels: `v_pos` is interpolated over it, and the pixels at an edge go
  by its last bits). Not worth new seams.
* Replacement textures cost about a fifth of the polygon time in USA (twelve texel reads and an anisotropic one per
  pixel for the palette correction). Left: it is the feature.
* Cruis'n World's soft shadows, the largest item left that night: done the next morning, see below.
* Exotica is limited by the emulated machine, not by the card: 1x and 8x take the same 27 s for 4000 frames, the
  present 0.3 s. The Zeus shader writes its depth per pixel like the Voodoo's did; a depth floor would lower the
  card's load (35 % at half clock) and no frame rate. Open, small.
* California Speed in Vulkan still begins a render pass per draw (131 a frame). Open, small.

**Which renderer.** OpenGL and Vulkan draw the same pictures. OpenGL is ahead in the V-Unit games and Exotica by 1 to
6 % (the Vulkan path spends more of the main thread on handing over: World "gpu feed" 1.2 against 0.9 ms a frame),
Vulkan in California Speed by 5 %. Nothing here is a reason to change the default (OpenGL).

## Soft shadows prepared together - 18 December 2026

Cruis'n World with modern shadows at 400 % draw distance: 165 frames a second unpaced at 8x against 226 with the
arcade's shadows (section above). A race picture has some 170 shadow batches that reach the page, nearly all one quad
of a far car, each followed by that car's polygons.

**Where the time went** (OpenGL, switches in the shadow pass for the test, removed again):
* the shadow passes left out, the polygons still split into 260 runs: 226 - the splitting costs nothing in OpenGL;
* without the composite on the page, or with it on one pixel: 162 - the page's pixels cost nothing;
* at 1x 237 against 260 without shadows - what costs grows with the page, though the masks are 2x at most;
* all masks of a flush made in one go (wrong picture where shadows overlap): 219.
So it is the change of render target, three a batch, away from the 8x page and back; some 9 microseconds of the card's
time each, 4.5 ms a game picture. Not the 49 reads of the blur: 1,400 pixels a batch.

**What was built** (`IVideoBackend::shadows_ahead`, `ShadowPlan` in video_backend.h, `shadow_round` in both backends):
the machine works out a flush's shadow batches before it paints anything (with scene_depth the hidden ones are left
out by what is painted before them, so the order is walked once more for that) and announces them. The backend has
16 pairs of masks ("layers") beside the old pair. When the first announced batch comes, all of them are given a layer
in which their rectangle touches no other batch waiting there; each layer's mask takes the quads of all its batches at
once, and each batch is blurred into the layer's second mask with its own scissor - the same primitives, viewport and
rectangles as alone, so the same pixels. A batch then only darkens the page. Two changes of target a layer in use
instead of three a batch. A batch no layer is free for, or one that was not announced (the pictures in between),
takes the old path with the old pair of masks. Hard shadows (softness below 10) have masks as large as the page and
no layers: they take the old path and are as fast as before. The layers take 32 masks of twice the arcade's size:
60 MB at 21:9.

Vulkan needed a second thing: every use of a page was a render pass of its own (260 runs of polygons, 170 shadows).
A page's render pass now stays open from one use to the next and is ended by what cannot stand inside one - another
render pass, a barrier, a copy, the end of the command buffer (`close_pass`, through the call macros at the top of
vk_backend.cpp). With the layers alone Vulkan reached 167, with this 199.

| frames a second unpaced, 8x 21:9 | OpenGL before | now | Vulkan before | now |
|---|---|---|---|---|
| Cruis'n USA | 189 | 186 | 187 | 189 |
| Cruis'n World | 165 | 202 | 155 | 200 |
| Off Road Challenge | 219 | 224 | 217 | 222 |
| Cruis'n Exotica (4000 frames, s) | 31.3 | 32.2 | 33.0 | 33.7 |
| California Speed (6000 frames, s) | 48.9 | 48.5 | 46.4 | 46.3 |

(USA, Exotica and California Speed within what two runs differ by; Exotica and California Speed do not use these paths.)
Other settings, World / Off Road / USA: 1x Vulkan 224 -> 237 / 415 -> 464 / 229 -> 231; 3x 4:3 softness 20 without
scene_depth Vulkan 230 -> 250 / 424 -> 446 / 233 -> 235, OpenGL 245 -> 247 / 423 -> 435 / 236 -> 237.

**Checked**: 44 pictures identical to the build before, both renderers - the five games at 8x 21:9 (20), and World,
Off Road and USA at 1x, at 3x, with hard shadows, and at 3x with softness 20 and scene_depth off (24). 0 blocks
missing. Vulkan's validation layer (SDK 1.4.370, installed for this; `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation`,
`VK_ADD_LAYER_PATH` the SDK's Bin, `VK_KHRONOS_VALIDATION_LOG_FILENAME`): no message in any of the five games, nor with
`VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true` - after the one it found: the mask passes' dependency lacked the read
access the loading pass needs.

**Open**: hard shadows in Cruis'n World (160 frames a second, as before); the 24 frames a second still between soft
shadows and none.

## Exotica without the board's rasteriser - 21 December 2026

The user: "gucke bitte noch mal wie du die performance von exotica verbessern kannst". The section above had Exotica
limited by the emulated machine (1x and 8x the same time). Sampled (`exotica_headless` PROFILE=, the game program's new
`--profile <from>,<to>`, as California Speed's): in a race 77 % of the host's time was MAME's rasteriser -
`render_poly_8bit` 36 %, the texel reads 13 %, `zeus2_write_pixel` 13 %, `scale_factor` 8 %, `render_triangle` 6 %. With
the GPU renderer that picture is never shown: the GPU draws every polygon again at the internal resolution
(zeus2_gpu.cpp).

**What the game reads back.** Register 2 (`frame_read`) is the only way the CPU reads the frame buffer. Counted over a
boot, the attract mode and a race (9000 frames): reads only in frames 7 to 1148, the power-up's tests; none after.
`RASTER_OFF=1300` (new in the headless tool): the game's RAM at frames 3000, 6000 and 9000 of an autopilot race on Las
Vegas identical to a run that draws.

**What was built** (`zeus2_device::m_draw_pixels`, the same idea as California Speed's `set_software_raster`): with a GPU
sink attached the polygons are not rasterised while it is off; clears and the host's writes still go to the frame
buffer (the latch puts host-drawn rows over the GPU's page, the power-up's screens). The game program
(main_zeus2_win.cpp) keeps it on until 600 frames have passed without a read, while TEST is held, without the GPU
renderer, after a restart, and with `--software-raster 1`; a read switches it on at once.

| 6000 frames from the power-up, unpaced, the user's settings (OpenGL 4x, 21:9, no_lod, draw distance 400 %) | whole | machine |
|---|---|---|
| before (`--software-raster 1`) | 50.7 s | 47.1 s |
| now | 24.5 s | 20.8 s |

8000 frames with a picture every 40 (OpenGL): 165 -> 129 s; 6000 with Vulkan, a picture every 100: 88 -> 62 s (the
pictures' saving is in those). **Checked**: 200 OpenGL and 60 Vulkan pictures identical to the build that draws (the
power-up, the menus, the attract mode's races). The board's own picture (`--shot`'s `.cpu.png`) now has only the clears
and the host's writes after the power-up. At the game's pace a frame of the machine is some 3.5 ms instead of 7.8 ms:
the game already reached 60 frames a second on this PC (RTX 3060, the section above); what it gives is room on a slower
CPU and against frame-time spikes, not a higher rate here.

**What is left** (the same profile after the change): the game's own code in the module 36 %, the GPU feed
(`Zeus2Gpu::poly`) 6 %, the Zeus 2's model and quad code 8 %, the scheduler 8 %, the sound CPU 3 %. The `--shot` pictures'
PNG compression (12 % of that run) is the test's own. Nothing more of that size.

## The compiler learns from a race; texture packs of the Rush games - 27 December 2026

The user: "wir haben eben schon einige verbesserungen gefunden um noch mehr performance aus den spielen zu holen ... geht noch was?"

**1. Profile-guided optimisation** (MSVC; `cmake/pgo.cmake`, `tools/pgo/train.py`). In a Rush race more than half of the machine's
time is our program (the Voodoo's registers and FIFO, the run loop, the scheduler), not the game's module. The compiler gets the counts of
a race in each game: the few busy functions are made for speed and inlined into each other, the rest for size. The
modules (Zig) are as before. The counts, `third_party/pgo/midv.pgd` (22 MB), are not in git, like Zig; without them the build is a plain one.

Making the counts anew (some 9 minutes; worth it after larger changes of the hot code - a function changed since is compiled without counts):

    cmake -S pc -B pc/build_gen -DCRUISN_PGO=generate
    cmake --build pc/build_gen --config Release --target cruisn_launcher
    python pc/tools/pgo/train.py pc/build_gen <folder with modules/ and textures/> <test settings: FFB, outputs, sound off>
    copy pc/build_gen/pgo/trained.pgd to pc/third_party/pgo/midv.pgd

- Any build of `cruisn_launcher` copies into the main folder's RELEASE, the counting one too: set `GIT_DIR` to a folder that does not exist
  for cmake AND the build (it configures itself again after a change of CMakeLists.txt), and the package goes to the worktree's RELEASE.
- One training at a time: programs side by side lock each other's counts and write none. `/GENPROFILE` (exact counts) was too slow to use.

**2. The Rush games' texture packs** (`VoodooTexRepl::texture`). With a pack every new palette or NCC table - nearly every object has its own -
was hashed byte by byte, and every triangle made a key of six such hashes: 1 ms a picture in Rush. Known palettes are recognised now
(`row_key`, then compared value by value) and a TMU's last texture is kept. The files' names are the same.

Hidden, unpaced, Vulkan 4x, 21:9, window 3440 x 1440, draw distance 400 %, a picture every frame, HD texture packs, i5-13600K, RTX 3060; the
machine's time a race frame in ms, mean of two runs each (Exotica: three, 1,500 frames from the start):

| | before | now | |
|---|---|---|---|
| San Francisco Rush | 11.07 | 9.25 | -16 % |
| The Rock | 9.20 | 8.07 | -12 % |
| Rush 2049 1.04 | 9.31 | 8.04 | -14 % |
| Cruis'n Exotica | 3.02 | 2.67 | -12 % |
| Cruis'n USA | 4.34 | 4.07 | -6 % |
| Cruis'n World | 4.39 | 4.15 | -5 % |

Without a pack (1 alone): Rush 10.20 to 9.26, The Rock 8.94 to 8.17, Rush 2049 9.12 to 7.93. Off Road Challenge 1.34 to 1.29. California Speed's
script did not reach a race: measured in the next section.

**Checked:** Rush and The Rock, a picture every 100 of 2,600 frames, Vulkan and OpenGL: 104 of 104 equal; the texture export of a race: 461
files equal; end pictures of the other games equal. Rush 2049, California Speed and Off Road Challenge differ from run to run by the
PC's clock, in the old program too; there runs of old and new were found that are equal.

**Looked at, nothing to gain:** the present (4 ms without VSync in the hidden window, waiting; no slow call with VSync); waiting loops in
Rush and The Rock (a byte copy loop at 800BA7A4, 53,000 turns a frame, and a delay loop at 800107B0: 1 to 2 % each by estimate, not
built). **Open:** the same for the Linux program (GCC has its own way of counting); the sound program on a thread of its own (6 to 8 %): next section.

## The Rush games' sound board on a thread of its own - 28 December 2026

The user: "Uebernehmen und das mit dem sound ebenfalls", and California Speed measured too.

In MAME's schedule the sound board's processor takes turns with the main CPU, and its timers cut the main CPU's time into thousands of
slices a second. Now the board has a schedule of its own beside the machine's (`src/emu/side_clock.h`, `SideClock`), and its processor may
run on another thread:

- It stays up to two steps behind (a step: 2 ms, Rush 2049's 1 ms) and is brought to the exact time wherever the main CPU touches it (`sync`,
  `touch`), so the game always meets the board as it is at that time. Interrupts and sound are handed over at the next step.
- While the two talk (a sound loaded from the disk piece by piece) the board keeps within 50 us (`talk`, `follow`). Without that Rush 2049's
  loading took four times as long.
- The steps are fixed times of the machine and each is waited for at the next: nothing depends on when the thread ran. The main side runs a
  step itself if the thread has not begun it.

`[game] rush_sound_thread` (ini only): -1 auto = on with 6 or more CPU threads (on 4 no gain, no harm), 0 off = MAME's one schedule, 1 on.
Tests: `--dcs-thread 0|1|2` in the program, `--sound-thread` in the headless tool; 2 is the same schedule without the thread.
**California Speed stays without:** its sound is 0.3 of 10 ms, with the thread it was 1 % slower.

All together, release v0.8.2 against now (the counts of the last section made anew, California Speed's in a race). As in the last section, with
the HD texture packs; the machine's whole time a race frame in ms, mean of two runs:

| | v0.8.2 | now | |
|---|---|---|---|
| San Francisco Rush | 11.95 | 9.76 | -18 % |
| The Rock | 9.15 | 7.87 | -14 % |
| Rush 2049 | 9.44 | 7.63 | -19 % |
| California Speed | 11.81 | 10.60 | -10 % |
| Cruis'n USA | 4.33 | 4.05 | -6 % |
| Cruis'n World | 4.11 | 3.91 | -5 % |
| Off Road Challenge | 1.32 | 1.33 | the same |
| Cruis'n Exotica, race | 6.0 | 5.9 | the same |
| Cruis'n Exotica, start-up and menus | 3.3 | 3.0 | -10 % |

Without packs: Rush 10.78 to 9.30, The Rock 8.56 to 7.52, Rush 2049 8.92 to 7.17, California Speed 11.21 to 10.34. **Exotica's 12 % of the last
section were its start-up and attract mode**: `--autoplay` does nothing in it, and the counts held no race of it either. With these its race was
3 % slower than v0.8.2; now `tools/pgo/exotica.txt` drives one for the counts. A training must run each game's race: look at its end picture.
Of it the thread alone: Rush 6 to 8 %, Rush 2049 7 %, The Rock 3 %. Paced with sound: no late game picture in Rush and Rush 2049.

**Checked:** all eight games, Vulkan and OpenGL, a picture in the race: 16 of 16 equal to v0.8.2's (the Rush games with the thread off). With the thread: the sound and the last picture equal to those of the same schedule without it, bit for bit (Rush, The
Rock, 2049 1.04 and Special Edition, Windows and - pictures only - Linux); against MAME's schedule the same level, music and silences. Return to
attract out of a race, two linked cabinets into the race in all three, Linux all eight hidden. Not played by hand.

**The 0.11 s pauses of the Voodoo games (in v0.8.2 too), gone with Vulkan:** the first time a kind of triangle appeared, the game stood for 0.11 s
(Intel UHD 770: 0.4 s), three to six times up to and in the first race: `voodoo_draw` made the general pipeline of its state on the game's thread. The twelve
states the four games use (depth function 7, 3, 1; depth write; blended by the card) are made at the start now, on the thread that makes the pipelines of single
states (`voodoo_make_general`): four compilations of the driver, half a second beside the boot screens; one the game needs earlier is waited for.
Measured under a new program name each time (the driver keeps its compilations per name): no frame over 41 ms after the boot screens in Rush, The Rock, Rush 2049
and California Speed. Pictures equal (all eight), the validation layer with the synchronization check silent. Rush 2049's two of 0.45 s in its boot screens are something else (OpenGL has them too).
*Compare Rush and The Rock only between runs started at the same time:* their races depend on when the program is started, the same program gave two pictures minutes apart.
*OpenGL* has one program for all states; NVIDIA's driver makes one such pause at a random moment, or none (three of six runs), not at a new state: left.

## CART Fury's pass, and the lean MIPS generator of a fork - 28/29 December 2026

The user asked for an intensive pass after CART Fury was added, then pointed at the fork `kristenadd/midv-recomp` ("Irgendwas sinnvoll
für uns?"; "Einen Versuch ist es wert wenn unsere Funktionen erhalten bleiben"). Branch `claude/midway-cart-fury-recompile-f639cd`.

**Measured** as always at the user's settings (Vulkan 4x at 3440 x 1440, 21:9, draw distance 400 %, no LOD, texture packs), hidden, unpaced, one race of
CART Fury from recorded inputs, mean of the machine's time over race frames 2300 to 3600; runs taken in turn. Before: 6.6 ms a frame (CPU 5.6, GPU sink 0.86).
Profile: the game's module 41 %, the Voodoo emulation 17 %, the GPU sink and Vulkan 10 %, the run loop 8.6 %, the bus 7 %, the sound clock 2.7 %.

**1. Two short ways** (pictures equal):
- `SeattleVegas::bus_write` begins with the Voodoo 3's frame buffer region, where its command FIFO lies (16 words a triangle), when that region lies
  whole in one PCI memory window (`fast_lfb_update`, vegas.cpp).
- `voodoo_renderer::alloc_poly` takes the rasteriser's equations of the triangle before when the seven register words are the same (`rasterizer_params::capture`).

**2. The fork's lean generator** (`mips3_recomp_lean.cpp`, `mips3_lean.h`; its commit ae75af0, merged into our core by hand): the guest's registers are
C++ locals of a function, blocks go on inside the function, a RAM access is one comparison. The environment's `RECOMP_LEAN=<features>` when a module is
made; `recomp_make.cpp` sets 63 (all) unless the variable is there already (0: the other generator). `MIPS3_RC_ABI` is 4: **the six Voodoo games' modules are
made again** at the first start; the V-Unit and Exotica modules hold no MIPS code and are taken as they are (`recomp_module.cpp`). Not taken from the
fork: its Seattle changes (direct Voodoo write, idle hooks), its Voodoo and sound threads. What it needed here:
- *FPU mode FR = 0* (CART Fury; the fork's code assumed FR = 1 and gave every FPU block to the interpreter, seven times slower): even/odd register
  pairs (`LeanJob::fr0`), the four multiply-add instructions written out.
- *Code at the top of the RAM* (CART Fury's loader stays there): the generator took nearly every store for one into code. `LeanJob::store_direct` is off
  when code lies in the upper half; stores then go by the page table as in the other generator.
- *The overclock* (full rate, draw distance: the user's settings): the fork sent every block back to the run loop then, twice as slow as before. A lean block's
  end now books the overclock itself as the run loop does (`lean_go` → `block_end`), and the lean loop runs under any clock.
Our hooks stay: the generator knows their addresses and ends its function there; a chunk with a hook it did not know is not chained (`lean_good`).

**3. Counts again** (`midv.pgd`) with the new core and the lean modules, a race of all nine games.

**Result, CART Fury** (four runs each, in turn; the end picture equal bit for bit):

| | the user's settings | original settings |
|---|---|---|
| before | 6.62 ms | 3.69 ms |
| short ways and new counts | 6.34 ms | - |
| with the lean module | 6.27 ms | 2.99 ms |

So 5 % at the user's settings, of which the lean generator is 1 %: there the time is in the Voodoo's writes, the sink and the enhancements' extra geometry.
At the original settings 19 %. The other Voodoo games, machine seconds of a test race, before → after: at the user's settings Rush 7.6 → 7.3-7.8, The Rock 5.9 → 5.7,
2049 13.9 → 13.5, California Speed 16.1-16.8 → 16.1-16.5 (within the runs' spread to 3 %); at the original settings Rush 4.9 → 4.7, The Rock 3.65 → 3.4,
2049 10.5 → 9.95, California Speed 13.5 → 13.2.

**Checked:** end pictures of a race equal to the build before in all six Voodoo games at the user's and at the original settings, USA and Exotica too
(Off Road Challenge and USA's autoplay vary from run to run as before); interpreter against the lean module frame by frame in the headless tool, Rush and CART Fury,
1500 frames. The modules grow (CART Fury 79 → 114 MB) and take longer to make (3 to 7 minutes each here).
*A trap of the comparison:* a test folder without the `textures` folder gives other pictures than one with it; a first comparison "differed" for that reason only.
**Not checked:** service mode, a linked race and a long play with the lean modules; nothing by hand.
**Linux keeps the generator before** (`recomp_make.cpp`, `_WIN32` only): the program compiles there, but GCC did not finish one lean file of CART Fury (20 MB)
in nine minutes, the whole module hung for almost three hours, and WSL stopped answering (restarted since). Whether memory or time is the limit is not measured.
To try: smaller functions, `-O1`, Zig's clang. The Linux modules of the six Voodoo games have to be made again all the same (`MIPS3_RC_ABI` 4). CART Fury's was (five minutes)
and ran hidden with OpenGL and Vulkan, 3000 frames, no block missing, both pictures equal; the other five are to be made.

## Long frames in a race: the PC's other work - 29 December 2026

The user's log of 28 December, 18:46: Rush 2049 Special Edition with 322 of 12113 race frames over 16.6 ms in the machine, longest 47.5 ms; the run of 09:50 that day had none.
**Cause:** another session compiled the program in the main folder at the same time (files written from 18:48:56 to 18:50 on, none during the run of 09:50). The run of 27 December, 10:37,
was the guest of a room whose host ran on the same PC (127.0.0.1). The one of 26 December, 18:04 (400 frames), is not explained: part of it is the slow stretch after a pause.
**Done:** the games run at Windows' "above normal" priority from their start (`cpu_cores::before_background_work`, all nine; the launcher itself and the compilers it starts stay normal).
Rush 2049's test race, hidden, with twenty busy programs beside it, frames of 488 over 20 ms: 287 and 263 at normal priority, 37 above normal (twice), 28 at "high".
Without the load nothing changes. Frames of 16 to 20 ms remain under such a load: the busy programs share the cores' second threads.
Windows only: on Linux a player's program may not raise its priority.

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
- **Recompiled module**: `modules\offroad-1.63.dll`, made by the build like the others (`CRUISN_MODULES`).
- **Texture packs**: `textures/offroad/` (dump and replace), as for the other games. No pack exists.
- **Force feedback**: the game's own wheel motor signal drives the wheel as in the other games, silent in the attract
  mode (`offroad_attract`).

## Not done, plainly

1. **Telemetry effects of the force feedback** (road surface, slip, collisions: `read_telemetry`). The player's truck
   has not been mapped; `offroad_telemetry` returns false, so only the game's own motor signal is felt. A start: the
   speed is a float at RAM 0x1C102 (about km/h: 68 / 135 at 42 / 84 mph shown), with more of the truck at 0x1C11B-0x1C142.
2. **Draw distance, level of detail, rubber band**: no patch. The settings do nothing in this game.
3. **Native schedule / idle skip**: the game's waits are not known. It runs on the machine's plain schedule
   (`steady_cadence` 0) and spins in its wait loops: 312 million blocks in 4000 frames, four times Cruis'n World.
   Candidates for the waits: the loops "LDI (x),R0 / BNE" on a word an interrupt changes (ten places, e.g. 5DE9, DC42).
4. **Widescreen, not looked at**: other tracks than El Paso (the sky's period is read from the picture, but only El Paso
   was seen), the tunnels and water, the end-of-race screens, 32:9. The selection rooms stay 4:3.
5. **Other revisions than 1.63**: boot only; no mode word, so no widescreen and no HUD placement there.
6. **No icon and loading picture of its own**: the program uses the launcher's.
7. **Autopilot for tests**: needs the telemetry; the identity test of this game is the attract mode and a race in
   which the truck stands at the start line.
8. Link play (as for the other games).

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

# CART Fury Championship Racing (Midway, 2000) in MidV Recomp

MAME's set `cartfury` (version 1.00; the module's name is `cartfury-1.00`) with its disk `cartfury/cartfury.chd` beside
the zip. Added on 28 December 2026 by the procedure of Rush 2049 (docs/RUSH2049.md), which this document does not repeat.

## The board (after MAME's williams/vegas.cpp, `cartfury`)

The Vegas board as Rush 2049's, with other parts (`Seattle::fury()`, `src/machine/vegas.*`): RM7000 at 250 MHz with 32 MB,
a Voodoo 3, the SIO board with an SMC91C94 Ethernet chip, a DCS2 sound board. The picture is 512 x 384 at 54.93 Hz.

**Inputs:** coin 1 / 2, START, views 1 to 3, Boost (its own action `boost`: F, d-pad left), the four gears, wheel, gas, brake, volume, test,
service. **Outputs:** the cabinet's lamps by their names (`outputs/lamp_names.h`) and `WHEEL MOTOR`, under MAME's name `cartfury`.

## Integration

`--app cartfury` / `--play cartfury`, the starter `CART Fury.exe`, tile, Game page, rooms, bezel, artwork (the user's logo, icon and
loading picture; `tools/make_rush_art.py` makes the .ico), save in `nvram/cartfury_1_00`, textures in
`textures/cartfury`, own force feedback strength, `settings.h` `kGameFury`.

**Operator settings** (`src/machine/cartfury_options.h`): the 74 adjustments with their check sum. They go in when the game has
read its save (`hook_fury_save`), so they hold from the first start on; the first start is calibrated and on free play.
The disk image carries a used cabinet's settings; the game keeps its save on the disk too, both are kept in step.

**Selection by keys and d-pad** (`fury_wheel_choice`): track, driver, driving style, and the initials before the
simulator and the season.

## The module

Made by `calspeed_headless` (`tools/recomp/recompile.cmake`), about 98 MB. 2,500 frames against the interpreter: the same
numbers for picture and memory. No missing block in whole games on several tracks, simulator, season, linked races.

## The enhancements (`src/machine/fury.h`, `fury.cpp`)

The disk has no names for the program; the places were found by the names in its error messages and by what they do.

- **A picture every frame:** the game does this by itself. "Full rate" gives its processor the time for it everywhere.
- **Widescreen:** the width constants beside the world's functions, the picture's middle, and the sectors the camera sees
  (the game's own list by direction, asked for the wider angle). The HUD's parts go to the edges (`set_shift_hud`):
  the world carries a mark (bit 0x20), so only what was laid over the picture moves; text lines stay together.
- **No lines in the 2D pictures above 1x** (`set_fury_tiles`, `VoodooGpu::triangle`; 29 December): the tiles of the selection
  screens are read inside their texture (the first pixels took the other edge of the repeating texture), and the panels of
  the rev counter, whose common side leans with the needle, are rounded in both halves. Only this game: with the first
  rule the digits of the Rush games' HUD showed their neighbour in the texture.
- **Draw distance, full detail:** `kSectorFirst` / `kSectorLast` and `kDetail`. The game shows most of a track as it is:
  the gain is in the far cars (whole ones instead of simple ones), little in the scenery.
- **Force feedback, Modern:** `RushTelemetry::read_fury` (its comments list the car's members). Hits come from a sudden turn or
  loss of speed and go the same way as the game's own kick. There is no soft ground in this game and no kerb: the page
  leaves out what would do nothing (self-centring, impact kick, understeer, off-road, kerbs).

## Linked play

The game's own link for up to four cabinets, over the same transport as the Rush games (NETWORK.md). The room's cabinet number
is the "Game link number". **The first gas sets the track and takes all cabinets along**; the driver and the style are
each player's own. A room lets everyone choose and draws one choice, as in the other games.

## Tests (28 December 2026, all hidden or headless, on one PC)

- Two and four linked cabinets: one race, places 1 to 4 each once, the marks over the cars and the "Head 2 Head" list right.
- Two programs as an online room over a bad line (50 ms, 30 ms jitter, 2 % lost): started by itself, different tracks
  chosen, one drawn, one race.
- Sound against MAME with the same inputs: the first second's wave 0.998 alike, then the same levels and spectrum (the races
  run apart by the timing of the two programs).
- OpenGL, Vulkan, 4:3, 16:9, 21:9; Linux (WSL, hidden).
- The other games against the build before: California Speed, Rush, The Rock, 2049 and its Special Edition 2,600 frames of picture,
  memory and sound equal, and 2,000 at 21:9 with all options; USA, World, Off Road Challenge, Exotica: the end picture equal.

## Open

- Not played by hand yet: wheel, force feedback by feel, two homes.
- No HD texture pack; export and replacement work as in the other games.
- The program is compiled without the counts of a race of this game (`tools/pgo/train.py` has one; to be run).

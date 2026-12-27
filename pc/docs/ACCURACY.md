# How accurate is it?

Measured, not estimated - the tests are in the repository ([`pc/tools/mamecmp`](../tools/mamecmp),
[`pc/tools/ident`](../tools/ident)).

**The picture against MAME.** MAME runs a game, every access of its program to the video hardware is recorded,
and the recording is fed to this project's video hardware; Cruis'n Exotica runs in both side by side instead, with the same
inputs. Every pixel of every picture is compared, with the software renderer:

| Game | Frames compared | Frames that differ from MAME |
| --- | --- | --- |
| Cruis'n USA 4.5 - boot, attract mode, a race on each of the 14 tracks | 36,800 | **0** |
| Cruis'n World 2.4 and 2.5 - boot, attract mode, a race | 25,200 | **0** |
| Off Road Challenge 1.63 - boot, attract mode, a race on each of the 6 tracks | 20,800 | 1 |
| Cruis'n Exotica 2.4 - boot, attract mode, a race | 16,000 | **0** (1) |
| California Speed 2.1a - boot, attract mode, a race | 16,000 | 3 (2) |
| San Francisco Rush 1.06 - boot, attract mode, a race | 16,000 | **0** |
| San Francisco Rush The Rock 1.2 - boot, attract mode, a race | 16,000 | **0** |
| San Francisco Rush 2049 Special Edition 1.00 - boot, attract mode, a race | 16,000 | **0** (2) |
| San Francisco Rush 2049 1.04 - boot, attract mode, a race | 16,000 | **0** (2) |

Off Road Challenge's frame is two lines of boot text in another colour for a single frame (a palette written in mid-frame);
California Speed's are pictures the game changes while the screen is being drawn (two of them the same one, a text of the
power-up test that is erased).

(1) With MAME's drawing rules. Five things this project draws otherwise on purpose, as MAME leaves them out or has them wrong
by our reading of the game: the cars' shadows, the light on the car selection's floor, a depth offset, the transparent edges
of textures and a flicker in a menu.
(2) MAME sometimes draws a picture and does not show it until the next change (177 frames of California Speed's power-up
test, one and two frames in Rush 2049). For these games it was made to show every picture it draws. In all games with a 3dfx chip
one more thing was set to MAME's way for the test: MAME takes a new texture palette late, which gives wrong colours here and
there.

**The graphics card's picture** (OpenGL and Vulkan, at the arcade's own resolution, against the software renderer):

| Game | Pixels that differ in a race picture |
| --- | --- |
| Cruis'n USA, Cruis'n World, Off Road Challenge | 0.05 to 0.1 % (any difference) |
| San Francisco Rush, The Rock | 0.04 to 0.06 % (any difference), 0.001 to 0.02 % by more than 24 of 255 |
| San Francisco Rush 2049 Special Edition | 1.9 % (any difference), 0.03 % by more than 24 of 255 |
| California Speed | up to 0.5 % by more than 24 of 255; two thirds of the pixels by a few steps |
| Cruis'n Exotica (attract mode) | none by more than 6 of 255; rounding |

Single texels and edges, small differences of colour; nothing missing or displaced. California Speed's board draws in 65,536
colours with a dither pattern, the graphics card draws the same without the pattern. Of the five newer games only two
pictures each were measured.

**The recompiled code against the interpreters.** A test tool runs each game twice - once on MAME's CPU
interpreters, once on the recompiled code - and compares the machine's memory and the sound output:
**bit for bit the same** in all 13 test cases (5,000 frames each, Cruis'n USA, Cruis'n World and Off Road Challenge,
several settings). The other games were compared the same way when they were added, in shorter runs.

**Nothing but recompiled code** (the same three games). In 130 test runs across the four program versions, no block was
entered that the recompiled module lacks and no instruction was interpreted; these games' program has no interpreter to fall
back on.

**Limits of these tests:** the enhancements (widescreen, draw distance, soft shadows ...) have no counterpart in
MAME and are not part of the comparison; races were compared for their first 80 seconds, in the five newer games one race each; "the same as MAME" is not
"the same as the cabinet" where MAME itself differs from the hardware. Details:
[pc/docs/GRAPHICS.md](GRAPHICS.md) ("Against MAME"), [pc/docs/RECOMPILATION.md](RECOMPILATION.md).

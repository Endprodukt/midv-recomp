# The 60 Hz problem

The V-Unit games compute a new picture every second refresh in a race (about 29 a second). We tried two ways to show more;
neither is good enough, and both are **out of the launcher** for now. The code of both is still in the tree.

**1. Pictures in between** (`pc/src/machine/vunit_interp.cpp`, `--interpolate 1`)

Three generations: pairing finished 2D polygons on the screen; moving each object's projected points; and finally
the method of [konami-viper-recomp](https://github.com/spita90/konami-viper-recomp) and
[VCThunder](https://github.com/mourix/VCThunder) - a second machine runs the game's own drawing routine again with
every object half a step back.

- *What works:* the second run with nothing changed reproduces the game's polygons exactly (10 million per game, 0
  different); frame pacing is clean; most of the picture moves at every refresh.
- *Why it is out:* it was never free of small glitches when played. The HUD, particles, smoke and model-swap
  animations stay at the game's rate; objects new in the picture are not on their way; where two things swap their
  drawing order, the wrong one can be in front for a picture. Other projects accept exactly these leftovers.

**2. The game's own rate, doubled** (`MidVUnit::native_rate`, `--native-rate 1`, Cruis'n USA only)

The way of [gauntletdarkleg](https://github.com/meathax/gauntletdarkleg): Cruis'n USA scales movement by the time a
frame took (`NFRAMES`), so the frame governor is answered after one vblank instead of two. Processes that move things
on the road run every frame; everything else (texts, timers, sequences) is held to its original pace.

- *What works:* every refresh is a real game picture; race clock, countdown and checkpoints match the original.
- *Why it is out:* the game is only mostly delta-timed. A reading of the original source found about 30 places that
  act once per call instead of per time - gravity, slide recovery, the opponents' steering, camera smoothing,
  effects. The handling changes. Each place would need its own correction, measured against the original.

**Not tried:** correcting those ~30 places one by one. Cruis'n World and Off Road Challenge were measured at a frame per
vblank (12 December 2026, PERFORMANCE.md): World keeps its pace, Off Road's truck gathers speed twice as fast. The full account with measurements: [pc/docs/GRAPHICS.md](GRAPHICS.md) (pictures in between),
[pc/docs/PERFORMANCE.md](PERFORMANCE.md) (native rate), [pc/docs/STATUS.md](STATUS.md) (what four
other projects do).

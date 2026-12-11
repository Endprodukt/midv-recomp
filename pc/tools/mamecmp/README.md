# The picture against MAME's, pixel for pixel

Two runs of a game on two emulators drift apart within seconds (the opponents, the smoke, when a text appears), so
their pictures cannot simply be compared. This test takes the game out of it: MAME runs the game, and every access
its program makes to the video hardware is recorded. The same accesses are then fed to this project's video hardware,
with no CPU running, and each frame's picture must be MAME's.

- `record.lua` - MAME's side (`-autoboot_script`): writes the recording (polygon queue 0x600000, frame buffers and
  video registers 0x900000..0x98FFFF, palette 0x9E0000.., textures 0xA00000.., the reads of 0x980082/3 that start a
  polygon; each with the time in the frame) and a snapshot of every frame. Inputs like `cruisn_headless --autoplay`,
  RAM pokes for the track, the DIP switches as this project has them. MAME runs without a window and with its own
  nvram / cfg / snapshot folders in the work folder.
- `cruisn_headless REPLAY=<file> SHOTDIR=<dir> [SHOTFROM=f]` - the software renderer's pictures of the recording
  (`MidVUnit::replay_access`, `replay_frame_end`).
- `"Cruis'n USA.exe" --replay <file> --no-fastboot --shot x.png --shot-frames n --shot-seq m` (any game program) -
  the same through OpenGL or Vulkan; `CARZLOG=1` prints which frame each picture is (minus one: MAME's frame).
- `exact.py` - compares two folders of pictures frame by frame. `compare.sh` - one case from start to finish:

```
WORK=<scratch folder> ./compare.sh usa_t5 crusnusa 4.5 2600 4600 1 E664=5          # Cruis'n USA, track 5
WORK=... ./compare.sh offroad_t3 offroadc offroad-1.63 2600 4600 1 1BECF=3,1BED0=2  # Off Road Challenge, track 3
WORK=... ./compare.sh world25_attract crusnwld world-2.5 0 8000 0                   # attract mode from power-on
WORK=... ZIP=crusnwld ./compare.sh world24_race crusnwld24 world-2.4 2000 6000 1    # a clone: its parent's zip
```

It prints `RESULT <name>: frames N, ..., NOT EQUAL n` and leaves a sample picture and the worst differing frames in
`$WORK/res`. A recording is about 130 KB a frame (deleted afterwards unless `KEEPREC=1`).

Things to know:

- This MAME's Lua has no beam position; the recording holds the time since the vertical blank began and the replay
  makes the line of it. A tap ends when its handle is collected: the script keeps them in a global.
- Poking Cruis'n World's track (0xEBE6) every frame loads the wrong textures; its races here are the one the
  autoplay reaches (Hawaii) and the attract mode's.
- What the test covers is the video hardware: polygons, textures, palette, page flips. That the program computes the
  same polygons as on MAME is the CPU cores' matter (`tools/ident`).

Results of 11 December 2026: docs/GRAPHICS.md, "Against MAME".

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

## California Speed and the San Francisco Rush games (the boards with a 3dfx Voodoo)

The same idea with other tools (26 December 2026), as these games write to the graphics chip and not to a frame buffer
of their own board:

- `record_voodoo.lua` - MAME's side: every write to the chip with its time (0.1 ns), and a number of each frame's
  picture (FNV-1a over its pixels). The settings are at the top of the file.
- `voodoo_replay` (`cmake --build build --target voodoo_replay`) - feeds the recording to this project's chip and
  compares the numbers: `RESULT <recording>: frames N, with a new picture N, NOT EQUAL n`. `--shot f,f folder` saves
  pictures, `HASHES=<file>` writes both numbers of every frame.

```
M_OUT=voodoo.rec M_TO=8000 M_IN=<inputs> mame sfrush -video none -sound none -nothrottle -skip_gameinfo -nvram_directory nvram ... -autoboot_delay 0 -autoboot_script record_voodoo.lua
voodoo_replay voodoo.rec 1x2        # 1 California Speed, 1x2 San Francisco Rush and The Rock, 3 Rush 2049
```

Things to know:

- **MAME has to be a current one** (used: git f7407bc8fb6 of 14 December 2026, built with only these drivers). One of
  September 2026 had other letters in Rush (its Voodoo took the smallest mip level differently until commit
  66bc6a03c11) and read Cruis'n Exotica's shifter the wrong way round (only "AUTO" could be chosen).
- `screen:pixels()` returns the older of MAME's two bitmaps after a changed frame: with MAME as it is, its number i + 1
  belongs to picture i. For the numbers in docs/GRAPHICS.md one word was changed in the scratch copy of MAME
  (`screen_device::pixels`: `m_bitmap[m_curtexture]`), so picture i is number i.
- MAME can go on showing a picture whose upper part is older than what it has drawn (docs/GRAPHICS.md, "Against MAME: the
  other boards"). To see whether a difference is that: `bool changed = true;` in `update_common` (voodoo.cpp) of a scratch copy.
- MAME drops a tap when a PCI device is mapped anew; the script puts it back in the same instant. Without that Rush 2049
  1.04 lost the writes that set its screen.
- One thing the games here do differently on purpose is switched to MAME's way for the test
  (`voodoo1_device::set_mame_palette`): MAME takes a texture palette up to one use late, which gave wrong
  colours. `OWN_PALETTE=1` leaves it as the games have it.
- A recording is 130 to 430 KB a frame.

## Cruis'n Exotica

No recording: with the same save, the same clock (`exotica_headless --clock <the time in MAME's .inp file>`) and the same
inputs the recompiled game and MAME run in step, picture for picture, so the two runs themselves are compared. What this
project draws differently on purpose is set to MAME's way for it: `SHADOWS=2` (the cars' shadows, which MAME does not
draw), `NOBLINKFIX=1`, `NOLIGHT=1` (the light on the car selection's floor), `NOCORNERS=1` (corners past 16 bits), `NODBIAS=1` (the depth offset of register
0x15), and the transparent edges of textures (in `zeus2.cpp`, no switch: changed in a scratch copy).

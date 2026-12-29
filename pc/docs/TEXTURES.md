# Texture export and texture packs

State: 5 October 2026. Both games, both GPU backends.

Each game has its own folders next to the program: `textures/usa/dump` and `textures/usa/replace`,
`textures/world/dump` and `textures/world/replace` (below: `textures/<game>/...`). Until 5 October both games used
`textures/dump` and `textures/replace`; those are not read any more. Move their contents into the game's folders
(with `pictures.txt`), or export again.

## How the games keep their textures

Texture RAM is a strip 256 texels wide and 16,384 rows high of 8-bit palette indices. A polygon reads a 256 x 256 window
of it that starts at any row (its *texture base*), takes its texels from a rectangle of that window (its texture
coordinates) and picks its palette per polygon. The strip holds the pictures of a track packed one after another; a
picture is whatever the polygons read as one piece: a car's side, a font, a sky, a cliff.

Two things follow from that and shape the export:

- **A picture has no fixed size or place of its own.** The only way to know where one picture ends and the next begins
  is to watch what the polygons read. The earlier export cut the strip into blocks of 256 rows and wrote one file per
  block: a car that straddled a block boundary came out in two halves, a block held pieces of several pictures, and
  in the "variants" mode most of each file stayed empty. Those files (256 x 256, `tex_<hash>.png` in the old sense)
  are of no use any more; delete them.
- **The same texels are drawn with different palettes.** A cliff is rock under one palette and foliage under another,
  the road is asphalt or grass, the HUD font is green or white, a car comes in five colours. A picture is therefore one
  region of texels *and* one palette, and a replacement is chosen by the palette in use. (Colouring one file with the
  first palette seen and using it everywhere was what made the earlier exports "look wrong".)

## Export

`export_textures = true` in `cruisn.ini` (or `--export-textures`), then play. Every picture the game draws is written
to `textures/<game>/dump/` once nothing new was added to it for about a second and its texels have stood still that long (the
game streams a track's textures in over many frames):

- `tex_<hash>.png`: the picture at its own size, in the colours it was drawn with, texel 0 transparent where the game
  draws it keyed. The hash is of the texels and the palette, so the same picture with another palette is another file.
- `pictures.txt`: one line per picture: file, first column and row in the strip, width, height, hash of the texels,
  hash of the palette (0 = the file stands for every palette). The replacement needs this list.

A picture that grows after it was written (more of it came into view) is written again under its new name and the old
file is removed. A file whose texels are no longer in the strip stays: the next track has loaded its pictures over that
place, and both tracks' files are wanted (before 5 October the earlier track's file was deleted there).

See-through texels get the colour of the visible texels next to them, eight texels deep; their alpha stays 0. In the game
they have whatever colour palette entry 0 holds, and an upscaler that reads them along with the edge leaves a fringe of
that colour around a cut-out. Rectangles up to 4 texels apart count as one picture (a font's letters are packed with one empty column
between them). A picture is at most 512 rows (a car's set is taller than one polygon window of 256). Pictures still
waiting to settle when the game is closed are written at that moment.

Only what is drawn is exported: for a complete set, play every track, in every car, through the finish, the initials and
the tour map. `export_variants = false` gives one file per region of texels in the first palette seen (fewer files; a
replacement then shows that colouring wherever the texels are drawn).

Measured on the first 75 seconds of an autopilot run (attract mode, car choice, race start): Cruis'n World 222 pictures,
Cruis'n USA 181, about 3.7 million texels each; nothing in the frame time (the PNG encoding runs on its own thread).

## Figures and cars are sheets of parts, and stay that way

A car's file shows its roof, sides, front, rear, a wheel and the interior side by side; a dancer's file shows bodies in
several poses with arms and lower legs lying next to them. That is not the export cutting pictures apart. These are
polygon models: the game maps slanted pieces of the sheet onto the limbs (logged for the dancers along Hawaii's road: a
torso is the quadrilateral (153,9925) (199,9943) (183,10013) (171,10013) of the strip, the hips, thighs and feet are four
more, and the same legs serve several torsos). There is no assembled picture of such a figure anywhere in the game, and
none can be made that the replacement could map back: a part is used in several figures, at several angles.

An export that put together what the game draws edge to edge was built and tried on both games (5 October): it found
nothing but letters of the HUD next to each other. It is not in the code.

For upscaling that means: treat these files like any texture atlas. Upscale the whole sheet, keep its proportions, and do
not move the parts. The seams between a figure's parts are the model's polygon edges and exist in the original too.

## Replacement

`textures/<game>/replace/pack.ctp` is the pack the game loads. `py -3.10 tools/texpack/mkpack.py textures/<game>` builds
it from `dump/` (the export, with `pictures.txt`) and `upscaled/` (the upscaled pictures, same names, any size in the
picture's proportions). Loose PNGs in `replace/` are not read any more (since 5 October, evening).

What decides whether a polygon gets the replacement, and why (the earlier rules, and what they left out, are in the
history of this file):

- **The texels alone.** A picture is used when the strip holds the texels it was made from where it was made. The
  palette in use is not compared any more. It still shows: the pack also holds the colours every picture was made with,
  one per texel, and the shader adds the difference between the palette's colours of the moment and those (filtered over
  the four texels around the point, as the picture itself is). With the exported palette that is exactly zero; the
  tachometer's gradient (`TACHOMETER_ANIMATE` in HUD.ASM rewrites its palette every frame), the engines' glow on the
  transmission screen, a fade or another car colour show on the HD picture as on the original. Until 5 October a picture
  was used only with the palette it was exported with, which is why the tachometer, the engines and every fade showed the
  original texture.
- **The atlas is laid out like the strip.** A picture sits at its own column; the pictures that touch each other in the
  strip (a run) keep their distance in rows, at a common row offset, and runs are stacked into layers of 1024 strip rows.
  A polygon that reads across two pictures of a run finds them next to each other. A border of up to 4 texels around the
  run's pictures may stay uncovered (the export's gap between two pictures, rows at a picture's edge that only a few
  polygons read: the tunnel's sheet); the pack repeats the pictures' edges there.
- **One picture per texel content.** A picture seen in several palettes is in the pack once (the least faded variant;
  the recolouring does the rest): World 820 places, 802 files in the export, 622 pictures in the pack.

Measured with the final packs, headless, 7,200 frames per track with the autopilot: all 14 World tracks 100.0 % of the
textured polygons replaced (Hawaii: 6 rectangles of one object without a picture that covers them); USA's first race
99.99 % (6 rectangles whose texels match no picture). Checked on the GPU: OpenGL and Vulkan pixel-identical with both
packs; the 1x round trip (a pack built from the export itself) against no pack: no pixel more than 48/255 off apart
from polygon edges.

An export that did not rest: the tunnel's sheet (Germany) is read in new rectangles for 1,400 frames and overwritten
by the next section's textures right after, so it never had the 45 quiet frames the export waits for and was lost. A
picture that keeps growing or changing is now written after 10 seconds anyway, and again when it has grown.

## Upscaling: what was tried (5 October)

All 17 models of the user's chaiNNer (`D:\Chainner`, portable, own Python with torch) on eight typical sheets, the best
four as packs in the game (Hawaii, 165 pictures, at 2x so that all fit the memory budget):

- **4xHDcube4**: clean, keeps the picture as it is, round outlines. The safe choice.
- **4xHDcube4Plus-B**: the same with a little more texture in foliage and stone.
- **4x-UltraSharpV2**: sharpest, but draws scratches into smooth surfaces (wheel rims, paint). Four times slower.
- **4x_RealisticRescaler**: redraws (a house front gets other windows, colours shift). Not faithful.
- Out: the GTAV texture models (mesh pattern in foliage; ONNX runs on the CPU there, 26 s per sheet), AnimeSharp,
  PixelPerfect, FFHQ (smear), Typescale (noise), the 1x DEPVR models (soften only).

Transparency goes through `4xHDcube-Alpha` apart from the colour: resizing the mask leaves steps of 4 pixels.
`D:\Chainner\Cruisn Texturen - <model>.chn` does both for a whole folder and keeps the file names (generated; chaiNNer
says the file was changed outside it, once), one per game: they read `textures/<game>/dump`.

## The complete export and the 4x packs (5 October)

Both games were exported whole, without the GPU and at several times the game's speed (`cruisn_headless`, `EXPORT=<folder>
EXPORTVAR=1 NORASTER=1`, runs side by side), and the runs' folders merged:

- **Cruis'n World**: the tour goes on by itself after every race when credits are there ("next race: ..."), so one run with
  the autopilot drives all 14 tracks to the shuttle, the moon and the credits (about 115,000 frames). Five such tours
  (other lanes, the three camera views, other traffic through `REALCLOCK=1`), the attract mode, a game that runs out of
  time, and the car selection: 12 cars in three sets of four (the wheel picks one of four; View 1 held shows the
  second set, View 2 held the third) in 5 colours each (View 3 steps through them). 808 pictures, 35 million texels.
- **Cruis'n USA**: "Cruise the USA" is the selection screen's default; five cruises over all 14 legs to the White House
  and the closing scene (about 133,000 frames), attract mode, a timed-out game, the 7 cars (four by the wheel, three
  more with a view button held; the game has no colour choice). 423 pictures, 13 million texels.

`tools/texpack/merge.py` joins the runs: equal names are equal pictures, and a picture that another run saw more of is
left out (480 of 1307 places in World). The pictures were sorted into photographs and drawn art (`classify.py`: fewer
than 48 colours is drawn; then the maps, logos, signs, digits and the HUD picked by eye from review sheets,
`classfinal.py`; the list is `textures/<game>/classes.txt`) and upscaled by 4 (`upscale.py`, chaiNNer's Python):
photographs with `4x_RealisticRescaler`, drawn art with `4xHDcube4`, the transparency with `4xHDcube-Alpha`.
World 710 + 98 pictures, USA 322 + 101. World's pack takes 49 layers (3.1 GB of graphics memory) at 4x, USA's 18
(1.2 GB); `texture_pack_mb = 4032` is needed for World at 4x, otherwise it is loaded at 2x.

Not covered: what only shows for a first place or a record, and whatever a tour did not happen to bring into view.
Such pictures keep the original texture; playing with `export_textures = true` adds them to the dump.

With a pack, the modern shadows read the wrong texels until 5 October (the car's shadow was missing): the shadow mask
took the texture base with the replacement's bits in its upper half.
## Pack files (5 October)

`pack.ctp` (format "CTP2"): the atlas with its HD layers in BC7 (the block compression the graphics card reads
directly; Microsoft's texconv from chaiNNer encodes it on the GPU) and the reference colours as RGBA8 layers of 256 x
1024, zlib around each. World: 622 pictures at 4x in 100 layers of 1024 x 4096, 360 MB on disk, 524 MB of graphics
memory; USA: 362 pictures in 45 layers, 152 MB, 235 MB. Loading: 0.2 to 0.6 s. The file format is described at the top
of `tools/texpack/mkpack.py`. `texture_pack_mb` in `cruisn.ini` (2048) is the memory limit; a pack above it is not
loaded (the log says so).

`tools/texpack/`: `merge.py` joins the exports of several runs (equal names are equal pictures; a picture another run
saw more of is left out), `classify.py` / `classfinal.py` sort photographs from drawn art, `upscale.py` (chaiNNer's
Python: RealisticRescaler for photographs, HDcube4 for drawn art, HDcube-Alpha for the transparency), `mkpack.py`.

`mkpack.py` also leaves out, in photographs (`classes.txt`), groups of one or two solid texels that stand free beside a
cut-out: dirt of the original artwork (around the Venom's wing mirror), black dots in the air at a high resolution.
In drawn pictures they stay: in a font two texels are a colon.

## Photographs with UltraSharpV2, seamless surfaces (8 October)

The photographic pictures were too soft (RealisticRescaler smooths surfaces to plastic). Compared on eight pictures:
the nine installed 4x models and four newer ones (4xNomos2_hq_dat2, 4xNomos2_hq_mosr, 4xBHI_dat2_real,
4xRealWebPhoto_v4_dat2; CC-BY-4.0, github.com/Phhofm/models). The Nomos2 models are the sharpest but take the palette
noise for detail (speckles in faces and on asphalt), the other two are softer than UltraSharpV2. Chosen by the user:
**4x-UltraSharpV2 for the class photo** (World 717 pictures, USA 322); drawn art and fonts stay with HDcube4. Steps
before the upscale were tried and left out: a bilateral filter changes nothing visible, 1x_DEPVR invents structure,
1x_DEPVR_Artifact smooths. (The originals are 8 bit palette pictures, not compressed: the noise is the reduction to
256 colours.) Pictures: `build/upscale-vergleich/modelle_neu_*.png`, `vorstufe_*.png`.

**4x-PBRify_UpscalerV4** (kim2091, 19 May 2025, CC0, DAT2, made for 2000s game textures; in `D:\Chainner`, sha256
82db39e3..., compared 13 December 2026): colour deviation after shrinking back 3.0 against UltraSharpV2's 2.6 and
HDcube4's 4.0; the calmest on large photographed surfaces, a little softer, faint halos around text. Same speed as
UltraSharpV2 (DAT2). PBRify DAT2 V1: greyer, more contrast, out.

**SeedVR2** (diffusion, ByteDance; tried 13 December 2026 on 11 game pictures incl. a face, a hand, chests, a
belt; set up in `D:\SeedVR2` with ComfyUI's Python, the extra packages in `D:\SeedVR2\deps`, `run.py` starts the
node's command-line tool; 15 GB with the 3B fp16 and the 7B sharp fp8 model): **not for the pack.** It invents what
is not there: a honeycomb mesh on a gold belt, a scale pattern and letter-like marks on a costume. It keeps the
palette pictures' pixel steps at hard edges (a beard, an outline) as if they were real, and leaves black specks
along outlines. Colour deviation 6.5 (3B) and 6.7 (7B) against PBRify V4's 3.8 and HDcube4's 5.3 on the same set.
Good only on hands and fur (soft, natural). 14 to 24 s a picture on an RTX 3060 (alone on the card; two runs at once
spill out of the 12 GB and take minutes). 

## Completeness check and three faults it found (14 December 2026)

The check: a headless run with `REPLACE=<folder>/replace REPLMISS=1` prints every rectangle without a replacement once
(`REPLMISS`, frame, number of texel values, reason) and at the end the 40 missed by the most polygons (`MISSTOP`). A pack
built from the same run's own export must reach about 100 %; whatever is missing then is a fault of the export, the
merge or the lookup, not a picture the run never saw.

1. **Export: one-colour pictures with see-through texels were skipped** (`flush_pending` dropped pictures without a
   second colour; Off Road's truck shadows are one colour plus holes). Now kept when they have both see-through and
   visible texels.
2. **Export: the same picture at two places shares its file, and the second place regrowing deleted both**
   (`forget_file` removed every entry with that file and the file). Now only the regrown place's entry goes, the file
   only when no other place uses it. Exports made before 14 December (USA, World) lost pictures this way.
3. **`merge.py` left out pictures that lay inside a larger one with the same pixels.** The larger one serves them only
   while all of it is in texture memory, and a game may load a picture piece by piece, with other texels around it.
   This rule is off by default now (`--drop-parts` keeps the old rule). Instead `mkpack.py --each` keeps such a
   picture's entry, with its own texel hash, and draws it from the larger one's place in the atlas. That way it takes
   no room of its own (one pack had 1,105 such pictures, and without sharing it would have needed 268 layers).

Two faults were in the lookup (`TexRepl::lookup`):
- **At most 256 places were taken around a rectangle** (`cand[256]`). A game can have 600 to 850 places around a
  rectangle's rows, so the place that held the rectangle was often left out. The lookup now takes all of them, and up
  to 64 groups instead of 16.
- **When two groups covered a rectangle, the first one found won**, even if it missed a few columns (allowed: the
  export's border of up to 4 texels). Off Road's race time drew the right part of its "0" from the picture beside
  the digits: a half "C" with a yellow edge. Now the group covering most of the rectangle wins.

**Off Road Challenge** (no pack before): 65 runs (attract mode 150,000 and 200,000 frames; all six tracks with all eight
trucks; with full models, 600 % draw distance and the wide picture): 942 pictures, 59 million texels. Classes by eye
(the automatic rule calls clouds, wood and trucks "drawn"): 113 drawn (fonts, digits, gauges, signs, logos, shadows,
`4xHDcube4`), 829 photo (`4x-PBRify_UpscalerV4`, 15 minutes). Pack 456 MB, 106 layers, 555 MB of graphics memory.
Check with the 4x pack: **100.000 %** in the attract mode (150,000 frames) and three races, 0 rectangles missed.

**Off Road: what the first export never showed, and how it was found** (14 December 2026, the user: play to the end,
mind the alternative vehicles):

- **Which texture blocks exist.** The game unpacks its textures from the program ROM in blocks. Each block has a
  descriptor: +1 the palette, +2 the type (top two bits) and the rows, +3 the data. Routine EFFB picks the unpacker by
  the type from the table at RAM 19E25:
  - type 3: run-length, routine 34FC;
  - type 1: LZW, routine 3548 (9-bit codes that grow, 0x100 clear, 0x101 end, bits from the bottom of 32-bit words).

  The ROM holds 110 descriptor-like places; the referenced ones are the real blocks. `CALLWATCH=EFFB` logs every load
  (AR2 = the data; AR4 means nothing there).
- **Measurement.** The attract mode plus 48 races (six tracks, eight vehicles) loaded 73 blocks. Never loaded were
  four false hits (size 0) and **C7745E, "P1 2 3 4 ▼"**, the marks over the other players' trucks in a linked game.
  Careful: a measurement through `xargs` lost the `POKE` (every run the same tracks), and it first looked as if three
  track pictures were never loaded.
- **Vehicles.** 0x1BED4 is the vehicle (0 to 7). The selection screen has four places; a view button swaps table
  entry n with n+4 (70D3, table at the pointer in 1BE51). That gives four standard trucks and four alternatives
  (monster trucks). The exports set 0..7 and so had all eight; values from 8 give the first truck again.
- **Placing.** Setting the opponents' position along the track (record +15h) to 0 every frame puts the player
  first without stopping anyone. Setting the throttle and speed to 0 instead blocks the road, and the autopilot has
  no trail. With this the player wins or places 2nd to 4th. Seen only then: the bonus and "continue" screens, the
  hostess in the speed shop, the large place digits.
- **New exports.** Eight runs of 300,000 frames (1st, about 2nd, 3rd, 4th; vehicles 0 and 7, the track the game's
  own), and a linked game of four cabinets (`LINK=host:/join:`, `REALCLOCK=1 PACE=1`).
- **Result.** 91 new pictures (P marks, place digits, "Linked Edition", truck sheets); the 809 parts are drawn from
  their larger pictures. Pack 511 MB, 119 layers, 623 MB of graphics memory.
- **Check.** **100.000 %** with 0 rectangles missed in all of these:
  - winning with vehicle 0, 120,000 frames;
  - 2nd with vehicle 7;
  - the attract mode;
  - a normal race;
  - a linked game of three cabinets (each 100 %).
- **Not looked at.** The pictures of the 300,000-frame runs were not looked at one by one, so it is not known whether
  the game shows an ending after a series of wins. If it has one, it uses no texture block the measurement did not see.

Note for `upscale.py`: a model filter that is part of another model's name ran both (`4xHDcube4` also ran
`4xHDcube4Plus-B`; the copy into `upscaled/` then took the last one). A filter that is a model's whole name now runs
that model alone.

A road's surface is a rectangle inside a larger exported picture that every piece of road repeats; upscaled as part of
the picture its upper edge no longer continued its lower one (a line across the road at every piece). `tiles.py find`
takes the polygon rectangles of a headless run through the whole game (`RECTFILE=<file>`: rectangle and times drawn),
keeps those drawn 4,096 times or more whose last row / column continues in the first, and writes `tiles.txt`;
`tiles.py upscale` upscales each of them continued round and blends a band of 10 texels at the joining edges into the
picture (World 3,216 edges in 297 pictures, USA 447 in 84). Germany's road: step at the joint 7.4 -> 2.6 of 255.

**Withdrawn the same day:** in the game the pass drew thin lines across the road (USA, reported by the user): the road's
polygons read many overlapping rectangles of the same sheet, and every blended edge band lies in the middle of another
polygon's rectangle. The affected pictures were upscaled again plainly and the packs rebuilt without `tiles.py`; the
tool and `tiles.txt` stay for a narrower rule (only rectangles whose joint is measurably bad in the HD picture, and
none that another rectangle crosses). The seam the user saw on a road is therefore OPEN; which track is not known.

Order for a rebuild (without the `tiles.py` step): `upscale.py` (photo: ultrasharpv2, drawn: hdcube4.) -> `sky_seams.py --model <UltraSharpV2>`
(USA: `--base 854`) -> `tiles.py find` / `upscale --model` -> `mkpack.py`. Packs: World 456 MB, USA 190 MB.

## The sky's joints (7 October)

World's sky panorama does not fit together in the artwork: at two of its six joints a cloud simply ends, a vertical line
through the sky that a wide picture nearly always shows. `sky_seams.py` now levels the pages before it upscales them
(per joint and row the difference between the two edges, half from each side, fading out over 48 texels; `--no-level`
for the old behaviour), so the pack's sky meets; only `upscaled/` changes, the export and the reference colours stay
the game's. Without a pack the game levels the texels itself (`MidVUnit::sky_join`, with `clean_sky`). Cruis'n USA's
sky pack was not redone.

## Pictures the export never saw with the key (7 October)

The export writes a picture's alpha from the polygons that drew it: texel 0 see-through once any of them used the key.
A picture the export only ever saw drawn without the key is written opaque - World's trophy girl of the first place:
no export run came first, her frames were exported from where else the game shows them. Drawn with the key in the game
(at the finish, over the race scene) such a picture came with its black surround: a black block around the girl in the
frames whose picture was opaque. `mkpack.py` now flags every picture whose export has no see-through pixel (bit 0 of
the place's flags byte, before the pad), and the game keys a flagged picture by the original's texels instead of the
alpha: texel 0 is see-through, the outline is the original's, texel by texel (a keyed export gives the smooth HD
outline; re-exporting such pictures with the key - a first place in the game with the export on - and rebuilding is
the way to that). A pack built before the flag draws the block until it is rebuilt (`mkpack.py` alone, no new export
or upscale). World: 264 of 627 pictures carry the flag, USA 137 of 362 - mostly pictures that are never drawn keyed
(skies, sheets); the flag only matters when one is.

## Smaller levels and the anisotropic filter (6 October)

A pack at 2x or 4x holds every layer in smaller levels as well (mipmaps: 4x, 2x, 1x, 1/2, 1/4 of the original texel;
`texconv -m`, with `-keepcoverage 0.5` so that cut-outs do not thin out), and the game samples it with the trilinear
and the 16x anisotropic filter: a texture seen from far away or at a flat angle (the road towards the horizon) is
averaged instead of picked pixel by pixel, which flickered in motion. The level is taken from the slope of the texture
coordinates themselves (`textureGrad`). Where a texture is shown at its own resolution or larger nothing changes.
The pictures' edges are repeated 8 texels into the atlas' empty parts (and with their alpha) for the smallest level.
Cost: a third more graphics memory and file size (World 651 MB / 486 MB on disk, USA 291 MB / 201 MB).
With these filters OpenGL and Vulkan no longer give the same picture bit for bit where a pack's texture is shown smaller
(each driver has its own rounding of the level): of a 4x picture about 500 pixels differ by more than 48/255, all at
cut-out edges. Without a pack the two are identical as before. A pack file without levels (older) loads as before.

Switch: `texture_mipmaps` in `[video]` (launcher: Video, "Smooth replacement textures in the distance", on by default). Off: only
the full level is loaded and read point by point where it is drawn smaller - the picture of a pack without levels, bit for
bit (checked: World, Germany, OpenGL, 8x), and a quarter less graphics memory. It has nothing to do with `no_lod`, which
is about the games' own models and polygon lists.
## Which palette variant goes into the pack (15 December 2026)

The user: the map on Cruis'n USA's race choice "sieht ganz komisch aus" (speckled, dark dots over the west). The map
(column 7, row 12570, 200 x 253) was exported in two palettes: the map itself (256 colours) and one that paints
everything black but the borders and a few specks (62 colours). `mkpack.py` took the variant with the most contrast,
the black one, and the recolouring cannot give back the detail its base picture never had. Now the variant is chosen
among those with at least 90 % as many different colours as the richest, by contrast as before. Changed: USA 14 of
125 pictures with several variants, World 65 of 272 (car sheets in posterised colours, a stone bridge from a
green-and-black variant, the map). Only `mkpack.py` again; export and upscaled pictures stay.

## Limitations

1. **Pictures the export did not see** keep the original texture: what only shows for a first place or a record, and
   what the headless tours did not bring into view. Play with `export_textures = true`, then merge the new dump into
   `dump/` (`merge.py`), upscale the new files into `upscaled/` and build the pack again.
2. The recolouring adds a per-texel colour difference to the HD picture: a palette that changes a picture's colours
   strongly (another car colour) keeps the HD detail but gets the new colour in steps of one texel.
3. Pictures that the game draws both as a picture and as a mask (one colour, texel 0 see-through) are exported as
   pictures; drawn as a mask, the replacement gives the shape and the polygon the colour.

## Where it lives

`pc/src/video/texrepl.{h,cpp}` (export, index, lookup), the replacement branch of `kQuadFrag` in
`pc/src/video/shader_src.h` (the layer and the row offset of the picture's run, and the pack's scale, come with the polygon:
`GpuQuad::edge` and the high half of `GpuQuad::texbase`), `MidVUnit::gpu_add_quad` (the call per polygon).

## Cruis'n Exotica (Zeus 2): export and replacement (14 and 15 December 2026)

The user: "Texture dumping und replacement muss in exotica möglich sein", then "exportiere bitte wie bei den anderen
Spielen alle Texturen ... versteckte Auto, Profil (Tastenfeld Eingabe), alle Autos und ihre Farben und Charaktere,
alle level und das Ende. Es darf nichts fehlen."

**How Exotica keeps its textures.** Texture RAM (waveram 0) is 4M 32-bit words. A polygon names a texture by its base
word, its format (0 to 4) and its width; format 0 holds two texels a word, the others one. Palettes are 256 entries
(`m_pal_table`). A picture is therefore (base, format, width, the rows the polygons read, the palette), and the file
name `tex_<hash>.png` is the hash of the decoded RGBA, so equal names are equal pictures.

**Export.** `export_textures = true` (or `--export-textures`) with the OpenGL or Vulkan renderer: every picture drawn
goes to `textures/exotica/dump/` once it has stood still for 60 frames (`src/video/zeus2_texrepl.{h,cpp}`). The rows
the polygons read are kept per texture, snapped to 8 and merged; see-through texels get the colour of their visible
neighbours (alpha stays 0). `pictures.txt`: `tex_<hash>.png base <hex> fmt <n> width <n> rows <first> <count>`.

**Replacement: the pack** (since 15 December, like the V-Unit games). `replace_textures_exotica = true` (default; off
in "Original") loads `textures/exotica/replace/pack.ctp` (format "CTPZ"). `py tools/texpack/mkpack_exo.py
textures/exotica [--from upscaled|dump] [--mb 2048]` builds it from `dump/` (with `pictures.txt`) and `upscaled/` (same
names, any size; a picture missing there is taken from the dump); the file format is described at the top of the tool.
Loose PNGs in `replace/` are not read any more (the log says to build the pack).

- **Layers.** Graphics cards take at most 2048 layers and the complete export has 3,224 pictures, so a layer of 2048 ×
  2048 holds many: each picture is resampled into a rectangle whose sides are powers of two (32 up to the layer) at a
  place that is a multiple of its size. The tool halves every rectangle while the pack would need more than `--mb` of
  graphics memory or more than 2048 layers. BC7 with every smaller level down to 4 × 4 (texconv, as for the V-Unit
  packs); the shader samples the rectangle half a texel inside and never at a level where the rectangle is less than
  four texels (a BC7 block) across. `texture_mipmaps = false` loads the first level only.
- **Textures read in part.** A texture the game reads only in part at the moment (fewer rows, or rows whose neighbours
  are still being loaded) has another hash than the exported picture. The pack holds every place of the export (start
  word, format, width, rows) with the hash of each row (FNV-1a over the RGBA as the game decodes it, see-through
  texels as 0); such a texture is drawn from the picture at the same place whose rows contain it and whose rows' hashes
  match (up to 5 % may differ, the loading edges).
- **Checked** (15 December): the complete export inverted as a pack (67 layers, 357 MB of graphics memory, 248 MB on
  disk, built in 90 s): every texture of a drive replaced, OpenGL and Vulkan alike (0.1 % of pixels apart); against the
  PNG loader before the pack 1.6 % of pixels apart (the BC7 compression). A pack from an older export (3,020 pictures):
  all 449 lookups of parts during a drive found their picture.

**The complete export** (`texwork/exotica/dump`, 15 December 2026). Headless (`exotica_headless`, module, `EXPORT=`,
`AUTOPILOT=`, `POKE=`), the runs' folders joined by name (`tools/texpack/merge_exo.py`):

- **Tour and ending.** "Cruise Exotica" with the autopilot goes on through all twelve tracks (Hong Kong, Las Vegas,
  Alaska, Atlantis, India, Ireland, Korea, Sahara, Holland, Amazon, Tibet, Mars) to the ending (the seal with the
  cows); credits keep it going after a lost race. Several tours, one with the race time kept up so that every race
  runs to its finish line (the later sections of each track only show then).
- **Tracks by themselves.** The track ring is chosen by the wheel's position (Atlantis 0-40, Vegas 48-60, India 72,
  Amazon 84-96, Alaska 108-120, Cruise Exotica / Hong Kong ~130, Korea 144-156, Sahara 168-180, Mars 192, Holland
  204-216, Tibet 228-255). Ireland and Hong Kong have no icon; the tour drives both. Holding View 2 at the track
  selection (a tip found on the web for "two hidden tracks") changed nothing in version 2.4.
- **Every car in every colour, every driver.** 12 cars in three sets of four (`FUNKY`, `TRIPPY`, `RUST BUCKET`,
  `JETCAR 2000`, `ROAD KING`, `MUSCLE`, `ZEPHYR` besides the Jeep, Prowler, Corvette, Hummer and Mustang): the wheel's
  position picks one of four (0-40, 80-128, 170, 210-255), View 1 steps to the next set, View 3 to the next of five
  colours, View 2 to the next driver (ten, then the same ten with big heads). 60 runs (each car in each colour, the
  drivers spread over them, each race with the three camera views) selected in the car selection with its countdown
  held (RAM 0x1038) and then raced.
- **The hidden car.** The Zephyr says "Secret car! 5,000 miles" and cannot be chosen without that many miles on a
  profile. RAM 0xF1 is the car (set × 4 + position); written to 11 after the choice, the race is run with the Zephyr:
  5 runs, one per colour.
- **Profile (keypad).** A key at the track selection opens "Enter PIN number"; # accepts, then "Enter name" on a
  licence plate (the wheel picks a letter, START or the gas takes it; the last symbol ends), then the welcome page
  (Hot Times, Track Records, Wins, Miles, "Free game every 10,000 miles") and a tour with the plate in the corner.
  KEYPAD bits: 1 = 0x2, 2 = 0x4, 3 = 0x1, 4 = 0x20, 5 = 0x40, 6 = 0x10, 7 = 0x200, 8 = 0x400, 9 = 0x100, 0 = 0x4000,
  # = 0x1000, * = 0x2000.
- **Places.** RAM 0x1077 is the place shown, but the result is counted anew at the finish. Opponents' records: 9 of
  0xE3 words from 0x10C05, the player's the tenth (0x11400; other places in later races, `zeus2_player_car`); +0x13 the way along the track (orders the places), +0x53
  the speed. Speed 0 for all nine (only during a race, RAM 0x78 = 1) gives a real first place, for seven a real third;
  the race time (also 0x1038) is kept above 20 so the slow autopilot reaches the finish. Seen then: "FINISH", the
  results with 1st / 2nd / 3rd.
- **Attract mode** 60,000 frames (Club Exotica, "Register now", the Hot Times tables, "1st place!", "Free race", the
  demo races), the continue screen ("Continue now!"), the results of lost races.

- **Each track to its finish.** One race per selectable track with the time held (11 runs, 45,000 frames each): the
  results banners with the track names and "New HOT TIME".

**Result.** 3,224 pictures (3,236 places in `pictures.txt`) from about 100 runs. Check: three new runs with other
cars, colours, drivers and tracks (Road King / Tibet, Prowler / Alaska, Muscle / Amazon, 30,000 frames each, 1,939
pictures) found no picture the export lacks except two that are exact parts of exported pictures (0 % different texels;
the pack finds those, see above). An earlier check before the track runs found 88 of 2,470 missing: results
banners and the "New HOT TIME" page, now in the export, and parts of known pictures.

Not seen in any run: the free game for 10,000 miles (it needs 10,000 miles on a profile). One run of about 100 crashed
(headless, Mars, frame 40,000; see STATUS.md); run again, it did not.

## California Speed (Voodoo 1): export, upscale and pack (22 and 23 December 2026)

The user: "Ueberpruefe und exportiere uebrigens die California speed Texturen mach den upscale wie bei den anderen und
Pack das Paket in mein ordner".

**The check found the export wrong.** A first export (1,624 pictures) was upscaled and packed; in the game the
replacements showed other textures' pictures. Replacing with the exported originals themselves showed the same (27 % of
a menu picture's pixels wrong), so the fault was the export's: every picture was 256 wide or high. A Voodoo texture
smaller than 256 is a lower level of the TMU's 256 (`lodmin`); `VoodooTexRepl::texture` took level 0's address and
size. Now it takes the largest level the texture has, as the rasterizer picks it. With the new export's originals as
replacements the pictures are the game's (0.03 and 0.04 % of the pixels more than 40 apart at 4x).

**Export.** `calspeed_headless --gpu 1 --gpu-dump DIR --autopilot --menu-wheel N --frames 26000` for N = 0, 40, 60, 80,
90, 100, 115, 156, 176, 186, 196, 216, 226, 236 (three to five races each) and the attract mode for 40,000 frames:
1,152 pictures (`texwork/calspeed/dump`), from 2 x 2 to 256 x 256. **Not proven complete:** which tracks and cars the
runs reached was not worked out, no control run was made, and the endings, the high-score entry and the service menu
were not visited.

**Left as the game's.** 63 pictures are one 64 x 64 texture (base 373000, format 5) whose palette the game changes all
the time (`texwork/calspeed/animated.txt`): each palette is a hash of its own, a replacement would only fit one of
them.

**Upscale**, as for the other games: `classify.py` (575 photo, 577 drawn), `upscale.py` with 4x-PBRify_UpscalerV4 for
photo and 4xHDcube4 for drawn. Pictures with a side of 256 at twice their size (`OUTSCALE=2`), smaller ones at four
times.

**Pack.** As loose PNGs the game gives every picture an uncompressed layer of the largest size: over 2 GB for a full
set, which the game halved to fit `texture_pack_mb` - no gain. `tools/texpack/mkpack_cs.py texwork/calspeed` writes
`replace/pack.ctp`: Cruis'n Exotica's file with one picture a layer (512 x 512, BC7, eight levels) and no places.
1,089 pictures, 268 MB on disk, 362 MB of graphics memory. `VoodooTexRepl::load` reads it before it looks for PNGs
(where a pack lies, PNGs beside it are not read). Checked headless at 4x, OpenGL and Vulkan (the two 0.00 % apart):
the transmission menu and a race, every picture in its place, grass, road and walls sharper. Not looked at on the
user's screen.

## San Francisco Rush 2049 (Voodoo 3): export and replacement (25 December 2026)

The same code again, folder `textures/rush2049`, switch `replace_textures_rush2049`. One race in the headless tool
(`--gpu-dump`) wrote 447 pictures and `pictures.txt`; all 447 put back recoloured at twice the size (`--gpu-replace`)
show in the world and in the HUD. There is no autopilot for this game: the export covers the track and the car of that
race and the screens before it. The pack: "The Rush games' packs" below.

CART Fury (28 December 2026) likewise: folder `textures/cartfury`, switch `replace_textures_cartfury`; no pack yet.

## San Francisco Rush and The Rock (Voodoo 1): export, replacement, pack (25 December 2026)

The same code as California Speed's (`VoodooTexRepl`), folders `textures/rush` and `textures/rock`, one switch a game
(`replace_textures_rush`, `replace_textures_rock`); the board's second texture unit is covered. One autopilot run of the
game program with `--export-textures` wrote 469 pictures in Rush and 465 in The Rock (not complete: the tracks and cars
one run sees). Checked: every exported picture inverted and put back shows inverted, the originals put back give the game's
picture (0.1 to 0.5 % of the pixels more than 40 apart); a `pack.ctp` from
`tools/texpack/mkpack_cs.py` works with OpenGL and Vulkan.

## The Rush games' packs (26 December 2026)

The user, on the limit of 2,048 pictures: "ja unbedingt anheben. dann pakete bauen".

**The limit** is the graphics card's: 2,048 layers in an array of textures (RTX 3060; what OpenGL 4.5 promises), and a
picture is a layer. Several pictures in one layer, as Exotica's pack has them, mix at their edges where the anisotropic
filter reads far past a texture's end - every seam of a road seen at a flat angle. So the Voodoo's shader reads four arrays
(`IVideoBackend::kReplSets`; bindings 2, 7, 8, 9), one a shape: the full size, half as high, half as wide, half of both. A
picture keeps a layer of its own, up to 8,192 fit, and a wide one takes half the memory of a square one. `pack.ctp` has a
version 2 for it (`mkpack_cs.py`'s head describes it); version 1 (California Speed's packs) is read as before. Loose PNGs
go the same way. An array that is full gives to a larger shape. The pictures are unpacked by up to eight threads.

**A replaced texture without transparency stays without** (`VoodooGpu::opaque`, bit 31 of the picture's word). Before, a
triangle with a replacement was always taken as see-through; the Rush games draw everything with the blend on, so each
triangle over another would have been a batch of its own (`VoodooGpu::solid`).

**Upscale** (`upscale.py`): the textures from the disk (RUSH.md, "The textures on the disk"), 8,804 different ones for the
three games. 4x-PBRify_UpscalerV4 for photographs in the tracks' folders (3,550), 4xHDcube4 for everything else: the cars
(it takes the old dither out; PBRify kept it as streaks, and a car's damaged side was "drawn" where the whole one was
"photo"), displays, writing. Four times the size, with a side of 256 twice. New in the tool: `WRAP=auto` (a picture whose
edges meet is read on round them: no seam in roads and walls), `EDGE=2` (the cut-outs' hidden texels are magenta or white:
the two next to the edge take its colours, no fringe), `BATCH`, `HALF`. The films' frames are not upscaled.

Then `finish.py` (new), once over `upscaled/`: the local mean back to the export's (a model shifts flat colours: 2.7 steps
in the mean, 0.3 after it), black stays black (a black of 2 shows as dots through the Voodoo's 565 dither), plain gradients
(30 more of them have a few steps between their rows, up to 16) resized instead of drawn by a model, and smoke, glows and shadows with the export's own transparency (the alpha model is
made for cut-outs: a cloud got corners).

**The packs** (`mkpack_cs.py texwork/<game>`, all pictures, `texwork/<game>/replace/pack.ctp`):

| | pictures | on disk | graphics memory |
| --- | --- | --- | --- |
| San Francisco Rush | 2,657 | 301 MB | 375 MB |
| The Rock | 3,841 | 473 MB | 582 MB |
| Rush 2049, both versions | 3,583 | 453 MB | 602 MB |

**In the games** (hidden, one race each; Rush, The Rock, Rush 2049 Special Edition and 1.04): the picture's mean brightness stays
within 0.6 of 255, OpenGL and Vulkan agree (0.001 % of the pixels more than 40 apart, Rush). The user's settings (Vulkan, 4x,
21:9, 3440 x 1440), without and with the pack, milliseconds for a frame of the game, mean and 99th percentile: Rush
10.6 / 14.2 and 11.6 / 15.5, The Rock 8.7 / 12.9 and 9.3 / 12.9, Rush 2049 SE 8.6 / 13.6 and 8.9 / 14.3; the number of
draws is the same. Measured in the card's memory: 0.4 to 0.6 GB more. **Left:** where two different pieces of road meet, the
original blends over one of its texels, the pack over a quarter of that, so the edge is a little sharper.

**Checked:** Rush with a pack of its own original pictures against no pack: equal but for the filter (0.13 to 0.7 % of the
pixels more than 40 apart), OpenGL and Vulkan; California Speed's pack in the old and the new program: equal (46 of
785,000 pixels more than 5 apart in one of three pictures); 900 inverted PNGs show inverted; Vulkan's validation layer
silent; builds under Linux.

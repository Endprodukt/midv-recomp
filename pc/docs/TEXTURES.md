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

War Gods (13 December 2026, 17 pictures of the whole-game dump: arena stone, skies, fonts, Grox's skin, costumes,
fur, a planet, cut-outs): UltraSharpV2, HDcube4 and the newer **4x-PBRify_UpscalerV4** (kim2091, 19 May 2025, CC0,
DAT2, made for 2000s game textures; in `D:\Chainner`, sha256 82db39e3...). Colour faithfulness, each result shrunk
back to the original's size and compared (mean deviation per channel): UltraSharpV2 2.6, PBRify V4 3.0, HDcube4 4.0,
PBRify DAT2 V1 4.7 (greyer, more contrast: out). PBRify V4 is the calmest on large photographed surfaces (fewer colour
blotches than UltraSharpV2 on the planet and on fur, less grain than HDcube4), a little softer, faint halos around
text; HDcube4 keeps the crispest letters. Same speed as UltraSharpV2 (DAT2). Pictures:
`build/upscale-vergleich/wargods_modelle_*.png`.

**SeedVR2** (diffusion, ByteDance; tried 13 December 2026 on 11 War Gods pictures incl. a face, a hand, chests, a
belt; set up in `D:\SeedVR2` with ComfyUI's Python, the extra packages in `D:\SeedVR2\deps`, `run.py` starts the
node's command-line tool; 15 GB with the 3B fp16 and the 7B sharp fp8 model): **not for the pack.** It invents what
is not there: a honeycomb mesh on a gold belt, a scale pattern and letter-like marks on a costume. It keeps the
palette pictures' pixel steps at hard edges (beard, Grox's outline) as if they were real, and leaves black specks
along outlines. Colour deviation 6.5 (3B) and 6.7 (7B) against PBRify V4's 3.8 and HDcube4's 5.3 on the same set.
Good only on hands and fur (soft, natural). 14 to 24 s a picture on an RTX 3060 (alone on the card; two runs at once
spill out of the 12 GB and take minutes). Pictures: `build/upscale-vergleich/wargods_seedvr2_*.png`.

## War Gods' pack (13 December 2026)

Built from the whole-game export (STATUS.md, "Texture export of the whole game"; 3,791 pictures, 45 million texels).
Working folder `F:\cruisin-usa-pc\texwork\wargods` (dump copy, `classes.txt`, `upscaled/` 1 GB); only `pack.ctp` goes to
`RELEASE/textures/wargods/replace/`. Classes: the racing games' rule (`classify.py`: colours and flatness) does not
work here - the digitised fighters are flat in both directions (stored enlarged), so skin came out as "drawn". Used:
`drawn` = fewer than 8 colours, or at most 20 colours and mostly green (the game's font): 136 pictures, `4xHDcube4`;
everything else `4x-PBRify_UpscalerV4` (3,655, 29 minutes on an RTX 3060); transparency `4xHDcube-Alpha`.

`mkpack.py wargods --each`: War Gods loads the same pictures into many rows of its texture memory (3,700 pictures at
18,468 places), and the strip-shaped runs needed 1,252 layers (255 is the most). With `--each` every picture stands
alone, one with the same texels at the same column is in the atlas once (each place its own dy), and pictures are
packed in two dimensions at their columns: 198 layers, 693 MB on disk, about 1.04 GB of graphics memory without the
smaller levels (`texture_pack_mb` 2048 is enough). A polygon that reads across two pictures keeps the original texture
(27 rectangles in a game). USA and World build as before (without `--each`).

By place alone 97.9 % of the textured polygons were replaced (headless, `REPLACE=... WGTOUR=3`, 40,000 frames, five
fights; 98.1 % without blood): the misses, 2 to 8 % in single fights, were fighters' parts at places of the texture
memory where the export never saw them - the game puts them wherever its loader has room, not the same from run to run.

**Found by content** (14 December 2026): `--each` also writes a fingerprint per picture at the end of the pack
(section `FPR2`, ignored by older programs): the picture's row with the most changes from texel to texel, as a
polynomial hash of one value per texel (same as the left one; see-through). The pattern, not the colours, so that a
fighter in another palette matches too. When no place holds a polygon's rectangle, `TexRepl::find_by_content` reads
the rows near it once (prefix sums of those values, so every picture width's signature is one step), looks the
signatures up, checks the whole picture's texel hash where one matches and adds a place with the picture's atlas
position. A rectangle searched for in vain is searched again after 30, 60 ... 3,840 frames. Result in the same run:
**99.88 %** (39 places found), search time at most 46 ms per 600 frames, the longest single search 5.7 ms (the first
version, FNV per row and width: 79 ms). The rest (0.12 %): rectangles that read across two pictures. Only packs built
with `--each` carry fingerprints; USA and World are unchanged. In-game pictures (attract mode, the user's video
settings): `build/upscale-vergleich/wargods_ingame_*.png`.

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
   only when no other place uses it. Exports made before 14 December (USA, World, War Gods' first) lost pictures this way.
3. **`merge.py` left out pictures that lay inside a larger one with the same pixels.** The larger one serves them only
   while all of it is in texture memory. War Gods loads its fighters piece by piece, with other texels around them.
   This rule is off by default now (`--drop-parts` keeps the old rule). Instead `mkpack.py --each` keeps such a
   picture's entry, with its own texel hash, and draws it from the larger one's place in the atlas. That way it takes
   no room of its own: War Gods has 1,105 such pictures, and without sharing it would need 268 layers.

Two faults were in the lookup (`TexRepl::lookup`):
- **At most 256 places were taken around a rectangle** (`cand[256]`). War Gods has 600 to 850 places around a
  fighter's rows (every fight's own), so the place that held the rectangle was often left out. The lookup now takes
  all of them, and up to 64 groups instead of 16. This was the cause of War Gods' last 0.1 to 0.3 %.
- **When two groups covered a rectangle, the first one found won**, even if it missed a few columns (allowed: the
  export's border of up to 4 texels). Off Road's race time drew the right part of its "0" from the picture beside
  the digits: a half "C" with a yellow edge. Now the group covering most of the rectangle wins.

**War Gods after the faults were fixed:** the export was redone with the fixed exporter (20 tours, ten fighters, with
and without blood, plus the attract mode for 300,000 frames). The result is 4,820 pictures at 29,985 places,
482 million texels; 426 pictures came only from the merge fix, 291 from the export fixes. Pack: 832 MB, 232 layers,
about 1.2 GB of graphics memory (2048 MB setting). Check against this pack (headless, `WGHEAP=1 WM=256 WMPAGE=1`):

| Run | Result |
|---|---|
| attract mode, 150,000 frames | 99.996 % |
| tour 1 with blood, 60,000 frames | 100.000 % |
| tour 3 without blood | 99.989 % |
| tour 5 with blood | 99.998 % |
| tour 8 without blood | 99.976 % |

Before these fixes the same runs gave 99.70 to 99.88 %. What is still missing is only rectangles of a single texel
value, one colour, which look the same upscaled. The search by content took at most 32 ms per 600 frames.

One of the 20 tours (fighter 3 with blood) stopped after a fatality; see STATUS.md. Its export is not in the pack.
Fighter 3's tour without blood is.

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

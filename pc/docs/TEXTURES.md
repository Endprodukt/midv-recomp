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

Put PNGs with the same names into `textures/<game>/replace/`, together with `pictures.txt` (or leave the list in
`textures/<game>/dump/`; both are read). Any size in the picture's proportions works, e.g. an AI upscale by 4. `replace_textures`
is true by default. A polygon draws the replacement when the strip holds the exported texels at the picture's place and
the palette in use gives them the exported colours; otherwise the original texture.

Checked: the export of a run put straight back as the replacement reproduces the run's pictures (40 pictures at 1x:
no pixel more than 48/255 off apart from 600 at polygon edges; the rest is the bilinear resampling into the layer).

Drawn without the key (the black panel behind the checkpoint's "CHECK" and digits), a see-through texel of the
replacement shows the palette's colour for texel 0, as in the original. Until 5 October it showed the neighbours' colour
that the export puts under see-through texels: a dark red box behind "CHECK", green ones behind the digits.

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
## Pack files: BC7 (5 October)

`textures/<game>/replace/pack.ctp` is the atlas made beforehand, with its layers in BC7, the block compression the
graphics card reads directly. When it is there, it is used and the loose PNGs are not read.

| | loose PNGs | pack.ctp |
|---|---|---|
| World, 808 pictures at 4x: on disk | 1009 MB | 481 MB |
| World: graphics memory | 3.1 GB | 784 MB |
| World: loading | 2.5 s | 0.6 s |
| USA, 423 pictures at 4x: on disk | 353 MB | 176 MB |
| USA: graphics memory | 1.2 GB | 288 MB |

`py -3.10 tools/texpack/mkpack.py <folder of PNGs with pictures.txt> <pack.ctp>` builds it: the same packing as the
loader's, BC7 by Microsoft's texconv (the one that comes with chaiNNer; it encodes on the GPU: 2 minutes for World),
zlib around each layer. The file format is described at the top of the script. Against the PNG pack a game picture
differs by less than 16/255 in all but 100 to 200 pixels (cut-out edges); a layer decoded again: 41.5 dB.
The upscaled PNGs are kept in `textures/<game>/upscaled` (not read by the game): after changing one, build the pack again.
A pack file that needs more than `texture_pack_mb` is not loaded (the log says so); the PNGs, if present, are then used.

Found on the way: Vulkan copied a layer of the atlas through the staging buffer in one piece, and a 4096 x 4096 RGBA8
layer is 64 MB against a slot's 32 MB. It is copied in bands now.
## Limitations, in order of weight

1. **GPU memory.** The pictures of a pack share the layers of one array texture (an atlas, since 5 October; before,
   every picture took a layer of its own and a 4x pack stopped after 64 pictures). All pictures are brought to the
   pack's scale - pixels per texel, the finest picture's, as 1, 2, 4 or 8 - and packed in rows into layers of 4096 x 4096
   (2048 below 4x). `texture_pack_mb` in `cruisn.ini` (2048) limits the memory; a pack that needs more is loaded as a
   whole at half its scale, and the log says so. Measured: 416 pictures of World (14 million texels) at 4x take 19 layers,
   1.2 GB, and 1.1 s to decode and pack; three quarters of the layers' area is used. A complete pack of a game at 4x will
   be larger than 2 GB; loading only the track's pictures would be the next step. Not done.
2. **Palette fades.** The palette must give the picture's texels exactly the exported colours. While the game fades a
   palette (the start of a race, the end of the attract mode) the original texture shows and the replacement comes
   back when the fade is over. A tolerant match (the exported colours of the used entries kept in the list, nearest
   wins) would remove that; not done.
3. **Variants are separate files**: a car in five colours is five pictures to upscale.
4. Pictures that the game draws both as a picture and as a mask (one colour, texel 0 see-through) are exported as
   pictures; drawn as a mask, the replacement gives the shape and the polygon the colour.

## Where it lives

`pc/src/video/texrepl.{h,cpp}` (export, index, lookup), the replacement branch of `kQuadFrag` in
`pc/src/video/shader_src.h` (the layer, the picture's origin in it, its place in the strip and the pack's scale come with the polygon:
`GpuQuad::edge` and the high half of `GpuQuad::texbase`), `MidVUnit::gpu_add_quad` (the call per polygon).

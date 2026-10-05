# Texture export and texture packs

State: 4 October 2026. Both games, both GPU backends.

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
to `textures/dump/` once nothing new was added to it for about a second and its texels have stood still that long (the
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

Put PNGs with the same names into `textures/replace/`, together with `pictures.txt` (or leave the list in
`textures/dump/`; both are read). Any size in the picture's proportions works, e.g. an AI upscale by 4. `replace_textures`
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
says the file was changed outside it, once). A full 4x pack does not fit yet: see limitation 1.

## Limitations, in order of weight

1. **GPU memory.** Every picture gets a square layer of the pack's finest resolution (the largest picture's larger side,
   rounded up to a power of two, at most 2048): a 10 x 13 glyph upscaled to 40 x 52 still takes a full layer. The budget
   is 1 GB; at 1024 x 1024 that is 256 pictures, at 2048 x 2048 64, and the rest of the pack is not loaded (said in the
   log). The fix is an atlas: pictures packed into shared layers, which the lookup already allows for (it hands the
   shader the picture's place, not a block). Not done.
2. **Palette fades.** The palette must give the picture's texels exactly the exported colours. While the game fades a
   palette (the start of a race, the end of the attract mode) the original texture shows and the replacement comes
   back when the fade is over. A tolerant match (the exported colours of the used entries kept in the list, nearest
   wins) would remove that; not done.
3. **Variants are separate files**: a car in five colours is five pictures to upscale.
4. Pictures that the game draws both as a picture and as a mask (one colour, texel 0 see-through) are exported as
   pictures; drawn as a mask, the replacement gives the shape and the polygon the colour.

## Where it lives

`pc/src/video/texrepl.{h,cpp}` (export, index, lookup), the replacement branch of `kQuadFrag` in
`pc/src/video/shader_src.h` (the layer, the picture's place in the strip and its larger side come with the polygon:
`GpuQuad::edge` and the high half of `GpuQuad::texbase`), `MidVUnit::gpu_add_quad` (the call per polygon).

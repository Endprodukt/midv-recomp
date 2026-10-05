// Texture export and replacement.
//
// Texture RAM is a strip 256 texels wide and 16384 rows high (8 bit palette indices); a polygon reads a 256 x 256 window that starts
// at any row (texbase), takes its texels from a rectangle of that window (its texture coordinates) and picks its palette per polygon
// (pixdata). The strip holds the pictures of the track packed one after another: a car's side, a font, a sky; a picture is
// made of the rectangles of the polygons that draw it.
//
//  * export:  the rectangles the polygons read are collected, in strip coordinates; rectangles that overlap or touch and are
//             drawn with the same palette are one picture. (Earlier the strip was cut into fixed blocks of 256 rows and every
//             block was a file: a picture that straddled a block boundary came out in two halves, and a block held pieces of
//             several pictures, each with the palette of whichever polygon came first.) Once nothing has been added to a
//             picture for a while and its texels have not changed, it is written as one file of its own size, tex_<hash>.png,
//             coloured through the palette it was drawn with (texel 0 transparent where the polygons use the texture keyed),
//             and listed in pictures.txt with its place in the strip. A picture that grows after it was written (more of it
//             came into view) is written again under its new name and the old file is removed. A file whose texels are
//             no longer in the strip stays: the next track has loaded its own pictures over that place.
//             Figures (the dancers and flag girls, the crowd) are polygon models like the cars: their sheet holds the
//             parts - bodies, arms, legs, some shared between figures - and the game maps slanted pieces of it onto
//             the limbs. There is no assembled picture of such a figure in the game; the sheet is exported as it is.
//             See-through texels get the colour of the nearest visible ones (their alpha stays 0), so that an upscaler
//             does not mix the cut-outs' edges with a background colour.
//             The game draws the same texels with different palettes: a cliff is rock under one and foliage under
//             another, the road is asphalt or grass, a font is green or white, a car comes in five colours. So a picture
//             is one region of texels drawn with one palette (variants mode, the default), and the file name depends on
//             the colours as well. Merged mode makes one file per region in the first palette seen: fewer files, but a
//             replacement then shows that colouring wherever the texels are drawn.
//  * replace: a PNG with the same name in the replace folder (any size, in the picture's proportions, e.g. an AI upscale of
//             the export) is drawn instead of the original texture. pictures.txt (the replace folder's, else the dump
//             folder's) says where the picture sits in the strip and which palette it was drawn with; before it is used,
//             the texels there are checked to be the exported ones, and the palette in use to give the exported colours.
//             The pictures of the pack share the layers of one array texture (an atlas): each at the pack's scale (pixels
//             per texel: 1, 2, 4 or 8), in a cell of its own.
//             pack.ctp in the replace folder is such an atlas made beforehand (tools/texpack/mkpack.py), its layers in
//             BC7: it is used instead of the loose PNGs, takes a quarter of their graphics memory and needs no decoding.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct GpuQuad;

class TexRepl
{
public:
	struct Config
	{
		std::string dump_dir, repl_dir;
		bool dump = false, replace = false;
		int budget_mb = 2048;    // replace: GPU memory for the pack; a pack that needs more is loaded at half its scale
		bool variants = true;    // export: a picture is one region and one palette (see above); false: one file per region
	};

	TexRepl();
	~TexRepl();   // waits for the dump files still being written
	TexRepl(const TexRepl &) = delete;
	TexRepl &operator=(const TexRepl &) = delete;

	void configure(const Config &c) { m_c = c; }
	bool active() const { return m_c.dump || m_layers > 0; }
	bool exporting() const { return m_c.dump; }
	// load the replacement folder; returns the number of pictures found
	int load(std::string &log);
	int resolution() const { return m_res; }
	int layers() const { return m_layers; }
	bool bc7() const { return m_bc7; }   // the layers are BC7 blocks (a pack file), not RGBA8
	const std::vector<uint8_t> &layer_rgba(int i) const { return m_pages[size_t(i)]; }
	void release_layers() { m_pages.clear(); m_pages.shrink_to_fit(); }   // once they are on the GPU (up to budget_mb of RAM)

	// For a textured polygon: `dma` = its 16 queue words (flags, palette base, texture coordinates, texture base), `ram` = texture
	// RAM (4 MB), `pal` = palette (0x00RRGGBB, 32768 entries), `tex_gen` changes whenever texture RAM is written. Fills the
	// polygon's replacement fields in `g` (GpuQuad: `edge` and the high half of `texbase`, see there) when a replacement
	// picture holds its rectangle; `g` may be null. In export mode it also records the rectangle.
	void lookup(const uint16_t *dma, const uint8_t *ram, const uint32_t *pal, uint64_t tex_gen, GpuQuad *g);

	// once per frame: writes the pictures nothing was added to for a while. A picture whose texels have changed in the
	// meantime (the game streams textures in over several frames) waits until they stand still.
	void tick(const uint8_t *ram, const uint32_t *pal) { m_frame++; if (m_dirty) flush_pending(ram, pal, false); }
	void flush(const uint8_t *ram, const uint32_t *pal) { flush_pending(ram, pal, true); }

	int dumped() const { return int(m_written); }


private:
	struct Rect { int c0, c1, r0, r1; };   // texels of the strip, inclusive: columns 0..255, rows 0..16383
	// rectangles up to this far apart belong to one picture: the letters of a font are packed with one empty column between
	// them, and a car's parts with two or three (counted from an export of Cruis'n USA's first track)
	static constexpr int kGap = 4;
	static bool touches(const Rect &a, const Rect &b) { return a.c0 <= b.c1 + 1 + kGap && b.c0 <= a.c1 + 1 + kGap && a.r0 <= b.r1 + 1 + kGap && b.r0 <= a.r1 + 1 + kGap; }
	static bool contains(const Rect &a, const Rect &b) { return a.c0 <= b.c0 && b.c1 <= a.c1 && a.r0 <= b.r0 && b.r1 <= a.r1; }
	static Rect joined(const Rect &a, const Rect &b);
	static uint64_t data_hash(const uint8_t *ram, const Rect &r, uint32_t *used = nullptr);   // used: the texel values that occur, as 256 bits
	static uint64_t palette_hash(const uint32_t *pal, uint32_t pix, const uint32_t *used);    // the colours those texels have under palette base `pix`
	// a line of pictures.txt: the file, where the picture sits (first column and row, size), the hash of its texels and, for a
	// palette variant, of its palette (0: the picture stands for every palette)
	struct Entry { std::string file; int c0 = 0, r0 = 0, w = 0, h = 0; uint64_t hash = 0, pal = 0; };
	static std::vector<Entry> read_index(const std::string &dir);

	// ---- export
	struct Picture
	{
		Rect r{};
		uint32_t pix = 0;                 // palette base: the first polygon's (variants: every polygon's, see record)
		int solid = -1;                   // >= 0: the texture serves as a mask, drawn in this colour
		bool keyed = false;               // texel 0 is see-through
		std::unordered_set<uint64_t> rects;   // polygon rectangles already recorded
		uint64_t gen = 0;                 // tex_gen when last recorded
		uint64_t hash = 0;                // of its texels when last looked at (0: not yet)
		int age = 0;                      // frames since something was added
		bool dirty = false;               // added to since it was written
		std::string file;                 // name it was last written under,
		Rect wr{}; uint64_t whash = 0;    // ...with this rectangle and these texels
		uint32_t checked = 0;             // the frame in which those texels were last looked for (record)
	};
	uint32_t m_frame = 1;
	std::vector<Picture> m_pics;
	std::vector<Entry> m_index;           // pictures.txt of the dump folder: earlier sessions and this one
	bool m_index_loaded = false;
	void record(const Rect &r, uint32_t pix, int solid, bool keyed, uint64_t tex_gen, const uint8_t *ram);
	void flush_pending(const uint8_t *ram, const uint32_t *pal, bool all);
	void forget_file(const std::string &file);
	void write_index();
	struct DumpWriter;                    // one background thread that encodes and writes the PNG files
	std::unique_ptr<DumpWriter> m_writer;
	bool m_dirty = false;
	int m_written = 0;

	// ---- replacement
	struct Place                          // where a picture of the pack sits in the strip
	{
		Rect r{};
		uint64_t hash = 0, pal = 0;
		uint32_t edge = 0, row0 = 0;      // what the polygon carries (GpuQuad::edge, the high half of GpuQuad::texbase)
		uint64_t checked = ~0ull;         // tex_gen for which `ok` was decided (the strip holds the exported texels there)
		bool ok = false;
		uint32_t used[8] = {};            // the texel values of the picture (found with `ok`)
	};
	std::vector<Place> m_places;
	struct Found { uint64_t gen = 0; uint32_t edge = 0, row0 = 0; int place = -1; uint64_t pal = 0; };   // what lookup found for a polygon rectangle
	std::unordered_map<uint64_t, Found> m_cache;                      // (texbase, texture rectangle[, palette base]) -> last answer
	bool m_variant_places = false;                                    // the pack has palette variants: the palette in use decides

	Config m_c;
	int m_res = 0, m_layers = 0;
	bool m_bc7 = false;
	bool load_pack(const std::string &path, std::string &log);
	std::vector<std::vector<uint8_t>> m_pages;
};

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
//  * replace: textures/<game>/replace/pack.ctp (built by tools/texpack/mkpack.py from the dump and the upscaled PNGs)
//             holds the pictures at the pack's scale (1, 2 or 4 pixels per texel) in an atlas whose layers are laid out like
//             the strip: a picture sits at its own column and, together with the pictures next to it in the strip, at a
//             common row offset, so that a polygon reading across two neighbouring pictures finds them next to each other.
//             A replacement is chosen by the texels alone: before a picture is used, the strip is checked to hold the
//             texels it was made from. The palette in use does not have to be the exported one: the pack also holds the
//             colours the pictures were made with (one per texel), and the shader adds the difference between those and the
//             palette's colours of the moment - the tachometer's gradient and the engines' glow are palette animations, a
//             fade or another car colour is another palette, and all of them show on the replacement as on the original.
#pragma once

#include <algorithm>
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
		int budget_mb = 2048;    // replace: GPU memory for the pack; a pack that needs more is not loaded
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
	// the atlas: `layers` layers of hd_w x hd_h (BC7 blocks, one byte per pixel) and as many of ref_w x ref_h RGBA8 (the
	// pictures' exported colours, one texel each, alpha 255 inside a picture)
	int layers() const { return m_layers; }
	int hd_w() const { return m_hd_w; }
	int hd_h() const { return m_hd_h; }
	std::FILE *rect_log = nullptr;        // RECTFILE: every polygon rectangle once (see lookup)
	std::unordered_map<uint64_t, uint32_t> m_rects_seen;
	int mips() const { return m_mips; }   // levels of every HD layer (each half the one before), one after the other in layer_hd
	static constexpr int ref_w() { return 256; }
	static constexpr int ref_h() { return 1024; }
	const std::vector<uint8_t> &layer_hd(int i) const { return m_hd[size_t(i)]; }
	const std::vector<uint8_t> &layer_ref(int i) const { return m_ref[size_t(i)]; }
	void release_layers() { m_hd.clear(); m_hd.shrink_to_fit(); m_ref.clear(); m_ref.shrink_to_fit(); }   // once they are on the GPU

	// with a pack loaded: polygons given a replacement / not, since the counters were last read (headless statistics)
	uint64_t stat_hit = 0, stat_miss = 0;
	// For a textured polygon: `dma` = its 16 queue words (flags, palette base, texture coordinates, texture base), `ram` = texture
	// RAM (4 MB), `pal` = palette (0x00RRGGBB, 32768 entries), `tex_gen` changes whenever texture RAM is written. Fills the
	// polygon's replacement fields in `g` (GpuQuad: `edge` and the high half of `texbase`, see there) when a replacement
	// picture holds its rectangle; `g` may be null. In export mode it also records the rectangle.
	void lookup(const uint16_t *dma, const uint8_t *ram, const uint32_t *pal, uint64_t tex_gen, GpuQuad *g);
	// texture RAM rows lo..hi were written (every write the machine makes; see m_row_stamp)
	void rows_written(int lo, int hi)
	{
		if (m_row_stamp.empty()) return;
		lo = std::max(lo, 0); hi = std::min(hi, 16383);
		if (lo > hi) return;
		++m_stamp;
		for (int r = lo; r <= hi; r++) m_row_stamp[size_t(r)] = m_stamp;
		for (int b = lo >> 6; b <= hi >> 6; b++) m_blk_stamp[size_t(b)] = m_stamp;
	}

	// once per frame: writes the pictures nothing was added to for a while. A picture whose texels have changed in the
	// meantime (the game streams textures in over several frames) waits until they stand still.
	void tick(const uint8_t *ram, const uint32_t *pal) { m_frame++; if (m_dirty) flush_pending(ram, pal, false); }
	void flush(const uint8_t *ram, const uint32_t *pal) { flush_pending(ram, pal, true); }

	int dumped() const { return int(m_written); }
	bool m_log_misses = false;   // diagnostic: report every polygon rectangle without a replacement (stderr)
	void report_misses(std::FILE *out, int top) const;   // (diagnostic) the rectangles missed most often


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
		int waited = 0;                   // frames since it was first added to and not written since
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
	void forget_file(const std::string &file, const Rect &at);   // a place's line of pictures.txt (and the file, if nothing else uses it)
	void write_index();
	struct DumpWriter;                    // one background thread that encodes and writes the PNG files
	std::unique_ptr<DumpWriter> m_writer;
	bool m_dirty = false;
	int m_written = 0;

	// ---- replacement
	struct Place                          // where a picture of the pack sits in the strip
	{
		Rect r{};
		uint64_t hash = 0;                // of its texels
		uint32_t edge = 0;                // what the polygon carries (GpuQuad::edge): the layer and the row offset of the picture's run
		uint64_t checked = 0;             // m_stamp when `ok` was decided (the strip holds the exported texels there); 0: never
		bool ok = false;
		bool opaque = false;              // the export had no see-through texel: drawn with the key, texel 0 of the original decides
	};
	std::vector<Place> m_places;
	std::vector<std::vector<int>> m_bands;   // the places touching each band of 512 strip rows
	// What lookup found for a polygon rectangle, and when (m_stamp): it stands while none of the rows lo..hi (the rectangle,
	// the places it was decided by, the rows a search by content read) has been written since; a "nothing" also only while
	// no place has been found by content since (n_places).
	struct Found { uint64_t stamp = 0; uint32_t edge = 0; int lo = 0, hi = -1; size_t n_places = 0; };
	std::unordered_map<uint64_t, Found> m_cache;             // (texbase, texture rectangle) -> last answer
	// The last write to each texture RAM row, and to each block of 64 rows (the most recent of its rows), counted by m_stamp:
	// a place is checked again, and a rectangle looked up again, only when rows of its own were written. With the game's
	// tex_gen (every write of the whole memory) everything was decided again in every picture the game loaded textures in:
	// War Gods at a fight's start and at "PROVE YOURSELF!", 200 to 280 ms a picture (measured 14 December 2026, the user:
	// "ruckelt stark ... mit den Highres-Texturen").
	std::vector<uint64_t> m_row_stamp, m_blk_stamp;
	uint64_t m_stamp = 1;
	struct RectHash { uint64_t stamp = 0, hash = 0; };
	std::unordered_map<uint64_t, RectHash> m_rect_hash;      // a place's rectangle -> the hash of its texels, and when (m_stamp)
	struct HashPool;                                          // threads for lookup's big checks
	std::unique_ptr<HashPool> m_pool;
	uint64_t written_since(int lo, int hi) const;            // the newest stamp of rows lo..hi
	struct Miss { uint64_t n = 0; uint32_t first = 0; std::string what; };
	std::unordered_map<uint64_t, Miss> m_missed;              // (diagnostic) rectangles without a replacement: polygons, first frame, what
	// ---- by content (packs built with mkpack.py --each carry a fingerprint per picture; see find_by_content)
	struct Shape { int c0, w, h, fp_row; uint64_t hash; uint32_t layer; int atlas_row; bool opaque; };
	std::vector<Shape> m_shapes;
	std::unordered_map<uint64_t, std::vector<int>> m_by_fp;   // (column, width, opaque, signature of the fingerprint row) -> shapes
	struct Span { int c0, w, maxh; };                          // the columns the shapes sit at, and the tallest there
	std::vector<Span> m_spans;
	std::vector<uint64_t> m_rowsig;                            // find_by_content: the rows' signature sums (kept, not to allocate each time)
	std::unordered_set<uint64_t> m_place_keys;                // places known (rectangle, texels, atlas position): none twice
	std::unordered_map<uint64_t, uint64_t> m_searched;        // rectangle (and palette) searched in vain -> frame of the last search, searches (high half)
	bool find_by_content(const Rect &r, const uint8_t *ram, const uint32_t *pal, uint32_t pix);
	static uint64_t fp_key(int c0, int w, bool opaque, uint64_t sig);
	static uint64_t place_key(const Rect &r, uint64_t hash, uint32_t edge);
public:
	uint64_t stat_found = 0, stat_search_ns = 0, stat_search_max_ns = 0;   // places found by content, time spent searching, the longest search (headless statistics)
private:
	static bool overlaps(const Rect &a, const Rect &b) { return a.c0 <= b.c1 && b.c0 <= a.c1 && a.r0 <= b.r1 && b.r0 <= a.r1; }

	Config m_c;
	int m_hd_w = 0, m_hd_h = 0, m_layers = 0, m_lk = 0, m_mips = 1;
	bool load_pack(const std::string &path, std::string &log);
	std::vector<std::vector<uint8_t>> m_hd, m_ref;
};

// Cruis'n Exotica: texture export and replacement (14 December 2026, the user: "Texture dumping und replacement muss in
// exotica moeglich sein"). The V-Unit games' TexRepl (texrepl.h) works on their texture strip; the Zeus 2 keeps its
// textures in waveram 0 in its own block layouts, so it has this class of its own, used by the GPU renderer (zeus2_gpu).
//
//  * a texture is what the polygons read from one start word (texbase) in one format and width: the rows they reach (their
//    v coordinates, in steps of 8 rows; overlapping row ranges are one texture) and the whole width. The game puts several
//    pictures one under the other behind one start word; each is a row range of its own;
//  * export (textures/exotica/dump): once a texture's rows have not grown for a second it is written as tex_<hash>.png, its
//    own size, coloured through the palette it was drawn with (the transparent index and the alpha of the 8-bit + alpha
//    format as alpha 0; see-through texels get the colour of the nearest visible ones, for an upscaler). The hash is that
//    of the picture: the same texels in another palette are another file, as in the V-Unit games' variants mode;
//  * replace: textures/exotica/replace/pack.ctp (built by tools/texpack/mkpack_exo.py from the export and the upscaled
//    PNGs, 15 December 2026, like the V-Unit games' packs): layers of BC7 with their smaller levels, each holding several
//    pictures in rectangles (the cards take at most 2048 layers; the complete export has more than 3000 pictures).
//    A texture the game reads only in part this time (fewer rows, or rows whose neighbours were still loading) has
//    another hash than the export's larger picture; it is drawn from that picture when the hashes of its rows, which the
//    pack holds for every place of the export, match (up to 5 % of them; 15 December: 74 of 88 pictures a check run
//    missed were such parts).
//    Which picture a texture is takes its whole picture and that hash: 84 ms for the textures of a race's first frame and
//    some 10 ms now and then on the way (an i5-13600K; the sound stopped with it - issue 20, 27 December 2026). So a texture
//    seen for the first time is drawn as it is and recognised after the frame, on several cores and for at most
//    RECOGNISE_MS a frame; one whose waveram only was written near, or that comes back, by a quick check of its words.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class IVideoBackend;
class zeus2_device;
struct zeus2_poly_extra_data;
struct zeus2_gpu_vertex;

class Zeus2TexRepl
{
public:
	struct Config
	{
		bool dump = false, replace = false, mipmaps = true;
		int budget_mb = 2048;
		std::string dump_dir, repl_dir;
	};
	void configure(const Config &c) { m_cfg = c; }
	bool active() const { return m_cfg.dump || !m_layer.empty(); }
	// the replacement pictures into the backend's layers (its context current); a line for the log
	std::string load(IVideoBackend *be);
	// a textured polygon: its replacement (layer + 1 | its rectangle << 11, see load; 0: none); rows: the picture's first row | its height << 16
	uint32_t polygon(zeus2_device &z, const zeus2_poly_extra_data &e, const zeus2_gpu_vertex *v, int n, uint32_t &rows);
	void waveram_write(uint32_t word) { m_gen++; m_block_gen[(word >> 16) & 63] = m_gen; }
	void recognise(zeus2_device &z);    // after a frame: the textures it met for the first time
	void frame_end(bool all = false);   // the export of what has settled (all: of everything still waiting, at the end)
	void forget() { m_cache.clear(); m_found.clear(); m_jobs.clear(); m_queued.clear(); }
	int written() const { return m_written; }

private:
	struct Key
	{
		uint32_t base, fmt, width;
		bool operator<(const Key &o) const { return base != o.base ? base < o.base : fmt != o.fmt ? fmt < o.fmt : width < o.width; }
	};
	struct Range { uint32_t y0, y1; uint64_t changed; };
	struct Cached { uint64_t gen; uint64_t hash; };
	struct Pending { std::vector<uint8_t> rgba; int w = 0, h = 0; Key key{}; uint32_t y0 = 0, y1 = 0; };
	// a place of the export in the pack: its rows, its picture's rectangle, where its rows' hashes start in m_row_hash
	struct Orig { uint32_t y0, h, layer; size_t rows_at; };
	using Palette = std::array<uint32_t, 256>;
	struct Repl { uint32_t layer = 0, rows = 0; };                 // (polygon's answer)
	struct Found { uint64_t gen, words; Repl repl; };
	struct Job { Key key; uint32_t trans, y0, y1; uint64_t ck; std::shared_ptr<const Palette> pal; uint64_t words = 0; Repl repl; bool done = false; };
	static constexpr double RECOGNISE_MS = 3.0;
	uint32_t replacement(zeus2_device &z, const Key &k, uint32_t trans, uint32_t y0, uint32_t y1, uint64_t ck, uint64_t gen, uint32_t &rows);
	void look_up(zeus2_device &z, Job &j) const;
	Repl part_of(const Key &k, const std::vector<uint8_t> &px, uint32_t y0, uint32_t y1) const;
	static uint64_t words_of(zeus2_device &z, const Key &k, uint32_t y0, uint32_t y1);

	uint64_t picture(zeus2_device &z, const uint32_t *pal, const Key &k, uint32_t trans, uint32_t y0, uint32_t y1, std::vector<uint8_t> *rgba) const;
	uint64_t range_gen(const Key &k, uint32_t y1) const;

	Config m_cfg;
	std::map<Key, std::vector<Range>> m_ranges;
	std::unordered_map<uint64_t, Cached> m_cache;      // (key, rows, palette) -> the picture's hash, the waveram's age then
	std::unordered_map<uint64_t, uint32_t> m_layer;    // picture hash -> replacement layer + 1
	std::map<Key, std::vector<Orig>> m_origs;          // the pack's places, by where they lie
	std::vector<uint32_t> m_row_hash;                  // their rows' hashes (FNV-1a, see-through texels as 0)
	std::unordered_map<uint64_t, Found> m_found;       // (key, rows, palette) -> its replacement, the waveram's age and words then
	std::unordered_map<uint64_t, Repl> m_known;        // the same with the words: every texture recognised so far
	std::vector<Job> m_jobs;                           // met in this frame, not recognised yet
	std::unordered_set<uint64_t> m_queued;
	std::shared_ptr<const Palette> m_pal;              // the palette now, for the jobs
	std::unordered_set<uint64_t> m_dumped;
	std::unordered_map<uint64_t, Pending> m_pending;
	uint64_t m_gen = 1, m_block_gen[64] = {};
	uint64_t m_frame = 0;
	uint32_t m_pal_version = ~0u;
	uint64_t m_pal_hash = 0;
	int m_written = 0;
};

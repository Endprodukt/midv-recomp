// California Speed: texture export and replacement for the Voodoo 1's GPU renderer (voodoo_gpu.h), as Zeus2TexRepl is
// Cruis'n Exotica's.
//
//  * a texture is what a TMU reads from one place of its memory in one format and size: LOD 0 (the largest picture, its
//    smaller levels are not written) at the address of its texBaseAddr, as the TMU's registers describe it. The Voodoo
//    keeps its textures whole, so there is no row bookkeeping as for the Zeus 2;
//  * export (textures/calspeed/dump): a texture is written as tex_<hash>.png, its own size, coloured through the lookup
//    it was drawn with (RGBA as MAME's rasterizer decodes it), once its memory has not changed for half a second. The
//    hash is that of the texel data, the format and the size, and for the formats that read a palette or an NCC table
//    that table too: the same texels under another palette are another file;
//  * replace (textures/calspeed/replace): tex_<hash>.png of any size (an upscale of the export) is drawn instead of the
//    texture, filtered and with its own smaller levels. The texture's own texels still decide the chroma key.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "video/voodoo/voodoo_sink.h"

class IVideoBackend;

class VoodooTexRepl
{
public:
	struct Config
	{
		bool dump = false, replace = false, mipmaps = true;
		int budget_mb = 1024;              // graphics memory the replacement pictures may take
		std::string dump_dir, repl_dir;
	};
	void configure(const Config &c) { m_cfg = c; }
	bool active() const { return m_cfg.dump || !m_layer.empty(); }
	// the replacement pictures into the backend's layers (its context current); a line for the log
	std::string load(IVideoBackend *be);
	// the age of each 4 KB row of the TMUs' memory (VoodooGpu's, bumped where the memory changed)
	void set_row_gen(int tmu, const std::vector<uint64_t> *gen) { m_row_gen[tmu & 1] = gen; }
	// a texture a triangle reads (TMU `tmu`, its textureMode, the TMU's memory): its replacement's word (0: none):
	// layer + 1 (12 bits), the array (2 bits)
	uint32_t texture(int tmu, const voodoo_triangle_setup::tmu_setup &t, uint32_t texmode, const uint8_t *ram);
	void frame_end(bool all = false);   // the export of what has settled (all: of everything still waiting, at the end)
	void forget() { m_cache.clear(); m_lut_ok[0] = m_lut_ok[1] = false; m_last[0] = m_last[1] = {}; }
	int written() const { return m_written; }

private:
	struct Key
	{
		int tmu;
		uint32_t base, fmt, w, h;
		bool operator==(const Key &) const = default;
	};
	struct Cached { uint64_t gen; uint64_t hash; uint32_t word; };   // (word: the replacement's, 0 none)
	struct Last { Key key{}; uint64_t lut = 0; Cached *found = nullptr; };
	struct Palette { uint32_t values[256]; uint64_t hash; };
	struct Pending { std::vector<uint8_t> rgba; Key key{}; uint32_t mask = 0; uint64_t gen = 0, frame = 0; };
	uint64_t range_gen(const Key &k, uint32_t mask) const;
	uint64_t picture(const Key &k, const voodoo_triangle_setup::tmu_setup &t, const uint8_t *ram, std::vector<uint8_t> *rgba) const;

	Config m_cfg;
	const std::vector<uint64_t> *m_row_gen[2] = {nullptr, nullptr};
	std::unordered_map<uint64_t, Cached> m_cache;      // (place, format, size, lookup) -> the texture's hash, its memory's age then
	std::unordered_map<uint64_t, uint32_t> m_layer;    // texture hash -> the replacement's word (texture)
	std::unordered_set<uint64_t> m_dumped;
	std::unordered_map<uint64_t, Pending> m_pending;
	uint32_t m_lut[2][256] = {};                       // the last palette / NCC lookup seen per TMU, and its hash
	uint64_t m_lut_hash[2] = {};
	std::unordered_map<uint64_t, Palette> m_palettes;  // the lookups seen, by row_key: the games change theirs from object to object
	Last m_last[2];                                    // each TMU's last texture: most triangles read the one before's
	bool m_lut_ok[2] = {false, false};
	uint64_t m_frame = 0;
	int m_written = 0;
};

// California Speed: texture export and replacement for the Voodoo 1 (voodoo_texrepl.h)
#include "voodoo_texrepl.h"

#include "miniz.h"
#include "png_io.h"
#include "row_key.h"
#include "video_backend.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {
constexpr uint64_t kSettle = 30;   // frames a texture's memory stays as it is before it is written

uint64_t fnv(uint64_t h, const void *data, size_t n)
{
	const uint8_t *p = static_cast<const uint8_t *>(data);
	for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ull; }
	return h;
}
uint64_t mix(uint64_t h, uint64_t v) { return fnv(h, &v, sizeof(v)); }

// the formats whose lookup is the TMU's palette or NCC table (MAME's shared_tables: no static lookup)
bool dynamic_lookup(uint32_t fmt) { return fmt == 1 || fmt == 5 || fmt == 6 || fmt == 7 || fmt == 9 || fmt >= 14; }
uint32_t bytes_per_texel(uint32_t fmt) { return fmt < 8 ? 1 : 2; }
}

// the newest change of the TMU memory LOD 0 lies in
uint64_t VoodooTexRepl::range_gen(const Key &k, uint32_t mask) const
{
	const std::vector<uint64_t> *gen = m_row_gen[k.tmu];
	if (!gen || gen->empty()) return 0;
	const uint32_t bytes = k.w * k.h * bytes_per_texel(k.fmt);
	uint64_t g = 0;
	for (uint32_t a = k.base & ~4095u; a < k.base + bytes; a += 4096) g = std::max(g, (*gen)[((a & mask) >> 12) % gen->size()]);
	return g;
}

// LOD 0 as RGBA, as the rasterizer decodes it (lookup_single_texel); the hash of the texels, the format, the size and the
// palette or NCC table where the format reads one
uint64_t VoodooTexRepl::picture(const Key &k, const voodoo_triangle_setup::tmu_setup &t, const uint8_t *ram, std::vector<uint8_t> *rgba) const
{
	const uint32_t bpt = bytes_per_texel(k.fmt), n = k.w * k.h, mask = t.ram_mask;
	uint64_t h = 0xcbf29ce484222325ull;
	h = mix(h, k.fmt); h = mix(h, k.w); h = mix(h, k.h);
	for (uint32_t i = 0; i < n * bpt; i++) { h ^= ram[(k.base + i) & mask]; h *= 0x100000001b3ull; }
	if (dynamic_lookup(k.fmt)) h = fnv(h, t.lookup, 256 * 4);
	if (rgba)
	{
		rgba->resize(size_t(n) * 4);
		for (uint32_t i = 0; i < n; i++)
		{
			uint32_t c;
			if (bpt == 1) c = t.lookup[ram[(k.base + i) & mask]];
			else
			{
				const uint32_t a = (k.base + 2 * i) & mask;
				const uint32_t v = uint32_t(ram[a]) | (uint32_t(ram[(a + 1) & mask]) << 8);
				c = (k.fmt >= 10 && k.fmt <= 12) ? t.lookup[v] : (t.lookup[v & 0xff] & 0xffffff) | ((v & 0xff00) << 16);
			}
			uint8_t *d = &(*rgba)[size_t(i) * 4];
			d[0] = uint8_t(c >> 16); d[1] = uint8_t(c >> 8); d[2] = uint8_t(c); d[3] = uint8_t(c >> 24);
		}
	}
	return h;
}

uint32_t VoodooTexRepl::texture(int tmu, const voodoo_triangle_setup::tmu_setup &t, uint32_t texmode, const uint8_t *ram)
{
	if (!active() || !ram || !t.lookup) return 0;
	tmu &= 1;
	// the largest level the texture has (lodmin, as the rasterizer picks it): a texture of 128 x 128 is level 1 of the
	// TMU's 256 - level 0's address and size name memory that is not its own
	uint32_t top = uint32_t(std::max<int>(t.lodmin, 0)) >> 8;
	top += (~uint32_t(t.lodmask) >> top) & 1;
	top = std::min<uint32_t>(top, (t.lodmask & 0x100) ? 8 : 7);
	const Key k{tmu, t.lodoffset[top], (texmode >> 8) & 15, std::max((uint32_t(t.wmask) + 1) >> top, 1u), std::max((uint32_t(t.hmask) + 1) >> top, 1u)};
	uint64_t lut = 0;
	if (dynamic_lookup(k.fmt))
	{
		// (the palette: hashed only when it is a new one - byte by byte, as the files' names are made)
		if (!m_lut_ok[tmu] || std::memcmp(m_lut[tmu], t.lookup, sizeof(m_lut[tmu])) != 0)
		{
			std::memcpy(m_lut[tmu], t.lookup, sizeof(m_lut[tmu]));
			if (m_palettes.size() > 4096) m_palettes.clear();
			const auto [p, fresh] = m_palettes.try_emplace(row_key(m_lut[tmu]));
			if (fresh || std::memcmp(p->second.values, m_lut[tmu], sizeof(m_lut[tmu])) != 0)
			{
				std::memcpy(p->second.values, m_lut[tmu], sizeof(m_lut[tmu]));
				p->second.hash = fnv(0xcbf29ce484222325ull, m_lut[tmu], sizeof(m_lut[tmu]));
			}
			m_lut_hash[tmu] = p->second.hash;
			m_lut_ok[tmu] = true;
		}
		lut = m_lut_hash[tmu];
	}
	const uint64_t gen = range_gen(k, t.ram_mask);
	Last &last = m_last[tmu];
	Cached *found = last.key == k && last.lut == lut ? last.found : nullptr;
	if (!found)
	{
		uint64_t ck = 0xcbf29ce484222325ull;
		ck = mix(ck, uint64_t(k.tmu)); ck = mix(ck, k.base); ck = mix(ck, k.fmt); ck = mix(ck, k.w); ck = mix(ck, k.h);
		if (dynamic_lookup(k.fmt)) ck = mix(ck, lut);
		if (m_cache.size() > 100000) { m_cache.clear(); m_last[0] = m_last[1] = {}; }
		const auto [it, fresh] = m_cache.try_emplace(ck);
		found = &it->second;
		if (fresh) found->gen = ~0ull;   // (nothing yet: read below)
		last = {k, lut, found};
	}
	if (found->gen == ~0ull || found->gen < gen)
	{
		found->hash = picture(k, t, ram, nullptr);
		found->gen = gen;
		const auto l = m_layer.find(found->hash);
		found->word = l == m_layer.end() ? 0 : l->second;
	}
	const uint64_t hash = found->hash;
	if (m_cfg.dump && !m_dumped.count(hash) && !m_pending.count(hash))
	{
		Pending p;
		picture(k, t, ram, &p.rgba);
		p.key = k; p.mask = t.ram_mask; p.gen = gen; p.frame = m_frame;
		m_pending.emplace(hash, std::move(p));
	}
	return found->word;
}

void VoodooTexRepl::frame_end(bool all)
{
	m_frame++;
	for (auto it = m_pending.begin(); it != m_pending.end();)
	{
		Pending &p = it->second;
		// (its memory changed since: the texture comes again under its new hash)
		if (range_gen(p.key, p.mask) > p.gen) { it = m_pending.erase(it); continue; }
		if (!all && m_frame - p.frame < kSettle) { ++it; continue; }
		char name[40];
		std::snprintf(name, sizeof(name), "tex_%016llx.png", (unsigned long long)it->first);
		std::error_code ec;
		std::filesystem::create_directories(m_cfg.dump_dir, ec);
		if (png_write_rgba(m_cfg.dump_dir + "/" + name, int(p.key.w), int(p.key.h), p.rgba.data()))
		{
			m_written++;
			// (where it lies: TMU, address, format, size - for whoever sorts the dump)
			std::ofstream idx(m_cfg.dump_dir + "/pictures.txt", std::ios::app);
			idx << name << " tmu " << p.key.tmu << " base " << std::hex << p.key.base << std::dec << " fmt " << p.key.fmt << " size " << p.key.w << " "
			    << p.key.h << "\n";
		}
		m_dumped.insert(it->first);
		it = m_pending.erase(it);
	}
}

std::string VoodooTexRepl::load(IVideoBackend *be)
{
	m_layer.clear();
	forget();   // (the answers of the pictures before)
	if (m_cfg.dump)
	{
		// what the dump already holds is not written again
		std::error_code ec;
		for (const auto &f : std::filesystem::directory_iterator(m_cfg.dump_dir, ec))
		{
			const std::string s = f.path().filename().string();
			if (s.size() == 24 && s.rfind("tex_", 0) == 0) m_dumped.insert(std::strtoull(s.substr(4, 16).c_str(), nullptr, 16));
		}
	}
	if (!m_cfg.replace || !be || m_cfg.repl_dir.empty()) return std::string();
	// The pictures lie in up to four arrays (video_backend.h), a layer each: a graphics card takes 2048 layers an array, and
	// San Francisco Rush alone has 2,650 textures. An array a shape, so a wide picture does not fill a square one's memory.
	struct Set { uint32_t w, h, layers, levels; };
	const uint32_t kSets = uint32_t(IVideoBackend::kReplSets), kMaxLayers = 2048;
	const auto set_bytes = [](const Set &t, uint32_t levels, uint32_t pixel) {
		size_t n = 0;
		for (uint32_t l = 0; l < levels; l++) n += size_t(std::max(t.w >> l, 1u)) * std::max(t.h >> l, 1u) * pixel;
		return n;
	};
	const auto word = [](uint32_t set, uint32_t layer) { return (layer + 1) | set << 12; };   // (the shader's: kVoodooFrag, fetch_texel)
	// pack.ctp (tools/texpack/mkpack_cs.py): the pictures BC7-compressed. Version 2: up to four arrays. Version 1 (California
	// Speed's packs of 23 December): one, of square layers - Cruis'n Exotica's file (zeus2_texrepl.cpp) with every picture
	// over its whole layer and no places. Where it lies, the PNGs are not read.
	{
		std::ifstream in(m_cfg.repl_dir + "/pack.ctp", std::ios::binary | std::ios::ate);
		if (in)
		{
			std::vector<uint8_t> file(size_t(in.tellg()));
			in.seekg(0);
			in.read(reinterpret_cast<char *>(file.data()), std::streamsize(file.size()));
			const auto u16 = [&](size_t o) { return uint32_t(file[o]) | (uint32_t(file[o + 1]) << 8); };
			const auto u32 = [&](size_t o) { return u16(o) | (u16(o + 2) << 16); };
			const auto u64 = [&](size_t o) { return uint64_t(u32(o)) | (uint64_t(u32(o + 4)) << 32); };
			if (!in || file.size() < 32 || std::memcmp(file.data(), "CTPZ", 4) != 0 || u32(4) < 1 || u32(4) > 2 || u32(8) != 1)
				return "Textures: pack.ctp is not a pack of this version (build it again with tools/texpack/mkpack_cs.py)";
			std::vector<Set> sets;
			uint32_t npics;
			size_t o;
			if (u32(4) == 1)
			{
				npics = u32(24);
				if (npics != u32(16) || u32(28) != 0) return "Textures: pack.ctp: bad header";
				sets.push_back({u32(12), u32(12), u32(16), u32(20)});
				o = 32;
			}
			else
			{
				const uint32_t nsets = u32(12);
				npics = u32(16);
				if (nsets < 1 || nsets > kSets || file.size() < 32 + size_t(nsets) * 16) return "Textures: pack.ctp: bad header";
				for (uint32_t i = 0; i < nsets; i++) sets.push_back({u32(32 + i * 16), u32(36 + i * 16), u32(40 + i * 16), u32(44 + i * 16)});
				o = 32 + size_t(nsets) * 16;
			}
			size_t layers = 0, use = 0;   // BC7: a byte per pixel
			const auto mips = [&](const Set &t) { return m_cfg.mipmaps ? t.levels : 1u; };
			for (const Set &t : sets)
			{
				const uint32_t m = std::min(t.w, t.h);
				if (m < 32 || std::max(t.w, t.h) > 2048 || (t.w & (t.w - 1)) || (t.h & (t.h - 1)) || t.layers < 1 || t.layers > kMaxLayers || t.levels < 1 || t.levels > 10 ||
				    (m >> (t.levels - 1)) < 4)
					return "Textures: pack.ctp: bad header";
				layers += t.layers;
				use += t.layers * set_bytes(t, mips(t), 1);
			}
			if (layers != npics || file.size() < o + size_t(npics) * 16) return "Textures: pack.ctp: bad header";
			if (use > (size_t(m_cfg.budget_mb) << 20))
				return "Textures: pack.ctp needs " + std::to_string(use >> 20) + " MB of graphics memory; texture_pack_mb is " + std::to_string(m_cfg.budget_mb);
			// the pictures in the order of the arrays and their layers; then their data in the same order
			const size_t pictures = o;
			std::vector<std::pair<size_t, size_t>> parts;
			o += size_t(npics) * 16;
			for (uint32_t i = 0; i < npics; i++)
			{
				if (o + 4 > file.size() || o + 4 + u32(o) > file.size()) return "Textures: pack.ctp: cut short";
				parts.push_back({o + 4, u32(o)});
				o += 4 + u32(o);
			}
			for (size_t i = 0; i < sets.size(); i++)
				if (!be->init_replacements(int(sets[i].w), int(sets[i].h), int(sets[i].layers), true, 1, 1, int(mips(sets[i])), int(i)))
					return "Textures: the texture pack did not fit into the graphics memory";
			// (unpacked by several threads, a batch at a time: two thousand pictures and more are half a gigabyte)
			const size_t threads = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8), batch = threads * 8;
			std::vector<std::vector<uint8_t>> blocks(batch);
			size_t pic = 0;
			for (uint32_t i = 0; i < sets.size(); i++)
			{
				const size_t bytes = set_bytes(sets[i], sets[i].levels, 1);
				for (uint32_t first = 0; first < sets[i].layers; first += uint32_t(batch))
				{
					const size_t n = std::min<size_t>(batch, sets[i].layers - first);
					std::atomic<size_t> next{0};
					std::atomic<bool> good{true};
					const auto work = [&]() {
						for (size_t k; (k = next++) < n;)
						{
							blocks[k].resize(bytes);
							mz_ulong len = mz_ulong(bytes);
							const auto &part = parts[pic + k];
							if (mz_uncompress(blocks[k].data(), &len, file.data() + part.first, mz_ulong(part.second)) != MZ_OK || len != bytes) good = false;
						}
					};
					std::vector<std::thread> pool;
					for (size_t t = 1; t < threads; t++) pool.emplace_back(work);
					work();
					for (std::thread &t : pool) t.join();
					if (!good) { m_layer.clear(); return "Textures: pack.ctp: damaged"; }
					for (size_t k = 0; k < n; k++)
					{
						be->upload_replacement(int(first + k), blocks[k].data(), int(i));
						m_layer[u64(pictures + (pic + k) * 16)] = word(i, uint32_t(first + k));
					}
					pic += n;
				}
			}
			std::string sizes;
			for (const Set &t : sets) sizes += (sizes.empty() ? "" : ", ") + std::to_string(t.layers) + " of " + std::to_string(t.w) + " x " + std::to_string(t.h);
			return "Textures: loaded pack.ctp: " + std::to_string(npics) + " replacement textures, " + sizes + " (" + std::to_string(use >> 20) + " MB)";
		}
	}
	// tex_<hash>.png: each a layer of its own. The arrays: the size of the largest picture (a power of two, 2048 at most;
	// smaller while the budget would be passed), half its height, half its width, half of both
	struct Pic { uint64_t hash; int w, h; std::vector<uint8_t> rgba; };
	std::vector<Pic> pics;
	std::error_code ec;
	for (const auto &f : std::filesystem::directory_iterator(m_cfg.repl_dir, ec))
	{
		const std::string s = f.path().filename().string();
		if (s.size() != 24 || s.rfind("tex_", 0) != 0 || f.path().extension() != ".png") continue;
		Pic p;
		p.hash = std::strtoull(s.substr(4, 16).c_str(), nullptr, 16);
		if (png_read_rgba(f.path().string(), p.w, p.h, p.rgba) && p.w > 0 && p.h > 0) pics.push_back(std::move(p));
	}
	if (pics.empty()) return std::string();
	int full = 8;
	for (const Pic &p : pics) while (full < std::max(p.w, p.h) && full < 2048) full *= 2;
	std::vector<std::vector<size_t>> in_set(kSets);
	for (size_t i = 0; i < pics.size(); i++)
	{
		// (an array that is full gives to a larger shape)
		static const int others[4][4] = {{0, 0, 0, 0}, {1, 0, 0, 0}, {2, 0, 0, 0}, {3, 1, 2, 0}};
		for (int k : others[(pics[i].h > full / 2 ? 0 : 1) + (pics[i].w > full / 2 ? 0 : 2)])
			if (in_set[size_t(k)].size() < kMaxLayers) { in_set[size_t(k)].push_back(i); break; }
	}
	std::vector<Set> sets(kSets);
	size_t use = 0, count = 0;
	for (uint32_t L = uint32_t(full);; L /= 2)
	{
		use = count = 0;
		for (uint32_t i = 0; i < kSets; i++)
		{
			Set &t = sets[i];
			t = {i & 2 ? L / 2 : L, i & 1 ? L / 2 : L, uint32_t(in_set[i].size()), 1};
			if (m_cfg.mipmaps) while ((std::min(t.w, t.h) >> t.levels) > 0) t.levels++;
			use += t.layers * set_bytes(t, t.levels, 4);
			count += t.layers;
		}
		if (L <= 8 || use <= (size_t(m_cfg.budget_mb) << 20)) break;
	}
	for (uint32_t i = 0; i < kSets; i++)
		if (sets[i].layers && !be->init_replacements(int(sets[i].w), int(sets[i].h), int(sets[i].layers), false, 1, 1, int(sets[i].levels), int(i)))
			return "Textures: the replacement textures did not fit into the graphics memory";
	std::vector<uint8_t> data;
	for (uint32_t i = 0; i < kSets; i++)
		for (size_t k = 0; k < in_set[i].size(); k++)
		{
			const Pic &p = pics[in_set[i][k]];
			const int W = int(sets[i].w), H = int(sets[i].h);
			data.resize(set_bytes(sets[i], sets[i].levels, 4));
			// the picture over the whole layer (bilinear), then each smaller level from the one before (2 x 2 average)
			uint8_t *d = data.data();
			for (int y = 0; y < H; y++)
				for (int x = 0; x < W; x++)
				{
					const float fx = std::clamp((float(x) + 0.5f) * float(p.w) / float(W) - 0.5f, 0.0f, float(p.w - 1));
					const float fy = std::clamp((float(y) + 0.5f) * float(p.h) / float(H) - 0.5f, 0.0f, float(p.h - 1));
					const int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, p.w - 1), y1 = std::min(y0 + 1, p.h - 1);
					const float ax = fx - float(x0), ay = fy - float(y0);
					for (int c = 0; c < 4; c++)
					{
						const auto at = [&](int xx, int yy) { return float(p.rgba[(size_t(yy) * p.w + xx) * 4 + c]); };
						const float v = (at(x0, y0) * (1 - ax) + at(x1, y0) * ax) * (1 - ay) + (at(x0, y1) * (1 - ax) + at(x1, y1) * ax) * ay;
						d[(size_t(y) * W + x) * 4 + c] = uint8_t(std::clamp(v + 0.5f, 0.0f, 255.0f));
					}
				}
			for (uint32_t l = 1; l < sets[i].levels; l++)
			{
				const int w = W >> (l - 1), h = H >> (l - 1);
				uint8_t *n = d + size_t(w) * h * 4;
				for (int y = 0; y < h / 2; y++)
					for (int x = 0; x < w / 2; x++)
						for (int c = 0; c < 4; c++)
						{
							const auto at = [&](int xx, int yy) { return int(d[(size_t(yy) * w + xx) * 4 + c]); };
							n[(size_t(y) * (w / 2) + x) * 4 + c] = uint8_t((at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1) + 2) / 4);
						}
				d = n;
			}
			be->upload_replacement(int(k), data.data(), int(i));
			m_layer[p.hash] = word(i, uint32_t(k));
		}
	return "Textures: " + std::to_string(count) + " replacement textures in layers of up to " + std::to_string(sets[0].w) + " x " + std::to_string(sets[0].h) + " (" +
	       std::to_string(use >> 20) + " MB)" + (count < pics.size() ? "; " + std::to_string(pics.size() - count) + " left out: no room (2048 of a shape at most)" : "");
}

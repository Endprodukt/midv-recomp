// California Speed: texture export and replacement for the Voodoo 1 (voodoo_texrepl.h)
#include "voodoo_texrepl.h"

#include "miniz.h"
#include "png_io.h"
#include "video_backend.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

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
	uint64_t ck = 0xcbf29ce484222325ull;
	ck = mix(ck, uint64_t(k.tmu)); ck = mix(ck, k.base); ck = mix(ck, k.fmt); ck = mix(ck, k.w); ck = mix(ck, k.h);
	if (dynamic_lookup(k.fmt))
	{
		// (the palette: hashed again only when it changed)
		if (!m_lut_ok[tmu] || std::memcmp(m_lut[tmu], t.lookup, sizeof(m_lut[tmu])) != 0)
		{
			std::memcpy(m_lut[tmu], t.lookup, sizeof(m_lut[tmu]));
			m_lut_hash[tmu] = fnv(0xcbf29ce484222325ull, m_lut[tmu], sizeof(m_lut[tmu]));
			m_lut_ok[tmu] = true;
		}
		ck = mix(ck, m_lut_hash[tmu]);
	}
	const uint64_t gen = range_gen(k, t.ram_mask);
	const auto it = m_cache.find(ck);
	uint64_t hash;
	if (it != m_cache.end() && it->second.gen >= gen) hash = it->second.hash;
	else
	{
		if (m_cache.size() > 100000) m_cache.clear();
		hash = picture(k, t, ram, nullptr);
		m_cache[ck] = {gen, hash};
	}
	if (m_cfg.dump && !m_dumped.count(hash) && !m_pending.count(hash))
	{
		Pending p;
		picture(k, t, ram, &p.rgba);
		p.key = k; p.mask = t.ram_mask; p.gen = gen; p.frame = m_frame;
		m_pending.emplace(hash, std::move(p));
	}
	const auto l = m_layer.find(hash);
	return l == m_layer.end() ? 0 : l->second;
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
	// pack.ctp (tools/texpack/mkpack_cs.py): the pictures BC7-compressed, a layer each - Cruis'n Exotica's file
	// (zeus2_texrepl.cpp) with every picture over its whole layer and no places. Where it lies, the PNGs are not read.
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
			if (!in || file.size() < 32 || std::memcmp(file.data(), "CTPZ", 4) != 0 || u32(4) != 1 || u32(8) != 1)
				return "California Speed: pack.ctp is not a pack of this version (build it again with tools/texpack/mkpack_cs.py)";
			const uint32_t L = u32(12), layers = u32(16), levels = u32(20), npics = u32(24);
			if (L < 32 || L > 2048 || (L & (L - 1)) || layers < 1 || layers > 2048 || levels < 1 || (L >> (levels - 1)) < 4 || npics != layers || u32(28) != 0 ||
			    file.size() < 32 + size_t(npics) * 16)
				return "California Speed: pack.ctp: bad header";
			const uint32_t mips = m_cfg.mipmaps ? levels : 1;
			size_t lbytes = 0, use_bytes = 0;   // BC7: a byte per pixel
			for (uint32_t l = 0; l < levels; l++) { lbytes += size_t(L >> l) * (L >> l); if (l < mips) use_bytes += size_t(L >> l) * (L >> l); }
			if (size_t(layers) * use_bytes > (size_t(m_cfg.budget_mb) << 20))
				return "California Speed: pack.ctp needs " + std::to_string((size_t(layers) * use_bytes) >> 20) + " MB of graphics memory; texture_pack_mb is " + std::to_string(m_cfg.budget_mb);
			size_t o = 32 + size_t(npics) * 16;
			std::vector<std::pair<size_t, size_t>> parts;
			for (uint32_t i = 0; i < layers; i++)
			{
				if (o + 4 > file.size() || o + 4 + u32(o) > file.size() || u16(32 + size_t(i) * 16 + 8) != i) return "California Speed: pack.ctp: cut short";
				parts.push_back({o + 4, u32(o)});
				o += 4 + u32(o);
			}
			if (!be->init_replacements(int(L), int(L), int(layers), true, 1, 1, int(mips))) return "California Speed: the texture pack did not fit into the graphics memory";
			std::vector<uint8_t> blocks(lbytes);
			for (uint32_t i = 0; i < layers; i++)
			{
				mz_ulong n = mz_ulong(blocks.size());
				if (mz_uncompress(blocks.data(), &n, file.data() + parts[i].first, mz_ulong(parts[i].second)) != MZ_OK || n != blocks.size())
				{
					m_layer.clear();
					return "California Speed: pack.ctp: damaged";
				}
				be->upload_replacement(int(i), blocks.data());
				m_layer[u64(32 + size_t(i) * 16)] = i + 1;
			}
			return "California Speed: loaded pack.ctp: " + std::to_string(layers) + " replacement textures in layers of " + std::to_string(L) + " x " + std::to_string(L) + ", " +
			       std::to_string(mips) + " levels (" + std::to_string((size_t(layers) * use_bytes) >> 20) + " MB)";
		}
	}
	// tex_<hash>.png: each a layer of its own, all layers the size of the largest picture (a power of two, 2048 at most;
	// smaller while the budget would be passed)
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
	if (pics.size() > 2048) pics.resize(2048);
	int L = 8;
	for (const Pic &p : pics) while (L < std::max(p.w, p.h) && L < 2048) L *= 2;
	const auto bytes = [&](int l) {
		size_t b = 0;
		for (int s = l; s >= 1 && (s == l || m_cfg.mipmaps); s /= 2) b += size_t(s) * s * 4;
		return b;
	};
	while (L > 8 && pics.size() * bytes(L) > (size_t(m_cfg.budget_mb) << 20)) L /= 2;
	int mips = 1;
	if (m_cfg.mipmaps) for (int s = L; s > 1; s /= 2) mips++;
	if (!be->init_replacements(L, L, int(pics.size()), false, 1, 1, mips)) return "California Speed: the replacement textures did not fit into the graphics memory";
	std::vector<uint8_t> data(bytes(L));
	for (size_t i = 0; i < pics.size(); i++)
	{
		const Pic &p = pics[i];
		// the picture over the whole layer (bilinear), then each smaller level from the one before (2 x 2 average)
		uint8_t *d = data.data();
		for (int y = 0; y < L; y++)
			for (int x = 0; x < L; x++)
			{
				const float fx = std::clamp((float(x) + 0.5f) * float(p.w) / float(L) - 0.5f, 0.0f, float(p.w - 1));
				const float fy = std::clamp((float(y) + 0.5f) * float(p.h) / float(L) - 0.5f, 0.0f, float(p.h - 1));
				const int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, p.w - 1), y1 = std::min(y0 + 1, p.h - 1);
				const float ax = fx - float(x0), ay = fy - float(y0);
				for (int c = 0; c < 4; c++)
				{
					const auto at = [&](int xx, int yy) { return float(p.rgba[(size_t(yy) * p.w + xx) * 4 + c]); };
					const float v = (at(x0, y0) * (1 - ax) + at(x1, y0) * ax) * (1 - ay) + (at(x0, y1) * (1 - ax) + at(x1, y1) * ax) * ay;
					d[(size_t(y) * L + x) * 4 + c] = uint8_t(std::clamp(v + 0.5f, 0.0f, 255.0f));
				}
			}
		for (int s = L; s > 1 && mips > 1; s /= 2)
		{
			uint8_t *n = d + size_t(s) * s * 4;
			for (int y = 0; y < s / 2; y++)
				for (int x = 0; x < s / 2; x++)
					for (int c = 0; c < 4; c++)
					{
						const auto at = [&](int xx, int yy) { return int(d[(size_t(yy) * s + xx) * 4 + c]); };
						n[(size_t(y) * (s / 2) + x) * 4 + c] = uint8_t((at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1) + 2) / 4);
					}
			d = n;
		}
		be->upload_replacement(int(i), data.data());
		m_layer[p.hash] = uint32_t(i) + 1;
	}
	return "California Speed: " + std::to_string(pics.size()) + " replacement textures in layers of " + std::to_string(L) + " x " + std::to_string(L) + ", " +
	       std::to_string(mips) + " levels (" + std::to_string((pics.size() * bytes(L)) >> 20) + " MB)";
}

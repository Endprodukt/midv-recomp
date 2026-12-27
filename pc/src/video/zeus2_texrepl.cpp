// Cruis'n Exotica: texture export and replacement (zeus2_texrepl.h)
#include "zeus2_texrepl.h"

#include "png_io.h"
#include "video_backend.h"
#include "zeus2.h"

#include "miniz.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {
constexpr uint32_t kWaveWords = 1024 * 2048 * 2;   // waveram 0 (zeus2_gpu.cpp)
constexpr uint64_t kSettle = 60;                   // frames a texture's rows stay as they are before it is written

uint64_t fnv(uint64_t h, const void *data, size_t n)
{
	const uint8_t *p = static_cast<const uint8_t *>(data);
	for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ull; }
	return h;
}
uint64_t mix(uint64_t h, uint64_t v) { return fnv(h, &v, sizeof(v)); }

// bytes of one texel row, texels per row (the layouts of zeus2.h's accessors and of kZeusFrag)
uint32_t row_bytes(uint32_t fmt, uint32_t width) { return fmt == 2 || fmt == 3 ? 2 * width : width; }
uint32_t row_texels(uint32_t fmt, uint32_t width) { return fmt == 0 ? 2 * width : width; }
}

uint64_t Zeus2TexRepl::range_gen(const Key &k, uint32_t y1) const
{
	const uint64_t first = k.base, last = k.base + (uint64_t(y1) * row_bytes(k.fmt, k.width) + 3) / 4;
	uint64_t g = 0;
	for (uint64_t b = first >> 16; b <= last >> 16; b++) g = std::max(g, m_block_gen[b & 63]);
	return g;
}

// The texture's rows [y0, y1) as RGBA, as the shader reads them (kZeusFrag's texel / alpha8); the hash of that picture.
uint64_t Zeus2TexRepl::picture(zeus2_device &z, const uint32_t *pal, const Key &k, uint32_t trans, uint32_t y0, uint32_t y1, std::vector<uint8_t> *rgba) const
{
	const uint32_t *wave = z.waveram0();
	auto wbyte = [&](uint32_t a) { return (wave[(a >> 2) % kWaveWords] >> ((a & 3u) * 8u)) & 0xffu; };
	auto wshort = [&](uint32_t a) { return (wave[(a >> 1) % kWaveWords] >> ((a & 1u) * 16u)) & 0xffffu; };
	const uint32_t fmt = k.fmt, width = k.width, base = k.base * 4u;
	auto texel = [&](uint32_t y, uint32_t x) -> uint32_t {
		if (fmt == 0) return (wbyte(base + (y / 4u) * (width * 4u) + ((x / 4u) << 3) + ((y & 3u) << 1) + ((x / 2u) & 1u)) >> (4u * (x & 1u))) & 15u;
		if (fmt == 1) return wbyte(base + (y / 2u) * (width * 2u) + ((x / 4u) << 3) + ((y & 1u) << 2) + (x & 3u));
		if (fmt == 2) return wbyte(base + (((y / 2u) * (width * 2u) + ((x / 2u) << 2) + ((y & 1u) << 1) + (x & 1u)) << 1));
		return wbyte(base + (y / 4u) * (width * 4u) + ((x / 2u) << 3) + ((y & 3u) << 1) + (x & 1u));
	};
	const uint32_t w = row_texels(fmt, width), h = y1 - y0;
	std::vector<uint8_t> local;
	std::vector<uint8_t> &px = rgba ? *rgba : local;
	px.assign(size_t(w) * h * 4, 0);
	for (uint32_t y = 0; y < h; y++)
		for (uint32_t x = 0; x < w; x++)
		{
			uint8_t *d = &px[(size_t(y) * w + x) * 4];
			const uint32_t ty = y0 + y;
			uint32_t c, a = 255;
			if (fmt == 3)
			{
				const uint32_t s = wshort(k.base * 2u + (ty / 2u) * (width * 2u) + ((x / 2u) << 2) + ((ty & 1u) << 1) + (x & 1u));
				c = (((s >> 10) & 31u) << 19) | (((s >> 5) & 31u) << 11) | ((s & 31u) << 3);
			}
			else
			{
				const uint32_t t = texel(ty, x);
				c = pal[t & 0xff];
				if (fmt == 2) a = wbyte(base + (((ty / 2u) * (width * 2u) + ((x / 2u) << 2) + ((ty & 1u) << 1) + (x & 1u)) << 1) + 1u);
				else if (t == trans) a = 0;
			}
			d[0] = uint8_t(c >> 16); d[1] = uint8_t(c >> 8); d[2] = uint8_t(c); d[3] = uint8_t(a);
		}
	uint64_t hsh = 0xcbf29ce484222325ull;
	hsh = mix(hsh, fmt); hsh = mix(hsh, w); hsh = mix(hsh, h);
	return fnv(hsh, px.data(), px.size());
}

uint32_t Zeus2TexRepl::polygon(zeus2_device &z, const zeus2_poly_extra_data &e, const zeus2_gpu_vertex *v, int n, uint32_t &rows)
{
	rows = 0;
	if (e.solid_enable || n < 3 || (!m_cfg.dump && m_layer.empty())) return 0;
	const Key k{uint32_t(e.texbase - z.waveram0()) % kWaveWords, e.fmt, e.texwidth};
	// the rows this polygon reads
	float vmin = 1e30f, vmax = -1e30f;
	for (int i = 0; i < n; i++)
	{
		if (!(v[i].p[3] > 0.0f)) return 0;
		const float t = v[i].p[2] / v[i].p[3] / 256.0f;
		vmin = std::min(vmin, t); vmax = std::max(vmax, t);
	}
	const uint32_t r0 = uint32_t(std::clamp(std::floor(vmin), 0.0f, 4095.0f)) & ~7u;
	const uint32_t r1 = (uint32_t(std::clamp(std::floor(vmax), 0.0f, 4095.0f)) + 8u) & ~7u;
	// ...into the texture's row ranges: one that holds them, or the union of those they overlap
	std::vector<Range> &rs = m_ranges[k];
	const Range *in = nullptr;
	for (const Range &r : rs) if (r.y0 <= r0 && r1 <= r.y1) { in = &r; break; }
	Range use;
	if (in) use = *in;
	else
	{
		use = {r0, r1, m_frame};
		for (size_t i = 0; i < rs.size();)
			if (rs[i].y0 < use.y1 && use.y0 < rs[i].y1) { use.y0 = std::min(use.y0, rs[i].y0); use.y1 = std::max(use.y1, rs[i].y1); rs.erase(rs.begin() + long(i)); }
			else i++;
		rs.push_back(use);
	}
	// the picture's hash: from the cache while waveram there and the palette are as they were
	if (z.m_pal_version != m_pal_version)
	{
		m_pal_version = z.m_pal_version;
		m_pal_hash = fnv(0xcbf29ce484222325ull, z.m_pal_table, sizeof(z.m_pal_table));
		m_pal.reset();
	}
	const uint32_t trans = e.transcolor;
	uint64_t ck = 0xcbf29ce484222325ull;
	ck = mix(ck, k.base); ck = mix(ck, k.fmt); ck = mix(ck, k.width); ck = mix(ck, use.y0); ck = mix(ck, use.y1); ck = mix(ck, trans);
	if (k.fmt != 3) ck = mix(ck, m_pal_hash);
	const uint64_t gen = range_gen(k, use.y1);
	if (!m_cfg.dump) return replacement(z, k, trans, use.y0, use.y1, ck, gen, rows);
	auto it = m_cache.find(ck);
	uint64_t hash;
	std::vector<uint8_t> rgba;
	bool have_rgba = false;
	if (it != m_cache.end() && it->second.gen >= gen) hash = it->second.hash;
	else
	{
		if (m_cache.size() > 200000) m_cache.clear();
		hash = picture(z, z.m_pal_table, k, trans, use.y0, use.y1, &rgba);
		have_rgba = true;
		m_cache[ck] = {m_gen, hash};
	}
	if (!m_dumped.count(hash) && !m_pending.count(hash))
	{
		Pending p;
		if (!have_rgba) picture(z, z.m_pal_table, k, trans, use.y0, use.y1, &rgba);
		p.rgba = std::move(rgba);
		p.w = int(row_texels(k.fmt, k.width)); p.h = int(use.y1 - use.y0);
		p.key = k; p.y0 = use.y0; p.y1 = use.y1;
		m_pending.emplace(hash, std::move(p));
	}
	return m_layer.empty() ? 0 : replacement(z, k, trans, use.y0, use.y1, ck, gen, rows);
}

// A quick check value of the texture's words in waveram.
uint64_t Zeus2TexRepl::words_of(zeus2_device &z, const Key &k, uint32_t y0, uint32_t y1)
{
	const uint32_t *wave = z.waveram0();
	const uint32_t rb = row_bytes(k.fmt, k.width);
	const uint64_t first = k.base + uint64_t(y0) * rb / 4, last = k.base + (uint64_t(y1) * rb + 3) / 4 + ((k.width & 3u) ? k.width : 0u);
	uint64_t h = 0xcbf29ce484222325ull;
	for (uint64_t a = first; a < last; a++) { h = (h ^ wave[a % kWaveWords]) * 0x9e3779b97f4a7c15ull; h ^= h >> 32; }
	return h;
}

uint32_t Zeus2TexRepl::replacement(zeus2_device &z, const Key &k, uint32_t trans, uint32_t y0, uint32_t y1, uint64_t ck, uint64_t gen, uint32_t &rows)
{
	const auto it = m_found.find(ck);
	if (it != m_found.end() && it->second.gen >= gen) { rows = it->second.repl.rows; return it->second.repl.layer; }
	if (m_queued.count(ck)) return 0;
	const uint64_t words = words_of(z, k, y0, y1);
	if (it != m_found.end() && it->second.words == words)
	{
		it->second.gen = m_gen;
		rows = it->second.repl.rows;
		return it->second.repl.layer;
	}
	if (const auto kn = m_known.find(mix(ck, words)); kn != m_known.end())
	{
		m_found[ck] = {m_gen, words, kn->second};
		rows = kn->second.rows;
		return kn->second.layer;
	}
	if (!m_pal)
	{
		auto p = std::make_shared<Palette>();
		std::copy(std::begin(z.m_pal_table), std::end(z.m_pal_table), p->begin());
		m_pal = p;
	}
	m_queued.insert(ck);
	m_jobs.push_back(Job{k, trans, y0, y1, ck, m_pal});
	return 0;
}

// One texture's replacement, from its picture (on any thread: the waveram and the pack stand still meanwhile)
void Zeus2TexRepl::look_up(zeus2_device &z, Job &j) const
{
	std::vector<uint8_t> px;
	const uint64_t hash = picture(z, j.pal->data(), j.key, j.trans, j.y0, j.y1, &px);
	j.words = words_of(z, j.key, j.y0, j.y1);
	const auto l = m_layer.find(hash);
	j.repl = l != m_layer.end() ? Repl{l->second, j.y0 | ((j.y1 - j.y0) << 16)} : part_of(j.key, px, j.y0, j.y1);
	j.done = true;
}

void Zeus2TexRepl::recognise(zeus2_device &z)
{
	if (m_jobs.empty()) return;
	const auto end = std::chrono::steady_clock::now() + std::chrono::microseconds(int(RECOGNISE_MS * 1000.0));
	std::atomic<size_t> next{0};
	auto work = [&] {
		for (size_t i; (i = next++) < m_jobs.size();)
		{
			look_up(z, m_jobs[i]);
			if (std::chrono::steady_clock::now() >= end) break;
		}
	};
	std::vector<std::thread> more;
	for (size_t i = 1, n = std::min<size_t>(m_jobs.size(), std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u)); i < n; i++) more.emplace_back(work);
	work();
	for (std::thread &t : more) t.join();
	if (m_found.size() > 200000) m_found.clear();
	if (m_known.size() > 200000) m_known.clear();
	for (const Job &j : m_jobs)
		if (j.done) { m_found[j.ck] = {m_gen, j.words, j.repl}; m_known[mix(j.ck, j.words)] = j.repl; }
	// (what is left comes again when it is drawn again)
	m_jobs.clear();
	m_queued.clear();
}

// The rows [y0, y1) as part of an exported picture in the pack at the same place: the one whose rows there have the
// same hashes, up to 5 % of them (rows whose neighbours were still loading).
Zeus2TexRepl::Repl Zeus2TexRepl::part_of(const Key &k, const std::vector<uint8_t> &px, uint32_t y0, uint32_t y1) const
{
	Repl res;
	const auto os = m_origs.find(k);
	if (os == m_origs.end()) return res;
	std::vector<uint32_t> cur;
	const uint32_t n = y1 - y0, limit = n / 20;
	uint32_t best = ~0u;
	for (const Orig &o : os->second)
	{
		if (o.y0 > y0 || y1 > o.y0 + o.h) continue;
		if (cur.empty())
		{
			const size_t row = px.size() / n;
			cur.resize(n);
			for (uint32_t y = 0; y < n; y++)
			{
				uint32_t h = 0x811c9dc5u;
				for (size_t i = 0; i < row; i += 4)
				{
					const uint8_t *q = &px[size_t(y) * row + i];
					for (int c = 0; c < 4; c++) { h ^= q[3] ? q[c] : 0u; h *= 0x01000193u; }
				}
				cur[y] = h;
			}
		}
		uint32_t bad = 0;
		const uint32_t *want = &m_row_hash[o.rows_at + (y0 - o.y0)];
		for (uint32_t y = 0; y < n && bad <= limit; y++) bad += cur[y] != want[y];
		if (bad <= limit && bad < best) { best = bad; res.layer = o.layer; res.rows = o.y0 | (o.h << 16); }
	}
	return res;
}

void Zeus2TexRepl::frame_end(bool all)
{
	m_frame++;
	if (m_pending.empty()) return;
	for (auto it = m_pending.begin(); it != m_pending.end();)
	{
		Pending &p = it->second;
		const auto rs = m_ranges.find(p.key);
		const Range *r = nullptr;
		if (rs != m_ranges.end())
			for (const Range &x : rs->second) if (x.y0 == p.y0 && x.y1 == p.y1) { r = &x; break; }
		if (!r) { it = m_pending.erase(it); continue; }   // (it grew: the larger picture comes again)
		if (!all && m_frame - r->changed < kSettle) { ++it; continue; }
		// see-through texels take the colour of the nearest visible ones (their alpha stays)
		std::vector<uint8_t> known(size_t(p.w) * p.h);
		for (size_t i = 0; i < known.size(); i++) known[i] = p.rgba[i * 4 + 3] != 0;
		for (int pass = 0; pass < 16; pass++)
		{
			bool any = false;
			std::vector<uint8_t> next = known;
			for (int y = 0; y < p.h; y++)
				for (int x = 0; x < p.w; x++)
				{
					const size_t i = size_t(y) * p.w + x;
					if (known[i]) continue;
					int s[3] = {}, c = 0;
					const int nx[4] = {x - 1, x + 1, x, x}, ny[4] = {y, y, y - 1, y + 1};
					for (int q = 0; q < 4; q++)
						if (nx[q] >= 0 && nx[q] < p.w && ny[q] >= 0 && ny[q] < p.h && known[size_t(ny[q]) * p.w + nx[q]])
						{
							const uint8_t *o = &p.rgba[(size_t(ny[q]) * p.w + nx[q]) * 4];
							s[0] += o[0]; s[1] += o[1]; s[2] += o[2]; c++;
						}
					if (!c) continue;
					for (int ch = 0; ch < 3; ch++) p.rgba[i * 4 + ch] = uint8_t(s[ch] / c);
					next[i] = 1; any = true;
				}
			known.swap(next);
			if (!any) break;
		}
		char name[40];
		std::snprintf(name, sizeof(name), "tex_%016llx.png", (unsigned long long)it->first);
		std::error_code ec;
		std::filesystem::create_directories(m_cfg.dump_dir, ec);
		const std::string path = m_cfg.dump_dir + "/" + name;
		if (png_write_rgba(path, p.w, p.h, p.rgba.data()))
		{
			m_written++;
			// (where it lies: start word, format, width, first row, rows - for whoever sorts the dump)
			std::ofstream idx(m_cfg.dump_dir + "/pictures.txt", std::ios::app);
			idx << name << " base " << std::hex << p.key.base << std::dec << " fmt " << p.key.fmt << " width " << p.key.width << " rows " << p.y0 << " " << (p.y1 - p.y0) << "\n";
		}
		m_dumped.insert(it->first);
		it = m_pending.erase(it);
	}
}

std::string Zeus2TexRepl::load(IVideoBackend *be)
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
	m_origs.clear(); m_row_hash.clear(); m_known.clear(); forget();
	if (!m_cfg.replace || !be || m_cfg.repl_dir.empty()) return std::string();
	// textures/exotica/replace/pack.ctp (tools/texpack/mkpack_exo.py, which describes the file)
	const std::string path = m_cfg.repl_dir + "/pack.ctp";
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	if (!in)
	{
		std::error_code ec;
		for (const auto &f : std::filesystem::directory_iterator(m_cfg.repl_dir, ec))
			if (f.path().extension() == ".png") return "Cruis'n Exotica: no pack.ctp in " + m_cfg.repl_dir + ": build it from the PNGs with tools/texpack/mkpack_exo.py";
		return std::string();
	}
	std::vector<uint8_t> file(size_t(in.tellg()));
	in.seekg(0);
	in.read(reinterpret_cast<char *>(file.data()), std::streamsize(file.size()));
	const auto u16 = [&](size_t o) { return uint32_t(file[o]) | (uint32_t(file[o + 1]) << 8); };
	const auto u32 = [&](size_t o) { return u16(o) | (u16(o + 2) << 16); };
	const auto u64 = [&](size_t o) { return uint64_t(u32(o)) | (uint64_t(u32(o + 4)) << 32); };
	if (!in || file.size() < 32 || std::memcmp(file.data(), "CTPZ", 4) != 0 || u32(4) != 1 || u32(8) != 1)
		return "Cruis'n Exotica: pack.ctp is not a pack of this version (build it again with tools/texpack/mkpack_exo.py)";
	const uint32_t L = u32(12), layers = u32(16), levels = u32(20), npics = u32(24), nplaces = u32(28);
	if (L < 32 || L > 2048 || (L & (L - 1)) || layers < 1 || layers > 2048 || levels < 1 || (L >> (levels - 1)) < 4 || file.size() < 32 + size_t(npics) * 16)
		return "Cruis'n Exotica: pack.ctp: bad header";
	const uint32_t mips = m_cfg.mipmaps ? levels : 1;   // (its levels are in the file; without them only the first)
	size_t lbytes = 0, use_bytes = 0;                    // BC7: a byte per pixel
	for (uint32_t l = 0; l < levels; l++) { lbytes += size_t(L >> l) * (L >> l); if (l < mips) use_bytes += size_t(L >> l) * (L >> l); }
	if (size_t(layers) * use_bytes > (size_t(m_cfg.budget_mb) << 20))
		return "Cruis'n Exotica: pack.ctp needs " + std::to_string((size_t(layers) * use_bytes) >> 20) + " MB of graphics memory; texture_pack_mb is " + std::to_string(m_cfg.budget_mb);
	std::vector<uint32_t> word(npics);
	for (uint32_t i = 0; i < npics; i++)
	{
		const size_t o = 32 + size_t(i) * 16;
		const uint32_t layer = u16(o + 8), lw = file[o + 10], lh = file[o + 11], cx = file[o + 12], cy = file[o + 13];
		if (layer >= layers || lw > 11 || lh > 11 || ((cx + 1) << lw) > L || ((cy + 1) << lh) > L) return "Cruis'n Exotica: pack.ctp: bad picture " + std::to_string(i);
		// the polygon's word: layer + 1 (11 bits), log2 of the width and the height (4 bits each), the place in rectangles
		// of that size (6 bits each; the shader, kZeusFrag)
		word[i] = (layer + 1) | lw << 11 | lh << 15 | cx << 19 | cy << 25;
		m_layer[u64(o)] = word[i];
	}
	size_t o = 32 + size_t(npics) * 16;
	for (uint32_t i = 0; i < nplaces; i++)
	{
		if (o + 16 > file.size()) return "Cruis'n Exotica: pack.ctp: cut short";
		const uint32_t base = u32(o), fmt = u16(o + 4), width = u16(o + 6), y0 = u16(o + 8), h = u16(o + 10), pic = u32(o + 12);
		o += 16;
		if (o + size_t(h) * 4 > file.size() || pic >= npics) return "Cruis'n Exotica: pack.ctp: cut short";
		m_origs[Key{base, fmt, width}].push_back(Orig{y0, h, word[pic], m_row_hash.size()});
		for (uint32_t y = 0; y < h; y++) m_row_hash.push_back(u32(o + size_t(y) * 4));
		o += size_t(h) * 4;
	}
	std::vector<std::pair<size_t, size_t>> parts;
	for (uint32_t i = 0; i < layers; i++)
	{
		if (o + 4 > file.size() || o + 4 + u32(o) > file.size()) return "Cruis'n Exotica: pack.ctp: cut short";
		parts.push_back({o + 4, u32(o)});
		o += 4 + u32(o);
	}
	if (!be->init_replacements(int(L), int(L), int(layers), true, 1, 1, int(mips)))
	{
		m_layer.clear(); m_origs.clear(); m_row_hash.clear();
		return "Cruis'n Exotica: the texture pack did not fit into the graphics memory";
	}
	std::vector<uint8_t> blocks(lbytes);
	for (uint32_t i = 0; i < layers; i++)
	{
		mz_ulong n = mz_ulong(blocks.size());
		if (mz_uncompress(blocks.data(), &n, file.data() + parts[i].first, mz_ulong(parts[i].second)) != MZ_OK || n != blocks.size())
		{
			m_layer.clear(); m_origs.clear(); m_row_hash.clear();
			return "Cruis'n Exotica: pack.ctp: damaged";
		}
		be->upload_replacement(int(i), blocks.data());
	}
	return "Cruis'n Exotica: loaded pack.ctp: " + std::to_string(npics) + " pictures (" + std::to_string(nplaces) + " places) in " + std::to_string(layers) + " layers of " +
	       std::to_string(L) + " x " + std::to_string(L) + ", " + std::to_string(mips) + " levels (" + std::to_string((size_t(layers) * use_bytes) >> 20) + " MB)";
}

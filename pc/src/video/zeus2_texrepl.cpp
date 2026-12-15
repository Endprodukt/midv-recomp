// Cruis'n Exotica: texture export and replacement (zeus2_texrepl.h)
#include "zeus2_texrepl.h"

#include "png_io.h"
#include "video_backend.h"
#include "zeus2.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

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
uint64_t Zeus2TexRepl::picture(zeus2_device &z, const Key &k, uint32_t trans, uint32_t y0, uint32_t y1, std::vector<uint8_t> *rgba) const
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
				c = z.m_pal_table[t & 0xff];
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
	}
	const uint32_t trans = e.transcolor;
	uint64_t ck = 0xcbf29ce484222325ull;
	ck = mix(ck, k.base); ck = mix(ck, k.fmt); ck = mix(ck, k.width); ck = mix(ck, use.y0); ck = mix(ck, use.y1); ck = mix(ck, trans);
	if (k.fmt != 3) ck = mix(ck, m_pal_hash);
	const uint64_t gen = range_gen(k, use.y1);
	auto it = m_cache.find(ck);
	uint64_t hash;
	std::vector<uint8_t> rgba;
	bool have_rgba = false;
	if (it != m_cache.end() && it->second.gen >= gen) hash = it->second.hash;
	else
	{
		if (m_cache.size() > 200000) m_cache.clear();
		hash = picture(z, k, trans, use.y0, use.y1, m_cfg.dump ? &rgba : nullptr);
		have_rgba = m_cfg.dump;
		m_cache[ck] = {m_gen, hash};
	}
	if (m_cfg.dump && !m_dumped.count(hash) && !m_pending.count(hash))
	{
		Pending p;
		if (!have_rgba) picture(z, k, trans, use.y0, use.y1, &rgba);
		p.rgba = std::move(rgba);
		p.w = int(row_texels(k.fmt, k.width)); p.h = int(use.y1 - use.y0);
		p.key = k; p.y0 = use.y0; p.y1 = use.y1;
		m_pending.emplace(hash, std::move(p));
	}
	const auto l = m_layer.find(hash);
	if (l == m_layer.end()) return m_origs.empty() ? 0 : part_of(z, k, trans, use.y0, use.y1, ck, gen, rows);
	rows = use.y0 | ((use.y1 - use.y0) << 16);
	return l->second;
}

// The rows [y0, y1) as part of an exported picture with a replacement at the same place: the one whose texels there are
// the same (alpha alike, colour alike where visible), up to 5 % of them (rows whose neighbours were still loading).
uint32_t Zeus2TexRepl::part_of(zeus2_device &z, const Key &k, uint32_t trans, uint32_t y0, uint32_t y1, uint64_t ck, uint64_t gen, uint32_t &rows)
{
	const auto pc = m_parts.find(ck);
	if (pc != m_parts.end() && pc->second.gen >= gen) { rows = pc->second.rows; return pc->second.layer; }
	if (m_parts.size() > 200000) m_parts.clear();
	Part res{m_gen, 0, 0};
	const auto os = m_origs.find(k);
	if (os != m_origs.end())
	{
		std::vector<uint8_t> cur;
		bool have = false;
		size_t best = ~size_t(0);
		const uint32_t w = row_texels(k.fmt, k.width);
		for (Orig &o : os->second)
		{
			if (o.y0 > y0 || y1 > o.y0 + o.h) continue;
			if (!o.tried)
			{
				o.tried = true;
				int ow = 0, oh = 0;
				if (!png_read_rgba(o.path, ow, oh, o.rgba) || ow != int(w) || oh != int(o.h)) o.rgba.clear();
				o.w = ow;
			}
			if (o.rgba.empty()) continue;
			if (!have) { picture(z, k, trans, y0, y1, &cur); have = true; }
			size_t bad = 0;
			const size_t n = size_t(w) * (y1 - y0), limit = n / 20;
			const uint8_t *a = cur.data(), *b = &o.rgba[size_t(y0 - o.y0) * w * 4];
			for (size_t i = 0; i < n && bad <= limit; i++, a += 4, b += 4)
				if ((a[3] != 0) != (b[3] != 0) || (a[3] && (a[0] != b[0] || a[1] != b[1] || a[2] != b[2] || a[3] != b[3]))) bad++;
			if (bad <= limit && bad < best) { best = bad; res.layer = o.layer; res.rows = o.y0 | (o.h << 16); }
		}
	}
	m_parts[ck] = res;
	rows = res.rows;
	return res.layer;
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
	if (!m_cfg.replace || !be || m_cfg.repl_dir.empty()) return std::string();
	struct Pic { uint64_t hash; int w, h; std::vector<uint8_t> rgba; };
	std::vector<Pic> pics;
	std::error_code ec;
	int largest = 16;
	for (const auto &f : std::filesystem::directory_iterator(m_cfg.repl_dir, ec))
	{
		const std::string s = f.path().filename().string();
		if (s.size() != 24 || s.rfind("tex_", 0) != 0 || s.substr(20) != ".png") continue;
		Pic p;
		p.hash = std::strtoull(s.substr(4, 16).c_str(), nullptr, 16);
		if (!png_read_rgba(f.path().string(), p.w, p.h, p.rgba) || p.w <= 0 || p.h <= 0) continue;
		largest = std::max({largest, p.w, p.h});
		pics.push_back(std::move(p));
	}
	if (pics.empty()) return "Cruis'n Exotica: no replacement textures in " + m_cfg.repl_dir;
	// Layers of 2048 x 2048 (smaller if no picture needs that much). Each picture gets a rectangle whose sides are powers of
	// two (at least 32, at most the layer) at a place that is a multiple of its size, so that the smaller levels never mix
	// two pictures until one is a texel. Rectangles go in rows, the tallest first. While they would not fit into the
	// memory set for them, or into the 2048 layers the graphics cards take, every rectangle is halved.
	int L = 32;
	while (L < largest && L < 2048) L *= 2;
	struct Place { int layer, x, y, w, h; };
	std::vector<Place> place(pics.size());
	auto p2 = [](int v, int lo, int hi) { int s = lo; while (s < v && s < hi) s *= 2; return s; };
	std::vector<size_t> order(pics.size());
	for (size_t i = 0; i < order.size(); i++) order[i] = i;
	int nlayers = 0, shift = 0;
	for (;; shift++)
	{
		for (size_t i = 0; i < pics.size(); i++)
			place[i] = {0, 0, 0, p2(std::max(pics[i].w >> shift, 1), 32, L), p2(std::max(pics[i].h >> shift, 1), 32, L)};
		std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) {
			return place[x].h != place[y].h ? place[x].h > place[y].h : place[x].w > place[y].w; });
		int layer = 0, x = 0, y = 0, row = 0;
		for (size_t oi : order)
		{
			Place &q = place[oi];
			x = (x + q.w - 1) / q.w * q.w;
			if (x + q.w > L) { x = 0; y += row; row = 0; }
			if (!row) { y = (y + q.h - 1) / q.h * q.h; row = q.h; }
			if (y + q.h > L) { layer++; x = 0; y = 0; row = q.h; }
			q.layer = layer; q.x = x; q.y = y;
			x += q.w;
		}
		nlayers = layer + 1;
		const double bytes = double(nlayers) * L * L * 4.0 * (m_cfg.mipmaps ? 4.0 / 3.0 : 1.0);
		if ((bytes <= double(m_cfg.budget_mb) * 1048576.0 && nlayers <= 2048) || shift > 6) break;
	}
	if (nlayers > 2048) return "Cruis'n Exotica: too many replacement textures (" + std::to_string(pics.size()) + ")";
	int mips = 1;
	if (m_cfg.mipmaps) for (int s = L; s > 1; s /= 2) mips++;
	if (!be->init_replacements(L, L, nlayers, false, 1, 1, mips)) return "Cruis'n Exotica: the replacement textures did not fit into the graphics memory";
	// a layer at a time: its pictures resampled into their rectangles, its smaller levels, the upload
	std::vector<std::vector<size_t>> by_layer(static_cast<size_t>(nlayers));
	for (size_t i = 0; i < pics.size(); i++) by_layer[size_t(place[i].layer)].push_back(i);
	std::vector<uint8_t> layer(size_t(L) * L * 4), data;
	for (int li = 0; li < nlayers; li++)
	{
		std::fill(layer.begin(), layer.end(), uint8_t(0));
		for (size_t pi : by_layer[size_t(li)])
		{
			const Pic &p = pics[pi];
			const Place &q = place[pi];
			// the picture to its rectangle: an average over the source texels a texel covers (bilinear where it is enlarged)
			for (int y = 0; y < q.h; y++)
				for (int x = 0; x < q.w; x++)
				{
					const double sx0 = double(x) * p.w / q.w, sx1 = double(x + 1) * p.w / q.w, sy0 = double(y) * p.h / q.h, sy1 = double(y + 1) * p.h / q.h;
					double acc[4] = {};
					if (sx1 - sx0 >= 1.0 && sy1 - sy0 >= 1.0)
					{
						int c = 0;
						for (int yy = int(sy0); yy < int(std::ceil(sy1)) && yy < p.h; yy++)
							for (int xx = int(sx0); xx < int(std::ceil(sx1)) && xx < p.w; xx++, c++)
								for (int ch = 0; ch < 4; ch++) acc[ch] += p.rgba[(size_t(yy) * p.w + xx) * 4 + ch];
						for (double &a : acc) a /= std::max(1, c);
					}
					else
					{
						const double fx = std::clamp((x + 0.5) * p.w / q.w - 0.5, 0.0, double(p.w - 1)), fy = std::clamp((y + 0.5) * p.h / q.h - 0.5, 0.0, double(p.h - 1));
						const int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, p.w - 1), y1 = std::min(y0 + 1, p.h - 1);
						const double ax = fx - x0, ay = fy - y0;
						for (int ch = 0; ch < 4; ch++)
						{
							auto at = [&](int xx, int yy) { return double(p.rgba[(size_t(yy) * p.w + xx) * 4 + ch]); };
							acc[ch] = (at(x0, y0) * (1 - ax) + at(x1, y0) * ax) * (1 - ay) + (at(x0, y1) * (1 - ax) + at(x1, y1) * ax) * ay;
						}
					}
					uint8_t *d = &layer[(size_t(q.y + y) * L + q.x + x) * 4];
					for (int ch = 0; ch < 4; ch++) d[ch] = uint8_t(std::lround(std::clamp(acc[ch], 0.0, 255.0)));
				}
			// the polygon's word: layer + 1 (11 bits), log2 of the width and the height (4 bits each), the place in
			// rectangles of that size (6 bits each)
			int lw = 0, lh = 0;
			while ((1 << lw) < q.w) lw++;
			while ((1 << lh) < q.h) lh++;
			m_layer[p.hash] = uint32_t(li + 1) | uint32_t(lw) << 11 | uint32_t(lh) << 15 | uint32_t(q.x / q.w) << 19 | uint32_t(q.y / q.h) << 25;
		}
		data.assign(layer.begin(), layer.end());
		std::vector<uint8_t> lvl = layer;
		for (int s = L; mips > 1 && s > 1; s /= 2)
		{
			const int h = s / 2;
			std::vector<uint8_t> next(size_t(h) * h * 4);
			for (int y = 0; y < h; y++)
				for (int x = 0; x < h; x++)
					for (int ch = 0; ch < 4; ch++)
						next[(size_t(y) * h + x) * 4 + ch] = uint8_t((lvl[(size_t(2 * y) * s + 2 * x) * 4 + ch] + lvl[(size_t(2 * y) * s + 2 * x + 1) * 4 + ch] +
						                                              lvl[(size_t(2 * y + 1) * s + 2 * x) * 4 + ch] + lvl[(size_t(2 * y + 1) * s + 2 * x + 1) * 4 + ch] + 2) / 4);
			data.insert(data.end(), next.begin(), next.end());
			lvl.swap(next);
		}
		be->upload_replacement(li, data.data());
	}
	// where the exported pictures lie, for the textures the game reads only in part (part_of)
	m_origs.clear();
	m_parts.clear();
	int parts = 0;
	if (!m_cfg.dump_dir.empty())
	{
		std::ifstream idx(m_cfg.dump_dir + "/pictures.txt");
		std::string line;
		while (std::getline(idx, line))
		{
			char name[64] = {};
			unsigned base = 0, fmt = 0, width = 0, y0 = 0, h = 0;
			if (std::sscanf(line.c_str(), "%63s base %x fmt %u width %u rows %u %u", name, &base, &fmt, &width, &y0, &h) != 6) continue;
			const std::string s = name;
			if (s.size() != 24 || s.rfind("tex_", 0) != 0) continue;
			const auto l = m_layer.find(std::strtoull(s.substr(4, 16).c_str(), nullptr, 16));
			if (l == m_layer.end() || !h) continue;
			Orig o;
			o.y0 = y0; o.h = h; o.layer = l->second; o.path = m_cfg.dump_dir + "/" + s;
			m_origs[Key{base, fmt, width}].push_back(std::move(o));
			parts++;
		}
	}
	return "Cruis'n Exotica: " + std::to_string(pics.size()) + " replacement textures in " + std::to_string(nlayers) + " layers of " + std::to_string(L) + " x " + std::to_string(L) +
	       (shift ? ", at 1/" + std::to_string(1 << shift) + " of their size" : std::string()) + "; " +
	       std::to_string(parts) + " of them with their place from the export (for parts)";
}

#include "texrepl.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "png_io.h"
#include "../../third_party/miniz/miniz.h"
#include "video_backend.h"

namespace fs = std::filesystem;

namespace {
// resample an RGBA image to dw x dh (bilinear)
std::vector<uint8_t> resample(const std::vector<uint8_t> &src, int sw, int sh, int dw, int dh)
{
	if (sw == dw && sh == dh) return src;
	std::vector<uint8_t> out(size_t(dw) * dh * 4);
	for (int y = 0; y < dh; y++)
	{
		float fy = (float(y) + 0.5f) * float(sh) / float(dh) - 0.5f;
		int y0 = std::clamp(int(std::floor(fy)), 0, sh - 1), y1 = std::min(y0 + 1, sh - 1);
		float ty = std::clamp(fy - float(y0), 0.0f, 1.0f);
		for (int x = 0; x < dw; x++)
		{
			float fx = (float(x) + 0.5f) * float(sw) / float(dw) - 0.5f;
			int x0 = std::clamp(int(std::floor(fx)), 0, sw - 1), x1 = std::min(x0 + 1, sw - 1);
			float tx = std::clamp(fx - float(x0), 0.0f, 1.0f);
			for (int c = 0; c < 4; c++)
			{
				float a = src[(size_t(y0) * sw + x0) * 4 + c] * (1 - tx) + src[(size_t(y0) * sw + x1) * 4 + c] * tx;
				float b = src[(size_t(y1) * sw + x0) * 4 + c] * (1 - tx) + src[(size_t(y1) * sw + x1) * 4 + c] * tx;
				out[(size_t(y) * dw + x) * 4 + c] = uint8_t(a * (1 - ty) + b * ty + 0.5f);
			}
		}
	}
	return out;
}

// A picture of the pack into its cell of a layer (n x n): at (ox, oy), its right and bottom edge pixels repeated over the
// rest of the cell (the filtered read at the picture's edge must not reach the next picture).
void place_in_layer(std::vector<uint8_t> &layer, int n, const std::vector<uint8_t> &pic, int w, int h, int ox, int oy, int cw, int ch)
{
	for (int y = 0; y < ch && oy + y < n; y++)
	{
		const int sy = std::min(y, h - 1);
		for (int x = 0; x < cw && ox + x < n; x++)
			std::memcpy(&layer[(size_t(oy + y) * n + size_t(ox + x)) * 4], &pic[(size_t(sy) * w + std::min(x, w - 1)) * 4], 4);
	}
}

// run fn(i) for i in [0, n) on a few threads (startup work only; the threads end with the call)
template <class F> void parallel_for(size_t n, F fn)
{
	const size_t hw = std::max(1u, std::thread::hardware_concurrency());
	const size_t nt = std::min<size_t>({n, hw, 8});
	if (nt <= 1) { for (size_t i = 0; i < n; i++) fn(i); return; }
	std::atomic<size_t> next{0};
	std::vector<std::thread> ts;
	for (size_t t = 0; t + 1 < nt; t++)
		ts.emplace_back([&] { for (size_t i; (i = next.fetch_add(1)) < n;) fn(i); });
	for (size_t i; (i = next.fetch_add(1)) < n;) fn(i);
	for (auto &t : ts) t.join();
}

const char *kIndexName = "pictures.txt";

// The see-through texels of a cut-out take the colour of the visible texels next to them, a few texels deep (their alpha
// stays 0). In the game they have whatever colour palette entry 0 holds, often a loud one; an upscaler reads them along with
// the edge and leaves a fringe of that colour around the figure.
void bleed(std::vector<uint8_t> &rgba, int w, int h)
{
	std::vector<uint8_t> known(size_t(w) * h), next;
	for (size_t i = 0; i < known.size(); i++) known[i] = rgba[i * 4 + 3] != 0;
	for (int pass = 0; pass < 8; pass++)
	{
		next = known;
		bool any = false;
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
			{
				const size_t i = size_t(y) * w + x;
				if (known[i]) continue;
				int n = 0, sum[3] = {0, 0, 0};
				for (int dy = -1; dy <= 1; dy++)
					for (int dx = -1; dx <= 1; dx++)
					{
						const int xx = x + dx, yy = y + dy;
						if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
						const size_t j = size_t(yy) * w + xx;
						if (!known[j]) continue;
						for (int c = 0; c < 3; c++) sum[c] += rgba[j * 4 + c];
						n++;
					}
				if (!n) continue;
				for (int c = 0; c < 3; c++) rgba[i * 4 + c] = uint8_t(sum[c] / n);
				next[i] = 1; any = true;
			}
		known.swap(next);
		if (!any) break;
	}
}
}

// Export: PNG encoding (zlib) takes a few milliseconds per picture, too long for the emulation thread (a hitch whenever new
// textures appear). The pixels are converted on the emulation thread and handed to one persistent writer thread.
struct TexRepl::DumpWriter
{
	struct Job { std::string path; int w, h; std::vector<uint8_t> rgba; };
	std::mutex mx;
	std::condition_variable cv;
	std::deque<Job> jobs;
	bool quit = false;
	std::thread thread;

	DumpWriter()
	{
		thread = std::thread([this] {
			for (;;)
			{
				Job j;
				{
					std::unique_lock<std::mutex> lk(mx);
					cv.wait(lk, [&] { return quit || !jobs.empty(); });
					if (jobs.empty()) return;   // quit, and everything is written
					j = std::move(jobs.front());
					jobs.pop_front();
				}
				png_write_rgba(j.path, j.w, j.h, j.rgba.data());
			}
		});
	}
	~DumpWriter()
	{
		{ std::lock_guard<std::mutex> lk(mx); quit = true; }
		cv.notify_one();
		thread.join();
	}
	void post(std::string path, int w, int h, std::vector<uint8_t> rgba)
	{
		{ std::lock_guard<std::mutex> lk(mx); jobs.push_back({std::move(path), w, h, std::move(rgba)}); }
		cv.notify_one();
	}
};

TexRepl::TexRepl() = default;
TexRepl::~TexRepl() = default;

TexRepl::Rect TexRepl::joined(const Rect &a, const Rect &b)
{
	return {std::min(a.c0, b.c0), std::max(a.c1, b.c1), std::min(a.r0, b.r0), std::max(a.r1, b.r1)};
}

// identity of a picture: its texels and its size
uint64_t TexRepl::data_hash(const uint8_t *ram, const Rect &r, uint32_t *used)
{
	uint64_t h = 0x9E3779B97F4A7C15ull ^ (uint64_t(r.c1 - r.c0 + 1) << 32) ^ uint64_t(r.r1 - r.r0 + 1);
	if (used) std::memset(used, 0, 32);
	for (int row = r.r0; row <= r.r1; row++)
	{
		const uint8_t *p = ram + size_t(row) * 256;
		for (int c = r.c0; c <= r.c1; c++)
		{
			h = (h ^ p[c]) * 0xff51afd7ed558ccdull;
			h ^= h >> 29;
			if (used) used[p[c] >> 5] |= 1u << (p[c] & 31);
		}
	}
	return h ? h : 1;
}

// (only the entries the picture reads: the game fades and swaps other entries of the same 256 all the time)
uint64_t TexRepl::palette_hash(const uint32_t *pal, uint32_t pix, const uint32_t *used)
{
	uint64_t h = 0x7654321ull;
	for (uint32_t i = 0; i < 256; i++)
	{
		if (!(used[i >> 5] & (1u << (i & 31)))) continue;
		h = (h ^ (pal[(pix + i) & 0x7fff] & 0xffffffu) ^ (uint64_t(i) << 24)) * 0xc4ceb9fe1a85ec53ull;
		h ^= h >> 31;
	}
	return h ? h : 1;
}

std::vector<TexRepl::Entry> TexRepl::read_index(const std::string &dir)
{
	std::vector<Entry> out;
	std::ifstream in(fs::path(dir) / kIndexName);
	std::string line;
	while (std::getline(in, line))
	{
		char name[80];
		Entry e;
		unsigned long long hh = 0, ph = 0;
		if (std::sscanf(line.c_str(), "%79s %d %d %d %d %llx %llx", name, &e.c0, &e.r0, &e.w, &e.h, &hh, &ph) < 6) continue;
		if (e.w < 1 || e.h < 1 || e.c0 < 0 || e.c0 + e.w > 256 || e.r0 < 0 || e.r0 + e.h > 16384) continue;
		e.file = name; e.hash = hh; e.pal = ph;
		out.push_back(std::move(e));
	}
	return out;
}

// ---- replacement ---------------------------------------------------------------------------------------------------------

// A pack file (tools/texpack/mkpack.py): the atlas as the loader below would build it from the loose PNGs, with the places
// and with the layers in BC7 (zlib around each).
bool TexRepl::load_pack(const std::string &path, std::string &log)
{
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	if (!in) return false;
	std::vector<uint8_t> file(size_t(in.tellg()));
	in.seekg(0);
	in.read(reinterpret_cast<char *>(file.data()), std::streamsize(file.size()));
	const auto u16 = [&](size_t o) { return uint32_t(file[o]) | (uint32_t(file[o + 1]) << 8); };
	const auto u32 = [&](size_t o) { return u16(o) | (u16(o + 2) << 16); };
	const auto u64 = [&](size_t o) { return uint64_t(u32(o)) | (uint64_t(u32(o + 4)) << 32); };
	if (!in || file.size() < 32 || std::memcmp(file.data(), "CTP1", 4) != 0 || u32(4) != 1 || u32(8) != 1) { log += "pack.ctp: not a pack file of this version\n"; return false; }
	const uint32_t res = u32(12), layers = u32(16), lk = u32(20), nplaces = u32(24);
	if ((res != 2048 && res != 4096) || layers < 1 || layers > 63 || lk > 3 || file.size() < 32 + size_t(nplaces) * 32) { log += "pack.ctp: bad header\n"; return false; }
	const size_t need = size_t(layers) * res * res;
	if (need > (size_t(m_c.budget_mb) << 20))
	{
		log += "pack.ctp needs " + std::to_string(need >> 20) + " MB of graphics memory; texture_pack_mb is " + std::to_string(m_c.budget_mb) + "\n";
		return false;
	}
	std::vector<Place> places;
	for (uint32_t i = 0; i < nplaces; i++)
	{
		const size_t o = 32 + size_t(i) * 32;
		const int c0 = int(u16(o)), r0 = int(u16(o + 2)), w = int(u16(o + 4)), h = int(u16(o + 6));
		const uint32_t layer = u16(o + 24), ux = file[o + 26], uy = file[o + 27];
		if (w < 1 || h < 1 || c0 + w > 256 || r0 + h > 16384 || layer >= layers) continue;
		places.push_back({{c0, c0 + w - 1, r0, r0 + h - 1}, u64(o + 8), u64(o + 16),
		                  (layer + 1) | (ux << 6) | (uy << 14) | (uint32_t(c0) << 22), uint32_t(r0) | (lk << 14), ~0ull, false, {}});
	}
	std::vector<std::pair<size_t, size_t>> parts;   // (offset, size) of each layer's stream
	size_t o = 32 + size_t(nplaces) * 32;
	for (uint32_t i = 0; i < layers; i++)
	{
		if (o + 4 > file.size() || o + 4 + u32(o) > file.size()) { log += "pack.ctp: cut short\n"; return false; }
		parts.push_back({o + 4, u32(o)});
		o += 4 + u32(o);
	}
	m_pages.assign(layers, {});
	std::atomic<bool> ok{true};
	parallel_for(layers, [&](size_t i) {
		m_pages[i].resize(size_t(res) * res);
		mz_ulong n = mz_ulong(m_pages[i].size());
		if (mz_uncompress(m_pages[i].data(), &n, file.data() + parts[i].first, mz_ulong(parts[i].second)) != MZ_OK || n != m_pages[i].size()) ok = false;
	});
	if (!ok) { m_pages.clear(); log += "pack.ctp: damaged\n"; return false; }
	m_places = std::move(places);
	m_variant_places = false;
	for (const Place &p : m_places) if (p.pal) m_variant_places = true;
	m_res = int(res); m_layers = int(layers); m_bc7 = true;
	log += "loaded pack.ctp: " + std::to_string(m_places.size()) + " places at " + std::to_string(1 << lk) + "x in " + std::to_string(layers) +
	       " BC7 layers of " + std::to_string(res) + " px (" + std::to_string(need >> 20) + " MB)\n";
	return true;
}

int TexRepl::load(std::string &log)
{
	m_places.clear(); m_pages.clear(); m_cache.clear();
	m_res = 0; m_layers = 0; m_bc7 = false;
	if (!m_c.replace || m_c.repl_dir.empty()) return 0;
	std::error_code ec;
	if (!fs::is_directory(m_c.repl_dir, ec)) { log += "replacement folder not found: " + m_c.repl_dir + "\n"; return 0; }
	if (load_pack((fs::path(m_c.repl_dir) / "pack.ctp").string(), log)) return int(m_places.size());

	// where the pictures sit: the replace folder's list first, the dump folder's for what it does not have
	std::vector<Entry> entries = read_index(m_c.repl_dir);
	for (Entry &e : read_index(m_c.dump_dir))
	{
		bool have = false;
		for (const Entry &k : entries) if (k.file == e.file && k.c0 == e.c0 && k.r0 == e.r0) { have = true; break; }
		if (!have) entries.push_back(std::move(e));
	}
	struct Item
	{
		std::string path, name, err;
		int w = 0, h = 0; bool ok = false; std::vector<uint8_t> rgba;
		int tw = 0, th = 0;                  // the picture's size in texels (pictures.txt)
		int layer = -1, ux = 0, uy = 0;      // its cell in the atlas: layer and origin in units of kUnit pixels
	};
	std::vector<Item> items;
	int unlisted = 0;
	for (auto &de : fs::directory_iterator(m_c.repl_dir, ec))
	{
		if (!de.is_regular_file()) continue;
		const std::string name = de.path().filename().string();
		unsigned long long hh;
		if (std::sscanf(name.c_str(), "tex_%llx.png", &hh) != 1) continue;
		Item it;
		for (const Entry &e : entries) if (e.file == name) { it.tw = e.w; it.th = e.h; break; }
		if (!it.tw) { unlisted++; continue; }
		it.path = de.path().string(); it.name = name;
		items.push_back(std::move(it));
	}
	if (unlisted) log += std::to_string(unlisted) + " replacement pictures are not listed in " + kIndexName + " (export them again)\n";
	// decoding is independent per file: spread it over the cores (an upscaled pack can be hundreds of large PNGs)
	parallel_for(items.size(), [&](size_t i) {
		Item &it = items[i];
		it.ok = png_read_rgba(it.path, it.w, it.h, it.rgba, &it.err) && it.w >= 1 && it.h >= 1;
	});
	std::vector<Item> good;
	double ratio = 1;
	for (Item &it : items)
	{
		if (!it.ok) { if (!it.err.empty()) log += it.name + ": " + it.err + "\n"; continue; }
		ratio = std::max({ratio, double(it.w) / it.tw, double(it.h) / it.th});
		good.push_back(std::move(it));
	}
	if (good.empty()) return 0;

	// The atlas: every picture is brought to the pack's scale (k pixels per texel: the finest picture's, as a power of two)
	// and the pictures are packed into shared layers, in rows, the tallest first. A cell starts on a multiple of kUnit pixels
	// (the polygon carries the origin in 8 bits per axis) and is at least 8 pixels larger than its picture.
	// When the layers would not fit the memory budget, the whole pack is loaded at half the scale instead of in part.
	constexpr int kUnit = 16;
	int k = 1;
	while (k < 8 && double(k) < ratio - 0.01) k *= 2;
	std::vector<size_t> order(good.size());
	for (size_t i = 0; i < order.size(); i++) order[i] = i;
	std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return good[a].th != good[b].th ? good[a].th > good[b].th : good[a].tw > good[b].tw; });
	const int want = k;
	int res = 0, layers = 0;
	size_t placed = 0;
	for (;; k /= 2)
	{
		res = k >= 4 ? 4096 : 2048;
		const int units = res / kUnit;
		const int max_layers = int(std::min<size_t>(63, std::max<size_t>(1, (size_t(m_c.budget_mb) << 20) / (size_t(res) * res * 4))));
		int layer = 0, x = 0, y = 0, rowh = 0;
		placed = 0;
		for (size_t i : order)
		{
			Item &it = good[i];
			const int cw = std::min(units, (it.tw * k + 8 + kUnit - 1) / kUnit), ch = std::min(units, (it.th * k + 8 + kUnit - 1) / kUnit);
			if (x + cw > units) { x = 0; y += rowh; rowh = 0; }
			if (y + ch > units) { layer++; x = 0; y = 0; rowh = 0; }
			if (layer >= max_layers) { it.layer = -1; continue; }
			it.layer = layer; it.ux = x; it.uy = y;
			x += cw; rowh = std::max(rowh, ch);
			placed++;
		}
		layers = std::min(layer + 1, max_layers);
		if (placed == good.size() || k == 1) break;
	}
	if (k != want) log += "replacement pack is " + std::to_string(want) + "x; loaded at " + std::to_string(k) + "x to fit " + std::to_string(m_c.budget_mb) + " MB\n";
	if (placed != good.size()) log += "replacement pack has " + std::to_string(good.size()) + " pictures; only " + std::to_string(placed) + " fit\n";
	m_pages.assign(size_t(layers), {});
	for (auto &pg : m_pages) pg.assign(size_t(res) * res * 4, 0);
	// (every picture has its own cell: the layers can be filled from several threads)
	parallel_for(good.size(), [&](size_t i) {
		Item &it = good[i];
		if (it.layer < 0) return;
		const int w = it.tw * k, h = it.th * k;
		const std::vector<uint8_t> pic = resample(it.rgba, it.w, it.h, w, h);
		const int cw = (w + 8 + kUnit - 1) / kUnit * kUnit, ch = (h + 8 + kUnit - 1) / kUnit * kUnit;
		place_in_layer(m_pages[size_t(it.layer)], res, pic, w, h, it.ux * kUnit, it.uy * kUnit, cw, ch);
		it.rgba.clear(); it.rgba.shrink_to_fit();
	});
	int lk = 0;
	while ((1 << lk) < k) lk++;
	for (const Item &it : good)
	{
		if (it.layer < 0) continue;
		for (const Entry &e : entries)
			if (e.file == it.name)
				m_places.push_back({{e.c0, e.c0 + e.w - 1, e.r0, e.r0 + e.h - 1}, e.hash, e.pal,
				                    uint32_t(it.layer + 1) | (uint32_t(it.ux) << 6) | (uint32_t(it.uy) << 14) | (uint32_t(e.c0) << 22),
				                    uint32_t(e.r0) | (uint32_t(lk) << 14), ~0ull, false, {}});
	}
	m_variant_places = false;
	for (const Place &p : m_places) if (p.pal) m_variant_places = true;
	m_res = res;
	m_layers = layers;
	log += "loaded " + std::to_string(placed) + " replacement pictures (" + std::to_string(m_places.size()) + " places) at " + std::to_string(k) + "x in " +
	       std::to_string(layers) + " layers of " + std::to_string(res) + " px\n";
	return int(placed);
}

// ---- export --------------------------------------------------------------------------------------------------------------

// a polygon's rectangle joins the picture it touches; pictures it connects become one. The palette does not separate
// pictures: the game draws one font in several colours, and the texels are the picture (the first palette colours the
// export; a replacement stands for every palette). In variants mode a picture is also one palette, and the replacement is
// looked up by the palette in use, so that every colour of a car can have its own file.
// A picture is at most 512 rows (a car's set of pictures is taller than the 256 rows of one polygon window): a rectangle
// that would make it taller starts a picture of its own.
void TexRepl::record(const Rect &r, uint32_t pix, int solid, bool keyed, uint64_t tex_gen, const uint8_t *ram)
{
	const uint64_t key = uint64_t(r.c0) | (uint64_t(r.c1) << 8) | (uint64_t(r.r0) << 16) | (uint64_t(r.r1) << 32);
	// A picture that was written and whose texels are gone from the strip is another track's (the game has loaded the next
	// track over it): it is forgotten here - its file stays - and what is drawn at its place now starts a picture of its own.
	bool gone = false;
	for (Picture &p : m_pics)
	{
		if (p.file.empty() || p.checked == m_frame || p.gen == tex_gen || !touches(p.r, r)) continue;
		p.checked = m_frame;
		if (data_hash(ram, p.wr) != p.whash) { p.rects.clear(); p.r = {0, -1, 0, -1}; gone = true; }
	}
	if (gone) m_pics.erase(std::remove_if(m_pics.begin(), m_pics.end(), [](const Picture &k) { return k.rects.empty() && k.r.c1 < k.r.c0; }), m_pics.end());
	std::vector<size_t> around;   // (`near` is a macro of windows.h)
	for (size_t i = 0; i < m_pics.size(); i++)
		if ((!m_c.variants || (m_pics[i].pix == pix && m_pics[i].solid == solid)) && touches(m_pics[i].r, r)) around.push_back(i);
	size_t into = m_pics.size();
	Rect u = r;
	bool merged = false;
	for (size_t i : around)
	{
		const Rect j = joined(u, m_pics[i].r);
		if (j.r1 - j.r0 >= 512) continue;
		u = j;
		if (into == m_pics.size()) into = i;
		else
		{
			// the second and further pictures go into the first
			Picture &p = m_pics[i], &q = m_pics[into];
			q.rects.insert(p.rects.begin(), p.rects.end());
			q.keyed = q.keyed || p.keyed;
			if (!p.file.empty()) forget_file(p.file);
			p.rects.clear(); p.r = {0, -1, 0, -1};   // emptied; removed below
			merged = true;
		}
	}
	if (into == m_pics.size()) { m_pics.push_back(Picture{}); m_pics.back().pix = pix; m_pics.back().solid = solid; }
	else if (m_pics[into].solid >= 0 && solid < 0) { m_pics[into].solid = -1; m_pics[into].pix = pix; }   // drawn as a picture, not only as a mask
	Picture &p = m_pics[into];
	const bool grown = p.r.c0 != u.c0 || p.r.c1 != u.c1 || p.r.r0 != u.r0 || p.r.r1 != u.r1;
	p.r = u;
	p.keyed = p.keyed || keyed;
	const bool fresh = p.rects.insert(key).second;
	if (fresh || grown || merged)
	{
		p.gen = tex_gen; p.age = 0; p.dirty = true; p.hash = 0;
		m_dirty = true;
	}
	if (merged)
		m_pics.erase(std::remove_if(m_pics.begin(), m_pics.end(), [](const Picture &k) { return k.rects.empty() && k.r.c1 < k.r.c0; }), m_pics.end());
}

void TexRepl::forget_file(const std::string &file)
{
	std::error_code ec;
	fs::remove(fs::path(m_c.dump_dir) / file, ec);
	m_index.erase(std::remove_if(m_index.begin(), m_index.end(), [&](const Entry &e) { return e.file == file; }), m_index.end());
}

void TexRepl::write_index()
{
	std::ofstream out(fs::path(m_c.dump_dir) / kIndexName, std::ios::trunc);
	out << "# exported pictures: file, first column and row in the texture strip, width, height, hash of the texels, hash of the palette (0: any)\n";
	for (const Entry &e : m_index)
	{
		char line[160];
		std::snprintf(line, sizeof line, "%s %d %d %d %d %016llx %016llx\n", e.file.c_str(), e.c0, e.r0, e.w, e.h, (unsigned long long)e.hash, (unsigned long long)e.pal);
		out << line;
	}
}

void TexRepl::flush_pending(const uint8_t *ram, const uint32_t *pal, bool all)
{
	constexpr int kStableFrames = 45;
	if (!m_index_loaded) { m_index = read_index(m_c.dump_dir); m_index_loaded = true; }
	bool open = false, index_changed = false;
	for (Picture &p : m_pics)
	{
		if (!p.dirty) continue;
		if (!all && ++p.age < kStableFrames) { open = true; continue; }
		// its texels must have stood still for a whole period: the game streams a track's textures in over many frames, and
		// a picture seen while its rows were still being written would be a mixture
		uint32_t used[8];
		const uint64_t h = data_hash(ram, p.r, used);
		if (h != p.hash && !all) { p.hash = h; p.age = 0; open = true; continue; }
		p.hash = h;
		const int w = p.r.c1 - p.r.c0 + 1, hgt = p.r.r1 - p.r.r0 + 1;
		std::vector<uint8_t> rgba(size_t(w) * hgt * 4);
		uint64_t name_hash = h;
		// (a mask is one colour whatever the palette: its file stands for every palette)
		const uint64_t ph = m_c.variants && p.solid < 0 ? palette_hash(pal, p.pix, used) : 0;
		if (m_c.variants) name_hash ^= ph;
		uint32_t first = 0xffffffffu;
		bool varied = false;
		for (int row = p.r.r0; row <= p.r.r1; row++)
			for (int c = p.r.c0; c <= p.r.c1; c++)
			{
				const uint8_t t = ram[size_t(row) * 256 + c];
				const uint32_t col = pal[(p.pix + uint32_t(p.solid >= 0 && t ? p.solid : t)) & 0x7fff] & 0xffffffu;
				uint8_t *d = &rgba[(size_t(row - p.r.r0) * w + size_t(c - p.r.c0)) * 4];
				d[0] = uint8_t(col >> 16); d[1] = uint8_t(col >> 8); d[2] = uint8_t(col);
				d[3] = (p.keyed && t == 0) ? 0 : 255;
				if (first == 0xffffffffu) first = col; else if (col != first) varied = true;
			}
		p.dirty = false;
		if (!varied) continue;   // one colour: nothing to upscale
		if (p.keyed) bleed(rgba, w, hgt);
		char name[64];
		std::snprintf(name, sizeof name, "tex_%016llX.png", (unsigned long long)(name_hash ? name_hash : 1));
		std::error_code ec;
		fs::create_directories(m_c.dump_dir, ec);
		if (!m_writer) m_writer = std::make_unique<DumpWriter>();
		if (p.file != name)
		{
			// grown since: the earlier, smaller file goes - when its texels are still there (otherwise it is another track's)
			if (!p.file.empty() && data_hash(ram, p.wr) == p.whash) forget_file(p.file);
			m_written++;
			p.file = name;
		}
		p.wr = p.r; p.whash = h;
		m_writer->post((fs::path(m_c.dump_dir) / name).string(), w, hgt, std::move(rgba));
		bool listed = false;
		for (const Entry &e : m_index) if (e.file == p.file && e.c0 == p.r.c0 && e.r0 == p.r.r0) { listed = true; break; }
		if (!listed) m_index.push_back({p.file, p.r.c0, p.r.r0, w, hgt, h, ph});
		index_changed = true;
	}
	if (index_changed) write_index();
	m_dirty = open;
}

// ---- per polygon ---------------------------------------------------------------------------------------------------------

void TexRepl::lookup(const uint16_t *dma, const uint8_t *ram, const uint32_t *pal, uint64_t tex_gen, GpuQuad *g)
{
	if (!m_c.dump && m_layers == 0) return;
	const uint32_t base = dma[14], pix = dma[1] & 0x7fff, mode = dma[0] & 0xc00;
	if (base >= 0x4000) return;   // outside texture RAM (the hardware reads zeros)
	// the polygon's texture rectangle, in strip coordinates
	int u0 = 255, u1 = 0, v0 = 255, v1 = 0;
	for (int i = 0; i < 4; i++)
	{
		const int u = dma[10 + i] & 0xff, v = dma[10 + i] >> 8;
		u0 = std::min(u0, u); u1 = std::max(u1, u); v0 = std::min(v0, v); v1 = std::max(v1, v);
	}
	const Rect r{u0, u1, int(base) + v0, std::min(int(base) + v1, 16383)};
	if (r.r0 > r.r1) return;
	if (m_c.dump) record(r, pix, mode == 0xc00 ? int(dma[0] & 0xff) : -1, mode != 0, tex_gen, ram);
	if (!g || m_layers == 0) return;

	// (a palette variant is looked up by the palette in use as well: the key then holds the palette base, and the answer
	// holds as long as the palette still gives the picture's texels the colours it was found with)
	const uint64_t key = (uint64_t(base) << 32) | uint64_t(u0) | (uint64_t(u1) << 8) | (uint64_t(v0) << 16) | (uint64_t(v1) << 24) | (m_variant_places ? uint64_t(pix) << 46 : 0);
	Found &f = m_cache[key];
	if (f.gen == tex_gen && f.place >= 0 && m_places[size_t(f.place)].pal && m_places[size_t(f.place)].pal != palette_hash(pal, pix, m_places[size_t(f.place)].used)) f.gen = 0;
	if (f.gen != tex_gen || f.gen == 0)
	{
		f = Found{tex_gen, 0, 0, -1, 0};
		for (size_t i = 0; i < m_places.size(); i++)
		{
			Place &p = m_places[i];
			if (!contains(p.r, r)) continue;
			if (p.checked != tex_gen) { p.ok = data_hash(ram, p.r, p.used) == p.hash; p.checked = tex_gen; }
			if (!p.ok || (p.pal && p.pal != palette_hash(pal, pix, p.used))) continue;
			f.edge = p.edge;
			f.row0 = p.row0;
			f.place = int(i);
			break;
		}
	}
	if (f.edge)
	{
		g->edge = f.edge;
		g->texbase = (g->texbase & 0xffffu) | (f.row0 << 16);
	}
}

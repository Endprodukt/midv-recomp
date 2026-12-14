#include "texrepl.h"

#include <algorithm>
#include <atomic>
#include <chrono>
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

// lookup's big checks (see there): threads that stay, waiting for the next list of rectangles to hash. The calling thread
// hashes with them and returns when the list is done.
struct TexRepl::HashPool
{
	using Jobs = std::vector<std::pair<RectHash *, Rect>>;
	std::mutex mx;
	std::condition_variable cv, done_cv;
	std::vector<std::thread> threads;
	const Jobs *jobs = nullptr;
	const uint8_t *ram = nullptr;
	std::atomic<size_t> next{0};
	size_t n = 0;
	int busy = 0;
	uint64_t round = 0;
	bool quit = false;

	HashPool()
	{
		const size_t hw = std::max(2u, std::thread::hardware_concurrency());
		for (size_t t = 0; t + 1 < std::min<size_t>(hw, 16); t++)
			threads.emplace_back([this] {
				uint64_t seen = 0;
				for (;;)
				{
					{
						std::unique_lock<std::mutex> lk(mx);
						cv.wait(lk, [&] { return quit || round != seen; });
						if (quit) return;
						seen = round;
						busy++;
					}
					work();
					{ std::lock_guard<std::mutex> lk(mx); busy--; }
					done_cv.notify_one();
				}
			});
	}
	~HashPool()
	{
		{ std::lock_guard<std::mutex> lk(mx); quit = true; }
		cv.notify_all();
		for (auto &t : threads) t.join();
	}
	void work()
	{
		for (size_t i; (i = next.fetch_add(1)) < n;) (*jobs)[i].first->hash = data_hash(ram, (*jobs)[i].second);
	}
	void run(const Jobs &j, const uint8_t *r)
	{
		{
			std::lock_guard<std::mutex> lk(mx);
			jobs = &j; ram = r; n = j.size(); next = 0; round++;
		}
		cv.notify_all();
		work();
		std::unique_lock<std::mutex> lk(mx);
		done_cv.wait(lk, [&] { return busy == 0 && next >= n; });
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

// The pack file (tools/texpack/mkpack.py), little endian:
//   "CTP2", version 2, format 1 (BC7), k (pixels per texel), layers, places, hd_w, hd_h, ref_w, ref_h, 2 reserved  (12 x u32)
//   per place: c0, r0, w, h (u16), hash of the texels (u64), layer (u16), dy (i16: atlas row = strip row + dy), flags (u8, bit 0:
//   the export had no see-through texel - a picture the export only ever saw drawn without the key, World's trophy girl when
//   no export run came first; drawn with the key, texel 0 of the original decides instead of the alpha), 3 bytes pad
//   per layer: zlib stream of the BC7 blocks (hd_w * hd_h bytes) and zlib stream of the reference colours (ref_w * ref_h * 4)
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
	if (!in || file.size() < 48 || std::memcmp(file.data(), "CTP2", 4) != 0 || u32(4) != 2 || u32(8) != 1)
	{
		log += "pack.ctp: not a pack file of this version (build it again with tools/texpack/mkpack.py)\n";
		return false;
	}
	const uint32_t k = u32(12), layers = u32(16), nplaces = u32(20), hd_w = u32(24), hd_h = u32(28);
	if ((k != 1 && k != 2 && k != 4) || layers < 1 || layers > 255 || hd_w != 256 * k || hd_h != 1024 * k || u32(32) != uint32_t(ref_w()) || u32(36) != uint32_t(ref_h()) ||
	    file.size() < 48 + size_t(nplaces) * 24)
	{
		log += "pack.ctp: bad header\n";
		return false;
	}
	const uint32_t mips = std::max(1u, u32(40));
	if (mips > 8 || ((hd_w >> (mips - 1)) & 3) || ((hd_h >> (mips - 1)) & 3)) { log += "pack.ctp: bad header\n"; return false; }
	size_t hd_bytes = 0;   // BC7: a byte per pixel, every level
	for (uint32_t l = 0; l < mips; l++) hd_bytes += size_t(hd_w >> l) * (hd_h >> l);
	const size_t need = size_t(layers) * (hd_bytes + size_t(ref_w()) * ref_h() * 4);
	if (need > (size_t(m_c.budget_mb) << 20))
	{
		log += "pack.ctp needs " + std::to_string(need >> 20) + " MB of graphics memory; texture_pack_mb is " + std::to_string(m_c.budget_mb) + "\n";
		return false;
	}
	std::vector<Place> places;
	std::vector<uint32_t> source;   // each place's number in the file (for the fingerprints)
	for (uint32_t i = 0; i < nplaces; i++)
	{
		const size_t o = 48 + size_t(i) * 24;
		const int c0 = int(u16(o)), r0 = int(u16(o + 2)), w = int(u16(o + 4)), h = int(u16(o + 6));
		const uint32_t layer = u16(o + 16);
		const int dy = int(int16_t(u16(o + 18)));
		if (w < 1 || h < 1 || c0 + w > 256 || r0 + h > 16384 || layer >= layers || r0 + dy < 0 || r0 + h + dy > ref_h()) continue;
		places.push_back({{c0, c0 + w - 1, r0, r0 + h - 1}, u64(o + 8), (layer + 1) | (uint32_t(dy + 16384) << 8), 0, false, (u16(o + 20) & 1) != 0});
		source.push_back(i);
	}
	std::vector<std::pair<size_t, size_t>> parts;   // (offset, size) of each stream: HD and reference of every layer
	size_t o = 48 + size_t(nplaces) * 24;
	for (uint32_t i = 0; i < layers * 2; i++)
	{
		if (o + 4 > file.size() || o + 4 + u32(o) > file.size()) { log += "pack.ctp: cut short\n"; return false; }
		parts.push_back({o + 4, u32(o)});
		o += 4 + u32(o);
	}
	m_hd.assign(layers, {}); m_ref.assign(layers, {});
	std::atomic<bool> ok{true};
	parallel_for(size_t(layers) * 2, [&](size_t i) {
		std::vector<uint8_t> &dst = (i & 1) ? m_ref[i >> 1] : m_hd[i >> 1];
		dst.resize((i & 1) ? size_t(ref_w()) * ref_h() * 4 : hd_bytes);
		mz_ulong n = mz_ulong(dst.size());
		if (mz_uncompress(dst.data(), &n, file.data() + parts[i].first, mz_ulong(parts[i].second)) != MZ_OK || n != dst.size()) ok = false;
	});
	if (!ok) { m_hd.clear(); m_ref.clear(); log += "pack.ctp: damaged\n"; return false; }
	m_places = std::move(places);
	m_bands.assign(32, {});
	for (size_t i = 0; i < m_places.size(); i++)
		for (int b = m_places[i].r.r0 >> 9; b <= m_places[i].r.r1 >> 9; b++) m_bands[size_t(b)].push_back(int(i));
	// the fingerprints (mkpack.py --each): every picture of the atlas once, by the columns it sits at and its fingerprint row
	m_shapes.clear(); m_by_fp.clear(); m_spans.clear(); m_place_keys.clear(); m_searched.clear();
	for (const Place &p : m_places) m_place_keys.insert(place_key(p.r, p.hash, p.edge));
	if (o + 8 <= file.size() && std::memcmp(file.data() + o, "FPR2", 4) == 0 && u32(o + 4) == nplaces && o + 8 + size_t(nplaces) * 16 <= file.size())
	{
		std::unordered_set<uint64_t> seen;
		std::unordered_map<uint32_t, int> tallest;   // (column, width) -> the most rows
		for (size_t i = 0; i < m_places.size(); i++)
		{
			const size_t f = o + 8 + size_t(source[i]) * 16;
			const int row = int(int16_t(u16(f)));
			const Place &p = m_places[i];
			const int w = p.r.c1 - p.r.c0 + 1, h = p.r.r1 - p.r.r0 + 1;
			if (row < 0 || row >= h) continue;
			const uint64_t sig = u64(f + 8);
			const int atlas_row = p.r.r0 + int(p.edge >> 8) - 16384;
			const uint64_t key = fp_key(p.r.c0, w, p.opaque, sig);
			if (!seen.insert(key ^ (uint64_t(p.edge & 0xff) << 40) ^ (uint64_t(atlas_row) << 48) ^ (uint64_t(h) * 0x9E3779B97F4A7C15ull) ^ p.hash).second) continue;
			m_by_fp[key].push_back(int(m_shapes.size()));
			m_shapes.push_back({p.r.c0, w, h, row, p.hash, (p.edge & 0xff) - 1, atlas_row, p.opaque});
			int &t = tallest[uint32_t(p.r.c0) | (uint32_t(w) << 8)];
			t = std::max(t, h);
		}
		for (const auto &[cw, h] : tallest) m_spans.push_back({int(cw & 0xff), int(cw >> 8), h});
		log += "pack.ctp: " + std::to_string(m_shapes.size()) + " pictures can be found by their texels wherever the game loads them\n";
	}
	m_hd_w = int(hd_w); m_hd_h = int(hd_h); m_layers = int(layers); m_mips = int(mips);
	m_lk = k == 4 ? 2 : k == 2 ? 1 : 0;
	log += "loaded pack.ctp: " + std::to_string(m_places.size()) + " pictures at " + std::to_string(k) + "x in " + std::to_string(layers) +
	       " layers of " + std::to_string(hd_w) + " x " + std::to_string(hd_h) + ", " + std::to_string(mips) + " levels (" + std::to_string(need >> 20) + " MB)\n";
	return true;
}

int TexRepl::load(std::string &log)
{
	m_places.clear(); m_bands.clear(); m_hd.clear(); m_ref.clear(); m_cache.clear();
	m_shapes.clear(); m_by_fp.clear(); m_spans.clear(); m_place_keys.clear(); m_searched.clear();
	m_hd_w = m_hd_h = m_layers = m_lk = 0; m_mips = 1;
	m_row_stamp.clear(); m_blk_stamp.clear(); m_rect_hash.clear(); m_stamp = 1;
	if (!m_c.replace || m_c.repl_dir.empty()) return 0;
	std::error_code ec;
	if (!fs::is_directory(m_c.repl_dir, ec)) { log += "replacement folder not found: " + m_c.repl_dir + "\n"; return 0; }
	if (load_pack((fs::path(m_c.repl_dir) / "pack.ctp").string(), log))
	{
		m_row_stamp.assign(16384, 0); m_blk_stamp.assign(16384 / 64, 0);
		return int(m_places.size());
	}
	if (fs::exists(fs::path(m_c.repl_dir) / "pack.ctp", ec)) return 0;
	for (auto &de : fs::directory_iterator(m_c.repl_dir, ec))
		if (de.is_regular_file() && de.path().extension() == ".png") { log += "no pack.ctp in " + m_c.repl_dir + ": build it from the PNGs with tools/texpack/mkpack.py\n"; break; }
	return 0;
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
			if (!p.file.empty()) forget_file(p.file, p.wr);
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

// The same picture can sit at several places (two trucks of one model, War Gods' fighters): they share the file, so only
// this place's line goes, and the file only when no other place lists it and no other picture was written under it.
// (Until 14 December every place of the file went with it: Off Road Challenge lost a truck's parts that the export had
// seen, at the other truck's place.)
void TexRepl::forget_file(const std::string &file, const Rect &at)
{
	m_index.erase(std::remove_if(m_index.begin(), m_index.end(), [&](const Entry &e) { return e.file == file && e.c0 == at.c0 && e.r0 == at.r0; }), m_index.end());
	for (const Entry &e : m_index) if (e.file == file) return;
	int users = 0;
	for (const Picture &q : m_pics) if (q.file == file) users++;
	if (users > 1) return;   // (one is the picture letting go of it)
	std::error_code ec;
	fs::remove(fs::path(m_c.dump_dir) / file, ec);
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
	// a picture that keeps growing or changing is written after this many frames anyway (and again when it has grown):
	// the tunnel's sheet is read in new rectangles for 1,400 frames and overwritten by the next section's textures right
	// after, so it never had 45 quiet frames
	constexpr int kMaxWait = 600;
	if (!m_index_loaded) { m_index = read_index(m_c.dump_dir); m_index_loaded = true; }
	bool open = false, index_changed = false;
	for (Picture &p : m_pics)
	{
		if (!p.dirty) continue;
		if (!all) { p.age++; p.waited++; if (p.age < kStableFrames && p.waited < kMaxWait) { open = true; continue; } }
		// its texels must have stood still for a whole period: the game streams a track's textures in over many frames, and
		// a picture seen while its rows were still being written would be a mixture
		uint32_t used[8];
		const uint64_t h = data_hash(ram, p.r, used);
		if (h != p.hash && !all && p.waited < kMaxWait) { p.hash = h; p.age = 0; open = true; continue; }
		p.hash = h;
		const int w = p.r.c1 - p.r.c0 + 1, hgt = p.r.r1 - p.r.r0 + 1;
		std::vector<uint8_t> rgba(size_t(w) * hgt * 4);
		uint64_t name_hash = h;
		// (a mask is one colour whatever the palette: its file stands for every palette)
		const uint64_t ph = m_c.variants && p.solid < 0 ? palette_hash(pal, p.pix, used) : 0;
		if (m_c.variants) name_hash ^= ph;
		uint32_t first = 0xffffffffu;
		bool varied = false, clear = false, solid_px = false;
		for (int row = p.r.r0; row <= p.r.r1; row++)
			for (int c = p.r.c0; c <= p.r.c1; c++)
			{
				const uint8_t t = ram[size_t(row) * 256 + c];
				const uint32_t col = pal[(p.pix + uint32_t(p.solid >= 0 && t ? p.solid : t)) & 0x7fff] & 0xffffffu;
				uint8_t *d = &rgba[(size_t(row - p.r.r0) * w + size_t(c - p.r.c0)) * 4];
				d[0] = uint8_t(col >> 16); d[1] = uint8_t(col >> 8); d[2] = uint8_t(col);
				d[3] = (p.keyed && t == 0) ? 0 : 255;
				if (d[3]) solid_px = true; else clear = true;
				if (d[3] && first == 0xffffffffu) first = col; else if (d[3] && col != first) varied = true;
			}
		p.dirty = false; p.waited = 0;
		// one colour and nothing see-through: nothing to upscale. One colour with see-through texels is a shape (Off Road
		// Challenge's trucks' shadows, three pieces each): its outline is what the upscale smooths.
		if (!varied && !(clear && solid_px)) continue;
		if (p.keyed) bleed(rgba, w, hgt);
		char name[64];
		std::snprintf(name, sizeof name, "tex_%016llX.png", (unsigned long long)(name_hash ? name_hash : 1));
		std::error_code ec;
		fs::create_directories(m_c.dump_dir, ec);
		if (!m_writer) m_writer = std::make_unique<DumpWriter>();
		if (p.file != name)
		{
			// grown since: the earlier, smaller file goes - when its texels are still there (otherwise it is another track's)
			if (!p.file.empty() && data_hash(ram, p.wr) == p.whash) forget_file(p.file, p.wr);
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
	// (RECTFILE=<file>, headless: the polygon rectangles - first column, first row, width, height - with how often each was
	// drawn, a line at the 1st, 256th, 4,096th and 65,536th time. tools/texpack/tiles.py finds a road's surface from it:
	// a rectangle drawn thousands of times that continues in itself.)
	if (rect_log)
	{
		const uint32_t n = ++m_rects_seen[(uint64_t(r.r0) << 32) | (uint64_t(r.r1 - r.r0) << 16) | (uint64_t(r.c0) << 8) | uint64_t(r.c1)];
		if (n == 1 || n == 256 || n == 4096 || n == 65536) std::fprintf(rect_log, "%d %d %d %d %u\n", r.c0, r.r0, r.c1 - r.c0 + 1, r.r1 - r.r0 + 1, n);
	}
	if (m_c.dump) record(r, pix, mode == 0xc00 ? int(dma[0] & 0xff) : -1, mode != 0, tex_gen, ram);
	if (!g || m_layers == 0) return;

	const uint64_t key = (uint64_t(base) << 32) | uint64_t(u0) | (uint64_t(u1) << 8) | (uint64_t(v0) << 16) | (uint64_t(v1) << 24);
	Found &f = m_cache[key];
	if (f.stamp == 0 || (f.stamp != m_stamp && written_since(f.lo, f.hi) > f.stamp) || (!f.edge && f.n_places != m_places.size()))
	{
		f = Found{m_stamp, 0, r.r0, r.r1, 0};
		const auto ready = [&](Place &p) {
			if (p.checked == 0 || written_since(p.r.r0, p.r.r1) > p.checked)
			{
				// (one hash per rectangle: the places of several pictures share one, every fight's own in War Gods)
				const uint64_t rk = uint64_t(p.r.c0) | (uint64_t(p.r.c1) << 8) | (uint64_t(p.r.r0) << 16) | (uint64_t(p.r.r1) << 32);
				RectHash &rh = m_rect_hash[rk];
				if (rh.stamp == 0 || written_since(p.r.r0, p.r.r1) > rh.stamp) { rh.hash = data_hash(ram, p.r); rh.stamp = m_stamp; }
				p.ok = rh.hash == p.hash;
				p.checked = m_stamp;
			}
			return p.ok;
		};
		const long area = long(r.c1 - r.c0 + 1) * long(r.r1 - r.r0 + 1);
		// (all of them: War Gods has up to 850 places around one rectangle - the fighters' rows, every fight's own - and a
		// limit of 256 left out the one that held it, 14 December 2026)
		static thread_local std::vector<int> cand;
		int nc = 0;
		// (a second pass when the first found nothing and the picture was found by its texels elsewhere: the places found
		// have joined the pack's)
		for (int pass = 0; pass < 2; pass++)
		{
		if (pass && !f.edge && !m_shapes.empty())
		{   // (the rows a search reads: a picture up to 512 rows tall around the rectangle)
			f.lo = std::min(f.lo, r.r0 - 516); f.hi = std::max(f.hi, r.r1 + 516);
		}
		if (pass && (f.edge || m_shapes.empty() || !find_by_content(r, ram, pal, pix))) break;
		// the pictures around the rectangle, each once
		cand.clear();
		for (int b = r.r0 >> 9; b <= (r.r1 >> 9) && b < int(m_bands.size()); b++)
			for (int i : m_bands[size_t(b)])
				if (overlaps(m_places[size_t(i)].r, r) && (b == (r.r0 >> 9) || (m_places[size_t(i)].r.r0 >> 9) == b)) cand.push_back(i);
		nc = int(cand.size());
		for (int a = 0; a < nc; a++) { f.lo = std::min(f.lo, m_places[size_t(cand[a])].r.r0); f.hi = std::max(f.hi, m_places[size_t(cand[a])].r.r1); }
		{
			// Much to check (War Gods at a fight's start: hundreds of places around a rectangle, every fight's own, the rows
			// they sit at just loaded - up to 18 million texels for one rectangle): their hashes on several threads first.
			// The same hashes as one by one, only without stopping at the first picture that covers the rectangle.
			static thread_local std::vector<std::pair<RectHash *, Rect>> todo;
			todo.clear();
			size_t work = 0;
			for (int a = 0; a < nc; a++)
			{
				const Place &q = m_places[size_t(cand[a])];
				if (q.checked != 0 && written_since(q.r.r0, q.r.r1) <= q.checked) continue;
				RectHash &rh = m_rect_hash[uint64_t(q.r.c0) | (uint64_t(q.r.c1) << 8) | (uint64_t(q.r.r0) << 16) | (uint64_t(q.r.r1) << 32)];
				if (rh.stamp == m_stamp || (rh.stamp != 0 && written_since(q.r.r0, q.r.r1) <= rh.stamp)) continue;
				rh.stamp = m_stamp;   // (counted once; hashed below or, with little to do, left to ready)
				todo.push_back({&rh, q.r});
				work += size_t(q.r.c1 - q.r.c0 + 1) * size_t(q.r.r1 - q.r.r0 + 1);
			}
			if (work >= (size_t(1) << 17) && todo.size() >= 2)
			{
				if (!m_pool) m_pool = std::make_unique<HashPool>();
				m_pool->run(todo, ram);
			}
			else
				for (auto &t : todo) t.first->stamp = 0;
		}
		uint32_t tried[64]; int nt = 0;
		// (of the groups that cover the rectangle, the one that covers most: a picture that misses a few columns of it
		// must not win over one that holds it all - Off Road Challenge's race time drew the right part of its "0" from
		// beside the digits' picture, until 14 December)
		long best = -1; uint32_t best_edge = 0;
		for (int a = 0; a < nc && best < area; a++)
		{
			Place &p = m_places[size_t(cand[a])];
			if (!ready(p)) continue;
			bool seen = false;
			for (int t = 0; t < nt; t++) seen = seen || tried[t] == p.edge;
			if (seen || nt == 64) continue;
			tried[nt++] = p.edge;
			// The rectangle must lie within the pictures that sit together in the atlas (the run p belongs to); they do
			// not overlap each other, so their parts of the rectangle add up to it. A border of up to 4 texels may stay
			// uncovered: the export's gap between two pictures of a run, or rows at a picture's edge that only a few
			// polygons read (the tunnel's sheet); the pack repeats the pictures' edges over such gaps.
			// The parts are counted once where they overlap: a pack made with --each puts a picture that lies inside a larger
			// one at the larger one's place in the atlas, so nested pictures share a group. Added up, six of them at 72 columns
			// "covered" Off Road Challenge's 128 columns wide track tile, and the tile was drawn from another picture's atlas
			// rows outside those columns (stripes over Mojave and El Paso, 14 December 2026).
			static thread_local std::vector<Rect> parts;
			parts.clear();
			bool opaque = false;
			for (int b2 = 0; b2 < nc; b2++)
			{
				Place &q = m_places[size_t(cand[b2])];
				if (q.edge != p.edge || !ready(q)) continue;
				opaque = opaque || q.opaque;
				parts.push_back({std::max(q.r.c0, r.c0), std::min(q.r.c1, r.c1), std::max(q.r.r0, r.r0), std::min(q.r.r1, r.r1)});
			}
			long covered = 0;
			if (parts.size() == 1) covered = long(parts[0].c1 - parts[0].c0 + 1) * long(parts[0].r1 - parts[0].r0 + 1);
			else
			{
				// the union: column by column (at most 256), the rows of the parts over that column merged
				static thread_local std::vector<std::pair<int, int>> rows;
				for (int c = r.c0; c <= r.c1; c++)
				{
					rows.clear();
					for (const Rect &q : parts) if (q.c0 <= c && c <= q.c1) rows.push_back({q.r0, q.r1});
					std::sort(rows.begin(), rows.end());
					int end = -1;
					for (const auto &rr : rows)
					{
						if (rr.second <= end) continue;
						covered += rr.second - std::max(rr.first, end + 1) + 1;
						end = rr.second;
					}
				}
			}
			if (covered > best) { best = covered; best_edge = p.edge | (opaque ? 0x80000000u : 0u); }   // (bit 31: see Place::opaque)
		}
		if (best >= 0 && area - best <= 4L * long((r.c1 - r.c0 + 1) + (r.r1 - r.r0 + 1))) f.edge = best_edge;
		}
		f.n_places = m_places.size();
		// REPLMISS=1 (headless): every rectangle without a replacement once, with the reason and the frame (and at the end
		// the ones missed most often: report_misses)
		if (!f.edge && m_log_misses)
		{
			bool any = false, ok = false, distinct[256] = {};
			int values = 0;
			for (int a = 0; a < nc; a++) { any = true; ok = ok || m_places[size_t(cand[a])].ok; }
			for (int row = r.r0; row <= r.r1; row++)
				for (int c = r.c0; c <= r.c1; c++) { const uint8_t t = ram[size_t(row) * 256 + c]; if (!distinct[t]) { distinct[t] = true; values++; } }
			Miss &ms = m_missed[key ^ (uint64_t(pix) << 50)];
			if (ms.what.empty())
			{
				char line[200];
				std::snprintf(line, sizeof line, "base %u rows %d..%d cols %d..%d pal %04X mode %03X, %d texel values: %s", base, r.r0, r.r1, r.c0, r.c1, pix, mode, values,
				              !any ? "no picture there" : !ok ? "the texels differ from every picture there" : "the pictures there do not cover it");
				ms.what = line; ms.first = m_frame;
				std::fprintf(stderr, "REPLMISS f%u %s\n", m_frame, line);
			}
		}
	}
	if (f.edge)
	{
		g->edge = f.edge;
		g->texbase = (g->texbase & 0xffffu) | (uint32_t(m_lk) << 30);
		stat_hit++;
	}
	else
	{
		stat_miss++;
		if (m_log_misses) m_missed[key ^ (uint64_t(pix) << 50)].n++;
	}
}

uint64_t TexRepl::written_since(int lo, int hi) const
{
	lo = std::max(lo, 0); hi = std::min(hi, 16383);
	uint64_t m = 0;
	int r = lo;
	for (; r <= hi && (r & 63); r++) m = std::max(m, m_row_stamp[size_t(r)]);
	for (; r + 63 <= hi; r += 64) m = std::max(m, m_blk_stamp[size_t(r >> 6)]);
	for (; r <= hi; r++) m = std::max(m, m_row_stamp[size_t(r)]);
	return m;
}

void TexRepl::report_misses(std::FILE *out, int top) const
{
	std::vector<const Miss *> v;
	for (const auto &[k, ms] : m_missed) if (!ms.what.empty()) v.push_back(&ms);
	std::sort(v.begin(), v.end(), [](const Miss *a, const Miss *b) { return a->n > b->n; });
	for (int i = 0; i < top && i < int(v.size()); i++) std::fprintf(out, "MISSTOP %llu polygons, first f%u: %s\n", (unsigned long long)v[size_t(i)]->n, v[size_t(i)]->first, v[size_t(i)]->what.c_str());
}

// ---- by content ----------------------------------------------------------------------------------------------------------

uint64_t TexRepl::fp_key(int c0, int w, bool opaque, uint64_t sig)
{
	uint64_t h = sig ^ (uint64_t(c0) << 1) ^ (uint64_t(w) << 9) ^ (opaque ? 0x8000000000000000ull : 0);
	h *= 0x9E3779B97F4A7C15ull;
	return h ^ (h >> 29);
}

uint64_t TexRepl::place_key(const Rect &r, uint64_t hash, uint32_t edge)
{
	uint64_t h = hash ^ (uint64_t(r.c0) | (uint64_t(r.c1) << 8) | (uint64_t(r.r0) << 16) | (uint64_t(r.r1) << 30));
	h = (h ^ (uint64_t(edge) << 21)) * 0xff51afd7ed558ccdull;
	return h ^ (h >> 31);
}

// War Gods loads a fighter's parts into whatever rows of texture memory its loader has free, and not the same rows from one
// fight to the next, so an export never sees every place a picture can sit at. A rectangle no place of the pack holds is
// looked for by content: at the columns of every picture that can hold it, each row near it is reduced to its signature
// (where a texel differs from its left neighbour, where texel 0 is see-through: the pattern, not the colours themselves,
// so that a fighter in another palette still matches), and a row whose signature is a picture's fingerprint row
// (mkpack.py --each) gives the rows the picture would occupy; its texels there must then hash to the picture's. Each find
// becomes a place like the pack's: the picture's own atlas position, with the row offset of where it is now.
bool TexRepl::find_by_content(const Rect &r, const uint8_t *ram, const uint32_t *pal, uint32_t pix)
{
	// (a rectangle searched for in vain is searched for again after 30 frames, then 60, 120 ... up to 3840: the rest of its
	// picture may still have been loading, but most such rectangles read across two pictures and are never found)
	const uint64_t skey = (uint64_t(r.r0) << 34) ^ (uint64_t(r.r1) << 20) ^ (uint64_t(r.c0) << 8) ^ uint64_t(r.c1) ^ (uint64_t(pix) << 49);
	const auto s = m_searched.find(skey);
	const uint32_t tries = s != m_searched.end() ? uint32_t(s->second >> 32) : 0;
	if (s != m_searched.end() && m_frame - uint32_t(s->second) < (30u << std::min(tries - 1, 7u))) return false;
	const auto t0 = std::chrono::steady_clock::now();
	bool found = false;
	// the rows any picture that can hold the rectangle may cover
	constexpr uint64_t B = 0x100000001b3ull;
	static uint64_t pw[257];
	if (!pw[0]) { pw[0] = 1; for (int i = 1; i <= 256; i++) pw[i] = pw[i - 1] * B; }
	int ya = 16384, yb = -1;
	for (const Span &sp : m_spans)
		if (sp.c0 - 4 <= r.c0 && r.c1 <= sp.c0 + sp.w - 1 + 4) { ya = std::min(ya, r.r1 - 4 - sp.maxh + 1); yb = std::max(yb, r.r0 + 4 + sp.maxh - 1); }
	ya = std::max(ya, 0); yb = std::min(yb, 16383);
	// each of those rows once: the prefix sums of its signature values (see mkpack.py), with texel 0 see-through and opaque,
	// and the "same as the left one" bits, from which the signature of any of its column ranges follows in a step
	const size_t n = yb >= ya ? size_t(yb - ya + 1) : 0, stride = 257 * 2 + 8;
	m_rowsig.resize(n * stride);
	for (size_t i = 0; i < n; i++)
	{
		const uint8_t *row = ram + (size_t(ya) + i) * 256;
		uint64_t *pk = &m_rowsig[i * stride], *po = pk + 257, *bits = po + 257;   // bits: keyed "same" (4 words), opaque (4)
		std::memset(bits, 0, 64);
		pk[0] = po[0] = 0;
		uint32_t prev = 0;
		for (int c = 0; c < 256; c++)
		{
			const uint32_t col = pal[(pix + row[c]) & 0x7fff] & 0xffffffu;
			const bool t = row[c] == 0, same = c > 0 && col == prev;
			const bool samek = c > 0 && ((t || row[c - 1] == 0) ? (t && row[c - 1] == 0) : same);
			pk[c + 1] = pk[c] * B + 1 + (t ? 2 : 0) + (samek ? 1 : 0);
			po[c + 1] = po[c] * B + 1 + (same ? 1 : 0);
			if (samek) bits[c >> 6] |= 1ull << (c & 63);
			if (same) bits[4 + (c >> 6)] |= 1ull << (c & 63);
			prev = col;
		}
	}
	for (const Span &sp : m_spans)
	{
		if (sp.c0 - 4 > r.c0 || r.c1 > sp.c0 + sp.w - 1 + 4) continue;
		const int y0 = std::max(0, r.r1 - 4 - sp.maxh + 1), y1 = std::min(16383, r.r0 + 4 + sp.maxh - 1);
		for (int y = y0; y <= y1; y++)
		{
			const uint64_t *pk = &m_rowsig[size_t(y - ya) * stride], *po = pk + 257, *bits = po + 257;
			const int c0 = sp.c0, e = c0 + sp.w;
			// (the range's first column has no left neighbour in it: its "same" bit counts as 0)
			const uint64_t sk = pk[e] - pk[c0] * pw[sp.w] - ((bits[c0 >> 6] >> (c0 & 63)) & 1) * pw[sp.w - 1];
			const uint64_t so = po[e] - po[c0] * pw[sp.w] - ((bits[4 + (c0 >> 6)] >> (c0 & 63)) & 1) * pw[sp.w - 1];
			for (int o = 0; o < 2; o++)
			{
				const auto it = m_by_fp.find(fp_key(sp.c0, sp.w, o == 1, o ? so : sk));
				if (it == m_by_fp.end()) continue;
				for (int si : it->second)
				{
					const Shape &sh = m_shapes[size_t(si)];
					const int top = y - sh.fp_row;
					if (top < 0 || top + sh.h > 16384 || top > r.r0 + 4 || top + sh.h - 1 < r.r1 - 4) continue;
					const Rect pr{sh.c0, sh.c0 + sh.w - 1, top, top + sh.h - 1};
					if (data_hash(ram, pr) != sh.hash) continue;
					const uint32_t edge = (sh.layer + 1) | (uint32_t(sh.atlas_row - top + 16384) << 8);
					if (!m_place_keys.insert(place_key(pr, sh.hash, edge)).second) continue;
					m_places.push_back({pr, sh.hash, edge, 0, false, sh.opaque});
					for (int b = pr.r0 >> 9; b <= pr.r1 >> 9; b++) m_bands[size_t(b)].push_back(int(m_places.size() - 1));
					stat_found++;
					found = true;
				}
			}
		}
	}
	if (found) m_searched.erase(skey); else m_searched[skey] = m_frame | (uint64_t(tries + 1) << 32);
	const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
	stat_search_ns += ns;
	stat_search_max_ns = std::max(stat_search_max_ns, ns);
	return found;
}

// California Speed's Voodoo 1 on the GPU (voodoo_gpu.h)
#include "voodoo_gpu.h"
#include "row_key.h"

#include "voodoo/voodoo1.h"
#include "../perf.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <emmintrin.h>

namespace {
constexpr int kTriWords = IVideoBackend::kVoodooTriWords, kTexWords = IVideoBackend::kVoodooTexWords, kLutRows = IVideoBackend::kVoodooLutRows;
constexpr size_t kMaxTris = 8192;
constexpr int kNccRows = 4096;            // (a power of two)
constexpr int kGammaRow = kLutRows - 1;   // the lookup row of the gamma table (the others: round)
constexpr uint32_t kRegFbiInit1 = 0x214 / 4, kRegFbzMode = 0x110 / 4, kRegLfbMode = 0x114 / 4, kRegTextureMode = 0x300 / 4, kRegNccTable = 0x324 / 4;

// A triangle's words (kVoodooVert / kVoodooFrag read them by these numbers)
enum VoodooTri : uint32_t
{
	kVerts = 0,          // x0 y0 x1 y1 x2 y2: page pixels at 1x (the margin included; rows as the page has them), float
	kOriginX = 6,        // vertex A's integer column on the page (its x >> 4, the margin, a HUD shift), int
	kOriginY = 7,        // vertex A's integer y in the Voodoo's coordinates (before the y origin's flip), int
	kColor = 8,          // r g b a at A (12.12), then their d/dx (12-15) and d/dy (16-19), int
	kZ = 20,             // z at A (20.12), d/dx, d/dy, int
	kW = 23,             // W at A, d/dx, d/dy: the rasterizer's 16.32 value as a number, float
	kTmu = 26,           // per TMU (9 words each, TMU 1 from 35): S, T, W at A; their d/dx; their d/dy: the .32 values as numbers, float
	kLodBase = 44,       // per TMU: the LOD base (compute_lodbase), int
	kTex = 46,           // per TMU: the texture's index in the batch + 1 (0: the TMU is not read)
	kColor0 = 48, kColor1 = 49, kChromaKey = 50, kChromaRange = 51, kFogColor = 52, kZaColor = 53, kAlphaRef = 54,   // (kAlphaRef's high 16 bits: the triangle's depth floor, see triangle())
	kFbzColorPath = 55, kFbzMode = 56, kAlphaMode = 57, kFogMode = 58,
	kYOrigin = 59,       // fbiInit3's y origin
	kFogRow = 60,        // the fog table's lookup row
	kStipple = 61,       // the stipple register (fbzMode bit 2: the screen door the game's dust and trails are drawn with)
	kFlags = 62,         // bit 0: smooth colours, no dither (set_smooth); bit 1: the place is kept in the rectangle of the
	                     // pixels the Voodoo covers (bits 2-11 its first row, 12-21 the row after it, in the Voodoo's y)
	kClampX = 63,        // ...and its first column (low 16 bits) and the column after it (high 16 bits), page pixels at 1x
	                     // bit 27: solid, the page under it is not read (solid()); bit 28: the card blends it (triangle())
	                     // bits 22-26: how much of the triangle is missing, 1/31 steps (the fade at the draw distance, voodoo_triangle_setup::mark)
	                     // without bit 1: kFlags bits 2, 3 a cut-out picture kept inside its texture (s, t), kClampX the repeat it lies in
};
// A texture's words
enum VoodooTex : uint32_t
{
	kTexMode = 0,        // textureMode as the TMU's register holds it (the format not normalised)
	kLodMin = 1, kLodMax = 2, kLodBias = 3,   // int, 1/256 steps
	kLodMasks = 4,       // the LODs present | wmask << 16 | hmask << 24
	kRamMask = 5, kTmuIndex = 6, kLutRow = 7,
	kDetailMax = 8, kDetailBias = 9, kDetailScale = 10,
	kLodOffset = 11,     // 9 words: each LOD's byte offset in the TMU's memory
	kRepl = 20,          // the replacement picture's word (0: none; VoodooTexRepl::texture), bit 31: the texture has no transparency
	kBilinearMask = 21,  // the bits of the bilinear filter's fractions (the Voodoo 1's 0xf0)
};
static_assert(kBilinearMask < uint32_t(IVideoBackend::kVoodooTexWords) && kClampX < uint32_t(IVideoBackend::kVoodooTriWords), "VoodooTri / VoodooTex layout");

uint32_t fbits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

// MAME's fast_log2 and compute_lodbase (voodoo_render.cpp)
int32_t fast_log2(double value, int fracbits)
{
	static const uint8_t kLog2[128] = {
		0, 2, 5, 8, 11, 14, 16, 19, 22, 25, 27, 30, 33, 35, 38, 40, 43, 46, 48, 51, 53, 56, 58, 61, 63, 65, 68, 70, 73, 75, 77, 80,
		82, 84, 87, 89, 91, 93, 96, 98, 100, 102, 104, 106, 109, 111, 113, 115, 117, 119, 121, 123, 125, 127, 129, 132, 134, 136, 138, 140, 141, 143, 145, 147,
		149, 151, 153, 155, 157, 159, 161, 162, 164, 166, 168, 170, 172, 173, 175, 177, 179, 181, 182, 184, 186, 188, 189, 191, 193, 194, 196, 198, 200, 201, 203, 205,
		206, 208, 209, 211, 213, 214, 216, 218, 219, 221, 222, 224, 225, 227, 229, 230, 232, 233, 235, 236, 238, 239, 241, 242, 244, 245, 247, 248, 250, 251, 253, 254};
	if (value < 0) return 0;
	uint64_t i;
	std::memcpy(&i, &value, 8);
	const uint32_t ival = uint32_t(i >> 45);
	const int32_t exp = int32_t(ival >> 7) - 1023 - fracbits;
	return (exp * 256) | kLog2[ival & 127];
}
// (--perf: the time of a call of the sink, added to the statistics)
struct SinkTime
{
	double *sum;
	double t0;
	SinkTime(bool on, double &s) : sum(on ? &s : nullptr), t0(on ? perf_now_ms() : 0.0) {}
	~SinkTime() { if (sum) *sum += perf_now_ms() - t0; }
};
int32_t compute_lodbase(int64_t dsdx, int64_t dsdy, int64_t dtdx, int64_t dtdy)
{
	const double texdx = double(dsdx) * double(dsdx) + double(dtdx) * double(dtdx);
	const double texdy = double(dsdy) * double(dsdy) + double(dtdy) * double(dtdy);
	return fast_log2(std::max(texdx, texdy), 64) / 2;
}
}

void VoodooGpu::attach(IVideoBackend *be)
{
	m_be = be && be->voodoo_supported() ? be : nullptr;
	m_tris.clear();
	m_tex.clear();
	m_corners.clear();
	m_boxes.clear();
	m_box_groups.clear();
	m_page = -1;
	for (int i = 0; i < 3; i++) { m_page_addr[i] = ~0u; m_page_used[i] = 0; }
	m_last_tex_index[0] = m_last_tex_index[1] = 0;
	m_tex_dirty = true;
	m_texram_sent = false;
	m_lut.assign(size_t(kLutRows) * 256, 0);
	m_lut_hash.assign(kLutRows, 0);
	m_lut_rows.clear();
	m_lut_used.assign(kLutRows, false);
	m_lut_solid.assign(kLutRows, 0);
	m_lut_age.assign(kLutRows, 0);
	m_ncc_rows.assign(kNccRows, NccRow{});
	m_lut_next = 0;
	m_lut_last[0] = m_lut_last[1] = m_lut_last[2] = -1;
	m_gamma_sent = false;
	for (int i = 0; i < 2; i++) texrepl.set_row_gen(i, &m_row_gen[i]);
	texrepl.forget();   // (the texture memory may have changed while nothing was told)
}

int VoodooGpu::page_of(const voodoo_draw_state &st, uint32_t offset)
{
	if (offset == ~0u) return -1;
	if (st.shared_ram)
	{
		// (Banshee: the game's two or three buffers by their addresses; a new address takes the page longest unused, and what
		// the memory holds there - pixels the CPU wrote before the page was known - is put on it first)
		int old = 0;
		for (int i = 0; i < 3; i++)
		{
			if (m_page_addr[i] == offset) { m_page_used[i] = ++m_page_clock; return i; }
			if (m_page_used[i] < m_page_used[old]) old = i;
		}
		flush();
		m_page_addr[old] = offset;
		m_page_used[old] = ++m_page_clock;
		m_margin_drawn[old] = false;
		Lfb &l = m_lfb[old];
		const int w = std::min<int>(std::min<uint32_t>(st.rowpixels, uint32_t(m_cols)), kLfbW);
		l.mask.assign(size_t(kLfbW) * 512, 0);
		for (int y = 0; y < 512; y++) std::fill_n(l.mask.begin() + size_t(y) * kLfbW, w, uint8_t(1));
		l.x1 = w; l.y1 = 512; l.any = w > 0;
		return old;
	}
	for (int i = 0; i < 3; i++)
		if (st.rgb_offset[i] == offset) return i;
	return -1;
}

// Two triangles share a pixel only if their insides overlap (one with a side on the other's: the pixels of that side are
// one triangle's, by the coverage rule of both the Voodoo and the GPU) - separated on the normal of one of their six sides
static bool s_tris_overlap(const float *a, const float *b)
{
	for (int k = 0; k < 2; k++)
	{
		const float *p = k ? b : a;
		for (int e = 0; e < 3; e++)
		{
			const float nx = p[2 * ((e + 1) % 3) + 1] - p[2 * e + 1], ny = p[2 * e] - p[2 * ((e + 1) % 3)];
			float a0 = 1e30f, a1 = -1e30f, b0 = 1e30f, b1 = -1e30f;
			for (int i = 0; i < 3; i++)
			{
				const float da = nx * a[2 * i] + ny * a[2 * i + 1], db = nx * b[2 * i] + ny * b[2 * i + 1];
				a0 = std::min(a0, da); a1 = std::max(a1, da); b0 = std::min(b0, db); b1 = std::max(b1, db);
			}
			if (a1 <= b0 || b1 <= a0) return false;
		}
	}
	return true;
}

void VoodooGpu::flush()
{
	if (m_be && !m_tris.empty())
	{
		m_be->voodoo_draw(m_page, m_batch, m_tris.data(), int(m_tris.size() / kTriWords), m_tex.data(), int(m_tex.size() / kTexWords));
		m_stats.batches++;
	}
	m_tris.clear();
	m_tex.clear();
	// (the batch's corners with it: left in, the list grew by every blended triangle ever drawn - three million
	// after four minutes - each new one was compared with all of them, single frames took 30 to 80 ms, and a triangle
	// over one of an earlier frame started a batch of its own)
	m_corners.clear();
	m_boxes.clear();
	m_box_groups.clear();
	m_last_tex_index[0] = m_last_tex_index[1] = 0;
	std::fill(m_lut_used.begin(), m_lut_used.end(), false);
}

// The TMUs' memory: the rows of 4 KB that changed since the backend had it go to the backend, and their age goes up (the
// texture export's cache looks at it). Only after a texture write: the comparison is with a copy.
void VoodooGpu::sync_texram(const voodoo_draw_state &st)
{
	if (!m_tex_dirty) return;
	m_tex_dirty = false;
	if (st.shared_ram) texrepl.set_row_gen(1, &m_row_gen[0]);
	for (int t = 0; t < 2; t++)
	{
		const uint8_t *ram = st.tmu_ram[t];
		if (!ram || (t == 1 && st.shared_ram)) continue;   // (Banshee: one memory, TMU 0's place)
		const size_t size = size_t(st.tmu_mask[t]) + 1, rows = size / 4096;
		if (m_shadow[t].size() != size)
		{
			m_shadow[t].assign(size, 0);
			m_row_gen[t].assign(rows, 0);
		}
		// (once the backend has the memory, only the rows the device said it wrote are compared: the whole 4 MB at each
		// texture upload took 60 % of a race's time)
		std::vector<uint8_t> &written = m_row_written[t];
		if (written.size() < rows) written.resize(rows, 0);
		int run = -1;
		for (size_t r = 0; r <= rows; r++)
		{
			const bool look = r < rows && (!m_texram_sent || written[r]);
			if (look) written[r] = 0;
			const bool changed = look && (!m_texram_sent || std::memcmp(&ram[r * 4096], &m_shadow[t][r * 4096], 4096) != 0);
			if (changed)
			{
				std::memcpy(&m_shadow[t][r * 4096], &ram[r * 4096], 4096);
				m_row_gen[t][r] = ++m_gen;
				if (run < 0) run = int(r);
			}
			else if (run >= 0)
			{
				if (m_be) m_be->voodoo_texram(t, ram, run, int(r) - run);
				run = -1;
			}
		}
	}
	m_texram_sent = true;
}

// A lookup row of the backend holding these 256 values: one that holds them already, or the next one round (a row the
// batch reads is drawn before it is written again)
// ncc: the colours are made from these twelve registers, and a table seen before is known by them. (Rush sets another one
// for nearly every object, some hundred a picture out of a few dozen: comparing and hashing the 256 colours was 6 % of a race.)
int VoodooGpu::lut_row(const uint32_t *values, int &last, const uint32_t *ncc)
{
	if (ncc)
	{
		uint64_t k = 0;
		for (int i = 0; i < 12; i += 2) k = (k ^ (uint64_t(ncc[i + 1]) << 32 | ncc[i])) * 0xff51afd7ed558ccdull, k ^= k >> 32;
		NccRow &e = m_ncc_rows[k & (kNccRows - 1)];
		if (e.age && e.age == m_lut_age[size_t(e.row)] && std::memcmp(e.regs, ncc, sizeof(e.regs)) == 0) return last = e.row;
		const int r = lut_row(values, last);
		std::memcpy(e.regs, ncc, sizeof(e.regs));
		e.row = r;
		e.age = m_lut_age[size_t(r)];
		return r;
	}
	if (last >= 0 && std::memcmp(&m_lut[size_t(last) * 256], values, 256 * 4) == 0) return last;
	const uint64_t h = row_key(values);
	const auto it = m_lut_rows.find(h);
	if (it != m_lut_rows.end() && std::memcmp(&m_lut[size_t(it->second) * 256], values, 256 * 4) == 0) return last = it->second;
	const int r = m_lut_next;
	m_lut_next = (m_lut_next + 1) % kGammaRow;
	if (m_lut_used[r]) flush();
	if (m_lut_hash[r]) m_lut_rows.erase(m_lut_hash[r]);
	std::memcpy(&m_lut[size_t(r) * 256], values, 256 * 4);
	m_lut_hash[r] = h;
	m_lut_rows[h] = r;
	if (!++m_lut_clock) { m_lut_clock = 1; m_ncc_rows.assign(kNccRows, NccRow{}); }   // (0: no row)
	m_lut_age[r] = m_lut_clock;
	uint32_t alpha = 0xffffffffu;
	for (int i = 0; i < 256; i++) alpha &= values[i];
	m_lut_solid[r] = (alpha >> 24) == 255;
	m_be->voodoo_lut(r, values);
	return last = r;
}

// a texture whose texels are all opaque: by its format, or by the lookup it reads
bool VoodooGpu::opaque(uint32_t texmode, int lut) const
{
	const uint32_t fmt = (texmode >> 8) & 15;
	return fmt == 10 || (fmt < 8 && lut >= 0 && m_lut_solid[size_t(lut)]);
}

// a TMU's texture as the shader reads it: its index in the batch + 1
uint32_t VoodooGpu::texture(const voodoo_draw_state &st, const voodoo_triangle_setup &s, int tmu, uint32_t repl, int lut)
{
	const voodoo_triangle_setup::tmu_setup &t = s.tmu[tmu];
	const uint32_t mode = st.tmu_regs[tmu] ? st.tmu_regs[tmu][kRegTextureMode] : s.texmode0;
	uint32_t w[kTexWords] = {};
	w[kTexMode] = mode;
	w[kLodMin] = uint32_t(int32_t(t.lodmin));
	w[kLodMax] = uint32_t(int32_t(t.lodmax));
	w[kLodBias] = uint32_t(int32_t(t.lodbias));
	w[kLodMasks] = uint32_t(t.lodmask) | (uint32_t(t.wmask) << 16) | (uint32_t(t.hmask) << 24);
	w[kRamMask] = t.ram_mask;
	w[kTmuIndex] = st.shared_ram ? 0u : uint32_t(tmu);
	w[kDetailMax] = uint32_t(t.detailmax);
	w[kDetailBias] = uint32_t(t.detailbias);
	w[kDetailScale] = t.detailscale;
	for (int i = 0; i < 9; i++) w[kLodOffset + i] = t.lodoffset[i];
	w[kRepl] = repl && opaque(mode, lut) ? repl | 0x80000000u : repl;
	w[kBilinearMask] = st.bilinear_mask;
	w[kLutRow] = uint32_t(std::max(lut, 0));
	if (m_last_tex_index[tmu] && std::memcmp(m_last_tex[tmu], w, sizeof(w)) == 0) return m_last_tex_index[tmu];
	m_tex.insert(m_tex.end(), w, w + kTexWords);
	std::memcpy(m_last_tex[tmu], w, sizeof(w));
	m_last_tex_index[tmu] = uint32_t(m_tex.size() / kTexWords);
	return m_last_tex_index[tmu];
}

// A blended triangle whose alpha is 255 all over, with the factors "alpha, one minus alpha" (or "one, zero"): its colour
// alone is what the blend gives ((c * 256 + d) >> 8), nothing of the page under it. San Francisco Rush and Rush 2049 draw
// everything with the blend on, the road and the houses too: taken as see-through, each of those over another triangle
// was a batch of its own - 240 a picture in Rush, each with the card waiting for the one before.
// The alpha as the shader makes it (kVoodooFrag: the TMUs' combine, then the colour path's), with the values that are the
// same all over the triangle; false where it is not known.
bool VoodooGpu::solid(const voodoo_draw_state &st, const voodoo_triangle_setup &s, const int *lut) const
{
	const uint32_t am = s.alphamode, src = (am >> 8) & 15, dst = (am >> 12) & 15;
	if (!((src == 1 && dst == 5) || (src == 4 && dst == 0)) || ((am >> 16) & 15) != 4 || ((am >> 20) & 15) != 0) return false;
	if (((s.fbzmode >> 19) & 1) && !m_smooth) return false;   // (the dither subtraction may take the page's value over 255)
	if (src == 4) return true;
	constexpr int any = INT_MIN;   // (not known)
	// (the two combine units' alpha: other - local, times a factor, plus local)
	auto combine = [](bool zero_other, bool sub_local, int factor, bool reverse, bool add_local, bool invert, int other, int local)
	{
		int b = zero_other ? 0 : other;
		if (sub_local) b = b == any || local == any ? any : b - local;
		int r = 0;
		if (b != 0)
		{
			if (b == any || factor == any) return any;
			r = (b * ((reverse ? factor : factor ^ 255) + 1)) >> 8;
		}
		if (add_local) { if (local == any) return any; r += local; }
		r = std::clamp(r, 0, 255);
		return invert ? r ^ 255 : r;
	};
	int texel = 0;
	for (int t = 1; t >= 0; t--)
	{
		if (!s.tmu[t].enabled) continue;
		const uint32_t mode = st.tmu_regs[t] ? st.tmu_regs[t][kRegTextureMode] : s.texmode0, m = (mode >> 23) & 7;
		const int local = opaque(mode, lut[t]) ? 255 : any;   // (a replacement picture too: texture)
		texel = combine((mode >> 21) & 1, (mode >> 22) & 1, m == 1 || m == 3 ? local : m == 2 ? texel : m == 4 || m == 5 ? any : 0,
		                (mode >> 26) & 1, ((mode >> 27) & 3) != 0, (mode >> 29) & 1, texel, local);
	}
	const uint32_t p = s.fbzcp, sel = (p >> 2) & 3, ls = (p >> 5) & 3, m = (p >> 19) & 7;
	int iter = any;
	if (s.dadx == 0 && s.dady == 0)
	{
		// (clamped_argb)
		const int r = int((uint32_t(s.starta) << 8) >> 20);
		iter = ((p >> 28) & 1) ? std::min(r, 255) : r == 0xfff ? 0 : r == 0x100 ? 0xff : (r & 0xff);
	}
	const int other = sel == 0 ? iter : sel == 1 ? texel : sel == 2 ? int(s.color1 >> 24) : 0;
	const int local = ls == 0 ? iter : ls == 1 ? int(s.color0 >> 24) : any;
	return combine((p >> 17) & 1, (p >> 18) & 1, m == 1 || m == 3 ? local : m == 2 ? other : m == 4 ? texel : 0,
	               (p >> 22) & 1, ((p >> 23) & 3) != 0, (p >> 25) & 1, other, local) == 255;
}

// Does this triangle share a pixel with one of the batch? First the boxes round them, sixteen at a time and one by one: apart
// for most; the sides are looked at only for the few that are left. (Boxes as x0, y0, -x1, -y1: two meet where each
// value is below the other's opposite one, one comparison of four numbers.)
bool VoodooGpu::over_batch(const float *corners, const float *box) const
{
	const __m128 far_side = _mm_set_ps(-box[1], -box[0], -box[3], -box[2]);
	const size_t n = m_boxes.size() / 4;
	for (size_t g = 0; g * 16 < n; g++)
	{
		if (_mm_movemask_ps(_mm_cmplt_ps(_mm_loadu_ps(&m_box_groups[g * 4]), far_side)) != 15) continue;
		for (size_t i = g * 16, e = std::min(n, i + 16); i < e; i++)
			if (_mm_movemask_ps(_mm_cmplt_ps(_mm_loadu_ps(&m_boxes[i * 4]), far_side)) == 15 && s_tris_overlap(corners, &m_corners[i * 6])) return true;
	}
	return false;
}

// of a triangle's area the part left of a column
static double s_area_left(const float *vx, double area, double at)
{
	double x[3] = {vx[0], vx[1], vx[2]};
	std::sort(x, x + 3);
	if (at <= x[0]) return 0;
	if (at >= x[2]) return area;
	if (at < x[1]) return area * (at - x[0]) * (at - x[0]) / ((x[2] - x[0]) * (x[1] - x[0]));
	return area - area * (x[2] - at) * (x[2] - at) / ((x[2] - x[0]) * (x[2] - x[1]));
}

void VoodooGpu::triangle(const voodoo_draw_state &st, const voodoo_triangle_setup &s)
{
	if (!m_be && !texrepl.active()) return;
	const SinkTime timed(m_timing, m_stats.sink_ms);
	sync_texram(st);
	uint32_t repl[2] = {0, 0};
	if (texrepl.active())
		for (int i = 0; i < 2; i++)
			if (s.tmu[i].enabled && st.tmu_regs[i]) repl[i] = texrepl.texture(i, s.tmu[i], st.tmu_regs[i][kRegTextureMode], st.tmu_ram[i]);
	if (!m_be) return;
	const int page = page_of(st, st.draw_offset);
	if (page < 0) return;
	m_stats.triangles++;
	put_lfb(st);

	const uint32_t fbz = s.fbzmode;
	const int m = m_margin, sw = m_screen_w;
	const bool flip = (fbz >> 17) & 1;
	// the clip rectangle on the page (without clipping: the whole page); one over the whole picture reaches over the margins
	int x0 = -m, x1 = m_cols + m, y0 = 0, y1 = 512;
	if (fbz & 1) { x0 = s.clipleft; x1 = s.clipright; y0 = s.cliptop; y1 = s.clipbottom; }
	const bool whole = x0 <= 0 && x1 >= sw;
	if (m > 0 && whole) { x0 = -m; x1 = m_cols + m; }
	GpuVoodooBatch b;
	b.clip_x0 = std::clamp(x0 + m, 0, m_cols + 2 * m); b.clip_x1 = std::clamp(x1 + m, 0, m_cols + 2 * m);
	b.clip_y0 = std::clamp(y0, 0, 512); b.clip_y1 = std::clamp(y1, 0, 512);
	if (b.clip_x1 <= b.clip_x0 || b.clip_y1 <= b.clip_y0) return;
	const bool planes = (fbz >> 18) & 1, aux = (fbz >> 10) & 1;
	b.depth_func = (fbz & 16) ? int((fbz >> 5) & 7) : 7;
	b.depth_write = aux && !planes;
	b.alpha_write = aux && planes;
	b.rgb_write = (fbz >> 9) & 1;
	b.dst_alpha = planes;
	const uint32_t am = s.alphamode;
	b.blend = (am >> 4) & 1;
	if (b.blend)
	{
		b.src_rgb = int((am >> 8) & 15); b.dst_rgb = int((am >> 12) & 15);
		b.src_a = int((am >> 16) & 15); b.dst_a = int((am >> 20) & 15);
	}
	// the lookup rows first (writing one may draw the batch): the TMUs' lookups (formats 10-12 decode their 16 bits in the
	// shader) and the fog table where the fog reads it
	int lut[3] = {-1, -1, -1};
	for (int t = 0; t < 2; t++)
	{
		const uint32_t mode = st.tmu_regs[t] ? st.tmu_regs[t][kRegTextureMode] : 0, fmt = (mode >> 8) & 15;
		const uint32_t *ncc = st.tmu_regs[t] && (fmt & 7) == 1 ? st.tmu_regs[t] + kRegNccTable + 12 * ((mode >> 5) & 1) : nullptr;
		if (s.tmu[t].enabled && s.tmu[t].lookup && (fmt < 10 || fmt > 12)) lut[t] = lut_row(s.tmu[t].lookup, m_lut_last[t], ncc);
	}
	if ((s.fogmode & 1) && !((s.fogmode >> 5) & 1) && ((s.fogmode >> 3) & 3) == 0 && st.fogblend)
	{
		uint32_t fog[256] = {};
		for (int i = 0; i < 64; i++) fog[i] = uint32_t(st.fogblend[i]) | (uint32_t(st.fogdelta[i] & st.fogdelta_mask) << 8);
		lut[2] = lut_row(fog, m_lut_last[2]);
	}
	// widescreen: a flat triangle over the whole picture (a backdrop) reaches over the margins - its values are planes, so
	// they go on beyond the picture as they are; the HUD (below) moves out to the edges in the
	// outer thirds
	float vx[3] = {s.vx[0], s.vx[1], s.vx[2]};
	float svy[3] = {s.vy[0], s.vy[1], s.vy[2]};
	bool snapped = false;
	// A triangle with axis-parallel sides (half of a rectangle: a tile of a picture, a panel, a 2D screen) on the pixels
	// the Voodoo covers with it: MAME's round_coordinate of its sides, the pixels whose centres are inside. The same pixels
	// at 1x; above 1x the side lies on that pixel's edge, not a fraction before it. (The game lays tiles a fraction of a
	// pixel apart - California Speed's map, the selection screens: the Voodoo's 1x coverage closes the gap, a finer grid
	// showed it as a line.) Triangles of the 3D world share their corners and keep them as they are.
	{
		auto has_pair = [](const float *v) { return v[0] == v[1] || v[1] == v[2] || v[0] == v[2]; };
		// (2D only - drawn over everything: no depth test, or one that always passes. A triangle of the 3D world with such
		//  sides shares them with ones that have not: moved alone it left a gap beside them)
		const bool over_all = !(fbz & 16) || ((fbz >> 5) & 7) == 7;
		// CART Fury's rev counter is panels side by side whose common side leans with the needle (0.8 to 53 pixels between
		// top and bottom): of each panel one half has two parallel sides and the other only one, and rounding the one alone
		// opened their diagonal - fine lines across the counter (the user, 29 December 2026). Above 1x such a half goes
		// along. Not the small turning marks of the HUD (12 pixels at the most): they keep their places.
		auto large = [](const float *v) { return std::max({v[0], v[1], v[2]}) - std::min({v[0], v[1], v[2]}) >= 32.0f; };
		const bool leaning = m_fury_tiles && m_upscaled && !s.dwdx && !s.dwdy && (has_pair(vx) || has_pair(svy)) && (large(vx) || large(svy));
		if (over_all && ((has_pair(vx) && has_pair(svy)) || leaning))
		{
			snapped = true;
			auto round_coordinate = [](float v) { const float f = std::floor(v); return f + ((v - f) > 0.5f ? 1.0f : 0.0f); };
			for (int i = 0; i < 3; i++) { vx[i] = round_coordinate(vx[i]); svy[i] = round_coordinate(svy[i]); }
		}
		// CART Fury draws its 2D pictures with the depth test ("less"): a rectangle flat before the screen whose corners are
		// on whole pixels. Nothing to round, but its texture is to be read inside it as well: above 1x the first pixels lay
		// up to half a texel before the picture, and the repeating texture gave its other edge there - lines along the tiles
		// of the selection screens (the user, 29 December 2026).
		else if (m_fury_tiles && has_pair(vx) && has_pair(svy) && !s.dwdx && !s.dwdy && !s.dzdx && !s.dzdy)
		{
			bool whole_pixels = true;
			for (int i = 0; i < 3; i++) whole_pixels = whole_pixels && vx[i] == std::floor(vx[i]) && svy[i] == std::floor(svy[i]);
			for (const auto &u : s.tmu) whole_pixels = whole_pixels && (!u.enabled || (!u.dwdx && !u.dwdy));
			snapped = whole_pixels;
		}
	}
	int dx = 0;
	// (drawn over everything: no depth test, or one that always passes)
	const bool flat = !(fbz & 16) || ((fbz >> 5) & 7) == 7;
	// the HUD: California Speed draws it with the depth test on and "always" (its world with "less"); without the test it
	// draws the world's tyre tracks and dust on the road - those stay where they are (moved out they were dark wedges in
	// the margins)
	const bool hud = (fbz & 16) && ((fbz >> 5) & 7) == 7;
	// CART Fury: the world is drawn shifted (voodoo1_device::set_draw_shift), its sky and far scenery with the same test as
	// the HUD - what is shifted stays as it is, what is not is the HUD's or a menu's
	const bool world = m_shift_hud && (s.mark & 0x20);
	if (m > 0 && flat && !world)
	{
		const float lo = std::min({vx[0], vx[1], vx[2]}), hi = std::max({vx[0], vx[1], vx[2]});
		if (whole && lo <= 0.0f && hi >= float(sw))
			for (float &x : vx) x = x <= lo ? x - float(m) : x >= hi ? x + float(m) : x;
		else if (m_shift_hud)
		{
			// On the left the time, the place, the lap and the laps' times (x 14 on, a picture per letter: a line begins there and its
			// letters follow one another - words in the middle reach as far to the left as the lines do to the right) and the frame with the
			// cars around (14 to 96, 122 high), on the right the map (from 380 on), linked the place among the players below it (from
			// 414 on; the flags beside FINISH! come close: 28 wide, 47 high) and, at the bottom, the worn tyre with its word
			// (from 416 on, over 40 wide). The revs, the speed and the gear in the middle stay together, and so do the words that
			// slide in below them: their letters are larger than the frame's cars and smaller than the tyre.
			// (y from the bottom up, as the registers have it)
			const float low = std::min({svy[0], svy[1], svy[2]}), top = std::max({svy[0], svy[1], svy[2]}), w = hi - lo, h = top - low;
			if (hud && m_hud > 0.0f && m_hud_shown)
			{
				const int shift = int(std::lround(float(m) * m_hud));
				const bool line = w <= 3.0f || h <= 3.0f, small = w <= 14.0f && h <= 22.0f;
				bool text = false;
				if (lo >= 0.0f && low >= 180.0f && w <= 24.0f && h <= 24.0f)
				{
					text = lo <= 24.0f || (std::fabs(low - m_text_y) <= 12.0f && lo >= m_text_x - 30.0f && lo <= m_text_x + 24.0f);
					if (text) { m_text_x = hi; m_text_y = low; }
				}
				dx = text || (lo >= 0.0f && hi <= 100.0f && top <= 142.0f && (line || small || h >= 100.0f)) ? -shift
				   : (lo >= 380.0f && low >= 245.0f) || (lo >= 414.0f && low >= 180.0f && !(w >= 24.0f && w <= 34.0f && h >= 40.0f)) || (lo >= 410.0f && top <= 115.0f && w >= 40.0f) ? shift : 0;
			}
		}
		else if (hud && m_hud > 0.0f && m_hud_shown && hi - lo <= float(sw) / 3)
		{
			const float cx = 0.5f * (lo + hi);
			const int shift = int(std::lround(float(m) * m_hud));
			// (California Speed after the finish: the plates "YOUR TIME" and "BEST TIME" in the middle, x 97 to 417 on the
			// lines 112 to 227 from the top, come as a picture 256 wide and one of 64 from x 352 on, which went to the edge
			// alone - the last digits stood beside the plate (issue 31). The race's HUD lies above and below these lines.)
			auto line = [&](float y) { return flip ? float(st.yorigin + 1) - y : y; };
			const float y0 = line(svy[0]), y1 = line(svy[1]), y2 = line(svy[2]);
			const bool plate = m_result_shown && std::min({y0, y1, y2}) >= 100.0f && std::max({y0, y1, y2}) <= 240.0f;
			dx = plate ? 0 : cx < float(sw) / 3 ? -shift : cx > 2.0f * float(sw) / 3 ? shift : 0;
		}
	}
	// San Francisco Rush and The Rock (set_blit_hud): on the left the times at the top (x -20 to 108) and the frame with the
	// cars around (5 to 73), on the right the time left, the place, the map (x 377 to 505, The Rock 390 to 518) and, at the bottom, the gear (452 to 492). The
	// words in the middle are a picture per letter: they stay together, whatever third a letter lies in - the lower half
	// of both sides but for the frame and the gear is theirs. (y from the bottom up, as the registers have it)
	if (m > 0 && !flat && m_blit_hud && m_hud_shown && m_hud > 0.0f && s.dzdx == 0 && s.dzdy == 0)
	{
		auto on_pixels = [](const float *v) { return v[0] == std::floor(v[0]) && v[1] == std::floor(v[1]) && v[2] == std::floor(v[2]) && (v[0] == v[1] || v[1] == v[2] || v[0] == v[2]); };
		// (San Francisco Rush 2049, 640 x 480: its HUD's triangles are those in the plane of the screen, w 1 all over - pictures,
		// the map's lines, the frame; their corners lie between the pixels. On the left the times at the top (x 18 to 110) and
		// the frame with the cars (5 to 85), on the right the time left, the place, the map with the driver's name below (465
		// to 630) and the gear (565 to 615))
		const bool plane = m_cols == 640 && s.dwdx == 0 && s.dwdy == 0 && (s.startw >> 20) == 4096;
		if (m_cols == 640 ? plane : on_pixels(vx) && on_pixels(svy))
		{
			const float lo = std::min({vx[0], vx[1], vx[2]}), hi = std::max({vx[0], vx[1], vx[2]});
			const float low = std::min({svy[0], svy[1], svy[2]}), top = std::max({svy[0], svy[1], svy[2]});
			const int shift = int(std::lround(float(m) * m_hud));
			// (Rush 2049's left side also has the best times' owners behind the times, a line of small letters each from x 112
			// or 117 on, and in the Special Edition a second line of time and name under the first (from x 70, down to y 429);
			// the speed begins at x 282. The street's name at the bottom is a line from x 10 on, as long as it gets: its
			// letters are told from a word in the middle by following one another from there. "in SE gibts in Stage One Teile
			// von der linken HUD, die in 21:9 noch mittig sitzen", the user, 26 December 2026)
			// All of it wanders sideways with the car's lateral force, by a few pixels at rest and beyond the screen's left edge
			// in a hard corner: the limits on the left leave room for that (with the frame's own columns as the limit its
			// right line stayed in the middle of the picture in corners, 26 December 2026).
			const bool small = hi - lo <= 16.0f && top - low <= 18.0f;
			bool street = false;
			if (m_cols == 640 && low >= 8.0f && top <= 32.0f && hi - lo <= 24.0f && hi <= 545.0f)
			{
				street = (lo >= -32.0f && lo <= 17.0f) || (m_street_x > 0.0f && lo >= -32.0f && lo <= m_street_x + 24.0f);
				if (street) m_street_x = std::max(m_street_x, hi);
			}
			if (m_cols == 640)
				dx = street || (small && lo >= -32.0f && hi <= 280.0f && low >= 410.0f) || (lo >= -32.0f && hi <= 120.0f && low >= 440.0f) || (lo >= -32.0f && hi <= 104.0f && low >= 72.0f && top <= 408.0f) ? -shift
				   : hi <= 660.0f && ((lo >= 456.0f && low >= 196.0f) || (lo >= 550.0f && top <= 92.0f)) ? shift : 0;
			else
				// (The first track's map reaches further down than the others': its start straight is a picture 8 wide on the
				// lines 105 to 169 at x 465, the cars' marks on it 7 wide - below 160 they stayed behind, "in Track 1 haengt
				// mitten im Bild ein Stueck der Map", the user, 25 December 2026. Things that narrow in the map's columns go
				// with it from line 100 up; the words' letters are wider and lie lower.)
				dx = (lo >= -32.0f && hi <= 110.0f && low >= 315.0f) || (lo >= 5.0f && hi <= 73.0f && low >= 63.0f) ? -shift
				   : hi <= 530.0f && ((lo >= 372.0f && low >= 160.0f) || (lo >= 440.0f && top <= 75.0f) || (lo >= 440.0f && hi - lo <= 8.0f && low >= 100.0f)) ? shift : 0;
		}
	}
	// The woman with the flag at the start: one picture of 160 x 160 on the lines 113 to 273, without the depth test. The
	// game puts her down just outside the 4:3 screen (x 525), slides her in to 313 and out again - with margins she popped
	// up and vanished in the middle of them. Moved out by a margin she comes from the wide picture's edge and stands in it as
	// in the 4:3 one. In she comes by 4 pixels a frame, out by 16 every fourth frame: with a picture every frame that is
	// spread over the four.
	if (m_hud_shown && !(fbz & 16) && snapped)
	{
		const float lo = std::min({vx[0], vx[1], vx[2]}), hi = std::max({vx[0], vx[1], vx[2]});
		if (hi - lo == 160.0f && std::min({svy[0], svy[1], svy[2]}) == 113.0f && std::max({svy[0], svy[1], svy[2]}) == 273.0f)
		{
			if (!m_slide_now)
			{
				const float behind = lo - m_slide_shown;
				if (m_smooth_slide && m_slide_before && behind > 0.0f && behind < 64.0f) m_slide_shown += std::min(behind, std::max(4.0f, std::round(behind / 4.0f)));
				else m_slide_shown = lo;
				m_slide_now = true;
			}
			dx = m + int(std::lround(m_slide_shown - lo));
		}
	}
	float vy[3];
	for (int i = 0; i < 3; i++) vy[i] = flip ? float(st.yorigin + 1) - svy[i] : svy[i];
	// (what of this picture lies in the margins, where the game drew it - the HUD moved out says nothing: see latch. Not any
	// triangle that reaches over the edge: the track selection's tiles do, by a pixel)
	if (m > 0 && page >= 0 && page < 4)
	{
		const double area = 0.5 * std::fabs(double(vx[1] - vx[0]) * double(svy[2] - svy[0]) - double(svy[1] - svy[0]) * double(vx[2] - vx[0]));
		const double beside = (b.clip_x0 < m || b.clip_x1 > m_cols + m) ? s_area_left(vx, area, 0.0) + area - s_area_left(vx, area, double(m_cols)) : 0.0;
		m_screen_area += area - beside;
		m_margin_area += beside;
		if (beside > 0 && m_margin_area >= margin_limit()) m_margin_drawn[page] = true;
	}

	// a blended triangle reads the page under it (the shader blends): one over a pixel of the batch's starts a new batch,
	// which reads the page as the ones before left it. A solid one reads nothing, and is a triangle without the blend.
	const bool is_solid = b.blend && solid(st, s, lut);
	if (b.blend)
	{
		int box[4];
		const float off = float(m + dx);
		box[0] = std::max(b.clip_x0, int(std::floor(std::min({vx[0], vx[1], vx[2]}) + off)) - 1);
		box[2] = std::min(b.clip_x1, int(std::ceil(std::max({vx[0], vx[1], vx[2]}) + off)) + 1);
		box[1] = std::max(b.clip_y0, int(std::floor(std::min({vy[0], vy[1], vy[2]}))) - 1);
		box[3] = std::min(b.clip_y1, int(std::ceil(std::max({vy[0], vy[1], vy[2]}))) + 1);
		if (box[2] <= box[0] || box[3] <= box[1]) return;
		// (Smooth colours, "alpha, one minus alpha", no alpha planes: the card's own blend gives the shader's colour but
		// for its rounding - one or two steps of 255 in a race's picture, seldom more, 7 at most measured - and it takes the triangles one after the other by itself. With the dithered RGB565 of the Voodoo
		// the shader has to do it.)
		b.mix = !is_solid && m_smooth && b.src_rgb == 1 && b.dst_rgb == 5 && !b.alpha_write;   // (fbzMode's dither subtraction is not done with smooth colours)
		if (is_solid || b.mix) { b.blend = false; b.src_rgb = b.src_a = 4; b.dst_rgb = b.dst_a = 0; }
	}
	// (the batch's own triangles: one over a pixel of another - not a quad's other half, beside it)
	float corners[6];
	for (int i = 0; i < 3; i++) { corners[2 * i] = vx[i] + float(m + dx); corners[2 * i + 1] = vy[i]; }
	float cb[4] = {corners[0], corners[1], -corners[0], -corners[1]};   // (the box round them: x0, y0, -x1, -y1)
	for (int i = 1; i < 3; i++)
	{
		cb[0] = std::min(cb[0], corners[2 * i]); cb[1] = std::min(cb[1], corners[2 * i + 1]);
		cb[2] = std::min(cb[2], -corners[2 * i]); cb[3] = std::min(cb[3], -corners[2 * i + 1]);
	}
	// (triangles with and without the blend share a batch: which factors the shader takes is in each triangle's words)
	const bool mix = b.mix;
	bool joins = page == m_page && !m_tris.empty() && m_tris.size() / kTriWords < kMaxTris;
	if (joins)
	{
		GpuVoodooBatch c = b;
		if (!b.blend || !m_batch.blend) { c.blend = m_batch.blend; c.src_rgb = m_batch.src_rgb; c.dst_rgb = m_batch.dst_rgb; c.src_a = m_batch.src_a; c.dst_a = m_batch.dst_a; }
		joins = c == m_batch && !(b.blend && over_batch(corners, cb));
	}
	if (!joins)
	{
		flush();
		m_page = page;
		m_batch = b;
	}
	else
	{
		if (b.blend && !m_batch.blend) { b.mix = m_batch.mix; m_batch = b; }
		m_batch.mix |= mix;
	}
	for (int r : lut)
		if (r >= 0) m_lut_used[r] = true;
	if (m_boxes.size() % 64 == 0) m_box_groups.insert(m_box_groups.end(), cb, cb + 4);
	else
		for (int i = 0; i < 4; i++) { float &q = m_box_groups[m_box_groups.size() - 4 + size_t(i)]; q = std::min(q, cb[i]); }
	m_corners.insert(m_corners.end(), corners, corners + 6);
	m_boxes.insert(m_boxes.end(), cb, cb + 4);

	const size_t at = m_tris.size();
	m_tris.resize(at + kTriWords, 0);
	uint32_t *w = &m_tris[at];   // (texture() below appends to m_tex only)
	for (int i = 0; i < 3; i++)
	{
		w[kVerts + 2 * i] = fbits(vx[i] + float(m + dx));
		w[kVerts + 2 * i + 1] = fbits(vy[i]);
	}
	w[kOriginX] = uint32_t((s.ax >> 4) + m + dx);
	w[kOriginY] = uint32_t(s.ay >> 4);
	const int32_t col[12] = {s.startr, s.startg, s.startb, s.starta, s.drdx, s.dgdx, s.dbdx, s.dadx, s.drdy, s.dgdy, s.dbdy, s.dady};
	for (int i = 0; i < 12; i++) w[kColor + i] = uint32_t(col[i]);
	w[kZ] = uint32_t(s.startz); w[kZ + 1] = uint32_t(s.dzdx); w[kZ + 2] = uint32_t(s.dzdy);
	constexpr double k32 = 1.0 / 4294967296.0;
	// (the FBI's W is a .16 value: the rasterizer iterates it shifted up to 16.32)
	constexpr double k16 = 1.0 / 65536.0;
	w[kW] = fbits(float(double(s.startw) * k16)); w[kW + 1] = fbits(float(double(s.dwdx) * k16)); w[kW + 2] = fbits(float(double(s.dwdy) * k16));
	for (int t = 0; t < 2; t++)
	{
		const voodoo_triangle_setup::tmu_setup &u = s.tmu[t];
		if (!u.enabled) continue;
		const int64_t v[9] = {u.starts, u.startt, u.startw, u.dsdx, u.dtdx, u.dwdx, u.dsdy, u.dtdy, u.dwdy};
		for (int i = 0; i < 9; i++) w[kTmu + 9 * t + i] = fbits(float(double(v[i]) * k32));
		if (m_upscaled)
		{
			const double x[3] = {u.exact_startw, u.exact_dwdx, u.exact_dwdy};
			for (int i = 0; i < 3; i++) w[kTmu + 9 * t + 2 + 3 * i] = fbits(float(x[i] * k32));
		}
		w[kLodBase + t] = uint32_t(compute_lodbase(u.dsdx, u.dsdy, u.dtdx, u.dtdy));
		w[kTex + t] = texture(st, s, t, repl[t], lut[t]);
	}
	w[kColor0] = s.color0; w[kColor1] = s.color1; w[kChromaKey] = s.chromakey; w[kChromaRange] = s.chromarange;
	w[kFogColor] = s.fogcolor; w[kZaColor] = s.zacolor; w[kAlphaRef] = s.alpharef & 0xffffu;
	// The depth no pixel of the triangle is nearer than (kVoodooFrag computes each pixel's depth itself, so the card
	// could not drop a hidden pixel before the shader ran - the whole Voodoo pipeline for nothing; with this floor as
	// the triangle's own depth and the shader's promise to write no smaller one, it can). From the planes at the
	// corners, a pixel and a half of slope and two steps of depth to spare; 0 (no help, never wrong) where the depth is
	// not monotonic over the plane: W outside the 4.12 float's range, Z without the clamp.
	{
		const double ox = double(s.ax >> 4), oy = double(s.ay >> 4);
		int floor_d = 0;
		if (fbz & 8)
		{
			const double a = double(float(double(s.startw) * k16)), ddx = double(float(double(s.dwdx) * k16)), ddy = double(float(double(s.dwdy) * k16));
			double lo = 1e300, hi = -1e300;
			for (int i = 0; i < 3; i++)
			{
				const double v = a + (double(vx[i]) - ox) * ddx + (double(svy[i]) - oy) * ddy;
				lo = std::min(lo, v); hi = std::max(hi, v);
			}
			const double slack = 1.5 * (std::fabs(ddx) + std::fabs(ddy)) + std::fabs(hi) * 1e-5;
			lo -= slack; hi += slack;
			if (lo >= 1.0 && hi < 65536.0)
			{
				int ex;
				const double mant = std::frexp(hi, &ex);   // (compute_wfloat, as the shader's wfloat: falls as W rises)
				floor_d = (((16 - ex) << 12) | (int(mant * 8192.0) ^ 0x1fff)) + 1;
			}
		}
		else if (s.fbzcp & (1u << 28))
		{
			double lo = 1e300;
			for (int i = 0; i < 3; i++)
				lo = std::min(lo, double(s.startz) + (double(vx[i]) - ox) * double(s.dzdx) + (double(svy[i]) - oy) * double(s.dzdy));
			lo -= 1.5 * (std::fabs(double(s.dzdx)) + std::fabs(double(s.dzdy))) + 2.0;
			floor_d = int(std::clamp(std::floor(lo / 4096.0), 0.0, 65535.0));
		}
		if (floor_d > 0 && (fbz & (1u << 16))) floor_d = std::clamp(floor_d + int(int16_t(s.zacolor & 0xffff)), 0, 0xffff);
		w[kAlphaRef] |= uint32_t(std::clamp(floor_d - 2, 0, 0xffff)) << 16;
	}
	w[kFbzColorPath] = s.fbzcp; w[kFbzMode] = fbz; w[kAlphaMode] = am; w[kFogMode] = s.fogmode;
	w[kYOrigin] = uint32_t(st.yorigin);
	w[kFogRow] = uint32_t(std::max(lut[2], 0));
	w[kStipple] = s.stipple;
	w[kFlags] = (m_smooth ? 1u : 0u) | uint32_t(s.mark & 31) << 22 | (is_solid ? 1u << 27 : 0u) | (mix ? 1u << 28 : 0u);
	// a snapped rectangle's values are taken inside the pixels the Voodoo covers with it: above 1x the places between its
	// last pixel's and the edge went up to a texel past what the Voodoo shows (the other edge of a repeating picture)
	if (snapped)
	{
		const int cx0 = int(std::min({vx[0], vx[1], vx[2]})) + m + dx, cx1 = int(std::max({vx[0], vx[1], vx[2]})) + m + dx;
		const int cy0 = int(std::min({svy[0], svy[1], svy[2]})), cy1 = int(std::max({svy[0], svy[1], svy[2]}));
		if (cx0 >= 0 && cx1 < 65536 && cy0 >= 0 && cy1 < 1024 && cx1 > cx0 && cy1 > cy0)
		{
			w[kFlags] |= 2u | (uint32_t(cy0) << 2) | (uint32_t(cy1) << 12);
			w[kClampX] = uint32_t(cx0) | (uint32_t(cx1) << 16);
		}
	}
	// A cut-out picture (chroma key: trees, signs) that goes up to two texels past its texture's edge: a kind of tree in
	// California Speed's Santa Cruz has its top corners 1.3 texels above the picture, and the repeating texture showed the
	// foot of the trunk there, a line over the tree. Above 1x the shader keeps such a picture inside its texture (bits 2
	// and 3: s, t; the repeat the picture lies in: word 63). At 1x it is the Voodoo's.
	else if ((fbz & 2) && s.tmu[0].enabled && st.tmu_regs[0])
	{
		const voodoo_triangle_setup::tmu_setup &u = s.tmu[0];
		const uint32_t mode = st.tmu_regs[0][kRegTextureMode];
		const double ox = double(s.ax >> 4) + 0.5, oy = double(s.ay >> 4) + 0.5;
		const double start[2] = {double(u.starts), double(u.startt)}, ddx[2] = {double(u.dsdx), double(u.dtdx)}, ddy[2] = {double(u.dsdy), double(u.dtdy)};
		const int size[2] = {u.wmask + 1, u.hmask + 1};
		for (int c = 0; c < 2; c++)
		{
			if (mode & (0x40u << c)) continue;   // (the Voodoo's own clamp)
			double lo = 1e300, hi = -1e300;
			for (int i = 0; i < 3; i++)
			{
				const double px = double(s.vx[i]) - ox, py = double(s.vy[i]) - oy;
				const double q = (mode & 1) ? double(u.startw) + px * double(u.dwdx) + py * double(u.dwdy) : 4294967296.0;
				const double v = q > 0 ? (start[c] + px * ddx[c] + py * ddy[c]) / q : 1e300;
				lo = std::min(lo, v); hi = std::max(hi, v);
			}
			const double n = double(size[c]), rep = std::floor((lo + hi) / 2 / n), out = std::max(rep * n - lo, hi - (rep + 1) * n);
			if (!(out > 0.25 && out <= 2.0) || std::fabs(rep) > 16000.0) continue;
			w[kFlags] |= 4u << c;
			w[kClampX] |= (uint32_t(int(rep)) & 0xffffu) << (16 * c);
		}
	}
}

void VoodooGpu::fastfill(const voodoo_draw_state &st, uint32_t fbzmode, uint16_t clipleft, uint16_t clipright, uint16_t cliptop, uint16_t clipbottom,
                         uint32_t color1, uint32_t zacolor)
{
	const int page = page_of(st, st.draw_offset);
	if (page < 0) return;
	const bool rgb = (fbzmode >> 9) & 1, aux = (fbzmode >> 10) & 1, planes = (fbzmode >> 18) & 1;
	if (!rgb && !aux) return;
	// the rows: the clip rectangle's y, through the y origin
	int r0 = cliptop, r1 = clipbottom;
	if ((fbzmode >> 17) & 1) { r0 = st.yorigin - int(clipbottom) + 1; r1 = st.yorigin - int(cliptop) + 1; }
	if (!m_be) return;
	const SinkTime timed(m_timing, m_stats.sink_ms);
	put_lfb(st);
	m_stats.fills++;
	flush();
	const int m = m_margin;
	int x0 = clipleft, x1 = clipright;
	if (m > 0 && x0 <= 0 && x1 >= m_screen_w) { x0 = -m; x1 = m_cols + m; if (page < 4 && rgb) m_margin_drawn[page] = false; }   // (a new picture: see latch)
	const int what = (rgb ? 1 : 0) | (aux && planes ? 2 : 0) | (aux && !planes ? 4 : 0);
	m_be->voodoo_clear(page, x0 + m, std::clamp(r0, 0, 512), x1 + m, std::clamp(r1, 0, 512), what, (color1 & 0xffffff) | ((zacolor & 0xff) << 24), zacolor & 0xffff);
}

void VoodooGpu::lfb_write(const voodoo_draw_state &st, uint32_t offset, uint32_t data, uint32_t mem_mask)
{
	(void)data;
	const uint32_t lfbmode = st.fbi_regs[kRegLfbMode], fbz = st.fbi_regs[kRegFbzMode];
	const uint32_t fmt = lfbmode & 15;
	if (fmt == 15 || fmt == 3 || (fmt >= 6 && fmt <= 11)) return;   // (depth only, or a format the Voodoo 1 does not write)
	const uint32_t sel = (lfbmode >> 4) & 3;
	const int buf = sel == 0 ? st.frontbuf : sel == 1 ? st.backbuf : -1;
	if (!st.shared_ram && (buf < 0 || buf > 2)) return;
	const int page = st.shared_ram ? page_of(st, st.draw_offset) : page_of(st, st.rgb_offset[buf]);   // (Banshee: always the buffer drawn to)
	if (page < 0) return;
	// the pixels the dword holds (internal_lfb_w): two of 16 bits, or one; which halves are written, after the swaps
	if ((lfbmode >> 12) & 1) mem_mask = (mem_mask >> 24) | ((mem_mask >> 8) & 0xff00) | ((mem_mask << 8) & 0xff0000) | (mem_mask << 24);
	if ((lfbmode >> 11) & 1) mem_mask = (mem_mask << 16) | (mem_mask >> 16);
	const bool two = fmt <= 2;
	if (two) offset <<= 1;
	uint32_t xbits = 10;
	while ((1u << xbits) < st.lfb_rowpixels && xbits < 14) xbits++;
	while ((1u << xbits) > st.lfb_rowpixels && xbits > 0) xbits--;
	const uint32_t x = offset & ((1u << xbits) - 1), y = (offset >> xbits) & 0x3ff;
	const bool flip = ((lfbmode >> 8) & 1) ? ((fbz >> 17) & 1) : ((lfbmode >> 13) & 1);
	const int row = flip ? st.yorigin - int(y) : int(y);
	if (row < 0 || row >= 1024) return;
	if (!m_be || row >= 512) return;
	Lfb &l = m_lfb[page];
	if (l.mask.empty()) l.mask.assign(size_t(kLfbW) * 512, 0);
	for (int i = 0; i < (two ? 2 : 1); i++)
	{
		if (two && !(mem_mask & (i ? 0xffff0000u : 0xffffu))) continue;
		const int px = int(x) + i;
		if (px >= kLfbW) continue;
		l.mask[size_t(row) * kLfbW + px] = 1;
		l.x1 = std::max(l.x1, px + 1);
		l.y1 = std::max(l.y1, row + 1);
		l.any = true;
		m_stats.lfb_pixels++;
	}
}

void VoodooGpu::texture_write(const voodoo_draw_state &, int, uint32_t, uint32_t)
{
	// what was collected is drawn with the memory as it was
	if (!m_tex_dirty) flush();
	m_tex_dirty = true;
}

void VoodooGpu::texture_written(int tmu, uint32_t byte_offset, uint32_t bytes)
{
	std::vector<uint8_t> &w = m_row_written[tmu & 1];
	for (uint32_t r = byte_offset >> 12, e = (byte_offset + bytes - 1) >> 12; r <= e; r++)
	{
		if (r >= w.size()) w.resize(r + 1, 0);
		w[r] = 1;
	}
}

// Banshee, Voodoo 3: bytes of the one memory were written. Textures (as texture_write and texture_written), and pixels where
// they lie in a colour buffer the game has drawn to or shown.
void VoodooGpu::fb_written(const voodoo_draw_state &st, uint32_t byte_offset, uint32_t bytes)
{
	if (!m_tex_dirty) flush();
	m_tex_dirty = true;
	texture_written(0, byte_offset, bytes);
	if (!m_be || !st.rowpixels || !bytes) return;
	for (int page = 0; page < 3; page++)
	{
		const uint32_t base = m_page_addr[page], size = st.rowpixels * 2 * 512;
		if (base == ~0u || byte_offset + bytes <= base || byte_offset >= base + size) continue;
		Lfb &l = m_lfb[page];
		if (l.mask.empty()) l.mask.assign(size_t(kLfbW) * 512, 0);
		for (uint32_t a = std::max(byte_offset, base) & ~1u, e = std::min(byte_offset + bytes, base + size); a < e; a += 2)
		{
			const uint32_t px = (a - base) / 2;
			const int row = int(px / st.rowpixels), col = int(px % st.rowpixels);
			if (col >= kLfbW || col >= m_cols) continue;
			l.mask[size_t(row) * kLfbW + col] = 1;
			l.x1 = std::max(l.x1, col + 1);
			l.y1 = std::max(l.y1, row + 1);
			l.any = true;
			m_stats.lfb_pixels++;
		}
	}
}

// The pixels the CPU wrote since the last drawing, from the frame buffer as they are now (the LFB write itself is told before
// it is made; the pixel pipeline may have changed them), put on their pages: in the order the game drew, so a triangle
// drawn later covers them as on the Voodoo.
void VoodooGpu::put_lfb(const voodoo_draw_state &st)
{
	for (int page = 0; page < 3; page++)
	{
		Lfb &l = m_lfb[page];
		if (!l.any) continue;
		flush();
		const uint32_t base = page_base(st, page);
		// San Francisco Rush writes the track's number beside the map's start line this way, 7 x 7 pixels: it goes to the edge
		// with the map (triangle(): the columns from 372 on, down to line 160 from the bottom). Told by where a word begins
		// (gaps of up to 12 pixels), so that a line of text in the middle stays whole. "sfrush hat ne Drei einfach im Screen, die
		// gehoert irgendwo anders hin", the user, 26 December 2026.
		const int shift = m_blit_hud && m_hud_shown && m_cols == 512 && m_hud > 0.0f ? int(std::lround(float(m_margin) * m_hud)) : 0;
		const int w = std::min(l.x1 + shift, kLfbW), h = l.y1;
		m_ovl.assign(size_t(w) * h, 0);
		for (int y = 0; y < h; y++)
			for (int x = 0, word = -1, last = -1; x < l.x1; x++)
			{
				uint8_t &m = l.mask[size_t(y) * kLfbW + x];
				if (!m) continue;
				m = 0;
				if (word < 0 || x - last > 12) word = x;
				last = x;
				const int to = shift && word >= 372 && y <= st.yorigin - 160 ? x + shift : x;
				if (to >= w) continue;
				uint16_t v;
				std::memcpy(&v, st.fbram + ((base + (uint32_t(y) * st.rowpixels + uint32_t(x)) * 2) & st.fbmask), 2);
				const uint32_t r = v >> 11, g = (v >> 5) & 63, b = v & 31;
				m_ovl[size_t(y) * w + to] = 0xff000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
			}
		for (int x = 0; x < w; x += 512)   // (the backend's blit takes 512 columns)
			m_be->voodoo_blit(page, m_ovl.data() + x, w, std::min(512, w - x), h, x);
		if (l.x1 >= m_cols * 7 / 8 && h >= m_cols * 5 / 8) m_margin_drawn[page] = false;   // (a 2D picture over the screen: see latch)
		l.any = false;
		l.x1 = l.y1 = 0;
	}
}

// A picture is done. One whose triangles cover the 4:3 screen and leave the margins alone is a 2D one (see latch): the
// screens after a race - continue, the records, the track selection - are drawn from tiles without a fill before them.
void VoodooGpu::swap(const voodoo_draw_state &st)
{
	const int page = page_of(st, st.rgb_offset[st.frontbuf]);
	if (page >= 0 && page < 4 && m_margin_area < margin_limit() && m_screen_area >= 0.9 * m_cols * (m_cols * 3 / 4)) m_margin_drawn[page] = false;
	m_screen_area = m_margin_area = 0;
	m_slide_before = m_slide_now;
	m_slide_now = false;
	m_street_x = 0;
}

void VoodooGpu::latch(voodoo1_device &v, int vis_w, int vis_h)
{
	const SinkTime timed(m_timing, m_stats.sink_ms);
	texrepl.frame_end();
	if (vis_w > 0) m_screen_w = vis_w;
	if (!m_be) return;
	voodoo_draw_state st;
	v.draw_state(st);
	flush();
	const int page = page_of(st, st.rgb_offset[st.frontbuf]);   // (Banshee: a buffer not seen before gets its page here)
	put_lfb(st);
	if (page < 0) return;
	// A 4:3 picture has black margins (the user, 18 Dec 2026: "die Ränder links und rechts müssen schwarz bei 4:3
	// bildern"). The game's 2D pictures - the title, the high scores, the logos - cover the 4:3 screen and are written
	// by the CPU (LFB) or drawn from tiles (swap), so the margins kept the last 3D picture's sides or the grey of the
	// game's fill, which the widescreen stretches over the whole width. A page whose picture - since its last
	// fill over the whole width or its last 2D picture over the screen - does not fill the margins gets them black when it is shown,
	// after the gamma table (whose black is this game's dark grey, 28).
	const int black = (page < 4 && m_margin > 0 && !m_margin_drawn[page]) ? m_margin : 0;
	// the gamma table (voodoo_1_device::update: the 8-bit channel between two of the 33 entries), black while blanked
	uint32_t gamma[256] = {};
	if (st.clut_entries == 256 || !st.clut)
		for (int c = 0; c < 256; c++) gamma[c] = st.clut ? 0xff000000u | (st.clut[c] & 0xffffff) : 0xff000000u | uint32_t(c) * 0x010101u;   // (Banshee: an entry a value; none: as drawn)
	else if (!((st.fbi_regs[kRegFbiInit1] >> 12) & 1))
		for (int c = 0; c < 256; c++)
		{
			const uint32_t lo = st.clut[c >> 3], hi = st.clut[(c >> 3) + 1], f = uint32_t(c & 7);
			uint32_t v = 0xff000000u;
			for (int sh = 0; sh < 24; sh += 8) v |= ((((lo >> sh) & 255) * (8 - f) + ((hi >> sh) & 255) * f) >> 3) << sh;
			gamma[c] = v;
		}
	if (!m_gamma_sent || std::memcmp(gamma, m_gamma, sizeof(gamma)) != 0)
	{
		std::memcpy(m_gamma, gamma, sizeof(gamma));
		m_gamma_sent = true;
		m_be->voodoo_lut(kGammaRow, gamma);
	}
	m_be->voodoo_latch(page, std::clamp(vis_h, 1, 512), kGammaRow, black);
}

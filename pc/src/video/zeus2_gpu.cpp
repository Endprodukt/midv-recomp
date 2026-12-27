// Cruis'n Exotica's Zeus 2 on the GPU (zeus2_gpu.h)
#include "zeus2_gpu.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr uint32_t kWaveWords = 1024 * 2048 * 2;   // waveram 0: 1024 x 2048 64-bit words
constexpr size_t kMaxVerts = 3 * 8192;
}

void Zeus2Gpu::attach(IVideoBackend *be)
{
	m_be = be && be->zeus_supported() ? be : nullptr;
	m_tris.clear();
	m_page = -1;
	m_dirty_lo = 0;
	m_dirty_hi = kWaveWords;
	m_pal_version = ~0u;
	m_pal_row = -1;
	texrepl.forget();   // (waveram may have changed while nothing was told)
}

// The page for a frame-buffer row: the board keeps its two pictures one above the other (crusnexo: rows 0 and 400); each
// gets a page of the backend, by the row it starts at
int Zeus2Gpu::page_for(uint32_t row, uint32_t &local)
{
	// A 512-row GPU allocation is taller than a 400-row Exotica picture.
	// Never treat the second picture as the bottom 112 rows of the first.
	if (row < 800)
	{
		local = row % 400;
		return int(row / 400);
	}
	int best = -1;
	for (int p = 0; p < 2; p++)
		if (m_base[p] != ~0u && row >= m_base[p] && row < m_base[p] + 512 && (best < 0 || m_base[p] > m_base[best])) best = p;
	if (best >= 0) { local = row - m_base[best]; return best; }
	const int p = m_base[0] == ~0u ? 0 : m_base[1] == ~0u ? 1 : m_next_page;
	m_next_page = p ^ 1;
	m_base[p] = row;
	local = 0;
	return p;
}

void Zeus2Gpu::flush()
{
	if (!m_be || m_tris.empty()) { m_tris.clear(); return; }
	if (m_dirty_hi > m_dirty_lo)
	{
		m_be->zeus_waveram(m_wave, m_dirty_lo, m_dirty_hi - m_dirty_lo);
		m_dirty_lo = m_dirty_hi = 0;
	}
	m_be->zeus_draw(m_page, m_batch, m_tris.data(), int(m_tris.size()));
	m_tris.clear();
}

void Zeus2Gpu::poly(zeus2_device &z, const zeus2_poly_extra_data &e, const zeus2_gpu_vertex *v, int n)
{
	if (!m_be)
	{
		// (no backend: the texture export alone - the headless tool's EXPORT)
		uint32_t rows;
		if (n >= 3 && texrepl.active()) texrepl.polygon(z, e, v, n, rows);
		return;
	}
	if (n < 3) return;
	m_wave = z.waveram0();
	if (m_dirty_hi > m_dirty_lo && m_tris.empty())
	{
		m_be->zeus_waveram(m_wave, m_dirty_lo, m_dirty_hi - m_dirty_lo);
		m_dirty_lo = m_dirty_hi = 0;
	}

	// where the render window lies: its first row is the page's (or a row in it), its first column the page's margin on
	const uint32_t row = e.frame_base >> e.frame_shift, col0 = e.frame_base & ((1u << e.frame_shift) - 1);
	uint32_t local = 0;
	const int page = page_for(row, local);
	const int m = m_margin;
	const zeus2c::rectangle &c = z.zeus_cliprect;
	GpuZeusBatch b;
	b.depth_test = e.depth_test_enable;
	b.depth_write = e.depth_write_enable && e.fmt != 3;   // (direct colour writes the colour only)
	b.clip_x0 = std::max(0, int(col0) + c.min_x);
	b.clip_x1 = std::min(int(col0) + c.max_x + 2 * m, 511 + 2 * m);
	b.clip_y0 = std::max(0, int(local) + c.min_y);
	b.clip_y1 = std::min(int(local) + c.max_y, 511);
	if (b.clip_x1 < b.clip_x0 || b.clip_y1 < b.clip_y0) return;
	if (page != m_page || b.depth_test != m_batch.depth_test || b.depth_write != m_batch.depth_write || b.clip_x0 != m_batch.clip_x0 ||
	    b.clip_x1 != m_batch.clip_x1 || b.clip_y0 != m_batch.clip_y0 || b.clip_y1 != m_batch.clip_y1 || m_tris.size() + 3 * 8 > kMaxVerts)
	{
		flush();
		m_page = page;
		m_batch = b;
	}

	// the palette as it is now, in a row of its own when it changed (the rows are used round; a pass over row 0 again
	// first draws what may still use the old one)
	if (z.m_pal_version != m_pal_version)
	{
		m_pal_row = (m_pal_row + 1) % IVideoBackend::kZeusPalRows;
		if (m_pal_row == 0) flush();
		m_be->zeus_palette(m_pal_row, z.m_pal_table);
		m_pal_version = z.m_pal_version;
	}

	// the HUD to the screen edges (as src/video/zeus2.cpp does for the CPU's wide picture): during a race the 2D polygons,
	// drawn without the depth test or at depth 0, move with the margin when they lie in the outer thirds
	float dx = 0.0f;
	if (m > 0 && z.m_hud_shown && e.hud_candidate(v, n) && e.car_label(v, n)) dx = z.m_label_dx;
	else if (m > 0 && m_hud > 0 && z.m_hud_shown)
	{
		if (e.hud_candidate(v, n))
		{
			float lo = 1e9f, hi = -1e9f;
			for (int i = 0; i < n; i++) { lo = std::min(lo, v[i].x); hi = std::max(hi, v[i].x); }
			const float w = float(c.width()), cx = 0.5f * (lo + hi) - float(c.min_x);
			const float shift = float(m) * m_hud;
			dx = (hi - lo > w / 3) ? 0.0f : cx < w / 3 ? -shift : cx > 2 * w / 3 ? shift : 0.0f;
		}
	}

	// (a polygon over the whole render window: over the margins too, zeus2_widen_whole)
	zeus2_gpu_vertex wv[16];
	if (m > 0 && n <= 16)
	{
		std::copy(v, v + n, wv);
		if (zeus2_widen_whole(wv, n, c, float(m), e.hud_candidate(v, n))) v = wv;
	}

	GpuZeusVert g{};
	g.texbase = uint32_t(e.texbase - z.waveram0());
	g.tex = uint32_t(e.fmt) | (uint32_t(e.texwidth & 0xfff) << 8) | (uint32_t(e.transcolor & 0x1ff) << 20);
	g.pal = uint32_t(m_pal_row);
	const uint32_t sc = e.solidcolor;
	g.solid = ((sc & 0x7c00) << 9) | ((sc & 0x3e0) << 6) | ((sc & 0x1f) << 3);
	g.alpha = (e.srcAlpha & 0xffff) | ((e.dstAlpha & 0xffff) << 16);
	g.flags = (e.solid_enable ? 1u : 0u) | (e.blend_enable ? 2u : 0u) | (e.depth_clear_enable ? 4u : 0u) | (e.depth_min_enable ? 8u : 0u);
	g.zmin = e.zbuf_min;
	if (texrepl.active()) g.repl = texrepl.polygon(z, e, v, n, g.rows);
	// a modern car shadow, soft at its edges (zeus2_device::m_shadow_soft, in arcade pixels): the radius in texels, from
	// the polygon's area on the screen and in the texture, and the texels it shows (u in repl, v in rows: first | last << 16;
	// the shader takes no replacement picture for it)
	if (e.ucode_src == 0x1ba && z.m_shadow_mode == 1 && z.m_shadow_soft > 0.0f && e.blend_enable && e.fmt <= 1)
	{
		double axy = 0.0, auv = 0.0, u0 = 1e9, u1 = -1e9, v0 = 1e9, v1 = -1e9;
		for (int i = 0, j = n - 1; i < n; j = i++)
		{
			axy += double(v[j].x) * v[i].y - double(v[i].x) * v[j].y;
			const double ui = v[i].p[1] / v[i].p[3] / 256.0, vi = v[i].p[2] / v[i].p[3] / 256.0;
			const double uj = v[j].p[1] / v[j].p[3] / 256.0, vj = v[j].p[2] / v[j].p[3] / 256.0;
			auv += uj * vi - ui * vj;
			u0 = std::min(u0, ui); u1 = std::max(u1, ui); v0 = std::min(v0, vi); v1 = std::max(v1, vi);
		}
		if (std::fabs(axy) > 1e-3 && u0 >= 0.0 && v0 >= 0.0 && u1 < 65536.0 && v1 < 65536.0)
		{
			const double r = double(z.m_shadow_soft) * std::sqrt(std::fabs(auv / axy));
			g.flags |= 16u | (uint32_t(std::clamp(r * 16.0, 1.0, 65535.0)) << 8);
			g.repl = uint32_t(u0) | uint32_t(std::ceil(u1)) << 16;
			g.rows = uint32_t(v0) | uint32_t(std::ceil(v1)) << 16;
		}
	}
	auto corner = [&](const zeus2_gpu_vertex &p) {
		GpuZeusVert q = g;
		q.x = p.x + float(col0 + m) + dx;
		q.y = p.y + float(local);
		q.z = e.depth_min_enable ? p.p[0] : p.p[0] + float(e.zbuf_min);   // (zeus2_device::m_depth_bias)
		q.upz = p.p[1]; q.vpz = p.p[2]; q.ooz = p.p[3]; q.lpz = p.p[4];
		m_tris.push_back(q);
	};
	for (int i = 2; i < n; i++) { corner(v[0]); corner(v[i - 1]); corner(v[i]); }
}

void Zeus2Gpu::clear(zeus2_device &z, uint32_t addr, uint32_t pixels, uint32_t rgb, int32_t depth)
{
	if (!m_be) return;
	flush();
	const uint32_t rowlen = 1u << z.frame_row_shift(), row = z.frame_row_of(addr);
	const uint32_t rows = std::min<uint32_t>((pixels + (addr & (rowlen - 1)) + rowlen - 1) / rowlen, 2048);
	for (uint32_t r = row; r < row + rows; r++) m_host_rows[r & 2047] = false;
	uint32_t local = 0;
	const int page = page_for(row, local);
	m_be->zeus_clear(page, int(local), int(std::min<uint32_t>(local + rows, 512)), rgb, depth);
}

void Zeus2Gpu::host_write(zeus2_device &z, uint32_t addr)
{
	m_host_rows[z.frame_row_of(addr) & 2047] = true;
}

void Zeus2Gpu::waveram_write(uint32_t word)
{
	texrepl.waveram_write(word);
	if (!m_be) return;
	if (!m_tris.empty()) flush();
	word %= kWaveWords;
	if (m_dirty_hi <= m_dirty_lo) { m_dirty_lo = word; m_dirty_hi = word + 2; }
	else { m_dirty_lo = std::min(m_dirty_lo, word); m_dirty_hi = std::max(m_dirty_hi, std::min(word + 2, kWaveWords)); }
}

void Zeus2Gpu::latch(zeus2_device &z, const uint32_t *rgb, int stride, int vis_w, int vis_h)
{
	texrepl.recognise(z);
	texrepl.frame_end();
	if (!m_be) return;
	flush();
	const uint32_t row = z.frame_addr_from_xy(0, 0, false) >> z.frame_row_shift();
	uint32_t local = 0;
	const int page = page_for(row, local);
	bool host = false;
	for (int y = 0; y < vis_h && !host; y++) host = m_host_rows[(row + uint32_t(y)) & 2047];
	if (host) m_be->zeus_blit(page, rgb, stride, vis_w, vis_h);
	m_be->latch(page, vis_h);
}

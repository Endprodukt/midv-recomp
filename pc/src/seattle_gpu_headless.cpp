// California Speed's GPU picture without a window on the screen (seattle_gpu_headless.h)
#include "seattle_gpu_headless.h"

#include "machine/seattle.h"
#include "video/png_io.h"
#include "video/voodoo/voodoo1.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

SeattleGpuHeadless::SeattleGpuHeadless() = default;

SeattleGpuHeadless::~SeattleGpuHeadless()
{
	if (m_m)
	{
		m_vgpu.texrepl.frame_end(true);
		if (m_vgpu.texrepl.written()) std::printf("gpu: %d textures exported\n", m_vgpu.texrepl.written());
		m_m->voodoo().set_draw_sink(nullptr);
		m_m->voodoo().frame_cb = m_prev_cb;
	}
	if (m_be) m_be->shutdown();
	if (m_hwnd) DestroyWindow(HWND(m_hwnd));
}

bool SeattleGpuHeadless::start(Seattle &m, const std::string &backend, int scale, int margin, std::string &err)
{
	m_scale = std::clamp(scale, 1, 16);
	m_margin = std::max(margin, 0);
	// a window for the backend's context and swap chain, never shown
	WNDCLASSA wc{};
	wc.lpfnWndProc = DefWindowProcA;
	wc.hInstance = GetModuleHandleA(nullptr);
	wc.lpszClassName = "CalspeedGpuHeadless";
	RegisterClassA(&wc);
	m_hwnd = CreateWindowA(wc.lpszClassName, "California Speed (GPU test)", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, wc.hInstance, nullptr);
	if (!m_hwnd) { err = "no window"; return false; }
	m_be = backend == "vk" ? create_vk_backend() : create_gl_backend();
	VideoOptions o;
	o.scale = m_scale;
	o.wide_margin = m_margin;
	o.page_cols = m.denver() ? 640 : 512;   // (Rush 2049's picture is 640 x 480)
	o.vsync = false;
	o.filter_textures = false;
	o.frame_ahead_limit = false;
	if (!m_be->init(HWND(m_hwnd), o, err)) return false;
	if (!m_be->voodoo_supported()) { err = std::string(m_be->name()) + " has no Voodoo renderer"; return false; }
	m_vgpu.set_margin(m_margin);
	m_vgpu.set_columns(o.page_cols);
	m_vgpu.set_upscaled(m_scale > 1);
	m_vgpu.set_fury_tiles(m.fury());
	m.set_wide_columns(m_margin);   // (as the game program: the game sends the world beside the 4:3 picture)
	m_vgpu.attach(m_be.get());
	const std::string log = m_vgpu.texrepl.load(m_be.get());
	if (!log.empty()) std::printf("%s\n", log.c_str());
	m_m = &m;
	m.voodoo().set_draw_sink(&m_vgpu);
	// at each frame's end, after the machine's own picture: the page the monitor shows
	m_prev_cb = m.voodoo().frame_cb;
	m.voodoo().frame_cb = [this]() {
		if (m_prev_cb) m_prev_cb();
		m_vgpu.set_flat_screen(m_m->phase() == 16);
		m_vgpu.latch(m_m->voodoo(), m_m->frame_w(), m_m->frame_h());
	};
	return true;
}

bool SeattleGpuHeadless::grab()
{
	if (!m_be) return false;
	m_be->flush();
	return m_be->read_display(m_px, m_w, m_h) && m_w > 0 && m_h > 0;
}

bool SeattleGpuHeadless::save(const std::string &path)
{
	if (!grab()) return false;
	const int w = std::min((m_m->frame_w() + 2 * m_margin) * m_scale, m_w), h = std::min(m_m->frame_h() * m_scale, m_h);
	std::vector<uint8_t> rgba(size_t(w) * h * 4);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			const uint32_t p = m_px[size_t(y) * m_w + x];
			uint8_t *d = &rgba[(size_t(y) * w + x) * 4];
			d[0] = uint8_t(p); d[1] = uint8_t(p >> 8); d[2] = uint8_t(p >> 16); d[3] = 255;
		}
	return png_write_rgba(path, w, h, rgba.data());
}

bool SeattleGpuHeadless::compare(double &mean, double &over24, double &over96)
{
	if (!grab()) return false;
	const int w = m_m->frame_w(), h = m_m->frame_h(), s = m_scale;
	if ((w + 2 * m_margin) * s > m_w || h * s > m_h) return false;
	double sum = 0;
	uint64_t n24 = 0, n96 = 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			// the GPU's pixel: the average of its s x s pixels for the arcade pixel
			int c[3] = {0, 0, 0};
			for (int j = 0; j < s; j++)
				for (int i = 0; i < s; i++)
				{
					const uint32_t p = m_px[size_t(y * s + j) * m_w + (x + m_margin) * s + i];
					c[0] += int(p & 255); c[1] += int((p >> 8) & 255); c[2] += int((p >> 16) & 255);
				}
			const uint32_t q = m_m->frame()[size_t(y) * Seattle::FRAME_STRIDE + x];
			const int r[3] = {int((q >> 16) & 255), int((q >> 8) & 255), int(q & 255)};
			int worst = 0;
			for (int k = 0; k < 3; k++)
			{
				const int d = std::abs(c[k] / (s * s) - r[k]);
				sum += d;
				worst = std::max(worst, d);
			}
			n24 += worst > 24;
			n96 += worst > 96;
		}
	const double px = double(w) * h;
	mean = sum / (px * 3);
	over24 = 100.0 * double(n24) / px;
	over96 = 100.0 * double(n96) / px;
	return true;
}

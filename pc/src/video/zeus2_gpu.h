// Cruis'n Exotica's Zeus 2 on the GPU: the internal resolution of the PC version, as the V-Unit games have it.
//
// The board's frame buffer is drawn as always (src/video/zeus2.cpp, MAME's rasterizer: the game and its tests see
// MAME's machine). Every polygon, clear and texture write is also told to this class (zeus2_gpu_sink), which hands them
// to the video backend (OpenGL / Vulkan) in batches: the backend draws them on its pages at N times the resolution with
// the Zeus 2's rules (shader_src.h, kZeusFrag), and the backend's present pass shows the page as for the other games
// (supersampling, picture tube, the options menu over it).
#pragma once

#include "video_backend.h"
#include "zeus2.h"
#include "zeus2_texrepl.h"

#include <vector>

class Zeus2Gpu final : public zeus2_gpu_sink
{
public:
	// the backend to draw on (its context current on this thread); everything of the waveram is sent again
	void attach(IVideoBackend *be);
	void set_margin(int columns) { m_margin = columns; }   // widescreen: arcade columns more on each side
	void set_hud_spread(float f) { m_hud = f; }            // with the margin: 0 HUD in the 4:3 centre, 1 at the edges
	Zeus2TexRepl texrepl;                                   // texture export / replacement (configure, then load after attach)
	// At the end of the machine's frame: the page the monitor shows is latched. Where the host drew pixels itself (the
	// power-up's screens) the board's own picture `rgb` (vis_w x vis_h) is put over it.
	void latch(zeus2_device &z, const uint32_t *rgb, int stride, int vis_w, int vis_h);

	void poly(zeus2_device &z, const zeus2_poly_extra_data &e, const zeus2_gpu_vertex *v, int n) override;
	void clear(zeus2_device &z, uint32_t addr, uint32_t pixels, uint32_t rgb, int32_t depth) override;
	void host_write(zeus2_device &z, uint32_t addr) override;
	void waveram_write(uint32_t word) override;

private:
	void flush();
	int page_for(uint32_t row, uint32_t &local);

	IVideoBackend *m_be = nullptr;
	const uint32_t *m_wave = nullptr;
	std::vector<GpuZeusVert> m_tris;
	GpuZeusBatch m_batch;
	int m_page = -1;
	uint32_t m_dirty_lo = 0, m_dirty_hi = 0;           // waveram words not sent yet: [lo, hi)
	uint32_t m_pal_version = ~0u;
	int m_pal_row = -1;
	uint32_t m_base[2] = {~0u, ~0u};                     // the frame-buffer row each page starts at
	int m_next_page = 0;
	std::vector<bool> m_host_rows = std::vector<bool>(2048, false);   // frame-buffer rows the host drew on since their clear
	int m_margin = 0;
	float m_hud = 0.0f;
};

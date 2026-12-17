// California Speed's GPU picture without a window on the screen (calspeed_headless --gpu): a window that is never shown,
// the OpenGL or Vulkan backend on it at the internal resolution asked for, VoodooGpu (video/voodoo_gpu.h) as the Voodoo's
// draw sink. The page the monitor shows is latched at the end of each frame, as the game program does (from the
// Voodoo's frame_cb, after the machine took its own picture); it can be saved as PNG and compared with the machine's.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "video/voodoo_gpu.h"

class Seattle;

class SeattleGpuHeadless
{
public:
	SeattleGpuHeadless();
	~SeattleGpuHeadless();
	// backend "gl" or "vk"; scale 1..16; margin: arcade columns on each side (widescreen)
	bool start(Seattle &m, const std::string &backend, int scale, int margin, std::string &err);
	// the latched picture as PNG: the 4:3 part and the margins, at the internal resolution
	bool save(const std::string &path);
	// the latched picture against the machine's (at 1x; above it the GPU's picture averaged down to 1x): the mean absolute
	// difference of the channels, the share of pixels with a channel more than 24 apart, and more than 96 apart
	bool compare(double &mean, double &over24, double &over96);
	VoodooGpu &gpu() { return m_vgpu; }

private:
	bool grab();

	Seattle *m_m = nullptr;
	std::function<void()> m_prev_cb;   // the machine's own frame_cb
	void *m_hwnd = nullptr;
	std::unique_ptr<IVideoBackend> m_be;
	VoodooGpu m_vgpu;
	int m_scale = 1, m_margin = 0;
	std::vector<uint32_t> m_px;   // the latched page as read back (RGBA8)
	int m_w = 0, m_h = 0;
};

// The timing half of MAME's screen_device (src/emu/screen.cpp, BSD-3-Clause, copyright-holders: Aaron Giles) on the
// msched scheduler: the beam position, the VBLANK window and its timers, configure(), the partial updates. The picture
// itself is the owner's: draw(y0, y1) is called for the rows to take, as MAME's screen_update callback.
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>

#include "mame_sched.h"

namespace msched {

struct rect
{
	int min_x = 0, max_x = 0, min_y = 0, max_y = 0;
	rect() = default;
	rect(int x0, int x1, int y0, int y1) : min_x(x0), max_x(x1), min_y(y0), max_y(y1) {}
	int left() const { return min_x; }
	int right() const { return max_x; }
	int top() const { return min_y; }
	int bottom() const { return max_y; }
	int width() const { return max_x + 1 - min_x; }
	int height() const { return max_y + 1 - min_y; }
};

class screen
{
public:
	explicit screen(scheduler &s) : m_sched(s) {}

	std::function<void(int y0, int y1)> draw;     // the screen update: rows of the visible area
	std::function<void(bool)> on_vblank;           // VBLANK begins (true) and ends (false)
	std::function<void()> on_frame;                // the frame is complete (MAME's video frame_update at VBLANK start)

	// screen_device::set_raw with an integer pixel clock
	void set_raw(uint32_t pixclock, int htotal, int hbend, int hbstart, int vtotal, int vbend, int vbstart)
	{
		m_frame_period = HZ_TO_ATTOSECONDS(pixclock) * htotal * vtotal;
		m_width = htotal;
		m_height = vtotal;
		m_visarea = rect(hbend, hbstart ? hbstart - 1 : htotal - 1, vbend, vbstart - 1);
	}

	// device_start
	void start()
	{
		m_vblank_begin_timer = m_sched.timer_alloc([this](int32_t) { vblank_begin(); });
		m_vblank_end_timer = m_sched.timer_alloc([this](int32_t) { vblank_end(); });
		m_scanline0_timer = m_sched.timer_alloc([this](int32_t) { reset_partial_updates(); });
		configure(m_width, m_height, m_visarea, attotime(0, m_frame_period));
		m_vblank_start_time = attotime::zero;
		m_vblank_end_time = attotime(0, m_vblank_period);
	}

	void configure(int width, int height, const rect &visarea, const attotime &frame_period)
	{
		m_width = width;
		m_height = height;
		m_visarea = visarea;
		m_frame_period = frame_period.as_attoseconds();
		m_scantime = m_frame_period / height;
		m_pixeltime = m_frame_period / (height * width);
		m_vblank_period = m_scantime * (height - visarea.height());

		const attoseconds_t delta = (time() - m_vblank_start_time).as_attoseconds();
		if (delta >= m_frame_period)
			vblank_begin();
		else
			m_vblank_begin_timer->adjust(time_until_vblank_start());
		if (vpos() == 0)
			reset_partial_updates();
		else
			m_scanline0_timer->adjust(time_until_pos(0));
	}

	const rect &visible_area() const { return m_visarea; }
	int width() const { return m_width; }
	int height() const { return m_height; }
	attoseconds_t frame_period() const { return m_frame_period; }
	uint64_t frame_number() const { return m_frame_number; }
	bool vblank() const { return time() < m_vblank_end_time; }

	int vpos() const
	{
		attoseconds_t delta = (time() - m_vblank_start_time).as_attoseconds();
		delta += m_pixeltime / 2;
		if (delta < 0)
			delta += m_frame_period;
		const int v = int(delta / m_scantime);
		return (m_visarea.bottom() + 1 + v) % m_height;
	}
	int hpos() const
	{
		attoseconds_t delta = (time() - m_vblank_start_time).as_attoseconds();
		delta += m_pixeltime / 2;
		if (delta < 0)
			delta += m_frame_period;
		const int v = int(delta / m_scantime);
		delta -= v * m_scantime;
		return int(delta / m_pixeltime);
	}
	attotime time_until_pos(int vpos, int hpos = 0) const
	{
		vpos += m_height - (m_visarea.bottom() + 1);
		vpos %= m_height;
		attoseconds_t targetdelta = attoseconds_t(vpos) * m_scantime + attoseconds_t(hpos) * m_pixeltime;
		const attoseconds_t curdelta = (time() - m_vblank_start_time).as_attoseconds();
		if (targetdelta <= curdelta + m_pixeltime / 2)
			targetdelta += m_frame_period;
		while (targetdelta <= curdelta)
			targetdelta += m_frame_period;
		return attotime(0, targetdelta - curdelta);
	}
	attotime time_until_vblank_start() const { return time_until_pos(m_visarea.bottom() + 1); }
	attotime time_until_vblank_end() const
	{
		attotime target = m_vblank_end_time;
		if (!vblank())
			target += attotime(0, m_frame_period);
		return target - time();
	}

	bool update_partial(int scanline)
	{
		if (scanline < m_last_partial_scan)
			return false;
		// a CPU slice that is still in the previous frame while scanline 0 has begun
		if (m_last_partial_scan == 0 && m_last_partial_reset > time())
			return false;
		const int y0 = std::max(m_visarea.top(), m_last_partial_scan);
		const int y1 = std::min(m_visarea.bottom(), scanline);
		if (y0 <= y1 && draw)
			draw(y0, y1);
		m_last_partial_scan = scanline + 1;
		return true;
	}

private:
	attotime time() const { return m_sched.time(); }

	void vblank_begin()
	{
		m_vblank_start_time = time();
		m_vblank_end_time = m_vblank_start_time + attotime(0, m_vblank_period);
		// update_if_primary: the video manager's frame update takes the rest of the picture
		update_partial(m_visarea.bottom());
		if (on_frame) on_frame();
		if (on_vblank) on_vblank(true);
		m_vblank_begin_timer->adjust(time_until_vblank_start());
		if (m_vblank_period == 0)
			vblank_end();
		else
			m_vblank_end_timer->adjust(time_until_vblank_end());
	}
	void vblank_end()
	{
		if (on_vblank) on_vblank(false);
		m_frame_number++;
	}
	void reset_partial_updates()
	{
		m_last_partial_reset = time();
		m_last_partial_scan = 0;
		m_scanline0_timer->adjust(time_until_pos(0));
	}

	scheduler &m_sched;
	int m_width = 1, m_height = 1;
	rect m_visarea;
	attoseconds_t m_frame_period = 0, m_scantime = 1, m_pixeltime = 1, m_vblank_period = 0;
	attotime m_vblank_start_time, m_vblank_end_time;
	attotime m_last_partial_reset;
	int m_last_partial_scan = 0;
	uint64_t m_frame_number = 0;
	timer *m_vblank_begin_timer = nullptr, *m_vblank_end_timer = nullptr, *m_scanline0_timer = nullptr;
};

} // namespace msched

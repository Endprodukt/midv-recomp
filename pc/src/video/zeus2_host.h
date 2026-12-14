// What the Zeus 2 port takes from MAME's device framework: attotime, XTAL, emu_timer and the screen, all on the msched
// scheduler (src/emu/mame_sched.h, mame_screen.h), so that the device's timing lines stay as MAME has them.
#pragma once

#include <cstdint>
#include <functional>

#include "../emu/mame_sched.h"
#include "../emu/mame_screen.h"
#include "zeus2_compat.h"

#undef logerror   // (emu_compat.h's macro: the port has a member of that name)

using msched::attotime;
using emu_timer = msched::timer;

// MAME's XTAL (src/emu/xtal.h): a frequency kept as a double, value() rounding as MAME does
class XTAL
{
public:
	constexpr explicit XTAL(double clock) : m_current_clock(clock) {}
	constexpr double dvalue() const { return m_current_clock; }
	constexpr uint32_t value() const { return uint32_t(m_current_clock + 1e-3); }
	template <typename T> constexpr XTAL operator*(T mult) const { return XTAL(m_current_clock * mult); }
	template <typename T> constexpr XTAL operator/(T div) const { return XTAL(m_current_clock / div); }
private:
	double m_current_clock;
};

inline attotime xtal_ticks(uint64_t ticks, const XTAL &x) { return attotime::from_ticks(ticks, x.value()); }

// the screen as the device sees it (screen_device's timing functions)
class zeus2_screen_ref
{
public:
	msched::screen *s = nullptr;
	zeus2c::rectangle visible_area() const
	{
		const msched::rect &r = s->visible_area();
		return zeus2c::rectangle(r.min_x, r.max_x, r.min_y, r.max_y);
	}
	int height() const { return s->height(); }
	int vpos() const { return s->vpos(); }
	bool vblank() const { return s->vblank(); }
	attotime time_until_pos(int v, int h = 0) const { return s->time_until_pos(v, h); }
	attotime time_until_vblank_start() const { return s->time_until_vblank_start(); }
	attotime time_until_vblank_end() const { return s->time_until_vblank_end(); }
	void configure(int w, int h, const zeus2c::rectangle &v, const attotime &period) const
	{
		s->configure(w, h, msched::rect(v.min_x, v.max_x, v.min_y, v.max_y), period);
	}
	bool update_partial(int line) const { return s->update_partial(line); }
};

class zeus2_host
{
public:
	// set by the machine before device_start
	msched::scheduler *m_sched = nullptr;
	zeus2_screen_ref m_screen;

	const zeus2_screen_ref &screen() const { return m_screen; }
	emu_timer *timer_alloc(std::function<void(int32_t)> cb) { return m_sched->timer_alloc(std::move(cb)); }
	template <class... A> void logerror(const char *, A...) const {}
	const char *describe_context() const { return ""; }
};

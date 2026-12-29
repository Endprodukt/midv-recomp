// San Francisco Rush 2049: the PC version's changes to the game (seattle.h, rush2049.h).
#include "rush2049.h"

#include <cmath>
#include <cstring>

#include "../cpu/mips3/mips3.h"
#include "seattle.h"

namespace {

float f_of(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
uint32_t w_of(float f) { uint32_t w; std::memcpy(&w, &f, 4); return w; }

}

// the game's program is in memory (the boot ROM loads it from the disk) and it is the one the table is for
bool Seattle::r49_loaded() const { return m_r49 && ram32(m_r49->kGame) == m_r49->kGameWord; }

uint32_t Seattle::r49_state() const { return r49_loaded() ? ram32(m_r49->kState) : ~0u; }

bool Seattle::r49_racing() const
{
	const uint32_t s = r49_state();
	return s == r49::state::Race || s == r49::state::RaceEnd || s == r49::state::Go || s == r49::state::Countdown;
}

void Seattle::r49_install()
{
	m_r49 = &r49::table(is_se());
	m_cpu->add_pc_hook(m_r49->kDrawWindows, [this](mips::Mips3 &) { hook_r49_windows(); });
	m_cpu->add_pc_hook(m_r49->kLevels, [this](mips::Mips3 &) { hook_r49_levels(); });
	m_cpu->add_pc_hook(m_r49->kDraw, [this](mips::Mips3 &) { hook_r49_draw(); });
	for (uint32_t end : m_r49->kDrawEnd) m_cpu->add_pc_hook(end, [this](mips::Mips3 &) { fade_off(); });
	// (the waits for the vertical blank: see hook_r49_wait)
	m_cpu->add_pc_hook(m_r49->kWaitNext, [this](mips::Mips3 &c) {
		if (ram32(m_r49->kVblanks) == uint32_t(c.r[16])) hook_r49_wait(m_r49->kWaitNext, m_r49->kWaitNextWords, 3);
	});
	m_cpu->add_pc_hook(m_r49->kWaitFields, [this](mips::Mips3 &c) {
		if (ram32(m_r49->kVblanks) - uint32_t(c.r[16]) < uint32_t(c.r[3]) && int32_t(c.r[3]) > 0) hook_r49_wait(m_r49->kWaitFields, m_r49->kWaitFieldsWords, 5);
	});
	m_cpu->add_pc_hook(m_r49->kWaitOne, [this](mips::Mips3 &c) {
		if (ram32(m_r49->kVblanks) == uint32_t(c.r[3])) hook_r49_wait(m_r49->kWaitOne, m_r49->kWaitOneWords, 3);
	});
	// Widescreen: the dust and smoke are neither left out nor cut at the 4:3 screen's sides, but at the widened picture's
	// (they ended there with a hard edge). The sprite function: the width counts the strip more while the left side is
	// tested, the right side is tested a strip further left, the left side is not cut (the graphics chip's clip rectangle,
	// the whole widened picture, does that) and the right side is cut at the widened picture's side.
	auto f = [](uint64_t r) { return f_of(uint32_t(r)); };
	auto set_f = [](uint64_t &r, float v) { r = (r & 0xffffffff00000000ull) | w_of(v); };
	m_cpu->add_pc_hook(m_r49->kSprite, [this](mips::Mips3 &) {
		m_r49_sprite = 0;
		if (!m_r49_wide || ram32(m_r49->kSprite) != m_r49->kSpriteWord || ram32(m_r49->kScreenWidth) != 640) return;
		set_ram32(m_r49->kScreenWidth, 640 + uint32_t(m_wide_columns));
		m_r49_sprite = 1;
	});
	m_cpu->add_pc_hook(m_r49->kSpriteRight, [this, f, set_f](mips::Mips3 &c) {
		if (m_r49_sprite != 1) return;
		set_ram32(m_r49->kScreenWidth, 640);
		set_f(c.cpr1[12], f(c.cpr1[12]) + float(m_wide_columns));
		m_r49_sprite = 2;
	});
	m_cpu->add_pc_hook(m_r49->kSpriteLeft, [this, f, set_f](mips::Mips3 &c) {
		if (m_r49_sprite != 2) return;
		set_f(c.cpr1[12], f_of(ram32(uint32_t(c.r[29]) + 0x18)));
		if (f(c.cpr1[3]) < 0.0f) set_f(c.cpr1[3], 0.0f);
		m_r49_sprite = 0;
	});
	m_cpu->add_pc_hook(m_r49->kSpriteEnd, [this](mips::Mips3 &) {
		if (m_r49_sprite == 1) set_ram32(m_r49->kScreenWidth, 640);
		m_r49_sprite = 0;
	});
	// (the dust's own test: the window's middle a strip further right while the right side is tested, the place put back
	// and the left side tested a strip further left)
	auto dust_back = [this](mips::Mips3 &) {
		if (!m_r49_dust) return;
		set_ram32(m_r49_dust + 8, w_of(f_of(ram32(m_r49_dust + 8)) - float(m_wide_columns)));
		m_r49_dust = 0;
	};
	m_cpu->add_pc_hook(m_r49->kDustLeft, [this, dust_back](mips::Mips3 &c) {
		dust_back(c);
		if (!m_r49_wide || ram32(m_r49->kDustLeft) != m_r49->kDustLeftWord) return;
		m_r49_dust = uint32_t(c.r[5]);
		set_ram32(m_r49_dust + 8, w_of(f_of(ram32(m_r49_dust + 8)) + float(m_wide_columns)));
	});
	m_cpu->add_pc_hook(m_r49->kDustRight, [this, f, set_f, dust_back](mips::Mips3 &c) {
		if (!m_r49_dust) return;
		dust_back(c);
		const uint32_t sp = uint32_t(c.r[29]);
		const uint32_t at = sp + m_r49->kDustXStack;
		set_ram32(at, w_of(f_of(ram32(at)) - float(m_wide_columns)));
		set_f(c.cpr1[m_r49->kDustX], f(c.cpr1[m_r49->kDustX]) - 2.0f * float(m_wide_columns));
	});
	m_cpu->add_pc_hook(m_r49->kDustOut, dust_back);
}

// Before a turn of one of the game's waits for the vertical blank (the run loop is about to run the block at `at`: cycles
// are left, nothing waits; the count the loop reads has not reached what it waits for). The count is the interrupt's, and
// an interrupt is taken between two runs of the processor only: the loop would turn until the cycles of this run are
// used up, each turn a block of `words` cycles that reads memory and changes nothing. So the turns but the last, which
// stays the game's, are taken here: their cycles off the count as the blocks' ends take them (hook_copy_loop). With a
// picture every frame the processor has four times its cycles and spent nearly all of them here.
void Seattle::hook_r49_wait(uint32_t at, const uint32_t *code, int words)
{
	if (!fast_copy) return;
	for (int i = 0; i < words; i++)
		if (ram32(at + 4 * uint32_t(i)) != code[i]) return;
	skip_turns(words);
}

// The turns of a waiting loop that this run of the processor has cycles for, but the last (`words`: a turn's instructions).
void Seattle::skip_turns(int words)
{
	mips::Mips3 &c = *m_cpu;
	const int q = c.overclock_q4 > 4 ? c.overclock_q4 : 4;
	int64_t count = int64_t(c.icount) * q + (q > 4 ? c.oc_rest : 0);
	if (count < 0) return;
	const int64_t turn = 4 * int64_t(words), done = count / turn;
	if (!done) return;
	count -= turn * done;
	c.icount = int(count / q);
	if (q > 4) c.oc_rest = int(count % q);
	c.blocks_run += uint64_t(done);
}

// Draw distance and full detail: the object's distance as the game's loop over the levels is to see it. An object beyond
// its last level's distance, but within that distance times the setting, is drawn with its last level; with full detail
// an object that is drawn has its nearest level.
void Seattle::hook_r49_levels()
{
	if ((!no_lod && draw_distance <= 1.0f) || ram32(m_r49->kLevels) != m_r49->kLevelsWord || !r49_loaded()) return;
	mips::Mips3 &c = *m_cpu;
	const uint32_t model = uint32_t(c.r[18]);
	const int32_t levels = int32_t(c.r[5]);
	if (levels <= 0 || levels > 16) return;
	auto own = [&](int i) { return f_of(ram32(model + 0xc + 0x20 * uint32_t(i))); };
	auto level_at = [&](float d2) { for (int i = 0; i < levels; i++) if (own(i) == 0.0f || d2 <= own(i)) return i; return -1; };
	const float d2 = f_of(uint32_t(c.cpr1[20]));
	int level = level_at(d2);
	if (level < 0 && draw_distance > 1.0f && level_at(d2 / (draw_distance * draw_distance)) >= 0) level = levels - 1;
	if (level < 0) return;
	if (no_lod) level = 0;
	const float seen = level == 0 ? 0.0f : own(level) != 0.0f ? own(level) : 3.0e38f;
	c.cpr1[20] = (c.cpr1[20] & 0xffffffff00000000ull) | w_of(seen);
}

// An object is about to be drawn: its draw distance is its model's last level's (hook_r49_levels), 0: none
void Seattle::hook_r49_draw()
{
	if (!distance_fade || draw_distance <= 1.0f || ram32(m_r49->kDraw) != m_r49->kDrawWord || !r49_loaded()) return;
	mips::Mips3 &c = *m_cpu;
	const uint32_t at = uint32_t(c.r[4]) + 0x24, model = ram32(uint32_t(c.r[6]) + 0x58);
	const int32_t levels = model - 0x80000000u < 0x1ffff00u ? int32_t(ram32(model + 8)) : 0;
	if (levels <= 0 || levels > 16) return;
	const float own = f_of(ram32(model + 0xc + 0x20 * uint32_t(levels - 1)));
	if (own <= 0.0f) return;
	fade_object(f_of(ram32(at)), f_of(ram32(at + 4)), f_of(ram32(at + 8)), std::sqrt(own));
}

// The 3D engine is about to draw its windows. A window's record: +0 / +4 the scale (pixels for a slope of 1), +8 / +C the
// centre, +14 / +18 width and height, +1C / +20 the field of view's angles, +24 / +28 the slopes of its sides (the
// triangles are cut there, 80098E90), +3C to +48 the rectangle a triangle's corners have to lie in to be drawn uncut
// (80098C54), +4C to +58 the picture's rectangle an object's sphere is tested against (8009BFE0), +E0 it is drawn.
// Widescreen: the sides' slope and the rectangles wider by the columns on both sides; centre and scale stay, so the
// picture's middle is the cabinet's and the rest lies left of 0 and right of 640. The game sets the slopes anew with
// every field of view (8009BA64) and the rectangles once.
void Seattle::hook_r49_windows()
{
	if (!r49_loaded()) return;
	const uint32_t w = m_r49->kWindow;
	const float width = float(int32_t(ram32(m_r49->kScreenWidth)));
	if (!ram32(w + 0xE0) || width != 640.0f || f_of(ram32(w + 0x14)) != width) return;
	const uint32_t tan = ram32(w + 0x24);
	if (tan != m_rush_tan_set) m_rush_tan = tan;
	const uint32_t s = ram32(m_r49->kState);
	const bool world = m_wide_columns > 0 && (r49_racing() || s == r49::state::Attract || s == r49::state::GameOver || s == r49::state::Load || s == r49::state::Begin);
	const float side = world ? float(m_wide_columns) : 0.0f;
	const uint32_t t = world ? w_of(f_of(m_rush_tan) * (width + 2.0f * side) / width) : m_rush_tan;
	if (t != tan) set_ram32(w + 0x24, t);
	m_rush_tan_set = world ? t : 0;
	if (world || m_r49_wide)
	{
		set_ram32(w + 0x3C, w_of(-side)); set_ram32(w + 0x40, w_of(width + side));
		set_ram32(w + 0x4C, w_of(-side)); set_ram32(w + 0x50, w_of(width + side));
		// (the 3dfx library's own clipper: dust and smoke ended at the 4:3 picture's sides)
	}
	m_r49_wide = world;
}

// The selection screens are chosen with the wheel: which one is up and the entry it stands at (input/wheel_steps.h)
WheelChoice Seattle::r49_wheel_choice() const
{
	WheelChoice w;
	const uint32_t s = r49_state();
	if (s != r49::state::Track && s != r49::state::Car) return w;
	const uint32_t screen = ram32(m_r49->kSelectScreen);
	if (screen > 8 || (m_r49->kSelectIdle >> screen & 1)) return w;
	w.up = true; w.screen = screen + 1; w.chosen = ram32(m_r49->kSelectEntry) & 0xff;
	if (screen == 0) { w.shared = 31.0f; w.follow = true; }   // (the first gas sets the track of all linked cabinets, the others stay on the screen; the time measured, 27 December 2026)
	return w;
}

// Before every frame. The game's main loop shows each picture for two refreshes at least in a game; with a picture every
// frame it is one while the player races (the processor then runs at four times its speed, run_frame).
void Seattle::r49_frame()
{
	if (!r49_loaded()) { m_rush_fields = false; return; }   // (a power-up: the program is being loaded)
	// (the power-up's wheel calibration, vegas.cpp analog_port_w, is over at the latest when a game begins)
	if (!m_wheel_calibrated && ram32(m_r49->kState) != r49::state::Attract) m_wheel_calibrated = true;
	const uint32_t now = ram32(m_r49->kFields);
	const bool every = every_picture();   // (not in the count-down: its digits flash by the picture, rush_frame)
	if (every && now == 2) { set_ram32(m_r49->kFields, 1); m_rush_fields = true; }
	else if (!every && m_rush_fields) { if (now == 1) set_ram32(m_r49->kFields, 2); m_rush_fields = false; }
}

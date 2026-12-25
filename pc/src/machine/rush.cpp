// San Francisco Rush and San Francisco Rush The Rock: the PC version's changes to the games (seattle.h, rush.h).
#include "rush.h"

#include <cmath>
#include <cstring>

#include "../cpu/mips3/mips3.h"
#include "seattle.h"

namespace {

const RushAddrs kRush = {
	0x801247B8, 0x80124766, 0x8012473C, 0x80124756,
	0x800E9A14,
	0x800771F0, 0x27BDFFC8, 0x8016368C,
	0x80079750, 0xC4AA0024, 0x80079798, 0x8016397C, 10, 16, 8,
	0x800709F0, 0x3C038017,
	0x8012EE00, 0x494, 0x801298D0, 0xA9C,
	{0x80027C88, 0x80027DBC}, 0x80124732, 0x800D5134, 0x8002964C,
	0x800E9914, 0x800906C4,
	0x800D6B50,
};
const RushAddrs kRock = {
	0x8011FD88, 0x8011FCEA, 0x8011FCA8, 0x8011FCD8,
	0x80114C8C,
	0x80076360, 0x27BDFFC8, 0x80166BBC,
	0x8007FA68, 0xC4A60024, 0x8007FAB0, 0x80166EAC, 6, 9, 5,
	0x80077680, 0x3C038017,
	0x8012E540, 0x40C, 0x801267E0, 0xA6C,
	{0x8002ACC4, 0x8002AE08}, 0x8011FC9E, 0x800E2A40, 0x8002D8C4,
	0x80114B24, 0x8008CFF4,
	0x800E6340,
};

float f_of(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
uint32_t w_of(float f) { uint32_t w; std::memcpy(&w, &f, 4); return w; }

}

const RushAddrs &rush_addrs(bool rock) { return rock ? kRock : kRush; }

int Seattle::ram16(uint32_t va) const { return int16_t(ram32(va & ~3u) >> (8 * (va & 2))); }

// the game's program is in memory (the power-up's lies at the same place before it) and it is the one the table is for
bool Seattle::rush_loaded() const
{
	const RushAddrs &r = rush_addrs(is_rock());
	return ram32(r.draw_list) == r.draw_list_word && ram32(r.clipped) == r.clipped_word && ram32(r.level) == r.level_word;
}

uint32_t Seattle::rush_state() const { return rush_loaded() ? ram32(rush_addrs(is_rock()).gstate) : ~0u; }

// (the travel the game knows of a pedal: 0 the brake, 1 the accelerator, 2 the clutch)
int Seattle::rush_pedal_travel(int i) const
{
	const RushAddrs &r = rush_addrs(is_rock());
	return (ram16(r.pots + 16 * i) & 0xffff) - (ram16(r.pots + 16 * i + 6) & 0xffff);
}

bool Seattle::rush_demo() const { return rush_loaded() && ram16(rush_addrs(is_rock()).demo_game) != 0; }
// The race's HUD is drawn, by the game's own word (ShowHUD sets it, RemoveHUD clears it). demo_game alone is also set
// behind the attract mode's high score table and its text screens, which have a demo race under them: with the HUD's
// rule on, the table's rank digits went to the left edge and half of its right column to the right one at 21:9 (the
// user, 25 December 2026: "die highscores sind in 21:9 zerlegt").
bool Seattle::rush_hud() const { return rush_loaded() && ram32(rush_addrs(is_rock()).hud_blit) != 0; }

// The power-up's test wants each pedal pressed once ("PRESS GAS TO CALIBRATE") as long as the save has no travel for it: on
// a first start the program stood there behind the loading picture. The board's test finds pedals that go down and up, half
// a second each, as its wheel follows the motor (analog_port_w), until the game has seen their whole travel (a quarter
// is enough for the test, but what it has seen is what it takes for a pedal pressed down); with a save that has it the
// pedals are the player's alone.
uint8_t Seattle::rush_pedal(int index) const
{
	const int i = index == 5 ? 0 : index == 4 ? 1 : 2;
	if (index < 4 || index > 6 || !rush_loaded()) return inputs.analog[index];
	if (rush_pedal_travel(i) >= 0xe0) return inputs.analog[index];
	return m_vblanks % 60 >= 30 ? 0xff : 0x00;
}

void Seattle::rush_install()
{
	const RushAddrs &r = rush_addrs(is_rock());
	m_cpu->add_pc_hook(r.draw_list, [this](mips::Mips3 &) { hook_rush_windows(); });
	m_cpu->add_pc_hook(r.clipped, [this](mips::Mips3 &) { hook_rush_clipped(); });
	m_cpu->add_pc_hook(r.level, [this](mips::Mips3 &) { hook_rush_level(); });
	for (int i = 0; i < 2; i++)
	{
		m_cpu->add_pc_hook(r.section[i], [this, i](mips::Mips3 &c) { m_rush_sections = uint32_t(c.r[4]); m_rush_section_part = i ? uint32_t(c.r[5]) : 0; m_rush_section_at = m_vblanks; });
	}
	// the wheel test drives the wheel to both ends, 180 pictures each, and measures nothing the save does not have:
	// with the calibration known it is left as the game leaves it itself when it is called for a new calibration
	m_cpu->add_pc_hook(r.wheel_test, [this](mips::Mips3 &c) {
		if (skip_wheel_test && rush_loaded() && rush_pedal_travel(0) >= 0xe0 && rush_pedal_travel(1) >= 0xe0 && rush_pedal_travel(2) >= 0xe0) c.r[4] = 1;
	});
	// linked cabinets: the car's colour is the cabinet's place among them (0 to 7), each needs its own
	m_cpu->add_pc_hook(r.this_node_options, [this](mips::Mips3 &c) {
		if (link_node >= 0 && rush_loaded()) c.r[2] = uint64_t(int64_t(int32_t((uint32_t(c.r[2]) & ~0x380u) | uint32_t(link_node & 7) << 7)));
	});
}

// The selection screens (WheelChoice, input/wheel_steps.h): the track, the car and the gearbox are what the wheel's place
// gives in WheelSection or RawWheelSection, called once a picture while such a screen is up.
WheelChoice Seattle::rush_wheel_choice() const
{
	WheelChoice w;
	const uint32_t s = rush_state();
	if ((s != rush_state::Track && s != rush_state::Car) || m_vblanks - m_rush_section_at > 8) return w;
	const RushAddrs &r = rush_addrs(is_rock());
	w.up = true; w.screen = s << 8 | m_rush_sections;
	// (the tracks: several of the ten sections belong to one)
	if (s == rush_state::Track) w.chosen = uint32_t(ram16(r.trackno));
	else if (!m_rush_section_part) w.chosen = ram32(r.section_kept) >> 1;
	else
	{
		const int half = std::max(0x1000 / std::max(2 * int(m_rush_sections), 1), 1);
		w.chosen = uint32_t(std::clamp((ram16(r.wheel_pos) + 0x800 / int(m_rush_section_part)) / half, 0, 2 * int(m_rush_sections) - 1) >> 1);
	}
	return w;
}

// The board's speed and the pictures' rate, before every frame. The game shows every picture for two refreshes at least
// (vid_fields 2); its race runs on a timer, not on the pictures.
void Seattle::rush_frame()
{
	if (!rush_loaded()) return;
	const uint32_t at = rush_addrs(is_rock()).vid_fields, now = ram32(at);
	// (not in the count-down: its camera flight and its digits are animated by the picture, not by the timer - at one field
	// a picture the flight was over early and the digits came and went several times: the user, 25 December 2026)
	const bool every = full_rate && racing() && rush_state() != rush_state::Countdown;
	if (every && now == 2) { set_ram32(at, 1); m_rush_fields = true; }
	else if (!every && m_rush_fields) { if (now == 1) set_ram32(at, 2); m_rush_fields = false; }
}

// MB_DrawList is about to draw the windows (four records of BC bytes, the first is the whole picture's, the others are
// not used): flags, width, height, the field of view's angles, +14 / +18 the slopes of its sides, +24 / +28 the cosines
// the clipping takes with them, +34 to +40 centre and scale. Widescreen: the sides' slope wider by the columns on both
// sides; centre and scale stay, so the picture's middle is the cabinet's and the rest lies left of 0 and right of 512.
void Seattle::hook_rush_windows()
{
	const RushAddrs &r = rush_addrs(is_rock());
	if (!rush_loaded()) return;
	const uint32_t w = r.window;
	const float width = f_of(ram32(w + 4));
	if ((ram32(w) & 1) || width != 512.0f) return;
	const uint32_t tan = ram32(w + 0x14);
	if (tan != m_rush_tan_set) { m_rush_tan = tan; m_rush_cos = ram32(w + 0x24); }
	const uint32_t state = ram32(r.gstate);
	const bool world = m_wide_columns > 0 && (state == rush_state::Race || state == rush_state::RaceEnd || state == rush_state::GameOver ||
	                                          state == rush_state::Load || state == rush_state::Go || state == rush_state::Countdown || rush_demo());
	const float wide = f_of(m_rush_tan) * (width + 2.0f * float(m_wide_columns)) / width;
	const uint32_t t = world ? w_of(wide) : m_rush_tan, c = world ? w_of(1.0f / std::sqrt(1.0f + wide * wide)) : m_rush_cos;
	if (t != tan) { set_ram32(w + 0x14, t); set_ram32(w + 0x24, c); }
	m_rush_tan_set = world ? t : 0;
}

// objectClipped (a0 the object's record: +0 its draw distance, +4 its radius; a1 its matrix, the place at +24): an object
// past its draw distance is left out. With the draw distance set further, one that is nearer than that goes on where the
// function goes on with an object in reach.
void Seattle::hook_rush_clipped()
{
	if (draw_distance <= 1.0f) return;
	const RushAddrs &r = rush_addrs(is_rock());
	mips::Mips3 &c = *m_cpu;
	const uint32_t at = uint32_t(c.r[5]) + 0x24;
	const float x = f_of(ram32(at)), y = f_of(ram32(at + 4)), z = f_of(ram32(at + 8));
	const float d2 = x * x + y * y + z * z, own = f_of(ram32(uint32_t(c.r[4]))), far = own * draw_distance;
	if (d2 < own * own || d2 >= far * far || !rush_loaded()) return;
	auto set = [&](int reg, float v) { c.cpr1[reg] = (c.cpr1[reg] & 0xffffffff00000000ull) | w_of(v); };
	set(r.reg_x, x); set(r.reg_y, y); set(r.reg_z, z);
	c.r[2] = 0;
	c.r[3] = uint64_t(int64_t(int32_t(ram32(r.window_ptr))));
	c.pc = r.clipped_near;
}

// do_obj_level has chosen a level of detail (a1: 0 the farthest, the last the nearest; +8 of the record in s2 their number)
void Seattle::hook_rush_level()
{
	if (!no_lod || !rush_loaded()) return;
	const int32_t levels = int32_t(ram32(uint32_t(m_cpu->r[18]) + 8));
	if (levels > 1 && levels < 16) m_cpu->r[5] = uint64_t(levels - 1);
}

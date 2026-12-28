// San Francisco Rush and San Francisco Rush The Rock: the PC version's changes to the games (seattle.h, rush.h).
#include "rush.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../cpu/mips3/mips3.h"
#include "../video/voodoo/voodoo1.h"
#include "seattle.h"
#include "../emu/side_clock.h"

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
	0x801247AE, 0x80124668, 0x8012472C, 0x80124748, 0x80124938,
	0x8004A574, 0x80024ED0, 0x80024E58, 0x80076F98,
	0x80124A58, 0x80124A60, 0x80124B04, 0x801B0720, {0x80124AF4, 0x80124AFC, 0x80124AF8, 0x80124AE0, 0x80124B0C},
	0x80070150,
	0x8007036C, 0x27BDFFC8, 0x800707A8,
	0x800287DC, 0x2C420FA1,
	0x801245A0, 0x800DA508, 0x80175420,
	0x8004B524,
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
	0x8011FD7E, 0x8011FBC0, 0x8011FC98, 0x8011FCB8, 0x8011FF4D,
	0x8004F91C, 0x80028074, 0x80027FFC, 0x8007C144,
	0x80120030, 0x80120038, 0x801200DC, 0x801AFB90, {0x801200CC, 0x801200D4, 0x801200D0, 0x801200B8, 0x801200E4},
	0x80076DE0,
	0x80077004, 0x27BDFFC8, 0x80077438,
	0, 0,
	0x8011FABC, 0x8010C740, 0x80178950,
	0x80050D68,
};

// (the window's words the bonnet is drawn with: hook_rush_bonnet)
constexpr uint32_t kBonnetWindow[3] = {0x14, 0x24, 0x3c};

float f_of(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
uint32_t w_of(float f) { uint32_t w; std::memcpy(&w, &f, 4); return w; }

}

const RushAddrs &rush_addrs(bool rock) { return rock ? kRock : kRush; }

int Seattle::ram16(uint32_t va) const { return int16_t(ram32(va & ~3u) >> (8 * (va & 2))); }
int Seattle::ram8(uint32_t va) const { return int(ram32(va & ~3u) >> (8 * (va & 3)) & 0xff); }

// the game's program is in memory (the power-up's lies at the same place before it) and it is the one the table is for
// The announcer in the race louder (100 = as the game). Every sample of the sound ROMs has a description of 16h words, and the
// word +0Ch of it points to the table that turns a note's volume (0 to 127) into a gain - one and the same table for all of
// them, floats of the TMS320C31. The descriptions of what the announcer says in a race get a table of their own, the game's
// times the level, in the 4 MB below the ROMs that hold nothing. The sound program is left alone; it reads the table at the
// start of a sample, so a change is heard with the next one. The speech of the selection screens keeps its level: there
// it stands above the music as it is.
void Seattle::set_rush_announcer_level(int percent)
{
	struct Speech { uint32_t table, first; int count; };   // (the game's table, then runs of descriptions)
	static const Speech rush[] = {
		{0xEFB9B7, 0xEF8302, 1}, {0xEFB9B7, 0xEF8A92, 1},      // (at the last checkpoints, at the start)
		{0xEFB9B7, 0xEF8BF2, 3}, {0xEFB9B7, 0xEF9238, 19}};    // (the start's three comments; the laps to go)
	static const Speech rock[] = {{0xEFC8E3, 0xEF8318, 1}, {0xEFC8E3, 0xEF8A50, 1}, {0xEFC8E3, 0xEF8BB0, 1}, {0xEFC8E3, 0xEF9096, 9}};
	constexpr uint32_t kRom = 0xC00000, kOwn = 0xC00000, kEntries = 128, kDescription = 0x16;
	if (!flagstaff() || m_cage_rom.size() < 0x400000) return;
	if (m_side) m_side->settle();   // (the board reads the table)
	const bool is_rock = m_version.rfind("sfrushrk", 0) == 0;
	const Speech *runs = is_rock ? rock : rush;
	const float gain = float(std::clamp(percent, 100, 400)) / 100.0f;
	for (uint32_t i = 0; i < kEntries; i++)
	{
		// (exponent in bits 31-24, signed; 23 the sign; the mantissa below; exponent -128 is zero)
		uint32_t w = m_cage_rom[runs[0].table - kRom + i];
		if (int8_t(w >> 24) != -128 && !(w & 0x800000))
		{
			int e = 0;
			const float m = std::frexp(std::ldexp(1.0f + float(w & 0x7fffff) / 8388608.0f, int8_t(w >> 24)) * gain, &e);
			w = uint32_t(uint8_t(e - 1)) << 24 | (uint32_t(std::lround((m * 2.0f - 1.0f) * 8388608.0f)) & 0x7fffff);
		}
		m_cage_rom[kOwn - kRom + i] = w;
	}
	for (int r = 0; r < 4; r++)
		for (int k = 0; k < runs[r].count; k++)
		{
			uint32_t &table = m_cage_rom[runs[r].first + k * kDescription + 0x0c - kRom];
			if (table == runs[r].table || table == kOwn) table = percent > 100 ? kOwn : runs[r].table;
		}
}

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
	m_cpu->add_pc_hook(r.add_sort, [this](mips::Mips3 &) { hook_rush_sort(); });
	m_cpu->add_pc_hook(r.draw_object, [this](mips::Mips3 &) { hook_rush_bonnet(); hook_rush_draw(); });
	m_cpu->add_pc_hook(r.draw_object_end, [this](mips::Mips3 &) { fade_off(); rush_bonnet_off(); });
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
	// The announcer at the start (rush_full_announcer): one of three comments of 8 to 10 seconds, and the game stops it four
	// seconds after "go", in the middle of a sentence - "der Kommentator wird in Stereo abgeschnitten", the user, 26 December
	// 2026. The stop comes when every comment is over.
	if (r.announcer_stop) m_cpu->add_pc_hook(r.announcer_stop, [this, &r](mips::Mips3 &c) {
		if (rush_full_announcer && uint32_t(c.r[2]) < 12000 && ram32(r.announcer_stop) == r.announcer_stop_word) c.r[2] = 0;
	});
	// The car selection with the music button held (rush_view_lamps): View 2 sets the computer cars and View 3 the wheel's force,
	// but CarSel blinks the lamps of View 1 and View 2, one button off (in a tournament, where the computer cars are not to be
	// set, it leaves out View 1's). Each lamp and the button that holds it lit move on by one. No other caller blinks a view's lamp.
	m_cpu->add_pc_hook(r.blink, [this](mips::Mips3 &c) {
		if (!rush_view_lamps || !rush_loaded()) return;
		const uint32_t lamp = uint32_t(c.r[4]), button = uint32_t(c.r[5]);
		if ((lamp == 0x80 && button == 1) || (lamp == 0x40 && button == 2)) { c.r[4] = lamp >> 1; c.r[5] = button << 1; }
	});
	// the car's colour (colour_pick, below)
	m_cpu->add_pc_hook(r.car_sel, [this](mips::Mips3 &) { hook_rush_car_sel(); });
	m_cpu->add_pc_hook(r.load_model, [this](mips::Mips3 &) { hook_rush_model(); });
	// (the selection's cars are about to be loaded, in the cabinet's colour: where the models and the textures stand before
	// them)
	m_cpu->add_pc_hook(r.load_cars, [this, &r](mips::Mips3 &c) {
		if (!colour_pick || !rush_loaded() || m_rush_reload || !(c.r[4] & 0xff)) return;
		m_rush_cars[0] = ram32(r.model_count);
		for (int i = 0; i < 5; i++) m_rush_cars[1 + i] = ram32(r.tex[i]);
		m_rush_loading = true; m_rush_colour = -1;
	});
	// (a car loaded again: its textures are read into the free memory above every model, as when it was loaded first)
	m_cpu->add_pc_hook(r.load_textures, [this, &r](mips::Mips3 &) { if (m_rush_reload) set_ram32(r.mem_count, m_rush_kept[0]); });
}

// The car's colour (colour_pick). The games have eight, and a cabinet's is its place among linked ones (gThisNode, from the
// game options): the car selection loads every car in that colour (LoadCars: CARS/CAR<type>/COL<colour>, 1 to 8), a race
// each car in its place's (Rush's computer cars outside a solo race: CARS/DRONES/DRONE<place>). The place itself cannot
// be changed once a game has begun - the game's state hangs on it (written during the car selection the game stood at
// "WAITING FOR OTHERS TO CHOOSE" for good) - so only the file is: with a colour chosen the cabinet's own becomes the
// chosen one and the chosen one's the cabinet's, and no two cars of a race get the same.
// Only when no other cabinet is in the race (gInThisGame, what the game itself has agreed with the others before the car
// selection): linked cabinets keep their colours.
// A car's eight colours are not files of one size: of those on the disks a model differs by up to 140h bytes from one
// colour to another and all the cars' textures together by up to 1FE0h. So that any colour can be read over any other
// (hook_rush_car_sel), the selection's cars are loaded with room behind each model and behind the textures of all, and
// the texture memory they take is theirs alone (hook_rush_model, at "SELECT").
namespace { constexpr uint32_t kCarRoom = 0x1000, kCarTexRoom = 0x10000; }

bool Seattle::rush_alone() const
{
	const RushAddrs &r = rush_addrs(is_rock());
	return !rush_demo() && ram32(r.in_this_game) == 1u << ram8(r.node);
}

void Seattle::hook_rush_model()
{
	if (!colour_pick || !rush_loaded()) return;
	const RushAddrs &r = rush_addrs(is_rock());
	const uint32_t name = uint32_t(m_cpu->r[4]);
	char s[24] = {};
	for (int i = 0; i < 23 && (s[i] = char(ram8(name + uint32_t(i)))) != 0; i++) {}
	const size_t len = std::strlen(s);
	// (the selection's own models follow its cars: the room behind the last, and none of their textures into a hole the
	// cars have left at a border of the texture memory - another colour's cars leave another)
	if (!std::strcmp(s, "SELECT"))
	{
		if (m_rush_loading)
		{
			set_ram32(r.mem_count, ram32(r.mem_count) + kCarRoom); set_ram32(r.tex[0], ram32(r.tex[0]) + kCarTexRoom);
			for (int i = 1; i < 5; i++) set_ram32(r.tex[i], 0);
		}
		m_rush_loading = false;
		return;
	}
	// (the colour is the name's last character)
	const bool car = len >= 14 && !std::strncmp(s, "CARS/CAR", 8) && !std::strncmp(s + len - 5, "/COL", 4);
	const bool drone = len == 18 && !std::strncmp(s, "CARS/DRONES/DRONE", 17);
	if (!car && !drone) return;
	// (loaded again: the model goes where it lies; loaded first: room behind the car before)
	if (m_rush_reload) set_ram32(r.mem_count, ram32(r.model_addrs + 4 * ram32(r.model_count)) - ram32(r.mem_pool));
	else if (m_rush_loading && ram32(r.model_count) != m_rush_cars[0]) set_ram32(r.mem_count, ram32(r.mem_count) + kCarRoom);
	const int own = ram8(r.node), colour = s[len - 1] - '1';
	if (m_rush_colour < 0 || !rush_alone() || colour < 0 || colour > 7) return;
	const int to = colour == own ? m_rush_colour : colour == m_rush_colour ? own : colour;
	const uint32_t at = name + uint32_t(len) - 1, shift = 8 * (at & 3);
	set_ram32(at & ~3u, (ram32(at & ~3u) & ~(0xffu << shift)) | uint32_t('1' + to) << shift);
}

// CarSel, once a picture while the car selection is up. View 3 alone does nothing there in either game (with the music
// button held it sets the wheel's force, View 2 the computer cars): pressed without the music button it takes the next
// colour. The cars on the pads were loaded before the track selection, all in one colour, and the game has no way to
// change a loaded car: LoadCars is called once more from here, as if CarSel's caller had done it first, with the count
// of models and the textures' memory set back to where they stood before the cars, so that each car is read over itself
// (its model at the same place, hook_rush_model) and the models after them and everything that refers to the cars -
// by the model's number and the part's - stay good. The game shows no picture while it loads (a tenth of a second).
void Seattle::hook_rush_car_sel()
{
	const RushAddrs &r = rush_addrs(is_rock());
	mips::Mips3 &c = *m_cpu;
	if (m_rush_reload)
	{
		// (LoadCars has come back: the memory as it was, and on into CarSel)
		set_ram32(r.mem_count, m_rush_kept[0]); set_ram32(r.model_count, m_rush_kept[1]);
		for (int i = 0; i < 5; i++) set_ram32(r.tex[i], m_rush_kept[2 + i]);
		c.r[31] = m_rush_ra;
		m_rush_reload = false;
		return;
	}
	if (!colour_pick || !rush_loaded() || !m_rush_cars[0] || ram32(r.gstate) != rush_state::Car || ram8(r.car_locked) || !rush_alone()) return;
	if (!(ram32(r.edges) & 4) || (ram32(r.levels) & 8)) return;
	m_rush_colour = ((m_rush_colour < 0 ? ram8(r.node) : m_rush_colour) + 1) & 7;
	m_rush_kept[0] = ram32(r.mem_count); m_rush_kept[1] = ram32(r.model_count);
	for (int i = 0; i < 5; i++) { m_rush_kept[2 + i] = ram32(r.tex[i]); set_ram32(r.tex[i], m_rush_cars[1 + i]); }
	set_ram32(r.model_count, m_rush_cars[0]);
	m_rush_ra = c.r[31];
	m_rush_reload = true;
	c.r[4] = 1; c.r[5] = 0;
	c.r[31] = uint64_t(int64_t(int32_t(r.car_sel)));
	c.pc = r.load_cars;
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
	if (s == rush_state::Track && m_rush_sections == 10) { w.shared = 15.0f; w.follow = true; }   // (linked cabinets race together on the same track only; the time measured, 27 December 2026)
	return w;
}

// The board's speed and the pictures' rate, before every frame. The game shows every picture for two refreshes at least
// (vid_fields 2); its race runs on a timer, not on the pictures.
void Seattle::rush_frame()
{
	const bool loaded = rush_loaded();
	// (the colour chosen is one game's: the next begins with the cabinet's own)
	if (!loaded || rush_state() == rush_state::Attract) { m_rush_colour = -1; m_rush_cars[0] = 0; m_rush_loading = false; }
	if (!loaded) { m_rush_reload = false; return; }
	const uint32_t at = rush_addrs(is_rock()).vid_fields, now = ram32(at);
	// (not in the count-down: its camera flight and its digits are animated by the picture, not by the timer - at one field
	// a picture the flight was over early and the digits came and went several times: the user, 25 December 2026)
	m_demo_frames = rush_demo() ? m_demo_frames + 1 : 0;
	const bool every = every_picture();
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

// An object at (x, y, z) from the camera, whose draw distance is `own` in the cabinet: over the last part of the way the
// setting adds to it, it is drawn with fewer of its pixels (VoodooGpu, kVoodooFrag), none at the distance itself, so that
// it comes into view gradually. The draw distance stays what it is: no object more is drawn, and none less. Within the
// cabinet's distance everything is whole, so at 100 % nothing fades (as in the V-Unit games): the games' distances are
// short enough there for a row of houses across the road to stand in the last part of its own. The mark goes with the
// object's triangles through the graphics chip's FIFO; fade_off() when the object is done.
void Seattle::fade_object(float x, float y, float z, float own)
{
	constexpr float kBand = 0.15f;   // (the part of the draw distance the fade takes)
	const float far = own * draw_distance, band = std::min(kBand * far, far - own);
	if (band <= 0.0f) return;
	const float d = std::sqrt(x * x + y * y + z * z), left = (far - d) / band;
	// (beyond it: not left out by its distance, so not one that appears there)
	m_faded = left >= 0.0f && left < 1.0f;
	m_voodoo->set_draw_mark(m_faded ? uint8_t(std::lround(31.0f * (1.0f - left))) : 0);
}

void Seattle::fade_off()
{
	if (m_faded) m_voodoo->set_draw_mark(0);
	m_faded = false;
}

// DrawObject, widescreen, in View 2: the player's bonnet is a part made to fill the cabinet's picture from corner to corner,
// and at 21:9 the road showed on both sides of it ("in View zwei ist die Schnauze nicht auf 21:9 gezogen", the user,
// 26 December 2026). The player's car - the bonnet, the body behind it, the wheels - is drawn there as in the cabinet's
// picture and that picture pulled to the width: the window's view as it was and its scale (+3C) times (512 + the columns on
// both sides) / 512, until the object is drawn. (Not the object's matrix: the faces turned away are found with it, and one
// of The Rock's bonnet went missing.)
void Seattle::hook_rush_bonnet()
{
	const RushAddrs &r = rush_addrs(is_rock());
	if (!m_rush_tan_set || m_rush_bonnet || ram8(r.view) != 2 || !rush_loaded()) return;
	const uint32_t objects = r.car_objects + 0x114 * uint32_t(ram16(r.this_node) & 7), inst = uint32_t(m_cpu->r[6]);
	bool own = false;
	for (uint32_t i = 0; i < 0x40 && !own; i += 4) if (const int n = ram16(objects + i); n > 0) own = inst == r.instances + 0x60 * uint32_t(n);
	if (!own) return;
	// (seen from outside - after a crash, while the camera is still on its way into the car - it is a car as any other)
	const uint32_t at = uint32_t(m_cpu->r[4]) + 0x24;
	const float x = f_of(ram32(at)), y = f_of(ram32(at + 4)), z = f_of(ram32(at + 8));
	if (!(x * x + y * y + z * z < 64.0f)) return;
	m_rush_bonnet = true;
	for (int i = 0; i < 3; i++) m_rush_wide[i] = ram32(r.window + kBonnetWindow[i]);
	set_ram32(r.window + 0x14, m_rush_tan); set_ram32(r.window + 0x24, m_rush_cos);
	set_ram32(r.window + 0x3c, w_of(f_of(m_rush_wide[2]) * (512.0f + 2.0f * float(m_wide_columns)) / 512.0f));
}

void Seattle::rush_bonnet_off()
{
	if (!m_rush_bonnet) return;
	for (int i = 0; i < 3; i++) set_ram32(rush_addrs(is_rock()).window + kBonnetWindow[i], m_rush_wide[i]);
	m_rush_bonnet = false;
}

// DrawObject: the object's draw distance is its model's (the record do_obj_level hands to objectClipped)
void Seattle::hook_rush_draw()
{
	const RushAddrs &r = rush_addrs(is_rock());
	if (!distance_fade || draw_distance <= 1.0f || ram32(r.draw_object) != r.draw_object_word || !rush_loaded()) return;
	mips::Mips3 &c = *m_cpu;
	const uint32_t at = uint32_t(c.r[4]) + 0x24, model = ram32(uint32_t(c.r[6]) + 0x3c);
	const uint32_t record = ram32(r.model_addrs + 4 * (model >> 12)) + 0x68 + 140 * (model & 0xfff);
	if (model >> 31 || record - 0x80000000u > 0x7fff00u) return;
	fade_object(f_of(ram32(at)), f_of(ram32(at + 4)), f_of(ram32(at + 8)), f_of(ram32(record)));
}

// AddSortObject: the objects with see-through parts - trees, fences, the tunnel's rays of light, and the cars with their
// wheels - are kept in a list and drawn after the rest of the world, the farthest first, by the distance of each one's
// middle (a3, squared). A large see-through object's middle says little about where its polygons are: the rays of light
// in the first track's tunnel come down from the openings at the side, their middles lie beside the road and always
// further from the camera than the car's - so every ray is drawn before the car, writes its depth, and where it crosses
// between the camera and the car the car's body is not drawn at all (only its rear window, drawn with the world, stands
// in the air for a few pictures; MAME 0.289 shows the same, 25 December 2026). A car that is not see-through itself
// (ZOID_SetObjectXlu: flag 2000h with FFh; less while it fades in after a crash) needs no place in that order: drawn
// before all the others, what lies in front of it is laid over it and what lies behind it fails the depth test,
// whatever the order of the middles says. Its key goes above all the others' (the comparison takes the difference of
// two keys as a 32-bit integer: they stay below 2^31).
void Seattle::hook_rush_sort()
{
	if (!rush_solid_first || !rush_loaded()) return;
	mips::Mips3 &c = *m_cpu;
	const uint32_t inst = uint32_t(c.r[6]), flags = ram32(inst + 4);
	if ((flags & 0x6c00) != 0x2000 || (ram32(inst + 0x44) >> 16 & 0xff) != 0xff) return;
	const float key = f_of(uint32_t(c.r[7]));
	if (!(key >= 0.0f)) return;
	c.r[7] = uint64_t(int64_t(int32_t(w_of(1.0e9f + std::min(key, 1.0e9f)))));
}

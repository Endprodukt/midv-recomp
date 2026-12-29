// Atari / Midway Seattle board with the widget board (California Speed, 1998): QED R5000 at 150 MHz, Galileo GT64010 system
// controller (PCI host, DRAM, chip selects, timers, DMA), National PC87415 IDE controller with the game's hard disk, 3dfx
// Voodoo 1 (2 MB frame buffer, 4 MB texture memory), DCS2 sound on an ADSP-2115, Midway's I/O ASIC with the security PIC,
// the widget board (analog inputs through an ADC0848, the wheel motor and lamps, an SMC91C94 Ethernet chip). Behaviour
// follows MAME's seattle.cpp, gt64xxx.cpp, midwayic.cpp and the devices they use (BSD-3-Clause, copyright-holders: Aaron
// Giles, Ted Green); a standalone re-implementation for the PC port.
#pragma once

#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <deque>

#include "../emu/mame_sched.h"
#include "vunit_comm.h"
#include "../input/wheel_steps.h"
#include "../audio/surround.h"

namespace mips { class Mips3; }
class Dcs2;
class Cage;
class SideClock;
class ChdReader;
class PciIde;
class voodoo1_device;
struct SeattleSmc;
struct SeattleVegas;
namespace r49 { struct Table; }

// what the host feeds in, as MAME's calspeed input ports read (active low unless said otherwise). San Francisco Rush:
// DIPS 0x0002 the boot ROM test (The Rock: 0x0040, 0x0001 calibration at every start); SYSTEM 0x04 abort, 0x20 reverse;
// IN1 views 1-3 0x01/0x02/0x04, music 0x08, track 1-4 0x10..0x80, volume up 0x1000 / down 0x2000; AN4 gas, AN5 brake,
// AN6 clutch, AN7 the wheel
struct SeattleInputs
{
	uint16_t dips   = 0xffff;   // DIPS: 0x0040 boot ROM test, 0x0010 Obsidian manufacturing test
	uint16_t system = 0xffff;   // coin 1 0x01, coin 2 0x02, start 0x04, tilt 0x08, test 0x10, service 0x40, volume down 0x800 / up 0x1000
	uint16_t in1    = 0xffff;   // radio 0x02, views 1-3 0x10/0x20/0x40; bits 12-15: the gear (below)
	int      gear   = 0;        // 0 neutral, 1..4: the H shifter (IN1 bits 12-15, active high)
	uint16_t in2    = 0xffff;
	uint8_t  analog[8] = { 0x80, 0x00, 0x00, 0x80, 0x80, 0x80, 0x80, 0x80 };   // AN0 wheel (0x10..0xf0), AN1 gas, AN2 brake
	// San Francisco Rush 2049 (MAME's sf2049 ports): DIPS 0x0003 test mode, 0x0300 the resolution (0x0000: 640x480);
	// SYSTEM 0x04 abort, 0x20 reverse; IN1 views 1-3 0x01/0x02/0x04, music 0x08, the gear as above in bits 8-11; AN2 gas,
	// AN3 clutch, AN6 brake, AN7 the wheel; the keypad's twelve keys, active low: 0x200 1, 0x400 2, 0x800 3, 0x040 4,
	// 0x080 5, 0x100 6, 0x008 7, 0x010 8, 0x020 9, 0x001 *, 0x002 0, 0x004 #
	uint16_t keypad = 0x0fff;
};

// what the game writes to the cabinet
struct SeattleOutputs
{
	uint8_t wheel_motor = 0;    // output mode 4: the wheel motor, a signed byte
	int8_t wheel_force = 0;     // (MAME's m_wheel_force = ~motor)
	uint16_t lamps = 0;         // output mode 5 (Flagstaff: the wheel board's 16)
	uint8_t status_leds = 0;
	uint64_t motor_writes = 0;
};

// the board's two forms here: the Seattle with the widget board (California Speed) and the Flagstaff (San Francisco Rush,
// San Francisco Rush The Rock): R5000 at 200 MHz, a second texture unit with its own 4 MB, the analog inputs at CS2, the
// Ethernet chip on the bus, Atari's CAGE for the sound, a wheel board on the I/O ASIC
// and the Vegas board's Denver form (San Francisco Rush 2049, machine/vegas.h): another system controller, CPU, graphics
// chip and sound board around the same I/O ASIC, Ethernet chip and disk
// and the Vegas board with Midway's own SIO (CART Fury Championship Racing): the same but for the DCS2 sound board with its
// boot ROM (an ADSP-2104 with 4 MB) and the converter's addressing, and without the Denver's serial ports
enum class SeattleBoard : uint8_t { Widget, Flagstaff, Denver, Vegas };

class Seattle
{
public:
	explicit Seattle(SeattleBoard board = SeattleBoard::Widget);
	static SeattleBoard board_of(const std::string &version)
	{
		return version.rfind("cartfury", 0) == 0 ? SeattleBoard::Vegas : version.rfind("sf2049", 0) == 0 ? SeattleBoard::Denver : version.rfind("sfrush", 0) == 0 ? SeattleBoard::Flagstaff : SeattleBoard::Widget;
	}
	SeattleBoard board() const { return m_board; }
	bool flagstaff() const { return m_board == SeattleBoard::Flagstaff; }
	bool denver() const { return m_board == SeattleBoard::Denver; }
	bool fury() const { return m_board == SeattleBoard::Vegas; }     // (CART Fury: machine/fury.h)
	bool vegas_class() const { return denver() || fury(); }          // (the Nile, the RM7000 and the Voodoo 3)
	bool is_rock() const { return m_version.rfind("sfrushrk", 0) == 0; }
	bool is_se() const { return m_version.rfind("sf2049se", 0) == 0; }   // (San Francisco Rush 2049: Special Edition)
	const std::string &version() const { return m_version; }
	~Seattle();

	// version "calspeed-2.1a" (calspeed), "calspeed-1.0r8" (calspeeda), "calspeed-1.0r7a" (calspeedb): the zip is MAME's
	// calspeed set (boot ROM, sound ROM), the CHD the game's disk (roms/calspeed/<name>.chd beside the zip in MAME's layout)
	bool load(const std::string &zip_path, const std::string &chd_path, const std::string &version, std::string &err);
	void reset();
	// emulate until the screen's next VBLANK begins; false if nothing was shown yet
	bool run_frame();

	SeattleInputs inputs;
	SeattleOutputs outputs;

	// the picture the Voodoo shows (0x00RRGGBB)
	const uint32_t *frame() const { return m_frame.data(); }
	int frame_w() const { return m_frame_w; }
	int frame_h() const { return m_frame_h; }
	int frame_stride() const { return FRAME_STRIDE; }
	static constexpr int FRAME_STRIDE = 1024;
	double refresh_hz() const;
	uint64_t frames() const { return m_frames; }
	double emu_seconds() const { return m_sched->time().as_double(); }

	std::function<void(const int16_t *, int frames, double rate)> on_audio;
	// The same sound before the board's own stereo mix: the channels as the board has them, `channels` samples a frame
	// (San Francisco Rush's CAGE four, Rush 2049's Denver board two, four or six as its program sets it, California Speed's
	// two: left, right), and audio_layout() says which speaker of the cabinet each is - surround::Mixer makes stereo or 5.1
	// of them. Both callbacks may be set; on_audio stays as it was.
	std::function<void(const int16_t *samples, int channels, int frames, double rate)> on_audio_n;
	const surround::Layout &audio_layout() const { return flagstaff() ? surround::CAGE : denver() ? surround::DENVER : surround::STEREO; }

	// NVRAM: the CMOS (0x20000 bytes), the PIC's 256 bytes; the disk's written sectors are kept apart (disk_overlay)
	std::vector<uint8_t> cmos_image() const;
	void set_cmos_image(const std::vector<uint8_t> &d);
	// the save as a folder, as MAME keeps it: "nvram" (the CMOS), "ioasic" (the PIC's memory) and "disk.dif" (the sectors
	// the game wrote to its disk: each a 4-byte LBA and 512 bytes). load_nvram: false when none of them was there.
	bool load_nvram(const std::string &dir);
	bool save_nvram(const std::string &dir) const;
	// Linked cabinets: the widget board's Ethernet (the SMC91C94, seattle.cpp) on the room's transport, the V-Unit games'
	// (machine/vunit_comm.h: one game hosts, the others join; docs/NETWORK.md). Started by the program; while it is
	// active every frame the game sends goes to the other cabinets and theirs come in, polled every millisecond of the
	// game's time. Counts for the tests.
	VunitComm link;
	// The board's serial number (the PIC's), moved by this many tens: set before load(), or by set_serial before reset().
	// The game makes its Ethernet address from it (00:A0:AF and three bytes of the serial): two cabinets with the same
	// serial have the same address, and each takes the other's frames for its own - linked cabinets need their own.
	uint32_t serial_offset = 0;
	void set_serial(uint32_t offset) { serial_offset = offset; pic_generate_serial(); }
	uint64_t ether_frames_out = 0, ether_frames_in = 0, ether_frames_dropped = 0;
	uint64_t ether_waits = 0, ether_catchups = 0;   // (pictures a sender's frames were held for one more; two given at once)
	bool ether_paced = true;   // (tests: false hands every frame to the chip as it arrives)
	FILE *ether_log = nullptr;   // (tests: every frame sent and taken, its time and bytes)
	// the CMOS's words, for the operator options the game program writes into it before a start (machine/calspeed_options.h)
	uint32_t *cmos_words() { return m_cmos.data(); }

	mips::Mips3 &cpu() { return *m_cpu; }
	Cage *cage() { return m_cage.get(); }   // the Flagstaff's sound board (nullptr on the other, which has dcs())
	Dcs2 *dcs() { return m_dcs.get(); }   // the sound board (its ADSP-2115: recompiled as the other games' sound programs)
	voodoo1_device &voodoo() { return *m_voodoo; }
	PciIde &ide() { return *m_ide; }
	msched::scheduler &sched() { return *m_sched; }
	uint32_t peek32(uint32_t phys);
	uint8_t *ram() { return m_ram.data(); }
	size_t ram_size() const { return m_ram.size(); }
	std::string stopped_reason() const;
	std::string debug_state() const;   // (tests) the PCI stall, the CPU's suspension, interrupt lines
	uint64_t unmapped_reads = 0, unmapped_writes = 0;
	bool trace_unmapped = false;
	bool fixed_clock = false;
	int64_t fixed_time = 0;   // (with it: the time the clocks start from, 0 their fixed date - to compare with a run of MAME)
	bool trace_io = false;     // print the sound (DCS) and disk (IDE) traffic with times, to compare with MAME (tools: --trace-io)

	// ---- the PC version's changes to the game (2.1a; docs/CALSPEED.md "The game's code") ----
	// Widescreen: `columns` more of the world on each side of the 512 (0: the cabinet's 4:3). The game's projection is
	// widened at its entry (set_projection, 0x80024A10): the field of view and the width by (512 + 2 columns) / 512, the
	// x offset by -columns, so scale and centre stay and the game sends the margins. Any time; the next 3D picture has it.
	void set_wide_columns(int columns) { m_wide_columns = columns < 0 ? 0 : columns; }
	int wide_columns() const { return m_wide_columns; }
	// Full detail at any distance: the cars' models are drawn at their first level of detail (draw_car, 0x8004F214, picks
	// the first level whose distance lies beyond the car; the first level's distance is made endless while on, the game's
	// own given back when off). Past the last level the game draws no car at all (3000 / 4300 units): with this on every
	// car is drawn at any distance.
	bool no_lod = false;
	// San Francisco Rush, The Rock: the cars are drawn before the other sorted objects, so that a ray of light between
	// the camera and a car does not cut the car away (hook_rush_sort)
	bool rush_solid_first = false;
	// San Francisco Rush: the announcer at the start finishes his comment (the game stops him after four seconds; rush.cpp)
	bool rush_full_announcer = false;
	// San Francisco Rush, The Rock: on the car selection with the music button held the lamps of View 2 and View 3 blink, the
	// buttons that set something there; the game blinks View 1 and View 2 (rush.cpp)
	bool rush_view_lamps = false;
	// The sound board beside the machine's schedule (emu/side_clock.h): 0 in it as MAME's, 1 beside it on its own thread,
	// 2 beside it without the thread (tests: the same to the bit as 1). Before load().
	int sound_thread = 0;
	// San Francisco Rush, The Rock: the level of what the announcer says in a race, 100 to 400 % of the game's (rush.cpp); after load
	void set_rush_announcer_level(int percent);
	// Rush 2049: the level of the music, percent of the game's; heard from the next piece on (Dcs2::music_level)
	void set_music_level(int percent);
	// The extra work of these changes (more cars, more detail, more of the world at the sides) takes the board's CPU longer
	// than its frame: the race drew 40 % fewer pictures with no_lod at the board's clock. While a race runs with a change
	// on, the CPU gets twice its instructions in the same time (Mips3::overclock_q4; 1.5 times was enough, measured
	// 17 Dec 2026), as the V-Unit games' auto_overclock, and the Voodoo takes no time for the pixels of the widescreen's
	// margins (voodoo1_device::set_pixel_time). Off: the board's clock.
	bool auto_overclock = true;
	// A game picture every frame in the race. The game draws as fast as the board lets it: on the board a picture every
	// second frame, in busy scenes every third (docs/CALSPEED.md "Performance"), and its own clock, not the pictures,
	// moves the race. While a race runs, the board works four times as fast between two refreshes - the CPU's
	// instructions (Mips3::overclock_q4 16) and the Voodoo's time for what it works off (voodoo1_device::set_work_time) -
	// so the picture is done before every vblank; the refresh, the timers and the game's clock stay the board's. Four
	// times: at three, one picture in 300 still took two frames; at six and eight single pictures took longer (18 Dec
	// 2026). Goes before auto_overclock. Two things of the game were made for fewer pictures and go with it:
	// - The computer's cars are moved every second frame only (five of the nine a turn, 8001BD5C). For every picture the
	//   game carries their position on to the picture's time, but not their turn - a car rolling through the air turned
	//   30 times a second - and for a car in the air with the speed it last drove at, which threw it forward and back by
	//   17 units every frame. hook_car_pose carries the turn on as well, and a car in the air by its own movement. (With
	//   a picture every second frame every picture shows the same one of the two.)
	// - The corners of the 3D view are rounded to an eighth of a pixel before the textures' slopes are worked out. On the
	//   sky, whose far edge is almost infinitely far away, that moved the clouds by up to a third of a pixel to and fro
	//   from one picture to the next. hook_fine_corners makes the step 1/1024.
	// - The scenery that moves (Monterey Bay's windsurfers) is played from keyframes, one every 2 to 5 frames (each object
	//   draws its number when the track is set up, 80021110), with nothing in between: a windsurfer stood for up to five
	//   pictures and then jumped 65 units. hook_scene_key and hook_scene_pose draw it on its way from the keyframe before
	//   to the one the game has set, by the part of the keyframe's time that has gone (the user, 21 Dec 2026).
	bool full_rate = false;
	// (the attract mode without full_rate for now: the game program sets it where this PC does not manage its pictures)
	bool attract_half = false;
	// The game's copy routine (8007FF40, a megabyte a frame in a race: a sixth of the CPU's instructions) copies eight
	// bytes per turn of a six-instruction loop. The turns the CPU would run one after the other anyway - plain memory on
	// both sides, cycles left in the slice - are done as one copy, with the registers, the cycles and the block count as
	// after those turns; the last turn and everything else is the game's code. false: every turn as code (tests).
	bool fast_copy = true;
	// The player races, from the start lights to the race's end, by the game's phase (below; the attract mode's demo race is
	// 0 to 2). Measured on all 14 tracks and in continued races, 19 Dec 2026. (Not by the words used until then: 0x806E1DF8 == 3
	// with 0x806E3C70 set is not true on Monterey Bay, Highway 1, Yosemite and Mt Shasta and only later in the race on San
	// Diego and Mojave Desert - no picture every frame, the HUD in the middle, no Modern force feedback there. 0x806E3EF4 is 1
	// only in a game started from the attract mode, 0x800FA528 stays 0 always.)
	bool racing() const { if (fury()) return fury_racing(); if (denver()) return r49_racing(); if (flagstaff()) { const uint32_t s = rush_state(); return (s == 3 || s == 4 || s == 8 || s == 9) && !rush_demo(); } const uint32_t p = phase(); return p == 11 || p == 12 || p == 13 || p == 15; }
	// A selection screen chosen with the wheel is on, and what is chosen there (input/wheel_steps.h). California Speed
	// 2.1a, found by comparing the RAM with the wheel at several places: phase 4 the track (0x80701D94: 0 to 14, 7 the
	// middle), 6 the car (0x803B57BC: 0 to 9), 7 the transmission (0x80701D98).
	WheelChoice wheel_choice() const
	{
		if (flagstaff()) return rush_wheel_choice();
		if (denver()) return r49_wheel_choice();
		if (fury()) return fury_wheel_choice();
		WheelChoice w;
		const uint32_t p = phase();
		if (m_version != "calspeed-2.1a" || (p != 4 && p != 6 && p != 7)) return w;
		w.up = true; w.screen = p;
		w.chosen = ram32(p == 4 ? 0x80701D94u : p == 6 ? 0x803B57BCu : 0x80701D98u);
		if (p == 4) w.shared = 14.7f;   // (linked cabinets choose one track, the first gas's; the time measured, 27 December 2026)
		return w;
	}
	// The game's phase (80019C28 sets it; 8001E1D8's table runs it): 11 the start lights, 12 the race, 15 over the finish line and 13 out of time
	// - racing() stays true in both for some seconds, the 3D picture goes on - 16 the initials, 2 the records, 4 the track
	// selection.
	uint32_t phase() const { return flagstaff() || vegas_class() ? 0 : ram32(0x80701D80); }
	// The race's HUD is drawn: racing() and phase 10, which a linked race has before the start lights (it waits for the other
	// cabinets there, the HUD already up - its first pictures had the HUD at the 4:3 places, the user, 20 Dec 2026). Alone the
	// game goes from 9 to 11.
	bool every_picture() const;
	bool hud_up() const { if (vegas_class()) return racing(); if (flagstaff()) return (racing() || rush_demo()) && rush_hud(); return racing() || phase() == 10; }
	bool race_over() const { if (fury()) return fury_over(); if (denver()) return r49_state() == 9; if (flagstaff()) return rush_state() == 4 && !rush_demo(); return racing() && (phase() == 15 || phase() == 13); }
	// the attract mode is on (a coin and START begin a game): California Speed's phases below the track selection's, Rush's
	// state 0 (its demo races too)
	bool in_attract() const { return fury() ? fury_state() < 0x2c /* fury.h Attract */ : denver() ? r49_state() == 0 : flagstaff() ? rush_state() == 0 : phase() < 4; }
	// a screen with a flat picture over a race's end (California Speed's initials: voodoo_gpu.h set_flat_screen)
	bool flat_screen() const { return !flagstaff() && !vegas_class() && phase() == 16; }
	// San Francisco Rush, The Rock (rush.cpp, docs/RUSH.md): the game's own state (rush.h rush_state; ~0 while its program
	// is not in memory), and whether a demo race of the attract mode runs
	uint32_t rush_state() const;
	bool rush_demo() const;
	bool rush_hud() const;
	bool rush_loaded() const;
	uint8_t rush_pedal(int index) const;   // (while the power-up runs)
	// San Francisco Rush 2049 (rush2049.cpp, docs/RUSH2049.md): the game's own state (rush2049.h r49::state; ~0 while its
	// program is not in memory); the player races (the count-down, the race and its end)
	bool r49_loaded() const;
	uint32_t r49_state() const;
	bool r49_racing() const;
	// CART Fury (fury.cpp, docs/CARTFURY.md)
	bool fury_loaded() const;
	uint32_t fury_state() const;   // (fury.h kState; ~0 while the program is not in memory)
	bool fury_racing() const;      // (the race and its end, alone, linked, in the season and the simulation)
	bool fury_over() const;        // (the player's race has ended, the picture goes on)
	// CART Fury's operator adjustments (cartfury_options.h), when the game has read its save: `first`: there was none yet
	std::function<void(uint32_t (&v)[75], bool first)> fury_adjust;
	const r49::Table &r49_table() const { return *m_r49; }   // (the running program's addresses; set once the game is loaded)
	int rush_pedal_travel(int i) const;
	bool skip_wheel_test = false;          // (the power-up's wheel test left out when the save has the calibration)
	// Rush's objects, each with a draw distance of its own: drawn up to this many times it (1: the cabinet's)
	float draw_distance = 1.0f;
	// Rush, The Rock, Rush 2049: an object fades in over the last part of what draw_distance adds to its own distance (GPU
	// renderer; fade_object)
	bool distance_fade = false;
	// Rush's place among linked cabinets, 0 to 7 (its car's colour); -1: the one in its options
	int link_node = -1;
	// Rush and The Rock: View 3 on the car selection takes the next of the eight car colours, for this game, as long as no
	// other cabinet is in the race (linked cabinets keep theirs: the colour is the cabinet's place among them). rush.cpp,
	// hook_rush_car_sel.
	bool colour_pick = false;
	// (tests: the wheel calibration's stand-in, analog_port_w - its offset, whether it is over, what the game last read of each input)
	int wheel_offset() const { return m_wheel_offset; }
	bool wheel_calibrated() const { return m_wheel_calibrated; }
	uint8_t analog_seen(int index) const { return m_analog_seen[index & 7]; }
	// the game's code where the changes go in is the 2.1a program (checked by its words); false: another program
	bool enhancements_supported();
	// the CPU calls these at the entries (mips3 PC hooks, installed by load)
	void hook_set_projection();
	void hook_draw_car();
	void hook_small_triangle(float sign);
	void hook_net_retry();
	void hook_copy_loop();
	void hook_car_pose();
	void hook_fine_corners(int reg);
	void hook_fine_clipped();
	void hook_scene_key();
	void hook_scene_wrap();
	void hook_scene_pose();
	void hook_rush_windows();
	void hook_rush_clipped();
	void hook_rush_level();
	void hook_rush_bonnet(); void rush_bonnet_off();
	bool m_rush_bonnet = false; uint32_t m_rush_wide[3] = {};   // (the bonnet is being drawn, and the window's words as they were)
	void hook_rush_draw();
	void hook_r49_draw();
	void fade_object(float x, float y, float z, float own);
	void fade_off();
	bool m_faded = false;                  // (the object being drawn has a mark)
	void hook_rush_sort();
	void hook_rush_car_sel();
	void hook_rush_model();
	void hook_r49_windows();
	void hook_r49_levels();
	void hook_r49_wait(uint32_t at, const uint32_t *code, int words);
	void skip_turns(int words);
	void hook_fury_level();
	void hook_fury_camera();
	void hook_fury_level_end();
	void hook_fury_wait();
	void hook_fury_save();

private:
	void rush_install();
	void rush_frame();
	void r49_install();
	void r49_frame();
	WheelChoice r49_wheel_choice() const;
	const r49::Table *m_r49 = nullptr;
	void fury_install();
	WheelChoice fury_wheel_choice() const;
	void fury_sectors();
	bool m_fury_wide = false; uint32_t m_fury_detail = 100;         // (CART Fury: the level is being drawn with the widescreen's picture; the game's own detail)
	bool m_r49_wide = false; int m_r49_sprite = 0; uint32_t m_r49_dust = 0;                                        // (Rush 2049's window has the widescreen's rectangles)
	uint32_t m_rush_tan = 0, m_rush_cos = 0, m_rush_tan_set = 0;   // (the window's own slope and cosine, and the slope set)
	uint32_t m_rush_sections = 0, m_rush_section_part = 0, m_rush_section_at = 0;   // (a menu's choices, RawWheelSection's second argument, the vblank they were asked for)
	WheelChoice rush_wheel_choice() const;
	bool m_rush_fields = false;                                     // (the game's fewest refreshes a picture set to 1)
	bool m_attract_seen = false;                                    // (every_picture: California Speed's power-up is over)
	int m_demo_frames = 0;                                          // (every_picture: how long the attract mode's demo race has run)
	bool rush_alone() const;
	int m_rush_colour = -1;                                         // (the colour chosen for this game, 0 to 7; -1: the cabinet's)
	bool m_rush_loading = false;                                    // (the selection's cars are being loaded, with room behind each)
	bool m_rush_reload = false; uint64_t m_rush_ra = 0;             // (LoadCars runs once more for the cars on the pads; where CarSel returns to)
	uint32_t m_rush_cars[6] = {}, m_rush_kept[7] = {};              // (the models loaded and the texture memory's use before the selection's cars; mem_count and the same before LoadCars ran again)
	int ram16(uint32_t va) const;
	int ram8(uint32_t va) const;
	// ---- the physical bus (CPU side) ----
	uint32_t bus_read(uint32_t pa, uint32_t mask);
	void bus_write(uint32_t pa, uint32_t data, uint32_t mask);
	void map_cpu_space();

	// ---- GT64010 ----
	uint32_t gt_reg_r(uint32_t off);
	void gt_reg_w(uint32_t off, uint32_t data, uint32_t mask);
	void gt_update_irqs();
	void gt_timer_cb(int which);
	void gt_perform_dma();
	int gt_dma_fetch_next(int which);
	uint32_t proc_window_start(int lo) const { return m_reg[lo] << 21; }
	uint32_t proc_window_end(int lo) const { return (((m_reg[lo] & ~0x7fu) | (m_reg[lo + 2] & 0x7f)) << 21) | 0x1fffff; }
	uint32_t sub_window_start(int proc_lo, int lo) const { return ((m_reg[proc_lo] & ~0x7fu) << 21) | ((m_reg[lo] & 0xff) << 20); }
	uint32_t sub_window_end(int proc_lo, int lo) const { return ((m_reg[proc_lo] & ~0x7fu) << 21) | ((m_reg[lo + 1] & 0xff) << 20) | 0xfffff; }
	// a DMA address: 0 cpu space, 1 PCI I/O, 2 PCI memory; -1 none
	int dma_space(uint32_t addr) const;
	uint32_t space_read32(int space, uint32_t addr);
	void space_write32(int space, uint32_t addr, uint32_t data);
	uint8_t space_read8(int space, uint32_t addr);
	void space_write8(int space, uint32_t addr, uint8_t data);
public:
	void pci_stall(int state);
private:

	// ---- PCI ----
	uint32_t pci_config_read(uint32_t addr, uint32_t mask);
	void pci_config_write(uint32_t addr, uint32_t data, uint32_t mask);
	uint32_t pci_mem_read(uint32_t addr, uint32_t mask);
	void pci_mem_write(uint32_t addr, uint32_t data, uint32_t mask);
	uint32_t pci_io_read(uint32_t addr, uint32_t mask);
	void pci_io_write(uint32_t addr, uint32_t data, uint32_t mask);
	struct PciFunc { uint32_t main_id, pclass, subsystem; uint8_t revision; uint16_t command = 0, command_mask = 0x01bf, status = 0; uint8_t intr_line = 0xff, intr_pin = 0; };
	PciFunc m_gt_pci{ 0x11ab0146, 0x060000, 0, 0x03 }, m_vd_pci{ 0x121a0001, 0x000000, 0, 0x02 };
	uint32_t m_vd_bar0 = 0xffffffff;   // (MAME's bank adr starts at -1: unmapped)
	uint32_t m_vd_pcictrl[8] = {};
	uint32_t m_config_address = 0;
	uint32_t generic_config_read(PciFunc &f, int reg);
	void generic_config_write(PciFunc &f, int reg, uint32_t data, uint32_t mask);

	// ---- the board's own registers (CS3) ----
	uint32_t cs_read(int cs, uint32_t off, uint32_t mask);
	void cs_write(int cs, uint32_t off, uint32_t data, uint32_t mask);
	void update_vblank_irq();
	void vblank_assert(int state);
	void interrupt_config_w(uint32_t data, uint32_t mask);
	void update_widget_irq();
	void update_ethernet_irq();
	void wheel_board_w(uint32_t data);
	void analog_port_w(uint32_t data);
	void output_w(uint32_t data);

	// ---- I/O ASIC (midway_ioasic_device) ----
	uint32_t ioasic_r(uint32_t off);
	void ioasic_w(uint32_t off, uint32_t data, uint32_t mask);
	void ioasic_reset();
	void ioasic_update_irq();
	uint16_t ioasic_fifo_status() const;
	void ioasic_fifo_reset(int state);
	void ioasic_fifo_w(uint16_t data);
	uint16_t ioasic_fifo_r();
	void ioasic_fifo_changed();
	void pic_generate_serial();
	uint8_t pic_status_r();
	uint8_t pic_read();
	void pic_write(uint8_t data);
	void pic_reset();

	void set_irq(int line, int state);

	std::unique_ptr<msched::scheduler> m_sched;
	msched::exec_device *m_exec = nullptr;
	std::unique_ptr<mips::Mips3> m_cpu;
	std::unique_ptr<voodoo1_device> m_voodoo;
	std::unique_ptr<PciIde> m_ide;
	std::unique_ptr<ChdReader> m_chd;
	std::unique_ptr<Dcs2> m_dcs;
	std::unique_ptr<Cage> m_cage;
	std::unique_ptr<SideClock> m_side;      // (after the boards: its thread ends before they go)
	std::vector<uint8_t> m_cage_boot;       // the CAGE's boot ROM (0x80000 bytes)
	std::vector<uint32_t> m_cage_rom;       // ...and its sound ROMs (0x400000 words)
	const SeattleBoard m_board;
	struct GameSet;
	const GameSet *m_set = nullptr;         // (what differs between the games: seattle.cpp)
	static const GameSet kGameSets[];
	std::unique_ptr<SeattleSmc> m_smc;
	// the Denver board's own parts (machine/vegas.h); what it needs of the Ethernet chip, whose type seattle.cpp keeps
	friend struct SeattleVegas;
	std::unique_ptr<SeattleVegas> m_vegas;
	uint16_t smc_read(int off, uint16_t mask);
	void smc_write(int off, uint16_t data, uint16_t mask);
	void smc_reset();
	bool m_reset_wanted = false;   // (the timekeeper's watchdog: MAME's schedule_soft_reset, done between two time slices)
	msched::timer *m_link_timer = nullptr;
	void ether_send(const uint8_t *frame, int length);
	void ether_poll();
	uint8_t m_link_sender = 0;   // (this game's mark on its packets, the cabinet's number: the frames are put together again by it)
	uint16_t m_link_seq = 0;
	struct Partial { uint16_t seq = 0, length = 0; uint8_t have = 0, count = 0; uint32_t frame = 0; std::vector<uint8_t> data; };
	std::unordered_map<uint8_t, Partial> m_link_partial;
	struct Arrived { uint32_t frame; double at; std::vector<uint8_t> data; };   // (a whole frame, its sender's picture)
	std::unordered_map<uint8_t, std::deque<Arrived>> m_link_rx;
	std::deque<std::vector<uint8_t>> m_link_wire;   // (on their way into the chip: ether_wire)
	uint32_t m_vblanks = 0;
	void ether_deliver();
	void ether_wire();
	uint8_t m_link_own[6] = {};   // (this game's Ethernet address, from its own frames)
	std::unordered_map<uint8_t, std::vector<uint8_t>> m_link_answer;   // (the last answer of each car to a message)
	void ether_answer_late();
	// START with linked cabinets: one at a time opens a race, the host decides (link_start_button)
	enum class StartButton : uint8_t { Free, Waiting, Given, Passed } m_start_button = StartButton::Free;
	uint32_t m_start_at = 0, m_start_joined = 0, m_start_given_at = 0;
	uint8_t m_start_given = 0;   // (host: the cabinet that may open a race, 0 nobody)
	bool m_start_mine = false;
	void link_start_message(uint8_t what, uint8_t cabinet);
	void link_start_button();
	bool link_start_waits() const;
	bool link_start_held() const;
	uint32_t link_start_input(uint32_t system) const;

	std::vector<uint8_t> m_ram;             // SIMM 0: 8 MB
	std::vector<uint8_t> m_rom;             // boot ROM, 512 KB at 0x1fc00000
	std::vector<uint8_t> m_update;          // the update region, 1 MB of 0xff at 0x1fd00000
	std::vector<uint16_t> m_dcs_rom;
	std::vector<uint32_t> m_cmos;           // 0x8000 words
	std::string m_version;

	// GT64010
	uint32_t m_reg[0xd00 / 4] = {};
	struct GtTimer { msched::timer *timer = nullptr; uint32_t count = 0; uint8_t active = 0; };
	GtTimer m_gt_timer[4];
	msched::timer *m_dma_timer = nullptr;
	int m_dma_active = 0, m_last_dma = 0;
	int m_irq_state = 0;
	uint32_t m_irq_pending = 0;
	int m_pci_stall_state = 0, m_retry_count = 0, m_pci_cpu_stalled = 0;
	struct StalledWrite { uint32_t addr, data, mask; };
	std::vector<StalledWrite> m_stall_writes;   // (MAME keeps two; calspeed lets two through before the CPU stops)
	struct Window { uint32_t lo = 1, hi = 0; bool contains(uint32_t a) const { return a >= lo && a <= hi; } };
	Window m_win_regs, m_win_ras[4], m_win_cs[4], m_win_pci_io, m_win_mem0, m_win_mem1;
	struct DmaMap { uint32_t low = 0xffffffff, high = 0; int space = -1; };
	DmaMap m_dma_map[7];

	// seattle_state
	uint32_t m_interrupt_enable = 0, m_interrupt_config = 0, m_asic_reset = 0;
	uint8_t m_ethernet_irq_state = 0, m_vblank_irq_num = 0, m_vblank_latch = 0, m_vblank_state = 0;
	uint8_t m_pending_analog_read = 0, m_status_leds = 0;
	uint32_t m_cmos_write_enabled = 0;
	uint16_t m_output_last = 0;
	uint8_t m_output_mode = 0;
	int8_t m_wheel_force = 0;
	int m_wheel_offset = 0;
	bool m_wheel_calibrated = false, m_wheel_power_up = false;   // (the power-up's wheel test: over / the game's phase seen at 0)
	uint8_t m_analog_seen[8] = {};
	uint8_t m_ethernet_irq_num = 0;   // (Flagstaff)
	uint8_t m_widget_ethernet_addr = 0, m_widget_irq_num = 0, m_widget_irq_mask = 0;
	int m_line_state[6] = {};

	// What the sound board has for the machine while it runs beside it (sound_thread): kept until the board stands still and
	// handed over by side_deliver
	struct SoundBlock { std::vector<int16_t> samples; int channels = 0, frames = 0; double rate = 0; };   // (channels 0: on_audio's stereo)
	std::vector<SoundBlock> m_side_blocks;
	size_t m_side_blocks_used = 0;
	bool m_side_irq_due = false;
	bool board_running() const;   // (the caller is the board itself, in its own time)
	void side_deliver();
	void sound_out(const int16_t *s, int channels, int frames, double rate);
	void sound_irq(uint16_t mask, uint16_t bits);

	// I/O ASIC
	uint32_t m_io_reg[16] = {};
	bool m_io_shuffle_active = false;
	uint16_t m_io_sound_irq = 0x0080, m_board_sound_irq = 0x0080;   // (the board's own, until it is handed over)
	bool m_io_fifo_empty = true;   // (the FIFO as the interrupts see it, likewise)
	int m_io_irq_state = 0;
	static constexpr int FIFO_SIZE = 512;
	uint16_t m_fifo[FIFO_SIZE] = {};
	uint32_t m_fifo_in = 0, m_fifo_out = 0, m_fifo_bytes = 0;
	int m_force_fifo_full = 0;
	uint32_t m_fifo_force_empty_pc = 0;
	int m_wide_columns = 0;
	std::unordered_map<uint32_t, uint32_t> m_lod_dist;   // car record -> its first level's own distance (float bits)
	bool m_car_drawn = false;                            // the game draws a car (hook_small_triangle)
	struct CarMoves { uint32_t time = 0, step = 0; float now[9] = {}, before[9] = {}, at[3] = {}, was[3] = {}; };
	std::unordered_map<uint32_t, CarMoves> m_car_moves;  // car record -> its orientation and place after its last two moves
	// a node of a model played from keyframes: its place and angles (node + 34, + 28) of the keyframe before and of the one
	// the game sets it to (set: that one's words), and whether the model's update of this turn has set it
	struct SceneNode { uint32_t node = 0; float before[6] = {}, now[6] = {}; uint32_t set[6] = {}; bool seen = false; };
	// (wrapped: the keyframes started again in this update; stepped: a keyframe was set in it; since: the frames since
	// then, of the span a keyframe takes)
	struct SceneModel { std::vector<SceneNode> nodes; bool wrapped = false, stepped = false; float since = 0, span = 1; };
	std::unordered_map<uint32_t, SceneModel> m_scene_moves;   // model -> its nodes
	uint32_t ram32(uint32_t va) const;
	void set_ram32(uint32_t va, uint32_t v);
	uint8_t m_pic_data[16] = {}, m_pic_buffer[16] = {}, m_pic_nvram[256] = {}, m_pic_time_buf[8] = {};
	uint16_t m_pic_latch = 0;
	msched::attotime m_pic_latch_expire;
	uint8_t m_pic_state = 0, m_pic_index = 0, m_pic_total = 0, m_pic_nvram_addr = 0, m_pic_time_index = 0;
	bool m_pic_time_just_written = false;
	msched::timer *m_pic_time_timer = nullptr;

	// the picture
	std::vector<uint32_t> m_frame;
	int m_frame_w = 640, m_frame_h = 480;
	bool m_frame_done = false, m_shown = false;
	uint64_t m_frames = 0;
	uint64_t m_vd_writes[4] = {};
};

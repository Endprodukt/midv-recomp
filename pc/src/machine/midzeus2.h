// Midway Zeus 2 board (Cruis'n Exotica, 1999): TMS320C32 at 60 MHz, the Zeus 2 graphics chip, DCS2 sound on an ADSP-2104,
// Midway's I/O ASIC with the security PIC, an M48T35 timekeeper, a FireWire link (TSB12LV01A + IBM21S851) for linked
// cabinets. Hardware behaviour follows MAME's midzeus.cpp (BSD-3-Clause, copyright-holders: Aaron Giles) and the devices
// it uses (midwayic.cpp, timekpr.cpp, tsb12lv01a.cpp, ibm21s850.cpp, video/zeus2.cpp); this is a standalone
// re-implementation for the PC port. A machine of its own beside MidVUnit: the boards share the CPU core and the sound
// board's code, nothing else.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../cpu/tms320c3x/tms320c3x.h"
#include "../emu/mame_sched.h"
#include "../emu/mame_screen.h"

class zeus2_device;
struct zeus2_gpu_sink;
class Dcs2;

// Everything the host feeds into the machine, as MAME's crusnexo input ports read (active low unless said otherwise)
struct ZeusInputs
{
	uint16_t dips   = 0xffff;   // DS1: USA, coin mode 1, test off, dedicated, motion off, stand up, 32M ROMs, link off, master
	uint16_t system = 0xffff;   // coins, starts, slam, test (0x10), service, volume, coin door, bill
	uint16_t in1    = 0xffff;   // radio (0x02), views 1-4 (0x10..0x80); bits 8-11 are the gear (below)
	int      gear   = 0;        // 0 neutral, 1..4: the H shifter's gears 1-4 (IN1 bits 8-11, active high)
	uint16_t keypad = 0xffff;   // KEYPAD, active low: 3 1 2 . 6 4 5 . 9 7 8 . # * 0
	uint8_t  wheel  = 0x80;     // ANALOG3, 0x10..0xf0
	uint8_t  gas    = 0x00;     // ANALOG2
	uint8_t  brake  = 0x00;     // ANALOG1
};

// what the game writes to the cabinet (MAME's outputs)
struct ZeusOutputs
{
	uint8_t wheel_motor = 0;
	uint8_t lamps = 0;
	uint8_t digits[7] = {};
	uint32_t leds = 0;          // the tachometer's 24 LEDs
};

class MidZeus2
{
public:
	MidZeus2();
	~MidZeus2();

	// version: "exotica-2.4" (crusnexo), "exotica-2.0" (crusnexoa), "exotica-1.6" (crusnexob), "exotica-1.3" (crusnexoc),
	// "exotica-1.0b8764" (crusnexod), "exotica-1.0b8643" (crusnexoe). The zip is MAME's merged crusnexo set.
	bool load_roms(const std::string &zip_path, const std::string &version, std::string &err);
	void reset();
	// emulate until the screen's next VBLANK begins (a picture is finished); false if nothing was shown yet
	bool run_frame();

	ZeusInputs inputs;
	ZeusOutputs outputs;
	bool fixed_clock = false;   // the clocks read a fixed date (runs repeat)
	// A correction of the game's program (on unless switched off before reset()): the blink of the item chosen on a menu
	// screen (MANUAL / AUTO on the transmission screen: 8 times two palettes, 6 pictures each) ends when its object no
	// longer is that item. The game goes on to the next screen before the blink is over and gives the object's place to
	// the next screen's objects - on the car selection a block of the floor, which then keeps the blink's green palette
	// (a palette of 36 colours on a texture of 55: green noise in the floor). See find_menu_blink().
	bool fix_menu_blink = true;

	// the picture: the visible area of the CRTC as the game programmed it (always MAME's)
	// The picture to show (the PC version's settings, zeus2_device::set_display): `scale` times the resolution and
	// `margin` columns more of the world on each side. Scale 1, margin 0: the picture above.
	void set_display(int scale, int margin);
	// the GPU renderer (src/video/zeus2_gpu.h): told everything the board draws; nullptr: none
	void set_gpu(zeus2_gpu_sink *g);
	zeus2_device &zeus_device() { return *m_zeus; }
	const uint32_t *display_rgb() const;
	int display_w() const;
	int display_h() const;
	int display_stride() const;
	void set_hud_spread(float f);   // 0 = HUD in the 4:3 centre, 1 = at the screen edges (with the margin)
	// Widescreen: the game's object screen test (find_wide_cull) lets objects through up to `columns` beyond each side
	// of its 512 columns, so the margins are filled; 0 = the game's own test.
	void set_wide_cull(int columns) { m_wide_cull = std::max(0, columns); }
	int screen_w() const { return m_vis_w; }
	int screen_h() const { return m_vis_h; }
	static constexpr int FRAME_STRIDE = 1024;
	const uint32_t *frame_rgb() const { return m_frame.data(); }   // 0x00RRGGBB
	double refresh_hz() const;
	uint64_t frames() const { return m_frames; }
	double emu_seconds() const { return m_sched->time().as_double(); }

	// sound: stereo frames (left, right) at 'rate'
	std::function<void(const int16_t *, int frames, double rate)> on_audio;

	// NVRAM as MAME keeps it: the files "nvram" (the ZPRAM, 0x20000 x 32 bits), "m48t35" (32 KB), "ioasic" (the PIC's 256 bytes)
	bool load_nvram(const std::string &dir);
	bool save_nvram(const std::string &dir) const;

	// diagnostics
	tms320c3x_device &cpu_debug() { return *m_cpu; }
	uint32_t peek(uint32_t a);
	void poke(uint32_t a, uint32_t v);   // (testing: a RAM word, as the program would write it)
	// The operator's adjustments (the service menu's ADJUSTMENTS MENU): adjustment n in the timekeeper's RAM at 4n, four
	// bytes, the highest first (the game's D909 / D92A). At its start the game puts any value outside its range back to
	// the default. Used by the game program for the launcher's Game settings (Settings::adjustments_exotica).
	uint32_t adjustment(int n) const;
	void set_adjustment(int n, uint32_t v);
	uint64_t cpu_cycles() const { return m_exec->total_cycles(); }   // (since the CPU's last reset)
	Dcs2 *dcs() { return m_dcs.get(); }
	zeus2_device &zeus() { return *m_zeus; }

private:
	// bus
	static uint32_t bus_read_thunk(void *c, offs_t a) { return static_cast<MidZeus2 *>(c)->bus_read(a); }
	static void bus_write_thunk(void *c, offs_t a, uint32_t d) { static_cast<MidZeus2 *>(c)->bus_write(a, d); }
	uint32_t bus_read(offs_t a);
	void bus_write(offs_t a, uint32_t d);
	void map_bank();
	msched::attotime now() const { return m_sched->time(); }

	// the TMS320C32's peripheral registers (MAME's tms320c32_control_r / _w)
	uint32_t c32_control_r(uint32_t off);
	void c32_control_w(uint32_t off, uint32_t data);

	// disk ASIC JR, disk ASIC
	uint32_t disk_asic_jr_r(uint32_t off);
	void disk_asic_jr_w(uint32_t off, uint32_t data);
	uint32_t disk_asic_r(uint32_t off);
	void disk_asic_w(uint32_t off, uint32_t data);

	// I/O ASIC and its PIC (midwayic.cpp)
	uint32_t ioasic_r(uint32_t off);
	void ioasic_w(uint32_t off, uint32_t data);
	void ioasic_update_irq();
	uint16_t ioasic_fifo_status() const;
	uint8_t pic_status_r();
	uint8_t pic_read();
	void pic_write(uint8_t data);
	void pic_generate_serial();

	// M48T35 timekeeper (timekpr.cpp)
	uint8_t tk_read(uint32_t off);
	void tk_write(uint32_t off, uint8_t data);
	void tk_tick();
	void tk_counters_to_ram();
	void tk_counters_from_ram();

	// FireWire link (tsb12lv01a.cpp) and PHY (ibm21s850.cpp)
	uint32_t fw_read(uint32_t off);
	void fw_write(uint32_t off, uint32_t data);
	void fw_check_interrupts();
	void fw_update_irq();
	void phy_reset_tick(int32_t param);

	// crusnexo's own
	void leds_w(uint32_t off, uint32_t data);
	uint32_t analog_r(uint32_t off);

	void vsync_changed(int state);
	void host_time(struct tm &t) const;

	std::unique_ptr<tms320c3x_device::bus_t> m_bus;
	std::unique_ptr<tms320c3x_device> m_cpu;
	std::unique_ptr<zeus2_device> m_zeus;
	std::unique_ptr<Dcs2> m_dcs;

	// memory
	std::vector<uint32_t> m_ram0, m_ram1;     // 0x000000 and 0x400000, 0x40000 words each
	std::vector<uint32_t> m_iram;             // the C32's 512 words at 0x87fe00 (the whole page 0x87f000 is backed)
	std::vector<uint32_t> m_maindata;         // 0xa00000-0xbfffff, and the RAM's image at reset
	std::vector<uint32_t> m_banked;           // 0xc00000-0xffffff: three banks of 0x400000 words
	std::vector<uint16_t> m_dcs_rom;
	std::vector<uint32_t> m_nvram;            // ZPRAM, 0x20000 words
	uint32_t m_unmapped_page[tms320c3x_device::PAGE_WORDS];
	int m_bank = 0;

	// time: MAME's scheduler (src/emu/mame_sched.h). The devices execute in MAME's order (the TMS320C32, then the sound
	// board's ADSP), and every timer MAME runs for this machine is there, as each one bounds the time slices.
	static constexpr uint32_t CPU_CLOCK = 60000000;   // XTAL(60'000'000); the TMS320C32 takes two clocks a cycle
	std::unique_ptr<msched::scheduler> m_sched;
	msched::exec_device *m_exec = nullptr;
	std::unique_ptr<msched::screen> m_screen;
	msched::timer *m_sound_update_timer = nullptr;   // sound_manager's update, 50 Hz
	msched::timer *m_c32_timer[2] = {};              // midzeus_state's m_timer (never fire: their elapsed time is the count)
	msched::timer *m_tk_timer = nullptr;             // the timekeeper's second
	msched::timer *m_tk_watchdog_timer = nullptr;
	msched::timer *m_phy_reset_timer = nullptr;      // the IBM21S851's reset circuit
	msched::timer *m_pic_time_timer = nullptr;       // the serial PIC2's time-write window
	uint64_t m_frames = 0;
	bool m_frame_done = false;

	// the menu blink (fix_menu_blink): the loop's head and the place after its first wait, and the object it blinks
	void find_menu_blink();
	bool menu_blink_hook();
	uint32_t m_blink_head = ~0u, m_blink_second = ~0u, m_blink_end = ~0u;
	uint32_t m_blink_obj = 0, m_blink_tex = 0, m_blink_model = 0;
	// the object screen test's left edge (the picture's centre column, 256) and right edge (511) (set_wide_cull)
	void find_wide_cull();
	void apply_wide_cull();
	uint32_t m_cull_centre = 0, m_cull_right = 0, m_cull_centre_word = 0, m_cull_right_word = 0;
	int m_wide_cull = 0;

	// the picture
	std::vector<uint32_t> m_frame;
	std::vector<uint32_t> m_hd_frame;   // (set_display)
	int m_hd_stride = 0;
	int m_vis_w = 512, m_vis_h = 400;
	bool m_shown = false;

	// board registers
	uint32_t m_c32_control[0x80] = {};
	uint32_t m_disk_asic_jr[0x10] = {};
	uint32_t m_disk_asic[0x10] = {};
	bool m_cmos_protected = true;
	int m_fw_int_enable = 0, m_fw_int = 0;
	uint8_t m_keypad_select = 0;
	uint8_t m_leds_select = 0;

	// I/O ASIC
	uint32_t m_io_reg[16] = {};
	bool m_io_shuffle_active = false;
	uint16_t m_io_sound_irq = 0x0080;
	bool m_io_irq = false;
	// its PIC (midway_serial_pic2_device and its base)
	uint8_t m_pic_data[16] = {};
	uint16_t m_pic_latch = 0;
	msched::attotime m_pic_latch_expire;
	uint8_t m_pic_state = 0, m_pic_index = 0, m_pic_total = 0, m_pic_nvram_addr = 0, m_pic_time_index = 0;
	uint8_t m_pic_buffer[0x10] = {};
	uint8_t m_pic_nvram[0x100] = {};
	uint8_t m_pic_time_buf[0x10] = {};
	bool m_pic_time_just_written = false;
	static constexpr int PIC_UPPER = 472, PIC_YEAROFFS = 99;

	// timekeeper
	std::vector<uint8_t> m_tk;
	uint8_t m_tk_control = 0, m_tk_seconds = 0, m_tk_minutes = 0, m_tk_hours = 0, m_tk_day = 0, m_tk_date = 0, m_tk_month = 0, m_tk_year = 0;

	// FireWire
	uint32_t m_fw_version = 0, m_fw_node_address = 0, m_fw_ctrl = 0, m_fw_int_status = 0, m_fw_int_mask = 0, m_fw_cycle_timer = 0;
	uint32_t m_fw_isoch_port_num = 0, m_fw_fifo_ctrl = 0, m_fw_diag_ctrl = 0, m_fw_phy_access = 0, m_fw_atf_status = 0, m_fw_itf_status = 0, m_fw_grf_status = 0;
	uint8_t m_phy_regs[0x10] = {};

	std::string m_version;
};

// Midway Zeus 2 board (Cruis'n Exotica) -- see midzeus2.h
#include "midzeus2.h"

#include "../audio/dcs2.h"
#include "../video/zeus2.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "../../third_party/miniz/miniz.h"

namespace {

// the I/O ASIC's registers (midwayic.cpp); Exotica's shuffle map is the standard one, the identity
enum
{
	IOASIC_PORT0, IOASIC_PORT1, IOASIC_PORT2, IOASIC_PORT3, IOASIC_UARTCONTROL, IOASIC_UARTOUT, IOASIC_UARTIN, IOASIC_COIN,
	IOASIC_SOUNDCTL, IOASIC_SOUNDOUT, IOASIC_SOUNDSTAT, IOASIC_SOUNDIN, IOASIC_PICOUT, IOASIC_PICIN, IOASIC_INTSTAT, IOASIC_INTCTL
};

// MAME's revisions of the set: the program ROMs (u10, u11; crusnexoe also u12, u13) that differ from the parent's
struct ExoticaSet { const char *version, *u10, *u11, *u12, *u13; };
const ExoticaSet kSets[] = {
	{"exotica-2.4", "cruisn_exotica_u10_rev_2.4.u10", "cruisn_exotica_u11_rev_2.4.u11", nullptr, nullptr},
	{"exotica-2.0", "crusnexoa/cruisn_exotica_u10_rev_2.0.u10", "crusnexoa/cruisn_exotica_u11_rev_2.0.u11", nullptr, nullptr},
	{"exotica-1.6", "crusnexob/cruisn_exotica_u10_rev_1.6.u10", "crusnexob/cruisn_exotica_u11_rev_1.6.u11", nullptr, nullptr},
	{"exotica-1.3", "crusnexoc/cruisn_exotica_u10_rev_1.3.u10", "crusnexoc/cruisn_exotica_u11_rev_1.3.u11", nullptr, nullptr},
	{"exotica-1.0b8764", "crusnexod/cruisn_exotica_u10_rev.1.0.u10", "crusnexod/cruisn_exotica_u11_rev.1.0.u11", nullptr, nullptr},
	{"exotica-1.0b8643", "crusnexoe/cruisin_exotica_u10_98bf_1-31-00_rev_1.0.u10", "crusnexoe/cruisin_exotica_u11_db5a_1-31-00_rev_1.0.u11",
	 "crusnexoe/cruisin_exotica_u12_8e33_1-31-00_rev_1.0.u12", "crusnexoe/cruisin_exotica_u13_2c9c_1-31-00_rev_1.0.u13"},
};

bool zip_entry(mz_zip_archive &z, const char *name, std::vector<uint8_t> &out)
{
	const int i = mz_zip_reader_locate_file(&z, name, nullptr, 0);
	if (i < 0) return false;
	size_t n = 0;
	void *p = mz_zip_reader_extract_to_heap(&z, uint32_t(i), &n, 0);
	if (!p) return false;
	out.assign(static_cast<uint8_t *>(p), static_cast<uint8_t *>(p) + n);
	mz_free(p);
	return true;
}

// ROM_LOAD32_WORD into a 32-bit LE region: the file's 16-bit words go to the low (hi = false) or high halves of the words
void load32_word(std::vector<uint32_t> &region, size_t first_word, const std::vector<uint8_t> &rom, bool hi)
{
	const size_t n = rom.size() / 2;
	for (size_t i = 0; i < n && first_word + i < region.size(); i++)
	{
		const uint32_t w = uint32_t(rom[2 * i]) | (uint32_t(rom[2 * i + 1]) << 8);
		uint32_t &d = region[first_word + i];
		d = hi ? (d & 0x0000ffffu) | (w << 16) : (d & 0xffff0000u) | w;
	}
}

uint8_t make_bcd(int v) { return uint8_t(((v / 10) << 4) | (v % 10)); }
uint8_t from_bcd(uint8_t v) { return uint8_t((v >> 4) * 10 + (v & 15)); }
int inc_bcd(uint8_t *data, int mask, int min, int max)
{
	int bcd = (*data + 1) & mask;
	int carry = 0;
	if ((bcd & 0x0f) > 9) { bcd &= 0xf0; bcd += 0x10; }
	if (bcd > max) { bcd = min; carry = 1; }
	*data = uint8_t((*data & ~mask) | (bcd & mask));
	return carry;
}

// the timekeeper's registers in its 32 KB (m48t35_device)
constexpr uint32_t TK_CONTROL = 0x7ff8, TK_SECONDS = 0x7ff9, TK_MINUTES = 0x7ffa, TK_HOURS = 0x7ffb, TK_DAY = 0x7ffc,
                   TK_DATE = 0x7ffd, TK_MONTH = 0x7ffe, TK_YEAR = 0x7fff;
constexpr uint8_t TK_CONTROL_W = 0x80, TK_CONTROL_R = 0x40, TK_SECONDS_ST = 0x80, TK_DAY_CEB = 0x20, TK_DAY_CB = 0x10;

// the FireWire link's bits (tsb12lv01a.h)
constexpr uint32_t FW_CTRL_RSTTX = 0x00200000, FW_CTRL_RSTRX = 0x00100000;
constexpr uint32_t FW_INT_INT = 0x80000000, FW_INT_PHYRRX = 0x20000000, FW_INT_TXRDY = 0x04000000;
constexpr uint32_t FW_FIFO_CLRATF = 0x80000000, FW_FIFO_CLRITF = 0x40000000, FW_FIFO_CLRGRF = 0x20000000;
constexpr uint32_t FW_FIFO_ATF_SIZE_SHIFT = 9, FW_FIFO_ATF_SIZE_MASK = 0x0003fe00, FW_FIFO_ITF_SIZE_MASK = 0x000001ff;
constexpr uint32_t FW_FIFO_RW_BITS = 0x07fc0000 | FW_FIFO_ATF_SIZE_MASK | FW_FIFO_ITF_SIZE_MASK;
constexpr uint32_t FW_PHY_RDPHY = 0x80000000, FW_PHY_WRPHY = 0x40000000, FW_PHY_RGAD_MASK = 0x0f000000, FW_PHY_RGDATA_MASK = 0x00ff0000;
constexpr uint32_t FW_PHY_RXAD_MASK = 0x00000f00, FW_PHY_RXDATA_MASK = 0x000000ff;

} // namespace

MidZeus2::MidZeus2()
	: m_ram0(0x40000, 0), m_ram1(0x40000, 0), m_iram(tms320c3x_device::PAGE_WORDS, 0xffffffffu), m_nvram(0x20000, 0xffffffffu),
	  m_frame(size_t(FRAME_STRIDE) * 1024, 0), m_tk(0x8000, 0xff)
{
	std::fill(std::begin(m_unmapped_page), std::end(m_unmapped_page), 0xffffffffu);
	std::memset(m_pic_nvram, 0xff, sizeof(m_pic_nvram));   // (midway_serial_pic2_device's default)
	m_bus = std::make_unique<tms320c3x_device::bus_t>();
	m_bus->ctx = this;
	m_bus->slow_read = &MidZeus2::bus_read_thunk;
	m_bus->slow_write = &MidZeus2::bus_write_thunk;
	m_cpu = std::make_unique<tms320c3x_device>(m_bus.get(), tms320c3x_device::CHIP_TYPE_TMS320C32, 2);
	m_cpu->native_enabled = false;   // (the hand-written routines are the V-Unit games')
	m_cpu->recomp_enabled = false;   // (the recompiled programs are the V-Unit games' too: Exotica runs on the interpreter for now)

	// MAME's machine, in its order: the sound manager's update timer (made with the machine), then the devices' starts
	m_sched = std::make_unique<msched::scheduler>();
	m_sound_update_timer = m_sched->timer_alloc([](int32_t) {});
	m_sound_update_timer->adjust(msched::attotime::from_hz(50), 0, msched::attotime::from_hz(50));

	// maincpu: TMS320C32, XTAL(60'000'000)
	m_exec = &m_sched->add_device(CPU_CLOCK, 2);
	m_exec->icountptr = m_cpu->icount_ptr();
	m_exec->run = [this](int cycles) { m_cpu->run(cycles); };
	m_exec->set_input = [this](int line, int state) { m_cpu->set_input(line, state); };
	m_exec->device_reset = [this]() { m_cpu->reset(); };

	// screen: set_raw(ZEUS2_VIDEO_CLOCK / 4, 666, 0, 512, 438, 0, 400), until the game programs the CRTC
	m_screen = std::make_unique<msched::screen>(*m_sched);
	m_screen->set_raw((ZEUS2_VIDEO_CLOCK / 4).value(), 666, 0, 512, 438, 0, 400);
	m_screen->draw = [this](int y0, int y1) {
		const msched::rect &v = m_screen->visible_area();
		const int x1 = std::min(v.right(), FRAME_STRIDE - 1);
		const int last = std::min(y1, 1023);
		if (m_zeus->screen_update(m_frame.data(), FRAME_STRIDE, y0, last, v.left(), x1))
			m_shown = true;
		else
			for (int y = y0; y <= last; y++) std::fill_n(&m_frame[size_t(y) * FRAME_STRIDE], FRAME_STRIDE, 0u);
		if (m_zeus->hd_on() && size_t(last + 1) * m_zeus->m_hd_scale * m_hd_stride <= m_hd_frame.size())
			m_zeus->screen_update_hd(m_hd_frame.data(), m_hd_stride, y0, last);
	};
	m_screen->on_frame = [this]() { m_frame_done = true; };
	m_screen->start();

	// zeus
	m_zeus = std::make_unique<zeus2_device>();
	m_zeus->m_sched = m_sched.get();
	m_zeus->m_screen.s = m_screen.get();
	m_zeus->set_system_type(zeus2_device::CRUSNEXO);
	m_zeus->m_vsync = [this](int s) { vsync_changed(s); };
	m_zeus->m_irq = [this](int) { m_exec->set_input_line(TMS320C3X_IRQ2, ASSERT_LINE); };   // (midzeus2_state::zeus_irq)
	m_zeus->device_start();
	// (dcs: in load_roms, which makes the board)

	// m48t35: the second, and the watchdog (never)
	m_tk_timer = m_sched->timer_alloc([this](int32_t) { tk_tick(); });
	m_tk_timer->adjust(msched::attotime::from_seconds(1), 0, msched::attotime::from_seconds(1));
	m_tk_watchdog_timer = m_sched->timer_alloc([](int32_t) {});
	m_tk_watchdog_timer->adjust(msched::attotime::never);
	// ioasic: the PIC2's time-write window
	m_pic_time_timer = m_sched->timer_alloc([this](int32_t) { m_pic_time_just_written = false; });
	// fw_phy
	m_phy_reset_timer = m_sched->timer_alloc([this](int32_t p) { phy_reset_tick(p); });
	// midzeus_state::machine_start: the C32's two timers
	for (msched::timer *&t : m_c32_timer)
		t = m_sched->timer_alloc([](int32_t) {});
}

MidZeus2::~MidZeus2() = default;

// ---- ROMs ------------------------------------------------------------------------------------------------------------

bool MidZeus2::load_roms(const std::string &zip_path, const std::string &version, std::string &err)
{
	const ExoticaSet *set = nullptr;
	for (const ExoticaSet &s : kSets)
		if (version == s.version) set = &s;
	if (!set) { err = "unknown Cruis'n Exotica version " + version; return false; }

	mz_zip_archive z{};
	if (!mz_zip_reader_init_file(&z, zip_path.c_str(), 0)) { err = "cannot open " + zip_path; return false; }
	std::vector<uint8_t> rom;
	auto need = [&](const char *name) {
		if (zip_entry(z, name, rom)) return true;
		err = std::string("missing in the ROM set: ") + name;
		return false;
	};
	bool ok = true;

	// sound: u2 at 0 and again at 0x200000, u3 at 0x400000, u4 at 0x800000 (bytes; ROM_REGION16_LE, so words are byte pairs)
	m_dcs_rom.assign(0xc00000 / 2, 0xffff);
	auto put_dcs = [&](size_t byte_off) {
		for (size_t i = 0; i + 1 < rom.size() && byte_off + i + 1 < 0xc00000; i += 2)
			m_dcs_rom[(byte_off + i) / 2] = uint16_t(rom[i] | (rom[i + 1] << 8));
	};
	ok = ok && need("cruisn_exotica_u2_rev.1.0.u2"); if (ok) { put_dcs(0); put_dcs(0x200000); }
	ok = ok && need("cruisn_exotica_u3_rev.1.0.u3"); if (ok) put_dcs(0x400000);
	ok = ok && need("cruisn_exotica_u4_rev.1.0.u4"); if (ok) put_dcs(0x800000);

	// program and data: maindata 0x800000 bytes, bankeddata 0x3000000 bytes
	m_maindata.assign(0x800000 / 4, 0);
	ok = ok && need(set->u10); if (ok) load32_word(m_maindata, 0, rom, false);
	ok = ok && need(set->u11); if (ok) load32_word(m_maindata, 0, rom, true);
	ok = ok && need(set->u12 ? set->u12 : "cruisn_exotica_u12_rev.1.0.u12"); if (ok) load32_word(m_maindata, 0x400000 / 4, rom, false);
	ok = ok && need(set->u13 ? set->u13 : "cruisn_exotica_u13_rev.1.0.u13"); if (ok) load32_word(m_maindata, 0x400000 / 4, rom, true);
	m_banked.assign(0x3000000 / 4, 0);
	const struct { const char *lo, *hi; size_t at; } banks[] = {
		{"cruisn_exotica_u14_rev.1.0.u14", "cruisn_exotica_u15_rev.1.0.u15", 0x0000000},
		{"cruisn_exotica_u16_rev.1.0.u16", "cruisn_exotica_u17_rev.1.0.u17", 0x0800000},
		{"cruisn_exotica_u22_rev.1.0.u22", "cruisn_exotica_u23_rev.1.0.u23", 0x1000000},
		{"cruisn_exotica_u24_rev.1.0.u24", "cruisn_exotica_u25_rev.1.0.u25", 0x1800000},
		{"cruisn_exotica_u18_rev.1.0.u18", "cruisn_exotica_u19_rev.1.0.u19", 0x2000000},
	};
	for (const auto &b : banks)
	{
		ok = ok && need(b.lo); if (ok) load32_word(m_banked, b.at / 4, rom, false);
		ok = ok && need(b.hi); if (ok) load32_word(m_banked, b.at / 4, rom, true);
	}
	mz_zip_reader_end(&z);
	if (!ok) return false;
	m_version = version;

	// the sound board: MAME's dcs2_audio_2104_device on this region, its ADSP the scheduler's second device
	m_dcs = std::make_unique<Dcs2>(m_dcs_rom.data(), m_dcs_rom.size(), Dcs2::Variant::Rom2104);
	m_dcs->attach(*m_sched, *m_exec);
	m_dcs->on_audio = [this](const int16_t *s, int n, double rate) { if (on_audio) on_audio(s, n, rate); };
	m_dcs->on_output_full = [this](int s) { if (s) m_io_sound_irq |= 0x0040; else m_io_sound_irq &= ~0x0040; ioasic_update_irq(); };
	m_dcs->on_input_empty = [this](int s) { if (s) m_io_sound_irq |= 0x0080; else m_io_sound_irq &= ~0x0080; ioasic_update_irq(); };
	m_dcs->fifo_status_r = [this]() { return ioasic_fifo_status(); };
	m_dcs->fifo_data_r = []() { return uint16_t(0); };

	// the bus: RAM and ROM straight to the core, the rest through bus_read / bus_write
	for (int p = 0; p < tms320c3x_device::PAGE_COUNT; p++) { m_bus->rpage[p] = nullptr; m_bus->wpage[p] = nullptr; }
	const int pw = tms320c3x_device::PAGE_WORDS;
	for (int p = 0; p < 0x40000 / pw; p++)
	{
		m_bus->rpage[p] = m_bus->wpage[p] = &m_ram0[size_t(p) * pw];
		m_bus->rpage[(0x400000 / pw) + p] = m_bus->wpage[(0x400000 / pw) + p] = &m_ram1[size_t(p) * pw];
	}
	m_bus->rpage[0x87f000 / pw] = m_bus->wpage[0x87f000 / pw] = m_iram.data();
	for (int p = 0; p < 0x200000 / pw; p++)
		m_bus->rpage[(0xa00000 / pw) + p] = &m_maindata[size_t(p) * pw];
	map_bank();
	return true;
}

void MidZeus2::map_bank()
{
	const int pw = tms320c3x_device::PAGE_WORDS;
	const size_t base = size_t(m_bank % 3) * 0x400000;
	for (int p = 0; p < 0x400000 / pw; p++)
		m_bus->rpage[(0xc00000 / pw) + p] = &m_banked[base + size_t(p) * pw];
}

// ---- reset ------------------------------------------------------------------------------------------------------------

void MidZeus2::reset()
{
	// midzeus_state::machine_reset: the first 0x40000 words of the program ROM are the RAM's image
	std::copy(m_maindata.begin(), m_maindata.begin() + 0x40000, m_ram0.begin());
	m_ram0[0] <<= 1;
	find_menu_blink();
	find_wide_cull();
	m_cpu->refresh_hooks();   // (the program is in memory: the translator's search ahead, the module's check)
	m_cmos_protected = true;
	std::memset(m_disk_asic_jr, 0, sizeof(m_disk_asic_jr));
	m_disk_asic_jr[6] = 0xa0;   // Rev3 Athens
	// midzeus2_state::machine_reset
	std::memset(m_disk_asic, 0, sizeof(m_disk_asic));
	m_fw_int_enable = 0;
	m_fw_int = 0;
	m_bank = 0;
	map_bank();
	std::memset(m_c32_control, 0, sizeof(m_c32_control));

	m_zeus->device_reset();
	m_screen->draw(0, 0);

	// I/O ASIC: device_start, then ioasic_reset (the serial PIC's reset generates its serial number)
	std::memset(m_io_reg, 0, sizeof(m_io_reg));
	m_io_reg[IOASIC_SOUNDCTL] = 0x0001;
	m_io_shuffle_active = false;
	m_io_sound_irq = 0x0080;
	m_io_reg[IOASIC_INTCTL] = 0;
	ioasic_update_irq();
	m_pic_latch = 0; m_pic_state = 0; m_pic_index = 0; m_pic_total = 0;
	m_pic_time_just_written = false;
	pic_generate_serial();

	// the FireWire link and PHY (device_reset; the PHY's power-on reset raises the link's PHRST, which is set already)
	m_fw_version = 0x30313042; m_fw_node_address = 0xffff0000; m_fw_ctrl = 0; m_fw_int_status = 0x10000000; m_fw_int_mask = 0;
	m_fw_cycle_timer = 0; m_fw_isoch_port_num = 0; m_fw_fifo_ctrl = 0; m_fw_diag_ctrl = 0; m_fw_phy_access = 0;
	m_fw_atf_status = 0; m_fw_itf_status = 0; m_fw_grf_status = 0;
	std::memset(m_phy_regs, 0, sizeof(m_phy_regs));
	m_phy_regs[0] |= 0x02 | 0x01;          // root node, cable powered
	m_phy_regs[1] |= 0x3f;                 // gap count
	m_phy_regs[2] |= (2 << 6) | 0x20 | 3;  // 400 Mbit/s, enhanced registers, 3 ports (21S851)
	m_phy_regs[3] |= 0x04;                 // port 1 connected
	m_phy_regs[6] |= (1 << 6) | 0x0b;      // cable environment, 11 more registers
	m_phy_reset_timer->adjust(msched::attotime::zero, 0);   // power_on_reset

	// the timekeeper's clock from the host's (device_rtc_interface)
	struct tm t;
	host_time(t);
	m_tk_seconds = make_bcd(t.tm_sec); m_tk_minutes = make_bcd(t.tm_min); m_tk_hours = make_bcd(t.tm_hour);
	m_tk_day = make_bcd(t.tm_wday + 1); m_tk_date = make_bcd(t.tm_mday); m_tk_month = make_bcd(t.tm_mon + 1);
	m_tk_year = make_bcd(t.tm_year % 100);
	tk_counters_to_ram();

	// (the sound board was reset when it was made, as MAME's device_reset does; the I/O ASIC does not hold it in reset)
	// midzeus_state::machine_reset resets the CPU again, after every device
	m_exec->reset();
}

// The menu blink (fix_menu_blink). In 2.4 at D24C:
//   LDI (1160),AR4          the chosen item's object
//   LDI 7,AR5               8 times:
//   LDI 14h,R0 / CALL pal / STI R0,*+AR4(12h)     the first palette into the object
//   LDI 6,AR2 / CALL wait                          6 pictures
//   LDI 13h,R0 / CALL pal / STI R0,*+AR4(12h)     the second
//   LDI 6,AR2 / CALL wait
//   DBU AR5,head
//   BR end                                         the process ends
// Found by these words (the addresses in them masked), so in every version. The object holds its texture at 13h and its
// model at 11h: at the head of the first pass the hook notes both; before each store, if either has changed the object
// belongs to another screen now and the hook sends the process to its end, as after the eighth pass.
// The object loop's screen test (2.4: 6880-689C). With x, y the object's position seen from the camera, r its radius and
// k the 1/z table's entry: culled when k*y + k*r + c_y < 0, k*y - k*r > c_y, k*x + k*r + c_x < 0 or k*x - k*r + c_x > right
// (c_x = 256 at 67D0, c_y = 200 at 67D1, right = 511 at 67CE). So an object reaching into the 4:3 picture by one column is
// drawn, one beside it is not - with widescreen the margins showed the sky where hills and ground should be. Found by
// the words ADDF (c_x),R2 / BLTD / SUBF R4,R2 / SUBF R4,R2 / CMPF (right),R2. apply_wide_cull() moves both edges out each
// frame: c_x by the margin, right by twice it. (c_x is also the centre of the 2D markers at C372, which a race draws only
// over flagged cars.)
void MidZeus2::find_wide_cull()
{
	m_cull_centre = m_cull_right = 0;
	int hits = 0;
	for (uint32_t a = 0; a + 5 < 0x40000; a++)
	{
		const uint32_t *w = &m_ram0[a];
		if ((w[0] & 0xffff0000u) == 0x01a20000u && (w[1] & 0xffff0000u) == 0x6a270000u && w[2] == 0x17820004u &&
		    w[3] == 0x17820004u && (w[4] & 0xffff0000u) == 0x04220000u)
		{
			m_cull_centre = w[0] & 0xffff;
			m_cull_right = w[4] & 0xffff;
			hits++;
		}
	}
	if (hits != 1) m_cull_centre = m_cull_right = 0;
	m_cull_centre_word = m_cull_right_word = 0;
}

namespace {
// a positive value in the TMS320C3x's 32-bit float format (exponent, sign, 23-bit fraction)
uint32_t c3x_word(float v)
{
	int e = 0;
	const float m = std::frexp(v, &e);   // v = m * 2^e, m in [0.5, 1)
	return (uint32_t(uint8_t(e - 1)) << 24) | (uint32_t((m * 2.0f - 1.0f) * 8388608.0f) & 0x7fffffu);
}
}

void MidZeus2::apply_wide_cull()
{
	if (!m_cull_centre) return;
	uint32_t &c = m_ram0[m_cull_centre], &r = m_ram0[m_cull_right];
	// (the game's own words: the first seen, and again whenever the game writes others)
	const uint32_t wc = m_wide_cull ? c3x_word(256.0f + float(m_wide_cull)) : 0, wr = m_wide_cull ? c3x_word(511.0f + 2.0f * float(m_wide_cull)) : 0;
	if (c != wc) m_cull_centre_word = c;
	if (r != wr) m_cull_right_word = r;
	if (!m_cull_centre_word || !m_cull_right_word) return;
	const bool on = m_wide_cull > 0 && m_cull_centre_word == c3x_word(256.0f) && m_cull_right_word == c3x_word(511.0f);
	c = on ? wc : m_cull_centre_word;
	r = on ? wr : m_cull_right_word;
}

void MidZeus2::find_menu_blink()
{
	m_blink_head = m_blink_second = m_blink_end = ~0u;
	m_cpu->hook_pc[0] = m_cpu->hook_pc[1] = ~0u;
	m_cpu->on_hook = nullptr;
	if (!fix_menu_blink) return;
	static const uint32_t kWords[14][2] = {
		{0x082C0000, 0xffff0000}, {0x086D0007, 0xffffffff}, {0x08600000, 0xffff0000}, {0x62000000, 0xff000000},
		{0x15400412, 0xffffffff}, {0x086A0006, 0xffffffff}, {0x62000000, 0xff000000}, {0x08600000, 0xffff0000},
		{0x62000000, 0xff000000}, {0x15400412, 0xffffffff}, {0x086A0006, 0xffffffff}, {0x62000000, 0xff000000},
		{0x6F40FFF5, 0xffffffff}, {0x60000000, 0xff000000}};
	int found = 0;
	uint32_t at = 0;
	for (uint32_t a = 0; a + 14 <= m_ram0.size(); a++)
	{
		bool ok = true;
		for (int i = 0; i < 14 && ok; i++) ok = (m_ram0[a + i] & kWords[i][1]) == kWords[i][0];
		// (the same routines called for both palettes and both waits)
		if (ok && m_ram0[a + 3] == m_ram0[a + 8] && m_ram0[a + 6] == m_ram0[a + 11]) { found++; at = a; }
	}
	if (found != 1) return;
	m_blink_head = at + 2;
	m_blink_second = at + 7;
	m_blink_end = at + 13;
	m_cpu->hook_pc[0] = m_blink_head;
	m_cpu->hook_pc[1] = m_blink_second;
	m_cpu->on_hook = [this]() { return menu_blink_hook(); };
}

bool MidZeus2::menu_blink_hook()
{
	const uint32_t obj = m_cpu->reg(12);   // AR4 (AR0 is register 8)
	if (m_cpu->pc() == m_blink_head && m_cpu->reg(13) == 7)   // AR5: the first pass
	{
		m_blink_obj = obj;
		m_blink_tex = peek(obj + 0x13);
		m_blink_model = peek(obj + 0x11);
		return false;
	}
	if (obj == m_blink_obj && peek(obj + 0x13) == m_blink_tex && peek(obj + 0x11) == m_blink_model) return false;
	m_cpu->set_pc(m_blink_end);
	return true;
}

void MidZeus2::host_time(struct tm &t) const
{
	if (fixed_clock)
	{
		std::memset(&t, 0, sizeof(t));
		t.tm_year = 100; t.tm_mon = 0; t.tm_mday = 1; t.tm_wday = 6; t.tm_hour = 12;
		return;
	}
	const time_t now = std::time(nullptr);
#if defined(_WIN32)
	localtime_s(&t, &now);
#else
	localtime_r(&now, &t);
#endif
}

// ---- time ------------------------------------------------------------------------------------------------------------

void MidZeus2::vsync_changed(int state)
{
	// midzeus_state::vsync_changed: IRQ0 for two clocks
	if (state)
		m_exec->pulse_input_line(TMS320C3X_IRQ0, m_exec->clocks_to_attotime(2));
}

void MidZeus2::set_display(int scale, int margin)
{
	m_zeus->set_display(scale, margin);
	m_hd_stride = m_zeus->m_hd_w;
	m_hd_frame.assign(m_zeus->hd_on() ? size_t(m_hd_stride) * 1024 * m_zeus->m_hd_scale : 0, 0u);
}
const uint32_t *MidZeus2::display_rgb() const { return m_zeus->hd_on() ? m_hd_frame.data() : m_frame.data(); }
int MidZeus2::display_stride() const { return m_zeus->hd_on() ? m_hd_stride : FRAME_STRIDE; }
int MidZeus2::display_w() const { return m_zeus->hd_on() ? m_hd_stride : m_vis_w; }
int MidZeus2::display_h() const { return m_vis_h * m_zeus->m_hd_scale; }
void MidZeus2::set_hud_spread(float f) { m_zeus->m_hud_spread = f; }
void MidZeus2::set_gpu(zeus2_gpu_sink *g) { m_zeus->m_gpu = g; }

double MidZeus2::refresh_hz() const { return 1e18 / double(m_screen->frame_period()); }

bool MidZeus2::run_frame()
{
	// MAME's run loop: timeslices until the screen's VBLANK begins (the video manager's frame update)
	m_frame_done = false;
	m_zeus->m_hud_shown = peek(0x78) == 1;   // (RAM 0x78: a race is on, machine/zeus2_telemetry.cpp)
	apply_wide_cull();
	for (int guard = 0; guard < 10000000 && !m_frame_done; guard++)
		m_sched->timeslice();
	m_vis_w = std::min(m_screen->visible_area().width(), FRAME_STRIDE);
	m_vis_h = std::min(m_screen->visible_area().height(), 1024);
	m_frames++;
	return m_shown;
}

// ---- the bus ------------------------------------------------------------------------------------------------------------

uint32_t MidZeus2::adjustment(int n) const
{
	if (n < 0 || size_t(4 * n + 3) >= m_tk.size()) return 0;
	return uint32_t(m_tk[4 * n]) << 24 | uint32_t(m_tk[4 * n + 1]) << 16 | uint32_t(m_tk[4 * n + 2]) << 8 | m_tk[4 * n + 3];
}

void MidZeus2::set_adjustment(int n, uint32_t v)
{
	if (n < 0 || size_t(4 * n + 3) >= m_tk.size()) return;
	for (int i = 0; i < 4; i++) m_tk[4 * n + i] = uint8_t(v >> (24 - 8 * i));
}

uint32_t MidZeus2::peek(uint32_t a)
{
	const uint32_t *p = m_bus->rpage[(a & 0xffffff) >> tms320c3x_device::PAGE_SHIFT];
	return p ? p[a & (tms320c3x_device::PAGE_WORDS - 1)] : 0xdeadbeefu;
}

void MidZeus2::poke(uint32_t a, uint32_t v)
{
	if (m_bus->wpage[(a & 0xffffff) >> tms320c3x_device::PAGE_SHIFT]) m_cpu->poke_code(a & 0xffffff, v);
}

uint32_t MidZeus2::bus_read(offs_t a)
{
	a &= 0xffffff;
	if (a >= 0x808000 && a < 0x808080) return c32_control_r(a - 0x808000);
	if (a >= 0x880000 && a < 0x880080) return m_zeus->zeus2_r(a - 0x880000);
	if (a >= 0x8a0000 && a < 0x8a00d0) return fw_read(a - 0x8a0000);
	if (a >= 0x8d0000 && a < 0x8d000a) return disk_asic_jr_r(a - 0x8d0000);
	if (a >= 0x900000 && a < 0x940000) return m_nvram[a & 0x1ffff] | 0xffffff00u;   // zpram_r (mirror 0x020000)
	if (a >= 0x990000 && a < 0x990010) return ioasic_r(a - 0x990000);
	if (a >= 0x9b0004 && a < 0x9b0008) return ~0u;   // crusnexo_leds_r: reads are for synchronization
	if (a >= 0x9c0000 && a < 0x9c0010) return analog_r(a - 0x9c0000);
	if (a >= 0x9d0000 && a < 0x9d0010) return disk_asic_r(a - 0x9d0000);
	if (a >= 0x9f0000 && a < 0x9f8000) return tk_read(a - 0x9f0000) | 0xffffff00u;
	return 0xffffffffu;   // unmap_value_high
}

void MidZeus2::bus_write(offs_t a, uint32_t d)
{
	a &= 0xffffff;
	if (a >= 0x808000 && a < 0x808080) { c32_control_w(a - 0x808000, d); return; }
	if (a >= 0x880000 && a < 0x880080) { m_zeus->zeus2_w(a - 0x880000, d); return; }
	if (a >= 0x8a0000 && a < 0x8a00d0) { fw_write(a - 0x8a0000, d); return; }
	if (a == 0x8d0009 || a == 0x8d000a) { if (a == 0x8d000a) m_keypad_select = uint8_t(d); return; }   // (crusnexo: keypad_select_w over the ASIC's last word)
	if (a >= 0x8d0000 && a < 0x8d0009) { disk_asic_jr_w(a - 0x8d0000, d); return; }
	if (a >= 0x900000 && a < 0x940000) { if (m_disk_asic_jr[2]) m_nvram[a & 0x1ffff] = d; return; }   // zpram_w
	if (a >= 0x990000 && a < 0x990010) { ioasic_w(a - 0x990000, d); return; }
	if (a >= 0x9b0004 && a < 0x9b0008) { leds_w(a - 0x9b0004, d); return; }
	if (a >= 0x9c0000 && a < 0x9c0010) return;   // analog_w: 16 writes before a read
	if (a >= 0x9d0000 && a < 0x9d0010) { disk_asic_w(a - 0x9d0000, d); return; }
	if (a == 0x9e0000) return;   // watchdog
	if (a >= 0x9f0000 && a < 0x9f8000)
	{
		if (m_disk_asic_jr[2] && !m_cmos_protected) tk_write(a - 0x9f0000, uint8_t(d));
		m_cmos_protected = true;
		return;
	}
	if (a == 0x9f8000) { m_cmos_protected = false; return; }
}

// ---- TMS320C32 peripherals ------------------------------------------------------------------------------------------------

uint32_t MidZeus2::c32_control_r(uint32_t off)
{
	if (off == 0x24 || off == 0x34)
	{
		// the timers' counters: CLKSRC (bit 9 of the control word) picks CLKIN/4, otherwise MAME's 10 MHz
		const int which = (off >> 4) & 1;
		const uint32_t rate = (m_c32_control[off - 4] & 0x200) ? CPU_CLOCK / 4 : 10000000;
		return uint32_t(m_c32_timer[which]->elapsed().as_ticks(rate));
	}
	return m_c32_control[off];
}

void MidZeus2::c32_control_w(uint32_t off, uint32_t data)
{
	m_c32_control[off] = data;
	if (off == 0x20 || off == 0x30)
	{
		if (data & 0x40) m_c32_timer[(off >> 4) & 1]->adjust(msched::attotime::never);   // (restarts its elapsed time)
	}
}

// ---- disk ASICs ---------------------------------------------------------------------------------------------------------

uint32_t MidZeus2::disk_asic_jr_r(uint32_t off) { return m_disk_asic_jr[off]; }

void MidZeus2::disk_asic_jr_w(uint32_t off, uint32_t data)
{
	m_disk_asic_jr[off] = data;
	if (off == 5) { m_bank = int(data & 3); map_bank(); }   // the ROM bank
}

uint32_t MidZeus2::disk_asic_r(uint32_t off)
{
	uint32_t v = m_disk_asic[off];
	if (off == 0) v = (v & 0xffff00ffu) | 0x3300;   // system control: the version
	else if (off == 1) v = uint32_t(m_fw_int) << 9;
	return v;
}

void MidZeus2::disk_asic_w(uint32_t off, uint32_t data)
{
	m_disk_asic[off] = data;
	if (off == 1) { m_fw_int_enable = (data >> 9) & 1; fw_update_irq(); }
}

// ---- I/O ASIC ---------------------------------------------------------------------------------------------------------------

uint16_t MidZeus2::ioasic_fifo_status() const { return 0x08; }   // the FIFO is empty: Exotica does not use it

void MidZeus2::ioasic_update_irq()
{
	uint16_t bits = 0x2000;
	bits |= m_io_sound_irq & 0xff;
	bits |= m_io_reg[IOASIC_UARTIN] & 0x3f00;
	if (ioasic_fifo_status() & 8) bits |= 0x0008;
	if (bits) bits |= 0x0001;
	m_io_reg[IOASIC_INTSTAT] = bits;
	m_io_irq = (m_io_reg[IOASIC_INTCTL] & 1) && (m_io_reg[IOASIC_INTSTAT] & m_io_reg[IOASIC_INTCTL] & 0x3ffe);   // (connected nowhere on this board)
}

uint32_t MidZeus2::ioasic_r(uint32_t off)
{
	uint32_t result = m_io_reg[off];
	switch (off)
	{
	case IOASIC_PORT0: result = m_io_shuffle_active ? inputs.dips : 0x2001; break;
	case IOASIC_PORT1: result = inputs.system; break;
	case IOASIC_PORT2:
	{
		// the shifter's four switches active high, as MAME's crusnexo has them (hshift_helper_device::gears_r: the bit of the
		// gear engaged, neutral 0). Active low (an older MAME) the game sees all four gears at once with the polarity DIP
		// switch off, takes the shifter for wrongly wired and offers only AUTO on its transmission screen (14 Dec 2026).
		const int gear = std::clamp(inputs.gear, 0, 4);
		result = (inputs.in1 & 0xf0ffu) | (gear ? (0x100u << (gear - 1)) : 0u);
		break;
	}
	case IOASIC_PORT3:
	{
		// keypad_r: the selected row of four keys (active low), in bits 0-2
		uint32_t bits = inputs.keypad;
		uint8_t select = m_keypad_select;
		while (select & 1) { select >>= 1; bits >>= 4; }
		result = 0xfff8u | (bits & 7);
		break;
	}
	case IOASIC_UARTIN:
		m_io_reg[off] &= ~0x1000u;
		if ((result & 0xff) == 0x0d) m_io_reg[off] = 0x300a;
		ioasic_update_irq();
		break;
	case IOASIC_SOUNDSTAT:
		result = 0;
		if (m_dcs) result = m_dcs->ioasic_soundstat();
		else result = 0x48;
		break;
	case IOASIC_SOUNDIN:
		result = 0;
		if (m_dcs) result = m_dcs->data_r();   // (no auto-ack on DCS2)
		break;
	case IOASIC_PICIN: result = uint32_t(pic_read()) | (uint32_t(pic_status_r()) << 8); break;
	default: break;
	}
	return result;
}

void MidZeus2::ioasic_w(uint32_t off, uint32_t data)
{
	const uint32_t oldreg = m_io_reg[off];
	if (m_io_shuffle_active) m_io_reg[off] = data;
	const uint32_t newreg = m_io_reg[off];
	(void)oldreg;
	switch (off)
	{
	case IOASIC_PORT0:
		if (data == 0xe2)
		{
			m_io_shuffle_active = true;
			m_io_reg[IOASIC_INTCTL] = 0;
			m_io_reg[IOASIC_UARTCONTROL] = 0;
		}
		break;
	case IOASIC_UARTOUT:
		if (m_io_reg[IOASIC_UARTCONTROL] & 0x800) m_io_reg[IOASIC_UARTIN] = (newreg & 0xff) | 0x3000;
		else m_io_reg[IOASIC_UARTIN] |= 0x2000;
		ioasic_update_irq();
		break;
	case IOASIC_SOUNDCTL:
		if (m_dcs) m_dcs->reset_w(newreg & 1);
		ioasic_update_irq();   // (fifo_reset_w: the FIFO is empty either way)
		break;
	case IOASIC_SOUNDOUT: if (m_dcs) m_dcs->data_w(uint16_t(newreg)); break;
	case IOASIC_SOUNDIN: if (m_dcs) m_dcs->ack_w(); break;
	case IOASIC_PICOUT: pic_write(uint8_t(newreg)); break;
	case IOASIC_INTCTL: ioasic_update_irq(); break;
	default: break;
	}
}

// ---- the I/O ASIC's PIC (midway_serial_pic2_device) ---------------------------------------------------------------------

void MidZeus2::pic_generate_serial()
{
	// midway_serial_pic_device::generate_serial_data(upper = 472), the serial number's low digit 6 (MAME's default),
	// machine().rand() as 0 (the port's runs repeat)
	const int year = 1999, month = 12, day = 11;
	uint32_t serial_number = 123450 + PIC_UPPER * 1000000u + 6;
	uint8_t sd[9];
	for (int i = 0; i < 9; i++)
	{
		uint32_t div = 1;
		for (int k = 0; k < 8 - i; k++) div *= 10;
		sd[i] = uint8_t((serial_number / div) % 10);
	}
	uint8_t *d = m_pic_data;
	d[12] = 0; d[13] = 0; d[14] = 0; d[15] = 0;
	uint32_t temp = 0x174 * (year - 1980) + 0x1f * (month - 1) + day;
	d[10] = (temp >> 8) & 0xff; d[11] = temp & 0xff;
	temp = sd[4] + sd[7] * 10 + sd[1] * 100;
	temp = (temp + 5 * d[13]) * 0x1bcd + 0x1f3f0;
	d[7] = temp & 0xff; d[8] = (temp >> 8) & 0xff; d[9] = (temp >> 16) & 0xff;
	temp = sd[6] + sd[8] * 10 + sd[0] * 100 + sd[2] * 10000;
	temp = (temp + 2 * d[13] + d[12]) * 0x107f + 0x71e259;
	d[3] = temp & 0xff; d[4] = (temp >> 8) & 0xff; d[5] = (temp >> 16) & 0xff; d[6] = (temp >> 24) & 0xff;
	temp = sd[5] * 10 + sd[3] * 100;
	temp = (temp + d[12]) * 0x245 + 0x3d74;
	d[0] = temp & 0xff; d[1] = (temp >> 8) & 0xff; d[2] = (temp >> 16) & 0xff;
}

uint8_t MidZeus2::pic_status_r()
{
	uint8_t result = 0;
	if (m_pic_latch & 0xf00)
	{
		if (now() > m_pic_latch_expire) m_pic_latch &= 0xff;
		else m_pic_latch -= 0x100;
		result = 1;
	}
	return result;
}

uint8_t MidZeus2::pic_read()
{
	uint8_t result = 0;
	if (m_pic_latch & 0xf00) result = m_pic_latch & 0xff;
	else if (m_pic_index < m_pic_total) result = 0xff;
	return result;
}

void MidZeus2::pic_write(uint8_t data)
{
	m_pic_latch = (data & 0x00f) | 0x480;
	m_pic_latch_expire = now() + msched::attotime::from_msec(1);
	if (!(data & 0x10)) return;
	const int cmd = m_pic_state ? (m_pic_state & 0x0f) : (m_pic_latch & 0x0f);
	switch (cmd)
	{
	case 0:
		if (m_pic_index < m_pic_total) m_pic_latch = 0x400 | m_pic_buffer[m_pic_index++];
		break;
	case 1:
		if (m_pic_index < m_pic_total) m_pic_latch = 0x400 | m_pic_buffer[m_pic_index++];
		else { std::memcpy(m_pic_buffer, m_pic_data, 16); m_pic_total = 16; m_pic_index = 0; }
		break;
	case 3:
		m_pic_index = 0; m_pic_total = 0;
		if (!m_pic_time_just_written)
		{
			struct tm t;
			host_time(t);
			m_pic_buffer[m_pic_total++] = make_bcd(t.tm_sec);
			m_pic_buffer[m_pic_total++] = make_bcd(t.tm_min);
			m_pic_buffer[m_pic_total++] = make_bcd(t.tm_hour);
			m_pic_buffer[m_pic_total++] = make_bcd(t.tm_wday + 1);
			m_pic_buffer[m_pic_total++] = make_bcd(t.tm_mday);
			m_pic_buffer[m_pic_total++] = make_bcd(t.tm_mon + 1);
			m_pic_buffer[m_pic_total++] = make_bcd(t.tm_year - PIC_YEAROFFS);
		}
		else
			for (int i = 0; i < 7; i++) m_pic_buffer[m_pic_total++] = m_pic_time_buf[i];
		break;
	case 4:
		if (m_pic_state == 0) { m_pic_state = 0x14; m_pic_time_index = 0; }
		else if (m_pic_state == 0x14) { m_pic_time_buf[m_pic_time_index] = m_pic_latch & 0x0f; m_pic_state = 0x24; }
		else if (m_pic_state == 0x24)
		{
			m_pic_time_buf[m_pic_time_index++] |= uint8_t(m_pic_latch << 4);
			if (m_pic_time_index < 7) m_pic_state = 0x14;
			else { m_pic_time_timer->adjust(msched::attotime::from_msec(500)); m_pic_time_just_written = true; m_pic_state = 0; }
		}
		break;
	case 5:
		if (m_pic_state == 0) m_pic_state = 0x15;
		else if (m_pic_state == 0x15) { m_pic_nvram_addr = m_pic_latch & 0x0f; m_pic_state = 0x25; }
		else if (m_pic_state == 0x25) { m_pic_state = 0x35; m_pic_nvram_addr |= uint8_t(m_pic_latch << 4); }
		else if (m_pic_state == 0x35) { m_pic_state = 0x45; m_pic_nvram[m_pic_nvram_addr] = m_pic_latch & 0x0f; }
		else if (m_pic_state == 0x45) { m_pic_state = 0; m_pic_nvram[m_pic_nvram_addr] |= uint8_t(m_pic_latch << 4); }
		break;
	case 6:
		if (m_pic_state == 0) m_pic_state = 0x16;
		else if (m_pic_state == 0x16) { m_pic_nvram_addr = m_pic_latch & 0x0f; m_pic_state = 0x26; }
		else if (m_pic_state == 0x26)
		{
			m_pic_state = 0;
			m_pic_nvram_addr |= uint8_t(m_pic_latch << 4);
			m_pic_total = 0; m_pic_index = 0;
			m_pic_buffer[m_pic_total++] = m_pic_nvram[m_pic_nvram_addr];
		}
		break;
	case 8:   // reflect inverted (Cruis'n Exotica)
		m_pic_latch = 0x400 | (~cmd & 0xff);
		break;
	default: break;
	}
}

// ---- M48T35 timekeeper ------------------------------------------------------------------------------------------------------

void MidZeus2::tk_counters_to_ram()
{
	m_tk[TK_CONTROL] = m_tk_control; m_tk[TK_SECONDS] = m_tk_seconds; m_tk[TK_MINUTES] = m_tk_minutes; m_tk[TK_HOURS] = m_tk_hours;
	m_tk[TK_DAY] = m_tk_day; m_tk[TK_DATE] = m_tk_date; m_tk[TK_MONTH] = m_tk_month; m_tk[TK_YEAR] = m_tk_year;
}

void MidZeus2::tk_counters_from_ram()
{
	m_tk_control = m_tk[TK_CONTROL]; m_tk_seconds = m_tk[TK_SECONDS]; m_tk_minutes = m_tk[TK_MINUTES]; m_tk_hours = m_tk[TK_HOURS];
	m_tk_day = m_tk[TK_DAY]; m_tk_date = m_tk[TK_DATE]; m_tk_month = m_tk[TK_MONTH]; m_tk_year = m_tk[TK_YEAR];
}

void MidZeus2::tk_tick()
{
	if ((m_tk_seconds & TK_SECONDS_ST) || (m_tk_control & TK_CONTROL_W)) return;
	int carry = inc_bcd(&m_tk_seconds, 0x7f, 0x00, 0x59);
	if (carry) carry = inc_bcd(&m_tk_minutes, 0x7f, 0x00, 0x59);
	if (carry) carry = inc_bcd(&m_tk_hours, 0x3f, 0x00, 0x23);
	if (carry)
	{
		static const uint8_t daysinmonth[] = {0x31, 0x28, 0x31, 0x30, 0x31, 0x30, 0x31, 0x31, 0x30, 0x31, 0x30, 0x31};
		inc_bcd(&m_tk_day, 0x07, 0x01, 0x07);
		const uint8_t month = from_bcd(m_tk_month), year = from_bcd(m_tk_year);
		const uint8_t maxdays = (month == 2 && (year % 4) == 0) ? 0x29 : (month >= 1 && month <= 12) ? daysinmonth[month - 1] : 0x31;
		carry = inc_bcd(&m_tk_date, 0x3f, 0x01, maxdays);
	}
	if (carry) carry = inc_bcd(&m_tk_month, 0x1f, 0x01, 0x12);
	if (carry) carry = inc_bcd(&m_tk_year, 0xff, 0x00, 0x99);
	if (carry && (m_tk_day & TK_DAY_CEB)) m_tk_day ^= TK_DAY_CB;   // (the M48T35 has no century register)
	if (!(m_tk_control & TK_CONTROL_R)) tk_counters_to_ram();
}

uint8_t MidZeus2::tk_read(uint32_t off) { return m_tk[off & 0x7fff]; }

void MidZeus2::tk_write(uint32_t off, uint8_t data)
{
	off &= 0x7fff;
	if (off == TK_CONTROL)
	{
		if ((m_tk_control & TK_CONTROL_W) && !(data & TK_CONTROL_W)) tk_counters_from_ram();
		if ((m_tk_control & TK_CONTROL_R) && !(data & TK_CONTROL_W)) tk_counters_to_ram();
		m_tk_control = data;
	}
	else if (off == TK_DAY)
		m_tk_day = uint8_t((m_tk_day & ~TK_DAY_CEB) | (data & TK_DAY_CEB));
	m_tk[off] = data;
}

// ---- FireWire ------------------------------------------------------------------------------------------------------------

void MidZeus2::fw_check_interrupts()
{
	const uint32_t active = m_fw_int_status & m_fw_int_mask;
	if (active & 0x7fffffff) m_fw_int_status |= FW_INT_INT;
	else m_fw_int_status &= ~FW_INT_INT;
	m_fw_int = (m_fw_int_status & m_fw_int_mask & FW_INT_INT) ? 1 : 0;
	fw_update_irq();
}

void MidZeus2::fw_update_irq()
{
	m_exec->set_input_line(TMS320C3X_IRQ3, (m_fw_int_enable && m_fw_int) ? ASSERT_LINE : CLEAR_LINE);
}

// ibm21s85x_base_device::reset_tick: the reset line to the link (phy_reset_w: PHRST) and its RC circuit's time
void MidZeus2::phy_reset_tick(int32_t param)
{
	if (param)
		m_phy_reset_timer->adjust(msched::attotime::never);
	else
	{
		m_fw_int_status |= 0x10000000;   // INT_PHRST
		fw_check_interrupts();
		m_phy_reset_timer->adjust(msched::attotime::from_usec(26266), 1);
	}
}

uint32_t MidZeus2::fw_read(uint32_t off)
{
	switch (off)
	{
	case 0x00: return m_fw_version;
	case 0x04: return m_fw_node_address;
	case 0x08: return m_fw_ctrl;
	case 0x0c: return m_fw_int_status;
	case 0x10: return m_fw_int_mask;
	case 0x14: return m_fw_cycle_timer;
	case 0x18: return m_fw_isoch_port_num;
	case 0x1c: return m_fw_fifo_ctrl;
	case 0x20: return m_fw_diag_ctrl;
	case 0x24: return m_fw_phy_access;
	case 0x30: return m_fw_atf_status;
	case 0x34: return m_fw_itf_status;
	case 0x3c: return m_fw_grf_status;
	default: return 0;
	}
}

void MidZeus2::fw_write(uint32_t off, uint32_t data)
{
	switch (off)
	{
	case 0x08:
		if (data & FW_CTRL_RSTTX) { data &= ~FW_CTRL_RSTTX; m_fw_int_status |= FW_INT_TXRDY; fw_check_interrupts(); }
		if (data & FW_CTRL_RSTRX) data &= ~FW_CTRL_RSTRX;
		m_fw_ctrl = data;
		break;
	case 0x0c: m_fw_int_status &= ~data; fw_check_interrupts(); break;
	case 0x10: m_fw_int_mask = data; fw_check_interrupts(); break;
	case 0x1c:
	{
		m_fw_fifo_ctrl &= ~FW_FIFO_RW_BITS;
		m_fw_fifo_ctrl |= data & FW_FIFO_RW_BITS;
		const uint32_t atf_size = (m_fw_fifo_ctrl & FW_FIFO_ATF_SIZE_MASK) >> FW_FIFO_ATF_SIZE_SHIFT;
		const uint32_t itf_size = m_fw_fifo_ctrl & FW_FIFO_ITF_SIZE_MASK;
		if (data & FW_FIFO_CLRATF) { m_fw_atf_status &= ~(0x80000000u | 0x20000000u | 0x03fe0000u | 0x000001ffu); m_fw_atf_status |= 0x40000000u | atf_size; }
		if (data & FW_FIFO_CLRITF) { m_fw_itf_status &= ~(0x80000000u | 0x000001ffu); m_fw_itf_status |= 0x40000000u | itf_size; }
		if (data & FW_FIFO_CLRGRF)
		{
			const uint32_t grf_size = 0x200 - (atf_size + itf_size);
			m_fw_grf_status &= ~(0x40000000u | 0x20000000u | 0x1ff80000u | 0x000001ffu);
			m_fw_grf_status |= 0x80000000u | (grf_size << 9);
		}
		break;
	}
	case 0x24:
	{
		const uint8_t addr = uint8_t((data & FW_PHY_RGAD_MASK) >> 24);
		if (data & FW_PHY_WRPHY)
		{
			// the PHY's registers (ibm21s85x_base_device::write)
			uint8_t v = uint8_t((data & FW_PHY_RGDATA_MASK) >> 16);
			if (addr == 0x01) { v &= ~0x40; m_phy_regs[1] = v; }
			else if (addr == 0x0d || addr == 0x0e) m_phy_regs[addr] = v;
			else if (addr == 0x0f)
			{
				if (v & 0x80) { v &= ~0x80; m_phy_reset_timer->adjust(msched::attotime::zero, 0); }   // soft power-on reset
				m_phy_regs[addr] = v;
			}
		}
		if (data & FW_PHY_RDPHY)
		{
			m_fw_phy_access &= ~(FW_PHY_RXAD_MASK | FW_PHY_RXDATA_MASK);
			m_fw_phy_access |= uint32_t(addr) << 8;
			m_fw_phy_access |= addr < 0x10 ? m_phy_regs[addr] : 0;
			m_fw_int_status |= FW_INT_PHYRRX;
			fw_check_interrupts();
		}
		m_fw_phy_access &= ~(FW_PHY_RGAD_MASK | FW_PHY_RGDATA_MASK);
		m_fw_phy_access |= data & (FW_PHY_RGAD_MASK | FW_PHY_RGDATA_MASK);
		break;
	}
	default: break;
	}
}

// ---- crusnexo's lamps and analog inputs ----------------------------------------------------------------------------------

void MidZeus2::leds_w(uint32_t off, uint32_t data)
{
	switch (off)
	{
	case 0: outputs.wheel_motor = uint8_t(data); break;
	case 1: outputs.lamps = uint8_t(data); break;
	case 2:
		for (int bit = 4; bit < 7; bit++)
			if (!(m_leds_select & (1 << bit))) outputs.digits[bit] = uint8_t(~data);
		for (int bit = 0; bit < 3; bit++)
			if (!(m_leds_select & (1 << bit)))
				for (int led = 0; led < 8; led++)
				{
					const uint32_t m = 1u << (bit * 8 + led);
					outputs.leds = ((~data >> led) & 1) ? (outputs.leds | m) : (outputs.leds & ~m);
				}
		break;
	case 3: m_leds_select = uint8_t(data); break;
	}
}

uint32_t MidZeus2::analog_r(uint32_t off)
{
	switch (off & 3)
	{
	case 0: return 0;               // ANALOG0: unused
	case 1: return inputs.brake;    // ANALOG1
	case 2: return inputs.gas;      // ANALOG2
	default: return inputs.wheel;   // ANALOG3
	}
}

// ---- NVRAM ------------------------------------------------------------------------------------------------------------------

bool MidZeus2::load_nvram(const std::string &dir)
{
	bool any = false;
	auto rd = [&](const char *name, void *dst, size_t n) {
		FILE *f = std::fopen((dir + "/" + name).c_str(), "rb");
		if (!f) return;
		any = std::fread(dst, 1, n, f) == n || any;
		std::fclose(f);
	};
	rd("nvram", m_nvram.data(), m_nvram.size() * 4);
	rd("m48t35", m_tk.data(), m_tk.size());
	rd("ioasic", m_pic_nvram, sizeof(m_pic_nvram));
	tk_counters_to_ram();
	return any;
}

bool MidZeus2::save_nvram(const std::string &dir) const
{
	bool ok = true;
	auto wr = [&](const char *name, const void *src, size_t n) {
		FILE *f = std::fopen((dir + "/" + name).c_str(), "wb");
		if (!f) { ok = false; return; }
		ok = std::fwrite(src, 1, n, f) == n && ok;
		std::fclose(f);
	};
	wr("nvram", m_nvram.data(), m_nvram.size() * 4);
	wr("m48t35", m_tk.data(), m_tk.size());
	wr("ioasic", m_pic_nvram, sizeof(m_pic_nvram));
	return ok;
}

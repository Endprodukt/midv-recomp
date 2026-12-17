// Atari / Midway Seattle board with the widget board (California Speed). See seattle.h; behaviour follows MAME's
// williams/seattle.cpp, devices/machine/gt64xxx.cpp, devices/machine/pci.cpp, williams/midwayic.cpp and
// devices/video/voodoo_pci.cpp (BSD-3-Clause, copyright-holders: Aaron Giles, Ted Green, Olivier Galibert).
#include "seattle.h"

#include "chd_reader.h"
#include "pci_ide.h"
#include "../audio/dcs2.h"
#include "../cpu/mips3/mips3.h"
#include "../video/voodoo/voodoo1.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "../../third_party/miniz/miniz.h"

namespace {

constexpr uint32_t SYSTEM_CLOCK = 50000000;
constexpr int GALILEO_IRQ_NUM = 0, IOASIC_IRQ_NUM = 1, IDE_IRQ_NUM = 2;
constexpr int VBLANK_IRQ_SHIFT = 7, WIDGET_IRQ_SHIFT = 1, ETHERNET_IRQ_SHIFT = 2;   // (Flagstaff's ethernet: not used here)
constexpr int WINT_ETHERNET_SHIFT = 2;
constexpr int WREG_ETHER_ADDR = 0, WREG_INTERRUPT = 1, WREG_OUTPUT = 3, WREG_ANALOG = 4, WREG_ETHER_DATA = 5;
constexpr uint32_t SUSPEND_REASON_TRIGGER = 0x0008;   // (MAME's spin_until_trigger)

// the GT64010's registers (dword index)
enum : int {
	GREG_CPU_CONFIG = 0x000 / 4, GREG_R1_0_LO = 0x008 / 4, GREG_R1_0_HI = 0x010 / 4, GREG_R3_2_LO = 0x018 / 4, GREG_R3_2_HI = 0x020 / 4,
	GREG_CS_2_0_LO = 0x028 / 4, GREG_CS_2_0_HI = 0x030 / 4, GREG_CS_3_BOOT_LO = 0x038 / 4, GREG_CS_3_BOOT_HI = 0x040 / 4,
	GREG_PCI_IO_LO = 0x048 / 4, GREG_PCI_IO_HI = 0x050 / 4, GREG_PCI_MEM0_LO = 0x058 / 4, GREG_PCI_MEM0_HI = 0x060 / 4,
	GREG_INTERNAL_SPACE = 0x068 / 4, GREG_PCI_MEM1_LO = 0x080 / 4, GREG_PCI_MEM1_HI = 0x088 / 4,
	GREG_RAS0_LO = 0x400 / 4, GREG_RAS0_HI = 0x404 / 4, GREG_RAS1_LO = 0x408 / 4, GREG_RAS1_HI = 0x40c / 4,
	GREG_RAS2_LO = 0x410 / 4, GREG_RAS2_HI = 0x414 / 4, GREG_RAS3_LO = 0x418 / 4, GREG_RAS3_HI = 0x41c / 4,
	GREG_CS0_LO = 0x420 / 4, GREG_CS0_HI = 0x424 / 4, GREG_CS1_LO = 0x428 / 4, GREG_CS1_HI = 0x42c / 4,
	GREG_CS2_LO = 0x430 / 4, GREG_CS2_HI = 0x434 / 4, GREG_CS3_LO = 0x438 / 4, GREG_CS3_HI = 0x43c / 4,
	GREG_CSBOOT_LO = 0x440 / 4, GREG_CSBOOT_HI = 0x444 / 4,
	GREG_DMA0_COUNT = 0x800 / 4, GREG_DMA0_SOURCE = 0x810 / 4, GREG_DMA0_DEST = 0x820 / 4, GREG_DMA0_NEXT = 0x830 / 4,
	GREG_DMA0_CONTROL = 0x840 / 4, GREG_DMA3_CONTROL = 0x84c / 4,
	GREG_TIMER0_COUNT = 0x850 / 4, GREG_TIMER3_COUNT = 0x85c / 4, GREG_TIMER_CONTROL = 0x864 / 4,
	GREG_PCI_COMMAND = 0xc00 / 4, GREG_PCI_TIMEOUT = 0xc04 / 4, GREG_INTR_CAUSE = 0xc18 / 4, GREG_CPU_MASK = 0xc1c / 4,
	GREG_CONFIG_ADDRESS = 0xcf8 / 4, GREG_CONFIG_DATA = 0xcfc / 4,
};
constexpr int GINT_DMA0COMP_SHIFT = 4, GINT_T0EXP_SHIFT = 8;
constexpr uint32_t PCI_BUS_CLOCK = 33000000;
constexpr int DMA_BURST_SIZE = 32;

// the I/O ASIC's registers
enum : int {
	IOASIC_PORT0, IOASIC_PORT1, IOASIC_PORT2, IOASIC_PORT3, IOASIC_UARTCONTROL, IOASIC_UARTOUT, IOASIC_UARTIN, IOASIC_UNKNOWN7,
	IOASIC_SOUNDCTL, IOASIC_SOUNDOUT, IOASIC_SOUNDSTAT, IOASIC_SOUNDIN, IOASIC_PICOUT, IOASIC_PICIN, IOASIC_INTSTAT, IOASIC_INTCTL
};
// SHUFFLE_CALSPEED
constexpr uint8_t kShuffle[16] = { 0x8, 0x9, 0xa, 0xb, 0x0, 0x1, 0x2, 0x3, 0xf, 0xe, 0xc, 0xd, 0x4, 0x5, 0x6, 0x7 };
constexpr int PIC_UPPER = 328, PIC_YEAROFFS = 100, PIC_YEAR = 1998, PIC_SERIAL_DIGIT = 6;

inline uint32_t combine(uint32_t old, uint32_t data, uint32_t mask) { return (old & ~mask) | (data & mask); }
uint8_t make_bcd(int v) { return uint8_t(((v / 10) << 4) | (v % 10)); }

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

struct CalspeedSet { const char *version, *boot, *chd_name; };
const CalspeedSet kSets[] = {
	{ "calspeed-2.1a", "caspd1_2.u32", "calspeed" },
};

// a minimal SMC91C94 (the widget board's Ethernet chip): its registers as MAME's device_start / device_reset leave them,
// bank switching and the busy / FIFO bits the game polls. No frames are sent or received (no link between cabinets yet).
struct Smc91c94
{
	uint16_t reg[64] = {}, mask[64] = {};
	void reset()
	{
		std::memset(reg, 0, sizeof(reg)); std::memset(mask, 0, sizeof(mask));
		reg[8 + 0] = 0x0030; mask[8 + 0] = 0x17c6;        // B1_CONFIG
		reg[8 + 1] = 0x1866; mask[8 + 1] = 0xfffe;        // B1_BASE
		mask[8 + 2] = mask[8 + 3] = mask[8 + 4] = 0xffff; // B1_IA
		reg[3 * 8 + 5] = 0x3345;                          // B3_REVISION (91C94)
		reg[4] = 0x1212;                                  // B0_MIR
		reg[0] = 0x0000; mask[0] = 0xbd87;                // B0_TCR
		reg[1] = 0x4000;                                  // B0_EPH_STATUS
		reg[2] = 0x0000; mask[2] = 0xc307;                // B0_RCR
		reg[5] = 0x3300; mask[5] = 0x00ff;                // B0_MCR
		reg[7] = 0x3330; mask[7] = 0x0007;                // B0_BANK
		mask[8 + 5] = 0xffff;                             // B1_GENERAL_PURP
		reg[8 + 6] = 0x0100; mask[8 + 6] = 0x68e7;        // B1_CONTROL
		mask[16 + 0] = 0x00e7;                            // B2_MMU_COMMAND
		reg[16 + 1] = 0x8000; mask[16 + 1] = 0x00ff;      // B2_PNR_ARR
		reg[16 + 2] = 0x8080;                             // B2_FIFO_PORTS
		mask[16 + 3] = 0xf7ff; mask[16 + 4] = mask[16 + 5] = 0xffff;
		reg[16 + 6] = 0x0004; mask[16 + 6] = 0x7f00;      // B2_INTERRUPT
		for (int i = 0; i < 4; i++) mask[24 + i] = 0xffff;
		reg[24 + 4] = 0x3030; mask[24 + 4] = 0x0f0f;      // B3_MGMT
		reg[24 + 6] = 0x331f; mask[24 + 6] = 0x009f;      // B3_ERCV
	}
	int eff(int off) const { off &= 7; return off == 7 ? 7 : off + 8 * (reg[7] & 7); }
	uint16_t read(int off)
	{
		const int o = eff(off);
		uint16_t r = reg[o];
		if (o == 16 + 0) reg[o] &= ~1;
		if (o == 16 + 2) r = 0x8080;
		if (o == 16 + 4 || o == 16 + 5) r = 0;
		return r;
	}
	void write(int off, uint16_t data, uint16_t m)
	{
		const int o = eff(off);
		const uint16_t wm = m & mask[o];
		reg[o] = uint16_t((reg[o] & ~wm) | (data & wm));
	}
};
} // namespace

struct SeattleSmc { Smc91c94 chip; };

Seattle::Seattle()
	: m_ram(0x800000, 0), m_update(0x100000, 0xff), m_cmos(0x8000, 0xffffffffu),
	  m_frame(size_t(FRAME_STRIDE) * 1024, 0)
{
	m_sched = std::make_unique<msched::scheduler>();
	m_cpu = std::make_unique<mips::Mips3>();
	m_cpu->clock = SYSTEM_CLOCK * 3;
	m_cpu->system_clock = SYSTEM_CLOCK;
	m_cpu->icache_size = m_cpu->dcache_size = 16384;
	// MAME's device tree order: the main CPU first, then the sound board's ADSP (added in load)
	m_exec = &m_sched->add_device(m_cpu->clock, 1);
	m_cpu->attach(*m_sched, *m_exec);
	m_cpu->bus.read32 = [this](uint32_t a, uint32_t m) { return bus_read(a, m); };
	m_cpu->bus.write32 = [this](uint32_t a, uint32_t d, uint32_t m) { bus_write(a, d, m); };

	// GT64010 timers and DMA
	for (int i = 0; i < 4; i++)
		m_gt_timer[i].timer = m_sched->timer_alloc([this](int32_t which) { gt_timer_cb(which); });
	m_dma_timer = m_sched->timer_alloc([this](int32_t) { gt_perform_dma(); });

	// the PIC2's time-write window
	m_pic_time_timer = m_sched->timer_alloc([this](int32_t) { m_pic_time_just_written = false; });
	std::memset(m_pic_nvram, 0xff, sizeof(m_pic_nvram));

	// the Voodoo 1: fbmem 2 MB, TMU 4 MB, status_cycles 1000
	m_voodoo = std::make_unique<voodoo1_device>(2, 4, 0);
	m_voodoo->set_scheduler(m_sched.get(), m_exec);
	m_voodoo->set_status_cycles(1000);
	m_voodoo->set_screen_defaults(640, 480, 57);
	m_voodoo->vblank_cb = [this](int s) { vblank_assert(s); };
	m_voodoo->stall_cb = [this](int s) { pci_stall(s); };
	m_voodoo->frame_cb = [this]() {
		int w = 0, h = 0;
		if (m_voodoo->screen_update(m_frame.data(), FRAME_STRIDE, w, h))
		{
			m_frame_w = std::min(w, FRAME_STRIDE);
			m_frame_h = std::min(h, 1024);
			m_shown = true;
		}
		m_frames++;
		m_frame_done = true;
	};
	m_voodoo->device_start();

	// the IDE controller
	m_ide = std::make_unique<PciIde>(*m_sched);
	m_ide->irq_cb = [this](int s) { if (trace_io) std::fprintf(stderr, "IDEIRQ %d t=%.6f\n", s, m_sched->time().as_double()); set_irq(IDE_IRQ_NUM, s); };
	m_ide->dma_read32 = [this](uint32_t a) { return pci_mem_read(a & ~3u, 0xffffffffu); };
	m_ide->dma_write32 = [this](uint32_t a, uint32_t d, uint32_t m) { pci_mem_write(a & ~3u, d, m); };

	m_smc = std::make_unique<SeattleSmc>();
}

Seattle::~Seattle() = default;

// ---- loading ---------------------------------------------------------------------------------------------------------

namespace {
// the entries of the game's functions the PC version changes (2.1a) and their first words
constexpr uint32_t kSetProjection = 0x80024A10, kSetProjectionWord = 0x460C6180;   // add.s f6,f12,f12
constexpr uint32_t kDrawCar = 0x8004F214, kDrawCarWord = 0x3C028049;               // lui v0,$8049
}

bool Seattle::load(const std::string &zip_path, const std::string &chd_path, const std::string &version, std::string &err)
{
	const CalspeedSet *set = nullptr;
	for (const CalspeedSet &s : kSets)
		if (version == s.version) set = &s;
	if (!set) { err = "unknown California Speed version " + version; return false; }

	mz_zip_archive z{};
	if (!mz_zip_reader_init_file(&z, zip_path.c_str(), 0)) { err = "cannot open " + zip_path; return false; }
	std::vector<uint8_t> rom;
	bool ok = true;
	if (!zip_entry(z, set->boot, rom) || rom.size() != 0x80000) { err = std::string("missing in the ROM set: ") + set->boot; ok = false; }
	else m_rom = rom;
	if (ok && !zip_entry(z, "sound102.u95", rom)) { err = "missing in the ROM set: sound102.u95"; ok = false; }
	mz_zip_reader_end(&z);
	if (!ok) return false;

	// ROM_REGION16_LE 0x10000 "dcs", ROM_LOAD16_BYTE: the 32 KB file's bytes in the low halves of the words (the rest 0)
	m_dcs_rom.assign(0x10000 / 2, 0);
	for (size_t i = 0; i < rom.size() && i < m_dcs_rom.size(); i++) m_dcs_rom[i] = rom[i];

	m_chd = std::make_unique<ChdReader>();
	if (!m_chd->open(chd_path, err)) { err = "cannot open the disk image " + chd_path + ": " + err; return false; }
	if (!m_ide->attach_disk(m_chd.get(), err)) return false;
	m_version = version;

	// DCS2_AUDIO_2115, 2 MB DRAM, polling offset 0x39c0
	m_dcs = std::make_unique<Dcs2>(m_dcs_rom.data(), m_dcs_rom.size(), Dcs2::Variant::Ram2115);
	m_dcs->polling_offset = 0x39c0;
	m_dcs->fifo_watchdog = true;
	m_dcs->attach(*m_sched, *m_exec);
	m_dcs->on_audio = [this](const int16_t *s, int n, double rate) { if (on_audio) on_audio(s, n, rate); };
	m_dcs->on_output_full = [this](int s) { if (s) m_io_sound_irq |= 0x0040; else m_io_sound_irq &= ~0x0040; ioasic_update_irq(); };
	m_dcs->on_input_empty = [this](int s) { if (s) m_io_sound_irq |= 0x0080; else m_io_sound_irq &= ~0x0080; ioasic_update_irq(); };
	m_dcs->fifo_status_r = [this]() {
		uint16_t r = ioasic_fifo_status();
		// MAME's kludge: the DCS reads the status within 16 instructions of the read that emptied the FIFO
		if (m_fifo_force_empty_pc)
		{
			const uint32_t pc = m_dcs->cpu_debug().pc();
			if (pc >= m_fifo_force_empty_pc && pc < m_fifo_force_empty_pc + 0x10) { m_fifo_force_empty_pc = 0; r |= 0x08; }
		}
		return r;
	};
	m_dcs->fifo_data_r = [this]() { return ioasic_fifo_r(); };

	// init_calspeed: the speedups
	m_cpu->add_hotspot(0x80032534, 0x02221024, 250);
	m_cpu->add_hotspot(0x800B1BE4, 0x8E110014, 250);
	// the PC version's changes (seattle.h): at the entries of set_projection and draw_car. Each checks the game's word
	// there and does nothing while its setting is off, so the cabinet's program runs unchanged.
	m_cpu->add_pc_hook(kSetProjection, [this](mips::Mips3 &) { hook_set_projection(); });
	m_cpu->add_pc_hook(kDrawCar, [this](mips::Mips3 &) { hook_draw_car(); });
	return true;
}

// ---- reset -------------------------------------------------------------------------------------------------------------

void Seattle::reset()
{
	m_lod_dist.clear();
	// the devices in MAME's order: CPU, GT64010, IDE, Voodoo, DCS, I/O ASIC; then the driver's machine_reset
	m_exec->reset();

	// gt64xxx_device::device_reset
	std::fill(std::begin(m_reg), std::end(m_reg), 0u);
	m_reg[GREG_CPU_CONFIG] = 1 << 12;   // (little endian)
	m_reg[GREG_R1_0_LO] = 0x0; m_reg[GREG_R1_0_HI] = 0x7; m_reg[GREG_R3_2_LO] = 0x8; m_reg[GREG_R3_2_HI] = 0xf;
	m_reg[GREG_CS_2_0_LO] = 0xe0; m_reg[GREG_CS_2_0_HI] = 0x70; m_reg[GREG_CS_3_BOOT_LO] = 0xf8; m_reg[GREG_CS_3_BOOT_HI] = 0x7f;
	m_reg[GREG_PCI_IO_LO] = 0x80; m_reg[GREG_PCI_IO_HI] = 0xf; m_reg[GREG_PCI_MEM0_LO] = 0x90; m_reg[GREG_PCI_MEM0_HI] = 0x1f;
	m_reg[GREG_INTERNAL_SPACE] = 0xa0; m_reg[GREG_PCI_MEM1_LO] = 0x790; m_reg[GREG_PCI_MEM1_HI] = 0x1f;
	m_reg[GREG_RAS0_LO] = 0x0; m_reg[GREG_RAS0_HI] = 0x7; m_reg[GREG_RAS1_LO] = 0x8; m_reg[GREG_RAS1_HI] = 0xf;
	m_reg[GREG_RAS2_LO] = 0x10; m_reg[GREG_RAS2_HI] = 0x17; m_reg[GREG_RAS3_LO] = 0x18; m_reg[GREG_RAS3_HI] = 0x1f;
	m_reg[GREG_CS0_LO] = 0xc0; m_reg[GREG_CS0_HI] = 0xc7; m_reg[GREG_CS1_LO] = 0xc8; m_reg[GREG_CS1_HI] = 0xcf;
	m_reg[GREG_CS2_LO] = 0xd0; m_reg[GREG_CS2_HI] = 0xdf; m_reg[GREG_CS3_LO] = 0xf0; m_reg[GREG_CS3_HI] = 0xfb;
	m_reg[GREG_CSBOOT_LO] = 0xfc; m_reg[GREG_CSBOOT_HI] = 0xff;
	m_reg[GREG_PCI_COMMAND] = 1;
	m_irq_pending = 0; m_irq_state = 0; m_pci_stall_state = 0; m_retry_count = 0; m_pci_cpu_stalled = 0; m_stall_writes.clear();
	for (GtTimer &t : m_gt_timer) { t.count = 0; t.active = 0; t.timer->adjust(msched::attotime::never); }
	m_dma_active = 0; m_dma_timer->adjust(msched::attotime::never); m_last_dma = 0;
	m_config_address = 0;
	map_cpu_space();

	// PCI devices: pci_device::device_reset leaves the config registers; the Voodoo's pcictrl cleared
	m_gt_pci.command = 0; m_gt_pci.command_mask = 0x01bf;
	m_vd_pci.command = 0; m_vd_pci.command_mask = 2; m_vd_pci.intr_line = 5; m_vd_pci.intr_pin = 1;
	m_vd_bar0 = 0xff000000;
	std::memset(m_vd_pcictrl, 0, sizeof(m_vd_pcictrl));
	m_ide->reset();
	m_voodoo->device_reset();

	// the I/O ASIC: device_start's ioasic_reset, SOUNDCTL 1, fifo reset; the PIC's serial number (device_reset)
	std::memset(m_io_reg, 0, sizeof(m_io_reg));
	ioasic_reset();
	m_io_reg[IOASIC_SOUNDCTL] = 0x0001;
	ioasic_fifo_reset(1);
	pic_generate_serial();
	m_pic_latch = 0; m_pic_state = 0; m_pic_index = 0; m_pic_total = 0; m_pic_time_just_written = false;

	// seattle_state::machine_reset
	m_vblank_state = 0; m_vblank_irq_num = 0; m_interrupt_config = 0; m_interrupt_enable = 0;
	m_wheel_force = 0; m_wheel_offset = 0; m_wheel_calibrated = false;
	if (m_dcs) { m_dcs->reset_w(0); m_dcs->reset_w(1); }
	m_widget_ethernet_addr = 0; m_widget_irq_mask = 0;   // widget_reset (the IRQ number stays)
	m_smc->chip.reset();
	m_frame_done = false;
}

std::string Seattle::stopped_reason() const
{
	if (!m_cpu->stopped_reason.empty()) return m_cpu->stopped_reason;
	// (the sound program, static and strict: a block its module lacks stops the ADSP-2115 there)
	if (m_dcs && m_dcs->cpu_debug().recomp_stopped)
	{
		char b[96];
		std::snprintf(b, sizeof(b), "the sound program's code at %04X has no block in the module", m_dcs->cpu_debug().recomp_stop_pc);
		return b;
	}
	return {};
}

std::string Seattle::debug_state() const
{
	char b[512];
	std::snprintf(b, sizeof(b), "pci stall %d, stalled writes %zu, cpu suspended(trigger) %d, gt cause %08X mask %08X, irq lines %d%d%d%d%d%d, "
		"int enable %08X config %08X vblank num %d latch %d, ioasic intctl %04X intstat %04X shuffle %d, dma active %d, voodoo writes reg/lfb/tex %llu/%llu/%llu",
		m_pci_stall_state, m_stall_writes.size(), m_exec->suspended(SUSPEND_REASON_TRIGGER) ? 1 : 0, m_reg[GREG_INTR_CAUSE], m_reg[GREG_CPU_MASK],
		m_exec->input_state(0), m_exec->input_state(1), m_exec->input_state(2), m_exec->input_state(3), m_exec->input_state(4), m_exec->input_state(5),
		m_interrupt_enable, m_interrupt_config, m_vblank_irq_num, m_vblank_latch, m_io_reg[IOASIC_INTCTL], m_io_reg[IOASIC_INTSTAT],
		m_io_shuffle_active ? 1 : 0, m_dma_active, (unsigned long long)m_vd_writes[0], (unsigned long long)m_vd_writes[1], (unsigned long long)(m_vd_writes[2] + m_vd_writes[3]));
	std::string r = b;
	std::snprintf(b, sizeof(b), "; timer control %08X, timers", m_reg[GREG_TIMER_CONTROL]);
	r += b;
	for (int i = 0; i < 4; i++)
	{
		std::snprintf(b, sizeof(b), " [%d: reg %08X count %08X active %d en %d]", i, m_reg[GREG_TIMER0_COUNT + i], m_gt_timer[i].count, m_gt_timer[i].active, m_gt_timer[i].timer->enabled() ? 1 : 0);
		r += b;
	}
	if (m_dcs)
	{
		std::snprintf(b, sizeof(b), "; dcs writes %llu hle %llu outputs %llu halted %d pc %04X",
			(unsigned long long)m_dcs->stat_writes, (unsigned long long)m_dcs->stat_hle_words, (unsigned long long)m_dcs->stat_output_writes,
			m_dcs->halted() ? 1 : 0, m_dcs->cpu_debug().pc());
		r += b;
	}
	std::snprintf(b, sizeof(b), "; CPU irq taken? Count %08X Compare %08X", uint32_t(m_cpu->cpr0[9]), uint32_t(m_cpu->cpr0[11]));
	r += b;
	return r;
}

double Seattle::refresh_hz() const { return m_voodoo->screen_timing().refresh_hz; }

// ---- running -------------------------------------------------------------------------------------------------------------

bool Seattle::run_frame()
{
	// the overclock while a race runs with a change on (seattle.h auto_overclock; the race flag as SeattleTelemetry reads it)
	m_cpu->overclock_q4 = auto_overclock && (no_lod || m_wide_columns > 0) && enhancements_supported() && ram32(0x800FA528) == 1 ? 8 : 4;
	m_frame_done = false;
	const msched::attotime limit = m_sched->time() + msched::attotime::from_msec(250);
	while (!m_frame_done && m_cpu->stopped_reason.empty())
	{
		m_sched->timeslice();
		if (m_sched->time() > limit) break;   // (the Voodoo's video timing not programmed yet: no VBLANK)
	}
	if (m_frame_done) outputs.wheel_force = m_wheel_force;
	return m_shown;
}

void Seattle::set_irq(int line, int state)
{
	m_exec->set_input_line(line, state ? msched::ASSERT : msched::CLEAR);
}

uint32_t Seattle::peek32(uint32_t pa)
{
	if (pa < m_ram.size()) { uint32_t v; std::memcpy(&v, &m_ram[pa], 4); return v; }
	if (pa >= 0x1fc00000 && pa < 0x1fc00000 + m_rom.size()) { uint32_t v; std::memcpy(&v, &m_rom[pa - 0x1fc00000], 4); return v; }
	return 0;
}

std::vector<uint8_t> Seattle::cmos_image() const
{
	std::vector<uint8_t> d(m_cmos.size() * 4);
	std::memcpy(d.data(), m_cmos.data(), d.size());
	return d;
}

void Seattle::set_cmos_image(const std::vector<uint8_t> &d)
{
	if (d.size() == m_cmos.size() * 4) std::memcpy(m_cmos.data(), d.data(), d.size());
}

// ---- the PC version's changes to the game (seattle.h) ------------------------------------------------------------------

uint32_t Seattle::ram32(uint32_t va) const
{
	const uint32_t pa = va & 0x1fffffffu;
	if (pa + 4 > m_ram.size()) return 0;
	uint32_t v; std::memcpy(&v, &m_ram[pa], 4); return v;
}

void Seattle::set_ram32(uint32_t va, uint32_t v)
{
	const uint32_t pa = va & 0x1fffffffu;
	if (pa + 4 > m_ram.size()) return;
	std::memcpy(&m_ram[pa], &v, 4);
	m_cpu->host_wrote(pa);
}

namespace {
float f_of(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
uint32_t w_of(float f) { uint32_t w; std::memcpy(&w, &f, 4); return w; }
}

bool Seattle::enhancements_supported()
{
	return ram32(kSetProjection) == kSetProjectionWord && ram32(kDrawCar) == kDrawCarWord;
}

void Seattle::hook_set_projection()
{
	if (m_wide_columns <= 0 || ram32(kSetProjection) != kSetProjectionWord) return;
	mips::Mips3 &c = *m_cpu;
	// f12: the horizontal slope; a3: the x offset (float bits); 20(sp): the width (float). Only the game's 512 wide 3D view.
	const uint32_t sp = uint32_t(c.r[29]);
	const float width = f_of(ram32(sp + 20));
	if (!(width > 500.0f && width < 520.0f)) return;
	const float a = (width + 2.0f * float(m_wide_columns)) / width;
	uint32_t f12 = uint32_t(c.cpr1[12]);
	f12 = w_of(f_of(f12) * a);
	c.cpr1[12] = (c.cpr1[12] & 0xffffffff00000000ull) | f12;
	c.r[7] = int64_t(int32_t(w_of(f_of(uint32_t(c.r[7])) - float(m_wide_columns))));
	set_ram32(sp + 20, w_of(width * a));
}

void Seattle::hook_draw_car()
{
	if (ram32(kDrawCar) != kDrawCarWord) return;
	const uint32_t car = uint32_t(m_cpu->r[4]);
	if ((car & 0xff800000u) != 0x80000000u) return;
	const uint32_t at = car + 0x7c;   // the first level's distance
	const uint32_t endless = w_of(1.0e30f);
	auto it = m_lod_dist.find(car);
	if (no_lod)
	{
		const uint32_t cur = ram32(at);
		if (cur != endless) { m_lod_dist[car] = cur; set_ram32(at, endless); }
	}
	else if (it != m_lod_dist.end())
	{
		if (ram32(at) == endless) set_ram32(at, it->second);
		m_lod_dist.erase(it);
	}
}

bool Seattle::load_nvram(const std::string &dir)
{
	bool any = false;
	auto rd = [&](const char *name, void *dst, size_t n) {
		FILE *f = std::fopen((dir + "/" + name).c_str(), "rb");
		if (!f) return;
		any = std::fread(dst, 1, n, f) == n || any;
		std::fclose(f);
	};
	rd("nvram", m_cmos.data(), m_cmos.size() * 4);
	rd("ioasic", m_pic_nvram, sizeof(m_pic_nvram));
	pciide::SectorMap disk;
	if (FILE *f = std::fopen((dir + "/disk.dif").c_str(), "rb"))
	{
		any = true;
		uint32_t lba;
		std::array<uint8_t, 512> sector;
		while (std::fread(&lba, 4, 1, f) == 1 && std::fread(sector.data(), 1, sector.size(), f) == sector.size()) disk[lba] = sector;
		std::fclose(f);
	}
	m_ide->set_written_sectors(disk);
	return any;
}

bool Seattle::save_nvram(const std::string &dir) const
{
	bool ok = true;
	auto wr = [&](const char *name, const void *src, size_t n) {
		FILE *f = std::fopen((dir + "/" + name).c_str(), "wb");
		if (!f) { ok = false; return; }
		ok = std::fwrite(src, 1, n, f) == n && ok;
		std::fclose(f);
	};
	wr("nvram", m_cmos.data(), m_cmos.size() * 4);
	wr("ioasic", m_pic_nvram, sizeof(m_pic_nvram));
	const pciide::SectorMap &disk = m_ide->written_sectors();
	const std::string dif = dir + "/disk.dif";
	if (disk.empty()) std::remove(dif.c_str());
	else if (FILE *f = std::fopen(dif.c_str(), "wb"))
	{
		for (const auto &[lba, sector] : disk)
		{
			ok = std::fwrite(&lba, 4, 1, f) == 1 && ok;
			ok = std::fwrite(sector.data(), 1, sector.size(), f) == sector.size() && ok;
		}
		std::fclose(f);
	}
	else ok = false;
	return ok;
}

// ---- the CPU's physical address space (gt64xxx_device::map_cpu_space) --------------------------------------------------

void Seattle::map_cpu_space()
{
	auto set = [](Window &w, uint32_t lo, uint32_t hi) { w.lo = lo; w.hi = hi; };
	set(m_win_regs, m_reg[GREG_INTERNAL_SPACE] << 21, (m_reg[GREG_INTERNAL_SPACE] << 21) + sizeof(m_reg) - 1);
	for (int i = 0; i < 4; i++)
	{
		const uint32_t s = sub_window_start(GREG_R1_0_LO + 0x10 / 4 * (i / 2), GREG_RAS0_LO + 0x8 / 4 * i);
		uint32_t e = sub_window_end(GREG_R1_0_LO + 0x10 / 4 * (i / 2), GREG_RAS0_LO + 0x8 / 4 * i);
		const uint32_t size = (i == 0) ? uint32_t(m_ram.size()) : 0;   // (SIMM 0 only)
		if (e >= s && size && e - s + 1 > size) e = s + size - 1;
		if (e < s || !size) set(m_win_ras[i], 1, 0); else set(m_win_ras[i], s, e);
	}
	for (int i = 0; i < 4; i++)
	{
		const uint32_t s = sub_window_start(GREG_CS_2_0_LO + 0x10 / 4 * (i / 3), GREG_CS0_LO + 0x8 / 4 * i);
		const uint32_t e = sub_window_end(GREG_CS_2_0_LO + 0x10 / 4 * (i / 3), GREG_CS0_LO + 0x8 / 4 * i);
		if (e >= s) set(m_win_cs[i], s, e); else set(m_win_cs[i], 1, 0);
	}
	auto proc = [&](Window &w, int lo) {
		const uint32_t s = proc_window_start(lo), e = proc_window_end(lo);
		if (e >= s) set(w, s, e); else set(w, 1, 0);
	};
	proc(m_win_pci_io, GREG_PCI_IO_LO);
	proc(m_win_mem0, GREG_PCI_MEM0_LO);
	proc(m_win_mem1, GREG_PCI_MEM1_LO);

	// the DMA lookup table
	for (int i = 0; i < 7; i++)
	{
		if (i < 6)
		{
			m_dma_map[i].low = m_reg[GREG_R1_0_LO + 0x10 / 4 * i] << 21;
			m_dma_map[i].high = (m_dma_map[i].low & 0xf0000000) | (m_reg[GREG_R1_0_HI + 0x10 / 4 * i] << 21) | 0x1fffff;
		}
		else
		{
			m_dma_map[i].low = m_reg[GREG_PCI_MEM1_LO] << 21;
			m_dma_map[i].high = (m_dma_map[i].low & 0xf0000000) | (m_reg[GREG_PCI_MEM1_HI] << 21) | 0x1fffff;
		}
		m_dma_map[i].space = (i == 4) ? 1 : (i == 5 || i == 6) ? 2 : 0;
	}

	// the CPU's fast pages: the boot ROM (outside every window MAME unmaps) and the RAM pages no later window covers
	m_cpu->clear_fast_maps();
	m_cpu->map_ram(0x1fc00000, uint32_t(m_rom.size()) & ~0xfffu, m_rom.data(), false);
	if (m_win_ras[0].lo <= m_win_ras[0].hi)
		for (uint32_t a = m_win_ras[0].lo; a <= m_win_ras[0].hi && a - m_win_ras[0].lo < m_ram.size(); a += 4096)
		{
			bool covered = false;
			for (const Window &w : { m_win_cs[0], m_win_cs[1], m_win_cs[2], m_win_cs[3], m_win_pci_io, m_win_mem0, m_win_mem1 })
				if (w.contains(a) || w.contains(a + 4095)) covered = true;
			if (!covered) m_cpu->map_ram(a, 4096, &m_ram[a - m_win_ras[0].lo], true);
			if (a + 4096 < a) break;
		}
}

uint32_t Seattle::bus_read(uint32_t pa, uint32_t mask)
{
	pa &= ~3u;
	// later installs win in MAME: PCI windows, then CS, then RAS, then the registers; the ROM outside them all
	if (m_win_mem1.contains(pa)) return pci_mem_read(pa, mask);
	if (m_win_mem0.contains(pa)) return pci_mem_read(pa, mask);
	if (m_win_pci_io.contains(pa)) return pci_io_read(pa, mask);
	for (int i = 3; i >= 0; i--)
		if (m_win_cs[i].contains(pa)) return cs_read(i, pa - m_win_cs[i].lo, mask);
	for (int i = 3; i >= 0; i--)
		if (m_win_ras[i].contains(pa)) { uint32_t v; std::memcpy(&v, &m_ram[pa - m_win_ras[i].lo], 4); return v; }
	if (m_win_regs.contains(pa)) return gt_reg_r((pa - m_win_regs.lo) >> 2);
	if (pa >= 0x1fc00000 && pa < 0x1fc00000 + m_rom.size()) { uint32_t v; std::memcpy(&v, &m_rom[pa - 0x1fc00000], 4); return v; }
	if (pa >= 0x1fd00000 && pa < 0x1fd00000 + m_update.size()) { uint32_t v; std::memcpy(&v, &m_update[pa - 0x1fd00000], 4); return v; }
	unmapped_reads++;
	if (trace_unmapped) std::fprintf(stderr, "unmapped read %08X (pc %08X)\n", pa, m_cpu->pc);
	return 0;
}

void Seattle::bus_write(uint32_t pa, uint32_t data, uint32_t mask)
{
	pa &= ~3u;
	if (m_win_mem1.contains(pa)) { pci_mem_write(pa, data, mask); return; }
	if (m_win_mem0.contains(pa))
	{
		// master_mem0_w: a write while the PCI bus is stalled waits, and the CPU with it
		if (m_pci_stall_state)
		{
			m_pci_cpu_stalled = 1;
			m_stall_writes.push_back({ pa, data, mask });
			m_exec->suspend(SUSPEND_REASON_TRIGGER, true);
			return;
		}
		pci_mem_write(pa, data, mask);
		return;
	}
	if (m_win_pci_io.contains(pa)) { pci_io_write(pa, data, mask); return; }
	for (int i = 3; i >= 0; i--)
		if (m_win_cs[i].contains(pa)) { cs_write(i, pa - m_win_cs[i].lo, data, mask); return; }
	for (int i = 3; i >= 0; i--)
		if (m_win_ras[i].contains(pa))
		{
			uint8_t *p = &m_ram[pa - m_win_ras[i].lo];
			uint32_t v; std::memcpy(&v, p, 4); v = combine(v, data, mask); std::memcpy(p, &v, 4);
			return;
		}
	if (m_win_regs.contains(pa)) { gt_reg_w((pa - m_win_regs.lo) >> 2, data, mask); return; }
	unmapped_writes++;
	if (trace_unmapped) std::fprintf(stderr, "unmapped write %08X = %08X & %08X (pc %08X)\n", pa, data, mask, m_cpu->pc);
}

void Seattle::pci_stall(int state)
{
	if (state == 0 && m_pci_stall_state == 1)
	{
		m_retry_count = 0;
		if (m_pci_cpu_stalled)
		{
			m_pci_cpu_stalled = 0;
			// (MAME writes them through master_mem0_w's space at their own addresses)
			std::vector<StalledWrite> w;
			w.swap(m_stall_writes);
			for (const StalledWrite &s : w) pci_mem_write(s.addr, s.data, s.mask);
			m_exec->resume(SUSPEND_REASON_TRIGGER);
		}
	}
	m_pci_stall_state = state;
}

// ---- PCI spaces ----------------------------------------------------------------------------------------------------------

uint32_t Seattle::pci_mem_read(uint32_t addr, uint32_t mask)
{
	if ((m_vd_pci.command & 2) && m_vd_bar0 < 0xfffffffcu)
	{
		const uint32_t base = m_vd_bar0 & ~0xffffffu;
		if (addr - base < 0x1000000u)
		{
			const uint32_t v = m_voodoo->read((addr - base) >> 2, mask);
			return v;
		}
	}
	for (int i = 0; i < 4; i++)
		if (m_win_ras[i].contains(addr)) { uint32_t v; std::memcpy(&v, &m_ram[addr - m_win_ras[i].lo], 4); return v; }
	uint32_t v = 0;
	if (m_ide->mem_read(addr, mask, v)) return v;
	return 0;
}

void Seattle::pci_mem_write(uint32_t addr, uint32_t data, uint32_t mask)
{
	if ((m_vd_pci.command & 2) && m_vd_bar0 < 0xfffffffcu)
	{
		const uint32_t base = m_vd_bar0 & ~0xffffffu;
		if (addr - base < 0x1000000u) { m_vd_writes[std::min<uint32_t>((addr - base) >> 22, 3)]++; m_voodoo->write((addr - base) >> 2, data, mask); return; }
	}
	for (int i = 0; i < 4; i++)
		if (m_win_ras[i].contains(addr))
		{
			uint8_t *p = &m_ram[addr - m_win_ras[i].lo];
			uint32_t v; std::memcpy(&v, p, 4); v = combine(v, data, mask); std::memcpy(p, &v, 4);
			m_cpu->host_wrote(addr);
			return;
		}
	m_ide->mem_write(addr, data, mask);
}

uint32_t Seattle::pci_io_read(uint32_t addr, uint32_t mask)
{
	uint32_t v = 0;
	if (m_ide->io_read(addr, mask, v)) return v;
	return 0;
}

void Seattle::pci_io_write(uint32_t addr, uint32_t data, uint32_t mask)
{
	if (trace_io) std::fprintf(stderr, "IDEW %08X %08X %08X t=%.6f\n", addr, data, mask, m_sched->time().as_double());
	m_ide->io_write(addr, data, mask);
}

uint32_t Seattle::generic_config_read(PciFunc &f, int reg)
{
	switch (reg)
	{
	case 0: return (f.main_id >> 16) | ((f.main_id & 0xffff) << 16);
	case 1: return f.command | (uint32_t(f.status) << 16);
	case 2: return (f.pclass << 8) | f.revision;
	case 11: return (f.subsystem >> 16) | ((f.subsystem & 0xffff) << 16);
	case 15: return f.intr_line | (uint32_t(f.intr_pin) << 8);
	default: return 0;
	}
}

void Seattle::generic_config_write(PciFunc &f, int reg, uint32_t data, uint32_t mask)
{
	if (reg == 1 && (mask & 0xffff))
	{
		const uint16_t m = uint16_t(mask) & f.command_mask;
		f.command = uint16_t((f.command & ~m) | (data & m));
	}
	if (reg == 15)
	{
		if (mask & 0xff) f.intr_line = uint8_t(data);
		if (mask & 0xff00) f.intr_pin = uint8_t(data >> 8);
	}
}

uint32_t Seattle::pci_config_read(uint32_t addr, uint32_t mask)
{
	if (!(addr & 0x80000000u)) return 0xffffffffu;
	const int bus = (addr >> 16) & 0xff, devfn = (addr >> 8) & 0xff, reg = (addr & 0xfc) >> 2;
	if (bus != 0) return 0xffffffffu;
	switch (devfn)
	{
	case 0x00: return generic_config_read(m_gt_pci, reg);
	case 0x40:
		if (reg == 4) return (m_vd_bar0 & ~0xffffffu) | 8;   // M_MEM | M_PREF, 16 MB
		if (reg >= 16 && reg < 24) return m_vd_pcictrl[reg - 16];
		return generic_config_read(m_vd_pci, reg);
	case 0x48: return m_ide->config_read(reg, mask);
	default: return 0xffffffffu;
	}
}

void Seattle::pci_config_write(uint32_t addr, uint32_t data, uint32_t mask)
{
	if (!(addr & 0x80000000u)) return;
	const int bus = (addr >> 16) & 0xff, devfn = (addr >> 8) & 0xff, reg = (addr & 0xfc) >> 2;
	if (bus != 0) return;
	switch (devfn)
	{
	case 0x00: generic_config_write(m_gt_pci, reg, data, mask); break;
	case 0x40:
		if (reg == 4) { m_vd_bar0 = combine(m_vd_bar0, data, mask); break; }
		if (reg >= 16 && reg < 24)
		{
			m_vd_pcictrl[reg - 16] = combine(m_vd_pcictrl[reg - 16], data, mask);
			if (reg == 16) m_voodoo->set_init_enable(data);
			break;
		}
		generic_config_write(m_vd_pci, reg, data, mask);
		break;
	case 0x48: m_ide->config_write(reg, data, mask); break;
	default: break;
	}
}

// ---- GT64010 registers -------------------------------------------------------------------------------------------------

uint32_t Seattle::gt_reg_r(uint32_t off)
{
	if (off >= std::size(m_reg)) return 0;
	uint32_t result = m_reg[off];
	switch (off)
	{
	case GREG_TIMER0_COUNT: case GREG_TIMER0_COUNT + 1: case GREG_TIMER0_COUNT + 2: case GREG_TIMER3_COUNT:
	{
		GtTimer &t = m_gt_timer[off % 4];
		result = t.count;
		if (t.active)
		{
			const uint32_t elapsed = uint32_t(t.timer->elapsed().as_double() * SYSTEM_CLOCK);
			result = (result > elapsed) ? result - elapsed : 0;
		}
		break;
	}
	case GREG_PCI_COMMAND: result = (result & ~1u) | 1u; break;   // (m_be ^ 1)
	case GREG_CONFIG_DATA: result = pci_config_read(m_config_address, 0xffffffffu); break;
	case GREG_CONFIG_ADDRESS: result = m_config_address; break;
	default: break;
	}
	return result;
}

void Seattle::gt_reg_w(uint32_t off, uint32_t data, uint32_t mask)
{
	if (off >= std::size(m_reg)) return;
	const uint32_t oldata = m_reg[off];
	m_reg[off] = combine(oldata, data, mask);
	switch (off)
	{
	case GREG_R1_0_LO: case GREG_R1_0_HI: case GREG_R3_2_LO: case GREG_R3_2_HI:
	case GREG_CS_2_0_LO: case GREG_CS_2_0_HI: case GREG_CS_3_BOOT_LO: case GREG_CS_3_BOOT_HI:
	case GREG_PCI_IO_LO: case GREG_PCI_IO_HI: case GREG_PCI_MEM0_LO: case GREG_PCI_MEM0_HI:
	case GREG_INTERNAL_SPACE: case GREG_PCI_MEM1_LO: case GREG_PCI_MEM1_HI: case GREG_CS3_HI:
		map_cpu_space();
		break;

	case GREG_DMA0_CONTROL: case GREG_DMA0_CONTROL + 1: case GREG_DMA0_CONTROL + 2: case GREG_DMA3_CONTROL:
	{
		const int which = off % 4;
		m_reg[off] &= ~0x4000u;
		m_reg[off] |= (oldata & 0x4000u);
		if (data & 0x2000) gt_dma_fetch_next(which);
		m_reg[off] &= ~0x2000u;
		if (!(oldata & 0x1000) && (data & 0x1000) && !(m_dma_active & (1 << which)))
		{
			const msched::attotime period = msched::attotime::from_hz(PCI_BUS_CLOCK / 64);
			if (m_dma_active == 0) m_dma_timer->adjust(period, 0, period);
			m_dma_active |= (1 << which);
			m_reg[off] |= 0x4000u;
		}
		if ((oldata & 0x1000) && !(data & 0x1000) && (m_dma_active & (1 << which)))
		{
			m_dma_active &= ~(1 << which);
			if (!m_dma_active) m_dma_timer->adjust(msched::attotime::never);
		}
		break;
	}

	case GREG_TIMER0_COUNT: case GREG_TIMER0_COUNT + 1: case GREG_TIMER0_COUNT + 2: case GREG_TIMER3_COUNT:
	{
		const int which = off % 4;
		GtTimer &t = m_gt_timer[which];
		uint32_t d = data;
		if (which != 0) d &= 0xffffff;
		if (!t.active) t.count = d;
		break;
	}

	case GREG_TIMER_CONTROL:
	{
		for (int which = 0, m = 0x01; which < 4; which++, m <<= 2)
		{
			GtTimer &t = m_gt_timer[which];
			if (!t.active && (data & m))
			{
				t.active = 1;
				if (t.count == 0)
				{
					t.count = m_reg[GREG_TIMER0_COUNT + which];
					if (which != 0) t.count &= 0xffffff;
				}
				t.timer->adjust(msched::attotime::from_hz(SYSTEM_CLOCK) * t.count, which);
			}
			else if (t.active && !(data & m))
			{
				const uint32_t elapsed = uint32_t(t.timer->elapsed().as_double() * SYSTEM_CLOCK);
				t.active = 0;
				t.count = (t.count > elapsed) ? t.count - elapsed : 0;
				t.timer->adjust(msched::attotime::never, which);
			}
		}
		break;
	}

	case GREG_INTR_CAUSE:
		m_reg[off] = oldata & data;
		gt_update_irqs();
		break;

	case GREG_CPU_MASK:
		m_reg[off] &= 0x3c1ffffe;
		gt_update_irqs();
		break;

	case GREG_CONFIG_DATA:
		pci_config_write(m_config_address, data, mask);
		break;

	case GREG_CONFIG_ADDRESS:
		m_config_address = combine(m_config_address, data, mask);
		break;

	default: break;
	}
}

void Seattle::gt_update_irqs()
{
	if (!m_irq_state)
	{
		m_reg[GREG_INTR_CAUSE] = m_irq_pending;
		m_irq_pending = 0;
		if (m_reg[GREG_INTR_CAUSE] & 0xfffffffeu) m_reg[GREG_INTR_CAUSE] |= 1u;
		else m_reg[GREG_INTR_CAUSE] &= ~1u;
		if (m_reg[GREG_INTR_CAUSE] & m_reg[GREG_CPU_MASK] & 0x3c1ffffeu) m_reg[GREG_INTR_CAUSE] |= (1u << 30);
		else m_reg[GREG_INTR_CAUSE] &= ~(1u << 30);
	}
	const int state = (m_reg[GREG_INTR_CAUSE] & m_reg[GREG_CPU_MASK]) ? 1 : 0;
	if (state != m_irq_state)
	{
		set_irq(GALILEO_IRQ_NUM, state);
		m_irq_state = state;
	}
	if (!state && m_irq_pending) gt_update_irqs();
}

void Seattle::gt_timer_cb(int which)
{
	GtTimer &t = m_gt_timer[which];
	t.count = m_reg[GREG_TIMER0_COUNT + which];
	if (which != 0) t.count &= 0xffffff;
	if (m_reg[GREG_TIMER_CONTROL] & (2u << (2 * which)))
	{
		uint32_t eff = t.count;
		if (eff == 0) eff = (which != 0) ? 0xffffff : 0xffffffffu;
		t.timer->adjust(msched::attotime::from_hz(SYSTEM_CLOCK) * eff, which);
	}
	else
		t.active = 0, t.count = 0;
	m_irq_pending |= 1u << (GINT_T0EXP_SHIFT + which);
	gt_update_irqs();
}

int Seattle::dma_space(uint32_t addr) const
{
	for (const DmaMap &m : m_dma_map)
		if (addr >= m.low && addr <= m.high) return m.space;
	return -1;
}

uint32_t Seattle::space_read32(int space, uint32_t addr)
{
	addr &= ~3u;
	switch (space)
	{
	case 0: return bus_read(addr, 0xffffffffu);
	case 1: return pci_io_read(addr, 0xffffffffu);
	case 2: return pci_mem_read(addr, 0xffffffffu);
	default: return 0;
	}
}

void Seattle::space_write32(int space, uint32_t addr, uint32_t data)
{
	addr &= ~3u;
	switch (space)
	{
	case 0:
		// the CPU space: memory written behind the CPU's back
		bus_write(addr, data, 0xffffffffu);
		m_cpu->host_wrote(addr);
		break;
	case 1: pci_io_write(addr, data, 0xffffffffu); break;
	case 2: pci_mem_write(addr, data, 0xffffffffu); break;
	default: break;
	}
}

uint8_t Seattle::space_read8(int space, uint32_t addr)
{
	const int sh = (addr & 3) * 8;
	return uint8_t(space_read32(space, addr) >> sh);
}

void Seattle::space_write8(int space, uint32_t addr, uint8_t data)
{
	const int sh = (addr & 3) * 8;
	const uint32_t a = addr & ~3u, mask = 0xffu << sh, d = uint32_t(data) << sh;
	switch (space)
	{
	case 0: bus_write(a, d, mask); m_cpu->host_wrote(a); break;
	case 1: pci_io_write(a, d, mask); break;
	case 2: pci_mem_write(a, d, mask); break;
	default: break;
	}
}

int Seattle::gt_dma_fetch_next(int which)
{
	uint32_t address = 0;
	if (!(m_reg[GREG_DMA0_CONTROL + which] & 0x200)) address = m_reg[GREG_DMA0_NEXT + which];
	if (address == 0)
	{
		m_reg[GREG_DMA0_CONTROL + which] &= ~0x5000u;
		return 0;
	}
	// (MAME reads the descriptor through the CPU space)
	m_reg[GREG_DMA0_COUNT + which] = bus_read(address, 0xffffffffu); address += 4;
	m_reg[GREG_DMA0_SOURCE + which] = bus_read(address, 0xffffffffu); address += 4;
	m_reg[GREG_DMA0_DEST + which] = bus_read(address, 0xffffffffu); address += 4;
	m_reg[GREG_DMA0_NEXT + which] = bus_read(address, 0xffffffffu);
	return 1;
}

void Seattle::gt_perform_dma()
{
	int which = -1;
	for (int i = 1; i <= 4; i++)
	{
		const int ch = (m_last_dma + i) % 4;
		if ((m_dma_active & (1 << ch)) && (m_reg[GREG_DMA0_CONTROL + ch] & 0x1000)) { which = ch; break; }
	}
	if (which == -1) return;
	m_last_dma = which;

	uint32_t srcaddr = m_reg[GREG_DMA0_SOURCE + which];
	uint32_t dstaddr = m_reg[GREG_DMA0_DEST + which];
	uint32_t bytesleft = m_reg[GREG_DMA0_COUNT + which] & 0xffff;
	const int srcspace = dma_space(srcaddr), dstspace = dma_space(dstaddr);
	m_reg[GREG_DMA0_CONTROL + which] |= 0x5000u;

	int srcinc, dstinc;
	switch ((m_reg[GREG_DMA0_CONTROL + which] >> 2) & 3) { default: case 0: srcinc = 1; break; case 1: srcinc = -1; break; case 2: srcinc = 0; break; }
	switch ((m_reg[GREG_DMA0_CONTROL + which] >> 4) & 3) { default: case 0: dstinc = 1; break; case 1: dstinc = -1; break; case 2: dstinc = 0; break; }

	if (m_pci_stall_state)
	{
		const uint32_t retries = (m_reg[GREG_PCI_TIMEOUT] >> 16) & 0xff;
		m_retry_count++;
		if (retries != 0 && uint32_t(m_retry_count) >= retries)
		{
			m_dma_active &= ~(1 << which);
			m_retry_count = 0;
			if (!m_dma_active) m_dma_timer->adjust(msched::attotime::never);
			m_irq_pending |= 1u << (GINT_DMA0COMP_SHIFT + which);
			gt_update_irqs();
		}
		return;
	}

	int burst = 0;
	while (bytesleft > 0 && burst < DMA_BURST_SIZE && !m_pci_stall_state)
	{
		if (bytesleft < 4)
		{
			space_write8(dstspace, dstaddr, space_read8(srcspace, srcaddr));
			srcaddr += srcinc; dstaddr += dstinc;
			bytesleft--;
		}
		else
		{
			space_write32(dstspace, dstaddr, space_read32(srcspace, srcaddr));   // (both spaces little endian)
			srcaddr += srcinc * 4; dstaddr += dstinc * 4;
			bytesleft -= 4;
		}
		burst++;
	}
	m_reg[GREG_DMA0_SOURCE + which] = srcaddr;
	m_reg[GREG_DMA0_DEST + which] = dstaddr;
	m_reg[GREG_DMA0_COUNT + which] = (m_reg[GREG_DMA0_COUNT + which] & ~0xffffu) | bytesleft;

	if (bytesleft == 0)
	{
		if (!(m_reg[GREG_DMA0_CONTROL + which] & (1 << 10)))
		{
			m_irq_pending |= 1u << (GINT_DMA0COMP_SHIFT + which);
			gt_update_irqs();
		}
		if ((m_reg[GREG_DMA0_CONTROL + which] & (1 << 9)) || gt_dma_fetch_next(which) == 0)
		{
			m_dma_active &= ~(1 << which);
			m_reg[GREG_DMA0_CONTROL + which] &= ~0x5000u;
			if (!m_dma_active) m_dma_timer->adjust(msched::attotime::never);
			if ((m_reg[GREG_DMA0_CONTROL + which] & (1 << 10)) && !(m_reg[GREG_DMA0_CONTROL + which] & (1 << 9)))
			{
				m_irq_pending |= 1u << (GINT_DMA0COMP_SHIFT + which);
				gt_update_irqs();
			}
		}
	}
}

// ---- the chip selects --------------------------------------------------------------------------------------------------

uint32_t Seattle::cs_read(int cs, uint32_t off, uint32_t mask)
{
	(void)mask;
	switch (cs)
	{
	case 2:
		if (off == 0) return m_pending_analog_read;   // (Flagstaff only)
		break;
	case 3:
		if (off < 0x40) return ioasic_r((off >> 2) & 15);
		if (off >= 0x100000 && off < 0x120000) return m_cmos[(off - 0x100000) >> 2];
		if (off >= 0xc00000 && off < 0xc00020)
		{
			// widget_r
			switch ((off - 0xc00000) >> 2)
			{
			case WREG_ETHER_ADDR: return m_widget_ethernet_addr;
			case WREG_INTERRUPT: return ~(uint32_t(m_ethernet_irq_state) << WINT_ETHERNET_SHIFT);
			case WREG_OUTPUT: return 0;
			case WREG_ANALOG: return m_pending_analog_read;
			case WREG_ETHER_DATA: return m_smc->chip.read(m_widget_ethernet_addr & 7);
			default: return 0xffffffffu;
			}
		}
		switch (off)
		{
		case 0x1000000: return m_cmos_write_enabled;
		case 0x1300000: return m_interrupt_enable;
		case 0x1400000: return m_interrupt_config;
		case 0x1500000: return (uint32_t(m_ethernet_irq_state) << ETHERNET_IRQ_SHIFT) | (uint32_t(m_vblank_latch) << VBLANK_IRQ_SHIFT);
		case 0x1600000: return (uint32_t(m_ethernet_irq_state) << ETHERNET_IRQ_SHIFT) | (uint32_t(m_vblank_latch) << VBLANK_IRQ_SHIFT) | (uint32_t(m_vblank_state) << 8);
		case 0x1800000: return 0;
		case 0x1900000: return m_status_leds | 0xffffff00u;
		case 0x1f00000: return m_asic_reset;
		default: break;
		}
		break;
	default: break;
	}
	unmapped_reads++;
	if (trace_unmapped) std::fprintf(stderr, "unmapped CS%d read +%07X (pc %08X)\n", cs, off, m_cpu->pc);
	return 0;
}

void Seattle::cs_write(int cs, uint32_t off, uint32_t data, uint32_t mask)
{
	switch (cs)
	{
	case 1:
		if (off == 0x1000000) { ioasic_fifo_w(uint16_t(data)); return; }
		break;
	case 2:
		if (off == 0) { analog_port_w(data); return; }
		break;
	case 3:
		if (off < 0x40) { ioasic_w((off >> 2) & 15, data, mask); return; }
		if (off >= 0x100000 && off < 0x120000)
		{
			uint32_t &c = m_cmos[(off - 0x100000) >> 2];
			if (m_cmos_write_enabled) c = combine(c, data, mask);
			m_cmos_write_enabled = 0;
			return;
		}
		if (off >= 0xc00000 && off < 0xc00020)
		{
			switch ((off - 0xc00000) >> 2)
			{
			case WREG_ETHER_ADDR: m_widget_ethernet_addr = uint8_t(data); break;
			case WREG_INTERRUPT: m_widget_irq_mask = uint8_t(data); update_widget_irq(); break;
			case WREG_OUTPUT: output_w(data); break;
			case WREG_ANALOG: analog_port_w(data); break;
			case WREG_ETHER_DATA: m_smc->chip.write(m_widget_ethernet_addr & 7, uint16_t(data), uint16_t(mask)); break;
			default: break;
			}
			return;
		}
		switch (off)
		{
		case 0x1000000: m_cmos_write_enabled = 1; return;
		case 0x1100000: m_exec->eat_cycles(100); return;   // watchdog
		case 0x1300000:
		{
			const uint32_t old = m_interrupt_enable;
			m_interrupt_enable = combine(m_interrupt_enable, data, mask);
			if (old != m_interrupt_enable)
			{
				if (m_vblank_latch) update_vblank_irq();
				if (m_ethernet_irq_state) update_widget_irq();
			}
			return;
		}
		case 0x1400000: interrupt_config_w(data, mask); return;
		case 0x1700000: m_vblank_latch = 0; update_vblank_irq(); return;
		case 0x1800000: return;
		case 0x1900000: if (mask & 0xff) m_status_leds = uint8_t(data); outputs.status_leds = m_status_leds; return;
		case 0x1f00000:
			m_asic_reset = combine(m_asic_reset, data, mask);
			if (!(m_asic_reset & 0x0002)) ioasic_reset();
			return;
		default: break;
		}
		break;
	default: break;
	}
	unmapped_writes++;
	if (trace_unmapped) std::fprintf(stderr, "unmapped CS%d write +%07X = %08X (pc %08X)\n", cs, off, data, m_cpu->pc);
}

void Seattle::interrupt_config_w(uint32_t data, uint32_t mask)
{
	m_interrupt_config = combine(m_interrupt_config, data, mask);
	if (m_vblank_irq_num != 0) set_irq(m_vblank_irq_num, 0);
	int irq = (m_interrupt_config >> (2 * VBLANK_IRQ_SHIFT)) & 3;
	m_vblank_irq_num = uint8_t(irq ? 2 + irq : 0);
	if (m_widget_irq_num != 0) set_irq(m_widget_irq_num, 0);
	irq = (m_interrupt_config >> (2 * WIDGET_IRQ_SHIFT)) & 3;
	m_widget_irq_num = uint8_t(irq ? 2 + irq : 0);
	update_vblank_irq();
	update_widget_irq();   // (ethernet_interrupt on the widget board)
}

void Seattle::update_vblank_irq()
{
	if (m_vblank_irq_num == 0) return;
	const int state = (m_vblank_latch && (m_interrupt_enable & (1u << VBLANK_IRQ_SHIFT))) ? 1 : 0;
	set_irq(m_vblank_irq_num, state);
}

void Seattle::vblank_assert(int state)
{
	m_vblank_state = uint8_t(state);
	if ((state && !(m_interrupt_enable & 0x100)) || (!state && (m_interrupt_enable & 0x100)))
	{
		m_vblank_latch = 1;
		update_vblank_irq();
	}
}

void Seattle::update_widget_irq()
{
	const uint8_t st = uint8_t(m_ethernet_irq_state << WINT_ETHERNET_SHIFT);
	const bool assert_ = ((m_widget_irq_mask & st) != 0) && (m_interrupt_enable & (1u << WIDGET_IRQ_SHIFT));
	if (m_widget_irq_num != 0) set_irq(m_widget_irq_num, assert_ ? 1 : 0);
}

void Seattle::analog_port_w(uint32_t data)
{
	const int index = data & 7;
	const uint8_t cur = inputs.analog[index];
	if (!m_wheel_calibrated && (m_wheel_force > 20 || m_wheel_force < -20))
	{
		if (m_wheel_force > 0 && m_wheel_offset < 128) m_wheel_offset++;
		else if (m_wheel_offset > -128) m_wheel_offset--;
		const int minv = (index == 0) ? 0x10 : 0x00, maxv = (index == 0) ? 0xf0 : 0xff;   // the port's PORT_MINMAX
		const int v = int(cur) + m_wheel_offset;
		m_pending_analog_read = uint8_t(std::clamp(v, minv, maxv));
	}
	else
		m_pending_analog_read = cur;
	if (!m_wheel_calibrated && (uint16_t(~inputs.system) & 0xffff)) m_wheel_calibrated = true;
}

void Seattle::output_w(uint32_t data)
{
	const uint8_t arg = uint8_t(data);
	if (!(m_output_last & 0x800) && (data & 0x800)) m_output_mode = arg;
	m_output_last = uint16_t(data);
	if (!(data & 0x400))
	{
		switch (m_output_mode)
		{
		case 0x04:
			outputs.wheel_motor = arg;
			m_wheel_force = int8_t(~arg);
			outputs.wheel_force = m_wheel_force;
			outputs.motor_writes++;
			break;
		case 0x05: outputs.lamps = arg; break;
		default: break;
		}
	}
}

// ---- I/O ASIC (midway_ioasic_device) ---------------------------------------------------------------------------------

void Seattle::ioasic_reset()
{
	m_io_shuffle_active = false;   // (m_shuffle_default 0)
	m_io_sound_irq = 0x0080;
	m_io_reg[IOASIC_INTCTL] = 0;
	ioasic_fifo_reset(1);
	ioasic_update_irq();
	// midway_serial_pic_device::reset_w(1): the first PIC's index and status (not the PIC2's latch)
}

uint16_t Seattle::ioasic_fifo_status() const
{
	uint16_t r = 0;
	if (m_fifo_bytes == 0 && !m_force_fifo_full) r |= 0x08;
	if (m_fifo_bytes >= FIFO_SIZE / 2) r |= 0x10;
	if (m_fifo_bytes >= FIFO_SIZE || m_force_fifo_full) r |= 0x20;
	return r;
}

void Seattle::ioasic_fifo_reset(int state)
{
	if (state)
	{
		m_fifo_in = m_fifo_out = m_fifo_bytes = 0;
		m_force_fifo_full = 0;
		ioasic_update_irq();
	}
}

void Seattle::ioasic_fifo_w(uint16_t data)
{
	if (m_fifo_bytes < uint32_t(FIFO_SIZE))
	{
		m_fifo[m_fifo_in++ % FIFO_SIZE] = data;
		m_fifo_bytes++;
		ioasic_update_irq();
	}
	if (m_dcs) m_dcs->fifo_notify(int(m_fifo_bytes), FIFO_SIZE);
}

uint16_t Seattle::ioasic_fifo_r()
{
	uint16_t r = 0;
	if (m_fifo_bytes != 0)
	{
		r = m_fifo[m_fifo_out];
		m_fifo_out = (m_fifo_out + 1) % FIFO_SIZE;
		m_fifo_bytes--;
		ioasic_update_irq();
		if (m_fifo_bytes == 0 && m_dcs) m_fifo_force_empty_pc = m_dcs->cpu_debug().pc();
	}
	return r;
}

void Seattle::ioasic_update_irq()
{
	uint16_t bits = 0x2000;
	bits |= m_io_sound_irq & 0xff;
	bits |= m_io_reg[IOASIC_UARTIN] & 0x3f00;
	if (ioasic_fifo_status() & 8) bits |= 0x0008;
	if (bits) bits |= 0x0001;
	m_io_reg[IOASIC_INTSTAT] = bits;
	const int st = ((m_io_reg[IOASIC_INTCTL] & 1) && (m_io_reg[IOASIC_INTSTAT] & m_io_reg[IOASIC_INTCTL] & 0x3ffe)) ? 1 : 0;
	if (st != m_io_irq_state)
	{
		m_io_irq_state = st;
		set_irq(IOASIC_IRQ_NUM, st);
	}
}

uint32_t Seattle::ioasic_r(uint32_t off)
{
	off = m_io_shuffle_active ? kShuffle[off & 15] : off;
	uint32_t result = m_io_reg[off];
	switch (off)
	{
	case IOASIC_PORT0: result = m_io_shuffle_active ? inputs.dips : 0x2001; break;
	case IOASIC_PORT1: result = inputs.system; break;
	case IOASIC_PORT2:
	{
		// IN1: bits 12-15 the shifter (hshift_helper_device::gears_r, active high), the rest active low
		const int gear = std::clamp(inputs.gear, 0, 4);
		result = (inputs.in1 & 0x0fffu) | (gear ? (0x1000u << (gear - 1)) : 0u);
		break;
	}
	case IOASIC_PORT3: result = inputs.in2; break;
	case IOASIC_UARTIN:
		m_io_reg[off] &= ~0x1000u;
		if ((result & 0xff) == 0x0d) m_io_reg[off] = 0x300a;
		ioasic_update_irq();
		break;
	case IOASIC_SOUNDSTAT:
		result = m_dcs ? m_dcs->ioasic_soundstat() : 0x48;
		break;
	case IOASIC_SOUNDIN:
		result = 0;
		if (m_dcs) { result = m_dcs->data_r(); m_dcs->ack_w(); }   // (auto_ack)
		if (trace_io) std::fprintf(stderr, "SND< %04X t=%.6f pc=%08X\n", result, m_sched->time().as_double(), m_cpu->pc);
		break;
	case IOASIC_PICIN: result = uint32_t(pic_read()) | (uint32_t(pic_status_r()) << 8); break;
	default: break;
	}
	return result;
}

void Seattle::ioasic_w(uint32_t off, uint32_t data, uint32_t mask)
{
	off = m_io_shuffle_active ? kShuffle[off & 15] : off;
	const uint32_t oldreg = m_io_reg[off];
	if (m_io_shuffle_active) m_io_reg[off] = combine(oldreg, data, mask);
	const uint32_t newreg = m_io_reg[off];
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
		ioasic_fifo_reset(~newreg & 4);
		break;
	case IOASIC_SOUNDOUT:
		if (trace_io) std::fprintf(stderr, "SND> %04X t=%.6f pc=%08X\n", newreg & 0xffff, m_sched->time().as_double(), m_cpu->pc);
		if (m_dcs) m_dcs->data_w(uint16_t(newreg));
		break;
	case IOASIC_SOUNDIN: if (m_dcs) m_dcs->ack_w(); break;
	case IOASIC_PICOUT: pic_write(uint8_t(newreg)); break;
	case IOASIC_INTCTL: ioasic_update_irq(); break;
	default: break;
	}
}

// ---- the I/O ASIC's PIC (midway_serial_pic2_device) ---------------------------------------------------------------------

void Seattle::pic_generate_serial()
{
	// generate_serial_data(upper = 328): the system's year 1998, the serial number's low digit 6 (MAME's default),
	// machine().rand() as 0 (the port's runs repeat)
	const int year = PIC_YEAR, month = 12, day = 11;
	const uint32_t serial_number = 123450 + PIC_UPPER * 1000000u + PIC_SERIAL_DIGIT;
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

uint8_t Seattle::pic_status_r()
{
	uint8_t result = 0;
	if (m_pic_latch & 0xf00)
	{
		if (m_sched->time() > m_pic_latch_expire) m_pic_latch &= 0xff;
		else m_pic_latch -= 0x100;
		result = 1;
	}
	return result;
}

uint8_t Seattle::pic_read()
{
	uint8_t result = 0;
	if (m_pic_latch & 0xf00) result = m_pic_latch & 0xff;
	else if (m_pic_index < m_pic_total) result = 0xff;
	return result;
}

void Seattle::pic_write(uint8_t data)
{
	m_pic_latch = (data & 0x00f) | 0x480;
	m_pic_latch_expire = m_sched->time() + msched::attotime::from_msec(1);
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
			if (fixed_clock)
			{
				std::memset(&t, 0, sizeof(t));
				t.tm_year = 100; t.tm_mon = 0; t.tm_mday = 1; t.tm_wday = 6; t.tm_hour = 12;
			}
			else
			{
				const time_t now = std::time(nullptr);
#if defined(_WIN32)
				localtime_s(&t, &now);
#else
				localtime_r(&now, &t);
#endif
			}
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
	case 8:
		m_pic_latch = 0x400 | (~cmd & 0xff);
		break;
	default: break;
	}
}

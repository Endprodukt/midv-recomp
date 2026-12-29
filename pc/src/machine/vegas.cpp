// The Vegas board's Denver form: see vegas.h. Each part names the MAME function it follows.
#include "vegas.h"

#include <algorithm>
#include <cstring>
#include <ctime>

#include "seattle.h"
#include "pci_ide.h"
#include "../audio/dcs2.h"
#include "../cpu/mips3/mips3.h"
#include "../video/voodoo/voodoo1.h"

using msched::attotime;

namespace {
inline uint32_t combine(uint32_t old, uint32_t data, uint32_t mask) { return (old & ~mask) | (data & mask); }
uint8_t make_bcd(int v) { return uint8_t(((v / 10) << 4) | (v % 10)); }
int from_bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }

// vrc5074.cpp's register numbers (a register is 8 bytes: its low word, then its high word)
constexpr int NREG_SDRAM0 = 0x000 / 4, NREG_DCS2 = 0x010 / 4, NREG_PCIW0 = 0x060 / 4, NREG_PCIW1 = 0x068 / 4;
constexpr int NREG_INTCTRL = 0x088 / 4, NREG_INTSTAT0 = 0x090 / 4, NREG_INTSTAT1 = 0x098 / 4, NREG_INTCLR = 0x0a0 / 4;
constexpr int NREG_PCIINIT0 = 0x0f0 / 4, NREG_PCIINIT1 = 0x0f8 / 4;
constexpr int NREG_T0CTRL = 0x1c0 / 4, NREG_T0CNTR = 0x1c8 / 4, NREG_T3CNTR = 0x1f8 / 4;
constexpr uint32_t NILE_CLOCK = 100000000;   // (vegas_state::SYSTEM_CLOCK)
constexpr uint32_t NILE_BASE = 0x1fa00000, ROM_BASE = 0x1fc00000, UPDATE_BASE = 0x1fd00000;

// PCI device numbers (vegas.cpp: PCI_ID_NILE ":pci:00.0", PCI_ID_VIDEO ":pci:03.0", PCI_ID_IDE ":pci:05.0")
constexpr int DEVFN_NILE = 0 << 3, DEVFN_VIDEO = 3 << 3, DEVFN_IDE = 5 << 3;
constexpr uint32_t VD_BAR_SIZE[3] = { 32 * 1024 * 1024, 32 * 1024 * 1024, 256 };

// timekpr.cpp, the M48T37's places
constexpr int TK_FLAGS = 0x7ff0, TK_CENTURY = 0x7ff1, TK_WATCHDOG = 0x7ff7, TK_CONTROL = 0x7ff8, TK_SECONDS = 0x7ff9;
constexpr int TK_MINUTES = 0x7ffa, TK_HOURS = 0x7ffb, TK_DAY = 0x7ffc, TK_DATE = 0x7ffd, TK_MONTH = 0x7ffe, TK_YEAR = 0x7fff;
constexpr uint8_t CONTROL_W = 0x80, CONTROL_R = 0x40, SECONDS_ST = 0x80, FLAGS_WDF = 0x80;

int inc_bcd(uint8_t *data, int mask, int min, int max)   // (time_helper::inc_bcd)
{
	int bcd = (*data + 1) & mask;
	int carry = 0;
	if ((bcd & 0x0f) > 9) { bcd &= 0xf0; bcd += 0x10; }
	if (bcd > max) { bcd = min; carry = 1; }
	*data = uint8_t((*data & ~mask) | (bcd & mask));
	return carry;
}

// ins8250.cpp
constexpr int INT_RECEIVED_DATA = 0x01, INT_THR_EMPTY = 0x02, INT_LINE_STATUS = 0x04, INT_MODEM_STATUS = 0x08, INT_CHAR_TIMEOUT = 0x11;
constexpr uint8_t LSR_TSRE = 0x40, LSR_THRE = 0x20, LSR_DR = 0x01;
constexpr uint8_t MCR_DTR = 0x01, MCR_RTS = 0x02, MCR_OUT1 = 0x04, MCR_OUT2 = 0x08, MCR_LOOPBACK = 0x10, LCR_DLAB = 0x80;
} // namespace

// ---- NS16550 (ns16550_device, ins8250_uart_device, device_serial_interface) ---------------------------------------------

void VegasUart::start(msched::scheduler &s, uint32_t clock)
{
	m_clock = clock;
	// (device_serial_interface::tra_clock: the bit clock's edges, a bit goes out on each rising one)
	m_tra_clock = s.timer_alloc([this](int32_t) {
		m_tra_clock_state = !m_tra_clock_state;
		if (m_tra_clock_state) tra_edge();
	});
}

void VegasUart::reset()
{
	std::fill(std::begin(m_tfifo), std::end(m_tfifo), uint8_t(0));
	m_thead = m_ttail = 0;
	m_ier = 0;
	m_iir = 1;
	m_lcr = 0;
	m_mcr = 0;
	m_lsr = LSR_THRE | LSR_TSRE;
	update_msr();
	m_msr &= 0xf0;
	m_int_pending = 0;
	update_interrupt();
	m_tra_empty = true;
}

void VegasUart::update_interrupt()
{
	int state;
	if (((m_int_pending & m_ier) & 0x0f) != 0)
	{
		state = 1;
		m_iir &= ~(0x08 | 0x04 | 0x02);
		// highest to lowest
		if (m_ier & m_int_pending & INT_LINE_STATUS)
			m_iir |= 0x04 | 0x02;
		else if (m_ier & m_int_pending & INT_RECEIVED_DATA)
		{
			m_iir |= 0x04;
			if ((m_int_pending & INT_CHAR_TIMEOUT) == 0x11) m_iir |= 0x08;
		}
		else if (m_ier & m_int_pending & INT_THR_EMPTY)
			m_iir |= 0x02;
		m_iir &= ~0x01;
	}
	else
	{
		state = 0;
		m_iir |= 0x01;
		m_iir &= ~(0x08 | 0x04 | 0x02);
	}
	if (irq_cb) irq_cb(state);
}

void VegasUart::set_divisor(uint16_t dl)
{
	if (dl == m_dl) return;
	m_dl = dl;
	// update_baud_rate: set_rate(clock, dl * 16) - half a bit's time, the byte under way dropped, the bit clock stopped
	m_tra_rate = (m_clock && dl) ? attotime::from_hz(m_clock) * (uint32_t(dl) * 16) / 2 : attotime::never;
	m_tra_empty = true;
	m_tra_clock->adjust(attotime::never);
	if (!(m_lsr & LSR_TSRE)) tra_complete();
}

void VegasUart::set_fcr(uint8_t data)
{
	if (!(data & 1))
	{
		m_fcr = 0;
		m_iir &= ~0xc8;
		return;
	}
	if (!(m_fcr & 1) && (data & 1)) data |= 0x06;
	if (data & 2) clear_int(INT_CHAR_TIMEOUT | INT_RECEIVED_DATA);   // (the receive FIFO: always empty here)
	if (data & 4)
	{
		std::fill(std::begin(m_tfifo), std::end(m_tfifo), uint8_t(0));
		m_thead = m_ttail = 0;
		m_lsr |= LSR_THRE;
		trigger_int(INT_THR_EMPTY);
	}
	m_iir |= 0xc0;
	m_fcr = data & 0xc9;
}

void VegasUart::update_msr()
{
	uint8_t data;
	int change;
	if (m_mcr & MCR_LOOPBACK)
	{
		data = uint8_t(((m_mcr & (MCR_OUT1 | MCR_OUT2)) << 4) | ((m_mcr & MCR_DTR) << 5) | ((m_mcr & MCR_RTS) << 3));
		change = (m_msr ^ data) >> 4;
		if (!(m_msr & 0x40) && (data & 0x40)) change &= ~4;
	}
	else
	{
		data = 0;   // (DCD, RI, DSR and CTS at rest: nothing is plugged in)
		change = (m_msr ^ data) >> 4;
	}
	m_msr = uint8_t(data | change);
	if (change) trigger_int(INT_MODEM_STATUS);
}

void VegasUart::transmit_register_setup()
{
	if (!m_tra_rate.is_never()) m_tra_clock->adjust(m_tra_rate, 0, m_tra_rate);
	m_tra_sent = 0;
	m_tra_bit_count = m_frame_bits;
	m_tra_empty = false;
}

void VegasUart::tra_complete()
{
	if (!(m_fcr & 1))
	{
		// ins8250_uart_device::tra_complete
		if (!(m_lsr & LSR_THRE))
		{
			transmit_register_setup();
			m_lsr &= ~LSR_TSRE;
			m_lsr |= LSR_THRE;
			trigger_int(INT_THR_EMPTY);
		}
		else
			m_lsr |= LSR_TSRE;
		return;
	}
	if (m_ttail != m_thead)
	{
		transmit_register_setup();
		m_ttail = (m_ttail + 1) & 0x0f;
		m_lsr &= ~LSR_TSRE;
		if (m_ttail == m_thead)
		{
			m_lsr |= LSR_THRE;
			trigger_int(INT_THR_EMPTY);
		}
	}
	else
		m_lsr |= 0x40;
}

void VegasUart::tra_edge()
{
	if (!m_tra_empty)
	{
		// (tra_callback: the bit goes to the line, where nothing listens - in loopback mode it would come back in)
		if (++m_tra_sent == m_tra_bit_count) m_tra_empty = true;
		if (m_tra_empty) tra_complete();
	}
	if (m_tra_empty && !m_tra_rate.is_never()) m_tra_clock->adjust(attotime::never);
}

void VegasUart::write(int offset, uint8_t data)
{
	switch (offset & 7)
	{
	case 0:
		if (m_lcr & LCR_DLAB)
			set_divisor(uint16_t((m_dl & 0xff00) | data));
		else
		{
			m_thr = data;
			m_lsr &= ~LSR_THRE;
			if (m_fcr & 1) { m_tfifo[m_thead] = data; m_thead = (m_thead + 1) & 0x0f; }   // (push_tx)
			clear_int(INT_THR_EMPTY);
			if (m_lsr & LSR_TSRE) tra_complete();
		}
		break;
	case 1:
		if (m_lcr & LCR_DLAB)
			set_divisor(uint16_t((m_dl & 0x00ff) | (data << 8)));
		else
		{
			if ((m_lsr & LSR_THRE) && (data & INT_THR_EMPTY)) trigger_int(INT_THR_EMPTY);
			m_ier = data;
			update_interrupt();
		}
		break;
	case 2:
		set_fcr(data);
		break;
	case 3:
	{
		const bool frame_changed = ((m_lcr ^ data) & 0x3f) != 0;
		m_lcr = data;
		if (frame_changed)
		{
			// set_data_frame: a start bit, 5 to 8 data bits, the parity bit, one or two stop bits (1.5 counts as 2)
			const int bits = (m_lcr & 3) + 5;
			const int parity = (m_lcr >> 3) & 1;
			const int stop = !(m_lcr & 4) ? 1 : 2;
			m_frame_bits = 1 + bits + parity + stop;
		}
		break;
	}
	case 4:
		if ((m_mcr & 0x1f) != (data & 0x1f))
		{
			m_mcr = data & 0x1f;
			update_msr();
		}
		break;
	case 5:
	{
		m_lsr = uint8_t((m_lsr & (LSR_TSRE | LSR_THRE)) | (data & ~(LSR_TSRE | LSR_THRE)));
		int tmp = 0;
		tmp |= (m_lsr & LSR_DR) ? INT_RECEIVED_DATA : 0;
		tmp |= (m_lsr & 0x1e) ? INT_LINE_STATUS : 0;
		tmp |= (m_lsr & LSR_THRE) ? INT_THR_EMPTY : 0;
		trigger_int(tmp);
		break;
	}
	case 6:
		m_msr = uint8_t((m_msr & 0xf0) | (data & 0x0f));
		if (m_msr & 0x0f) trigger_int(INT_MODEM_STATUS);
		else clear_int(INT_MODEM_STATUS);
		break;
	case 7:
		m_scr = data;
		break;
	}
}

uint8_t VegasUart::read(int offset)
{
	uint8_t data = 0xff;
	switch (offset & 7)
	{
	case 0:
		if (m_lcr & LCR_DLAB)
			data = uint8_t(m_dl & 0xff);
		else
		{
			if (m_fcr & 1)
			{
				// pop_rx with nothing in the FIFO
				clear_int(INT_CHAR_TIMEOUT & ~1);
				m_lsr &= ~LSR_DR;
				m_rbr = 0;
			}
			else
			{
				clear_int(INT_RECEIVED_DATA);
				m_lsr &= ~LSR_DR;
			}
			data = m_rbr;
		}
		break;
	case 1:
		data = (m_lcr & LCR_DLAB) ? uint8_t(m_dl >> 8) : uint8_t(m_ier & 0x0f);
		break;
	case 2:
		data = m_iir;
		if ((m_iir & 0x0f) == 0x02) clear_int(INT_THR_EMPTY);
		break;
	case 3:
		data = m_lcr;
		break;
	case 4:
		data = m_mcr;
		break;
	case 5:
		data = m_lsr;
		if ((m_lsr & 0x1e) != 0)
		{
			m_lsr &= 0xe1;
			clear_int(INT_LINE_STATUS);
		}
		break;
	case 6:
		data = m_msr;
		m_msr &= 0xf0;
		clear_int(INT_MODEM_STATUS);
		break;
	case 7:
		data = m_scr;
		break;
	}
	return data;
}

// ---- the board ------------------------------------------------------------------------------------------------------------

SeattleVegas::SeattleVegas(Seattle &board) : b(board)
{
	msched::scheduler &s = *b.m_sched;
	// vrc5074_device::device_start: the DMA timer (MAME's does nothing), then the four timers; T0 and T1 only run out
	s.timer_alloc([](int32_t) {});
	for (int i = 0; i < 4; i++)
		m_timer[i] = s.timer_alloc([this](int32_t which) { if (which >= 2) timer_cb(which); });
	// the Nile's serial port: NS16550 at a twelfth of the system clock
	m_uart.start(s, NILE_CLOCK / 12);
	m_uart.irq_cb = [this](int st) { if (st != m_uart_irq) { m_uart_irq = st; update_nile_irqs(); } };

	// the timekeeper: a tick every second, the watchdog
	m_tk_timer = s.timer_alloc([this](int32_t) { tk_tick(); });
	m_tk_timer->adjust(attotime::from_seconds(1), 0, attotime::from_seconds(1));
	m_tk_watchdog_timer = s.timer_alloc([this](int32_t) { tk_watchdog(); });

	// the SIO's two serial ports (NS16550, 1.8432 MHz), their interrupts joined (MAME's "duart_irq")
	m_uart1.start(s, 1843200);
	m_uart2.start(s, 1843200);
	auto duart = [this](int which, int st) {
		m_duart_irq[which] = st;
		const int any = (m_duart_irq[0] | m_duart_irq[1]) ? 1 : 0;
		if (any != m_duart_irq_state) { m_duart_irq_state = any; update_sio_irqs(); }
	};
	m_uart1.irq_cb = [duart](int st) { duart(0, st); };
	m_uart2.irq_cb = [duart](int st) { duart(1, st); };
	map_cpu_space();
}

void SeattleVegas::reset()
{
	// vrc5074_device::device_reset (the windows and the timers stay as they are)
	std::memset(m_regs, 0, sizeof(m_regs));
	m_nile_irq_state = 0;
	m_sdram_addr[0] = m_sdram_addr[1] = 0;
	m_uart_irq = 0;
	m_irq_pins = 0;
	// voodoo_pci_device::device_reset
	std::memset(m_vd_pcictrl, 0, sizeof(m_vd_pcictrl));
	m_uart.reset();
	m_uart1.reset();
	m_uart2.reset();
	clock_to_ram();
}

void SeattleVegas::machine_reset()
{
	// (the sound board's reset is the caller's)
	std::fill(std::begin(m_cpuio_data), std::end(m_cpuio_data), uint8_t(0));
	reset_sio();
	m_duart_irq_state = 0;
	m_keypad_select = 0;
}

// ---- the CPU's physical address space (vrc5074_device::map_cpu_space) -----------------------------------------------------

void SeattleVegas::map_cpu_space()
{
	// a window register: its low four bits the size (1 << (36 - n) bytes; 0: off), its high bits the base
	auto window = [this](int reg, Window &w, uint32_t limit) {
		const uint32_t cfg = m_regs[reg];
		const int mask = cfg & 0xf;
		w = Window{};
		if (mask < 5 || !limit) return;   // (MAME stops below 5: more than the 32 bits)
		uint32_t size = 1u << (36 - mask);
		if (size > limit) size = limit;
		w.lo = cfg & 0xffe00000;
		w.hi = w.lo + size - 1;
	};
	window(NREG_SDRAM0, m_win_ram, uint32_t(b.m_ram.size()));   // (SDRAM1: no memory there)
	for (int i = 0; i < 7; i++) window(NREG_DCS2 + i * 2, m_win_cs[i], 0x80000000u);
	for (int i = 0; i < 2; i++) window(NREG_PCIW0 + i * 2, m_win_pci[i], 0x80000000u);

	// the CPU's fast pages: the boot ROM, and the RAM's pages no later window lies over
	b.m_cpu->clear_fast_maps();
	b.m_cpu->map_ram(ROM_BASE, uint32_t(b.m_rom.size()) & ~0xfffu, b.m_rom.data(), false);
	if (m_win_ram.lo <= m_win_ram.hi)
		for (uint32_t a = m_win_ram.lo; a <= m_win_ram.hi; a += 4096)
		{
			bool covered = false;
			for (const Window &w : m_win_cs)
				if (w.contains(a) || w.contains(a + 4095)) covered = true;
			for (const Window &w : m_win_pci)
				if (w.contains(a) || w.contains(a + 4095)) covered = true;
			if (!covered) b.m_cpu->map_ram(a, 4096, &b.m_ram[a - m_win_ram.lo], true);
			if (a + 4096 < a) break;
		}
	fast_lfb_update();
}

// The Voodoo 3's frame buffer region holds its command FIFO: a game writes 16 words there for every triangle, each
// through the windows, the PCI bus and its devices. Where that way is plain - the region whole inside one PCI memory
// window, address for address, the other window not over it - bus_write goes straight to the card. Set anew wherever
// the windows, the PCI bus' addresses or the card's own change.
void SeattleVegas::fast_lfb_update()
{
	m_fast_lfb_size = 0;
	if (!(m_vd_pci.command & 2) || m_vd_bar[1] >= 0xfffffffcu) return;
	const uint32_t base = m_vd_bar[1] & ~(VD_BAR_SIZE[1] - 1), size = VD_BAR_SIZE[1];
	for (int i = 1; i >= 0; i--)
	{
		const Window &w = m_win_pci[i];
		if (w.lo > w.hi) continue;
		const uint32_t span = w.hi - w.lo;
		if (m_pci_type[i] != 0x6 || span > m_pci_mask[i] || base < m_pci_laddr[i] || base - m_pci_laddr[i] > span || size - 1 > span - (base - m_pci_laddr[i]))
		{
			if (i == 1) continue;   // (window 0 may still hold it, where window 1 does not lie over it: checked below)
			return;
		}
		const uint32_t lo = w.lo + (base - m_pci_laddr[i]);
		if (i == 0 && m_win_pci[1].lo <= m_win_pci[1].hi && m_win_pci[1].lo <= lo + (size - 1) && m_win_pci[1].hi >= lo) return;
		m_fast_lfb_lo = lo;
		m_fast_lfb_size = size;
		return;
	}
}

uint32_t SeattleVegas::bus_read(uint32_t pa, uint32_t mask)
{
	pa &= ~3u;
	// what MAME installs later wins: the PCI windows, the chip selects (where the board has something), the RAM; the
	// Nile's own registers, the ROM and the update region lie outside all of those
	for (int i = 1; i >= 0; i--)
		if (m_win_pci[i].contains(pa)) return pci_window_r(i, pa - m_win_pci[i].lo, mask);
	for (int i = 6; i >= 0; i--)
		if (m_win_cs[i].contains(pa))
		{
			uint32_t v = 0;
			if (cs_read(i + 2, pa - m_win_cs[i].lo, mask, v)) return v;
		}
	if (m_win_ram.contains(pa)) { uint32_t v; std::memcpy(&v, &b.m_ram[pa - m_win_ram.lo], 4); return v; }
	if (pa >= NILE_BASE && pa < NILE_BASE + 0x200) return reg_r((pa - NILE_BASE) >> 2);
	if (pa >= NILE_BASE + 0x200 && pa < NILE_BASE + 0x300) return nile_config_read(int((pa - NILE_BASE - 0x200) >> 2));
	if (pa >= NILE_BASE + 0x300 && pa < NILE_BASE + 0x340) return m_uart.read(int((pa - NILE_BASE - 0x300) >> 3));   // (serial_r)
	if (pa >= ROM_BASE && pa < ROM_BASE + b.m_rom.size()) { uint32_t v; std::memcpy(&v, &b.m_rom[pa - ROM_BASE], 4); return v; }
	if (pa >= UPDATE_BASE && pa < UPDATE_BASE + b.m_update.size()) { uint32_t v; std::memcpy(&v, &b.m_update[pa - UPDATE_BASE], 4); return v; }
	b.unmapped_reads++;
	if (b.trace_unmapped) std::fprintf(stderr, "unmapped read %08X (pc %08X)\n", pa, b.m_cpu->pc);
	return 0;
}

void SeattleVegas::bus_write(uint32_t pa, uint32_t data, uint32_t mask)
{
	pa &= ~3u;
	if (pa - m_fast_lfb_lo < m_fast_lfb_size) { b.m_voodoo->write_lfb((pa - m_fast_lfb_lo) >> 2, data, mask); return; }
	for (int i = 1; i >= 0; i--)
		if (m_win_pci[i].contains(pa)) { pci_window_w(i, pa - m_win_pci[i].lo, data, mask); return; }
	for (int i = 6; i >= 0; i--)
		if (m_win_cs[i].contains(pa) && cs_write(i + 2, pa - m_win_cs[i].lo, data, mask)) return;
	if (m_win_ram.contains(pa))
	{
		uint8_t *p = &b.m_ram[pa - m_win_ram.lo];
		uint32_t v; std::memcpy(&v, p, 4); v = combine(v, data, mask); std::memcpy(p, &v, 4);
		return;
	}
	if (pa >= NILE_BASE && pa < NILE_BASE + 0x200) { reg_w((pa - NILE_BASE) >> 2, data, mask); return; }
	if (pa >= NILE_BASE + 0x200 && pa < NILE_BASE + 0x300) { nile_config_write(int((pa - NILE_BASE - 0x200) >> 2), data, mask); return; }
	if (pa >= NILE_BASE + 0x300 && pa < NILE_BASE + 0x340) { m_uart.write(int((pa - NILE_BASE - 0x300) >> 3), uint8_t(data)); return; }   // (serial_w)
	b.unmapped_writes++;
	if (b.trace_unmapped) std::fprintf(stderr, "unmapped write %08X = %08X & %08X (pc %08X)\n", pa, data, mask, b.m_cpu->pc);
}

// ---- the PCI windows (vrc5074_device::pci0_r .. pci1_w) and the bus behind them -------------------------------------------

void SeattleVegas::setup_pci_space()
{
	for (int index = 0; index < 2; index++)
	{
		const int mask = m_regs[NREG_PCIW0 + index * 2] & 0xf;
		m_pci_mask[index] = uint32_t((uint64_t(1) << (36 - mask)) - 1);
		m_pci_laddr[index] = m_regs[NREG_PCIINIT0 + index * 2] & ~m_pci_mask[index];
		m_pci_type[index] = m_regs[NREG_PCIINIT0 + index * 2] & 0xe;
	}
	fast_lfb_update();
}

uint32_t SeattleVegas::pci_window_r(int index, uint32_t offset, uint32_t mask)
{
	const uint32_t pci_addr = m_pci_laddr[index] | (offset & m_pci_mask[index]);
	switch (m_pci_type[index])
	{
	case 0x6: return pci_mem_read(pci_addr, mask);
	case 0x2: return pci_io_read(pci_addr, mask);
	case 0xa:
		// a configuration cycle: the device by its line in the address
		for (int dev = 0; dev < 31 - 21; dev++)
			if ((pci_addr >> (21 + dev)) & 1)
			{
				m_config_address = (uint32_t(dev) << 11) | 0x80000000u | (pci_addr & 0xff);
				break;
			}
		return (m_config_address & 0x80000000u) ? config_read(m_config_address, mask) : 0xffffffffu;
	default: return 0;
	}
}

void SeattleVegas::pci_window_w(int index, uint32_t offset, uint32_t data, uint32_t mask)
{
	const uint32_t pci_addr = m_pci_laddr[index] | (offset & m_pci_mask[index]);
	switch (m_pci_type[index])
	{
	case 0x6: pci_mem_write(pci_addr, data, mask); break;
	case 0x2: pci_io_write(pci_addr, data, mask); break;
	case 0xa:
		for (int dev = 0; dev < 31 - 21; dev++)
			if ((pci_addr >> (21 + dev)) & 1)
			{
				m_config_address = (uint32_t(dev) << 11) | 0x80000000u | (pci_addr & 0xff);
				break;
			}
		if (m_config_address & 0x80000000u) config_write(m_config_address, data, mask);
		break;
	default: break;
	}
}

// The memory space: the IDE controller's regions over the Voodoo 3's (its registers and its frame buffer, 32 MB each),
// those over the Nile's own target window, which is the RAM from address 0 (vrc5074_device::map_extra, target1_r/w) once
// the program has given it a size
uint32_t SeattleVegas::pci_mem_read(uint32_t addr, uint32_t mask)
{
	uint32_t v = 0;
	if (b.m_ide->mem_read(addr, mask, v)) return v;
	if (m_vd_pci.command & 2)
		for (int i = 1; i >= 0; i--)
		{
			if (m_vd_bar[i] >= 0xfffffffcu) continue;
			const uint32_t off = addr - (m_vd_bar[i] & ~(VD_BAR_SIZE[i] - 1));
			if (off < VD_BAR_SIZE[i]) return i ? b.m_voodoo->read_lfb(off >> 2, mask) : b.m_voodoo->read(off >> 2, mask);
		}
	if ((m_sdram_addr[0] & 0xf) && addr < b.m_ram.size()) { std::memcpy(&v, &b.m_ram[addr & ~3u], 4); return v; }
	return 0;
}

void SeattleVegas::pci_mem_write(uint32_t addr, uint32_t data, uint32_t mask)
{
	if (b.m_ide->mem_write(addr, data, mask)) return;
	if (m_vd_pci.command & 2)
		for (int i = 1; i >= 0; i--)
		{
			if (m_vd_bar[i] >= 0xfffffffcu) continue;
			const uint32_t off = addr - (m_vd_bar[i] & ~(VD_BAR_SIZE[i] - 1));
			if (off < VD_BAR_SIZE[i])
			{
				if (i) b.m_voodoo->write_lfb(off >> 2, data, mask);
				else b.m_voodoo->write(off >> 2, data, mask);
				return;
			}
		}
	if ((m_sdram_addr[0] & 0xf) && addr < b.m_ram.size())
	{
		uint8_t *p = &b.m_ram[addr & ~3u];
		uint32_t v; std::memcpy(&v, p, 4); v = combine(v, data, mask); std::memcpy(p, &v, 4);
		b.m_cpu->host_wrote(addr);
	}
}

// The I/O space: the IDE controller's ports, the VGA ports 0x3b0-0x3df (voodoo_3_pci_device::map_extra: the chip's
// registers from 0xb0), the Voodoo 3's 256 bytes of I/O
uint32_t SeattleVegas::pci_io_read(uint32_t addr, uint32_t mask)
{
	uint32_t v = 0;
	if (b.m_ide->io_read(addr, mask, v)) return v;
	if (addr >= 0x3b0 && addr < 0x3e0) return b.m_voodoo->read(0xb0 / 4 + ((addr - 0x3b0) >> 2), mask);
	if ((m_vd_pci.command & 1) && m_vd_bar[2] < 0xfffffffcu)
	{
		const uint32_t off = addr - (m_vd_bar[2] & ~(VD_BAR_SIZE[2] - 1));
		if (off < VD_BAR_SIZE[2]) return b.m_voodoo->read_io(off >> 2, mask);
	}
	return 0;
}

void SeattleVegas::pci_io_write(uint32_t addr, uint32_t data, uint32_t mask)
{
	if (b.m_ide->io_write(addr, data, mask)) return;
	if (addr >= 0x3b0 && addr < 0x3e0) { b.m_voodoo->write(0xb0 / 4 + ((addr - 0x3b0) >> 2), data, mask); return; }
	if ((m_vd_pci.command & 1) && m_vd_bar[2] < 0xfffffffcu)
	{
		const uint32_t off = addr - (m_vd_bar[2] & ~(VD_BAR_SIZE[2] - 1));
		if (off < VD_BAR_SIZE[2]) b.m_voodoo->write_io(off >> 2, data, mask);
	}
}

// ---- PCI configuration ----------------------------------------------------------------------------------------------------

uint32_t SeattleVegas::nile_config_read(int reg)
{
	// set_ids_host(0x1033005a, 0x04, 0x00000000), status 0x0280; 0x18-0x27 is sdram_addr_r: 0
	switch (reg)
	{
	case 0: return 0x1033 | (0x005au << 16);
	case 1: return m_nile_pci.command | (0x0280u << 16);
	case 2: return (0x060000u << 8) | 0x04;
	case 3: return 0x01u << 16;   // (pci_bridge_device::header_type_r)
	case 15: return m_nile_pci.intr_line | (uint32_t(m_nile_pci.intr_pin) << 8);
	default: return 0;
	}
}

void SeattleVegas::nile_config_write(int reg, uint32_t data, uint32_t mask)
{
	if (reg == 1 && (mask & 0xffff))
	{
		const uint16_t m = uint16_t(mask) & m_nile_pci.command_mask;
		m_nile_pci.command = uint16_t((m_nile_pci.command & ~m) | (data & m));
	}
	// sdram_addr_w: the target windows onto the RAM (0x18 the first)
	if (reg == 0x18 / 4) m_sdram_addr[0] = data;
	if (reg == 0x20 / 4) m_sdram_addr[1] = data;
	if (reg == 15)
	{
		if (mask & 0xff) m_nile_pci.intr_line = uint8_t(data);
		if (mask & 0xff00) m_nile_pci.intr_pin = uint8_t(data >> 8);
	}
}

uint32_t SeattleVegas::config_read(uint32_t addr, uint32_t mask)
{
	const int bus = (addr >> 16) & 0xff, devfn = (addr >> 8) & 0xff, reg = (addr & 0xfc) >> 2;
	if (bus != 0) return 0xffffffffu;
	switch (devfn)
	{
	case DEVFN_NILE: return nile_config_read(reg);
	case DEVFN_VIDEO:
		// voodoo_3_pci_device: set_ids(0x121a0005, 0x02, 0x030000, 0), three regions, pcictrl at 0x40-0x5f
		switch (reg)
		{
		case 0: return 0x121a | (0x0005u << 16);
		case 1: return m_vd_pci.command;
		case 2: return (0x030000u << 8) | 0x02;
		case 4: case 5: return m_vd_bar[reg - 4] & ~(VD_BAR_SIZE[reg - 4] - 1);
		case 6: return (m_vd_bar[2] & ~(VD_BAR_SIZE[2] - 1)) | 1;   // (I/O)
		case 15: return m_vd_pci.intr_line | (uint32_t(m_vd_pci.intr_pin) << 8);
		case 0x40 / 4: return (m_vd_pcictrl[0] & ~0xfu) | 0x1;       // (pcictrl_r: the Banshee and later)
		case 0x54 / 4: return 0x00006002;
		default: return (reg >= 16 && reg < 24) ? m_vd_pcictrl[reg - 16] : 0;
		}
	case DEVFN_IDE: return b.m_ide->config_read(reg, mask);
	default: return 0xffffffffu;
	}
}

void SeattleVegas::config_write(uint32_t addr, uint32_t data, uint32_t mask)
{
	const int bus = (addr >> 16) & 0xff, devfn = (addr >> 8) & 0xff, reg = (addr & 0xfc) >> 2;
	if (bus != 0) return;
	switch (devfn)
	{
	case DEVFN_NILE: nile_config_write(reg, data, mask); break;
	case DEVFN_VIDEO:
		if (reg == 1 && (mask & 0xffff))
		{
			const uint16_t m = uint16_t(mask) & m_vd_pci.command_mask;
			m_vd_pci.command = uint16_t((m_vd_pci.command & ~m) | (data & m));
		}
		else if (reg >= 4 && reg <= 6) m_vd_bar[reg - 4] = data;   // (pci_device::address_base_w: the word as written)
		else if (reg == 15)
		{
			if (mask & 0xff) m_vd_pci.intr_line = uint8_t(data);
			if (mask & 0xff00) m_vd_pci.intr_pin = uint8_t(data >> 8);
		}
		else if (reg >= 16 && reg < 24)
		{
			m_vd_pcictrl[reg - 16] = combine(m_vd_pcictrl[reg - 16], data, mask);
			if (reg == 16) b.m_voodoo->set_init_enable(data);
		}
		fast_lfb_update();
		break;
	case DEVFN_IDE: b.m_ide->config_write(reg, data, mask); break;
	default: break;
	}
}

// ---- the Nile's interrupts and timers ---------------------------------------------------------------------------------------

void SeattleVegas::pci_intr(int index, int state)   // (update_pci_irq)
{
	m_nile_irq_state &= ~(1 << (index + 8));
	m_nile_irq_state |= (state ? 1 : 0) << (index + 8);
	update_nile_irqs();
}

void SeattleVegas::update_nile_irqs()
{
	const uint32_t intctll = m_regs[NREG_INTCTRL + 0];
	const uint32_t intctlh = m_regs[NREG_INTCTRL + 1];
	uint8_t irq = 0;

	if (m_uart_irq) m_nile_irq_state |= 0x0010;
	else m_nile_irq_state &= ~0x0010;

	m_regs[NREG_INTSTAT0 + 0] = 0;
	m_regs[NREG_INTSTAT0 + 1] = 0;
	m_regs[NREG_INTSTAT1 + 0] = 0;
	m_regs[NREG_INTSTAT1 + 1] = 0;

	// a source: four bits of INTCTRL, bit 3 its enable, bits 0-2 the CPU's interrupt line
	for (int i = 0; i < 8; i++)
		if (m_nile_irq_state & (1 << i))
			if ((intctll >> (4 * i + 3)) & 1)
			{
				const int vector = (intctll >> (4 * i)) & 7;
				if (vector < 6)
				{
					irq |= 1 << vector;
					m_regs[NREG_INTSTAT0 + vector / 2] |= 1u << (i + 16 * (vector & 1));
				}
			}
	for (int i = 0; i < 8; i++)
		if (m_nile_irq_state & (1 << (i + 8)))
			if ((intctlh >> (4 * i + 3)) & 1)
			{
				const int vector = (intctlh >> (4 * i)) & 7;
				if (vector < 6)
				{
					irq |= 1 << vector;
					m_regs[NREG_INTSTAT0 + vector / 2] |= 1u << (i + 8 + 16 * (vector & 1));
				}
			}

	const uint8_t change = m_irq_pins ^ irq;
	for (int i = 0; i < 6; i++)
		if (change & (1 << i)) b.set_irq(i, (irq >> i) & 1);
	m_irq_pins = irq;
}

void SeattleVegas::timer_cb(int which)   // (nile_timer_callback: the general purpose timer and the watchdog timer)
{
	m_timer[which]->adjust(attotime::from_double(m_timer_period[which]), which);
	if (which == 2) m_nile_irq_state |= 1 << 6;
	if (which == 3) m_nile_irq_state |= 1 << 5;
	update_nile_irqs();
}

// ---- the Nile's registers (cpu_reg_r, cpu_reg_w) ----------------------------------------------------------------------------

uint32_t SeattleVegas::reg_r(uint32_t offset)
{
	uint32_t result = m_regs[offset];
	if (offset >= uint32_t(NREG_T0CNTR) && offset <= uint32_t(NREG_T3CNTR) && (offset - NREG_T0CNTR) % 4 == 0)
	{
		// a timer's counter: what is left of it, in system clocks
		const int which = int(offset - NREG_T0CNTR) / 4;
		if (m_regs[offset - 1] & 1)
			result = m_regs[offset] = uint32_t(m_timer[which]->remaining().as_double() * NILE_CLOCK);
	}
	return result;
}

void SeattleVegas::reg_w(uint32_t offset, uint32_t data, uint32_t mask)
{
	const uint32_t olddata = m_regs[offset];
	m_regs[offset] = combine(olddata, data, mask);
	const int reg = int(offset);

	// the windows are laid out again when a RAM or chip select register's high word, or a PCI window's low word is written
	if (reg <= NREG_DCS2 + 6 * 2 + 1 && (reg & 1)) { map_cpu_space(); return; }
	if (reg == NREG_PCIW0 || reg == NREG_PCIW1) { map_cpu_space(); return; }
	if (reg == NREG_INTCTRL || reg == NREG_INTCTRL + 1) { update_nile_irqs(); return; }
	if (reg == NREG_INTCLR)
	{
		m_nile_irq_state &= ~(m_regs[offset] & ~0xf00);
		update_nile_irqs();
		return;
	}
	if (reg == NREG_PCIINIT0 || reg == NREG_PCIINIT1) { setup_pci_space(); return; }
	if (reg >= NREG_T0CTRL + 1 && reg <= NREG_T0CTRL + 13 && (reg - NREG_T0CTRL - 1) % 4 == 0)
	{
		// a timer's control bits: bit 0 runs it, bit 1 puts another timer's count on top as its prescaler
		const int which = (reg - NREG_T0CTRL) / 4;
		const double tick = attotime::from_hz(NILE_CLOCK).as_double();
		m_timer_period[which] = double(uint64_t(m_regs[NREG_T0CTRL + which * 4]) + 1) * tick;
		if (m_regs[offset] & 2)
		{
			const uint32_t scale_src = (m_regs[offset] >> 2) & 0x3;
			m_timer_period[which] += double(uint64_t(m_regs[NREG_T0CTRL + scale_src * 4]) + 1) * tick;
		}
		if (!(olddata & 1) && (m_regs[offset] & 1))
			m_timer[which]->adjust(attotime::from_hz(NILE_CLOCK) * m_regs[NREG_T0CNTR + which * 4], which);
		else if ((olddata & 1) && !(m_regs[offset] & 1))
		{
			m_regs[offset + 1] = uint32_t(m_timer[which]->remaining().as_double() * NILE_CLOCK);
			m_timer[which]->adjust(attotime::never, which);
		}
		return;
	}
	if (reg >= NREG_T0CNTR && reg <= NREG_T3CNTR && (reg - NREG_T0CNTR) % 4 == 0)
	{
		const int which = (reg - NREG_T0CNTR) / 4;
		if (m_regs[offset - 1] & 1)
			m_timer[which]->adjust(attotime::from_hz(NILE_CLOCK) * m_regs[offset], which);
	}
}

// ---- the chip selects -------------------------------------------------------------------------------------------------------

bool SeattleVegas::cs_read(int cs, uint32_t off, uint32_t mask, uint32_t &v)
{
	// a register of 8 bits answers on each byte of the word the CPU reads
	auto bytes = [&](auto &&fn) {
		v = 0;
		for (int i = 0; i < 4; i++)
			if (mask & (0xffu << (8 * i))) v |= uint32_t(fn(off + i)) << (8 * i);
	};
	switch (cs)
	{
	case 2:   // vegas_cs2_map: the SIO's registers
		if (off >= 0x7004) return false;
		bytes([this](uint32_t o) { return sio_r(o); });
		return true;
	case 3:   // the A/D converter
		if (off >= 4) return false;
		v = analog_port_r();
		return true;
	case 4:   // the timekeeper (timekeeper_r)
		if (off >= 0x8000) return false;
		v = 0xffffffffu;
		for (int i = 0; i < 4; i++)
			if (mask & (0xffu << (8 * i))) v = (v & ~(0xffu << (8 * i))) | (uint32_t(tk_read(off + i)) << (8 * i));
		if (off >= 0x7ff0) b.m_exec->eat_cycles(30);
		return true;
	case 5:   // the CPU board's four registers (cpu_io_r); unknown_r
		if (off < 4) { bytes([this](uint32_t o) { return m_cpuio_data[o & 3]; }); return true; }
		if (off >= 0x100000 && off < 0x200000) { v = 0xffffffffu; return true; }
		return false;
	case 6:   // the I/O ASIC (packed_r: two of its registers in a word), the sound board's IDMA port
	case 7:   // the Ethernet chip (ethernet_r), the sound board's IDMA port
		if (cs == 6 && off < 0x40)
		{
			v = 0;
			if (mask & 0x0000ffffu) v |= b.ioasic_r((off >> 2) * 2) & 0xffff;
			if (mask & 0xffff0000u) v |= (b.ioasic_r((off >> 2) * 2 + 1) & 0xffff) << 16;
			return true;
		}
		if (cs == 7 && off >= 0x1000 && off < 0x1010)
		{
			const int o = int(off - 0x1000) >> 2;
			v = 0;
			if (mask & 0x0000ffffu) v |= b.smc_read(o * 2 + 0, uint16_t(mask));
			if (mask & 0xffff0000u) v |= uint32_t(b.smc_read(o * 2 + 1, uint16_t(mask >> 16))) << 16;
			return true;
		}
		if (off == 0x7000) { v = b.m_dcs ? b.m_dcs->idma_data_r() : 0; return true; }
		return false;
	case 8:   // (the Denver's) vegas_cs8_map: the TL16C552's two serial ports and its parallel port, in the low byte
		if (!b.denver()) return false;
		if (off >= 0x01000000 && off < 0x01000020) { v = m_uart1.read(int(off - 0x01000000) >> 2); return true; }
		if (off >= 0x01400000 && off < 0x01400020) { v = m_uart2.read(int(off - 0x01400000) >> 2); return true; }
		if (off >= 0x01800000 && off < 0x01800020) { v = 0x7; return true; }   // (parallel_r)
		return false;
	default: return false;
	}
}

bool SeattleVegas::cs_write(int cs, uint32_t off, uint32_t data, uint32_t mask)
{
	auto bytes = [&](auto &&fn) {
		for (int i = 0; i < 4; i++)
			if (mask & (0xffu << (8 * i))) fn(off + i, uint8_t(data >> (8 * i)));
	};
	switch (cs)
	{
	case 2:
		if (off >= 0x7004) return false;
		bytes([this](uint32_t o, uint8_t d) { sio_w(o, d); });
		return true;
	case 3:
		if (off >= 4) return false;
		analog_port_w(data);
		return true;
	case 4:   // timekeeper_w: only after the unlock (the SIO's register 6), which every write takes away again
		if (off >= 0x8000) return false;
		if (m_cmos_unlocked)
		{
			bytes([this](uint32_t o, uint8_t d) { tk_write(o, d); });
			m_cmos_unlocked = 0;
		}
		return true;
	case 5:
		if (off >= 4) return false;
		bytes([this](uint32_t o, uint8_t d) { cpu_io_w(o, d); });
		return true;
	case 6:
	case 7:
		if (cs == 6 && off < 0x40)
		{
			if (mask & 0x0000ffffu) b.ioasic_w((off >> 2) * 2, data & 0xffff, 0x0000ffffu);
			if (mask & 0xffff0000u) b.ioasic_w((off >> 2) * 2 + 1, data >> 16, 0x0000ffffu);
			return true;
		}
		if (cs == 6 && off == 0x1000) { b.ioasic_fifo_w(uint16_t(data)); return true; }   // (asic_fifo_w)
		if (cs == 6 && off == 0x3000)
		{
			// dcs3_fifo_full_w (midway_ioasic_device::fifo_full_w)
			if (b.m_side) b.m_side->touch();
			b.m_force_fifo_full = 1;
			b.ioasic_fifo_changed();
			if (b.m_dcs) b.m_dcs->fifo_notify(int(b.m_fifo_bytes), Seattle::FIFO_SIZE);
			return true;
		}
		if (cs == 7 && off >= 0x1000 && off < 0x1010)
		{
			const int o = int(off - 0x1000) >> 2;
			if (mask & 0x0000ffffu) b.smc_write(o * 2 + 0, uint16_t(data), uint16_t(mask));
			if (mask & 0xffff0000u) b.smc_write(o * 2 + 1, uint16_t(data >> 16), uint16_t(mask >> 16));
			return true;
		}
		if (off == 0x5000) { if (b.m_dcs) b.m_dcs->idma_addr_w(data); return true; }
		if (off == 0x7000) { if (b.m_dcs) b.m_dcs->idma_data_w(data, mask); return true; }
		return false;
	case 8:
		if (!b.denver()) return false;
		if (off >= 0x01000000 && off < 0x01000020) { if (mask & 0xff) m_uart1.write(int(off - 0x01000000) >> 2, uint8_t(data)); return true; }
		if (off >= 0x01400000 && off < 0x01400020) { if (mask & 0xff) m_uart2.write(int(off - 0x01400000) >> 2, uint8_t(data)); return true; }
		if (off >= 0x01800000 && off < 0x01800020) return true;   // (parallel_w)
		if (off == 0x01c00000) return true;                       // (mpsreset_w)
		return false;
	default: return false;
	}
}

// ---- the SIO board (sio_r, sio_w, update_sio_irqs) --------------------------------------------------------------------------
// interrupt bits: 0x01 the timekeeper's watchdog, 0x02 the A/D converter, 0x04 the I/O ASIC, 0x08 NSS, 0x10 the Ethernet
// chip, 0x20 VSYNC

void SeattleVegas::update_sio_irqs()
{
	pci_intr(2, ((m_sio_irq_state & m_sio_irq_enable) || m_duart_irq_state) ? 1 : 0);   // (INTC#)
}

void SeattleVegas::vblank_assert(int state)
{
	if ((m_sio_irq_enable & 0x20) && ((state && !(m_sio_reset_ctrl & 0x10)) || (!state && (m_sio_reset_ctrl & 0x10))))
	{
		m_sio_irq_state |= 0x20;
		update_sio_irqs();
	}
}

void SeattleVegas::ioasic_irq(int state)
{
	if (state) m_sio_irq_state |= 0x04;
	else m_sio_irq_state &= ~0x04;
	update_sio_irqs();
}

void SeattleVegas::ethernet_interrupt(int state)
{
	if (state) m_sio_irq_state |= 0x10;
	else m_sio_irq_state &= ~0x10;
	update_sio_irqs();
}

void SeattleVegas::reset_sio()
{
	m_sio_reset_ctrl = 0;
	m_sio_irq_enable = 0;
	m_sio_irq_state = 0;
	m_sio_led_state = 0;
	update_sio_irqs();
}

uint8_t SeattleVegas::sio_r(uint32_t offset)
{
	switch (offset >> 12)
	{
	case 0:
		m_cpuio_data[3] |= 0x1;
		return m_sio_reset_ctrl;
	case 1: return m_sio_irq_enable;
	case 2: return m_sio_irq_state & m_sio_irq_enable;
	case 3: return m_sio_irq_state;
	case 4: return m_sio_led_state;
	default: return 0;   // (5: other games' joysticks)
	}
}

void SeattleVegas::sio_w(uint32_t offset, uint8_t data)
{
	if (!(m_cpuio_data[3] & 0x1)) return;
	switch (offset >> 12)
	{
	case 0:
		// bit 0 low resets the I/O ASIC and the sound board
		if (!(data & (1 << 0))) b.ioasic_reset();
		if (b.m_dcs) b.m_dcs->reset_w(data & 0x01);
		// bit 2 going high resets the Ethernet chip
		if ((data & (1 << 2)) && !(m_sio_reset_ctrl & (1 << 2))) b.smc_reset();
		// bit 3 low takes the VSYNC interrupt away
		if (!(data & (1 << 3)))
		{
			m_sio_irq_state &= ~0x20;
			update_sio_irqs();
		}
		m_sio_reset_ctrl = data;
		break;
	case 1:
		m_sio_irq_enable = data;
		update_sio_irqs();
		break;
	case 4:
		m_sio_led_state = data;
		break;
	case 6:
		m_cmos_unlocked = 1;
		break;
	case 7:   // (timekeeper_device::watchdog_write)
		if ((tk_data()[TK_WATCHDOG] & 0x7f) != 0) m_tk_watchdog_timer->adjust(m_tk_watchdog_delay);
		break;
	default: break;
	}
}

void SeattleVegas::cpu_io_w(uint32_t offset, uint8_t data)
{
	m_cpuio_data[offset & 3] = data;
	switch (offset & 3)
	{
	case 0:
		b.outputs.status_leds = uint8_t(~data);   // (the CPU board's seven segment display)
		break;
	case 1:
		// the PLD's configuration; bit 0 low holds the SIO in reset
		m_cpuio_data[2] = uint8_t((m_cpuio_data[2] & ~0x02) | ((m_cpuio_data[1] & 0x01) << 1) | (m_cpuio_data[1] & 0x01));
		if (!(data & 0x1))
		{
			m_cpuio_data[3] &= ~0x1;
			reset_sio();
		}
		break;
	default: break;
	}
}

// ---- the A/D converter (analog_port_r, analog_port_w; init_sf2049: m_a2d_shift 4; CART Fury: 0) ------------------------------------------

uint32_t SeattleVegas::analog_port_r()
{
	m_sio_irq_state &= ~0x02;
	if (m_sio_irq_enable & 0x02) update_sio_irqs();
	return uint32_t(b.m_pending_analog_read) << (b.denver() ? 4 << 1 : 0);
}

void SeattleVegas::analog_port_w(uint32_t data)
{
	const int index = (data >> (b.denver() ? 4 : 0)) & 0x7, wheel = b.denver() ? 7 : 0;
	const uint8_t cur = b.inputs.analog[index];
	// the wheel's calibration at power-up: while the motor pushes, the reading moves with it (the wheel's port has
	// 0x10 .. 0xf0, the others the whole byte)
	if (!b.m_wheel_calibrated && (b.m_wheel_force > 20 || b.m_wheel_force < -20))
	{
		if (b.m_wheel_force > 0 && b.m_wheel_offset < 128) b.m_wheel_offset++;
		else if (b.m_wheel_offset > -128) b.m_wheel_offset--;
		const int lo = index == wheel ? 0x10 : 0x00, hi = index == wheel ? 0xf0 : 0xff;
		b.m_pending_analog_read = uint8_t(std::clamp(int(cur) + b.m_wheel_offset, lo, hi));
	}
	else
		b.m_pending_analog_read = cur;
	// a button of the SYSTEM port ends it
	if (!b.m_wheel_calibrated && (uint16_t(~b.inputs.system) & 0xffff)) b.m_wheel_calibrated = true;
	if (m_sio_irq_enable & 0x02)
	{
		m_sio_irq_state |= 0x02;
		update_sio_irqs();
	}
}

// ---- the wheel board on the I/O ASIC's auxiliary output (wheel_board_w, keypad_r) ------------------------------------------

void SeattleVegas::wheel_board_w(uint32_t data)
{
	const bool chip_select = (data >> 11) & 1, latch_clk = (data >> 10) & 1;
	const uint8_t op = (data >> 8) & 0x3, arg = data & 0xff;
	if (!chip_select || !latch_clk) return;
	switch (op)
	{
	case 0x0:   // the wheel motor: the angle it drives to, a signed byte
		b.outputs.wheel_motor = arg;
		b.m_wheel_force = int8_t(~arg);
		b.outputs.motor_writes++;
		break;
	case 0x1:   // lamps 0-7, lamp 8 ("leader") in bit 12
		b.outputs.lamps = uint16_t(arg | (((data >> 12) & 1) << 8));
		break;
	case 0x2:
		m_keypad_select = arg;
		break;
	default: break;
	}
}

uint32_t SeattleVegas::in1() const
{
	// (CART Fury: views 1 to 3 and the boost in bits 4-7, no keypad; the gears as below)
	if (!b.denver())
	{
		const int gear = std::clamp(b.inputs.gear, 0, 4);
		return (b.inputs.in1 & 0xf0ffu) | (gear ? 0x0100u << (gear - 1) : 0u);
	}
	// keypad_r: the first row whose select line is low gives its three keys
	int row = 0;
	while (row < 4 && (m_keypad_select & (1 << row))) row++;
	const uint32_t keys = row <= 3 ? (uint32_t(b.inputs.keypad) >> (row * 3)) & 0x7 : 0x7;
	// the shifter (hshift_helper_device::gears_r): one of bits 8-11 for gears 1-4, active high
	const int gear = std::clamp(b.inputs.gear, 0, 4);
	return (b.inputs.in1 & 0xf08fu) | (keys << 4) | (gear ? 0x0100u << (gear - 1) : 0u);
}

// ---- the timekeeper (timekeeper_device, M48T37) ----------------------------------------------------------------------------

uint8_t *SeattleVegas::tk_data() { return reinterpret_cast<uint8_t *>(b.m_cmos.data()); }

void SeattleVegas::tk_counters_to_ram()
{
	uint8_t *d = tk_data();
	d[TK_CONTROL] = m_tk_control; d[TK_SECONDS] = m_tk_seconds; d[TK_MINUTES] = m_tk_minutes; d[TK_HOURS] = m_tk_hours;
	d[TK_DAY] = m_tk_day; d[TK_DATE] = m_tk_date; d[TK_MONTH] = m_tk_month; d[TK_YEAR] = m_tk_year; d[TK_CENTURY] = m_tk_century;
}

void SeattleVegas::tk_counters_from_ram()
{
	const uint8_t *d = tk_data();
	m_tk_control = d[TK_CONTROL]; m_tk_seconds = d[TK_SECONDS]; m_tk_minutes = d[TK_MINUTES]; m_tk_hours = d[TK_HOURS];
	m_tk_day = d[TK_DAY]; m_tk_date = d[TK_DATE]; m_tk_month = d[TK_MONTH]; m_tk_year = d[TK_YEAR]; m_tk_century = d[TK_CENTURY];
}

void SeattleVegas::clock_to_ram()
{
	if (!m_tk_set)
	{
		// rtc_clock_updated: the host's time at the start (tests: a fixed one, the PIC's)
		struct tm t;
		if (b.fixed_clock && !b.fixed_time)
		{
			std::memset(&t, 0, sizeof(t));
			t.tm_year = 100; t.tm_mon = 0; t.tm_mday = 1; t.tm_wday = 6; t.tm_hour = 12;
			// (the Special Edition of 2003 takes a clock before its own time for one that was never set, and waits a minute
			// on its calibration screen: "INVALID CLOCK SETTING")
			if (b.is_se()) { t.tm_year = 104; t.tm_wday = 4; }
		}
		else
		{
			const time_t now = b.fixed_time ? time_t(b.fixed_time) : std::time(nullptr);
#if defined(_WIN32)
			localtime_s(&t, &now);
#else
			localtime_r(&now, &t);
#endif
		}
		m_tk_seconds = make_bcd(t.tm_sec); m_tk_minutes = make_bcd(t.tm_min); m_tk_hours = make_bcd(t.tm_hour);
		m_tk_day = make_bcd(t.tm_wday + 1); m_tk_date = make_bcd(t.tm_mday); m_tk_month = make_bcd(t.tm_mon + 1);
		m_tk_year = make_bcd((t.tm_year + 1900) % 100); m_tk_century = make_bcd((t.tm_year + 1900) / 100);
		m_tk_set = true;
	}
	tk_counters_to_ram();
}

void SeattleVegas::tk_tick()   // (timer_tick)
{
	if ((m_tk_seconds & SECONDS_ST) != 0 || (m_tk_control & CONTROL_W) != 0) return;
	int carry = inc_bcd(&m_tk_seconds, 0x7f, 0x00, 0x59);
	if (carry) carry = inc_bcd(&m_tk_minutes, 0x7f, 0x00, 0x59);
	if (carry) carry = inc_bcd(&m_tk_hours, 0x3f, 0x00, 0x23);
	if (carry)
	{
		static const uint8_t daysinmonth[] = { 0x31, 0x28, 0x31, 0x30, 0x31, 0x30, 0x31, 0x31, 0x30, 0x31, 0x30, 0x31 };
		inc_bcd(&m_tk_day, 0x07, 0x01, 0x07);
		const int month = from_bcd(m_tk_month), year = from_bcd(m_tk_year);
		const uint8_t maxdays = (month == 2 && (year % 4) == 0) ? 0x29 : (month >= 1 && month <= 12) ? daysinmonth[month - 1] : 0x31;
		carry = inc_bcd(&m_tk_date, 0x3f, 0x01, maxdays);
	}
	if (carry) carry = inc_bcd(&m_tk_month, 0x1f, 0x01, 0x12);
	if (carry) carry = inc_bcd(&m_tk_year, 0xff, 0x00, 0x99);
	if (carry) inc_bcd(&m_tk_century, 0xff, 0x00, 0x99);
	if ((m_tk_control & CONTROL_R) == 0) tk_counters_to_ram();
}

void SeattleVegas::tk_watchdog()   // (watchdog_callback)
{
	uint8_t *d = tk_data();
	d[TK_FLAGS] |= FLAGS_WDF;
	if (d[TK_WATCHDOG] & 0x80)
	{
		// its reset line: vegas_state::watchdog_reset, MAME's schedule_soft_reset
		d[TK_WATCHDOG] = 0;
		b.m_reset_wanted = true;
	}
	else if (!(m_sio_irq_state & 0x01))   // (watchdog_irq)
	{
		m_sio_irq_state |= 0x01;
		update_sio_irqs();
	}
}

void SeattleVegas::tk_write(uint32_t offset, uint8_t data)
{
	if (offset == TK_CONTROL)
	{
		if ((m_tk_control & CONTROL_W) != 0 && (data & CONTROL_W) == 0) tk_counters_from_ram();
		if ((m_tk_control & CONTROL_R) != 0 && (data & CONTROL_W) == 0) tk_counters_to_ram();
		m_tk_control = data;
	}
	else if (offset == TK_WATCHDOG)
	{
		if ((data & 0x7f) == 0)
			m_tk_watchdog_timer->adjust(attotime::never);
		else
		{
			// bits 0-1 the resolution (1/16 s, 1/4 s, 1 s, 4 s), bits 2-6 how many of them
			m_tk_watchdog_delay = attotime::from_usec(62500 << (2 * (data & 0x3))) * uint32_t((data >> 2) & 0x1f);
			m_tk_watchdog_timer->adjust(m_tk_watchdog_delay);
		}
	}
	tk_data()[offset] = data;
}

uint8_t SeattleVegas::tk_read(uint32_t offset)
{
	const uint8_t result = tk_data()[offset];
	if (offset == TK_FLAGS)
	{
		// reading the flags takes the watchdog's flag and its interrupt away
		tk_data()[TK_FLAGS] &= ~FLAGS_WDF;
		if (m_sio_irq_state & 0x01)
		{
			m_sio_irq_state &= ~0x01;
			update_sio_irqs();
		}
	}
	return result;
}

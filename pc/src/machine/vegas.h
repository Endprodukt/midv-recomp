// Atari / Midway Vegas board in its Denver form (San Francisco Rush 2049, 1999): QED RM7000 at 250 MHz, NEC VRC5074
// "Nile 4" system controller (PCI host, SDRAM, chip selects, timers, a serial port), 32 MB of RAM, CMD PCI0646 IDE
// controller with the game's hard disk, 3dfx Voodoo 3 (16 MB), the SIO board (interrupt and reset registers, analog
// inputs, an M48T37 timekeeper RAM for the settings, two more serial ports), Midway's I/O ASIC with the security PIC and
// the wheel board on its auxiliary output, an SMC91C94 Ethernet chip, the Denver sound board (an ADSP-2181, audio/dcs2.h).
// Behaviour follows MAME's vegas.cpp, vrc5074.cpp, timekpr.cpp, ins8250.cpp and diserial.cpp (BSD-3-Clause,
// copyright-holders: Aaron Giles, Ted Green, and those devices' authors); a standalone re-implementation for the PC port.
//
// The board is a form of the Seattle class (seattle.h): the I/O ASIC, the PIC, the Ethernet chip with the link between
// cabinets, the disk and all the PC version's parts are that class's; this is what the Denver has in place of the
// GT-64010 and the widget board.
#pragma once

#include <cstdint>
#include <functional>

#include "../emu/mame_sched.h"

class Seattle;

// NS16550 (MAME's ns16550_device) with nothing on its lines: what the program sends leaves in the time its bits take,
// nothing comes in
struct VegasUart
{
	void start(msched::scheduler &s, uint32_t clock);
	void reset();
	uint8_t read(int offset);
	void write(int offset, uint8_t data);
	std::function<void(int)> irq_cb;

private:
	void update_interrupt();
	void trigger_int(int flag) { m_int_pending |= flag; update_interrupt(); }
	void clear_int(int flag) { m_int_pending &= ~flag; update_interrupt(); }
	void set_divisor(uint16_t dl);
	void set_fcr(uint8_t data);
	void update_msr();
	void tra_complete();
	void tra_edge();
	void transmit_register_setup();

	uint32_t m_clock = 0;
	msched::timer *m_tra_clock = nullptr;
	msched::attotime m_tra_rate = msched::attotime::never;   // (half a bit)
	bool m_tra_clock_state = false, m_tra_empty = true;
	int m_tra_bit_count = 0, m_tra_sent = 0;
	int m_frame_bits = 0;                 // start, data, parity and stop bits of a byte (0 until the line control is written)
	uint8_t m_thr = 0, m_rbr = 0, m_ier = 0, m_iir = 1, m_fcr = 0, m_lcr = 0, m_mcr = 0, m_lsr = 0x60, m_msr = 0, m_scr = 0;
	uint16_t m_dl = 0;
	int m_int_pending = 0;
	uint8_t m_tfifo[16] = {};
	int m_thead = 0, m_ttail = 0;
};

struct SeattleVegas
{
	explicit SeattleVegas(Seattle &board);
	void reset();           // vrc5074_device::device_reset, the timekeeper's and the serial ports'
	void machine_reset();   // vegas_state::machine_reset
	void map_cpu_space();
	uint32_t bus_read(uint32_t pa, uint32_t mask);
	void bus_write(uint32_t pa, uint32_t data, uint32_t mask);
	// the PCI bus's memory space, for the disk's bus master DMA
	uint32_t pci_mem_read(uint32_t addr, uint32_t mask);
	void pci_mem_write(uint32_t addr, uint32_t data, uint32_t mask);
	void pci_intr(int index, int state);          // INTA# .. INTE# (0..4); the disk's is 3
	void vblank_assert(int state);
	void ioasic_irq(int state);
	void ethernet_interrupt(int state);
	void wheel_board_w(uint32_t data);            // the I/O ASIC's auxiliary output
	uint32_t in1() const;                         // the I/O ASIC's third port: buttons, the keypad's row, the gear
	void clock_to_ram();                          // the timekeeper's clock into its memory (after the save was loaded)

private:
	Seattle &b;

	// ---- VRC5074 ----
	uint32_t m_regs[0x200 / 4] = {};
	uint16_t m_nile_irq_state = 0;
	uint8_t m_irq_pins = 0;
	int m_uart_irq = 0;
	uint32_t m_sdram_addr[2] = {};
	uint32_t m_pci_mask[2] = {}, m_pci_laddr[2] = {}, m_pci_type[2] = {};
	uint32_t m_config_address = 0;
	msched::timer *m_timer[4] = {};
	double m_timer_period[4] = {};
	struct Window { uint32_t lo = 1, hi = 0; bool contains(uint32_t a) const { return a >= lo && a <= hi; } };
	Window m_win_ram, m_win_cs[7], m_win_pci[2];   // (CS2 .. CS8)
	// (the Voodoo 3's frame buffer region as the CPU sees it, bus_write's short way to it: fast_lfb_update)
	uint32_t m_fast_lfb_lo = 0, m_fast_lfb_size = 0;
	void fast_lfb_update();
	uint32_t reg_r(uint32_t offset);
	void reg_w(uint32_t offset, uint32_t data, uint32_t mask);
	void setup_pci_space();
	void update_nile_irqs();
	void timer_cb(int which);
	uint32_t pci_window_r(int index, uint32_t offset, uint32_t mask);
	void pci_window_w(int index, uint32_t offset, uint32_t data, uint32_t mask);

	// ---- PCI: 00.0 the Nile itself, 03.0 the Voodoo 3, 05.0 the IDE controller ----
	struct PciFunc { uint16_t command = 0, command_mask = 0x01bf; uint8_t intr_line = 0xff, intr_pin = 0; };
	PciFunc m_nile_pci, m_vd_pci;
	uint32_t m_vd_bar[3] = { 0xf8000000, 0xf8000008, 0xfffffff0 };   // core registers, frame buffer, I/O
	uint32_t m_vd_pcictrl[8] = {};
	uint32_t pci_io_read(uint32_t addr, uint32_t mask);
	void pci_io_write(uint32_t addr, uint32_t data, uint32_t mask);
	uint32_t config_read(uint32_t addr, uint32_t mask);
	void config_write(uint32_t addr, uint32_t data, uint32_t mask);
	uint32_t nile_config_read(int reg);
	void nile_config_write(int reg, uint32_t data, uint32_t mask);

	// ---- the chip selects (vegas_cs2_map .. vegas_cs8_map): false where the board has nothing ----
	bool cs_read(int cs, uint32_t off, uint32_t mask, uint32_t &v);
	bool cs_write(int cs, uint32_t off, uint32_t data, uint32_t mask);
	uint8_t sio_r(uint32_t offset);
	void sio_w(uint32_t offset, uint8_t data);
	void reset_sio();
	void update_sio_irqs();
	void cpu_io_w(uint32_t offset, uint8_t data);
	uint32_t analog_port_r();
	void analog_port_w(uint32_t data);
	uint8_t m_sio_irq_enable = 0, m_sio_irq_state = 0, m_sio_reset_ctrl = 0, m_sio_led_state = 0;
	uint8_t m_cpuio_data[4] = {};
	int m_duart_irq_state = 0, m_duart_irq[2] = {};
	uint8_t m_keypad_select = 0;
	uint8_t m_cmos_unlocked = 0;

	// ---- M48T37 (timekeeper_device): its 0x8000 bytes are the board's m_cmos ----
	uint8_t *tk_data();
	uint8_t tk_read(uint32_t offset);
	void tk_write(uint32_t offset, uint8_t data);
	void tk_tick();
	void tk_watchdog();
	void tk_counters_to_ram();
	void tk_counters_from_ram();
	uint8_t m_tk_control = 0, m_tk_seconds = 0, m_tk_minutes = 0, m_tk_hours = 0, m_tk_day = 0, m_tk_date = 0, m_tk_month = 0;
	uint8_t m_tk_year = 0, m_tk_century = 0;
	bool m_tk_set = false;
	msched::timer *m_tk_timer = nullptr, *m_tk_watchdog_timer = nullptr;
	msched::attotime m_tk_watchdog_delay;

	VegasUart m_uart, m_uart1, m_uart2;   // the Nile's (ttyS00), the SIO's TL16C552 (ttyS01, ttyS02)
};

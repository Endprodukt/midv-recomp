// Atari's CAGE sound board as San Francisco Rush carries it on its main board: a TMS320C31 at 33.8688 MHz with 64K words
// of RAM, a boot ROM, 16 MB of sound ROM and four channels to the amplifiers. Behaviour follows MAME's shared/cage.cpp
// (atari_cage_seattle_device; BSD-3-Clause, copyright-holders: Aaron Giles); a standalone re-implementation for the PC port.
//
// The C31 starts in its "microcomputer" mode: a boot loader inside the chip reads the program from the boot ROM. That
// loader is done here in C++ (boot_loader), so no image of the chip's internal ROM is needed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "../cpu/tms320c3x/tms320c3x.h"
#include "../emu/mame_sched.h"
#include "../emu/side_clock.h"

class Cage
{
public:
	static constexpr uint32_t CPU_CLOCK = 33868800;
	static constexpr int IRQ_DATA_READY = 1, IRQ_BUFFER_EMPTY = 2;   // (the reasons on_irq gives)

	// boot: the boot ROM's bytes (0x80000), sound: the sound ROMs as 32-bit words (0x400000 of them); both stay the
	// caller's. speedup: the RAM word the program writes in its idle loop (MAME's set_speedup)
	Cage(const uint8_t *boot, size_t boot_bytes, const uint32_t *sound, size_t sound_words, uint32_t speedup);

	// adds the C31 to the scheduler (after the main CPU) and makes its timers; once, before the first reset
	// (side: sched is a schedule of the board's own beside the machine's, emu/side_clock.h)
	void attach(msched::scheduler &sched, SideClock *side = nullptr);

	// the main board's side (through the I/O ASIC)
	uint16_t main_r();
	void main_w(uint16_t data);
	uint16_t control_r();
	void control_w(uint16_t data);

	std::function<void(int reason)> on_irq;
	// what the program sends to its serial port, one call per DMA block: stereo (the cabinet's front and rear speaker of
	// each side together), and the four channels as the board has them: 0 front right, 1 rear left, 2 front left, 3 rear right
	std::function<void(const int16_t *stereo, int frames, double rate)> on_audio;
	std::function<void(const int16_t *quad, int frames, double rate)> on_audio4;

	tms320c3x_device &cpu() { return *m_cpu; }
	const tms320c3x_device &cpu() const { return *m_cpu; }
	const uint32_t *ram() const { return m_ram.data(); }
	double sample_rate() const { return m_rate; }

	// counts, for the tests
	uint64_t stat_commands = 0, stat_replies = 0, stat_dma_blocks = 0, stat_boots = 0;
	bool trace = false;
	// (tests) the chip's own boot loader, 0x1000 words of MAME's c31boot.bin, in place of boot_loader(): to compare them
	void set_internal_rom(const uint32_t *words);

private:
	static uint32_t read_thunk(void *ctx, offs_t a) { return static_cast<Cage *>(ctx)->bus_r(a & 0xffffff); }
	static void write_thunk(void *ctx, offs_t a, uint32_t d) { static_cast<Cage *>(ctx)->bus_w(a & 0xffffff, d); }
	uint32_t bus_r(uint32_t a);
	void bus_w(uint32_t a, uint32_t d);
	void run(int cycles);
	void boot_loader();
	uint32_t io_r(uint32_t off) const;
	void io_w(uint32_t off, uint32_t data);
	void dma_tick(int32_t param);
	void timer_tick(int which);
	void update_dma();
	void update_timer(int which);
	void update_serial();
	void update_control_lines();
	void take_word(uint16_t data);

	std::unique_ptr<tms320c3x_device::bus_t> m_bus;
	std::unique_ptr<tms320c3x_device> m_cpu;
	msched::scheduler *m_sched = nullptr;
	msched::exec_device *m_exec = nullptr;
	SideClock *m_side = nullptr;
	msched::timer *m_dma_timer = nullptr, *m_timer[2] = {};
	const uint8_t *m_boot;
	size_t m_boot_bytes;
	uint32_t m_speedup;
	std::vector<uint32_t> m_ram;    // 64K words at 0
	std::vector<uint32_t> m_iram;   // the chip's 2K words at 0x809800 (kept as the whole page 0x809000)
	std::vector<uint32_t> m_irom;   // what the chip reads at 0..0xfff in this mode: its internal ROM
	bool m_real_rom = false, m_boot_due = false;

	uint32_t m_io[0x100] = {};
	uint16_t m_latch = 0, m_from_main = 0, m_control = 0;
	uint8_t m_to_cage_ready = 0, m_to_main_ready = 0;
	bool m_dma_enabled = false, m_dma_timer_enabled = false, m_timer_enabled[2] = {};
	msched::attotime m_h1, m_word_period;
	double m_rate = 0;
	std::vector<int16_t> m_quad, m_stereo;
};

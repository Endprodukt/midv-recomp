// Atari's CAGE sound board (San Francisco Rush). See cage.h; behaviour follows MAME's shared/cage.cpp (BSD-3-Clause,
// copyright-holders: Aaron Giles).
#include "cage.h"

#include <cstdio>
#include <cstring>

namespace {
constexpr int DAC_CHANNELS = 4;
// the C31's registers for reg() / set_reg(), and its internal interrupts' numbers
constexpr int REG_AR0 = 8, REG_AR1 = 9, REG_AR2 = 10, REG_SP = 20, REG_IOF = 24;
// the boot loader's cycles: once, per block, per word (boot_loader). Measured at the first word
// each game's sound program sends: the same cycle as with the chip's own ROM, both with their nine blocks
constexpr int kBootStart = 50, kBootBlock = 83, kBootWord = 16;
constexpr int LINE_IRQ0 = 0, LINE_IRQ1 = 1, LINE_TINT0 = 8, LINE_DINT0 = 10;
// the C31's peripheral registers (word offset from 0x808000)
enum : uint32_t {
	DMA_GLOBAL_CTL = 0x00, DMA_SOURCE_ADDR = 0x04, DMA_DEST_ADDR = 0x06, DMA_TRANSFER_COUNT = 0x08,
	TIMER0_GLOBAL_CTL = 0x20, TIMER0_COUNTER = 0x24, TIMER0_PERIOD = 0x28,
	TIMER1_GLOBAL_CTL = 0x30, TIMER1_COUNTER = 0x34, TIMER1_PERIOD = 0x38,
	SPORT_GLOBAL_CTL = 0x40, SPORT_TX_CTL = 0x42, SPORT_RX_CTL = 0x43, SPORT_TIMER_CTL = 0x44, SPORT_TIMER_PERIOD = 0x46,
	SPORT_DATA_TX = 0x48, BUS_CONTROL = 0x64,
};
// (attotime::as_hz, for times under a second)
double as_hz(const msched::attotime &t) { return t.is_never() ? 0.0 : t.seconds() == 0 ? 1e18 / double(t.attoseconds()) : 1.0 / t.as_double(); }
}

Cage::Cage(const uint8_t *boot, size_t boot_bytes, const uint32_t *sound, size_t sound_words, uint32_t speedup)
	: m_boot(boot), m_boot_bytes(boot_bytes), m_speedup(speedup), m_ram(0x10000, 0), m_iram(tms320c3x_device::PAGE_WORDS, 0),
	  m_irom(tms320c3x_device::PAGE_WORDS, 0)
{
	// what a program sees of the chip's internal ROM once it runs: the vectors, which point into the internal RAM
	m_irom[0] = 0x45;
	for (uint32_t i = 1; i < 0x40; i++) m_irom[i] = 0x809fc0 + i;

	using cpu = tms320c3x_device;
	m_bus = std::make_unique<cpu::bus_t>();
	m_bus->ctx = this;
	m_bus->slow_read = &Cage::read_thunk;
	m_bus->slow_write = &Cage::write_thunk;
	for (uint32_t p = 0; p < 0x10; p++) m_bus->rpage[p] = m_bus->wpage[p] = &m_ram[size_t(p) << cpu::PAGE_SHIFT];
	m_bus->rpage[0] = m_irom.data();   // (reads of the first page are the internal ROM's, writes the RAM's)
	m_bus->wpage[m_speedup >> cpu::PAGE_SHIFT] = nullptr;
	m_bus->rpage[0x809] = m_bus->wpage[0x809] = m_iram.data();
	for (uint32_t p = 0xc00; p < 0x1000 && (size_t(p - 0xc00 + 1) << cpu::PAGE_SHIFT) <= sound_words; p++)
		m_bus->rpage[p] = sound + (size_t(p - 0xc00) << cpu::PAGE_SHIFT);
	m_cpu = std::make_unique<cpu>(m_bus.get(), cpu::CHIP_TYPE_TMS320C31, 2);
	m_cpu->native_enabled = false;   // (the hand-written routines are the V-Unit games')
}

void Cage::set_internal_rom(const uint32_t *words)
{
	std::memcpy(m_irom.data(), words, m_irom.size() * 4);
	m_real_rom = true;
}

void Cage::attach(msched::scheduler &sched, SideClock *side)
{
	m_sched = &sched;
	m_side = side;
	m_exec = &sched.add_device(CPU_CLOCK, 2);
	m_exec->icountptr = m_cpu->icount_ptr();
	m_exec->run = [this](int cycles) { run(cycles); };
	m_exec->set_input = [this](int line, int state) { m_cpu->set_input(line, state); };
	m_exec->device_reset = [this]() { m_cpu->reset(); m_boot_due = !m_real_rom; stat_boots++; };
	m_h1 = msched::attotime::from_hz(CPU_CLOCK) * 2;
	m_dma_timer = sched.timer_alloc([this](int32_t p) { dma_tick(p); });
	for (msched::timer *&t : m_timer) t = sched.timer_alloc([this](int32_t which) { timer_tick(which); });
}

// ---- the C31's side ----------------------------------------------------------------------------------------------------

void Cage::run(int cycles)
{
	if (m_boot_due)
	{
		m_boot_due = false;
		boot_loader();
		cycles += *m_cpu->icount_ptr();   // (what the loader took, negative)
		if (cycles <= 0) { *m_cpu->icount_ptr() = cycles; return; }
	}
	m_cpu->run(cycles);
}

// What the loader in the chip's internal ROM does (TMS320C3x User's Guide, "Microcomputer/Boot Loader"): the interrupt
// line that is held says where the program lies (INT0 0x1000, INT1 0x400000, INT2 0xfff000). There a first word gives the
// memory's width (bit 5, 4, 3: 32, 16, 8 bits a read, the low part first), the second the bus control, then blocks -
// length, destination, words - until a length of 0; the program starts at the first block's destination. The cycles are
// those the interpreter counts for the loader's code (measured with the chip's own, set_internal_rom).
void Cage::boot_loader()
{
	int64_t cost = 0;
	const uint32_t lines = m_cpu->reg(23);   // (IF)
	const uint32_t base = (lines & 1) ? 0x001000 : (lines & 2) ? 0x400000 : 0xfff000;
	const uint32_t width = bus_r(base);
	const int reads = (width & 0x20) ? 1 : (width & 0x10) ? 2 : 4, shift = 32 / reads;
	uint32_t at = base + uint32_t(reads);
	const uint32_t mask = shift == 32 ? 0xffffffffu : (1u << shift) - 1;
	auto word = [&]() { uint32_t v = 0; for (int i = 0; i < reads; i++) v |= (bus_r(at++ & 0xffffff) & mask) << (i * shift); return v; };
	m_cpu->primary_bus_control_w(word());
	m_io[BUS_CONTROL] = m_cpu->primary_bus_control_r();
	uint32_t start = 0;
	bool first = true;
	for (int blocks = 0; blocks < 4096; blocks++)
	{
		const uint32_t n = word();
		if (n == 0) break;
		uint32_t to = word();
		if (first) { start = to; first = false; }
		if (trace) std::fprintf(stderr, "CAGE boot: %u words to %06X\n", n, to);
		for (uint32_t i = 0; i < n && i < 0x1000000; i++) bus_w((to++) & 0xffffff, word());
		cost += kBootBlock + int64_t(n) * kBootWord;
	}
	cost += kBootStart;
	m_cpu->set_reg(REG_AR0, 0x808000);
	m_cpu->set_reg(REG_AR1, at);
	m_cpu->set_reg(REG_AR2, start);
	m_cpu->set_reg(REG_SP, 0x809800);
	m_cpu->set_pc(start & 0xffffff);
	*m_cpu->icount_ptr() = -int(cost);
	m_cpu->refresh_hooks();   // (the program is in memory: the recompiled one is looked up anew)
	if (trace) std::fprintf(stderr, "CAGE boot: started at %06X, width %02X\n", start, width);
}

uint32_t Cage::bus_r(uint32_t a)
{
	if (a >= 0x400000 && a < 0x480000) return (a - 0x400000) < m_boot_bytes ? m_boot[a - 0x400000] : 0;   // (the ROM's 8 bits)
	if (a >= 0x808000 && a < 0x808100) return io_r(a & 0xff);
	const uint32_t *p = m_bus->rpage[a >> tms320c3x_device::PAGE_SHIFT];
	if (p) return p[a & (tms320c3x_device::PAGE_WORDS - 1)];
	switch (a)
	{
	case 0xa00000:   // the main board's word
		m_to_cage_ready = 0;
		update_control_lines();
		m_exec->set_input_line(LINE_IRQ0, msched::CLEAR);
		return m_from_main;
	case 0xa00003:
		return (m_to_cage_ready ? 0x80u : 0u) | (m_to_main_ready ? 0u : 0x40u);
	default: break;
	}
	if (trace) std::fprintf(stderr, "CAGE: unmapped read %06X (pc %06X)\n", a, m_cpu->pc());
	return 0;
}

void Cage::bus_w(uint32_t a, uint32_t d)
{
	if (a < 0x10000)
	{
		if (a == m_speedup) m_exec->eat_cycles(100);
		m_ram[a] = d;
		return;
	}
	if (a >= 0x808000 && a < 0x808100) { io_w(a & 0xff, d); return; }
	if (uint32_t *p = m_bus->wpage[a >> tms320c3x_device::PAGE_SHIFT]) { p[a & (tms320c3x_device::PAGE_WORDS - 1)] = d; return; }
	switch (a)
	{
	case 0x200000: return;
	case 0xa00000: return;   // (cage_from_main_ack_w)
	case 0xa00001:           // a word for the main board
		if (trace) std::fprintf(stderr, "CAGE> %04X t=%.9f\n", d & 0xffff, m_exec->local_time().as_double());
		m_latch = uint16_t(d);
		m_to_main_ready = 1;
		stat_replies++;
		update_control_lines();
		return;
	default: break;
	}
	if (trace) std::fprintf(stderr, "CAGE: unmapped write %06X = %08X (pc %06X)\n", a, d, m_cpu->pc());
}

// ---- the chip's DMA, timers and serial port ------------------------------------------------------------------------------

uint32_t Cage::io_r(uint32_t off) const
{
	uint16_t r = uint16_t(m_io[off]);   // (16 bits, as MAME's)
	if (off == DMA_GLOBAL_CTL) r = uint16_t((r & ~0xc) | (m_dma_enabled ? 0xc : 0x0));
	return r;
}

void Cage::io_w(uint32_t off, uint32_t data)
{
	m_io[off] = data;
	switch (off)
	{
	case DMA_GLOBAL_CTL: case DMA_SOURCE_ADDR: case DMA_DEST_ADDR: case DMA_TRANSFER_COUNT: update_dma(); break;
	case TIMER0_GLOBAL_CTL: case TIMER0_COUNTER: case TIMER0_PERIOD: update_timer(0); break;
	case TIMER1_GLOBAL_CTL: case TIMER1_COUNTER: case TIMER1_PERIOD: update_timer(1); break;
	case SPORT_DATA_TX:
		if (int(as_hz(m_word_period)) == 22050 * 4 && (m_io[SPORT_RX_CTL] & 0xff) == 0x62) m_io[SPORT_RX_CTL] ^= 0x800;
		break;
	case SPORT_GLOBAL_CTL: case SPORT_TIMER_CTL: case SPORT_TIMER_PERIOD: update_serial(); break;
	default: break;
	}
}

void Cage::dma_tick(int32_t param)
{
	if (!m_dma_enabled)
	{
		if (m_dma_timer_enabled) { m_dma_timer->adjust(msched::attotime::never); m_dma_timer_enabled = false; }
		return;
	}
	m_io[DMA_TRANSFER_COUNT] = 0;
	m_io[DMA_SOURCE_ADDR] = uint32_t(param);
	m_exec->set_input_line(LINE_DINT0, msched::ASSERT);
	m_dma_enabled = false;
}

void Cage::update_dma()
{
	const bool on = (m_io[DMA_GLOBAL_CTL] & 3) == 3 && m_io[DMA_TRANSFER_COUNT] != 0;
	if (on && !m_dma_enabled)
	{
		// the whole block at once, the interrupt after its time on the serial port
		uint32_t addr = m_io[DMA_SOURCE_ADDR];
		const uint32_t inc = (m_io[DMA_GLOBAL_CTL] >> 4) & 1, count = m_io[DMA_TRANSFER_COUNT];
		m_quad.clear();
		for (uint32_t i = 0; i < count && i < 0x100000; i++, addr += inc) m_quad.push_back(int16_t(bus_r(addr & 0xffffff)));
		stat_dma_blocks++;
		const int frames = int(m_quad.size() / DAC_CHANNELS);
		if (frames > 0 && m_rate > 0)
		{
			if (on_audio4) on_audio4(m_quad.data(), frames, m_rate);
			if (on_audio)
			{
				// (front and rear of a side at half each: the sum cannot clip)
				m_stereo.resize(size_t(frames) * 2);
				for (int i = 0; i < frames; i++)
				{
					const int16_t *s = &m_quad[size_t(i) * DAC_CHANNELS];
					m_stereo[size_t(i) * 2] = int16_t((int(s[2]) + int(s[1])) / 2);
					m_stereo[size_t(i) * 2 + 1] = int16_t((int(s[0]) + int(s[3])) / 2);
				}
				on_audio(m_stereo.data(), frames, m_rate);
			}
		}
		if (!m_dma_timer_enabled)
		{
			const msched::attotime period = m_word_period * count;
			m_dma_timer->adjust(period, int32_t(addr), period);
			m_dma_timer_enabled = true;
		}
	}
	else if (!on && m_dma_enabled)
	{
		m_dma_timer->reset();
		m_dma_timer_enabled = false;
	}
	m_dma_enabled = on;
}

void Cage::timer_tick(int which)
{
	m_exec->set_input_line(LINE_TINT0 + which, msched::ASSERT);
	m_timer_enabled[which] = false;
	update_timer(which);
}

void Cage::update_timer(int which)
{
	const uint32_t base = 0x10u * uint32_t(which);
	const bool on = (m_io[base + TIMER0_GLOBAL_CTL] & 0xc0) == 0xc0;
	if (on && !m_timer_enabled[which]) m_timer[which]->adjust(m_h1 * (2 * m_io[base + TIMER0_PERIOD]), which);
	else if (!on && m_timer_enabled[which]) m_timer[which]->adjust(msched::attotime::never, which);
	m_timer_enabled[which] = on;
}

void Cage::update_serial()
{
	msched::attotime clock = m_h1 * 2;
	const bool clock_mode = (m_io[SPORT_GLOBAL_CTL] & 4) != 0;
	if (clock_mode) clock *= 2;
	const uint32_t period = m_io[SPORT_TIMER_PERIOD] & 0xffff;
	const msched::attotime bit = period ? clock * period : clock_mode ? clock : msched::attotime::never;
	m_word_period = bit.is_never() ? msched::attotime::never : bit * (8 * (((m_io[SPORT_GLOBAL_CTL] >> 18) & 3) + 1));
	const double freq = double(uint32_t(as_hz(m_word_period) / DAC_CHANNELS));
	if (freq > 0 && freq < 100000) m_rate = freq;
}

// ---- the main board's side -----------------------------------------------------------------------------------------------

void Cage::update_control_lines()
{
	int reason = 0;
	if ((m_control & 3) == 3 && !m_to_cage_ready) reason |= IRQ_BUFFER_EMPTY;
	if ((m_control & 2) && m_to_main_ready) reason |= IRQ_DATA_READY;
	if (on_irq) on_irq(reason);
	// the C31's flag pins
	uint32_t iof = m_cpu->reg(REG_IOF) & ~0x88u;
	if (m_to_cage_ready) iof |= 0x08;
	if (m_to_main_ready) iof |= 0x80;
	m_cpu->set_reg(REG_IOF, iof);
}

uint16_t Cage::main_r()
{
	if (m_side) m_side->sync();
	m_to_main_ready = 0;
	update_control_lines();
	return m_latch;
}

void Cage::main_w(uint16_t data)
{
	if (trace) std::fprintf(stderr, "CAGE< %04X t=%.6f\n", data, m_sched->time().as_double());
	stat_commands++;
	if (m_side)
	{
		m_side->sync();
		take_word(data);
		// (its interrupt for the word taken comes in time: looked for every 20 us until then)
		m_side->follow(msched::attotime::from_usec(20), [this]() { return m_to_cage_ready != 0; }, false);
		return;
	}
	m_sched->synchronize([this](int32_t d) { take_word(uint16_t(d)); }, data);
}

void Cage::take_word(uint16_t data)
{
	m_from_main = data;
	m_to_cage_ready = 1;
	update_control_lines();
	m_exec->set_input_line(LINE_IRQ0, msched::ASSERT);
}

uint16_t Cage::control_r()
{
	if (m_side) m_side->sync();
	return uint16_t((m_to_cage_ready ? 2 : 0) | (m_to_main_ready ? 1 : 0));
}

void Cage::control_w(uint16_t data)
{
	if (m_side) m_side->sync();
	m_control = data;
	if (!(m_control & 3))
	{
		// (IRQ0 first: a word of the main board that still waited at the reset stayed latched through it, and the loader took
		// that line for "the program lies at 0x1000" - a crash on Return to attract out of a race, 25 December 2026)
		m_exec->set_input_line(LINE_IRQ0, msched::CLEAR);
		m_exec->set_input_line(msched::LINE_RESET, msched::ASSERT);
		m_exec->set_input_line(LINE_IRQ1, msched::ASSERT);
		m_dma_enabled = m_dma_timer_enabled = false;
		m_dma_timer->reset();
		m_timer_enabled[0] = m_timer_enabled[1] = false;
		m_timer[0]->reset();
		m_timer[1]->reset();
		std::memset(m_io, 0, 0x60 * 4);
		m_to_cage_ready = m_to_main_ready = 0;
	}
	else
	{
		m_exec->set_input_line(msched::LINE_RESET, msched::CLEAR);
		m_exec->set_input_line(LINE_IRQ1, msched::CLEAR);
	}
	update_control_lines();
}

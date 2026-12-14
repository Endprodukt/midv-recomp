// War Gods (Midway, 1996) on the V-Unit's later board, MAME's "midvplus" (midvunit.cpp, BSD-3-Clause, copyright-holders:
// Aaron Giles): the CPU, the video DMA and the drawing hardware of the racing games, with
//   - a boot ROM (u41) instead of the program ROMs; the game itself is on an IDE hard disk the boot ROM loads,
//   - Midway's I/O ASIC (MAME's midwayic.cpp) for the inputs, the sound board's ports and the security PIC,
//   - the palette at 0x9c0000 (the racing boards' NVRAM; the PIC holds the settings here), RAM at 0xc00000 (their image ROMs),
//   - DCS2 sound (an ADSP-2115 with 2 MB of DRAM, the samples on the hard disk).
// The rest of MidVUnit (video, DMA, the scanline interrupt, the timers) is shared with the racing games.
#include "midvunit.h"
#include "ata_disk.h"
#include "../audio/dcs2.h"
#include "rom_patches.h"
#include "telemetry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../../third_party/miniz/miniz.h"
#include "libchdr/chd.h"

namespace {

constexpr double VIDEO_PIXCLK = 33333333.0 / 2.0;   // (as midvunit.cpp)

// the I/O ASIC's registers (midwayic.cpp); War Gods uses shuffle map 0, the identity
enum
{
	IOASIC_PORT0, IOASIC_PORT1, IOASIC_PORT2, IOASIC_PORT3, IOASIC_UARTCONTROL, IOASIC_UARTOUT, IOASIC_UARTIN, IOASIC_COIN,
	IOASIC_SOUNDCTL, IOASIC_SOUNDOUT, IOASIC_SOUNDSTAT, IOASIC_SOUNDIN, IOASIC_PICOUT, IOASIC_PICIN, IOASIC_INTSTAT, IOASIC_INTCTL
};

// The three sets (MAME): the disk each one has, and its date as the game reports it; the disk's SHA1 (MAME's DISK_IMAGE,
// the SHA1 a CHD's header holds).
struct WarGodsSet { const char *version, *disk, *disk_sha1; };
const WarGodsSet kSets[] = {
	{"wargods", "wargods_11-07-1996", "7585bc65b1038589cb59d3e7c56e08ca9d7015b8"},              // dual resolution
	{"wargods-1996-08-15", "wargods_08-15-1996", "5dee00be40c315fbb1d6e3994dae8e498ab87fb2"},   // medium resolution only
	{"wargods-1995-12-11", "wargods_12-11-1995", "141063f95867fdcc4b15c844e510696604a70c6a"},   // medium resolution only
};
// u41.rom (the boot ROM) and u2.rom (the sound board's): the same in all three sets (MAME)
constexpr uint32_t kU41Crc = 0x398c54cc, kU2Crc = 0xbec7d3ae;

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

} // namespace

std::string MidVUnit::wargods_check_copy(const std::string &zip_path, const std::string &version, const std::string &disk, bool &disk_wrong)
{
	disk_wrong = false;
	const WarGodsSet *set = nullptr;
	for (const WarGodsSet &s : kSets) if (version == s.version) set = &s;
	if (!set) return "unknown version '" + version + "'";
	mz_zip_archive z{};
	if (!mz_zip_reader_init_file(&z, zip_path.c_str(), 0)) return "That file is not a zip that can be read.";
	std::vector<uint8_t> boot, snd;
	const bool have = zip_entry(z, "u41.rom", boot) && zip_entry(z, "u2.rom", snd);
	mz_zip_reader_end(&z);
	if (!have) return "u41.rom or u2.rom is not in this zip: it is not MAME's wargods set.";
	if (uint32_t(mz_crc32(MZ_CRC32_INIT, boot.data(), boot.size())) != kU41Crc || boot.size() != 0x20000)
		return "u41.rom in this zip is not MAME's (CRC 398c54cc): the file is damaged or from another set.";
	if (uint32_t(mz_crc32(MZ_CRC32_INIT, snd.data(), snd.size())) != kU2Crc || snd.size() != 0x8000)
		return "u2.rom in this zip is not MAME's (CRC bec7d3ae): the file is damaged or from another set.";

	disk_wrong = true;
	const size_t slash = zip_path.find_last_of("/\\");
	const std::string dir = slash == std::string::npos ? "" : zip_path.substr(0, slash + 1);
	std::string path = disk;
	if (path.empty())
		for (const std::string &p : {dir + "wargods/" + set->disk + ".chd", dir + set->disk + ".chd"})
			if (FILE *f = std::fopen(p.c_str(), "rb")) { std::fclose(f); path = p; break; }
	if (path.empty())
		return std::string("The hard disk image ") + set->disk + ".chd is not in the folder wargods beside wargods.zip, where MAME keeps it. Choose it here.";
	chd_file *chd = nullptr;
	if (chd_open(path.c_str(), CHD_OPEN_READ, nullptr, &chd) != CHDERR_NONE) return "That file is not a CHD that can be read.";
	char sha1[41];
	const chd_header *h = chd_get_header(chd);
	for (int i = 0; i < 20; i++) std::snprintf(sha1 + i * 2, 3, "%02x", h->sha1[i]);
	chd_close(chd);
	if (std::strcmp(sha1, set->disk_sha1) == 0) { disk_wrong = false; return {}; }
	for (const WarGodsSet &s : kSets)
		if (std::strcmp(sha1, s.disk_sha1) == 0)
			return std::string("That is the disk ") + s.disk + ".chd, of another revision. This one needs " + set->disk + ".chd.";
	return std::string("That disk is not MAME's ") + set->disk + ".chd (SHA1 " + sha1 + "): it is damaged or another dump.";
}

bool MidVUnit::load_wargods(const std::string &zip_path, const std::string &version, std::string &err)
{
	const WarGodsSet *set = nullptr;
	for (const WarGodsSet &s : kSets) if (version == s.version) set = &s;
	if (!set) { err = "unknown version '" + version + "'"; return false; }

	mz_zip_archive z{};
	if (!mz_zip_reader_init_file(&z, zip_path.c_str(), 0)) { err = "cannot open ROM zip: " + zip_path; return false; }
	std::vector<uint8_t> boot, snd;
	const bool ok = zip_entry(z, "u41.rom", boot) && zip_entry(z, "u2.rom", snd);
	mz_zip_reader_end(&z);
	if (!ok) { err = "u41.rom or u2.rom missing in " + zip_path; return false; }
	if (boot.size() != 0x20000 || snd.size() != 0x8000) { err = "u41.rom or u2.rom has the wrong size"; return false; }

	// The disk: the one named (wargods_disk), or where MAME keeps it (a folder named after the set beside the zip), or beside
	// the zip itself.
	const size_t slash = zip_path.find_last_of("/\\");
	const std::string dir = slash == std::string::npos ? "" : zip_path.substr(0, slash + 1);
	m_ata = std::make_unique<AtaDisk>();
	std::string chd_err;
	if (!wargods_disk.empty())
	{
		if (!m_ata->open(wargods_disk, chd_err))
		{
			err = "hard disk image " + chd_err;
			m_ata.reset();
			return false;
		}
	}
	else if (!m_ata->open(dir + "wargods/" + set->disk + ".chd", chd_err) && !m_ata->open(dir + set->disk + ".chd", chd_err))
	{
		err = std::string("hard disk image ") + set->disk + ".chd not found in " + dir + "wargods/ (" + chd_err + ")";
		m_ata.reset();
		return false;
	}

	m_wargods = true;
	m_world = m_offroad = false;
	m_rom_version = version;
	m_code_orig.clear();

	// "maindata": the boot ROM (ROM_LOAD, little-endian words), the rest of the 128K words copied on reset zero
	m_wg_boot.assign(0x20000, 0);
	for (size_t i = 0; i < 0x8000; i++)
		m_wg_boot[i] = uint32_t(boot[i * 4]) | uint32_t(boot[i * 4 + 1]) << 8 | uint32_t(boot[i * 4 + 2]) << 16 | uint32_t(boot[i * 4 + 3]) << 24;

	// The memory map's differences: RAM at 0xc00000-0xcfffff (m_rom serves as it), nothing above; fast RAM only to 0x41ffff.
	std::fill(m_rom.begin(), m_rom.end(), 0u);
	for (int p = 0; p < 0x400000 / tms320c3x_device::PAGE_WORDS; p++)
	{
		const int q = (0xc00000 >> tms320c3x_device::PAGE_SHIFT) + p;
		const bool ram = p < 0x100000 / tms320c3x_device::PAGE_WORDS;
		m_bus->rpage[q] = ram ? &m_rom[p * tms320c3x_device::PAGE_WORDS] : nullptr;
		m_bus->wpage[q] = ram ? &m_rom[p * tms320c3x_device::PAGE_WORDS] : nullptr;
	}
	for (int p = 0x20000 / tms320c3x_device::PAGE_WORDS; p < int(m_ram1.size()) / tms320c3x_device::PAGE_WORDS; p++)
	{
		const int q = (0x400000 >> tms320c3x_device::PAGE_SHIFT) + p;
		m_bus->rpage[q] = m_bus->wpage[q] = nullptr;
	}

	m_cpu->recomp_memory_only = true;   // (its program changes as it runs: see tms320c3x.h)

	// War Gods' "RAM grossness" (MAME): the XF1 pin's falling edge copies the fast RAM over the program RAM at 0
	m_cpu->on_xf1 = [this](int state) {
		if (m_wg_xf1 && !state)
		{
			std::copy(m_ram1.begin(), m_ram1.begin() + 0x20000, m_ram0.begin());
			m_cpu->refresh_hooks();   // (the translated blocks of the old program go)
		}
		m_wg_xf1 = state;
	};

	// The sound board's boot ROM: ROM_LOAD16_BYTE into the "dcs" region (64 KB)
	sound_rom.assign(0x10000, 0);
	for (size_t k = 0; k < snd.size(); k++) sound_rom[k * 2] = snd[k];
	m_dcs.reset();
	on_sound_data = nullptr;
	on_dcs_reset = nullptr;
	m_dcs2 = std::make_unique<Dcs2>(reinterpret_cast<const uint16_t *>(sound_rom.data()), sound_rom.size() / 2);
	m_dcs2->on_audio = [this](const int16_t *b, int n, double r) { if (on_audio) on_audio(b, n * 2, r); };
	m_dcs2->on_audio_enable = [this](bool e) { if (on_audio_enable) on_audio_enable(e); };
	// (the I/O ASIC's sound status bits: output full 0x40, input empty 0x80)
	m_dcs2->on_output_full = [this](int st) { if (st) m_ioasic_sound_irq |= 0x40; else m_ioasic_sound_irq &= ~0x40; ioasic_update_irq(); };
	m_dcs2->on_input_empty = [this](int st) { if (st) m_ioasic_sound_irq |= 0x80; else m_ioasic_sound_irq &= ~0x80; ioasic_update_irq(); };

	// The PIC: game 452, MAME's serial encoding (as for Cruis'n World), and its NVRAM's default from init_wargods. The NVRAM
	// keeps what the game writes across resets.
	{
		const uint32_t serial = 452123456;
		uint8_t digit[9];
		for (int i = 0; i < 9; i++) { uint32_t div = 1; for (int j = i + 1; j < 9; j++) div *= 10; digit[i] = uint8_t((serial / div) % 10); }
		std::fill(std::begin(m_pic_data), std::end(m_pic_data), uint8_t(0));
		m_pic_data[12] = 0x12; m_pic_data[13] = 0x34;
		const uint32_t date = 0x174 * (1995 - 1980) + 0x1f * 11 + 11;   // (MAME: the driver's year, 1995, December 11)
		m_pic_data[10] = uint8_t(date >> 8); m_pic_data[11] = uint8_t(date);
		uint32_t v = (digit[4] + digit[7] * 10 + digit[1] * 100 + 5 * m_pic_data[13]) * 0x1bcd + 0x1f3f0;
		for (int i = 0; i < 3; i++) m_pic_data[7 + i] = uint8_t(v >> (i * 8));
		v = (digit[6] + digit[8] * 10 + digit[0] * 100 + digit[2] * 10000 + 2 * m_pic_data[13] + m_pic_data[12]) * 0x107f + 0x71e259;
		for (int i = 0; i < 4; i++) m_pic_data[3 + i] = uint8_t(v >> (i * 8));
		v = (digit[5] * 10 + digit[3] * 100 + m_pic_data[12]) * 0x245 + 0x3d74;
		for (int i = 0; i < 3; i++) m_pic_data[i] = uint8_t(v >> (i * 8));
	}
	std::fill(std::begin(m_pic_nvram), std::end(m_pic_nvram), uint8_t(0xff));
	m_pic_nvram[0x0e] = m_pic_nvram[0x2e] = 0x67;
	m_pic_nvram[0x0f] = m_pic_nvram[0x2f] = 0x32;
	m_pic_nvram[0x10] = m_pic_nvram[0x30] = 0x0a;
	m_pic_nvram[0x11] = m_pic_nvram[0x31] = 0x00;
	m_pic_nvram[0x12] = m_pic_nvram[0x32] = 0xaf;
	m_pic_nvram[0x17] = m_pic_nvram[0x37] = 0xd8;
	m_pic_nvram[0x18] = m_pic_nvram[0x38] = 0xe7;

	// the I/O ASIC at power-on (device_start): its registers clear, the sound board held in reset by SOUNDCTL bit 0 = 1
	std::fill(std::begin(m_ioasic_reg), std::end(m_ioasic_reg), 0u);
	m_ioasic_reg[IOASIC_SOUNDCTL] = 0x0001;
	inputs.dsw = 0xffff;
	return true;
}

void MidVUnit::wargods_reset()
{
	// MAME's midvunit_base_state::machine_reset and midvplus_state::machine_reset
	m_dcs2_synced = 0;
	if (m_dcs2) { m_dcs2->set_polling_speedup(wargods_mame_speedups); m_dcs2->reset_w(0); m_dcs2->reset_w(1); }
	std::copy(m_wg_boot.begin(), m_wg_boot.end(), m_ram0.begin());
	m_sync_ready = false;
	m_cpu->native_enabled = false;   // (the hand-written routines are the racing games')
	native_routines_found = 0;
	m_cpu->refresh_hooks();

	m_control_data = 0;
	m_pic_latch = 0;
	m_pic_state = m_pic_index = m_pic_total = m_pic_addr = m_pic_time_index = 0;
	m_pic_time_written = false;
	m_cmos_protected = 0;
	m_page_control = 0;
	m_dma_data_index = 0;
	std::memset(m_video_regs, 0, sizeof(m_video_regs));
	m_irq_line = -1;
	m_cycles_total = 0;
	m_cycle_frac = 0;
	m_adc_event = ~0ull;
	m_adc_intr = false;
	m_timer_start[0] = m_timer_start[1] = 0;
	m_timer_rate = 10000000.0;
	m_htotal = 666; m_vtotal = 432; m_vis_w = 512; m_vis_h = 400;
	m_refresh_hz = VIDEO_PIXCLK / (m_htotal * m_vtotal);
	std::fill(std::begin(m_wg_misc), std::end(m_wg_misc), 0u);
	m_wg_xf1 = 0;
	m_cpu->reset();

	// the I/O ASIC's reset (ioasic_reset): locked, the sound status "output empty", interrupts off, the FIFO cleared
	m_ioasic_unlocked = false;
	m_ioasic_sound_irq = 0x0080;
	m_ioasic_reg[IOASIC_INTCTL] = 0;
	ioasic_update_irq();
	if (m_ata) m_ata->reset(emu_ns());
}

void MidVUnit::ioasic_update_irq()
{
	// (MAME's update_ioasic_irq; the line goes nowhere on this board - midvplus connects no irq handler)
	uint32_t bits = 0x2000 | (m_ioasic_sound_irq & 0xff) | (m_ioasic_reg[IOASIC_UARTIN] & 0x3f00);
	bits |= 0x0008;   // the sound FIFO is empty: War Gods does not use it
	bits |= 0x0001;
	m_ioasic_reg[IOASIC_INTSTAT] = bits;
	m_ioasic_irq = (m_ioasic_reg[IOASIC_INTCTL] & 1) && (m_ioasic_reg[IOASIC_INTSTAT] & m_ioasic_reg[IOASIC_INTCTL] & 0x3ffe);
}

// The sound board runs up to the CPU's present time: before every access of the CPU to it, and at the end of each frame.
void MidVUnit::wargods_sync_sound()
{
	if (!m_dcs2) return;
	const uint64_t now = now_cycles();
	if (now <= m_dcs2_synced) return;
	const double adsp = double(now - m_dcs2_synced) * (Dcs2::ADSP_CLOCK / 25000000.0);
	m_dcs2_synced = now;
	m_dcs2->advance(adsp);
}

uint32_t MidVUnit::ioasic_read(int reg)
{
	uint32_t result = m_ioasic_reg[reg];
	switch (reg)
	{
	case IOASIC_PORT0: result = m_ioasic_unlocked ? inputs.dsw : 0x2001; break;   // (locked: bit 0 the PIC is ready, bits 15-13 001)
	case IOASIC_PORT1: result = inputs.wg_system; break;
	case IOASIC_PORT2: result = inputs.wg_in1; break;
	case IOASIC_PORT3: result = inputs.wg_in2; break;
	case IOASIC_UARTIN:
		m_ioasic_reg[reg] &= ~0x1000;
		if ((result & 0xff) == 0x0d) m_ioasic_reg[reg] = 0x300a;
		ioasic_update_irq();
		break;
	case IOASIC_SOUNDSTAT:
		wargods_sync_sound();
		result = m_dcs2->ioasic_soundstat();
		break;
	case IOASIC_SOUNDIN:
		wargods_sync_sound();
		if (wargods_mame_speedups && m_dcs2->output_empty()) m_cpu->eat_cycles(4444);   // (MAME: a read of an empty latch is a poll)
		result = m_dcs2->data_r();
		break;
	case IOASIC_PICIN: result = uint32_t(pic_read()) | (pic_status() ? 0x100u : 0u); break;
	default: break;
	}
	return result;
}

void MidVUnit::ioasic_write(int reg, uint32_t data)
{
	if (m_ioasic_unlocked) m_ioasic_reg[reg] = data;   // (the registers take writes only once the chip is unlocked)
	const uint32_t newreg = m_ioasic_reg[reg];
	switch (reg)
	{
	case IOASIC_PORT0:
		if (data == 0xe2)
		{
			m_ioasic_unlocked = true;
			m_ioasic_reg[IOASIC_INTCTL] = 0;
			m_ioasic_reg[IOASIC_UARTCONTROL] = 0;
		}
		break;
	case IOASIC_UARTOUT:
		if (m_ioasic_reg[IOASIC_UARTCONTROL] & 0x800) m_ioasic_reg[IOASIC_UARTIN] = (newreg & 0xff) | 0x3000;   // loopback
		else m_ioasic_reg[IOASIC_UARTIN] |= 0x2000;
		ioasic_update_irq();
		break;
	case IOASIC_SOUNDCTL: wargods_sync_sound(); m_dcs2->reset_w(newreg & 1); break;   // (bit 2 resets the FIFO: not used)
	case IOASIC_SOUNDOUT: wargods_sync_sound(); m_dcs2->data_w(uint16_t(newreg)); break;
	case IOASIC_SOUNDIN: wargods_sync_sound(); m_dcs2->ack_w(); break;
	case IOASIC_PICOUT: pic_write(uint8_t(newreg)); break;
	case IOASIC_INTCTL: ioasic_update_irq(); break;
	default: break;
	}
}

bool MidVUnit::wargods_read(offs_t addr, uint32_t &data)
{
	if (addr == 0x980082) { data = 0; return true; }   // (dma_trigger_r: the drawing hardware is never busy)
	if (addr < 0x990000 || addr >= 0xa00000) return false;
	data = 0;
	if (addr < 0x990010) data = ioasic_read(int(addr & 15));
	else if (addr >= 0x9a0000 && addr < 0x9a0008) data = m_ata ? m_ata->cs0_read(int(addr & 7), emu_ns()) & 0xffff : 0xffff;
	else if (addr >= 0x9c0000 && addr < 0x9c8000) data = m_paletteram[addr - 0x9c0000];
	else if (addr >= 0x9d0000 && addr < 0x9d0010)
	{
		const uint32_t off = addr & 15;
		data = off == 0 ? 0xb580 : off == 2 ? 0xf3ff : m_wg_misc[off];   // (3: a loopback)
	}
	return true;
}

bool MidVUnit::wargods_write(offs_t addr, uint32_t data)
{
	if (addr < 0x990000 || addr >= 0xa00000) return false;
	if (addr < 0x990010) ioasic_write(int(addr & 15), data);
	else if (addr == 0x994000)
	{
		m_control_data = uint16_t(data);   // (bit 3 the watchdog, bit 7 the LED)
		wargods_sync_sound();
		m_dcs2->reset_w((data >> 1) & 1);   // (bit 1 the sound board's reset, as the I/O ASIC's SOUNDCTL bit 0: MAME's control_w)
	}
	else if (addr == 0x995020) m_cmos_protected = (data & 0xc00) != 0xc00;
	else if (addr >= 0x9a0000 && addr < 0x9a0008) { if (m_ata) m_ata->cs0_write(int(addr & 7), uint16_t(data), emu_ns()); }
	else if (addr >= 0x9c0000 && addr < 0x9c8000) palette_write(addr - 0x9c0000, data);
	else if (addr >= 0x9d0000 && addr < 0x9d0010) m_wg_misc[addr & 15] = data;   // (0 bit 4: the watchdog)
	return true;
}

// The file: "WGNV", the PIC's 256 bytes, then the disk's written sectors (AtaDisk::save_overlay).
bool MidVUnit::wargods_save_nvram(const std::string &path) const
{
	FILE *f = std::fopen(path.c_str(), "wb");
	if (!f) return false;
	const std::vector<uint8_t> overlay = m_ata ? m_ata->save_overlay() : std::vector<uint8_t>();
	bool ok = std::fwrite("WGNV", 1, 4, f) == 4 && std::fwrite(m_pic_nvram, 1, sizeof(m_pic_nvram), f) == sizeof(m_pic_nvram);
	if (ok && !overlay.empty()) ok = std::fwrite(overlay.data(), 1, overlay.size(), f) == overlay.size();
	return std::fclose(f) == 0 && ok;
}

bool MidVUnit::wargods_load_nvram(const std::string &path)
{
	FILE *f = std::fopen(path.c_str(), "rb");
	if (!f) return false;
	std::vector<uint8_t> all;
	uint8_t buf[65536];
	for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) all.insert(all.end(), buf, buf + n);
	std::fclose(f);
	if (all.size() < 4 + sizeof(m_pic_nvram) || std::memcmp(all.data(), "WGNV", 4) != 0) return false;
	const std::vector<uint8_t> overlay(all.begin() + 4 + sizeof(m_pic_nvram), all.end());
	if (!overlay.empty() && (!m_ata || !m_ata->load_overlay(overlay))) return false;
	std::memcpy(m_pic_nvram, all.data() + 4, sizeof(m_pic_nvram));
	return true;
}

// The wide picture. The game's projection (the loop at 809835 in the CPU's own RAM) centres the picture at x 256 and draws
// whatever it projects; the routine that sorts the polygons for drawing (8098AD) throws away a polygon whose largest x
// is beyond the picture's last column (a float in RAM at 30CB: 511.0) or whose smallest x is below 0 (LDF R1,R1 /
// BLTD: the sign of the smallest x), at two places - polygons of four corners and of three. With a margin the last
// column is 511 + the margin and the first test is a comparison with minus the margin (CMPF with a short float: the next
// power of two, at most 256). The renderer shifts every polygon right by the margin (set_wide_margin), the HUD with
// them. Measured in a fight at 16:9: walls, candles and floor in both margins. The code is checked word by word; a
// program that is not this one is left alone, and without a margin the game's own words are put back.
void MidVUnit::wargods_wide()
{
	static constexpr uint32_t kSites[2] = {0x8098D8u, 0x80990Cu};   // LDF R1,R1 (the smallest x) before BLTD
	static constexpr uint32_t kOwn = 0x07010001u;
	auto at = [&](uint32_t a) -> uint32_t & { return m_iram[a - 0x809800u]; };
	const bool code = at(0x8098CFu) == 0x042030CBu && at(0x809905u) == 0x042030CBu && at(0x8098D9u) == 0x6A27005Bu && at(0x80990Du) == 0x6A270027u;
	const int margin = std::max(0, m_wide);
	if (!code) { m_wg_wide_done = 0; return; }
	uint32_t cmp = kOwn;
	if (margin > 0)
	{
		int k = 1;
		while ((1 << k) < margin && k < 8) k++;
		cmp = 0x04610000u | (uint32_t(k - 1) << 12) | 0x0800u;   // CMPF -2^k, R1
	}
	for (uint32_t a : kSites)
		if ((at(a) == kOwn || (at(a) & 0xFFFF0FFFu) == 0x04610800u) && at(a) != cmp) m_cpu->poke_code(a, cmp);
	const uint32_t own_last = c3x_float(511.0), last = c3x_float(511.0 + margin);
	if ((m_ram0[0x30CB] == own_last || m_ram0[0x30CB] == c3x_float(511.0 + m_wg_wide_done)) && m_ram0[0x30CB] != last) m_ram0[0x30CB] = last;
	m_wg_wide_done = margin;

	// The flat pictures that always face the camera (the candles on the cathedral's floor, 14 December 2026, the user: "die
	// Kerzen verschwinden außerhalb von 4:3") have a test of their own, in the RAM code at 0BCB3: per polygon the smallest x
	// against ($30CB) - the last column, already moved out - and the largest against 0 (0BD0D `LDF R2,R2` before BLT 0BD2A).
	// Measured: the candles reached past x 700 on the right and stopped at -10 on the left. The same CMPF -2^k as above, on R2.
	{
		constexpr uint32_t kOwnR2 = 0x07020002u;
		const bool spr_code = m_ram0.size() > 0xBD10 && m_ram0[0xBD04] == 0x042130CBu && m_ram0[0xBD0E] == 0x6A07001Bu &&
		                      m_ram0[0xBD0C] == 0x43C20400u;
		const uint32_t want = margin > 0 ? (cmp & ~0x001F0000u) | 0x00020000u : kOwnR2;   // (CMPF -2^k, R2)
		uint32_t &w = m_ram0[0xBD0D];
		if (spr_code && (w == kOwnR2 || (w & 0xFFFF0FFFu) == 0x04620800u) && w != want) m_cpu->poke_code(0xBD0D, want);
	}

	// The backdrop of a fight (measured 14 December 2026, the user at 21:9: "Probleme mit 21:9" - old pictures smeared in the
	// margins). The game does not clear the picture: each fight picture begins with two flat rectangles over the whole
	// screen (vertex blocks at ($30D4) and ($30D6), x 0 and the view's last column 511, made when the fight is set up, 0DD0A)
	// and the arena's panorama strip in between (built every picture at 0DD2E: pieces of 256 texels from column 0 to the
	// view's last column, R7 the column, R5 the first texel, R6 the panorama's texture, the end in the local word *AR7; as
	// many pieces as made at the fight's start, 0DCC9: last column / 256 + 1.5). Nothing drew the margins: they kept old
	// pictures. With a margin the rectangles reach from -margin to 511 + margin, and the strip starts at -margin (0DD52:
	// CALL to kWgPanStub, which also moves the first texel back, the textures with it, and the end out by the margin),
	// its loop compares with a sign (0DD98: BLO -> BLT, the column is below 0 at first) and the fight makes enough pieces
	// for the width (0DCCA: CALL to kWgPieceStub, the count of a picture 511 + 2 x margin wide plus one).
	{
		constexpr uint32_t kWgPieceStub = 0xCEFF20u, kWgPanStub = 0xCEFF30u;
		constexpr uint32_t kOwnAdd = 0x01E00400u, kOwnR7 = 0x08670000u, kOwnBlo = 0x6A01FFBCu, kBlt = 0x6A07FFBCu;
		const bool pan_code = m_ram0.size() > 0xE000 && m_ram0[0xDCC9] == 0x0A40041Au && m_ram0[0xDCCB] == 0x05000000u &&
		                      m_ram0[0xDD51] == 0x084C060Bu && m_ram0[0xDD53] == 0x0860FFFFu && m_ram0[0xDD97] == 0x04C70700u;
		const uint32_t call_piece = 0x62000000u | kWgPieceStub, call_pan = 0x62000000u | kWgPanStub;
		const bool pan_known = pan_code && (m_ram0[0xDCCA] == kOwnAdd || m_ram0[0xDCCA] == call_piece) &&
		                       (m_ram0[0xDD52] == kOwnR7 || m_ram0[0xDD52] == call_pan) && (m_ram0[0xDD98] == kOwnBlo || m_ram0[0xDD98] == kBlt);
		const int mp = std::min(margin, 255);
		if (pan_known && mp > 0 && m_rom.size() > kWgPanStub - 0xC00000 + 16)
		{
			// a short float (4-bit exponent, sign, 11-bit fraction) of (511 + 2 x margin) / 511, rounded up: 1 <= k < 2
			const uint32_t k = uint32_t(std::min(2047.0, std::ceil((2.0 * mp / 511.0) * 2048.0)));
			const uint32_t piece[3] = {0x0A600000u | k, 0x01E01200u, 0x78800000u};   // MPYF k,R0 / ADDF 2.5,R0 / RETSU
			const uint32_t m16 = uint32_t(mp), neg = uint32_t(0x10000 - mp) & 0xFFFFu;
			const uint32_t pan[13] = {
				0x08670000u | neg,   // LDI -margin,R7          (the first column)
				0x18650000u | m16,   // SUBI margin,R5          (its texel)
				0x04E50000u,         // L: CMPI 0,R5
				0x6A0A0005u,         // BGE X
				0x02450301u,         // ADDI *+AR3(1),R5        (a texture's width)
				0x18660001u,         // SUBI 1,R6               (the texture before)
				0x6A0AFFFBu,         // BGE L
				0x02460303u,         // ADDI *+AR3(3),R6        (the panorama's count: round the cylinder)
				0x6A00FFF9u,         // BU L
				0x08400700u,         // X: LDI *+AR7,R0
				0x02600000u | m16,   // ADDI margin,R0
				0x15400700u,         // STI R0,*+AR7            (the last column)
				0x78800000u};        // RETSU
			for (uint32_t i = 0; i < 3; i++) if (m_rom[kWgPieceStub - 0xC00000 + i] != piece[i]) m_cpu->poke_code(kWgPieceStub + i, piece[i]);
			for (uint32_t i = 0; i < 13; i++) if (m_rom[kWgPanStub - 0xC00000 + i] != pan[i]) m_cpu->poke_code(kWgPanStub + i, pan[i]);
			if (m_ram0[0xDCCA] != call_piece) m_cpu->poke_code(0xDCCA, call_piece);
			if (m_ram0[0xDD52] != call_pan) m_cpu->poke_code(0xDD52, call_pan);
			if (m_ram0[0xDD98] != kBlt) m_cpu->poke_code(0xDD98, kBlt);
		}
		else if (pan_known && mp == 0)
		{
			if (m_ram0[0xDCCA] != kOwnAdd) m_cpu->poke_code(0xDCCA, kOwnAdd);
			if (m_ram0[0xDD52] != kOwnR7) m_cpu->poke_code(0xDD52, kOwnR7);
			if (m_ram0[0xDD98] != kOwnBlo) m_cpu->poke_code(0xDD98, kOwnBlo);
		}
		// The two rectangles. Their right corners (+6, +9) the game writes every picture from the view's last column (0DD0A:
		// LDF *+AR4(1A),R0): a CALL to kWgRectStub adds the margin there. Their left corners (+3, +C; written once, at 0) are
		// set here; y 0 at the top (+4, +7).
		constexpr uint32_t kWgRectStub = 0xCEFF40u, kOwnLdf = 0x0740041Au, call_rect = 0x62000000u | kWgRectStub;
		const bool rect_code = m_ram0.size() > 0xE000 && m_ram0[0xDD0B] == 0x0741041Bu && m_ram0[0xDD0C] == 0x082830D6u &&
		                       (m_ram0[0xDD0A] == kOwnLdf || m_ram0[0xDD0A] == call_rect);
		if (rect_code && mp > 0 && m_rom.size() > kWgRectStub - 0xC00000 + 4)
		{
			int e = 0;
			while ((2 << e) <= mp) e++;
			const uint32_t rect[3] = {kOwnLdf, 0x01E00000u | uint32_t(e) << 12 | uint32_t(((mp << 11) >> e) & 0x7FF), 0x78800000u};   // ADDF margin,R0 / RETSU
			for (uint32_t i = 0; i < 3; i++) if (m_rom[kWgRectStub - 0xC00000 + i] != rect[i]) m_cpu->poke_code(kWgRectStub + i, rect[i]);
			if (m_ram0[0xDD0A] != call_rect) m_cpu->poke_code(0xDD0A, call_rect);
		}
		else if (rect_code && mp == 0 && m_ram0[0xDD0A] != kOwnLdf) m_cpu->poke_code(0xDD0A, kOwnLdf);
		const uint32_t zero = c3x_float(0.0), lo = mp ? c3x_float(-double(mp)) : zero;
		for (uint32_t ptr : {0x30D4u, 0x30D6u})
		{
			const uint32_t b = m_ram0[ptr];
			if (b < 0x100 || b + 0x10 >= m_ram0.size() || m_ram0[b + 1] != 3 || m_ram0[b + 4] != zero || m_ram0[b + 7] != zero) continue;
			uint32_t &x0 = m_ram0[b + 3], &x1 = m_ram0[b + 6], &x2 = m_ram0[b + 9], &x3 = m_ram0[b + 0xC];
			// (the game's rectangle: x 0 at the left, or the margin this sets; the right corners the view's last column or more)
			const bool left_known = x0 == x3 && (x0 == zero || ((x0 >> 24) != 0x80u && c3x_to_double(x0) < 0.0 && c3x_to_double(x0) >= -256.0));
			if (!left_known || x1 != x2 || (x1 >> 24) == 0x80u || c3x_to_double(x1) < 511.0) continue;
			x0 = x3 = lo;
		}
	}

	// Whole objects. Before an object's polygons are made, BB10 (called by the class handlers BB41, BB75, BBAA, BC01)
	// projects its bounding sphere (radius +20) and leaves out an object whose right edge is left of column 0 or whose
	// left edge is right of the last column (the view's 1A; centre 1C) - with a margin that is where the candles, the
	// walls and the scenery of the margins came late (the user, 13 December 2026, 21:9). The projected radius (BB2B:
	// MPYF R0,R2) gets the margin added: CALL to three words of our own at kWgWideStub (MPYF R0,R2 / ADDF margin,R2 /
	// RETS), in RAM the game does not use. (R2 is the vertical test's radius too: it lets a few more objects through at the
	// top and bottom; their polygons are clipped as drawn.)
	constexpr uint32_t kObjSite = 0xBB2B, kOwnMpy = 0x0A020000u, kWgWideStub = 0xCEFF00u;
	const bool obj_code = m_ram0[0xBB2A] == 0x07420620u && m_ram0[0xBB2C] == 0x0A030000u && m_ram0[0xBB2D] == 0x26810302u && m_ram0[0xBB2F] == 0x01C1041Cu && m_ram0[0xBB30] == 0x01C3041Cu;
	const uint32_t call = 0x62000000u | kWgWideStub;
	if (!obj_code || (m_ram0[kObjSite] != kOwnMpy && m_ram0[kObjSite] != call)) return;
	if (margin > 0)
	{
		int e = 0;
		const int mpx = std::min(margin, 255);
		while ((2 << e) <= mpx) e++;
		const uint32_t add = 0x01E20000u | uint32_t(e) << 12 | uint32_t(((mpx << 11) >> e) & 0x7FF);   // ADDF margin,R2 (a short float: exact up to 255)
		uint32_t &s0 = m_rom[kWgWideStub - 0xC00000], &s1 = m_rom[kWgWideStub - 0xC00000 + 1], &s2 = m_rom[kWgWideStub - 0xC00000 + 2];
		if (s0 != kOwnMpy) m_cpu->poke_code(kWgWideStub, kOwnMpy);
		if (s1 != add) m_cpu->poke_code(kWgWideStub + 1, add);
		if (s2 != 0x78800000u) m_cpu->poke_code(kWgWideStub + 2, 0x78800000u);   // RETSU
		if (m_ram0[kObjSite] != call) m_cpu->poke_code(kObjSite, call);
	}
	else if (m_ram0[kObjSite] != kOwnMpy) m_cpu->poke_code(kObjSite, kOwnMpy);
}

// More polygon memory (measured 13 December 2026, the user: Maximus' fatality columns "fehlen manchmal einfach"). The
// game keeps the polygons of its objects in a heap (descriptor RAM 46: +1 first word, +2 end, +3 the next block to look
// at; blocks linked by their first word, 01000000 in use, 02000000 the last; malloc E9B9, free E9F1). It makes the heap
// at E981 from what its loader leaves of RAM 0 after a fight's models (RAM 2FA5 .. 2FA6, up to 20000): 22300 words in
// Voodoo's arena, 17150 in Ahau Kin's cathedral. An object is copied from its model at 67E4 with a heap block for its
// polygons; when no free block is big enough the object is not made (6807 / 681E: BLO). Maximus' columns (one object,
// class xx0000BD) are big: in the cathedral they were left out, the rest of the fatality came. With the setting the
// heap is made at kWgHeapLo .. kWgHeapHi, 64K words in RAM the game does not use (it fills C00000 .. C7FFFF; checked in
// fights and the attract mode): E985 (LDI ($2FA5),R0 - the heap's first word) is a CALL to three words that load both
// ends, E989 (LDI ($2FA6),R0 - its end) takes the end from R1. The loader's own words stay as they are. Word-checked
// every frame (RAM 0's code is the program's from the start); without the setting the game's words are put back.
namespace { constexpr uint32_t kWgHeapLo = 0xCD0000, kWgHeapHi = 0xCE0000, kWgHeapStub = 0xCEFF10; }

void MidVUnit::wargods_heap()
{
	constexpr uint32_t kOwnLo = 0x08202FA5u, kOwnHi = 0x08202FA6u, kCall = 0x62000000u | kWgHeapStub, kHiFromR1 = 0x08000001u;
	if (m_ram0.size() < 0x20000 || m_rom.size() < kWgHeapStub - 0xC00000 + 8) return;
	const bool code = m_ram0[0xE981] == 0x6200E94Au && m_ram0[0xE984] == 0x08292FA9u && m_ram0[0xE986] == 0x6A050013u &&
	                  m_ram0[0xE987] == 0x15400101u && m_ram0[0xE988] == 0x15400103u && m_ram0[0xE98A] == 0x15400102u;
	if (!code || (m_ram0[0xE985] != kOwnLo && m_ram0[0xE985] != kCall) || (m_ram0[0xE989] != kOwnHi && m_ram0[0xE989] != kHiFromR1)) return;
	if (wargods_more_polygon_memory)
	{
		static constexpr uint32_t stub[5] = {
			0x08610000u | (kWgHeapHi >> 16), 0x09E10010u,   // LDI hi >> 16,R1 / LSH 16,R1
			0x08600000u | (kWgHeapLo >> 16), 0x09E00010u,   // LDI lo >> 16,R0 / LSH 16,R0 (not 0: E986 goes on)
			0x78800000u};                                   // RETSU
		for (uint32_t k = 0; k < 5; k++) if (m_rom[kWgHeapStub - 0xC00000 + k] != stub[k]) m_cpu->poke_code(kWgHeapStub + k, stub[k]);
		if (m_ram0[0xE985] != kCall) m_cpu->poke_code(0xE985, kCall);
		if (m_ram0[0xE989] != kHiFromR1) m_cpu->poke_code(0xE989, kHiFromR1);
	}
	else
	{
		if (m_ram0[0xE985] != kOwnLo) m_cpu->poke_code(0xE985, kOwnLo);
		if (m_ram0[0xE989] != kOwnHi) m_cpu->poke_code(0xE989, kOwnHi);
	}
}

// The fighters. The game keeps a block of 0x1C words per player, at 2AF5 and 2B11: +0 a tag (0x10nn while the block is
// in use), +1 the fighter, +8 1 when the computer plays him. The blocks keep their values after a fight (the attract
// mode's biographies and high scores still have them), so a round is told by the word at 3A04: 1 while one is fought, 0 on
// every other screen (title, selection, the picture before a fight, biographies, high scores). Measured with headless
// runs of one and two players and each of the ten fighters picked (12 December 2026). The two bosses are numbered on
// (10, 11): -1 here, the list has no moves for them.
MidVUnit::WgFighters MidVUnit::wargods_fighters() const
{
	WgFighters f;
	if (!m_wargods || m_ram0.size() < 0x4000) return f;
	f.fight = m_ram0[0x3A04] == 1;
	auto one = [&](uint32_t b, int &id, bool &human) {
		if ((m_ram0[b] & 0xFF00u) != 0x1000u) return;
		const uint32_t c = m_ram0[b + 1];
		id = c < uint32_t(kWgFighters) ? int(c) : -1;
		human = m_ram0[b + 8] == 0;
	};
	one(0x2AF5, f.p1, f.p1_human);
	one(0x2B11, f.p2, f.p2_human);
	if (!f.fight) f.p1 = f.p2 = -1;
	return f;
}

// The selection screen draws each fighter's portrait as one polygon of 80 x 80 pixels at a place of its own (a grid of
// three columns at x 136, 216, 296 and four rows at y 40, 120, 200, 280; the middle of the second column is the title and
// the clock). The picture is taken from the polygon's texture as it is drawn - not from the screen, where the players'
// frames lie over it - and kept for the move lists.
void MidVUnit::wargods_note_portrait(const VQuad &q)
{
	const uint16_t *d = q.dma;
	if ((d[0] & 0xF000u) != 0) return;
	const int x = int16_t(d[2]), y = int16_t(d[3]);
	if (int16_t(d[4]) != x + 79 || int16_t(d[5]) != y || int16_t(d[6]) != x + 79 || int16_t(d[7]) != y + 79 || int16_t(d[8]) != x || int16_t(d[9]) != y + 79) return;
	static constexpr int kGrid[4][3] = {{0, 4, 8}, {1, -1, 3}, {5, -1, 9}, {6, 2, 7}};   // fighter by row and column
	const int col = (x - 136) / 80, row = (y - 40) / 80;
	if ((x - 136) % 80 || (y - 40) % 80 || col < 0 || col > 2 || row < 0 || row > 3 || kGrid[row][col] < 0) return;
	const int u0 = d[10] & 0xff, v0 = d[10] >> 8;
	if ((d[11] & 0xff) != u0 + 79 || (d[12] >> 8) != v0 + 79) return;
	const size_t base = size_t(d[14]) * 256;
	if (base + size_t(v0 + 79) * 256 + size_t(u0 + 79) >= m_textureram.size()) return;
	uint32_t *dst = &m_wg_portraits[size_t(kGrid[row][col]) * kWgPortrait * kWgPortrait];
	bool changed = false;
	for (int j = 0; j < kWgPortrait; j++)
		for (int i = 0; i < kWgPortrait; i++)
		{
			const uint32_t c = m_palette_rgb[(d[1] + m_textureram[base + size_t((v0 + j) & 255) * 256 + size_t(u0 + i)]) & 0x7fffu];
			const uint32_t p = 0xFF000000u | ((c & 0xff) << 16) | (c & 0xff00u) | ((c >> 16) & 0xff);
			if (dst[j * kWgPortrait + i] != p) { dst[j * kWgPortrait + i] = p; changed = true; }
		}
	if (changed) m_wg_portrait_count++;
}

void MidVUnit::wargods_set_portrait(int id, const uint32_t *rgba)
{
	if (id < 0 || id >= kWgFighters || !rgba) return;
	std::copy(rgba, rgba + kWgPortrait * kWgPortrait, &m_wg_portraits[size_t(id) * kWgPortrait * kWgPortrait]);
	m_wg_portrait_count++;
}

// One-button fatality. The game's moves, measured in its code (13 December 2026): RAM 3A5B / 3A5C point to the players'
// input blocks; +49 of a block is the fighter's move table: three lists (standing, crouching, in the air) of key / list
// pairs, the key the attack buttons newly pressed (1 high punch, 2 low punch, 8 high kick, 10 low kick; the walker at
// 9B91 masks with 1B), each list entries of five words - up to four condition routines (0 ends them; the walker calls
// them, carry clear = met) and what is done (a move number from 1000 on). The fatality is the entry that begins with
// the routine at 535E (RAM 324B set: "PROVE YOURSELF!") and does move 101E; its other conditions are the distance
// (535x: RAM 3241 within a range) and the joystick and button patterns (54xx, matched against the input ring by 5472).
// The button: for a few frames that entry keeps only its first condition, and its key is pressed - the fatality comes
// from any distance, as the game's own move. Then the entry is as it was.
namespace { constexpr uint32_t kWgFinishCond = 0x535E, kWgFatalityMove = 0x101E; }

void MidVUnit::wargods_fatality(int player)
{
	if (!m_wargods || player < 0 || player > 1 || m_ram0.size() < 0x20000) return;
	if (m_ram0[0x324B] == 0) return;   // (only at "PROVE YOURSELF!")
	WgFatality &w = m_wg_fat[player];
	if (w.active) return;
	auto ok = [&](uint32_t a) { return a > 0 && a < 0x1FFF0; };
	const uint32_t block = m_ram0[0x3A5B + player];
	if (!ok(block)) return;
	const uint32_t table = m_ram0[block + 0x49];
	if (!ok(table)) return;
	for (uint32_t k = 0; k < 3; k++)
	{
		uint32_t list = m_ram0[table + k];
		if (!ok(list)) continue;
		for (int pair = 0; pair < 16 && m_ram0[list] < 0x80000000u; pair++, list += 2)
		{
			const uint32_t key = m_ram0[list];
			uint32_t e = m_ram0[list + 1];
			// as the walker (9BB6) reads a list: a negative first word continues at the address after it, an entry without
			// conditions (first word 0) is the last one that can be reached
			for (int n = 0; n < 32 && ok(e); n++)
			{
				if (m_ram0[e] >= 0x80000000u) { e = m_ram0[e + 1]; continue; }
				if (m_ram0[e] == 0) break;
				if (m_ram0[e] == kWgFinishCond && m_ram0[e + 4] == kWgFatalityMove && (key & ~0x1Bu) == 0 && key)
				{
					w = WgFatality{};
					w.patched = e;
					w.fighter = m_ram0[block + 0x41];
					for (int c = 0; c < 3; c++) w.saved[c] = m_ram0[e + 1 + c];
					m_ram0[e + 1] = 0;   // (the conditions end after the first)
					// the key's buttons: high punch button 2, low punch 5, high kick 1, low kick 4 (operator's switch test)
					const int sh = player ? 8 : 0, sh2 = player ? 4 : 0;
					uint16_t in1 = 0, in2 = 0;
					if (key & 0x01) in1 |= 0x10; if (key & 0x08) in1 |= 0x40;
					if (key & 0x02) in2 |= 0x01; if (key & 0x10) in2 |= 0x02;
					w.in1 = uint16_t(in1 << sh); w.in2 = uint16_t(in2 << sh2);
					w.active = true;
					return;
				}
				e += 5;
			}
		}
	}
}

// The key is pressed again and again (4 frames up, 4 down) until the fighter does the fatality - while he is still busy
// with a move, the game takes no new one (the walker leaves at +44 & RAM 3238) - or "PROVE YOURSELF!" is over.
void MidVUnit::wargods_fatality_inputs()
{
	for (WgFatality &w : m_wg_fat)
	{
		if (!w.active) continue;
		const bool started = w.fighter && w.fighter < 0x1FFF0 && (m_ram0[w.fighter + 0x33] >> 16) == kWgFatalityMove;
		if (started || m_ram0[0x324B] == 0 || w.t > 240)
		{
			for (int c = 0; c < 3; c++) m_ram0[w.patched + 1 + c] = w.saved[c];
			w = WgFatality{};
			continue;
		}
		if (w.t % 8 >= 4) { inputs.wg_in1 &= uint16_t(~w.in1); inputs.wg_in2 &= uint16_t(~w.in2); }   // pressed (active low)
		else { inputs.wg_in1 |= w.in1; inputs.wg_in2 |= w.in2; }                                    // up, so the next press is new
		w.t++;
	}
}

// Blood stays on the floor (measured 13 December 2026). A hit throws drops; each is an object of the game's pool - 60
// objects of 0x42 words at RAM ($365C) .. ($365D), made once when the program starts (64E2: size F78 at 64E8, the last one
// at +F36 (64F0), 3B + 1 of them (64F1)), the free list at 16EA, the count in use at 365B (the game's own limits, 3C and
// 3D at 6945 / 67EC, test it). An object's animation script (+38: its head, a pointer to the first entry; an entry is an
// image and a word of duration << 24 and flags, flag 4: commands follow) is, for a drop, three pictures of the drop, two
// of the splat, and the command F290, which sets the object's flag 800 (RAM 3645): when that picture's time (+34, against
// the game's clock at 30B3) is up, the animator (6C05) deletes the object - a splat lies for about four game ticks.
// Kept, the splats need objects, so the pool is moved to RAM the game does not use (it fills C00000 .. C7FFFF) and made
// 60 + kWgBloodKept objects before the program makes it. The game must still see its 60 and no more: 60 - ($365B) is
// what it takes for the room left (6945), and with more objects to take than that it went below 0 in the middle of a
// fatality - Maximus' columns did not come (the user, 13 December 2026). So the free list holds what it would hold in
// a pool of 60 (60 - the count), the rest is set aside here and given back as the game frees its objects. A kept splat is
// not counted (365B one less), its picture's time is pushed every frame, and its polygon (a block of 23 words in the
// game's polygon heap, RAM ($47) .. ($48), whose last words point into the block itself, as does the object's +D) is
// copied out of the heap, the pointers moved, and
// the heap's block freed (in use bit ($2FAA) cleared, as E9F1 frees): the heap stays the game's alone. (E9F1 leaves a
// block outside the heap as it is: deleting the splat later frees nothing of the heap.) The oldest splat is let go when
// more than kWgBloodKept are kept (measured with 436 and two extra splats each: the game's clock keeps its pace, one tick
// a frame). The pool is made again for every fight (the count set to 0): the splats go with the fight.
namespace {
// The pool: CF0000 .. (60 + kWgBloodKept) objects and the mark; the copied polygons from CF8000, one slot per object.
// (CEFF00: the wide picture's three words, wargods_wide.) The program's own words that make the pool take its size and
// its last object's offset as 16-bit numbers with a sign: 496 objects at most.
constexpr uint32_t kWgPoolBase = 0xCF0000, kWgObjWords = 0x42, kWgPoolObjs = 60 + MidVUnit::kWgBloodKept;
constexpr uint32_t kWgPolyBase = 0xCF8000, kWgPolySlot = 32;
static_assert(kWgPoolObjs * kWgObjWords + 1 <= 0x7FFF, "the pool's size does not fit the program's LDI");
constexpr uint32_t kWgPoolOwnBase = 0x16EB, kWgPoolOwnEnd = 0x2663;
static_assert(kWgPoolBase + kWgPoolObjs * kWgObjWords + 1 <= kWgPolyBase, "pool and polygons overlap");
static_assert(kWgPolyBase + kWgPoolObjs * kWgPolySlot <= 0xD00000, "past the RAM");
}

void MidVUnit::wargods_blood()
{
	auto w = [&](uint32_t a) -> uint32_t & { return a >= 0xC00000 ? m_rom[a - 0xC00000] : m_ram0[a]; };
	auto ok = [&](uint32_t a) { return a < m_ram0.size() || (a >= 0xC00000 && a < 0xC00000 + m_rom.size()); };
	if (m_ram0.size() < 0x8000 || m_rom.size() < 0x100000) return;
	// the game's program, as it is or as it is changed here
	const uint32_t size = kWgPoolObjs * kWgObjWords, last = (kWgPoolObjs - 1) * kWgObjWords;
	const bool rest = m_ram0[0x64E9] == 0x0820365Cu && m_ram0[0x64EF] == 0x0828365Cu && m_ram0[0x6967] == 0x04AE365Cu && m_ram0[0x6969] == 0x04AE365Du;
	const bool own = m_ram0[0x64E8] == 0x08610F78u && m_ram0[0x64F0] == 0x02680F36u && m_ram0[0x64F1] == 0x087B003Bu;
	const bool moved = m_ram0[0x64E8] == (0x08610000u | (size + 1)) && m_ram0[0x64F0] == (0x02680000u | last) && m_ram0[0x64F1] == (0x087B0000u | (kWgPoolObjs - 1));
	if (!rest || (!own && !moved) || (own && m_wg_pool_state == 2)) { m_wg_pool_state = 0; m_wg_blood.clear(); m_wg_spare.clear(); if (!rest || (!own && !moved)) return; }
	if (m_wg_pool_state == 0) m_wg_pool_state = 1;
	if (m_wg_pool_state == 1)
	{
		const uint32_t fl = m_ram0[0x16EA];
		if (fl >= kWgPoolOwnBase && fl < kWgPoolOwnEnd) { m_wg_pool_state = 3; return; }   // (made already: the game's own pool)
		if (!wargods_blood_stays || !own || m_ram0[0x365C] != kWgPoolOwnBase || m_ram0[0x365D] != kWgPoolOwnEnd) return;
		m_cpu->poke_code(0x64E8, 0x08610000u | (size + 1));   // (one word more is cleared: the mark below)
		m_cpu->poke_code(0x64F0, 0x02680000u | last);
		m_cpu->poke_code(0x64F1, 0x087B0000u | (kWgPoolObjs - 1));
		m_ram0[0x365C] = kWgPoolBase;
		m_ram0[0x365D] = kWgPoolBase + size;
		m_wg_pool_state = 2;
		return;
	}
	if (m_wg_pool_state != 2) return;
	// The game makes its pool again for every fight (64E2 from F1E9: all cleared, all in the free list, the count 0; not
	// between the rounds of a fight - measured: the splats lie through all its rounds). The word after the objects, cleared
	// with them, carries a mark: gone, the pool was made again and the kept splats (and the objects set aside) are gone
	// with it, not deleted one by one - the next fight is in another arena.
	constexpr uint32_t kMark = 0x424C4F44u;   // "BLOD"
	// The making (64E2) first sets the count (365B) and the list at ($364C) to 0, then clears the objects and the mark: a
	// frame can end in between (seen with the more polygon memory: the kept splats, cleared, were counted back one by one,
	// 305 objects in use - the next fight's loader then ran over code still in use and the board reset). While the list is
	// empty and nothing is counted with splats kept, the pool is being made: nothing is done until the mark is gone, and
	// in the frame it is gone only the lists are let go (the free list is set at the end of the making).
	if (!m_wg_blood.empty() && m_ram0[0x365B] == 0 && m_ram0[0x364C] == 0 && w(kWgPoolBase + size) == kMark) return;
	if (w(kWgPoolBase + size) != kMark) { m_wg_blood.clear(); m_wg_spare.clear(); w(kWgPoolBase + size) = kMark; return; }
	const uint32_t clock = m_ram0[0x30B3];
	auto alive = [&](uint32_t o) { const uint32_t f = w(o + 7); return (f & 0x10000000u) && !(f & 0x1000u); };
	auto let_go = [&](const WgSplat &s) { w(s.obj + 0x34) = clock; m_ram0[0x365B] += 1; };   // (counted again; the game deletes it)
	auto slot_of = [&](uint32_t o) { return kWgPolyBase + (o - kWgPoolBase) / kWgObjWords * kWgPolySlot; };
	auto in_slots = [&](uint32_t v) { return v >= kWgPolyBase && v < kWgPolyBase + kWgPoolObjs * kWgPolySlot; };
	// the kept ones: still there? (the round's end deletes them, and counts them out once more: put that back)
	for (size_t i = 0; i < m_wg_blood.size();)
	{
		const WgSplat &s = m_wg_blood[i];
		if (alive(s.obj) && w(s.obj + 0xB) == s.poly) { i++; continue; }
		m_ram0[0x365B] += 1;
		m_wg_blood.erase(m_wg_blood.begin() + ptrdiff_t(i));
	}
	if (!wargods_blood_stays) { for (const WgSplat &s : m_wg_blood) let_go(s); m_wg_blood.clear(); }
	else
	{
		// a drop's script: three pictures of one image, two of another, the last one with the command F290
		auto drop_script = [&](uint32_t head) {
			if (!ok(head) || !ok(head + 12)) return false;
			const uint32_t e = w(head);
			if (!ok(e) || !ok(e + 11)) return false;
			uint32_t tex[5];
			for (int k = 0; k < 5; k++)
			{
				const uint32_t img = w(e + 2 * k), d = w(e + 2 * k + 1);
				if (!ok(img) || d != (k < 4 ? 0x02000000u : 0x02000006u)) return false;
				tex[k] = w(img) >> 16;
			}
			return w(e + 10) == 0xF290u && tex[0] == tex[1] && tex[1] == tex[2] && tex[3] == tex[4] && tex[0] != tex[3];
		};
		// An extra splat put into the world: an object set aside (m_wg_spare: not the game's) gets the words of `src` (the
		// pointers into src's own words and into its polygon slot moved to its own), and is appended to the two lists every splat of
		// the game is in (measured: all kept splats are in both) - its class's list (the class's entry in the table at
		// ($306E) .. ($306F), named by +6; linked by +0, as D712 appends) and the list at ($364C) (linked by +4). Not counted
		// (365B), as every kept splat.
		const uint32_t table_lo = m_ram0[0x306E], table_hi = m_ram0[0x306F];
		auto place = [&](const uint32_t *src, uint32_t src_obj, uint32_t dst) {
			const uint32_t ss = slot_of(src_obj), ds = slot_of(dst);
			for (uint32_t k = 0; k < kWgObjWords; k++)
			{
				uint32_t v = src[k];
				if (v >= src_obj && v < src_obj + kWgObjWords) v = v - src_obj + dst;
				else if (v >= ss && v < ss + kWgPolySlot) v = v - ss + ds;
				w(dst + k) = v;
			}
			if (ds != ss)
				for (uint32_t k = 0; k < kWgPolySlot; k++) { uint32_t v = w(ss + k); if (v >= ss && v < ss + kWgPolySlot) v = v - ss + ds; w(ds + k) = v; }
			w(dst + 0) = 0; w(dst + 4) = 0; w(dst + 0x34) = clock + 1000;
			uint32_t *link = &w(w(dst + 6) & 0xFFFFFFu);
			for (int n = 0; *link && ok(*link) && n < int(kWgPoolObjs) + 200; n++) link = &w(*link);
			*link = dst;
			link = &m_ram0[0x364C];
			for (int n = 0; *link && ok(*link) && n < int(kWgPoolObjs) + 200; n++) link = &w(*link + 4);
			*link = dst;
			m_wg_blood.push_back({dst, w(dst + 0xB)});
		};
		auto can_place = [&](const uint32_t *src) {
			const uint32_t entry = src[6] & 0xFFFFFFu;
			return entry >= table_lo && entry < table_hi && (entry - table_lo) % 3 == 0 && in_slots(src[0xB]) && drop_script(src[0x38]);
		};
		auto take_spare = [&]() -> uint32_t {
			if (m_wg_spare.empty()) return 0;
			const uint32_t o = m_wg_spare.back();
			m_wg_spare.pop_back();
			return o;
		};
		std::vector<uint8_t> kept(kWgPoolObjs, 0);
		for (const WgSplat &s : m_wg_blood) kept[(s.obj - kWgPoolBase) / kWgObjWords] = 1;
		const uint32_t heap_lo = m_ram0[0x47], heap_hi = m_ram0[0x48], in_use = m_ram0[0x2FAA];
		for (uint32_t i = 0; i < kWgPoolObjs; i++)
		{
			const uint32_t o = kWgPoolBase + i * kWgObjWords;
			if (kept[i] || !alive(o) || !(w(o + 7) & 0x800u) || !w(o + 0xB)) continue;
			if (!drop_script(w(o + 0x38))) continue;
			// its polygon out of the heap: the block (its header word first) to the object's slot, the pointers into it moved
			uint32_t poly = w(o + 0xB);
			// (the heap in RAM 0, or with more polygon memory at kWgHeapLo, wargods_heap)
			if (poly > heap_lo && poly < heap_hi && ok(heap_lo) && ok(heap_hi - 1))
			{
				const uint32_t hdr = poly - 1, words = (w(hdr) & 0xFFFFFFu) - hdr;
				if ((w(hdr) & in_use) && words >= 2 && words <= kWgPolySlot)
				{
					const uint32_t slot = kWgPolyBase + i * kWgPolySlot;
					for (uint32_t k = 0; k < words; k++)
					{
						uint32_t v = w(hdr + k);
						if (k && v >= hdr && v < hdr + words) v = v - hdr + slot;
						w(slot + k) = v;
					}
					// the object's own pointers into it as well: +B the block, +D its second part (+0C)
					for (uint32_t k = 0; k < kWgObjWords; k++)
						if (w(o + k) >= hdr && w(o + k) < hdr + words) w(o + k) = w(o + k) - hdr + slot;
					poly = w(o + 0xB);
					w(hdr) &= ~in_use;   // (freed, as E9F1 does)
				}
			}
			kept[i] = 1;
			m_wg_blood.push_back({o, poly});
			m_ram0[0x365B] -= 1;   // (in use, so at least 1)
			// Not to be taken back: with its free list empty the game deletes the oldest object of the list at ($364C) with
			// flag 80 (6507, to make room for a new one) - the kept splats, by the dozen at once. Without the flag it takes
			// its own as in a pool of 60, as the original does.
			w(o + 7) &= ~0x80u;
			// More blood than the game throws: kWgBloodExtra more splats of the same picture around it, each moved by up to
			// 300 on the floor (x +10, z +12; a fighter is about 450 wide there) and of 70 .. 130 % of its size (+1F, the
			// radius +20 with it).
			uint32_t src[kWgObjWords];
			for (uint32_t k = 0; k < kWgObjWords; k++) src[k] = w(o + k);
			if (!can_place(src)) continue;
			for (int c = 0; c < kWgBloodExtra && int(m_wg_blood.size()) < kWgBloodKept; c++)
			{
				const uint32_t d = take_spare();
				if (!d) break;
				auto rnd = [&]() { m_wg_rng = m_wg_rng * 1664525u + 1013904223u; return double(m_wg_rng >> 8) / double(1u << 24); };
				uint32_t moved_src[kWgObjWords];
				std::copy(src, src + kWgObjWords, moved_src);
				const double ang = rnd() * 6.283185307, dist = 120.0 + rnd() * 180.0, scale = 0.7 + rnd() * 0.6;
				moved_src[0x10] = c3x_float(c3x_to_double(src[0x10]) + dist * std::cos(ang));
				moved_src[0x12] = c3x_float(c3x_to_double(src[0x12]) + dist * std::sin(ang));
				moved_src[0x1F] = c3x_float(c3x_to_double(src[0x1F]) * scale);
				moved_src[0x20] = c3x_float(c3x_to_double(src[0x20]) * scale);
				place(moved_src, o, d);
				kept[(d - kWgPoolBase) / kWgObjWords] = 1;
			}
		}
		while (int(m_wg_blood.size()) > kWgBloodKept) { let_go(m_wg_blood.front()); m_wg_blood.erase(m_wg_blood.begin()); }
		for (const WgSplat &s : m_wg_blood) w(s.obj + 0x34) = clock + 1000;   // (its picture's time is never up)
	}
	// The free list as long as in a pool of 60: what is more is set aside, what is missing given back from it.
	const int want = std::max(0, 60 - int(m_ram0[0x365B]));
	int free = 0;
	for (uint32_t f = m_ram0[0x16EA]; f && ok(f) && free <= int(kWgPoolObjs); f = w(f)) free++;
	while (free > want && m_ram0[0x16EA]) { const uint32_t o = m_ram0[0x16EA]; m_ram0[0x16EA] = w(o); m_wg_spare.push_back(o); free--; }
	while (free < want && !m_wg_spare.empty()) { const uint32_t o = m_wg_spare.back(); m_wg_spare.pop_back(); w(o) = m_ram0[0x16EA]; m_ram0[0x16EA] = o; free++; }
}

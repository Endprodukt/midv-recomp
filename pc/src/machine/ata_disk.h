// A MAME-style ATA hard disk on a CHD (MAME's ata_mass_storage_device + ata_hle_device_base, PIO subset).
//
// War Gods' TMS320C31 program reads its game data from an IDE disk at 0x9a0000..0x9a0007 (cs0, one register per
// 32-bit bus word, low 16 bits). MAME emulates the disk with ide_hdd_device (devices/machine/atahle.cpp,
// atastorage.cpp) behind an ata_interface_device with only slot 0 filled; this is a port of that code, so the
// program sees the same register values, status bits and busy times it sees in MAME.
//
// Time comes in as nanoseconds of emulated time. MAME's timers (the busy timer, the buffer-empty timer and the
// index-pulse timer of the status register) become deadlines that are checked whenever a register is read or
// written: every deadline that has passed fires first, in time order, with the time it would have fired at in MAME,
// so a busy period started from a timer callback runs from the callback's time, not from the access. Time 0 is the
// machine's start (open() stands for MAME's device_start, where the status register's index-pulse timer starts).
//
// Sectors the program writes stay in memory (an overlay on top of the CHD) and are read back from there; the CHD
// file is only ever opened for reading.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct _chd_file;

class AtaDisk
{
public:
	AtaDisk();
	~AtaDisk();
	AtaDisk(const AtaDisk &) = delete;
	AtaDisk &operator=(const AtaDisk &) = delete;

	bool open(const std::string &chd_path, std::string &err);   // libchdr, read-only file; geometry from the GDDD metadata (CYLS,HEADS,SECS,BPS)
	void close();
	bool is_open() const { return m_chd != nullptr; }
	void reset(uint64_t now_ns);                 // power-on / hard reset as MAME's device_reset (2 ms device 1 detection, then 2 ms diagnostic)
	uint16_t cs0_read(int reg, uint64_t now_ns);  // reg 0..7: data, error, sector count, sector number, cyl low, cyl high, drive/head, status
	void cs0_write(int reg, uint16_t data, uint64_t now_ns);   // reg 7 = command
	uint16_t cs1_read(int reg, uint64_t now_ns);  // reg 6 alternate status, reg 7 active status (War Gods maps only cs0)
	void cs1_write(int reg, uint16_t data, uint64_t now_ns);   // reg 6 device control (nIEN, SRST)

	// the disk's interrupt request as MAME's ata_interface would output it (not connected on the V Unit board)
	bool irq_line() const { return m_irq_out; }

	// the sectors the program wrote; a blob for a save file (load_overlay replaces the overlay, false on a bad blob)
	std::vector<uint8_t> save_overlay() const;
	bool load_overlay(const std::vector<uint8_t> &blob);
	size_t overlay_sectors() const { return m_overlay.size(); }

	uint32_t cylinders() const { return m_num_cylinders; }
	uint32_t heads() const { return m_num_heads; }
	uint32_t sectors() const { return m_num_sectors; }

private:
	static constexpr int SECTOR_SIZE = 512;
	static constexpr uint64_t NEVER = ~uint64_t(0);

	// (MAME's busy timer params)
	enum { PARAM_RESET, PARAM_DETECT_DEVICE1, PARAM_DIAGNOSTIC, PARAM_WAIT_FOR_PDIAG, PARAM_COMMAND };

	void power_on();

	// timers as deadlines
	void advance(uint64_t now_ns);
	void start_busy(uint64_t delay_ns, int param);
	void stop_busy();
	void busy_tick(int param);
	void empty_tick();

	// ata_hle_device_base
	void soft_reset();
	void finished_busy(int param);
	void process_command();
	void finished_command();
	void base_process_command();
	void base_finished_command();
	bool set_features();
	void clear_dma_modes();
	bool set_dma_mode(int word);
	int bit_to_mode(uint16_t word) const;
	int single_word_dma_mode() const { return bit_to_mode(m_identify_buffer[62]); }
	int ultra_dma_mode() const { return bit_to_mode(m_identify_buffer[88]); }
	uint16_t read_data();
	void write_data(uint16_t data);
	void set_irq(int state);
	void update_irq();
	void set_dmarq(int state) { m_dmarq = state; }
	void read_buffer_empty();
	void write_buffer_full();
	void start_diagnostic();
	void finished_diagnostic();
	int dev() const { return (m_device_head & 0x10) >> 4; }
	bool device_selected() const { return m_csel == dev(); }

	// ata_mass_storage_device_base / ide_hdd_device_base
	uint32_t lba_address() const;
	void build_identify_device();
	uint8_t calculate_status();
	void signature();
	void next_sector();
	uint64_t seek_time();
	void fill_buffer();
	void finished_read();
	void read_first_sector();
	void process_buffer();
	void finished_write();
	int read_sector(uint32_t lba, uint8_t *buffer);
	int write_sector(uint32_t lba, const uint8_t *buffer);

	// the CHD
	_chd_file *m_chd = nullptr;
	uint32_t m_hunk_bytes = 0;
	uint32_t m_units = 0;                      // sectors the CHD holds (logical bytes / 512)
	uint32_t m_cached_hunk = 0xffffffffu;
	std::vector<uint8_t> m_hunk;
	std::map<uint32_t, std::array<uint8_t, SECTOR_SIZE>> m_overlay;

	// timers
	uint64_t m_now = 0;                        // the time the code below runs at (an access, or a firing timer)
	uint64_t m_seq = 0;                        // arming order, so two timers due at the same time fire as MAME orders them
	bool m_busy_armed = false;
	uint64_t m_busy_deadline = NEVER;
	int m_busy_param = PARAM_RESET;
	uint64_t m_busy_seq = 0;
	bool m_empty_armed = false;
	uint64_t m_empty_deadline = NEVER;
	uint64_t m_empty_seq = 0;
	uint64_t m_last_status_ns = 0;             // ide_hdd_device_base's m_last_status_timer start

	// ata_hle_device_base registers and state
	std::array<uint8_t, SECTOR_SIZE> m_buffer{};
	uint16_t m_buffer_offset = 0;
	uint16_t m_buffer_size = 0;
	uint8_t m_error = 0;
	uint8_t m_feature = 0;
	uint16_t m_sector_count = 0;
	uint8_t m_sector_number = 0;
	uint8_t m_cylinder_low = 0;
	uint8_t m_cylinder_high = 0;
	uint8_t m_device_head = 0;
	uint8_t m_status = 0;
	uint8_t m_command = 0;
	uint8_t m_device_control = 0;
	uint16_t m_identify_buffer[256] = {};
	bool m_revert_to_defaults = true;
	bool m_8bit_data_transfers = false;
	int m_csel = 0;                            // the disk is the master (slot 0)
	int m_dmarq = 0;
	int m_irq = 0;
	bool m_irq_out = false;
	bool m_single_device = false;
	bool m_resetting = false;

	// ata_mass_storage_device_base
	int m_can_identify_device = 0;
	uint16_t m_num_cylinders = 0;
	uint8_t m_num_sectors = 0;
	uint8_t m_num_heads = 0;
	uint32_t m_cur_lba = 0;
	uint16_t m_block_count = 0;
	uint16_t m_sectors_until_int = 0;
};

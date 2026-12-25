// license:BSD-3-Clause
// copyright-holders:Ted Green, smf, Olivier Galibert
// Port of MAME's ide_pci_device, bus_master_ide_controller_device, abstract_ata_interface_device and ide_hdd_device
// (device_ata_hle_interface + device_ata_mass_storage_device_interface + ide_hdd_device_base); see pci_ide.h for the
// file list. The code below follows MAME function by function; MAME's names are kept so the two can be compared.
//
// Differences to MAME, all on the framework side:
//  * no slaves. MAME's ide_pci_device gives both channels the slot options (ata_devices, "hdd", "cdrom"), so in MAME
//    each channel also has an ATAPI CD-ROM slave without a disc. Here the slave slots are empty: the master sees DASP
//    low at reset (m_single_device = true) and answers register reads for device 1 as a lone master does.
//  * the image: a ChdReader plus an in-memory overlay of written sectors instead of MAME's harddisk_image_device and
//    its diff CHD. read_sector fails past the end of the disk as chd_file::read_units does.
//  * address maps: io_read/io_write decode the BARs the way pci_device::map_bars installs them (later banks win).
//  * side_effects_disabled() (debugger reads) does not exist here.
//  * logging removed.
#include "pci_ide.h"

#include "chd_reader.h"

#include <cstdlib>
#include <cstring>
#include <string_view>
#include <vector>

using msched::attotime;

namespace pciide {

constexpr int CLEAR_LINE = 0, ASSERT_LINE = 1;

static inline bool ACC_0_7(uint32_t m) { return (m & 0x000000ff) != 0; }
static inline bool ACC_8_15(uint32_t m) { return (m & 0x0000ff00) != 0; }
static inline bool ACC_0_15(uint32_t m) { return (m & 0x0000ffff) != 0; }
static inline bool ACC_16_23(uint32_t m) { return (m & 0x00ff0000) != 0; }
static inline bool ACC_16_31(uint32_t m) { return (m & 0xffff0000) != 0; }

static inline void set_lo(uint16_t &w, uint8_t v) { w = uint16_t((w & 0xff00) | v); }
static inline void set_hi(uint16_t &w, uint8_t v) { w = uint16_t((w & 0x00ff) | (v << 8)); }

// ============================================================================================================
//  The ATA hard disk: device_ata_hle_interface + device_ata_mass_storage_device_interface + ide_hdd_device_base
// ============================================================================================================

class AtaHdd
{
public:
	AtaHdd(msched::scheduler &s, SectorMap *overlay, attotime dma_transfer_time);

	ChdReader *m_image = nullptr;   // nullptr: no image mounted

	// to the slot (ata_slot_device's handlers)
	std::function<void(int)> irq_out, dmarq_out, dasp_out, pdiag_out;

	void reset();   // device_t::reset: device_reset, then interface_post_reset

	// device_ata_interface
	void read_dma(uint16_t &data) { dma_r(data); }
	void read_cs0(uint32_t offset, uint16_t &data) { command_r(offset, data); }
	void read_cs1(uint32_t offset, uint16_t &data) { control_r(offset, data); }
	void write_dma(uint16_t data) { dma_w(data); }
	void write_cs0(uint32_t offset, uint16_t data) { command_w(offset, data); }
	void write_cs1(uint32_t offset, uint16_t data) { control_w(offset, data); }
	void write_dmack(int state) { set_dmack_in(state); }
	void write_csel(int state) { m_csel = state; }
	void write_dasp(int state) { m_daspin = state; }
	void write_pdiag(int state) { set_pdiag_in(state); }

	uint32_t num_cylinders() const { return m_num_cylinders; }
	uint8_t num_heads() const { return m_num_heads; }
	uint16_t num_sectors() const { return m_num_sectors; }

private:
	enum
	{
		IDE_CS0_DATA_RW = 0, IDE_CS0_ERROR_R = 1, IDE_CS0_FEATURE_W = 1, IDE_CS0_SECTOR_COUNT_RW = 2,
		IDE_CS0_SECTOR_NUMBER_RW = 3, IDE_CS0_CYLINDER_LOW_RW = 4, IDE_CS0_CYLINDER_HIGH_RW = 5,
		IDE_CS0_DEVICE_HEAD_RW = 6, IDE_CS0_STATUS_R = 7, IDE_CS0_COMMAND_W = 7
	};
	enum { IDE_CS1_ALTERNATE_STATUS_R = 6, IDE_CS1_DEVICE_CONTROL_W = 6, IDE_CS1_ACTIVE_STATUS = 7 };
	enum { IDE_DEVICE_CONTROL_NIEN = 0x02, IDE_DEVICE_CONTROL_SRST = 0x04, IDE_DEVICE_CONTROL_HOB = 0x80 };
	enum
	{
		IDE_STATUS_ERR = 0x01, IDE_STATUS_IDX = 0x02, IDE_STATUS_CORR = 0x04, IDE_STATUS_DRQ = 0x08,
		IDE_STATUS_DSC = 0x10, IDE_STATUS_DWF = 0x20, IDE_STATUS_DRDY = 0x40, IDE_STATUS_BSY = 0x80
	};
	enum
	{
		IDE_ERROR_NONE = 0x00, IDE_ERROR_DIAGNOSTIC_OK = 0x01, IDE_ERROR_TRACK0_NOT_FOUND = 0x02, IDE_ERROR_ABRT = 0x04,
		IDE_ERROR_BAD_LOCATION = 0x10, IDE_ERROR_BAD_SECTOR = 0x80, IDE_ERROR_DIAGNOSTIC_FAILED = 0x00,
		IDE_ERROR_DIAGNOSTIC_PASSED = 0x01, IDE_ERROR_DIAGNOSTIC_DEVICE1_FAILED = 0x80
	};
	enum
	{
		IDE_COMMAND_NOP = 0x00, IDE_COMMAND_DEVICE_RESET = 0x08, IDE_COMMAND_RECALIBRATE = 0x10,
		IDE_COMMAND_READ_SECTORS = 0x20, IDE_COMMAND_READ_SECTORS_NORETRY = 0x21, IDE_COMMAND_READ_SECTORS_EXT = 0x24,
		IDE_COMMAND_READ_DMA_EXT = 0x25, IDE_COMMAND_READ_MULTIPLE_EXT = 0x29, IDE_COMMAND_WRITE_SECTORS = 0x30,
		IDE_COMMAND_WRITE_SECTORS_NORETRY = 0x31, IDE_COMMAND_WRITE_SECTORS_EXT = 0x34, IDE_COMMAND_WRITE_DMA_EXT = 0x35,
		IDE_COMMAND_WRITE_MULTIPLE_EXT = 0x39, IDE_COMMAND_VERIFY_SECTORS = 0x40, IDE_COMMAND_VERIFY_SECTORS_NORETRY = 0x41,
		IDE_COMMAND_VERIFY_SECTORS_EXT = 0x42, IDE_COMMAND_SEEK = 0x70, IDE_COMMAND_DIAGNOSTIC = 0x90,
		IDE_COMMAND_SET_CONFIG = 0x91, IDE_COMMAND_PACKET = 0xa0, IDE_COMMAND_IDENTIFY_PACKET_DEVICE = 0xa1,
		IDE_COMMAND_READ_MULTIPLE = 0xc4, IDE_COMMAND_WRITE_MULTIPLE = 0xc5, IDE_COMMAND_SET_BLOCK_COUNT = 0xc6,
		IDE_COMMAND_READ_DMA = 0xc8, IDE_COMMAND_WRITE_DMA = 0xca, IDE_COMMAND_STANDBY_IMMEDIATE = 0xe0,
		IDE_COMMAND_IDLE_IMMEDIATE = 0xe1, IDE_COMMAND_STANDBY = 0xe2, IDE_COMMAND_IDLE = 0xe3,
		IDE_COMMAND_READ_BUFFER = 0xe4, IDE_COMMAND_CHECK_POWER_MODE = 0xe5, IDE_COMMAND_CACHE_FLUSH = 0xe7,
		IDE_COMMAND_WRITE_BUFFER = 0xe8, IDE_COMMAND_IDENTIFY_DEVICE = 0xec, IDE_COMMAND_SET_FEATURES = 0xef,
		IDE_COMMAND_SECURITY_UNLOCK = 0xf2, IDE_COMMAND_SECURITY_DISABLE_PASSWORD = 0xf6,
		IDE_COMMAND_READ_NATIVE_MAX_ADDRESS = 0xf8, IDE_COMMAND_SET_MAX = 0xf9
	};
	enum
	{
		IDE_SET_FEATURES_ENABLE_8BIT_DATA_TRANSFERS = 0x01, IDE_SET_FEATURES_TRANSFER_MODE = 0x03,
		IDE_SET_FEATURES_DISABLE_READ_LOOK_AHEAD = 0x55, IDE_SET_FEATURES_DISABLE_REVERTING_TO_POWER_ON_DEFAULTS = 0x66,
		IDE_SET_FEATURES_DISABLE_8BIT_DATA_TRANSFERS = 0x81, IDE_SET_FEATURES_ENABLE_ECC = 0x88,
		IDE_SET_FEATURES_ENABLE_RETRIES = 0x99, IDE_SET_FEATURES_ENABLE_READ_LOOK_AHEAD = 0xaa,
		IDE_SET_FEATURES_ENABLE_REVERTING_TO_POWER_ON_DEFAULTS = 0xcc
	};
	enum
	{
		IDE_TRANSFER_TYPE_PIO_DEFAULT = 0x00, IDE_TRANSFER_TYPE_PIO_FLOW_CONTROL = 0x08,
		IDE_TRANSFER_TYPE_SINGLE_WORD_DMA = 0x10, IDE_TRANSFER_TYPE_MULTI_WORD_DMA = 0x20,
		IDE_TRANSFER_TYPE_ULTRA_DMA = 0x40, IDE_TRANSFER_TYPE_MASK = 0xf8
	};
	enum { IDE_DEVICE_HEAD_HS = 0x0f, IDE_DEVICE_HEAD_DRV = 0x10, IDE_DEVICE_HEAD_L = 0x40, IDE_DEVICE_HEAD_OBSOLETE = 0x80 | 0x20 };
	enum { PARAM_RESET, PARAM_DETECT_DEVICE1, PARAM_DIAGNOSTIC, PARAM_WAIT_FOR_PDIAG, PARAM_COMMAND };
	enum { COMMAND_SET_SUPPORTED_LBA48 = 1U << 10, IDE_SECURITY_UNLOCK_MASTER = 1U << 0 };
	static constexpr int IDE_DISK_SECTOR_SIZE = 512;

	// ---- device_ata_hle_interface
	void busy_tick(int32_t param);
	void empty_tick(int32_t param);
	void dma_r(uint16_t &data);
	void command_r(uint32_t offset, uint16_t &data);
	void control_r(uint32_t offset, uint16_t &data);
	void dma_w(uint16_t data);
	void command_w(uint32_t offset, uint16_t data);
	void control_w(uint32_t offset, uint16_t data);
	void set_dmack_in(int state);
	void set_pdiag_in(int state);

	void set_irq(int state) { if (m_irq != state) { m_irq = state; update_irq(); } }
	void set_dmarq(int state) { if (m_dmarq != state) { m_dmarq = state; dmarq_out(state); } }
	void set_dasp(int state) { if (m_daspout != state) { m_daspout = state; dasp_out(state); } }
	void set_pdiag(int state) { if (m_pdiagout != state) { m_pdiagout = state; pdiag_out(state); } }

	void start_busy(const attotime &time, int32_t param);
	void stop_busy();
	int dev() { return (m_device_head & IDE_DEVICE_HEAD_DRV) >> 4; }
	bool device_selected() { return m_csel == dev(); }
	bool is_hob();
	bool always_respond() { return m_csel == 0; }
	bool is_ready() { return true; }
	bool is_packet_device() { return false; }

	void hle_soft_reset();
	void hle_process_command();
	void hle_finished_command();
	bool set_features();
	void read_data(uint16_t &data);
	void write_data(uint16_t data);
	void identify(uint32_t word_offset, size_t word_length, std::string_view s);
	int bit_to_mode(uint16_t word);
	int single_word_dma_mode() { return bit_to_mode(m_identify_buffer[62]); }
	int multi_word_dma_mode() { return bit_to_mode(m_identify_buffer[63]); }
	int ultra_dma_mode() { return bit_to_mode(m_identify_buffer[88]); }
	void read_buffer_empty();
	void update_irq();
	void write_buffer_full();
	void start_diagnostic();
	void finished_diagnostic();
	void finished_busy(int32_t param);
	void clear_dma_modes();
	bool set_dma_mode(int word);

	// ---- device_ata_mass_storage_device_interface (the overrides of the hle virtuals)
	int read_sector(uint64_t lba, void *buffer);
	int write_sector(uint64_t lba, const void *buffer);
	attotime seek_time();
	void ide_build_identify_device();
	void process_buffer();
	void fill_buffer();
	void process_command();
	void finished_command();
	void perform_diagnostic();
	void signature();
	uint64_t lba_address();
	uint32_t sectors_remaining();
	bool is_lba48();
	void set_geometry(uint16_t sectors, uint8_t heads) { m_num_sectors = sectors; m_num_heads = heads; }
	void finished_read();
	void finished_write();
	void next_sector();
	void security_error();
	void read_first_sector();
	void soft_reset();

	// ---- ide_hdd_device_base
	void device_reset();
	uint8_t calculate_status();

	msched::scheduler &m_sched;
	SectorMap *m_overlay;

	attotime MINIMUM_COMMAND_TIME = attotime::from_usec(10);

	std::vector<uint8_t> m_buffer;
	uint16_t m_buffer_offset = 0;
	uint16_t m_buffer_size = 0;
	uint8_t m_error = 0;
	uint8_t m_feature = 0;
	uint8_t m_sector_count = 0;
	uint8_t m_sector_count_hob = 0;
	uint8_t m_sector_number = 0;
	uint8_t m_sector_number_hob = 0;
	uint8_t m_cylinder_low = 0;
	uint8_t m_cylinder_low_hob = 0;
	uint8_t m_cylinder_high = 0;
	uint8_t m_cylinder_high_hob = 0;
	uint8_t m_device_head = 0;
	uint8_t m_status = 0;
	uint8_t m_command = 0;
	uint8_t m_device_control = 0;
	uint16_t m_identify_buffer[256] = {};
	bool m_revert_to_defaults = true;
	bool m_8bit_data_transfers = false;

	int m_csel = 0, m_daspin = 0, m_daspout = 0, m_dmack = 0, m_dmarq = 0, m_irq = 0, m_pdiagin = 0, m_pdiagout = 0;
	bool m_single_device = false;
	bool m_resetting = false;
	msched::timer *m_busy_timer = nullptr;
	msched::timer *m_buffer_empty_timer = nullptr;

	int m_can_identify_device = 0;
	uint32_t m_num_cylinders = 0;
	uint16_t m_num_sectors = 0;
	uint8_t m_num_heads = 0;
	uint64_t m_cur_lba = 0;
	uint16_t m_block_count = 0;
	uint16_t m_sectors_until_int = 0;
	uint32_t m_sectors_remaining = 0;
	uint8_t m_master_password_enable = 0;
	uint8_t m_user_password_enable = 0;
	const uint8_t *m_master_password = nullptr;
	const uint8_t *m_user_password = nullptr;
	attotime m_dma_transfer_time;

	msched::timer *m_last_status_timer = nullptr;
};

#define TIME_PER_SECTOR_WRITE               (attotime::from_usec(100))
#define TIME_PER_ROTATION                   (attotime::from_hz(5400/60))
#define TIME_BETWEEN_SECTORS                (attotime::from_nsec(400))
#define TIME_FULL_STROKE_SEEK               (attotime::from_usec(13000))
#define TIME_AVERAGE_ROTATIONAL_LATENCY     (attotime::from_usec(1300))
#define DETECT_DEVICE1_TIME                 (attotime::from_msec(2))
#define DEVICE1_PDIAG_TIME                  (attotime::from_msec(2))
#define DIAGNOSTIC_TIME                     (attotime::from_msec(2))

static inline void put_u16le(uint8_t *p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
static inline void put_u32be(uint8_t *p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }

AtaHdd::AtaHdd(msched::scheduler &s, SectorMap *overlay, attotime dma_transfer_time)
	: m_sched(s), m_overlay(overlay), m_dma_transfer_time(dma_transfer_time)
{
	// interface_post_start
	m_buffer.resize(IDE_DISK_SECTOR_SIZE);
	m_busy_timer = m_sched.timer_alloc([this](int32_t p) { busy_tick(p); });
	m_buffer_empty_timer = m_sched.timer_alloc([this](int32_t p) { empty_tick(p); });
	// ide_hdd_device_base::device_start
	m_last_status_timer = m_sched.timer_alloc(nullptr);
}

void AtaHdd::reset()
{
	device_reset();

	// device_ata_hle_interface::interface_post_reset
	set_dasp(CLEAR_LINE);
	set_dmarq(CLEAR_LINE);
	set_irq(CLEAR_LINE);
	set_pdiag(CLEAR_LINE);

	m_status = 0;
	m_device_control = 0;
	m_resetting = true;

	if (m_csel == 0)
		start_busy(DETECT_DEVICE1_TIME, PARAM_DETECT_DEVICE1);
	else
	{
		set_dasp(ASSERT_LINE);
		soft_reset();
	}
}

// ---- device_ata_hle_interface --------------------------------------------------------------------------------------

void AtaHdd::hle_soft_reset()
{
	m_buffer_offset = 0;
	m_buffer_size = 0;
	m_status = 0;

	m_status &= ~IDE_STATUS_DRDY;

	start_busy(DIAGNOSTIC_TIME, PARAM_DIAGNOSTIC);
}

void AtaHdd::busy_tick(int32_t param)
{
	m_status &= ~IDE_STATUS_BSY;
	finished_busy(param);
}

void AtaHdd::empty_tick(int32_t)
{
	m_buffer_empty_timer->enable(false);
	fill_buffer();
}

void AtaHdd::finished_busy(int32_t param)
{
	switch (param)
	{
	case PARAM_DETECT_DEVICE1:
		m_single_device = (m_daspin == CLEAR_LINE);
		soft_reset();
		break;

	case PARAM_DIAGNOSTIC:
		start_diagnostic();
		break;

	case PARAM_WAIT_FOR_PDIAG:
		m_error |= IDE_ERROR_DIAGNOSTIC_DEVICE1_FAILED;
		finished_diagnostic();
		break;

	case PARAM_COMMAND:
		finished_command();
		break;
	}
}

void AtaHdd::hle_process_command()
{
	switch (m_command)
	{
	case IDE_COMMAND_DIAGNOSTIC:
		start_busy(DIAGNOSTIC_TIME, PARAM_COMMAND);
		break;

	case IDE_COMMAND_SET_FEATURES:
		start_busy(MINIMUM_COMMAND_TIME, PARAM_COMMAND);
		break;

	case IDE_COMMAND_CACHE_FLUSH:
		start_busy(MINIMUM_COMMAND_TIME, PARAM_COMMAND);
		break;

	default:
		m_status |= IDE_STATUS_ERR;
		if (is_packet_device())
			m_status |= IDE_STATUS_DRDY;
		m_error = IDE_ERROR_ABRT;
		set_irq(ASSERT_LINE);
		break;
	}
}

void AtaHdd::hle_finished_command()
{
	switch (m_command)
	{
	case IDE_COMMAND_DIAGNOSTIC:
		start_diagnostic();

		if (m_csel == 0)
			set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_SET_FEATURES:
		if (!set_features())
		{
			m_status |= IDE_STATUS_ERR;
			m_error = IDE_ERROR_ABRT;
		}
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_CACHE_FLUSH:
		set_irq(ASSERT_LINE);
		break;

	default:
		break;
	}
}

void AtaHdd::clear_dma_modes()
{
	m_identify_buffer[62] &= 0xff;
	m_identify_buffer[63] &= 0xff;
	m_identify_buffer[88] &= 0xff;
}

bool AtaHdd::set_dma_mode(int word)
{
	if ((m_identify_buffer[word] >> (m_sector_count & 7)) & 1)
	{
		clear_dma_modes();

		m_identify_buffer[word] |= 0x100 << (m_sector_count & 7);
		return true;
	}

	return false;
}

bool AtaHdd::set_features()
{
	switch (m_feature)
	{
	case IDE_SET_FEATURES_ENABLE_8BIT_DATA_TRANSFERS:
		m_8bit_data_transfers = true;
		return true;

	case IDE_SET_FEATURES_TRANSFER_MODE:
		switch (m_sector_count & IDE_TRANSFER_TYPE_MASK)
		{
		case IDE_TRANSFER_TYPE_PIO_DEFAULT:
			switch (m_sector_count & 7)
			{
			case 0:
			case 1:
				return true;
			}
			break;

		case IDE_TRANSFER_TYPE_PIO_FLOW_CONTROL:
			switch (m_sector_count & 7)
			{
			case 0:
			case 1:
			case 2:
				return true;

			default:
				if ((m_identify_buffer[64] >> ((m_sector_count & 7) - 3)) & 1)
				{
					clear_dma_modes();
					return true;
				}
			}
			break;

		case IDE_TRANSFER_TYPE_SINGLE_WORD_DMA:
			return set_dma_mode(62);

		case IDE_TRANSFER_TYPE_MULTI_WORD_DMA:
			return set_dma_mode(63);

		case IDE_TRANSFER_TYPE_ULTRA_DMA:
			return set_dma_mode(88);
		}
		break;

	case IDE_SET_FEATURES_DISABLE_REVERTING_TO_POWER_ON_DEFAULTS:
		m_revert_to_defaults = false;
		return true;

	case IDE_SET_FEATURES_DISABLE_8BIT_DATA_TRANSFERS:
		m_8bit_data_transfers = false;
		return true;

	case IDE_SET_FEATURES_ENABLE_REVERTING_TO_POWER_ON_DEFAULTS:
		m_revert_to_defaults = true;
		return true;

	case IDE_SET_FEATURES_ENABLE_ECC:
	case IDE_SET_FEATURES_ENABLE_RETRIES:
	case IDE_SET_FEATURES_DISABLE_READ_LOOK_AHEAD:
	case IDE_SET_FEATURES_ENABLE_READ_LOOK_AHEAD:
		// not actually handled, but reply as if we did
		return true;
	}

	return false;
}

int AtaHdd::bit_to_mode(uint16_t word)
{
	switch (word >> 8)
	{
	case 0x01: return 0;
	case 0x02: return 1;
	case 0x04: return 2;
	case 0x08: return 3;
	case 0x10: return 4;
	case 0x20: return 5;
	case 0x40: return 6;
	case 0x80: return 7;
	}

	return -1;
}

// MAME's read_data/write_data get mem_mask ~0 from every caller here (command_r/dma_r), so the 16-bit size applies
// unless 8-bit transfers were enabled.
void AtaHdd::read_data(uint16_t &data)
{
	const size_t size = !m_8bit_data_transfers ? 2 : 1;
	set_lo(data, m_buffer[m_buffer_offset]);
	if (size == 2) set_hi(data, m_buffer[m_buffer_offset + 1]);

	m_buffer_offset += uint16_t(size);
	if (m_buffer_offset >= m_buffer_size)
		read_buffer_empty();
}

void AtaHdd::write_data(uint16_t data)
{
	m_buffer[m_buffer_offset++] = uint8_t(data);
	if (!m_8bit_data_transfers)
		m_buffer[m_buffer_offset++] = uint8_t(data >> 8);

	if (m_buffer_offset >= m_buffer_size)
		write_buffer_full();
}

void AtaHdd::update_irq()
{
	if (device_selected() && (m_device_control & IDE_DEVICE_CONTROL_NIEN) == 0)
		irq_out(m_irq);
	else
		irq_out(CLEAR_LINE);
}

void AtaHdd::start_busy(const attotime &time, int32_t param)
{
	m_status |= IDE_STATUS_BSY;
	m_busy_timer->adjust(time, param);
}

void AtaHdd::stop_busy()
{
	m_status &= ~IDE_STATUS_BSY;
	m_busy_timer->adjust(attotime::never);   // (param becomes 0 = PARAM_RESET, as in MAME)
}

void AtaHdd::read_buffer_empty()
{
	m_buffer_offset = 0;

	m_status &= ~IDE_STATUS_DRQ;
	set_dmarq(CLEAR_LINE);

	if (ultra_dma_mode() >= 0)
	{
		m_buffer_empty_timer->enable(true);
		m_buffer_empty_timer->adjust(attotime::zero);
	}
	else
		fill_buffer();
}

void AtaHdd::write_buffer_full()
{
	m_buffer_offset = 0;

	m_status &= ~IDE_STATUS_DRQ;
	set_dmarq(CLEAR_LINE);

	process_buffer();
}

void AtaHdd::start_diagnostic()
{
	m_error = IDE_ERROR_DIAGNOSTIC_FAILED;

	perform_diagnostic();

	if (m_csel == 1 && m_error == IDE_ERROR_DIAGNOSTIC_PASSED)
		set_pdiag(ASSERT_LINE);

	if (m_csel == 0 && !m_single_device && m_pdiagin == CLEAR_LINE)
		start_busy(DEVICE1_PDIAG_TIME, PARAM_WAIT_FOR_PDIAG);
	else
		finished_diagnostic();
}

void AtaHdd::finished_diagnostic()
{
	m_resetting = false;

	if (!is_packet_device() && is_ready())
		m_status |= IDE_STATUS_DRDY;

	signature();
}

void AtaHdd::set_dmack_in(int state)
{
	if (state && !m_dmack && single_word_dma_mode() >= 0)
		set_dmarq(CLEAR_LINE);

	m_dmack = state;
}

void AtaHdd::set_pdiag_in(int state)
{
	m_pdiagin = state;

	if (m_pdiagin == ASSERT_LINE && m_busy_timer->param() == PARAM_WAIT_FOR_PDIAG)
	{
		stop_busy();
		finished_diagnostic();
	}
}

void AtaHdd::dma_r(uint16_t &data)
{
	if (device_selected())
	{
		if (!m_dmack)
			;
		else if (m_dmarq && single_word_dma_mode() >= 0)
			;
		else if (!m_dmarq && multi_word_dma_mode() >= 0)
			;
		else if (!m_dmarq && ultra_dma_mode() >= 0)
			;
		else if (m_status & IDE_STATUS_BSY)
			;
		else if (!(m_status & IDE_STATUS_DRQ))
			;
		else
		{
			read_data(data);

			if ((m_status & IDE_STATUS_DRQ) && single_word_dma_mode() >= 0)
				set_dmarq(ASSERT_LINE);
		}
	}
}

void AtaHdd::command_r(uint32_t offset, uint16_t &data)
{
	if (device_selected() || (m_single_device && always_respond()))
	{
		if (m_dmack)
		{
		}
		else if ((m_status & IDE_STATUS_BSY) && offset != IDE_CS0_DATA_RW && !is_packet_device())
		{
			set_lo(data, device_selected() ? calculate_status() : 0);
		}
		else
		{
			switch (offset)
			{
			case IDE_CS0_DATA_RW:
				if (device_selected())
				{
					if (m_status & IDE_STATUS_BSY)
						;
					else if (!(m_status & IDE_STATUS_DRQ))
						;
					else
						read_data(data);
				}
				break;

			case IDE_CS0_ERROR_R:
				set_lo(data, m_error);
				break;

			case IDE_CS0_SECTOR_COUNT_RW:
				set_lo(data, is_hob() ? m_sector_count_hob : m_sector_count);
				break;

			case IDE_CS0_SECTOR_NUMBER_RW:
				set_lo(data, is_hob() ? m_sector_number_hob : m_sector_number);
				break;

			case IDE_CS0_CYLINDER_LOW_RW:
				set_lo(data, is_hob() ? m_cylinder_low_hob : m_cylinder_low);
				break;

			case IDE_CS0_CYLINDER_HIGH_RW:
				set_lo(data, is_hob() ? m_cylinder_high_hob : m_cylinder_high);
				break;

			case IDE_CS0_DEVICE_HEAD_RW:
				set_lo(data, m_device_head);
				break;

			case IDE_CS0_STATUS_R:
				set_lo(data, device_selected() ? calculate_status() : 0);
				if (device_selected())
					set_irq(CLEAR_LINE);
				break;

			default:
				break;
			}
		}
	}
}

bool AtaHdd::is_hob()
{
	return (m_device_control & IDE_DEVICE_CONTROL_HOB) && (m_identify_buffer[83] & COMMAND_SET_SUPPORTED_LBA48);
}

void AtaHdd::control_r(uint32_t offset, uint16_t &data)
{
	if (device_selected() || (m_single_device && always_respond()))
	{
		if (m_dmack)
		{
		}
		else
		{
			switch (offset)
			{
			case IDE_CS1_ALTERNATE_STATUS_R:
				set_lo(data, device_selected() ? calculate_status() : 0);
				break;

			case IDE_CS1_ACTIVE_STATUS:
				set_lo(data, device_selected() ? 1 : 0);
				break;

			default:
				break;
			}
		}
	}
}

void AtaHdd::dma_w(uint16_t data)
{
	if (device_selected())
	{
		if (!m_dmack)
			;
		else if (m_dmarq && single_word_dma_mode() >= 0)
			;
		else if (!m_dmarq && multi_word_dma_mode() >= 0)
			;
		else if (!m_dmarq && ultra_dma_mode() >= 0)
			;
		else if (m_status & IDE_STATUS_BSY)
			;
		else if (!(m_status & IDE_STATUS_DRQ))
			;
		else
		{
			write_data(data);

			if ((m_status & IDE_STATUS_DRQ) && single_word_dma_mode() >= 0)
				set_dmarq(ASSERT_LINE);
		}
	}
}

void AtaHdd::command_w(uint32_t offset, uint16_t data)
{
	if ((m_status & IDE_STATUS_DRQ) && offset != IDE_CS0_DATA_RW && (offset != IDE_CS0_DEVICE_HEAD_RW || data != m_device_head))
	{
		// aborted after m_buffer_offset bytes
		stop_busy();
		m_status &= ~IDE_STATUS_DRQ;
		set_dmarq(CLEAR_LINE);
		m_status |= IDE_STATUS_ERR;
		m_error = IDE_ERROR_ABRT;
	}

	if ((m_status & IDE_STATUS_BSY) && !(is_packet_device() && offset == IDE_CS0_COMMAND_W && (data & 0xff) == IDE_COMMAND_DEVICE_RESET))
		;   // ignored BSY
	else if (m_dmack)
		;   // ignored DMACK
	else
	{
		switch (offset)
		{
		case IDE_CS0_DATA_RW:
			if (device_selected())
			{
				if (m_status & IDE_STATUS_DRQ)
					write_data(data);
			}
			break;

		case IDE_CS0_FEATURE_W:
			m_feature = uint8_t(data);
			break;

		case IDE_CS0_SECTOR_COUNT_RW:
			m_sector_count_hob = m_sector_count;
			m_sector_count = uint8_t(data);
			break;

		case IDE_CS0_SECTOR_NUMBER_RW:
			m_sector_number_hob = m_sector_number;
			m_sector_number = uint8_t(data);
			break;

		case IDE_CS0_CYLINDER_LOW_RW:
			m_cylinder_low_hob = m_cylinder_low;
			m_cylinder_low = uint8_t(data);
			break;

		case IDE_CS0_CYLINDER_HIGH_RW:
			m_cylinder_high_hob = m_cylinder_high;
			m_cylinder_high = uint8_t(data);
			break;

		case IDE_CS0_DEVICE_HEAD_RW:
		{
			const bool drv_changed = ((m_device_head ^ data) & IDE_DEVICE_HEAD_DRV) != 0;
			m_device_head = uint8_t(data);

			if (drv_changed)
				update_irq();
			break;
		}

		case IDE_CS0_COMMAND_W:
			if (device_selected() || m_command == IDE_COMMAND_DIAGNOSTIC)
			{
				m_command = uint8_t(data);
				m_buffer_offset = 0;
				m_status &= ~IDE_STATUS_ERR;
				m_error = IDE_ERROR_NONE;

				set_irq(CLEAR_LINE);
				set_dasp(CLEAR_LINE);

				process_command();
			}
			break;

		default:
			break;
		}
	}
}

void AtaHdd::control_w(uint32_t offset, uint16_t data)
{
	if (m_dmack)
		;   // ignored DMACK
	else
	{
		switch (offset)
		{
		case IDE_CS1_DEVICE_CONTROL_W:
		{
			const uint8_t old = m_device_control;
			m_device_control = uint8_t(data);

			if ((m_device_control ^ old) & IDE_DEVICE_CONTROL_NIEN)
				update_irq();

			if ((m_device_control ^ old) & IDE_DEVICE_CONTROL_SRST)
			{
				if (m_device_control & IDE_DEVICE_CONTROL_SRST)
				{
					if (m_resetting)
						;   // ignored RESET
					else
					{
						set_dasp(CLEAR_LINE);
						set_dmarq(CLEAR_LINE);
						set_irq(CLEAR_LINE);
						set_pdiag(CLEAR_LINE);

						start_busy(attotime::never, PARAM_RESET);
					}
				}
				else if (m_busy_timer->param() == PARAM_RESET)
					soft_reset();
			}
			break;
		}

		default:
			break;
		}
	}
}

void AtaHdd::identify(uint32_t word_offset, size_t word_length, std::string_view s)
{
	for (size_t i = 0, p = 0; i < word_length; i++)
	{
		m_identify_buffer[i + word_offset] = uint16_t((p < s.length() ? uint8_t(s[p++]) : ' ') << 8);
		m_identify_buffer[i + word_offset] |= p < s.length() ? uint8_t(s[p++]) : ' ';
	}
}

// ---- device_ata_mass_storage_device_interface ----------------------------------------------------------------------

uint64_t AtaHdd::lba_address()
{
	/* LBA direct? */
	if (m_device_head & IDE_DEVICE_HEAD_L)
	{
		return ((is_lba48() ?
			((uint64_t)m_cylinder_high_hob << 16) | ((uint64_t)m_cylinder_low_hob << 8) | m_sector_number_hob : m_device_head & IDE_DEVICE_HEAD_HS) << 24) |
			((uint64_t)m_cylinder_high << 16) | ((uint64_t)m_cylinder_low << 8) | m_sector_number;
	}

	/* standard CHS */
	else
		return (((((m_cylinder_high << 8) | m_cylinder_low) * m_num_heads) + (m_device_head & IDE_DEVICE_HEAD_HS)) * m_num_sectors) + m_sector_number - 1;
}

uint32_t AtaHdd::sectors_remaining()
{
	if (is_lba48())
		return (m_sector_count_hob || m_sector_count) ? (m_sector_count_hob << 8) | m_sector_count : 0x10000;

	return m_sector_count ? m_sector_count : 0x100;
}

bool AtaHdd::is_lba48()
{
	return m_command == IDE_COMMAND_READ_SECTORS_EXT ||
		m_command == IDE_COMMAND_READ_DMA_EXT ||
		m_command == IDE_COMMAND_READ_MULTIPLE_EXT ||
		m_command == IDE_COMMAND_WRITE_SECTORS_EXT ||
		m_command == IDE_COMMAND_WRITE_DMA_EXT ||
		m_command == IDE_COMMAND_WRITE_MULTIPLE_EXT ||
		m_command == IDE_COMMAND_VERIFY_SECTORS_EXT;
}

void AtaHdd::ide_build_identify_device()
{
	std::memset(m_identify_buffer, 0, sizeof(m_identify_buffer));
	// (MAME multiplies in 32 bits: m_num_cylinders is uint32_t, the heads/sectors promote to int)
	uint64_t total_sectors = uint32_t(m_num_cylinders * m_num_heads * m_num_sectors);

	/* basic geometry */
	m_identify_buffer[0] = 0x045a;                     /*  0: configuration bits */
	m_identify_buffer[1] = uint16_t(m_num_cylinders);  /*  1: logical cylinders */
	m_identify_buffer[2] = 0;                          /*  2: reserved */
	m_identify_buffer[3] = m_num_heads;                /*  3: logical heads */
	m_identify_buffer[4] = 0;                          /*  4: vendor specific (obsolete) */
	m_identify_buffer[5] = 0;                          /*  5: vendor specific (obsolete) */
	m_identify_buffer[6] = m_num_sectors;              /*  6: logical sectors per logical track */
	m_identify_buffer[7] = 0;                          /*  7: vendor-specific */
	m_identify_buffer[8] = 0;                          /*  8: vendor-specific */
	m_identify_buffer[9] = 0;                          /*  9: vendor-specific */
	identify(10, 10, "00000000000000000000");          /* 10-19: serial number */
	m_identify_buffer[20] = 0;                         /* 20: vendor-specific */
	m_identify_buffer[21] = 0;                         /* 21: vendor-specific */
	m_identify_buffer[22] = 4;                         /* 22: # of vendor-specific bytes on read/write long commands */
	identify(23, 4, "1.0");                            /* 23-26: firmware revision */
	identify(27, 20, "MAME    Virtual Hard Disk");     /* 27-46: model number */
	m_identify_buffer[47] = 0x8010;                    /* 47: read/write multiple support, value from Seagate Quantum Fireball */
	m_identify_buffer[48] = 0;                         /* 48: reserved */
	m_identify_buffer[49] = 0x0f03;                    /* 49: capabilities */
	m_identify_buffer[50] = 0;                         /* 50: reserved */
	m_identify_buffer[51] = 2;                         /* 51: PIO data transfer cycle timing mode */
	m_identify_buffer[52] = 2;                         /* 52: single word DMA transfer cycle timing mode */
	m_identify_buffer[53] = 3;                         /* 53: field validity */

	if (total_sectors >= 16514064)
	{
		/// CHS limit
		m_identify_buffer[1] = 16383;                  /*  1: logical cylinders */
		m_identify_buffer[3] = 16;                     /*  3: logical heads */
		m_identify_buffer[6] = 63;                     /*  6: logical sectors per logical track */
		m_identify_buffer[54] = 16383;                 /* 54: number of current logical cylinders */
		m_identify_buffer[55] = 16;                    /* 55: number of current logical heads */
		m_identify_buffer[56] = 63;                    /* 56: number of current logical sectors per track */
		m_identify_buffer[57] = 16514064 & 0xffff;     /* 57-58: current capacity in sectors (ATA-1 through ATA-5; obsoleted in ATA-6) */
		m_identify_buffer[58] = 16514064 >> 16;
	}
	else
	{
		m_identify_buffer[54] = uint16_t(m_num_cylinders); /* 54: number of current logical cylinders */
		m_identify_buffer[55] = m_num_heads;           /* 55: number of current logical heads */
		m_identify_buffer[56] = m_num_sectors;         /* 56: number of current logical sectors per track */
		m_identify_buffer[57] = uint16_t(total_sectors & 0xffff); /* 57-58: current capacity in sectors */
		m_identify_buffer[58] = uint16_t(total_sectors >> 16);
	}

	m_identify_buffer[59] = 0;                         /* 59: multiple sector timing */

	if (total_sectors > 0xfffffffULL)
	{
		m_identify_buffer[60] = 0xfffffffULL & 0xffff;
		m_identify_buffer[61] = 0xfffffffULL >> 16;
	}
	else
	{
		m_identify_buffer[60] = uint16_t(total_sectors & 0xffff); /* 60-61: total user addressable sectors for LBA mode */
		m_identify_buffer[61] = uint16_t(total_sectors >> 16);
	}

	m_identify_buffer[62] = 0x0007;                    /* 62: single word dma transfer */
	m_identify_buffer[63] = 0x0407;                    /* 63: multiword DMA transfer */
	m_identify_buffer[64] = 0x0003;                    /* 64: flow control PIO transfer modes supported */
	m_identify_buffer[65] = 0x78;                      /* 65: minimum multiword DMA transfer cycle time per word */
	m_identify_buffer[66] = 0x78;                      /* 66: mfr's recommended multiword DMA transfer cycle time */
	m_identify_buffer[67] = 0x014d;                    /* 67: minimum PIO transfer cycle time without flow control */
	m_identify_buffer[68] = 0x78;                      /* 68: minimum PIO transfer cycle time with IORDY */
	// 69..99 zero
	if (total_sectors > 0xfffffffULL)
		m_identify_buffer[83] |= COMMAND_SET_SUPPORTED_LBA48;

	if (m_identify_buffer[83] & COMMAND_SET_SUPPORTED_LBA48)
	{
		m_identify_buffer[100] = uint16_t(total_sectors & 0xffff); /* 100-103: maximum 48-bit LBA */
		m_identify_buffer[101] = uint16_t(total_sectors >> 16);
		m_identify_buffer[102] = uint16_t(total_sectors >> 32);
		m_identify_buffer[103] = uint16_t(total_sectors >> 48);
	}
	// 104..255 zero
}

void AtaHdd::soft_reset()
{
	hle_soft_reset();

	m_cur_lba = 0;
	m_status |= IDE_STATUS_DSC;

	m_master_password_enable = (m_master_password != nullptr);
	m_user_password_enable = (m_user_password != nullptr);
}

void AtaHdd::perform_diagnostic()
{
	if (m_can_identify_device)
		m_error = IDE_ERROR_DIAGNOSTIC_PASSED;
}

void AtaHdd::signature()
{
	m_sector_count = 1;
	m_sector_number = 1;
	m_cylinder_low = 0;
	m_cylinder_high = 0;
	m_device_head = 0;
}

void AtaHdd::finished_command()
{
	const int total_sectors = int(m_num_cylinders * m_num_heads * m_num_sectors);

	switch (m_command)
	{
	case IDE_COMMAND_IDENTIFY_DEVICE:
		if (m_can_identify_device)
		{
			for (int w = 0; w < 256; w++)
				put_u16le(&m_buffer[w * 2], m_identify_buffer[w]);

			m_status |= IDE_STATUS_DRQ;
		}
		else
		{
			m_status |= IDE_STATUS_ERR;
			m_error = IDE_ERROR_NONE;
		}

		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_SET_CONFIG:
		set_geometry(m_sector_count ? m_sector_count : 0x100, (m_device_head & IDE_DEVICE_HEAD_HS) + 1);
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_READ_SECTORS:
	case IDE_COMMAND_READ_SECTORS_EXT:
	case IDE_COMMAND_READ_SECTORS_NORETRY:
	case IDE_COMMAND_READ_MULTIPLE:
	case IDE_COMMAND_READ_MULTIPLE_EXT:
	case IDE_COMMAND_VERIFY_SECTORS:
	case IDE_COMMAND_VERIFY_SECTORS_EXT:
	case IDE_COMMAND_VERIFY_SECTORS_NORETRY:
	case IDE_COMMAND_READ_DMA:
	case IDE_COMMAND_READ_DMA_EXT:
	case IDE_COMMAND_READ_BUFFER:
		finished_read();
		break;

	case IDE_COMMAND_WRITE_SECTORS:
	case IDE_COMMAND_WRITE_SECTORS_EXT:
	case IDE_COMMAND_WRITE_SECTORS_NORETRY:
	case IDE_COMMAND_WRITE_MULTIPLE:
	case IDE_COMMAND_WRITE_MULTIPLE_EXT:
	case IDE_COMMAND_WRITE_DMA:
	case IDE_COMMAND_WRITE_DMA_EXT:
	case IDE_COMMAND_WRITE_BUFFER:
		finished_write();
		break;

	case IDE_COMMAND_RECALIBRATE:
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_READ_NATIVE_MAX_ADDRESS:
		put_u32be(&m_buffer[0], uint32_t(total_sectors));
		set_irq(ASSERT_LINE);
		break;

	default:
		hle_finished_command();
		break;
	}
}

void AtaHdd::next_sector()
{
	uint8_t cur_head = m_device_head & IDE_DEVICE_HEAD_HS;

	/* LBA direct? */
	if (m_device_head & IDE_DEVICE_HEAD_L)
	{
		m_sector_number++;
		if (m_sector_number == 0)
		{
			m_cylinder_low++;
			if (m_cylinder_low == 0)
			{
				m_cylinder_high++;
				if (m_cylinder_high == 0)
					cur_head++;
			}
		}
	}

	/* standard CHS */
	else
	{
		/* sectors are 1-based */
		m_sector_number++;
		if (m_sector_number > m_num_sectors)
		{
			/* heads are 0 based */
			m_sector_number = 1;
			cur_head++;
			if (cur_head >= m_num_heads)
			{
				cur_head = 0;
				m_cylinder_low++;
				if (m_cylinder_low == 0)
					m_cylinder_high++;
			}
		}
	}

	m_device_head = uint8_t((m_device_head & ~IDE_DEVICE_HEAD_HS) | cur_head);

	m_cur_lba = lba_address();
}

void AtaHdd::security_error()
{
	/* set error state */
	m_status |= IDE_STATUS_ERR;
	m_error = IDE_ERROR_ABRT;
}

attotime AtaHdd::seek_time()
{
	const int sectors_per_cylinder = m_num_heads * m_num_sectors;

	if (sectors_per_cylinder == 0 || m_num_cylinders == 0)
		return attotime::zero;

	const uint64_t new_lba = lba_address();
	const int64_t old_cylinder = int64_t(m_cur_lba / sectors_per_cylinder);
	const int64_t new_cylinder = int64_t(new_lba / sectors_per_cylinder);
	const int64_t diff = std::abs(old_cylinder - new_cylinder);

	m_cur_lba = new_lba;

	if (diff == 0)
		return TIME_BETWEEN_SECTORS;

	const attotime seek = (TIME_FULL_STROKE_SEEK * uint32_t(diff)) / m_num_cylinders;

	return seek + TIME_AVERAGE_ROTATIONAL_LATENCY;
}

void AtaHdd::fill_buffer()
{
	switch (m_command)
	{
	case IDE_COMMAND_IDENTIFY_DEVICE:
		break;

	case IDE_COMMAND_READ_MULTIPLE:
	case IDE_COMMAND_READ_MULTIPLE_EXT:
		/* if there is more data to read, keep going */
		if (m_sectors_remaining > 0)
		{
			m_sectors_remaining--;
			m_sector_count = uint8_t(m_sectors_remaining);
			m_sector_count_hob = uint8_t(m_sectors_remaining >> 8);
		}

		if (m_sectors_remaining > 0)
		{
			// Read the next sector with no delay
			finished_read();
		}
		break;

	case IDE_COMMAND_READ_BUFFER:
		set_irq(ASSERT_LINE);
		break;

	default:
		/* if there is more data to read, keep going */
		if (m_sectors_remaining > 0)
		{
			m_sectors_remaining--;
			m_sector_count = uint8_t(m_sectors_remaining);
			m_sector_count_hob = uint8_t(m_sectors_remaining >> 8);
		}

		if (m_sectors_remaining > 0)
		{
			set_irq(CLEAR_LINE);
			set_dasp(ASSERT_LINE);
			if (m_command == IDE_COMMAND_READ_DMA || m_command == IDE_COMMAND_READ_DMA_EXT)
				start_busy(TIME_BETWEEN_SECTORS + m_dma_transfer_time, PARAM_COMMAND);
			else
				start_busy(TIME_BETWEEN_SECTORS, PARAM_COMMAND);
		}
		break;
	}
}

void AtaHdd::finished_read()
{
	const uint64_t lba = lba_address();
	int read_status;

	set_dasp(CLEAR_LINE);

	/* now do the read */
	if (m_command == IDE_COMMAND_READ_BUFFER)
		read_status = 1;
	else
		read_status = read_sector(lba, &m_buffer[0]);

	/* if we succeeded, advance to the next sector and set the nice bits */
	if (read_status)
	{
		/* advance the pointers, unless this is the last sector */
		/* Gauntlet: Dark Legacy checks to make sure we stop on the last sector */
		if (m_sectors_remaining != 1)
			next_sector();

		/* signal an interrupt, IDE_COMMAND_READ_MULTIPLE & IDE_COMMAND_READ_MULTIPLE_EXT sets the interrupt at the start the block */
		if (--m_sectors_until_int == 0 || (m_sectors_remaining == 1 && m_command != IDE_COMMAND_READ_MULTIPLE && m_command != IDE_COMMAND_READ_MULTIPLE_EXT))
		{
			m_sectors_until_int = ((m_command == IDE_COMMAND_READ_MULTIPLE || m_command == IDE_COMMAND_READ_MULTIPLE_EXT) ? m_block_count : 1);
			set_irq(ASSERT_LINE);
		}

		/* if we're just verifying we can read the next sector */
		if (m_command == IDE_COMMAND_VERIFY_SECTORS ||
			m_command == IDE_COMMAND_VERIFY_SECTORS_EXT ||
			m_command == IDE_COMMAND_VERIFY_SECTORS_NORETRY)
		{
			read_buffer_empty();
		}
		else
		{
			m_status |= IDE_STATUS_DRQ;

			if (m_command == IDE_COMMAND_READ_DMA || m_command == IDE_COMMAND_READ_DMA_EXT)
				set_dmarq(ASSERT_LINE);
		}
	}
	else
	{
		/* set the error flag and the error */
		m_status |= IDE_STATUS_ERR;
		m_error = IDE_ERROR_BAD_SECTOR;

		/* signal an interrupt */
		set_irq(ASSERT_LINE);
	}
}

void AtaHdd::read_first_sector()
{
	if (m_master_password_enable || m_user_password_enable)
	{
		security_error();
	}
	else
	{
		set_dasp(ASSERT_LINE);

		if (m_command == IDE_COMMAND_READ_BUFFER)
		{
			// don't call seek_time() here (that will trash m_cur_lba), just give a nominal delay
			start_busy(TIME_BETWEEN_SECTORS, PARAM_COMMAND);
		}
		else
		{
			start_busy(seek_time(), PARAM_COMMAND);
		}
	}
}

void AtaHdd::process_buffer()
{
	if (m_command == IDE_COMMAND_SECURITY_UNLOCK)
	{
		const uint8_t *password = (m_buffer[0] & IDE_SECURITY_UNLOCK_MASTER) ? m_master_password : m_user_password;

		if (password && std::memcmp(password, &m_buffer[2], 32) == 0)
		{
			if (m_buffer[0] & IDE_SECURITY_UNLOCK_MASTER)
				m_master_password_enable = 0;
			else
				m_user_password_enable = 0;
		}

		if (m_master_password_enable || m_user_password_enable)
			security_error();
	}
	else if (m_command == IDE_COMMAND_SECURITY_DISABLE_PASSWORD)
	{
		// unimplemented in MAME
	}
	else if (m_command == IDE_COMMAND_WRITE_BUFFER)
	{
		set_irq(ASSERT_LINE);
	}
	else
	{
		set_dasp(ASSERT_LINE);

		if (m_command == IDE_COMMAND_WRITE_MULTIPLE || m_command == IDE_COMMAND_WRITE_MULTIPLE_EXT)
		{
			if (m_sectors_until_int != 1)
			{
				/* ready to write now */
				finished_write();
			}
			else
			{
				/* set a timer to do the write */
				start_busy(TIME_PER_SECTOR_WRITE, PARAM_COMMAND);
			}
		}
		else
		{
			/* set a timer to do the write */
			start_busy(TIME_PER_SECTOR_WRITE, PARAM_COMMAND);
		}
	}
}

void AtaHdd::finished_write()
{
	const uint64_t lba = lba_address();
	int count;

	set_dasp(CLEAR_LINE);

	/* now do the write */
	if (m_command == IDE_COMMAND_WRITE_BUFFER)
		count = 1;
	else
		count = write_sector(lba, &m_buffer[0]);

	/* if we succeeded, advance to the next sector and set the nice bits */
	if (count == 1)
	{
		/* advance the pointers, unless this is the last sector */
		/* Gauntlet: Dark Legacy checks to make sure we stop on the last sector */
		if (m_sectors_remaining != 1)
			next_sector();

		/* signal an interrupt */
		if (--m_sectors_until_int == 0 || m_sectors_remaining == 1)
		{
			m_sectors_until_int = ((m_command == IDE_COMMAND_WRITE_MULTIPLE || m_command == IDE_COMMAND_WRITE_MULTIPLE_EXT) ? m_block_count : 1);
			set_irq(ASSERT_LINE);
		}

		/* signal an interrupt if there's more data needed */
		if (m_sectors_remaining > 0)
		{
			m_sectors_remaining--;
			m_sector_count = uint8_t(m_sectors_remaining);
			m_sector_count_hob = uint8_t(m_sectors_remaining >> 8);
		}

		if (m_sectors_remaining > 0)
		{
			m_status |= IDE_STATUS_DRQ;

			if (m_command == IDE_COMMAND_WRITE_DMA || m_command == IDE_COMMAND_WRITE_DMA_EXT)
				set_dmarq(ASSERT_LINE);
		}
	}

	/* if we got an error, we need to report it */
	else
	{
		/* set the error flag and the error */
		m_status |= IDE_STATUS_ERR;
		m_error = IDE_ERROR_BAD_SECTOR;

		/* signal an interrupt */
		set_irq(ASSERT_LINE);
	}
}

void AtaHdd::process_command()
{
	if (is_lba48() && !(m_identify_buffer[83] & COMMAND_SET_SUPPORTED_LBA48))
	{
		hle_process_command();
		return;
	}

	m_sectors_until_int = 0;
	m_buffer_size = IDE_DISK_SECTOR_SIZE;

	switch (m_command)
	{
	case IDE_COMMAND_READ_SECTORS:
	case IDE_COMMAND_READ_SECTORS_EXT:
	case IDE_COMMAND_READ_SECTORS_NORETRY:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = 1;
		read_first_sector();
		break;

	case IDE_COMMAND_READ_BUFFER:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = 1;
		m_buffer_offset = 0;
		read_first_sector();
		break;

	case IDE_COMMAND_READ_MULTIPLE:
	case IDE_COMMAND_READ_MULTIPLE_EXT:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = 1;
		read_first_sector();
		break;

	case IDE_COMMAND_VERIFY_SECTORS:
	case IDE_COMMAND_VERIFY_SECTORS_NORETRY:
	case IDE_COMMAND_VERIFY_SECTORS_EXT:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = uint16_t(m_sectors_remaining);
		read_first_sector();
		break;

	case IDE_COMMAND_READ_DMA:
	case IDE_COMMAND_READ_DMA_EXT:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = uint16_t(m_sectors_remaining);
		read_first_sector();
		break;

	case IDE_COMMAND_WRITE_SECTORS:
	case IDE_COMMAND_WRITE_SECTORS_EXT:
	case IDE_COMMAND_WRITE_SECTORS_NORETRY:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = 1;
		m_status |= IDE_STATUS_DRQ;
		break;

	case IDE_COMMAND_WRITE_BUFFER:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = 1;
		m_buffer_offset = 0;
		m_status |= IDE_STATUS_DRQ;
		break;

	case IDE_COMMAND_WRITE_MULTIPLE:
	case IDE_COMMAND_WRITE_MULTIPLE_EXT:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = m_block_count;
		m_status |= IDE_STATUS_DRQ;
		break;

	case IDE_COMMAND_WRITE_DMA:
	case IDE_COMMAND_WRITE_DMA_EXT:
		m_sectors_remaining = sectors_remaining();
		m_sectors_until_int = uint16_t(m_sectors_remaining);
		m_status |= IDE_STATUS_DRQ;
		set_dmarq(ASSERT_LINE);
		break;

	case IDE_COMMAND_SECURITY_UNLOCK:
		m_status |= IDE_STATUS_DRQ;
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_SECURITY_DISABLE_PASSWORD:
		m_status |= IDE_STATUS_DRQ;
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_IDENTIFY_DEVICE:
		start_busy(MINIMUM_COMMAND_TIME, PARAM_COMMAND);
		break;

	case IDE_COMMAND_RECALIBRATE:
		start_busy(MINIMUM_COMMAND_TIME, PARAM_COMMAND);
		break;

	case IDE_COMMAND_IDLE:
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_SET_CONFIG:
		start_busy(MINIMUM_COMMAND_TIME, PARAM_COMMAND);
		break;

	case IDE_COMMAND_SET_MAX:
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_SET_BLOCK_COUNT:
		m_block_count = m_sector_count ? m_sector_count : 0x100;
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_SEEK:
		set_irq(ASSERT_LINE);
		break;

	case IDE_COMMAND_READ_NATIVE_MAX_ADDRESS:
		start_busy(MINIMUM_COMMAND_TIME, PARAM_COMMAND);
		break;

	case IDE_COMMAND_IDLE_IMMEDIATE:
		set_irq(ASSERT_LINE);
		break;

	default:
		hle_process_command();
		break;
	}
}

// ---- ide_hdd_device_base -------------------------------------------------------------------------------------------

int AtaHdd::read_sector(uint64_t lba, void *buffer)
{
	if (!m_image)
		return 0;
	const uint32_t lba32 = uint32_t(lba);   // (hard_disk_file::read takes a uint32_t)
	if (uint64_t(lba32) >= m_image->logical_bytes() / IDE_DISK_SECTOR_SIZE)
		return 0;
	auto it = m_overlay->find(lba32);
	if (it != m_overlay->end())
	{
		std::memcpy(buffer, it->second.data(), IDE_DISK_SECTOR_SIZE);
		return 1;
	}
	return m_image->read_sector(lba32, static_cast<uint8_t *>(buffer)) ? 1 : 0;
}

int AtaHdd::write_sector(uint64_t lba, const void *buffer)
{
	if (!m_image)
		return 0;
	const uint32_t lba32 = uint32_t(lba);
	if (uint64_t(lba32) >= m_image->logical_bytes() / IDE_DISK_SECTOR_SIZE)
		return 0;
	std::memcpy((*m_overlay)[lba32].data(), buffer, IDE_DISK_SECTOR_SIZE);
	return 1;
}

void AtaHdd::device_reset()
{
	if (m_image && !m_can_identify_device)
	{
		uint32_t cyls = 0, heads = 0, secs = 0, bps = 0;
		if (m_image->geometry(cyls, heads, secs, bps) && bps == IDE_DISK_SECTOR_SIZE)
		{
			m_num_cylinders = cyls;
			m_num_sectors = uint16_t(secs);
			m_num_heads = uint8_t(heads);
		}

		// build the features page
		std::vector<uint8_t> ident;
		if (m_image->metadata_raw(0x49444e54u /* 'IDNT' */, 0, ident) && ident.size() == 512)
		{
			for (int w = 0; w < 256; w++)
				m_identify_buffer[w] = uint16_t(ident[w * 2] | (ident[w * 2 + 1] << 8));
		}
		else
		{
			ide_build_identify_device();
		}

		m_can_identify_device = 1;
	}
}

uint8_t AtaHdd::calculate_status()
{
	uint8_t result = m_status;

	if (m_last_status_timer->elapsed() > TIME_PER_ROTATION)
	{
		result |= IDE_STATUS_IDX;
		m_last_status_timer->adjust(attotime::never);
	}

	return result;
}

// ============================================================================================================
//  The channel: abstract_ata_interface_device + ide_controller_32_device + bus_master_ide_controller_device
// ============================================================================================================

class BusMasterIde
{
public:
	BusMasterIde() = default;

	void attach(int index, AtaHdd *dev);
	void start();   // abstract_ata_interface_device::device_start

	std::function<void(int)> irq_handler;
	std::function<uint32_t(uint32_t)> *dma_read32 = nullptr;
	std::function<void(uint32_t, uint32_t, uint32_t)> *dma_write32 = nullptr;

	uint32_t read_cs0(uint32_t offset, uint32_t mem_mask);
	uint32_t read_cs1(uint32_t offset, uint32_t mem_mask);
	void write_cs0(uint32_t offset, uint32_t data, uint32_t mem_mask);
	void write_cs1(uint32_t offset, uint32_t data, uint32_t mem_mask);
	uint32_t bmdma_r(uint32_t offset, uint32_t mem_mask);
	void bmdma_w(uint32_t offset, uint32_t data, uint32_t mem_mask);

private:
	enum { IDE_BUSMASTER_STATUS_ACTIVE = 0x01, IDE_BUSMASTER_STATUS_ERROR = 0x02, IDE_BUSMASTER_STATUS_IRQ = 0x04 };

	uint16_t read_dma();
	void write_dma(uint16_t data);
	void write_dmack(int state);
	uint16_t internal_read_cs0(uint32_t offset);
	uint16_t internal_read_cs1(uint32_t offset);
	void internal_write_cs0(uint32_t offset, uint16_t data);
	void internal_write_cs1(uint32_t offset, uint16_t data);

	void set_irq(int state);     // bus_master_ide_controller_device override
	void set_dmarq(int state);   // bus_master_ide_controller_device override
	void set_dasp(int) {}

	void irq_write_line(int i, int state);
	void dmarq_write_line(int i, int state);
	void dasp_write_line(int i, int state);
	void pdiag_write_line(int i, int state);

	void execute_dma();
	uint8_t dma_read_byte(uint32_t a) { return uint8_t((*dma_read32)(a & ~3u) >> ((a & 3) * 8)); }
	void dma_write_byte(uint32_t a, uint8_t v) { const int s = (a & 3) * 8; (*dma_write32)(a & ~3u, uint32_t(v) << s, 0xffu << s); }

	AtaHdd *m_slot[2] = {};
	int m_irq_line[2] = {}, m_dmarq_line[2] = {}, m_dasp_line[2] = {}, m_pdiag_line[2] = {};
	uint16_t m_default_data = 0xffff;

	uint32_t m_dma_address = 0;
	uint32_t m_dma_bytes_left = 0;
	uint32_t m_dma_descriptor = 0;
	uint8_t m_dma_last_buffer = 0;
	uint8_t m_bus_master_command = 0;
	uint8_t m_bus_master_status = 0;
	uint32_t m_bus_master_descriptor = 0;
	int m_irq = 0;
	int m_dmarq = 0;
};

void BusMasterIde::attach(int index, AtaHdd *dev)
{
	m_slot[index] = dev;
	dev->irq_out = [this, index](int s) { irq_write_line(index, s); };
	dev->dmarq_out = [this, index](int s) { dmarq_write_line(index, s); };
	dev->dasp_out = [this, index](int s) { dasp_write_line(index, s); };
	dev->pdiag_out = [this, index](int s) { pdiag_write_line(index, s); };
}

void BusMasterIde::start()
{
	for (int i = 0; i < 2; i++)
	{
		m_irq_line[i] = 0;
		m_dmarq_line[i] = 0;
		m_dasp_line[i] = 0;
		m_pdiag_line[i] = 0;
		if (m_slot[i])
			m_slot[i]->write_csel(i);
	}
}

void BusMasterIde::irq_write_line(int i, int state)
{
	if (m_irq_line[i] != state)
	{
		m_irq_line[i] = state;
		set_irq(m_irq_line[0] == ASSERT_LINE || m_irq_line[1] == ASSERT_LINE);
	}
}

void BusMasterIde::dasp_write_line(int i, int state)
{
	if (m_dasp_line[i] != state)
	{
		m_dasp_line[i] = state;
		if (i == 1 && m_slot[0])
			m_slot[0]->write_dasp(state);
		set_dasp(m_dasp_line[0] == ASSERT_LINE || m_dasp_line[1] == ASSERT_LINE);
	}
}

void BusMasterIde::dmarq_write_line(int i, int state)
{
	if (m_dmarq_line[i] != state)
	{
		m_dmarq_line[i] = state;
		set_dmarq(m_dmarq_line[0] == ASSERT_LINE || m_dmarq_line[1] == ASSERT_LINE);
	}
}

void BusMasterIde::pdiag_write_line(int i, int state)
{
	if (i == 0)
	{
		m_pdiag_line[0] = state;
		return;
	}
	if (m_pdiag_line[1] != state)
	{
		m_pdiag_line[1] = state;
		if (m_slot[0])
			m_slot[0]->write_pdiag(state);
	}
}

uint16_t BusMasterIde::read_dma()
{
	uint16_t data = m_default_data;
	for (auto *d : m_slot)
		if (d) d->read_dma(data);
	return data;
}

uint16_t BusMasterIde::internal_read_cs0(uint32_t offset)
{
	uint16_t data = m_default_data;
	for (auto *d : m_slot)
		if (d) d->read_cs0(offset, data);
	return data;
}

uint16_t BusMasterIde::internal_read_cs1(uint32_t offset)
{
	uint16_t data = m_default_data;
	for (auto *d : m_slot)
		if (d) d->read_cs1(offset, data);
	return data;
}

void BusMasterIde::write_dma(uint16_t data)
{
	for (auto *d : m_slot)
		if (d) d->write_dma(data);
}

void BusMasterIde::internal_write_cs0(uint32_t offset, uint16_t data)
{
	for (auto *d : m_slot)
		if (d) d->write_cs0(offset, data);
}

void BusMasterIde::internal_write_cs1(uint32_t offset, uint16_t data)
{
	for (auto *d : m_slot)
		if (d) d->write_cs1(offset, data);
}

void BusMasterIde::write_dmack(int state)
{
	for (auto *d : m_slot)
		if (d) d->write_dmack(state);
}

// ---- ide_controller_32_device

uint32_t BusMasterIde::read_cs0(uint32_t offset, uint32_t mem_mask)
{
	if (ACC_0_15(mem_mask))
	{
		if (ACC_0_7(mem_mask))
		{
			uint32_t data = internal_read_cs0(offset * 4);

			if (offset == 0 && ACC_16_31(mem_mask))
				data |= uint32_t(internal_read_cs0(offset * 4)) << 16;

			return data;
		}
		else
		{
			return uint32_t(internal_read_cs0((offset * 4) + 1)) << 8;
		}
	}
	else if (ACC_16_31(mem_mask))
	{
		if (ACC_16_23(mem_mask))
			return uint32_t(internal_read_cs0((offset * 4) + 2)) << 16;
		else
			return uint32_t(internal_read_cs0((offset * 4) + 3)) << 24;
	}

	return 0;
}

uint32_t BusMasterIde::read_cs1(uint32_t offset, uint32_t mem_mask)
{
	if (ACC_0_15(mem_mask))
	{
		if (ACC_0_7(mem_mask))
			return internal_read_cs1(offset * 4);
		else
			return uint32_t(internal_read_cs1((offset * 4) + 1)) << 8;
	}
	else if (ACC_16_31(mem_mask))
	{
		if (ACC_16_23(mem_mask))
			return uint32_t(internal_read_cs1((offset * 4) + 2)) << 16;
		else
			return uint32_t(internal_read_cs1((offset * 4) + 3)) << 24;
	}

	return 0;
}

void BusMasterIde::write_cs0(uint32_t offset, uint32_t data, uint32_t mem_mask)
{
	if (ACC_0_15(mem_mask))
	{
		if (ACC_0_7(mem_mask))
		{
			internal_write_cs0((offset * 4), uint16_t(data));

			if (offset == 0 && ACC_16_31(mem_mask))
				internal_write_cs0((offset * 4), uint16_t(data >> 16));
		}
		else
		{
			internal_write_cs0((offset * 4) + 1, uint16_t(data >> 8));
		}
	}
	else if (ACC_16_31(mem_mask))
	{
		if (ACC_16_23(mem_mask))
			internal_write_cs0((offset * 4) + 2, uint16_t(data >> 16));
		else
			internal_write_cs0((offset * 4) + 3, uint16_t(data >> 24));
	}
}

void BusMasterIde::write_cs1(uint32_t offset, uint32_t data, uint32_t mem_mask)
{
	if (ACC_0_15(mem_mask))
	{
		if (ACC_0_7(mem_mask))
			internal_write_cs1((offset * 4), uint16_t(data));
		else
			internal_write_cs1((offset * 4) + 1, uint16_t(data >> 8));
	}
	else if (ACC_16_31(mem_mask))
	{
		if (ACC_16_23(mem_mask))
			internal_write_cs1((offset * 4) + 2, uint16_t(data >> 16));
		else
			internal_write_cs1((offset * 4) + 3, uint16_t(data >> 24));
	}
}

// ---- bus_master_ide_controller_device

void BusMasterIde::set_irq(int state)
{
	if (irq_handler)
		irq_handler(state);   // abstract_ata_interface_device::set_irq

	if (m_irq != state)
	{
		m_irq = state;

		if (m_irq)
			m_bus_master_status |= IDE_BUSMASTER_STATUS_IRQ;
	}
}

void BusMasterIde::set_dmarq(int state)
{
	if (m_dmarq != state)
	{
		m_dmarq = state;

		execute_dma();
	}
}

uint32_t BusMasterIde::bmdma_r(uint32_t offset, uint32_t)
{
	switch (offset)
	{
	case 0:
		/* command register/status register */
		return m_bus_master_command | (uint32_t(m_bus_master_status) << 16);
	case 1:
		/* descriptor table register */
		return m_bus_master_descriptor;
	default:
		return 0xffffffff;
	}
}

void BusMasterIde::bmdma_w(uint32_t offset, uint32_t data, uint32_t mem_mask)
{
	switch (offset)
	{
	case 0:
		if (ACC_0_7(mem_mask))
		{
			/* Bus Master IDE Command register */
			const uint8_t old = m_bus_master_command;
			const uint8_t val = uint8_t(data & 0xff);

			/* save the "Read or Write Control" bit 3 and the "Start/Stop Bus Master" bit 0 */
			m_bus_master_command = uint8_t((old & 0xf6) | (val & 0x09));

			if ((old ^ m_bus_master_command) & 1)
			{
				if (m_bus_master_command & 1)
				{
					/* handle starting a transfer */
					m_bus_master_status |= IDE_BUSMASTER_STATUS_ACTIVE;

					/* reset all the DMA data */
					m_dma_bytes_left = 0;
					m_dma_descriptor = m_bus_master_descriptor;

					/* if we're going live, start the pending read/write */
					execute_dma();
				}
				else if (m_bus_master_status & IDE_BUSMASTER_STATUS_ACTIVE)
				{
					m_bus_master_status &= ~IDE_BUSMASTER_STATUS_ACTIVE;   // DMA aborted
				}
			}
		}

		if (ACC_16_23(mem_mask))
		{
			/* Bus Master IDE Status register */
			const uint8_t old = m_bus_master_status;
			const uint8_t val = uint8_t(data >> 16);

			/* save the DMA capable bits */
			m_bus_master_status = uint8_t((old & 0x9f) | (val & 0x60));

			/* clear interrupt and error bits */
			if (val & IDE_BUSMASTER_STATUS_IRQ)
				m_bus_master_status &= ~IDE_BUSMASTER_STATUS_IRQ;
			if (val & IDE_BUSMASTER_STATUS_ERROR)
				m_bus_master_status &= ~IDE_BUSMASTER_STATUS_ERROR;
		}
		break;

	case 1:
		/* descriptor table register (MAME ignores the mask here) */
		m_bus_master_descriptor = data & 0xfffffffc;
		break;
	}
}

void BusMasterIde::execute_dma()
{
	write_dmack(ASSERT_LINE);

	while (m_dmarq && (m_bus_master_status & IDE_BUSMASTER_STATUS_ACTIVE))
	{
		/* if we're out of space, grab the next Physical Region Descriptor */
		if (m_dma_bytes_left == 0)
		{
			/* fetch the address */
			m_dma_address = dma_read_byte(m_dma_descriptor++);
			m_dma_address |= uint32_t(dma_read_byte(m_dma_descriptor++)) << 8;
			m_dma_address |= uint32_t(dma_read_byte(m_dma_descriptor++)) << 16;
			m_dma_address |= uint32_t(dma_read_byte(m_dma_descriptor++)) << 24;
			m_dma_address &= 0xfffffffe;

			/* fetch the length */
			m_dma_bytes_left = dma_read_byte(m_dma_descriptor++);
			m_dma_bytes_left |= uint32_t(dma_read_byte(m_dma_descriptor++)) << 8;
			m_dma_bytes_left |= uint32_t(dma_read_byte(m_dma_descriptor++)) << 16;
			m_dma_bytes_left |= uint32_t(dma_read_byte(m_dma_descriptor++)) << 24;
			m_dma_last_buffer = (m_dma_bytes_left >> 31) & 1;
			m_dma_bytes_left &= 0xfffe;
			if (m_dma_bytes_left == 0)
				m_dma_bytes_left = 0x10000;
		}

		if (m_bus_master_command & 8)
		{
			// read from ata bus
			const uint16_t data = read_dma();

			// write to memory
			dma_write_byte(m_dma_address++, uint8_t(data & 0xff));
			dma_write_byte(m_dma_address++, uint8_t(data >> 8));
		}
		else
		{
			// read from memory;
			uint16_t data = dma_read_byte(m_dma_address++);
			data |= uint16_t(dma_read_byte(m_dma_address++) << 8);

			// write to ata bus
			write_dma(data);
		}

		m_dma_bytes_left -= 2;

		if (m_dma_bytes_left == 0 && m_dma_last_buffer)
		{
			m_bus_master_status &= ~IDE_BUSMASTER_STATUS_ACTIVE;   // DMA complete (out of buffer space if dmarq)
		}
	}

	write_dmack(CLEAR_LINE);
}

} // namespace pciide

using namespace pciide;

// ============================================================================================================
//  ide_pci_device (+ pci_device)
// ============================================================================================================

PciIde::PciIde(msched::scheduler &s) : PciIde(s, 0x100b0002, 0x01, 0x0a0) {}

PciIde::PciIde(msched::scheduler &s, uint32_t main_id, uint8_t revision, uint32_t legacy_top)
	: m_sched(s), m_main_id(main_id), m_revision(revision), m_legacy_top(legacy_top)
{
	// device_add_mconfig: two bus master channels, each with an IDE hard disk in slot 0 (seattle's hdd_config sets the
	// 15 us DMA transfer time for the hard disk of channel 1; channel 2's keeps MAME's default of zero)
	m_ide = std::make_unique<BusMasterIde>();
	m_ide2 = std::make_unique<BusMasterIde>();
	m_hdd = std::make_unique<AtaHdd>(s, &m_overlay, attotime::from_usec(15));
	m_hdd2 = std::make_unique<AtaHdd>(s, &m_overlay, attotime::zero);
	m_ide->attach(0, m_hdd.get());
	m_ide2->attach(0, m_hdd2.get());
	m_ide->irq_handler = [this](int st) { ide_interrupt(st); };
	m_ide2->irq_handler = [this](int st) { ide_interrupt(st); };
	m_ide->dma_read32 = m_ide2->dma_read32 = &dma_read32;
	m_ide->dma_write32 = m_ide2->dma_write32 = &dma_write32;
	m_ide->start();
	m_ide2->start();

	// pci_device::device_start
	m_command = 0x0000;
	m_command_mask = 0x01bf;
	m_status = 0x0000;
	m_minimum_grant = 0;
	m_maximum_latency = 0;
	m_bank_count = 0;

	// ide_pci_device::device_start: always keep this device memory ranges active
	m_command |= 3;
	m_command_mask &= ~3;

	auto add_map = [this](uint32_t size, int flags)
	{
		const int bid = m_bank_count++;
		m_bank[bid].adr = 0;
		m_bank[bid].size = size;
		m_bank[bid].flags = flags;
		m_bank_reg[bid] = bid;
	};
	add_map(8, M_IO);    // chan1_data_command_map
	add_map(4, M_IO);    // chan1_control_map
	add_map(8, M_IO);    // chan2_data_command_map
	add_map(4, M_IO);    // chan2_control_map
	add_map(16, M_IO);   // bus_master_map
	m_bank[5].adr = uint64_t(-1);

	m_pci_bar[0] = 0x1f0;
	m_pci_bar[1] = 0x3f4;
	m_pci_bar[2] = 0x170;
	m_pci_bar[3] = 0x374;
	m_pci_bar[4] = 0xf00;

	m_intr_pin = 0x1;
	m_intr_line = 0xe;
}

PciIde::~PciIde() = default;

bool PciIde::attach_disk(ChdReader *chd, std::string &err)
{
	if (!chd || !chd->is_open())
	{
		err = "no CHD open";
		return false;
	}
	uint32_t cyls, heads, secs, bps;
	if (!chd->geometry(cyls, heads, secs, bps))
	{
		err = "the CHD has no hard disk geometry (GDDD)";
		return false;
	}
	if (bps != 512 || chd->unit_bytes() != 512)
	{
		err = "the CHD's sectors are not 512 bytes";
		return false;
	}
	m_hdd->m_image = chd;
	return true;
}

void PciIde::disk_geometry(uint32_t &cyls, uint32_t &heads, uint32_t &secs) const
{
	cyls = m_hdd->num_cylinders();
	heads = m_hdd->num_heads();
	secs = m_hdd->num_sectors();
}

void PciIde::reset()
{
	// pci_device::device_reset: nothing
	m_bank[0].adr = (m_legacy_top << 20) | 0x1f0;
	m_bank[1].adr = (m_legacy_top << 20) | 0x3f4;
	m_bank[2].adr = (m_legacy_top << 20) | 0x170;
	m_bank[3].adr = (m_legacy_top << 20) | 0x374;
	m_bank[4].adr = 0xf00;
	m_pclass = 0x010100 | m_pif;
	// (remap_cb: the decoding below reads the banks directly)

	// PCI0646U allow BAR
	if (m_main_id == 0x10950646)
		m_config_data[0x10 / 4] |= 0x0C40;
	m_hdd->reset();
	m_hdd2->reset();
}

void PciIde::ide_interrupt(int state)
{
	if (irq_cb)
		irq_cb(state);

	// PCI646U2 Offset 0x50 is interrupt status
	if (m_main_id == 0x10950646)
	{
		if (state)
			m_config_data[0x10 / 4] |= 0x4;
		else
			m_config_data[0x10 / 4] &= ~0x4u;
	}
}

// ---- pci_device config handlers

uint32_t PciIde::pci_address_base_r(int offset)
{
	if (m_bank_reg[offset] == -1)
		return 0;
	const bank_info &b = m_bank[m_bank_reg[offset]];
	return uint32_t(b.adr & ~uint64_t(b.size - 1)) | (b.flags & M_IO ? 1 : 0) | (b.flags & M_64A ? 4 : 0) | (b.flags & M_PREF ? 8 : 0);
}

void PciIde::pci_address_base_w(int offset, uint32_t data, uint32_t mem_mask)
{
	if (m_bank_reg[offset] == -1)
		return;   // write to address base not linked to any bank
	bank_info &b = m_bank[m_bank_reg[offset]];
	data = (uint32_t(b.adr) & ~mem_mask) | (data & mem_mask);
	b.adr = (b.adr & 0xffffffff00000000ULL) | data;
	// remap_cb
}

void PciIde::command_w(uint16_t data, uint16_t mem_mask)
{
	mem_mask &= m_command_mask;
	m_command = uint16_t((m_command & ~mem_mask) | (data & mem_mask));
	// remap_cb on a change of bits 0/1 (they cannot change here)
}

void PciIde::expansion_base_w(uint32_t data, uint32_t mem_mask)
{
	m_expansion_rom_base = (m_expansion_rom_base & ~mem_mask) | (data & mem_mask);
	m_expansion_rom_base = 0;   // no expansion ROM (expansion_rom_size 0)
}

// ---- ide_pci_device config handlers

void PciIde::prog_if_w(uint8_t data)
{
	const uint32_t oldVal = m_pclass;
	m_pclass = (m_pclass & ~0xffu) | data;
	// Check for switch to/from compatibility (legacy) mode from/to pci mode
	if ((oldVal ^ m_pclass) & 0x5)
	{
		// Map Primary IDE Channel
		if (m_pclass & 0x1)
		{
			// PCI Mode
			pci_address_base_w(0, m_pci_bar[0]);
			pci_address_base_w(1, m_pci_bar[1]);
		}
		else
		{
			// Legacy Mode
			pci_address_base_w(0, (m_legacy_top << 20) | 0x1f0);
			pci_address_base_w(1, (m_legacy_top << 20) | 0x3f4);
		}
		// Map Secondary IDE Channel
		if (m_pclass & 0x4)
		{
			pci_address_base_w(2, m_pci_bar[2]);
			pci_address_base_w(3, m_pci_bar[3]);
		}
		else
		{
			pci_address_base_w(2, (m_legacy_top << 20) | 0x170);
			pci_address_base_w(3, (m_legacy_top << 20) | 0x374);
		}
	}
}

uint32_t PciIde::address_base_r(int offset)
{
	if (m_bank_reg[offset] == -1)
		return 0;
	const bank_info &b = m_bank[m_bank_reg[offset]];
	const int flags = b.flags;
	return (m_pci_bar[offset] & ~(b.size - 1)) | (flags & M_IO ? 1 : 0) | (flags & M_64A ? 4 : 0) | (flags & M_PREF ? 8 : 0);
}

void PciIde::address_base_w(int offset, uint32_t data)
{
	// Save local copy of BAR
	m_pci_bar[offset] = data;
	// Bits 0 (primary) and 2 (secondary) control if the mapping is legacy or BAR
	switch (offset)
	{
	case 0: case 1:
		if (m_pclass & 0x1)
			pci_address_base_w(offset, data);
		break;
	case 2: case 3:
		if (m_pclass & 0x4)
			pci_address_base_w(offset, data);
		break;
	default:
		pci_address_base_w(offset, data);
	}
}

void PciIde::subsystem_id_w(uint32_t data)
{
	// Config register 0x4f enables subsystem id writing for CMD646
	if (m_config_data[0xc / 4] & 0x01000000)
		m_subsystem_id = (data << 16) | (data >> 16);
}

uint32_t PciIde::config_read(int reg, uint32_t mask)
{
	switch (reg)
	{
	case 0x00 / 4:
		return ((mask & 0x0000ffff) ? (m_main_id >> 16) : 0) | ((mask & 0xffff0000) ? (m_main_id << 16) : 0);
	case 0x04 / 4:
		return ((mask & 0x0000ffff) ? m_command : 0) | ((mask & 0xffff0000) ? (uint32_t(m_status) << 16) : 0);
	case 0x08 / 4:
		return (m_pclass << 8) | m_revision;
	case 0x0c / 4:
		return 0;   // cache line size, latency timer, header type (single function), BIST
	case 0x10 / 4: case 0x14 / 4: case 0x18 / 4: case 0x1c / 4:
		return address_base_r(reg - 4);
	case 0x20 / 4: case 0x24 / 4:
		return pci_address_base_r(reg - 4);
	case 0x2c / 4:
		return ((mask & 0x0000ffff) ? (m_subsystem_id >> 16) : 0) | ((mask & 0xffff0000) ? (m_subsystem_id << 16) : 0);
	case 0x30 / 4:
		return m_expansion_rom_base;
	case 0x34 / 4:
		return 0;   // capptr
	case 0x3c / 4:
		return ((mask & 0x000000ff) ? m_intr_line : 0) | ((mask & 0x0000ff00) ? (uint32_t(m_intr_pin) << 8) : 0)
			| ((mask & 0x00ff0000) ? (uint32_t(m_minimum_grant) << 16) : 0) | ((mask & 0xff000000) ? (uint32_t(m_maximum_latency) << 24) : 0);
	case 0x70 / 4: case 0x74 / 4:
		return m_ide->bmdma_r(reg - 0x70 / 4, mask);
	case 0x78 / 4: case 0x7c / 4:
		return m_ide2->bmdma_r(reg - 0x78 / 4, mask);
	default:
		if (reg >= 0x40 / 4 && reg <= 0x5c / 4)
			return m_config_data[reg - 0x40 / 4];   // pcictrl_r
		return 0;
	}
}

void PciIde::config_write(int reg, uint32_t data, uint32_t mask)
{
	if (!mask)
		return;
	switch (reg)
	{
	case 0x04 / 4:
		if (mask & 0x0000ffff)
			command_w(uint16_t(data), uint16_t(mask));
		break;   // status read-only
	case 0x08 / 4:
		if (mask & 0x0000ff00)
			prog_if_w(uint8_t(data >> 8));
		break;
	case 0x10 / 4: case 0x14 / 4: case 0x18 / 4: case 0x1c / 4:
		// a 32-bit handler without mem_mask: it sees the written lanes, the others zero
		address_base_w(reg - 4, data & mask);
		break;
	case 0x20 / 4: case 0x24 / 4:
		pci_address_base_w(reg - 4, data, mask);
		break;
	case 0x2c / 4:
		subsystem_id_w(data & mask);
		break;
	case 0x30 / 4:
		expansion_base_w(data, mask);
		break;
	case 0x3c / 4:
		if (mask & 0x000000ff)
			m_intr_line = uint8_t(data);
		if (mask & 0x0000ff00)
			m_intr_pin = uint8_t(data >> 8);
		break;
	case 0x70 / 4: case 0x74 / 4:
		m_ide->bmdma_w(reg - 0x70 / 4, data, mask);
		break;
	case 0x78 / 4: case 0x7c / 4:
		m_ide2->bmdma_w(reg - 0x78 / 4, data, mask);
		break;
	default:
		if (reg >= 0x40 / 4 && reg <= 0x5c / 4)
		{
			m_config_data[reg - 0x40 / 4] = (m_config_data[reg - 0x40 / 4] & ~mask) | (data & mask);   // pcictrl_w
			// PCI646U2 Offset 0x50 is interrupt status
			if (m_main_id == 0x10950646 && reg == 0x50 / 4 && (data & 0x4))
				m_config_data[0x10 / 4] &= ~0x4u;
		}
		break;
	}
}

// ---- I/O decoding (pci_device::map_bars)

bool PciIde::decode_io(uint32_t pci_addr, int &bank, uint32_t &offset) const
{
	// later banks are installed later and win on an overlap
	for (int i = m_bank_count - 1; i >= 0; i--)
	{
		const bank_info &bi = m_bank[i];
		if (uint32_t(bi.adr) >= 0xfffffffc)
			continue;
		if (bi.flags & M_IO) { if (~m_command & 1) continue; }
		else { if (~m_command & 2) continue; }
		if (!bi.size || (bi.flags & M_DISABLED))
			continue;
		const uint64_t start = bi.adr & ~uint64_t(bi.size - 1);
		if (pci_addr >= start && pci_addr <= start + bi.size - 1)
		{
			bank = i;
			offset = uint32_t(pci_addr - start) >> 2;
			return true;
		}
	}
	return false;
}

uint32_t PciIde::bank_read(int bank, uint32_t offset, uint32_t mem_mask)
{
	switch (bank)
	{
	case 0: return m_ide->read_cs0(offset, mem_mask);
	case 1: return m_ide->read_cs1(1, mem_mask);    // PCI offset starts at 0x3f4, idectrl expects 0x3f0
	case 2: return m_ide2->read_cs0(offset, mem_mask);
	case 3: return m_ide2->read_cs1(1, mem_mask);   // PCI offset starts at 0x374, idectrl expects 0x370
	case 4: return offset < 2 ? m_ide->bmdma_r(offset, mem_mask) : m_ide2->bmdma_r(offset - 2, mem_mask);
	}
	return 0;
}

void PciIde::bank_write(int bank, uint32_t offset, uint32_t data, uint32_t mem_mask)
{
	switch (bank)
	{
	case 0: m_ide->write_cs0(offset, data, mem_mask); break;
	case 1: m_ide->write_cs1(1, data, mem_mask); break;
	case 2: m_ide2->write_cs0(offset, data, mem_mask); break;
	case 3: m_ide2->write_cs1(1, data, mem_mask); break;
	case 4: if (offset < 2) m_ide->bmdma_w(offset, data, mem_mask); else m_ide2->bmdma_w(offset - 2, data, mem_mask); break;
	}
}

bool PciIde::io_read(uint32_t pci_addr, uint32_t mask, uint32_t &data)
{
	int bank;
	uint32_t offset;
	if (!decode_io(pci_addr & ~3u, bank, offset))
		return false;
	data = bank_read(bank, offset, mask);
	return true;
}

bool PciIde::io_write(uint32_t pci_addr, uint32_t data, uint32_t mask)
{
	int bank;
	uint32_t offset;
	if (!decode_io(pci_addr & ~3u, bank, offset))
		return false;
	bank_write(bank, offset, data, mask);
	return true;
}

bool PciIde::mem_read(uint32_t, uint32_t, uint32_t &)
{
	return false;   // no memory BARs
}

bool PciIde::mem_write(uint32_t, uint32_t, uint32_t)
{
	return false;
}

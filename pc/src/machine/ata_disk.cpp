// A MAME-style ATA hard disk on a CHD: a port of MAME's ata_hle_device_base (devices/machine/atahle.cpp),
// ata_mass_storage_device_base and ide_hdd_device_base (devices/machine/atastorage.cpp) as ide_hdd_device
// (devices/bus/ata/hdd.cpp) puts them together, alone on an ata_interface_device (devices/bus/ata/ataintf.cpp).
// MAME's behaviour is followed where it differs from the ATA specification; see ata_disk.h.
#include "machine/ata_disk.h"

#include <cstdlib>
#include <cstring>

#include "libchdr/chd.h"

namespace {

enum
{
	IDE_CS0_DATA_RW = 0, IDE_CS0_ERROR_R = 1, IDE_CS0_FEATURE_W = 1, IDE_CS0_SECTOR_COUNT_RW = 2,
	IDE_CS0_SECTOR_NUMBER_RW = 3, IDE_CS0_CYLINDER_LOW_RW = 4, IDE_CS0_CYLINDER_HIGH_RW = 5,
	IDE_CS0_DEVICE_HEAD_RW = 6, IDE_CS0_STATUS_R = 7, IDE_CS0_COMMAND_W = 7
};

enum { IDE_CS1_ALTERNATE_STATUS_R = 6, IDE_CS1_DEVICE_CONTROL_W = 6, IDE_CS1_ACTIVE_STATUS = 7 };

enum { IDE_DEVICE_CONTROL_NIEN = 0x02, IDE_DEVICE_CONTROL_SRST = 0x04 };

enum
{
	IDE_STATUS_ERR = 0x01, IDE_STATUS_IDX = 0x02, IDE_STATUS_CORR = 0x04, IDE_STATUS_DRQ = 0x08,
	IDE_STATUS_DSC = 0x10, IDE_STATUS_DWF = 0x20, IDE_STATUS_DRDY = 0x40, IDE_STATUS_BSY = 0x80
};

enum
{
	IDE_ERROR_NONE = 0x00, IDE_ERROR_ABRT = 0x04, IDE_ERROR_BAD_SECTOR = 0x80,
	IDE_ERROR_DIAGNOSTIC_FAILED = 0x00, IDE_ERROR_DIAGNOSTIC_PASSED = 0x01, IDE_ERROR_DIAGNOSTIC_DEVICE1_FAILED = 0x80
};

enum
{
	IDE_COMMAND_RECALIBRATE = 0x10,
	IDE_COMMAND_READ_SECTORS = 0x20, IDE_COMMAND_READ_SECTORS_NORETRY = 0x21,
	IDE_COMMAND_WRITE_SECTORS = 0x30, IDE_COMMAND_WRITE_SECTORS_NORETRY = 0x31,
	IDE_COMMAND_VERIFY_SECTORS = 0x40, IDE_COMMAND_VERIFY_SECTORS_NORETRY = 0x41,
	IDE_COMMAND_SEEK = 0x70,
	IDE_COMMAND_DIAGNOSTIC = 0x90,
	IDE_COMMAND_SET_CONFIG = 0x91,                 // INITIALIZE DEVICE PARAMETERS
	IDE_COMMAND_READ_MULTIPLE = 0xc4, IDE_COMMAND_WRITE_MULTIPLE = 0xc5,
	IDE_COMMAND_SET_BLOCK_COUNT = 0xc6,            // SET MULTIPLE MODE
	IDE_COMMAND_READ_DMA = 0xc8, IDE_COMMAND_WRITE_DMA = 0xca,
	IDE_COMMAND_IDLE = 0xe3,
	IDE_COMMAND_READ_BUFFER = 0xe4,
	IDE_COMMAND_CACHE_FLUSH = 0xe7,
	IDE_COMMAND_WRITE_BUFFER = 0xe8,
	IDE_COMMAND_IDENTIFY_DEVICE = 0xec,
	IDE_COMMAND_SET_FEATURES = 0xef,
	IDE_COMMAND_SECURITY_UNLOCK = 0xf2,
	IDE_COMMAND_SECURITY_DISABLE_PASSWORD = 0xf6,
	IDE_COMMAND_READ_NATIVE_MAX_ADDRESS = 0xf8,
	IDE_COMMAND_SET_MAX = 0xf9
};

enum
{
	IDE_SET_FEATURES_ENABLE_8BIT_DATA_TRANSFERS = 0x01,
	IDE_SET_FEATURES_TRANSFER_MODE = 0x03,
	IDE_SET_FEATURES_DISABLE_REVERTING_TO_POWER_ON_DEFAULTS = 0x66,
	IDE_SET_FEATURES_DISABLE_8BIT_DATA_TRANSFERS = 0x81,
	IDE_SET_FEATURES_ENABLE_ECC = 0x88,
	IDE_SET_FEATURES_ENABLE_RETRIES = 0x99,
	IDE_SET_FEATURES_ENABLE_READ_LOOK_AHEAD = 0xaa,
	IDE_SET_FEATURES_ENABLE_REVERTING_TO_POWER_ON_DEFAULTS = 0xcc
};

enum
{
	IDE_TRANSFER_TYPE_PIO_DEFAULT = 0x00, IDE_TRANSFER_TYPE_PIO_FLOW_CONTROL = 0x08,
	IDE_TRANSFER_TYPE_SINGLE_WORD_DMA = 0x10, IDE_TRANSFER_TYPE_MULTI_WORD_DMA = 0x20,
	IDE_TRANSFER_TYPE_ULTRA_DMA = 0x40, IDE_TRANSFER_TYPE_MASK = 0xf8
};

enum { IDE_DEVICE_HEAD_HS = 0x0f, IDE_DEVICE_HEAD_DRV = 0x10, IDE_DEVICE_HEAD_L = 0x40 };

// MAME's times (atahle.cpp, atastorage.cpp), in nanoseconds
constexpr uint64_t DETECT_DEVICE1_TIME = 2000000;            // 2 ms
constexpr uint64_t DEVICE1_PDIAG_TIME = 2000000;             // 2 ms
constexpr uint64_t DIAGNOSTIC_TIME = 2000000;                // 2 ms
constexpr uint64_t MINIMUM_COMMAND_TIME = 10000;             // 10 us
constexpr uint64_t TIME_PER_SECTOR_WRITE = 100000;           // 100 us
constexpr uint64_t TIME_BETWEEN_SECTORS = 400;               // 400 ns
constexpr uint64_t TIME_FULL_STROKE_SEEK = 13000000;         // 13 ms
constexpr uint64_t TIME_AVERAGE_ROTATIONAL_LATENCY = 1300000; // 1.3 ms
// TIME_PER_ROTATION is attotime::from_hz(5400/60), 1/90 s; "elapsed > 1/90 s" is tested as elapsed * 90 > 1 s.

// MAME's swap_strncpy: two characters per word, the first in the high byte, padded with spaces
void swap_strncpy(uint16_t *dst, const char *src, int field_size_in_words)
{
	for (int i = 0; i < field_size_in_words; i++)
	{
		uint16_t d = uint16_t((*src ? uint8_t(*src++) : ' ') << 8);
		d |= *src ? uint8_t(*src++) : ' ';
		dst[i] = d;
	}
}

void put_u32le(std::vector<uint8_t> &v, uint32_t x)
{
	for (int i = 0; i < 4; i++)
		v.push_back(uint8_t(x >> (8 * i)));
}

uint32_t get_u32le(const uint8_t *p)
{
	return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// the GDDD metadata, "CYLS:%d,HEADS:%d,SECS:%d,BPS:%d" (HARD_DISK_METADATA_FORMAT)
bool parse_geometry(const char *meta, unsigned &cyls, unsigned &heads, unsigned &secs, unsigned &bps)
{
	static const char *const keys[4] = { "CYLS:", "HEADS:", "SECS:", "BPS:" };
	unsigned *const values[4] = { &cyls, &heads, &secs, &bps };
	const char *p = meta;
	for (int i = 0; i < 4; i++)
	{
		if (i > 0 && *p++ != ',')
			return false;
		const size_t n = std::strlen(keys[i]);
		if (std::strncmp(p, keys[i], n) != 0)
			return false;
		char *end = nullptr;
		*values[i] = unsigned(std::strtoul(p + n, &end, 10));
		if (end == p + n)
			return false;
		p = end;
	}
	return true;
}

} // namespace

AtaDisk::AtaDisk() = default;

AtaDisk::~AtaDisk()
{
	close();
}

bool AtaDisk::open(const std::string &chd_path, std::string &err)
{
	close();
	chd_file *chd = nullptr;
	chd_error e = chd_open(chd_path.c_str(), CHD_OPEN_READ, nullptr, &chd);
	if (e != CHDERR_NONE)
	{
		err = chd_path + ": " + chd_error_string(e);
		return false;
	}
	const chd_header *h = chd_get_header(chd);
	char meta[256] = {};
	uint32_t len = 0;
	unsigned cyls = 0, heads = 0, secs = 0, bps = 0;
	if (chd_get_metadata(chd, HARD_DISK_METADATA_TAG, 0, meta, sizeof(meta) - 1, &len, nullptr, nullptr) != CHDERR_NONE
	    || !parse_geometry(meta, cyls, heads, secs, bps))
	{
		err = chd_path + ": not a hard disk CHD (no GDDD metadata)";
		chd_close(chd);
		return false;
	}
	// (MAME leaves the geometry at 0 for other sector sizes and every CHS access then fails; refused here instead)
	if (bps != SECTOR_SIZE || h->hunkbytes == 0 || h->hunkbytes % SECTOR_SIZE != 0)
	{
		err = chd_path + ": sectors of " + std::to_string(bps) + " bytes, hunks of " + std::to_string(h->hunkbytes) + " bytes (512-byte sectors needed)";
		chd_close(chd);
		return false;
	}

	power_on();
	m_chd = chd;
	m_hunk_bytes = h->hunkbytes;
	m_units = uint32_t(h->logicalbytes / SECTOR_SIZE);
	m_hunk.assign(m_hunk_bytes, 0);
	m_cached_hunk = 0xffffffffu;
	m_num_cylinders = uint16_t(cyls);
	m_num_heads = uint8_t(heads);
	m_num_sectors = uint8_t(secs);

	// ide_hdd_device_base::device_reset builds the identify page once (from the CHD's IDNT metadata if it has a
	// 512-byte one), and only while m_can_identify_device is 0; done here, before the first reset, to the same effect.
	uint8_t ident[SECTOR_SIZE];
	uint32_t ident_len = 0;
	if (chd_get_metadata(chd, HARD_DISK_IDENT_METADATA_TAG, 0, ident, sizeof(ident), &ident_len, nullptr, nullptr) == CHDERR_NONE && ident_len == SECTOR_SIZE)
	{
		for (int w = 0; w < 256; w++)
			m_identify_buffer[w] = uint16_t(ident[w * 2] | (ident[w * 2 + 1] << 8));
	}
	else
		build_identify_device();
	m_can_identify_device = 1;
	return true;
}

// The device as MAME constructs it (and starts its timers at machine time 0); device_reset (reset()) follows.
void AtaDisk::power_on()
{
	m_now = 0;
	m_seq = 0;
	m_busy_armed = false;
	m_busy_deadline = NEVER;
	m_busy_param = PARAM_RESET;
	m_busy_seq = 0;
	m_empty_armed = false;
	m_empty_deadline = NEVER;
	m_empty_seq = 0;
	m_last_status_ns = 0;

	m_buffer.fill(0);
	m_buffer_offset = 0;
	m_buffer_size = 0;
	m_error = 0;
	m_feature = 0;
	m_sector_count = 0;
	m_sector_number = 0;
	m_cylinder_low = 0;
	m_cylinder_high = 0;
	m_device_head = 0;
	m_status = 0;
	m_command = 0;
	m_device_control = 0;
	std::memset(m_identify_buffer, 0, sizeof(m_identify_buffer));
	m_revert_to_defaults = true;
	m_8bit_data_transfers = false;
	m_csel = 0;
	m_dmarq = 0;
	m_irq = 0;
	m_irq_out = false;
	m_single_device = false;
	m_resetting = false;

	m_can_identify_device = 0;
	m_num_cylinders = 0;
	m_num_sectors = 0;
	m_num_heads = 0;
	m_cur_lba = 0;
	m_block_count = 0;
	m_sectors_until_int = 0;
}

void AtaDisk::close()
{
	if (m_chd)
		chd_close(m_chd);
	m_chd = nullptr;
	m_hunk.clear();
	m_cached_hunk = 0xffffffffu;
	m_overlay.clear();
}

//-------------------------------------------------
// timers as deadlines
//-------------------------------------------------

void AtaDisk::advance(uint64_t now_ns)
{
	for (;;)
	{
		// the earliest due timer; at equal times the one armed first, as MAME's timer list orders them
		const bool busy_due = m_busy_armed && m_busy_deadline <= now_ns;
		const bool empty_due = m_empty_armed && m_empty_deadline <= now_ns;
		if (!busy_due && !empty_due)
			break;
		bool busy_first = busy_due;
		if (busy_due && empty_due)
			busy_first = m_busy_deadline < m_empty_deadline || (m_busy_deadline == m_empty_deadline && m_busy_seq < m_empty_seq);
		if (busy_first)
		{
			m_now = m_busy_deadline;
			m_busy_armed = false;          // (a one-shot timer: disabled on firing, its param stays)
			busy_tick(m_busy_param);
		}
		else
		{
			m_now = m_empty_deadline;
			m_empty_armed = false;
			empty_tick();
		}
	}
	m_now = now_ns;
}

void AtaDisk::start_busy(uint64_t delay_ns, int param)
{
	m_status |= IDE_STATUS_BSY;
	m_busy_param = param;
	m_busy_armed = delay_ns != NEVER;
	m_busy_deadline = m_busy_armed ? m_now + delay_ns : NEVER;
	m_busy_seq = ++m_seq;
}

void AtaDisk::stop_busy()
{
	m_status &= ~IDE_STATUS_BSY;
	// (MAME: m_busy_timer->adjust(attotime::never), whose param defaults to 0, PARAM_RESET)
	m_busy_armed = false;
	m_busy_deadline = NEVER;
	m_busy_param = PARAM_RESET;
}

void AtaDisk::busy_tick(int param)
{
	m_status &= ~IDE_STATUS_BSY;
	finished_busy(param);
}

void AtaDisk::empty_tick()
{
	fill_buffer();
}

//-------------------------------------------------
// ata_hle_device_base
//-------------------------------------------------

void AtaDisk::reset(uint64_t now_ns)
{
	advance(now_ns);

	// (set_dasp/set_dmarq/set_irq/set_pdiag(CLEAR_LINE))
	set_dmarq(0);
	set_irq(0);

	m_status = 0;
	m_device_control = 0;
	m_resetting = true;

	// The disk is the master (csel 0): it waits for a slave to assert DASP, then runs its diagnostic.
	start_busy(DETECT_DEVICE1_TIME, PARAM_DETECT_DEVICE1);
}

void AtaDisk::soft_reset()
{
	m_buffer_offset = 0;
	m_buffer_size = 0;
	m_status = IDE_STATUS_DRDY;            // (is_ready() is always true for a mass storage device)

	start_busy(DIAGNOSTIC_TIME, PARAM_DIAGNOSTIC);

	// ata_mass_storage_device_base::soft_reset
	m_cur_lba = 0;
	m_status |= IDE_STATUS_DSC;
}

void AtaDisk::finished_busy(int param)
{
	switch (param)
	{
	case PARAM_DETECT_DEVICE1:
		// No slave on the cable: DASP is never asserted.
		m_single_device = true;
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

void AtaDisk::base_process_command()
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
		// every command MAME does not know is aborted at once, without a busy period
		m_status |= IDE_STATUS_ERR;
		m_error = IDE_ERROR_ABRT;
		set_irq(1);
		break;
	}
}

void AtaDisk::base_finished_command()
{
	switch (m_command)
	{
	case IDE_COMMAND_DIAGNOSTIC:
		start_diagnostic();
		set_irq(1);                        // (csel 0)
		break;

	case IDE_COMMAND_SET_FEATURES:
		if (!set_features())
		{
			m_status |= IDE_STATUS_ERR;
			m_error = IDE_ERROR_ABRT;
		}
		set_irq(1);
		break;

	case IDE_COMMAND_CACHE_FLUSH:
		m_status |= IDE_STATUS_DRDY;
		break;

	default:
		break;
	}
}

void AtaDisk::clear_dma_modes()
{
	m_identify_buffer[62] &= 0xff;
	m_identify_buffer[63] &= 0xff;
	m_identify_buffer[88] &= 0xff;
}

bool AtaDisk::set_dma_mode(int word)
{
	if ((m_identify_buffer[word] >> (m_sector_count & 7)) & 1)
	{
		clear_dma_modes();
		m_identify_buffer[word] |= uint16_t(0x100 << (m_sector_count & 7));
		return true;
	}
	return false;
}

bool AtaDisk::set_features()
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
	case IDE_SET_FEATURES_ENABLE_READ_LOOK_AHEAD:
		// (MAME does nothing but reports success)
		return true;
	}
	return false;
}

int AtaDisk::bit_to_mode(uint16_t word) const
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

uint16_t AtaDisk::read_data()
{
	uint16_t result = m_buffer[m_buffer_offset++];
	if (!m_8bit_data_transfers)
		result |= uint16_t(m_buffer[m_buffer_offset++] << 8);

	if (m_buffer_offset >= m_buffer_size)
		read_buffer_empty();

	return result;
}

void AtaDisk::write_data(uint16_t data)
{
	m_buffer[m_buffer_offset++] = uint8_t(data);
	if (!m_8bit_data_transfers)
		m_buffer[m_buffer_offset++] = uint8_t(data >> 8);

	if (m_buffer_offset >= m_buffer_size)
		write_buffer_full();
}

void AtaDisk::set_irq(int state)
{
	if (m_irq != state)
	{
		m_irq = state;
		update_irq();
	}
}

void AtaDisk::update_irq()
{
	m_irq_out = device_selected() && (m_device_control & IDE_DEVICE_CONTROL_NIEN) == 0 && m_irq;
}

void AtaDisk::read_buffer_empty()
{
	m_buffer_offset = 0;

	m_status &= ~IDE_STATUS_DRQ;
	set_dmarq(0);

	// (only with an Ultra DMA mode set, which MAME's own identify page never allows: word 88 offers none)
	if (ultra_dma_mode() >= 0)
	{
		m_empty_armed = true;
		m_empty_deadline = m_now;
		m_empty_seq = ++m_seq;
	}
	else
		fill_buffer();
}

void AtaDisk::write_buffer_full()
{
	m_buffer_offset = 0;

	m_status &= ~IDE_STATUS_DRQ;
	set_dmarq(0);

	process_buffer();
}

void AtaDisk::start_diagnostic()
{
	m_error = IDE_ERROR_DIAGNOSTIC_FAILED;

	// ata_mass_storage_device_base::perform_diagnostic
	if (m_can_identify_device)
		m_error = IDE_ERROR_DIAGNOSTIC_PASSED;

	// (no slave, so PDIAG- is never asserted; MAME waits for it only before the slave detection has run)
	if (!m_single_device)
		start_busy(DEVICE1_PDIAG_TIME, PARAM_WAIT_FOR_PDIAG);
	else
		finished_diagnostic();
}

void AtaDisk::finished_diagnostic()
{
	m_resetting = false;
	signature();
}

uint16_t AtaDisk::cs0_read(int reg, uint64_t now_ns)
{
	advance(now_ns);
	const int offset = reg & 7;

	if (!(m_status & IDE_STATUS_DRDY))
		m_status |= IDE_STATUS_DRDY;

	// (an absent slave adds nothing: ata_interface ANDs the slots' values into 0xffff, slot 1 is empty)
	if (device_selected() || m_single_device)
	{
		if ((m_status & IDE_STATUS_BSY) && offset != IDE_CS0_DATA_RW)
			return device_selected() ? calculate_status() : 0;

		switch (offset)
		{
		case IDE_CS0_DATA_RW:
			if (device_selected() && !(m_status & IDE_STATUS_BSY) && (m_status & IDE_STATUS_DRQ))
				return read_data();
			break;

		case IDE_CS0_ERROR_R:
			return m_error;

		case IDE_CS0_SECTOR_COUNT_RW:
			return m_sector_count;     // (0x100 after a write of 0, as MAME keeps it)

		case IDE_CS0_SECTOR_NUMBER_RW:
			return m_sector_number;

		case IDE_CS0_CYLINDER_LOW_RW:
			return m_cylinder_low;

		case IDE_CS0_CYLINDER_HIGH_RW:
			return m_cylinder_high;

		case IDE_CS0_DEVICE_HEAD_RW:
			return m_device_head;

		case IDE_CS0_STATUS_R:
		{
			const uint8_t status = device_selected() ? calculate_status() : 0;
			if (device_selected())
				set_irq(0);
			return status;
		}
		}
	}
	return 0xffff;
}

uint16_t AtaDisk::cs1_read(int reg, uint64_t now_ns)
{
	advance(now_ns);
	const int offset = reg & 7;

	if (!(m_status & IDE_STATUS_DRDY))
		m_status |= IDE_STATUS_DRDY;

	if (device_selected() || m_single_device)
	{
		switch (offset)
		{
		case IDE_CS1_ALTERNATE_STATUS_R:
			return device_selected() ? calculate_status() : 0;

		case IDE_CS1_ACTIVE_STATUS:
			return device_selected() ? 1 : 0;
		}
	}
	return 0xffff;
}

void AtaDisk::cs0_write(int reg, uint16_t data, uint64_t now_ns)
{
	advance(now_ns);
	const int offset = reg & 7;

	// Writing any register but data (or the same drive/head value) during a transfer aborts it.
	if ((m_status & IDE_STATUS_DRQ) && offset != IDE_CS0_DATA_RW && (offset != IDE_CS0_DEVICE_HEAD_RW || data != m_device_head))
	{
		stop_busy();
		m_status &= ~IDE_STATUS_DRQ;
		set_dmarq(0);
		m_status |= IDE_STATUS_ERR;
		m_error = IDE_ERROR_ABRT;
	}

	if (m_status & IDE_STATUS_BSY)
		return;                            // (ignored while busy)

	switch (offset)
	{
	case IDE_CS0_DATA_RW:
		if (device_selected() && (m_status & IDE_STATUS_DRQ))
			write_data(data);
		break;

	case IDE_CS0_FEATURE_W:
		m_feature = uint8_t(data);
		break;

	case IDE_CS0_SECTOR_COUNT_RW:
		m_sector_count = (data & 0xff) ? (data & 0xff) : 0x100;
		break;

	case IDE_CS0_SECTOR_NUMBER_RW:
		m_sector_number = uint8_t(data);
		break;

	case IDE_CS0_CYLINDER_LOW_RW:
		m_cylinder_low = uint8_t(data);
		break;

	case IDE_CS0_CYLINDER_HIGH_RW:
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
			set_irq(0);
			process_command();
		}
		break;
	}
}

void AtaDisk::cs1_write(int reg, uint16_t data, uint64_t now_ns)
{
	advance(now_ns);
	if ((reg & 7) != IDE_CS1_DEVICE_CONTROL_W)
		return;

	const uint8_t old = m_device_control;
	m_device_control = uint8_t(data);

	if ((m_device_control ^ old) & IDE_DEVICE_CONTROL_NIEN)
		update_irq();

	if ((m_device_control ^ old) & IDE_DEVICE_CONTROL_SRST)
	{
		if (m_device_control & IDE_DEVICE_CONTROL_SRST)
		{
			// SRST set: busy until it is cleared (ignored while a reset is still running)
			if (!m_resetting)
			{
				set_dmarq(0);
				set_irq(0);
				start_busy(NEVER, PARAM_RESET);
			}
		}
		else if (m_busy_param == PARAM_RESET)
			soft_reset();
	}
}

//-------------------------------------------------
// ata_mass_storage_device_base / ide_hdd_device_base
//-------------------------------------------------

uint32_t AtaDisk::lba_address() const
{
	if (m_device_head & IDE_DEVICE_HEAD_L)
		return (uint32_t(m_device_head & IDE_DEVICE_HEAD_HS) << 24) | (uint32_t(m_cylinder_high) << 16) | (uint32_t(m_cylinder_low) << 8) | m_sector_number;

	// CHS, sectors 1-based (sector 0 gives -1, an LBA past the end, so the read fails as in MAME)
	return uint32_t((((((m_cylinder_high << 8) | m_cylinder_low) * m_num_heads) + (m_device_head & IDE_DEVICE_HEAD_HS)) * m_num_sectors) + m_sector_number - 1);
}

void AtaDisk::build_identify_device()
{
	std::memset(m_identify_buffer, 0, sizeof(m_identify_buffer));
	const int total_sectors = m_num_cylinders * m_num_heads * m_num_sectors;

	m_identify_buffer[0] = 0x045a;                 //  0: configuration bits
	m_identify_buffer[1] = m_num_cylinders;        //  1: logical cylinders
	m_identify_buffer[3] = m_num_heads;            //  3: logical heads
	m_identify_buffer[6] = m_num_sectors;          //  6: logical sectors per logical track
	swap_strncpy(&m_identify_buffer[10], "00000000000000000000", 10);       // 10-19: serial number
	m_identify_buffer[22] = 4;                     // 22: vendor-specific bytes on read/write long
	swap_strncpy(&m_identify_buffer[23], "1.0", 4);                          // 23-26: firmware revision
	swap_strncpy(&m_identify_buffer[27], "MAME Compressed Hard Disk", 20);   // 27-46: model number
	m_identify_buffer[47] = 0x8010;                // 47: read/write multiple support (16 sectors)
	m_identify_buffer[49] = 0x0f03;                // 49: capabilities
	m_identify_buffer[51] = 2;                     // 51: PIO data transfer cycle timing mode
	m_identify_buffer[52] = 2;                     // 52: single word DMA transfer cycle timing mode
	m_identify_buffer[53] = 3;                     // 53: field validity
	m_identify_buffer[54] = m_num_cylinders;       // 54: current logical cylinders
	m_identify_buffer[55] = m_num_heads;           // 55: current logical heads
	m_identify_buffer[56] = m_num_sectors;         // 56: current logical sectors per track
	m_identify_buffer[57] = uint16_t(total_sectors & 0xffff);    // 57-58: current capacity in sectors
	m_identify_buffer[58] = uint16_t(total_sectors >> 16);
	m_identify_buffer[60] = uint16_t(total_sectors & 0xffff);    // 60-61: total user addressable sectors (LBA)
	m_identify_buffer[61] = uint16_t(total_sectors >> 16);
	m_identify_buffer[62] = 0x0007;                // 62: single word DMA transfer
	m_identify_buffer[63] = 0x0407;                // 63: multiword DMA transfer
	m_identify_buffer[64] = 0x0003;                // 64: flow control PIO transfer modes supported
	m_identify_buffer[65] = 0x78;                  // 65: minimum multiword DMA transfer cycle time per word
	m_identify_buffer[66] = 0x78;                  // 66: recommended multiword DMA transfer cycle time
	m_identify_buffer[67] = 0x014d;                // 67: minimum PIO transfer cycle time without flow control
	m_identify_buffer[68] = 0x78;                  // 68: minimum PIO transfer cycle time with IORDY
	m_identify_buffer[100] = uint16_t(total_sectors & 0xffff);   // 100-103: maximum 48-bit LBA
	m_identify_buffer[101] = uint16_t(total_sectors >> 16);

	if (total_sectors >= 16514064)
	{
		// CHS limit
		m_identify_buffer[1] = 16383;
		m_identify_buffer[3] = 16;
		m_identify_buffer[6] = 63;
		m_identify_buffer[54] = 16383;
		m_identify_buffer[55] = 16;
		m_identify_buffer[56] = 63;
		m_identify_buffer[57] = 16514064 & 0xffff;
		m_identify_buffer[58] = 16514064 >> 16;
	}

	if (total_sectors > 268435455)
	{
		// LBA limit
		m_identify_buffer[60] = 268435455 & 0xffff;
		m_identify_buffer[61] = 268435455 >> 16;
	}
}

uint8_t AtaDisk::calculate_status()
{
	uint8_t result = m_status;

	// IDX once a rotation: the first status read more than 1/90 s after the last one that showed it (or after start)
	const uint64_t elapsed = m_now > m_last_status_ns ? m_now - m_last_status_ns : 0;
	if (elapsed * 90 > 1000000000ull)
	{
		result |= IDE_STATUS_IDX;
		m_last_status_ns = m_now;
	}
	return result;
}

void AtaDisk::signature()
{
	m_sector_count = 1;
	m_sector_number = 1;
	m_cylinder_low = 0;
	m_cylinder_high = 0;
	m_device_head = 0;
}

void AtaDisk::finished_command()
{
	const int total_sectors = m_num_cylinders * m_num_heads * m_num_sectors;

	switch (m_command)
	{
	case IDE_COMMAND_IDENTIFY_DEVICE:
		if (m_can_identify_device)
		{
			for (int w = 0; w < 256; w++)
			{
				m_buffer[w * 2] = uint8_t(m_identify_buffer[w]);
				m_buffer[w * 2 + 1] = uint8_t(m_identify_buffer[w] >> 8);
			}
			m_status |= IDE_STATUS_DRQ;
		}
		else
		{
			m_status |= IDE_STATUS_ERR;
			m_error = IDE_ERROR_NONE;
		}
		set_irq(1);
		break;

	case IDE_COMMAND_SET_CONFIG:
		// INITIALIZE DEVICE PARAMETERS: the CHS translation changes; the identify page stays as it was
		m_num_sectors = uint8_t(m_sector_count);
		m_num_heads = uint8_t((m_device_head & IDE_DEVICE_HEAD_HS) + 1);
		set_irq(1);
		break;

	case IDE_COMMAND_READ_SECTORS:
	case IDE_COMMAND_READ_SECTORS_NORETRY:
	case IDE_COMMAND_READ_MULTIPLE:
	case IDE_COMMAND_VERIFY_SECTORS:
	case IDE_COMMAND_VERIFY_SECTORS_NORETRY:
	case IDE_COMMAND_READ_DMA:
	case IDE_COMMAND_READ_BUFFER:
		finished_read();
		break;

	case IDE_COMMAND_WRITE_SECTORS:
	case IDE_COMMAND_WRITE_SECTORS_NORETRY:
	case IDE_COMMAND_WRITE_MULTIPLE:
	case IDE_COMMAND_WRITE_DMA:
	case IDE_COMMAND_WRITE_BUFFER:
		finished_write();
		break;

	case IDE_COMMAND_RECALIBRATE:
		set_irq(1);
		break;

	case IDE_COMMAND_READ_NATIVE_MAX_ADDRESS:
		// (MAME puts it in the buffer but never raises DRQ)
		m_buffer[0] = uint8_t(uint32_t(total_sectors) >> 24);
		m_buffer[1] = uint8_t(uint32_t(total_sectors) >> 16);
		m_buffer[2] = uint8_t(uint32_t(total_sectors) >> 8);
		m_buffer[3] = uint8_t(total_sectors);
		set_irq(1);
		break;

	default:
		base_finished_command();
		break;
	}
}

void AtaDisk::next_sector()
{
	uint8_t cur_head = m_device_head & IDE_DEVICE_HEAD_HS;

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
	else
	{
		m_sector_number++;
		if (m_sector_number > m_num_sectors)
		{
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

	// (a head carry out of LBA bit 27 is masked off with the HS bits, as in MAME)
	m_device_head = uint8_t((m_device_head & ~IDE_DEVICE_HEAD_HS) | (cur_head & IDE_DEVICE_HEAD_HS));
	m_cur_lba = lba_address();
}

uint64_t AtaDisk::seek_time()
{
	const int sectors_per_cylinder = m_num_heads * m_num_sectors;
	if (sectors_per_cylinder == 0 || m_num_cylinders == 0)
		return 0;

	// (MAME's mix of signed and unsigned division kept: a CHS sector 0 is LBA -1, in cylinder 0)
	const int new_lba = int(lba_address());
	const int old_cylinder = int(m_cur_lba / uint32_t(sectors_per_cylinder));
	const int new_cylinder = new_lba / sectors_per_cylinder;
	const int diff = std::abs(old_cylinder - new_cylinder);

	m_cur_lba = uint32_t(new_lba);

	if (diff == 0)
		return TIME_BETWEEN_SECTORS;

	// full stroke * diff / cylinders, rounded up to the next nanosecond (MAME keeps attoseconds)
	const uint64_t seek = (TIME_FULL_STROKE_SEEK * uint64_t(diff) + m_num_cylinders - 1) / m_num_cylinders;
	return seek + TIME_AVERAGE_ROTATIONAL_LATENCY;
}

void AtaDisk::fill_buffer()
{
	switch (m_command)
	{
	case IDE_COMMAND_IDENTIFY_DEVICE:
		break;

	case IDE_COMMAND_READ_MULTIPLE:
		if (m_sector_count > 0)
			m_sector_count--;
		if (m_sector_count > 0)
			finished_read();               // the next sector of the block at once
		break;

	case IDE_COMMAND_READ_BUFFER:
		set_irq(1);
		break;

	default:
		if (m_sector_count > 0)
			m_sector_count--;
		if (m_sector_count > 0)
		{
			set_irq(0);
			// (READ DMA adds m_dma_transfer_time, which is 0 on this board)
			start_busy(TIME_BETWEEN_SECTORS, PARAM_COMMAND);
		}
		break;
	}
}

void AtaDisk::finished_read()
{
	const uint32_t lba = lba_address();
	const int read_status = m_command == IDE_COMMAND_READ_BUFFER ? 1 : read_sector(lba, m_buffer.data());

	if (read_status)
	{
		// advance unless this is the last sector (MAME: "Gauntlet: Dark Legacy checks to make sure we stop on the last sector")
		if (m_sector_count != 1)
			next_sector();

		// READ MULTIPLE interrupts at the start of each block, the others at each sector
		if (--m_sectors_until_int == 0 || (m_sector_count == 1 && m_command != IDE_COMMAND_READ_MULTIPLE))
		{
			m_sectors_until_int = m_command == IDE_COMMAND_READ_MULTIPLE ? m_block_count : 1;
			set_irq(1);
		}

		if (m_command == IDE_COMMAND_VERIFY_SECTORS || m_command == IDE_COMMAND_VERIFY_SECTORS_NORETRY)
			read_buffer_empty();           // nothing to transfer: on to the next sector
		else
		{
			m_status |= IDE_STATUS_DRQ;
			if (m_command == IDE_COMMAND_READ_DMA)
				set_dmarq(1);
		}
	}
	else
	{
		m_status |= IDE_STATUS_ERR;
		m_error = IDE_ERROR_BAD_SECTOR;
		set_irq(1);
	}
}

void AtaDisk::read_first_sector()
{
	// (no ATA passwords are set on this board, so MAME's security check never fails)
	if (m_command == IDE_COMMAND_READ_BUFFER)
		start_busy(TIME_BETWEEN_SECTORS, PARAM_COMMAND);   // (seek_time() would change m_cur_lba)
	else
		start_busy(seek_time(), PARAM_COMMAND);
}

void AtaDisk::process_buffer()
{
	if (m_command == IDE_COMMAND_SECURITY_UNLOCK || m_command == IDE_COMMAND_SECURITY_DISABLE_PASSWORD)
	{
		// (no passwords: nothing to unlock)
	}
	else if (m_command == IDE_COMMAND_WRITE_BUFFER)
		set_irq(1);
	else if (m_command == IDE_COMMAND_WRITE_MULTIPLE && m_sectors_until_int != 1)
		finished_write();                  // within a block: written at once
	else
		start_busy(TIME_PER_SECTOR_WRITE, PARAM_COMMAND);
}

void AtaDisk::finished_write()
{
	const uint32_t lba = lba_address();
	const int count = m_command == IDE_COMMAND_WRITE_BUFFER ? 1 : write_sector(lba, m_buffer.data());

	if (count == 1)
	{
		if (m_sector_count != 1)
			next_sector();

		if (--m_sectors_until_int == 0 || m_sector_count == 1)
		{
			m_sectors_until_int = m_command == IDE_COMMAND_WRITE_MULTIPLE ? m_block_count : 1;
			set_irq(1);
		}

		if (m_sector_count > 0)
			m_sector_count--;

		if (m_sector_count > 0)
		{
			m_status |= IDE_STATUS_DRQ;
			if (m_command == IDE_COMMAND_WRITE_DMA)
				set_dmarq(1);
		}
	}
	else
	{
		m_status |= IDE_STATUS_ERR;
		m_error = IDE_ERROR_BAD_SECTOR;
		set_irq(1);
	}
}

void AtaDisk::process_command()
{
	m_sectors_until_int = 0;
	m_buffer_size = SECTOR_SIZE;

	switch (m_command)
	{
	case IDE_COMMAND_READ_SECTORS:
	case IDE_COMMAND_READ_SECTORS_NORETRY:
		m_sectors_until_int = 1;
		read_first_sector();
		break;

	case IDE_COMMAND_READ_BUFFER:
		m_sectors_until_int = 1;
		m_buffer_offset = 0;
		read_first_sector();
		break;

	case IDE_COMMAND_READ_MULTIPLE:
		m_sectors_until_int = 1;
		read_first_sector();
		break;

	case IDE_COMMAND_VERIFY_SECTORS:
	case IDE_COMMAND_VERIFY_SECTORS_NORETRY:
		m_sectors_until_int = m_sector_count;
		read_first_sector();
		break;

	case IDE_COMMAND_READ_DMA:
		m_sectors_until_int = m_sector_count;
		read_first_sector();
		break;

	case IDE_COMMAND_WRITE_SECTORS:
	case IDE_COMMAND_WRITE_SECTORS_NORETRY:
		m_sectors_until_int = 1;
		m_status |= IDE_STATUS_DRQ;
		break;

	case IDE_COMMAND_WRITE_BUFFER:
		m_sectors_until_int = 1;
		m_buffer_offset = 0;
		m_status |= IDE_STATUS_DRQ;
		break;

	case IDE_COMMAND_WRITE_MULTIPLE:
		m_sectors_until_int = m_block_count;
		m_status |= IDE_STATUS_DRQ;
		break;

	case IDE_COMMAND_WRITE_DMA:
		m_sectors_until_int = m_sector_count;
		m_status |= IDE_STATUS_DRQ;
		set_dmarq(1);
		break;

	case IDE_COMMAND_SECURITY_UNLOCK:
	case IDE_COMMAND_SECURITY_DISABLE_PASSWORD:
		m_status |= IDE_STATUS_DRQ;
		set_irq(1);
		break;

	case IDE_COMMAND_IDENTIFY_DEVICE:
	case IDE_COMMAND_RECALIBRATE:
	case IDE_COMMAND_SET_CONFIG:
	case IDE_COMMAND_READ_NATIVE_MAX_ADDRESS:
		start_busy(MINIMUM_COMMAND_TIME, PARAM_COMMAND);
		break;

	case IDE_COMMAND_IDLE:
	case IDE_COMMAND_SET_MAX:
	case IDE_COMMAND_SEEK:
		// done at once (SEEK does not move m_cur_lba, so the next read still pays the seek)
		set_irq(1);
		break;

	case IDE_COMMAND_SET_BLOCK_COUNT:
		// SET MULTIPLE MODE: any count is taken (0 written means 256), no check against identify word 47
		m_block_count = m_sector_count;
		set_irq(1);
		break;

	default:
		base_process_command();
		break;
	}
}

int AtaDisk::read_sector(uint32_t lba, uint8_t *buffer)
{
	const auto it = m_overlay.find(lba);
	if (it != m_overlay.end())
	{
		std::memcpy(buffer, it->second.data(), SECTOR_SIZE);
		return 1;
	}
	if (!m_chd || lba >= m_units)
		return 0;
	const uint64_t byte = uint64_t(lba) * SECTOR_SIZE;
	const uint32_t hunk = uint32_t(byte / m_hunk_bytes);
	if (hunk != m_cached_hunk)
	{
		if (chd_read(m_chd, hunk, m_hunk.data()) != CHDERR_NONE)
		{
			m_cached_hunk = 0xffffffffu;
			return 0;
		}
		m_cached_hunk = hunk;
	}
	std::memcpy(buffer, m_hunk.data() + byte % m_hunk_bytes, SECTOR_SIZE);
	return 1;
}

int AtaDisk::write_sector(uint32_t lba, const uint8_t *buffer)
{
	// (MAME writes into the CHD's diff file; past the end of the disk the write fails)
	if (!m_chd || lba >= m_units)
		return 0;
	std::memcpy(m_overlay[lba].data(), buffer, SECTOR_SIZE);
	return 1;
}

//-------------------------------------------------
// the overlay as a blob: "ATAO", sector count, then lba + 512 bytes per sector (little endian)
//-------------------------------------------------

std::vector<uint8_t> AtaDisk::save_overlay() const
{
	std::vector<uint8_t> blob = { 'A', 'T', 'A', 'O' };
	put_u32le(blob, uint32_t(m_overlay.size()));
	for (const auto &s : m_overlay)
	{
		put_u32le(blob, s.first);
		blob.insert(blob.end(), s.second.begin(), s.second.end());
	}
	return blob;
}

bool AtaDisk::load_overlay(const std::vector<uint8_t> &blob)
{
	if (blob.size() < 8 || std::memcmp(blob.data(), "ATAO", 4) != 0)
		return false;
	const uint32_t n = get_u32le(&blob[4]);
	if (blob.size() != 8 + uint64_t(n) * (4 + SECTOR_SIZE))
		return false;
	m_overlay.clear();
	const uint8_t *p = blob.data() + 8;
	for (uint32_t i = 0; i < n; i++, p += 4 + SECTOR_SIZE)
		std::memcpy(m_overlay[get_u32le(p)].data(), p + 4, SECTOR_SIZE);
	return true;
}

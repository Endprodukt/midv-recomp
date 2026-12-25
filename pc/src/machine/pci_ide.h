// license:BSD-3-Clause
// copyright-holders:Ted Green, smf, Olivier Galibert
// Port of MAME's PCI IDE controller for the PC port (California Speed's National PC87415 on the Seattle board): the device
// logic as in MAME, the framework around it replaced. Followed sources (MAME, BSD-3-Clause):
//   src/devices/machine/pci-ide.cpp/.h     ide_pci_device                      (copyright-holders: Ted Green)
//   src/devices/machine/pci.cpp/.h         pci_device (config header, BARs)    (copyright-holders: Olivier Galibert)
//   src/devices/machine/idectrl.cpp/.h     ide_controller_32 / bus_master_ide  (copyright-holders: smf)
//   src/devices/bus/ata/ataintf.cpp/.h     abstract_ata_interface_device       (copyright-holders: smf)
//   src/devices/bus/ata/atadev.cpp, hdd.cpp                                     (copyright-holders: smf)
//   src/devices/machine/atahle.cpp/.h      device_ata_hle_interface            (copyright-holders: smf)
//   src/devices/machine/atastorage.cpp/.h  ata mass storage / ide_hdd_device_base (copyright-holders: smf)
//
// What it is: MAME's IDE_PCI device as seattle.cpp configures it (main id 0x100b0002, revision 1, subsystem 0,
// set_legacy_top(0x0a0), default programming interface 0x8a) with its two bus-master channels "ide" and "ide2".
// Channel 1 master is the IDE hard disk backed by the CHD; channel 2 master is an IDE hard disk without an image (as
// MAME's slot default "hdd" with nothing mounted). Slaves are left out (MAME's slot default there is an ATAPI CD-ROM
// without a disc; see the notes in pci_ide.cpp). Timing goes through msched timers exactly where MAME uses emu_timers.
//
// Address conventions (all little-endian, 32-bit data with a byte-lane mask, as MAME's PCI spaces):
//  * config_read/config_write: reg = dword index into this function's configuration space (byte address reg*4), as the
//    GT64010's config_data cycle reaches pci_device::config_map. Bytes 0x00..0xff (reg 0..63).
//  * io_read/io_write: pci_addr = the PCI I/O space address, i.e. what the GT64010's master_io_r/w passes on:
//    proc_window_start(PCI_IO_LO) + offset*4 = the CPU physical address inside the PCI I/O window (io_offset is 0).
//    Any byte address may be passed; it is aligned down to the dword and the mask selects the byte lanes.
//    After reset (legacy mode, programming interface bit 0/2 clear) the device decodes
//      0x0a0001f0-0x0a0001f7 channel 1 command block, 0x0a0003f4-0x0a0003f7 channel 1 control (0x3f6 alt status/devctl),
//      0x0a000170-0x0a000177 channel 2 command block, 0x0a000374-0x0a000377 channel 2 control,
//      BAR4 (bus master registers, 16 bytes, reset value 0xf00): +0 ch1 cmd/status, +4 ch1 PRD pointer, +8/+c ch2.
//    BARs 0..3 are only used for decoding once the programming interface selects native mode (MAME's prog_if_w).
//  * mem_read/mem_write: the device has no memory BARs; these always return false (kept for the owner's decoder).
//  * DMA: dma_read32(addr) / dma_write32(addr, data, mem_mask) access the PCI memory space at a dword-aligned
//    address (the GT64010 maps its RAS banks there); MAME's bus master moves bytes through that space, so writes come
//    with a byte-lane mask.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "emu/mame_sched.h"

class ChdReader;

namespace pciide {
class AtaHdd;
class BusMasterIde;
using SectorMap = std::map<uint32_t, std::array<uint8_t, 512>>;
}

class PciIde
{
public:
	// device_start: allocates the timers (in s; their callbacks point into this object, so s must not run timers after
	// this object is gone), sets up the BARs
	explicit PciIde(msched::scheduler &s);
	// another controller of MAME's IDE_PCI: its id, revision and where the legacy ports lie (the Vegas board's CMD PCI0646:
	// 0x10950646, 0x05, 0x000 - with its interrupt status in configuration register 0x50, as MAME's ide_pci_device has it)
	PciIde(msched::scheduler &s, uint32_t main_id, uint8_t revision, uint32_t legacy_top);
	~PciIde();
	PciIde(const PciIde &) = delete;
	PciIde &operator=(const PciIde &) = delete;

	// Channel 1 master. Call before reset() (MAME mounts the image before the first reset). The CHD must have 512-byte
	// sectors and 'GDDD' geometry; its 'IDNT' metadata (512 bytes) becomes the IDENTIFY data when present.
	bool attach_disk(ChdReader *chd, std::string &err);

	// device_reset of ide_pci_device and its channels (drive reset: busy for 2 ms detect + 2 ms diagnostic)
	void reset();

	// PCI configuration space of this function
	uint32_t config_read(int reg, uint32_t mask);
	void config_write(int reg, uint32_t data, uint32_t mask);

	// PCI I/O and memory space accesses; false if the address is not this device's
	bool io_read(uint32_t pci_addr, uint32_t mask, uint32_t &data);
	bool io_write(uint32_t pci_addr, uint32_t data, uint32_t mask);
	bool mem_read(uint32_t pci_addr, uint32_t mask, uint32_t &data);
	bool mem_write(uint32_t pci_addr, uint32_t data, uint32_t mask);

	std::function<void(int)> irq_cb;                                                 // to MIPS IRQ2 (both channels)
	std::function<uint32_t(uint32_t addr)> dma_read32;                               // PCI memory, dword aligned
	std::function<void(uint32_t addr, uint32_t data, uint32_t mem_mask)> dma_write32;

	// the write overlay (sectors written by the game, lba -> data); reads check it before the CHD
	const pciide::SectorMap &written_sectors() const { return m_overlay; }
	void set_written_sectors(const pciide::SectorMap &m) { m_overlay = m; }
	void clear_written_sectors() { m_overlay.clear(); }

	// information for tools and logs
	bool decode_io(uint32_t pci_addr, int &bank, uint32_t &offset) const;   // which BAR (0..4) and dword offset
	uint32_t bank_address(int bank) const { return uint32_t(m_bank[bank].adr); }
	uint32_t pclass() const { return m_pclass; }
	void disk_geometry(uint32_t &cyls, uint32_t &heads, uint32_t &secs) const;

private:
	enum { M_MEM = 0, M_IO = 1, M_64D = 2, M_64A = 4, M_PREF = 8, M_DISABLED = 16 };
	struct bank_info { uint64_t adr; uint32_t size; int flags; };

	// pci_device
	uint32_t pci_address_base_r(int offset);
	void pci_address_base_w(int offset, uint32_t data, uint32_t mem_mask = 0xffffffff);
	void command_w(uint16_t data, uint16_t mem_mask);
	void expansion_base_w(uint32_t data, uint32_t mem_mask);
	// ide_pci_device
	void ide_interrupt(int state);
	void prog_if_w(uint8_t data);
	uint32_t address_base_r(int offset);
	void address_base_w(int offset, uint32_t data);
	void subsystem_id_w(uint32_t data);
	uint32_t bank_read(int bank, uint32_t offset, uint32_t mem_mask);
	void bank_write(int bank, uint32_t offset, uint32_t data, uint32_t mem_mask);

	msched::scheduler &m_sched;
	std::unique_ptr<pciide::BusMasterIde> m_ide, m_ide2;
	std::unique_ptr<pciide::AtaHdd> m_hdd, m_hdd2;
	pciide::SectorMap m_overlay;

	// pci_device state
	uint32_t m_main_id = 0x100b0002, m_subsystem_id = 0;
	uint32_t m_pclass = 0x01018a;
	uint8_t m_revision = 0x01;
	uint16_t m_command = 0, m_command_mask = 0x01bf, m_status = 0;
	uint32_t m_expansion_rom_base = 0;
	uint8_t m_intr_line = 0xff, m_intr_pin = 0, m_minimum_grant = 0, m_maximum_latency = 0;
	bank_info m_bank[6] = {};
	int m_bank_count = 0;
	int m_bank_reg[6] = { -1, -1, -1, -1, -1, -1 };   // bank_reg_infos[].bank (no 64-bit BARs here)

	// ide_pci_device state
	uint32_t m_pci_bar[6] = {};
	uint32_t m_legacy_top = 0x0a0;
	uint32_t m_pif = 0x8a;
	uint32_t m_config_data[0x10] = {};
};

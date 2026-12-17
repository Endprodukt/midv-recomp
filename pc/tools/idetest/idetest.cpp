// Headless test of the PCI IDE port (src/machine/pci_ide.*) against California Speed's CHD: configures the PC87415 as a
// boot ROM would, IDENTIFY, PIO reads, READ MULTIPLE, bus-master READ DMA through a PRD table in a fake host memory,
// PIO and DMA writes into the overlay and their read-back. Never writes to the CHD.
//   idetest [path to calspeed.chd]
#include "machine/chd_reader.h"
#include "machine/pci_ide.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using msched::attotime;

static int g_fail = 0;
#define CHECK(cond, ...) do { if (!(cond)) { g_fail++; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

namespace {

constexpr uint32_t CMD_BASE = 0x0a0001f0;   // legacy primary command block (set_legacy_top(0x0a0))
constexpr uint32_t CTL_BASE = 0x0a0003f4;   // legacy primary control block (alt status at +2)
constexpr uint32_t BM_BASE = 0x0a000f00;    // where the test programs BAR4

struct Rig
{
	msched::scheduler sched;
	msched::exec_device *cpu = nullptr;
	int icount = 0;
	PciIde ide{ sched };
	std::vector<uint8_t> host = std::vector<uint8_t>(0x100000);   // PCI memory 0.. = host RAM
	int irq = 0, irq_edges = 0;
	attotime irq_time;

	Rig()
	{
		cpu = &sched.add_device(48'000'000, 1);   // a stand-in CPU that only lets time pass
		cpu->icountptr = &icount;
		cpu->run = [this](int) { icount = 0; };
		cpu->set_input = [](int, int) {};
		cpu->device_reset = [] {};
		ide.irq_cb = [this](int st) { if (st && !irq) { irq_edges++; irq_time = sched.time(); } irq = st; };
		ide.dma_read32 = [this](uint32_t a) -> uint32_t
		{
			if (a + 4 > host.size()) return 0xffffffff;
			uint32_t v; std::memcpy(&v, &host[a], 4); return v;
		};
		ide.dma_write32 = [this](uint32_t a, uint32_t d, uint32_t m)
		{
			if (a + 4 > host.size()) return;
			uint32_t v; std::memcpy(&v, &host[a], 4); v = (v & ~m) | (d & m); std::memcpy(&host[a], &v, 4);
		};
	}

	// byte register n (0..7) of the command block
	uint8_t rd(int n)
	{
		uint32_t d = 0;
		const int sh = (n & 3) * 8;
		if (!ide.io_read(CMD_BASE + (n & ~3), 0xffu << sh, d)) { g_fail++; std::printf("FAIL: io_read not decoded\n"); }
		return uint8_t(d >> sh);
	}
	void wr(int n, uint8_t v)
	{
		const int sh = (n & 3) * 8;
		if (!ide.io_write(CMD_BASE + (n & ~3), uint32_t(v) << sh, 0xffu << sh)) { g_fail++; std::printf("FAIL: io_write not decoded\n"); }
	}
	uint8_t alt_status() { uint32_t d = 0; ide.io_read(CTL_BASE + 2, 0x00ff0000, d); return uint8_t(d >> 16); }
	uint16_t data16() { uint32_t d = 0; ide.io_read(CMD_BASE, 0x0000ffff, d); return uint16_t(d); }
	void wdata16(uint16_t v) { ide.io_write(CMD_BASE, v, 0x0000ffff); }
	uint32_t bm_rd(int off) { uint32_t d = 0; ide.io_read(BM_BASE + off, 0xffffffff, d); return d; }
	void bm_wr(int off, uint32_t v, uint32_t m) { ide.io_write(BM_BASE + off, v, m); }

	void run_for(const attotime &dt)
	{
		const attotime end = sched.time() + dt;
		while (sched.time() < end) sched.timeslice();
	}
	template <typename P> bool wait(P pred, const attotime &timeout = attotime::from_msec(500))
	{
		const attotime end = sched.time() + timeout;
		while (!pred())
		{
			if (sched.time() >= end) return false;
			sched.timeslice();
		}
		return true;
	}
	void lba_setup(uint32_t lba, uint8_t count)
	{
		wr(2, count);
		wr(3, uint8_t(lba));
		wr(4, uint8_t(lba >> 8));
		wr(5, uint8_t(lba >> 16));
		wr(6, uint8_t(0xe0 | ((lba >> 24) & 0x0f)));
	}
};

std::string ident_string(const uint16_t *w, int first, int count)
{
	std::string s;
	for (int i = 0; i < count; i++) { s += char(w[first + i] >> 8); s += char(w[first + i] & 0xff); }
	while (!s.empty() && s.back() == ' ') s.pop_back();
	return s;
}

} // namespace

int main(int argc, char **argv)
{
	const std::string path = argc > 1 ? argv[1] : "D:/Mame/roms/calspeed/calspeed.chd";
	ChdReader chd;
	std::string err;
	if (!chd.open(path, err)) { std::printf("cannot open %s: %s\n", path.c_str(), err.c_str()); return 2; }

	Rig r;
	if (!r.ide.attach_disk(&chd, err)) { std::printf("attach_disk: %s\n", err.c_str()); return 2; }
	r.ide.reset();

	// ---- PCI configuration, as the boot ROM does it
	const uint32_t id = r.ide.config_read(0, 0xffffffff);
	std::printf("PCI id %08x  class/rev %08x  cmd/status %08x  int %08x\n", id, r.ide.config_read(2, 0xffffffff),
		r.ide.config_read(1, 0xffffffff), r.ide.config_read(15, 0xffffffff));
	CHECK(id == 0x0002100b, "vendor/device id %08x", id);
	CHECK(r.ide.config_read(2, 0xffffffff) == 0x01018a01, "class/rev");
	for (int b = 0; b < 6; b++)
	{
		r.ide.config_write(4 + b, 0xffffffff, 0xffffffff);
		const uint32_t size = r.ide.config_read(4 + b, 0xffffffff);
		std::printf("BAR%d sizing read %08x\n", b, size);
	}
	r.ide.config_write(4, 0x0a0001f0, 0xffffffff);
	r.ide.config_write(5, 0x0a0003f4, 0xffffffff);
	r.ide.config_write(6, 0x0a000170, 0xffffffff);
	r.ide.config_write(7, 0x0a000374, 0xffffffff);
	r.ide.config_write(8, BM_BASE, 0xffffffff);
	r.ide.config_write(1, 0x0005, 0x0000ffff);   // I/O + bus master
	for (int b = 0; b < 5; b++)
		std::printf("BAR%d = %08x  (decodes at %08x)\n", b, r.ide.config_read(4 + b, 0xffffffff), r.ide.bank_address(b));
	std::printf("command %04x\n", r.ide.config_read(1, 0xffff) & 0xffff);
	CHECK((r.ide.config_read(1, 0xffff) & 0x7) == 0x7, "command register");
	CHECK(r.ide.bank_address(0) == CMD_BASE && r.ide.bank_address(4) == BM_BASE, "decoding addresses");
	uint32_t dummy;
	CHECK(!r.ide.io_read(0x0a000200, 0xff, dummy), "0x0a000200 must not decode");
	CHECK(!r.ide.mem_read(0, 0xffffffff, dummy), "no memory BARs");

	// ---- reset: busy 2 ms detect + 2 ms diagnostic
	std::printf("status right after reset %02x\n", r.rd(7));
	CHECK(r.rd(7) & 0x80, "BSY after reset");
	CHECK(r.wait([&] { return (r.alt_status() & 0x80) == 0; }), "reset never finished");
	std::printf("status after reset %02x (t=%.6f s)  error %02x  count %02x  sector %02x\n", r.rd(7), r.sched.time().as_double(), r.rd(1), r.rd(2), r.rd(3));
	CHECK((r.rd(7) & 0xd0) == 0x50, "DRDY|DSC after reset");
	CHECK(r.rd(1) == 0x01, "diagnostic passed");

	// ---- IDENTIFY DEVICE
	uint16_t ident[256];
	r.wr(6, 0xa0);
	r.irq_edges = 0;
	r.wr(7, 0xec);
	CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ after IDENTIFY");
	CHECK(r.rd(7) & 0x08, "DRQ after IDENTIFY");
	CHECK(r.irq == 0, "reading status clears the IRQ");
	for (auto &w : ident) w = r.data16();
	CHECK((r.alt_status() & 0x08) == 0, "DRQ cleared after 512 bytes");
	const uint32_t lba_secs = ident[60] | (uint32_t(ident[61]) << 16);
	std::printf("IDENTIFY: model '%s'  firmware '%s'  serial '%s'\n", ident_string(ident, 27, 20).c_str(),
		ident_string(ident, 23, 4).c_str(), ident_string(ident, 10, 10).c_str());
	std::printf("          CHS %u/%u/%u  LBA sectors %u (%.1f MB)  caps %04x  mult %04x  dma mw %04x  irq at t=%.6f s\n",
		ident[1], ident[3], ident[6], lba_secs, lba_secs / 2048.0, ident[49], ident[47], ident[63], r.irq_time.as_double());
	uint32_t cyl, hd, sc, bps;
	chd.geometry(cyl, hd, sc, bps);
	CHECK(ident[1] == cyl && ident[3] == hd && ident[6] == sc, "geometry");
	CHECK(lba_secs == cyl * hd * sc, "LBA sector count");

	// ---- PIO READ SECTORS, LBA 1
	uint8_t ref[512], buf[512];
	r.lba_setup(1, 1);
	const attotime t0 = r.sched.time();
	r.wr(7, 0x20);
	CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ after READ SECTORS");
	std::printf("READ SECTORS lba 1: IRQ after %.1f us, status %02x\n", (r.irq_time - t0).as_double() * 1e6, r.rd(7));
	for (int i = 0; i < 256; i++) { const uint16_t w = r.data16(); buf[i * 2] = uint8_t(w); buf[i * 2 + 1] = uint8_t(w >> 8); }
	chd.read_sector(1, ref);
	std::printf("sector 1: %02x %02x %02x %02x %02x %02x %02x %02x\n", buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7]);
	CHECK(buf[0] == 0x0d && buf[1] == 0xf0 && buf[2] == 0xed && buf[3] == 0xfe, "sector 1 signature");
	CHECK(std::memcmp(buf, ref, 512) == 0, "PIO sector 1 equals the CHD");
	std::printf("after read: status %02x  count %02x  lba %02x%02x%02x\n", r.rd(7), r.rd(2), r.rd(5), r.rd(4), r.rd(3));

	// ---- SET MULTIPLE 4 + READ MULTIPLE 8 sectors from LBA 2000, 32-bit data reads
	r.wr(2, 4);
	r.wr(7, 0xc6);
	CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ after SET MULTIPLE");
	r.rd(7);
	{
		std::vector<uint8_t> got(8 * 512);
		r.lba_setup(2000, 8);
		r.wr(7, 0xc4);
		size_t pos = 0;
		int blocks = 0;
		while (pos < got.size())
		{
			if (!r.wait([&] { return r.irq != 0; })) { CHECK(false, "READ MULTIPLE stalled at %zu", pos); break; }
			r.rd(7);
			blocks++;
			for (int i = 0; i < 4 * 128; i++)
			{
				uint32_t d = 0;
				r.ide.io_read(CMD_BASE, 0xffffffff, d);
				std::memcpy(&got[pos], &d, 4);
				pos += 4;
			}
		}
		bool ok = true;
		for (int s = 0; s < 8; s++) { chd.read_sector(2000 + s, ref); ok &= std::memcmp(&got[s * 512], ref, 512) == 0; }
		std::printf("READ MULTIPLE 8 @2000 (block 4): %d interrupts, data %s\n", blocks, ok ? "ok" : "WRONG");
		CHECK(ok && blocks == 2, "READ MULTIPLE");
	}

	// ---- bus master READ DMA: 6 sectors from LBA 123456, two PRD entries
	auto put32 = [&](uint32_t a, uint32_t v) { std::memcpy(&r.host[a], &v, 4); };
	{
		const uint32_t prd = 0x1000;
		put32(prd + 0, 0x10000); put32(prd + 4, 0x0400);                 // 2 sectors
		put32(prd + 8, 0x20002); put32(prd + 12, 0x80000000u | 0x0800);  // 4 sectors, last, odd word address
		r.bm_wr(4, prd, 0xffffffff);
		r.bm_wr(0, 0x00060000, 0x00ff0000);   // clear IRQ/ERR in the status
		r.bm_wr(0, 0x08, 0x000000ff);         // direction: to memory
		r.lba_setup(123456, 6);
		r.wr(7, 0xc8);
		const attotime td = r.sched.time();
		r.bm_wr(0, 0x09, 0x000000ff);         // start
		std::printf("bus master after start: %08x\n", r.bm_rd(0));
		CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ after READ DMA");
		const uint32_t bms = r.bm_rd(0);
		std::printf("READ DMA 6 @123456: IRQ after %.1f us, bus master cmd/status %08x, drive status %02x\n",
			(r.irq_time - td).as_double() * 1e6, bms, r.rd(7));
		CHECK(((bms >> 16) & 0x05) == 0x04, "bus master: IRQ set, active clear");
		bool ok = true;
		for (int s = 0; s < 6; s++)
		{
			chd.read_sector(123456 + s, ref);
			const uint32_t a = s < 2 ? 0x10000 + s * 512 : 0x20002 + (s - 2) * 512;
			if (std::memcmp(&r.host[a], ref, 512) != 0) { ok = false; std::printf("  sector %d differs\n", s); }
		}
		CHECK(ok, "DMA data equals the CHD");
		std::printf("DMA data %s\n", ok ? "ok" : "WRONG");
		r.bm_wr(0, 0x00040000, 0x00ff0000);
		r.bm_wr(0, 0x00, 0x000000ff);
		CHECK(((r.bm_rd(0) >> 16) & 0x04) == 0, "bus master IRQ cleared");
	}

	// ---- PIO WRITE SECTORS into the overlay, read back
	{
		r.lba_setup(5000, 1);
		r.wr(7, 0x30);
		CHECK(r.wait([&] { return (r.alt_status() & 0x88) == 0x08; }), "no DRQ after WRITE SECTORS");
		for (int i = 0; i < 256; i++) r.wdata16(uint16_t(0xa500 + i));
		CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ after WRITE SECTORS");
		std::printf("WRITE SECTORS @5000: status %02x, overlay %zu sector(s)\n", r.rd(7), r.ide.written_sectors().size());
		CHECK(r.ide.written_sectors().count(5000) == 1, "overlay has lba 5000");
		r.lba_setup(5000, 1);
		r.wr(7, 0x20);
		CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ on read-back");
		r.rd(7);
		bool ok = true;
		for (int i = 0; i < 256; i++) ok &= r.data16() == uint16_t(0xa500 + i);
		CHECK(ok, "PIO read-back of the written sector");
		std::printf("read-back %s\n", ok ? "ok" : "WRONG");
	}

	// ---- WRITE DMA 2 sectors at 7000 from host memory, then READ DMA them back elsewhere
	{
		for (int i = 0; i < 1024; i++) r.host[0x30000 + i] = uint8_t(i * 7 + 3);
		const uint32_t prd = 0x1100;
		put32(prd + 0, 0x30000); put32(prd + 4, 0x80000000u | 0x0400);
		r.bm_wr(4, prd, 0xffffffff);
		r.bm_wr(0, 0x00, 0x000000ff);         // direction: from memory
		r.lba_setup(7000, 2);
		r.wr(7, 0xca);
		r.bm_wr(0, 0x01, 0x000000ff);
		CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ after WRITE DMA");
		std::printf("WRITE DMA 2 @7000: bus master %08x, status %02x, overlay %zu sector(s)\n", r.bm_rd(0), r.rd(7), r.ide.written_sectors().size());
		r.bm_wr(0, 0x00040000, 0x00ff00ff);

		put32(prd + 0, 0x40000);
		r.bm_wr(0, 0x08, 0x000000ff);
		r.lba_setup(7000, 2);
		r.wr(7, 0xc8);
		r.bm_wr(0, 0x09, 0x000000ff);
		CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ after READ DMA back");
		r.rd(7);
		const bool ok = std::memcmp(&r.host[0x30000], &r.host[0x40000], 1024) == 0;
		CHECK(ok, "WRITE DMA / READ DMA round trip");
		std::printf("DMA round trip %s\n", ok ? "ok" : "WRONG");
		CHECK(r.ide.written_sectors().count(7000) == 1 && r.ide.written_sectors().count(7001) == 1, "overlay has 7000/7001");
	}

	// ---- error paths: read past the end, unknown command
	{
		r.lba_setup(cyl * hd * sc, 1);
		r.wr(7, 0x20);
		CHECK(r.wait([&] { return r.irq != 0; }), "no IRQ on read past the end");
		std::printf("read past the end: status %02x error %02x\n", r.rd(7), r.rd(1));
		CHECK((r.rd(7) & 0x01) && r.rd(1) == 0x80, "bad sector error");
		r.wr(7, 0x99);
		std::printf("unknown command 0x99: status %02x error %02x\n", r.rd(7), r.rd(1));
		CHECK((r.rd(7) & 0x01) && r.rd(1) == 0x04, "abort error");
	}

	// ---- secondary channel: a drive without image
	{
		uint32_t d = 0;
		r.ide.io_read(0x0a000174, 0xff000000, d);
		std::printf("secondary channel status %02x\n", d >> 24);
	}

	std::printf("simulated time %.6f s\n", r.sched.time().as_double());
	std::printf(g_fail ? "%d FAILURE(S)\n" : "ALL OK\n", g_fail);
	return g_fail ? 1 : 0;
}

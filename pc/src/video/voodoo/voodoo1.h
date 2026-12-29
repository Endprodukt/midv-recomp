// The 3dfx Voodoo 1 (SST-1) as one object: MAME's voodoo_1_device (ported by tools/port_voodoo.py into voodoo.{h,cpp},
// voodoo_render.*, voodoo_regs.h, rgbutil.*), its screen, and the hooks the owner sets. The MAME headers stay behind this
// class (namespace mvd), so including this header brings none of their names.
//
// Use (as MAME's Seattle board: VOODOO_1_PCI with fbmem 2, tmumem 4/0, status_cycles 1000):
//   voodoo1_device v(2, 4, 0);
//   v.set_scheduler(&sched, &cpu_exec);     // the scheduler and the CPU that is stalled / eats cycles on status reads
//   v.set_status_cycles(1000);
//   v.vblank_cb = ...; v.stall_cb = ...;    // set before device_start (an unset stall_cb: the CPU spins until resumed)
//   v.device_start(); v.device_reset();
//   v.read(offset) / v.write(offset, data, mem_mask)   // offset: dword index within the 16 MB memory BAR
//   v.screen_update(dst, stride, w, h)      // after each frame_cb: the picture of the last complete frame
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "emu/mame_sched.h"
#include "video/voodoo/voodoo_sink.h"

// the screen as the Voodoo's video registers program it (MAME: screen().configure from recompute_video_timing)
struct voodoo_screen_timing
{
	int width, height;                          // total pixels per line, total lines (htotal, vtotal)
	int vis_min_x, vis_max_x, vis_min_y, vis_max_y;   // the visible area within them (inclusive)
	msched::attotime frame_period;
	double refresh_hz;
};

// the chip behind the class: the Voodoo 1, or the Voodoo 3 (MAME's voodoo_3_device, a Banshee with two texture units:
// frame buffer and textures share fbmem_mb, tmu0_mb / tmu1_mb count for nothing; nominal clock 132 MHz). The Voodoo 3
// has three PCI regions: read / write the registers' 32 MB, read_lfb / write_lfb the frame buffer's 32 MB, read_io /
// write_io the 256 bytes of I/O (and the VGA ports through read / write at 0xb0 / 4, as MAME's voodoo_pci_device::vga_r)
enum class voodoo_chip : uint8_t { Voodoo1, Voodoo3 };

class voodoo1_device
{
public:
	static constexpr uint32_t NOMINAL_CLOCK = 50'000'000;
	static constexpr uint32_t NOMINAL_CLOCK_VOODOO3 = 132'000'000;

	voodoo1_device(int fbmem_mb, int tmu0_mb, int tmu1_mb, uint32_t clock = NOMINAL_CLOCK, voodoo_chip chip = voodoo_chip::Voodoo1);
	~voodoo1_device();
	voodoo1_device(const voodoo1_device &) = delete;
	voodoo1_device &operator=(const voodoo1_device &) = delete;

	// configuration, before device_start
	void set_scheduler(msched::scheduler *sched, msched::exec_device *cpu);
	void set_status_cycles(uint32_t cycles);
	void set_vretrace_cycles(uint32_t cycles);   // the CPU cycles a read of vRetrace takes (MAME: 2)
	static void set_mame_palette(bool on);       // (to compare with MAME: a new palette for the texture already set is taken late, issue 14)
	// the chip's time for the pixels of a triangle or a fill, num / den of MAME's (1 pixel a clock; a fill 2): 1 / 1 the chip. Any time
	void set_pixel_time(uint32_t num, uint32_t den);
	// the chip's time for everything it works off (triangles with their set-up, fills, the rest of the FIFO), num / den of
	// MAME's. Any time
	void set_work_time(uint32_t num, uint32_t den);
	void set_screen_defaults(int width, int height, uint32_t refresh_hz);   // the screen until the video registers are set (640x480, 57 Hz)

	// hooks; vblank_cb / pciint_cb / frame_cb / screen_changed_cb / log_cb may change at any time, stall_cb is looked
	// at in device_start (set: the owner stalls the CPU, as Seattle's GT64010 pci_stall; unset: the device suspends
	// the CPU itself until the stall clears, MAME's spin_until_trigger)
	std::function<void(int)> vblank_cb;         // VBLANK start (1) / end (0) at the vsync positions of the video registers
	std::function<void(int)> stall_cb;          // 1: stall the CPU, 0: let it go
	std::function<void(int)> pciint_cb;         // the PCI interrupt (the Voodoo 1 does not raise it)
	std::function<void()> screen_changed_cb;    // the screen timing changed (screen_timing())
	std::function<void()> frame_cb;             // a frame is complete (start of the screen's VBLANK): screen_update has it
	std::function<void(const char *)> log_cb;   // MAME's logerror text; nothing is formatted while unset

	void device_start();
	void device_reset();

	// the 16 MB memory BAR: dword offset (0x000000-0x0fffff: registers, 0x100000-0x1fffff: LFB, 0x200000-: texture)
	uint32_t read(uint32_t offset, uint32_t mem_mask = ~0u);
	void write(uint32_t offset, uint32_t data, uint32_t mem_mask = ~0u);

	// the Voodoo 3's other two regions (dword offsets); on the Voodoo 1 nothing
	uint32_t read_lfb(uint32_t offset, uint32_t mem_mask = ~0u);
	void write_lfb(uint32_t offset, uint32_t data, uint32_t mem_mask = ~0u);
	uint32_t read_io(uint32_t offset, uint32_t mem_mask = ~0u);
	void write_io(uint32_t offset, uint32_t data, uint32_t mem_mask = ~0u);

	// initEnable from the PCI configuration space (voodoo_pci's 0x40)
	void set_init_enable(uint32_t value);

	// the last complete frame (the visible area) as 0x00RRGGBB, through the CLUT and gamma as MAME's update; false
	// before the first frame. dst holds stride pixels per row and at least h rows (w, h: screen_timing's visible area)
	bool screen_update(uint32_t *dst, int stride, int &w, int &h) const;
	// the visible area of the front buffer as it is now (MAME's update for the whole screen at once); for tests and
	// for pictures between frames
	bool screen_update_now(uint32_t *dst, int stride, int &w, int &h);
	bool frame_changed() const;                 // the last complete frame differed from the one before (MAME's UPDATE_HAS_NOT_CHANGED)

	voodoo_screen_timing screen_timing() const;
	int vpos() const;
	uint64_t frame_number() const;

	// the optional observer of what is drawn (nullptr: none)
	void set_draw_sink(voodoo_draw_sink *sink);
	void draw_state(voodoo_draw_state &state);  // the state a sink is given, at any time
	// A mark (0 to 31) for the triangles the CPU writes from now on, given to the sink with each of them
	// (voodoo_triangle_setup::mark), however long it waits in the FIFO. The device itself does nothing with it.
	void set_draw_mark(uint8_t mark);
	// The triangles the CPU writes into the command FIFO from now on are drawn this many pixels further left (0: where they
	// are), however long they wait there: a game whose picture is made wider to the right only (machine/fury.cpp)
	void set_draw_shift(float columns);
	// false: triangles and fast fills are not drawn into the frame buffer (their pixels still counted for the chip's
	// timing, so the game runs the same): with the GPU renderer, which draws them from the sink. LFB writes still land.
	void set_software_raster(bool on);

	// raw access, for tools and tests
	const uint8_t *fbram() const;
	uint32_t fbram_size() const;
	const uint8_t *tmuram(int tmu) const;
	uint32_t tmuram_size(int tmu) const;

private:
	struct impl;
	std::unique_ptr<impl> m;
	int m_scr_w = 640, m_scr_h = 480;
	uint32_t m_scr_hz = 57;
};

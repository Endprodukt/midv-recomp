// Midway V-Unit (Cruis'n USA) machine: TMS320C31 + video DMA + inputs.
// Hardware behaviour follows MAME's midvunit driver (BSD-3-Clause,
// copyright-holders: Aaron Giles); this is a standalone re-implementation.
#pragma once
#include <map>
#include <unordered_map>
#include "rom_patches.h"
#include "../video/texrepl.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../audio/dcs.h"
#include "dcs_worker.h"
#include "../video/video_backend.h"
#include "../cpu/tms320c3x/tms320c3x.h"

// Everything the host feeds into the machine. Bits are active-low like the real boards.
struct MachineInputs
{
	uint16_t in0  = 0xffff;   // coins/start/test/service/volume/gear (active low)
	uint16_t in1  = 0x007f;   // radio + 3 view buttons (active low), motion bits (active high)
	uint16_t dsw  = 0xf9bf;   // dip switches (link master, motion off)
	uint8_t  wheel = 0x80;    // ADC ch1, 0x10..0xf0, 0x80 = centre
	uint8_t  accel = 0x00;    // ADC ch2
	uint8_t  brake = 0x00;    // ADC ch3
	int      gear  = 0;       // 0 = neutral/none, 1..4  (H-pattern emulation on IN0)
};

// IN0 bit assignments
namespace in0bit {
constexpr uint16_t COIN1 = 0x0001, COIN2 = 0x0002, START = 0x0004, TILT = 0x0008, TEST = 0x0010,
                   SERVICE = 0x0040, COIN3 = 0x0080, VOLDN = 0x0100, VOLUP = 0x0200,
                   GEAR4 = 0x0400, GEAR3 = 0x0800, GEAR2 = 0x1000, GEAR1 = 0x2000, COIN4 = 0x4000;
}
namespace in1bit {
constexpr uint16_t RADIO = 0x0002, VIEW1 = 0x0010, VIEW2 = 0x0020, VIEW3 = 0x0040;
}

// One textured/flat quad as submitted by the game through the DMA queue.
struct VQuad
{
	uint16_t dma[16];      // raw queue words
	uint8_t  page;         // destination video page (0/1)
};

class MidVUnit
{
public:
	MidVUnit();
	~MidVUnit();

	bool load_roms(const std::string &zip_path, const std::string &version, std::string &err);
	bool is_world() const { return m_world; }
	// Off Road Challenge (1997): the board of Cruis'n World (the security PIC, the control register, 12 MB of image ROMs)
	// without its protection device at 0x9d0000. m_world stays false: that is the game Cruis'n World and what was found in it.
	bool is_offroad() const { return m_offroad; }
	bool native_schedule_ready() const { return m_sync_ready; }   // the game's waits were found (reset): steady_cadence 3 can be used
	void reset();
	// diagnostics for the headless tool
	tms320c3x_device &cpu_debug() { return *m_cpu; }
	void ram_poke(uint32_t a, uint32_t v) { if (a < m_ram0.size()) m_ram0[a] = v; else if (a >= 0x400000 && a - 0x400000 < m_ram1.size()) m_ram1[a - 0x400000] = v; }
	uint32_t ram_peek(uint32_t a) const { return (a >= 0x809000 && a < 0x80A000) ? m_iram_page[a - 0x809000] : a < m_ram0.size() ? m_ram0[a] : (a >= 0x400000 && a - 0x400000 < m_ram1.size()) ? m_ram1[a - 0x400000] : 0xDEADBEEFu; }
	bool in_attract() const
	{
		if (m_offroad) return offroad_attract();
		if (!m_world) return (m_ram0[0xC8F5] & 0xf) == 2;
		const uint32_t flags_addr = m_rom_version == "world-2.5" ? 0xEBDDu :
		                            m_rom_version == "world-2.4" ? 0xEBE3u :
		                            m_rom_version == "world-2.3" ? 0xEBE1u :
		                            m_rom_version == "world-2.0" ? 0xEBBDu :
		                            m_rom_version == "world-1.9" ? 0xEBBAu :
		                            m_rom_version == "world-1.7" ? 0xEB9Eu :
		                            m_rom_version == "world-1.3" ? 0xEE0Au : 0;
		// The World selection menus have flags 0x20/0x42/0x4a and still drive
		// the arcade wheel motor. Only the idle attract states 0/0x40 are muted.
		return flags_addr && (m_ram0[flags_addr] == 0 || m_ram0[flags_addr] == 0x40);
	}
	// The 3D world fills the picture: a race, its finish (bonus), the attract mode's demo race, or the garage of the car
	// selection (a 3D room: the car on the outer lift reaches past the 4:3 picture). Everything else is a menu or a 2D screen
	// made for the arcade's 4:3 picture (boot, race and transmission selection, initials, continue, high scores, logos).
	// At the end of a race the road map unfolds over the picture; once it is open the game loads other palettes (the trophy
	// girls') and sometimes another backdrop behind it, which shows in the margins. From then on: 4:3 with black bars.
	bool world_shown() const
	{
		if (m_offroad) return offroad_shown();
		if (m_world)
		{
			// Cruis'n World: mode (the word before the flags) 2 attract, 3 selection screens and garage, 4 race, 5 and 7 results
			// and tour map. Mode 4 begins before there is a race to see: the drive out of the garage (a room only as wide as the
			// 4:3 picture) and, in the tour, the logo of the next track on black; both end when the countdown starts (flag 8).
			// So the picture is wide in mode 4 with the countdown or the race flag (4) set, and in the attract mode's demo
			// races (mode 2, flag 2); everything else is the arcade's 4:3 picture between black bars. (Read from the flags
			// alone: a state looked up once per frame was a frame late and let the wide picture flash when the car is chosen.)
			// The finish (mode 5, flag 2) stays wide as in Cruis'n USA: the race scene goes on behind the clock, the trophy
			// girl and the tour map while it unfolds. Once the map is open the game draws the map alone, no scene behind it
			// (the flags do not change there): from then on 4:3. The sign is the scene's backdrop, drawn first in every
			// picture of the scene (m_bd_frame).
			const uint32_t fa = world_flags_addr();
			if (!fa) return false;
			const uint32_t mode = m_ram0[fa - 1], flags = m_ram0[fa];
			return (mode == 4 && (flags & 0xcu)) || (mode == 5 && (flags & 0x2u) && m_frame_count - m_bd_frame <= 4) || (mode == 2 && (flags & 0x2u));
		}
		const uint32_t m = m_ram0[0xC8F5]; return (m & 0xf) == 4 || ((m & 0xf) == 5 && !m_map_full) || ((m & 0xf) == 2 && (m & 0x200)) || m_garage;
	}
	// World's game flags word (the mode word is the one before it), by ROM revision
	uint32_t world_flags_addr() const
	{
		return m_rom_version == "world-2.5" ? 0xEBDDu : m_rom_version == "world-2.4" ? 0xEBE3u : m_rom_version == "world-2.3" ? 0xEBE1u :
		       m_rom_version == "world-2.0" ? 0xEBBDu : m_rom_version == "world-1.9" ? 0xEBBAu : m_rom_version == "world-1.7" ? 0xEB9Eu :
		       m_rom_version == "world-1.3" ? 0xEE0Au : 0u;
	}
	uint32_t m_activehi_addr = 0;          // ACTIVEHI1 / ACTIVEHI in RAM (the object lists' active window), see run_frame
	bool m_map_full = false;               // the road map of the bonus screen is fully unfolded
	bool m_garage = false;                 // the car selection is on screen (updated once per frame)   // _MODE == MATTR: the attract mode (nobody is playing)
	uint64_t palette_queue_overflows = 0;  // times the palette transfer queue was full and was flushed by the host
	uint32_t rom_word(uint32_t i) const { return i < m_rom.size() ? m_rom[i] : 0; }
	uint64_t watchdog_resets = 0;          // times the game's watchdog fired (the main loop hung)
	bool debug_routines = false;           // print the track's section routines as they are called (headless)
	// Cruis'n World: single wrong texels in the sky pictures (they are in the ROM: dark blue dots in the clouds, Hawaii) are
	// replaced by a neighbour when a sky is first drawn. See MidVUnit::sky_cleanup.
	bool clean_sky = false;
	// The parts of a car hide each other by their depth, not by the fixed order the game sends them in (which lets a
	// near wheel show over the body when the car rolls or turns: on the cabinet as well). See MidVUnit::car_quad_z.
	bool car_depth = false;
	// A car's cut-out parts (wing mirrors) read a rectangle of the sheet that catches the edge of the parts next to them:
	// dark dots in the air beside the mirror. See MidVUnit::cutout_clip.
	bool clean_cutouts = false;
	// A texture pack's smaller levels (mipmaps, with the anisotropic filter). Off: its full level alone, wherever it is drawn.
	bool texture_mipmaps = true;
	uint32_t sky_texels_cleaned = 0;
	bool dbg_sky_log = false; int m_sky_logged = -1;
	// diagnostics (headless PIXWHY): every textured pixel the CPU rasterizer writes at this place is reported
	int dbg_px = -1, dbg_py = -1;
	bool dbg_rects_all = false;            // (RECTALL): every quad, not only the wide textured ones
	bool dbg_rects = false;                // (headless RECTLOG): every textured quad wider than 100 pixels is reported with the code address
	uint32_t dbg_tex = ~0u;                // (headless TEXWHY): every write of this texture RAM byte is reported
	bool fixed_clock = false;              // World's real-time clock reads a fixed time (headless: the game seeds its random numbers from it, runs repeat only this way)
	bool auto_overclock = true;            // raise the CPU clock while a longer draw distance needs it (see update_clock)
	// Cruis'n World: time the board's drawing hardware needs per pixel, in nanoseconds (0 = draws in no time, as MAME does).
	// See MidVUnit::blit_account.
	double blit_ns_per_pixel = 0.0;
	double blit_ns_per_polygon = 0.0;
	double dbg_blit_pixels = 0; uint64_t dbg_blit_polygons = 0;   // diagnostics (headless BLITLOG): what was given to it since the last report
	int dbg_cpu_div = 1;                   // diagnostics (headless CPUDIV): the main CPU gets one n-th of its instructions
	int cpu_overclock = 1;                 // 1..4: more main CPU instructions per emulated time (the game's heavy frames finish sooner)
	bool skip_raster = false;              // benchmarking: do not rasterise quads on the CPU
	bool world_hold_track_textures = true; // World: see sel_hold in midvunit.cpp
	int clock_q4() const { return m_oc_q4; }
	// 0: the machine as it is. 1: a game frame that would miss the vblank it is due at gets the instructions it still needs
	// (catch_up); frames that are in time run exactly as with 0. 2: the same before every vblank (the first version, kept for
	// the comparison in docs/PERFORMANCE.md; it changes where in the frame the interrupts fall).
	// 3: the native schedule (USA): no time slices. Once per vblank the interrupt is raised and the program then runs on
	// until it waits for the next one (see run_to_hold); the frame governor is answered in sync_governor.
	int steady_cadence = 1;
	uint64_t sync_frames = 0, sync_unheld = 0;   // mode 3: vblanks run that way / of which the program did not reach a wait in
	bool run_to_hold(int64_t budget);
	bool sync_governor();
	void sync_hold();
	uint32_t usa_label(const char *name) const;
	bool     m_sync_ready = false;         // the waits and the governor of this program are known (USA: by the source's names, World: by pattern)
	uint32_t m_sync_in_addr = 0, m_sync_rate_addr = 0, m_sync_rate_imm = 0;   // the governor: vblanks since the last picture / the minimum (a word, or a constant)
	bool     m_sync_passed = false;        // the wait that held the program lets it through when it comes back
	bool     m_sync_hold = false;          // the program waits for the next interrupt
	int      m_sync_chunk = 0, m_sync_left = 0;   // instructions given to the CPU in the current call / not executed of them
	int64_t  m_sync_work = 0;              // instructions since the main loop last passed its governor
	uint32_t m_sync_need = ~0u;            // vblanks the current game frame has to see before its picture is requested
	uint64_t m_sync_ahead = 0, m_sync_ahead_max = 0;   // emulated time the program's run has used of the scanlines to come / at most
	int      m_sync_alive = 0;             // vblanks left for which the main loop counts as running (it passed the governor lately)
	double steady_budget_ms = 0.0;         // optional host time limit per display frame for catch_up (0 = none: the emulation stays deterministic)
	uint64_t instr_total = 0, instr_extra = 0;   // instructions given to the main CPU / of which by catch_up
	uint64_t cycles_total() const { return m_cycles_total; }
	uint64_t catchups = 0, catchup_fails = 0;   // due game frames finished that way / frames that were late even so
	void catch_up();
	uint32_t m_mwait0_pc = 0;              // MWAIT0 in the main loop (the frame's work is done, the governor holds it)
	double m_frame_cpu0 = 0;               // interpreter time (without the time spent in the video backend) at the start of run_frame   // emulated CPU clock, in quarters of the original
	// Diagnostics (QUADSTAT / POLYLOG in the headless tool): what the GPU backends' way of drawing costs. They draw each polygon
	// as its bounding rectangle and cut it to shape per pixel. Per game picture: the polygons by shape, and for each internal
	// resolution the pixels of the rectangles (what the GPU shades) and of the polygons (what survives the cut), computed with
	// the fragment shader's own rules (scanline spans, half a pixel of dilation above 1x), clipped to the page.
	bool quad_stats = false;
	// WIDELOG (headless): one line per picture from that frame on - mode, flags, the backdrop, world_shown, the quads of the
	// 2D routine and those that cover the whole 4:3 picture (the wide / 4:3 rule after the finish)
	uint64_t wide_log_from = ~0ull;
	int car_log_frames = 0;                // CARZLOG: pictures still to log the cars' polygons of (car_depth, see gpu_flush_quads)
	struct WideCount { int quads = 0, d3 = 0, d2 = 0, bd = 0, full_flat = 0, full_tex = 0, d2_full = 0, d2_big = 0; } m_wc;
	static constexpr int kStatScales = 7;
	static constexpr int kStatScale[kStatScales] = {1, 2, 3, 4, 5, 6, 8};
	enum { ShapeRect, ShapeTriangle, ShapeConvex, ShapeConcave, ShapeBowtie, ShapeDegenerate, kShapes };
	struct PolyFrame
	{
		uint32_t quads = 0, shape[kShapes] = {};
		double shape_box[kShapes] = {}, shape_cover[kShapes] = {};   // at 1x
		double box[kStatScales] = {}, cover[kStatScales] = {};
	};
	PolyFrame poly_cur, poly_race;         // the picture being drawn / the sum over the race's pictures
	uint64_t poly_race_frames = 0;
	std::vector<float> poly_eff;           // per race picture: polygon pixels / rectangle pixels at 6x
	FILE *poly_log = nullptr;              // one line per game picture
	void poly_stat(const VQuad &q);
	void poly_frame_end();
	uint64_t page_flips = 0;               // displayed page changes = new pictures shown (game frame rate)
	int dcs_thread = 0;                    // sound DSP on its own thread: -1 auto (4+ hardware threads), 0 off, 1 on
	bool idle_skip = true;                 // fast-forward the game's wait loops (see setup_idle_hooks)
	void debug_ram_usage() const;
	int free_objects() const;
	uint32_t ram_word(uint32_t a) const { return a < m_ram0.size() ? m_ram0[a] : 0; }
	// performance counters (read and cleared by the front end)
	double perf_cpu_ms = 0, perf_dcs_ms = 0;   // main CPU interpreter / sound DSP time
	double perf_feed_ms = 0;               // time spent handing quads / state to the video backend
	uint64_t perf_draws = 0, perf_quads = 0;
	const uint64_t *cpu_hits() const;
	uint32_t *cpu_pc_hits(uint64_t **other = nullptr);
	uint64_t *cpu_tag_hits(uint32_t tag_pc, uint32_t lo, uint32_t hi);   // (profiling builds) instructions in [lo, hi) by object class, see tms320c3x.h   // C3X_PROFILE builds: executed instructions by address (0x20000 entries), else null
	bool m_pchist_on = false;
	std::map<uint32_t, uint32_t> m_pchist;
	bool read_telemetry(struct Telemetry &t) const;   // player car state for motion / force feedback
	RomPatchOptions rom_patches;           // applied to the RAM copy at reset
	// The recompiler (tools/recomp): the words of the program the patches change with other settings than the current
	// ones, as (address, word) for every word seen there, sorted - draw distance, widescreen and rubber band at many
	// values, the switches on and off. Where two of them differ only in the low 16 bits (a constant, a direct address),
	// a recompiled block reads those bits from memory.
	std::vector<std::pair<uint32_t, uint32_t>> patch_sites() const;
	// ...and the program as other settings patch it ([0]: as the current ones do): draw distance below and above the
	// original, the full models, the widescreen, each with and without the others, and the single switches. Where a patch
	// replaces a whole instruction, the recompiler makes the block for each of them.
	std::vector<std::vector<uint32_t>> patch_images() const;

	// emulate one full video frame; returns true if the visible image changed
	bool run_frame();

	MachineInputs inputs;

	// ---- video output (what the "monitor" shows) ---------------------------------------
	int screen_w() const { return m_vis_w; }
	int screen_h() const { return m_vis_h; }
	const uint32_t *frame_rgba() const { return m_frame.data(); }   // stride = 512
	static constexpr int FRAME_STRIDE = 512;
	double refresh_hz() const { return m_refresh_hz; }

	// ---- GPU video path -------------------------------------------------------------------------
	// With a backend attached, quads are rendered on the GPU (soft rasterizer disabled).
	void attach_video_backend(IVideoBackend *gpu);
	// frames nobody sees (the fast boot behind the loading picture): the GPU gets no picture per frame, only what the frames
	// changed, once, at gpu_show()
	bool gpu_hidden = false;
	void gpu_show();
	void set_shadow_mode(int m) { m_shadow_mode = m; }
	void set_wide_margin(int m) { m_wide = m; }
	TexRepl texrepl;                         // texture export / replacement (configure + load before attach_video_backend)
	void set_hud_spread(float f) { m_hud_spread = f; }   // 0 = HUD in the 4:3 centre, 1 = pushed to the screen edges
	void present_gpu();                       // flush pending draws and present the display page
	int  display_page() const { return m_present_page; }
	// ---- the port's own drawing onto the picture that is on display (pause menu). The machine does not run meanwhile; the
	// game's palette is handed back to the video backend when it draws again.
	uint32_t mem_peek(uint32_t a) const { return a >= 0xC00000 && a - 0xC00000 < m_rom.size() ? m_rom[a - 0xC00000] : ram_peek(a); }   // RAM or program ROM
	static uint32_t colour_rgb(uint32_t w) { auto c = [](uint32_t v) { v &= 31; return (v << 3) | (v >> 2); }; return (c(w >> 10) << 16) | (c(w >> 5) << 8) | c(w); }
	int wide_margin() const { return m_wide; }
	// has the picture on display changed since this was last asked? (a page flip, the CPU or polygons drawing into the page
	// that is shown, the port's own drawing)
	bool take_display_changed() { const bool d = m_display_dirty; m_display_dirty = false; return d; }
	bool m_display_dirty = true, m_front_drawn = false;
	uint64_t m_latched_flips = ~0ull;
	int m_latched_page = -1;
	void ui_palette(int first, const uint32_t *rgb, int count);   // palette entries for ui_draw
	void ui_draw(const GpuQuad *quads, int count);                // x in arcade pixels of the 512 px picture
	std::vector<uint32_t> m_ui_pal;
	bool m_ui_active = false;
	int m_ui_lo = 0x7fffffff, m_ui_hi = -1;

	// ---- outputs ------------------------------------------------------------------------
	uint8_t wheel_motor = 0;     // WHLCTLZ latch (force feedback command)
	uint8_t lamps[8] = {};       // DRVCTLZ optional drivers

	// audio hooks (DCS)
	std::function<void(uint8_t)> on_sound_data;
	std::function<void(int)> on_dcs_reset;
	std::function<void(const int16_t *, int, double)> on_audio;   // mono PCM blocks + rate
	std::function<void(bool)> on_audio_enable;

	// ---- persistent state ---------------------------------------------------------------
	std::vector<uint32_t> &nvram() { return m_nvram; }
	void load_default_nvram();                 // embedded, pre-calibrated CMOS image
	bool load_nvram(const std::string &path);
	bool save_nvram(const std::string &path) const;

	// ---- debug ---------------------------------------------------------------------------
	uint32_t cpu_pc() const { return m_cpu->pc(); }
	uint64_t total_cycles() const { return m_cycles_total; }
	uint64_t frames() const { return m_frame_count; }
	uint64_t quads_last_frame = 0;
	uint64_t stat_vram_reads = 0, stat_vram_writes = 0, stat_pal_writes = 0, stat_tex_writes = 0;
	Dcs1 *dcs() { return m_dcs.get(); }
	const uint8_t *texture_ram() const { return m_textureram.data(); }
	const uint32_t *palette_rgb() const { return m_palette_rgb.data(); }
	const uint16_t *video_ram() const { return m_videoram.data(); }

private:
	friend struct MachineBusThunks;
	bool m_world = false;
	bool m_offroad = false;
	std::string m_rom_version;
	uint16_t m_world_bit_index = 0;
	uint16_t m_pic_latch = 0;
	uint8_t m_pic_state = 0, m_pic_index = 0, m_pic_total = 0, m_pic_addr = 0, m_pic_time_index = 0;
	uint8_t m_pic_data[16] = {}, m_pic_buffer[16] = {}, m_pic_nvram[256] = {}, m_pic_time[7] = {};
	bool m_pic_time_written = false;
	void pic_write(uint8_t data);
	uint16_t pic_status();
	uint8_t pic_read() const;

	// bus
	uint32_t bus_read(offs_t addr);
	void     bus_write(offs_t addr, uint32_t data);
	static uint32_t read_thunk(void *ctx, offs_t addr) { return static_cast<MidVUnit *>(ctx)->bus_read(addr); }
	static void     write_thunk(void *ctx, offs_t addr, uint32_t d) { static_cast<MidVUnit *>(ctx)->bus_write(addr, d); }

	uint32_t io_read(offs_t addr);
	void     io_write(offs_t addr, uint32_t data);

	uint64_t now_cycles() const;

	// video
	void dma_queue_write(uint32_t data);
	void dma_trigger();
	void video_control_write(int reg, uint32_t data);
	void page_control_write(uint32_t data);
	void update_screen_rows(int from, int to, int page);   // inclusive rows
	void draw_quad(const VQuad &q);
	void configure_screen();

	// wheel board / galil
	void wheel_board_write(uint32_t data);
	void galil_set_input(const char *s);

	// ADC
	void adc_write(uint8_t v);
	uint8_t adc_read();
	void adc_conversion_done();

	// members ---------------------------------------------------------------------------
	std::unique_ptr<tms320c3x_device::bus_t> m_bus;
	std::unique_ptr<tms320c3x_device> m_cpu;
	std::unique_ptr<Dcs1> m_dcs;
	int run_cpu(int cycles);
	void setup_idle_hooks();
	void setup_world_feedback_hooks();
	void setup_offroad_hooks();
	uint32_t offroad_mode() const;         // Off Road Challenge: the game's mode word (see offroad_shown), ~0 when not known
	void offroad_sky(const VQuad &q);      // ...widescreen: the sky's pictures repeated into the margins
	uint32_t m_or_2d_lo = 0, m_or_2d_hi = 0;   // ...its 2D routine (the sprites: HUD, texts, the sky's pictures)
	int m_or_sky_n = 0, m_or_sky_first = 0, m_or_sky_y = 0, m_or_sky_period = 768;   // ...the sky pictures of the picture being drawn
	uint32_t m_or_sky_tex[4] = {};
	bool offroad_attract() const;          // Off Road Challenge: nobody is playing
	bool offroad_telemetry(Telemetry &t) const;
	bool offroad_shown() const;            // ...the 3D world fills the picture (see world_shown)
	int apply_game_patches(std::vector<uint32_t> &rom, const RomPatchOptions &o, std::string &log) const;   // the patches of the game that is loaded
	void sky_cleanup(const VQuad &q);
	void world_backdrop(VQuad q);
	void blit_account(const VQuad &q);
	uint64_t m_blit_free = 0;                 // emulated time (CPU cycles) at which the drawing hardware has finished what it was given
	// Cruis'n World's backdrop routine (sky and sea tiles behind the race), see world_backdrop
	uint32_t m_bd_lo = 0, m_bd_hi = 0;        // its code
	uint64_t m_bd_frame = 0;                  // the frame it last drew in: a picture of the 3D scene (world_shown)
	uint32_t m_bd_base_addr = 0;              // the word with the first sky picture's texture page
	void export_panorama(const VQuad &q);     // texture export: all of the sky's pictures, not only the ones in view
	uint32_t m_bd_step = 0, m_bd_count = 0;   // texture page step from one picture to the next, pictures in the panorama
	VQuad m_bd_run[3];
	int m_bd_n = 0;
	struct SortNode { int32_t key; uint32_t obj; };
	std::vector<SortNode> m_sort_nodes;       // scratch of the object sort hook (World)
	uint32_t m_world_active_cell = 0;         // World: the word that points to the first object of the active list
	bool m_sort_wait = false;                 // the list is sorted and the main loop only waits for the page swap
	uint64_t m_run_frame = ~0ull; float m_run_y0 = 0, m_run_y1 = 0, m_run_x0 = 0, m_run_x1 = 0, m_run_shift = 0;   // World, HUD at the edges: the last glyph of a row (gpu_add_quad)
	// World, wide picture: the colour of the ground beside the road (world_backdrop's strips below the sky): the largest
	// ground polygon of a picture outside the middle third, as palette and colour index
	struct Ground { long area = 0; uint16_t pix = 0, idx = 0, tex = 0; int rgb[3] = {0, 0, 0}, u0 = 0, u1 = 0, v0 = 0, v1 = 0; } m_gnd_now, m_gnd;
	bool m_gnd_valid = false, m_gnd_fill = false; int m_gnd_other = 0; uint64_t m_gnd_gen = 0;
	void sky_join(int base, uint32_t pix);    // the sky panorama's pictures made to meet at their joints (no texture pack)
	uint64_t m_join_gen = ~0ull, m_join_sum = 0;
	std::map<uint32_t, uint64_t> m_sky_sum;   // texture page (first texel) -> checksum of the page after it was cleaned
	uint32_t m_campos_ptr_addr = 0, m_dgroups_ptr_addr = 0;   // CAMERAPOSI / DGROUPSI (pointers in the code's constant area)
	bool m_finish_loaded = false;          // the section with this leg's finish line is active (see the section activation hook)
	bool m_tower_armed = false;            // the bridge tower palette is still the first bridge's (see setup_idle_hooks, (f))
	int m_oc_q4 = 4;                       // effective CPU clock factor in quarters (4 = original speed)
	uint32_t m_framrate_addr = 0;          // FRAMRATE, the game's frame governor (minimum vblanks per frame - 1)
	void update_clock();
	uint32_t m_idle_flag_addr = 0, m_idle_sync_addr = 0, m_dgroup_count_addr = 0, m_ofree_addr = 0;
	uint32_t m_car_hits = 0; float m_car_hit[4] = {};   // other cars hitting the player's car (see Telemetry)
	uint32_t m_wreck_addr = 0;             // WRECKFLG
	uint32_t m_obj_hits[5] = {};   // player hits: light (bushes, debris), road objects, walls, animals, immobile objects
	uint32_t m_hit_obj[8] = {}; uint64_t m_hit_frame[8] = {}; int m_hit_next = 0;   // objects hit lately (one count per contact)
	bool m_zsort_first = true;
	void sync_dcs();

	// GPU feed
	IVideoBackend *m_gpu = nullptr;
	std::vector<GpuQuad> m_gq;
	std::vector<GpuQuad> m_gs;             // shadow quads (modern shadow mode), same page as m_gq_page
	std::vector<GpuQuad> m_gz;             // quads of cars whose parts hide each other by depth (car_depth); zp = the vertices' z until flushed
	struct GSeg { int kind; int first, count; uint32_t obj; };   // kind: 0 m_gq, 1 m_gs, 2 m_gz (obj: the car)
	std::vector<GSeg> m_gseg;              // the order they were sent in: runs of m_gq, of m_gs and of m_gz
	bool car_quad_z(const VQuad &q, float z[4], uint32_t &obj);
	bool cutout_clip(const uint16_t *d, uint32_t &lo, uint32_t &hi);
	struct Cutout { uint64_t gen = 0; uint32_t lo = 0, hi = 0; bool clip = false; };
	std::unordered_map<uint64_t, Cutout> m_cutouts;   // (texture base, rectangle) -> the window found
	float m_hud_spread = 0;
	std::unordered_map<uint32_t, uint8_t> m_pc2d;   // writer PC -> is the 2D (rdma) routine
	bool writer_is_2d();
	bool in_race() const;
	bool hud_shown() const;
	void text_begin();
	struct TextSeen { uint32_t str = 0, posx = 0; int y = 0; uint64_t frame = 0; bool moving = false; int place = 0; };
	TextSeen m_text_seen[64];
	int m_text_next = 0;
	bool m_text_on = false;                // a string of the text list is being drawn
	float m_text_shift = 0;                // ...and this is where its letters go (page pixels added to the game's x)
	static constexpr int kHudTop = 110, kHudBottom = 290;   // rows of the HUD's top and bottom bands (the middle stays centred)
	uint64_t m_tex_gen = 1;                 // bumped on every texture RAM write
	// World's selection screens against the track's textures (sel_hold)
	bool m_sel_on = false;
	std::vector<uint8_t> m_sel_written;                       // per texture word: written since the selection began
	std::vector<std::pair<uint32_t, uint16_t>> m_sel_held;    // (texel offset, word) held back, in the order written
	bool sel_hold(size_t o, uint32_t data);
	void sel_release();
	bool m_repl_pending = false;
	int m_wide = 0;                        // widescreen: extra page pixels on each side (quads are shifted by this)
	uint32_t m_cpu_page_writes[2] = {};    // video RAM words the CPU wrote per page since the last vblank (CPU-drawn screens)
	int m_shadow_mode = 0;                 // 0 original, 1 modern, 2 off
	int m_gq_page = 0;
	int m_present_page = 0;
	int m_pal_lo = 0x7fffffff, m_pal_hi = -1;
	int m_tex_lo = 0x7fffffff, m_tex_hi = -1;
	int m_ovl_lo[2] = {0x7fffffff, 0x7fffffff}, m_ovl_hi[2] = {-1, -1};
	std::vector<uint16_t> m_cpu_layer;     // CPU-written video RAM pixels, bit 15 = valid
	void gpu_flush_quads();
	void gpu_sync_state();
	void gpu_add_quad(const VQuad &q);
	void dcs_write(uint8_t d);
	uint64_t m_dcs_synced = 0;
	double   m_dcs_ahead = 0;
	std::unique_ptr<DcsWorker> m_dcs_worker;
	void dcs_direct() { if (m_dcs_worker) m_dcs_worker->drain(); }   // before touching m_dcs on the main thread
	void dcs_end_frame();
	// with the worker the DSP's sound output is collected and handed to on_audio at the end of the frame (on the main thread)
	struct AudioEvent { int count; double rate; int enable; };   // enable: -1 = `count` samples, 0/1 = on_audio_enable
	std::vector<AudioEvent> m_aud_ev;
	std::vector<int16_t> m_aud_pcm;

	std::vector<uint32_t> m_code_orig;      // pristine first 128K words of the ROM (patches are applied to m_rom at reset)
	size_t m_world_dd_table_start = 0, m_world_dd_table_words = 0; // World-only extended projection table to clear on reset
	std::vector<uint32_t> m_ram0, m_ram1;   // 0x000000 / 0x400000, 128K words each
	std::vector<uint32_t> m_rom;            // maindata, mapped at 0xc00000 (4M words)
	std::vector<uint32_t> m_nvram;          // 0x2000 words
	std::vector<uint32_t> m_paletteram;     // 0x8000 words
	std::vector<uint16_t> m_videoram;       // 0x80000 entries, two 512x512 pages
	std::vector<uint8_t>  m_textureram;     // 4 MB
	std::vector<uint32_t> m_palette_rgb;    // 32768 entries, 0x00RRGGBB
	uint32_t m_iram_page[0x1000] = {};      // page 0x809000: the TMS320C31 internal RAM sits in its upper half (mapped as a fast page)
	uint32_t *const m_iram = m_iram_page + 0x800;   // 0x809800
	uint32_t m_ctrl[0x80] = {};             // TMS320C31 peripheral registers at 0x808000

public:
	std::vector<uint8_t> sound_rom;         // 16 MB DCS data region (16-bit LE words, high byte 0xff)

private:
	// control
	uint16_t m_control_data = 0;
	uint8_t  m_cmos_protected = 0;
	double   m_timer_rate = 10000000.0;
	uint64_t m_timer_start[2] = {0, 0};

	// video state
	uint16_t m_video_regs[16] = {};
	uint16_t m_dma_data[16] = {};
	uint8_t  m_dma_data_index = 0;
	uint16_t m_page_control = 0;
	int      m_vtotal = 432, m_htotal = 666;
	int      m_vis_w = 512, m_vis_h = 400;
	double   m_refresh_hz = 33333333.0 / 2.0 / (666.0 * 432.0);
	int      m_vpos = 0;
	int      m_irq_line = -1;               // scanline (+1) at which IRQ0 is raised, -1 = none
	std::vector<uint32_t> m_frame;          // 512 x 512 RGBA-ish (0x00RRGGBB)
	int      m_partial_next_row = 0;
	bool     m_video_changed = true;

	// scheduling
	uint64_t m_cycles_total = 0;   // cycles completed before the current slice
	int      m_slice_len = 0;
	uint64_t m_frame_count = 0;
	double   m_cycle_frac = 0;
	uint64_t m_adc_event = ~0ull;

	// ADC
	uint8_t  m_adc_channel = 0x0f;
	uint8_t  m_adc_result = 0xff;
	bool     m_adc_intr = false;
	uint8_t  m_adc_shift = 24;

	// wheel board / galil
	uint8_t  m_wheel_board_output = 0;
	uint32_t m_wheel_board_last = 0;
	uint32_t m_wheel_board_u8_latch = 0;
	uint8_t  m_galil_input_index = 0, m_galil_input_length = 0;
	const char *m_galil_input = "";
	uint16_t m_galil_output_index = 0;
	char     m_galil_output[450] = {};

	// comm (link) stub
	uint8_t  m_comm_flags = 0;
	uint16_t m_comm_data = 0;
};

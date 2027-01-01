// California Speed's Voodoo 1 on the GPU: the internal resolution, the widescreen margin and the texture export and
// replacement of the PC version, as Cruis'n Exotica's Zeus2Gpu gives them to the Zeus 2.
//
// The Voodoo's frame buffer is drawn as always (src/video/voodoo/, MAME's rasterizer: the game and its tests see MAME's
// machine). As the Voodoo's draw sink (voodoo_sink.h) this class is told every triangle, fastfill, texture memory write
// and linear frame buffer (LFB) write; it hands the triangles to the video backend (OpenGL / Vulkan) in batches, and the
// backend draws them with the Voodoo's pixel pipeline (shader_src.h, kVoodooFrag) at N times the resolution on pages of
// their own, one per colour buffer of the Voodoo, with one depth buffer as the Voodoo's aux buffer. At the end of each
// frame the page of the front buffer is latched for the backend's present pass. Pixels the CPU wrote into the frame
// buffer itself (the LFB: the game's boot text, 2D screens) are put on the pages from the Voodoo's frame buffer, at
// their own size, before what is drawn after them.
//
// Use (the backend's context current on this thread):
//   VoodooGpu vgpu;  vgpu.set_margin(m);  vgpu.texrepl.configure(...);
//   vgpu.attach(backend);  vgpu.texrepl.load(backend);  voodoo.set_draw_sink(&vgpu);
//   at each frame's end (voodoo1_device::frame_cb, after the machine's picture was taken):
//   vgpu.latch(voodoo, w, h);  backend->present(w, h);
#pragma once

#include "video_backend.h"
#include "voodoo_texrepl.h"
#include "voodoo/voodoo_sink.h"

#include <unordered_map>
#include <vector>

class voodoo1_device;

class VoodooGpu final : public voodoo_draw_sink
{
public:
	// the backend to draw on (its context current on this thread; nullptr: none - the texture export alone); everything of
	// the texture memory and the lookups is sent again
	void attach(IVideoBackend *be);
	// widescreen: arcade columns more on each side (the backend's VideoOptions::wide_margin). Triangles and fastfills over
	// the whole 4:3 picture are drawn over the margins too; what the game sends beyond the picture is drawn there.
	void set_margin(int columns) { m_margin = columns < 0 ? 0 : columns; }
	// the 4:3 picture's width in arcade pixels, the backend's VideoOptions::page_cols (512; Rush 2049's Voodoo 3: 640)
	void set_columns(int columns) { m_cols = columns; }
	// with the margin: 0 the HUD in the 4:3 centre, 1 at the screen's edges. The HUD is what is drawn without the depth
	// test in the outer thirds while set_hud_shown(true) (the game side knows when a race's HUD is up)
	void set_hud_spread(float f) { m_hud = f; }
	void set_hud_shown(bool on) { m_hud_shown = on; }
	// California Speed: the race is over, the plates with the times may stand in the middle; they stay together
	void set_result_shown(bool on) { m_result_shown = on; }
	// San Francisco Rush, The Rock: the HUD is drawn like the world, with the depth test. Its pictures ("blits") are told
	// by their shape, halves of a rectangle on whole pixels at one depth; what lies at the sides moves out (triangle)
	void set_blit_hud(bool on) { m_blit_hud = on; }
	// CART Fury: the world's triangles come shifted (voodoo1_device::set_draw_shift), the HUD's do not
	void set_shift_hud(bool on) { m_shift_hud = on; }
	// CART Fury: the two rules of its 2D pictures above 1x (triangle: "leaning", "whole_pixels"). Not for the others: the
	// digits of the Rush games' HUD lie in the texture beside one another and showed their neighbour
	void set_fury_tiles(bool on) { m_fury_tiles = on; }
	// California Speed with a picture every frame (Seattle::full_rate): the flag woman at the start leaves without jerks
	void set_smooth_slide(bool on) { m_smooth_slide = on; }
	// a 2D screen whose picture reaches some way into the margins all the same (California Speed's initials: the tyre): it
	// takes more than that for the margins to count as drawn (latch)
	void set_flat_screen(bool on) { m_flat_screen = on; }
	// smooth colours (VideoSettings::no_dither): the blend at 8 bits a channel instead of the Voodoo's dithered RGB565,
	// and the LOD's dither pattern replaced by its mean
	void set_smooth(bool on) { m_smooth = on; }
	// the internal resolution is above 1x: the textures' W as the game wrote it, not cut off to the Voodoo's register. On
	// California Speed's sky, whose far edge is almost infinitely far away, one step of the register moves the clouds by a
	// third of a pixel: they trembled from picture to picture
	void set_upscaled(bool on) { m_upscaled = on; }
	VoodooTexRepl texrepl;   // texture export / replacement (configure, then load after attach)
	// At the end of the machine's frame: the page of the front buffer is latched (the picture vis_w x vis_h arcade pixels)
	void latch(voodoo1_device &v, int vis_w, int vis_h);

	void triangle(const voodoo_draw_state &st, const voodoo_triangle_setup &s) override;
	void fastfill(const voodoo_draw_state &st, uint32_t fbzmode, uint16_t clipleft, uint16_t clipright, uint16_t cliptop, uint16_t clipbottom,
	              uint32_t color1, uint32_t zacolor) override;
	void lfb_write(const voodoo_draw_state &st, uint32_t offset, uint32_t data, uint32_t mem_mask) override;
	void swap(const voodoo_draw_state &st) override;
	void texture_write(const voodoo_draw_state &st, int tmu, uint32_t offset, uint32_t data) override;
	void texture_written(int tmu, uint32_t byte_offset, uint32_t bytes) override;
	void fb_written(const voodoo_draw_state &st, uint32_t byte_offset, uint32_t bytes) override;

	// what was drawn (tests): triangles, fastfills, batches handed to the backend, LFB pixels written
	// (--perf, set_timing: sink_ms the time spent in this class and the backend's calls it makes, inside the machine's frame)
	struct Stats { uint64_t triangles = 0, fills = 0, batches = 0, lfb_pixels = 0; double sink_ms = 0; };
	const Stats &stats() const { return m_stats; }
	void set_timing(bool on) { m_timing = on; }

private:
	void flush();
	void put_lfb(const voodoo_draw_state &st);
	void sync_texram(const voodoo_draw_state &st);
	int lut_row(const uint32_t *values, int &last, const uint32_t *ncc = nullptr);
	uint32_t texture(const voodoo_draw_state &st, const voodoo_triangle_setup &s, int tmu, uint32_t repl, int lut);
	bool opaque(uint32_t texmode, int lut) const;
	bool solid(const voodoo_draw_state &st, const voodoo_triangle_setup &s, const int *lut) const;
	bool over_batch(const float *corners, const float *box) const;
	int page_of(const voodoo_draw_state &st, uint32_t offset);
	uint32_t page_base(const voodoo_draw_state &st, int page) const { return st.shared_ram ? m_page_addr[page] : st.rgb_offset[page]; }

	IVideoBackend *m_be = nullptr;
	int m_margin = 0;
	int m_cols = 512;
	// Banshee, Voodoo 3: the colour buffers lie where the game puts them - a page for each address, and when it was last used
	uint32_t m_page_addr[3] = {~0u, ~0u, ~0u};
	uint64_t m_page_used[3] = {0, 0, 0}, m_page_clock = 0;
	float m_hud = 0.0f;
	bool m_hud_shown = false, m_result_shown = false;
	bool m_blit_hud = false, m_shift_hud = false, m_fury_tiles = false;
	float m_text_x = 0, m_text_y = 0;      // (set_shift_hud: where the left side's last letter ended, and its line)
	// the flag woman (triangle): where she is drawn, drawn in this picture, in the one before
	bool m_smooth_slide = false, m_slide_now = false, m_slide_before = false;
	float m_street_x = 0;   // (Rush 2049: how far the street's name at the bottom reaches in this picture)
	float m_slide_shown = 0.0f;
	bool m_flat_screen = false;
	double margin_limit() const { return (m_flat_screen ? 0.5 : 0.1) * 2 * m_margin * (m_cols * 3 / 4); }   // (pixels of the margins: see m_margin_area)
	bool m_margin_drawn[4] = {};   // (the page's picture fills the margins: latch)
	double m_screen_area = 0, m_margin_area = 0;   // the picture being drawn, since the last swap: the pixels its triangles cover on the 4:3 screen and beside it (swap)
	bool m_smooth = false;
	bool m_upscaled = false;
	int m_screen_w = 512;                                  // the picture's width (from latch)
	Stats m_stats;
	bool m_timing = false;

	// the batch being collected: its page and state, its triangles, the textures they read
	std::vector<uint32_t> m_tris, m_tex;
	GpuVoodooBatch m_batch;
	int m_page = -1;
	std::vector<float> m_corners;                          // its triangles' corners (x, y three times), page pixels
	std::vector<float> m_boxes;                            // ...the box round each of them (x0, y0, -x1, -y1)...
	std::vector<float> m_box_groups;                       // ...and round every sixteen, in the same form
	uint32_t m_last_tex[2][IVideoBackend::kVoodooTexWords] = {};   // the last texture of each TMU in the batch, and its index + 1
	uint32_t m_last_tex_index[2] = {0, 0};

	// the TMUs' memory as the backend has it (rows of 4 KB), and when each row last changed
	bool m_tex_dirty = true, m_texram_sent = false;
	std::vector<uint8_t> m_shadow[2];
	std::vector<uint64_t> m_row_gen[2];
	std::vector<uint8_t> m_row_written[2];   // the rows written since the last sync (texture_written): only these are compared
	uint64_t m_gen = 1;

	// the backend's lookup rows: their contents, the rows the batch reads (a row is not written again before it is drawn)
	std::vector<uint32_t> m_lut;                            // kVoodooLutRows x 256
	std::vector<uint64_t> m_lut_hash;                       // each row's hash (0: none)...
	std::unordered_map<uint64_t, int> m_lut_rows;           // ...and the row by its hash
	std::vector<bool> m_lut_used;
	std::vector<uint8_t> m_lut_solid;                       // (the row's 256 values all have alpha 255)
	std::vector<uint32_t> m_lut_age;                        // (counts the row's contents: a new number with each)
	struct NccRow { uint32_t regs[12]; int row; uint32_t age; };   // an NCC table's twelve registers and the row that holds
	std::vector<NccRow> m_ncc_rows;                                // its 256 colours, as long as the row has that age
	uint32_t m_lut_clock = 0;
	int m_lut_next = 0;
	int m_lut_last[3] = {-1, -1, -1};                       // the row last used per TMU, and for the fog table
	uint32_t m_gamma[256] = {};                             // the gamma table as the backend has it (the last row)
	bool m_gamma_sent = false;

	// the pixels the CPU wrote since the last drawing, per colour buffer (kLfbW x 512), and the corner they reach
	static constexpr int kLfbW = 1024;
	struct Lfb { std::vector<uint8_t> mask; int x1 = 0, y1 = 0; bool any = false; };
	Lfb m_lfb[3];
	std::vector<uint32_t> m_ovl;
};

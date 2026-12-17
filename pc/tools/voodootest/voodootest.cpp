// Headless test of the Voodoo 1 port (src/video/voodoo): programs the device through its memory BAR as a game's Glide
// would (fbiInit*, video timing, CLUT left as reset), fastfills, uploads a texture, draws gouraud / textured + fogged /
// alpha-blended triangles with a depth buffer through triangleCMD and ftriangleCMD, writes through the LFB, swaps at
// VBLANK, runs the scheduler for some frames and writes the picture as a PNG. A few pixels are checked against values
// worked out here by hand (the 5-6-5 frame buffer through the reset CLUT).
// usage: voodootest [out.png]
#include "video/voodoo/voodoo1.h"
#include "video/png_io.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

// register indices (dword offsets within the register space)
enum : uint32_t
{
	R_status = 0x000 / 4,
	R_vertexAx = 0x008 / 4, R_vertexAy, R_vertexBx, R_vertexBy, R_vertexCx, R_vertexCy,
	R_startR = 0x020 / 4, R_startG, R_startB, R_startZ, R_startA,
	R_dRdX = 0x040 / 4, R_dGdX, R_dBdX, R_dZdX, R_dAdX,
	R_dRdY = 0x060 / 4, R_dGdY, R_dBdY, R_dZdY, R_dAdY,
	R_triangleCMD = 0x080 / 4,
	R_fvertexAx = 0x088 / 4, R_fvertexAy, R_fvertexBx, R_fvertexBy, R_fvertexCx, R_fvertexCy,
	R_fstartR = 0x0a0 / 4, R_fstartG, R_fstartB, R_fstartZ, R_fstartA, R_fstartS, R_fstartT, R_fstartW,
	R_fdRdX = 0x0c0 / 4, R_fdGdX, R_fdBdX, R_fdZdX, R_fdAdX, R_fdSdX, R_fdTdX, R_fdWdX,
	R_fdRdY = 0x0e0 / 4, R_fdGdY, R_fdBdY, R_fdZdY, R_fdAdY, R_fdSdY, R_fdTdY, R_fdWdY,
	R_ftriangleCMD = 0x100 / 4,
	R_fbzColorPath = 0x104 / 4, R_fogMode, R_alphaMode, R_fbzMode, R_lfbMode, R_clipLeftRight, R_clipLowYHighY,
	R_nopCMD = 0x120 / 4, R_fastfillCMD, R_swapbufferCMD, R_fogColor, R_zaColor, R_chromaKey,
	R_color0 = 0x144 / 4, R_color1,
	R_fbiPixelsIn = 0x14c / 4, R_fbiChromaFail, R_fbiZfuncFail, R_fbiAfuncFail, R_fbiPixelsOut,
	R_fogTable = 0x160 / 4,
	R_fbiInit4 = 0x200 / 4, R_vRetrace, R_backPorch, R_videoDimensions, R_fbiInit0, R_fbiInit1, R_fbiInit2, R_fbiInit3,
	R_hSync, R_vSync,
	R_textureMode = 0x300 / 4, R_tLOD, R_tDetail, R_texBaseAddr,
};

constexpr uint32_t LFB_BASE = 0x400000 / 4;
constexpr uint32_t TEX_BASE = 0x800000 / 4;

uint32_t f2u(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

struct vtx { float x, y, r, g, b, a, z, s, t; };

// plane gradients of one parameter over the triangle (as Glide's setup computes them)
void gradients(const vtx v[3], float vtx::*p, float &dpdx, float &dpdy)
{
	float const area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
	float const d1 = v[1].*p - v[0].*p, d2 = v[2].*p - v[0].*p;
	dpdx = (d1 * (v[2].y - v[0].y) - d2 * (v[1].y - v[0].y)) / area;
	dpdy = (d2 * (v[1].x - v[0].x) - d1 * (v[2].x - v[0].x)) / area;
}

// the reset CLUT of MAME's voodoo device_start (pen n = pal5bit(n), entry 32 = 0xff), applied as update() does
uint32_t clut_565(uint16_t pix)
{
	auto pal5 = [](uint32_t b) { b &= 0x1f; return (b << 3) | (b >> 2); };
	auto pal6 = [](uint32_t b) { b &= 0x3f; return (b << 2) | (b >> 4); };
	auto entry = [&](uint32_t i) { return i < 32 ? pal5(i) : 0xffu; };
	auto lerp = [&](uint32_t color) { return (entry(color >> 3) * (8 - (color & 7)) + entry((color >> 3) + 1) * (color & 7)) >> 3; };
	uint32_t const r = lerp(pal5(pix >> 11)), g = lerp(pal6(pix >> 5)), b = lerp(pal5(pix));
	return (r << 16) | (g << 8) | b;
}

} // namespace

int main(int argc, char **argv)
{
	const char *out = argc > 1 ? argv[1] : "voodootest.png";

	// the machine: a scheduler and a CPU that does nothing but let time pass (Seattle's R5000 at 144 MHz)
	msched::scheduler sched;
	msched::exec_device &cpu = sched.add_device(144'000'000, 1);
	int icount = 0;
	cpu.icountptr = &icount;
	cpu.run = [&](int) { icount = 0; };
	cpu.set_input = [](int, int) {};
	cpu.device_reset = [] {};

	voodoo1_device v(2, 4, 0);                   // California Speed: fbmem 2 MB, one TMU with 4 MB
	v.set_scheduler(&sched, &cpu);
	v.set_status_cycles(1000);

	int vblanks = 0, frames = 0, stalls = 0, screen_changes = 0;
	bool stalled = false;
	v.vblank_cb = [&](int state) { if (state) vblanks++; };
	v.stall_cb = [&](int state) { stalled = state != 0; if (state) stalls++; };   // the GT64010's pci_stall
	v.frame_cb = [&] { frames++; };
	v.screen_changed_cb = [&] { screen_changes++; };
	v.log_cb = [](const char *text) { std::printf("  [voodoo] %s", text); };

	v.device_start();
	v.device_reset();

	// a draw sink that counts what it is told (a GPU renderer would replay it)
	struct counting_sink : voodoo_draw_sink
	{
		int triangles = 0, textured = 0, fastfills = 0, lfb = 0, tex = 0, swaps = 0;
		void triangle(const voodoo_draw_state &st, const voodoo_triangle_setup &s) override { triangles++; textured += s.tmu[0].enabled; (void)st; }
		void fastfill(const voodoo_draw_state &, uint32_t, uint16_t, uint16_t, uint16_t, uint16_t, uint32_t, uint32_t) override { fastfills++; }
		void lfb_write(const voodoo_draw_state &, uint32_t, uint32_t, uint32_t) override { lfb++; }
		void texture_write(const voodoo_draw_state &, int, uint32_t, uint32_t) override { tex++; }
		void swap(const voodoo_draw_state &) override { swaps++; }
	} sink;
	v.set_draw_sink(&sink);

	// a CPU write: while the Voodoo stalls the PCI bus the CPU waits, so time passes until it lets go
	auto wr = [&](uint32_t offset, uint32_t data, uint32_t mask = ~0u)
	{
		while (stalled)
			sched.timeslice();
		v.write(offset, data, mask);
	};
	auto wrf = [&](uint32_t reg, float f) { wr(reg, f2u(f)); };
	auto run_frames = [&](int n) { int const target = frames + n; while (frames < target) sched.timeslice(); };

	// ---- initialisation (as Glide's sst1Init: initEnable from PCI config, then fbiInit*, video timing)
	v.set_init_enable(0x3);                      // hardware init writes + PCI FIFO
	wr(R_fbiInit0, (1 << 1) | (1 << 2) | (1 << 4) | (0x10 << 6));   // graphics + FIFO reset
	wr(R_fbiInit0, (1 << 4) | (0x10 << 6));      // stall PCI at the FIFO low water mark (16)
	wr(R_fbiInit1, (10 << 4) | (1 << 3) | (2 << 20));               // 10 tiles of 64 = 640 pixels a row, LFB on, video on
	wr(R_fbiInit2, (150 << 11) | (1 << 6) | (1 << 22) | (0x100 << 23));   // buffers 150 pages (640*480*2) apart
	wr(R_fbiInit3, (2 << 13) | (0xf << 17) | (479u << 22));         // Y origin 479 (unused here)
	wr(R_fbiInit4, 1);
	wr(R_hSync, (703 << 16) | 95);               // 800 pixels a line
	wr(R_vSync, (523 << 16) | 2);                // 525 lines
	wr(R_backPorch, (35 << 16) | 110);           // visible from x 112, y 35
	wr(R_videoDimensions, (480 << 16) | 640);

	voodoo_screen_timing t = v.screen_timing();
	std::printf("screen: %dx%d total, visible %d-%d x %d-%d, %.3f Hz (%d changes)\n", t.width, t.height,
		t.vis_min_x, t.vis_max_x, t.vis_min_y, t.vis_max_y, t.refresh_hz, screen_changes);

	run_frames(2);

	// ---- drawing state
	wr(R_clipLeftRight, (0 << 16) | 640);
	wr(R_clipLowYHighY, (0 << 16) | 480);
	for (int i = 0; i < 32; i++)                 // a fog table (written; this test fogs by iterated Z)
		wr(R_fogTable + i, ((i * 8 + 4) << 24) | (4 << 16) | ((i * 8) << 8) | 4);

	// fastfill the back buffer: color1, depth 0xffff (no dithering, so the colour is exact)
	uint32_t const BACK = 1 << 14;
	wr(R_fbzMode, BACK | (1 << 9) | (1 << 10));
	wr(R_color1, 0x00203060);
	wr(R_zaColor, 0x0000ffff);
	wr(R_fastfillCMD, 0);

	// ---- texture: 64x64 RGB 5-6-5 checkerboard with a border, at LOD 2 of TMU 0
	uint32_t const texmode = 1 /* perspective */ | 2 | 4 /* bilinear */ | (10 << 8) /* 565 */
		| (1 << 12) | (1 << 18) | (1 << 21) | (1 << 27);   // texture combine: local texel (Glide's DECAL)
	wr(R_textureMode, texmode & ~1u);            // no perspective: S/T iterate linearly
	wr(R_tLOD, (8 << 0) | (8 << 6));             // LOD 2.0 only (64x64 of a 256x256 chain)
	wr(R_texBaseAddr, 0);
	for (int ty = 0; ty < 64; ty++)
		for (int tx = 0; tx < 64; tx += 2)
		{
			auto texel = [&](int x, int y) -> uint32_t
			{
				if (x < 2 || y < 2 || x > 61 || y > 61) return 0x001f;            // blue border
				return (((x >> 3) ^ (y >> 3)) & 1) ? 0xffff : 0xf800;             // white / red checks
			};
			uint32_t const data = texel(tx, ty) | (texel(tx + 1, ty) << 16);
			wr(TEX_BASE + ((2u << 15) | (uint32_t(ty) << 7) | uint32_t(tx >> 1)), data);
		}

	// ---- triangle 1: gouraud, depth 0x4000, through triangleCMD with fixed-point registers
	{
		vtx tri[3] = { { 40, 40, 255, 0, 0, 255, 0x4000, 0, 0 }, { 400, 80, 0, 255, 0, 255, 0x4000, 0, 0 }, { 120, 440, 0, 0, 255, 255, 0x4000, 0, 0 } };
		wr(R_fbzColorPath, 0);                   // iterated RGB / A
		wr(R_fogMode, 0);
		wr(R_alphaMode, 0);
		wr(R_fbzMode, BACK | 1 /* clip */ | (1 << 4) | (1 << 5) /* depth less */ | (1 << 8) /* dither */ | (1 << 9) | (1 << 10));
		float d[2][5];
		gradients(tri, &vtx::r, d[0][0], d[1][0]);
		gradients(tri, &vtx::g, d[0][1], d[1][1]);
		gradients(tri, &vtx::b, d[0][2], d[1][2]);
		gradients(tri, &vtx::z, d[0][3], d[1][3]);
		gradients(tri, &vtx::a, d[0][4], d[1][4]);
		auto fx12 = [](float f) { return uint32_t(int32_t(std::lround(f * 4096.0f))); };
		wr(R_vertexAx, uint32_t(int32_t(tri[0].x * 16)) & 0xffff); wr(R_vertexAy, uint32_t(int32_t(tri[0].y * 16)) & 0xffff);
		wr(R_vertexBx, uint32_t(int32_t(tri[1].x * 16)) & 0xffff); wr(R_vertexBy, uint32_t(int32_t(tri[1].y * 16)) & 0xffff);
		wr(R_vertexCx, uint32_t(int32_t(tri[2].x * 16)) & 0xffff); wr(R_vertexCy, uint32_t(int32_t(tri[2].y * 16)) & 0xffff);
		wr(R_startR, fx12(tri[0].r) & 0xffffff); wr(R_startG, fx12(tri[0].g) & 0xffffff); wr(R_startB, fx12(tri[0].b) & 0xffffff);
		wr(R_startZ, fx12(tri[0].z)); wr(R_startA, fx12(tri[0].a) & 0xffffff);
		wr(R_dRdX, fx12(d[0][0]) & 0xffffff); wr(R_dGdX, fx12(d[0][1]) & 0xffffff); wr(R_dBdX, fx12(d[0][2]) & 0xffffff);
		wr(R_dZdX, fx12(d[0][3])); wr(R_dAdX, fx12(d[0][4]) & 0xffffff);
		wr(R_dRdY, fx12(d[1][0]) & 0xffffff); wr(R_dGdY, fx12(d[1][1]) & 0xffffff); wr(R_dBdY, fx12(d[1][2]) & 0xffffff);
		wr(R_dZdY, fx12(d[1][3])); wr(R_dAdY, fx12(d[1][4]) & 0xffffff);
		wr(R_triangleCMD, 0);
	}

	// ftriangleCMD setup from floats
	auto ftriangle = [&](const vtx tri[3])
	{
		float dx, dy;
		wrf(R_fvertexAx, tri[0].x); wrf(R_fvertexAy, tri[0].y);
		wrf(R_fvertexBx, tri[1].x); wrf(R_fvertexBy, tri[1].y);
		wrf(R_fvertexCx, tri[2].x); wrf(R_fvertexCy, tri[2].y);
		float vtx::*params[] = { &vtx::r, &vtx::g, &vtx::b, &vtx::z, &vtx::a, &vtx::s, &vtx::t };
		uint32_t const starts[] = { R_fstartR, R_fstartG, R_fstartB, R_fstartZ, R_fstartA, R_fstartS, R_fstartT };
		uint32_t const ddx[] = { R_fdRdX, R_fdGdX, R_fdBdX, R_fdZdX, R_fdAdX, R_fdSdX, R_fdTdX };
		uint32_t const ddy[] = { R_fdRdY, R_fdGdY, R_fdBdY, R_fdZdY, R_fdAdY, R_fdSdY, R_fdTdY };
		for (int i = 0; i < 7; i++)
		{
			gradients(tri, params[i], dx, dy);
			wrf(starts[i], tri[0].*params[i]);
			wrf(ddx[i], dx);
			wrf(ddy[i], dy);
		}
		wrf(R_fstartW, 1.0f); wrf(R_fdWdX, 0.0f); wrf(R_fdWdY, 0.0f);
		wr(R_ftriangleCMD, 0);
	};

	// ---- triangle 2: textured (S/T over two texture repeats), modulated by iterated colour, fogged by iterated Z,
	// depth from 0x1000 to 0xf000: it cuts through triangle 1 (depth 0x4000)
	{
		// S/T in LOD 0 texels: the 64-texel LOD 2 spans 256 of them
		vtx tri[3] = { { 300, 60, 255, 255, 255, 255, 0x1000, 0, 0 }, { 620, 200, 255, 255, 160, 255, 0x9000, 512, 0 }, { 200, 400, 160, 255, 255, 255, 0xf000, 0, 512 } };
		wr(R_fbzColorPath, 1 /* RGB: texture */ | (1 << 10) /* x clocal */ | (1 << 13) /* reverse blend */ | (1 << 27));
		wr(R_fogMode, 1 | (2 << 3));            // fog by iterated Z, fog colour added over the blend
		wr(R_fogColor, 0x00c0c0d0);
		wr(R_alphaMode, 0);
		wr(R_fbzMode, BACK | 1 | (1 << 4) | (1 << 5) | (1 << 8) | (1 << 9) | (1 << 10));
		ftriangle(tri);
	}

	// ---- triangle 3: iterated yellow at alpha 50 %, blended (src alpha, 1 - src alpha) over everything, nearest depth
	{
		vtx tri[3] = { { 80, 300, 255, 255, 0, 128, 0x0800, 0, 0 }, { 560, 330, 255, 200, 0, 128, 0x0800, 0, 0 }, { 330, 470, 255, 255, 64, 128, 0x0800, 0, 0 } };
		wr(R_fbzColorPath, 0);
		wr(R_fogMode, 0);
		wr(R_alphaMode, (1 << 4) | (1 << 8) | (5 << 12));
		wr(R_fbzMode, BACK | 1 | (1 << 4) | (1 << 5) | (1 << 8) | (1 << 9) | (1 << 10));
		ftriangle(tri);
	}

	// ---- LFB: a 64x32 block of 5-6-5 pixels into the back buffer at (560, 16), two pixels per write, no pipeline
	wr(R_lfbMode, (0 << 0) | (1 << 4));
	auto lfbpix = [](int x, int y) -> uint16_t { return uint16_t(((x * 31 / 63) << 11) | ((y * 63 / 31) << 5) | 0x10); };
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 64; x += 2)
		{
			int const sx = 560 + x, sy = 16 + y;
			wr(LFB_BASE + ((uint32_t(sy) << 9) | uint32_t(sx >> 1)), lfbpix(x, y) | (uint32_t(lfbpix(x + 1, y)) << 16));
		}

	// ---- swap at the next VBLANK, let it happen, show some frames
	wr(R_swapbufferCMD, 1);
	uint32_t status = v.read(R_status);
	std::printf("status after swapbufferCMD: %08X (busy %d, swaps pending %d)\n", status, (status >> 9) & 1, (status >> 28) & 7);
	run_frames(3);
	status = v.read(R_status);
	std::printf("status 3 frames later:      %08X (busy %d, front buffer %d, swaps pending %d)\n", status, (status >> 9) & 1, (status >> 10) & 3, (status >> 28) & 7);

	// statistics registers (MAME keeps them per swap / nopCMD)
	std::printf("pixels in %u, out %u, z fail %u; vblanks %d, frames %d, stalls %d\n",
		v.read(R_fbiPixelsIn), v.read(R_fbiPixelsOut), v.read(R_fbiZfuncFail), vblanks, frames, stalls);
	std::printf("draw sink: %d triangles (%d textured), %d fastfills, %d LFB writes, %d texture writes, %d swaps\n",
		sink.triangles, sink.textured, sink.fastfills, sink.lfb, sink.tex, sink.swaps);
	if (sink.triangles != 3 || sink.textured != 1 || sink.fastfills != 1 || sink.lfb != 64 * 32 / 2 || sink.tex != 64 * 64 / 2 || sink.swaps != 1)
	{
		std::printf("FAIL: draw sink counts\n");
		return 1;
	}
	v.set_draw_sink(nullptr);

	// ---- optional speed measurement: many textured, fogged, depth-tested triangles with California Speed's most used
	// register setup (MAME's predefined rasterizer 0x01022819 / 0x09 / 0x01 / 0x000B0739 / 0x0F) and a generic one
	if (argc > 2 && std::strcmp(argv[2], "--bench") == 0)
	{
		auto bench = [&](const char *name, uint32_t fbzcp, uint32_t alpha, uint32_t fog, uint32_t fbz, uint32_t tex)
		{
			wr(R_textureMode, tex);
			wr(R_fbzColorPath, fbzcp);
			wr(R_alphaMode, alpha);
			wr(R_fogMode, fog);
			wr(R_fbzMode, fbz);
			uint32_t const in0 = v.read(R_fbiPixelsIn);
			auto const t0 = std::chrono::steady_clock::now();
			int const count = 4000;
			for (int i = 0; i < count; i++)
			{
				float const ox = float((i * 37) % 440), oy = float((i * 53) % 280);
				vtx tri[3] = { { ox, oy, 255, 200, 100, 255, 0x2000, 0, 0 }, { ox + 200, oy + 20, 100, 255, 200, 255, 0x8000, 512, 0 },
					{ ox + 40, oy + 200, 200, 100, 255, 255, 0xc000, 0, 512 } };
				ftriangle(tri);
			}
			while (v.read(R_status) & (1 << 9))   // until the FIFO is done
				sched.timeslice();
			double const secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
			uint32_t const pixels = (v.read(R_fbiPixelsIn) - in0) & 0xffffff;   // a 24-bit counter
			std::printf("bench %-10s: %d triangles, %.1f Mpixels in %.3f s = %.1f Mpixels/s\n", name, count, pixels / 1e6, secs, pixels / 1e6 / secs);
		};
		bench("calspeed", 0x01022819, 0x00000009, 0x00000001, 0x000B0739 | BACK, 0x0000000F);
		bench("generic", 0x01022819 ^ 0x100, 0x00000009, 0x00000001, 0x000B0739 | BACK, 0x0000000F);
	}

	// ---- the picture
	int w = 0, h = 0;
	std::vector<uint32_t> pic(1024 * 1024);
	if (!v.screen_update(pic.data(), 1024, w, h))
	{
		std::printf("FAIL: no frame\n");
		return 1;
	}
	std::printf("frame %dx%d, changed %d\n", w, h, int(v.frame_changed()));
	std::vector<uint8_t> rgba(size_t(w) * h * 4);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			uint32_t const p = pic[size_t(y) * 1024 + x];
			uint8_t *d = &rgba[(size_t(y) * w + x) * 4];
			d[0] = uint8_t(p >> 16); d[1] = uint8_t(p >> 8); d[2] = uint8_t(p); d[3] = 255;
		}
	if (!png_write_rgba(out, w, h, rgba.data()))
	{
		std::printf("FAIL: cannot write %s\n", out);
		return 1;
	}
	std::printf("wrote %s\n", out);

	// ---- checks worked out by hand
	int failures = 0;
	auto check = [&](const char *what, int x, int y, uint32_t expect)
	{
		uint32_t const got = pic[size_t(y) * 1024 + x];
		std::printf("%-34s (%3d,%3d): %06X expected %06X %s\n", what, x, y, got, expect, got == expect ? "ok" : "FAIL");
		if (got != expect)
			failures++;
	};
	// fastfill: 0x203060 -> 5-6-5 (4, 12, 12) -> through the CLUT
	uint16_t const ff = uint16_t((0x20 >> 3) << 11 | (0x30 >> 2) << 5 | (0x60 >> 3));
	check("fastfill colour", 630, 470, clut_565(ff));
	check("fastfill colour", 5, 5, clut_565(ff));
	// LFB pixels
	check("LFB pixel", 560, 16, clut_565(lfbpix(0, 0)));
	check("LFB pixel", 600, 30, clut_565(lfbpix(40, 14)));
	check("LFB pixel", 623, 47, clut_565(lfbpix(63, 31)));
	// the front buffer as it is now must equal the completed frame
	std::vector<uint32_t> now(1024 * 1024);
	int w2 = 0, h2 = 0;
	v.screen_update_now(now.data(), 1024, w2, h2);
	bool same = (w2 == w && h2 == h);
	for (int y = 0; same && y < h; y++)
		same = std::memcmp(&now[size_t(y) * 1024], &pic[size_t(y) * 1024], size_t(w) * 4) == 0;
	std::printf("screen_update_now equals the last frame: %s\n", same ? "ok" : "FAIL");
	if (!same)
		failures++;
	if (((status >> 10) & 3) != 1)
	{
		std::printf("FAIL: the swap did not happen\n");
		failures++;
	}
	std::printf(failures ? "%d FAILURES\n" : "all checks passed\n", failures);
	return failures ? 1 : 0;
}

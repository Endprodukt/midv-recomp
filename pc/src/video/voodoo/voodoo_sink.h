// An optional observer of what the Voodoo 1 draws, for a GPU renderer beside the software rasterizer (upscaling,
// widescreen). The device calls it only when one is set (voodoo1_device::set_draw_sink); it changes nothing the device
// does. All values are the device's own, at the moment of the call: plain types, so the observer needs none of the
// ported MAME headers. Register indices are the Voodoo's (dword offset / 4 within the register space, e.g. fbzMode =
// 0x110/4); see src/video/voodoo/voodoo_regs.h.
#pragma once

#include <cstdint>

// the triangle setup as the rasterizer receives it (after the subpixel adjustment of fbzColorPath bit 26)
struct voodoo_triangle_setup
{
	// vertices A, B, C in pixels (the registers' 12.4 values / 16)
	float vx[3], vy[3];
	int16_t ax, ay;                                  // vertex A, 12.4: the iterated values start here
	int32_t startr, startg, startb, starta;          // 12.12
	int32_t drdx, dgdx, dbdx, dadx;
	int32_t drdy, dgdy, dbdy, dady;
	int32_t startz, dzdx, dzdy;                      // 20.12
	int64_t startw, dwdx, dwdy;                      // 16.32
	struct tmu_setup
	{
		bool enabled;                                // the rasterizer reads this TMU (its texmode is not 0xffffffff)
		int64_t starts, startt, startw;              // S,T 14.18 (in 64 bits, << 14), W 2.30 (<< 2)
		int64_t dsdx, dtdx, dwdx;
		int64_t dsdy, dtdy, dwdy;
		// W again, in the units of the above, with what the registers cut off where the game wrote them as floats
		double exact_startw, exact_dwdx, exact_dwdy;
		// the texture as the rasterizer decoded it from the TMU's registers (MAME's rasterizer_texture)
		const uint32_t *lookup;                      // texel -> 0xAARRGGBB: 256 entries (65536 for formats 10-12)
		uint32_t lodoffset[9];                       // byte offset of each LOD in the TMU's memory
		uint32_t ram_mask;                           // the TMU's memory size - 1
		int16_t lodmin, lodmax, lodbias;             // 1/256 steps (lodmin and lodmax: << 6 of the register's 4.2)
		uint16_t lodmask;                            // the LODs present (bit n: LOD n)
		uint8_t wmask, hmask;                        // LOD 0's width - 1, height - 1
		uint8_t detailscale;
		int32_t detailmax, detailbias;
	} tmu[2];
	uint32_t color0, color1, chromakey, chromarange, fogcolor, zacolor, stipple, alpharef;
	uint16_t clipleft, clipright, cliptop, clipbottom;
	// the normalised rasterizer parameters (MAME's rasterizer_params): the registers with unused bits cleared
	uint32_t generic, fbzcp, alphamode, fogmode, fbzmode, texmode0, texmode1;
	uint8_t mark;                                    // voodoo1_device::set_draw_mark's value when the CPU wrote the triangle; bit 5: shifted (set_draw_shift)
};

struct voodoo_draw_state
{
	const uint32_t *fbi_regs;       // the FBI's 256 registers
	const uint32_t *tmu_regs[2];    // each TMU's 256 registers (nullptr: no such TMU)
	const uint8_t *fbram;           // frame buffer RAM (16-bit pixels)
	uint32_t fbmask;                // its size - 1
	const uint8_t *tmu_ram[2];      // texture RAM per TMU (nullptr: no such TMU)
	uint32_t tmu_mask[2];
	uint32_t draw_offset;           // byte offset of the buffer drawn to (fbzMode's draw buffer)
	uint32_t aux_offset;            // byte offset of the depth/alpha buffer (0xffffffff: none)
	uint32_t rowpixels;             // pixels per row of every buffer
	int32_t yorigin;                // fbiInit3's Y origin subtract
	int frontbuf, backbuf;          // indices of the front / back buffer
	uint32_t rgb_offset[3];         // byte offsets of the colour buffers (0xffffffff: none)
	const uint8_t *fogblend;        // the fog table (fogTable): 64 blend values...
	const uint8_t *fogdelta;        // ...and their deltas
	uint8_t fogdelta_mask;          // (0xff on the Voodoo 1)
	uint8_t bilinear_mask;          // the bits of the bilinear filter's fractions (0xf0 on the Voodoo 1)
	const uint32_t *clut;           // the gamma table the monitor's picture goes through: 33 entries, 0x00RRGGBB (nullptr: none)
	int clut_entries = 33;          // (256 on the Banshee: an entry a value)
	// Banshee, Voodoo 3: the TMUs read the frame buffer's memory (tmu_ram both fbram), the colour buffers lie where the
	// game's registers put them (rgb_offset[0] the one shown, [1] the one drawn to: told apart by their addresses), and
	// the linear frame buffer is the memory from lfb_offset on
	bool shared_ram = false;
	uint32_t lfb_offset = 0;
	uint32_t lfb_rowpixels = 1024;  // the pixels a row of the linear frame buffer's addresses has (1024 on the Voodoo 1)
};

class voodoo_draw_sink
{
public:
	virtual ~voodoo_draw_sink() = default;
	// a triangle about to be rasterized (triangleCMD / ftriangleCMD)
	virtual void triangle(const voodoo_draw_state &, const voodoo_triangle_setup &) {}
	// a fastfill about to run: clip rectangle, color1, zaColor; fbzMode says which buffers (RGB / aux mask)
	virtual void fastfill(const voodoo_draw_state &, uint32_t fbzmode, uint16_t clipleft, uint16_t clipright,
		uint16_t cliptop, uint16_t clipbottom, uint32_t color1, uint32_t zacolor) {}
	// a linear frame buffer write as the device executes it (offset: dword index within the LFB space)
	virtual void lfb_write(const voodoo_draw_state &, uint32_t offset, uint32_t data, uint32_t mem_mask) {}
	// a texture memory write as the device executes it (offset: dword index within the texture space; tmu from its bits)
	virtual void texture_write(const voodoo_draw_state &, int tmu, uint32_t offset, uint32_t data) {}
	// ...and where it lands: the byte offset in that TMU's memory and its length (after texture_write, once known)
	virtual void texture_written(int tmu, uint32_t byte_offset, uint32_t bytes) {}
	// (shared_ram) bytes of the frame buffer's memory were written by the CPU or the 2D blitter: textures, or pixels
	virtual void fb_written(const voodoo_draw_state &, uint32_t byte_offset, uint32_t bytes) {}
	// a buffer swap, after the buffers were rotated
	virtual void swap(const voodoo_draw_state &) {}
};

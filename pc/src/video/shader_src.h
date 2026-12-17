// GLSL sources shared by the OpenGL and Vulkan backends (compiled with -DVULKAN for SPIR-V).
#pragma once

namespace shader_src {

static const char *const kCommon = R"GLSL(
#version 450
#ifdef VULKAN
#define BIND(b) set = 0, binding = b
#define VID gl_VertexIndex
#define IID gl_InstanceIndex
#else
#define BIND(b) binding = b
#define VID gl_VertexID
#define IID gl_InstanceID
#endif
)GLSL";

// ---- occluder pass: depth only, for the part of the quad inside its outline pulled in (see the vertex shader) ------
static const char *const kOccluderFrag = R"GLSL(
layout(location = 6) in vec4 v_edge;
void main()
{
	if (min(min(v_edge.x, v_edge.y), min(v_edge.z, v_edge.w)) < 0.0) discard;
}
)GLSL";

// ---- quad pass: one instance per hardware quad --------------------------------------------
static const char *const kQuadVert = R"GLSL(
layout(location = 0) in vec4 a_p01;
layout(location = 1) in vec4 a_p23;
layout(location = 2) in vec4 a_t01;
layout(location = 3) in vec4 a_t23;
layout(location = 4) in uvec4 a_misc;
layout(location = 5) in vec4 a_zp;

layout(location = 0) out vec2 v_pos;
layout(location = 1) flat out vec4 f_p01;
layout(location = 2) flat out vec4 f_p23;
layout(location = 3) flat out vec4 f_t01;
layout(location = 4) flat out vec4 f_t23;
layout(location = 5) flat out uvec4 f_misc;
layout(location = 6) out vec4 v_edge;
layout(location = 7) flat out vec4 f_zp;
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;   // pa.y = page width in arcade pixels

void main()
{
	vec2 P[4] = vec2[4](a_p01.xy, a_p01.zw, a_p23.xy, a_p23.zw);
	vec2 lo = vec2(1e9), hi = vec2(-1e9);
	for (int i = 0; i < 4; i++)
	{
		lo = min(lo, P[i]);
		hi = max(hi, P[i]);
	}
	vec2 pg = vec2(u_par.pa.y, 512.0);
	if (u_par.pa.z > 0.5) { lo -= vec2(1.0); hi += vec2(1.0); }   // room for the half-pixel dilation (upscaled rendering)
	lo = clamp(floor(lo), vec2(0.0), pg);
	hi = clamp(ceil(hi), vec2(0.0), pg);
	vec2 corner = vec2(float(VID & 1), float(VID >> 1));
	vec2 pos = mix(lo, hi, corner);
	gl_Position = vec4(pos / pg * 2.0 - 1.0, 0.0, 1.0);
	v_pos = pos;
	f_p01 = a_p01; f_p23 = a_p23; f_t01 = a_t01; f_t23 = a_t23; f_misc = a_misc;
	f_zp = a_zp;
	// The rectangle above is the quad's bounding box, and the fragment shader throws away what lies outside the outline -
	// after working out the edges for every such pixel. For a triangle that is half of the box, and the game's large
	// polygons are triangles and slanted quads (the masks that open over the next track's picture: four triangles the size
	// of the page each). v_edge is the distance to each edge, pushed out far enough for everything the fragment shader can
	// accept (half a pixel of border, half a pixel for the page's edge): a pixel outside one of them is dropped at once.
	// Only for a convex outline, where the filled area is what lies inside all edges; any other quad keeps its box.
	//
	// pb = depth: (first quad's place in the drawing order, step, offset, 1 for the occluder pass). In the occluder pass
	// (IVideoBackend::occlude) the large opaque quads are drawn into the depth buffer alone, cut down to what they cover
	// for certain - the outline pulled in instead of pushed out - with their place in the order (a_misc.w) as depth.
	// pb.w = 2 (IVideoBackend::draw_depth): the depth is the quad's own, a plane over the page (a_zp, see GpuQuad::zp).
	bool occl = u_par.pb.w > 0.5 && u_par.pb.w < 1.5;
	gl_Position.z = (occl ? float(a_misc.w) : u_par.pb.x + float(IID)) * u_par.pb.y + u_par.pb.z;
	if (u_par.pb.w > 1.5) gl_Position.z = (a_zp.x * (pos.x - P[0].x) + a_zp.y * (pos.y - P[0].y) + a_zp.z) * u_par.pb.y + u_par.pb.z;
	vec2 E[4];
	float area = 0.0;
	for (int i = 0; i < 4; i++)
	{
		int j = (i + 1) & 3;
		E[i] = P[j] - P[i];
		area += P[i].x * P[j].y - P[j].x * P[i].y;
	}
	float s = area > 0.0 ? 1.0 : -1.0;
	bool convex = abs(area) > 2.0;
	for (int i = 0; i < 4; i++)
	{
		vec2 a = E[i], b = E[(i + 1) & 3];
		if (s * (a.x * b.y - a.y * b.x) < 0.0) convex = false;
	}
	float d[4];
	for (int i = 0; i < 4; i++)
	{
		float len = length(E[i]);
		d[i] = occl && !convex ? -1.0 : 1.0;
		if (convex && len > 1e-3)
		{
			vec2 n = s * vec2(-E[i].y, E[i].x) / len;   // towards the inside
			d[i] = dot(n, pos - P[i]) + (occl ? -1.5 : 1.5) * (abs(n.x) + abs(n.y));
		}
	}
	v_edge = vec4(d[0], d[1], d[2], d[3]);
}
)GLSL";

static const char *const kQuadFrag = R"GLSL(
layout(location = 0) in vec2 v_pos;
layout(location = 1) flat in vec4 f_p01;
layout(location = 2) flat in vec4 f_p23;
layout(location = 3) flat in vec4 f_t01;
layout(location = 4) flat in vec4 f_t23;
layout(location = 5) flat in uvec4 f_misc;
layout(location = 6) in vec4 v_edge;
layout(location = 7) flat in vec4 f_zp;

layout(BIND(0)) uniform usampler2D u_tex;    // 256 x 16384, R8UI texture RAM
layout(BIND(1)) uniform sampler2D u_pal;     // 256 x 128, RGBA8 palette (32768 entries)
layout(BIND(2)) uniform sampler2DArray u_repl; // replacement pictures, packed into layers (see the replacement branch below)
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;
layout(BIND(4)) uniform sampler2DArray u_ref;  // the colours the replacement pictures were made with, one texel each (alpha 0: no picture)

layout(location = 0) out vec4 o_color;
// the depth test (is the pixel under a large opaque quad drawn later? see the backends' occlude) comes before the
// shader, so that a hidden pixel costs nothing; the shader writes no depth, and what it discards changes nothing there
// (not for draw_depth, LATE_DEPTH: there the quads write their depth, and a see-through texel must not)
#ifndef LATE_DEPTH
layout(early_fragment_tests) in;
#endif

// evaluate the two boundary edges of the quad at height y; returns false if fewer than 2 cross.
// clampsel: choose edges using y clamped into the vertical extent, but evaluate at the real y
// (extrapolation, like the hardware's scanline walker).
// T: the texture coordinate times w, and w (1 / depth, or 1: see the perspective in main)
bool scan(vec2 P[4], vec3 T[4], float y, bool clampsel, out float xl, out float xr, out vec3 tl, out vec3 tr)
{
	float ymin = min(min(P[0].y, P[1].y), min(P[2].y, P[3].y));
	float ymax = max(max(P[0].y, P[1].y), max(P[2].y, P[3].y));
	float ys = clampsel ? clamp(y, ymin, ymax - 1e-4) : y;
	xl = 1e9; xr = -1e9; tl = vec3(0.0, 0.0, 1.0); tr = vec3(0.0, 0.0, 1.0);
	int cnt = 0;
	for (int i = 0; i < 4; i++)
	{
		int j = (i + 1) & 3;
		float ya = P[i].y, yb = P[j].y;
		if ((ya <= ys && ys < yb) || (yb <= ys && ys < ya))
		{
			float t = (y - ya) / (yb - ya);
			float x = mix(P[i].x, P[j].x, t);
			vec3 tc = mix(T[i], T[j], t);
			if (x < xl) { xl = x; tl = tc; }
			if (x > xr) { xr = x; tr = tc; }
			cnt++;
		}
	}
	return cnt >= 2;
}

vec3 palette(uint idx)
{
	idx &= 0x7fffu;
	return texelFetch(u_pal, ivec2(int(idx & 255u), int(idx >> 8)), 0).rgb;
}

uint texel(uint base, int col, int row)
{
	int lin = int(base) * 256 + (row & 255) * 256 + col;
	if (lin < 0 || lin >= 4194304) return 0u;
	return texelFetch(u_tex, ivec2(lin & 255, lin >> 8), 0).r;
}

// A checkerboard in the picture itself: every other texel dark, the others see-through - the arcade's way to darken
// what is behind a HUD display (Off Road Challenge: the speed, the gear). The machine has found the board
// (MidVUnit::board_picture) and says where its solid texels lie: P = (column + row) & 1.
// A solid texel of the board: at such a place, with at least three see-through neighbours (the display's frame can
// touch it on one side). Whatever its colour - the artwork has single stray ones.
bool board_solid(uint base, int x, int y, int P)
{
	if (((x + y) & 1) != P || texel(base, x, y) == 0u) return false;
	return int(texel(base, x - 1, y) == 0u) + int(texel(base, x + 1, y) == 0u) + int(texel(base, x, y - 1) == 0u) + int(texel(base, x, y + 1) == 0u) >= 3;
}
// A see-through texel of the board: between the solid places, with a solid texel on at least two sides (the board's
// or the frame's: what lies outside an open edge of the board has one), one of them the board's.
bool board_gap(uint base, int x, int y, int P)
{
	if (((x + y) & 1) == P || texel(base, x, y) != 0u) return false;
	bool l = texel(base, x - 1, y) != 0u, r = texel(base, x + 1, y) != 0u, u = texel(base, x, y - 1) != 0u, d = texel(base, x, y + 1) != 0u;
	if (int(l) + int(r) + int(u) + int(d) < 2) return false;
	return (l && board_solid(base, x - 1, y, P)) || (r && board_solid(base, x + 1, y, P)) || (u && board_solid(base, x, y - 1, P)) || (d && board_solid(base, x, y + 1, P));
}
// Is the texel at (x, y) part of the board?
bool board(uint base, int x, int y, int P)
{
	if (texel(base, x, y) != 0u) return board_solid(base, x, y, P);
	if (((x + y) & 1) != P) return board_gap(base, x, y, P);
	// (a solid place that is see-through - the artwork leaves one out in a corner: the board's when all around it is
	// solid or the board's)
	int n = 0;
	for (int k = 0; k < 4; k++)
	{
		int nx = x + (k == 0 ? -1 : k == 1 ? 1 : 0), ny = y + (k == 2 ? -1 : k == 3 ? 1 : 0);
		if (texel(base, nx, ny) != 0u) continue;
		if (!board_gap(base, nx, ny, P)) return false;
		n++;
	}
	return n > 0;
}

void main()
{
	if (min(min(v_edge.x, v_edge.y), min(v_edge.z, v_edge.w)) < 0.0) discard;   // outside the outline (see the vertex shader)
	// (the high halves of the two words: a window of texels outside which the quad is not drawn, see MidVUnit::cutout_clip)
	uint flags = f_misc.x & 0xffffu, pix = f_misc.y & 0xffffu, base = f_misc.z & 0xffffu;
	uint cl = f_misc.x >> 16, ch = f_misc.y >> 16;
	vec2 P[4] = vec2[4](f_p01.xy, f_p01.zw, f_p23.xy, f_p23.zw);
	vec2 T[4] = vec2[4](f_t01.xy, f_t01.zw, f_t23.xy, f_t23.zw);

	// Hardware model: vertices sit at pixel centres (x + 0.5, plus 0.001 on "right/bottom" points);
	// a pixel is covered when its centre lies between the two boundary edges of the scanline and
	// the texture coordinate is interpolated along the edges and then across the scanline.
	// the page border strip (half an arcade pixel, only visible when upscaled) follows the first/last pixel row/column
	vec2 vp = clamp(v_pos, vec2(0.5), vec2(u_par.pa.y - 0.5, 511.5));
	float xl, xr; vec3 tl, tr;
	// The perspective. The hardware steps through the texture evenly from corner to corner along the screen, whatever
	// the polygon's slope: on a polygon that leads away from the camera the far half of the texture gets as much room
	// as the near half, and the texture bends at the diagonal and swims as the polygon moves. Where the game's depth of
	// the four corners came with the polygon (f_zp = nearest depth / depth of each corner, times the fade below; 0
	// without one - MidVUnit::quad_z), coordinate / depth and 1 / depth are stepped through instead and divided at the
	// pixel, which is the texture as it lies on the polygon. (Not with pb.w = 2, draw_depth: there the four numbers are
	// the depth as a plane.)
	bool persp = u_par.pb.w < 1.5 && f_zp.x > 0.0;
	float fade = persp ? max(max(f_zp.x, f_zp.y), max(f_zp.z, f_zp.w)) : 1.0;
	vec4 W = persp ? f_zp / fade : vec4(1.0);
	vec3 TW[4] = vec3[4](vec3(T[0] * W.x, W.x), vec3(T[1] * W.y, W.y), vec3(T[2] * W.z, W.z), vec3(T[3] * W.w, W.w));
	// Upscaled: the hardware fills whole arcade pixels whose centre is inside, so two polygons that meet on a pixel boundary
	// (one ends at row Y, the next starts at row Y+1) leave a gap between the pixel centres when rendered finer. The polygon is
	// therefore grown by half an arcade pixel on every side, which closes such seams (neighbours overlap by up to one pixel).
	bool dil = u_par.pa.z > 0.5;
	if (dil)
	{
		float ymin = min(min(P[0].y, P[1].y), min(P[2].y, P[3].y));
		float ymax = max(max(P[0].y, P[1].y), max(P[2].y, P[3].y));
		if (vp.y < ymin - 0.5 || vp.y >= ymax + 0.5) discard;
		// the added border takes span and texture coordinates from the nearest row / column inside the polygon: extrapolating
		// the edges would reach texels outside the polygon's part of the texture page (stray colours along the seams)
		bool hit = scan(P, TW, clamp(vp.y, ymin, ymax - 1e-3), false, xl, xr, tl, tr) && vp.x >= xl - 0.5 && vp.x < xr + 0.5;
		if (!hit)
		{
			// The border above only grows the first and last row and the ends of every row. A slanted, nearly horizontal edge
			// (the thin strips a distant road is made of: one pixel high, a hundred wide) gets nothing from that: half a pixel
			// sideways is a hundredth of a pixel in height, and between two such strips a hairline of the background shows
			// (blue lines across the road in Cruis'n World's Hawaii). So a point also belongs to the polygon when the row
			// half a pixel above or below it covers it; it takes that row's texture coordinate.
			float ya = clamp(vp.y - 0.5, ymin, ymax - 1e-3), yb = clamp(vp.y + 0.5, ymin, ymax - 1e-3);
			hit = scan(P, TW, ya, false, xl, xr, tl, tr) && vp.x >= xl - 0.5 && vp.x < xr + 0.5;
			if (!hit) hit = scan(P, TW, yb, false, xl, xr, tl, tr) && vp.x >= xl - 0.5 && vp.x < xr + 0.5;
		}
		if (!hit) discard;
	}
	else
	{
		// The arcade's own pixels: the pixel's centre, exactly. v_pos is interpolated over the quad's box and lies a hair
		// off the centre; a quad's first row and first column are exactly on its corners (x + 0.5), and with v_pos a hair
		// before them they were left out - every picture of the HUD a row and a column short against the software
		// renderer and MAME, and single pixels along the edges of the 3D world (11 December 2026, tools/mamecmp).
		vp = floor(vp) + 0.5;
		if (!scan(P, TW, vp.y, false, xl, xr, tl, tr)) discard;
		if (vp.x < xl || vp.x >= xr) discard;
	}
	vec3 uvw = mix(tl, tr, clamp((vp.x - xl) / max(xr - xl, 1e-6), 0.0, 1.0));
	vec2 uv = uvw.xy / max(uvw.z, 1e-6);
	// The fade at the end of the draw distance: a polygon there is drawn thinner the farther it is (fade < 1), so that it
	// comes into view gradually. Thinner means fewer of its pixels, in a 4 x 4 pattern of the rendered picture's pixels;
	// scaled down to the window that is a transparency. At the arcade's own resolution the pattern would show as a
	// grid: there the polygon appears at half the way instead.
	if (fade < 0.999)
	{
		const int bayer[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
		ivec2 fp = ivec2(gl_FragCoord.xy) & 3;
		float th = u_par.pa.z > 0.5 ? (float(bayer[fp.y * 4 + fp.x]) + 0.5) / 16.0 : 0.5;
		if (fade <= th) discard;
	}
	if (ch != 0u && (uv.x < float(cl & 0xffu) || uv.y < float(cl >> 8) || uv.x >= float((ch & 0xffu) + 1u) || uv.y >= float((ch >> 8) + 1u))) discard;

	if ((flags & 0x2000u) != 0u)
	{
		ivec2 pp = ivec2(floor(v_pos));
		if (((pp.x ^ pp.y) & 1) != 0) discard;
	}

	bool textured = (flags & 0x300u) == 0x100u;
	uint mode = flags & 0xc00u;
	if (!textured || mode == 0x400u)
	{
		o_color = vec4(palette(pix + (flags & 0xffu)), 1.0);
		return;
	}

	// A picture with a checkerboard of its own (bit 16 of the texture base: the machine has found one, with modern
	// shadows - MidVUnit::gpu_add_quad; bit 17: where its solid texels lie, bits 18 to 25: their texel): the board is
	// the dark colour at half strength over what is behind, which is what the arcade's pattern is on average, at any
	// size of the picture and with nothing left of the pattern. Such a picture is drawn blended (the backends' draw());
	// everything else of it is solid as before. With the texture filter the outline goes by the weights (below); a
	// replacement picture's board is the original's, texel by texel.
	bool marked = (f_misc.z & 0x10000u) != 0u && mode == 0x800u;
	int bpar = int((f_misc.z >> 17) & 1u);
	vec4 bcol = vec4(palette(pix + ((f_misc.z >> 18) & 0xffu)), 0.5);
	if (marked && (u_par.pa.x <= 0.5 || f_misc.w != 0u))
	{
		ivec2 ci = ivec2(floor(uv));
		if (board(base, ci.x, ci.y, bpar)) { o_color = bcol; return; }
	}

	if (f_misc.w != 0u)
	{
		// A replacement picture holds this polygon's texels: f_misc.w = the atlas layer + 1 and the row offset of the
		// picture's run (see GpuQuad::edge), the top bits of f_misc.z the pack's scale. The layers are laid out like the
		// strip: atlas texel (x, y) = strip texel (x, row + dy).
		int layer = int(f_misc.w & 0xffu) - 1;
		int dy = int((f_misc.w >> 8) & 0x7fffu) - 16384;
		// (bit 31: the export of this picture had no see-through texel - the export only ever saw it drawn without the key, as
		// World's trophy girl when no export run came first - so its alpha says nothing: drawn with the key, texel 0 of the
		// original decides. Its outline is then the original's, texel by texel; a keyed export gives the smooth one.)
		bool key_by_texel = (f_misc.w & 0x80000000u) != 0u;
		// The polygon reads its own rectangle of the sheet and nothing else (the original picks single texels). A filtered
		// read is wider than a texel: with the smaller levels and the anisotropic filter, at a flat angle many texels along
		// the road, and at the rectangle's edge that took in whatever lies beside it on the sheet - light stripes across
		// the road at every polygon. The point read is therefore kept half its own footprint inside the rectangle.
		vec2 tmin = min(min(T[0], T[1]), min(T[2], T[3])) - 0.5, tmax = max(max(T[0], T[1]), max(T[2], T[3])) + 0.5;
		vec2 hf = max(0.5 * (abs(dFdx(uv)) + abs(dFdy(uv))), vec2(0.125));
		vec2 lo = tmin + hf, hi = tmax - hf, mid = 0.5 * (tmin + tmax);
		vec2 uc = vec2(lo.x < hi.x ? clamp(uv.x, lo.x, hi.x) : mid.x, lo.y < hi.y ? clamp(uv.y, lo.y, hi.y) : mid.y);
		float ry = float(base) + mod(uc.y, 256.0);   // the strip row
		// (the smaller levels and the anisotropic filter go by how fast the coordinates change from pixel to pixel: taken from
		// uv itself, which has no jump where the row wraps round)
		vec4 rc = textureGrad(u_repl, vec3(uc.x / 256.0, (ry + float(dy)) / 1024.0, float(layer)), dFdx(uv) / vec2(256.0, 1024.0), dFdy(uv) / vec2(256.0, 1024.0));
		if (mode != 0u && (key_by_texel ? texel(base, int(floor(uv.x)), int(floor(uv.y))) == 0u : rc.a < 0.5)) discard;
		if (mode == 0xc00u) { o_color = vec4(palette(pix + (flags & 0xffu)), 1.0); return; }   // a mask: the shape only, in the polygon's colour
		// The palette in use may give the texels other colours than the picture was made with (a palette animation such as
		// the tachometer's gradient, a fade, another car colour): the difference, filtered over the four texels around the
		// point as the picture itself is, is added. With the exported palette it is exactly zero.
		vec2 st = uv - 0.5;
		ivec2 i0 = ivec2(floor(st));
		vec2 f = st - vec2(i0);
		vec3 dcur = vec3(0.0), dref = vec3(0.0);
		float aw = 0.0;
		for (int k = 0; k < 4; k++)
		{
			int dx = k & 1, dyy = k >> 1;
			float w = (dx == 1 ? f.x : 1.0 - f.x) * (dyy == 1 ? f.y : 1.0 - f.y);
			int lin = int(base) * 256 + ((i0.y + dyy) & 255) * 256 + i0.x + dx;
			if (lin < 0 || lin >= 4194304) continue;
			uint t = texelFetch(u_tex, ivec2(lin & 255, lin >> 8), 0).r;
			if (mode != 0u && t == 0u) continue;
			vec4 ref = texelFetch(u_ref, ivec3(lin & 255, clamp((lin >> 8) + dy, 0, 1023), layer), 0);
			if (ref.a < 0.5) continue;
			dcur += palette(pix + t) * w;
			dref += ref.rgb * w;
			aw += w;
		}
		vec3 col = rc.rgb + (aw > 0.0 ? (dcur - dref) / aw : vec3(0.0));
		// drawn without the key, texel 0 shows the palette's colour for it (the black panel behind the checkpoint's digits);
		// the picture is see-through there
		if (mode == 0u) col = mix(palette(pix + texel(base, int(floor(uv.x)), int(floor(uv.y)))), col, rc.a);
		o_color = vec4(clamp(col, 0.0, 1.0), 1.0);
		return;
	}

	bool filt = u_par.pa.x > 0.5;
	if (!filt)
	{
		ivec2 ti = ivec2(floor(uv));
		uint t = texel(base, ti.x, ti.y);
		if (mode != 0u && t == 0u) discard;
		uint idx = (mode == 0xc00u) ? (pix + (flags & 0xffu)) : (pix + t);
		o_color = vec4(palette(idx), 1.0);
		return;
	}

	// optional bilinear filtering on the resolved colours
	vec2 st = uv - 0.5;
	ivec2 i0 = ivec2(floor(st));
	vec2 f = st - vec2(i0);
	vec3 acc = vec3(0.0);
	float aw = 0.0, bw = 0.0;
	for (int k = 0; k < 4; k++)
	{
		int dx = k & 1, dy = k >> 1;
		float w = (dx == 1 ? f.x : 1.0 - f.x) * (dy == 1 ? f.y : 1.0 - f.y);
		uint t = texel(base, i0.x + dx, i0.y + dy);
		// (a texel of the picture's checkerboard, see above: neither solid nor see-through)
		if (marked && board(base, i0.x + dx, i0.y + dy, bpar)) { bw += w; continue; }
		float a = (mode != 0u && t == 0u) ? 0.0 : 1.0;
		uint idx = (mode == 0xc00u) ? (pix + (flags & 0xffu)) : (pix + t);
		acc += palette(idx) * (w * a);
		aw += w * a;
	}
	// (where the solid texels do not have half the weight but they and the board together do: the board)
	if (aw < 0.5 && bw > 0.0 && aw + bw >= 0.5) { o_color = bcol; return; }
	if (aw < 0.5) discard;
	o_color = vec4(acc / aw, 1.0);
}
)GLSL";

// ---- fullscreen-rect pass (present + CPU overlay) ------------------------------------------------
// Params.pa = NDC rect (x0, y0, x1, y1) for corner (0,0) -> (1,1); Params.pb = uv rect (u0, v0, u1, v1)
static const char *const kRectVert = R"GLSL(
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;
layout(location = 0) out vec2 v_uv;
void main()
{
	vec2 c = vec2(float(VID & 1), float(VID >> 1));
	vec2 ndc = mix(u_par.pa.xy, u_par.pa.zw, c);
	v_uv = mix(u_par.pb.xy, u_par.pb.zw, c);
	gl_Position = vec4(ndc, 0.0, 1.0);
}
)GLSL";

static const char *const kPresentFrag = R"GLSL(
layout(location = 0) in vec2 v_uv;
layout(BIND(0)) uniform sampler2D u_page;
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;
layout(location = 0) out vec4 o_color;

float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

// The picture at a point of the window. Where the rendered picture is finer than the window (internal resolution above
// the window's: supersampling), one read would pick one or four of the pixels that fall into a window pixel and drop the
// rest - edges crawl and fine textures flicker as before. All of them are averaged: n x n reads over the window pixel's
// area, n up to 4.
vec3 page(vec2 uv)
{
	vec2 lo = min(u_par.pb.xy, u_par.pb.zw), hi = max(u_par.pb.xy, u_par.pb.zw);
	vec2 fw = vec2(abs(dFdx(v_uv.x)) + abs(dFdy(v_uv.x)), abs(dFdx(v_uv.y)) + abs(dFdy(v_uv.y)));
	vec2 per = fw * vec2(textureSize(u_page, 0));   // rendered pixels per window pixel
	int n = int(clamp(ceil(max(per.x, per.y) * 0.5 - 0.05), 1.0, 4.0));
	if (n <= 1) return texture(u_page, uv).rgb;
	vec3 acc = vec3(0.0);
	for (int j = 0; j < n; j++)
		for (int i = 0; i < n; i++)
			acc += texture(u_page, clamp(uv + ((vec2(float(i), float(j)) + 0.5) / float(n) - 0.5) * fw, lo, hi)).rgb;
	return acc / float(n * n);
}

// pc = (unused, look, the look's strength 0..1, unused)
//   (pc.x was the anti-aliasing: FXAA on the scaled output. Taken out on 27 November 2026 - a filter on the finished
//   picture cannot tell a polygon's edge from the contrast inside a texture and softened both; the edges are smoothed
//   by the supersampling, which leaves the textures as they are.)
//   (look 1, "modern" - a glow around what is bright and fuller colours - was taken out on 27 November 2026: the glow
//   stood around the games' white lettering like a ghost of it. The number is not used again.)
//   look 2 "picture tube": the arcade monitor - scanlines between the picture's rows, a colour mask, darker corners
void main()
{
	vec3 rgbM = page(v_uv);
	vec3 col = rgbM;
	vec2 px = vec2(abs(dFdx(v_uv.x)) + abs(dFdy(v_uv.x)), abs(dFdx(v_uv.y)) + abs(dFdy(v_uv.y)));
	float look = u_par.pc.y, k = clamp(u_par.pc.z, 0.0, 1.0);
	if (look > 1.5 && k > 0.0)
	{
		// one arcade pixel in texture coordinates (the page is 512 rows high)
		vec2 ts = vec2(textureSize(u_page, 0));
		vec2 ap = vec2(ts.y / (512.0 * ts.x), 1.0 / 512.0);
		vec2 lo = min(u_par.pb.xy, u_par.pb.zw), hi = max(u_par.pb.xy, u_par.pb.zw);
		// the glow: what is bright around the point, on two rings of 2.5 and 6 arcade pixels
		vec3 glow = vec3(0.0);
		for (int i = 0; i < 6; i++)
		{
			float a = float(i) * 1.0471976;
			vec3 c1 = texture(u_page, clamp(v_uv + vec2(cos(a), sin(a)) * 2.5 * ap, lo, hi)).rgb;
			vec3 c2 = texture(u_page, clamp(v_uv + vec2(cos(a + 0.5235988), sin(a + 0.5235988)) * 6.0 * ap, lo, hi)).rgb;
			glow += c1 * smoothstep(0.62, 1.0, luma(c1)) * 0.6 + c2 * smoothstep(0.62, 1.0, luma(c2)) * 0.4;
		}
		glow /= 6.0;
		{
			col = 1.0 - (1.0 - clamp(col, 0.0, 1.0)) * (1.0 - clamp(glow * 0.4 * k, 0.0, 1.0));
			// scanlines: dark between the rows, only where the window has pixels to show them with
			float rows = px.y * 512.0;   // arcade rows per window pixel
			float line = 0.5 - 0.5 * cos(6.2831853 * v_uv.y * 512.0);
			col *= 1.0 - 0.55 * k * (1.0 - line) * clamp((0.62 - rows) / 0.15, 0.0, 1.0);
			// the mask: red, green and blue stripes, one window pixel each
			int m = int(mod(gl_FragCoord.x, 3.0));
			vec3 mask = vec3(m == 0 ? 1.0 : 0.78, m == 1 ? 1.0 : 0.78, m == 2 ? 1.0 : 0.78);
			col *= mix(vec3(1.0), mask, 0.7 * k);
			col *= 1.0 + 0.32 * k;
			vec2 c = (v_uv - lo) / max(hi - lo, vec2(1e-6)) * 2.0 - 1.0;
			col *= 1.0 - 0.22 * k * dot(c, c) * 0.5;
		}
	}
	o_color = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)GLSL";

static const char *const kOverlayFrag = R"GLSL(
layout(location = 0) in vec2 v_uv;
layout(BIND(0)) uniform usampler2D u_ovl;    // 512 x 512 R16UI, bit 15 = valid
layout(BIND(1)) uniform sampler2D u_pal;
layout(location = 0) out vec4 o_color;
void main()
{
	ivec2 p = ivec2(floor(v_uv * 512.0));
	uint v = texelFetch(u_ovl, p, 0).r;
	if ((v & 0x8000u) == 0u) discard;
	v &= 0x7fffu;
	o_color = vec4(texelFetch(u_pal, ivec2(int(v & 255u), int(v >> 8)), 0).rgb, 1.0);
}
)GLSL";

// ---- shadow mask: hard coverage of the game's shadow quads (union of the triangles), no dither -----------
static const char *const kShadowMaskFrag = R"GLSL(
layout(location = 0) in vec2 v_pos;
layout(location = 1) flat in vec4 f_p01;
layout(location = 2) flat in vec4 f_p23;
layout(location = 3) flat in vec4 f_t01;
layout(location = 4) flat in vec4 f_t23;
layout(location = 5) flat in uvec4 f_misc;
layout(BIND(0)) uniform usampler2D u_tex;
layout(location = 0) out vec4 o_color;

uint texel(uint base, int col, int row)
{
	int lin = int(base) * 256 + (row & 255) * 256 + col;
	if (lin < 0 || lin >= 4194304) return 0u;
	return texelFetch(u_tex, ivec2(lin & 255, lin >> 8), 0).r;
}

// evaluate the two boundary edges of the quad at height y; returns false if fewer than 2 cross.
// clampsel: choose edges using y clamped into the vertical extent, but evaluate at the real y
// (extrapolation, like the hardware's scanline walker).
bool scan(vec2 P[4], vec2 T[4], float y, bool clampsel, out float xl, out float xr, out vec2 tl, out vec2 tr)
{
	float ymin = min(min(P[0].y, P[1].y), min(P[2].y, P[3].y));
	float ymax = max(max(P[0].y, P[1].y), max(P[2].y, P[3].y));
	float ys = clampsel ? clamp(y, ymin, ymax - 1e-4) : y;
	xl = 1e9; xr = -1e9; tl = vec2(0.0); tr = vec2(0.0);
	int cnt = 0;
	for (int i = 0; i < 4; i++)
	{
		int j = (i + 1) & 3;
		float ya = P[i].y, yb = P[j].y;
		if ((ya <= ys && ys < yb) || (yb <= ys && ys < ya))
		{
			float t = (y - ya) / (yb - ya);
			float x = mix(P[i].x, P[j].x, t);
			vec2 tc = mix(T[i], T[j], t);
			if (x < xl) { xl = x; tl = tc; }
			if (x > xr) { xr = x; tr = tc; }
			cnt++;
		}
	}
	return cnt >= 2;
}


void main()
{
	vec2 P[4] = vec2[4](f_p01.xy, f_p01.zw, f_p23.xy, f_p23.zw);
	vec2 T[4] = vec2[4](f_t01.xy, f_t01.zw, f_t23.xy, f_t23.zw);
	float xl, xr; vec2 tl, tr;
	if (!scan(P, T, v_pos.y, false, xl, xr, tl, tr)) discard;
	if (v_pos.x < xl || v_pos.x >= xr) discard;
	uint flags = f_misc.x, base = f_misc.z & 0xffffu;   // (the high half belongs to the texture replacement, see GpuQuad::edge)
	uint mode = flags & 0xc00u;
	if ((flags & 0x300u) == 0x100u && (mode == 0x800u || mode == 0xc00u))
	{
		vec2 uv = mix(tl, tr, (v_pos.x - xl) / max(xr - xl, 1e-6));
		ivec2 ti = ivec2(floor(uv));
		if (texel(base, ti.x, ti.y) == 0u) discard;
	}
	o_color = vec4(1.0);
}
)GLSL";

// ---- shadow blur: the mask, blurred, into a second mask of the same (low) resolution ---------------------
// Params.pc = (unused, radius in mask pixels, 1/width, 1/height); pa/pb place the rect (whole mask, uv 0..1)
static const char *const kShadowBlurFrag = R"GLSL(
layout(location = 0) in vec2 v_uv;
layout(BIND(0)) uniform sampler2D u_mask;
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;
layout(location = 0) out vec4 o_color;
void main()
{
	float radius = max(u_par.pc.y, 0.5);
	float sigma = radius * 0.5;
	vec2 texel = u_par.pc.zw;
	float step_px = max(1.0, radius / 3.0);
	float acc = 0.0, wsum = 0.0;
	for (int j = -3; j <= 3; j++)
		for (int i = -3; i <= 3; i++)
		{
			vec2 d = vec2(float(i), float(j)) * step_px;
			float w = exp(-dot(d, d) / (2.0 * sigma * sigma));
			acc += w * texture(u_mask, v_uv + d * texel).r;
			wsum += w;
		}
	o_color = vec4(acc / wsum);
}
)GLSL";

// ---- shadow composite: the blurred mask darkens the page (one filtered sample per pixel) -----------------
// Params.pc.x = strength; pa/pb place the rect (whole page, uv 0..1)
static const char *const kShadowCompFrag = R"GLSL(
layout(location = 0) in vec2 v_uv;
layout(BIND(0)) uniform sampler2D u_mask;
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;
layout(location = 0) out vec4 o_color;
void main()
{
	float a = texture(u_mask, v_uv).r * u_par.pc.x;
	if (a <= 0.002) discard;
	o_color = vec4(0.0, 0.0, 0.0, a);
}
)GLSL";

// ---- Cruis'n Exotica's Zeus 2 (src/video/zeus2_gpu.cpp): the rules of MAME's rasterizer (src/video/zeus2.cpp,
// render_poly_8bit), at the page's resolution. Triangles with GpuZeusVert corners; z, u/z, v/z and 1/z are interpolated
// across the screen as MAME does (noperspective), the texture's perspective is the divide per pixel.
static const char *const kZeusVert = R"GLSL(
layout(location = 0) in vec4 a_p;     // x y z u/z
layout(location = 1) in vec2 a_t;     // v/z 1/z
layout(location = 2) in uvec4 a_m0;   // texbase tex pal solid
layout(location = 3) in uvec4 a_m1;   // alpha flags zmin light/z
layout(location = 4) in uvec2 a_m2;   // replacement layer + 1, its rows
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;   // pa.x: the page's width in arcade pixels
layout(location = 0) noperspective out float v_z;
layout(location = 1) noperspective out vec3 v_t;
layout(location = 2) flat out uvec4 f_m0;
layout(location = 3) flat out uvec4 f_m1;
layout(location = 4) noperspective out float v_l;
layout(location = 5) flat out uvec2 f_m2;
void main()
{
	v_z = a_p.z;
	f_m2 = a_m2;
	v_l = uintBitsToFloat(a_m1.w);
	v_t = vec3(a_p.w, a_t.x, a_t.y);
	f_m0 = a_m0;
	f_m1 = a_m1;
	// (row 0 of the page at -1: the first row of the image in OpenGL's and in Vulkan's framebuffer alike)
	gl_Position = vec4(a_p.x / u_par.pa.x * 2.0 - 1.0, a_p.y / 512.0 * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

static const char *const kZeusFrag = R"GLSL(
layout(location = 0) noperspective in float v_z;
layout(location = 1) noperspective in vec3 v_t;
layout(location = 2) flat in uvec4 f_m0;
layout(location = 3) flat in uvec4 f_m1;
layout(location = 4) noperspective in float v_l;   // the corner light / z (zeus2.cpp zeus2_draw_quad)
layout(location = 5) flat in uvec2 f_m2;          // a replacement picture: layer + 1 | its tile (0 none), the texture's first row | rows << 16
layout(BIND(0)) uniform usampler2D u_wave;   // waveram 0: 4M words as 2048 x 2048
layout(BIND(1)) uniform sampler2D u_zpal;    // the palettes, a row each
layout(BIND(2)) uniform sampler2DArray u_repl;   // replacement pictures, in tiles of layers (zeus2_texrepl.h)
layout(location = 0, index = 0) out vec4 o_color;
layout(location = 0, index = 1) out vec4 o_dst;   // the destination's factor (dual-source blending: ONE, SRC1_COLOR)

uint wword(uint w) { return texelFetch(u_wave, ivec2(int(w & 2047u), int((w >> 11) & 2047u)), 0).r; }
uint wbyte(uint a) { return (wword(a >> 2) >> ((a & 3u) * 8u)) & 0xffu; }
uint wshort(uint a) { return (wword(a >> 1) >> ((a & 1u) * 16u)) & 0xffffu; }

// zeus2.h's texel accessors: x, y texels, base the texture's first byte, width in texels
uint texel(uint fmt, uint base, uint y, uint x, uint width)
{
	if (fmt == 0u) return (wbyte(base + (y / 4u) * (width * 4u) + ((x / 4u) << 3) + ((y & 3u) << 1) + ((x / 2u) & 1u)) >> (4u * (x & 1u))) & 15u;
	if (fmt == 1u) return wbyte(base + (y / 2u) * (width * 2u) + ((x / 4u) << 3) + ((y & 1u) << 2) + (x & 3u));
	if (fmt == 2u) return wbyte(base + (((y / 2u) * (width * 2u) + ((x / 2u) << 2) + ((y & 1u) << 1) + (x & 1u)) << 1));
	return wbyte(base + (y / 4u) * (width * 4u) + ((x / 2u) << 3) + ((y & 3u) << 1) + (x & 1u));
}
uint alpha8(uint base, uint y, uint x, uint width)
{
	return wbyte(base + (((y / 2u) * (width * 2u) + ((x / 2u) << 2) + ((y & 1u) << 1) + (x & 1u)) << 1) + 1u);
}
vec3 pal(uint i) { return texelFetch(u_zpal, ivec2(int(i), int(f_m0.z)), 0).rgb; }

void main()
{
	const uint flags = f_m1.y, fmt = f_m0.y & 15u, width = (f_m0.y >> 8) & 0xfffu, trans = (f_m0.y >> 20) & 0x1ffu;
	// the depth: the clear's far value, or floored, never below 0
	int cur = int(v_z);
	if ((flags & 4u) != 0u) cur = 0xffffff;
	else if ((flags & 8u) != 0u) cur = max(cur, int(f_m1.z));
	cur = clamp(cur, 0, 0xffffff);
	gl_FragDepth = float(cur) / 16777216.0;

	int curu = int(v_t.x / v_t.z), curv = int(v_t.y / v_t.z);
	uint u0 = uint(max(curu >> 8, 0)), v0 = uint(max(curv >> 8, 0)), u1 = u0 + 1u, v1 = v0 + 1u;
	float uf = float(curu & 255) / 256.0, vf = float(curv & 255) / 256.0;
	const uint base = f_m0.x * 4u;
	float sa = float(f_m1.x & 0xffffu) / 256.0, da = float(f_m1.x >> 16) / 256.0;
	bool blend = (flags & 2u) != 0u;
	vec3 col;
	if ((flags & 16u) != 0u && blend && fmt <= 1u)
	{
		// a modern car shadow (zeus2_gpu.cpp): how much of a disc of the radius around the point its picture covers, 7 x 7
		// samples (outside the texels the polygon shows: not), and their colour
		float r = float((flags >> 8) & 0xffffu) / 16.0, n = 0.0, cover = 0.0;
		vec2 c = vec2(v_t.x, v_t.y) / v_t.z / 256.0;
		vec2 lo = vec2(float(f_m2.x & 0xffffu), float(f_m2.y & 0xffffu)), hi = vec2(float(f_m2.x >> 16), float(f_m2.y >> 16));
		vec3 sum = vec3(0.0);
		for (int j = -3; j <= 3; j++)
			for (int i = -3; i <= 3; i++)
			{
				vec2 o = vec2(float(i), float(j)) / 3.0;
				if (dot(o, o) > 1.0) continue;
				vec2 p = c + o * r;
				n += 1.0;
				if (any(lessThan(p, lo)) || any(greaterThanEqual(p, hi))) continue;
				uint t = texel(fmt, base, uint(p.y), uint(p.x), width);
				if (t != trans) { cover += 1.0; sum += pal(t); }
			}
		if (cover <= 0.0) discard;
		col = sum / cover;
		cover /= n;
		o_color = vec4(col * min(sa, 1.0) * cover, 1.0);
		o_dst = vec4(vec3(1.0 - (1.0 - min(da, 1.0)) * cover), 0.0);
		return;
	}
	if ((flags & 1u) != 0u)
		col = vec3(float((f_m0.w >> 16) & 255u), float((f_m0.w >> 8) & 255u), float(f_m0.w & 255u)) / 255.0;
	else if (f_m2.x != 0u)
	{
		// a replacement picture over the texture's rows, filtered; its alpha where the original is transparent
		float tw = float(fmt == 0u ? width * 2u : width);
		vec2 uv = vec2(v_t.x / v_t.z / 256.0 / tw, (v_t.y / v_t.z / 256.0 - float(f_m2.y & 0xffffu)) / float(max(f_m2.y >> 16, 1u)));
		// its rectangle in the layers: layer + 1 (11 bits), log2 of its width and height (4 bits each), its place in
		// rectangles of that size (6 bits each; zeus2_texrepl.cpp)
		vec2 rs = vec2(float(1u << ((f_m2.x >> 11) & 15u)), float(1u << ((f_m2.x >> 15) & 15u)));
		vec2 ro = vec2(float((f_m2.x >> 19) & 63u), float((f_m2.x >> 25) & 63u)) * rs;
		float lsz = float(textureSize(u_repl, 0).x);
		vec2 tuv = (ro + clamp(uv * rs, vec2(0.5), rs - vec2(0.5))) / lsz;
		// the level of detail from the unclamped coordinates, at most that of the rectangle four texels across (a BC7
		// block: smaller, a block would hold two pictures)
		vec2 gx = dFdx(uv) * rs / lsz, gy = dFdy(uv) * rs / lsz;
		float lim = 0.25 * min(rs.x, rs.y) / lsz, m = max(length(gx), length(gy));
		if (m > lim) { gx *= lim / m; gy *= lim / m; }
		vec4 t = textureGrad(u_repl, vec3(tuv, float((f_m2.x & 0x7ffu) - 1u)), gx, gy);
		if (fmt == 3u)
		{
			o_color = vec4(t.rgb, 1.0);
			o_dst = vec4(0.0);
			return;
		}
		if (fmt == 2u)
		{
			if (t.a <= 0.0) discard;
			o_color = vec4(t.rgb * t.a, 1.0);
			o_dst = vec4(vec3(1.0 - t.a), 0.0);
			return;
		}
		if (t.a < 0.4) discard;
		col = min(t.rgb * clamp(v_l / v_t.z, 0.0, 4.0), vec3(1.0));
	}
	else if (fmt == 3u)
	{
		// direct colour: the texel as it is, written over (no blend)
		uint c = wshort(f_m0.x * 2u + (v0 / 2u) * (width * 2u) + ((u0 / 2u) << 2) + ((v0 & 1u) << 1) + (u0 & 1u));
		o_color = vec4(float((c >> 10) & 31u) * 8.0 / 255.0, float((c >> 5) & 31u) * 8.0 / 255.0, float(c & 31u) * 8.0 / 255.0, 1.0);
		o_dst = vec4(0.0);
		return;
	}
	else if (fmt == 2u)
	{
		// embedded alpha: filtered colour over the picture by the filtered alpha
		float a0 = float(alpha8(base, v0, u0, width)), a1 = float(alpha8(base, v0, u1, width));
		float a2 = float(alpha8(base, v1, u0, width)), a3 = float(alpha8(base, v1, u1, width));
		float a = floor(mix(mix(a0, a1, uf), mix(a2, a3, uf), vf));
		if (a <= 0.0) discard;
		col = mix(mix(pal(texel(fmt, base, v0, u0, width)), pal(texel(fmt, base, v0, u1, width)), uf),
		          mix(pal(texel(fmt, base, v1, u0, width)), pal(texel(fmt, base, v1, u1, width)), uf), vf);
		o_color = vec4(col * (a / 256.0), 1.0);
		o_dst = vec4(vec3((256.0 - a) / 256.0), 0.0);
		return;
	}
	else
	{
		uint t0 = texel(fmt, base, v0, u0, width), t1 = texel(fmt, base, v0, u1, width);
		uint t2 = texel(fmt, base, v1, u0, width), t3 = texel(fmt, base, v1, u1, width);
		// at a transparent edge: drawn when the texel under the sample is opaque or the opaque texels weigh 0.4, in their
		// colour (zeus2.cpp)
		vec4 w = vec4((1.0 - uf) * (1.0 - vf), uf * (1.0 - vf), (1.0 - uf) * vf, uf * vf);
		vec4 o = vec4(t0 != trans, t1 != trans, t2 != trans, t3 != trans);
		float cover = dot(w, o);
		if (t0 == trans && cover < 0.4) discard;
		w *= o / cover;
		col = pal(t0) * w.x + pal(t1) * w.y + pal(t2) * w.z + pal(t3) * w.w;
		col = min(col * clamp(v_l / v_t.z, 0.0, 4.0), vec3(1.0));
	}
	if (blend)
	{
		if (sa <= 0.0) discard;
		o_color = vec4(col * min(sa, 1.0), 1.0);
		o_dst = vec4(vec3(min(da, 1.0)), 0.0);
	}
	else
	{
		o_color = vec4(col, 1.0);
		o_dst = vec4(0.0);
	}
}
)GLSL";

} // namespace shader_src

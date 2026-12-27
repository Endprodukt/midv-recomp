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

// ---- the application's own triangles over the finished picture (the options menu; Vulkan) ------------------------
// Params.pa = window pixels to NDC: scale (x, y), offset (x, y). The corners as ImGui hands them over: place, texture
// place, colour.
static const char *const kMenuVert = R"GLSL(
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_col;
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;
layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_col;
void main()
{
	v_uv = a_uv;
	v_col = a_col;
	gl_Position = vec4(a_pos * u_par.pa.xy + u_par.pa.zw, 0.0, 1.0);
}
)GLSL";

static const char *const kMenuFrag = R"GLSL(
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_col;
layout(BIND(0)) uniform sampler2D u_tex;
layout(location = 0) out vec4 o_color;
void main()
{
	o_color = v_col * texture(u_tex, v_uv);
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

// ---- California Speed's Voodoo 1 (src/video/voodoo_gpu.cpp): MAME's rasterizer (src/video/voodoo/voodoo_render.cpp,
// voodoo_renderer::rasterizer and what it calls) for each pixel of the page. A triangle's values are planes over the
// screen from its vertex A, as MAME iterates them: at 1x the shader evaluates them at the same integer places, with the
// same integer arithmetic; above 1x at the places in between. The triangle (kVoodooTriWords) and its textures
// (kVoodooTexWords) are in storage buffers; the layouts are voodoo_gpu.cpp's (VoodooTri / VoodooTex). A blended
// triangle is blended here, as MAME's alpha_blend, with the page under it read from u_dst (OpenGL: the page itself behind a
// texture barrier; Vulkan: the page as an input attachment of the pass that draws to it) - the triangles of one draw do not overlap: the destination as the Voodoo's RGB565 frame buffer holds it, the dither subtraction, the blend
// in the Voodoo's steps, the result dithered to RGB565 again - per arcade pixel, at any scale (with the setting "no
// dithering": at 8 bits a channel throughout, word 62). Not done: dithering of
// what is drawn without the blend (it stays at 8 bits a channel), the stipple's rotation from each scanline's first pixel
// (by the column instead).
static const char *const kVoodooVert = R"GLSL(
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;   // pa.x: the page's width in arcade pixels
layout(std430, BIND(4)) readonly buffer VTri { uint d[]; } u_tri;
layout(location = 0) flat out uvec4 f_w[15];      // the triangle's words from the 7th on: the pixels take them from here, not from the buffer
void main()
{
	uint t = uint(VID) / 3u, c = uint(VID) - t * 3u;
	float x = uintBitsToFloat(u_tri.d[t * 64u + c * 2u]), y = uintBitsToFloat(u_tri.d[t * 64u + c * 2u + 1u]);
	for (uint i = 0u; i < 15u; i++)
	{
		uint a = t * 64u + 6u + i * 4u;
		f_w[i] = uvec4(u_tri.d[a], u_tri.d[a + 1u], i < 14u ? uvec2(u_tri.d[a + 2u], u_tri.d[a + 3u]) : uvec2(0u));
	}
	// (row 0 of the page at -1: the first row of the image in OpenGL's and in Vulkan's framebuffer alike). The depth:
	// the triangle's floor (word 54's high half, VoodooGpu::triangle), which lets the card drop hidden pixels early
	float zf = float(u_tri.d[t * 64u + 54u] >> 16) / 65536.0;
#ifndef VULKAN
	zf = zf * 2.0 - 1.0;
#endif
	gl_Position = vec4(x / u_par.pa.x * 2.0 - 1.0, y / 512.0 * 2.0 - 1.0, zf, 1.0);
}
)GLSL";

static const char *const kVoodooFrag = R"GLSL(
layout(location = 0) flat in uvec4 f_w[15];
layout(BIND(0)) uniform usampler2D u_texram;      // the TMUs' memory, 1024 words a row: TMU 0 rows 0-1023, TMU 1 from 1024
layout(BIND(1)) uniform sampler2D u_lut;          // texel lookups and fog tables, a row each (voodoo_lut)
layout(BIND(2)) uniform sampler2DArray u_repl;    // replacement pictures, a layer each (voodoo_texrepl.h), in four
layout(BIND(7)) uniform sampler2DArray u_repl1;   // arrays: a card takes 2048 layers in one
layout(BIND(8)) uniform sampler2DArray u_repl2;
layout(BIND(9)) uniform sampler2DArray u_repl3;
// pa: the page's width in arcade pixels, 512, the scale, the margin; pb: 1 above 1x (the bilinear filter's full fractions),
// the LOD's shift for the scale (256 * log2 of it)
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;
layout(std430, BIND(5)) readonly buffer VTex { uint d[]; } u_tex;
#ifdef VULKAN
layout(input_attachment_index = 0, BIND(6)) uniform subpassInput u_dst;   // the page itself, the attachment drawn to
#define DST_TEXEL() subpassLoad(u_dst)
#else
layout(BIND(6)) uniform sampler2D u_dst;          // the page under a blended draw (the same pixels)
#define DST_TEXEL() texelFetch(u_dst, ivec2(gl_FragCoord.xy), 0)
#endif
layout(location = 0, index = 0) out vec4 o_color;
layout(location = 0, index = 1) out vec4 o_prefog;   // (the colour before fog; not used by the blend, which is done here)
layout(depth_greater) out float gl_FragDepth;        // (never nearer than the triangle's floor: the vertex shader's depth)

// The triangle's state as constants (GpuVoodooState): a shader made for one state has none of the others' work in it -
// everything below that asks for a mode's bit is decided when the card's program is made. SP_ON 0: the shader for all
// states, which reads them from the triangle. Vulkan sets the constants with the pipeline (vk_backend.cpp,
// voodoo_state_pipeline). OpenGL has the shader for all states only: made ready by GL_KHR_parallel_shader_compile or not,
// NVIDIA's driver finished each program at its first draw, 100 ms and more in the middle of a race (27 December 2026).
#ifdef VULKAN
layout(constant_id = 0) const uint SP_ON = 0u;
layout(constant_id = 1) const uint SP_FBZCP = 0u;
layout(constant_id = 2) const uint SP_FBZMODE = 0u;
layout(constant_id = 3) const uint SP_ALPHA = 0u;
layout(constant_id = 4) const uint SP_FOG = 0u;
layout(constant_id = 5) const uint SP_FLAGS = 0u;
layout(constant_id = 6) const uint SP_TEX0 = 0u;
layout(constant_id = 7) const uint SP_TEX1 = 0u;
#else
#define SP_ON 0u
#define SP_FBZCP 0u
#define SP_FBZMODE 0u
#define SP_ALPHA 0u
#define SP_FOG 0u
#define SP_FLAGS 0u
#define SP_TEX0 0u
#define SP_TEX1 0u
#endif

// (a word of the triangle; macros, so that the index stays a constant)
#define T(i) (f_w[((i) - 6u) >> 2][((i) - 6u) & 3u])
#define TI(i) int(T(i))
#define TF(i) uintBitsToFloat(T(i))
uint X(uint k, uint i) { return u_tex.d[k * 24u + i]; }
uint bits(uint v, uint at, uint n) { return (v >> at) & ((1u << n) - 1u); }
bool bit(uint v, uint at) { return ((v >> at) & 1u) != 0u; }
// word 62 bit 0: smooth colours (the setting "no dithering", VoodooGpu::set_smooth): no RGB565 and no dither in the
// blend, the LOD's dither replaced by its mean
bool no_dither() { return bit(SP_ON != 0u ? SP_FLAGS : T(62u), 0u); }
bool is_rect() { return bit(SP_ON != 0u ? SP_FLAGS : T(62u), 1u); }
int toint(float v) { return int(clamp(v, -2147483520.0, 2147483520.0)); }

// The 4x4 and the 2x2 dither matrix, i = y & 3, x & 3: 0 8 2 10, 12 4 14 6, 3 11 1 9, 15 7 13 5 and 8 10 8 10, 11 9 11 9
// twice; four bits a value. (No constant arrays in this shader: Intel's compiler lays an indexed one out in memory again for
// every pixel - kLog2's 128 values were half of a race picture's time on an Intel UHD 770.)
int dither4(int i) { return int(((i < 8 ? 0x6e4ca280u : 0x5d7f91b3u) >> uint((i & 7) * 4)) & 15u); }
int dither2(int i) { return int(((i < 8 ? 0x9b9ba8a8u : 0x9b9ba8a8u) >> uint((i & 7) * 4)) & 15u); }

)GLSL" R"GLSL(
// what the Voodoo's frame buffer keeps of a colour: RGB565, dithered (dither_helper: the hardware's rounding with the 4x4
// or the 2x2 matrix) or cut, read back as 8 bits (pal5bit / pal6bit)
ivec3 rgb565(ivec3 c, uint fbzmode, ivec2 xy)
{
	ivec3 q;
	if (bit(fbzmode, 8u))
	{
		int i = ((xy.y & 3) << 2) | (xy.x & 3), d = bit(fbzmode, 11u) ? dither2(i) : dither4(i);
		q.rb = ((c.rb << 1) - (c.rb >> 4) + (c.rb >> 7) + d) >> 4;
		q.g = ((c.g << 2) - (c.g >> 4) + (c.g >> 6) + d) >> 4;
	}
	else q = ivec3(c.r >> 3, c.g >> 2, c.b >> 3);
	return ivec3((q.r << 3) | (q.r >> 2), (q.g << 2) | (q.g >> 4), (q.b << 3) | (q.b >> 2));
}

// the page's colour as RGB565 (the nearest: what a blended layer wrote comes back as it is; what is drawn without the blend
// is kept at 8 bits a channel)
ivec3 rgb565_near(ivec3 c)
{
	ivec3 q = ivec3((c.r * 31 + 127) / 255, (c.g * 63 + 127) / 255, (c.b * 31 + 127) / 255);
	return ivec3((q.r << 3) | (q.r >> 2), (q.g << 2) | (q.g >> 4), (q.b << 3) | (q.b >> 2));
}

// alpha_blend's factors: f the alphaMode code, s / d the source and destination (rgb, a), pf the colour before fog
ivec3 blend_factor(uint f, bool src, ivec4 s, ivec4 d, ivec4 pf)
{
	if (f == 1u) return ivec3(s.a + 1);
	if (f == 2u) return (src ? d.rgb : s.rgb) + 1;
	if (f == 3u) return ivec3(d.a + 1);
	if (f == 4u) return ivec3(256);
	if (f == 5u) return ivec3(256 - s.a);
	if (f == 6u) return 256 - (src ? d.rgb : s.rgb);
	if (f == 7u) return ivec3(256 - d.a);
	if (f == 15u) return src ? ivec3(min(s.a, 256 - d.a) + 1) : pf.rgb + 1;
	return ivec3(0);
}

// fast_log2: log2 in 1/256 steps, the fraction from the mantissa's top 7 bits - MAME's table of 128 values is
// floor(256 * log2(1 + i / 128)), every one of them; the nearest any of them comes to the next whole number is 0.0016
// from above and 0.0045 from below, the card's log2 is good to 0.0002 here
int fast_log2(float v)
{
	if (v < 0.0) return 0;
	if (v == 0.0) return -1023 * 256;
	uint b = floatBitsToUint(v);
	return ((int((b >> 23) & 255u) - 127) << 8) | int(floor(256.0 * log2(1.0 + float((b >> 16) & 127u) / 128.0) + 0.0015));
}

// a plane of the triangle (start, d/dx, d/dy at words s, s + 4, s + 8 for the colours, s, s + 1, s + 2 for z): MAME's
// integer sum at the integer place, and what lies between places
int plane(int v, int dx, int dy, ivec2 ip, vec2 fp)
{
	return v + ip.x * dx + ip.y * dy + int(floor(fp.x * float(dx) + fp.y * float(dy)));
}

// compute_wfloat: the 16.32 W (here as a number) as the Voodoo's 4.12 floating point depth
int wfloat(float w)
{
	if (w < 0.0 || w >= 65536.0) return 0;
	if (w < 1.0) return 0xffff;
	int ex;
	float m = frexp(w, ex);
	return (((16 - ex) << 12) | (int(m * 8192.0) ^ 0x1fff)) + 1;
}

int clamped_z(int iterz, uint fbzcp)
{
	if (bit(fbzcp, 28u)) return clamp(iterz >> 12, 0, 0xffff);
	uint r = uint(iterz) >> 12;
	return r == 0xfffffu ? 0 : r == 0x10000u ? 0xffff : int(r & 0xffffu);
}

int clamped_w(float w, uint fbzcp)
{
	int r = int(floor(clamp(w, -32768.0, 32767.0)));
	if (bit(fbzcp, 28u)) return clamp(r, 0, 0xff);
	r &= 0xffff;
	return r == 0xffff ? 0 : r == 0x100 ? 0xff : (r & 0xff);
}

// clamped_argb for one channel: bits 12-23 of the 12.12 value
int clamped_c(int v, uint fbzcp)
{
	int r = int((uint(v) << 8) >> 20);
	if (bit(fbzcp, 28u)) return min(r, 255);
	return r == 0xfff ? 0 : r == 0x100 ? 0xff : (r & 0xff);
}

// the TMUs' memory and the lookups
uint ram8(uint tmu, uint a)
{
	uint w = a >> 2;
	return (texelFetch(u_texram, ivec2(int(w & 1023u), int((w >> 10) + tmu * 1024u)), 0).r >> ((a & 3u) * 8u)) & 255u;
}
uint ram16(uint tmu, uint a)
{
	uint w = a >> 2;
	return (texelFetch(u_texram, ivec2(int(w & 1023u), int((w >> 10) + tmu * 1024u)), 0).r >> ((a & 2u) * 8u)) & 0xffffu;
}
ivec4 lut(uint row, uint i) { return ivec4(round(texelFetch(u_lut, ivec2(int(i), int(row)), 0) * 255.0)); }
int e4(uint v) { return int((v << 4) | v); }
int e5(uint v) { return int((v << 3) | (v >> 2)); }
int e6(uint v) { return int((v << 2) | (v >> 4)); }

// lookup_single_texel: the texel at s, t (t already times the row's width) as (r, g, b, a)
ivec4 texel_at(uint k, uint fmt, uint texbase, int s, int t)
{
	uint tmu = X(k, 6u), mask = X(k, 5u), row = X(k, 7u);
	if (fmt < 8u) return lut(row, ram8(tmu, (texbase + uint(t + s)) & mask));
	uint v = ram16(tmu, (texbase + 2u * uint(t + s)) & mask);
	if (fmt == 10u) return ivec4(e5(v >> 11), e6((v >> 5) & 63u), e5(v & 31u), 255);
	if (fmt == 11u) return ivec4(e5((v >> 10) & 31u), e5((v >> 5) & 31u), e5(v & 31u), (v & 0x8000u) != 0u ? 255 : 0);
	if (fmt == 12u) return ivec4(e4((v >> 8) & 15u), e4((v >> 4) & 15u), e4(v & 15u), e4(v >> 12));
	return ivec4(lut(row, v & 255u).rgb, int(v >> 8));
}

// rasterizer_texture::fetch_texel. lod: the triangle's LOD base in, the LOD used out. orig: the texture's own texel where
// a replacement picture is drawn (for the chroma key). keep: the picture kept inside its texture (bit 0 s, bit 1 t), in the
// repeat rep (s low, t high)
)GLSL" R"GLSL(
ivec4 fetch_texel(uint k, uint mode, uint repl, float iters, float itert, float iterw, inout int lod, ivec2 xy, uint keep, uint rep, out ivec4 orig)
{
	uint fmt = bits(mode, 8u, 4u), lm = X(k, 4u);
	int lodmin = int(X(k, 1u)), lodmax = int(X(k, 2u)), lodbias = int(X(k, 3u));
	uint lodmask = lm & 0x1ffu;
	int wmask = int(bits(lm, 16u, 8u)), hmask = int(bits(lm, 24u, 8u));
	int s, t;
	if (bit(mode, 0u))
	{
		float r = 256.0 / iterw;
		s = toint(iters * r);
		t = toint(itert * r);
		lod -= fast_log2(iterw);
	}
	else
	{
		s = toint(iters * 256.0);
		t = toint(itert * 256.0);
	}
	if (bit(mode, 3u) && iterw < 0.0) s = t = 0;
	if (bit(keep, 0u)) { s -= bitfieldExtract(int(rep), 0, 16) * ((wmask + 1) << 8); mode |= 0x40u; }
	if (bit(keep, 1u)) { t -= bitfieldExtract(int(rep), 16, 16) * ((hmask + 1) << 8); mode |= 0x80u; }
	// a replacement picture: over the whole texture, filtered with its own levels
	vec4 rc = vec4(0.0);
	if (repl != 0u)
	{
		vec2 uv = vec2(float(s), float(t)) / 256.0 / vec2(float(wmask + 1), float(hmask + 1));
		vec2 gx = dFdx(uv), gy = dFdy(uv);
		vec2 wuv = vec2(bit(mode, 6u) ? clamp(uv.x, 0.0, 1.0) : fract(uv.x), bit(mode, 7u) ? clamp(uv.y, 0.0, 1.0) : fract(uv.y));
		// (the word: layer + 1, 12 bits; the array, 2 bits; bit 31: a texture without transparency - so is its picture)
		vec3 at = vec3(wuv, float((repl & 0xfffu) - 1u));
		uint set = bits(repl, 12u, 2u);
		rc = set == 0u ? textureGrad(u_repl, at, gx, gy) : set == 1u ? textureGrad(u_repl1, at, gx, gy) :
		     set == 2u ? textureGrad(u_repl2, at, gx, gy) : textureGrad(u_repl3, at, gx, gy);
		if (bit(repl, 31u)) rc.a = 1.0;
	}
	lod += lodbias;
	if (bit(mode, 4u)) lod += no_dither() ? 120 : dither4(((xy.y & 3) << 2) | (xy.x & 3)) << 4;   // (120: the dither's mean)
	lod = min(max(lod, lodmin), lodmax);
	int ilod = lod >> 8;
	ilod += int((~lodmask >> uint(ilod)) & 1u);
	ilod = min(ilod, (lodmask & 0x100u) != 0u ? 8 : 7);
	uint texbase = X(k, 11u + uint(ilod));
	int smax = wmask >> ilod, tmax = hmask >> ilod;
	ivec4 res;
	if ((lod == lodmin && !bit(mode, 2u)) || (lod != lodmin && !bit(mode, 1u)))
	{
		s >>= ilod + 8;
		t >>= ilod + 8;
		if (bit(mode, 6u)) s = clamp(s, 0, smax);
		if (bit(mode, 7u)) t = clamp(t, 0, tmax);
		s &= smax;
		t &= tmax;
		res = texel_at(k, fmt, texbase, s, t * (smax + 1));
	}
	else
	{
		s = (s >> ilod) - 0x80;
		t = (t >> ilod) - 0x80;
		int bm = u_par.pb.x > 0.0 ? 255 : int(X(k, 21u));   // (the Voodoo's fractions at 1x, all 8 bits above)
		int sf = s & bm, tf = t & bm;
		s >>= 8;
		t >>= 8;
		int s1 = s + 1, t1 = t + 1;
		if (bit(mode, 6u)) { if (s < 0) s = s1 = 0; else if (s >= smax) s = s1 = smax; }
		s &= smax; s1 &= smax;
		if (bit(mode, 7u)) { if (t < 0) t = t1 = 0; else if (t >= tmax) t = t1 = tmax; }
		t &= tmax; t1 &= tmax;
		t *= smax + 1; t1 *= smax + 1;
		ivec4 c00 = texel_at(k, fmt, texbase, s, t), c01 = texel_at(k, fmt, texbase, s1, t);
		ivec4 c10 = texel_at(k, fmt, texbase, s, t1), c11 = texel_at(k, fmt, texbase, s1, t1);
		ivec4 top = c00 * (256 - sf) + c01 * sf, bot = c10 * (256 - sf) + c11 * sf;
		res = (top * (256 - tf) + bot * tf) >> 16;
	}
	orig = res;
	return repl != 0u ? ivec4(round(rc * 255.0)) : res;
}

// rasterizer_texture::combine_texture: c_local the TMU's texel, c_other what the TMU before it gave
ivec4 combine_texture(uint k, uint mode, ivec4 cl, ivec4 co, int lod)
{
	ivec4 b = ivec4(bit(mode, 12u) ? ivec3(0) : co.rgb, bit(mode, 21u) ? 0 : co.a);
	if (bit(mode, 13u)) b.rgb -= cl.rgb;
	if (bit(mode, 22u)) b.a -= cl.a;
	int detail = 0;
	int dbias = int(X(k, 9u)), dmax = int(X(k, 8u)), dscale = int(X(k, 10u));
	if (dbias > lod) detail = min(((((dbias - lod) << dscale) >> 8) & 255), dmax);
	ivec4 f;
	uint m = bits(mode, 14u, 3u);
	f.rgb = m == 1u ? cl.rgb : m == 2u ? ivec3(co.a) : m == 3u ? ivec3(cl.a) : m == 4u ? ivec3(detail) : m == 5u ? ivec3(lod & 255) : ivec3(0);
	m = bits(mode, 23u, 3u);
	f.a = m == 1u || m == 3u ? cl.a : m == 2u ? co.a : m == 4u ? detail : m == 5u ? (lod & 255) : 0;
	if (!bit(mode, 17u)) f.rgb ^= ivec3(255);
	if (!bit(mode, 26u)) f.a ^= 255;
	f += ivec4(1);
	ivec4 add = ivec4(0);
	m = bits(mode, 18u, 2u);
	if (m == 1u) add.rgb = cl.rgb;
	else if (m == 2u) add.rgb = ivec3(cl.a);
	if (bits(mode, 27u, 2u) != 0u) add.a = cl.a;
	ivec4 r = clamp(((b * f) >> 8) + add, ivec4(0), ivec4(255));
	if (bit(mode, 20u)) r.rgb ^= ivec3(255);
	if (bit(mode, 29u)) r.a ^= 255;
	return r;
}

// chroma_key_test: true = the pixel is drawn
bool chroma_pass(ivec3 c, uint key, uint range)
{
	ivec3 k = ivec3(bits(key, 16u, 8u), bits(key, 8u, 8u), bits(key, 0u, 8u));
	if (!bit(range, 28u)) return c != k;
	ivec3 hi = ivec3(bits(range, 16u, 8u), bits(range, 8u, 8u), bits(range, 0u, 8u));
	int res = 0;
	res |= int(c.b >= k.b && c.b <= hi.b) ^ int(bit(range, 24u)); res <<= 1;
	res |= int(c.g >= k.g && c.g <= hi.g); res ^= int(bit(range, 25u)); res <<= 1;
	res |= int(c.r >= k.r && c.r <= hi.r); res ^= int(bit(range, 26u));
	return bit(range, 27u) ? res == 0 : res != 7;
}

bool compare(int func, int a, int b)
{
	return func == 1 ? a < b : func == 2 ? a == b : func == 3 ? a <= b : func == 4 ? a > b : func == 5 ? a != b : func == 6 ? a >= b : func == 7;
}

ivec4 argb(uint c) { return ivec4(bits(c, 16u, 8u), bits(c, 8u, 8u), bits(c, 0u, 8u), bits(c, 24u, 8u)); }

void main()
{
	float sc = u_par.pa.z;
	bool sp = SP_ON != 0u;
	uint fbzcp = sp ? SP_FBZCP : T(55u), fbzmode = sp ? SP_FBZMODE : T(56u), alphamode = sp ? SP_ALPHA : T(57u), fogmode = sp ? SP_FOG : T(58u);
	// the fade at the end of the draw distance (word 62 bits 22-26: the part that is missing): fewer of the triangle's
	// pixels, in the V-Unit shader's pattern and with its rule for the arcade's own resolution. The pixels that are there
	// are drawn as always, with their depth: nothing has to be sorted for it.
	uint gone = sp && !bit(SP_FLAGS, 3u) ? 0u : bits(T(62u), 22u, 5u);
	if (gone != 0u)
	{
		ivec2 bp = ivec2(gl_FragCoord.xy) & 3;
		float th = sc > 1.0 ? (float(dither4(bp.y * 4 + bp.x)) + 0.5) / 16.0 : 0.5;
		if (1.0 - float(gone) / 31.0 <= th) discard;
	}
	// the place: arcade pixels of the page; the Voodoo's y (fbzMode's y origin: counted up from the origin's row). The
	// Voodoo takes a pixel's values half a pixel before the centre its coverage is tested at, and the game's values are
	// made for that: half an arcade pixel, at any scale - the corners then have the texture coordinates of the model.
	// (Half a pixel of the page above 1x put the world's textures 3/8 of an arcade pixel off at 4x: on a distant car's
	// shadow, an arcade pixel high, that is 30 texels, into the red and green digits beside it in the texture.)
	// A rectangle of the 2D pictures (word 62 bit 1): half a pixel of the page, the same rule on the finer grid. (Half an
	// arcade pixel there took the first pixels inside a rectangle up to a texel before its picture's edge: a repeating
	// texture showed its other edge - the lines along the tiles of California Speed's map.)
	float before = is_rect() ? 0.5 / sc : 0.5;
	vec2 pc = gl_FragCoord.xy / sc - before;
	// (with the y origin at the bottom the Voodoo's rows count the other way: its "before" is the page's "after"; at 1x
	//  both are the row's number)
	float yv = bit(fbzmode, 17u) ? float(TI(59u)) + 1.0 - gl_FragCoord.y / sc - before : pc.y;
	// a rectangle: the place inside the pixels the Voodoo covers with it (word 62 bit 1, VoodooGpu: no change at 1x)
	if (is_rect())
	{
		uint cf = T(62u), cxw = T(63u);
		pc.x = clamp(pc.x, float(cxw & 0xffffu), float(cxw >> 16) - 1.0);
		yv = clamp(yv, float(bits(cf, 2u, 10u)), float(bits(cf, 12u, 10u)) - 1.0);
	}
	vec2 rel = vec2(pc.x - float(TI(6u)), yv - float(TI(7u)));
	ivec2 ip = ivec2(floor(rel));
	vec2 fp = rel - vec2(ip);
	ivec2 xy = ivec2(floor(gl_FragCoord.xy / sc)) - ivec2(int(u_par.pa.w), 0);   // (the arcade pixel the dither looks at)
	// the stipple (fbzMode bit 2, MAME's stipple_test): a pixel whose bit of the register is clear is not drawn - the
	// screen door of the game's dust and tyre trails. Pattern mode (bit 12): bit (y & 3) * 8 + (~x & 7) of the screen's
	// place. Rotating mode: the register turns a bit for each pixel of a scanline from its first; here by the column.
	if (bit(fbzmode, 2u))
	{
		int sx = xy.x, sy = bit(fbzmode, 17u) ? TI(59u) - xy.y : xy.y;
		uint idx = bit(fbzmode, 12u) ? uint(((sy & 3) << 3) | (~sx & 7)) : uint(sx & 31);
		if (!bit(T(61u), idx)) discard;
	}

	// depth
	float w = TF(23u) + rel.x * TF(24u) + rel.y * TF(25u);
	int wf = wfloat(w);
	int iterz = plane(TI(20u), TI(21u), TI(22u), ip, fp);
	int depth = bit(fbzmode, 3u) ? wf : clamped_z(iterz, fbzcp);
	if (bit(fbzmode, 16u)) depth = clamp(depth + bitfieldExtract(int(T(53u)), 0, 16), 0, 0xffff);
	gl_FragDepth = max(float(depth) / 65536.0, gl_FragCoord.z);

	// the texture pipeline: TMU 1, then TMU 0 with TMU 1's texel as its c_other
	ivec4 texel = ivec4(0), orig = ivec4(0);
	int lodshift = int(u_par.pb.y);
	uint keep = sc > 1.0 && !is_rect() && !(sp && !bit(SP_FLAGS, 2u)) ? bits(T(62u), 2u, 2u) : 0u;   // (VoodooGpu: a cut-out picture past its texture's edge)
	for (int i = 1; i >= 0; i--)
	{
		// (the constant: the texture's mode, bit 31 that there is one, bit 30 that a replacement picture is drawn)
		uint st = i == 0 ? SP_TEX0 : SP_TEX1;
		if (sp && !bit(st, 31u)) continue;
		uint k = i == 0 ? T(46u) : T(47u);
		if (!sp && k == 0u) continue;
		k -= 1u;
		uint mode = sp ? st & 0x3fffffffu : X(k, 0u), repl = sp && !bit(st, 30u) ? 0u : X(k, 20u);
		vec3 a = i == 0 ? vec3(TF(26u), TF(27u), TF(28u)) : vec3(TF(35u), TF(36u), TF(37u));
		vec3 ax = i == 0 ? vec3(TF(29u), TF(30u), TF(31u)) : vec3(TF(38u), TF(39u), TF(40u));
		vec3 ay = i == 0 ? vec3(TF(32u), TF(33u), TF(34u)) : vec3(TF(41u), TF(42u), TF(43u));
		float s = a.x + rel.x * ax.x + rel.y * ay.x;
		float t = a.y + rel.x * ax.y + rel.y * ay.y;
		float tw = a.z + rel.x * ax.z + rel.y * ay.z;
		int lod = (i == 0 ? TI(44u) : TI(45u)) - lodshift;
		ivec4 o;
		ivec4 c = fetch_texel(k, mode, repl, s, t, tw, lod, xy, i == 0 ? keep : 0u, T(63u), o);
		orig = combine_texture(k, mode, o, orig, lod);
		texel = combine_texture(k, mode, c, texel, lod);
	}

	// the colour combine unit (combine_color)
	ivec4 it = ivec4(clamped_c(plane(TI(8u), TI(12u), TI(16u), ip, fp), fbzcp), clamped_c(plane(TI(9u), TI(13u), TI(17u), ip, fp), fbzcp),
	                 clamped_c(plane(TI(10u), TI(14u), TI(18u), ip, fp), fbzcp), clamped_c(plane(TI(11u), TI(15u), TI(19u), ip, fp), fbzcp));
	ivec4 c0 = argb(T(48u)), c1 = argb(T(49u));
	uint sel = bits(fbzcp, 0u, 2u);
	ivec4 co = ivec4(sel == 0u ? it.rgb : sel == 1u ? texel.rgb : sel == 2u ? c1.rgb : ivec3(0), 0);
	if (bit(fbzmode, 1u) && !chroma_pass(sel == 1u ? orig.rgb : co.rgb, T(50u), T(51u))) discard;
	sel = bits(fbzcp, 2u, 2u);
	co.a = sel == 0u ? it.a : sel == 1u ? texel.a : sel == 2u ? c1.a : 0;
	if (bit(fbzmode, 13u) && (co.a & 1) == 0) discard;
	ivec4 cl;
	if (!bit(fbzcp, 7u)) cl.rgb = bit(fbzcp, 4u) ? c0.rgb : it.rgb;
	else cl.rgb = (texel.a & 0x80) == 0 ? it.rgb : c0.rgb;
	sel = bits(fbzcp, 5u, 2u);
	cl.a = sel == 0u ? it.a : sel == 1u ? c0.a : sel == 2u ? ((clamped_z(iterz, fbzcp) >> 8) & 255) : clamped_w(w, fbzcp);
	ivec4 b = ivec4(bit(fbzcp, 8u) ? ivec3(0) : co.rgb, bit(fbzcp, 17u) ? 0 : co.a);
	if (bit(fbzcp, 9u)) b.rgb -= cl.rgb;
	if (bit(fbzcp, 18u)) b.a -= cl.a;
	ivec4 f;
	sel = bits(fbzcp, 10u, 3u);
	f.rgb = sel == 1u ? cl.rgb : sel == 2u ? ivec3(co.a) : sel == 3u ? ivec3(cl.a) : sel == 4u ? ivec3(texel.a) : sel == 5u ? texel.rgb : ivec3(0);
	sel = bits(fbzcp, 19u, 3u);
	f.a = sel == 1u || sel == 3u ? cl.a : sel == 2u ? co.a : sel == 4u ? texel.a : 0;
	if (!bit(fbzcp, 13u)) f.rgb ^= ivec3(255);
	if (!bit(fbzcp, 22u)) f.a ^= 255;
	ivec4 add = ivec4(0);
	sel = bits(fbzcp, 14u, 2u);
	if (sel == 1u) add.rgb = cl.rgb;
	else if (sel == 2u) add.rgb = ivec3(cl.a);
	if (bits(fbzcp, 23u, 2u) != 0u) add.a = cl.a;
	ivec4 color = clamp(((b * (f + ivec4(1))) >> 8) + add, ivec4(0), ivec4(255));
	if (bit(fbzcp, 25u)) color.a ^= 255;
	if (bit(fbzcp, 16u)) color.rgb ^= ivec3(255);

	// the alpha test
	if (bit(alphamode, 0u) && !compare(int(bits(alphamode, 1u, 3u)), color.a, int(T(54u) & 255u))) discard;

	// fog (apply_fogging)
	ivec4 prefog = color;
	if (bit(fogmode, 0u))
	{
		ivec3 fc = argb(T(52u)).rgb;
		if (bit(fogmode, 5u))
		{
			if (!bit(fogmode, 2u)) fc = clamp(fc + color.rgb, ivec3(0), ivec3(255));
		}
		else
		{
			int fb = 0;
			if (bit(fogmode, 1u)) fc = ivec3(0);
			if (!bit(fogmode, 2u)) fc -= color.rgb;
			uint z = bits(fogmode, 3u, 2u);
			if (z == 0u)
			{
				int fd = wf;
				if (bit(fbzmode, 16u)) fd = clamp(fd + bitfieldExtract(int(T(53u)), 0, 16), 0, 0xffff);
				ivec4 e = lut(T(60u), uint(fd >> 10));   // (b: the blend, g: the delta)
				int delta = e.g, dv = (delta & 0xff) * ((fd >> 2) & 0xff);
				if (bit(fogmode, 7u) && (delta & 2) != 0) dv = -dv;
				dv >>= 6;
				dv >>= 4;
				fb = e.b + dv;
			}
			else if (z == 1u) fb = plane(TI(11u), TI(15u), TI(19u), ip, fp) << 8;
			else if (z == 2u) fb = clamped_z(iterz, fbzcp) >> 8;
			else fb = clamped_w(w, fbzcp);
			fb = bitfieldExtract(fb + 1, 0, 16);
			fc = clamp((fc * fb) >> 8, ivec3(0), ivec3(255));
			if (!bit(fogmode, 2u)) fc = clamp(fc + color.rgb, ivec3(0), ivec3(255));
		}
		color.rgb = fc;
	}
	// (word 62 bit 28: the card blends this triangle, VoodooGpu::triangle - the colour times alpha + 1 and, as the output's
	// alpha, the page's share 256 - alpha; half a step less, for the Voodoo cuts off what the card rounds)
	if (bit(sp ? SP_FLAGS : T(62u), 28u))
	{
		o_color = vec4((vec3(color.rgb * (color.a + 1)) - 127.5) / 65280.0, float(256 - color.a) / 256.0);
		o_prefog = vec4(prefog) / 255.0;
		return;
	}
	if (bit(alphamode, 4u))
	{
		// alpha_blend: the destination as the frame buffer holds it, with the dither subtraction
		// (word 62 bit 27: the triangle's alpha is 255 all over, and nothing of the page is left under it - it is not read,
		// a triangle under this one may be of the same draw: VoodooGpu::solid)
		ivec4 dst = bit(sp ? SP_FLAGS : T(62u), 27u) ? ivec4(0) : ivec4(round(DST_TEXEL() * 255.0));
		if (!no_dither()) dst.rgb = rgb565_near(dst.rgb);
		if (!bit(fbzmode, 18u)) dst.a = 255;
		if (bit(fbzmode, 19u) && bit(fbzmode, 8u) && !no_dither())
		{
			int i = ((xy.y & 3) << 2) | (xy.x & 3), ds = (15 - (bit(fbzmode, 11u) ? dither2(i) : dither4(i))) >> 1;
			dst.rgb += ivec3(ds, ds >> 1, ds);
		}
		ivec3 ss = blend_factor(bits(alphamode, 8u, 4u), true, color, dst, prefog);
		ivec3 ds3 = blend_factor(bits(alphamode, 12u, 4u), false, color, dst, prefog);
		int sa = bits(alphamode, 16u, 4u) == 4u ? 256 : 0, da = bits(alphamode, 20u, 4u) == 4u ? 256 : 0;
		color = clamp((ivec4(color.rgb * ss, color.a * sa) + ivec4(dst.rgb * ds3, dst.a * da)) >> 8, ivec4(0), ivec4(255));
		// written to the RGB565 frame buffer
		if (!no_dither()) color.rgb = rgb565(color.rgb, fbzmode, xy);
	}
	o_color = vec4(color) / 255.0;
	// (without alpha planes the page keeps no alpha: none of the page is left under it where the card blends the draw)
	if (!bit(fbzmode, 10u) || !bit(fbzmode, 18u)) o_color.a = 0.0;
	o_prefog = vec4(prefog) / 255.0;
}
)GLSL";

// the page the monitor shows into the picture presented, through the Voodoo's gamma table (voodoo_latch)
static const char *const kVoodooLatchFrag = R"GLSL(
layout(location = 0) in vec2 v_uv;
layout(BIND(0)) uniform sampler2D u_page;
layout(BIND(1)) uniform sampler2D u_lut;
layout(std140, BIND(3)) uniform Params { vec4 pa; vec4 pb; vec4 pc; } u_par;   // pc.x: the table's lookup row; pc.y, pc.z: black left of / from (pixels)
layout(location = 0) out vec4 o_color;
void main()
{
	if (gl_FragCoord.x < u_par.pc.y || gl_FragCoord.x >= u_par.pc.z) { o_color = vec4(0.0, 0.0, 0.0, 1.0); return; }
	ivec3 c = ivec3(round(texelFetch(u_page, ivec2(gl_FragCoord.xy), 0).rgb * 255.0));
	int row = int(u_par.pc.x);
	o_color = vec4(texelFetch(u_lut, ivec2(c.r, row), 0).r, texelFetch(u_lut, ivec2(c.g, row), 0).g, texelFetch(u_lut, ivec2(c.b, row), 0).b, 1.0);
}
)GLSL";

// the pixels the CPU wrote into the Voodoo's frame buffer, over a page (voodoo_blit)
static const char *const kVoodooBlitFrag = R"GLSL(
layout(location = 0) in vec2 v_uv;
layout(BIND(0)) uniform sampler2D u_pix;   // 512 x 512; alpha 0: no pixel there
layout(location = 0) out vec4 o_color;
void main()
{
	vec4 c = texelFetch(u_pix, ivec2(floor(v_uv * 512.0)), 0);
	if (c.a < 0.5) discard;
	o_color = vec4(c.rgb, 1.0);
}
)GLSL";

} // namespace shader_src

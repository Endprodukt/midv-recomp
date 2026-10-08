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
	float xl, xr; vec2 tl, tr;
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
		bool hit = scan(P, T, clamp(vp.y, ymin, ymax - 1e-3), false, xl, xr, tl, tr) && vp.x >= xl - 0.5 && vp.x < xr + 0.5;
		if (!hit)
		{
			// The border above only grows the first and last row and the ends of every row. A slanted, nearly horizontal edge
			// (the thin strips a distant road is made of: one pixel high, a hundred wide) gets nothing from that: half a pixel
			// sideways is a hundredth of a pixel in height, and between two such strips a hairline of the background shows
			// (blue lines across the road in Cruis'n World's Hawaii). So a point also belongs to the polygon when the row
			// half a pixel above or below it covers it; it takes that row's texture coordinate.
			float ya = clamp(vp.y - 0.5, ymin, ymax - 1e-3), yb = clamp(vp.y + 0.5, ymin, ymax - 1e-3);
			hit = scan(P, T, ya, false, xl, xr, tl, tr) && vp.x >= xl - 0.5 && vp.x < xr + 0.5;
			if (!hit) hit = scan(P, T, yb, false, xl, xr, tl, tr) && vp.x >= xl - 0.5 && vp.x < xr + 0.5;
		}
		if (!hit) discard;
	}
	else
	{
		if (!scan(P, T, vp.y, false, xl, xr, tl, tr)) discard;
		if (vp.x < xl || vp.x >= xr) discard;
	}
	vec2 uv = mix(tl, tr, clamp((vp.x - xl) / max(xr - xl, 1e-6), 0.0, 1.0));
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
	float aw = 0.0;
	for (int k = 0; k < 4; k++)
	{
		int dx = k & 1, dy = k >> 1;
		float w = (dx == 1 ? f.x : 1.0 - f.x) * (dy == 1 ? f.y : 1.0 - f.y);
		uint t = texel(base, i0.x + dx, i0.y + dy);
		float a = (mode != 0u && t == 0u) ? 0.0 : 1.0;
		uint idx = (mode == 0xc00u) ? (pix + (flags & 0xffu)) : (pix + t);
		acc += palette(idx) * (w * a);
		aw += w * a;
	}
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

// FXAA (Lottes' console variant) on the scaled output; pc.x selects the strength: 1 light, 2 normal, 3 strong
void main()
{
	vec3 rgbM = texture(u_page, v_uv).rgb;
	if (u_par.pc.x < 0.5) { o_color = vec4(rgbM, 1.0); return; }
	vec2 px = vec2(abs(dFdx(v_uv.x)) + abs(dFdy(v_uv.x)), abs(dFdx(v_uv.y)) + abs(dFdy(v_uv.y)));
	float lvl = u_par.pc.x;
	float thr = lvl < 1.5 ? 0.125 : (lvl < 2.5 ? 0.0625 : 0.03125);
	float span = lvl < 1.5 ? 4.0 : (lvl < 2.5 ? 8.0 : 12.0);
	vec3 rgbNW = texture(u_page, v_uv + vec2(-1.0, -1.0) * px).rgb;
	vec3 rgbNE = texture(u_page, v_uv + vec2(1.0, -1.0) * px).rgb;
	vec3 rgbSW = texture(u_page, v_uv + vec2(-1.0, 1.0) * px).rgb;
	vec3 rgbSE = texture(u_page, v_uv + vec2(1.0, 1.0) * px).rgb;
	float lM = luma(rgbM), lNW = luma(rgbNW), lNE = luma(rgbNE), lSW = luma(rgbSW), lSE = luma(rgbSE);
	float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
	float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
	if (lMax - lMin < max(0.0312, lMax * thr)) { o_color = vec4(rgbM, 1.0); return; }
	vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));
	float dirReduce = max((lNW + lNE + lSW + lSE) * 0.25 * 0.125, 1.0 / 128.0);
	float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
	dir = clamp(dir * rcpDirMin, vec2(-span), vec2(span)) * px;
	vec3 rgbA = 0.5 * (texture(u_page, v_uv + dir * (1.0 / 3.0 - 0.5)).rgb + texture(u_page, v_uv + dir * (2.0 / 3.0 - 0.5)).rgb);
	vec3 rgbB = rgbA * 0.5 + 0.25 * (texture(u_page, v_uv + dir * -0.5).rgb + texture(u_page, v_uv + dir * 0.5).rgb);
	float lB = luma(rgbB);
	o_color = vec4((lB < lMin || lB > lMax) ? rgbA : rgbB, 1.0);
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

} // namespace shader_src

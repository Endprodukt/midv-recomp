// Pictures in between (MidVUnit::interpolate).
//
// The games draw a new picture every second vblank in a race (every third in some scenes): 29 or 30 pictures a second,
// and Cruis'n USA's roadside moves far from one to the next. Here a picture is drawn for each vblank in between, from
// the game's own polygons: every polygon of the new picture is looked up in the picture before it, and its corners are
// placed part of the way from where they were to where they are. Nothing of the game is changed - it runs at its own
// rate with its own time step - and no pixels are guessed: the picture in between is rendered like any other.
//
// How a polygon is known again. When a polygon arrives, the CPU's registers say which it is (gpu_add_quad -> quad_tag):
//   Cruis'n USA, Cruis'n World   the object (AR0; in the loops for near objects AR0 is the clip buffer in the CPU's own
//                                RAM and the object lies on top of the stack) and the polygon's place in the model (AR1)
//   Off Road Challenge           the object (top of the stack) and the polygon's place in the model (AR0)
//   2D pictures (HUD, sky)       the routine, texture, palette and texture corners
// - with the texture's place, so that a polygon whose picture has changed is not taken for the same - and the n-th
// polygon with the same key in a picture is the n-th in the next, as long as both pictures have as many. A polygon of
// the 3D world that is not found this way gets a second chance by its picture alone (texture, palette, texture
// corners), if exactly one polygon has that picture in both: the sky's panels, which Cruis'n World draws from one
// place in the program for all of them.
//
// Three kinds of polygons, and what is done with each (interp_flip; the user's report of 28 November 2026 - gaps that
// pop up, blue lines, the opponents' wheels torn in Off Road Challenge, textures that warp - is why it is this way):
//
//  * Found, and moving as a polygon moves (the same places in the texture at its corners, its edges turned by less
//    than a third of a right angle): each corner goes its own way. With the corners' depth known in both pictures
//    (quad_z) the way is the one a point takes that moves evenly in space, not on the screen: half of the way a near
//    corner has covered less than half of its distance on the screen. Without that the nearest ground swam.
//  * Found as a piece of a polygon the game has cut (the near road: the pieces' corners are where the cut fell): piece
//    to piece, corners and places in the texture alike, while the game cuts the polygon the same way in both pictures.
//  * Found but turning (a truck's wheel: its tread's polygons go round the axle, and half of the way straight across
//    lies inside the wheel - the wheels came out torn and off the truck), or not found at all (new in the picture, cut
//    differently now): the polygon keeps the shape it has in the new picture and is moved as its object moves - as the
//    object's found corners nearest to it do (the plane that fits their ways best), or, if most of the object turns
//    (a wheel that is an object of its own), as the outline of the turning polygons moved and grew.
//
// A corner at the place of a corner that already has its way takes that way, depth and all: polygons that meet in a
// corner in the new picture meet there in the picture in between, and no gap opens between them.
//
// What is shown. With s vblanks between the picture before and the new one (2 to 4; 1 needs nothing, more is a
// pause), the vblanks that would show the new picture show 1/s, 2/s ... of the way and then the new picture: every
// vblank a new picture, the newest s - 1 vblanks later than without (17 ms on a 60 Hz display in a race).
//
// How it is drawn. Everything sent to the renderer for a page since it was last on display is recorded (the polygons
// in their batches, the CPU-drawn rows, the cleared margins; what is drawn into the page while it is on display is
// added, so the picture in between has it too). The picture in between is drawn on a third page: the record again
// with the corners moved. With the corners not moved the result is the new picture itself (--interp-t 1 of a game
// program); with them at the start of their way it should be the picture before (--interp-t 0.001: what differs is
// what this file gets wrong).
#include "midvunit.h"
#include "telemetry.h"
#include "../perf.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace {
inline uint64_t mix(uint64_t h, uint64_t v)
{
	h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
	return h * 0xff51afd7ed558ccdull;
}
// width + height of a quad's bounding box
inline float quad_size(const float *p)
{
	const float x0 = std::min(std::min(p[0], p[2]), std::min(p[4], p[6])), x1 = std::max(std::max(p[0], p[2]), std::max(p[4], p[6]));
	const float y0 = std::min(std::min(p[1], p[3]), std::min(p[5], p[7])), y1 = std::max(std::max(p[1], p[3]), std::max(p[5], p[7]));
	return (x1 - x0) + (y1 - y0);
}
inline float quad_area(const float *p) { return 0.5f * ((p[4] - p[0]) * (p[7] - p[3]) - (p[6] - p[2]) * (p[5] - p[1])); }
// Do a quad's corners go from `a` to `b` the way one polygon moves? No corner farther than `reach`, and no corner far
// from the way the four go together (a polygon turns and grows from picture to picture, it does not fold).
inline bool moves_as_one(const float *a, const float *b, float reach, float size)
{
	float dx[4], dy[4], mx = 0, my = 0;
	for (int k = 0; k < 4; k++)
	{
		dx[k] = b[k * 2] - a[k * 2]; dy[k] = b[k * 2 + 1] - a[k * 2 + 1]; mx += dx[k] * 0.25f; my += dy[k] * 0.25f;
		if (std::fabs(dx[k]) + std::fabs(dy[k]) > reach) return false;
	}
	for (int k = 0; k < 4; k++)
		if (std::fabs(dx[k] - mx) + std::fabs(dy[k] - my) > 0.5f * size + 8.0f) return false;
	return true;
}
// Does the quad turn on the screen from `a` to `b` - an edge by more than about 32 degrees, or face about?
inline bool turns(const float *a, const float *b)
{
	const float fa = quad_area(a), fb = quad_area(b);
	if (std::fabs(fa) > 8.0f && std::fabs(fb) > 8.0f && fa * fb < 0) return true;
	for (int k = 0; k < 4; k++)
	{
		const int j = (k + 1) & 3;
		const float ax = a[j * 2] - a[k * 2], ay = a[j * 2 + 1] - a[k * 2 + 1], bx = b[j * 2] - b[k * 2], by = b[j * 2 + 1] - b[k * 2 + 1];
		const float la = std::sqrt(ax * ax + ay * ay), lb = std::sqrt(bx * bx + by * by);
		if (la < 4.0f || lb < 4.0f) continue;
		if (ax * bx + ay * by < 0.85f * la * lb) return true;
	}
	return false;
}
inline uint64_t corner_key(float x, float y) { return (uint64_t(uint32_t(int32_t(std::floor(x)))) << 32) | uint32_t(int32_t(std::floor(y))); }
// a quad's picture: texture, palette, mode and texture corners
inline uint64_t picture_key(const GpuQuad &g)
{
	uint64_t h = mix(3, (uint64_t(g.flags & 0xffffu) << 32) | (uint64_t(g.pixdata & 0xffffu) << 16) | (g.texbase & 0xffffu));
	for (int k = 0; k < 8; k += 2) h = mix(h, (uint64_t(uint32_t(int32_t(g.t[k] * 2.0f))) << 32) | uint32_t(int32_t(g.t[k + 1] * 2.0f)));
	return h;
}

// A rectangle with its sides along the screen's: what the Cruis'n games lay the backdrop with (the sky's panels, and
// below them tiles of the ground's or the sea's picture) before the 3D world is drawn. Their routine is not the 2D one.
inline bool screen_rect(const GpuQuad &g)
{
	float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
	for (int k = 0; k < 8; k += 2) { x0 = std::min(x0, g.p[k]); x1 = std::max(x1, g.p[k]); y0 = std::min(y0, g.p[k + 1]); y1 = std::max(y1, g.p[k + 1]); }
	for (int k = 0; k < 8; k += 2)
		if ((g.p[k] - x0 > 1.5f && x1 - g.p[k] > 1.5f) || (g.p[k + 1] - y0 > 1.5f && y1 - g.p[k + 1] > 1.5f)) return false;
	return true;
}
// what can stand for "the picture has something here": large, convex or not, without holes - no dithering, no texture
// with transparent texels (the renderer's rule for what hides what is painted before it)
inline bool solid_large(const GpuQuad &g, float least)
{
	if ((g.flags & 0x2000) || ((g.flags & 0x300) == 0x100 && (g.flags & 0x800))) return false;
	return std::fabs(quad_area(g.p)) >= least;
}
// (its outline is what it covers: the renderer takes the whole box of a quad whose outline crosses itself)
inline bool convex_quad(const GpuQuad &g)
{
	const float s = quad_area(g.p) > 0 ? 1.0f : -1.0f;
	for (int i = 0; i < 4; i++)
	{
		const int j = (i + 1) & 3, k = (i + 2) & 3;
		const float ax = g.p[j * 2] - g.p[i * 2], ay = g.p[j * 2 + 1] - g.p[i * 2 + 1], bx = g.p[k * 2] - g.p[j * 2], by = g.p[k * 2 + 1] - g.p[j * 2 + 1];
		if (s * (ax * by - ay * bx) < 0) return false;
	}
	return true;
}
// A quad as the picture of the unit square, P(s, t) = P0 + s (P1 - P0) + t (P3 - P0) + s t (P0 - P1 + P2 - P3): the
// point at (s, t), and the (s, t) of a point (by Newton's steps; also for a point outside the quad).
inline void quad_at(const float *q, float s, float t, float &x, float &y)
{
	x = q[0] + s * (q[2] - q[0]) + t * (q[6] - q[0]) + s * t * (q[0] - q[2] + q[4] - q[6]);
	y = q[1] + s * (q[3] - q[1]) + t * (q[7] - q[1]) + s * t * (q[1] - q[3] + q[5] - q[7]);
}
inline bool quad_st(const float *q, float x, float y, float &s, float &t)
{
	const float ex = q[2] - q[0], ey = q[3] - q[1], fx = q[6] - q[0], fy = q[7] - q[1], gx = q[0] - q[2] + q[4] - q[6], gy = q[1] - q[3] + q[5] - q[7];
	s = t = 0.5f;
	for (int it = 0; it < 10; it++)
	{
		const float rx = q[0] + s * ex + t * fx + s * t * gx - x, ry = q[1] + s * ey + t * fy + s * t * gy - y;
		const float a = ex + t * gx, b = fx + s * gx, c = ey + t * gy, d = fy + s * gy, det = a * d - b * c;
		if (!(std::fabs(det) > 1e-6f)) return false;
		const float ds = (d * rx - b * ry) / det, dt = (a * ry - c * rx) / det;
		s -= ds; t -= dt;
		if (!(std::fabs(s) < 16.0f) || !(std::fabs(t) < 16.0f)) return false;
		if (std::fabs(ds) + std::fabs(dt) < 1e-5f) return true;
	}
	return false;
}
// does a quad reach into a rectangle? (a corner of either inside the other; enough for a piece of road and a car)
inline bool quad_in_box(const float *q, const float *box)
{
	for (int k = 0; k < 8; k += 2) if (q[k] > box[0] && q[k] < box[2] && q[k + 1] > box[1] && q[k + 1] < box[3]) return true;
	const float s = quad_area(q) > 0 ? 1.0f : -1.0f;
	const float cx[5] = {box[0], box[2], box[2], box[0], 0.5f * (box[0] + box[2])}, cy[5] = {box[1], box[1], box[3], box[3], 0.5f * (box[1] + box[3])};
	for (int c = 0; c < 5; c++)
	{
		bool in = true;
		for (int i = 0; i < 4 && in; i++)
		{
			const int j = (i + 1) & 3;
			in = s * ((q[j * 2] - q[i * 2]) * (cy[c] - q[i * 2 + 1]) - (q[j * 2 + 1] - q[i * 2 + 1]) * (cx[c] - q[i * 2])) >= 0;
		}
		if (in) return true;
	}
	return false;
}
// a found corner of the new picture and the way it came
struct Sample { float x, y, dx, dy; };
// The way a point at (x, y) came, taken from the found corners nearest to it: the plane that fits their ways best
// (least squares over up to twelve), their mean when they do not span one. No farther than twice the farthest of them.
// most: over that many of them at most - all of a car's, which moves as one (see where it is asked for).
bool way_from(const std::vector<Sample> &s, float x, float y, float &dx, float &dy, size_t most = 12)
{
	if (s.empty()) return false;
	static thread_local std::vector<std::pair<float, const Sample *>> nearest;
	nearest.clear();
	for (const Sample &m : s) nearest.emplace_back((m.x - x) * (m.x - x) + (m.y - y) * (m.y - y), &m);
	const size_t use = std::min<size_t>(most, nearest.size());
	if (use < nearest.size()) std::partial_sort(nearest.begin(), nearest.begin() + ptrdiff_t(use), nearest.end(), [](const auto &l, const auto &r) { return l.first < r.first; });
	double mx = 0, my = 0, mu = 0, mv = 0, big = 0;
	for (size_t j = 0; j < use; j++) { const Sample &m = *nearest[j].second; mx += m.x; my += m.y; mu += m.dx; mv += m.dy; big = std::max(big, double(std::fabs(m.dx) + std::fabs(m.dy))); }
	mx /= double(use); my /= double(use); mu /= double(use); mv /= double(use);
	double sxx = 0, sxy = 0, syy = 0, sxu = 0, syu = 0, sxv = 0, syv = 0;
	for (size_t j = 0; j < use; j++)
	{
		const Sample &m = *nearest[j].second;
		const double X = m.x - mx, Y = m.y - my;
		sxx += X * X; sxy += X * Y; syy += Y * Y; sxu += X * (m.dx - mu); syu += Y * (m.dx - mu); sxv += X * (m.dy - mv); syv += Y * (m.dy - mv);
	}
	const double det = sxx * syy - sxy * sxy;
	double au = 0, bu = 0, av = 0, bv = 0;
	// (a plane only from corners that lie well apart: 12 pixels on average from their middle)
	if (use >= 4 && det > 1e-3 * (sxx + syy) * (sxx + syy) && det > 1.0 && sxx + syy > 144.0 * double(use))
	{
		au = (sxu * syy - syu * sxy) / det; bu = (syu * sxx - sxu * sxy) / det;
		av = (sxv * syy - syv * sxy) / det; bv = (syv * sxx - sxv * sxy) / det;
	}
	const double limit = 2.0 * big + 4.0;
	dx = float(std::clamp(mu + au * (x - mx) + bu * (y - my), -limit, limit));
	dy = float(std::clamp(mv + av * (x - mx) + bv * (y - my), -limit, limit));
	return true;
}
}

// Which polygon this is (see the head of the file), the object it belongs to and its corners' depth. Bit 0 of the key:
// a 2D picture; bit 1: a piece of a polygon the game has cut (Cruis'n USA / World: it comes from the clip buffer).
MidVUnit::QuadTag MidVUnit::quad_tag(const VQuad &q, bool is2d)
{
	QuadTag t{};
	if (is2d)
	{
		uint64_t h = mix(1, m_cpu->pc());
		h = mix(h, (uint64_t(q.dma[0]) << 32) | (uint64_t(q.dma[1]) << 16) | q.dma[14]);
		h = mix(h, (uint64_t(q.dma[10]) << 48) | (uint64_t(q.dma[11]) << 32) | (uint64_t(q.dma[12]) << 16) | q.dma[13]);
		t.key = (h & ~3ull) | 1;
		return t;
	}
	uint32_t poly;
	bool cut = false;
	if (m_offroad) { t.obj = ram_peek(m_cpu->reg(20)); poly = m_cpu->reg(8); }
	else
	{
		const uint32_t ar0 = m_cpu->reg(8);
		cut = ar0 >= 0x809800u && ar0 < 0x80A000u;
		t.obj = cut ? ram_peek(m_cpu->reg(20)) : ar0;
		poly = m_cpu->reg(9);
	}
	t.key = (mix(mix(mix(2, t.obj), poly), q.dma[14]) & ~3ull) | (cut ? 2 : 0);
	float z[4];
	if (quad_z(q, z)) for (int k = 0; k < 4; k++) t.z[k] = z[k];
	// (not for what the game's drawing routine sends while the tween keeps it: the game draws that part of the picture
	// in between itself)
	if (interpolate && interp3d && !cut && !m_tw_run && !(tween && m_tw_cur >= 0 && m_tw_slot[m_tw_cur].open)) proj_quad_source(q, t.obj, t.grp1, t.pt);
	return t;
}

// ---------------------------------------------------------------------------------------------------------------------
// interp3d: the pictures in between at the level of objects.
//
// The 2D way below pairs the finished polygons of two pictures and moves their corners on the screen. It knows no
// object and no rotation: a face of a car that has just turned into view has nothing to come from, a quarter of a
// car's polygons are not found again from one picture to the next, and every rule added to it was a patch (the user,
// 29 November 2026: "wir drehen uns im Kreis ... guck doch, wie andere es machen"). Others - the user's Konami Viper
// recompilation (runtime/interp.c there), Ship of Harkinian - pair the OBJECTS of two frames, interpolate their
// matrices and draw the frame's own geometry again with them.
//
// These games transform their points themselves: a projection loop is given an object's matrix and its model's
// points, and the polygons are sent with their corners being such points. So:
//  - every run of a projection loop is kept with its matrix and points (a ProjGroup of the picture's record), and
//    every projected point remembers its group (Off Road Challenge: offroad_points, by the point's place in the
//    game's lists);
//  - a polygon's tag says which group's points its corners are (proj_quad_source), when all four are;
//  - the groups of two pictures are paired by the object they belong to and the model they draw (interp_match);
//  - in a picture in between, a polygon of a paired group has its corners projected with the matrix part of the way
//    from the old one to the new one (interp_draw). The place it gets is the new picture's place plus the difference
//    of the two projections, so with the new matrix it is the game's own picture exactly.
// Whatever has no such source - a polygon the game has cut, the 2D pictures, an object that is new - goes the 2D way.
//
// The test that belongs to it (--interp3d-log 1): a polygon that is in both pictures, with its points projected by the
// matrix of the picture before, must lie where that picture had it.

// Cruis'n USA, Cruis'n World. Their projection loops (4.5: 140, 1A0, 220; World 2.4 has a dozen places) differ in what
// they are given - packed points, a matrix or part of one, a second point per point - but all of them leave the same
// thing in the list of projected points: x and y on the screen and the depth in the camera's space, three floats a
// point, with x = X * f + 256 and y = Y * f + 200, f from the 1/z table at the depth's sixteenth. So the object's
// points in the camera's space are read back from the list (X = (x - 256) / f; Y likewise, the game's factor for the
// picture's shape in it) when the first polygon of a run is sent: no formula per loop. A hook where each loop begins
// says that a run starts, which model it draws and where its points go.
void MidVUnit::proj_find_loops()
{
	for (int k = 0; k < kProjLoops; k++) { m_pl_pc[k] = ~0u; m_pl_at[k] = 0; m_tw_end_pc[k] = ~0u; m_pl_other[k] = false; }
	for (ProjRun &r : m_pl_run) r = ProjRun{};
	if (m_offroad) return;
	const std::vector<uint32_t> &c = m_ram0;
	int n = 0;
	// (FIX depth,IR1 / ASH -4,IR1: the index into the table - in the loop that begins at the RPTB before it)
	for (uint32_t i = 0x60; i + 2 < 0x20000 && i < c.size() && n < kProjLoops; i++)
	{
		if (c[i] != 0x03F2FFFCu) continue;
		for (uint32_t j = i; j + 0x60 > i && j > 0; j--)
		{
			if ((c[j] >> 24) != 0x64u || (c[j] & 0xffffffu) < i || (c[j] & 0xffffffu) > j + 0x80u) continue;
			bool have = false;
			for (int k = 0; k < n; k++) have = have || m_pl_pc[k] == j;
			if (!have) { m_pl_pc[n] = j; m_pl_at[n] = i; m_tw_end_pc[n] = (c[j] & 0xffffffu) + 1u; n++; }
			break;
		}
	}
	// (the same with the index in another register - ASH -4,R0: the four points of a car's shadow in Cruis'n USA. Only
	// the tween takes these: it needs every point the drawing routine projects, whatever polygons are made of them.)
	for (uint32_t i = 0x60; i + 2 < 0x20000 && i < c.size() && n < kProjLoops; i++)
	{
		if ((c[i] & 0xFFE0FFFFu) != 0x03E0FFFCu || c[i] == 0x03F2FFFCu) continue;
		for (uint32_t j = i; j + 0x60 > i && j > 0; j--)
		{
			if ((c[j] >> 24) != 0x64u || (c[j] & 0xffffffu) < i || (c[j] & 0xffffffu) > j + 0x80u) continue;
			bool have = false;
			for (int k = 0; k < n; k++) have = have || m_pl_pc[k] == j;
			if (!have) { m_pl_pc[n] = j; m_pl_at[n] = i; m_tw_end_pc[n] = (c[j] & 0xffffffu) + 1u; m_pl_other[n] = true; n++; }
			break;
		}
	}
	for (int k = 0; k < kProjLoops; k++) m_cpu->hook_pc[32 + k] = m_pl_pc[k];
	tween_find();
	if (std::getenv("ROMPATCH_LOG"))
	{
		std::fprintf(stderr, "Projection loops:");
		for (int k = 0; k < n; k++) std::fprintf(stderr, " %06X", m_pl_pc[k]);
		std::fprintf(stderr, "%c", 10);
	}
}

bool MidVUnit::proj_loop_hook(uint32_t pc)
{
	for (int k = 0; k < kProjLoops; k++)
	{
		if (pc != m_pl_pc[k]) continue;
		const bool watch = m_hs_open && m_hs_watch;
		if (!interpolate && !watch) return true;
		const uint32_t dst = m_cpu->reg(11), n = m_cpu->reg(27) + 1u;
		if (!dst || n > 0x200u) return true;
		// (tween: a run inside the game's drawing routine - what it was given; its points are taken when it ends)
		if (watch || (tween && (m_tw_run || (m_tw_cur >= 0 && m_tw_slot[m_tw_cur].open))))
		{
			TwOpen &o = m_tw_open;
			o.on = true; o.loop = k; o.dst = dst; o.n = n; o.obj = m_cpu->reg(8); o.src = m_cpu->reg(9);
			// (the 1/z table: the register the instructions behind the index read it with - AR2 in most loops; the
			// loops with the index in another register have it elsewhere - the game has one table.
			// Cruis'n World's loop for a car's wheels, 580, has the table in AR0 and the car's record on the stack:
			// read with AR2 the table was a matrix, no point of a wheel had a place in the camera's space, and the
			// wheels of every car stayed where the new picture has them under a body that was on its way.)
			if (!m_pl_other[k])
			{
				int treg = 2;
				for (uint32_t i = m_pl_at[k] + 1u, found = 0; i < m_pl_at[k] + 4u && i < m_ram0.size() && !found; i++)
				{
					const uint32_t w = m_ram0[i];
					const bool mpy3 = (w >> 23) == 0x49u, mpy = (w >> 21) == (0x0A400000u >> 21), par = (w >> 26) == 0x20u;
					if (!mpy3 && !mpy && !par) continue;
					for (int sh = 0; sh <= 8 && !found; sh += 8) if (((w >> sh) & 0xF8u) == 0x80u && (sh == 8 || !mpy)) { treg = int((w >> sh) & 7u); found = 1; }
				}
				m_tw_table = m_cpu->reg(8 + treg);
				if (treg == 0) o.obj = ram_peek(m_cpu->reg(20));
			}
			o.table = m_tw_table;
			const uint32_t lw = m_pl_at[k] + 1u < m_ram0.size() ? m_ram0[m_pl_at[k] + 1u] : 0u;
			o.limit = (lw & 0xffe00000u) == 0x04E00000u ? int32_t(int16_t(lw & 0xffffu)) : 0x1387;
			o.ord = m_tw_seen[(uint64_t(o.obj) << 32) | o.src]++;
			o.idx = m_tw_seen_obj[o.obj]++;
			if (!o.table) o.on = false;
		}
		if (!interpolate || m_tw_run || !interp3d || m_pl_other[k]) return true;
		for (int j = 7; j > 0; j--) m_pl_run[j] = m_pl_run[j - 1];
		ProjRun &r = m_pl_run[0];
		r = ProjRun{};
		r.src = m_cpu->reg(9); r.dst = dst; r.table = m_cpu->reg(10);
		// (AR0: the object's own record - this tree, not the model all the trees share, which is what a polygon's tag
		// has for its object. Paired by the tag's, the trees of two pictures were paired by their order in the list:
		// 1.5 to 5 % of the polygons came from another tree's place.)
		r.obj = m_cpu->reg(8);
		// (which run of this object and model in the picture: counted here, whether or not a polygon of it is sent. A
		// car's four wheels are four runs of one object and one model; counted by the polygons, a wheel out of view
		// made the others take each other's places - 1.5 to 5 % of all polygons came from a neighbouring wheel.)
		r.ord = m_pl_seen[(uint64_t(r.obj) << 32) | r.src]++;
		// (AR0 in the ROM: no object's record but a list all the far things of a kind are drawn from - Cruis'n World,
		// 32 points each. Nothing says which of them is which in the next picture: they go the 2D way. Paired by their
		// order they came from each other's places, 20 to 500 pixels off - 4 % of World's polygons in the test.)
		if (r.obj >= 0x800000u) r.obj = 0;
		// (a loop may leave two points per point of the model: World 2.4, 116)
		r.cap = 2u * n + 8u;
		if (dst >= 0x809800u && dst < 0x80A000u) r.cap = std::min<uint32_t>(r.cap, (0x80A000u - dst) / 3u);
		// (CMPI last,IR1 behind the index: the table's last entry, longer with a longer draw distance)
		const uint32_t w = m_pl_at[k] + 1u < m_ram0.size() ? m_ram0[m_pl_at[k] + 1u] : 0u;
		r.limit = (w & 0xffff0000u) == 0x04F20000u ? int32_t(int16_t(w & 0xffffu)) : 0x1387;
		return true;
	}
	return false;
}

double MidVUnit::proj_factor(uint32_t table, int64_t last, double z) const
{
	if (!(std::fabs(z) < 1e9)) return 0.0;
	const int64_t index = std::min(std::max<int64_t>(int64_t(std::floor(std::floor(z) / 16.0)), -0x50), last);
	const uint64_t at = uint64_t(int64_t(table) + index);
	return c3x_to_double(at < m_ram0.size() ? m_ram0[size_t(at)] : mem_peek(uint32_t(at)));
}

// how far the matrix b is from the matrix a at s of the way (see proj_between: the columns keep their lengths, and
// what has turned too far keeps b)
static void matrix_between(const double *a, const double *b, double s, double *m)
{
	const double w = 1.0 - s;
	bool spins = false;
	for (int c = 0; c < 3 && !spins; c++)
	{
		const double a0 = a[c], a1 = a[3 + c], a2 = a[6 + c], b0 = b[c], b1 = b[3 + c], b2 = b[6 + c];
		const double la = std::sqrt(a0 * a0 + a1 * a1 + a2 * a2), lb = std::sqrt(b0 * b0 + b1 * b1 + b2 * b2);
		// (An axis turned by more than 120 degrees: nothing says which way round. Up to there the axis half way is the
		// one between the two - a wheel that turns by a spoke a picture, 30 to 45 degrees, turns half a spoke. The
		// limit was 40 degrees at first; the test below then failed for every such wheel, 1.5 to 5 % of all polygons.)
		if (la > 1e-12 && lb > 1e-12) spins = (a0 * b0 + a1 * b1 + a2 * b2) < -0.5 * la * lb;
	}
	if (spins) { for (int k = 0; k < 9; k++) m[k] = b[k]; return; }
	for (int c = 0; c < 3; c++)
	{
		const double a0 = a[c], a1 = a[3 + c], a2 = a[6 + c], b0 = b[c], b1 = b[3 + c], b2 = b[6 + c];
		double x = w * a0 + s * b0, y = w * a1 + s * b1, z = w * a2 + s * b2;
		const double want = w * std::sqrt(a0 * a0 + a1 * a1 + a2 * a2) + s * std::sqrt(b0 * b0 + b1 * b1 + b2 * b2), have = std::sqrt(x * x + y * y + z * z);
		if (have > 1e-12) { x *= want / have; y *= want / have; z *= want / have; }
		m[c] = x; m[3 + c] = y; m[6 + c] = z;
	}
}

// The cosine of the angle a linear map turns by (its rotation: the polar decomposition, Higham's steps - as the
// user's Konami Viper recompilation splits a matrix, runtime/interp.c there). 2 if it has none.
static double turn_cos(const double *m)
{
	double r[9];
	for (int k = 0; k < 9; k++) r[k] = m[k];
	for (int it = 0; it < 12; it++)
	{
		const double d = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
		if (!(std::fabs(d) > 1e-12)) return 2.0;
		const double n[9] = {(r[4] * r[8] - r[5] * r[7]) / d, (r[5] * r[6] - r[3] * r[8]) / d, (r[3] * r[7] - r[4] * r[6]) / d,
			(r[2] * r[7] - r[1] * r[8]) / d, (r[0] * r[8] - r[2] * r[6]) / d, (r[1] * r[6] - r[0] * r[7]) / d,
			(r[1] * r[5] - r[2] * r[4]) / d, (r[2] * r[3] - r[0] * r[5]) / d, (r[0] * r[4] - r[1] * r[3]) / d};
		double e = 0;
		for (int k = 0; k < 9; k++) { const double v = 0.5 * (r[k] + n[k]); e += std::fabs(v - r[k]); r[k] = v; }
		if (e < 1e-9) break;
	}
	return 0.5 * (r[0] + r[4] + r[8] - 1.0);
}

// one point of a group, with a matrix m (rows), a place t and the group's own table
bool MidVUnit::proj_point(const ProjGroup &g, const double *m, const double *t, double lift, double f, double x0, double y0, const float *v, double &x, double &y, double &z) const
{
	if (g.kind & 16)
	{
		// (a point in the camera's space)
		z = v[2];
		const double factor = proj_factor(g.table, g.last, z);
		if (!(factor > 0.0) || !(v[0] == v[0])) return false;
		x = double(v[0]) * factor + 256.0; y = double(v[1]) * factor + 200.0;
		return std::fabs(x) < 1e7 && std::fabs(y) < 1e7;
	}
	if (g.kind & 4) { x = f * double(v[0]) + x0; y = y0 - f * double(v[1]); z = 0; return true; }
	const double v0 = v[0], v1 = double(v[1]) + lift, v2 = v[2];
	const double cx = v0 * m[0] + v1 * m[1] + v2 * m[2] + t[0], cy = v0 * m[3] + v1 * m[4] + v2 * m[5] + t[1];
	z = v0 * m[6] + v1 * m[7] + v2 * m[8] + t[2];
	if (!(std::fabs(z) < 1e9)) return false;
	int64_t index = int64_t(std::floor(z));
	if (g.kind & 9) index = std::max<int64_t>(index, -0x1000);
	if (g.kind & 10) index = std::min(index, g.last);
	const uint32_t at = uint32_t(int64_t(g.table) + index);
	const double factor = c3x_to_double(at >= kOffroadZTable && at - kOffroadZTable < m_or_ztable.size() ? m_or_ztable[at - kOffroadZTable] : mem_peek(at));
	x = factor * cx + g.mid; y = 200.0 - factor * cy;
	return std::fabs(x) < 1e7 && std::fabs(y) < 1e7;
}

bool MidVUnit::proj_between(const ProjGroup &now, const ProjGroup &was, const float *points, const float *screen, const int16_t pt[4], float part, float dxy[8], double zt[4], double zn[4]) const
{
	// The matrix in between. Where the object is: its part of the way. How it is turned: each number its part of the
	// way, and then each of the model's three axes - the matrix's columns - given the length that is its part of the
	// way between its two lengths (numbers alone make a turned object smaller half way: by 3 % for a turn of 30
	// degrees). An axis that has turned by more than 120 degrees between two pictures - a wheel spinning fast, a
	// cut to another view - keeps the new picture's turn all the way and only moves (matrix_between). (First
	// version: numbers alone, for everything. The tyres of the truck one drives were gone from every picture in
	// between: half way between two positions of a spinning wheel is no wheel.)
	const double s = part, w = 1.0 - s;
	if (now.kind & 16)
	{
		// The object's points in the camera's space, before and now. The object's own motion between the two (was.m,
		// about the points' middles) goes its part of the way like a matrix; what a point does besides - a model that
		// changes shape - in a straight line. Without such a motion (a flat thing, too few points): straight lines.
		// A point the picture before did not take (no polygon had it for a corner then: a face that has just turned
		// into view) was where the object's motion, taken back, puts it.
		static const double one[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		if (!m_pb_v0 || !m_pb_s0 || !m_pb_c0) return false;
		double m[9];
		if (was.rigid) matrix_between(one, was.m, s, m);
		for (int k = 0; k < 4; k++)
		{
			if (pt[k] < 0 || uint32_t(pt[k]) >= now.n) return false;
			const size_t i1 = size_t(now.first) + size_t(pt[k]), i0 = size_t(was.first) + size_t(pt[k]);
			const float *p1 = points + i1 * 3, *s1 = screen + i1 * 2;
			// (a part that spins on its object - was.carried, see interp_match: the shape it has now, where the object's
			// motion taken back puts it; where its own points were in the picture before is another side of the wheel)
			const bool had = !was.carried && uint32_t(pt[k]) < was.n && i0 < m_pb_c0->size() && (*m_pb_c0)[i0] == 1;
			if (!had && !was.rigid) return false;
			float old[3];
			const float *p0 = had ? m_pb_v0->data() + i0 * 3 : old;
			if (!had)
			{
				const double b[3] = {p1[0] - was.c1[0], p1[1] - was.c1[1], p1[2] - was.c1[2]};
				for (int r = 0; r < 3; r++) old[r] = float(was.c0[r] + was.mi[r * 3] * b[0] + was.mi[r * 3 + 1] * b[1] + was.mi[r * 3 + 2] * b[2]);
			}
			zn[k] = p1[2];
			// (where the game had the point on the screen in both pictures is known: at the way's start no arithmetic)
			if (part <= 0.0f && had)
			{
				const float *s0 = m_pb_s0->data() + i0 * 2;
				zt[k] = p0[2];
				if (!(zn[k] > 32.0) || !(zt[k] > 32.0)) return false;
				dxy[k * 2] = s0[0] - s1[0]; dxy[k * 2 + 1] = s0[1] - s1[1];
				continue;
			}
			float v[3];
			if (was.rigid)
			{
				const double a[3] = {p0[0] - was.c0[0], p0[1] - was.c0[1], p0[2] - was.c0[2]};
				for (int r = 0; r < 3; r++)
				{
					const double whole = was.c1[r] + was.m[r * 3] * a[0] + was.m[r * 3 + 1] * a[1] + was.m[r * 3 + 2] * a[2];
					v[r] = float(was.c0[r] + s * (was.c1[r] - was.c0[r]) + m[r * 3] * a[0] + m[r * 3 + 1] * a[1] + m[r * 3 + 2] * a[2] + s * (double(p1[r]) - whole));
				}
			}
			else for (int r = 0; r < 3; r++) v[r] = float(w * double(p0[r]) + s * double(p1[r]));
			double xt, yt;
			if (!proj_point(now, nullptr, nullptr, 0, 0, 0, 0, v, xt, yt, zt[k])) return false;
			// (not a point at the camera or behind it, where a hair's breadth of depth is hundreds of pixels: such a
			// polygon goes the 2D way)
			if (!(zn[k] > 32.0) || !(zt[k] > 32.0) || std::fabs(xt - double(s1[0])) > 2048.0 || std::fabs(yt - double(s1[1])) > 2048.0) return false;
			dxy[k * 2] = float(xt - double(s1[0])); dxy[k * 2 + 1] = float(yt - double(s1[1]));
		}
		return true;
	}
	double m[9], t[3];
	if (was.carried) for (int k = 0; k < 9; k++) m[k] = now.m[k];
	else matrix_between(was.m, now.m, s, m);
	for (int k = 0; k < 3; k++) t[k] = w * was.t[k] + s * now.t[k];
	const double lift = w * was.lift + s * now.lift, f = w * was.f + s * now.f, x0 = w * was.x0 + s * now.x0, y0 = w * was.y0 + s * now.y0;
	for (int k = 0; k < 4; k++)
	{
		if (pt[k] < 0 || uint32_t(pt[k]) >= now.n) return false;
		const float *v = points + (size_t(now.first) + size_t(pt[k])) * 3;
		double xn, yn, xt, yt;
		if (!proj_point(now, now.m, now.t, now.lift, now.f, now.x0, now.y0, v, xn, yn, zn[k]) || !proj_point(now, m, t, lift, f, x0, y0, v, xt, yt, zt[k])) return false;
		dxy[k * 2] = float(xt - xn); dxy[k * 2 + 1] = float(yt - yn);
	}
	return true;
}

// a run of a projection loop: into the record of the picture that is being computed
void MidVUnit::proj_keep(const ProjGroup &g, const float *points, const int *slots)
{
	RecPage &r = m_rec[m_pg_page & 1];
	if (!r.valid || r.pg.size() > 20000 || m_pg_slot_grp.size() < 0x1000) return;
	ProjGroup k = g;
	k.first = uint32_t(r.pgv.size() / 3);
	r.pgv.insert(r.pgv.end(), points, points + size_t(g.n) * 3);
	r.pgs.resize(r.pgv.size() / 3 * 2, 0.0f); r.pgw.resize(r.pgv.size(), 0u); r.pgc.resize(r.pgv.size() / 3, 1);
	for (uint32_t i = 0; i < g.n; i++)
	{
		if (slots[i] < 0 || slots[i] >= 0x1000) continue;
		m_pg_slot_grp[size_t(slots[i])] = int32_t(r.pg.size()); m_pg_slot_pt[size_t(slots[i])] = int32_t(i);
	}
	r.pg.push_back(k);
}

// the group a polygon's four corners are points of (grp1: its number plus one; 0: not all of one group, or not known)
bool MidVUnit::proj_quad_source(const VQuad &q, uint32_t obj, int32_t &grp1, int16_t pt[4])
{
	grp1 = 0;
	if (!m_offroad)
	{
		// Cruis'n USA, Cruis'n World: corner v is the point the v-th index register names (quad_points). All four in
		// one run of a projection loop, the newest that holds them; the run's points are taken from the list when its
		// first polygon comes (the loop has run, and nothing has been cut into the list yet that the registers name).
		// (the registers count from the list's start, which IR0 holds)
		static const int regs[4] = {12, 13, 10, 11};
		const uint32_t list = m_cpu->reg(17);
		uint32_t a[4];
		for (int v = 0; v < 4; v++)
		{
			if (m_cpu->reg(regs[v]) > 3u * 1024u) return false;
			a[v] = list + m_cpu->reg(regs[v]);
			if (std::floor(c3x_to_double(ram_peek(a[v]))) != double(int16_t(q.dma[2 + v * 2])) || std::floor(c3x_to_double(ram_peek(a[v] + 1))) != double(int16_t(q.dma[3 + v * 2]))) return false;
		}
		for (ProjRun &run : m_pl_run)
		{
			if (!run.cap) break;
			bool in = true;
			for (int v = 0; v < 4 && in; v++) in = a[v] >= run.dst && a[v] < run.dst + 3u * run.cap && (a[v] - run.dst) % 3u == 0;
			if (!in) continue;
			RecPage &rp = m_rec[m_pg_page & 1];
			if (!rp.valid || rp.pg.size() > 20000) return false;
			// A point is taken from the list when a polygon first has it for a corner (taking all of a run's points at
			// its first polygon cost Cruis'n World a millisecond and a half a picture). A point that was taken and is
			// no longer what the list has: the games compute single points of an object anew between its polygons
			// (Cruis'n World: 59A.., 9762, B3AE - not loops); the polygons from there on are a group of their own.
			for (int pass = 0; pass < 2; pass++)
			{
				const bool have = run.rec >= 0 && run.page == (m_pg_page & 1) && size_t(run.rec) < rp.pg.size() && rp.pg[size_t(run.rec)].src == run.src;
				if (!have)
				{
					if (pass || ++run.again > 12) return false;
					ProjGroup g;
					g.src = run.src; g.obj = run.obj; g.ord = run.ord; g.kind = run.obj ? 16 : 16 | 32; g.table = run.table; g.last = run.limit; g.n = run.cap;
					g.first = uint32_t(rp.pgv.size() / 3);
					rp.pgv.resize(rp.pgv.size() + size_t(run.cap) * 3, 0.0f);
					rp.pgs.resize(rp.pgv.size() / 3 * 2, 0.0f); rp.pgw.resize(rp.pgv.size(), 0u); rp.pgc.resize(rp.pgv.size() / 3, 0);
					run.rec = int32_t(rp.pg.size()); run.page = m_pg_page & 1;
					rp.pg.push_back(g);
				}
				const size_t first = rp.pg[size_t(run.rec)].first;
				bool stale = false, good = true;
				for (int v = 0; v < 4 && !stale; v++)
				{
					const size_t i = first + (a[v] - run.dst) / 3u;
					const uint32_t w0 = ram_peek(a[v]), w1 = ram_peek(a[v] + 1), w2 = ram_peek(a[v] + 2);
					uint32_t *raw = rp.pgw.data() + i * 3;
					if (rp.pgc[i]) { stale = raw[0] != w0 || raw[1] != w1 || raw[2] != w2; good = good && rp.pgc[i] == 1; continue; }
					raw[0] = w0; raw[1] = w1; raw[2] = w2;
					const double x = c3x_to_double(w0), y = c3x_to_double(w1), z = c3x_to_double(w2);
					const double f = std::fabs(x) < 1e6 && std::fabs(y) < 1e6 ? proj_factor(run.table, run.limit, z) : 0.0;
					float *out = rp.pgv.data() + i * 3, *scr = rp.pgs.data() + i * 2;
					if (f > 0.0) { out[0] = float((x - 256.0) / f); out[1] = float((y - 200.0) / f); out[2] = float(z); scr[0] = float(x); scr[1] = float(y); rp.pgc[i] = 1; }
					else { rp.pgc[i] = 2; good = false; }
				}
				if (stale) { run.rec = -1; continue; }
				if (!good) return false;
				grp1 = run.rec + 1;
				for (int v = 0; v < 4; v++) pt[v] = int16_t((a[v] - run.dst) / 3u);
				return true;
			}
			return false;
		}
		(void)obj;
		return false;
	}
	if (m_pg_slot_grp.size() < 0x1000 || m_or_fx.size() < 0x1000 || !rom_patches.depth_points) return false;
	int32_t px[4], py[4], slot[4];
	for (int k = 0; k < 4; k++)
	{
		const uint32_t a = m_cpu->reg(11 + k);
		slot[k] = offroad_slot(a);
		if (slot[k] < 0) return false;
		px[k] = int32_t(ram_peek(a)); py[k] = int32_t(ram_peek(a + 1));
	}
	int32_t grp = -1;
	for (int v = 0; v < 4; v++)
	{
		const int x = int16_t(q.dma[2 + v * 2]), y = int16_t(q.dma[3 + v * 2]);
		int best = px[v] == x && py[v] == y ? v : -1;
		for (int k = 0; k < 4 && best < 0; k++) if (px[k] == x && py[k] == y) best = k;
		if (best < 0) return false;
		const size_t at = size_t(slot[best]);
		// (the point must be the one the loop made: its exact place rounds down to the corner)
		if (m_pg_slot_grp[at] < 0 || std::floor(m_or_fx[at]) != float(x) || std::floor(m_or_fy[at]) != float(y)) return false;
		if (grp >= 0 && m_pg_slot_grp[at] != grp) return false;
		grp = m_pg_slot_grp[at];
		pt[v] = int16_t(m_pg_slot_pt[at]);
	}
	grp1 = grp + 1;
	return true;
}

// gpu_flush_quads: the batch that is about to be drawn goes into its page's record (its segments s0 to s1: all of them,
// but for half_record; only the last quads need to have tags)
void MidVUnit::interp_record_batch(RecPage &r, size_t s0, size_t s1)
{
	if (!r.valid) return;
	if (r.q.size() > 60000 || r.ovl.size() > 4000000)
	{
		// far more than a picture has: a page that is drawn on and on without being taken off the display (2D screens)
		r.clear(); r.valid = false;
		if (&r != &m_tw_rec && (m_gq_page & 1) == m_ip_page) m_ip_steps = 0;
		return;
	}
	s1 = std::min(s1, m_gseg.size());
	int q0 = int(m_gq.size()), q1 = q0;
	if (s0 == 0) q0 = 0;
	else for (size_t i = s0; i < s1; i++) if (m_gseg[i].kind == 0 || m_gseg[i].kind == 3) { q0 = m_gseg[i].first; break; }
	for (size_t i = s1; i < m_gseg.size(); i++) if (m_gseg[i].kind == 0 || m_gseg[i].kind == 3) { q1 = m_gseg[i].first; break; }
	const auto tag_of = [](const std::vector<GpuQuad> &q, const std::vector<QuadTag> &t, int i) { return t.end() - ptrdiff_t(std::min(q.size() - size_t(i), t.size())); };
	const int base = int(r.q.size()) - q0;
	r.q.insert(r.q.end(), m_gq.begin() + q0, m_gq.begin() + q1);
	r.tag.insert(r.tag.end(), tag_of(m_gq, m_gq_tag, q0), tag_of(m_gq, m_gq_tag, q1));
	r.cmd.push_back({5, base + q0, q1 - q0, 0, 0, 0, 0});
	for (size_t i = s0; i < s1; i++)
	{
		const GSeg &s = m_gseg[i];
		if (s.kind == 0) { r.cmd.push_back({0, base + s.first, s.count, 0, 0, 0, 0}); continue; }
		if (s.kind == 3) { r.cmd.push_back({6, base + s.first, s.count, s.obj, 0, 0, 0}); continue; }   // (plain quads, painted as a car that is tested: scene_depth)
		const std::vector<GpuQuad> &src = s.kind == 1 ? m_gs : m_gz;
		const std::vector<QuadTag> &tags = s.kind == 1 ? m_gs_tag : m_gz_tag;
		r.cmd.push_back({uint8_t(s.kind), int(r.q.size()), s.count, s.obj, 0, 0, 0});
		r.q.insert(r.q.end(), src.begin() + s.first, src.begin() + s.first + s.count);   // (a car's quads: zp is still the corners' depth)
		r.tag.insert(r.tag.end(), tag_of(src, tags, s.first), tag_of(src, tags, s.first + s.count));
	}
}

// gpu_sync_state: CPU-drawn rows that are about to be put on a page
void MidVUnit::interp_record_overlay(int pg, const uint16_t *layer, int first, int last, int l, int c, int r3)
{
	if (m_ovl_mirror.size() != 512u * 512u) m_ovl_mirror.assign(512u * 512u, 0);
	std::memcpy(m_ovl_mirror.data() + size_t(first) * 512, layer + size_t(first) * 512, size_t(last - first + 1) * 512 * sizeof(uint16_t));
	RecPage &r = m_rec[pg & 1];
	if (!r.valid || r.ovl.size() > 4000000) return;
	// (rows without a pixel are left out: World sends the whole layer every time)
	auto empty = [&](int y) { const uint16_t *row = layer + size_t(y) * 512; for (int x = 0; x < 512; x++) if (row[x] & 0x8000) return false; return true; };
	while (first <= last && empty(first)) first++;
	while (last >= first && empty(last)) last--;
	if (first > last) return;
	r.cmd.push_back({3, first, last - first + 1, uint32_t(r.ovl.size()), l, c, r3});
	r.ovl.insert(r.ovl.end(), layer + size_t(first) * 512, layer + size_t(last + 1) * 512);
}

// (a picture in between) the rows as they were sent, and nothing else of the layer
void MidVUnit::interp_overlay(const RecPage &r, const RecCmd &c)
{
	m_ip_layer.assign(512u * 512u, 0);
	std::memcpy(m_ip_layer.data() + size_t(c.first) * 512, r.ovl.data() + c.obj, size_t(c.count) * 512 * sizeof(uint16_t));
	m_gpu->set_overlay_offsets(c.a, c.b, c.c);
	m_gpu->upload_overlay(2, m_ip_layer.data(), 0, 511);
}

void MidVUnit::interp_record_margins(int pg)
{
	RecPage &r = m_rec[pg & 1];
	if (r.valid) r.cmd.push_back({4, 0, 0, 0, 0, 0, 0});
}

// Where each corner of each polygon of the picture on `page` was in the picture before (m_ip_from), and its depth
// there and now (m_ip_za, m_ip_zb). Called when the picture goes on display (interp_flip) - or a vblank earlier, when
// the game has sent it and waits for its turn (run_frame): the renderer is busy drawing it then, and this thread's
// time for the matching is free. In Cruis'n World at 8x with the longest draw distance the matching, the game's own
// work and the drawing of the picture in between all came one after the other in the same sixtieth of a second, and
// did not fit (the user, 28 November 2026: 48.7 frames a second in fullscreen).
void MidVUnit::interp_match(int page)
{
	struct Timed { MidVUnit &m; double t0; ~Timed() { const double d = perf_now_ms() - t0; m.interp_match_ms += d; m.interp_match_max = std::max(m.interp_match_max, d); m.interp_matches++; } } timed{*this, perf_now_ms()};
	RecPage &r = m_rec[page & 1];
	const size_t n = r.valid ? r.q.size() : 0;
	m_ip_m_page = page & 1; m_ip_m_n = n; m_ip_m_valid = true; m_ip_m_ok = false; m_ip_m_world = m_ip_m_found = 0;
	// which of the quads are shadows (1) and cars' (2: zp is the corners' depth)
	m_ip_kind.assign(n, 0);
	for (const RecCmd &c : r.cmd)
		if (c.kind == 1 || c.kind == 2) for (int i = c.first; i < c.first + c.count && size_t(i) < n; i++) m_ip_kind[size_t(i)] = c.kind;
	// The n-th polygon with a key. (That holds only while as many polygons have the key as in the picture before: a
	// polygon cut at the near plane comes as a different number of pieces from one picture to the next, and the n-th
	// piece is then another part of it - seen as a kerb's polygon across the whole road in one picture in between.)
	auto &now = m_ip_now; auto &occ = m_ip_occ;
	now.clear(); occ.clear();
	now.reserve(n);
	occ.reserve(n);
	// interp3d: this picture's groups are given the object they belong to (a polygon's tag has both), and each is
	// paired with the group of the picture before that has the same object and the same model - the first with the
	// first, should an object have two.
	m_ip_pg_pair.assign(r.pg.size(), -1);
	m_ip_pg_back.assign(m_ip_pg_prev.size(), -1);
	m_ip_pg_was.assign(r.pg.size(), ProjGroup{});
	m_ip_v2.clear();
	// (a paired group of points in the camera's space: its old points are kept, and the motion between the two fitted)
	auto keep_points = [&](size_t g) {
		const ProjGroup &now = r.pg[g];
		ProjGroup &was = m_ip_pg_was[g];
		if (!(now.kind & 16)) return;
		const size_t f0 = size_t(was.first), f1 = size_t(now.first), both = std::min<size_t>(was.n, now.n);
		if ((f0 + was.n) * 3 > m_ip_pgv_prev.size() || f0 + was.n > m_ip_pgc_prev.size() || (f1 + now.n) * 3 > r.pgv.size() || f1 + now.n > r.pgc.size()) { m_ip_pg_pair[g] = -1; return; }
		was.rigid = false;
		// (the points both pictures took, up to 24 of them, evenly: enough to read a motion from, whatever the model's size)
		size_t have = 0;
		for (size_t i = 0; i < both; i++) have += m_ip_pgc_prev[f0 + i] == 1 && r.pgc[f1 + i] == 1;
		if (have < 4) return;
		const size_t step = std::max<size_t>(1, have / 24);
		static thread_local std::vector<uint32_t> use;
		use.clear();
		size_t seen = 0;
		for (size_t i = 0; i < both; i++)
		{
			if (m_ip_pgc_prev[f0 + i] != 1 || r.pgc[f1 + i] != 1) continue;
			if (seen++ % step == 0) use.push_back(uint32_t(i));
		}
		const float *p0 = m_ip_pgv_prev.data() + f0 * 3, *p1 = r.pgv.data() + f1 * 3;
		double c0[3] = {0, 0, 0}, c1[3] = {0, 0, 0};
		for (const uint32_t i : use) for (int k = 0; k < 3; k++) { c0[k] += p0[size_t(i) * 3 + size_t(k)]; c1[k] += p1[size_t(i) * 3 + size_t(k)]; }
		const double used = double(use.size());
		for (int k = 0; k < 3; k++) { c0[k] /= used; c1[k] /= used; was.c0[k] = c0[k]; was.c1[k] = c1[k]; }
		// b = sum of (now) x (before), a = sum of (before) x (before), about the middles: the map is b / a
		double a[9] = {}, b[9] = {};
		for (const uint32_t i : use)
		{
			const double u[3] = {p0[size_t(i) * 3] - c0[0], p0[size_t(i) * 3 + 1] - c0[1], p0[size_t(i) * 3 + 2] - c0[2]}, v[3] = {p1[size_t(i) * 3] - c1[0], p1[size_t(i) * 3 + 1] - c1[1], p1[size_t(i) * 3 + 2] - c1[2]};
			for (int rr = 0; rr < 3; rr++) for (int cc = 0; cc < 3; cc++) { a[rr * 3 + cc] += u[rr] * u[cc]; b[rr * 3 + cc] += v[rr] * u[cc]; }
		}
		auto det3 = [](const double *x) { return x[0] * (x[4] * x[8] - x[5] * x[7]) - x[1] * (x[3] * x[8] - x[5] * x[6]) + x[2] * (x[3] * x[7] - x[4] * x[6]); };
		auto inv3 = [](const double *x, double det, double *o) {
			o[0] = (x[4] * x[8] - x[5] * x[7]) / det; o[1] = (x[2] * x[7] - x[1] * x[8]) / det; o[2] = (x[1] * x[5] - x[2] * x[4]) / det;
			o[3] = (x[5] * x[6] - x[3] * x[8]) / det; o[4] = (x[0] * x[8] - x[2] * x[6]) / det; o[5] = (x[2] * x[3] - x[0] * x[5]) / det;
			o[6] = (x[3] * x[7] - x[4] * x[6]) / det; o[7] = (x[1] * x[6] - x[0] * x[7]) / det; o[8] = (x[0] * x[4] - x[1] * x[3]) / det;
		};
		const double det = det3(a), tr = a[0] + a[4] + a[8];
		// (the points must span a space: a thing that is flat, or a line, has no motion that could be read from them)
		if (!(tr > 0) || !(det > 1e-4 * tr * tr * tr / 27.0)) return;
		double inv[9], m[9];
		inv3(a, det, inv);
		for (int rr = 0; rr < 3; rr++) for (int cc = 0; cc < 3; cc++) m[rr * 3 + cc] = b[rr * 3] * inv[cc] + b[rr * 3 + 1] * inv[3 + cc] + b[rr * 3 + 2] * inv[6 + cc];
		// (an object between two pictures is neither half nor twice its size, nor turned inside out)
		const double grow = det3(m);
		if (!(grow > 0.5 && grow < 2.0)) return;
		for (int k = 0; k < 9; k++) was.m[k] = m[k];
		inv3(m, grow, was.mi);
		was.rigid = true;
	};
	m_pb_v0 = &m_ip_pgv_prev; m_pb_s0 = &m_ip_pgs_prev; m_pb_c0 = &m_ip_pgc_prev;
	// tween: the polygons the game's drawing routine sent for this picture (tq0 .. tq1) are drawn by the game again for
	// the picture in between (tween_run) and need not be found in the picture before: they are given names nothing
	// has, as 2D pictures. What is left to find is the sky, the HUD and whatever else the routine does not draw.
	size_t tq0 = 0, tq1 = 0;
	if (tween && m_tw_entry != ~0u)
	{
		const TwSlot *slot = nullptr;
		for (const TwSlot &sl : m_tw_slot) if (sl.valid && !sl.open && sl.page == (page & 1) && sl.gen == m_tw_gen[page & 1] && (!slot || sl.serial > slot->serial)) slot = &sl;
		bool before = false;
		if (slot) for (const TwSlot &sl : m_tw_slot) before = before || (sl.valid && !sl.open && sl.serial + 1 == slot->serial && slot->frame - sl.frame <= 6);
		if (slot && before && size_t(slot->q1) <= n) { tq0 = size_t(slot->q0); tq1 = size_t(slot->q1); }
	}
	const bool tweened = tq1 > tq0;
	if (interp3d && !r.pg.empty() && !tweened)
	{
		for (size_t i = 0; i < n; i++)
			if (r.tag[i].grp1 > 0 && size_t(r.tag[i].grp1) <= r.pg.size() && !r.pg[size_t(r.tag[i].grp1) - 1].obj && !(r.pg[size_t(r.tag[i].grp1) - 1].kind & 32)) r.pg[size_t(r.tag[i].grp1) - 1].obj = r.tag[i].obj;
		if (m_ip_prev_valid)
		{
			static thread_local std::vector<std::pair<uint64_t, int32_t>> was;
			was.clear();
			for (size_t j = 0; j < m_ip_pg_prev.size(); j++)
				if (m_ip_pg_prev[j].obj) was.emplace_back(mix(mix(m_ip_pg_prev[j].obj, m_ip_pg_prev[j].src), (uint64_t(m_ip_pg_prev[j].ord) << 8) | m_ip_pg_prev[j].kind), int32_t(j));
			std::stable_sort(was.begin(), was.end(), [](const auto &l, const auto &rr) { return l.first < rr.first; });
			for (size_t g = 0; g < r.pg.size(); g++)
			{
				const ProjGroup &now = r.pg[g];
				if (!now.obj) continue;
				const uint64_t k = mix(mix(now.obj, now.src), (uint64_t(now.ord) << 8) | now.kind);
				for (auto it = std::lower_bound(was.begin(), was.end(), std::make_pair(k, int32_t(-1)), [](const auto &l, const auto &rr) { return l.first < rr.first; }); it != was.end() && it->first == k; ++it)
				{
					if (m_ip_pg_back[size_t(it->second)] >= 0 || m_ip_pg_prev[size_t(it->second)].n != now.n) continue;
					m_ip_pg_pair[g] = it->second; m_ip_pg_back[size_t(it->second)] = int32_t(g);
					m_ip_pg_was[g] = m_ip_pg_prev[size_t(it->second)];
					keep_points(g);
					break;
				}
			}
			// ...and an object whose model is another one in every picture - a flag in the wind - by the object alone:
			// its matrix is the object's, whichever shape it has just now.
			was.clear();
			for (size_t j = 0; j < m_ip_pg_prev.size(); j++)
				if (m_ip_pg_prev[j].obj && m_ip_pg_back[j] < 0) was.emplace_back(mix(m_ip_pg_prev[j].obj, m_ip_pg_prev[j].kind), int32_t(j));
			std::stable_sort(was.begin(), was.end(), [](const auto &l, const auto &rr) { return l.first < rr.first; });
			for (size_t g = 0; g < r.pg.size() && !was.empty(); g++)
			{
				const ProjGroup &now = r.pg[g];
				if (!now.obj || m_ip_pg_pair[g] >= 0) continue;
				const uint64_t k = mix(now.obj, now.kind);
				for (auto it = std::lower_bound(was.begin(), was.end(), std::make_pair(k, int32_t(-1)), [](const auto &l, const auto &rr) { return l.first < rr.first; }); it != was.end() && it->first == k; ++it)
				{
					if (m_ip_pg_back[size_t(it->second)] >= 0 || ((now.kind & 16) && m_ip_pg_prev[size_t(it->second)].n != now.n)) continue;
					m_ip_pg_pair[g] = it->second; m_ip_pg_back[size_t(it->second)] = int32_t(g);
					m_ip_pg_was[g] = m_ip_pg_prev[size_t(it->second)];
					keep_points(g);
					break;
				}
			}
			// A part that spins: a wheel. The games send the faces of a model that are turned to the camera, so the new
			// picture has the faces of the wheel as it stands NOW; turned back half a step, some of those look away and
			// the ones that would look this way were never sent - the tyres of every car were open or gone in every
			// picture in between (the user, 29 November 2026: "vor allem Raeder machen noch massive Probleme"; before
			// that the 2D way had the same fault for the same reason). Others interpolate each matrix of the hierarchy by
			// itself and can leave one out (Ship of Harkinian, RT64: a matrix whose turn is too large is not
			// interpolated, its parents still are). The same here: a part that has turned by more than kSpin between the
			// two pictures keeps the turn it has now, and is carried by the object it sits on - the largest part of the
			// same object that has not spun (Cruis'n USA, World: a car's body; the parts are runs of one model, and a
			// polygon's tag names the car for all of them). Without one it moves with its own place (Off Road
			// Challenge: a wheel is an object of its own, and its matrix has the axle's place).
			constexpr double kSpin = 0.9397;   // (cos 20 degrees: a tyre has eight to twelve sides)
			static thread_local std::vector<uint32_t> owner;
			static thread_local std::vector<uint8_t> spins;
			owner.assign(r.pg.size(), 0u); spins.assign(r.pg.size(), 0);
			bool any = false;
			for (size_t g = 0; g < r.pg.size(); g++)
			{
				if (m_ip_pg_pair[g] < 0 || (r.pg[g].kind & 4)) continue;
				const ProjGroup &now = r.pg[g], &was = m_ip_pg_was[g];
				double c = 2.0;
				if (now.kind & 16) { if (was.rigid) c = turn_cos(was.m); }
				else
				{
					// (the motion in the camera's space: now's matrix times the inverse of the one before)
					const double *a = was.m;
					const double d = a[0] * (a[4] * a[8] - a[5] * a[7]) - a[1] * (a[3] * a[8] - a[5] * a[6]) + a[2] * (a[3] * a[7] - a[4] * a[6]);
					if (std::fabs(d) > 1e-12)
					{
						const double v[9] = {(a[4] * a[8] - a[5] * a[7]) / d, (a[2] * a[7] - a[1] * a[8]) / d, (a[1] * a[5] - a[2] * a[4]) / d,
							(a[5] * a[6] - a[3] * a[8]) / d, (a[0] * a[8] - a[2] * a[6]) / d, (a[2] * a[3] - a[0] * a[5]) / d,
							(a[3] * a[7] - a[4] * a[6]) / d, (a[1] * a[6] - a[0] * a[7]) / d, (a[0] * a[4] - a[1] * a[3]) / d};
						double mm[9];
						for (int rr = 0; rr < 3; rr++) for (int cc = 0; cc < 3; cc++) mm[rr * 3 + cc] = now.m[rr * 3] * v[cc] + now.m[rr * 3 + 1] * v[3 + cc] + now.m[rr * 3 + 2] * v[6 + cc];
						c = turn_cos(mm);
					}
				}
				if (c < kSpin) { spins[g] = 1; any = true; }
			}
			if (any)
			{
				for (size_t i = 0; i < n; i++)
				{
					const int32_t g1 = r.tag[i].grp1;
					if (g1 > 0 && size_t(g1) <= r.pg.size() && !owner[size_t(g1) - 1]) owner[size_t(g1) - 1] = r.tag[i].obj;
				}
				for (size_t g = 0; g < r.pg.size(); g++)
				{
					if (!spins[g]) continue;
					ProjGroup &was = m_ip_pg_was[g];
					was.carried = true;
					m_i3_spun++;
					if (!(r.pg[g].kind & 16)) continue;
					int best = -1;
					for (size_t h = 0; h < r.pg.size() && owner[g]; h++)
						if (h != g && owner[h] == owner[g] && !spins[h] && m_ip_pg_pair[h] >= 0 && (r.pg[h].kind & 16) && m_ip_pg_was[h].rigid && !m_ip_pg_was[h].carried && (best < 0 || r.pg[h].n > r.pg[size_t(best)].n)) best = int(h);
					if (best >= 0)
					{
						const ProjGroup &by = m_ip_pg_was[size_t(best)];
						for (int k = 0; k < 9; k++) { was.m[k] = by.m[k]; was.mi[k] = by.mi[k]; }
						for (int k = 0; k < 3; k++) { was.c0[k] = by.c0[k]; was.c1[k] = by.c1[k]; }
						m_i3_carried++;
					}
					else
					{
						// (no body found: straight on with its own points' middle, as it is turned now)
						for (int k = 0; k < 9; k++) was.m[k] = was.mi[k] = (k % 4 == 0) ? 1.0 : 0.0;
					}
					was.rigid = true;
				}
			}
		}
	}
	auto &base = m_ip_base; auto &key = m_ip_key;
	m_ip_rank.assign(n, 0);
	{
		uint32_t place = 0;
		for (const RecCmd &c : r.cmd)
			if (c.kind <= 2 || c.kind == 6) for (int i = c.first; i < c.first + c.count && size_t(i) < n; i++) m_ip_rank[size_t(i)] = place++;
	}
	base.resize(n); key.resize(n);
	for (size_t i = 0; i < n; i++)
	{
		// (not the 2D pictures the routine sends - Off Road Challenge's draws the sky and the HUD too: those are
		// found as before, and the second run's are given their places, see tween_replay)
		base[i] = i >= tq0 && i < tq1 && !(r.tag[i].key & 1) ? ((mix(0x7E57ull + m_frame_count, i) & ~3ull) | 1) : r.tag[i].key;
		const uint32_t k = occ[base[i]]++;
		key[i] = (mix(base[i], k) & ~3ull) | (base[i] & 3);
		now.emplace(key[i], uint32_t(i));
	}
	// (tests, --interp3d-log 1) A polygon that is in both pictures: with its points projected by the matrix of the
	// picture before it must lie where that picture had it.
	if (interp3d_log)
	{
		for (size_t i = 0; i < n; i++)
		{
			if (base[i] & 1) continue;
			m_i3_quads++;
			const int32_t g1 = r.tag[i].grp1;
			if (g1 <= 0 || size_t(g1) > r.pg.size()) continue;
			m_i3_src++;
			if (m_ip_pg_pair[size_t(g1) - 1] < 0) continue;
			m_i3_paired++;
			const auto it = m_ip_prev.find(key[i]);
			if (it == m_ip_prev.end() || it->second >= m_ip_prev_q.size() || m_ip_prev_tag[it->second].grp1 != m_ip_pg_pair[size_t(g1) - 1] + 1) continue;
			// (the same polygon on the same points: a wheel's polygons are moved on from point to point to make it turn
			// - Cruis'n USA, Cruis'n World - and are then not what they were)
			bool same = true;
			for (int k = 0; k < 4; k++) same = same && m_ip_prev_tag[it->second].pt[k] == r.tag[i].pt[k];
			if (!same) { m_i3_other++; continue; }
			if (m_ip_pg_was[size_t(g1) - 1].carried) continue;   // (a spinning part is not put where it was: see above)
			float d[8]; double zt[4], zn[4];
			if (!proj_between(r.pg[size_t(g1) - 1], m_ip_pg_was[size_t(g1) - 1], r.pgv.data(), r.pgs.data(), r.tag[i].pt, 0.0f, d, zt, zn)) continue;
			double worst = 0;
			for (int k = 0; k < 8; k++) worst = std::max(worst, double(std::fabs(r.q[i].p[k] + d[k] - m_ip_prev_q[it->second].p[k])));
			m_i3_checked++; m_i3_err += worst; m_i3_max = std::max(m_i3_max, worst); m_i3_far += worst > 0.25;
		}
		if (m_frame_count >= m_i3_frame + 300)
		{
			fprintf(stderr, "INTERP3D f%llu polygons of the 3D world %llu: with a source %.1f %%, of a paired object %.1f %%; in both pictures on the same points %llu (on other points %llu), projected with the old matrix they lie %.4f pixels from where they were on average, %.3f at most, %llu farther than a quarter; spinning parts %llu, %llu of them carried by their object%c",
			        (unsigned long long)m_frame_count, (unsigned long long)m_i3_quads, m_i3_quads ? 100.0 * double(m_i3_src) / double(m_i3_quads) : 0.0, m_i3_quads ? 100.0 * double(m_i3_paired) / double(m_i3_quads) : 0.0,
			        (unsigned long long)m_i3_checked, (unsigned long long)m_i3_other, m_i3_checked ? m_i3_err / double(m_i3_checked) : 0.0, m_i3_max, (unsigned long long)m_i3_far, (unsigned long long)m_i3_spun, (unsigned long long)m_i3_carried, 10);
			m_i3_frame = m_frame_count; m_i3_quads = m_i3_src = m_i3_paired = m_i3_checked = m_i3_far = m_i3_other = m_i3_spun = m_i3_carried = 0; m_i3_err = m_i3_max = 0;
		}
	}
	// ...and the polygons by their picture alone: how many have it (first), and one of them (second)
	auto &pics = m_ip_pics;
	pics.clear();
	pics.reserve(n);
	for (size_t i = 0; i < n; i++)
		if (!(base[i] & 1) && quad_size(r.q[i].p) >= 96.0f) { auto &e = pics[picture_key(r.q[i])]; e.first++; e.second = uint32_t(i); }   // (the sky's panels are large)

	// ...and the outline of every object of the 3D world, over all its polygons
	auto &outline = m_ip_outline;
	outline.clear();
	for (size_t i = 0; i < n; i++)
	{
		if (base[i] & 1) continue;
		auto ins = outline.emplace(r.tag[i].obj, std::array<float, 4>{1e9f, 1e9f, -1e9f, -1e9f});
		std::array<float, 4> &o = ins.first->second;
		for (int k = 0; k < 8; k += 2)
		{
			o[0] = std::min(o[0], r.q[i].p[k]); o[1] = std::min(o[1], r.q[i].p[k + 1]);
			o[2] = std::max(o[2], r.q[i].p[k]); o[3] = std::max(o[3], r.q[i].p[k + 1]);
		}
	}
	// (tests, --interp-new 1: every object that is in this picture and was not in the one before - where, how large, how
	// opaque (the fade at the draw distance) and how deep)
	if (interp_log_new && m_ip_prev_valid)
		for (const auto &e : outline)
		{
			if (m_ip_prev_outline.count(e.first)) continue;
			float alpha = 0, z = 0; int quads = 0;
			for (size_t i = 0; i < n; i++)
				if (!(base[i] & 1) && r.tag[i].obj == e.first)
				{
					quads++;
					for (int k = 0; k < 4; k++) { alpha = std::max(alpha, r.q[i].zp[k]); z = std::max(z, r.tag[i].z[k]); }
				}
			fprintf(stderr, "IPN %llu obj %X quads %d box %.0f %.0f %.0f %.0f alpha %.2f z %.0f far %.0f on %u off %u words", (unsigned long long)m_frame_count, e.first, quads,
			        e.second[0], e.second[1], e.second[2], e.second[3], alpha, z, depth_far(), m_offroad ? m_ram0[0x11209] : 0u, m_offroad ? m_ram0[0x11207] : 0u);
			for (int k = -4; k < 12; k++) fprintf(stderr, " %X", ram_peek(e.first + uint32_t(k)));
			fprintf(stderr, "%c", 10);
		}
	size_t world = 0, found = 0;
	if (n && m_ip_prev_valid)
	{
		m_ip_from.assign(n, GpuQuad{});
		m_ip_za.assign(n, std::array<float, 4>{});
		m_ip_zb.assign(n, std::array<float, 4>{});
		m_ip_has.assign(n, 0);
		m_ip_src.assign(n, ~0u);
		std::vector<Sample> edge;   // found corners at the picture's edges, by where they were: for what has left the picture
		std::vector<Sample> edge_now;   // ...and by where they are: for what has come into it
		const float page_w = float(512 + 2 * m_wide), page_h = float(m_vis_h);
		// a corner of the new picture -> the way it came and its depth before and now
		using Way = IpWay;
		auto &moved = m_ip_moved;
		moved.clear();
		moved.reserve(n * 4);
		// An object: its found corners, how many of its found polygons turn on the screen, and its outline before and
		// now - of all its polygons, found or not (of the found ones alone it is not the same part of a turning wheel in
		// the two pictures: the wheels stood a few pixels off the trucks). `outlined`: it has one in both pictures, and
		// they are the same object's (an object's place in memory is taken by the next one).
		struct Obj
		{
			std::vector<Sample> s, k;   // (k: the corners with a way of its polygons that were not found)
			int rigid = 0, turning = 0, corners = 0;
			float miss = 0, stray = 1e30f;   // (stray: how far a polygon's middle may be from its place in the outline)
			bool rotor = false, outlined = false, need = false;   // (need: one of its polygons was not found, or turns)
			// solid: it moves as one (a car), and this is how: the way of a point at (x, y), a plane over its found corners
			bool solid = false;
			double fx = 0, fy = 0, fu = 0, fv = 0, fau = 0, fbu = 0, fav = 0, fbv = 0;
			void way(float x, float y, float &dx, float &dy) const
			{
				dx = float(fu + fau * (double(x) - fx) + fbu * (double(y) - fy));
				dy = float(fv + fav * (double(x) - fx) + fbv * (double(y) - fy));
			}
			float a0[2] = {1e9f, 1e9f}, a1[2] = {-1e9f, -1e9f}, b0[2] = {1e9f, 1e9f}, b1[2] = {-1e9f, -1e9f};
			// where a point of the outline was (one coordinate): the outline's place and size before for its place and size now
			float was_at(int c, float p) const
			{
				const float sb = b1[c] - b0[c], sa = a1[c] - a0[c];
				return sb > 2.0f ? a0[c] + (p - b0[c]) * sa / sb : p + 0.5f * ((a0[c] + a1[c]) - (b0[c] + b1[c]));
			}
		};
		IpMap<uint32_t, Obj> objs;
		objs.reserve(outline.size() + 1);   // (all of them are entered right here: a reference to one stays good)
		for (const auto &e : outline)
		{
			Obj &o = objs[e.first];
			const auto was = m_ip_prev_outline.find(e.first);
			if (was == m_ip_prev_outline.end()) continue;
			for (int c = 0; c < 2; c++) { o.a0[c] = was->second[size_t(c)]; o.a1[c] = was->second[size_t(c + 2)]; o.b0[c] = e.second[size_t(c)]; o.b1[c] = e.second[size_t(c + 2)]; }
			const float sa = (o.a1[0] - o.a0[0]) + (o.a1[1] - o.a0[1]), sb = (o.b1[0] - o.b0[0]) + (o.b1[1] - o.b0[1]);
			const float far_ = 0.5f * (std::fabs((o.a0[0] + o.a1[0]) - (o.b0[0] + o.b1[0])) + std::fabs((o.a0[1] + o.a1[1]) - (o.b0[1] + o.b1[1])));
			o.outlined = sa <= 2.0f * sb + 8.0f && sb <= 2.0f * sa + 8.0f && far_ <= std::max(48.0f, 0.5f * std::min(sa, sb) + 96.0f);
		}
		auto &ox = m_ip_ox;   // (each quad's object: its place in objs)
		ox.assign(n, 0);
		for (size_t i = 0; i < n; i++) if (!(base[i] & 1)) ox[i] = uint32_t(objs.find(r.tag[i].obj) - objs.begin());

		// 0. The pieces of cut polygons, by their places in the texture. The ground near the camera reaches behind it
		// and far beyond the screen, and the games cut such a polygon into pieces - in another way in every picture, as
		// the camera moves over it. Piece to piece (the n-th of a polygon's pieces to the n-th before) that only fits
		// while the cut stays the same; when it did not, the pieces were placed by estimate, and under the car the
		// road's lines stood 40 pixels off in every other picture, a strip of road lay over the car in front, or
		// stayed where the new picture has it (the user, 28 November 2026, after the gaps had been filled: "immer noch
		// jede Menge Glitches unter dem Auto. Deine Methode ist offensichtlich nicht sicher"). But every piece says
		// which part of the polygon it is: its corners' places in the polygon's texture. Where that place in the
		// texture was on the screen in the picture before is read from that picture's pieces of the same polygon -
		// the piece that holds it, or the nearest one continued - and that is exact however the polygon was cut.
		// The same when a polygon is cut in one picture and whole in the other: a car that comes close beside the
		// camera is sent whole, then cut, then whole again, and the two forms have different names (the cut ones
		// come from another loop of the game, and are no car to car_depth) - at each change the whole car was placed
		// by estimate, in its new pose (29 November 2026: 3.3 % of the picture in Cruis'n USA's start-of-the-way
		// test). The whole polygon of the picture before stands in for its pieces, and its pieces for it.
		std::vector<uint8_t> piece_used(m_ip_prev_q.size(), 0);
		{
			auto &head = m_ip_piece_head;
			auto &next = m_ip_piece_next;
			head.clear();
			next.assign(m_ip_prev_q.size(), ~0u);
			const bool kinds = m_ip_prev_kind.size() == m_ip_prev_q.size();
			for (size_t j = m_ip_prev_q.size(); j-- > 0;)
			{
				const uint64_t k = m_ip_prev_tag[j].key;
				if ((k & 1) || (kinds && (m_ip_prev_kind[j] == 1 || ((k & 2) && m_ip_prev_kind[j] != 0))) || (m_ip_prev_q[j].flags & 0x300) != 0x100) continue;
				const auto ins = head.emplace(k | 2, uint32_t(j));
				if (!ins.second) { next[j] = ins.first->second; ins.first->second = uint32_t(j); }
			}
			for (size_t i = 0; i < n && !head.empty(); i++)
			{
				if ((base[i] & 1) || m_ip_kind[i] == 1 || ((base[i] & 2) && m_ip_kind[i] != 0) || (r.q[i].flags & 0x300) != 0x100) continue;
				// (a whole polygon: only if the picture before had none of that name - then it may have had its pieces)
				if (!(base[i] & 2) && m_ip_prev_occ.find(base[i]) != m_ip_prev_occ.end()) continue;
				const auto h = head.find(base[i] | 2);
				if (h == head.end()) continue;
				// (...and a piece that finds only whole polygons: only if the picture before had no pieces of that name)
				if ((base[i] & 2) && !(m_ip_prev_tag[h->second].key & 2) && m_ip_prev_occ.find(base[i]) != m_ip_prev_occ.end()) continue;
				const GpuQuad &b = r.q[i];
				GpuQuad a = b;
				uint32_t first = ~0u;
				bool ok = true;
				for (int k = 0; k < 4 && ok; k++)
				{
					float least = 1e30f, x = 0, y = 0;
					uint32_t from = ~0u;
					for (uint32_t j = h->second; j != ~0u && least > 0; j = next[j])
					{
						const GpuQuad &q = m_ip_prev_q[j];
						float cs, ct;
						if (q.texbase != b.texbase || !quad_st(q.t, b.t[k * 2], b.t[k * 2 + 1], cs, ct)) continue;
						// (how far outside the piece, in pieces)
						const float out = std::max(0.0f, std::max(-cs, cs - 1.0f)) + std::max(0.0f, std::max(-ct, ct - 1.0f));
						if (out < least) { least = out; from = j; quad_at(q.p, cs, ct, x, y); }
					}
					ok = from != ~0u && least <= 2.0f;
					a.p[k * 2] = x; a.p[k * 2 + 1] = y;
					if (first == ~0u) first = from;
				}
				if (!ok) continue;
				// (still a polygon, facing the same way)
				const float fa = quad_area(a.p), fb = quad_area(b.p);
				if (fa * fb <= 0 || std::fabs(fa) < 0.04f * std::fabs(fb) || std::fabs(fa) > 25.0f * std::fabs(fb)) continue;
				float longest = 0;
				for (int k = 0; k < 8; k += 2) longest = std::max(longest, std::fabs(a.p[k] - b.p[k]) + std::fabs(a.p[k + 1] - b.p[k + 1]));
				if (longest > page_w) continue;   // (a corner continued far beyond its piece: not believed)
				m_ip_from[i] = a;
				m_ip_has[i] = 5;
				m_ip_src[i] = first;
				for (uint32_t j = h->second; j != ~0u; j = next[j]) piece_used[j] = 1;
			}
		}

		// 1. the polygons that are found
		struct Far { uint32_t i, from; GpuQuad a; std::array<float, 4> za; bool piece; };
		std::vector<Far> far_off;   // (found by name, but farther away than a polygon is believed to go: looked at again below)
		for (size_t i = 0; i < n; i++)
		{
			const bool is2d = (base[i] & 1) != 0, cut = (base[i] & 2) != 0;
			if (!is2d) world++;
			if (m_ip_has[i] == 5) continue;   // (a piece, placed above)
			const auto it = m_ip_prev.find(key[i]);
			uint32_t from = it != m_ip_prev.end() ? it->second : ~0u;
			bool by_picture = false;
			if (from != ~0u)
				if (const auto was = m_ip_prev_occ.find(base[i]); was == m_ip_prev_occ.end() || was->second != occ[base[i]]) from = ~0u;
			if (from == ~0u && !is2d && !cut && quad_size(r.q[i].p) >= 96.0f)
			{
				const uint64_t pk = picture_key(r.q[i]);
				const auto here = pics.find(pk), there = m_ip_prev_pics.find(pk);
				if (here != pics.end() && here->second.first == 1 && there != m_ip_prev_pics.end() && there->second.first == 1) { from = there->second.second; by_picture = true; }
			}
			if (from == ~0u) continue;
			GpuQuad a = m_ip_prev_q[from];
			std::array<float, 4> za{};
			for (int k = 0; k < 4; k++) za[size_t(k)] = m_ip_prev_tag[from].z[k];
			const GpuQuad &b = r.q[i];
			bool piece = cut;
			if (is2d)
			{
				bool same = true;
				for (int k = 0; k < 8 && same; k++) same = a.t[k] == b.t[k];
				if (!same) continue;
			}
			else
			{
				// The same polygon has the same places in the texture at its corners - as they are, or counted from another
				// corner. A piece of a cut polygon has nearly the same: the cut falls a little further along the edges.
				// Of the turns that fit, the one that moves the corners least.
				int turn = -1; bool exact = false; float least = 1e30f;
				const bool textured = (b.flags & 0x300) == 0x100;
				for (int rot = 0; rot < 4; rot++)
				{
					float uv = 0, pos = 0;
					for (int k = 0; k < 4; k++)
					{
						const int j = (k + rot) & 3;
						uv = std::max(uv, std::fabs(a.t[j * 2] - b.t[k * 2]) + std::fabs(a.t[j * 2 + 1] - b.t[k * 2 + 1]));
						pos += std::fabs(a.p[j * 2] - b.p[k * 2]) + std::fabs(a.p[j * 2 + 1] - b.p[k * 2 + 1]);
					}
					const bool ex = uv == 0;
					if (!ex && (!textured || uv > 48.0f)) continue;
					if (turn < 0 || (ex && !exact) || (ex == exact && pos < least)) { turn = rot; exact = ex; least = pos; }
				}
				if (turn < 0) continue;
				if (!exact) piece = true;
				if (turn)
				{
					const GpuQuad o = a; const std::array<float, 4> oz = za;
					for (int k = 0; k < 4; k++)
					{
						const int j = (k + turn) & 3;
						a.p[k * 2] = o.p[j * 2]; a.p[k * 2 + 1] = o.p[j * 2 + 1]; a.t[k * 2] = o.t[j * 2]; a.t[k * 2 + 1] = o.t[j * 2 + 1];
						a.zp[k] = o.zp[j]; za[size_t(k)] = oz[size_t(j)];
					}
				}
			}
			// (No farther than twice its size, and not much farther than half of it for a large one: an object's place in
			// memory is taken by the next object of the same model - seen in Off Road Challenge's attract mode, a blue
			// polygon at the picture's left edge found 490 pixels to the right, in the foreground for one picture.)
			const float size = std::max(16.0f, std::min(quad_size(a.p), quad_size(b.p)));
			// What comes right at the camera: a tree beside the road that one drives through fills the picture one picture
			// after it was a third of it - its corners go many times its old size, and it was not believed: the tree stood
			// there in full a sixtieth of a second early, or was missing on its way out (found with the wheel thrown from
			// side to side, 29 November 2026: a quarter of the picture wrong in Cruis'n USA; the user's spin). A whole
			// polygon that has kept its shape and grown by a quarter or more, its middle not farther away than it is large
			// now, is the same one. Grown only: the record of an object taken by the next one of its model (above) holds
			// one that has just come into view, far away and small.
			bool grown = false;
			if (!is2d && !piece && !by_picture)
			{
				const float sa = quad_size(a.p), sb = quad_size(b.p);
				if (sa >= 8.0f && sb >= 1.25f * sa)
				{
					float ca[2] = {0, 0}, cb[2] = {0, 0}, worst = 0;
					for (int k = 0; k < 8; k++) { ca[k & 1] += 0.25f * a.p[k]; cb[k & 1] += 0.25f * b.p[k]; }
					for (int k = 0; k < 8; k += 2) worst = std::max(worst, std::fabs((b.p[k] - cb[0]) - (a.p[k] - ca[0]) * sb / sa) + std::fabs((b.p[k + 1] - cb[1]) - (a.p[k + 1] - ca[1]) * sb / sa));
					grown = worst <= 0.12f * sb && std::fabs(cb[0] - ca[0]) + std::fabs(cb[1] - ca[1]) <= 0.75f * sb;
				}
			}
			if (!grown && !moves_as_one(a.p, b.p, is2d ? size / 3.0f : std::max(std::min(2.0f * size, 0.5f * size + 96.0f), 48.0f), size))
			{
				if (!is2d && !by_picture && far_off.size() < 2000) far_off.push_back({uint32_t(i), from, a, za, piece});
				continue;
			}
			m_ip_src[i] = from;
			if (is2d) { m_ip_from[i] = a; m_ip_has[i] = 1; continue; }
			// (what was found, for the next step: where it comes from, and the depth there)
			m_ip_from[i] = a;
			m_ip_za[i] = za;
			const bool turning = !piece && turns(a.p, b.p);
			m_ip_has[i] = turning ? 4 : by_picture ? 3 : piece ? 5 : 1;
			if (piece) continue;
			Obj &o = objs.items[ox[i]].second;
			(turning ? o.turning : o.rigid)++;
		}
		// 1b. Objects under another name. The Cruis'n games keep what stands on the road - barriers, barrels, cones - in
		// records they hand out anew, so such an object has another name in every picture and none of its polygons was
		// found; placed by estimate, as the ground under it goes, it stood a few pixels off in every other picture
		// (the user, 28 November 2026: objects at the roadside "warpen oder wobbeln"). But it is drawn from the same
		// model: its polygons have the same pictures (texture, palette, corners in the texture). For an object none
		// of whose polygons was found: the object of the picture before that has polygons with those pictures, was not
		// used for anything else, is of like size and lies nearest to where this one should have been - as the found
		// polygons around it went (flow).
		{
			std::vector<uint8_t> taken(m_ip_prev_q.size(), 0);
			std::vector<Sample> flow;
			for (size_t i = 0; i < n; i++)
			{
				if (m_ip_src[i] == ~0u) continue;
				if (!(base[i] & 1) && m_ip_kind[i] == 0 && m_ip_has[i] == 1 && (i & 3) == 0 && flow.size() < 4000)
					flow.push_back({r.q[i].p[0], r.q[i].p[1], r.q[i].p[0] - m_ip_from[i].p[0], r.q[i].p[1] - m_ip_from[i].p[1]});
			}
			// A polygon found by its name but farther away than step 1 believes: what stands at the roadside near the
			// camera goes 100 pixels and more from one picture to the next at speed - a barrier 60 pixels wide - and was
			// then not believed, placed by estimate and a few pixels off (the same "wobble"). It is believed after all
			// if it went as the found polygons around it did.
			for (const Far &c : far_off)
			{
				if (flow.empty() || m_ip_has[c.i]) continue;
				const GpuQuad &b = r.q[c.i];
				float fx = 0, fy = 0, cx = 0, cy = 0, wx = 0, wy = 0;
				for (int k = 0; k < 8; k += 2) { cx += 0.25f * b.p[k]; cy += 0.25f * b.p[k + 1]; wx += 0.25f * (b.p[k] - c.a.p[k]); wy += 0.25f * (b.p[k + 1] - c.a.p[k + 1]); }
				way_from(flow, std::clamp(cx, 0.0f, page_w), std::clamp(cy, 0.0f, page_h), fx, fy);
				const float go = std::fabs(fx) + std::fabs(fy), size = std::max(16.0f, std::min(quad_size(c.a.p), quad_size(b.p)));
				if (std::fabs(wx - fx) + std::fabs(wy - fy) > 0.45f * go + 16.0f || !moves_as_one(c.a.p, b.p, 2.0f * go + 64.0f, size)) continue;
				m_ip_src[c.i] = c.from;
				m_ip_from[c.i] = c.a;
				m_ip_za[c.i] = c.za;
				m_ip_has[c.i] = c.piece ? 5 : 1;
				if (!c.piece) objs.items[ox[c.i]].second.rigid++;
			}
			// ...or if the whole object went that way. A car right beside the camera is as large as half the picture and
			// goes hundreds of pixels from one picture to the next - not as the road around it goes, so the rule above
			// does not take it, and it stood in the picture in between in its new pose, shifted as a whole: for a
			// sixtieth of a second another view of the car (the largest fault of the start-of-the-way test in Cruis'n
			// USA, 29 November 2026: 3.3 % of the picture). Polygons of one object, found by their names, that go the
			// same way within a third of the object's size are believed - if that way is shorter than the object is
			// large (the record of an object taken by the next one of the same model, see above, is a small thing
			// found far away).
			// Not in Off Road Challenge: there an object's place in memory taken by the next one of its model is also a
			// whole large object found not far away - the banners along the track, one "EXTREME" after the other; believed,
			// a banner stood twice in the picture for a sixtieth of a second (Mojave: 0.44 % against 0.40 % without; the
			// way's direction does not tell the two apart, tried). Measured in nine scenes: Cruis'n World 0.41 % -> 0.35 %
			// and 0.17 % -> 0.14 %, nothing lost in Cruis'n USA.
			for (size_t f0 = 0; f0 < far_off.size() && !m_offroad;)
			{
				size_t f1 = f0 + 1;
				while (f1 < far_off.size() && ox[far_off[f1].i] == ox[far_off[f0].i]) f1++;
				const size_t first = f0, end = f1;
				f0 = f1;
				std::vector<float> wx, wy;
				float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
				for (size_t f = first; f < end; f++)
				{
					const Far &c = far_off[f];
					if (m_ip_has[c.i] || c.piece) continue;   // (not the pieces of a cut polygon: the n-th piece is another part of it in every picture)
					const GpuQuad &b = r.q[c.i];
					float x = 0, y = 0;
					for (int k = 0; k < 8; k += 2)
					{
						x += 0.25f * (b.p[k] - c.a.p[k]); y += 0.25f * (b.p[k + 1] - c.a.p[k + 1]);
						box[0] = std::min(box[0], b.p[k]); box[1] = std::min(box[1], b.p[k + 1]); box[2] = std::max(box[2], b.p[k]); box[3] = std::max(box[3], b.p[k + 1]);
					}
					wx.push_back(x); wy.push_back(y);
				}
				if (wx.size() < 3) continue;
				std::vector<float> sx = wx, sy = wy;
				std::nth_element(sx.begin(), sx.begin() + sx.size() / 2, sx.end());
				std::nth_element(sy.begin(), sy.begin() + sy.size() / 2, sy.end());
				const float mx = sx[sx.size() / 2], my = sy[sy.size() / 2], go = std::fabs(mx) + std::fabs(my), whole = (box[2] - box[0]) + (box[3] - box[1]);
				if (go > 0.9f * whole) continue;

				size_t at = 0;
				for (size_t f = first; f < end; f++)
				{
					const Far &c = far_off[f];
					if (m_ip_has[c.i] || c.piece) continue;   // (not the pieces of a cut polygon: the n-th piece is another part of it in every picture)
					const size_t w = at++;
					const GpuQuad &b = r.q[c.i];
					const float size = std::max(16.0f, std::min(quad_size(c.a.p), quad_size(b.p)));
					if (std::fabs(wx[w] - mx) + std::fabs(wy[w] - my) > 0.35f * whole + 16.0f || !moves_as_one(c.a.p, b.p, go + 0.5f * whole + 64.0f, size)) continue;
					m_ip_src[c.i] = c.from;
					m_ip_from[c.i] = c.a;
					m_ip_za[c.i] = c.za;
					const bool turning = !c.piece && turns(c.a.p, b.p);
					m_ip_has[c.i] = c.piece ? 5 : turning ? 4 : 1;
					if (!c.piece) (turning ? objs.items[ox[c.i]].second.turning : objs.items[ox[c.i]].second.rigid)++;
				}
			}
			for (size_t i = 0; i < n; i++) if (m_ip_src[i] != ~0u) taken[m_ip_src[i]] = 1;
			for (size_t j = 0; j < piece_used.size(); j++) if (piece_used[j]) taken[j] = 1;
			auto &head = m_ip_model_head;
			auto &next = m_ip_model_next;
			head.clear();
			next.assign(m_ip_prev_q.size(), ~0u);
			const bool kinds = m_ip_prev_kind.size() == m_ip_prev_q.size();
			for (size_t j = m_ip_prev_q.size(); j-- > 0;)
			{
				if (taken[j] || (m_ip_prev_tag[j].key & 3) || (kinds && m_ip_prev_kind[j] == 1) || (m_ip_prev_q[j].flags & 0x300) != 0x100) continue;
				const auto ins = head.emplace(picture_key(m_ip_prev_q[j]), uint32_t(j));
				if (!ins.second) { next[j] = ins.first->second; ins.first->second = uint32_t(j); }
			}
			for (size_t f = 0; f < n && !head.empty() && !flow.empty();)
			{
				size_t e = f + 1;
				while (e < n && r.tag[e].obj == r.tag[f].obj && m_ip_kind[e] == m_ip_kind[f] && !((base[e] ^ base[f]) & 3)) e++;
				const size_t first = f, count = e - f;
				f = e;
				if ((base[first] & 3) || m_ip_kind[first] == 1 || count > 400) continue;
				bool none = true;
				float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
				for (size_t i = first; i < e; i++)
				{
					none = none && !m_ip_has[i];
					for (int k = 0; k < 8; k += 2) { box[0] = std::min(box[0], r.q[i].p[k]); box[1] = std::min(box[1], r.q[i].p[k + 1]); box[2] = std::max(box[2], r.q[i].p[k]); box[3] = std::max(box[3], r.q[i].p[k + 1]); }
				}
				if (!none) continue;   // (...also when its name was there before: the record was another object's then)
				const float size = (box[2] - box[0]) + (box[3] - box[1]), cx = 0.5f * (box[0] + box[2]), cy = 0.5f * (box[1] + box[3]);
				if (size < 6.0f || size > 30000.0f || box[2] < 0 || box[0] > page_w || box[3] < 0 || box[1] > page_h) continue;
				float dx = 0, dy = 0;
				way_from(flow, std::clamp(cx, 0.0f, page_w), std::clamp(cy, 0.0f, page_h), dx, dy);
				// the objects of the picture before that have such polygons: how many, and how far from the expected place
				struct Cand { uint32_t obj; int votes; };
				Cand cand[12]; int cands = 0;
				for (size_t i = first; i < e; i++)
				{
					if ((r.q[i].flags & 0x300) != 0x100) continue;
					const auto h = head.find(picture_key(r.q[i]));
					if (h == head.end()) continue;
					for (uint32_t j = h->second; j != ~0u; j = next[j])
					{
						if (taken[j]) continue;
						const uint32_t o = m_ip_prev_tag[j].obj;
						int c = 0;
						while (c < cands && cand[c].obj != o) c++;
						if (c == cands) { if (cands == 12) continue; cand[cands++] = {o, 0}; }
						cand[c].votes++;
					}
				}
				uint32_t best = 0; float least = 1e30f;
				// (What comes right at the camera - a tree beside the road that one drives through - is many times as large as
				// in the picture before, and larger than anything the rule of like size and place is for; unknown, it stood
				// there in full a sixtieth of a second early: a quarter of the picture wrong in Cruis'n USA with the wheel
				// thrown from side to side, 29 November 2026; the user's spin. Such an object was the largest of its model in
				// the picture before, and lay where the large one lies now.)
				uint32_t grown = 0; float largest = 0;
				for (int c = 0; c < cands; c++)
				{
					const auto was = m_ip_prev_outline.find(cand[c].obj);
					if (was == m_ip_prev_outline.end() || cand[c].votes * 2 < int(std::min<size_t>(count, 8))) continue;
					const float sz = (was->second[2] - was->second[0]) + (was->second[3] - was->second[1]);
					const float wx = 0.5f * (was->second[0] + was->second[2]), wy = 0.5f * (was->second[1] + was->second[3]);
					if (sz >= 0.08f * size && sz < 0.45f * size && sz > largest && wx >= box[0] - 0.25f * (box[2] - box[0]) && wx <= box[2] + 0.25f * (box[2] - box[0]) && wy >= box[1] - 0.25f * (box[3] - box[1]) && wy <= box[3] + 0.25f * (box[3] - box[1])) { largest = sz; grown = cand[c].obj; }
					if (size > 900.0f || sz < 0.45f * size || sz > 1.5f * size + 8.0f) continue;
					const float off = std::fabs(wx - (cx - dx)) + std::fabs(wy - (cy - dy));
					if (off < least) { least = off; best = cand[c].obj; }
				}
				if (least > std::max(24.0f, 0.5f * (std::fabs(dx) + std::fabs(dy)) + 0.35f * size))
				{
					if (largest <= 0) continue;
					best = grown;
				}
				for (size_t i = first; i < e; i++)
				{
					if ((r.q[i].flags & 0x300) != 0x100) continue;
					const auto h = head.find(picture_key(r.q[i]));
					if (h == head.end()) continue;
					for (uint32_t j = h->second; j != ~0u; j = next[j])
					{
						if (taken[j] || m_ip_prev_tag[j].obj != best) continue;
						taken[j] = 1;
						m_ip_from[i] = m_ip_prev_q[j];
						for (int k = 0; k < 4; k++) m_ip_za[i][size_t(k)] = m_ip_prev_tag[j].z[k];
						m_ip_src[i] = j;
						m_ip_has[i] = 1;
						break;
					}
				}
			}
			// 1c. Large things right at the camera, by their texture. A tree one drives through is cut by the game in one
			// picture and whole in the next, under another name each time (Cruis'n games), many times as large as before:
			// neither its name nor its polygons' pictures (the cut ones have other corners in the texture) nor a like size
			// finds it, and it stood in the picture in full a sixtieth of a second early (the wheel thrown from side to
			// side, 29 November 2026: a quarter of the picture wrong; the user's spin). For an object of 200 pixels and
			// more nothing of which was found: the largest object of the picture before that has polygons with its
			// texture, is not larger than it, was used for nothing else and lay where it lies now. Its polygons' corners
			// are then placed as the pieces of a cut polygon are (step 0): where that place in the texture was on the
			// screen.
			{
				auto loose = [](const GpuQuad &g) { return (uint64_t(g.texbase & 0xffffu) << 16) | (g.pixdata & 0xffffu); };
				IpMap<uint64_t, uint32_t> thead;
				std::vector<uint32_t> tnext(m_ip_prev_q.size(), ~0u);
				const bool kinds = m_ip_prev_kind.size() == m_ip_prev_q.size();
				bool built = false;
				for (size_t f = 0; f < n;)
				{
					size_t e = f + 1;
					while (e < n && r.tag[e].obj == r.tag[f].obj && m_ip_kind[e] == m_ip_kind[f] && !((base[e] ^ base[f]) & 1)) e++;
					const size_t first = f;
					f = e;
					if ((base[first] & 1) || m_ip_kind[first] != 0 || e - first > 8) continue;   // (a thing of a few polygons: the verge's pieces taken for each other lay over the road, Cruis'n USA track 6)
					bool none = true;
					float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
					for (size_t i = first; i < e; i++)
					{
						none = none && !m_ip_has[i] && (r.q[i].flags & 0xB00) == 0x900;   // (textured, with see-through texels: a cut-out picture - a tree, a sign - not the ground, whose pieces taken for each other lay over the road, Cruis'n USA track 6)
						for (int k = 0; k < 8; k += 2) { box[0] = std::min(box[0], r.q[i].p[k]); box[1] = std::min(box[1], r.q[i].p[k + 1]); box[2] = std::max(box[2], r.q[i].p[k]); box[3] = std::max(box[3], r.q[i].p[k + 1]); }
					}
					const float size = (box[2] - box[0]) + (box[3] - box[1]);
					if (!none || size < 200.0f || size > 30000.0f || box[2] < 0 || box[0] > page_w || box[3] < 0 || box[1] > page_h) continue;
					if (!built)
					{
						built = true;
						for (size_t j = m_ip_prev_q.size(); j-- > 0;)
						{
							if (taken[j] || piece_used[j] || (m_ip_prev_tag[j].key & 1) || (kinds && m_ip_prev_kind[j] != 0) || (m_ip_prev_q[j].flags & 0x300) != 0x100) continue;
							const auto ins = thead.emplace(loose(m_ip_prev_q[j]), uint32_t(j));
							if (!ins.second) { tnext[j] = ins.first->second; ins.first->second = uint32_t(j); }
						}
					}
					const auto h = thead.find(loose(r.q[first]));
					if (h == thead.end()) continue;
					uint32_t best = 0;
					float largest = 0;
					for (uint32_t j = h->second; j != ~0u; j = tnext[j])
					{
						if (taken[j] || piece_used[j]) continue;
						const auto was = m_ip_prev_outline.find(m_ip_prev_tag[j].obj);
						if (was == m_ip_prev_outline.end()) continue;
						const float sz = (was->second[2] - was->second[0]) + (was->second[3] - was->second[1]);
						const float wx = 0.5f * (was->second[0] + was->second[2]), wy = 0.5f * (was->second[1] + was->second[3]);
						if (sz < 0.08f * size || sz > 1.5f * size || sz <= largest) continue;
						if (wx < box[0] - 0.25f * (box[2] - box[0]) || wx > box[2] + 0.25f * (box[2] - box[0]) || wy < box[1] - 0.25f * (box[3] - box[1]) || wy > box[3] + 0.25f * (box[3] - box[1])) continue;
						// (a thing that stood in the picture: not the ground's cut polygons, which reach thousands of pixels beyond it
						// and share their textures with each other - one of those taken for another covered the sky in Cruis'n World)
						// (...unless both are a thing of a few polygons - a tree, a sign: one picture on a board, cut or not)
						int parts = 0;
						for (uint32_t jj = h->second; jj != ~0u && parts <= 8; jj = tnext[jj]) parts += m_ip_prev_tag[jj].obj == m_ip_prev_tag[j].obj;
						if (parts > 8) continue;
						if ((was->second[0] < -page_w || was->second[2] > 2.0f * page_w || was->second[1] < -2.0f * page_h || was->second[3] > 3.0f * page_h) && (parts > 4 || e - first > 4)) continue;
						largest = sz; best = m_ip_prev_tag[j].obj;
					}
					if (largest <= 0) continue;
					const std::array<float, 4> ob = m_ip_prev_outline.find(best)->second;
					bool any = false;
					for (size_t i = first; i < e; i++)
					{
						const GpuQuad &b = r.q[i];
						const auto hh = thead.find(loose(b));
						if (hh == thead.end()) continue;
						GpuQuad a = b;
						uint32_t src = ~0u;
						bool ok = true;
						for (int k = 0; k < 4 && ok; k++)
						{
							float least = 1e30f, x = 0, y = 0;
							uint32_t from = ~0u;
							for (uint32_t j = hh->second; j != ~0u && least > 0; j = tnext[j])
							{
								const GpuQuad &q = m_ip_prev_q[j];
								float cs, ct;
								if (m_ip_prev_tag[j].obj != best || taken[j] || !quad_st(q.t, b.t[k * 2], b.t[k * 2 + 1], cs, ct)) continue;
								const float out = std::max(0.0f, std::max(-cs, cs - 1.0f)) + std::max(0.0f, std::max(-ct, ct - 1.0f));
								if (out < least) { least = out; from = j; quad_at(q.p, cs, ct, x, y); }
							}
							// (...and inside what that object covered, or nearly: objects share their textures - the guard rail's
							// segments, the road's strips - and a corner continued from the wrong one lay anywhere; unchecked, a
							// segment of guard rail filled a third of the picture in Cruis'n World for one picture in between)
							ok = from != ~0u && least <= 0.5f && x >= ob[0] - 0.25f * (ob[2] - ob[0]) - 16.0f && x <= ob[2] + 0.25f * (ob[2] - ob[0]) + 16.0f && y >= ob[1] - 0.25f * (ob[3] - ob[1]) - 16.0f && y <= ob[3] + 0.25f * (ob[3] - ob[1]) + 16.0f;
							a.p[k * 2] = x; a.p[k * 2 + 1] = y;
							if (src == ~0u) src = from;
						}
						if (!ok) continue;
						const float fa = quad_area(a.p), fb = quad_area(b.p);
						if (fa * fb <= 0 || std::fabs(fa) < 0.004f * std::fabs(fb) || std::fabs(fa) > 1.5f * std::fabs(fb)) continue;
						m_ip_from[i] = a;
						m_ip_has[i] = 5;
						m_ip_src[i] = src;
						any = true;
					}
					if (any) for (size_t j = 0; j < m_ip_prev_q.size(); j++) if (m_ip_prev_tag[j].obj == best && !(m_ip_prev_tag[j].key & 1)) piece_used[j] = 1;
				}
			}
		}

		// Which objects turn. An object that only comes nearer or passes by keeps its outline: every corner is, before,
		// where the outline's move and growth put it (was_at). The corners of one that turns in itself are not - a
		// truck's wheel is a dozen polygons a few pixels large, and its tread goes round inside an outline that stays
		// the same. If the corners miss those places by more than a tenth of the object's size (and a pixel and a
		// half) on average, or half of its polygons turn on the screen, none of them is moved corner by corner.
		for (size_t i = 0; i < n; i++)
		{
			if ((base[i] & 1) || (m_ip_has[i] != 1 && m_ip_has[i] != 3 && m_ip_has[i] != 4)) continue;
			Obj &o = objs.items[ox[i]].second;
			if (!o.outlined) continue;
			const GpuQuad &a = m_ip_from[i], &b = r.q[i];
			for (int k = 0; k < 8; k += 2) { o.miss += std::fabs(a.p[k] - o.was_at(0, b.p[k])) + std::fabs(a.p[k + 1] - o.was_at(1, b.p[k + 1])); o.corners++; }
		}
		for (auto &e : objs)
		{
			Obj &o = e.second;
			const float size = (o.b1[0] - o.b0[0]) + (o.b1[1] - o.b0[1]);
			// (Only what can be a wheel: a piece of ground near the camera changes its shape with the perspective as well -
			// El Paso's ground was taken for one, moved by its outline, and a blue line opened beside it.)
			// (...and by its corners' places only what is as small as a wheel: a car near by that turns a little from one
			// picture to the next misses those places as well, and its polygons are right to go corner by corner.)
			o.rotor = o.outlined && size <= 400.0f && ((o.turning >= 2 && o.turning * 2 >= o.rigid) || (size <= 160.0f && o.corners >= 8 && o.miss / float(o.corners) > std::max(1.5f, 0.1f * size)));
		}
		// A part that turns inside an object that does not: a truck further away is one object, wheels and all. Where
		// nearly all of an object's polygons keep their place in its outline (half of them to within a pixel or so),
		// the few that do not are such a part, and are not moved corner by corner either.
		{
			IpMap<uint32_t, std::vector<float>> off;
			off.reserve(outline.size() + 1);
			auto strays = [&](size_t i, const Obj &o) {
				const GpuQuad &a = m_ip_from[i], &b = r.q[i];
				float ax = 0, ay = 0, bx = 0, by = 0;
				for (int k = 0; k < 8; k += 2) { ax += a.p[k] * 0.25f; ay += a.p[k + 1] * 0.25f; bx += b.p[k] * 0.25f; by += b.p[k + 1] * 0.25f; }
				return std::fabs(ax - o.was_at(0, bx)) + std::fabs(ay - o.was_at(1, by));
			};
			for (size_t i = 0; i < n; i++)
			{
				if ((base[i] & 1) || (m_ip_has[i] != 1 && m_ip_has[i] != 3)) continue;
				const Obj &o = objs.items[ox[i]].second;
				if (o.outlined && !o.rotor && (o.b1[0] - o.b0[0]) + (o.b1[1] - o.b0[1]) <= 600.0f) off[r.tag[i].obj].push_back(strays(i, o));
			}
			for (auto &e : off)
			{
				Obj &o = objs[e.first];
				std::vector<float> &v = e.second;
				if (v.size() < 6) { o.stray = 1e30f; continue; }
				std::nth_element(v.begin(), v.begin() + ptrdiff_t(v.size() / 2), v.end());
				const float median = v[v.size() / 2], size = (o.b1[0] - o.b0[0]) + (o.b1[1] - o.b0[1]);
				o.stray = median <= 0.75f + 0.01f * size ? std::max(1.25f, 3.0f * median + 0.02f * size) : 1e30f;
			}
			for (size_t i = 0; i < n; i++)
			{
				if ((base[i] & 1) || (m_ip_has[i] != 1 && m_ip_has[i] != 3)) continue;
				const Obj &o = objs.items[ox[i]].second;
				if (o.outlined && !o.rotor && strays(i, o) > o.stray) m_ip_has[i] = 4;
			}
		}
		for (size_t i = 0; i < n; i++)
			if (!(base[i] & 1) && (m_ip_has[i] == 0 || m_ip_has[i] == 4)) objs.items[ox[i]].second.need = true;
		// the found polygons that go corner by corner: every corner's way
		for (size_t i = 0; i < n; i++)
		{
			if ((base[i] & 1) || (m_ip_has[i] != 1 && m_ip_has[i] != 3 && m_ip_has[i] != 5)) continue;
			const bool piece = m_ip_has[i] == 5, by_picture = m_ip_has[i] == 3;
			Obj *o = piece ? nullptr : &objs.items[ox[i]].second;
			if (o && o->rotor) { m_ip_has[i] = 4; continue; }
			GpuQuad a = m_ip_from[i];
			const std::array<float, 4> za = m_ip_za[i];
			const GpuQuad &b = r.q[i];
			found++;
			for (int k = 0; k < 4; k++)
			{
				float dx = b.p[k * 2] - a.p[k * 2], dy = b.p[k * 2 + 1] - a.p[k * 2 + 1];
				float z0 = piece ? 0.0f : za[size_t(k)], z1 = piece ? 0.0f : r.tag[i].z[k];
				if (!(z0 > 0) || !(z1 > 0)) z0 = z1 = 0;
				// A corner at this place that has its way already: the same corner of a neighbour (its way is the same but
				// for a pixel of rounding, its depth the same) - taken, so that the two polygons stay joined. Another
				// corner altogether - something in front of or behind this one that happens to lie on the same pixel -
				// has another way or another depth, and this one keeps its own. (With the depth not compared, a far truck's
				// corners took the depth of the banners behind them, and its texture was laid on askew.)
				const auto ins = moved.emplace(corner_key(b.p[k * 2], b.p[k * 2 + 1]), Way{dx, dy, z0, z1});
				if (!ins.second)
				{
					Way &w = ins.first->second;
					const bool same_depth = !(w.zb > 0) || !(z1 > 0) || std::fabs(w.zb - z1) <= 0.002f * z1;
					if (same_depth && std::fabs(w.dx - dx) + std::fabs(w.dy - dy) <= 3.0f)
					{
						if (!(w.za > 0) && z0 > 0) { w.za = z0; w.zb = z1; }
						dx = w.dx; dy = w.dy;
						if (!(z0 > 0)) { z0 = w.za; z1 = w.zb; }
					}
				}
				a.p[k * 2] = b.p[k * 2] - dx; a.p[k * 2 + 1] = b.p[k * 2 + 1] - dy;
				m_ip_za[i][size_t(k)] = z0; m_ip_zb[i][size_t(k)] = z1;
				if (o && o->need && !by_picture) o->s.push_back({b.p[k * 2], b.p[k * 2 + 1], dx, dy});
				if (o && !by_picture && (a.p[k * 2] < 96.0f || a.p[k * 2] > page_w - 96.0f || a.p[k * 2 + 1] > page_h - 96.0f || a.p[k * 2 + 1] < 96.0f) && edge.size() < 2000)
					edge.push_back({a.p[k * 2], a.p[k * 2 + 1], dx, dy});
				if (o && !by_picture && (b.p[k * 2] < 96.0f || b.p[k * 2] > page_w - 96.0f || b.p[k * 2 + 1] > page_h - 96.0f) && edge_now.size() < 2000)
					edge_now.push_back({b.p[k * 2], b.p[k * 2 + 1], dx, dy});
			}
			m_ip_from[i] = a;
		}

		// ...and once all have theirs: every corner as its place has it, so that the corners of two polygons at one place
		// are one corner in the picture in between - the same way and the same depth, whichever of the two came first.
		for (size_t i = 0; i < n; i++)
		{
			if ((base[i] & 1) || (m_ip_has[i] != 1 && m_ip_has[i] != 3 && m_ip_has[i] != 5)) continue;
			const GpuQuad &b = r.q[i];
			GpuQuad &a = m_ip_from[i];
			for (int k = 0; k < 4; k++)
			{
				const auto it = moved.find(corner_key(b.p[k * 2], b.p[k * 2 + 1]));
				if (it == moved.end()) continue;
				const Way &w = it->second;
				const float dx = b.p[k * 2] - a.p[k * 2], dy = b.p[k * 2 + 1] - a.p[k * 2 + 1], z1 = m_ip_zb[i][size_t(k)];
				if (std::fabs(w.dx - dx) + std::fabs(w.dy - dy) > 3.0f || (w.zb > 0 && z1 > 0 && std::fabs(w.zb - z1) > 0.002f * z1)) continue;
				a.p[k * 2] = b.p[k * 2] - w.dx; a.p[k * 2 + 1] = b.p[k * 2 + 1] - w.dy;
				// (its own depth stays if it has one - it is the same point's, and what the polygon is drawn with)
				if (!(z1 > 0)) { m_ip_za[i][size_t(k)] = w.za; m_ip_zb[i][size_t(k)] = w.zb; }
			}
		}

		// What moves as one. A car is a hundred polygons that keep their places in it - but the games turn its wheels by
		// drawing the tyre's tread a step further round in every picture, with polygons that are known again (and
		// would be moved back along the tyre to where their names were before) next to polygons that are not (and
		// stood where the new picture has them). Between the two the tyre was open, in every other picture: a band of
		// road across the lower part of the wheels of the player's car and of every car ahead (the user, 28 November
		// 2026: "jede Menge Glitches unter dem Auto"). So: an object no larger than a car, most of whose found corners
		// go one common way (a plane over them, fitted twice: all, then those within reach of the first fit), moves by
		// that way as a whole. A found polygon whose corners do not go it - the tread - and every polygon that was not
		// found keeps the shape it has in the new picture and goes with the object (step 2).
		for (auto &e : objs)
		{
			Obj &o = e.second;
			const float size = (o.b1[0] - o.b0[0]) + (o.b1[1] - o.b0[1]);
			if (!o.need || o.rotor || !o.outlined || size > 700.0f || o.s.size() < 24) continue;
			const double reach = std::max(2.0, 0.03 * double(size));
			std::vector<const Sample *> use;
			use.reserve(o.s.size());
			for (const Sample &m : o.s) use.push_back(&m);
			for (int pass = 0; pass < 2; pass++)
			{
				double mx = 0, my = 0, mu = 0, mv = 0;
				for (const Sample *m : use) { mx += m->x; my += m->y; mu += m->dx; mv += m->dy; }
				const double cnt = double(use.size());
				mx /= cnt; my /= cnt; mu /= cnt; mv /= cnt;
				double sxx = 0, sxy = 0, syy = 0, sxu = 0, syu = 0, sxv = 0, syv = 0;
				for (const Sample *m : use)
				{
					const double X = m->x - mx, Y = m->y - my;
					sxx += X * X; sxy += X * Y; syy += Y * Y; sxu += X * (m->dx - mu); syu += Y * (m->dx - mu); sxv += X * (m->dy - mv); syv += Y * (m->dy - mv);
				}
				const double det = sxx * syy - sxy * sxy;
				o.fx = mx; o.fy = my; o.fu = mu; o.fv = mv; o.fau = o.fbu = o.fav = o.fbv = 0;
				if (det > 1e-3 * (sxx + syy) * (sxx + syy) && sxx + syy > 144.0 * cnt)
				{
					o.fau = (sxu * syy - syu * sxy) / det; o.fbu = (syu * sxx - sxu * sxy) / det;
					o.fav = (sxv * syy - syv * sxy) / det; o.fbv = (syv * sxx - sxv * sxy) / det;
				}
				if (pass) { o.solid = true; break; }
				std::vector<const Sample *> in;
				for (const Sample &m : o.s)
				{
					float dx, dy;
					o.way(m.x, m.y, dx, dy);
					if (std::fabs(dx - m.dx) + std::fabs(dy - m.dy) <= reach) in.push_back(&m);
				}
				if (in.size() < 16 || in.size() * 10 < o.s.size() * 6) break;   // (not one way: a flag, a figure that moves in itself)
				use.swap(in);
			}
			if (!o.solid) continue;
		}
		for (size_t i = 0; i < n; i++)
		{
			if ((base[i] & 1) || (m_ip_has[i] != 1 && m_ip_has[i] != 3)) continue;
			const Obj &o = objs.items[ox[i]].second;
			if (!o.solid) continue;
			const GpuQuad &a = m_ip_from[i], &b = r.q[i];
			const double reach = std::max(2.0, 0.03 * double((o.b1[0] - o.b0[0]) + (o.b1[1] - o.b0[1])));
			for (int k = 0; k < 8; k += 2)
			{
				float dx, dy;
				o.way(b.p[k], b.p[k + 1], dx, dy);
				if (std::fabs(dx - (b.p[k] - a.p[k])) + std::fabs(dy - (b.p[k + 1] - a.p[k + 1])) > reach) { m_ip_has[i] = 0; break; }
			}
		}

		// 2. The polygons of the 3D world that were not found, and those that turn: in the shape they have now.
		//  * A polygon of an object that turns (a wheel): where the object's outline was, for its place in it now.
		//  * A turning polygon in an object that does not turn (the wheels of a truck that is one object): with the
		//    object - by its outline if it is small (its found corners are a few pixels apart and their ways whole
		//    pixels: a plane fitted to those put the wheels on askew), by its found corners nearest to it otherwise.
		//  * A polygon that was not found - new in the picture, or one of the finer polygons the game draws a piece of
		//    road with once it is near (Cruis'n World: six where there were three, and at that moment none of the six
		//    is known): a corner at the place of a corner with a way takes that way - the corners it shares with its
		//    neighbours, so that it stays joined to them. Its other corners go as the object's found corners nearest to
		//    them do, or, if nothing of the object was found, as those shared corners do; by the outline if there are
		//    none either; and at the picture's edge, as the found corners of anything nearest to it there do.
		//    (Before, such an object was moved by its outline alone, its shared corners too: a blue wedge
		//    beside the car at every new piece of road - the line that went along in front of it.)
		// (interp3d: a polygon of a paired object needs none of what follows - where it was is known from its object's
		// motion. These are the polygons the 2D way works longest on.)
		auto known3d = [&](size_t i) { return interp3d && r.tag[i].grp1 > 0 && size_t(r.tag[i].grp1) <= m_ip_pg_pair.size() && m_ip_pg_pair[size_t(r.tag[i].grp1) - 1] >= 0; };
		for (size_t i = 0; i < n; i++)
		{
			if ((base[i] & 1) || m_ip_has[i] != 0 || known3d(i)) continue;
			Obj &o = objs.items[ox[i]].second;
			if (o.rotor) continue;
			const GpuQuad &b = r.q[i];
			for (int k = 0; k < 4; k++)
				if (const auto it = moved.find(corner_key(b.p[k * 2], b.p[k * 2 + 1])); it != moved.end())
					o.k.push_back({b.p[k * 2], b.p[k * 2 + 1], it->second.dx, it->second.dy});
		}
		for (size_t i = 0; i < n; i++)
		{
			if ((base[i] & 1) || (m_ip_has[i] != 0 && m_ip_has[i] != 4)) continue;
			const GpuQuad &b = r.q[i];
			if (known3d(i))
			{
				// (its corners' ways are left for the polygons that share them and go the 2D way)
				float d[8]; double zt[4], zn[4];
				const size_t grp = size_t(r.tag[i].grp1) - 1;
				if (proj_between(r.pg[grp], m_ip_pg_was[grp], r.pgv.data(), r.pgs.data(), r.tag[i].pt, 0.0f, d, zt, zn))
				{
					for (int k = 0; k < 4; k++) moved.emplace(corner_key(b.p[k * 2], b.p[k * 2 + 1]), Way{-d[k * 2], -d[k * 2 + 1], 0.0f, 0.0f});
					continue;
				}
			}
			const bool turning = m_ip_has[i] == 4;
			const Obj *o = &objs.items[ox[i]].second;
			const bool small_ = o && o->outlined && (o->b1[0] - o->b0[0]) + (o->b1[1] - o->b0[1]) <= 160.0f;
			// A car: it moves as one, and a polygon of it that was not found goes as ALL of its found corners do, not as
			// the dozen nearest. The games turn a car's wheels by drawing another model of the wheel in every picture,
			// so the tyres' polygons are never found; taken from the corners nearest to them - those of the bumper
			// above, a row of points whose ways are whole pixels - they were skewed, and the lower part of the tyres
			// was missing from every other picture, the road showing instead (the user, 28 November 2026: "Glitches
			// unter dem Auto").
			const bool whole = o && o->outlined && (o->b1[0] - o->b0[0]) + (o->b1[1] - o->b0[1]) <= 700.0f;
			const bool apart = turning || (o && o->rotor);   // (not joined to its neighbours' corners)
			// (at the picture's edge: reaching beyond it at the left, right or bottom, or within 96 pixels of it)
			bool at_edge = false;
			for (int k = 0; k < 8; k += 2) at_edge = at_edge || b.p[k] < 96.0f || b.p[k] > page_w - 96.0f || b.p[k + 1] > page_h - 96.0f;
			float dx[4] = {}, dy[4] = {}, z0[4] = {}, z1[4] = {};
			bool known[4] = {};
			for (int k = 0; k < 4; k++)
			{
				const float x = b.p[k * 2], y = b.p[k * 2 + 1];
				if (o && o->solid) { o->way(x, y, dx[k], dy[k]); continue; }   // (with the car, see above)
				if (!apart)
					if (const auto it = moved.find(corner_key(x, y)); it != moved.end())
					{
						dx[k] = it->second.dx; dy[k] = it->second.dy; z0[k] = it->second.za; z1[k] = it->second.zb; known[k] = true;
						continue;
					}
				if (!o) continue;
				if (o->outlined && (o->rotor || small_)) { dx[k] = x - o->was_at(0, x); dy[k] = y - o->was_at(1, y); }
				// (A corner far outside the picture goes as the picture's edge nearest to it does. The plane over a few
				// corners' ways, continued 2,500 pixels beyond the picture, sent the far corner of a triangle of ground
				// that way: the triangle swept across the picture as streaks, 28 November 2026.)
				else if (!o->s.empty()) way_from(o->s, std::clamp(x, -64.0f, page_w + 64.0f), std::clamp(y, -64.0f, page_h + 64.0f), dx[k], dy[k], whole ? o->s.size() : 12);
				else if (!o->k.empty()) way_from(o->k, std::clamp(x, -64.0f, page_w + 64.0f), std::clamp(y, -64.0f, page_h + 64.0f), dx[k], dy[k]);
				else if (o->outlined) { dx[k] = x - o->was_at(0, x); dy[k] = y - o->was_at(1, y); }
				// Nothing is known of its object: all of it is new in the picture, or cut by the game now. At the
				// picture's edge - a wall that the game cuts at the screen's side, a post that comes in there - it
				// goes as the found corners nearest to it at that edge do. (Left where the new picture has it, the wall
				// was missing from where it had been: one saw through to what stands behind it.)
				else if (at_edge && !edge_now.empty()) way_from(edge_now, std::clamp(x, -64.0f, page_w + 64.0f), std::clamp(y, -64.0f, page_h + 64.0f), dx[k], dy[k]);
			}
			// Some of its corners have their way already (they are corners of found polygons), and nothing of its own
			// object was found: the other corners go as those do - the polygon moved, turned and grown as its known
			// corners say - not as the object's outline did. (A triangle of the verge at Cruis'n World's roadside, cut
			// anew by the game: two corners sat on the road's found pieces, the third went by the outline, twice as far,
			// and the verge lay over the sea behind the guard rail for one picture in between; 29 November 2026.)
			// (Also for a polygon that reaches far out of the picture. Kept to polygons inside it - tried on 29 November,
			// on a wrong guess at another fault - Cruis'n USA's third scene had its worst pair back, 8.2 % against 2.1 %.)
			if (!(o && (o->solid || !o->s.empty() || (o->outlined && (o->rotor || small_)))))
			{
				int kn[4], nk = 0;
				for (int k = 0; k < 4; k++)
				{
					if (!known[k]) continue;
					bool again = false;
					for (int j = 0; j < nk; j++) again = again || (b.p[kn[j] * 2] == b.p[k * 2] && b.p[kn[j] * 2 + 1] == b.p[k * 2 + 1]);
					if (!again) kn[nk++] = k;
				}
				if (nk >= 1 && nk < 4)
				{
					// (the two known corners farthest apart: turn and growth; one alone: its way)
					int c0 = kn[0], c1 = -1;
					float span = 0;
					for (int i = 0; i < nk; i++)
						for (int j = i + 1; j < nk; j++)
						{
							const float d = std::fabs(b.p[kn[i] * 2] - b.p[kn[j] * 2]) + std::fabs(b.p[kn[i] * 2 + 1] - b.p[kn[j] * 2 + 1]);
							if (d > span) { span = d; c0 = kn[i]; c1 = kn[j]; }
						}
					const float bx = b.p[c0 * 2], by = b.p[c0 * 2 + 1];
					float mr = 1, mi = 0;
					if (c1 >= 0 && span >= 8.0f)
					{
						const float ux = b.p[c1 * 2] - bx, uy = b.p[c1 * 2 + 1] - by, vx = ux - (dx[c1] - dx[c0]), vy = uy - (dy[c1] - dy[c0]), uu = ux * ux + uy * uy;
						mr = (vx * ux + vy * uy) / uu; mi = (vy * ux - vx * uy) / uu;
						// (no more than half or twice the size, and a turn of a fifth of a right angle: beyond that the two ways do
						// not belong to one polygon moving)
						const float grow = mr * mr + mi * mi;
						if (!(grow > 0.25f && grow < 4.0f) || std::fabs(mi) > 0.3f * std::fabs(mr)) { mr = 1; mi = 0; }
					}
					for (int k = 0; k < 4; k++)
					{
						if (known[k]) continue;
						const float px = b.p[k * 2] - bx, py = b.p[k * 2 + 1] - by;
						// (Turn and growth read from two corners close together say nothing about a corner far from both - continued
						// there they swept a wedge of the verge across the guard rail. Such a corner goes as the known corner
						// nearest to it.)
						if (std::fabs(px) + std::fabs(py) > 2.0f * span)
						{
							int near_ = c0;
							float least = 1e30f;
							for (int j = 0; j < nk; j++)
							{
								const float d = std::fabs(b.p[kn[j] * 2] - b.p[k * 2]) + std::fabs(b.p[kn[j] * 2 + 1] - b.p[k * 2 + 1]);
								if (d < least) { least = d; near_ = kn[j]; }
							}
							dx[k] = dx[near_]; dy[k] = dy[near_];
							continue;
						}
						dx[k] = b.p[k * 2] - (bx - dx[c0] + mr * px - mi * py);
						dy[k] = b.p[k * 2 + 1] - (by - dy[c0] + mi * px + mr * py);
					}
				}
			}
			GpuQuad a = b;
			bool any = false;
			for (int k = 0; k < 4; k++) { a.p[k * 2] -= dx[k]; a.p[k * 2 + 1] -= dy[k]; any = any || dx[k] != 0 || dy[k] != 0; }
			// The polygon must still be one: facing the same way, and not a fraction or a multiple of its size - and no
			// corner of it may have come farther than half the picture is wide. If not, the corners that had no way
			// before stay.
			if (any)
			{
				const float fa = quad_area(a.p), fb = quad_area(b.p);
				float longest = 0;
				for (int k = 0; k < 4; k++) if (!known[k]) longest = std::max(longest, std::fabs(dx[k]) + std::fabs(dy[k]));
				if (fa * fb < 0 || std::fabs(fa) < 0.2f * std::fabs(fb) || std::fabs(fa) > 5.0f * std::fabs(fb) || longest > 0.5f * page_w)
				{
					any = false;
					for (int k = 0; k < 4; k++)
					{
						if (!known[k]) dx[k] = dy[k] = 0;
						a.p[k * 2] = b.p[k * 2] - dx[k]; a.p[k * 2 + 1] = b.p[k * 2 + 1] - dy[k];
						any = any || dx[k] != 0 || dy[k] != 0;
					}
				}
			}
			if (!apart)
				for (int k = 0; k < 4; k++) moved.emplace(corner_key(b.p[k * 2], b.p[k * 2 + 1]), Way{dx[k], dy[k], z0[k], z1[k]});
			m_ip_has[i] = 0;
			if (!any) continue;
			m_ip_from[i] = a;
			for (int k = 0; k < 4; k++) { m_ip_za[i][size_t(k)] = known[k] ? z0[k] : 0.0f; m_ip_zb[i][size_t(k)] = known[k] ? z1[k] : 0.0f; }
			m_ip_has[i] = 2;
		}
		// interp3d: which polygons go the 3D way. One of a paired object - unless it was found in the picture before as
		// itself and its points, projected with the old matrix, do not lie where it was: then the 3D way does not know
		// this polygon (Cruis'n World: 4 % of them, a pixel to ten off - points the game computes anew that no hook
		// sees) and the 2D way, which has both ends, moves it. So the 3D way is used where it is right for certain,
		// and where nothing else is known: a face that was not in the picture before.
		m_ip_v2.assign(n, 0);
		if (interp3d)
			for (size_t i = 0; i < n; i++)
			{
				const int32_t g1 = r.tag[i].grp1;
				if ((base[i] & 1) || g1 <= 0 || size_t(g1) > r.pg.size() || m_ip_pg_pair[size_t(g1) - 1] < 0) continue;
				const uint8_t has = m_ip_has[i];
				if (has == 3 || has == 5) continue;
				m_ip_v2[i] = 1;
				// (a carried part - a wheel - is not where it was on purpose: see interp_match)
				if (has != 1 || m_ip_pg_was[size_t(g1) - 1].carried) continue;
				float d[8]; double zt[4], zn[4];
				if (!proj_between(r.pg[size_t(g1) - 1], m_ip_pg_was[size_t(g1) - 1], r.pgv.data(), r.pgs.data(), r.tag[i].pt, 0.0f, d, zt, zn)) { m_ip_v2[i] = 0; continue; }
				for (int k = 0; k < 8 && m_ip_v2[i]; k++) if (std::fabs(r.q[i].p[k] + d[k] - m_ip_from[i].p[k]) > 0.75f) m_ip_v2[i] = 0;
			}
		if (m_frame_count >= interp_log_from && m_frame_count < interp_log_from + 8)
			for (size_t i = 0; i < n; i++)
			{
				const GpuQuad &b = r.q[i], &a = m_ip_has[i] ? m_ip_from[i] : b;
				fprintf(stderr, "IPQ %llu %zu has %d 2d %d flags %04X tex %04X a", (unsigned long long)m_frame_count, i, int(m_ip_has[i]), int(base[i] & 1), b.flags & 0xffffu, b.texbase & 0xffffu);
				for (int k = 0; k < 8; k++) fprintf(stderr, " %.0f", a.p[k]);
				fprintf(stderr, " b");
				for (int k = 0; k < 8; k++) fprintf(stderr, " %.0f", b.p[k]);
				fprintf(stderr, " uvb");
				for (int k = 0; k < 8; k++) fprintf(stderr, " %.0f", b.t[k]);
				fprintf(stderr, " obj %X z %.0f %.0f %.0f %.0f%c", r.tag[i].obj, r.tag[i].z[0], r.tag[i].z[1], r.tag[i].z[2], r.tag[i].z[3], 10);
			}
		// (tests, --interp-order 1) A car or truck painted over ground that is nearer than it is: seen through a hill.
		// For every car (Off Road Challenge: the trucks' records; the Cruis'n games: what is drawn with a depth of its
		// own) the rows of its box, at its middle, where an opaque polygon of the ground lies that was painted BEFORE it
		// and whose farthest corner is nearer than nine tenths of the car's nearest - less the rows a polygon painted
		// after the car covers again. The games do it a little by themselves (a truck is painted after the piece of
		// ground it stands on: two to five rows of its wheels at a crest); Off Road Challenge did it for whole trucks
		// with a wide picture or a longer draw distance until 29 November 2026 (MidVUnit::setup_offroad_hooks, the
		// anchors). Compare with a run at --draw-distance 100 --aspect 4:3 --no-lod 0.
		if (interp_log_order)
		{
			struct Car { uint32_t obj, first; float x0, y0, x1, y1, z; int n; };
			std::vector<Car> cars;
			auto is_truck = [&](uint32_t o) { return o >= 0x10000u && o < 0x10200u; };
			for (size_t i = 0; i < n; i++)
			{
				const uint32_t o = r.tag[i].obj;
				if ((m_offroad ? !is_truck(o) || o == 0x10000u : m_ip_kind[i] != 2) || (base[i] & 1) || m_ip_kind[i] == 1) continue;
				Car *t = nullptr;
				for (Car &c : cars) if (c.obj == o) t = &c;
				if (!t) { cars.push_back({o, m_ip_rank[i], 1e9f, 1e9f, -1e9f, -1e9f, 1e9f, 0}); t = &cars.back(); }
				t->first = std::min(t->first, m_ip_rank[i]); t->n++;
				for (int k = 0; k < 4; k++)
				{
					t->x0 = std::min(t->x0, r.q[i].p[k * 2]); t->x1 = std::max(t->x1, r.q[i].p[k * 2]);
					t->y0 = std::min(t->y0, r.q[i].p[k * 2 + 1]); t->y1 = std::max(t->y1, r.q[i].p[k * 2 + 1]);
					if (r.tag[i].z[k] > 0.0f) t->z = std::min(t->z, r.tag[i].z[k]);
				}
			}
			for (const Car &t : cars)
			{
				const int h = int(t.y1 - t.y0) + 1;
				if (t.n < 20 || t.z > 1e8f || h < 2 || h > 300) continue;
				std::vector<uint8_t> row(size_t(h), 0);
				const float cx = 0.5f * (t.x0 + t.x1);
				float ground = 0;
				for (size_t i = 0; i < n; i++)
				{
					if ((base[i] & 1) || m_ip_kind[i] || (m_offroad && is_truck(r.tag[i].obj)) || (r.q[i].flags & 0x800)) continue;
					const float *z = r.tag[i].z, *p = r.q[i].p;
					if (z[0] <= 0.0f || z[1] <= 0.0f || z[2] <= 0.0f || z[3] <= 0.0f) continue;
					const float y0 = std::min(std::min(p[1], p[3]), std::min(p[5], p[7])), y1 = std::max(std::max(p[1], p[3]), std::max(p[5], p[7]));
					const float zmax = std::max(std::max(z[0], z[1]), std::max(z[2], z[3]));
					const bool before = m_ip_rank[i] < t.first;
					if (before && zmax >= 0.9f * t.z) continue;
					for (int y = int(std::max(y0, t.y0)); y < int(std::min(y1, t.y1)); y++)
					{
						const float py = float(y) + 0.5f;
						int pos = 0, neg = 0;
						for (int k = 0; k < 4; k++)
						{
							const float *a = p + k * 2, *b = p + ((k + 1) & 3) * 2;
							const float c = (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (cx - a[0]);
							pos += c > 0.0f; neg += c < 0.0f;
						}
						if (pos && neg) continue;
						row[size_t(y - int(t.y0))] |= before ? 1 : 2;
						if (before) ground = std::max(ground, zmax);
					}
				}
				int seen = 0;
				for (const uint8_t v : row) seen += v == 1;
				if (seen >= 2) fprintf(stderr, "ORDER %llu obj %X rows %d of %d z %.0f ground %.0f box %.0f,%.0f %.0f,%.0f%c", (unsigned long long)m_frame_count, t.obj, seen, h, t.z, ground, t.x0, t.y0, t.x1, t.y1, 10);
			}
		}
		// 3. What has left the picture. The game does not send a polygon that lies outside the screen, so the piece of
		// ground that slid off the bottom edge between the two pictures is not in the new one, nor the wall that went out
		// at the side - but on the way there part of them is still to be seen, and without them one saw the backdrop, or
		// what stands behind the wall (the user, 28 November 2026: blue areas, and hills one could see through). The large
		// polygons of the picture before that reached beyond its edge and that no polygon of the new picture was found
		// as are taken along: on from where they were, as the found corners nearest to them at that edge went, and drawn
		// at their place in the order - before the first polygon of the new picture that came after them.
		m_ip_gone.clear();
		m_ip_fill_at = -1;
		for (size_t i = 0; i < n && m_ip_fill_at < 0; i++) if (!(base[i] & 1) && m_ip_kind[i] == 0 && !screen_rect(r.q[i])) m_ip_fill_at = int(i);
		// What is laid under the moved polygons (interp_draw). A polygon that was not found, or found as another, is
		// not where its neighbours are half of the way, and between them the backdrop showed - in Cruis'n World a band
		// of sea right across the road in front of the car, when the piece of road under the camera came cut in another
		// way than the picture before had it; wedges of blue at the roadside (the user, 28 November 2026: "blaue Sachen
		// auf Hoehe des Autos, am unteren Bildschirmrand, in allen drei Spielen. Das muss unbedingt weg"). Where the
		// picture before had a large solid polygon of the 3D world AND the new one has one, the picture in between has
		// no business showing the backdrop: there the new picture's polygons are painted first, where they are in the
		// new picture, and everything of the scene over them. Not where only one of the two pictures has something -
		// that is an object's outline against the sky on its way, and filling it made the outline jump ahead.
		m_ip_mask.clear();
		m_ip_under.clear();
		if (m_ip_fill_at >= 0 && m_ip_prev_kind.size() == m_ip_prev_q.size())
		{
			constexpr float kLeast = 96.0f;   // (the strips of road between a lane's lines are that small)
			for (size_t j = 0; j < m_ip_prev_q.size(); j++)
				if (!(m_ip_prev_tag[j].key & 1) && m_ip_prev_kind[j] == 0 && solid_large(m_ip_prev_q[j], kLeast) && !screen_rect(m_ip_prev_q[j]) && convex_quad(m_ip_prev_q[j])) m_ip_mask.push_back(m_ip_prev_q[j]);
			if (!m_ip_mask.empty())
				for (size_t i = size_t(m_ip_fill_at); i < n; i++)
					if (!(base[i] & 1) && m_ip_kind[i] == 0 && solid_large(r.q[i], kLeast) && !screen_rect(r.q[i])) m_ip_under.push_back(r.q[i]);
		}
		if (m_ip_fill_at >= 0 && !edge.empty() && m_ip_prev_kind.size() == m_ip_prev_q.size())
		{
			std::vector<uint8_t> used(m_ip_prev_q.size(), 0), went(m_ip_prev_q.size(), 0);
			// (for each quad of the picture before: the first plain polygon of the new picture that was found as a later one)
			std::vector<int> next(m_ip_prev_q.size() + 1, -1);
			for (size_t i = 0; i < n; i++)
			{
				if (m_ip_src[i] == ~0u) continue;
				used[m_ip_src[i]] = 1;
				if (!(base[i] & 1) && m_ip_kind[i] == 0 && (next[m_ip_src[i]] < 0 || int(i) < next[m_ip_src[i]])) next[m_ip_src[i]] = int(i);
			}
			for (size_t j = m_ip_prev_q.size(); j-- > 0;) if (next[j] < 0 || (next[j + 1] >= 0 && next[j + 1] < next[j])) next[j] = next[j + 1] >= 0 ? next[j + 1] : next[j];
			// ...and before every shadow and every car that was painted after it. Those lie behind their batch's quads in
			// the record and are painted in between them: by the record's order alone a piece of ground that had left
			// the picture came after the shadow it had lain under, and the shadow below the car was gone in every
			// other picture (Off Road Challenge; the user, 28 November 2026: "Glitches unter dem Auto"). special: such
			// quads, when they were painted before and when they are now; plain_at: the plain quads in painting order.
			std::vector<std::pair<uint32_t, uint32_t>> special;
			std::vector<uint32_t> plain_at;
			const bool ranked = m_ip_prev_rank.size() == m_ip_prev_q.size();
			for (size_t i = 0; i < n && ranked; i++)
			{
				if (base[i] & 1) continue;
				if (m_ip_kind[i] == 0) plain_at.push_back(uint32_t(i));
				else if (m_ip_src[i] != ~0u) special.emplace_back(m_ip_prev_rank[m_ip_src[i]], m_ip_rank[i]);
			}
			auto in_order = [&](size_t j, int at) {
				if (!ranked || at < 0) return at;
				uint32_t first = ~0u;
				for (const auto &sp : special) if (sp.first > m_ip_prev_rank[j]) first = std::min(first, sp.second);
				if (first == ~0u || first > m_ip_rank[size_t(at)]) return at;
				// (the last plain quad painted before that shadow or car: the piece goes right before it)
				const auto it = std::partition_point(plain_at.begin(), plain_at.end(), [&](uint32_t i) { return m_ip_rank[i] < first; });
				return it == plain_at.begin() ? int(plain_at.empty() ? at : int(plain_at.front())) : int(*(it - 1));
			};
			for (size_t j = 0; j < m_ip_prev_q.size() && m_ip_gone.size() < 256; j++)
			{
				const GpuQuad &q = m_ip_prev_q[j];
				if (used[j] || piece_used[j] || (m_ip_prev_tag[j].key & 1) || m_ip_prev_kind[j] != 0 || next[j] < 0 || (q.flags & 0x2000)) continue;
				float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
				for (int c = 0; c < 8; c += 2) { x0 = std::min(x0, q.p[c]); x1 = std::max(x1, q.p[c]); y0 = std::min(y0, q.p[c + 1]); y1 = std::max(y1, q.p[c + 1]); }
				const float area = std::fabs(quad_area(q.p));
				// (Near the edge: a barrier at the roadside 100 pixels inside the picture is beyond its edge a picture later,
				// when one drives fast. Whether it has left is decided below, by where it would be now.)
				if (!(x0 < 160.0f || x1 > page_w - 160.0f || y1 > page_h - 160.0f || y0 < 160.0f) || x1 < 0 || x0 > page_w || y1 < 0 || y0 > page_h) continue;
				// (Not what is long and thin - a lane's line; a large triangle of ground is neither. Small things too: a
				// barrier at the roadside that had left the picture was missing from the picture on the way there.)
				if (area < 300.0f || (area < 0.35f * (x1 - x0) * (y1 - y0) && area < 12000.0f)) continue;
				IpGone g{q, {}, in_order(j, next[j])};
				for (int c = 0; c < 8; c += 2)
				{
					float dx = 0, dy = 0;
					way_from(edge, std::clamp(q.p[c], -64.0f, page_w + 64.0f), std::clamp(q.p[c + 1], -64.0f, page_h + 64.0f), dx, dy);
					g.to[c] = q.p[c] + dx; g.to[c + 1] = q.p[c + 1] + dy;
				}
				// (Only what is out of the picture by now, or mostly: a polygon of the picture before that was not found
				// and would still be well inside is there under another name - cut differently by the game - and a
				// second copy of it, a little off, made the ground's texture jump.)
				float cx = 0, cy = 0;
				for (int c = 0; c < 8; c += 2) { cx += g.to[c] * 0.25f; cy += g.to[c + 1] * 0.25f; }
				if (cx >= 0 && cx <= page_w && cy <= page_h && cy >= 0) continue;
				m_ip_gone.push_back(g);
				went[j] = 1;
			}
			// A whole object that has left the picture: a cactus, a barrier or a car beside the camera, there in the
			// picture before and beyond the edge now. The rule above takes single large polygons, and only those whose
			// place by now would be outside - what stands upright near the camera goes farther than the ground under it,
			// by the ground's way it would still be inside, and it was missing on the way out (Off Road Challenge, a
			// cactus at the left edge: the largest fault of the start-of-the-way test there, 29 November 2026). An object
			// of the picture before is gone if nothing of it was found and no polygon of the new picture that was not
			// found has one of its pictures (then it would be there under another name, and a second copy of it would
			// stand beside it) - and, in Off Road Challenge, its name is not in the new picture (the Cruis'n games hand
			// the names out anew with every picture). It is taken along in one piece.
			{
				struct Left { float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, dx = 0, dy = 0; bool whole = true, cut = false; int count = 0; };
				std::unordered_map<uint32_t, Left> left;
				// (loose: the pictures of the new picture's polygons that were not found. A cut polygon's pieces have other
				// corners in the texture every time, so for an object of pieces the texture alone counts - the ground, cut
				// anew in every picture, is never gone this way; a tree one has just driven through is.)
				// (...and of a size that could be the same thing: another tree of the same kind, far down the road and not
				// found either, does not keep the one that filled the picture from being gone. The largest such polygon.)
				std::unordered_map<uint64_t, float> loose, loose_tex;
				auto tex_of = [](const GpuQuad &g) { return (uint64_t(g.texbase & 0xffffu) << 16) | (g.pixdata & 0xffffu); };
				for (size_t i = 0; i < n; i++)
					if (!(base[i] & 1) && m_ip_src[i] == ~0u && (r.q[i].flags & 0x300) == 0x100)
					{
						const float sz = quad_size(r.q[i].p);
						float &a = loose[picture_key(r.q[i])], &b = loose_tex[tex_of(r.q[i])];
						a = std::max(a, sz); b = std::max(b, sz);
					}
				auto there = [](const std::unordered_map<uint64_t, float> &m, uint64_t k, float sz) { const auto it = m.find(k); return it != m.end() && it->second >= 0.3f * sz; };
				for (size_t j = 0; j < m_ip_prev_q.size(); j++)
				{
					if ((m_ip_prev_tag[j].key & 1) || m_ip_prev_kind[j] == 1) continue;
					const GpuQuad &q = m_ip_prev_q[j];
					Left &l = left[m_ip_prev_tag[j].obj];
					if ((used[j] && !went[j]) || piece_used[j] || ((q.flags & 0x300) == 0x100 && ((m_ip_prev_tag[j].key & 2) ? there(loose_tex, tex_of(q), quad_size(q.p)) : there(loose, picture_key(q), quad_size(q.p))))) l.whole = false;
					if ((m_ip_prev_tag[j].key & 2) && (q.flags & 0xB00) != 0x900) l.whole = false;   // (a cut object: only a cut-out picture, as in step 1c)
					l.count++;
					l.cut = l.cut || (m_ip_prev_tag[j].key & 2);
					for (int c = 0; c < 8; c += 2) { l.x0 = std::min(l.x0, q.p[c]); l.x1 = std::max(l.x1, q.p[c]); l.y0 = std::min(l.y0, q.p[c + 1]); l.y1 = std::max(l.y1, q.p[c + 1]); }
				}
				for (auto &e : left)
				{
					Left &l = e.second;
					const float size = (l.x1 - l.x0) + (l.y1 - l.y0);
					// (a cut object only if it is a thing of a few polygons, a board with a picture: a piece of the ground that
					// is gone whole lay under the road, and taken along as an object it lay over it - Cruis'n USA, track 6)
					l.whole = l.whole && e.first != 0 && (!m_offroad || outline.find(e.first) == outline.end()) && size >= 12.0f && size <= 20000.0f && (!l.cut || l.count <= 8)
						&& (l.x0 < 160.0f || l.x1 > page_w - 160.0f || l.y1 > page_h - 160.0f || l.y0 < 160.0f) && !(l.x1 < 0 || l.x0 > page_w || l.y1 < 0 || l.y0 > page_h);
					if (l.whole) way_from(edge, std::clamp(0.5f * (l.x0 + l.x1), -64.0f, page_w + 64.0f), std::clamp(0.5f * (l.y0 + l.y1), -64.0f, page_h + 64.0f), l.dx, l.dy);
				}
				// Its place in the order: behind everything that was painted before it. (The ground above goes before the
				// first polygon that was painted after it, which keeps it under things. An object stands on things: the tree
				// right in front of the camera was painted last of all, and by the ground's rule it went before whatever the
				// new picture has first of the polygons after it - anywhere, as the order of the rest had changed - and was
				// painted over again: gone a sixtieth of a second early, a quarter of the picture.) The plain polygon after
				// the last one found from an earlier polygon; if there is none, the last plain polygon.
				std::vector<int> behind(m_ip_prev_q.size() + 1, -1), plain_from(n + 1, -1);
				for (size_t i = 0; i < n; i++) if (m_ip_src[i] != ~0u && !(base[i] & 1) && m_ip_kind[i] == 0) behind[m_ip_src[i] + 1] = std::max(behind[m_ip_src[i] + 1], int(i));
				for (size_t j = 1; j <= m_ip_prev_q.size(); j++) behind[j] = std::max(behind[j], behind[j - 1]);
				for (size_t i = n; i-- > 0;) plain_from[i] = !(base[i] & 1) && m_ip_kind[i] == 0 ? int(i) : plain_from[i + 1];
				int last_plain = -1;
				for (size_t i = n; i-- > 0 && last_plain < 0;) if (!(base[i] & 1) && m_ip_kind[i] == 0) last_plain = int(i);
				for (size_t j = 0; j < m_ip_prev_q.size() && m_ip_gone.size() < 640; j++)
				{
					if (went[j] || (m_ip_prev_tag[j].key & 1) || m_ip_prev_kind[j] == 1 || last_plain < 0 || (m_ip_prev_q[j].flags & 0x2000)) continue;
					const auto it = left.find(m_ip_prev_tag[j].obj);
					if (it == left.end() || !it->second.whole) continue;
					// (...for a thing of a few polygons that reaches the picture's bottom edge - it stood right at the camera.
					// For the rest the ground's rule is the better of the two: measured, Cruis'n World's race 0.27 % against
					// 0.32 % with this rule for all.)
					const int after = plain_from[size_t(behind[j] + 1)];
					IpGone g{m_ip_prev_q[j], {}, (it->second.y1 >= page_h - 8.0f && it->second.count <= 8) || next[j] < 0 ? (after >= 0 ? after : last_plain) : in_order(j, next[j])};
					// (a car's quad carries its depth as a plane there, not the texture's perspective: without)
					if (m_ip_prev_kind[j] == 2) for (int k = 0; k < 4; k++) g.q.zp[k] = 0.0f;
					for (int c = 0; c < 8; c += 2) { g.to[c] = g.q.p[c] + it->second.dx; g.to[c + 1] = g.q.p[c + 1] + it->second.dy; }
					m_ip_gone.push_back(g);
				}
			}
			std::stable_sort(m_ip_gone.begin(), m_ip_gone.end(), [](const IpGone &l, const IpGone &rr) { return l.at < rr.at; });
			if (m_frame_count >= interp_log_from && m_frame_count < interp_log_from + 8)
			{
				size_t unused = 0, plain = 0, atedge = 0, large = 0;
				for (size_t j = 0; j < m_ip_prev_q.size(); j++)
				{
					if (used[j] || (m_ip_prev_tag[j].key & 1)) continue;
					unused++;
					if (m_ip_prev_kind[j] != 0 || next[j] < 0) continue;
					plain++;
					const GpuQuad &q = m_ip_prev_q[j];
					float x0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
					for (int c = 0; c < 8; c += 2) { x0 = std::min(x0, q.p[c]); x1 = std::max(x1, q.p[c]); y1 = std::max(y1, q.p[c + 1]); }
					if (!(x0 < 4.0f || x1 > page_w - 4.0f || y1 > page_h - 4.0f)) continue;
					atedge++;
					if (std::fabs(quad_area(q.p)) >= 3000.0f) { large++; fprintf(stderr, "IPG %llu prev quad %zu flags %04X: %.0f,%.0f %.0f,%.0f %.0f,%.0f %.0f,%.0f%c", (unsigned long long)m_frame_count, j, q.flags & 0xffffu, q.p[0], q.p[1], q.p[2], q.p[3], q.p[4], q.p[5], q.p[6], q.p[7], 10); }
				}
				fprintf(stderr, "IPG %llu: %zu quads before, %zu of the 3D world not found again, %zu plain with a place in the order, %zu at the edge, %zu large; taken along %zu; edge samples %zu%c", (unsigned long long)m_frame_count, m_ip_prev_q.size(), unused, plain, atedge, large, m_ip_gone.size(), edge.size(), 10);
			}
		}
		// 4. The order. The games paint back to front by object, and the order of a car and the piece of road it
		// stands on changes from one picture to the next: before, the road was painted first and the car over it; now
		// the car is the farther of the two, the road comes after it - and no longer reaches it on the screen. Half of
		// the way back it still does, and painted after the car it lay over the car's lower half, in every other
		// picture (the user, 28 November 2026: "Glitches unter dem Auto"). So: a solid polygon that comes after an
		// object now, came before it in the picture before and does not touch it in the new picture is painted before
		// the object on the way there, where it touches it then (interp_draw).
		m_ip_pull.clear();
		if (m_ip_prev_rank.size() == m_ip_prev_q.size())
		{
			struct Ground { uint32_t i, rank, was; float box[4]; };
			std::vector<Ground> ground;
			for (size_t i = 0; i < n; i++)
			{
				if ((base[i] & 1) || m_ip_kind[i] != 0 || !m_ip_has[i] || !solid_large(r.q[i], 400.0f)) continue;
				// (One that was placed by estimate has no place in the order of the picture before. It is taken to have
				// lain under the object: a large solid polygon that does not reach a car in the new picture and does on
				// the way there is ground - a slab of pavement lay across a car in Cruis'n USA.)
				Ground g{uint32_t(i), m_ip_rank[i], m_ip_src[i] != ~0u ? m_ip_prev_rank[m_ip_src[i]] : 0u, {1e9f, 1e9f, -1e9f, -1e9f}};
				for (const GpuQuad *q : {&r.q[i], &m_ip_from[i]})
					for (int k = 0; k < 8; k += 2) { g.box[0] = std::min(g.box[0], q->p[k]); g.box[1] = std::min(g.box[1], q->p[k + 1]); g.box[2] = std::max(g.box[2], q->p[k]); g.box[3] = std::max(g.box[3], q->p[k + 1]); }
				if (g.box[2] < 0 || g.box[0] > page_w || g.box[3] < 0 || g.box[1] > page_h) continue;
				ground.push_back(g);
			}
			for (size_t f = 0; f < n && !ground.empty();)
			{
				size_t e = f + 1;
				while (e < n && r.tag[e].obj == r.tag[f].obj && m_ip_kind[e] == m_ip_kind[f] && !((base[e] ^ base[f]) & 1)) e++;
				const size_t first = f, count = e - f;
				f = e;
				if ((base[first] & 1) || m_ip_kind[first] == 1 || count < 12) continue;
				// (the object where it is, where it was, and both)
				float now[4] = {1e9f, 1e9f, -1e9f, -1e9f}, all[4] = {1e9f, 1e9f, -1e9f, -1e9f};
				uint32_t was = ~0u, last = 0;
				for (size_t i = first; i < first + count; i++)
				{
					for (int k = 0; k < 8; k += 2) { now[0] = std::min(now[0], r.q[i].p[k]); now[1] = std::min(now[1], r.q[i].p[k + 1]); now[2] = std::max(now[2], r.q[i].p[k]); now[3] = std::max(now[3], r.q[i].p[k + 1]); }
					if (m_ip_has[i]) for (int k = 0; k < 8; k += 2) { all[0] = std::min(all[0], m_ip_from[i].p[k]); all[1] = std::min(all[1], m_ip_from[i].p[k + 1]); all[2] = std::max(all[2], m_ip_from[i].p[k]); all[3] = std::max(all[3], m_ip_from[i].p[k + 1]); }
					if (m_ip_src[i] != ~0u) was = std::min(was, m_ip_prev_rank[m_ip_src[i]]);
					last = std::max(last, m_ip_rank[i]);
				}
				if (was == ~0u || (now[2] - now[0]) + (now[3] - now[1]) > 700.0f) continue;
				for (int k = 0; k < 2; k++) { all[k] = std::min(all[k], now[k]); all[k + 2] = std::max(all[k + 2], now[k + 2]); }
				for (const Ground &g : ground)
				{
					if (g.rank <= last || g.was >= was) continue;
					if (g.box[2] <= all[0] || g.box[0] >= all[2] || g.box[3] <= all[1] || g.box[1] >= all[3]) continue;
					// (It reaches the object in the new picture too. For one placed by estimate the new order is taken to be
					// right. One that was found has changed places with the object in the game's order while lying under it
					// in both pictures - a slab of pavement and the car parked on it, Cruis'n USA: the game paints by the
					// objects' distance, and the slab's counts from its middle. What stands on the ground hides it where the
					// two meet on the screen; painted after the car, the slab lay across its lower half on the way.)
					if (quad_in_box(r.q[g.i].p, now) && m_ip_src[g.i] == ~0u) continue;
					m_ip_pull.push_back({uint32_t(first), uint32_t(count), g.i});
				}
			}
			std::stable_sort(m_ip_pull.begin(), m_ip_pull.end(), [](const IpPull &l, const IpPull &rr) { return l.before < rr.before; });
		}
		// a picture of the 3D world, most of it known from the picture before
		m_ip_m_ok = (world >= 64 && found * 2 >= world) || tweened;
	}
	m_ip_m_world = world; m_ip_m_found = found;
}

// page_control_write: page `shown` goes on display. Its record is the new picture, and with it the pictures on the
// way to it from the picture before are due.
void MidVUnit::interp_flip(int shown)
{
	gpu_sync_state();   // (what the CPU drew on the page belongs to its record)
	RecPage &r = m_rec[shown & 1];
	const uint64_t spacing = m_frame_count - m_ip_flip_frame;
	m_ip_flip_frame = m_frame_count;
	m_ip_spacing = int(std::min<uint64_t>(spacing, 99));
	m_ip_steps = 0;
	m_ip_page = shown & 1;
	m_ip_state.clear();
	m_ip_state_bytes = 0;
	const size_t n = r.valid ? r.q.size() : 0;
	// (found already, a vblank ago, if nothing was added to the picture since)
	const bool ahead = m_ip_m_valid && m_ip_m_page == (shown & 1) && m_ip_m_n == n;
	if (!ahead) interp_match(shown);
	else interp_ahead++;
	if (n && m_ip_prev_valid && spacing >= 2 && spacing <= 4 && m_ip_m_ok) m_ip_steps = int(spacing);
	if (m_ip_steps) m_ip_i = 1; else if (n) interp_plain++;
	interp_quads += m_ip_m_world; interp_found += m_ip_m_found;

	// the new picture is the next one's "before"
	m_ip_prev_valid = r.valid && n > 0;
	m_ip_prev.swap(m_ip_now);
	m_ip_prev_pics.swap(m_ip_pics);
	m_ip_prev_occ.swap(m_ip_occ);
	m_ip_prev_outline.swap(m_ip_outline);
	m_ip_prev_q = r.q;
	m_ip_prev_tag = r.tag;
	m_ip_pg_prev = r.pg;
	// (the old picture's points stay, under their other name, for the pictures in between that are drawn now)
	m_ip_pgv_was.swap(m_ip_pgv_prev); m_ip_pgs_was.swap(m_ip_pgs_prev); m_ip_pgc_was.swap(m_ip_pgc_prev);
	m_pb_v0 = &m_ip_pgv_was; m_pb_s0 = &m_ip_pgs_was; m_pb_c0 = &m_ip_pgc_was;
	m_ip_pgv_prev = r.pgv;
	m_ip_pgs_prev = r.pgs;
	m_ip_pgc_prev = r.pgc;
	m_ip_prev_kind = m_ip_kind;
	m_ip_prev_rank = m_ip_rank;
	m_ip_m_valid = false;

	// The first picture in between: drawn ahead already (run_frame), if nothing was added to the picture since and the
	// game kept its pace. Else right away, if this vblank's picture is still to come: the renderer then draws it while
	// the game works.
	m_ip_ready = 0;
	if (m_ip_steps && ahead && m_ip_pre_valid && m_ip_pre_page == (shown & 1) && m_ip_pre_n == n && m_ip_pre_cmds == r.cmd.size() && m_ip_pre_steps == m_ip_steps) { m_ip_ready = 1; interp_pre++; }
	else if (m_ip_steps && m_vpos < m_vis_h) { interp_draw(1.0f / float(m_ip_steps), m_ip_page, true); m_ip_ready = 1; interp_early++; }
	m_ip_pre_valid = false;
	interp_flip_line = m_vpos;
}

// gpu_sync_state: palette entries or texture rows lo..hi are about to be sent to the renderer. What it had there is
// kept for the pictures in between of the picture on display (see MidVUnit::m_ip_state).
void MidVUnit::interp_note_state(bool tex, int lo, int hi)
{
	if (m_gpu_pal.size() != m_palette_rgb.size()) m_gpu_pal = m_palette_rgb;
	if (m_gpu_tex.size() != m_textureram.size()) m_gpu_tex = m_textureram;
	lo = std::max(lo, 0);
	hi = std::min(hi, tex ? int(m_textureram.size() / 256) - 1 : int(m_palette_rgb.size()) - 1);
	if (hi < lo) return;
	const size_t bytes = tex ? size_t(hi - lo + 1) * 256 : size_t(hi - lo + 1) * 4;
	if (m_ip_steps && m_ip_state_bytes + bytes <= (24u << 20))
	{
		StateWas w{tex, lo, hi, {}, {}};
		if (tex) w.rows.assign(m_gpu_tex.begin() + ptrdiff_t(lo) * 256, m_gpu_tex.begin() + ptrdiff_t(hi + 1) * 256);
		else w.pal.assign(m_gpu_pal.begin() + lo, m_gpu_pal.begin() + hi + 1);
		m_ip_state.push_back(std::move(w));
		m_ip_state_bytes += bytes;
	}
	else if (m_ip_steps) m_ip_steps = 0;   // (more than can be kept: no pictures in between for this picture)
	if (tex) std::memcpy(m_gpu_tex.data() + size_t(lo) * 256, m_textureram.data() + size_t(lo) * 256, bytes);
	else std::memcpy(m_gpu_pal.data() + lo, m_palette_rgb.data() + lo, bytes);
}

// interp_draw: the renderer gets the palette and textures of the picture on display (was), or its own again
void MidVUnit::interp_state(bool was)
{
	if (m_ip_state.empty()) return;
	if (was)
	{
		m_ip_pal_scratch.resize(m_gpu_pal.size());
		m_ip_tex_scratch.resize(m_gpu_tex.size());
		// (the latest first: of a place that was sent twice, the oldest content is the picture's)
		for (auto it = m_ip_state.rbegin(); it != m_ip_state.rend(); ++it)
			if (it->tex)
			{
				std::memcpy(m_ip_tex_scratch.data() + size_t(it->lo) * 256, it->rows.data(), it->rows.size());
				m_gpu->upload_texture_rows(m_ip_tex_scratch.data(), it->lo, it->hi);
			}
			else
			{
				std::memcpy(m_ip_pal_scratch.data() + it->lo, it->pal.data(), it->pal.size() * 4);
				m_gpu->upload_palette(m_ip_pal_scratch.data(), it->lo, it->hi);
			}
		return;
	}
	for (const StateWas &w : m_ip_state)
		if (w.tex) m_gpu->upload_texture_rows(m_gpu_tex.data(), w.lo, w.hi);
		else m_gpu->upload_palette(m_gpu_pal.data(), w.lo, w.hi);
}

// page_control_write: the game begins to draw on `page` - a new picture, whose record starts here
void MidVUnit::interp_begin(int page)
{
	RecPage &r = m_rec[page & 1];
	r.clear();
	r.valid = true;
	if (m_ip_m_page == (page & 1)) m_ip_m_valid = false;
	// (interp3d: the projection loops' runs from here on are this picture's)
	m_pg_page = page & 1;
	m_pg_slot_grp.assign(0x1000, -1); m_pg_slot_pt.assign(0x1000, -1);
	m_pl_seen.clear();
	m_tw_gen[page & 1]++;   // (a slot of the tween belongs to the picture it was taken in)
}

// The plane through a quad's four depth values w (one per corner, on the renderer's scale: larger = nearer), as
// GpuQuad::zp wants it for draw_depth: by least squares (the corners of a quad need not lie in one plane), with the
// first corner as origin; `lift` is added to all of it.
static void depth_plane(GpuQuad &g, const double w[4], double lift)
{
	double mx = 0, my = 0, mw = 0;
	for (int k = 0; k < 4; k++) { mx += g.p[k * 2]; my += g.p[k * 2 + 1]; mw += w[k]; }
	mx /= 4; my /= 4; mw /= 4;
	double sxx = 0, sxy = 0, syy = 0, sxw = 0, syw = 0;
	for (int k = 0; k < 4; k++)
	{
		const double dx = g.p[k * 2] - mx, dy = g.p[k * 2 + 1] - my;
		sxx += dx * dx; sxy += dx * dy; syy += dy * dy; sxw += dx * (w[k] - mw); syw += dy * (w[k] - mw);
	}
	const double det = sxx * syy - sxy * sxy;
	double a = 0, b = 0;
	if (det > 1e-3 * (sxx + syy) * (sxx + syy) && det > 0.05) { a = (sxw * syy - syw * sxy) / det; b = (syw * sxx - sxw * sxy) / det; }
	const double c = mw - a * (mx - g.p[0]) - b * (my - g.p[1]) + lift;
	g.zp[0] = float(a); g.zp[1] = float(b); g.zp[2] = float(c); g.zp[3] = 1.0f;
}

// A car's quads for draw_depth (see gpu_flush_quads): from the corners' depth in zp to the plane the renderer wants.
float MidVUnit::car_planes(GpuQuad *g, int count)
{
	float zmin = 1e30f;
	for (int i = 0; i < count; i++)
		for (int k = 0; k < 4; k++)
			g[i].zp[k] = std::max(g[i].zp[k] - float(i) - ((g[i].flags & 0xb00) == 0x900 ? 30.0f : 0.0f), 1.0f);
	// Labels that lie on an earlier polygon, a little behind it. One unit per place in the order is not always enough:
	// World's blue coupé has its plate 12 units inside the rear face, and the right half of that face is the polygon
	// just four places before the plate - only "KI" of "KIND" showed (15 December 2026). A polygon painted after another
	// that lies less than kLabel units behind it wherever it lies over it on the screen (looked at in 5 x 5 points) is
	// taken just in front of it there. In the original the later polygon is
	// painted over the earlier one anyway; the depth is only there for what lies far apart (a wheel 180 to 300 units
	// behind the body that should hide it), which this leaves as it was. (Only where it lies over it: a plane carried
	// beyond its polygon - the boot lid, seen almost edge on - says nothing, and lifted the rear face 60 units away from
	// the plate in some pictures.)
	{
		constexpr float kLabel = 60.0f;
		struct Fit { double a, b, c; };   // 1/z = a x + b y + c on the screen
		struct Box { float x0, y0, x1, y1; };
		static thread_local std::vector<Fit> fit0, fit;   // (fit0: before any of these shifts, fit: after them)
		static thread_local std::vector<Box> box;
		fit0.resize(size_t(count));
		fit.resize(size_t(count));
		box.resize(size_t(count));
		for (int j = 0; j < count; j++)
		{
			Box &b = box[size_t(j)];
			b = {1e30f, 1e30f, -1e30f, -1e30f};
			for (int k = 0; k < 4; k++)
			{
				b.x0 = std::min(b.x0, g[j].p[k * 2]); b.x1 = std::max(b.x1, g[j].p[k * 2]);
				b.y0 = std::min(b.y0, g[j].p[k * 2 + 1]); b.y1 = std::max(b.y1, g[j].p[k * 2 + 1]);
			}
		}
		const auto plane = [&](int j) {
			double mx = 0, my = 0, mw = 0;
			for (int k = 0; k < 4; k++) { mx += g[j].p[k * 2]; my += g[j].p[k * 2 + 1]; mw += 1.0 / double(g[j].zp[k]); }
			mx /= 4; my /= 4; mw /= 4;
			double sxx = 0, sxy = 0, syy = 0, sxw = 0, syw = 0;
			for (int k = 0; k < 4; k++)
			{
				const double dx = g[j].p[k * 2] - mx, dy = g[j].p[k * 2 + 1] - my, dw = 1.0 / double(g[j].zp[k]) - mw;
				sxx += dx * dx; sxy += dx * dy; syy += dy * dy; sxw += dx * dw; syw += dy * dw;
			}
			const double det = sxx * syy - sxy * sxy;
			Fit f{0, 0, 0};
			if (det > 1e-3 * (sxx + syy) * (sxx + syy) && det > 0.05) { f.a = (sxw * syy - syw * sxy) / det; f.b = (syw * sxx - sxw * sxy) / det; }
			f.c = mw - f.a * mx - f.b * my;
			return f;
		};
		// (is the point inside quad i, not on its edge: a polygon that only meets another at an edge does not lie on it)
		const auto inside = [&](int i, double x, double y) {
			const float *q = g[i].p;
			int pos = 0, neg = 0;
			for (int k = 0; k < 4; k++)
			{
				const int n = (k + 1) & 3;
				const double c = (q[n * 2] - q[k * 2]) * (y - q[k * 2 + 1]) - (q[n * 2 + 1] - q[k * 2 + 1]) * (x - q[k * 2]);
				pos += c > 0; neg += c < 0;
			}
			return pos == 4 || neg == 4;
		};
		for (int j = 0; j < count; j++)
		{
			fit0[size_t(j)] = fit[size_t(j)] = plane(j);
			const Fit fj = fit0[size_t(j)];
			// (5 x 5 points over the polygon)
			double sx[25], sy[25];
			for (int v = 0; v < 5; v++)
				for (int u = 0; u < 5; u++)
				{
					const double fu = u * 0.25, fv = v * 0.25;
					const float *q = g[j].p;
					sx[v * 5 + u] = (1 - fv) * ((1 - fu) * q[0] + fu * q[2]) + fv * ((1 - fu) * q[6] + fu * q[4]);
					sy[v * 5 + u] = (1 - fv) * ((1 - fu) * q[1] + fu * q[3]) + fv * ((1 - fu) * q[7] + fu * q[5]);
				}
			float lift = 0.0f;
			const Box &bj = box[size_t(j)];
			for (int i = 0; i < j; i++)
			{
				const Box &bi = box[size_t(i)];
				if (bi.x0 > bj.x1 || bj.x0 > bi.x1 || bi.y0 > bj.y1 || bj.y0 > bi.y1) continue;
				// Whether j lies on i is decided by where both were before these shifts (fit0): a lift of i in front of
				// something else says nothing about j. How far j goes is measured against i where it is now (fit).
				float worst = 0.0f;
				int over = 0;
				bool onto = true;
				for (int k = 0; k < 25 && onto; k++)
				{
					if (!inside(i, sx[k], sy[k])) continue;
					const double w0 = fit0[size_t(i)].a * sx[k] + fit0[size_t(i)].b * sy[k] + fit0[size_t(i)].c;
					const double wn = fit[size_t(i)].a * sx[k] + fit[size_t(i)].b * sy[k] + fit[size_t(i)].c;
					const double wj = fj.a * sx[k] + fj.b * sy[k] + fj.c;
					if (w0 <= 0 || wn <= 0 || wj <= 0) { onto = false; break; }
					onto = 1.0 / wj - 1.0 / w0 < kLabel;
					worst = std::max(worst, float(1.0 / wj - 1.0 / wn));
					over++;
				}
				// (a little more than the worst point: between the points the part of j over i ends somewhere)
				if (onto && over > 0 && worst > 0.0f) lift = std::max(lift, worst + 3.0f);
			}
			if (lift > 0.0f)
			{
				for (int k = 0; k < 4; k++) g[j].zp[k] = std::max(g[j].zp[k] - lift, 1.0f);
				fit[size_t(j)] = plane(j);   // (labels on labels: the next ones are compared with it where it is now)
			}
		}
	}
	for (int i = 0; i < count; i++)
		for (int k = 0; k < 4; k++) zmin = std::min(zmin, g[i].zp[k]);
	for (int i = 0; i < count; i++)
	{
		double w[4];
		for (int k = 0; k < 4; k++) w[k] = 0.05 + 0.9 * double(zmin) / double(g[i].zp[k]);
		depth_plane(g[i], w, double(i) * 2e-6);
	}
	return zmin;
}

// scene_depth: a car is hidden by what lies in front of it.
//
// The games paint a scene back to front, object by object, and put a car into that order after the piece of ground it
// stands on. Just behind a crest that piece is the far side of the hill: the car is painted over the near side for a
// few pictures, two to five rows of its wheels (Off Road Challenge, El Paso: 7 pictures in 3,600 with the original's
// settings, tracks 3 and 4 about 20; --interp-order 1), and a car can be painted over a wall, a sign or a tree that
// it is behind when its place in the order says so. With the depth of every polygon known (quad_z) that is decided by
// the pixel: the plain polygons painted BEFORE the car that lie in front of some of it are drawn once more, into the
// depth buffer alone and inside the car's rectangle, on the car's own scale of depth, and the car is painted where it
// is nearer (IVideoBackend::draw_depth). What is painted after the car covers it as before.
//  - Only a polygon that lies in front of the WHOLE car hides any of it: its farthest corner nearer than the car's
//    nearest point, by a margin (kOccluderMargin). The piece of road a car stands on reaches to the car and beyond,
//    and a wheel stands a little in it: tested against that piece, the wheels of every car on level ground were cut
//    off at the road's surface, a few rows of them. The far side of a crest, a wall, a sign end before the car.
//  - Not what is right in front of the camera (car_tested): when the camera dips behind a bump for three pictures,
//    the car one drives would be gone for them (the games paint it over the bump: seen with the test above in both
//    Cruis'n games, with the original's settings as well). The car one drives is 1,650 units from the camera in the
//    Cruis'n games and 560 to 780 in Off Road Challenge; nothing nearer than about twice that is tested.
//  - Not what is made of a few polygons: the flames of a car's exhaust and the smoke of its tyres are objects of the
//    cars' kind, pictures on a board that reaches below the road - the road cut them off at its surface.
//  - A texture with see-through texels hides only where it is not see-through (the renderer's own rule).
static constexpr float kOccluderMargin = 1.06f;
static constexpr size_t kMaxOccluders = 768;
static constexpr int kTestedQuads = 8;

MidVUnit::CarBox MidVUnit::car_box(const GpuQuad *g, int count)
{
	CarBox b{1e9f, 1e9f, -1e9f, -1e9f, 1e30f};
	for (int i = 0; i < count; i++)
		for (int k = 0; k < 4; k++)
		{
			b.x0 = std::min(b.x0, g[i].p[k * 2]); b.x1 = std::max(b.x1, g[i].p[k * 2]);
			b.y0 = std::min(b.y0, g[i].p[k * 2 + 1]); b.y1 = std::max(b.y1, g[i].p[k * 2 + 1]);
			if (g[i].zp[k] > 0.0f) b.zmin = std::min(b.zmin, g[i].zp[k]);
		}
	return b;
}

// (into m_occ_q, zp still the corners' depth)
void MidVUnit::car_occluders(const GpuQuad *world, const std::array<float, 4> *wz, size_t world_count, const CarBox &box)
{
	for (const std::pair<int, int> &run : m_painted)
		for (int i = run.first; i < run.first + run.second && size_t(i) < world_count; i++)
		{
			const std::array<float, 4> &z = wz[i];
			if (!(z[0] > 0.0f) || !(z[1] > 0.0f) || !(z[2] > 0.0f) || !(z[3] > 0.0f)) continue;
			if (std::max(std::max(z[0], z[1]), std::max(z[2], z[3])) * kOccluderMargin >= box.zmin) continue;   // (not in front of all of it)
			const GpuQuad &w = world[i];
			if (w.flags & 0x2000) continue;   // (dithered)
			const float *p = w.p;
			if (std::max(std::max(p[0], p[2]), std::max(p[4], p[6])) <= box.x0 || std::min(std::min(p[0], p[2]), std::min(p[4], p[6])) >= box.x1 ||
			    std::max(std::max(p[1], p[3]), std::max(p[5], p[7])) <= box.y0 || std::min(std::min(p[1], p[3]), std::min(p[5], p[7])) >= box.y1) continue;
			m_occ_q.push_back(w);
			for (int k = 0; k < 4; k++) m_occ_q.back().zp[k] = z[size_t(k)];
			if (m_occ_q.size() >= kMaxOccluders) return;
		}
}

// (...and on the scale of the car whose planes were made with zmin)
void MidVUnit::occluder_planes(float zmin)
{
	for (GpuQuad &g : m_occ_q)
	{
		double w[4];
		for (int k = 0; k < 4; k++) w[k] = 0.05 + 0.9 * double(zmin) / (double(g.zp[k]) * double(kOccluderMargin));
		depth_plane(g, w, 0.0);
	}
}

// A car's shadow goes with the car, and so does the dust it throws up (the soft shadows' quads: what the games send
// dithered). They are painted in their own places in the order; behind a crest they lay on the near side of the hill
// with no car above them. A shadow has no depth of its own and takes its car's nearest point, a cloud of dust has
// one (own_depth). The quad is left out when, at its middle, a plain opaque polygon painted before it is nearer by
// the margin - the test the car's own pixels get there. (All of it or none: its edge is soft anyway.)
void MidVUnit::painted_reset()
{
	m_painted.clear();
	m_painted_runs = 0;
	for (std::vector<int> &c : m_painted_cell) c.clear();
}

// (the runs of m_painted that have come since the last call, into the cells)
void MidVUnit::painted_index(const GpuQuad *world, const std::array<float, 4> *wz, size_t world_count)
{
	for (; m_painted_runs < m_painted.size(); m_painted_runs++)
	{
		const std::pair<int, int> &run = m_painted[m_painted_runs];
		for (int i = run.first; i < run.first + run.second && size_t(i) < world_count; i++)
		{
			const std::array<float, 4> &z = wz[i];
			if (!(z[0] > 0.0f) || !(z[1] > 0.0f) || !(z[2] > 0.0f) || !(z[3] > 0.0f)) continue;
			const GpuQuad &w = world[i];
			if ((w.flags & 0x2000) || ((w.flags & 0x300) == 0x100 && (w.flags & 0x800))) continue;   // (dithered, or with see-through texels)
			const float *p = w.p;
			const float x0 = std::min(std::min(p[0], p[2]), std::min(p[4], p[6])), x1 = std::max(std::max(p[0], p[2]), std::max(p[4], p[6]));
			const float y0 = std::min(std::min(p[1], p[3]), std::min(p[5], p[7])), y1 = std::max(std::max(p[1], p[3]), std::max(p[5], p[7]));
			if (!(x0 <= x1) || !(y0 <= y1)) continue;
			// (what lies beyond the cells goes into the cells at the edge: a point out there is looked up in them)
			const int cx0 = std::clamp(int(std::floor((x0 - float(kPaintedX0)) / float(kPaintedCell))), 0, kPaintedW - 1), cx1 = std::clamp(int(std::floor((x1 - float(kPaintedX0)) / float(kPaintedCell))), 0, kPaintedW - 1);
			const int cy0 = std::clamp(int(std::floor((y0 - float(kPaintedY0)) / float(kPaintedCell))), 0, kPaintedH - 1), cy1 = std::clamp(int(std::floor((y1 - float(kPaintedY0)) / float(kPaintedCell))), 0, kPaintedH - 1);
			for (int cy = cy0; cy <= cy1; cy++)
				for (int cx = cx0; cx <= cx1; cx++) m_painted_cell[cy * kPaintedW + cx].push_back(i);
		}
	}
}

bool MidVUnit::shadow_hidden(const GpuQuad &shadow, uint32_t obj, float own_depth, const GpuQuad *world, const std::array<float, 4> *wz, size_t world_count)
{
	if (!obj) return false;
	float depth = own_depth;
	if (!(depth > 0.0f)) for (const std::pair<uint32_t, float> &c : m_cars) if (c.first == obj) depth = depth > 0.0f ? std::min(depth, c.second) : c.second;
	// (nor what is right in front of the camera: the dust of the car one drives)
	if (!(depth > 0.0f) || depth > 1e29f || depth < (m_offroad ? 1400.0f : 3000.0f)) return false;
	const float x = 0.25f * (shadow.p[0] + shadow.p[2] + shadow.p[4] + shadow.p[6]), y = 0.25f * (shadow.p[1] + shadow.p[3] + shadow.p[5] + shadow.p[7]);
	// (is the painted quad i nearer there, by the margin)
	auto hides = [&](int i) {
		const std::array<float, 4> &z = wz[i];
		if (std::max(std::max(z[0], z[1]), std::max(z[2], z[3])) * kOccluderMargin >= depth) return false;
		const GpuQuad &w = world[i];
		int pos = 0, neg = 0;
		for (int k = 0; k < 4; k++)
		{
			const float *a = w.p + k * 2, *b = w.p + ((k + 1) & 3) * 2;
			const float c = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
			pos += c > 0.0f; neg += c < 0.0f;
		}
		if (pos && neg) return false;
		// (its depth at that point: 1 / depth is even across the screen)
		GpuQuad plane = w;
		double inv[4];
		for (int k = 0; k < 4; k++) inv[k] = 1.0 / double(z[size_t(k)]);
		depth_plane(plane, inv, 0.0);
		const float at = plane.zp[0] * (x - w.p[0]) + plane.zp[1] * (y - w.p[1]) + plane.zp[2];
		return at > 0.0f && kOccluderMargin / at < depth;
	};
	// Only the painted quads that reach into the cell of that point (painted_index; a point beyond the cells - many
	// shadows lie outside the picture - in the cell at the edge, where the quads out there are)
	if (!(x == x) || !(y == y)) return false;
	const int cx = std::clamp(int(std::floor((std::clamp(x, -30000.0f, 30000.0f) - float(kPaintedX0)) / float(kPaintedCell))), 0, kPaintedW - 1);
	const int cy = std::clamp(int(std::floor((std::clamp(y, -30000.0f, 30000.0f) - float(kPaintedY0)) / float(kPaintedCell))), 0, kPaintedH - 1);
	painted_index(world, wz, world_count);
	for (const int i : m_painted_cell[cy * kPaintedW + cx]) if (hides(i)) return true;
	return false;
}

// Is a run of `count` quads of the object `obj` tested: a car of its own (not a flame, not smoke) that is not right
// in front of the camera - by the object's nearest point in the batch (m_cars).
bool MidVUnit::car_tested(uint32_t obj, int count) const
{
	if (count < kTestedQuads) return false;
	float nearest = 1e30f;
	for (const std::pair<uint32_t, float> &c : m_cars) if (c.first == obj) nearest = std::min(nearest, c.second);
	// (Off Road Challenge: the runs that come here are the opponents' trucks alone - gpu_add_quad - so the limit is not
	// needed for the truck one drives. It was 1,400 until 29 November 2026, and an opponent nearer than that was
	// painted over a truck in front of it when the game's order had it later: the user's picture of a blue truck
	// standing on the bonnet of the yellow one beside it, "falsche Reihenfolge der Autos".)
	return nearest < 1e29f && nearest >= (m_offroad ? 300.0f : 3000.0f);
}

void MidVUnit::car_draw(int page, const GpuQuad *world, const std::array<float, 4> *wz, size_t world_count, GpuQuad *car, const GpuQuad *plain, int count, bool own_depth, bool tested, int announced)
{
	m_occ_q.clear();
	if (tested) car_occluders(world, wz, world_count, car_box(car, count));
	// (nothing in front of it and its parts in their order: painted as plain quads, with the texture's perspective)
	if (m_occ_q.empty() && !own_depth && plain) { m_gpu->draw(page, plain, count); return; }
	occluder_planes(car_planes(car, count));
	m_gpu->draw_depth(page, car, count, m_occ_q.data(), int(m_occ_q.size()), own_depth, announced);
}

// The picture `t` of the way (0..1) from the picture before to the one on `page` (the one interp_match last worked
// on), drawn on page 2. own_state: the renderer is given the palette and textures of that picture for it (not when the
// picture is drawn ahead: the renderer has them then).
void MidVUnit::interp_draw(float t, int page, bool own_state)
{
	struct Timed { MidVUnit &m; double t0; ~Timed() { const double d = perf_now_ms() - t0; m.interp_draw_ms += d; m.interp_draw_max = std::max(m.interp_draw_max, d); } } timed{*this, perf_now_ms()};
	const RecPage &r = m_rec[page & 1];
	if (interp_test_t > 0) t = interp_test_t;
	// The quads of the picture in between: each quad of the record, moved (m_ip_at: where quad i of the record is in
	// this list), and with them the polygons that have left the picture, on from where they were, each at its place in
	// the order (m_ip_gone).
	// (Earlier ways to keep the backdrop from showing between them, kept out: large polygons at the picture's edge
	// right under themselves, in their place in the order - a piece of pavement then lay over the car that had been
	// painted before it; the corners outside the picture held where they are - the textures at the picture's edges
	// warped; and such polygons where the new picture has them before all of the 3D world, wherever nothing covers
	// them - enough for the bottom edge, not for a gap in the middle of the road. Now: draw_where below.)
	const bool matched = m_ip_m_page == (page & 1) || m_ip_page == (page & 1);
	// tween: the 3D world as the game drew it for this place on the way (tween_run) - what the record has of the
	// drawing routine (its commands tw0 .. tw1) is left out and the second run's record painted in its place
	int tw0 = -1, tw1 = -1, twq0 = 0, twq1 = 0;
	if (tween && tween_test != 2 && m_tw_ok && m_tw_ok_page == (page & 1) && std::fabs(m_tw_ok_t - t) < 1e-4f && t <= 0.999f)
		for (const TwSlot &sl : m_tw_slot)
			if (sl.serial == m_tw_ok_serial && sl.valid && sl.page == (page & 1) && size_t(sl.cmd1) <= r.cmd.size() && size_t(sl.q1) <= r.q.size()) { tw0 = sl.cmd0; tw1 = sl.cmd1; twq0 = sl.q0; twq1 = sl.q1; }
	const bool tw = tw0 >= 0;
	m_ip_q.clear();
	m_ip_q.reserve(r.q.size() + 256);
	m_ip_at.resize(r.q.size() + 1);
	m_ip_qz.clear();   // (scene_depth: the corners' depth of m_ip_q's quads, where they are in this picture)
	size_t gone = 0;
	for (size_t i = 0; i < r.q.size(); i++)
	{
		GpuQuad g = r.q[i];
		const uint8_t kind = i < m_ip_kind.size() ? m_ip_kind[i] : 0;
		for (; matched && !tw && gone < m_ip_gone.size() && m_ip_gone[gone].at <= int(i); gone++)
		{
			const IpGone &e = m_ip_gone[gone];
			if (e.at != int(i) || t > 0.999f) continue;   // (at the end of the way they are gone: the new picture has none of them)
			GpuQuad f = e.q;
			for (int k = 0; k < 8; k++) f.p[k] = e.q.p[k] + (e.to[k] - e.q.p[k]) * t;
			m_ip_q.push_back(f);
		}
		m_ip_at[i] = uint32_t(m_ip_q.size());
		if (scene_depth)
		{
			m_ip_qz.resize(m_ip_q.size(), {0.0f, 0.0f, 0.0f, 0.0f});
			m_ip_qz.push_back({r.tag[i].z[0], r.tag[i].z[1], r.tag[i].z[2], r.tag[i].z[3]});
		}
		// interp3d: a polygon of a paired object - its corners projected with the matrix that is `t` of the way
		if (matched && interp3d && t <= 0.999f && i < m_ip_v2.size() && m_ip_v2[i] && r.tag[i].grp1 > 0 && size_t(r.tag[i].grp1) <= r.pg.size() && size_t(r.tag[i].grp1) <= m_ip_pg_pair.size() && m_ip_pg_pair[size_t(r.tag[i].grp1) - 1] >= 0)
		{
			const size_t grp = size_t(r.tag[i].grp1) - 1;
			float d[8]; double zt[4], zn[4];
			if (proj_between(r.pg[grp], m_ip_pg_was[grp], r.pgv.data(), r.pgs.data(), r.tag[i].pt, t, d, zt, zn))
			{
				const float facing = quad_area(g.p);
				for (int k = 0; k < 8; k++) g.p[k] += d[k];
				// (A face that was not in the picture before and is turned away where it is now: not in view yet.)
				const uint8_t has = i < m_ip_has.size() ? m_ip_has[i] : 0;
				if ((has == 0 || has == 2) && facing * quad_area(g.p) <= 0) for (int k = 0; k < 8; k++) g.p[k] = 0.0f;
				float zm[4];
				bool deep = true;
				for (int k = 0; k < 4; k++)
				{
					zm[k] = r.tag[i].z[k] > 0 && zn[k] > 0 && zt[k] > 0 ? float(double(r.tag[i].z[k]) * zt[k] / zn[k]) : 0.0f;
					deep = deep && zm[k] > 0;
				}
				if (deep && scene_depth) for (int k = 0; k < 4; k++) m_ip_qz.back()[size_t(k)] = zm[k];
				if (deep && kind == 0 && g.zp[0] > 0 && g.zp[1] > 0 && g.zp[2] > 0 && g.zp[3] > 0)
				{
					const float fade = std::max(std::max(g.zp[0], g.zp[1]), std::max(g.zp[2], g.zp[3]));
					const float nearest = std::min(std::min(zm[0], zm[1]), std::min(zm[2], zm[3]));
					for (int k = 0; k < 4; k++) g.zp[k] = (nearest / zm[k]) * fade;
				}
				// (a car's parts hide each other by their depth - zp is the depth itself there: every part's where it is now)
				if (kind == 2) for (int k = 0; k < 4; k++) if (g.zp[k] > 0 && zn[k] > 0 && zt[k] > 0) g.zp[k] = float(double(g.zp[k]) * zt[k] / zn[k]);
				m_ip_q.push_back(g);
				continue;
			}
		}
		if (i < m_ip_has.size() && m_ip_has[i])
		{
			const GpuQuad &a = m_ip_from[i];
			const std::array<float, 4> &za = m_ip_za[i], &zb = m_ip_zb[i];
			float zm[4] = {};
			bool deep = true;
			for (int k = 0; k < 4; k++)
			{
				// With the depth before and now: where a point is that moves evenly in space (x = X / Z: the places on the
				// screen weighted by the depth). Without: evenly on the screen.
				const size_t c = size_t(k);
				if (za[c] > 0 && zb[c] > 0)
				{
					const float w0 = (1.0f - t) * za[c], w1 = t * zb[c];
					g.p[k * 2] = (w0 * a.p[k * 2] + w1 * g.p[k * 2]) / (w0 + w1);
					g.p[k * 2 + 1] = (w0 * a.p[k * 2 + 1] + w1 * g.p[k * 2 + 1]) / (w0 + w1);
					zm[k] = w0 + w1;
				}
				else
				{
					g.p[k * 2] = a.p[k * 2] + (g.p[k * 2] - a.p[k * 2]) * t;
					g.p[k * 2 + 1] = a.p[k * 2 + 1] + (g.p[k * 2 + 1] - a.p[k * 2 + 1]) * t;
					deep = false;
				}
			}
			// (a piece of a cut polygon: the places in the texture go with the corners)
			if (m_ip_has[i] == 5) for (int k = 0; k < 8; k++) g.t[k] = a.t[k] + (g.t[k] - a.t[k]) * t;
			// The depth the renderer gets, for the corners where they are now: a car's parts hide each other by it
			// (zp is the depth itself there), a polygon's texture is laid on with it (nearest depth / depth, times the
			// fade - which is what the nearest corner has).
			if (deep && scene_depth) for (int k = 0; k < 4; k++) m_ip_qz.back()[size_t(k)] = zm[k];
			if (deep && kind == 2) for (int k = 0; k < 4; k++) g.zp[k] = zm[k];
			else if (deep && kind == 0 && g.zp[0] > 0 && g.zp[1] > 0 && g.zp[2] > 0 && g.zp[3] > 0)
			{
				const float fade = std::max(std::max(g.zp[0], g.zp[1]), std::max(g.zp[2], g.zp[3]));
				const float nearest = std::min(std::min(zm[0], zm[1]), std::min(zm[2], zm[3]));
				for (int k = 0; k < 4; k++) g.zp[k] = (nearest / zm[k]) * fade;   // (the order gpu_add_quad has: the same number at the way's end)
			}
			else if (kind == 2 && m_ip_has[i] != 2)
				for (int k = 0; k < 4; k++) if (a.zp[k] > 0 && g.zp[k] > 0) g.zp[k] = a.zp[k] + (g.zp[k] - a.zp[k]) * t;
		}
		m_ip_q.push_back(g);
	}
	m_ip_at[r.q.size()] = uint32_t(m_ip_q.size());
	// (a range of the record in this list: the quads before a quad belong to it, so a range begins where the last quad
	// before it ends)
	auto first_of = [&](int i) { return i > 0 ? int(m_ip_at[size_t(i) - 1]) + 1 : 0; };
	auto count_of = [&](int i, int n) { return n > 0 ? int(m_ip_at[size_t(i + n) - 1]) + 1 - first_of(i) : 0; };
	bool overlay = false;
	if (own_state) interp_state(true);
	// What is laid under the 3D world (interp_match: m_ip_mask, m_ip_under) goes between the backdrop and the world's
	// first polygon. The renderer is told a batch's quads before it paints them (occlude) and wants nothing announced
	// while it paints these: the batch that holds the world's first polygon is announced and painted in two parts.
	const int under_at = matched && !tw && interp_fill && t < 0.999f && !m_ip_mask.empty() && !m_ip_under.empty() ? m_ip_fill_at : -1;
	bool under_done = under_at < 0;
	int batch_end = 0;   // the end of the batch being painted (its quads' places are announced up to there)
	auto under = [&]() {
		// (what the moved polygons cover for certain need not be shaded: the large solid ones of the plain 3D world)
		m_ip_cover.clear();
		for (size_t i = size_t(under_at); i < r.q.size() && i < m_ip_kind.size(); i++)
		{
			if (m_ip_kind[i] != 0 || (r.tag[i].key & 1)) continue;
			const GpuQuad &g = m_ip_q[m_ip_at[i]];
			if (solid_large(g, 2048.0f)) m_ip_cover.push_back(g);
		}
		m_gpu->draw_where(2, m_ip_mask.data(), int(m_ip_mask.size()), m_ip_cover.data(), int(m_ip_cover.size()), m_ip_under.data(), int(m_ip_under.size()));
		under_done = true;
	};
	// (the order, see interp_match: before the object whose first quad is `at`, the polygons that touch it now and
	// are to lie under it; they are not painted again at their own place)
	// (the list is in the record's order, not the painting's - a car's quads lie behind its batch's: looked up each time)
	auto pull_at = [&](int at) { return std::lower_bound(m_ip_pull.begin(), m_ip_pull.end(), uint32_t(at), [](const IpPull &l, uint32_t v) { return l.before < v; }); };
	auto pull = [&](int at) {
		auto it = pull_at(at);
		if (it == m_ip_pull.end() || int(it->before) != at) return;
		float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
		for (uint32_t i = it->before; i < it->before + it->count && i < r.q.size(); i++)
		{
			const GpuQuad &g = m_ip_q[m_ip_at[i]];
			for (int k = 0; k < 8; k += 2) { box[0] = std::min(box[0], g.p[k]); box[1] = std::min(box[1], g.p[k + 1]); box[2] = std::max(box[2], g.p[k]); box[3] = std::max(box[3], g.p[k + 1]); }
		}
		m_ip_early.clear();
		for (; it != m_ip_pull.end() && int(it->before) == at; ++it)
		{
			GpuQuad &g = m_ip_q[m_ip_at[it->quad]];
			if (quad_area(g.p) == 0 || !quad_in_box(g.p, box)) continue;
			m_ip_early.push_back(g);
			for (int k = 0; k < 8; k++) g.p[k] = 0;
		}
		if (!m_ip_early.empty()) m_gpu->draw_over(2, m_ip_early.data(), int(m_ip_early.size()));
	};
	const bool reorder = matched && !tw && t < 0.999f && !m_ip_pull.empty();
	// scene_depth (car_draw): the cars with their nearest depth, and the plain quads painted so far
	painted_reset();
	m_ip_qz.resize(scene_depth ? m_ip_q.size() : 0, {0.0f, 0.0f, 0.0f, 0.0f});
	if (scene_depth)
	{
		m_cars.clear();
		for (const RecCmd &c : r.cmd)
		{
			if (c.kind != 2 && c.kind != 6) continue;
			float nearest = 1e30f;
			for (int i = first_of(c.first), end = i + count_of(c.first, c.count); i < end && size_t(i) < m_ip_qz.size(); i++)
				for (float z : m_ip_qz[size_t(i)]) if (z > 0.0f) nearest = std::min(nearest, z);
			m_cars.push_back({c.obj, nearest});
		}
	}
	// a run of plain quads, cut where an object begins that something is to be painted before
	auto plain = [&](int first, int count) {
		if (reorder)
			for (auto it = pull_at(first); it != m_ip_pull.end() && int(it->before) < first + count; it = pull_at(first + 1))
			{
				const int at = int(it->before);
				if (at > first) m_gpu->draw(2, m_ip_q.data() + first_of(first), count_of(first, at - first));
				pull(at);
				count -= at - first; first = at;
				if (count <= 0) break;
			}
		if (count > 0) m_gpu->draw(2, m_ip_q.data() + first_of(first), count_of(first, count));
};
auto painted = [&](int first, int count) { if (scene_depth && count > 0) m_painted.push_back({first_of(first), count_of(first, count)}); };
	bool tw_done = !tw;
	for (size_t ci = 0; ci < r.cmd.size(); ci++)
	{
		const RecCmd &c = r.cmd[ci];
		if (!tw_done && int(ci) >= tw0) { tween_replay(r, twq0, twq1); tw_done = true; }
		if (tw && int(ci) >= tw0 && int(ci) < tw1 && c.kind != 3 && c.kind != 4) continue;
		switch (c.kind)
		{
		case 5:
			batch_end = c.first + c.count;
			if (!under_done && under_at <= c.first) under();
			if (!under_done && under_at < batch_end) m_gpu->occlude(2, m_ip_q.data() + first_of(c.first), count_of(c.first, under_at - c.first));
			else m_gpu->occlude(2, m_ip_q.data() + first_of(c.first), count_of(c.first, c.count));
			break;
		case 0:
			if (!under_done && under_at < c.first + c.count)
			{
				// (the part before the world's first polygon, what is laid under, and the rest of the batch announced anew)
				const int before = std::max(0, under_at - c.first);
				if (before > 0) plain(c.first, before);
				under();
				if (batch_end > under_at) m_gpu->occlude(2, m_ip_q.data() + first_of(under_at), count_of(under_at, batch_end - under_at));
				plain(c.first + before, c.count - before);
				painted(c.first, c.count);
				break;
			}
			plain(c.first, c.count);
			painted(c.first, c.count);
			break;
		case 1:
			if (scene_depth)
			{
				// (a shadow whose car is hidden behind the ground at that place is not painted: shadow_hidden. Between the
				// record's quads lie those that have left the picture; they stay.)
				m_shadow_q.assign(m_ip_q.begin() + first_of(c.first), m_ip_q.begin() + first_of(c.first) + count_of(c.first, c.count));
				for (int i = c.first; i < c.first + c.count && size_t(i) < r.tag.size(); i++)
				{
					const GpuQuad &g = m_ip_q[m_ip_at[size_t(i)]];
					const std::array<float, 4> &z = m_ip_qz[m_ip_at[size_t(i)]];
					const float own = z[0] > 0.0f && z[1] > 0.0f && z[2] > 0.0f && z[3] > 0.0f ? std::min(std::min(z[0], z[1]), std::min(z[2], z[3])) : 0.0f;
					if ((g.flags & 0x2000) && !(r.tag[size_t(i)].key & 1) && shadow_hidden(g, r.tag[size_t(i)].obj, own, m_ip_q.data(), m_ip_qz.data(), m_ip_qz.size()))
						for (int k = 0; k < 8; k++) m_shadow_q[size_t(int(m_ip_at[size_t(i)]) - first_of(c.first))].p[k] = 0.0f;
				}
				m_gpu->draw_shadows(2, m_shadow_q.data(), int(m_shadow_q.size()));
				break;
			}
			m_gpu->draw_shadows(2, m_ip_q.data() + first_of(c.first), count_of(c.first, c.count));
			break;
		case 2:
			if (reorder) pull(c.first);
			car_draw(2, m_ip_q.data(), m_ip_qz.data(), m_ip_qz.size(), m_ip_q.data() + first_of(c.first), nullptr, count_of(c.first, c.count), true, scene_depth && car_tested(c.obj, c.count), 0);
			break;
		case 6:
		{
			// (plain quads that are a car: tested against what was painted before it, see gpu_flush_quads)
			if (!under_done && under_at < c.first + c.count) { under(); if (batch_end > c.first) m_gpu->occlude(2, m_ip_q.data() + first_of(c.first), count_of(c.first, batch_end - c.first)); }
			if (reorder) pull(c.first);
			const int first = first_of(c.first), count = count_of(c.first, c.count);
			m_test_q.assign(m_ip_q.begin() + first, m_ip_q.begin() + first + count);
			for (int i = 0; i < count; i++) for (int k = 0; k < 4; k++) m_test_q[size_t(i)].zp[k] = size_t(first + i) < m_ip_qz.size() ? m_ip_qz[size_t(first + i)][size_t(k)] : 0.0f;
			bool deep = scene_depth;
			for (const GpuQuad &g : m_test_q) deep = deep && g.zp[0] > 0.0f && g.zp[1] > 0.0f && g.zp[2] > 0.0f && g.zp[3] > 0.0f;
			car_draw(2, m_ip_q.data(), m_ip_qz.data(), m_ip_qz.size(), m_test_q.data(), m_ip_q.data() + first, count, false, deep && car_tested(c.obj, c.count), count);
			painted(c.first, c.count);
			break;
		}
		case 3: interp_overlay(r, c); overlay = true; break;
		case 4: m_gpu->clear_margins(2); break;
		}
	}
	if (!tw_done) tween_replay(r, twq0, twq1);
	// the renderer's copy of the layer as the game left it (rows sent earlier are drawn again with every later upload)
	if (overlay && m_ovl_mirror.size() == 512u * 512u) m_gpu->restore_overlay(m_ovl_mirror.data());
	if (own_state) interp_state(false);
	interp_pictures++;
}

// ---------------------------------------------------------------------------------------------------------------------
// The game draws the picture in between itself (tween).
//
// interp3d above moves the corners of the NEW picture's polygons: which faces of a model are sent, where the game
// cut a polygon at the near plane and in which order things are painted stay the new picture's - a wheel half a
// turn back has no faces, a piece of road is cut where it is cut now. The user's Konami Viper recompilation
// (runtime/interp.c there) does not have these faults because the GAME draws the picture in between: its display
// list is run again with the objects' matrices part of the way. The same here:
//
//  - When the game's drawing routine begins (m_tw_entry: DIRQ in Cruis'n USA, the routine that goes through the
//    object lists), the machine's memory and the processor are kept (a TwSlot); while it runs, every run of a
//    projection loop is kept with the points it left when the loop ended (tween_hook).
//  - For a picture in between (tween_run, at a vblank, between two of the processor's runs): the machine as it is
//    is set aside, the kept one is put in its place, and the drawing routine runs a second time. At the end of
//    each projection loop the points it has just computed are replaced by the points part of the way from the
//    picture before (tween_points) - and the game's own code then does with them what it does: which faces look
//    at the camera, the cuts at the near plane and the picture's edge, the order, the polygons it sends. Those go
//    into a record of their own (m_tw_rec), not to the renderer. Then the machine is put back: memory, processor,
//    and nothing the second run wrote to a device has been passed on (bus_write).
//  - interp_draw paints that record in place of what the first run sent (tween_replay); sky, HUD and the CPU-drawn
//    rows, which the routine does not draw, go the 2D way as before.
//
// Where a point is part of the way: the object's points in the camera's space of both pictures (read back from the
// list, as interp3d does) give its motion - the rotation that fits them best (Horn's method: the largest
// eigenvector of a 4x4 matrix made from the points' products; it also holds for a flat thing, which the fitted
// linear map of interp3d did not) and the move of their middle. The rotation goes the shorter arc at an even rate
// (as a quaternion, like Viper's blend), the middle a straight line, and what a point does besides - a model that
// changes its shape - a straight line too. At the way's end that is the new picture's point exactly.
//
// The test (--tween-test 1): the second run with nothing changed must send what the first run sent, polygon for
// polygon (--tween-log 1 prints how many were the same).

void MidVUnit::tween_find()
{
	for (uint32_t &e : m_tw_exit) e = ~0u;
	for (int k = 0; k < kProjLoops; k++) m_cpu->hook_pc[48 + k] = ~0u;
	for (int k = 64; k < 69; k++) m_cpu->hook_pc[k] = ~0u;
	for (TwSlot &s : m_tw_slot) s = TwSlot{};
	m_tw_cur = -1; m_tw_ok = false; m_tw_open = TwOpen{}; m_tw_table = 0;
	// The routine that draws the 3D world. Cruis'n USA 4.4 / 4.5: DIRQ, by the source's name (given). Otherwise the
	// routine the first projection loop lies in: the nearest place before it that is called, from one place only
	// (Cruis'n World 2.4 / 2.5: 5D, called from the main loop like DIRQ).
	if (m_tw_entry == ~0u && !m_offroad && m_pl_pc[0] != ~0u)
	{
		uint32_t first = ~0u;
		for (int k = 0; k < kProjLoops; k++) first = std::min(first, m_pl_pc[k]);
		for (uint32_t e = first; e > 0x40 && e + 0x400 > first && m_tw_entry == ~0u; e--)
		{
			int calls = 0;
			for (uint32_t i = 0x40; i < 0x20000 && i < m_ram0.size() && calls < 2; i++) calls += m_ram0[i] == (0x62000000u | e);
			if (calls == 1) m_tw_entry = e;
			else if (calls > 1) break;
		}
	}
	if (m_tw_entry == ~0u) return;
	// (the places the routine is called from - CALL: 62 and the address -, behind which it returns: up to four)
	int calls = 0;
	for (uint32_t i = 0x40; i < 0x20000 && i < m_ram0.size(); i++) if (m_ram0[i] == (0x62000000u | m_tw_entry)) { if (calls < 4) m_tw_exit[calls] = i + 1; calls++; }
	if (calls < 1 || calls > 4) { m_tw_entry = ~0u; for (uint32_t &e : m_tw_exit) e = ~0u; }
	else
	{
		for (int k = 0; k < kProjLoops; k++) m_cpu->hook_pc[48 + k] = !m_offroad && m_pl_pc[k] != ~0u ? m_tw_end_pc[k] : ~0u;
		m_cpu->hook_pc[64] = m_tw_entry;
		for (int k = 0; k < 4; k++) m_cpu->hook_pc[65 + k] = m_tw_exit[k];
	}
	half_find();
	if (std::getenv("ROMPATCH_LOG"))
	{
		std::fprintf(stderr, "Drawing routine: %06X, returns to %06X %06X %06X %06X (%d calls); the loops end before", m_tw_entry, m_tw_exit[0], m_tw_exit[1], m_tw_exit[2], m_tw_exit[3], calls);
		for (int k = 0; k < kProjLoops; k++) if (m_pl_pc[k] != ~0u) std::fprintf(stderr, " %06X", m_tw_end_pc[k]);
		std::fprintf(stderr, "%c", 10);
	}
}

// 0: not one of the tween's places, or done and the other hooks may look at it; 2: the second run has ended
int MidVUnit::tween_hook(uint32_t pc)
{
	if (half_step) if (const int h = half_hook(pc)) return h;
	if (!interpolate || !tween || m_tw_entry == ~0u) return 0;
	if (pc == m_tw_entry)
	{
		m_tw_seen.clear(); m_tw_seen_obj.clear(); m_tw_open.on = false;
		if (m_tw_run || !m_gpu || m_is_twin) return 0;
		// (what was sent before the routine is a batch of its own: the routine's part of the record can be told apart)
		gpu_flush_quads();
		const int page = (m_page_control >> 2) & 1;
		m_tw_cur = int(m_tw_serial % uint64_t(kTwSlots));
		tween_free_slot(m_tw_cur);   // (the twin may still be reading it)
		TwSlot &s = m_tw_slot[m_tw_cur];
		s.serial = ++m_tw_serial; s.frame = m_frame_count; s.page = page; s.gen = m_tw_gen[page]; s.valid = false; s.open = true;
		s.ret = ram_peek(m_cpu->reg(20));   // (the call has put it on the stack)
		s.g.clear(); s.w.clear();
		s.ram0 = m_ram0; s.ram1 = m_ram1; s.iram.assign(m_iram_page, m_iram_page + 0x1000);
		m_cpu->save_state(s.cpu);
		const RecPage &r = m_rec[page];
		s.cmd0 = int(r.cmd.size()); s.q0 = int(r.q.size());
		if (m_tw_ok && m_tw_ok_page == page) m_tw_ok = false;
		return 0;
	}
	if (pc == m_tw_exit[0] || pc == m_tw_exit[1] || pc == m_tw_exit[2] || pc == m_tw_exit[3])
	{
		if (m_tw_run) { if (m_tw_now && pc == m_tw_now->ret) { m_tw_done = true; m_cpu->skip_rest_of_slice(); return 2; } return 0; }
		if (m_tw_cur >= 0 && m_tw_slot[m_tw_cur].open && pc == m_tw_slot[m_tw_cur].ret)
		{
			TwSlot &s = m_tw_slot[m_tw_cur];
			gpu_flush_quads();
			const RecPage &r = m_rec[s.page & 1];
			s.cmd1 = int(r.cmd.size()); s.q1 = int(r.q.size()); s.open = false;
			s.valid = r.valid && s.gen == m_tw_gen[s.page & 1] && s.cmd1 >= s.cmd0 && s.q1 >= s.q0;
			// (a picture the routine draws more than once - two views - is not one the tween knows)
			for (TwSlot &o : m_tw_slot) if (&o != &s && o.page == s.page && o.gen == s.gen && o.serial) { o.valid = false; s.valid = false; }
			// (the order the objects were painted in: the next picture's way to it asks for it, see tween_replay)
			s.rank.clear();
			uint32_t place = 0;
			for (int ci = s.cmd0; s.valid && ci < s.cmd1; ci++)
			{
				const RecCmd &c = r.cmd[size_t(ci)];
				if (c.kind > 2 && c.kind != 6) continue;
				for (int i = c.first; i < c.first + c.count && size_t(i) < r.tag.size(); i++, place++) if (!(r.tag[size_t(i)].key & 1)) s.rank.emplace(r.tag[size_t(i)].obj, place);
			}
			// (the twin begins with the picture in between now, while the game goes on)
			if (s.valid) tween_submit(m_tw_cur);
		}
		return 0;
	}
	for (int k = 0; k < kProjLoops; k++)
	{
		if (m_pl_pc[k] == ~0u || pc != m_tw_end_pc[k]) continue;
		if (!m_tw_open.on || m_tw_open.loop != k) return 0;
		m_tw_open.on = false;
		// (how many points it left: by where the list's pointer stands - a loop can leave two per point of the model,
		// and the loop for a car's wheels in Cruis'n World, 580, leaves four: with a limit of two only the first
		// quarter of a wheel's points was on its way, and the wheels stood still under a car that moved - the user,
		// 30 November 2026: "Position der Raeder springen?")
		{
			const uint32_t words = m_cpu->reg(11) - m_tw_open.dst;
			if (words % 3u == 0 && words >= 3u * m_tw_open.n && words <= 12u * m_tw_open.n + 24u) m_tw_open.n = words / 3u;
		}
		if (m_tw_run) { tween_points(); return 0; }
		if (m_tw_cur < 0 || !m_tw_slot[m_tw_cur].open) return 0;
		TwSlot &s = m_tw_slot[m_tw_cur];
		const TwOpen &o = m_tw_open;
		TwGroup g;
		g.obj = o.obj; g.src = o.src; g.ord = o.ord; g.idx = o.idx; g.dst = o.dst; g.n = o.n; g.table = o.table; g.limit = o.limit; g.first = uint32_t(s.w.size());
		for (uint32_t i = 0; i < 3u * o.n; i++) s.w.push_back(ram_peek(o.dst + i));
		s.g.push_back(g);
		return 0;
	}
	return 0;
}

// The group of the picture before that a group of this one continues: the same object, model and run - or, when
// there is none, the same object's run of that number with whatever model (a flag in the wind has another model in
// every picture; same_model: only one with as many points, where the points themselves are paired).
const MidVUnit::TwGroup *MidVUnit::tween_before(const TwGroup &g, bool same_model)
{
	if (!m_tw_was || !g.obj) return nullptr;
	const auto at = m_tw_was_at.find((uint64_t(g.obj) << 32) ^ (uint64_t(g.src) << 8) ^ (uint64_t(g.kind & 12) << 28) ^ g.ord);
	if (at != m_tw_was_at.end())
	{
		const TwGroup &h = m_tw_was->g[at->second];
		if (h.obj == g.obj && h.src == g.src && h.ord == g.ord && h.kind == g.kind && h.n == g.n) return &h;
	}
	const auto by = m_tw_was_obj.find((uint64_t(g.obj) << 32) ^ (uint64_t(g.kind) << 24) ^ g.idx);
	if (by == m_tw_was_obj.end()) return nullptr;
	const TwGroup &h = m_tw_was->g[by->second];
	if (h.obj != g.obj || h.kind != g.kind || h.idx != g.idx || (same_model && h.n != g.n)) return nullptr;
	return &h;
}

// The rotation (a unit quaternion w, x, y, z) that turns the points a onto the points b best, both about their
// middles: Horn's closed form. s: the sums of a's coordinates times b's (s[3 * i + j] = sum of a_i b_j).
static void horn_rotation(const double *s, double *q)
{
	double n[4][4] = {
		{s[0] + s[4] + s[8], s[5] - s[7], s[6] - s[2], s[1] - s[3]},
		{s[5] - s[7], s[0] - s[4] - s[8], s[1] + s[3], s[6] + s[2]},
		{s[6] - s[2], s[1] + s[3], -s[0] + s[4] - s[8], s[5] + s[7]},
		{s[1] - s[3], s[6] + s[2], s[5] + s[7], -s[0] - s[4] + s[8]}};
	double v[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
	// (Jacobi's rotations: a symmetric 4x4 is diagonal after a few sweeps)
	for (int sweep = 0; sweep < 24; sweep++)
	{
		double off = 0, all = 0;
		for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { all += n[i][j] * n[i][j]; if (i != j) off += n[i][j] * n[i][j]; }
		if (!(off > 1e-26 * all)) break;
		for (int p = 0; p < 3; p++)
			for (int r = p + 1; r < 4; r++)
			{
				if (std::fabs(n[p][r]) < 1e-300) continue;
				const double theta = (n[r][r] - n[p][p]) / (2.0 * n[p][r]);
				const double t = (theta >= 0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0)), c = 1.0 / std::sqrt(t * t + 1.0), sn = t * c;
				for (int k = 0; k < 4; k++) { const double x = n[k][p], y = n[k][r]; n[k][p] = c * x - sn * y; n[k][r] = sn * x + c * y; }
				for (int k = 0; k < 4; k++) { const double x = n[p][k], y = n[r][k]; n[p][k] = c * x - sn * y; n[r][k] = sn * x + c * y; }
				for (int k = 0; k < 4; k++) { const double x = v[k][p], y = v[k][r]; v[k][p] = c * x - sn * y; v[k][r] = sn * x + c * y; }
			}
	}
	int best = 0;
	for (int i = 1; i < 4; i++) if (n[i][i] > n[best][best]) best = i;
	double l = 0;
	for (int k = 0; k < 4; k++) { q[k] = v[k][best]; l += q[k] * q[k]; }
	l = l > 0 ? 1.0 / std::sqrt(l) : 0.0;
	if (!(l > 0)) { q[0] = 1; q[1] = q[2] = q[3] = 0; return; }
	for (int k = 0; k < 4; k++) q[k] *= l;
	if (q[0] < 0) for (int k = 0; k < 4; k++) q[k] = -q[k];   // (the shorter arc)
}

static void quat_matrix(const double *q, double *r)
{
	const double w = q[0], x = q[1], y = q[2], z = q[3];
	r[0] = 1 - 2 * (y * y + z * z); r[1] = 2 * (x * y - z * w); r[2] = 2 * (x * z + y * w);
	r[3] = 2 * (x * y + z * w); r[4] = 1 - 2 * (x * x + z * z); r[5] = 2 * (y * z - x * w);
	r[6] = 2 * (x * z - y * w); r[7] = 2 * (y * z + x * w); r[8] = 1 - 2 * (x * x + y * y);
}

// The rotation in a linear map (polar decomposition, as turn_cos). false: it has none.
static bool polar_rotation(const double *m, double *r)
{
	for (int k = 0; k < 9; k++) r[k] = m[k];
	for (int it = 0; it < 16; it++)
	{
		const double d = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
		if (!(d > 1e-12)) return false;
		const double n[9] = {(r[4] * r[8] - r[5] * r[7]) / d, (r[5] * r[6] - r[3] * r[8]) / d, (r[3] * r[7] - r[4] * r[6]) / d,
			(r[2] * r[7] - r[1] * r[8]) / d, (r[0] * r[8] - r[2] * r[6]) / d, (r[1] * r[6] - r[0] * r[7]) / d,
			(r[1] * r[5] - r[2] * r[4]) / d, (r[2] * r[3] - r[0] * r[5]) / d, (r[0] * r[4] - r[1] * r[3]) / d};
		double e = 0;
		for (int k = 0; k < 9; k++) { const double v = 0.5 * (r[k] + n[k]); e += std::fabs(v - r[k]); r[k] = v; }
		if (e < 1e-10) break;
	}
	return true;
}

static void matrix_quat(const double *r, double *q)
{
	const double tr = r[0] + r[4] + r[8];
	if (tr > 0) { const double s = std::sqrt(tr + 1.0) * 2; q[0] = 0.25 * s; q[1] = (r[7] - r[5]) / s; q[2] = (r[2] - r[6]) / s; q[3] = (r[3] - r[1]) / s; }
	else if (r[0] > r[4] && r[0] > r[8]) { const double s = std::sqrt(1.0 + r[0] - r[4] - r[8]) * 2; q[0] = (r[7] - r[5]) / s; q[1] = 0.25 * s; q[2] = (r[1] + r[3]) / s; q[3] = (r[2] + r[6]) / s; }
	else if (r[4] > r[8]) { const double s = std::sqrt(1.0 + r[4] - r[0] - r[8]) * 2; q[0] = (r[2] - r[6]) / s; q[1] = (r[1] + r[3]) / s; q[2] = 0.25 * s; q[3] = (r[5] + r[7]) / s; }
	else { const double s = std::sqrt(1.0 + r[8] - r[0] - r[4]) * 2; q[0] = (r[3] - r[1]) / s; q[1] = (r[2] + r[6]) / s; q[2] = (r[5] + r[7]) / s; q[3] = 0.25 * s; }
	double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
	if (!(l > 0)) { q[0] = 1; q[1] = q[2] = q[3] = 0; return; }
	if (q[0] < 0) l = -l;   // (the shorter arc)
	for (int k = 0; k < 4; k++) q[k] /= l;
}

// The matrix s of the way from a to b (rows; both take a model's point into the camera's space): the motion between
// the two, b times a's inverse, split into its rotation - which goes its part of the shorter arc - and the rest,
// which goes in a straight line (as the user's Konami Viper recompilation blends two matrices). At s = 1 it is b.
static void matrix_tween(const double *a, const double *b, double s, double *out)
{
	const double d = a[0] * (a[4] * a[8] - a[5] * a[7]) - a[1] * (a[3] * a[8] - a[5] * a[6]) + a[2] * (a[3] * a[7] - a[4] * a[6]);
	double mo[9], rot[9], q[4], part[9];
	bool turned = std::fabs(d) > 1e-12;
	if (turned)
	{
		const double v[9] = {(a[4] * a[8] - a[5] * a[7]) / d, (a[2] * a[7] - a[1] * a[8]) / d, (a[1] * a[5] - a[2] * a[4]) / d,
			(a[5] * a[6] - a[3] * a[8]) / d, (a[0] * a[8] - a[2] * a[6]) / d, (a[2] * a[3] - a[0] * a[5]) / d,
			(a[3] * a[7] - a[4] * a[6]) / d, (a[1] * a[6] - a[0] * a[7]) / d, (a[0] * a[4] - a[1] * a[3]) / d};
		for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) mo[r * 3 + c] = b[r * 3] * v[c] + b[r * 3 + 1] * v[3 + c] + b[r * 3 + 2] * v[6 + c];
		turned = polar_rotation(mo, rot);
	}
	if (!turned) { for (int k = 0; k < 9; k++) out[k] = a[k] + (b[k] - a[k]) * s; return; }
	matrix_quat(rot, q);
	const double half = std::acos(std::min(1.0, std::max(-1.0, q[0]))), sn = std::sin(half);
	double qt[4] = {1, 0, 0, 0};
	if (sn > 1e-9) { const double k2 = std::sin(half * s) / sn; qt[0] = std::cos(half * s); qt[1] = q[1] * k2; qt[2] = q[2] * k2; qt[3] = q[3] * k2; }
	quat_matrix(qt, part);
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 3; c++)
		{
			const double turned_a = part[r * 3] * a[c] + part[r * 3 + 1] * a[3 + c] + part[r * 3 + 2] * a[6 + c];
			const double whole = rot[r * 3] * a[c] + rot[r * 3 + 1] * a[3 + c] + rot[r * 3 + 2] * a[6 + c];
			out[r * 3 + c] = turned_a + s * (b[r * 3 + c] - whole);
		}
}

// Off Road Challenge: a run of one of its projection loops begins (the hook at its RPTB, before offroad_points).
// The loop is given a rotation (eleven words in memory, or the twelve at (1120C) with the place in them), the
// object's place in R4 to R6 and the model's points - so here the tween is the matrix itself, as in Viper: in the
// first run what the loop is given is kept; in the second run it is given the rotation and the place part of the
// way from the picture before, and the game computes the points from them.
void MidVUnit::tween_offroad(int kind)
{
	const bool watch = m_hs_open && m_hs_watch;
	if (!watch && (!interpolate || !tween || m_tw_entry == ~0u)) return;
	const bool keep = !m_tw_run && m_tw_cur >= 0 && m_tw_slot[m_tw_cur].open;
	if (!keep && !m_tw_run && !watch) return;
	const uint32_t n = m_cpu->reg(27) + 1u;
	if (n > 0x2AAu || m_cpu->reg(18) != 2u) return;
	TwGroup g;
	g.kind = uint8_t(kind); g.src = m_cpu->reg(9); g.dst = m_cpu->reg(11); g.n = n;
	if (kind & 8)
	{
		g.mat = m_ram0[0x1120C];
		for (uint32_t r = 0; r < 3; r++) { for (uint32_t c = 0; c < 3; c++) g.m[r * 3 + c] = c3x_to_double(mem_peek(g.mat + r * 4 + c)); g.t[r] = c3x_to_double(mem_peek(g.mat + r * 4 + 3)); }
		g.aux[0] = m_cpu->reg_float(7);
	}
	else if (kind & 4) { g.aux[0] = m_cpu->reg_float(7); g.aux[1] = m_cpu->reg_float(4); g.aux[2] = m_cpu->reg_float(5); }
	else
	{
		g.mat = m_cpu->reg(kind >> 4);
		for (uint32_t r = 0; r < 3; r++) for (uint32_t c = 0; c < 3; c++) g.m[r * 3 + c] = c3x_to_double(mem_peek(g.mat + r * 4 + c));
		g.t[0] = m_cpu->reg_float(4); g.t[1] = m_cpu->reg_float(5); g.t[2] = m_cpu->reg_float(6);
	}
	// (which object: its record - AR6 in every one of these loops, 1.63: the scenery's records and the trucks' at
	// 10039 and on; a truck's body, its wheels and its springs are runs of one record with models of their own)
	g.obj = m_cpu->reg(14);
	g.ord = m_tw_seen[(uint64_t(g.obj) << 32) ^ (uint64_t(g.src) << 4) ^ uint64_t(kind & 12)]++;
	g.idx = m_tw_seen_obj[(uint64_t(g.obj) << 8) ^ uint64_t(kind)]++;
	if (watch) { half_offroad(g); return; }
	if (keep) { m_tw_slot[m_tw_cur].g.push_back(g); return; }
	// (Which run of the first one this is: by its name, not by its number - with the matrices part of the way the
	// game can decide otherwise what to draw, an object more or less. One the first run did not have stays as it is.)
	const TwSlot &now = *m_tw_now;
	m_tw_k++;
	m_tw_groups++;
	const auto mine = m_tw_now_at.find((uint64_t(g.obj) << 32) ^ (uint64_t(g.src) << 8) ^ (uint64_t(g.kind & 12) << 28) ^ g.ord);
	if (mine == m_tw_now_at.end()) { m_tw_off++; return; }
	const TwGroup &a = now.g[mine->second];
	if (a.kind != g.kind || a.src != g.src || a.n != g.n || a.obj != g.obj || a.ord != g.ord) { m_tw_off++; return; }
	if (m_tw_part >= 0.9995f || tween_test == 1 || !a.obj) return;
	const TwGroup *before = tween_before(a, false);
	if (!before) return;
	const TwGroup &h = *before;
	const double s = m_tw_part;
	if (kind & 4)
	{
		m_cpu->set_reg_float(7, h.aux[0] + (a.aux[0] - h.aux[0]) * s); m_cpu->set_reg_float(4, h.aux[1] + (a.aux[1] - h.aux[1]) * s); m_cpu->set_reg_float(5, h.aux[2] + (a.aux[2] - h.aux[2]) * s);
		m_tw_paired++;
		return;
	}
	// (not what has jumped: an object put somewhere else between the two pictures)
	double far2 = 0, step2 = 0;
	for (int r = 0; r < 3; r++) { far2 += a.t[r] * a.t[r]; step2 += (a.t[r] - h.t[r]) * (a.t[r] - h.t[r]); }
	if (step2 > 0.25 * far2 + 4.0e6) return;
	double m[9], t[3];
	matrix_tween(h.m, a.m, s, m);
	for (int r = 0; r < 3; r++) t[r] = h.t[r] + (a.t[r] - h.t[r]) * s;
	auto poke = [&](uint32_t to, double v) {
		const uint32_t w = tms320c3x_device::double_to_fp(v);
		if (to >= 0x809000u && to < 0x80A000u) m_iram_page[to - 0x809000u] = w; else ram_poke(to, w);
	};
	// (the rotation lies in memory - not in the ROM, where it could not be changed: then the place alone)
	const bool ram = a.mat < 0x800000u || (a.mat >= 0x809000u && a.mat < 0x80A000u);
	if (ram) for (uint32_t r = 0; r < 3; r++) for (uint32_t c = 0; c < 3; c++) poke(a.mat + r * 4 + c, m[r * 3 + c]);
	if (kind & 8)
	{
		if (ram) for (uint32_t r = 0; r < 3; r++) poke(a.mat + r * 4 + 3, t[r]);
		m_cpu->set_reg_float(7, h.aux[0] + (a.aux[0] - h.aux[0]) * s);
	}
	else { m_cpu->set_reg_float(4, t[0]); m_cpu->set_reg_float(5, t[1]); m_cpu->set_reg_float(6, t[2]); }
	m_tw_paired++;
}

// The end of a projection loop in the second run: the points it left are replaced by the points m_tw_part of the way
// from the picture before.
void MidVUnit::tween_points()
{
	struct Timed { MidVUnit &m; double t0; ~Timed() { m.m_tw_ms_pts += perf_now_ms() - t0; } } timed{*this, perf_now_ms()};
	const TwSlot &now = *m_tw_now, &was = *m_tw_was;
	const TwOpen o = m_tw_open;
	const size_t k = m_tw_k++;
	m_tw_groups++;
	// (the same run as in the first one - if not, the second run has gone another way and nothing is changed)
	if (k >= now.g.size()) { m_tw_off++; return; }
	const TwGroup &g = now.g[k];
	if (g.dst != o.dst || g.n != o.n || g.obj != o.obj || g.src != o.src || g.ord != o.ord) { m_tw_off++; return; }
	const uint32_t *w1 = now.w.data() + g.first;
	for (uint32_t i = 0; i < 3u * g.n; i++) if (ram_peek(g.dst + i) != w1[i]) { m_tw_off++; return; }
	if (m_tw_part >= 0.9995f || tween_test == 1) return;
	// (an entry of a list in the ROM, not an object's record: nothing says which of them is which - as it is now)
	if (!g.obj || g.obj >= 0x800000u) return;
	// The points of a group in the camera's space, both pictures', and the motion that fits them: the middles c0 and
	// c1, the rotation q (Horn) and how much of the points' spread it leaves unexplained (0: the same thing, turned).
	// Returns the number of points that have a place in both pictures.
	auto fit = [&](const TwGroup &gg, const TwGroup &hh, std::vector<double> &A, std::vector<double> &B, std::vector<uint8_t> &ok, double *c0, double *c1, double *q, double &left) -> size_t {
		const uint32_t *p0 = was.w.data() + hh.first, *p1 = now.w.data() + gg.first;
		const size_t n = gg.n;
		A.resize(n * 3); B.resize(n * 3); ok.assign(n, 0);
		for (int r = 0; r < 3; r++) c0[r] = c1[r] = 0;
		q[0] = 1; q[1] = q[2] = q[3] = 0; left = 0;
		size_t good = 0;
		for (size_t i = 0; i < n; i++)
		{
			const double x0 = c3x_to_double(p0[i * 3]), y0 = c3x_to_double(p0[i * 3 + 1]), z0 = c3x_to_double(p0[i * 3 + 2]);
			const double x1 = c3x_to_double(p1[i * 3]), y1 = c3x_to_double(p1[i * 3 + 1]), z1 = c3x_to_double(p1[i * 3 + 2]);
			if (!(std::fabs(x0) < 1e6) || !(std::fabs(y0) < 1e6) || !(std::fabs(x1) < 1e6) || !(std::fabs(y1) < 1e6)) continue;
			const double f0 = proj_factor(hh.table, hh.limit, z0), f1 = proj_factor(gg.table, gg.limit, z1);
			if (!(f0 > 0.0) || !(f1 > 0.0)) continue;
			double *a = A.data() + i * 3, *b = B.data() + i * 3;
			a[0] = (x0 - 256.0) / f0; a[1] = (y0 - 200.0) / f0; a[2] = z0;
			b[0] = (x1 - 256.0) / f1; b[1] = (y1 - 200.0) / f1; b[2] = z1;
			for (int r = 0; r < 3; r++) { c0[r] += a[r]; c1[r] += b[r]; }
			ok[i] = 1; good++;
		}
		if (!good) return 0;
		for (int r = 0; r < 3; r++) { c0[r] /= double(good); c1[r] /= double(good); }
		double sum[9] = {};
		for (size_t i = 0; i < n; i++)
		{
			if (!ok[i]) continue;
			const double *a = A.data() + i * 3, *b = B.data() + i * 3;
			for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) sum[r * 3 + c] += (a[r] - c0[r]) * (b[c] - c1[c]);
		}
		if (good >= 3) horn_rotation(sum, q);
		double rot[9], spread = 0, rest = 0;
		quat_matrix(q, rot);
		for (size_t i = 0; i < n; i++)
		{
			if (!ok[i]) continue;
			const double *a = A.data() + i * 3, *b = B.data() + i * 3;
			const double d[3] = {a[0] - c0[0], a[1] - c0[1], a[2] - c0[2]};
			for (int r = 0; r < 3; r++)
			{
				const double e = b[r] - c1[r] - (rot[r * 3] * d[0] + rot[r * 3 + 1] * d[1] + rot[r * 3 + 2] * d[2]);
				rest += e * e; spread += (b[r] - c1[r]) * (b[r] - c1[r]);
			}
		}
		left = spread > 0 ? rest / spread : 0.0;
		return good;
	};
	// (the rotation's part of the way: the same axis, the angle's part)
	auto part_of = [&](const double *q, double s, double *part) {
		const double half = std::acos(std::min(1.0, std::max(-1.0, q[0]))), sn = std::sin(half);
		double qt[4] = {1, 0, 0, 0};
		if (sn > 1e-9) { const double k2 = std::sin(half * s) / sn; qt[0] = std::cos(half * s); qt[1] = q[1] * k2; qt[2] = q[2] * k2; qt[3] = q[3] * k2; }
		quat_matrix(qt, part);
	};
	auto put = [&](size_t i, const double *v) {
		const double f = proj_factor(g.table, g.limit, v[2]);
		if (!(f > 0.0)) return;
		const uint32_t to = g.dst + uint32_t(i) * 3u;
		const uint32_t wx = tms320c3x_device::double_to_fp(v[0] * f + 256.0), wy = tms320c3x_device::double_to_fp(v[1] * f + 200.0), wz = tms320c3x_device::double_to_fp(v[2]);
		if (to >= 0x809000u && to + 2u < 0x80A000u) { m_iram_page[to - 0x809000u] = wx; m_iram_page[to + 1u - 0x809000u] = wy; m_iram_page[to + 2u - 0x809000u] = wz; }
		else { ram_poke(to, wx); ram_poke(to + 1u, wy); ram_poke(to + 2u, wz); }
	};
	const double s = m_tw_part;
	const TwGroup *before = tween_before(g, true);
	double c0[3], c1[3], q[4], left = 0;
	size_t good = before ? fit(g, *before, m_tw_a, m_tw_b, m_tw_good, c0, c1, q, left) : 0;
	// An object that is drawn with another model in this picture - a flag in the wind, the people at the finish, a
	// flame: the games animate by the model. Its points are not the picture before's points moved on (with as many
	// points the two shapes were blended point by point, with another number of them the object was not moved at all,
	// and it was the one or the other from picture to picture - the user, 30 November 2026: "saemtliche 2D Sprites
	// laufen nun aber nicht im richtigen Tempo. Flaggen, die Menschen am Ziel"). It keeps the shape it has now and
	// is carried by a motion taken from what it belongs to: another run of the same object that has its model in
	// both pictures; or, when it stands in the world, by the camera's motion; or by the way of its own middle.
	// (Another model that is the same thing turned - a wheel, drawn with a model per angle - fits its points of the
	// picture before: it goes the points' way. Not a single flat picture, four points: a person's pictures are cut
	// to their size, and the new one was shown squeezed into a rectangle half way from the old one's.)
	const bool swapped = !before || !good || (before->src != g.src && (g.n <= 4 || left > 0.0005));
	if (swapped)
	{
		if (!tween_before(g, false)) return;   // (new in the picture)
		static thread_local std::vector<double> ra, rb, own;
		static thread_local std::vector<uint8_t> rok, own_ok;
		// (its own points now, and their middle)
		const size_t n = g.n;
		own.resize(n * 3); own_ok.assign(n, 0);
		double mid[3] = {0, 0, 0};
		size_t have = 0;
		for (size_t i = 0; i < n; i++)
		{
			const double x1 = c3x_to_double(w1[i * 3]), y1 = c3x_to_double(w1[i * 3 + 1]), z1 = c3x_to_double(w1[i * 3 + 2]);
			if (!(std::fabs(x1) < 1e6) || !(std::fabs(y1) < 1e6)) continue;
			const double f1 = proj_factor(g.table, g.limit, z1);
			if (!(f1 > 0.0)) continue;
			own[i * 3] = (x1 - 256.0) / f1; own[i * 3 + 1] = (y1 - 200.0) / f1; own[i * 3 + 2] = z1;
			for (int r = 0; r < 3; r++) mid[r] += own[i * 3 + size_t(r)];
			own_ok[i] = 1; have++;
		}
		if (!have) return;
		for (int r = 0; r < 3; r++) mid[r] /= double(have);
		auto carrier = [&](const TwGroup &x) -> const TwGroup * {
			if (&x == &g || !x.obj || x.obj >= 0x800000u || x.n < 3) return nullptr;
			const TwGroup *y = tween_before(x, true);
			return y && y->src == x.src ? y : nullptr;
		};
		const TwGroup *rg = nullptr, *rh = nullptr;
		for (const TwGroup &x : now.g)
			if (x.obj == g.obj && (!rg || x.n > rg->n)) if (const TwGroup *y = carrier(x)) { rg = &x; rh = y; }
		double r0[3], r1[3], rq[4], rleft = 0, rot[9], part[9];
		if (rg)
		{
			if (!fit(*rg, *rh, ra, rb, rok, r0, r1, rq, rleft)) return;
		}
		else
		{
			// Nothing of its own to go by. Most of a picture stands still in the world, so most motions between the
			// two pictures are one motion, the camera's: taken from up to 48 things with eight points or more, the
			// one nearest to the middle of them all (a car among them is left out that way), once a second run.
			struct Cam { const TwSlot *slot = nullptr; uint64_t serial = 0; bool ok = false; double r0[3], r1[3], q[4]; };
			static thread_local Cam cam;
			if (cam.slot != &now || cam.serial != now.serial)
			{
				cam.slot = &now; cam.serial = now.serial; cam.ok = false;
				struct Cand { double r0[3], r1[3], q[4], probe[9]; };
				static thread_local std::vector<Cand> cands;
				cands.clear();
				size_t fitting = 0;
				for (const TwGroup &x : now.g) fitting += x.n >= 8 && carrier(x) != nullptr;
				const size_t step = std::max<size_t>(1, fitting / 48);
				size_t at = 0;
				for (const TwGroup &x : now.g)
				{
					if (x.n < 8) continue;
					const TwGroup *y = carrier(x);
					if (!y || at++ % step) continue;
					Cand c;
					double cl = 0;
					if (fit(x, *y, ra, rb, rok, c.r0, c.r1, c.q, cl) < 8 || cl > 0.01) continue;
					double m[9];
					quat_matrix(c.q, m);
					static const double probes[3][3] = {{0, 0, 2000}, {1500, 0, 3000}, {0, 1000, 6000}};
					for (int pi = 0; pi < 3; pi++)
						for (int r = 0; r < 3; r++)
							c.probe[pi * 3 + r] = c.r1[r] + m[r * 3] * (probes[pi][0] - c.r0[0]) + m[r * 3 + 1] * (probes[pi][1] - c.r0[1]) + m[r * 3 + 2] * (probes[pi][2] - c.r0[2]);
					cands.push_back(c);
				}
				if (cands.size() >= 3)
				{
					double med[9];
					static thread_local std::vector<double> col;
					for (int d = 0; d < 9; d++)
					{
						col.clear();
						for (const Cand &c : cands) col.push_back(c.probe[d]);
						std::nth_element(col.begin(), col.begin() + col.size() / 2, col.end());
						med[d] = col[col.size() / 2];
					}
					double best = 1e300; const Cand *pick = nullptr;
					for (const Cand &c : cands)
					{
						double d2 = 0;
						for (int d = 0; d < 9; d++) d2 += (c.probe[d] - med[d]) * (c.probe[d] - med[d]);
						if (d2 < best) { best = d2; pick = &c; }
					}
					for (int r = 0; r < 3; r++) { cam.r0[r] = pick->r0[r]; cam.r1[r] = pick->r1[r]; }
					for (int r = 0; r < 4; r++) cam.q[r] = pick->q[r];
					cam.ok = true;
				}
			}
			// (where its picture before was: the middle of those points, whatever their number)
			const TwGroup &old = *tween_before(g, false);
			const uint32_t *p0 = was.w.data() + old.first;
			double was_mid[3] = {0, 0, 0};
			size_t had = 0;
			for (size_t i = 0; i < old.n; i++)
			{
				const double x0 = c3x_to_double(p0[i * 3]), y0 = c3x_to_double(p0[i * 3 + 1]), z0 = c3x_to_double(p0[i * 3 + 2]);
				if (!(std::fabs(x0) < 1e6) || !(std::fabs(y0) < 1e6)) continue;
				const double f0 = proj_factor(old.table, old.limit, z0);
				if (!(f0 > 0.0)) continue;
				was_mid[0] += (x0 - 256.0) / f0; was_mid[1] += (y0 - 200.0) / f0; was_mid[2] += z0; had++;
			}
			if (!had) return;
			for (int r = 0; r < 3; r++) was_mid[r] /= double(had);
			double size2 = 0;
			for (size_t i = 0; i < n; i++) if (own_ok[i]) for (int r = 0; r < 3; r++) size2 += (own[i * 3 + size_t(r)] - mid[r]) * (own[i * 3 + size_t(r)] - mid[r]);
			size2 /= double(have);
			// Does it stand in the world, or before the camera (a picture fixed to the screen, the flames of the car one
			// drives)? Its old middle taken along by the camera's motion, or left where it was, is then where its
			// middle is now - but for what the new shape has moved it, which can be half its size (a girl who lifts a
			// flag). So: whichever of the two fits better; and only what fits neither by far goes the way of its own
			// middle (a flame behind another car).
			bool stands = false, fixed = false;
			{
				double off_cam = 1e300, off_fixed = 0;
				for (int r = 0; r < 3; r++) off_fixed += (mid[r] - was_mid[r]) * (mid[r] - was_mid[r]);
				if (cam.ok)
				{
					double m[9];
					quat_matrix(cam.q, m);
					off_cam = 0;
					for (int r = 0; r < 3; r++)
					{
						const double pred = cam.r1[r] + m[r * 3] * (was_mid[0] - cam.r0[0]) + m[r * 3 + 1] * (was_mid[1] - cam.r0[1]) + m[r * 3 + 2] * (was_mid[2] - cam.r0[2]);
						off_cam += (mid[r] - pred) * (mid[r] - pred);
					}
				}
				const double least = std::min(off_cam, off_fixed);
				if (least <= 2.25 * size2 + 1.0) { stands = off_cam <= off_fixed; fixed = !stands; }
			}
			if (fixed) { m_tw_paired++; return; }   // (as it is in the new picture)
			if (stands) { for (int r = 0; r < 3; r++) { r0[r] = cam.r0[r]; r1[r] = cam.r1[r]; } for (int r = 0; r < 4; r++) rq[r] = cam.q[r]; }
			else
			{
				// (it goes its own way - a flame behind a car, a picture fixed to the screen: the way of its middle,
				// without a turn)
				m_tw_paired++;
				for (size_t i = 0; i < n; i++)
				{
					if (!own_ok[i]) continue;
					double v[3];
					for (int r = 0; r < 3; r++) v[r] = own[i * 3 + size_t(r)] - (1.0 - s) * (mid[r] - was_mid[r]);
					put(i, v);
				}
				return;
			}
		}
		quat_matrix(rq, rot);
		part_of(rq, s, part);
		m_tw_paired++;
		for (size_t i = 0; i < n; i++)
		{
			if (!own_ok[i]) continue;
			// (where the point was in the carrier's picture before - the carrier's motion taken back - and from there
			// the carrier's own way)
			const double d[3] = {own[i * 3] - r1[0], own[i * 3 + 1] - r1[1], own[i * 3 + 2] - r1[2]};
			const double e[3] = {rot[0] * d[0] + rot[3] * d[1] + rot[6] * d[2], rot[1] * d[0] + rot[4] * d[1] + rot[7] * d[2], rot[2] * d[0] + rot[5] * d[1] + rot[8] * d[2]};
			double v[3];
			for (int r = 0; r < 3; r++) v[r] = r0[r] + s * (r1[r] - r0[r]) + part[r * 3] * e[0] + part[r * 3 + 1] * e[1] + part[r * 3 + 2] * e[2];
			put(i, v);
		}
		return;
	}
	const size_t n = g.n;
	double rot[9], part[9];
	quat_matrix(q, rot);
	part_of(q, s, part);
	m_tw_paired++;
	for (size_t i = 0; i < n; i++)
	{
		if (!m_tw_good[i]) continue;
		const double *a = m_tw_a.data() + i * 3, *b = m_tw_b.data() + i * 3;
		const double d[3] = {a[0] - c0[0], a[1] - c0[1], a[2] - c0[2]};
		double v[3];
		for (int r = 0; r < 3; r++)
		{
			const double whole = c1[r] + rot[r * 3] * d[0] + rot[r * 3 + 1] * d[1] + rot[r * 3 + 2] * d[2];
			v[r] = c0[r] + s * (c1[r] - c0[r]) + part[r * 3] * d[0] + part[r * 3 + 1] * d[1] + part[r * 3 + 2] * d[2] + s * (b[r] - whole);
		}
		put(i, v);
	}
}

// The second run itself, in the machine it is called on: its memory and processor become what `now` kept, the
// drawing routine runs to its end, and what it sent is in m_tw_rec. The caller sees to it that this machine may be
// used so (tween_run: it puts the machine back afterwards; tween_job: the twin has nothing else to do).
bool MidVUnit::tween_core(const TwSlot *now, const TwSlot *was, float t)
{
	if (now->ram0.size() != m_ram0.size() || now->ram1.size() != m_ram1.size() || now->iram.size() != 0x1000) return false;
	std::copy(now->ram0.begin(), now->ram0.end(), m_ram0.begin());
	std::copy(now->ram1.begin(), now->ram1.end(), m_ram1.begin());
	std::copy(now->iram.begin(), now->iram.end(), m_iram_page);
	m_cpu->load_state(now->cpu, true);
	m_tw_was_at.clear();
	for (size_t j = 0; j < was->g.size(); j++) m_tw_was_at.emplace((uint64_t(was->g[j].obj) << 32) ^ (uint64_t(was->g[j].src) << 8) ^ (uint64_t(was->g[j].kind & 12) << 28) ^ was->g[j].ord, uint32_t(j));
	m_tw_now_at.clear();
	if (m_offroad) for (size_t j = 0; j < now->g.size(); j++) m_tw_now_at.emplace((uint64_t(now->g[j].obj) << 32) ^ (uint64_t(now->g[j].src) << 8) ^ (uint64_t(now->g[j].kind & 12) << 28) ^ now->g[j].ord, uint32_t(j));
	m_tw_was_obj.clear();
	for (size_t j = 0; j < was->g.size(); j++) m_tw_was_obj.emplace((uint64_t(was->g[j].obj) << 32) ^ (uint64_t(was->g[j].kind) << 24) ^ was->g[j].idx, uint32_t(j));
	m_tw_now = now; m_tw_was = was; m_tw_part = t; m_tw_k = 0; m_tw_done = false; m_tw_open.on = false;
	m_tw_seen.clear(); m_tw_seen_obj.clear();
	m_tw_rec.clear(); m_tw_rec.valid = true;
	m_dma_data_index = 0;
	m_tw_run = true;
	const double tc0 = perf_now_ms();
	for (int i = 0; i < 64 && !m_tw_done && !m_cpu->crashed && !m_cpu->recomp_stopped; i++) m_cpu->run(1 << 22);
	m_tw_ms_cpu += perf_now_ms() - tc0;
	gpu_flush_quads();
	m_tw_run = false;
	// (Off Road Challenge: the second run may draw an object more or less, see tween_offroad)
	const bool ok = m_tw_done && !m_cpu->crashed && !m_cpu->recomp_stopped && m_tw_rec.valid && (m_offroad || m_tw_k == now->g.size());
	m_tw_now = m_tw_was = nullptr;
	return ok;
}

// The twin: a second machine of the same game with the same settings, which does nothing but second runs, on a
// thread of its own (tween_worker). The second run costs as much as the game's own drawing - 5 to 10 ms - and done
// on the main thread, when the picture in between is due, the renderer got that picture so much later that it
// missed the refresh (Cruis'n World at 8x: mean frame time 17.2 -> 20.8 ms). The twin starts when the game's
// drawing routine has ended, and works while the game goes on.
// A setting the drawing depends on must be given to it here; what can change while the game runs goes with each job.
void MidVUnit::tween_twin_config()
{
	MidVUnit &t = *m_twin;
	t.rom_patches = rom_patches; t.native_routines = native_routines; t.dcs_thread = 0; t.steady_cadence = steady_cadence;
	t.car_depth = car_depth; t.subpixel = subpixel; t.scene_depth = scene_depth; t.perspective = perspective;
	t.distance_fade = distance_fade; t.distance_fade_band = distance_fade_band; t.clean_cutouts = clean_cutouts; t.clean_sky = clean_sky;
	t.interpolate = true; t.tween = true; t.interp3d = false; t.tween_thread = false; t.tween_test = tween_test; t.interp_test_t = 0;
	t.set_wide_margin(m_wide); t.set_hud_spread(m_hud_spread); t.set_shadow_mode(m_shadow_mode);
	t.m_cpu->jit_enabled = m_cpu->jit_enabled; t.m_cpu->recomp_enabled = m_cpu->recomp_enabled; t.m_cpu->native_enabled = m_cpu->native_enabled;
	t.reset();
	t.m_cpu->jit_static = m_cpu->jit_static; t.m_cpu->jit_strict = m_cpu->jit_strict;
	t.m_twin_fresh = true;
	m_twin_tex_gen = ~0ull;
}

void MidVUnit::tween_twin_make()
{
	if (m_is_twin || m_twin || m_twin_failed || !tween || !tween_thread || m_rom_zip.empty() || m_tw_entry == ~0u) return;
	auto t = std::make_unique<MidVUnit>();
	t->m_is_twin = true;
	std::string err;
	if (!t->load_roms(m_rom_zip, m_rom_version, err)) { m_twin_failed = true; return; }
	m_twin = std::move(t);
	tween_twin_config();
	if (m_twin->m_tw_entry != m_tw_entry) { m_twin.reset(); m_twin_failed = true; return; }
	m_tw_quit = false;
	m_tw_thread = std::thread([this] { tween_worker(); });
}

void MidVUnit::tween_twin_stop()
{
	if (!m_tw_thread.joinable()) return;
	{ std::lock_guard<std::mutex> lock(m_tw_mutex); m_tw_quit = true; }
	m_tw_cv.notify_all();
	m_tw_thread.join();
}

// (main thread) nothing of the twin's work may use slot `idx` any more: it is about to be written anew
void MidVUnit::tween_free_slot(int idx)
{
	if (!m_twin) return;
	std::unique_lock<std::mutex> lock(m_tw_mutex);
	for (size_t j = m_tw_jobs.size(); j-- > 0;) if (idx < 0 || m_tw_jobs[j].now == idx || m_tw_jobs[j].was == idx) m_tw_jobs.erase(m_tw_jobs.begin() + ptrdiff_t(j));
	m_tw_cv_done.wait(lock, [&] { return !m_tw_busy || !(idx < 0 || m_tw_running.now == idx || m_tw_running.was == idx); });
}

void MidVUnit::tween_job_fill(TwJob &j) const
{
	j.shadow = m_shadow_mode; j.hud = m_hud_spread; j.clean_sky = clean_sky; j.page_control = m_page_control; j.frame = m_frame_count; j.test = tween_test;
}

// (main thread) the drawing routine has ended, slot `idx` is whole: the twin can begin with the picture in between
void MidVUnit::tween_submit(int idx)
{
	if (m_is_twin || !tween_thread || !interpolate) return;
	const TwSlot &now = m_tw_slot[idx];
	if (!now.valid) return;
	int was = -1;
	for (int k = 0; k < kTwSlots; k++) if (m_tw_slot[k].valid && !m_tw_slot[k].open && m_tw_slot[k].serial + 1 == now.serial && now.frame - m_tw_slot[k].frame <= 6) was = k;
	if (was < 0) return;
	if (!m_twin) { tween_twin_make(); if (!m_twin) return; }
	// (the textures the game has loaded since: a polygon's cut-out box is read from them)
	if (m_tex_gen != m_twin_tex_gen)
	{
		tween_free_slot(-1);
		std::copy(m_textureram.begin(), m_textureram.end(), m_twin->m_textureram.begin());
		m_twin->m_tex_gen = m_tex_gen; m_twin_tex_gen = m_tex_gen;
	}
	const int steps = m_ip_spacing >= 2 && m_ip_spacing <= 4 ? m_ip_spacing : 2;
	{
		std::lock_guard<std::mutex> lock(m_tw_mutex);
		for (int i = 1; i < steps; i++)
		{
			TwJob j;
			j.now = idx; j.was = was; j.serial = now.serial; j.t = interp_test_t > 0 ? interp_test_t : float(i) / float(steps);
			tween_job_fill(j);
			m_tw_jobs.push_back(j);
			if (interp_test_t > 0) break;
		}
	}
	m_tw_cv.notify_all();
}

void MidVUnit::tween_worker()
{
	std::unique_lock<std::mutex> lock(m_tw_mutex);
	for (;;)
	{
		m_tw_cv.wait(lock, [&] { return m_tw_quit || !m_tw_jobs.empty(); });
		if (m_tw_quit) return;
		const TwJob j = m_tw_jobs.front();
		m_tw_jobs.erase(m_tw_jobs.begin());
		m_tw_running = j; m_tw_busy = true;
		lock.unlock();
		MidVUnit &t = *m_twin;
		t.set_shadow_mode(j.shadow); t.set_hud_spread(j.hud); t.clean_sky = j.clean_sky; t.m_page_control = j.page_control; t.m_frame_count = j.frame; t.tween_test = j.test;
		// (its first run: the program is in its memory now - the processor looks at it, as after a reset)
		if (t.m_twin_fresh) { t.m_twin_fresh = false; t.m_cpu->refresh_hooks(); }
		t.m_tw_groups = t.m_tw_paired = t.m_tw_off = 0; t.m_tw_ms_cpu = t.m_tw_ms_quad = t.m_tw_ms_pts = 0;
		const double t0 = perf_now_ms();
		const bool ok = t.tween_core(&m_tw_slot[j.now], &m_tw_slot[j.was], j.t);
		const double ms = perf_now_ms() - t0;
		lock.lock();
		TwResult &r = m_tw_results[m_tw_result_next++ % kTwResults];
		r.serial = j.serial; r.t = j.t; r.ok = ok; r.ms = ms; r.groups = t.m_tw_groups; r.paired = t.m_tw_paired; r.off = t.m_tw_off;
		r.ms_cpu = t.m_tw_ms_cpu; r.ms_quad = t.m_tw_ms_quad; r.ms_pts = t.m_tw_ms_pts;
		std::swap(r.rec, t.m_tw_rec);
		m_tw_busy = false;
		m_tw_cv_done.notify_all();
	}
}

// The picture `t` of the way to the picture on `page`, as the game draws it: into m_tw_rec. Called at a vblank,
// between two runs of the processor. With the twin its result is fetched (it has been at work since the drawing
// routine ended; waited for if it is not done, asked for now if nobody asked); without one the second run is done
// here, in this machine, which is put back afterwards.
bool MidVUnit::tween_run(int page, float t)
{
	if (!interpolate || !tween || !m_gpu || m_tw_entry == ~0u || m_tw_run || m_is_twin) return false;
	if (interp_test_t > 0) t = interp_test_t;
	const TwSlot *now = nullptr, *was = nullptr;
	for (const TwSlot &s : m_tw_slot) if (s.valid && !s.open && s.page == (page & 1) && s.gen == m_tw_gen[page & 1] && (!now || s.serial > now->serial)) now = &s;
	if (now) for (const TwSlot &s : m_tw_slot) if (s.valid && !s.open && s.serial + 1 == now->serial && now->frame - s.frame <= 6) was = &s;
	if (!now || !was || now->ram0.size() != m_ram0.size() || now->ram1.size() != m_ram1.size() || now->iram.size() != 0x1000) { m_tw_ok = false; return false; }
	if (m_tw_ok && m_tw_ok_serial == now->serial && m_tw_ok_page == (page & 1) && m_tw_ok_t == t) return true;
	const double t0 = perf_now_ms();
	bool ok = false;
	if (m_twin)
	{
		std::unique_lock<std::mutex> lock(m_tw_mutex);
		auto result = [&]() -> TwResult * { for (TwResult &r : m_tw_results) if (r.serial == now->serial && std::fabs(r.t - t) < 1e-4f) return &r; return nullptr; };
		auto asked = [&]() {
			if (m_tw_busy && m_tw_running.serial == now->serial && std::fabs(m_tw_running.t - t) < 1e-4f) return true;
			for (const TwJob &j : m_tw_jobs) if (j.serial == now->serial && std::fabs(j.t - t) < 1e-4f) return true;
			return false;
		};
		if (!result() && !asked())
		{
			// (nobody asked for this one - the game changed its pace: now, and before anything else)
			TwJob j;
			j.now = int(now - m_tw_slot); j.was = int(was - m_tw_slot); j.serial = now->serial; j.t = t;
			tween_job_fill(j);
			m_tw_jobs.insert(m_tw_jobs.begin(), j);
			m_tw_cv.notify_all();
			m_tw_late++;
		}
		else if (!result()) m_tw_waited++;
		m_tw_cv_done.wait(lock, [&] { return result() != nullptr || m_tw_quit; });
		if (TwResult *r = result())
		{
			ok = r->ok;
			std::swap(m_tw_rec, r->rec);
			m_tw_groups += r->groups; m_tw_paired += r->paired; m_tw_off += r->off; m_tw_ms_twin += r->ms;
			m_tw_ms_cpu += r->ms_cpu; m_tw_ms_quad += r->ms_quad; m_tw_ms_pts += r->ms_pts;
			r->serial = 0;
		}
	}
	else
	{
		// the machine as it is, set aside
		tms320c3x_device::State y;
		m_cpu->save_state(y);
		m_tw_y0 = m_ram0; m_tw_y1 = m_ram1; m_tw_yi.assign(m_iram_page, m_iram_page + 0x1000);
		const TwOpen open = m_tw_open;
		IpMap<uint64_t, uint32_t> seen, seen_obj;
		seen.swap(m_tw_seen); seen_obj.swap(m_tw_seen_obj);
		const int gq_page = m_gq_page;
		uint16_t dma[16]; std::memcpy(dma, m_dma_data, sizeof dma);
		const auto dma_index = m_dma_data_index;
		const auto quads = quads_last_frame;
		gpu_flush_quads();
		ok = tween_core(now, was, t);
		// the machine put back
		std::copy(m_tw_y0.begin(), m_tw_y0.end(), m_ram0.begin());
		std::copy(m_tw_y1.begin(), m_tw_y1.end(), m_ram1.begin());
		std::copy(m_tw_yi.begin(), m_tw_yi.end(), m_iram_page);
		m_cpu->load_state(y);
		m_tw_open = open; seen.swap(m_tw_seen); seen_obj.swap(m_tw_seen_obj); m_gq_page = gq_page;
		std::memcpy(m_dma_data, dma, sizeof dma); m_dma_data_index = dma_index;
		quads_last_frame = quads;
	}
	m_tw_runs++; if (!ok) { m_tw_fail++; tween_failed++; }
	m_tw_ms += perf_now_ms() - t0;
	m_tw_ok = ok; m_tw_ok_page = page & 1; m_tw_ok_t = t; m_tw_ok_serial = now->serial;
	if (tween_test == 1 || tween_log)
	{
		// (tests) with nothing changed the second run sends what the first sent
		const RecPage &r = m_rec[page & 1];
		if (tween_test == 1 && ok && size_t(now->q1) <= r.q.size())
		{
			const size_t n1 = size_t(now->q1 - now->q0), n2 = m_tw_rec.q.size();
			for (size_t i = 0; i < std::max(n1, n2); i++)
			{
				bool same = i < n1 && i < n2;
				if (same)
				{
					const GpuQuad &a = r.q[size_t(now->q0) + i], &b = m_tw_rec.q[i];
					same = (a.flags & 0xffffu) == (b.flags & 0xffffu) && (a.pixdata & 0xffffu) == (b.pixdata & 0xffffu) && (a.texbase & 0xffffu) == (b.texbase & 0xffffu);
					for (int c = 0; c < 8 && same; c++) same = a.p[c] == b.p[c] && a.t[c] == b.t[c];
					for (int c = 0; c < 4 && same; c++) same = a.zp[c] == b.zp[c];
					if (same && (a.flags != b.flags || a.pixdata != b.pixdata)) m_tw_boxes++;
				}
				(same ? m_tw_same : m_tw_diff)++;
			}
		}
		if (m_frame_count >= m_tw_log_frame + 300)
		{
			fprintf(stderr, "TWEEN f%llu second runs %llu (%llu failed), %.2f ms of this thread each%s; runs of the loops %llu, with the picture before's points %llu, not as in the first run %llu; pictures in between drawn from it %llu; a second run: %.2f ms, the processor %.2f, of that taking the polygons %.2f and the points %.2f; waited for %llu, asked for late %llu",
			        (unsigned long long)m_frame_count, (unsigned long long)m_tw_runs, (unsigned long long)m_tw_fail, m_tw_runs ? m_tw_ms / double(m_tw_runs) : 0.0, m_twin ? " (the twin does them)" : "",
			        (unsigned long long)m_tw_groups, (unsigned long long)m_tw_paired, (unsigned long long)m_tw_off, (unsigned long long)m_tw_used,
			        m_tw_runs ? (m_twin ? m_tw_ms_twin : m_tw_ms) / double(m_tw_runs) : 0.0, m_tw_runs ? m_tw_ms_cpu / double(m_tw_runs) : 0.0, m_tw_runs ? m_tw_ms_quad / double(m_tw_runs) : 0.0, m_tw_runs ? m_tw_ms_pts / double(m_tw_runs) : 0.0,
			        (unsigned long long)m_tw_waited, (unsigned long long)m_tw_late);
			if (tween_test == 1) fprintf(stderr, "; unchanged: %llu polygons the same as the first run's, %llu not (%llu with another cut-out box)", (unsigned long long)m_tw_same, (unsigned long long)m_tw_diff, (unsigned long long)m_tw_boxes);
			fprintf(stderr, "%c", 10);
			m_tw_log_frame = m_frame_count; m_tw_runs = m_tw_fail = m_tw_groups = m_tw_paired = m_tw_off = m_tw_same = m_tw_diff = m_tw_used = m_tw_waited = m_tw_late = m_tw_boxes = 0;
			m_tw_ms = m_tw_ms_cpu = m_tw_ms_quad = m_tw_ms_pts = m_tw_ms_twin = 0;
		}
	}
	return ok;
}

// (a texture pack: the twin has none - a polygon's replacement picture is looked up here, from what gpu_add_quad
// gives the lookup: mode, palette, the texture's rectangle)
void MidVUnit::tween_textures(GpuQuad *q, size_t n)
{
	if (!texrepl.active()) return;
	for (size_t j = 0; j < n; j++)
	{
		GpuQuad &g = q[j];
		if ((g.flags & 0x300) != 0x100 || (g.flags & 0xc00) == 0x400) continue;
		uint16_t d[16] = {};
		d[0] = uint16_t(g.flags); d[1] = uint16_t(g.pixdata); d[14] = uint16_t(g.texbase);
		for (int i = 0; i < 4; i++) d[10 + i] = uint16_t(uint32_t(g.t[i * 2] - 0.5f) | (uint32_t(g.t[i * 2 + 1] - 0.5f) << 8));
		const uint32_t board = g.texbase & 0x3ff0000u;
		g.texbase &= 0xffffu; g.edge = 0;
		texrepl.lookup(d, m_textureram.data(), m_palette_rgb.data(), m_tex_gen, &g);
		g.texbase |= board;
	}
}

// interp_draw: what the second run sent, painted as gpu_flush_quads paints a batch
void MidVUnit::tween_replay(const RecPage &r, int q0, int q1)
{
	const RecPage &w = m_tw_rec;
	m_tw_used++; tween_pictures++;
	m_tw_q = w.q;   // (car_draw writes a car's depth planes into its quads)
	const size_t n = m_tw_q.size();
	// The 2D pictures the routine sends (Off Road Challenge: the sky's tiles and the HUD come from it too). The game
	// places the sky by the camera's heading, which the second run has as it is in the new picture: the sky stood at
	// its new place while the land was on its way. They go the 2D way as before - found in the picture before
	// (interp_match), moved (interp_draw: m_ip_q) - and the second run's pictures, which are the same ones in the
	// same order, take those places.
	if (q1 > q0 && size_t(q1) <= r.q.size() && r.tag.size() == r.q.size() && w.tag.size() == n && m_ip_at.size() > size_t(q1))
	{
		static thread_local std::vector<uint32_t> mine, theirs;
		mine.clear(); theirs.clear();
		for (int i = q0; i < q1; i++) if (r.tag[size_t(i)].key & 1) mine.push_back(uint32_t(i));
		for (size_t j = 0; j < n; j++) if (w.tag[j].key & 1) theirs.push_back(uint32_t(j));
		if (mine.size() == theirs.size())
			for (size_t k = 0; k < mine.size(); k++)
			{
				const GpuQuad &a = r.q[mine[k]];
				GpuQuad &b = m_tw_q[theirs[k]];
				if (m_ip_at[mine[k]] >= m_ip_q.size() || (a.flags & 0xffffu) != (b.flags & 0xffffu) || (a.texbase & 0xffffu) != (b.texbase & 0xffffu) || (a.pixdata & 0xffffu) != (b.pixdata & 0xffffu)) continue;
				const GpuQuad &moved = m_ip_q[m_ip_at[mine[k]]];
				for (int c = 0; c < 8; c++) b.p[c] = moved.p[c];
			}
	}
	if (m_twin) tween_textures(m_tw_q.data(), n);
	m_tw_qz.assign(scene_depth ? n : 0, {0.0f, 0.0f, 0.0f, 0.0f});
	if (scene_depth) for (size_t i = 0; i < n && i < w.tag.size(); i++) m_tw_qz[i] = {w.tag[i].z[0], w.tag[i].z[1], w.tag[i].z[2], w.tag[i].z[3]};
	GpuQuad *q = m_tw_q.data();
	const std::array<float, 4> *qz = m_tw_qz.data();
	painted_reset();
	if (scene_depth)
	{
		m_cars.clear();
		for (const RecCmd &c : w.cmd)
		{
			if (c.kind != 2 && c.kind != 6) continue;
			float nearest = 1e30f;
			for (int i = c.first; i < c.first + c.count && size_t(i) < m_tw_qz.size(); i++) for (float z : m_tw_qz[size_t(i)]) if (z > 0.0f) nearest = std::min(nearest, z);
			m_cars.push_back({c.obj, nearest});
		}
	}
	// The order. The game paints back to front by object, in the order its lists have - the new picture's. A car
	// that has gone from one piece of road to the next between the two pictures is painted before the piece it
	// stood on, which is the nearer one now; part of the way back it still stands on it, and the piece lay across
	// its lower half (the same as in the 2D way, interp_match, "4. The order"). So: a solid polygon of an object
	// that was painted before a car in the picture before, comes after it now and reaches it in this picture is
	// painted before the car.
	m_tw_pull.clear();
	const TwSlot *before = nullptr;
	for (const TwSlot &sl : m_tw_slot) if (sl.valid && sl.serial + 1 == m_tw_ok_serial) before = &sl;
	if (before && !before->rank.empty() && w.tag.size() == n)
	{
		TwSlot &old = const_cast<TwSlot &>(*before);   // (IpMap::find is not const)
		m_tw_ord.clear(); m_tw_kind.assign(n, 255);
		for (const RecCmd &c : w.cmd)
			if ((c.kind <= 2 || c.kind == 6) && c.first >= 0 && size_t(c.first) + size_t(c.count) <= n)
				for (int i = c.first; i < c.first + c.count; i++) { m_tw_ord.push_back(uint32_t(i)); m_tw_kind[size_t(i)] = c.kind; }
		struct Ground { uint32_t pos, i, was; };
		static thread_local std::vector<Ground> ground;
		ground.clear();
		for (size_t pos = 0; pos < m_tw_ord.size(); pos++)
		{
			const uint32_t i = m_tw_ord[pos];
			if (m_tw_kind[i] != 0 || (w.tag[i].key & 1) || !solid_large(q[i], 400.0f)) continue;
			const auto it = old.rank.find(w.tag[i].obj);
			if (it != old.rank.end()) ground.push_back({uint32_t(pos), i, it->second});
		}
		// (the shadows' rectangles, by their object)
		struct ShadowBox { uint32_t obj; float box[4]; };
		static thread_local std::vector<ShadowBox> shadow_box;
		shadow_box.clear();
		if (!ground.empty())
			for (const uint32_t i : m_tw_ord)
			{
				if (m_tw_kind[i] != 1 || !w.tag[i].obj || quad_area(q[i].p) == 0) continue;
				ShadowBox *sb = nullptr;
				for (ShadowBox &x : shadow_box) if (x.obj == w.tag[i].obj) sb = &x;
				if (!sb) { shadow_box.push_back({w.tag[i].obj, {1e9f, 1e9f, -1e9f, -1e9f}}); sb = &shadow_box.back(); }
				for (int k = 0; k < 8; k += 2) { sb->box[0] = std::min(sb->box[0], q[i].p[k]); sb->box[1] = std::min(sb->box[1], q[i].p[k + 1]); sb->box[2] = std::max(sb->box[2], q[i].p[k]); sb->box[3] = std::max(sb->box[3], q[i].p[k + 1]); }
			}
		for (size_t f = 0; f < m_tw_ord.size() && !ground.empty();)
		{
			const uint32_t i0 = m_tw_ord[f];
			size_t e = f + 1;
			while (e < m_tw_ord.size() && w.tag[m_tw_ord[e]].obj == w.tag[i0].obj && m_tw_kind[m_tw_ord[e]] == m_tw_kind[i0] && !((w.tag[m_tw_ord[e]].key ^ w.tag[i0].key) & 1)) e++;
			const size_t first = f, count = e - f;
			f = e;
			if ((w.tag[i0].key & 1) || m_tw_kind[i0] == 1 || count < 12) continue;
			const auto it = old.rank.find(w.tag[i0].obj);
			if (it == old.rank.end()) continue;
			float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
			for (size_t p = first; p < first + count; p++)
				for (int k = 0; k < 8; k += 2) { const GpuQuad &g = q[m_tw_ord[p]]; box[0] = std::min(box[0], g.p[k]); box[1] = std::min(box[1], g.p[k + 1]); box[2] = std::max(box[2], g.p[k]); box[3] = std::max(box[3], g.p[k + 1]); }
			if ((box[2] - box[0]) + (box[3] - box[1]) > 700.0f) continue;
			// (and its shadow, which reaches further than the car on the side the light falls to: the piece of road
			// that lay over that part alone was not pulled, and the shadow ended in a straight line below the car in
			// the picture in between. The user, 30 November 2026: "Schatten machen immer noch Probleme". The shadow's
			// own corners, no margin for its soft edge: with 8 pixels more Cruis'n World pulled the road in front of
			// a car in every other picture, and the car's lower third was gone under it.)
			for (const ShadowBox &sb : shadow_box)
				if (sb.obj == w.tag[i0].obj) { box[0] = std::min(box[0], sb.box[0]); box[1] = std::min(box[1], sb.box[1]); box[2] = std::max(box[2], sb.box[2]); box[3] = std::max(box[3], sb.box[3]); }
			for (const Ground &g : ground)
				if (g.pos >= first + count && g.was < it->second && quad_in_box(q[g.i].p, box)) m_tw_pull.push_back({i0, g.i});
		}
		std::stable_sort(m_tw_pull.begin(), m_tw_pull.end(), [](const auto &l, const auto &rr) { return l.first < rr.first; });
	}
	auto pull = [&](int at) {
		auto it = std::lower_bound(m_tw_pull.begin(), m_tw_pull.end(), uint32_t(at), [](const auto &l, uint32_t v) { return l.first < v; });
		m_ip_early.clear();
		for (; it != m_tw_pull.end() && int(it->first) == at; ++it)
		{
			GpuQuad &g = q[it->second];
			if (quad_area(g.p) == 0) continue;
			m_ip_early.push_back(g);
			for (int k = 0; k < 8; k++) g.p[k] = 0;
		}
		if (!m_ip_early.empty()) { m_gpu->draw_over(2, m_ip_early.data(), int(m_ip_early.size())); m_tw_pulled += m_ip_early.size(); }
	};
	// a run of plain quads, cut where an object begins that something is to be painted before
	auto plain = [&](int first, int count) {
		auto it = std::lower_bound(m_tw_pull.begin(), m_tw_pull.end(), uint32_t(first), [](const auto &l, uint32_t v) { return l.first < v; });
		while (it != m_tw_pull.end() && int(it->first) < first + count)
		{
			const int at = int(it->first);
			if (at > first) m_gpu->draw(2, q + first, at - first);
			pull(at);
			count -= at - first; first = at;
			while (it != m_tw_pull.end() && int(it->first) == at) ++it;
		}
		if (count > 0) m_gpu->draw(2, q + first, count);
	};
	for (const RecCmd &c : w.cmd)
	{
		if (c.kind == 3) { interp_overlay(w, c); continue; }   // (half_step: the game's own rows, between what the copy drew and what the game adds)
		if (c.kind == 4) { m_gpu->clear_margins(2); continue; }
		if (c.first < 0 || c.count <= 0 || size_t(c.first) + size_t(c.count) > n) continue;
		if (c.kind == 2 || c.kind == 6) pull(c.first);
		// (a shadow is sent before its car: the ground that is to be painted before the car is to be painted before
		// the shadow too. Painted between the two it lay over the shadow - the user, 30 November 2026: "Schatten
		// verschwinden oder werden abgeschnitten (unter dem Auto)", in the picture in which a car has gone on to the
		// next piece of road.)
		// (Its car is the one of its object, wherever it comes after it - not only right behind it.)
		if (c.kind == 1 && !m_tw_pull.empty() && w.tag.size() == n)
			for (auto [d, next] = std::pair<const RecCmd *, bool>(&c + 1, true); d < w.cmd.data() + w.cmd.size(); d++)
			{
				if (d->kind != 1 && d->kind != 2 && d->kind != 6) next = false;
				if ((d->kind != 2 && d->kind != 6) || d->first < 0 || size_t(d->first) >= n) continue;
				bool its = next;
				for (int i = c.first; i < c.first + c.count && !its; i++) its = w.tag[size_t(i)].obj == w.tag[size_t(d->first)].obj;
				if (its) pull(d->first);
			}
		switch (c.kind)
		{
		case 5: m_gpu->occlude(2, q + c.first, c.count); break;
		case 0: plain(c.first, c.count); if (scene_depth) m_painted.push_back({c.first, c.count}); break;
		case 1:
			if (scene_depth)
			{
				m_shadow_q.assign(m_tw_q.begin() + c.first, m_tw_q.begin() + c.first + c.count);
				for (int i = c.first; i < c.first + c.count && size_t(i) < w.tag.size(); i++)
				{
					const std::array<float, 4> &z = m_tw_qz[size_t(i)];
					const float own = z[0] > 0.0f && z[1] > 0.0f && z[2] > 0.0f && z[3] > 0.0f ? std::min(std::min(z[0], z[1]), std::min(z[2], z[3])) : 0.0f;
					if ((q[i].flags & 0x2000) && !(w.tag[size_t(i)].key & 1) && shadow_hidden(q[i], w.tag[size_t(i)].obj, own, q, qz, m_tw_qz.size()))
						for (int k = 0; k < 8; k++) m_shadow_q[size_t(i - c.first)].p[k] = 0.0f;
				}
				m_gpu->draw_shadows(2, m_shadow_q.data(), int(m_shadow_q.size()));
			}
			else m_gpu->draw_shadows(2, q + c.first, c.count);
			break;
		case 2: car_draw(2, q, qz, m_tw_qz.size(), q + c.first, nullptr, c.count, true, scene_depth && car_tested(c.obj, c.count), 0); break;
		case 6:
		{
			m_test_q.assign(m_tw_q.begin() + c.first, m_tw_q.begin() + c.first + c.count);
			for (int i = 0; i < c.count; i++) for (int k = 0; k < 4; k++) m_test_q[size_t(i)].zp[k] = size_t(c.first + i) < m_tw_qz.size() ? m_tw_qz[size_t(c.first + i)][size_t(k)] : 0.0f;
			bool deep = scene_depth;
			for (const GpuQuad &g : m_test_q) deep = deep && g.zp[0] > 0.0f && g.zp[1] > 0.0f && g.zp[2] > 0.0f && g.zp[3] > 0.0f;
			car_draw(2, q, qz, m_tw_qz.size(), m_test_q.data(), q + c.first, c.count, false, deep && car_tested(c.obj, c.count), c.count);
			if (scene_depth) m_painted.push_back({c.first, c.count});
			break;
		}
		}
	}
	painted_reset();
}

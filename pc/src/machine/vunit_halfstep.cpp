// The half step ahead (22 December 2026: MidVUnit::half_step; [video] half_step, HALFSTEP=1 in the headless tool).
//
// The three games draw a new picture every second vblank. All ways to a picture in between so far started from two
// finished pictures and had to find out which thing of the one is which of the other (docs/GRAPHICS.md); the game's own
// rate raised to a vblank a frame needs no such pairing, but changes the drive wherever the game counts frames
// (docs/PERFORMANCE.md). This takes the second way for the picture alone:
//
//  - the game goes on unchanged, two vblanks a frame;
//  - when its drawing routine has ended (tween_find's places: DIRQ in Cruis'n USA, the same in the other two), a second
//    machine of the same game - the copy - gets its memory and processor as they are then, with the frame's time step
//    set to one vblank instead of two, and runs on: the game's logic, its waits (answered at once, half_answer), the
//    beginning of its next frame and the drawing routine once more. What it draws is the picture a vblank ahead;
//  - then the copy is thrown away. Nothing it did gets back to the game, and a place that counts frames instead of
//    vblanks is wrong by half a frame at most, for one picture, and never adds up.
//
// In the game programs the copy has a thread of its own (half_worker). The game's thread takes two snapshots a picture:
// the machine when its drawing routine ends (the copy runs from it to its first wait), and its RAM when it begins to draw
// the next picture (half_blend; the copy draws, into a record). The game's picture is on display for two vblanks; at the
// second the copy's takes its place, drawn on the renderer's page 2 (half_draw): the 3D world and the backdrop are the
// copy's, everything the game draws after its 3D world - HUD, text - is that of the picture on display.
//
// Measured here: every run of a projection loop (an object's points in the camera's space) in the game's picture before,
// in the copy's and in the game's picture after. The copy's should lie half way between the other two (half_measure).
#include "midvunit.h"
#include "telemetry.h"
#include "perf.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// a number as the C3x keeps it in memory: 8 bits of exponent, the sign, 23 bits of the fraction (c3x_to_double's way back)
static uint32_t c3x_from_double(double v)
{
	if (!(std::fabs(v) > 1e-37)) return 0x80000000u;
	int e = std::ilogb(v);
	double m = std::ldexp(v, -e);   // [1, 2) or (-2, -1]
	if (m == -1.0) { m = -2.0; e--; }
	int64_t f = int64_t(std::floor((m > 0 ? m - 1.0 : m + 2.0) * 8388608.0 + 0.5));
	if (f > 0x7fffff) { if (m > 0) { f = 0; e++; } else f = 0x7fffff; }
	return (uint32_t(e & 0xff) << 24) | (m < 0 ? 0x800000u : 0u) | uint32_t(f);
}

// 0: not one of the places; 1: one, and the other hooks may look at it; 2: the copy has done its picture
int MidVUnit::half_hook(uint32_t pc)
{
	if (m_tw_entry == ~0u) return 0;
	const bool live = m_gpu != nullptr;
	if (pc == m_tw_entry)
	{
		m_tw_seen.clear(); m_tw_seen_obj.clear(); m_tw_open.on = false;
		HalfPic &c = m_hs_cap;
		c.g.clear(); c.p.clear(); c.frame = m_frame_count; c.ret = ram_peek(m_cpu->reg(20));
		if (!m_hs_run || m_hs_watch) c.ram = half_ram();
		if (live)
		{
			const double t0 = perf_now_ms();
			// (what was sent before the routine is a batch of its own: the routine's part of the record can be told apart)
			gpu_flush_quads();
			const int page = (m_page_control >> 2) & 1;
			// (a picture the routine draws more than once - two views - is not one for this)
			m_hs_cur = m_hs_page[page] = m_hs_begun[page] ? ++m_hs_serial : 0;
			m_hs_begun[page] = false;
			m_hs_part[page] = {int(m_rec[page].cmd.size()), 0, int(m_rec[page].q.size())};
			if (m_hs_pending && m_frame_count - m_hs_prev.frame <= 3)
			{
				HalfJob j;
				j.serial = m_hs_forked; j.a = m_hs_prev.ram; j.b = c.ram;
				{ std::lock_guard<std::mutex> lock(m_hs_mutex); m_hs_jobs.push_back(std::move(j)); }
				m_hs_cv.notify_all();
				m_hs_asked = m_hs_forked;
			}
			m_hs_pending = false;
			half_main_ms += perf_now_ms() - t0;
		}
		else if (m_hs_pending) half_finish();
		if (m_hs_run && half_mix && m_hs_a && m_hs_b) half_blend(*m_hs_a, *m_hs_b, true);   // (once more: Off Road Challenge's camera and Cruis'n World's wheels are worked out after the wait)
		m_hs_open = true;
		return 1;
	}
	if (m_hs_open && pc == m_hs_cap.ret)
	{
		if (m_hs_run) { m_hs_open = false; m_hs_done = true; m_cpu->skip_rest_of_slice(); return 2; }
		if (live)
		{
			// (The routine's polygons go to the renderer when the game's own next would, in the vblank after this one:
			// this one is full. Only where they end is kept. Not with new textures: the copy is to have them.)
			pieces_flush();
			if (m_gseg.empty() || m_tex_hi >= 0)
			{
				gpu_flush_quads();   // (while m_hs_open still tells the routine's polygons apart)
				gpu_sync_state();
				half_part((m_page_control >> 2) & 1);
			}
			else m_hs_split = int(m_gseg.size());
		}
		m_hs_open = false;
		half_picture();
		return 1;
	}
	if (!m_hs_open || !m_tw_open.on) return 0;
	for (int k = 0; k < kProjLoops; k++)
	{
		if (m_pl_pc[k] == ~0u || pc != m_tw_end_pc[k] || m_tw_open.loop != k) continue;
		m_tw_open.on = false;
		TwOpen &o = m_tw_open;
		const uint32_t words = m_cpu->reg(11) - o.dst;   // (see tween_hook)
		if (words % 3u == 0 && words >= 3u * o.n && words <= 12u * o.n + 24u) o.n = words / 3u;
		HalfGroup g;
		g.obj = o.obj; g.src = o.src; g.ord = o.ord; g.n = o.n; g.first = uint32_t(m_hs_cap.p.size());
		for (uint32_t i = 0; i < o.n; i++)
		{
			const double x = c3x_to_double(ram_peek(o.dst + 3 * i)), y = c3x_to_double(ram_peek(o.dst + 3 * i + 1)), z = c3x_to_double(ram_peek(o.dst + 3 * i + 2));
			const double f = proj_factor(o.table, o.limit, z);
			m_hs_cap.p.push_back({f > 0 ? (x - 256.0) / f : 0.0, f > 0 ? (y - 200.0) / f : 0.0, f > 0 ? z : -1.0, f});
		}
		m_hs_cap.g.push_back(g);
		return 1;
	}
	return 0;
}

// (Off Road Challenge: a run of a projection loop as it is given - see tween_offroad. Its place and four points 200 units
// from it along the model's axes stand for the object.)
void MidVUnit::half_offroad(const TwGroup &t)
{
	HalfGroup g;
	g.obj = t.obj; g.src = t.src; g.ord = t.ord; g.kind = t.kind; g.first = uint32_t(m_hs_cap.p.size());
	auto add = [&](double x, double y, double z) { m_hs_cap.p.push_back({x, y, z, z > 1.0 ? 400.0 / z : 0.0}); };
	if (t.kind & 4) m_hs_cap.p.push_back({t.aux[1], t.aux[2], 1.0, 1.0});
	else
	{
		add(t.t[0], t.t[1], t.t[2]);
		for (int a = 0; a < 3 && !(t.kind & 8); a++) add(t.t[0] + 200.0 * t.m[a], t.t[1] + 200.0 * t.m[3 + a], t.t[2] + 200.0 * t.m[6 + a]);
	}
	g.n = uint32_t(m_hs_cap.p.size()) - g.first;
	m_hs_cap.g.push_back(g);
}

// The copy waits for the vblank interrupt: it has been.
void MidVUnit::half_answer()
{
	m_hs_holds++;
	if (m_hs_first) { m_hs_done = true; return; }   // (the logic has ended: on with the game's next picture, half_finish)
	if (m_offroad)
	{
		// (LDI (x),R0 / BNE to itself: the interrupt clears x and leaves the vblanks since the last swap in 195A8)
		const uint32_t w = m_ram0[m_cpu->pc()];
		if ((w & 0xffff0000u) == 0x08200000u) m_ram0[0x10000u | (w & 0xffffu)] = 0;
		m_ram0[0x195A8] = 1; m_ram0[0x195A7] = 0;
		return;
	}
	m_ram0[m_sync_in_addr] = m_sync_need == ~0u ? 1u : std::max(1u, m_sync_need);   // (as many vblanks as sync_governor waits for)
	for (uint32_t a : m_hs_clear) if (a) m_ram0[a] = 0;
}

// All of the machine's RAM as it is now, in a store nobody uses any more.
MidVUnit::HalfRam MidVUnit::half_ram()
{
	HalfRam r;
	{
		std::lock_guard<std::mutex> lock(m_hs_mutex);   // (the copy's thread lets go of its own under the lock)
		for (HalfRam &x : m_hs_rams) if (x.use_count() == 1) { r = x; break; }
	}
	if (!r) { r = std::make_shared<std::vector<uint32_t>>(); m_hs_rams.push_back(r); }
	r->resize(m_ram0.size() + 0x1000 + m_ram1.size());
	std::copy(m_ram0.begin(), m_ram0.end(), r->begin());
	std::copy(m_iram_page, m_iram_page + 0x1000, r->begin() + ptrdiff_t(m_ram0.size()));
	std::copy(m_ram1.begin(), m_ram1.end(), r->begin() + ptrdiff_t(m_ram0.size() + 0x1000));
	return r;
}

// The game's drawing routine has ended: the copy goes on from here.
void MidVUnit::half_picture()
{
	const uint32_t step = m_offroad ? 0x1C849u : m_sync_in_addr - 1u;
	half_measure();
	m_hs_prev = m_hs_cap;
	m_hs_prev_ok = m_hs_pending = false;
	if (!half_step || m_hs_failed || (!m_offroad && !m_sync_in_addr)) return;
	const bool live = m_gpu != nullptr;
	if (live && (!m_hs_cur || gpu_hidden || interpolate || m_ui_active)) return;
	if (m_ram0[step] != 2) { half_other++; return; }   // (a frame of another length: menus)
	if (!half_make()) return;
	const double t0 = perf_now_ms();
	std::unique_ptr<HalfState> s;
	{
		std::lock_guard<std::mutex> lock(m_hs_mutex);
		if (m_hs_jobs.size() > 4) return;   // (far behind: nobody has taken its pictures)
		if (!m_hs_states.empty()) { s = std::move(m_hs_states.back()); m_hs_states.pop_back(); }
	}
	if (!s) s = std::make_unique<HalfState>();
	half_take(*s);
	if (live)
	{
		m_hs_forked = s->serial = m_hs_cur;
		HalfJob j;
		j.state = std::move(s);
		{ std::lock_guard<std::mutex> lock(m_hs_mutex); m_hs_jobs.push_back(std::move(j)); }
		m_hs_cv.notify_all();
		m_hs_pending = true;
		half_main_ms += perf_now_ms() - t0;
		return;
	}
	// (the headless tool: here and now)
	MidVUnit &c = *m_hs_copy;
	c.half_give(*s);
	half_copy_ms += perf_now_ms() - t0;
	c.m_hs_draw = int64_t(m_frame_count) >= half_shot_from && int64_t(m_frame_count) <= half_shot_to;
	if (c.m_hs_draw)
	{
		c.m_videoram = m_videoram; c.m_textureram = m_textureram; c.m_nvram = m_nvram;
		m_hs_shot_due = true;
		c.half_shot_dir = half_shot_dir;
	}
	c.m_hs_first = true;
	m_hs_pending = c.half_run();
	c.m_hs_first = false;
	m_hs_logic_ms = perf_now_ms() - t0;
	if (!m_hs_pending) half_fail();
	m_hs_states.push_back(std::move(s));
}

// The copy: a machine of the same game with the same settings (see tween_twin_config: what the drawing depends on).
bool MidVUnit::half_make()
{
	if (m_hs_copy) return true;
	auto t = std::make_unique<MidVUnit>();
	std::string err;
	if (!t->load_roms(m_rom_zip, m_rom_version, err)) { m_hs_failed = true; return false; }
	t->rom_patches = rom_patches; t->subpixel = subpixel; t->native_routines = native_routines; t->dcs_thread = 0; t->steady_cadence = 3;
	t->car_depth = car_depth; t->scene_depth = scene_depth; t->perspective = perspective; t->distance_fade = distance_fade; t->distance_fade_band = distance_fade_band;
	t->clean_cutouts = clean_cutouts; t->clean_sky = clean_sky;
	t->set_wide_margin(m_wide); t->set_hud_spread(m_hud_spread); t->set_shadow_mode(m_shadow_mode);
	t->m_cpu->jit_enabled = m_cpu->jit_enabled; t->m_cpu->recomp_enabled = m_cpu->recomp_enabled; t->m_cpu->native_enabled = m_cpu->native_enabled;
	t->half_step = true; t->half_mix = half_mix;
	t->m_is_twin = m_gpu != nullptr;   // (its polygons are taken as for the renderer)
	t->m_hs_watch = half_log != nullptr;
	t->reset();
	// (its ROM is the game's word for word: what is patched into it at a restart must lie where the game has it, and the game's
	// memory, which the copy is given, points to it)
	std::copy(m_rom.begin(), m_rom.end(), t->m_rom.begin());
	t->m_cpu->jit_static = m_cpu->jit_static; t->m_cpu->jit_strict = m_cpu->jit_strict;
	if (t->m_tw_entry != m_tw_entry) { m_hs_failed = true; return false; }
	t->m_hs_fresh = true;
	m_hs_copy = std::move(t);
	m_hs_tex_lo = 0; m_hs_tex_hi = 0x3fff;
	if (m_gpu) { m_hs_quit = false; m_hs_thread = std::thread([this] { half_worker(); }); }
	return true;
}

void MidVUnit::half_stop()
{
	if (m_hs_thread.joinable())
	{
		{ std::lock_guard<std::mutex> lock(m_hs_mutex); m_hs_quit = true; }
		m_hs_cv.notify_all();
		m_hs_thread.join();
	}
	m_hs_copy.reset();
	m_hs_jobs.clear();
	for (HalfResult &r : m_hs_results) r.serial = 0;
	m_hs_pending = m_hs_open = false;
	m_hs_page[0] = m_hs_page[1] = m_hs_cur = m_hs_forked = m_hs_asked = m_hs_latched = m_hs_drawn = 0;
	m_hs_tex.clear(); m_hs_tex_bytes = 0;
}

void MidVUnit::half_take(HalfState &s)
{
	s.ram = half_ram();
	m_cpu->save_state(s.cpu);
	std::copy(std::begin(m_ctrl), std::end(m_ctrl), std::begin(s.ctrl));
	s.inputs = inputs; s.page_control = m_page_control; s.control_data = m_control_data; s.vpos = m_vpos;
	s.cycles = m_cycles_total; s.frame = m_frame_count; s.bd_frame = m_bd_frame;
	s.tower = m_tower_armed; s.finish = m_finish_loaded; s.zsort = m_zsort_first;
	s.shadow = m_shadow_mode; s.wide = m_wide; s.hud = m_hud_spread; s.clean_sky = clean_sky;
	s.gnd = m_gnd; s.gnd_valid = m_gnd_valid;
	s.pal_ram = m_paletteram; s.pal_rgb = m_palette_rgb;
	s.tex_lo = 0; s.tex_hi = -1;
	if (m_gpu && m_hs_tex_hi >= m_hs_tex_lo)
	{
		s.tex_lo = m_hs_tex_lo; s.tex_hi = std::min(m_hs_tex_hi, int(m_textureram.size() / 256) - 1);
		s.tex.assign(m_textureram.begin() + ptrdiff_t(s.tex_lo) * 256, m_textureram.begin() + ptrdiff_t(s.tex_hi + 1) * 256);
		m_hs_tex_lo = 0x7fffffff; m_hs_tex_hi = -1;
	}
}

// (the copy)
void MidVUnit::half_give(const HalfState &s)
{
	const std::vector<uint32_t> &r = *s.ram;
	const size_t n0 = m_ram0.size();
	m_ram1.resize(r.size() - n0 - 0x1000);
	std::copy(r.begin(), r.begin() + ptrdiff_t(n0), m_ram0.begin());
	std::copy(r.begin() + ptrdiff_t(n0), r.begin() + ptrdiff_t(n0 + 0x1000), m_iram_page);
	std::copy(r.begin() + ptrdiff_t(n0 + 0x1000), r.end(), m_ram1.begin());
	std::copy(std::begin(s.ctrl), std::end(s.ctrl), std::begin(m_ctrl));
	inputs = s.inputs; m_page_control = s.page_control; m_control_data = s.control_data; m_vpos = s.vpos;
	m_cycles_total = s.cycles; m_frame_count = s.frame; m_bd_frame = s.bd_frame; m_adc_event = ~0ull;
	m_tower_armed = s.tower; m_finish_loaded = s.finish; m_zsort_first = s.zsort; m_sort_wait = false;
	m_shadow_mode = s.shadow; m_wide = s.wide; m_hud_spread = s.hud; clean_sky = s.clean_sky;
	m_gnd = s.gnd; m_gnd_valid = s.gnd_valid;
	m_paletteram = s.pal_ram; m_palette_rgb = s.pal_rgb;
	// (the textures it wrote the last time are the game's again)
	for (auto it = m_hs_tex_undo.rbegin(); it != m_hs_tex_undo.rend(); ++it) { m_textureram[it->first] = uint8_t(it->second); m_textureram[it->first + 1] = uint8_t(it->second >> 8); }
	if (!m_hs_tex_undo.empty()) m_tex_gen++;
	m_hs_tex_undo.clear();
	if (s.tex_hi >= s.tex_lo) { std::copy(s.tex.begin(), s.tex.end(), m_textureram.begin() + ptrdiff_t(s.tex_lo) * 256); m_tex_gen++; }
	m_cpu->load_state(s.cpu, true);
	m_cpu->crashed = m_cpu->recomp_stopped = false;
	// (its first run: the program is in its memory now - the processor looks at it, as after a reset)
	if (m_hs_fresh) { m_hs_fresh = false; m_cpu->refresh_hooks(); }
	m_ram0[m_offroad ? 0x1C849u : m_sync_in_addr - 1u] = 1;
	m_dma_data_index = 0; m_sync_need = ~0u; m_sync_work = 0; m_nr_factor = 1;
	m_hs_open = m_hs_done = false; m_hs_holds = 0;
	(m_offroad ? m_ram0[0x195A7] : m_ram0[m_sync_in_addr]) = 0;   // (no vblank since the frame began)
}

// (the copy) a texture word: its own until it is given the game's next state, and noted. Not in Cruis'n World's selection
// screens, where the game holds such writes back (sel_hold).
void MidVUnit::half_texture(size_t o, uint32_t data)
{
	if (o + 1 >= m_textureram.size()) return;
	if (m_world) if (const uint32_t fa = world_flags_addr(); fa && m_ram0[fa - 1] == 3) return;
	m_hs_tex_undo.emplace_back(uint32_t(o), uint16_t(m_textureram[o] | m_textureram[o + 1] << 8));
	m_textureram[o] = uint8_t(data);
	m_textureram[o + 1] = uint8_t(data >> 8);
	m_tex_gen++;
}

// ...and the rows it wrote, for the renderer
void MidVUnit::half_textures(std::vector<HalfTex> &t) const
{
	t.clear();
	std::vector<int> rows;
	for (const auto &u : m_hs_tex_undo) if (const int row = int(u.first >> 8); rows.empty() || rows.back() != row) rows.push_back(row);
	std::sort(rows.begin(), rows.end());
	rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
	for (int row : rows)
	{
		if (t.empty() || t.back().hi + 1 != row) t.push_back({0, row, row, {}});
		t.back().hi = row;
		t.back().rows.insert(t.back().rows.end(), m_textureram.begin() + ptrdiff_t(row) * 256, m_textureram.begin() + ptrdiff_t(row + 1) * 256);
	}
}

// The copy's thread.
void MidVUnit::half_worker()
{
	MidVUnit &c = *m_hs_copy;
	uint64_t stands = 0;   // the picture whose half step has been worked out up to the wait
	double logic_ms = 0;
	std::unique_lock<std::mutex> lock(m_hs_mutex);
	for (;;)
	{
		m_hs_cv.wait(lock, [&] { return m_hs_quit || !m_hs_jobs.empty(); });
		if (m_hs_quit) return;
		HalfJob j = std::move(m_hs_jobs.front());
		m_hs_jobs.pop_front();
		lock.unlock();
		const double t0 = perf_now_ms();
		if (j.state)
		{
			c.half_give(*j.state);
			c.m_hs_draw = false; c.m_hs_first = true;
			stands = c.half_run() ? j.state->serial : 0;
			c.m_hs_first = false;
			logic_ms = perf_now_ms() - t0;
			lock.lock();
			if (!stands) half_failed++;
			j.state->ram.reset();
			m_hs_states.push_back(std::move(j.state));
			continue;
		}
		bool ok = stands == j.serial;
		if (ok)
		{
			c.m_hs_a = j.a; c.m_hs_b = j.b;
			if (c.half_mix) c.half_blend(*j.a, *j.b, false);
			c.half_answer();
			c.m_hs_draw = c.m_hs_rec = true;
			c.m_tw_rec.clear(); c.m_tw_rec.valid = true;
			c.m_page_control ^= 5;   // (the interrupt's page swap)
			if (m_world) c.m_ram0[0xD4CE] ^= 1; else if (!m_offroad) c.m_ram0[0xC972] ^= 1;
			ok = c.half_run();
			c.gpu_flush_quads();
			c.m_hs_draw = c.m_hs_rec = false;
			stands = 0;
		}
		std::vector<HalfTex> tex;
		if (ok) c.half_textures(tex);
		const double ms = logic_ms + perf_now_ms() - t0;
		lock.lock();
		c.m_hs_a.reset(); c.m_hs_b.reset(); j.a.reset(); j.b.reset();
		HalfResult &r = m_hs_results[m_hs_result_next++ % 4];
		r.serial = j.serial; r.ok = ok && c.m_tw_rec.valid; r.ms = float(ms);
		std::swap(r.rec, c.m_tw_rec);
		r.pal = c.m_palette_rgb;
		r.tex.swap(tex);
		if (!r.tex.empty()) half_textured++;
		if (ok) { half_pictures++; half_ms += ms; half_ms_max = std::max(half_ms_max, ms); if (half_times.size() < 200000) half_times.push_back(float(ms)); }
		else half_failed++;
		m_hs_cv_done.notify_all();
	}
}

// page_control_write: the game begins a picture on `page`
void MidVUnit::half_begin(int page)
{
	gpu_flush_quads();
	RecPage &r = m_rec[page & 1];
	r.clear();
	r.valid = true;
	m_hs_page[page & 1] = 0;
	m_hs_begun[page & 1] = true;
}

// The page's record as it is now ends with the drawing routine's part.
void MidVUnit::half_part(int page)
{
	m_hs_part[page & 1].cmd1 = int(m_rec[page & 1].cmd.size());
}

// gpu_flush_quads: the batch into its page's record, the drawing routine's part and what the game sent after it apart
void MidVUnit::half_record()
{
	RecPage &r = m_rec[m_gq_page & 1];
	if (m_hs_split < 0) { if (half_keep()) interp_record_batch(r); return; }
	const size_t split = size_t(m_hs_split);
	m_hs_split = -1;
	if (m_offroad) interp_record_batch(r, 0, split);
	half_part(m_gq_page);
	if (split < m_gseg.size()) interp_record_batch(r, split);
}

// gpu_sync_state: texture rows are about to be sent to the renderer. The copy's picture is painted later than the game
// goes on: it needs what was there.
void MidVUnit::half_note(int lo, int hi)
{
	if (m_gpu_tex.size() != m_textureram.size()) m_gpu_tex = m_textureram;
	lo = std::max(lo, 0); hi = std::min(hi, int(m_textureram.size() / 256) - 1);
	if (hi < lo) return;
	const size_t bytes = size_t(hi - lo + 1) * 256;
	m_hs_tex_lo = std::min(m_hs_tex_lo, lo); m_hs_tex_hi = std::max(m_hs_tex_hi, hi);
	// (kept for as long as a picture made before can still be shown: the one on display and the one behind it)
	while (!m_hs_tex.empty() && m_hs_tex.front().serial + 2 < m_hs_serial) { m_hs_tex_bytes -= m_hs_tex.front().rows.size(); m_hs_tex.erase(m_hs_tex.begin()); }
	if (m_hs_tex_bytes + bytes > (24u << 20)) { m_hs_tex.clear(); m_hs_tex_bytes = 0; m_hs_tex_from = m_hs_serial + 1; }
	else if (m_hs_serial >= m_hs_tex_from && m_hs_serial)
	{
		m_hs_tex.push_back({m_hs_serial - (m_hs_open ? 1 : 0), lo, hi, {}});   // (before the end of its drawing: the picture before's copy had not seen it, this one's has)
		m_hs_tex.back().rows.assign(m_gpu_tex.begin() + ptrdiff_t(lo) * 256, m_gpu_tex.begin() + ptrdiff_t(hi + 1) * 256);
		m_hs_tex_bytes += bytes;
	}
	std::memcpy(m_gpu_tex.data() + size_t(lo) * 256, m_textureram.data() + size_t(lo) * 256, bytes);
}

// run_frame, at the vblank: is it the copy's picture that is shown now? The game's own first, for one vblank.
bool MidVUnit::half_show()
{
	const uint64_t s = m_hs_page[m_present_page];
	if (!s) return false;
	if (m_hs_latched != s) { m_hs_latched = s; return false; }
	return half_draw(s, true);
}

// Where the 2D pictures begin that the drawing routine sends after its last polygon of the 3D world (Off Road Challenge's
// HUD): the command, how many of its quads come before; the batch's announcement (kind 5) and the first of its plain quads.
void MidVUnit::half_tail(const RecPage &r, int cmd0, int cmd1, int &cmd, int &skip, int &batch, int &plain) const
{
	cmd = cmd1; skip = 0; batch = -1; plain = 0;
	for (int ci = cmd1 - 1; ci >= cmd0; ci--)
	{
		const RecCmd &c = r.cmd[size_t(ci)];
		if (c.kind == 5 || c.kind == 3 || c.kind == 4) continue;
		int i = c.count;
		while (i > 0 && (r.tag[size_t(c.first + i - 1)].key & 1)) i--;
		if (i == c.count) break;
		cmd = ci; skip = i;
		if (i > 0) break;
	}
	if (cmd >= cmd1) return;
	for (int ci = cmd; ci >= cmd0 && batch < 0; ci--) if (r.cmd[size_t(ci)].kind == 5) batch = ci;
	if (batch < 0) return;
	const RecCmd &b = r.cmd[size_t(batch)];
	plain = b.first + b.count;
	for (int ci = cmd; ci < cmd1 && r.cmd[size_t(ci)].kind != 5; ci++)
		if (const RecCmd &c = r.cmd[size_t(ci)]; c.kind == 0 || c.kind == 6) { plain = c.first + (ci == cmd ? skip : 0); break; }
}

// The copy's picture that follows the game's picture `serial`, the one on display, onto page 2. False: there is none, or
// (wait false) not yet.
bool MidVUnit::half_draw(uint64_t serial, bool wait)
{
	const int page = m_present_page;
	const RecPage &r = m_rec[page];
	if (m_hs_drawn == serial && (!m_hs_now.ok || m_hs_drawn_cmds == r.cmd.size())) return m_hs_now.ok;
	if (m_hs_drawn != serial)
	{
		if (m_hs_asked != serial) return false;   // (the game has not begun its next picture: it is late)
		std::unique_lock<std::mutex> lock(m_hs_mutex);
		auto result = [&]() -> HalfResult * { for (HalfResult &x : m_hs_results) if (x.serial == serial) return &x; return nullptr; };
		HalfResult *x = result();
		if (!x)
		{
			if (!wait) return false;
			const double t0 = perf_now_ms();
			m_hs_cv_done.wait(lock, [&] { return (x = result()) != nullptr; });
			const double ms = perf_now_ms() - t0;
			half_waited++; half_wait_ms += ms; half_wait_max = std::max(half_wait_max, ms);
		}
		std::swap(m_hs_now, *x);
		x->serial = 0;
		lock.unlock();
		m_hs_drawn = serial;
		if (!r.valid || serial < m_hs_tex_from || r.tag.size() != r.q.size() || m_hs_now.rec.tag.size() != m_hs_now.rec.q.size()) m_hs_now.ok = false;
		if (!m_hs_now.ok) return false;
		RecPage &w = m_hs_now.rec;
		// (Off Road Challenge's HUD: the game's, see below)
		if (m_offroad)
		{
			int cmd, skip, batch, plain;
			half_tail(w, 0, int(w.cmd.size()), cmd, skip, batch, plain);
			if (cmd < int(w.cmd.size()))
			{
				if (batch >= 0) w.cmd[size_t(batch)].count = plain - w.cmd[size_t(batch)].first;
				w.cmd[size_t(cmd)].count = skip;
				w.cmd.resize(size_t(cmd) + 1);
			}
		}
		m_hs_cmd = w.cmd; m_hs_nq = w.q.size();
		tween_textures(w.q.data(), w.q.size());
	}
	struct Timed { MidVUnit &m; double t0; ~Timed() { const double d = perf_now_ms() - t0; m.half_draw_ms += d; m.half_draw_max = std::max(m.half_draw_max, d); } } timed{*this, perf_now_ms()};
	m_hs_drawn_cmds = r.cmd.size();
	// the picture put together: what the CPU drew before the 3D world, the copy's polygons, and what the game sent after
	// its 3D world
	RecPage &w = m_hs_now.rec;
	const HalfPart part = m_hs_part[page];
	w.cmd.clear(); w.ovl.clear(); w.q.resize(m_hs_nq); w.tag.resize(m_hs_nq);
	auto rows = [&](const RecCmd &c) { RecCmd k = c; if (c.kind == 3) { k.obj = uint32_t(w.ovl.size()); w.ovl.insert(w.ovl.end(), r.ovl.begin() + c.obj, r.ovl.begin() + c.obj + ptrdiff_t(c.count) * 512); } w.cmd.push_back(k); };
	for (int ci = 0; ci < part.cmd0; ci++) if (r.cmd[size_t(ci)].kind == 3 || r.cmd[size_t(ci)].kind == 4) rows(r.cmd[size_t(ci)]);
	w.cmd.insert(w.cmd.end(), m_hs_cmd.begin(), m_hs_cmd.end());
	int from = part.cmd1, skip = 0, batch = -1, plain = 0;
	if (m_offroad) half_tail(r, part.cmd0, part.cmd1, from, skip, batch, plain);
	for (int ci = part.cmd0; ci < from; ci++) if (r.cmd[size_t(ci)].kind == 3 || r.cmd[size_t(ci)].kind == 4) rows(r.cmd[size_t(ci)]);
	const int q0 = part.q0, shift = int(m_hs_nq) - q0;
	w.q.insert(w.q.end(), r.q.begin() + q0, r.q.end());
	w.tag.insert(w.tag.end(), r.tag.begin() + q0, r.tag.end());
	if (batch >= 0) if (const RecCmd &b = r.cmd[size_t(batch)]; b.first + b.count > plain) w.cmd.push_back({5, plain + shift, b.first + b.count - plain, 0, 0, 0, 0});
	for (int ci = from; ci < int(r.cmd.size()); ci++)
	{
		RecCmd c = r.cmd[size_t(ci)];
		if (c.kind == 3 || c.kind == 4) { rows(c); continue; }
		c.first += shift;
		if (ci == from) { c.first += skip; c.count -= skip; }
		w.cmd.push_back(c);
	}
	// the colours as the copy had them, the textures as they were when it was made, with those it wrote itself
	int plo = 0x7fffffff, phi = -1;
	for (int i = 0; i < int(m_palette_rgb.size()) && i < int(m_hs_now.pal.size()); i++) if (m_palette_rgb[size_t(i)] != m_hs_now.pal[size_t(i)]) { plo = std::min(plo, i); phi = i; }
	if (phi >= 0) m_gpu->upload_palette(m_hs_now.pal.data(), plo, phi);
	bool tex = false;
	for (auto it = m_hs_tex.rbegin(); it != m_hs_tex.rend(); ++it)
	{
		if (it->serial < serial) continue;
		m_ip_tex_scratch.resize(m_gpu_tex.size());
		std::memcpy(m_ip_tex_scratch.data() + size_t(it->lo) * 256, it->rows.data(), it->rows.size());
		m_gpu->upload_texture_rows(m_ip_tex_scratch.data(), it->lo, it->hi);
		tex = true;
	}
	if (!m_hs_now.tex.empty())
	{
		if (m_gpu_tex.size() != m_textureram.size()) m_gpu_tex = m_textureram;
		m_ip_tex_scratch.resize(m_gpu_tex.size());
	}
	for (const HalfTex &t : m_hs_now.tex)
	{
		std::memcpy(m_ip_tex_scratch.data() + size_t(t.lo) * 256, t.rows.data(), t.rows.size());
		m_gpu->upload_texture_rows(m_ip_tex_scratch.data(), t.lo, t.hi);
	}
	std::swap(m_tw_rec, w);
	tween_replay(r, 0, 0);
	std::swap(m_tw_rec, w);
	if (tex) for (const HalfTex &t : m_hs_tex) if (t.serial >= serial) m_gpu->upload_texture_rows(m_gpu_tex.data(), t.lo, t.hi);
	for (const HalfTex &t : m_hs_now.tex) m_gpu->upload_texture_rows(m_gpu_tex.data(), t.lo, t.hi);
	if (phi >= 0) m_gpu->upload_palette(m_palette_rgb.data(), plo, phi);
	// the renderer's copy of the CPU-drawn layer as the game left it
	if (!w.ovl.empty() && m_ovl_mirror.size() == 512u * 512u) m_gpu->restore_overlay(m_ovl_mirror.data());
	m_gpu->flush();   // (to the renderer now)
	return true;
}

void MidVUnit::half_fail()
{
	MidVUnit &c = *m_hs_copy;
	half_failed++;
	if (half_failed <= 5) std::fprintf(stderr, "HALF f%llu failed at %06X after %d waits%s%c", (unsigned long long)m_frame_count, c.m_cpu->pc(), c.m_hs_holds, c.m_cpu->crashed ? " (crashed)" : "", 10);
}

// the page that is being drawn, as a picture
void MidVUnit::half_shot(char kind, uint64_t frame) const
{
	char name[400];
	std::snprintf(name, sizeof(name), "%s/%06llu%c.ppm", half_shot_dir.c_str(), (unsigned long long)frame, kind);
	std::FILE *f = std::fopen(name, "wb");
	if (!f) return;
	std::fprintf(f, "P6\n512 400\n255\n");
	const size_t page = (m_page_control & 4) ? 0x40000 : 0;
	for (size_t i = 0; i < 512 * 400; i++)
	{
		const uint32_t c = m_palette_rgb[m_videoram[page + i] & 0x7fff];
		const uint8_t p[3] = {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
		std::fwrite(p, 1, 3, f);
	}
	std::fclose(f);
}

// (the copy) on, until m_hs_done
bool MidVUnit::half_run()
{
	m_hs_done = false;
	m_hs_run = true;
	m_sync_chunk = 1 << 19;
	for (int i = 0; i < 40 && !m_hs_done && !m_cpu->crashed && !m_cpu->recomp_stopped; i++)
	{
		m_sync_hold = false;
		m_cpu->run(1 << 19);
		// (the sorting of the objects goes on until it is done or the vblank interrupt clears this)
		if (m_offroad) m_ram0[0x1B727] = 0;
		for (uint32_t w : m_hs_clear) if (w) m_ram0[w] = 0;
	}
	m_sync_chunk = 0;
	m_hs_run = false;
	return m_hs_done;
}

// The game begins to draw its next picture, two vblanks on: the copy, which stands at the wait before its own, gets
// what the game works out by the call instead of by the time (half_blend) and draws.
void MidVUnit::half_finish()
{
	m_hs_pending = false;
	MidVUnit &c = *m_hs_copy;
	if (m_frame_count - m_hs_prev.frame > 3) return;   // (the game did something else in between)
	const double t0 = perf_now_ms();
	c.m_hs_a = m_hs_prev.ram; c.m_hs_b = m_hs_cap.ram;
	if (half_mix) c.half_blend(*c.m_hs_a, *c.m_hs_b, false);
	c.half_answer();
	if (c.m_hs_draw)
	{
		c.m_page_control ^= 5;   // (the interrupt's page swap)
		if (m_world) c.m_ram0[0xD4CE] ^= 1; else if (!m_offroad) c.m_ram0[0xC972] ^= 1;
	}
	const bool ok = c.half_run();
	if (ok && c.m_hs_draw) { c.m_hs_first = true; c.half_run(); c.m_hs_first = false; c.half_shot('h', m_hs_prev.frame); }
	const double ms = m_hs_logic_ms + perf_now_ms() - t0;
	if (!ok) { half_fail(); return; }
	half_times.push_back(float(ms)); half_ms += ms; half_ms_max = std::max(half_ms_max, ms);
	half_pictures++;
	m_hs_prev_ok = true;
}

// Where the camera and the lists of objects are. Cruis'n USA's DIRQ and Cruis'n World's 5D begin alike: LDI (poster),AR2 /
// LDI AR2,R3 / LDI (camera matrix),R2 / CALL, the words before that one the pointers to its position and its angles; then
// LDI (list),AR0 / CALL DISPLAY four times.
void MidVUnit::half_find()
{
	m_hs_cam = 0; m_hs_heads.clear();
	if (m_tw_entry == ~0u) return;
	if (m_offroad) { m_hs_heads.push_back(0x111F4); return; }
	uint32_t show = 0;
	for (uint32_t i = m_tw_entry; i < m_tw_entry + 0x50; i++)
	{
		if (!m_hs_cam && (m_ram0[i] >> 16) == 0x082A && m_ram0[i + 1] == 0x0803000A && (m_ram0[i + 2] >> 16) == 0x0822) m_hs_cam = (m_ram0[i + 2] & 0xffff) - 2;
		if ((m_ram0[i] >> 16) != 0x0828 || (m_ram0[i + 1] >> 24) != 0x62 || (show && m_ram0[i + 1] != show)) continue;
		show = m_ram0[i + 1];
		m_hs_heads.push_back(m_ram0[i] & 0xffff);
	}
	if (std::getenv("ROMPATCH_LOG")) std::fprintf(stderr, "Half step: camera pointers at %X, %u object lists%c", m_hs_cam, unsigned(m_hs_heads.size()), 10);
}

// (the copy) The games turn the camera, and the other cars, by a part of what is missing at every call, whatever the
// time step: after half a step the copy has turned as far as the game after a whole one. But when the copy draws, the
// game has worked out its next picture, and an object keeps its place in memory while it lives: where the copy's object
// and the game's two are the same, position and turn are set to the middle of the game's two. The copy's own place is
// the check: it lies on the way between them, or the object has jumped and stays as the copy has it.
void MidVUnit::half_blend(const std::vector<uint32_t> &a, const std::vector<uint32_t> &b, bool drawing)
{
	const uint32_t n0 = uint32_t(m_ram0.size()), n1 = uint32_t(m_ram1.size());
	auto at = [&](uint32_t x) -> int64_t { return x < n0 ? int64_t(x) : x >= 0x809000 && x < 0x80A000 ? int64_t(n0 + x - 0x809000) : x >= 0x400000 && x - 0x400000 < n1 ? int64_t(n0 + 0x1000 + x - 0x400000) : -1; };
	auto put = [&](uint32_t x, double v) { const uint32_t w = c3x_from_double(v); if (x >= 0x809000 && x < 0x80A000) m_iram_page[x - 0x809000] = w; else ram_poke(x, w); };
	auto place = [&](uint32_t x, double far_) {
		const int64_t k = at(x);
		double d2 = 0, e2 = 0, m[3];
		for (int i = 0; i < 3; i++)
		{
			const double p = c3x_to_double(a[size_t(k + i)]), q = c3x_to_double(b[size_t(k + i)]), h = c3x_to_double(ram_peek(x + uint32_t(i)));
			m[i] = (p + q) / 2; d2 += (q - p) * (q - p); e2 += (h - m[i]) * (h - m[i]);
		}
		if (d2 > far_ * far_ || e2 > d2 * 0.36 + 1.0) return false;
		for (int i = 0; i < 3; i++) put(x + uint32_t(i), m[i]);
		return true;
	};
	// (the turn half way between two: their mean, made a rotation again. least: the sum of the products of their words, 1 + 2 *
	// the angle's cosine; turned by more than that - a cut, a wheel that may as well have turned the other way - the copy's stays)
	auto turn = [&](uint32_t x, int stride, double least = 2.41) {
		const int64_t k = at(x);
		double p[9], q[9], m[9];
		for (int i = 0; i < 9; i++) { const int64_t o = k + (i / 3) * stride + i % 3; p[i] = c3x_to_double(a[size_t(o)]); q[i] = c3x_to_double(b[size_t(o)]); m[i] = (p[i] + q[i]) / 2; }
		double dot = 0, pp = 0, qq = 0;
		for (int i = 0; i < 9; i++) { dot += p[i] * q[i]; pp += p[i] * p[i]; qq += q[i] * q[i]; }
		if (std::fabs(pp - 3.0) > 0.15 || std::fabs(qq - 3.0) > 0.15 || dot < least) return false;
		for (int it = 0; it < (dot > 2.41 ? 2 : 6); it++)
		{
			const double c0 = m[4] * m[8] - m[5] * m[7], c1 = m[5] * m[6] - m[3] * m[8], c2 = m[3] * m[7] - m[4] * m[6];
			const double det = m[0] * c0 + m[1] * c1 + m[2] * c2;
			if (std::fabs(det) < 0.01) return false;
			const double t[9] = {c0, c1, c2, m[2] * m[7] - m[1] * m[8], m[0] * m[8] - m[2] * m[6], m[1] * m[6] - m[0] * m[7], m[1] * m[5] - m[2] * m[4], m[2] * m[3] - m[0] * m[5], m[0] * m[4] - m[1] * m[3]};
			for (int i = 0; i < 9; i++) m[i] = (m[i] + t[i] / det) / 2;
		}
		// (the games' matrices are not quite rotations - the camera of Cruis'n World's cockpit view is up to 1 % smaller in the
		// horizontal: the rows get the length they have there)
		for (int i = 0; i < 3; i++)
		{
			const double l = (std::sqrt(p[i * 3] * p[i * 3] + p[i * 3 + 1] * p[i * 3 + 1] + p[i * 3 + 2] * p[i * 3 + 2]) + std::sqrt(q[i * 3] * q[i * 3] + q[i * 3 + 1] * q[i * 3 + 1] + q[i * 3 + 2] * q[i * 3 + 2])) / 2;
			for (int j = 0; j < 3; j++) put(x + uint32_t(i * stride + j), m[i * 3 + j] * l);
		}
		return true;
	};
	while (m_offroad && drawing)
	{
		// (rows of the matrix with the translation behind each: place = -matrix' * translation)
		const uint32_t cam = m_ram0[0x1120B];
		const int64_t k = at(cam);
		if (k < 0) break;
		double eye[2][3], h[12], eh[3];
		for (int w = 0; w < 3; w++)
			for (int j = 0; j < 3; j++)
			{
				double s = 0;
				for (int i = 0; i < 3; i++)
				{
					auto v = [&](int o) { return w == 2 ? c3x_to_double(ram_peek(cam + uint32_t(o))) : c3x_to_double((w ? b : a)[size_t(k + o)]); };
					s -= v(i * 4 + j) * v(i * 4 + 3);
				}
				(w == 2 ? eh[j] : eye[w][j]) = s;
			}
		double d2 = 0, e2 = 0;
		for (int j = 0; j < 3; j++) { d2 += (eye[1][j] - eye[0][j]) * (eye[1][j] - eye[0][j]); const double e = eh[j] - (eye[0][j] + eye[1][j]) / 2; e2 += e * e; }
		if (d2 > 3000.0 * 3000.0 || e2 > d2 * 0.36 + 100.0 || !turn(cam, 4)) break;
		for (int o = 0; o < 12; o++) h[o] = c3x_to_double(ram_peek(cam + uint32_t(o)));
		for (int i = 0; i < 3; i++) { double s = 0; for (int j = 0; j < 3; j++) s -= h[i * 4 + j] * (eye[0][j] + eye[1][j]) / 2; put(cam + uint32_t(i * 4 + 3), s); }
		// (cosine and sine of the heading)
		const double c = (c3x_to_double(a[0x19718]) + c3x_to_double(b[0x19718])) / 2, s = (c3x_to_double(a[0x19729]) + c3x_to_double(b[0x19729])) / 2, l = std::hypot(c, s);
		if (l > 0.9) { put(0x19718, c / l); put(0x19729, s / l); }
		break;
	}
	if (m_hs_cam)
	{
		const uint32_t pos = m_ram0[m_hs_cam], rad = m_ram0[m_hs_cam + 1], mat = m_ram0[m_hs_cam + 2];
		if (at(pos) >= 0 && at(rad) >= 0 && at(mat) >= 0 && place(pos, 3000.0) && turn(mat, 3))
			for (uint32_t i = 0; i < 3; i++)
			{
				const double p = c3x_to_double(a[size_t(at(rad + i))]), d = std::remainder(c3x_to_double(b[size_t(at(rad + i))]) - p, 6.283185307179586);
				put(rad + i, p + d / 2);
			}
	}
	const uint32_t opos = m_offroad ? 0xB : 1, oid = m_offroad ? 6 : 0xF;
	for (uint32_t head : m_hs_heads)
	{
		uint32_t o = ram_peek(m_ram0[head]);
		for (int n = 0; o && n < 6000; n++)
		{
			const int64_t k = at(o);
			if (k < 0) break;
			if (a[size_t(k + oid)] == b[size_t(k + oid)] && a[size_t(k + oid)] == ram_peek(o + oid) && place(o + opos, 3000.0))
			{
				m_hs_blended++;
				if (m_offroad)
				{
					for (uint32_t i = 0xE; i < 0x11; i++)
					{
						// (32 bits a turn)
						const uint32_t p = a[size_t(k + i)];
						const int32_t w = int32_t(b[size_t(k + i)] - p);
						if (w > -0x20000000 && w < 0x20000000) ram_poke(o + i, p + uint32_t(w / 2));
					}
				}
				else
				{
					turn(o + 4, 3);
					// a car's moving parts, each with a matrix of its own: a list (SYS.EQU: DYNALINK, DYNAMATRIX) in Cruis'n USA, a part
					// of the object's record in Cruis'n World
					if (ram_peek(o + 0xE) & 0x800u)
					{
						if (m_world) for (uint32_t i = 0x5A; i < 0xA7;) i += turn(o + i, 3, -0.7) ? 9 : 1;
						else for (uint32_t p = ram_peek(o + 0x1A), c = 0; p && p < n0 && c < 12 && a[p] == b[p]; p = m_ram0[p], c++) turn(p + 7, 3, -0.7);
					}
				}
			}
			else m_hs_kept++;
			o = ram_peek(o);
		}
	}
}

// What the copy did to each word of RAM that differs between the game's two pictures, as the drawing routine finds them:
// half of the way (as a float of the C3x or as an integer), the whole way (a place that counts calls), nothing.
void MidVUnit::half_words()
{
	if (!m_hs_prev.ram || !m_hs_copy->m_hs_cap.ram || !m_hs_cap.ram) return;
	const auto &a = *m_hs_prev.ram, &h = *m_hs_copy->m_hs_cap.ram, &b = *m_hs_cap.ram;
	if (a.size() != b.size() || h.size() != b.size()) return;
	m_hs_words.resize(b.size());
	for (size_t i = 0; i < b.size(); i++)
	{
		if (a[i] == b[i]) continue;
		HalfWord &w = m_hs_words[i];
		const double fa = c3x_to_double(a[i]), fb = c3x_to_double(b[i]), fh = c3x_to_double(h[i]);
		w.moved++; w.d += std::fabs(fb - fa);
		if (h[i] == b[i]) w.whole++;
		else if (h[i] == a[i]) w.none++;
		else if (std::fabs(fh - (fa + fb) / 2) <= 0.05 * std::fabs(fb - fa) || std::abs(int64_t(int32_t(h[i])) * 2 - int32_t(a[i]) - int32_t(b[i])) <= 1) w.half++;
	}
}

void MidVUnit::half_words_write(std::FILE *f) const
{
	for (size_t i = 0; i < m_hs_words.size(); i++)
		if (const HalfWord &w = m_hs_words[i]; w.moved)
			std::fprintf(f, "%X,%u,%u,%u,%u,%g\n", uint32_t(i < m_ram0.size() ? i : 0x809000 + i - m_ram0.size()), w.moved, w.half, w.whole, w.none, w.d / w.moved);
}

// The game's picture after has come: where is each thing of the copy's between the two?
// half_log: a line a run of a projection loop - frame, object, model, kind, points, depth, how far it moved (screen pixels,
// the mean of its points), how far the copy's lies from the middle of the way (pixels), which part of the way it is (0.5).
void MidVUnit::half_measure()
{
	if (!m_hs_prev_ok || !half_log) return;
	half_words();
	const HalfPic &a = m_hs_prev, &h = m_hs_copy->m_hs_cap, &b = m_hs_cap;
	auto key = [](const HalfGroup &g) { return (uint64_t(g.obj) << 32) ^ (uint64_t(g.src) << 8) ^ (uint64_t(g.kind) << 24) ^ g.ord; };
	std::unordered_map<uint64_t, uint32_t> ia, ih;
	for (size_t i = 0; i < a.g.size(); i++) ia.emplace(key(a.g[i]), uint32_t(i));
	for (size_t i = 0; i < h.g.size(); i++) ih.emplace(key(h.g[i]), uint32_t(i));
	// (drawn by the copy only: it would flicker)
	std::unordered_map<uint64_t, uint32_t> ib;
	for (size_t i = 0; i < b.g.size(); i++) ib.emplace(key(b.g[i]), uint32_t(i));
	for (const HalfGroup &g : h.g)
	{
		half_runs++;
		if (!ia.count(key(g)) && !ib.count(key(g))) { half_only++; m_hs_only[g.src]++; }
	}
	for (const HalfGroup &g : b.g)
	{
		const auto fa = ia.find(key(g)), fh = ih.find(key(g));
		if (fa == ia.end()) { if (fh != ih.end()) half_new++; continue; }
		if (fh == ih.end()) { std::fprintf(half_log, "%llu,%X,%X,%u,%u,-1,0,0,-9\n", (unsigned long long)b.frame, g.obj, g.src, g.kind, g.n); continue; }
		const HalfGroup &ga = a.g[fa->second], &gh = h.g[fh->second];
		if (ga.n != g.n || gh.n != g.n) continue;
		double moved = 0, off = 0, along = 0, len2 = 0, depth = 0;
		int n = 0;
		for (uint32_t i = 0; i < g.n; i++)
		{
			const HalfPoint &p = a.p[ga.first + i], &q = h.p[gh.first + i], &r = b.p[g.first + i];
			if (!(p.f > 0) || !(q.f > 0) || !(r.f > 0) || p.z < 100.0 * (g.kind & 4 ? 0 : 1) || r.z < 100.0 * (g.kind & 4 ? 0 : 1)) continue;
			const double mz = (p.z + r.z) / 2, mf = (p.f * p.z + r.f * r.z) / 2 / mz;
			const double ax = p.x * p.f, ay = p.y * p.f, bx = r.x * r.f, by = r.y * r.f, hx = q.x * q.f, hy = q.y * q.f;
			const double mx = (p.x + r.x) / 2 * mf, my = (p.y + r.y) / 2 * mf;
			if (std::fabs(ax) > 600 || std::fabs(ay) > 500 || std::fabs(bx) > 600 || std::fabs(by) > 500) continue;
			moved += std::hypot(bx - ax, by - ay); off += std::hypot(hx - mx, hy - my); depth += r.z;
			const double wx = r.x - p.x, wy = r.y - p.y, wz = r.z - p.z;
			along += (q.x - p.x) * wx + (q.y - p.y) * wy + (q.z - p.z) * wz; len2 += wx * wx + wy * wy + wz * wz;
			n++;
		}
		if (n) std::fprintf(half_log, "%llu,%X,%X,%u,%u,%.0f,%.3f,%.3f,%.3f\n", (unsigned long long)b.frame, g.obj, g.src, g.kind, g.n, depth / n, moved / n, off / n, len2 > 1e-6 ? along / len2 : 0.5);
	}
}

// voodoo1_device (voodoo1.h): MAME's voodoo_1_device with its screen and the owner's hooks, and the draw sink's calls.
#include "voodoo1.h"
#include "voodoo_banshee.h"

// the Banshee's own members the draw sink's state needs (voodoo_banshee.h: friend)
struct voodoo3_access
{
	static void state(mvd::voodoo_banshee_device &d, ::voodoo_draw_state &st)
	{
		// the linear frame buffer: the memory from the tile aperture's base on (lfb_buffer_indirect)
		st.lfb_offset = d.m_lfb_base * 4;
		// the picture's table (update): 256 entries, the second 256 with vidProcCfg bit 13; none with bit 11
		const mvd::u32 config = d.m_io_regs.read(mvd::voodoo::banshee_io_regs::vidProcCfg);
		st.clut = mvd::BIT(config, 11) ? nullptr : reinterpret_cast<const mvd::u32 *>(&d.m_clut[256 * mvd::BIT(config, 13)]);
		st.clut_entries = 256;
	}
};

namespace mvd {

//-------------------------------------------------
//  the draw sink's calls (declared in voodoo.h by the port script)
//-------------------------------------------------

void voodoo_1_device::sink_state(::voodoo_draw_state &st)
{
	st.fbi_regs = m_reg.subset(0);
	st.tmu_regs[0] = BIT(m_chipmask, 1) ? m_tmu[0].regs().subset(0) : nullptr;
	st.tmu_regs[1] = BIT(m_chipmask, 2) ? m_tmu[1].regs().subset(0) : nullptr;
	st.fbram = m_fbram;
	st.fbmask = m_fbmask;
	// texture RAM follows the frame buffer (device_start: separate frame buffer and texture RAM, Voodoo 1)
	u8 *const tmu0 = m_fbram + m_fbmem_in_mb * 1024 * 1024;
	st.tmu_ram[0] = BIT(m_chipmask, 1) ? tmu0 : nullptr;
	st.tmu_mask[0] = m_tmumem0_in_mb * 1024 * 1024 - 1;
	st.tmu_ram[1] = BIT(m_chipmask, 2) ? tmu0 + m_tmumem0_in_mb * 1024 * 1024 : nullptr;
	st.tmu_mask[1] = m_tmumem1_in_mb ? m_tmumem1_in_mb * 1024 * 1024 - 1 : 0;
	u32 const drawbuf = m_reg.fbz_mode().draw_buffer();
	st.draw_offset = (drawbuf == 0) ? m_rgboffs[m_frontbuf] : (drawbuf == 1) ? m_rgboffs[m_backbuf] : ~0u;
	st.aux_offset = m_auxoffs;
	st.rowpixels = m_renderer->rowpixels();
	st.yorigin = m_renderer->yorigin();
	st.frontbuf = m_frontbuf;
	st.backbuf = m_backbuf;
	for (int i = 0; i < 3; i++)
		st.rgb_offset[i] = m_rgboffs[i];
	st.fogblend = m_renderer->fogblend();
	st.fogdelta = m_renderer->fogdelta();
	st.fogdelta_mask = m_renderer->fogdelta_mask();
	st.bilinear_mask = m_renderer->bilinear_mask();
	st.clut = reinterpret_cast<const u32 *>(m_clut.data());
	st.clut_entries = 33;
	st.shared_ram = false;
	st.lfb_offset = 0;
	st.lfb_rowpixels = 1u << m_lfb_stride;
	if (m_model >= voodoo::voodoo_model::VOODOO_BANSHEE)
	{
		// one memory for everything (voodoo_banshee_device::device_start: the TMUs' RAM is the frame buffer's); what is
		// drawn goes to the back buffer whatever fbzMode says (draw_buffer_indirect)
		st.shared_ram = true;
		st.tmu_ram[0] = st.tmu_ram[1] = m_fbram;
		st.tmu_mask[0] = st.tmu_mask[1] = m_fbmask;
		st.draw_offset = m_rgboffs[m_backbuf];
		::voodoo3_access::state(static_cast<voodoo_banshee_device &>(*this), st);
	}
}

// the texture of a TMU as the rasterizer decoded it
static void sink_texture(::voodoo_triangle_setup::tmu_setup &t, voodoo::rasterizer_texture const *tex)
{
	t.lookup = reinterpret_cast<const uint32_t *>(tex->sink_lookup());
	for (int i = 0; i < 9; i++)
		t.lodoffset[i] = tex->sink_lodoffset()[i];
	t.ram_mask = tex->sink_mask();
	tex->sink_lod(t.lodmin, t.lodmax, t.lodbias, t.lodmask, t.wmask, t.hmask);
	tex->sink_detail(t.detailscale, t.detailmax, t.detailbias);
}

void voodoo_1_device::sink_triangle(voodoo::poly_data const &poly, voodoo::voodoo_renderer::vertex_t const *vert)
{
	::voodoo_draw_state st;
	sink_state(st);
	::voodoo_triangle_setup s;
	for (int i = 0; i < 3; i++)
	{
		s.vx[i] = vert[i].x;
		s.vy[i] = vert[i].y;
	}
	s.ax = poly.ax; s.ay = poly.ay;
	s.startr = poly.startr; s.startg = poly.startg; s.startb = poly.startb; s.starta = poly.starta;
	s.drdx = poly.drdx; s.dgdx = poly.dgdx; s.dbdx = poly.dbdx; s.dadx = poly.dadx;
	s.drdy = poly.drdy; s.dgdy = poly.dgdy; s.dbdy = poly.dbdy; s.dady = poly.dady;
	s.startz = poly.startz; s.dzdx = poly.dzdx; s.dzdy = poly.dzdy;
	s.startw = poly.startw; s.dwdx = poly.dwdx; s.dwdy = poly.dwdy;
	s.tmu[0] = { poly.tex0 != nullptr, poly.starts0, poly.startt0, poly.startw0, poly.ds0dx, poly.dt0dx, poly.dw0dx, poly.ds0dy, poly.dt0dy, poly.dw0dy };
	s.tmu[1] = { poly.tex1 != nullptr, poly.starts1, poly.startt1, poly.startw1, poly.ds1dx, poly.dt1dx, poly.dw1dx, poly.ds1dy, poly.dt1dy, poly.dw1dy };
	if (!s.tmu[0].enabled)
		s.tmu[0] = {};
	else
		sink_texture(s.tmu[0], poly.tex0);
	if (!s.tmu[1].enabled)
		s.tmu[1] = {};
	else
		sink_texture(s.tmu[1], poly.tex1);
	for (int t = 0; t < 2; t++)
	{
		// (the register if something else has written it since: the float is what was cut off to it)
		auto exact = [](float f, s64 reg) { const double v = double(f) * 4294967296.0; return std::fabs(v - double(reg)) < 1.0 ? v : double(reg); };
		auto &u = s.tmu[t];
		u.exact_startw = exact(m_sink_w[t][0], u.startw); u.exact_dwdx = exact(m_sink_w[t][1], u.dwdx); u.exact_dwdy = exact(m_sink_w[t][2], u.dwdy);
	}
	s.color0 = poly.color0; s.color1 = poly.color1; s.chromakey = poly.chromakey; s.chromarange = poly.chromarange;
	s.fogcolor = poly.fogcolor; s.zacolor = poly.zacolor; s.stipple = poly.stipple; s.alpharef = poly.alpharef;
	s.clipleft = poly.clipleft; s.clipright = poly.clipright; s.cliptop = poly.cliptop; s.clipbottom = poly.clipbottom;
	s.generic = poly.raster.generic();
	s.fbzcp = poly.raster.fbzcp().raw();
	s.alphamode = poly.raster.alphamode().raw();
	s.fogmode = poly.raster.fogmode().raw();
	s.fbzmode = poly.raster.fbzmode().raw();
	s.texmode0 = poly.raster.texmode0().raw();
	s.texmode1 = poly.raster.texmode1().raw();
	s.mark = m_sink_mark & 63;
	m_draw_sink->triangle(st, s);
}

void voodoo_1_device::sink_fastfill(voodoo::poly_data const &poly)
{
	::voodoo_draw_state st;
	sink_state(st);
	m_draw_sink->fastfill(st, poly.raster.fbzmode().raw(), poly.clipleft, poly.clipright, poly.cliptop, poly.clipbottom, poly.color1, poly.zacolor);
}

void voodoo_1_device::sink_lfb_write(offs_t offset, u32 data, u32 mem_mask)
{
	::voodoo_draw_state st;
	sink_state(st);
	m_draw_sink->lfb_write(st, offset, data, mem_mask);
}

void voodoo_1_device::sink_texture_write(offs_t offset, u32 data)
{
	::voodoo_draw_state st;
	sink_state(st);
	m_draw_sink->texture_write(st, BIT(offset, 19, 2), offset, data);
}

void voodoo_1_device::sink_texture_dest(int tmu, u8 const *dest, u32 bytes)
{
	const u8 *base = m_fbram + (m_fbmem_in_mb + (tmu ? m_tmumem0_in_mb : 0)) * 1024 * 1024;
	if (dest >= base) m_draw_sink->texture_written(tmu, u32(dest - base), bytes);
}

void voodoo_1_device::sink_fb_written(u32 byte_offset, u32 bytes)
{
	::voodoo_draw_state st;
	sink_state(st);
	m_draw_sink->fb_written(st, byte_offset, bytes);
}

void voodoo_1_device::sink_swap()
{
	::voodoo_draw_state st;
	sink_state(st);
	m_draw_sink->swap(st);
}

} // namespace mvd


//-------------------------------------------------
//  voodoo1_device
//-------------------------------------------------

// the device: MAME's voodoo_1_device, or its voodoo_3_device (a Banshee with two texture units) behind the same calls
struct voodoo1_device::impl
{
	static inline mvd::machine_config m_config;
	std::unique_ptr<mvd::voodoo_1_device> d;
	mvd::voodoo_banshee_device *banshee = nullptr;   // (d, when it is one)
};

voodoo1_device::voodoo1_device(int fbmem_mb, int tmu0_mb, int tmu1_mb, uint32_t clock, voodoo_chip chip)
	: m(std::make_unique<impl>())
{
	if (chip == voodoo_chip::Voodoo3)
	{
		auto v3 = std::make_unique<mvd::voodoo_3_device>(impl::m_config, "voodoo", nullptr, clock);
		m->banshee = v3.get();
		m->d = std::move(v3);
	}
	else
		m->d = std::make_unique<mvd::voodoo_1_device>(impl::m_config, "voodoo", nullptr, clock);
	m->d->set_fbmem(fbmem_mb);
	m->d->set_tmumem(tmu0_mb, tmu1_mb);
}

voodoo1_device::~voodoo1_device() = default;

void voodoo1_device::set_scheduler(msched::scheduler *sched, msched::exec_device *cpu)
{
	m->d->machine().sched = sched;
	m->d->machine().cpu = cpu;
}

void voodoo1_device::set_status_cycles(uint32_t cycles) { m->d->set_status_cycles(cycles); }
void voodoo1_device::set_vretrace_cycles(uint32_t cycles) { m->d->set_vretrace_cycles(cycles); }
void voodoo1_device::set_mame_palette(bool on) { mvd::voodoo::tmu_state::s_mame_palette = on; }
void voodoo1_device::set_pixel_time(uint32_t num, uint32_t den) { m->d->set_pixel_time(num, den); }
void voodoo1_device::set_work_time(uint32_t num, uint32_t den) { m->d->set_work_time(num, den); }

void voodoo1_device::set_screen_defaults(int width, int height, uint32_t refresh_hz)
{
	m_scr_w = width;
	m_scr_h = height;
	m_scr_hz = refresh_hz;
}

void voodoo1_device::device_start()
{
	auto &machine = m->d->machine();
	machine.log = [this](const char *text) { if (log_cb) log_cb(text); };

	// the hooks: forwarders, so the owner's functions can change later
	m->d->vblank_callback().set([this](int state) { if (vblank_cb) vblank_cb(state); });
	m->d->pciint_callback().set([this](int state) { if (pciint_cb) pciint_cb(state); });
	if (stall_cb)
		m->d->stall_callback().set([this](int state) { if (stall_cb) stall_cb(state); });

	// the screen first (MAME: SCREEN with set_refresh_hz / set_size / set_visarea), then the device
	auto &screen = m->d->screen();
	screen.configure_cb = [this]() { if (screen_changed_cb) screen_changed_cb(); };
	screen.frame_cb = [this]() { if (frame_cb) frame_cb(); };
	screen.update_fn = [this](mvd::bitmap_rgb32 &bitmap, const mvd::rectangle &cliprect) -> uint32_t
	{
		// voodoo_pci_device::screen_update
		return m->d->update(bitmap, cliprect) ? 0 : mvd::UPDATE_HAS_NOT_CHANGED;
	};
	screen.start(m_scr_w, m_scr_h, mvd::rectangle(0, m_scr_w - 1, 0, m_scr_h - 1), msched::attotime(0, msched::HZ_TO_ATTOSECONDS(m_scr_hz)));

	m->d->device_start();
}

void voodoo1_device::device_reset() { m->d->device_reset(); }

uint32_t voodoo1_device::read(uint32_t offset, uint32_t mem_mask) { return m->d->read(offset, mem_mask); }
void voodoo1_device::write(uint32_t offset, uint32_t data, uint32_t mem_mask) { m->d->write(offset, data, mem_mask); }
void voodoo1_device::set_init_enable(uint32_t value) { m->d->set_init_enable(value); }
uint32_t voodoo1_device::read_lfb(uint32_t offset, uint32_t mem_mask) { return m->banshee ? m->banshee->read_lfb(offset, mem_mask) : 0xffffffffu; }
void voodoo1_device::write_lfb(uint32_t offset, uint32_t data, uint32_t mem_mask) { if (m->banshee) m->banshee->write_lfb(offset, data, mem_mask); }
uint32_t voodoo1_device::read_io(uint32_t offset, uint32_t mem_mask) { return m->banshee ? m->banshee->read_io(offset, mem_mask) : 0xffffffffu; }
void voodoo1_device::write_io(uint32_t offset, uint32_t data, uint32_t mem_mask) { if (m->banshee) m->banshee->write_io(offset, data, mem_mask); }

bool voodoo1_device::screen_update(uint32_t *dst, int stride, int &w, int &h) const
{
	auto const &screen = m->d->screen();
	if (!screen.frame_valid())
		return false;
	auto const &frame = screen.frame();
	w = frame.width();
	h = frame.height();
	// (not while the GPU renderer draws the picture, set_software_raster: the size is all the caller takes then)
	for (int y = 0; y < h && screen.copy_frame; y++)
	{
		uint32_t const *src = &frame.pix(y);
		uint32_t *d = dst + size_t(y) * size_t(stride);
		for (int x = 0; x < w; x++)
			d[x] = src[x] & 0x00ffffff;
	}
	return true;
}

bool voodoo1_device::screen_update_now(uint32_t *dst, int stride, int &w, int &h)
{
	auto const &vis = m->d->screen().visible_area();
	mvd::bitmap_rgb32 bitmap;
	bitmap.allocate(vis.right() + 1, vis.bottom() + 1);
	m->d->update(bitmap, vis);
	w = vis.width();
	h = vis.height();
	for (int y = 0; y < h; y++)
	{
		uint32_t const *src = &bitmap.pix(vis.min_y + y, vis.min_x);
		uint32_t *d = dst + size_t(y) * size_t(stride);
		for (int x = 0; x < w; x++)
			d[x] = src[x] & 0x00ffffff;
	}
	return true;
}

bool voodoo1_device::frame_changed() const { return m->d->screen().frame_changed(); }

voodoo_screen_timing voodoo1_device::screen_timing() const
{
	auto const &screen = m->d->screen();
	auto const &vis = screen.visible_area();
	voodoo_screen_timing t;
	t.width = screen.width();
	t.height = screen.height();
	t.vis_min_x = vis.min_x;
	t.vis_max_x = vis.max_x;
	t.vis_min_y = vis.min_y;
	t.vis_max_y = vis.max_y;
	t.frame_period = screen.frame_period();
	t.refresh_hz = mvd::attotime_hz(t.frame_period);
	return t;
}

int voodoo1_device::vpos() const { return m->d->screen().vpos(); }
uint64_t voodoo1_device::frame_number() const { return m->d->screen().frame_number(); }

void voodoo1_device::set_draw_sink(voodoo_draw_sink *sink) { m->d->m_draw_sink = sink; }
void voodoo1_device::set_draw_mark(uint8_t mark) { m->d->m_sink_mark_in = (m->d->m_sink_mark_in & ~31) | (mark & 31); }
void voodoo1_device::set_draw_shift(float columns)
{
	if (columns != 0) { m->d->m_sink_shift = columns; m->d->m_sink_mark_in |= 0x20; }
	else m->d->m_sink_mark_in &= ~0x20;
}
void voodoo1_device::draw_state(voodoo_draw_state &state) { m->d->sink_state(state); }
void voodoo1_device::set_software_raster(bool on) { m->d->renderer().draw_pixels = on; m->d->screen().copy_frame = on; }

const uint8_t *voodoo1_device::fbram() const { return m->d->m_fbram; }
uint32_t voodoo1_device::fbram_size() const { return uint32_t(m->d->m_fbmem_in_mb) * 1024 * 1024; }
const uint8_t *voodoo1_device::tmuram(int tmu) const
{
	if (!mvd::BIT(uint32_t(m->d->m_chipmask), 1 + tmu))
		return nullptr;
	return m->d->m_fbram + (m->d->m_fbmem_in_mb + (tmu ? m->d->m_tmumem0_in_mb : 0)) * 1024 * 1024;
}
uint32_t voodoo1_device::tmuram_size(int tmu) const
{
	return uint32_t(tmu ? m->d->m_tmumem1_in_mb : m->d->m_tmumem0_in_mb) * 1024 * 1024;
}

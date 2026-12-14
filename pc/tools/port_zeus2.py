# Ports MAME's src/devices/video/zeus2.{h,cpp} into pc/src/video/zeus2.{h,cpp}: the device logic is kept word for word,
# the framework parts (device_t, timers, screen, poly_manager, save states, debug keys) are replaced.
import re, sys

mame, out = sys.argv[1], sys.argv[2]

def sub(s, old, new, count=1):
    # whitespace in the pattern matches any whitespace (MAME's files have blank lines and aligned columns)
    pat = r'\s+'.join(re.escape(t) for t in old.split())
    found = re.findall(pat, s)
    if len(found) != count:
        raise SystemExit(f"expected {count} of {old!r}, found {len(found)}")
    return re.sub(pat, lambda m: new, s)

# ---------------------------------------------------------------- header
h = open(f"{mame}/src/devices/video/zeus2.h", encoding="utf-8").read()
h = sub(h, '#include "cpu/tms320c3x/tms320c3x.h"\n#include "video/poly.h"\n\n#include "video/rgbutil.h"\n\n#include "endianness.h"\n',
        '#include "../cpu/tms320c3x/tms320c3x.h"\n#include "zeus2_compat.h"\n#include "zeus2_host.h"\n\n#include <functional>\n#include <memory>\n#include <string>\n')
h = h.replace('// license:BSD-3-Clause\n// copyright-holders:Aaron Giles\n',
              '// license:BSD-3-Clause\n// copyright-holders:Aaron Giles\n// Port of MAME\'s Zeus 2 video device for the PC port (see zeus2_compat.h, zeus2_host.h): the device logic as in\n// MAME, the framework around it replaced.\n', 1)
h = sub(h, 'class zeus2_renderer : public poly_manager<float, zeus2_poly_extra_data, 4>',
        'class zeus2_renderer : public zeus2c::poly_manager<zeus2_renderer, zeus2_poly_extra_data, 4>')
h = sub(h, 'class zeus2_device : public device_t, public device_video_interface\n{\npublic:\n\tzeus2_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);\n\n\tuint32_t screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);',
        'class zeus2_device : public zeus2_host\n{\npublic:\n\tzeus2_device();\n\n\t// the picture: rows [y0, y1] of what the CRTC shows, into dst (stride in pixels); false before the board is set up\n\tbool screen_update(uint32_t *dst, int stride, int y0, int y1, int x0, int x1);')
h = sub(h, '\tTIMER_CALLBACK_MEMBER(vsync_stop);\n\tTIMER_CALLBACK_MEMBER(vsync_start);\n\tauto vsync_callback() { return m_vsync.bind(); }\n\tauto irq_callback() { return m_irq.bind(); }\n\tdevcb_write_line   m_vsync;\n\tdevcb_write_line   m_irq;',
        '\tvoid vsync_stop(int32_t param = 0);\n\tvoid vsync_start(int32_t param = 0);\n\tstd::function<void(int)> m_vsync;\n\tstd::function<void(int)> m_irq;')
h = sub(h, 'protected:\n\t// device_t implementation\n\tvirtual void device_start() override ATTR_COLD;\n\tvirtual void device_reset() override ATTR_COLD;\n\tvirtual void device_stop() override ATTR_COLD;',
        'public:\n\tvoid device_start();\n\tvoid device_reset();\n\tvoid device_stop();')
h = sub(h, '\tTIMER_CALLBACK_MEMBER(int_timer_callback);\n\tattotime time_until_line(uint32_t line, const attotime &fallback) const;',
        '\tvoid int_timer_callback(int32_t param = 0);\n\tattotime time_until_line(uint32_t line, const attotime &fallback) const;')
h = sub(h, 'return util::little_endian_cast<T>(m_waveram.get()) + wrapped;', 'return reinterpret_cast<T *>(m_waveram.get()) + wrapped;')
h = sub(h, '// device type declaration\nDECLARE_DEVICE_TYPE(ZEUS2, zeus2_device)\n\n', '')
h = h.replace('\trectangle zeus_cliprect;', '\tzeus2c::rectangle zeus_cliprect;')
open(f"{out}/zeus2.h", "w", encoding="utf-8", newline="\n").write(h)

# ---------------------------------------------------------------- source
c = open(f"{mame}/src/devices/video/zeus2.cpp", encoding="utf-8").read()
c = sub(c, '#include "emu.h"\n#include "zeus2.h"\n\n#include "input.h" // for video debug keys\n#include "screen.h"\n\n#include <algorithm>\n',
        '#include "zeus2.h"\n\n#include <algorithm>\n#include <cstring>\n\nusing namespace zeus2c;\n')
c = c.replace('// license:BSD-3-Clause\n// copyright-holders:Aaron Giles\n',
              '// license:BSD-3-Clause\n// copyright-holders:Aaron Giles\n// Port of MAME\'s Zeus 2 video device (src/devices/video/zeus2.cpp) for the PC port: see zeus2.h.\n', 1)
c = sub(c, 'zeus2_renderer::zeus2_renderer(zeus2_device *state)\n\t: poly_manager<float, zeus2_poly_extra_data, 4>(state->machine())\n\t, m_state(state)',
        'zeus2_renderer::zeus2_renderer(zeus2_device *state)\n\t: m_state(state)')
c = sub(c, 'DEFINE_DEVICE_TYPE(ZEUS2, zeus2_device, "zeus2", "Midway Zeus2")\n\nzeus2_device::zeus2_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)\n\t: device_t(mconfig, ZEUS2, tag, owner, clock)\n\t, device_video_interface(mconfig, *this)\n\t, m_vsync(*this), m_irq(*this), m_atlantis(0)\n{\n}',
        'zeus2_device::zeus2_device()\n\t: m_vsync([](int) {}), m_irq([](int) {}), m_atlantis(0)\n{\n}')
c = sub(c, 'TIMER_CALLBACK_MEMBER(zeus2_device::vsync_stop)', 'void zeus2_device::vsync_stop(int32_t)')
c = sub(c, 'TIMER_CALLBACK_MEMBER(zeus2_device::vsync_start)', 'void zeus2_device::vsync_start(int32_t)')
c = sub(c, 'TIMER_CALLBACK_MEMBER(zeus2_device::int_timer_callback)', 'void zeus2_device::int_timer_callback(int32_t)')
c = sub(c, '\tint_timer = timer_alloc(FUNC(zeus2_device::int_timer_callback), this);\n\tvsync_start_timer = timer_alloc(FUNC(zeus2_device::vsync_start), this);\n\tvsync_stop_timer = timer_alloc(FUNC(zeus2_device::vsync_stop), this);',
        'int_timer = timer_alloc([this](int32_t p) { int_timer_callback(p); });\n\tvsync_start_timer = timer_alloc([this](int32_t p) { vsync_start(p); });\n\tvsync_stop_timer = timer_alloc([this](int32_t p) { vsync_stop(p); });')
# save states: dropped (the port has none)
c = re.sub(r'\n\t(?://\s*)?save_(?:item|pointer)\(NAME\([^\n]*\);', '', c)
# the screen update: the normal path only (the waveram viewer needs MAME's input and popmessage)
start = c.index('uint32_t zeus2_device::screen_update(')
end = c.index('/*************************************\n *\n *  Core read handler')
c = c[:start] + '''bool zeus2_device::screen_update(uint32_t *dst, int stride, int y0, int y1, int x0, int x1)
{
	// Wait until configuration is completed before transfering anything
	if (!(m_zeusbase[0x10] & 0x20))
		return false;

	/* normal update case */
	for (int y = y0; y <= y1; y++)
	{
		uint32_t *colorptr = &m_frameColor[frame_addr_from_xy(0, y, false)];
		std::copy(colorptr + x0, colorptr + x1 + 1, dst + size_t(y) * size_t(stride) + x0);
	}
	return true;
}



''' + c[end:]
c = sub(c, 'const XTAL dotclk = ZEUS2_VIDEO_CLOCK * 3 / 2 / (((m_zeusbase[0x31] >> 16) & 0xff) + 1) * (m_yScale ? 4 : 1);\n\t\t\tscreen().configure(htotal, vtotal, visarea, attotime::from_ticks(htotal * vtotal, dotclk));',
        'const XTAL dotclk = ZEUS2_VIDEO_CLOCK * 3 / 2 / (((m_zeusbase[0x31] >> 16) & 0xff) + 1) * (m_yScale ? 4 : 1);\n\t\t\tscreen().configure(htotal, vtotal, visarea, xtal_ticks(htotal * vtotal, dotclk));')
c = sub(c, '\t\tlog_fifo = machine().input().code_pressed(KEYCODE_L) | ALWAYS_LOG_FIFO;', '\t\tlog_fifo = ALWAYS_LOG_FIFO;')
c = c.replace('machine().describe_context()', 'describe_context()')
c = c.replace('osd_printf_info(', 'logerror(')
c = c.replace('\t\t\t\tprintf("Unknown command %08X\\n", data[0]);', '\t\t\t\tlogerror("Unknown command %08X\\n", data[0]);')
c = c.replace('rectangle visarea(0, hor - 1, 0, ver - 1);', 'zeus2c::rectangle visarea(0, hor - 1, 0, ver - 1);')
open(f"{out}/zeus2.cpp", "w", encoding="utf-8", newline="\n").write(c)
print("ported")

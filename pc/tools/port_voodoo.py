# Ports MAME's 3dfx Voodoo 1 device into pc/src/video/voodoo/:
#   src/devices/video/voodoo.{h,cpp}, voodoo_regs.h, voodoo_render.{h,cpp}  ->  the same names
#   src/emu/video/rgbutil.{h,cpp}                                           ->  rgbutil.{h,cpp}
# The device logic is kept word for word; the framework (device_t, screen, timers, poly_manager, delegates, save states)
# comes from voodoo_compat.h, written by hand, so the edits here stay few: includes, the namespace mvd around everything,
# the address map and the device enumeration dropped, attotime's as_string/as_hz, and the calls of the optional draw sink
# (voodoo_sink.h). Voodoo 2 and Banshee (voodoo_2.*, voodoo_banshee.*) are not ported.
# usage: python port_voodoo.py F:/mame pc/src/video/voodoo
import re, sys

mame, out = sys.argv[1], sys.argv[2]

def sub(s, old, new, count=1):
    # whitespace in the pattern matches any whitespace (MAME's files have blank lines and aligned columns)
    pat = r'\s+'.join(re.escape(t) for t in old.split())
    found = re.findall(pat, s)
    if len(found) != count:
        raise SystemExit(f"expected {count} of {old!r}, found {len(found)}")
    return re.sub(pat, lambda m: new, s)

def cut(s, start, end):
    # remove from the text start up to (not including) the text end
    a = s.index(start)
    b = s.index(end, a)
    return s[:a] + s[b:]

def note(s, what):
    return s.replace('// license:BSD-3-Clause\n', f'// license:BSD-3-Clause\n// Port of MAME\'s {what} for the PC port (see voodoo_compat.h): the device logic as in MAME, the framework replaced.\n', 1)

def read(path):
    return open(f"{mame}/{path}", encoding="utf-8").read()

def write(name, text):
    open(f"{out}/{name}", "w", encoding="utf-8", newline="\n").write(text)

# ---------------------------------------------------------------- rgbutil
h = read("src/emu/video/rgbutil.h")
h = note(h, "src/emu/video/rgbutil.h")
h = sub(h, '#include <algorithm>\n', '#include <algorithm>\n\n#include "voodoo_compat.h"\n\nnamespace mvd {\n')
h = sub(h, '#endif // MAME_EMU_VIDEO_RGBUTIL_H', '} // namespace mvd\n\n#endif // MAME_EMU_VIDEO_RGBUTIL_H')
write("rgbutil.h", h)

c = read("src/emu/video/rgbutil.cpp")
c = note(c, "src/emu/video/rgbutil.cpp")
c = sub(c, '#include "emu.h"\n#include "rgbutil.h"\n', '#include "rgbutil.h"\n\n#include <emmintrin.h>\n\nnamespace mvd {\n')
c = c.rstrip('\n') + '\n\n} // namespace mvd\n'
write("rgbutil.cpp", c)

# ---------------------------------------------------------------- voodoo_regs.h (unchanged but for the note)
r = read("src/devices/video/voodoo_regs.h")
write("voodoo_regs.h", note(r, "src/devices/video/voodoo_regs.h"))

# ---------------------------------------------------------------- voodoo_render.h
rh = read("src/devices/video/voodoo_render.h")
rh = note(rh, "src/devices/video/voodoo_render.h")
rh = sub(rh, '#include "video/poly.h"\n#include "video/rgbutil.h"\n', '')
# what the draw sink's GPU renderer reads (voodoo_gpu.cpp): the decoded texture state, the fog table, the bilinear mask
rh = sub(rh, '\t// return a write pointer based on the LOD, s/t coordinates, and format',
         '\t// the decoded state, for the draw sink (voodoo1.cpp, voodoo_sink.h)\n'
         '\trgb_t const *sink_lookup() const { return m_lookup; }\n'
         '\tu32 const *sink_lodoffset() const { return m_lodoffset; }\n'
         '\tu32 sink_mask() const { return m_mask; }\n'
         '\tvoid sink_lod(s16 &lodmin, s16 &lodmax, s16 &lodbias, u16 &lodmask, u8 &wmask, u8 &hmask) const { lodmin = m_lodmin; lodmax = m_lodmax; lodbias = m_lodbias; lodmask = m_lodmask; wmask = m_wmask; hmask = m_hmask; }\n'
         '\tvoid sink_detail(u8 &scale, s32 &max, s32 &bias) const { scale = m_detailscale; max = m_detailmax; bias = m_detailbias; }\n\n'
         '\t// return a write pointer based on the LOD, s/t coordinates, and format')
rh = sub(rh, '\tu16 tmu_config() const { return m_tmu_config; }\n',
         '\tu16 tmu_config() const { return m_tmu_config; }\n'
         '\tu8 const *fogblend() const { return m_fogblend; }\n'
         '\tu8 const *fogdelta() const { return m_fogdelta; }\n'
         '\tu8 fogdelta_mask() const { return m_fogdelta_mask; }\n'
         '\tu8 bilinear_mask() const { return m_bilinear_mask; }\n')
write("voodoo_render.h", rh)

# ---------------------------------------------------------------- voodoo_render.cpp
rc = read("src/devices/video/voodoo_render.cpp")
rc = note(rc, "src/devices/video/voodoo_render.cpp")
rc = sub(rc, '#include "emu.h"\n#include "voodoo.h"\n\n#include "endianness.h"\n\n#include <bit>\n\n\nnamespace voodoo {',
         '#include "voodoo.h"\n\n#include <bit>\n\nnamespace mvd {\n\nnamespace voodoo {')
rc = rc.rstrip('\n') + '\n\n} // namespace mvd\n'
write("voodoo_render.cpp", rc)

# ---------------------------------------------------------------- voodoo.h
h = read("src/devices/video/voodoo.h")
h = note(h, "src/devices/video/voodoo.h")
h = sub(h, '#include "screen.h"\n',
        '#include "voodoo_compat.h"\n#include "rgbutil.h"\n#include "voodoo_sink.h"\n\nnamespace mvd {\n')
h = sub(h, '\t// address map and read/write helpers\n\tvirtual void core_map(address_map &map) = 0;\n',
        '\t// read/write helpers\n')
h = sub(h, '\t// address map and read/write helpers\n\tvirtual void core_map(address_map &map) override ATTR_COLD;\n',
        '\t// read/write helpers\n')
# the draw sink: a pointer, and the calls that fill its plain structures (written in voodoo1.cpp)
h = sub(h, '\t// register table\n\tstatic voodoo::static_register_table_entry<voodoo_1_device> const s_register_table[256];',
        '\t// optional observer of what is drawn (voodoo_sink.h); nullptr: none\n'
        '\t::voodoo_draw_sink *m_draw_sink = nullptr;\n'
        '\tvoid sink_state(::voodoo_draw_state &state);\n'
        '\tvoid sink_triangle(voodoo::poly_data const &poly, voodoo::voodoo_renderer::vertex_t const *vert);\n'
        '\tvoid sink_fastfill(voodoo::poly_data const &poly);\n'
        '\tvoid sink_lfb_write(offs_t offset, u32 data, u32 mem_mask);\n'
        '\tvoid sink_texture_write(offs_t offset, u32 data);\n'
        '\tvoid sink_texture_dest(int tmu, u8 const *dest, u32 bytes);\n'
        '\tvoid sink_fb_written(u32 byte_offset, u32 bytes);\n'
        '\tvoid sink_swap();\n\n'
        '\t// register table\n\tstatic voodoo::static_register_table_entry<voodoo_1_device> const s_register_table[256];')
h = sub(h, '#endif // MAME_VIDEO_VOODOO_H', '} // namespace mvd\n\n#endif // MAME_VIDEO_VOODOO_H')
write("voodoo.h", h)

# ---------------------------------------------------------------- voodoo.cpp
c = read("src/devices/video/voodoo.cpp")
c = note(c, "src/devices/video/voodoo.cpp")
c = sub(c, '#include "emu.h"\n#include "voodoo.h"\n\n#include "input.h" // for video debug keys\n\n#include "endianness.h"\n\nusing namespace voodoo;',
        '#include "voodoo.h"\n\nnamespace mvd {\n\nusing namespace voodoo;')
c = c.rstrip('\n') + '\n\n} // namespace mvd\n'
# no address map: read()/write() are the way in
c = cut(c, '//-------------------------------------------------\n//  core_map - device map', '//-------------------------------------------------\n//  read - generic read handler')
# one Voodoo per machine: index 0 for the stall trigger
c = sub(c, 'for (device_t &scan : device_enumerator(machine().root_device()))\n\t\tif (scan.type() == this->type())\n\t\t{\n\t\t\tif (&scan == this)\n\t\t\t\tbreak;\n\t\t\tindex++;\n\t\t}\n', '')
# attotime's as_string / as_hz
c, n = re.subn(r'([A-Za-z_]\w*(?:\(\))?(?:\.[A-Za-z_]\w*\(\))*)\.as_string\((\d*)\)',
               lambda m: f'attotime_string({m.group(1)}{", " + m.group(2) if m.group(2) else ""})', c)
if n != 8:
    raise SystemExit(f"expected 8 as_string, found {n}")
c, n = re.subn(r'(\w+)\.as_hz\(\)', r'attotime_hz(\1)', c)
if n != 3:
    raise SystemExit(f"expected 3 as_hz, found {n}")
# the draw sink
c = sub(c, '\t// enqueue a triangle\n\ts32 pixels = m_renderer->enqueue_triangle(poly, vert);',
        '\t// tell the draw sink\n\tif (m_draw_sink)\n\t\tsink_triangle(poly, vert);\n\n\t// enqueue a triangle\n\ts32 pixels = m_renderer->enqueue_triangle(poly, vert);')
c = sub(c, '\t// 2 pixels per clock\n\treturn m_renderer->enqueue_fastfill(poly) / 2;',
        '\t// tell the draw sink\n\tif (m_draw_sink)\n\t\tsink_fastfill(poly);\n\n\t// 2 pixels per clock\n\treturn m_renderer->enqueue_fastfill(poly) / 2;')
c = sub(c, 'm_stats.m_lfb_writes++;', 'm_stats.m_lfb_writes++;\n\tif (m_draw_sink)\n\t\tsink_lfb_write(offset, data, mem_mask);')
c = sub(c, '\tu8 *dest = texture.write_ptr(lod, ts, tt, bytes_per_texel);\n',
        '\tu8 *dest = texture.write_ptr(lod, ts, tt, bytes_per_texel);\n\tif (m_draw_sink)\n\t\tsink_texture_dest(tmunum, dest, 4);\n')
c = sub(c, 'm_stats.m_tex_writes++;', 'm_stats.m_tex_writes++;\n\tif (m_draw_sink)\n\t\tsink_texture_write(offset, data);')
c = sub(c, '\t// rotate the buffers; implementation differs between models\n\trotate_buffers();',
        '\t// rotate the buffers; implementation differs between models\n\trotate_buffers();\n\tif (m_draw_sink)\n\t\tsink_swap();')
write("voodoo.cpp", c)
print("ported")

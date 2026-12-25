# Ports MAME's 3dfx Voodoo 2 and Voodoo Banshee / Voodoo 3 devices into pc/src/video/voodoo/, on top of what
# port_voodoo.py made (voodoo.{h,cpp}, voodoo_render.*, voodoo_regs.h, rgbutil.*: not written again here - those files
# carry later changes by hand):
#   src/devices/video/voodoo_2.{h,cpp}, voodoo_banshee.{h,cpp}  ->  the same names
# The device logic is kept word for word; the framework comes from voodoo_compat.h. The edits: includes, the namespace
# mvd around everything, the address maps dropped (read / write, read_lfb / write_lfb, read_io / write_io are the way
# in), attotime's as_string, and the calls of the optional draw sink (voodoo_sink.h) where the Banshee draws by itself.
# usage: python port_voodoo3.py F:/mame pc/src/video/voodoo
import re, sys

mame, out = sys.argv[1], sys.argv[2]

def sub(s, old, new, count=1):
    pat = r'\s+'.join(re.escape(t) for t in old.split())
    found = re.findall(pat, s)
    if len(found) != count:
        raise SystemExit(f"expected {count} of {old!r}, found {len(found)}")
    return re.sub(pat, lambda m: new, s)

def cut(s, start, end):
    a = s.index(start)
    b = s.index(end, a)
    return s[:a] + s[b:]

def note(s, what):
    return s.replace('// license:BSD-3-Clause\n', f'// license:BSD-3-Clause\n// Port of MAME\'s {what} for the PC port (see voodoo_compat.h): the device logic as in MAME, the framework replaced.\n', 1)

def read(path):
    return open(f"{mame}/{path}", encoding="utf-8").read()

def write(name, text):
    open(f"{out}/{name}", "w", encoding="utf-8", newline="\n").write(text)

def as_string(c, count):
    c, n = re.subn(r'([A-Za-z_]\w*(?:\(\))?(?:\.[A-Za-z_]\w*\(\))*)\.as_string\((\d*)\)',
                   lambda m: f'attotime_string({m.group(1)}{", " + m.group(2) if m.group(2) else ""})', c)
    if n != count:
        raise SystemExit(f"expected {count} as_string, found {n}")
    return c

# ---------------------------------------------------------------- voodoo_2.h
h = read("src/devices/video/voodoo_2.h")
h = note(h, "src/devices/video/voodoo_2.h")
h = sub(h, '#include "voodoo.h"\n', '#include "voodoo.h"\n\nnamespace mvd {\n')
h = sub(h, '\tvirtual void core_map(address_map &map) override ATTR_COLD;\n', '')
h = sub(h, '#endif // MAME_VIDEO_VOODOO_2_H', '} // namespace mvd\n\n#endif // MAME_VIDEO_VOODOO_2_H')
write("voodoo_2.h", h)

# ---------------------------------------------------------------- voodoo_2.cpp
c = read("src/devices/video/voodoo_2.cpp")
c = note(c, "src/devices/video/voodoo_2.cpp")
c = sub(c, '#include "emu.h"\n#include "voodoo_2.h"\n', '#include "voodoo_2.h"\n')
c = sub(c, 'using namespace voodoo;', 'namespace mvd {\n\nusing namespace voodoo;')
c = c.rstrip('\n') + '\n\n} // namespace mvd\n'
c = cut(c, '//-------------------------------------------------\n//  core_map - device map', '//-------------------------------------------------\n//  read - generic read handler')
c = as_string(c, 4)
c = sub(c, 'm_device.attotime_string(m_operation_end, 18)', 'attotime_string(m_device.m_operation_end, 18)')
# the draw sink (voodoo1.cpp, sink_fb_written): the command FIFO's downloads into the frame buffer's memory (the Banshee's textures)
c = sub(c, '\t\t\t\tm_ram[target++ & m_mask] = little_endianize_int32(read_next());',
        '{\n\t\t\t\t\tif (m_device.m_draw_sink)\n\t\t\t\t\t\tm_device.sink_fb_written((target & m_mask) * 4, 4);\n\t\t\t\t\tm_ram[target++ & m_mask] = little_endianize_int32(read_next());\n\t\t\t\t}')
write("voodoo_2.cpp", c)

# ---------------------------------------------------------------- voodoo_banshee.h
h = read("src/devices/video/voodoo_banshee.h")
h = note(h, "src/devices/video/voodoo_banshee.h")
h = sub(h, '#include "voodoo_2.h"\n', '#include "voodoo_2.h"\n\nnamespace mvd {\n')
h = sub(h, '\t// core address map and read/write helpers\n\tvirtual void core_map(address_map &map) override ATTR_COLD;\n', '\t// core read/write helpers\n')
h = sub(h, '\t// LFB address map and read/write helpers\n\tvirtual void lfb_map(address_map &map) ATTR_COLD;\n', '\t// LFB read/write helpers\n')
h = sub(h, '\t// I/O address map and read/write helpers\n\tvirtual void io_map(address_map &map) ATTR_COLD;\n', '\t// I/O read/write helpers\n')
# the draw sink (voodoo3.cpp): the 2D blitter's rectangles, direct writes into the frame buffer memory
h = sub(h, '\t// internal state\n\tu32 m_lfb_base;',
        '\t// the draw sink\'s part of the Banshee (voodoo3.cpp)\n'
        '\tfriend struct ::voodoo3_access;\n\n'
        '\t// internal state\n\tu32 m_lfb_base;')
h = sub(h, '#endif // MAME_VIDEO_VOODOO_BANSHEE_H', '} // namespace mvd\n\n#endif // MAME_VIDEO_VOODOO_BANSHEE_H')
h = sub(h, 'namespace mvd {\n', 'struct voodoo3_access;\n\nnamespace mvd {\n')
write("voodoo_banshee.h", h)

# ---------------------------------------------------------------- voodoo_banshee.cpp
c = read("src/devices/video/voodoo_banshee.cpp")
c = note(c, "src/devices/video/voodoo_banshee.cpp")
c = sub(c, '#include "emu.h"\n#include "voodoo_banshee.h"\n\n#include "endianness.h"\n\nusing namespace voodoo;',
        '#include "voodoo_banshee.h"\n\nnamespace mvd {\n\nusing namespace voodoo;')
c = c.rstrip('\n') + '\n\n} // namespace mvd\n'
c = cut(c, '//-------------------------------------------------\n//  core_map - device map', '//-------------------------------------------------\n//  read - generic read handler')
c = cut(c, '//-------------------------------------------------\n//  lfb_map - device map', '//-------------------------------------------------\n//  read_lfb - generic LFB')
c = cut(c, '//-------------------------------------------------\n//  io_map - device map', '//-------------------------------------------------\n//  update - video update')
# the draw sink (voodoo1.cpp, sink_fb_written): what the CPU and the 2D blitter write into the frame buffer's memory -
# textures, and pixels of the colour buffers
c = sub(c, 'COMBINE_DATA((u32 *)&m_fbram[addr]);', 'if (m_draw_sink)\n\t\t\tsink_fb_written(addr, 4);\n\t\tCOMBINE_DATA((u32 *)&m_fbram[addr]);')
c = sub(c, 'u8 *dest = texture.write_ptr(0, offset * 4, 0, 1);', 'u8 *dest = texture.write_ptr(0, offset * 4, 0, 1);\n\tif (m_draw_sink)\n\t\tsink_fb_written(u32(dest - m_fbram), 4);')
c = sub(c, '// write to the RGB buffer\n\tif (ACCESSING_BITS_0_15 && dest < end)',
        '// write to the RGB buffer\n\tif (m_draw_sink && dest < end)\n\t\tsink_fb_written(u32((u8 *)dest - m_fbram), 4);\n\tif (ACCESSING_BITS_0_15 && dest < end)')
c = sub(c, 'm_renderer->wait("execute_blit(3)");', 'm_renderer->wait("execute_blit(3)");\n\t\t\tif (m_draw_sink)\n\t\t\t\tsink_fb_written(addr, 4);')
c = sub(c, 'u8 const *const s = &m_fbram[srcrow];', 'if (m_draw_sink)\n\t\t\tsink_fb_written(u32(dstrow), u32(span));\n\t\tu8 const *const s = &m_fbram[srcrow];')
c = as_string(c, 2)
write("voodoo_banshee.cpp", c)
print("ported")

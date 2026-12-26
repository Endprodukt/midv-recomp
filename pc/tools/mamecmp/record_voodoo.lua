-- MAME side of the picture comparison for the boards with a Voodoo (California Speed, the San Francisco Rush games;
-- README.md beside this file): every write of the game's program to the graphics chip goes into a file, with its time, and
-- a number of MAME's picture of every frame (FNV-1a over its pixels). voodoo_replay feeds the same writes to this
-- project's chip, with no CPU running; the pictures must be equal.
--   M_OUT    the recording                    M_TO   the last frame
--   M_IN     inputs (optional), a line each: <frame> <port> <mask hex> 0|1  or  <frame> ANALOG<n> <value>
--   M_AN     how the analog ports are called (":AN" on Seattle, ":AN." on Vegas)
--   M_SHOTS  frames to save as pictures, separated by commas
-- A record is three little-endian words: what (bits 28-31) with the dword offset, the time since the record before in
-- 0.1 ns, the data. 0 memory, 1 the Voodoo 3's frame buffer, 2 its I/O, 3 the VGA ports, 4 initEnable, 5 the byte mask of
-- the next write (only where not all of it), 6 a frame ends: two records, the high and the low half of the number.
local to = tonumber(os.getenv("M_TO") or "3000")
local vegas = manager.machine.devices[":timekeeper"] ~= nil
local host = manager.machine.devices[":pci:00.0"]
local s = manager.machine.screens[":screen"]
local P = manager.machine.ioport.ports
local pre = os.getenv("M_AN") or (vegas and ":AN." or ":AN")
local ev = {}
if os.getenv("M_IN") then for l in io.lines(os.getenv("M_IN")) do
  local fr, port, a, b = l:match("^(%d+)%s+(%S+)%s+(%S+)%s*(%S*)")
  if fr then fr = tonumber(fr); ev[fr] = ev[fr] or {}
    local n = port:match("^ANALOG(%d)")
    if n then local fl; for _, x in pairs(P[pre .. n].fields) do fl = x end; table.insert(ev[fr], {fl, tonumber(a)})
    else local m = tonumber(a, 16); for _, x in pairs(P[":" .. port].fields) do if x.mask == m then table.insert(ev[fr], {x, tonumber(b)}) end end end
  end end end
local out = assert(io.open(os.getenv("M_OUT") or "voodoo.rec", "wb"))
local buf, n, pack, mach, floor = {}, 0, string.pack, manager.machine, math.floor
local last = 0
local function put(what, off, d)
  local t = floor(mach.time:as_double() * 1e10)
  local dt = t - last
  last = t
  n = n + 1; buf[n] = pack("<I4I4I4", what << 28 | off, dt, d & 0xffffffff)
  if n >= 8192 then out:write(table.concat(buf, "", 1, n)); n = 0 end
end
local function write(what, off, d, m)
  if m ~= 0xffffffff then put(5, 0, m) end
  put(what, off >> 2, d)
end
-- where the chip's regions are (its PCI configuration)
local devfn = vegas and 0x18 or 0x40
local size = vegas and {0x2000000, 0x2000000, 0x100} or {0x1000000}
local bar = {}
local keep_taps
rec_taps = {}   -- (global: a tap ends when its handle is collected)
rec_taps[1] = host.spaces["configuration_space"]:install_write_tap(0, 0xfffff, "rec", function(a, d, m)
  keep_taps()
  -- (and as soon as the change is made: Rush 2049 1.04 writes to the chip's I/O region right after the last one)
  if vegas then coroutine.wrap(function() emu.wait(0); keep_taps() end)() end
  if a >> 12 ~= devfn then return end
  local r = a & 0xfff
  if r == 0x40 then put(4, 0, d) end
  local i = (r - 0x10) // 4 + 1
  if r >= 0x10 and size[i] and d < 0xfffffff0 then bar[i] = d & ~(size[i] - 1) end
end)
rec_taps[2] = host.spaces["memory_space"]:install_write_tap(0, 0xffffffff, "rec", function(a, d, m)
  for i = 1, 2 do local b = bar[i]; if b and b ~= 0 and a >= b and a < b + size[i] then write(i - 1, a - b, d, m); return end end
end)
if vegas then rec_taps[3] = host.spaces["io_space"]:install_write_tap(0, 0xffffffff, "rec", function(a, d, m)
  if a >= 0x3b0 and a < 0x3e0 then write(3, a - 0x3b0, d, m)
  elseif bar[3] and a >= bar[3] and a < bar[3] + 0x100 then write(2, a - bar[3], d, m) end
end) end
-- (MAME drops a tap when the PCI devices' regions are mapped anew: back in place before every change of the configuration
-- and once a frame. Not from a change notifier: the Seattle board's MAME crashes then)
keep_taps = function() rec_taps[2]:reinstall(); if rec_taps[3] then rec_taps[3]:reinstall() end end
local fmt = "<" .. string.rep("I4", 64)
local lp, lh
local function hash(p)
  if p == lp then return lh end
  local h = 1469598103934665603
  for i = 1, #p - 255, 256 do
    local t = {string.unpack(fmt, p, i)}
    for k = 1, 64 do h = (h ~ (t[k] & 0xffffff)) * 1099511628211 end
  end
  lp, lh = p, h
  return h
end
local shots = {}; for x in (os.getenv("M_SHOTS") or ""):gmatch("%d+") do shots[tonumber(x)] = true end
local f = 0
if ev[0] then for _, e in ipairs(ev[0]) do e[1]:set_value(e[2]) end end
emu.register_frame_done(function()
  keep_taps()
  local h = hash(s:pixels())
  put(6, 0, h >> 32); put(6, 0, h)
  if shots[f] then s:snapshot(string.format("m%06d.png", f)) end
  f = f + 1
  if ev[f] then for _, e in ipairs(ev[f]) do e[1]:set_value(e[2]) end end
  if f >= to then out:write(table.concat(buf, "", 1, n)); out:close(); mach:exit() end
end)

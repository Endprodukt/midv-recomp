-- MAME side of the picture comparison (README.md beside this file): every access the game's program makes to the video
-- hardware goes into a file, with the line it was made on, and MAME's picture of every frame from M_FROM on is saved.
-- cruisn_headless REPLAY=<file> feeds the same accesses to this project's video hardware; the pictures must be equal.
--   M_OUT   the recording          M_FROM / M_TO   frames with pictures / the last frame
--   M_PLAY  1: coin, start and full throttle like cruisn_headless --autoplay
--   M_POKE  "addr=word,..." (hex) written to RAM before every frame from M_POKEFROM to M_POKETO (track selection)
--   M_DSW   the DIP switches (hex), as this project's machine has them
local from = tonumber(os.getenv("M_FROM") or "0")
local to = tonumber(os.getenv("M_TO") or "3000")
local play = os.getenv("M_PLAY")
local s = manager.machine.screens[":screen"]
local P = manager.machine.ioport.ports
local coin, start = P[":IN0"].fields["Coin 1"], P[":IN0"].fields["1 Player Start"]
local accel
for name, fl in pairs(P[":ACCEL"].fields) do accel = fl end
local dsw = tonumber(os.getenv("M_DSW") or "", 16)
if dsw then for name, fl in pairs(P[":DSW"].fields) do if name ~= "Link Status" then fl.user_value = dsw & fl.mask end end end
local pokes = {}
for a, v in string.gmatch(os.getenv("M_POKE") or "", "(%x+)=(%x+)") do pokes[#pokes + 1] = {tonumber(a, 16), tonumber(v, 16)} end
local pokefrom = tonumber(os.getenv("M_POKEFROM") or "0")
local poketo = tonumber(os.getenv("M_POKETO") or "1000000000")
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local out = os.getenv("M_OUT") and assert(io.open(os.getenv("M_OUT"), "wb"))
local buf, n = {}, 0
local pack = string.pack
local function put(a, d, l)
  n = n + 1; buf[n] = pack("<I4I4I4", a, d & 0xffffffff, l)
  if n >= 4096 then out:write(table.concat(buf, "", 1, n)); n = 0 end
end
-- when in the frame an access is made: the time since the vertical blank began, in 1/65536 of a frame (this MAME's Lua
-- has no beam position; the replay makes the line of it)
local t0, period = 0.0, 1.0 / 57.0
local mtime = manager.machine
local function when()
  local x = math.floor((mtime.time:as_double() - t0) / period * 65536)
  return x < 0 and 0 or x > 65535 and 65535 or x
end
rec_taps = {}   -- (global: a tap ends when its handle is collected)
local taps = rec_taps
if out then
  -- the polygon queue; frame buffers, video registers, page control; palette; textures
  for _, r in ipairs({{0x600000, 0x600000}, {0x900000, 0x98ffff}, {0x9e0000, 0x9e7fff}, {0xa00000, 0xbfffff}}) do
    taps[#taps + 1] = mem:install_write_tap(r[1], r[2], "rec", function(a, d, m) put(a, d, when()) end)
  end
  -- reading 0x980083 starts a polygon
  taps[#taps + 1] = mem:install_read_tap(0x980082, 0x980083, "rec", function(a, d, m) put(a, 0, when() | 0x80000000) end)
end
local f = 0
local function hit(af, at) return af >= at and af < at + 6 end
emu.register_frame_done(function()
  local t = mtime.time:as_double()
  if t > t0 then period = t - t0 end
  t0 = t
  if out then put(0xffffffff, f, 0) end
  if f >= from and f < to then s:snapshot(string.format("f%06d.png", f)) end
  f = f + 1
  if play then
    local af = f - 1355
    coin:set_value((hit(af, 60) or hit(af, 80) or hit(af, 100)) and 1 or 0)
    start:set_value((hit(af, 140) or hit(af, 320) or hit(af, 500) or hit(af, 680) or hit(af, 860) or hit(af, 1040)) and 1 or 0)
    if af > 1300 then accel:set_value(255) end
  end
  if f >= pokefrom and f < poketo then for _, p in ipairs(pokes) do mem:write_u32(p[1], p[2]) end end
  if f >= to then
    if out then out:write(table.concat(buf, "", 1, n)); out:close() end
    manager.machine:exit()
  end
end)

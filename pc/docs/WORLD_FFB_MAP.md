# World FFB telemetry map

World's player car is embedded in its object rather than stored in USA's
`PLYCBLK` structure. `MidVUnit::read_telemetry` uses the player object pointer
for each ROM revision. All offsets below are in 32-bit C3x words relative to
that pointer. The USA offsets refer to `PLYCBLK` and are listed for comparison.

| Signal | USA offset | World offset / source | Evidence |
| --- | ---: | --- | --- |
| Suspension Y velocity and height, five points | `4,10,16,22,28` | `20,26,2C,32,38` (hex) | World physics loop at 2.4 PC `0x06D9-0x0703`; live road/shoulder runs |
| Road object pointer, five points | preceding +1 | `21,27,2D,33,39` (hex); object ID at pointer+`0xF` | Live ID `0x1300` road, `0x0310` shoulder |
| Airborne front/rear | `31,32` | low bits of `+0x3B`: front `0x6`, rear `0x18`; both bits in a pair indicate air | World physics loop `0x06D3-0x0757` sets/clears one bit per wheel |
| Wheel turn / traction | `33,34` | `0x3D,0x3E` | Controlled wheel positions and World input/physics code |
| Throttle / skid / speed / brake | `36,37,38,43` | `0x40,0x41,0x42,0x44` | Controlled pedals, steering and acceleration |
| Body heading / travel heading / rotation / over-rotation | `44-47` | `0x45-0x48` | Controlled steering, World orientation code |
| Spin / bump / gear / RPM | `49,51,56,57` | `0x4A,0x4C,0x51,0x52` | Hard steering; bump write at 2.4 PC `0x38A6`; shifting/acceleration |
| Lean / road friction / offroad friction / road-centre distance | `66-70` | `0x5A-0x5E` | Straight and shoulder runs, World physics code |
| Wreck | USA global `WRECKFLG` | World global found from tumble-start instruction signature | 2.4 disassembly `0x208E-0x2138` |
| Other-car collision | USA `PLYRSPIN` hook | World `PLYRSPIN` instruction signature, captures closing speed, turn, direction | Live 2.4 hit at frame 3792, speed 37.2 |
| Roadside-object collision | USA `COLSGCK` hook | World object collision dispatch signature after overlap/height checks | Live 2.4 object IDs `0x0620` at frames 3154, 3186, 3242, 3292 |
| Boundary collision | USA `SNDFX` wall sounds | The player's own call in the routine that pushes a car back from the guard rail (2.4 PC `0x1DDD`, scrape sounds `0x195/0x198/0x19B`) | Live: Hawaii, frames 3617-3625, car at +3329 from the centre, speed 281 -> 243. Found in 2.5-1.7, not in 1.3. (The first signature, 2.4 `0x1A58`, was the sound of the camera view buttons.) |

Corrections of 4 October 2026: `bump` is reported as 0 for World. `+0x4C` is not USA's bump strength but a flag
(closing speed above 20 when another car hits) that stays set; with it every loss of speed counted as a collision. Car
hits arrive through their own hook. The suspension fields are right as mapped, they are simply quiet: World's shoulders
are flat where USA's are bumpy. `TLOG=<every>` in the headless tool prints every value the force feedback reads and its
output, for both games; one steering script gives the same wheel angle (-0.0929 at wheel 176), slip, turn rate and
torque (about -0.25) in USA and World.

The three World collision hooks and the wreck address are found by instruction
patterns in all seven supported ROM variants (1.3, 1.7, 1.9, 2.0, 2.3, 2.4,
2.5). The USA hook and telemetry paths are unchanged. `WORLDHOOK_LOG=1` prints
resolved hook addresses and detected events in the headless runner.

Headless validation with World 2.4 and manual transmission: on the left
shoulder at wheel position 80, `onroad` changes from `0x300` to `0x310`,
surface vibration rises, and the centring torque is positive. On the road at
wheel position 176 the torque is negative. This verifies the torque direction
in software; the Fanatec hardware feel still requires an in-game test.

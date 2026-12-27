# Why not 60 pictures a second?

Cruis'n USA, World and Off Road Challenge compute a new picture only every second refresh in a race, about 29 a second. We tried
two ways to show more. Both are out of the launcher, the code is still there.

- **Pictures in between** (`--interpolate 1`): a second machine draws every object half a step back. Most of the picture runs
  smoothly, but the HUD, smoke and new objects do not, and small glitches stayed.
- **The game at double rate** (`--native-rate 1`, Cruis'n USA only): every picture is a real one, but about 30 places in the game
  count per picture instead of per time, so the handling changes.

Details and measurements: [GRAPHICS.md](GRAPHICS.md), [PERFORMANCE.md](PERFORMANCE.md).

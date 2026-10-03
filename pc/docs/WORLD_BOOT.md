# Cruis'n World boot experiment

This branch tests the MAME parent set `crusnwld` (v2.5) using the existing V-Unit CPU, video, DCS, and controller code. No World-specific rendering or gameplay patches are applied. ROMs are read from the user's zip; none are included in the project.

## Run

Build the Windows program with the normal CMake command, then start it from PowerShell:

```powershell
& pc/build/bin/Release/cruisn_usa.exe --rom 'D:/Mame/roms/crusnwld.zip' --version world-2.5 --backend cpu --play
```

Replace the ROM path as needed. The test uses `cruisn_world.nv` beside the executable, preserving the USA save. An existing `cruisn.ini` supplies the current keyboard, pad, and wheel bindings. The launcher still describes USA, so `--play` goes straight to World. The original 4:3 CPU renderer is selected for this test.

On a fresh World save, follow the on-screen calibration steps. **F2** is Test/Enter: centre the wheel and press F2; turn fully left and press F2; turn fully right and press F2; press the accelerator fully and press F2; then press the brake fully and press F2. The existing controls can be rebound in `cruisn.ini` or the USA launcher before the test.

## MAME differences used

- World loads four 1-MB program ROMs at `0x000000` and twelve 1-MB image ROMs in three 4-MB banks starting at `0x400000`. USA's image layout starts at `0x200000` and uses sixteen smaller ROMs.
- World moves the DCS reset to control bit 11, uses ADC data shifted by 16 bits, and adds a serial PIC2 at `0x991030`/`0x996000` plus the bit-data register at `0x9d0000`.
- The PIC2 command, serial, clock, and NVRAM exchange follows MAME's implementation. This test uses a stable synthetic cabinet serial. The PIC's separate NVRAM is currently recreated at each start.
- The USA-specific code patches, idle hooks, fast boot, and cadence hook are disabled for World. World CMOS does not use USA's calibration check.

Sources: [MAME V-Unit driver](https://github.com/mamedev/mame/blob/master/src/mame/williams/midvunit.cpp), [MAME Midway PIC2](https://github.com/mamedev/mame/blob/master/src/mame/williams/midwayic.cpp).

## Verified so far

With the local `crusnwld.zip`, the headless test completed the first-run calibration, accepted coins and Start, and reached car selection. The Windows program loaded the saved CMOS and rendered an attract-mode race through the CPU renderer. A short USA ROM smoke test still starts. Real wheel/pad input, race driving, and audio output in the Windows program still need hands-on checks.

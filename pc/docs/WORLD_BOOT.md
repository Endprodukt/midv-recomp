# Cruis'n World test branch

This branch runs Cruis'n World on the existing V-Unit, DCS, and controller implementation. The user's MAME ROM zips are read in place; no ROMs are included here.

## Run

On the launcher's Home page, USA and World have separate ROM paths and version selectors. Choose `World 2.4 (manual)`, point its **ROM zip** at `crusnwld.zip`, then press **Play World**. Choose OpenGL or Vulkan with the desired internal scale on the Video page. World currently uses the arcade 4:3 picture. The command-line equivalent is:

```powershell
& "pc/build/bin/Release/Cruis'n World.exe" --rom 'D:/Mame/roms/crusnwld.zip' --version world-2.4 --backend gl --scale 2 --play
```

Use `--backend vk` for Vulkan. Available versions are `world-2.5`, `world-2.4`, `world-2.3`, `world-2.0`, `world-1.9`, `world-1.7`, and `world-1.3`. A merged `crusnwld.zip` works for all of them. A split clone zip such as `crusnwld24.zip` also works when the parent `crusnwld.zip` is beside it.

Each USA and World revision has its own CMOS save in `nvram/` with wheel and pedal calibration already in place. Existing root-level saves are copied to the new per-version file when first used. The power-up sequence runs unthrottled behind the loading image until the first attract picture. `--no-fastboot` shows the normal arcade power-up sequence.

Existing controller bindings, including the four gear positions and force feedback, are used. Version 2.5's ROM is labelled automatic; 2.4 is the primary manual-shifter test version.

The pause action opens the settings pages over the game with OpenGL. Vulkan and the CPU renderer show the same pages in a borderless panel centred over the game.

## MAME differences used

- World loads four 1-MB program ROMs at `0x000000` and twelve 1-MB image ROMs in three 4-MB banks starting at `0x400000`. USA's image layout starts at `0x200000` and uses sixteen smaller ROMs.
- World moves the DCS reset to control bit 11, uses ADC data shifted by 16 bits, and adds a serial PIC2 at `0x991030`/`0x996000` plus the bit-data register at `0x9d0000`.
- The PIC2 command, serial, clock, and NVRAM exchange follows MAME's implementation. This test uses a stable synthetic cabinet serial. The PIC's separate NVRAM is recreated at each start.
- USA-specific code patches, idle hooks, and cadence timing remain disabled for World. World uses the existing OpenGL/Vulkan renderer without widescreen expansion.

Sources: [MAME V-Unit driver](https://github.com/mamedev/mame/blob/master/src/mame/williams/midvunit.cpp), [MAME Midway PIC2](https://github.com/mamedev/mame/blob/master/src/mame/williams/midwayic.cpp).

## Verification

The local merged ROM set booted every listed World revision from an embedded, pre-calibrated CMOS template into attract without calibration prompts. A split 2.4 clone with a neighboring parent ROM zip also reached attract. A fresh World 2.4 save and an older blank save both recovered to attract automatically. World 2.4 rendered attract screens in OpenGL and Vulkan at 2x internal scale, including a 3D race scene in Vulkan. A scripted 2.4 run selected Manual transmission and entered a race.

The World 2.4 service menu was used to verify the CMOS field addresses and checksum. A separate copy of the World executable started with an isolated INI, wrote its per-version NVRAM, and reopened with Free Play OFF, 90-second start time, 25-second checkpoint bonus, MPH, difficulty 5, steering sensitivity 4, and 10 credits in the original service menu. The custom-pricing submenu was used to verify the added coin-unit, credit, counter, fraction, and custom-pricing selection fields individually against their on-screen values. The World manual RPM overrun was reproduced in the CPU renderer. Scripted manual-shifter runs now show Neutral and gears 1, 2, 3, and 4 at the correct place while the long green bar stays hidden. World 2.4's native motor command runs in the selection menu; once the player's car is active, the same telemetry-driven synthesis path as USA takes over. Headless traces confirmed this transition for 2.4, 2.5, and 1.3. Physical feel on the user's Fanatec wheel must be checked again. World telemetry currently covers speed and steering angles, so effects requiring collision, suspension, road-surface, or engine-state fields are not yet equivalent to USA.

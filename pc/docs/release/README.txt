Cruis'n USA and Cruis'n World for Windows
========================================

Windows version by Endprodukt, 2026. An emulator made for these two games: the original arcade
programs run on an emulation of their board; it is not a port of the games' code.  https://github.com/Endprodukt/cruisin-usa-pc

What you need
  * crusnusa.zip for USA and crusnwld.zip for World. ROM sets are NOT included. Choose each zip under Home in the launcher.
  * Windows 10 or 11, a graphics card with OpenGL 4.5 (or Vulkan 1.1).

Start
  Run Cruis'n Launcher.exe to choose USA or World. Cruis'n USA.exe and Cruis'n World.exe start their respective game directly.
  Settings are shared in cruisn.ini. Every USA and World ROM revision has its own calibrated CMOS save in nvram/.
  At first start the program can create a matching desktop shortcut if you ask for it.
  For the Launcher, "Show this launcher at startup" controls whether it opens the launcher before playing; hold Shift to reopen it.

Keys in the game (defaults)
  5 coin, 1 start, Left / Right steer, Left Ctrl accelerate, Left Alt brake, Z X C V gears (Up / Down with the sequential
  shifter), R radio, A S D views, F2 test menu, Esc quit.
  P pauses the game and opens the options over the picture: video, audio, controls, force feedback, DIP switches and
  outputs can be changed there and apply at once (a few video settings need a restart and say so). CONTINUE, P or Esc go
  back to the game; RETURN TO ATTRACT and EXIT GAME are there too. The pause button can be bound to a wheel or pad button
  (Controls). With the Vulkan or CPU renderer a small menu (continue, return to attract, exit game) is shown instead.
  The menu works without the mouse: arrow keys or any device's hat / d-pad move, Enter (pad: A) accepts, Esc or Backspace
  (pad: B) goes back, from the list of pages out of the menu; Tab jumps between the list of pages and the page. The Xbox
  pad's Home button opens the menu (Windows' Game Bar also listens to that button unless it is turned off in Windows).
  Pause, accept and back can be bound to other keys and buttons under Controls (group "Menu").
  The mouse pointer is hidden over the game (Video > "Hide the mouse pointer"); it is there while the options are open.
  F3 anti-aliasing, F4 shadow style, F5 / F6 internal resolution, F7 texture filter, F8 VSync, F9 smooth scaling.
  Wheels, pedals, shifters and pads are bound in the launcher under Controls.

Folders the program creates when asked to
  textures/usa/dump, textures/world/dump        the game's pictures, exported while playing (Video > Textures)
  textures/usa/replace, textures/world/replace  a texture pack (pack.ctp) that is drawn in their place
  No texture pack is included: a pack is made of the games' own pictures. How to build one from your export
  (upscale the PNGs, then tools/texpack/mkpack.py from the repository): pc/docs/TEXTURES.md on GitHub.

Credits and licences: see the launcher's About page and LICENSES.txt.

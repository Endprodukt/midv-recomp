MidV Recomp: Cruis'n USA, Cruis'n World, Off Road Challenge, War Gods and Cruis'n Exotica for Windows
=====================================================================================================

Windows version by Endprodukt, 2026. The original arcade programs are recompiled: the code of both processors of the
board, written as C++ from the ROMs and compiled, is in the modules folder (one file per version) and is loaded when a
game starts. The ROMs themselves - graphics, sound, data - are not part of this package, and it is not a port of the
games' source.  https://github.com/Endprodukt/midv-recomp

What you need
  * crusnusa.zip for USA, crusnwld.zip for World and offroadc.zip for Off Road Challenge. ROM sets are NOT included (MAME sets: merged, non-merged or split).
  * War Gods: wargods.zip and its hard disk image as MAME keeps it, in the folder "wargods" beside the zip
    (roms\wargods\wargods_11-07-1996.chd).
  * Cruis'n Exotica: crusnexo.zip (the 2.4 revision).
    Put them into the folder "roms" beside the programs, or choose the folder that holds them under Home in the
    launcher (one folder for all games; the launcher shows which sets it finds there).
  * Windows 10 or 11, a graphics card with OpenGL 4.5 (or Vulkan 1.1).
  * Keep the modules folder beside the programs: it holds the games' recompiled programs, and a game does not start
    without its version's module (nothing is translated on your PC). recomp.log beside the programs has a line for
    each start. War Gods is the exception: it loads more of its program from its disk while it runs, and what its
    module does not hold is translated.

Start
  Run MidV Recomp Launcher.exe to choose the game. Cruis'n USA.exe, Cruis'n World.exe, Off Road Challenge.exe, War Gods.exe and Cruis'n Exotica.exe start
  their game directly: they are small starters for MidV Recomp Launcher.exe, which holds everything - keep them beside it.
  Settings are shared in midvunit.ini (an older cruisn.ini is renamed to it at the first start). Cruis'n USA 4.5, Cruis'n World 2.4 / 2.5 (chosen in the launcher) and Off Road Challenge 1.63 each have their own calibrated CMOS save in nvram/.
  War Gods keeps its own save there too (nvram\wargods.nv: its adjustments, set in the game's menu with F2, and its records).
  Cruis'n Exotica keeps its save as a folder, nvram\cruisn_exotica_2_4 (the board's memories, as MAME keeps them).
  At first start the program can create a matching desktop shortcut if you ask for it.
  For the Launcher, "Show this launcher at startup" controls whether it opens the launcher before playing; hold Shift to reopen it.

Keys in the game (defaults)
  5 coin, 1 start, Left / Right steer, Left Ctrl accelerate, Left Alt brake, Z X C V gears (Up / Down with the sequential
  shifter), R radio, A S D views, F2 test menu, Esc quit.
  Pad (Xbox, or a PlayStation DualShock 4 / DualSense, read as an Xbox pad): left stick steers, RT / R2 gas, LT / L2
  brake, X A Y B (square cross triangle circle) gears 1-4, RB / LB shift up / down, Back coin, Start start, Home menu,
  d-pad up / right / down views 1-3, d-pad left radio.
  Cruis'n Exotica also has view 4 (F) and its keypad on the numeric keypad (+ is #, - is *), as in MAME. On its
  transmission screen steer to A (automatic) or M (manual, the gears with Z X C V or the shift buttons).
  War Gods (MAME's keys): 1 / 2 start player 1 / 2. Player 1: arrow keys; high punch Left Alt, low punch Z, high kick
  Left Ctrl, low kick Left Shift, block Space, 3D X, fatality C. Xbox pad: d-pad or left stick; X high punch, A low punch,
  Y high kick, B low kick, RB / RT block, LB / LT 3D, right stick button fatality, Home menu. Player 2: R F D G; high
  punch S, low punch E, high kick A, low kick W, block Q, 3D T, fatality Y.
  P pauses the game and opens the options over the picture: video, audio, controls, force feedback, DIP switches and
  outputs can be changed there and apply at once (a few video settings need a restart and say so). CONTINUE, P or Esc go
  back to the game; RETURN TO ATTRACT and EXIT GAME are there too. The pause button can be bound to a wheel or pad button
  (Controls). With the Vulkan or CPU renderer a small menu (continue, return to attract, exit game) is shown instead.
  The menu works without the mouse: arrow keys or any device's hat / d-pad move, Enter (pad: A) accepts, Esc or Backspace
  (pad: B) goes back, from the list of pages out of the menu; Tab jumps between the list of pages and the page. The Xbox
  pad's Home button opens the menu (Windows' Game Bar also listens to that button unless it is turned off in Windows).
  Pause, accept and back can be bound to other keys and buttons under Controls (group "Menu").
  The mouse pointer is hidden over the game (Video > "Hide the mouse pointer"); it is there while the options are open.
  F4 shadow style, F5 / F6 internal resolution, F7 texture filter, F8 VSync, F9 smooth scaling.
  Frame by frame (to show a picture fault): Pause holds the game and lets it go on, F10 shows the next frame and
  holds, F12 saves the frame on display as screenshots\frame_0001.png ... beside the programs.
  Wheels, pedals, shifters and pads are bound in the launcher under Controls.

The picture (launcher > Video; all on by default, each can be turned off)
  Presets                         two buttons at the top of the Video page. "Original": the cabinet's picture and pace -
                                  4:3 at 512x400 from the software renderer, every enhancement and correction off,
                                  57.9 pictures a second with the game's slowdowns. "Modern": every enhancement on.
                                  Each switch can still be changed afterwards.
  Supersampling                   with an internal resolution above 1x the picture is rendered at up to twice the window's
                                  resolution and averaged down: smooth edges, no flicker of fine detail in the distance
  Perspective-correct textures    textures lie on roads, walls and signs as in the world instead of bending as on the
                                  arcade board
  Exact polygon corners           the cabinet puts every corner of a polygon on a whole pixel of its 512x400; at a higher
                                  resolution edges then tremble and things at the roadside wobble. On: the corners lie
                                  where the game computed them, and the sky turns and tilts evenly instead of in
                                  steps of a whole pixel of the 512x400
  Hide cars behind ground and     the games paint a car over the hill it has just driven behind, for a few pictures, and
  scenery                         over a wall or sign when their order of painting says so. On: a car's pixels are
                                  compared with the depth of what was painted before it
  Fade in at the draw distance    with a draw distance above 100 % the game draws a little beyond it, and what comes
                                  into view there fades in; it costs no draw distance
  Draw distance                   up to 600 % in all three games. Cruis'n World, Hawaii: where the road goes into the
                                  tunnel under the sea and comes out of it, the added distance ends at that place
                                  (the game shows either the world above the water or the one below it); the game's
                                  own distance is always there
  Off Road Challenge, scenery     the scenery of the track is there up to the draw distance that is set (the game
                                  made it two pieces of track ahead and no further, so it appeared at once in the
                                  middle of the picture); what comes into view at the far end fades in
  Game timing (Game page)         Arcade: the machine's own timing, slowdowns included; Steady: none (the default)
  Picture                         "As rendered" (the default) or "Picture tube": scanlines, colour mask and darker
                                  corners like the cabinet's monitor. "Picture strength" sets how much.
  At 1x internal resolution (the arcade's own pixels) supersampling does nothing.

Folders the program creates when asked to
  textures/usa/dump, textures/world/dump        the game's pictures, exported while playing (Video > Textures)
  textures/usa/replace, textures/world/replace  a texture pack (pack.ctp) that is drawn in their place
  bezels                                        frames for beside the picture, PNGs with a transparent screen
                                                (Video > Bezel, one per game; none included)
  No texture pack is included: a pack is made of the games' own pictures. How to build one from your export
  (upscale the PNGs, then tools/texpack/mkpack.py from the repository): pc/docs/TEXTURES.md on GitHub.

Credits and licences: see the launcher's About page and LICENSES.txt.

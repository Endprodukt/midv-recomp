MidV Recomp: Cruis'n USA, Cruis'n World, Off Road Challenge, Cruis'n Exotica, California Speed,
San Francisco Rush, San Francisco Rush The Rock, San Francisco Rush 2049 and CART Fury for Windows
=============================================================================================================

Windows version by Endprodukt, 2026. The original arcade programs are recompiled: the code of both processors of the
board, written as C++ from the ROMs and compiled, is in the modules folder (one file per version) and is loaded when a
game starts. The ROMs themselves - graphics, sound, data - are not part of this package, and it is not a port of the
games' source.  https://github.com/Endprodukt/midv-recomp

What you need
  * crusnusa.zip for USA, crusnwld.zip for World and offroadc.zip for Off Road Challenge. ROM sets are NOT included (MAME sets: merged, non-merged or split).
  * Cruis'n Exotica: crusnexo.zip (the 2.4 revision).
  * California Speed: calspeed.zip (the 2.1a revision) and its hard disk beside it, calspeed\calspeed.chd, as MAME keeps them
    (this and the disks below are found right beside the zip too: calspeed.chd).
  * San Francisco Rush: sfrush.zip with sfrush\sfrush.chd; San Francisco Rush The Rock: sfrushrk.zip with sfrushrk\sfrushrk.chd.
  * San Francisco Rush 2049: the Special Edition, sf2049se.zip with sf2049se\sf2049se.chd (what a new installation
    starts), or version 1.04, sf2049.zip with sf2049\sf2049.chd (chosen under Game settings, "Version", or in Big
    Picture under the game); not the Tournament Edition.
  * CART Fury: cartfury.zip with cartfury\cartfury.chd.
    Put them into the folder "roms" beside the programs, or choose the folder that holds them under Home in the
    launcher (one folder for all games; the launcher shows which sets it finds there).
  * Windows 10 or 11, a graphics card with OpenGL 4.5 (or Vulkan 1.1).
  * Keep the modules folder beside the programs: it holds the games' recompiled programs, and a game does not start
    without its version's module (nothing is translated on your PC). recomp.log beside the programs has a line for
    each start.

Start
  Run MidV Recomp Launcher.exe to choose the game: the Games page shows all nine, the pages on the left are the chosen
  game's settings (only what that game has), PLAY starts it. BIG PICTURE shows the games as a row over the whole screen,
  made for a pad: left / right choose, up / down a game's version (Cruis'n World, Rush 2049), A or Enter plays,
  Start or Tab opens the game's settings as a menu of its own that slides in from the right - a list of pages, each
  page one setting to a line: up / down move, left / right change the value, A or Enter selects or opens a list -
  and B or Esc goes back or quits. The Controls page has tabs (LB / RB or Q / E). Every game has
  the same menu as its pause menu. The menu sounds can be switched off in that list ("Menu sounds").
  To have the launcher's pages in a window as the pause menu instead: Games page, "Pause menu as a window".
  SAVE keeps the settings for all games, SAVE FOR THIS GAME for the chosen game alone (also in a game's pause menu).
  In a game that has settings of its own, SAVE carries only what you changed over to the others; every game that has
  settings of its own keeps them ("Use the common settings" on its Video page drops them).
  Keys and buttons are bound per family: what you bind in San Francisco Rush holds in The Rock and Rush 2049 too, what
  you bind in a Cruis'n game also in the other Cruis'n games, Off Road Challenge and California Speed - unless you
  save them for one game alone.

Updates
  When the launcher opens it asks GitHub whether there is a newer release. If there is, it shows what the release brings:
  YES downloads and installs it and starts the launcher again, NO does not ask about this version any more, LATER asks at
  the next start. Settings, saves, ROMs, textures and bezels stay as they are; a download that is not complete or not
  the one GitHub names changes nothing. Nothing about you or your PC is sent. About page: look for a new version at
  any time, or switch the question off. (Started by RecompLauncher it does not ask: that installs updates itself.)
  Cruis'n USA.exe, Cruis'n World.exe, Off Road Challenge.exe, Cruis'n Exotica.exe,
  California Speed.exe, San Francisco Rush.exe, San Francisco Rush The Rock.exe, San Francisco Rush 2049.exe and CART Fury.exe start their game directly: they are small starters for MidV Recomp Launcher.exe, which holds everything - keep them beside it.
  Settings are shared in midvunit.ini (an older cruisn.ini is renamed to it at the first start). Cruis'n USA 4.5, Cruis'n World 1.3 / 2.4 / 2.5 (chosen in the launcher) and Off Road Challenge 1.63 each have their own calibrated CMOS save in nvram/.
  Cruis'n Exotica keeps its save as a folder, nvram\cruisn_exotica_2_4 (the board's memories, as MAME keeps them);
  California Speed too, nvram\calspeed_2_1a, and San Francisco Rush, The Rock and Rush 2049, nvram\sfrush_1_06, nvram\sfrushrk_1_2 and nvram\sf2049_1_04 (the Special Edition: nvram\sf2049se_1_00); CART Fury nvram\cartfury_1_00.
  At first start the program can create a matching desktop shortcut if you ask for it.
  For the Launcher, "Show this launcher at startup" controls whether it opens the launcher before playing; hold Shift to reopen it.

Keys in the game (defaults)
  5 coin, 1 start, Left / Right steer, Left Ctrl accelerate, Left Alt brake, Z X C V gears (Up / Down with the sequential
  shifter), R radio, A S D views, F2 test menu, Esc quit.
  Pad (Xbox; a PlayStation, Switch Pro, Joy-Con, 8BitDo or other pad is read as an Xbox pad through SDL3, by the
  buttons' places: the bottom face button is A): left stick steers, RT / R2 gas, LT / L2
  brake, X A Y B (square cross triangle circle) gears 1-4, RB / LB shift up / down, Back coin, Start start, Home menu,
  d-pad up / right / down views 1-3, d-pad left radio.
  Cruis'n Exotica also has view 4 (F) and its keypad on the numeric keypad (+ is #, - is *), as in MAME. On its
  transmission screen steer to A (automatic) or M (manual, the gears with Z X C V or the shift buttons).
  San Francisco Rush, The Rock and Rush 2049 start with the accelerator, which also confirms every choice: their cabinets
  have no start button, so nothing is bound to one. The cabinet's Abort button is "Abort (Rush)" (End).
  CART Fury: Boost is F, on a pad d-pad left; the gas confirms every choice, START begins the game.
  In San Francisco Rush and The Rock, View 3 on the car selection changes the car's colour (not in a linked game, where
  every cabinet has its own; can be switched off under Game settings). Rush 2049 has this itself: View 1, "PAINT".
  Also there: "Whole cars in rays of light" keeps the cars whole in the first track's tunnel, where the original game
  cuts them away for a moment.
  Audio page of the three Rush games: "Stereo / surround 5.1" set to Surround 5.1 gives the cabinet's front and rear
  speakers and the seat's their own channels (Windows' playback device must be set to 5.1 or 7.1), and in stereo every
  speaker has a volume and a place between left and right. Rush 2049's "Woofer: bass only" (on by default)
  gives clearer stereo on two speakers, and "Music" makes its quiet music louder (140 % by default). Off and
  100 %, as in the Original preset: the cabinet's own mix.
  Space is the clutch (or a pedal, bound under Controls), N reverse (pad: the right stick pressed), R the music.
  P pauses the game and opens the options over the picture: video, audio, controls, force feedback, DIP switches and
  outputs can be changed there and apply at once (a few video settings need a restart and say so). CONTINUE, P or Esc go
  back to the game (with settings changed and not saved it asks once: save for this game, save for all games, discard;
  so does PLAY in the launcher); RETURN TO ATTRACT and EXIT GAME are there too. The pause button can be bound to a wheel or pad button
  (Controls).
  The menu works without the mouse: arrow keys or any device's hat / d-pad move, Enter (pad: A) accepts, Esc or Backspace
  (pad: B) goes back, from the list of pages out of the menu; Tab jumps between the list of pages and the page. The Xbox
  pad's Home button opens the menu (Windows' Game Bar also listens to that button unless it is turned off in Windows).
  Pause, accept and back can be bound to other keys and buttons under Controls (group "Menu").
  The mouse pointer is hidden over the game (Video > "Hide the mouse pointer"); it is there while the options are open.
  F4 shadow style, F5 / F6 internal resolution, F7 texture filter, F8 VSync, F9 smooth scaling.
  Frame by frame (to show a picture fault): Pause holds the game and lets it go on, F10 shows the next frame and
  holds, F12 saves the frame on display as screenshots\frame_0001.png ... beside the programs.
  Wheels, pedals, shifters and pads are bound in the launcher under Controls.

Online play: OPEN FOR TESTING (launcher > Multiplayer, also in the menu of a running game)
  Not finished and hardly tested: expect games that do not find each other, lose the connection or run out of step.
  One player opens a public room, the others see it in the list and join, the host starts the game for all. No invite
  code and no port forwarding. A private room is in the list too, with a lock: you choose its password.
  A room with an invite code is in no list, as before.
  From a running game you can join as well: play on until the host starts, then the room's game opens by itself.
  Chat: on the room's page, and in the race with T (Controls page) or from the pause menu. With a pad you get keys
  on the screen.
  Voice chat: switch it on on the Multiplayer page (off at first). Hold G to speak, or set another key, pad or wheel
  button right there; without push to talk the others hear you whenever you speak. You choose the
  microphone there and can test it. It works in the room and in the race. Your microphone is only on in a room with
  somebody who can hear you. Everyone needs this version or a newer one.
  After a race everyone is back in the room; the host can pick another game there ("Game"), nobody has to leave.
  The list is kept by ntfy.sh, a free public message service: everyone can read the name you typed, the game and the
  number of players there, not your internet address. "Show public rooms" off: no connection to it.
  Everyone needs the same version of MidV Recomp. Please tell us how it went, also when it worked: the page's button
  "Write feedback on GitHub" opens a prepared report in your browser.

The picture (launcher > Video; on by default except Supersampling, each can be turned off)
  Presets                         two buttons at the top of the Video page. "Original": the cabinet's picture and pace -
                                  4:3 at 512x400 from the software renderer, every enhancement and correction off,
                                  57.9 pictures a second with the game's slowdowns. "Modern": every enhancement on
                                  but Supersampling, which is in neither preset.
                                  Each switch can still be changed afterwards.
  Supersampling                   off by default, costly: with an internal resolution above 1x the picture is rendered at up to twice the window's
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
                                  into view there fades in; it costs no draw distance. The Rush games: over the last
                                  part of the set distance, with nothing more drawn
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
  At 1x internal resolution (the arcade's own pixels) supersampling does nothing. Above 1x it can double what is set:
  on a screen of 1440 rows "4x" is rendered at 8x, four times the pixels (the Video page shows the figure for your
  window). California Speed and the Rush games draw every pixel with the Voodoo card's whole pipeline and need a
  strong graphics card for that: if one of them slows down, switch Supersampling off first.
  On a notebook or tablet with Intel graphics choose Vulkan, 2x and draw distance 100 % for these games.

Folders the program creates when asked to
  textures/usa/dump, textures/world/dump        the game's pictures, exported while playing (Video > Textures)
  textures/usa/replace, textures/world/replace  a texture pack (pack.ctp) that is drawn in their place
  bezels                                        frames for beside the picture, PNGs with a transparent screen
                                                (Video > Bezel, one per game; none included)
  No texture pack is included. Ready ones for all eight games, as downloads of their own:
  https://github.com/Endprodukt/midv-recomp/releases/tag/hd-textures
  How to build one from your export
  (upscale the PNGs, then tools/texpack/mkpack.py from the repository): pc/docs/TEXTURES.md on GitHub.

Credits and licences: see the launcher's About page and LICENSES.txt.

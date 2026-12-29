MidV Recomp for Linux and the Steam Deck
========================================

Cruis'n USA, Cruis'n World, Off Road Challenge, Cruis'n Exotica, California Speed, San Francisco Rush, San Francisco
Rush The Rock, San Francisco Rush 2049 and CART Fury: the same program as the Windows version, with the same settings, saves and
online rooms. PC version by Endprodukt, 2026.   https://github.com/Endprodukt/midv-recomp

What you need
  * A 64-bit PC with a graphics card (or chip) with OpenGL 4.5 or Vulkan 1.1 and a Linux of 2024 or later (glibc 2.38 or
    newer: Ubuntu 24.04, Debian 13, Fedora 39 and what came after them; a Steam Deck with its updates installed).
  * The games' ROM sets, which are NOT included, in the folder "roms" beside the program (MAME sets):
      crusnusa.zip   crusnwld.zip   offroadc.zip   crusnexo.zip
      calspeed.zip   and calspeed/calspeed.chd
      sfrush.zip     and sfrush/sfrush.chd
      sfrushrk.zip   and sfrushrk/sfrushrk.chd
      sf2049se.zip   and sf2049se/sf2049se.chd      (Rush 2049 Special Edition; or sf2049.zip, sf2049/sf2049.chd)
      cartfury.zip   and cartfury/cartfury.chd
    (The .chd files are found right beside the zips too.) Large and small letters in the names do not matter.
  * Unpack the archive as a whole and keep the folder together: the program, libSDL3.so.0, modules, fonts.
    It can lie anywhere you may write; it installs nothing.

Steam Deck
  1. In desktop mode (Steam button, Power, Switch to Desktop) unpack the archive, for example into your home folder, and
     put your ROM sets into its "roms" folder.
  2. Right-click "MidV Recomp Launcher" and choose "Add to Steam". (Or in Steam: Games, Add a Non-Steam Game.)
     The scripts with a game's name ("San Francisco Rush.sh" ...) start that game itself and can be added the same way.
  3. Back in gaming mode start it from your library, Non-Steam. The controls work as they are: Steam's normal gamepad
     layout. Do not choose a Proton version: this is a Linux program.
  At its first start there it opens as Big Picture, over the whole screen: left / right choose a game, A plays, Start
  opens the game's settings, B quits. After a game you are back in Big Picture.

  In a game:   left stick steer      R2 gas   L2 brake      R1 / L1 shift up / down      X A Y B gears 1 to 4
               Menu button (right) start      View button (left) coin      d-pad views, left the radio (CART Fury: Boost)
               left stick pressed in: the pause menu (the Steam button is Steam's own)
  The Rush games start with the gas, which also confirms every choice, as on the cabinet.
  The back buttons L4 L5 R4 R5 can be given a key in Steam's controller settings, for example P for the pause menu.

  If a game does not keep its speed: internal resolution 1x, supersampling off, renderer Vulkan (Video page).
  The Deck's screen is 1280 x 800; "4x" of a game's picture is already more than it can show.

Any other Linux PC
  Start "MidV Recomp Launcher" or a game's script. BIG PICTURE in the menu is the interface for a pad.
  Pads: Xbox, PlayStation, Switch, 8BitDo and others, through SDL3, all read as an Xbox pad, with rumble.
  Wheels: read through the kernel. Force feedback works where the wheel's driver offers it to Linux programs - Logitech
  wheels with the kernel's own driver, Thrustmaster, Fanatec and Moza ones often with an extra driver (hid-tmff2,
  hid-fanatecff, universal-pidff). If the wheel is found but cannot be read, your user needs the right to its device
  (the group "input", or the udev rules that come with Steam).
  Lamps: "Network" on the Outputs page (TCP, MAME's format). MameHooker's window interface is Windows' own.

Where things are
  midvunit.ini settings (a file from the Windows version works)      nvram saves (likewise)
  roms   textures (texture packs, textures/<game>/replace)   recomp.log what was done at each start
  Online rooms and local links work together with Windows players of the same version.
  Updates: the launcher says when there is a newer release and installs it if you want (needs the system's libcurl).
  Settings, saves, ROMs and textures stay. The About page has the switch for it.

Force feedback, settings, texture packs and everything else are described in README.txt of the Windows version; menus
and settings are the same. Licences: LICENSES.txt, fonts/OFL.txt.

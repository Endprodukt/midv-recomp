# MidV Recomp: state and what is open

Short and current; the long accounts are in the other files of this folder (GRAPHICS.md, PERFORMANCE.md,
RECOMPILATION.md, WORLD_STATUS.md, OFFROAD_STATUS.md, CALSPEED.md, RUSH.md, RUSH2049.md, CARTFURY.md, NETWORK.md, TEXTURES.md, LINUX.md;
the days up to 25 December, with what was left open then, in STATUS_HISTORY.md). Remove what is done.

## State (29 December 2026)
- **Release v0.10.0** (29 December, on the user's word): CART Fury as beta with a call to test it, the lean modules of the Voodoo games (Windows),
  above-normal priority. All nine games started hidden from both packages. Linux: the six Voodoo modules made anew with the generator before.
- **CART Fury added** (the user; in release v0.10.0 as beta): fully recompiled, with everything
  the Rush games have. CARTFURY.md, with what is checked and open. Open: an HD texture pack, reports of players. Hyperdrive (`hyprdriv`) is next, after this game is finished (the user).
- **The six Voodoo games run on modules of a lean generator** (29 December; from the fork kristenadd/midv-recomp, extended; PERFORMANCE.md, last
  section): CART Fury 5 % less time at the user's settings, 19 % at the original ones, the other five 2 to 6 % there; pictures equal. Old modules of
  these six are refused and made again at the first start. Linux keeps the generator before (GCC does not get through the lean files); all six made again and
  started there for v0.10.0. Open: service mode, linked races and long play with the new modules. Idea not begun:
  the Voodoo emulation on a thread of its own.
- **CART Fury: no lines in the selection screens and the rev counter, Boost with a binding of its own** (29 December, the user's report;
  CARTFURY.md). A file from before gives Boost what the radio had. In release v0.10.0.
- **Games run at "above normal" priority** (29 December): the long frames in the user's Rush 2049 log came from a compiler running beside the game. PERFORMANCE.md, last section.
- **Tests listen on this PC only** with `VUNITCOMM_LOCAL=1` (the user had to allow the network again and again): NETWORK.md.
- **Voice chat in the rooms and their games** (the user; in release v0.9.0): push to talk on any key or button (G), bound on the page
  itself, or by loudness; choice of microphone, volumes, mute, who speaks is shown; all of it under one folding line. Off by default. NETWORK.md, "Voice chat". Checked hidden
  with up to four programs in all eight games. Open: real microphones and headsets, two real homes, a real pad or wheel, a Steam Deck; no echo removal; no voice while a game loads (0.5 to 7 s).
- **Rush, The Rock: the car selection's lamps on the right buttons** (the user; in release v0.9.0). With Radio held the game blinks View 1
  and 2 while View 2 and 3 set something: "Blinking lamps on the right buttons" (Game settings; Modern on, Original off), RUSH.md.
  Checked headless in both games, with the modules of v0.8.2 too: no new ones needed (the hook lies at a function's start).
- **Rush 2049's music: 140 % by default instead of 200** (the user: "sehr laut"). New key `[audio] music_volume`; a saved 200 under the
  old key was the default and becomes 140, any other value stays. Not judged by ear.
- **Release v0.9.0** (28 December, on the user's word): the points above, issues 23 and 24, less processor time, no 0.11 s pauses. On Windows only the
  module `exotica-2.4` is new, the others are v0.8.2's; the Linux package was built anew as a whole. All eight games started hidden from both packages. The way of the Linux package: LINUX.md, "Building" (one module at a time, or the memory runs out).
- **Issue 24, Exotica: a finished tour wiped the scores and players' records** (in release v0.9.0). The cabinet's own
  fault: after a race the game stores the checksum of its scores (2.4: 5CA8, the timekeeper's place 38h), and only then enters the
  tour's time in the ranking (5CCB). At the next start the sum is wrong and all is made anew (54A1), unless another race was driven
  with a PIN in between. The sum is stored again after that entry now (`MidZeus2::fix_tour_save`, always on, a hook, so Exotica needs its new
  module; headless `NOTOURFIX=1` is the game as it was). A save left wrong by an older version is still wiped at its next start.
  Checked headless: the tour's end forced in one race with a new player, then started again, with and without the correction.
  To repeat (from a save that has been started once, `--nvram`; from none the fault does not show): `AUTOPILOT=300 MENUWHEEL=16 ADJ=1C=1 POKE="EA=8C?78=1,EB=B?78=1,EC=100?78=1,5B5=100?EB=C,5B4=100?EB=C"`, 11,300 frames,
  `--save-nvram`. Versions before 2.4 not tried; no whole tour driven by hand.
- **Issue 23, World 1.3 / 2.4 from non-merged or split sets** (in release v0.9.0): only `crusnwld.zip` was ever
  opened, so a version it does not hold was refused although `crusnwld13.zip` / `crusnwld24.zip` lay beside it. `MidVUnit::load_roms`
  takes the version's own zip now, `Settings::resolve_roms` accepts one of them without `crusnwld.zip`. Checked with sets cut from the
  merged one (2.5, 2.4, 1.3, each merged, non-merged, split, and 1.3 alone), the Windows program hidden; Linux built only.
  Then the reporter: a merged set fails as well. Every ROM of the three V-Unit games is looked for by its CRC first now
  (`ZipFile::find_rom`), so folder and file names in the zip do not matter: capitals, all versions side by side, a folder around it all.
  38 cases with sets made for it, headless (28 December). The reporter's own set was not seen. Linux builds too (not started there).
- **After the first race between two homes** (the user with a guest in France, v0.8.1, Exotica: 0.5 s to a direct line, ping 38 ms).
  In release v0.8.2; tested hidden only (two and three programs on one PC):
  - Everyone chooses the track, one choice is drawn (NETWORK.md, "Everyone chooses the track"); all eight games.
  - The numbers over the cars in a linked race at 16:9 / 21:9: Exotica's "P1" to "P4" went to the edge with the HUD (`car_label`,
    `m_label_dx`). Looked at in the other seven at 21:9: right, or none over the cars (Off Road Challenge: on its map only).
  - Off Road Challenge's linked race was in 4:3 (its step word stays 0xC there): `offroad_race_scene`.
  - California Speed's first start in a room raced alone (NETWORK.md).
  - A guest who left the room was put back into it at once: the line ends with the button now.
  - The page Multiplayer: "Options" and "Trouble" fold, closed at first. The keys on the screen open with a pad from the chat's line too.
  - Open: **display sync slows the whole game when the graphics card cannot keep up** (one game frame a pass, main_win.cpp's loop; a ROG Ally X
    player's log, v0.8.0: USA at 54 of 57.9, World at 47). Without it up to three game frames a pass catch up. Offered to the user, not decided.
  - Open: Cruis'n USA's exit from the garage shows a gap in the tunnel's wall at 21:9 (seen in passing).
- **Chat: the cursor stays in the line after sending** (the user, 27 December, after v0.8.1: "wenn ich eingabe gedrueckt habe muss ich wieder ins
  schreibfenster klicken"). Corrected (`chat_panel`), in release v0.8.2.
- **All games lighter on the processor** (the user, 27 and 28 December; in release v0.9.0): against v0.8.2 Rush 18 %, The Rock 14 %, Rush
  2049 19 %, California Speed 10 %, USA 6 %, World 5 % less time a frame with the texture packs; Exotica (race) and Off Road as before; the same pictures
  (PERFORMANCE.md, the last two sections). The Rush games' sound board runs on a thread of its own (`rush_sound_thread`, `SideClock`). The program is compiled
  with the counts of a race in each game (`cmake/pgo.cmake`; `pc/third_party/pgo/midv.pgd`, not in git: **copy it into the main folder
  before a release build**, else the build is a plain one), and the Rush games' texture packs no longer cost 1 ms a picture. Taken over
  from `claude/game-performance-improvements-34c57f`; not played by hand. Open: Linux has no such counts; the Surface.
- **The 0.11 s pauses in the Rush games and California Speed** (the user, 28 December; in release v0.9.0): the general pipelines are made at the start
  in the background (`voodoo_make_general`; PERFORMANCE.md, at the end). Vulkan only; with OpenGL NVIDIA's driver makes one at times, by itself. Not played by hand.
- **Rooms: chat, joining from a game, private rooms with a password** (the user, 27 December; in
  release v0.8.1, whose packages were built anew for it): docs/NETWORK.md, "Private rooms", "Joining from a game", "Chat". Tested hidden with several programs on one PC and between two Linux
  launchers. Open: a real pad, a touch screen, two PCs; two programs on one PC can open a room on the same port without a word (SO_REUSEADDR).
  Also a guest of 0.8.0 could not reach a host whose room port lies below 1024 ("no direct connection to it comes about"): corrected on both sides.
- **Cruis'n Exotica: check points without time and sound** (GitHub issue 21: "Sahara ... none of the checkpoints are recognized").
  Ours, since the draw distance of 17 December. The game enters a section's event (check point, finish, sounds, light) into a ring of
  only four when the section is loaded, and it happens once the player is there; with more sections loaded ahead events were written over.
  At 600 % none came in the Sahara, Las Vegas, Amazon and India, some were missing in Atlantis, Alaska, Holland and Tibet; the Sahara's
  at 200 % too. Above 100 % what does not fit waits in the program now (`MidZeus2::events_step`). Checked headless with the module: all
  eleven tracks of the ring at 600 % give their time at the same sections as at 100 %; at 100 % the 20 pictures compared are identical;
  the game program hidden to the race. USA's check points do not go by loading; World has the same ring with 16 places (at most 7 taken at
  650 %, all 14 tracks); Off Road Challenge has none, and the Seattle games load nothing by the draw distance. Test aid: `WATCH=1038,78,10C0`.
- **Cruis'n Exotica: the wheel dead from the second race on** (issue 21: "FFB stops working at times"; Modern force feedback). Ours, since
  14 December: the car's data was read at the place the player's car has in the first race after the start (0x11400). The game takes the
  places as they come free, and in later races that place held a car no longer driven: speed, steering, ground and hits stood still, so no
  effect came. Read through the game's own table now (`zeus2_player_car`); the test pilot, who had the same fault, too. Measured headless
  over a tour and over two single races. Not tried on a wheel yet.
  - Two gaps in taking the wheel back from Windows closed as well (`devices.cpp`): when reading the wheel found its access gone and took it
    again, the effects were not started anew (forces accepted, no push); and a recovery that failed was not tried again.
- **Cruis'n Exotica: stalls with the HD texture pack** (issue 20: "black for a few frames and the audio drops", a few times in a race on Hong
  Kong, once before it). Every texture is recognised by the hash of its whole picture, worked out in the middle of the frame: 84 ms at a
  race's first frame, 40 ms before it and 16 to 18 ms now and then on the way (i5-13600K; more on slower ones), without the pack 14 at most.
  Now after the frame, on several cores, at most 3 ms a frame; known ones by a quick check of their words (`Zeus2TexRepl::recognise`). Longest
  frame 13 ms; 155 pictures compared with the old way: 151 the same, 4 with a few pixels of a texture that comes a frame later. The other
  games' packs do not do this (measured: California Speed, Rush; the V-Unit games have had their own cure since 14 December).
  - A black picture was never seen here: Hong Kong driven clean and rough, OpenGL, Vulkan and Intel, every picture checked for darkness. Should it
    come again: recomp.log now has the frames over 40 ms, where their time went and how long the sound had no data. Ask for that file.
- **Cruis'n Exotica: corners past 16 bits** (issue 22: a wall before the last stretch of Mars). 80 corners in some 25 models on nine tracks lie
  further than 32,767 from the model's middle; the game's data holds them 65,536 too far on the other side, so a polygon goes across the track
  instead of on outwards. The wall is the entrance gate of Mars' last tunnel. Put right in `zeus2_corners.h` / `zeus2_draw_quad`
  (`m_corner_fix`, always on; headless `NOCORNERS=1` = as the data is). MAME's source reads the corners the same 16-bit way; not compared in
  a picture. Checked: nine tracks with and without (only the corrected models change), the tunnel at 600 % in OpenGL and Vulkan.
- **Open: the CD of the radio is cut in two at 21:9** (Cruis'n Exotica, seen 27 December): its right half goes to the edge with the HUD
  (`Zeus2Gpu::poly`, thirds of the picture), the left one stays.
- **The Rush games and California Speed on an Intel graphics chip** (the user: Rush 2049 "nur in Einzelbildern" on a Surface, i5-1035,
  Iris Plus): a race picture at 4x took this PC's UHD 770 40 ms, 15 now with Vulkan; the same pictures to the bit (RUSH2049.md, "On an
  Intel graphics chip"). Vulkan is the renderer to choose there. Not run on the Surface itself; OpenGL not measured on Intel. In release v0.8.1.
- **README short** (the user, 27 December: too long, downloads easy to find): downloads, install, one table of the games with ROM set and
  texture pack. The long parts moved to ONLINE.md, ACCURACY.md and, shortened, SIXTY_HZ.md. It links the packages by name: at a release put
  the new version's links and sizes in. Keep new texts there as short.
- **HD texture packs to download** (the user, 27 December): eight zips, one a game, at the release entry `hd-textures` (not the latest release;
  the updater does not take it for one: no number in its tag, no package's name). README, "HD texture packs", has the links and how they were
  made. A new pack: zip of `textures/<game>/replace/pack.ctp`, `gh release upload hd-textures <zip> --clobber`, the size in README and entry.
- **Release v0.8.0** (27 December, on the user's word: main pushed, Windows and Linux package): everything below up to it. A release needs
  `assets/version.h` raised, the starters built too (targets `cruisn_usa` ... `cruisn_rush2049`), packages named `...-Windows-x64.zip` and
  `...-Linux-x64.tar.gz` and notes with a part "## New since": that part is what the launcher shows. 0.7 and older do not look for updates.
- **A new room's game is chosen where the room is opened** (the user: "das ist sonst unpraktisch mit auf games zurueck gehen"): the choice
  "Game" beside "Open a public room" / "Open a private room", in the launcher, Big Picture and every game's own menu (from there the
  running game ends and the room of the other game opens). It starts with the current game. Tested hidden in all three.
- **A room's game can be changed while the room is open** (the user: "dann muss man nicht erst einen neuen Room machen"): the host's
  choice "Game" on the page Multiplayer, also between two races; the others stay in and go along (NETWORK.md, "Another game in the
  same room"). Tested hidden: World to Off Road and Exotica with the games started and back in the room, a guest without the ROM
  set, three players (no Cruis'n USA then), Big Picture. In `main`, `RELEASE` and (on their word) the user's game folder since 27 December, about 10:35.
- **Buttons whose words were cut off on a screen with Windows' scaling** (the user's Surface; "Open a public roo"): widths in the
  launcher's pages were plain pixels, the letters grow with the scaling. All go by the letters' size now (`ui::px`, launcher.cpp): use
  it for every new width. Seen at 100, 150 and 200 % and in Big Picture (test aid `CRUISN_SCALE=<factor>` with `CRUISN_SHOT`). In the same places; not seen on the Surface itself.
- **First room between two real PCs** (network.log of the user's PC, 27 December, 10:09: a Surface as host in the same network, Cruis'n
  World 2.4): joined, started together, 40 seconds linked at 1 ms without a lost datagram, back in the room. Not the internet yet.
- **Public rooms** (the user, 27 December: "Ja, bauen. Altes System behalten"): a list of open rooms over ntfy.sh and a direct, sealed
  line through both routers, no invite code, no port forwarding (`src/net/reach.cpp`, `tunnel.cpp`, `seal.h`; NETWORK.md, "Public rooms").
  Page "Multiplayer" (was "Online") in the launcher, Big Picture (Y / M) and the menu of every game: list, join, open; a box in
  the game when a room opens. Private rooms with a code and the local network are as before. Tested hidden on one PC and with
  simulated routers. **Open: two PCs in two homes, a race with people, more than two players**; two "strict" routers cannot
  meet (no relay). In `main`, `RELEASE` and (on their word) the user's game folder since 27 December.
- **Another port of Cruis'n Exotica looked at** (github Zer0-NexuS/cruisnexo-recomp, the user's question, 27 December): no code of
  ours found in it (its source compared with ours and with v0.5 to v0.7, names ignored; what is alike is MAME's), no trick for 60 pictures a
  second (the game draws 57.13 by itself, as here). Its own code has no licence (only its `recomp_hostkit` is MIT): ideas, no copying.
  Ideas: (1) online by STUN, hole punching and a public list of rooms - built since, in our own way (above); not built: (2) skipping Exotica's waiting: in a race 55 to 65 % of the emulated time is a sort
  loop at BDCFh that fills the time left (timer 0 against R2), in the menus over 90 % the wait at 82A2h. Tried in the headless
  tool (translated, not the module): half of the cycles skipped, 16.2 -> 14.3 s for 5400 frames, but the game's memory differed
  from frame 3300 on; not kept. Its shorter roadside camera in the attract mode (864Fh, 180 -> 90): no hole seen here in one demo.
- **The launcher looks for a new release when it opens and installs it** (the user: "New update available, update now?", yes,
  no, later, with what it brings). `src/update/update.cpp` asks GitHub's list of releases, `draw_update` (launcher.cpp) shows it, in the
  window and in Big Picture (left / right scroll the notes). Yes: download into `midv-update` beside the programs, size and
  SHA-256 as GitHub names them, unpacked, then all files renamed into place or none; the launcher starts anew and
  removes the old files. No: `[game] update_skip`. Later: the next start. The About page has the switch (`update_check`,
  on) and a button. Never touched: `*.ini`, `*.log`, roms, nvram, textures, bezels, screenshots. Not asked: a game started
  without the launcher, a room's game that ended, started by RecompLauncher (`RECOMPLAUNCHER=1`; it updates by itself and
  stops when it finds changed files).
  Tested hidden: the real way from GitHub (v0.7.0 over a pretended 0.6.0) on Windows, afterwards byte-equal to the package,
  and on Linux; with a server of its own wrong checksum, broken download, 404, cancel, window closed meanwhile, a file in
  use, names that point out of the folder, a start through a game's starter. Not seen on a real Steam Deck.
  In `main`, `RELEASE` and (on their word) the user's game folder since the night of 26 December.
  Test aids: `CRUISN_UPDATE_HAVE=<version>`, `CRUISN_UPDATE_FEED=http://127.0.0.1:<port>/feed`.
  **What a release needs for it:** `assets/version.h` raised (the tag's number is compared with it, a build with the number of the
  release is never asked), packages named `...-Windows-x64.zip` and `...-Linux-x64.tar.gz`, not marked as a pre-release, and in the
  notes a part "## New since ..." (that part is what the window shows; without it all of the notes). v0.7.0 and older
  do not have it: their players install the next release by hand once.
- **The launcher's list of pages is no longer covered by the buttons** (issue 18: a picture of the launcher before 0.7, with a
  Play button per game, at 3840 x 2002 scaled up). v0.7.0 has one PLAY, but in a window lower than about 720 lines (at
  100 %; so 1080 lines at 150 %) "Local network" and "About" were still behind it. `draw_ui`: the launcher's logo goes first,
  then the game's, then the lines move together, at last the list scrolls. Seen at five sizes from 1120 x 760 to 900 x 400
  and in the pause window of Rush at 800 x 450. The issue is not answered.
- **`main` since the evening of 26 December** has the two pieces of work together, the Rush one (worktree
  den-rush-audio-gameplay-2e18a7, not committed there) and SAVE with the camera's fault. Not pushed, in no release (v0.7.0). All eight
  games start (hidden), SAVE and the question's answers in launcher and pause menu checked by their files, the Linux program builds.
- **SAVE carries only what was changed over to all games** (the user: "SAVE bitte so umbauen"). Before, a game with settings of
  its own made all of them everyone's, and its file went. Now `save_all` (launcher.cpp) compares with the settings as they
  were when the game's pages were first shown or last saved (`g_saved_state`; the menu closed or another game chosen is no
  SAVE), puts the values that differ into the common file (`Settings::carry_changes`), and the game keeps its own file with
  them in it. The line under the menu says how many. A game without a file of its own: as before. Other games' own files are never
  touched. Two faults found on the way, corrected: in the pause menu of a game with its own file, changes to what no
  game has of its own (the DIP switches) were lost; a renderer chosen there was not saved by the two buttons.
  Tested hidden with copies of the user's files, launcher and pause menu: video, sound, DIP switch, renderer, a key in USA,
  Exotica (keys of its own) and Rush: one value in the common file each time. **Open:** in Big Picture at 1280 x 800 the bin of a
  key's row on the Controls page is cut off, and "+" and bin could not be reached with the d-pad in the test.
- **Cruis'n USA and World looked backwards for single pictures** with the smooth camera (the user: World, Egypt, right after
  the start). A rounding fault in `c3x_float`, corrected; GRAPHICS.md, "The camera behind the car". **v0.7.0 on GitHub has it**
  (way round it: "Smooth camera behind the car" off). Not pushed.
  Then every game searched for single pictures unlike their neighbours (hidden): all 14 tracks of World and USA from the garage
  into the race, two of Off Road Challenge, one race of each Rush game and Exotica, the attract mode of California Speed and
  Exotica. Found one more, corrected: Exotica at 21:9 showed one wide picture while the attract's panel fades into the demo
  race (`zeus2_device::vsync_start`, `m_full2d_before`). Only every second or third frame was looked at outside World's Egypt.
- **The user's five points on the Rush games** (26 December, evening):
  - Sound: RUSH.md, "Against MAME". New sinc resampler and 20 Hz high-pass for every game; Rush 2049 "Woofer: bass only"
    on and "Music" 200 % (now 140) by default, both off in Original. Old key `woofer_lowpass`: true is honoured, false ignored.
    **Open:** not judged by ear.
  - The hitch after the menu: a changed setting restarted the wheel, Windows refused it, and every recovery held the game
    for 0.4 s. The wheel and the outputs are restarted only where their own settings changed, and `ffb_recover` works on a
    thread of its own. Hidden runs after a pause: 180 frames in 3.0 s, no gap in the sound. **Open:** never tried with a real wheel.
    Rush 2049 SE at draw distance 400 % has heavy stretches (15 to 17 ms a frame) with or without a pause.
  - The mouse pointer: `platform/cursor.h`, taken away once a frame while the game is in front. **Open:** hidden windows cannot show it.
  - The engine in the wheel: RUSH.md, end of the force feedback part. **Open:** not felt yet.
  - **Leaving the menu with unsaved changes asks once** (`draw_ask`): save for this game, for all games, discard, back.
    PLAY, Big Picture, the pause menu's CONTINUE, RETURN TO ATTRACT and EXIT, the pause key. Not asked: a room's start and
    quitting the launcher (saved as before). SAVE in the pause menu keeps a changed renderer now.
    Checked: every answer by its files (2049, USA, Exotica), pictures of all looks but the pause window's own dialog.
  Linux: the program builds (WSL 2), not run; no new Linux archive. In RELEASE and (on their word) in the user's game folder.
- **Texture packs of the three Rush games** (the user: "ja unbedingt anheben. dann pakete bauen"): every texture is
  exported from the disk without playing (`tools/texpack/rush_textures.py`; RUSH.md, "The textures on the disk"),
  upscaled and packed: `RELEASE/textures/{rush,rock,rush2049}/replace/pack.ctp`, 301, 473 and 453 MB; work folders
  `texwork/<game>` (main folder, not in git). A pack holds up to 4 x 2,048 pictures now (four arrays, pack version 2), so
  **v0.7.0 cannot read these packs: program and packs go together.** TEXTURES.md, "The Rush games' packs". **Open:** seen
  in one race each only (both Rush 2049 versions); where two different road pieces meet, the edge is a little sharper
  than the original's; the films stay as they are; no release and no push with it yet.
  The five older games against v0.7.0's program, one picture each with OpenGL and Vulkan: equal (California Speed with OpenGL
  0.06 % of the pixels). `RELEASE` and the user's game folder (copied on their word) have the new program and the packs; the Linux archive is still v0.7.0's.
- **Our page at RecompLauncher** (26 December, on the user's word, through their Chrome): short line, description and feature
  list name the eight games and Linux now, and the five pictures of `docs/images/recomplauncher` are up. Edited at
  recomplauncher.com/dev?classic=1 (a feature's text after a colon is not shown there). The long text comes from GitHub's README.
  Linux was added to the listing by RecompLauncher itself; their issue 1907 is still open for art for the Rush games.
- **v0.7.0 released** (26 December, the user: "mach einfach mal 2 neue Pakete mit Linux und Windows"), the first with the
  San Francisco Rush games and the first for Linux: `MidV-Recomp-0.7-Windows-x64.zip` (190 MB) and
  `MidV-Recomp-0.7-Linux-x64.tar.gz` (226 MB), everything below down to "v0.6.0 released". The Windows archive is made as
  before (programs, modules, SDL3.dll, texts, recomplauncher.json, an empty `roms`), the Linux one is `ninja
  package_linux`'s, renamed; it carries `recomplauncher.json` now, which names both programs. Tested from the unpacked
  archives, hidden: Windows all eight games and both Rush 2049 versions, Linux (WSL 2) all eight; the setup check in
  both. Not tested: a Steam Deck, a real screen, wheels, RecompLauncher itself. RecompLauncher prefers an AppImage, built on an
  older system (ours needs glibc 2.38); it takes an archive too.
- **A game's hard disk is found beside its zip too** (`seattle_chd_path`: MAME's `<set>/<set>.chd` first, then `<set>.chd`;
  a player's report on RecompLauncher, v0.6.0: "ROM set missing" with calspeed.zip and calspeed.chd side by side).
  California Speed and the Rush games; seen in hidden runs. The report is not answered by us.
- **main is on GitHub** (26 December, the user's word: README, pictures), with everything below.
- **Cruis'n USA and World, views 2 and 3: the camera turns evenly** (issue 17; `smooth_camera`, launcher "Smooth camera
  behind the car", on in Modern, off in Original). The games turned it in steps of 0.35 degrees. GRAPHICS.md, "The camera
  behind the car". Seen in hidden runs only; **the issue is not answered.** Off Road Challenge has no such steps.
- **All eight games are compared with MAME's pictures now** (GRAPHICS.md, "Against MAME: the other boards";
  tools/mamecmp has the recorder and the replay for the Voodoo boards). **Open:** one race each in the newer five games,
  no other tracks; the graphics card's picture of them only at two moments each.
- **README: the three San Francisco Rush games as beta**, with pictures and a request for reports.
- **Linux build, for the Steam Deck above all** (the user: "Wir brauchen eine Linux-Version. Stream Deck waere auch gut").
  The same sources over SDL3, `src/platform/linux`; LINUX.md has how it is made, built and tested, `release/README-Linux.txt` is
  the player's. All games draw, sound and compute as on Windows to the bit (test tools, 900 to 1500 frames); launcher, Big
  Picture, pause menu, loading picture, texture packs, OpenGL and Vulkan, a linked Rush race between a Linux and a Windows
  program: seen in hidden runs under WSL 2 with software rendering. **Not tried:** a Steam Deck, a real graphics card, a
  visible window, sound to hear, real pads and wheels (force feedback), the speed on the Deck. Package:
  `ninja package_linux` (first one: `RELEASE-LINUX/` in the main folder, ignored by git).
- **Rush games, force feedback: the road's waves are felt** (the user: "Sowas wie Bodenwellen spuert man nicht"). Crests,
  dips, a wheel that works harder than the other, small edges, from the front springs' travel and load in the game's own
  car model; on the slider "Bumps", Modern only, San Francisco Rush, The Rock and both Rush 2049. RUSH.md, "Force
  feedback". At strength 50 up to 17 % of the wheel, about nothing on a flat road. Off Road Challenge's and California
  Speed's force the same to the last printed digit, old against new. **Not felt on a wheel by us.**
- **Rush games, linked play over a bad line** (the user asked how far it is tested): two and four cabinets with 50 to 80 ms,
  jitter and 2 to 5 % loss made by the test tool, races in a row, Rush 2049's Special Edition too: all in one race every time
  (NETWORK.md). **Open:** two real PCs, the internet, people; Rush 2049 1.04 was not in this round.
- **San Francisco Rush, The Rock, Rush 2049 run faster** (the user: "weil ich die Performance immer noch nicht so gut
  finde"): at their settings the processor's part of a race frame about 10 % less, the graphics card's 20 to 50 % less, Rush 2049
  1.04's frames over 16.6 ms 51 to 3 of 381. RUSH.md, "A second run". With "Smooth colours" see-through things are
  blended by the graphics card and differ by a step or two of 255 from before; with the original's dithered colours
  nothing differs. California Speed has the same renderer. Not played by hand.
- **`.recomp.json`, one per game, at the top of the repository** (`.recomp.json` USA, `-2` World, `-3` Off Road, `-4`
  Exotica, `-5` California Speed, `-6` Rush, `-7` The Rock, `-8` Rush 2049): what recomp.board and other lists read, by
  https://recomp.fyi/spec. Change a file when a game's versions change.
- **San Francisco Rush at 21:9: a "3" stood alone in the picture** (the user: "sfrush hat ne drei einfach im screen"). It is
  the track's number beside the map's start line, the one thing of the map the game writes into the picture pixel by
  pixel; it goes to the edge with the map now (`VoodooGpu::put_lfb`). Seen on track 1 in the real program at the user's
  settings, View 1 and 2; 4:3 the same to the byte. The Rock draws its number with the map, that was right.
- **Rush and The Rock: the announcer in the race is louder** (the user: "sprecher viel zu leise"). The game mixes him so:
  between 500 and 4000 Hz Rush's comment lies 11 dB below the rest of the race, in the sound board's own output; not compared with
  MAME. New slider "Announcer's level" (Game settings, `[game] rush_announcer_level` / `rock_announcer_level`, 100 to 400 %;
  Modern 300 and 200, Original 100): -11 to -2 dB in Rush, -7 / -9 to -1 / -3 dB in The Rock. At 100 % the sound is the
  same to the sample. Nothing at the rail in Rush, 4 of 17,911 samples in The Rock's "go". Only what is said in the race; the
  selection screens' speech stands above their music. Rush 2049 not looked at. Not heard by us.
- **Rush and The Rock, View 2 at 21:9: the bonnet fills the picture's width** (the user: "in View zwei ist die Schnauze
  nicht auf 21:9 gezogen"). It is made for the 4:3 picture and ended before the wide one's edges; the player's car
  is now drawn in that view as at 4:3 and pulled to the width (`Seattle::hook_rush_bonnet`). Pictures of four cars and
  of the real program at the user's settings; 4:3 and View 1 the same to the byte (Rush). The camera after a crash was
  not caught in a picture: the rule there is that a car more than 8 units from the camera is left as it is. Rush 2049's
  bonnets fill the width by themselves (four cars looked at).
- **Rush 2049 at 21:9: the left frame's right line stayed in the middle in corners.** The whole display wanders with the
  car's lateral force (the frame by -17 to +3 pixels), over the limits of the rule that moves it out; they have room
  for it now. No line left behind in 12,320 drawn, hard corners in both versions.
- **San Francisco Rush: the announcer at the start was cut off** (the user: "der kommentator wird in stereo
  abgeschnitten"). Not the stereo mix: the game starts one of three comments with "go" (80A1, 80A3, 80A5; 8.2 to 9.5 s,
  measured on the sound board alone) and stops it at 4000 ms (800287DC), at 30 and at 60 pictures a second. New switch
  "Announcer finishes his comment" (Game settings, `[game] rush_full_announcer`; Modern on, Original off): the stop
  comes after 12 s. The voice's level in a race's recording, by correlation: gone after 5 s without it, the same to the
  end with it. The Rock has the code and no announcer, Rush 2049 stops nothing. Not compared with MAME, not heard by us.
- **Rush 2049 stuttered in its menus** (the user: "sf2049 hat schon im menue performance probleme"): the disk image was
  read on the game's thread. With the image out of Windows' file cache, 9 single frames of the selection screens (1.04)
  took 51 to 73 ms, every 16th one while the music streams; with it in the cache none. The game programs with a disk
  image now read it through once in the background at the start (`platform/read_ahead.h`, 710 MB in 0.3 s here; not where
  less than twice the image is free in memory; `--no-read-ahead` for tests). recomp.log says at the end how many frames
  outside the race were over 21 ms. The selection screens draw a picture every second frame, as the board does: at
  every frame the turning car, the map's dot and the pedal ran twice as fast (tried, taken out).
- **Rush 2049, HUD at the edges:** the best times' owners, the Special Edition's second line of time and name and the
  street's name at the bottom stayed at the 4:3 picture's place; they go with the left side now (voodoo_gpu.cpp).
  Seen in 1.04 on track 2 and in the Special Edition on track 1; not in the other tracks.
- **Rush games: the wheel was centred twice** (the user: "sfrush ffb scheint sehr stark auch bei 40%, warum? berechnen wir
  was doppelt?"). Modern put our self-centring spring on the game's own force, which is the front tyres' aligning torque
  and centres by itself. Taken out for the three Rush games (`FfbModern::step`), its slider with it there; a saved value
  stays in the ini. The same autopilot drives before and after, strength 100, above 60 speed units (90th / 99th
  percentile): Rush 65 / 80 to 57 / 67 % of the wheel, The Rock 57 / 66 to 53 / 60 %. The larger part of "strong" is the
  game itself: its signal is at 57 % in a tenth of the frames where Cruis'n USA's force is at 24 %, so 40 % in Rush is
  about 100 % in USA. No strength was changed for that (saved settings). MameHooker does not drive the wheel (`wheel=` is
  empty). Not felt on the wheel by us.
- **Audio page: 5.1 is to be seen, and a Default button** (the user, 26 December: "sound option: default, das fehlt. ich
  sehe keine option um den sound auf 5.1 zu stellen."). The choice was there in the Rush games, but closed it read only
  "Stereo / Output". Now it is called "Stereo / surround 5.1", and under it stands how many channels Windows' playback
  device is set to (`AudioOut::device_channels`, asked every two seconds on a thread of its own): this PC's has 2, so 5.1
  comes out as stereo here until Windows is set. The other games say that their board has one channel (V-Unit) or two
  and where 5.1 is. "Default (all sound settings)" sets the page back in every game; the mixer's own button is now
  "Default mix". Checked hidden: launcher (USA, Rush, Rush 2049) and pause menu (Rush, California Speed), the change to 5.1
  with the pad's presses in the pause menu. Open as before: nobody has heard it on a 5.1 set.

## Known problems

- OpenGL / Vulkan at 1x: single texels of large near polygons differ from the software renderer (0.05 to 0.1 % of a
  race picture, small differences of colour). Not looked for a cause.
- The headless tool's Cruis'n USA shows U10 to U13 red in the power-on test (the program is patched in RAM), and
  `MachineInputs::dsw` has "motion" on although its comment says off (12 seconds more boot without fast boot).
- Pictures in between: what is not on its way is listed at the end of GRAPHICS.md (new objects, particles, World's
  far ROM-list things, the HUD); whether the user still sees the faults of 30 November is open.
- Picture faults of Cruis'n World: WORLD_STATUS.md, "Known problems". Off Road Challenge: OFFROAD_STATUS.md.
- Force feedback on a wheel or driver without the damper effect (17 December 2026; under Wine / Proton on Linux it
  depends on the kernel driver, e.g. stock `hid-logitech` has none, new-lg4ff has it): the constant force and every
  effect on it still work, only the modern effects' resistance while standing and on loose ground is missing, by
  design not replaced by a force (grainy). The window title's `ffb:` and the launcher's "Detect direction" / "Test
  wheel" messages say so (`InputHub::ffb_has_damper`, `kNoDamperNote`). Untested with such a wheel; Exotica shows
  no FFB status in its own window. SDL3 assessed the same day: it would not change this (Wine maps DirectInput to the
  same Linux effects); only gamepad input would gain - done the same day (State, 17 December).

- The translator's code generator and the interpreter's loop are still linked into the game programs (one source of
  the cores for all programs); a game program cannot reach them. Taking them out of the binary needs the cores built
  a second time without them.

## Open
- Linked play, after 24 December: a session over the real internet with two PCs (the logs and the report file are made
  for it) - the first one, 23 December, failed on two revisions of Cruis'n World, which the room now sets; the loading
  picture of the start for all and the return to the room seen on a screen; Cruis'n Exotica's smoothing with three and
  four cabinets.
- Online play for players who do not know each other (the user, 24 December; they do not want to pay for a server): a
  list of open rooms needs a small server - `tools/lobby` (Cloudflare Worker, free plan, written, never run, the
  launcher's page does not use it yet) would do at no cost, under an account of the user's. Hosts without a public
  address (DS-Lite, carrier NAT) need hole punching through such a meeting point; a relay costs money or depends on a
  free host that can go away. Nothing of it built.
- The programs and virus scanners: after the next release, look at VirusTotal again; if Microsoft's guess stays, the
  file can be reported to Microsoft as wrongly detected, and a free code signing for open source (SignPath
  Foundation) can be applied for - both the user's to do.
- `tools/lobby/README.md` still names the page "Network / Link" and two fields ("Rooms in the lobby", "Lobby (web
  address)") that the launcher does not have.
- Selection screens by keys and d-pad: try it with a real keyboard and pad in all five games; the screens for the
  initials; the words for other versions of Off Road Challenge, Cruis'n Exotica and California Speed.

- More pictures a second: out for now by the user's decision; do not bring an option back unasked.
- Cruis'n World's other tracks against MAME in a race (the track must be chosen by the wheel in `record.lua`; a poke
  loads the wrong textures).
- The 0.05 to 0.1 % of OpenGL / Vulkan at 1x, if the graphics renderers are to be exact too.
- Committed and pushed to `origin/main` on 11 December 2026 (`17ff4f2` and what follows it).
- Cruis'n Exotica (`crusnexo`, ROMs in `D:/mame/roms`), started 14 December 2026 in worktree
  `cruisn-exotica-recompile-d4159a` (uncommitted). Board: Midway Zeus 2 - TMS320C32 at 60 MHz, Zeus 2 graphics,
  DCS2 sound on an ADSP-2104, Midway I/O ASIC + serial PIC, FireWire link (TSB12LV01A + IBM21S851), M48T35 clock.
  - State: runs MAME-exact headless (`exotica_headless`, interpreter, about 2x real time). Checked against the user's
    MAME (`F:/mame/mamenewtest.exe`, 27 Sep 2026 = source f27c1282a1d) with a copy of `D:/mame/nvram/crusnexo`:
    - attract mode, 6,000 frames (105 s): all 28 pictures (every 60 frames to 600, then every 300) bit-identical;
      main RAM (0x40000 words) identical in all 60 samples, every 50 frames to 3,000;
    - played, 12,000 frames (3.5 min; `--inputs` script: coins, start, a race on Mars to the results and Continue,
      wheel, gas, brake, shifter, view buttons, radio; MAME plays the same file through a Lua read tap): all 40
      pictures (every 300 frames) and all 24 RAM samples (every 500) identical.
    A fresh NVRAM stops at the wheel calibration, in MAME too.
  - Time is MAME's own: `src/emu/mame_sched.{h,cpp}` (attotime, timers, timeslices, quanta, exec devices with
    MAME's queued input lines, pulse_input_line, suspend/reset, eat_cycles, abort_timeslice) and
    `src/emu/mame_screen.h` (screen_device's timing: vpos, time_until_pos, VBLANK timers, configure, partial
    updates). Every timer MAME runs for crusnexo is there (sound manager 50 Hz, timekeeper second, PHY reset, PIC2
    time-write window, Zeus int/vsync timers, screen, DCS sample/SPORT0/internal timers, line queues and pulses),
    devices in MAME's order (C32, then ADSP). This is what made it exact: before, the sound board was advanced to
    the CPU's time on every access and the demo picked another car from frame ~3,050.
  - Files (all new, beside the V-Unit's): `src/machine/midzeus2.{h,cpp}` (the board: memory map, ROMs of all six
    MAME revisions from the merged zip, I/O ASIC, PIC, timekeeper, FireWire link and PHY, disk ASICs, lamps,
    analog), `src/video/zeus2.{h,cpp}` (generated from MAME's `src/devices/video/zeus2.*` by
    `python tools/port_zeus2.py F:/mame src/video`; every replacement checks its count, so a changed MAME source
    stops the script instead of producing a wrong port; MAME's timer and XTAL lines stay as they are),
    `src/video/zeus2_compat.h` (rectangle, rgb_t, bilinear filter, poly_manager as MAME's), `src/video/zeus2_host.h`
    (attotime, XTAL, emu_timer and the screen from `src/emu`), `src/main_zeus2_headless.cpp` (`--nvram DIR`,
    `--every N`, `--dump-ram FROM EVERY DIR`, `--inputs FILE`). CMake: library `machine_zeus2`, program
    `exotica_headless`. The cores got `icount_ptr()` for the scheduler.
  - `src/audio/dcs2.{h,cpp}` came from the War Gods work and were extended: `Dcs2::Variant::Rom2104` (ADSP-2104, ROM
    boot, SDRC EPROM banking, no polling speedup as MAME's crusnexo has none) and `Dcs2::attach(scheduler, host)`
    (MAME's scheduling). The RAM-based ADSP-2115 path (`Dcs2(rom, words)`) is still in the file and unused.
  - Shifter: IN1 bits 8-11 active low (neutral 0x0f00), as the MAME build we compare against reads them; MAME's
    newer source (hshift_helper, PR 16770) has them active high with DIP SW1-4 off. Which one real cabinets had is
    not documented anywhere (manual 16-40077: gear wires to a black "Gear Ground", no NO/NC; research 14 Dec).
    Check with the user's real shifter before the GUI.
  - Research for hardware facts beyond MAME (14 Dec 2026): no Zeus 2 datasheet, schematics or measurements are on the
    web; everything newer comes from 2026 MAME PRs, all already in `F:/mame`. Checked here: the C32 timer's period
    register and TINT (MAME has neither) do not matter for Exotica - it sets timer 0 to period 0xffffffff with GO
    and HLD and enables only INT0/INT1 (IE = 3), so the counter wraps at 2^32 exactly as MAME's truncated count.
    Left as MAME on purpose: disk ASIC JR id 0xa0 (real chips are rev A8 or AB; the game tests only the high
    nibble), the PIC answering 0xff while a clock-write command waits for its next nibble (PR 16607, unmerged, seen
    on mk4's PIC; only the operator's Set Time/Date could need it - unverified for Exotica's PIC).
  - Recompiled like the other games (14 Dec 2026): `cruisn_mkmodule --generator exotica_headless ... --rom
    crusnexo.zip --ver exotica-2.4` makes `exotica-2.4.dll` (both programs, main CPU 13,087 blocks, sound 4,430;
    about 100 s; the build does it with `CRUISN_MODULES` containing `exotica-2.4`, not packaged until there is a game
    program). `exotica_headless` takes `RECOMP_DLL=<module> STATIC=2` (strict: a block the module lacks prints
    `STOPPED`), `JIT`/`DCSJIT`, and `RECOMP_OUT` for the generator. Strict from the module, nothing translated or
    interpreted, still identical to MAME: the played 12,000 frames (24 RAM samples, 40 pictures) and the fresh-NVRAM
    run through the wheel calibration to the board test (29 pictures, every 50 frames from 1,000 to 2,400).
    Two faults of the sound translator found on the way and fixed in the shared cores:
    - a latch write is MAME's `synchronize`, a timer at once that ends the timeslice: a translated block went on to
      its end, the sound CPU answered the host a few instructions early, and after the calibration the board test
      showed U2 red (MAME: green). `exec_device::breakptr` (the ADSP's `m_jit_break = 2`) now makes the block leave
      after that instruction, in the translator and in the recompiled code alike;
    - the sound program boots again (ROM page 0 to internal RAM; it loads a second stage from page 2 to 0x3980,
      8 bytes per instruction, then the main program): a block's DO-UNTIL loop-end marks depended on what had run
      before, so the module's block at 0x40 did not fit after a reboot. `recomp_write` now marks every address any
      DO UNTIL names (MAME tests the loop end at every instruction; an extra test does nothing).
    Speed with the module: 8.5x real time in the calibration, 2.4x in the played run (races are the Zeus renderer).
  - Game program (14 Dec 2026): `src/main_zeus2_win.cpp` (`exotica_run`), entered from WinMain with `--app exotica`
    (starter `Cruis'n Exotica.exe`, icon `assets/exotica.ico`, a plain original picture) or `--play exotica`, or the
    launcher's "Play Exotica" (Home). The module `modules/exotica-2.4.dll` runs static and strict, as the other games';
    without it a message and the end. GDI picture at the chosen aspect (4:3 the cabinet's; HALFTONE with smooth output), F11 / Alt+Enter fullscreen, F12
    screenshot, Esc quits. Paced at the board's 57.13 Hz (1142 frames in 19.8 s measured). Sound: DCS2 stereo through
    `AudioOut::push_stereo` (new; mono callers unchanged). Inputs through Controls: the V-Unit actions map to SYSTEM/IN1
    (coins, start, test, service, volume, radio, views 1-3), new actions for the keypad (`keypad0`-`9`, `_hash`,
    `_star`, on the number pad by default; a `view4` action was taken out 14 Dec: the cabinet has three view buttons, the
    lamp test knows VIEW 1-3, bit 0x80 stays released); gear, wheel and pedals as MachineInputs. Force feedback: the wheel motor byte
    (signed, -40..+37 in a race) to `Controls::ffb_update`, the same format as WHLCTLZ. Save: folder
    `nvram/cruisn_exotica_2_4/` (nvram, m48t35, ioasic, as MAME's). Without one the program does what a new cabinet's
    owner does once: the wheel calibration with the extremes (wheel 0x10/0xf0, pedals 0/0xff), the board test, then saves.
    Test switches: `--shot PNG --shot-frames N` (unpaced), `--frames N` (paced), `--inputs FILE` (headless grammar),
    `--nvram DIR`. Checked: the played script through the program, frame 3000 identical to MAME; first start without a
    save (board test all green, then attract); window capture from the starter.
  - Merged with War Gods on 14 Dec and War Gods taken out again the same day (see the top). Game numbers:
    `kGameExotica = 4` (3 unused); starter `g_app_kind` 5 Exotica (icon 6; 4 and icon 5 unused). DCS2 and
    `emu/mame_sched.cpp` live in the `machine` library, `machine_zeus2` links it. The package goes to RELEASE again.
  - Pictures (14 Dec, the user's): loading background `assets/exotica-splash.png` (the cabinet's marquee), launcher logo
    `assets/exotica-logo.png`, desktop icon `assets/exotica.ico` / `exotica-icon.png` (the wheel logo). The splash shows
    while the board powers up (fast boot: up to 4000 frames run unpaced until the first colourful picture after frame 300).
    Measured: start to the first game picture 4.7 s, the power-up 3.7 s of it (about 1440 frames). Shorter would need
    the self-test cut out of the program - not done (MAME-exact).
  - In-game menu (14 Dec): with OpenGL and (since 21 Dec) Vulkan the options menu over the game (GameMenu, as the V-Unit games); with
    the CPU renderer the launcher's pause window (`pause_window_run`) over the frozen picture: Continue, Save,
    Return to attract (save, reload, reset, power-up), Exit. Test switches `--pause-at N`,
    `--pause-do continue|attract|exit|controls` (controls: that page, then exit), `--pause-shot PNG`; all checked. The
    keypad and View 4 are bindable on the Controls page (keyboard and controller; hidden in the V-Unit games' pause menu). Volume, latency, aspect and HUD placement
    apply on return; internal resolution, supersampling and the picture look apply at once (OpenGL / Vulkan); aspect and
    widescreen with the GPU from the next start (as main_win.cpp). Texture filtering and perspective correction do not
    apply: the Zeus 2 always filters bilinearly and divides per pixel.
  - Internal resolution on the GPU (14 Dec, user: "nur mit Vulkan oder OpenGL", as the other games): the renderer
    setting chooses. CPU: MAME's picture through GDI (widescreen from the display buffer below). OpenGL / Vulkan: the
    board's frame buffer is still drawn by MAME's rasterizer (the game sees MAME's machine; tests and the CPU picture
    unchanged), and every polygon, clear and texture write is also handed to `Zeus2Gpu` (`src/video/zeus2_gpu.*`, via
    `zeus2_gpu_sink` in zeus2.h) which batches them to the backend: `IVideoBackend::zeus_waveram / zeus_palette /
    zeus_draw / zeus_clear / zeus_blit` (gl_backend.cpp, vk_backend.cpp), drawn on the V-Unit pages at `internal_scale`
    (with supersampling, `render_scale`) with the shaders `kZeusVert` / `kZeusFrag` (shader_src.h; SPIR-V via
    tools/compile_shaders.py): MAME's rules per pixel - 24-bit depth (LEQUAL, test/write per polygon, depth-clear and
    floor), the five texel layouts read from waveram 0 as an R32UI texture, bilinear palette colours, transparent texel
    discards, embedded alpha, RGB555 direct, the blend with the polygon's own source/destination factors (dual-source
    blending, Vulkan needs `dualSrcBlend`). Palettes go into a ring of 4096 rows. The two frame buffers (rows 0 and 400)
    are two pages; the displayed one (zeusbase 0x38) is latched at the end of each machine frame and shown by the present
    pass (aspect, integer scale, picture tube). Screens the host writes pixel by pixel (power-up tests) are laid over the
    page from the CPU picture. HUD to the screen edges as on the CPU. Checked: 1x against the CPU picture of the same
    run, 99.3-100 % of pixels within 8 levels (attract, race, 2D screens; the rest float rounding of the blends);
    4x 21:9 in OpenGL and Vulkan, 5500 frames in 37.6 s unpaced without display sync (about 2.5x real time);
    the pause menu over OpenGL, continue / exit in both. `--shot` with a GPU renderer also writes `<shot>.cpu.png`
    and prints `video: <backend>, <scale>x` to stderr. The power-up behind the loading picture draws nothing on the GPU
    (attached afterwards; attaching sends all of waveram).
  - Widescreen with the CPU renderer (14 Dec, `src/video/zeus2.cpp`, settings `aspect` + `widescreen_hack`, HUD placement `hud`): polygons are
    drawn a second time on a display buffer, clipped `wide_margin_for()` columns (86 for 16:9,
    192 for 21:9) beyond the render window; clears and the
    host's frame writes go to both. The game culls generously: the sides are full of world. During a race (RAM 0x78 = 1)
    the 2D polygons (depth test off, render reg 0x14 bit 0x20, or depth 0) in the outer thirds move to the edges by
    margin x spread. Margin 0 leaves MAME's path untouched: the comparison run (28 pictures to frame 6000, module,
    static) is 100 % identical to MAME after the change; with 16:9 the 4:3 middle is identical too (99.98 % in one
    picture: polygons crossing the old edge are rasterized from the wider clip). Headless switches `WIDE=<columns>`,
    `HUD=<spread>`.
  - Force feedback (14 Dec, `src/machine/zeus2_telemetry.*` -> `Telemetry` -> FfbModern, as USA / World): see
    "Exotica force feedback" below. Headless `TLOG=<every>[,<from>]` prints telemetry and FfbModern's output.
  - Force feedback strength of its own (14 Dec): `[ffb] strength_exotica` and a fourth slider on the Force feedback page
    (before, Exotica silently used USA's: `S.ffb.game` was not set for it).
  - Cabinet outputs (14 Dec, Outputs page, as the V-Unit games): `Outputs::start(cfg, names, count)` takes a game's own
    list; Exotica sends MAME's crusnexo names - `lamp0..7`, `digit0..6` (the tachometer's digits, 4-6 used), `led0..31`
    (its LEDs, 0-23 used) - and `WHEEL MOTOR`, game name `crusnexo` unless another is set. Checked over the network
    output: `mame_start = crusnexo`, the digits and LEDs change through a race.
  - Transparent texture edges (14 Dec): MAME drops a pixel when any of the four filtered texels is the transparent
    colour, which cuts one texel off every transparent edge (on the right and bottom, several pixels where magnified) and
    left the car select's data (a 2-texel-stroke font, 7-row glyphs drawn 6 pixels high) unreadable, in MAME as here.
    Now (zeus2.cpp render_poly_8bit, kZeusFrag alike) such a pixel is drawn when the texel under the sample is opaque or
    the opaque texels' filter weights reach 0.4, in their colour; of the variants tried (half, a quarter, any, texel
    under the sample alone, rounded) only this reads every character right. MAME comparison of the attract run since:
    frames up to 1200 still 100 %, later ones 95-99 %, the differences only at transparent edges. The dark purple boxes
    around the logos and lamp glows are the game's own colour (palette entry 1 = RGB555 0x0401, (8,0,8), index 0 being
    the transparent one), drawn the same in MAME - not a missing transparency.
  - Near-black boxes (14 Dec): the Exotica logo palette has no true black at all - its darkest entries are (8,0,8),
    (8,0,16), (8,8,8), (16,0,8): the art converter keeps every opaque colour off 0x0000, the transparent value - so the
    boxes around logos and the ground of additive lamp glows come out as a 3 % purple, invisible on the cabinet's tube.
    A global "true black" (every channel <= 12 shown as black) was tried and taken out the same day: near-black is
    real dark detail elsewhere - Exotica's night road (41 % of a race picture), Off
    Road's garage; USA and World pictures had none. A targeted version (Exotica's 2D overlays and additive
    blends) was built and taken out too: the user's decision is to leave the near-black as it is, no switch.
    Hong Kong's sky (14 Dec, user report "in China ist der gesamte Himmel schwarz"): the game clears every picture to
    (0,0,0) (SGRAM colour register) and draws its night panorama only from row 144 down, its darkest colour (8,0,8);
    above it only single clouds. MAME the same. So the black sky is the game's, and the line at row 144 is the same
    near-black purple against true black as the logo boxes. Left as it is (the user's decision above).
  - Green noise in the car select's floor (14 Dec, fixed): one block of 16 floor tiles (between the Corvette and the
    Hummer) was drawn with a green palette, in MAME as here. Cause, in the game's program: choosing MANUAL / AUTO starts a
    blink (2.4: D24C) that writes two palettes into the chosen item's object, 8 times 2 x 6 pictures = 96 pictures; the
    game leaves the transmission screen after about 70, the object's place (RAM 1B7EB) goes to a floor block, and the
    blink goes on writing there and leaves its last, green palette (36 colours on a texture of 55: green noise). Fixed by
    MidZeus2::fix_menu_blink (on; headless `NOBLINKFIX=1` = the program as it is, for MAME comparisons): hooks at the
    loop's head and after its first wait note the object's texture (+13h) and model (+11h) and end the blink once either
    has changed. Found by its words in all six versions (2.4 D24C, 2.0 D222, 1.6 D126, 1.3 E427, 1.0 E372 / E318).
    Pictures with and without it identical up to the car select, then only that block differs. Whether the cabinet shows
    the green too is not known (same program; a correction either way, as the user asked).
  - Corner light, the car select's floor darkening to the back (14 Dec, user report with a TeknoParrot picture): with
    gouraud shading on (render reg 0x40 bit 0x20000, the floor's 020204, the night roads' 024004) the 12-word quads carry
    one 16-bit intensity per corner in words 10-11, 0x200 = lit as the texture is. The floor runs from 0x1fc under the lamps
    to 4 at the back; Hong Kong's road reaches 0x376 (lamp pools, brighter than the texture). MAME ignores the words (its
    zeus2.cpp, master and every PR up to 14 Dec: regs 0x0a-0x0d and the light only logged), so the floor was lit to the
    back. Now zeus2_draw_quad passes the light as a fifth vertex value (light/z, interpolated as u/z), multiplied into the
    palette colour in the software path (render_poly_8bit, zeus2_write_pixel) and the GPU shader (GpuZeusVert.lpz); not on
    solid fills, RGB555 and alpha textures (none seen lit). zeus2_device::m_vertex_light (on; headless `NOLIGHT=1` = MAME's
    picture). Against the TeknoParrot picture the floor regions measure: back 8.6 (unlit 53, TeknoParrot 3.7), lamps
    71 / 64 (TeknoParrot 48 / 60); the rest is likely that picture's brightness, as no single factor fits both. The day
    tracks' roads use 0x40 = 000000 and are untouched. The scale 0x200 = 1 is inferred (the floor's largest value 0x1fc),
    not read from a document.
  - 21:9 margins (14 Dec, the user: "massive Probleme links und rechts bei 21:9", seen when driving the tracks): the
    object loop's screen test (2.4: 6880-689C) lets an object through only while it reaches into the 512 columns (left
    edge: the centre column 256 at 67D0, right: 511 at 67CE), so at 21:9 hills, trees and the castle were missing in the
    margins and the sky showed there. MidZeus2::find_wide_cull finds the test by its words (one hit in 2.4), and
    apply_wide_cull writes 256 + margin and 511 + 2 x margin there every frame while widescreen is on (the game's own
    values otherwise; headless `WIDE=<cols>` does it, `NOWCULL=1` not). 67D0 is also the centre of the 2D markers at
    C372, drawn over flagged cars only (none seen in a race). Strict run at 21:9: 0 blocks translated, but the module
    check counts 24 words "without a block" (the two data words written lie inside the code range); without
    widescreen 0. The attract's full-screen 2D panels (Club Exotica, the screens between races) covered only the 4:3
    middle with the 3D scene beside them: a picture in which one unblended 2D polygon covers the whole render window
    (zeus2_device::m_full2d_shown) is now shown 4:3, as the selection screens.
  - Aspect and resolution switched in the pause menu apply at once in Exotica (apply_live: margin to the object test,
    the CPU display buffer or the GPU pages, render_scale). The V-Unit games still take them at the next start: their
    margin is built into the program patches and the hooks chosen at reset, and the modules exist per margin.
  - Force feedback, air and landing (14 Dec, the user: "In der Luft hat man noch Widerstand, Aufprall macht nichts bei
    Landung"). Exotica's telemetry saw a jump as airborne for 1-3 frames only: over a crest the game still finds the
    ground polygon under the wheels, but the suspension reads +100 (on the ground -35..+24) for the whole flight. A wheel
    now counts as in the air with that too (Hong Kong: 15 frames). FfbModern: in the air the steering force, centring,
    damper, ground and tyre effects fade out completely (they kept 10 %, the damper all); the landing grows with the
    time in the air (a hop light, from half a second a slam: a slow 8 Hz knock, a quicker one on top, a push to the side
    of the front wheel that hit first, the ground's effects held down for a moment). All four games.
  - Replacement textures per game (14 Dec): replace_textures_usa / _world / _offroad (an older ini's replace_textures
    stands for all three), three switches on the Video page. Exotica has no texture replacement.
  - Research of differences from the original (14 Dec, a read-only survey; not acted on yet): Cruis'n USA's default DIP
    0xf9bf clears bit 0x40, which the game's MOTION.ASM reads as "motion seat on" (MAME's default has it set), so the
    game talks to the absent motion controller; the V-Unit timer counts at 25 MHz where the C3x's internal timer runs at
    CLKIN/4 = 12.5 MHz (MAME's midzeus uses /4; in USA it only feeds a profiling value); the per-corner light covers
    12-word quads only, Exotica's 14-word quads (microcode 0x136) carry words 10-13 that are still ignored.
  - Level of detail (16 Dec): see the state of 16 December above (`apply_no_lod`).
  - Draw distance (17 Dec): done, see the state of 17 December above.
  - Shifter, DIP switches, Game settings (14 Dec, the user: "man muss einen Dip-Switch umschalten, damit man den
    Schalthebel bekommt"). The board reported the H shifter's four switches active low (an older MAME). With the
    polarity DIP switch off the game then sees all four gears at once, takes the shifter for wrongly wired and offers
    only AUTO on its TRANS SELECT screen. Now active high, as MAME's crusnexo (hshift_helper) and the cabinet: the game
    offers MANUAL (and preselects it), gears 1-4 work. Steering on that screen picks A or M. The attract run is still
    28 of 28 MAME-identical. The race script `drive1` now starts in MANUAL and stays in neutral; the old race comparison
    against `mamenewtest.exe` (built from a source that still had them active low) no longer applies to the race.
    The DIP switches are `[dip] switches_exotica`, default 0xFBFF: dedicated and sit down (the user: the force feedback
    needs both; MAME's default 0xFFFF is stand up, the headless tool keeps it) (MAME's DS1 list on the launcher's DIP page, given to the board at
    start; headless `--dips <hex>`). The operator adjustments are `[adjustments_exotica] adj_<n>`: the game's own
    numbers (each ADJUSTMENTS MENU entry loads its number before the routines D909 / D92A). They live in the
    timekeeper's RAM at 4n, four bytes with the highest first (`MidZeus2::adjustment` / `set_adjustment`), and the game
    program writes them before each start. Ranges and factory values come from the table at A106F1; the game puts a
    value out of range back at its start. Numbers: 1C free play, 1D first place free race, 1E difficulty, 1F initial
    time, 20 checkpoint bonus, 21 attract sounds, 22 initial entry, 23 minimum volume, 25 keypad, 26 manual trans
    disable, 27 KMH, 28 roadkill, 29 ending, 2A girls, 2B high score reset, 2F max credits, 30 multiplayer free race,
    31 wheel power. Pricing and calibration stay in the game's own menu. Not checked by clicking: the launcher pages
    themselves; checked headless: the gears and the transmission screen.
  - Headless test scripts: the masks of `--inputs` are hex (`SYSTEM 10` is the test switch, `IN1 100` gear 1).
  - Bezel (14 Dec, after the merge): `[video] bezel_exotica`, a fifth row on the launcher's bezel list; drawn by the
    OpenGL / Vulkan backend as for the other games (the software picture of Exotica has none).
  - Car shadows (14 Dec): the FIFO consumed the 12 words of direct command 0x38 without drawing them.
    Microcode 0x1ba sends one textured quad per car, using the current matrix and blend registers. The software
    and GPU paths now draw these through the usual polygon renderer and exclude them from HUD spread.
    Regression check: Exotica 2.4, calibrated NVRAM, fixed clock, no inputs. Check the cars at frame 3150,
    the truck at 3300 and the close-up at 3450. The first 20 samples at 150-frame intervals were unchanged.
    Also checked in a playable race (China, frame 2230, OpenGL 21:9 with HUD at the edges). The shadow code
    lives in MidV Recomp Launcher.exe. Rebuilding the ROM module alone cannot update the renderer.
  - Exotica selection screens: START outside a race selects the middle 4:3 view until RAM 0x78 signals the race.
    With scripted inputs in China, track / transmission / car were 4:3 at frames 1700 / 1840 / 1970,
    the race flag rose at 2116 and the countdown was wide. The two GPU pages start at rows 0 and 400
    even when row 0 is seen first. Sky polygons clearing depth are excluded from HUD spread.
    No intermittent flicker reproduced in the eleven sampled countdown frames. Check longer moving sequences.
  - Not done: with widescreen a few slivers of
    sky still show below the horizon at the far edge of 21:9 (14 Dec, after the object test below was widened; probably
    the ground pieces' own test; not seen in the review of every track on 17 December, after the sky band's fix), per-game settings in the
    launcher (the user plans a rework for more games), lamps/tachometer LEDs on screen, the
    "Play Exotica" button only checked in code, not clicked. Sound is not
    compared with MAME yet (RAM and timing being identical, the DSP's output should be). The launcher's ROM-folder
    browse title names only three zips.
  - Exotica force feedback: player car record at RAM 0x11400 (word addresses; the first race's place, `zeus2_player_car` finds the others): +00..02 position; +04..0C 3x3 matrix
    (column 0 the car's right, column 2 its front; heading atan2(M02, M00) grows to the right, Telemetry y_rot is its
    negative); +1E + 8 i five points (centre, RF, LF, LR, RR as USA): +0..2 position, +3 suspension (negative =
    compressed), +5 the same limited, +7 ground polygon (0 = in the air; polygon word +14 the surface: 0x300 road, 0x310
    roadside, 0x900 Mars ground); +4E front wheel angle (radians, + left); +53 mph; +5B collision state (7 car knock,
    1 spin with +5C the turn left); +61 gear; +62 rpm 0..47; +83..85 world velocity per frame; +9D flags (0x20 sliding,
    0x1 wheelspin, 0x400 shift). RAM 0x78 = 1 while a race runs. Wall and rail hits: a jump in the car-frame velocity
    above 12 a frame with no collision state (20 frames' quiet after a spin ends). Side of a road exit from which
    wheels left the road. Checked on Hong Kong (car knock, spins, rail scrapes, kerbs) and Mars (jumps, landings).
  - MAME source in `F:/mame` (the user's fork, upstream merged 14 December 2026, not built or pushed).

## How four other projects get more pictures a second (read on GitHub, 11 December 2026)

Read before any new work on 60 pictures a second. None of them is "uncapped" by running the game faster without
limit; three kinds:

| Project | Game logic | Extra pictures |
| --- | --- | --- |
| spacestate1/namco22-decompile (0.11.1) | unchanged, 59.9 Hz (the games run at 60 by themselves) | System 22: the finished picture shown again. System 23 host (`tc2/src/tc2_render.c`), above 100 a second only: the render list's entries (matrices) of frame N moved back towards N-1, paired by model / priority in list order, half a frame of delay |
| spita90/konami-viper-recomp (0.24.7) | unchanged, 29 a second; "60 fps is not realistic" without halving every constant | the game's own flush routine run again in a sandbox with each object's matrix part of the way (`runtime/interp.c`); pairing by the command after the matrix, 98 % paired; HUD, particles, textures at the game's rate; one game frame + a vsync of delay; taken out of one game (Xtrial) whose wheels jerked |
| mourix/VCThunder (0.5) | unchanged, 30 a second | all of the game's memory blended halfway to the tick before, the game's own draw run on it, memory put back (`src/drawreplay.c`); words matched by address; HUD, particles, water at 30; half a tick of delay; called "especially heavy" by its author |
| meathax/gauntletdarkleg | **changed to 60 while a level is played**: the game is delta-timed and waits for `g_minFieldsPerFrame` = 2 fields; the port writes 1 and doubles the emulated CPU clock (`runtime/game_rate.h`). Menus, demos, replays, netplay stay at 30; a governor goes back to 30 when the PC is too slow | above 60 and at 30: the scene graph read from the game's RAM, objects paired by node address, matrices blended, particles computed again from their age, HUD from the newer frame, one logic frame of delay (`runtime/scene/scene_interp.cpp`) |

What it means here:

- Only Gauntlet has native 60, and only because its game is delta-timed with one word that sets the rate. Cruis'n
  USA is built the same way: `FRAMRATE` (CUSA.ASM `MWAIT0`) is the minimum of vblanks per frame, and movement is
  scaled by `NFRAMES`. That is the withdrawn `smooth_frames` (PERFORMANCE.md, "Smooth frames"): it ran, and what broke
  was the process dispatcher (`NEXTPRC`, MPROC.ASM) counting every `SLEEP n` per game frame - countdown, texts and
  attract sequences twice as fast. Gauntlet names the same class of fault ("118 functions count fields") and solves
  it by keeping 60 to the levels and by its clock words. The open question for native 57.9 here is therefore
  narrow: make `SLEEP` and the other per-frame counters count vblanks, in the race only. World and Off Road Challenge:
  whether their loops have such a word is not looked up.
- Every interpolating project accepts what we tried to remove: HUD, particles and animated textures at the game's
  rate, unpaired objects not moved, a delay of half a frame to a frame, and a few per cent of objects not paired. Our
  `tween` is Viper's and VCThunder's method (the game's own draw routine run again); it is not behind them in kind.

## To continue

- The game's original 1994 source was moved from the repository's root to `original-source/` on 11 December 2026
  (the user: the file list on GitHub was too long). Older texts that say "the repository's root" mean that folder.

- The newest sources are in the main folder `F:\cruisin-usa-pc`, branch `main` (24 December 2026; its `pc/build`
  makes the package in `RELEASE`). `origin/main` and the GitHub release v0.6.0 are commit 1fb3375 of 23 December; the
  work of 24 December (online play, the starters) is merged into the local `main` and not pushed, not packaged, not
  released. It was made in the worktree `exotica-bremsstreifen-hochstart-b17241`, whose
  `pc/build` builds the programs and test tools in a few minutes.
- Build: `cmake -S pc -B pc/build -DCRUISN_ROMS=D:/Mame/roms -DCRUISN_MODULES="4.5;world-2.4;world-2.5;offroad-1.63"`
  (Zig 0.17.1 in `pc/third_party/zig`), then `cmake --build pc/build --config Release` (15 minutes the first time;
  a change to `midvunit.h`, the CPU cores or the headless tool makes the four modules again, 10 minutes). The package
  goes to `CRUISN_RELEASE_DIR`. A game program started from `pc/build/bin/Release` takes the modules of
  `pc/build/modules`; copied anywhere else it needs a `modules` folder beside it.
- Tests: `tools/ident/identity.sh` (translated code against the interpreters), `tools/ident/coverage.sh` (modules),
  `tools/mamecmp/compare.sh` (the picture against MAME's). A game program for a test gets its own ini (`--ini`:
  window, `[audio] volume = 0`, `[ffb] enabled = false`, `[game] rom_folder`).
- Shaders: after a change to `src/video/shader_src.h` run `python pc/tools/compile_shaders.py` (glslang in
  `F:\_ref\glslang_dl\bin`) so that Vulkan gets it too.

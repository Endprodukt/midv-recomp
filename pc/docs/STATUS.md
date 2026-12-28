# MidV Recomp: state and what is open

Short and current; the long accounts are in the other files of this folder (GRAPHICS.md, PERFORMANCE.md,
RECOMPILATION.md, WORLD_STATUS.md, OFFROAD_STATUS.md, CALSPEED.md, RUSH.md, RUSH2049.md, NETWORK.md, TEXTURES.md, LINUX.md). Remove what is done.

## State (28 December 2026)
- **Voice chat in the rooms and their games** (the user; branch `claude/pensive-darwin-cdb704`, not released): push to talk on any key or button (G), bound on the page
  itself, or by loudness; choice of microphone, volumes, mute, who speaks is shown; all of it under one folding line. Off by default. NETWORK.md, "Voice chat". Checked hidden
  with up to four programs in all eight games. Open: real microphones and headsets, two real homes, a real pad or wheel, a Steam Deck; no echo removal; no voice while a game loads (0.5 to 7 s).
- **Rush, The Rock: the car selection's lamps on the right buttons** (the user; not released). With Radio held the game blinks View 1
  and 2 while View 2 and 3 set something: "Blinking lamps on the right buttons" (Game settings; Modern on, Original off), RUSH.md.
  Checked headless in both games, with the modules of v0.8.2 too: no new ones needed (the hook lies at a function's start).
- **Rush 2049's music: 140 % by default instead of 200** (the user: "sehr laut"). New key `[audio] music_volume`; a saved 200 under the
  old key was the default and becomes 140, any other value stays. Not judged by ear.
- **Built 28 December, 12:24, not released** (version number still 0.8.2): RELEASE and the user's game folder hold main ca25a80 - the two points above, issues 23 and 24, less processor
  time, no 0.11 s pauses - with a new `exotica-2.4.dll` (the other modules as in v0.8.2). A release needs that module too, and Linux's. For the user's test.
- **Issue 24, Exotica: a finished tour wiped the scores and players' records** (not in v0.8.2, for the next release). The cabinet's own
  fault: after a race the game stores the checksum of its scores (2.4: 5CA8, the timekeeper's place 38h), and only then enters the
  tour's time in the ranking (5CCB). At the next start the sum is wrong and all is made anew (54A1), unless another race was driven
  with a PIN in between. The sum is stored again after that entry now (`MidZeus2::fix_tour_save`, always on, a hook, so Exotica needs its new
  module; headless `NOTOURFIX=1` is the game as it was). A save left wrong by an older version is still wiped at its next start.
  Checked headless: the tour's end forced in one race with a new player, then started again, with and without the correction.
  To repeat (from a save that has been started once, `--nvram`; from none the fault does not show): `AUTOPILOT=300 MENUWHEEL=16 ADJ=1C=1 POKE="EA=8C?78=1,EB=B?78=1,EC=100?78=1,5B5=100?EB=C,5B4=100?EB=C"`, 11,300 frames,
  `--save-nvram`. Versions before 2.4 not tried; no whole tour driven by hand.
- **Issue 23, World 1.3 / 2.4 from non-merged or split sets** (not in v0.8.2, for the next release): only `crusnwld.zip` was ever
  opened, so a version it does not hold was refused although `crusnwld13.zip` / `crusnwld24.zip` lay beside it. `MidVUnit::load_roms`
  takes the version's own zip now, `Settings::resolve_roms` accepts one of them without `crusnwld.zip`. Checked with sets cut from the
  merged one (2.5, 2.4, 1.3, each merged, non-merged, split, and 1.3 alone), the Windows program hidden; Linux built only.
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
- **All games lighter on the processor** (the user, 27 and 28 December; for the next release): against v0.8.2 Rush 18 %, The Rock 14 %, Rush
  2049 19 %, California Speed 10 %, USA 6 %, World 5 % less time a frame with the texture packs; Exotica (race) and Off Road as before; the same pictures
  (PERFORMANCE.md, the last two sections). The Rush games' sound board runs on a thread of its own (`rush_sound_thread`, `SideClock`). The program is compiled
  with the counts of a race in each game (`cmake/pgo.cmake`; `pc/third_party/pgo/midv.pgd`, not in git: **copy it into the main folder
  before a release build**, else the build is a plain one), and the Rush games' texture packs no longer cost 1 ms a picture. Taken over
  from `claude/game-performance-improvements-34c57f`; not in a package, not played by hand. Open: Linux has no such counts; the Surface.
- **The 0.11 s pauses in the Rush games and California Speed** (the user, 28 December; for the next release): the general pipelines are made at the start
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

## State (25 December 2026)
- **Pause always opens the game's menu** (the user, 25 December night: "in game sollen spiele immer das richtige
  spielmenue aufrufen, nicht unser fenster bitte (ausser man will das explizit, sollte eine option sein)"). The menu from
  the right edge came only in games started with Big Picture on; everybody else got the launcher's pages in a window. Now
  it is the pause menu of every game, all renderers, whatever `big_picture` says; the window is the switch "Pause menu as
  a window" on the launcher's Games page (`[game] pause_window`, off by default, an ini without the line too), with "Menu
  sounds" beside it. Its letters follow the window's height when that changes (`GameMenu::Impl::fit`: Alt+Enter; before,
  the size at the start stayed). Checked hidden: pictures of the menu in USA, World, Off Road, Exotica, California Speed, Rush, The
  Rock (CPU picture) and Rush 2049; the switch on; a window made larger and smaller before the pause (Vulkan pictures,
  OpenGL without a picture). It stood there at once instead of sliding in (the user, the same night): the first picture
  counted the whole time since the menu's last one, the race. A picture's step is now 1/30 s at most, the way in takes
  0.32 s (0.22 before); checked with pictures 1 to 22 of the menu in Rush (`--pause-shot-for <n>`, Seattle games).
- **Draw distance in the Rush games has no limit at 200 %** (the user: "du sagtest das rush nicht ueber 200% zeichnen
  kann?"): that was the wrong first measurement (RUSH2049.md). Counted again, the distances of the objects in the attract
  mode: every step up to 600 % brings more in all four programs (table in RUSH.md). Nothing is greyed out.
- **Fade in at the draw distance for San Francisco Rush, The Rock and Rush 2049** (both programs; the user, 25 December
  night: "haben wir das einfaden dort auch schon eingebaut in den rush spielen?" - "Ja, einbauen"). `distance_fade`,
  the switch the other games have (on in Modern, off in Original), now on the Rush games' Video page and in their pause
  menu, taken at once. Nothing more is drawn for it, within the cabinet's distance everything stays whole, at 100 %
  nothing fades: GRAPHICS.md, "The fade at the draw distance". California Speed has no draw distance and nothing that
  comes into view at one, so no switch there. Checked headless: the machine's memory the same to the byte with and
  without in all four Rush programs, OpenGL and Vulkan the same picture, California Speed's pictures as before; at the
  user's settings three runs each of Rush's demo: graphics card 4.8 ms a picture (4.9 without), late pictures 3 of
  2,697 (6 without). **Not looked at** by a person in motion.
- **Seen once, not explained** (25 December, 22:47): a hidden start of Rush stood before its first picture until it was
  stopped after 170 s; the last line it wrote was DirectInput's list of devices, before the game's program and the
  graphics card are set up. 20 starts since then were normal.
- **Package:** main 341c68e (the launcher entry below), RELEASE rebuilt 25 December 17:15 with all eleven modules; from
  a copy all seven game programs started hidden (0 blocks missing), the launcher's Games page and Big Picture pictured;
  `RELEASE\roms` untouched. Not pushed, no GitHub release, not copied to `D:\Recomps\MidwayVUnit`.
- **A pad's stick follows the Deadzone and Range sliders** (GitHub issue 16, "DeadZone Issue": v0.6 "seems to ignore my
  deadzone setting, especially in California Speed ... almost a quarter before the car moves, even if I set the deadzone
  to 0", fine in v0.5.1). An Xbox pad's left stick with nothing bound had a fixed 12 % and read neither slider, in every
  version; v0.6.0's stick curve (linearity 60, `stick_linearity`) then made what comes after those 12 % small, and
  California Speed has a dead zone of its own (measured headless, the car's heading with the wheel held: 130 of 128
  nothing, 132 turns). Together the car moved from 24.9 % of the travel (v0.5.1: about 15 %). Now `[analog]
  stick_deadzone` (12 as before) is that stick's own value, `steer_deadzone` stays a bound wheel's or stick's; the
  launcher's slider and graph show the one in use, "Range" holds for the pad's stick too. A file from before keeps the
  12 %, unless its slider had been moved with nothing bound: then that value is the stick's. At 0 % the car moves from
  14.6 % (linearity 60), with "Linear" from 3.2 %. Checked with the port's own code against old and new files and by
  pictures of the launcher; **not with a real pad**. The issue is still open, nothing was answered there.
- **Big Picture's own menu, with sounds** (the user, 25 December night: "Die Menues im Big Picture Mode muessen
  definitiv anders aussehen ... wie Menues in Videospielen, die fuer Konsole gemacht sind ... kommt von rechts ...
  Menue-Sounds, die ein bisschen zu der Aera passen"). launcher.cpp `draw_console`: the chosen game's settings (Start
  in the row of games) and the pause menu of a game started with Big Picture on are a panel that slides in from the
  right edge - first a list in heavy slanted letters (the pages, SAVE, SAVE FOR THIS GAME, DESKTOP MENU; in a game
  CONTINUE, RETURN TO ATTRACT, EXIT GAME), accept goes into a page, the panel grows to the left and shows one setting
  to a line: name left, value right, the line under the cursor lit; left / right change a value (held: faster),
  accept opens a list, back returns. The game's logo and the explanation of the line under the cursor (the launcher's
  "(?)" texts) stand on the left, the bar of buttons below. The pages' code is the launcher's, unchanged: its switches,
  sliders, lists, buttons and headings go through the small layer `ui::` (before `own_settings_note`), which draws
  them as such lines while `g_console` is set. The Controls page's four parts are Big Picture's own tabs under the title (`con_tabs`; first a line "Part", the user the
  same night: "mit Reitern bitte, fuer die Unteroptionen"): the cursor starts on the strip, left / right go through
  the tabs there, a pad's shoulder buttons (`MenuNav::prev` / `next`) or Q / E from anywhere on the page, a click
  takes one; the bar shows "LB RB / Q / E  Tab". Pictured hidden at 1280 x 800 and 1920 x 1080, switched by left /
  right and by the scripted shoulder buttons; not with a real pad.
  Both pause menus (the overlay `GameMenu::frame` and the window `pause_window_run`) use it when `big_picture` is set.
  **Sounds:** `launcher/menu_sound.h` makes six (move, value, select, back, open, start) by two-operator FM, the way
  the boards and consoles of the time made theirs - nothing from the games - and plays them with PlaySound; `[game]
  menu_sounds` (line "Menu sounds" in the panel's list), never from a hidden window. **Letters:** Segoe UI Black
  Italic for titles, Semibold for the lines; the games' own letters are game data and are not shipped (reading them
  from the user's ROMs at run time would be possible, not done). Pictured hidden at 1280 x 800 and 1920 x 1080: list,
  Video, Audio (a slider moved by the pad script, saved value checked), Controls' four parts, Game, DIP, Outputs,
  Online, an opened list, the Rush pause menu; the launcher's window unchanged. **Not checked:** with a real pad, on a
  real screen, the sounds by ear (the six were written to files and measured: 40 to 690 ms, peak 0.4 of full scale),
  the overlay pause menu (the test's is the window one). Tables (bindings, devices) and text fields are still
  ImGui's own inside the panel.
- **The Rush games, the user's second list** (25 December evening):
  - **High score table torn at 21:9:** the HUD's rule took effect behind the table (`demo_game` is set there too). It
    now goes by the game's own HUD word (`RushAddrs::hud_blit`, `Seattle::rush_hud`). Pictured at 21:9: table whole,
    demo race and real race (both tracks driven) with the HUD at the edges.
  - **Attract "not smooth":** the game's clock is right; the demo races ran at the board's plain speed while the
    picture was changed (wide, further, full detail) and gave a picture every 2 to 6 frames. `Seattle::run_frame`
    gives the demo races the race's board speed then: headless at the user's options 2.06 frames a picture (plain
    board), 2.02 with full rate set - a picture every second frame, as the board's attract mode.
    **Not the whole of it** (the user asked again): full rate gave the demo races four times the board's speed, and with
    one picture in two frames all of its work fell into the first - Rush 2049 23 ms, then 2 -, which missed its refresh:
    parts of the demo at two thirds of their speed. Four times only where every frame gets a picture now
    (`Seattle::every_picture`), twice in the count-down. At the user's settings, 3440 x 1440, hidden:
    2049's demo 187 late frames of 600 before, 6 now; Rush, The Rock and California Speed 16.67 ms a frame.
  - **The attract mode at 60 pictures a second** (the user: "warum zeigt Attract nur 30 und nicht 60"): with "Frame rate"
    at Full all four Seattle and Vegas games draw a picture every frame there too (`Seattle::every_picture`). The demo
    cars' way over speed times time is 1.00 at both rates in Rush and The Rock, California Speed's car is at the same places
    at the same frames; 2049 compared by its pictures only. Left at 30: the first 2.5 s of Rush's score tables (letters fly
    in by the picture), the count-down, the power-ups. Where this PC does not manage 60 (at 400 % draw distance busy
    places need 18 to 25 ms of the processor a picture) the program goes to 30 for half a minute, then twice as long
    (`Seattle::attract_half`, main_seattle_win.cpp; counted in recomp.log). User's settings, hidden: The Rock 1 late frame
    of 1,491, California Speed's demo 2, 2049's busiest 600 frames 188 before the rule, 2 with it.
    **Open:** the race has no such rule: where Rush 2049 needs 23 ms a picture in a race, it runs slower there.
  - **Stutter after the pause menu** (the user: "ins Pausemenue geht und dann wieder raus ... stottert"), two causes, both
    in all games: the graphics card goes to its lowest clocks in the menu (2017 to 315 MHz) and the first pictures took
    47 ms - `IVideoBackend::wake_gpu` gives it unseen work for up to 0.3 s before the game goes on (Vulkan only) -, and the
    sound went on with an empty buffer, slowed for some eight seconds - it waits until the wanted amount is there now
    (`AudioOut::clear`). After 18 s in the menu: 3 late frames, the longest 66 ms, before; none now. recomp.log says how the
    game went on after every pause (Seattle-board games). Test switch `--pause-for <menu frames>`.
    **Return to attract** out of a race ended Rush and The Rock with a crash in four of five tries: a word for the sound
    board that waited at the reset sent its boot loader to a wrong address (`Cage::control_w`). And 2.5 s of the power-up's
    sound were played after it (Seattle games, Exotica). Both corrected, both games run on into the next race.
    **Known:** Rush at 4x, 400 % and full detail is near this card's limit: when the card lowers its clocks by itself, single
    frames come late, pause or not.
  - **A piece of the map in the middle of the picture on track 1:** that map reaches further down than the others';
    its start straight and the cars' marks on it lay below the line the rule began at (voodoo_gpu.cpp, the HUD's
    rule: narrow things in the map's columns from line 100 up go with it). Pictured on track 1.
  - **Force feedback:** measured by replay at the user's strengths, engine was 0.46 % and road grain 0.27 % of the
    wheel, and the gear jolt never played with an H-pattern shifter (it waited for a gear while the stick was in
    neutral). ffb_modern.cpp, Rush games only: the jolt plays through neutral, engine and grain six times as strong
    (about 2.6 % and 1.7 %). **Not felt on a wheel.** Without code: strength 100 % with "Self-aligning torque" 50 %
    doubles every effect against the steering force.
  - **Cars cut away by the rays of light in track 1's tunnel** (the user: "im Tunnel, wo die Sonnenstrahlen von rechts
    kommen, stimmen die Effekte am Auto nicht"; "kann nicht authentisch sein"). Compared with MAME 0.289 itself: it cuts
    the cars away the same way, by the game's own drawing order (RUSH.md, "Whole cars in rays of light"). Corrected by a
    switch, on by default and in Modern, off in Original: the cars are drawn before the rays. Both games.
    Pictured in the hidden game program at the user's settings (21:9, Vulkan 4x), Rush, tunnel off and on; headless a whole
    race and the initials in each game with this switch and the colour's on, 15,000 frames, no block missing.
    **Left:** something see-through behind a ray (tyre smoke, a car fading in after a crash) can still be cut.
  - **The car's colour with View 3** on the car selection, San Francisco Rush and The Rock, single player only (RUSH.md,
    "The enhancements"; Game page, "View 3 changes the car's colour"). Headless: all eight colours and back in both
    games, the race in the chosen colour, whole games in strict modules without a missing block; two linked cabinets
    with View 3 pressed keep their colours; switched off, picture and memory are the same as before the change. In
    the hidden game program at 21:9: both games. **Not checked:** a real button; the texts that name a car by its colour ("... car wins")
    go by the cabinet's; tournament mode; replacement textures. Rush 2049 has the choice itself on View 1 ("PAINT",
    View 3 is "HANDLING"; linked cabinets can use it too) and was left as it is.
  - **Surround and a stereo mixer** (the user: "4.1 erlauben, aber auch einen Stereo-Mixer"; Audio page of the three Rush
    games, desktop, Big Picture and pause menu; `audio/surround.h`, RUSH.md "Speakers"). Output Stereo or Surround (5.1);
    a volume and a place between left and right for every speaker of the cabinet; Rush 2049's "Woofer: bass only".
    `[audio] surround`, `surround_lfe`, `woofer_bass_only`, `level_*`, `position_*`; in no preset. As it starts nothing
    changes: stereo is sample for sample the mix before (headless, all five runs, 0 frames differ), and California Speed
    does not go through it. Surround opens 5.1 only where Windows' playback device has six channels or more, else stereo;
    recomp.log says which. Checked: every channel on its own speaker (headless), the pages (hidden pictures), Rush and
    Rush 2049 in the hidden game program muted, with the fallback on this PC's two-channel device. **Not checked:** a
    5.1 device (that stream was never opened), anything by ear, the change between stereo and surround in the pause menu.
  - **Lamps by name:** `outputs/lamp_names.h` - Rush / The Rock ABORT, RADIO, VIEW 1-3, LEADER, WINNER; Rush 2049
    ABORT, RADIO, VIEW 1-3, LEADER; California Speed and Exotica START, VIEW 1-3 (Exotica MARQUEE 1-2) - sent
    beside MAME's `lampN`, which stay, so existing lamp files keep working. The user's MameHooker files in
    `D:\Mamehooker\ini\MAME` (sfrush, sfrushrk, sf2049, sf2049se, calspeed, crusnexo) got the named lines with the
    commands of the matching lampN lines; backups `*.bak-2026-12-25` beside them; sf2049se.ini, which had nothing
    mapped, is sf2049.ini's copy. Read from the game's network output in a hidden race (Rush): the named lines come
    beside lampN, ABORT and RADIO change with lamp3 and lamp4. **Not checked:** with MameHooker itself.
- **Bindings per family, Big Picture with versions and its own pages, Rush 2049 as the Special Edition** (the user,
  25 December evening; and: "unsere Aenderungen duerfen vorhandene Setups NICHT ueberschreiben"):
  - **Two sets of key and button bindings** (settings.h, "Two sets"): the Rush games' (San Francisco Rush, The Rock,
    Rush 2049) and the others' (the three Cruis'n games, Off Road Challenge, California Speed). What is bound in one
    game holds in its family at once. The common file has `[digital]` / `[gamepad]` (the Cruis'n family, as before) and
    `[digital_rush]` / `[gamepad_rush]`; `Settings::use_bindings_of(game)` makes `controls.key` / `.pad` the family's
    (launcher: `enter_own`; game: main_win.cpp before `load_game`). SAVE FOR THIS GAME keeps bindings in the game's
    own file only where they differ from the family's (`[own] bindings = true`); the Bindings tab says whose they are
    and offers a game's own to its family.
  - **What is set up stays**: a common file without a Rush set takes it from the first Rush game's own file (the only
    place a Rush game could be bound before - the user's `midvunit.rush.ini`: radio on 1, abort on A), else from the
    Cruis'n set. An own file from before carried a copy of all bindings as they were on the day it was saved; at
    first that copy stayed its game's own where it differed (the user's `midvunit.usa.ini` of 17 December and
    `midvunit.calspeed.ini` of 21 December), and the Bindings tab said "Cruis'n USA has keys and buttons of its
    own". **Changed the same night** (the user: "ergibt fuer mich keinen Sinn"; the general settings hold for all
    games of a family, only what is changed for a game and saved with SAVE FOR THIS GAME is that game's): only the
    mark `[own] bindings = true` makes bindings a game's own, the old copy is not read, the file is left as it is
    until that game is saved again. Pictured from copies of the user's files: USA and California Speed show the
    family's bindings, no file changed. Checked against copies of the user's four files: opening the launcher
    changes no file; a save adds the two Rush sections and `version_rush2049_chosen` to the common file and nothing
    else, the Rush own file loses only its copy of the bindings, the USA and California Speed files stay byte for byte.
  - **No start button in the Rush games** (the user: "sf rush hat in keinem der spiele einen start button"): the row is
    gone from their Bindings tab and nothing is bound to "start" in the Rush set (`rush_has_no_start`); the gas starts
    a game. Big Picture's "Game settings" is a pad's Start (whatever is bound to it) or the "pause" binding now.
  - **Rush 2049 starts as the Special Edition** (the user: "Standard sollte SE waehlen"): `version_2049` defaults to
    `sf2049se-1.00`; with no version chosen yet (`version_rush2049_chosen = false`) `resolve_roms` takes 1.04 where
    only `sf2049.zip` is there. A settings file from before names its version without that mark: it keeps it (the
    user's stays on 1.04 until the Special Edition is chosen).
  - **Big Picture: a game's versions under it** (`revisions_of`, Cruis'n World 2.5 / 2.4 / 1.3, Rush 2049 Special
    Edition / 1.04): up and down go through them, the marked one is the one accept starts - and the one the Game
    page's "Version" shows (`choose_revision`, used by both).
  - **Big Picture: the chosen game's settings inside it** (`draw_big_settings`; before, Start left the mode for the
    1120 x 760 window): the pages fill the screen on Big Picture's backdrop above its bar (move / select / back),
    without the Games and About pages. Everything in them goes by the window's height, not by the screen's scaling
    (`big_scale`: 600 lines of the menu's measure top to bottom, at least 960 across - a handheld's 1280 x 800 gets
    letters a third larger than the window's, 1080 lines nearly twice), in Segoe UI Semibold; fonts and style are
    made anew when the measure changes (`set_ui_scale`). A game started with Big Picture on has its pause menu in
    the same measure. The bar's hints shrink where the window is narrower than they are.
  - Checked hidden only: pictures at 1280 x 800, 1920 x 1080 (row with versions, a scripted "down" changes World's
    version; Start opens the pages), the pause menu of Rush at 1280 x 800. **Not checked: a real pad, a real screen,
    a handheld.**
- **The launcher for eight games, Big Picture, two ways to save** (the user, 25 December: "Pass mal den Launcher so an,
  wie du's fuer sinnvoll haeltst", "nur die Optionen", "umstellen zwischen unserem Menue und Big Picture Mode", then
  "icons deutlich groesser", "settings sollten auf start sein ... nur die game settings", "zwei knoepfe. Save und Save
  for this game"). In `launcher.cpp`:
  - **Games page** (was Home): the eight games as tiles with their logos and "ready" / "ROM set missing"; the chosen
    game's logo stands over the list of pages, one PLAY button starts it (the eight "Play ..." buttons are gone), and
    every page is that game's. A double click on a tile starts the game; with a pad, accept on a tile goes to PLAY.
  - **Only the chosen game's options**, in the launcher and in each game's pause menu (`shown()`): Video (texture
    filter, perspective, corners, display sync, cut-outs, scene depth, mouse: V-Unit games; fade-in: V-Unit and Exotica;
    shadows: not the Voodoo games; no dithering: the Voodoo games; clean sky: World; car depth: USA and World; draw
    distance: not California Speed, the Rush games from 100 % on; one bezel row, one replacement-texture switch, the
    game's own picture size), bindings (keypad: Exotica and Rush 2049; clutch, reverse, abort: the Rush games), force
    feedback (one strength; Roadside objects: USA and World; Kerb tug and Engine pulse at full revs: not Off Road;
    Impact kick and Understeer lightness: not the Rush games, which give no slip angle), outputs (the game's own
    names), Online (the chosen game, no combo). A hidden option keeps its value for the games that have it. The
    picture-tube look was checked on the shown window in Rush and Exotica: it works there and stays.
  - **Supersampling is off by default and in no preset** (the user: "absolut optional"): `supersampling = 1`, both
    preset buttons switch it off. A settings file that has it on keeps it (the user's own does).
  - **Big Picture** (`draw_big`): the games' logos as a row that slides left and right without an end over the
    launcher's picture, the game's name under it, a bar at the bottom with the pad's buttons and the keyboard's keys
    (left / right: choose, A / Enter: play, Start / Tab: the chosen game's settings, B / Esc: quit; each a button for
    the mouse too, the wheel moves the row). Borderless over the monitor, laid out from the window's height. BIG
    PICTURE in the menu opens it and makes it what the launcher opens as (`[game] big_picture`); Start opens the menu
    as that game's settings alone (no Games and About page; BACK or "back" on the list returns, FULL MENU leaves the
    mode). A game started from Big Picture opens the launcher again when it ends (main_win.cpp, the restart a room's
    game uses). Start is `Controls::MenuNav::menu`: the "start" or the "pause" binding.
  - **SAVE and SAVE FOR THIS GAME**, two buttons in the launcher and in the pause menu (the tick is gone). SAVE: for all
    games (since 26 December only what was changed, above). SAVE FOR THIS GAME: picture, sound, controls, force
    feedback and outputs into the game's own file (`midvunit.<game>.ini`). The launcher now shows a game's own settings
    where it has them (`enter_own` / `leave_own`; the common ones wait as text) and says so; leaving with changes saves
    each where it is from.
  - **Artwork**: the launcher's background is the user's new picture with the Rush cars (assets/launcher-background.png),
    the Endprodukt logo (assets/endprodukt-logo.png, made light for the dark ground from the user's black one) stands
    in Big Picture's right corner and on the About page.
  - Checked hidden only (pictures of every page for several games, the pause menus of Rush, USA and Exotica, scripted
    pad presses through tile -> PLAY and Big Picture -> Start -> back, both save buttons against private files).
    **Not checked: a real pad, the keyboard, Big Picture on the real screen, the return to Big Picture after a game.**
  - Found on the way, not changed: Off Road Challenge's telemetry gives the car's heading as its slip angle
    (`y_rot` absolute, `v_rot` 0), so the modern force feedback's aligning force there depends on the compass
    direction - probably a fault; docs/RUSH2049.md names a `RushEffects` class that does not exist.
- **San Francisco Rush 2049: Special Edition** (MAME `sf2049se`, the user: "Geh sicher dass wir special edition bei
  2049 Unterstuetzen"): the game's second version, chosen on the Game page ("Version"), module `sf2049se-1.00`, its
  own save, options, DIP value and address table; all of 1.04's features, tested as listed in RUSH2049.md ("The
  Special Edition"). The strict module no longer stops at an address without a mapping (the interpreter takes the
  exception; the Special Edition starts its game that way). **Open:** its 512x256 and 512x384 switches give a wrong
  picture in the game program (not offered in the launcher), no real wheel, no texture export run. The Tournament
  Edition (`sf2049te`) is not supported.
- **Count-down of the Rush games** (the user: "Das Einzaehlen bei San Francisco Rush ist nicht sauber"): with a picture
  every frame the count-down ran at twice its speed and the digits flashed twice as often; it is left at the game's
  rate now, in Rush, The Rock and both Rush 2049 (RUSH.md, "A picture every frame"). Checked by digit timelines in the
  headless tool and by the frame counts of the game programs; **not seen on the user's screen yet**.
- **Force feedback of the Rush games, the user's report** ("Ich konnte keinen Untergrund oder Motor oder schalten
  spueren"): the effects are made in all three games at about California Speed's size (headless, the force logged over
  races); the user's ini has `strength_rush = 50`, which halves them with the game's force, and engine and road are a
  trace by design. Nothing changed. (Corrected the same evening, "The Rush games, the user's second list" above:
  engine and grain were far below feeling, and the gear jolt did not play with an H-pattern shifter.)
- **The Rush games after the user's first evening** (25 December, the user's five points). **Slow from "4x" on:**
  Supersampling renders "4x" at 8x on the user's 1440 rows, and the Voodoo games' pixels are the dearest (RUSH.md,
  "Supersampling at the user's screen", with the figures): nothing capped, the Video page now shows the real scale, Rush
  2049's is counted with its own 480 rows (6x in place of 8x). Decided the same day: Supersampling is off by
  default and in no preset, for all games (the entry above). **Abort:** a binding of its own, "Abort (Rush)", End, no pad button; START still
  presses it while a game runs. Checked by script on the board's input (the car is put back on the road), **not with a
  real key**. **"Cannot scroll to all keypad keys":** the list scrolls to its end in the launcher and in the games' menu
  (hidden pictures: mouse wheel, d-pad, at 1120 x 760, 1280 x 960 and 3440 x 1440, with a copy of the user's settings);
  what looked cut off is Rush's and The Rock's menu, which listed only "Keypad 1" to "Keypad 4": four board inputs
  ("Track 1" to "Track 4" in MAME and in the switch test) that the cabinet has no buttons for (the user: "Rush hat
  sowas nicht"). They are bound to nothing now and the two games' menu lists no keypad; Exotica's and Rush 2049's
  keypad is listed whole, in the launcher and in their menus (pictures of 25 December). **Launcher
  for eight games:** ideas given, nothing built; known flaw: the eight Play buttons cover "About" in the list of pages.
  New test aids: `CRUISN_SCROLL` (page at its end), `CRUISN_NAV` (direction presses), `CRUISN_PAGE` / `CRUISN_TAB` in
  the games' menu too.
- **New game: San Francisco Rush 2049 (1.04, MAME `sf2049`)** (the user: "Nach dem Test 2049 mit rein. Gleiches Prozedere
  und ordentlich testen"). The Vegas board's Denver form as a third form of the Seattle class (RM7000, Voodoo 3, Denver
  sound board); the game's program recompiled into a strict module, **the sound board's program interpreted** (ADSP-2181:
  the translator was never run with one). Starter, launcher, rooms, game options, clean first-start save, keypad,
  selection by keys and d-pad, force feedback Original and Modern, widescreen with the HUD placement, draw distance, full
  detail, a picture every frame in the race, internal resolution, smooth colours, outputs, texture export and
  replacement. Addresses, figures and tests: docs/RUSH2049.md. With a picture every frame the game's waits for the
  vertical blank took nearly all of the processor's time; they are taken as one step now (same frame hashes).
  **Open:** no autopilot for this game (tests drive by input scripts: one track, one car), no real wheel, no screen, no
  picture comparison against MAME, the texture export covers one race. The Special Edition: above; `sf2049te` is
  another program and not supported. The texture replacement's messages say "California Speed:" for every Seattle game
  (`voodoo_texrepl.cpp`).
- **Two new games: San Francisco Rush (1.06) and San Francisco Rush The Rock (1.2)** (the user: "Vollstaendiger
  decomp. Alle Funktionen von MidV unterstuetzen, Optionen nicht vergessen, Link, Texture Export", "verbessertes FFB, das auf
  das Original aufbaut"). The Seattle board's sister (Flagstaff) with Atari's CAGE for the sound; both processors'
  programs recompiled into a module each, strict. Starters, launcher, rooms and links of two to four cabinets, all game
  options (The Rock's laps and difficulty per track too), selection by keys and d-pad, clutch and reverse, force feedback
  Original and Modern, widescreen with the HUD at the edges, draw distance to 600 %, full detail, a picture every frame in
  the race, internal resolution, bezel, outputs, texture export and replacement. Everything, with addresses, figures
  and tests: docs/RUSH.md. Tested hidden: 24,000 frames a game by autopilot without a missing block, with
  everything off and (The Rock 21,300 frames) with everything on; links of two and four; both renderers.
  **Not tested: a screen, a real wheel, pad or pedals, two PCs, every track to the finish.** The launcher's pictures and
  icons of both games are in, from the user's own logos and backgrounds (25 December).
  A first start needs no calibration and no second start (the user: "es muss mit einem sauberen NV-Run kommen"): a clean
  save with fixed wheel and pedal ranges and free play goes in before it, the launcher's options count at once, the
  power-up's wheel test is left out (RUSH.md, "First start"). Checked in both game programs without a save, and with
  older saves, two linked cabinets and the tests shown.
  Performance pass (25 December, the user: "damit sie auf lower end laufen"): the Voodoo's lookup rows, NCC tables,
  unused picture copies and the blended triangles' test; 8 to 13 % less machine time on slow cores, pictures the same,
  California Speed 5 %. The draw distance is what costs most, then the picture every frame (RUSH.md, "Performance").
- **California Speed**: what comes from the link waits outside the Ethernet chip while its buffers are short (NETWORK.md, "San
  Francisco Rush"); 6,000 frames without a link are as before, picture by picture.
- **In main and packaged, not pushed and not released** (the user, 25 December: "auf jeden Fall muss das auf Main und
  dann neu bauen"): main is the commit of this note (bindings, tabs, issue 16, tunnel, View 3, surround and mixer), `F:\cruisin-usa-pc\RELEASE` is rebuilt
  from it (25 December, evening) with all eleven modules (the main build's `CRUISN_MODULES` names
  `4.5;world-2.4;world-2.5;world-1.3;offroad-1.63;exotica-2.4;calspeed-2.1a;sfrush-1.06;sfrushrk-1.2;sf2049-1.04;sf2049se-1.00`).
  Checked from a copy of the package of 20:13: the eight games and the Special Edition started hidden and ran with their
  modules, no block missing. origin/main is still 88b7a66, GitHub's release still v0.6.0, `D:\Recomps\MidwayVUnit` holds the
  package of 25 December 17:15 (without what this note's commit names in brackets above, and without the evening's fixes).
  `RELEASE\roms` holds the three V-Unit sets only: the Rush games need their zips and CHD folders there, or the ROM
  folder set under Home. `pc/assets/version.h`: raise it at every release.
- **Cruis'n Exotica: pieces of mountain in Tibet's sky** (github issue 15, by a player; "sometimes", 4:3 too). Ours, not
  the board's: for the widescreen margins the sky band is drawn again one repeat to either side, and the repeat is
  measured from the band itself. Tibet's tiles are 254 to 259 columns wide, the measuring wanted them equal, found
  nothing - and the repeat of the track before stayed in use. After Las Vegas (2304 columns; the attract mode's first
  demo) or Atlantis (256) Tibet's mountains were drawn into its sky; after most others (1536) nothing showed. Hong Kong
  and Holland failed to measure as well, so they could show it too. Now (`zeus2_device::sky_period_update`, zeus2.cpp):
  a repeat that is not found again is dropped, Tibet's is found (1535 to 1536), and a copy is drawn only where it
  reaches past the band's ends, so the 4:3 middle is always the game's own.
  With it went a second fault nobody had reported: at 21:9 Tibet's band ends up to 28 columns short of the left edge,
  and a strip of old picture stood there for long stretches of the race.
  Checked hidden, v0.6.0 against this: Las Vegas' demo first, then Tibet - the report's picture in the old, not in the
  new, in the game program itself too (OpenGL 21:9, Vulkan 4:3). The other ten tracks and Tibet, 21:9, 77 pictures each,
  against a build without any copies: the 4:3 middle is the same to the pixel on all eleven. The old build changed it on
  seven of them - in Las Vegas visibly (other stars and hills over the game's own). Strips of old picture in the margins
  of Hong Kong went as well. Every race was driven for 65 seconds, not to the end; not seen on a real screen. In v0.7.0.

## State (24 December 2026)
- **Online play made dependable** (the user's report: Cruis'n World over the internet, the guest went to the selection
  alone, the host was not in the game; Esc closed the launcher too; two codes; "online muss wirklich benutzerfreundlich
  eingerichtet sein"). Cause, reproduced: the two PCs had different revisions of Cruis'n World (1.3 and 2.4) and the
  room did not pass the revision on. Now: the room carries the host's revision and every guest starts it; nobody goes
  alone (a connected game is waited for while it loads, a game that never connects ends and returns to the room);
  when a room's game ends the launcher comes back with the room, host and guests; one invite code; the pages
  **Online** (with a list of the rooms open in the own network) and **Local network** in place of "Network / Link";
  the router's port is held while the game runs (it was given back at once). All in NETWORK.md, "Online play made
  dependable". Tested hidden on one PC with two launchers for all five games; not on two real PCs, not over the
  internet, not on a real screen.
- **Virus scanners** (the user, VirusTotal on the 0.6.0 archive: 1 of 66, the files in it up to 5 of 69, learned
  guesses; Windows Defender here finds nothing): the starters no longer start the launcher suspended, and all programs
  carry version details (`assets/version.h`, now 0.6.1 - change it when a release is made). Not released, not scanned
  anew: whether the guesses change is open.
- Not released and not packaged: v0.6.0 on GitHub and the package in `RELEASE` are from before this work.

## State (23 December 2026)
- **v0.6.0 released** (23 December, commit 1fb3375, the user: "Neuer release bitte") as
  `MidV-Recomp-0.6-Windows-x64.zip`, 105 MB: everything below down to "v0.5.1 released" (linked play on weak lines
  with its notices, logs and the one start of an online room; the stick preset "Gamepad", known pads, selection by
  keys and d-pad; the C++ runtime inside the programs; California Speed's fields, wheel range and texture
  replacement; Cruis'n Exotica's black bars, flags, tyre marks and flag woman; the pause without a break). The archive
  is made as before: programs, modules, SDL3.dll, texts, recomplauncher.json and an empty `roms` folder. Tested from
  the unpacked archive, hidden: all five game programs start and end without a fault (Vulkan, pictures looked at), the
  setup check passes, the five V-Unit modules strict without a missing block. Not tested: on a screen, with a wheel,
  online between real PCs.
- **California Speed: a scene renderer, first stage** (23 December, the user: "Dann Szenen-Renderer fuer California
  Speed versuchen", after meathax/gauntletdarkleg). In the test tool only (`SCENECAP`): the game's objects, matrices
  and projection are captured, and every object point projected from them is the game's own value to the bit
  (602,052 corners over 153 pictures); a half-way pose made from two pictures lands 0.48 pixels on average from the
  game's own middle picture (86.7 % within 1/4 pixel). Drawing, materials, cars, shadows and HUD are not begun; nothing
  changed in the game program. docs/CALSPEED.md, "A scene renderer, first stage". **Set aside the same day** (the user,
  while the next stage was being begun: "bau das wieder aus. wir lassen das erstmal"): the begun code is out again, the
  capture switch stays in the test tool, what was found is in that section. Not to be taken up again unasked.
- **California Speed's program still has its names; Cruis'n Exotica's has none** (23 December, the user asked to
  check): the ELF files on California Speed's disk carry a symbol table, 1,740 functions and 738 variables, and the
  2.1a program in RAM is that code; `tools/calspeed_syms.py` lists them. Exotica's program ROMs are a bare image.
  docs/CALSPEED.md, "The program's own names". Nothing in the games was changed.
- **California Speed: the fields of Central Valley no longer change colour** (23 December, github issue 14). A fault of
  the Voodoo emulation (MAME's code, MAME shows it too): a new palette for the texture that was already set was not
  taken until another texture came in between, so two fields with different palettes drawn one after the other got the
  same colours, and the game's sorting by depth changed from picture to picture who followed whom. A palette write now
  marks the texture as changed (video/voodoo/voodoo.cpp, `ncc_w`). Checked hidden over 201 pictures in a row with both
  renderers and both rates: no jump left; the flags at the roller coaster have their own colours now (were all yellow);
  five other races unchanged to the pixel; running time unchanged. Not seen on a real screen. docs/CALSPEED.md,
  "Fields that change colour".
- **California Speed: the windsurfers' speed is the game's own** (23 December, github issue 13, the user: "jetzt sind
  die in sich zu schnell"). Measured, nothing changed: every such model gets 2 to 5 ticks per keyframe by lot when the
  track loads, 68 units per keyframe, with and without the picture every frame; MAME's tick is the same. The fastest
  are twice as fast as a racing car. docs/CALSPEED.md, same section.
- **ONLINE.md (until 27 December in the README): "Linking several PCs, step by step"** (23 December, the user: "eine Anleitung, wie man mehrere Cabinets oder
  das Netzwerk miteinander verbindet ... in einfachen, einzelnen Schritten"): three ways (same network, internet,
  PCs that always stand together), written from the launcher's page and the one-PC tests; not tried on several real PCs.
- **Selection screens: keys and the d-pad go one entry per press** (23 December; the user: "Keyboard- und D-Pad-Eingabe
  noch ein bisschen benutzerfreundlicher in den Menues ... analog muss genau so weiter funktionieren"). All five games
  choose track, car and gears by where the wheel stands, so a key held the wheel to one side and the choice ran to the
  end. Now, while such a screen is up, a press of steer left / right or of any pad's d-pad left / right goes one entry:
  a wheel that is not there turns at two of the cabinet's units a frame until the game's own "chosen" word changes and
  stays there (`input/wheel_steps.h`, `Controls::update`; each machine says which screen is up and what is chosen,
  `wheel_choice()` in midvunit.cpp, midzeus2.cpp, seattle.h - the words and how they were found are in the comments
  there). Held: again after 24 frames, then every 6 after the last change. At the end of a list nothing happens. Off
  Road Challenge's truck carousel gets a short push and waits for the next truck. As soon as the wheel or the stick
  moves by more than 6 % its position counts again, as before - nothing is detected or set for that. Switch:
  `[controls] menu_steps` (launcher: Controls > Bindings, below the list, "Selection screens: keys and d-pad go one
  entry per press"; on by default). While such a screen is up other actions bound to a d-pad's left / right rest (the
  default pad has the radio and view 2 there).
  Tested with the three test tools, which feed the same code (`--press left@F+D` / `right@...` in cruisn_headless, `STEP`
  lines in the input scripts of exotica_headless and calspeed_headless): one entry per press, both ways through the
  whole list, the ends, a held key, in Cruis'n USA 4.5 (track, gears, car), Cruis'n World 2.5 (track, car), Off Road
  Challenge 1.63 (truck, gears, track), Cruis'n Exotica 2.4 (track, gears, car), California Speed 2.1a (track, car,
  gears). Tried and taken out: a step that gets faster the further the wheel has gone - California Speed answers five
  frames late and took two entries. **Not tested: a real key or d-pad on the game's window** (hidden windows get no
  keys), the screens for the initials, other versions than those named (Cruis'n USA and World find their words by the
  code's form in every version; the other three games only in the version named - elsewhere the keys act as before).
  The launcher's checkbox is below the fold of the page and was not seen in a picture.
- **California Speed: the wheel reaches the whole range** (23 December, found with the above). The game program
  narrowed the wheel twice (to 1Eh..E3h instead of MAME's 10h..F0h): the last track of the selection, San Francisco
  (from E8h), could not be chosen with a wheel, and full lock was 12 % short in the race. Now the range is MAME's.
- **Linked play, second round** (23 December; the user: "alles Offene bearbeiten"). NETWORK.md has the figures. The
  room's start with four players in the four games that link four; "Connection interrupted" seen in a picture; the
  loading picture's course read from the hidden programs; the ping exact (a thread takes each datagram with its time,
  each datagram says how long the packet it confirms lay: a direct line reads 1 ms instead of 14 to 16, 40 ms each way
  80 instead of 100); the other cars smoothed in Cruis'n Exotica too (on the master: 30 % of the pictures without
  movement and 81 % with a wrong step on the bad line become 0.3 % and 3.5 %); California Speed measured and left as it
  is (the game moves the cars on itself, a longer hold gave nothing). Cruis'n Exotica's program keeps the game's pace
  with `--shot` and `--frames` together, as California Speed's (a linked test ran four times too fast when the hidden
  window's VSync did not hold it back).
- **Linked play on weak lines, what the players are told, logs** (23 December; the user: "moeglichst fluessig und stabil
  auch bei schwachen Leitungen ... alle Nutzer muessen immer wissen was gerade passiert ... wir braeuchten logs"). The
  account with its figures is in NETWORK.md, "Weak lines, what the players are told, the logs". In short:
  - The other players' cars are smoothed in Cruis'n USA and Cruis'n World (`[network] smooth`, Modern on, Original off;
    `machine/link_smooth.cpp`): on the test's line with 80 ms, 60 ms jitter and 5 % loss the share of reads with a jump
    of the other car falls in Cruis'n USA from 49 / 47 % to 0.4 / 0.9 % (host / guest). Not for Off Road Challenge (its
    packets carry no places). Cruis'n Exotica and California Speed: the entry above.
  - Notices over the game in all five games (connecting, joined, left, host not reached, connection interrupted, weak
    connection with ping and loss), switched by `notices` (online, on) and `notices_lan` (local network, off: the user),
    `show_ping` for the ping all the time.
  - The launcher's room says what is happening in one line and shows each guest's ping with a word for it.
  - A game started from an online room goes to its selection for everyone (`auto_start`; the user: "als haette man
    Start gedrueckt", online only - the local network starts as in the arcade): the loading picture stays ("GAME STARTING -
    GET READY"), the games tell each other when their attract mode runs, then coins and START are pressed for all.
    Both sides in the selection together in all five games, two game programs each.
  - `recomp.log` begins each start with the system and the settings and gets a line with the place when the program
    crashes (the build's `.map` file, kept in the build folder, resolves it); `network.log` has ping and loss every ten
    seconds; "Save a report file" on the Network page writes `midv-report.txt` without addresses and invite codes.
  - **Not tested: the real internet, two PCs, people.** All of it ran on one PC against the test's bad line. The loading
    picture of the start for all was not seen on a screen (read from the hidden programs' pictures, the entry above).
- **Where the time goes in Cruis'n Exotica and California Speed, measured again** (23 December, the user's settings: 4x,
  supersampling 2, 21:9, draw distance 400, no_lod; hidden, OpenGL). Cruis'n Exotica: 4.1 ms of machine a frame, a large
  reserve - main CPU 57 % of the samples (the Zeus drawing path 23 % of all), sound CPU 15.5 %; nothing there that would
  be felt. California Speed: 6.9 ms on average, in the race 1572 frames at 4 to 8 ms, 1900 at 8 to 12, 357 at 12 to
  16.6, 3 above (longest 31 ms) - little reserve with "Frame rate" at Full. The Voodoo's register-write path is
  about 35 % of the machine, the game's code the rest: the split of 19 December, where the write path and the recompiler
  were tried and gave nothing. No change made. What is left for California Speed is the larger job named then (the GPU
  renderer's work on its own thread); a slower PC sets "Frame rate" to Arcade.
- **Stick steering preset "Gamepad", for all five games** (22 December; the user: "ein besseres analog stick preset fuer
  controller user", with a picture of another project's stick-to-wheel curve: nothing for 120 ms, then a straight ramp to
  full lock at 270 ms). Ours had no time behaviour at all: the stick's position was the wheel's in the same frame, straight
  (linearity 100). New defaults for a stick, a wheel stays 1:1: linearity 60 (exponent 1.8: finer near the centre) and
  `stick_smoothing = 70` - the wheel follows the stick at a limited speed, 70 ms from the centre to full lock at a full
  push, back towards the centre twice as fast, no dead time (`stick_follow`, controls.cpp). Launcher, Controls > Analog:
  "Smoothing" slider, the buttons "Defaults: Gamepad" and "Linear" (the stick as before). An ini from before whose stick was
  untouched (linearity 100, sensitivity 100, no stick_smoothing line) gets the preset's linearity. One `Controls` for all
  five game programs. Not done on purpose: steering that gets weaker with speed (common in simulations) - these games are
  made for the full lock at any speed. **Not driven: no gamepad on the test PC** - the curve and the 70 ms are from
  reading what other racing games do, the user has to judge them.
- **Known pads laid out by SDL's list** (22 December; the user: "uebernehme die Liste mit den ganzen controllern um die
  Belegung zu automatisieren"). A pad Windows reads as a plain joystick (DirectInput) is looked up by its USB ids in SDL's
  list of pads - 309 entries inside SDL3.dll 3.4.10, more from a `gamecontrollerdb.txt` (the community's file, SDL's
  format) put beside the program - and read as an Xbox pad (`Dev::mapped`, `pad_map` in devices.cpp, `sdl_pads::mapping_for`):
  base "XInput", so the Xbox pad's default bindings are its, the left stick steers unbound. `[controls] known_pads`
  (launcher, Controllers: "Lay out known pads as Xbox pads"; default on; off: the pad under its own axis and button numbers
  as before - bindings made to such a pad before need that or binding again). Wheels, PlayStation pads and what SDL3 reads
  itself are not touched. Checked with test entries for two attached devices: listed as Xbox layouts by the entry's name,
  not without the entry, not with the switch off; the user's wheel, pedals and shifter are listed as before. **The reading
  of buttons, axes and hat through such a layout was not tried: no such pad here.**
- **The programs ended without a word on a PC with an old Visual C++ runtime; the runtime is inside them now**
  (23 December; the user's Surface Pro 7, solved there by installing the current runtime). The package never carried
  the runtime, and a program of this compiler (19.44) needs 14.40 or newer: with 14.30 beside it the launcher ends with
  0xC0000005 (reproduced), the new one starts. CMakeLists.txt, `CMAKE_MSVC_RUNTIME_LIBRARY`. GitHub's v0.5.1 still has
  the fault. The launcher also says so now when OpenGL 3 is missing instead of ending silently (that message was not
  seen on a PC without OpenGL).
- **Off Road Challenge: a linked start could hang on a bad line** (23 December; host in "Waiting for challengers", guest
  at the line). A state sent in one packet only was passed over when the next arrived with it; not any more. All five
  games were driven linked as game programs on this PC, on a good and a simulated bad line: NETWORK.md, "All five game
  programs in a linked race". Two PCs, a real line and a finish are still untried.
- **Linked play: short numbered packets, datagrams beside TCP** (22 December; the user: "moeglichst fluessig mit moeglichst
  schlechten Umstaenden", all five games). NETWORK.md, "The second way". Loss on the line no longer holds the link up for
  300 ms and more; the upload is a fraction. Works with a 0.5.1 game on the other side (then as before). Later the
  same day: TCP only for what datagrams do not bring in time, extra copies by the measured loss. Game programs on a bad
  line (50 ms, 30 ms jitter, 2 % loss, a model): Cruis'n Exotica's longest pauses 311 to 484 ms before, 90 to 246 ms now.
  **Not played, not over a real line; California Speed raced linked with the
  test tools (bad line 48 to 147 ms instead of 311 to 389), its game program only connected; Off Road Challenge showed three
  pauses of about 800 ms at both ends at once, not looked into.**
- **California Speed: texture export corrected, upscaled pack** (22 / 23 December; the user: "exportiere ... die California
  speed Texturen mach den upscale wie bei den anderen"). Textures smaller than 256 were exported and replaced from the
  wrong memory; fixed. 1,152 pictures exported, 1,089 upscaled into `textures/calspeed/replace/pack.ctp` (BC7, 362 MB of
  graphics memory; loader in voodoo_texrepl.cpp, builder tools/texpack/mkpack_cs.py). TEXTURES.md, "California Speed".
  **The export is not proven complete (no control run; endings, high-score entry, service menu not visited); 63 palette
  variants of one car texture stay the game's; not looked at on the real screen.** The pack is in RELEASE and in the
  user's folder, not in a GitHub release.
- **Pictures in between by a copy half a step ahead: tried and taken out again** (22 December; the user after driving USA and
  World: "das bringt überhaupt nichts. wieder raus"). The code and its account (GRAPHICS.md, "The half step ahead") are
  in commit c29858b. What the drive's recomp.log showed and no hidden test had: on the screen, at 21:9, OpenGL, VSync, only
  2,157 pictures were presented for 2,804 game frames (USA) and 1,302 for 1,732 (World), about 44 a second, unevenly;
  without the option more are presented than frames made (1,819 for 1,789, 3,498 for 3,395), hidden with it as well. The
  cause was not looked for (presents that wait longer than a refresh; the graphics card's load is nearly twice as high).
- **Cruis'n World 1.3: the longer 1/z table is found again at a restart** (22 December). `reset()` looked for its address in
  RAM word 0x4D, which is version 2.4's: in 1.3 the old table was never cleared, and each return to the title took another
  22,000 words of free ROM space (at 21:9, 400 %). The word is read from the program now (`world_z_table_ptr`): the same
  place after every restart in 1.3 and 2.4.
- Not a fault: a picture saved with `--shot` has the demo's last picture beside the 4:3 screens. The window does not: menus
  are shown cut to 4:3 (`set_pillarbox`).
- **Cruis'n Exotica: black bars flashing up, see-through flags, the shadow in the car selection, frame by frame**
  (22 December; the user's drive in Korea: "kurz einblitzende schwarze streifen und formen", "viele scheinen zu anderen
  autos hinzuziehen", flags see-through, the shadow in the selection "ploppt auf", no way to go frame by frame). On
  main and in RELEASE (22 December), launcher and `exotica-2.4.dll` together: with an older module the game stops.
  - The black bars: shadows of cars far ahead, with `no_lod` only. It had taken the game's limit of 12,000 away, and the
    shadow's corners go to the Zeus as 16-bit integers: beyond 32,767 a shadow came out near the camera (dark shapes on
    road and grass), and at the edge itself some corners wrapped and some did not - a bar over the whole width, in the
    sky too, for one or two pictures. The limit is 32,000 now (`MidZeus2::apply_no_lod`; the module must be made anew),
    and a shadow whose corners lie more than half the range apart is not drawn (`zeus2_draw_direct_quad`). Every track
    had cars beyond the range. Every picture of a Korea race (2,100 to 5,500), played build against this one: bars in the
    old, none in the new; eleven tracks, 9,000 pictures each: no shadow or tyre mark longer than a car.
  - Shadows of cars far to the side: the game's check knows only the distance ahead, so a car more than 32,000 to the
    side, but less ahead, had its shadow at a wrong place, near the player too. A hook at that check (`shadow_hook`, 2.4:
    6BD9, `no_lod` only) works out the car's place as the camera has it and calls it too far ahead; the game leaves the
    shadow out itself. 6 (Alaska) to 343 (Sahara) such car-pictures a race; Sahara 5160 to 5295 and Mars 7570 to 7700
    before and after: only those small patches go.
  - Flags and other moving objects nearly see-through: with `distance_fade`, an object whose model changed while it
    faded in was forgotten and stayed as thin as it was. It is known by its own flag and weights now
    (`apply_distance_fade`). 2 to 148 objects a race on all eleven tracks (most in Hong Kong and on Mars).
  - The car selection: the game itself draws the chosen car's shadow, from the moment it is chosen (RAM 0x74 = 3).
    Modern shadows leave it out there (`zeus2_device::m_car_chosen`); "Original" keeps it.
  - Frame by frame, as the V-Unit games have it (it never was in Exotica): the Pause key holds and lets go, F10 the next
    picture, F12 saves it (names with milliseconds now). California Speed does not have it.
  - The upright edge in Korea's mountains is the game's: each 256-column panel is drawn from column 2 to 254, so four
    columns are missing at every joint (the panels in the ROM fit). Not changed.
  Tested: 4:3 as the board, 21:9 at 400 %, and full detail with shadows off: 150 of 150 pictures each as before. Game
  program, hidden, OpenGL 2x 21:9, with a new module: flags, selection, stepping. Vulkan not run.
- **Cruis'n Exotica: tyre marks thrown to the screen edges, the flag woman behind her box** (21 December, evening; the
  user: at 21:9 two more skid marks left and right of the car on a wheelie start, black bars coming into the picture
  in Korea; then: the dark box around the flag woman is the cabinet's, but she belongs in front of it, with a photo of
  a cabinet). On main (0ab7c90) and in RELEASE since 22 December 07:15; after v0.5.1, not in a release. The main
  build with RELEASE's module gives the worktree's pictures (Alaska, 21:9, 33 of 33); the drive is the user's to do.
  - Tyre marks: the game draws them without the depth test (microcode 0x136, texture ED400, blended, reg 0x15 = 7FF),
    and "HUD at the edges" took every polygon without the depth test for the HUD: a mark's pieces in the outer thirds
    of the 4:3 picture moved out by the margin - beside the car on a wheelie, as dark bars at the edge whenever a car
    braked or slid. Every track: 350 to 3,450 pieces a race on ten of the eleven tracks (none in Atlantis), 0 after.
    A polygon of the 2D layer now has every corner at one depth (`zeus2_poly_extra_data::hud_candidate`: the HUD and
    panels at 0, the fade at its own); the marks run into the distance. The HUD is placed as before (the same count of
    its polygons moved on every track: 124,262 to 174,004 a race).
  - The flag woman: her box (a solid blended quad) is drawn after her at her own depth with render reg 0x15 = FF. MAME
    reads reg 0x15 as a floor under the depth, which does nothing there, so the box darkened her too. The game sets
    0xFF or 0x7FF on its blended polygons (glass, water, objects fading in, the HUD's fade): read as an offset that
    moves the polygon back, the box lies behind her - `zeus2_device::m_depth_bias` (on; headless `NODBIAS=1` = MAME's
    reading). Side effect, not checked against a cabinet: a blended polygon now loses against an opaque one at nearly
    its own depth - hairlines at windscreen frames, the water's edge at a shore moves by a pixel or two (201 of 450
    attract pictures differ, most by under 750 pixels; the largest in-race difference away from the start 2,378).
  Tested headless (JIT, the user's settings: 21:9, HUD at the edges, draw distance 400 %, no_lod, modern shadows), the
  eleven tracks for 9,000 pictures each with wheelies and braking; 4:3 with `NODBIAS=1`: 135 of 135 pictures as the
  released build. Game program, hidden, OpenGL 2x 21:9: the marks behind the wheels on Alaska, the woman in front of
  her box in Korea. Not run: Vulkan, 16:9 (the same code).
- **After v0.5.1, in v0.6.0**: the pause menu opens and closes without a break in all games (Vulkan draws it itself, the
  force feedback is opened again only after a change); California Speed's moving scenery (the windsurfers of Monterey Bay) moves in
  every picture; a race started with the gas steers as one started with START. CALSPEED.md "The pause without a break".
  To be tried by the user: fullscreen at 3440x1440, the real wheel. `--hidden` really hides the window now.
- **v0.5.1 released** (21 December, commit 5384dd3) as `MidV-Recomp-0.5.1-Windows-x64.zip`, 105 MB: the two entries
  below. Tested from the unpacked archive: all five games start, the V-Unit modules strict without misses.
- **Cruis'n Exotica twice as fast in the machine** (21 December; PERFORMANCE.md "Exotica without the board's
  rasteriser"): with OpenGL or Vulkan the board's rasteriser draws nothing once the power-up's tests are over; 6000
  frames at the user's settings 50.7 -> 24.5 s unpaced, the machine 47.1 -> 20.8 s. 260 pictures identical, the game's
  RAM identical.
- **California Speed: HUD at the edges from the first picture of a linked race** (21 December; CALSPEED.md "The HUD at
  the start of a linked race").
- **v0.5.0 released** (20 December, commit c39d086) as `MidV-Recomp-0.5-Windows-x64.zip`, 105 MB, five games. The archive is
  made of the programs, modules, texts and recomplauncher.json only, with an empty `roms` folder.
- **Online play is open for testing** (20 December, the user's decision; NETWORK.md "The page"): the launcher's Network /
  Link page says so in its notice and has "Write feedback on GitHub" (a prepared issue, opened in the browser; nothing
  of the PC goes into the address but the build's date). Checked with two hidden launchers on one PC: room opened for
  California Speed, joined by invite code, started by the host, both games linked. Open: the other four games started
  from a room, several real PCs, real internet lines. `[network] upnp = false` now also holds for the launcher's room
  (it asked the router all the same). `CRUISN_SHOT=<png>` (testing aid, with `CRUISN_PAGE`): the launcher's page as a
  picture, its window never shown.
- **README for five games**, with pictures of Cruis'n Exotica and California Speed; badge and links go to the project's
  page at RecompLauncher (recomplauncher.com/game/midv-recomp). Seen while making them, not looked into: at the start
  of a Cruis'n Exotica race the flag woman stands in a faint dark box (Vulkan, modern shadows, 16:9) - the box is the
  cabinet's, she belongs in front of it: the entry above.
- **California Speed linked with four cabinets** (20 December, NETWORK.md "Four cabinets"): tested on one PC; corrected:
  from three cabinets on, games started together mixed up their senders. In RELEASE since 20 December.
  The start of a race holds over a bad line now (simulated; 21 of 23 starts, NETWORK.md "The start of a race over the
  internet"): START goes through the host, the game waits longer for answers. Open: several PCs, the finish of a linked
  race, who joins late over a very bad line (2 to 5 % lost) can still be left out or stop; the host needs 6.5 Mbit/s up
  for four, two thirds of it padding.
- **California Speed: no_lod keeps the cars' full model at any distance again** (20 December, the user's wish; off = the
  game's own levels; CALSPEED.md "Shadows without cars, ..."). In RELEASE, with the user's icon. Seen once: a
  hidden test run ended at once without a line in recomp.log, right after the build; seven more runs were normal.
- **California Speed: distant cars whole, the flag woman at the wide picture's edge, engine softer, grip lost felt** (19
  December, evening; CALSPEED.md "Shadows without cars, ..."). In RELEASE. Open: the new
  strengths are not felt on a real wheel yet.
- **California Speed: race recognised on all 14 tracks, fuller force feedback** (19 December; CALSPEED.md "Force feedback, the
  fuller set"): six tracks had no Modern force feedback and 30 pictures a second for all or much of the race; grass,
  rough ground, gravel and water told apart; engine, gear changes, road grain, braking, walls, landings. In RELEASE
  since 19 Dec. Open: not felt on a real wheel; the other games could have the same effects.
- **California Speed, the user's faults of 19 December** (CALSPEED.md "Faults after the first long drive"): coloured
  shadows of distant cars, lines over trees, the trembling sky, crashed opponents moving in jerks, open sides on
  the initials / records / track selection, the force feedback running on 3.8 s after the finish. In RELEASE
  since 19 Dec. Open: the force feedback's end on a real wheel; a rest of the sky's trembling (about
  0.15 arcade pixels).
- **California Speed's performance gone through** (the user: "echt schlecht"; CALSPEED.md "Performance"). Three faults
  corrected: the GPU renderer's list of blended triangles was never emptied (frames of 30 to 84 ms, more the longer the
  game ran); a race continued after "out of time" was not known as a race (no overclock: 19 to 26 pictures a second, HUD
  in the middle, no Modern force feedback; `Seattle::racing`); the widescreen's margins cost the Voodoo's time (one race
  picture in seven at 20 a second). Measured with the user's settings, two races: 8253 of 8253 pictures one refresh
  each, the machine's longest frame 17.4 ms. The game itself draws 30 pictures a second on the board, as in MAME
  (measured there too); `--perf` for California Speed. In RELEASE since 19 Dec.
- **California Speed: a picture every frame in the race** (the user: 60 frames at 21:9 and 4x; CALSPEED.md
  "A picture every frame"). `[game] calspeed_full_rate` (launcher: Game page, "Frame rate"; Modern and
  default on, Original off): while a race runs the board's CPU and Voodoo work four times as fast, the game's clock
  stays. Made possible by the MIPS recompiler: blocks go on by themselves inside a chunk, a way in only where a block
  begins, loads and stores without a call (a race frame at four times the clock 13.9 ms -> 7.7 ms). Checked hidden
  with the user's settings: 16723 of 16727 race pictures a frame apart over 36000 frames, the machine 7.7 ms on
  average, 99.9 % under 14.6 ms, the card 6.1 ms a picture; module against interpreter identical. A new module
  (`MIPS3_RC_ABI` 2): the package needs `calspeed-2.1a.dll` made by this build. In RELEASE since
  19 Dec and played by the user.
- **California Speed, the search for one more boost that is felt** (19 December 2026): none at the user's settings on this PC. 28700 frames of three races with one machine frame over 16.6 ms (in the power-up); the time of a race frame is spread - the module's code 37 %, the Voodoo's writes and reads 29 %, the rest sound, timers, present - and the four parts estimated at 6 to 25 % each were built or tried the same day: only the copy loop holds (4.1 % less machine time, `Seattle::fast_copy`, identical pictures, RAM and device traffic), the Voodoo's write path and the recompiler gave nothing and are out again, the GPU renderer's thread was not built (docs/CALSPEED.md, "Where a race frame's time goes"). New for the search: `--profile <from>,<to>` in the game program (samples with their callers, profiler.h) and recomp.log's count of race frames on a slower core (platform/cpu_cores.h; E cores: 1.78 times the time, Windows 11 never chose them in the tests).
- **Cruis'n Exotica's own picture rate measured** (the user: whether California Speed's way works for the other
  titles). `exotica_headless` with `FRAMELOG=<file>` (a line per frame: race flag, a number of the picture, the page
  shown, the player's car), the autopilot's race of 7833 frames: Exotica draws a picture every frame by itself (57.13
  Hz) - 98.8 % of the race's pictures stay one frame with the cabinet's settings. With the user's (no_lod, draw
  distance 400 %, 21:9, fade, modern shadows) 92.4 %: 556 pictures stay two frames, 487 of them in one stretch of
  1500 frames (about every second picture there, 30 a second). The car moves every frame also while a picture is
  held, and the race is as many frames long at any clock: the game follows the vblanks, not its pictures. Tried with
  the CPU's clock raised for the whole run (a line in `MidZeus2`, taken out again): twice 99.8 %, four times 100 %;
  the start-up and the screens before the race are then 600 frames shorter, so a real switch would act in the race
  only (RAM 78h), as California Speed's. Not built: Exotica has no overclock. The V-Unit games cannot gain this way
  (their governor shows a picture every second vblank and counts in pictures; "More pictures a second" below).
- **California Speed even at 60 Hz** (the user: stutter at 1x 21:9 Vulkan; CALSPEED.md "Stutter"): with VSync on a
  ~60 Hz display one game frame per refresh (the game 0.6 % slower, the sound with it); Vulkan waits until the last
  picture is on the display (VK_KHR_present_wait). Measured in fullscreen: 1763 of 1763 race pictures one refresh each
  (before: frames 10 and 22 ms apart in turn). Open: OpenGL in exclusive fullscreen still uneven (window / borderless
  even).
- **The open points of 18 Dec done** (the user: "mach jetzt bitte die offenen Punkte alle"):
  - **California Speed's game settings in the launcher** (docs/CALSPEED.md "Game options"): GAME and COIN OPTIONS of
    the service menu, `[adjustments_calspeed]`, written into the save's CMOS (Hamming record) before each start.
  - **California Speed linked** (docs/NETWORK.md "California Speed"): the widget board's SMC91C94 as MAME's, on the
    room's transport, up to four cabinets as the other games; each cabinet its own board serial (the game's Ethernet
    address comes from it - with MAME's serial on both boards the race never linked); frames handed to the chip at the
    receiver's picture, one picture of each sender per picture (92 % of the other car's updates one picture apart
    instead of 68 %). Two linked test tools and two linked game programs raced together ("1/2", "2/2", the other car
    marked P1); with delay up to 150 ms each way (a ping of 300 ms) still linked, from 200 ms the game's own start
    gives up. Not tried: two PCs, three or four cabinets. The launcher's Game page was not looked at.
  - **Cruis'n World 1.3** in the launcher's ROM version list, with its module (WORLD_STATUS.md).
- **California Speed, 18 Dec** (docs/CALSPEED.md): the service mode comes up about 8 s after TEST (it stayed grey:
  the wait for the beam's line never saw the line change between its two reads; a vRetrace read now takes 100 cycles,
  MAME 2). 4:3 pictures (menus, title, logos) have black margins in 16:9 / 21:9, after the gamma table (OpenGL and
  Vulkan; races identical). The race flag is `0x806E3EF4` (`0x800FA528` stayed 0): Modern force feedback, the HUD
  spread and the overclock now come on in a race. The game's wheel byte is sent inverted ("ffb ist invertiert").
  Modern's default draw distance 400 %.
- **Soft shadows prepared together** (18 Dec; docs/PERFORMANCE.md, last section): the shadow batches of a flush are
  announced and their masks made in 16 layers at once instead of three changes of render target a batch; in Vulkan a
  page's render pass stays open between its uses. Cruis'n World at 8x, 400 % draw distance, unpaced: OpenGL
  165 -> 202 frames a second, Vulkan 155 -> 200 (226 without shadows). 44 pictures identical to before in both
  renderers. Open: hard shadows (softness 0) take the old path, 160.
- **Both renderers gone through in all five games** (docs/PERFORMANCE.md, last section): California Speed drops
  hidden pixels before its shader (8x: 107 -> 123 frames a second unpaced in OpenGL, 113 -> 129 in Vulkan), the V-Unit
  games skip shadow batches that cover nothing (World 155 -> 165, Off Road 211 -> 219). All pictures identical before
  and after. OpenGL is ahead by 1 to 6 % except in California Speed (Vulkan by 5 %). Open: Exotica's depth floor;
  California Speed's render pass per draw in Vulkan.
- **California Speed in Vulkan without the copy** (docs/CALSPEED.md): a blended draw reads the page as its input
  attachment instead of a copy made before it; 8x race 19.6 -> 16.4 s in the present over 6000 frames, pictures identical.
- **California Speed, widescreen and upscaling fixed** (docs/CALSPEED.md "Widescreen fixes"): HUD at the edges in
  16:9 / 21:9 (it is drawn with the depth test "always"); the tyre tracks and dust no longer pushed into the margins
  as dark wedges; no seam lines on the map and selection screens at any scale, aspect, OpenGL and Vulkan; OpenGL's
  blended draws read the page in place (texture barrier) instead of copying it.
- **Force feedback came back in every game** (the user: "kein ffb mehr in den spielen"). Measured on the user's Fanatec
  ClubSport V2.5: Windows took the exclusive access away at the game program's third OpenGL picture (the driver
  warm-up); the wheel stayed "acquired", every force was refused with DIERR_NOTEXCLUSIVEACQUIRED (15047 of 15048), so
  nothing was felt. Not SDL3 (the same with SDL off). Now the effect thread marks a refused force and the main thread
  takes the wheel back every frame it is lost (`InputHub::ffb_recover`: exclusive again, effects started anew; a mutex
  between the two threads); also after Alt-Tab, sleep or another program. recomp.log: `force feedback: active on ...`
  at the start, `N forces sent, largest, refused, taken back` at the end (`InputHub::ffb_report`); `--list-devices`
  writes the start's result into devices.txt. Checked at 10 % strength: USA, World, California Speed 1 refused, 1
  taken back, then 9000-12000 forces without a refusal; Exotica took the wheel back too.
- **California Speed: sound program static, smooth colours** - the DCS2's ADSP-2115 from the module too (identical
  hashes against the interpreter); `[video] no_dither` (Modern) removes the Voodoo's dither pattern with the GPU
  renderer; the game calibrates pedals and wheel at every power-up by itself, nothing to add (docs/CALSPEED.md).
- **FFB: the engine revved on the start line, all four games** (Modern, new slider "Revving", ini `[ffb_modern] rev`,
  default 100). Built as the user's Linux / Windows loaders do it for Cruis'n Blast and The Fast and the Furious
  (`F:/LinuxLoader/src/loader/hardware/rawthrills/cruisnBlastFfb.c`, `F:/Windowsloader/src/hook/games/rawthrills_ffb.cpp`):
  standing or slow, the revs shake the wheel (12 Hz idling to 50 Hz at the top, more on the throttle), each rise of the
  revs jerks it to the left (up to 25 %), back as they settle; the rev limiter buzzes. Gone by 25 speed units (about
  12 mph). Computed every vblank before FfbModern's "unchanged state" return: on the start line the car does not change
  but its revs do (the old engine vibration never saw them there). Revs measured on the start line (headless `PUMP`,
  `REVLOG`): USA and World 0..about 48, Exotica 0..47 (limiter), rising 1.3..2 a vblank; USA's throttle field stays 0
  in the countdown, so the pedal is used. Off Road Challenge keeps no revs that follow the throttle (RAM 0x1B000-0x1D000
  searched): made from the pedal there (up in 0.4 s, down in 0.5 s), no limiter buzz. Tested headless in all four
  games (pumped: -0.25 force while the revs rise, shake 0.06..0.16); not felt on a real wheel yet.

- **California Speed (Atari, Seattle board) runs as the fifth game** (docs/CALSPEED.md, merged into
  main 17 Dec). Launcher (Play California Speed, ROM and CHD rows, DIP switches,
  bezel, textures, FFB strength), `California Speed.exe`, RecompLauncher entry, save folder `nvram/calspeed_2_1a`.
  The MIPS program from `modules/calspeed-2.1a.dll`, static and strict (`mips3_recomp_attach`): a whole game (coins,
  track and car selection, race) without a missing block. Enhancements as settings: GPU renderer (OpenGL, Vulkan) with
  internal resolution, 16:9 / 21:9 real widescreen (the game's projection widened), HUD spread, texture export and
  replacement, no LOD (cars at full detail at any distance, with an automatic MIPS overclock in races), bezel, Modern
  force feedback from the car's state (`SeattleTelemetry`). The dust's blend as the Voodoo (RGB565, dither). Race at
  16:9 2x with everything: 8.9 ms a frame for the machine. Open: no draw distance for scenery (the game has no limit, it draws what the track loaded); FFB values not tried on a
  wheel.
- **"Save for this game" in the pause menu** (the user: "so kann man auch grafikeinstellungen fuer einzelne spiele
  erlauben"). A tick above the menu's buttons; ticked, SAVE (and the save when the menu closes with changes) writes
  `midvunit.<usa|world|offroad|exotica>.ini` beside `midvunit.ini` with only the sections a game may have of its own:
  video, audio, controls (keys, buttons, axes), force feedback and its effects, outputs. ROM folder, versions, DIP
  switches, adjustments and the link stay common. The game program lays that file over the common one after the
  launcher (`Settings::load_game`, `main_win.cpp`), and the command line's switches again over both. The tick is set
  when the game already has its file; unticked, SAVE writes the common file and removes the game's own. The launcher's
  Video page names the games that have their own and offers "Use the common settings" (removes the file).
- **Bindings: bin, plus, every key** (the user). Each binding of a key or controller button is its own box with a "+"
  (one more binding, on the last line) and a bin (removes that one) to its right, drawn icons (`icon_button`); the
  steering and pedal rows got the bin in place of "Clear". Several bindings are MAME's form, `LEFT OR A`,
  `XInput | 1 OR Fanatec | 5` (`split_bindings` / `join_bindings`, controls.h); any of them works. A key or button
  capture now ends by itself after 5 s without a press and no key cancels it, so Esc, Enter and Backspace can be bound
  (ESC was not in the key table at all; added). The popup has a Cancel button for the mouse and no navigation of its
  own (Enter is the key being bound, not "Cancel"). Esc quits a game only while no action has it.
- **Force feedback, all four games** (the user: knocks in the right direction, the wheel goes with a spin, it shakes
  after a double press):
  - Knocks by other cars push the wheel to the side the other car came from ("a hit from the left jerks the wheel
    left", the launcher's help), with the shake's first swing the same way. The side is measured from the cars'
    positions (`Telemetry::car_hit_side`; V-Unit: the sign of the hook's sideways share, Exotica: the way the car was
    pushed). Found on the way: (a) USA and World took the direction from the value the game's hook had in R0, which
    agrees with the side in only half of the hits (values like -60 and +8: not a turn); (b) USA's CAR_SPIN is a timer
    of 6 to 8 after a knock (PLYR.ASM "TIMED SPIN"), and every value but 0 was taken as a spin - it switched the
    sideways push of the very knock off. Now USA takes only 1, as World did. Exotica pushed the wheel the other way.
    Checked: synthetic knocks from both sides, and pictures at the hit frames (USA 2817 right / 7281 left, World 2783
    right, Exotica 8201 left: the other car is where the side says).
  - The car turning about itself: not only the game's spin flag but its turn rate - 0.05 rad a frame of two vblanks
    while it moves clearly across its length, two frames in a row, not in the air (`FfbModern::rotating`). The wheel
    is thrown into counter-steer and held as long as it turns, as before for flagged spins; Exotica's turn is taken
    per two vblanks (it moves its car every vblank) and Off Road's turn is given on the ground too. Headless with the
    autopilot, 30,000 frames each: USA and World only at the game's own spins (no false start in cornering), Off Road
    5 turns of the truck, Exotica 1 picture of 21,130.
  - Double press: pressed again within 0.4 s of letting go of the accelerator, the wheel shakes (24 Hz) for up to
    1.6 s while the car gains more than 8 speed units a second, stronger the faster; new setting `[ffb_modern] boost`
    (launcher "Double press", default 70). Measured from the pedal and the speed, the same in all games.
  - Test switches: `HITLOG=1` (cruisn_headless: hit side against the car's push, ROTATE / ROTSUM lines), the debug
    lines `CARHIT` (ROUTINES=1) / `World CARHIT` (WORLDHOOK_LOG=1) print the signed sideways share; exotica_headless'
    TLOG has `rot=` and the side, `EVERYFROM=<frame>` starts `--every`'s pictures late.
  **NOT tested:** any of the three in a game program's window (pause menu, Controls page, the in-game Esc) - built
  only, the user's screen stays free; and the forces on a real wheel. The double press was tested with made-up
  telemetry only (the headless autopilots do not pump the pedal); whether a game's own double-press trick shows as a
  speed rise above 8 units a second is not measured. Changing the headless tool makes the modules again at the next
  package build (10 minutes); `midvunit.h` is unchanged.

- **Gamepads through SDL3** (the user, 17 December, after the SDL3 assessment): `src/input/sdl_pads.*`, SDL 3.4.10 in
  `third_party/SDL3` (headers, the official MinGW `SDL3.dll`, zlib licence; in LICENSES.txt). The DLL is loaded at run
  time from the program's folder; without it, or with `[controls] sdl_gamepads = false` (launcher, Controllers page),
  everything is as before. Only SDL's HID drivers, and not its Xbox and Logitech ones: Xbox pads stay XInput, wheels
  DirectInput with their force feedback (checked: the Fanatec base stays DirectInput). Each SDL pad is an Xbox pad
  (`Backend::SDL`, base "XInput", buttons by place) named by its kind ("Switch Pro Controller", "DualSense" - the
  names PlayStation pads had before, so their bindings carry over), with rumble where SDL has it; its DirectInput twin
  (same USB ids) is left out - meant to end the Switch Pro ghost inputs (GitHub issues 4 / 6). The package carries
  SDL3.dll (bundle.cmake keeps it). `--list-devices` ends with "; pads through SDL: ...".
  Tested: build, `--list-devices` with and without the DLL. NOT tested: any real SDL pad (none here), rumble, and a
  game window's pacing with SDL loaded (no window tests; SDL is told to leave the timer alone).
  (The Exotica worktree's own raw-HID Switch Pro reader was left out when it was merged, 17 December: SDL3 covers it.)
- **Cruis'n Exotica at 21:9, every track looked at** (the user: "gucke bitte im Spiel noch mal nach Problemen am Rand bei
  21:9 bei exotica. Da gibt's vor allem mit Hintergründen noch Probleme"). Headless, module, `WIDE=192`, the eleven
  tracks of the selection (`MENUWHEEL=` picks one) for 16,000 pictures each and the tour, a picture every 100. Two
  faults found and fixed:
  - The right margin kept an older picture (cars of the car selection, trees, a house) beyond about column 730 of 896,
    and objects there were hidden behind its old depth. The sky is a band of 14 tiles of 256 columns drawn with the
    depth clear, placed by the heading so that the 512 columns are covered - at 21:9 it often ended 26 columns right of
    the 4:3 picture. Its pictures repeat (Alaska: every 6 tiles in each row), so the GPU renderer and the display buffer
    draw each tile one repeat to either side as well (`zeus2_device::sky_period_update`, `zeus2_renderer::draw_wide`);
    the repeat is measured from each picture's band and must fit every tile, or the band is drawn as it comes.
  - Fades and flashes (blended 2D polygons over the whole render window) darkened only the 4:3 middle; such a polygon
    is now widened over the margins too (`zeus2_widen_whole`, the CPU display buffer and the GPU).
  Then: no margin stood still while the picture moved on any track (a check of every picture against the one before),
  and contact sheets of every track showed nothing else at the edges. 4:3 unchanged: 52 of 52 pictures as the old build.
  Seen, not a margin fault: the start girl (Holland, Hong Kong) stands in a dark rectangle, at 4:3 too. (The cabinet's own;
  she was behind it instead of in front: 21 December, evening.)
  The race results' plates fly out into the margins - the game's own animation, and that picture is shown 4:3 in the
  game program. **Open:** the headless tool draws with the CPU display buffer; the GPU path (OpenGL / Vulkan, what
  the game program uses) gets the same copies of the sky tiles but was built only, not run (the screen stays free).
- **Cruis'n Exotica's draw distance, with the fade at its end** (the user: "Ich sehe noch popin", "Alle fehlenden
  functions jetzt erledigen und erst aufhören wenn fertig und positive getestet"). `[video] draw_distance` (25-600 %,
  Modern 600, Original 100) scales, each picture, the sections the loader keeps ahead (`$0591`, set by each track's
  script), the depth at which a loaded section's objects are brought in (`$0589`) and the far limit of the object test
  (67DA, with the 1/z table past its end); the object pool is larger by up to 3,600 objects in the unused upper half of
  RAM 1 (`MidZeus2::find_draw_distance`, `apply_draw_distance`, comments there). `distance_fade` lets an object brought
  in fade in over half a second with the game's own translucency. Faults found on the way, all only above 100 %:
  - the game's pool is one off (it links 1,201 objects into 1,200 places, the last over the data behind): the extra
    pool was chained behind that object and lost at the race's start (crash in Atlantis);
  - the loader does not look for the end of the track's list of sections: it now stays a few sections short of the
    list's last entry (the piece behind the finish), which it took for a piece when the race ended (pool used up);
  - a track effect (objects of type 26FF, DE91) lies only in sections behind the race's end and reads a table that
    only some tracks set up (DE55): on the others it wrote object addresses over the interrupt vectors - not made
    there now (hooks on the setup and on the environment word `$1165`);
  - the ring of commands for the Zeus (2,000h words, `$046E`/`$046D`, sent by the interrupt at B66D) has no check for
    full: the original's pictures need up to 7,700 words, 600 % with full detail and 21:9 22,000 - the writer overtook
    the interrupt and the Zeus read a palette as a microcode and models' words as commands (crash, "segmentation
    fault", on most tracks). A hook at the object loop's head (6858) sends what waits once more than half the ring is
    full, as the interrupt would (`MidZeus2::ring_hook`).
  Tested headless (module, strict) with every Modern setting (`DD=600 DFADE=1 SHADOWS=1 WIDE=192 NOLOD=1`), the eleven
  tracks for 16,000 pictures each: no stop, no crash, the pool never below 2,530 free (Amazon), the ring sent early
  17 to 128 times a race, no track effect left out; Korea first hung (the hook ran while AR5 was not the ring's - both
  pointers are checked now) and ran through after the fix (JIT). Tibet's pictures at the former crash look right.
  The tour (60,000 pictures) too: through, pool never below 2,827 free, the ring sent early 286 times.
  At 100 % and 4:3: 52 of 52 pictures as before, with the JIT and the module (the hooks do nothing there).
  The headless report line: sections ahead, pool, held, past the far limit, faded in, track effects not made, ring sent
  early. Game program: `--draw-distance <percent>`, `--distance-fade 0|1`.
- **Exotica's other Modern features:** car shadows (Modern / Original / Off, strength and softness; F4) work in the
  Zeus renderer and its GPU path. Texture filtering: the Zeus filters its textures itself (bilinear, MAME too), and
  replacement pictures already go through smaller levels and the anisotropic filter, so `texture_filter` has nothing
  to add. Perspective, scene depth, car depth and subpixel are fixes for what the V-Unit lacks (affine textures, no
  depth buffer, corners on the pixel grid) - the Zeus has all of it; clean sky (World's sky pictures) and clean
  cutouts (the V-Unit's cut-out edges) are faults Exotica does not have. So nothing of the Modern features is missing.

## State (16 December 2026)

- **"Full detail at any distance" in Cruis'n Exotica too** (the user: "mach den lod schalter für autos und andere objekte
  die lod haben in Exotica fertig"; `[video] no_lod`, the one switch of all games). `MidZeus2::apply_no_lod` patches
  the program in RAM at reset, found by its words (2.4: 6969, 6A5C-6A5F, 6A7E, 6AE2, 6BDA, 6BFA, 1BB2): scenery's
  cruder model beyond 25,000, the cars' second and third models beyond 9,000 / 12,000, their wheels, driver and
  shadow, and where their parts are placed (without that last one a far car drawn with its full model had its body
  beside its shadow). The recompiler makes the blocks of both programs (`patch_images`, as MidVUnit's). Checked
  headless: off = the old build's pictures exactly (52 of a race), on = the same race, differing only at the far cars
  and scenery; a race to its end and the continue screen with it on. Headless `NOLOD=1`, game `--no-lod 0|1`.
  The other distance tests of the program (fades, a spawn trigger at 20,000, counts) are not models and stay.
  Off Road Challenge had it already (OFFROAD_STATUS.md, checked again); the launcher's help names both games now.
- **Cruis'n Exotica links up to four cabinets** (the user: "außerdem brauchen wir network unterstützung", "mach so lange
  bis der link bei allen 4 spielern untereinander sauber funktioniert. bitte headless"). `MidZeus2` emulates the
  FireWire bus between the programs over the V-Unit games' transport (rooms, local network, invite codes, the same
  launcher page with "Cruis'n Exotica" in its list); the master's machine answers for the slaves, so that no network
  delay stretches the game's exchange (NETWORK.md, "Cruis'n Exotica", says how and why). Tested with four test tools
  on this PC in real time: all four in one race, started within half a second, "x/4", to the results, at full speed
  with no delay, with 60 ms and with 150 ms each way; a cabinet that quits in the race leaves the others racing.
  Faults found and fixed on the way: a question that came with the end of the exchange before it was dropped by the
  game (no race), the slaves' blocks mixed into the master's (the game's check stopped it at A2C6), the network's
  delay running the games at half speed. **Open:** the game program's start of the link, its windows and the
  launcher's page were only built, not run (the user: test headless); not tried between two PCs or over the internet,
  not played by people. Places (17 Dec): the master orders the cars and all cabinets take the order at the same
  moment, so no two show the same place but for a picture or two at an overtake (NETWORK.md, Places). Test tool: `LINK=`, `PACE=1`, `ADJ=`, `LINKLOG=`, `FWLOG=1`, `FWNOPROXY=1`.

## State (15 December 2026)

- **USA's race-choice map and World's "KIND" plate** (the user's report, 15 December): the map came from the wrong
  palette variant in the pack (`mkpack.py` chooses by colours now; USA and World packs rebuilt, TEXTURES.md); the
  plate was not a texture fault but `car_depth` (half hidden by the rear face, with or without a pack; WORLD_STATUS.md).
- **Widescreen switches live in every game** (the user: "Breitbild Umstellung muss in allen Spielen live gehen").
  V-Unit: `set_live_wide_margin`; test switch `--aspect-at <frame>=<aspect>`. Started at 4:3 and switched to 21:9 at
  frame 900, USA, World and Off Road match a 21:9 start at frame 1800 to 0.0 % of pixels. 21:9 drives over five tracks
  each: no visible margin faults. The rock in Off Road's second track's sky at 21:9 is a falling boulder event (frame by
  frame), not compared with MAME.
- **Exotica: texture export and replacement**, the complete export in `texwork/exotica/dump` (3,224 pictures: every
  track, every car in every colour, all drivers, the Zephyr, the profile with keypad, places 1 to 3, attract mode, the
  ending). Method, RAM addresses and the checks: TEXTURES.md. The replacement is a pack like the other games'
  (`textures/exotica/replace/pack.ctp`, `tools/texpack/mkpack_exo.py`): BC7 layers of 2048 Ã— 2048 with the pictures
  in rectangles, and the rows' hashes of every place, so textures the game reads only in part are found too.
- Open: Exotica has no upscaled pictures yet, so RELEASE has no Exotica pack (a pack from the export itself would
  only show the original).
- **Headless `POKE=`** takes `addr=val[@from[-to]][<limit][?caddr=cval]`, several separated by commas (a word written
  only while it is below a limit, only while another word has a value).
- **Exotica RAM** (version 2.4): 0x1038 countdown and race time; 0xF1 car (set Ã— 4 + position); 0x1133 car set; 0x1077
  place shown; 0x78 = 1 while racing; 0x119F profile name; opponents 0xE3 words each from 0x10C05 (+0x13 way along
  the track, +0x53 speed), the player's at 0x11400 - in the first race only (`zeus2_player_car`).
- Open: one headless Exotica run crashed (Mars, frame ~40,000, module, export on); not reproduced in two reruns to
  42,000 and about 100 other runs. No Windows event. If it shows again: the module's and the export's state at the
  frame. The 10,000-mile free game is not in the export.

## State (14 December 2026)

- Four games in one package: Cruis'n USA, Cruis'n World, Off Road Challenge (V-Unit) and Cruis'n Exotica (Zeus 2
  board), each with its starter, module and launcher button. War Gods was merged in on 14 December and taken out again
  the same day (the user): it is a project of its own now, `F:\war-gods-recomp`. Its game number 3 and starter number 4
  stay unused, so that Exotica keeps 4 and 5 (and its icon 6). The entries below from before that date speak of three
  games.

## State (11 December 2026)

- Three games (Cruis'n USA 4.5, Cruis'n World 2.4 / 2.5, Off Road Challenge 1.63), recompiled modules, launcher,
  OpenGL / Vulkan / software renderer, presets "Original" and "Modern".
- **Static only**: a game program runs its version's module and nothing else. Without the module it does not start;
  `--translator 1` and `--interpret-missing 1` are gone. The module check in `recomp.log` says 0 for every draw
  distance of the launcher (it said 28 / 31 with "Modern"). RECOMPILATION.md, "Static only, and a module for every
  draw distance". The translator and the interpreters are the headless tool's (recompiler, tests).
- **No option for more than the games' own pictures** (11 December 2026, late; the user: "alle optionen im bezug auf
  60hz erstmal raus. auch nicht nur ausgrauen sondern komplett raus"). "Pictures in between" and "Full frame rate in
  races" are out of the launcher, the ini (not written, not read) and the presets; `kInterpolateAvailable = false`.
  The code of both stays (`vunit_interp.cpp`, `MidVUnit::native_rate`), `--interpolate 1` and `--native-rate 1` on a
  game program still work for development. Why each failed: the pictures in between were never clean for the user
  (GRAPHICS.md); the native rate changed the handling in about 30 places (PERFORMANCE.md; corrected below). Display sync and
  "Game timing" are not 60 Hz options and stay.
- **Linked play, what a game reads from the link** (11 December 2026, NETWORK.md "What a game reads"): Cruis'n USA
  and Cruis'n World read everything that arrived since their last read as one packet, instead of the newest only.
  With MAME's way a linked race did not start in 4 of 6 runs with 20 to 170 ms between two games on this PC; now in
  11 of 11. Four cabinets of Cruis'n World hold together up to 200 / 400 ms with bursts of 150 ms; Off Road
  Challenge's four take half a minute longer to find each other there. Open: above about 200 ms one way the game's own 30 frames run out; not played by people.
- **World and Off Road at a frame per vblank, measured** (12 December 2026, PERFORMANCE.md, "Cruis'n World and Off
  Road Challenge at a frame per vblank"): both have a frame time step like USA's NFRAMES (World D4C1, 52 readers; Off
  Road 1C849, 136). Forced to a picture per vblank (a try, taken out again), World's car keeps its pace (5 to 13 %
  behind), Off Road's truck accelerates twice as fast (same top speed, same way per vblank at the same speed); both
  start the race about 95 vblanks early. Nothing is in the program; the 60 Hz options stay out.
- **Cruis'n USA at a frame per vblank, corrected place by place** (12 December 2026, PERFORMANCE.md, "The places
  corrected"): 33 hooks (`nr_find_sites`, `nr_correct`; slots 80 to 119) for the player's car, the camera, the
  opponents, the traffic, the train and falling signs; smoke, sparks, a shaking tree, a coconut and the helicopter
  are back at the game's own pace. Same scripted drive, four tracks: the car 20 to 80 units from the original's at
  vblank 200 (283 before), the opponents' mean speed +0.5 % (-9 % before). Still only `--native-rate 1` /
  `NATIVERATE=1`; not in the launcher or the ini. Open: animals, COMMDRNE, sound lock-outs and the train's horn by
  calls; not played by hand.
  Flicker fixed the same day (the user: "FREE GAME FOR 1ST PLACE" at the start): texts added by a process at the
  original's pace count their life in its frames (TEXT_ADD, ISFROZEN), and the tyre smoke runs every vblank with its
  steps corrected (its puffs were cut flat at every other vblank). The pink in the shift gate is not a fault: an
  opponent's red car seen through it.
  Turns smoothed the same day (the user: "Drehungen so sprunghaft"): the camera's matrix for the drawing is made from
  its angles exactly instead of in 1/1024 turn steps (DIRQ, put back after it; 40 sites now, every slot from 80 to 119 taken).
- **HD texture pack for Off Road Challenge** (13 and 14 December 2026, the user's request; TEXTURES.md,
  "Completeness check and three faults it found"):
  - **Method.** 4x, PBRify V4 / HDcube4 / HDcube-Alpha, built with `mkpack.py --each`. The pack carries fingerprints,
    and the game finds a picture by its texels where the export never saw it (`TexRepl::find_by_content`).
  - **Faults fixed on 14 December.** Two in the export (one-colour pictures with holes; a second place deleted the
    shared file), one in `merge.py` (parts left out), two in the lookup (256-place limit; first group instead of
    best).
  - **Off Road Challenge** (new): 511 MB. 100.000 % in all of these:
    - the attract mode and normal races;
    - races won or placed 2nd to 4th (the opponents held back);
    - standard and alternative vehicles;
    - a linked game of three cabinets.

    Every texture block in the ROM was measured as loaded (TEXTURES.md, "what the first export never showed").
    **Track menu tiles striped** (14 December, the user: Mojave and El Paso): TexRepl::lookup added up the areas of a
    group's places; with `--each` packs nested pictures (part_of) share a group and overlap, so six 72-column pictures
    "covered" the 128-column tile and it was drawn from another picture's atlas rows. Now the union of the parts is
    counted. Checked: the game program's track menu with the RELEASE pack is clean. Not checked here: REPLMISS
    coverage over the Off Road tour (groups that reached 100 % only by double counting are now missed, as they should be).
    **Stutter with a pack while a game loads many textures** (14 December): every write to texture RAM changed
    tex_gen, and every change made TexRepl decide every rectangle and check every place again (200 to 280 ms a picture).
    Now each texture row keeps the stamp of its last write (MidVUnit tells TexRepl::rows_written at the four places it
    writes texture RAM): a place is hashed again, and a rectangle decided again, only when its own rows were written; a
    rectangle's hash is shared by the places on it; a rectangle with much to check has its places hashed on threads
    that stay (TexRepl::HashPool). Same replacements polygon for polygon.
  - **Not done:**
    - The pack is not in git; it lives in the texwork folder.
    - It was not played by hand; only headless runs and game-program shots.
    - USA and World: their packs are not on this PC, and their exports from before 14 December lost pictures
      through the export fault. Redo them if wanted.
- **Ghost inputs with a Switch Pro Controller** (GitHub issue 6, 12 December 2026): since 17 December read through
  SDL3 (above), untested with the pad. Earlier notes:
  Steam (or another tool) puts the controller in its full report mode, which Windows' DirectInput driver reads as
  random input; a pad without the Xbox layout steers the launcher's menu by its hat (`Controls::menu_nav`). Questions
  for the reporter (Steam running? joy.cpl moving by itself?) given to the user; possible fix: skip a Nintendo
  DirectInput device (VID 057E) while it is also present as an XInput pad.
- **The game opened on the second monitor** (GitHub issue 7, 13 December 2026: "will not play on my main monitor when
  hooked up to a dual monitor setup"). With no monitor ever chosen (`monitor = 0`, `monitor_device` empty: the
  defaults) `find_monitor` (platform/monitors.cpp) took the first monitor Windows lists, which need not be the main
  one. Now that case is the main display; a monitor chosen in the launcher (device name) wins as before. Built into
  RELEASE at 23:13; this PC has one monitor, so the two-monitor case itself is NOT tested (the game still starts on the one).
- **Cruis'n USA's ending with the President played twice as fast** (GitHub issue 5, 12 December 2026; "plays correctly
  on 0.1"). The hot tub scene (HOTTUB.ASM) sets no governor (FRAMRATE 0) and counts its sequences in game frames; the
  emulated CPU finished a frame in one vblank (as in MAME). Up to 0.1 it took two by chance: the game read every DIP
  switch as 0, "link present" (DIP_COMMP), and did a link's work each frame; the switch reading was corrected on 27
  November (released with 17ff4f2). Found by bisecting v0.1 to v0.3 with the headless tool (the ending reached with
  TRACK=13 USA=1 AUTOPILOT=1). **Now, by the user's decision (12 December: "das von Version 0.1 auf das Ende, NUR
  ENDE"):** the ending has 0.1's pace, two vblanks a picture throughout, and nothing else is changed. The game waits
  for the drawing hardware at the top of its main loop (CUSA.ASM MAINLOOP: DMA_WT); in the ending (BONUS_WAVE 14,
  RACE_MODE RM_SINGLE, MINFIN | MWATER in _MODE, FRAMRATE 0) it is reported busy until the vblank after the page swap
  (io_read FIFO_STATUS; in the native schedule the program is held there). Measured: 2 vblanks for every picture of
  both camera moves, in both schedules and with the module; 0.4: 1.
  Tried first and taken out again: the board's drawing time (50 ns a pixel, World's figure) wherever FRAMRATE is 0.
  It gave the ending 2 vblanks in its main part (668,000 pixels a picture) but 3 and 4 mixed in the zoom out to the
  credits (950,000 to 1,050,000 pixels), which the user saw as "hakelig"; the figure is not known for this board, and
  it also slowed the attract mode's logos and tables.
  What else 0.1 had from the same cause (measured, headless): the other screens without governor after a race also
  2 vblanks instead of 1 (0.4: 80 % 1), and in the race 8 % of the pictures 3 vblanks instead of 2 (0.4: 1 %). Those
  stay as in 0.4. To see the ending in the game program: `--app usa --autoplay --autopilot --track 13 --usa-tour` (the
  last leg as part of the tour; `--usa-tour` is a test switch like the headless tool's USA=1).
- **Cruis'n World: a dark dot on the road beside the rev counter** (the user, 12 December 2026): one solid texel in
  the top left corner of the rev counter's picture (texture 0E4A, texel 0,0), in the game's data and there at the
  arcade's settings too (PIXWHY=420,290). `clean_cutouts` now leaves it out: the picture itself reaches its
  rectangle's edges, so no single box does it - a keyed picture of the 2D routine with one lone texel in a corner
  (beside 400 texels or more) is drawn twice, once without the corner's row and once that row without the corner
  (`cutout_clip`, hud; gpu_add_quad). Checked in the game program, OpenGL, 4:3 and 21:9: the dot is gone, the rev
  counter whole. The CPU renderer of the headless tool does not take that path (as for the cars' cut-outs).
- **HUD at the edges: "0" and "N" in the picture at the start** (the user, 12 December 2026): the speed and the gear
  slide in with their panels (4.5: from x -94 and 602) and were placed as moving text, at their 4:3 places beside the
  panels already at the edges. A narrow moving string (at most 48 pixels) in the HUD's rows in the left or right third
  now goes to its corner on the way (`text_begin`); the track's name is not narrow.
- **Bezels** (12 December 2026, asked for by players; the user: also 16:9 on a 21:9 display, and one has to know which
  bezel is for which game): a frame around the picture where the window is wider than it. A PNG with a transparent
  screen in the middle (RetroArch overlays, The Bezel Project) in the folder `bezels` beside the programs, chosen per
  game on the Video page (`bezel_usa`, `bezel_world`, `bezel_offroad`; a preview and whether its screen fits the aspect
  setting), also from the menu over the game. The screen is found in the picture (`video/bezel.cpp`), the bezel scaled
  so that it lies exactly on the picture of the aspect setting - any resolution and display shape - and cut off at the
  window's edge; in 16:9 / 21:9 the menus' 4:3 picture is shown inside it. A screen of another shape than the picture
  (more than 4 % off) is not shown (noted in recomp.log). Drawn before the picture, laid on black: no reflections over
  the picture (Vulkan would need a new shader, and no shader compiler is installed). OpenGL and Vulkan with the present
  pass, the CPU renderer through GDI (drawn once per window size). Not part of the presets. Checked: USA in OpenGL,
  Vulkan and CPU at 4:3 in a 16:9 window, 16:9 in a 21:9 window, a 4:3 menu inside a 16:9 bezel, World in Vulkan, the
  wrong shape refused - the bezel's screen edge within a pixel of the picture's in every renderer. Off Road Challenge
  not run with one (the same code). No bezels come with the package (Midway's artwork).
- **Controller stick steering** (12 December 2026, the user, from players: "a controller steers like a self-centring
  wheel", "controller de-centering"): Controls > Analog, "Controller stick steering". Direct (the stick's position is the
  wheel's, as before) or Relative (the stick turns the wheel, the further the faster; let go, it stays, or returns at
  "Return to centre"); sensitivity and linearity (exponent 1 + (100 - x) / 50) with a graph of the response and the
  stick's push on it live. ini [analog] stick_mode/stick_sensitivity/stick_linearity/stick_return; the defaults are the old
  behaviour (until 22 December 2026: the "Gamepad" preset, see State). Applies to an Xbox pad's left stick and a bound axis of a device that is not a DirectInput driving device
  (DeviceInfo::wheel); wheels stay 1:1. Under the options menu the relative wheel holds (the stick moves the cursor).
  The graph spans the stick left to right with the push live on it, and a bar under it shows the wheel (relative: worked
  out in the launcher from the stick, so it shows in the game's menu too). Shown: both modes, with a faked push. **Not tried with a controller in hand** (none here): the feel of the defaults for the
  relative mode (a quarter second to full lock at 100 %) is a guess; a wheel that Windows does not call a driving device
  would get the stick settings (harmless at the defaults).
- **Analog page rebuilt: steering, accelerator, brake** (12 December 2026, the user): each with its source (what works
  it now, Bind... / Clear as on Bindings), its settings, a response graph with the input live on it and a bar with what
  goes to the game - wheels, pedals, sticks and triggers alike. Accelerator and brake have their own deadzone ("starts
  at"), "full at" and linearity (`pedal_response`; ini accel_*/brake_*; the old pedal_deadzone is read into both). The
  Xbox triggers now get the pedal deadzone too (2 % by default; before: none). Shown with faked axis values (a wheel and
  pedals, a relative pad stick, a shaped accelerator); not tried with the devices in hand.
  **The Analog page takes the sticks off the menu navigation** (menu_nav(false); the d-pad still moves it), so trying a
  stick there does not move the cursor. Not tried with a controller in hand. (A second source per axis, and a stick or
  trigger in the buttons column, were built and taken out again on the user's word, 12 December 2026: one axis each,
  bound at the top of Bindings; the buttons column takes buttons only.)
- **The Xbox pad's d-pad gave no diagonals** (found 13 December 2026, the user):
  devices.cpp turned the four d-pad buttons into one hat direction, the first held. Now two held directions give
  the diagonal (4500 ...), which counts for both bindings (pov_matches). Not tried with a pad here.
- **Pad defaults for every game and PlayStation pads** (13 December 2026, the user). Racing games: left stick steers,
  RT / LT accelerator / brake (both unbound defaults, as before), X A Y B gears 1-4, RB / LB shift up / down, Back coin,
  Start start, Home menu, d-pad up / right / down views 1-3, d-pad left radio (the user chose: the d-pad does not steer).
  Neutral has no pad button now. The button "Pad: racing defaults" on the Controls page sets the
  pad bindings alone. A DualShock 4 (054C:05C4 / 09CC / 0BA0) or DualSense (0CE6 / 0DF2) over DirectInput is read
  as an Xbox pad (devices.cpp: buttons, sticks, L2 / R2 as lt / rt; base name "XInput", so every Xbox binding and
  default works with it; its own name in a capture). Not tried: no PlayStation pad here (the layout is the one both
  report under DirectInput, from their documentation, not measured); Steam Input / DS4Windows make them Xbox pads anyway.
  Other pads (Switch Pro, generic) bind button by button as before. The user's own ini keeps its wheel bindings.
- **The settings file is midvunit.ini** (13 December 2026, the user; cruisn.ini before). At the start an install with
  only cruisn.ini gets it renamed, its .bak too (main_win.cpp; tried in a copy of the package). bundle.cmake keeps both
  names, recomplauncher.json points at midvunit.ini.
- **Display sync off by default and in no preset** (13 December 2026, the user: with it the game does not run at its
  own speed). Both presets set it off; the checkbox stays ("changes the game's speed"). An existing ini keeps the value it
  has until the user switches it or picks a preset. Without it a 60 Hz display shows about every thirteenth game picture
  for three refreshes instead of two (the 29 November finding).
- **Frame pacing explained in the launcher** (12 December 2026, the user): a line "Display sync and VSync together (?)"
  at the top of Frame pacing with a table of what each combination does (`pacing_help`, launcher.cpp).
  **Variable refresh (G-Sync, FreeSync): no support of its own.** The driver's VRR applies to the window as to any other
  program; with display sync on, the swap then follows no fixed rate and the game falls back to its own clock at the
  display's reported rate (main_win.cpp, sync_clock: "variable refresh with the window in front"). Not tested on a VRR
  display (none here). Idea, not built: with VRR the cabinet's own 57.9 Hz would be smooth as well (VSync on, display
  sync off) - a check that recognises VRR could choose that by itself.
- **A recompiled module holds only the hooks set in the run that made it** (found 12 December 2026): the hooks that
  `setup_*_hooks` sets only when an option is on were missing in the modules, so the option did nothing in a game
  started with modules (the subpixel sky shift among them). The run that makes the modules now has `subpixel` and
  `idle_skip` on (main_headless.cpp). **Open:** the wide picture's margin and a draw distance above 100 % patch the
  program as well, and a module made with them does not hold the program of other settings ("no recompiled code for
  address 0000D0"); their hooks (USA clipl/side, World reject/clipl/objinit, Off Road reject/left/win/anchor) are
  still not in the modules. Fix: set those hooks always and let their handlers ask the option.
- **The package goes into `F:\cruisin-usa-pc\RELEASE` only** (12 December 2026, the user: "immer dahin, immer"):
  `CRUISN_RELEASE_DIR` is no longer a cache setting (pc/CMakeLists.txt); a worktree's build had kept its own RELEASE
  from an old cache.
- **Each game has its logo** (12 December 2026; the user sent the pictures): `world-logo.png` (scaled to 600 px) and
  `offroad-logo.png` beside `logo.png`, resources WORLD_LOGO / OFFROAD_LOGO / USA_LOGO (`game_logo`, launcher.cpp). The
  menu over a game shows that game's logo (before: only Cruis'n USA had one, World and Off Road showed none); Home
  shows the game's logo when its starter started the program, the V-Unit logo otherwise. Checked: the pause window of
  all three games (`--pause-at --pause-shot`). Not captured: Home and the menu drawn into the game's own window
  (OpenGL; same function), no capture exists for those.
- **One program, three starters** (12 December 2026; the user asked for a smaller package): `MidV Recomp Launcher.exe`
  holds the launcher, the games and every picture once. `Cruis'n USA.exe`, `Cruis'n World.exe` and `Off Road
  Challenge.exe` are starters of about 160 KB (`src/platform/game_starter.cpp`) that start it with `--app usa|world|offroad`
  in front of their own arguments, wait for it, return its exit code, and end it when they are ended (one job). `--app`
  sets what CRUISN_APP_KIND set at build time before (`g_app_kind`): the game, a bare `--play`, the window's icon,
  Cruis'n USA's logo, the desktop shortcut (to the starter). Before, each of the four programs was 15 MB, 11.7 MB of it
  pictures, Off Road Challenge's twice. Checked: the three starters with `--play` and `--shot` show their game, the
  window has the game's icon, the game ends with its starter, the launcher alone opens Home. Side effects: the
  firewall asks once (one program listens); in the taskbar a game shows as MidV Recomp Launcher's window group, and
  pinning that pins the launcher, not the game (not handled).
- **RecompLauncher** (12 December 2026; the user asked for it, following elripalda/RecompLauncher `docs/ADD-SUPPORT.md`):
  `recomplauncher.json` at the top of the repository, copied beside the programs by every build (CMakeLists.txt, kept
  by `bundle.cmake`). Three games in one package (`games`), each with its MAME zip as its input, started as
  `MidV Recomp Launcher.exe --play usa|world|offroad --rom <zip>` (new: the launcher's program takes `--play <game>`
  and goes straight into that game; the game programs' bare `--play` is unchanged). Saves: `nvram/*.nv` per game;
  settings: seven `[video]` keys of `cruisn.ini`. Under RecompLauncher (`RECOMPLAUNCHER=1`) the first start does not
  ask about a desktop shortcut. No self-update exists to turn off. Badge in the README (the project is not in the
  catalog yet, so it links to recomplauncher.com). Checked: the schema (0 errors), the three games started that way
  from a copy of the package with a ROM path with spaces, the launcher alone still opens Home. Not checked: the
  RecompLauncher program itself (not installed here), the first start without a configuration (it would run with
  force feedback on), the shortcut question's absence. Released in v0.4.0 (12 December 2026) as `MidV-Recomp-0.4-Windows-x64.zip`, 61 MB, with
  `recomplauncher.json` at its top beside the programs; keep that name pattern for later releases.
- **RecompLauncher: setup step and copy check** (13 December 2026, the user asked for save backups, a setup
  step and a check of the player's copy, after a second read of the SDK docs). `prepare`: `MidV Recomp Launcher.exe
  --prepare --check-usa=<zip> --check-world=<zip> --check-offroad=<zip>` (each one argument, left out by the launcher
  when that input is empty). No window: it loads each copy as the game does (`load_roms`, every ROM by its CRC from
  rom_crcs.h, the revision the ini names). Prints `progress` lines; a wrong copy prints `wrong-input <input> <reason>`
  and exits 2. Arguments of the form `--key=value` are read now (also quoted as a whole). Saves were already right
  (`nvram/*.nv` per game, the ini kept as `config`). No `dumps`: a MAME zip's own CRC depends on how it was packed, and
  the guide allows only verified values; the check is the setup step instead. No `check.ids` either (the guide's
  arcade ID is the set's name; how strictly that is matched is not documented). Checked (RELEASE build of 13 December):
  the schema (0 errors); the step with the user's MAME sets (read-only): all pass; none given: "Nothing to check";
  crusnusa.zip as World: refused with its reason and exit 2. Not checked: RecompLauncher itself.
- **Off Road Challenge, every track to the finish** (12 December 2026, OFFROAD_STATUS.md): the autopilot steers now
  (`machine/offroad_pilot.h`: it follows the trail of the opponents' trucks). One race on each of the six tracks
  reached the finish and the next race in the headless tool with the translator, with the module, and in the game
  program: 18 of 18, no stop. Open: driven at 4:3 and the original's settings only; Baja and Ol' South with 1 to 2
  seconds left on the clock.
- **Loading picture**: the game that is loaded decides it (`Splash::show`, `OFFROAD_BACKGROUND` in every program);
  Off Road Challenge started from the launcher's program showed Cruis'n USA's. `assets/offroad-splash.png` is the
  picture the user sent. The resource is in all four programs (since 12 December 2026 in the one program); the loading window itself was not captured.
- **The picture against MAME**: the software renderer is MAME's to the pixel in about 82,800 frames of all three
  games (one frame of boot text differs by a palette's timing); OpenGL and Vulkan at 1x differ in 0.05 to 0.1 % of
  the pixels after a shader fault was corrected (every polygon a row and a column short). GRAPHICS.md, "Against
  MAME"; the test: `tools/mamecmp`.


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

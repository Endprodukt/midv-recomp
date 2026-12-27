<p align="center"><img src="pc/assets/launcher-logo.png" alt="MidV Recomp - V-Unit Recompiler" width="460"></p>

# MidV Recomp

<a href="https://recomplauncher.com/game/midv-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Cruis'n USA, Cruis'n World, Off Road Challenge, Cruis'n Exotica, California Speed, San Francisco Rush, San
Francisco Rush The Rock and San Francisco Rush 2049** - eight arcade racers by Midway and Atari Games, 1994 to 1999 - as standalone programs for Windows and Linux, statically recompiled from the original ROMs.

No emulator runs underneath: the programs of each board's processors (the one that runs the game and the one of the
sound board) are translated to C++ and compiled when the package is built. A game runs that code
and nothing else - no interpreter, no translation at run time. (California Speed and San Francisco Rush still hand single
instructions to an interpreter: 1,326 beside 362 million recompiled blocks in a test run of California Speed.) San Francisco Rush 2049 is the
exception so far: its sound board's program is interpreted, only the game's program is recompiled. The game logic is still the original, instruction for
instruction; around it are a GPU renderer, widescreen, force feedback and a launcher.

> **New: the three San Francisco Rush games** - San Francisco Rush, The Rock and Rush 2049 (with its Special Edition). They are
> playable, but still **beta: they have not been tested extensively yet**, and I am counting on feedback from the
> community. What works, what does not, on which track, with which wheel or pad - every report helps, also
> "everything works": **[write one here](https://github.com/Endprodukt/midv-recomp/issues/new?title=Rush%20beta%3A%20)**.
>
> **Online play is open for testing** - unfinished and hardly tested: [please tell us how it went](#online-play-open-for-testing).
> You need your own ROM sets - none are included.

| | |
| --- | --- |
| ![Cruis'n USA](pc/docs/images/cruisn-usa.jpg) | ![Cruis'n World](pc/docs/images/cruisn-world.jpg) |
| ![Cruis'n Exotica](pc/docs/images/cruisn-exotica.jpg) | ![California Speed](pc/docs/images/california-speed.jpg) |
| ![Off Road Challenge](pc/docs/images/off-road-challenge.jpg) | ![San Francisco Rush](pc/docs/images/san-francisco-rush.jpg) |
| ![San Francisco Rush The Rock](pc/docs/images/san-francisco-rush-the-rock.jpg) | ![San Francisco Rush 2049 Special Edition](pc/docs/images/san-francisco-rush-2049.jpg) |

*All eight games with the enhancements on at 16:9: Cruis'n USA, Cruis'n World, Cruis'n Exotica, California Speed, Off Road
Challenge, San Francisco Rush, The Rock and Rush 2049 Special Edition.*

| ![The launcher](pc/docs/images/launcher.png) | ![Big Picture](pc/docs/images/big-picture.jpg) |
| --- | --- |

*The launcher, and its Big Picture mode for the gamepad.*

## Games

| Game | Version | Board | State |
| --- | --- | --- | --- |
| Cruis'n USA | 4.5 | Midway V-Unit | all 14 tracks and the full "Cruise the USA" tour |
| Cruis'n World | 1.3, 2.4, 2.5 | Midway V-Unit | all tracks and the world tour to the ending (2.4, 2.5); 1.3 is new and little tested |
| Off Road Challenge | 1.63 | Midway V-Unit | playable, all tracks driven to the finish ([status](pc/docs/OFFROAD_STATUS.md)) |
| Cruis'n Exotica | 2.4 | Zeus 2 | playable, with the enhancements of the other games |
| California Speed | 2.1a | Seattle (3dfx Voodoo) | playable, up to 60 pictures a second in the race ([details](pc/docs/CALSPEED.md)) |
| San Francisco Rush | 1.06 | Flagstaff (3dfx Voodoo) | **beta** - playable, up to 60 pictures a second in the race ([details](pc/docs/RUSH.md)) |
| San Francisco Rush The Rock | 1.2 | Flagstaff (3dfx Voodoo) | **beta** - as San Francisco Rush |
| San Francisco Rush 2049 | Special Edition 1.00 (the default: it has more tracks), 1.04 | Vegas (3dfx Voodoo 3) | **beta** - playable, up to 60 pictures a second in the race; its sound program is interpreted ([details](pc/docs/RUSH2049.md)) |

Only these versions run. Rush 2049's "Tournament Edition" (`sf2049te`) and other revisions of the Rush games are not supported.

## Quick start

1. Download the package from [Releases](https://github.com/Endprodukt/midv-recomp/releases) and unpack it anywhere.
2. Put your own `crusnusa.zip`, `crusnwld.zip`, `offroadc.zip`, `crusnexo.zip`, `calspeed.zip`, `sfrush.zip`, `sfrushrk.zip`
   and / or `sf2049se.zip` (MAME ROM sets) into the `roms` folder. The last four also need their hard disk, as MAME keeps it:
   `roms/calspeed/calspeed.chd`, `roms/sfrush/sfrush.chd`, `roms/sfrushrk/sfrushrk.chd`, `roms/sf2049se/sf2049se.chd`.
   (`roms/calspeed.chd` and so on, right beside the zip, works too.)
   For Rush 2049 1.04 instead: `sf2049.zip` and `roms/sf2049/sf2049.chd`; the version is chosen on the game's page.
3. Run `MidV Recomp Launcher.exe` and press **PLAY**. Bind your wheel, pedals or pad under **Controls**.

Windows 10 / 11 (64 bit) and a graphics card with OpenGL 4.5 or Vulkan.

**Updates:** releases from 0.8 on tell you when there is a newer one, show what it brings and install it if you say yes; settings, saves,
ROMs and textures stay. The question can be switched off on the launcher's **About** page.

**Linux and Steam Deck:** a package of its own, `MidV-Recomp-<version>-Linux-x64.tar.gz` - the same games, settings and saves. Unpack it, put
your ROM sets into `roms`, add `MidV Recomp Launcher` to Steam ("Add a Non-Steam Game") and start it in gaming mode: it opens
as Big Picture and is played with the Deck's controls ([its README](pc/docs/release/README-Linux.txt), [how it is
built](pc/docs/LINUX.md)). Tested without a screen on a PC so far, not on a Steam Deck. If you
try it, please [tell us how it runs](https://github.com/Endprodukt/midv-recomp/issues/new?title=Linux%3A%20).

**With [RecompLauncher](https://recomplauncher.com/game/midv-recomp):** the package carries a `recomplauncher.json`. The launcher shows
the eight games as eight tiles and asks for each game's ROM set (the zip stays where it is). Its setup step
(`MidV Recomp Launcher.exe --prepare`, no window) checks the copies of Cruis'n USA, Cruis'n World and Off Road
Challenge against MAME's sets by the ROMs' CRC and names a wrong one. The games start with `MidV Recomp Launcher.exe --play usa|world|offroad|exotica|calspeed|rush|rock|rush2049 --rom <zip>`, straight into
the game. Video settings are on each game's page; saves stay in `nvram` beside the programs, and the launcher's save
backups copy them.

## Online play: open for testing

**Unfinished and hardly tested.** Linked races - two players in Cruis'n USA, up to four in the other games - over the
internet or in the local network. So far they were tested only with several games on one PC, with simulated internet
lines in between. Expect games that do not find each other, lose the connection or run out of step.

In short: open **Multiplayer** - in the launcher, in Big Picture (Y or M) or in a running game's menu -, join one of the
**open rooms** in the list or press **Open a public room**. The host starts the game on all PCs at once; when it ends,
everyone is back in the room. No invite code, no port forwarding. A game you play alone says for a few seconds when somebody opens a room.
For friends only, there is the private room with a code as before. Every step is written out below:
[Linking several PCs, step by step](#linking-several-pcs-step-by-step).

**Please tell us how it went, also when it worked:** the launcher's button **Write feedback on GitHub** opens a prepared
report, or [write one here](https://github.com/Endprodukt/midv-recomp/issues/new?title=Online%20test%3A%20). More:
[pc/docs/NETWORK.md](pc/docs/NETWORK.md).

## Linking several PCs, step by step

One PC is one cabinet. Cruis'n USA links two, the other games up to four. There are two ways:

- **A room** (ways 1 and 2 below): you meet in the launcher, and one player starts the game on all PCs at the same
  moment. This is the easy way, at home and over the internet.
- **Local network, permanent** (way 3): for PCs that always stand together, like a row of cabinets. Set up once; from
  then on the games link whenever they are started, and everyone starts their own game.

### Before you start (every PC)

1. Unpack the **same version** of MidV Recomp on every PC.
2. Put the game's ROM set into the `roms` folder of every PC (California Speed and the three San Francisco Rush games also their hard disk), as in the
   [Quick start](#quick-start).
3. Start the game once alone on every PC, so that you know it runs there and the controls are bound.
4. The first time, Windows asks whether `MidV Recomp Launcher.exe` may use the network: **allow it**. In fullscreen
   that question can lie behind the game - if nobody finds the host, look for it there.

### Way 1: PCs at home, in the same network

All PCs hang on the same router (cable is better than Wi-Fi).

On the PC that hosts:

1. Start `MidV Recomp Launcher.exe` and choose the game, open the page **Multiplayer**.
2. Type **Your name**, press **Open a private room**.
3. Nothing to pass on: the room appears by itself on the other PCs of your network.

On every other PC (one, two or three of them):

4. Start the launcher, open **Multiplayer**, type **Your name**.
5. Under **Open rooms** the host's room is listed after a few seconds: press **Join** behind it. (If it is not
   listed: type the host's **Invite code** into the field below and press **Join the room**.)
6. The page now says "You are in the room. Nothing to do: your game starts by itself when the host starts it."

Back on the host's PC:

7. The list shows every player with a cabinet number (the host is cabinet 1) and the ping. When everyone is in the
   list, press **Start the game for everyone**.
8. On every PC the game starts by itself, shows "GAME STARTING - GET READY" until all have loaded - a slow PC is
   waited for, nobody starts without it -, and then opens on the selection of track and car for everyone together.
   Nobody has to put in coins or press START.
9. When the game ends (Esc), the launcher comes back with the room: the host's room is open again, and the other
   players are put back into it by themselves. When the host ends the game, it ends for everyone.
10. Another game next? The host picks it under **Game** in the room. Everybody stays in the room; each player needs
    that game's ROM set (who has not got it is marked in the list).

Cruis'n World exists in three revisions (Game settings, Version). In a room everyone plays the host's, whatever is set
on the other PCs.

### Way 2: players elsewhere, over the internet

**A public room** is the easy way: one player chooses the game, presses **Open a public room**, and it stands in the list on the page
**Multiplayer** of everyone who has the launcher or a game open, wherever they are. The others press **Join** behind it.

- Both PCs make a direct connection through their routers; nothing has to be set there. If it does not come about, the page
  says so after about fifteen seconds. That happens when one side's router (or its provider: mobile internet, some
  cable lines) gives every connection another port. Then let another player host, or use a private room.
- The list is kept by [ntfy.sh](https://ntfy.sh), a free public message service. Everyone can read there: the name you
  typed, the game, the number of players. Your internet address is not in it; it goes, encrypted, only to the player
  whose room you join or who joins yours.
- **Show public rooms** on the page switches all of it off; then nothing connects to that service.

**A private room** is for players you give the code to. The steps are the same as in way 1, with one difference: the host passes on the **Invite code** the page shows (for
example in a chat), and the others type it into **Invite code** and press **Join the room**. There is one code; it also
works for a player in the host's own network.

- The host's router has to let the others in. The launcher asks the router by itself (UPnP) and says so: "Asking your
  router...", then the invite code appears.
- If no invite code appears, the router refused. Then either forward **TCP and UDP port 7770** to the host's PC in
  the router, or let another player host.
- A connection without a public address of its own (DS-Lite, carrier NAT - common with cable and mobile internet) can
  join, but not host.
- The ping behind each name says what to expect: below 80 ms good, below 150 ms playable, above that the other cars
  lag behind.

### Way 3: PCs that always stand together (local network, permanent)

Once on every PC, in the launcher on the page **Local network**:

1. On the first PC: tick **Link this cabinet**, set **This cabinet is** to **Master**. It is cabinet 1.
2. On every other PC: tick **Link this cabinet**, set **This cabinet is** to **Slave** and give each one its own
   **Cabinet number** (2, 3, 4). For Cruis'n USA there is only number 2.
3. Leave **Master's address** on `auto` (the slave finds the master by itself) and **Port** on 7770, the same on all.
   Only if `auto` finds nothing: type the address the master's page shows behind "This cabinet's address".

From then on, every time you want to play:

4. Start the game on the master first (PLAY in the launcher, or the game's own program).
5. Start the same game on the other PCs. Each of them looks for the master's game when it starts, for up to twenty
   seconds: the master has to be running already, or come up within that time. The master itself does not wait for
   anyone. A slave that finds no master runs by itself; close it and start it again once the master runs.
6. As in the arcade: on every PC put in a coin and press START. The games then offer the linked race, as linked
   cabinets do.

There is no button that starts all PCs at once in this way - use a room (way 1) for that. To play alone again, untick
**Link this cabinet**. For Cruis'n World set the same revision on all PCs (Game settings, Version): two revisions do
not race each other, and a slave's game says so.

### In the game, and when it does not work

- A line at the lower edge of the picture says what the connection does (waiting for the others, a player left, a weak
  connection). Switches for it are on the pages Multiplayer and Local network under **In the game**.
- Nobody joins: check that everyone has the same version, that Windows' firewall question was allowed on the host,
  and that the code was typed right (the launcher says "That is not an invite code" for a typing error).
- **Copy the network log** and **Save a report file** on both pages collect what happened, to send with a report.
- More, also for the command line: [pc/docs/NETWORK.md](pc/docs/NETWORK.md).

## HD texture packs (optional)

Upscaled textures for all eight games, one download per game. The games run without them; take only what you play.

| Game | Download | Size |
| --- | --- | --- |
| Cruis'n USA | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Cruisn-USA.zip) | 287 MB |
| Cruis'n World | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Cruisn-World.zip) | 752 MB |
| Off Road Challenge | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Off-Road-Challenge.zip) | 511 MB |
| Cruis'n Exotica | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-Cruisn-Exotica.zip) | 1.08 GB |
| California Speed | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-California-Speed.zip) | 281 MB |
| San Francisco Rush | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-San-Francisco-Rush.zip) | 315 MB |
| San Francisco Rush The Rock | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-San-Francisco-Rush-The-Rock.zip) | 496 MB |
| San Francisco Rush 2049 | [Texture pack](https://github.com/Endprodukt/midv-recomp/releases/download/hd-textures/MidV-Recomp-Textures-San-Francisco-Rush-2049.zip) | 474 MB |

Unpack the zip into the folder with `MidV Recomp Launcher`, choose the game in the launcher, tick **Use replacement textures** on the page
**Video** and save. It shows from the next start of the game. The three San Francisco Rush packs need version 0.8 or newer. All packs
on one page: [HD texture packs](https://github.com/Endprodukt/midv-recomp/releases/tag/hd-textures).

**How they were made**

1. **Export.** The textures come from the games themselves. For the Cruis'n games, Off Road Challenge and California Speed a test
   version of the program without a picture drove the races by itself, many times over - tracks, cars in their
   colours, menus - and wrote down each texture the game used. For the San Francisco Rush games they were read
   straight from the game's disk image.
2. **Sorting.** Photographed pictures (roads, houses, landscapes) and drawn ones (writing, signs, displays, most cars) were
   separated, partly by eye, because they need different treatment.
3. **Upscaling with AI models**, mostly to four times the width and height: `4x-PBRify_UpscalerV4` by Kim2091 for the photographed
   pictures, `4xHDcube4` for the drawn ones, run with the tools of [chaiNNer](https://chainner.app). The models were picked by
   comparing many of them on the games' own pictures: they should make a picture sharper, not invent something new.
4. **Corrections.** Colours were brought back to the original's where a model had shifted them, edges around cut-out pictures cleaned
   and joints in skies and roads levelled, depending on the game.
5. **Packing** into one file per game in the graphics card's own format (BC7), with smaller sizes for the distance, so that the game
   loads it quickly.

Nothing was redrawn by hand. A texture that never came up during the export, and moving pictures such as the films, look as in the
original. The packs are made from the games' own artwork, which belongs to its owners; this is an unofficial fan project. Details and
how to build a pack yourself: [pc/docs/TEXTURES.md](pc/docs/TEXTURES.md).

## Main features

**Picture**
- OpenGL and Vulkan at up to 8x the arcade's resolution, with supersampling
- Real widescreen (16:9, 21:9): the 3D view is widened, not stretched
- Draw distance from 25 % to 600 % (not in California Speed), full-detail models at any distance
- Soft shadows, exact polygon corners, cars hidden correctly behind ground and scenery
- An evenly turning camera in the views from behind the car (Cruis'n USA, Cruis'n World)
- Texture packs (upscaled replacements of the games' pictures): [ready to download](#hd-texture-packs-optional), or
  [build one](pc/docs/TEXTURES.md)
- Analog controls with a live response graph each (Controls > Analog): deadzone, full point and linearity for the
  accelerator and brake (pedals or triggers); for a controller stick direct or relative steering (the stick turns the
  wheel, which stays where it is when let go) with sensitivity and linearity; wheels stay 1:1
- Bezels: a frame of your choice beside the picture (a PNG with a transparent screen, as RetroArch overlays; put it in
  `bezels` beside the programs and pick it per game on the Video page) - for 4:3 on a wide display, or 16:9 on 21:9
- Two presets: **Original** (the cabinet's picture and pace, nothing added) and **Modern** (every enhancement on) -
  each enhancement is also its own switch

**Game**
- Steady timing without the cabinet's slowdowns, or the machine's own timing
- Display sync (optional, off by default): the board's 57.9 Hz follows your display, every picture is shown equally long; the game then runs a few percent faster
- Rubber banding of the opponents adjustable from none to 150 %
- Operator settings and DIP switches in the menu, no service menu needed

**Controls**
- Keyboard, pads, DirectInput wheels, pedals and shifters, several devices at once, free binding
- Track, car and gears are chosen one entry per press with the keys or the d-pad; a wheel or stick chooses as on the cabinet
- Force feedback: *Vanilla* (exactly what the arcade computes) or *Modern* (built from the game's car physics:
  kerbs, collisions, surfaces, landings ...)
- Options menu inside the game; cabinet lamps as outputs for MameHooker and Hook Of The Reaper

**Not finished**
- Linked play, online and in the local network: [open for testing](#online-play-open-for-testing)
- More than the games' own ~29 pictures a second in Cruis'n USA, World and Off Road Challenge: see below

## How accurate is it?

Measured, not estimated - the tests are in the repository ([`pc/tools/mamecmp`](pc/tools/mamecmp),
[`pc/tools/ident`](pc/tools/ident)).

**The picture against MAME.** MAME runs a game, every access of its program to the video hardware is recorded,
and the recording is fed to this project's video hardware; Cruis'n Exotica runs in both side by side instead, with the same
inputs. Every pixel of every picture is compared, with the software renderer:

| Game | Frames compared | Frames that differ from MAME |
| --- | --- | --- |
| Cruis'n USA 4.5 - boot, attract mode, a race on each of the 14 tracks | 36,800 | **0** |
| Cruis'n World 2.4 and 2.5 - boot, attract mode, a race | 25,200 | **0** |
| Off Road Challenge 1.63 - boot, attract mode, a race on each of the 6 tracks | 20,800 | 1 |
| Cruis'n Exotica 2.4 - boot, attract mode, a race | 16,000 | **0** (1) |
| California Speed 2.1a - boot, attract mode, a race | 16,000 | 3 (2) |
| San Francisco Rush 1.06 - boot, attract mode, a race | 16,000 | **0** |
| San Francisco Rush The Rock 1.2 - boot, attract mode, a race | 16,000 | **0** |
| San Francisco Rush 2049 Special Edition 1.00 - boot, attract mode, a race | 16,000 | **0** (2) |
| San Francisco Rush 2049 1.04 - boot, attract mode, a race | 16,000 | **0** (2) |

Off Road Challenge's frame is two lines of boot text in another colour for a single frame (a palette written in mid-frame);
California Speed's are pictures the game changes while the screen is being drawn (two of them the same one, a text of the
power-up test that is erased).

(1) With MAME's drawing rules. Five things this project draws otherwise on purpose, as MAME leaves them out or has them wrong
by our reading of the game: the cars' shadows, the light on the car selection's floor, a depth offset, the transparent edges
of textures and a flicker in a menu.
(2) MAME sometimes draws a picture and does not show it until the next change (177 frames of California Speed's power-up
test, one and two frames in Rush 2049). For these games it was made to show every picture it draws. In all games with a 3dfx chip
one more thing was set to MAME's way for the test: MAME takes a new texture palette late, which gives wrong colours here and
there.

**The graphics card's picture** (OpenGL and Vulkan, at the arcade's own resolution, against the software renderer):

| Game | Pixels that differ in a race picture |
| --- | --- |
| Cruis'n USA, Cruis'n World, Off Road Challenge | 0.05 to 0.1 % (any difference) |
| San Francisco Rush, The Rock | 0.04 to 0.06 % (any difference), 0.001 to 0.02 % by more than 24 of 255 |
| San Francisco Rush 2049 Special Edition | 1.9 % (any difference), 0.03 % by more than 24 of 255 |
| California Speed | up to 0.5 % by more than 24 of 255; two thirds of the pixels by a few steps |
| Cruis'n Exotica (attract mode) | none by more than 6 of 255; rounding |

Single texels and edges, small differences of colour; nothing missing or displaced. California Speed's board draws in 65,536
colours with a dither pattern, the graphics card draws the same without the pattern. Of the five newer games only two
pictures each were measured.

**The recompiled code against the interpreters.** A test tool runs each game twice - once on MAME's CPU
interpreters, once on the recompiled code - and compares the machine's memory and the sound output:
**bit for bit the same** in all 13 test cases (5,000 frames each, Cruis'n USA, Cruis'n World and Off Road Challenge,
several settings). The other games were compared the same way when they were added, in shorter runs.

**Nothing but recompiled code** (the same three games). In 130 test runs across the four program versions, no block was
entered that the recompiled module lacks and no instruction was interpreted; these games' program has no interpreter to fall
back on.

**Limits of these tests:** the enhancements (widescreen, draw distance, soft shadows ...) have no counterpart in
MAME and are not part of the comparison; races were compared for their first 80 seconds, in the five newer games one race each; "the same as MAME" is not
"the same as the cabinet" where MAME itself differs from the hardware. Details:
[pc/docs/GRAPHICS.md](pc/docs/GRAPHICS.md) ("Against MAME"), [pc/docs/RECOMPILATION.md](pc/docs/RECOMPILATION.md).

## For developers: the 60 Hz problem

The V-Unit games compute a new picture every second refresh in a race (about 29 a second). We tried two ways to show more;
neither is good enough, and both are **out of the launcher** for now. The code of both is still in the tree.

**1. Pictures in between** (`pc/src/machine/vunit_interp.cpp`, `--interpolate 1`)

Three generations: pairing finished 2D polygons on the screen; moving each object's projected points; and finally
the method of [konami-viper-recomp](https://github.com/spita90/konami-viper-recomp) and
[VCThunder](https://github.com/mourix/VCThunder) - a second machine runs the game's own drawing routine again with
every object half a step back.

- *What works:* the second run with nothing changed reproduces the game's polygons exactly (10 million per game, 0
  different); frame pacing is clean; most of the picture moves at every refresh.
- *Why it is out:* it was never free of small glitches when played. The HUD, particles, smoke and model-swap
  animations stay at the game's rate; objects new in the picture are not on their way; where two things swap their
  drawing order, the wrong one can be in front for a picture. Other projects accept exactly these leftovers.

**2. The game's own rate, doubled** (`MidVUnit::native_rate`, `--native-rate 1`, Cruis'n USA only)

The way of [gauntletdarkleg](https://github.com/meathax/gauntletdarkleg): Cruis'n USA scales movement by the time a
frame took (`NFRAMES`), so the frame governor is answered after one vblank instead of two. Processes that move things
on the road run every frame; everything else (texts, timers, sequences) is held to its original pace.

- *What works:* every refresh is a real game picture; race clock, countdown and checkpoints match the original.
- *Why it is out:* the game is only mostly delta-timed. A reading of the original source found about 30 places that
  act once per call instead of per time - gravity, slide recovery, the opponents' steering, camera smoothing,
  effects. The handling changes. Each place would need its own correction, measured against the original.

**Not tried:** correcting those ~30 places one by one. Cruis'n World and Off Road Challenge were measured at a frame per
vblank (12 December 2026, PERFORMANCE.md): World keeps its pace, Off Road's truck gathers speed twice as fast. The full account with measurements: [pc/docs/GRAPHICS.md](pc/docs/GRAPHICS.md) (pictures in between),
[pc/docs/PERFORMANCE.md](pc/docs/PERFORMANCE.md) (native rate), [pc/docs/STATUS.md](pc/docs/STATUS.md) (what four
other projects do).

## Building

Visual Studio 2022, CMake 3.20 or newer and your ROM sets (the recompiler reads them); all libraries are in the
repository.

```
cmake -S pc -B pc/build -DCRUISN_ROMS=<folder with the ROM zips>
cmake --build pc/build --config Release
```

The program (Windows and [Linux](pc/docs/LINUX.md)) lives in [`pc/`](pc). [`original-source/`](original-source) is Cruis'n USA's original 1994 source
code, unchanged - the reference for every patch. More: [how the recompilation works](pc/docs/RECOMPILATION.md),
[state and open work](pc/docs/STATUS.md).

Bug reports and pull requests are welcome: [issues](https://github.com/Endprodukt/midv-recomp/issues). Please
include your graphics card, the renderer and your `midvunit.ini`.

## Credits

- **Cruis'n USA** and **Cruis'n World** were created by **Eugene Jarvis** and his teams at **TV Games, Inc.** and
  **Midway Games** under licence from **Nintendo**; **Off Road Challenge** and **Cruis'n Exotica** are by **Midway
  Games**, **California Speed**, **San Francisco Rush**, **San Francisco Rush The Rock** and **San Francisco Rush 2049** by **Atari Games**.
- **[historicalsource](https://github.com/historicalsource/cruisin-usa)** preserved and published Cruis'n USA's
  TMS320C31 assembly source. This repository is a fork of it.
- **[MAME](https://www.mamedev.org)** - **Aaron Giles** and the MAME contributors. Their V-Unit, Zeus and Seattle drivers, CPU cores,
  Voodoo and DCS audio emulation are the foundation of the hardware side and the reference the recompiled code is tested against.
- **[Dear ImGui](https://github.com/ocornut/imgui)**, **[miniz](https://github.com/richgel999/miniz)**,
  **[volk](https://github.com/zeux/volk)** and the Khronos **Vulkan headers**.
- Windows version by **Endprodukt**, 2026, written with [Claude Code](https://claude.com/claude-code).

## Licence

- The code in `pc/` is under the **BSD 3-Clause** licence, like the MAME code it builds on: see [LICENSE](LICENSE).
- Third-party libraries keep their own licences: [pc/docs/release/LICENSES.txt](pc/docs/release/LICENSES.txt).
- The games are **not** covered by any of this. The source code in `original-source/` is (c) 1994 TV Games, Inc.; ROMs,
  names and artwork belong to their owners, and no ROM is distributed here.

This is a fan project, not affiliated with or endorsed by Midway, Nintendo or their successors.

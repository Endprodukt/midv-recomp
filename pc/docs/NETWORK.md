# Linked play

State of 27 November 2026; Cruis'n Exotica since 16 December 2026, California Speed since 18 December 2026, San Francisco
Rush and The Rock since 25 December 2026 (up to four: "San Francisco Rush" below). Cruis'n USA
links two cabinets, Cruis'n World, Off Road Challenge, Cruis'n Exotica and California Speed up to four. One game hosts a
room, the others join it - on the local network or over the internet. Cruis'n Exotica's link is a FireWire bus, not the
V-Unit games' twelve lines: see "Cruis'n Exotica" below; California Speed's is Ethernet: see "California Speed".

## The pages

Two pages of the launcher since 24 December 2026 (one, "Network / Link", before; the user: each its own tab):

- **Multiplayer** ("Online" until 27 December 2026) - the public rooms (next section) and the private ones
  (`src/net/waitroom.cpp`). "Open with an invite code" asks the router for the port (UPnP) and shows
  one invite code to pass on; the others type it in and press "Join the room". "Open rooms" lists the rooms that are
  open in the own network, with a Join button each.
- **Local network** - cabinets that stand together, for example two machines side by side. A lasting setting, off by
  default (`[network] mode = 0`). "Link this cabinet" on: "This cabinet is" Master (`mode = 1`) or Slave (`mode = 2`), a slave's "Cabinet
  number" 2 to 4 (`cabinet`; the master is 1), the "Master's address" (`address`: `auto` - the slave looks for the
  master in the network when a game starts, for its own game, up to twenty seconds - or an address) and the "Port"
  (`port = 7770`, the same on all). From then on the cabinet's games link by themselves whenever they are started,
  also directly without the launcher; a slave that finds no master runs by itself. No waiting room.

In a room, every launcher shows the same list - cabinet 1 the host, 2 to 4 in the order they came; a full room turns a
player away, and a player who cannot reach the host learns it here, not in the game. The host presses "Start the game
for everyone": every launcher closes the waiting room and starts the game - the host's as the room's host, the others'
joining it - and the games link as described below. A joining game waits up to fifteen seconds for the host's game.

What the page says while a room is open (23 December 2026): one line of state at the top ("Asking your router...",
"Your room is open. Pass on the invite code and wait here for the players.", "N players are here. Start the game when
everyone is in.", a guest: "You are in the room. Nothing to do: your game starts by itself when the host starts it."),
behind each guest its **ping** to the host ("ping 30 ms - good" below 80, "playable" below 150, "slow: the other cars
will lag behind" above), what helps when the router did not open the port, and the code for players in the same network.
Below, the section "In the game" with the switches of the next section, and under "Trouble" the button "Save a report
file" (see "The logs" below).

No server: the host's launcher is the meeting place, on the port its game uses afterwards. The waiting room speaks
lines of text ("HELLO|name", "ROSTER|game|cabinet|1:name|2:name", "START|game", "FULL", "ROMS|game|0 or 1"); the game's link is another
connection on the same port, made when the game runs. The numbers in the game are given again by the host's game in
the order the games connect, so a player's number in the race can differ from the one in the list.

Tested in the test tool (`WAITROOM=host:<port>:<game>:<guests>` and `WAITROOM=join:<address>:<port>:<name>`): a host and
three guests see the same list with cabinets 1 to 4, and at the start each guest is told the game, its cabinet and the
host's address; a player who comes after the start finds no room. In the launcher's window (20 December 2026, two hidden
launchers on one PC): a California Speed room opened, joined with an invite code and started; both games linked as
cabinets 1 and 2. The other games were not started from a room.

**Open for testing** since 20 December 2026 (greyed out before, from 11 December): the page's notice says that it is
unfinished and hardly tested, and "Write feedback on GitHub" opens a prepared issue (`online_feedback_url`).

## Another game in the same room (27 December 2026)

The host's page has a list "Game" while the room is open (`room_game_choice`, launcher.cpp; `WaitRoom::change_game`): any time before
the start, so after a race as well, when everyone is back in the room. The others stay in; the list of players that goes to
them carries the game anyway, their page says "The host has changed the game: ... is next.", and the start names the game. Launchers from before
follow too. The public list shows the new game a moment later (`reach::change`; going through the games puts one line there, not eight). A game whose ROM
set the host has not got cannot be chosen, nor Cruis'n USA with more than two players. A guest's launcher tells the host whether it has the set
("ROMS|game|0"): the host sees "no ROM set for this game there" behind the name, the guest is told as well. The host can start
all the same. Another revision set for the game (Game settings, Version) goes to an open room too. Only the host chooses.
Test aid: `CRUISN_ROOM_GAME=<game>`, a hundred pictures before `CRUISN_ROOM_START`.

## Public rooms (27 December 2026)

The user: rooms that others see without a code, without a server of our own, to be used from the game's menu - "ich muss
immer sehen, ob jemand gerade Räume offen hat" - and the old way kept. Three parts:

**The list** (`src/net/reach.cpp`, namespace `reach`). ntfy.sh keeps messages on a "topic" for some hours and hands them to
whoever listens. Topic `midv-recomp-rooms-2`, one line per message:

    MIDV2|o|<id>|<mark>|<minutes>|<game>|<revision>|<release>|<cabinets>|<players>|<w or p>|<name>
    MIDV2|x|<id>|<proof>

`o` a room that is open (w: waiting, p: in a game), repeated every 5 minutes in the first hour, every 10 later, at once when
the players change; it counts for `<minutes>`, so a room whose PC went off is gone by itself. `x` closed; the proof is what `<mark>` was made
from, so only the host can close it. The id is the host's public key. No address is ever in the list. A launcher and a game
listen (one open connection, nothing sent), and read the last 30 minutes at the start. ntfy.sh's free limits, per internet address: about 250
messages a day, 60 at once; a room open all evening needs about 40. Messages carry `Firebase: no`.

**The way in.** A guest writes to the room's own topic (`midv-room-<id's first 40>`) its fresh public key and its addresses,
sealed for the host (X25519, ChaCha20-Poly1305: `seal.h`, checked with the vectors of RFC 7748 and 8439); the host answers with its
own, sealed for that guest. What stands on ntfy.sh is not readable for others.

**The direct line** (`src/net/tunnel.cpp`). Each side asks two STUN servers (Cloudflare, Google) for its address as
seen from outside, then both send to each other at once until the routers let it through (UDP, IPv4 and IPv6, also the
own network's addresses). Over it go the waiting room's and the game's TCP connections and datagrams: the guest's
launcher and game talk to a port on 127.0.0.1, the host's end hands it to the room's port. TCP inside it is kept in order by numbered pieces and
confirmations of its own; datagrams go as they are. All of it is sealed. Nothing in the games' link code knows of it. The room's port is not opened on the router; with `upnp` on, only the line's own port is (room port + 1) - the guest's only
on a second try. Lost after 20 seconds of silence.

In the program: the page's table (`rooms_list`) in the launcher, in Big Picture (Y or M) and in the pause menu of all eight games; "Multiplayer (2)" counts the
rooms that can be joined. From a game's menu see "Joining from a game" below; opening a room there ends the game first, and the program comes back with the room (`g_room_go`, main_win.cpp). Playing alone, a game shows a box for
8 seconds when a room opens. After a room's game everyone is back in the room, under the same id. A pause-menu SAVE in a room's
game no longer writes the room's address into the ini (`Settings::Network::enter_room`).

`[network]`: `rooms_show = true` ("Show public rooms"; off: no connection at all), `rooms_notice = true` ("Say in a game when a room opens"),
`rooms_server = https://ntfy.sh` (any ntfy server; everyone who wants to meet needs the same).

**Tested**, on one PC. The line, in Linux with two simulated routers between two network namespaces: usual home routers 25 ms and 40 ms / 8 % loss - there in
0.7 and 0.9 s, 2 x 300 KB unchanged, 180 of 180 and 148 of 180 datagrams back; a strict router against an open line: there; 8 seconds without a line: survived;
the host leaves: the guest is told, the list empties; **a strict router (another port for every connection) against a usual or a strict one: not
possible, said after 15.6 s**. With hidden launchers and a stand-in for ntfy.sh: World, Exotica, Rush and California Speed opened, joined, started
to the selection and back in the room; joining from the menus of USA, Exotica and Rush; opening from Exotica's; a private room; no
server; two Linux launchers in a room. The real ntfy.sh took and gave back one test line, the real STUN servers answered. **Not tested: two PCs in two
homes, a race played by people, more than two players over the line, UPnP for the line's port.**

Test aids: `CRUISN_ROOMS=http://127.0.0.1:<port>` (a stand-in for ntfy.sh; without it a hidden test asks no server), `CRUISN_STUN=ip:port,ip:port`,
`CRUISN_ROOM=public:<game>` / `first` (joins the first room of the list), `CRUISN_NAV` (presses in the menus, not in the launcher after a room's game).

**A room port below 1024** (27 December; "the room answers, but no direct connection to it comes about: one of the two routers ..."
in the user's network.log, a 0.8.0 host): up to 0.8.0 a guest threw away every address with such a port ("none of the other side's 0 addresses").
Now a guest takes them, and a host with such a port has its line on port + 20000. With an address list that holds nothing usable, the guest says so
at once. Seen from the log and rebuilt on one PC; not proven for that host.

**"no free port on this PC"** (27 December, in a test here): the guest's end needs one number free for TCP and UDP. Windows keeps ranges of UDP ports back for
Hyper-V and WSL (`netsh interface ipv4 show excludedportrange protocol=udp`; here 56175 to 56696), and all thirty numbers it gave for TCP lay in one.
Now it picks for TCP and for UDP by turns.

### Private rooms

The user: "wenn man den sieht (schloss daneben) und man joinen will braucht man einen code ... der code kann selbst festgelegt werden", in a window
"Enter password". The host chooses 4 to 12 letters or digits (capital or small is the same; `[network] room_password` keeps them). The room is on the
list as `MIDV2|k|...` with the fields of `o`: 0.8.0 leaves the line out, it has nothing to type a password in. The guest's password goes with its
addresses, sealed for the host alone; a wrong one is answered with "!code" and nothing else - no address, no line. One question a second and
500 in all: nobody guesses it. `WaitRoom::line_only`: such a room does not answer the search on the local network and turns away who
connects from another PC, and its game is found by nobody there either; but the running game's own port takes a cabinet of the local network that
knows the address, as always. In the program the password stands behind the id or the secret (`<id>:<password>`, `reach::code_of`), so every way
back into the room carries it. The report file leaves it out. The old rooms with an invite code are "Open with an invite code": in no list, the router's port open.

More than eight rooms scroll in a frame of their own.

### Joining from a game

The user, 27 December: "wenn man joined dann wird das aktuelle spiel geschlossen und das andere geöffnet". The room is joined at once and the game goes
on (`GameMenu::room_tick`, `room_tick` in launcher.cpp); the menu's page shows the room, a box over the game says that one is in it. When the host starts, the
game ends and the program starts again with `--play <game> --room-play` (main_win.cpp): the host's revision for this start only, for a public room the
direct line made anew behind the loading picture (`public_line`), then the room's game as from the launcher. Ending the game
while in a room opens the launcher in that room (`room_args_now`). Not in a game that is linked itself.

### Chat

`src/net/chat.h`: the lines, and whether there is somebody to read them; up to 120 letters (Latin-1), eight lines in ten seconds from one player.
In the room over the waiting room's connection ("HELLO|name|release|chat", "CHATS", "CHAT|..."), in a linked game as a packet `FC CHT` that goes only to a
game that said it knows it (byte 50 of the host's FE packet, byte 2 of the guest's FD packet): 0.8.0 in the same room plays on without. The host passes lines on.
The room's page has the lines and a field; over the running game a line stands nine seconds at the left edge, and T (Controls, "Chat"; no pad button by
default) or the pause menu's "Write to the other players" opens a box while the game goes on. The keyboard is the box's then, wheel and pedals stay the game's.

**Keys on the screen** (`text_field`, `screen_keys`): with a pad, a finger or the mouse, for every text on the Multiplayer page and the chat. They come when a text field is chosen
with the pad, or with the button "Keyboard".
After Enter or a click on "Send" the cursor stays in the room's line (0.8.1 as released: only the first message, it went on to the button "Keyboard").

**Tested** the same way as above, hidden on one PC: Exotica, California Speed, USA and Off Road joined rooms of other games; from Exotica and California Speed on into the host's
Rush and Exotica and to the selection; chat both ways in room and race, typed by keyboard and by pad; right and wrong password, back in a private room after its
game; an older host (0.8.1 before this) with a new guest; a private room between two Linux launchers. **Not tested: a real pad, a touch screen, two PCs.**
A trap: two programs on one PC can listen on the same port (SO_REUSEADDR), so tests stay away from 7770, where the user's own room may be open.

Test aids: `CRUISN_ROOM=private:<game>` (password: the ini's `room_password`, also for `first` and `CRUISN_JOIN`), `CRUISN_JOIN` (a game joins the first room of the list),
`CRUISN_CHAT=<text>` (written as soon as somebody can read it), `CRUISN_CHAT_OPEN` (the box over the game, with its keys).

### Voice chat (28 December 2026)

The user: "können wir voice chat für die rooms hinzufügen? diese müssen dann aber auch im spiel funktionieren", with push to talk on any key and a choice
of microphones. Off until the player switches it on (page Multiplayer, "Voice chat"); in rooms and their games, not between cabinets of a local network.
Everything of it stands under one line that folds, closed at first ("Voice chat: on"), and push to talk's key and button are bound right there (`talk_bind`; the boxes are
the Controls page's, `binding_cell`): what is bound there holds for both families of games, except where the other family uses it for something else.

**Its way** (`src/net/voice.h`). No connection of its own: datagrams of its own kind (`D8 01`, the connection's key, the speaker's cabinet, flags, number, frame; ten bytes
and the frame) over the UDP socket that is there already - the waiting room's on the room's port, in the game the link's -, and so through a public room's
sealed direct line too. The host passes each voice on, also with its own voice chat off. All of it on the thread that reads the socket (`DatagramReader`): a menu, a
loading track hold nobody up, and no packet of the game waits for a voice. The host gives each guest a key over TCP, only to a program that said it knows the
voice chat ("HELLO|name|release|chat|voice", "VOICES|key"; byte 52 of the FE packet, byte 4 of the FD packet): an older one in the same room
gets nothing of it. A hello a second says who listens; nobody is sent to who does not. At most 75 datagrams a second are taken from one player. A room by invite code or in
the own network carries the voices as open as it carries the game; a public or private room's line is sealed. Where no datagram gets through (UDP
blocked), the game goes on over TCP and there is no voice: a voice over TCP would come late and hold up the game's own packets.

**Its sound** (`src/audio/voice_chat.h`, one thread, launcher and game alike). Opus 1.6.1 (`third_party/opus`, BSD: made for speech, free, takes losses), 48 kHz mono, 20 ms a
frame, about 24 kbit/s - with every header some 50 kbit/s a voice -, each frame with a coarse copy of the one before, so that a single lost datagram is filled from
the next. 48 kHz is what Windows mixes in; 20 ms is Opus' usual frame: shorter ones send more headers than speech, longer ones add delay. Each speaker has a buffer of
60 ms at first; it grows by a frame when one comes too late (200 ms at most) and shrinks after ten quiet seconds (40 ms at least), by blending two frames. The voices go to
a sound stream of their own (`AudioOut`, 30 ms): Windows or the sound server mixes it with the game's, whose sound path is not touched; a soft limit above 70 %.

**The microphone** (`src/platform/audio_capture.h`; Linux: `platform/linux/audio.cpp`) is open only with voice chat on, not muted, and somebody in the room who can hear it
- or while "Test the microphone" runs, and then nothing is sent. Empty `voice_mic` is Windows' default for calls and follows it; a chosen one that is gone is looked for
every two seconds, never replaced by another. Push to talk (action `talk`, G by default, one binding per family of games as the others; 160 ms go on after the key) counts as
let go when no picture came for half a second. The noise threshold (`voice_gate`, -45 dB, -70: off; the user: "es muss ein noise floor threshold geben den man einstellen
kann") holds with the key and without: only what is louder is sent, 60 ms from before and 400 ms after; the level's bar is grey below it. Where nothing can be drawn over
the picture (the CPU's renderer) only push to talk sends, for who speaks is always shown: "You are speaking" and the others' names, over the game and in the launcher.

[network] `voice`, `voice_push_to_talk`, `voice_mic`, `voice_mic_volume`, `voice_mic_off`, `voice_gate`, `voice_volume`. Who was muted stays so when the program starts anew
with the room (environment `CRUISN_VOICE_MUTED`), not longer. network.log has a line for each speaker every ten seconds: frames, lost, too late, filled in, the buffer.

**Checked** (28 December, all on one PC, hidden, spoken WAV files as microphones; what was heard was compared with what was said):
- Room, game, back in the room: all eight games, two programs each, World with three and four too; also a public room with a stand-in for ntfy.sh. Every voice arrived in every
  direction, 0 frames lost, 45 to 90 ms from microphone file to mix - the devices' own time comes on top. While the game loads there is a gap: 0.5 to 2 s, up to 7 s (The Rock).
- `VUNITCOMM_NET=40,30,5` (40 ms, 30 ms jitter, 5 % loss): 126 to 157 ms, 22 to 35 of about 490 frames lost and filled in, understandable by its likeness to the original (0.91 of 1).
- An older guest (v0.8.2) among two new ones, an older host, the host with voice off, a microphone gone for six seconds, muted, the own microphone off: as described above.
- The link with and without voices, World with two programs for 62 s (into the race) and with four for 42 s: 57.8 to 57.9 frames a second in both, the same number of packets, longest pause
  between the game's packets 34 to 97 ms with and 34 to 102 ms without. California Speed the same. The voice thread takes 1 to 3 % of one core.
- The noise threshold: 3 s of noise at -52 dB and 3 s at -25 dB in turn. At -45 dB only the loud part is sent, plus 0.4 s after it, with push to talk held and without; off or at -60 dB: both; at -15 dB: nothing.
- Linux: two programs in a room and in World; push to talk bound on the page with a virtual pad's button and held, in the room and in the game: sent only while held.
- The sound stream's 30 ms: 16 to 39 ms queued, never dry in 6 s (Windows, silence played).
Not checked: a real microphone or headset (Windows' were only listed, Linux' SDL recording never opened), two real homes, a real pad or wheel for push to talk, a Steam Deck, echo from loudspeakers (nothing removes it: a headset, or push to talk).

Test aids: `CRUISN_VOICE_MIC=<wav>` (48 kHz, mono, 16 bit; played round and round as the microphone), `CRUISN_VOICE_OUT=<wav>` (what is heard, instead of a device),
`CRUISN_VOICE_TALK=1` or `<on>,<off>` seconds (the key), `CRUISN_VOICE_GONE=<from>,<to>` (the microphone unplugged), `CRUISN_FOLDS=1` (every folded part of a page open), `VUNITCOMM_NET` as the link's. A hidden program opens no device.

## Online play made dependable (24 December 2026)

The user's report of 23 December, two PCs over the internet, Cruis'n World: the host - the slower PC - started the game,
the guest's game was already there and went to the selection, the host was not in the game. A try with Cruis'n USA had
worked. Esc closed the game and the launcher with it. Two invite codes. "So treffen sich ja nie Spieler die sich nicht
kennen."

**The cause: two revisions.** The guest's PC had Cruis'n World on revision 1.3, the default is 2.4, and the room did not
pass the revision on. Reproduced with two hidden game programs on one PC (host 2.4, guest 1.3): the host's game starts
anew (board test, "WAITING FOR CHALLENGERS"), the guest goes to the selection and races alone - the packets look as in
the guest's network.log of that evening. With both on 1.3 the pair reaches the selection and the race together. Cruis'n
USA has one revision, so it worked. The host PC's own log was not seen: that it ran 2.4 is the likely case, not proven.

What was changed:

- **The room has the game's revision.** The host's launcher tells it (`VERSION|<revision>|<release>` with the list, and
  `START|game|revision`); a guest's launcher starts that revision for this game, its own setting stays as it is
  (`room_tick`, Cruis'n World only - the other games have one revision). The page shows it ("Cruis'n World, revision
  2.4"; a guest with another setting: "The host plays revision ...: for this room your game starts in it too").
  Both launchers also tell their release of MidV Recomp (`HELLO|name|<release>`, `assets/version.h`), and the page warns
  when they differ. The link itself carries the revision too (the host's first packet, FE): a guest's game with another
  one writes it to network.log and says so over the game, whatever the notices' switches say ("The host plays another
  revision of this game ...") - that is the local network's case, where no room sets it.
- **Nobody goes alone** (the user: "es muessen alle Teilnehmer warten, im Ladescreen, bis alle startbereit sind").
  Before, the host gave the word after 45 seconds whoever was missing, and a guest went by itself after 60. Now a game
  that is connected is waited for as long as it loads (five minutes at most); the loading picture says for how many
  ("WAITING FOR 1 PLAYER TO LOAD ...", a guest without the host: "CONNECTING TO THE HOST ..."). A game that has not
  connected within 90 seconds is not coming: the host goes on with those that are there; a host nobody came to and a
  guest that does not reach the host's game end and go back to the room, which says why.
- **Back to the room.** The launcher and the games are one program, and it ended with the game. Now a game from a room
  starts the program again when it ends (`RoomBack` in main_win.cpp: `--room-return host|join --room-game ...
  --room-port ... --room-address ... --room-reason ...`, out of the starter's job): the host's room opens again on the
  same port, with the router's port kept; a guest's launcher looks for the host's room every three seconds, up to ten
  minutes ("Looking for the host's room ...", "Stop looking"), and is back in it by itself. A launcher that asks while
  the host's game still runs is told so by the game (`INGAME`, vunit_comm.cpp: a connection that begins with `HELLO|`
  is a launcher's, not a cabinet's) and says "The host's game is still running". The "Host disconnected" box is left
  out for such a game; the page says "The host has ended the game."
- **One code.** The page showed two, one for players elsewhere and one for the own network, because a PC in the host's
  network usually cannot reach the router's outside address. Now the one code does both: when its address is not
  reached, the launcher looks for the room in its own network on that port (`room_join_address`). Only a room whose
  router did not open the port shows the own network's code.
- **The router's port stayed open only for a moment** (found on the way): the game's own thread that asks the router
  (`room_announce_start`) ran its loop only with a lobby set and closed the port at once without one. The players
  already connected stayed, but nobody could come after them, and a second game was shut out. It now holds the port
  until the game ends.

Tested, all hidden on one PC (`CRUISN_ROOM=open:<game>`, `join:<address>`, `code:<address>`, `CRUISN_ROOM_START`,
`CRUISN_RETURN_SHOT_AT`): two launchers, a room, the game started from it and both back in the room afterwards, for all
five games; Cruis'n World with the host on 2.4 and the guest set to 1.3 - both start 2.4 and are in the selection
together; the host started through a game's starter comes back too; a host alone and a guest without a host end after
90 seconds; a launcher that comes back while the host's game runs is told so and waits; a code with an address that is
not reached joins the room in the own network; the list of open rooms shows a second launcher's room. Not tested: two
real PCs, the internet, a real router's port, a real screen (the loading picture's lines were not seen, they are not in
the test's pictures), more than two players through the launcher's room.

**The programs and virus scanners** (the user, VirusTotal on the 0.6.0 archive: one scanner of 66 on the archive, up to
five of 69 on the files in it, among them Microsoft's "Wacatac.B!ml" - all of them learned guesses, none names a
family; Windows Defender on this PC finds nothing in the same files). The games' starters started the launcher
suspended, put it into a job and resumed it, which is also how code is put into another program. Now the starter joins
the job itself and starts the launcher in the ordinary way (`platform/game_starter.cpp`), and every program carries
version details (`assets/version_info.rc`, `assets/version.h`: name, description, version). Whether the scanners'
guesses change is not known before a new archive has been scanned.

## Settings

Only in `cruisn.ini`, `[network]`: `framesync` (each game waits for the others' data: a local network only, not Off Road
Challenge) and `upnp` (false: no room asks the router, the launcher's included). A local network's master never does: it is not opened to the internet.

On the page, section "In the game", and in `[network]` (23 December 2026):

- `auto_start = true` - "Online: go to the selection for everyone". A game started from an online room does not stop at
  its attract mode ("The start for all" below). Never for the local network: those cabinets start as in the arcade.
- `notices = true` - "Connection notices in online play"; `notices_lan = false` - "Connection notices in the local
  network" (the user: optional there and rather off); `show_ping = false` - "Show the ping all the time".
- `smooth = true` - "Smooth the other players' cars" (Cruis'n USA and Cruis'n World; on in Modern, off in Original).

**Three ways to find a room, none of which costs anything:**

1. **An invite code.** Twelve characters like `K7QF-2M9A-XP3D`: the host's address and port, with a check against
   typing errors. The host reads it on the Network page and passes it on; `recomp.log` has it too.
2. **The local network.** The host's game answers a broadcast on the room's port (UDP); the launcher lists who answers.
3. **A lobby.** A small web service that keeps the list of open rooms (`tools/lobby`: a Cloudflare Worker on the free
   plan; its README says how to set it up in ten minutes). Without one - the default - there is no list.

**The router's port.** A host has to be reachable from outside. The game asks the router itself (UPnP: the router is
found by the usual search on the PC's network card and asked for a mapping of the port to this PC; taken back when the
game ends). This does not work when UPnP is switched off in the router, and not at all on a connection without a
public address of its own (DS-Lite, carrier NAT - the program says so): such a player can join, not host. Windows' own
service for this (IUPnPNAT) was tried first and did not find the router here, so the router is asked directly.

Command line of a game program: `--link host|join --link-address <a> --link-port <n> --link-cabinet <2..4>
--link-cabinets <2..4> --link-framesync 1`. `recomp.log` gets a line "room: port ..., opened on the router (address,
invite code ...)" from a host and a line "link: hosted the room / joined a room, cabinet n, packets in / out" when the
game ends.

## When a connection does not come about: network.log

`network.log` beside the programs (`room::log`, `src/net/room.cpp`), written by the launcher and by the game programs,
each line with the time and the program's name: the room opened (port, this PC's addresses) or why not, what the router
answered (UPnP), the invite code, who connected from which address and as which cabinet, who left, the start; a join
with its outcome; in the game the link's start as host or guest, every first and tenth failed attempt to reach the
host, the cabinet the host gave, each ended connection with the packets counted. Failures carry Windows' socket error
with its meaning (`room::wsa_text`): 10060 no answer - the port is not let through or nothing is there; 10061 refused -
the PC answers, nothing listens on the port. The launcher's join message tells the two apart as well. The Network /
Link page has "Copy the network log" (the last 16 KB, to paste into a message). The file is cut to its last 100 KB when
it has grown above 300 KB. While cabinets are connected a game adds a line every ten seconds: packets in and out, how
many of them were the master's frame signal, the longest pause between two arriving packets, outgoing packets dropped
because the other side did not take them, and the link's state; the line at the link's start carries the settings that
change a game's pace (steady_cadence, display_sync, vsync) and its draw distance and rubber band.

Windows' firewall asks once for the program that listens - MidV Recomp Launcher.exe, also when a game was started by
its own starter (since 12 December 2026; before, the launcher and each of the three games were asked separately); in
fullscreen the question can lie behind the game. A host whose game was not allowed is reached by nobody.

Test switch: environment `VUNITCOMM_LAG=<milliseconds>` hands every arriving packet to the game that much later (a
stand-in for a connection over the internet).

## How it works

The cabinets share a bus of twelve lines (I/O 997000 the data, 997001 the output enables; MAME's midvunit.cpp has it
as a stub). Each game bit-bangs its protocol on the bus in the processors' own timing - Cruis'n USA's is COMM.ASM of
the original source: a master and a slave take turns, a length, the data, a checksum. Two PCs cannot share such a bus,
so the bus is not carried: `src/machine/vunit_comm.cpp` answers the game as the other cabinets would and exchanges
whole packets with them. That is **Ariane Fugmann's ("SailorSat") device** from her MAME branch
`SailorSat/mame`, `midvunit_comm_0277` (1 August 2025, never merged into MAME, BSD-3-Clause): the three games' protocol
parts are her code as it is, made into this program's file by a script (the file's head says what was changed).

Ours:

- **The transport.** MAME's is a ring set by MAME's options (each cabinet listens for one and connects to one). Here a
  host listens and passes every guest's packets on to the other guests; a packet is 0x300 bytes. Everything is polled
  from the game's own accesses to the link, without a thread. A game reads only while it talks to the link (not while
  it loads a track), so packets to it wait in a queue, and beyond 64 the oldest are dropped: each is a cabinet's state
  at that moment.
- **What a game reads** (`VunitComm::recv_begin`, 11 December 2026). On the cabinets the two games meet for every
  exchange, so each packet is read once, by the main loop pass it was sent in, and the games count on it: Cruis'n USA
  sends "I am at the line" and READY / SET / GO once each and waits 30 frames for the answer to "do we race
  together" (`original-source/INTRO.ASM`, `COMMQ.ASM`), without a second try. MAME's device keeps the newest packet
  per cabinet: of two that arrive between two reads the first is lost, and when none arrived the last is read again.
  Here, for Cruis'n USA and Cruis'n World, everything that has arrived since the last read is read as one packet
  (their packets are lists of messages, two lists in a row are a list: `join_packets`; up to 560 bytes of data for
  Cruis'n USA, 354 for Cruis'n World - with more one of four games of Cruis'n World stopped), and a packet without
  messages when nothing has arrived. Nothing is lost, nothing is read twice and nothing waits. Off Road Challenge's
  packets are one cabinet's state of 40 bytes: the newest, as in MAME's device - since 23 December 2026 never past a
  change of its state (`offroad_same_state`, "All five game programs in a linked race" below).
- **The DIP switches** (`MidVUnit::link_dsw`): a linked game needs them set - Cruis'n USA bit 0 master / slave and bit 2
  linking, Cruis'n World the cabinet's number, linking and the number of cabinets, Off Road Challenge link and machine.
  The settings above set them when the game starts.
- **The switches' place.** The games read the switches from the upper half of the word at 992000 (CUSA.ASM shifts it
  down by 16 into DIPRAM). The Cruis'n games got them in the lower half only until this work: Cruis'n USA saw every
  switch as 0. It was found here because two linked games both took themselves for the master. So Cruis'n USA's DIP
  switches (coinage, cabinet type) take effect only since 27 November 2026.

## Cruis'n Exotica (16 December 2026)

The board's link is FireWire: a TSB12LV01A link chip and an IBM21S851 PHY at 8A0000 (MAME has both as skeletons and
no link). `MidZeus2` (`src/machine/midzeus2.cpp`, from `fw_poll` on; the comments there say it in full) is the bus:

- **The game's driver** (2.4, polled): it resets the bus at its start (PHY register 1, IBR; the master with root
  holdoff), reads its physical ID from PHY register 0, sends block writes through the ATF (80h / 84h / 8Ch) and reads
  what came through the GRF (3Ch status, C0h data). Its exchange (CE11) is the master's, once a picture: 1 (the
  master asks, with a counter and the mask of the cabinets), 2 (each slave), 3 (the master names who is there), 8 (each
  slave), 4, 6 and 9 (the master's data: a length, then chunks of up to 3Ch words - a list of the game's messages),
  5 (the master asks one slave, its bit in the second word), that slave's 6 and 9, and 7 (the end). The DIP
  switches say which cabinet is which (Link bit 2000h clear; Linking I.D. bits 14-15: 3 the master ... 0 slave #4);
  a linked game sets them by itself.
- **The bus here.** Physical IDs by the cabinets present (the master the highest, the root); a cabinet new on the
  bus, gone (not heard for three seconds) or resetting resets everyone's bus (PHRST), as on a cable. A packet goes
  into the GRF as the chip gives it (four header quadlets with the source's ID, one more, the data; nothing after it -
  the game empties the GRF when the next quadlet does not begin a packet).
- **The transport** is the V-Unit games' (`VunitComm`, the same rooms, ports and invite codes, `raw_send` /
  `raw_recv`): a 768-byte packet holds what a cabinet sent until the game waited for an answer or the picture ended,
  with the picture's number. They go into the GRF in the order they came; what a cabinet sent in a later picture
  only once the game has found the GRF empty (on the bus they are a picture apart: a question right behind the end
  of the exchange before it was taken for that one's and dropped, and no race began).
- **The master answers for the slaves.** On the board the exchange takes microseconds; here every question and
  answer went through the network, five times there and back in a picture. At 10 ms each way the master ran at
  60 % and the slaves at 41 % of their speed, at 25 ms the race did not start. So the master's machine answers 2
  and 8 itself and gives to each 5 that slave's next block that has arrived (each once, in order; two or more
  waiting go as one), or, when none has come, the slave's state of its last block (its messages 2 and 3, sent every
  picture) - never its other messages twice. It passes these answers on to the slaves at their place behind its
  question; the slaves take the exchange's packets only from the master. Nobody waits for a way there and back:
  the master's data reach a slave in one way's time, a slave's data the others in about two. `FWNOPROXY=1` (test
  tool) is the bus without it.
- **The game waits in real time.** While a game finds the GRF empty with others on the bus, its time does not run
  ahead of the clock since its picture began (a picture is made in a few milliseconds and waited for at its end).
- A game's integrity check (A2C1: a message with 0 to 14 in it) stops the game for good when the messages come
  mixed up; that is what a slave's block straight from another slave, in the middle of the master's, did.

The test tool: `LINK=host:<port>` / `LINK=join:<address>:<port>`, the cabinet from `--dips` (DBFF master, 9BFF, 5BFF,
1BFF slaves 2 to 4), `PACE=1` real time, `ADJ=1C=1` free play (the test pilot's coins were missed by a game that waits
on the bus), `LINKLOG=<every>` (host clock, frame, race flag, place, the ten cars' x and z, the place among the
players), `FWLOG=1` every packet.

**Places** (17 December 2026; the user: two players showed the same place, "1/4", at once). Each game counts every 10
pictures the cars ahead of its own (2.4: BB1D, its place among all ten at 1077) and from the players' places their
order (BB7E, "x/4" at 5B6). It sees its own car where it is and the others where they were a moment ago, so two players
close together both counted themselves ahead (three showed "6th" at once). Now the master orders all ten cars by what
it sees (`MidZeus2::link_places_rank`: a car's state, its track segment's number, its distance to the point two segments
on, one point for all cars of a segment) and sends each player's two places (transport kind 4); every game takes its
own in place of its count (hooks at the two stores, found by their words, `find_link_places`). All take a new order at
the same moment: the master measures the way to each slave (kind 5 answers) and waits for the longest plus 100 ms;
each slave converts the master's moment into its own clock by the smallest shift of the host clocks seen (by the
pictures' numbers it went wrong: they drift apart by a percent) and writes the places into the game's RAM then.
Without a link, or before the master's places have come, the game's own count stands (unlinked: the same 52 pictures
as before). Measured every 10 ms of the race with all four cabinets (`dupes2.py` in the session's scratchpad):

| connection | race | two the same, together | longest |
|---|---|---|---|
| 150 ms, bursts of 60 ms, before | 136 s | 5 % of the moments, up to 370 ms | |
| 150 ms, bursts of 60 ms | 137 s | 0.7 s (37 times) | 60 ms |
| 60 ms, bursts of 50 ms | 138 s | 0.8 s (40 times) | 80 ms |
| direct | 121 s | 1.0 s (51 times) | 100 ms (the start: every game shows its own first value) |

What is left is a picture or two at an overtake: each game takes the new order at the start of its picture, and the
pictures of the cabinets do not begin at the same moment.
The game program: as the V-Unit games (the launcher's room or local network, `--link host|join` and the others); the
game "exotica" in rooms and in the local network's search; a guest whose host is gone ends with "Host disconnected".

**Tested** (16 December 2026; four test tools on this PC in real time, with the module as the game program, the test
pilot driving, free play):

| connection | race | game time against real time | the others seen |
|---|---|---|---|
| direct | all four in one race, started within 0.5 s, "x/4" on each, to the results | 98-101 % | 50-140 ms late |
| 60 ms each way, bursts of 50 ms | the same | 100 % | 130-300 ms late |
| 150 ms, bursts of 60 ms | the same | 100 % | later; two showed "1/4" at once (fixed: Places) |
| direct, cabinet 3 quits in the race | the three others race on to the results | | |

Before the master answered for the slaves (the bus alone): direct the same race, 10 ms each way 60 % / 41 %, 25 ms
no start. A stretch of two races at 60 ms: see STATUS_HISTORY.md. Not tried: the game programs (only the test tools: the same
machine, not the program's start of the link, its windows or the launcher's pages), two PCs, the internet, people.

## California Speed (18 December 2026)

The widget board has an SMC91C94 Ethernet chip (MAME has the chip, `devices/machine/smc91c9x.cpp`, and a network only
through the host's network card). `Seattle` (`src/machine/seattle.cpp`, from the struct `Smc91c94` on; the comments
there say it in full) has the chip as MAME's: registers, the MMU with 16 buffers, the transmit queue, the completion
FIFOs, the address filter (its own address, broadcast, the multicast table), the interrupt on the widget board.

- **The game's link** (2.1a): at its start it opens the network only when GAME OPTIONS "Unit Number for Link" is set
  (car 1 to 8; otherwise "No Network ID Has Been Set"). Its frames are Ethernet type 558Fh: at the start broadcasts
  (who is there, 00/02/03/09/0A/0B), then to the multicast addresses "Atari0", "Atari1" ... (each car's channel) the
  race: every car its state once a picture (type 10h, 64 bytes), the leader (car 1) also the computer cars, four a
  picture (type 14h, 212 bytes).
- **The Ethernet address comes from the board's serial number** (00:A0:AF and three bytes of it). Two boards with the
  same serial - every board here had MAME's - send with the same address and the race never came about (each game
  sent its 15 frames and raced alone). Linked, each cabinet gets its own serial (`Seattle::set_serial`, the cabinet
  number); without a link the serial stays MAME's.
- **The program sets it up** (`calspeed_run`): the room as the other games (host, join, the local network's master and
  slave, `--link` and the others for tests); the cabinet number goes into the save as the Unit Number for Link
  (`machine/calspeed_options.h`, written before each start) and into the serial. A first start has no save yet: the
  game makes it with its factory values, the number goes in at the next start (network.log says so).
- **The transport** is the V-Unit games' (`VunitComm`, `raw_send` / `raw_recv`): a frame goes in one or two packets of
  0x300 bytes ([0] 45h, the sender's mark, the piece, the frame's length and number, the sender's picture). The host
  passes everything on to every other cabinet, as the hub of the cable would.
- **In step with the picture.** On the cable a car's state arrives at once; here two programs whose pictures are not
  in step, Windows' timing and the network put each on either side of the receiver's picture. Measured on one PC
  (two linked test tools in real time, a race): 16 % of the pictures got no update of the other car and as many got
  two, up to 87 ms without one. So what arrives is handed to the chip at the receiver's vblank, one picture of each
  sender per picture, with one in hand (a picture's frames go in once the next picture's have begun to come, or after
  40 ms for the single messages of the menus; with more than three waiting, two go in). Measured again: 92 % of the
  updates one picture apart, 4 % none and 4 % two (the remaining ones are the test PC: two boards with the software
  renderer on one CPU fell behind real time by up to half a second). With `VUNITCOMM_LAG=60 VUNITCOMM_BURST=30` the
  race stayed linked, 82 % one picture apart.
- **Delay** (`VUNITCOMM_LAG` delays every packet on its way in, one direction; plus 40 ms bursts): one way 150 ms
  (a ping of 300 ms) still raced linked (66-71 % of the updates one picture apart, the other car about 150 ms behind
  where it is); 200 and 250 ms one way did not - the game's own start messages (types 03 and 05, sent again every
  two pictures) give up before the answer comes, and each cabinet races alone. The limit is the game's, not the
  transport's: a ping up to about 300 ms links.

The test tool: `calspeed_headless --link host:<port> | join:<address>:<port> --options link_unit=1,free_play=1
--serial 1 --pace --link-log 300 --ether-log FILE` (`--ether-unpaced`: frames into the chip as they arrive). Two of
them with the coin-up script reached a linked race: places "1/2" and "2/2", the other car marked "P1". The same with
two game programs (`--play calspeed ... --link host|join --link-address 127.0.0.1 --link-cabinet 2 --frames 4500
--hidden`, each from its own folder, OpenGL 2x 16:9): joined as cabinet 2, about 1100 packets each way per ten seconds
in the race, linked race on both, the guest ended with "Host disconnected" when the host's run ended; free play from
`[adjustments_calspeed]` showed in the attract.

**Four cabinets** (20 December 2026, the user's question): four game programs on one PC (hidden, 21:9 1x Vulkan, no_lod, a
picture every frame; `--link host|join --link-cabinets 4`), joined over 127.0.0.1.

- A fault found and corrected: the mark a program puts on its packets (`Seattle::m_link_sender`) was a number from the
  clock's second. Three cabinets started together had the same one (207): their frames were taken for one sender's,
  37 to 83 % of the cars' updates came one picture apart, gaps up to 265 ms, and the race fell apart. A room starts all
  its games at once, so this was the usual case from three cabinets on (two hear only one sender). Now the mark is the
  cabinet's number. All cabinets need the new version.
- With it: all four in one race, P1 to P4 marked, places 1/4 to 4/4, each once (pictures of the same race time). 87 to
  92 % of the updates one picture apart with a few pictures saved, 96 to 98 % in a run with fewer (started 0.4 s apart).
- 40 ms each way and bursts of 15 ms (`VUNITCOMM_LAG=40 VUNITCOMM_BURST=15`): still linked, 76 to 90 % one picture apart.
- The race until the time ran out (two cabinets GAME OVER, the others drove on). Not seen: the finish and the results
  of a linked race, a second race after it. Not tried: several PCs, more than four.

**Four cabinets over a bad line** (20 December 2026). A relay between the host and each guest delayed the TCP stream (one
way; guest to guest goes through the host, so twice), with jitter, lost segments (everything behind one waits a round
trip + 200 ms) and a bandwidth limit. The players pressed START one to three seconds apart.

| Line, host to guest | Start of the race | In the race |
|---|---|---|
| 50 ms, even | all four | 94 to 96 % of the updates one picture apart |
| 20 ms +-10, 0.1 % lost (4 runs); 30 ms +-20, 0.5 % (3 runs) | all four, every time | not measured |
| 50 ms +-30, 1 % lost | one of four raced alone | 54 to 81 %, gaps to 0.5 s |
| 60 to 100 ms +-40 to 60, 2 to 3 % lost | two of four linked, one game stopped | - |
| 100 to 150 ms +-100, 4 to 5 % lost, from the race on | (good line) | stays linked, 48 to 54 %, gaps to 0.7 s |
| one guest's line dead for 5 s in the race | (good line) | goes on by itself afterwards |
| one guest's connection cut | (good line) | that game ends ("Host disconnected"), the others race on |
| 1 Mbit/s a guest, from the race on | (good line) | stays linked, 21 to 70 %, places differ between the cabinets |

- **The start was the weak point** (the two middle rows are from before the change below). The game's own start messages
  were made for a cable: a cabinet was left out, or the game stopped for good with a red text on grey ("Received
  SYNC_TIME from non-leader", "Drone-to-Net Car Assignments Failed!", "System Appears to be locked").

**The start of a race over the internet** (20 December 2026, machine/seattle.cpp; 2.1a only, the others' code is
elsewhere). Four changes, all only while linked:

1. `hook_net_retry` (0x800750A0): the game sent a message again after 20 ms and after eleven times took the cabinet that
   had not answered out of the race, a third of a second in all. From the fourth time on it now waits 250 ms each, about
   two seconds in all.
2. `ether_answer_late`: the game's list of unanswered messages has ten places, the leader sends bursts of seven as the
   race begins; an eleventh stopped it ("Insured Message Received Before Prior Messages Cleared"). From the fifth place
   on the oldest are answered here with the others' last answer.
3. `link_start_button`: while the attract pictures run, START waits for the host, who lets one cabinet at a time open a
   race (messages of our own, first byte 46h); the others' START is given once the race has reached them, so they join.
   Without credit the permission goes back after half a second; without any word from the host START goes through after
   four seconds. START answers later by the line's round trip.
4. A join within 31 pictures of the opening gets no answer from the opening game (0x80070C28), and that cabinet races
   alone: joining is held for 36 pictures. The accelerator starts and joins as START does, and is held like it.

| Line, host to guests (START at once, staggered, a guest first, one without a coin) | All four in one race |
|---|---|
| 5 ms | 3 of 3 |
| 50 ms +-30, 1 % lost | 3 of 3 |
| 60 / 80 / 100 ms +-40 to 60, 2 to 3 % lost | 13 of 14 |
| 150 / 150 / 200 ms +-80 to 100, 4 to 5 % lost | 2 of 3 |

In both failures the third car pressed START 1.7 s after a guest had opened the race: once it raced alone, once its game
stopped. Open. Single play is unchanged: 5000 frame hashes and the RAM identical to the build before. Every cabinet
needs this version (with an older host START takes four seconds).
- **Bandwidth** with four: 2.1 Mbit/s to and 0.75 (to 1.5) Mbit/s from each guest, so the host needs about 6.5 Mbit/s
  up. Two thirds of it are padding: each frame of 64 to 256 bytes takes a packet of 768. Open: several in one packet.
- A guest whose connection is lost tries once to come back; if that fails its game ends.

## San Francisco Rush and The Rock (25 December 2026)

The Flagstaff board has the same Ethernet chip on its bus; the transport, the pages and the switches are California
Speed's (above). What differs:

- **The place is the car's colour.** The games take the cabinet's number (0 to 7) from the option "Car colour"; two
  cabinets with one colour do not find each other. With a link the room's cabinet number goes in where the game reads
  it (`Seattle::link_node`, the hook at set_gthisnode); the save's option stays as the player set it. The Ethernet
  address again comes from the serial number (`set_serial`).
- **The room's start**: the games begin with the accelerator; an online room's start presses it for everybody.
- **An overrun with four cabinets.** A picture brings the state of up to eight cars at once, on a cable one after the
  other. Handed over in one go they filled the chip's 16 buffers: overrun, and The Rock switches its receiver off for good
  - that cabinet saw nobody in the whole race. `Seattle::ether_wire` keeps what arrived and hands it to the chip while
  at least four buffers are free, looked at every millisecond. California Speed goes through it too; four cabinets of it
  still race together.
- **Tested** on one PC: two and four test tools (`calspeed_headless --link ... --serial N --autopilot`, `LINKLOG=<n>` prints
  the state, the place, who is in the game and the eight cars) in both games, one common race with the cars at the
  same places on every cabinet; two game programs started as a room starts them, both games. The guest is told
  when the host is gone. Not tested: two real PCs, the internet, people at the wheels.
- **A bad line and several races** (26 December 2026; the test tools of this PC in real time with `VUNITCOMM_NET=<delay
  ms>,<jitter ms>,<loss %>`, `LINKLOG=15`; the same car's way as its own cabinet and as another cabinet has it).
  Everybody came into one race each time, no program stopped, no block missing:

  | | line | cabinets | |
  |---|---|---|---|
  | Rush | good | 2 | one race of four minutes: 5 feet apart (median), 18 (90 %) |
  | Rush | 80, 60, 5 | 2 | 7 to 9 feet, 55 to 62 |
  | The Rock | 50, 30, 2 | 4 | 10 to 43 feet, 30 to 205 |
  | The Rock | 50, 30, 2 | 2 | a race of 3.7 minutes and the next one together; 22 to 28 feet, 156 |
  | The Rock | good; 50, 30, 2 | 2 | two races one after the other each |
  | Rush 2049 Special Edition | 50, 30, 2 | 2 | one race, by the pictures |

  Each cabinet's race runs up to a second before or behind the others' (they start one after the other); every
  cabinet shows the same car by that much earlier or later, both ways round alike, so the order is the same on all.
  Good and bad line do not differ in that.

## CART Fury (28 December 2026)

Rush 2049's chip and transport; up to four cabinets, the room's cabinet number is the "Game link number". The first gas sets the track
for all (`WheelChoice::shared`, 30 seconds). Two and four cabinets on one PC raced together: CARTFURY.md, "Tests".

## Tested

**The game programs, two of each on this PC** (windows, one hosting and one joining 127.0.0.1, both driven by the
start-and-full-throttle test input, a picture of each after 3300 frames):

- Cruis'n USA 4.5: cabinets 1 and 2; the host's picture has the other player's car ahead with the game's "P2" mark and
  both on the course map, the guest's has the host's car with "P1". Packets 1774 / 5964 and 5058 / 1781 (in / out).
- Cruis'n World 2.4: cabinets 1 and 2; the pictures show the linked ranks "2/2" and "1/2". 1600 packets each way.
- Off Road Challenge 1.63: cabinets 1 and 2; "P2" over the other truck on the host's picture, "P1" on the guest's, both
  on the course map, the rank as ".../2". 1800 packets each way.

**Finding and reaching a room** (`ROOMTEST=<port>,upnp` of the test tool, and a hosting game program):

- the invite code of this PC's address comes back as the same address and port; a code with one character changed is
  refused; `example.org:7000` is taken as an address;
- a hosting game program is found by the search on the local network, with its game, name and "1 of 2";
- the router here opened the port when asked directly and told its public address (Windows' own service did not find
  the router); the game program's `recomp.log` has the line with both invite codes. Whether the port is closed again
  when the game ends was not checked on the router, and nobody connected from outside.

In the test tool (`LINK=host:<port>:1:2` and `LINK=join:127.0.0.1:<port>:2:2`, `LINKLOG=<every>`) the same three pairs:
cabinets 1 and 2, packets both ways.

**The start of a linked race in Cruis'n USA under a bad connection** (11 December 2026; two test tools on this PC in
real time, `PACE=1 REALCLOCK=1`, the arriving packets held back by `VUNITCOMM_LAG=<ms>` and handed on in bursts by
`VUNITCOMM_BURST=<ms>`, one side slower by `PACE=19`; passed = both games reach the race and drive):

| delay / bursts | as MAME's device (`VUNITCOMM_MAME=1`) | now |
|---|---|---|
| 30 ms | guest stays at the line | passed (twice) |
| 60 ms / 50 ms | passed | passed (twice) |
| 100 ms / 60 ms | both wait 20 seconds at the track choice | passed (twice) |
| 120 ms / 100 ms | both wait 20 seconds | passed |
| 20 ms / 120 ms | host stays at the line | passed |
| 170 ms | passed | passed |
| 60 ms, the guest or the host 10 % slower | not run | passed (each once) |
| 150 ms | not run | passed |
| 250 ms | host stays at the line | host stays at the line |
| 80 ms / 150 ms | not run | host stays at the line |

So above about 200 ms one way the game's own 30 frames are over before the answer is back: not solved. The packets
that wait for a game were 0 to 2 in all runs that passed.

**The game programs with the change, two of each on this PC** (11 December 2026, 60 ms and bursts of 50 ms, a picture
of each after 3400 / 3250 frames): Cruis'n USA - the guest's picture has the host's car with "P1", both on the course
map; Cruis'n World - "1/2" and "2/2"; Off Road Challenge - "1st/2" and "2nd/2", "P2" on the host's picture.

**Four cabinets** (11 December 2026; Cruis'n USA links two). The delay is the host's / the guests' (a guest's packet
to another guest goes through the host), then the bursts.

- Cruis'n World, four test tools: without delay, with 100 / 200 ms and 80 ms, the same with one guest 10 % slower,
  and with 200 / 400 ms and 150 ms - all four pictures show the rank as ".../4", no packets wait. The four games have
  to start within about a second of each other: a game that started three seconds after the first raced alone (the
  launcher's waiting room starts them together).
- Off Road Challenge, four game programs: without delay the ranks are 1st to 4th of 4 with the "P" marks. With 50 /
  100 ms and with 100 / 200 ms all four are in the race as ".../4"; the ranks on the four pictures do not agree, with
  all four trucks standing at the same rocks (the test's steering does not get past them) - not followed up. With
  200 / 400 ms and 150 ms the game's own "Initializing Offroad Network" takes about half a minute longer, then the
  truck and track choice come as usual; MAME's way is the same there.
- Tried and taken out again: Off Road Challenge reading every packet once and in order and waiting for the next -
  18 to 47 packets per cabinet stayed waiting, the guests did not finish in time.

## The second way: short numbered packets, datagrams beside TCP (22 December 2026)

The user: "Bitte baue das Netzwerk fuer alle Spiele so gut wie es geht aus. Es soll moeglichst fluessig mit moeglichst
schlechten Umstaenden laufen." All five games use one transport (`VunitComm`, the part after "the transport" in
vunit_comm.cpp; Exotica and California Speed through `raw_send` / `raw_recv`), so one change serves them all.

**What was wrong with it on a bad line.** It was TCP alone, every packet filled up to 0x300 bytes. TCP hands nothing on
that comes after a lost segment until that segment has gone again, and Windows waits at least 300 ms before it sends
again (not to be changed per connection). The cabinets' states, which a game wants now or not at all, waited behind
it. And the filling made the upload three to ten times what the games say (Cruis'n USA about 600 kbit/s, California
Speed 2.1 Mbit/s to each guest).

**Now.** Two games that both know it send each packet as long as its content, with a number:

- in datagrams (UDP, the room's port number). A packet goes at once; a small one (up to 300 bytes) a second time 12 ms
  later, so that one lost datagram costs 12 ms. Each side counts the datagrams it gets and says so; where more than
  1 % of a side's datagrams get lost its small packets go three times, above 4 % four times, and large ones twice
  above 2 %. Every datagram also says which packet the sender waits for and the highest it has seen: a packet the
  other side has passed over goes again at once, any packet again when the word that it arrived is overdue (1.25
  times the measured time there and back, 60 to 400 ms). At most 1200 bytes a datagram;
- over TCP only what no datagram has brought across in twice the time there and back (at least 250 ms), and everything
  while no datagram comes back for two seconds. This is the way that always works.

The receiver hands the packets to the game in the order of their numbers, each once, from whichever way brings it
first. Where datagrams do not get through (a router that passes TCP only), TCP alone carries the game as before, and
network.log says so. The games see the same packets in the same order as before: nothing in their protocols changed.

The first form of the day sent every packet over TCP as well and every unconfirmed packet again each 30 ms. Its pauses
were shorter still (78 to 155 ms on the lines below), but each packet went about seven times on a slow line, and Cruis'n
Exotica, whose packets are nearly full, sent 390 kbit/s as a guest and 915 as the host. That was taken back for the
form above.

- Start: the host's FE packet carries 2 and a key after the cabinet number; a guest that knows the second way answers
  FD and changes, the host changes after its own FD. A 0.5.1 game reads the first three bytes of FE only and never
  sends FD: with it the connection is the old one (tried both ways round: linked race, the same packet counts).
- The host asks the router for the UDP port as well (UPnP, `room.cpp`); a port passed on by hand has to be passed on
  for TCP **and UDP** to get the benefit.
- network.log, every ten seconds: how many packets came first in a datagram and how many over TCP, datagrams in and
  out, kbit/s sent.
- Tests: `VUNITCOMM_OLD=1` the connection as before, `VUNITCOMM_UDP=0` short packets over TCP only,
  `VUNITCOMM_LOCAL=1` listens on 127.0.0.1 alone and opens no port on the router: set it in every test on one PC, or
  Windows asks about the firewall for each new copy of the program.
  `VUNITCOMM_NET=<delay ms>,<jitter ms>,<loss percent>` a bad line at the receiving side (a datagram is lost with that
  chance, else late by the delay and a random share of the jitter; what TCP brings is late the same way, in order, and
  with that chance it and everything behind it waits 300 ms more). That is a model of TCP's behaviour, not a real line.

**Measured** (two Cruis'n USA test tools on this PC in real time, `LINK=`, `PACE=1 REALCLOCK=1`, 4200 frames with a
race; of the pauses between two arriving packets the longest in each ten seconds, averaged over the run, for the two
cabinets; how often the game found no packet; the upload in the race):

| line (each way) | before | now |
|---|---|---|
| good | 77 ms; about 600 kbit/s | 61 and 68 ms, 16 and 24 %; 80 to 120 kbit/s |
| 50 ms, 30 ms jitter, 2 % loss | 346 to 388 ms, 40 to 43 % | 70 and 175 ms, 19 and 25 %; 130 to 215 kbit/s |
| 80 ms, 60 ms jitter, 5 % loss | 355 to 421 ms, 49 to 62 % | 82 and 152 ms, 23 and 28 %; 180 to 280 kbit/s |
| 30 ms, 10 ms jitter, 10 % loss | 323 to 328 ms, 90 to 94 %; the cabinets did not race together | 92 and 156 ms, 20 and 24 %; linked race; 170 to 280 kbit/s |
| 150 ms, 40 ms jitter, 3 % loss | 336 and 351 ms, 67 and 70 % | 146 and 183 ms, 18 and 25 %; 145 to 215 kbit/s |

Single pauses of 220 to 440 ms still happen on the bad lines (the longest of a whole run). With every packet's time
written down (80 ms, 60 ms jitter, 5 % loss; a temporary trace): half of the packets were there 123 ms after they were
sent, 99 % within 170 ms, the slowest after 203 ms - the line itself takes 80 to 140 ms.

**The game programs** (packed RELEASE of 22 December 23:58, two hidden programs each on this PC, `--link host` /
`--link join`, the autopilot, `[network] upnp = false`; the longest pause in each ten seconds):

- Cruis'n Exotica, 50 ms, 30 ms jitter, 2 % loss: before 311 to 343 ms at the guest and 314 to 484 ms at the host; now
  195 to 246 ms at the guest (once 70) and 90 to 142 ms at the host. Upload about 200 kbit/s (guest) and 250 (host); the
  first form of the day sent 390 and 915. Its packets are large, so they go once and a lost one waits for the other
  side's word. On a good line 17 to 52 ms, 80 to 170 kbit/s. All packets came by datagram.
- Cruis'n World, same line: 69 to 90 ms in the quiet stretches, 205 to 275 ms (single windows to 396) in the race.
- Off Road Challenge, same line: 67 to 101 ms; three windows of 760 to 810 ms at both ends at once, about 80 seconds
  apart (the game loads there, see below).
- Cruis'n USA (23 December, with a save each; a first run with new saves was silent for 140 seconds): 95 seconds of
  steady exchange, 290 packets each way in ten seconds. Good line: 17 ms at the guest, 35 ms at the host. Same bad
  line: 51 to 207 ms at the guest, 69 to 362 ms at the host. No picture was looked at.

**California Speed** (23 December; two `calspeed_headless` with the module and `--pace --autopilot`, 4500 frames, both
with a save that has been through a first start): linked race on both lines ("1/2" and "2/2", the arrow "P1" over the
other car). Longest pauses in the race: good line mostly 31 to 155 ms (once 515), 380 kbit/s; bad line 48 to 147 ms, 900 to
1375 kbit/s; bad line with the old connection 311 to 389 ms, a third fewer frames through, and at the end the guest's
picture no longer showed the linked places. Traps: a new save does not open the network, a game program that is
stopped from outside has not written its save, and `calspeed` has no `--autopilot` in the game program (it stays in
the attract mode and sends nothing).

**All five game programs in a linked race** (23 December, packed RELEASE of 08:10, two hidden programs each on this PC,
really connected, up to six programs at once; pictures of both sides looked at). The figures above for Cruis'n Exotica were
probably taken without a race: that program and California Speed's have no `--autopilot`, they need `--inputs`.

- Good line and 50 ms / 30 ms jitter / 2 % loss: USA ("P1" / "P2" over the cars and on the map), World, Exotica and
  California Speed ("1/2", "2/2") race together on both. Off Road Challenge: on the good line, on the bad one not every time.
- Longest pauses in the race, good / bad line: USA 150 to 190 / 150 to 390 ms, World 150 to 230 / 150 to 450,
  Off Road 80 to 120 / 105 to 145, Exotica about 200 / 210 to 330, California Speed 185 to 210 / 175 to 215. The good
  line's figures are higher than for one pair alone (USA 17 and 35 ms): why was not looked into, several programs and
  picture saving at once are likely.
- **Off Road Challenge's start could hang** (seen once in the first 2 runs on the bad line, not in 10 later ones): the
  host stayed in "Waiting for challengers", the guest stood at the line. Of packets that arrived together only the newest
  was read, and some states are sent in one packet only. Now none is passed over at a change of state. With packets in
  bursts of 130 ms on top of that line (`VUNITCOMM_BURST=130`, 60 seconds): before 0 of 5 pairs came to the race, now 3 of
  5, the other two were still at the choice of track or gear box when the test ended. With the change a good line, two bad ones and four cabinets
  on a bad one: all in the race.
- Off Road's pauses of 760 to 830 ms are the game loading: the same places before every race, the same with the old
  connection, none in the race.

**Not done / not known.**

- Nothing of it went over a real line or between two PCs, and nobody played it. No linked race was driven to its finish.
- Still on the game's thread: sockets are read when the game talks to the link, and the host passes guests' packets on
  only then. A host that loads a track holds the guests' packets for that long. A thread of its own is the next step.
- No waiting line that adapts to the jitter (California Speed has its fixed one, the V-Unit games none).
- The games' own limits stay: Cruis'n USA's 30 frames for the answer at the line (about 200 ms one way), California
  Speed's start at 200 ms and more.
- Still a star through the host's PC, no server in between: a host behind a shared address (DS-Lite) cannot be reached.
  The projects of "wanszai" on GitHub (Daytona USA 2, Scud Race, Sega Rally, Virtua Racing with online play) use their
  own servers in several regions for that; how their transport works is not published there.

## Weak lines, what the players are told, the logs (23 December 2026)

The user: as smooth and stable as possible on weak lines, everybody always knows what is happening, notices on a bad
connection, the ping in the launcher, logs to help players with problems.

**The other players' cars, smoothed** (`machine/link_smooth.cpp`, `[network] smooth`). The games put a car where the
last packet said, so a line whose packets come unevenly makes the other car jump. With the switch on the cars of the
other cabinets are shown on an even time base one and a half to three packets behind the newest: between two packets
the place in between, without a new packet the car drives on by its last movement (15 frames at most), a correction is
spread over some frames. The cars are found in the packets by their form (kind byte and a rotation matrix), nothing
else of a packet is touched. Share of the game's reads in which the other car's step changed by more than a metre,
host / guest, two game programs on one PC with the test's bad line (`VUNITCOMM_NET=<delay>,<jitter>,<loss %>`):

| | good line | 50 ms, 30 jitter, 2 % lost | 80 ms, 60 jitter, 5 % lost |
|---|---|---|---|
| Cruis'n USA before | 2.7 / 3.4 % | 57.1 / 7.2 % | 49.0 / 47.4 % |
| Cruis'n USA smoothed | 3.4 / 0.2 % | 0.8 / 0.0 % | 0.4 / 0.9 % |
| Cruis'n World before | 0.5 / 0.4 % | 2.0 / 0.9 % | 0.4 / 0.5 % |
| Cruis'n World smoothed | 0.7 / 0.2 % | 0.6 / 0.3 % | 0.8 / 0.4 % |

Cruis'n World hardly jumped before (its own code smooths); the switch does no harm there. Test switches:
`--link-smooth 0|1`, the test tools' `LINKSMOOTH`.

**Cruis'n Exotica** (later on 23 December). A slave sends its cars in the block the master asks for once a picture
(`FWLOG=2` of the test tool prints the blocks): message 10Ch the player's car, 10Eh a computer car with its number, 23
words each - the place, the matrix, CARYROT, CARTURN, CARVROT, CARSPEED as the board's own numbers, five more words; the
same message as Cruis'n USA's in another notation (the car's way is against CARYROT, a step in a picture 1.62 times
CARSPEED, measured from 1874 steps). Without a block the master gave its game only the slave's state, so that car stood,
and two blocks that came together went in as one, so it jumped. With the switch on the master makes one block a picture
(`MidZeus2::fw_master_answer`, `LinkSmooth::read_words`): the messages of the blocks that have come, in their order, and
each car once at this picture's moment, as above. Every slave gets that block from the master, so the others see the car
the same. Two test tools on one PC in real time, the pilot driving, a race of 5000 pictures; on the master, the other
player's car - pictures in which it did not move / in which its step changed by more than half a usual step:

| | good line | 80 ms, 60 jitter, 5 % lost |
|---|---|---|
| Cruis'n Exotica before | 1.8 / 8.0 % | 30.0 / 81.3 % |
| Cruis'n Exotica smoothed | 0.0 / 2.0 % | 0.3 / 3.5 % |

On the slave nothing changes and nothing is needed: it takes the exchange from the master and waits for it, so the
master's car moves as evenly as its own (1.2 / 6.0 % against its own car's 1.2 / 4.8 % on the bad line) - on a bad line
the slave's whole game stutters by that much, which is the bus, not the cars. The linked race with two game programs on
the bad line: places "1/2" and "2/2", the arrow "P2", as before.

**California Speed: measured, nothing built.** The game moves the other cars on by itself: their places change every
second picture on any line (81 to 93 of 100 updates two pictures apart, good line and bad), and the frames are already
handed over one picture of each sender a picture ("In step with the picture" above). The other player's step differed
from the one before by more than half in 7.1 / 4.6 % of the updates on a good line (host / guest) and in 12.4 / 11.2 %
with 80 ms, 60 jitter, 5 % lost (`LINKLOG=1` of `calspeed_headless`, two of them with the module, the pilot driving).
Tried: two and three pictures kept in hand instead of one - 22 to 27 % and 17 to 26 % against 17 to 20 % in the same
run of three pairs at once (the PC loaded): no gain, taken out. **Off Road Challenge** sends no places: nothing to
smooth.

**Notices over the game** (`link_notice_tick` in main_win.cpp, all five games; `GameMenu::notice`, a box at the lower
edge). A host: "A player has joined / left - N players are linked", "The other players have left - you play alone",
at the start "Linked play: waiting for the other players to join". A guest: "Connecting to the host...", after ten
seconds "The host is not reached (N s). Is the host's game running?", then "Connected to the host". Linked: "Connection
interrupted: nothing from the other players for N s" after 2.5 seconds of silence, "Weak connection: ping X ms, Y % lost
- the other cars may jump" above 200 ms or from 10 % lost. Every change of notice is a line in `network.log` whether
shown or not. `notices` switches them for online play, `notices_lan` for the local network, `show_ping` adds "Ping N ms".
"Connection interrupted" was seen in a picture of the game too (`--window-shot`), not only in the log.

**The ping.** In the game: the shortest time from a datagram to its confirmation in the last two seconds
(`VunitComm::status`). In the waiting room the host asks each guest once a second ("PING|n", "PONG|n") and tells
everyone ("PINGS|2:35|3:80", the shortest of the last eight); a launcher from before ignores the lines.
**Exact since later on 23 December** (before, a game looked at its sockets once a frame and the figure read up to a
frame too high on each side): a thread of its own takes every datagram off the socket with the time it came
(`net/arrival.cpp`, `DatagramReader`; the room's TCP sockets `ArrivalWatch`), and each datagram ends with how long the
packet it confirms lay at the other side before the confirmation left (four bytes: A5, 1, tenths of a millisecond; the
room's PONG carries microseconds). The ping is arrival minus sending minus that. A game or launcher from before ignores
the end and sends none: with it the figure is the coarse one. Two Cruis'n USA programs on one PC, the log's "ping N ms":

| line | before | now |
|---|---|---|
| direct | 14 to 16 ms | below 1 (shown as 1) |
| 40 ms each way | 100 to 102 ms | 80 ms |
| 40 ms, 20 jitter, 3 % lost | 114 to 119 ms | 80 to 83 ms |

Two launchers in a room on one PC: 1 ms (about 30 before); a new one with one from before 63 and 142 ms in single runs.
All five games linked over 80 ms each way with 60 jitter and 5 % lost: 161 to 169 ms.

**The start for all** (`room_start_tick` in main_win.cpp, `[network] auto_start`, online rooms only). Before, every
player put in coins and pressed START in the attract mode. Now the loading picture stays ("GAME STARTING - GET READY",
then "WAITING FOR THE OTHER PLAYERS ..."), the game's sound off behind it; each game tells the host when its attract
mode runs (two packets of the transport's own, FC "RDY" and FC "GO!"), the host gives the word when every player of the
room has, and all press four coins and START. The picture opens on the selection of track and car. What "the attract
mode runs" is: the V-Unit games' mode word (`in_attract`), California Speed's phase below 4, Cruis'n Exotica's first
coloured picture after the power-up's screens. If the attract mode still runs after a START the coins and START go
again, nine times at most (Off Road Challenge needs the second: the first START falls into "initializing offroad
network"). A game that does not come: until 24 December 2026 the host started after 45 seconds and a guest without a
word after 60; since then nobody goes alone, see "Online play made dependable" above. A game that comes later is given
the word at once. Test switch `--link-room <players>` (a game started with `--link` as if
from a room). Seen in pictures of both sides, two game programs of each of the five games on one PC, twice: both in
the selection together, then in the race. A pair without `--link-room` (the local network) and a pair with
`auto_start = false` stay in the attract mode. A guest 50 seconds late: the host races alone, the guest gets the word.
With four players (later on 23 December; four hidden game programs on one PC, Cruis'n World, Off Road Challenge, Cruis'n
Exotica, California Speed): all four in the selection together, "room start: done, the selection is shown" in each log.
The loading picture's course was read with `MIDV_SPLASH_SHOT=<name>` (`platform/splash.cpp`: a hidden game has no
loading picture on the screen; with it every change of the picture goes to `<name>_<n>.png` and a line in `<name>.txt`)
in all five games: the game's picture, "GAME STARTING - GET READY", "WAITING FOR THE OTHER PLAYERS ...", gone at the
selection. On a real screen nobody has looked at it.

**Everyone chooses the track** (27 December 2026, `[network] fair_pick`, on; the host's switch counts). Linked cabinets have one
track selection and the first gas chooses for all: in the first race between two homes (Cruis'n Exotica) the guest had chosen
while the host's loading picture was still up. Now each game keeps its player's choice back and tells the host (packets FC "PK"); when
all have chosen, or 1.5 seconds before the selection's time is up, the host draws one of the choices. `room_pick_tick` in main_win.cpp,
`VunitComm::pick_*`; `WheelChoice::shared` is set where the selection is a common one (its time in seconds).
- USA, World, Exotica, California Speed: the drawn player's game gets its gas, the others follow by themselves.
- San Francisco Rush, The Rock, Rush 2049 (`follow`): every cabinet chooses for itself, two tracks were two races alone. All games
  get the drawn player's wheel and the gas.
- Off Road Challenge: truck and transmission each for himself (`own`), but all go on together; the track is drawn.
- Every game must know it (capability 51): with a v0.8.1 or older in the room it is as before (tested both ways round).
- Tested with two hidden programs in all eight games, with three in World and Rush 2049; the lot fell on host and guests, and all
  raced the drawn track. Not tested: four players, over a slow line. Test aid: `CRUISN_PICK=<wheel>,<frames>[,<every>]`.

**California Speed's first start in a room raced alone**: the car number lies in the save, and without one it went in at the next
start only. The game now makes its save, gets the number and powers up again (main_seattle_win.cpp, `link_first`).

**The logs.** Beside the programs, all text:

- `recomp.log` - each start now begins with "START <time>, built <date>; <Windows, processor, memory, graphics cards,
  display mode>" and a "settings:" line; a crash writes "CRASH <time>: exception ... at <module>+<offset>; called
  from: ..." (`platform/game_log.cpp`; the offsets are looked up in the build's `MidV Recomp Launcher.map`, which stays
  in the build folder - keep the map of every build that is given out). Trimmed when above 600 KB.
- `network.log` - every ten seconds per connection "ping N ms (smoothed N ms), X % of this side's datagrams lost,
  datagrams arrive / NO datagram arrives (TCP alone), N packets not yet confirmed", the smoothing's line, every notice,
  the room's start ("room start: ...").
- "Save a report file" (launcher, Network page, Trouble) writes `midv-report.txt`: system, settings, the ends of both
  logs, with public addresses, invite codes and the ini's addresses taken out - the one file a player sends. The
  prepared GitHub issue asks for it.

Test aids: `CRUISN_ROOM=open|join`, `CRUISN_SHOT_AT`, `CRUISN_REPORT`, `MIDV_CRASH_TEST`, `--window-shot <png>
--window-shot-at <frame>` (a picture with the notices in it).

## Not done, plainly

- **23 December 2026.** Everything above on one PC with two or four game programs and the test's bad line: nothing
  over the real internet, not two PCs, nothing played by people. The loading picture of the start for all was read from
  the hidden programs' pictures, not seen on a screen. The cars of Off Road Challenge (no places in its packets) and of
  California Speed (measured: the game moves them on itself) are not smoothed; Cruis'n Exotica's are, on the master -
  with two cabinets, not tried with three and four. Cruis'n Exotica's "the attract mode runs" is told by the picture's
  colours, not by a word of the game. A ping between a build from before the exact measurement and a new one is the
  coarse figure.

- **11 December 2026: the change above was not played by people**, and no linked race was driven to its end. It is
  the likely reason for "no start over the internet" below (the picture at 30 ms is the same: at the line, no "Ready,
  Set, Go"), not a proven one.

- **Open, 27 November 2026: no start over the internet in Cruis'n USA.** The user and a friend, joined by invite code:
  both cars at the starting line, each saw the other's wheels turn, no "Ready, Set, Go" (three attempts; the host's
  log: connected, 3807 packets in, 9745 out in 98 seconds). Not reproduced here with two game programs on one PC:
  the linked race starts with 40 / 50 / 60 ms of `VUNITCOMM_LAG`, with the user's settings on the host against the
  defaults on the guest, with the host at 60 and the guest at 57.93 frames a second, and with all three together. The
  ten-second lines in `network.log` were added to see the next attempt. Cruis'n World and Off Road Challenge were not
  tried over the internet.
- **A guest whose host is gone ends** (27 November 2026, the user's wish): the game closes with the message "Host
  disconnected." (`main_win.cpp`, after each frame: a game that joined, had its host and has it no more). Before, a
  guest's Cruis'n USA could lose its way at that moment ("no recompiled code for address 80000000", seen once with
  `VUNITCOMM_LAG=40`). Tested with two game programs: the host's ends in a race, the guest's ends in the same second,
  `network.log` says why. The message box itself was not looked at (test games do not show it). A host whose guest
  leaves plays on.
- Nothing was played by people: not over a network between two PCs, not over the internet, not three or four
  cabinets, no race to its finish. Whether a race stays together over a slow connection is not known.
- In the Off Road Challenge pictures both games show "1st / 2"; whether that is the moment or a fault was not looked
  into.
- "Wait for the other cabinets" (framesync) was tried in the test tool only.
- A guest that takes a number already taken, or a room with fewer cabinets than set, was not tried.
- No relay server: two players whose routers do not let the direct line through cannot meet. A private room is a plain
  TCP connection to the host, not encrypted, and needs a host with a public address.
- The lobby's service (`tools/lobby/worker.js`) was written and not run: there is no account to run it on yet. The
  program's side of it (`room::lobby_*`) was therefore not tried against it.
- The Multiplayer and Local network pages were looked at in hidden launchers' pictures only, not used by hand.
- `tools/lobby`, a list for Cloudflare's free plan, was written and never run; the public rooms above take its place
  (only `[network] lobby` in the ini still uses it, announced by a game).
- California Speed: on one PC only (two test tools, two game programs) - no two PCs, no third or fourth cabinet, no
  race to its finish, nothing played by people. The first start of a new save runs without the link (the save has no unit number yet).

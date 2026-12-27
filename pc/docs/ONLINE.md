# Linking several PCs, step by step

One PC is one cabinet. Cruis'n USA links two, the other games up to four. There are two ways:

- **A room** (ways 1 and 2 below): you meet in the launcher, and one player starts the game on all PCs at the same
  moment. This is the easy way, at home and over the internet.
- **Local network, permanent** (way 3): for PCs that always stand together, like a row of cabinets. Set up once; from
  then on the games link whenever they are started, and everyone starts their own game.

## Before you start (every PC)

1. Unpack the **same version** of MidV Recomp on every PC.
2. Put the game's ROM set into the `roms` folder of every PC (California Speed and the three San Francisco Rush games also their hard disk), as in the
   [Quick start](../../README.md#install).
3. Start the game once alone on every PC, so that you know it runs there and the controls are bound.
4. The first time, Windows asks whether `MidV Recomp Launcher.exe` may use the network: **allow it**. In fullscreen
   that question can lie behind the game - if nobody finds the host, look for it there.

## Way 1: PCs at home, in the same network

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
   Every player chooses a track; when all have, one of the choices is drawn.
   Nobody has to put in coins or press START.
9. When the game ends (Esc), the launcher comes back with the room: the host's room is open again, and the other
   players are put back into it by themselves. When the host ends the game, it ends for everyone.
10. Another game next? The host picks it under **Game** in the room. Everybody stays in the room; each player needs
    that game's ROM set (who has not got it is marked in the list).

Cruis'n World exists in three revisions (Game settings, Version). In a room everyone plays the host's, whatever is set
on the other PCs.

## Way 2: players elsewhere, over the internet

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

## Way 3: PCs that always stand together (local network, permanent)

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

## In the game, and when it does not work

- A line at the lower edge of the picture says what the connection does (waiting for the others, a player left, a weak
  connection). Switches for it are on the pages Multiplayer and Local network under **In the game**.
- Nobody joins: check that everyone has the same version, that Windows' firewall question was allowed on the host,
  and that the code was typed right (the launcher says "That is not an invite code" for a typing error).
- **Copy the network log** and **Save a report file** on both pages collect what happened, to send with a report.
- More, also for the command line: [pc/docs/NETWORK.md](NETWORK.md).

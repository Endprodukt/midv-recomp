// MidV Recomp (Cruis'n USA, Cruis'n World, Off Road Challenge) - Windows front end: settings + launcher, window, video backend, input, pacing
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <GL/gl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "net/reach.h"
#include "net/room.h"
#include "../third_party/miniz/miniz.h"
#include "config/settings.h"
#include "input/controls.h"
#include "input/devices.h"
#include "launcher/launcher.h"
#include <atomic>
#include <thread>

#include "perf.h"
#include "calltrace.h"
#include "platform/cpu_cores.h"
#include "platform/monitors.h"
#include "platform/stall_watch.h"
#include "platform/vblank_clock.h"
#include "machine/midvunit.h"
#include "main_zeus2_win.h"
#include "main_seattle_win.h"
#include "machine/cmos.h"
#include "machine/nvram_manager.h"
#include "machine/telemetry.h"
#include "machine/offroad_pilot.h"
#include "outputs/outputs.h"
#include "platform/audio_wasapi.h"
#include "audio/voice_chat.h"
#include "platform/cursor.h"
#include "platform/splash.h"
#ifndef _WIN32
#include "platform/linux/base.h"
#endif
#include "platform/game_log.h"
#include "update/update.h"
#include "platform/recomp_build.h"
#include "video/video_backend.h"
#include "video/png_io.h"

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")

namespace {

bool g_keys[256];
bool g_pressed[256];           // edge-triggered key presses
bool g_quit = false;
std::thread g_room_thread;             // (linked play, a host: the router's port and the lobby, beside the game)
std::atomic<bool> g_room_stop{false};
std::atomic<bool> g_room_keep_port{false};   // (the launcher's room comes back and takes the router's port over: not closed)
// (however the program ends, the thread is told to finish - it takes the room off the lobby and closes the router's port)
struct RoomEnd { ~RoomEnd() { g_room_stop = true; if (g_room_thread.joinable()) g_room_thread.join(); } } g_room_end;

}   // (out of the unnamed namespace: main_zeus2_win.cpp calls it)

// A game the launcher's online room has started (set after the launcher, below): when it ends the launcher comes back with
// the room, so nothing else is said here. g_room_end_reason is why it ended: 0 the player ended it, 1 the host is gone,
// 2 a guest that did not reach the host's game, 3 a host nobody's game came to.
bool g_room_from_launcher = false;
int g_room_end_reason = 0;
RoomReturn g_room_return;   // (launcher.h: this start is the launcher coming back after such a game)
std::string g_room_go;      // (launcher.h: the pause menu leads to a room)

// A host's room made known beside the game (a thread): the router's port (UPnP) and the lobby; the result goes to
// recomp.log and network.log. Shared by the V-Unit games and Cruis'n Exotica (main_zeus2_win.cpp).
void room_announce_start(const room::Found &me, bool upnp, const std::string &lobby, const std::string &log, const std::string &ver)
{
	if (g_room_thread.joinable()) return;
	g_room_thread = std::thread([me, upnp, lobby, log, ver]() {
		std::string ext, err2, line = ver + " room: port " + std::to_string(me.port);
		if (upnp)
		{
			if (room::upnp_open(me.port, ext, err2)) line += ", opened on the router" + (ext.empty() ? std::string() : " (" + ext + ", invite code " + room::invite_encode(ext, me.port) + ")");
			else line += ", not opened on the router: " + err2;
		}
		const std::string lan = room::local_ip();
		if (!lan.empty()) line += "; on the local network " + lan + " (invite code " + room::invite_encode(lan, me.port) + ")";
		if (FILE *f = std::fopen(log.c_str(), "a")) { std::fprintf(f, "%s\n", line.c_str()); std::fclose(f); }
		room::log("%s", line.c_str());
		// (the lobby keeps a room for twelve minutes: said again every five while the game runs)
		// (Until 24 December 2026 this loop ran only with a lobby set, so without one - always, so far - the router's port
		// was taken back as soon as it was open: the players already connected stayed, nobody could come after them.)
		for (int tick = 0; !g_room_stop; tick++)
		{
			if (!lobby.empty() && tick % 3000 == 0)
			{
				std::string e;
				if (!room::lobby_announce(lobby, me, e) && tick == 0)
					if (FILE *f = std::fopen(log.c_str(), "a")) { std::fprintf(f, "%s room: not listed in the lobby: %s\n", ver.c_str(), e.c_str()); std::fclose(f); }
			}
			Sleep(100);
		}
		if (!lobby.empty()) { std::string e; room::lobby_remove(lobby, me, e); }
		if (upnp && !g_room_keep_port) room::upnp_close(me.port);
	});
}

bool g_hidden = false;         // --hidden (tests): the window is never shown

// Playing alone: the list of public rooms is listened to (net/reach.h) - the menu's Multiplayer page shows it -, and a
// room that opens is said in a box over the game's picture for a few seconds; after the start, the ones there are.
// [network] rooms_show, rooms_notice.
// A room joined from the menu's page is kept beside the game (GameMenu::room_tick). true: its host starts, this game ends.
bool rooms_notice_tick(const Settings::Network &n, GameMenu &menu)
{
	reach::listen(n.rooms_show && (!g_hidden || std::getenv("CRUISN_ROOMS")), n.rooms_server);   // (hidden, a test: no server)
	if (!menu.available() || menu.is_open()) return false;
	std::vector<std::string> room;
	if (menu.room_tick(room)) return true;
	if (!room.empty()) { menu.notice(room); return false; }
	static double next = 0, start = 0, until = 0;
	static std::set<std::string> known;
	static std::vector<std::string> lines;
	const double t = double(GetTickCount64()) / 1000.0;
	if (start == 0) start = t;
	if (t >= next && t - start > 8.0)
	{
		next = t + 0.5;
		std::vector<reach::Room> fresh;
		if (n.rooms_show && n.rooms_notice) for (const reach::Room &r : reach::rooms()) if (!r.playing && !r.full() && known.insert(r.id).second) fresh.push_back(r);
		if (!fresh.empty())
		{
			lines.clear();
			if (fresh.size() == 1) lines.push_back((fresh[0].name.empty() || fresh[0].name == "Room" ? std::string("Somebody") : fresh[0].name) + (fresh[0].locked ? " has a private room open: " : " has a room open: ") + room_game_name(fresh[0].game) + " (" + std::to_string(fresh[0].players) + " of " + std::to_string(fresh[0].cabinets) + " players)");
			else lines.push_back(std::to_string(fresh.size()) + " public rooms are open");
			lines.push_back("Menu > Multiplayer: join");
			until = t + 8.0;
		}
	}
	if (!lines.empty() && t >= until) lines.clear();
	menu.notice(lines);
	return false;
}

// Linked play says what the connection does, in a box over the game's picture (GameMenu::notice) and in network.log:
// a guest that has not reached the host yet, a host whose room is still empty, a player who joined or left, a weak
// connection (ping above 200 ms, or a tenth of the datagrams lost) and one that brings nothing at all. Once a frame
// while the menu is closed; shared by all five games. [network] notices switches it for online play, notices_lan for the
// local network (off unless set), show_ping adds the ping.
// true: the program ends, a room's host has started (rooms_notice_tick).
std::string g_pick_said;   // (room_pick_tick)
bool link_notice_tick(VunitComm &link, const Settings::Network &n, GameMenu &menu)
{
	if (!link.active()) return rooms_notice_tick(n, menu);
	if (!menu.available() || menu.is_open()) return false;
	static double t0 = 0, event_until = 0, weak_until = 0;
	static int peers_before = -1, said = 0;
	static std::string event;
	static bool had = false;
	const double t = double(GetTickCount64()) / 1000.0;
	if (t0 == 0) t0 = t;
	const VunitComm::Status st = link.status();
	const bool host = n.mode == 1;
	std::vector<std::string> lines;
	// (two revisions of a game do not race each other: said whatever the notices' switches say)
	if (!host && !link.game_version.empty() && !link.host_version().empty() && link.host_version() != link.game_version)
	{
		lines.push_back("The host plays another revision of this game (" + link.host_version() + ", this PC " + link.game_version + ").");
		lines.push_back("Linked play needs the same one on every PC: launcher, Game settings, Version.");
		menu.notice(lines, true);
		return false;
	}
	bool warning = false;
	int kind = 0;   // (what is said, for the log: 1 not reached, 2 interrupted, 3 weak)
	char text[160];
	if (peers_before >= 0 && st.peers != peers_before && host)
	{
		std::snprintf(text, sizeof text, st.peers > peers_before ? "A player has joined - %d players are linked" : "A player has left - %d players are linked", st.peers + 1);
		event = st.peers ? text : "The other players have left - you play alone";
		event_until = t + 5.0;
	}
	if (peers_before == 0 && st.peers && !host) { event = "Connected to the host"; event_until = t + 4.0; }
	peers_before = st.peers;
	if (!st.peers)
	{
		if (host && t < event_until) lines.push_back(event);
		else if (host && !had && t - t0 < 12.0) lines.push_back("Linked play: waiting for the other players to join");
		else if (!host && !had && t - t0 >= 2.0)
		{
			if (t - t0 < 10.0) lines.push_back("Connecting to the host...");
			else
			{
				std::snprintf(text, sizeof text, "The host is not reached (%d s). Is the host's game running?", int(t - t0));
				lines.push_back(text);
				lines.push_back("This game keeps trying; network.log beside the programs says why.");
				warning = true; kind = 1;
			}
		}
	}
	else
	{
		had = true;
		if (st.silent_ms > 2500)
		{
			std::snprintf(text, sizeof text, "Connection interrupted: nothing from the other players for %d s", st.silent_ms / 1000);
			lines.push_back(text);
			warning = true; kind = 2;
		}
		else
		{
			if (st.ping_ms > 200 || st.loss_percent >= 10) weak_until = t + 4.0;
			if (t < weak_until)
			{
				if (st.ping_ms >= 0) std::snprintf(text, sizeof text, "Weak connection: ping %d ms, %d %% lost - the other cars may jump", st.ping_ms, st.loss_percent);
				else std::snprintf(text, sizeof text, "Weak connection - the other cars may jump");
				lines.push_back(text);
				warning = true; kind = 3;
			}
			else if (t < event_until) lines.push_back(event);
		}
	}
	if (kind != said)
	{
		if (kind) room::log("link: notice over the game - %s (ping %d ms, %d %% lost, %d ms since anything arrived, %s)", lines[0].c_str(), st.ping_ms, st.loss_percent, st.silent_ms,
		                    st.datagrams ? "datagrams arrive" : "no datagram arrives");
		else room::log("link: the notice over the game is gone (ping %d ms, %d %% lost)", st.ping_ms, st.loss_percent);
		said = kind;
	}
	if (!(n.room_mode ? n.notices : n.notices_lan)) lines.clear();
	if (!g_pick_said.empty() && !warning) lines = {g_pick_said};   // (whatever the switch says: the gas does nothing else meanwhile)
	if (n.show_ping && st.peers && lines.empty())
	{
		if (st.ping_ms >= 0) std::snprintf(text, sizeof text, "Ping %d ms", st.ping_ms); else std::snprintf(text, sizeof text, "Ping not measured");
		lines.push_back(text);
	}
	menu.notice(lines, warning);
	return false;
}

struct RoomStart { bool hide = false, coin = false, start = false, give_up = false; const char *caption = ""; };

// A game started from the launcher's online room goes to its selection by itself, with every other game of the room
// (the user, 23 December 2026; not for cabinets linked over the local network, which start as in the arcade): the game
// says that it is ready - its attract mode runs -, the host gives the word when all are (VunitComm::start_ready), and
// from the word on each game presses four coins and START. Until the selection stands the loading picture stays over the
// game. `attract` is what the game's program knows: the attract mode runs, nobody plays - a game is ready when that has
// held for a second (the start-up's screens take no START), and while it still holds after a START the coins and START
// are pressed again, nine times at most.
// Nobody goes alone (the user, 24 December 2026: "es muessen alle Teilnehmer warten, im Ladescreen, bis alle
// startbereit sind"; before, the host gave the word after 45 seconds and a guest went by itself after 60): a game
// that is connected is waited for as long as it loads, five minutes at most. A game that has not connected within 90
// seconds is not coming - the host starts with those that are there; a host nobody came to and a guest that does not
// reach the host give up (give_up: the game ends, the launcher's room comes back).
// Once a frame of the game; shared by all five games. [network] auto_start.
RoomStart room_start_tick(VunitComm &link, const Settings::Network &n, bool attract)
{
	RoomStart r;
	static int state = 0, k = 0, held = 0, left = 0, rounds = 0;   // 0 the game starts up, 1 waiting for the word, 2 pressing, 3 done
	static double t0 = 0, t_host = 0;
	static char caption[64];
	if (state == 3 || !n.room_mode || !n.auto_start || !link.active()) return r;
	const double t = double(GetTickCount64()) / 1000.0;
	if (t0 == 0) t0 = t;
	if (state == 0)
	{
		held = attract ? held + 1 : 0;
		if (held >= 60)
		{
			link.start_players = n.room_players;
			link.start_ready();
			t0 = t; state = 1;
			room::log("room start: this game is ready (%s, %d players in the room) - waiting for the others", n.room_mode == 1 ? "host" : "guest", n.room_players);
		}
		else if (t - t0 > 180.0) { state = 3; room::log("room start: the game's attract mode has not come within three minutes - no automatic start"); return r; }
	}
	if (state == 1)
	{
		const int here = link.peers() + 1;
		if (n.room_mode == 1 && !link.start_word())
		{
			if (here < link.start_players && t - t0 > 90.0)
			{
				if (here < 2)
				{
					room::log("room start: no other player's game has connected within 90 seconds - this game ends");
					state = 3; r.give_up = true;
					return r;
				}
				room::log("room start: %d of %d games have connected within 90 seconds - the start goes on without the others", here, link.start_players);
				link.start_players = here;
			}
			if (t - t0 > 300.0) { room::log("room start: a connected game has not become ready within five minutes - starting without waiting for it"); link.start_now(); }
		}
		if (n.room_mode == 2 && !link.start_word())
		{
			if (link.peers() || t_host == 0) t_host = t;
			if (t - t_host > 90.0 || t - t0 > 330.0)
			{
				room::log(t - t_host > 90.0 ? "room start: the host's game has not been reached for 90 seconds - this game ends" : "room start: no word from the host within five and a half minutes - this game ends");
				state = 3; r.give_up = true;
				return r;
			}
		}
		if (link.start_word())
		{
			room::log("room start: coins and START are pressed now");
			state = 2; k = 0;
		}
	}
	if (state == 2)
	{
		k++;
		for (int c = 0; c < 4; c++) r.coin |= k >= 10 + 40 * c && k < 20 + 40 * c;
		r.start = k >= 200 && k < 208;
		left = (k >= 208 || rounds > 0) && !attract ? left + 1 : 0;
		// (another try is over with its first press that is taken: California Speed's guest had its track selection from the
		// second try's first coin on, and that try's START chose a track behind the loading picture, 27 December 2026)
		if (rounds > 0 && !attract) r.coin = r.start = false;
		if (left >= 45) { state = 3; room::log("room start: done, the selection is shown"); return r; }
		if (k >= 300)
		{
			if (++rounds >= 9) { state = 3; room::log("room start: the game has not taken START in nine tries - no automatic start"); return r; }
			room::log("room start: the attract mode still runs - coins and START again");
			k = 0;
		}
	}
	r.hide = true;
	r.caption = "GAME STARTING - GET READY";
	if (state == 1 && t - t0 > 3.0)
	{
		// who is waited for: the host knows how many games have not said they are ready, a guest whether it has the host
		const int missing = n.room_mode == 1 ? std::max(0, link.start_players - link.peers() - 1) + link.start_unready() : 0;
		if (missing > 0) std::snprintf(caption, sizeof caption, "WAITING FOR %d PLAYER%s TO LOAD ...", missing, missing == 1 ? "" : "S");
		else std::snprintf(caption, sizeof caption, "%s", n.room_mode == 2 && !link.peers() ? "CONNECTING TO THE HOST ..." : "WAITING FOR THE OTHER PLAYERS ...");
		r.caption = caption;
	}
	return r;
}

// One track for all, and every player has a say (the user, 27 December 2026, after the first race between two homes: "ich
// hatte keine chance ein level zu waehlen"). Linked cabinets share the track selection and the first gas chooses for all of
// them: a guest with the foot down chose while the host's loading picture still lay over the selection. In an online room
// ([network] fair_pick, the host's) a press of the gas at that selection (WheelChoice::shared) is kept from the game: it
// holds the player's wheel where it is and tells the host. When every player has chosen, or the time is nearly up, the host
// draws one of them (VunitComm::pick_decide) and that player's game gets its gas; the others are taken along, as ever (the
// Rush games do not take them along - two players with two tracks raced each alone -: there every game gets the drawn
// player's wheel and the gas). The
// gas is kept back too from the word to start until the picture opens, and after the choice until it has been let go (a
// foot still down would choose the car). Should the host's word not come, whoever has chosen presses for himself.
// Once a frame, after the controls and room_start_tick; hidden: the loading picture is up. Shared by all the games.
void room_pick_tick(VunitComm &link, const Settings::Network &n, const WheelChoice &c, bool hidden, uint8_t &wheel, uint8_t &gas, bool &start)
{
	enum { Idle, Choosing, Chosen, Word, Done };
	static int state = Idle, press = 0;
	static bool armed = false, let_go = true, mine = false, own = false, follow = false;
	static uint8_t held = 0x80;
	static uint32_t screen = 0, up_screen = 0;
	static double up_at = 0, word_at = 0;
	static bool was_up = false;
	if (!n.room_mode) return;
	const double t = double(GetTickCount64()) / 1000.0;
	const bool up = c.up && c.shared > 0.0f;
	if (up && (!was_up || c.screen != up_screen)) { up_at = t; up_screen = c.screen; }
	was_up = up;
	// (testing: CRUISN_PICK=<wheel>,<frames after the picture has opened to the gas>[,<frames to the next>]; without the
	// third the foot stays down)
	static const char *const test = std::getenv("CRUISN_PICK");
	static int shown = 0;
	if (test && !hidden && c.up)
	{
		int w = 128, at = 60, every = 0;
		std::sscanf(test, "%d,%d,%d", &w, &at, &every);
		wheel = uint8_t(w);
		if (++shown >= at && (every > 0 ? (shown - at) % every < 20 : shown < at + 600)) gas = 255;
	}
	const bool foot = gas >= 128 || start;
	const int before = state;
	g_pick_said.clear();
	if (!link.active() || !link.pick_ready()) { state = Idle; let_go = true; link.pick_tell(0); return; }
	if (hidden) { if (link.start_word()) { gas = 0; let_go = false; } return; }
	if (!up && state != Word) { state = Idle; link.pick_tell(0); }
	if (up && (state == Idle || c.screen != screen)) { state = Choosing; armed = false; screen = c.screen; own = c.own; follow = c.follow; mine = false; link.pick_word(); link.pick_tell(1); }
	if (state == Choosing || state == Chosen)
	{
		int chosen = 0, all = 0;
		link.pick_count(chosen, all);
		if (!foot) armed = true;
		if (state == Choosing && foot && armed) { state = Chosen; held = wheel; link.pick_tell(2, held); }
		link.pick_count(chosen, all);
		char text[96];
		if (state == Chosen) std::snprintf(text, sizeof text, "%s - waiting for the others (%d of %d)", c.own ? "Chosen" : "Your track is chosen", chosen, all);
		else if (c.own) std::snprintf(text, sizeof text, "%d of %d have chosen - the track is chosen together", chosen, all);
		else if (chosen > 0) std::snprintf(text, sizeof text, "Choose a track - %d of %d have chosen", chosen, all);
		else std::snprintf(text, sizeof text, "Everyone chooses a track, one of the choices is drawn");
		g_pick_said = text;
		const double left = c.shared - (t - up_at);
		if (n.room_mode == 1 && ((all > 0 && chosen == all) || (left < 1.5 && chosen > 0))) link.pick_decide(c.own);
		if (const int w = link.pick_word()) 
		{
			mine = w == 2; state = Word; press = 0; word_at = t;
			if (follow && !mine) { held = link.pick_wheel(); press = -30; }   // (the wheel first, half a second for the game to follow it)
		}
		else if (state == Chosen && left < 0.6) { mine = true; state = Word; press = 0; word_at = t; room::log("selection: no word from the host, this player's choice is pressed"); }
		if (state == Chosen || (state == Word && (mine || follow))) wheel = held;
		gas = 0; start = false; let_go = false;
	}
	else if (state == Word)
	{
		const bool still = up && c.screen == screen && t - word_at < 3.0;
		if (!own) g_pick_said = mine ? "Your track was drawn" : "Another player's track was drawn";
		gas = 0; start = false; let_go = false;
		if ((mine || follow) && still) { wheel = held; if (++press > 0 && press % 30 < 12) gas = 255; }
		if (!still && t - word_at > (own ? 0.2 : 2.0)) { state = up ? Done : Idle; link.pick_tell(0); }
	}
	else if (!let_go)
	{
		if (!foot) let_go = true;
		else { gas = 0; start = false; }
	}
	if (state != before) room::log("selection: %s", state == Choosing ? "the shared one is up" : state == Chosen ? "this player has chosen" : state == Word ? (mine ? "this player's choice counts" : "another player's choice counts") : "over");
}

namespace {

bool g_toggle_fs = false;
bool g_hide_mouse = true;      // no pointer over the game's picture
bool g_menu_esc = false;       // Esc while the options menu is open: closes it
GameMenu *g_menu = nullptr;    // the options menu of the running game, while it exists
const ControlSettings *g_bindings = nullptr;   // the bindings: Esc quits only while no action has it
int  g_size_w = 0, g_size_h = 0;

LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	const bool menu_open = g_menu && g_menu->takes_input();
	if (menu_open && g_menu->message(h, m, w, l)) return 1;
	switch (m)
	{
	case WM_SETCURSOR:
		if (LOWORD(l) == HTCLIENT && g_hide_mouse && !menu_open) { SetCursor(nullptr); return TRUE; }
		break;
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		if (w < 256) { if (!g_keys[w]) g_pressed[w] = true; g_keys[w] = true; }
		if (w == VK_F11 || (w == VK_RETURN && (GetKeyState(VK_MENU) & 0x8000))) g_toggle_fs = true;
		if (w == VK_ESCAPE && !menu_open && !(g_bindings && key_bound_anywhere(*g_bindings, "ESC"))) g_quit = true;   // (in the options menu Esc is "back")
		return 0;
	case WM_KEYUP:
	case WM_SYSKEYUP:
		if (w < 256) g_keys[w] = false;
		return 0;
	case WM_SYSCOMMAND:
		if ((w & 0xfff0) == SC_KEYMENU) return 0;      // no menu activation on Alt
		break;
	case WM_KILLFOCUS:
		std::fill(std::begin(g_keys), std::end(g_keys), false);
		return 0;
	case WM_SIZE:
		g_size_w = LOWORD(l); g_size_h = HIWORD(l);
		return 0;
	case WM_ERASEBKGND: return 1;
	case WM_CLOSE: g_quit = true; return 0;
	case WM_DESTROY: PostQuitMessage(0); return 0;
	}
	return DefWindowProcA(h, m, w, l);
}

// ---- monitors / window modes -----------------------------------------------------------------------------

// the monitor chosen in the launcher (the same list, platform/monitors.h)
RECT monitor_rect(const VideoSettings &v)
{
	const std::vector<MonitorDesc> mons = list_monitors();
	if (mons.empty()) return RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
	return mons[size_t(find_monitor(mons, v.monitor_device, v.monitor))].rc;
}

// applies the window mode to an existing window
void apply_window_mode(HWND hwnd, const VideoSettings &v, WindowMode mode)
{
	RECT mon = monitor_rect(v);
	int mw = mon.right - mon.left, mh = mon.bottom - mon.top;
	const DWORD vis = g_hidden ? 0 : WS_VISIBLE;
	const UINT show = SWP_FRAMECHANGED | (g_hidden ? SWP_NOACTIVATE : SWP_SHOWWINDOW);
	if (mode == WindowMode::Fullscreen)
	{
		SetWindowLong(hwnd, GWL_STYLE, WS_POPUP | vis);
		SetWindowPos(hwnd, HWND_TOP, mon.left, mon.top, mw, mh, show);
		return;
	}
	DWORD style = mode == WindowMode::Borderless ? (WS_POPUP | vis) : (WS_OVERLAPPEDWINDOW | vis);
	RECT r{0, 0, std::min<int>(v.window_w, mw), std::min<int>(v.window_h, mh)};
	AdjustWindowRect(&r, style, FALSE);
	int w = r.right - r.left, h = r.bottom - r.top;
	SetWindowLong(hwnd, GWL_STYLE, style);
	SetWindowPos(hwnd, HWND_TOP, mon.left + (mw - w) / 2, mon.top + (mh - h) / 2, w, h, show);
}

// ---- CPU presenter: the reference rasterizer's frame through GDI ------------------------------------------------

struct CpuPresenter
{
	HWND hwnd = nullptr;
	VideoOptions opt;
	std::vector<uint32_t> buf;
	// the bezel (video/bezel.h), its pixels as GDI wants them (BGRA), and drawn once for the window's size: the bars
	// beside the picture are copied from that each frame (GDI's smooth scaling of a large picture costs milliseconds)
	Bezel bezel;
	HDC bezel_dc = nullptr;
	HBITMAP bezel_bmp = nullptr, bezel_old = nullptr;
	int bezel_w = 0, bezel_h = 0, bezel_pw = 0, bezel_ph = 0;   // (the window's size and the picture's the cache was drawn for)
	void set_bezel(const Bezel *b)
	{
		drop_bezel_cache();
		bezel = b ? *b : Bezel{};
		for (size_t i = 0; i + 3 < bezel.rgba.size(); i += 4) std::swap(bezel.rgba[i], bezel.rgba[i + 2]);
	}
	void drop_bezel_cache()
	{
		if (bezel_dc) { SelectObject(bezel_dc, bezel_old); DeleteObject(bezel_bmp); DeleteDC(bezel_dc); }
		bezel_dc = nullptr; bezel_bmp = bezel_old = nullptr; bezel_w = bezel_h = 0;
	}
	~CpuPresenter() { drop_bezel_cache(); }

	void present(const MidVUnit &m, int win_w, int win_h)
	{
		if (win_w <= 0 || win_h <= 0) return;
		int w = m.screen_w(), h = m.screen_h();
		buf.resize(size_t(w) * h);
		for (int y = 0; y < h; y++)
			std::memcpy(&buf[size_t(y) * w], m.frame_rgba() + size_t(y) * MidVUnit::FRAME_STRIDE, size_t(w) * 4);
		HDC dc = GetDC(hwnd);
		float dw = float(win_w), dh = float(win_h), tw = dw, th = dh;
		if (opt.keep_aspect)
		{
			if (dw / dh > opt.aspect) { th = dh; tw = dh * opt.aspect; } else { tw = dw; th = dw / opt.aspect; }
			if (opt.integer_scale)
			{
				float k = std::max(1.0f, std::floor(th / float(h)));
				th = k * h; tw = th * opt.aspect;
				if (tw > dw) { tw = dw; th = tw / opt.aspect; }
			}
		}
		int x0 = int((dw - tw) / 2), y0 = int((dh - th) / 2);
		const int x1 = x0 + int(tw), y1 = y0 + int(th);
		BITMAPINFO bi{};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = w;
		bi.bmiHeader.biHeight = -h;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		if (!bezel.rgba.empty() && opt.keep_aspect && (bezel_w != win_w || bezel_h != win_h || bezel_pw != int(tw) || bezel_ph != int(th)))
		{
			drop_bezel_cache();
			bezel_dc = CreateCompatibleDC(dc);
			bezel_bmp = CreateCompatibleBitmap(dc, win_w, win_h);
			bezel_old = HBITMAP(SelectObject(bezel_dc, bezel_bmp));
			bezel_w = win_w; bezel_h = win_h; bezel_pw = int(tw); bezel_ph = int(th);
			PatBlt(bezel_dc, 0, 0, win_w, win_h, BLACKNESS);
			float r[4];
			bezel_place(bezel, float(x0), float(y0), tw, th, r);
			BITMAPINFO bb = bi;
			bb.bmiHeader.biWidth = bezel.w; bb.bmiHeader.biHeight = -bezel.h;
			SetStretchBltMode(bezel_dc, HALFTONE);
			SetBrushOrgEx(bezel_dc, 0, 0, nullptr);
			StretchDIBits(bezel_dc, int(std::lround(r[0])), int(std::lround(r[1])), int(std::lround(r[2] - r[0])), int(std::lround(r[3] - r[1])),
			              0, 0, bezel.w, bezel.h, bezel.rgba.data(), &bb, DIB_RGB_COLORS, SRCCOPY);
		}
		// Only the letterbox bars, black or from the bezel. Clearing the whole window before StretchDIBits
		// exposes a black frame between two separate GDI operations on some displays.
		const bool frame = bezel_dc && opt.keep_aspect && !bezel.rgba.empty();
		auto bar = [&](int x, int y, int bw, int bh) {
			if (bw <= 0 || bh <= 0) return;
			if (frame) BitBlt(dc, x, y, bw, bh, bezel_dc, x, y, SRCCOPY); else PatBlt(dc, x, y, bw, bh, BLACKNESS);
		};
		bar(0, 0, x0, win_h);
		bar(x1, 0, win_w - x1, win_h);
		bar(x0, 0, x1 - x0, y0);
		bar(x0, y1, x1 - x0, win_h - y1);
		SetStretchBltMode(dc, opt.smooth_output ? HALFTONE : COLORONCOLOR);
		StretchDIBits(dc, x0, y0, int(tw), int(th), 0, 0, w, h, buf.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
		ReleaseDC(hwnd, dc);
	}
};

// Supersampling: with an internal resolution above 1x (at 1x the arcade's own pixels are wanted) the picture is rendered
// finer than asked for, up to twice the window's resolution and at most twice the setting, and averaged down when it is
// shown (the present pass of the backends): every edge and every texture is smoothed, not only what a post filter finds.
// (outside the file's own namespace: Cruis'n Exotica's program, src/main_zeus2_win.cpp, takes the same options)
} // namespace
int g_view_h = 0;   // the window's client height, once known
// (`rows`, `cols`: the game's picture at 1x - the V-Unit's 512 x 400; Rush 2049's is 640 x 480, and with 400 its 4x became
// 8x on a screen of 1440 rows where 6x is twice the window)
int render_scale(const VideoSettings &v, int wide_margin, int rows, int cols)
{
	int sc = v.internal_scale;
	if (v.supersampling > 1 && sc > 1 && g_view_h > 0)
	{
		const int twice_the_window = (2 * g_view_h + rows - 1) / rows;
		sc = std::clamp(twice_the_window, sc, std::min(16, sc * v.supersampling));
		while (sc > v.internal_scale && (cols + 2 * wide_margin) * sc > 16384) sc--;   // (a page is one texture)
	}
	return sc;
}

VideoOptions make_video_options(const VideoSettings &v)
{
	VideoOptions o;
	o.scale = render_scale(v, wide_margin_for(v));
	o.look = v.look;
	o.look_strength = float(v.look_strength) / 100.0f;
	o.vsync = v.vsync;
	o.filter_textures = v.texture_filter;
	o.smooth_output = v.smooth_output;
	o.frame_ahead_limit = v.frame_ahead_limit;
	o.interpolate = v.interpolate;
	o.wide_margin = wide_margin_for(v);
	o.integer_scale = v.integer_scale;
	o.keep_aspect = v.aspect != AspectMode::Stretch;
	o.shadow_strength = float(v.shadow_strength) / 100.0f;
	o.shadow_soft = float(v.shadow_softness) / 10.0f;
	o.aspect = v.aspect == AspectMode::Wide169 ? 16.0f / 9.0f : v.aspect == AspectMode::Wide219 ? 21.0f / 9.0f : 4.0f / 3.0f;
	return o;
}
namespace {

std::string arg_value(const std::string &a, const char *key)
{
	size_t p = a.find(key);
	if (p == std::string::npos) return {};
	const bool quoted_arg = p > 0 && a[p - 1] == '"';
	p += std::strlen(key);
	// --key=value, one argument (as RecompLauncher passes a file: "--rom=D:\My ROMs\x.zip", quoted as a whole)
	if (p < a.size() && a[p] == '=')
	{
		p++;
		const size_t e = a.find(quoted_arg ? '"' : ' ', p);
		return a.substr(p, e == std::string::npos ? e : e - p);
	}
	while (p < a.size() && a[p] == ' ') p++;
	if (p < a.size() && a[p] == '"')
	{
		size_t e = a.find('"', p + 1);
		return a.substr(p + 1, e == std::string::npos ? e : e - p - 1);
	}
	size_t e = a.find(' ', p);
	return a.substr(p, e == std::string::npos ? e : e - p);
}

// Shortcut to the executable that is actually running, including its own icon.
bool create_desktop_shortcut(const char *name)
{
#ifndef _WIN32
	return midv_desktop_entry(name, g_app_kind);
#else
	char exe[MAX_PATH], desk[MAX_PATH];
	GetModuleFileNameA(nullptr, exe, MAX_PATH);
	// a game's starter (--app) beside the program: the shortcut is to that, the program with that game's name and icon
	if (g_app_kind != 0)
	{
		std::string starter = exe;
		starter = starter.substr(0, starter.find_last_of("\\/") + 1) + name + ".exe";
		if (GetFileAttributesA(starter.c_str()) != INVALID_FILE_ATTRIBUTES && starter.size() < MAX_PATH) std::strcpy(exe, starter.c_str());
	}
	if (FAILED(SHGetFolderPathA(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desk))) return false;
	std::string dir = exe;
	dir = dir.substr(0, dir.find_last_of("\\/"));
	const std::string lnk = std::string(desk) + "\\" + name + ".lnk";
	const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
	bool ok = false;
	IShellLinkA *link = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkA, reinterpret_cast<void **>(&link))) && link)
	{
		link->SetPath(exe);
		link->SetWorkingDirectory(dir.c_str());
		link->SetIconLocation(exe, 0);
		link->SetDescription(name);
		IPersistFile *file = nullptr;
		if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&file))) && file)
		{
			wchar_t wide[MAX_PATH];
			MultiByteToWideChar(CP_ACP, 0, lnk.c_str(), -1, wide, MAX_PATH);
			ok = SUCCEEDED(file->Save(wide, TRUE));
			file->Release();
		}
		link->Release();
	}
	if (com) CoUninitialize();
	return ok;
#endif
}

std::string exe_dir()
{
	char path[MAX_PATH];
	GetModuleFileNameA(nullptr, path, MAX_PATH);
	std::string p = path;
	return p.substr(0, p.find_last_of("\\/") + 1);
}

// --prepare: RecompLauncher's setup step (recomplauncher.json, "prepare"). No window, no question: it checks the copies it
// is given (--check-usa=, --check-world=, --check-offroad=) as the game will load
// them, in the revision the configuration names, and prints "progress <0..1> <text>" lines. A copy that is wrong: the line
// "wrong-input <input> <reason>" (the input of recomplauncher.json) and exit code 2. The games read the copies where they
// are, so nothing is written.
int prepare_check(const std::string &a, const Settings &S)
{
	const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
	auto say = [&](const std::string &line) {
		const std::string l = line + "\n";
		DWORD n = 0;
		if (out && out != INVALID_HANDLE_VALUE) WriteFile(out, l.data(), DWORD(l.size()), &n, nullptr);
	};
	struct Copy { const char *arg, *input, *name; std::string version; };
	const Copy copies[] = {
		{"--check-usa", "usa", "Cruis'n USA", S.version_usa},
		{"--check-world", "world", "Cruis'n World", S.version_world},
		{"--check-offroad", "offroad", "Off Road Challenge", S.version_offroad},
	};
	int total = 0, done = 0;
	for (const Copy &c : copies) total += arg_value(a, c.arg).empty() ? 0 : 1;
	if (total == 0) { say("progress 1 Nothing to check"); return 0; }
	for (const Copy &c : copies)
	{
		const std::string path = arg_value(a, c.arg);
		if (path.empty()) continue;
		say("progress " + std::to_string(double(done) / total).substr(0, 4) + " Checking " + c.name);
		std::string err;
		// what the game does with it: every ROM by its CRC (rom_crcs.h), the revision the configuration names
		auto m = std::make_unique<MidVUnit>();
		if (!m->load_roms(path, c.version, err)) { say(std::string("wrong-input ") + c.input + " " + c.name + ": " + err); return 2; }
		done++;
	}
	say(total == 1 ? "progress 1 Your copy is MAME's set" : "progress 1 Your copies are MAME's sets");
	return 0;
}

} // namespace

// A game from the launcher's online room: however it ends - Esc, the host gone, a fault - the program is started again
// as the launcher with the room (the user, 24 December 2026: "man sollte im launcher im Raum landen"; before, Esc ended
// the game and with it the program, and the room was gone). `args` empty: not from a room.
struct RoomBack
{
	std::string args, ini;
	bool host = false;
	~RoomBack()
	{
		if (g_room_go.empty()) g_room_go = room_args_now();   // (this game was ended while its player waited in a room)
		// (a public room stays on the list when it comes back; the line to it ends with this game either way)
		reach::leave(!args.empty() && g_room_go.empty());
		reach::finish();
		if (!g_room_go.empty()) args = g_room_go + ini;   // (the pause menu's Multiplayer page: on to a room)
		if (args.empty()) return;
		// (a host's router port goes on to the room that opens again: this game's own asking is ended first, the port kept)
		g_room_keep_port = host;
		g_room_stop = true;
		if (g_room_thread.joinable()) g_room_thread.join();
		char self[MAX_PATH * 2];
		const DWORD n = GetModuleFileNameA(nullptr, self, DWORD(sizeof self));
		if (n == 0 || n >= sizeof self) return;
		std::string cmd = "\"" + std::string(self) + "\" " + args + " --room-reason " + std::to_string(g_room_end_reason);
		STARTUPINFOA si{};
		si.cb = sizeof si;
		PROCESS_INFORMATION pi{};
		// (out of the job of a game's starter, which ends with this program: platform/game_starter.cpp)
		if (CreateProcessA(self, cmd.data(), nullptr, nullptr, FALSE, CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi) ||
		    CreateProcessA(self, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
		{
			CloseHandle(pi.hThread);
			CloseHandle(pi.hProcess);
		}
	}
};

// A public room's game started without the launcher (--room-play): the line to its host is made anew, this program being
// another one than the one that joined. The host's side answers while its game loads and runs (net/reach.h), and its game
// waits for the others. Behind the game's loading picture; false: there is no line, or the player closed it.
static bool public_line(HINSTANCE hi, Settings &S)
{
	Settings::Network &n = S.network;
	reach::listen(n.rooms_show && (!g_hidden || std::getenv("CRUISN_ROOMS")), n.rooms_server);
	HWND w = nullptr;
	static bool closed = false;
	Splash splash;
	if (!g_hidden)
	{
		WNDCLASSA wc{};
		wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT { if (m == WM_CLOSE) { closed = true; return 0; } return DefWindowProcA(h, m, w, l); };
		wc.hInstance = hi;
		wc.lpszClassName = "MidVRoomLine";
		RegisterClassA(&wc);
		w = CreateWindowA(wc.lpszClassName, "MidV Recomp", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, hi, nullptr);
		apply_window_mode(w, S.video, S.video.window_mode);
		splash.show_game(w, "CONNECTING TO THE ROOM ...", game_of_version(S.version));
	}
	reach::join(n.room_public, n.upnp);
	bool there = false;
	for (bool wait = true; wait;)
	{
		MSG msg;
		while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
		const reach::Line line = reach::line();
		there = line == reach::Line::Connected;
		wait = !there && line != reach::Line::Failed && line != reach::Line::None && !closed;
		Sleep(20);
	}
	if (there) { n.room_address = "127.0.0.1"; n.room_port = reach::local_port(); }
	else room::log("room: the game of the room does not start here - %s", reach::reason().empty() ? "closed by the player" : reach::reason().c_str());
	splash.hide();
	if (w) DestroyWindow(w);
	return there;
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE, LPSTR cmdline, int)
{
	// real pixels on every monitor, before any window exists: otherwise Windows reports a scaled display smaller than it is (a 4K TV
	// at 200 % as 1920 x 1080) and stretches the picture. Per monitor, because a TV often has another scaling than the desktop.
	using SetDpiCtx = BOOL(WINAPI *)(HANDLE);
	if (auto set_ctx = reinterpret_cast<SetDpiCtx>(GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDpiAwarenessContext")))
	{
		if (!set_ctx(reinterpret_cast<HANDLE>(-4)))   // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 (Windows 10 1703+)
			set_ctx(reinterpret_cast<HANDLE>(-3));     // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE
	}
	else SetProcessDPIAware();

	std::string a = cmdline;
	std::string dir = exe_dir();
	// The settings: midvunit.ini (until 13 December 2026 cruisn.ini - renamed by the user's word: the package holds four
	// games now). An install that has only the old one gets it renamed, its .bak with it.
	std::string ini = dir + "midvunit.ini";
	if (GetFileAttributesA(ini.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributesA((dir + "cruisn.ini").c_str()) != INVALID_FILE_ATTRIBUTES)
	{
		MoveFileA((dir + "cruisn.ini").c_str(), ini.c_str());
		MoveFileA((dir + "cruisn.ini.bak").c_str(), (ini + ".bak").c_str());
	}
	if (std::string v = arg_value(a, "--ini"); !v.empty()) ini = v;

	// Which program this is: the launcher's, or - with --app usa | world | offroad | exotica | calspeed | rush | rock | rush2049 | cartfury, which Cruis'n USA.exe, Cruis'n
	// World.exe, Off Road Challenge.exe and Cruis'n Exotica.exe put in front of their command line (src/platform/game_starter.cpp)
	// - that game's. (4 was War Gods'.)
	// (Until 12 December 2026 each was a whole program of its own, built with CRUISN_APP_KIND.)
	const std::string app = arg_value(a, "--app");
	g_app_kind = app == "usa" ? 1 : app == "world" ? 2 : app == "offroad" ? 3 : app == "exotica" ? 5 : app == "calspeed" ? 6 : app == "rush" ? 7 : app == "rock" ? 8 : app == "rush2049" ? 9 : app == "cartfury" ? 10 : 0;
	const int app_kind = g_app_kind;

	Settings S;
	S.load(ini);
	if (app_kind == 1) { S.version = S.version_usa; S.rom = S.rom_usa; }
	if (app_kind == 2) { S.version = S.version_world; S.rom = S.rom_world; }
	if (app_kind == 3) { S.version = S.version_offroad; S.rom = S.rom_offroad; }
	if (app_kind == 5) { S.version = S.version_exotica; S.rom = S.rom_exotica; }   // (Cruis'n Exotica: main_zeus2_win.cpp)
	if (app_kind == 6) { S.version = S.version_calspeed; S.rom = S.rom_calspeed; }   // (California Speed: main_seattle_win.cpp)
	if (app_kind == 7 || app_kind == 8 || app_kind == 9) { const int g = app_kind == 7 ? kGameRush : app_kind == 8 ? kGameRock : kGame2049; S.version = S.game_version(g); S.rom = S.game_rom(g); }   // (San Francisco Rush, The Rock, Rush 2049: likewise)
	if (app_kind == 10) { S.version = S.version_fury; S.rom = S.rom_fury; }   // (CART Fury: likewise)
	if (a.find("--prepare") != std::string::npos) return prepare_check(a, S);   // (RecompLauncher's setup step: no window)
	// --play usa | world | offroad | exotica (the launcher's program; RecompLauncher starts the four games this way):
	// that game straight away, in the revision the configuration names, without Home. The game programs take a bare --play.
	const std::string play_game = app_kind == 0 ? arg_value(a, "--play") : std::string();
	const bool play_named = play_game == "usa" || play_game == "world" || play_game == "offroad" || play_game == "exotica" || play_game == "calspeed" || play_game == "rush" || play_game == "rock" || play_game == "rush2049" || play_game == "cartfury";
	if (play_game == "usa") { S.version = S.version_usa; S.rom = S.rom_usa; }
	if (play_game == "world") { S.version = S.version_world; S.rom = S.rom_world; }
	if (play_game == "offroad") { S.version = S.version_offroad; S.rom = S.rom_offroad; }
	if (play_game == "exotica") { S.version = S.version_exotica; S.rom = S.rom_exotica; }
	if (play_game == "calspeed") { S.version = S.version_calspeed; S.rom = S.rom_calspeed; }
	if (play_game == "rush" || play_game == "rock" || play_game == "rush2049" || play_game == "cartfury") { const int g = game_of_key(play_game); S.version = S.game_version(g); S.rom = S.game_rom(g); }
	// --room-play, with --play <game>: a room this program had joined beside another game has been started (GameMenu::
	// room_tick). The host's revision is played for this start, this PC's own setting stays; the rest of it is below.
	const bool room_play = play_named && a.find("--room-play") != std::string::npos;
	if (const std::string v = arg_value(a, "--room-version"); room_play && !v.empty() && game_of_version(v) == game_of_version(S.version))
	{
		std::string &own = S.game_version(game_of_version(v));
		const std::string before = own;
		own = v;
		S.resolve_roms(false);
		S.version = v; S.rom = S.game_rom(game_of_version(v));
		own = before;
		S.resolve_roms(false);
	}
	if (S.nvram.empty()) S.nvram = "cruisn_usa.nv";
	const bool first_start = GetFileAttributesA(ini.c_str()) == INVALID_FILE_ATTRIBUTES;

	// command line overrides (testing and scripting)
	g_hidden = a.find("--hidden") != std::string::npos;   // (as the other games' programs)
	std::string shot = arg_value(a, "--shot");
	int shot_frames = 600, shot_seq = 1, shot_step = 1;
	if (std::string v = arg_value(a, "--shot-frames"); !v.empty()) shot_frames = std::atoi(v.c_str());
	if (std::string v = arg_value(a, "--shot-seq"); !v.empty()) shot_seq = std::max(1, std::atoi(v.c_str()));
	if (std::string v = arg_value(a, "--shot-step"); !v.empty()) shot_step = std::max(1, std::atoi(v.c_str()));   // every n-th frame
	bool autoplay = a.find("--autoplay") != std::string::npos;
	const bool autopilot = a.find("--autopilot") != std::string::npos;   // with --autoplay: steers along the road
	PerfStats perf;
	const bool bench = a.find("--bench") != std::string::npos;
	if (a.find("--perf") != std::string::npos) { perf.on = true; perf.log_path = exe_relative("perf.log"); }
	// --perf also records every frame: perf_spikes.log gets each slow frame with its neighbours and, at the end, the percentiles;
	// --perf-spike <ms> sets the limit (default 1.5 x median), --perf-csv <file> writes all frames, --perf-seconds <n> quits after n s
	FrameProf prof;
	prof.on = perf.on;
	prof.spike_path = exe_relative("perf_spikes.log");
	if (std::string v = arg_value(a, "--perf-spike"); !v.empty()) prof.spike_ms = std::atof(v.c_str());
	if (std::string v = arg_value(a, "--perf-csv"); !v.empty()) prof.csv_path = v;
	if (std::string v = arg_value(a, "--perf-log"); !v.empty()) prof.spike_path = v;
	double perf_seconds = 0;
	if (std::string v = arg_value(a, "--perf-seconds"); !v.empty()) perf_seconds = std::atof(v.c_str());
	if (std::string v = arg_value(a, "--rom"); !v.empty()) S.rom = v;
	if (std::string v = arg_value(a, "--version"); !v.empty()) S.version = v;
	if (!arg_value(a, "--rom").empty() || !arg_value(a, "--version").empty())
	{
		const int selected = game_of_version(S.version);
		if (!arg_value(a, "--rom").empty()) S.game_rom(selected) = S.rom;
		if (!arg_value(a, "--version").empty()) S.game_version(selected) = S.version;
		// (San Francisco Rush 2049: a set named on the command line says which edition it is - sf2049se.zip the Special Edition)
		if (selected == kGame2049 && !arg_value(a, "--rom").empty() && arg_value(a, "--version").empty())
		{
			std::string name = S.rom.substr(S.rom.find_last_of("\\/") + 1);
			for (char &c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
			S.version = S.game_version(selected) = name.rfind("sf2049se", 0) == 0 ? "sf2049se-1.00" : "sf2049-1.04";
		}
	}
	if (std::string v = arg_value(a, "--nvram"); !v.empty()) S.nvram = v;
	// the command line's switches of the settings: once here, and again over a game's own settings (below)
	auto apply_setting_args = [&]() {
		// (tests) --preset original | modern: the launcher's presets, before the switches that follow on the command line
		if (std::string v = arg_value(a, "--preset"); !v.empty()) S.apply_preset(v == "modern" ? Settings::kPresetModern : Settings::kPresetOriginal);
		if (std::string v = arg_value(a, "--backend"); !v.empty())
			S.video.renderer = (v == "vk" || v == "vulkan") ? Renderer::Vulkan : (v == "cpu" ? Renderer::Cpu : Renderer::OpenGL);
		if (std::string v = arg_value(a, "--shadows"); !v.empty())
			S.video.shadows = v == "off" ? ShadowMode::Off : v == "original" ? ShadowMode::Original : ShadowMode::Modern;
		if (std::string v = arg_value(a, "--frame-unlock"); !v.empty()) S.smooth_frames = v != "0";   // experimental, breaks the game's timing
		if (std::string v = arg_value(a, "--native-rate"); !v.empty()) S.native_rate = v != "0";   // (a try, 11 December 2026: MidVUnit::native_rate)
		if (std::string v = arg_value(a, "--draw-distance"); !v.empty()) S.video.draw_distance = std::clamp(std::atoi(v.c_str()), 10, kMaxDrawDistanceSetting);
		if (std::string v = arg_value(a, "--aspect"); !v.empty()) S.video.aspect = v == "16:9" ? AspectMode::Wide169 : v == "21:9" ? AspectMode::Wide219 : AspectMode::Native43;
		if (std::string v = arg_value(a, "--hud"); !v.empty()) S.video.hud = v == "edges" ? HudPlacement::Edges : v == "25" ? HudPlacement::Quarter25 : v == "50" ? HudPlacement::Half50 : v == "75" ? HudPlacement::Quarter75 : HudPlacement::Centre;
		if (a.find("--export-textures") != std::string::npos) S.video.export_textures = true;
		// (the started game's own switch; --replace-textures overrides it)
		{
			const int g = game_of_version(S.version);
			S.video.replace_textures = g == kGameOffroad ? S.video.replace_textures_offroad : g == kGameWorld ? S.video.replace_textures_world : S.video.replace_textures_usa;
		}
		if (std::string v = arg_value(a, "--replace-textures"); !v.empty()) S.video.replace_textures = v != "0";
		if (std::string v = arg_value(a, "--scale"); !v.empty()) S.video.internal_scale = std::clamp(std::atoi(v.c_str()), 1, 8);
		if (std::string v = arg_value(a, "--vsync"); !v.empty()) S.video.vsync = v != "0";
		if (std::string v = arg_value(a, "--filter"); !v.empty()) S.video.texture_filter = v != "0";
		if (std::string v = arg_value(a, "--smooth"); !v.empty()) S.video.smooth_output = v != "0";
		if (a.find("--fullscreen") != std::string::npos) S.video.window_mode = WindowMode::Fullscreen;
		if (a.find("--no-fastboot") != std::string::npos) S.fast_boot = false;
	};
	apply_setting_args();
	const bool world_requested = game_of_version(S.version) != kGameUsa;   // (not Cruis'n USA: its ROM set is not looked for)

	// ---- the launcher executable always opens Home; game executables use the startup toggle or Shift
	bool want_launcher = app_kind == 0 || S.show_launcher;
	if ((app_kind != 0 || play_named) && (a.find("--play") != std::string::npos || !shot.empty() || autoplay)) want_launcher = false;
	if (a.find("--launcher") != std::string::npos || (GetAsyncKeyState(VK_SHIFT) & 0x8000)) want_launcher = true;

	const bool scripted = !shot.empty() || autoplay || a.find("--save-ini") != std::string::npos || a.find("--list-devices") != std::string::npos;
	if (!scripted)
	{
		// The very first start (no configuration yet): create the configuration and the save file next to the program, so that
		// both exist and point there, and ask for the one thing that cannot be shipped: the game's ROM set.
		// (a set lying beside the programs instead of in the ROM folder is found too: then that is the folder)
		if (GetFileAttributesA(exe_relative(S.rom).c_str()) == INVALID_FILE_ATTRIBUTES &&
		    GetFileAttributesA(exe_relative(S.zip_name(game_of_version(S.version))).c_str()) != INVALID_FILE_ATTRIBUTES)
		{
			S.rom_folder = ".";
			S.resolve_roms();
			S.rom = S.game_rom(game_of_version(S.version));
		}
		if (first_start)
		{
#ifndef _WIN32
			// (a Steam Deck: a screen of 1280 x 800 and pads - the whole screen, and the launcher made for a pad. Only for
			// a configuration that does not exist yet)
			if (const char *deck = std::getenv("SteamDeck"); std::getenv("SteamGamepadUI") || (deck && deck[0] == '1'))
			{
				S.big_picture = true;
				S.video.window_mode = WindowMode::Fullscreen;
			}
#endif
			S.save(ini);
		}
		const bool rom_ok = !S.rom.empty() && GetFileAttributesA(exe_relative(S.rom).c_str()) != INVALID_FILE_ATTRIBUTES;
		if (!rom_ok && !want_launcher)
		{
			const int need = game_of_version(S.version);
			const std::string zip = S.zip_name(need);
			const std::string text = std::string(game_title(need)) + " needs the " + zip +
			    " ROM set, and it is not in the ROM folder (" + exe_relative(S.rom_folder) + ").\n\nPut it there, or choose the folder that holds your ROM sets now "
			    "(crusnusa.zip, crusnwld.zip, offroadc.zip, crusnexo.zip, calspeed.zip, sfrush.zip, sfrushrk.zip, sf2049.zip, sf2049se.zip or cartfury.zip). The folder can also be set in the launcher.";
			const int r = MessageBoxA(nullptr, text.c_str(),
			    (std::string(game_title(need)) + " - ROM set needed").c_str(),
			    MB_OKCANCEL | MB_ICONINFORMATION);
			std::string pth = exe_relative(S.rom_folder);
			if (r == IDOK && browse_folder(nullptr, pth, ("Choose the folder with " + zip).c_str()))
			{
				S.rom_folder = pth;
				S.resolve_roms();
				S.rom = S.game_rom(need);
				S.save(ini);
			}
			if (GetFileAttributesA(exe_relative(S.rom).c_str()) == INVALID_FILE_ATTRIBUTES) want_launcher = true;
		}
		// ...and, the first time only, whether a shortcut on the desktop is wanted. Nothing is put there unasked.
		// (Not when RecompLauncher starts it: the launcher has its own shortcuts, and a player in its Big Picture mode
		// may have no mouse to answer with.)
		const char *recomplauncher = std::getenv("RECOMPLAUNCHER");
		// (nor in a Steam Deck's gaming mode, for the same reason: there Steam starts it)
		const bool steam_mode = std::getenv("SteamGamepadUI") || std::getenv("GAMESCOPE_WAYLAND_DISPLAY");
		if (first_start && !steam_mode && !(recomplauncher && std::strcmp(recomplauncher, "1") == 0))
		{
			const char *shortcut_name = app_kind == 10 ? "CART Fury" : app_kind == 9 ? "San Francisco Rush 2049" : app_kind == 8 ? "San Francisco Rush The Rock" : app_kind == 7 ? "San Francisco Rush" : app_kind == 6 ? "California Speed" : app_kind == 5 ? "Cruis'n Exotica" : app_kind == 3 ? "Off Road Challenge" : app_kind == 2 ? "Cruis'n World" : app_kind == 1 ? "Cruis'n USA" : "MidV Recomp Launcher";
			// (a game's shortcut starts its starter, which has the game's name and icon)
			const std::string question = std::string("Would you like a shortcut to ") + shortcut_name + " on your desktop?";
			if (MessageBoxA(nullptr, question.c_str(), shortcut_name, MB_YESNO | MB_ICONQUESTION) == IDYES &&
			    !create_desktop_shortcut(shortcut_name))
				MessageBoxA(nullptr, "The shortcut could not be created.", shortcut_name, MB_OK | MB_ICONWARNING);
		}
	}

	if (a.find("--save-ini") != std::string::npos)      // write the effective configuration and quit (also creates a default file)
		return S.save(ini) ? 0 : 1;

	InputHub hub;
	Controls controls(S, hub);
	if (a.find("--list-devices") != std::string::npos)
	{
		hub.init(nullptr, S.controls.ignore_devices, S.controls.allow_duplicate_devices, S.controls.sdl_gamepads, S.controls.known_pads);
		if (FILE *f = std::fopen("devices.txt", "w"))
		{
			for (int i = 0; i < hub.count(); i++)
			{
				const DeviceInfo &d = hub.info(i);
				std::fprintf(f, "%s | %s | axes:", d.name.c_str(), d.backend == Backend::XInput ? "XInput" : d.backend == Backend::SDL ? "SDL3" : "DirectInput");
				for (auto &ax : d.axes) std::fprintf(f, " %s", ax.c_str());
				std::fprintf(f, " | buttons %d | ffb %d | same hardware %d\n", d.buttons, d.ffb ? 1 : 0, d.siblings);
			}
			std::fprintf(f, "; pads through SDL: %s\n", hub.sdl_status().c_str());
			// the force feedback as a game starts it, without a force (the vanilla mode sends nothing until a game frame)
			{
				const FfbMode mode = S.ffb.mode;
				S.ffb.mode = FfbMode::Vanilla;
				WNDCLASSA wc{};
				wc.lpfnWndProc = DefWindowProcA;
				wc.hInstance = hi;
				wc.lpszClassName = "MidVFfbCheck";
				RegisterClassA(&wc);
				HWND w = CreateWindowA(wc.lpszClassName, "", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, hi, nullptr);
				const std::string st = controls.ffb_start(w);
				controls.ffb_stop();
				DestroyWindow(w);
				S.ffb.mode = mode;
				std::fprintf(f, "; force feedback: %s\n", st.c_str());
			}
			std::fclose(f);
		}
		return 0;
	}
	// (the program started again after a room's game: RoomBack above, launcher.h's g_room_return)
	if (std::string v = arg_value(a, "--room-return"); !v.empty())
	{
		g_room_return.mode = v == "host" ? 1 : 2;
		g_room_return.game = arg_value(a, "--room-game");
		g_room_return.address = arg_value(a, "--room-address");
		g_room_return.id = arg_value(a, "--room-public");
		g_room_return.port = std::atoi(arg_value(a, "--room-port").c_str());
		g_room_return.reason = std::atoi(arg_value(a, "--room-reason").c_str());
	}
	RoomBack room_back;
	struct VoiceEnd { ~VoiceEnd() { voice_chat::stop(); } } voice_end;   // (the microphone is closed however the program ends, and before it starts anew)
	if (!arg_value(a, "--ini").empty()) room_back.ini = " --ini \"" + ini + "\"";
	// (how the program comes back when a room's game ends)
	auto back_to_room = [&]() {
		g_room_from_launcher = true;
		room_back.host = S.network.room_mode == 1;
		room_back.args = std::string("--room-return ") + (room_back.host ? "host" : "join") + " --room-game " +
		                 game_key(game_of_version(S.version)) +
		                 " --room-port " + std::to_string(S.network.room_port);
		if (!S.network.room_public.empty()) room_back.args += " --room-public " + S.network.room_public;
		else if (!room_back.host) room_back.args += " --room-address " + S.network.room_address;
		room_back.args += room_back.ini;
	};
	if (room_play && !want_launcher)
	{
		Settings::Network &n = S.network;
		n.room_mode = 2;
		n.room_players = std::atoi(arg_value(a, "--room-players").c_str());
		n.room_address = arg_value(a, "--room-address");
		n.room_port = std::atoi(arg_value(a, "--room-port").c_str());
		n.room_public = arg_value(a, "--room-public");
		back_to_room();
		if (!n.room_public.empty() && !public_line(hi, S)) { g_room_end_reason = 2; return 0; }
	}
	if (want_launcher)
	{
		const LauncherResult end = launcher_run(S, ini, hub, controls);
		if (end == LauncherResult::Restart)   // (an update: the new program opens the same launcher)
		{
			update::restart("--launcher" + (app.empty() ? "" : " --app " + app) + (arg_value(a, "--ini").empty() ? "" : " --ini \"" + ini + "\""));
			return 0;
		}
		if (end == LauncherResult::Quit) return 0;
		if (S.network.room_mode) back_to_room();
		// Big Picture is a place to come back to: the game it started opens the launcher again when it ends (with a pad
		// alone there is no other way to the next game). The same restart as a room's.
		else if (S.big_picture)
		{
			room_back.args = "--launcher" + room_back.ini;
		}
	}
	// The game's own settings ("Save for this game" in the pause menu) over the common ones, and the command line over both.
	// (Only now: the launcher and the first start's saves above work with the common file alone.)
	S.use_bindings_of(game_of_version(S.version));   // (the Rush games' bindings or the others': settings.h, "Two sets")
	if (S.load_game(Settings::game_ini_path(ini, game_of_version(S.version)))) apply_setting_args();
	// Cruis'n Exotica is another board (Zeus 2): its own program from here on
	if (game_of_version(S.version) == kGameExotica) { S.ffb.game = kGameExotica; return exotica_run(hi, a, S, ini, hub, controls); }
	// California Speed is another board too (Seattle), and San Francisco Rush and The Rock its relative (Flagstaff), San Francisco
	// Rush 2049 and CART Fury later ones (Vegas): their own program (main_seattle_win.cpp)
	if (const int g = game_of_version(S.version); g == kGameCalspeed || g == kGameRush || g == kGameRock || g == kGame2049 || g == kGameFury) { S.ffb.game = g; return seattle_run(g, hi, a, S, ini, hub, controls); }
	const bool world = S.version.rfind("world-", 0) == 0;
	const bool offroad = game_of_version(S.version) == kGameOffroad;
	S.dsw = offroad ? S.dsw_offroad : world ? S.dsw_world : S.dsw_usa;
	S.ffb.game = game_of_version(S.version);
	S.rubberband = offroad ? S.rubberband_offroad : world ? S.rubberband_world : S.rubberband_usa;
	if (arg_value(a, "--nvram").empty()) S.nvram = default_nvram_for_version(S.version);
	const char *const game_name = offroad ? "Off Road Challenge" : world ? "Cruis'n World" : "Cruis'n USA";
	const bool game_steady_cadence = !world && !offroad && S.steady_cadence; // USA timing hooks use USA-specific RAM addresses.
	auto runtime_video = [&]() {
		VideoSettings v = S.video;
		return v;
	};

	MidVUnit m;
	std::string err;
	if (!m.load_roms(exe_relative(S.rom), S.version, err))
	{
		MessageBoxA(nullptr, ("ROM load failed:\n" + err + "\n\nSet the ROM path in the launcher (Home > ROM zip).").c_str(), game_name, MB_ICONERROR);
		return 1;
	}
	m.rom_patches.draw_distance_pct = S.video.draw_distance;
	if (arg_value(a, "--native") == "0") { m.native_routines = false; m.reset(); }   // (the program's own routines instead of the hand-written ones, c3x_native.ipp)
	m.rom_patches.rubberband_pct = S.rubberband;
	m.rom_patches.smooth_frames = S.smooth_frames;
	m.rom_patches.cruise_leg_rate = game_steady_cadence && arg_value(a, "--steady") != "0";   // (steady_cadence = false: the machine as it is)
	m.cpu_overclock = S.smooth_frames ? 2 : 1;   // a frame per vblank needs the frame's work done within one vblank
	m.dcs_thread = S.dsp_thread;
	// Both processors' programs run recompiled: from the module of this version (tools/recomp), and from nothing else -
	// this program neither translates code while it runs nor interprets it (11 December 2026; see where the module is
	// loaded). The translator and the interpreters are the headless tool's: the recompiler's means and the tests'
	// reference. (jit_enabled is the cores' block run loop, which the recompiled blocks run in.)
	m.cpu_debug().jit_enabled = true;
	m.blit_ns_per_pixel = world ? double(S.world_draw_ns) : 0.0;
	m.rom_patches.world_garage_timeout = S.world_draw_ns == 0;   // (with the board's drawing time the original counter is right)
	// The schedule: Cruis'n USA 4.4 / 4.5 (whose program the original source names) and Cruis'n World run on the native
	// schedule (no time slices: from vblank to the game's next wait, MidVUnit::run_to_hold); the other USA revisions on the
	// steady cadence; steady_cadence = false is the machine as it is, with its slowdowns.
	// (Not together with the pictures in between: those need the game's own two refreshes a picture.)
	const bool interpolate_arg = arg_value(a, "--interpolate").empty() ? S.video.interpolate : arg_value(a, "--interpolate") != "0";
	const bool usa_native_rate = S.native_rate && !interpolate_arg && !world && !offroad && S.network.mode == 0 && m.usa_label("MWAIT0");
	const int game_schedule = usa_native_rate ? 3 : !S.steady_cadence ? 0 : offroad ? (m.native_schedule_ready() ? 3 : 0) : world || m.usa_label("MWAIT0") ? 3 : 1;
	m.steady_cadence = game_schedule;
	// A game frame per refresh in a race (settings.h): Cruis'n USA 4.5 on the native schedule, and not with linked
	// cabinets (they exchange their cars once a frame).
	m.native_rate = usa_native_rate;
	// The link to other cabinets (machine/vunit_comm.h): this game hosts a room or joins one, and its DIP switches say
	// that it is linked and which cabinet it is. --link host|join, --link-address, --link-port, --link-cabinet,
	// --link-cabinets, --link-framesync 1, --link-smooth 0 for testing.
	{
		Settings::Network &n = S.network;
		n.enter_room();   // (from the launcher's waiting room)
		if (std::string v = arg_value(a, "--link"); !v.empty()) n.mode = v == "host" ? 1 : v == "join" ? 2 : 0;
		if (std::string v = arg_value(a, "--link-address"); !v.empty()) n.address = v;
		if (std::string v = arg_value(a, "--link-port"); !v.empty()) n.port = std::atoi(v.c_str());
		if (std::string v = arg_value(a, "--link-cabinet"); !v.empty()) n.cabinet = std::clamp(std::atoi(v.c_str()), 2, 4);
		if (std::string v = arg_value(a, "--link-cabinets"); !v.empty()) n.cabinets = std::clamp(std::atoi(v.c_str()), 2, 4);
		if (std::string v = arg_value(a, "--link-framesync"); !v.empty()) n.framesync = v != "0";
		if (std::string v = arg_value(a, "--link-smooth"); !v.empty()) n.smooth = v != "0";
		if (std::string v = arg_value(a, "--link-room"); !v.empty()) { n.room_mode = n.mode; n.room_players = std::atoi(v.c_str()); }   // (testing: as started from an online room of that many players)
		if (n.mode)
		{
			std::string err;
			m.link.framesync = n.framesync && !offroad;
			m.link.smooth = n.smooth;
			m.link.room_cabinets = world || offroad ? n.cabinets : 2;
			m.link.one_choice = n.room_mode == 1 && n.fair_pick;
			m.link.voice = n.room_mode != 0;
			m.link.game_version = S.version;
			m.link.player_name = n.name;
			if (n.mode == 2 && (n.address.empty() || n.address == "auto"))
			{
				// A further cabinet of a local link: the first cabinet is looked for in the network, for this game, for up
				// to twenty seconds (it may still be starting). Without one this game runs by itself.
				const char *const game_id = offroad ? "offroad" : world ? "world" : "usa";
				std::string found;
				const DWORD until = GetTickCount() + 20000;
				while (found.empty() && GetTickCount() < until && !g_quit)
				{
					for (const room::Found &r : room::lan_find(n.port, 700)) if (r.game == game_id && found.empty()) found = r.address;
					MSG msg;
					while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
				}
				if (found.empty())
				{
					if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s link: no first cabinet found in the network - this game runs by itself\n", S.version.c_str()); std::fclose(f); }
					room::log("local network: no master's game of %s answered on UDP port %d within 20 seconds - this game runs by itself", game_id, n.port);
					n.mode = 0;
				}
				else { n.address = found; room::log("local network: the master's game of %s is at %s", game_id, found.c_str()); }
			}
			if (n.mode == 0) {}
			else			if (m.link.start(n.mode == 1, n.address, n.port, err))
			{
				// A guest gets its cabinet number and the room's size from the host, before the game starts (the games read
				// their DIP switches at the start): waited for here for up to fifteen seconds, the window answering
				// meanwhile. Without the host's word - the room not open yet - the numbers of the settings are used.
				int cabinet = n.mode == 1 ? 1 : n.cabinet, cabinets = world || offroad ? n.cabinets : 2;
				if (n.mode == 2)
				{
					const DWORD until = GetTickCount() + 15000;
					while (!m.link.assigned_cabinet() && GetTickCount() < until && !g_quit)
					{
						m.link.poll();
						MSG msg;
						while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
						Sleep(30);
					}
					// (a room of the launcher: the host gives the number. A cabinet of a local network keeps the number set
					// for it - the cabinets stand where they stand - and takes only the room's size from the master.)
					if (m.link.assigned_cabinet())
					{
						if (n.room_mode) cabinet = m.link.assigned_cabinet();
						cabinets = world || offroad ? m.link.assigned_cabinets() : 2;
					}
					else room::log("link: the host's game at %s:%d has not answered within 15 seconds - this game starts anyway and keeps trying", n.address.c_str(), n.port);
				}
				room::log("link: %s starts as cabinet %d of %d (%s); settings: steady_cadence %d, display_sync %d, vsync %d, draw distance %d, rubber band %d",
				          S.version.c_str(), cabinet, cabinets, cabinet == 1 ? "master" : "slave", int(S.steady_cadence), int(S.video.display_sync), int(S.video.vsync), int(S.video.draw_distance), int(S.rubberband));
				S.dsw = m.link_dsw(S.dsw, cabinet, cabinets);
				m.link.reset();
				if (n.mode == 1)
				{
					// The room is made known: to the question that looks on the local network, to the router (the port
					// opened: UPnP), and to the lobby if one is set. The router and the lobby take seconds, so that runs
					// beside the game; the result goes to recomp.log.
					room::Found me;
					me.game = offroad ? "offroad" : world ? "world" : "usa";
					me.port = n.port; me.cabinets = world || offroad ? n.cabinets : 2; me.players = 1; me.name = n.name;
					const bool locked = !reach::code_of(n.room_public).empty();   // (a private room: found by nobody)
					m.link.lan_question = room::kLanQuestion;
					m.link.lan_reply = locked ? std::string() : room::lan_answer(me.game, me.port, me.cabinets, me.players, me.name);
					// (the router's port only for a room players elsewhere join: a local network's master is not opened to the internet)
					const bool upnp = n.upnp && n.room_public.empty() && (n.room_mode != 0 || !arg_value(a, "--link").empty());
					room_announce_start(me, upnp, locked ? "" : n.lobby, exe_relative("recomp.log"), S.version);
				}
			}
			else MessageBoxA(nullptr, ("Linked play is off: " + err + ".").c_str(), game_name, MB_ICONWARNING);
		}
	}
	int steady_forced = -1;   // --steady n: kept while the menu applies the settings
	if (std::string v = arg_value(a, "--steady"); !v.empty()) m.steady_cadence = steady_forced = std::clamp(std::atoi(v.c_str()), 0, 3);   // (3: the native schedule, see MidVUnit::run_to_hold)
	if (std::string v = arg_value(a, "--dcs-thread"); !v.empty()) m.dcs_thread = std::atoi(v.c_str());   // -1 auto, 0 off, 1 on
	m.rom_patches.wide_margin = S.video.renderer == Renderer::Cpu ? 0 : wide_margin_for(runtime_video());
	m.rom_patches.no_lod = S.video.no_lod;
	m.car_depth = S.video.car_depth || a.find("--car-depth") != std::string::npos;
	m.subpixel = S.video.subpixel && S.video.renderer != Renderer::Cpu && arg_value(a, "--subpixel") != "0";
	m.scene_depth = S.video.scene_depth && S.video.renderer != Renderer::Cpu && arg_value(a, "--scene-depth") != "0";
	m.smooth_camera = S.video.smooth_camera && arg_value(a, "--smooth-camera") != "0";
	m.perspective = S.video.perspective && arg_value(a, "--perspective") != "0";
	// pictures in between (vunit_interp.cpp); --interpolate 0 | 1, and for tests --interp-t <0..1>: where between the two pictures
	if (std::string v = arg_value(a, "--interpolate"); !v.empty()) S.video.interpolate = v != "0";
	if (std::string v = arg_value(a, "--interp-t"); !v.empty()) m.interp_test_t = float(std::atof(v.c_str()));
	if (std::string v = arg_value(a, "--interp-log"); !v.empty()) m.interp_log_from = std::strtoull(v.c_str(), nullptr, 10);
	if (arg_value(a, "--interp-new") == "1") m.interp_log_new = true;
	if (arg_value(a, "--interp-order") == "1") m.interp_log_order = true;
	if (arg_value(a, "--subpixel-log") == "1") m.subpixel_log = true;
	if (arg_value(a, "--interp-fill") == "0") m.interp_fill = false;
	if (arg_value(a, "--interp3d") == "0") m.interp3d = false;
	if (arg_value(a, "--interp3d-log") == "1") m.interp3d_log = true;
	if (arg_value(a, "--tween") == "0") m.tween = false;
	if (arg_value(a, "--tween-thread") == "0") m.tween_thread = false;
	if (arg_value(a, "--tween-log") == "1") m.tween_log = true;
	if (std::string v = arg_value(a, "--tween-test"); !v.empty()) m.tween_test = std::atoi(v.c_str());
	m.distance_fade = S.video.distance_fade && arg_value(a, "--distance-fade") != "0";
	m.rom_patches.depth_points = m.perspective || m.distance_fade;
	// The fade must not cost any of the draw distance: with a distance above the original the game is made to draw 12 %
	// beyond the setting, and that extra part is where things fade in. At the original distance the game stays as it is.
	// At the largest setting (600 %) the extra part is what is left up to the patches' limit (650 %, rom_patches.h).
	m.distance_fade_band = 0.0f;
	if (m.distance_fade && S.video.draw_distance > 100)
	{
		const int drawn = faded_draw_distance(S.video.draw_distance);
		m.rom_patches.draw_distance_pct = drawn;
		m.distance_fade_band = 1.0f - float(S.video.draw_distance) / float(drawn);
	}
	if (std::string v = arg_value(a, "--look"); !v.empty()) S.video.look = std::atoi(v.c_str()) == 2 ? 2 : 0;
	if (std::string v = arg_value(a, "--supersampling"); !v.empty()) S.video.supersampling = std::clamp(std::atoi(v.c_str()), 1, 2);
	m.clean_cutouts = S.video.clean_cutouts && a.find("--no-clean-cutouts") == std::string::npos;
	m.texture_mipmaps = S.video.texture_mipmaps;
	if (const char *wl = std::getenv("WIDELOG")) m.wide_log_from = std::strtoull(wl, nullptr, 10);   // (testing: a line per picture from that frame on, see MidVUnit::wide_log_from)
	if (a.find("--no-lod") != std::string::npos) m.rom_patches.no_lod = true;
	m.set_wide_margin(m.rom_patches.wide_margin);
	m.wide_live = S.video.renderer != Renderer::Cpu;   // (the margin can change in the pause menu: MidVUnit::set_live_wide_margin)
	m.set_hud_spread(S.video.hud == HudPlacement::Edges ? 1.0f : S.video.hud == HudPlacement::Quarter25 ? 0.25f : S.video.hud == HudPlacement::Half50 ? 0.5f : S.video.hud == HudPlacement::Quarter75 ? 0.75f : 0.0f);
	m.reset();
	{
		// The save of this version is brought up to date (calibration, the launcher's adjustments). A save named on the command
		// line is only created when it does not exist yet. A save that cannot be written or read is no reason not to play:
		// the game then runs on the factory values, as it always did.
		const std::string nvp = exe_relative(S.nvram);
		if (arg_value(a, "--nvram").empty() || GetFileAttributesA(nvp.c_str()) == INVALID_FILE_ATTRIBUTES)
			prepare_version_nvram(S, S.version, nvp);
		if (!m.load_nvram(nvp)) m.load_default_nvram();
	}
	m.inputs.dsw = S.dsw;

	timeBeginPeriod(1);
	WNDCLASSA wc{};
	wc.lpfnWndProc = wnd_proc;
	wc.hInstance = hi;
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1 + g_app_kind));   // (assets/cruisn_launcher.rc: the game a starter asked for)
	if (!wc.hIcon) wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
	wc.lpszClassName = "CruisnPC";
	RegisterClassA(&wc);
	g_bindings = &S.controls;
	const char *game_title = offroad ? "Off Road Challenge (PC)" : world ? "Cruis'n World (PC)" : "Cruis'n USA (PC)";
	HWND hwnd = CreateWindowA("CruisnPC", game_title, WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, hi, nullptr);
	apply_window_mode(hwnd, S.video, S.video.window_mode);
	if (!g_hidden) ShowWindow(hwnd, SW_SHOW);

	// --perf: slow graphics calls (--call-ms <limit>, default 2) and the stack of the frame loop when a frame stalls
	// (--stall-ms <limit>, default 28, 0 = off) go to perf_calls.log / --call-log <file>. The watcher thread is started before
	// the video backend exists: a thread that appears while the driver is already presenting is itself an event (PERFORMANCE.md).
	std::string call_log = arg_value(a, "--call-log");
	if (call_log.empty()) call_log = exe_relative("perf_calls.log");
	if (prof.on)
	{
		const std::string sm = arg_value(a, "--stall-ms");
		if (sm != "0") stallwatch::start(call_log, sm.empty() ? 28.0 : std::atof(sm.c_str()));
		if (!prof.csv_path.empty()) vblank_clock::start();   // the display's vblanks, written next to the csv (<csv>.vblank)
	}

	// ---- video backend
	std::unique_ptr<IVideoBackend> video;
	CpuPresenter cpu;
	VideoOptions vopt = make_video_options(runtime_video());
	std::string backend_note;
	if (S.video.renderer != Renderer::Cpu)
	{
		std::string e;
		if (S.video.renderer == Renderer::Vulkan)
		{
			auto be = create_vk_backend();
			if (be && be->init(hwnd, vopt, e)) video = std::move(be);
			else backend_note = "Vulkan unavailable (" + e + ") - using OpenGL";
		}
		if (!video)
		{
			// a window that failed Vulkan setup cannot take an OpenGL pixel format reliably: start over with a fresh one
			if (S.video.renderer == Renderer::Vulkan)
			{
				DestroyWindow(hwnd);
				hwnd = CreateWindowA("CruisnPC", game_title, WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, hi, nullptr);
				apply_window_mode(hwnd, S.video, S.video.window_mode);
			}
			auto be = create_gl_backend();
			if (!be || !be->init(hwnd, vopt, e))
			{
				MessageBoxA(hwnd, ("Video backend failed:\n" + e).c_str(), game_name, MB_ICONERROR);
				return 1;
			}
			video = std::move(be);
		}
		RECT cr; GetClientRect(hwnd, &cr);
		video->resize(cr.right, cr.bottom);
		g_view_h = int(cr.bottom);
		if (const int sc = render_scale(runtime_video(), vopt.wide_margin); sc != vopt.scale) { vopt.scale = sc; video->set_options(vopt); }
		{
			TexRepl::Config tc;
			tc.dump = S.video.export_textures;
			tc.variants = S.video.export_variants;
			tc.replace = S.video.replace_textures;
			tc.budget_mb = S.video.texture_pack_mb;
			// (a folder per game: the two games' pictures.txt would otherwise list each other's places in the strip)
			const std::string tdir = m.is_offroad() ? "textures/offroad/" : m.is_world() ? "textures/world/" : "textures/usa/";
			tc.dump_dir = exe_relative(tdir + "dump");
			tc.repl_dir = exe_relative(tdir + "replace");
			m.texrepl.configure(tc);
			m.texrepl.m_log_misses = a.find("--repl-miss") != std::string::npos;   // (diagnostic: stderr)
			std::string tlog;
			m.texrepl.load(tlog);
			if (!tlog.empty()) OutputDebugStringA(("textures: " + tlog).c_str());
		}
		m.attach_video_backend(video.get());
		m.interpolate = vopt.interpolate;
		m.set_shadow_mode(int(S.video.shadows));
	}
	else
	{
		cpu.hwnd = hwnd;
		cpu.opt = vopt;
	}
	// The bezel of this game (video/bezel.h, VideoSettings::bezel_*): shown where the window is wider than the picture, when its
	// screen has the picture's shape (the aspect setting); the menu over the game can choose another one.
	std::string bezel_shown = "-";
	auto load_bezel = [&]() {
		const std::string &file = m.is_offroad() ? S.video.bezel_offroad : m.is_world() ? S.video.bezel_world : S.video.bezel_usa;
		if (file == bezel_shown) return;
		bezel_shown = file;
		Bezel b;
		std::string why;
		const bool ok = !file.empty() && vopt.keep_aspect && bezel_load(bezel_path(file), b, &why);
		if (ok && !bezel_fits(b.screen_aspect(), vopt.aspect)) why = "its screen is " + bezel_shape(b.screen_aspect()) + ", the picture " + bezel_shape(vopt.aspect);
		const bool show = ok && why.empty();
		if (!file.empty() && !show)
			if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s bezel %s not shown: %s\n", S.version.c_str(), file.c_str(), why.empty() ? "the picture fills the window (stretch)" : why.c_str()); std::fclose(f); }
		if (video) video->set_bezel(show ? &b : nullptr); else cpu.set_bezel(show ? &b : nullptr);
	};
	load_bezel();

	// ---- input, force feedback, outputs, audio
	hub.shutdown();
	hub.init(hwnd, S.controls.ignore_devices, S.controls.allow_duplicate_devices, S.controls.sdl_gamepads, S.controls.known_pads);
	controls.ffb_start(hwnd);
	game_log::start(S.version, S, video ? video->name() : "CPU", g_hidden || autoplay || !shot.empty());
	if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s force feedback: %s\n", S.version.c_str(), controls.ffb_status().c_str()); std::fclose(f); }
	Outputs outputs;
	if (S.outputs.mode != OutputMode::Off) outputs.start(S.outputs);

	// Display sync: one game frame per sync_k display refreshes instead of the machine's own 57.9 Hz clock. sync_speed is the
	// resulting game speed (1.036 at 59.94 Hz); the sound is played at the same factor.
	// (testing: --fake-refresh <hz> behaves as if the display ran at that rate: VSync off, and every present is followed by a
	// wait for the next "vblank" of a clock at that rate. For checking the pacing logic at rates this display does not have.)
	const double fake_hz = arg_value(a, "--fake-refresh").empty() ? 0.0 : std::atof(arg_value(a, "--fake-refresh").c_str());
	if (fake_hz > 0) S.video.vsync = false;
	// (testing: --fake-swap <hz>: the buffer swap returns at that rate whatever rate Windows reports for the display - a
	// display that runs faster than it says, a driver that does not wait as asked. The pacing has to notice.)
	const double fake_swap = arg_value(a, "--fake-swap").empty() ? 0.0 : std::atof(arg_value(a, "--fake-swap").c_str());
	if (fake_swap > 0) S.video.vsync = false;
	double sync_speed = 1.0, display_hz = 60.0;
	int sync_k = 0;   // 0 = off (the machine's own clock)
	if (video && S.video.display_sync && !bench)
	{
		MONITORINFOEXW mi{}; mi.cbSize = sizeof(mi);
		DEVMODEW dm{}; dm.dmSize = sizeof(dm);
		if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
		{
			double hz = double(dm.dmDisplayFrequency);
			if (dm.dmDisplayFrequency % 60 == 59) hz = (hz + 1.0) * 1000.0 / 1001.0;   // 59 / 119 = the NTSC rates 59.94 / 119.88
			if (fake_hz > 0) hz = fake_hz;
			display_hz = hz;
			const int k = std::max(1, int(hz / m.refresh_hz() + 0.5));
			const double speed = hz / k / m.refresh_hz();
			if (speed > 0.94 && speed < 1.06) { sync_k = k; sync_speed = speed; }
		}
	}

	// The session's pace, written to recomp.log when the game ends: game frames, pictures and sound against the clock.
	uint64_t pace_frames = 0, pace_presents = 0, pace_samples = 0;
	double pace_t0 = 0, pace_t1 = 0, pace_rate = 0;
	AudioOut audio;
	bool audio_ok = S.audio.enabled && audio.start();
	audio.set_volume(float(S.audio.volume) / 100.0f);
	audio.set_latency_ms(S.audio.latency_ms);
	auto hook_audio = [&](bool on) {
		if (on && audio_ok)
		{
			m.on_audio = [&audio, &sync_speed, &pace_samples, &pace_rate](const int16_t *b, int n, double rate) { pace_samples += uint64_t(n); pace_rate = rate; audio.push(b, n, rate * sync_speed); };
			m.on_audio_enable = [&audio](bool e) { if (!e) audio.clear(); };
		}
		else { m.on_audio = nullptr; m.on_audio_enable = nullptr; }
	};

	LARGE_INTEGER qf;
	QueryPerformanceFrequency(&qf);
	auto now_sec = [&]() { LARGE_INTEGER n; QueryPerformanceCounter(&n); return double(n.QuadPart) / double(qf.QuadPart); };
	// the frame on display, as a PNG (--shot, and the F12 key)
	auto save_picture = [&](const std::string &path) {
		std::vector<uint32_t> px; int pw = 0, ph = 0;
		bool ok = video ? video->read_display(px, pw, ph) : false;
		int sc = video ? vopt.scale : 1, w = (m.screen_w() + 2 * (video ? vopt.wide_margin : 0)) * sc, h = m.screen_h() * sc;
		if (!video) { pw = MidVUnit::FRAME_STRIDE; px.assign(m.frame_rgba(), m.frame_rgba() + size_t(MidVUnit::FRAME_STRIDE) * 512); ok = true; }
		if (!ok) return false;
		std::vector<uint8_t> rgb(size_t(w) * h * 3);
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
			{
				uint32_t c = px[size_t(y) * pw + x];
				uint8_t *d = &rgb[(size_t(y) * w + x) * 3];
				if (video) { d[0] = uint8_t(c); d[1] = uint8_t(c >> 8); d[2] = uint8_t(c >> 16); }
				else { d[0] = uint8_t(c >> 16); d[1] = uint8_t(c >> 8); d[2] = uint8_t(c); }
			}
		size_t len = 0;
		void *png = tdefl_write_image_to_png_file_in_memory(rgb.data(), w, h, 3, &len);
		if (!png) return false;
		bool written = false;
		if (FILE *fp = std::fopen(path.c_str(), "wb")) { written = std::fwrite(png, 1, len, fp) == len; std::fclose(fp); }
		mz_free(png);
		return written;
	};
	auto present = [&]() {
		RECT cr; GetClientRect(hwnd, &cr);
		if (video) m.present_gpu(); else cpu.present(m, cr.right, cr.bottom);
	};

	// The first thread that starts in the process after the OpenGL driver has begun to present makes the driver's next buffer
	// swap wait for 50 to 100 ms, once (measured: NVIDIA; the driver's own thread sits in a wait for a GPU synchronisation
	// object, D3DKMTWaitForSynchronizationObjectFromCpu). Left alone, that thread is one of Windows' thread pool workers about
	// 30 s after the start, in the middle of the first race. So it is given one here, on the first picture, before anything
	// moves. What counts is that a thread is *created* (a work item for the thread pool, whose threads exist already, does
	// nothing: 8 of 8 runs still stalled), not how long it lives or how many there are.
	// The warm-up checks itself: the driver's reaction shows as a present that takes much longer than two refreshes right
	// after the thread has started. Threads are started, one per three presents, until two of them in a row have caused no
	// such present: then a new thread no longer disturbs the driver. (The first version started one thread and hoped: the
	// reaction came later in 1 of 63 runs.)
	// --no-warmup leaves it out (to measure the stall). Experiments: --warmup-kind 1 a thread that ends at once / 2 a thread
	// pool work item / 3 three threads / 9 presents only; --warmup-log <file>: the presents' times.
	const bool driver_warmup_on = a.find("--no-warmup") == std::string::npos;
	const int warm_kind = arg_value(a, "--warmup-kind").empty() ? 0 : std::atoi(arg_value(a, "--warmup-kind").c_str());
	const std::string warm_log = arg_value(a, "--warmup-log");
	auto driver_warmup = [&]() {
		if (!video || !driver_warmup_on) return;
		std::string log;
		auto timed_present = [&]() {
			const double t0 = perf_now_ms();
			present();
			const double ms = perf_now_ms() - t0;
			char b[32]; std::snprintf(b, sizeof(b), " %.1f", ms); log += b;
			return ms;
		};
		if (warm_kind == 0)
		{
			const double limit = std::max(25.0, 2600.0 / std::max(30.0, display_hz));   // "much longer than two refreshes"
			for (int i = 0; i < 4; i++) timed_present();                                // (the first presents have a long one of their own)
			int clean = 0;
			for (int attempt = 0; attempt < 6 && clean < 2; attempt++)
			{
				HANDLE done = CreateEventA(nullptr, TRUE, FALSE, nullptr);
				std::thread th([done] { WaitForSingleObject(done, INFINITE); });
				double worst = 0;
				for (int i = 0; i < 3; i++) worst = std::max(worst, timed_present());
				SetEvent(done);
				th.join();
				CloseHandle(done);
				clean = worst < limit ? clean + 1 : 0;
				log += worst < limit ? " | clean" : " | reaction";
			}
		}
		else
		{
			HANDLE done = CreateEventA(nullptr, TRUE, FALSE, nullptr), started = CreateEventA(nullptr, TRUE, FALSE, nullptr);
			std::vector<std::thread> th;
			if (warm_kind == 1) { std::thread([] {}).join(); }
			else if (warm_kind == 2) { TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void *e) { SetEvent(HANDLE(e)); }, started, nullptr); WaitForSingleObject(started, 1000); }
			else if (warm_kind == 3) for (int k = 0; k < 3; k++) th.emplace_back([done] { WaitForSingleObject(done, INFINITE); });
			for (int i = 0; i < 6; i++) timed_present();
			SetEvent(done);
			for (std::thread &t : th) t.join();
			CloseHandle(done); CloseHandle(started);
		}
		if (!warm_log.empty())
			if (FILE *f = std::fopen(warm_log.c_str(), "ab")) { std::fprintf(f, "warm-up kind %d:%s\n", warm_kind, log.c_str()); std::fclose(f); }
	};

	MSG msg;
	// ---- The arcade board's power-up tests (ROM checksums, RAM, sound board, then the result screens with their fixed waits)
	// are part of the game program and take about 1300 frames. They are run unthrottled, silent and unseen behind a loading
	// picture (about two seconds), until the attract mode draws its first picture. (Also after "return to attract" in the
	// pause menu, which resets the machine.)
	auto boot_to_attract = [&]() {
		if (!S.fast_boot) return;
		Splash splash;
		if (shot.empty()) splash.show(hwnd, "LOADING ...", world, offroad);
		hook_audio(false);
		m.gpu_hidden = true;   // (no picture per frame: the GPU is not fed what nobody sees)
		const double boot_t0 = perf_now_ms();
		int f = 0;
		for (; f < 6000 && !g_quit; f++)
		{
			m.inputs = MachineInputs{};
			m.inputs.dsw = S.dsw;
			m.run_frame();
			if ((world || f > 400) && m.quads_last_frame > 50) break;
			if (f % 45 == 0)
				while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
		}
		prof.boot_frames = f + 1; prof.boot_ms = perf_now_ms() - boot_t0;
		m.gpu_show();
		audio.clear();
		if (video) video->set_pillarbox(!m.world_shown());
		present();          // the game's first picture is in the window before the loading picture goes
		splash.hide();
		if (!g_hidden) SetForegroundWindow(hwnd);
	};
	// The game's recompiled program (tools/recomp, recomp_build.cpp): the module that comes with the program is loaded.
	// Where there is none and the compiler is beside the program, one is made from the ROMs behind the loading picture
	// and kept. Without either the game does not start: this program has no other way to run the games' code (until
	// 11 December 2026 it then translated it while it ran). recomp.log beside the program says which of these happened.
	{
		Splash splash;
		RecompBuildStep step;
		step.say = [&](const std::string &t) {
			if (!shot.empty()) return;
			if (!splash.shown()) splash.show(hwnd, t.c_str(), world, offroad); else splash.set_caption(t.c_str());
		};
		step.idle = [&]() {
			MSG mm;
			while (PeekMessage(&mm, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&mm); DispatchMessage(&mm); }
			return !g_quit;
		};
		std::string dir = exe_dir(), rlog;
		if (!dir.empty() && (dir.back() == '\\' || dir.back() == '/')) dir.pop_back();
		bool made = recomp_ensure(dir, exe_relative(S.rom), S.version, game_schedule, step, rlog);
		// The program is static and strict: no code is made while the game runs, and none is interpreted. The module is
		// checked against the program in memory when the game has loaded it (recomp.log), and an address it has no code
		// for ends the game with a message (recomp_stopped, below). The switches that translated ("--translator 1") or
		// interpreted ("--interpret-missing 1") such code are gone since 11 December 2026: the headless tool has both.
		m.cpu_debug().jit_static = m.cpu_debug().jit_strict = true;
		if (m.dcs()) m.dcs()->cpu_debug().jit_static = m.dcs()->cpu_debug().jit_strict = true;
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s %s: %s\n", S.version.c_str(), made ? "recompiled, static" : "not started, no recompiled program", rlog.c_str()); std::fclose(f); }
		if (!made)
		{
			splash.hide();
			if (!g_quit && shot.empty() && !autoplay)
				MessageBoxA(hwnd, ("The recompiled program of this version is missing or does not belong to this program:\n\n" + rlog +
				                   "\n\nThe folder \"modules\" comes with the package and has to stay beside the programs. Unpack the package again.").c_str(), game_name, MB_ICONERROR);
			return 1;
		}
	}
	if (g_quit) return 0;
	// (an online room's start, room_start_tick: the loading picture stays until the selection of track and car stands)
	Splash room_splash;
	if (S.network.room_mode && S.network.auto_start && m.link.active() && shot.empty())
	{
		room_splash.show(hwnd, "GAME STARTING - GET READY", world, offroad);
	}
	boot_to_attract();
	hook_audio(true);
	std::fill(std::begin(g_pressed), std::end(g_pressed), false);

	// wait until `until` (seconds on the now_sec clock): sleep while more than 2 ms remain, then spin (Sleep alone is only
	// accurate to a millisecond or two, which shows as uneven frame times)
	timeBeginPeriod(1);
	cpu_cores::before_background_work();
	auto wait_until = [&](double until) {
		for (;;)
		{
			const double left = until - now_sec();
			if (left <= 0) break;
			if (left > 0.002) Sleep(DWORD((left - 0.0015) * 1000.0)); else YieldProcessor();
		}
	};
	if (sync_k && fake_hz <= 0 && fake_swap <= 0) { S.video.vsync = true; vopt = make_video_options(runtime_video()); if (video) video->set_options(vopt); }
	int sync_fast = 0, sync_passes = 0;
	double sync_emu_t = 0;     // when the last emulated frame of the display sync was started
	double sync_last = 0, sync_done = 0;
	bool sync_clock = false;   // display sync paced by the clock because the swap does not wait

	if (video) video->set_profiling(prof.on);
	driver_warmup();
	if (prof.on && video)
	{
		const std::string cm = arg_value(a, "--call-ms");
		g_calltrace.open(call_log, cm.empty() ? 2.0 : std::atof(cm.c_str()), video->name());   // (its own handle on the file; both append whole lines)
		if (std::string v = arg_value(a, "--gl-debug"); !v.empty()) video->set_debug(std::atoi(v.c_str()));   // see IVideoBackend::set_debug
	}
	double prof_last = 0;
	uint64_t prof_flips = m.page_flips, prof_late = m.catchup_fails;
	uint32_t prof_n = 0;
	double t_start = now_sec();
	double next_frame = 0;
	double fps_t = 0; int fps_n = 0; int shot_count = 0;
	bool fullscreen_now = S.video.window_mode == WindowMode::Fullscreen;
	// the options menu inside the game (OpenGL): the launcher's pages over the picture
	GameMenu menu;
	// (testing: --window-shot <file.png> --window-shot-at <frame>[,<frame>...] - the window as it is shown, with what is drawn
	// over the game's picture (the move lists, the menu), read from the OpenGL back buffer right before the swap; one file
	// per frame, _0, _1, ...)
	static const std::string wshot = arg_value(a, "--window-shot");
	static std::vector<uint64_t> wshot_at = [&] {
		std::vector<uint64_t> v; const std::string s = arg_value(a, "--window-shot-at");
		for (size_t p = 0; p < s.size();) { v.push_back(std::strtoull(s.c_str() + p, nullptr, 10)); p = s.find(',', p); if (p == std::string::npos) break; p++; }
		return v; }();
	static int wshot_pending = -1, wshot_n = 0;
	static bool wshot_quit = false;
	if (video && shot.empty() && video->set_overlay([&menu] {
		    menu.render();
		    if (wshot_pending < 0) return;
		    GLint vpv[4] = {}; glGetIntegerv(GL_VIEWPORT, vpv);
		    const int w = vpv[2], h = vpv[3];
		    std::vector<uint8_t> px(size_t(w) * h * 4), flip(px.size());
		    glPixelStorei(GL_PACK_ALIGNMENT, 4);
		    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
		    for (int y = 0; y < h; y++) std::memcpy(&flip[size_t(y) * w * 4], &px[size_t(h - 1 - y) * w * 4], size_t(w) * 4);
		    for (size_t i = 3; i < flip.size(); i += 4) flip[i] = 255;
		    const std::string f = wshot.substr(0, wshot.rfind('.')) + "_" + std::to_string(wshot_pending) + ".png";
		    png_write_rgba(f, w, h, flip.data());
		    wshot_pending = -1;
	    }))
	{
		if (menu.init(hwnd, S, ini, hub, controls)) g_menu = &menu;
		else video->set_overlay(nullptr);
	}
	// (Vulkan: the backend gets the menu's triangles and draws them into its own window picture, IVideoBackend::set_menu)
	else if (video && shot.empty() && video->menu_supported() && menu.init(hwnd, S, ini, hub, controls, video.get())) g_menu = &menu;
	g_hide_mouse = S.video.hide_mouse;
	m.clean_sky = S.video.clean_sky;
	// settings the menu changed, applied while it is open - the aspect and the margin too (the user, 14 December 2026: "Breitbild
	// Umstellung muss in allen Spielen live gehen"; MidVUnit::set_live_wide_margin). The CPU renderer has no margin.
	const VideoOptions vopt_start = vopt;
	const Renderer renderer_start = S.video.renderer;
	auto apply_live = [&]() {
		VideoSettings running_video = runtime_video();
		running_video.renderer = renderer_start;
		VideoOptions o = make_video_options(running_video);
		if (renderer_start != Renderer::Cpu)
		{
			if (o.wide_margin != m.wide_margin()) m.set_live_wide_margin(o.wide_margin);
			o.scale = render_scale(running_video, o.wide_margin);
		}
		else { o.wide_margin = vopt_start.wide_margin; o.aspect = vopt_start.aspect; o.keep_aspect = vopt_start.keep_aspect; }
		if (sync_k && fake_hz <= 0 && fake_swap <= 0) o.vsync = true;
		if (std::memcmp(&o, &vopt, sizeof(o)) != 0) { vopt = o; if (video) video->set_options(vopt); else cpu.opt = vopt; }
		m.set_shadow_mode(int(S.video.shadows));
		load_bezel();
		m.set_hud_spread(S.video.hud == HudPlacement::Edges ? 1.0f : S.video.hud == HudPlacement::Quarter25 ? 0.25f : S.video.hud == HudPlacement::Half50 ? 0.5f : S.video.hud == HudPlacement::Quarter75 ? 0.75f : 0.0f);
		audio.set_volume(float(S.audio.volume) / 100.0f);
		audio.set_latency_ms(S.audio.latency_ms);
		m.inputs.dsw = S.dsw;
		m.steady_cadence = steady_forced >= 0 ? steady_forced : game_schedule;
		g_hide_mouse = S.video.hide_mouse;
		m.clean_sky = S.video.clean_sky;
		static WindowMode shown_mode = S.video.window_mode;
		if (S.video.window_mode != shown_mode)
		{
			shown_mode = S.video.window_mode;
			fullscreen_now = shown_mode == WindowMode::Fullscreen;
			apply_window_mode(hwnd, S.video, shown_mode);
		}
	};
	auto pause_backdrop = [&]() {
		PauseBackdrop bg;
		std::vector<uint32_t> pixels;
		int stride = 0, rows = 0;
		if (video)
		{
			if (!video->read_display(pixels, stride, rows)) return bg;
			bg.width = stride;
			bg.height = std::min(rows, m.screen_h() * vopt.scale);
		}
		else
		{
			stride = MidVUnit::FRAME_STRIDE;
			pixels.assign(m.frame_rgba(), m.frame_rgba() + size_t(stride) * 512);
			bg.width = m.screen_w(); bg.height = m.screen_h();
		}
		bg.rgba.resize(size_t(bg.width) * bg.height * 4);
		for (int y = 0; y < bg.height; y++)
			for (int x = 0; x < bg.width; x++)
			{
				const uint32_t c = pixels[size_t(y) * stride + x];
				uint8_t *dst = bg.rgba.data() + (size_t(y) * bg.width + x) * 4;
				if (video) { dst[0] = uint8_t(c); dst[1] = uint8_t(c >> 8); dst[2] = uint8_t(c >> 16); }
				else { dst[0] = uint8_t(c >> 16); dst[1] = uint8_t(c >> 8); dst[2] = uint8_t(c); }
				dst[3] = 255;
			}
		return bg;
	};
	bool pause_held = false;
	OutputSettings outputs_before;   // (as the pause menu found them)
	bool vchanged_size = false;   // the window's height has changed: the render scale may (supersampling)
	while (!g_quit)
	{
		FrameRec rec;
		if (prof.on) stallwatch::beat();
		const double pr0 = prof.on ? perf_now_ms() : 0.0;
		while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
		if (prof.on) rec.msg = float(perf_now_ms() - pr0);
		if (g_hide_mouse && !menu.takes_input()) hide_pointer_over(hwnd);
		if (g_toggle_fs)
		{
			g_toggle_fs = false;
			fullscreen_now = !fullscreen_now;
			WindowMode back = S.video.window_mode == WindowMode::Fullscreen ? WindowMode::Window : S.video.window_mode;
			apply_window_mode(hwnd, S.video, fullscreen_now ? WindowMode::Fullscreen : back);
		}
		if (g_size_w > 0 && g_size_h > 0 && g_size_h != g_view_h) { g_view_h = g_size_h; if (video) vchanged_size = true; }
		if (g_size_w > 0) { if (video) video->resize(g_size_w, g_size_h); g_size_w = 0; sync_clock = false; sync_fast = 0; }   // (another display, perhaps: look again whether the swap waits)

		// ---- pause (the "pause" action, P by default): the machine stands still, no sound, no force.
		// OpenGL and Vulkan draw the settings over the game; the CPU's picture shows the same pages in a separate window.
		int external_choice = 0;
		if (!menu.is_open())
		{
			// (testing: --pause-at <frame> opens the menu by itself)
			static const int pause_at = arg_value(a, "--pause-at").empty() ? 0 : std::atoi(arg_value(a, "--pause-at").c_str());
			static int pause_frames = 0;
			const bool pause_test = pause_at > 0 && ++pause_frames == pause_at;
			const bool ph = controls.action_active("pause");
			if ((ph && !pause_held) || pause_test)
			{
				audio.clear();
				controls.ffb_update(0, nullptr);
				outputs_before = S.outputs;
				if (menu.available()) { menu.open(); SetCursor(LoadCursor(nullptr, IDC_ARROW)); }
				else
				{
					const PauseBackdrop bg = pause_backdrop();
					const GameMenu::Action act = pause_window_run(hwnd, S, ini, hub, controls,
						bg, arg_value(a, "--pause-do"), arg_value(a, "--pause-shot"));
					external_choice = act == GameMenu::Action::Attract ? 2 : act == GameMenu::Action::Exit ? 3 : 1;
					if (!g_hidden) SetForegroundWindow(hwnd);
					apply_live();
				}
				g_menu_esc = false;
			}
			pause_held = ph;
		}
		if (menu.is_open() || external_choice)
		{
			MachineInputs pin;
			controls.update(pin, GetForegroundWindow() == hwnd, true);
			const bool ph = controls.action_active("pause");
			int choice = 0;   // 1 continue, 2 return to attract, 3 exit
			if (external_choice) choice = external_choice;
			else if (menu.is_open())
			{
				const GameMenu::Action act = menu.frame();
				choice = act == GameMenu::Action::Continue ? 1 : act == GameMenu::Action::Attract ? 2 : act == GameMenu::Action::Exit ? 3 : 0;
				if (!choice && !menu.capturing() && ph && !pause_held) menu.leave();
				apply_live();
			}
			{   // (testing: --pause-do continue|attract|exit chooses by itself two seconds after --pause-at opened the menu;
				// --pause-shot <png> saves the window with the menu a second after, where the backend can read it: Vulkan)
				static const std::string pause_do = arg_value(a, "--pause-do"), pause_shot = arg_value(a, "--pause-shot");
				static int pause_open_frames = 0;
				if (!pause_do.empty() || !pause_shot.empty()) pause_open_frames++;
				if (!pause_do.empty() && pause_open_frames == 120) choice = pause_do == "attract" ? 2 : pause_do == "exit" ? 3 : 1;
				if (!pause_shot.empty() && pause_open_frames == 60 && menu.is_open() && video)
				{
					std::vector<uint32_t> wpx;
					int ww = 0, wh = 0;
					if (video->read_window(wpx, ww, wh)) png_write_rgba(pause_shot, ww, wh, reinterpret_cast<const uint8_t *>(wpx.data()));
				}
			}
			pause_held = ph;
			std::fill(std::begin(g_pressed), std::end(g_pressed), false);
			if (choice == 0)
			{
				present();
				if (!video || !S.video.vsync) Sleep(10);
				continue;
			}
			menu.close();
			if (choice == 3) { g_quit = true; continue; }
			// what the menu may have changed and the game does not read every frame: the wheel's motor, the cabinet outputs.
			// (Only where that is so: the game goes on at once.)
			controls.ffb_restart_if_changed(hwnd);
			if (S.outputs != outputs_before)
			{
				outputs.stop();
				if (S.outputs.mode != OutputMode::Off) outputs.start(S.outputs);
			}
			if (choice == 2)
			{
				m.save_nvram(exe_relative(S.nvram));
				prepare_version_nvram(S, S.version, exe_relative(S.nvram));
				m.load_nvram(exe_relative(S.nvram));
				m.reset();
				m.inputs.dsw = S.dsw;
				boot_to_attract();
				hook_audio(true);
			}
			if (video && choice == 1) video->wake_gpu();
			// back to the game: the pacing starts from now
			next_frame = now_sec() - t_start;
			sync_last = now_sec(); sync_done = 0; sync_fast = 0; sync_emu_t = 0;
			prof_last = 0;
			continue;
		}

		double t = now_sec() - t_start;

		// hotkeys: F5/F6 internal resolution, F7 texture filter, F8 vsync, F9 output smoothing (Pause, F10, F12: frame by frame, below)
		bool vchanged = false;
		if (g_pressed[VK_F4]) { S.video.shadows = ShadowMode((int(S.video.shadows) + 1) % 3); m.set_shadow_mode(int(S.video.shadows)); vchanged = true; }
		if (g_pressed[VK_F5]) { S.video.internal_scale = std::max(1, S.video.internal_scale - 1); vchanged = true; }
		if (g_pressed[VK_F6]) { S.video.internal_scale = std::min(8, S.video.internal_scale + 1); vchanged = true; }
		if (g_pressed[VK_F7]) { S.video.texture_filter = !S.video.texture_filter; vchanged = true; }
		if (g_pressed[VK_F8]) { S.video.vsync = !S.video.vsync; vchanged = true; if (!S.video.vsync) { sync_k = 0; sync_speed = 1.0; next_frame = now_sec() - t_start; } }
		if (g_pressed[VK_F9]) { S.video.smooth_output = !S.video.smooth_output; vchanged = true; }
		if (vchanged || vchanged_size)
		{
			vchanged_size = false;
			vopt = make_video_options(runtime_video());
			if (video) video->set_options(vopt); else cpu.opt = vopt;
		}

		// Frame by frame, to find and show a fault that lasts one frame (the user, 28 November 2026: lines that flash up
		// with the pictures in between - "wenn du mir eine Moeglichkeit gibst, Frame fuer Frame zu springen, kann ich das
		// fotografieren"): Pause holds the game and lets it go on; F10 shows the next frame - a picture of the game or one
		// in between - and holds; F12 writes the frame on display into screenshots\ beside the program, as it is rendered.
		static bool frame_hold = false;
		const bool frame_step = g_pressed[VK_F10];
		if (g_pressed[VK_PAUSE] || (frame_step && !frame_hold))
		{
			frame_hold = frame_step || !frame_hold;
			if (frame_hold) { audio.clear(); controls.ffb_update(0, nullptr); }
		}
		if (g_pressed[VK_F12])
		{
			static int shot_no = 0;
			CreateDirectoryA(exe_relative("screenshots").c_str(), nullptr);
			std::string path;
			do { char name[48]; std::snprintf(name, sizeof(name), "screenshots\\frame_%04d.png", ++shot_no); path = exe_relative(name); }
			while (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES && shot_no < 9999);
			save_picture(path);
		}
		if (frame_hold && !frame_step)
		{
			std::fill(std::begin(g_pressed), std::end(g_pressed), false);
			present();
			if (!video || !S.video.vsync) Sleep(10);
			continue;
		}

		// emulation runs on its own clock (the machine's 57.9 Hz), independent of the display refresh
		bool ran = false;
		const double perf_t0 = perf.on ? perf_now_ms() : 0.0;
		const double feed0 = m.perf_feed_ms, cpu0 = m.perf_cpu_ms, dcs0 = m.perf_dcs_ms; const uint64_t draws0 = m.perf_draws, quads0 = m.perf_quads;
		// display sync: exactly one frame every sync_k presents (each present waits for the display's vblank)
		// One emulated frame per sync_k refreshes, counted in time and not in presents. On a 60 Hz display (sync_k 1) that is
		// every pass of this loop, as before. On a faster display a pass that computes a game picture can take longer than one
		// refresh (8.3 ms at 120 Hz): counting presents then loses that refresh for good and the game runs slow (measured
		// with a simulated display: 0.92 x at 120 Hz, 0.82 x at 165 Hz, 0.86 x at 240 Hz). Counted in time, the next frame
		// is simply due sooner.
		const double sync_T = sync_k ? 1.0 / (m.refresh_hz() * sync_speed * sync_k) : 0.0;   // one display refresh
		const double sync_now = now_sec();
		// (Every sync_k-th pass is due in any case, as before: the passes do not begin at even distances, so time alone
		// would skip a frame now and then. Time only adds the frame that counting passes would lose.)
		sync_passes++;
		const bool sync_due = sync_k && (sync_emu_t <= 0 || sync_passes >= sync_k || sync_now - sync_emu_t >= (double(sync_k) - 0.5) * sync_T);
		if (sync_due) { sync_emu_t = sync_now; sync_passes = 0; }
		for (int guard = 0; (frame_step ? guard == 0 : sync_k ? (sync_due && guard == 0) : t >= next_frame) && guard < (bench ? 1 : 3); guard++)
		{
			const double pi0 = prof.on ? perf_now_ms() : 0.0;
			bool focused = GetForegroundWindow() == hwnd;
			controls.choice = m.wheel_choice();   // (a selection screen: keys and d-pad one entry a press, input/wheel_steps.h)
			controls.update(m.inputs, focused);
			controls.choice = WheelChoice{};
			if (prof.on) rec.input += float(perf_now_ms() - pi0);
			{
				const RoomStart rs = room_start_tick(m.link, S.network, m.in_attract());
				if (rs.give_up) { g_room_end_reason = S.network.room_mode == 1 ? 3 : 2; g_quit = true; }
				if (rs.coin) m.inputs.in0 &= ~in0bit::COIN1;
				{
					bool st = !(m.inputs.in0 & in0bit::START);
					room_pick_tick(m.link, S.network, m.wheel_choice(), rs.hide, m.inputs.wheel, m.inputs.accel, st);
					if (!st) m.inputs.in0 |= in0bit::START;
				}
				if (rs.start) m.inputs.in0 &= ~in0bit::START;
				static bool room_muted = false;
				if (rs.hide && !room_muted) { room_muted = true; audio.set_volume(0.0f); }
				if (rs.hide && room_splash.shown()) room_splash.set_caption(rs.caption);   // (every frame: the start-up's own loading picture has put its caption on it)
				if (!rs.hide && (room_muted || room_splash.shown()))
				{
					room_muted = false;
					audio.clear();
					audio.set_volume(float(S.audio.volume) / 100.0f);
					room_splash.hide();
					if (!g_hidden) SetForegroundWindow(hwnd);
				}
			}
			if (autoplay)
			{
				static int af = 0; af++;
				auto hit = [&](int at) { return af >= at && af < at + 6; };
				if (hit(60) || hit(80) || hit(100)) m.inputs.in0 &= ~in0bit::COIN1;
				if (hit(140) || hit(320) || hit(500) || hit(680) || hit(860) || hit(1040)) m.inputs.in0 &= ~in0bit::START;
				if (af > 1300) m.inputs.accel = 255;
				// --press name@frame+dur, any number of them (the headless tool's grammar; coin, start, test, view1..3, radio): testing
				struct Press { int at, dur; uint16_t bit; bool in1; };
				static const std::vector<Press> presses = [&] {
					std::vector<Press> v;
					for (size_t p = a.find("--press "); p != std::string::npos; p = a.find("--press ", p + 8))
					{
						char n[32]; int at = 0, dur = 0;
						if (std::sscanf(a.c_str() + p + 8, "%31[a-z0-9]@%d+%d", n, &at, &dur) != 3) continue;
						const std::string nm = n;
						const uint16_t b1 = nm == "view1" ? in1bit::VIEW1 : nm == "view2" ? in1bit::VIEW2 : nm == "view3" ? in1bit::VIEW3 : nm == "radio" ? in1bit::RADIO : uint16_t(0);
						const uint16_t b0 = nm == "coin" ? in0bit::COIN1 : nm == "start" ? in0bit::START : nm == "test" ? in0bit::TEST : uint16_t(0);
						if (b1 || b0) v.push_back({at, dur, b1 ? b1 : b0, b1 != 0});
					}
					return v; }();
				for (const Press &p : presses) if (af >= p.at && af < p.at + p.dur) (p.in1 ? m.inputs.in1 : m.inputs.in0) &= ~p.bit;
				// --menu-wheel n: wheel position (0..255) held in the selection screens, to test the other choices
				// (a list "a,b,c" steps through the positions, 60 frames each, and leaves the car selection to its timer)
				static const std::vector<int> menu_wheel = [&] {
					std::vector<int> w; std::string v = arg_value(a, "--menu-wheel");
					for (size_t p = 0; p < v.size();) { w.push_back(std::atoi(v.c_str() + p)); p = v.find(',', p); if (p == std::string::npos) break; p++; }
					return w; }();
				if (!menu_wheel.empty() && af > 520 && af < 1300)
				{
					m.inputs.wheel = uint8_t(menu_wheel[std::min(menu_wheel.size() - 1, size_t(std::max(0, af - 560) / 60))]);
					if (menu_wheel.size() > 1) m.inputs.in0 |= in0bit::START;
				}
				// --track n (0..13): that race is chosen whatever the selection screen shows (testing)
				static const int test_track = [&] { std::string v = arg_value(a, "--track"); return v.empty() ? -1 : std::atoi(v.c_str()); }();
				static bool rolling = false;
				// (Off Road Challenge 1.63: the chosen track is RAM 0x1BECF, the transmission 0x1BED0 - 2 is automatic,
				// which a test needs to get the truck moving; both written until the race is on)
				if (offroad && m.ram_peek(0x1C0DC) != 3 && af > 40)
				{
					if (test_track >= 0) m.ram_poke(0x1BECF, uint32_t(test_track));
					if (autopilot) m.ram_poke(0x1BED0, 2);
				}
				if (test_track >= 0 && !rolling && !world && !offroad)   // (USA addresses)
				{
					m.ram_poke(0xE664, uint32_t(test_track));   // CHOSEN_RACE
					// --usa-tour: the race as a leg of the tour (RACE_MODE = RM_USA), as the headless tool's USA=1 does - with
					// --track 13 the last leg, and after it the ending (BONUS.ASM CLINTON_SHOW)
					static const bool usa_tour = a.find("--usa-tour") != std::string::npos;
					if (usa_tour) m.ram_poke(0xE666, 1);
					Telemetry t;
					if (m.read_telemetry(t) && t.speed > 30) rolling = true;
				}
				// (World 2.4: the chosen race is replaced where the game reads it, as the headless tool's WORLDTRACK does)
				static bool world_track_hooked = false;
				if (test_track >= 0 && world && m.world_flags_addr() == 0xEBE3 && !world_track_hooked && af > 200)
				{
					world_track_hooked = true;
					auto previous = m.cpu_debug().on_hook;
					m.cpu_debug().hook_pc[14] = 0x6A81; m.cpu_debug().hook_pc[13] = 0x7FD6; m.cpu_debug().hook_pc[12] = 0x7A6F;
					m.cpu_debug().refresh_hooks();
					m.cpu_debug().on_hook = [&m, previous]() {
						if (m.cpu_pc() == 0x6A81 || m.cpu_pc() == 0x7FD6 || m.cpu_pc() == 0x7A6F) m.ram_poke(0xEBE6, uint32_t(test_track));
						return previous ? previous() : false;
					};
				}
				// --poke <hex addr>=<hex word>,... (testing): written to RAM before every frame from --poke-from <frame> on
				static const std::string poke = arg_value(a, "--poke");
				static const int poke_from = arg_value(a, "--poke-from").empty() ? 0 : std::atoi(arg_value(a, "--poke-from").c_str());
				if (!poke.empty() && af >= poke_from)
					for (const char *s = poke.c_str(); *s;)
					{
						char *e = nullptr; const uint32_t pa = uint32_t(std::strtoul(s, &e, 16));
						if (*e != '=') break;
						const uint32_t pv = uint32_t(std::strtoul(e + 1, &e, 16));
						m.ram_poke(pa, pv);
						if (*e != ',') break;
						s = e + 1;
					}
				if (autopilot)
				{
					static float prev = 0, dfilt = 0;
					static OffroadPilot orp;   // (Off Road Challenge: steered along the opponents' trail, machine/offroad_pilot.h)
					Telemetry t;
					if (offroad)
					{
						if (!orp.step(m, m.inputs.wheel, m.inputs.accel, m.inputs.brake) && af > 2600 && (af / 6) % 30 == 0) m.inputs.in0 &= ~in0bit::START;
					}
					else if (m.read_telemetry(t))
					{
						if (!world && m.ram_peek(0xE634) < 40) m.ram_poke(0xE634, 60);   // _countdown: the time limit does not end the test
						const float d = t.dist_to_center;
						if (d != prev) { dfilt = dfilt * 0.6f + (d - prev) * 0.4f; prev = d; }
						m.inputs.wheel = uint8_t(std::clamp(128.0f + std::clamp(0.10f * d + 1.2f * dfilt, -100.0f, 100.0f), 16.0f, 240.0f));
						m.inputs.accel = uint8_t(std::fabs(d) > 700.0f ? 120 : 255);
					}
					else if (af > 2600 && (af / 6) % 30 == 0) m.inputs.in0 &= ~in0bit::START;
				}
				// --swerve n (testing): from that frame on the wheel is thrown hard to one side and back, 50 frames each, three
				// times - the car slides and turns fast, which the pictures in between have to stand (the user's spin)
				static const int swerve = [&] { std::string v = arg_value(a, "--swerve"); return v.empty() ? -1 : std::atoi(v.c_str()); }();
				if (swerve >= 0 && af >= swerve && af < swerve + 300) m.inputs.wheel = uint8_t(((af - swerve) / 50) % 2 ? 250 : 6);
			}
			std::fill(std::begin(g_pressed), std::end(g_pressed), false);
			const double pe0 = prof.on ? perf_now_ms() : 0.0;
			const double cs0 = perf_now_ms();
			// --replay <file> (testing, tools/mamecmp): no game runs - the video hardware is fed with the accesses MAME's
			// program made, a frame of them per frame here, and --shot / --shot-seq save what the backend shows of it
			// (with --no-fastboot the picture _000 of "--shot-frames n" is MAME's frame n - 1)
			static FILE *replay = [&]() -> FILE * { const std::string v = arg_value(a, "--replay"); return v.empty() ? nullptr : std::fopen(v.c_str(), "rb"); }();
			if (replay)
			{
				uint32_t rec[3]; bool end = false;
				while (!end && std::fread(rec, 4, 3, replay) == 3)
				{
					if (rec[0] == 0xFFFFFFFFu) end = true;
					else m.replay_access(rec[2] & 0xffff, (rec[2] >> 31) != 0, rec[0], rec[1]);
				}
				if (end) m.replay_frame_end(); else g_quit = true;
			}
			else m.run_frame();
			pace_frames++; pace_t1 = now_sec(); if (pace_t0 <= 0) pace_t0 = pace_t1;
			// A guest whose host is gone: the game ends and says so (the user, 27 November 2026). Without its master a
			// slave's game has nobody to race, and Cruis'n USA's can lose its way when the master vanishes in a race.
			static bool had_host = false;
			if (S.network.mode == 2 && m.link.active() && !g_quit)
			{
				if (m.link.peers()) had_host = true;
				else if (had_host)
				{
					room::log("link: the host is gone - this game ends (\"Host disconnected\")");
					g_room_end_reason = 1;
					// (a game from the launcher's room: the room comes back and says it)
					// (and no box from a hidden test's game: nobody is there to close it)
					if (!autoplay && !g_hidden && !g_room_from_launcher) MessageBoxA(hwnd, "Host disconnected.\n\nThe host's game has ended or the connection to it was lost.", game_name, MB_ICONINFORMATION);
					g_quit = true;
				}
			}
			if (link_notice_tick(m.link, S.network, menu)) g_quit = true;
			voice_frame(S, controls, g_hidden, menu.available());
			if (g_quit) {}
			else if (m.cpu_debug().recomp_stopped || (m.dcs() && m.dcs()->cpu_debug().recomp_stopped))
			{
				// (the static program met an address its module has no code for: nothing is interpreted, the game ends)
				char text[400];
				const bool main_cpu = m.cpu_debug().recomp_stopped;
				std::snprintf(text, sizeof text, "The recompiled program has no code for address %06X of the %s program.\n\n"
				              "It is noted in recomp.log. Please report it with that file: the module has to be made to hold this code.",
				              main_cpu ? m.cpu_debug().recomp_stop_pc : m.dcs()->cpu_debug().recomp_stop_pc, main_cpu ? "game" : "sound");
				if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
				{
					std::fprintf(f, "%s stopped: no recompiled code for address %06X of the %s program\n", S.version.c_str(),
					             main_cpu ? m.cpu_debug().recomp_stop_pc : m.dcs()->cpu_debug().recomp_stop_pc, main_cpu ? "game" : "sound");
					std::fclose(f);
				}
				MessageBoxA(hwnd, text, game_name, MB_ICONERROR);
				g_quit = true;
			}
			// (testing: --cpu-slow <factor> spends factor - 1 times the emulation's time again: a host that much slower)
			static const double cpu_slow = arg_value(a, "--cpu-slow").empty() ? 1.0 : std::atof(arg_value(a, "--cpu-slow").c_str());
			if (cpu_slow > 1.0) { const double until = cs0 + (perf_now_ms() - cs0) * cpu_slow; while (perf_now_ms() < until) YieldProcessor(); }
			const double pe1 = prof.on ? perf_now_ms() : 0.0;
			rec.t_emu = pe1;
			Telemetry tele;
			const bool tele_ok = m.read_telemetry(tele);
			// no force while the attract mode runs: the game keeps its wheel servo on there, which is felt as a constant drag
			controls.ffb_update(m.in_attract() ? uint8_t(0) : m.wheel_motor, tele_ok ? &tele : nullptr, m.is_world());
			outputs.update(m.lamps, m.wheel_motor);
			if (prof.on) { rec.emu += float(pe1 - pe0); rec.ffb += float(perf_now_ms() - pe1); rec.ran++; }
			next_frame += 1.0 / m.refresh_hz();
			ran = true;
		}
		if (t - next_frame > 0.25) next_frame = t;
		if (bench) next_frame = 0;   // --bench: run frames back to back (no pacing) to measure throughput

		if (perf.on && ran) perf.emulated(perf_now_ms() - perf_t0, m.perf_feed_ms - feed0, m.perf_draws - draws0, m.perf_quads - quads0, m.perf_cpu_ms - cpu0, m.perf_dcs_ms - dcs0);
		bool vsync = video ? (S.video.vsync || fake_hz > 0) : false;
		if (!sync_k && !ran && !vsync) { wait_until(t_start + next_frame); continue; }
		const double pw0 = prof.on ? perf_now_ms() : 0.0;
		const double sync_period = sync_k ? 1.0 / (m.refresh_hz() * sync_speed) / sync_k : 0.0;
		if (sync_k)
		{
			// The buffer swap waits for the display's vblank, and that wait is the pace: every picture is shown for exactly one
			// refresh. (A timer set to the nominal refresh rate, as before, drifts against the real one: every 15 to 20 seconds
			// the two cross, and for a moment pictures are shown for 10 and 22 ms in turn.) Only when the swap turns out not
			// to wait (VSync forced off in the driver, window on a faster display) the clock paces instead.
			if (sync_clock) wait_until(sync_last + sync_period);
			sync_last = now_sec();
			next_frame = now_sec() - t_start;   // keeps the clock mode's bookkeeping current for a switch (F8)
		}
		if (prof.on) rec.wait = float(perf_now_ms() - pw0);
		const double perf_p0 = perf.on ? perf_now_ms() : 0.0;
		rec.t_top = pr0; rec.t_present = perf_p0;
		if (prof.on && video) rec.gl_frame = video->present_index();
		if (!wshot.empty() && wshot_n < int(wshot_at.size()) && m.frames() >= wshot_at[size_t(wshot_n)]) { wshot_pending = wshot_n++; if (wshot_n == int(wshot_at.size())) wshot_quit = true; }
		if (video) video->set_pillarbox(!m.world_shown());   // menus and 2D screens: the arcade's 4:3 picture, black bars beside it
		// (experiment --pace 1 / 2: the display's vblank itself is the pace, waited for after the present; 2: a picture that
		// has not changed is not presented again, so that the GPU has two refreshes for a game picture instead of one)
		static const int pace_mode = arg_value(a, "--pace").empty() ? 0 : std::atoi(arg_value(a, "--pace").c_str());
		static bool pace_pillar = false; static int pace_skipped = 0;
		bool pace_show = true;
		if (pace_mode == 2 && sync_k && video)
		{
			const bool pillar = !m.world_shown();
			pace_show = m.take_display_changed() || vchanged || pillar != pace_pillar || pace_skipped >= 30 || prof_n < 4;
			pace_pillar = pillar;
			pace_skipped = pace_show ? 0 : pace_skipped + 1;
		}
		pace_presents += pace_show ? 1 : 0;
		if (pace_show) present(); else if (video) video->flush();   // (the frame's polygons start on the GPU now, not with the next swap)
		if (wshot_pending >= 0 && video && video->menu_supported())
		{
			// (--window-shot where the backend draws the menu itself, Vulkan: the window read back after the present)
			std::vector<uint32_t> wpx;
			int ww = 0, wh = 0;
			if (video->read_window(wpx, ww, wh)) png_write_rgba(wshot.substr(0, wshot.rfind('.')) + "_" + std::to_string(wshot_pending) + ".png", ww, wh, reinterpret_cast<const uint8_t *>(wpx.data()));
			wshot_pending = -1;
		}
		if (wshot_quit && wshot_pending < 0) g_quit = true;
		if (pace_mode && sync_k && video) vblank_clock::wait_next();
		if (fake_hz > 0) { const double n = now_sec(); wait_until(std::ceil(n * fake_hz + 1e-6) / fake_hz); }
		if (fake_swap > 0) { const double n = now_sec(); wait_until(std::ceil(n * fake_swap + 1e-6) / fake_swap); }
		if (perf.on && video) perf.gpu(video->last_gpu_ms());
		if (perf.on) { perf.presented(perf_now_ms() - perf_p0); if (!perf.summary().empty()) SetWindowTextA(hwnd, (std::string(game_title) + " - " + perf.summary()).c_str()); }
		const double pp1 = prof.on ? perf_now_ms() : 0.0;
		if (sync_k && !sync_clock && !pace_mode)
		{
			// eight pictures in a row faster than three quarters of a refresh: nothing waits for the display
			const double done = now_sec();
			sync_fast = (sync_done > 0 && done - sync_done < sync_period * 0.75) ? sync_fast + 1 : 0;
			sync_done = done;
			if (sync_fast >= 8) sync_clock = true;
			// ...or a little faster for a long time: sixty pictures in less than 97 % of sixty refreshes. The swap then
			// follows some other rate than the one Windows reports for the display (variable refresh with the window in
			// front, a second display, a driver setting), and the game with its music would run that much too fast -
			// 30 % at 77 pictures a second, which the rule above does not see (27 November 2026, the user's PC).
			static double sync_span_t0 = 0; static int sync_span_n = 0;
			if (sync_span_n == 0) sync_span_t0 = done;
			if (++sync_span_n > 60)
			{
				if (done - sync_span_t0 < 60.0 * sync_period * 0.97) sync_clock = true;
				sync_span_n = 0;
			}
		}

		// (testing: --aspect-at <frame>=<4:3|16:9|21:9>,... changes the aspect at those frames of the machine as the pause menu does)
		if (ran)
		{
			static const std::string aspect_at = arg_value(a, "--aspect-at");
			static size_t aspect_next = 0;
			if (aspect_next < aspect_at.size())
			{
				const size_t eq = aspect_at.find('=', aspect_next), end = std::min(aspect_at.find(',', aspect_next), aspect_at.size());
				if (eq == std::string::npos || eq > end) aspect_next = aspect_at.size();
				else if (m.frames() >= std::strtoull(aspect_at.c_str() + aspect_next, nullptr, 10))
				{
					const std::string v = aspect_at.substr(eq + 1, end - eq - 1);
					S.video.aspect = v == "16:9" ? AspectMode::Wide169 : v == "21:9" ? AspectMode::Wide219 : AspectMode::Native43;
					apply_live();
					aspect_next = end + 1;
				}
			}
		}
		if (ran && !shot.empty() && ++shot_count >= shot_frames && (shot_count - shot_frames) % shot_step == 0)
		{
			std::string path = shot;
			if (shot_seq > 1)
			{
				char suf[24]; std::snprintf(suf, sizeof(suf), "_%03d.png", (shot_count - shot_frames) / shot_step);
				path = shot.substr(0, shot.rfind('.')) + suf;
			}
			if (save_picture(path) && std::getenv("CARZLOG")) { m.car_log_frames = 3; std::fprintf(stderr, "SHOT %s at frame %llu%c", path.c_str(), (unsigned long long)m.frames(), 10); }
			if ((shot_count - shot_frames) / shot_step + 1 >= shot_seq) g_quit = true;
		}

		if (prof.on)
		{
			const double pend = perf_now_ms();
			rec.frame = prof_n++;
			rec.present = float(pp1 - perf_p0);
			rec.swap = video ? float(video->last_swap_ms()) : -1.0f;
			if (video)
			{
				video->swap_times(rec.t_swap0, rec.t_swap1);
				uint32_t gf = 0; double gm = 0;
				while (video->pop_gpu_done(gf, gm)) prof.gpu_done(gf, gm);
				double ph[IVideoBackend::kGpuPhases];
				while (video->pop_gpu_phases(gf, ph)) prof.gpu_phases(gf, ph);   // (the frame's own GPU times replace "a recent frame's")
			}
			rec.gpu = video ? float(video->last_gpu_ms()) : -1.0f;
			if (video) for (int i = 0; i < 6; i++) rec.gpu_ph[i] = float(video->last_gpu_phase_ms(i));
			rec.cpu = float(m.perf_cpu_ms - cpu0); rec.dsp = float(m.perf_dcs_ms - dcs0); rec.feed = float(m.perf_feed_ms - feed0) - rec.present;
			if (rec.feed < 0) rec.feed = 0;
			rec.quads = uint32_t(m.perf_quads - quads0); rec.draws = uint32_t(m.perf_draws - draws0);
			rec.mode = world ? (m.world_flags_addr() ? ((m.ram_word(m.world_flags_addr() - 1) & 0xf) << 16) | (m.ram_word(m.world_flags_addr()) & 0xffff) : 0u) : m.ram_word(0xC8F5);   // (World: mode << 16 | flags)
			rec.flips = uint8_t(std::min<uint64_t>(255, m.page_flips - prof_flips)); prof_flips = m.page_flips;
			rec.clock_q4 = uint8_t(m.clock_q4());
			rec.late = uint8_t(std::min<uint64_t>(255, m.catchup_fails - prof_late)); prof_late = m.catchup_fails;
			rec.audio_ms = float(audio.latency_ms());
			{
				DWM_TIMING_INFO ti{};
				ti.cbSize = sizeof(ti);
				if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) && ti.qpcRefreshPeriod)
				{
					// refreshes since the reported vblank are added, so that the count is the one at the moment the swap returned
					LARGE_INTEGER nowq; QueryPerformanceCounter(&nowq);
					const long long since = nowq.QuadPart - (long long)ti.qpcVBlank;
					const long long per = (long long)ti.qpcRefreshPeriod;
					const long long extra = since >= 0 ? since / per : -((-since + per - 1) / per);   // floor: the reported vblank may lie ahead
					rec.refresh = uint32_t(ti.cRefresh + extra);
					rec.phase = float(double(since - extra * (long long)ti.qpcRefreshPeriod) * 1000.0 / double(qf.QuadPart));
				}
			}
			rec.dt = prof_last > 0 ? float(pp1 - prof_last) : 0.0f;
			rec.other = float(pend - pr0) - rec.msg - rec.input - rec.emu - rec.ffb - rec.wait - rec.present;
			prof_last = pp1;
			if (prof_last > 0 && rec.frame > 0) prof.add(rec);
			if (perf_seconds > 0 && t > perf_seconds) g_quit = true;
		}
		if (ran) fps_n++;
		if (t - fps_t >= 1.0 && !prof.on && fullscreen_now) { fps_n = 0; fps_t = t; }   // no title bar to write to
		if (t - fps_t >= 1.0 && !prof.on)
		{
			char title[256];
			const char *rn = video ? video->name() : "CPU";
			std::snprintf(title, sizeof(title), "%s - %d fps  %s %dx  wheel %02X  %s%s  snd %.0fms  ffb: %s%s%s", game_title, fps_n, rn,
			              video ? S.video.internal_scale : 1, m.inputs.wheel, S.video.vsync ? "vsync " : "",
			              S.video.texture_filter ? "filtered " : "", audio.latency_ms(), controls.ffb_status().c_str(),
			              backend_note.empty() ? "" : "  ", backend_note.c_str());
			SetWindowTextA(hwnd, title);
			fps_n = 0; fps_t = t;
		}
	}

	{
		char title[200];
		std::snprintf(title, sizeof(title), "%s %dx, draw distance %d%%, %s%s", video ? video->name() : "CPU", S.video.internal_scale, S.video.draw_distance,
		              sync_k ? "display sync" : (S.video.vsync ? "vsync" : "no vsync"), bench ? ", bench" : "");
		prof.finish(title);
		if (!prof.csv_path.empty()) { vblank_clock::stop(); vblank_clock::write(prof.csv_path + ".vblank"); }
		stallwatch::stop();
		g_calltrace.close();
	}
	g_menu = nullptr;
	if (pace_frames > 1 && pace_t1 > pace_t0)
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
		{
			const double secs = pace_t1 - pace_t0;
			std::fprintf(f, "%s pace: %llu game frames in %.1f s = %.2f a second (the machine: %.2f), %llu pictures; sound: %llu samples at %.0f Hz = %.1f s; "
			             "display %.2f Hz, display sync %s (1 game frame per %d refreshes, speed %.3f), %s\n", S.version.c_str(),
			             (unsigned long long)pace_frames, secs, double(pace_frames - 1) / secs, m.refresh_hz(), (unsigned long long)pace_presents,
			             (unsigned long long)pace_samples, pace_rate, pace_rate > 0 ? double(pace_samples) / pace_rate : 0.0,
			             display_hz, sync_k ? "on" : "off", sync_k, sync_speed, sync_k ? (sync_clock ? "paced by the clock" : "paced by the buffer swap") : (S.video.vsync ? "vsync" : "no vsync"));
			if (m.interpolate)
				std::fprintf(f, "%s pictures in between: %llu drawn, %llu of the game's pictures shown without (2D screens, cuts, pauses); in %llu the game drew the 3D world itself (its drawing routine run a second time; %llu such runs failed); of the polygons looked for in the picture before - what that routine does not draw - %.1f %% found\n",
				             S.version.c_str(), (unsigned long long)m.interp_pictures, (unsigned long long)m.interp_plain, (unsigned long long)m.tween_pictures, (unsigned long long)m.tween_failed, m.interp_quads ? 100.0 * double(m.interp_found) / double(m.interp_quads) : 0.0);
			if (m.interpolate && m.interp_matches && m.interp_pictures)
				std::fprintf(f, "%s pictures in between, this thread's time: finding the polygons %.2f ms a picture (longest %.1f; %llu of %llu a vblank ahead), drawing %.2f ms (longest %.1f; %llu of them a vblank ahead)%c", S.version.c_str(),
				             m.interp_match_ms / double(m.interp_matches), m.interp_match_max, (unsigned long long)m.interp_ahead, (unsigned long long)m.interp_matches, m.interp_draw_ms / double(m.interp_pictures), m.interp_draw_max, (unsigned long long)m.interp_pre, 10);
			std::fclose(f);
		}
	if (m.native_rate)
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
		{
			std::fprintf(f, "%s full frame rate in races: %llu game frames made at one vblank each\n", S.version.c_str(), (unsigned long long)m.native_rate_frames);
			std::fclose(f);
		}
	// How static the session was: the blocks of the game program the translator had to make on this PC because the
	// module had none (0: everything that ran came from the module). Only with a module loaded.
	if (m.cpu_debug().recomp_used_total + m.cpu_debug().recomp_used > 0)
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
		{
			const uint64_t sound_late = m.dcs() ? (m.cpu_debug().jit_static ? m.dcs()->cpu_debug().jit_interpreted : m.dcs()->cpu_debug().jit_translated) : 0;
			std::fprintf(f, "%s session: %llu blocks %s, %llu taken from the module; sound program: %llu %s", S.version.c_str(),
			             (unsigned long long)m.cpu_debug().recomp_late, m.cpu_debug().jit_strict ? "missing in the module" : m.cpu_debug().jit_static ? "missing in the module (interpreted)" : "translated at run time",
			             (unsigned long long)(m.cpu_debug().recomp_used_total + m.cpu_debug().recomp_used),
			             (unsigned long long)sound_late, m.cpu_debug().jit_static ? "instructions interpreted" : "blocks translated at run time");
			if (m.cpu_debug().recomp_late_pcs) std::fprintf(f, "; missing at");
			for (uint32_t i = 0; i < m.cpu_debug().recomp_late_pcs; i++) std::fprintf(f, " %06X", m.cpu_debug().recomp_late_pc[i]);
			std::fprintf(f, "\n");
			if (m.link.active())
			{
				std::fprintf(f, "%s link: %s, cabinet %d, %d connected at the end, packets in %llu out %llu\n", S.version.c_str(), S.network.mode == 1 ? "hosted the room" : "joined a room",
				             m.link.link_id(), m.link.peers(), (unsigned long long)m.link.frames_in, (unsigned long long)m.link.frames_out);
				room::log("link: the game ends - %s, cabinet %d, %d connected at the end, packets in %llu out %llu", S.network.mode == 1 ? "hosted" : "joined",
				          m.link.link_id(), m.link.peers(), (unsigned long long)m.link.frames_in, (unsigned long long)m.link.frames_out);
			}
			if (m.cpu_debug().jit_static)
			{
				std::fprintf(f, "%s module checked against the program in memory: %u words of code, %u without a block of the module", S.version.c_str(),
				             m.cpu_debug().recomp_checked, m.cpu_debug().recomp_unbacked);
				for (uint32_t i = 0; i < m.cpu_debug().recomp_unbacked && i < 8; i++) std::fprintf(f, " %06X", m.cpu_debug().recomp_unbacked_pc[i]);
				if (m.cpu_debug().recomp_unbacked_patched)
				{
					std::fprintf(f, "; of the words the settings changed, %u (numbers in tables inside the code, or code of a setting the module was not made for):", m.cpu_debug().recomp_unbacked_patched);
					for (uint32_t i = 0; i < m.cpu_debug().recomp_unbacked_patched && i < 8; i++) std::fprintf(f, " %06X", m.cpu_debug().recomp_unbacked_patched_pc[i]);
				}
				std::fprintf(f, "\n");
			}
			std::fclose(f);
		}
	if (video) video->set_overlay(nullptr);
	menu.shutdown();
	if (hub.ffb_active())
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s force feedback: %s\n", S.version.c_str(), hub.ffb_report().c_str()); std::fclose(f); }
	controls.ffb_stop();
	outputs.stop();
	audio.stop();
	if (m.texrepl.active()) m.texrepl.flush(m.texture_ram(), m.palette_rgb());   // the export's pictures still waiting to settle
	m.save_nvram(exe_relative(S.nvram));
	prepare_version_nvram(S, S.version, exe_relative(S.nvram));
	if (video) video->shutdown();
	hub.shutdown();
	timeEndPeriod(1);
	return 0;
}

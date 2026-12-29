// Finding and reaching a room for linked play (machine/vunit_comm.h is the link itself; docs/NETWORK.md):
//   * the router's port opened by the program (UPnP), so that a host need not set anything up;
//   * an invite code for the host's address and port, to pass on instead of numbers;
//   * rooms on the local network, found by a broadcast;
//   * rooms on the internet, listed by a small web service (the lobby): tools/lobby.
// Nothing here costs anything or needs an account, except the lobby, which somebody has to run.
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace room {

// This PC's address on the local network ("" when it has none): the one it reaches the internet from.
std::string local_ip();
// (testing: VUNITCOMM_LOCAL=1 listens on 127.0.0.1 alone and leaves the router as it is - no question of the Windows firewall)
bool local_only();
// All of this PC's IPv4 addresses, that one first: a PC is in several networks when it has a virtual one beside its
// own (ZeroTier, Hamachi, a VPN) - a room is reached and looked for on each.
std::vector<std::string> local_ips();

// Asks the router to pass TCP `port` on to this PC (UPnP: the router is found and asked directly). Up to four seconds.
// `external`: the router's public address when it tells. False: no such router, UPnP switched off in it, or the
// internet connection has no public address of its own (DS-Lite, carrier NAT) - `error` says which was seen.
bool upnp_open(int port, std::string &external, std::string &error);
void upnp_close(int port);

// An invite code: an IPv4 address and a port as twelve letters and digits in three groups ("K7QF-2M9A-XP3D"), with a
// check so that a mistyped one is refused. decode() also takes "address" and "address:port" and passes them through.
std::string invite_encode(const std::string &ip, int port);
bool invite_decode(const std::string &text, std::string &address, int &port);

// A room that was found.
struct Found
{
	std::string address;
	int port = 0;
	std::string game;      // "usa", "world", "offroad"
	std::string name;      // the host's name for it
	int cabinets = 2;      // how many the room is for
	int players = 1;       // how many are in it
};

// Rooms on the local network: a broadcast to UDP `port`, and whoever hosts there answers. Waits `ms` milliseconds.
std::vector<Found> lan_find(int port, int ms);
// What a host answers (VunitComm sends it): "MIDVROOM1|game|port|cabinets|players|name"
std::string lan_answer(const std::string &game, int port, int cabinets, int players, const std::string &name);
extern const char *const kLanQuestion;   // what lan_find sends

// The lobby: a web address that keeps a list of rooms (tools/lobby/worker.js). Empty address: no lobby.
// list(): the rooms of `game`. announce(): a host's room, to be repeated every minute while it is open; remove() when
// it closes. All three return false with `error` when the service cannot be reached.
bool lobby_list(const std::string &url, const std::string &game, std::vector<Found> &rooms, std::string &error);
bool lobby_announce(const std::string &url, const Found &room, std::string &error);
bool lobby_remove(const std::string &url, const Found &room, std::string &error);

// The web, for the public rooms (reach.h): a text sent to an address; and an answer that goes on without end, line by line
// as it comes, until `stop` is set, `line` has nothing more to do with it or the server ends it (error says why).
bool web_post(const std::string &url, const std::string &text, const std::string &header, std::string &error);
bool web_lines(const std::string &url, const std::atomic<bool> *stop, const std::function<void(const std::string &)> &line, std::string &error);

// network.log beside the programs: every step of opening, finding and reaching a room and of the link in the game, each
// line with the time and the program that wrote it - what a player sends on when a connection does not come about.
// (Kept short: a file above 300 KB loses its older part when a program first writes to it.)
void log(const char *format, ...);
std::string log_tail(size_t bytes = 16000);   // the end of the file, from a line's beginning
// A Windows socket error as a number with what it means ("10061 refused: nothing listens on that port there").
std::string wsa_text(int code);

}

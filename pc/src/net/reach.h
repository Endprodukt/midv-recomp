// Public rooms (docs/NETWORK.md): the list of rooms that are open right now, anywhere, and the direct line to one of them.
//
// The list is a public topic of an ntfy server ([network] rooms_server, https://ntfy.sh): a host puts a line there when
// its room opens, when somebody comes or goes, and every few minutes; every launcher and every game listens to it, so the
// list is there at once and stays current. It says the game, the host's name and how many players are in - no address.
// Who joins asks the host in the room's own topic, sealed for the host alone (seal.h); both tell each other their
// addresses that way, and the line between them is made (tunnel.h). Nothing of a game passes the server.
#pragma once

#include <string>
#include <vector>

namespace reach {

struct Room
{
	std::string id;                  // the host's public key: the room's name everywhere here
	std::string game, version, release, name;
	int cabinets = 2, players = 1;
	bool playing = false;            // its game runs: nobody can come in until the players are back in the room
	bool full() const { return players >= cabinets; }
};

// listens to the list from now on (called again and again; off: the connection ends). server: a web address
void listen(bool on, const std::string &server);
enum class Board { Off, Connecting, Live, Unreachable };
Board board();
std::vector<Room> rooms();           // what is open now, without this PC's own; the ones to join first
bool find(const std::string &id, Room &room);

// ---- host: puts the room on the list and takes in who asks. room_port: where the waiting room listens on this PC.
// secret "": a new room; else the one of before, back from its game
bool open(const Room &room, int room_port, bool upnp, const std::string &secret, std::string &error);
bool hosting();
std::string secret();
void update(int players, bool playing);   // (called every frame: only a change goes out)
void change(const std::string &game, const std::string &version, int cabinets);   // the room plays another game from now on
std::string trouble();               // what stands in the way ("" nothing): not on the list, a strict router

// ---- guest: the line to a room. Connected: the room is at 127.0.0.1:local_port(), for the waiting room and the game
enum class Line { None, Asking, Punching, Connected, Failed };
void join(const std::string &id, bool upnp);   // upnp: this PC's router may be asked for a port when there is no other way
Line line();
std::string reason();                // why it failed
int local_port();

// the room is closed or left. coming_back: its game has ended and the program starts again with the room - it stays listed
void leave(bool coming_back = false);
void finish();                       // the program ends: what is still to be told goes out (a few seconds at most)

}

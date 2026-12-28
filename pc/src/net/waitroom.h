// The waiting room of linked play, in the launcher (docs/NETWORK.md): the players meet before any game runs, see who
// is there, and the host starts the game for all of them at once.
//
// It uses the room's own port: the host's launcher listens where its game will listen afterwards, the others connect
// to it. Lines of text ("HELLO|name", "ROSTER|game|cabinet|1:name|2:name...", "START|game", "FULL",
// "ROMS|game|0 or 1", the chat's "CHATS" and "CHAT|...", the voice chat's "VOICES|key" - its datagrams, voice.h, go beside). When the host
// starts, every launcher closes this connection and starts its game - the host's as the room's host, the others' joining
// it - and the games find each other as they do without a waiting room (machine/vunit_comm.h). No server.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "arrival.h"
#include "chat.h"

class WaitRoom
{
public:
	~WaitRoom();
	// host: listens on `port` for up to `most` cabinets of `game` ("usa", "world", "offroad"); asks the router for the
	// port when `upnp` (beside the launcher: note() tells the result). `version`: the game's revision the host plays
	// ("world-1.3") - every guest's launcher starts that one, whatever its own setting (two revisions do not race each other).
	bool open(int port, const std::string &game, const std::string &name, int most, bool upnp, std::string &error, const std::string &version = {});
	// host, a private room (net/reach.h): in only over the public rooms' line, which asks for the code - no answer to who
	// looks for rooms on the local network, and none to who connects from another PC
	void line_only() { m_line_only = true; }
	// guest: connects to the host's launcher (up to `wait_ms`)
	// (quiet: an attempt that fails is not written to network.log - the launcher's looking for a room that is to come back)
	bool join(const std::string &address, int port, const std::string &name, std::string &error, int wait_ms = 3000, bool quiet = false);
	// leaves or closes the room. keep_port: the router's port stays open (the game that starts now needs it)
	void close(bool keep_port = false);
	void poll();    // every frame of the launcher
	void start();   // host: tells everyone to start
	// host: another game for the same room and the same players (everyone's list carries the game, and the start does).
	// false: more players are in than the game takes
	bool change_game(const std::string &game, int most, const std::string &version);
	// guest: whether this PC has what the room's game needs; the host sees it beside the name (told once for each game)
	void tell_roms(bool there);
	bool roms_told() const { return !m_roms_told.empty(); }
	bool roms_missing() const { return !m_roms_told.empty() && m_roms_told.back() == '0'; }

	bool hosting() const { return m_mode == 1; }
	bool joined() const { return m_mode == 2; }
	bool active() const { return m_mode != 0; }
	bool started() const { return m_started; }                 // the host has started: this launcher starts its game now
	const std::string &game() const { return m_game; }
	const std::string &version() const { return m_version; }   // the host's revision of the game ("" not told: a launcher from before)
	// (guest) the host's release of MidV Recomp when it is another than this one's ("" the same, or not told)
	const std::string &other_release() const { return m_other_release; }
	// (guest) the last attempt reached the host's running game, not a room: the room is closed while the game runs
	bool host_in_game() const { return m_host_in_game; }
	const std::string &address() const { return m_address; }   // (guest) the host
	int port() const { return m_port; }
	int cabinet() const { return m_cabinet; }                  // this player's cabinet (1 the host; 0 not told yet)
	// (ping_ms: between this player's launcher and the host's, as the host measures it; -1 not known, and the host itself)
	struct Member { int cabinet; std::string name; int ping_ms = -1; std::string release; bool no_roms = false; };   // (release: (host) a guest's when it is another than this one's; no_roms: (host) it has said that the game's ROM set is missing there)
	const std::vector<Member> &members() const { return m_members; }
	const std::string &note() const { return m_note; }         // what happened last (the router's answer, a lost connection)
	const std::string &internet_code() const { return m_code; }   // (host) the invite code for players elsewhere, once the router has opened the port
	bool can_chat() const;                                     // somebody else is here whose launcher has the chat (chat.h; not before 0.8.1)
	bool router_asked() const { return m_router.joinable(); }  // (host) the router has not answered yet

private:
	// (the host asks each guest once a second - "PING|n", answered "PONG|n" - and tells everyone the shortest of the last
	// eight times: "PINGS|2:35|3:80". A launcher that does not know the lines leaves them out. Both sides read their
	// sockets once a picture, so each notes when the line arrived (arrival.h) and the guest adds how long the question
	// lay before its answer went, in microseconds: "PONG|n|1234" - without it the time read up to 30 ms high.)
	// (voice: the key of its voice datagrams, voice.h; 0 a launcher from before the voice chat)
	struct Guest { uintptr_t sock; std::string in; std::string name; int cabinet; std::string release; int ping_n = 0; double ping_sent = 0, ping_next = 0; int ping_last[8] = {-1, -1, -1, -1, -1, -1, -1, -1}; int ping_ms = -1; std::shared_ptr<ArrivalWatch> watch; bool no_roms = false; bool chat = false; chat::Limit limit; uint32_t voice = 0; };
	int m_mode = 0;
	std::string m_game, m_name, m_address, m_note, m_in, m_version, m_other_release, m_roms_told;
	bool m_host_in_game = false, m_quiet = false, m_chat = false;   // (m_chat: (guest) the host passes the chat on)
	int m_port = 0, m_most = 2, m_cabinet = 0;
	bool m_started = false, m_wsa = false, m_line_only = false;
	uintptr_t m_listen = ~uintptr_t(0), m_udp = ~uintptr_t(0), m_sock = ~uintptr_t(0);
	ArrivalWatch m_watch;   // (a guest's: on m_sock)
	DatagramReader m_datagrams;   // (on m_udp: the host's, the room's port; a guest's, for the voice chat only)
	uint32_t m_voice = 0;         // (guest) its key, once the host has told it
	void open_datagrams();
	void voice_line();
	std::vector<Guest> m_guests;
	std::vector<Member> m_members;
	double m_told = 0;
	bool m_changed = false;
	std::thread m_router;
	std::string m_router_note, m_router_code, m_code;   // (the first two written by the router's thread, read when it has ended)
	std::atomic<bool> m_router_done{false}, m_router_open{false};
	void tell_all();
	void roster();
};

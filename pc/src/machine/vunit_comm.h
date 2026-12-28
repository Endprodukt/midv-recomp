// license:BSD-3-Clause
// copyright-holders:Ariane Fugmann
//
// The link between cabinets (Cruis'n USA: 2, Cruis'n World and Off Road Challenge: up to 4).
//
// The games talk to each other over a bus of twelve lines that all cabinets share (I/O 997000 data, 997001 the output
// enables; MAME's midvunit.cpp has the bus as a stub). A cabinet bit-bangs its protocol on it with the timing of the
// processors themselves, so the bus cannot be carried between two PCs. This is Ariane Fugmann's ("SailorSat") device
// from her MAME branch midvunit_comm_0277 (src/mame/midway/midvunit_comm.cpp, 1 August 2025, not merged into MAME): it
// answers the game as the other cabinets would and exchanges whole packets with them instead. The three games'
// protocol parts are her code as it is (vunit_comm.cpp says what was changed for this program); the transport is ours:
// one cabinet hosts a room and passes every packet on to the others, the others join it (TCP).
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include "machine/link_smooth.h"
#include "net/arrival.h"
#include "net/chat.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

class VunitComm
{
public:
	VunitComm();
	~VunitComm();

	// the machine
	std::function<uint32_t()> cpu_pc;            // (for the log)
	std::function<void(int, int)> cpu_irq;       // an interrupt line of the main CPU (line, state)
	std::function<uint32_t()> dsw_read;          // the DIP switches
	bool framesync = false;                      // wait for the other cabinets' packets (the same picture on all; not for Off Road Challenge)
	bool smooth = false;                         // the other cabinets' cars evenly between their packets (machine/link_smooth.h; Cruis'n USA, Cruis'n World; Cruis'n Exotica's master reads it, MidZeus2::fw_master_answer)
	void set_linktype(uint8_t linktype);         // 1 Cruis'n USA, 2 Cruis'n World, 3 Off Road Challenge
	void reset();
	uint32_t data_r();                           // 997000
	void data_w(uint32_t data);
	uint32_t flags_r();                          // 997001
	void flags_w(uint32_t data);

	// the room: host listens on `port` and passes packets on; a guest connects to `address`:`port`
	bool start(bool host, const std::string &address, int port, std::string &error);
	void stop();
	bool active() const { return m_mode != 0; }
	void poll() { check_sockets(); }   // (once a frame: guests are taken in and the local network's question answered also while the game does not touch the link)
	bool linked() const { return m_rx_state == 2 && m_tx_state == 2; }
	int peers() const { return int(m_peers.size()); }
	int link_id() const { return m_linkid; }     // the cabinet number the game has taken (0: none yet)
	// What the connection is like right now, for the notices over the game and the logs: the worst of the connected
	// cabinets. ping_ms -1: not measured (no datagram comes back); silent_ms: since anything last arrived.
	struct Status { int peers = 0, ping_ms = -1, loss_percent = 0, silent_ms = 0; bool datagrams = false; };
	Status status() const;
	// The host gives every guest its cabinet number when it connects (the lowest that is free, 2 up to room_cabinets)
	// and tells it how many cabinets the room has; a guest beyond that is turned away. A guest reads both here once it
	// is connected (0: not told yet) - before its game starts, because the games read their DIP switches at the start.
	int room_cabinets = 2;                       // (host) 2..4
	int assigned_cabinet() const { return m_assigned; }
	int assigned_cabinets() const { return m_assigned_cabinets; }
	// One start for all (an online room, main_win.cpp's room_start_tick): each game says when it is ready - its attract
	// mode runs -, the host gives the word once every game of the room has said so, and all press START on it.
	int start_players = 0;                       // (host) the players the room had, the host among them
	int start_unready() const;                   // (host) the connected games that have not said they are ready
	void start_ready();                          // this game is ready
	bool start_word() const { return m_go; }     // the word has been given
	void start_now();                            // (host) the word without waiting any longer
	// One choice for all (an online room, main_win.cpp's room_pick_tick): each game says where its player is, the host draws
	// whose choice counts.
	bool one_choice = false;                     // (host) the room chooses so
	bool pick_ready() const;                     // there are other games, and all of them know this
	void pick_tell(int s, uint8_t wheel = 0x80); // this game: 0 not at the selection, 1 at it, 2 its player has chosen, with the wheel there
	void pick_count(int &chosen, int &all) const;
	void pick_decide(bool own = false);          // (host) the word, by lot among those who have chosen; own: every choice counts, for its player
	int pick_word() { const int w = m_pick_word; m_pick_word = 0; return w; }   // 1 another player's choice counts, 2 this one's; once
	uint8_t pick_wheel() const { return m_pick_wheel; }   // ... and the wheel of the one whose choice counts
	uint64_t frames_in = 0, frames_out = 0;
	size_t waiting() const { return m_pend[0].size() + m_pend[1].size() + m_pend[2].size() + m_pend[3].size(); }   // packets the game has not read yet
	// Whole packets as they are, for a game whose link is not this bus (Cruis'n Exotica's FireWire, machine/midzeus2.cpp):
	// raw_send goes to every other cabinet of the room (the host passes it on), raw_recv takes the next that arrived.
	// Up to 0x300 bytes; the first byte must not be FE or FF (the transport's own).
	void raw_send(const uint8_t *data, size_t n);
	bool raw_recv(std::array<uint8_t, 0x300> &out);
	// (host) rooms on the local network are found by a broadcast to the room's port (UDP): whoever gets `lan_question`
	// there answers `lan_reply` (net/room.h makes both; empty: no answer)
	std::string lan_question, lan_reply;
	// The game's revision ("world-1.3"): the host tells every guest its own when the guest connects, and a guest whose
	// revision is another one says so (main_win.cpp's link_notice_tick) - two revisions of a game do not race each other
	// (24 December 2026: a room's host on Cruis'n World 2.4 and a guest on 1.3; the host's game started anew). Empty: not said.
	std::string game_version;
	std::string player_name;         // this player's, for the chat
	bool voice = false;              // a room's game: the voice chat goes on over this connection (net/voice.h)
	const std::string &host_version() const { return m_host_version; }   // (guest) "" not told

private:
	uint8_t m_rx_state = 0;
	uint8_t m_tx_state = 0;

	uint8_t m_buffer0[0x300]{};
	uint8_t m_framesync = 0;

	uint8_t m_linktype = 0;
	uint8_t m_linkid = 0;
	uint16_t m_linkstate = 0;

	uint8_t m_link_buffer[0x04][0x0300]{};
	uint16_t m_link_length[0x04]{};
	uint16_t m_link_offset[0x04]{};
	uint8_t m_link_ready[0x04]{};
	uint8_t m_link_alive[0x04]{};

	uint16_t m_data = 0;
	uint8_t m_flags = 0;
	uint8_t m_readcount = 0;
	uint8_t m_intcount = 0;

	uint32_t data_r_crusnusa();
	void data_w_crusnusa(uint32_t data);
	void flags_w_crusnusa(uint32_t data);

	uint32_t data_r_crusnwld();
	void data_w_crusnwld(uint32_t data);
	void flags_w_crusnwld(uint32_t data);

	uint32_t data_r_offroadc();
	void data_w_offroadc(uint32_t data);
	void flags_w_offroadc(uint32_t data);

	uint8_t get_linkcount_crusnwld();
	uint32_t get_linkmask_crusnwld();
	bool get_linkenabled_offroadc();

	void set_linkstate(uint16_t newstate);
	void wait_recv_ready(uint8_t idx);
	void send_vsync(uint8_t state);

	void check_sockets();
	void comm_tick();
	unsigned read_frame(unsigned data_size);
	void send_frame(unsigned data_size);

	// the transport
	struct Peer
	{
		uintptr_t sock; std::vector<uint8_t> in, out; size_t sent; int cabinet;   // (out: packets waiting to go, `sent` bytes of the first already gone)
		std::deque<size_t> out_len;      // the length of each packet in `out`
		// the second way (vunit_comm.cpp, "the second way"): packets as long as their content and numbered, over UDP as well
		bool new_tx = false, new_rx = false;   // this side sends / the other side sends that way from here on
		uint32_t key = 0;                // names the connection in a datagram (the host makes it)
		uint32_t tx_seq = 0, rx_next = 0, rx_high = 0;   // (rx_high: one past the highest number seen)
		struct Unacked { uint32_t seq; std::vector<uint8_t> bytes; double first, sent; int count; bool tcp; };   // (first / last time in a datagram, 0 not yet; how often; given to TCP)
		std::deque<Unacked> unacked;     // sent, not yet known to have arrived: go again with later datagrams
		double rtt = 0;                  // seconds from a datagram to the word that it arrived, smoothed; 0 not measured
		// the ping to show: the shortest such time of the last two seconds (the smoothed one holds the wait of the other
		// game, which looks at its connection once a frame)
		double ping = 0, ping_low = 0, ping_at = 0;
		// ... and the exact one: this side knows when each datagram arrived (net/arrival.h), the other side says in its
		// datagrams how long the newest packet lay there before the datagram went (four bytes after the packets: A5, 1,
		// the time in tenths of a millisecond or FFFF for "not known" - a program from before does not read them and
		// sends none). The time between sending and arrival less that wait is the line's own; shown when there is one.
		double ping_exact = 0;                    // the shortest of this two seconds; 0 none
		double high_arrival = 0; uint32_t high_seq = 0;   // when the datagram with the newest packet arrived (0 not known), and its rx_high
		double heard = 0;                // when anything last arrived from it, either way
		bool chat = false;               // its game has the chat (net/chat.h)
		chat::Limit limit;
		bool voice = false;              // its game has the voice chat (net/voice.h)
		bool picks = false; int pick = 0; uint8_t pick_wheel = 0x80;        // (one choice for all) its game knows it / where its player is
		bool ready = false, ready_told = false;   // (the start for all) it has said it is ready / it was told that this game is
		// how many of this side's datagrams get lost: the other side counts those it gets and says so in each of its own
		uint32_t dgrams_out = 0, dgrams_in = 0;
		uint32_t loss_out = 0, loss_got = 0; double loss_at = 0, loss = 0;   // (the counts when the share was last worked out; the share 0..1)
		std::map<uint32_t, std::array<uint8_t, 0x300>> held;   // arrived by UDP before the ones in front of them
		uint32_t udp_ip = 0; uint16_t udp_port = 0;   // where the other side's datagrams come from (network order), 0 not known yet
		double udp_heard = 0, udp_sent = 0;
		bool ack_due = false;
	};
	int m_mode = 0;              // 0 off, 1 host, 2 guest
	std::string m_address;
	int m_port = 0;
	uintptr_t m_listen = ~uintptr_t(0);
	uintptr_t m_udp = ~uintptr_t(0);
	std::vector<Peer> m_peers;
	// (host) connections taken in and not yet a cabinet: for a fifth of a second it is looked at whether the other side
	// is a launcher asking for the waiting room ("HELLO|" - the room is closed while the game runs): that one is told
	// "INGAME" and let go, and never counts as a player
	struct Arriving { uintptr_t sock; double since; std::string who; };
	std::vector<Arriving> m_arriving;
	double m_ingame_said = 0;
	std::string m_host_version;
	std::deque<std::array<uint8_t, 0x300>> m_rxq;
	double m_next_try = 0;
	int m_tries = 0;                 // (guest) attempts to reach the host since the last connection
	// The connection's state for network.log, a line every ten seconds while cabinets are connected: packets in and out,
	// the longest pause between two arriving packets, packets not sent because the other side did not take them.
	double m_stat_next = 0, m_stat_last_rx = 0, m_stat_gap = 0;
	uint64_t m_stat_in = 0, m_stat_out = 0, m_stat_vsync = 0, m_stat_lost = 0;
	// A test's stand-in for a connection over the internet (environment VUNITCOMM_LAG=<milliseconds>): what arrives is
	// handed to the game that much later.
	// the packets of each cabinet that the game has not read yet (recv_begin in vunit_comm.cpp)
	static constexpr size_t kPendMost = 240;
	std::deque<std::array<uint8_t, 0x300>> m_pend[4];
	uint64_t m_stat_given = 0, m_stat_again = 0, m_stat_overrun = 0, m_stat_joined = 0;
	static bool join_packets(const std::array<uint8_t, 0x300> &first, std::array<uint8_t, 0x300> &later, size_t most);
	void recv_begin(uint8_t idx);
	LinkSmooth m_smooth[4];                  // (one for each other cabinet)
	std::vector<uint8_t> m_smooth_out;
	uint64_t m_stat_smooth = 0;              // reads that went through it
	double m_lag = 0, m_burst = 0;
	std::deque<std::pair<double, std::array<uint8_t, 0x300>>> m_lagq;
	int m_assigned = 0, m_assigned_cabinets = 0;
	bool m_ready = false, m_go = false;      // (the start for all)
	int m_pick = 0, m_pick_word = 0, m_pick_chosen = 0, m_pick_all = 0;   // (one choice for all; the last two: a guest's, from the host)
	uint8_t m_pick_wheel = 0x80, m_pick_own_wheel = 0x80;
	void pick_counts();
	bool send_to(Peer &p, const uint8_t *data, size_t n);
	// the second way
	bool m_new = true, m_udp_on = true;      // (tests: VUNITCOMM_OLD=1 the connection as before 22 December 2026, VUNITCOMM_UDP=0 without the datagrams)
	bool udp_up(const Peer &p) const;
	void udp_flush(Peer &p);
	void to_tcp(Peer &p, bool all);
	static bool udp_due(const Peer &p, const Peer::Unacked &u, double t);
	void udp_in(const uint8_t *d, int n, uint32_t ip, uint16_t port, double arrived);   // (arrived: when, 0 not known)
	DatagramReader m_reader;                 // (reads m_udp on a thread of its own: each datagram with the moment it arrived)
	std::vector<DatagramReader::Datagram> m_read;
	void take(size_t i, const std::array<uint8_t, 0x300> &f);
	void accept_seq(size_t i, uint32_t seq, const std::array<uint8_t, 0x300> &f, bool tcp);
	uint64_t m_stat_udp_first = 0, m_stat_tcp_first = 0, m_stat_dgram_in = 0, m_stat_dgram_out = 0, m_stat_bytes = 0;
	// A test's stand-in for a bad line (VUNITCOMM_NET=<delay ms>,<jitter ms>,<loss percent>), at the receiving side: a
	// datagram is lost with that chance, else late by the delay and a random share of the jitter (so they change places);
	// what TCP brings is late the same way but stays in order, and with that chance it and all behind it wait 300 ms more
	// (the least Windows waits before it sends a lost segment again).
	double m_net_delay = 0, m_net_jitter = 0, m_net_loss = 0;
	uint32_t m_rng = 0x2545F491u;
	double net_rand();
	struct Late { double due; uintptr_t sock; uint32_t ip; uint16_t port; std::vector<uint8_t> bytes; };
	std::deque<Late> m_late_tcp;
	std::vector<Late> m_late_udp;
	std::map<uintptr_t, double> m_tcp_due;
	void drop(size_t i);
	void chat_out();
	void voice_line();
};

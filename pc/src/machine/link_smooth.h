// MidV Recomp
// The other cabinets' cars between their packets (Cruis'n USA, Cruis'n World, Cruis'n Exotica).
//
// A cabinet sends each car it drives once a frame of its game (COMMQ.ASM, SEND_CAR_POS: place, matrix, heading, speed),
// and the game that reads it puts the car there (DECODE_CAR_UPDATE). It moves the car by nothing else (COMMDRNE.ASM,
// OM_DRONE: "TEST FOR NO UPDATE" does nothing). On the cabinets' cable a packet came every frame; over the internet
// several come together and then none, so the car stands and jumps: on a line with 50 ms, 30 ms jitter and 2 % loss
// its step was wrong by more than a metre in 57 of 100 frames (23 December 2026).
//
// So the game no longer reads the cars as they arrive. Each read gets every car of the other cabinet once, at one
// moment of that game's time that runs on evenly, a little behind the newest packet (one and a half to three frames,
// by how unevenly the packets come): between two packets the car is between their places, past the newest it drives
// on by its last step and turn, for half a second at most. What a late packet corrects is spread over the next
// frames. Everything else in the packets passes as it is, in its order. (Tried and not enough: the packets as they
// are and a packet made here only for a read without one - after a pause several packets come at once, and the car
// jumps to the newest; 10 to 27 of 100 frames on the worst line.)
//
// The cars are found in a packet by their form (a known first byte, and nine numbers behind the place that are a
// rotation), not by reading the list of messages: Cruis'n World's list is not known. A car that is missing in a
// packet is no longer the other cabinet's (it sends each of its cars every frame) and is left where it was shown
// last: this game drives it from there. A car in this game's own packets is this game's.
//
// Cruis'n Exotica (23 December 2026) sends the same message in words of its own numbers (the kind 10Ch the player's
// car, 10Eh a computer car and its number; the place, the matrix, CARYROT, CARTURN, CARVROT, CARSPEED; five more
// words), a slave in the block the master asks for once a picture (machine/midzeus2.cpp, fw_master_answer). The master
// gives its game, and passes on to the other slaves, one block a picture made here: `read_words`. Measured on the
// master with 80 ms, 60 ms jitter and 5 % loss: the other player's car stood in 30 of 100 pictures and its step
// changed by more than half in 81.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <vector>

class LinkSmooth
{
public:
	// `game`: 1 Cruis'n USA, 2 Cruis'n World, 4 Cruis'n Exotica (read_words). False for a game whose cars are not known
	// here (3, Off Road Challenge: its packets carry no places).
	bool set_game(int game);
	void reset();
	// One read of the game. `q`: the cabinet's packets that have arrived, oldest first (0x300 bytes each, the length
	// in the last two). `out` gets the messages for the game, `most` bytes at most. Returns how many packets of `q`
	// were used up; -1 when the first is not a packet of messages (then nothing was changed and the caller goes on
	// as without this).
	int read(const std::deque<std::array<uint8_t, 0x300>> &q, std::vector<uint8_t> &out, size_t most);
	// The same for Cruis'n Exotica. `blocks`: the words of the slave's blocks that have arrived, oldest first; `out`
	// gets the words of one block for the game, `most` at most: the blocks' messages in their order, each car once at
	// the place of the first. Returns how many blocks were used up (none: `out` holds the cars alone); -1 for
	// another game.
	int read_words(const std::vector<std::vector<uint32_t>> &blocks, std::vector<uint32_t> &out, size_t most);
	// a packet this game sends: the cars in it are this game's
	void sent(const uint8_t *data, size_t n);
	// for the log: reads with a car past its newest packet, the furthest in frames, cars left out for lack of room,
	// frames behind the newest packet at the moment
	uint64_t stat_ahead = 0, stat_left_out = 0;
	double stat_ahead_most = 0, stat_behind = 0;

private:
	struct Sample
	{
		double n = 0;                 // the packet's number: the other game's frame
		double p[3]{};                // place
		double m[9]{};                // matrix
		double yrot = 0, turn = 0, vrot = 0, speed = 0;
		std::array<uint8_t, 96> bytes{};   // the message as it came
	};
	struct Track
	{
		std::deque<Sample> s;
		double err[3]{};              // what is still to be corrected, added to the place
		bool shown = false;           // the game got this car at the last read
		bool fresh = false;           // first heard of in this read
	};
	int m_head = 0, m_size = 0;       // bytes before the place (the kind, the car's number); the message's length
	bool m_words = false;             // Cruis'n Exotica: words of four bytes, the numbers as the TMS320C3x has them
	uint8_t m_kinds[4]{};
	std::map<uint32_t, Track> m_tracks;
	double m_n = 0, m_t = 0, m_jitter = 0;
	bool m_running = false;
	size_t m_next = 0;                // where the cars after the player's begin when not all fit
	size_t find(const uint8_t *data, size_t n, size_t from) const;
	uint32_t key(const uint8_t *m) const;
	static bool pose(const Track &t, double at, Sample &out);
	int take(const std::vector<std::pair<const uint8_t *, size_t>> &datas, std::vector<uint8_t> &out, size_t most);
	void write(const Sample &s, const double err[3], std::vector<uint8_t> &out) const;
};

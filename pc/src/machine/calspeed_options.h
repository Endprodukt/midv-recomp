// California Speed's operator options (GAME OPTIONS and COIN OPTIONS of its service menu) as the board's CMOS keeps them,
// for the launcher's Game page and the game program, which writes the launcher's values into the save at each start.
//
// The game (2.1a) keeps its adjustments in one record of 0x5C bytes (RAM copy at 80485978, read by 8007B648): in the CMOS
// at word 0 and again at word 100 (a backup), one byte per 32-bit word, with a Hamming code over it (8007D04C): positions
// 0..99, 0 the parity of all, the powers of two the parity of the positions that have that bit, the data bytes in the
// other positions in order. An adjustment (8007BA24, its table at 800EE328) is a run of nibbles of the record, the record
// read as one little-endian number: adjustment 20 (nibbles 59..66) the coin options, 22 (nibbles 75..82) the game
// options, each a word of bit fields. The menus' tables (800EC640 game, 800EC8C4 coin) name each field with a byte before
// its title, the field's first bit times 8 plus its width ("D" = 44h: bits 8..11, Unit Number for Link), and mark the
// factory value with a "*".
#pragma once

#include <cstdint>
#include <cstddef>
#include <array>

namespace calspeed_options {

constexpr int kRecordBytes = 0x5c, kPrimary = 0, kBackup = 100;
constexpr int kCoinAdj = 20, kGameAdj = 22;

struct Option
{
	const char *key;     // the ini's name ([adjustments_calspeed])
	const char *label;
	const char *help;
	int adj, shift, width, def;
	const char *const *choices;
	int count;           // (choices of the field)
};

inline const Option *options(int &n)
{
	static const char *const no_yes[] = {"No", "Yes"};
	static const char *const difficulty[] = {"1 Easiest", "2 Easier", "3 Medium", "4 Medium Hard", "5 Harder", "6 Hardest"};
	static const char *const language[] = {"English", "Japanese"};
	static const char *const movie[] = {"Mom and Apple Pie", "Spicy"};
	static const char *const speed[] = {"MPH", "KPH"};
	static const char *const unit[] = {"Unassigned", "Car 1", "Car 2", "Car 3", "Car 4", "Car 5", "Car 6", "Car 7", "Car 8"};
	static const char *const feedback[] = {"1 Weakest", "2 Weaker", "3 Weak", "4 Medium", "5 Strong", "6 Stronger", "7 Strongest"};
	static const char *const autoclear[] = {"Off", "After 500 games", "After 1000 games", "After 2500 games", "After 5000 games"};
	static const char *const contest[] = {"Disabled", "Enabled"};
	static const char *const coins[] = {"1 Coin", "2 Coins", "3 Coins", "4 Coins", "5 Coins", "6 Coins", "7 Coins", "8 Coins", "9 Coins", "10 Coins"};
	static const char *const bonus[] = {"None", "2 coins give 1", "3 coins give 1", "3 coins give 2", "4 coins give 1", "4 coins give 2",
		"5 coins give 1", "5 coins give 2", "5 coins give 3", "6 coins give 1", "6 coins give 2", "6 coins give 3", "7 coins give 1",
		"7 coins give 2", "7 coins give 3", "7 coins give 4", "8 coins give 1", "8 coins give 2", "8 coins give 3", "8 coins give 4",
		"9 coins give 1", "9 coins give 2", "9 coins give 3", "9 coins give 4", "9 coins give 5", "10 coins give 1", "10 coins give 2",
		"10 coins give 3", "10 coins give 4", "10 coins give 5"};
	static const Option t[] = {
		{"free_play", "Free play", "No coins needed.", kCoinAdj, 0, 1, 0, no_yes, 2},
		{"cost_start", "Game cost to start", "", kCoinAdj, 5, 4, 2, coins, 10},
		{"cost_continue", "Game cost to continue", "", kCoinAdj, 1, 4, 2, coins, 10},
		{"bonus", "Bonus for quantity buy-in", "", kCoinAdj, 9, 5, 0, bonus, 30},
		{"first_place_free", "1st place awards free game", "", kCoinAdj, 14, 1, 1, no_yes, 2},
		{"linked_winner_free", "Winner of linked play wins free game", "", kCoinAdj, 15, 1, 0, no_yes, 2},
		{"difficulty", "Game difficulty", "", kGameAdj, 0, 3, 2, difficulty, 6},
		{"people", "People", "The people at the roadside.", kGameAdj, 3, 1, 1, no_yes, 2},
		{"girls", "Start & finish girls", "", kGameAdj, 4, 1, 1, no_yes, 2},
		{"language", "Language", "", kGameAdj, 5, 1, 0, language, 2},
		{"movie", "Do-The-State movie", "The film after a drive through the whole state.", kGameAdj, 6, 1, 1, movie, 2},
		{"speed_display", "Speed display", "", kGameAdj, 7, 1, 0, speed, 2},
		{"steering_feedback", "Steering feedback", "The strength of the wheel's motor as the game drives it (the game's own setting; "
		 "the force feedback page scales it further).", kGameAdj, 12, 3, 3, feedback, 7},
		{"auto_clear", "Auto-clear highscores", "", kGameAdj, 15, 3, 2, autoclear, 5},
		{"contest", "Contest display", "The 1998 sweepstakes screens in the attract mode.", kGameAdj, 18, 1, 1, contest, 2},
		{"link_unit", "Unit number for link", "The car this cabinet is in a linked race. Linked play sets it by itself (the "
		 "cabinet number of the room); this value is for a game without a link.", kGameAdj, 8, 4, 0, unit, 9},
	};
	n = int(sizeof(t) / sizeof(t[0]));
	return t;
}

// the record's size with its parity bytes, as 8007B260 counts it (0x5C bytes: 100 words)
inline int record_words(int bytes)
{
	int v = 1, a = bytes + 1;
	while (v < a) { a++; v <<= 1; }
	return a;
}

// reads the record of `bytes` at CMOS word `start` (each word's low byte); false when its parity does not hold
// (rush_options.h: the same code over records of other sizes)
inline bool decode_bytes(const uint32_t *cmos, int start, uint8_t *out, int bytes)
{
	const int total = record_words(bytes);
	uint8_t synd[9] = {};   // (Rush 2049's record has 135 places: one bit more)
	int k = 0;
	for (int s = 1; s < total; s++)
		if (s & (s - 1)) out[k++] = uint8_t(cmos[start + s]);
	for (int s = 0; s < total; s++)
	{
		const uint8_t b = uint8_t(cmos[start + s]);
		synd[0] ^= b;
		for (int bit = 0; bit < 8; bit++) if (s & (1 << bit)) synd[bit + 1] ^= b;
	}
	for (uint8_t x : synd) if (x) return false;
	return true;
}
inline bool decode(const uint32_t *cmos, int start, std::array<uint8_t, kRecordBytes> &out) { return decode_bytes(cmos, start, out.data(), kRecordBytes); }

// writes the record with its parity at CMOS word `start` (the other bits of the words as they were)
inline void encode_bytes(uint32_t *cmos, int start, const uint8_t *in, int bytes)
{
	const int total = record_words(bytes);
	uint8_t pos[256] = {};
	int k = 0;
	for (int s = 1; s < total; s++)
		if (s & (s - 1)) pos[s] = in[k++];
	for (int bit = 1; bit < total; bit <<= 1)
	{
		uint8_t x = 0;
		for (int s = 1; s < total; s++) if ((s & bit) && s != bit) x ^= pos[s];
		pos[bit] = x;
	}
	uint8_t all = 0;
	for (int s = 1; s < total; s++) all ^= pos[s];
	pos[0] = all;
	for (int s = 0; s < total; s++) cmos[start + s] = (cmos[start + s] & 0xffffff00u) | pos[s];
}
inline void encode(uint32_t *cmos, int start, const std::array<uint8_t, kRecordBytes> &in) { encode_bytes(cmos, start, in.data(), kRecordBytes); }

// adjustment 20 / 22 of the record: nibbles 59 / 75, 8 of them, the record read as one little-endian number
inline int adj_nibble(int adj) { return adj == kCoinAdj ? 59 : 75; }
inline uint32_t get_nibbles(const uint8_t *r, int nibble)
{
	uint32_t v = 0;
	for (int i = 7; i >= 0; i--)
	{
		const int o = nibble + i;
		v = (v << 4) | uint32_t((o & 1) ? r[o >> 1] >> 4 : r[o >> 1] & 0xf);
	}
	return v;
}
inline void set_nibbles(uint8_t *r, int nibble, uint32_t v)
{
	for (int i = 0; i < 8; i++)
	{
		const int o = nibble + i;
		const uint8_t n = uint8_t((v >> (4 * i)) & 0xf);
		uint8_t &b = r[o >> 1];
		b = (o & 1) ? uint8_t((b & 0x0f) | (n << 4)) : uint8_t((b & 0xf0) | n);
	}
}
inline uint32_t get_adj(const std::array<uint8_t, kRecordBytes> &r, int adj) { return get_nibbles(r.data(), adj_nibble(adj)); }
inline void set_adj(std::array<uint8_t, kRecordBytes> &r, int adj, uint32_t v) { set_nibbles(r.data(), adj_nibble(adj), v); }

inline int field(uint32_t word, const Option &o) { return int((word >> o.shift) & ((1u << o.width) - 1)); }
inline uint32_t with_field(uint32_t word, const Option &o, int v)
{
	const uint32_t m = ((1u << o.width) - 1) << o.shift;
	return (word & ~m) | ((uint32_t(v) << o.shift) & m);
}

// the save's record (primary, else the backup); false when neither holds
inline bool read_record(const uint32_t *cmos, std::array<uint8_t, kRecordBytes> &r)
{
	return decode(cmos, kPrimary, r) || decode(cmos, kBackup, r);
}
inline void write_record(uint32_t *cmos, const std::array<uint8_t, kRecordBytes> &r)
{
	encode(cmos, kPrimary, r);
	encode(cmos, kBackup, r);
}

// the options `get(key, value)` names into the save's record (both copies); false when the save has no record yet (a
// first start: the game makes it with its factory values, the options go in at the start after)
template <class Get> inline bool apply(uint32_t *cmos, Get get)
{
	std::array<uint8_t, kRecordBytes> r{};
	if (!read_record(cmos, r)) return false;
	uint32_t word[2] = {get_adj(r, kCoinAdj), get_adj(r, kGameAdj)};
	int n = 0;
	const Option *t = options(n);
	for (int i = 0; i < n; i++)
	{
		int v = 0;
		if (get(t[i].key, v) && v >= 0 && v < t[i].count) { uint32_t &w = word[t[i].adj == kCoinAdj ? 0 : 1]; w = with_field(w, t[i], v); }
	}
	set_adj(r, kCoinAdj, word[0]);
	set_adj(r, kGameAdj, word[1]);
	write_record(cmos, r);
	return true;
}

} // namespace calspeed_options

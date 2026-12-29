// The operator adjustments of CART Fury Championship Racing (1.00) as the game keeps them: for the launcher's Game page and
// the game program, which gives the game the launcher's values at each start.
//
// The game holds its memory of settings, audits and records as an image of the timekeeper's bytes (kImage in its RAM; what
// it changes there is marked and goes into the chip within a few frames, and copies go to the disk's CMOS1.FMT to
// CMOS3.FMT). At byte kAt lie the 74 adjustments, a word each, and behind them their check sum: the CRC of the Unix
// command cksum over them. The numbers are those of the service menu's own list (80112F18) and of the table with the
// smallest, largest and factory values (80244538): 0 free play, 1 to 47 the pricing, 48 to 56 and 64 / 65 the game's, 57 to
// 63 the calibration of the wheel and the pedals, 67 whether they are calibrated.
#pragma once

#include <cstdint>

#include "calspeed_options.h"

namespace cartfury_options {

constexpr int kCount = 74, kAt = 0xf50, kFreePlay = 0, kLinkNumber = 65, kCalibrated = 67;
// the image in the game's memory (byte 0 of the timekeeper), a byte for each of its bytes that is to be written, whether
// there are any, and the first and the last of them (800091E4, 80008BB0)
constexpr uint32_t kImage = 0x8002D8C8, kMarks = 0x800358C8, kMarked = 0x8002ACCC, kMarkFirst = 0x8002ACD0, kMarkLast = 0x8002ACD4;
constexpr int kBegin = 0x800, kEnd = 0x7ff0;   // (the bytes the game uses; the clock behind them)

// an option: the adjustment's number, and its value for a choice: shift + width * choice
using Option = calspeed_options::Option;

inline const Option *options(int &n)
{
	static const char *const no_yes[] = {"No", "Yes"};
	static const char *const cabinet[] = {"1", "2", "3", "4"};
	static const char *const difficulty[] = {"Easiest", "Easy", "Normal", "Hard", "Hardest"};
	static const char *const linked[] = {"Off", "Two players", "Three players", "Four players"};
	static const char *const seconds[] = {"40", "41", "42", "43", "44", "45", "46", "47", "48", "49", "50", "51", "52", "53", "54",
		"55", "56", "57", "58", "59", "60"};
	static const char *const units[] = {"Miles per hour", "Kilometers per hour"};
	static const char *const language[] = {"English", "Spanish"};
	static const char *const force[] = {"Very light", "Light", "Normal", "Heavy", "Very heavy"};
	static const char *const volume[] = {"Off", "10 %", "20 %", "30 %", "40 %", "50 %", "60 %", "70 %", "80 %", "90 %", "100 %"};
	static const Option t[] = {
		{"free_play", "Free play", "No coins needed.", kFreePlay, 0, 1, 1, no_yes, 2},
		{"link_number", "Game link number", "This cabinet's number among linked ones: every cabinet of a link needs its own. Linked play "
			"sets it by itself (the cabinet number of the room); this value is for a game without a link.", kLinkNumber, 1, 1, 0, cabinet, 4},
		{"difficulty", "Game difficulty", "", 48, 0, 1, 2, difficulty, 5},
		{"start_time", "Game start time", "The seconds on the clock at the start.", 51, 40, 1, 10, seconds, 21},
		{"wheel_strength", "Wheel strength", "The strength of the wheel's motor as the game drives it (the game's own setting; the force "
			"feedback page scales it further).", 55, 0, 1, 2, force, 5},
		{"units", "Speedometer", "", 53, 0, 1, 0, units, 2},
		{"language", "Announcer language", "", 54, 0, 1, 0, language, 2},
		{"attract_volume", "Attract mode volume", "", 64, 0, 25, 4, volume, 11},
		{"trophy_girls", "Trophy girls", "", 52, 0, 1, 1, no_yes, 2},
		{"first_free", "First place wins a free game", "In a game without other cabinets.", 49, 0, 1, 1, no_yes, 2},
		{"link_first_free", "Linked first place wins a free game", "From how many linked players on.", 50, 0, 1, 0, linked, 4},
	};
	n = int(sizeof(t) / sizeof(t[0]));
	return t;
}

inline uint32_t check(const uint32_t *v)
{
	uint32_t c = 0;
	auto put = [&c](uint32_t byte) {
		c ^= byte << 24;
		for (int bit = 0; bit < 8; bit++) c = (c << 1) ^ (c >> 31 ? 0x04c11db7u : 0u);
	};
	for (int i = 0; i < 4 * kCount; i++) put(v[i / 4] >> (8 * (i & 3)) & 0xff);
	for (int n = 4 * kCount; n; n >>= 8) put(uint32_t(n) & 0xff);
	return ~c;
}

// the adjustments of a save (the timekeeper's words) and their check sum; false: it has none
inline bool read(const uint32_t *cmos, uint32_t (&v)[kCount + 1])
{
	for (int i = 0; i <= kCount; i++) v[i] = cmos[kAt / 4 + i];
	return check(v) == v[kCount];
}

// the choice that stands for an adjustment's value, the nearest one
inline int choice(const uint32_t (&v)[kCount + 1], const Option &o)
{
	const int c = (int(v[o.adj]) - o.shift + o.width / 2) / o.width;
	return c < 0 || c >= o.count ? o.def : c;
}

// What the PC version changes. A first start (no save yet): the operator's factory values - the disk was copied from a
// cabinet in use, whose own it would take. Always: the launcher's values, and the calibration of the wheel and the pedals
// to what the input layer delivers.
template <class Get>
void apply(uint32_t (&v)[kCount + 1], bool first, Get &&get)
{
	int n = 0;
	const Option *t = options(n);
	for (int i = 0; i < n; i++)
	{
		int c = t[i].def;
		if (!get(t[i].key, c)) { if (!first) continue; }
		else if (c < 0 || c >= t[i].count) continue;
		v[t[i].adj] = uint32_t(t[i].shift + t[i].width * c);
	}
	// (57 / 58 / 59 the wheel at the left, at the right and in the middle; 60 / 61 the gas pressed and let go; 62 / 63 the brake)
	static const uint32_t calibration[7] = {0x10, 0xf0, 0x80, 0xfa, 0x04, 0xfa, 0x04};
	for (int i = 0; i < 7; i++) v[57 + i] = calibration[i];
	v[kCalibrated] = 1;
	v[kCount] = check(v);
}

} // namespace cartfury_options

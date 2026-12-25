// San Francisco Rush 2049 (1.04): the timekeeper's memory as the game sets it up itself at a first start (no records, no
// audits), so that a first start needs none - without it the game calibrates the controls and waits 30 seconds on that
// screen - with two changes: the wheel and the pedals are calibrated to what the input layer delivers, and free play is
// on (a PC has no coin slot; as in the other games).
//
// The operator's record at byte 0 and its copy behind it are machine/rush2049_options.h's. Its first three bytes and its
// last four are what the game puts there (the same at every first start); behind the copies the game's counters, zeros
// up to byte 552; the rest is FF up to the clock in the last 16 bytes, which is the board's. The calibration in the
// record, the A/D converter's 10 bits (an input's byte times 4), four nibbles each, the smallest values of three pedals
// and the wheel and then the largest: the game takes off three at the top and adds one or two at the bottom of what it
// has seen.
//
//   nibbles 191, 195, 199, 203   smallest   001 001 001 042
//   nibbles 207, 211, 215, 219   largest    3F9 3F9 3F9 3BD
#pragma once

#include <cstring>

#include "rush2049_options.h"

namespace rush2049_nvram {

constexpr int kSmallest = 191, kLargest = 207, kCounters = 2 * rush2049_options::kCopy, kCountersEnd = 553, kClock = 0x7ff0;

inline uint32_t get16(const uint8_t *rec, int nibble) { return calspeed_options::get_nibbles(rec, nibble) & 0xffffu; }
inline void set16(uint8_t *rec, int nibble, uint32_t v)
{
	calspeed_options::set_nibbles(rec, nibble, (calspeed_options::get_nibbles(rec, nibble) & 0xffff0000u) | (v & 0xffffu));
}

// the calibration into the save's record (both copies); false when the save has no record
inline bool calibrate(uint32_t *cmos)
{
	static const uint16_t smallest[4] = {0x001, 0x001, 0x001, 0x042}, largest[4] = {0x3f9, 0x3f9, 0x3f9, 0x3bd};
	uint8_t rec[rush2049_options::kBytes] = {};
	uint32_t word[rush2049_options::kWords] = {};
	if (!rush2049_options::read(cmos, rec, word)) return false;
	bool same = true;
	for (int i = 0; i < 4; i++) same = same && get16(rec, kSmallest + 4 * i) == smallest[i] && get16(rec, kLargest + 4 * i) == largest[i];
	if (same) return true;
	for (int i = 0; i < 4; i++) { set16(rec, kSmallest + 4 * i, smallest[i]); set16(rec, kLargest + 4 * i, largest[i]); }
	rush2049_options::write(cmos, rec);
	return true;
}

inline void fill_default(uint32_t *cmos)
{
	uint8_t *bytes = reinterpret_cast<uint8_t *>(cmos);
	std::memset(bytes, 0x00, size_t(kCountersEnd));
	std::memset(bytes + kCountersEnd, 0xff, size_t(kClock - kCountersEnd));
	uint8_t rec[rush2049_options::kBytes] = {};
	rec[0] = 0xa0; rec[1] = 0x69; rec[2] = 0x84;
	rec[122] = 0x23; rec[123] = 0x32; rec[124] = 0x48; rec[125] = 0x26;
	calspeed_options::set_nibbles(rec, rush2049_options::kNibble[rush2049_options::kCoin], 0x00000044u);
	calspeed_options::set_nibbles(rec, rush2049_options::kNibble[rush2049_options::kGame], 0x21008954u);
	calspeed_options::set_nibbles(rec, rush2049_options::kNibble[rush2049_options::kTracks], 0x00092490u);
	calspeed_options::set_nibbles(rec, rush2049_options::kNibble[rush2049_options::kLaps], 0x00024924u);
	rush2049_options::write(cmos, rec);
	rush2049_options::apply(cmos, [](const char *key, int &v) { v = 1; return std::strcmp(key, "free_play") == 0; });
	calibrate(cmos);
}

// before a start: a save that is missing or whose record does not add up is replaced by the template, the calibration
// is fixed as in the other games; true when the template was taken
inline bool prepare(uint32_t *cmos)
{
	if (calibrate(cmos)) return false;
	fill_default(cmos);
	return true;
}

} // namespace rush2049_nvram

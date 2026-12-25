// San Francisco Rush (1.06) and San Francisco Rush The Rock (1.2): the CMOS as the games set it up themselves at a first
// start (no records, no audits), so that a first start needs none, with two changes: the wheel and the pedals are
// calibrated to what the input layer delivers, and free play is on (a PC has no coin slot; as in the other games).
//
// Every word of the CMOS holds one byte; the words the game never wrote are FFFFFFFF. The operator's record at word 0 and
// its copy behind it are machine/rush_options.h's; the calibration in it, one byte each for the brake, the accelerator,
// the clutch and the wheel (pot_save / pot_init: settings 3Ah to 3Dh, in The Rock 3Fh to 42h, the smallest values and
// 3Eh to 41h, 43h to 46h, the largest):
//
//   nibbles 153 (The Rock 181)   smallest   00 00 00 10
//   nibbles 161 (The Rock 189)   largest    FF FF FF F0
#pragma once

#include <cstring>

#include "rush_options.h"

struct RushNvRun { uint16_t index, count; uint8_t value; };

inline constexpr RushNvRun kRushNvram[] = {
	{0, 1, 0x09}, {1, 1, 0xFD}, {2, 1, 0x3A}, {3, 1, 0xA0}, {4, 1, 0x22}, {5, 1, 0x00}, {6, 1, 0x82}, {7, 1, 0x00},
	{8, 1, 0x2B}, {9, 7, 0x00}, {16, 1, 0x8B}, {17, 14, 0x00}, {31, 1, 0x20}, {32, 1, 0x9A}, {33, 3, 0x00},
	{36, 1, 0x40}, {37, 1, 0x04}, {38, 6, 0x00}, {44, 1, 0x40}, {45, 1, 0xC3}, {46, 1, 0x11}, {47, 1, 0x00},
	{48, 1, 0x02}, {49, 15, 0x00}, {64, 1, 0xE7}, {65, 19, 0x00}, {84, 3, 0x10}, {87, 1, 0x20}, {88, 1, 0xF1},
	{89, 1, 0x7E}, {90, 1, 0x7F}, {91, 2, 0x0F}, {93, 1, 0x00}, {94, 1, 0x12}, {95, 1, 0x7B}, {96, 1, 0xCE},
	{97, 1, 0x80}, {98, 1, 0x09}, {99, 1, 0xFD}, {100, 1, 0x3A}, {101, 1, 0xA0}, {102, 1, 0x22}, {103, 1, 0x00},
	{104, 1, 0x82}, {105, 1, 0x00}, {106, 1, 0x2B}, {107, 7, 0x00}, {114, 1, 0x8B}, {115, 14, 0x00}, {129, 1, 0x20},
	{130, 1, 0x9A}, {131, 3, 0x00}, {134, 1, 0x40}, {135, 1, 0x04}, {136, 6, 0x00}, {142, 1, 0x40}, {143, 1, 0xC3},
	{144, 1, 0x11}, {145, 1, 0x00}, {146, 1, 0x02}, {147, 15, 0x00}, {162, 1, 0xE7}, {163, 19, 0x00}, {182, 3, 0x10},
	{185, 1, 0x20}, {186, 1, 0xF1}, {187, 1, 0x7E}, {188, 1, 0x7F}, {189, 2, 0x0F}, {191, 1, 0x00}, {192, 1, 0x12},
	{193, 1, 0x7B}, {194, 1, 0xCE}, {195, 1, 0x80}, {196, 1329, 0x00}, {16384, 3424, 0x00}, {21248, 2, 0x00},
	{21250, 2, 0xFF}, {21252, 6, 0x00}, {21258, 5, 0xFF}, {21263, 1, 0x00}, {21264, 1, 0xEF}, {21265, 1, 0xBE},
	{21266, 1, 0xAD}, {21267, 1, 0xDE},
};

inline constexpr RushNvRun kRockNvram[] = {
	{0, 1, 0x42}, {1, 1, 0x03}, {2, 1, 0x7A}, {3, 1, 0xA0}, {4, 1, 0x3E}, {5, 1, 0x00}, {6, 1, 0x82}, {7, 1, 0x00},
	{8, 1, 0x1C}, {9, 7, 0x00}, {16, 1, 0xB6}, {17, 15, 0x00}, {32, 1, 0xFE}, {33, 5, 0x00}, {38, 1, 0x40},
	{39, 1, 0x04}, {40, 6, 0x00}, {46, 1, 0x40}, {47, 1, 0xC1}, {48, 1, 0x11}, {49, 1, 0x00}, {50, 1, 0x42},
	{51, 1, 0xDA}, {52, 1, 0xB6}, {53, 1, 0x0D}, {54, 1, 0x20}, {55, 1, 0x8A}, {56, 1, 0x94}, {57, 2, 0x00},
	{59, 1, 0xB0}, {60, 1, 0x0A}, {61, 3, 0x00}, {64, 1, 0x8D}, {65, 33, 0x00}, {98, 3, 0x10}, {101, 1, 0x20},
	{102, 1, 0xE1}, {103, 2, 0xEF}, {105, 2, 0x0F}, {107, 1, 0x00}, {108, 1, 0xE2}, {109, 1, 0xA0}, {110, 1, 0xE5},
	{111, 1, 0xFB}, {112, 1, 0x42}, {113, 1, 0x03}, {114, 1, 0x7A}, {115, 1, 0xA0}, {116, 1, 0x3E}, {117, 1, 0x00},
	{118, 1, 0x82}, {119, 1, 0x00}, {120, 1, 0x1C}, {121, 7, 0x00}, {128, 1, 0xB6}, {129, 15, 0x00}, {144, 1, 0xFE},
	{145, 5, 0x00}, {150, 1, 0x40}, {151, 1, 0x04}, {152, 6, 0x00}, {158, 1, 0x40}, {159, 1, 0xC1}, {160, 1, 0x11},
	{161, 1, 0x00}, {162, 1, 0x42}, {163, 1, 0xDA}, {164, 1, 0xB6}, {165, 1, 0x0D}, {166, 1, 0x20}, {167, 1, 0x8A},
	{168, 1, 0x94}, {169, 2, 0x00}, {171, 1, 0xB0}, {172, 1, 0x0A}, {173, 3, 0x00}, {176, 1, 0x8D}, {177, 33, 0x00},
	{210, 3, 0x10}, {213, 1, 0x20}, {214, 1, 0xE1}, {215, 2, 0xEF}, {217, 2, 0x0F}, {219, 1, 0x00}, {220, 1, 0xE2},
	{221, 1, 0xA0}, {222, 1, 0xE5}, {223, 1, 0xFB}, {224, 1158, 0x00}, {13248, 11, 0x00}, {13259, 4, 0xFF},
	{13263, 1, 0x00}, {13264, 1, 0xEF}, {13265, 1, 0xBE}, {13266, 1, 0xAD}, {13267, 1, 0xDE}, {16384, 1, 0x0A},
	{16385, 5891, 0x00},
};

namespace rush_nvram {

inline constexpr int kWords = 0x8000;   // (the board's CMOS)

// the calibration into the save's record (both copies); false when the save has no record
inline bool calibrate(uint32_t *cmos, bool rock)
{
	constexpr uint32_t smallest = 0x10000000u, largest = 0xf0ffffffu;
	const rush_options::Layout &l = rush_options::layout(rock);
	const int low = rock ? 181 : 153, high = rock ? 189 : 161;
	uint8_t rec[0x68] = {};
	uint32_t word[rush_options::kWords] = {};
	if (!rush_options::read(cmos, rock, rec, word)) return false;
	if (calspeed_options::get_nibbles(rec, low) == smallest && calspeed_options::get_nibbles(rec, high) == largest) return true;
	calspeed_options::set_nibbles(rec, low, smallest);
	calspeed_options::set_nibbles(rec, high, largest);
	calspeed_options::encode_bytes(cmos, 0, rec, l.bytes);
	calspeed_options::encode_bytes(cmos, calspeed_options::record_words(l.bytes), rec, l.bytes);
	return true;
}

inline void fill_default(uint32_t *cmos, bool rock)
{
	std::memset(cmos, 0xff, size_t(kWords) * 4);
	auto put = [cmos](const RushNvRun &r) { for (int i = 0; i < r.count; i++) cmos[r.index + i] = r.value; };
	if (rock) for (const RushNvRun &r : kRockNvram) put(r);
	else for (const RushNvRun &r : kRushNvram) put(r);
	rush_options::apply(cmos, rock, [](const char *key, int &v) { v = 1; return std::strcmp(key, "free_play") == 0; });
	calibrate(cmos, rock);
}

// before a start: a save that is missing or whose record does not add up is replaced by the template, the calibration
// is fixed as in the other games; true when the template was taken
inline bool prepare(uint32_t *cmos, bool rock)
{
	if (calibrate(cmos, rock)) return false;
	fill_default(cmos, rock);
	return true;
}

} // namespace rush_nvram

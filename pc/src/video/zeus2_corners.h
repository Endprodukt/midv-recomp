// Corners of Cruis'n Exotica's models that did not fit into the 16 bits a coordinate has. Some models reach further than
// 32,767 from their middle; the game's data then holds such a corner 65,536 too far on the other side, and the polygon goes
// right through the track instead of on outwards: the wall in Mars' last tunnel (its entrance gate's corners at -36,271
// became +29,265, GitHub issue 22), spikes at rocks, walls and fences on most tracks. MAME reads them the same 16-bit way.
// Found by drawing all eleven tracks: a model's corners joined along its polygons' edges, each edge taken the short way
// round the 16 bits; listed only where the whole model then fits together (docs/STATUS.md, "corners past 16 bits").
#pragma once

#include <bitset>
#include <cstdint>
#include <unordered_map>

struct Zeus2WrappedCorner { int32_t x, y, z; int8_t dx, dy, dz; };   // d: how many times 65,536 to add

inline constexpr Zeus2WrappedCorner zeus2_wrapped_corners[] = {
	// Mars
	{17924, 2022, -31969, 0, 0, 1}, {-31893, 11169, 5090, 1, 0, 0}, {7967, 15086, 31023, 0, 0, -1}, {29685, 17651, -20755, -1, 0, 0},
	{-31282, -31945, -11830, 1, 1, 0}, {-28998, 32503, -1059, 1, 0, 0}, {-31307, 6542, 4367, 1, 0, 0}, {-12705, -8571, -29226, 0, 0, 1},
	{569, 3288, 24707, 0, 0, -1}, {24614, 4376, 31561, 0, 0, -1}, {29265, -6367, 3460, -1, 0, 0}, {-29263, -6367, 3461, 1, 0, 0},
	{-15809, -30871, 3460, 0, 1, 0}, {0, -30871, 3460, 0, 1, 0}, {15811, -30871, 3461, 0, 1, 0},
	// Sahara
	{-3544, 816, 30692, 0, 0, -1}, {26567, 14586, 24579, 0, 0, -1}, {29567, 3462, 28579, 0, 0, -1}, {10782, 2156, -22930, 0, 0, 1},
	{10192, -814, -32556, 0, 0, 1}, {1676, 2304, -27770, 0, 0, 1}, {22684, 1686, -18682, 0, 0, 1}, {-6538, -8350, 28636, 0, 0, -1},
	{-6796, -4996, 28636, 0, 0, -1}, {-18340, -5872, 30104, 0, 0, -1}, {-7949, 16299, -28925, 0, 0, 1}, {-28808, -12072, -18036, 1, 0, 0},
	{-23374, -3234, -18166, 1, 0, 0}, {-23374, 4406, -19758, 1, 0, 0}, {-24158, 12882, -24530, 1, 0, 0}, {-32302, 8416, -15934, 1, 0, 0},
	{-29806, 8232, -5092, 1, 0, 0}, {-26470, 11242, -6638, 1, 0, 0}, {-31258, 10482, -16808, 1, 0, 0}, {-31540, 6428, -7344, 1, 0, 0},
	{11565, -1390, -22499, 0, 0, 1},
	// India
	{32549, -5100, 13828, -1, 0, 0}, {32549, -4560, 13828, -1, 0, 0}, {28941, -120, 16278, -1, 0, 0}, {7514, 6215, -32308, 0, 0, 1},
	// Tibet
	{29266, 168, 2994, -1, 0, 0}, {32606, -1060, 11756, -1, 0, 0}, {32562, 0, 11756, -1, 0, 0}, {-29028, 0, 12250, 1, 0, 0},
	{30020, -2692, 5922, -1, 0, 0}, {28240, 4468, 1866, -1, 0, 0}, {30020, -3616, 5922, -1, 0, 0}, {30300, 2546, 1994, -1, 0, 0},
	{30382, 4468, 1754, -1, 0, 0}, {30758, 5464, -2654, -1, 0, 0}, {28366, 5464, -3420, -1, 0, 0}, {30958, -1112, 12342, -1, 0, 0},
	{30912, 0, 12342, -1, 0, 0},
	// Las Vegas
	{31730, 764, 7586, -1, 0, 0},
	// Alaska
	{30124, -3216, -1842, -1, 0, 0}, {30824, -20, -1842, -1, 0, 0}, {30824, -7776, -1842, -1, 0, 0}, {30824, -9100, -1842, -1, 0, 0},
	{-30124, -3216, -1840, 1, 0, 0}, {-30824, -7776, -1840, 1, 0, 0}, {-30824, -20, -1840, 1, 0, 0}, {-30824, -9100, -1840, 1, 0, 0},
	{-31816, 0, 18120, 1, 0, 0}, {31336, 0, 19800, -1, 0, 0},
	// Amazon
	{808, 5021, -28666, 0, 0, 1}, {1389, 5166, -18678, 0, 0, 1}, {808, -3165, -28666, 0, 0, 1}, {1389, -3020, -18678, 0, 0, 1},
	{-29672, -714, 12720, 1, 0, 0}, {-10592, -1334, -28810, 0, 0, 1}, {5505, 700, -28810, 0, 0, 1}, {4259, 544, -21647, 0, 0, 1},
	{-10356, -1304, -20846, 0, 0, 1}, {3663, 468, -14753, 0, 0, 1}, {-10040, -1264, -14753, 0, 0, 1},
	// Hong Kong
	{8352, 25036, -3038, 0, -1, 0}, {6452, 27636, 662, 0, -1, 0}, {12906, 28276, 0, 0, -1, 0},
	// Korea
	{6129, 0, -31722, 0, 0, 1}, {6129, 0, -31723, 0, 0, 1},
};

// How many times 65,536 the corner's coordinates are short, nullptr for all others (nearly every one: the filter first)
inline const Zeus2WrappedCorner *zeus2_wrapped_corner(int32_t x, int32_t y, int32_t z)
{
	struct Table
	{
		std::bitset<65536> maybe;
		std::unordered_map<uint64_t, const Zeus2WrappedCorner *> at;
		static uint64_t key(int32_t x, int32_t y, int32_t z) { return uint64_t(uint16_t(x)) << 32 | uint32_t(uint16_t(y)) << 16 | uint16_t(z); }
		static uint16_t hash(int32_t x, int32_t y, int32_t z) { return uint16_t(x + y * 31 + z * 977); }
		Table() { for (const auto &c : zeus2_wrapped_corners) { maybe.set(hash(c.x, c.y, c.z)); at.emplace(key(c.x, c.y, c.z), &c); } }
	};
	static const Table table;
	if (!table.maybe[Table::hash(x, y, z)]) return nullptr;
	const auto it = table.at.find(Table::key(x, y, z));
	return it == table.at.end() ? nullptr : it->second;
}

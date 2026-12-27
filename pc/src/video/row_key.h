#pragma once

#include <cstdint>
#include <cstring>

// The key of a lookup row's 256 values. (Rows with the same key are compared value by value, so the key only has to
// spread them. Four sums side by side, eight bytes a step: Rush changes its NCC table from object to object, some
// hundred keys a frame, and a key made byte by byte was 6 % of the machine's time on a slow processor.)
inline uint64_t row_key(const uint32_t *values)
{
	uint64_t h[4] = {0x9e3779b97f4a7c15ull, 0xc2b2ae3d27d4eb4full, 0x165667b19e3779f9ull, 0x27d4eb2f165667c5ull};
	for (int i = 0; i < 256; i += 8)
		for (int k = 0; k < 4; k++)
		{
			uint64_t w;
			std::memcpy(&w, values + i + 2 * k, 8);
			h[k] = (h[k] ^ w) * 0xff51afd7ed558ccdull;
			h[k] ^= h[k] >> 29;
		}
	uint64_t r = h[0];
	for (int k = 1; k < 4; k++) { r = (r ^ h[k]) * 0x100000001b3ull; r ^= r >> 32; }
	return r | 1;   // (0: no row)
}

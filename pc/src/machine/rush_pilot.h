// A driver for tests of San Francisco Rush and The Rock (calspeed_headless --autopilot, tools/recomp's module run): takes
// the player's car round the track behind the computer's cars, whose way it records, as calspeed_pilot.h does for
// California Speed. Outside a race it presses the gas (the games' START) in turns and holds the wheel where the caller
// wants it: the track selection and the car selection each take what the wheel points at. Testing only.
//
// The cars: game_car, eight records (their size by game); +0 the position (feet; y up), +C the velocity (feet a second).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "machine/rush.h"
#include "machine/seattle.h"

struct RushPilot
{
	struct P { float x, z; };
	std::vector<P> way[8];
	size_t near_at[8] = {};
	int follow = -1, still = 0, backing = 0, outside = 0, choosing = 0;
	bool moved = false;
	uint8_t menu_wheel = 128;
	float err = 0, speed = 0, lead = 0, x = 0, z = 0;

	static float word(Seattle &m, uint32_t va) { const uint32_t w = m.peek32(va & 0x1fffffffu); float f; std::memcpy(&f, &w, 4); return f; }

	void step(Seattle &m)
	{
		SeattleInputs &in = m.inputs;
		const RushAddrs &r = rush_addrs(m.is_rock());
		const uint32_t state = m.rush_state();
		if (!m.racing() || state != rush_state::Race)
		{
			outside++;
			for (int i = 0; i < 8; i++) { way[i].clear(); near_at[i] = 0; }
			follow = -1; still = backing = 0; moved = false;
			choosing = state == rush_state::Car ? choosing + 1 : 0;
			in.analog[7] = m.racing() ? 0x80 : choosing > 110 ? 0x18 : menu_wheel;   // (the gearbox after the car: automatic, to the left)
			in.analog[5] = 0;
			in.analog[4] = state == rush_state::Countdown || state == rush_state::Go ? 0xff : (choosing ? choosing % 100 >= 80 : outside % 130 < 40) ? 0xff : 0;
			return;
		}
		outside = 0;
		const int me = int(m.peek32((r.this_node) & 0x1ffffffcu) >> (8 * (r.this_node & 2)) & 7);
		for (int i = 0; i < 8; i++)
		{
			const uint32_t c = r.game_car + uint32_t(i) * r.game_car_size;
			const P p{ word(m, c), word(m, c + 8) };
			if (!std::isfinite(p.x) || !std::isfinite(p.z)) continue;
			if (i == me) { x = p.x; z = p.z; continue; }
			std::vector<P> &w = way[i];
			if (w.empty() || std::hypot(p.x - w.back().x, p.z - w.back().z) > 12.0f) w.push_back(p);
		}
		const uint32_t mine = r.game_car + uint32_t(me) * r.game_car_size;
		const float vx = word(m, mine + 0xc), vz = word(m, mine + 0x14);
		speed = std::hypot(vx, vz) * 0.6818f;   // (mph)
		// where the car is on each recorded way, and how far that way goes on
		float best = -1;
		int pick = -1;
		for (int i = 0; i < 8; i++)
		{
			std::vector<P> &w = way[i];
			if (i == me || w.size() < 2) continue;
			float d = 1e30f; size_t at = near_at[i];
			for (size_t j = near_at[i]; j < w.size() && j < near_at[i] + 80; j++)
			{
				const float e = std::hypot(w[j].x - x, w[j].z - z);
				if (e < d) { d = e; at = j; }
			}
			near_at[i] = at;
			const float left = float(w.size() - at) * 12.0f - 2.0f * d + (i == follow ? 200.0f : 0.0f);
			if (left > best) { best = left; pick = i; }
		}
		follow = pick; lead = best;
		if (pick < 0) { in.analog[7] = 0x80; in.analog[4] = 0xff; in.analog[5] = 0; return; }
		const std::vector<P> &w = way[pick];
		const size_t to = std::min(w.size() - 1, near_at[pick] + size_t(2 + speed / 14.0f));
		const float tx = w[to].x - x, tz = w[to].z - z;
		// (the car's own front: the third column of its orientation)
		const float h = std::atan2(word(m, mine + 0x18 + 8), word(m, mine + 0x18 + 32));
		err = float(std::remainder(double(std::atan2(tx, tz)) - double(h), 6.283185307179586));
		if (std::hypot(tx, tz) < 15.0f) err = 0;
		if (speed > 10.0f) moved = true;
		if (moved && speed < 4.0f) still++; else still = 0;
		if (still > 90) { backing = 70; still = 0; }
		const float turn = std::clamp(err * 260.0f, -108.0f, 108.0f);
		if (backing > 0)
		{
			backing--;
			in.analog[7] = uint8_t(128.0f - turn);
			in.system = uint16_t(in.system & ~0x0020u);   // (reverse)
			in.analog[4] = 0xff; in.analog[5] = 0;
			return;
		}
		in.system = uint16_t(in.system | 0x0020u);
		in.analog[7] = uint8_t(128.0f + turn);
		const bool ease = (std::fabs(err) > 0.35f && speed > 60.0f) || lead < 60.0f;
		in.analog[4] = ease ? 0x50 : 0xff;
		in.analog[5] = std::fabs(err) > 0.7f && speed > 50.0f ? 0x90 : 0x00;
	}
};

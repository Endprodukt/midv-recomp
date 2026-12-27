#pragma once
// Test steering for Cruis'n Exotica 2.4 (the headless tool's AUTOPILOT; the texture export's tours): as Off Road
// Challenge's (offroad_pilot.h), the way is taken from the opponents, whom the game drives along the track. Their
// positions build a trail ahead of the player; the car is steered at a point of the trail a little ahead of it.
// Outside a race it presses START now and then (and puts in a coin), so that the game goes on by itself.
//
// The cars are records of 0xE3 words, the player's found by zeus2_player_car, the others by the game's list of cars
// (their objects, one word before the record: +E 206h, +1B the next; the first at RAM 10A7): +0 x, +2 z, +4..+C the orientation by rows (column 2 the car's front), +53 the speed in mph. RAM 0x78 is 1 while a race runs. Testing only.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "machine/midzeus2.h"
#include "machine/zeus2_telemetry.h"

struct ExoticaPilot
{
	struct P { float x, z; };
	std::vector<P> trail;
	size_t nearest = 0;
	int still = 0, backing = 0, outside = 0;
	bool moved = false;
	bool shift = true;   // (the H shifter by the speed; off when an input script gives the gears)
	uint8_t menu_wheel = 128;   // (the wheel outside a race: at the track selection it picks the track)
	float err = 0, ahead = 0, speed = 0;

	static constexpr uint32_t kList = 0x10A7, kRace = 0x78;
	static constexpr float K = 5.0f;   // (Exotica's units against Off Road's: about five times as large)

	static float word(MidZeus2 &m, uint32_t a)
	{
		const uint32_t w = m.peek(a);
		const int e = int8_t(w >> 24);
		if (e == -128) return 0.0f;
		const double f = double(w & 0x7fffff) / 8388608.0;
		return float(std::ldexp((w >> 23) & 1 ? (-2.0 + f) : (1.0 + f), e));
	}

	// one frame: the wheel and pedals during a race; START and coins outside it. sign: the wheel's sense
	void step(MidZeus2 &m, int sign = 1)
	{
		auto &in = m.inputs;
		if (m.peek(kRace) != 1)
		{
			// (menus, results, continue, the initials: START every two seconds, a coin every ten; the wheel centred)
			outside++;
			trail.clear(); nearest = 0;
			in.wheel = menu_wheel; in.gas = 0; in.brake = 0;
			const bool start = outside % 120 < 6, coin = outside % 600 >= 300 && outside % 600 < 306;
			in.system = start ? uint16_t(in.system & ~0x0004u) : uint16_t(in.system | 0x0004u);
			in.system = coin ? uint16_t(in.system & ~0x0001u) : uint16_t(in.system | 0x0001u);
			return;
		}
		outside = 0;
		in.system |= 0x0005u;
		const uint32_t me = zeus2_player_car(m);
		if (!me) return;
		std::vector<uint32_t> others;
		for (uint32_t o = m.peek(kList), n = 0; o && o < 0x3ff00 && n < 64; o = m.peek(o + 0x1b), n++)
			if (m.peek(o + 0xe) == 0x206) others.push_back(o + 1);
		const float x = word(m, me), z = word(m, me + 2);
		const float fx = word(m, me + 4 + 2), fz = word(m, me + 4 + 8);
		const float h = std::atan2(fx, fz);
		speed = word(m, me + 0x53);
		if (!(std::fabs(fx) <= 1.01f && std::fabs(fz) <= 1.01f) || !std::isfinite(x) || !std::isfinite(z)) return;
		if (!trail.empty() && std::hypot(x - trail[nearest].x, z - trail[nearest].z) > 20000.0f * K) { trail.clear(); nearest = 0; }
		if (trail.empty()) { trail.push_back({x, z}); nearest = 0; still = backing = 0; moved = false; }
		for (bool grew = true; grew;)
		{
			grew = false;
			const P e = trail.back();
			float dx = std::sin(h), dz = std::cos(h);
			if (trail.size() >= 2)
			{
				const P &b = trail[trail.size() >= 6 ? trail.size() - 6 : 0];
				const float l = std::hypot(e.x - b.x, e.z - b.z);
				if (l > 1.0f) { dx = (e.x - b.x) / l; dz = (e.z - b.z) / l; }
			}
			const bool seeding = trail.size() < 3;
			float best = 1e30f; P bp{};
			for (const uint32_t r : others)
			{
				const float ox = word(m, r) - e.x, oz = word(m, r + 2) - e.z;
				if (!std::isfinite(ox) || !std::isfinite(oz)) continue;
				const float along = ox * dx + oz * dz, side = std::fabs(ox * dz - oz * dx);
				if (along < 300.0f * K || along > (seeding ? 20000.0f : 3000.0f) * K || side > 2500.0f * K + 0.25f * along) continue;
				if (along < best) { best = along; bp = {ox + e.x, oz + e.z}; }
			}
			if (best < 1e29f) { trail.push_back(bp); grew = true; }
		}
		size_t i = nearest;
		float dbest = std::hypot(trail[i].x - x, trail[i].z - z);
		for (size_t j = nearest + 1; j < trail.size() && j < nearest + 60; j++)
		{
			const float d = std::hypot(trail[j].x - x, trail[j].z - z);
			if (d < dbest) { dbest = d; i = j; }
		}
		nearest = i;
		const float look = 1500.0f * K + 25.0f * speed * K;
		float run = 0; size_t j = i;
		while (j + 1 < trail.size() && run < look) { run += std::hypot(trail[j + 1].x - trail[j].x, trail[j + 1].z - trail[j].z); j++; }
		ahead = run;
		const float tx = trail[j].x - x, tz = trail[j].z - z;
		err = float(std::remainder(double(std::atan2(tx, tz) - h), 6.283185307179586));
		if (std::hypot(tx, tz) < 200.0f * K) err = 0;
		if (speed > 10.0f) moved = true;
		if (moved && speed < 3.0f) still++; else still = 0;
		if (still > 120) { backing = 60; still = 0; }
		if (backing > 0)
		{
			backing--;
			in.wheel = uint8_t(std::clamp(128.0f - float(sign) * std::clamp(err * 300.0f, -110.0f, 110.0f), 8.0f, 248.0f));
			in.gas = 0; in.brake = 255;
			return;
		}
		in.wheel = uint8_t(std::clamp(128.0f + float(sign) * std::clamp(err * 300.0f, -115.0f, 115.0f), 8.0f, 248.0f));
		float thr = 255.0f;
		if (std::fabs(err) > 0.5f) thr = 170.0f;
		if (run < 400.0f * K) thr = 120.0f;   // (no trail ahead yet: on at a moderate pace)
		in.gas = uint8_t(thr);
		in.brake = 0;
		// (the H shifter: the game preselects MANUAL; a gear by the speed - with AUTO the game ignores it)
		if (shift) in.gear = speed < 40.0f ? 1 : speed < 70.0f ? 2 : speed < 100.0f ? 3 : 4;
	}
};

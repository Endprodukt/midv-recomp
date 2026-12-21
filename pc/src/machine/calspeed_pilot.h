#pragma once
// Test steering for California Speed 2.1a (calspeed_headless --autopilot): as Cruis'n Exotica's and Off Road Challenge's
// (exotica_pilot.h, offroad_pilot.h), the way is taken from the opponents, whom the game drives along the track. Their
// positions build a trail ahead of the player; the car is steered at a point of the trail a little ahead of it. Until an
// opponent has passed there is no trail: the car rolls on slowly. Outside a race it presses START now and then (and puts
// in a coin), so that the game goes on by itself; the wheel there is `menu_wheel` (at the track selection it picks the
// track: 0 Silicon Valley, 40 Santa Cruz, 60 Monterey, 80 Laguna Seca, 90 Highway 1, 100 Central Valley, 115 Los Angeles,
// 156 Willow Springs, 176 San Diego, 186 Mojave Desert, 196 Yosemite, 216 Mt Shasta, 226 Sears Point, 236 San Francisco).
//
// The cars (seattle_telemetry.cpp): the player's record by the pointer at 80491740, the nine opponents' by the table at
// 804934A0; +1E4 / +1EC x and z of the position (about an inch a unit), +68C the orientation by rows (the car drives
// against column 2), +404 the speed (mph / 1.575). Testing only.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "machine/seattle.h"

struct CalspeedPilot
{
	struct P { float x, z; };
	std::vector<P> trail;
	size_t nearest = 0;
	int still = 0, backing = 0, outside = 0;
	bool moved = false;
	uint8_t menu_wheel = 128;
	float err = 0, ahead = 0, speed = 0;

	static constexpr uint32_t kPlayer = 0x80491740, kOthers = 0x804934A0, kCount = 9;

	static float word(Seattle &m, uint32_t va)
	{
		const uint32_t w = m.peek32(va & 0x1fffffffu);
		float f; std::memcpy(&f, &w, 4);
		return f;
	}
	static bool record(uint32_t car) { return (car & 0xff000003u) == 0x80000000u; }

	// one frame: the wheel and pedals during a race; START and coins outside it. sign: the wheel's sense
	void step(Seattle &m, int sign = 1)
	{
		SeattleInputs &in = m.inputs;
		const uint32_t me = m.peek32(kPlayer & 0x1fffffffu);
		if (!m.racing() || m.race_over() || !record(me))
		{
			// (menus, results, the initials: START every two seconds, a coin every ten; the wheel where the caller wants it)
			outside++;
			trail.clear(); nearest = 0;
			in.analog[0] = menu_wheel; in.analog[1] = 0; in.analog[2] = 0;
			const bool start = outside % 120 < 6, coin = outside % 600 >= 300 && outside % 600 < 306;
			in.system = start ? uint16_t(in.system & ~0x0004u) : uint16_t(in.system | 0x0004u);
			in.system = coin ? uint16_t(in.system & ~0x0001u) : uint16_t(in.system | 0x0001u);
			return;
		}
		outside = 0;
		in.system |= 0x0005u;
		const float x = word(m, me + 0x1e4), z = word(m, me + 0x1ec);
		const float fx = -word(m, me + 0x68c + 8), fz = -word(m, me + 0x68c + 32);   // (the way the car drives: against the column)
		const float h = std::atan2(fx, fz);
		speed = word(m, me + 0x404) * 1.575f;
		if (!(std::fabs(fx) <= 1.01f && std::fabs(fz) <= 1.01f) || !std::isfinite(x) || !std::isfinite(z)) return;
		if (!trail.empty() && std::hypot(x - trail[nearest].x, z - trail[nearest].z) > 30000.0f) { trail.clear(); nearest = 0; }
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
			for (uint32_t k = 0; k < kCount; k++)
			{
				const uint32_t r = m.peek32((kOthers + 4 * k) & 0x1fffffffu);
				if (!record(r)) continue;
				const float ox = word(m, r + 0x1e4) - e.x, oz = word(m, r + 0x1ec) - e.z;
				if (!std::isfinite(ox) || !std::isfinite(oz)) continue;
				const float along = ox * dx + oz * dz, side = std::fabs(ox * dz - oz * dx);
				if (along < 250.0f || along > (seeding ? 12000.0f : 2500.0f) || side > 1200.0f + 0.25f * along) continue;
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
		const float look = 700.0f + 12.0f * speed;
		float run = 0; size_t j = i;
		while (j + 1 < trail.size() && run < look) { run += std::hypot(trail[j + 1].x - trail[j].x, trail[j + 1].z - trail[j].z); j++; }
		ahead = run;
		const float tx = trail[j].x - x, tz = trail[j].z - z;
		err = float(std::remainder(double(std::atan2(tx, tz) - h), 6.283185307179586));
		if (std::hypot(tx, tz) < 150.0f) err = 0;
		if (speed > 10.0f) moved = true;
		if (moved && speed < 3.0f) still++; else still = 0;
		if (still > 120) { backing = 60; still = 0; }
		if (backing > 0)
		{
			backing--;
			in.analog[0] = uint8_t(std::clamp(128.0f - float(sign) * std::clamp(err * 300.0f, -105.0f, 105.0f), 16.0f, 240.0f));
			in.analog[1] = 0; in.analog[2] = 255;
			return;
		}
		in.analog[0] = uint8_t(std::clamp(128.0f + float(sign) * std::clamp(err * 300.0f, -110.0f, 110.0f), 16.0f, 240.0f));
		float thr = 255.0f;
		if (std::fabs(err) > 0.5f) thr = 150.0f;
		if (run < look * 0.8f) thr = speed > 45.0f ? 0.0f : 110.0f;   // (little or no trail ahead: on slowly, the opponents pass)
		in.analog[1] = uint8_t(thr);
		in.analog[2] = 0;
	}
};

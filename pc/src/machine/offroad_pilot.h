#pragma once
// Test steering for Off Road Challenge 1.63 (the game programs' --autopilot, the headless tool's AUTOPILOT): the game's
// telemetry has no line to follow, so the way is taken from the opponents, whom the game drives along the track. Their
// positions build a trail ahead of the player: whichever truck passes the trail's end lengthens it. The player's truck
// is steered at a point of the trail a little ahead of it, and lifts off when the trail ends before that point (it never
// overtakes the field by much). A truck that stands still for two seconds backs up for a second and tries again.
//
// The trucks are records of 0xBC words from RAM 1C0E1, the player first, their count at 1C881: +1C x, +1E z (the ground's
// plane), +26 the heading (a C3x float of 2^32 a turn; the direction of travel is (sin, cos) of it). Testing only.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include "machine/midvunit.h"
#include "machine/telemetry.h"

struct OffroadPilot
{
	struct P { float x, z; };
	std::vector<P> trail;
	size_t nearest = 0;
	int gone = 0, still = 0, backing = 0;
	bool moved = false;
	float px = 0, pz = 0, speed = 0;
	// what the last step decided (for a log)
	float err = 0, ahead = 0;

	static constexpr uint32_t kRec = 0x1C0E1, kRecWords = 0xBC, kCount = 0x1C881;

	static float word(const MidVUnit &m, uint32_t a) { return float(c3x_to_double(m.ram_peek(a))); }

	// sign: +1 or -1, the wheel's sense. Returns false outside a race (the inputs are left alone).
	bool step(const MidVUnit &m, uint8_t &wheel, uint8_t &accel, uint8_t &brake, int sign = 1)
	{
		Telemetry t;
		if (!m.read_telemetry(t)) { brake = 0; if (++gone > 120) { trail.clear(); nearest = 0; } return false; }
		gone = 0;
		const float x = word(m, kRec + 0x1C), z = word(m, kRec + 0x1E);
		const float h = float(std::remainder(double(word(m, kRec + 0x26)) * (6.283185307179586 / 4294967296.0), 6.283185307179586));
		const float hx = std::sin(h), hz = std::cos(h);
		// a new race (or the truck put back on the track far from the trail): start again
		if (!trail.empty() && std::hypot(x - trail[nearest].x, z - trail[nearest].z) > 20000.0f) { trail.clear(); nearest = 0; }
		if (trail.empty()) { trail.push_back({x, z}); nearest = 0; speed = 0; still = backing = 0; moved = false; px = x; pz = z; }
		// (the game moves the trucks every second vblank: the speed is the movement over a few frames)
		speed = speed * 0.85f + std::hypot(x - px, z - pz) * 0.15f;
		px = x; pz = z;

		// lengthen the trail by the trucks that have passed its end
		const uint32_t n = std::min<uint32_t>(m.ram_peek(kCount), 8);
		for (bool grew = true; grew;)
		{
			grew = false;
			const P e = trail.back();
			float dx = hx, dz = hz;
			if (trail.size() >= 2)
			{
				const P &b = trail[trail.size() >= 6 ? trail.size() - 6 : 0];
				const float l = std::hypot(e.x - b.x, e.z - b.z);
				if (l > 1.0f) { dx = (e.x - b.x) / l; dz = (e.z - b.z) / l; }
			}
			const bool seeding = trail.size() < 3;
			float best = 1e30f; P bp{};
			for (uint32_t k = 1; k < n; k++)
			{
				const float ox = word(m, kRec + k * kRecWords + 0x1C) - e.x, oz = word(m, kRec + k * kRecWords + 0x1E) - e.z;
				const float along = ox * dx + oz * dz, side = std::fabs(ox * dz - oz * dx);
				if (along < 300.0f || along > (seeding ? 20000.0f : 3000.0f) || side > 2500.0f + 0.25f * along) continue;
				if (along < best) { best = along; bp = {ox + e.x, oz + e.z}; }
			}
			if (best < 1e29f) { trail.push_back(bp); grew = true; }
		}

		// the trail's point nearest the truck (searched forward from the last one), then the point to steer at
		size_t i = nearest;
		float dbest = std::hypot(trail[i].x - x, trail[i].z - z);
		for (size_t j = nearest + 1; j < trail.size() && j < nearest + 60; j++)
		{
			const float d = std::hypot(trail[j].x - x, trail[j].z - z);
			if (d < dbest) { dbest = d; i = j; }
		}
		nearest = i;
		const float look = 1500.0f + 25.0f * speed;
		float run = 0; size_t j = i;
		while (j + 1 < trail.size() && run < look) { run += std::hypot(trail[j + 1].x - trail[j].x, trail[j + 1].z - trail[j].z); j++; }
		ahead = run;
		const float tx = trail[j].x - x, tz = trail[j].z - z;
		err = float(std::remainder(double(std::atan2(tx, tz) - h), 6.283185307179586));
		if (std::hypot(tx, tz) < 200.0f) err = 0;

		// stuck: back up with the wheel the other way, then go on
		if (speed > 10.0f) moved = true;
		if (moved && speed < 2.0f) still++; else still = 0;
		if (still > 120) { backing = 60; still = 0; }
		if (backing > 0)
		{
			backing--;
			wheel = uint8_t(std::clamp(128.0f - float(sign) * std::clamp(err * 300.0f, -110.0f, 110.0f), 8.0f, 248.0f));
			accel = 0; brake = 255;
			return true;
		}
		wheel = uint8_t(std::clamp(128.0f + float(sign) * std::clamp(err * 300.0f, -115.0f, 115.0f), 8.0f, 248.0f));
		float thr = 255.0f;
		if (std::fabs(err) > 0.5f) thr = 170.0f;
		if (run < look * 0.5f) thr = std::min(thr, 120.0f);
		if (run < 400.0f) thr = 0;
		accel = uint8_t(thr);
		brake = run < 400.0f && speed > 20.0f ? 255 : 0;
		return true;
	}
};

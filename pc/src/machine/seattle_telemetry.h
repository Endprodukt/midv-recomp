// California Speed's car state for the force feedback, read from the R5000's RAM into the same Telemetry the other games
// give (machine/telemetry.h), so that every effect of FfbModern works the same: the self-aligning torque from the front
// wheels' angle against the direction of travel, spins, leaving the road, the ground, bumps, hits.
// Found by logging the RAM over a drive on the first track (docs/CALSPEED.md, "Force feedback").
#pragma once

#include "machine/telemetry.h"

class Seattle;

class SeattleTelemetry
{
public:
	// RAM 0x806E3EF4: 1 while the player races (from the start lights to the race's end), 0 in the attract mode and its
	// demo races, the menus and the car and transmission selection (measured 18 Dec 2026; 0x800FA528, used before, stays 0)
	static constexpr uint32_t kRaceFlag = 0x806E3EF4;

	// once per frame, after run_frame; false (t.valid false) outside a race
	bool read(Seattle &m, Telemetry &t);

private:
	bool m_have = false;
	float m_yrot = 0;                 // heading the frame before (radians, positive to the left)
	float m_vel[3] = {};              // the car's velocity the frame before (world)
	float m_side = 1.0f;              // last side the car left the road to: +1 left, -1 right
	float m_dy[4] = {};               // each wheel's height above its ground the frame before
	uint32_t m_hits_wall = 0, m_car_hits = 0;
	float m_hit_speed = 0, m_hit_long = 0, m_hit_lat = 0, m_hit_side = 0, m_hit_rot = 0;
	int m_wall_cool = 0;
};

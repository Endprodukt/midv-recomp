// California Speed's car state for the force feedback, read from the R5000's RAM into the same Telemetry the other games
// give (machine/telemetry.h), so that every effect of FfbModern works the same: the self-aligning torque from the front
// wheels' angle against the direction of travel, spins, leaving the road, the ground, bumps, hits.
// Found by logging the RAM over a drive on the first track (docs/CALSPEED.md, "Force feedback").
#pragma once

#include "machine/rush_telemetry.h"
#include "machine/telemetry.h"

class Seattle;

class SeattleTelemetry
{
public:
	// once per frame, after run_frame; false (t.valid false) outside a race (Seattle::racing)
	bool read(Seattle &m, Telemetry &t);

private:
	bool m_have = false;
	float m_yrot = 0;                 // heading the frame before (radians, positive to the left)
	float m_vel[3] = {};              // the car's velocity the frame before (world)
	float m_side = 1.0f;              // last side the car left the road to: +1 left, -1 right
	uint32_t m_touch = 0;             // the corners on a wall the frame before
	float m_dy[4] = {};               // each wheel's height above its ground the frame before
	uint32_t m_hits_wall = 0, m_car_hits = 0;
	float m_hit_speed = 0, m_hit_long = 0, m_hit_lat = 0, m_hit_side = 0, m_hit_rot = 0;
	int m_wall_cool = 0;
	float m_wall_side = 0;            // the side of the last wall touched: +1 right, -1 left; frames it counts as near
	int m_wall_near = 0, m_wall_near_was = 0;
	RushTelemetry m_rush;             // (San Francisco Rush, The Rock)
};

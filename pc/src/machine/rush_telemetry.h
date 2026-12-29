// San Francisco Rush's and The Rock's car state for the modern force feedback, read from the R5000's RAM into the same
// Telemetry the other games give (machine/telemetry.h). The two games make their wheel force from a physical model of the
// car (the front tyres' self-aligning torque, less friction and damping: ModelSteerForce, docs/RUSH.md), so that force stays the
// steering feel (Telemetry::game_force) and the effects - ground, bumps, hits, landings, revs, gears - come on top of it.
#pragma once

#include "machine/telemetry.h"

class Seattle;

class RushTelemetry
{
public:
	// once per frame, after run_frame; false (t.valid false) outside a race (Seattle::racing)
	bool read(Seattle &m, Telemetry &t);
	// San Francisco Rush 2049: the same from its model record
	bool read_2049(Seattle &m, Telemetry &t);
	// CART Fury: the same from its car record
	bool read_fury(Seattle &m, Telemetry &t);

private:
	bool m_have = false;
	float m_yrot = 0;              // heading the frame before (radians, positive to the left)
	bool m_away = false;           // the car is being put back on the road
	float m_side = 1.0f;           // where the last hit or the edge of the road was: +1 left, -1 right
	uint32_t m_hits_hard = 0;
	float m_speed = 0;             // (CART Fury: the speed the frame before, m/s, and the frame number of a hit's last sign)
	int m_hit_for = 0;
	float m_place[3] = {};
};

// Cruis'n Exotica's car state for the force feedback, read from the main CPU's RAM into the same Telemetry the V-Unit
// games give (machine/telemetry.h), so that every effect of FfbModern works the same: the self-aligning torque from the
// front wheels' angle against the direction of travel, spins, leaving the road, the ground, bumps, jumps, hits.
// Found by logging the RAM over drives on Hong Kong and Mars (docs/STATUS.md, "Exotica force feedback").
#pragma once

#include "machine/telemetry.h"

class MidZeus2;

// The player's car: the record's address, 0 when there is none. The game takes the cars' places in RAM as they come free:
// in the first race after the start it is 0x11400 on every track, in a later one another (0x10EAE). The game keeps the
// object it belongs to (one word before the record) in a table by the player's number (2.4: 3BA0, *($619B) + *($A3)).
uint32_t zeus2_player_car(MidZeus2 &m);

class ZeusTelemetry
{
public:
	// once per frame, after run_frame; false (t.valid false) outside a race
	bool read(MidZeus2 &m, Telemetry &t);

private:
	bool m_have = false;
	float m_yrot = 0;                 // heading the frame before (radians, positive to the left)
	float m_vel[3] = {};              // the car's velocity the frame before (world)
	float m_side = 1.0f;              // last side the car left the road to: +1 left, -1 right
	int m_kind = 0;                   // the game's collision state the frame before (the record's +5B)
	uint32_t m_car_hits = 0, m_hits_hard = 0, m_hits_wall = 0;
	float m_hit_speed = 0, m_hit_rot = 0, m_hit_long = 0, m_hit_lat = 0, m_hit_side = 0;
	int m_wall_cool = 0;
};

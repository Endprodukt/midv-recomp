// Live game state read out of the main CPU's RAM (player car block), for motion / force feedback effects.
// Field offsets come from SYS.EQU (CARBLK); the player's block pointer lives at PLYCBLK, located by its code references.
#pragma once

#include <cstdint>

struct Telemetry
{
	bool valid = false;          // in a race with a player car
	bool world = false;          // World telemetry uses a different car layout
	bool game_force = false;     // the steering force is the game's own (its wheel motor signal): the car's slip is not known (Off Road Challenge)
	float speed = 0;             // CARSPEED, game units (pix / 16 ms)
	float skid = 0;              // 0..1
	float throttle = 0;          // 0..1
	float brake = 0;             // 0..1
	float turn = 0;              // angle of the front wheels
	float traction = 0;          // traction coefficient (0 = maximum)
	float rpm = 0;               // about 0..50
	float y_vel = 0;             // car body angular momentum about Y (yaw rate)
	float x_mom = 0, z_mom = 0;  // pitch / roll momentum
	float x_lean = 0, z_lean = 0;
	float y_rot = 0, v_rot = 0, d_rot = 0, over_rot = 0;   // body heading, travel direction, spin rate per frame, over-rotation (radians)
	float dist_to_center = 0;    // distance to the road's centre line
	float road_friction = 0, offroad_friction = 0;
	int onroad = 0;              // 0 nothing, 300 road, 310 shoulder, other = off road
	int bump = 0;                // 0 = none, 1..15 intensity
	int spin = 0;                // spin-out flag
	int air_front = 0, air_rear = 0;
	int gear = 0;                // 0 = neutral, 1..4
	float susp_yv[5] = {};       // vertical velocity of centre / RF / LF / LR / RR suspension points
	float susp_dy[5] = {};       // height above the road at those points
	int road_poly[5] = {};       // road polygon under those points (SYS.EQU calls it "road object collided with")
	uint32_t hits_light = 0;     // running counts of the player's car hitting bushes,
	uint32_t hits_object = 0;    // signs / barrels / posts / cones,
	uint32_t hits_wall = 0;      // the edge of the world,
	uint32_t hits_animal = 0;    // animals on the road,
	uint32_t hits_hard = 0;      // and objects that do not give way (trees, poles)
	uint32_t car_hits = 0;       // running count of other cars touching the player's car, and of the last one:
	float car_hit_speed = 0;     //   the closing speed (game speed units),
	float car_hit_rot = 0;       //   the turn the game gives the player's car (sign as d_rot),
	float car_hit_long = 0;      //   where the other car was: +1 straight ahead .. -1 straight behind,
	float car_hit_lat = 0;       //   and how far to the side (0 in line .. 1 beside),
	float car_hit_side = 0;      //   on which side: +1 right of the car's centre line, -1 left, 0 not known
	int wreck = 0;               // the player's car is somersaulting through the air (WRECKFLG)
	// Off Road Challenge (game_force): what the game itself keeps of the truck's motion and of the ground
	float lat_acc = 0;           // the truck's acceleration sideways, positive to its right (below 1 in a drive, 15 to 35 when it is hit or meets a wall)
	float long_acc = 0;          // ...and along its length (about +0.9 at full throttle, -4 to -9 in a hit from the front)
	float lat_vel = 0;           // its speed sideways, positive to the right
	int contact = 0;             // 1 while the game has the truck against a wall or another truck
	float surf_amp = -1;         // the ground under the front wheels as a vibration: its strength at full speed (0..1); below 0 = not given
	float surf_hz = 0;           // ...its pitch at full speed,
	float surf_grain = 0;        // ...how hard it is: 0 a soft swell (water, grass) .. 1 a clatter (planks),
	float surf_drag = 0;         // ...how much it holds the wheel (0..1: loose sand and water make the wheel heavy),
	float surf_pull = 0;         // ...and the difference between the two front wheels: +1 the right one on the heavier ground
	// the fuller set of effects (California Speed): the engine felt while driving, each gear change, the road's grain, loose
	// ground that tugs at the wheel, hard braking - in strength as The Fast and the Furious' in the user's loaders
	bool feel = false;
	float slide = 0;             // feel: the car slides, its travel to the left (+) or right (-) of its nose: 0 grip .. 1 far out
	float scrape = 0;            // feel: the side the car grinds along a wall with (+1 right .. -1 left, 0 none)
	// the road's shape as the front springs feel it (the Rush games)
	float front_load = -1;       // the load on the front wheels, 1 = a quarter of the car's weight on each; below 0 = not given
	float front_roll = 0;        // how much further the left front spring is pressed in than the right one, millimetres
};

double c3x_to_double(uint32_t w);   // TMS320C3x 32-bit short float

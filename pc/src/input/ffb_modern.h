// "Modern" force feedback: built from the game's own car state (heading, travel direction, front wheel angle, grip, surface,
// bumps, collisions) instead of only echoing the arcade's position servo. Pure logic, no device access: the host feeds it one
// telemetry snapshot per emulated frame and samples it at a few hundred Hz so that vibrations stay smooth.
//
// Sign convention everywhere in this class: force and steering are positive towards "steer right" (the same as the arcade's
// wheel force byte). The game's own angles are positive to the left (a right turn makes yrot decrease), so they are flipped on entry.
#pragma once

#include "machine/telemetry.h"

struct FfbModernConfig
{
	// all in 0..2 (1 = default strength of that effect)
	float master = 1.0f;      // overall strength of all synthesised parts
	float aligning = 1.0f;    // self-aligning torque of the front tyres: counter-steer in slides and spins, resistance in corners
	float centering = 0.35f;  // light speed dependent self-centring on top
	float menu = 1.0f;        // the arcade's own force outside a race (attract, selection screens, results)
	float impact = 1.0f;      // directional kick when the car's heading or direction changes abruptly (collisions)
	float surface = 1.0f;     // off the road (grass, dirt, gravel: all of it is "shoulder" to the game), scaled by speed
	float object = 1.0f;      // running into roadside objects: signs, posts, barrels, bushes, animals
	float standstill = 1.0f;  // resistance of the wheel while the car stands or crawls (tyres scrubbing on the spot)
	float engine_ms_idle = 130.0f, engine_ms_max = 60.0f;   // period of the engine vibration at idle and at full revs
	float kerb = 1.0f;        // sideways tug when a wheel drops off the road
	float bump = 1.0f;        // bumps: road seams, potholes, rails
	float collision = 1.0f;   // other cars hitting the car (from any side), walls, trees, sudden loss of speed
	float spin = 1.0f;        // spin-out: the wheel is thrown to one side and held there while the car rotates
	float landing = 1.0f;     // touching down after a jump
	float engine = 0.25f;     // engine vibration
	float skid = 1.0f;        // tyre rattle at the limit of grip
	float air = 1.0f;         // the wheel goes light while airborne
	float understeer = 1.0f;  // the wheel lightens when the tyres slide
	float boost = 1.0f;       // the wheel shakes while the car speeds up after a double press of the accelerator
	float rev = 1.0f;         // the engine revved standing or slow (the start line): the wheel shakes with the revs and jerks as they rise
	float strength = 1.0f;    // the "Strength" everything is multiplied with after this (Controls' effect thread): the Rush games' engine makes up for it
	// Length of the one-off effects, relative to their default (1 = as designed; 2 = twice as long). The effects fade
	// exponentially; "length" is the time until a tenth is left. The defaults in milliseconds, for the effect's main
	// event (FfbSettings::ms_*): impact 290, kerb 255, bump 190, collision 190, object 190, landing 330.
	float len_impact = 1.0f, len_kerb = 1.0f, len_bump = 1.0f, len_collision = 1.0f, len_object = 1.0f, len_landing = 1.0f;
};

class FfbModern
{
public:
	void configure(const FfbModernConfig &c) { m_c = c; }
	// once per emulated frame (vblank). `arcade` is the game's own force (-1..+1), `steer` the wheel position (-1 left ..
	// +1 right), `pedal` the accelerator as the player works it (0..1; below 0: the telemetry's throttle)
	void frame(const Telemetry &t, float arcade, float steer, float pedal = -1.0f);
	// advance by dt seconds and return the total force, -1..+1
	float step(double dt);
	// 0..1 strength of the vibration part (for rumble motors)
	float vibration() const { return m_vib_level; }
	// the front tyre slip angle used last (radians, positive = the tyres point more to the right than the car travels)
	float slip() const { return m_slip; }
	float effects() const { return m_fx; }
	bool rotating() const { return m_rotating; }   // the car turns about itself (a spin, flagged by the game or not)
	float boost_level() const { return m_boost; }  // 0..1 the double press's shake
	float rev_kick() const { return m_rev_kick_s; }   // the revs' jerk to the left now (0..0.25)
	float rev_shake() const { return m_rev_amp_s + m_limit_s; }   // the revved engine's shake now
	bool shifting() const { return m_shift_t >= 0 && m_shift_t < 0.1f; }   // a gear change's jolt plays
	float terrain() const { return m_terrain; }   // (the part that follows the front wheels' suspension)
	float wave() const { return m_wave; }         // (the part that follows the road's waves)
	// 0..1 resistance against turning, for the wheel's own damper effect (standing / crawling car)
	float damper() const { return m_damper; }

private:
	struct Jolt { float amp = 0, hz = 25, phase = 0, decay = 8; };   // decaying oscillation
	void add_jolt(float amp, float hz, float decay, float first = 1.0f);   // first < 0: its first swing to the left

	FfbModernConfig m_c;
	Telemetry m_t, m_prev;
	bool m_have_prev = false;
	int m_steps = 0;   // calls since the game state last changed (vblanks per game frame)
	float m_arcade = 0, m_steer = 0;
	float m_speed_n = 0;

	// physics state, updated per frame and smoothed per sample
	float m_sat_target = 0, m_sat = 0;          // aligning torque
	float m_slip = 0, m_prev_slip = 0;
	float m_impact = 0, m_impact_decay = 12;     // directional kick (decays)
	float m_spin_target = 0, m_spin_force = 0;   // held force during a spin-out
	float m_spin_dir = 0;
	float m_thud = 0, m_thud_decay = 16;         // short one-sided push when an object is hit
	float m_wall_cool = 0, m_car_cool = 0;
	float m_wreck_force = 0; double m_wreck_ph = 0;   // somersault: the wheel is torn from side to side
	float m_steer_s = 0;                         // wheel position, smoothed between the frames' samples
	float m_damper = 0;
	bool m_off_road = false;

	// smoothed continuous effects
	float m_surface_amp = 0, m_skid_amp = 0, m_engine_amp = 0, m_air = 0, m_light = 0, m_grip_loss = 0;
	float m_surface_hz = 20;
	double m_ph_surface = 0, m_ph_skid = 0, m_ph_engine = 0;
	float m_kick = 0, m_kick_decay = 10;    // kerb tug
	Jolt m_jolts[6];
	int m_next_jolt = 0;
	float m_bump_cool = 0;
	float m_rut_cool = 0, m_rut_side = 1.0f;   // Off Road Challenge: the wheel torn by the ground (frame())
	float m_scrape_target = 0, m_scrape = 0;   // ...and held towards a wall or a truck it grinds along
	float m_grind_cool = 0;
	float m_pull_target = 0, m_pull = 0;       // ...and drawn to the side whose front wheel is on the heavier ground
	float m_grain = 0, m_drag = 0;
	float m_terrain_target = 0, m_terrain = 0; // ...and moved by the ground: the two front wheels' suspension against each other
	float m_lean_ref = 0;                      // Off Road Challenge: the slope across the track the lean has got used to (frame())
	float m_wave_target = 0, m_wave = 0;       // the Rush games: the road's waves, crests and dips (frame())
	float m_load_ref = 1, m_wave_side = 1;     // ...the load on the front wheels they are measured from, the side they press to
	bool m_wave_new = true;
	float m_duck = 0;                          // seconds for which a hit stands alone: the ground's effects are held down
	bool m_rotating = false;                   // the car turns about itself (frame())
	int m_turn_frames = 0;                     // ...for how many of the game's frames in a row it has turned so
	// the double press of the accelerator (frame()): the pedal's state, seconds since its last press, the time left in
	// which the car's speeding up is felt, the speed a vblank before and its rise per second (smoothed), the shake
	bool m_pedal_down = false;
	float m_since_release = 10, m_boost_window = 0, m_boost_quiet = 0, m_prev_speed = -1, m_accel = 0;
	float m_boost_target = 0, m_boost = 0;
	double m_ph_boost = 0;
	// the engine revved standing or slow (frame()): the revs 0..1 (Off Road: made from the pedal), smoothed, a vblank
	// before; the jerk to the left as they rise, the shake's strength and pitch, the rev limiter's buzz; step()'s smoothed
	float m_rev_model = 0, m_rev_s = 0, m_rev_prev = -1, m_rev_kick = 0, m_rev_amp = 0, m_rev_hz = 12, m_limit = 0;
	float m_rev_kick_s = 0, m_rev_amp_s = 0, m_limit_s = 0;
	double m_ph_rev = 0, m_ph_limit = 0;
	// the fuller set (Telemetry::feel): the accelerator, the engine's share in a gear change (seconds since it, +1 up, -1
	// down; below 0: none), the loose ground's tugs (their target, seconds to the next, now), the road's grain, the brakes
	float m_gas = 0;
	float m_shift_t = -1, m_shift_dir = 0;
	int m_gear = 0, m_gear_new = 0;           // the gear held, the one now in
	float m_gear_for = 0;                     // ...for how many seconds
	float m_tug_target = 0, m_tug_wait = 0, m_tug = 0;
	float m_grit_amp = 0, m_brake_amp = 0;
	// ...and the grip lost: the tyres' scrub (its phase, the judder's), how far the car slid, the tyres spinning at the start
	double m_ph_scrub = 0, m_ph_judder = 0;
	float m_slid = 0, m_burn = 0, m_burn_amp = 0;
	bool m_stood = false;
	double m_ph_grit = 0, m_ph_brake = 0;
	unsigned m_seed = 0x2545F491u;
	float m_air_time = 0;                      // seconds the car has been in the air (step()); the landing's weight
	float m_fx = 0, m_vib_level = 0;
};

#include "ffb_modern.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr double TWO_PI = 6.283185307179586;
constexpr float PI_F = 3.14159265f;
constexpr float TOP_SPEED = 290.0f;          // CARSPEED at full speed (measured)
// CAR_ONROAD is the id of the piece under the car. Road: 0x300, and 0x330 (road piece with low gravity, the jumps). Everything
// beside the road is "shoulder" to the game, grass, dirt and gravel alike: 0x310, 0x320 (shoulder that pushes the car back) and
// now and then plain ground (0x9xx). 0 and 1 turn up for single frames (nothing found): they say nothing about the surface.
bool known_surface(int id) { return id >= 0x300; }
bool is_road(int id) { return id == 0x300 || id == 0x330; }

float smooth(float cur, float target, float dt, float tau)
{
	float k = 1.0f - std::exp(-dt / tau);
	return cur + (target - cur) * k;
}

float wrap(float a)   // to -pi..pi
{
	while (a > PI_F) a -= 2.0f * PI_F;
	while (a < -PI_F) a += 2.0f * PI_F;
	return a;
}
}

void FfbModern::add_jolt(float amp, float hz, float decay, float first)
{
	if (amp < 0.01f) return;
	Jolt &j = m_jolts[m_next_jolt];
	m_next_jolt = (m_next_jolt + 1) % 6;
	j.amp = std::min(amp, 1.0f);
	j.hz = hz * (0.55f + 0.45f * std::min(m_speed_n, 1.0f));   // (hit slowly, the same thing is a duller knock)
	j.decay = decay;
	j.phase = first < 0 ? PI_F : 0.0f;   // (the first swing to the left: half a turn on)
}

void FfbModern::frame(const Telemetry &t, float arcade, float steer, float pedal)
{
	m_arcade = arcade;
	m_steer = steer;
	// ---- the double press: the accelerator let go and pressed again at once, and the car speeds up -----------------
	// (every vblank, before the test for an unchanged game state below.) A press counts at 60 % of the pedal's travel,
	// a release below 30 %; pressed again within 0.4 s of letting go is a double press, however long the first press
	// was (a tap and a tap, or the pedal pumped in a race). Then for 1.6 s the wheel shakes for as long as
	// the car gains speed, the harder the faster it does (the user, 17 December 2026: "wenn man einen double press macht
	// und das auto beschleunigt muss das lenkrad rütteln"). The speed's rise is measured, not the game's own boost: it
	// is the same in all four games.
	{
		const float gas = pedal >= 0 ? pedal : t.throttle;
		constexpr float kVblank = 1.0f / 58.0f;
		m_since_release += kVblank;
		m_boost_window = std::max(0.0f, m_boost_window - kVblank);
		if (!m_pedal_down && gas > 0.6f)
		{
			m_pedal_down = true;
			if (m_since_release < 0.4f && t.valid) { m_boost_window = 1.6f; m_boost_quiet = 0; }
		}
		else if (m_pedal_down && gas < 0.3f) { m_pedal_down = false; m_since_release = 0; }
		// the speed's rise per second, from the vblanks on which the game moved the car
		if (t.valid && m_prev_speed >= 0 && t.speed != m_prev_speed)
		{
			const float rise = (t.speed - m_prev_speed) / (kVblank * float(std::clamp(m_steps + 1, 1, 4)));
			m_accel += (rise - m_accel) * 0.5f;
		}
		else if (!t.valid) m_accel = 0;
		m_prev_speed = t.valid ? t.speed : -1.0f;
		m_boost_target = 0;
		if (m_boost_window > 0 && m_pedal_down && t.valid && !t.spin && !t.wreck)
		{
			// (8 speed units a second: the car clearly gains; 60 and more: the shake at its strongest)
			if (m_accel > 8.0f) { m_boost_quiet = 0; m_boost_target = std::clamp(0.35f + 0.65f * (m_accel - 8.0f) / 52.0f, 0.0f, 1.0f); }
			else if ((m_boost_quiet += kVblank) > 0.2f) m_boost_window = 0;   // (it stopped speeding up: over)
		}
		if (!m_pedal_down) m_boost_window = 0;
	}
	// ---- the engine revved, standing or slow: the start line -----------------------------------------------------------
	// As the user's Linux and Windows loaders make it for Cruis'n Blast and The Fast and the Furious (cruisnBlastFfb.c,
	// rawthrills_ffb.cpp; the user, 17 December 2026: "die funktionieren dort sehr gut, vor allem wenn es um das revven
	// beim anfang der runde geht"): the revs shake the wheel, 12 Hz idling to 50 Hz at the top, more on the throttle; revved
	// hard, the engine's torque rocks the car: the wheel jerked to the left while the revs rise, back as they settle; the
	// rev limiter buzzes. Faded out by 25 speed units, where the road takes over. Every vblank, before the test for an
	// unchanged game state below: standing, the game's car does not change but its revs do.
	// The revs: USA's and World's 0 .. about 48, Exotica's 0 .. 47 (its limiter), measured on the start line (pumped,
	// they rise 1.3 to 2 a vblank). Off Road Challenge keeps none that follow the throttle: made from the pedal there, up
	// in 0.4 s, down in 0.5 s, as the engine's sound goes.
	{
		const float gas = std::clamp(pedal >= 0 ? pedal : t.throttle, 0.0f, 1.0f);
		constexpr float kVblank = 1.0f / 58.0f;
		if (!t.valid || t.wreck)
		{
			m_rev_model = m_rev_s = 0; m_rev_prev = -1; m_rev_kick = m_rev_amp = m_limit = 0;
			m_gear = m_gear_new = 0; m_gear_for = 0;
		}
		else
		{
			m_rev_model += std::clamp(gas - m_rev_model, -kVblank / 0.5f, kVblank / 0.4f);
			const bool own = !t.game_force || t.feel;   // (the game's own revs; Rush has them beside its own force)
			const float revs = own ? std::clamp(t.rpm / 47.0f, 0.0f, 1.0f) : m_rev_model;
			m_rev_s += (revs - m_rev_s) * std::min(kVblank / 0.06f, 1.0f);   // (USA's revs move in steps of 4)
			const float rise = m_rev_prev >= 0 ? (m_rev_s - m_rev_prev) / kVblank : 0.0f;   // full revs a second
			m_rev_prev = m_rev_s;
			const float slow = 1.0f - std::clamp(t.speed / 25.0f, 0.0f, 1.0f);
			const bool air = t.air_front && t.air_rear;
			// the jerk: rising faster than 0.4 of the range a second (the loaders' 3000 of 7500 revs), to 0.25 at most
			if (rise > 0.4f) m_rev_kick += std::min(0.25f * (rise - 0.4f), 0.035f) * (kVblank / 0.01f) * slow;
			m_rev_kick = std::clamp(m_rev_kick * std::exp(-kVblank / 0.12f), 0.0f, 0.25f);
			m_rev_amp = air ? 0.0f : (0.03f + 0.07f * m_rev_s + 0.04f * gas) * slow;
			// (the fuller set: the kick carries the revving, the shaking stays under it)
			if (t.feel && !air) m_rev_amp = ((t.game_force ? 0.030f : 0.015f) + 0.065f * m_rev_s + 0.02f * gas) * slow;
			m_gas = gas;
			if (t.feel)
			{
				// off the line with the foot down the driven tyres spin: until some 45 mph, less and less (the game has no such
				// thing, only its revs' climb; a gentle start has none)
				if (t.speed < 2.0f) m_stood = true;
				else if (gas < 0.6f || t.speed > 65.0f || air) m_stood = false;
				m_burn = m_stood && t.speed >= 2.0f ? (gas - 0.6f) / 0.4f * (1.0f - t.speed / 65.0f) : 0.0f;
				// (in the top gear at full speed the revs stay above the limiter's: no buzz there)
				if (t.gear >= 4) m_limit *= slow;
				// A gear change: the drivetrain's jolt (step()), once the new gear has held a tenth of a second: with the wheels
				// spinning on loose ground California Speed's automatic jumps between two gears from picture to picture
				if (t.gear != m_gear_new) { m_gear_new = t.gear; m_gear_for = 0; }
				else m_gear_for += kVblank;
				// (the Rush games: a gearbox shifted by hand is in no gear while the lever travels - the record's gear is 0 then,
				// with the clutch too. The gear before stays the one held and the jolt comes as the next goes in: until 25
				// December 2026 a neutral of more than a tenth of a second became "the gear held" and a change through it
				// played nothing, which is every change of an H-pattern shifter - the user: "ich konnte kein Schalten
				// spueren". Their gears do not jump as California Speed's do: half the wait.)
				const bool between = t.game_force && m_gear_new < 1;
				if (!between && m_gear_for > (t.game_force ? 0.05f : 0.1f) && m_gear_new != m_gear)
				{
					if (m_gear >= 1 && m_gear_new >= 1 && t.speed > 8.0f && (m_shift_t < 0 || m_shift_t > 0.3f))
					{
						m_shift_t = 0;
						m_shift_dir = m_gear_new > m_gear ? 1.0f : -1.0f;
					}
					m_gear = m_gear_new;
				}
			}
			m_rev_hz = t.feel && t.game_force ? 10.0f + 18.0f * m_rev_s : 12.0f + 38.0f * m_rev_s;   // (step(): the Rush games' engine)
			m_limit = own && !air && revs > 0.96f && gas > 0.5f ? 0.06f * std::min((revs - 0.96f) / 0.04f, 1.0f) : 0.0f;
		}
	}
	if (!t.valid)
	{
		m_have_prev = false;
		m_t = Telemetry{};
		m_t.world = t.world;
		m_speed_n = 0;
		m_sat_target = 0;
		m_slip = m_prev_slip = 0;
		m_steps = 0;
		m_rotating = false;
		return;
	}
	// The game computes a new frame every one or two vblanks (two in the original races, one with the smooth-frames mod). Calls
	// in between see the same state and are skipped; changes per frame are normalised to two vblanks, the rate the thresholds
	// below were tuned at.
	m_steps++;
	m_bump_cool -= 1.0f / 58.0f;
	m_rut_cool -= 1.0f / 58.0f;
	m_grind_cool -= 1.0f / 58.0f;
	m_wall_cool -= 1.0f / 58.0f;
	m_car_cool -= 1.0f / 58.0f;
	if (m_have_prev && t.speed == m_prev.speed && t.y_rot == m_prev.y_rot && t.v_rot == m_prev.v_rot && t.susp_yv[1] == m_prev.susp_yv[1] &&
	    t.hits_object == m_prev.hits_object && t.hits_light == m_prev.hits_light && t.hits_wall == m_prev.hits_wall &&
	    t.hits_animal == m_prev.hits_animal && t.hits_hard == m_prev.hits_hard && t.spin == m_prev.spin && t.car_hits == m_prev.car_hits && t.wreck == m_prev.wreck)
		return;
	const float per2 = 2.0f / float(std::clamp(m_steps, 1, 4));
	m_steps = 0;
	m_t = t;
	m_speed_n = std::clamp(t.speed / TOP_SPEED, 0.0f, 1.2f);
	const float v = m_speed_n;
	// What the car drives over or into is felt by how fast it does: `sv` scales every such effect, from 15 % at walking
	// pace to all of it at full speed. (Before, they kept 30 to 55 % of their strength at a crawl - the user, 27 November
	// 2026: "wenn man nicht so schnell ist, muss das entsprechend reagieren".) Hits by other cars go by the closing speed
	// the game gives, landings by the fall, Off Road Challenge's hits by the truck's acceleration.
	const float sv = 0.15f + 0.85f * std::min(v, 1.0f);

	// ---- front tyre slip angle ----------------------------------------------------------------------------------
	// The game's angles grow to the left. The front wheels point at (heading + wheel angle); the car travels along vrot.
	// The tyres' angle to the travel direction is the slip; the aligning torque tries to reduce it, so it is
	// "slip positive to the right -> push the wheel to the left".
	float slip_left = wrap((t.y_rot + t.turn) - t.v_rot);
	float slip_right = -slip_left;                       // positive = tyres point more right than the car moves
	if (t.speed < 4.0f) slip_right = 0;                  // hardly moving: no meaningful direction of travel
	m_slip = slip_right;

	// peak-and-fall-off: the force grows with slip up to the grip limit, then drops (understeer feels light)
	float grip = 1.0f - std::clamp((t.skid - 0.35f) / 0.65f, 0.0f, 1.0f) * 0.55f * m_c.understeer;
	float peak = 0.22f;                                   // slip (rad) at the force maximum
	float mag = std::tanh(std::fabs(slip_right) / peak);
	float fall = std::fabs(slip_right) > 0.5f ? std::max(0.55f, 1.0f - (std::fabs(slip_right) - 0.5f) * 0.5f) : 1.0f;
	float speed_scale = 0.12f + 0.88f * std::clamp(t.speed / 170.0f, 0.0f, 1.0f);
	float sat_right = -(slip_right >= 0 ? 1.0f : -1.0f) * mag * fall * grip * speed_scale * 0.60f;   // resists the slip
	m_sat_target = sat_right * m_c.aligning;

	// ---- spin-out ---------------------------------------------------------------------------------------------------
	// The game turns the car by d_rot every frame (0.1 rad in a real spin, 0.02 in the straight kick-back after a hard hit).
	// The front wheels are dragged along the direction of travel, so the wheel is thrown against the rotation and stays there
	// until the car stops turning: one held force instead of the aligning torque, which would flip with every half turn.
	// Not only the spins the game flags: whenever the car turns about itself on the road - quickly (0.05 rad a frame of
	// two vblanks, three times a hard corner) while it moves clearly across its length - the wheel goes with it the
	// same way, in every game (the user, 17 December 2026: "wenn das auto sich auf der straße dreht muss ffb mitgehen").
	// The turn is taken per two vblanks, so that a game that moves its car every vblank (Exotica) gives the same force.
	const float rot_right = -t.d_rot * per2;
	const float across = t.game_force ? std::fabs(t.lat_vel) / std::max(5.0f, t.speed * (152.0f / 290.0f)) : std::fabs(slip_right);
	const bool was_rotating = m_rotating;
	// (not in the air: over a crest the flight's direction is not the car's travel; Off Road flags its turns in the air.
	// And for two of the game's frames in a row: in a crash the car's velocity can jump for one frame.)
	const bool turning = !t.wreck && !t.air_front && !t.air_rear && t.speed > 12.0f && std::fabs(rot_right) > (was_rotating ? 0.03f : 0.05f) && across > (was_rotating ? 0.3f : 0.45f);
	m_turn_frames = turning ? m_turn_frames + 1 : 0;
	m_rotating = t.spin || (turning && (was_rotating || m_turn_frames >= 2));
	if (m_rotating && std::fabs(rot_right) > 0.004f) m_spin_dir = rot_right > 0 ? -1.0f : 1.0f;
	if (!m_rotating) m_spin_dir = 0;
	m_spin_target = m_spin_dir * std::min(0.85f, 0.35f + std::fabs(rot_right) * 4.5f) * m_c.spin;
	if (t.feel && !t.wreck && !t.air_front)
	{
		// The fuller set: the car slides. The tyres let go and the wheel turns by itself to where the car goes (the
		// countersteer), the stronger the further it is out; as they bite again it snaps back.
		const float far_out = std::fabs(t.slide), way = t.slide >= 0 ? -1.0f : 1.0f, share = std::min(m_c.skid / 0.10f, 2.0f);
		m_sat_target = m_sat_target * (1.0f - 0.35f * far_out) + way * 0.34f * far_out * share * speed_scale;
		if (far_out > m_slid) m_slid = far_out;
		else m_slid = std::max(far_out, m_slid - 0.06f);
		if (m_slid > 0.45f && far_out < 0.12f)
		{
			m_kick = -way * 0.22f * m_slid * share * speed_scale;
			m_kick_decay = 14.0f;
			m_slid = far_out;
		}
	}
	else m_slid = 0;
	if (m_rotating || t.wreck) m_sat_target = 0;
	if (t.wreck) m_spin_target = 0;      // a somersault is felt as the wheel being torn to and fro (step), not as a held throw
	if (known_surface(t.onroad)) m_off_road = !is_road(t.onroad);
	if (!t.game_force || !t.contact) m_scrape_target = 0;
	// along a wall: held towards it, the harder the faster, and the metal's rattle
	if (t.feel && t.scrape != 0 && !t.wreck)
	{
		m_scrape_target = t.scrape * m_c.collision * 0.40f * sv;
		if (m_grind_cool <= 0) { add_jolt(m_c.collision * 0.30f * sv, 31.0f, 16.0f, t.scrape); m_grind_cool = 0.09f; }
	}
	if (!t.valid) m_terrain_target = 0;
	m_pull_target = t.surf_amp >= 0 ? t.surf_pull : 0.0f;

	if (m_have_prev)
	{
		const Telemetry &p = m_prev;

		// abrupt change of the slip angle between two frames = something hit the car: a kick that pulls the same way
		// the aligning torque will pull (towards the direction the car now travels relative to the wheels)
		float dslip = wrap(m_slip - m_prev_slip);
		if (std::fabs(dslip) * per2 > 0.06f && t.speed > 15.0f && !m_rotating && !was_rotating)
		{
			float amp = std::min(0.9f, (std::fabs(dslip) - 0.04f) * 3.0f) * sv * m_c.impact;
			m_impact = (dslip > 0 ? -1.0f : 1.0f) * amp;   // slip grew to the right -> wheel jerked left
			m_impact_decay = 8.0f / m_c.len_impact;
		}

		// leaving the road: a tug towards the side the wheel dropped off
		if (known_surface(p.onroad) && known_surface(t.onroad) && is_road(p.onroad) && !is_road(t.onroad))
		{
			// dist_to_center is positive to the left of the road centre in the game's convention (like its angles)
			float side = t.dist_to_center >= 0 ? -1.0f : 1.0f;
			m_kick = side * m_c.kerb * 0.32f * sv;
			m_kick_decay = 9.0f / m_c.len_kerb;
		}

		if (t.feel)
		{
			// back onto the road: half the tug, the other way
			if (known_surface(p.onroad) && known_surface(t.onroad) && !is_road(p.onroad) && is_road(t.onroad))
			{
				m_kick = (t.dist_to_center >= 0 ? 1.0f : -1.0f) * m_c.kerb * 0.16f * sv;
				m_kick_decay = 12.0f / m_c.len_kerb;
			}
		}

		// another car touches the car (the game's car collision routine, from any side). The closing speed sets the strength:
		// 20 is what the game calls a big bump, above 50 it may spin the car. A push to the side the other car came from -
		// "a hit from the left jerks the wheel left" (the launcher's help): the front wheel it caught is pressed back - the
		// more, the more it came from the side; a shake whose first swing goes the same way; and when it came from behind
		// a second, slower knock: the car is shoved forward. The side is where the other car was (Telemetry::car_hit_side),
		// in all four games alike; before 17 December 2026 USA and World took it from the turn the game gave the car (no
		// push when that was small) and Exotica the other way round (the user: "in die richtige richtung").
		const bool hit_car = t.car_hits != p.car_hits;
		if (hit_car && m_car_cool <= 0)
		{
			const float inten = std::clamp(t.car_hit_speed / 60.0f, 0.0f, 1.0f);
			const float amp = m_c.collision * (0.35f + 0.50f * inten);
			const float dir = t.car_hit_side != 0 ? t.car_hit_side : std::fabs(t.car_hit_rot) > 0.0005f ? (t.car_hit_rot > 0 ? 1.0f : -1.0f) : 0.0f;
			const float beside = std::clamp((t.car_hit_lat - 0.1f) / 0.5f, 0.0f, 1.0f);
			add_jolt(amp * 0.6f, 13.0f, 9.0f / m_c.len_collision, dir < 0 ? -1.0f : 1.0f);
			if (t.car_hit_long < -0.4f) add_jolt(amp * 0.7f, 7.0f, 6.0f / m_c.len_collision);
			if (!m_rotating && dir != 0 && beside > 0)
			{
				m_impact = dir * amp * (0.35f + 0.55f * beside);
				m_impact_decay = 8.0f / m_c.len_collision;
			}
			m_car_cool = 0.12f;
		}

		// bump reported by the game (rails, and the "big collision" flag of a car hit, which is felt above already)
		if (t.bump > p.bump && !hit_car) add_jolt(m_c.bump * (0.08f + 0.04f * std::min(t.bump, 10)) * sv, 28.0f, 9.0f / m_c.len_bump);

		// vertical suspension speed spikes (potholes, road seams, jumps)
		float worst = 0;
		for (int i = 1; i < 5; i++) worst = std::max(worst, std::fabs(t.susp_yv[i] - p.susp_yv[i]) * per2);
		if (worst > 6.0f && t.air_front == 0 && t.air_rear == 0 && m_bump_cool <= 0 && !t.wreck)
		{
			add_jolt(m_c.bump * std::min(0.35f, worst / 80.0f) * sv, 34.0f, 12.0f / m_c.len_bump);
			m_bump_cool = 0.15f;
		}

		// objects the car runs into (counted at the game's collision routine, COLSGCK: every sign, post, lamp, bush, barrel,
		// barrier, cone, tree and animal at the roadside): a short push to the side the object was on (they stand at
		// the road's edges: left of the centre line -> the left front wheel hit it) plus one short knock
		const float side = t.dist_to_center >= 0 ? -1.0f : 1.0f;
		const bool hit_obj = t.hits_object != p.hits_object, hit_bush = t.hits_light != p.hits_light;
		const bool hit_wall = t.hits_wall != p.hits_wall && m_wall_cool <= 0;
		const bool hit_animal = t.hits_animal != p.hits_animal, hit_hard = t.hits_hard != p.hits_hard;
		if (hit_animal)   // a cow or a deer: heavier than a sign
		{
			m_thud += side * m_c.object * 0.80f * sv; m_thud_decay = 16.0f / m_c.len_object;
			add_jolt(m_c.object * 0.65f * sv, 11.0f, 12.0f / m_c.len_object);
		}
		if (hit_hard)     // a tree or a pole stops the car: a hard knock (the loss of speed itself is not added on top)
		{
			m_thud += side * m_c.collision * 0.80f * sv; m_thud_decay = 16.0f / m_c.len_collision;
			add_jolt(m_c.collision * 0.65f * sv, 12.0f, 11.0f / m_c.len_collision);
		}
		if (hit_obj)      // signs, posts, lamps, barrels, barriers, cones
		{
			m_thud += side * m_c.object * 0.70f * sv; m_thud_decay = 16.0f / m_c.len_object;
			add_jolt(m_c.object * 0.52f * sv, 14.0f, 15.0f / m_c.len_object);
		}
		if (hit_bush)     // sage brush, flying parts
		{
			m_thud += side * m_c.object * 0.26f * sv; m_thud_decay = 16.0f / m_c.len_object;
			add_jolt(m_c.object * 0.30f * sv, 18.0f, 16.0f / m_c.len_object);
		}
		if (hit_wall)
		{
			m_thud += side * m_c.collision * 0.65f * sv; m_thud_decay = 16.0f / m_c.len_collision;
			add_jolt(m_c.collision * 0.45f * sv, 12.0f, 14.0f / m_c.len_collision);
			m_wall_cool = 0.3f;
		}

		// Cruis'n USA and Cruis'n World: the front axle moves the wheel as well (the user, 27 November 2026, after Off Road
		// Challenge got it: "die Reaktion der Vorderachse auf das Lenkrad auch in World und USA"). The same rule - to the
		// side of the front wheel that is pressed in faster - from the two front points' height above the road, milder
		// than in the dirt: roads are smooth, and it must not fight the aligning torque.
		if (!t.game_force)
		{
			m_terrain_target = 0;
			if (!t.air_front && !t.spin && !t.wreck && !p.air_front)
			{
				const float dl = (t.susp_dy[2] - p.susp_dy[2]) * per2, dr = (t.susp_dy[1] - p.susp_dy[1]) * per2;
				m_terrain_target = std::clamp(m_c.bump * 1.5f * std::clamp((dl - dr) / 4.0f, -1.0f, 1.0f) * (0.30f + 0.70f * std::min(v, 1.0f)), -0.50f, 0.50f);
			}
		}

		// Off Road Challenge (the steering force is the game's own; of the truck only speed, grip and the wheels are known).
		// Dirt, ruts and jumps: the wheel is torn to the side of the front wheel that is hit harder, as far as the
		// suspension moved in this picture; when both move alike, to one side and then the other. And what the truck runs
		// into - other trucks, rocks, walls, the things beside the track - shows as a jump of its sideways speed or its turn
		// rate, or as speed lost at once: a knock, and a push to the side the truck is thrown to.
		if (t.game_force)
		{
			const float dl = (t.susp_dy[2] - p.susp_dy[2]) * per2, dr = (t.susp_dy[1] - p.susp_dy[1]) * per2;
			const float worst_front = std::max(std::fabs(dl), std::fabs(dr));
			// The ground moves the wheel - a truck in the dirt has no power steering (the user, 27 November 2026: bumps
			// and waves must really take the wheel along, not only shake it). The front wheel that is pressed in faster
			// is the one the ground pushes back, and the wheel turns to its side; a little also to the side of the wheel
			// that stands deeper (a slope across the track). A force that follows the ground from picture to picture
			// (smoothed in step()), on top of the knocks below. Kerbs' and bumps' strength (`bump`) sets it; in this game
			// it is two and a half times what the setting gives the Cruis'n games, where bumps are a detail.
			m_terrain_target = 0;
			if (!(t.air_front && t.air_rear) && !t.wreck)
			{
				const float push = std::clamp((dl - dr) / 9.0f, -1.0f, 1.0f);                           // (pressed in = the travel falls)
				// The lean only as it changes: a slope across the track held the wheel to one side for as long as it lasted,
				// seconds on end, "als wäre die Mitte nicht richtig" (the user, 14 December 2026). Now it is felt when the
				// truck tips into it and fades within about a second; the push above (the ground's knocks) is untouched.
				const float lean_now = std::clamp((t.susp_dy[2] - t.susp_dy[1]) / 26.0f, -1.0f, 1.0f);
				m_lean_ref += (lean_now - m_lean_ref) * (1.0f - std::exp(-(2.0f / per2) / 58.0f / 0.9f));
				const float lean = lean_now - m_lean_ref;
				m_terrain_target = std::clamp(m_c.bump * 2.5f * (0.80f * push + 0.20f * lean) * (0.30f + 0.70f * std::min(v, 1.0f)), -0.85f, 0.85f);
			}
			const float rear = std::max(std::fabs(t.susp_dy[3] - p.susp_dy[3]), std::fabs(t.susp_dy[4] - p.susp_dy[4])) * per2;
			if (worst_front > 2.2f && m_rut_cool <= 0)
			{
				float dir = std::fabs(dr) - std::fabs(dl);
				if (std::fabs(dir) < 0.6f) { m_rut_side = -m_rut_side; dir = m_rut_side; }
				const float amp = std::min(0.9f, m_c.bump * 2.0f * std::clamp(worst_front / 12.0f, 0.18f, 0.85f) * sv);
				if (amp > std::fabs(m_impact)) { m_impact = (dir > 0 ? 1.0f : -1.0f) * amp; m_impact_decay = 13.0f / m_c.len_bump; }
				add_jolt(amp * 0.6f, 22.0f, 11.0f / m_c.len_bump);
				m_rut_cool = 0.07f;
			}
			else if (rear > 4.0f && m_rut_cool <= 0) { add_jolt(m_c.bump * std::clamp(rear / 30.0f, 0.1f, 0.5f) * sv, 26.0f, 12.0f / m_c.len_bump); m_rut_cool = 0.07f; }
			// The Rush games: the road's waves. Their roads rise and fall in long swells, which the game's own force (the
			// tyres' torque) does not know and which are far too slow for the knocks above, set for a truck in the dirt:
			// "sowas wie Bodenwellen spuert man nicht" (the user, 26 December 2026). Two parts, both from the front springs:
			// the load on the wheels against its own mean of the last second and a half - the wheel is pressed to one side
			// in a dip and let off over the crest, to the side whose spring was pressed in further as the wave began - and
			// one spring worked harder than the other, which turns the wheel to its side. A flat road gives nothing.
			// Between them a single edge, too small for the knocks above, is a light tap.
			m_wave_target = 0;
			if (t.front_load >= 0)
			{
				if (t.air_front || t.wreck || p.air_front) m_wave_new = true;   // (the touch-down has its own knock)
				else
				{
					if (m_wave_new) { m_wave_new = false; m_load_ref = 1.0f; }
					m_load_ref += (std::min(t.front_load, 2.0f) - m_load_ref) * (1.0f - std::exp(-(2.0f / per2) / 58.0f / 1.5f));
					const float wave = t.front_load - m_load_ref, roll = (t.front_roll - p.front_roll) * per2;   // (millimetres in two vblanks)
					if (std::fabs(wave) < 0.04f && std::fabs(t.front_roll) > 1.0f) m_wave_side = t.front_roll > 0 ? -1.0f : 1.0f;
					const float share = std::min(m_c.bump / 0.30f, 3.0f) * (0.30f + 0.70f * std::min(v, 1.0f)) * std::min(v / 0.05f, 1.0f);
					m_wave_target = share * (0.25f * m_wave_side * std::tanh(wave * 1.6f) - 0.17f * std::tanh(roll / 9.0f));
					if (worst_front > 0.35f && worst_front <= 2.2f && m_rut_cool <= 0)
					{
						add_jolt(share * 0.07f * (0.4f + 0.6f * worst_front / 2.2f), 24.0f, 14.0f / m_c.len_bump, std::fabs(dr) > std::fabs(dl) ? 1.0f : -1.0f);
						m_rut_cool = 0.07f;
					}
				}
			}
			// Hits. The game keeps the truck's acceleration sideways (below 1 in a drive, 15 to 35 when a wall or a truck
			// meets it) and along its length (-4 to -9 in a hit from the front). The wheel is torn to the side the truck
			// was hit on: pushed to the right means the wall or the other truck is on the left, and the left front wheel
			// is what it caught.
			const float side = t.lat_acc, was = p.lat_acc;
			const float to = side > 0 ? -1.0f : 1.0f;   // (towards what was hit; positive = the wheel to the right)
			const bool fresh = std::fabs(side) > 3.5f && std::fabs(side) - std::fabs(was) > 2.0f;
			const bool front = t.long_acc < -3.5f && t.long_acc - p.long_acc < -2.5f;
			if ((fresh || front) && m_car_cool <= 0)
			{
				const float hard = std::max(std::fabs(side) / 30.0f, front ? -t.long_acc / 10.0f : 0.0f);
				// (A hit has to stand out from the ground, which is strong in this game - the user, 27 November 2026: hits
				// "gehen noch unter". So: 1.6 times what the setting gives the Cruis'n games, a longer pull to the side,
				// and for a third of a second the ground's effects are held down. A second, slow knock was tried and
				// taken out: its first swing went against the pull and halved it.)
				const float amp = std::min(0.95f, m_c.collision * 1.6f * std::clamp(0.45f + 0.55f * hard, 0.0f, 1.0f));
				add_jolt(amp * 0.5f, 16.0f, 10.0f / m_c.len_collision);
				if (std::fabs(side) > 2.0f) { m_impact = to * amp; m_impact_decay = 4.0f / m_c.len_collision; }
				else add_jolt(amp * 0.5f, 9.0f, 7.0f / m_c.len_collision);   // (from the front: no side, a heavier knock)
				m_duck = 0.33f;
				m_car_cool = 0.18f;
			}
			// ...and while it grinds along the wall or the truck, the wheel is held that way and shakes
			m_scrape_target = 0;
			if (t.contact && std::fabs(side) > 3.0f)
			{
				m_scrape_target = to * m_c.collision * std::clamp(std::fabs(side) / 45.0f, 0.08f, 0.40f);
				if (m_grind_cool <= 0) { add_jolt(m_c.collision * std::clamp(0.10f + std::fabs(side) / 80.0f, 0.0f, 0.35f) * sv, 31.0f, 16.0f); m_grind_cool = 0.09f; }
			}
		}

		// collision: a big loss of speed in one frame (one knock, not a rattle). Skipped when one of the hits above explains it.
		float dv = p.speed - t.speed;
		if (dv * per2 > 5.0f && (t.bump > 0 || t.spin || dv * per2 > 10.0f) && !hit_obj && !hit_wall && !hit_bush && !hit_animal && !hit_hard && !hit_car)
			add_jolt(m_c.collision * std::min(0.6f, 0.2f + dv / 50.0f), 14.0f, 14.0f / m_c.len_collision);

		// the somersault starts with a slam and ends with the car crashing back onto its wheels
		if (t.wreck && !p.wreck) { add_jolt(m_c.collision * 0.8f, 12.0f, 8.0f / m_c.len_collision); m_wreck_ph = 0; }
		if (!t.wreck && p.wreck) add_jolt(m_c.landing * 0.9f, 16.0f, 6.0f / m_c.len_landing);

		// spin-out start: a slam in the direction the wheel is about to be held
		if (m_rotating && !was_rotating && m_spin_dir != 0)
		{
			m_impact = m_spin_dir * 0.35f * m_c.spin;
			m_impact_decay = 10.0f;
		}

		// touching down: the longer the flight, the harder. A heavy, slow knock as the springs bottom out, a quicker one on
		// top, and the wheel thrown to the side whose front wheel hit first (it is pressed in more). The user, 14 December
		// 2026: "Aufprall macht nichts bei Landung" - a hop over a seam (a few frames) stays light, a real jump is a slam.
		bool was_air = p.air_front || p.air_rear, now_air = t.air_front || t.air_rear;
		if (was_air && !now_air && !t.wreck)
		{
			const float hang = std::clamp((m_air_time - 0.04f) / 0.45f, 0.0f, 1.0f);   // (0 for a hop, 1 from half a second)
			const float amp = m_c.landing * std::clamp(0.25f + 0.30f * std::min(v, 1.0f) + 0.55f * hang, 0.0f, 1.0f);
			add_jolt(amp, 8.0f, 5.0f / m_c.len_landing);
			add_jolt(amp * 0.45f, 22.0f, 9.0f / m_c.len_landing);
			const float tilt = std::clamp((t.susp_dy[1] - t.susp_dy[2]) / 30.0f, -1.0f, 1.0f);   // (right front pressed in more: < 0)
			if (std::fabs(tilt) > 0.15f && amp > std::fabs(m_impact)) { m_impact = (tilt < 0 ? 1.0f : -1.0f) * amp * 0.5f * std::fabs(tilt); m_impact_decay = 9.0f / m_c.len_landing; }
			m_duck = std::max(m_duck, 0.15f + 0.2f * hang);
		}
		if (!now_air) m_air_time = 0;
	}
	m_prev = t;
	m_prev_slip = m_slip;
	m_have_prev = true;
}

float FfbModern::step(double dt)
{
	const float fdt = float(dt);
	const Telemetry &t = m_t;
	float out = 0;   // In a race, synthesize force from telemetry for both games.
	float vib = 0;

	if (t.valid)
	{
		const float v = m_speed_n;

		// aligning torque and centring, smoothed a little so that single frames do not click
		m_sat = smooth(m_sat, m_sat_target, fdt, 0.012f);
		float centre = -m_steer * (0.04f + 0.30f * std::clamp(t.speed / 170.0f, 0.0f, 1.0f)) * m_c.centering;
		// (The Rush games: their own force, added at the end, is the front tyres' aligning torque and centres the wheel by
		// itself, up to 62 % of the wheel's force at strength 100. With this spring on top the wheel was centred twice, 84 %
		// at the most: "scheint sehr stark auch bei 40%, warum? berechnen wir was doppelt?", the user, 26 December 2026)
		if (t.game_force && t.feel) centre = 0;
		// Standing or crawling, a real wheel is heavy: the tyres scrub on the spot. The physics above give nothing there (no
		// speed, no slip), so the wheel was limp. Two parts, both fading out by 40 speed units (about 20 mph) where the
		// aligning torque has taken over:
		//  * a soft spring towards the centre, from the wheel position smoothed between the frames' samples;
		//  * resistance against turning. That one must not be computed here: the position arrives 60 times a second in
		//    coarse steps, and a force made from its differences is grainy ("sand in the gears"). The wheel's own damper
		//    effect does it from the real wheel speed; here only its amount is set.
		const float still = 1.0f - std::clamp(t.speed / 40.0f, 0.0f, 1.0f);
		m_steer_s = smooth(m_steer_s, m_steer, fdt, 0.03f);
		centre += -m_steer_s * 0.16f * still * m_c.standstill;
		m_damper = std::clamp(0.55f * still * m_c.standstill, 0.0f, 1.0f);
		bool air_all = t.air_front && t.air_rear;
		bool air_front = t.air_front != 0;
		if (air_all || air_front) m_air_time += fdt;
		// In the air the front wheels carry no load: no aligning torque, no centring, no resistance - the wheel goes light
		// and free (the user, 14 December 2026: "In der Luft hat man noch Widerstand"). It kept 10 % before, and the damper
		// and the ground's effects ran on. `air` (the setting) is how much of it goes: 1 all of it.
		m_air = smooth(m_air, (air_all || air_front) ? 1.0f : 0.0f, fdt, (air_all || air_front) ? 0.05f : 0.03f);
		float airs = 1.0f - std::min(1.0f, m_air * std::min(1.0f, m_c.air));
		out += m_c.master * (m_sat + centre) * airs * (t.wreck ? 0.0f : 1.0f);

		// somersault: the front wheels slam onto the road, leave it, slam down the other way round: the wheel is torn to one
		// side and back, a good three times a second, for as long as the car tumbles
		if (t.wreck) m_wreck_ph += TWO_PI * 3.4 * dt;
		const float wreck_target = t.wreck ? (std::sin(m_wreck_ph) >= 0 ? 1.0f : -1.0f) * 0.8f * m_c.spin : 0.0f;
		m_wreck_force = smooth(m_wreck_force, wreck_target, fdt, 0.022f);
		out += m_c.master * m_wreck_force;

		// directional kick from impacts and spins
		m_impact *= std::exp(-m_impact_decay * fdt);
		if (std::fabs(m_impact) < 0.002f) m_impact = 0;
		out += m_c.master * std::clamp(m_impact, -0.9f, 0.9f);

		// spin-out: fast onto the side, slowly back when the car has stopped turning
		m_spin_force = smooth(m_spin_force, m_spin_target, fdt, std::fabs(m_spin_target) > std::fabs(m_spin_force) ? 0.035f : 0.25f);
		out += m_c.master * m_spin_force;

		// object hits: a push of ~60 ms
		m_thud *= std::exp(-m_thud_decay * fdt);
		if (std::fabs(m_thud) < 0.002f) m_thud = 0;
		out += m_c.master * std::clamp(m_thud, -0.7f, 0.7f);

		// continuous vibration targets
		// off the road (grass, dirt, gravel): a soft, uneven swell that gets quicker and stronger with speed. It was 9 to
		// 35 Hz with a second, higher tone in it and half its strength already at a crawl - too quick and too sharp for
		// grass (the user, 27 November 2026). Now 5 to 17 Hz, the one tone with a slow unevenness, and by speed.
		const float sv = 0.15f + 0.85f * std::min(v, 1.0f);
		float surf = 0, hz = 5.0f + 12.0f * v, grain = 0, drag = 0;
		if (t.surf_amp >= 0)
		{
			// (Off Road Challenge: the ground the game has under the front wheels - asphalt, dirt, sand, water, grass,
			// planks, gravel - each with its own strength, pitch and hardness: MidVUnit::offroad_telemetry)
			if (!t.wreck) surf = t.surf_amp * sv * std::clamp(v / 0.04f, 0.0f, 1.0f) * 1.6f;
			hz = std::max(5.0f, t.surf_hz * (0.30f + 0.70f * v));
			grain = t.surf_grain;
			drag = t.surf_drag;
		}
		else if (m_off_road && !t.wreck && !(t.air_front && t.air_rear))
			surf = (t.onroad == 0x320 ? 0.42f : 0.33f) * sv * std::clamp(v / 0.04f, 0.0f, 1.0f);
		surf *= m_c.surface;
		m_grain = smooth(m_grain, grain, fdt, 0.08f);
		m_drag = smooth(m_drag, drag, fdt, 0.15f);
		// held towards the wall it grinds along; drawn to the side whose wheel is on the heavier ground (one wheel in
		// the sand beside the track); and on loose ground or in water the wheel is heavier to turn
		m_scrape = smooth(m_scrape, m_scrape_target, fdt, 0.05f);
		m_pull = smooth(m_pull, m_pull_target * 0.16f * std::clamp(v / 0.15f, 0.0f, 1.0f) * m_c.surface, fdt, 0.12f);
		m_terrain = smooth(m_terrain, m_terrain_target, fdt, 0.035f);
		m_duck = std::max(0.0f, m_duck - fdt);
		const float under = m_duck > 0 ? 0.20f : 1.0f;   // (a hit stands alone)
		surf *= under;
		m_wave = smooth(m_wave, m_wave_target, fdt, 0.03f);
		out += m_c.master * (m_scrape + m_pull + (m_terrain + m_wave) * under) * airs;
		m_damper = std::max(m_damper, m_drag * 0.5f * std::clamp(v / 0.1f, 0.0f, 1.0f) * m_c.surface) * airs;
		m_surface_amp = smooth(m_surface_amp, surf * airs, fdt, 0.06f);
		m_surface_hz = hz;

		float skid = t.skid > 0.25f ? (0.10f + 0.12f * t.skid) * t.skid * m_c.skid : 0.0f;
		if (v < 0.05f) skid = 0;
		if (!t.feel) m_skid_amp = smooth(m_skid_amp, skid * airs, fdt, 0.05f);

		float eng = (0.008f + 0.04f * std::clamp(t.rpm / 50.0f, 0.0f, 1.0f)) * m_c.engine;
		float grit = 0, brake = 0;
		if (t.feel)
		{
			// The fuller set, in strength as The Fast and the Furious' with the settings at their defaults (engine, off-road 30 %,
			// skid 10 %). The engine: a trace of its revs, more only while the car gathers way (as strong as theirs all the time it
			// "feels like a vibrator", the user, 19 Dec 2026); standing the revving above takes over.
			const float revs = std::clamp(t.rpm / 47.0f, 0.0f, 1.0f), driving = std::clamp(t.speed / 25.0f, 0.0f, 1.0f);
			const float pull = m_gas * std::clamp(m_accel / 60.0f, 0.0f, 1.0f);
			// (The Rush games, t.game_force: the trace lies under the game's own force, 15 to 30 % of the wheel, which moves by
			// 0.4 to 0.8 % with every step of its byte - at the user's strength 50 the engine was 0.46 % and the grain below
			// 0.27 %, measured, and the user felt neither: "ich spuere in sf rush keine motor effekte oder untergrund
			// effekte", 25 December 2026. Six times the revs' part and the grain, twice the pull's there: about 2.5 % and
			// 1.7 % at that strength, still under a third of what was a vibrator in California Speed. Both stay on their
			// sliders, "Engine" and "Off-road surface".
			// Still "nicht oder kaum spuerbar" on the ClubSport V2.5 (26 December 2026), at 40 to 49 % strength: the engine was
			// 2 % of the wheel, a third of that lost to the blur below, and at 30 to 50 Hz, which a belt drive swallows. Now it
			// makes up for the strength (own_strength, at the wheel only) - 3 to 5 % of the wheel driving, some 10 % pulling away - keeps seven
			// tenths under the other effects, and runs at 10 to 28 Hz.)
			const float own_revs = t.game_force ? 6.0f : 1.0f, own_pull = t.game_force ? 2.0f : 1.0f;
			eng = m_c.engine / 0.30f * ((0.006f + 0.010f * revs) * own_revs * (1.0f - 0.5f * std::min(v, 1.0f)) + 0.030f * own_pull * pull) * driving * airs;
			// the asphalt's grain, and the tyres at the limit under hard braking
			const bool road = is_road(t.onroad) && !t.wreck;
			grit = road ? 0.008f * (t.game_force ? 6.0f : 1.0f) * std::min(v, 1.0f) * m_c.surface / 0.30f * airs : 0.0f;
			brake = road && t.brake > 0.6f ? 0.08f * (t.brake - 0.6f) / 0.4f * std::clamp(v / 0.3f, 0.0f, 1.0f) * m_c.skid / 0.10f * airs : 0.0f;
			m_skid_amp = smooth(m_skid_amp, (t.skid > 0.0f ? 0.06f + 0.22f * t.skid : 0.0f) * std::clamp(v / 0.3f, 0.0f, 1.0f) * m_c.skid / 0.10f * airs, fdt, 0.04f);
			m_burn_amp = smooth(m_burn_amp, 0.22f * m_burn * m_c.skid / 0.10f, fdt, 0.04f);
			// several at once blur into one another: the strongest whole, the others at two fifths
			const float most = std::max({eng, m_surface_amp, m_skid_amp, grit, brake, 0.001f});
			eng *= t.game_force ? 0.7f + 0.3f * eng / most : 0.4f + 0.6f * eng / most; grit *= 0.4f + 0.6f * grit / most; brake *= 0.4f + 0.6f * brake / most;
		}
		m_grit_amp = smooth(m_grit_amp, grit, fdt, 0.10f);
		m_brake_amp = smooth(m_brake_amp, brake, fdt, 0.06f);
		m_engine_amp = smooth(m_engine_amp, eng, fdt, 0.15f);

		m_ph_surface += TWO_PI * m_surface_hz * dt;
		m_ph_skid += TWO_PI * 37.0 * dt;
		// engine: one pulse every engine_ms_idle ms at idle, getting quicker to engine_ms_max at full revs (rpm 0..50)
		const float rev = std::clamp(t.rpm / 50.0f, 0.0f, 1.0f);
		double eng_ms = std::clamp(double(m_c.engine_ms_idle + (m_c.engine_ms_max - m_c.engine_ms_idle) * rev), 2.0, 500.0);
		// (the fuller set: the revving's pitch, 12 to 50 Hz, so that nothing jumps as the car starts; the two settings move it)
		if (t.feel) eng_ms *= 1000.0 / (t.game_force ? 10.0 + 18.0 * rev : 12.0 + 38.0 * rev) / (130.0 - 70.0 * rev);
		m_ph_engine += TWO_PI * (1000.0 / eng_ms) * dt;
		// (one tone, its strength wandering slowly between 70 and 100 %: uneven ground, no edge in it)
		float s = m_surface_amp * float(std::sin(m_ph_surface)) * (0.85f + 0.15f * float(std::sin(m_ph_surface * 0.29 + 0.7)));
		if (m_grain > 0.01f)
		{
			// (hard ground: the swell becomes knocks - one per board, per stone)
			const float w = float(std::sin(m_ph_surface));
			const float knock = (w > 0 ? 1.0f : -1.0f) * std::pow(std::fabs(w), 0.25f);
			s = s * (1.0f - m_grain) + m_surface_amp * knock * m_grain;
		}
		float k = t.feel ? 0.0f : m_skid_amp * float(std::sin(m_ph_skid));   // (the fuller set: below)
		// (the Rush games' engine is felt alike at every strength from 25 % up: above, "own_revs")
		const float own_strength = t.feel && t.game_force ? 1.0f / std::clamp(m_c.strength, 0.25f, 1.0f) : 1.0f;
		float e = m_engine_amp * own_strength * float(std::sin(m_ph_engine));
		out += m_c.master * (s + k + e) * (m_rotating ? 0.5f : 1.0f);   // a spin is felt as the held throw, not as rattle
		if (t.feel)
		{
			m_ph_grit += TWO_PI * 45.0 * dt;
			m_ph_brake += TWO_PI * 18.0 * dt;
			// the tyres' scrub: they catch and slip by turns (the judder), lower the further the car is out
			m_ph_scrub += TWO_PI * (m_burn_amp > m_skid_amp ? 30.0 : 34.0 - 12.0 * std::min(1.0f, m_skid_amp / 0.28f)) * dt;
			m_ph_judder += TWO_PI * 7.0 * dt;
			const float scrub = std::max(m_skid_amp, m_burn_amp) * (0.65f + 0.35f * float(std::sin(m_ph_judder))) * float(std::sin(m_ph_scrub));
			out += m_c.master * scrub * (m_rotating ? 0.8f : 1.0f);
			vib += m_c.master * m_burn_amp;
			float more = m_grit_amp * float(std::sin(m_ph_grit)) + m_brake_amp * float(std::sin(m_ph_brake));
			// Loose ground is uneven (the game's is a flat plane): every few metres the wheel is tugged to one side or the other
			m_tug_wait -= fdt;
			if (m_tug_wait <= 0)
			{
				m_seed = m_seed * 1664525u + 1013904223u;
				const float r = float(m_seed >> 8) / float(1u << 24) * 2.0f - 1.0f;
				m_tug_target = (r >= 0 ? 0.4f : -0.4f) + 0.6f * r;
				m_tug_wait = (0.16f - 0.10f * std::min(v, 1.0f)) * (0.7f + 0.6f * float((m_seed >> 4) & 0xff) / 255.0f);
			}
			m_tug = smooth(m_tug, m_tug_target * m_surface_amp * 0.8f, fdt, 0.03f);
			more += m_tug;
			// a gear change: one swing there and back in 90 ms, and a knock that fades
			if (m_shift_t >= 0)
			{
				const float ms = m_shift_t * 1000.0f, k_eng = std::min(m_c.engine / 0.30f, 2.0f) * airs;
				if (ms < 90.0f) more += -m_shift_dir * 0.28f * k_eng * float(std::sin(ms * TWO_PI / 90.0));
				more += 0.20f * k_eng * std::exp(-ms / 50.0f) * float(std::sin(ms * TWO_PI / 40.0));
				vib += m_c.master * 0.4f * k_eng * std::exp(-ms / 60.0f);
				m_shift_t = m_shift_t > 0.5f ? -1.0f : m_shift_t + fdt;
			}
			out += m_c.master * more * (m_rotating ? 0.5f : 1.0f);
			vib += m_c.master * (m_grit_amp + m_brake_amp);
		}

		// the double press: a quick, even shake while the car speeds up (frame()), on and off within a tenth of a second
		m_boost = smooth(m_boost, m_boost_target * m_c.boost, fdt, m_boost_target > 0 ? 0.03f : 0.06f);
		m_ph_boost += TWO_PI * 24.0 * dt;
		out += m_c.master * 0.30f * m_boost * float(std::sin(m_ph_boost)) * airs;
		vib += m_c.master * 0.6f * m_boost;
		// the engine revved (frame()): the jerk to the left, the shake with the revs, the limiter's buzz
		m_rev_kick_s = smooth(m_rev_kick_s, m_rev_kick * m_c.rev, fdt, 0.02f);
		m_rev_amp_s = smooth(m_rev_amp_s, m_rev_amp * m_c.rev, fdt, 0.08f);
		m_limit_s = smooth(m_limit_s, m_limit * m_c.rev, fdt, 0.05f);
		m_ph_rev += TWO_PI * m_rev_hz * dt;
		m_ph_limit += TWO_PI * 18.0 * dt;
		out += m_c.master * (-m_rev_kick_s + m_rev_amp_s * own_strength * float(std::sin(m_ph_rev)) + m_limit_s * float(std::sin(m_ph_limit))) * airs;
		vib += m_c.master * (m_rev_amp_s + m_limit_s + 0.5f * m_rev_kick_s);
		vib += m_c.master * (std::fabs(m_surface_amp) + m_skid_amp + m_engine_amp);

		// kerb tug
		m_kick *= std::exp(-m_kick_decay * fdt);
		if (std::fabs(m_kick) < 0.002f) m_kick = 0;
		out += m_c.master * std::clamp(m_kick, -0.45f, 0.45f);
		vib += std::fabs(m_kick) * 0.5f + std::fabs(m_impact) * 0.5f + std::fabs(m_thud) * 0.5f + std::fabs(m_wreck_force) * 0.6f + std::fabs(m_wave) * 0.5f;

		// jolts (summed and limited so that several at once do not slam the wheel)
		float jolt_sum = 0;
		for (Jolt &j : m_jolts)
		{
			if (j.amp < 0.005f) { j.amp = 0; continue; }
			j.phase += float(TWO_PI * j.hz * dt);
			jolt_sum += j.amp * std::sin(j.phase);
			vib += m_c.master * j.amp;
			j.amp *= std::exp(-j.decay * fdt);
		}
		out += m_c.master * std::clamp(jolt_sum, -0.6f, 0.6f);
	}
	else
	{
		m_sat = m_surface_amp = m_skid_amp = m_engine_amp = m_air = m_light = 0;
		m_kick = m_impact = m_thud = m_wreck_force = m_damper = 0;
		m_scrape = m_scrape_target = m_pull = m_pull_target = m_grain = m_drag = m_terrain = m_terrain_target = m_lean_ref = m_wave = m_wave_target = 0;
		m_wave_new = true;
		m_steer_s = m_steer;
		m_spin_force = m_spin_target = m_spin_dir = 0;
		m_boost = m_boost_target = 0;
		m_rev_kick_s = m_rev_amp_s = m_limit_s = 0;
		m_shift_t = -1;
		m_slid = m_burn = m_burn_amp = 0;
		m_tug = m_grit_amp = m_brake_amp = 0;
		for (Jolt &j : m_jolts) j.amp = 0;
		out = m_c.menu * m_arcade;
	}

	// (Off Road Challenge: no slip to compute an aligning torque from; the game's own wheel force is the steering feel,
	// and the effects above come on top of it)
	// Its strength is the "Self-aligning torque" setting, as that is what steers in the other two games (it had no
	// setting at all: with that one and "Self-centring" at 0 the wheel still centred with the game's full force - a
	// tester with a direct-drive wheel, 27 November 2026). And it leaves room: the game's signal goes up to the wheel's
	// whole force, and then a hit on top of it was cut off at the limit and not felt. Above 60 % it is pressed together
	// to end at 80 %.
	if (m_t.valid && m_t.game_force)
	{
		float a = m_arcade * m_c.aligning;
		const float mag = std::fabs(a);
		if (mag > 0.6f) a = (a > 0 ? 1.0f : -1.0f) * (0.6f + 0.2f * std::tanh((mag - 0.6f) / 0.2f));
		out += m_c.master * a;
	}
	m_fx = out - m_arcade;
	m_vib_level = std::clamp(vib, 0.0f, 1.0f);
	return std::clamp(out, -1.0f, 1.0f);
}

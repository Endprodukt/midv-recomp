#include "telemetry.h"
#include "midvunit.h"

#include <algorithm>
#include <cmath>

double c3x_to_double(uint32_t w)
{
	int e = int8_t(w >> 24);
	if (e == -128) return 0.0;
	uint32_t m = w & 0x7fffff;
	bool neg = (w >> 23) & 1;
	double f = double(m) / 8388608.0;
	return std::ldexp(neg ? (-2.0 + f) : (1.0 + f), e);
}

namespace {
constexpr uint32_t ADDR_MODE = 0xC8F5;      // _MODE
constexpr uint32_t ADDR_PLYCBLK = 0xE8A8;   // pointer to the player's car block
enum { CT_PYV = 4, RF_PYV = 10, LF_PYV = 16, LR_PYV = 22, RR_PYV = 28 };
}

bool MidVUnit::read_telemetry(Telemetry &t) const
{
	t = Telemetry{};
	auto word = [&](uint32_t a, uint32_t &out) -> bool {
		if (a < m_ram0.size()) { out = m_ram0[a]; return true; }
		if (a >= 0x400000 && a - 0x400000 < m_ram1.size()) { out = m_ram1[a - 0x400000]; return true; }
		return false;
	};
	if (m_offroad) return offroad_telemetry(t);
	if (m_world)
	{
		// World keeps the player car in its object table. The pointer and offsets
		// are shared by the World revisions, but differ from USA's CARBLK layout.
		const uint32_t flags_addr = m_rom_version == "world-2.5" ? 0xEBDDu :
		                            m_rom_version == "world-2.4" ? 0xEBE3u :
		                            m_rom_version == "world-2.3" ? 0xEBE1u :
		                            m_rom_version == "world-2.0" ? 0xEBBDu :
		                            m_rom_version == "world-1.9" ? 0xEBBAu :
		                            m_rom_version == "world-1.7" ? 0xEB9Eu :
		                            m_rom_version == "world-1.3" ? 0xEE0Au : 0;
		const uint32_t player_addr = m_rom_version == "world-2.5" ? 0xEE08u :
		                             m_rom_version == "world-2.4" ? 0xEE0Eu :
		                             m_rom_version == "world-2.3" ? 0xEE0Cu :
		                             m_rom_version == "world-2.0" ? 0xEDE8u :
		                             m_rom_version == "world-1.9" ? 0xEDE5u :
		                             m_rom_version == "world-1.7" ? 0xEDC9u :
		                             m_rom_version == "world-1.3" ? 0xF039u : 0;
		uint32_t flags, ptr, probe;
		// Bit 8 is the starting-grid countdown; bit 4 is the live race.
		// The car is already under player control during the countdown. Falling
		// back to menu FFB here forwards World's nearly full-strength spring.
		if (!flags_addr || !word(flags_addr, flags) || !(flags & 0xcu) || m_ram0[flags_addr - 1] != 4 || !word(player_addr, ptr) || ptr < 0x100 ||
		    !word(ptr + 0x52, probe)) return false;
		// 0x80000000 is World C3x zero speed while the car is stationary.
		auto f = [&](int i) { uint32_t v = 0; return word(ptr + uint32_t(i), v) ? float(c3x_to_double(v)) : 0.0f; };
		auto n = [&](int i) { uint32_t v = 0; return word(ptr + uint32_t(i), v) ? int32_t(v) : 0; };
		auto road_type = [&](uint32_t road) { uint32_t id = 0; return road && word(road + 0xf, id) ? int(id & 0xff0u) : 0; };
		t.valid = true;
		t.world = true;
		// The first five road-contact points start at +0x1c, followed by a
		// reordered car state. These offsets were checked against steering,
		// braking, acceleration, neutral, and road/shoulder transitions.
		const int yv[5] = {0x20, 0x26, 0x2c, 0x32, 0x38};
		for (int i = 0; i < 5; ++i)
		{
			t.susp_dy[i] = f(yv[i] - 1);
			t.susp_yv[i] = f(yv[i]);
			t.road_poly[i] = n(yv[i] + 1);
		}
		t.onroad = road_type(uint32_t(t.road_poly[0]));
		// World stores airborne state per wheel in the low four bits of +0x3B:
		// the physics loop sets bits 1/2 for the front pair and 3/4 for the rear.
		// Match USA's pair-level flags only when both wheels have lost contact.
		const uint32_t contact = uint32_t(n(0x3b));
		t.air_front = (contact & 0x6u) == 0x6u;
		t.air_rear = (contact & 0x18u) == 0x18u;
		t.turn = f(0x3d);
		t.traction = f(0x3e);
		t.throttle = f(0x40);
		t.skid = f(0x41);
		t.speed = f(0x42);
		t.brake = f(0x44);
		t.y_rot = f(0x45);
		t.v_rot = f(0x46);
		t.d_rot = f(0x47);
		t.over_rot = f(0x48);
		// (+0x4A is 1 while the car spins, as USA's CAR_SPIN. After a knock from another car World also uses it as a timer:
		// 6 to 15, counted down by two per picture while the car is slowed, without any rotation. Taken as a spin, that
		// switched the aligning torque off and suppressed the sideways kick of the very hit that set it.)
		t.spin = n(0x4a) == 1 ? 1 : 0;
		// (+0x4C is not USA's bump strength: World sets it to 1 when another car hits hard and leaves it set. Car hits are
		// reported by their own hook; a value that stays at 1 would let every loss of speed count as a collision.)
		t.bump = 0;
		t.gear = n(0x51);
		t.rpm = f(0x52);
		t.x_lean = f(0x5a);
		t.z_lean = f(0x5b);
		t.road_friction = f(0x5c);
		t.offroad_friction = f(0x5d);
		t.dist_to_center = f(0x5e);
		t.hits_light = m_obj_hits[0];
		t.hits_object = m_obj_hits[1];
		t.hits_wall = m_obj_hits[2];
		t.hits_animal = m_obj_hits[3];
		t.hits_hard = m_obj_hits[4];
		t.car_hits = m_car_hits; t.car_hit_speed = m_car_hit[0]; t.car_hit_rot = m_car_hit[1]; t.car_hit_long = m_car_hit[2]; t.car_hit_lat = std::fabs(m_car_hit[3]); t.car_hit_side = m_car_hit[3] > 0.05f ? 1.0f : m_car_hit[3] < -0.05f ? -1.0f : 0.0f;
		t.wreck = m_wreck_addr ? int(m_ram0[m_wreck_addr] != 0) : 0;
		return true;
	}
	uint32_t mode, ptr;
	if (!word(ADDR_MODE, mode) || (mode & 0xf) != 4) return false;       // MGAME
	if (!word(ADDR_PLYCBLK, ptr) || ptr == 0) return false;
	auto f = [&](int i) { uint32_t v = 0; return word(ptr + uint32_t(i), v) ? float(c3x_to_double(v)) : 0.0f; };
	auto n = [&](int i) { uint32_t v = 0; return word(ptr + uint32_t(i), v) ? int32_t(v) : 0; };
	uint32_t probe;
	if (!word(ptr, probe) || !word(ptr + 90, probe)) return false;
	t.valid = true;
	t.speed = f(38); t.skid = f(37); t.throttle = f(36); t.brake = f(43); t.turn = f(33); t.traction = f(34);
	t.rpm = f(57); t.y_vel = f(41); t.x_mom = f(40); t.z_mom = f(42); t.x_lean = f(66); t.z_lean = f(67);
	t.y_rot = f(44); t.v_rot = f(45); t.d_rot = f(46); t.over_rot = f(47);
	t.dist_to_center = f(70); t.road_friction = f(68); t.offroad_friction = f(69);
	t.onroad = n(30); t.bump = n(51); t.air_front = n(31); t.air_rear = n(32); t.gear = n(56);
	// CAR_SPIN is 1 while the car spins out (PLYR.ASM, CARSPIN: "ANGULAR SPIN"); 2 and more is a time the game counts down
	// ("TIMED SPIN": after a knock from another car, 6 to 8, mostly without any turn). As in World (above), only 1 is a
	// spin: the timer had switched off the aligning torque and the sideways push of the very knock that set it (found
	// 17 December 2026). A timed spin that does turn the car is found by its turn (FfbModern: rotating).
	t.spin = n(49) == 1 ? 1 : 0;
	const int yv[5] = {4, 10, 16, 22, 28};
	for (int i = 0; i < 5; i++)
	{
		t.susp_yv[i] = f(yv[i]);
		t.susp_dy[i] = f(yv[i] - 1);
		t.road_poly[i] = n(yv[i] + 1);
	}
	t.hits_light = m_obj_hits[0];
	t.hits_object = m_obj_hits[1];
	t.hits_wall = m_obj_hits[2];
	t.hits_animal = m_obj_hits[3];
	t.hits_hard = m_obj_hits[4];
	t.car_hits = m_car_hits; t.car_hit_speed = m_car_hit[0]; t.car_hit_rot = m_car_hit[1]; t.car_hit_long = m_car_hit[2]; t.car_hit_lat = std::fabs(m_car_hit[3]); t.car_hit_side = m_car_hit[3] > 0.05f ? 1.0f : m_car_hit[3] < -0.05f ? -1.0f : 0.0f;
	t.wreck = m_wreck_addr ? int(m_ram0[m_wreck_addr] != 0) : 0;
	return true;
}

// Off Road Challenge 1.63. A truck is a record of 0xBC words, the player's at 1C0E1 (docs/OFFROAD_STATUS.md; found by
// logging them over drives, into walls and with the wheel turned):
//   +00 (1C0E1)        flags: 0x40000 the truck is against a wall or another truck, 0x10000 it has run into something
//   +1C..+1E           position in the world, +1F..+21 its speed there (not the truck's own directions)
//   +22 (1C103)        acceleration sideways, positive to the right: below 1 in a drive, 15 to 35 when it is hit
//   +25..+27 (1C106)   its angles - nod, turn, roll - as 2^32 to a full turn; the turn falls when it turns left
//   +38 (1C119)        acceleration along its length
//   +3A (1C11B)        speed forwards, +3B sideways (positive to the right), +3C (1C11D) the speed itself
//   +40 (1C121)        grip, 1 = all of it, down to 0.3 while the truck slides
//   +47 (1C128) + 26 * wheel   a record per wheel (front left, front right, rear left, rear right):
//     +1   the suspension's travel: about -12 at rest, -32 pressed in all the way (a landing), +10 hanging out (in the air)
//     +17  the ground under the wheel, from the polygon it stands on (2BFD): seven kinds on the six tracks -
//          0 asphalt (Pikes Peak's and Las Vegas' roads), 3 the dirt of a track, 6 the loose ground beside it, 8 grass;
//          7, 10 and 11 were not seen in a picture: by the game's own tables (the dust it throws up and the sound it
//          plays per kind, 1993A and 1CB8F) 7 is taken as water, 10 as planks and 11 as gravel.
// The steering force is the game's own; the effects come from these.
namespace {
struct OffroadGround { float amp, hz, grain, drag; };
// (the vibration at full speed, its pitch, how hard it is, how much it holds the wheel)
OffroadGround offroad_ground(int kind)
{
	switch (kind)
	{
	case 0:  return {0.03f, 46.0f, 0.00f, 0.00f};   // asphalt: almost nothing
	case 3:  return {0.13f, 30.0f, 0.15f, 0.15f};   // the track's dirt
	case 6:  return {0.27f, 19.0f, 0.30f, 0.60f};   // loose ground, sand: coarse and heavy
	case 7:  return {0.17f, 8.0f, 0.00f, 0.85f};    // water: a slow swell, the wheel heavy
	case 8:  return {0.15f, 15.0f, 0.05f, 0.40f};   // grass: soft
	case 10: return {0.30f, 44.0f, 1.00f, 0.05f};   // planks: a hard, even clatter
	case 11: return {0.22f, 38.0f, 0.60f, 0.25f};   // gravel: a sharp rattle
	default: return {0.13f, 30.0f, 0.15f, 0.15f};
	}
}
}

bool MidVUnit::offroad_telemetry(Telemetry &t) const
{
	if (m_rom_version != "offroad-1.63" || offroad_mode() != 3 || !offroad_race_scene()) return false;
	constexpr uint32_t kTruck = 0x1C100, kWheel = 0x1C128, kWheelWords = 26;
	constexpr float kRough = 1.6f;
	t.valid = true;
	t.game_force = true;
	t.speed = float(std::fabs(c3x_to_double(m_ram0[kTruck + 0x1D]))) * (290.0f / 152.0f);
	t.skid = std::clamp(1.0f - float(c3x_to_double(m_ram0[kTruck + 0x21])), 0.0f, 1.0f);
	t.throttle = float(inputs.accel) / 255.0f;
	t.brake = float(inputs.brake) / 255.0f;
	t.lat_acc = float(c3x_to_double(m_ram0[kTruck + 3]));
	t.long_acc = float(c3x_to_double(m_ram0[kTruck + 0x19]));
	t.lat_vel = float(c3x_to_double(m_ram0[kTruck + 0x1C]));
	t.contact = (m_ram0[kTruck - 0x1F] & 0x40000u) != 0;
	// The truck's angles and how far they went in the last picture of the game (the game makes one every two vblanks:
	// the change is kept for the vblanks between). Used below for the truck turning in the air.
	{
		constexpr double kTurn = 6.283185307179586 / 4294967296.0;
		float ang[3];
		for (int i = 0; i < 3; i++) ang[i] = float(std::remainder(c3x_to_double(m_ram0[kTruck + 6 + i]) * kTurn, 6.283185307179586));
		if (m_frame_count != m_or_ang_frame)
		{
			const bool fresh = m_or_ang_frame != ~0ull && m_frame_count - m_or_ang_frame < 8;
			if (ang[0] != m_or_ang[0] || ang[1] != m_or_ang[1] || ang[2] != m_or_ang[2])
			{
				for (int i = 0; i < 3; i++) m_or_rate[i] = fresh ? float(std::remainder(double(ang[i]) - double(m_or_ang[i]), 6.283185307179586)) : 0.0f;
				for (int i = 0; i < 3; i++) m_or_ang[i] = ang[i];
				m_or_ang_age = 0;
			}
			else if (++m_or_ang_age > 4) m_or_rate[0] = m_or_rate[1] = m_or_rate[2] = 0;
			m_or_ang_frame = m_frame_count;
		}
		t.y_rot = -ang[1];   // (Telemetry's angles grow to the left)
	}
	float travel[4]; int ground[4];
	for (uint32_t w = 0; w < 4; w++)
	{
		travel[w] = float(c3x_to_double(m_ram0[kWheel + w * kWheelWords + 1]));
		ground[w] = int(m_ram0[kWheel + w * kWheelWords + 17]);
	}
	// (Telemetry's order: centre, right front, left front, left rear, right rear)
	static const int order[5] = {0, 1, 0, 2, 3};
	for (int i = 1; i < 5; i++) { t.susp_dy[i] = travel[order[i]]; t.susp_yv[i] = travel[order[i]] * kRough; }
	t.susp_dy[0] = (travel[0] + travel[1] + travel[2] + travel[3]) * 0.25f;
	t.susp_yv[0] = t.susp_dy[0] * kRough;
	t.air_front = travel[0] > 9.0f && travel[1] > 9.0f;
	t.air_rear = travel[2] > 9.0f && travel[3] > 9.0f;
	// In the air: turning about its upright axis faster than about 50 degrees a second is given as a spin (the wheel is
	// thrown against the turn and held), rolling or nodding faster than about 100 degrees a second as the somersault
	// (the wheel is torn from side to side). On the ground the turn is steering, and the game's own force has it.
	// The turn about the upright axis is given on the ground too: a truck that turns round on the track is felt like a
	// car's spin (FfbModern: "rotating"); only in the air does the game's own force have nothing of it.
	t.d_rot = -m_or_rate[1];
	if (t.air_front && t.air_rear)
	{
		t.spin = std::fabs(m_or_rate[1]) > 0.030f;
		t.wreck = std::fabs(m_or_rate[0]) + std::fabs(m_or_rate[2]) > 0.060f;
	}
	bool beside = false;
	for (int g : ground) beside |= g != 3;
	t.onroad = beside ? 0x320 : 0x310;
	// the ground under the two front wheels (a wheel in the air has none)
	const OffroadGround gl = offroad_ground(ground[0]), gr = offroad_ground(ground[1]);
	const float wl = travel[0] > 9.0f ? 0.0f : 1.0f, wr = travel[1] > 9.0f ? 0.0f : 1.0f;
	t.surf_amp = (gl.amp * wl + gr.amp * wr) * 0.5f;
	t.surf_hz = gl.amp * wl + gr.amp * wr > 0 ? (gl.hz * gl.amp * wl + gr.hz * gr.amp * wr) / (gl.amp * wl + gr.amp * wr) : 30.0f;
	t.surf_grain = std::max(gl.grain * wl, gr.grain * wr);
	t.surf_drag = (gl.drag * wl + gr.drag * wr) * 0.5f;
	t.surf_pull = gr.drag * wr - gl.drag * wl;
	return true;
}

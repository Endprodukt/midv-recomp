#include "zeus2_telemetry.h"
#include "midzeus2.h"

#include <algorithm>
#include <cmath>

// Cruis'n Exotica 2.4. The player's car is a record (zeus2_player_car; its layout is close to Cruis'n
// USA's CARBLK, reordered):
//   +00..+02          position in the world
//   +04..+0C          orientation, a 3 x 3 matrix by rows: column 0 the car's right, column 2 its front
//   +1E + 8 * point   five points - centre, right front, left front, left rear, right rear (USA's order) - each with
//                     its position (+0..+2), the suspension (+3: negative pressed in, to -35; +5: the same, limited to
//                     -16..+24) and the ground polygon under it (+7; 0 = the wheel is in the air). The polygon's word +14
//                     is its kind with USA's codes: 0x300 road, 0x310 the side of the road (grass, gravel), 0x900 the
//                     rough ground of Mars.
//   +4E               angle of the front wheels, radians, positive to the left (about +-0.19)
//   +53               speed, mph (+54 the same in km/h)
//   +5B               collision state: 7 another car knocked this one (it counts down 7, 5, 3, 0), 1 the car spins
//                     after a hit (+5C the turn still to come, up to pi)
//   +61               gear, +62 engine speed (0..47)
//   +83..+85          velocity in the world, per frame
//   +9D               flags: 0x20 the tyres slide
// RAM 0x78 is 1 while a race runs (from the countdown to the results). The game moves the car every frame (57 Hz).
namespace {
constexpr uint32_t kRace = 0x78;
constexpr float kSpeedScale = 290.0f / 200.0f;   // mph to the V-Unit games' speed units (FfbModern: 290 = full speed)

double c3x(uint32_t w)
{
	const int e = int8_t(w >> 24);
	if (e == -128) return 0.0;
	const double f = double(w & 0x7fffff) / 8388608.0;
	return std::ldexp((w >> 23) & 1 ? (-2.0 + f) : (1.0 + f), e);
}
}

uint32_t zeus2_player_car(MidZeus2 &m)
{
	const uint32_t table = m.peek(0x619b), object = table < 0x40000 ? m.peek(table + (m.peek(0xa3) & 3)) : 0;
	return object && object < 0x3ff00 && m.peek(object + 0xe) == 0x100 ? object + 1 : 0;
}

bool ZeusTelemetry::read(MidZeus2 &m, Telemetry &t)
{
	t = Telemetry{};
	const uint32_t car = m.peek(kRace) == 1 ? zeus2_player_car(m) : 0;
	if (!car) { m_have = false; m_kind = 0; return false; }
	auto f = [&](uint32_t off) { return float(c3x(m.peek(car + off))); };
	auto n = [&](uint32_t off) { return int32_t(m.peek(car + off)); };
	const float mx[9] = {f(4), f(5), f(6), f(7), f(8), f(9), f(10), f(11), f(12)};
	if (!(std::fabs(mx[0]) <= 1.01f && std::fabs(mx[8]) <= 1.01f)) { m_have = false; return false; }
	// (at the start of a race the record is filled while the countdown runs: values out of all reason are not taken -
	// FfbModern's angle arithmetic must not get a huge angle)
	auto sane = [](float v, float lim) { return std::isfinite(v) && std::fabs(v) <= lim; };
	if (!sane(f(0x4e), 1.0f) || !sane(f(0x53), 400.0f) || !sane(f(0x83), 1e4f) || !sane(f(0x85), 1e4f)) { m_have = false; return false; }
	t.valid = true;
	t.speed = f(0x53) * kSpeedScale;
	t.throttle = float(m.inputs.gas) / 255.0f;
	t.brake = float(m.inputs.brake) / 255.0f;
	t.turn = f(0x4e);
	t.rpm = std::clamp(f(0x62), 0.0f, 60.0f);
	t.gear = n(0x61);
	t.skid = (n(0x9d) & 0x20) ? 1.0f : 0.0f;
	// heading and direction of travel: the game's angles grow to the right, Telemetry's to the left
	const float vel[3] = {f(0x83), f(0x84), f(0x85)};
	t.y_rot = -std::atan2(mx[2], mx[0]);
	t.v_rot = std::hypot(vel[0], vel[2]) > 0.5f ? -std::atan2(vel[0], vel[2]) : t.y_rot;
	t.d_rot = m_have ? float(std::remainder(double(t.y_rot) - double(m_yrot), 6.283185307179586)) : 0.0f;
	// the wheels
	int ground[5];
	for (uint32_t i = 0; i < 5; i++)
	{
		const uint32_t rec = 0x1e + 8 * i;
		const uint32_t poly = m.peek(car + rec + 7);
		t.road_poly[i] = int(poly);
		t.susp_dy[i] = std::clamp(f(rec + 3), -100.0f, 100.0f);
		t.susp_yv[i] = std::clamp(f(rec + 5), -100.0f, 100.0f);
		ground[i] = poly && poly < 0x3fff0 ? int(m.peek(poly + 14) & 0xff0) : 0;
	}
	// A wheel is in the air when no ground is under it - or, over a jump, when it hangs at full stretch: the game still
	// finds the ground polygon below, but the suspension reads +100 (on the ground -35..+24) for as long as the car flies
	// (measured on Hong Kong's crests: 8 to 10 frames at 400 km/h, the ground under the wheels the whole time).
	auto up = [&](int i) { return t.road_poly[i] == 0 || t.susp_dy[i] > 40.0f; };
	t.air_front = up(1) && up(2);
	t.air_rear = up(3) && up(4);
	// the ground: the centre's, else a wheel's that is on the ground
	t.onroad = ground[0];
	for (int i = 1; i < 5 && !t.onroad; i++) t.onroad = ground[i];
	// The side of the road the car is on: where the wheels left it (the right ones first: to the right), else the way the
	// car was moving across its length when it left. dist_to_center keeps USA's sign: positive left of the centre.
	{
		// (a wheel on the side of the road while the other side's are all on it: the car is leaving the road that way.
		// Measured on Hong Kong: steering right, the right front wheel leaves first.)
		auto off = [&](int i) { return ground[i] && ground[i] != 0x300; };
		const bool right_off = off(1) || off(4), left_off = off(2) || off(3);
		if (right_off && !left_off) m_side = -1.0f;
		else if (left_off && !right_off) m_side = 1.0f;
		t.dist_to_center = m_side * 100.0f;
	}
	// hits: the game's collision state, and a sudden change of the car's velocity
	const int kind = n(0x5b);
	t.spin = kind == 1 ? 1 : 0;
	if (m_have)
	{
		const float dv[3] = {vel[0] - m_vel[0], vel[1] - m_vel[1], vel[2] - m_vel[2]};
		const float dv_right = dv[0] * mx[0] + dv[1] * mx[3] + dv[2] * mx[6];
		const float dv_front = dv[0] * mx[2] + dv[1] * mx[5] + dv[2] * mx[8];
		const float jolt = std::hypot(dv_right, dv_front);
		auto note_hit = [&]() {
			m_hit_speed = jolt / kSpeedScale * 2.0f;
			m_hit_long = jolt > 0.01f ? std::clamp(-dv_front / jolt, -1.0f, 1.0f) : 1.0f;   // pushed back: the other car was ahead
			m_hit_lat = jolt > 0.01f ? std::fabs(dv_right) / jolt : 0.0f;
			m_hit_rot = dv_right > 0 ? 0.001f : -0.001f;   // pushed to the right: the nose turns left
			// pushed to the right: the other car came from the left (not known when it pushed straight along the car)
			m_hit_side = m_hit_lat > 0.25f ? (dv_right > 0 ? -1.0f : 1.0f) : 0.0f;
		};
		// (at the end of a spin the tyres grip again and the velocity snaps to the heading: no hit)
		if (kind == 0 && m_kind != 0) m_wall_cool = 20;
		if (kind == 7 && m_kind != 7) { note_hit(); m_car_hits++; }
		else if (kind == 1 && m_kind != 1) m_hits_hard++;                      // a tree, a rock, a pillar: the car spins
		else if (jolt > 12.0f && kind == 0 && m_wall_cool <= 0)               // a barrier, a rail, a wall
		{
			m_hits_wall++;
			m_side = dv_right > 0 ? 1.0f : -1.0f;                               // (the wall is on the side it pushed from)
			t.dist_to_center = m_side * 100.0f;
			m_wall_cool = 15;
		}
	}
	if (m_wall_cool > 0) m_wall_cool--;
	t.car_hits = m_car_hits; t.car_hit_speed = m_hit_speed; t.car_hit_rot = m_hit_rot; t.car_hit_long = m_hit_long; t.car_hit_lat = m_hit_lat; t.car_hit_side = m_hit_side;
	t.hits_hard = m_hits_hard;
	t.hits_wall = m_hits_wall;
	m_kind = kind;
	m_yrot = t.y_rot;
	for (int i = 0; i < 3; i++) m_vel[i] = vel[i];
	m_have = true;
	return true;
}

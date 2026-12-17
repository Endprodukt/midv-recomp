#include "seattle_telemetry.h"
#include "seattle.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// California Speed 2.1a. The game keeps a pointer to the car the camera follows at 0x80491740 (in a race the player's car;
// 0x804B0A80 on every start seen). Its record (offsets from it, floats unless said otherwise):
//   +1B8              steering: the front wheels' angle, radians, positive to the left (about +-0.43; -0.0 straight)
//   +1E4..+1EC        position in the world (y downwards)
//   +20C + 0x40 * i   the four wheels (i = 0..3): +0 the ground polygon under the wheel (0 none), +4 its kind (low byte:
//                     0x41 and 0x01 the road, 0x08 the sand and gravel beside it, 0x02 grass), +8..+10 the wheel's
//                     position, +14..+1C the ground's point under it
//   +3F4              engine speed (integer, 480 at idle .. 8000)
//   +400              gear (integer), +404 speed (mph / 1.575)
//   +408..+410        velocity in the world, per frame of the game (30 a second)
//   +68C..+6AC        orientation, a 3 x 3 matrix by rows: column 0 the car's left, column 2 its front
// RAM 0x800FA528 is 1 from the car selection to the race's end, 0 in the attract mode and the menus.
namespace {
constexpr uint32_t kRace = 0x800FA528, kCarPtr = 0x80491740;
constexpr float kMph = 1.575f;                  // the record's speed to mph
constexpr float kSpeedScale = 290.0f / 200.0f;  // mph to the V-Unit games' speed units (FfbModern: 290 = full speed)

uint32_t phys(uint32_t va) { return va & 0x1fffffffu; }
}

bool SeattleTelemetry::read(Seattle &m, Telemetry &t)
{
	t = Telemetry{};
	const uint32_t car = m.peek32(phys(kCarPtr));
	if (m.peek32(phys(kRace)) != 1 || (car & 0xff000000u) != 0x80000000u || (car & 3)) { m_have = false; return false; }
	auto u = [&](uint32_t off) { return m.peek32(phys(car + off)); };
	auto f = [&](uint32_t off) { const uint32_t w = u(off); float v; std::memcpy(&v, &w, 4); return v; };
	float mx[9];
	for (int i = 0; i < 9; i++) mx[i] = f(0x68c + 4 * i);
	auto sane = [](float v, float lim) { return std::isfinite(v) && std::fabs(v) <= lim; };
	if (!sane(mx[0], 1.01f) || !sane(mx[8], 1.01f) || !sane(f(0x1b8), 1.5f) || !sane(f(0x404), 300.0f) ||
	    !sane(f(0x408), 1e4f) || !sane(f(0x410), 1e4f))
	{
		m_have = false;
		return false;
	}
	t.valid = true;
	t.speed = f(0x404) * kMph * kSpeedScale;
	t.throttle = float(m.inputs.analog[1]) / 255.0f;
	t.brake = float(m.inputs.analog[2]) / 255.0f;
	t.turn = f(0x1b8);
	t.rpm = std::clamp(float(int32_t(u(0x3f4))) / 160.0f, 0.0f, 60.0f);
	t.gear = int(u(0x400));
	// heading and direction of travel, positive to the left as Telemetry's (the front is column 2; x grows to the left)
	const float vel[3] = {f(0x408), f(0x40c), f(0x410)};
	t.y_rot = std::atan2(mx[2], mx[8]);
	t.v_rot = std::hypot(vel[0], vel[2]) > 0.5f ? std::atan2(vel[0], vel[2]) : t.y_rot;
	t.d_rot = m_have ? float(std::remainder(double(t.y_rot) - double(m_yrot), 6.283185307179586)) : 0.0f;
	// the tyres slide: the car travels more than 0.15 rad away from where it points
	{
		const float slip = std::fabs(float(std::remainder(double(t.v_rot) - double(t.y_rot), 6.283185307179586)));
		t.skid = t.speed > 30.0f ? std::clamp((slip - 0.15f) / 0.35f, 0.0f, 1.0f) : 0.0f;
	}
	// The wheels in USA's order (1 right front, 2 left front, 3 left rear, 4 right rear) by where they lie on the car.
	const float c[3] = {f(0x1e4), f(0x1e8), f(0x1ec)};
	int ground[5] = {};
	for (uint32_t i = 0; i < 4; i++)
	{
		const uint32_t w = 0x20c + 0x40 * i;
		const float p[3] = {f(w + 8) - c[0], f(w + 12) - c[1], f(w + 16) - c[2]};
		const float left = p[0] * mx[0] + p[1] * mx[3] + p[2] * mx[6], front = p[0] * mx[2] + p[1] * mx[5] + p[2] * mx[8];
		const int k = front >= 0 ? (left >= 0 ? 2 : 1) : (left >= 0 ? 3 : 4);
		const uint32_t poly = u(w), kind = u(w + 4) & 0xff;
		t.road_poly[k] = poly ? 1 : 0;
		// (the height of the wheel above its ground, upwards; y grows downwards in the game's world)
		const float dy = std::clamp((f(w + 0x18) - f(w + 12)) * 8.0f, -100.0f, 100.0f);
		t.susp_dy[k] = dy;
		t.susp_yv[k] = m_have ? std::clamp((dy - m_dy[i]) * 2.0f, -100.0f, 100.0f) : 0.0f;
		m_dy[i] = dy;
		ground[k] = !poly ? 0 : (kind == 0x41 || kind == 0x01) ? 0x300 : kind == 0x08 ? 0x310 : 0x320;
	}
	t.road_poly[0] = 1;
	t.air_front = !t.road_poly[1] && !t.road_poly[2];
	t.air_rear = !t.road_poly[3] && !t.road_poly[4];
	// the ground: the front wheels' first, else the rear's
	for (int k : {1, 2, 3, 4})
		if (!t.onroad) t.onroad = ground[k];
	// the side of the road the car is on: where the wheels left it
	{
		auto off = [&](int k) { return ground[k] && ground[k] != 0x300; };
		const bool right_off = off(1) || off(4), left_off = off(2) || off(3);
		if (right_off && !left_off) m_side = -1.0f;
		else if (left_off && !right_off) m_side = 1.0f;
		t.dist_to_center = m_side * 100.0f;
	}
	// hits: a sudden change of the car's velocity across or along it (the game's own collision states are not known)
	if (m_have)
	{
		const float dv[3] = {vel[0] - m_vel[0], vel[1] - m_vel[1], vel[2] - m_vel[2]};
		const float dv_left = dv[0] * mx[0] + dv[1] * mx[3] + dv[2] * mx[6];
		const float dv_front = dv[0] * mx[2] + dv[1] * mx[5] + dv[2] * mx[8];
		const float jolt = std::hypot(dv_left, dv_front);
		// (a car at 180 mph moves about 114 a frame: a jolt of 10 is a clear knock, braking at most 3)
		if (jolt > 10.0f && m_wall_cool <= 0)
		{
			m_hit_speed = jolt / (kMph * kSpeedScale) * 2.0f * kSpeedScale;
			m_hit_long = std::clamp(-dv_front / jolt, -1.0f, 1.0f);
			m_hit_lat = std::fabs(dv_left) / jolt;
			m_hit_rot = dv_left > 0 ? -0.001f : 0.001f;
			// pushed to the left: what it met was on the right
			m_hit_side = m_hit_lat > 0.25f ? (dv_left > 0 ? 1.0f : -1.0f) : 0.0f;
			if (m_hit_lat > 0.25f) { m_side = dv_left > 0 ? -1.0f : 1.0f; t.dist_to_center = m_side * 100.0f; }
			m_car_hits++;
			if (jolt > 25.0f) m_hits_wall++;
			m_wall_cool = 6;
		}
	}
	if (m_wall_cool > 0) m_wall_cool--;
	t.car_hits = m_car_hits; t.car_hit_speed = m_hit_speed; t.car_hit_rot = m_hit_rot; t.car_hit_long = m_hit_long;
	t.car_hit_lat = m_hit_lat; t.car_hit_side = m_hit_side;
	t.hits_wall = m_hits_wall;
	m_yrot = t.y_rot;
	for (int i = 0; i < 3; i++) m_vel[i] = vel[i];
	m_have = true;
	return true;
}

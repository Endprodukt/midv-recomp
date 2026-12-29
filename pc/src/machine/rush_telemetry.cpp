#include "rush_telemetry.h"
#include "rush.h"
#include "rush2049.h"
#include "fury.h"
#include "seattle.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// The car that is driven is model[this_node], the same car as it is drawn game_car[this_node] (rush.h). Read here, floats
// unless said otherwise (the same offsets in both games but for the last):
//   game_car +C..+14    velocity in the world, feet a second (y up)
//   game_car +18..+38   orientation, a 3 x 3 matrix by rows: column 0 the car's right, 1 up, 2 its front
//   model +54 + 12 * i  the force each tyre passes on (0 right front, 1 left front, 2 right rear, 3 left rear), pounds: +0 to the
//                       front, +4 to the right, +8 downwards (so the load is its negative; about 850 standing)
//   model +15C, +160    the force of what the car's body touches: to the front, to the right. 2500 to 12000 rubbing along
//                       a wall or a car, 20000 to 80000 in a hit
//   model +3BC          gear (16 bits), +3F0 engine speed, radians a second (about 800 the limiter)
//   model +650 + 4 * i  how far each tyre's spring is pressed in, feet (0.245 in front, 0.21 behind, standing; 0 off the ground)
//   model +798 + 2 * i  the ground under each tyre (16 bits): 0 the road, 1 earth and grass, 2 water, 6 none, in the air
//                       (the game's own noises go by it: DoCarSounds)
//   model +8A8 (+8AC)   -1; 0 and more (16 bits) while a car that was wrecked is put back on the road
namespace {
constexpr float kMph = 0.681818f;                // feet a second to mph
constexpr float kSpeedScale = 290.0f / 165.0f;  // mph to the V-Unit games' speed units (FfbModern: 290 = full speed)
constexpr float kRevsTop = 800.0f;               // (FfbModern: 47 = the top)
constexpr float kWeight = 3400.0f;               // the car's weight, pounds: its load on the four tyres
constexpr float kLoad = 450.0f;                  // pounds of a tyre's load to one step of Telemetry's wheel travel

uint32_t phys(uint32_t va) { return va & 0x1fffffffu; }

// the road's shape under the front wheels: the loads on them (pounds) and their springs' travel (feet), right and left
void front_springs(Telemetry &t, float load_r, float load_l, float travel_r, float travel_l, float weight)
{
	if (!std::isfinite(load_r + load_l + travel_r + travel_l)) return;
	t.front_load = std::clamp((load_r + load_l) / (weight * 0.5f), 0.0f, 8.0f);
	t.front_roll = std::clamp((travel_l - travel_r) * 304.8f, -300.0f, 300.0f);
}
}

bool RushTelemetry::read(Seattle &m, Telemetry &t)
{
	t = Telemetry{};
	if (!m.racing() || m.race_over()) { m_have = false; return false; }
	const RushAddrs &a = rush_addrs(m.is_rock());
	auto u16 = [&](uint32_t va) { return uint16_t(m.peek32(phys(va) & ~3u) >> (8 * (va & 2))); };
	auto f = [&](uint32_t va) { const uint32_t w = m.peek32(phys(va)); float v; std::memcpy(&v, &w, 4); return v; };
	const uint32_t node = u16(a.this_node) & 7;
	const uint32_t car = a.game_car + node * a.game_car_size, md = a.model + node * a.model_size;
	float mx[9], vel[3];
	bool sane = true;
	for (int i = 0; i < 9; i++) { mx[i] = f(car + 0x18 + 4 * uint32_t(i)); sane = sane && std::isfinite(mx[i]) && std::fabs(mx[i]) <= 1.01f; }
	for (int i = 0; i < 3; i++) { vel[i] = f(car + 0xc + 4 * uint32_t(i)); sane = sane && std::isfinite(vel[i]) && std::fabs(vel[i]) < 1000.0f; }
	if (!sane || (mx[2] == 0 && mx[8] == 0)) { m_have = false; return false; }

	t.valid = true;
	t.game_force = true;
	t.feel = true;
	const float speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
	t.speed = speed * kMph * kSpeedScale;
	t.throttle = float(m.inputs.analog[4]) / 255.0f;
	t.brake = float(m.inputs.analog[5]) / 255.0f;
	t.gear = int(int16_t(u16(md + 0x3bc)));
	const float revs = f(md + 0x3f0);
	t.rpm = std::isfinite(revs) ? std::clamp(revs * 47.0f / kRevsTop, 0.0f, 60.0f) : 0.0f;
	// heading, positive to the left (facing against z the car's left is where x grows). The direction of travel is given as the
	// heading: the aligning torque is the game's own, not to be made a second time
	t.y_rot = t.v_rot = std::atan2(mx[2], mx[8]) * -1.0f;
	t.d_rot = m_have ? float(std::remainder(double(t.y_rot) - double(m_yrot), 6.283185307179586)) : 0.0f;
	const float right = vel[0] * mx[0] + vel[1] * mx[3] + vel[2] * mx[6], front = vel[0] * mx[2] + vel[1] * mx[5] + vel[2] * mx[8];
	// the tyres slide: the car travels away from where it points
	const float slip = speed > 15.0f ? std::atan2(std::fabs(right), std::max(std::fabs(front), 1.0f)) : 0.0f;
	t.lat_vel = speed > 1.0f ? right / speed * t.speed * (152.0f / 290.0f) : 0.0f;

	// the wheels in USA's order (1 right front, 2 left front, 3 left rear, 4 right rear)
	static constexpr int kOrder[5] = { 0, 0, 1, 3, 2 };
	int ground[5] = {};
	for (int k = 1; k <= 4; k++)
	{
		const uint32_t i = uint32_t(kOrder[k]);
		const uint16_t kind = u16(md + 0x798 + 2 * i);
		const float load = -f(md + 0x54 + 12 * i + 8);
		ground[k] = kind;
		// (pressed in = the travel falls)
		t.susp_dy[k] = std::isfinite(load) && kind != 6 ? std::clamp((kWeight * 0.25f - load) / kLoad, -30.0f, 30.0f) : 0.0f;
		t.road_poly[k] = kind != 6;
	}
	front_springs(t, -f(md + 0x54 + 8), -f(md + 0x60 + 8), f(md + 0x650), f(md + 0x650 + 4), kWeight);
	t.air_front = !t.road_poly[1] && !t.road_poly[2];
	t.air_rear = !t.road_poly[3] && !t.road_poly[4];
	t.road_poly[0] = !(t.air_front && t.air_rear);
	t.skid = t.speed > 30.0f && !t.air_front ? std::clamp((slip - 0.09f) / 0.30f, 0.0f, 1.0f) : 0.0f;

	// the ground: the front wheels' the most
	float weight = 0, heavy[5] = {};
	t.surf_amp = 0;
	for (int k = 1; k <= 4; k++)
	{
		if (ground[k] != 1 && ground[k] != 2) continue;
		const bool water = ground[k] == 2;
		const float share = k <= 2 ? 1.0f : 0.4f;
		t.surf_amp += share * (water ? 0.50f : 0.70f);
		t.surf_hz += share * (water ? 9.0f : 18.0f);
		t.surf_grain += share * (water ? 0.0f : 0.25f);
		t.surf_drag += share * (water ? 0.80f : 0.25f);
		weight += share;
		heavy[k] = water ? 1.0f : 0.6f;
	}
	if (weight > 0) { t.surf_hz /= weight; t.surf_grain /= weight; t.surf_drag /= weight; t.surf_amp /= std::max(weight, 1.4f); }
	t.surf_pull = std::clamp(heavy[1] - heavy[2], -1.0f, 1.0f);
	const bool front_off = ground[1] == 1 || ground[1] == 2 || ground[2] == 1 || ground[2] == 2;
	t.onroad = t.air_front ? 0 : front_off ? 0x320 : 0x300;
	{
		auto off = [&](int k) { return ground[k] == 1 || ground[k] == 2; };
		const bool right_off = off(1) || off(4), left_off = off(2) || off(3);
		if (right_off != left_off) m_side = right_off ? -1.0f : 1.0f;
	}

	// what the body touches: the other cars, walls, posts. Off Road Challenge's measure (g; its hits: 15 to 35 sideways, 4 to 9
	// from the front)
	const float bx = f(md + 0x15c), by = f(md + 0x160);
	const bool away = int16_t(u16(md + (m.is_rock() ? 0x8ac : 0x8a8))) >= 0;
	if (!away && std::isfinite(bx) && std::isfinite(by))
	{
		t.lat_acc = std::clamp(by / kWeight, -40.0f, 40.0f);
		t.long_acc = std::clamp(bx / kWeight * 0.4f, -12.0f, 12.0f);
		t.contact = std::fabs(bx) + std::fabs(by) > 1000.0f;
		if (std::fabs(by) > 1000.0f) m_side = by > 0 ? 1.0f : -1.0f;   // (pushed to the right: what it met is on the left)
	}
	// wrecked: a slam, and the wheel is free until the car stands on the road again
	if (m_have && away && !m_away) m_hits_hard++;
	m_away = away;
	if (away) { t.air_front = t.air_rear = 1; t.d_rot = 0; t.speed = t.lat_vel = t.skid = 0; t.surf_amp = 0; t.onroad = 0; }
	// lying on its side or its roof
	else if (mx[4] < 0.35f && speed > 15.0f) t.wreck = 1;
	t.hits_hard = m_hits_hard;
	t.dist_to_center = m_side * 100.0f;
	m_yrot = t.y_rot;
	m_have = true;
	return true;
}

// San Francisco Rush 2049. Its model record (r49::kModel, the cabinet's own car r49::kNode) keeps Rush's members, some a few
// bytes further on; followed over a scripted race, 25 December 2026. Floats unless said otherwise:
//   +30..+38    the turning rates about the car's axes, radians a second; +38 about the upright one, positive to the left
//   +3C..+44    the velocity along the car's axes, feet a second: to the front, to the right, downwards
//   +54 + 12 * i  the force each tyre passes on (pounds; about 1320 downwards standing: the car weighs 5288)
//   +15C, +160  the force of what the car's body touches: to the front, to the right (8000 rubbing, 24000 and more in a hit)
//   +35C        how upright the car stands (the last member of its orientation's matrix at +33C): 1 on its wheels
//   +3A4        gear (16 bits), +3D8 engine speed, radians a second (1125 the limiter)
//   +658 + 4 * i  how far each tyre's spring is pressed in, feet (0.367 in front, 0.315 behind, standing)
//   +7A0 + 2 * i  the ground under each tyre (16 bits): 0 the road, 1 earth and grass, 6 none, in the air
//   +8B4        -1; 0 and more (16 bits) while a car that was wrecked is put back on the road
// The Special Edition's record has some of them elsewhere (r49::Table: +2B0 upright, +3C8 gear, +3FC engine speed, +7A4
// the ground, +65C the springs, +150 the body's force, +8B0 the wrecked car's word); found by the code that uses them, and read over a race.
bool RushTelemetry::read_2049(Seattle &m, Telemetry &t)
{
	constexpr float kRevsTop49 = 1125.0f, kWeight49 = 5288.0f, kLoad49 = kLoad * kWeight49 / kWeight;
	t = Telemetry{};
	if (!m.racing() || m.race_over()) { m_have = false; return false; }
	auto u16 = [&](uint32_t va) { return uint16_t(m.peek32(phys(va) & ~3u) >> (8 * (va & 2))); };
	auto f = [&](uint32_t va) { const uint32_t w = m.peek32(phys(va)); float v; std::memcpy(&v, &w, 4); return v; };
	const r49::Table &a = m.r49_table();
	const uint32_t md = a.kModel + (m.peek32(phys(a.kNode) & ~3u) >> (8 * (a.kNode & 3)) & 7) * a.kModelSize;
	float vel[3];
	bool sane = true;
	for (int i = 0; i < 3; i++) { vel[i] = f(md + 0x3c + 4 * uint32_t(i)); sane = sane && std::isfinite(vel[i]) && std::fabs(vel[i]) < 1000.0f; }
	const float turning = f(md + 0x38), upright = f(md + a.kUpright);
	if (!sane || !std::isfinite(turning) || !std::isfinite(upright)) { m_have = false; return false; }

	t.valid = true;
	t.game_force = true;
	t.feel = true;
	const float speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
	t.speed = speed * kMph * kSpeedScale;
	t.throttle = float(m.inputs.analog[2]) / 255.0f;
	t.brake = float(m.inputs.analog[6]) / 255.0f;
	t.gear = int(int16_t(u16(md + a.kGear)));
	const float revs = f(md + a.kRevs);
	t.rpm = std::isfinite(revs) ? std::clamp(revs * 47.0f / kRevsTop49, 0.0f, 60.0f) : 0.0f;
	// (the heading: the turning rate summed up, a frame's part of it each time. The direction of travel is given as the
	// heading: the aligning torque is the game's own)
	t.d_rot = m_have ? std::clamp(turning, -20.0f, 20.0f) / 60.0f : 0.0f;
	t.y_rot = t.v_rot = m_have ? float(std::remainder(double(m_yrot) + double(t.d_rot), 6.283185307179586)) : 0.0f;
	const float right = vel[1], front = vel[0];
	const float slip = speed > 15.0f ? std::atan2(std::fabs(right), std::max(std::fabs(front), 1.0f)) : 0.0f;
	t.lat_vel = speed > 1.0f ? right / speed * t.speed * (152.0f / 290.0f) : 0.0f;

	// the wheels in USA's order (1 right front, 2 left front, 3 left rear, 4 right rear)
	static constexpr int kOrder[5] = { 0, 0, 1, 3, 2 };
	int ground[5] = {};
	for (int k = 1; k <= 4; k++)
	{
		const uint32_t i = uint32_t(kOrder[k]);
		const uint16_t kind = u16(md + a.kGround + 2 * i);
		const float load = -f(md + 0x54 + 12 * i + 8);
		ground[k] = kind;
		t.susp_dy[k] = std::isfinite(load) && kind != 6 ? std::clamp((kWeight49 * 0.25f - load) / kLoad49, -30.0f, 30.0f) : 0.0f;
		t.road_poly[k] = kind != 6;
	}
	front_springs(t, -f(md + 0x54 + 8), -f(md + 0x60 + 8), f(md + a.kTravel), f(md + a.kTravel + 4), kWeight49);
	t.air_front = !t.road_poly[1] && !t.road_poly[2];
	t.air_rear = !t.road_poly[3] && !t.road_poly[4];
	t.road_poly[0] = !(t.air_front && t.air_rear);
	t.skid = t.speed > 30.0f && !t.air_front ? std::clamp((slip - 0.09f) / 0.30f, 0.0f, 1.0f) : 0.0f;

	// the ground: the front wheels' the most
	float weight = 0, heavy[5] = {};
	t.surf_amp = 0;
	for (int k = 1; k <= 4; k++)
	{
		if (ground[k] != 1 && ground[k] != 2) continue;
		const bool water = ground[k] == 2;
		const float share = k <= 2 ? 1.0f : 0.4f;
		t.surf_amp += share * (water ? 0.50f : 0.70f);
		t.surf_hz += share * (water ? 9.0f : 18.0f);
		t.surf_grain += share * (water ? 0.0f : 0.25f);
		t.surf_drag += share * (water ? 0.80f : 0.25f);
		weight += share;
		heavy[k] = water ? 1.0f : 0.6f;
	}
	if (weight > 0) { t.surf_hz /= weight; t.surf_grain /= weight; t.surf_drag /= weight; t.surf_amp /= std::max(weight, 1.4f); }
	t.surf_pull = std::clamp(heavy[1] - heavy[2], -1.0f, 1.0f);
	const bool front_off = ground[1] == 1 || ground[1] == 2 || ground[2] == 1 || ground[2] == 2;
	t.onroad = t.air_front ? 0 : front_off ? 0x320 : 0x300;
	{
		auto off = [&](int k) { return ground[k] == 1 || ground[k] == 2; };
		const bool right_off = off(1) || off(4), left_off = off(2) || off(3);
		if (right_off != left_off) m_side = right_off ? -1.0f : 1.0f;
	}

	// what the body touches (as Rush's, by the car's weight)
	const float bx = f(md + a.kBody), by = f(md + a.kBody + 4);
	const bool away = int16_t(u16(md + a.kAway)) >= 0;
	if (!away && std::isfinite(bx) && std::isfinite(by))
	{
		t.lat_acc = std::clamp(by / kWeight49, -40.0f, 40.0f);
		t.long_acc = std::clamp(bx / kWeight49 * 0.4f, -12.0f, 12.0f);
		t.contact = std::fabs(bx) + std::fabs(by) > 1000.0f * kWeight49 / kWeight;
		if (std::fabs(by) > 1000.0f * kWeight49 / kWeight) m_side = by > 0 ? 1.0f : -1.0f;
	}
	if (m_have && away && !m_away) m_hits_hard++;
	m_away = away;
	if (away) { t.air_front = t.air_rear = 1; t.d_rot = 0; t.speed = t.lat_vel = t.skid = 0; t.surf_amp = 0; t.onroad = 0; }
	else if (upright < 0.35f && speed > 15.0f) t.wreck = 1;
	t.hits_hard = m_hits_hard;
	t.dist_to_center = m_side * 100.0f;
	m_yrot = t.y_rot;
	m_have = true;
	return true;
}

// CART Fury 1.00. The player's car (fury::kCar, a pointer to its record), followed over eight races, 28 December 2026.
// Floats unless said otherwise:
//   +48         heading, radians, positive to the left
//   +90         2 driving; 3 its wheels have come off, 0 or 1 thrown over (integer)
//   +A0         the place across the track, metres from its middle, positive to the right; the walls stand at 13 to 19
//   +154        the way of this frame, metres (by fury::kStep: metres a second)
//   +16C, 170, 174, 178   how far the springs are pressed in, 0 to 0.25: left rear, right rear, left front, right front;
//               0 off the ground (the car then falls freely)
//   +1B8        the brake is pressed (integer); +1C4 it slides (integer)
//   +1E0        engine speed, revolutions a minute (15000 the limiter); +1E8 gear, 0 to 3 (integer)
// Every track runs between walls, and the record says nothing of a ground beside the road: there is none. A wall (or a
// car) turns the car along itself within a frame or two and takes its speed: that is how a hit is told here - the game's own
// motor signal kicks at the same time.
bool RushTelemetry::read_fury(Seattle &m, Telemetry &t)
{
	constexpr float kMs = 2.23694f, kScale = 290.0f / 240.0f, kRevs = 15000.0f, kSpring = 0.137f;   // (kSpring: the middle of all races)
	t = Telemetry{};
	const uint32_t car = m.peek32(phys(fury::kCar));
	if (!m.racing() || m.race_over() || (car & 0xfe000003u) != 0x80000000u) { m_have = false; return false; }
	auto u = [&](uint32_t off) { return m.peek32(phys(car + off)); };
	auto f = [&](uint32_t off) { const uint32_t w = u(off); float v; std::memcpy(&v, &w, 4); return v; };
	float step; { const uint32_t w = m.peek32(phys(fury::kStep)); std::memcpy(&step, &w, 4); }
	const float heading = f(0x48), way = f(0x154);
	if (!std::isfinite(step) || step < 0.004f || step > 0.2f || !std::isfinite(heading) || std::fabs(heading) > 7.0f || !std::isfinite(way) || std::fabs(way) > 30.0f) { m_have = false; return false; }

	t.valid = true;
	t.game_force = true;
	t.feel = true;
	const uint32_t state = u(0x90);
	float speed = std::fabs(way) / step;
	const float place[3] = {f(0x3c), f(0x40), f(0x44)};
	if (state < 2)   // (thrown over the car moves without its wheels: +154 is 0)
	{
		const float d = std::sqrt((place[0] - m_place[0]) * (place[0] - m_place[0]) + (place[1] - m_place[1]) * (place[1] - m_place[1]) + (place[2] - m_place[2]) * (place[2] - m_place[2]));
		speed = m_have && std::isfinite(d) && d < 5.0f ? d / step : 0.0f;
	}
	for (int i = 0; i < 3; i++) m_place[i] = place[i];
	t.speed = speed * kMs * kScale;
	t.throttle = float(m.inputs.analog[1]) / 255.0f;
	t.brake = float(m.inputs.analog[2]) / 255.0f;
	t.gear = int(u(0x1e8) & 3) + 1;
	const float revs = f(0x1e0);
	t.rpm = std::isfinite(revs) ? std::clamp(revs * 47.0f / kRevs, 0.0f, 60.0f) : 0.0f;

	const float turn = m_have ? float(std::remainder(double(heading) - double(m_yrot), 6.283185307179586)) : 0.0f, lost = m_have ? m_speed - speed : 0.0f;
	const float across = f(0xa0);
	const bool hit = m_have && state == 2 && (std::fabs(turn) / step > 6.0f || lost > 5.0f);
	if (hit)
	{
		// (a wall on the left turns the car to the right. The game's own kick pushes the wheel away from the wall: the effect goes
		// the same way - towards the wall, as in the Rush games, the two took each other away)
		if (std::fabs(turn) / step > 6.0f) m_side = turn < 0 ? 1.0f : -1.0f;
		else if (std::isfinite(across) && std::fabs(across) > 8.0f) m_side = across > 0 ? -1.0f : 1.0f;
		m_hit_for = 4;
		t.lat_acc = std::clamp(-m_side * (speed * std::fabs(turn) + 0.5f * std::max(lost, 0.0f)), -40.0f, 40.0f);
		t.long_acc = -std::clamp(lost, 0.0f, 12.0f);
	}
	else if (m_hit_for > 0) m_hit_for--;
	t.contact = m_hit_for > 0;
	// (a hit's turn is no turn of the car about itself)
	t.d_rot = m_have && !hit ? std::clamp(turn / step, -20.0f, 20.0f) / 60.0f : 0.0f;
	t.y_rot = t.v_rot = heading;

	// the wheels in USA's order (1 right front, 2 left front, 3 left rear, 4 right rear)
	static constexpr uint32_t kSprings[5] = { 0, 0x178, 0x174, 0x16c, 0x170 };
	float travel[5] = {};
	for (int k = 1; k <= 4; k++)
	{
		travel[k] = f(kSprings[k]);
		if (!std::isfinite(travel[k])) travel[k] = kSpring;
		travel[k] = std::clamp(travel[k], 0.0f, 0.25f);
		t.road_poly[k] = travel[k] > 0.0f;
		t.susp_dy[k] = t.road_poly[k] ? std::clamp((kSpring - travel[k]) * 100.0f, -30.0f, 30.0f) : 0.0f;
	}
	t.front_load = (travel[1] + travel[2]) / (2.0f * kSpring);
	t.front_roll = (travel[2] - travel[1]) * 1000.0f;
	t.air_front = !t.road_poly[1] && !t.road_poly[2];
	t.air_rear = !t.road_poly[3] && !t.road_poly[4];
	t.road_poly[0] = !(t.air_front && t.air_rear);
	t.onroad = t.air_front ? 0 : 0x300;
	t.surf_amp = 0;
	t.skid = u(0x1c4) && !t.air_front && t.speed > 30.0f ? 0.6f : 0.0f;
	if (m_have && state != 2 && !m_away) m_hits_hard++;
	m_away = state != 2;
	if (state < 2) { t.air_front = t.air_rear = 1; t.d_rot = 0; t.skid = 0; t.onroad = 0; if (speed > 5.0f) t.wreck = 1; }
	t.hits_hard = m_hits_hard;
	t.dist_to_center = -m_side * 100.0f;
	m_yrot = heading;
	m_speed = speed;
	m_have = true;
	return true;
}

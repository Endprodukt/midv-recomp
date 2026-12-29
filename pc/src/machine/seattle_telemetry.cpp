#include "seattle_telemetry.h"
#include "seattle.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// California Speed 2.1a. The game keeps a pointer to the car the camera follows at 0x80491740 (in a race the player's car;
// 0x804B0A80 on every start seen). Its record (offsets from it, floats unless said otherwise):
//   +1B8              steering: the front wheels' angle, radians, positive to the left (about +-0.43; -0.0 straight)
//   +1E4..+1EC        position in the world (y downwards)
//   +17C              bits 0x100, 0x200, 0x400, 0x800: the left front, right front, right rear, left rear corner touches a
//                     wall in this picture
//   +20C + 0x40 * i   the four wheels (i = 0..3): +0 the last ground polygon under the wheel (it stays while the car flies),
//                     +4 its kind, the low six bits one of 1 the road, 2 grass, 4 rough ground (meadow, seaweed), 8 earth, sand
//                     and gravel, 0x10 water, 0x20 (not seen); 0x40, 0x80, 0x100 say other things. (The game's own wheel shake takes
//                     them so: 80065E90, its strengths 0, 10, 15, 10, 20, 5 at 800EB9DC.) The ground has no bumps of its
//                     own. +8..+10 the wheel's position, +14..+1C the ground's point under it
//   +3F4              engine speed (integer, 480 at idle .. 8800 at the limiter, up to 10400 for moments in a race)
//   +400              gear (integer), +404 speed (mph / 1.575)
//   +408..+410        velocity in the world, per frame of the game (30 a second)
//   +51C              1 on the ground, 0 in the air
//   +520              2: thrown over, tumbling (seen on opponents)
//   +68C..+6AC        orientation, a 3 x 3 matrix by rows: column 0 the car's left, column 2 its front
// Whether the player races: Seattle::racing, until the finish line or the end of the time (Seattle::race_over).
namespace {
constexpr uint32_t kCarPtr = 0x80491740;
constexpr float kMph = 1.575f;                  // the record's speed to mph
constexpr float kRevsTop = 8800.0f;              // the limiter (FfbModern: 47 = the top)
constexpr float kSpeedScale = 290.0f / 200.0f;  // mph to the V-Unit games' speed units (FfbModern: 290 = full speed)

uint32_t phys(uint32_t va) { return va & 0x1fffffffu; }

// what each kind of ground does to the wheel (Telemetry::surf_*): strength and pitch at full speed, hardness, weight
struct Ground { uint32_t bit; float amp, hz, grain, drag; };
constexpr Ground kGround[] = {
	{ 0x02, 0.70f, 17.0f, 0.00f, 0.25f },   // grass: a soft swell
	{ 0x04, 0.85f, 14.0f, 0.25f, 0.35f },   // rough ground
	{ 0x08, 0.65f, 26.0f, 0.50f, 0.15f },   // earth, sand, gravel: quicker and harder
	{ 0x10, 0.50f, 9.0f, 0.00f, 0.80f },    // water: it holds the wheel
	{ 0x20, 0.40f, 20.0f, 0.25f, 0.10f },
};
}

bool SeattleTelemetry::read(Seattle &m, Telemetry &t)
{
	if (m.fury()) return m_rush.read_fury(m, t);
	if (m.denver()) return m_rush.read_2049(m, t);
	if (m.flagstaff()) return m_rush.read(m, t);
	t = Telemetry{};
	const uint32_t car = m.peek32(phys(kCarPtr));
	if (!m.racing() || m.race_over() || (car & 0xff000000u) != 0x80000000u || (car & 3)) { m_have = false; return false; }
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
	t.rpm = std::clamp(float(int32_t(u(0x3f4))) * 47.0f / kRevsTop, 0.0f, 60.0f);
	t.feel = true;
	t.wreck = u(0x520) == 2 ? 1 : 0;
	t.gear = int(u(0x400));
	// heading and direction of travel, positive to the left as Telemetry's (the front is column 2; x grows to the left)
	const float vel[3] = {f(0x408), f(0x40c), f(0x410)};
	t.y_rot = std::atan2(mx[2], mx[8]);
	t.v_rot = std::hypot(vel[0], vel[2]) > 0.5f ? std::atan2(vel[0], vel[2]) : t.y_rot;
	t.d_rot = m_have ? float(std::remainder(double(t.y_rot) - double(m_yrot), 6.283185307179586)) : 0.0f;
	// The tyres slide: the car travels away from where it points. (Half of a race stays below 0.04 rad, a tenth is above
	// 0.15. The revs say nothing of it: they follow the speed and the gear - 128, 96, 64, 48 a mph - wheels that spin are
	// not in this game's car.)
	{
		const float slip = float(std::remainder(double(t.v_rot) - double(t.y_rot), 6.283185307179586));
		t.skid = t.speed > 30.0f ? std::clamp((std::fabs(slip) - 0.07f) / 0.25f, 0.0f, 1.0f) : 0.0f;
		t.slide = slip >= 0 ? t.skid : -t.skid;
	}
	// The wheels in USA's order (1 right front, 2 left front, 3 left rear, 4 right rear) by where they lie on the car.
	const float c[3] = {f(0x1e4), f(0x1e8), f(0x1ec)};
	int ground[5] = {};
	float load[5] = {};   // how heavy the ground under each wheel is
	t.surf_amp = 0;
	float weight = 0;
	for (uint32_t i = 0; i < 4; i++)
	{
		const uint32_t w = 0x20c + 0x40 * i;
		const float p[3] = {f(w + 8) - c[0], f(w + 12) - c[1], f(w + 16) - c[2]};
		const float left = p[0] * mx[0] + p[1] * mx[3] + p[2] * mx[6], front = p[0] * mx[2] + p[1] * mx[5] + p[2] * mx[8];
		const int k = front >= 0 ? (left >= 0 ? 2 : 1) : (left >= 0 ? 3 : 4);
		const uint32_t poly = u(w), kind = u(w + 4) & 0x3f;
		// (the height of the wheel above its ground, upwards; y grows downwards in the game's world)
		const float dy = std::clamp((f(w + 0x18) - f(w + 12)) * 8.0f, -100.0f, 100.0f);
		t.susp_dy[k] = dy;
		// (on the ground a wheel stands within 5 (dy 40) of it; a wheel that hangs, or the whole car in the air)
		t.road_poly[k] = poly && u(0x51c) != 0 && dy < 64.0f ? 1 : 0;
		t.susp_yv[k] = m_have ? std::clamp((dy - m_dy[i]) * 2.0f, -100.0f, 100.0f) : 0.0f;
		m_dy[i] = dy;
		ground[k] = !poly ? 0 : (kind & 1) ? 0x300 : kind == 0x08 ? 0x310 : 0x320;
		// the ground: the front wheels' the most
		if (t.road_poly[k] && ground[k] != 0x300)
			for (const Ground &g : kGround)
				if (kind & g.bit)
				{
					const float share = k <= 2 ? 1.0f : 0.4f;
					t.surf_amp += share * g.amp; t.surf_hz += share * g.hz; t.surf_grain += share * g.grain; t.surf_drag += share * g.drag;
					weight += share;
					load[k] = g.drag + 0.5f * g.amp;
					break;
				}
	}
	if (weight > 0) { t.surf_hz /= weight; t.surf_grain /= weight; t.surf_drag /= weight; t.surf_amp /= std::max(weight, 1.4f); }
	t.surf_pull = std::clamp((load[1] - load[2]) * 1.6f, -1.0f, 1.0f);   // (one front wheel beside the road: drawn to it)
	t.road_poly[0] = 1;
	t.air_front = !t.road_poly[1] && !t.road_poly[2];
	t.air_rear = !t.road_poly[3] && !t.road_poly[4];
	// the ground: beside the road as soon as one front wheel is
	t.onroad = std::max(ground[1], ground[2]);
	// the side of the road the car is on: where the wheels left it
	{
		auto off = [&](int k) { return ground[k] && ground[k] != 0x300; };
		const bool right_off = off(1) || off(4), left_off = off(2) || off(3);
		if (right_off && !left_off) m_side = -1.0f;
		else if (left_off && !right_off) m_side = 1.0f;
		t.dist_to_center = m_side * 100.0f;
	}
	// hits: a sudden change of the car's velocity across or along it, its side by the corners that touch a wall
	const uint32_t touch = u(0x17c) & 0xf00;
	const float touch_side = float((touch & 0x200 ? 1 : 0) + (touch & 0x400 ? 1 : 0) - (touch & 0x100 ? 1 : 0) - (touch & 0x800 ? 1 : 0));
	if (touch) m_wall_side = touch_side > 0 ? 1.0f : touch_side < 0 ? -1.0f : 0.0f, m_wall_near = 12;
	else if (m_wall_near > 0) m_wall_near--;
	// (along a wall the game has the car touch it every few pictures)
	t.scrape = m_wall_near > 0 && t.speed > 10.0f ? m_wall_side : 0.0f;
	if (m_have)
	{
		const float dv[3] = {vel[0] - m_vel[0], vel[1] - m_vel[1], vel[2] - m_vel[2]};
		const float dv_left = dv[0] * mx[0] + dv[1] * mx[3] + dv[2] * mx[6];
		const float dv_front = dv[0] * mx[2] + dv[1] * mx[5] + dv[2] * mx[8];
		const float jolt = std::hypot(dv_left, dv_front);
		// (a car at 180 mph moves about 114 a frame: a jolt of 10 is a clear knock, 25 a hard one, braking at most 3, the
		// rubbing along a wall 3 to 5. Meeting a wall a light one counts, and a hard one always)
		const bool meets = touch && !m_touch && m_wall_near_was <= 0;
		if ((jolt > (meets ? 2.5f : 6.0f) && m_wall_cool <= 0) || (jolt > 18.0f && m_wall_cool < 8))
		{
			m_hit_speed = jolt * 2.4f;   // (FfbModern: 60 the hardest)
			m_hit_long = std::clamp(-dv_front / jolt, -1.0f, 1.0f);
			m_hit_lat = std::fabs(dv_left) / jolt;
			m_hit_rot = dv_left > 0 ? -0.001f : 0.001f;
			// pushed to the left: what it met was on the right
			m_hit_side = touch && m_wall_side != 0 ? m_wall_side : m_hit_lat > 0.25f ? (dv_left > 0 ? 1.0f : -1.0f) : 0.0f;
			if (touch && m_wall_side != 0) m_hit_lat = std::max(m_hit_lat, 0.45f);   // (a corner into the wall: the wheel is torn to it)
			if (m_hit_lat > 0.25f) { m_side = dv_left > 0 ? -1.0f : 1.0f; t.dist_to_center = m_side * 100.0f; }
			m_car_hits++;
			if (jolt > 25.0f) m_hits_wall++;
			m_wall_cool = 12;
		}
	}
	if (m_wall_cool > 0) m_wall_cool--;
	t.car_hits = m_car_hits; t.car_hit_speed = m_hit_speed; t.car_hit_rot = m_hit_rot; t.car_hit_long = m_hit_long;
	t.car_hit_lat = m_hit_lat; t.car_hit_side = m_hit_side;
	t.hits_wall = m_hits_wall;
	m_touch = touch; m_wall_near_was = m_wall_near;
	m_yrot = t.y_rot;
	for (int i = 0; i < 3; i++) m_vel[i] = vel[i];
	m_have = true;
	return true;
}

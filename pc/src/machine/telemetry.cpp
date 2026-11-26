#include "telemetry.h"
#include "midvunit.h"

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
		t.car_hits = m_car_hits; t.car_hit_speed = m_car_hit[0]; t.car_hit_rot = m_car_hit[1]; t.car_hit_long = m_car_hit[2]; t.car_hit_lat = m_car_hit[3];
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
	t.onroad = n(30); t.bump = n(51); t.spin = n(49); t.air_front = n(31); t.air_rear = n(32); t.gear = n(56);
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
	t.car_hits = m_car_hits; t.car_hit_speed = m_car_hit[0]; t.car_hit_rot = m_car_hit[1]; t.car_hit_long = m_car_hit[2]; t.car_hit_lat = m_car_hit[3];
	t.wreck = m_wreck_addr ? int(m_ram0[m_wreck_addr] != 0) : 0;
	return true;
}

// Off Road Challenge.
bool MidVUnit::offroad_telemetry(Telemetry &t) const
{
	(void)t;
	return false;
}

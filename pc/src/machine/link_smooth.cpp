// MidV Recomp
// The other cabinets' cars between their packets: link_smooth.h.
#include "machine/link_smooth.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
const double kPi = 3.14159265358979323846;
const double kAheadMost = 15;      // frames a car drives on without a packet: half a second
const double kStep = 4000;         // a step of more than this in a frame is no driving (the car was put somewhere)
const double kSnap = 6000;         // a correction of more than this is not spread
const double kSpread = 0.85;       // the share of a correction that is left after a frame
const size_t kKept = 8;

double wrap(double a) { a = std::fmod(a + kPi, 2 * kPi); return (a < 0 ? a + 2 * kPi : a) - kPi; }
int16_t rd16(const uint8_t *p) { return int16_t(p[0] | p[1] << 8); }
void wr16(uint8_t *p, double v)
{
	const int i = int(std::lround(std::clamp(v, -32768.0, 32767.0)));
	p[0] = uint8_t(i); p[1] = uint8_t(i >> 8);
}
double rd32(const uint8_t *p) { return double(int32_t(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24)); }
void wr32(uint8_t *p, double v)
{
	const uint32_t i = uint32_t(int32_t(std::llround(std::clamp(v, -2147483000.0, 2147483000.0))));
	for (int b = 0; b < 4; b++) p[b] = uint8_t(i >> (8 * b));
}
// a number of the TMS320C3x, as Cruis'n Exotica's messages hold them: the exponent, the sign, 23 bits behind the point
double rdti(const uint8_t *p)
{
	const uint32_t w = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
	const int e = int8_t(w >> 24);
	if (e == -128) return 0.0;
	const double f = double(w & 0x7fffff) / 8388608.0;
	return std::ldexp((w >> 23) & 1 ? -2.0 + f : 1.0 + f, e);
}
void wrti(uint8_t *p, double v)
{
	uint32_t w = 0x80000000u;   // (0)
	if (v != 0.0 && std::isfinite(v))
	{
		int e;
		const double half = std::frexp(std::abs(v), &e);   // (0.5 up to 1)
		e -= 1;                                             // v is 1 up to 2 times 2^e, or -2 up to -1 times it:
		if (v < 0 && half == 0.5) e -= 1;                   // (-1 is -2 times the half)
		long long f = std::llround((std::ldexp(v, -e) + (v > 0 ? -1.0 : 2.0)) * 8388608.0);
		if (f >= 8388608) { f = 0; e += v > 0 ? 1 : -1; }
		if (e > 127) { e = 127; f = v > 0 ? 0x7fffff : 0; }
		if (e >= -127) w = uint32_t(uint8_t(int8_t(e))) << 24 | (v < 0 ? 0x800000u : 0u) | uint32_t(f);
	}
	for (int b = 0; b < 4; b++) p[b] = uint8_t(w >> (8 * b));
}
// nine numbers that are a rotation (of 1/32000 in two bytes, or Cruis'n Exotica's): each row as long as 1, the rows
// square to each other
bool rotation(const uint8_t *p, bool words)
{
	double m[9];
	for (int k = 0; k < 9; k++) m[k] = words ? rdti(p + 4 * k) : rd16(p + 2 * k) / 32000.0;
	for (int r = 0; r < 3; r++)
	{
		const double *a = m + 3 * r, *b = m + 3 * ((r + 1) % 3);
		if (std::abs(a[0] * a[0] + a[1] * a[1] + a[2] * a[2] - 1.0) > 0.03) return false;
		if (std::abs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) > 0.03) return false;
	}
	return true;
}
// the messages of a packet (COMM.ASM: the number of data words and its complement, the data, its sum): false when
// it is not that
bool packet_data(const std::array<uint8_t, 0x300> &f, const uint8_t *&data, size_t &size)
{
	const size_t length = size_t(f[0x2fe]) << 8 | f[0x2ff];
	if (length < 1 + 4 + 2 + 2 || length > 0x2fe) return false;
	const size_t words = size_t(f[1]) << 8 | f[2];
	if ((words ^ (size_t(f[3]) << 8 | f[4])) != 0xffff || words * 2 != length - 7) return false;
	data = f.data() + 5; size = words * 2;
	unsigned sum = 0;
	for (size_t j = 0; j < size; j++) sum += data[j];
	return (sum & 0xffff) == (unsigned(f[5 + size]) << 8 | f[6 + size]);
}
}

// A car's message, both games: the kind, the car's number (Cruis'n USA one byte, Cruis'n World two), the place as
// three numbers of four bytes, the matrix as nine of two, CARYROT, CARTURN, CARVROT in 1/1000 and CARSPEED as two
// bytes each, then in the air front / rear, the brake (World one byte more) and the track piece in three bytes.
// The kinds: Cruis'n USA CB_CAR_UPDATE 7, CB_RACER_UPDATE 12, CB_RHO_UPDATE 18, CB_FLY_UPDATE 21 (COMM.EQU); Cruis'n
// World 0C the player's, 0E the racers, 10 the traffic (from its packets, 23 December 2026: 17800 such messages in
// 4200 packets, each cabinet's every frame).
// Cruis'n Exotica 2.4 (from a slave's blocks, 23 December 2026; 2168 of them in a race, the player's car and four to
// seven computer cars in each): 23 words - 10Ch and a word that stays (the player's car), or 10Eh and the car's
// number; the place and the matrix as twelve numbers; CARYROT, CARTURN, CARVROT in radians and CARSPEED (the car's
// way is against CARYROT, a step in a picture 1.62 times CARSPEED, as measured from the places); five more words.
bool LinkSmooth::set_game(int game)
{
	reset();
	m_head = m_size = 0;
	m_words = false;
	std::memset(m_kinds, 0, sizeof m_kinds);
	if (game == 1) { m_head = 2; m_size = 46; m_kinds[0] = 7; m_kinds[1] = 12; m_kinds[2] = 18; m_kinds[3] = 21; }
	else if (game == 2) { m_head = 3; m_size = 48; m_kinds[0] = 0x0c; m_kinds[1] = 0x0e; m_kinds[2] = 0x10; }
	else if (game == 4) { m_words = true; m_head = 8; m_size = 92; m_kinds[0] = 0x0c; m_kinds[1] = 0x0e; }
	return m_size != 0;
}

void LinkSmooth::reset()
{
	m_tracks.clear();
	m_n = m_t = m_jitter = 0;
	m_running = false;
	m_next = 0;
}

// the next car's message at or after `from` (n: none)
size_t LinkSmooth::find(const uint8_t *data, size_t n, size_t from) const
{
	if (!m_size) return n;
	for (size_t i = from; i + size_t(m_size) <= n; i += m_words ? 4 : 1)
	{
		const uint8_t k = data[i];
		if (k == 0 || (k != m_kinds[0] && k != m_kinds[1] && k != m_kinds[2] && k != m_kinds[3])) continue;
		if (m_words && (data[i + 1] != 1 || data[i + 2] || data[i + 3])) continue;
		if (rotation(data + i + m_head + 12, m_words)) return i;
	}
	return n;
}

// The car's name: its kind and number. (The racers and the traffic have their own numbers; a car of the traffic that
// flies after a crash, Cruis'n USA's 21, is still that car.)
uint32_t LinkSmooth::key(const uint8_t *m) const
{
	if (m_words) return uint32_t(m[0]) << 16 | (m[0] == m_kinds[0] ? 0u : uint32_t(m[4]) | uint32_t(m[5]) << 8);
	const uint8_t kind = m[0] == 21 && m_kinds[3] == 21 ? 18 : m[0];
	return uint32_t(kind) << 16 | uint32_t(m[1]) | (m_head == 3 ? uint32_t(m[2]) << 8 : 0u);
}

// The car at the other game's frame `at`. False: nothing to show (no packet for too long).
bool LinkSmooth::pose(const Track &t, double at, Sample &out)
{
	if (t.s.empty()) return false;
	const Sample &last = t.s.back();
	if (at <= last.n)
	{
		// between two packets
		size_t i = t.s.size() - 1;
		while (i > 0 && t.s[i - 1].n >= at) i--;
		if (i == 0) { out = t.s.front(); return true; }
		const Sample &a = t.s[i - 1], &b = t.s[i];
		const double f = std::clamp((at - a.n) / (b.n - a.n), 0.0, 1.0);
		out = f < 0.5 ? a : b;
		double step = 0;
		for (int k = 0; k < 3; k++) step += (b.p[k] - a.p[k]) * (b.p[k] - a.p[k]);
		if (std::sqrt(step) > kStep * (b.n - a.n)) return true;
		for (int k = 0; k < 3; k++) out.p[k] = a.p[k] + (b.p[k] - a.p[k]) * f;
		for (int k = 0; k < 9; k++) out.m[k] = a.m[k] + (b.m[k] - a.m[k]) * f;
		out.yrot = wrap(a.yrot + wrap(b.yrot - a.yrot) * f);
		out.vrot = wrap(a.vrot + wrap(b.vrot - a.vrot) * f);
		out.turn = a.turn + (b.turn - a.turn) * f;
		out.speed = a.speed + (b.speed - a.speed) * f;
		return true;
	}
	// past the newest packet: on by its last step, turning as it turned
	const double ahead = at - last.n;
	if (ahead > kAheadMost) return false;
	out = last;
	if (t.s.size() < 2) return true;
	const Sample &prev = t.s[t.s.size() - 2];
	const double dn = last.n - prev.n;
	double v[3];
	for (int k = 0; k < 3; k++) v[k] = (last.p[k] - prev.p[k]) / dn;
	if (std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) > kStep) return true;
	double w = 0;   // the heading's change in a frame
	if (t.s.size() >= 3)
	{
		const Sample &pp = t.s[t.s.size() - 3];
		const double un = prev.n - pp.n, ux = (prev.p[0] - pp.p[0]) / un, uz = (prev.p[2] - pp.p[2]) / un;
		if (std::hypot(v[0], v[2]) > 60 && std::hypot(ux, uz) > 60 && std::hypot(ux, uz) < kStep)
			w = std::clamp(wrap(std::atan2(v[0], v[2]) - std::atan2(ux, uz)) / ((dn + un) / 2), -0.04, 0.04);
	}
	double done = 0, fall = 1;
	while (done < ahead)
	{
		const double s = std::min(1.0, ahead - done), a = w * (done + 0.5 + s / 2), c = std::cos(a), sn = std::sin(a);
		out.p[0] += s * (v[0] * c + v[2] * sn);
		out.p[1] += s * v[1] * fall;
		out.p[2] += s * (v[2] * c - v[0] * sn);
		done += s; fall *= 0.85;   // (a car in the air or on a bump does not go on rising)
	}
	// the body turns with it (the heading above is -CARYROT; the matrix is the turn about Y times the car's own tilt)
	const double turn = -w * ahead, c = std::cos(turn), sn = std::sin(turn);
	out.yrot = wrap(last.yrot + turn);
	out.vrot = wrap(last.vrot + turn);
	for (int k = 0; k < 3; k++)
	{
		out.m[k] = c * last.m[k] - sn * last.m[6 + k];
		out.m[6 + k] = sn * last.m[k] + c * last.m[6 + k];
	}
	return true;
}

void LinkSmooth::write(const Sample &s, const double err[3], std::vector<uint8_t> &out) const
{
	const size_t at = out.size();
	out.insert(out.end(), s.bytes.begin(), s.bytes.begin() + m_size);
	uint8_t *m = out.data() + at + m_head;
	if (m_words)
	{
		// (the angles stay on the turn the game's own were on: it counts them on past a full turn)
		const double yrot = rdti(m + 48), vrot = rdti(m + 56);
		for (int k = 0; k < 3; k++) wrti(m + 4 * k, s.p[k] + err[k]);
		for (int k = 0; k < 9; k++) wrti(m + 12 + 4 * k, s.m[k]);
		wrti(m + 48, yrot + wrap(s.yrot - yrot)); wrti(m + 52, s.turn); wrti(m + 56, vrot + wrap(s.vrot - vrot)); wrti(m + 60, s.speed);
		return;
	}
	for (int k = 0; k < 3; k++) wr32(m + 4 * k, s.p[k] + err[k]);
	for (int k = 0; k < 9; k++) wr16(m + 12 + 2 * k, s.m[k] * 32000.0);
	wr16(m + 30, s.yrot * 1000.0); wr16(m + 32, s.turn * 1000.0); wr16(m + 34, s.vrot * 1000.0); wr16(m + 36, s.speed);
}

void LinkSmooth::sent(const uint8_t *data, size_t n)
{
	if (m_tracks.empty()) return;
	for (size_t i = find(data, n, 0); i < n; i = find(data, n, i + size_t(m_size)))
		if (data[i] != m_kinds[0]) m_tracks.erase(key(data + i));   // (not the player's car: each cabinet has its own)
}

int LinkSmooth::read(const std::deque<std::array<uint8_t, 0x300>> &q, std::vector<uint8_t> &out, size_t most)
{
	out.clear();
	if (!m_size || m_words) return -1;
	std::vector<std::pair<const uint8_t *, size_t>> datas;
	for (const auto &f : q)
	{
		const uint8_t *d; size_t size;
		if (!packet_data(f, d, size)) { if (datas.empty()) return -1; break; }
		datas.push_back({d, size});
	}
	return take(datas, out, most);
}

int LinkSmooth::read_words(const std::vector<std::vector<uint32_t>> &blocks, std::vector<uint32_t> &out, size_t most)
{
	out.clear();
	if (!m_size || !m_words) return -1;
	std::vector<std::vector<uint8_t>> bytes(blocks.size());
	std::vector<std::pair<const uint8_t *, size_t>> datas;
	for (size_t b = 0; b < blocks.size(); b++)
	{
		bytes[b].reserve(4 * blocks[b].size());
		for (const uint32_t w : blocks[b]) for (int k = 0; k < 4; k++) bytes[b].push_back(uint8_t(w >> (8 * k)));
		datas.push_back({bytes[b].data(), bytes[b].size()});
	}
	std::vector<uint8_t> made;
	const int used = take(datas, made, 4 * most);
	for (size_t i = 0; i + 4 <= made.size(); i += 4) out.push_back(uint32_t(made[i]) | uint32_t(made[i + 1]) << 8 | uint32_t(made[i + 2]) << 16 | uint32_t(made[i + 3]) << 24);
	return used;
}

// `datas`: the messages of the packets that wait, oldest first
int LinkSmooth::take(const std::vector<std::pair<const uint8_t *, size_t>> &datas, std::vector<uint8_t> &out, size_t most)
{
	// The packets taken now: as many as leave room for the cars (a game that was held up has many waiting).
	struct Part { const uint8_t *p; size_t n; bool car; double frame; };
	std::vector<Part> parts;
	const size_t room = most > m_tracks.size() * size_t(m_size) ? most - m_tracks.size() * size_t(m_size) : 0;
	int used = 0;
	size_t pass = 0;
	for (const auto &[d, size] : datas)
	{
		const size_t first = parts.size();
		size_t add = 0, i = 0;
		while (i < size)
		{
			const size_t c = find(d, size, i);
			if (c > i) { parts.push_back({d + i, c - i, false, m_n + used + 1}); add += c - i; }
			if (c < size) parts.push_back({d + c, size_t(m_size), true, m_n + used + 1});
			i = c < size ? c + size_t(m_size) : size;
		}
		// (what fills a packet's last word is left out: the packet made here is filled itself)
		if (!m_words && parts.size() > first && !parts.back().car && parts.back().n == 1 && parts.back().p[0] == 0) { parts.pop_back(); add--; }
		if (used && pass + add > room) { parts.resize(first); break; }
		pass += add; used++;
	}

	// The moment shown: one frame on for each read, pulled towards its place behind the newest packet.
	const double newest = m_n + used;
	m_jitter += (std::abs(double(used) - 1.0) - m_jitter) * 0.05;
	const double behind = std::clamp(1.0 + 2.5 * m_jitter, 1.5, 3.0);
	if (m_running)
	{
		m_t += 1.0 + std::clamp(0.02 * (newest - behind - m_t), -0.1, 0.1);
		if (std::abs(newest - behind - m_t) > 30) { m_t = newest - behind; for (auto &t : m_tracks) t.second.shown = false; }
		m_t = std::min(m_t, newest + kAheadMost);
	}
	// where each car is at that moment by what was known before these packets
	std::map<uint32_t, Sample> before;
	if (m_running)
		for (auto &t : m_tracks) { Sample s; if (t.second.shown && pose(t.second, m_t, s)) before[t.first] = s; }

	// the packets: the cars' places are kept, and a car that a packet does not have is no longer the other cabinet's
	std::vector<uint32_t> fresh;
	for (auto &t : m_tracks) t.second.fresh = false;
	for (int k = 1; k <= used; k++)
	{
		const double frame = m_n + k;
		for (const Part &m : parts)
		{
			if (!m.car || m.frame != frame) continue;
			Sample s;
			s.n = frame;
			std::memcpy(s.bytes.data(), m.p, size_t(m_size));
			const uint8_t *v = m.p + m_head;
			if (m_words)
			{
				for (int c = 0; c < 3; c++) s.p[c] = rdti(v + 4 * c);
				for (int c = 0; c < 9; c++) s.m[c] = rdti(v + 12 + 4 * c);
				s.yrot = rdti(v + 48); s.turn = rdti(v + 52); s.vrot = rdti(v + 56); s.speed = rdti(v + 60);
			}
			else
			{
				for (int c = 0; c < 3; c++) s.p[c] = rd32(v + 4 * c);
				for (int c = 0; c < 9; c++) s.m[c] = rd16(v + 12 + 2 * c) / 32000.0;
				s.yrot = rd16(v + 30) / 1000.0; s.turn = rd16(v + 32) / 1000.0; s.vrot = rd16(v + 34) / 1000.0; s.speed = rd16(v + 36);
			}
			const uint32_t name = key(m.p);
			const bool is_new = m_tracks.find(name) == m_tracks.end();
			Track &t = m_tracks[name];
			if (is_new) t.fresh = true;
			if (!t.s.empty() && t.s.back().n >= s.n) t.s.back() = s;   // (twice in one packet: the later counts)
			else t.s.push_back(s);
			if (t.s.size() > kKept) t.s.pop_front();
			if (std::find(fresh.begin(), fresh.end(), name) == fresh.end()) fresh.push_back(name);
			if (!m_running) { m_running = true; m_t = s.n - behind; }
		}
		for (auto it = m_tracks.begin(); it != m_tracks.end();) it = it->second.s.back().n < frame ? m_tracks.erase(it) : std::next(it);
	}
	m_n = newest;

	// what the new packets change at this moment is spread over the next frames
	for (const uint32_t name : fresh)
	{
		const auto it = m_tracks.find(name);
		if (it == m_tracks.end()) continue;
		Track &t = it->second;
		const auto b = before.find(name);
		Sample now;
		if (b == before.end() || !pose(t, m_t, now)) { t.err[0] = t.err[1] = t.err[2] = 0; continue; }
		double e[3], size = 0;
		for (int k = 0; k < 3; k++) { e[k] = t.err[k] + b->second.p[k] - now.p[k]; size += e[k] * e[k]; }
		const bool spread = std::sqrt(size) < kSnap;
		for (int k = 0; k < 3; k++) t.err[k] = spread ? e[k] : 0;
	}

	// Every car once: the player's first, the others from where the last read stopped when not all fit. The cars the
	// game knows come before the packets' other messages (a message that hands a car over finds it where it was
	// shown), a car first heard of in this read after them (the message that makes it is among them).
	std::vector<uint32_t> order;
	for (auto &t : m_tracks) if (!t.second.fresh) order.push_back(t.first);
	const uint32_t player = uint32_t(m_kinds[0]) << 16;
	const auto mine = std::find_if(order.begin(), order.end(), [&](uint32_t n) { return (n & 0xff0000) == player; });
	if (mine != order.end()) std::rotate(order.begin(), mine, mine + 1);
	const size_t others = mine != order.end() ? 1 : 0;
	if (order.size() > others + 1) std::rotate(order.begin() + others, order.begin() + others + (m_next % (order.size() - others)), order.end());
	for (auto &t : m_tracks) if (t.second.fresh) order.push_back(t.first);
	bool ahead = false, passed = false;
	size_t written = 0;
	// (Cruis'n Exotica: what stands before a block's first car stays before the cars, the block as the game made it)
	size_t lead = 0;
	if (m_words) for (; lead < parts.size() && !parts[lead].car; lead++) out.insert(out.end(), parts[lead].p, parts[lead].p + parts[lead].n);
	const auto pass_all = [&]() { for (size_t k = lead; k < parts.size(); k++) if (!parts[k].car) out.insert(out.end(), parts[k].p, parts[k].p + parts[k].n); passed = true; };
	for (const uint32_t name : order)
	{
		Track &t = m_tracks[name];
		if (t.fresh && !passed) pass_all();
		Sample s;
		if (!m_running || !pose(t, m_t, s)) { t.shown = false; continue; }
		if (out.size() + size_t(m_size) + (passed ? 0 : pass) > most) { t.shown = false; stat_left_out++; continue; }
		write(s, t.err, out);
		for (double &e : t.err) e *= kSpread;
		t.shown = true;
		if ((name & 0xff0000) != player) written++;
		if (m_t > t.s.back().n) { ahead = true; stat_ahead_most = std::max(stat_ahead_most, m_t - t.s.back().n); }
	}
	if (!passed) pass_all();
	if (m_tracks.empty()) m_running = false;
	m_next += written;
	if (ahead) stat_ahead++;
	stat_behind = m_running ? newest - m_t : 0;
	return used;
}

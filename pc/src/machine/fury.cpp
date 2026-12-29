// CART Fury Championship Racing: the PC version's changes to the game (seattle.h, fury.h).
#include "fury.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../cpu/mips3/mips3.h"
#include "../video/voodoo/voodoo1.h"
#include "cartfury_options.h"
#include "seattle.h"

namespace {

float f_of(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
uint32_t w_of(float f) { uint32_t w; std::memcpy(&w, &f, 4); return w; }

}

// the game's program is in memory (the disk's loader puts others there before it) and it is the one the addresses are for
bool Seattle::fury_loaded() const
{
	return ram32(fury::kLevels[0].entry) == fury::kLevels[0].word && ram32(fury::kLevels[1].entry) == fury::kLevels[1].word &&
	       (m_fury_wide || ram32(fury::kWidths[0]) == w_of(float(fury::kWidth)));
}

uint32_t Seattle::fury_state() const { return fury_loaded() ? ram32(fury::kState) : ~0u; }

bool Seattle::fury_racing() const
{
	switch (fury_state())
	{
	case fury::state::Race: case fury::state::RaceLinked: case fury::state::RaceEnd: case fury::state::RaceEnd2:
	case fury::state::Qualifying: case fury::state::SimRace: case fury::state::SimRaceLinked: case fury::state::SimEnd: case fury::state::SimEnd2: return true;
	default: return false;
	}
}

bool Seattle::fury_over() const
{
	const uint32_t s = fury_state();
	return s == fury::state::RaceEnd || s == fury::state::RaceEnd2 || s == fury::state::SimEnd || s == fury::state::SimEnd2 || (fury_racing() && ram32(fury::kEnding) != 0);
}

// The track, the driver and the driving style are chosen with the wheel, whose place is the choice (input/wheel_steps.h)
WheelChoice Seattle::fury_wheel_choice() const
{
	WheelChoice w;
	const uint32_t s = fury_state();
	if (s == fury::state::InitialsSeason || s == fury::state::InitialsSim)
	{
		const uint32_t of = ram32(fury::kInitialsOf);
		if (of > 3) return w;
		w.up = true; w.screen = s;
		for (uint32_t i = 0; i < 4; i++) { const uint32_t at = fury::kInitials + of * 5 + i; w.chosen = w.chosen << 8 | (ram32(at & ~3u) >> ((at & 3) * 8) & 0xff); }
		return w;
	}
	if (s != fury::state::Track && s != fury::state::Driver && s != fury::state::Style) return w;
	w.up = true; w.screen = s;
	w.chosen = ram32(s == fury::state::Track ? fury::kTrackChosen : s == fury::state::Driver ? fury::kDriverChosen : fury::kStyleChosen);
	if (s == fury::state::Track) w.shared = 30.0f;   // (the first gas sets the track of all linked cabinets and takes them along)
	return w;
}

void Seattle::fury_install()
{
	for (const fury::Level &l : fury::kLevels)
	{
		m_cpu->add_pc_hook(l.entry, [this](mips::Mips3 &) { hook_fury_level(); });
		m_cpu->add_pc_hook(l.after_camera, [this](mips::Mips3 &) { hook_fury_camera(); });
		m_cpu->add_pc_hook(l.end, [this](mips::Mips3 &) { hook_fury_level_end(); });
	}
	m_cpu->add_pc_hook(fury::kWait, [this](mips::Mips3 &) { hook_fury_wait(); });
	m_cpu->add_pc_hook(fury::kSaveRead, [this](mips::Mips3 &) { hook_fury_save(); });
}

// Before a turn of the kernel's wait for a number of vertical blanks (800147F8): interrupts off, the time read, interrupts
// on, the time compared with the longest it may take, and the count, which the interrupt makes, with what is waited for.
// While both comparisons go on, a turn changes nothing but the cycles left: skip_turns, as Rush 2049's waits.
void Seattle::hook_fury_wait()
{
	if (!fast_copy) return;
	for (const auto &w : fury::kWaitWords) if (ram32(w.at) != w.word) return;
	const uint64_t *r = m_cpu->r;
	const uint32_t want = uint32_t(r[21]), count = ram32(uint32_t(r[20]) - 4);
	if (int32_t(want) < 0 || ram32(uint32_t(r[20])) != 0 || count >= want) return;
	const uint64_t now = uint64_t(ram32(fury::kTime + 4)) << 32 | ram32(fury::kTime), since = uint64_t(ram32(fury::kWaitSince + 4)) << 32 | ram32(fury::kWaitSince);
	const uint64_t longest = uint64_t(uint32_t(r[19])) << 32 | uint32_t(r[18]);
	if (now < since || now - since > longest) return;
	skip_turns(fury::kWaitTurn);
}

// The game has read its save (80113608: the timekeeper's memory where its check sums hold, else the disk's copy): the PC
// version's changes go in here, before anything reads an adjustment. The whole image is marked to be written, as the game
// marks what it changes, so that the timekeeper's memory holds all of it from the first start on.
void Seattle::hook_fury_save()
{
	namespace o = cartfury_options;
	if (!fury_adjust || !fury_loaded()) return;
	uint32_t old[o::kCount + 1], v[o::kCount + 1];
	const bool first = !o::read(m_cmos.data(), old);
	for (int i = 0; i <= o::kCount; i++) v[i] = old[i] = ram32(o::kImage + o::kAt + 4 * uint32_t(i));
	fury_adjust(v, first);
	if (!first && std::memcmp(v, old, sizeof(v)) == 0) return;
	for (int i = 0; i <= o::kCount; i++) set_ram32(o::kImage + o::kAt + 4 * uint32_t(i), v[i]);
	const uint32_t from = first ? o::kBegin : o::kAt, to = first ? o::kEnd : o::kAt + 4 * (o::kCount + 1);
	std::memset(ram() + ((o::kMarks + from) & 0x1ffffff), 1, to - from);
	set_ram32(o::kMarkFirst, std::min(ram32(o::kMarked) ? ram32(o::kMarkFirst) : from, from));
	set_ram32(o::kMarkLast, std::max(ram32(o::kMarked) ? ram32(o::kMarkLast) : to - 1, to - 1));
	set_ram32(o::kMarked, 1);
}

// The level is about to be drawn. Widescreen: until it is done, the world's functions see a picture that is wider by the
// columns on both sides - its width and its middle -, so they leave out and cut what lies outside that one, and the
// graphics chip is told to take the columns off again (set_draw_shift): the picture's middle stays the cabinet's, the rest
// lies left of 0 and right of 512. The overlays, drawn after the level, keep the cabinet's picture.
void Seattle::hook_fury_level()
{
	if (m_wide_columns <= 0 || !fury_loaded()) return;
	const uint32_t width = w_of(float(fury::kWidth + 2 * m_wide_columns)), middle = w_of(float(fury::kWidth / 2 + m_wide_columns));
	for (uint32_t at : fury::kWidths) set_ram32(at, width);
	for (uint32_t at : fury::kMiddles) set_ram32(at, middle);
	m_fury_wide = true;
	set_ram32(fury::kMiddleX, w_of(f_of(ram32(fury::kMiddleX)) + float(m_wide_columns)));
	m_voodoo->set_draw_shift(float(m_wide_columns));
}

// The camera has been set for this picture: its middle (each camera function writes the cabinet's), the sectors to draw and
// the detail.
void Seattle::hook_fury_camera()
{
	if (!fury_loaded()) return;
	if (m_fury_wide) set_ram32(fury::kMiddleX, w_of(float(fury::kWidth / 2 + m_wide_columns)));
	fury_sectors();
	if (no_lod) { m_fury_detail = ram32(fury::kDetail); set_ram32(fury::kDetail, 0); }
}

void Seattle::hook_fury_level_end()
{
	if (no_lod && fury_loaded() && ram32(fury::kDetail) == 0) set_ram32(fury::kDetail, m_fury_detail);
	if (!m_fury_wide) return;
	const uint32_t width = w_of(float(fury::kWidth)), middle = w_of(float(fury::kWidth / 2));
	for (uint32_t at : fury::kWidths) set_ram32(at, width);
	for (uint32_t at : fury::kMiddles) set_ram32(at, middle);
	set_ram32(fury::kMiddleX, middle);
	m_fury_wide = false;
	m_voodoo->set_draw_shift(0.0f);
}

// The sectors that are drawn. Widescreen: those of the directions at the picture's sides too (the table's pair is what the
// cabinet's picture shows for a direction). Draw distance: more sectors where the range ends, as many times its length
// as the setting says; what is hidden there is hidden by what stands before it, as on the cabinet.
void Seattle::fury_sectors()
{
	if (m_wide_columns <= 0 && draw_distance <= 1.0f) return;
	const uint32_t piece = ram32(fury::kPiece), base = ram32(fury::kSectors), last_at = ram32(fury::kSectorsEnd);
	if (piece - 0x80000000u >= 0x2000000u || last_at < base) return;
	const int n = int((last_at - base) / fury::kSectorSize) + 1;
	int first = int(ram32(fury::kSectorFirst)), last = int(ram32(fury::kSectorLast));
	if (n < 2 || n > 1000 || first < 0 || first >= n || last < 0 || last >= n) return;
	auto length = [&](int a, int b) { return (b - a + n) % n; };   // (sectors from a to b in the ring)
	const float heading = f_of(ram32(fury::kHeading));
	constexpr float kPi = 3.14159265f, kStep = kPi / 20.0f;
	auto pair = [&](float a, int &f, int &l) {
		while (a >= kPi) a -= 2 * kPi;
		while (a < -kPi) a += 2 * kPi;
		const int i = std::min(int(std::fabs(a) / kStep), 19) + (a < 0 ? 20 : 0);
		f = int(ram32(piece + fury::kPieceSeen + 8 * uint32_t(i))); l = int(ram32(piece + fury::kPieceSeen + 4 + 8 * uint32_t(i)));
		return f >= 0 && f < n && l >= 0 && l < n;
	};
	int len = length(first, last);
	if (m_wide_columns > 0 && std::isfinite(heading) && std::fabs(heading) < 7.0f)
	{
		const float focal = f_of(ram32(fury::kFocal));
		const float half = std::atan(float(fury::kWidth / 2) / std::max(focal, 1.0f)), wide = std::atan(float(fury::kWidth / 2 + m_wide_columns) / std::max(focal, 1.0f));
		const int steps = int(std::ceil((wide - half) / kStep));
		for (int k = -steps; k <= steps; k++)
		{
			int f, l;
			if (!k || !pair(heading + float(k) * kStep, f, l)) continue;
			// the shortest range that has both
			const int in_f = length(first, f), in_l = length(first, l);
			if (in_f <= len && in_l <= len && in_f <= in_l) continue;
			const int a = std::max(len, length(first, f) + length(f, l));                       // (from the range's first on)
			const int b = std::max(length(f, l), length(f, first) + len);                       // (from the other's first on)
			if (a <= b) len = a; else { first = f; len = b; }
			if (len >= n - 1) { len = n - 1; break; }
		}
	}
	if (draw_distance > 1.0f)
	{
		// the end that is further away from the camera's own sector
		const int more = std::min(int(std::lround(float(len + 1) * (draw_distance - 1.0f))), n - 1 - len);
		const int own = int(ram32(piece));
		const bool ahead = own < 0 || own >= n || std::min(length(own, first), length(first, own)) <= std::min(length(own, (first + len) % n), length((first + len) % n, own));
		if (!ahead) first = (first - more + n) % n;
		len += more;
	}
	set_ram32(fury::kSectorFirst, uint32_t(first));
	set_ram32(fury::kSectorLast, uint32_t((first + len) % n));
}

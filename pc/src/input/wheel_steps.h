#pragma once
// The games choose the track, the car and the transmission with the steering wheel: where the wheel stands is what is
// chosen ("turn to select"). With a real wheel or a stick that is fine. With keys or a d-pad it was not: a key turned the
// wheel as long as it was held and let it run back to the centre afterwards, so the choice ran through the entries and
// fell back to the middle one (the user, 23 December 2026: keys and d-pad friendlier in the selection screens, the analog
// controls exactly as they are).
//
// WheelSteps makes one press one entry. The game says what is chosen (WheelChoice, read from its memory by the machine);
// a press turns a wheel of its own until the choice has changed, and holds it there. It needs no table of the entries'
// places: the game's own answer ends the step. A screen whose wheel turns a carousel while it is off the centre (Off
// Road Challenge's trucks) is `turning`: the wheel is put to one side for a moment, which starts one turn, and centred
// again before the turn ends (held until the next entry is there, the game began a second turn in that same frame).
// At the last entry the wheel runs to its end without a change and comes back; that end is remembered, a further press
// that way does nothing. A press the other way gives up a step that is still running.
// The analog controls are not touched: the steps hold the wheel only from a press on, and give it back as soon as the
// analog wheel moves, the screen changes or ends.
#include <algorithm>
#include <cmath>
#include <cstdint>

struct WheelChoice
{
	bool up = false;        // a screen chosen with the wheel is on
	bool turning = false;   // the wheel off its centre moves the choice on (a carousel); false: the wheel's place is the choice
	uint32_t screen = 0;    // which screen (any number that differs between the screens of one game)
	uint32_t chosen = 0;    // what is chosen now (any number that changes with the choice)
	float shared = 0.0f;    // linked cabinets choose this together, the first gas for all of them: the seconds the game gives for it
	bool follow = false;    // ... but the others are not taken along: each has to choose the same (the Rush games)
	bool own = false;       // ... or each for itself, but the players had better stay together (Off Road Challenge: the first at the track chooses it)
};

class WheelSteps
{
public:
	// One frame. left / right: a key, a bound button or a d-pad is held; analog: the wheel as the analog controls give
	// it (-1..1). True while the steps hold the wheel: `wheel` is then what goes to the game.
	bool update(const WheelChoice &c, bool left, bool right, float analog, float &wheel)
	{
		const int held = left == right ? 0 : left ? -1 : 1;
		if (!c.up || (m_on && c.screen != m_screen)) { m_on = false; m_dir = 0; m_last_dir = 0; }
		if (m_on && std::fabs(analog - m_analog) > kAnalogMoved) { m_on = false; m_dir = 0; m_last_dir = 0; }   // (the analog wheel was moved: it has the wheel again)
		if (!c.up) { m_prev = held; m_held = 0; return false; }
		bool press = held != 0 && held != m_prev;
		if (held != 0 && held == m_prev) { if (++m_held >= kRepeatFirst && m_dir == 0 && m_rest >= kRepeatNext) press = true; }   // (held on: the next entry, and the next)
		else m_held = 0;
		m_prev = held;
		if (m_dir == 0 && m_rest < 1000) m_rest++;
		if (press && m_dir != 0 && held != m_dir && !c.turning) { m_dir = 0; m_wheel = m_back; }
		if (press && m_dir == 0 && !(m_last_dir == held && m_last == c.chosen))
		{
			if (!m_on) { m_on = true; m_screen = c.screen; m_analog = analog; m_wheel = c.turning ? 0.0f : analog; }
			m_dir = held; m_from = c.chosen; m_back = m_wheel; m_frames = 0; m_end = 0; m_rest = 0;
		}
		if (!m_on) return false;
		if (m_dir != 0)
		{
			m_frames++;
			if (c.chosen != m_from) { m_dir = 0; if (c.turning) m_wheel = 0; }   // (the next entry is chosen: the step is made)
			else if (c.turning)
			{
				m_wheel = m_frames <= kTurnHold ? float(m_dir) * kTurn : 0.0f;
				if (m_frames > kTurnFrames) m_dir = 0;
			}
			else
			{
				m_wheel = std::clamp(m_wheel + float(m_dir) * kRate, -1.0f, 1.0f);
				// (the wheel at its end and the choice as it was: the last entry. Back to where the wheel stood)
				if (std::fabs(m_wheel) >= 1.0f && ++m_end > kEndFrames) { m_last_dir = m_dir; m_last = c.chosen; m_dir = 0; m_wheel = m_back; }
			}
		}
		wheel = m_wheel;
		return true;
	}
	bool holding() const { return m_on; }

private:
	// (per frame of about 60 a second; the wheel -1..1 is the cabinet's 0x10..0xf0)
	// The wheel's travel during a step: two of the cabinet's units a frame. The game answers some frames late (California
	// Speed's car selection: about five), and the wheel must not have left the next entry by then - the narrowest are
	// ten units wide (California Speed's tracks). Faster the further the wheel had gone, two entries were taken at once.
	static constexpr float kRate = 2.0f / 112.0f;
	static constexpr float kTurn = 0.75f;            // a carousel: the wheel this far to the side
	static constexpr int kTurnHold = 10;             // ...for this long,
	static constexpr int kTurnFrames = 150;          // ...and the turn awaited at most this long
	static constexpr int kEndFrames = 12;            // the wheel at its end this long without a change: no further entry
	static constexpr int kRepeatFirst = 24, kRepeatNext = 6;   // held: the second step after 0.4 s, then one after each rest of 0.1 s
	static constexpr float kAnalogMoved = 0.06f;
	bool m_on = false;
	int m_dir = 0, m_prev = 0, m_held = 0, m_frames = 0, m_end = 0, m_rest = 0, m_last_dir = 0;
	uint32_t m_screen = 0, m_from = 0, m_last = 0;   // (m_last_dir, m_last: the last entry that way, found by running to the wheel's end)
	float m_wheel = 0, m_back = 0, m_analog = 0;
};

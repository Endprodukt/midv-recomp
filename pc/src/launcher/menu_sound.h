// Big Picture's menu sounds (the user, 25 December 2026: "wir brauchen auch Menue-Sounds, die ein bisschen zu der Aera
// passen"). Nothing of the games' own: each is made here when first wanted, the way the sound chips of the arcade
// boards and consoles of the middle nineties made theirs - two sine operators, one bending the other's phase (FM), each
// with its own decay. Played by Windows' PlaySound from memory: one at a time, a new one cuts the last short, as a
// menu's blips do.
#pragma once

#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace menu_sound
{

// Move: the cursor goes to another line. Value: a setting is changed. Select: into a page, a button. Back: out again.
// Open: the menu slides in. Start: a game is started.
enum Kind { Move, Value, Select, Back, Open, Start, Count };

struct Bank
{
	std::vector<uint8_t> wav[Count];
	bool made = false, on = false;
	ULONGLONG last_value = 0;
};
inline Bank &bank() { static Bank b; return b; }

const int kRate = 32000;

// One note into `out` (added): from `at` seconds for `len`, the carrier gliding from f0 to f1 Hz, the modulator at
// `ratio` times that with `index` radians of bend at the start, dying away over `mod_decay` seconds; the note itself
// over `decay`.
inline void note(std::vector<float> &out, double at, double len, double f0, double f1, double ratio, double index, double mod_decay, double decay, double gain)
{
	const size_t first = size_t(at * kRate), count = size_t(len * kRate);
	if (out.size() < first + count) out.resize(first + count, 0.0f);
	double phase = 0;
	const double two_pi = 6.283185307179586;
	for (size_t i = 0; i < count; i++)
	{
		const double t = double(i) / kRate, k = len > 0 ? t / len : 0;
		const double f = f0 * std::pow(f1 / f0, k);
		phase += two_pi * f / kRate;
		const double attack = std::min(1.0, t / 0.002), release = std::min(1.0, (len - t) / 0.004);
		const double env = attack * release * std::exp(-t / decay);
		const double mod = index * std::exp(-t / mod_decay) * std::sin(phase * ratio);
		out[first + i] += float(gain * env * std::sin(phase + mod));
	}
}

inline std::vector<uint8_t> to_wav(const std::vector<float> &s)
{
	const uint32_t bytes = uint32_t(s.size() * 2);
	std::vector<uint8_t> w(44 + bytes);
	auto u32 = [&](size_t at, uint32_t v) { std::memcpy(&w[at], &v, 4); };
	auto u16 = [&](size_t at, uint16_t v) { std::memcpy(&w[at], &v, 2); };
	std::memcpy(&w[0], "RIFF", 4); u32(4, 36 + bytes); std::memcpy(&w[8], "WAVEfmt ", 8);
	u32(16, 16); u16(20, 1); u16(22, 1); u32(24, kRate); u32(28, kRate * 2); u16(32, 2); u16(34, 16);
	std::memcpy(&w[36], "data", 4); u32(40, bytes);
	for (size_t i = 0; i < s.size(); i++)
	{
		const int16_t v = int16_t(std::lround(std::clamp(s[i], -1.0f, 1.0f) * 32767.0f));
		std::memcpy(&w[44 + i * 2], &v, 2);
	}
	return w;
}

inline void make()
{
	Bank &b = bank();
	if (b.made) return;
	b.made = true;
	std::vector<float> s;
	// (quiet beside a game's sound: a third of full scale at most)
	s.clear(); note(s, 0, 0.040, 880, 880, 2.0, 1.6, 0.010, 0.012, 0.26);
	b.wav[Move] = to_wav(s);
	s.clear(); note(s, 0, 0.050, 1318.5, 1318.5, 1.0, 1.2, 0.012, 0.016, 0.24);
	b.wav[Value] = to_wav(s);
	s.clear(); note(s, 0, 0.060, 659.3, 659.3, 2.0, 2.2, 0.030, 0.040, 0.26); note(s, 0.055, 0.170, 987.8, 987.8, 2.0, 2.2, 0.050, 0.060, 0.28);
	b.wav[Select] = to_wav(s);
	s.clear(); note(s, 0, 0.060, 659.3, 659.3, 2.0, 1.8, 0.030, 0.040, 0.26); note(s, 0.055, 0.150, 440.0, 440.0, 2.0, 1.8, 0.040, 0.050, 0.28);
	b.wav[Back] = to_wav(s);
	s.clear(); note(s, 0, 0.190, 220, 1320, 0.5, 3.0, 0.120, 0.110, 0.24); note(s, 0.150, 0.160, 1320, 1320, 2.0, 1.5, 0.040, 0.050, 0.20);
	b.wav[Open] = to_wav(s);
	s.clear();
	{
		const double notes[] = {523.3, 659.3, 784.0, 1046.5};
		for (int i = 0; i < 4; i++) note(s, 0.070 * i, i == 3 ? 0.480 : 0.090, notes[i], notes[i], 2.0, 2.6, 0.090, i == 3 ? 0.200 : 0.050, 0.24);
		note(s, 0.210, 0.480, 523.3, 523.3, 1.0, 1.4, 0.120, 0.220, 0.12);
	}
	b.wav[Start] = to_wav(s);
}

// Whether they are heard at all: the settings' switch, and never from a window that is not shown (the tests').
inline void set_on(bool on)
{
	bank().on = on;
	if (on) make();
}

inline void play(Kind k)
{
	Bank &b = bank();
	if (!b.on || k < 0 || k >= Count || b.wav[k].empty()) return;
	// (a value dragged along with the mouse changes every picture: a blip every tenth of a second is enough)
	if (k == Value)
	{
		const ULONGLONG now = GetTickCount64();
		if (now - b.last_value < 90) return;
		b.last_value = now;
	}
	PlaySoundA(reinterpret_cast<LPCSTR>(b.wav[k].data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

// (before the program ends or the buffers go: nothing is playing from them any more)
inline void stop() { PlaySoundA(nullptr, nullptr, 0); }

} // namespace menu_sound

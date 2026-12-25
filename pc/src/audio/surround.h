// The cabinets' speakers on a PC's. San Francisco Rush and The Rock have four channels (the CAGE board: a front pair and
// a rear pair) and a "seat speaker" without a channel of its own: the game's speaker test plays it by sending bass to all
// four, so the amplifier board makes its signal of them. Rush 2049 has five (the Denver board; its manual: the pair above
// the monitor, the pair in the headrest, the woofer in the seat's back on a line of its own, "WOOF"). The mixer makes of a
// board's channels either stereo - every speaker of the cabinet with a level and a place between left and right - or 5.1
// as Windows has it (front left, front right, centre, LFE, back left, back right; the centre stays silent: the cabinets
// have none).
//
// With the settings as they start, stereo is sample for sample what the boards mixed themselves before there was a mixer
// (Cage::on_audio, Dcs2::on_audio): front and rear of a side at half each on the CAGE, front, headrest and woofer summed
// on the Denver board.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace surround
{
// what a channel of a board is in the cabinet
enum Role : uint8_t { FRONT_LEFT, FRONT_RIGHT, REAR_LEFT, REAR_RIGHT, SUB, ROLES };

constexpr int MAX_CHANNELS = 8;

// A board's channels in the order of its frames. A frame may carry more samples than `channels` (the Denver board's sixth
// DAC makes no sound) or fewer (it starts with two); what is beyond is not heard.
struct Layout
{
	int channels;
	Role role[MAX_CHANNELS];
	int gain;   // percent: every channel's level in the mix
};

// CAGE (MAME's sfrush: route 0 "Forward Right", 1 "Back Left", 2 "Forward Left", 3 "Back Right"). Half the level: MAME's
// cage.cpp gives each of its four DACs 0.50, and two channels of a side then cannot clip in the stereo mix.
inline constexpr Layout CAGE = {4, {FRONT_RIGHT, REAR_LEFT, FRONT_LEFT, REAR_RIGHT}, 50};
// Denver (MAME's sf2049: front left, front right, headrest left, headrest right, backrest; all at 1.0)
inline constexpr Layout DENVER = {5, {FRONT_LEFT, FRONT_RIGHT, REAR_LEFT, REAR_RIGHT, SUB}, 100};
// a board that is stereo itself, as its frames come from the machine: left, right
inline constexpr Layout STEREO = {2, {FRONT_LEFT, FRONT_RIGHT}, 100};

constexpr bool has_role(const Layout &l, Role r)
{
	for (int c = 0; c < l.channels; c++)
		if (l.role[c] == r) return true;
	return false;
}

struct Settings
{
	bool surround = false;   // false: two channels (left, right); true: six (FL, FR, FC, LFE, BL, BR)
	// Surround: the woofer on the LFE channel. The Denver board has a channel for it; the CAGE has none - its cabinet's
	// amplifier board made the seat speaker's signal of the four channels -, so there the LFE is the four's low part (below).
	// Off: the LFE stays empty (for speakers whose own bass management already sends the low part to the subwoofer), and
	// the Denver board's woofer channel plays on the two front speakers instead, placed as in stereo.
	bool lfe = true;
	// The woofer channel through the low-pass below, in both modes. The Denver board's is no bass channel: it carries the
	// whole range and is some 12 dB louder than the front pair in a race (measured on Rush 2049's sound), made for a
	// woofer in the seat's back. Mixed into two speakers as it is, it covers the other four; with this only its low part plays.
	bool sub_lowpass = false;
	int level[ROLES] = {100, 100, 100, 100, 100};       // percent, 0..200, in both modes
	// Stereo: where the speaker sits, -100 left .. +100 right. In the middle it plays on both sides at its full level,
	// and towards one side the other side fades out (a balance, not a pan: so the woofer in the middle is as loud on each
	// side as the boards' own mix had it).
	int position[ROLES] = {-100, 100, -100, 100, 0};
};

class Mixer
{
public:
	// The LFE made of a board without a woofer channel: the mean of its channels as they play, through a low-pass of the
	// fourth order (24 dB an octave). Where the cabinets' amplifier boards crossed over is not known - no schematic of
	// them was found -, so this is the upper end of what an LFE channel carries by convention; San Francisco Rush's seat
	// speaker test fits it (82 % of that sound's energy lies below 120 Hz, 95 % below 200). Settings::sub_lowpass puts a
	// board's woofer channel through the same.
	static constexpr double LFE_CROSSOVER_HZ = 120.0;

	// (on the thread that calls mix)
	void configure(const Layout &layout, const Settings &s)
	{
		m_layout = layout;
		m_out_channels = s.surround ? 6 : 2;
		m_derive_lfe = s.surround && s.lfe && !has_role(layout, SUB);
		m_lfe_gain = 0;
		m_sub_filtered = -1;
		for (int c = 0; c < MAX_CHANNELS; c++)
		{
			m_dst[c][0] = m_dst[c][1] = 0;
			m_gain[c][0] = m_gain[c][1] = 0;
			if (c >= layout.channels || layout.role[c] >= ROLES) continue;
			const Role r = layout.role[c];
			if (r == SUB && s.sub_lowpass) m_sub_filtered = c;
			const int level = std::clamp(s.level[r], 0, 200), pos = std::clamp(s.position[r], -100, 100);
			// (a speaker of its own in 5.1; the woofer without an LFE and everything in stereo: left and right by the position)
			static constexpr int speaker[ROLES] = {0, 1, 4, 5, 3};
			if (s.surround && (r != SUB || s.lfe))
			{
				m_dst[c][0] = m_dst[c][1] = uint8_t(speaker[r]);
				m_gain[c][0] = fixed(layout.gain, level, 100);
			}
			else
			{
				m_dst[c][0] = 0; m_dst[c][1] = 1;
				m_gain[c][0] = fixed(layout.gain, level, pos <= 0 ? 100 : 100 - pos);
				m_gain[c][1] = fixed(layout.gain, level, pos >= 0 ? 100 : 100 + pos);
			}
		}
		if (m_derive_lfe && layout.channels > 0)
			m_lfe_gain = layout.gain / 100.0 * std::clamp(s.level[SUB], 0, 200) / 100.0 / layout.channels;
		if (!m_derive_lfe && m_sub_filtered < 0) m_rate = 0;   // (the filters start anew the next time)
	}

	int out_channels() const { return m_out_channels; }

	// frames of `channels` samples from the board; what comes back holds `frames` frames of out_channels() samples and
	// stays until the next call
	const int16_t *mix(const int16_t *in, int channels, int frames, double rate)
	{
		const int n = std::min({channels, m_layout.channels, MAX_CHANNELS}), oc = m_out_channels;
		m_out.resize(size_t(std::max(frames, 0)) * oc);
		if ((m_derive_lfe || m_sub_filtered >= 0) && rate != m_rate)
		{
			m_rate = rate;
			m_lfe.set(rate);
			m_sub.set(rate);
		}
		int16_t *o = m_out.data();
		for (int f = 0; f < frames; f++, in += channels, o += oc)
		{
			int64_t acc[6] = {};
			for (int c = 0; c < n; c++)
			{
				const int64_t s = c == m_sub_filtered ? std::lround(m_sub.run(in[c])) : in[c];
				acc[m_dst[c][0]] += s * m_gain[c][0];
				acc[m_dst[c][1]] += s * m_gain[c][1];
			}
			// (a division, not a shift: towards zero, as the boards' own mix rounded)
			for (int k = 0; k < oc; k++) o[k] = int16_t(std::clamp<int64_t>(acc[k] / ONE, -32768, 32767));
			if (m_derive_lfe)
			{
				double x = 0;
				for (int c = 0; c < n; c++) x += in[c];
				o[3] = int16_t(std::clamp(std::lround(m_lfe.run(x * m_lfe_gain)), -32768L, 32767L));
			}
		}
		return m_out.data();
	}

private:
	static constexpr int64_t ONE = 1 << 14;
	// the three percentages as one factor (half is 8192 exactly)
	static int32_t fixed(int gain, int level, int share) { return int32_t((ONE * gain * level * share + 500000) / 1000000); }

	// a Butterworth low-pass of the fourth order at LFE_CROSSOVER_HZ as two sections (their Q: 0.5412 and 1.3066)
	struct LowPass
	{
		struct Section { double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; } s[2];
		void set(double rate)
		{
			static constexpr double q[2] = {0.54119610, 1.30656296};
			const double w = 2.0 * 3.14159265358979323846 * std::min(LFE_CROSSOVER_HZ, rate * 0.45) / std::max(rate, 1.0);
			const double cs = std::cos(w), sn = std::sin(w);
			for (int i = 0; i < 2; i++)
			{
				const double alpha = sn / (2.0 * q[i]), a0 = 1.0 + alpha;
				s[i] = Section();
				s[i].b0 = s[i].b2 = (1.0 - cs) / 2.0 / a0;
				s[i].b1 = (1.0 - cs) / a0;
				s[i].a1 = -2.0 * cs / a0;
				s[i].a2 = (1.0 - alpha) / a0;
			}
		}
		double run(double x)
		{
			for (Section &b : s)
			{
				const double y = b.b0 * x + b.z1;
				b.z1 = b.b1 * x - b.a1 * y + b.z2;
				b.z2 = b.b2 * x - b.a2 * y;
				x = y;
			}
			return x;
		}
	};

	Layout m_layout = STEREO;
	int m_out_channels = 2;
	uint8_t m_dst[MAX_CHANNELS][2] = {{0, 1}, {0, 1}};   // the two outputs a channel plays on...
	int32_t m_gain[MAX_CHANNELS][2] = {{int32_t(ONE), 0}, {0, int32_t(ONE)}};   // ...and its level there (ONE is 100 %)
	bool m_derive_lfe = false;
	int m_sub_filtered = -1;   // the woofer channel when it goes through the low-pass
	double m_lfe_gain = 0, m_rate = 0;
	LowPass m_lfe, m_sub;
	std::vector<int16_t> m_out;
};
}

// From a sound board's sample rate to the device's 48 kHz: a windowed sinc in phases, as MAME's audio_resampler_hq (a Hann
// window, the cut at half the lower rate). The straight line between two samples that was here before took 4 dB off San
// Francisco Rush's sound at 8 kHz and put mirror images of it above 11 kHz: duller than MAME (26 December 2026).
#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

class Resampler
{
public:
	static constexpr int BEFORE = 63, AFTER = 64;   // samples used before the read position's own and after it
	static constexpr int TAPS = BEFORE + 1 + AFTER;

	Resampler()
	{
		constexpr double pi = 3.14159265358979323846;
		m_coef.resize(size_t(PHASES + 1) * TAPS);
		for (int p = 0; p <= PHASES; p++)
		{
			float *c = &m_coef[size_t(p) * TAPS];
			double sum = 0;
			for (int k = 0; k < TAPS; k++)
			{
				const double x = k - BEFORE - double(p) / PHASES, w = std::cos(x * pi / (2.0 * AFTER));
				const double v = std::fabs(x) >= AFTER ? 0.0 : (x == 0 ? 1.0 : std::sin(pi * x) / (pi * x)) * w * w;
				c[k] = float(v);
				sum += v;
			}
			for (int k = 0; k < TAPS; k++) c[k] = float(c[k] / sum);
		}
	}

	// one frame of `channels` samples at the fractional position `frac` (0..1) after frame `at` of a ring of mask + 1 frames
	void frame(const float *ring, size_t mask, size_t at, double frac, int channels, float *out) const
	{
		const double ph = frac * PHASES;
		int p = int(ph);
		if (p >= PHASES) p = PHASES - 1;
		const float t = float(ph - p);
		const float *a = &m_coef[size_t(p) * TAPS], *b = a + TAPS;
		for (int c = 0; c < channels; c++) out[c] = 0;
		for (int k = 0; k < TAPS; k++)
		{
			const float g = a[k] + (b[k] - a[k]) * t;
			const float *s = ring + ((at + size_t(k) - size_t(BEFORE)) & mask) * size_t(channels);
			for (int c = 0; c < channels; c++) out[c] += s[c] * g;
		}
	}

private:
	static constexpr int PHASES = 256;
	std::vector<float> m_coef;
};

// The one effect MAME has on by default for every speaker: a high-pass at 20 Hz (audio_effects/filter.cpp, Q 0.7). It takes
// off what no speaker plays: Rush 2049's woofer channel holds a standing offset and slow swings of nearly its full level.
struct HighPass20
{
	double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
	void set(double rate)
	{
		const double K = std::tan(3.14159265358979323846 * 20.0 / rate), K2 = K * K, Q = 0.7, d = K2 * Q + K + Q;
		b0 = b2 = Q / d; b1 = -2 * Q / d; a1 = 2 * Q * (K2 - 1) / d; a2 = (K2 * Q - K + Q) / d;
		z1 = z2 = 0;
	}
	float run(float x)
	{
		const double y = b0 * x + z1;
		z1 = b1 * x - a1 * y + z2;
		z2 = b2 * x - a2 * y;
		return float(y);
	}
};

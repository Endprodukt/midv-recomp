// WASAPI shared-mode audio output for the DCS PCM stream (mono, variable source rate), stereo for the boards that have it,
// and 5.1 for the San Francisco Rush games' four and five channels (audio/surround.h makes its frames).
#pragma once

#include <cstdint>
#include <memory>

class AudioOut
{
public:
	AudioOut();
	~AudioOut();

	// opens the default render device. surround: with six channels (front left, front right, centre, LFE, back left, back
	// right) when the device's own format has six or more; else, and without it, with two - channels() and
	// surround_note() say which it became
	bool start(bool surround = false);
	void stop();
	void push(const int16_t *samples, int count, double rate);   // called from the emulation thread (mono)
	void push_stereo(const int16_t *samples, int frames, double rate);   // interleaved left, right (Cruis'n Exotica)
	// interleaved frames of `channels` samples in the stream's order: channels() of them (2 or 6) are taken, what a
	// frame has beyond is dropped and what it lacks is silent
	void push_frames(const int16_t *samples, int channels, int frames, double rate);
	int channels() const;                           // of the stream: 2, or 6 after a start that got 5.1
	// after start(true): what the device took, to show - "5.1 (the playback device has 8 channels)", or why it is stereo
	// ("stereo: the playback device has 2 channels ..."); empty when surround was not asked for
	const char *surround_note() const;
	// how many channels Windows' default playback device is set to, 0 where there is none (it starts COM on the calling
	// thread: not for a window's own)
	static int device_channels();
	void clear();
	bool lost() const;                              // the device is gone (unplugged): start() again takes the new default one
	double dry_ms() const;                          // how long the sound had nothing to play so far, for recomp.log
	void set_volume(float v);                       // 0..2 (1 = unity)
	void set_latency_ms(int ms);                    // target amount of queued audio
	float latency_ms() const;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};

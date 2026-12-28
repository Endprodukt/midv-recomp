// A microphone for the voice chat (audio/voice_chat.h): what it hears, as mono samples at 48 kHz, whatever the device's own
// format is. Windows: WASAPI in shared mode - other programs hear the same microphone at the same time -, Linux: SDL3
// (platform/linux/audio.cpp). An object belongs to one thread, which has started COM.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class AudioIn
{
public:
	AudioIn();
	~AudioIn();
	static std::vector<std::string> devices();     // the names as the system shows them (UTF-8), without the default one
	// device: a name of devices(), empty the system's default one for speech. False: error says why
	bool start(const std::string &device, std::string &error);
	void stop();
	bool running() const;
	const std::string &name() const;               // of the device that runs
	int read(int16_t *out, int most);              // what has come since; -1 the device is gone
	bool moved();                                  // started with the default device, and that is another one by now

private:
	struct Impl;
	std::unique_ptr<Impl> m;
};

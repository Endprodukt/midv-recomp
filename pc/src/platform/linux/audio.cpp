// The Linux build's sound: the shared stream src/platform/audio_wasapi.cpp writes into (win32/mmdeviceapi.h), and the
// menu's sounds (win32/mmsystem.h), both played by SDL3 (PipeWire's or PulseAudio's server, or ALSA). And the voice
// chat's microphone (platform/audio_capture.h).
#include "win32/mmdeviceapi.h"
#include "win32/mmsystem.h"
#include "../audio_capture.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <mutex>
#include <vector>

namespace {
bool audio()
{
	static const bool ok = [] {
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");   // (the server is asked for 11 ms at a time: the stream's own buffer is the 40 ms of Windows')
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
		if (SDL_InitSubSystem(SDL_INIT_AUDIO)) return true;
		std::fprintf(stderr, "no sound: %s\n", SDL_GetError());
		return false;
	}();
	return ok;
}

struct Client final : IAudioClient, IAudioRenderClient
{
	SDL_AudioStream *stream = nullptr;
	HANDLE event = nullptr;
	std::mutex m;
	std::vector<BYTE> ring, part;     // the stream's buffer; the piece being written
	size_t frame = 4, frames = 0, rd = 0, fill = 0;
	int refs = 1;

	~Client() { SDL_DestroyAudioStream(stream); }

	static void SDLCALL wanted(void *self, SDL_AudioStream *s, int more, int)
	{
		auto *c = static_cast<Client *>(self);
		{
			std::lock_guard<std::mutex> lk(c->m);
			size_t n = std::min(c->fill, (size_t(std::max(0, more)) + c->frame - 1) / c->frame);
			while (n > 0)
			{
				const size_t run = std::min(n, c->frames - c->rd);
				SDL_PutAudioStreamData(s, c->ring.data() + c->rd * c->frame, int(run * c->frame));
				c->rd = (c->rd + run) % c->frames;
				c->fill -= run;
				n -= run;
			}
		}
		if (c->event) SetEvent(c->event);
	}

	HRESULT Initialize(int, DWORD, REFERENCE_TIME buffer, REFERENCE_TIME, const WAVEFORMATEX *f, const GUID *) override
	{
		const SDL_AudioSpec spec{SDL_AUDIO_S16LE, f->nChannels, int(f->nSamplesPerSec)};
		frame = f->nBlockAlign;
		frames = size_t(buffer * LONGLONG(f->nSamplesPerSec) / 10000000);
		ring.assign(frames * frame, 0);
		stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, wanted, this);
		if (!stream) { std::fprintf(stderr, "sound: %s\n", SDL_GetError()); return E_FAIL; }
		return S_OK;
	}
	HRESULT GetBufferSize(UINT32 *n) override { *n = UINT32(frames); return S_OK; }
	HRESULT GetCurrentPadding(UINT32 *n) override { std::lock_guard<std::mutex> lk(m); *n = UINT32(fill); return S_OK; }
	HRESULT GetMixFormat(WAVEFORMATEX **out) override
	{
		SDL_AudioSpec s{};
		if (!SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &s, nullptr)) return E_FAIL;
		auto *f = static_cast<WAVEFORMATEX *>(std::calloc(1, sizeof(WAVEFORMATEX)));
		f->nChannels = WORD(s.channels); f->nSamplesPerSec = DWORD(s.freq);
		*out = f;
		return S_OK;
	}
	HRESULT SetEventHandle(HANDLE e) override { event = e; return S_OK; }
	HRESULT GetService(REFIID, void **out) override { refs++; *out = static_cast<IAudioRenderClient *>(this); return S_OK; }
	HRESULT Start() override { return SDL_ResumeAudioStreamDevice(stream) ? S_OK : E_FAIL; }
	HRESULT Stop() override { SDL_SetAudioStreamGetCallback(stream, nullptr, nullptr); SDL_PauseAudioStreamDevice(stream); return S_OK; }
	HRESULT GetBuffer(UINT32 n, BYTE **data) override { part.assign(size_t(n) * frame, 0); *data = part.data(); return S_OK; }
	HRESULT ReleaseBuffer(UINT32 n, DWORD flags) override
	{
		if (flags & AUDCLNT_BUFFERFLAGS_SILENT) std::fill(part.begin(), part.end(), BYTE(0));
		std::lock_guard<std::mutex> lk(m);
		for (size_t i = 0; i < n && fill < frames; i++, fill++) std::memcpy(&ring[((rd + fill) % frames) * frame], &part[i * frame], frame);
		return S_OK;
	}
	ULONG Release() override { if (--refs) return ULONG(refs); delete this; return 0; }
};
struct Device final : IMMDevice
{
	HRESULT Activate(REFIID, DWORD, void *, void **out) override { *out = static_cast<IAudioClient *>(new Client); return S_OK; }
	ULONG Release() override { delete this; return 0; }
};
struct Enumerator final : IMMDeviceEnumerator
{
	HRESULT GetDefaultAudioEndpoint(EDataFlow, ERole, IMMDevice **dev) override
	{
		int n = 0;
		SDL_AudioDeviceID *ids = SDL_GetAudioPlaybackDevices(&n);
		SDL_free(ids);
		if (n <= 0) return E_FAIL;
		*dev = new Device;
		return S_OK;
	}
	ULONG Release() override { delete this; return 0; }
};
}

HRESULT CoCreateInstance(REFCLSID cls, LPVOID, DWORD, REFIID, void **out)
{
	if (cls != MMDeviceEnumerator::uuid() || !audio()) return E_FAIL;
	*out = static_cast<IMMDeviceEnumerator *>(new Enumerator);
	return S_OK;
}

struct AudioIn::Impl
{
	SDL_AudioStream *stream = nullptr;
	SDL_AudioDeviceID id = 0;     // the chosen one, 0 the default (SDL goes on to the next default one by itself)
	std::string name;
	Uint64 looked = 0;
};

namespace {
// every microphone that is plugged in, until `f` says true
template <class F> void microphones(F f)
{
	int n = 0;
	SDL_AudioDeviceID *ids = audio() ? SDL_GetAudioRecordingDevices(&n) : nullptr;
	for (int i = 0; ids && i < n; i++) if (const char *name = SDL_GetAudioDeviceName(ids[i]); name && f(ids[i], std::string(name))) break;
	SDL_free(ids);
}
}

AudioIn::AudioIn() : m(new Impl) {}
AudioIn::~AudioIn() { stop(); }
bool AudioIn::running() const { return m->stream != nullptr; }
const std::string &AudioIn::name() const { return m->name; }
bool AudioIn::moved() { return false; }

std::vector<std::string> AudioIn::devices()
{
	std::vector<std::string> out;
	microphones([&](SDL_AudioDeviceID, const std::string &name) { out.push_back(name); return false; });
	return out;
}

bool AudioIn::start(const std::string &device, std::string &error)
{
	stop();
	bool any = false;
	microphones([&](SDL_AudioDeviceID id, const std::string &name) {
		any = true;
		if (!device.empty() && name == device) m->id = id;
		return m->id != 0;
	});
	if (!any) { error = "The system has no microphone."; return false; }
	if (!device.empty() && !m->id) { error = "The chosen microphone is not connected: " + device; return false; }
	const SDL_AudioSpec spec{SDL_AUDIO_S16LE, 1, 48000};
	m->stream = SDL_OpenAudioDeviceStream(m->id ? m->id : SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, nullptr, nullptr);
	if (!m->stream || !SDL_ResumeAudioStreamDevice(m->stream))
	{
		error = std::string("The microphone does not start: ") + SDL_GetError();
		stop();
		return false;
	}
	m->name = device.empty() ? "The system's default microphone" : device;
	return true;
}

void AudioIn::stop()
{
	SDL_DestroyAudioStream(m->stream);
	m->stream = nullptr;
	m->id = 0;
	m->name.clear();
}

int AudioIn::read(int16_t *out, int most)
{
	if (!m->stream) return -1;
	if (const Uint64 t = SDL_GetTicks(); t - m->looked > 1000)
	{
		// (a device that is gone only falls silent: it is looked for in the list)
		m->looked = t;
		bool there = false;
		microphones([&](SDL_AudioDeviceID id, const std::string &) { return there = !m->id || id == m->id; });
		if (!there) return -1;
	}
	const int n = SDL_GetAudioStreamData(m->stream, out, most * 2);
	return n < 0 ? -1 : n / 2;
}

BOOL PlaySoundA(LPCSTR wav, HMODULE, DWORD)
{
	static SDL_AudioStream *playing = nullptr;
	if (playing) { SDL_DestroyAudioStream(playing); playing = nullptr; }
	if (!wav) return TRUE;
	if (!audio()) return FALSE;
	uint32_t size;
	std::memcpy(&size, wav + 4, 4);   // ("RIFF", the size after it)
	SDL_AudioSpec spec{};
	Uint8 *data = nullptr;
	Uint32 len = 0;
	if (!SDL_LoadWAV_IO(SDL_IOFromConstMem(wav, size + 8), true, &spec, &data, &len)) return FALSE;
	playing = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
	if (playing) { SDL_PutAudioStreamData(playing, data, int(len)); SDL_FlushAudioStream(playing); SDL_ResumeAudioStreamDevice(playing); }
	SDL_free(data);
	return playing != nullptr;
}

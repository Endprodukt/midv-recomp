#include "audio_wasapi.h"
#include "../audio/resampler.h"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ole32.lib")

namespace {
const CLSID CLSID_MMDeviceEnumerator_ = __uuidof(MMDeviceEnumerator);
const IID IID_IMMDeviceEnumerator_ = __uuidof(IMMDeviceEnumerator);
const IID IID_IAudioClient_ = __uuidof(IAudioClient);
const IID IID_IAudioRenderClient_ = __uuidof(IAudioRenderClient);
constexpr int OUT_RATE = 48000;
constexpr int MAX_CH = 6;
constexpr size_t RING_FRAMES = 1 << 16;
}

struct AudioOut::Impl
{
	IAudioClient *client = nullptr;
	IAudioRenderClient *render = nullptr;
	HANDLE event = nullptr;
	std::thread thread;
	std::atomic<bool> running{false};
	std::atomic<bool> gone{false};     // (lost())
	UINT32 buffer_frames = 0;

	// source ring: frames of left and right (float); the V-Unit games' mono sound is put in as both. Cruis'n
	// Exotica's sound board is stereo. A 5.1 stream (the San Francisco Rush games): frames of six.
	std::mutex mtx;
	int ch = 2;                // samples a frame, in the ring and in the stream
	std::vector<float> ring = std::vector<float>(RING_FRAMES * 2);
	size_t rd = 0, wr = 0;     // frames, monotonically increasing, index modulo the ring's frames
	double src_rate = 31250.0;
	double frac = 0;           // fractional read position between frame rd and rd+1
	// After clear() (a pause) the sound waits until the wanted amount is there again. It went on at once with what one
	// frame of the game brought, near empty, and the 2 % of the rate control needed some eight seconds to fill it up: any
	// frame a little late was a gap in the sound (25 December 2026, "wenn man ins Pausemenue geht und wieder raus, stottert").
	bool filling = false;
	// ...and after a stall: with nothing to play for DRY_REFILL samples it waits likewise - one gap, where it went on near
	// empty after a stall of 400 ms and was without sound for as long again in pieces (26 December 2026)
	static constexpr int DRY_REFILL = OUT_RATE / 50;
	int dry_run = 0;
	float last[MAX_CH] = {};
	Resampler resampler;
	HighPass20 high[MAX_CH];
	std::string note;          // (surround_note)
	size_t frame_mask() const { return RING_FRAMES - 1; }
	// (before the stream runs)
	void set_channels(int n)
	{
		std::lock_guard<std::mutex> lk(mtx);
		ch = n;
		ring.assign(RING_FRAMES * size_t(n), 0.0f);
		rd = wr = 0;
		frac = 0;
		for (float &l : last) l = 0;
		for (HighPass20 &h : high) h.set(OUT_RATE);
	}
	double ratio_adj = 1.0;
	std::atomic<float> volume{1.0f};
	std::atomic<float> target_s{0.06f};
	std::atomic<float> fill_ms{0};
	std::atomic<uint64_t> dry{0};      // (samples a channel without a source)

	size_t available() const { return wr - rd; }

	void render_loop()
	{
		CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		while (running)
		{
			WaitForSingleObject(event, 100);
			if (!running) break;
			UINT32 padding = 0;
			if (const HRESULT hr = client->GetCurrentPadding(&padding); FAILED(hr)) { if (hr == AUDCLNT_E_DEVICE_INVALIDATED) { gone = true; Sleep(20); } continue; }
			UINT32 frames = buffer_frames - padding;
			if (frames == 0) continue;
			BYTE *data = nullptr;
			if (FAILED(render->GetBuffer(frames, &data))) continue;
			int16_t *out = reinterpret_cast<int16_t *>(data);
			fill(out, frames);
			render->ReleaseBuffer(frames, 0);
		}
		CoUninitialize();
	}

	void fill(int16_t *out, UINT32 frames)
	{
		std::lock_guard<std::mutex> lk(mtx);
		const double target = src_rate * double(target_s.load());   // aim for the configured amount buffered
		double have = double(available());
		fill_ms = float(have / src_rate * 1000.0);
		// gentle rate control: consume a bit faster if we are far ahead, slower if starving
		double err = (have - target) / target;
		ratio_adj = 1.0 + std::clamp(err * 0.02, -0.03, 0.03);
		double step = src_rate / OUT_RATE * ratio_adj;
		float vol = volume;
		const size_t mask = frame_mask();

		if (filling && have >= target) filling = false;
		bool wait = filling;
		const size_t n = size_t(ch);
		for (UINT32 i = 0; i < frames; i++)
		{
			if (!wait && available() > size_t(Resampler::AFTER))
			{
				resampler.frame(ring.data(), mask, rd, frac, ch, last);
				dry_run = 0;
				frac += step;
				while (frac >= 1.0 && available() > size_t(Resampler::AFTER))
				{
					frac -= 1.0;
					rd++;
				}
			}
			else
			{
				// underrun: fade to silence
				if (!wait)
				{
					dry++;
					if (++dry_run >= DRY_REFILL) { filling = wait = true; dry_run = 0; }
				}
				for (size_t c = 0; c < n; c++) last[c] *= 0.995f;
			}
			for (size_t c = 0; c < n; c++)
				out[i * n + c] = int16_t(std::lround(std::clamp(high[c].run(last[c]) * vol, -1.0f, 1.0f) * 32767.0f));
		}
	}
};

AudioOut::AudioOut() : m_impl(new Impl) {}
AudioOut::~AudioOut() { stop(); }

int AudioOut::device_channels()
{
	const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
	int n = 0;
	IMMDeviceEnumerator *en = nullptr;
	IMMDevice *dev = nullptr;
	IAudioClient *client = nullptr;
	WAVEFORMATEX *mix = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator_, nullptr, CLSCTX_ALL, IID_IMMDeviceEnumerator_, (void **)&en)))
	{
		if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)))
		{
			if (SUCCEEDED(dev->Activate(IID_IAudioClient_, CLSCTX_ALL, nullptr, (void **)&client)))
			{
				if (SUCCEEDED(client->GetMixFormat(&mix)) && mix) { n = mix->nChannels; CoTaskMemFree(mix); }
				client->Release();
			}
			dev->Release();
		}
		en->Release();
	}
	if (com) CoUninitialize();
	return n;
}

bool AudioOut::start(bool surround)
{
	Impl &d = *m_impl;
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	IMMDeviceEnumerator *en = nullptr;
	IMMDevice *dev = nullptr;
	if (FAILED(CoCreateInstance(CLSID_MMDeviceEnumerator_, nullptr, CLSCTX_ALL, IID_IMMDeviceEnumerator_, (void **)&en)))
		return false;
	HRESULT hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
	en->Release();
	if (FAILED(hr)) return false;
	hr = dev->Activate(IID_IAudioClient_, CLSCTX_ALL, nullptr, (void **)&d.client);
	if (FAILED(hr)) { dev->Release(); return false; }

	const REFERENCE_TIME buf = 400000;    // 40 ms
	const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
	if (d.ch != 2) d.set_channels(2);   // (a start after a 5.1 stream; else the ring stays as it is, as before)
	for (HighPass20 &h : d.high) h.set(OUT_RATE);
	d.note.clear();
	if (surround)
	{
		// Six channels only when the device mixes six or more itself: Windows would take a 5.1 stream on a stereo device
		// too and fold it down its own way, and the stereo mixer's levels and places would then count for nothing.
		int device_channels = 0;
		WAVEFORMATEX *mix = nullptr;
		if (SUCCEEDED(d.client->GetMixFormat(&mix)) && mix)
		{
			device_channels = mix->nChannels;
			CoTaskMemFree(mix);
		}
		char text[160];
		if (device_channels >= 6)
		{
			WAVEFORMATEXTENSIBLE x{};
			x.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
			x.Format.nChannels = 6;
			x.Format.nSamplesPerSec = OUT_RATE;
			x.Format.wBitsPerSample = 16;
			x.Format.nBlockAlign = x.Format.nChannels * x.Format.wBitsPerSample / 8;
			x.Format.nAvgBytesPerSec = x.Format.nSamplesPerSec * x.Format.nBlockAlign;
			x.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
			x.Samples.wValidBitsPerSample = 16;
			x.dwChannelMask = KSAUDIO_SPEAKER_5POINT1;   // front left, front right, centre, LFE, back left, back right
			x.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
			hr = d.client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, buf, 0, &x.Format, nullptr);
			if (SUCCEEDED(hr))
			{
				d.set_channels(6);
				std::snprintf(text, sizeof(text), "5.1 (the playback device has %d channels)", device_channels);
			}
			else
			{
				// (a client that refused a format is not asked again: a new one for the stereo stream)
				std::snprintf(text, sizeof(text), "stereo: the playback device did not take a 5.1 stream (error %08lX)", static_cast<unsigned long>(hr));
				d.client->Release();
				d.client = nullptr;
				hr = dev->Activate(IID_IAudioClient_, CLSCTX_ALL, nullptr, (void **)&d.client);
				if (FAILED(hr)) { dev->Release(); return false; }
			}
		}
		else
			std::snprintf(text, sizeof(text), "stereo: the playback device has %d channels (surround needs it set to 5.1 or more in Windows' sound settings)", device_channels);
		d.note = text;
	}
	dev->Release();

	if (d.ch == 2)
	{
		WAVEFORMATEX fmt{};
		fmt.wFormatTag = WAVE_FORMAT_PCM;
		fmt.nChannels = 2;
		fmt.nSamplesPerSec = OUT_RATE;
		fmt.wBitsPerSample = 16;
		fmt.nBlockAlign = fmt.nChannels * fmt.wBitsPerSample / 8;
		fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
		hr = d.client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, buf, 0, &fmt, nullptr);
		if (FAILED(hr)) return false;
	}
	d.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	d.client->SetEventHandle(d.event);
	d.client->GetBufferSize(&d.buffer_frames);
	if (FAILED(d.client->GetService(IID_IAudioRenderClient_, (void **)&d.render))) return false;

	// prime with silence
	BYTE *data = nullptr;
	if (SUCCEEDED(d.render->GetBuffer(d.buffer_frames, &data)))
		d.render->ReleaseBuffer(d.buffer_frames, AUDCLNT_BUFFERFLAGS_SILENT);

	d.running = true;
	d.gone = false;
	d.thread = std::thread([&d] { d.render_loop(); });
	SetThreadPriority(d.thread.native_handle(), THREAD_PRIORITY_HIGHEST);
	return SUCCEEDED(d.client->Start());
}

void AudioOut::stop()
{
	Impl &d = *m_impl;
	if (d.running)
	{
		d.running = false;
		SetEvent(d.event);
		if (d.thread.joinable()) d.thread.join();
		if (d.client) d.client->Stop();
	}
	if (d.render) { d.render->Release(); d.render = nullptr; }
	if (d.client) { d.client->Release(); d.client = nullptr; }
	if (d.event) { CloseHandle(d.event); d.event = nullptr; }
}

void AudioOut::push(const int16_t *samples, int count, double rate)
{
	Impl &d = *m_impl;
	std::lock_guard<std::mutex> lk(d.mtx);
	if (rate > 1000) d.src_rate = rate;
	const size_t mask = d.frame_mask();
	// never let the ring overrun the reader: drop oldest samples instead
	if (d.available() + size_t(count) >= mask + 1)
		d.rd = d.wr + size_t(count) - (mask + 1) + 1024;
	const size_t n = size_t(d.ch);
	for (int i = 0; i < count; i++)
	{
		const size_t p = (d.wr++ & mask) * n;
		d.ring[p] = d.ring[p + 1] = samples[i] * (1.0f / 32768.0f);
		for (size_t c = 2; c < n; c++) d.ring[p + c] = 0.0f;
	}
}

void AudioOut::push_stereo(const int16_t *samples, int frames, double rate)
{
	push_frames(samples, 2, frames, rate);
}

void AudioOut::push_frames(const int16_t *samples, int channels, int frames, double rate)
{
	Impl &d = *m_impl;
	std::lock_guard<std::mutex> lk(d.mtx);
	if (rate > 1000) d.src_rate = rate;
	const size_t mask = d.frame_mask();
	if (d.available() + size_t(frames) >= mask + 1)
		d.rd = d.wr + size_t(frames) - (mask + 1) + 1024;
	const size_t n = size_t(d.ch), given = size_t(std::clamp(channels, 0, d.ch));
	for (int i = 0; i < frames; i++, samples += channels)
	{
		const size_t p = (d.wr++ & mask) * n;
		for (size_t c = 0; c < given; c++) d.ring[p + c] = samples[c] * (1.0f / 32768.0f);
		for (size_t c = given; c < n; c++) d.ring[p + c] = 0.0f;
	}
}

bool AudioOut::lost() const { return m_impl->gone; }
int AudioOut::channels() const { return m_impl->ch; }
const char *AudioOut::surround_note() const { return m_impl->note.c_str(); }

void AudioOut::clear()
{
	Impl &d = *m_impl;
	std::lock_guard<std::mutex> lk(d.mtx);
	d.rd = d.wr;
	d.frac = 0;
	d.filling = true;
}

void AudioOut::set_volume(float v) { m_impl->volume = std::clamp(v, 0.0f, 2.0f); }
void AudioOut::set_latency_ms(int ms) { m_impl->target_s = std::clamp(ms, 20, 400) / 1000.0f; }
float AudioOut::latency_ms() const { return m_impl->fill_ms; }
double AudioOut::dry_ms() const { return double(m_impl->dry.load()) * 1000.0 / OUT_RATE; }

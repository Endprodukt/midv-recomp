#include "audio_capture.h"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <functiondiscoverykeys_devpkey.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#pragma comment(lib, "ole32.lib")

namespace {
template <class T> void drop(T *&p) { if (p) { p->Release(); p = nullptr; } }

std::string utf8(const wchar_t *w)
{
	char b[512] = {};
	return w && WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof b, nullptr, nullptr) > 0 ? std::string(b) : std::string();
}
std::string id_of(IMMDevice *d)
{
	LPWSTR w = nullptr;
	if (!d || FAILED(d->GetId(&w))) return {};
	const std::string s = utf8(w);
	CoTaskMemFree(w);
	return s;
}
std::string name_of(IMMDevice *d)
{
	IPropertyStore *store = nullptr;
	std::string s;
	if (d && SUCCEEDED(d->OpenPropertyStore(STGM_READ, &store)))
	{
		PROPVARIANT v;
		PropVariantInit(&v);
		if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) s = utf8(v.pwszVal);
		PropVariantClear(&v);
		store->Release();
	}
	return s;
}
IMMDeviceEnumerator *enumerator()
{
	IMMDeviceEnumerator *en = nullptr;
	return SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&en)) ? en : nullptr;
}
// every microphone that is plugged in, until `f` says true
template <class F> void each(F f)
{
	IMMDeviceEnumerator *en = enumerator();
	IMMDeviceCollection *all = nullptr;
	if (en && SUCCEEDED(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &all)))
	{
		UINT n = 0;
		all->GetCount(&n);
		bool done = false;
		for (UINT i = 0; i < n && !done; i++)
		{
			IMMDevice *d = nullptr;
			if (FAILED(all->Item(i, &d))) continue;
			done = f(d);
			d->Release();
		}
		all->Release();
	}
	drop(en);
}
// (Windows has two defaults: the one for calls is what a headset becomes by itself)
IMMDevice *standard()
{
	IMMDeviceEnumerator *en = enumerator();
	IMMDevice *d = nullptr;
	if (en && FAILED(en->GetDefaultAudioEndpoint(eCapture, eCommunications, &d))) d = nullptr;
	drop(en);
	return d;
}
}

struct AudioIn::Impl
{
	IAudioClient *client = nullptr;
	IAudioCaptureClient *capture = nullptr;
	std::string name, id;
	bool by_default = false;
	std::vector<int16_t> over;     // what the last read() had no room for
};

AudioIn::AudioIn() : m(new Impl) {}
AudioIn::~AudioIn() { stop(); }
bool AudioIn::running() const { return m->capture != nullptr; }
const std::string &AudioIn::name() const { return m->name; }

std::vector<std::string> AudioIn::devices()
{
	std::vector<std::string> out;
	each([&](IMMDevice *d) { std::string s = name_of(d); if (!s.empty()) out.push_back(std::move(s)); return false; });
	return out;
}

bool AudioIn::start(const std::string &device, std::string &error)
{
	stop();
	IMMDevice *dev = nullptr;
	if (device.empty()) dev = standard();
	else each([&](IMMDevice *d) { if (name_of(d) != device) return false; dev = d; d->AddRef(); return true; });
	if (!dev)
	{
		error = device.empty() ? "Windows has no microphone." : "The chosen microphone is not connected: " + device;
		return false;
	}
	m->by_default = device.empty();
	m->id = id_of(dev);
	m->name = name_of(dev);
	WAVEFORMATEX f{};
	f.wFormatTag = WAVE_FORMAT_PCM;
	f.nChannels = 1;
	f.nSamplesPerSec = 48000;
	f.wBitsPerSample = 16;
	f.nBlockAlign = 2;
	f.nAvgBytesPerSec = 96000;
	HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&m->client);
	if (SUCCEEDED(hr)) hr = m->client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000 /* 200 ms */, 0, &f, nullptr);
	if (SUCCEEDED(hr)) hr = m->client->GetService(__uuidof(IAudioCaptureClient), (void **)&m->capture);
	if (SUCCEEDED(hr)) hr = m->client->Start();
	dev->Release();
	if (SUCCEEDED(hr)) return true;
	char code[32];
	std::snprintf(code, sizeof code, " (error %08lX)", static_cast<unsigned long>(hr));
	error = hr == E_ACCESSDENIED ? "Windows does not let programs use the microphone: Settings > Privacy & security > Microphone, \"Let desktop apps access your microphone\"."
	      : hr == AUDCLNT_E_DEVICE_IN_USE ? "Another program has the microphone to itself: " + m->name
	      : "The microphone does not start: " + m->name + code;
	stop();
	return false;
}

void AudioIn::stop()
{
	if (m->client && m->capture) m->client->Stop();
	drop(m->capture);
	drop(m->client);
	m->over.clear();
	m->name.clear();
	m->id.clear();
}

int AudioIn::read(int16_t *out, int most)
{
	if (!m->capture) return -1;
	for (;;)
	{
		UINT32 n = 0;
		HRESULT hr = m->capture->GetNextPacketSize(&n);
		if (FAILED(hr)) return -1;
		if (n == 0 || m->over.size() > 48000) break;
		BYTE *data = nullptr;
		DWORD flags = 0;
		hr = m->capture->GetBuffer(&data, &n, &flags, nullptr, nullptr);
		if (FAILED(hr)) return -1;
		const int16_t *s = reinterpret_cast<const int16_t *>(data);
		if (flags & AUDCLNT_BUFFERFLAGS_SILENT) m->over.insert(m->over.end(), n, int16_t(0));
		else m->over.insert(m->over.end(), s, s + n);
		m->capture->ReleaseBuffer(n);
	}
	const int n = std::min(most, int(m->over.size()));
	std::copy(m->over.begin(), m->over.begin() + n, out);
	m->over.erase(m->over.begin(), m->over.begin() + n);
	return n;
}

bool AudioIn::moved()
{
	if (!m->by_default || !m->capture) return false;
	IMMDevice *d = standard();
	const std::string id = id_of(d);
	drop(d);
	return !id.empty() && id != m->id;
}

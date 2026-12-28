// The sound output's interfaces (src/platform/audio_wasapi.cpp) as ../audio.cpp answers them with SDL3.
#pragma once
#include "windows.h"
#include "mmreg.h"
#define __uuidof(T) (T::uuid())
using REFERENCE_TIME = LONGLONG;
#define AUDCLNT_SHAREMODE_SHARED 0
#define AUDCLNT_STREAMFLAGS_EVENTCALLBACK 0x40000
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000u
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x8000000
#define AUDCLNT_BUFFERFLAGS_SILENT 2
#define AUDCLNT_E_DEVICE_INVALIDATED HRESULT(0x88890004)   // (never answered here: SDL takes a stream on to the next default device itself)
enum EDataFlow { eRender };
enum ERole { eConsole };
struct IAudioRenderClient
{
	static GUID uuid() { return {4, 0, 0, {}}; }
	virtual HRESULT GetBuffer(UINT32 frames, BYTE **data) = 0;
	virtual HRESULT ReleaseBuffer(UINT32 frames, DWORD flags) = 0;
	virtual ULONG Release() = 0;
};
struct IAudioClient
{
	static GUID uuid() { return {3, 0, 0, {}}; }
	virtual HRESULT Initialize(int mode, DWORD flags, REFERENCE_TIME buffer, REFERENCE_TIME, const WAVEFORMATEX *f, const GUID *) = 0;
	virtual HRESULT GetBufferSize(UINT32 *frames) = 0;
	virtual HRESULT GetCurrentPadding(UINT32 *frames) = 0;
	virtual HRESULT GetMixFormat(WAVEFORMATEX **f) = 0;
	virtual HRESULT SetEventHandle(HANDLE e) = 0;
	virtual HRESULT GetService(REFIID iid, void **out) = 0;
	virtual HRESULT Start() = 0;
	virtual HRESULT Stop() = 0;
	virtual ULONG Release() = 0;
};
struct IMMDevice
{
	virtual HRESULT Activate(REFIID iid, DWORD, void *, void **out) = 0;
	virtual ULONG Release() = 0;
};
struct IMMDeviceEnumerator
{
	static GUID uuid() { return {2, 0, 0, {}}; }
	virtual HRESULT GetDefaultAudioEndpoint(EDataFlow, ERole, IMMDevice **dev) = 0;
	virtual ULONG Release() = 0;
};
struct MMDeviceEnumerator { static GUID uuid() { return {1, 0, 0, {}}; } };

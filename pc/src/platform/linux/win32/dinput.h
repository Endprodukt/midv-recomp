// The part of DirectInput 8 the wheels are read with (src/input/devices.cpp), as ../input.cpp answers it with SDL3's
// joysticks and force feedback.
#pragma once
#include "windows.h"

struct IDirectInput8A; struct IDirectInputDevice8A; struct IDirectInputEffect;
#define DIDFT_AXIS 3
#define DIDFT_ANYINSTANCE 0x00FFFF00
#define DIDOI_FFACTUATOR 1
#define DIDOI_ASPECTPOSITION 0x100
#define DIENUM_STOP 0
#define DIENUM_CONTINUE 1
#define DIPH_DEVICE 0
#define DIPH_BYOFFSET 1
#define DIPH_BYID 2
#define DI8DEVCLASS_GAMECTRL 4
#define DI8DEVTYPE_JOYSTICK 0x14
#define DI8DEVTYPE_DRIVING 0x16
#define GET_DIDEVICE_TYPE(t) ((t) & 0xff)
#define DIEDFL_ATTACHEDONLY 1
#define DISCL_EXCLUSIVE 1
#define DISCL_NONEXCLUSIVE 2
#define DISCL_BACKGROUND 8
#define DIDC_FORCEFEEDBACK 0x100
#define DIEFF_OBJECTIDS 1
#define DIEFF_OBJECTOFFSETS 2
#define DIEFF_CARTESIAN 0x10
#define DIEP_TYPESPECIFICPARAMS 0x100
#define DIEB_NOTRIGGER 0xFFFFFFFFu
#define DI_FFNOMINALMAX 10000
#define DIPROPAUTOCENTER_OFF 0
#define DIERR_INPUTLOST HRESULT(0x8007001E)
#define DIERR_NOTACQUIRED HRESULT(0x8007000C)
#define DIERR_NOTEXCLUSIVEACQUIRED HRESULT(0x80040205)

struct DIJOYSTATE2 { LONG lX, lY, lZ, lRx, lRy, lRz, rglSlider[2]; DWORD rgdwPOV[4]; BYTE rgbButtons[128]; };
#define DIJOFS_X DWORD(offsetof(DIJOYSTATE2, lX))
#define DIJOFS_Y DWORD(offsetof(DIJOYSTATE2, lY))
#define DIJOFS_Z DWORD(offsetof(DIJOYSTATE2, lZ))
#define DIJOFS_RX DWORD(offsetof(DIJOYSTATE2, lRx))
#define DIJOFS_RY DWORD(offsetof(DIJOYSTATE2, lRy))
#define DIJOFS_RZ DWORD(offsetof(DIJOYSTATE2, lRz))
#define DIJOFS_SLIDER(n) DWORD(offsetof(DIJOYSTATE2, rglSlider) + (n) * sizeof(LONG))

struct DIOBJECTDATAFORMAT { const GUID *pguid; DWORD dwOfs, dwType, dwFlags; };
struct DIDATAFORMAT { DWORD dwSize, dwObjSize, dwFlags, dwDataSize, dwNumObjs; DIOBJECTDATAFORMAT *rgodf; };
inline DIOBJECTDATAFORMAT midv_di_objects[1] = {};
inline DIDATAFORMAT c_dfDIJoystick2 = {sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), 0, sizeof(DIJOYSTATE2), 0, midv_di_objects};

struct DIPROPHEADER { DWORD dwSize, dwHeaderSize, dwObj, dwHow; };
struct DIPROPDWORD { DIPROPHEADER diph; DWORD dwData; };
struct DIPROPRANGE { DIPROPHEADER diph; LONG lMin, lMax; };
struct DIPROPGUIDANDPATH { DIPROPHEADER diph; GUID guidClass; WCHAR wszPath[260]; };
inline const GUID DIPROP_RANGE = {4}, DIPROP_DEADZONE = {5}, DIPROP_SATURATION = {6}, DIPROP_FFGAIN = {7}, DIPROP_AUTOCENTER = {9}, DIPROP_GUIDANDPATH = {12}, DIPROP_VIDPID = {24};
inline const GUID IID_IDirectInput8A = {80}, GUID_ConstantForce = {81}, GUID_Damper = {82};

struct DIDEVICEINSTANCEA { DWORD dwSize; GUID guidInstance, guidProduct; DWORD dwDevType; char tszInstanceName[260], tszProductName[260]; };
struct DIDEVICEOBJECTINSTANCEA { DWORD dwSize, dwOfs, dwType, dwFlags; };
struct DIDEVCAPS { DWORD dwSize, dwFlags, dwDevType, dwAxes, dwButtons, dwPOVs; };
using LPCDIDEVICEINSTANCEA = const DIDEVICEINSTANCEA *; using LPCDIDEVICEOBJECTINSTANCEA = const DIDEVICEOBJECTINSTANCEA *;
struct DICONSTANTFORCE { LONG lMagnitude; };
struct DICONDITION { LONG lOffset, lPositiveCoefficient, lNegativeCoefficient; DWORD dwPositiveSaturation, dwNegativeSaturation; LONG lDeadBand; };
struct DIEFFECT { DWORD dwSize, dwFlags, dwDuration, dwSamplePeriod, dwGain, dwTriggerButton, dwTriggerRepeatInterval, cAxes; DWORD *rgdwAxes; LONG *rglDirection; void *lpEnvelope; DWORD cbTypeSpecificParams; void *lpvTypeSpecificParams; DWORD dwStartDelay; };

struct IDirectInputEffect
{
	virtual HRESULT Start(DWORD, DWORD) = 0;
	virtual HRESULT Stop() = 0;
	virtual HRESULT SetParameters(const DIEFFECT *e, DWORD) = 0;
	virtual ULONG Release() = 0;
};
struct IDirectInputDevice8A
{
	virtual HRESULT SetDataFormat(const DIDATAFORMAT *) = 0;
	virtual HRESULT SetCooperativeLevel(HWND, DWORD) = 0;
	virtual HRESULT EnumObjects(BOOL (*cb)(LPCDIDEVICEOBJECTINSTANCEA, LPVOID), LPVOID ctx, DWORD) = 0;
	virtual HRESULT GetProperty(REFGUID prop, DIPROPHEADER *p) = 0;
	virtual HRESULT SetProperty(REFGUID prop, const DIPROPHEADER *p) = 0;
	virtual HRESULT GetCapabilities(DIDEVCAPS *c) = 0;
	virtual HRESULT Acquire() = 0;
	virtual HRESULT Unacquire() = 0;
	virtual HRESULT Poll() = 0;
	virtual HRESULT GetDeviceState(DWORD size, LPVOID out) = 0;
	virtual HRESULT CreateEffect(REFGUID kind, const DIEFFECT *e, IDirectInputEffect **out, void *) = 0;
	virtual ULONG Release() = 0;
};
struct IDirectInput8A
{
	virtual HRESULT EnumDevices(DWORD, BOOL (*cb)(LPCDIDEVICEINSTANCEA, LPVOID), LPVOID ctx, DWORD) = 0;
	virtual HRESULT CreateDevice(const GUID &instance, IDirectInputDevice8A **out, void *) = 0;
	virtual ULONG Release() = 0;
};
HRESULT DirectInput8Create(HINSTANCE, DWORD version, REFIID iid, void **out, void *);

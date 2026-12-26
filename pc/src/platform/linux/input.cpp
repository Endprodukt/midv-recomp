// The Linux build's wheels, pedals and plain joysticks (win32/dinput.h) through SDL3: read from the kernel's event devices,
// the force feedback through the kernel's (a wheel's driver in the kernel, or one like hid-fanatecff, has to offer it).
// The pads SDL knows as gamepads are read by src/input/sdl_pads.cpp; they are not listed here.
#include "base.h"
#include "win32/dinput.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <vector>

namespace {
constexpr DWORD kAxisId = 2;   // (an axis' id: its number from the 8th bit on, kind 2 = an absolute axis)
GUID id_of(SDL_JoystickID id) { GUID g{}; g.Data1 = id; g.Data2 = 0x4d56; return g; }

struct Effect final : IDirectInputEffect
{
	SDL_Haptic *haptic;
	SDL_HapticEffectID id = -1;
	SDL_HapticEffect e{};
	bool started = false;

	Effect(SDL_Haptic *h, bool damper, const DIEFFECT *d) : haptic(h)
	{
		if (damper) { e.type = SDL_HAPTIC_DAMPER; e.condition.direction.type = SDL_HAPTIC_STEERING_AXIS; e.condition.length = SDL_HAPTIC_INFINITY; }
		else { e.type = SDL_HAPTIC_CONSTANT; e.constant.direction.type = SDL_HAPTIC_STEERING_AXIS; e.constant.length = SDL_HAPTIC_INFINITY; }
		read(d);
		id = SDL_CreateHapticEffect(haptic, &e);
	}
	void read(const DIEFFECT *d)
	{
		if (e.type == SDL_HAPTIC_CONSTANT)
		{
			const LONG v = static_cast<const DICONSTANTFORCE *>(d->lpvTypeSpecificParams)->lMagnitude;
			e.constant.level = Sint16(std::clamp<LONG>(v, -10000, 10000) * 32767 / 10000);
		}
		else
		{
			const auto *c = static_cast<const DICONDITION *>(d->lpvTypeSpecificParams);
			for (int i = 0; i < 3; i++)
			{
				e.condition.right_coeff[i] = Sint16(c->lPositiveCoefficient * 32767 / 10000);
				e.condition.left_coeff[i] = Sint16(c->lNegativeCoefficient * 32767 / 10000);
				e.condition.right_sat[i] = Uint16(c->dwPositiveSaturation * 65535 / 10000);
				e.condition.left_sat[i] = Uint16(c->dwNegativeSaturation * 65535 / 10000);
			}
		}
	}
	HRESULT Start(DWORD, DWORD) override { started = SDL_RunHapticEffect(haptic, id, 1); return started ? S_OK : E_FAIL; }
	HRESULT Stop() override { SDL_StopHapticEffect(haptic, id); started = false; return S_OK; }
	HRESULT SetParameters(const DIEFFECT *d, DWORD) override { read(d); return SDL_UpdateHapticEffect(haptic, id, &e) ? S_OK : E_FAIL; }
	ULONG Release() override { if (id >= 0) SDL_DestroyHapticEffect(haptic, id); delete this; return 0; }
};

struct Device final : IDirectInputDevice8A
{
	SDL_Joystick *joy;
	SDL_Haptic *haptic = nullptr;
	int axes;
	LONG lo = -32768, hi = 32767;

	explicit Device(SDL_Joystick *j) : joy(j), axes(std::min(10, SDL_GetNumJoystickAxes(j)))
	{
		if (!SDL_IsJoystickHaptic(joy)) return;
		haptic = SDL_OpenHapticFromJoystick(joy);
		if (haptic && !(SDL_GetHapticFeatures(haptic) & SDL_HAPTIC_CONSTANT)) { SDL_CloseHaptic(haptic); haptic = nullptr; }
	}
	// the axes in the order the kernel has them: x y z rx ry rz and the two sliders, then the two without a name
	int axis_at(DWORD ofs) const
	{
		const DWORD js = DWORD(sizeof(DIJOYSTATE2));
		const int n = ofs < DIJOFS_SLIDER(2) ? int(ofs / sizeof(LONG)) : ofs >= js ? 8 + int((ofs - js) / sizeof(LONG)) : -1;
		return n >= 0 && n < axes ? n : -1;
	}
	HRESULT SetDataFormat(const DIDATAFORMAT *) override { return S_OK; }
	HRESULT SetCooperativeLevel(HWND, DWORD) override { return S_OK; }
	HRESULT EnumObjects(BOOL (*cb)(LPCDIDEVICEOBJECTINSTANCEA, LPVOID), LPVOID ctx, DWORD) override
	{
		for (int i = 0; i < axes; i++)
		{
			DIDEVICEOBJECTINSTANCEA o{};
			o.dwSize = sizeof o; o.dwType = kAxisId | DWORD(i) << 8; o.dwFlags = haptic && i == 0 ? DIDOI_FFACTUATOR : 0;
			if (!cb(&o, ctx)) break;
		}
		return S_OK;
	}
	HRESULT GetProperty(REFGUID prop, DIPROPHEADER *p) override
	{
		if (prop == DIPROP_RANGE)
		{
			if (axis_at(p->dwObj) < 0) return E_FAIL;
			auto *r = reinterpret_cast<DIPROPRANGE *>(p);
			r->lMin = lo; r->lMax = hi;
			return S_OK;
		}
		if (prop == DIPROP_VIDPID) { reinterpret_cast<DIPROPDWORD *>(p)->dwData = DWORD(SDL_GetJoystickVendor(joy)) | DWORD(SDL_GetJoystickProduct(joy)) << 16; return S_OK; }
		return E_FAIL;
	}
	HRESULT SetProperty(REFGUID prop, const DIPROPHEADER *p) override
	{
		if (prop == DIPROP_RANGE) { const auto *r = reinterpret_cast<const DIPROPRANGE *>(p); lo = r->lMin; hi = r->lMax; }
		if (haptic && prop == DIPROP_FFGAIN) SDL_SetHapticGain(haptic, int(reinterpret_cast<const DIPROPDWORD *>(p)->dwData / 100));
		if (haptic && prop == DIPROP_AUTOCENTER) SDL_SetHapticAutocenter(haptic, 0);
		return S_OK;
	}
	HRESULT GetCapabilities(DIDEVCAPS *c) override
	{
		c->dwAxes = DWORD(axes); c->dwButtons = DWORD(SDL_GetNumJoystickButtons(joy)); c->dwPOVs = DWORD(SDL_GetNumJoystickHats(joy));
		c->dwFlags = haptic ? DIDC_FORCEFEEDBACK : 0;
		return S_OK;
	}
	HRESULT Acquire() override { return S_OK; }
	HRESULT Unacquire() override { return S_OK; }
	HRESULT Poll() override { SDL_UpdateJoysticks(); return SDL_JoystickConnected(joy) ? S_OK : DIERR_INPUTLOST; }
	HRESULT GetDeviceState(DWORD size, LPVOID out) override
	{
		if (!SDL_JoystickConnected(joy)) return DIERR_INPUTLOST;
		std::memset(out, 0, size);
		auto *s = static_cast<DIJOYSTATE2 *>(out);
		auto value = [&](int i) { return i < axes ? LONG(lo + (LONGLONG(SDL_GetJoystickAxis(joy, i)) + 32768) * (hi - lo) / 65535) : 0; };
		LONG *named[8] = {&s->lX, &s->lY, &s->lZ, &s->lRx, &s->lRy, &s->lRz, &s->rglSlider[0], &s->rglSlider[1]};
		for (int i = 0; i < 8; i++) *named[i] = value(i);
		if (size >= sizeof(DIJOYSTATE2) + 2 * sizeof(LONG)) { LONG *x = reinterpret_cast<LONG *>(s + 1); x[0] = value(8); x[1] = value(9); }
		static const DWORD angle[16] = {0xFFFFFFFFu, 0, 9000, 4500, 18000, 0xFFFFFFFFu, 13500, 9000, 27000, 31500, 0xFFFFFFFFu, 0, 22500, 27000, 18000, 0xFFFFFFFFu};
		for (int i = 0; i < 4; i++) s->rgdwPOV[i] = i < SDL_GetNumJoystickHats(joy) ? angle[SDL_GetJoystickHat(joy, i) & 15] : 0xFFFFFFFFu;
		for (int i = 0, n = std::min(128, SDL_GetNumJoystickButtons(joy)); i < n; i++) s->rgbButtons[i] = SDL_GetJoystickButton(joy, i) ? 0x80 : 0;
		return S_OK;
	}
	HRESULT CreateEffect(REFGUID kind, const DIEFFECT *d, IDirectInputEffect **out, void *) override
	{
		if (!haptic || (kind == GUID_Damper && !(SDL_GetHapticFeatures(haptic) & SDL_HAPTIC_DAMPER))) return E_NOTIMPL;
		auto *e = new Effect(haptic, kind == GUID_Damper, d);
		if (e->id < 0) { e->Release(); return E_FAIL; }
		*out = e;
		return S_OK;
	}
	ULONG Release() override { if (haptic) SDL_CloseHaptic(haptic); SDL_CloseJoystick(joy); delete this; return 0; }
};

struct Root final : IDirectInput8A
{
	HRESULT EnumDevices(DWORD, BOOL (*cb)(LPCDIDEVICEINSTANCEA, LPVOID), LPVOID ctx, DWORD) override
	{
		SDL_UpdateJoysticks();
		int n = 0;
		SDL_JoystickID *ids = SDL_GetJoysticks(&n);
		for (int i = 0; ids && i < n; i++)
		{
			const bool wheel = SDL_GetJoystickTypeForID(ids[i]) == SDL_JOYSTICK_TYPE_WHEEL;
			if (SDL_IsGamepad(ids[i]) && !wheel) continue;
			DIDEVICEINSTANCEA d{};
			d.dwSize = sizeof d;
			d.guidInstance = id_of(ids[i]);
			d.dwDevType = wheel ? DI8DEVTYPE_DRIVING : DI8DEVTYPE_JOYSTICK;
			const char *name = SDL_GetJoystickNameForID(ids[i]);
			std::snprintf(d.tszProductName, sizeof d.tszProductName, "%s", name ? name : "Joystick");
			if (!cb(&d, ctx)) break;
		}
		SDL_free(ids);
		return S_OK;
	}
	HRESULT CreateDevice(const GUID &instance, IDirectInputDevice8A **out, void *) override
	{
		SDL_Joystick *j = SDL_OpenJoystick(instance.Data1);
		if (!j) return E_FAIL;
		*out = new Device(j);
		return S_OK;
	}
	ULONG Release() override { SDL_QuitSubSystem(SDL_INIT_HAPTIC | SDL_INIT_JOYSTICK); delete this; return 0; }
};
}

HRESULT DirectInput8Create(HINSTANCE, DWORD, REFIID, void **out, void *)
{
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
	if (!SDL_InitSubSystem(SDL_INIT_JOYSTICK)) return E_FAIL;
	SDL_InitSubSystem(SDL_INIT_HAPTIC);   // (without it the wheels are read all the same)
	*out = static_cast<IDirectInput8A *>(new Root);
	return S_OK;
}

unsigned midv_joysticks()
{
	int n = 0;
	unsigned sum = 0;
	SDL_JoystickID *ids = SDL_GetJoysticks(&n);
	for (int i = 0; ids && i < n; i++) sum = sum * 31 + ids[i];
	SDL_free(ids);
	return sum;
}

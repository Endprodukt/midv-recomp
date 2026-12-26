#include "sdl_pads.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>

// SDL3.dll is loaded at run time (no import library: the program starts without it, and SDL's MinGW build needs none
// for MSVC). Every function used is listed once here; its type comes from SDL's own header.
#define SDL_FUNCS(X)                                                                                                   \
	X(SDL_SetHint) X(SDL_InitSubSystem) X(SDL_QuitSubSystem) X(SDL_Quit) X(SDL_GetError) X(SDL_GetVersion) X(SDL_free)  \
	X(SDL_SetGamepadEventsEnabled) X(SDL_SetJoystickEventsEnabled) X(SDL_UpdateGamepads) X(SDL_GetGamepads)            \
	X(SDL_GetJoystickTypeForID) X(SDL_OpenGamepad) X(SDL_CloseGamepad) X(SDL_GamepadConnected) X(SDL_GetGamepadName)   \
	X(SDL_GetGamepadType) X(SDL_GetGamepadVendor) X(SDL_GetGamepadProduct) X(SDL_GetGamepadProperties)                 \
	X(SDL_GetBooleanProperty) X(SDL_GetGamepadAxis) X(SDL_GetGamepadButton) X(SDL_RumbleGamepad)                       \
	X(SDL_StringToGUID) X(SDL_GetGamepadMappingForGUID) X(SDL_AddGamepadMappingsFromFile)

namespace sdl_pads {
namespace {

struct Api
{
#define X(f) decltype(&::f) f = nullptr;
	SDL_FUNCS(X)
#undef X
};

struct Open
{
	SDL_Gamepad *pad = nullptr;
	Pad info;
	Uint16 lo = 0, hi = 0;          // the rumble asked for
	ULONGLONG sent = 0;             // when it was last sent (GetTickCount64)
};

std::mutex g_mtx;
HMODULE g_dll = nullptr;
Api g_api;
int g_users = 0;
std::map<SDL_JoystickID, Open> g_open;
LARGE_INTEGER g_last_update{}, g_freq{};

// SDL's maximum rumble is 0xFFFF ms; sent again well before that
constexpr ULONGLONG kRumbleResendMs = 20000;

bool load_dll(std::string &why)
{
	if (g_dll) return true;
#ifdef _WIN32
	// from the program's own folder only (not the search path: another program's SDL3.dll must not be taken)
	wchar_t path[MAX_PATH];
	DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
	if (!n || n >= MAX_PATH) { why = "program path unknown"; return false; }
	std::wstring p(path, n);
	p = p.substr(0, p.find_last_of(L"\\/") + 1) + L"SDL3.dll";
	if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) { why = "SDL3.dll not beside the program"; return false; }
	HMODULE h = LoadLibraryExW(p.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
#else
	HMODULE h = LoadLibraryA("SDL3.dll");   // (the library this program runs on: platform/linux/base.cpp)
#endif
	if (!h) { why = "SDL3.dll could not be loaded"; return false; }
	Api a;
	bool ok = true;
#define X(f)                                                                                                           \
	a.f = reinterpret_cast<decltype(a.f)>(reinterpret_cast<void *>(GetProcAddress(h, #f)));                            \
	if (!a.f) { ok = false; why = "SDL3.dll lacks " #f; }
	SDL_FUNCS(X)
#undef X
	if (!ok) { FreeLibrary(h); return false; }
	g_dll = h;
	g_api = a;
	return true;
}

std::string kind_of(SDL_Gamepad *g, const char *name)
{
	switch (g_api.SDL_GetGamepadType(g))
	{
	// (the same names the DirectInput path gave PlayStation pads before: bindings made then still find them)
	case SDL_GAMEPAD_TYPE_PS3: return "DualShock 3";
	case SDL_GAMEPAD_TYPE_PS4: return "DualShock 4";
	case SDL_GAMEPAD_TYPE_PS5: return "DualSense";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: return "Switch Pro Controller";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "Joy-Con pair";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT: return "Joy-Con (L)";
	case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: return "Joy-Con (R)";
	case SDL_GAMEPAD_TYPE_GAMECUBE: return "GameCube pad";
	default: break;
	}
	std::string s = name && *name ? name : "Gamepad";
	const size_t a = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t");
	return a == std::string::npos ? std::string("Gamepad") : s.substr(a, e - a + 1);
}

void send_rumble(Open &o)
{
	g_api.SDL_RumbleGamepad(o.pad, o.lo, o.hi, (o.lo || o.hi) ? 0xFFFFu : 0u);
	o.sent = GetTickCount64();
}

// SDL reads the pads when asked; once a millisecond is plenty (read() is called for every pad every frame)
void update_locked()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (!g_freq.QuadPart) QueryPerformanceFrequency(&g_freq);
	if (g_last_update.QuadPart && now.QuadPart - g_last_update.QuadPart < g_freq.QuadPart / 1000) return;
	g_last_update = now;
	g_api.SDL_UpdateGamepads();
	const ULONGLONG t = GetTickCount64();
	for (auto &kv : g_open)
		if ((kv.second.lo || kv.second.hi) && t - kv.second.sent > kRumbleResendMs) send_rumble(kv.second);
}

} // namespace

bool start(std::string &why)
{
	std::lock_guard<std::mutex> lk(g_mtx);
	if (g_users) { g_users++; return true; }
	if (!load_dll(why)) return false;
	auto &A = g_api;
	// SDL's own HID drivers only, and not those for Xbox pads (XInput reads them) or Logitech wheels (DirectInput, with
	// their force feedback). No other joystick API: what Windows reads well stays where it is.
	static const char *const kHints[][2] = {
		{SDL_HINT_JOYSTICK_DIRECTINPUT, "0"}, {SDL_HINT_XINPUT_ENABLED, "0"}, {SDL_HINT_JOYSTICK_RAWINPUT, "0"},
		{SDL_HINT_JOYSTICK_WGI, "0"}, {SDL_HINT_JOYSTICK_GAMEINPUT, "0"},
		{SDL_HINT_JOYSTICK_HIDAPI_XBOX, "0"}, {SDL_HINT_JOYSTICK_HIDAPI_XBOX_360, "0"}, {SDL_HINT_JOYSTICK_HIDAPI_XBOX_ONE, "0"},
		{SDL_HINT_JOYSTICK_HIDAPI_GIP, "0"}, {SDL_HINT_JOYSTICK_HIDAPI_LG4FF, "0"},
		{SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"},
		// (the programs set the system timer themselves; SDL must not touch it, nor install signal handlers)
		{SDL_HINT_TIMER_RESOLUTION, "0"}, {SDL_HINT_NO_SIGNAL_HANDLERS, "1"},
	};
	for (const auto &h : kHints) A.SDL_SetHint(h[0], h[1]);
	if (!A.SDL_InitSubSystem(SDL_INIT_GAMEPAD))
	{
		const char *e = A.SDL_GetError();
		why = std::string("SDL could not start: ") + (e ? e : "?");
		return false;
	}
	// no event queue: nothing here reads it, and it would only fill up. The pads are read by SDL_UpdateGamepads.
	A.SDL_SetGamepadEventsEnabled(false);
	A.SDL_SetJoystickEventsEnabled(false);
	// more known pads: the community's list beside the program, if the user put one there (mapping_for)
	{
		wchar_t path[MAX_PATH];
		const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
		std::wstring p(path, n < MAX_PATH ? n : 0);
		p = p.substr(0, p.find_last_of(L"\\/") + 1) + L"gamecontrollerdb.txt";
		char utf8[MAX_PATH * 3];
		if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES && WideCharToMultiByte(CP_UTF8, 0, p.c_str(), -1, utf8, sizeof(utf8), nullptr, nullptr))
			A.SDL_AddGamepadMappingsFromFile(utf8);
	}
	g_last_update.QuadPart = 0;
	g_users = 1;
	return true;
}

void stop()
{
	std::lock_guard<std::mutex> lk(g_mtx);
	if (!g_users || --g_users) return;
	for (auto &kv : g_open)
	{
		if (kv.second.lo || kv.second.hi) g_api.SDL_RumbleGamepad(kv.second.pad, 0, 0, 0);
		g_api.SDL_CloseGamepad(kv.second.pad);
	}
	g_open.clear();
	g_api.SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
#ifdef _WIN32   // (Linux: the windows and the sound are SDL's as well)
	g_api.SDL_Quit();
#endif
	// (the DLL stays loaded: SDL may have threads ending; a later start uses it again)
}

bool running()
{
	std::lock_guard<std::mutex> lk(g_mtx);
	return g_users > 0;
}

std::string version()
{
	std::lock_guard<std::mutex> lk(g_mtx);
	if (!g_users) return {};
	const int v = g_api.SDL_GetVersion();
	char s[32];
	std::snprintf(s, sizeof(s), "%d.%d.%d", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
	return s;
}

std::vector<Pad> list()
{
	std::lock_guard<std::mutex> lk(g_mtx);
	std::vector<Pad> out;
	if (!g_users) return out;
	auto &A = g_api;
	A.SDL_UpdateGamepads();
	int n = 0;
	SDL_JoystickID *ids = A.SDL_GetGamepads(&n);
	std::vector<SDL_JoystickID> now(ids ? ids : nullptr, ids ? ids + n : nullptr);
	if (ids) A.SDL_free(ids);
	// gone ones closed
	for (auto it = g_open.begin(); it != g_open.end();)
		if (std::find(now.begin(), now.end(), it->first) == now.end() || !A.SDL_GamepadConnected(it->second.pad))
		{
			A.SDL_CloseGamepad(it->second.pad);
			it = g_open.erase(it);
		}
		else
			++it;
	for (SDL_JoystickID id : now)
	{
		if (g_open.count(id)) continue;
		// (a wheel, should SDL ever offer one as a pad, stays with DirectInput)
		if (A.SDL_GetJoystickTypeForID(id) == SDL_JOYSTICK_TYPE_WHEEL) continue;
		SDL_Gamepad *g = A.SDL_OpenGamepad(id);
		if (!g) continue;
		Open o;
		o.pad = g;
		const char *nm = A.SDL_GetGamepadName(g);
		o.info.id = id;
		o.info.name = nm ? nm : "";
		o.info.kind = kind_of(g, nm);
		o.info.vendor = A.SDL_GetGamepadVendor(g);
		o.info.product = A.SDL_GetGamepadProduct(g);
		o.info.rumble = A.SDL_GetBooleanProperty(A.SDL_GetGamepadProperties(g), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
		g_open[id] = o;
	}
	for (SDL_JoystickID id : now)
		if (auto it = g_open.find(id); it != g_open.end()) out.push_back(it->second.info);
	return out;
}

bool read(uint32_t id, float axis[6], uint8_t button[11], int &pov)
{
	std::lock_guard<std::mutex> lk(g_mtx);
	if (!g_users) return false;
	auto it = g_open.find(SDL_JoystickID(id));
	if (it == g_open.end()) return false;
	update_locked();
	auto &A = g_api;
	SDL_Gamepad *g = it->second.pad;
	if (!A.SDL_GamepadConnected(g)) return false;
	auto norm = [](Sint16 v) { return float(v) / (v < 0 ? 32768.0f : 32767.0f); };
	// (SDL's y axes are already negative upwards, like a DirectInput y axis and this program's XInput reading)
	axis[0] = norm(A.SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX));
	axis[1] = norm(A.SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY));
	axis[2] = norm(A.SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX));
	axis[3] = norm(A.SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY));
	axis[4] = std::clamp(float(A.SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) / 32767.0f, 0.0f, 1.0f) * 2.0f - 1.0f;
	axis[5] = std::clamp(float(A.SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) / 32767.0f, 0.0f, 1.0f) * 2.0f - 1.0f;
	static const SDL_GamepadButton btn[11] = {
		SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
		SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START,
		SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_GUIDE};
	for (int b = 0; b < 11; b++) button[b] = A.SDL_GetGamepadButton(g, btn[b]) ? 1 : 0;
	const int dx = (A.SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ? 1 : 0) - (A.SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT) ? 1 : 0);
	const int dy = (A.SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN) ? 1 : 0) - (A.SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP) ? 1 : 0);
	static const int hat[3][3] = {{31500, 0, 4500}, {27000, -1, 9000}, {22500, 18000, 13500}};   // [dy + 1][dx + 1]
	pov = hat[dy + 1][dx + 1];
	return true;
}

std::string mapping_for(uint16_t vendor, uint16_t product, std::string &name)
{
	std::lock_guard<std::mutex> lk(g_mtx);
	if (!g_users || !vendor) return {};
	// SDL's id of a USB device as its DirectInput part names it: bus 3, vendor, product, no version
	char id[40];
	std::snprintf(id, sizeof(id), "03000000%02x%02x0000%02x%02x000000000000", vendor & 0xff, vendor >> 8, product & 0xff, product >> 8);
	char *m = g_api.SDL_GetGamepadMappingForGUID(g_api.SDL_StringToGUID(id));
	if (!m) return {};
	const std::string s = m;   // "<id>,<name>,<fields>"
	g_api.SDL_free(m);
	const size_t a = s.find(','), b = a == std::string::npos ? a : s.find(',', a + 1);
	if (b == std::string::npos) return {};
	name = s.substr(a + 1, b - a - 1);
	return s.substr(b + 1);
}

void rumble(uint32_t id, float low, float high)
{
	std::lock_guard<std::mutex> lk(g_mtx);
	if (!g_users) return;
	auto it = g_open.find(SDL_JoystickID(id));
	if (it == g_open.end() || !it->second.info.rumble) return;
	Open &o = it->second;
	const Uint16 lo = Uint16(std::clamp(low, 0.0f, 1.0f) * 65535.0f), hi = Uint16(std::clamp(high, 0.0f, 1.0f) * 65535.0f);
	if (lo == o.lo && hi == o.hi) return;
	o.lo = lo;
	o.hi = hi;
	send_rumble(o);
}

} // namespace sdl_pads

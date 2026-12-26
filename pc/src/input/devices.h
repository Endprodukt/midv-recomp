// Every attached controller: DirectInput devices (wheels, pedals, pads, shifters), XInput pads and the pads SDL3 reads
// (sdl_pads.h: Switch, PlayStation and other HID pads, as Xbox pads).
// Polled through one interface so the bindings can name "<device> | <axis>" and "<device> | <n>".
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

enum class Backend { DInput, XInput, SDL };

struct DeviceInfo
{
	std::string name;                 // unique name used in bindings: the product name, plus "[A<axes> B<buttons>]" when several
	                                  // devices share it (one wheel base can be two devices); "XInput" for every Xbox pad
	std::string base;                 // the product name alone: devices with the same base belong together
	Backend backend = Backend::DInput;
	int index = 0;                    // DirectInput list index / XInput user slot / place among the SDL pads
	bool ffb = false;                 // has a force-feedback motor (DirectInput) or rumble (XInput, SDL)
	bool wheel = false;               // DirectInput says it is a driving device (wheel): the stick steering settings leave it 1:1
	std::vector<std::string> axes;    // axis names present, e.g. x y z rx ry rz slider0 slider1 extra0 extra1 / lx ly rx ry lt rt
	int buttons = 0;
	bool hat = false;
	int siblings = 0;                 // other devices with the same product name (parts of the same hardware)
	// an Xbox pad, or a pad read as one: a PlayStation pad (DualShock 4, DualSense) over DirectInput is given the Xbox pad's
	// buttons, axes (lx ly rx ry lt rt) and the base name "XInput", so the Xbox pad's bindings and defaults are its as well
	bool xbox_layout = false;
	std::string kind;                 // "Xbox pad", "DualShock 4", "DualSense", "Switch Pro Controller" (shown in the launcher's list)
};

struct DeviceState
{
	std::vector<float> axis;          // -1..+1 against the device's reported range, same order as DeviceInfo::axes
	std::vector<uint8_t> button;      // DeviceInfo::buttons entries
	int pov = -1;                     // hundredths of a degree, -1 centred
};

// where a known pad has one of the Xbox pad's controls (SDL's list of pads, sdl_pads::mapping_for)
struct PadSrc
{
	char kind = 0;       // 'a' axis, 'b' button, 'h' hat direction, 0 the pad has none
	int index = 0;       // the axis as SDL counts them (the present ones of x y z rx ry rz slider0 slider1), the button, the hat
	int mask = 0;        // hat: 1 up, 2 right, 4 down, 8 left
	int half = 0;        // axis: +1 / -1 only that half of it
	bool invert = false;
};

class InputHub
{
public:
	InputHub();
	~InputHub();

	// owner: window used for DirectInput cooperative levels. ignore: comma separated name fragments.
	// sdl: read the pads SDL3 knows through it (ControlSettings::sdl_gamepads); without SDL3.dll as if false.
	// known_pads: a DirectInput pad that SDL's list of pads knows is laid out as an Xbox pad (ControlSettings::known_pads).
	bool init(HWND owner, const std::string &ignore, bool unused_allow_duplicates = false, bool sdl = true, bool known_pads = true);
	void shutdown();
	void refresh();                   // re-enumerate (hot-plug)
	void watch();                     // every frame: Linux re-enumerates when a pad comes or goes (XInput needs no such thing)
	// "SDL3 3.4.10", or why the pads are not read through it ("off", "SDL3.dll not beside the program", ...)
	std::string sdl_status() const;

	int count() const { return int(m_dev.size()); }
	const DeviceInfo &info(int i) const;
	bool poll(int i, DeviceState &out);

	// resolve a stored device name; XInput matches any connected pad. -1 if not attached.
	// (a name stored before devices sharing a product name were told apart matches the first of them)
	int find(const std::string &name) const;
	// the device a stored axis binding means: the named one, else the first with that product name that has the axis
	int find_axis(const std::string &name, const std::string &axis) const;
	bool same_hardware(int a, int b) const;   // same product name (two parts of one wheel base)
	static int axis_index(const DeviceInfo &d, const std::string &axis);   // -1 if absent

	// ---- force feedback (DirectInput constant force) and rumble (XInput) ---------------------------
	bool ffb_begin(int device, const std::string &steer_axis, int device_gain_pct, HWND game_window, std::string &err);
	void ffb_set(float force);        // -1..+1, call every frame
	std::string ffb_report() const;   // what the running force feedback has sent so far (for recomp.log)
	// the main thread, every frame: takes the wheel back when Windows has taken its exclusive access away, on a thread of its
	// own (true: begun)
	bool ffb_recover();
	// resistance against turning the wheel, 0..1: a damper effect that the wheel's own electronics compute from the wheel's
	// speed (smooth at any speed, unlike a force computed here from 60 position samples a second). No-op if unsupported.
	void ffb_set_damper(float amount);
	void ffb_end();
	bool ffb_active() const;
	// false while force feedback runs on a wheel (or driver, e.g. under Wine) that refused the damper effect: the
	// standstill and loose-ground resistance of the modern effects is then missing, everything else still works
	bool ffb_has_damper() const;
	int  ffb_device() const;
	void rumble_all(float left, float right);   // every XInput pad and every SDL pad with rumble, 0..1
	bool test_pulse(int device);                // short bounded test pulse; returns false if the device has no motor
	void tick();                                // advances a running test pulse

private:
	bool recover(void *device);                 // (ffb_recover's thread)
	struct Impl;
	struct Dev
	{
		DeviceInfo info;
		GUID guid{};
		void *di = nullptr;                 // IDirectInputDevice8A *
		bool present[12] = {};              // DirectInput axis slots (see di_axes)
		LONG lmin[12] = {}, lmax[12] = {};
		int slot_of_axis[12] = {};          // index into DeviceInfo::axes per slot
		DWORD ff_axis_type = 0;             // object id of the axis the motor acts on (the device's force-feedback actuator), 0 = none reported
		bool playstation = false;           // read as an Xbox pad (DeviceInfo::xbox_layout)
		bool mapped = false;                // a known pad, read as an Xbox pad by the list's layout:
		PadSrc map_axis[6], map_button[11], map_dpad[4];   // lx ly rx ry lt rt, A B X Y LB RB Back Start LS RS Home, up down left right
		uint32_t vidpid = 0;                // DirectInput: USB vendor (low word) and product (high word), 0 unknown
		uint32_t sdl_id = 0;                // Backend::SDL: SDL's instance id
	};
	std::vector<Dev> m_dev;
	std::unique_ptr<Impl> m_impl;
};

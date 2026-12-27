// Turns keyboard + every attached controller into the cabinet's inputs, following the bindings.
#pragma once

#include <string>
#include <vector>

#include "../config/settings.h"
#include "../machine/midvunit.h"
#include "devices.h"

// MAME key names <-> Windows virtual keys ("LEFT", "LCONTROL", "F2", "5", ...; KEYCODE_ prefix accepted)
int mame_key_to_vk(const std::string &name);          // 0 = NONE / unknown
std::string vk_to_mame_key(int vk);                   // "" if the key has no MAME name
std::string key_display_name(const std::string &mame);   // "Left Ctrl"
// Several bindings of one action (a key or button each, any of them works): MAME's "OR" between them, in [digital] and
// [gamepad] alike ("LEFT OR A", "XInput | 1 OR Fanatec | 5")
inline constexpr const char *kBindingOr = " OR ";
std::vector<std::string> split_bindings(const std::string &b);    // (empty parts and NONE left out)
std::string join_bindings(const std::vector<std::string> &list);  // "" for none
// whether a key (MAME name) is bound to any action: Esc quits a game only while it is not (it can be bound, 17 Dec 2026)
bool key_bound_anywhere(const ControlSettings &c, const char *mame);

// A controller stick's push (-1..1, after the deadzone) through the stick steering's sensitivity and linearity (percent,
// ControlSettings): the wheel's position in direct mode (clamp it to -1..1), the turning speed's share in relative mode.
float stick_shape(float v, int sensitivity, int linearity);
// appended to the launcher's force-feedback messages when the wheel (or its driver, e.g. under Wine/Proton on Linux)
// refused the damper effect (InputHub::ffb_has_damper)
inline constexpr const char *kNoDamperNote =
	" No damper effect on this wheel or its driver: in Modern mode the resistance while standing and on loose ground is missing.";
// What steers: nothing analog, a wheel (1:1), a bound axis of another device (a stick), an Xbox pad's left stick unbound.
enum SteerSource { kSteerNone = 0, kSteerWheel, kSteerStick, kSteerPadStick };
// The steering's answer to a raw axis value (-1..1, the direction already turned): the wheel's position, or in relative
// mode with a stick the turning speed's share; with the deadzone, range, and for a stick sensitivity and linearity.
float steer_response(float raw, int source, const ControlSettings &c);
// Direct mode with a stick: the wheel follows the stick's answer (`target`) at a limited speed - `smoothing_ms` from the
// centre to full lock, back towards the centre twice as fast (letting go straightens the car at once); 0: the wheel is
// the answer. `frames`: emulated frames since the last call.
float stick_follow(float wheel, float target, int smoothing_ms, float frames = 1.0f);
// A pedal's or trigger's answer to its travel (0..1): deadzone, full point, linearity (percent, ControlSettings).
float pedal_response(float p, int deadzone, int full, int linearity);
// relative mode: the wheel's travel per emulated frame at a shaped push of 1 (centre to full lock in about a quarter second)
constexpr float kStickTurnRate = 1.0f / 14.5f;

// role of an analog control that is being learnt
enum class AxisRole { Steer, Accel, Brake };

class Controls
{
public:
	Controls(Settings &s, InputHub &hub) : m_s(s), m_hub(hub) {}

	// one emulated frame: polls the devices once and fills the machine's inputs. menu: the game is paused under the options
	// menu, whose stick moves the cursor - the relative stick steering keeps the wheel where it is.
	void update(MachineInputs &out, bool window_focused, bool menu = false);
	// the game whose inputs update() makes; -1: the configuration's game. The launcher's Controls page sets the one it
	// shows, so that its live marks follow that game's actions.
	int game_override = -1;

	// A selection screen the game chooses with the wheel, as the machine reads it (wheel_choice()): the game program sets
	// it before update(). Keys, bound buttons and d-pads then go one entry a press (wheel_steps.h, [controls] menu_steps).
	WheelChoice choice;
	// The chat's box is open over the running game (GameMenu::notice): the keyboard writes, and a pad's d-pad and the
	// menu's accept and back work the keys on the screen; everything else - wheel, pedals, sticks, the gears - drives on.
	bool typing = false;

	// ---- live monitor for the launcher ---------------------------------------------------------
	int gear() const { return m_gear; }                       // 0 = neutral
	float steer_value() const { return m_steer_out; }        // -1..1 as sent to the game
	bool stick_steering() const { return m_steer_src == kSteerStick || m_steer_src == kSteerPadStick; }   // a stick (not a wheel) steers
	int steer_source() const { return m_steer_src; }         // SteerSource
	float steer_raw() const { return m_steer_raw; }          // the steering axis as read, -1..1 (direction turned)
	bool accel_analog() const { return m_accel_src; }        // a pedal or trigger works the accelerator
	bool brake_analog() const { return m_brake_src; }
	float accel_raw() const { return m_accel_raw; }          // its travel as read, 0..1
	float brake_raw() const { return m_brake_raw; }
	float accel_value() const { return m_accel_out; }
	float brake_value() const { return m_brake_out; }
	bool clutch_analog() const { return m_clutch_src; }      // (San Francisco Rush, The Rock)
	float clutch_raw() const { return m_clutch_raw; }
	float clutch_value() const { return m_clutch_out; }
	bool action_active(const std::string &id) const;
	// what moves the options menu, from the last update(): the hat / d-pad of every attached device and an Xbox pad's left
	// stick for the directions, the "menu_accept" and "menu_back" actions (keyboard or button, as bound)
	// (pad_accept, pad_back: not from the keyboard, which may be writing just then)
	// (menu: a pad's Start or the options menu's button; prev / next: a pad's shoulder buttons, Big Picture's tabs)
	struct MenuNav { bool up = false, down = false, left = false, right = false, accept = false, back = false, menu = false, prev = false, next = false, rooms = false, pad_accept = false, pad_back = false; };
	MenuNav menu_nav(bool sticks = true) const;   // sticks: false - the d-pad and hats only (a stick being tried out)
	const DeviceState *device_state(int i) const { return i >= 0 && i < int(m_states.size()) ? &m_states[size_t(i)] : nullptr; }

	// ---- binding capture (launcher) -------------------------------------------------------------
	// Keyboard: returns the MAME key name of the next key that goes down, "" while waiting.
	std::string poll_capture_key();
	// Buttons / hats: next button or hat direction on any device that goes down (Backspace handled by caller).
	void begin_capture();                                     // snapshot the resting state of every device
	bool poll_capture_button(std::string &binding, std::string &label);
	// Axes: the first axis that moves clearly away from where it rested. Learns the direction:
	//  steer - 'turn left' must be the direction asked for (want_negative); pedals - pressed direction,
	//  and whether the pedal rests at one end (full) or at the centre (half).
	bool poll_capture_axis(AxisRole role, bool steer_left_asked, AxisBinding &out, float &live);

	// human readable binding text
	std::string pad_label(const std::string &binding) const;
	std::string axis_label(const AxisBinding &b) const;
	bool binding_device_present(const std::string &device) const { return m_hub.find(device) >= 0; }

	// ---- force feedback / rumble ------------------------------------------------------------------
	// start (or restart) the motor on the right device; returns a status text for the UI
	std::string ffb_start(HWND game_window);
	void ffb_update(uint8_t motor_byte, const struct Telemetry *telemetry = nullptr, bool world = false);   // call every emulated frame with the wheel latch
	// after the pause menu: starts the motor again when a setting has changed that it is started with (a restart takes the
	// wheel's driver some 400 ms, and Windows may take the wheel away once more after it); the strengths are read all along
	void ffb_restart_if_changed(HWND game_window);
	void ffb_stop();
	bool ffb_detect_direction(HWND owner, bool &invert_out, std::string &msg);   // wheel must be free to move
	const std::string &ffb_status() const { return m_ffb_status; }
	int ffb_target_device() const;
	// the devices the motor is looked for on, best first: the chosen or the steering device, then the other devices of the
	// same hardware (a wheel base that is two devices: the motor can be on the part that does not steer)
	std::vector<int> ffb_candidates() const;
	~Controls();

private:
	bool button_bound(const std::string &binding) const;
	bool key_down(const std::string &mame, bool focused) const;
	bool pad_down(const std::string &bindings) const;          // any of them ("... OR ...")
	bool pad_down_one(const std::string &binding) const;

	Settings &m_s;
	InputHub &m_hub;
	std::vector<DeviceState> m_states;

	// MAME analog accumulators (port units before sensitivity)
	struct Acc { float acc = 0; bool lastdigital = false; };
	Acc m_steer_acc, m_accel_acc, m_brake_acc, m_clutch_acc;
	int m_gear = 0;
	bool m_prev_up = false, m_prev_down = false, m_prev_neutral = false;
	bool m_prev_gear[4] = {};

	float m_steer_out = 0, m_accel_out = 0, m_brake_out = 0, m_clutch_out = 0;
	float m_stick_wheel = 0;    // the wheel the relative stick steering turns
	WheelSteps m_steps;         // the wheel the keys and d-pads turn at a selection screen
	float m_steer_raw = 0, m_accel_raw = 0, m_brake_raw = 0, m_clutch_raw = 0;
	int m_steer_src = kSteerNone;
	bool m_accel_src = false, m_brake_src = false, m_clutch_src = false;
	std::vector<std::string> m_active;

	// capture
	std::vector<DeviceState> m_rest;
	std::vector<uint8_t> m_rest_valid;

	void fx_thread_start();
	void fx_thread_stop();
	struct FxState;
	FxState *m_fx = nullptr;

	std::string m_ffb_status = "off";
	std::string ffb_start_settings() const;
	std::string m_ffb_started;   // (the settings the motor was started with)
	HWND m_game_window = nullptr;
	int m_ffb_dev = -1;
};

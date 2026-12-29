#include "controls.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <atomic>
#include <mutex>
#include <thread>
#include "ffb_modern.h"

namespace {

struct KeyEntry { const char *name; int vk; const char *display; };

const std::vector<KeyEntry> &key_table()
{
	static std::vector<KeyEntry> t;
	if (!t.empty()) return t;
	static char names[64][4];
	int n = 0;
	for (char c = 'A'; c <= 'Z'; c++)
	{
		names[n][0] = c; names[n][1] = 0;
		t.push_back({names[n], c, names[n]});
		n++;
	}
	for (char c = '0'; c <= '9'; c++)
	{
		names[n][0] = c; names[n][1] = 0;
		t.push_back({names[n], c, names[n]});
		n++;
	}
	static char fnames[12][4];
	for (int i = 1; i <= 12; i++)
	{
		std::snprintf(fnames[i - 1], 4, "F%d", i);
		t.push_back({fnames[i - 1], VK_F1 + i - 1, fnames[i - 1]});
	}
	const KeyEntry extra[] = {
		{"LEFT", VK_LEFT, "Left"}, {"RIGHT", VK_RIGHT, "Right"}, {"UP", VK_UP, "Up"}, {"DOWN", VK_DOWN, "Down"},
		{"LCONTROL", VK_LCONTROL, "Left Ctrl"}, {"RCONTROL", VK_RCONTROL, "Right Ctrl"},
		{"LSHIFT", VK_LSHIFT, "Left Shift"}, {"RSHIFT", VK_RSHIFT, "Right Shift"},
		{"LALT", VK_LMENU, "Left Alt"}, {"RALT", VK_RMENU, "Right Alt"},
		{"SPACE", VK_SPACE, "Space"}, {"ENTER", VK_RETURN, "Enter"}, {"TAB", VK_TAB, "Tab"}, {"BACKSPACE", VK_BACK, "Backspace"},
		{"ESC", VK_ESCAPE, "Esc"},
		{"MINUS", VK_OEM_MINUS, "-"}, {"EQUALS", VK_OEM_PLUS, "="}, {"COMMA", VK_OEM_COMMA, ","}, {"STOP", VK_OEM_PERIOD, "."},
		{"SLASH", VK_OEM_2, "/"}, {"COLON", VK_OEM_1, ";"}, {"QUOTE", VK_OEM_7, "'"}, {"OPENBRACE", VK_OEM_4, "["},
		{"CLOSEBRACE", VK_OEM_6, "]"}, {"BACKSLASH", VK_OEM_5, "\\"}, {"TILDE", VK_OEM_3, "`"},
		{"INSERT", VK_INSERT, "Insert"}, {"DEL", VK_DELETE, "Delete"}, {"HOME", VK_HOME, "Home"}, {"END", VK_END, "End"},
		{"PGUP", VK_PRIOR, "Page Up"}, {"PGDN", VK_NEXT, "Page Down"}, {"CAPSLOCK", VK_CAPITAL, "Caps Lock"},
		{"0_PAD", VK_NUMPAD0, "Num 0"}, {"1_PAD", VK_NUMPAD1, "Num 1"}, {"2_PAD", VK_NUMPAD2, "Num 2"},
		{"3_PAD", VK_NUMPAD3, "Num 3"}, {"4_PAD", VK_NUMPAD4, "Num 4"}, {"5_PAD", VK_NUMPAD5, "Num 5"},
		{"6_PAD", VK_NUMPAD6, "Num 6"}, {"7_PAD", VK_NUMPAD7, "Num 7"}, {"8_PAD", VK_NUMPAD8, "Num 8"},
		{"9_PAD", VK_NUMPAD9, "Num 9"}, {"PLUS_PAD", VK_ADD, "Num +"}, {"MINUS_PAD", VK_SUBTRACT, "Num -"},
		{"ASTERISK", VK_MULTIPLY, "Num *"}, {"SLASH_PAD", VK_DIVIDE, "Num /"}, {"DEL_PAD", VK_DECIMAL, "Num ."},
	};
	for (const KeyEntry &e : extra) t.push_back(e);
	return t;
}

std::string upper(std::string s)
{
	for (char &c : s) c = char(std::toupper((unsigned char)c));
	return s;
}

bool iequals(const std::string &a, const std::string &b)
{
	return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower((unsigned char)x) == std::tolower((unsigned char)y); });
}

// "<device> | <what>" -> device, what
bool split_binding(const std::string &b, std::string &device, std::string &what)
{
	size_t bar = b.rfind('|');
	if (bar == std::string::npos) return false;
	auto trim = [](std::string s) {
		size_t a = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t");
		return a == std::string::npos ? std::string() : s.substr(a, e - a + 1);
	};
	device = trim(b.substr(0, bar));
	what = trim(b.substr(bar + 1));
	return !device.empty() && !what.empty();
}

int pov_dir(const std::string &w)
{
	std::string l;
	for (char c : w) l += char(std::tolower((unsigned char)c));
	if (l == "pov up") return 0;
	if (l == "pov right") return 9000;
	if (l == "pov down") return 18000;
	if (l == "pov left") return 27000;
	return -1;
}

bool pov_matches(int pov, int dir)
{
	if (pov < 0 || dir < 0) return false;
	int d = std::abs(pov - dir);
	if (d > 18000) d = 36000 - d;
	return d <= 4500;      // diagonals count for both neighbours
}

float apply_deadzone(float v, float dz)
{
	float a = std::fabs(v);
	if (a <= dz) return 0.0f;
	return (v < 0 ? -1.0f : 1.0f) * std::min(1.0f, (a - dz) / (1.0f - dz));
}

} // namespace

int mame_key_to_vk(const std::string &name)
{
	std::string n = upper(name);
	if (n.rfind("KEYCODE_", 0) == 0) n = n.substr(8);
	if (n.empty() || n == "NONE") return 0;
	for (const KeyEntry &e : key_table()) if (n == e.name) return e.vk;
	return 0;
}

std::string vk_to_mame_key(int vk)
{
	for (const KeyEntry &e : key_table()) if (e.vk == vk) return e.name;
	return "";
}

std::string key_display_name(const std::string &mame)
{
	std::string n = upper(mame);
	if (n.rfind("KEYCODE_", 0) == 0) n = n.substr(8);
	if (n.empty() || n == "NONE") return "-";
	for (const KeyEntry &e : key_table()) if (n == e.name) return e.display;
	return mame;
}

// ---- state evaluation -------------------------------------------------------------------------------

std::vector<std::string> split_bindings(const std::string &b)
{
	std::vector<std::string> out;
	size_t at = 0;
	while (at <= b.size())
	{
		size_t e = b.find(kBindingOr, at);
		if (e == std::string::npos) e = b.size();
		std::string one = b.substr(at, e - at);
		const size_t s0 = one.find_first_not_of(" \t"), s1 = one.find_last_not_of(" \t");
		one = s0 == std::string::npos ? std::string() : one.substr(s0, s1 - s0 + 1);
		if (!one.empty() && upper(one) != "NONE") out.push_back(one);
		at = e + std::strlen(kBindingOr);
	}
	return out;
}

std::string join_bindings(const std::vector<std::string> &list)
{
	std::string out;
	for (const std::string &one : list)
	{
		if (one.empty()) continue;
		if (!out.empty()) out += kBindingOr;
		out += one;
	}
	return out;
}

bool key_bound_anywhere(const ControlSettings &c, const char *mame)
{
	const int vk = mame_key_to_vk(mame);
	for (const auto &kv : c.key)
		for (const std::string &one : split_bindings(kv.second))
			if (mame_key_to_vk(one) == vk) return true;
	return false;
}

bool Controls::key_down(const std::string &mame, bool focused) const
{
	if (typing || (!focused && !m_s.controls.background_input)) return false;
	// (several keys: "LEFT OR A", any of them)
	for (const std::string &one : split_bindings(mame))
		if (const int vk = mame_key_to_vk(one); vk && (GetAsyncKeyState(vk) & 0x8000) != 0) return true;
	return false;
}

bool Controls::pad_down(const std::string &bindings) const
{
	for (const std::string &one : split_bindings(bindings))
		if (pad_down_one(one)) return true;
	return false;
}

bool Controls::pad_down_one(const std::string &binding) const
{
	std::string device, what;
	if (!split_binding(binding, device, what)) return false;
	int hat = pov_dir(what);
	const bool trig = iequals(what, "lt") || iequals(what, "rt");   // an Xbox pad's trigger, pressed when pulled a third
	int n = 0;
	if (hat < 0 && !trig) n = std::atoi(what.c_str());
	for (int i = 0; i < m_hub.count(); i++)
	{
		const DeviceInfo &di = m_hub.info(i);
		if ((!iequals(di.name, device) && !iequals(di.base, device)) || size_t(i) >= m_states.size()) continue;
		const DeviceState &st = m_states[size_t(i)];
		if (trig)
		{
			const int ai = InputHub::axis_index(di, what);
			if (ai >= 0 && size_t(ai) < st.axis.size() && st.axis[size_t(ai)] > -0.33f) return true;
		}
		else if (hat >= 0) { if (pov_matches(st.pov, hat)) return true; }
		else if (n >= 1 && n <= int(st.button.size()) && st.button[size_t(n - 1)]) return true;
	}
	return false;
}

Controls::MenuNav Controls::menu_nav(bool sticks) const
{
	MenuNav n;
	for (int i = 0; i < m_hub.count() && size_t(i) < m_states.size(); i++)
	{
		const DeviceState &st = m_states[size_t(i)];
		n.up |= pov_matches(st.pov, 0); n.right |= pov_matches(st.pov, 9000);
		n.down |= pov_matches(st.pov, 18000); n.left |= pov_matches(st.pov, 27000);
		const DeviceInfo &di = m_hub.info(i);
		if (di.xbox_layout && st.button.size() > 7 && st.button[7]) n.menu = true;   // (a pad's Start, whatever is bound to it)
		if (di.xbox_layout && st.button.size() > 5) { n.prev |= st.button[4] != 0; n.next |= st.button[5] != 0; n.rooms |= st.button[3] != 0; }   // (LB, RB; Y)
		if (!di.xbox_layout || !sticks) continue;
		const int lx = InputHub::axis_index(di, "lx"), ly = InputHub::axis_index(di, "ly");
		if (lx >= 0 && size_t(lx) < st.axis.size()) { n.left |= st.axis[size_t(lx)] < -0.6f; n.right |= st.axis[size_t(lx)] > 0.6f; }
		if (ly >= 0 && size_t(ly) < st.axis.size()) { n.up |= st.axis[size_t(ly)] < -0.6f; n.down |= st.axis[size_t(ly)] > 0.6f; }
	}
	auto pad = [&](const char *id) { const auto p = m_s.controls.pad.find(id); return p != m_s.controls.pad.end() && pad_down(p->second); };
	n.pad_accept = pad("menu_accept");
	n.pad_back = pad("menu_back");
	n.accept = action_active("menu_accept");
	n.back = action_active("menu_back");
	n.menu = n.menu || action_active("pause");
	return n;
}

bool Controls::action_active(const std::string &id) const
{
	return std::find(m_active.begin(), m_active.end(), id) != m_active.end();
}

float stick_shape(float v, int sensitivity, int linearity)
{
	const float e = 1.0f + float(100 - std::clamp(linearity, 0, 100)) / 50.0f;
	return (v < 0 ? -1.0f : 1.0f) * std::pow(std::min(1.0f, std::fabs(v)), e) * float(sensitivity) / 100.0f;
}

float steer_response(float raw, int source, const ControlSettings &c)
{
	if (source == kSteerNone) return 0.0f;
	const int dz = source == kSteerPadStick ? c.stick_deadzone : c.steer_deadzone;
	float v = std::clamp(apply_deadzone(raw, float(dz) / 100.0f) * (100.0f / float(std::max(1, c.steer_range))), -1.0f, 1.0f);
	if (source == kSteerWheel) return v;
	v = stick_shape(v, c.stick_sensitivity, c.stick_linearity);
	return c.stick_mode == 0 ? std::clamp(v, -1.0f, 1.0f) : v;
}

float stick_follow(float wheel, float target, int smoothing_ms, float frames)
{
	if (smoothing_ms <= 0) return target;
	float step = frames * (1000.0f / 57.9f) / float(smoothing_ms);
	if (wheel * target >= 0 && std::fabs(target) < std::fabs(wheel)) step *= 2.0f;
	return wheel + std::clamp(target - wheel, -step, step);
}

float pedal_response(float p, int deadzone, int full, int linearity)
{
	const float dz = float(std::clamp(deadzone, 0, 90)) / 100.0f;
	const float fu = std::max(dz + 0.05f, float(std::clamp(full, 10, 100)) / 100.0f);
	if (p <= dz) return 0.0f;
	const float t = std::clamp((p - dz) / (fu - dz), 0.0f, 1.0f);
	return std::pow(t, 1.0f + float(100 - std::clamp(linearity, 0, 100)) / 50.0f);
}

void Controls::update(MachineInputs &out, bool focused, bool menu)
{
	m_hub.watch();
	m_states.assign(size_t(m_hub.count()), DeviceState{});
	for (int i = 0; i < m_hub.count(); i++) m_hub.poll(i, m_states[size_t(i)]);

	const ControlSettings &c = m_s.controls;
	m_active.clear();
	// A selection screen chosen with the wheel (choice, from the game): every d-pad's left and right go from entry to
	// entry there (below), so what else is bound to those two directions rests meanwhile (the pad's defaults: the radio
	// and view 2).
	const bool stepping = c.menu_steps && choice.up && !menu;
	// (the chat's box: what works the keys on the screen is not the game's meanwhile)
	std::vector<std::string> menu_buttons;
	if (typing)
		for (const char *id : {"menu_accept", "menu_back"})
			if (const auto p = c.pad.find(id); p != c.pad.end()) for (const std::string &one : split_bindings(p->second)) menu_buttons.push_back(one);
	auto pad_on = [&](const std::string &bindings) {
		if (!stepping && !typing) return pad_down(bindings);
		for (const std::string &one : split_bindings(bindings))
		{
			if (typing)
			{
				std::string device, what;
				if (split_binding(one, device, what) && pov_dir(what) < 0 && std::find(menu_buttons.begin(), menu_buttons.end(), one) == menu_buttons.end() && pad_down_one(one)) return true;
				continue;
			}
			std::string device, what;
			const int dir = split_binding(one, device, what) ? pov_dir(what) : -1;
			if (dir != 9000 && dir != 27000 && pad_down_one(one)) return true;
		}
		return false;
	};
	auto active = [&](const char *id) {
		if (typing && (std::strcmp(id, "pause") == 0 || std::strcmp(id, "chat") == 0)) return false;
		auto k = c.key.find(id);
		auto p = c.pad.find(id);
		bool on = (k != c.key.end() && key_down(k->second, focused)) || (p != c.pad.end() && !p->second.empty() && pad_on(p->second));
		if (on) m_active.push_back(id);
		return on;
	};

	uint16_t in0 = 0xffff, in1 = 0x007f;
	auto hold0 = [&](bool on, uint16_t bit) { if (on) in0 &= ~bit; };
	auto hold1 = [&](bool on, uint16_t bit) { if (on) in1 &= ~bit; };
	hold0(active("coin1"), in0bit::COIN1);
	hold0(active("coin2"), in0bit::COIN2);
	hold0(active("start"), in0bit::START);
	hold0(active("service"), in0bit::SERVICE);
	hold0(active("test"), in0bit::TEST);
	hold0(active("vol_down"), in0bit::VOLDN);
	hold0(active("vol_up"), in0bit::VOLUP);
	active("pause");   // (not cabinet inputs: the frame loop asks action_active("pause"), the menu menu_nav())
	active("menu_accept");
	active("menu_back");
	active("chat");
	active("talk");
	hold1(active("radio"), in1bit::RADIO);
	hold1(active("view1"), in1bit::VIEW1);
	hold1(active("view2"), in1bit::VIEW2);
	hold1(active("view3"), in1bit::VIEW3);
	// (Cruis'n Exotica's cabinet: a keypad. Not in MachineInputs, the V-Unit's: its program asks
	// action_active() for them, src/main_zeus2_win.cpp)
	for (const char *id : {"keypad0", "keypad1", "keypad2", "keypad3", "keypad4", "keypad5", "keypad6", "keypad7",
	                       "keypad8", "keypad9", "keypad_hash", "keypad_star"})
		active(id);

	// gears: MAME's four shifter types
	//   sticky      a gear button keeps that gear until another (or Neutral) is pressed
	//   toggling    pressing the engaged gear's button again goes back to neutral
	//   sequential  two buttons step up / down through the gears (down from 1st is neutral)
	//   h-pattern   a gear is engaged only while its button is held; neutral otherwise
	{
		static ShifterMode prev_mode = ShifterMode::Sticky;
		if (prev_mode != c.shifter) { m_gear = 0; prev_mode = c.shifter; }
		bool g[4] = {active("gear1"), active("gear2"), active("gear3"), active("gear4")};
		bool neutral = active("neutral");
		bool up = active("shift_up"), down = active("shift_down");
		switch (c.shifter)
		{
		case ShifterMode::Sticky:
			for (int i = 0; i < 4; i++) if (g[i] && !m_prev_gear[i]) m_gear = i + 1;
			if (neutral && !m_prev_neutral) m_gear = 0;
			break;
		case ShifterMode::Toggling:
			for (int i = 0; i < 4; i++) if (g[i] && !m_prev_gear[i]) m_gear = (m_gear == i + 1) ? 0 : i + 1;
			break;
		case ShifterMode::Sequential:
			if (up && !m_prev_up) m_gear = std::min(4, m_gear + 1);
			if (down && !m_prev_down) m_gear = std::max(0, m_gear - 1);
			break;
		case ShifterMode::HPattern:
			m_gear = 0;
			for (int i = 0; i < 4; i++) if (g[i]) m_gear = i + 1;      // highest held; none held = neutral
			break;
		}
		for (int i = 0; i < 4; i++) m_prev_gear[i] = g[i];
		m_prev_up = up; m_prev_down = down; m_prev_neutral = neutral;
	}

	// ---- analog controls ----------------------------------------------------------------------------
	auto axis_value = [&](const AxisBinding &b, bool &ok) -> float {
		ok = false;
		if (!b.bound()) return 0.0f;
		int dev = m_hub.find_axis(b.device, b.axis);
		if (dev < 0 || size_t(dev) >= m_states.size()) return 0.0f;
		int ai = InputHub::axis_index(m_hub.info(dev), b.axis);
		if (ai < 0 || size_t(ai) >= m_states[size_t(dev)].axis.size()) return 0.0f;
		ok = true;
		return m_states[size_t(dev)].axis[size_t(ai)];
	};

	// keyboard increments with MAME's analog accumulator
	auto key_axis = [&](Acc &a, const AnalogKeys &k, float range, bool neg_key, bool pos_key, bool centres_to_zero) -> float {
		float maxacc = range * 100.0f / float(std::max(1, k.sensitivity));
		bool pressed = neg_key || pos_key;
		if (neg_key) a.acc -= float(k.key_delta);
		if (pos_key) a.acc += float(k.key_delta);
		if (pressed) a.lastdigital = true;
		a.acc = centres_to_zero ? std::clamp(a.acc, -maxacc, maxacc) : std::clamp(a.acc, 0.0f, maxacc);
		if (!pressed && a.lastdigital)
		{
			float d = float(k.center_delta);
			if (a.acc > 0) { a.acc = std::max(0.0f, a.acc - d); if (a.acc == 0) a.lastdigital = false; }
			else if (a.acc < 0) { a.acc = std::min(0.0f, a.acc + d); if (a.acc == 0) a.lastdigital = false; }
			else a.lastdigital = false;
		}
		float port = std::clamp(a.acc * float(k.sensitivity) / 100.0f, centres_to_zero ? -range : 0.0f, range);
		return port / range;     // -1..1 (or 0..1)
	};

	bool sl = active("steer_left"), sr = active("steer_right");
	float key_steer = key_axis(m_steer_acc, c.steer_keys, 112.0f, sl, sr, true);      // 0x80 +/- 0x70
	float key_accel = key_axis(m_accel_acc, c.accel_keys, 255.0f, false, active("accel"), false);
	float key_brake = key_axis(m_brake_acc, c.brake_keys, 255.0f, false, active("brake"), false);
	float key_clutch = key_axis(m_clutch_acc, c.brake_keys, 255.0f, false, active("clutch"), false);

	// steering from a device: up to two bound sources (both work), else an Xbox pad's left stick. The one turned further
	// is shown in the launcher; the wheel position furthest from the centre goes to the game.
	struct SteerIn { float raw; int src; };
	SteerIn sin[2];
	int nsin = 0;
	{
		bool ok = false;
		const float raw = axis_value(c.steer, ok);
		if (ok)
		{
			const int dev = m_hub.find_axis(c.steer.device, c.steer.axis);
			sin[nsin++] = {c.steer.inverted ? -raw : raw, dev >= 0 && m_hub.info(dev).wheel ? kSteerWheel : kSteerStick};
		}
	}
	if (nsin == 0)
	{
		// unbound (or the bound devices are not connected): an Xbox pad's left stick steers. DirectInput devices (wheels,
		// pedals, sticks) must be bound explicitly: their "x" axis is not reliably the wheel, and an unbound motor must
		// never fight the game.
		for (int i = 0; i < m_hub.count(); i++)
		{
			const DeviceInfo &di = m_hub.info(i);
			if (!di.xbox_layout) continue;
			int ai = InputHub::axis_index(di, "lx");
			if (ai < 0 || size_t(ai) >= m_states[size_t(i)].axis.size()) continue;
			const float v = m_states[size_t(i)].axis[size_t(ai)];
			if (nsin == 0) sin[nsin++] = {v, kSteerPadStick};
			else if (std::fabs(v) > std::fabs(sin[0].raw)) sin[0].raw = v;
		}
	}
	m_steer_src = kSteerNone;
	m_steer_raw = 0;
	float steer = 0, stick = 0;   // (stick: the direct sticks' answer, which the wheel follows)
	bool rel_stick = false;
	float rel_speed = 0;
	for (int k = 0; k < nsin; k++)
	{
		if (m_steer_src == kSteerNone || std::fabs(sin[k].raw) > std::fabs(m_steer_raw)) { m_steer_src = sin[k].src; m_steer_raw = sin[k].raw; }
		const float r = steer_response(sin[k].raw, sin[k].src, c);
		if (sin[k].src != kSteerWheel && c.stick_mode == 1)
		{
			rel_stick = true;
			if (std::fabs(r) > std::fabs(rel_speed)) rel_speed = r;
		}
		else if (sin[k].src != kSteerWheel) { if (std::fabs(r) > std::fabs(stick)) stick = r; }
		else if (std::fabs(r) > std::fabs(steer)) steer = r;
	}
	if (rel_stick)
	{
		// relative: the stick turns the wheel; let go, it stays (or returns at stick_return)
		if (!menu)
		{
			if (rel_speed != 0) m_stick_wheel += rel_speed * kStickTurnRate;
			else
			{
				const float back = float(c.stick_return) / 100.0f * kStickTurnRate;
				m_stick_wheel = m_stick_wheel > 0 ? std::max(0.0f, m_stick_wheel - back) : std::min(0.0f, m_stick_wheel + back);
			}
			m_stick_wheel = std::clamp(m_stick_wheel, -1.0f, 1.0f);
		}
		if (std::fabs(m_stick_wheel) > std::fabs(steer)) steer = m_stick_wheel;
	}
	else
	{
		// direct: the wheel follows the stick (stick_smoothing); under the menu, whose cursor the stick moves, it rests
		m_stick_wheel = menu ? m_stick_wheel : stick_follow(m_stick_wheel, stick, c.stick_smoothing);
		if (std::fabs(m_stick_wheel) > std::fabs(steer)) steer = m_stick_wheel;
	}
	if (stepping)
	{
		// one entry a press: the steering keys, buttons bound to steering and every d-pad. The keys do not turn the wheel
		// here; the analog wheel is as it was, and has the wheel again as soon as it is moved (wheel_steps.h).
		const MenuNav pads = menu_nav(false);
		m_steer_acc = Acc{};
		float held = 0;
		if (m_steps.update(choice, sl || pads.left, sr || pads.right, steer, held)) steer = held;
	}
	else
	{
		m_steps.update(WheelChoice{}, false, false, steer, steer);
		if (std::fabs(key_steer) > std::fabs(steer)) steer = key_steer;
	}

	// pedals: the travel (0..1) of the bound axes (the further pressed), else an Xbox pad's trigger, then its answer
	auto pedal_raw = [&](const AxisBinding &b, const char *trigger, bool &have) -> float {
		float p = 0;
		bool bound = false;
		float v = axis_value(b, bound);
		if (bound)
		{
			have = true;
			if (b.inverted) v = -v;
			p = b.half ? std::max(0.0f, v) : (v + 1.0f) * 0.5f;
		}
		if (have) return p;
		for (int i = 0; i < m_hub.count(); i++)
		{
			const DeviceInfo &di = m_hub.info(i);
			if (!di.xbox_layout) continue;
			int t = InputHub::axis_index(di, trigger);
			if (t >= 0 && size_t(t) < m_states[size_t(i)].axis.size()) { p = std::max(p, (m_states[size_t(i)].axis[size_t(t)] + 1.0f) * 0.5f); have = true; }
		}
		return p;
	};
	bool ha = false, hb = false, hc = false;
	m_accel_raw = pedal_raw(c.accel, "rt", ha);
	m_brake_raw = pedal_raw(c.brake, "lt", hb);
	m_accel_src = ha;
	m_brake_src = hb;
	m_clutch_raw = c.clutch.bound() ? pedal_raw(c.clutch, "", hc) : 0.0f;   // (no trigger of its own: bound, or the key and button)
	m_clutch_src = hc;
	float accel = pedal_response(m_accel_raw, c.accel_deadzone, c.accel_full, c.accel_linearity);
	float brake = pedal_response(m_brake_raw, c.brake_deadzone, c.brake_full, c.brake_linearity);
	accel = std::max(accel, key_accel);
	brake = std::max(brake, key_brake);

	m_steer_out = std::clamp(steer, -1.0f, 1.0f);
	m_accel_out = std::clamp(accel, 0.0f, 1.0f);
	m_brake_out = std::clamp(brake, 0.0f, 1.0f);
	m_clutch_out = std::clamp(std::max(pedal_response(m_clutch_raw, c.clutch_deadzone, c.clutch_full, c.clutch_linearity), key_clutch), 0.0f, 1.0f);

	out.in0 = in0;
	out.in1 = in1;
	out.dsw = m_s.dsw;
	out.gear = m_gear;
	out.wheel = uint8_t(std::clamp(int(std::lround(0x80 + m_steer_out * 0x70)), 0x10, 0xf0));
	out.accel = uint8_t(std::lround(m_accel_out * 255.0f));
	out.brake = uint8_t(std::lround(m_brake_out * 255.0f));
	out.clutch = uint8_t(std::lround(m_clutch_out * 255.0f));
	out.reverse = active("reverse");
	out.abort = active("abort");
	out.boost = active("boost");
}

// ---- binding capture ---------------------------------------------------------------------------------------

std::string Controls::poll_capture_key()
{
	static bool prev[256] = {};
	std::string found;
	for (const KeyEntry &e : key_table())
	{
		bool down = (GetAsyncKeyState(e.vk) & 0x8000) != 0;
		// (every key, Esc, Enter and Backspace too: the capture ends by itself when nothing is pressed - the launcher)
		if (down && !prev[e.vk & 255] && found.empty()) found = e.name;
		prev[e.vk & 255] = down;
	}
	return found;
}

void Controls::begin_capture()
{
	m_rest.assign(size_t(m_hub.count()), DeviceState{});
	m_rest_valid.assign(size_t(m_hub.count()), 0);
	for (int i = 0; i < m_hub.count(); i++) m_rest_valid[size_t(i)] = m_hub.poll(i, m_rest[size_t(i)]) ? 1 : 0;
}

bool Controls::poll_capture_button(std::string &binding, std::string &label)
{
	for (int i = 0; i < m_hub.count(); i++)
	{
		DeviceState st;
		if (!m_hub.poll(i, st)) continue;
		const DeviceInfo &di = m_hub.info(i);
		const DeviceState *rest = (size_t(i) < m_rest.size() && m_rest_valid[size_t(i)]) ? &m_rest[size_t(i)] : nullptr;
		// the next button that goes down, whatever is already held (a shifter's neutral may itself be a held button)
		for (size_t b = 0; b < st.button.size(); b++)
			if (st.button[b] && !(rest && b < rest->button.size() && rest->button[b]))
			{
				binding = di.name + " | " + std::to_string(b + 1);
				label = di.name + " button " + std::to_string(b + 1);
				return true;
			}
		// an Xbox pad's trigger pulled more than halfway
		if (di.xbox_layout)
			for (const char *t : {"lt", "rt"})
			{
				const int ai = InputHub::axis_index(di, t);
				if (ai < 0 || size_t(ai) >= st.axis.size() || st.axis[size_t(ai)] < 0.0f) continue;
				if (rest && size_t(ai) < rest->axis.size() && rest->axis[size_t(ai)] >= 0.0f) continue;
				binding = di.name + " | " + t;
				label = di.name + (t[0] == 'l' ? " left trigger" : " right trigger");
				return true;
			}
		if (st.pov >= 0 && !(rest && rest->pov >= 0))
		{
			const char *dir = st.pov < 4500 || st.pov >= 31500 ? "up" : st.pov < 13500 ? "right" : st.pov < 22500 ? "down" : "left";
			binding = di.name + " | pov " + dir;
			label = di.name + " hat " + dir;
			return true;
		}
	}
	return false;
}

bool Controls::poll_capture_axis(AxisRole role, bool steer_left_asked, AxisBinding &out, float &live)
{
	live = 0;
	int best_dev = -1, best_axis = -1;
	float best_delta = 0.45f;       // must move clearly away from rest
	for (int i = 0; i < m_hub.count(); i++)
	{
		DeviceState st;
		if (!m_hub.poll(i, st) || size_t(i) >= m_rest.size() || !m_rest_valid[size_t(i)]) continue;
		const DeviceState &rest = m_rest[size_t(i)];
		for (size_t a = 0; a < st.axis.size() && a < rest.axis.size(); a++)
		{
			float d = st.axis[a] - rest.axis[a];
			if (std::fabs(d) > best_delta) { best_delta = std::fabs(d); best_dev = i; best_axis = int(a); }
		}
	}
	if (best_dev < 0) return false;

	DeviceState st;
	m_hub.poll(best_dev, st);
	const DeviceState &rest = m_rest[size_t(best_dev)];
	float r = rest.axis[size_t(best_axis)], v = st.axis[size_t(best_axis)];
	live = v;
	out = AxisBinding{};
	out.device = m_hub.info(best_dev).name;
	out.axis = m_hub.info(best_dev).axes[size_t(best_axis)];
	float moved = v - r;
	if (role == AxisRole::Steer)
	{
		// the player turned the wheel the way that was asked for; a positive reading for "left" means inverted
		out.inverted = steer_left_asked ? (moved > 0) : (moved < 0);
	}
	else
	{
		// pressed direction = the direction it moved; a pedal resting near the centre shares its axis (half)
		out.inverted = moved < 0;
		out.half = std::fabs(r) < 0.3f;
	}
	return true;
}

std::string Controls::pad_label(const std::string &binding) const
{
	if (binding.empty()) return "-";
	std::string dev, what;
	if (!split_binding(binding, dev, what)) return binding;
	int hat = pov_dir(what);
	if (iequals(what, "lt")) return dev + "  LT / L2 (left trigger)";
	if (iequals(what, "rt")) return dev + "  RT / R2 (right trigger)";
	std::string w = hat >= 0 ? "Hat " + what.substr(4) : "Button " + what;
	// an Xbox pad's buttons by their names as well
	// (and a PlayStation pad's, which is read as one)
	static const char *const xbox[] = {"A / cross", "B / circle", "X / square", "Y / triangle", "LB / L1", "RB / R1", "Back / share",
	                                   "Start / options", "left stick", "right stick", "Home / PS"};
	const int n = hat >= 0 ? 0 : std::atoi(what.c_str());
	const int d = m_hub.find(dev);
	if ((iequals(dev, "XInput") || (d >= 0 && m_hub.info(d).xbox_layout)) && n >= 1 && n <= 11) w += std::string(" (") + xbox[n - 1] + ")";
	return dev + "  " + w;
}

std::string Controls::axis_label(const AxisBinding &b) const
{
	if (!b.bound()) return "auto (every device's default)";
	return b.device + "  " + b.axis + (b.inverted ? "  inverted" : "") + (b.half ? "  half axis" : "");
}

// ---- force feedback --------------------------------------------------------------------------------------------

std::vector<int> Controls::ffb_candidates() const
{
	const FfbSettings &f = m_s.ffb;
	// the device chosen explicitly, else the one the steering axis is bound to, else (nothing bound: every device's default
	// axes steer) the first that reports a motor
	int first = -1;
	if (!f.device.empty()) first = m_hub.find(f.device);
	if (first < 0 && m_s.controls.steer.bound()) first = m_hub.find_axis(m_s.controls.steer.device, m_s.controls.steer.axis);
	if (first < 0 && !m_s.controls.steer.bound())
		for (int i = 0; i < m_hub.count() && first < 0; i++)
			if (m_hub.info(i).backend == Backend::DInput && m_hub.info(i).ffb) first = i;
	std::vector<int> out;
	if (first < 0 || m_hub.info(first).backend != Backend::DInput) return out;
	// among that device and the others of the same hardware: those that report a motor first, then the rest (a device that
	// does not report one is still asked: creating the effect is the real test)
	for (int pass = 0; pass < 2; pass++)
		for (int k = -1; k < m_hub.count(); k++)
		{
			const int i = k < 0 ? first : k;
			if (k >= 0 && (i == first || !m_hub.same_hardware(first, i))) continue;
			if (m_hub.info(i).ffb == (pass == 0)) out.push_back(i);
		}
	return out;
}

int Controls::ffb_target_device() const
{
	for (int i : ffb_candidates())
		if (m_hub.info(i).ffb) return i;
	return -1;
}

std::string Controls::ffb_start(HWND game_window)
{
	m_game_window = game_window;
	m_hub.ffb_end();
	m_ffb_dev = -1;
	m_ffb_started = ffb_start_settings();
	if (!m_s.ffb.enabled) return m_ffb_status = "disabled";
	const std::vector<int> cand = ffb_candidates();
	if (cand.empty()) return m_ffb_status = m_s.controls.steer.bound() ? "steering device not attached" : "no wheel with a motor found";
	const int steer_dev = m_s.controls.steer.bound() ? m_hub.find_axis(m_s.controls.steer.device, m_s.controls.steer.axis) : -1;
	std::string err, tried;
	for (int dev : cand)
	{
		const std::string axis = dev == steer_dev ? m_s.controls.steer.axis : "";
		if (!m_hub.ffb_begin(dev, axis, m_s.ffb.device_gain, game_window, err))
		{
			tried += (tried.empty() ? "" : "; ") + m_hub.info(dev).name + ": " + err;
			continue;
		}
		m_ffb_dev = dev;
		if (m_s.ffb.mode == FfbMode::Modern) fx_thread_start();
		// (only the modern effects use the damper: without it their standstill and loose-ground resistance is missing)
		const bool modern = m_s.ffb.mode == FfbMode::Modern;
		return m_ffb_status = "active on " + m_hub.info(dev).name +
		                      (modern ? (m_hub.ffb_has_damper() ? " (modern effects)" : " (modern effects, no damper: standstill resistance unavailable)") : "");
	}
	return m_ffb_status = "no motor found (" + tried + ")";
}

// ---- modern effects: synthesised at ~250 Hz on their own thread, fed once per emulated frame --------------------
struct Controls::FxState
{
	std::mutex mtx;
	FfbModern synth;
	std::thread th;
	std::atomic<bool> run{false};
	float invert = 1.0f;
	float vibration = 0;
};

void Controls::fx_thread_start()
{
	fx_thread_stop();
	if (!m_fx) m_fx = new FxState();
	m_fx->run = true;
	m_fx->invert = m_s.ffb.invert ? 1.0f : -1.0f;   // (the game's force is negated by default; "invert" takes that back)
	m_fx->th = std::thread([this] {
		LARGE_INTEGER f, t0, t1;
		QueryPerformanceFrequency(&f);
		QueryPerformanceCounter(&t0);
		while (m_fx->run)
		{
			QueryPerformanceCounter(&t1);
			double dt = std::min(0.05, double(t1.QuadPart - t0.QuadPart) / double(f.QuadPart));
			t0 = t1;
			float out, damp;
			{
				std::lock_guard<std::mutex> lk(m_fx->mtx);
				out = m_fx->synth.step(dt);
				damp = m_fx->synth.damper();
				m_fx->vibration = m_fx->synth.vibration();
			}
			if (m_s.ffb.enabled && m_hub.ffb_active()) m_hub.ffb_set_damper(damp * std::min(1.0f, float(m_s.ffb.game_strength()) / 100.0f));
			if (m_s.ffb.enabled && m_hub.ffb_active()) m_hub.ffb_set(std::clamp(out * m_fx->invert * float(m_s.ffb.game_strength()) / 100.0f, -1.0f, 1.0f));
			Sleep(4);
		}
	});
}

void Controls::fx_thread_stop()
{
	if (!m_fx) return;
	m_fx->run = false;
	if (m_fx->th.joinable()) m_fx->th.join();
}

Controls::~Controls()
{
	fx_thread_stop();
	delete m_fx;
}

void Controls::ffb_update(uint8_t motor, const Telemetry *telemetry, bool world)
{
	// WHLCTLZ byte: signed force, the game limits it to +/-126
	float f = float(int8_t(motor)) / 126.0f;
	m_hub.ffb_recover();
	const bool modern = m_s.ffb.mode == FfbMode::Modern && m_fx && m_fx->run;
	float extra = 0;
	if (modern)
	{
		const FfbSettings &c = m_s.ffb;
		FfbModernConfig cfg;
		auto p = [](int v) { return float(v) / 100.0f; };
		cfg.aligning = p(c.fx_aligning); cfg.centering = p(c.fx_centering); cfg.menu = p(c.fx_menu); cfg.impact = p(c.fx_impact);
		cfg.strength = p(c.game_strength());
		cfg.master = 1.0f;   /* the Strength slider is the only master */ cfg.surface = p(c.fx_offroad); cfg.object = p(c.fx_object); cfg.standstill = p(c.fx_standstill);
		cfg.engine_ms_idle = float(c.engine_ms_idle); cfg.engine_ms_max = float(c.engine_ms_max); cfg.kerb = p(c.fx_kerb); cfg.bump = p(c.fx_bump);
		cfg.collision = p(c.fx_collision); cfg.spin = p(c.fx_spin); cfg.landing = p(c.fx_landing); cfg.engine = p(c.fx_engine);
		cfg.skid = p(c.fx_skid); cfg.air = p(c.fx_air); cfg.understeer = p(c.fx_understeer); cfg.boost = p(c.fx_boost); cfg.rev = p(c.fx_rev);
		// (lengths relative to the designed ones, which are FfbSettings' defaults)
		static const FfbSettings kDef;
		auto len = [](int ms, int def) { return float(std::clamp(ms, 30, 1500)) / float(def); };
		cfg.len_impact = len(c.ms_impact, kDef.ms_impact); cfg.len_kerb = len(c.ms_kerb, kDef.ms_kerb); cfg.len_bump = len(c.ms_bump, kDef.ms_bump);
		cfg.len_collision = len(c.ms_collision, kDef.ms_collision); cfg.len_object = len(c.ms_object, kDef.ms_object); cfg.len_landing = len(c.ms_landing, kDef.ms_landing);
		std::lock_guard<std::mutex> lk(m_fx->mtx);
		m_fx->invert = c.invert ? 1.0f : -1.0f;
		m_fx->synth.configure(cfg);
		Telemetry sample = telemetry ? *telemetry : Telemetry{};
		sample.world = world;
		m_fx->synth.frame(sample, f, m_steer_out, m_accel_out);
		extra = m_fx->vibration;
	}
	else
	{
		f = std::clamp(f * float(m_s.ffb.game_strength()) / 100.0f * (m_s.ffb.invert ? 1.0f : -1.0f), -1.0f, 1.0f);
		if (m_s.ffb.enabled && m_hub.ffb_active()) m_hub.ffb_set(f);
	}
	if (m_s.ffb.enabled && m_s.ffb.rumble)
	{
		float mag = (std::fabs(f) * (modern ? 0.6f : 1.0f) + extra) * float(m_s.ffb.rumble_strength) / 100.0f;
		m_hub.rumble_all(std::min(1.0f, mag * 0.7f), std::min(1.0f, mag));
	}
	else
		m_hub.rumble_all(0, 0);
}

std::string Controls::ffb_start_settings() const
{
	const FfbSettings &f = m_s.ffb;
	const AxisBinding &s = m_s.controls.steer;
	return std::to_string(int(f.enabled)) + "|" + f.device + "|" + std::to_string(int(f.mode)) + "|" + std::to_string(f.device_gain) + "|" + s.device + "|" + s.axis;
}

void Controls::ffb_restart_if_changed(HWND game_window)
{
	// (the menu's test pulse and its test of the direction may have ended the running one)
	if (m_ffb_started == ffb_start_settings() && (m_ffb_dev < 0 || (m_hub.ffb_active() && m_hub.ffb_device() == m_ffb_dev && (m_s.ffb.mode != FfbMode::Modern || (m_fx && m_fx->run))))) return;
	ffb_stop();
	ffb_start(game_window);
}

void Controls::ffb_stop()
{
	fx_thread_stop();
	m_hub.ffb_end();
	m_hub.rumble_all(0, 0);
	m_ffb_dev = -1;
}

// Drives the wheel with a known positive force and watches which way the steering axis moves, then decides
// whether the game's force needs inverting: the game's positive force must push towards 'steer right'.
bool Controls::ffb_detect_direction(HWND owner, bool &invert_out, std::string &msg)
{
	fx_thread_stop();
	m_hub.ffb_end();
	int dev = ffb_target_device();
	if (dev < 0) { msg = "Bind the wheel's steering axis first."; return false; }
	const AxisBinding &sb = m_s.controls.steer;
	std::string axis = sb.bound() ? sb.axis : "x";
	std::string err;
	if (!m_hub.ffb_begin(dev, axis, m_s.ffb.device_gain, owner, err)) { msg = "Force feedback could not start: " + err; return false; }
	int ai = InputHub::axis_index(m_hub.info(dev), axis);
	DeviceState st;
	if (ai < 0 || !m_hub.poll(dev, st)) { m_hub.ffb_end(); msg = "The steering axis cannot be read."; return false; }
	float rest = st.axis[size_t(ai)], best = 0;
	const bool damper = m_hub.ffb_has_damper();
	m_hub.ffb_set(0.55f);
	DWORD t0 = GetTickCount();
	while (GetTickCount() - t0 < 450)
	{
		Sleep(10);
		if (m_hub.poll(dev, st)) { float d = st.axis[size_t(ai)] - rest; if (std::fabs(d) > std::fabs(best)) best = d; }
	}
	m_hub.ffb_set(0.0f);
	m_hub.ffb_end();
	if (std::fabs(best) < 0.03f) { msg = "The wheel did not move (hold it loosely, or raise the strength / device gain)."; return false; }
	// direction of +force on the axis, against the direction that means 'steer right'
	bool force_moves_positive = best > 0;
	bool right_is_positive = !sb.inverted;
	invert_out = force_moves_positive == right_is_positive;   // (unticked already negates the force)
	msg = std::string("Detected: positive force moves the axis ") + (force_moves_positive ? "up" : "down") + "; direction " +
	      (invert_out ? "inverted" : "normal") + "." + (damper ? "" : kNoDamperNote);
	return true;
}

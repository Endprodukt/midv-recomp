// The game program of California Speed, San Francisco Rush and San Francisco Rush The Rock (see main_seattle_win.h; the
// words of the comments are California Speed's, whose program this was first: SGame says where the games differ). The machine is MAME-exact (MAME's scheduler, src/emu; the
// Seattle board after MAME's seattle.cpp) and shows the Voodoo 1's picture as MAME's software rasterizer draws it, through
// GDI. Window, pace, sound, controls, force feedback, outputs, the pause menu and the save work as in the other games'
// programs (main_win.cpp, main_zeus2_win.cpp).
#include "main_seattle_win.h"

#include <mmsystem.h>
#include <GL/gl.h>

#include <algorithm>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

#include "config/settings.h"
#include "input/controls.h"
#include "input/devices.h"
#include "launcher/launcher.h"
#include "main_zeus2_win.h"
#include "machine/midvunit.h"
#include "machine/seattle.h"
#include "machine/calspeed_options.h"
#include "machine/rush_options.h"
#include "machine/default_rush_nvram.h"
#include "machine/rush2049_options.h"
#include "machine/cartfury_options.h"
#include "machine/default_rush2049_nvram.h"
#include "machine/calspeed_pilot.h"
#include "machine/rush_pilot.h"
#include "machine/seattle_telemetry.h"
#include "outputs/outputs.h"
#include "outputs/lamp_names.h"
#include "calltrace.h"
#include "perf.h"
#include "profiler.h"
#include "platform/audio_wasapi.h"
#include "platform/cpu_cores.h"
#include "platform/monitors.h"
#include "platform/read_ahead.h"
#include "platform/recomp_build.h"
#include "platform/cursor.h"
#include "platform/splash.h"
#include "platform/game_log.h"
#include "cpu/mips3/mips3.h"
#include "net/reach.h"
#include "net/room.h"
#include "cpu/mips3/mips3_recomp.h"
#include "audio/cage.h"
#include "audio/dcs2.h"
#include "video/bezel.h"
#include "video/png_io.h"
#include "video/video_backend.h"
#include "video/voodoo_gpu.h"
#include "video/voodoo/voodoo1.h"

#pragma comment(lib, "winmm.lib")

void room_announce_start(const room::Found &me, bool upnp, const std::string &lobby, const std::string &log, const std::string &ver);   // (main_win.cpp)
bool link_notice_tick(VunitComm &link, const Settings::Network &n, GameMenu &menu);   // (main_win.cpp)
// What an online room's start does in this frame of the game (main_win.cpp): the coin and START pressed for the player,
// the game still hidden behind the loading picture with this caption.
struct RoomStart { bool hide = false, coin = false, start = false, give_up = false; const char *caption = ""; };
extern bool g_room_from_launcher;   // (main_win.cpp: the launcher's room started this game and comes back when it ends)
extern int g_room_end_reason;
RoomStart room_start_tick(VunitComm &link, const Settings::Network &n, bool attract);
void room_pick_tick(VunitComm &link, const Settings::Network &n, const WheelChoice &c, bool hidden, uint8_t &wheel, uint8_t &gas, bool &start);

namespace {

// The game this program runs: its names and its own settings.
struct SGame
{
	int game;                  // (kGameCalspeed, kGameRush, kGameRock, kGame2049, kGameFury)
	const char *name;          // as the player reads it
	const char *set;           // MAME's set: the zip's name, the hard disk's folder and the outputs' game name
	const char *key;           // the project's short name: textures/<key>, the rooms, the pictures of F12
	const char *wnd_class;
	int icon;                  // (assets/cruisn_launcher.rc)
	std::string &version, &rom;
	uint16_t &dsw;
	std::map<std::string, int> &adjustments;
	bool &full_rate, &replace_textures;
	std::string &bezel;
	bool rush() const { return game != kGameCalspeed && game != kGameFury; }   // (the three Rush games: what they have in common)
	bool r2049() const { return game == kGame2049; }
	bool fury() const { return game == kGameFury; }
};
SGame s_game(int game, Settings &S)
{
	if (game == kGameRush)
		return {game, "San Francisco Rush", "sfrush", "rush", "SFRush", 8, S.version_rush, S.rom_rush, S.dsw_rush, S.adjustments_rush,
		        S.rush_full_rate, S.video.replace_textures_rush, S.video.bezel_rush};
	if (game == kGame2049)
		// (the version and the set as the start chose them - S.version, S.rom: in a launcher room they are the host's,
		// whatever this PC's own setting)
		return {game, "San Francisco Rush 2049", is_2049se(S.version) ? "sf2049se" : "sf2049", "rush2049", "SFRush2049", 10, S.version, S.rom, is_2049se(S.version) ? S.dsw_2049se : S.dsw_2049, S.adjustments_2049,
		        S.rush2049_full_rate, S.video.replace_textures_2049, S.video.bezel_2049};
	if (game == kGameRock)
		return {game, "San Francisco Rush The Rock", "sfrushrk", "rock", "SFRushRock", 9, S.version_rock, S.rom_rock, S.dsw_rock, S.adjustments_rock,
		        S.rock_full_rate, S.video.replace_textures_rock, S.video.bezel_rock};
	if (game == kGameFury)
		return {game, "CART Fury", "cartfury", "cartfury", "CartFury", 11, S.version_fury, S.rom_fury, S.dsw_fury, S.adjustments_fury,
		        S.fury_full_rate, S.video.replace_textures_fury, S.video.bezel_fury};
	return {game, "California Speed", "calspeed", "calspeed", "CalSpeed", 7, S.version_calspeed, S.rom_calspeed, S.dsw_calspeed, S.adjustments_calspeed,
	        S.calspeed_full_rate, S.video.replace_textures_calspeed, S.video.bezel_calspeed};
}

bool s_quit = false, s_toggle_fs = false, s_shot = false, s_resized = false;
int s_w = 0, s_h = 0;
GameMenu *s_menu = nullptr;   // the options menu over the game (OpenGL), while it is open
const ControlSettings *s_bindings = nullptr;   // the bindings: Esc quits only while no action has it

LRESULT CALLBACK s_wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	const bool menu_open = s_menu && s_menu->takes_input();
	if (menu_open && s_menu->message(h, m, w, l)) return 1;
	switch (m)
	{
	case WM_SIZE: s_w = LOWORD(l); s_h = HIWORD(l); s_resized = true; return 0;
	case WM_SETCURSOR:
		if (LOWORD(l) == HTCLIENT && !menu_open) { SetCursor(nullptr); return TRUE; }
		break;
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		if (menu_open) return 0;
		if (w == VK_F11 || (w == VK_RETURN && (GetKeyState(VK_MENU) & 0x8000))) s_toggle_fs = true;
		if (w == VK_F12) s_shot = true;
		if (w == VK_ESCAPE && !(s_bindings && key_bound_anywhere(*s_bindings, "ESC"))) s_quit = true;
		return 0;
	case WM_SYSCOMMAND:
		if ((w & 0xfff0) == SC_KEYMENU) return 0;   // (no menu on Alt)
		break;
	case WM_ERASEBKGND: return 1;
	case WM_CLOSE: s_quit = true; return 0;
	case WM_DESTROY: PostQuitMessage(0); return 0;
	}
	return DefWindowProcA(h, m, w, l);
}

// --hidden (tests): the window is never shown - neither here
static bool s_hidden = false;

// the window mode on the monitor chosen in the launcher (as main_win.cpp's apply_window_mode)
void s_window_mode(HWND hwnd, const VideoSettings &v, WindowMode mode)
{
	const DWORD vis = s_hidden ? 0 : WS_VISIBLE;
	const UINT show = SWP_FRAMECHANGED | (s_hidden ? SWP_NOACTIVATE : SWP_SHOWWINDOW);
	const std::vector<MonitorDesc> mons = list_monitors();
	const RECT mon = mons.empty() ? RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)}
	                              : mons[size_t(find_monitor(mons, v.monitor_device, v.monitor))].rc;
	const int mw = mon.right - mon.left, mh = mon.bottom - mon.top;
	if (mode == WindowMode::Fullscreen)
	{
		SetWindowLong(hwnd, GWL_STYLE, WS_POPUP | vis);
		SetWindowPos(hwnd, HWND_TOP, mon.left, mon.top, mw, mh, show);
		return;
	}
	const DWORD style = mode == WindowMode::Borderless ? (WS_POPUP | vis) : (WS_OVERLAPPEDWINDOW | vis);
	RECT r{0, 0, std::min<int>(v.window_w, mw), std::min<int>(v.window_h, mh)};
	AdjustWindowRect(&r, style, FALSE);
	const int w = r.right - r.left, h = r.bottom - r.top;
	SetWindowLong(hwnd, GWL_STYLE, style);
	SetWindowPos(hwnd, HWND_TOP, mon.left + (mw - w) / 2, mon.top + (mh - h) / 2, w, h, show);
}

// the machine's picture through GDI in the middle of the window at `aspect` (0: the whole window)
void s_present(HWND hwnd, const Seattle &m, bool smooth, int win_w, int win_h, float aspect)
{
	if (win_w <= 0 || win_h <= 0) return;
	const int w = m.frame_w(), h = m.frame_h();
	if (w <= 0 || h <= 0) return;
	float tw = float(win_w), th = float(win_h);
	if (aspect > 0) { if (tw / th > aspect) tw = th * aspect; else th = tw / aspect; }
	const int x0 = int((float(win_w) - tw) / 2), y0 = int((float(win_h) - th) / 2), x1 = x0 + int(tw), y1 = y0 + int(th);
	HDC dc = GetDC(hwnd);
	if (x0 > 0) PatBlt(dc, 0, 0, x0, win_h, BLACKNESS);
	if (x1 < win_w) PatBlt(dc, x1, 0, win_w - x1, win_h, BLACKNESS);
	if (y0 > 0) PatBlt(dc, x0, 0, x1 - x0, y0, BLACKNESS);
	if (y1 < win_h) PatBlt(dc, x0, y1, x1 - x0, win_h - y1, BLACKNESS);
	BITMAPINFO bi{};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = m.frame_stride();   // (the rows of the machine's picture as they lie: 0x00RRGGBB is BGRA)
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	SetStretchBltMode(dc, smooth ? HALFTONE : COLORONCOLOR);
	StretchDIBits(dc, x0, y0, x1 - x0, y1 - y0, 0, 0, w, h, m.frame(), &bi, DIB_RGB_COLORS, SRCCOPY);
	ReleaseDC(hwnd, dc);
}

bool s_save_png(const Seattle &m, const std::string &path, IVideoBackend *video = nullptr, int scale = 1, int margin = 0)
{
	if (video)
	{
		// the GPU's picture: the 4:3 part and the margins, at the internal resolution
		std::vector<uint32_t> px;
		int pw = 0, ph = 0;
		if (!video->read_display(px, pw, ph) || pw <= 0 || ph <= 0) return false;
		const int w = std::min((m.frame_w() + 2 * margin) * scale, pw), h = std::min(m.frame_h() * scale, ph);
		std::vector<uint8_t> rgba(size_t(w) * h * 4);
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
			{
				const uint32_t c = px[size_t(y) * pw + x];
				uint8_t *o = &rgba[(size_t(y) * w + x) * 4];
				o[0] = uint8_t(c); o[1] = uint8_t(c >> 8); o[2] = uint8_t(c >> 16); o[3] = 255;
			}
		return png_write_rgba(path, w, h, rgba.data());
	}
	const int w = m.frame_w(), h = m.frame_h();
	if (w <= 0 || h <= 0) return false;
	std::vector<uint8_t> rgba(size_t(w) * h * 4);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			const uint32_t p = m.frame()[size_t(y) * Seattle::FRAME_STRIDE + x];
			uint8_t *o = &rgba[(size_t(y) * w + x) * 4];
			o[0] = uint8_t(p >> 16); o[1] = uint8_t(p >> 8); o[2] = uint8_t(p); o[3] = 255;
		}
	return png_write_rgba(path, w, h, rgba.data());
}

// a folder and the folders it lies in
void make_dirs(const std::string &dir)
{
	for (size_t p = dir.find_first_of("\\/", 3); p != std::string::npos; p = dir.find_first_of("\\/", p + 1))
		CreateDirectoryA(dir.substr(0, p).c_str(), nullptr);
	CreateDirectoryA(dir.c_str(), nullptr);
}

std::string s_arg(const std::string &a, const char *key)
{
	// (the key as a whole word: "--link" is not the start of "--link-port", "--shot" not of "--shot-frames")
	const size_t kl = std::strlen(key);
	size_t p = a.find(key);
	while (p != std::string::npos && p + kl < a.size() && a[p + kl] != ' ') p = a.find(key, p + 1);
	if (p == std::string::npos) return {};
	p += kl;
	while (p < a.size() && a[p] == ' ') p++;
	if (p < a.size() && a[p] == '"') { const size_t e = a.find('"', p + 1); return a.substr(p + 1, e == std::string::npos ? e : e - p - 1); }
	const size_t e = a.find(' ', p);
	return a.substr(p, e == std::string::npos ? e : e - p);
}

// The headless tool's input script, as Cruis'n Exotica's program takes it: "<frame> SYSTEM|IN1 <mask hex> 0|1" and
// "<frame> ANALOG0|1|2 <value>" (AN0 the wheel, AN1 the gas, AN2 the brake; Rush: AN4 the gas, AN5 the brake, AN6 the
// clutch, AN7 the wheel). For tests (--inputs FILE).
struct SEvent { std::string port; uint32_t mask; int value; };
std::multimap<int, SEvent> s_parse_inputs(std::istream &in)
{
	std::multimap<int, SEvent> ev;
	std::string line;
	while (std::getline(in, line))
	{
		std::istringstream ls(line);
		int frame; std::string port;
		if (!(ls >> frame >> port) || port[0] == '#') continue;
		SEvent e{port, 0, 0};
		if (port.rfind("ANALOG", 0) == 0) ls >> e.value;
		else ls >> std::hex >> e.mask >> std::dec >> e.value;
		ev.emplace(frame, e);
	}
	return ev;
}
struct SScript
{
	uint16_t system = 0, in1 = 0;   // bits held down by the script
	int analog[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // -1: not set by the script
	void apply(const SEvent &e)
	{
		if (e.port.rfind("ANALOG", 0) == 0) { const int n = std::atoi(e.port.c_str() + 6); if (n >= 0 && n <= 7) analog[n] = e.value; return; }
		uint16_t &bits = e.port == "SYSTEM" ? system : in1;
		if (e.value) bits |= uint16_t(e.mask); else bits &= uint16_t(~e.mask);
	}
};

// The cabinet's outputs as MAME names them for calspeed (seattle.cpp): the lamps of output mode 5 and the wheel's motor
// (the game's byte, signed, as the other games' "WHEEL MOTOR"); Rush's wheel board has sixteen lamps. After them the
// lamps that are known once more, under what they are on the cabinet (outputs/lamp_names.h: ABORT, VIEW 1 ...).
struct SOutputNames
{
	std::vector<std::string> text;
	std::vector<const char *> ptr;
	SOutputNames(int lamps, int game)
	{
		for (int i = 0; i < lamps; i++) text.push_back("lamp" + std::to_string(i));
		text.push_back("WHEEL MOTOR");
		size_t n = 0;
		const LampName *named = lamp_names(game, n);
		for (size_t i = 0; i < n; i++) text.push_back(named[i].name);
		for (auto &t : text) ptr.push_back(t.c_str());
	}
};
void s_output_values(const SeattleOutputs &o, std::vector<long> &v, int lamps, int game)
{
	v.clear();
	for (int i = 0; i < lamps; i++) v.push_back((o.lamps >> i) & 1);
	v.push_back(long(int8_t(o.wheel_motor)));
	size_t n = 0;
	const LampName *named = lamp_names(game, n);
	for (size_t i = 0; i < n; i++) v.push_back((o.lamps >> named[i].lamp) & 1);
}

// The controls to MAME's calspeed ports (active low): SYSTEM coin 1 / 2, start, test, service, volume; IN1 radio and the
// three views; the gear; AN0 the wheel (MAME's range 0x10..0xf0), AN1 the gas, AN2 the brake. CART Fury's (`fury`, MAME's
// cartfury) are the same but for the radio: it has none, but a Boost button.
void s_map_inputs(const MachineInputs &mi, const SScript &script, bool fury, SeattleInputs &si)
{
	uint16_t sys = 0xffff;
	auto low = [](uint16_t &w, bool on, uint16_t bit) { if (on) w &= uint16_t(~bit); };
	low(sys, !(mi.in0 & in0bit::COIN1), 0x0001);
	low(sys, !(mi.in0 & in0bit::COIN2), 0x0002);
	low(sys, !(mi.in0 & in0bit::START), 0x0004);
	low(sys, !(mi.in0 & in0bit::TEST), 0x0010);
	low(sys, !(mi.in0 & in0bit::SERVICE), 0x0040);
	low(sys, !(mi.in0 & in0bit::VOLDN), 0x0800);
	low(sys, !(mi.in0 & in0bit::VOLUP), 0x1000);
	uint16_t in1 = 0xffff;
	if (fury) low(in1, mi.boost, 0x0080);
	else low(in1, !(mi.in1 & in1bit::RADIO), 0x0002);
	low(in1, !(mi.in1 & in1bit::VIEW1), 0x0010);
	low(in1, !(mi.in1 & in1bit::VIEW2), 0x0020);
	low(in1, !(mi.in1 & in1bit::VIEW3), 0x0040);
	si.system = uint16_t(sys & ~script.system);
	si.in1 = uint16_t(in1 & ~script.in1);
	si.gear = mi.gear;
	// (the wheel comes as 0x10..0xf0 already, input/controls.cpp. Until 23 December 2026 it was narrowed once more, to
	// 0x1e..0xe3: the wheel's right end did not reach the last track of the selection, San Francisco, from 0xe8 on)
	si.analog[0] = script.analog[0] >= 0 ? uint8_t(script.analog[0]) : mi.wheel;
	si.analog[1] = script.analog[1] >= 0 ? uint8_t(script.analog[1]) : mi.accel;
	si.analog[2] = script.analog[2] >= 0 ? uint8_t(script.analog[2]) : mi.brake;
}

// The controls to MAME's sfrush ports (active low): SYSTEM coin 1 / 2, Abort (its own action, and the START button), test, reverse,
// service; IN1 the three views, the music button, volume; the gear; AN4 the gas, AN5 the brake,
// AN6 the clutch, AN7 the wheel. A game is started with the gas, as the attract mode says: START does it too there
// (`start`: the attract mode is on), for who is used to it from the other games and for an online room's start.
// IN1's "Track 1" to "Track 4" (MAME's names, and the game's switch test's) are left alone: the cabinet has no such
// buttons (the user, 25 December 2026), a press on the track selection changes nothing, and none is bound to a key.
void s_map_inputs_rush(const MachineInputs &mi, const SScript &script, bool start, SeattleInputs &si)
{
	uint16_t sys = 0xffff, in1 = 0xffff;
	auto low = [](uint16_t &w, bool on, uint16_t bit) { if (on) w &= uint16_t(~bit); };
	const bool pressed = !(mi.in0 & in0bit::START);
	low(sys, !(mi.in0 & in0bit::COIN1), 0x0001);
	low(sys, !(mi.in0 & in0bit::COIN2), 0x0002);
	low(sys, (pressed && !start) || mi.abort, 0x0004);
	low(sys, !(mi.in0 & in0bit::TEST), 0x0010);
	low(sys, mi.reverse, 0x0020);
	low(sys, !(mi.in0 & in0bit::SERVICE), 0x0040);
	low(in1, !(mi.in1 & in1bit::VIEW1), 0x0001);
	low(in1, !(mi.in1 & in1bit::VIEW2), 0x0002);
	low(in1, !(mi.in1 & in1bit::VIEW3), 0x0004);
	low(in1, !(mi.in1 & in1bit::RADIO), 0x0008);
	low(in1, !(mi.in0 & in0bit::VOLUP), 0x1000);
	low(in1, !(mi.in0 & in0bit::VOLDN), 0x2000);
	si.system = uint16_t(sys & ~script.system);
	si.in1 = uint16_t(in1 & ~script.in1);
	si.gear = mi.gear;
	auto axis = [&](int n, uint8_t v) { si.analog[n] = script.analog[n] >= 0 ? uint8_t(script.analog[n]) : v; };
	axis(4, start && pressed ? 0xff : mi.accel);
	axis(5, mi.brake);
	axis(6, mi.clutch);
	axis(7, mi.wheel);
}

// The controls to MAME's sf2049 ports (active low): SYSTEM coin 1 / 2, Abort (its own action, and the START button), test, reverse,
// service, volume; IN1 the three views and the music button; the gear; the keypad's twelve keys (SeattleInputs::keypad);
// AN2 the gas, AN3 the clutch, AN6 the brake, AN7 the wheel. A game is started with the gas, as in the other two Rush
// games: START does it too in the attract mode (`start`).
void s_map_inputs_2049(const MachineInputs &mi, const SScript &script, bool start, uint16_t keypad, SeattleInputs &si)
{
	uint16_t sys = 0xffff, in1 = 0xffff;
	auto low = [](uint16_t &w, bool on, uint16_t bit) { if (on) w &= uint16_t(~bit); };
	const bool pressed = !(mi.in0 & in0bit::START);
	low(sys, !(mi.in0 & in0bit::COIN1), 0x0001);
	low(sys, !(mi.in0 & in0bit::COIN2), 0x0002);
	low(sys, (pressed && !start) || mi.abort, 0x0004);
	low(sys, !(mi.in0 & in0bit::TEST), 0x0010);
	low(sys, mi.reverse, 0x0020);
	low(sys, !(mi.in0 & in0bit::SERVICE), 0x0040);
	low(sys, !(mi.in0 & in0bit::VOLDN), 0x0800);
	low(sys, !(mi.in0 & in0bit::VOLUP), 0x1000);
	low(in1, !(mi.in1 & in1bit::VIEW1), 0x0001);
	low(in1, !(mi.in1 & in1bit::VIEW2), 0x0002);
	low(in1, !(mi.in1 & in1bit::VIEW3), 0x0004);
	low(in1, !(mi.in1 & in1bit::RADIO), 0x0008);
	si.system = uint16_t(sys & ~script.system);
	si.in1 = uint16_t(in1 & ~script.in1);
	si.gear = mi.gear;
	si.keypad = keypad;
	auto axis = [&](int n, uint8_t v) { si.analog[n] = script.analog[n] >= 0 ? uint8_t(script.analog[n]) : v; };
	axis(2, start && pressed ? 0xff : mi.accel);
	axis(3, mi.clutch);
	axis(6, mi.brake);
	axis(7, mi.wheel);
}

// whether the picture has colour in it: a tenth of its pixels clearly coloured. The power-up's screens are grey with
// white and red text. (`warm`: red and violet count as well - The Rock's title pictures hardly have another colour, and its
// power-up went on behind the loading picture until a green place came by)
bool s_colourful(const Seattle &m, bool warm)
{
	const int w = m.frame_w(), h = m.frame_h();
	if (w <= 0 || h <= 0) return false;
	int coloured = 0, n = 0;
	for (int y = 0; y < h; y += 4)
		for (int x = 0; x < w; x += 4, n++)
		{
			const uint32_t p = m.frame()[size_t(y) * Seattle::FRAME_STRIDE + x];
			const int r = int(p >> 16) & 0xff, g = int(p >> 8) & 0xff, b = int(p) & 0xff;
			if (std::max({r, g, b}) - std::min({r, g, b}) > 60 && (warm || g > r || b > r)) coloured++;
		}
	return coloured * 10 > n;
}
// the power-up is over: Rush's when its game has loaded and shows its first picture of the attract mode
bool s_up(const Seattle &m)
{
	if (m.denver()) return m.r49_loaded() && s_colourful(m, true);
	if (m.fury()) return m.fury_loaded() && s_colourful(m, true);
	return (!m.flagstaff() || m.rush_loaded()) && s_colourful(m, m.flagstaff());
}

} // namespace

int seattle_run(int game, HINSTANCE hi, const std::string &a, Settings &S, const std::string &ini, InputHub &hub, Controls &controls)
{
	const SGame G = s_game(game, S);
	const char *const game_name = G.name;
	const std::string version = G.version, rom = exe_relative(G.rom);
	const std::string chd = exe_relative(seattle_chd_path(G.rom, G.set));
	// test switches, as Cruis'n Exotica's program: --shot <png> --shot-frames N (a picture at frame N, then the program ends,
	// unpaced), --frames N (end at N, at the game's pace), --inputs FILE, --nvram DIR (another save), --shot-every K,
	// --hidden (the window is never shown)
	const std::string shot = s_arg(a, "--shot");
	const int shot_frames = s_arg(a, "--shot-frames").empty() ? 0 : std::atoi(s_arg(a, "--shot-frames").c_str());
	const int shot_every = s_arg(a, "--shot-every").empty() ? 0 : std::atoi(s_arg(a, "--shot-every").c_str());
	const int shot_from = s_arg(a, "--shot-from").empty() ? 1 : std::atoi(s_arg(a, "--shot-from").c_str());   // (--shot-every's pictures from this frame on)
	const int end_frames = s_arg(a, "--frames").empty() ? 0 : std::atoi(s_arg(a, "--frames").c_str());
	const bool hidden = a.find("--hidden") != std::string::npos;
	s_hidden = hidden;
	// --perf, as the other games' programs (perf.h, calltrace.h): every frame with the time of each phase - a slow one with
	// its neighbours in perf_spikes.log (--perf-log <file>), all of them in --perf-csv <file>; the graphics calls of
	// --call-ms (default 2) and more in perf_calls.log (--call-log <file>)
	FrameProf prof;
	prof.on = a.find("--perf") != std::string::npos;
	prof.spike_path = s_arg(a, "--perf-log").empty() ? exe_relative("perf_spikes.log") : s_arg(a, "--perf-log");
	prof.csv_path = s_arg(a, "--perf-csv");
	// --profile <from>,<to>: the main thread sampled between those frames (profiler.h), the hottest functions and source
	// lines in --profile-out <file> (profile.txt beside the program)
	int profile_from = 0, profile_to = 0;
	std::sscanf(s_arg(a, "--profile").c_str(), "%d,%d", &profile_from, &profile_to);
	const std::string profile_out = s_arg(a, "--profile-out").empty() ? exe_relative("profile.txt") : s_arg(a, "--profile-out");
	SampleProfiler sampler;
	std::string nv_dir = s_arg(a, "--nvram");
	if (nv_dir.empty())
	{
		// the save: a folder (the board's CMOS, the PIC's memory and what the game wrote to its disk)
		nv_dir = default_nvram_for_version(version);
		if (nv_dir.size() > 3 && nv_dir.compare(nv_dir.size() - 3, 3, ".nv") == 0) nv_dir.resize(nv_dir.size() - 3);
	}
	nv_dir = exe_relative(nv_dir);
	std::multimap<int, SEvent> script_events;
	if (const std::string f = s_arg(a, "--inputs"); !f.empty())
	{
		std::ifstream in(f);
		script_events = s_parse_inputs(in);
	}

	Seattle m(Seattle::board_of(version));
	std::string err;
	// (The sound processor on its own thread; --dcs-thread 0 | 1, 2: Seattle::sound_thread.
	// Not California Speed's: it answers the game in every picture and has 0.3 ms of work - 1 % slower that way)
	const std::string side = s_arg(a, "--dcs-thread");
	const int thread = side.empty() ? S.rush_sound_thread : std::atoi(side.c_str());
	m.sound_thread = G.game == kGameCalspeed && side.empty() ? 0 : thread < 0 ? (std::thread::hardware_concurrency() >= 6 ? 1 : 0) : thread;
	if (!m.load(rom, chd, version, err))
	{
		const std::string set = G.set;
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s not loaded: %s (%s)\n", version.c_str(), err.c_str(), rom.c_str()); std::fclose(f); }
		if (!hidden) MessageBoxA(nullptr, (std::string(G.name) + " needs MAME's " + set + " set: " + set + ".zip in the ROM folder and its hard disk " +
		                      set + "\\" + set + ".chd beside it:\n" + rom + "\n" + chd + "\n\n" + err).c_str(), game_name, MB_ICONERROR);
		return 1;
	}

	ReadAhead read_ahead;   // (the disk image into Windows' file cache; --no-read-ahead for tests)
	if (a.find("--no-read-ahead") == std::string::npos) read_ahead.start(chd);

	timeBeginPeriod(1);
	cpu_cores::before_background_work();
	WNDCLASSA wc{};
	wc.lpfnWndProc = s_wnd_proc;
	wc.hInstance = hi;
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(G.icon));   // (assets/cruisn_launcher.rc)
	if (!wc.hIcon) wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
	wc.lpszClassName = G.wnd_class;
	const std::string title = std::string(G.name) + " (PC)";
	RegisterClassA(&wc);
	s_bindings = &S.controls;
	HWND hwnd = CreateWindowA(G.wnd_class, title.c_str(), WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, hi, nullptr);
	WindowMode mode = S.video.window_mode;
	s_window_mode(hwnd, S.video, mode);
	if (!hidden) ShowWindow(hwnd, SW_SHOW);
	// The renderer (Video page): OpenGL or Vulkan draw the Voodoo's triangles themselves (video/voodoo_gpu.h), at the
	// internal resolution, with the widescreen margins and the texture replacement; Vulkan falls back to OpenGL. The CPU
	// shows MAME's picture (4:3).
	std::unique_ptr<IVideoBackend> video;
	// (Rush 2049's picture is 640 x 480: a page that wide, and the margin of the same shape - 480 x A columns for aspect A)
	auto video_options = [&]() {
		VideoOptions o = make_video_options(S.video);
		if (G.r2049())
		{
			o.page_cols = 640;
			if (o.wide_margin > 0) o.wide_margin = int(std::ceil((480.0 * double(o.aspect) - 640.0) / 2.0));
		}
		return o;
	};
	VideoOptions vopt = video_options();
	if (S.video.renderer != Renderer::Cpu)
	{
		std::string e;
		if (S.video.renderer == Renderer::Vulkan)
		{
			auto be = create_vk_backend();
			if (be && be->init(hwnd, vopt, e) && be->voodoo_supported()) video = std::move(be);
			if (!video)
			{
				// (a window that failed Vulkan setup cannot take an OpenGL pixel format reliably: a fresh one)
				DestroyWindow(hwnd);
				hwnd = CreateWindowA(G.wnd_class, title.c_str(), WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, hi, nullptr);
				s_window_mode(hwnd, S.video, mode);
				if (!hidden) ShowWindow(hwnd, SW_SHOW);
			}
		}
		if (!video)
		{
			auto be = create_gl_backend();
			if (be && be->init(hwnd, vopt, e) && be->voodoo_supported()) video = std::move(be);
			else MessageBoxA(hwnd, ("Video backend failed - the CPU shows the picture:\n" + e).c_str(), game_name, MB_ICONWARNING);
		}
		if (video)
		{
			RECT cr; GetClientRect(hwnd, &cr);
			video->resize(cr.right, cr.bottom);
			g_view_h = int(cr.bottom);
			if (const int sc = render_scale(S.video, vopt.wide_margin, G.r2049() ? 480 : 400, vopt.page_cols); sc != vopt.scale) { vopt.scale = sc; video->set_options(vopt); }
		}
	}
	if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
	{
		std::fprintf(f, "%s video: %s, %dx, margin %d\n", version.c_str(), video ? video->name() : "CPU", vopt.scale, video ? vopt.wide_margin : 0);
		std::fclose(f);
	}
	if (!video) vopt.wide_margin = 0;
	VoodooGpu vgpu;
	if (prof.on && video)
	{
		video->set_profiling(true);
		vgpu.set_timing(true);
		const std::string cl = s_arg(a, "--call-log"), cm = s_arg(a, "--call-ms");
		g_calltrace.open(cl.empty() ? exe_relative("perf_calls.log") : cl, cm.empty() ? 2.0 : std::atof(cm.c_str()), video->name());
	}
	auto pump = [&]() {
		MSG msg;
		while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
	};
	// the loading picture over the window while the board powers up
	Splash splash;
	auto say = [&](const char *text) {
		if (!shot.empty()) return;   // (a test's picture run shows none)
		if (splash.shown()) splash.set_caption(text); else splash.show_game(hwnd, text, G.game);
	};
	pump();
	say((std::string("Loading ") + G.name + "...").c_str());

	// The MIPS program recompiled, from the module of this version, static and strict (as the other games' programs): a
	// block the module lacks stops the machine (the reason in recomp.log). The sound CPU (DCS2's ADSP-2115) as well, from
	// the same module (as Exotica's). --interp (tests): the interpreters, no module.
	if (a.find("--interp") == std::string::npos)
	{
		RecompBuildStep step;
		step.say = [&](const std::string &t) { say(t.c_str()); pump(); };
		step.idle = [&]() { pump(); return !s_quit; };
		char path[MAX_PATH];
		GetModuleFileNameA(nullptr, path, MAX_PATH);
		std::string dir = path;
		dir = dir.substr(0, dir.find_last_of("\\/"));
		std::string rlog, alog;
		const bool made = recomp_ensure(dir, rom, version, 0, step, rlog);
		const size_t blocks = made ? mips::mips3_recomp_attach(m.cpu(), version, alog) : 0;
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
		{
			std::fprintf(f, "%s %s: %s %s\n", version.c_str(), blocks ? "recompiled, static" : "not started, no recompiled program", rlog.c_str(), alog.c_str());
			std::fclose(f);
		}
		if (!blocks)
		{
			if (!s_quit && shot.empty())
				MessageBoxA(hwnd, (std::string("The recompiled program of ") + G.name + " is missing or does not belong to this program:\n\n" + rlog + "\n" + alog +
				                   "\n\nThe folder \"modules\" comes with the package and has to stay beside the programs. Unpack the package again.").c_str(), game_name, MB_ICONERROR);
			return 1;
		}
		m.cpu().strict = true;
		// (Rush's sound CPU, the CAGE's TMS320C31, likewise)
		// (Rush 2049's, the Denver board's ADSP-2181, is interpreted: its module has the game's program only)
		if (m.flagstaff()) { auto &d = m.cage()->cpu(); d.jit_enabled = d.recomp_enabled = d.jit_static = d.jit_strict = true; }
		else if (!m.denver()) { auto &d = m.dcs()->cpu_debug(); d.jit_enabled = d.recomp_enabled = d.jit_static = d.jit_strict = true; }
	}

	// The picture's shape (Video page): 4:3 is the cabinet's monitor; 16:9 and 21:9 with "real widescreen" and the GPU
	// renderer show more of the world at the sides (the game's projection widened, Seattle::set_wide_columns: 384 x A
	// columns for aspect A, wide_margin_for), otherwise the picture is stretched to them; Stretch fills the window.
	auto shown_aspect = [&]() -> float {
		if (S.video.aspect == AspectMode::Stretch) return 0.0f;
		return S.video.aspect == AspectMode::Wide169 ? 16.0f / 9.0f : S.video.aspect == AspectMode::Wide219 ? 21.0f / 9.0f : 4.0f / 3.0f;
	};
	auto hud_spread = [&]() { return S.video.hud == HudPlacement::Edges ? 1.0f : S.video.hud == HudPlacement::Quarter25 ? 0.25f : S.video.hud == HudPlacement::Half50 ? 0.5f : S.video.hud == HudPlacement::Quarter75 ? 0.75f : 0.0f; };
	m.set_wide_columns(vopt.wide_margin);
	// full detail at any distance (Video page, [video] no_lod; Seattle::hook_draw_car; --no-lod 0|1 for tests)
	m.no_lod = S.video.no_lod;
	if (std::string v = s_arg(a, "--no-lod"); !v.empty()) m.no_lod = v != "0";
	// a game picture every frame in the race (Game page, [game] calspeed_full_rate; Seattle::full_rate; --full-rate 0|1 for tests)
	m.full_rate = G.full_rate;
	if (std::string v = s_arg(a, "--full-rate"); !v.empty()) m.full_rate = v != "0";
	// Rush, The Rock: the cars before the other sorted objects (Game page, [game] rush_solid_first; --solid-first 0|1 for tests)
	m.set_rush_announcer_level(G.game == kGameRock ? S.rock_announcer_level : S.rush_announcer_level);
	m.set_music_level(S.audio.music_level);
	m.rush_view_lamps = G.game == kGameRock ? S.rock_view_lamps : S.rush_view_lamps;
	m.rush_full_announcer = S.rush_full_announcer;   // (the start's announcer finishes, [game] rush_full_announcer)
	m.rush_solid_first = G.game == kGameRock ? S.rock_solid_first : S.rush_solid_first;
	if (std::string v = s_arg(a, "--solid-first"); !v.empty()) m.rush_solid_first = v != "0";
	// Rush's objects drawn further out (Video page, [video] draw_distance: 100 the game's own distances, which below 100 % stay)
	m.draw_distance = std::max(1.0f, float(S.video.draw_distance) / 100.0f);
	// ...and fading in there (Video page, [video] distance_fade; --distance-fade 0|1 for tests)
	if (std::string v = s_arg(a, "--distance-fade"); !v.empty()) S.video.distance_fade = v != "0";
	m.distance_fade = S.video.distance_fade;
	if (std::string v = s_arg(a, "--no-dither"); !v.empty()) S.video.no_dither = v != "0";   // (tests: the setting no_dither)
	if (video)
	{
		vgpu.set_margin(vopt.wide_margin);
		vgpu.set_columns(vopt.page_cols);
		vgpu.set_hud_spread(hud_spread());
		vgpu.set_smooth(S.video.no_dither);
		vgpu.set_upscaled(vopt.scale > 1);
		// Texture export and replacement (Video page; voodoo_texrepl.h): textures/<game>/dump and textures/<game>/replace
		// beside the program. Both need the GPU renderer.
		VoodooTexRepl::Config tc;
		tc.dump = S.video.export_textures || a.find("--export-textures") != std::string::npos;
		tc.replace = G.replace_textures;
		if (std::string v = s_arg(a, "--replace-textures"); !v.empty()) tc.replace = v != "0";
		tc.mipmaps = S.video.texture_mipmaps;
		tc.budget_mb = S.video.texture_pack_mb;
		tc.dump_dir = exe_relative(std::string("textures/") + G.key + "/dump");
		tc.repl_dir = exe_relative(std::string("textures/") + G.key + "/replace");
		vgpu.texrepl.configure(tc);
		vgpu.attach(video.get());
		const std::string tlog = vgpu.texrepl.load(video.get());
		if (!tlog.empty()) std::fprintf(stderr, "%s\n", tlog.c_str());
		m.voodoo().set_draw_sink(&vgpu);
	}
	// the page the monitor shows, latched at the end of each of the Voodoo's frames (after the machine took its own picture)
	std::function<void()> machine_frame_cb = m.voodoo().frame_cb;
	if (video)
		m.voodoo().frame_cb = [&]() {
			if (machine_frame_cb) machine_frame_cb();
			vgpu.latch(m.voodoo(), m.frame_w(), m.frame_h());
		};

	// Linked cabinets (Seattle::link: the widget board's Ethernet between the programs; docs/NETWORK.md): as the other
	// games - the launcher's room, the local network's master / slave, or --link host|join, --link-address, --link-port,
	// --link-cabinet, --link-cabinets for testing. The cabinet is the game's "Unit Number for Link" (GAME OPTIONS): the
	// master car 1, the slaves their cabinet number. Without a unit number the game does not open its network.
	int link_unit = 0;
	{
		Settings::Network &n = S.network;
		n.enter_room();
		if (std::string v = s_arg(a, "--link"); !v.empty()) n.mode = v == "host" ? 1 : v == "join" ? 2 : 0;
		if (std::string v = s_arg(a, "--link-room"); !v.empty()) { n.room_mode = n.mode; n.room_players = std::atoi(v.c_str()); }   // (testing: as started from an online room of that many players)
		if (std::string v = s_arg(a, "--link-address"); !v.empty()) n.address = v;
		if (std::string v = s_arg(a, "--link-port"); !v.empty()) n.port = std::atoi(v.c_str());
		if (std::string v = s_arg(a, "--link-cabinet"); !v.empty()) n.cabinet = std::clamp(std::atoi(v.c_str()), 2, 8);
		if (std::string v = s_arg(a, "--link-cabinets"); !v.empty()) n.cabinets = std::clamp(std::atoi(v.c_str()), 2, 8);
		if (n.mode == 2 && (n.address.empty() || n.address == "auto"))
		{
			// a further cabinet of a local link: the master's game is looked for in the network for up to twenty seconds
			std::string found;
			const DWORD until = GetTickCount() + 20000;
			say("Looking for the first cabinet in the network...");
			while (found.empty() && GetTickCount() < until && !s_quit)
			{
				for (const room::Found &r : room::lan_find(n.port, 700)) if (r.game == G.key && found.empty()) found = r.address;
				pump();
			}
			if (found.empty())
			{
				room::log("local network: no master's game of %s answered on UDP port %d within 20 seconds - this game runs by itself", G.key, n.port);
				n.mode = 0;
			}
			else { n.address = found; room::log("local network: the master's game of %s is at %s", G.key, found.c_str()); }
		}
		std::string err;
		m.link.one_choice = n.room_mode == 1 && n.fair_pick;
		m.link.voice = n.room_mode != 0;
		if (n.mode && m.link.start(n.mode == 1, n.address, n.port, err))
		{
			m.link.room_cabinets = n.cabinets;
			m.link.player_name = n.name;
			int cabinet = n.mode == 1 ? 1 : n.cabinet;
			if (n.mode == 2)
			{
				// the host gives the cabinet number and the room's size (up to fifteen seconds; the window answers meanwhile)
				say("Connecting to the host's game...");
				const DWORD until = GetTickCount() + 15000;
				while (!m.link.assigned_cabinet() && GetTickCount() < until && !s_quit) { m.link.poll(); pump(); Sleep(30); }
				if (m.link.assigned_cabinet()) { if (n.room_mode) cabinet = m.link.assigned_cabinet(); }
				else room::log("link: the host's game at %s:%d has not answered within 15 seconds - this game starts anyway and keeps trying", n.address.c_str(), n.port);
			}
			link_unit = cabinet;
			room::log("link: %s starts as car %d (%s)", version.c_str(), cabinet, cabinet == 1 ? "master" : "slave");
			if (n.mode == 1)
			{
				room::Found me;
				me.game = G.key; me.port = n.port; me.cabinets = n.cabinets; me.players = 1; me.name = n.name;
				const bool locked = !reach::code_of(n.room_public).empty();   // (a private room: found by nobody)
				m.link.lan_question = room::kLanQuestion;
				m.link.lan_reply = locked ? std::string() : room::lan_answer(me.game, me.port, me.cabinets, me.players, me.name);
				const bool upnp = n.upnp && n.room_public.empty() && (n.room_mode != 0 || !s_arg(a, "--link").empty());
				room_announce_start(me, upnp, locked ? "" : n.lobby, exe_relative("recomp.log"), version);
			}
		}
		else if (n.mode) MessageBoxA(nullptr, ("Linked play is off: " + err + ".").c_str(), game_name, MB_ICONWARNING);
	}

	// the save; the launcher's DIP switches go in before each start, its game and coin options (Game page,
	// [adjustments_calspeed]) into the save's CMOS - with a link the unit number is the cabinet's, without one the
	// launcher's (or the save's). A first start has no record yet: the game makes it, the options go in at the next (Rush:
	// the clean, calibrated save goes in before the start, default_rush_nvram.h, and the wheel test is left out).
	m.inputs.dips = G.dsw;
	const bool had_save = m.load_nvram(nv_dir);
	if (G.r2049()) rush2049_nvram::prepare(m.cmos_words(), m.is_se());
	else if (G.rush()) { rush_nvram::prepare(m.cmos_words(), m.is_rock()); m.skip_wheel_test = S.fast_boot; }
	auto apply_options = [&]() {
		auto get = [&, link_unit](const char *key, int &v) {
			if (link_unit && std::strcmp(key, "link_unit") == 0) { v = link_unit; return true; }
			if (link_unit && std::strcmp(key, "link_number") == 0) { v = std::min(link_unit, 4) - 1; return true; }   // (CART Fury: GAME LINK NUMBER)
			if (link_unit && G.r2049() && std::strcmp(key, "cabinet") == 0) { v = link_unit - 1; return true; }   // (Rush 2049: GAME OPTIONS' cabinet number)
			auto it = G.adjustments.find(key);
			if (it == G.adjustments.end()) return false;
			v = it->second;
			return true;
		};
		// (CART Fury: when the game has read its save, which may be the disk's copy: Seattle::hook_fury_save)
		if (G.fury()) { m.fury_adjust = [get](uint32_t (&v)[cartfury_options::kCount + 1], bool first) { cartfury_options::apply(v, first, get); }; return true; }
		if (G.r2049()) return rush2049_options::apply(m.cmos_words(), m.is_se(), get);
		return G.rush() ? rush_options::apply(m.cmos_words(), m.is_rock(), get) : calspeed_options::apply(m.cmos_words(), get);
	};
	// (Rush: the cabinet's place is its car's colour, given to the game when it asks: Seattle::link_node)
	if (link_unit && G.rush() && !G.r2049()) m.link_node = link_unit - 1;
	// (View 3 on the car selection takes another colour - Game page, [game] rush_colour_pick - on a cabinet of its own only)
	m.colour_pick = !link_unit && (G.game == kGameRock ? S.rock_colour_pick : S.rush_colour_pick);
	if (std::string v = s_arg(a, "--colour-pick"); !v.empty()) m.colour_pick = v != "0";
	// (without a save the memory is all zeros, whose record passes for a good one: apply_options' answer does not tell)
	const bool link_first = (!apply_options() || !had_save) && link_unit && G.game == kGameCalspeed;
	if (link_unit) m.set_serial(uint32_t(link_unit));   // (each cabinet its own Ethernet address: Seattle::serial_offset)
	m.reset();
	if (s_quit) return 0;

	// The power-up: the boot ROM and the game test the board, load the program and the sound system from the disk and
	// calibrate the wheel (about 25 seconds of grey test screens). With "hide the power-up tests" (the other games'
	// setting) they run at full speed behind the loading picture until the first picture of the game with colour in it.
	// With the GPU renderer the board's own rasteriser draws nothing once the game runs (the pixels still counted for the
	// chip's timing, voodoo1_device::set_software_raster): the picture comes from the GPU, and the CPU's time goes to the
	// game. Not before: the power-up tests read the chip's pictures back (without them the game takes another way, frame
	// 145), so it draws until the game's first picture with colour in it. (--software-raster 1: always, tests)
	int frame = 0;   // (the main loop's)
	const bool keep_raster = !video || s_arg(a, "--software-raster") == "1";
	bool raster_on = true;
	int raster_from = 600;   // (the power-up's first pictures may have colour too: the game's are looked for after these)
	auto raster_check = [&]() {
		if (raster_on && !keep_raster && s_up(m)) { raster_on = false; m.voodoo().set_software_raster(false); }
	};
	auto power_up = [&]() {
		raster_on = true;
		raster_from = frame + 600;
		m.voodoo().set_software_raster(true);
		if (!(S.fast_boot && script_events.empty() && shot.empty())) return;
		say((std::string("Starting ") + G.name + "...").c_str());
		for (int f = 0; f < 4000 && !s_quit; f++)
		{
			m.run_frame();
			if (f % 30 == 0) pump();
			if (f > 600 && s_up(m)) { raster_check(); break; }
		}
	};
	power_up();
	// (a first start with a link: the game has made its save by now, the car number goes in and it starts anew. Before, the
	// number went in at the next start only, and whoever played the game for the first time in a room raced alone.)
	if (link_first && !s_quit)
	{
		make_dirs(nv_dir);
		m.save_nvram(nv_dir);
		m.load_nvram(nv_dir);
		if (apply_options()) { room::log("link: a first start - the car number is in the save now, the game starts anew"); m.reset(); power_up(); }
		else room::log("link: the save has no game options yet (first start) - the car number goes in at the next start");
	}
	// (an online room's start, main_win.cpp's room_start_tick: the loading picture stays until the selection stands)
	if (S.network.room_mode && S.network.auto_start && m.link.active() && shot.empty()) say("GAME STARTING - GET READY");
	else splash.hide();
	if (s_quit) return 0;

	// The options menu over the game, as the other games: OpenGL draws it with each present, Vulkan gets its triangles and
	// draws them into its own window picture (IVideoBackend::set_menu). Otherwise (the CPU's picture) the pause shows it in
	// a window of its own.
	GameMenu menu;
	// (testing, as the V-Unit games: --window-shot <png> --window-shot-at <frame> saves the window as it is shown, with what
	// is drawn over the game's picture, read from the OpenGL back buffer right before the swap)
	static const std::string wshot = s_arg(a, "--window-shot");
	static const int wshot_at = std::atoi(s_arg(a, "--window-shot-at").c_str());
	static bool wshot_now = false;
	if (video && shot.empty() && video->set_overlay([&menu] {
		    menu.render();
		    if (!wshot_now) return;
		    wshot_now = false;
		    GLint vpv[4] = {}; glGetIntegerv(GL_VIEWPORT, vpv);
		    const int w = vpv[2], h = vpv[3];
		    std::vector<uint8_t> px(size_t(w) * h * 4), flip(px.size());
		    glPixelStorei(GL_PACK_ALIGNMENT, 4);
		    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
		    for (int y = 0; y < h; y++) std::memcpy(&flip[size_t(y) * w * 4], &px[size_t(h - 1 - y) * w * 4], size_t(w) * 4);
		    for (size_t i = 3; i < flip.size(); i += 4) flip[i] = 255;
		    png_write_rgba(wshot, w, h, flip.data());
	    }))
	{
		if (menu.init(hwnd, S, ini, hub, controls)) s_menu = &menu;
		else video->set_overlay(nullptr);
	}
	else if (video && shot.empty() && video->menu_supported() && menu.init(hwnd, S, ini, hub, controls, video.get())) s_menu = &menu;
	// The bezel (video/bezel.h, VideoSettings::bezel_*), as the other games show it: drawn by the OpenGL or Vulkan
	// backend where the window is wider than the picture, when its screen has the picture's shape.
	std::string bezel_shown = "-";
	auto load_bezel = [&]() {
		const std::string &file = G.bezel;
		if (!video || file == bezel_shown) return;
		bezel_shown = file;
		Bezel b;
		std::string why;
		const bool ok = !file.empty() && vopt.keep_aspect && bezel_load(bezel_path(file), b, &why);
		if (ok && !bezel_fits(b.screen_aspect(), vopt.aspect)) why = "its screen is " + bezel_shape(b.screen_aspect()) + ", the picture " + bezel_shape(vopt.aspect);
		const bool show = ok && why.empty();
		if (!file.empty() && !show)
			if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s bezel %s not shown: %s\n", version.c_str(), file.c_str(), why.empty() ? "the picture fills the window (stretch)" : why.c_str()); std::fclose(f); }
		video->set_bezel(show ? &b : nullptr);
	};
	load_bezel();
	// what the menu changed, at once: the aspect and its margin (the game's projection and the GPU's pages), the internal
	// resolution, LOD, the bezel
	auto apply_live = [&]() {
		m.no_lod = S.video.no_lod;
		m.rush_solid_first = G.game == kGameRock ? S.rock_solid_first : S.rush_solid_first;
		m.set_music_level(S.audio.music_level);
		m.rush_view_lamps = G.game == kGameRock ? S.rock_view_lamps : S.rush_view_lamps;
		m.rush_full_announcer = S.rush_full_announcer;
		m.set_rush_announcer_level(G.game == kGameRock ? S.rock_announcer_level : S.rush_announcer_level);
		m.draw_distance = std::max(1.0f, float(S.video.draw_distance) / 100.0f);
		m.distance_fade = S.video.distance_fade;
		load_bezel();
		if (!video) return;
		VideoOptions o = video_options();
		o.scale = render_scale(S.video, o.wide_margin, G.r2049() ? 480 : 400, o.page_cols);
		if (std::memcmp(&o, &vopt, sizeof(o)) != 0) { vopt = o; video->set_options(vopt); }
		m.set_wide_columns(vopt.wide_margin);
		vgpu.set_margin(vopt.wide_margin);
		vgpu.set_hud_spread(hud_spread());
		vgpu.set_smooth(S.video.no_dither);
		vgpu.set_upscaled(vopt.scale > 1);
	};

	// controls, force feedback, sound
	hub.shutdown();
	hub.init(hwnd, S.controls.ignore_devices, S.controls.allow_duplicate_devices, S.controls.sdl_gamepads, S.controls.known_pads);
	controls.ffb_start(hwnd);
	game_log::start(version, S, video ? video->name() : "CPU", s_hidden || !shot.empty());
	if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s force feedback: %s\n", version.c_str(), controls.ffb_status().c_str()); std::fclose(f); }
	AudioOut audio;
	bool surround_on = S.audio.surround && G.rush();
	const bool audio_ok = S.audio.enabled && audio.start(surround_on);
	auto log_surround = [&]() {
		if (FILE *f = surround_on && audio_ok ? std::fopen(exe_relative("recomp.log").c_str(), "a") : nullptr) { std::fprintf(f, "%s surround: %s\n", version.c_str(), audio.surround_note()); std::fclose(f); }
	};
	log_surround();
	audio.set_volume(float(S.audio.volume) / 100.0f);
	audio.set_latency_ms(S.audio.latency_ms);
	// The pace with VSync (18 Dec 2026, the user: "können wir das Spiel nicht auf 60 Hertz machen ... es ist so nah dran"):
	// the board runs at 60.39 Hz, a 60 Hz display a little slower. Paced by the board's clock the swap held the loop back
	// at every refresh the clock was ahead of, and the pictures came 10 and 22 ms apart in turn. With VSync on and a
	// display within 1.5 % of the board's rate, one game frame per refresh and the buffer swap is the pace: every picture
	// shown for one refresh, the game 0.6 % slower at 60 Hz (0.7 % at 59.94), the sound played at the same factor. Not
	// on other displays (120, 144 Hz: the board's clock as before), not when the swap turns out not to wait (VSync forced
	// off in the driver, variable refresh): then the clock paces again. Test pictures (--shot without --frames) stay unpaced.
	// (the board's rate is the one the game sets in the Voodoo's video registers, 57 Hz before: decided at every frame,
	// noted in recomp.log when it changes)
	struct AfterPause { int frame = -1; double dry = 0, machine = 0, present = 0, t0 = 0, longest = 0; int late = 0; } after_pause;
	double sync_speed = 1.0, display_hz = 0.0, sync_done = 0, span_t0 = 0;
	bool sync_on = false, sync_clock = false;
	int sync_fast = 0, span_n = 0;   // (the check that the swap waits, from the moment the swap paces)
	bool pace_display = false;
	// (Vulkan paced by the display: the refreshes each picture of the race stayed up, from the moments they went up)
	std::array<uint32_t, 5> race_shown{};
	double last_shown = 0;
	if (video && S.video.vsync)
	{
		MONITORINFOEXW mi{}; mi.cbSize = sizeof(mi);
		DEVMODEW dm{}; dm.dmSize = sizeof(dm);
		if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
		{
			display_hz = double(dm.dmDisplayFrequency);
			if (dm.dmDisplayFrequency % 60 == 59) display_hz = (display_hz + 1.0) * 1000.0 / 1001.0;   // 59 = the NTSC rate 59.94
		}
	}
	auto update_sync = [&]() {
		const double speed = display_hz / m.refresh_hz();
		// (not in the power-up: its grey test screens and the loading picture are not presented at every frame)
		const bool on = display_hz > 0 && !sync_clock && !raster_on && speed > 0.985 && speed < 1.015;
		if (on != sync_on)
			if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
			{
				std::fprintf(f, "%s pace: display %.2f Hz, the board %.2f Hz - %s\n", version.c_str(), display_hz, m.refresh_hz(),
				             on ? "one game frame per refresh (paced by the buffer swap)" : "the board's clock");
				std::fclose(f);
			}
		if (on && !sync_on) { sync_done = 0; sync_fast = 0; span_n = 0; }
		if (on != sync_on && video) pace_display = video->set_pace_by_display(on);   // (Vulkan: one frame per refresh, evenly)
		sync_on = on;
		sync_speed = on ? speed : 1.0;
	};
	// The Rush games' four or five speakers go through the mixer (audio/surround.h; Audio page), California Speed's two as
	// they come. mixer_settings: at the start and after the pause menu, whose other output opens the device anew.
	surround::Mixer mixer;
	static_assert(AudioSettings::kSpeakers == surround::ROLES);
	auto mixer_settings = [&]() {
		if (audio_ok && G.rush() && S.audio.surround != surround_on)
		{
			surround_on = S.audio.surround;
			audio.stop();
			audio.start(surround_on);
			log_surround();
		}
		surround::Settings ms;
		ms.surround = audio.channels() == 6;
		ms.lfe = S.audio.surround_lfe;
		ms.sub_lowpass = S.audio.woofer_lowpass;
		for (int i = 0; i < surround::ROLES; i++) { ms.level[i] = S.audio.mix_level[i]; ms.position[i] = S.audio.mix_position[i]; }
		mixer.configure(m.audio_layout(), ms);
	};
	mixer_settings();
	if (audio_ok && G.rush())
		m.on_audio_n = [&audio, &sync_speed, &mixer](const int16_t *s, int channels, int frames, double rate) {
			audio.push_frames(mixer.mix(s, channels, frames, rate), mixer.out_channels(), frames, rate * sync_speed);
		};
	else if (audio_ok) m.on_audio = [&audio, &sync_speed](const int16_t *lr, int frames, double rate) { audio.push_stereo(lr, frames, rate * sync_speed); };
	// the cabinet's lamps for MameHooker / Hook Of The Reaper (Outputs page); the game's name is MAME's (calspeed, sfrush, sfrushrk) unless one is set
	const int lamps = G.rush() ? 16 : 8;
	const int lamp_game = game_of_version(S.version);
	static const SOutputNames out_names(lamps, lamp_game);
	Outputs outputs;
	auto outputs_start = [&]() {
		OutputSettings oc = S.outputs;
		if (oc.game_name.empty() || oc.game_name == "crusnusa") oc.game_name = G.set;
		if (oc.mode != OutputMode::Off) outputs.start(oc, out_names.ptr.data(), out_names.ptr.size());
	};
	outputs_start();
	std::vector<long> out_values;

	LARGE_INTEGER qf;
	QueryPerformanceFrequency(&qf);
	auto now_sec = [&]() { LARGE_INTEGER n; QueryPerformanceCounter(&n); return double(n.QuadPart) / double(qf.QuadPart); };
	auto wait_until = [&](double until) {
		for (;;)
		{
			const double left = until - now_sec();
			if (left <= 0) return;
			if (left > 0.002) Sleep(DWORD((left - 0.0015) * 1000.0)); else YieldProcessor();
		}
	};
	const bool unpaced = !shot.empty() && end_frames == 0;   // (a picture for a test: as fast as it goes; with --frames at the game's pace, as a linked test needs)
	double next = now_sec();
	SScript sc;
	MachineInputs mi;
	double attract_heavy = 0;   // (the attract mode's rate, below: frames too long for it, how long it stays halved and until when)
	int attract_hold = 1800, attract_half_until = 0, attract_halves = 0;
	uint64_t attract_tri = 0;
	double t_machine = 0, t_present = 0, t_present_last = 0;   // (recomp.log at the end: the seconds in the machine and in the present)
	// (recomp.log at the end: the frames in a race by their time in the machine and in the whole loop, in milliseconds -
	// a frame longer than the board's 16.6 ms is a picture shown twice)
	std::array<uint32_t, 8> race_machine_ms{}, race_loop_ms{};
	double race_machine_max = 0, race_loop_max = 0, t_loop = now_sec();
	struct { int frames = 0, late = 0, machine = 0; double longest = 0; } menus;   // (outside the race, from the first ten seconds on: over 21 ms, of these the machine)
	uint32_t race_slow_core = 0;   // (race frames that ended on one of the processor's slower cores: cpu_cores.h)
	// (and the display's refreshes between two presents in the race, from the compositor's count: 1 = every picture shown
	// for one refresh; 0 = a picture replaced before it was shown, 2 and more = a picture held - a visible hitch)
	std::array<uint32_t, 5> race_refreshes{};
	// (and the frames from one game picture to the next: 1 = a new picture every frame)
	std::array<uint32_t, 4> race_picture_frames{};
	int race_picture_at = -1;
	uint64_t race_fills = 0;
	long long last_refresh = -1;
	auto refresh_now = []() -> long long {
		DWM_TIMING_INFO ti{};
		ti.cbSize = sizeof(ti);
		if (FAILED(DwmGetCompositionTimingInfo(nullptr, &ti)) || !ti.qpcRefreshPeriod) return -1;
		LARGE_INTEGER q; QueryPerformanceCounter(&q);
		const long long since = q.QuadPart - (long long)ti.qpcVBlank, per = (long long)ti.qpcRefreshPeriod;
		return (long long)ti.cRefresh + (since >= 0 ? since / per : -((-since + per - 1) / per));
	};
	auto ms_bin = [](double ms) { return ms < 4 ? 0 : ms < 8 ? 1 : ms < 12 ? 2 : ms < 16.6 ? 3 : ms < 20 ? 4 : ms < 25 ? 5 : ms < 33.3 ? 6 : 7; };
	const double t_start = now_sec();
	SeattleTelemetry telemetry;   // the car's state for the force feedback's own effects (Modern)
	Telemetry tele;
	VoodooGpu::Stats prof_stats;   // (--perf: the renderer's counters at the frame before)
	while (!s_quit)
	{
		FrameRec rec;
		const double pr_top = prof.on ? perf_now_ms() : 0.0;
		pump();
		if (prof.on) rec.msg = float(perf_now_ms() - pr_top);
		if (s_toggle_fs)
		{
			s_toggle_fs = false;
			mode = mode == WindowMode::Fullscreen ? WindowMode::Window : WindowMode::Fullscreen;
			s_window_mode(hwnd, S.video, mode);
		}
		if (s_resized && video && s_w > 0 && s_h > 0)
		{
			// (another window size: the backend's, and the supersampling's scale may change with the height)
			s_resized = false;
			video->resize(s_w, s_h);
			if (s_h != g_view_h) { g_view_h = s_h; apply_live(); }
		}
		frame++;
		hide_pointer_over(hwnd);
		if (!wshot.empty() && frame == wshot_at) wshot_now = true;
		// (with a script only the script plays: the devices attached do not take part in a test)
		const double pr_in = prof.on ? perf_now_ms() : 0.0;
		if (script_events.empty())
		{
			controls.choice = m.wheel_choice();   // (a selection screen: keys and d-pad one entry a press, input/wheel_steps.h)
			controls.update(mi, GetForegroundWindow() == hwnd);
			controls.choice = WheelChoice{};
		}
		if (prof.on) rec.input = float(perf_now_ms() - pr_in);
		// The pause (the "pause" action, P by default): the machine stands still, no sound, no force, and the settings show
		// in their own window over the game's last picture. Back to the attract mode: the board starts again from its save.
		{
			// (testing: --pause-at <frame> opens it, --pause-do continue|attract|exit chooses, --pause-shot <png> saves the
			// menu's picture)
			static bool pause_held = true;
			static const int pause_at = s_arg(a, "--pause-at").empty() ? 0 : std::atoi(s_arg(a, "--pause-at").c_str());
			const bool ph = script_events.empty() && controls.action_active("pause");
			if ((ph && !pause_held) || frame == pause_at)
			{
				audio.clear();
				controls.ffb_update(0, nullptr);
				GameMenu::Action act = GameMenu::Action::Continue;
				const OutputSettings outputs_before = S.outputs;
				if (menu.available())
				{
					// OpenGL and Vulkan: the menu over the game's last picture, drawn by the backend with each present
					menu.open();
					SetCursor(LoadCursor(nullptr, IDC_ARROW));
					static const std::string pause_do = s_arg(a, "--pause-do");
					static const int pause_for = s_arg(a, "--pause-for").empty() ? 120 : std::atoi(s_arg(a, "--pause-for").c_str());   // (menu frames)
					static const int shot_for = s_arg(a, "--pause-shot-for").empty() ? 60 : std::atoi(s_arg(a, "--pause-shot-for").c_str());   // (the menu's picture number --pause-shot saves)
					bool held = true;
					for (int n = 1; !s_quit; n++)
					{
						pump();
						MachineInputs pin;
						controls.update(pin, GetForegroundWindow() == hwnd);
						const bool p2 = controls.action_active("pause");
						act = menu.frame();
						if (act == GameMenu::Action::None && !menu.capturing() && p2 && !held) menu.leave();
						if (!pause_do.empty() && n == pause_for) act = pause_do == "attract" ? GameMenu::Action::Attract : pause_do == "exit" ? GameMenu::Action::Exit : GameMenu::Action::Continue;
						held = p2;
						apply_live();
						if (n == shot_for && !s_arg(a, "--pause-shot").empty())
						{
							// (the window as presented, with the menu, where the backend can read it: Vulkan)
							std::vector<uint32_t> wpx;
							int ww = 0, wh = 0;
							video->present(m.frame_w(), m.frame_h());
							if (video->read_window(wpx, ww, wh)) png_write_rgba(s_arg(a, "--pause-shot"), ww, wh, reinterpret_cast<const uint8_t *>(wpx.data()));
							else s_save_png(m, s_arg(a, "--pause-shot"), video.get(), vopt.scale, vopt.wide_margin);
						}
						if (act != GameMenu::Action::None) break;
						video->present(m.frame_w(), m.frame_h());
						if (!S.video.vsync) Sleep(10);
					}
					menu.close();
					if (s_quit) act = GameMenu::Action::Exit;
				}
				else
				{
					// the CPU's picture: the same pages in a window of their own, over the picture as shown
					PauseBackdrop bg;
					std::vector<uint32_t> px;
					int bw = 0, bh = 0;
					if (video && video->read_display(px, bw, bh))
					{
						bg.width = bw; bg.height = std::min(bh, m.frame_h() * vopt.scale);
						bg.rgba.resize(size_t(bg.width) * bg.height * 4);
						for (int y = 0; y < bg.height; y++)
							for (int x = 0; x < bg.width; x++)
							{
								const uint32_t c = px[size_t(y) * bw + x];
								uint8_t *o = &bg.rgba[(size_t(y) * bg.width + x) * 4];
								o[0] = uint8_t(c); o[1] = uint8_t(c >> 8); o[2] = uint8_t(c >> 16); o[3] = 255;
							}
					}
					else
					{
						bg.width = m.frame_w(); bg.height = m.frame_h();
						bg.rgba.resize(size_t(bg.width) * bg.height * 4);
						for (int y = 0; y < bg.height; y++)
							for (int x = 0; x < bg.width; x++)
							{
								const uint32_t p = m.frame()[size_t(y) * Seattle::FRAME_STRIDE + x];
								uint8_t *o = &bg.rgba[(size_t(y) * bg.width + x) * 4];
								o[0] = uint8_t(p >> 16); o[1] = uint8_t(p >> 8); o[2] = uint8_t(p); o[3] = 255;
							}
					}
					act = pause_window_run(hwnd, S, ini, hub, controls, bg, s_arg(a, "--pause-do"), s_arg(a, "--pause-shot"));
					if (!hidden) SetForegroundWindow(hwnd);
					apply_live();
				}
				audio.set_volume(float(S.audio.volume) / 100.0f);
				audio.set_latency_ms(S.audio.latency_ms);
				mixer_settings();
				// (what the menu may have changed and the game reads only at the start: the wheel's motor, the outputs. Only
				// where that is so: the game goes on at once)
				controls.ffb_restart_if_changed(hwnd);
				if (S.outputs != outputs_before) { outputs.stop(); outputs_start(); }
				if (act == GameMenu::Action::Exit) break;
				if (act == GameMenu::Action::Attract)
				{
					make_dirs(nv_dir);
					m.save_nvram(nv_dir);
					m.load_nvram(nv_dir);
					apply_options();
					m.reset();
					power_up();
					splash.hide();
					audio.clear();   // (the power-up ran ahead behind the loading picture: its sound, seconds of it, is not played after it)
				}
				if (video && act == GameMenu::Action::Continue) video->wake_gpu();
				next = now_sec();
				after_pause = {frame, audio.dry_ms(), t_machine, t_present, next};
				controls.update(mi, GetForegroundWindow() == hwnd);
			}
			pause_held = ph || controls.action_active("pause");
		}
		// (testing: --no-lod-from <frame> switches full detail on at that frame, for pictures of the same moment)
		{
			static const int no_lod_from = s_arg(a, "--no-lod-from").empty() ? 0 : std::atoi(s_arg(a, "--no-lod-from").c_str());
			if (no_lod_from > 0 && frame == no_lod_from) m.no_lod = true;
		}
		{
			// (what this program knows of the game: the power-up's screens are over when the game's first coloured picture
			// has been seen - raster_check -, and the phases below the track selection's 4 are the attract mode's: 0 and 1
			// in the attract mode, 3 for a moment after START, measured 23 Dec 2026)
			const RoomStart rs = room_start_tick(m.link, S.network, (!raster_on || (keep_raster && frame > raster_from && s_up(m))) && m.in_attract());
			if (rs.give_up) { g_room_end_reason = S.network.room_mode == 1 ? 3 : 2; s_quit = true; }
			SScript pressed = sc;
			pressed.system |= uint16_t((rs.coin ? 1 : 0) | (rs.start && !G.rush() ? 4 : 0));
			if (rs.start && G.rush()) pressed.analog[G.r2049() ? 2 : 4] = 0xff;   // (started with the gas)
			if (G.r2049())
			{
				// (the dashboard's keypad: a Team Rush driver's number, codes)
				uint16_t keypad = 0x0fff;
				static const struct { const char *id; uint16_t bit; } keys[] = {
					{"keypad1", 0x200}, {"keypad2", 0x400}, {"keypad3", 0x800}, {"keypad4", 0x040}, {"keypad5", 0x080}, {"keypad6", 0x100},
					{"keypad7", 0x008}, {"keypad8", 0x010}, {"keypad9", 0x020}, {"keypad_star", 0x001}, {"keypad0", 0x002}, {"keypad_hash", 0x004}};
				if (script_events.empty())
					for (const auto &k : keys) if (controls.action_active(k.id)) keypad &= uint16_t(~k.bit);
				s_map_inputs_2049(mi, pressed, m.in_attract(), keypad, m.inputs);
			}
			else if (G.rush())
			{
				s_map_inputs_rush(mi, pressed, m.in_attract(), m.inputs);
				// (testing: --autopilot drives, as calspeed_headless's; --menu-wheel its wheel at the selections, 0 to 255: 16
				// takes the first track; machine/rush_pilot.h)
				static const bool autopilot = a.find("--autopilot") != std::string::npos;
				static RushPilot pilot;
				if (static const std::string wheel = s_arg(a, "--menu-wheel"); !wheel.empty()) pilot.menu_wheel = uint8_t(std::atoi(wheel.c_str()));
				if (autopilot && frame > 700) pilot.step(m);
			}
			else
			{
				// (testing: --autopilot, as calspeed_headless's; machine/calspeed_pilot.h. After the power-up, and no input at all
				// before: a pressed button there ends the wheel test before the game has seen the wheel move)
				static const bool autopilot = a.find("--autopilot") != std::string::npos;
				static CalspeedPilot pilot;
				if (!autopilot) s_map_inputs(mi, pressed, G.fury(), m.inputs);
				else if (frame > 1700) pilot.step(m, -1);
			}
			if (!rs.start)
			{
				uint8_t &gas = m.inputs.analog[G.r2049() ? 2 : G.rush() ? 4 : 1], &wheel = m.inputs.analog[G.rush() ? 7 : 0];
				bool st = !(m.inputs.system & 4);
				room_pick_tick(m.link, S.network, m.wheel_choice(), rs.hide, wheel, gas, st);
				if (!st) m.inputs.system |= 4;
			}
			static bool room_muted = false;
			if (rs.hide && !room_muted) { room_muted = true; audio.set_volume(0.0f); }
			if (rs.hide && splash.shown()) splash.set_caption(rs.caption);
			if (!rs.hide && room_muted)
			{
				room_muted = false;
				audio.clear();
				audio.set_volume(float(S.audio.volume) / 100.0f);
				splash.hide();
				if (!s_hidden) SetForegroundWindow(hwnd);
			}
		}
		// TEST (the service menu): the board draws again - the menu's tests read the chip's pictures back as the power-up's
		// do, and with the rasteriser off the screen stayed black (the user, 18 Dec 2026: "das testmenü kommt immer noch
		// nicht ... dann schwarzes bild"). Off again once the game's colourful pictures are back (raster_check).
		{
			static bool test_held = false;
			const bool t = !(m.inputs.system & 0x0010);
			if (t && !test_held && !raster_on)
			{
				raster_on = true;
				raster_from = frame + 600;
				m.voodoo().set_software_raster(true);
			}
			test_held = t;
		}
		if (profile_to > 0 && frame == profile_from)
		{
			// (the module's code has no symbols: a sample there is named by its chunk, the function the address is in)
			sampler.name_unknown = [chunks = m.cpu().chunk_functions()](DWORD64 at) {
				auto it = std::upper_bound(chunks.begin(), chunks.end(), std::make_pair(uintptr_t(at), ~0u));
				if (it != chunks.begin() && at - (it - 1)->first < 0x200000)
				{
					char name[32]; std::snprintf(name, sizeof name, "chunk %08X", (it - 1)->second);
					return std::string(name);
				}
				HMODULE h = nullptr; char n[MAX_PATH] = "?";
				if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &h) && h) GetModuleFileNameA(h, n, MAX_PATH);
				const std::string s = n; const size_t q = s.find_last_of("\\/"); return "[" + (q == std::string::npos ? s : s.substr(q + 1)) + "]";
			};
			sampler.stacks = true;
			sampler.start();
		}
		if (profile_to > 0 && frame == profile_to)
			if (FILE *f = std::fopen(profile_out.c_str(), "w")) { sampler.stop_and_report(120, f); std::fclose(f); }
		const double t_run = now_sec();
		m.run_frame();
		const double t_run_end = now_sec();
		// (recomp.log at the end: the frames from one of the game's own pictures to its next in the race; the game clears the
		//  picture once for each, the GPU renderer's fills)
		if (!m.racing()) race_picture_at = -1;
		else if (vgpu.stats().fills != race_fills)
		{
			if (race_picture_at >= 0) race_picture_frames[size_t(std::clamp(frame - race_picture_at, 1, 4) - 1)]++;
			race_picture_at = frame;
		}
		race_fills = vgpu.stats().fills;
		t_machine += t_run_end - t_run;
		// The attract mode at a picture every frame, where this PC manages it: once six of about sixty frames with a 3D
		// picture have taken the machine longer than a refresh, it goes on for half a minute (then twice as long) with a
		// picture every second frame - the demo runs at its speed either way, and evenly. (Rush 2049's busiest places at
		// 400 % draw distance: 23 ms a picture on an i5-13600K. Not frames of loading: they draw nothing.)
		if (m.attract_half) { if (frame >= attract_half_until) m.attract_half = false; }
		else if (m.in_attract() && m.every_picture())
		{
			const uint64_t tri = vgpu.stats().triangles - attract_tri;
			attract_heavy = std::max(0.0, attract_heavy - 0.1) + ((t_run_end - t_run) * 1000.0 > 16.0 && tri > 500 ? 1.1 : 0.0);
			if (attract_heavy >= 6.0)
			{
				m.attract_half = true;
				attract_half_until = frame + attract_hold;
				attract_hold = std::min(attract_hold * 2, 60 * 60 * 10);
				attract_heavy = 0;
				attract_halves++;
			}
		}
		attract_tri = vgpu.stats().triangles;
		const bool in_race = m.racing();
		if (in_race)
		{
			const double mms = (now_sec() - t_run) * 1000.0;
			race_machine_ms[size_t(ms_bin(mms))]++;
			race_machine_max = std::max(race_machine_max, mms);
			if (cpu_cores::on_slow_core()) race_slow_core++;
		}
		if (raster_on && frame > raster_from && frame % 30 == 0) raster_check();
		// A guest whose host is gone: the game ends and says so, as the other games'
		const double pr_ffb = prof.on ? perf_now_ms() : 0.0;
		static bool had_host = false;
		if (S.network.mode == 2 && m.link.active() && !s_quit)
		{
			if (m.link.peers()) had_host = true;
			else if (had_host)
			{
				room::log("link: the host is gone - this game ends (\"Host disconnected\")");
				g_room_end_reason = 1;
				if (shot.empty() && !g_room_from_launcher) MessageBoxA(hwnd, "Host disconnected.\n\nThe host's game has ended or the connection to it was lost.", game_name, MB_ICONINFORMATION);
				s_quit = true;
			}
		}
		if (link_notice_tick(m.link, S.network, menu)) s_quit = true;
		voice_frame(S, controls, hidden, menu.available());
		// (a script's events after the frame, as the headless tool takes them: the same frame numbers mean the same)
		for (auto [it, end] = script_events.equal_range(frame); it != end; ++it) sc.apply(it->second);
		// The game's own wheel force (output mode 4, a signed byte, as the other games' wheel latch); with the Modern force
		// feedback the wheel feels the car as in the other games (src/machine/seattle_telemetry.cpp)
		const bool tele_ok = telemetry.read(m, tele);
		// (the game's byte grows towards the side the wheel is turned to - a centring force at its positive values pushes to
		// the left; the other games' latch pushes to the right at those: the board's driver inverts it, MAME's wheel_force
		// is ~byte as well. Sent as it was, the menus' and the power-up's centring threw the wheel to the stops - the user,
		// 18 Dec 2026: "ffb ist invertiert")
		// (Modern: nothing from the finish line on - the user, 19 Dec 2026: "schaltet nach rennen nicht instant ab")
		const bool ffb_off = m.race_over() && S.ffb.mode == FfbMode::Modern;
		controls.ffb_update(ffb_off ? 0 : uint8_t(m.outputs.wheel_force), tele_ok ? &tele : nullptr, false);
		s_output_values(m.outputs, out_values, lamps, lamp_game);
		outputs.update_values(out_values.data(), out_values.size());
		if (prof.on) rec.ffb = float(perf_now_ms() - pr_ffb);
		if (video)
		{
			// the race's HUD may be spread to the edges (Video page): it is up while a race runs
			vgpu.set_hud_shown(m.hud_up());
			vgpu.set_result_shown(!m.flagstaff() && !m.vegas_class() && m.race_over());
			vgpu.set_blit_hud(G.rush());
			vgpu.set_shift_hud(G.fury());
			vgpu.set_fury_tiles(G.fury());
			vgpu.set_smooth_slide(m.full_rate);
			vgpu.set_flat_screen(m.flat_screen());
			const double t_pr = now_sec();
			video->present(m.frame_w(), m.frame_h());
			t_present_last = now_sec() - t_pr;
			t_present += t_present_last;
			if (const double sh = video->last_shown(); sh > 0 && sh != last_shown)
			{
				if (in_race && last_shown > 0 && display_hz > 0) race_shown[size_t(std::clamp<long long>(std::llround((sh - last_shown) * display_hz), 0, 4))]++;
				last_shown = sh;
			}
			const long long r = refresh_now();
			if (in_race && r >= 0 && last_refresh >= 0) race_refreshes[size_t(std::clamp<long long>(r - last_refresh, 0, 4))]++;
			last_refresh = r;
		}
		else
		{
			RECT cr; GetClientRect(hwnd, &cr);
			s_present(hwnd, m, S.video.smooth_output, cr.right, cr.bottom, shown_aspect());
		}
		if (s_shot)
		{
			s_shot = false;
			CreateDirectoryA(exe_relative("screenshots").c_str(), nullptr);
			SYSTEMTIME t; GetLocalTime(&t);
			char name[96];
			std::snprintf(name, sizeof name, "screenshots/%s_%04d%02d%02d_%02d%02d%02d.png", G.key, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
			s_save_png(m, exe_relative(name), video.get(), vopt.scale, vopt.wide_margin);
		}
		if (!shot.empty() && shot_every > 0 && frame >= shot_from && frame < shot_frames && frame % shot_every == 0)
			s_save_png(m, shot + "." + std::to_string(frame) + ".png", video.get(), vopt.scale, vopt.wide_margin);
		if (!shot.empty() && frame == shot_frames)
		{
			s_save_png(m, shot, video.get(), vopt.scale, vopt.wide_margin);
			break;
		}
		if (end_frames > 0 && frame >= end_frames) break;
		if (const std::string why = m.stopped_reason(); !why.empty())
		{
			if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s STOPPED at frame %d: %s\n", version.c_str(), frame, why.c_str()); std::fclose(f); }
			if (shot.empty()) MessageBoxA(hwnd, (std::string(G.name) + " stopped: " + why + "\n\n(recomp.log beside the programs)").c_str(), game_name, MB_ICONERROR);
			break;
		}
		{
			const double tl = now_sec(), lms = (tl - t_loop) * 1000.0;
			t_loop = tl;
			if (in_race) { race_loop_ms[size_t(ms_bin(lms))]++; race_loop_max = std::max(race_loop_max, lms); }
			else if (frame > 600)
			{
				menus.frames++;
				menus.longest = std::max(menus.longest, lms);
				if (lms > 21.0) { menus.late++; if ((t_run_end - t_run) * 1000.0 > 21.0) menus.machine++; }
			}
			// (recomp.log: how the game went on after the pause menu, three seconds of it)
			if (after_pause.frame >= 0)
			{
				AfterPause &p = after_pause;
				if (frame > p.frame) { p.longest = std::max(p.longest, lms); if (lms > 21.0) p.late++; }
				if (frame == p.frame + 180)
				{
					if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
					{
						std::fprintf(f, "%s after the pause at frame %d: 180 frames in %.2f s (machine %.2f, present %.2f), %d over 21 ms, longest %.1f ms; sound without data %.0f ms, %.0f ms queued\n",
						             version.c_str(), p.frame, tl - p.t0, t_machine - p.machine, t_present - p.present, p.late, p.longest, audio.dry_ms() - p.dry, audio.latency_ms());
						std::fclose(f);
					}
					p.frame = -1;
				}
			}
		}
		const double pr_wait = prof.on ? perf_now_ms() : 0.0;
		update_sync();
		if (sync_on && !unpaced)
		{
			// paced by the swap (above): the next frame at once. Eight pictures in a row faster than three quarters of a
			// refresh, or sixty in less than 97 % of sixty refreshes: the swap does not wait, the clock paces from now on

			const double period = 1.0 / (m.refresh_hz() * sync_speed), done = now_sec();
			sync_fast = (sync_done > 0 && done - sync_done < period * 0.75) ? sync_fast + 1 : 0;
			sync_done = done;
			if (span_n == 0) span_t0 = done;
			if (++span_n > 60) { if (done - span_t0 < 60.0 * period * 0.97) sync_fast = 8; span_n = 0; }
			if (sync_fast >= 8)
			{
				sync_clock = true;
				update_sync();
				next = done;
				if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s pace: the buffer swap does not wait for the display - the board's clock paces from frame %d\n", version.c_str(), frame); std::fclose(f); }
			}
		}
		else if (!unpaced)
		{
			// the board's own rate (60.39 Hz, as the Voodoo's video registers set it): a frame every 1 / refresh_hz seconds;
			// far behind, the clock starts again
			next += 1.0 / m.refresh_hz();
			const double t = now_sec();
			if (next < t - 0.1) next = t;
			wait_until(next);
		}
		if (prof.on)
		{
			// (the frame's record: the machine's time, of it the renderer's part - "gpu feed" - and the rest as "main cpu")
			const VoodooGpu::Stats &g = vgpu.stats();
			const double now = perf_now_ms();
			rec.frame = uint32_t(frame);
			rec.dt = float(now - pr_top);
			rec.emu = float((t_run_end - t_run) * 1000.0);
			rec.feed = float(g.sink_ms - prof_stats.sink_ms);
			rec.cpu = rec.emu - rec.feed;
			rec.present = float(t_present_last * 1000.0);
			rec.wait = float(now - pr_wait);
			rec.gpu = video ? float(video->last_gpu_ms()) : -1.0f;
			if (video) for (int i = 0; i < 6; i++) rec.gpu_ph[i] = float(video->last_gpu_phase_ms(i));   // (OpenGL: the GPU's time by render phase)
			rec.quads = uint32_t(g.triangles - prof_stats.triangles);
			rec.draws = uint32_t(g.batches - prof_stats.batches);
			rec.mode = in_race ? 0x204u : 0u;   // (FrameProf's "in the race")
			rec.flips = rec.ran = 1;
			rec.refresh = uint32_t(std::max<long long>(last_refresh, 0));
			rec.t_top = pr_top;
			prof_stats = g;
			prof.add(rec);
		}
	}
	prof.finish(game_name);
	g_calltrace.close();
	if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
	{
		const mips::Mips3 &c = m.cpu();
		struct { unsigned long long used, translated, interpreted; } d = {};   // (Rush's sound CPU: another kind, of the V-Unit's)
		if (m.flagstaff()) d = {m.cage()->cpu().recomp_used_total, m.cage()->cpu().recomp_late, 0};
		else { const auto &a = m.dcs()->cpu_debug(); d = {a.recomp_used, a.jit_translated, a.jit_interpreted}; }
		std::fprintf(f, "%s ended after %d frames: %llu blocks run, %llu missing, %llu instructions interpreted, %llu blocks finished by the interpreter; sound program: %llu blocks from the module, %llu translated, %llu instructions interpreted; %.1f s, of it %.1f s in the machine, %.1f s in the present\n",
		             version.c_str(), frame, (unsigned long long)c.blocks_run, (unsigned long long)c.blocks_missing, (unsigned long long)c.insns_interpreted, (unsigned long long)c.side_exits,
		             d.used, d.translated, d.interpreted, now_sec() - t_start, t_machine, t_present);
		{
			auto line = [&](const char *what, const std::array<uint32_t, 8> &h, double mx) {
				std::fprintf(f, "%s race frames, %s: <4 ms %u, 4-8 %u, 8-12 %u, 12-16.6 %u, 16.6-20 %u, 20-25 %u, 25-33 %u, more %u; longest %.1f ms\n",
				             version.c_str(), what, h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], mx);
			};
			if (race_machine_ms[0] + race_machine_ms[1] + race_machine_ms[2] + race_machine_ms[3] + race_machine_ms[4] + race_machine_ms[5] + race_machine_ms[6] + race_machine_ms[7])
			{
				line("the machine", race_machine_ms, race_machine_max);
				if (cpu_cores::sets().mixed)
					std::fprintf(f, "%s race frames, the game's thread on a slower core at the frame's end: %u\n", version.c_str(), race_slow_core);
				if (race_picture_frames[0] + race_picture_frames[1] + race_picture_frames[2] + race_picture_frames[3])
					std::fprintf(f, "%s race frames, frames from one game picture to the next: 1: %u, 2: %u, 3: %u, 4+: %u\n", version.c_str(),
					             race_picture_frames[0], race_picture_frames[1], race_picture_frames[2], race_picture_frames[3]);
				line("the whole loop (machine, present, wait)", race_loop_ms, race_loop_max);
				DWM_TIMING_INFO ti{};
				ti.cbSize = sizeof(ti);
				const double hz = SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) && ti.rateRefresh.uiDenominator ? double(ti.rateRefresh.uiNumerator) / ti.rateRefresh.uiDenominator : 0.0;
				if (pace_display || race_shown[1] + race_shown[2] + race_shown[3])
					std::fprintf(f, "%s race frames, refreshes each picture stayed on the display (Vulkan, measured): 0: %u, 1: %u, 2: %u, 3: %u, 4+: %u\n", version.c_str(),
					             race_shown[0], race_shown[1], race_shown[2], race_shown[3], race_shown[4]);
				std::fprintf(f, "%s race frames, display refreshes between two presents: 0: %u, 1: %u, 2: %u, 3: %u, 4+: %u (display %.2f Hz, the board %.2f Hz, vsync %s, %s)\n", version.c_str(),
				             race_refreshes[0], race_refreshes[1], race_refreshes[2], race_refreshes[3], race_refreshes[4], hz, m.refresh_hz(),
				             S.video.vsync ? "on" : "off", mode == WindowMode::Fullscreen ? "fullscreen" : mode == WindowMode::Borderless ? "borderless" : "window");
			}
		}
		if (frame > 0)
		{
			const VoodooGpu::Stats &g = vgpu.stats();
			std::fprintf(f, "%s frames outside the race: %d, %d of them over 21 ms (%d by the machine), longest %.1f ms; disk image: %.0f MB read ahead in %.1f s%s\n", version.c_str(),
			             menus.frames, menus.late, menus.machine, menus.longest, read_ahead.megabytes(), read_ahead.seconds(), read_ahead.done() ? "" : ", not all of it");
			std::fprintf(f, "%s graphics: %.0f triangles and %.1f batches a frame; the attract mode went to a picture every second frame %d times\n", version.c_str(), double(g.triangles) / frame, double(g.batches) / frame, attract_halves);
		}
		std::fclose(f);
	}
	if (hub.ffb_active())
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s force feedback: %s\n", version.c_str(), hub.ffb_report().c_str()); std::fclose(f); }
	controls.ffb_stop();
	outputs.stop();
	audio.stop();
	m.on_audio = nullptr;
	m.on_audio_n = nullptr;
	make_dirs(nv_dir);
	m.save_nvram(nv_dir);
	if (video)
	{
		vgpu.texrepl.frame_end(true);
		m.voodoo().set_draw_sink(nullptr);
		m.voodoo().frame_cb = machine_frame_cb;
	}
	s_menu = nullptr;
	menu.shutdown();
	if (video) video->shutdown();
	DestroyWindow(hwnd);
	return 0;
}

// Cruis'n Exotica's game program (see main_zeus2_win.h). The machine is MAME-exact (MAME's scheduler, src/emu) and runs
// from its recompiled module, static and strict as the V-Unit games' programs do: nothing is translated or interpreted
// while the game runs. The picture: with the CPU renderer the Zeus 2 software renderer's (MAME's) through GDI, widescreen
// from its display buffer (src/video/zeus2.cpp); with OpenGL or Vulkan the same polygons drawn by the GPU at the internal
// resolution, through the V-Unit games' backends (src/video/zeus2_gpu.cpp), with their output filters and the options
// menu over the game.
#include "main_zeus2_win.h"

#include <mmsystem.h>
#include <GL/gl.h>

#include <algorithm>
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
#include "machine/midzeus2.h"
#include "net/reach.h"
#include "net/room.h"
#include "machine/zeus2_telemetry.h"
#include "profiler.h"
#include "outputs/outputs.h"
#include "outputs/lamp_names.h"
#include "platform/cpu_cores.h"
#include "platform/audio_wasapi.h"
#include "platform/monitors.h"
#include "platform/recomp_build.h"
#include "platform/cursor.h"
#include "platform/splash.h"
#include "platform/game_log.h"
#include "audio/dcs2.h"
#include "video/bezel.h"
#include "video/png_io.h"
#include "video/video_backend.h"
#include "video/zeus2_gpu.h"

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

bool z_quit = false, z_toggle_fs = false, z_shot = false, z_resized = false, z_shadow_key = false, z_hold_key = false, z_step_key = false;
int z_w = 0, z_h = 0;
GameMenu *z_menu = nullptr;   // the options menu over the game (OpenGL), while it exists
const ControlSettings *z_bindings = nullptr;   // the bindings: Esc quits only while no action has it

LRESULT CALLBACK z_wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	const bool menu_open = z_menu && z_menu->takes_input();
	if (menu_open && z_menu->message(h, m, w, l)) return 1;
	switch (m)
	{
	case WM_SETCURSOR:
		if (LOWORD(l) == HTCLIENT && !menu_open) { SetCursor(nullptr); return TRUE; }
		break;
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		if (w == VK_F11 || (w == VK_RETURN && (GetKeyState(VK_MENU) & 0x8000))) z_toggle_fs = true;
		if (w == VK_F12) z_shot = true;
		if (w == VK_F4) z_shadow_key = true;   // (the shadow style, as in the V-Unit games)
		if (w == VK_PAUSE && !(l & 0x40000000)) z_hold_key = true;   // (frame by frame, as in the V-Unit games)
		if (w == VK_F10) z_step_key = true;
		if (w == VK_ESCAPE && !menu_open && !(z_bindings && key_bound_anywhere(*z_bindings, "ESC"))) z_quit = true;   // (in the options menu Esc is "back")
		return 0;
	case WM_SYSCOMMAND:
		if ((w & 0xfff0) == SC_KEYMENU) return 0;   // (no menu on Alt)
		break;
	case WM_SIZE: z_w = LOWORD(l); z_h = HIWORD(l); z_resized = true; return 0;
	case WM_ERASEBKGND: return 1;
	case WM_CLOSE: z_quit = true; return 0;
	case WM_DESTROY: PostQuitMessage(0); return 0;
	}
	return DefWindowProcA(h, m, w, l);
}

// --hidden (tests): the window is never shown - neither here
static bool z_hidden = false;

// the window mode on the monitor chosen in the launcher (as main_win.cpp's apply_window_mode)
void z_window_mode(HWND hwnd, const VideoSettings &v, WindowMode mode)
{
	const DWORD vis = z_hidden ? 0 : WS_VISIBLE;
	const UINT show = SWP_FRAMECHANGED | (z_hidden ? SWP_NOACTIVATE : SWP_SHOWWINDOW);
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
void z_present(HWND hwnd, const MidZeus2 &m, bool smooth, int win_w, int win_h, float aspect, bool selection)
{
	if (win_w <= 0 || win_h <= 0) return;
	const int w = m.display_w(), h = m.display_h();   // (with widescreen the display buffer, its margins included)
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
	bi.bmiHeader.biWidth = m.display_stride();   // (the rows of the machine's picture as they lie: 0x00RRGGBB is BGRA)
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	SetStretchBltMode(dc, smooth ? HALFTONE : COLORONCOLOR);
	const int crop = selection ? std::max(0, (w - m.screen_w()) / 2) : 0;
	StretchDIBits(dc, x0, y0, x1 - x0, y1 - y0, crop, 0, w - 2 * crop, h, m.display_rgb(), &bi, DIB_RGB_COLORS, SRCCOPY);
	ReleaseDC(hwnd, dc);
}

// the picture as shown: the backend's (at the internal resolution) or the machine's
bool z_save_png(const MidZeus2 &m, IVideoBackend *video, const std::string &path, bool selection = false)
{
	if (video)
	{
		std::vector<uint32_t> px;
		int w = 0, h = 0;
		if (!video->read_display(px, w, h) || w <= 0 || h <= 0) return false;
		const int scale = h / 512;
		h = std::min(h, m.screen_h() * scale);
		if (selection && scale > 0 && w > m.screen_w() * scale)
		{
			const int width = m.screen_w() * scale;
			for (int y = 0; y < h; ++y)
				std::memmove(px.data() + size_t(y) * width, px.data() + size_t(y) * w + (w - width) / 2, width * sizeof(uint32_t));
			w = width;
		}
		std::vector<uint8_t> rgba(size_t(w) * h * 4);
		for (size_t i = 0; i < size_t(w) * h; i++)
		{
			const uint32_t c = px[i];
			rgba[i * 4] = uint8_t(c); rgba[i * 4 + 1] = uint8_t(c >> 8); rgba[i * 4 + 2] = uint8_t(c >> 16); rgba[i * 4 + 3] = 255;
		}
		return png_write_rgba(path, w, h, rgba.data());
	}
	const int w = m.screen_w(), h = m.screen_h();
	if (w <= 0 || h <= 0) return false;
	std::vector<uint8_t> rgba(size_t(w) * h * 4);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			const uint32_t p = m.frame_rgb()[size_t(y) * MidZeus2::FRAME_STRIDE + x];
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

std::string z_arg(const std::string &a, const char *key)
{
	size_t p = a.find(key);
	if (p == std::string::npos) return {};
	p += std::strlen(key);
	while (p < a.size() && a[p] == ' ') p++;
	if (p < a.size() && a[p] == '"') { const size_t e = a.find('"', p + 1); return a.substr(p + 1, e == std::string::npos ? e : e - p - 1); }
	const size_t e = a.find(' ', p);
	return a.substr(p, e == std::string::npos ? e : e - p);
}

// The headless tool's input script (src/main_zeus2_headless.cpp): "<frame> SYSTEM|IN1|KEYPAD <mask hex> 0|1" and
// "<frame> ANALOG1|2|3 <value>". Here for the first start's calibration and for tests (--inputs FILE).
struct ZEvent { std::string port; uint32_t mask; int value; };
std::multimap<int, ZEvent> z_parse_inputs(std::istream &in)
{
	std::multimap<int, ZEvent> ev;
	std::string line;
	while (std::getline(in, line))
	{
		std::istringstream ls(line);
		int frame; std::string port;
		if (!(ls >> frame >> port) || port[0] == '#') continue;
		ZEvent e{port, 0, 0};
		if (port.rfind("ANALOG", 0) == 0) ls >> e.value;
		else ls >> std::hex >> e.mask >> std::dec >> e.value;
		ev.emplace(frame, e);
	}
	return ev;
}
struct ZScript
{
	uint16_t system = 0, in1 = 0, keypad = 0;   // bits held down by the script
	int analog[4] = {-1, -1, -1, -1};          // -1: not set by the script
	int gear = -1;                             // (IN1 bits 8-11: one gear at a time, as the headless tool takes them)
	void apply(const ZEvent &e)
	{
		if (e.port.rfind("ANALOG", 0) == 0) { const int n = std::atoi(e.port.c_str() + 6); if (n >= 1 && n <= 3) analog[n] = e.value; return; }
		if (e.port == "IN1" && (e.mask & 0x0f00))
		{
			int g = 0;
			for (int k = 1; k <= 4; k++) if (e.mask == (0x80u << k)) g = k;
			if (e.value) gear = g; else if (gear == g) gear = 0;
			return;
		}
		uint16_t &bits = e.port == "SYSTEM" ? system : e.port == "IN1" ? in1 : keypad;
		if (e.value) bits |= uint16_t(e.mask); else bits &= uint16_t(~e.mask);
	}
};

// What a cabinet's owner does once with a new board, done here when there is no save yet: the wheel calibration
// (TEST, wheel centred, left, right, gas, brake - the extremes of what the controls hand the board, so the calibration
// fits every wheel and pedal), after which the board tests itself and starts the game. The same steps MAME's run
// takes with a fresh NVRAM; the save then holds the calibration as the game wrote it.
const char kFirstCalibration[] =
	"1000 SYSTEM 10 1\n1010 SYSTEM 10 0\n1050 ANALOG3 16\n1100 SYSTEM 10 1\n1110 SYSTEM 10 0\n1150 ANALOG3 240\n"
	"1200 SYSTEM 10 1\n1210 SYSTEM 10 0\n1250 ANALOG3 128\n1250 ANALOG2 255\n1300 SYSTEM 10 1\n1310 SYSTEM 10 0\n"
	"1350 ANALOG2 0\n1350 ANALOG1 255\n1400 SYSTEM 10 1\n1410 SYSTEM 10 0\n1450 ANALOG1 0\n";
constexpr int kFirstCalibrationFrames = 2400;

// whether the picture has colour in it: a tenth of its pixels clearly coloured, red or blue the strongest. The power-up's
// screens have none of that (grey and white text; the board test's squares are green).
bool z_colourful(const MidZeus2 &m)
{
	const int w = m.screen_w(), h = m.screen_h();
	if (w <= 0 || h <= 0) return false;
	int coloured = 0, n = 0;
	for (int y = 0; y < h; y += 4)
		for (int x = 0; x < w; x += 4, n++)
		{
			const uint32_t p = m.frame_rgb()[size_t(y) * MidZeus2::FRAME_STRIDE + x];
			const int r = int(p >> 16) & 0xff, g = int(p >> 8) & 0xff, b = int(p) & 0xff;
			if (std::max({r, g, b}) - std::min({r, g, b}) > 60 && g < std::max(r, b)) coloured++;
		}
	return coloured * 10 > n;
}

// The cabinet's outputs as MAME names them for crusnexo (midzeus.cpp, crusnexo_leds_w): the eight lamps, the tachometer's
// digits and LEDs, and the wheel's motor (the game's force, a signed byte, as the V-Unit games' "WHEEL MOTOR")
struct ZOutputNames
{
	std::vector<std::string> text;
	std::vector<const char *> ptr;
	ZOutputNames()
	{
		for (int i = 0; i < 8; i++) text.push_back("lamp" + std::to_string(i));
		for (int i = 0; i < 7; i++) text.push_back("digit" + std::to_string(i));
		for (int i = 0; i < 32; i++) text.push_back("led" + std::to_string(i));
		text.push_back("WHEEL MOTOR");
		// (the lamps that are known once more, under what they are on the cabinet: outputs/lamp_names.h)
		size_t n = 0;
		const LampName *named = lamp_names(kGameExotica, n);
		for (size_t i = 0; i < n; i++) text.push_back(named[i].name);
		for (auto &t : text) ptr.push_back(t.c_str());
	}
};
void z_output_values(const ZeusOutputs &o, std::vector<long> &v)
{
	v.clear();
	for (int i = 0; i < 8; i++) v.push_back((o.lamps >> i) & 1);
	for (int i = 0; i < 7; i++) v.push_back(o.digits[i]);
	for (int i = 0; i < 32; i++) v.push_back(long((o.leds >> i) & 1));
	v.push_back(long(int8_t(o.wheel_motor)));
	size_t n = 0;
	const LampName *named = lamp_names(kGameExotica, n);
	for (size_t i = 0; i < n; i++) v.push_back((o.lamps >> named[i].lamp) & 1);
}

// the shifter of the cabinet: MachineInputs' gear (Controls) to IN1 bits 8-11, active high (MidZeus2 does that)
void z_map_inputs(const MachineInputs &mi, const Controls &c, const ZScript &script, ZeusInputs &zi)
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
	low(in1, !(mi.in1 & in1bit::RADIO), 0x0002);
	low(in1, !(mi.in1 & in1bit::VIEW1), 0x0010);
	low(in1, !(mi.in1 & in1bit::VIEW2), 0x0020);
	low(in1, !(mi.in1 & in1bit::VIEW3), 0x0040);
	// (0x0080, MAME's "View 4": the cabinet has three view buttons, the lamp test knows VIEW 1-3; left released)
	uint16_t keypad = 0xffff;
	static const struct { const char *id; uint16_t bit; } keys[] = {
		{"keypad3", 0x0001}, {"keypad1", 0x0002}, {"keypad2", 0x0004}, {"keypad6", 0x0010}, {"keypad4", 0x0020},
		{"keypad5", 0x0040}, {"keypad9", 0x0100}, {"keypad7", 0x0200}, {"keypad8", 0x0400}, {"keypad_hash", 0x1000},
		{"keypad_star", 0x2000}, {"keypad0", 0x4000}};
	for (const auto &k : keys) low(keypad, c.action_active(k.id), k.bit);
	zi.system = uint16_t(sys & ~script.system);
	zi.in1 = uint16_t(in1 & ~script.in1);
	zi.keypad = uint16_t(keypad & ~script.keypad);
	zi.gear = script.gear >= 0 ? script.gear : mi.gear;
	zi.wheel = script.analog[3] >= 0 ? uint8_t(script.analog[3]) : mi.wheel;
	zi.gas = script.analog[2] >= 0 ? uint8_t(script.analog[2]) : mi.accel;
	zi.brake = script.analog[1] >= 0 ? uint8_t(script.analog[1]) : mi.brake;
}

} // namespace

int exotica_run(HINSTANCE hi, const std::string &a, Settings &S, const std::string &ini, InputHub &hub, Controls &controls)
{
	const char *const game_name = "Cruis'n Exotica";
	const std::string version = S.version_exotica, rom = exe_relative(S.rom_exotica);
	// test switches: --shot <png> --shot-frames N (a picture at frame N, then the program ends, unpaced), --frames N (end at N, at the game's pace),
	// --inputs FILE (the headless tool's input script), --nvram DIR (another save), --shot-every K (with --shot: also a
	// picture every K frames before N, <png>.<frame>.png)
	const std::string shot = z_arg(a, "--shot");
	const int shot_frames = z_arg(a, "--shot-frames").empty() ? 0 : std::atoi(z_arg(a, "--shot-frames").c_str());
	const int shot_every = z_arg(a, "--shot-every").empty() ? 0 : std::atoi(z_arg(a, "--shot-every").c_str());
	const int end_frames = z_arg(a, "--frames").empty() ? 0 : std::atoi(z_arg(a, "--frames").c_str());
	// --hidden: the window is never shown (tests: what the game program draws, with --shot, without taking the screen)
	const bool hidden = a.find("--hidden") != std::string::npos;
	z_hidden = hidden;
	std::string nv_dir = z_arg(a, "--nvram");
	if (nv_dir.empty())
	{
		// the save: a folder (the board keeps three memories, as MAME's files: nvram, m48t35, ioasic)
		nv_dir = default_nvram_for_version(version);
		if (nv_dir.size() > 3 && nv_dir.compare(nv_dir.size() - 3, 3, ".nv") == 0) nv_dir.resize(nv_dir.size() - 3);
	}
	nv_dir = exe_relative(nv_dir);
	std::multimap<int, ZEvent> script_events;
	if (const std::string f = z_arg(a, "--inputs"); !f.empty())
	{
		std::ifstream in(f);
		script_events = z_parse_inputs(in);
	}

	MidZeus2 m;
	std::string err;
	if (!m.load_roms(rom, version, err))
	{
		MessageBoxA(nullptr, ("Cruis'n Exotica needs the crusnexo.zip ROM set (MAME's), in the ROM folder:\n" + rom + "\n\n" + err).c_str(), game_name, MB_ICONERROR);
		return 1;
	}

	timeBeginPeriod(1);
	cpu_cores::before_background_work();
	WNDCLASSA wc{};
	wc.lpfnWndProc = z_wnd_proc;
	wc.hInstance = hi;
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(5));   // (assets/cruisn_launcher.rc)
	if (!wc.hIcon) wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
	wc.lpszClassName = "CruisnExotica";
	RegisterClassA(&wc);
	z_bindings = &S.controls;
	HWND hwnd = CreateWindowA("CruisnExotica", "Cruis'n Exotica (PC)", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, hi, nullptr);
	WindowMode mode = S.video.window_mode;
	z_window_mode(hwnd, S.video, mode);
	if (!hidden) ShowWindow(hwnd, SW_SHOW);
	// The renderer (Video page): OpenGL or Vulkan draw the board's polygons themselves, at the internal resolution, as for
	// the V-Unit games (Vulkan falls back to OpenGL); the CPU shows MAME's picture.
	std::unique_ptr<IVideoBackend> video;
	VideoOptions vopt = make_video_options(S.video);
	if (S.video.renderer != Renderer::Cpu)
	{
		std::string e;
		if (S.video.renderer == Renderer::Vulkan)
		{
			auto be = create_vk_backend();
			if (be && be->init(hwnd, vopt, e) && be->zeus_supported()) video = std::move(be);
			if (!video)
			{
				// (a window that failed Vulkan setup cannot take an OpenGL pixel format reliably: a fresh one)
				DestroyWindow(hwnd);
				hwnd = CreateWindowA("CruisnExotica", "Cruis'n Exotica (PC)", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, hi, nullptr);
				z_window_mode(hwnd, S.video, mode);
				if (!hidden) ShowWindow(hwnd, SW_SHOW);
			}
		}
		if (!video)
		{
			auto be = create_gl_backend();
			if (be && be->init(hwnd, vopt, e)) video = std::move(be);
			else MessageBoxA(hwnd, ("Video backend failed - the CPU shows the picture:\n" + e).c_str(), game_name, MB_ICONWARNING);
		}
		if (video)
		{
			RECT cr; GetClientRect(hwnd, &cr);
			video->resize(cr.right, cr.bottom);
			g_view_h = int(cr.bottom);
			if (const int sc = render_scale(S.video, vopt.wide_margin); sc != vopt.scale) { vopt.scale = sc; video->set_options(vopt); }
			if (!shot.empty()) std::fprintf(stderr, "video: %s, %dx\n", video->name(), vopt.scale);   // (a test's picture: which renderer drew it)
		}
	}
	Zeus2Gpu zgpu;
	auto pump = [&]() {
		MSG msg;
		while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
	};
	// the loading picture (the cabinet's marquee, from the user) over the window while the program loads
	Splash splash;
	auto say = [&](const char *text) {
		if (!shot.empty()) return;   // (a test's picture run shows none)
		if (splash.shown()) splash.set_caption(text); else splash.show(hwnd, text, false, false, true);
	};
	pump();
	say("Loading Cruis'n Exotica...");

	// both programs recompiled, from the module of this version, static and strict (as main_win.cpp's games)
	{
		RecompBuildStep step;
		step.say = [&](const std::string &t) { say(t.c_str()); pump(); };
		step.idle = [&]() { pump(); return !z_quit; };
		char path[MAX_PATH];
		GetModuleFileNameA(nullptr, path, MAX_PATH);
		std::string dir = path;
		dir = dir.substr(0, dir.find_last_of("\\/"));
		std::string rlog;
		const bool made = recomp_ensure(dir, rom, version, 0, step, rlog);
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s %s: %s\n", version.c_str(), made ? "recompiled, static" : "not started, no recompiled program", rlog.c_str()); std::fclose(f); }
		if (!made)
		{
			if (!z_quit && shot.empty())
				MessageBoxA(hwnd, ("The recompiled program of Cruis'n Exotica is missing or does not belong to this program:\n\n" + rlog +
				                   "\n\nThe folder \"modules\" comes with the package and has to stay beside the programs. Unpack the package again.").c_str(), game_name, MB_ICONERROR);
			return 1;
		}
		for (auto *c : {&m.cpu_debug().jit_enabled, &m.cpu_debug().recomp_enabled, &m.cpu_debug().jit_static, &m.cpu_debug().jit_strict}) *c = true;
		auto &d = m.dcs()->cpu_debug();
		d.jit_enabled = d.recomp_enabled = d.jit_static = d.jit_strict = true;
	}

	// The picture's shape (Video page): 4:3 is the cabinet's monitor; 16:9 and 21:9 with "real widescreen" show more of the
	// world at the sides (the 512 x 400 picture's pixels are 1.04 wider than tall: 384 x A columns for aspect A, the V-Unit
	// games' wide_margin_for), without it the picture is stretched to them; Stretch fills the window.
	// (with the GPU the backend's page has the margin; the CPU's display buffer is not needed then)
	auto hud_spread = [&]() { return S.video.hud == HudPlacement::Edges ? 1.0f : S.video.hud == HudPlacement::Quarter25 ? 0.25f : S.video.hud == HudPlacement::Half50 ? 0.5f : S.video.hud == HudPlacement::Quarter75 ? 0.75f : 0.0f; };
	m.set_display(1, video ? 0 : wide_margin_for(S.video));
	m.set_wide_cull(wide_margin_for(S.video));   // (the game's object screen test as wide as the picture)
	m.set_hud_spread(hud_spread());
	zgpu.set_margin(vopt.wide_margin);
	zgpu.set_hud_spread(hud_spread());
	// Texture export and replacement (Video page; zeus2_texrepl.h): textures/exotica/dump and textures/exotica/replace
	// beside the program. Both need the GPU renderer.
	if (video)
	{
		Zeus2TexRepl::Config tc;
		tc.dump = S.video.export_textures || a.find("--export-textures") != std::string::npos;
		tc.replace = S.video.replace_textures_exotica;
		if (std::string v = z_arg(a, "--replace-textures"); !v.empty()) tc.replace = v != "0";
		tc.mipmaps = S.video.texture_mipmaps;
		tc.budget_mb = S.video.texture_pack_mb;
		tc.dump_dir = exe_relative("textures/exotica/dump");
		tc.repl_dir = exe_relative("textures/exotica/replace");
		zgpu.texrepl.configure(tc);
		const std::string tlog = zgpu.texrepl.load(video.get());
		if (!tlog.empty()) std::fprintf(stderr, "%s\n", tlog.c_str());
		// (and in recomp.log, which a player's report holds: whether the pack was found and loaded; issue 32)
		if (tc.replace)
			if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s textures: %s\n", version.c_str(), tlog.empty() ? "no pack.ctp in textures/exotica/replace" : tlog.c_str()); std::fclose(f); }
	}
	auto shown_aspect = [&]() -> float {
		if (S.video.aspect == AspectMode::Stretch) return 0.0f;
		if (!video && m.display_w() > 2 * wide_margin_for(S.video) && wide_margin_for(S.video) > 0) return 4.0f / 3.0f * float(m.display_w()) / float(m.display_w() - 2 * wide_margin_for(S.video));
		return S.video.aspect == AspectMode::Wide169 ? 16.0f / 9.0f : S.video.aspect == AspectMode::Wide219 ? 21.0f / 9.0f : 4.0f / 3.0f;
	};

	// the save; without one, the calibration a new cabinet gets (kFirstCalibration), before the window shows the game.
	// The launcher's DIP switches and Game settings go in before each start (the operator adjustments into the save,
	// as the V-Unit games' prepare_version_nvram does).
	m.inputs.dips = S.dsw_exotica;
	// full detail at any distance (Video page, [video] no_lod; MidZeus2::apply_no_lod; --no-lod 0|1 for tests)
	m.no_lod = S.video.no_lod;
	if (std::string v = z_arg(a, "--no-lod"); !v.empty()) m.no_lod = v != "0";
	// the draw distance (Video page, [video] draw_distance, percent; MidZeus2::draw_distance; --draw-distance <percent>)
	m.draw_distance = S.video.draw_distance;
	// the car shadows (Video page, [video] shadows / shadow_strength / shadow_softness; --shadows original|modern|off), also
	// as the menu changes them (apply_live)
	if (std::string v = z_arg(a, "--shadows"); !v.empty())
		S.video.shadows = v == "off" ? ShadowMode::Off : v == "original" ? ShadowMode::Original : ShadowMode::Modern;
	auto apply_shadows = [&]() {
		m.zeus().m_shadow_mode = int(S.video.shadows);
		m.zeus().m_shadow_strength = float(S.video.shadow_strength) / 100.0f;
		m.zeus().m_shadow_soft = float(S.video.shadow_softness) / 10.0f;
	};
	apply_shadows();
	if (std::string v = z_arg(a, "--draw-distance"); !v.empty()) m.draw_distance = std::atoi(v.c_str());
	// the fade at the draw distance (Video page, [video] distance_fade; MidZeus2::distance_fade; --distance-fade 0|1)
	m.distance_fade = S.video.distance_fade;
	if (std::string v = z_arg(a, "--distance-fade"); !v.empty()) m.distance_fade = v != "0";
	// Linked cabinets (MidZeus2::link, the FireWire bus between the programs; docs/NETWORK.md): as the V-Unit games
	// (main_win.cpp) - the launcher's room, the local network's master / slave, or --link host|join, --link-address,
	// --link-port, --link-cabinet, --link-cabinets for testing. The cabinet goes into the DIP switches: Link on, Linking
	// I.D. (bits 14-15: 3 the master #1 ... 0 slave #4); a game without a link keeps the DIP page's.
	{
		Settings::Network &n = S.network;
		n.enter_room();
		if (std::string v = z_arg(a, "--link"); !v.empty()) n.mode = v == "host" ? 1 : v == "join" ? 2 : 0;
		if (std::string v = z_arg(a, "--link-room"); !v.empty()) { n.room_mode = n.mode; n.room_players = std::atoi(v.c_str()); }   // (testing: as started from an online room of that many players)
		if (std::string v = z_arg(a, "--link-address"); !v.empty()) n.address = v;
		if (std::string v = z_arg(a, "--link-port"); !v.empty()) n.port = std::atoi(v.c_str());
		if (std::string v = z_arg(a, "--link-cabinet"); !v.empty()) n.cabinet = std::clamp(std::atoi(v.c_str()), 2, 4);
		if (std::string v = z_arg(a, "--link-cabinets"); !v.empty()) n.cabinets = std::clamp(std::atoi(v.c_str()), 2, 4);
		if (std::string v = z_arg(a, "--link-smooth"); !v.empty()) n.smooth = v != "0";
		if (n.mode == 2 && (n.address.empty() || n.address == "auto"))
		{
			// a further cabinet of a local link: the master's game is looked for in the network for up to twenty seconds
			std::string found;
			const DWORD until = GetTickCount() + 20000;
			say("Looking for the first cabinet in the network...");
			while (found.empty() && GetTickCount() < until && !z_quit)
			{
				for (const room::Found &r : room::lan_find(n.port, 700)) if (r.game == "exotica" && found.empty()) found = r.address;
				pump();
			}
			if (found.empty())
			{
				room::log("local network: no master's game of exotica answered on UDP port %d within 20 seconds - this game runs by itself", n.port);
				n.mode = 0;
			}
			else { n.address = found; room::log("local network: the master's game of exotica is at %s", found.c_str()); }
		}
		std::string err;
		m.link.one_choice = n.room_mode == 1 && n.fair_pick;
		m.link.voice = n.room_mode != 0;
		if (n.mode && m.link.start(n.mode == 1, n.address, n.port, err))
		{
			m.link.room_cabinets = n.cabinets;
			m.link.player_name = n.name;
			m.link.smooth = n.smooth;   // (the master: the slaves' cars between their blocks, MidZeus2::fw_master_answer)
			int cabinet = n.mode == 1 ? 1 : n.cabinet;
			if (n.mode == 2)
			{
				// the host gives the cabinet number and the room's size (up to fifteen seconds; the window answers meanwhile)
				say("Connecting to the host's game...");
				const DWORD until = GetTickCount() + 15000;
				while (!m.link.assigned_cabinet() && GetTickCount() < until && !z_quit) { m.link.poll(); pump(); Sleep(30); }
				if (m.link.assigned_cabinet()) { if (n.room_mode) cabinet = m.link.assigned_cabinet(); }
				else room::log("link: the host's game at %s:%d has not answered within 15 seconds - this game starts anyway and keeps trying", n.address.c_str(), n.port);
			}
			m.inputs.dips = uint16_t((m.inputs.dips & ~0xe000u) | (uint16_t(4 - cabinet) << 14));
			room::log("link: %s starts as cabinet %d (%s)", version.c_str(), cabinet, cabinet == 1 ? "master" : "slave");
			if (n.mode == 1)
			{
				room::Found me;
				me.game = "exotica"; me.port = n.port; me.cabinets = n.cabinets; me.players = 1; me.name = n.name;
				const bool locked = !reach::code_of(n.room_public).empty();   // (a private room: found by nobody)
				m.link.lan_question = room::kLanQuestion;
				m.link.lan_reply = locked ? std::string() : room::lan_answer(me.game, me.port, me.cabinets, me.players, me.name);
				const bool upnp = n.upnp && n.room_public.empty() && (n.room_mode != 0 || !z_arg(a, "--link").empty());
				room_announce_start(me, upnp, locked ? "" : n.lobby, exe_relative("recomp.log"), version);
			}
		}
		else if (n.mode) MessageBoxA(nullptr, ("Linked play is off: " + err + ".").c_str(), game_name, MB_ICONWARNING);
	}
	auto apply_adjustments = [&]() { for (const auto &[n, v] : S.adjustments_exotica) m.set_adjustment(n, uint32_t(v)); };
	const bool have_save = m.load_nvram(nv_dir);
	apply_adjustments();
	m.reset();
	if (!have_save)
	{
		say("Calibrating the controls for the first start...");
		std::istringstream in(kFirstCalibration);
		const std::multimap<int, ZEvent> cal = z_parse_inputs(in);
		ZScript sc;
		for (int f = 1; f <= kFirstCalibrationFrames && !z_quit; f++)
		{
			m.run_frame();
			for (auto [it, end] = cal.equal_range(f); it != end; ++it) sc.apply(it->second);
			MachineInputs none;
			z_map_inputs(none, controls, sc, m.inputs);
			if (f % 30 == 0) pump();
		}
		make_dirs(nv_dir);
		m.save_nvram(nv_dir);
		// (from the save, as at every later start: the board starts as it does then)
		m.load_nvram(nv_dir);
		apply_adjustments();
		m.reset();
	}
	if (z_quit) return 0;

	// The power-up: the board tests its ROMs and RAM and initialises (about 25 seconds of grey test screens). With
	// "hide the power-up tests" (the V-Unit games' setting) they run at full speed behind the loading picture, until the
	// first picture of the game - the first one with colour in it (the test screens are grey, white and some green).
	// (the GPU is told what the board draws only once the game shows: the power-up behind the loading picture draws
	// nothing for it; attaching sends the texture memory as it is then)
	auto gpu_on = [&](bool on) {
		m.set_gpu(on && video ? &zgpu : nullptr);
		if (on && video) zgpu.attach(video.get());
	};
	bool room_attract = false;   // (an online room's start) the attract mode's first picture has been seen
	auto power_up = [&]() {
		room_attract = false;
		if (!(S.fast_boot && script_events.empty() && shot.empty())) return;
		gpu_on(false);
		say("Starting Cruis'n Exotica...");
		for (int f = 0; f < 4000 && !z_quit; f++)
		{
			m.run_frame();
			if (f % 30 == 0) pump();
			if (f > 300 && z_colourful(m)) { room_attract = true; break; }
		}
		gpu_on(true);
	};
	power_up();
	gpu_on(true);
	// (an online room's start, main_win.cpp's room_start_tick: the loading picture stays until the selection stands)
	if (S.network.room_mode && S.network.auto_start && m.link.active() && shot.empty()) say("GAME STARTING - GET READY");
	else splash.hide();
	bool room_wanted = S.network.room_mode && S.network.auto_start && m.link.active();
	// With the GPU renderer the board's rasteriser draws nothing while the game does not read its pictures back
	// (zeus2_device::m_draw_pixels): the picture comes from the GPU, the CPU's time goes to the game. The game reads them
	// only in the power-up's tests (frame_read, which switches the rasteriser on at once); it stays on until 600 frames
	// have gone without a read, and while TEST is held (the service menu's tests). (--software-raster 1: always, tests)
	const bool keep_raster = !video || z_arg(a, "--software-raster") == "1";
	uint64_t raster_reads = ~0ull;
	int raster_quiet = 0;
	if (z_quit) return 0;

	// The options menu over the game, as the V-Unit games: OpenGL draws it with each present, Vulkan gets its triangles and
	// draws them into its own window picture (IVideoBackend::set_menu). Otherwise (the CPU's picture) the pause shows it in
	// a window of its own.
	GameMenu menu;
	// (testing, as the V-Unit games: --window-shot <png> --window-shot-at <frame> saves the window as it is shown, with what
	// is drawn over the game's picture, read from the OpenGL back buffer right before the swap)
	static const std::string wshot = z_arg(a, "--window-shot");
	static const int wshot_at = std::atoi(z_arg(a, "--window-shot-at").c_str());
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
		if (menu.init(hwnd, S, ini, hub, controls)) z_menu = &menu;
		else video->set_overlay(nullptr);
	}
	else if (video && shot.empty() && video->menu_supported() && menu.init(hwnd, S, ini, hub, controls, video.get())) z_menu = &menu;
	// The bezel (video/bezel.h, VideoSettings::bezel_exotica), as main_win.cpp shows it: drawn by the OpenGL or Vulkan
	// backend where the window is wider than the picture, when its screen has the picture's shape; the menu can choose another.
	std::string bezel_shown = "-";
	auto load_bezel = [&]() {
		const std::string &file = S.video.bezel_exotica;
		if (!video || file == bezel_shown) return;
		bezel_shown = file;
		Bezel b;
		std::string why;
		const bool ok = !file.empty() && vopt.keep_aspect && bezel_load(bezel_path(file), b, &why);
		if (ok && !bezel_fits(b.screen_aspect(), vopt.aspect)) why = "its screen is " + bezel_shape(b.screen_aspect()) + ", the picture " + bezel_shape(vopt.aspect);
		const bool show = ok && why.empty();
		if (!file.empty() && !show)
			if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s bezel %s not shown: %s\n", S.version.c_str(), file.c_str(), why.empty() ? "the picture fills the window (stretch)" : why.c_str()); std::fclose(f); }
		video->set_bezel(show ? &b : nullptr);
	};
	load_bezel();

	// what the menu changed, at once - the aspect and the resolution too (the user, 14 December 2026: switched in the menu,
	// they are to be seen at once). The margin goes to the game's object screen test, to the CPU's display buffer or the
	// GPU's pages, and the internal resolution follows the window as at the start (render_scale).
	bool selection = false;
	int live_margin = wide_margin_for(S.video);
	float live_aspect = vopt.aspect;      // (the race's shape; the selection screens show 4:3, below)
	bool live_keep = vopt.keep_aspect;
	auto apply_live = [&]() {
		const int margin = wide_margin_for(S.video);
		if (margin != live_margin)
		{
			live_margin = margin;
			m.set_wide_cull(margin);
			if (!video) m.set_display(1, margin);
		}
		m.set_hud_spread(hud_spread());
		apply_shadows();
		load_bezel();
		if (!video) return;
		VideoOptions o = make_video_options(S.video);
		o.scale = render_scale(S.video, o.wide_margin);
		live_aspect = o.aspect; live_keep = o.keep_aspect;
		if (selection) { o.aspect = 4.0f / 3.0f; o.keep_aspect = true; }
		if (std::memcmp(&o, &vopt, sizeof(o)) != 0) { vopt = o; video->set_options(vopt); }
		zgpu.set_margin(vopt.wide_margin);
		zgpu.set_hud_spread(hud_spread());
	};

	// controls, force feedback, sound
	hub.shutdown();
	hub.init(hwnd, S.controls.ignore_devices, S.controls.allow_duplicate_devices, S.controls.sdl_gamepads, S.controls.known_pads);
	controls.ffb_start(hwnd);
	game_log::start(version, S, video ? video->name() : "CPU", hidden || !shot.empty());
	if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s force feedback: %s\n", version.c_str(), controls.ffb_status().c_str()); std::fclose(f); }
	AudioOut audio;
	const bool audio_ok = S.audio.enabled && audio.start();
	audio.set_volume(float(S.audio.volume) / 100.0f);
	audio.set_latency_ms(S.audio.latency_ms);
	if (audio_ok) m.on_audio = [&audio](const int16_t *lr, int frames, double rate) { audio.push_stereo(lr, frames, rate); };
	// the cabinet's lamps for MameHooker / Hook Of The Reaper (Outputs page); the game's name is crusnexo unless one is set
	static const ZOutputNames out_names;
	Outputs outputs;
	auto outputs_start = [&]() {
		OutputSettings oc = S.outputs;
		if (oc.game_name.empty() || oc.game_name == "crusnusa") oc.game_name = "crusnexo";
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
	ZScript sc;
	MachineInputs mi;
	ZeusTelemetry telemetry;   // the car's state for the force feedback's own effects (Modern)
	Telemetry tele;
	int frame = 0;
	// (testing, as California Speed's: --profile <from>,<to> samples the main thread between those frames, with the callers,
	//  into --profile-out, by default profile.txt beside the program)
	SampleProfiler sampler;
	int profile_from = 0, profile_to = 0;
	std::sscanf(z_arg(a, "--profile").c_str(), "%d,%d", &profile_from, &profile_to);
	const std::string profile_out = z_arg(a, "--profile-out").empty() ? exe_relative("profile.txt") : z_arg(a, "--profile-out");
	double t_machine = 0, t_present = 0;   // (recomp.log at the end: the seconds in the machine and in the present)
	const double t_start = now_sec();
	// (and the longest frames, where the picture stood and the sound may have run dry: "frame: ms, machine, present")
	struct Stall { double ms; int frame; double machine, present; };
	std::vector<Stall> stalls;
	double t_top = 0;
	int stall_count = 0;
	auto save_shot = [&] {
		CreateDirectoryA(exe_relative("screenshots").c_str(), nullptr);
		SYSTEMTIME t; GetLocalTime(&t);
		char name[96];
		std::snprintf(name, sizeof name, "screenshots/exotica_%04d%02d%02d_%02d%02d%02d_%03d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
		z_save_png(m, video.get(), exe_relative(name), selection || m.zeus_device().m_full2d_shown);
	};
	while (!z_quit)
	{
		t_top = now_sec();
		const double machine_before = t_machine, present_before = t_present;
		pump();
		if (z_toggle_fs)
		{
			z_toggle_fs = false;
			mode = mode == WindowMode::Fullscreen ? WindowMode::Window : WindowMode::Fullscreen;
			z_window_mode(hwnd, S.video, mode);
		}
		if (z_resized && video && z_w > 0 && z_h > 0)
		{
			// (another window size: the backend's, and the supersampling's scale may change with the height)
			z_resized = false;
			video->resize(z_w, z_h);
			if (z_h != g_view_h) { g_view_h = z_h; apply_live(); }
		}
		// Frame by frame, as in the V-Unit games (main_win.cpp): the Pause key holds the game and lets it go on, F10 shows the
		// next frame and holds, F12 writes the frame on display.
		{
			static bool hold = false;
			const bool step = z_step_key;
			if (z_hold_key || (step && !hold))
			{
				hold = step || !hold;
				if (hold) { audio.clear(); controls.ffb_update(0, nullptr); }
			}
			z_hold_key = z_step_key = false;
			if (hold && !step)
			{
				if (z_shot) { z_shot = false; save_shot(); }
				if (video) video->present(m.screen_w(), m.screen_h());
				if (!video || !S.video.vsync) Sleep(10);
				next = now_sec();
				continue;
			}
		}
		frame++;
		if (!wshot.empty() && frame == wshot_at) wshot_now = true;
		// (testing: --aspect-at <frame>=<4:3|16:9|21:9>,... changes the aspect at those frames as the pause menu does)
		{
			static const std::string aspect_at = z_arg(a, "--aspect-at");
			static size_t aspect_next = 0;
			if (aspect_next < aspect_at.size())
			{
				const size_t eq = aspect_at.find('=', aspect_next), end = std::min(aspect_at.find(',', aspect_next), aspect_at.size());
				if (eq == std::string::npos || eq > end) aspect_next = aspect_at.size();
				else if (frame >= std::atoi(aspect_at.c_str() + aspect_next))
				{
					const std::string v = aspect_at.substr(eq + 1, end - eq - 1);
					S.video.aspect = v == "16:9" ? AspectMode::Wide169 : v == "21:9" ? AspectMode::Wide219 : AspectMode::Native43;
					apply_live();
					aspect_next = end + 1;
				}
			}
		}
		hide_pointer_over(hwnd);
		// (with a script only the script plays: the devices attached do not take part in a test)
		if (script_events.empty())
		{
			controls.choice = m.wheel_choice();   // (a selection screen: keys and d-pad one entry a press, input/wheel_steps.h)
			controls.update(mi, GetForegroundWindow() == hwnd);
			controls.choice = WheelChoice{};
		}
		// The pause (the "pause" action, P by default): the machine stands still, no sound, no force, and the settings show
		// in their own window over the game's last picture (as the V-Unit games' software picture has it). Back to the
		// attract mode: the board starts again from its save.
		{
			// (testing, as the V-Unit games: --pause-at <frame> opens it, --pause-do continue|attract|exit chooses,
			// --pause-shot <png> saves the menu's picture)
			static bool pause_held = true;
			static const int pause_at = z_arg(a, "--pause-at").empty() ? 0 : std::atoi(z_arg(a, "--pause-at").c_str());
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
					static const std::string pause_do = z_arg(a, "--pause-do");
					bool held = true;
					for (int n = 1; !z_quit; n++)
					{
						pump();
						MachineInputs pin;
						controls.update(pin, GetForegroundWindow() == hwnd);
						const bool p2 = controls.action_active("pause");
						act = menu.frame();
						if (act == GameMenu::Action::None && !menu.capturing() && p2 && !held) menu.leave();
						if (!pause_do.empty() && n == 120) act = pause_do == "attract" ? GameMenu::Action::Attract : pause_do == "exit" ? GameMenu::Action::Exit : GameMenu::Action::Continue;
						held = p2;
						apply_live();
						if (n == 60 && !z_arg(a, "--pause-shot").empty())
						{
							// (the window as presented, with the menu, where the backend can read it: Vulkan)
							std::vector<uint32_t> wpx;
							int ww = 0, wh = 0;
							video->present(m.screen_w(), m.screen_h());
							if (video->read_window(wpx, ww, wh)) png_write_rgba(z_arg(a, "--pause-shot"), ww, wh, reinterpret_cast<const uint8_t *>(wpx.data()));
							else z_save_png(m, video.get(), z_arg(a, "--pause-shot"));
						}
						if (act != GameMenu::Action::None) break;
						video->present(m.screen_w(), m.screen_h());
						if (!S.video.vsync) Sleep(10);
					}
					menu.close();
					if (z_quit) act = GameMenu::Action::Exit;
				}
				else
				{
					// the CPU's picture: the same pages in a window of their own, over the picture as shown
					PauseBackdrop bg;
					std::vector<uint32_t> px;
					int bw = 0, bh = 0;
					if (video && video->read_display(px, bw, bh))
					{
						bg.width = bw; bg.height = std::min(bh, m.screen_h() * vopt.scale);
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
						bg.width = m.screen_w(); bg.height = m.screen_h();
						bg.rgba.resize(size_t(bg.width) * bg.height * 4);
						for (int y = 0; y < bg.height; y++)
							for (int x = 0; x < bg.width; x++)
							{
								const uint32_t p = m.frame_rgb()[size_t(y) * MidZeus2::FRAME_STRIDE + x];
								uint8_t *o = &bg.rgba[(size_t(y) * bg.width + x) * 4];
								o[0] = uint8_t(p >> 16); o[1] = uint8_t(p >> 8); o[2] = uint8_t(p); o[3] = 255;
							}
					}
					act = pause_window_run(hwnd, S, ini, hub, controls, bg, z_arg(a, "--pause-do"), z_arg(a, "--pause-shot"));
					if (!hidden) SetForegroundWindow(hwnd);
					apply_live();
				}
				audio.set_volume(float(S.audio.volume) / 100.0f);
				audio.set_latency_ms(S.audio.latency_ms);
				if (!video) m.set_display(1, wide_margin_for(S.video));   // (the Video page's aspect, at once: the CPU's picture)
				m.set_hud_spread(hud_spread());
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
					selection = false;
					m.reset();
					raster_quiet = 0;   // (the power-up's tests again: the rasteriser on)
					say("Starting Cruis'n Exotica...");
					power_up();
					splash.hide();
					audio.clear();   // (the power-up ran ahead: its sound is not played after it)
				}
				if (video && act == GameMenu::Action::Continue) video->wake_gpu();
				next = t_top = now_sec();
				controls.update(mi, GetForegroundWindow() == hwnd);
			}
			pause_held = ph || controls.action_active("pause");
		}
		{
			// (what this program knows of the game: the power-up's screens are over when a picture has the attract mode's
			// colours, and START has been pressed when `selection` says so)
			if (!room_attract && room_wanted && frame > 300 && frame % 10 == 0 && z_colourful(m)) room_attract = true;
			const RoomStart rs = room_start_tick(m.link, S.network, room_attract && !selection && m.peek(0x78) != 1);
			if (rs.give_up) { g_room_end_reason = S.network.room_mode == 1 ? 3 : 2; z_quit = true; }
			if (!rs.hide) room_wanted = false;
			ZScript pressed = sc;
			pressed.system |= uint16_t(rs.coin ? 1 : 0);
			z_map_inputs(mi, controls, pressed, m.inputs);
			{
				bool st = !(m.inputs.system & 4);
				room_pick_tick(m.link, S.network, m.wheel_choice(), rs.hide, m.inputs.wheel, m.inputs.gas, st);
				if (!st) m.inputs.system |= 4;
				if (rs.start) m.inputs.system &= uint16_t(~4);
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
				if (!hidden) SetForegroundWindow(hwnd);
			}
		}
		// START is active low. Keep the attract drive wide and follow the
		// game's race flag through track, car and transmission selection.
		if (!(m.inputs.system & 4) && m.peek(0x78) != 1) selection = true;
		if (profile_to > 0 && frame == profile_from) { sampler.stacks = true; sampler.start(); }
		if (profile_to > 0 && frame == profile_to)
			if (FILE *f = std::fopen(profile_out.c_str(), "w")) { sampler.stop_and_report(120, f); std::fclose(f); }
		{
			zeus2_device &zd = m.zeus();
			const bool test = !(m.inputs.system & 0x0010);
			if (zd.m_frame_reads != raster_reads || test || !zd.m_gpu) { raster_reads = zd.m_frame_reads; raster_quiet = 0; }
			else if (raster_quiet < 600) raster_quiet++;
			zd.m_draw_pixels = keep_raster || raster_quiet < 600 || (room_wanted && !room_attract);   // (... and while the room's start looks for the attract mode's picture)
		}
		const double t_run = now_sec();
		m.run_frame();
		t_machine += now_sec() - t_run;
		if (m.peek(0x78) == 1) selection = false;
		// A guest whose host is gone: the game ends and says so, as the V-Unit games' (main_win.cpp)
		static bool had_host = false;
		if (S.network.mode == 2 && m.link.active() && !z_quit)
		{
			if (m.link.peers()) had_host = true;
			else if (had_host)
			{
				room::log("link: the host is gone - this game ends (\"Host disconnected\")");
				g_room_end_reason = 1;
				if (shot.empty() && !g_room_from_launcher) MessageBoxA(hwnd, "Host disconnected.\n\nThe host's game has ended or the connection to it was lost.", game_name, MB_ICONINFORMATION);
				z_quit = true;
			}
		}
		if (link_notice_tick(m.link, S.network, menu)) z_quit = true;
		voice_frame(S, controls, hidden, menu.available());
		// (a script's events after the frame, as the headless tool takes them: the same frame numbers mean the same)
		for (auto [it, end] = script_events.equal_range(frame); it != end; ++it) sc.apply(it->second);
		if (m.cpu_debug().recomp_stopped || m.dcs()->cpu_debug().recomp_stopped)
		{
			char text[256];
			std::snprintf(text, sizeof text, "The recompiled program has no code for %s CPU address %06X: the game cannot go on.",
			              m.cpu_debug().recomp_stopped ? "the main" : "the sound", m.cpu_debug().recomp_stopped ? m.cpu_debug().recomp_stop_pc : m.dcs()->cpu_debug().recomp_stop_pc);
			if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s STOPPED at frame %d: %s\n", version.c_str(), frame, text); std::fclose(f); }
			if (shot.empty()) MessageBoxA(hwnd, text, game_name, MB_ICONERROR);
			break;
		}
		// the game's own wheel force (a signed byte, as the V-Unit games' WHLCTLZ) and, in a race, the car's state: with
		// the Modern force feedback the wheel then feels the car as in the other games (src/machine/zeus2_telemetry.cpp)
		const bool tele_ok = telemetry.read(m, tele);
		controls.ffb_update(m.outputs.wheel_motor, tele_ok ? &tele : nullptr, false);
		z_output_values(m.outputs, out_values);
		outputs.update_values(out_values.data(), out_values.size());
		if (video)
		{
			zgpu.latch(m.zeus_device(), m.frame_rgb(), MidZeus2::FRAME_STRIDE, m.screen_w(), m.screen_h());
			// (and the 2D pictures over the whole screen: the attract's panels; zeus2_device::m_full2d_shown)
			const bool narrow = selection || m.zeus_device().m_full2d_shown;
			video->set_pillarbox(narrow);
			const float aspect = narrow ? 4.0f / 3.0f : live_aspect;
			const bool keep = narrow || live_keep;
			if (vopt.aspect != aspect || vopt.keep_aspect != keep)
			{
				vopt.aspect = aspect;
				vopt.keep_aspect = keep;
				video->set_options(vopt);
			}
			const double t_pr = now_sec();
			video->present(m.screen_w(), m.screen_h());
			t_present += now_sec() - t_pr;
		}
		else
		{
			RECT cr; GetClientRect(hwnd, &cr);
			z_present(hwnd, m, S.video.smooth_output, cr.right, cr.bottom, (selection || m.zeus_device().m_full2d_shown) ? 4.0f / 3.0f : shown_aspect(), selection || m.zeus_device().m_full2d_shown);
		}
		if (z_shadow_key)
		{
			// F4: the next shadow style (original, modern, off), for this run, as in the V-Unit games (main_win.cpp)
			z_shadow_key = false;
			S.video.shadows = ShadowMode((int(S.video.shadows) + 1) % 3);
			apply_shadows();
		}
		if (z_shot)
		{
			z_shot = false;
			save_shot();
		}
		if (!shot.empty() && shot_every > 0 && frame > 0 && frame < shot_frames && frame % shot_every == 0)
			z_save_png(m, video.get(), shot + "." + std::to_string(frame) + ".png", selection || m.zeus_device().m_full2d_shown);
		if (!shot.empty() && frame == shot_frames)
		{
			z_save_png(m, video.get(), shot, selection || m.zeus_device().m_full2d_shown);
			if (video) z_save_png(m, nullptr, shot + ".cpu.png");   // (a test's picture: the board's own beside it, to compare)
			break;
		}
		if (end_frames > 0 && frame >= end_frames) break;
		if (const double ms = (now_sec() - t_top) * 1000.0; ms > 40.0)
		{
			stall_count++;
			stalls.push_back({ms, frame, (t_machine - machine_before) * 1000.0, (t_present - present_before) * 1000.0});
			std::sort(stalls.begin(), stalls.end(), [](const Stall &x, const Stall &y) { return x.ms > y.ms; });
			if (stalls.size() > 8) stalls.pop_back();
		}
		if (!unpaced)
		{
			// the board's own rate (57.13 Hz): a frame every 1 / refresh_hz seconds; far behind, the clock starts again
			next += 1.0 / m.refresh_hz();
			const double t = now_sec();
			if (next < t - 0.1) next = t;
			wait_until(next);
		}
	}
	if (hub.ffb_active())
		if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s force feedback: %s\n", version.c_str(), hub.ffb_report().c_str()); std::fclose(f); }
	// (as California Speed's line, main_seattle_win.cpp: where a session's time went)
	if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a"))
	{
		std::fprintf(f, "%s ended after %d frames: %.1f s, of it %.1f s in the machine, %.1f s in the present\n", version.c_str(), frame, now_sec() - t_start, t_machine, t_present);
		std::fprintf(f, "%s frames over 40 ms: %d; sound without data %.0f ms", version.c_str(), stall_count, audio.dry_ms());
		for (const Stall &s : stalls) std::fprintf(f, "%s%d: %.0f (machine %.0f, present %.0f)", &s == &stalls[0] ? "; the longest, frame: ms: " : ", ", s.frame, s.ms, s.machine, s.present);
		std::fprintf(f, "\n");
		std::fclose(f);
	}
	controls.ffb_stop();
	outputs.stop();
	audio.stop();
	m.on_audio = nullptr;
	z_menu = nullptr;
	menu.shutdown();
	m.set_gpu(nullptr);
	if (video) { video->set_overlay(nullptr); video->shutdown(); }
	make_dirs(nv_dir);
	m.save_nvram(nv_dir);
	DestroyWindow(hwnd);
	return 0;
}

// The Linux build's windows (win32/windows.h) on SDL3: messages, keys, monitors, OpenGL contexts, Vulkan surfaces, the
// reference renderer's drawing, dialogs.
//
// A window here is a record until something draws in it: SDL makes a window for OpenGL or for Vulkan, not for either, and
// which one it is shows when the renderer asks. Windows that only receive messages never become real.
#include "window.h"

#include "base.h"
#include "win32/commdlg.h"
#include "win32/dwmapi.h"
#include "win32/shellapi.h"
#include "win32/shlobj.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

struct HWND__
{
	enum Kind { None, Plain, GL, Vulkan };
	std::string cls;
	WNDPROC proc = nullptr;
	HCURSOR cursor = nullptr;
	DWORD style = 0;
	int x = 0, y = 0, w = 0, h = 0;   // the client area as the program wants it: the place on the desktop, the size in pixels
	bool visible = false;
	LONG_PTR user = 0;
	std::string title;
	HWND owner = nullptr;
	Kind kind = None;
	SDL_Window *sdl = nullptr;
	int told_w = -1, told_h = -1;     // the size the last WM_SIZE said
	SDL_ThreadID thread = 0;
};
struct HDC__
{
	HWND wnd = nullptr;               // null: a memory device context
	SDL_Surface *to = nullptr;        // the window's canvas, or the bitmap that is selected
	int mode = COLORONCOLOR;
};

namespace {
std::vector<HWND> g_windows;
std::map<std::string, WNDCLASSA> g_classes;
std::mutex g_queue_lock;
struct Posted { MSG m; SDL_ThreadID thread; };
std::deque<Posted> g_queue;
bool g_quit = false;
int g_quit_code = 0;
std::atomic<uint8_t> g_down[256];     // 0x80 held, 1 pressed since it was last asked for
SDL_ThreadID g_ui = 0;

bool real(HWND h) { return std::find(g_windows.begin(), g_windows.end(), h) != g_windows.end(); }
HWND by_id(SDL_WindowID id) { for (HWND h : g_windows) if (h->sdl && SDL_GetWindowID(h->sdl) == id) return h; return nullptr; }

struct Display { SDL_DisplayID id; RECT rc; int hz; bool primary; std::string name; };
std::vector<Display> displays()
{
	std::vector<Display> out;
	if (!midv_sdl()) return out;
	int n = 0;
	SDL_DisplayID *ids = SDL_GetDisplays(&n);
	const SDL_DisplayID first = SDL_GetPrimaryDisplay();
	for (int i = 0; ids && i < n; i++)
	{
		SDL_Rect b{};
		SDL_GetDisplayBounds(ids[i], &b);
		Display d{ids[i], {b.x, b.y, b.x + b.w, b.y + b.h}, 0, ids[i] == first, SDL_GetDisplayName(ids[i]) ? SDL_GetDisplayName(ids[i]) : "Monitor"};
		if (const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(ids[i]))
		{
			const float k = m->pixel_density > 0 ? m->pixel_density : 1.0f;
			d.rc.right = d.rc.left + int(float(m->w) * k + 0.5f);
			d.rc.bottom = d.rc.top + int(float(m->h) * k + 0.5f);
			d.hz = int(m->refresh_rate + 0.5f);
		}
		out.push_back(d);
	}
	SDL_free(ids);
	return out;
}
Display display_at(int x, int y)
{
	const std::vector<Display> all = displays();
	for (const Display &d : all) if (x >= d.rc.left && x < d.rc.right && y >= d.rc.top && y < d.rc.bottom) return d;
	for (const Display &d : all) if (d.primary) return d;
	return all.empty() ? Display{0, {0, 0, 1280, 720}, 60, true, "Monitor"} : all[0];
}
bool same_size(const RECT &r, int w, int h) { return r.right - r.left == w && r.bottom - r.top == h; }
// a window without a frame that covers its monitor is a full screen window
bool covers(HWND h, const Display &d) { return (h->style & WS_POPUP) && same_size(d.rc, h->w, h->h); }

void client_size(HWND h, int &w, int &ht)
{
	w = h->w; ht = h->h;
	if (h->sdl) SDL_GetWindowSizeInPixels(h->sdl, &w, &ht);
}
void tell_size(HWND h)
{
	int w, ht;
	client_size(h, w, ht);
	if (w == h->told_w && ht == h->told_h) return;
	h->told_w = w; h->told_h = ht;
	SendMessageA(h, WM_SIZE, 0, MAKELPARAM(w, ht));
}

// the SDL window made to be what the record says
void place(HWND h)
{
	const Display d = display_at(h->x + h->w / 2, h->y + h->h / 2);
	if (covers(h, d))
	{
		if (!(SDL_GetWindowFlags(h->sdl) & SDL_WINDOW_FULLSCREEN))
		{
			SDL_SetWindowPosition(h->sdl, SDL_WINDOWPOS_CENTERED_DISPLAY(d.id), SDL_WINDOWPOS_CENTERED_DISPLAY(d.id));
			SDL_SetWindowFullscreen(h->sdl, true);
		}
	}
	else
	{
		if (SDL_GetWindowFlags(h->sdl) & SDL_WINDOW_FULLSCREEN) SDL_SetWindowFullscreen(h->sdl, false);
		SDL_SetWindowBordered(h->sdl, !(h->style & WS_POPUP));
		float k = SDL_GetWindowPixelDensity(h->sdl);
		if (k <= 0) k = 1;
		SDL_SetWindowSize(h->sdl, std::max(1, int(float(h->w) / k + 0.5f)), std::max(1, int(float(h->h) / k + 0.5f)));
		const bool centred = h->x == CW_USEDEFAULT || std::abs(h->x - (d.rc.left + (d.rc.right - d.rc.left - h->w) / 2)) <= 1;
		if (centred) SDL_SetWindowPosition(h->sdl, SDL_WINDOWPOS_CENTERED_DISPLAY(d.id), SDL_WINDOWPOS_CENTERED_DISPLAY(d.id));
		else SDL_SetWindowPosition(h->sdl, h->x, h->y);
	}
	SDL_SyncWindow(h->sdl);
}

bool ensure(HWND h, HWND__::Kind kind)
{
	if (!h || !midv_sdl()) return false;
	if (h->sdl && (kind == HWND__::Plain || kind == h->kind)) return true;
	if (h->sdl) { SDL_DestroyWindow(h->sdl); h->sdl = nullptr; }
	const Display d = display_at(h->x + h->w / 2, h->y + h->h / 2);
	const bool full = covers(h, d);
	SDL_WindowFlags f = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
	if (kind == HWND__::GL) f |= SDL_WINDOW_OPENGL;
	if (kind == HWND__::Vulkan) f |= SDL_WINDOW_VULKAN;
	if (h->style & WS_POPUP) f |= SDL_WINDOW_BORDERLESS; else f |= SDL_WINDOW_RESIZABLE;
	const SDL_PropertiesID p = SDL_CreateProperties();
	SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, h->title.c_str());
	SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(d.id));
	SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(d.id));
	SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, std::max(1, h->w));
	SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, std::max(1, h->h));
	SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, Sint64(f));
	h->sdl = SDL_CreateWindowWithProperties(p);
	SDL_DestroyProperties(p);
	if (!h->sdl) { std::fprintf(stderr, "window: %s\n", SDL_GetError()); return false; }
	h->kind = kind;
	if (SDL_Surface *icon = midv_icon()) SDL_SetWindowIcon(h->sdl, icon);
	if (full || std::abs(SDL_GetWindowPixelDensity(h->sdl) - 1.0f) > 0.01f) place(h);
	if (h->visible) { SDL_ShowWindow(h->sdl); SDL_RaiseWindow(h->sdl); SDL_SyncWindow(h->sdl); }
	tell_size(h);
	return true;
}

int vk_of(SDL_Scancode s, SDL_Keycode k)
{
	// letters and digits go by what the key writes (a German keyboard's Z), as Windows' key codes do
	if (k >= 'a' && k <= 'z') return int(k) - 'a' + 'A';
	if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z && k < 128) return 'A' + (s - SDL_SCANCODE_A);
	if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return '1' + (s - SDL_SCANCODE_1);
	if (s == SDL_SCANCODE_0) return '0';
	if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F12) return VK_F1 + (s - SDL_SCANCODE_F1);
	if (s >= SDL_SCANCODE_F13 && s <= SDL_SCANCODE_F24) return VK_F12 + 1 + (s - SDL_SCANCODE_F13);
	if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_9) return VK_NUMPAD1 + (s - SDL_SCANCODE_KP_1);
	switch (s)
	{
	case SDL_SCANCODE_KP_0: return VK_NUMPAD0;
	case SDL_SCANCODE_KP_PERIOD: return VK_DECIMAL;
	case SDL_SCANCODE_KP_DIVIDE: return VK_DIVIDE;
	case SDL_SCANCODE_KP_MULTIPLY: return VK_MULTIPLY;
	case SDL_SCANCODE_KP_MINUS: return VK_SUBTRACT;
	case SDL_SCANCODE_KP_PLUS: return VK_ADD;
	case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_RETURN: return VK_RETURN;
	case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
	case SDL_SCANCODE_BACKSPACE: return VK_BACK;
	case SDL_SCANCODE_TAB: return VK_TAB;
	case SDL_SCANCODE_SPACE: return VK_SPACE;
	case SDL_SCANCODE_CAPSLOCK: return VK_CAPITAL;
	case SDL_SCANCODE_PRINTSCREEN: return VK_SNAPSHOT;
	case SDL_SCANCODE_SCROLLLOCK: return 0x91;
	case SDL_SCANCODE_NUMLOCKCLEAR: return 0x90;
	case SDL_SCANCODE_PAUSE: return VK_PAUSE;
	case SDL_SCANCODE_INSERT: return VK_INSERT;
	case SDL_SCANCODE_DELETE: return VK_DELETE;
	case SDL_SCANCODE_HOME: return VK_HOME;
	case SDL_SCANCODE_END: return VK_END;
	case SDL_SCANCODE_PAGEUP: return VK_PRIOR;
	case SDL_SCANCODE_PAGEDOWN: return VK_NEXT;
	case SDL_SCANCODE_LEFT: return VK_LEFT;
	case SDL_SCANCODE_RIGHT: return VK_RIGHT;
	case SDL_SCANCODE_UP: return VK_UP;
	case SDL_SCANCODE_DOWN: return VK_DOWN;
	case SDL_SCANCODE_LSHIFT: return VK_LSHIFT;
	case SDL_SCANCODE_RSHIFT: return VK_RSHIFT;
	case SDL_SCANCODE_LCTRL: return VK_LCONTROL;
	case SDL_SCANCODE_RCTRL: return VK_RCONTROL;
	case SDL_SCANCODE_LALT: return VK_LMENU;
	case SDL_SCANCODE_RALT: return VK_RMENU;
	case SDL_SCANCODE_LGUI: return 0x5B;
	case SDL_SCANCODE_RGUI: return 0x5C;
	case SDL_SCANCODE_APPLICATION: return 0x5D;
	case SDL_SCANCODE_SEMICOLON: return VK_OEM_1;
	case SDL_SCANCODE_EQUALS: return VK_OEM_PLUS;
	case SDL_SCANCODE_COMMA: return VK_OEM_COMMA;
	case SDL_SCANCODE_MINUS: return VK_OEM_MINUS;
	case SDL_SCANCODE_PERIOD: return VK_OEM_PERIOD;
	case SDL_SCANCODE_SLASH: return VK_OEM_2;
	case SDL_SCANCODE_GRAVE: return VK_OEM_3;
	case SDL_SCANCODE_LEFTBRACKET: return VK_OEM_4;
	case SDL_SCANCODE_BACKSLASH: return VK_OEM_5;
	case SDL_SCANCODE_RIGHTBRACKET: return VK_OEM_6;
	case SDL_SCANCODE_APOSTROPHE: return VK_OEM_7;
	case SDL_SCANCODE_NONUSBACKSLASH: return 0xE2;
	default: return 0;
	}
}
void hold(int vk, bool down)
{
	if (down) g_down[vk] = uint8_t(g_down[vk] & 0x80 ? 0x80 | (g_down[vk] & 1) : 0x81);
	else g_down[vk] = uint8_t(g_down[vk] & 1);
}
void both(int one, int other, int common) { if ((g_down[one] | g_down[other]) & 0x80) hold(common, true); else hold(common, false); }

void push(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (!h) return;
	std::lock_guard<std::mutex> lk(g_queue_lock);
	g_queue.push_back({MSG{h, m, w, l, GetTickCount(), {0, 0}}, h->thread});
}
LPARAM mouse_at(HWND h, float x, float y) { const float k = SDL_GetWindowPixelDensity(h->sdl); return MAKELPARAM(int(x * k), int(y * k)); }

// SDL's events as messages
void take(const SDL_Event &e)
{
	switch (e.type)
	{
	case SDL_EVENT_QUIT:
		for (HWND h : g_windows) if (h->sdl && h->visible) { push(h, WM_CLOSE, 0, 0); break; }
		break;
	case SDL_EVENT_WINDOW_CLOSE_REQUESTED: push(by_id(e.window.windowID), WM_CLOSE, 0, 0); break;
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: case SDL_EVENT_WINDOW_RESIZED:
		if (HWND h = by_id(e.window.windowID))
		{
			client_size(h, h->w, h->h);
			tell_size(h);
		}
		break;
	case SDL_EVENT_WINDOW_MOVED: if (HWND h = by_id(e.window.windowID)) { h->x = e.window.data1; h->y = e.window.data2; } break;
	case SDL_EVENT_WINDOW_FOCUS_GAINED: push(by_id(e.window.windowID), WM_SETFOCUS, 0, 0); break;
	case SDL_EVENT_WINDOW_FOCUS_LOST:
		for (auto &k : g_down) k = 0;
		push(by_id(e.window.windowID), WM_KILLFOCUS, 0, 0);
		break;
	case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
	{
		int vk = vk_of(e.key.scancode, e.key.key);
		if (!vk) break;
		hold(vk, e.key.down);
		both(VK_LSHIFT, VK_RSHIFT, VK_SHIFT); both(VK_LCONTROL, VK_RCONTROL, VK_CONTROL); both(VK_LMENU, VK_RMENU, VK_MENU);
		const bool ext = vk == VK_RCONTROL || vk == VK_RMENU || e.key.scancode == SDL_SCANCODE_KP_ENTER;
		const LPARAM l = 1 | LPARAM(vk == VK_RSHIFT ? 0x36 : vk == VK_LSHIFT ? 0x2A : 0) << 16 | (ext ? LPARAM(1) << 24 : 0) | (e.key.repeat ? LPARAM(1) << 30 : 0);
		const bool sys = (g_down[VK_MENU] & 0x80) && !(g_down[VK_CONTROL] & 0x80);
		if (vk == VK_LSHIFT || vk == VK_RSHIFT) vk = VK_SHIFT;
		if (vk == VK_LCONTROL || vk == VK_RCONTROL) vk = VK_CONTROL;
		if (vk == VK_LMENU || vk == VK_RMENU) vk = VK_MENU;
		push(by_id(e.key.windowID), e.key.down ? (sys ? WM_SYSKEYDOWN : WM_KEYDOWN) : (sys ? WM_SYSKEYUP : WM_KEYUP), WPARAM(vk), l);
		break;
	}
	case SDL_EVENT_TEXT_INPUT:
	{
		wchar_t t[64];
		const int n = MultiByteToWideChar(CP_UTF8, 0, e.text.text, -1, t, 64);
		for (int i = 0; i + 1 < n; i++) push(by_id(e.text.windowID), WM_CHAR, WPARAM(t[i]), 1);
		break;
	}
	case SDL_EVENT_MOUSE_MOTION:
		if (HWND h = by_id(e.motion.windowID))
		{
			push(h, WM_SETCURSOR, WPARAM(h), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
			push(h, WM_MOUSEMOVE, 0, mouse_at(h, e.motion.x, e.motion.y));
		}
		break;
	case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
		if (HWND h = by_id(e.button.windowID))
		{
			const UINT m = e.button.button == SDL_BUTTON_LEFT ? WM_LBUTTONDOWN : e.button.button == SDL_BUTTON_RIGHT ? WM_RBUTTONDOWN : e.button.button == SDL_BUTTON_MIDDLE ? WM_MBUTTONDOWN : 0;
			push(h, WM_MOUSEMOVE, 0, mouse_at(h, e.button.x, e.button.y));
			if (m) push(h, e.button.down ? m : m + 1, 0, mouse_at(h, e.button.x, e.button.y));
		}
		break;
	case SDL_EVENT_MOUSE_WHEEL:
		if (HWND h = by_id(e.wheel.windowID))
		{
			if (e.wheel.y != 0) push(h, WM_MOUSEWHEEL, WPARAM(uint32_t(uint16_t(int16_t(e.wheel.y * WHEEL_DELTA))) << 16), 0);
			if (e.wheel.x != 0) push(h, WM_MOUSEHWHEEL, WPARAM(uint32_t(uint16_t(int16_t(e.wheel.x * WHEEL_DELTA))) << 16), 0);
		}
		break;
	default: break;
	}
}
void pump()
{
	if (SDL_GetCurrentThreadID() != g_ui) return;
	SDL_Event e;
	while (SDL_PollEvent(&e)) take(e);
}
unsigned dpi_of(HWND h)
{
	float s = h && h->sdl ? SDL_GetWindowDisplayScale(h->sdl) : 0;
	if (s <= 0 && midv_sdl())
	{
		const SDL_DisplayID d = h ? display_at(h->x + h->w / 2, h->y + h->h / 2).id : SDL_GetPrimaryDisplay();
		s = SDL_GetDisplayContentScale(d);
		// (a window's scale is the display's setting times its pixels per unit)
		if (const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(d); m && m->pixel_density > 0) s *= m->pixel_density;
	}
	return unsigned((s > 0 ? s : 1.0f) * 96.0f + 0.5f);
}
}

bool midv_sdl()
{
	static const bool ok = [] {
		SDL_SetAppMetadata("MidV Recomp", nullptr, "midv-recomp");
		SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
		SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
		SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
		SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
		SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
		g_ui = SDL_GetCurrentThreadID();
		midv_offer("GetDpiForWindow", reinterpret_cast<void (*)()>(dpi_of));
		if (SDL_InitSubSystem(SDL_INIT_VIDEO)) return true;
		std::fprintf(stderr, "no display: %s\n", SDL_GetError());
		return false;
	}();
	return ok;
}
SDL_Window *midv_window(HWND h) { return h ? h->sdl : nullptr; }

// ---- windows and messages ----------------------------------------------------------------------------------------------
ATOM RegisterClassA(const WNDCLASSA *wc) { return g_classes.emplace(wc->lpszClassName, *wc).second ? 1 : 0; }
BOOL UnregisterClassA(LPCSTR name, HINSTANCE) { return g_classes.erase(name) != 0; }
HWND CreateWindowExA(DWORD, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h, HWND owner, HMENU, HINSTANCE, LPVOID)
{
	const auto c = g_classes.find(cls);
	if (c == g_classes.end()) return nullptr;
	HWND n = new HWND__;
	n->cls = cls; n->title = title ? title : "";
	n->proc = c->second.lpfnWndProc; n->cursor = c->second.hCursor;
	n->style = style; n->owner = owner; n->w = w; n->h = h;
	if (x == CW_USEDEFAULT) { const Display d = display_at(0, 0); x = d.rc.left + (d.rc.right - d.rc.left - w) / 2; y = d.rc.top + (d.rc.bottom - d.rc.top - h) / 2; }
	n->x = x; n->y = y;
	n->visible = (style & WS_VISIBLE) != 0;
	n->thread = SDL_GetCurrentThreadID();
	g_windows.push_back(n);
	return n;
}
BOOL DestroyWindow(HWND h)
{
	if (!real(h)) return FALSE;
	h->proc(h, WM_DESTROY, 0, 0);
	if (h->sdl) SDL_DestroyWindow(h->sdl);
	{
		std::lock_guard<std::mutex> lk(g_queue_lock);
		std::erase_if(g_queue, [h](const Posted &p) { return p.m.hwnd == h; });
	}
	g_windows.erase(std::find(g_windows.begin(), g_windows.end(), h));
	delete h;
	return TRUE;
}
BOOL ShowWindow(HWND h, int how)
{
	if (!real(h)) return FALSE;
	const bool was = h->visible;
	h->visible = how != SW_HIDE;
	if (h->sdl) { if (h->visible) { SDL_ShowWindow(h->sdl); SDL_SyncWindow(h->sdl); } else SDL_HideWindow(h->sdl); }
	return was;
}
BOOL IsWindowVisible(HWND h) { return real(h) && h->visible; }
LRESULT DefWindowProcA(HWND h, UINT m, WPARAM, LPARAM)
{
	if (m == WM_CLOSE) DestroyWindow(h);
	if (m == WM_SETCURSOR) SetCursor(h->cursor);
	return 0;
}
BOOL PeekMessageA(MSG *m, HWND, UINT, UINT, UINT)
{
	pump();
	std::lock_guard<std::mutex> lk(g_queue_lock);
	const SDL_ThreadID me = SDL_GetCurrentThreadID();
	for (auto it = g_queue.begin(); it != g_queue.end(); ++it)
		if (it->thread == me) { *m = it->m; g_queue.erase(it); return TRUE; }
	if (g_quit && me == g_ui) { g_quit = false; *m = {}; m->message = WM_QUIT; m->wParam = WPARAM(g_quit_code); return TRUE; }
	return FALSE;
}
LRESULT DispatchMessageA(const MSG *m) { return real(m->hwnd) ? m->hwnd->proc(m->hwnd, m->message, m->wParam, m->lParam) : 0; }
BOOL PostMessageA(HWND h, UINT m, WPARAM w, LPARAM l) { if (!real(h)) return FALSE; push(h, m, w, l); return TRUE; }
LRESULT SendMessageA(HWND h, UINT m, WPARAM w, LPARAM l) { return real(h) ? h->proc(h, m, w, l) : 0; }
LRESULT SendMessageTimeoutA(HWND h, UINT m, WPARAM w, LPARAM l, UINT, UINT, DWORD_PTR *r) { const LRESULT v = SendMessageA(h, m, w, l); if (r) *r = DWORD_PTR(v); return real(h); }
void PostQuitMessage(int code) { g_quit = true; g_quit_code = code; }
UINT RegisterWindowMessageA(LPCSTR name)
{
	static std::map<std::string, UINT> ids;
	return ids.emplace(name, 0xC000u + UINT(ids.size())).first->second;
}
DWORD MsgWaitForMultipleObjects(DWORD, const HANDLE *, BOOL, DWORD ms, DWORD)
{
	if (SDL_GetCurrentThreadID() != g_ui) { Sleep(ms); return WAIT_TIMEOUT; }
	{ std::lock_guard<std::mutex> lk(g_queue_lock); if (!g_queue.empty()) return WAIT_OBJECT_0; }
	SDL_Event e;
	if (!SDL_WaitEventTimeout(&e, Sint32(std::min<DWORD>(ms, 0x7fffffff)))) return WAIT_TIMEOUT;
	take(e);
	return WAIT_OBJECT_0;
}
BOOL GetClientRect(HWND h, RECT *r)
{
	*r = {};
	if (!real(h)) return FALSE;
	int w, ht;
	client_size(h, w, ht);
	r->right = w; r->bottom = ht;
	return TRUE;
}
BOOL ClientToScreen(HWND h, POINT *p) { if (!real(h)) return FALSE; p->x += h->x; p->y += h->y; return TRUE; }
BOOL AdjustWindowRect(RECT *, DWORD, BOOL) { return TRUE; }   // (a window's size here is its client area's; the frame is the desktop's)
LONG_PTR GetWindowLongPtrA(HWND h, int what) { return !real(h) ? 0 : what == GWL_STYLE ? LONG_PTR(h->style | (h->visible ? WS_VISIBLE : 0)) : h->user; }
LONG_PTR SetWindowLongPtrA(HWND h, int what, LONG_PTR v)
{
	if (!real(h)) return 0;
	const LONG_PTR was = GetWindowLongPtrA(h, what);
	if (what == GWL_STYLE) h->style = DWORD(v); else h->user = v;
	return was;
}
BOOL SetWindowPos(HWND h, HWND, int x, int y, int w, int ht, UINT flags)
{
	if (!real(h)) return FALSE;
	if (!(flags & SWP_NOMOVE)) { h->x = x; h->y = y; }
	if (!(flags & SWP_NOSIZE)) { h->w = w; h->h = ht; }
	if (h->sdl) place(h);
	if (flags & SWP_SHOWWINDOW) ShowWindow(h, SW_SHOW);
	tell_size(h);
	return TRUE;
}
BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT *p)
{
	if (!real(h)) return FALSE;
	p->showCmd = h->visible ? SW_SHOWNORMAL : SW_HIDE;
	p->rcNormalPosition = {h->x, h->y, h->x + h->w, h->y + h->h};
	return TRUE;
}
BOOL SetWindowPlacement(HWND h, const WINDOWPLACEMENT *p)
{
	const RECT &r = p->rcNormalPosition;
	return SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, 0);
}
BOOL SetWindowTextA(HWND h, LPCSTR text) { if (!real(h)) return FALSE; h->title = text; if (h->sdl) SDL_SetWindowTitle(h->sdl, text); return TRUE; }
BOOL SetForegroundWindow(HWND h) { return real(h) && h->sdl && h->visible && SDL_RaiseWindow(h->sdl); }
HWND GetForegroundWindow()
{
	for (HWND h : g_windows) if (h->sdl && (SDL_GetWindowFlags(h->sdl) & SDL_WINDOW_INPUT_FOCUS)) return h;
	return nullptr;
}
HWND GetActiveWindow()
{
	if (HWND h = GetForegroundWindow()) return h;
	for (size_t i = g_windows.size(); i-- > 0;) if (g_windows[i]->sdl && g_windows[i]->visible) return g_windows[i];
	return nullptr;
}
int GetSystemMetrics(int what) { const Display d = display_at(0, 0); return what == SM_CXSCREEN ? d.rc.right - d.rc.left : d.rc.bottom - d.rc.top; }
BOOL SetProcessDPIAware() { return TRUE; }
HCURSOR LoadCursor(HINSTANCE, LPCSTR id) { return reinterpret_cast<HCURSOR>(uintptr_t(id)); }
HCURSOR SetCursor(HCURSOR c)
{
	static HCURSOR now = reinterpret_cast<HCURSOR>(uintptr_t(1));
	const HCURSOR was = now;
	if (c != was && midv_sdl()) { if (c) SDL_ShowCursor(); else SDL_HideCursor(); }
	now = c;
	return was;
}
SHORT GetAsyncKeyState(int vk)
{
	if (vk < 0 || vk > 255) return 0;
	const uint8_t v = g_down[vk].fetch_and(0x80);
	return SHORT((v & 0x80 ? 0x8000 : 0) | (v & 1));
}
SHORT GetKeyState(int vk) { return vk >= 0 && vk < 256 && (g_down[vk] & 0x80) ? SHORT(0x8000) : SHORT(0); }

int MessageBoxA(HWND owner, LPCSTR text, LPCSTR title, UINT flags)
{
	std::fprintf(stderr, "%s: %s\n", title, text);
	const int kind = int(flags & 0xf), no = kind == MB_YESNO ? IDNO : kind == MB_OKCANCEL ? IDCANCEL : IDOK;
	if (!midv_sdl()) return no;
	const bool ask = kind != MB_OK;
	const SDL_MessageBoxButtonData one[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDOK, "OK"}};
	const SDL_MessageBoxButtonData two[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, kind == MB_YESNO ? IDYES : IDOK, kind == MB_YESNO ? "Yes" : "OK"}, {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, no, kind == MB_YESNO ? "No" : "Cancel"}};
	SDL_MessageBoxData d{};
	d.flags = (flags & 0x70) == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR : (flags & 0x70) == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
	d.window = owner && real(owner) ? owner->sdl : nullptr;
	d.title = title; d.message = text;
	d.numbuttons = ask ? 2 : 1; d.buttons = ask ? two : one;
	int id = -1;
	if (!SDL_ShowMessageBox(&d, &id) || id < 0) return no;
	return id;
}

// ---- monitors ----------------------------------------------------------------------------------------------------------
namespace {
std::string device_name(const Display &d) { return d.name + " #" + std::to_string(d.id); }
bool find_display(const std::string &device, Display &out)
{
	for (const Display &d : displays()) if (device.empty() ? d.primary : device_name(d) == device) { out = d; return true; }
	return false;
}
}
HMONITOR MonitorFromWindow(HWND h, DWORD)
{
	const SDL_DisplayID id = real(h) && h->sdl ? SDL_GetDisplayForWindow(h->sdl) : real(h) ? display_at(h->x + h->w / 2, h->y + h->h / 2).id : SDL_GetPrimaryDisplay();
	return reinterpret_cast<HMONITOR>(uintptr_t(id));
}
BOOL GetMonitorInfoA(HMONITOR m, MONITORINFO *mi)
{
	for (const Display &d : displays())
		if (d.id == SDL_DisplayID(uintptr_t(m)))
		{
			mi->rcMonitor = mi->rcWork = d.rc;
			mi->dwFlags = d.primary ? MONITORINFOF_PRIMARY : 0;
			if (mi->cbSize == sizeof(MONITORINFOEXA)) std::snprintf(static_cast<MONITORINFOEXA *>(mi)->szDevice, 64, "%s", device_name(d).c_str());
			return TRUE;
		}
	return FALSE;
}
BOOL GetMonitorInfoW(HMONITOR m, MONITORINFO *mi)
{
	auto *w = static_cast<MONITORINFOEXW *>(mi);
	MONITORINFOEXA a{};
	a.cbSize = sizeof a;
	if (!GetMonitorInfoA(m, &a)) return FALSE;
	mi->rcMonitor = a.rcMonitor; mi->rcWork = a.rcWork; mi->dwFlags = a.dwFlags;
	if (mi->cbSize == sizeof(MONITORINFOEXW)) MultiByteToWideChar(CP_UTF8, 0, a.szDevice, -1, w->szDevice, 64);
	return TRUE;
}
BOOL EnumDisplayMonitors(HDC, const RECT *, MONITORENUMPROC fn, LPARAM data)
{
	for (const Display &d : displays()) { RECT r = d.rc; if (!fn(reinterpret_cast<HMONITOR>(uintptr_t(d.id)), nullptr, &r, data)) break; }
	return TRUE;
}
BOOL EnumDisplaySettingsA(LPCSTR device, DWORD, DEVMODEA *dm)
{
	Display d;
	if (!find_display(device ? device : "", d)) return FALSE;
	dm->dmPelsWidth = DWORD(d.rc.right - d.rc.left); dm->dmPelsHeight = DWORD(d.rc.bottom - d.rc.top); dm->dmDisplayFrequency = DWORD(d.hz);
	return TRUE;
}
BOOL EnumDisplaySettingsW(LPCWSTR device, DWORD i, DEVMODEW *dm) { char a[256] = ""; if (device) WideCharToMultiByte(CP_UTF8, 0, device, -1, a, sizeof a, nullptr, nullptr); return EnumDisplaySettingsA(a, i, dm); }
BOOL EnumDisplayDevicesA(LPCSTR device, DWORD i, DISPLAY_DEVICEA *dd, DWORD)
{
	if (device)
	{
		Display d;
		if (i || !find_display(device, d)) return FALSE;
		std::snprintf(dd->DeviceString, sizeof dd->DeviceString, "%s", d.name.c_str());
		return TRUE;
	}
	// the graphics cards: the kernel's name for each
	for (DWORD k = 0, seen = 0; k < 16; k++)
	{
		const std::string at = "/sys/class/drm/card" + std::to_string(k) + "/device/";
		FILE *f = std::fopen((at + "uevent").c_str(), "r");
		if (!f) continue;
		char line[200], driver[64] = "?", id[64] = "";
		while (std::fgets(line, sizeof line, f)) { std::sscanf(line, "DRIVER=%63s", driver); std::sscanf(line, "PCI_ID=%63s", id); }
		std::fclose(f);
		if (seen++ != i) continue;
		std::snprintf(dd->DeviceString, sizeof dd->DeviceString, "%s %s", driver, id);
		return TRUE;
	}
	return FALSE;
}

// ---- drawing without a graphics interface ------------------------------------------------------------------------------
HDC GetDC(HWND h)
{
	HDC dc = new HDC__;
	dc->wnd = h;
	return dc;
}
int ReleaseDC(HWND h, HDC dc)
{
	if (dc->to)
	{
		if (real(h) && ensure(h, HWND__::Plain))
			if (SDL_Surface *s = SDL_GetWindowSurface(h->sdl)) { SDL_BlitSurface(dc->to, nullptr, s, nullptr); SDL_UpdateWindowSurface(h->sdl); }
		SDL_DestroySurface(dc->to);
	}
	delete dc;
	return 1;
}
namespace {
SDL_Surface *canvas(HDC dc)
{
	if (!dc->to && dc->wnd) { int w, h; client_size(dc->wnd, w, h); dc->to = SDL_CreateSurface(std::max(1, w), std::max(1, h), SDL_PIXELFORMAT_XRGB8888); }
	return dc->to;
}
}
HDC CreateCompatibleDC(HDC) { return new HDC__; }
BOOL DeleteDC(HDC dc) { delete dc; return TRUE; }
HBITMAP CreateCompatibleBitmap(HDC, int w, int h) { return SDL_CreateSurface(w, h, SDL_PIXELFORMAT_XRGB8888); }
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o) { HGDIOBJ was = dc->to; dc->to = static_cast<SDL_Surface *>(o); return was; }
BOOL DeleteObject(HGDIOBJ o) { SDL_DestroySurface(static_cast<SDL_Surface *>(o)); return TRUE; }
BOOL PatBlt(HDC dc, int x, int y, int w, int h, DWORD) { const SDL_Rect r{x, y, w, h}; return canvas(dc) && SDL_FillSurfaceRect(dc->to, &r, 0); }
BOOL BitBlt(HDC dc, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD) { const SDL_Rect s{sx, sy, w, h}, d{x, y, w, h}; return canvas(dc) && src->to && SDL_BlitSurface(src->to, &s, dc->to, &d); }
int StretchDIBits(HDC dc, int x, int y, int w, int h, int sx, int sy, int sw, int sh, const void *px, const BITMAPINFO *bi, UINT, DWORD)
{
	const int iw = bi->bmiHeader.biWidth, ih = std::abs(bi->bmiHeader.biHeight);
	SDL_Surface *s = SDL_CreateSurfaceFrom(iw, ih, SDL_PIXELFORMAT_XRGB8888, const_cast<void *>(px), iw * 4);
	const SDL_Rect from{sx, sy, sw, sh}, to{x, y, w, h};
	const bool ok = s && canvas(dc) && SDL_BlitSurfaceScaled(s, &from, dc->to, &to, dc->mode == HALFTONE ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
	SDL_DestroySurface(s);
	return ok ? h : 0;
}
int SetStretchBltMode(HDC dc, int mode) { const int was = dc->mode; dc->mode = mode; return was; }
BOOL SetBrushOrgEx(HDC, int, int, POINT *) { return TRUE; }
int GetDeviceCaps(HDC dc, int) { return int(dpi_of(dc->wnd)); }

// ---- OpenGL and Vulkan -------------------------------------------------------------------------------------------------
int ChoosePixelFormat(HDC, const PIXELFORMATDESCRIPTOR *) { return 1; }
BOOL SetPixelFormat(HDC dc, int, const PIXELFORMATDESCRIPTOR *)
{
	SDL_GL_ResetAttributes();
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	return dc->wnd && ensure(dc->wnd, HWND__::GL);
}
BOOL SwapBuffers(HDC dc) { return dc->wnd && dc->wnd->sdl && SDL_GL_SwapWindow(dc->wnd->sdl); }
HGLRC wglCreateContext(HDC dc)
{
	if (!dc->wnd || !dc->wnd->sdl) return nullptr;
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
	return reinterpret_cast<HGLRC>(SDL_GL_CreateContext(dc->wnd->sdl));
}
BOOL wglMakeCurrent(HDC dc, HGLRC rc) { return SDL_GL_MakeCurrent(rc && dc ? dc->wnd->sdl : nullptr, rc ? reinterpret_cast<SDL_GLContext>(rc) : nullptr); }
BOOL wglDeleteContext(HGLRC rc) { return SDL_GL_DestroyContext(reinterpret_cast<SDL_GLContext>(rc)); }
namespace {
HGLRC create_attribs(HDC dc, HGLRC, const int *a)
{
	if (!dc->wnd || !dc->wnd->sdl) return nullptr;
	int flags = 0;
	for (; a && a[0]; a += 2)
	{
		if (a[0] == 0x2091) SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, a[1]);
		if (a[0] == 0x2092) SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, a[1]);
		if (a[0] == 0x2094) flags = a[1] & 3;
		if (a[0] == 0x9126) SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, a[1] & 1 ? SDL_GL_CONTEXT_PROFILE_CORE : SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
	}
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, flags);
	SDL_GLContext c = SDL_GL_CreateContext(dc->wnd->sdl);
	if (!c) std::fprintf(stderr, "OpenGL: %s\n", SDL_GetError());
	return reinterpret_cast<HGLRC>(c);
}
int swap_interval(int n) { return SDL_GL_SetSwapInterval(n) ? 1 : 0; }
}
FARPROC wglGetProcAddress(LPCSTR name)
{
	if (!std::strcmp(name, "wglCreateContextAttribsARB")) return reinterpret_cast<FARPROC>(create_attribs);
	if (!std::strcmp(name, "wglSwapIntervalEXT")) return reinterpret_cast<FARPROC>(swap_interval);
	if (!std::strncmp(name, "wgl", 3)) return nullptr;
	return SDL_GL_GetProcAddress(name);
}
std::vector<const char *> midv_vulkan_extensions()
{
	Uint32 n = 0;
	if (!midv_sdl() || !SDL_Vulkan_LoadLibrary(nullptr)) return {};
	const char *const *e = SDL_Vulkan_GetInstanceExtensions(&n);
	return e ? std::vector<const char *>(e, e + n) : std::vector<const char *>();
}
bool midv_vulkan_surface(HWND h, void *instance, void *surface)
{
	if (!ensure(h, HWND__::Vulkan)) return false;
	if (SDL_Vulkan_CreateSurface(h->sdl, static_cast<VkInstance>(instance), nullptr, static_cast<VkSurfaceKHR *>(surface))) return true;
	std::fprintf(stderr, "Vulkan: %s\n", SDL_GetError());
	return false;
}

// ---- the shell and its dialogs ------------------------------------------------------------------------------------------
HINSTANCE ShellExecuteA(HWND, LPCSTR, LPCSTR what, LPCSTR args, LPCSTR, int)
{
	std::string url = what;
	// (a file shown in its folder: the folder)
	if (args && std::strncmp(args, "/select,", 8) == 0)
	{
		url = args + 8;
		std::erase(url, '"');
		url = midv_path(url.c_str());
		url = url.substr(0, url.find_last_of('/') + 1);
	}
	if (url.find("://") == std::string::npos)
	{
		url = midv_path(url.c_str());
		std::string e = "file://";
		for (unsigned char c : url) { char b[4]; if (std::isalnum(c) || std::strchr("/-_.~", c)) e += char(c); else { std::snprintf(b, sizeof b, "%%%02X", c); e += b; } }
		url = e;
	}
	return midv_sdl() && SDL_OpenURL(url.c_str()) ? reinterpret_cast<HINSTANCE>(uintptr_t(33)) : nullptr;
}
namespace {
struct Chosen { std::atomic<bool> done{false}; std::string path; };
void SDLCALL chosen(void *data, const char *const *files, int)
{
	auto *c = static_cast<Chosen *>(data);
	if (files && *files) c->path = *files;
	if (!files) std::fprintf(stderr, "dialog: %s\n", SDL_GetError());
	c->done = true;
}
// (Steam's gaming mode shows one window and has a pad: a file dialog there could not be used, and the program would wait)
bool no_dialogs() { return !midv_sdl() || std::getenv("SteamGamepadUI") || std::getenv("GAMESCOPE_WAYLAND_DISPLAY"); }
std::string wait_for(Chosen &c)
{
	while (!c.done) { SDL_PumpEvents(); SDL_Delay(10); }
	SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_WHEEL);
	for (auto &k : g_down) k = 0;
	return c.path;
}
}
BOOL GetOpenFileNameA(OPENFILENAMEA *o)
{
	if (no_dialogs()) return FALSE;
	// (Windows' filter list: "name\0*.zip;*.7z\0...\0\0")
	std::vector<std::string> keep;
	for (const char *p = o->lpstrFilter; p && *p; p += std::strlen(p) + 1) keep.push_back(p);
	for (size_t i = 1; i < keep.size(); i += 2)
	{
		std::string out;
		for (size_t at = 0; at <= keep[i].size();)
		{
			size_t end = keep[i].find(';', at);
			if (end == std::string::npos) end = keep[i].size();
			std::string one = keep[i].substr(at, end - at);
			const size_t dot = one.find_last_of('.');
			one = dot == std::string::npos ? "*" : one.substr(dot + 1);
			if (out.find(one) == std::string::npos) out += (out.empty() ? "" : ";") + one;
			at = end + 1;
		}
		keep[i] = out;
	}
	std::vector<SDL_DialogFileFilter> f;
	for (size_t i = 0; i + 1 < keep.size(); i += 2) f.push_back({keep[i].c_str(), keep[i + 1].c_str()});
	const std::string at = midv_path(o->lpstrFile && *o->lpstrFile ? o->lpstrFile : o->lpstrInitialDir ? o->lpstrInitialDir : "");
	Chosen c;
	SDL_ShowOpenFileDialog(chosen, &c, midv_window(real(o->hwndOwner) ? o->hwndOwner : nullptr), f.data(), int(f.size()), at.empty() ? nullptr : at.c_str(), false);
	const std::string p = wait_for(c);
	if (p.empty() || p.size() >= o->nMaxFile) return FALSE;
	std::snprintf(o->lpstrFile, o->nMaxFile, "%s", p.c_str());
	return TRUE;
}
PIDLIST_ABSOLUTE SHBrowseForFolderA(BROWSEINFOA *bi)
{
	if (no_dialogs()) return nullptr;
	const std::string at = midv_path(bi->lParam ? reinterpret_cast<const char *>(bi->lParam) : "");
	Chosen c;
	SDL_ShowOpenFolderDialog(chosen, &c, midv_window(real(bi->hwndOwner) ? bi->hwndOwner : nullptr), at.empty() ? nullptr : at.c_str(), false);
	const std::string p = wait_for(c);
	return p.empty() ? nullptr : reinterpret_cast<PIDLIST_ABSOLUTE>(::strdup(p.c_str()));
}
BOOL SHGetPathFromIDListA(PIDLIST_ABSOLUTE id, LPSTR out) { std::snprintf(out, MAX_PATH, "%s", reinterpret_cast<const char *>(id)); return TRUE; }

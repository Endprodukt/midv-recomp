// The menu's side of a window in the Linux build: what third_party/imgui/imgui_impl_win32.cpp does on Windows (its
// functions' names are kept), fed by the same messages (window.cpp).
#include "window.h"

#include <SDL3/SDL.h>

#include <string>

#include <imgui.h>
#include <imgui_impl_win32.h>

namespace {
struct Data { HWND wnd = nullptr; Uint64 last = 0; int cursor = -2; bool typing = false; std::string clip; };
Data *data() { return ImGui::GetCurrentContext() ? static_cast<Data *>(ImGui::GetIO().BackendPlatformUserData) : nullptr; }

ImGuiKey key_of(WPARAM vk, LPARAM l)
{
	const bool ext = (l >> 24) & 1;
	if (vk >= '0' && vk <= '9') return ImGuiKey(ImGuiKey_0 + int(vk - '0'));
	if (vk >= 'A' && vk <= 'Z') return ImGuiKey(ImGuiKey_A + int(vk - 'A'));
	if (vk >= VK_F1 && vk <= VK_F1 + 23) return ImGuiKey(ImGuiKey_F1 + int(vk - VK_F1));
	if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return ImGuiKey(ImGuiKey_Keypad0 + int(vk - VK_NUMPAD0));
	switch (vk)
	{
	case VK_TAB: return ImGuiKey_Tab;
	case VK_LEFT: return ImGuiKey_LeftArrow;
	case VK_RIGHT: return ImGuiKey_RightArrow;
	case VK_UP: return ImGuiKey_UpArrow;
	case VK_DOWN: return ImGuiKey_DownArrow;
	case VK_PRIOR: return ImGuiKey_PageUp;
	case VK_NEXT: return ImGuiKey_PageDown;
	case VK_HOME: return ImGuiKey_Home;
	case VK_END: return ImGuiKey_End;
	case VK_INSERT: return ImGuiKey_Insert;
	case VK_DELETE: return ImGuiKey_Delete;
	case VK_BACK: return ImGuiKey_Backspace;
	case VK_SPACE: return ImGuiKey_Space;
	case VK_RETURN: return ext ? ImGuiKey_KeypadEnter : ImGuiKey_Enter;
	case VK_ESCAPE: return ImGuiKey_Escape;
	case VK_OEM_1: return ImGuiKey_Semicolon;
	case VK_OEM_2: return ImGuiKey_Slash;
	case VK_OEM_3: return ImGuiKey_GraveAccent;
	case VK_OEM_4: return ImGuiKey_LeftBracket;
	case VK_OEM_5: return ImGuiKey_Backslash;
	case VK_OEM_6: return ImGuiKey_RightBracket;
	case VK_OEM_7: return ImGuiKey_Apostrophe;
	case VK_OEM_COMMA: return ImGuiKey_Comma;
	case VK_OEM_MINUS: return ImGuiKey_Minus;
	case VK_OEM_PERIOD: return ImGuiKey_Period;
	case VK_OEM_PLUS: return ImGuiKey_Equal;
	case VK_CAPITAL: return ImGuiKey_CapsLock;
	case VK_PAUSE: return ImGuiKey_Pause;
	case VK_SNAPSHOT: return ImGuiKey_PrintScreen;
	case VK_DECIMAL: return ImGuiKey_KeypadDecimal;
	case VK_DIVIDE: return ImGuiKey_KeypadDivide;
	case VK_MULTIPLY: return ImGuiKey_KeypadMultiply;
	case VK_SUBTRACT: return ImGuiKey_KeypadSubtract;
	case VK_ADD: return ImGuiKey_KeypadAdd;
	case VK_SHIFT: return (l >> 16 & 0xff) == 0x36 ? ImGuiKey_RightShift : ImGuiKey_LeftShift;
	case VK_CONTROL: return ext ? ImGuiKey_RightCtrl : ImGuiKey_LeftCtrl;
	case VK_MENU: return ext ? ImGuiKey_RightAlt : ImGuiKey_LeftAlt;
	default: return ImGuiKey_None;
	}
}
void modifiers(ImGuiIO &io)
{
	io.AddKeyEvent(ImGuiMod_Ctrl, (GetKeyState(VK_CONTROL) & 0x8000) != 0);
	io.AddKeyEvent(ImGuiMod_Shift, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
	io.AddKeyEvent(ImGuiMod_Alt, (GetKeyState(VK_MENU) & 0x8000) != 0);
}
void show_cursor(Data *d)
{
	const ImGuiIO &io = ImGui::GetIO();
	if (io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) return;
	const int want = io.MouseDrawCursor ? ImGuiMouseCursor_None : ImGui::GetMouseCursor();
	if (want == d->cursor) return;
	d->cursor = want;
	static SDL_Cursor *made[ImGuiMouseCursor_COUNT] = {};
	if (want < 0) { SetCursor(nullptr); return; }
	SetCursor(LoadCursor(nullptr, IDC_ARROW));
	if (!made[want])
	{
		const SDL_SystemCursor c = want == ImGuiMouseCursor_TextInput ? SDL_SYSTEM_CURSOR_TEXT : want == ImGuiMouseCursor_Hand ? SDL_SYSTEM_CURSOR_POINTER :
		                           want == ImGuiMouseCursor_ResizeEW ? SDL_SYSTEM_CURSOR_EW_RESIZE : want == ImGuiMouseCursor_ResizeNS ? SDL_SYSTEM_CURSOR_NS_RESIZE :
		                           want == ImGuiMouseCursor_NotAllowed ? SDL_SYSTEM_CURSOR_NOT_ALLOWED : SDL_SYSTEM_CURSOR_DEFAULT;
		made[want] = SDL_CreateSystemCursor(c);
	}
	SDL_SetCursor(made[want]);
}
}

bool ImGui_ImplWin32_Init(void *hwnd)
{
	ImGuiIO &io = ImGui::GetIO();
	auto *d = new Data;
	d->wnd = static_cast<HWND>(hwnd);
	d->last = SDL_GetTicksNS();
	io.BackendPlatformUserData = d;
	io.BackendPlatformName = "midv_linux";
	io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
	ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
	pio.Platform_SetClipboardTextFn = [](ImGuiContext *, const char *t) { SDL_SetClipboardText(t); };
	pio.Platform_GetClipboardTextFn = [](ImGuiContext *) -> const char * {
		Data *const own = data();
		char *t = SDL_GetClipboardText();
		own->clip = t ? t : "";
		SDL_free(t);
		return own->clip.c_str();
	};
	return true;
}
void ImGui_ImplWin32_Shutdown()
{
	Data *d = data();
	if (!d) return;
	if (d->typing && midv_window(d->wnd)) SDL_StopTextInput(midv_window(d->wnd));
	ImGuiIO &io = ImGui::GetIO();
	io.BackendPlatformUserData = nullptr;
	io.BackendPlatformName = nullptr;
	io.BackendFlags &= ~ImGuiBackendFlags_HasMouseCursors;
	delete d;
}
void ImGui_ImplWin32_NewFrame()
{
	Data *d = data();
	ImGuiIO &io = ImGui::GetIO();
	RECT r{};
	GetClientRect(d->wnd, &r);
	io.DisplaySize = ImVec2(float(r.right), float(r.bottom));
	const Uint64 now = SDL_GetTicksNS();
	io.DeltaTime = now > d->last ? float(double(now - d->last) / 1e9) : 1.0f / 60.0f;
	d->last = now;
	// (a text field asks for typing: on a Steam Deck its keyboard comes up)
	if (SDL_Window *w = midv_window(d->wnd); w && io.WantTextInput != d->typing)
	{
		d->typing = io.WantTextInput;
		if (d->typing) SDL_StartTextInput(w); else SDL_StopTextInput(w);
	}
	show_cursor(d);
}

LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT m, WPARAM w, LPARAM l)
{
	Data *d = data();
	if (!d) return 0;
	ImGuiIO &io = ImGui::GetIO();
	switch (m)
	{
	case WM_MOUSEMOVE: io.AddMousePosEvent(float(SHORT(LOWORD(l))), float(SHORT(HIWORD(l)))); return 0;
	case WM_LBUTTONDOWN: case WM_LBUTTONUP: io.AddMouseButtonEvent(0, m == WM_LBUTTONDOWN); return 0;
	case WM_RBUTTONDOWN: case WM_RBUTTONUP: io.AddMouseButtonEvent(1, m == WM_RBUTTONDOWN); return 0;
	case WM_MBUTTONDOWN: case WM_MBUTTONUP: io.AddMouseButtonEvent(2, m == WM_MBUTTONDOWN); return 0;
	case WM_MOUSEWHEEL: io.AddMouseWheelEvent(0, float(SHORT(HIWORD(w))) / WHEEL_DELTA); return 0;
	case WM_MOUSEHWHEEL: io.AddMouseWheelEvent(-float(SHORT(HIWORD(w))) / WHEEL_DELTA, 0); return 0;
	case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
		modifiers(io);
		if (const ImGuiKey k = key_of(w, l); k != ImGuiKey_None) io.AddKeyEvent(k, m == WM_KEYDOWN || m == WM_SYSKEYDOWN);
		return 0;
	case WM_CHAR: if (w > 0) io.AddInputCharacter(unsigned(w)); return 0;
	case WM_SETFOCUS: case WM_KILLFOCUS: io.AddFocusEvent(m == WM_SETFOCUS); return 0;
	case WM_SETCURSOR:
		// (the menu has its own; over the game without a menu the game's window says)
		if (io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) return 0;
		return 1;
	}
	return 0;
}

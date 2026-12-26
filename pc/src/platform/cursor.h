// No mouse pointer over a running game. WM_SETCURSOR alone does not do it: Windows sends it when the mouse moves, so the
// arrow the pause menu sets stayed over the game until somebody touched the mouse, and so did the launcher's at the start
// (the user, 26 December 2026). Every game program calls this once a frame while no menu is open.
#pragma once

#include <windows.h>

inline void hide_pointer_over(HWND w)
{
	if (GetForegroundWindow() != w) return;
#ifdef _WIN32
	POINT p;
	RECT r;
	if (!GetCursorPos(&p) || WindowFromPoint(p) != w || !ScreenToClient(w, &p) || !GetClientRect(w, &r) || !PtInRect(&r, p)) return;
#endif
	SetCursor(nullptr);
}

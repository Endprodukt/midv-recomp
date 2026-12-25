// Loading picture shown over the game window while the arcade board runs its power-up tests.
#pragma once

#include <windows.h>

class Splash
{
public:
	~Splash() { hide(); }
	// covers the client area of `game` with the picture (resource BACKGROUND, cropped to fit) and a caption
	void show(HWND game, const char *caption, bool world = false, bool offroad = false, bool exotica = false, bool calspeed = false);
	void show_game(HWND game, const char *caption, int kind);   // the same, the game by its number (settings.h kGameUsa ...)
	void hide();
	void set_caption(const char *caption);   // (a new caption on the picture that is shown)
	bool shown() const { return m_wnd != nullptr; }

private:
	HWND m_wnd = nullptr;
};

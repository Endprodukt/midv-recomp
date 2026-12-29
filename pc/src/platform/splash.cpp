#include "splash.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "../video/png_io.h"

namespace {

struct Picture
{
	int w = 0, h = 0;
	std::vector<uint8_t> bgra;
	std::string caption;
};
Picture g_pic;
int g_pic_kind = -1;   // 0 the program's own picture, 1 Cruis'n World's, 2 Off Road Challenge's, 4 Cruis'n Exotica's, 5 California Speed's,
                       // 6 San Francisco Rush's, 7 The Rock's, 8 Rush 2049's, 9 CART Fury's (settings.h kGame...)

void paint(HWND wnd, HDC dc)
{
	RECT cr;
	GetClientRect(wnd, &cr);
	FillRect(dc, &cr, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
	if (g_pic.w > 0 && cr.right > 0 && cr.bottom > 0)
	{
		// cover the window: crop the picture's longer side, never stretch it
		const double wa = double(cr.right) / cr.bottom, pa = double(g_pic.w) / g_pic.h;
		int sx = 0, sy = 0, sw = g_pic.w, sh = g_pic.h;
		if (wa > pa) { sh = int(g_pic.w / wa); sy = (g_pic.h - sh) / 2; }
		else { sw = int(g_pic.h * wa); sx = (g_pic.w - sw) / 2; }
		BITMAPINFO bi{};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = g_pic.w;
		bi.bmiHeader.biHeight = -g_pic.h;   // top-down
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		SetStretchBltMode(dc, HALFTONE);
		SetBrushOrgEx(dc, 0, 0, nullptr);
		StretchDIBits(dc, 0, 0, cr.right, cr.bottom, sx, sy, sw, sh, g_pic.bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
	}
	if (!g_pic.caption.empty())
	{
		int size = std::max(18, int(cr.bottom) / 28);
		auto make_font = [&]() {
			return CreateFontA(-size, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
		};
		HFONT font = make_font();
		HGDIOBJ old = SelectObject(dc, font);
		// the caption's lines (a line feed parts them: the first start's recompilation says what it does in a second line)
		std::vector<std::string> lines;
		for (size_t at = 0;;)
		{
			const size_t end = g_pic.caption.find('\n', at);
			lines.push_back(g_pic.caption.substr(at, end == std::string::npos ? std::string::npos : end - at));
			if (end == std::string::npos) break;
			at = end + 1;
		}
		// a line wider than the window: all of them smaller, so that all of it shows
		int widest = 0;
		for (const std::string &line : lines)
		{
			SIZE extent{};
			if (GetTextExtentPoint32A(dc, line.c_str(), int(line.size()), &extent)) widest = std::max(widest, int(extent.cx));
		}
		const int room = int(cr.right) * 90 / 100;
		if (widest > room && room > 0)
		{
			size = std::max(10, size * room / widest);
			SelectObject(dc, old);
			DeleteObject(font);
			font = make_font();
			SelectObject(dc, font);
		}
		SetBkMode(dc, TRANSPARENT);
		// the last line where the one line always was, the others above it
		const int pitch = size * 3 / 2;
		for (size_t i = 0; i < lines.size(); i++)
		{
			RECT r = cr;
			r.bottom -= size + int(lines.size() - 1 - i) * pitch;
			r.top = r.bottom - size * 2;
			RECT shadow = r;
			OffsetRect(&shadow, std::max(1, size / 12), std::max(1, size / 12));
			SetTextColor(dc, RGB(0, 0, 0));
			DrawTextA(dc, lines[i].c_str(), -1, &shadow, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			SetTextColor(dc, RGB(255, 255, 255));
			DrawTextA(dc, lines[i].c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
		SelectObject(dc, old);
		DeleteObject(font);
	}
}

LRESULT CALLBACK splash_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg)
	{
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(h, &ps);
		paint(h, dc);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_ERASEBKGND: return 1;
	case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
	case WM_SETCURSOR: SetCursor(nullptr); return TRUE;   // (no pointer over the loading picture, as over the game)
	}
	return DefWindowProcA(h, msg, wp, lp);
}

// (testing: MIDV_SPLASH_SHOT=<name> - a game window hidden for a test has no loading picture on the screen; with this the
// picture's window is made all the same, never shown, and what it would show is written to <name>_<n>.png at every
// change, with a line in <name>.txt: "<n> <milliseconds> shown|caption|hidden <caption>")
const char *g_test = std::getenv("MIDV_SPLASH_SHOT");
void test_shot(HWND wnd, const char *what)
{
	if (!g_test) return;
	static int n = 0;
	const std::string name = g_test;
	if (FILE *f = std::fopen((name + ".txt").c_str(), "a"))
	{
		std::fprintf(f, "%d %llu %s %s\n", n, static_cast<unsigned long long>(GetTickCount64()), what, wnd ? g_pic.caption.c_str() : "");
		std::fclose(f);
	}
	RECT cr{};
	if (wnd) GetClientRect(wnd, &cr);
	if (cr.right > 0 && cr.bottom > 0)
	{
		BITMAPINFO bi{};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = cr.right;
		bi.bmiHeader.biHeight = -cr.bottom;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		void *bits = nullptr;
		HDC dc = CreateCompatibleDC(nullptr);
		HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
		if (dc && bmp && bits)
		{
			HGDIOBJ old = SelectObject(dc, bmp);
			paint(wnd, dc);
			GdiFlush();
			std::vector<uint8_t> rgba(size_t(cr.right) * size_t(cr.bottom) * 4);
			const uint8_t *b = static_cast<const uint8_t *>(bits);
			for (size_t i = 0; i + 3 < rgba.size(); i += 4) { rgba[i] = b[i + 2]; rgba[i + 1] = b[i + 1]; rgba[i + 2] = b[i]; rgba[i + 3] = 255; }
			png_write_rgba(name + "_" + std::to_string(n) + ".png", cr.right, cr.bottom, rgba.data());
			SelectObject(dc, old);
		}
		if (bmp) DeleteObject(bmp);
		if (dc) DeleteDC(dc);
	}
	n++;
}

} // namespace

void Splash::show(HWND game, const char *caption, bool world, bool offroad, bool exotica, bool calspeed)
{
	show_game(game, caption, calspeed ? 5 : exotica ? 4 : offroad ? 2 : world ? 1 : 0);
}

void Splash::show_game(HWND game, const char *caption, int kind)
{
	hide();
	HINSTANCE hi = GetModuleHandleA(nullptr);
	// The picture of the game that is loaded, whichever program loads it (the launcher's program and Cruis'n USA's have
	// Cruis'n USA's as BACKGROUND: Off Road Challenge started from them loaded with that one, the user, 11 December 2026).
	if (g_pic.w == 0 || g_pic_kind != kind)
	{
		g_pic = Picture{};
		g_pic_kind = kind;
		HRSRC res = FindResourceA(nullptr, kind == 9 ? "CARTFURY_BACKGROUND" : kind == 8 ? "RUSH2049_BACKGROUND" : kind == 7 ? "ROCK_BACKGROUND" : kind == 6 ? "RUSH_BACKGROUND" : kind == 5 ? "CALSPEED_BACKGROUND" : kind == 4 ? "EXOTICA_BACKGROUND" : kind == 2 ? "OFFROAD_BACKGROUND" : kind == 1 ? "WORLD_BACKGROUND" : "BACKGROUND", MAKEINTRESOURCEA(10));   // RT_RCDATA
		if (!res) res = FindResourceA(nullptr, "BACKGROUND", MAKEINTRESOURCEA(10));
		if (res)
		{
			HGLOBAL mem = LoadResource(nullptr, res);
			const uint8_t *data = mem ? static_cast<const uint8_t *>(LockResource(mem)) : nullptr;
			std::vector<uint8_t> rgba;
			if (data && png_decode_rgba(data, SizeofResource(nullptr, res), g_pic.w, g_pic.h, rgba))
			{
				g_pic.bgra.resize(rgba.size());
				for (size_t i = 0; i + 3 < rgba.size(); i += 4)
				{
					g_pic.bgra[i] = rgba[i + 2]; g_pic.bgra[i + 1] = rgba[i + 1]; g_pic.bgra[i + 2] = rgba[i]; g_pic.bgra[i + 3] = 255;
				}
			}
			else g_pic.w = g_pic.h = 0;
		}
	}
	g_pic.caption = caption ? caption : "";

	WNDCLASSA wc{};
	wc.lpfnWndProc = splash_proc;
	wc.hInstance = hi;
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.lpszClassName = "CruisnSplash";
	RegisterClassA(&wc);   // fails harmlessly when registered before
	const bool visible = IsWindowVisible(game) != 0;
	if (!visible && !g_test) return;   // (a game window that is hidden for a test: no loading picture over it)
	RECT cr;
	GetClientRect(game, &cr);
	POINT tl{0, 0};
	ClientToScreen(game, &tl);
	// an owned popup: it stays above the game window without being a window of its own in the task bar
	m_wnd = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, "CruisnSplash", "", WS_POPUP, tl.x, tl.y, cr.right, cr.bottom, game, nullptr, hi, nullptr);
	if (!m_wnd) return;
	if (visible)
	{
		ShowWindow(m_wnd, SW_SHOWNOACTIVATE);
		UpdateWindow(m_wnd);
	}
	test_shot(m_wnd, "shown");
}

void Splash::set_caption(const char *caption)
{
	if (g_pic.caption == (caption ? caption : "")) return;
	g_pic.caption = caption ? caption : "";
	if (m_wnd) { InvalidateRect(m_wnd, nullptr, FALSE); UpdateWindow(m_wnd); test_shot(m_wnd, "caption"); }
}

void Splash::hide()
{
	if (!m_wnd) return;
	DestroyWindow(m_wnd);
	m_wnd = nullptr;
	test_shot(nullptr, "hidden");
}

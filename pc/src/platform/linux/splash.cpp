// The loading picture of the Linux build (src/platform/splash.h): a window of its own over the game's, as on Windows,
// drawn with the program's own font (GDI's letters on Windows).
#include "../splash.h"

#include "base.h"
#include "window.h"
#include "../../video/png_io.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>

namespace {
SDL_Surface *g_pic = nullptr;
int g_kind = -1;
std::string g_caption;
HWND g_game = nullptr;
SDL_Window *g_window = nullptr;

const stbtt_fontinfo *font()
{
	static std::vector<unsigned char> file;
	static stbtt_fontinfo f;
	static const bool ok = [] {
		FILE *in = std::fopen("C:/Windows/Fonts/segoeuib.ttf", "rb");   // (base.cpp: the program's own)
		if (!in) return false;
		unsigned char b[4096];
		for (size_t n; (n = std::fread(b, 1, sizeof b, in)) > 0;) file.insert(file.end(), b, b + n);
		std::fclose(in);
		return stbtt_InitFont(&f, file.data(), stbtt_GetFontOffsetForIndex(file.data(), 0)) != 0;
	}();
	return ok ? &f : nullptr;
}
float width(const stbtt_fontinfo *f, const std::string &s, float k)
{
	float x = 0;
	for (size_t i = 0; i < s.size(); i++)
	{
		int adv, lsb;
		stbtt_GetCodepointHMetrics(f, (unsigned char)s[i], &adv, &lsb);
		x += k * float(adv + (i + 1 < s.size() ? stbtt_GetCodepointKernAdvance(f, (unsigned char)s[i], (unsigned char)s[i + 1]) : 0));
	}
	return x;
}
void text(SDL_Surface *to, const stbtt_fontinfo *f, const std::string &s, float k, float x, int base, uint32_t rgb)
{
	for (size_t i = 0; i < s.size(); i++)
	{
		int adv, lsb, w, h, ox, oy;
		stbtt_GetCodepointHMetrics(f, (unsigned char)s[i], &adv, &lsb);
		if (unsigned char *a = stbtt_GetCodepointBitmapSubpixel(f, k, k, x - std::floor(x), 0, (unsigned char)s[i], &w, &h, &ox, &oy))
		{
			for (int gy = 0; gy < h; gy++)
				for (int gx = 0; gx < w; gx++)
				{
					const int px = int(std::floor(x)) + ox + gx, py = base + oy + gy;
					if (px < 0 || py < 0 || px >= to->w || py >= to->h) continue;
					uint32_t &d = *reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(to->pixels) + py * to->pitch + px * 4);
					const uint32_t c = a[gy * w + gx];
					uint32_t v = 0;
					for (int sh = 0; sh < 24; sh += 8) v |= (((d >> sh & 255) * (255 - c) + (rgb >> sh & 255) * c + 127) / 255) << sh;
					d = v;
				}
			stbtt_FreeBitmap(a, nullptr);
		}
		x += k * float(adv + (i + 1 < s.size() ? stbtt_GetCodepointKernAdvance(f, (unsigned char)s[i], (unsigned char)s[i + 1]) : 0));
	}
}
// the picture and the caption, w x h (the sizes and places of ../splash.cpp)
SDL_Surface *compose(int w, int h)
{
	SDL_Surface *s = SDL_CreateSurface(std::max(1, w), std::max(1, h), SDL_PIXELFORMAT_XRGB8888);
	if (!s) return nullptr;
	SDL_FillSurfaceRect(s, nullptr, 0);
	if (g_pic)
	{
		const double wa = double(w) / h, pa = double(g_pic->w) / g_pic->h;
		SDL_Rect from{0, 0, g_pic->w, g_pic->h};
		if (wa > pa) { from.h = int(g_pic->w / wa); from.y = (g_pic->h - from.h) / 2; }
		else { from.w = int(g_pic->h * wa); from.x = (g_pic->w - from.w) / 2; }
		SDL_BlitSurfaceScaled(g_pic, &from, s, nullptr, SDL_SCALEMODE_LINEAR);
	}
	const stbtt_fontinfo *f = g_caption.empty() ? nullptr : font();
	if (!f) return s;
	std::vector<std::string> lines;
	for (size_t at = 0;;)
	{
		const size_t end = g_caption.find('\n', at);
		lines.push_back(g_caption.substr(at, end == std::string::npos ? end : end - at));
		if (end == std::string::npos) break;
		at = end + 1;
	}
	float size = float(std::max(18, h / 28)), widest = 0;
	for (const std::string &l : lines) widest = std::max(widest, width(f, l, stbtt_ScaleForMappingEmToPixels(f, size)));
	if (const float room = float(w) * 0.9f; widest > room) size = std::max(10.0f, size * room / widest);
	const float k = stbtt_ScaleForMappingEmToPixels(f, size);
	for (size_t i = 0; i < lines.size(); i++)
	{
		const float x = (float(w) - width(f, lines[i], k)) / 2, shade = std::max(1.0f, size / 12);
		const int base = int(float(h) - size - float(lines.size() - 1 - i) * size * 1.5f - size * 0.65f);
		text(s, f, lines[i], k, x + shade, base + int(shade), 0);
		text(s, f, lines[i], k, x, base, 0xFFFFFF);
	}
	return s;
}
void draw()
{
	SDL_Surface *to = g_window ? SDL_GetWindowSurface(g_window) : nullptr;
	if (to)
	{
		if (SDL_Surface *s = compose(to->w, to->h)) { SDL_BlitSurface(s, nullptr, to, nullptr); SDL_DestroySurface(s); }
		SDL_UpdateWindowSurface(g_window);
	}
	// (testing: MIDV_SPLASH_SHOT, as in ../splash.cpp)
	const char *test = std::getenv("MIDV_SPLASH_SHOT");
	RECT r{};
	if (!test || !GetClientRect(g_game, &r)) return;
	static int n = 0;
	if (SDL_Surface *s = compose(r.right, r.bottom))
	{
		std::vector<uint8_t> px(size_t(s->w) * size_t(s->h) * 4);
		for (int y = 0; y < s->h; y++)
			for (int x = 0; x < s->w; x++)
			{
				const uint32_t v = reinterpret_cast<const uint32_t *>(static_cast<const uint8_t *>(s->pixels) + y * s->pitch)[x];
				uint8_t *p = &px[(size_t(y) * size_t(s->w) + size_t(x)) * 4];
				p[0] = uint8_t(v >> 16); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v); p[3] = 255;
			}
		png_write_rgba(std::string(test) + "_" + std::to_string(n++) + ".png", s->w, s->h, px.data());
		SDL_DestroySurface(s);
	}
}
}

void Splash::show(HWND game, const char *caption, bool world, bool offroad, bool exotica, bool calspeed)
{
	show_game(game, caption, calspeed ? 5 : exotica ? 4 : offroad ? 2 : world ? 1 : 0);
}
void Splash::show_game(HWND game, const char *caption, int kind)
{
	hide();
	if (g_kind != kind)
	{
		SDL_DestroySurface(g_pic);
		g_pic = nullptr;
		g_kind = kind;
		static const char *const names[] = {"BACKGROUND", "WORLD_BACKGROUND", "OFFROAD_BACKGROUND", "BACKGROUND", "EXOTICA_BACKGROUND", "CALSPEED_BACKGROUND", "RUSH_BACKGROUND", "ROCK_BACKGROUND", "RUSH2049_BACKGROUND", "CARTFURY_BACKGROUND"};
		if (HRSRC res = FindResourceA(nullptr, names[kind >= 0 && kind < 10 ? kind : 0], RT_RCDATA))
		{
			int w, h;
			std::vector<uint8_t> rgba;
			if (png_decode_rgba(static_cast<const uint8_t *>(LockResource(LoadResource(nullptr, res))), SizeofResource(nullptr, res), w, h, rgba))
				if (SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_XBGR8888, rgba.data(), w * 4))
				{
					g_pic = SDL_ConvertSurface(s, SDL_PIXELFORMAT_XRGB8888);
					SDL_DestroySurface(s);
				}
		}
	}
	g_caption = caption ? caption : "";
	if (!IsWindowVisible(game) && !std::getenv("MIDV_SPLASH_SHOT")) return;   // (a game window that is hidden for a test)
	g_game = game;
	if (SDL_Window *over = IsWindowVisible(game) ? midv_window(game) : nullptr)
	{
		int w = 0, h = 0;
		SDL_GetWindowSize(over, &w, &h);
		g_window = SDL_CreatePopupWindow(over, 0, 0, w, h, SDL_WINDOW_TOOLTIP | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_NOT_FOCUSABLE);
	}
	m_wnd = game;   // (shown)
	draw();
}
void Splash::set_caption(const char *caption)
{
	if (g_caption == (caption ? caption : "")) return;
	g_caption = caption ? caption : "";
	if (m_wnd) draw();
}
void Splash::hide()
{
	if (!m_wnd) return;
	if (g_window) SDL_DestroyWindow(g_window);
	g_window = nullptr;
	m_wnd = nullptr;
}

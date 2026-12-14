// Bezels: see bezel.h.
#include "bezel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "png_io.h"
#include "../config/settings.h"

bool bezel_load(const std::string &path, Bezel &b, std::string *err)
{
	b = Bezel{};
	if (!png_read_rgba(path, b.w, b.h, b.rgba, err)) return false;
	if (b.w < 16 || b.h < 16) { if (err) *err = "the picture is too small"; b = Bezel{}; return false; }
	// The screen: from the middle of the picture outwards along its middle row and column, as far as the picture is
	// transparent. (Below half covered counts as transparent: some bezels lay a faint reflection over their screen.)
	auto clear = [&](int x, int y) { return b.rgba[(size_t(y) * size_t(b.w) + size_t(x)) * 4 + 3] < 128; };
	const int cx = b.w / 2, cy = b.h / 2;
	if (!clear(cx, cy)) { if (err) *err = "no transparent screen in the middle of the picture"; b = Bezel{}; return false; }
	int x0 = cx, x1 = cx, y0 = cy, y1 = cy;
	while (x0 > 0 && clear(x0 - 1, cy)) x0--;
	while (x1 < b.w - 1 && clear(x1 + 1, cy)) x1++;
	while (y0 > 0 && clear(cx, y0 - 1)) y0--;
	while (y1 < b.h - 1 && clear(cx, y1 + 1)) y1++;
	b.sx = x0; b.sy = y0; b.sw = x1 - x0 + 1; b.sh = y1 - y0 + 1;
	if (b.sw < 8 || b.sh < 8) { if (err) *err = "the transparent screen is too small"; b = Bezel{}; return false; }
	// laid on black once here: the backends draw it as it is, and the game's picture over its screen
	for (size_t i = 0; i < b.rgba.size(); i += 4)
	{
		const unsigned a = b.rgba[i + 3];
		for (int k = 0; k < 3; k++) b.rgba[i + k] = uint8_t((b.rgba[i + k] * a + 127) / 255);
		b.rgba[i + 3] = 255;
	}
	return true;
}

std::string bezel_shape(float aspect)
{
	if (bezel_fits(aspect, 4.0f / 3.0f)) return "4:3";
	if (bezel_fits(aspect, 16.0f / 9.0f)) return "16:9";
	if (bezel_fits(aspect, 21.0f / 9.0f)) return "21:9";
	char t[32];
	std::snprintf(t, sizeof t, "%.2f:1", aspect);
	return t;
}

bool bezel_fits(float screen_aspect, float picture_aspect)
{
	return screen_aspect > 0 && picture_aspect > 0 && std::fabs(screen_aspect / picture_aspect - 1.0f) <= 0.04f;
}

std::string bezel_path(const std::string &file) { return exe_relative("bezels/" + file); }

std::vector<std::string> bezel_files()
{
	std::vector<std::string> out;
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA(exe_relative("bezels/*.png").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return out;
	do
		if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(fd.cFileName);
	while (FindNextFileA(h, &fd));
	FindClose(h);
	std::sort(out.begin(), out.end(), [](const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
	return out;
}

void bezel_place(const Bezel &b, float x0, float y0, float w, float h, float out[4])
{
	// (each direction by itself: a screen up to 4 % off the picture's shape is stretched that much, see bezel_fits)
	const float kx = w / float(b.sw), ky = h / float(b.sh);
	out[0] = x0 - float(b.sx) * kx;
	out[1] = y0 - float(b.sy) * ky;
	out[2] = out[0] + float(b.w) * kx;
	out[3] = out[1] + float(b.h) * ky;
}

// Bezels: a frame around the game's picture where the window is wider than the picture (12 December 2026).
//
// A bezel is a PNG with a transparent screen in the middle, as RetroArch's overlays and The Bezel Project's pictures are.
// The screen is found in the picture itself (bezel_load), so a picture of any size works: the bezel is scaled so that its
// screen lies exactly on the game's picture, and what reaches past the window is cut off. The same file therefore fits any
// resolution and any shape of display; the shape of its screen has to be the picture's (4:3, 16:9 or 21:9, the aspect
// setting), else it is not shown (bezel_fits). The pictures live in the folder "bezels" beside the programs, chosen per
// game in the launcher (VideoSettings::bezel_usa / _world / _offroad).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct Bezel
{
	std::vector<uint8_t> rgba;   // top-down RGBA8, already laid on black (colour times alpha, alpha 255): drawn without blending
	int w = 0, h = 0;
	int sx = 0, sy = 0, sw = 0, sh = 0;   // the screen: the transparent rectangle in the middle, in the picture's pixels
	float screen_aspect() const { return sh > 0 ? float(sw) / float(sh) : 0.0f; }
};

// reads a bezel and finds its screen; false (and why, in err) when the file cannot be read or has no transparent middle
bool bezel_load(const std::string &path, Bezel &b, std::string *err = nullptr);
// the screen's shape as a name: "4:3", "16:9", "21:9", or the ratio itself
std::string bezel_shape(float aspect);
// does a bezel with this screen fit a picture of this shape (within 4 %: a slightly different screen is stretched to fit)?
bool bezel_fits(float screen_aspect, float picture_aspect);
// the PNG files in the folder "bezels" beside the programs, by name
std::vector<std::string> bezel_files();
std::string bezel_path(const std::string &file);
// Where the bezel goes in the window: its picture scaled so that its screen covers the picture's rectangle (x0, y0, w, h in
// window pixels). out: the bezel's rectangle (x0, y0, x1, y1), parts of it outside the window.
void bezel_place(const Bezel &b, float x0, float y0, float w, float h, float out[4]);

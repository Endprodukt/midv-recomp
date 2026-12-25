// Cruis'n Exotica's game program (the Zeus 2 board, src/machine/midzeus2.*): the window, the picture, the pace, the
// sound, the controls and the save, around MidZeus2 - the V-Unit games' program is src/main_win.cpp, which calls this
// for --app exotica / --play exotica.
#pragma once

#include <string>
#include <windows.h>

struct Settings;
struct VideoSettings;
struct VideoOptions;
class InputHub;
class Controls;

// the V-Unit games' video options (src/main_win.cpp), for Cruis'n Exotica's GPU picture as well
extern int g_view_h;   // the window's client height, once known (supersampling)
int render_scale(const VideoSettings &v, int wide_margin, int rows = 400, int cols = 512);
VideoOptions make_video_options(const VideoSettings &v);

// runs the game until its window is closed; returns the program's exit code
int exotica_run(HINSTANCE hi, const std::string &cmdline, Settings &S, const std::string &ini, InputHub &hub, Controls &controls);

// California Speed's game program (the Seattle board, src/machine/seattle.*): the window, the picture, the pace, the
// sound, the controls and the save, around Seattle - the V-Unit games' program is src/main_win.cpp, which calls this for
// --app calspeed / --play calspeed, as it calls Cruis'n Exotica's (src/main_zeus2_win.h).
#pragma once

#include <string>
#include <windows.h>

struct Settings;
class InputHub;
class Controls;

// runs the game until its window is closed; returns the program's exit code
int calspeed_run(HINSTANCE hi, const std::string &cmdline, Settings &S, const std::string &ini, InputHub &hub, Controls &controls);

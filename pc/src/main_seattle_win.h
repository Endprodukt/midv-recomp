// The game program of California Speed (the Seattle board, src/machine/seattle.*), of San Francisco Rush and San
// Francisco Rush The Rock (its relative, the Flagstaff board) and of San Francisco Rush 2049: the window, the picture, the pace, the
// sound, the controls and the save, around Seattle - the V-Unit games' program is src/main_win.cpp, which calls this for
// --app calspeed | rush | rock | rush2049 (--play likewise), as it calls Cruis'n Exotica's (src/main_zeus2_win.h).
#pragma once

#include <string>
#include <windows.h>

struct Settings;
class InputHub;
class Controls;

// runs the game until its window is closed; returns the program's exit code
// (game: settings.h kGameCalspeed, kGameRush, kGameRock or kGame2049)
int seattle_run(int game, HINSTANCE hi, const std::string &cmdline, Settings &S, const std::string &ini, InputHub &hub, Controls &controls);

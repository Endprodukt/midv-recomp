// recomp.log beside the programs, for the reports of players: every start of a game with its time, this build, the PC
// (Windows, processor, memory, graphics cards, display) and the settings that decide how the game runs; a crash with
// the place it happened at. The games write the rest themselves (what was loaded, the pace at the end, the link).
// And the report file the launcher saves: the PC, the settings, the ends of recomp.log and network.log in one text.
#pragma once

#include <string>

struct Settings;

namespace game_log {
// Windows, processor, memory, graphics cards, the display's mode
std::string system_line();
// A game starts: the older part of a long file goes, the start's line is written, and from here on a crash is noted
// (quiet: without the message on the screen, for tests).
void start(const std::string &version, const Settings &s, const char *renderer, bool quiet);
// The report file's text (ini: the settings' file). Public addresses and invite codes are taken out.
std::string report(const std::string &ini);
}

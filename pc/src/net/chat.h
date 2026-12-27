// The chat of linked play (docs/NETWORK.md, "Chat"): what the players of a room write to each other, in the waiting room
// and in the games it starts. One for the program: the waiting room (waitroom.h) and the games' link (machine/vunit_comm.h)
// carry the lines, the launcher's Multiplayer page and the box over a game's picture show and take them.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace chat {

constexpr size_t kMost = 120;            // letters in a line

struct Line { std::string name, text; bool mine = false; double at = 0; };   // at: now() when it came

double now();                            // seconds
// UTF-8 with the letters the menu's font has (Latin, with umlauts and accents), nothing else, at most kMost of them;
// no "|" (the waiting room's lines are divided by it)
std::string clean(const std::string &text);

void add(const std::string &name, const std::string &text, bool mine = false);
std::vector<Line> lines();               // the last sixty
size_t count();                          // all since the program began: whether there are new ones
void clear();

// who carries a line now. me: this player's name. off: nobody is there (any more) who could read it
enum class Way { None, Room, Link };
void way(Way way, bool on, const std::string &me = {});
bool ready();
bool say(const std::string &text);       // this player's line: shown at once, and on its way. false: empty, or nobody there
bool take(Way way, std::string &text);   // (the way's side) the next line to go out

// at most eight lines in ten seconds from one player: more are left out
struct Limit { double at[8] = {}; int n = 0; bool ok(); };

}

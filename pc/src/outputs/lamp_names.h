#pragma once
// What the numbered lamp outputs of the games after the V-Unit drive on the cabinet, as names beside MAME's.
// The V-Unit games send their lamps under the names of the game's lamp test (outputs.cpp: START, VIEW 1 ...); the later
// boards' games sent MAME's numbers alone (lamp0 ...). They send both now (the user, 25 December 2026: "Lampen-Outputs
// bitte korrekt benennen" - and nothing that is set up may stop working, so a lamp tool's file that says lamp3 still
// matches): MAME's name as ever, and for each lamp that is known this name too, after the list that was there.
//   San Francisco Rush, The Rock: the Rock's source (OS/config.h: LA_ABORT 0x8, LA_MUSIC 0x10, LA_VIEW3 0x20, LA_VIEW2
//     0x40, LA_VIEW1 0x80, LA_LEADER 0x100, LA_WINNER 0x200) and MAME's sfrush.lay - the views run backwards.
//   Rush 2049 and its Special Edition: the two tables of the game's switch test (it lights a button's lamp while the
//     button is held) and MAME's sf2049.lay; the leader lamp is the wheel board's bit 12, lamp8.
//   California Speed: MAME's calspeed.lay (lamp4 to lamp7 have no name there or anywhere found: numbers only).
//   CART Fury: the views' three by the overlays, which light the view that is on (8015D144 and its relatives) - they run backwards; START by
//     the screens that wait for it (coin_start_handler's); lamp5 burns while the car can boost and goes out with it: BOOST.
//   Cruis'n Exotica: the game's LAMP TEST (START, VIEW 1-3, MARQUEE LAMP 1 / 2) and MAME's crusnexo.lay.
// The button with the note on it is MUSIC on the Rush cabinets; it is RADIO here as in the other games and the bindings.
#include <cstddef>
#include "../config/settings.h"

struct LampName { int lamp; const char *name; };

inline const LampName *lamp_names(int game, size_t &count)
{
	static const LampName rush[] = {{3, "ABORT"}, {4, "RADIO"}, {7, "VIEW 1"}, {6, "VIEW 2"}, {5, "VIEW 3"}, {8, "LEADER"}, {9, "WINNER"}};
	static const LampName rush2049[] = {{0, "ABORT"}, {5, "RADIO"}, {1, "VIEW 1"}, {2, "VIEW 2"}, {3, "VIEW 3"}, {8, "LEADER"}};
	static const LampName calspeed[] = {{0, "START"}, {1, "VIEW 1"}, {2, "VIEW 2"}, {3, "VIEW 3"}};
	static const LampName exotica[] = {{0, "START"}, {1, "VIEW 1"}, {2, "VIEW 2"}, {3, "VIEW 3"}, {6, "MARQUEE 1"}, {7, "MARQUEE 2"}};
	static const LampName fury[] = {{0, "START"}, {3, "VIEW 1"}, {2, "VIEW 2"}, {1, "VIEW 3"}, {5, "BOOST"}};
	switch (game)
	{
	case kGameRush: case kGameRock: count = sizeof(rush) / sizeof(rush[0]); return rush;
	case kGame2049: count = sizeof(rush2049) / sizeof(rush2049[0]); return rush2049;
	case kGameCalspeed: count = sizeof(calspeed) / sizeof(calspeed[0]); return calspeed;
	case kGameFury: count = sizeof(fury) / sizeof(fury[0]); return fury;
	case kGameExotica: count = sizeof(exotica) / sizeof(exotica[0]); return exotica;
	}
	count = 0;
	return nullptr;
}

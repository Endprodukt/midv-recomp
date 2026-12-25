// The operator options of San Francisco Rush (1.06) and San Francisco Rush The Rock (1.2), "Game Options" and "Coin
// Options" of the service menu, as the board's CMOS keeps them: for the launcher's Game page and the game program, which
// writes the launcher's values into the save at each start.
//
// The games keep one record like California Speed's (calspeed_options.h: the same Hamming code over the bytes), of 0x5A
// bytes in Rush and 0x68 in The Rock, at CMOS word 0 and again behind it. eer_gets / eer_puts (8008A968 / 8008AA40, The
// Rock 800867DC / 800868B4) read and write a setting by its number: a table word (800CA1A0 / 800D6828) with its first
// nibble in bits 5..12 and its nibbles - 1 in bits 13..15. Rush: 14h the coin options (nibbles 59..66), 16h the game
// options (75..82); The Rock: 16h (63..70), 18h (79..86), 19h the tracks' difficulty (87..94) and 1Ah their laps (95..102).
// The menus' tables (Rush 800BFC40 and 800CAD78, The Rock 800CB0C0, 800D7734, 800CB32C and 800CB6E8) name each field with a
// byte before its title, the first bit times 8 plus the width, and mark the factory value with a "*". (The Rock has a
// second set at 800D7F5C and 800D81AB, laps and difficulty of four tracks in one word: game_init does not read it so.)
// Checked against the saves both games make at a first start: every field at its factory value.
#pragma once

#include "calspeed_options.h"

namespace rush_options {

using Option = calspeed_options::Option;
enum { kCoin = 0, kGame = 1, kTracks = 2, kLaps = 3, kWords = 4 };

struct Layout { int bytes, nibble[kWords]; };   // (nibble 0: the game has no such word)
inline const Layout &layout(bool rock)
{
	static const Layout rush = {0x5a, {59, 75, 0, 0}}, the_rock = {0x68, {63, 79, 87, 95}};
	return rock ? the_rock : rush;
}

inline const Option *options(bool rock, int &n)
{
	static const char *const no_yes[] = {"No", "Yes"};
	static const char *const off_on[] = {"Off", "On"};
	static const char *const disabled[] = {"Disabled", "Enabled"};
	static const char *const audio[] = {"None", "Sound effects only", "Effects and music", "Music only"};
	static const char *const difficulty[] = {"Easy", "Medium", "Hard"};
	static const char *const free_difficulty[] = {"Easy", "Medium", "Hard", "Real hard"};
	static const char *const colour_rush[] = {"Red", "Green", "Blue", "Purple", "Yellow", "Cyan", "Black", "Orange"};
	static const char *const colour_rock[] = {"Red", "Green", "Blue", "Purple", "Yellow", "Teal", "Black", "Orange"};
	static const char *const force[] = {"Light", "Normal", "Hard"};
	static const char *const language[] = {"English", "Japanese"};
	static const char *const units[] = {"Miles per hour", "Kilometers per hour"};
	static const char *const winner[] = {"Off", "Free game"};
	static const char *const grade[] = {"A (easiest)", "B", "C", "D", "E", "F", "G", "H (hardest)"};
	static const char *const laps[] = {"1", "2", "3", "4", "5", "6", "7", "8"};
	static const char *const coins[] = {"1 Coin", "2 Coins", "3 Coins", "4 Coins", "5 Coins", "6 Coins", "7 Coins", "8 Coins", "9 Coins",
		"10 Coins", "11 Coins", "12 Coins"};
	static const char *const bonus[] = {"None", "2 coins give 1", "3 coins give 1", "3 coins give 2", "4 coins give 1", "4 coins give 2",
		"5 coins give 1", "5 coins give 2", "5 coins give 3", "6 coins give 1", "6 coins give 2", "6 coins give 3", "7 coins give 1",
		"7 coins give 2", "7 coins give 3", "7 coins give 4", "8 coins give 1", "8 coins give 2", "8 coins give 3", "8 coins give 4",
		"9 coins give 1", "9 coins give 2", "9 coins give 3", "9 coins give 4", "9 coins give 5", "10 coins give 1", "10 coins give 2",
		"10 coins give 3", "10 coins give 4", "10 coins give 5"};
	static const char *const tournament_help = "The tournament's setup and its screens, on linked cabinets.";
	static const char *const force_help = "The strength of the wheel's motor as the game drives it (the game's own setting; the force "
		"feedback page scales it further).";
	static const char *const colour_help = "The colour of this cabinet's car, and with it the cabinet's place among linked ones: every "
		"cabinet of a link needs its own. Linked play sets it by itself (the cabinet number of the room); this value is for a game without a link.";
	static const char *const shifter_help = "Disabled: the cabinet has no gear lever, every car is an automatic.";
	static const Option rush[] = {
		{"free_play", "Free play", "No coins needed.", kCoin, 0, 1, 0, no_yes, 2},
		{"cost_start", "Start game cost", "", kCoin, 5, 4, 2, coins, 12},
		{"cost_continue", "Continue game cost", "", kCoin, 1, 4, 2, coins, 12},
		{"bonus", "Bonus for quantity buy-in", "", kCoin, 9, 5, 0, bonus, 30},
		{"winner", "Winner options", "What the winner of a linked race gets.", kCoin, 16, 1, 0, winner, 2},
		{"difficulty", "Game difficulty", "", kGame, 5, 2, 1, difficulty, 3},
		{"car_colour", "Car colour", colour_help, kGame, 7, 3, 0, colour_rush, 8},
		{"damage", "Car damage", "", kGame, 10, 1, 1, disabled, 2},
		{"markers", "Player car markers", "The arrows over the other players' cars in a linked race.", kGame, 11, 1, 1, disabled, 2},
		{"wheel_force", "Steering wheel force", force_help, kGame, 12, 2, 1, force, 3},
		{"shifter", "Shifter", shifter_help, kGame, 16, 1, 1, disabled, 2},
		{"units", "Speed units", "", kGame, 15, 1, 0, units, 2},
		{"language", "Language", "", kGame, 14, 1, 0, language, 2},
		{"audio", "Audio in attract", "", kGame, 3, 2, 2, audio, 4},
		{"auto_clear", "Auto-clear high scores", "", kGame, 29, 1, 1, no_yes, 2},
		{"censor", "Censor high score table", "", kGame, 2, 1, 1, no_yes, 2},
		{"tournament", "Tournament setup", tournament_help, kGame, 0, 2, 0, off_on, 2},
		{"tournament_info", "Tournament info screen", "", kGame, 17, 1, 0, off_on, 2},
	};
	static const Option the_rock[] = {
		{"free_play", "Free play", "No coins needed.", kCoin, 0, 1, 0, no_yes, 2},
		{"cost_start", "Start game cost", "", kCoin, 5, 4, 2, coins, 12},
		{"cost_continue", "Continue game cost", "", kCoin, 1, 4, 2, coins, 12},
		{"bonus", "Bonus for quantity buy-in", "", kCoin, 9, 5, 0, bonus, 30},
		{"car_colour", "Car colour", colour_help, kGame, 7, 3, 0, colour_rock, 8},
		{"damage", "Car damage", "", kGame, 10, 1, 1, disabled, 2},
		{"markers", "Player car markers", "The arrows over the other players' cars in a linked race.", kGame, 11, 1, 1, disabled, 2},
		{"wheel_force", "Steering wheel force", force_help, kGame, 12, 2, 1, force, 3},
		{"shifter", "Shifter", shifter_help, kGame, 16, 1, 1, disabled, 2},
		{"units", "Speed units", "", kGame, 15, 1, 0, units, 2},
		{"language", "Language", "", kGame, 14, 1, 0, language, 2},
		{"audio", "Audio in attract", "", kGame, 3, 2, 2, audio, 4},
		{"auto_clear", "Auto-clear high scores", "After 2000 games, or 200 games without a new high score.", kGame, 29, 1, 1, no_yes, 2},
		{"censor", "Censor high score table", "", kGame, 2, 1, 1, no_yes, 2},
		{"tournament_info", "Tournament info screen", "", kGame, 17, 1, 0, off_on, 2},
		{"winner", "Free game for the winner", "", kTracks, 0, 1, 0, off_on, 2},
		{"winner_difficulty", "Free game difficulty", "Applies only with a free game for the winner.", kTracks, 1, 2, 2, free_difficulty, 4},
		{"track_1", "Track 1 difficulty", "", kTracks, 4, 3, 2, grade, 8},
		{"track_2", "Track 2 difficulty", "", kTracks, 7, 3, 3, grade, 8},
		{"track_3", "Track 3 difficulty", "", kTracks, 10, 3, 3, grade, 8},
		{"track_4", "Track 4 difficulty", "", kTracks, 13, 3, 3, grade, 8},
		{"track_5", "Track 5 difficulty", "", kTracks, 16, 3, 3, grade, 8},
		{"track_6", "Track 6 difficulty", "", kTracks, 19, 3, 3, grade, 8},
		{"track_7", "Track 7 difficulty", "", kTracks, 22, 3, 3, grade, 8},
		{"laps_1", "Track 1 laps", "", kLaps, 1, 3, 1, laps, 8},
		{"laps_2", "Track 2 laps", "", kLaps, 4, 3, 2, laps, 8},
		{"laps_3", "Track 3 laps", "", kLaps, 7, 3, 1, laps, 8},
		{"laps_4", "Track 4 laps", "", kLaps, 10, 3, 2, laps, 8},
		{"laps_5", "Track 5 laps", "", kLaps, 13, 3, 2, laps, 8},
		{"laps_6", "Track 6 laps", "", kLaps, 16, 3, 1, laps, 8},
		{"laps_7", "Track 7 laps", "", kLaps, 19, 3, 1, laps, 8},
	};
	n = rock ? int(sizeof(the_rock) / sizeof(the_rock[0])) : int(sizeof(rush) / sizeof(rush[0]));
	return rock ? the_rock : rush;
}

// the save's settings (the record, else its copy); false when neither holds (no save yet: a CMOS that was never written
// or is all zeros has the right parity in The Rock's record, but is none)
inline bool read(const uint32_t *cmos, bool rock, uint8_t (&rec)[0x68], uint32_t (&word)[kWords])
{
	const Layout &l = layout(rock);
	auto holds = [&](int start) {
		if (!calspeed_options::decode_bytes(cmos, start, rec, l.bytes)) return false;
		for (int i = 1; i < l.bytes; i++) if (rec[i] != rec[0]) return true;
		return false;
	};
	if (!holds(0) && !holds(calspeed_options::record_words(l.bytes))) return false;
	for (int i = 0; i < kWords; i++) word[i] = l.nibble[i] ? calspeed_options::get_nibbles(rec, l.nibble[i]) : 0u;
	return true;
}

// the options `get(key, value)` names into the save's record (both copies); false when the save has no record yet (a
// first start: the game makes it with its factory values, the options go in at the start after)
template <class Get> inline bool apply(uint32_t *cmos, bool rock, Get get)
{
	const Layout &l = layout(rock);
	uint8_t rec[0x68] = {};
	uint32_t word[kWords] = {};
	if (!read(cmos, rock, rec, word)) return false;
	int n = 0;
	const Option *t = options(rock, n);
	for (int i = 0; i < n; i++)
	{
		int v = 0;
		if (get(t[i].key, v) && v >= 0 && v < t[i].count) word[t[i].adj] = calspeed_options::with_field(word[t[i].adj], t[i], v);
	}
	for (int i = 0; i < kWords; i++) if (l.nibble[i]) calspeed_options::set_nibbles(rec, l.nibble[i], word[i]);
	calspeed_options::encode_bytes(cmos, 0, rec, l.bytes);
	calspeed_options::encode_bytes(cmos, calspeed_options::record_words(l.bytes), rec, l.bytes);
	return true;
}

} // namespace rush_options

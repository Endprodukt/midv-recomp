// The operator options of San Francisco Rush 2049 (1.04), "Game Options", "Track Options", "Lap Options" and "Coin
// Options" of the service menu, as the board's timekeeper memory keeps them: for the launcher's Game page and the game
// program, which writes the launcher's values into the save at each start.
//
// The game keeps one record like California Speed's and Rush's (calspeed_options.h: the same Hamming code over the bytes),
// of 0x7E bytes, at byte 0 of the timekeeper's memory and again behind it (byte 135). The timekeeper is a byte-wide
// memory: the board holds four of its bytes in each word (Seattle::cmos_words). The settings are runs of nibbles of the
// record: the coin options (nibbles 73..80), the game options (89..96), the tracks' difficulty (97..104) and their laps
// (105..112). The menus' tables (800F7530, 800F787C, 800F7BDC and 801121A4) name each field with a byte before its
// title, the first bit times 8 plus the width, and mark the factory value with a "*"; a "?" before a title hides the
// field (the sixth track, the cheat modes). Checked against the save the game makes at a first start: every field at
// its factory value.
//
// The Special Edition (MAME's sf2049se, 1.00) keeps a longer record, 0xC7 bytes with its copy at byte 208: the coin
// options at nibble 76, the game options at 92, the tracks' difficulty at 100 and their laps at 108. Its game options
// lie at other bits (its tables at 80111168, 801114A4, 8011186C and 8012C6FC), it has seven tracks, and neither the
// T-shirt offer nor the bonus for buying several games at once.
#pragma once

#include "calspeed_options.h"

namespace rush2049_options {

using Option = calspeed_options::Option;
enum { kCoin = 0, kGame = 1, kTracks = 2, kLaps = 3, kWords = 4 };
constexpr int kBytes = 0xc7, kCopy = 208;   // (the longer record's bytes and its copy's place: room for either)
// a record's bytes, its copy's place (calspeed_options::record_words(bytes)) and the nibbles its four words begin at
struct Layout { int bytes, copy, nibble[kWords]; };
inline const Layout &layout(bool se)
{
	static const Layout first = {0x7e, 135, {73, 89, 97, 105}}, special = {0xc7, 208, {76, 92, 100, 108}};
	return se ? special : first;
}

inline const Option *options(bool se, int &n)
{
	static const char *const no_yes[] = {"No", "Yes"};
	static const char *const disabled[] = {"Disabled", "Enabled"};
	static const char *const audio[] = {"None", "Sound effects only", "Effects and music", "Music only"};
	static const char *const cabinet[] = {"1", "2", "3", "4", "5", "6", "7", "8"};
	static const char *const force[] = {"Light", "Normal", "Hard"};
	static const char *const language[] = {"English", "French", "German", "Italian", "Japanese", "Spanish"};
	static const char *const voice[] = {"English", "French", "German", "Italian", "Spanish"};
	static const char *const units[] = {"Miles per hour", "Kilometers per hour"};
	static const char *const days[] = {"1 day", "3 days", "5 days", "7 days", "14 days", "30 days", "90 days", "365 days"};
	static const char *const keep[] = {"1 day", "7 days", "31 days", "90 days"};
	static const char *const free_games[] = {"Disabled", "5 % of all games", "10 % of all games", "15 % of all games"};
	static const char *const grade[] = {"A (easiest)", "B", "C", "D", "E", "F", "G", "H (hardest)"};
	static const char *const laps[] = {"1", "2", "3", "4", "5", "6", "7", "8"};
	static const char *const coins[] = {"1 Coin", "2 Coins", "3 Coins", "4 Coins", "5 Coins", "6 Coins", "7 Coins", "8 Coins", "9 Coins",
		"10 Coins", "11 Coins", "12 Coins"};
	static const char *const bonus[] = {"None", "2 coins give 1", "3 coins give 1", "3 coins give 2", "4 coins give 1", "4 coins give 2",
		"5 coins give 1", "5 coins give 2", "5 coins give 3", "6 coins give 1", "6 coins give 2", "6 coins give 3", "7 coins give 1",
		"7 coins give 2", "7 coins give 3", "7 coins give 4", "8 coins give 1", "8 coins give 2", "8 coins give 3", "8 coins give 4",
		"9 coins give 1", "9 coins give 2", "9 coins give 3", "9 coins give 4", "9 coins give 5", "10 coins give 1", "10 coins give 2",
		"10 coins give 3", "10 coins give 4", "10 coins give 5"};
	static const char *const force_help = "The strength of the wheel's motor as the game drives it (the game's own setting; the force "
		"feedback page scales it further).";
	static const char *const cabinet_help = "This cabinet's number among linked ones: every cabinet of a link needs its own. Linked play "
		"sets it by itself (the cabinet number of the room); this value is for a game without a link.";
	static const char *const shifter_help = "Disabled: the cabinet has no gear lever, every car is an automatic.";
	static const Option t[] = {
		{"free_play", "Free play", "No coins needed.", kCoin, 0, 1, 0, no_yes, 2},
		{"cost_start", "Start game cost", "", kCoin, 5, 4, 2, coins, 12},
		{"cost_continue", "Continue game cost", "", kCoin, 1, 4, 2, coins, 12},
		{"bonus", "Bonus for quantity buy-in", "", kCoin, 9, 5, 0, bonus, 30},
		{"cabinet", "Cabinet number", cabinet_help, kGame, 12, 3, 0, cabinet, 8},
		{"wheel_force", "Steering wheel force", force_help, kGame, 15, 2, 1, force, 3},
		{"shifter", "Shifter", shifter_help, kGame, 24, 1, 1, disabled, 2},
		{"units", "Speed units", "", kGame, 23, 1, 0, units, 2},
		{"language", "Language", "", kGame, 17, 3, 0, language, 6},
		{"audio_language", "Audio language", "", kGame, 20, 3, 0, voice, 5},
		{"audio", "Audio in attract", "", kGame, 10, 2, 2, audio, 4},
		{"censor", "Censor high score table", "", kGame, 6, 1, 1, no_yes, 2},
		{"erase_days", "Erase a player's score after", "A player who has not played for longer than this loses the place in the table.", kGame, 2, 3, 5, days, 8},
		{"phantoms", "Keep phantom photons for", "The recorded laps of the best drivers, shown as ghost cars.", kGame, 8, 2, 1, keep, 4},
		{"no_shirt_offer", "Disable T-shirt offer", "", kGame, 7, 1, 0, no_yes, 2},
		{"free_games", "Free games awarded", "", kTracks, 0, 2, 0, free_games, 4},
		{"track_1", "Track 1 difficulty", "", kTracks, 3, 3, 2, grade, 8},
		{"track_2", "Track 2 difficulty", "", kTracks, 6, 3, 2, grade, 8},
		{"track_3", "Track 3 difficulty", "", kTracks, 9, 3, 2, grade, 8},
		{"track_4", "Track 4 difficulty", "", kTracks, 12, 3, 2, grade, 8},
		{"track_5", "Track 5 difficulty", "", kTracks, 15, 3, 2, grade, 8},
		{"laps_1", "Track 1 laps", "", kLaps, 1, 3, 2, laps, 8},
		{"laps_2", "Track 2 laps", "", kLaps, 4, 3, 2, laps, 8},
		{"laps_3", "Track 3 laps", "", kLaps, 7, 3, 2, laps, 8},
		{"laps_4", "Track 4 laps", "", kLaps, 10, 3, 2, laps, 8},
		{"laps_5", "Track 5 laps", "", kLaps, 13, 3, 2, laps, 8},
	};
	static const Option special[] = {
		{"free_play", "Free play", "No coins needed.", kCoin, 0, 1, 0, no_yes, 2},
		{"cost_start", "Start game cost", "", kCoin, 5, 4, 2, coins, 12},
		{"cost_continue", "Continue game cost", "", kCoin, 1, 4, 2, coins, 12},
		{"cabinet", "Cabinet number", cabinet_help, kGame, 9, 3, 0, cabinet, 8},
		{"wheel_force", "Steering wheel force", force_help, kGame, 12, 2, 1, force, 3},
		{"shifter", "Shifter", shifter_help, kGame, 21, 1, 1, disabled, 2},
		{"units", "Speed units", "", kGame, 20, 1, 0, units, 2},
		{"language", "Language", "", kGame, 14, 3, 0, language, 6},
		{"audio_language", "Audio language", "", kGame, 17, 3, 0, voice, 5},
		{"audio", "Audio in attract", "", kGame, 7, 2, 2, audio, 4},
		{"censor", "Censor high score table", "", kGame, 4, 1, 1, no_yes, 2},
		{"erase_days", "Erase a player's score after", "A player who has not played for longer than this loses the place in the table.", kGame, 0, 3, 5, days, 8},
		{"phantoms", "Keep phantom photons for", "The recorded laps of the best drivers, shown as ghost cars.", kGame, 5, 2, 1, keep, 4},
		{"free_games", "Free games awarded", "", kTracks, 0, 2, 0, free_games, 4},
		{"track_1", "Track 1 difficulty", "", kTracks, 3, 3, 2, grade, 8},
		{"track_2", "Track 2 difficulty", "", kTracks, 6, 3, 2, grade, 8},
		{"track_3", "Track 3 difficulty", "", kTracks, 9, 3, 2, grade, 8},
		{"track_4", "Track 4 difficulty", "", kTracks, 12, 3, 2, grade, 8},
		{"track_5", "Track 5 difficulty", "", kTracks, 15, 3, 2, grade, 8},
		{"track_6", "Track 6 difficulty", "", kTracks, 18, 3, 2, grade, 8},
		{"track_7", "Track 7 difficulty", "", kTracks, 21, 3, 2, grade, 8},
		{"laps_1", "Track 1 laps", "", kLaps, 1, 3, 2, laps, 8},
		{"laps_2", "Track 2 laps", "", kLaps, 4, 3, 2, laps, 8},
		{"laps_3", "Track 3 laps", "", kLaps, 7, 3, 2, laps, 8},
		{"laps_4", "Track 4 laps", "", kLaps, 10, 3, 2, laps, 8},
		{"laps_5", "Track 5 laps", "", kLaps, 13, 3, 2, laps, 8},
		{"laps_6", "Track 6 laps", "", kLaps, 16, 3, 2, laps, 8},
		{"laps_7", "Track 7 laps", "", kLaps, 19, 3, 2, laps, 8},
	};
	n = se ? int(sizeof(special) / sizeof(special[0])) : int(sizeof(t) / sizeof(t[0]));
	return se ? special : t;
}

// the timekeeper's bytes of a record with its parity, one in each word as calspeed_options reads them, and back
inline void unpack(const uint32_t *cmos, int start, uint32_t *words, int count)
{
	for (int i = 0; i < count; i++) words[i] = (cmos[(start + i) >> 2] >> (8 * ((start + i) & 3))) & 0xffu;
}
inline void pack(uint32_t *cmos, int start, const uint32_t *words, int count)
{
	for (int i = 0; i < count; i++)
	{
		const int sh = 8 * ((start + i) & 3);
		uint32_t &w = cmos[(start + i) >> 2];
		w = (w & ~(0xffu << sh)) | ((words[i] & 0xffu) << sh);
	}
}

// the save's settings (the record, else its copy); false when neither holds (no save yet)
inline bool read(const uint32_t *cmos, bool se, uint8_t (&rec)[kBytes], uint32_t (&word)[kWords])
{
	const Layout &l = layout(se);
	auto holds = [&](int start) {
		uint32_t w[kCopy];
		unpack(cmos, start, w, l.copy);
		if (!calspeed_options::decode_bytes(w, 0, rec, l.bytes)) return false;
		for (int i = 1; i < l.bytes; i++) if (rec[i] != rec[0]) return true;
		return false;
	};
	if (!holds(0) && !holds(l.copy)) return false;
	for (int i = 0; i < kWords; i++) word[i] = calspeed_options::get_nibbles(rec, l.nibble[i]);
	return true;
}

// the record with its parity into the save, both copies
inline void write(uint32_t *cmos, bool se, const uint8_t (&rec)[kBytes])
{
	const Layout &l = layout(se);
	uint32_t w[kCopy] = {};
	calspeed_options::encode_bytes(w, 0, rec, l.bytes);
	pack(cmos, 0, w, l.copy);
	pack(cmos, l.copy, w, l.copy);
}

// the options `get(key, value)` names into the save's record (both copies); false when the save has no record yet
template <class Get> inline bool apply(uint32_t *cmos, bool se, Get get)
{
	const Layout &l = layout(se);
	uint8_t rec[kBytes] = {};
	uint32_t word[kWords] = {};
	if (!read(cmos, se, rec, word)) return false;
	int n = 0;
	const Option *t = options(se, n);
	for (int i = 0; i < n; i++)
	{
		int v = 0;
		if (get(t[i].key, v) && v >= 0 && v < t[i].count) word[t[i].adj] = calspeed_options::with_field(word[t[i].adj], t[i], v);
	}
	for (int i = 0; i < kWords; i++) calspeed_options::set_nibbles(rec, l.nibble[i], word[i]);
	write(cmos, se, rec);
	return true;
}

} // namespace rush2049_options

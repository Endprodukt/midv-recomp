// San Francisco Rush 2049 (MAME sf2049, and its Special Edition, sf2049se): where the programs keep what the PC version
// reads or changes. The disk holds the program as an ELF file without names; the functions were found by their likeness
// to San Francisco Rush's, whose disk has the names (tools/rush_syms.py), and by what they do; the Special Edition's by
// their likeness to 1.04's. docs/RUSH2049.md. The addresses in the comments are 1.04's.
#pragma once

#include <cstdint>

namespace r49 {

struct Table
{
// the game's main routine (Rush's game) and its first word: the table is for this program
uint32_t kGame, kGameWord;
// the game's state (Rush's gstate): game's switch runs it
uint32_t kState;

// the refreshes the main loop (8004A098) shows a picture for at least: 2 in a game, set by 8004A1E8
uint32_t kFields;

// the 3D engine draws its windows (Rush's MB_DrawList): four records of E4 bytes, the first is the whole picture's
uint32_t kDrawWindows, kWindow;
// the picture's width in pixels (640)
uint32_t kScreenWidth;
// A picture placed in the world - the dust and smoke behind the cars - is drawn by kSprite ($f12 x of its middle, $a3
// half its width; the left side to 0x10($sp), the right to 0x18($sp)), which leaves it out when it lies beside the screen
// (its left against the screen's width, read at the entry; then, from kSpriteRight on, its right side in $f12 against 0)
// and cuts it to the screen: from kSpriteLeft on the left side ($f3) against 0, then the right ($f12) against the width
// still held in $f5. kSpriteEnd is where it leaves. The dust's own function tells before whether a puff is on the screen:
// from kDustLeft on it works the puff's place out with the window's record in $a1 (+8 the middle's x) and tests its right
// side against 0, from kDustRight on its left side ($f3, x; 0x48($sp) holds x for the call) against the width; kDustOut
// is where a puff not drawn goes. (The Special Edition: x is in $f1 there and at 0x50($sp) - kDustX, kDustXStack.)
uint32_t kSprite, kSpriteWord, kSpriteRight, kSpriteLeft, kSpriteEnd;
uint32_t kDustLeft, kDustLeftWord, kDustRight, kDustOut;
int kDustX; uint32_t kDustXStack;

// An object's drawing (80095AB0) chooses the object's level of detail by its distance: the model's record ($s2) has the
// number of levels at +8 and a level every 0x20 bytes, nearest first, each with the square of the distance up to which
// it is the one (+0xC; 0: up to any). At kLevels the square of the object's distance is in $f20 and the loop over the
// levels begins; beyond the last level's distance the object is not drawn.
uint32_t kLevels, kLevelsWord;
// Every object goes through one drawing function (80095F64: a0 its matrix, the place at +24h; a1 the level; a2 the
// instance, the model's record at +58h), at once or later out of the sorted list. kDrawEnd: where it returns, and the
// block before that, which runs on into it.
uint32_t kDraw, kDrawWord, kDrawEnd[2];

// The game waits for the next vertical blank in three small loops that only read the interrupt's count of them
// (kVblanks): kWaitNext (until it is not $s0 any more), kWaitFields (until it is $v1 further than $s0) and kWaitOne
// (until it is not $v1 any more). Each turn is a block of its own.
uint32_t kVblanks;
uint32_t kWaitNext, kWaitFields, kWaitOne;
uint32_t kWaitNextWords[3];
uint32_t kWaitFieldsWords[5];
uint32_t kWaitOneWords[3];

// The selection screens (80082A78, called by game in the states Track and Car): which of them is up - 8 "just play" or
// "join Team Rush", 0 the tracks, 1 the cars, 2 the transmission, 5 to 7 the number and the name of a Team Rush driver
// (3 and 4: nothing to choose) - and the entry the wheel stands at (a byte)
// (the Special Edition's screens are written anew: 0 the tracks, 2 the cars, 3 the transmission, and the entry is a word;
// kSelectIdle: the screens with nothing to choose, a bit each)
uint32_t kSelectScreen, kSelectEntry, kSelectIdle;

// The cars' physical models (Rush's model): eight records of A88 bytes, the cabinet's own is the one of the byte kNode
// (80057E0C). The record's members are Rush's with small shifts (rush_telemetry.cpp).
uint32_t kModel, kModelSize, kNode;
// (the model's members that lie elsewhere in the Special Edition: how upright the car is, the gear, the revs, the four
// wheels' ground, what the body touches - two floats -, the word that counts while the car is taken away, how far each
// wheel's spring is pressed in - four floats, feet)
uint32_t kUpright, kGear, kRevs, kGround, kBody, kAway, kTravel;
};

inline const Table &table(bool se)
{
	static const Table first = {
		0x80038EAC, 0x27BDFFB8, 0x81213034, 0x81213080, 0x8009362C, 0x8132E530, 0x81213494,
		0x80096DAC, 0x3C02810E, 0x80096E4C, 0x80096E7C, 0x800970F4,
		0x80074594, 0x3C013F80, 0x80074604, 0x800746B0, 3, 0x48,
		0x80095B84, 0x0240202D,
		0x80095F64, 0x27BDFFA0, {0x8009655C, 0x80096558},
		0x81213074, 0x8004A0DC, 0x8004A124, 0x8004A14C,
		{0x8C623074, 0x1202FFFE, 0x0200882D}, {0x8C823074, 0x00501023, 0x0043102B, 0x1440FFFC, 0x00000000}, {0x8C823074, 0x1062FFFE, 0x0200882D},
		0x806A3288, 0x806A322C, (1u << 3) | (1u << 4),
		0x81245F00, 0xA88, 0x81213026,
		0x35c, 0x3a4, 0x3d8, 0x7a0, 0x15c, 0x8b4, 0x658,
	};
	// (Special Edition 1.00: the sprite function begins two instructions earlier, with the picture's half width in $a3)
	static const Table special = {
		0x80037C60, 0x27BDFFB8, 0x8106705C, 0x810670A8, 0x8009FE80, 0x811AAB50, 0x810673E0,
		0x800A3D74, 0x44874800, 0x800A3E08, 0x800A3E38, 0x800A40B0,
		0x80078310, 0x3C013F80, 0x80078394, 0x80078444, 1, 0x50,
		0x800A25B0, 0x0240202D,
		0x800A2990, 0x27BDFFA0, {0x800A3020, 0x800A301C},
		0x8106709C, 0x80049108, 0x80049150, 0x80049178,
		{0x8C62709C, 0x1202FFFE, 0x0200882D}, {0x8C82709C, 0x00501023, 0x0043102B, 0x1440FFFC, 0x00000000}, {0x8C82709C, 0x1062FFFE, 0x0200882D},
		0x80F2E1CC, 0x80F2E154, 0,
		0x8109AAB0, 0xA7C, 0x8106704E,
		0x2b0, 0x3c8, 0x3fc, 0x7a4, 0x150, 0x8b0, 0x65c,
	};
	return se ? special : first;
}

// the state's values (followed through a game, 25 December 2026; the Special Edition's are the same)
namespace state { enum : uint32_t { Attract = 0, Track = 4, Car = 6, Race = 8, RaceEnd = 9, GameOver = 10, Load = 12, Go = 13, Countdown = 14, Begin = 16 }; }

}

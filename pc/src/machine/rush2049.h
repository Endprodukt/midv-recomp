// San Francisco Rush 2049 (MAME sf2049): where its program keeps what the PC version reads or changes. The disk holds the
// program as an ELF file without names; the functions were found by their likeness to San Francisco Rush's, whose disk has
// the names (tools/rush_syms.py), and by what they do. docs/RUSH2049.md.
#pragma once

#include <cstdint>

namespace r49 {

// the game's main routine (Rush's game) and its first word: the table is for this program
constexpr uint32_t kGame = 0x80038EAC, kGameWord = 0x27BDFFB8;
// the game's state (Rush's gstate): game's switch runs it
constexpr uint32_t kState = 0x81213034;

// the refreshes the main loop (8004A098) shows a picture for at least: 2 in a game, set by 8004A1E8
constexpr uint32_t kFields = 0x81213080;

// the 3D engine draws its windows (Rush's MB_DrawList): four records of E4 bytes, the first is the whole picture's
constexpr uint32_t kDrawWindows = 0x8009362C, kWindow = 0x8132E530;
// the picture's width in pixels (640)
constexpr uint32_t kScreenWidth = 0x81213494;
// A picture placed in the world - the dust and smoke behind the cars - is drawn by kSprite ($f12 x of its middle, $a3
// half its width; the left side to 0x10($sp), the right to 0x18($sp)), which leaves it out when it lies beside the screen
// (its left against the screen's width, read at the entry; then, from kSpriteRight on, its right side in $f12 against 0)
// and cuts it to the screen: from kSpriteLeft on the left side ($f3) against 0, then the right ($f12) against the width
// still held in $f5. kSpriteEnd is where it leaves. The dust's own function tells before whether a puff is on the screen:
// from kDustLeft on it works the puff's place out with the window's record in $a1 (+8 the middle's x) and tests its right
// side against 0, from kDustRight on its left side ($f3, x; 0x48($sp) holds x for the call) against the width; kDustOut
// is where a puff not drawn goes.
constexpr uint32_t kSprite = 0x80096DAC, kSpriteWord = 0x3C02810E, kSpriteRight = 0x80096E4C, kSpriteLeft = 0x80096E7C, kSpriteEnd = 0x800970F4;
constexpr uint32_t kDustLeft = 0x80074594, kDustLeftWord = 0x3C013F80, kDustRight = 0x80074604, kDustOut = 0x800746B0;

// An object's drawing (80095AB0) chooses the object's level of detail by its distance: the model's record ($s2) has the
// number of levels at +8 and a level every 0x20 bytes, nearest first, each with the square of the distance up to which
// it is the one (+0xC; 0: up to any). At kLevels the square of the object's distance is in $f20 and the loop over the
// levels begins; beyond the last level's distance the object is not drawn.
constexpr uint32_t kLevels = 0x80095B84, kLevelsWord = 0x0240202D;

// The game waits for the next vertical blank in three small loops that only read the interrupt's count of them
// (kVblanks): kWaitNext (until it is not $s0 any more), kWaitFields (until it is $v1 further than $s0) and kWaitOne
// (until it is not $v1 any more). Each turn is a block of its own.
constexpr uint32_t kVblanks = 0x81213074;
constexpr uint32_t kWaitNext = 0x8004A0DC, kWaitFields = 0x8004A124, kWaitOne = 0x8004A14C;
constexpr uint32_t kWaitNextWords[3] = {0x8C623074, 0x1202FFFE, 0x0200882D};
constexpr uint32_t kWaitFieldsWords[5] = {0x8C823074, 0x00501023, 0x0043102B, 0x1440FFFC, 0x00000000};
constexpr uint32_t kWaitOneWords[3] = {0x8C823074, 0x1062FFFE, 0x0200882D};

// The selection screens (80082A78, called by game in the states Track and Car): which of them is up - 8 "just play" or
// "join Team Rush", 0 the tracks, 1 the cars, 2 the transmission, 5 to 7 the number and the name of a Team Rush driver
// (3 and 4: nothing to choose) - and the entry the wheel stands at (a byte)
constexpr uint32_t kSelectScreen = 0x806A3288, kSelectEntry = 0x806A322C;

// The cars' physical models (Rush's model): eight records of A88 bytes, the cabinet's own is the one of the byte kNode
// (80057E0C). The record's members are Rush's with small shifts (rush_telemetry.cpp).
constexpr uint32_t kModel = 0x81245F00, kModelSize = 0xA88, kNode = 0x81213026;

// the state's values (followed through a game, 25 December 2026)
namespace state { enum : uint32_t { Attract = 0, Track = 4, Car = 6, Race = 8, RaceEnd = 9, GameOver = 10, Load = 12, Go = 13, Countdown = 14, Begin = 16 }; }

}

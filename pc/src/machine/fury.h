// CART Fury Championship Racing 1.00 (MAME cartfury): where the program keeps what the PC version reads or changes. The
// disk holds no names for the program; the functions were found by the names in its own error messages and by what they do.
// docs/CARTFURY.md.
#pragma once

#include <cstdint>

namespace fury {

// the picture's width: the game runs at 512 x 384 (640 x 480 only while the board starts)
inline constexpr int kWidth = 512;

// The game's state: the main process's switch (80110560, a table of 78h entries) runs it every frame
inline constexpr uint32_t kState = 0x8068AB74;
namespace state {
	enum : uint32_t
	{
		Attract = 0x2c,        // (below it: the attract mode's screens)
		Track = 0x30, InitialsSeason = 0x34, InitialsSim = 0x38, Driver = 0x3c, Style = 0x40,                                       // (chosen with the wheel; the states around them fade)
		Race = 0x47, RaceLinked = 0x49, RaceEnd = 0x4a, RaceEnd2 = 0x4b,                 // (46h and 48h load)
		Qualifying = 0x4d, SimRace = 0x50, SimRaceLinked = 0x52, SimEnd = 0x53, SimEnd2 = 0x54,
	};
}

// The level is drawn by one of two functions, each called from the switch once a frame - alone and in the attract mode, and
// with other cabinets. Each moves the cars, calls the camera (through kCamera), the overlays' update, and draws everything
// of the world: the track's sectors, the objects, the sky. kLevel: the functions, their first words, where they go on after
// the camera, and the block they end with.
struct Level { uint32_t entry, word, after_camera, end; };
inline constexpr Level kLevels[2] = {
	{ 0x8015871C, 0x27BDFFD0, 0x8015878C, 0x80158A34 },
	{ 0x80158D8C, 0x27BDFFD0, 0x80158F7C, 0x80159224 },
};

// frames left until the race's end screens (824 at the finish line or when the time has run out), 0 before
inline constexpr uint32_t kEnding = 0x80700614;

// what the wheel has chosen on those three screens (80176ECC, 8017E04C, 8014DFC0)
inline constexpr uint32_t kTrackChosen = 0x807025DC, kDriverChosen = 0x807516F8, kStyleChosen = 0x80720BF4;
// the initials before the simulator and the season: five bytes for each cabinet, and which of them is this one's
inline constexpr uint32_t kInitials = 0x80734608, kInitialsOf = 0x8070D54C;

// The kernel's wait for vertical blanks: the test at a turn's end, two of its instructions, the instructions of a turn that
// goes on (its two calls' included), its clock and the time the wait began
inline constexpr uint32_t kWait = 0x80014A1C, kTime = 0x8002B440, kWaitSince = 0x8002B428;
inline constexpr int kWaitTurn = 46;
inline constexpr struct { uint32_t at, word; } kWaitWords[] = {{0x80014A1C, 0x8E820000}, {0x8001499C, 0x0C001124}};
// the game's start goes on here once it has read its save (cmos_powerup, 80113608, has returned)
inline constexpr uint32_t kSaveRead = 0x8011103C;

// The camera: its scale (pixels for a slope of 1; 400) and the picture's middle, written by every camera function.
inline constexpr uint32_t kFocal = 0x805CC720, kMiddleX = 0x805D1738, kMiddleY = 0x805D1740;
// its direction (radians, -pi to pi)
inline constexpr uint32_t kHeading = 0x8068AAC0;
// The sectors of the track that are drawn, the first and the last (the track is a ring of them). The camera functions take
// them from the record of the track's piece the camera is at (kPiece): kPieceSeen holds a pair for every 9 degrees of the
// camera's direction, 20 for 0 to pi and then 20 for 0 to -pi. (80161018)
inline constexpr uint32_t kSectorFirst = 0x805CB1CC, kSectorLast = 0x806FCC78, kPiece = 0x806E3F60, kPieceSeen = 0x12C;
// the sectors' records (68h bytes each): the first and the last one
inline constexpr uint32_t kSectors = 0x805CBC2C, kSectorsEnd = 0x8076D7C4, kSectorSize = 0x68;

// The level of detail of a car (80129050), of its wheels (801698DC) and of the loose parts (8019DFA8) goes by the distance
// times this percentage: 100, more while the game's pictures come late (8016332C).
inline constexpr uint32_t kDetail = 0x806FCC7C;

// Every function that draws the world works its corners out itself: x = kMiddleX + slope * scale / distance, left out or cut
// where it is below 0 or above the picture's width. The width is a constant beside each function's code, one for each
// place that reads it: these are the world's. kMiddles: the picture's middle in the three functions that have it as a
// constant too.
inline constexpr uint32_t kWidths[] = {
	0x8022078C, 0x802207B0, 0x80220844, 0x802236F4, 0x80223710, 0x8022372C, 0x80223748, 0x8022378C,
	0x802237A8, 0x802237C4, 0x802237E0, 0x8022392C, 0x80223948, 0x80223964, 0x80223980, 0x80223AD0,
	0x80223AEC, 0x80223B08, 0x80223B24, 0x80223B54, 0x80223B68, 0x80223B7C, 0x80223B90, 0x80223C10,
	0x80223C18, 0x80223C1C, 0x80223C3C, 0x80223C58, 0x80223C60, 0x80223C64, 0x80223CA4, 0x80223CFC,
	0x80223D18, 0x80223D44, 0x80223D64, 0x80223E20, 0x80223E4C, 0x80223E68, 0x80223E78, 0x80223E90,
	0x80226220, 0x80226244, 0x802262D4, 0x802275C8, 0x802275D8, 0x802276D8, 0x80227898, 0x802278A4,
	0x802278AC, 0x802278D4, 0x802279E4, 0x802279EC, 0x8022A5B4, 0x8022A5C0, 0x8022A5C8, 0x8022A5F0,
	0x8022A60C, 0x8022F2C8, 0x8022F2D0, 0x8022F360, 0x8022F368, 0x8022F414, 0x8022F41C, 0x8022F4A8,
	0x8022F4B0, 0x8022F4B8, 0x8022F4C0, 0x8022F4E0, 0x8022F4E8, 0x8022F580, 0x8022F5E0, 0x8022F604,
	0x8022F8EC, 0x8022F8F4, 0x8022FA04, 0x8022FA0C, 0x8022FA14, 0x8022FA1C, 0x8022FB08, 0x8022FB1C,
	0x8022FB30, 0x8022FB44, 0x802311FC, 0x80231224
};
// The player's car (rush_telemetry.cpp lists its members) and the seconds a frame stands for
inline constexpr uint32_t kCar = 0x8068AC00, kStep = 0x8073F318;
inline constexpr uint32_t kMiddles[] = {
	0x80223D28, 0x80223D3C, 0x80223D50, 0x80223E00, 0x80223E10, 0x80223E30, 0x80223E44, 0x80223E60
};

}

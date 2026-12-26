// The launcher's look for a new release (the user, 26 December 2026: "Mach das der launcher beim Start selbst guckt ob es
// updates gibt und diese auch installiert"): asks GitHub for the project's releases, says what is new since this one, and,
// on the player's word, downloads the package for this system, checks it and puts its files in the place of the old ones.
// Nothing here draws: launcher.cpp shows it (draw_update). STATUS.md, "The launcher's updates".
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace update {

enum class State
{
	Idle,          // nothing asked yet
	Checking,
	UpToDate,
	Available,     // `version` with its `news`: install() is the next step
	Downloading,   // done / total bytes
	Unpacking,     // done / total bytes
	Ready,         // the new files are in place: end the program and restart()
	Failed         // `error`; what was there before is as it was
};

struct Line { enum Kind { Heading, Bullet, Text } kind; std::string text; };   // (the release notes, taken apart)

struct Info
{
	State state = State::Idle;
	std::string version;         // the new release ("0.8.0")
	std::string page;            // its page on GitHub
	std::vector<Line> news;      // what is new since this program's release
	std::string error;
	bool installing = false;     // (Failed: while installing, not while asking)
	uint64_t done = 0, total = 0;
};

const char *own_version();
// false: RecompLauncher has started the program. It installs the releases itself, and stops when it finds files changed.
bool allowed();
// (testing aids: CRUISN_UPDATE_HAVE=<version> is taken for this program's, CRUISN_UPDATE_FEED=http://127.0.0.1:<port>/<file>
// for GitHub's list)
bool testing();

Info info();
void check();       // in the background
void install();     // in the background; after Available or Failed
void cancel();      // a download that runs: ends it, what it left is removed
void finish();      // waits for an install that runs (the launcher's window closes)
void clean_up();    // at the launcher's start, in the background: the old files an update left
bool restart(const std::string &args);   // starts the program again, the new one

} // namespace update

// The Linux build's start, and the platform parts Linux has no counterpart for.
#include "base.h"
#include "window.h"
#include "../stall_watch.h"
#include "../vblank_clock.h"

#include <cstdlib>
#include <string>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR cmdline, int);

int main(int argc, char **argv)
{
	// one line, as Windows gives it; an argument with a space in it in quotes
	std::string line;
	for (int i = 1; i < argc; i++)
	{
		const std::string a = argv[i];
		if (i > 1) line += ' ';
		line += a.find(' ') == std::string::npos ? a : "\"" + a + "\"";
	}
	midv_sdl();   // (from the thread that has the windows)
	return WinMain(nullptr, nullptr, line.data(), 0);
}

// ---- the watcher of the frame loop (--perf): it stops a thread and reads its stack, which is a debugger's work here
namespace stallwatch {
void start(const std::string &, double) {}
void beat() {}
void stop() {}
}

// ---- the display's vertical blanks as times: the presentation engines tell them, the desktop does not
namespace vblank_clock {
bool start() { return false; }
void stop() {}
std::vector<double> times() { return {}; }
void write(const std::string &) {}
bool wait_next() { return false; }
}

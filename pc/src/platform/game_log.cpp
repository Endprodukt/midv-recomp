#include "platform/game_log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include "config/settings.h"
#include "net/room.h"

namespace {
std::string g_version;
bool g_quiet = false;

std::string now_text()
{
	SYSTEMTIME t;
	GetLocalTime(&t);
	char b[40];
	std::snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
	return b;
}

// the end of a file, from a line's beginning
std::string file_tail(const std::string &path, long bytes)
{
	std::string out;
	if (FILE *f = std::fopen(path.c_str(), "rb"))
	{
		std::fseek(f, 0, SEEK_END);
		const long size = std::ftell(f);
		const long from = size > bytes ? size - bytes : 0;
		std::fseek(f, from, SEEK_SET);
		out.resize(size_t(size - from));
		out.resize(std::fread(out.data(), 1, out.size(), f));
		std::fclose(f);
		if (from && out.find('\n') != std::string::npos) out.erase(0, out.find('\n') + 1);
	}
	return out;
}

// an address of the program as its module and the place in it ("usa-4.5.dll+1A2B3C")
std::string place(const void *at)
{
	char b[MAX_PATH + 40];
	HMODULE mod = nullptr;
	char file[MAX_PATH] = {};
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCSTR>(at), &mod) && mod &&
	    GetModuleFileNameA(mod, file, MAX_PATH))
	{
		const char *name = std::max(std::strrchr(file, '\\'), std::strrchr(file, '/'));
		std::snprintf(b, sizeof b, "%s+%llX", name ? name + 1 : file, static_cast<unsigned long long>(static_cast<const char *>(at) - reinterpret_cast<const char *>(mod)));
	}
	else std::snprintf(b, sizeof b, "%p", at);
	return b;
}

LONG WINAPI crashed(EXCEPTION_POINTERS *e)
{
	static LONG once = 0;
	if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
	const EXCEPTION_RECORD *r = e->ExceptionRecord;
	std::string line = g_version + " CRASH " + now_text() + ": exception ";
	char b[96];
	std::snprintf(b, sizeof b, "%08lX", r->ExceptionCode);
	line += b;
	if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters > 1)
	{
		std::snprintf(b, sizeof b, " (%s address %p)", r->ExceptionInformation[0] == 1 ? "writing" : r->ExceptionInformation[0] == 8 ? "running" : "reading",
		              reinterpret_cast<void *>(r->ExceptionInformation[1]));
		line += b;
	}
	line += " at " + place(r->ExceptionAddress) + "; called from:";
	// (the return addresses on the stack that lie in a module, nearest first)
	void *frames[32];
	const USHORT n = RtlCaptureStackBackTrace(0, 32, frames, nullptr);
	for (USHORT i = 0; i < n; i++) line += " " + place(frames[i]);
	if (FILE *f = std::fopen(exe_relative("recomp.log").c_str(), "a")) { std::fprintf(f, "%s\n", line.c_str()); std::fclose(f); }
	if (g_quiet) TerminateProcess(GetCurrentProcess(), 3);   // (a test: no dialog of Windows either)
	else
		MessageBoxA(nullptr, "The game has stopped because of an error in the program.\n\nWhere it happened is written in recomp.log beside the programs. "
		                     "Please report it with that file, or with the report file the launcher saves (Network / Link > Trouble).",
		            "MidV Recomp", MB_ICONERROR | MB_TASKMODAL);
	return EXCEPTION_CONTINUE_SEARCH;
}

// Public IPv4 addresses and invite codes out of a text that may be posted (addresses of the own network stay: they
// say nothing about the player and tell which way a connection went).
std::string masked(const std::string &s)
{
	std::string out;
	for (size_t i = 0; i < s.size();)
	{
		const bool word_start = i == 0 || !(std::isalnum(static_cast<unsigned char>(s[i - 1])) || s[i - 1] == '.' || s[i - 1] == '-');
		if (word_start && std::isdigit(static_cast<unsigned char>(s[i])))
		{
			unsigned v[4] = {}; int len = 0;
			if (std::sscanf(s.c_str() + i, "%3u.%3u.%3u.%3u%n", &v[0], &v[1], &v[2], &v[3], &len) == 4 && v[0] < 256 && v[1] < 256 && v[2] < 256 && v[3] < 256)
			{
				const bool own = v[0] == 10 || v[0] == 127 || (v[0] == 192 && v[1] == 168) || (v[0] == 172 && v[1] >= 16 && v[1] < 32) || (v[0] == 169 && v[1] == 254) || v[0] == 0;
				out += own ? s.substr(i, size_t(len)) : std::string("<public address>");
				i += size_t(len);
				continue;
			}
		}
		// (an invite code: XXXX-XXXX-XXXX, capital letters and digits)
		if (word_start && i + 14 <= s.size() && s[i + 4] == '-' && s[i + 9] == '-')
		{
			bool code = true;
			for (size_t k = 0; k < 14 && code; k++)
				if (k != 4 && k != 9) code = std::isdigit(static_cast<unsigned char>(s[i + k])) || std::isupper(static_cast<unsigned char>(s[i + k]));
			if (code && (i + 14 == s.size() || !std::isalnum(static_cast<unsigned char>(s[i + 14])))) { out += "<invite code>"; i += 14; continue; }
		}
		// (a private room's code, in the settings' file)
		if (word_start && s.compare(i, 16, "room_password = ") == 0)
		{
			const size_t end = std::min(s.find_first_of("\r\n", i), s.size());
			out += end > i + 16 ? "room_password = <hidden>" : "room_password = ";
			i = end;
			continue;
		}
		out += s[i++];
	}
	return out;
}
}

namespace game_log {

std::string system_line()
{
	std::string out;
	char b[256];
#ifndef _WIN32
	std::string name = "Linux";
	if (FILE *f = std::fopen("/etc/os-release", "r"))
	{
		while (std::fgets(b, sizeof b, f))
			if (std::strncmp(b, "PRETTY_NAME=", 12) == 0) { name = b + 12; std::erase(name, '"'); std::erase(name, '\n'); }
		std::fclose(f);
	}
	out += name;
#else
	// (the version Windows itself has, not the one it tells a program without a manifest)
	using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
	OSVERSIONINFOW v{};
	v.dwOSVersionInfoSize = sizeof v;
	if (auto get = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion")); get && get(&v) == 0)
	{
		std::snprintf(b, sizeof b, "Windows %lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
		out += b;
	}
#endif
	int id[4] = {};
	__cpuid(id, int(0x80000000u));
	if (unsigned(id[0]) >= 0x80000004u)
	{
		char brand[49] = {};
		for (int k = 0; k < 3; k++) { __cpuid(id, int(0x80000002u) + k); std::memcpy(brand + 16 * k, id, 16); }
		std::string name = brand;
		while (!name.empty() && name.front() == ' ') name.erase(0, 1);
		while (!name.empty() && name.back() == ' ') name.pop_back();
		out += "; processor " + name;
	}
	std::snprintf(b, sizeof b, " (%u threads)", std::thread::hardware_concurrency());
	out += b;
	MEMORYSTATUSEX mem{};
	mem.dwLength = sizeof mem;
	if (GlobalMemoryStatusEx(&mem)) { std::snprintf(b, sizeof b, "; %.1f GB memory, %.1f GB free", double(mem.ullTotalPhys) / 1073741824.0, double(mem.ullAvailPhys) / 1073741824.0); out += b; }
	std::vector<std::string> cards;
	DISPLAY_DEVICEA dd{};
	dd.cb = sizeof dd;
	for (DWORD i = 0; EnumDisplayDevicesA(nullptr, i, &dd, 0); i++)
		if (dd.DeviceString[0] && std::find(cards.begin(), cards.end(), dd.DeviceString) == cards.end()) cards.push_back(dd.DeviceString);
	for (size_t i = 0; i < cards.size(); i++) out += (i ? ", " : "; graphics: ") + cards[i];
	DEVMODEA dm{};
	dm.dmSize = sizeof dm;
	if (EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &dm))
	{
		std::snprintf(b, sizeof b, "; main display %lu x %lu at %lu Hz", dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency);
		out += b;
	}
	return out;
}

void start(const std::string &version, const Settings &s, const char *renderer, bool quiet)
{
	const std::string path = exe_relative("recomp.log");
	// (the older part of a long file goes)
	if (FILE *f = std::fopen(path.c_str(), "rb"))
	{
		std::fseek(f, 0, SEEK_END);
		const long size = std::ftell(f);
		std::fclose(f);
		if (size > 600000)
		{
			const std::string keep = file_tail(path, 200000);
			if (FILE *o = std::fopen(path.c_str(), "wb")) { std::fwrite(keep.data(), 1, keep.size(), o); std::fclose(o); }
		}
	}
	const VideoSettings &v = s.video;
	if (FILE *f = std::fopen(path.c_str(), "a"))
	{
		std::fprintf(f, "%s START %s, built " __DATE__ "; %s\n", version.c_str(), now_text().c_str(), system_line().c_str());
		std::fprintf(f, "%s settings: renderer %s, internal resolution %dx, supersampling %d, aspect %d, widescreen %d, draw distance %d, vsync %d, display sync %d, "
		                "steady cadence %d; link %s%s, smoothing %d\n",
		             version.c_str(), renderer, v.internal_scale, v.supersampling, int(v.aspect), int(v.widescreen_hack), v.draw_distance, int(v.vsync), int(v.display_sync),
		             int(s.steady_cadence), s.network.mode == 1 ? "host" : s.network.mode == 2 ? "guest" : "off", s.network.room_mode ? " (online room)" : "", int(s.network.smooth));
		std::fclose(f);
	}
	g_version = version;
	g_quiet = quiet;
	SetUnhandledExceptionFilter(crashed);
	if (std::getenv("MIDV_CRASH_TEST")) { volatile int *nowhere = nullptr; *nowhere = 1; }   // (testing aid: what a crash leaves in the file)
}

std::string report(const std::string &ini)
{
	std::string out = "MidV Recomp report, " + now_text() + ", built " __DATE__ "\n" + system_line() + "\n";
	out += "\n---- the settings (" + ini + "; the link's addresses removed)\n";
	{
		std::string text = file_tail(ini, 200000), kept;
		for (size_t a = 0; a < text.size();)
		{
			size_t e = text.find('\n', a);
			if (e == std::string::npos) e = text.size();
			std::string line = text.substr(a, e - a);
			if (!line.empty() && line.back() == '\r') line.pop_back();
			for (const char *key : {"address", "room_address", "lobby"})
				if (line.rfind(std::string(key) + " =", 0) == 0) line = std::string(key) + " = (removed)";
			kept += line + "\n";
			a = e + 1;
		}
		out += masked(kept);
	}
	out += "\n---- recomp.log (its end)\n" + masked(file_tail(exe_relative("recomp.log"), 60000));
	out += "\n---- network.log (its end)\n" + masked(room::log_tail(60000));
	return out;
}

}

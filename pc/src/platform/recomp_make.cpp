#include "recomp_make.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <windows.h>
#ifndef _WIN32
#include <unistd.h>
#endif

// the compiler: Zig on Windows (it brings its own C++ library), the system's on Linux
#ifdef _WIN32
#define SEP "\\"
#define COMPILE " c++ -c -O2 -target x86_64-windows-gnu -std=c++20 -Wno-invalid-offsetof -fno-sanitize=all"
#define LINK " c++ -shared -target x86_64-windows-gnu"
#else
#define SEP "/"
#define COMPILE " -c -O2 -fPIC -std=c++20 -w -fno-strict-aliasing -fwrapv -ffp-contract=off -fno-gnu-unique -fvisibility=hidden"
#define LINK " -shared -static-libstdc++ -static-libgcc -Wl,-Bsymbolic,-s"
#endif

namespace {

bool exists(const std::string &p) { return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::string read_file(const std::string &p)
{
	std::string s;
	if (FILE *f = std::fopen(p.c_str(), "rb"))
	{
		char buf[4096]; size_t n;
		while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
		std::fclose(f);
	}
	return s;
}

void remove_tree(const std::string &dir)
{
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
	if (h != INVALID_HANDLE_VALUE)
	{
		do
		{
			const std::string n = fd.cFileName;
			if (n == "." || n == "..") continue;
			const std::string p = dir + "\\" + n;
			if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) remove_tree(p);
			else DeleteFileA(p.c_str());
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	RemoveDirectoryA(dir.c_str());
}

// the files of a folder whose names begin with `prefix` and end with `suffix`, sorted
std::vector<std::string> files_of(const std::string &dir, const std::string &prefix, const std::string &suffix)
{
	std::vector<std::string> out;
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "\\" + prefix + "*" + suffix).c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return out;
	do out.push_back(dir + "\\" + fd.cFileName); while (FindNextFileA(h, &fd));
	FindClose(h);
	std::sort(out.begin(), out.end());
	return out;
}

// the program's environment with `extra` (NAME=value) added or replacing what is there, as CreateProcess wants it
std::string environment(const std::vector<std::string> &extra)
{
	std::vector<std::string> vars;
	if (char *env = GetEnvironmentStringsA())
	{
		for (const char *p = env; *p; p += std::strlen(p) + 1) vars.push_back(p);
		FreeEnvironmentStringsA(env);
	}
	for (const std::string &e : extra)
	{
		const std::string name = e.substr(0, e.find('=') + 1);
		vars.erase(std::remove_if(vars.begin(), vars.end(), [&](const std::string &v) { return _strnicmp(v.c_str(), name.c_str(), name.size()) == 0; }), vars.end());
		vars.push_back(e);
	}
	std::string block;
	for (const std::string &v : vars) { block += v; block += '\0'; }
	block += '\0';
	return block;
}

// The processes started here (the recompiler, the compiler and whatever it starts itself) are in one job: they end when
// the attempt is given up (end_all) and when this program ends, however it ends.
HANDLE job()
{
	static HANDLE h = [] {
		HANDLE j = CreateJobObjectA(nullptr, nullptr);
		if (j)
		{
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
			info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
			SetInformationJobObject(j, JobObjectExtendedLimitInformation, &info, sizeof(info));
		}
		return j;
	}();
	return h;
}
void end_all()
{
	if (job()) TerminateJobObject(job(), 1);
	Sleep(200);   // (their files are free a moment later)
}

// starts a hidden process whose output goes to `log_path`; nullptr when it cannot be started
HANDLE start(const std::string &cmd, const std::string &cwd, const std::string &env, const std::string &log_path)
{
	SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
	HANDLE out = CreateFileA(log_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	STARTUPINFOA si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	si.hStdOutput = si.hStdError = out;
	si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	PROCESS_INFORMATION pi{};
	std::string c = cmd;
	const BOOL ok = CreateProcessA(nullptr, c.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_SUSPENDED,
	                               const_cast<char *>(env.c_str()), cwd.c_str(), &si, &pi);
	if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
	if (!ok) return nullptr;
	if (job()) AssignProcessToJobObject(job(), pi.hProcess);
	ResumeThread(pi.hThread);
	CloseHandle(pi.hThread);
	return pi.hProcess;
}

// waits for the process, calling ui.idle; false when it failed or the wait was given up (then everything is ended)
bool wait_for(HANDLE h, const RecompBuildStep &ui)
{
	bool given_up = false;
	while (WaitForSingleObject(h, 50) == WAIT_TIMEOUT)
		if (!given_up && ui.idle && !ui.idle()) { given_up = true; end_all(); }
	DWORD code = 1;
	GetExitCodeProcess(h, &code);
	CloseHandle(h);
	return code == 0 && !given_up;
}

std::string quote(const std::string &s) { return "\"" + s + "\""; }

}

RecompMade recomp_make(const RecompTools &tools, const std::string &rom_zip, const std::string &version, int steady,
                       const std::string &dll, const std::string &work, const std::string &cache, const RecompBuildStep &ui, std::string &log)
{
	remove_tree(work);
	CreateDirectoryA(work.c_str(), nullptr);
	// (the window was closed while it was being made: no failure)
	auto given_up = [&]() {
		if (!ui.idle || ui.idle()) return false;
		end_all();
		remove_tree(work);
		log = "given up";
		return true;
	};
	auto fail = [&](const std::string &why) { log = why + " (see " + work + ")"; return RecompMade::Failed; };
	SYSTEM_INFO si{};
	GetSystemInfo(&si);
	const size_t cores = std::max<DWORD>(1, si.dwNumberOfProcessors);

	// 1. the machine started from the ROMs, so that the game's own loaders put the programs into memory (1200 frames, no
	//    coin, nobody plays); the code is then found in memory and every block of both programs written as C++, in as
	//    many files as can be compiled side by side. CRUISN_RECOMP_PLAY=1 in the environment: a race is driven as well
	//    (4000 frames) - the module is the same but for the blocks as the run cut them, and the recompiler's report says
	//    whether anything ran where the search found no code.
	if (ui.say) ui.say("Recompiling the game from your ROMs\nreading the program");
	{
		const char *play_env = std::getenv("CRUISN_RECOMP_PLAY");
		const bool play = play_env && play_env[0] == '1';
		std::vector<std::string> extra = {"DEFAULT_NV=1", "NORASTER=1", "STEADY=" + std::to_string(steady),
		                                        "RECOMP_OUT=" + work + SEP "p", "RECOMP_NAME=" + version,
		                                        "RECOMP_PARTS=" + std::to_string(std::clamp<size_t>(cores, 8, 24)), "RECOMP_DCS_PARTS=2"};
		// (the Seattle and Vegas boards' MIPS program by the lean generator, mips3_recomp_lean.h: all its features; a
		//  RECOMP_LEAN already in the environment stays, 0 for the other generator. The V-Unit and Zeus tools do not read it.
		//  Linux: the generator before. GCC did not get through the lean files, docs/PERFORMANCE.md)
#ifdef _WIN32
		if (!std::getenv("RECOMP_LEAN")) extra.push_back("RECOMP_LEAN=63");
#endif
		if (play) extra.push_back("AUTOPILOT=1");
		// (California Speed, the Seattle board: the boot ROM loads the game from the hard disk, and the game loads more of
		//  itself; its attract mode with the 3D begins after about 2100 frames. The recompiler follows what runs until then,
		//  both programs, the sound program's in the RECOMP_DCS_PARTS files as the other games'; then the service menu's sound
		//  tests from frame 3000 (not earlier: the attract's race until then is where the run sees the race's blocks begin), whose code of the sound program the game never runs otherwise: main_seattle_headless.cpp
		//  --service-tour. San Francisco Rush and The Rock, the same board's Flagstaff variant: the attract mode until its
		//  race. The board's own test program lies in Rush's memory only until the game is loaded over it: a second picture
		//  of the memory at frame 200. San Francisco Rush 2049, the Vegas board: its attract mode's race begins after about
		//  4700 frames, the calibration screen's wait before it. The boot ROM's loader program lies in memory until the game is
		//  loaded over it (after frame 201), and with a save that has the calibration it goes other ways than without one: a
		//  second picture of the memory at frame 190, so that it is in the module whole. Its Special Edition waits a minute
		//  on that screen: the attract mode's race begins after about 6500 frames)
		// (CART Fury, the Vegas board: the boot ROM's loader, its own system and the loader of the game lie one after the other
		//  where the game is loaded at about frame 500: a picture of the memory of each; the attract mode's race begins after
		//  about 1900 frames. Then TEST held: the operator menu is a program of its own, loaded over the game)
		const bool seattle = version.rfind("calspeed", 0) == 0;
		const bool rush = version.rfind("sfrush", 0) == 0;
		const std::string run = version.rfind("cartfury", 0) == 0 ? " --frames 3050 --snapshot-at 200 --snapshot-at 300 --snapshot-at 460 --snapshot-at 2490 --test-at 2500 --test-len 550" : version.rfind("sf2049se", 0) == 0 ? " --frames 9000 --snapshot-at 190" : version.rfind("sf2049", 0) == 0 ? " --frames 6500 --snapshot-at 190" : version == "sfrush-1.06" ? " --frames 4000 --snapshot-at 200" : rush ? " --frames 4000" : seattle ? " --frames 8800 --service-tour 3000" : play ? " --frames 4000 --autoplay" : " --frames 1200";
		HANDLE h = start(quote(tools.generator) + " --rom " + quote(rom_zip) + " --ver " + version + run, work, environment(extra), work + "\\recompile.log");
		if (!h) return fail("the recompiler could not be started");
		if (!wait_for(h, ui)) return given_up() ? RecompMade::GivenUp : fail("the recompiler failed");
	}

	// 2. the C++ compiled, side by side (the compiler's own libraries are made once, into `cache`)
	std::vector<std::string> files = files_of(work, "p_", ".cpp");
	if (files.empty()) return fail("the recompiler wrote nothing");
	files.push_back(tools.src + "\\compat\\cruisn_rc_module.cpp");
	const std::string env = environment({"ZIG_GLOBAL_CACHE_DIR=" + cache, "ZIG_LOCAL_CACHE_DIR=" + work + "\\zig-local"});
	std::string flags = COMPILE " -I " + quote(tools.src);
#ifndef _WIN32
	flags += " -include " + quote(tools.src + "/platform/linux/msvc.h");
#endif

	size_t lanes = cores > 2 ? cores - 1 : 1;
#ifndef _WIN32   // (GCC takes one to two gigabytes for one of these files)
	lanes = std::clamp<size_t>((size_t(sysconf(_SC_PHYS_PAGES)) * size_t(sysconf(_SC_PAGESIZE)) >> 30) * 3 / 4, 1, lanes);
#endif
	std::vector<std::string> objects;
	size_t next = 0, done = 0;
	std::vector<HANDLE> running;
	std::vector<size_t> running_index;
	while (done < files.size())
	{
		while (next < files.size() && running.size() < lanes)
		{
			const std::string obj = work + "\\o_" + std::to_string(next) + ".o";
			objects.push_back(obj);
			HANDLE h = start(quote(tools.zig) + flags + " -o " + quote(obj) + " " + quote(files[next]), work, env, work + "\\cc_" + std::to_string(next) + ".log");
			if (!h) { end_all(); return fail("the compiler could not be started"); }
			running.push_back(h); running_index.push_back(next); next++;
		}
		if (ui.say)
		{
			char t[160];
			std::snprintf(t, sizeof(t), "Recompiling the game from your ROMs\ncompiling, %zu of %zu", done, files.size());
			ui.say(t);
		}
		const DWORD r = WaitForMultipleObjects(DWORD(running.size()), running.data(), FALSE, 50);
		if (r == WAIT_TIMEOUT)
		{
			if (given_up()) return RecompMade::GivenUp;
			continue;
		}
		const size_t i = r - WAIT_OBJECT_0;
		DWORD code = 1;
		GetExitCodeProcess(running[i], &code);
		CloseHandle(running[i]);
		const size_t which = running_index[i];
		running.erase(running.begin() + i); running_index.erase(running_index.begin() + i);
		if (code != 0)
		{
			end_all();
			return fail("compiling " + files[which] + " failed: " + read_file(work + "\\cc_" + std::to_string(which) + ".log").substr(0, 400));
		}
		done++;
	}

	// 3. linked into a DLL
	if (ui.say) ui.say("Recompiling the game from your ROMs\nlinking");
	{
		std::string cmd = quote(tools.zig) + LINK " -o " + quote(work + "\\module.dll");
		for (const std::string &o : objects) cmd += " " + quote(o);
		HANDLE h = start(cmd, work, env, work + "\\link.log");
		if (!h) return fail("the linker could not be started");
		if (!wait_for(h, ui)) return given_up() ? RecompMade::GivenUp : fail("linking failed: " + read_file(work + "\\link.log").substr(0, 400));
	}
	if (!MoveFileExA((work + "\\module.dll").c_str(), dll.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) return fail("the module could not be kept at " + dll);
	remove_tree(work);
	log = "made " + dll;
	return RecompMade::Yes;
}

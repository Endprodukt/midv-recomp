// Cruis'n USA.exe, Cruis'n World.exe, Off Road Challenge.exe, Cruis'n Exotica.exe, California Speed.exe, San Francisco Rush.exe,
// San Francisco Rush The Rock.exe and San Francisco Rush 2049.exe: small starters (12 December 2026; before, each was a
// whole copy of the program with all its pictures, 15 MB each). Each starts "MidV Recomp Launcher.exe" beside it with
// --app <game> in front of its own command line, so the launcher's program behaves as that game's program did (its
// game, its icon, its shortcut, a bare --play), waits for it and returns its exit code. Closing the starter (a test's
// timeout, a launcher that stops the game) ends the game with it: both are in one job of the system.
// The starter joins that job itself and the game is born in it. Until 24 December 2026 the game was created suspended,
// put into the job and resumed - the steps of a program that injects code into another, and the guessing kind of virus
// scanner said so (VirusTotal on v0.6.0: Microsoft "Wacatac.B!ml" and four more on a starter, nothing found by name).
#include <windows.h>
#include <string>

// (CMakeLists.txt names the game: CRUISN_STARTER_usa, _world, _offroad, _exotica, _calspeed, _rush, _rock, _rush2049 or _cartfury)
#if defined(CRUISN_STARTER_cartfury)
#define CRUISN_STARTER_GAME L"cartfury"
#define CRUISN_STARTER_NAME L"CART Fury"
#elif defined(CRUISN_STARTER_rush2049)
#define CRUISN_STARTER_GAME L"rush2049"
#define CRUISN_STARTER_NAME L"San Francisco Rush 2049"
#elif defined(CRUISN_STARTER_rock)
#define CRUISN_STARTER_GAME L"rock"
#define CRUISN_STARTER_NAME L"San Francisco Rush The Rock"
#elif defined(CRUISN_STARTER_rush)
#define CRUISN_STARTER_GAME L"rush"
#define CRUISN_STARTER_NAME L"San Francisco Rush"
#elif defined(CRUISN_STARTER_calspeed)
#define CRUISN_STARTER_GAME L"calspeed"
#define CRUISN_STARTER_NAME L"California Speed"
#elif defined(CRUISN_STARTER_exotica)
#define CRUISN_STARTER_GAME L"exotica"
#define CRUISN_STARTER_NAME L"Cruis'n Exotica"
#elif defined(CRUISN_STARTER_offroad)
#define CRUISN_STARTER_GAME L"offroad"
#define CRUISN_STARTER_NAME L"Off Road Challenge"
#elif defined(CRUISN_STARTER_world)
#define CRUISN_STARTER_GAME L"world"
#define CRUISN_STARTER_NAME L"Cruis'n World"
#else
#define CRUISN_STARTER_GAME L"usa"
#define CRUISN_STARTER_NAME L"Cruis'n USA"
#endif

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
	wchar_t self[MAX_PATH * 4];
	const DWORD n = GetModuleFileNameW(nullptr, self, DWORD(std::size(self)));
	if (n == 0 || n >= std::size(self)) return 1;
	std::wstring dir(self);
	dir.resize(dir.find_last_of(L"\\/") + 1);
	const std::wstring program = dir + L"MidV Recomp Launcher.exe";

	// the starter's own arguments, as they were given: everything after the program's name on the command line
	const wchar_t *rest = GetCommandLineW();
	if (*rest == L'"') { rest++; while (*rest && *rest != L'"') rest++; if (*rest) rest++; }
	else while (*rest && *rest != L' ' && *rest != L'\t') rest++;
	while (*rest == L' ' || *rest == L'\t') rest++;

	std::wstring cmd = L"\"" + program + L"\" --app " CRUISN_STARTER_GAME;
	if (*rest) cmd += L" " + std::wstring(rest);

	HANDLE job = CreateJobObjectW(nullptr, nullptr);
	if (job)
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
		// (BREAKAWAY_OK: the launcher a game from an online room starts when it ends - back in the room - leaves the job)
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
		SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
		AssignProcessToJobObject(job, GetCurrentProcess());
	}
	STARTUPINFOW si{};
	si.cb = sizeof si;
	PROCESS_INFORMATION pi{};
	if (!CreateProcessW(program.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
	{
		const std::wstring text = L"MidV Recomp Launcher.exe was not found beside this program (" + dir +
		    L").\n\n" CRUISN_STARTER_NAME L".exe starts the game through it: unpack the whole package into one folder.";
		MessageBoxW(nullptr, text.c_str(), CRUISN_STARTER_NAME, MB_OK | MB_ICONERROR);
		return 1;
	}
	// (the game's window is to come to the front as if it had been started directly)
	AllowSetForegroundWindow(pi.dwProcessId);
	CloseHandle(pi.hThread);
	WaitForSingleObject(pi.hProcess, INFINITE);
	DWORD code = 1;
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hProcess);
	// (the job's handle closes with this program: closing it here would end this program before it has returned the code)
	return int(code);
}

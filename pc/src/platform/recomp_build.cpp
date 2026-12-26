#include "recomp_build.h"

#include "cpu/tms320c3x/c3x_recomp_registry.h"
#include "machine/recomp_module.h"

#include <cstdio>
#include <windows.h>

#ifdef _WIN32
#define MODULE_EXT ".dll"
#else
#define MODULE_EXT ".so"
#endif

namespace {

bool exists(const std::string &p) { return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// size and time of the last write of a file, for the key of a module made here (a new program or another ROM file: a new module)
uint64_t stamp(const std::string &p)
{
	WIN32_FILE_ATTRIBUTE_DATA a{};
	if (!GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &a)) return 0;
	return (uint64_t(a.nFileSizeHigh) << 32 | a.nFileSizeLow) * 1000003u ^ (uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime);
}

}

bool recomp_ensure(const std::string &exe_dir, const std::string &rom_zip, const std::string &version, int steady,
                   const RecompBuildStep &ui, std::string &log)
{
	// compiled into the program: nothing to load
	for (const C3xRecompSet *s = c3x_recomp_sets(); s; s = s->next)
		if (version == s->name) { log = "compiled into the program"; return true; }

	// The module that comes with the program. (It is this build's: a module of another build is refused by its layout
	// number. It fits any ROM set of this version: a block is only used where the ROM has the same words.)
	const std::string shipped = exe_dir + "\\modules\\" + version + MODULE_EXT;
	std::string why_not;
	if (exists(shipped))
	{
		if (recomp_load_module(shipped, why_not)) { log = "loaded " + shipped; return true; }
		why_not += "; ";
	}
	// (a program started where the build puts it, bin\<configuration>: the build's own modules, two folders up - a game
	// program does not run without a module)
	if (!exists(shipped))
	{
		const std::string built = exe_dir + "\\..\\..\\modules\\" + version + MODULE_EXT;
		if (exists(built) && recomp_load_module(built, why_not)) { log = "loaded " + built; return true; }
	}

	// a module made here earlier, or made now: only with the compiler beside the program
	RecompTools tools;
	tools.generator = exe_dir + "\\compiler\\cruisn_recompile.exe";
	tools.zig = exe_dir + "\\compiler\\zig\\zig.exe";
	tools.src = exe_dir + "\\compiler\\src";
	const std::string dir = exe_dir + "\\recomp";
	char exe_path[MAX_PATH] = {};
	GetModuleFileNameA(nullptr, exe_path, MAX_PATH);
	char key[96];
	std::snprintf(key, sizeof(key), "%s-%016llX", version.c_str(), (unsigned long long)(stamp(rom_zip) * 31u ^ stamp(exe_path) ^ stamp(tools.generator)));
	const std::string dll = dir + "\\" + key + MODULE_EXT, failed = dir + "\\" + key + ".failed";
	if (exists(dll))
	{
		if (recomp_load_module(dll, log)) { log = "loaded " + dll; return true; }
		DeleteFileA(dll.c_str());   // (not a module of this program: made again)
	}
	if (exists(failed)) { log = why_not + "an earlier attempt to make one failed (" + failed + "; delete it to try again)"; return false; }
	if (!exists(tools.zig) || !exists(tools.generator) || !exists(tools.src))
	{
		log = why_not + (exists(shipped) ? "" : "no module for this version beside the program (" + shipped + ")");
		return false;
	}
	CreateDirectoryA(dir.c_str(), nullptr);
	switch (recomp_make(tools, rom_zip, version, steady, dll, dir + "\\work-" + key, dir + "\\zig-cache", ui, log))
	{
	case RecompMade::GivenUp: return false;
	case RecompMade::Failed:
		// (the slow attempt is not repeated at every start)
		if (FILE *f = std::fopen(failed.c_str(), "w")) { std::fprintf(f, "%s\n", log.c_str()); std::fclose(f); }
		return false;
	case RecompMade::Yes: break;
	}
	if (!recomp_load_module(dll, log)) return false;
	log = "made and loaded " + dll;
	return true;
}

// The game's recompiled program for a game program (tools/recomp/README.md). Beside the program:
//   modules\<version>.dll   the modules that come with the package, made when it was built (tools/recomp/mkmodule.cpp)
//   recomp\                 modules this PC made itself, when there was none for its ROM set and the compiler is there
//   compiler\               (optional) the headless machine, the cores' sources and Zig, for making one
#pragma once

#include "recomp_make.h"

// Loads the recompiled module of this version: the one that comes with the program, else one made here earlier, else it
// makes one (when the compiler is beside the program). Returns false when the program goes on without one (the
// translator does it all, as without the recompilation); `log` says which of these happened and why.
// `steady` is the schedule the game runs with (a module made here is made with the same one).
bool recomp_ensure(const std::string &exe_dir, const std::string &rom_zip, const std::string &version, int steady,
                   const RecompBuildStep &ui, std::string &log);

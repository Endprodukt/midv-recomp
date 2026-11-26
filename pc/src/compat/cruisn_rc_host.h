// What a recompiled copy of a CPU core (tools/recomp, emu_compat.h) asks the program for: calling a std::function member
// of the program's object. The copy holds the member as storage of the program's size; the program casts it back to the
// std::function it is and calls it. One pair per signature the cores use (valid: the std::function is not empty).
#pragma once

#include <cstdint>

// the interface between the program and a recompiled module (cruisn_rc_module.cpp); changed when either side changes
#define CRUISN_RC_MODULE_ABI 2u

struct CruisnRcHost
{
	bool (*b_valid)(const void *);   bool (*b_call)(const void *);                         // bool()
	bool (*v_valid)(const void *);   void (*v_call)(const void *);                         // void()
	bool (*vi_valid)(const void *);  void (*vi_call)(const void *, int);                   // void(int)
	bool (*viu_valid)(const void *); void (*viu_call)(const void *, int, uint32_t);        // void(int, uint32_t)
	bool (*ui_valid)(const void *);  uint32_t (*ui_call)(const void *, int);               // uint32_t(int)
};
// the program's table (cruisn_rc_host.cpp); a recompiled module loaded at run time has its own pointer, set when it is
// registered
extern const CruisnRcHost *cruisn_rc_host;
const CruisnRcHost *cruisn_rc_host_table();

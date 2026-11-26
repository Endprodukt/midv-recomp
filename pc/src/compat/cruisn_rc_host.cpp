// The program's side of cruisn_rc_host.h: the std::function members of the CPU cores, called for a recompiled copy.
#include "cruisn_rc_host.h"

#include <functional>

namespace {
template <class Sig> bool valid(const void *f) { return bool(*static_cast<const std::function<Sig> *>(f)); }
const CruisnRcHost kHost = {
	&valid<bool()>,                [](const void *f) { return (*static_cast<const std::function<bool()> *>(f))(); },
	&valid<void()>,                [](const void *f) { (*static_cast<const std::function<void()> *>(f))(); },
	&valid<void(int)>,             [](const void *f, int a) { (*static_cast<const std::function<void(int)> *>(f))(a); },
	&valid<void(int, uint32_t)>,   [](const void *f, int a, uint32_t b) { (*static_cast<const std::function<void(int, uint32_t)> *>(f))(a, b); },
	&valid<uint32_t(int)>,         [](const void *f, int a) { return (*static_cast<const std::function<uint32_t(int)> *>(f))(a); },
};
}

const CruisnRcHost *cruisn_rc_host = &kHost;
const CruisnRcHost *cruisn_rc_host_table() { return &kHost; }

// Processors with fast and slow cores (Intel's P and E cores, from the 12th generation): on a slow one the game's frame
// takes nearly twice as long (California Speed's race on an i5-13600K held there: 1.8 times, one frame in five over a
// refresh). on_slow_core() tells where the calling thread runs, for recomp.log's race lines. (Windows 11 kept the game's
// thread on the fast cores in every test - hidden window, twelve busy processes beside it, idle priority - so the
// programs leave the choice to it.)
#pragma once

#include <windows.h>

#include <vector>

namespace cpu_cores {

struct Sets
{
	std::vector<unsigned char> slow;          // per logical processor of group 0: 1 on a slower core
	bool mixed = false;                       // cores of more than one class
};

inline const Sets &sets()
{
	static const Sets s = [] {
		Sets r;
		ULONG len = 0;
		GetSystemCpuSetInformation(nullptr, 0, &len, GetCurrentProcess(), 0);
		std::vector<unsigned char> buf(len);
		if (!len || !GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buf.data()), len, &len, GetCurrentProcess(), 0)) return r;
		int top = 0, low = 255;
		auto each = [&](auto &&fn) {
			for (ULONG at = 0; at < len;)
			{
				const auto *e = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION *>(buf.data() + at);
				if (e->Type == CpuSetInformation) fn(e->CpuSet);
				at += e->Size;
			}
		};
		each([&](const auto &c) { top = c.EfficiencyClass > top ? c.EfficiencyClass : top; low = c.EfficiencyClass < low ? c.EfficiencyClass : low; });
		r.mixed = low < top;
		each([&](const auto &c) {
			if (c.Group != 0) return;
			if (r.slow.size() <= c.LogicalProcessorIndex) r.slow.resize(size_t(c.LogicalProcessorIndex) + 1, 0);
			r.slow[c.LogicalProcessorIndex] = c.EfficiencyClass < top;
		});
		return r;
	}();
	return s;
}

// true while the calling thread runs on a slower core
inline bool on_slow_core()
{
	const Sets &s = sets();
	if (!s.mixed) return false;
	PROCESSOR_NUMBER n{};
	GetCurrentProcessorNumberEx(&n);
	return n.Group == 0 && n.Number < s.slow.size() && s.slow[n.Number];
}

}   // namespace cpu_cores

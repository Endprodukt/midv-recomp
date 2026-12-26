// This project's side of the picture comparison for the boards with a Voodoo (README.md beside this file): what
// record_voodoo.lua recorded of a game under MAME - every write to the graphics chip, with its time - goes into this
// project's chip (src/video/voodoo) at the same times, with no game running, and every frame's picture is compared with the
// number MAME's had. Prints "RESULT <recording>: frames N, with a new picture N, NOT EQUAL n".
// usage: voodoo_replay <recording> <1 | 1x2 | 3> [--shot <frame>,... <folder>]
//        (the chip: 1 California Speed, 1x2 two texture units - San Francisco Rush, The Rock -, 3 Rush 2049)
#include "video/voodoo/voodoo1.h"
#include "video/png_io.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

int main(int argc, char **argv)
{
	if (argc < 3) { std::printf("usage: voodoo_replay <recording> <1|1x2|3> [--shot f,f,... folder]\n"); return 2; }
	const std::string chip = argv[2];
	std::vector<int> shots;
	std::string shot_dir = ".";
	if (argc > 5 && !std::strcmp(argv[3], "--shot"))
	{
		for (char *p = argv[4]; *p;) { shots.push_back(int(std::strtol(p, &p, 10))); if (*p == ',') p++; else break; }
		shot_dir = argv[5];
	}
	FILE *in = std::fopen(argv[1], "rb");
	if (!in) { std::printf("%s: not found\n", argv[1]); return 2; }
	struct Record { uint32_t what, dt, data; };
	std::vector<Record> block(1 << 16);
	size_t have = 0, at = 0;
	auto next = [&](Record &r) { if (at == have) { have = std::fread(block.data(), sizeof(Record), block.size(), in); at = 0; if (!have) return false; } r = block[at++]; return true; };

	// a CPU that does nothing but make the recorded writes, each at its time (a cycle is a nanosecond)
	msched::scheduler sched;
	msched::exec_device &cpu = sched.add_device(1'000'000'000, 1);
	int icount = 0;
	cpu.icountptr = &icount;
	cpu.set_input = [](int, int) {};
	cpu.device_reset = [] {};

	std::unique_ptr<voodoo1_device> v;
	if (chip == "3") v = std::make_unique<voodoo1_device>(16, 0, 0, voodoo1_device::NOMINAL_CLOCK_VOODOO3, voodoo_chip::Voodoo3);
	else v = std::make_unique<voodoo1_device>(2, 4, chip == "1x2" ? 4 : 0);
	voodoo1_device::set_mame_palette(!std::getenv("OWN_PALETTE"));   // (a palette taken late, as MAME; OWN_PALETTE=1: as the games here)
	v->set_scheduler(&sched, &cpu);
	v->set_status_cycles(1000);
	v->set_screen_defaults(640, 480, 57);
	v->vblank_cb = [](int) {};
	// (the recorded times have MAME's waits in them, but a write at the very moment a wait ends must not come before it)
	bool stalled = false;
	v->stall_cb = [&](int state) { stalled = state != 0; };

	constexpr int STRIDE = 1024;
	std::vector<uint32_t> pic(size_t(STRIDE) * 1024);
	std::vector<uint64_t> mine, theirs;
	size_t compared = 0, differ = 0, fresh = 0;
	std::vector<size_t> bad;
	auto compare = [&]() {
		while (compared < mine.size() && compared < theirs.size())
		{
			if (mine[compared] != theirs[compared]) { differ++; if (bad.size() < 12) bad.push_back(compared); }
			if (!compared || theirs[compared] != theirs[compared - 1]) fresh++;
			compared++;
		}
	};
	v->frame_cb = [&]() {
		int w = 0, h = 0;
		uint64_t n = 1469598103934665603ull;
		if (v->screen_update(pic.data(), STRIDE, w, h))
			for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { n ^= pic[size_t(y) * STRIDE + x] & 0xffffff; n *= 1099511628211ull; }
		if (std::find(shots.begin(), shots.end(), int(mine.size())) != shots.end())
		{
			std::vector<uint32_t> out(size_t(w) * h);
			for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const uint32_t p = pic[size_t(y) * STRIDE + x]; out[size_t(y) * w + x] = 0xff000000u | (p & 0xff) << 16 | (p & 0xff00) | (p >> 16 & 0xff); }
			char name[32]; std::snprintf(name, sizeof name, "/o%06d.png", int(mine.size()));
			png_write_rgba(shot_dir + name, w, h, reinterpret_cast<const uint8_t *>(out.data()));
		}
		mine.push_back(n);
		compare();
	};
	v->device_start();
	v->device_reset();

	Record r{};
	bool more = next(r), high = false;
	uint64_t due = more ? r.dt : 0, now = 0, writes = 0;   // 0.1 ns, ns
	uint32_t mask = ~0u, hi = 0;
	cpu.run = [&](int) {
		while (icount > 0)
		{
			const uint64_t t = (due + 9) / 10;
			const uint64_t here = uint64_t(cpu.attotime_to_cycles(cpu.local_time()));
			now = here;
			if (!more || stalled) { icount = 0; return; }
			if (t > here) { const uint64_t wait = t - here; if (wait >= uint64_t(icount)) { icount = 0; return; } icount -= int(wait); }
			const uint32_t off = r.what & 0x0fffffffu;
			switch (r.what >> 28)
			{
			case 0: v->write(off, r.data, mask); break;
			case 1: v->write_lfb(off, r.data, mask); break;
			case 2: v->write_io(off, r.data, mask); break;
			case 3: v->write(0xb0 / 4 + off, r.data, mask); break;
			case 4: v->set_init_enable(r.data); break;
			case 5: break;
			case 6: if (high) theirs.push_back(uint64_t(hi) << 32 | r.data); else hi = r.data; high = !high; compare(); break;
			}
			mask = (r.what >> 28) == 5 ? r.data : ~0u;
			writes++;
			more = next(r);
			if (more) due += r.dt;
		}
	};
	while (more) sched.timeslice();
	const uint64_t end = now + 20'000'000;   // (the last frame's end)
	while (compared < theirs.size() && now < end) sched.timeslice();
	std::fclose(in);
	if (const char *file = std::getenv("HASHES"))   // (the two numbers of every frame, MAME's first)
		if (FILE *f = std::fopen(file, "w"))
		{
			for (size_t i = 0; i < compared; i++) std::fprintf(f, "%zu %016llX %016llX\n", i, (unsigned long long)theirs[i], (unsigned long long)mine[i]);
			std::fclose(f);
		}
	std::printf("RESULT %s: frames %zu (MAME %zu, here %zu), with a new picture %zu, NOT EQUAL %zu, %llu records", argv[1], compared, theirs.size(), mine.size(), fresh, differ, (unsigned long long)writes);
	if (!bad.empty()) { std::printf(", first"); for (size_t b : bad) std::printf(" %zu", b); }
	std::printf("\n");
	return differ ? 1 : 0;
}

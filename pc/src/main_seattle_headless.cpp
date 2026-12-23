// California Speed without a window: runs the Seattle board for a number of frames, saves pictures as PNG, reports
// what the CPU did. For tests and for finding the game's code for the recompilation.
//   calspeed_headless --zip D:/Mame/roms/calspeed.zip --chd D:/Mame/roms/calspeed/calspeed.chd --frames 600
//                     [--shot-every N] [--out DIR] [--interp] [--trace-unmapped] [--start-at F] [--gas-at F]
//                     [--frame-hashes FILE] [--ram-out FILE]
// --rom ZIP and --ver V are --zip and --version (the module maker, tools/recomp, calls it so; the disk is then the CHD in
// MAME's layout beside the zip, <folder>/calspeed/calspeed.chd).
// --gpu S [--gpu-margin M] [--gpu-backend gl|vk] [--gpu-dump DIR] [--gpu-replace DIR]: the GPU renderer
// (video/voodoo_gpu.h) at S times the resolution in a window that is never shown; each shot also writes
// csgpu_<frame>.png (the internal resolution, the margins included) and prints the GPU picture's difference to the
// Voodoo's own (seattle_gpu_headless.h). --gpu-dump / --gpu-replace: the texture export / replacement folders.
// --frame-hashes: a line per frame with a number made of the picture shown and one made of the RAM; --ram-out: the RAM at
// the end. With --trace-io (on stderr) they are what the identity test compares (interpreted against the module).
// The recompiler (tools/recomp, as the other headless tools): RECOMP_OUT=<path> follows what runs and writes the game's
// code as C++ at the end, <path>_<k>.cpp (RECOMP_NAME the set's name, RECOMP_PARTS the files); RECOMP_DLL=<module> runs
// the recompiled program (static: every block from the module), STATIC=2 strict as well (a block the module lacks stops the
// run: STOPPED in the report).
#include "machine/seattle.h"
#include "machine/recomp_module.h"
#include "cpu/mips3/mips3.h"
#include "cpu/mips3/mips3_recomp.h"
#include "audio/dcs2.h"
#include "video/png_io.h"
#include "video/voodoo/voodoo1.h"
#include "seattle_gpu_headless.h"
#include "machine/calspeed_options.h"
#include "input/ffb_modern.h"
#include "machine/seattle_telemetry.h"
#include "machine/calspeed_pilot.h"
#include "config/settings.h"

#include <array>
#include <chrono>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

static bool save_png(const Seattle &m, const std::string &path)
{
	const int w = m.frame_w(), h = m.frame_h();
	std::vector<uint8_t> rgba(size_t(w) * h * 4);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			const uint32_t p = m.frame()[size_t(y) * Seattle::FRAME_STRIDE + x];
			uint8_t *d = &rgba[(size_t(y) * w + x) * 4];
			d[0] = uint8_t(p >> 16); d[1] = uint8_t(p >> 8); d[2] = uint8_t(p); d[3] = 255;
		}
	return png_write_rgba(path, w, h, rgba.data());
}

int main(int argc, char **argv)
{
	std::string zip = "D:/Mame/roms/calspeed.zip", chd = "D:/Mame/roms/calspeed/calspeed.chd", out = ".", version = "calspeed-2.1a";
	std::string frame_hashes, ram_out, nvram_dir, nvram_out, inputs_file, link_arg, options_arg;
	bool pace = false, ether_unpaced = false, no_lod = false, full_rate = false, fast_copy = true;
	int service_tour = -1, autopilot = 0, menu_wheel = 128, pilot_log = 0;
	uint32_t serial_offset = 0;
	std::string m_ether_log;
	int link_log = 0;
	bool chd_given = false, rom_given = false;
	int frames = 600, shot_every = 0, start_at = -1, gas_at = -1, test_at = -1, test_len = 30;
	int step_held = 0; bool step_any = false;   // (the input script's STEP)
	bool interp = false, trace = false, dump = false, vlog = false;
	uint32_t dump_pc = 0, dump_len = 0x40;
	int prof_from = -1, prof_top = 40;
	double trace_t0 = -1, trace_t1 = -1;
	bool trace_io = false;   // --pc-trace T0 T1: the blocks run between those emulated times
	std::unordered_map<uint32_t, uint64_t> prof;
	std::vector<int> shots;
	int gpu_scale = 0, gpu_margin = 0;
	std::string gpu_backend = "gl";
	VoodooTexRepl::Config gpu_tex;
	for (int i = 1; i < argc; i++)
	{
		const std::string a = argv[i];
		auto next = [&]() -> const char * { return i + 1 < argc ? argv[++i] : ""; };
		if (a == "--zip") zip = next();
		else if (a == "--chd") { chd = next(); chd_given = true; }
		else if (a == "--rom") { zip = next(); rom_given = true; }
		else if (a == "--ver") version = next();
		else if (a == "--frame-hashes") frame_hashes = next();
		else if (a == "--ram-out") ram_out = next();
		else if (a == "--nvram") nvram_dir = next();   // (a save folder to start from, as the game program's; not written back)
		else if (a == "--nvram-out") nvram_out = next();   // (the save as it is at the end, into that folder)
		else if (a == "--inputs") inputs_file = next();
		else if (a == "--link") link_arg = next();         // (host:<port> or join:<address>:<port>: linked cabinets, Seattle::link)
		else if (a == "--link-log") link_log = std::atoi(next());   // (every N frames: the frames sent and taken)
		else if (a == "--options") options_arg = next();   // (key=choice,...: the operator options, machine/calspeed_options.h)
		else if (a == "--pace") pace = true;
		else if (a == "--no-lod") no_lod = true;   // (Seattle::no_lod: every car at full detail; with it the race runs overclocked)
		else if (a == "--service-tour") service_tour = std::atoi(next());   // (from that frame: the service menu's sound tests, below)
		else if (a == "--autopilot") autopilot = 1;          // (machine/calspeed_pilot.h: the car follows the opponents; START outside a race)
		else if (a == "--menu-wheel") menu_wheel = std::atoi(next());   // (the autopilot's wheel outside a race: the track)
		else if (a == "--pilot-log") pilot_log = std::atoi(next());   // (every N frames: the autopilot's state)
		else if (a == "--no-fast-copy") fast_copy = false;   // (Seattle::fast_copy off: the copy loop as the game's code)
		else if (a == "--full-rate") full_rate = true;   // (Seattle::full_rate: a picture every frame, the race at four times the board's speed)
		else if (a == "--ether-unpaced") ether_unpaced = true;   // (Seattle::ether_paced off)
		else if (a == "--serial") serial_offset = uint32_t(std::atoi(next()));   // (Seattle::serial_offset)
		else if (a == "--ether-log") m_ether_log = next();   // (every frame on the cable into that file)               // (in real time, as the game program: for linked tests)   // ("<frame> SYSTEM|IN1 <mask hex> 0|1", "<frame> ANALOG0|1|2 <value>", as the game program's)
		else if (a == "--version") version = next();
		else if (a == "--frames") frames = std::atoi(next());
		else if (a == "--shot-every") shot_every = std::atoi(next());
		else if (a == "--shot") shots.push_back(std::atoi(next()));
		else if (a == "--out") out = next();
		else if (a == "--interp") interp = true;
		else if (a == "--voodoo-log") vlog = true;
		else if (a == "--dump") dump = true;
		else if (a == "--profile-from") prof_from = std::atoi(next());
		else if (a == "--profile-top") prof_top = std::atoi(next());   // (how many blocks the profile lists)
		else if (a == "--trace-io") trace_io = true;
		else if (a == "--pc-trace") { trace_t0 = std::atof(next()); trace_t1 = std::atof(next()); }
		else if (a == "--dump-pc") { dump = true; dump_pc = uint32_t(std::strtoul(next(), nullptr, 16)); }
		else if (a == "--dump-len") dump_len = uint32_t(std::strtoul(next(), nullptr, 16));
		else if (a == "--trace-unmapped") trace = true;
		else if (a == "--start-at") start_at = std::atoi(next());
		else if (a == "--gas-at") gas_at = std::atoi(next());
		else if (a == "--test-at") test_at = std::atoi(next());   // (the TEST switch held from that frame, --test-len frames)
		else if (a == "--test-len") test_len = std::atoi(next());
		else if (a == "--gpu") gpu_scale = std::atoi(next());
		else if (a == "--gpu-margin") gpu_margin = std::atoi(next());
		else if (a == "--gpu-backend") gpu_backend = next();
		else if (a == "--gpu-dump") { gpu_tex.dump = true; gpu_tex.dump_dir = next(); }
		else if (a == "--gpu-replace") { gpu_tex.replace = true; gpu_tex.repl_dir = next(); }
		else { std::fprintf(stderr, "unknown argument %s\n", a.c_str()); return 2; }
	}

	if (rom_given && !chd_given)
	{
		const size_t slash = zip.find_last_of("/\\");
		chd = (slash == std::string::npos ? std::string(".") : zip.substr(0, slash)) + "/calspeed/calspeed.chd";
	}
	const char *recomp_out = std::getenv("RECOMP_OUT");
	const char *recomp_dll = std::getenv("RECOMP_DLL");
	if (recomp_dll)
	{
		std::string why;
		if (!recomp_load_module(recomp_dll, why)) { std::fprintf(stderr, "%s\n", why.c_str()); return 1; }
	}

	Seattle m;
	std::string err;
	m.serial_offset = serial_offset;
	m.no_lod = no_lod;
	m.full_rate = full_rate;
	m.fast_copy = fast_copy;
	m.ether_paced = !ether_unpaced;
	if (!m.load(zip, chd, version, err)) { std::fprintf(stderr, "load: %s\n", err.c_str()); return 1; }
	std::unique_ptr<mips::Mips3Recompiler> recomp;
	if (recomp_out)
	{
		// the code is followed as the interpreter runs it: kseg0 RAM (the game, loaded from the disk), the boot ROM, and
		// kseg1 RAM (uncached), where code runs only if the run says so
		m.cpu().use_blocks = false;
		recomp = std::make_unique<mips::Mips3Recompiler>(m.cpu());
		recomp->add_space(0x80000000u, uint32_t(m.ram_size()));
		recomp->add_space(0xbfc00000u, 0x80000u);
		recomp->add_space(0xa0000000u, uint32_t(m.ram_size()));
		recomp->collect();
		// the sound program as the other games' (RECOMP_DCS_PARTS files, <path>_dcs_<k>.cpp): what the ADSP-2115 runs,
		// followed ahead from there when written
		auto &d = m.dcs()->cpu_debug();
		d.jit_enabled = true; d.recomp_collect = true; d.recomp_enabled = false;
	}
	if (recomp_dll)
	{
		auto &d = m.dcs()->cpu_debug();
		d.jit_enabled = d.recomp_enabled = true;
		if (const char *st = std::getenv("STATIC")) { d.jit_static = std::atoi(st) >= 1; d.jit_strict = std::atoi(st) >= 2; }
		std::string log;
		if (!mips::mips3_recomp_attach(m.cpu(), version, log)) { std::fprintf(stderr, "%s\n", log.c_str()); return 1; }
		std::printf("%s\n", log.c_str());
		const char *st = std::getenv("STATIC");
		m.cpu().strict = st && std::atoi(st) >= 2;
	}
	if (!nvram_dir.empty()) m.load_nvram(nvram_dir);
	if (!options_arg.empty())
	{
		std::map<std::string, int> o;
		std::istringstream ls(options_arg);
		for (std::string kv; std::getline(ls, kv, ',');)
			if (const size_t eq = kv.find('='); eq != std::string::npos) o[kv.substr(0, eq)] = std::atoi(kv.c_str() + eq + 1);
		const bool ok = calspeed_options::apply(m.cmos_words(), [&](const char *k, int &v) { auto it = o.find(k); if (it == o.end()) return false; v = it->second; return true; });
		std::printf("options: %s\n", ok ? "written into the save" : "the save has no record yet");
	}
	if (!link_arg.empty())
	{
		std::string lerr, addr = "127.0.0.1";
		const bool host = link_arg.rfind("host:", 0) == 0;
		int port = 7770;
		if (host) port = std::atoi(link_arg.c_str() + 5);
		else if (link_arg.rfind("join:", 0) == 0) { const size_t c = link_arg.find(':', 5); addr = link_arg.substr(5, c - 5); port = std::atoi(link_arg.c_str() + c + 1); }
		m.link.room_cabinets = 8;
		if (!m.link.start(host, addr, port, lerr)) { std::fprintf(stderr, "link: %s\n", lerr.c_str()); return 1; }
		if (!m_ether_log.empty()) m.ether_log = std::fopen(m_ether_log.c_str(), "w");
	}
	m.fixed_clock = true;
	m.trace_unmapped = trace;
	m.trace_io = trace_io;
	if (interp) m.cpu().use_blocks = false;
	FILE *hashes = frame_hashes.empty() ? nullptr : std::fopen(frame_hashes.c_str(), "w");
	if (vlog) m.voodoo().log_cb = [&m](const char *t) { std::printf("[%.6f] %s", m.emu_seconds(), t); };
	m.reset();
	SeattleGpuHeadless gpu;
	gpu.gpu().texrepl.configure(gpu_tex);
	if (gpu_scale > 0 && !gpu.start(m, gpu_backend, gpu_scale, gpu_margin, err)) { std::fprintf(stderr, "gpu: %s\n", err.c_str()); return 1; }

	// the input script: the bits it holds down (active low on the board) and the analog values it sets
	std::multimap<int, std::pair<std::string, std::pair<uint32_t, int>>> script;
	if (!inputs_file.empty())
	{
		std::ifstream in(inputs_file);
		if (!in) { std::fprintf(stderr, "no input script %s\n", inputs_file.c_str()); return 1; }
		std::string line;
		while (std::getline(in, line))
		{
			std::istringstream ls(line);
			int fr; std::string port; uint32_t mask = 0; int value = 0;
			if (!(ls >> fr >> port) || port[0] == '#') continue;
			// ("<frame> STEP <-1|0|1>": a key or d-pad held to the left / let go / to the right - at a selection screen one
			// entry a press, input/wheel_steps.h; a STEP line per change of what is chosen)
			if (port.rfind("ANALOG", 0) == 0 || port == "STEP") ls >> value; else ls >> std::hex >> mask >> std::dec >> value;
			script.emplace(fr, std::make_pair(port, std::make_pair(mask, value)));
		}
	}
	// --service-tour F: from frame F (in the attract) TEST held into the service menu, ADJUST VOLUME (both volumes up and
	// down, saved), SOUND TESTS: the speaker test and the hardware test, back to the menu. The sound program runs code there
	// that the game never runs (the test tones, the DCS's own self tests): the module's run (platform/recomp_make.cpp)
	// takes the tour, so that the game program finds that code in the module (18 Dec 2026: "the sound program's code at
	// 03C4 has no block in the module" when START was pressed on ADJUST VOLUME). About 5500 frames.
	if (service_tour >= 0)
	{
		int f = service_tour;
		auto press = [&](const char *port, uint32_t mask, int len = 6) { script.emplace(f, std::make_pair(std::string(port), std::make_pair(mask, 1))); script.emplace(f + len, std::make_pair(std::string(port), std::make_pair(mask, 0))); };
		const uint32_t start = 0x04, test = 0x10, down = 0x10, up = 0x20, back = 0x02;
		press("SYSTEM", test, 180); f += 900;   // (the menu is up after about 8 s)
		press("SYSTEM", start); f += 240;       // ADJUST VOLUME
		for (int i = 0; i < 4; i++) { press("IN1", down); f += 20; }
		for (int i = 0; i < 4; i++) { press("IN1", up); f += 20; }
		press("SYSTEM", start); f += 120;       // the attract's volume
		for (int i = 0; i < 3; i++) { press("IN1", down); f += 20; }
		for (int i = 0; i < 3; i++) { press("IN1", up); f += 20; }
		press("IN1", back); f += 300;           // saved, the menu
		for (int i = 0; i < 6; i++) { press("IN1", down); f += 30; }
		press("SYSTEM", start); f += 240;       // SOUND TESTS
		press("SYSTEM", start); f += 900;       // the speaker test
		press("IN1", back); f += 240;
		press("IN1", down); f += 60;
		press("SYSTEM", start); f += 1500;      // the hardware test ("All tests passed")
		press("IN1", back); f += 240;
		press("IN1", back);
	}
	// OBJLOG=<from frame>: every object the game draws (draw_object, 8004EF44: a0 the object, a1 its place) whose place is
	// not the one of its last drawing - the scenery that moves
	int obj_frame = 0;
	if (const char *ol = std::getenv("OBJLOG"))
	{
		static const int obj_from = std::atoi(ol);
		m.cpu().add_pc_hook(0x8004EF44, [&m, &obj_frame](mips::Mips3 &c) {
			static std::unordered_map<uint64_t, std::array<uint32_t, 3>> last;
			if (obj_frame < obj_from) return;
			const uint32_t a0 = uint32_t(c.r[4]), a1 = uint32_t(c.r[5]);
			std::array<uint32_t, 3> p;
			for (uint32_t i = 0; i < 3; i++) p[i] = m.peek32((a1 + 4 * i) & 0x1fffffff);
			auto it = last.find((uint64_t(a0) << 32) | a1);
			if (it != last.end() && it->second == p) return;
			const bool first = it == last.end();
			last[(uint64_t(a0) << 32) | a1] = p;
			float f[3]; std::memcpy(f, p.data(), 12);
			std::fprintf(stderr, "O f%d %s obj=%08X at=%08X ra=%08X pos %.2f %.2f %.2f\n", obj_frame, first ? "new" : "moved", a0, a1, uint32_t(c.r[31]), f[0], f[1], f[2]);
		});
	}
	uint16_t held_sys = 0, held_in1 = 0;
	const auto t0 = std::chrono::steady_clock::now();
	int shown_at = -1;
#ifdef _WIN32
	if (pace) timeBeginPeriod(1);   // (as the game program: sleeps of a millisecond, not of the default 15.6)
#endif
	for (int f = 0; f < frames; f++)
	{
		if (pace) { const double due = m.emu_seconds(); while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < due) std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
		if (link_log > 0 && f % link_log == 0 && m.link.active())
			std::printf("link f%d t%.1f: out %llu in %llu dropped %llu, held %llu, two at once %llu, peers %d\n", f, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(),
			            (unsigned long long)m.ether_frames_out, (unsigned long long)m.ether_frames_in, (unsigned long long)m.ether_frames_dropped,
			            (unsigned long long)m.ether_waits, (unsigned long long)m.ether_catchups, m.link.peers());
		// a press of start, and the gas pedal, when asked
		if (start_at >= 0) m.inputs.system = (f >= start_at && f < start_at + 10) ? uint16_t(0xffff & ~0x0004) : uint16_t(0xffff);
		if (test_at >= 0 && f >= test_at && f < test_at + test_len) m.inputs.system &= uint16_t(~0x0010);
		else if (test_at >= 0 && start_at < 0) m.inputs.system = 0xffff;
		if (!script.empty())
		{
			for (auto [it, end] = script.equal_range(f); it != end; ++it)
			{
				const std::string &port = it->second.first;
				const uint32_t mask = it->second.second.first; const int value = it->second.second.second;
				if (port.rfind("ANALOG", 0) == 0) { const int n = std::atoi(port.c_str() + 6); if (n >= 0 && n < 8) m.inputs.analog[n] = uint8_t(value); continue; }
				if (port == "STEP") { step_held = value; step_any = true; continue; }
				uint16_t &h = port == "SYSTEM" ? held_sys : held_in1;
				if (value) h |= uint16_t(mask); else h &= uint16_t(~mask);
			}
			if (start_at < 0 && test_at < 0) m.inputs.system = 0xffff;
			m.inputs.system = uint16_t(m.inputs.system & ~held_sys);
			m.inputs.in1 = uint16_t(0xffff & ~held_in1);
		}
		if (gas_at >= 0) m.inputs.analog[1] = (f >= gas_at) ? 0xff : 0x00;
		if (step_any)
		{
			static WheelSteps steps;
			static WheelChoice was;
			const WheelChoice wc = m.wheel_choice();
			float w = 0;
			if (steps.update(wc, step_held < 0, step_held > 0, 0.0f, w)) m.inputs.analog[0] = uint8_t(std::clamp(int(std::lround(0x80 + w * 0x70)), 0x10, 0xf0));
			else m.inputs.analog[0] = 0x80;   // (keys alone: the wheel rests in the middle)
			if (wc.up != was.up || wc.screen != was.screen || wc.chosen != was.chosen)
				std::printf("STEP f%d up %d screen %u chosen %u wheel %d\n", f, int(wc.up), unsigned(wc.screen), unsigned(wc.chosen), int(m.inputs.analog[0]));
			was = wc;
		}
		// (the recompiler: the sound program's code is found in its memory before the tour as well - the hardware test
		// boots the sound board with its own tests, and the end of the run no longer finds the game's sound program in memory;
		// without this the module lacked code a race runs, 03C1)
		if (recomp && service_tour >= 0 && f == service_tour) m.dcs()->cpu_debug().recomp_follow();
		if (f == 0 && trace_t0 >= 0)
			m.cpu().on_block_start = [&m, trace_t0, trace_t1](uint32_t pc) {
				const double t = m.sched().time().as_double();
				if (t >= trace_t0 && t < trace_t1) std::fprintf(stderr, "PC %08X t=%.7f\n", pc, t);
			};
		// MEMWATCH=<hex address>[,<from frame>]: who writes that word of RAM - checked at every block's start, so the block
		// named is the one that ran before the change was seen (with --interp: every block is seen)
		if (const char *mw = std::getenv("MEMWATCH"))
		{
			static const uint32_t mw_at = uint32_t(std::strtoul(mw, nullptr, 16)) & 0x1fffffffu;
			static const int mw_from = std::strchr(mw, ',') ? std::atoi(std::strchr(mw, ',') + 1) : 0;
			if (f == mw_from)
				m.cpu().on_block_start = [&m, &obj_frame](uint32_t pc) {
					static uint32_t last = m.peek32(mw_at), before = 0, before2 = 0;
					const uint32_t now = m.peek32(mw_at);
					if (now != last)
					{
						float a, b; std::memcpy(&a, &last, 4); std::memcpy(&b, &now, 4);
						std::fprintf(stderr, "MW f%d %08X -> %08X (%g -> %g) by the block at %08X (before it %08X), ra %08X\n", obj_frame, last, now, a, b, before, before2, uint32_t(m.cpu().r[31]));
						last = now;
					}
					before2 = before; before = pc;
				};
		}
		if (f == prof_from) m.cpu().on_block_start = [&prof](uint32_t pc) { prof[pc]++; };
		if (autopilot)
		{
			static CalspeedPilot pilot;
			pilot.menu_wheel = uint8_t(menu_wheel);
			if (f > 1700) pilot.step(m, -1);   // (after the power-up; the wheel's low values steer to the left)
			if (pilot_log > 0 && f % pilot_log == 0)
				std::fprintf(stderr, "P f%d phase=%u speed=%.0f err=%+.2f ahead=%.0f trail=%zu wheel=%02X gas=%02X\n", f, m.phase(), pilot.speed, pilot.err, pilot.ahead, pilot.trail.size(), m.inputs.analog[0], m.inputs.analog[1]);
		}
		obj_frame = f;
		const bool shown = m.run_frame();
		if (const char *tl = std::getenv("TLOG"))
		{
			// TLOG=<every>[,<from>]: the car's state the force feedback reads (src/machine/seattle_telemetry.cpp) and the Modern
			// force it makes of it with the settings' defaults, as exotica_headless' TLOG
			static SeattleTelemetry st; static FfbModern fx; static float osum = 0, omin = 1, omax = -1, sq = 0; static int on = 0;
			static const int tl_every = std::atoi(tl), tl_from = std::strchr(tl, ',') ? std::atoi(std::strchr(tl, ',') + 1) : 0;
			static const bool set = [] {
				const FfbSettings d; FfbModernConfig c; auto p = [](int v) { return float(v) / 100.0f; };
				c.aligning = p(d.fx_aligning); c.centering = p(d.fx_centering); c.menu = p(d.fx_menu); c.impact = p(d.fx_impact); c.surface = p(d.fx_offroad);
				c.object = p(d.fx_object); c.standstill = p(d.fx_standstill); c.kerb = p(d.fx_kerb); c.bump = p(d.fx_bump); c.collision = p(d.fx_collision);
				c.spin = p(d.fx_spin); c.landing = p(d.fx_landing); c.engine = p(d.fx_engine); c.skid = p(d.fx_skid); c.air = p(d.fx_air);
				c.understeer = p(d.fx_understeer); c.boost = p(d.fx_boost); c.rev = p(d.fx_rev);
				fx.configure(c); return true; }();
			(void)set;
			Telemetry t; const bool ok = st.read(m, t);
			fx.frame(ok ? t : Telemetry{}, m.race_over() ? 0.0f : float(int8_t(m.outputs.wheel_force)) / 126.0f, (float(m.inputs.analog[0]) - 128.0f) / 112.0f, float(m.inputs.analog[1]) / 255.0f);
			for (int k = 0; k < 4; k++) { const float o = fx.step(1.0 / 241.6); osum += o; sq += o * o; omin = std::min(omin, o); omax = std::max(omax, o); on++; }
			if (tl_every > 0 && f >= tl_from && f % tl_every == 0)
			{
				const float mean = osum / float(std::max(1, on));
				if (ok)
					std::fprintf(stderr, "T f%d spd=%.1f turn=%+.3f slip=%+.3f drot=%+.4f skid=%.2f rpm=%.1f gear=%d on=%X slide=%+.2f surf=%.2f/%.0f pull=%+.2f air=%d%d wreck=%d rot=%d scrape=%+.0f hits=%u (%.0f, side %+.0f) rev=%.3f/%.3f shift=%d out=%+.3f sd=%.3f (%+.2f..%+.2f) vib=%.2f damp=%.2f\n",
					             f, t.speed, t.turn, fx.slip(), t.d_rot, t.skid, t.rpm, t.gear, t.onroad, t.slide, t.surf_amp, t.surf_hz, t.surf_pull, t.air_front, t.air_rear, t.wreck, int(fx.rotating()),
					             t.scrape, t.car_hits, t.car_hit_speed, t.car_hit_side, fx.rev_kick(), fx.rev_shake(), int(fx.shifting()), mean, std::sqrt(std::max(0.0f, sq / float(std::max(1, on)) - mean * mean)), omin, omax, fx.vibration(), fx.damper());
				osum = sq = 0; on = 0; omin = 1; omax = -1;
			}
		}
		// WLOG=<every>[,<from>]: the wheel - the game's phase, its motor's force, the calibration's stand-in (Seattle::analog_port_w)
		// and what the game read of wheel, gas and brake against what the inputs are
		if (const char *ll = std::getenv("LINKLOG"))
		{
			// LINKLOG=<every>: for comparing linked cabinets, as exotica_headless' - the host clock (ms), the frame, racing, x and
			// z of the player's car and of the nine others (calspeed_pilot.h)
			static const int every = std::max(1, std::atoi(ll));
			if (f % every == 0)
			{
				const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
				std::fprintf(stderr, "LL %lld %d %d", ms, f, int(m.racing() && !m.race_over()));
				for (uint32_t r = 0; r <= CalspeedPilot::kCount; r++)
				{
					const uint32_t car = m.peek32((r ? CalspeedPilot::kOthers + 4 * (r - 1) : CalspeedPilot::kPlayer) & 0x1fffffffu);
					if (CalspeedPilot::record(car)) std::fprintf(stderr, " %.0f %.0f", CalspeedPilot::word(m, car + 0x1e4), CalspeedPilot::word(m, car + 0x1ec));
					else std::fprintf(stderr, " 0 0");
				}
				std::fprintf(stderr, "\n");
			}
		}
		if (const char *wl = std::getenv("WLOG"))
		{
			static const int wl_every = std::max(1, std::atoi(wl)), wl_from = std::strchr(wl, ',') ? std::atoi(std::strchr(wl, ',') + 1) : 0;
			if (f >= wl_from && f % wl_every == 0)
				std::fprintf(stderr, "W f%d phase=%u force=%+d offset=%+d calibrated=%d wheel in=%02X read=%02X gas in=%02X read=%02X brake in=%02X read=%02X\n", f, m.phase(), int(m.outputs.wheel_force),
				             m.wheel_offset(), int(m.wheel_calibrated()), m.inputs.analog[0], m.analog_seen(0), m.inputs.analog[1], m.analog_seen(1), m.inputs.analog[2], m.analog_seen(2));
		}
		if (shown && shown_at < 0) shown_at = f;
		bool shot = shot_every > 0 && shown && (f % shot_every) == 0;
		for (int s : shots) if (s == f) shot = shown;
		if (shot)
		{
			char name[64];
			std::snprintf(name, sizeof(name), "/cs_%05d.png", f);
			save_png(m, out + name);
			double mean = 0, o24 = 0, o96 = 0;
			if (gpu_scale > 0 && gpu.compare(mean, o24, o96))
			{
				std::snprintf(name, sizeof(name), "/csgpu_%05d.png", f);
				gpu.save(out + name);
				std::printf("gpu frame %5d  %dx: mean difference %.2f, pixels > 24: %.2f %%, > 96: %.2f %%\n", f, gpu_scale, mean, o24, o96);
			}
		}
		if (hashes)
		{
			// (FNV-1a of the picture shown and of the RAM)
			uint64_t hp = 1469598103934665603ull, hr = hp;
			for (int y = 0; y < m.frame_h(); y++)
				for (int x = 0; x < m.frame_w(); x++) { hp ^= m.frame()[size_t(y) * Seattle::FRAME_STRIDE + x]; hp *= 1099511628211ull; }
			const uint8_t *ram = m.ram();
			for (size_t i = 0; i < m.ram_size(); i += 8) { uint64_t v; std::memcpy(&v, ram + i, 8); hr ^= v; hr *= 1099511628211ull; }
			std::fprintf(hashes, "%d %d %016llX %016llX %08X\n", f, shown ? 1 : 0, (unsigned long long)hp, (unsigned long long)hr, m.cpu().pc);
		}
		if (!m.stopped_reason().empty())
		{
			std::fprintf(stderr, "stopped at frame %d: %s\n", f, m.stopped_reason().c_str());
			if (m.cpu().strict) std::printf("STOPPED at frame %d: %s\n", f, m.stopped_reason().c_str());
			break;
		}
		if ((f % 60) == 0)
			std::printf("frame %5d  t=%8.3f s  pc %08X  refresh %.2f Hz  %dx%d  unmapped r/w %llu/%llu  insns %llu\n", f, m.emu_seconds(),
				m.cpu().pc, m.refresh_hz(), m.frame_w(), m.frame_h(), (unsigned long long)m.unmapped_reads,
				(unsigned long long)m.unmapped_writes, (unsigned long long)m.cpu().insns_interpreted);
	}
	const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	std::printf("done: %llu frames, %.3f s emulated in %.2f s wall; first picture at frame %d; motor writes %llu\n",
		(unsigned long long)m.frames(), m.emu_seconds(), wall, shown_at, (unsigned long long)m.outputs.motor_writes);
	save_png(m, out + "/cs_last.png");
	if (hashes) std::fclose(hashes);
	if (!nvram_out.empty() && !m.save_nvram(nvram_out)) std::fprintf(stderr, "could not write the save to %s\n", nvram_out.c_str());
	if (!ram_out.empty())
		if (FILE *f = std::fopen(ram_out.c_str(), "wb")) { std::fwrite(m.ram(), 1, m.ram_size(), f); std::fclose(f); }
	std::printf("CPU: %llu recompiled blocks run, %llu instructions interpreted, %llu blocks missing in the module; pc %08X\n",
		(unsigned long long)m.cpu().blocks_run, (unsigned long long)m.cpu().insns_interpreted, (unsigned long long)m.cpu().blocks_missing, m.cpu().pc);
	{
		const auto &d = m.dcs()->cpu_debug();
		std::printf("sound CPU: %llu blocks from the module, %llu runs of their instructions, %llu blocks translated, %llu instructions interpreted%s\n",
			(unsigned long long)d.recomp_used, (unsigned long long)d.recomp_parts, (unsigned long long)d.jit_translated, (unsigned long long)d.jit_interpreted,
			d.recomp_stopped ? " - stopped: a block the module lacks" : "");
	}
	if (!prof.empty())
	{
		std::vector<std::pair<uint32_t, uint64_t>> v(prof.begin(), prof.end());
		std::sort(v.begin(), v.end(), [](auto &a, auto &b) { return a.second > b.second; });
		for (size_t i = 0; i < v.size() && i < size_t(prof_top); i++) std::printf("block %08X  %llu\n", v[i].first, (unsigned long long)v[i].second);
	}
	if (dump)
	{
		const uint32_t pc = dump_pc ? dump_pc : m.cpu().pc;
		for (uint32_t a = pc - 0x40; a < pc + dump_len; a += 4)
		{
			const uint32_t op = m.peek32(a & 0x1fffffff);
			std::printf("%s%08X: %08X  %s\n", a == pc ? ">" : " ", a, op, mips::disasm(a, op).c_str());
		}
		for (int r = 0; r < 32; r++) std::printf("r%-2d %08X%s", r, uint32_t(m.cpu().r[r]), (r % 8) == 7 ? "\n" : "  ");
		std::printf("%s\n", m.debug_state().c_str());
		std::printf("voodoo status %08X frame %llu\n", m.voodoo().read(0), (unsigned long long)m.voodoo().frame_number());
		std::printf("exceptions:"); for (int e = 0; e < 32; e++) if (m.cpu().exc_counts[e]) std::printf(" %d:%llu", e, (unsigned long long)m.cpu().exc_counts[e]); std::printf("\n");
		std::printf("SR %08X Cause %08X EPC %08X\n", uint32_t(m.cpu().cpr0[12]), uint32_t(m.cpu().cpr0[13]), uint32_t(m.cpu().cpr0[14]));
	}
	if (recomp)
	{
		const char *name = std::getenv("RECOMP_NAME") ? std::getenv("RECOMP_NAME") : version.c_str();
		if (!recomp->write(recomp_out, name, std::getenv("RECOMP_PARTS") ? std::atoi(std::getenv("RECOMP_PARTS")) : 8))
		{ std::fprintf(stderr, "recompiler: nothing written to %s\n", recomp_out); return 3; }
		m.dcs()->cpu_debug().recomp_follow();
		if (!m.dcs()->cpu_debug().recomp_write((std::string(recomp_out) + "_dcs").c_str(), name, std::getenv("RECOMP_DCS_PARTS") ? std::atoi(std::getenv("RECOMP_DCS_PARTS")) : 2))
		{ std::fprintf(stderr, "recompiler: no sound program written to %s_dcs\n", recomp_out); return 3; }
	}
	return 0;
}

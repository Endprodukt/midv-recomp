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

#include <chrono>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>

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
	std::string frame_hashes, ram_out;
	bool chd_given = false, rom_given = false;
	int frames = 600, shot_every = 0, start_at = -1, gas_at = -1;
	bool interp = false, trace = false, dump = false, vlog = false;
	uint32_t dump_pc = 0, dump_len = 0x40;
	int prof_from = -1;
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
		else if (a == "--version") version = next();
		else if (a == "--frames") frames = std::atoi(next());
		else if (a == "--shot-every") shot_every = std::atoi(next());
		else if (a == "--shot") shots.push_back(std::atoi(next()));
		else if (a == "--out") out = next();
		else if (a == "--interp") interp = true;
		else if (a == "--voodoo-log") vlog = true;
		else if (a == "--dump") dump = true;
		else if (a == "--profile-from") prof_from = std::atoi(next());
		else if (a == "--trace-io") trace_io = true;
		else if (a == "--pc-trace") { trace_t0 = std::atof(next()); trace_t1 = std::atof(next()); }
		else if (a == "--dump-pc") { dump = true; dump_pc = uint32_t(std::strtoul(next(), nullptr, 16)); }
		else if (a == "--dump-len") dump_len = uint32_t(std::strtoul(next(), nullptr, 16));
		else if (a == "--trace-unmapped") trace = true;
		else if (a == "--start-at") start_at = std::atoi(next());
		else if (a == "--gas-at") gas_at = std::atoi(next());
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

	const auto t0 = std::chrono::steady_clock::now();
	int shown_at = -1;
	for (int f = 0; f < frames; f++)
	{
		// a press of start, and the gas pedal, when asked
		if (start_at >= 0) m.inputs.system = (f >= start_at && f < start_at + 10) ? uint16_t(0xffff & ~0x0004) : uint16_t(0xffff);
		if (gas_at >= 0) m.inputs.analog[1] = (f >= gas_at) ? 0xff : 0x00;
		if (f == 0 && trace_t0 >= 0)
			m.cpu().on_block_start = [&m, trace_t0, trace_t1](uint32_t pc) {
				const double t = m.sched().time().as_double();
				if (t >= trace_t0 && t < trace_t1) std::fprintf(stderr, "PC %08X t=%.7f\n", pc, t);
			};
		if (f == prof_from) m.cpu().on_block_start = [&prof](uint32_t pc) { prof[pc]++; };
		const bool shown = m.run_frame();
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
		for (size_t i = 0; i < v.size() && i < 40; i++) std::printf("block %08X  %llu\n", v[i].first, (unsigned long long)v[i].second);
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

// Cruis'n Exotica without a window: boots the Zeus 2 board and saves pictures, for comparing with MAME.
//   exotica_headless <crusnexo.zip> [--version exotica-2.4] [--frames N] [--every N] [--out DIR] [--nvram DIR]
//                    [--save-nvram DIR] [--fixed-clock] [--trace-pc] [--dump-ram FROM EVERY DIR] [--inputs FILE] [--dips HEX]
// --dips: the DIP switch block DS1 as MAME's DIPS port (default 0xffff, every switch off; the launcher's [dip] switches_exotica)
// --inputs: what the player does, applied after the frame named (MAME's Lua does the same from its frame callback):
//   <frame> <PORT> <mask hex> <0|1>   a switch of SYSTEM, IN1 or KEYPAD (as MAME names the ports), 1 = pressed
//   <frame> ANALOG<n> <value>         a pedal or the wheel (1 brake, 2 gas, 3 wheel), the value the board reads
// --rom ZIP and --ver V are the same as the first argument and --version (the module maker, tools/recomp, calls it so).
// Environment, as cruisn_headless: SCALE=<1..8> internal resolution, WIDE=<columns> widescreen (86 is 16:9, 192 is 21:9); JIT=1 the main CPU translated, DCSJIT=0 the sound CPU interpreted; RECOMP_OUT=<path>
// the recompiler (RECOMP_NAME, RECOMP_PARTS, RECOMP_DCS_PARTS); RECOMP_DLL=<module> runs the recompiled program, STATIC=1
// static, STATIC=2 strict as well (a block the module lacks stops the run: STOPPED in the report).
// EXPORT=<folder>: every texture drawn into it (zeus2_texrepl.h), as the game program's texture export does.
// AUTOPILOT=<from frame>[,<wheel sense -1>]: the car follows the opponents, menus are passed with START (exotica_pilot.h).
// POKE=<hex addr>=<hex value>[@<first frame>[-<last frame>]][<<hex limit>][?<hex addr>=<hex value>],...: RAM words written
//   before every frame of that span; with <limit only while the word is below it, with ?addr=value only while that word holds it.
#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "audio/dcs2.h"
#include "machine/midzeus2.h"
#include "video/zeus2.h"
#include "video/zeus2_gpu.h"
#include "machine/exotica_pilot.h"
#include "machine/recomp_module.h"
#include "machine/zeus2_telemetry.h"
#include "input/ffb_modern.h"
#include "video/png_io.h"

static bool save_png(const MidZeus2 &m, const std::string &path)
{
	// (the picture to show: MAME's, or with SCALE / WIDE the display buffer's)
	const int w = m.display_w(), h = m.display_h();
	std::vector<uint8_t> rgba(size_t(w) * h * 4);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			const uint32_t p = m.display_rgb()[size_t(y) * m.display_stride() + x];
			uint8_t *d = &rgba[(size_t(y) * w + x) * 4];
			d[0] = uint8_t(p >> 16); d[1] = uint8_t(p >> 8); d[2] = uint8_t(p); d[3] = 255;
		}
	return png_write_rgba(path, w, h, rgba.data());
}

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		std::fprintf(stderr, "usage: exotica_headless <crusnexo.zip> [--version V] [--frames N] [--every N] [--out DIR] [--nvram DIR] [--save-nvram DIR] [--fixed-clock]\n");
		return 2;
	}
	std::string zip, version = "exotica-2.4", out = ".", nvram, save_nvram;
	int frames = 600, every = 60;
	bool fixed = false, trace = false;
	int dump_from = -1, dump_every = 1;
	std::string dump_dir, inputs_file;
	int dips = -1;
	for (int i = 1; i < argc; i++)
	{
		const std::string a = argv[i];
		auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
		if (i == 1 && a.rfind("--", 0) != 0) zip = a;
		else if (a == "--rom") zip = next();
		else if (a == "--version" || a == "--ver") version = next();
		else if (a == "--frames") frames = std::atoi(next().c_str());
		else if (a == "--every") every = std::atoi(next().c_str());
		else if (a == "--out") out = next();
		else if (a == "--nvram") nvram = next();
		else if (a == "--save-nvram") save_nvram = next();
		else if (a == "--fixed-clock") fixed = true;
		else if (a == "--trace-pc") trace = true;
		else if (a == "--inputs") inputs_file = next();
		else if (a == "--dips") dips = int(std::strtoul(next().c_str(), nullptr, 16) & 0xffff);
		else if (a == "--dump-ram") { dump_from = std::atoi(next().c_str()); dump_every = std::max(1, std::atoi(next().c_str())); dump_dir = next(); }
		else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
	}

	struct InputEvent { std::string port; uint32_t mask; int value; };
	std::multimap<int, InputEvent> events;
	if (!inputs_file.empty())
	{
		std::ifstream in(inputs_file);
		if (!in) { std::fprintf(stderr, "cannot read %s\n", inputs_file.c_str()); return 1; }
		std::string line;
		while (std::getline(in, line))
		{
			std::istringstream ls(line);
			int frame; std::string port;
			if (!(ls >> frame >> port) || port[0] == '#') continue;
			InputEvent e{port, 0, 0};
			if (port.rfind("ANALOG", 0) == 0) ls >> e.value;
			else ls >> std::hex >> e.mask >> std::dec >> e.value;
			events.emplace(frame, e);
		}
	}

	if (const char *dll = std::getenv("RECOMP_DLL"))
	{
		std::string why;
		if (!recomp_load_module(dll, why)) { std::fprintf(stderr, "%s\n", why.c_str()); return 1; }
	}

	MidZeus2 m;
	if (dips >= 0) m.inputs.dips = uint16_t(dips);
	m.fixed_clock = fixed;
	if (std::getenv("NOBLINKFIX")) m.fix_menu_blink = false;
	if (std::getenv("NOLIGHT")) m.zeus().m_vertex_light = false;
	if (std::getenv("WIDE") && !std::getenv("NOWCULL")) m.set_wide_cull(std::atoi(std::getenv("WIDE")));   // (NOWCULL=1: the game's own screen test)   // the quads unlit, as MAME draws them   // the game's program as it is (MidZeus2::fix_menu_blink), as MAME runs it
	std::string err;
	if (!m.load_roms(zip, version, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
	// (the cruisn_headless switches: JIT=1 the main CPU translated, DCSJIT=0 the sound CPU interpreted)
	if (const char *e = std::getenv("JIT")) m.cpu_debug().jit_enabled = std::atoi(e) != 0;
	if (const char *e = std::getenv("HUD")) m.set_hud_spread(float(std::atof(e)));   // (HUD spread with WIDE: 1 = screen edges)
	// (the display buffer: SCALE=<1..8> internal resolution, WIDE=<columns> that many more on each side)
	m.set_display(std::getenv("SCALE") ? std::atoi(std::getenv("SCALE")) : 1, std::getenv("WIDE") ? std::atoi(std::getenv("WIDE")) : 0);
	if (const char *e = std::getenv("DCSJIT")) m.dcs()->cpu_debug().jit_enabled = std::atoi(e) != 0;
	// the recompiler (tools/recomp, as cruisn_headless): RECOMP_OUT=<path> writes both programs as C++ after the run,
	// RECOMP_NAME the set's name, RECOMP_PARTS / RECOMP_DCS_PARTS the files for each
	const char *recomp_out = std::getenv("RECOMP_OUT");
	if (recomp_out)
	{
		auto &c = m.cpu_debug();
		c.jit_enabled = true; c.recomp_collect = true; c.recomp_enabled = false;
		auto &d = m.dcs()->cpu_debug();
		d.jit_enabled = true; d.recomp_collect = true; d.recomp_enabled = false;
	}
	if (std::getenv("RECOMP_DLL"))
	{
		m.cpu_debug().jit_enabled = m.cpu_debug().recomp_enabled = true;
		m.dcs()->cpu_debug().jit_enabled = m.dcs()->cpu_debug().recomp_enabled = true;
	}
	if (const char *e = std::getenv("STATIC"))
	{
		const int st = std::atoi(e);
		m.cpu_debug().jit_static = m.dcs()->cpu_debug().jit_static = st >= 1;
		m.cpu_debug().jit_strict = m.dcs()->cpu_debug().jit_strict = st >= 2;
	}
	if (!nvram.empty() && !m.load_nvram(nvram)) std::fprintf(stderr, "no NVRAM in %s: starting fresh\n", nvram.c_str());
	m.reset();
	Zeus2Gpu zgpu;
	if (const char *ex = std::getenv("EXPORT"))
	{
		Zeus2TexRepl::Config tc;
		tc.dump = true;
		tc.dump_dir = ex;
		zgpu.texrepl.configure(tc);
		zgpu.texrepl.load(nullptr);
		zgpu.attach(nullptr);
		m.set_gpu(&zgpu);
	}
	struct Poke { uint32_t addr, value; int from, to; uint32_t below = 0, if_addr = 0, if_value = 0; bool has_if = false; };
	std::vector<Poke> pokes;
	if (const char *pk = std::getenv("POKE"))
	{
		std::stringstream ss(pk);
		std::string item;
		while (std::getline(ss, item, ','))
		{
			Poke p{0, 0, 0, 1 << 30};
			// a condition ?<hex addr>=<hex value> (only while that word holds the value) and a limit <<hex>
			// (only while the word itself is below it) may follow: "1038=3c<a?78=1" keeps a race's time up
			const size_t q = item.find('?');
			if (q != std::string::npos)
			{
				unsigned ca = 0, cv = 0;
				if (std::sscanf(item.c_str() + q + 1, "%x=%x", &ca, &cv) == 2) { p.if_addr = ca; p.if_value = cv; p.has_if = true; }
				item.erase(q);
			}
			unsigned a = 0, v = 0;
			int f0 = 0, f1 = 1 << 30;
			const int got = std::sscanf(item.c_str(), "%x=%x@%d-%d", &a, &v, &f0, &f1);
			if (got < 2) continue;
			const size_t lt = item.find('<');
			if (lt != std::string::npos) p.below = uint32_t(std::strtoul(item.c_str() + lt + 1, nullptr, 16));
			p.addr = a; p.value = v; p.from = got >= 3 ? f0 : 0; p.to = got >= 4 ? f1 : 1 << 30;
			pokes.push_back(p);
		}
	}

	const auto t0 = std::chrono::steady_clock::now();
	for (int f = 1; f <= frames; f++)
	{
		for (const Poke &p : pokes)
			if (f >= p.from && f <= p.to && (!p.has_if || m.peek(p.if_addr) == p.if_value) && (!p.below || m.peek(p.addr) < p.below))
				m.poke(p.addr, p.value);
		static ExoticaPilot pilot;
		static const int pilot_from = std::getenv("AUTOPILOT") ? std::atoi(std::getenv("AUTOPILOT")) : -1;
		static const int pilot_sign = std::getenv("AUTOPILOT") && std::strchr(std::getenv("AUTOPILOT"), ',') ? std::atoi(std::strchr(std::getenv("AUTOPILOT"), ',') + 1) : 1;
		if (pilot_from >= 0 && f >= pilot_from) pilot.step(m, pilot_sign);
		m.run_frame();
		zgpu.texrepl.frame_end();
		if (m.cpu_debug().recomp_stopped || m.dcs()->cpu_debug().recomp_stopped)
		{
			std::printf("STOPPED at frame %d: %s CPU at %06X has no block in the module\n", f, m.cpu_debug().recomp_stopped ? "main" : "sound",
			            m.cpu_debug().recomp_stopped ? m.cpu_debug().recomp_stop_pc : m.dcs()->cpu_debug().recomp_stop_pc);
			frames = f;
			break;
		}
		for (auto [it, end] = events.equal_range(f); it != end; ++it)
		{
			const InputEvent &e = it->second;
			auto sw = [&](uint16_t &port) { port = e.value ? uint16_t(port & ~e.mask) : uint16_t(port | e.mask); };
			if (e.port == "SYSTEM") sw(m.inputs.system);
			else if (e.port == "KEYPAD") sw(m.inputs.keypad);
			else if (e.port == "IN1" && (e.mask & 0x0f00))
			{
				// the shifter: one gear at a time
				int gear = 0;
				for (int g = 1; g <= 4; g++) if (e.mask == (0x80u << g)) gear = g;
				if (e.value) m.inputs.gear = gear; else if (m.inputs.gear == gear) m.inputs.gear = 0;
			}
			else if (e.port == "IN1") sw(m.inputs.in1);
			else if (e.port == "ANALOG1") m.inputs.brake = uint8_t(e.value);
			else if (e.port == "ANALOG2") m.inputs.gas = uint8_t(e.value);
			else if (e.port == "ANALOG3") m.inputs.wheel = uint8_t(e.value);
		}
		if (dump_from >= 0 && f >= dump_from && (f - dump_from) % dump_every == 0)
		{
			// the RAM at 0x000000 (0x40000 words), as MAME's Lua reads it, for finding where the two part
			char name[64];
			std::snprintf(name, sizeof(name), "/ram_%05d.bin", f);
			if (FILE *fp = std::fopen((dump_dir + name).c_str(), "wb"))
			{
				std::vector<uint32_t> ram(0x40000);
				for (uint32_t a = 0; a < 0x40000; a++) ram[a] = m.peek(a);
				std::fwrite(ram.data(), 4, ram.size(), fp);
				std::fclose(fp);
			}
		}
		if (trace && f % 10 == 0)
			std::printf("frame %d pc %06x t %.3f s\n", f, m.cpu_debug().pc(), m.emu_seconds());
		if (const char *tl = std::getenv("TLOG"))
		{
			// TLOG=<every>[,<from>]: the car's state the force feedback reads (src/machine/zeus2_telemetry.cpp) and the Modern
			// force it makes of it, as cruisn_headless' TLOG for the V-Unit games
			static ZeusTelemetry zt; static FfbModern fx; static float osum = 0, omin = 1, omax = -1; static int on = 0;
			static const int tl_every = std::atoi(tl), tl_from = std::strchr(tl, ',') ? std::atoi(std::strchr(tl, ',') + 1) : 0;
			Telemetry t; const bool ok = zt.read(m, t);
			fx.frame(ok ? t : Telemetry{}, float(int8_t(m.outputs.wheel_motor)) / 126.0f, (float(m.inputs.wheel) - 128.0f) / 112.0f);
			for (int k = 0; k < 4; k++) { const float o = fx.step(1.0 / 228.5); osum += o; omin = std::min(omin, o); omax = std::max(omax, o); on++; }
			if (ok && tl_every > 0 && f >= tl_from && f % tl_every == 0)
			{
				std::fprintf(stderr, "T f%d whl=%d spd=%.1f turn=%+.4f yrot=%+.4f vrot=%+.4f drot=%+.4f slip=%+.4f skid=%.0f rpm=%.1f gear=%d on=%X d2c=%+.0f air=%d%d spin=%d dy=%.1f/%.1f yv=%.1f/%.1f hits car=%u hard=%u wall=%u out=%+.3f (%+.2f..%+.2f) vib=%.2f\n",
				             f, m.inputs.wheel, t.speed, t.turn, t.y_rot, t.v_rot, t.d_rot, fx.slip(), t.skid, t.rpm, t.gear, t.onroad, t.dist_to_center, t.air_front, t.air_rear,
				             t.spin, t.susp_dy[1], t.susp_dy[2], t.susp_yv[1], t.susp_yv[2], t.car_hits, t.hits_hard, t.hits_wall, osum / float(std::max(1, on)), omin, omax, fx.vibration());
				osum = 0; on = 0; omin = 1; omax = -1;
			}
		}
		if (every > 0 && f % every == 0)
		{
			char name[64];
			std::snprintf(name, sizeof(name), "/frame_%05d.png", f);
			save_png(m, out + name);
			std::printf("frame %d (%dx%d, %.2f Hz, %.2f s emulated)\n", f, m.screen_w(), m.screen_h(), m.refresh_hz(), m.emu_seconds());
			std::fflush(stdout);
		}
	}
	const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	if (std::getenv("EXPORT")) { zgpu.texrepl.frame_end(true); std::printf("export: %d pictures written\n", zgpu.texrepl.written()); }
	std::printf("%d frames, %.2f s emulated in %.2f s (%.2fx)\n", frames, m.emu_seconds(), secs, m.emu_seconds() / secs);
	if (m.cpu_debug().jit_enabled)
		std::printf("main CPU translated: %llu blocks made, %llu blocks run (%llu instructions), %llu one-step blocks\n",
		            (unsigned long long)m.cpu_debug().jit_compiled, (unsigned long long)m.cpu_debug().jit_blocks_run,
		            (unsigned long long)m.cpu_debug().jit_insts_run, (unsigned long long)m.cpu_debug().jit_single_run);
	if (std::getenv("RECOMP_DLL"))
	{
		const auto &c = m.cpu_debug();
		const auto &d = m.dcs()->cpu_debug();
		std::printf("module: main CPU %llu blocks taken, %llu runs of their instructions, %llu blocks translated while running; checked against "
		            "the program in memory: %u words of code, %u without a block\n", (unsigned long long)(c.recomp_used + c.recomp_used_total),
		            (unsigned long long)c.recomp_parts, (unsigned long long)c.recomp_late, c.recomp_checked, c.recomp_unbacked);
		std::printf("module: sound CPU %llu blocks taken, %llu runs, %llu blocks translated, %llu instructions interpreted\n",
		            (unsigned long long)d.recomp_used, (unsigned long long)d.recomp_parts, (unsigned long long)d.jit_translated,
		            (unsigned long long)d.jit_interpreted);
	}
	if (recomp_out)
	{
		const char *name = std::getenv("RECOMP_NAME") ? std::getenv("RECOMP_NAME") : version.c_str();
		m.cpu_debug().recomp_follow();
		m.dcs()->cpu_debug().recomp_follow();
		if (!m.cpu_debug().recomp_write(recomp_out, name, std::getenv("RECOMP_PARTS") ? std::atoi(std::getenv("RECOMP_PARTS")) : 8))
		{ std::fprintf(stderr, "recompiler: nothing written to %s\n", recomp_out); return 3; }
		if (!m.dcs()->cpu_debug().recomp_write((std::string(recomp_out) + "_dcs").c_str(), name, std::getenv("RECOMP_DCS_PARTS") ? std::atoi(std::getenv("RECOMP_DCS_PARTS")) : 2))
		{ std::fprintf(stderr, "recompiler: no sound program written to %s_dcs\n", recomp_out); return 3; }
	}
	if (!save_nvram.empty()) m.save_nvram(save_nvram);
	return 0;
}

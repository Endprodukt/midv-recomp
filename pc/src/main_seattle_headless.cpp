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
#include "audio/cage.h"
#include "audio/dcs2.h"
#include "audio/surround.h"
#include "video/png_io.h"
#include "video/voodoo/voodoo1.h"
#include "seattle_gpu_headless.h"
#include "machine/calspeed_options.h"
#include "machine/rush_options.h"
#include "machine/cartfury_options.h"
#include "machine/default_rush_nvram.h"
#include "machine/default_rush2049_nvram.h"
#include "input/ffb_modern.h"
#include "machine/seattle_telemetry.h"
#include "machine/calspeed_pilot.h"
#include "machine/rush_pilot.h"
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
#include <set>
#include <cmath>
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

// A 16-bit WAV written as the sound comes (--audio-n, --mix-out); its sizes and rate are filled in when it is closed.
// More than two channels: WAVE_FORMAT_EXTENSIBLE with the speakers' mask (0x3F for the mixer's 5.1, none for a board's own).
struct WavOut
{
	FILE *f = nullptr;
	int channels = 2;
	uint32_t mask = 0, bytes = 0;
	double rate = 0;
	WavOut() = default;
	WavOut(WavOut &&o) noexcept : f(o.f), channels(o.channels), mask(o.mask), bytes(o.bytes), rate(o.rate) { o.f = nullptr; }
	~WavOut() { if (f) { std::fseek(f, 0, SEEK_SET); header(); std::fclose(f); } }
	bool open(const std::string &path, int ch, uint32_t speakers)
	{
		channels = ch; mask = speakers;
		f = std::fopen(path.c_str(), "wb");
		if (f) header();
		return f != nullptr;
	}
	void write(const int16_t *s, int frames, double r)
	{
		if (!f) return;
		rate = r;
		bytes += uint32_t(std::fwrite(s, 2, size_t(frames) * channels, f) * 2);
	}
	void header()
	{
		const bool ext = channels > 2;
		const uint32_t fmt_size = ext ? 40 : 16, hz = uint32_t(std::lround(rate)), block = uint32_t(channels) * 2;
		auto u32 = [this](uint32_t v) { std::fwrite(&v, 4, 1, f); };
		auto u16 = [this](uint16_t v) { std::fwrite(&v, 2, 1, f); };
		std::fwrite("RIFF", 4, 1, f); u32(20 + fmt_size + bytes); std::fwrite("WAVEfmt ", 8, 1, f); u32(fmt_size);
		u16(ext ? 0xfffe : 1); u16(uint16_t(channels)); u32(hz); u32(hz * block); u16(uint16_t(block)); u16(16);
		if (ext)
		{
			// (the size of what follows, the valid bits, the mask, the PCM subformat's GUID)
			static const uint8_t pcm[16] = {1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};
			u16(22); u16(16); u32(mask); std::fwrite(pcm, 16, 1, f);
		}
		std::fwrite("data", 4, 1, f); u32(bytes);
	}
};

int main(int argc, char **argv)
{
	std::string zip = "D:/Mame/roms/calspeed.zip", chd = "D:/Mame/roms/calspeed/calspeed.chd", out = ".", version = "calspeed-2.1a";
	long long clock_time = 0;
	std::string raw_audio, peek_arg, frame_hashes, ram_out, nvram_dir, nvram_out, inputs_file, link_arg, options_arg;
	std::string audio_n;
	surround::Settings mix_settings;
	std::vector<std::pair<std::string, surround::Settings>> mix_outs;
	bool pace = false, ether_unpaced = false, no_lod = false, full_rate = false, fast_copy = true, colour_pick = false, solid_first = false, full_announcer = false, view_lamps = false;
	int announcer_level = 100, music_level = 100, sound_thread = 0;
	int service_tour = -1, autopilot = 0, menu_wheel = 128, pilot_log = 0;
	uint32_t serial_offset = 0;
	std::string m_ether_log;
	int link_log = 0;
	bool chd_given = false, rom_given = false, pc_save = false;
	int frames = 600, shot_every = 0, start_at = -1, peek_every = 1, gas_at = -1, test_at = -1, test_len = 30;
	int step_held = 0; bool step_any = false;   // (the input script's STEP)
	std::vector<int> snapshots;
	bool interp = false, trace = false, dump = false, vlog = false;
	uint32_t dump_pc = 0, dump_len = 0x40;
	int prof_from = -1, prof_top = 40;
	double trace_t0 = -1, trace_t1 = -1;
	bool trace_io = false;   // --pc-trace T0 T1: the blocks run between those emulated times
	std::unordered_map<uint32_t, uint64_t> prof;
	std::vector<int> shots;
	int gpu_scale = 0, gpu_margin = 0, gpu_only_from = -1, wide_columns = 0;
	float draw_distance = 1.0f;
	bool distance_fade = false;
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
		else if (a == "--clock") clock_time = std::atoll(next());   // (seconds since 1970: the time the clocks start from, Seattle::fixed_time)
		else if (a == "--peek") peek_arg = next();   // (<address>[:f|d|h|b|x],...: those words of RAM every --peek-every frames on stderr)
		else if (a == "--peek-every") peek_every = std::atoi(next());
		else if (a == "--raw-audio") raw_audio = next();   // (the sound as 16-bit stereo samples, no header)
		else if (a == "--audio-n") audio_n = next();       // (the board's channels as a WAV: four on Rush, five on Rush 2049, Seattle::on_audio_n)
		// --mix surround=0|1,lfe=0|1,sub_lowpass=0|1,level=FL/FR/RL/RR/SUB,pos=FL/FR/RL/RR/SUB: the mixer's settings (audio/surround.h) for
		// the --mix-out files named after it; --mix-out <file>: what the mixer makes of the board's channels, as a WAV
		else if (a == "--mix")
		{
			mix_settings = surround::Settings();
			std::istringstream ls(next());
			for (std::string kv; std::getline(ls, kv, ',');)
			{
				const size_t eq = kv.find('=');
				if (eq == std::string::npos) continue;
				const std::string k = kv.substr(0, eq);
				std::istringstream vs(kv.substr(eq + 1));
				std::string v;
				if (k == "surround") mix_settings.surround = std::atoi(kv.c_str() + eq + 1) != 0;
				else if (k == "lfe") mix_settings.lfe = std::atoi(kv.c_str() + eq + 1) != 0;
				else if (k == "sub_lowpass") mix_settings.sub_lowpass = std::atoi(kv.c_str() + eq + 1) != 0;
				else if (k == "level" || k == "pos")
					for (int r = 0; r < surround::ROLES && std::getline(vs, v, '/'); r++) (k == "level" ? mix_settings.level : mix_settings.position)[r] = std::atoi(v.c_str());
				else { std::fprintf(stderr, "unknown mixer setting %s\n", k.c_str()); return 2; }
			}
		}
		else if (a == "--mix-out") mix_outs.emplace_back(next(), mix_settings);
		else if (a == "--ram-out") ram_out = next();
		else if (a == "--nvram") nvram_dir = next();   // (a save folder to start from, as the game program's; not written back)
		else if (a == "--pc-save") pc_save = true;   // (Rush: the save prepared and the wheel test left out, as the game program does)
		else if (a == "--nvram-out") nvram_out = next();   // (the save as it is at the end, into that folder)
		else if (a == "--inputs") inputs_file = next();
		else if (a == "--link") link_arg = next();         // (host:<port> or join:<address>:<port>: linked cabinets, Seattle::link)
		else if (a == "--link-log") link_log = std::atoi(next());   // (every N frames: the frames sent and taken)
		else if (a == "--options") options_arg = next();   // (key=choice,...: the operator options, machine/calspeed_options.h)
		else if (a == "--pace") pace = true;
		else if (a == "--wide") wide_columns = std::atoi(next());   // (Seattle::set_wide_columns; the GPU's margin --gpu-margin)
		else if (a == "--distance-fade") distance_fade = true;   // (Seattle::distance_fade)
		else if (a == "--draw-distance") draw_distance = float(std::atof(next()));   // (Seattle::draw_distance, times the game's)
		else if (a == "--solid-first") solid_first = true;   // (Seattle::rush_solid_first: Rush's cars before the other sorted objects)
		else if (a == "--announcer-level") announcer_level = std::atoi(next());   // (Seattle::set_rush_announcer_level)
		else if (a == "--music-level") music_level = std::atoi(next());   // (Seattle::set_music_level)
		else if (a == "--sound-thread") sound_thread = std::atoi(next());   // (Seattle::sound_thread)
		else if (a == "--view-lamps") view_lamps = true;   // (Seattle::rush_view_lamps)
		else if (a == "--full-announcer") full_announcer = true;   // (Seattle::rush_full_announcer)
		else if (a == "--no-lod") no_lod = true;   // (Seattle::no_lod: every car at full detail; with it the race runs overclocked)
		else if (a == "--service-tour") service_tour = std::atoi(next());   // (from that frame: the service menu's sound tests, below)
		else if (a == "--autopilot") autopilot = 1;          // (machine/calspeed_pilot.h: the car follows the opponents; START outside a race)
		else if (a == "--menu-wheel") menu_wheel = std::atoi(next());   // (the autopilot's wheel outside a race: the track)
		else if (a == "--pilot-log") pilot_log = std::atoi(next());   // (every N frames: the autopilot's state)
		else if (a == "--no-fast-copy") fast_copy = false;   // (Seattle::fast_copy off: the copy loop as the game's code)
		else if (a == "--full-rate") full_rate = true;   // (Seattle::full_rate: a picture every frame, the race at four times the board's speed)
		else if (a == "--colour-pick") colour_pick = true;   // (Seattle::colour_pick: View 3 on Rush's car selection takes the next car colour)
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
		else if (a == "--snapshot-at") snapshots.push_back(std::atoi(next()));   // (the recompiler: the program in memory then, whole; may be given several times)
		else if (a == "--gas-at") gas_at = std::atoi(next());
		else if (a == "--test-at") test_at = std::atoi(next());   // (the TEST switch held from that frame, --test-len frames)
		else if (a == "--test-len") test_len = std::atoi(next());
		else if (a == "--gpu") gpu_scale = std::atoi(next());
		else if (a == "--gpu-only-from") gpu_only_from = std::atoi(next());   // (from that frame on the board's own rasteriser draws nothing, as in the game program)
		else if (a == "--gpu-margin") gpu_margin = std::atoi(next());
		else if (a == "--gpu-backend") gpu_backend = next();
		else if (a == "--gpu-dump") { gpu_tex.dump = true; gpu_tex.dump_dir = next(); }
		else if (a == "--gpu-replace") { gpu_tex.replace = true; gpu_tex.repl_dir = next(); }
		else { std::fprintf(stderr, "unknown argument %s\n", a.c_str()); return 2; }
	}

	if (rom_given && !chd_given)
	{
		const size_t slash = zip.find_last_of("/\\");
		chd = (slash == std::string::npos ? std::string(".") : zip.substr(0, slash)) + (version.rfind("cartfury", 0) == 0 ? "/cartfury/cartfury.chd" : version.rfind("sf2049se", 0) == 0 ? "/sf2049se/sf2049se.chd" : version.rfind("sf2049", 0) == 0 ? "/sf2049/sf2049.chd" : version.rfind("sfrushrk", 0) == 0 ? "/sfrushrk/sfrushrk.chd" : version.rfind("sfrush", 0) == 0 ? "/sfrush/sfrush.chd" : "/calspeed/calspeed.chd");
	}
	const char *recomp_out = std::getenv("RECOMP_OUT");
	const char *recomp_dll = std::getenv("RECOMP_DLL");
	if (recomp_dll)
	{
		std::string why;
		if (!recomp_load_module(recomp_dll, why)) { std::fprintf(stderr, "%s\n", why.c_str()); return 1; }
	}

	Seattle m(Seattle::board_of(version));
	const int gas_input = m.denver() ? 2 : m.fury() ? 1 : m.flagstaff() ? 4 : 1;
	std::string err;
	m.serial_offset = serial_offset;
	m.sound_thread = sound_thread;
	m.no_lod = no_lod;
	m.rush_solid_first = solid_first;
	m.rush_full_announcer = full_announcer;
	m.rush_view_lamps = view_lamps;
	m.draw_distance = draw_distance;
	m.distance_fade = distance_fade;
	m.set_wide_columns(wide_columns);
	m.full_rate = full_rate;
	m.fast_copy = fast_copy;
	m.colour_pick = colour_pick;
	m.ether_paced = !ether_unpaced;
	if (!m.load(zip, chd, version, err)) { std::fprintf(stderr, "load: %s\n", err.c_str()); return 1; }
	m.set_rush_announcer_level(announcer_level);
	m.set_music_level(music_level);
	if (m.flagstaff())
	{
		for (int i = 0; i < 8; i++) m.inputs.analog[i] = i == 7 ? 0x80 : 0x00;
		m.cage()->trace = trace_io;
		// CAGEROM=<file>: MAME's c31boot.bin (0x1000 words) as the sound chip's internal ROM, to compare Cage::boot_loader with it
		if (const char *cr = std::getenv("CAGEROM"))
		{
			std::vector<uint32_t> w(0x1000);
			FILE *f = std::fopen(cr, "rb");
			if (!f || std::fread(w.data(), 4, w.size(), f) != w.size()) { std::fprintf(stderr, "cannot read %s\n", cr); return 1; }
			std::fclose(f);
			m.cage()->set_internal_rom(w.data());
		}
	}
	FILE *raw_file = raw_audio.empty() ? nullptr : std::fopen(raw_audio.c_str(), "wb");
	if (raw_file) m.on_audio = [raw_file](const int16_t *lr, int frames, double) { std::fwrite(lr, 4, size_t(frames), raw_file); };
	// the board's channels and the mixer's files: the mixer runs here as in the game program, on every block of the board
	struct MixOut { surround::Mixer mixer; WavOut wav; };
	std::vector<MixOut> mixes;
	WavOut board_wav;
	std::vector<int16_t> board_frames;
	if (!audio_n.empty() || !mix_outs.empty())
	{
		const surround::Layout layout = m.audio_layout();
		if (!audio_n.empty() && !board_wav.open(audio_n, layout.channels, 0)) { std::fprintf(stderr, "cannot write %s\n", audio_n.c_str()); return 1; }
		for (const auto &mo : mix_outs)
		{
			mixes.emplace_back();
			mixes.back().mixer.configure(layout, mo.second);
			if (!mixes.back().wav.open(mo.first, mixes.back().mixer.out_channels(), mo.second.surround ? 0x3f : 0)) { std::fprintf(stderr, "cannot write %s\n", mo.first.c_str()); return 1; }
		}
		m.on_audio_n = [&mixes, &board_wav, &board_frames, layout](const int16_t *s, int channels, int frames, double rate) {
			if (board_wav.f)
			{
				// (the file has the layout's channels: a frame's further ones left out, missing ones silent)
				board_frames.assign(size_t(frames) * layout.channels, 0);
				for (int i = 0; i < frames; i++)
					for (int c = 0; c < layout.channels && c < channels; c++) board_frames[size_t(i) * layout.channels + c] = s[i * channels + c];
				board_wav.write(board_frames.data(), frames, rate);
			}
			for (MixOut &mo : mixes) mo.wav.write(mo.mixer.mix(s, channels, frames, rate), frames, rate);
		};
	}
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
		if (m.fury()) recomp->set_island_gap(0x20000);
		recomp->collect();
		// the sound program as the other games' (RECOMP_DCS_PARTS files, <path>_dcs_<k>.cpp): what the ADSP-2115 runs,
		// followed ahead from there when written
		if (m.cage()) { auto &d = m.cage()->cpu(); d.jit_enabled = true; d.recomp_collect = true; d.recomp_enabled = false; }   // (Rush: the TMS320C31's)
		else { auto &d = m.dcs()->cpu_debug(); d.jit_enabled = true; d.recomp_collect = true; d.recomp_enabled = false; }
	}
	if (recomp_dll)
	{
		auto recompiled = [](auto &d) {
			d.jit_enabled = d.recomp_enabled = true;
			if (const char *st = std::getenv("STATIC")) { d.jit_static = std::atoi(st) >= 1; d.jit_strict = std::atoi(st) >= 2; }
		};
		// (SOUND_INTERP: the sound CPU by its interpreter, to tell which of the two programs differs)
		if (std::getenv("SOUND_INTERP")) {}
		else if (m.cage()) recompiled(m.cage()->cpu());
		else recompiled(m.dcs()->cpu_debug());
		std::string log;
		if (!mips::mips3_recomp_attach(m.cpu(), version, log)) { std::fprintf(stderr, "%s\n", log.c_str()); return 1; }
		std::printf("%s\n", log.c_str());
		const char *st = std::getenv("STATIC");
		m.cpu().strict = st && std::atoi(st) >= 2;
	}
	if (!nvram_dir.empty()) m.load_nvram(nvram_dir);
	if (pc_save && m.flagstaff()) { std::printf("save: %s\n", rush_nvram::prepare(m.cmos_words(), m.is_rock()) ? "the clean one" : "the given one"); m.skip_wheel_test = true; }
	if (pc_save && m.denver()) std::printf("save: %s\n", rush2049_nvram::prepare(m.cmos_words(), m.is_se()) ? "the clean one" : "the given one");
	if (!options_arg.empty())
	{
		std::map<std::string, int> o;
		std::istringstream ls(options_arg);
		for (std::string kv; std::getline(ls, kv, ',');)
			if (const size_t eq = kv.find('='); eq != std::string::npos) o[kv.substr(0, eq)] = std::atoi(kv.c_str() + eq + 1);
		// (CART Fury: once the game has read its save, Seattle::hook_fury_save)
		if (m.fury())
			m.fury_adjust = [o](uint32_t (&v)[cartfury_options::kCount + 1], bool first) {
				cartfury_options::apply(v, first, [&](const char *k, int &c) { auto it = o.find(k); if (it == o.end()) return false; c = it->second; return true; });
			};
		auto get = [&](const char *k, int &v) { auto it = o.find(k); if (it == o.end()) return false; v = it->second; return true; };
		const bool ok = m.fury() ? true : m.denver() ? rush2049_options::apply(m.cmos_words(), m.is_se(), get) : m.flagstaff() ? rush_options::apply(m.cmos_words(), m.is_rock(), get) : calspeed_options::apply(m.cmos_words(), get);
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
		if (m.flagstaff() && serial_offset >= 1 && serial_offset <= 8) m.link_node = int(serial_offset) - 1;   // (--serial N: Rush's cabinet N)
		if (!m.link.start(host, addr, port, lerr)) { std::fprintf(stderr, "link: %s\n", lerr.c_str()); return 1; }
		if (!m_ether_log.empty()) m.ether_log = std::fopen(m_ether_log.c_str(), "w");
	}
	m.fixed_clock = true;
	m.fixed_time = clock_time;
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
			// entry a press, input/wheel_steps.h; a STEP line per change of what is chosen; "<frame> GEAR <0..4>": the gear lever)
			if (port.rfind("ANALOG", 0) == 0 || port == "STEP" || port == "GEAR") ls >> value; else ls >> std::hex >> mask >> std::dec >> value;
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
	// PIXLOG=<x>,<y>,<from>,<to>: every triangle the game draws over that pixel of the board's picture in those frames, in
	// the order drawn (without --gpu, which is the Voodoo's observer itself; x = -1: every triangle of the texture at the
	// TMU address y instead): its corners, its texture (level 0's address in the TMU's memory, size, levels, format), a sum
	// of the table that makes its colours, the modes, the colour and the depth it starts with (X). With them: a palette that
	// has changed at the Voodoo (T), every run of texture memory written (W) - and what the game does on its side: the
	// palettes it hands over (L: grTexDownloadTable, 800C7F6C, a1 = 2: a2 the palette, ra who asked), the textures it selects
	// (H: 80031100, a0 the texture with the palette's number above bit 16) and the polygons of its sorted list as they are
	// drawn (F: 8004BE70, the list at 8034A590, 208 bytes each: the texture words at +4 and +200, the corners on the screen).
	// The Voodoo works through its FIFO later than the game hands things over: the triangle numbers of L are the device's
	// at that moment, not the place in the order. Found github issue 14 with it (voodoo.cpp, ncc_w)
	if (const char *pl = std::getenv("PIXLOG"))
	{
		struct PixLog final : voodoo_draw_sink
		{
			int x = 0, y = 0, from = 0, to = 0, n = 0; const int *frame = nullptr;
			uint32_t run_at = 0, run_len = 0, pal = 0; int run_n = 0;
			void run_end()
			{
				if (run_len) std::fprintf(stderr, "W f%d after #%d texture memory %06X..%06X\n", *frame, run_n, run_at, run_at + run_len - 1);
				run_len = 0;
			}
			void texture_written(int, uint32_t at, uint32_t bytes) override
			{
				if (*frame < from || *frame > to) return;
				if (run_len && (at != run_at + run_len || run_n != n)) run_end();
				if (!run_len) { run_at = at; run_n = n; }
				run_len += bytes;
			}
			void triangle(const voodoo_draw_state &st, const voodoo_triangle_setup &t) override
			{
				n++;
				if (*frame < from || *frame > to) return;
				if (t.tmu[0].enabled && ((st.tmu_regs[0][0x300 / 4] >> 8) & 15) == 5)
				{
					uint32_t h = 2166136261u;
					for (int i = 0; i < 256; i++) h = (h ^ (t.tmu[0].lookup[i] & 0xffffff)) * 16777619u;
					if (h != pal) std::fprintf(stderr, "T f%d #%d the Voodoo's palette is now sum %08X\n", *frame, n, h);
					pal = h;
				}
				const float px = float(x) + 0.5f, py = ((t.fbzmode >> 17) & 1) ? float(st.yorigin - y) + 0.5f : float(y) + 0.5f;
				auto side = [&](int a, int b) { return (t.vx[b] - t.vx[a]) * (py - t.vy[a]) - (t.vy[b] - t.vy[a]) * (px - t.vx[a]); };
				const float s0 = side(0, 1), s1 = side(1, 2), s2 = side(2, 0);
				// (x = -1: every triangle of the texture at the TMU address y instead)
				if (x < 0 ? !(t.tmu[0].enabled && int(t.tmu[0].lodoffset[0]) == y) : !((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0))) return;
				const double dx = double(px) - double(t.ax) / 16.0, dy = double(py) - double(t.ay) / 16.0;
				const double z = (double(t.startz) + double(t.dzdx) * dx + double(t.dzdy) * dy) / 4096.0;
				const double w = (double(t.startw) + double(t.dwdx) * dx + double(t.dwdy) * dy) / 4294967296.0;
				// (the table that makes colours of the texels: a palette or an NCC table changes it)
				uint32_t table = 2166136261u;
				if (t.tmu[0].enabled) for (int i = 0; i < 256; i++) table = (table ^ t.tmu[0].lookup[i]) * 16777619u;
				std::fprintf(stderr, "X f%d #%d (%.1f %.1f) (%.1f %.1f) (%.1f %.1f) tex=%06X %dx%d lod %d..%d format %X table %08X texmode=%08X fbzcp=%08X fbzmode=%08X alpha=%08X rgb %d %d %d z=%.2f w=%.6f\n",
				             *frame, n, t.vx[0], t.vy[0], t.vx[1], t.vy[1], t.vx[2], t.vy[2], t.tmu[0].enabled ? t.tmu[0].lodoffset[0] : 0xffffffu,
				             t.tmu[0].wmask + 1, t.tmu[0].hmask + 1, t.tmu[0].lodmin >> 8, t.tmu[0].lodmax >> 8, (st.tmu_regs[0][0x300 / 4] >> 8) & 15, table, t.texmode0, t.fbzcp, t.fbzmode, t.alphamode,
				             t.startr >> 12, t.startg >> 12, t.startb >> 12, z, w);
			}
			void swap(const voodoo_draw_state &) override { run_end(); n = 0; }
		};
		static PixLog log;
		std::sscanf(pl, "%d,%d,%d,%d", &log.x, &log.y, &log.from, &log.to);
		log.frame = &obj_frame;
		if (gpu_scale == 0) m.voodoo().set_draw_sink(&log);
		m.cpu().add_pc_hook(0x800C7F6C, [&m, &obj_frame](mips::Mips3 &c) {
			if (obj_frame < log.from || obj_frame > log.to || uint32_t(c.r[5]) != 2) return;
			uint32_t sum = 2166136261u;
			for (uint32_t i = 0; i < 256; i++) sum = (sum ^ (m.peek32((uint32_t(c.r[6]) + 4 * i) & 0x1fffffff) & 0xffffff)) * 16777619u;
			std::fprintf(stderr, "L f%d after #%d palette %08X (sum %08X) ra %08X\n", obj_frame, log.n, uint32_t(c.r[6]), sum, uint32_t(c.r[31]));
		});
		m.cpu().add_pc_hook(0x80031100, [&obj_frame](mips::Mips3 &c) {
			if (obj_frame < log.from || obj_frame > log.to) return;
			std::fprintf(stderr, "H f%d texture %08X ra %08X\n", obj_frame, uint32_t(c.r[4]), uint32_t(c.r[31]));
		});
		m.cpu().add_pc_hook(0x8004BE70, [&m, &obj_frame](mips::Mips3 &c) {
			if (obj_frame < log.from || obj_frame > log.to) return;
			const uint32_t e = 0x0034A590u + uint32_t(c.r[18]);
			const int n = int32_t(m.peek32(e + 204));
			std::fprintf(stderr, "F f%d entry %u texture %08X corners %d at", obj_frame, uint32_t(c.r[18]) / 208, m.peek32(e + 4) | m.peek32(e + 200), n);
			for (int k = 0; k < n && k < 8; k++)
			{
				const uint32_t w[2] = {m.peek32(e + 8 + k * 24), m.peek32(e + 12 + k * 24)};
				float f[2]; std::memcpy(f, w, 8);
				std::fprintf(stderr, " (%.0f,%.0f)", f[0], f[1]);
			}
			std::fprintf(stderr, "\n");
		});
	}
	// SCENELOG=<from frame>: every model played from keyframes as the game has updated it (800620E4's walk, at 80062118,
	// s0 the model): its animation (+BC), the keyframe it shows (+C0), the time to the next (+D8), a keyframe's time (+DC),
	// the time the update was for (+B8)
	if (const char *sl = std::getenv("SCENELOG"))
	{
		static const int scene_from = std::atoi(sl);
		m.cpu().add_pc_hook(0x80062118, [&m, &obj_frame](mips::Mips3 &c) {
			if (obj_frame < scene_from) return;
			const uint32_t model = uint32_t(c.r[16]) & 0x1fffffff;
			float f[2]; const uint32_t w[2] = {m.peek32(model + 0xd8), m.peek32(model + 0xdc)}; std::memcpy(f, w, 8);
			std::fprintf(stderr, "S f%d model=%08X anim=%08X key=%08X left=%g whole=%g step=%d\n", obj_frame, uint32_t(c.r[16]), m.peek32(model + 0xbc), m.peek32(model + 0xc0), f[0], f[1], int32_t(m.peek32(model + 0xb8)));
		});
	}
	// SCENECAP=<from>,<to>: the scene as the game's own renderer has it, object by object (the names are the program's,
	// tools/calspeed_syms.py; docs/CALSPEED.md, "A scene renderer"). At transformObj (8004E344) the current object
	// (806DD4F0: +70 its points, +88 the points, 24 bytes each: x y z, normal), its model-to-view matrix (806DD560: nine
	// floats by rows, then the translation) and the projection (806DD550: scale x, scale y, centre x, centre y) are taken.
	// At agcDrawTriangle (800CD460: three pointers to transformed points, 48 bytes each from 803159D0: +0 screen x, +4 y,
	// +20 -1/z, +32 view x y z, +44 outcode) every corner that is a point of the current object is projected here from the
	// model's own point with that matrix and compared with what the game sends. Per picture: objects, how many of them
	// were drawn in the frame before as well (the same record: what pictures in between would pair), triangles, corners
	// that are the object's points, of them equal within 1/100 pixel, the largest difference, and the triangles by caller.
	// And the test of pictures in between from the scene: for every object drawn in three pictures in a row the middle
	// one's matrix is made from the two around it (half way: the rows blended and made square again, the translation
	// half way) and the object's points are projected with it; "between" counts how far they land from where the game's
	// own middle picture has them (under 1/4, 1/2, 1, 2, 4 pixels, more; "far": the objects with points beyond 4),
	// points in front of the camera only. With --full-rate the game makes a picture every frame, so that is a step of
	// the board's own rate with the truth known. An object record drawn several times in a picture (the wheels) is
	// taken at its first draw only.
	if (const char *sc = std::getenv("SCENECAP"))
	{
		struct SceneCap
		{
			int from = 0, to = 0, frame = -1;
			uint32_t obj = 0, points = 0, count = 0; float m[12] = {}, p[4] = {};
			std::set<uint32_t> now, before;
			std::unordered_map<uint32_t, std::array<float, 12>> mats[3];   // (this picture's, the one before, two before)
			int between[6] = {}; double between_sum = 0; std::map<uint32_t, int> off4;
			int objects = 0, paired = 0, triangles = 0, corners = 0, own = 0, equal = 0; float worst = 0;
			std::map<uint32_t, int> callers;
			void line()
			{
				if (frame < 0 || !triangles) return;
				std::fprintf(stderr, "C f%d objects %d (%d drawn the frame before too) triangles %d corners %d of the object's points %d equal %d worst %.4f callers",
				             frame, objects, paired, triangles, corners, own, equal, worst);
				for (const auto &c : callers) std::fprintf(stderr, " %08X:%d", c.first, c.second);
				std::fprintf(stderr, " between %d %d %d %d %d %d sum %.1f far", between[0], between[1], between[2], between[3], between[4], between[5], between_sum);
				for (const auto &o : off4) std::fprintf(stderr, " %08X:%d", o.first, o.second);   // (objects with points more than 4 pixels off)
				std::fprintf(stderr, "\n");
				off4.clear();
			}
			void next(int f)   // (at the game's own swap, mb_bufferSwap: a picture's drawing goes over more than one frame)
			{
				line();
				frame = f; callers.clear(); obj = 0;
				before.swap(now); now.clear();
				mats[2].swap(mats[1]); mats[1].swap(mats[0]); mats[0].clear();
				for (int &b : between) b = 0;
				between_sum = 0;
				objects = paired = triangles = corners = own = equal = 0; worst = 0;
			}
		};
		static SceneCap cap;
		std::sscanf(sc, "%d,%d", &cap.from, &cap.to);
		auto f32 = [&m](uint32_t a) { const uint32_t w = m.peek32(a & 0x1fffffff); float f; std::memcpy(&f, &w, 4); return f; };
		m.cpu().add_pc_hook(0x80024D10, [&obj_frame](mips::Mips3 &) { if (obj_frame >= cap.from && obj_frame <= cap.to) cap.next(obj_frame); });
		m.cpu().add_pc_hook(0x80050F50, [](mips::Mips3 &) { cap.obj = 0; });   // (RenderQuad uses the first four places of the same table for its own corners)
		for (uint32_t at : {0x8004E344u, 0x8004E8BCu})   // (transformObj, transformObjNoClip)
		m.cpu().add_pc_hook(at, [&m, &obj_frame, f32](mips::Mips3 &) {
			if (obj_frame < cap.from || obj_frame > cap.to) return;
			const uint32_t obj = m.peek32(0x006DD4F0);
			const bool first = cap.now.insert(obj).second;
			if (first) { cap.objects++; if (cap.before.count(obj)) cap.paired++; }
			cap.obj = obj; cap.points = m.peek32((obj + 0x88) & 0x1fffffff); cap.count = m.peek32((obj + 0x70) & 0x1fffffff);
			for (uint32_t i = 0; i < 12; i++) cap.m[i] = f32(0x806DD560 + 4 * i);
			for (uint32_t i = 0; i < 4; i++) cap.p[i] = f32(0x806DD550 + 4 * i);
			if (!first) return;
			std::array<float, 12> now; std::copy(cap.m, cap.m + 12, now.begin());
			cap.mats[0][obj] = now;
			const auto a = cap.mats[2].find(obj), mid = cap.mats[1].find(obj);
			if (a == cap.mats[2].end() || mid == cap.mats[1].end()) return;
			float t[12];
			for (int i = 0; i < 12; i++) t[i] = 0.5f * (a->second[i] + now[i]);
			auto dot = [](const float *u, const float *v) { return u[0] * v[0] + u[1] * v[1] + u[2] * v[2]; };
			auto unit = [&](float *u, float len) { const float l = std::sqrt(dot(u, u)); if (l > 0) for (int i = 0; i < 3; i++) u[i] *= len / l; };
			float len[3];
			for (int r = 0; r < 3; r++) len[r] = 0.5f * (std::sqrt(dot(&a->second[3 * r], &a->second[3 * r])) + std::sqrt(dot(&now[3 * r], &now[3 * r])));
			unit(t, 1);
			{ const float d = dot(t + 3, t); for (int i = 0; i < 3; i++) t[3 + i] -= d * t[i]; }
			unit(t + 3, 1);
			{ const float d0 = dot(t + 6, t), d1 = dot(t + 6, t + 3); for (int i = 0; i < 3; i++) t[6 + i] -= d0 * t[i] + d1 * t[3 + i]; }
			unit(t + 6, 1);
			for (int r = 0; r < 3; r++) for (int i = 0; i < 3; i++) t[3 * r + i] *= len[r];
			auto project = [&](const float *mm, const float *v, float *s) {
				const float vx = mm[0] * v[0] + mm[1] * v[1] + mm[2] * v[2] + mm[9], vy = mm[3] * v[0] + mm[4] * v[1] + mm[5] * v[2] + mm[10], vz = mm[6] * v[0] + mm[7] * v[1] + mm[8] * v[2] + mm[11];
				if (vz > -1.0f) return false;
				s[0] = -vx / vz * cap.p[0] + cap.p[2]; s[1] = -vy / vz * cap.p[1] + cap.p[3];
				return s[0] > -256 && s[0] < 768 && s[1] > -192 && s[1] < 576;
			};
			for (uint32_t k = 0; k < cap.count && k < 4096; k++)
			{
				const float v[3] = {f32(cap.points + 24 * k), f32(cap.points + 24 * k + 4), f32(cap.points + 24 * k + 8)};
				float s0[2], s1[2];
				if (!project(t, v, s0) || !project(mid->second.data(), v, s1)) continue;
				const float d = std::sqrt((s0[0] - s1[0]) * (s0[0] - s1[0]) + (s0[1] - s1[1]) * (s0[1] - s1[1]));
				cap.between[d < 0.25f ? 0 : d < 0.5f ? 1 : d < 1 ? 2 : d < 2 ? 3 : d < 4 ? 4 : 5]++;
				cap.between_sum += d;
				if (d >= 4) cap.off4[obj]++;
			}
		});
		m.cpu().add_pc_hook(0x800CD460, [&obj_frame, f32](mips::Mips3 &c) {
			if (obj_frame < cap.from || obj_frame > cap.to) return;
			cap.triangles++; cap.callers[uint32_t(c.r[31])]++;
			for (int k = 4; k <= 6; k++)
			{
				const uint32_t at = uint32_t(c.r[k]);
				cap.corners++;
				if (at < 0x803159D0u || (at - 0x803159D0u) % 48 || (at - 0x803159D0u) / 48 >= cap.count || !cap.obj) continue;
				const uint32_t v = cap.points + (at - 0x803159D0u) / 48 * 24;
				const float x = f32(v), y = f32(v + 4), z = f32(v + 8);
				const float vx = cap.m[0] * x + cap.m[1] * y + cap.m[2] * z + cap.m[9];
				const float vy = cap.m[3] * x + cap.m[4] * y + cap.m[5] * z + cap.m[10];
				const float vz = cap.m[6] * x + cap.m[7] * y + cap.m[8] * z + cap.m[11];
				const float w = -1.0f / vz;
				// (the game snaps to an eighth of a pixel by adding and taking away 1048576)
				volatile float sx = vx * w * cap.p[0] + cap.p[2], sy = vy * w * cap.p[1] + cap.p[3];
				sx = sx + 1048576.0f; sx = sx - 1048576.0f; sy = sy + 1048576.0f; sy = sy - 1048576.0f;
				const float d = std::max(std::fabs(sx - f32(at)), std::fabs(sy - f32(at + 4)));
				cap.own++;
				if (d < 0.01f) cap.equal++;
				cap.worst = std::max(cap.worst, d);
			}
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
				if (port == "GEAR") { m.inputs.gear = value; continue; }
				if (port == "STEP") { step_held = value; step_any = true; continue; }
				uint16_t &h = port == "SYSTEM" ? held_sys : held_in1;
				if (value) h |= uint16_t(mask); else h &= uint16_t(~mask);
			}
			if (start_at < 0 && test_at < 0) m.inputs.system = 0xffff;
			m.inputs.system = uint16_t(m.inputs.system & ~held_sys);
			m.inputs.in1 = uint16_t(0xffff & ~held_in1);
		}
		if (gas_at >= 0) m.inputs.analog[gas_input] = (f >= gas_at) ? 0xff : 0x00;
		if (step_any)
		{
			static WheelSteps steps;
			static WheelChoice was;
			const WheelChoice wc = m.wheel_choice();
			float w = 0;
			uint8_t &wheel = m.inputs.analog[m.flagstaff() || m.denver() ? 7 : 0];
			if (steps.update(wc, step_held < 0, step_held > 0, 0.0f, w)) wheel = uint8_t(std::clamp(int(std::lround(0x80 + w * 0x70)), 0x10, 0xf0));
			else wheel = 0x80;   // (keys alone: the wheel rests in the middle)
			if (wc.up != was.up || wc.screen != was.screen || wc.chosen != was.chosen)
				std::printf("STEP f%d up %d screen %u chosen %u wheel %d\n", f, int(wc.up), unsigned(wc.screen), unsigned(wc.chosen), int(wheel));
			was = wc;
		}
		if (recomp && std::find(snapshots.begin(), snapshots.end(), f) != snapshots.end()) recomp->snapshot();
		// (the recompiler: the sound program's code is found in its memory before the tour as well - the hardware test
		// boots the sound board with its own tests, and the end of the run no longer finds the game's sound program in memory;
		// without this the module lacked code a race runs, 03C1)
		if (recomp && service_tour >= 0 && f == service_tour) { if (m.cage()) m.cage()->cpu().recomp_follow(); else m.dcs()->cpu_debug().recomp_follow(); }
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
		if (autopilot && m.flagstaff())
		{
			static RushPilot pilot;
			pilot.menu_wheel = uint8_t(menu_wheel);
			if (f > 700) pilot.step(m);
			if (pilot_log > 0 && f % pilot_log == 0)
				std::fprintf(stderr, "P f%d state=%d x=%.0f z=%.0f speed=%.0f err=%+.2f lead=%.0f follow=%d wheel=%02X gas=%02X brake=%02X force=%d\n", f, int(m.rush_state()), pilot.x, pilot.z, pilot.speed, pilot.err,
				             pilot.lead, pilot.follow, m.inputs.analog[7], m.inputs.analog[4], m.inputs.analog[5], int(m.outputs.wheel_force));
		}
		else if (autopilot)
		{
			static CalspeedPilot pilot;
			pilot.menu_wheel = uint8_t(menu_wheel);
			if (f > 1700) pilot.step(m, -1);   // (after the power-up; the wheel's low values steer to the left)
			if (pilot_log > 0 && f % pilot_log == 0)
				std::fprintf(stderr, "P f%d phase=%u speed=%.0f err=%+.2f ahead=%.0f trail=%zu wheel=%02X gas=%02X\n", f, m.phase(), pilot.speed, pilot.err, pilot.ahead, pilot.trail.size(), m.inputs.analog[0], m.inputs.analog[1]);
		}
		obj_frame = f;
		if (f == gpu_only_from) m.voodoo().set_software_raster(false);
		const bool shown = m.run_frame();
		if (!peek_arg.empty() && f % std::max(peek_every, 1) == 0)
		{
			std::string line = "PEEK " + std::to_string(f);
			std::istringstream ls(peek_arg);
			for (std::string item; std::getline(ls, item, ',');)
			{
				const size_t c = item.find(':');
				const uint32_t at = uint32_t(std::strtoul(item.c_str(), nullptr, 16)) & 0x1fffffffu, w = m.peek32(at & ~3u), part = w >> (8 * (at & 3));
				const char how = c == std::string::npos ? 'x' : item[c + 1];
				float fl; std::memcpy(&fl, &w, 4);
				char b[32];
				if (how == 'f') std::snprintf(b, sizeof(b), " %.8g", fl);
				else if (how == 'd') std::snprintf(b, sizeof(b), " %d", int32_t(w));
				else if (how == 'h') std::snprintf(b, sizeof(b), " %d", int16_t(part));
				else if (how == 'b') std::snprintf(b, sizeof(b), " %u", part & 0xff);
				else std::snprintf(b, sizeof(b), " %08X", w);
				line += b;
			}
			std::fprintf(stderr, "%s\n", line.c_str());
		}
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
			fx.frame(ok ? t : Telemetry{}, m.race_over() ? 0.0f : float(int8_t(m.outputs.wheel_force)) / 126.0f, (float(m.inputs.analog[m.flagstaff() || m.denver() ? 7 : 0]) - 128.0f) / 112.0f, float(m.inputs.analog[gas_input]) / 255.0f);
			for (int k = 0; k < 4; k++) { const float o = fx.step(1.0 / 241.6); osum += o; sq += o * o; omin = std::min(omin, o); omax = std::max(omax, o); on++; }
			if (tl_every > 0 && f >= tl_from && f % tl_every == 0)
			{
				const float mean = osum / float(std::max(1, on));
				if (ok)
					std::fprintf(stderr, "T f%d spd=%.1f turn=%+.3f slip=%+.3f drot=%+.4f skid=%.2f rpm=%.1f gear=%d on=%X slide=%+.2f surf=%.2f/%.0f pull=%+.2f air=%d%d wreck=%d rot=%d scrape=%+.0f hits=%u (%.0f, side %+.0f) rev=%.3f/%.3f shift=%d out=%+.3f sd=%.3f (%+.2f..%+.2f) vib=%.2f damp=%.2f motor=%d lat=%+.1f long=%+.1f dy=%.1f/%.1f load=%.2f roll=%.1f wave=%+.3f\n",
					             f, t.speed, t.turn, fx.slip(), t.d_rot, t.skid, t.rpm, t.gear, t.onroad, t.slide, t.surf_amp, t.surf_hz, t.surf_pull, t.air_front, t.air_rear, t.wreck, int(fx.rotating()),
					             t.scrape, t.car_hits, t.car_hit_speed, t.car_hit_side, fx.rev_kick(), fx.rev_shake(), int(fx.shifting()), mean, std::sqrt(std::max(0.0f, sq / float(std::max(1, on)) - mean * mean)), omin, omax, fx.vibration(), fx.damper(), int(m.outputs.wheel_force), t.lat_acc, t.long_acc, t.susp_dy[2], t.susp_dy[1], t.front_load, t.front_roll, fx.wave());
				osum = sq = 0; on = 0; omin = 1; omax = -1;
			}
		}
		// WLOG=<every>[,<from>]: the wheel - the game's phase, its motor's force, the calibration's stand-in (Seattle::analog_port_w)
		// and what the game read of wheel, gas and brake against what the inputs are
		if (const char *ll = m.flagstaff() ? std::getenv("LINKLOG") : nullptr)
		{
			// (Rush: the state, this cabinet, the cabinets in the race (gInThisGame), the race's clock and the eight cars)
			static const int every = std::max(1, std::atoi(ll));
			if (f % every == 0)
			{
				const RushAddrs &r = rush_addrs(m.is_rock());
				const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
				std::fprintf(stderr, "LL %lld %d state=%u node=%u in=%08X live=%08X |", ms, f, m.rush_state(), m.peek32(r.this_node & 0x1ffffffcu) >> (8 * (r.this_node & 2)) & 0xffff,
				             m.peek32((m.is_rock() ? 0x8011FBC0 : 0x80124668) & 0x1fffffff), m.peek32((m.is_rock() ? 0x8011FBF0 : 0x8012468C) & 0x1fffffff));
				for (uint32_t i = 0; i < 8; i++)
				{
					const uint32_t c = r.game_car + i * r.game_car_size;
					std::fprintf(stderr, " %.0f %.0f", RushPilot::word(m, c), RushPilot::word(m, c + 8));
				}
				std::fprintf(stderr, "\n");
			}
		}
		else if (const char *ll = std::getenv("LINKLOG"))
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
	if (m.cage())
		std::printf("CAGE: %llu starts, %llu commands, %llu replies, %llu sound blocks at %.0f Hz; pc %06X; %llu blocks from the module, %llu translated; the program in memory: %u words of code, %u without a block\n",
			(unsigned long long)m.cage()->stat_boots, (unsigned long long)m.cage()->stat_commands, (unsigned long long)m.cage()->stat_replies,
			(unsigned long long)m.cage()->stat_dma_blocks, m.cage()->sample_rate(), m.cage()->cpu().pc(), (unsigned long long)(m.cage()->cpu().recomp_used + m.cage()->cpu().recomp_used_total),
			(unsigned long long)m.cage()->cpu().recomp_late, m.cage()->cpu().recomp_checked, m.cage()->cpu().recomp_unbacked);
	if (m.dcs())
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
		auto sound = [&](auto &d) {
			d.recomp_follow();
			return d.recomp_write((std::string(recomp_out) + "_dcs").c_str(), name, std::getenv("RECOMP_DCS_PARTS") ? std::atoi(std::getenv("RECOMP_DCS_PARTS")) : 2);
		};
		// (Rush 2049's sound program, an ADSP-2181's, is interpreted: the module has the main program only)
		if (!m.denver() && !(m.cage() ? sound(m.cage()->cpu()) : sound(m.dcs()->cpu_debug())))
		{ std::fprintf(stderr, "recompiler: no sound program written to %s_dcs\n", recomp_out); return 3; }
	}
	return 0;
}

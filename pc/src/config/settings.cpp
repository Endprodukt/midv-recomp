#include <cmath>
#include <algorithm>
#include <utility>
#include "settings.h"
#include "../machine/calspeed_options.h"
#include "../machine/rush_options.h"
#include "../machine/rush2049_options.h"
#include "../machine/cartfury_options.h"

std::string default_nvram_for_version(const std::string &version)
{
	std::string name = version.rfind("world-", 0) == 0 ? "cruisn_world_" + version.substr(6) :
	                   version.rfind("offroad-", 0) == 0 ? "offroad_" + version.substr(8) :
	                   version.rfind("exotica-", 0) == 0 ? "cruisn_exotica_" + version.substr(8) :
	                   version.rfind("calspeed-", 0) == 0 ? "calspeed_" + version.substr(9) :
	                   version.rfind("sfrush", 0) == 0 || version.rfind("sf2049", 0) == 0 || version.rfind("cartfury", 0) == 0 ? version : "cruisn_usa_" + version;
	std::replace(name.begin(), name.end(), '.', '_');
	if (name.rfind("sfrush", 0) == 0 || name.rfind("sf2049", 0) == 0 || name.rfind("cartfury", 0) == 0) std::replace(name.begin(), name.end(), '-', '_');
	return "nvram/" + name + ".nv";
}

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <windows.h>

namespace {

std::string trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && std::isspace((unsigned char)s[a])) a++;
	while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}

std::string lower(std::string s)
{
	for (char &c : s) c = char(std::tolower((unsigned char)c));
	return s;
}

using Section = std::map<std::string, std::string>;
using Ini = std::map<std::string, Section>;

// values may carry inline ';' / '#' comments when whitespace precedes the marker
Ini parse_ini(const std::string &text)
{
	Ini ini;
	std::istringstream in(text);
	std::string line, section;
	while (std::getline(in, line))
	{
		line = trim(line);
		if (line.empty() || line[0] == ';' || line[0] == '#') continue;
		if (line[0] == '[')
		{
			size_t e = line.find(']');
			section = lower(trim(line.substr(1, e == std::string::npos ? std::string::npos : e - 1)));
			continue;
		}
		size_t eq = line.find('=');
		if (eq == std::string::npos) continue;
		std::string key = lower(trim(line.substr(0, eq)));
		std::string val = line.substr(eq + 1);
		for (size_t i = 1; i < val.size(); i++)
			if ((val[i] == ';' || val[i] == '#') && std::isspace((unsigned char)val[i - 1])) { val.resize(i); break; }
		ini[section][key] = trim(val);
	}
	return ini;
}

struct Reader
{
	const Ini &ini;
	const std::string *get(const char *sec, const std::string &key) const
	{
		auto s = ini.find(sec);
		if (s == ini.end()) return nullptr;
		auto k = s->second.find(key);
		return k == s->second.end() ? nullptr : &k->second;
	}
	void str(const char *sec, const char *key, std::string &out) const { if (auto v = get(sec, key)) out = *v; }
	void boolean(const char *sec, const char *key, bool &out) const
	{
		if (auto v = get(sec, key)) { std::string l = lower(*v); out = (l == "1" || l == "true" || l == "yes" || l == "on"); }
	}
	void integer(const char *sec, const char *key, int &out, int lo, int hi) const
	{
		if (auto v = get(sec, key)) { char *e; long n = std::strtol(v->c_str(), &e, 0); if (e != v->c_str()) out = int(std::clamp<long>(n, lo, hi)); }
	}
	template <typename E, size_t N>
	void choice(const char *sec, const char *key, E &out, const char *const (&names)[N]) const
	{
		if (auto v = get(sec, key))
		{
			std::string l = lower(*v);
			for (size_t i = 0; i < N; i++) if (l == names[i]) out = E(i);
		}
	}
};

const char *const kRenderer[] = {"cpu", "opengl", "vulkan"};
const char *const kWindow[] = {"window", "borderless", "fullscreen"};
const char *const kAspect[] = {"4:3", "16:9", "21:9", "stretch"};
const char *const kHud[] = {"centre", "edges", "25", "50", "75"};
const char *const kShadow[] = {"original", "modern", "off"};
const char *const kFfbMode[] = {"vanilla", "modern"};
const char *const kOutput[] = {"off", "windows", "network"};
const char *const kShifter[] = {"sticky", "toggling", "sequential", "h-pattern"};

AxisBinding parse_axis(const std::string &text)
{
	AxisBinding b;
	size_t bar = text.rfind('|');
	if (bar == std::string::npos) return b;
	b.device = trim(text.substr(0, bar));
	std::istringstream words(text.substr(bar + 1));
	std::string w;
	bool first = true;
	while (words >> w)
	{
		if (first) { b.axis = lower(w); first = false; }
		else if (lower(w) == "inverted") b.inverted = true;
		else if (lower(w) == "half") b.half = true;
	}
	if (b.axis.empty()) b.device.clear();
	return b;
}

std::string format_axis(const AxisBinding &b)
{
	if (!b.bound()) return "";
	return b.device + " | " + b.axis + (b.inverted ? " inverted" : "") + (b.half ? " half" : "");
}

} // namespace

const char *to_string(Renderer r) { return kRenderer[int(r)]; }
const char *to_string(WindowMode m) { return kWindow[int(m)]; }
const char *to_string(AspectMode a) { return kAspect[int(a)]; }
const char *to_string(HudPlacement h) { return kHud[int(h)]; }
const char *to_string(ShadowMode s) { return kShadow[int(s)]; }

int wide_margin_for(const VideoSettings &v)
{
	if (!v.widescreen_hack) return 0;
	// the 512 x 400 picture is 4:3 on the arcade monitor (pixels 1.04 wider than tall): full width for aspect A is 384 * A
	double a = v.aspect == AspectMode::Wide169 ? 16.0 / 9.0 : v.aspect == AspectMode::Wide219 ? 21.0 / 9.0 : 0.0;
	if (a <= 0.0) return 0;
	return int(std::ceil((384.0 * a - 512.0) / 2.0));
}
const char *to_string(FfbMode m) { return kFfbMode[int(m)]; }
const char *to_string(OutputMode o) { return kOutput[int(o)]; }
const char *to_string(ShifterMode m) { return kShifter[int(m)]; }

std::string seattle_chd_path(const std::string &zip, const char *set)
{
	const size_t cut = zip.find_last_of("/\\");
	const std::string folder = cut == std::string::npos ? std::string() : zip.substr(0, cut + 1), name = std::string(set) + ".chd";
	const std::string mame = folder + set + "/" + name;
	auto there = [](const std::string &p) { return GetFileAttributesA(exe_relative(p).c_str()) != INVALID_FILE_ATTRIBUTES; };
	return !there(mame) && there(folder + name) ? folder + name : mame;
}

std::string exe_relative(const std::string &path)
{
	if (path.empty() || (path.size() > 1 && path[1] == ':') || path[0] == '/' || path[0] == '\\') return path;
	char exe[MAX_PATH];
	GetModuleFileNameA(nullptr, exe, MAX_PATH);
	std::string d = exe;
	return d.substr(0, d.find_last_of("\\/") + 1) + path;
}

const std::vector<ActionInfo> &action_table()
{
	static const std::vector<ActionInfo> t = {
#define ACTION(id, label, key, pad, group) {#id, label, key, pad, #group},
#include "../input/actions.def"
#undef ACTION
	};
	return t;
}

Settings::Settings() { reset_controls_to_defaults(); other_key = controls.key; other_pad = controls.pad; rush_has_no_start(); }

void Settings::rush_has_no_start()
{
	(rush_bindings ? controls.key : other_key)["start"] = "NONE";
	(rush_bindings ? controls.pad : other_pad)["start"].clear();
}

// (two sets of bindings the same: "NONE" and nothing are)
static bool same_binding_map(const std::map<std::string, std::string> &a, const std::map<std::string, std::string> &b)
{
	for (const ActionInfo &act : action_table())
	{
		auto i = a.find(act.id), j = b.find(act.id);
		std::string x = i == a.end() ? std::string() : i->second, y = j == b.end() ? std::string() : j->second;
		if (x == "NONE") x.clear();
		if (y == "NONE") y.clear();
		if (x != y) return false;
	}
	return true;
}

void Settings::use_bindings_of(int game)
{
	const bool rush = game == kGameRush || game == kGameRock || game == kGame2049;
	if (rush == rush_bindings) return;
	std::swap(controls.key, other_key);
	std::swap(controls.pad, other_pad);
	rush_bindings = rush;
}

bool Settings::same_bindings(const Settings &o) const
{
	return same_binding_map(controls.key, o.controls.key) && same_binding_map(controls.pad, o.controls.pad);
}

// The two presets. One list for setting and for telling whether a configuration is the preset (the launcher marks it).
namespace {
template <typename F> void preset_fields(Settings &s, int which, F &&field)
{
	const bool modern = which == Settings::kPresetModern;
	VideoSettings &v = s.video;
	// (Modern keeps a wide aspect and a resolution the user has chosen; Original is the cabinet's 4:3 at its own pixels,
	// drawn by the software renderer - the reference: a graphics card decides some pixels at a polygon's edge
	// differently, 0.3 to 0.9 % of a race picture at 1x)
	if (!modern) { field(v.aspect, AspectMode::Native43); field(v.internal_scale, 1); field(v.renderer, Renderer::Cpu); }
	else
	{
		if (v.internal_scale < 2) field(v.internal_scale, 4);
		if (v.renderer == Renderer::Cpu) field(v.renderer, Renderer::OpenGL);
	}
	field(v.hud, modern ? HudPlacement::Edges : HudPlacement::Centre);
	field(v.widescreen_hack, modern);
	field(v.texture_filter, false);
	field(v.perspective, modern);
	field(v.distance_fade, modern);
	field(v.interpolate, modern && VideoSettings::kInterpolateAvailable);
	field(v.subpixel, modern);
	field(v.scene_depth, modern);
	field(v.smooth_camera, modern);
	field(v.draw_distance, modern ? 400 : 100);   // (Modern 400: the user, 18 Dec 2026)
	field(v.no_lod, modern);
	field(v.shadows, modern ? ShadowMode::Modern : ShadowMode::Original);
	field(v.clean_sky, modern);
	field(v.no_dither, modern);
	field(v.clean_cutouts, modern);
	field(v.car_depth, modern);
	// The pace. Original: the cabinet's, 57.9 pictures a second with its slowdowns. Modern: no slowdowns. Display sync
	// (one game frame per refresh) is in neither preset and set off by both: it makes the game run at the display's pace,
	// not its own (the user, 13 December 2026). (From 29 November Modern had set it on, after "der Hintergrund ist NULL
	// smooth" in Off Road Challenge: without it about every thirteenth game picture stands for three refreshes.)
	field(v.display_sync, false);
	field(s.steady_cadence, modern);
	field(s.calspeed_full_rate, modern);
	field(s.rush_full_rate, modern); field(s.rock_full_rate, modern); field(s.rush2049_full_rate, modern); field(s.fury_full_rate, modern);
	field(s.rush_colour_pick, modern); field(s.rock_colour_pick, modern);
	field(s.rush_solid_first, modern); field(s.rock_solid_first, modern);
	field(s.rush_view_lamps, modern); field(s.rock_view_lamps, modern);
	field(s.rush_full_announcer, modern);
	field(s.rush_announcer_level, modern ? 300 : 100); field(s.rock_announcer_level, modern ? 200 : 100);
	field(s.audio.woofer_lowpass, modern); field(s.audio.music_level, modern ? 140 : 100);
	field(s.network.smooth, modern);
	field(s.native_rate, false);   // (a try: in neither preset yet, see settings.h)
	if (!modern)
	{
		// the opponents as the game sets them, its own textures
		field(v.replace_textures, false);
		field(v.replace_textures_usa, false); field(v.replace_textures_world, false); field(v.replace_textures_offroad, false); field(v.replace_textures_exotica, false); field(v.replace_textures_calspeed, false);
		field(v.replace_textures_rush, false); field(v.replace_textures_rock, false); field(v.replace_textures_2049, false); field(v.replace_textures_fury, false);
		field(s.rubberband_usa, 100); field(s.rubberband_world, 100); field(s.rubberband_offroad, 100);
	}
}
}

void Settings::apply_preset(int which)
{
	preset_fields(*this, which, [](auto &f, auto value) { f = value; });
	// Supersampling is in no preset (the user, 25 December 2026: "absolut optional" - it renders up to four times the
	// pixels of the internal resolution set, too much for most graphics cards in the Voodoo games): a preset switches it
	// off, and switching it on afterwards leaves the preset marked (is_preset does not look at it).
	video.supersampling = 1;
}

bool Settings::is_preset(int which) const
{
	Settings copy = *this;
	bool same = true;
	preset_fields(copy, which, [&](auto &f, auto value) { same = same && f == value; });
	return same;
}

void Settings::reset_controls_to_defaults()
{
	controls = ControlSettings{};
	for (const ActionInfo &a : action_table())
	{
		controls.key[a.id] = a.def_key;
		controls.pad[a.id] = a.def_pad;
	}
	if (rush_bindings) rush_has_no_start();
}

const char *Settings::rom_zip_name(int game)
{
	return game == kGameFury ? "cartfury.zip" : game == kGame2049 ? "sf2049.zip" : game == kGameRock ? "sfrushrk.zip" : game == kGameRush ? "sfrush.zip" : game == kGameCalspeed ? "calspeed.zip" : game == kGameExotica ? "crusnexo.zip" : game == kGameOffroad ? "offroadc.zip" : game == kGameWorld ? "crusnwld.zip" : "crusnusa.zip";
}

const char *Settings::zip_name(int game) const { return game == kGame2049 && is_2049se(version_2049) ? "sf2049se.zip" : rom_zip_name(game); }
const char *Settings::set_2049() const { return is_2049se(version_2049) ? "sf2049se" : "sf2049"; }

std::string &Settings::game_rom(int game)
{
	return game == kGameFury ? rom_fury : game == kGame2049 ? rom_2049 : game == kGameRock ? rom_rock : game == kGameRush ? rom_rush : game == kGameCalspeed ? rom_calspeed : game == kGameExotica ? rom_exotica :
	       game == kGameOffroad ? rom_offroad : game == kGameWorld ? rom_world : rom_usa;
}
std::string &Settings::game_version(int game)
{
	return game == kGameFury ? version_fury : game == kGame2049 ? version_2049 : game == kGameRock ? version_rock : game == kGameRush ? version_rush : game == kGameCalspeed ? version_calspeed : game == kGameExotica ? version_exotica :
	       game == kGameOffroad ? version_offroad : game == kGameWorld ? version_world : version_usa;
}

void Settings::resolve_roms(bool pick_2049)
{
	std::string folder = rom_folder.empty() ? std::string("roms") : rom_folder;
	while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\') && !(folder.size() == 3 && folder[1] == ':')) folder.pop_back();
	const std::string sep = (folder.back() == '/' || folder.back() == '\\') ? "" : "/";
	rom_usa = folder + sep + rom_zip_name(kGameUsa);
	rom_world = folder + sep + rom_zip_name(kGameWorld);
	// (only the own zip of another World version is there - a non-merged set; MidVUnit::load_roms finds the version's zip beside it)
	if (auto there = [](const std::string &zip) { return GetFileAttributesA(exe_relative(zip).c_str()) != INVALID_FILE_ATTRIBUTES; }; !there(rom_world))
		for (const char *zip : {"crusnwld24.zip", "crusnwld13.zip"})
			if (there(folder + sep + zip)) { rom_world = folder + sep + zip; break; }
	rom_offroad = folder + sep + rom_zip_name(kGameOffroad);
	rom_exotica = folder + sep + rom_zip_name(kGameExotica);
	rom_calspeed = folder + sep + rom_zip_name(kGameCalspeed);
	rom_rush = folder + sep + rom_zip_name(kGameRush);
	rom_rock = folder + sep + rom_zip_name(kGameRock);
	// (Rush 2049 with no version chosen yet: the Special Edition, or 1.04 where only that set is there - settings.h)
	if (pick_2049 && !version_2049_chosen)
	{
		auto there = [&](const char *zip) { return GetFileAttributesA(exe_relative(folder + sep + zip).c_str()) != INVALID_FILE_ATTRIBUTES; };
		version_2049 = there("sf2049se.zip") || !there("sf2049.zip") ? "sf2049se-1.00" : "sf2049-1.04";
	}
	rom_2049 = folder + sep + zip_name(kGame2049);
	rom_fury = folder + sep + zip_name(kGameFury);
}

// The sections a game may have of its own ("Save for this game" in the pause menu): the picture, the sound, the controls,
// the force feedback and the outputs. The ROM folder, the versions, the DIP switches, the adjustments and the link stay common.
static bool own_section(const std::string &sec)
{
	static const char *const own[] = {"video", "audio", "controls", "digital", "gamepad", "analog", "keyboard_analog", "ffb", "ffb_modern", "outputs", "own"};
	for (const char *o : own) if (sec == o) return true;
	return false;
}

std::string Settings::game_ini_path(const std::string &ini_path, int game)
{
	const char *key = game_key(game);
	std::string base = ini_path;
	if (base.size() > 4 && lower(base.substr(base.size() - 4)) == ".ini") base.resize(base.size() - 4);
	return base + "." + key + ".ini";
}

bool Settings::load(const std::string &path) { return load_file(path, false); }
bool Settings::load_game(const std::string &path) { return load_file(path, true); }

bool Settings::load_file(const std::string &path, bool own_only)
{
	std::ifstream f(path, std::ios::binary);
	if (!f) return false;
	std::stringstream ss;
	ss << f.rdbuf();
	if (!load_text(ss.str(), own_only)) return false;
	// (the common file without a Rush set: the first Rush game's own file of before gives it - settings.h)
	if (!own_only && !rush_set_read)
		for (int game : {kGameRush, kGameRock, kGame2049})
		{
			std::ifstream g(game_ini_path(path, game), std::ios::binary);
			if (!g) continue;
			std::stringstream gs;
			gs << g.rdbuf();
			const Ini own = parse_ini(gs.str());
			if (!own.count("digital") && !own.count("gamepad")) continue;
			Reader r{own};
			std::map<std::string, std::string> &rkey = rush_bindings ? controls.key : other_key, &rpad = rush_bindings ? controls.pad : other_pad;
			for (const ActionInfo &a : action_table()) { r.str("digital", a.id, rkey[a.id]); r.str("gamepad", a.id, rpad[a.id]); }
			rush_has_no_start();
			break;
		}
	return true;
}

bool Settings::load_text(const std::string &text, bool own_only)
{
	Ini ini = parse_ini(text);
	// (a game's own file: only its own sections, laid over what the common file gave)
	if (own_only) for (auto it = ini.begin(); it != ini.end();) it = own_section(it->first) ? std::next(it) : ini.erase(it);
	Reader r{ini};

	if (!own_only)
	{
		r.str("game", "rom", rom);
		r.str("game", "version", version);
		// (the three zips, as older configurations name them: the folder is taken from them when none is given)
		std::string old_usa, old_world, old_offroad;
		r.str("game", "rom_usa", old_usa);
		r.str("game", "rom_world", old_world);
		r.str("game", "version_usa", version_usa);
		r.str("game", "version_world", version_world);
		r.str("game", "version_rush2049", version_2049);
		version_2049_chosen = r.get("game", "version_rush2049") != nullptr;   // (a file from before: its version stays)
		r.boolean("game", "version_rush2049_chosen", version_2049_chosen);
		if (version_2049 != "sf2049se-1.00") version_2049 = "sf2049-1.04";   // (San Francisco Rush 2049: MAME's parent set, or its Special Edition)
		r.str("game", "rom_offroad", old_offroad);
		if (old_usa.empty() && old_world.empty() && old_offroad.empty() && !rom.empty()) old_usa = rom;
		if (!r.get("game", "rom_folder"))
		{
			for (const std::string *old : {&old_usa, &old_world, &old_offroad})
				if (!old->empty())
				{
					const size_t cut = old->find_last_of("/\\");
					rom_folder = cut == std::string::npos ? "." : old->substr(0, cut);
					break;
				}
		}
		else r.str("game", "rom_folder", rom_folder);
		if (rom_folder.empty()) rom_folder = "roms";
		resolve_roms();
		if (version.rfind("offroad-", 0) == 0 || version.rfind("exotica-", 0) == 0 || version.rfind("calspeed-", 0) == 0 || version.rfind("sfrush", 0) == 0 || version.rfind("sf2049", 0) == 0 || version.rfind("cartfury-", 0) == 0) {}
		else if (version.rfind("world-", 0) == 0)
		{
			if (!r.get("game", "version_world")) version_world = version;
		}
		else
		{
			if (!r.get("game", "version_usa")) version_usa = version;
		}
		// The versions the program offers (the launcher's Home page): Cruis'n USA 4.5, Cruis'n World 2.4 and 2.5. A
		// configuration that names another revision gets the default.
		if (version_usa != "4.5") version_usa = "4.5";
		if (version_world != "world-2.4" && version_world != "world-2.5" && version_world != "world-1.3") version_world = "world-2.4";
		version_offroad = "offroad-1.63";   // (Off Road Challenge: the last revision)
		version_exotica = "exotica-2.4";   // (Cruis'n Exotica: the last revision, the one that is recompiled)
		version_calspeed = "calspeed-2.1a";   // (California Speed: MAME's parent set, version 2.1a of 17 April 1998)
		version_rush = "sfrush-1.06";   // (San Francisco Rush, San Francisco Rush The Rock: MAME's parent sets)
		version_rock = "sfrushrk-1.2";
		switch (game_of_version(version))
		{
		case kGameWorld: version = version_world; rom = rom_world; break;
		case kGameOffroad: version = version_offroad; rom = rom_offroad; break;
		case kGameExotica: version = version_exotica; rom = rom_exotica; break;
		case kGameCalspeed: version = version_calspeed; rom = rom_calspeed; break;
		case kGameRush: version = version_rush; rom = rom_rush; break;
		case kGameRock: version = version_rock; rom = rom_rock; break;
		case kGame2049: version = version_2049; rom = rom_2049; break;
		case kGameFury: version = version_fury; rom = rom_fury; break;
		default: version = version_usa; rom = rom_usa; break;
		}
		r.str("game", "nvram", nvram);
		r.boolean("game", "show_launcher", show_launcher);
		r.boolean("game", "big_picture", big_picture);
		r.boolean("game", "menu_sounds", menu_sounds);
		r.boolean("game", "update_check", update_check);
		r.str("game", "update_skip", update_skip);
		r.boolean("game", "pause_window", pause_window);
		r.boolean("game", "fast_boot", fast_boot);
		r.integer("game", "rubberband", rubberband, 0, 300);
		rubberband_usa = rubberband_world = rubberband;
		r.integer("game", "rubberband_usa", rubberband_usa, 0, 300);
		r.integer("game", "rubberband_world", rubberband_world, 0, 300);
		r.integer("game", "rubberband_offroad", rubberband_offroad, 0, 300);
		r.integer("game", "dsp_thread", dsp_thread, -1, 1);
		r.integer("game", "rush_sound_thread", rush_sound_thread, -1, 1);
		r.boolean("game", "steady_cadence", steady_cadence);
		r.boolean("game", "calspeed_full_rate", calspeed_full_rate);
		r.boolean("game", "rush_full_rate", rush_full_rate);
		r.boolean("game", "rock_full_rate", rock_full_rate);
		r.boolean("game", "rush2049_full_rate", rush2049_full_rate);
		r.boolean("game", "cartfury_full_rate", fury_full_rate);
		r.boolean("game", "rush_colour_pick", rush_colour_pick);
		r.boolean("game", "rock_colour_pick", rock_colour_pick);
		r.boolean("game", "rush_solid_first", rush_solid_first);
		r.boolean("game", "rock_solid_first", rock_solid_first);
		r.boolean("game", "rush_view_lamps", rush_view_lamps);
		r.boolean("game", "rock_view_lamps", rock_view_lamps);
		r.boolean("game", "rush_full_announcer", rush_full_announcer);
		r.integer("game", "rush_announcer_level", rush_announcer_level, 100, 400);
		r.integer("game", "rock_announcer_level", rock_announcer_level, 100, 400);
		r.integer("game", "world_draw_ns", world_draw_ns, 0, 200);
	}

	r.choice("video", "renderer", video.renderer, kRenderer);
	r.choice("video", "window_mode", video.window_mode, kWindow);
	r.integer("video", "window_width", video.window_w, 320, 16384);
	r.integer("video", "window_height", video.window_h, 240, 16384);
	r.integer("video", "monitor", video.monitor, 0, 15);
	r.str("video", "monitor_device", video.monitor_device);
	r.integer("video", "internal_scale", video.internal_scale, 1, 8);
	r.choice("video", "aspect", video.aspect, kAspect);
	r.boolean("video", "integer_scale", video.integer_scale);
	r.boolean("video", "vsync", video.vsync);
	r.boolean("video", "display_sync", video.display_sync);
	r.boolean("video", "texture_filter", video.texture_filter);
	r.boolean("video", "smooth_output", video.smooth_output);
	r.boolean("video", "frame_ahead_limit", video.frame_ahead_limit);
	r.boolean("video", "interpolate", video.interpolate);
	if (!VideoSettings::kInterpolateAvailable) video.interpolate = false; // switched off for now (settings.h)
	r.boolean("video", "hide_mouse", video.hide_mouse);
	r.boolean("video", "clean_sky", video.clean_sky);
	r.boolean("video", "no_dither", video.no_dither);
	r.integer("video", "supersampling", video.supersampling, 1, 2);
	r.boolean("video", "perspective", video.perspective);
	r.boolean("video", "distance_fade", video.distance_fade);
	r.integer("video", "look", video.look, 0, 2);
	if (video.look == 1) video.look = 0;   // ("modern", the glow: taken out on 27 November 2026)
	r.integer("video", "look_strength", video.look_strength, 0, 100);
	r.boolean("video", "export_textures", video.export_textures);
	r.boolean("video", "export_variants", video.export_variants);
	r.boolean("video", "replace_textures", video.replace_textures);
	// (per game since 14 December 2026; an older ini's single switch stands for all three)
	video.replace_textures_usa = video.replace_textures_world = video.replace_textures_offroad = video.replace_textures_exotica = video.replace_textures_calspeed = video.replace_textures_rush = video.replace_textures_rock = video.replace_textures_2049 = video.replace_textures_fury = video.replace_textures;
	r.boolean("video", "replace_textures_usa", video.replace_textures_usa);
	r.boolean("video", "replace_textures_world", video.replace_textures_world);
	r.boolean("video", "replace_textures_offroad", video.replace_textures_offroad);
	r.boolean("video", "replace_textures_exotica", video.replace_textures_exotica);
	r.boolean("video", "replace_textures_calspeed", video.replace_textures_calspeed);
	r.boolean("video", "replace_textures_rush", video.replace_textures_rush);
	r.boolean("video", "replace_textures_rock", video.replace_textures_rock);
	r.boolean("video", "replace_textures_rush2049", video.replace_textures_2049);
	r.boolean("video", "replace_textures_cartfury", video.replace_textures_fury);
	r.integer("video", "texture_pack_mb", video.texture_pack_mb, 64, 4032);
	r.boolean("video", "texture_mipmaps", video.texture_mipmaps);
	r.boolean("video", "widescreen_hack", video.widescreen_hack);
	r.boolean("video", "no_lod", video.no_lod);
	r.boolean("video", "car_depth", video.car_depth);
	r.boolean("video", "subpixel", video.subpixel);
	r.boolean("video", "smooth_camera", video.smooth_camera);
	r.boolean("video", "scene_depth", video.scene_depth);
	r.boolean("video", "clean_cutouts", video.clean_cutouts);
	r.choice("video", "hud", video.hud, kHud);
	r.str("video", "bezel_usa", video.bezel_usa);
	r.str("video", "bezel_world", video.bezel_world);
	r.str("video", "bezel_offroad", video.bezel_offroad);
	r.str("video", "bezel_exotica", video.bezel_exotica);
	r.str("video", "bezel_calspeed", video.bezel_calspeed);
	r.str("video", "bezel_rush", video.bezel_rush);
	r.str("video", "bezel_rock", video.bezel_rock);
	r.str("video", "bezel_rush2049", video.bezel_2049);
	r.str("video", "bezel_cartfury", video.bezel_fury);
	r.integer("video", "draw_distance", video.draw_distance, 25, 600);
	r.choice("video", "shadows", video.shadows, kShadow);
	r.integer("video", "shadow_strength", video.shadow_strength, 0, 100);
	r.integer("video", "shadow_softness", video.shadow_softness, 0, 100);

	r.boolean("audio", "enabled", audio.enabled);
	r.integer("audio", "volume", audio.volume, 0, 200);
	r.integer("audio", "latency_ms", audio.latency_ms, 20, 400);
	r.boolean("audio", "surround", audio.surround);
	r.boolean("audio", "surround_lfe", audio.surround_lfe);
	// (a file from before 28 December 2026: "music_level" stood there with its default, 200, without anybody's choice; another
	// value was one)
	int music_before = 200;
	r.integer("audio", "music_level", music_before, 25, 200);
	if (music_before != 200) audio.music_level = music_before;
	r.integer("audio", "music_volume", audio.music_level, 25, 200);
	r.boolean("audio", "woofer_bass_only", audio.woofer_lowpass);
	// (a file from before these two: "woofer_lowpass" stood there with its default, off, without anybody's choice; on was one)
	bool lowpass_before = false;
	r.boolean("audio", "woofer_lowpass", lowpass_before);
	if (lowpass_before && !r.get("audio", "woofer_bass_only")) audio.woofer_lowpass = true;
	for (int i = 0; i < AudioSettings::kSpeakers; i++)
	{
		const std::string k = AudioSettings::kSpeakerKey[i];
		r.integer("audio", ("level_" + k).c_str(), audio.mix_level[i], 0, 200);
		r.integer("audio", ("position_" + k).c_str(), audio.mix_position[i], -100, 100);
	}

	// the bindings (settings.h, "Two sets"): the common file's [digital] / [gamepad] are the Cruis'n family's, a game's
	// own file's are its game's only with its mark - a file from before carries a copy without it, which is not read
	own_bindings = false;
	// (a file from before CART Fury's Boost had an action of its own - it was the radio's until 29 December 2026: the same button)
	auto boost_was_radio = [&](std::map<std::string, std::string> &k, const char *section) {
		if (!r.get(section, "boost") && r.get(section, "radio")) k["boost"] = k["radio"];
	};
	if (own_only && (ini.count("digital") || ini.count("gamepad")))
	{
		r.boolean("own", "bindings", own_bindings);
		std::map<std::string, std::string> key = controls.key, pad = controls.pad;
		for (const ActionInfo &a : action_table()) { r.str("digital", a.id, key[a.id]); r.str("gamepad", a.id, pad[a.id]); }
		if (rush_bindings) { key["start"] = "NONE"; pad["start"].clear(); }
		boost_was_radio(key, "digital"); boost_was_radio(pad, "gamepad");
		if (own_bindings) { controls.key = key; controls.pad = pad; }
	}
	if (!own_only)
	{
		std::map<std::string, std::string> &key = !own_only && rush_bindings ? other_key : controls.key, &pad = !own_only && rush_bindings ? other_pad : controls.pad;
		for (const ActionInfo &a : action_table())
		{
			r.str("digital", a.id, key[a.id]);
			r.str("gamepad", a.id, pad[a.id]);
			// (a file from before the menu had its own actions: its empty "pause" button gets the default, the pad's Home)
			if (std::string(a.id) == "pause" && pad[a.id].empty() && !r.get("gamepad", "menu_accept")) pad[a.id] = a.def_pad;
		}
		// (a file from before the chat - and the voice chat - had its key: not where the player has put something else on it)
		auto new_key = [&](std::map<std::string, std::string> &k, const char *section, const char *id) {
			if (r.get(section, id)) return;
			const std::string mine = " " + k[id] + " ";   // ("LEFT OR A": several keys of one action)
			for (const auto &other : k) if (other.first != id && (" " + other.second + " ").find(mine) != std::string::npos) { k[id] = "NONE"; return; }
		};
		for (const char *id : {"chat", "talk"}) new_key(key, "digital", id);
		boost_was_radio(key, "digital"); boost_was_radio(pad, "gamepad");
		// the Rush games' set; a file from before there were two has none: the same as the others' then
		std::map<std::string, std::string> &rkey = rush_bindings ? controls.key : other_key, &rpad = rush_bindings ? controls.pad : other_pad;
		rush_set_read = ini.count("digital_rush") || ini.count("gamepad_rush");
		if (!rush_set_read) { rkey = key; rpad = pad; }
		else for (const ActionInfo &a : action_table()) { r.str("digital_rush", a.id, rkey[a.id]); r.str("gamepad_rush", a.id, rpad[a.id]); }
		if (rush_set_read) for (const char *id : {"chat", "talk"}) new_key(rkey, "digital_rush", id);
		// (the Rush cabinets have no start button - the user, 25 December 2026: nothing is bound to it there, the gas starts a game)
		rush_has_no_start();
	}
	if (auto v = r.get("analog", "steer_axis")) controls.steer = parse_axis(*v);
	if (auto v = r.get("analog", "accel_axis")) controls.accel = parse_axis(*v);
	if (auto v = r.get("analog", "brake_axis")) controls.brake = parse_axis(*v);
	if (auto v = r.get("analog", "clutch_axis")) controls.clutch = parse_axis(*v);
	r.integer("analog", "steer_deadzone", controls.steer_deadzone, 0, 50);
	// (a file from before stick_deadzone: a slider moved with nothing bound was meant for the pad's stick)
	if (!r.get("analog", "stick_deadzone") && r.get("analog", "steer_deadzone") && !controls.steer.bound() && controls.steer_deadzone != ControlSettings{}.steer_deadzone)
		controls.stick_deadzone = controls.steer_deadzone;
	r.integer("analog", "stick_deadzone", controls.stick_deadzone, 0, 50);
	r.integer("analog", "steer_range", controls.steer_range, 10, 200);
	{
		std::string m = controls.stick_mode ? "relative" : "direct";
		r.str("analog", "stick_mode", m);
		controls.stick_mode = m == "relative" ? 1 : 0;
	}
	r.integer("analog", "stick_sensitivity", controls.stick_sensitivity, 10, 300);
	{   // (a file from before the "Gamepad" preset with the stick as it was: the preset's curve)
		const bool before = !r.get("analog", "stick_smoothing") && r.get("analog", "stick_linearity");
		r.integer("analog", "stick_linearity", controls.stick_linearity, 0, 100);
		if (before && controls.stick_linearity == 100 && controls.stick_sensitivity == 100) controls.stick_linearity = ControlSettings::kStickLinearity;
	}
	r.integer("analog", "stick_smoothing", controls.stick_smoothing, 0, 300);
	r.integer("analog", "stick_return", controls.stick_return, 0, 300);
	{   // (pedal_deadzone: one deadzone for both pedals, before 12 December 2026)
		int old = -1;
		r.integer("analog", "pedal_deadzone", old, 0, 50);
		if (old >= 0) controls.accel_deadzone = controls.brake_deadzone = old;
	}
	r.integer("analog", "accel_deadzone", controls.accel_deadzone, 0, 90);
	r.integer("analog", "accel_full", controls.accel_full, 10, 100);
	r.integer("analog", "accel_linearity", controls.accel_linearity, 0, 100);
	r.integer("analog", "brake_deadzone", controls.brake_deadzone, 0, 90);
	r.integer("analog", "brake_full", controls.brake_full, 10, 100);
	r.integer("analog", "brake_linearity", controls.brake_linearity, 0, 100);
	r.integer("analog", "clutch_deadzone", controls.clutch_deadzone, 0, 90);
	r.integer("analog", "clutch_full", controls.clutch_full, 10, 100);
	r.integer("analog", "clutch_linearity", controls.clutch_linearity, 0, 100);
	struct { const char *p; AnalogKeys *k; } ak[] = {{"steer", &controls.steer_keys}, {"accel", &controls.accel_keys}, {"brake", &controls.brake_keys}};
	for (auto &e : ak)
	{
		r.integer("keyboard_analog", (std::string(e.p) + "_sensitivity").c_str(), e.k->sensitivity, 1, 400);
		r.integer("keyboard_analog", (std::string(e.p) + "_key_delta").c_str(), e.k->key_delta, 1, 400);
		r.integer("keyboard_analog", (std::string(e.p) + "_center_delta").c_str(), e.k->center_delta, 0, 400);
	}
	r.choice("controls", "shifter", controls.shifter, kShifter);
	r.boolean("controls", "background_input", controls.background_input);
	r.boolean("controls", "menu_steps", controls.menu_steps);
	r.boolean("controls", "allow_duplicate_devices", controls.allow_duplicate_devices);
	r.str("controls", "ignore_devices", controls.ignore_devices);
	r.boolean("controls", "sdl_gamepads", controls.sdl_gamepads);
	r.boolean("controls", "known_pads", controls.known_pads);

	r.boolean("ffb", "enabled", ffb.enabled);
	r.str("ffb", "device", ffb.device);
	r.integer("network", "mode", network.mode, 0, 2);
	r.str("network", "address", network.address);
	r.integer("network", "port", network.port, 1, 65535);
	r.integer("network", "cabinet", network.cabinet, 2, 4);
	r.boolean("network", "framesync", network.framesync);
	r.boolean("network", "smooth", network.smooth);
	r.boolean("network", "notices", network.notices);
	r.boolean("network", "notices_lan", network.notices_lan);
	r.boolean("network", "show_ping", network.show_ping);
	r.boolean("network", "auto_start", network.auto_start);
	r.boolean("network", "fair_pick", network.fair_pick);
	r.boolean("network", "upnp", network.upnp);
	r.str("network", "name", network.name);
	r.str("network", "lobby", network.lobby);
	r.boolean("network", "rooms_show", network.rooms_show);
	r.boolean("network", "rooms_notice", network.rooms_notice);
	r.str("network", "rooms_server", network.rooms_server);
	r.str("network", "room_password", network.room_password);
	r.boolean("network", "voice", network.voice);
	r.boolean("network", "voice_push_to_talk", network.voice_push_to_talk);
	r.boolean("network", "voice_mic_off", network.voice_mic_off);
	r.str("network", "voice_mic", network.voice_mic);
	r.integer("network", "voice_mic_volume", network.voice_mic_volume, 0, 300);
	r.integer("network", "voice_volume", network.voice_volume, 0, 200);
	r.integer("network", "voice_gate", network.voice_gate, -70, -10);
	r.integer("ffb", "strength", ffb.strength, 0, 200);
	r.integer("ffb", "strength_usa", ffb.strength_usa, 0, 300);
	r.integer("ffb", "strength_world", ffb.strength_world, 0, 300);
	r.integer("ffb", "strength_offroad", ffb.strength_offroad, 0, 300);
	r.integer("ffb", "strength_exotica", ffb.strength_exotica, 0, 300);
	r.integer("ffb", "strength_calspeed", ffb.strength_calspeed, 0, 300);
	r.integer("ffb", "strength_rush", ffb.strength_rush, 0, 300);
	r.integer("ffb", "strength_rock", ffb.strength_rock, 0, 300);
	r.integer("ffb", "strength_rush2049", ffb.strength_2049, 0, 300);
	r.integer("ffb", "strength_cartfury", ffb.strength_fury, 0, 300);
	r.integer("ffb", "device_gain", ffb.device_gain, 0, 100);
	// One strength per game (27 November 2026): what an older file has as the overall strength and as the device's gain
	// goes into the three, and both stay at 100 %.
	if (ffb.strength != 100 || ffb.device_gain != 100)
	{
		for (int *g : {&ffb.strength_usa, &ffb.strength_world, &ffb.strength_offroad, &ffb.strength_exotica, &ffb.strength_calspeed, &ffb.strength_rush, &ffb.strength_rock, &ffb.strength_2049, &ffb.strength_fury})
			*g = std::clamp(int(int64_t(*g) * ffb.strength * ffb.device_gain / 10000), 0, 300);
		ffb.strength = ffb.device_gain = 100;
	}
	r.boolean("ffb", "invert", ffb.invert);
	r.boolean("ffb", "rumble", ffb.rumble);
	r.integer("ffb", "rumble_strength", ffb.rumble_strength, 0, 200);
	r.choice("ffb", "mode", ffb.mode, kFfbMode);
	r.integer("ffb_modern", "aligning", ffb.fx_aligning, 0, 200);
	r.integer("ffb_modern", "centering", ffb.fx_centering, 0, 200);
	r.integer("ffb_modern", "menu", ffb.fx_menu, 0, 200);
	r.integer("ffb_modern", "impact", ffb.fx_impact, 0, 200);
	r.integer("ffb_modern", "offroad", ffb.fx_offroad, 0, 200);
	r.integer("ffb_modern", "object", ffb.fx_object, 0, 200);
	r.integer("ffb_modern", "standstill", ffb.fx_standstill, 0, 200);
	r.integer("ffb_modern", "engine_ms_idle", ffb.engine_ms_idle, 4, 200);
	r.integer("ffb_modern", "engine_ms_max", ffb.engine_ms_max, 4, 200);
	r.integer("ffb_modern", "kerb", ffb.fx_kerb, 0, 200);
	r.integer("ffb_modern", "bump", ffb.fx_bump, 0, 200);
	r.integer("ffb_modern", "collision", ffb.fx_collision, 0, 200);
	r.integer("ffb_modern", "spin", ffb.fx_spin, 0, 200);
	r.integer("ffb_modern", "landing", ffb.fx_landing, 0, 200);
	r.integer("ffb_modern", "impact_ms", ffb.ms_impact, 30, 1500);
	r.integer("ffb_modern", "kerb_ms", ffb.ms_kerb, 30, 1500);
	r.integer("ffb_modern", "bump_ms", ffb.ms_bump, 30, 1500);
	r.integer("ffb_modern", "collision_ms", ffb.ms_collision, 30, 1500);
	r.integer("ffb_modern", "object_ms", ffb.ms_object, 30, 1500);
	r.integer("ffb_modern", "landing_ms", ffb.ms_landing, 30, 1500);
	r.integer("ffb_modern", "engine", ffb.fx_engine, 0, 200);
	r.integer("ffb_modern", "skid", ffb.fx_skid, 0, 200);
	r.integer("ffb_modern", "air", ffb.fx_air, 0, 200);
	r.integer("ffb_modern", "understeer", ffb.fx_understeer, 0, 200);
	r.integer("ffb_modern", "boost", ffb.fx_boost, 0, 200);
	r.integer("ffb_modern", "rev", ffb.fx_rev, 0, 200);

	r.choice("outputs", "mode", outputs.mode, kOutput);
	r.integer("outputs", "port", outputs.port, 1, 65535);
	r.str("outputs", "game_name", outputs.game_name);

	if (!own_only)
	{
		int d = dsw;
		r.integer("dip", "switches", d, 0, 0xffff);
		if (d == 0xf9fe) d = 0xf9bf;   // the former default (motion on, link slave): never chosen by hand, follow the new default
		dsw = uint16_t(d);
		int du = dsw_usa, dw = dsw_world, dor = dsw_offroad;
		r.integer("dip", "switches_offroad", dor, 0, 0xffff);
		dsw_offroad = uint16_t(dor);
		int dex = dsw_exotica;
		r.integer("dip", "switches_exotica", dex, 0, 0xffff);
		dsw_exotica = uint16_t(dex);
		int dcs = dsw_calspeed;
		r.integer("dip", "switches_calspeed", dcs, 0, 0xffff);
		dsw_calspeed = uint16_t(dcs);
		int dru = dsw_rush, dro = dsw_rock;
		r.integer("dip", "switches_rush", dru, 0, 0xffff);
		r.integer("dip", "switches_rock", dro, 0, 0xffff);
		dsw_rush = uint16_t(dru);
		dsw_rock = uint16_t(dro);
		int d49 = dsw_2049;
		r.integer("dip", "switches_rush2049", d49, 0, 0xffff);
		dsw_2049 = uint16_t(d49);
		int d49se = dsw_2049se;
		r.integer("dip", "switches_rush2049se", d49se, 0, 0xffff);
		dsw_2049se = uint16_t(d49se);
		int dfury = dsw_fury;
		r.integer("dip", "switches_cartfury", dfury, 0, 0xffff);
		dsw_fury = uint16_t(dfury);
		adjustments_exotica.clear();
		for (int i = 1; i < 0x40; ++i)
		{
			const std::string key = "adj_" + std::to_string(i);
			int n = 0;
			if (r.get("adjustments_exotica", key)) { r.integer("adjustments_exotica", key.c_str(), n, -1000000, 1000000); adjustments_exotica[i] = n; }
		}
		adjustments_calspeed.clear();
		{
			int n = 0;
			const calspeed_options::Option *t = calspeed_options::options(n);
			for (int i = 0; i < n; ++i)
			{
				int v = 0;
				if (r.get("adjustments_calspeed", t[i].key)) { r.integer("adjustments_calspeed", t[i].key, v, 0, t[i].count - 1); adjustments_calspeed[t[i].key] = v; }
			}
		}
		for (int rock = 0; rock < 2; ++rock)
		{
			auto &to = rock ? adjustments_rock : adjustments_rush;
			const char *section = rock ? "adjustments_rock" : "adjustments_rush";
			to.clear();
			int n = 0;
			const rush_options::Option *t = rush_options::options(rock != 0, n);
			for (int i = 0; i < n; ++i)
			{
				int v = 0;
				if (r.get(section, t[i].key)) { r.integer(section, t[i].key, v, 0, t[i].count - 1); to[t[i].key] = v; }
			}
		}
		adjustments_2049.clear();
		{
			int n = 0;
			// (both editions' options: the Special Edition has two tracks more and two options fewer)
			for (const bool se : {false, true})
			{
				const rush2049_options::Option *t = rush2049_options::options(se, n);
				for (int i = 0; i < n; ++i)
				{
					int v = 0;
					if (r.get("adjustments_rush2049", t[i].key)) { r.integer("adjustments_rush2049", t[i].key, v, 0, t[i].count - 1); adjustments_2049[t[i].key] = v; }
				}
			}
		}
		adjustments_fury.clear();
		{
			int n = 0;
			const cartfury_options::Option *t = cartfury_options::options(n);
			for (int i = 0; i < n; ++i)
			{
				int v = 0;
				if (r.get("adjustments_cartfury", t[i].key)) { r.integer("adjustments_cartfury", t[i].key, v, 0, t[i].count - 1); adjustments_fury[t[i].key] = v; }
			}
		}
		adjustments_offroad.clear();
		for (int i = 1; i < 48; ++i)
		{
			const std::string key = "adj_" + std::to_string(i);
			int n = 0;
			if (r.get("adjustments_offroad", key)) { r.integer("adjustments_offroad", key.c_str(), n, -1000000, 1000000); adjustments_offroad[i] = n; }
		}
		if (!r.get("dip", "switches_usa")) du = d;
		r.integer("dip", "switches_usa", du, 0, 0xffff);
		r.integer("dip", "switches_world", dw, 0, 0xffff);
		dsw_usa = uint16_t(du); dsw_world = uint16_t(dw);
		int world_schema = 0;
		r.integer("adjustments_world", "schema", world_schema, 0, 2);
		for (int i = 0; i <= 47; ++i)
		{
			int n = 0;
			const std::string key = "adj_" + std::to_string(i);
			if (r.get("adjustments_usa", key)) { r.integer("adjustments_usa", key.c_str(), n, 0, 1000000); adjustments_usa[i] = n; }
			if (r.get("adjustments_world", key)) { r.integer("adjustments_world", key.c_str(), n, 0, 1000000); adjustments_world[i] = n; }
		}
		if (world_schema < 2)
		{
			// Early World builds copied USA's adjustment numbers for these three fields.
			const auto old = adjustments_world;
			for (int i : {25, 26, 28}) adjustments_world.erase(i);
			for (const auto [from, to] : {std::pair{25, 26}, std::pair{26, 27}, std::pair{28, 29}})
				if (auto it = old.find(from); it != old.end()) adjustments_world[to] = it->second;
		}
	}
	const bool no_music = !r.get("audio", "music_level") && !r.get("audio", "music_volume"), no_lamps = !r.get("game", "rush_view_lamps");
	if (!own_only && (no_music || no_lamps))
	{
		// (a file from before the music's level or the car selection's lamps: who has the preset Original keeps the game's own)
		Settings as_before = *this;
		if (no_music) { as_before.audio.woofer_lowpass = false; as_before.audio.music_level = 100; }
		if (no_lamps) as_before.rush_view_lamps = as_before.rock_view_lamps = false;
		if (as_before.is_preset(kPresetOriginal))
		{
			audio = as_before.audio;
			rush_view_lamps = as_before.rush_view_lamps; rock_view_lamps = as_before.rock_view_lamps;
		}
	}
	return true;
}

bool Settings::save(const std::string &path) const { return write_file(path, ini_text()); }

std::string Settings::rest_text() const
{
	std::istringstream in(ini_text());
	std::string line, out;
	bool keep = false;
	while (std::getline(in, line))
	{
		if (!line.empty() && line[0] == '[')
		{
			const std::string sec = lower(trim(line.substr(1, line.find(']') - 1)));
			keep = !own_section(sec) && sec != "digital_rush" && sec != "gamepad_rush";
		}
		if (keep) out += line + "\n";
	}
	return out;
}

bool Settings::load_rest_text(const std::string &text)
{
	// (as a whole file made of these settings with that text in it: every key is there, nothing is taken for an old file)
	Settings t = *this;
	if (!t.load_text(ini_text() + "\n" + text, false)) return false;
	t.own_bindings = own_bindings;
	*this = t;
	return true;
}

std::string Settings::carry_changes(const std::string &before, const std::string &now, const std::string &onto, int *changed)
{
	const Ini a = parse_ini(before), b = parse_ini(now);
	auto value = [](const Ini &ini, const std::string &sec, const std::string &key) -> const std::string * {
		const auto s = ini.find(sec);
		if (s == ini.end()) return nullptr;
		const auto k = s->second.find(key);
		return k == s->second.end() ? nullptr : &k->second;
	};
	std::istringstream in(onto);
	std::string line, section, out;
	int n = 0;
	while (std::getline(in, line))
	{
		const std::string t = trim(line);
		const size_t eq = t.find('=');
		if (!t.empty() && t[0] == '[') section = lower(trim(t.substr(1, t.find(']') - 1)));
		else if (!t.empty() && t[0] != ';' && t[0] != '#' && eq != std::string::npos)
		{
			const std::string key = lower(trim(t.substr(0, eq)));
			const std::string *was = value(a, section, key), *is = value(b, section, key);
			if (was && is && *was != *is) { line = key + " = " + *is; n++; }
		}
		out += line + "\n";
	}
	if (changed) *changed = n;
	return out;
}

bool Settings::save_game(const std::string &path) const
{
	// the text with the game's bindings as [digital] / [gamepad], of it only the game's own sections
	std::istringstream in(ini_text(true, own_bindings));
	std::string line, out = "; MidV Recomp -- this game's own settings (SAVE FOR THIS GAME in the launcher or the pause menu), laid over midvunit.ini.\n"
	                        "; Delete the file (or press \"Use the common settings\" in the launcher) and the game takes the common settings again.\n\n";
	bool keep = false;
	while (std::getline(in, line))
	{
		if (!line.empty() && line[0] == '[')
		{
			const size_t e = line.find(']');
			keep = own_section(lower(trim(line.substr(1, e == std::string::npos ? std::string::npos : e - 1))));
		}
		if (keep) out += line + "\n";
	}
	return write_file(path, out);
}

std::string Settings::ini_text(bool own, bool with_bindings) const
{
	std::ostringstream o;
	auto b = [](bool v) { return v ? "true" : "false"; };
	o << "; MidV Recomp -- written by the launcher. Every key is optional; defaults apply.\n\n";
	o << "[game]\n; rom_folder: the folder with crusnusa.zip, crusnwld.zip, offroadc.zip, crusnexo.zip, calspeed.zip, sfrush.zip, sfrushrk.zip and sf2049.zip or sf2049se.zip, cartfury.zip (\"roms\": beside the programs)\nrom_folder = " << rom_folder
	  << "\nversion = " << version
	  << "\nversion_usa = " << version_usa << "\nversion_world = " << version_world
	  << "\n; San Francisco Rush 2049: sf2049-1.04 | sf2049se-1.00 (the Special Edition: sf2049se.zip, its disk in the folder sf2049se)\nversion_rush2049 = " << version_2049
	  << "\n; true: that version was chosen in the launcher; false: the Special Edition where its set is there, else 1.04\nversion_rush2049_chosen = " << b(version_2049_chosen)
	  << "\nnvram = " << nvram
	  << "\nshow_launcher = " << b(show_launcher) << "\n; the launcher opens as Big Picture (a row of games, for a pad or a handheld) instead of the menu\nbig_picture = " << b(big_picture) << "\n; Big Picture, its menus and the pause menu make sounds\nmenu_sounds = " << b(menu_sounds) << "\n; the launcher looks for a new release on GitHub when it opens, and asks before it installs one; update_skip: the release it does not ask about again\nupdate_check = " << b(update_check) << "\nupdate_skip = " << update_skip << "\n; the pause menu in a game: false the game's menu from the right edge, true the launcher's pages in a window\npause_window = " << b(pause_window) << "\nfast_boot = " << b(fast_boot) << "\n; opponents' rubber band (catch-up boost) in percent of the original: 100 original, 50 reduced, 0 none\nrubberband = " << rubberband
	  << "\nrubberband_usa = " << rubberband_usa << "\nrubberband_world = " << rubberband_world << "\nrubberband_offroad = " << rubberband_offroad
	  << "\n; the sound processor on its own thread (same sound, less time per frame): -1 auto (4+ CPU threads), 0 off, 1 on\ndsp_thread = " << dsp_thread
	  << "\n; the same for San Francisco Rush, The Rock and Rush 2049 (auto: 6+ CPU threads)\nrush_sound_thread = " << rush_sound_thread
	  << "\n; a game picture every second refresh without exception, and the legs of Cruise the USA after the first run at the race's\n; frame rate. Cruis'n USA 4.4 / 4.5: the game runs from one vblank to its next wait, without time slices (the native\n; schedule); other revisions: the CPU gets what a frame still needs before its vblank\n; (false = the arcade machine exactly as it is, with its own slowdowns)\nsteady_cadence = " << b(steady_cadence)
	  << "\n; California Speed: a game picture every frame in the race and the attract mode (the board runs four times as fast between two refreshes;\n; the game's clock stays its own). false = as the board: a picture every second frame, every third in busy scenes\ncalspeed_full_rate = " << b(calspeed_full_rate)
	  << "\n; San Francisco Rush, San Francisco Rush The Rock, San Francisco Rush 2049: likewise a game picture every frame (false: every second, as the board)\nrush_full_rate = " << b(rush_full_rate) << "\nrock_full_rate = " << b(rock_full_rate) << "\nrush2049_full_rate = " << b(rush2049_full_rate)
	  << "\n; CART Fury: the time for the picture it draws every frame by itself, also where the board was too slow for it\ncartfury_full_rate = " << b(fury_full_rate)
	  << "\n; San Francisco Rush, San Francisco Rush The Rock: View 3 on the car selection steps through the car's colours, in a\n; game alone (a linked cabinet keeps the colour of its place). false = as the cabinet: the colour of its place\nrush_colour_pick = " << b(rush_colour_pick) << "\nrock_colour_pick = " << b(rock_colour_pick)
	  << "\n; San Francisco Rush, San Francisco Rush The Rock: a car stays whole where a ray of light lies between it and the\n; camera (the first track's tunnel). false = as the game does it: the car is cut away there for a few pictures\nrush_solid_first = " << b(rush_solid_first) << "\nrock_solid_first = " << b(rock_solid_first)
	  << "\n; San Francisco Rush, San Francisco Rush The Rock: with Radio held on the car selection the lamps of View 2 (computer cars)\n; and View 3 (the wheel's force) blink, the buttons that set something. false = as the game does it: View 1 and View 2 blink\nrush_view_lamps = " << b(rush_view_lamps) << "\nrock_view_lamps = " << b(rock_view_lamps)
	  << "\n; San Francisco Rush: the announcer at the start finishes his comment. false = as the game\n; does it: he is stopped four seconds after the start, in the middle of a sentence\nrush_full_announcer = " << b(rush_full_announcer)
	  << "\n; San Francisco Rush, San Francisco Rush The Rock: how loud the announcer is in the race, in percent of the game's own level\n; (100 to 400; 100 = as the game)\nrush_announcer_level = " << rush_announcer_level << "\nrock_announcer_level = " << rock_announcer_level
	  << "\n; Cruis'n World, experimental: time the board's drawing hardware takes per pixel, in nanoseconds (50 = about the board:\n; the garage of the car selection then runs at three vblanks per picture as on the cabinet, which looks less smooth). 0 = none\nworld_draw_ns = " << world_draw_ns << "\n\n";

	o << "[video]\n; renderer: cpu | opengl | vulkan      window_mode: window | borderless | fullscreen\n"
	  << "renderer = " << to_string(video.renderer) << "\nwindow_mode = " << to_string(video.window_mode)
	  << "\nwindow_width = " << video.window_w << "\nwindow_height = " << video.window_h << "\n; monitor: position in the launcher's list; monitor_device (\\\\.\\DISPLAYn) wins when that monitor is attached\nmonitor = " << video.monitor << "\nmonitor_device = " << video.monitor_device
	  << "\n; internal_scale 1..8 x the arcade's 512x400\ninternal_scale = " << video.internal_scale
	  << "\n; aspect: 4:3 | 16:9 | 21:9 | stretch\naspect = " << to_string(video.aspect)
	  << "\ninteger_scale = " << b(video.integer_scale) << "\nvsync = " << b(video.vsync) << "\n; one game frame per display refresh: smoothest picture, the game runs at the display's pace (60 Hz: 3.6 % faster than the arcade's 57.9 Hz)\ndisplay_sync = " << b(video.display_sync)
	  << ""
	  << "\n; supersampling 2: with internal_scale above 1 the picture is rendered at up to twice the window's resolution and averaged down (1: off)\nsupersampling = " << video.supersampling
	  << "\n; perspective: textures follow the polygons' depth. distance_fade: objects fade in at the end of the draw distance\nperspective = " << b(video.perspective) << "\ndistance_fade = " << b(video.distance_fade)
	  << "\n; look: 0 as rendered | 2 picture tube (scanlines, mask); look_strength in percent\nlook = " << video.look << "\nlook_strength = " << video.look_strength << "\n; textures: export_textures writes every picture the game draws to textures/usa/dump or textures/world/dump (tex_<hash>.png,\n; listed in pictures.txt); a file with the same name in textures/usa/replace or textures/world/replace (any size, the picture's proportions) is drawn instead; see docs/TEXTURES.md\n; export_variants: a file per picture and palette (needed for the right colours) | false: one per picture\nexport_textures = " << b(video.export_textures) << "\nexport_variants = " << b(video.export_variants) << "\nreplace_textures = " << b(video.replace_textures) << "\n; per game (replace_textures above: an older ini's switch for all of them)\nreplace_textures_usa = " << b(video.replace_textures_usa) << "\nreplace_textures_world = " << b(video.replace_textures_world) << "\nreplace_textures_offroad = " << b(video.replace_textures_offroad) << "\nreplace_textures_exotica = " << b(video.replace_textures_exotica) << "\nreplace_textures_calspeed = " << b(video.replace_textures_calspeed) << "\nreplace_textures_rush = " << b(video.replace_textures_rush) << "\nreplace_textures_rock = " << b(video.replace_textures_rock) << "\nreplace_textures_rush2049 = " << b(video.replace_textures_2049) << "\nreplace_textures_cartfury = " << b(video.replace_textures_fury)
	  << "\n; texture_pack_mb: graphics memory for the replacement textures; a pack that needs more is loaded at half its scale\ntexture_pack_mb = " << video.texture_pack_mb
	  << "\n; texture_mipmaps: replacement textures far away are averaged (smaller levels, 16x anisotropic filter); false = the full level alone, sharper in a still picture, flickering in motion\ntexture_mipmaps = " << b(video.texture_mipmaps)
	  << "\ntexture_filter = " << b(video.texture_filter) << "\nsmooth_output = " << b(video.smooth_output)
	  << "\n; the graphics driver may be at most one frame behind the game (false: it queues several, which adds about 35 ms of input lag)\nframe_ahead_limit = " << b(video.frame_ahead_limit)
	  << "\n; no mouse pointer over the game window\nhide_mouse = " << b(video.hide_mouse)
	  << "\n; Cruis'n World: the sky pictures in the ROM have single wrong texels (dark dots in the clouds); true replaces them\nclean_sky = " << b(video.clean_sky)
	  << "\n; California Speed, San Francisco Rush, The Rock, Rush 2049, CART Fury (GPU renderer): smooth colours; false: the Voodoo's dither pattern of its 16-bit colours, as on the cabinet\nno_dither = " << b(video.no_dither)
	  << "\n; reserved for the widescreen / rendering stage\nwidescreen_hack = " << b(video.widescreen_hack)
	  << "\n; no_lod: full detail at any distance (World draws the far road, scenery and cars more crudely; USA its far cars; Off Road its far objects; Exotica its far objects and cars, without wheels and shadow)\nno_lod = " << b(video.no_lod)
	  << "\n; car_depth: the parts of a car hide each other by their depth (the games paint them in a fixed order: a wheel can show over the body)\ncar_depth = " << b(video.car_depth)
	  << "\n; subpixel: polygon corners where the game computed them (the cabinet puts each on a whole pixel of its 512x400: edges tremble at a higher resolution)\nsubpixel = " << b(video.subpixel)
	  << "\n; scene_depth: a car is hidden by ground and scenery that lie in front of it (the games paint it over them where their order of painting says so)\nscene_depth = " << b(video.scene_depth)
	  << "\n; smooth_camera: Cruis'n USA and World, the views from behind the car: the camera turns evenly (the games turn it in steps of 0.35 degrees: the background jerks sideways)\nsmooth_camera = " << b(video.smooth_camera)
	  << "\n; clean_cutouts: cars' cut-out parts (wing mirrors) without the stray texels of the parts next to them on the texture sheet\nclean_cutouts = " << b(video.clean_cutouts)
	  << "\nhud = " << to_string(video.hud) << "\ndraw_distance = " << video.draw_distance
	  << "\n; shadows: original (the arcade's dithered quads) | modern (soft blended) | off\nshadows = " << to_string(video.shadows)
	  << "\nshadow_strength = " << video.shadow_strength << "\nshadow_softness = " << video.shadow_softness
	  << "\n; bezel_usa / bezel_world / bezel_offroad / bezel_exotica / bezel_calspeed / bezel_rush / bezel_rock / bezel_rush2049 / bezel_cartfury: a frame around the picture, a PNG in the folder \"bezels\" beside the programs with a\n; transparent screen in the middle (shown where the window is wider than the picture; empty = none)"
	  << "\nbezel_usa = " << video.bezel_usa << "\nbezel_world = " << video.bezel_world << "\nbezel_offroad = " << video.bezel_offroad << "\nbezel_exotica = " << video.bezel_exotica << "\nbezel_calspeed = " << video.bezel_calspeed << "\nbezel_rush = " << video.bezel_rush << "\nbezel_rock = " << video.bezel_rock << "\nbezel_rush2049 = " << video.bezel_2049 << "\nbezel_cartfury = " << video.bezel_fury << "\n\n";

	o << "[audio]\nenabled = " << b(audio.enabled) << "\nvolume = " << audio.volume << "\nlatency_ms = " << audio.latency_ms
	  << "\n; the San Francisco Rush games' speakers: surround = 5.1 where Windows' playback device has it (else stereo), surround_lfe = the seat's"
	     "\n; speaker on the subwoofer channel, woofer_bass_only = only the bass of Rush 2049's woofer channel, music_volume = Rush 2049's"
	     "\n; music in percent of the game's own level (25 to 200), level_* in percent (0 to 200),"
	     "\n; position_* in stereo: -100 left, 0 both sides, 100 right"
	  << "\nsurround = " << b(audio.surround) << "\nsurround_lfe = " << b(audio.surround_lfe) << "\nwoofer_bass_only = " << b(audio.woofer_lowpass) << "\nmusic_volume = " << audio.music_level;
	for (int i = 0; i < AudioSettings::kSpeakers; i++)
		o << "\nlevel_" << AudioSettings::kSpeakerKey[i] << " = " << audio.mix_level[i] << "\nposition_" << AudioSettings::kSpeakerKey[i] << " = " << audio.mix_position[i];
	o << "\n\n";

	o << "[controls]\n; shifter: sticky | toggling | sequential | h-pattern (MAME's shifter types)\nshifter = " << to_string(controls.shifter) << "\nbackground_input = " << b(controls.background_input)
	  << "\n; menu_steps: at the selection screens (track, car, transmission) a steering key or a d-pad's left / right goes"
	     "\n; one entry a press and the choice stays; false: the keys turn the wheel as in a race. Wheel and stick: unchanged"
	  << "\nmenu_steps = " << b(controls.menu_steps) << "\nallow_duplicate_devices = "
	  << b(controls.allow_duplicate_devices) << "\nignore_devices = " << controls.ignore_devices
	  << "\n; Switch, PlayStation and other HID pads through SDL3 (SDL3.dll), as Xbox pads with rumble\nsdl_gamepads = " << b(controls.sdl_gamepads)
	  << "\n; a pad from SDL's list of known pads (and gamecontrollerdb.txt beside the program) laid out as an Xbox pad\nknown_pads = " << b(controls.known_pads) << "\n\n";

	// the bindings (settings.h, "Two sets"): the common file has both families', a game's own file its game's and only
	// when they are its own
	auto keys = [&](const char *section, const std::map<std::string, std::string> &key) {
		o << "[" << section << "]\n; MAME key names (LEFT, LCONTROL, SPACE, F2, ...); NONE = unbound\n";
		for (const ActionInfo &a : action_table())
		{
			auto it = key.find(a.id);
			o << a.id << " = " << (it != key.end() && !it->second.empty() ? it->second : "NONE") << "\n";
		}
	};
	auto buttons = [&](const char *section, const std::map<std::string, std::string> &pad) {
		o << "\n[" << section << "]\n; <device> | <button n>   or   <device> | pov up|right|down|left   (device = product name, XInput = any Xbox pad)\n";
		for (const ActionInfo &a : action_table())
		{
			auto it = pad.find(a.id);
			o << a.id << " = " << (it != pad.end() ? it->second : "") << "\n";
		}
	};
	if (own)
	{
		if (with_bindings)
		{
			o << "[own]\n; this game has key and button bindings of its own (below); without this they are its family's, from midvunit.ini\nbindings = true\n\n";
			keys("digital", controls.key);
			buttons("gamepad", controls.pad);
		}
	}
	else
	{
		o << "; [digital] and [gamepad]: Cruis'n USA, Cruis'n World, Off Road Challenge, Cruis'n Exotica and California Speed.\n"
		     "; [digital_rush] and [gamepad_rush]: San Francisco Rush, The Rock and Rush 2049.\n";
		keys("digital", rush_bindings ? other_key : controls.key);
		buttons("gamepad", rush_bindings ? other_pad : controls.pad);
		o << "\n";
		keys("digital_rush", rush_bindings ? controls.key : other_key);
		buttons("gamepad_rush", rush_bindings ? controls.pad : other_pad);
	}
	o << "\n[analog]\n; <device> | <axis>[ inverted][ half]   written by the launcher's Bind\n"
	  << "steer_axis = " << format_axis(controls.steer) << "\naccel_axis = " << format_axis(controls.accel)
	  << "\nbrake_axis = " << format_axis(controls.brake) << "\n; San Francisco Rush and The Rock have a clutch\nclutch_axis = " << format_axis(controls.clutch) << "\n; percent around the centre that steers nothing: a bound wheel or stick, and a pad's left stick with nothing bound\nsteer_deadzone = " << controls.steer_deadzone
	  << "\nstick_deadzone = " << controls.stick_deadzone
	  << "\nsteer_range = " << controls.steer_range
	  << "\n; accelerator and brake (pedal or trigger), percent of the travel: nothing up to _deadzone, full from _full,"
	     "\n; between them straight (_linearity 100) or finer at the start (lower)"
	  << "\naccel_deadzone = " << controls.accel_deadzone << "\naccel_full = " << controls.accel_full << "\naccel_linearity = " << controls.accel_linearity
	  << "\nbrake_deadzone = " << controls.brake_deadzone << "\nbrake_full = " << controls.brake_full << "\nbrake_linearity = " << controls.brake_linearity
	  << "\nclutch_deadzone = " << controls.clutch_deadzone << "\nclutch_full = " << controls.clutch_full << "\nclutch_linearity = " << controls.clutch_linearity
	  << "\n; steering with a controller's stick (wheels stay 1:1): direct = the stick's position is the wheel's,"
	     "\n; relative = the stick turns the wheel, which stays put when let go (or returns at stick_return percent)"
	     "\n; stick_linearity: 100 straight, lower finer near the centre; stick_smoothing: direct - milliseconds from the"
	     "\n; centre to full lock at a full push (back to the centre twice as fast), 0 = at once"
	  << "\nstick_mode = " << (controls.stick_mode ? "relative" : "direct") << "\nstick_sensitivity = " << controls.stick_sensitivity
	  << "\nstick_linearity = " << controls.stick_linearity << "\nstick_smoothing = " << controls.stick_smoothing << "\nstick_return = " << controls.stick_return << "\n\n";

	o << "[keyboard_analog]\n; MAME analog-input semantics for keyboard steering and pedals\n";
	struct { const char *p; const AnalogKeys *k; } ak[] = {{"steer", &controls.steer_keys}, {"accel", &controls.accel_keys}, {"brake", &controls.brake_keys}};
	for (auto &e : ak)
		o << e.p << "_sensitivity = " << e.k->sensitivity << "\n" << e.p << "_key_delta = " << e.k->key_delta
		  << "\n" << e.p << "_center_delta = " << e.k->center_delta << "\n";

	o << "\n[network]\n; linked play: 0 off, 1 host a room (this game is cabinet 1, the master), 2 join the room at address:port"
	  << "\nmode = " << (network.entered ? network.saved_mode : network.mode) << "\naddress = " << (network.entered ? network.saved_address : network.address) << "\nport = " << (network.entered ? network.saved_port : network.port)
	  << "\n; cabinet: (join) this game's number if the host does not answer when the game starts (the host gives the numbers)"
	  << "\ncabinet = " << network.cabinet
	  << "\n; wait for the other cabinets' packets: the same picture on all of them (a local network only; not Off Road Challenge)"
	  << "\nframesync = " << b(network.framesync)
	  << "\n; the other players' cars drive on evenly when the connection brings their packets unevenly (Cruis'n USA, Cruis'n World, Cruis'n Exotica;"
	  << "\n; false: every car exactly where its last packet had it, as on the cabinets' cable)"
	  << "\nsmooth = " << b(network.smooth)
	  << "\n; linked play says over the game's picture what the connection does: waiting for players, a player joined or left,"
	  << "\n; a weak or interrupted connection. notices: in online play; notices_lan: in the local network; show_ping: the ping"
	  << "\n; all the time as well"
	  << "\n; auto_start: a game started from an online room goes to its selection by itself - behind the loading picture the"
	  << "\n; coins and START are pressed for every player at the same moment (false: everyone puts in coins and presses START)"
	  << "\nauto_start = " << b(network.auto_start)
	  << "\n; fair_pick: in an online room every player chooses a track, and the host's game draws whose choice counts once all"
	  << "\n; have chosen or the time is nearly up. false: the first player to press the gas chooses for all, as on the cabinets."
	  << "\nfair_pick = " << b(network.fair_pick)
	  << "\nnotices = " << b(network.notices)
	  << "\nnotices_lan = " << b(network.notices_lan)
	  << "\nshow_ping = " << b(network.show_ping)
	  << "\n; host: ask the router to open the port (UPnP); the room's name in the lists; lobby: the web address of a room list (docs/NETWORK.md)"
	  << "\nupnp = " << b(network.upnp) << "\nname = " << network.name << "\nlobby = " << network.lobby
	  << "\n; public rooms: rooms_show: the list of rooms that are open anywhere, in the launcher and in a game's menu; rooms_notice: a line"
	  << "\n; over the game's picture when one opens; rooms_server: the ntfy server that carries the list (everybody in a room uses the same)"
	  << "\nrooms_show = " << b(network.rooms_show) << "\nrooms_notice = " << b(network.rooms_notice) << "\nrooms_server = " << network.rooms_server
	  << "\n; the password of a private room of one's own: 4 to 12 letters or digits, asked for when somebody joins it"
	  << "\nroom_password = " << network.room_password
	  << "\n; voice: the voice chat of the rooms, in the launcher and in the game. voice_push_to_talk: speaks while its key is held"
	  << "\n; ([digital] and [gamepad] talk); false: by itself when something is said."
	  << "\n; voice_gate: the noise threshold in dB, -70 (off) to -10; what the microphone hears below it is not sent, with the key held too"
	  << "\n; voice_mic: the microphone's name, empty the system's default one; voice_mic_volume, voice_volume (the others): percent"
	  << "\nvoice = " << b(network.voice) << "\nvoice_push_to_talk = " << b(network.voice_push_to_talk) << "\nvoice_gate = " << network.voice_gate
	  << "\nvoice_mic = " << network.voice_mic << "\nvoice_mic_off = " << b(network.voice_mic_off)
	  << "\nvoice_mic_volume = " << network.voice_mic_volume << "\nvoice_volume = " << network.voice_volume << "\n";
	o << "\n[ffb]\nenabled = " << b(ffb.enabled) << "\ndevice = " << ffb.device << "\nstrength = " << ffb.strength
	  << "\n; the strength per game, percent (strength and device_gain stay at 100: older files had them as further sliders)\nstrength_usa = " << ffb.strength_usa << "\nstrength_world = " << ffb.strength_world << "\nstrength_offroad = " << ffb.strength_offroad << "\nstrength_exotica = " << ffb.strength_exotica << "\nstrength_calspeed = " << ffb.strength_calspeed << "\nstrength_rush = " << ffb.strength_rush << "\nstrength_rock = " << ffb.strength_rock << "\nstrength_rush2049 = " << ffb.strength_2049 << "\nstrength_cartfury = " << ffb.strength_fury
	  << "\ndevice_gain = " << ffb.device_gain << "\ninvert = " << b(ffb.invert) << "\nrumble = " << b(ffb.rumble)
	  << "\nrumble_strength = " << ffb.rumble_strength
	  << "\n; mode: vanilla (the game's own force only) | modern (adds effects from the game's car state, see [ffb_modern])"
	  << "\nmode = " << to_string(ffb.mode) << "\n\n"
	  << "[ffb_modern]\n; strength of each effect in percent of its default, 0 = off\naligning = " << ffb.fx_aligning << "\ncentering = " << ffb.fx_centering << "\nmenu = " << ffb.fx_menu << "\nimpact = " << ffb.fx_impact << "\noffroad = " << ffb.fx_offroad << "\nobject = " << ffb.fx_object << "\nstandstill = " << ffb.fx_standstill
	  << "\n; engine vibration: milliseconds per pulse at idle and at full revs (larger = coarser)\nengine_ms_idle = " << ffb.engine_ms_idle << "\nengine_ms_max = " << ffb.engine_ms_max
	  << "\n; length of the one-off effects: milliseconds until the effect has faded to a tenth\nimpact_ms = " << ffb.ms_impact << "\nkerb_ms = " << ffb.ms_kerb << "\nbump_ms = " << ffb.ms_bump
	  << "\ncollision_ms = " << ffb.ms_collision << "\nobject_ms = " << ffb.ms_object << "\nlanding_ms = " << ffb.ms_landing
	  << "\nkerb = " << ffb.fx_kerb << "\nbump = " << ffb.fx_bump << "\ncollision = " << ffb.fx_collision << "\nspin = " << ffb.fx_spin
	  << "\nlanding = " << ffb.fx_landing << "\nengine = " << ffb.fx_engine << "\nskid = " << ffb.fx_skid << "\nair = " << ffb.fx_air
	  << "\nundersteer = " << ffb.fx_understeer << "\nboost = " << ffb.fx_boost << "\nrev = " << ffb.fx_rev << "\n\n";

	o << "[outputs]\n; mode: off | windows (MAMEOutput window, MameHooker) | network (TCP, Hook Of The Reaper)\nmode = "
	  << to_string(outputs.mode) << "\nport = " << outputs.port << "\ngame_name = " << outputs.game_name << "\n\n";

	char dsw_hex[16];
	std::snprintf(dsw_hex, sizeof(dsw_hex), "0x%04X", dsw);
	char usa_hex[16], world_hex[16], offroad_hex[16], exotica_hex[16], calspeed_hex[16], rush_hex[16], rock_hex[16], rush2049_hex[16], rush2049se_hex[16], fury_hex[16];
	std::snprintf(fury_hex, sizeof(fury_hex), "0x%04X", dsw_fury);
	std::snprintf(rush2049se_hex, sizeof(rush2049se_hex), "0x%04X", dsw_2049se);
	std::snprintf(rush_hex, sizeof(rush_hex), "0x%04X", dsw_rush);
	std::snprintf(rock_hex, sizeof(rock_hex), "0x%04X", dsw_rock);
	std::snprintf(rush2049_hex, sizeof(rush2049_hex), "0x%04X", dsw_2049);
	std::snprintf(exotica_hex, sizeof(exotica_hex), "0x%04X", dsw_exotica);
	std::snprintf(calspeed_hex, sizeof(calspeed_hex), "0x%04X", dsw_calspeed);
	std::snprintf(offroad_hex, sizeof(offroad_hex), "0x%04X", dsw_offroad);
	std::snprintf(usa_hex, sizeof(usa_hex), "0x%04X", dsw_usa);
	std::snprintf(world_hex, sizeof(world_hex), "0x%04X", dsw_world);
	o << "[dip]\nswitches = " << dsw_hex << "\nswitches_usa = " << usa_hex << "\nswitches_world = " << world_hex << "\nswitches_offroad = " << offroad_hex
	  << "\n; Cruis'n Exotica: MAME's crusnexo DS1 (bits 0-4 country, 5-6 coin mode, 7 test, 8 dedicated, 9 motion, 10 stand up,\n; 11 force feedback / shifter polarity, 12 ROMs, 13 link, 14-15 link id; a bit set = switch off; default 0xFBFF: sit down)\nswitches_exotica = " << exotica_hex << "\n"
	  << "; California Speed: MAME's calspeed DIPS (bit 4 Obsidian manufacturing test, 6 boot ROM test; a bit set = switch off;\n; default 0xFFFF)\nswitches_calspeed = " << calspeed_hex << "\n"
	  << "; San Francisco Rush, The Rock: MAME's sfrush and sfrushrk DIPS (a bit set = switch off; default 0xFFFF)\nswitches_rush = " << rush_hex
	  << "\nswitches_rock = " << rock_hex << "\n"
	  << "; San Francisco Rush 2049 (default 0xFCFF), its Special Edition (default 0xBFFF)\nswitches_rush2049 = " << rush2049_hex
	  << "\nswitches_rush2049se = " << rush2049se_hex
	  << "\n; CART Fury (default 0xFFFE)\nswitches_cartfury = " << fury_hex << "\n";
	o << "\n[adjustments_usa]\n";
	for (const auto &[index, value] : adjustments_usa) o << "adj_" << index << " = " << value << "\n";
	o << "\n[adjustments_world]\nschema = 2\n";
	for (const auto &[index, value] : adjustments_world) o << "adj_" << index << " = " << value << "\n";
	o << "\n[adjustments_offroad]\n";
	for (const auto &[index, value] : adjustments_offroad) o << "adj_" << index << " = " << value << "\n";
	o << "\n[adjustments_exotica]\n";
	for (const auto &[index, value] : adjustments_exotica) o << "adj_" << index << " = " << value << "\n";
	o << "\n[adjustments_calspeed]\n; California Speed's game and coin options, the number of the choice (0: the first one the menu lists)\n";
	for (const auto &[key, value] : adjustments_calspeed) o << key << " = " << value << "\n";
	o << "\n[adjustments_rush]\n; San Francisco Rush's game and coin options, likewise\n";
	for (const auto &[key, value] : adjustments_rush) o << key << " = " << value << "\n";
	o << "\n[adjustments_rock]\n; San Francisco Rush The Rock's\n";
	for (const auto &[key, value] : adjustments_rock) o << key << " = " << value << "\n";
	o << "\n[adjustments_rush2049]\n; San Francisco Rush 2049's game, track, lap and coin options, likewise\n";
	for (const auto &[key, value] : adjustments_2049) o << key << " = " << value << "\n";
	o << "\n[adjustments_cartfury]\n; CART Fury's\n";
	for (const auto &[key, value] : adjustments_fury) o << key << " = " << value << "\n";

	return o.str();
}

bool Settings::write_file(const std::string &path, const std::string &text)
{
	// atomic replace: write a temp file, keep a .bak of the previous one
	std::string tmp = path + ".tmp", bak = path + ".bak";
	{
		std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
		if (!f) return false;
		f << text;
		if (!f) return false;
	}
	std::remove(bak.c_str());
	std::rename(path.c_str(), bak.c_str());
	return std::rename(tmp.c_str(), path.c_str()) == 0;
}

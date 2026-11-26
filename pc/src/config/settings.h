// All user settings: one ini file (cruisn.ini) next to the executable, edited by the launcher.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

enum class Renderer { Cpu, OpenGL, Vulkan };
enum class WindowMode { Window, Borderless, Fullscreen };
enum class AspectMode { Native43, Wide169, Wide219, Stretch };
enum class HudPlacement { Centre, Edges, Quarter25, Half50, Quarter75 };
enum class ShadowMode { Original, Modern, Off };
enum class FfbMode { Vanilla, Modern };
enum class OutputMode { Off, Windows, Network };
// MAME's "Shifter Type": buttons keep the last gear (sticky) or toggle it, two buttons step up/down
// (sequential), or the gear is only engaged while its button is held (H-pattern, neutral otherwise)
enum class ShifterMode { Sticky, Toggling, Sequential, HPattern };

struct VideoSettings
{
	Renderer renderer = Renderer::OpenGL;
	WindowMode window_mode = WindowMode::Window;
	int window_w = 1280, window_h = 960;     // client size in window / borderless mode
	int monitor = 0;                          // which monitor: position in the launcher's list (platform/monitors.h)
	std::string monitor_device;               // ...and its device name (\\.\DISPLAYn), which wins when that monitor is attached
	int internal_scale = 1;                   // 1..8 x the arcade's 512x400
	AspectMode aspect = AspectMode::Native43;
	bool integer_scale = false;
	bool vsync = true;
	bool display_sync = true;                 // one game frame per display refresh (game speed follows the display, within 6 %); implies vsync
	bool texture_filter = false;              // bilinear texture filtering on the GPU
	bool export_textures = false;
	bool export_variants = true;              // a picture per texel region and palette (false: one per region, coloured with the first palette seen)             // write every drawn texture to textures/<usa|world>/dump
	bool texture_mipmaps = true;              // a pack's smaller levels and the anisotropic filter for what is far away (off: the full level alone; flickers in motion)
	int texture_pack_mb = 2048;               // GPU memory for the replacement textures; a larger pack is loaded at half its scale
	bool replace_textures = true;             // draw textures from textures/<usa|world>/replace when a matching file exists
	int aa = 0;                               // 0 off, 1..3 FXAA light/normal/strong
	bool smooth_output = true;                // linear scaling of the final image
	bool clean_sky = true;                    // Cruis'n World: single wrong texels of the sky pictures are replaced (MidVUnit::sky_cleanup)
	bool hide_mouse = true;                   // no mouse pointer over the game (it is shown while the options menu is open)
	bool frame_ahead_limit = true;            // the graphics driver may be one frame behind the game, not several (less input lag, steadier pictures)

	// reserved for the widescreen / rendering stage (stored now, applied when implemented)
	bool clean_cutouts = true;                // cars: texels of neighbouring parts at the edge of a cut-out part are not drawn (MidVUnit::cutout_clip)
	bool car_depth = false;                   // the parts of a car hide each other by depth, not by the game's drawing order (MidVUnit::car_depth)
	bool no_lod = false;                      // the full model at any distance (World: far road, scenery and cars; USA: far cars), see rom_patches.cpp
	bool widescreen_hack = true;              // with a 16:9 / 21:9 aspect: show more of the world at the sides instead of stretching
	HudPlacement hud = HudPlacement::Edges;
	int draw_distance = 100;                  // percent of the original
	ShadowMode shadows = ShadowMode::Modern;
	int shadow_strength = 55;                 // percent darkness of modern shadows
	int shadow_softness = 30;                 // penumbra radius in tenths of an arcade pixel
};

struct AudioSettings
{
	bool enabled = true;
	int volume = 100;       // percent
	int latency_ms = 60;    // target buffered audio
};

// <device> | <axis>[ inverted][ half]; empty device = unbound (fall back to every device's default)
struct AxisBinding
{
	std::string device, axis;
	bool inverted = false, half = false;
	bool bound() const { return !device.empty() && !axis.empty(); }
};

// MAME analog-input semantics for the keyboard increments (see MAME's analog_field)
struct AnalogKeys
{
	int sensitivity = 25;      // percent
	int key_delta = 20;        // port units added per frame while a key is held
	int center_delta = 20;     // port units returned per frame when released
};

struct ControlSettings
{
	std::map<std::string, std::string> key;    // action id -> MAME key name
	std::map<std::string, std::string> pad;    // action id -> "<device> | <n>" / "<device> | pov <dir>"
	AxisBinding steer, accel, brake;
	AnalogKeys steer_keys{25, 20, 20}, accel_keys{25, 20, 20}, brake_keys{25, 20, 20};
	int steer_deadzone = 3;    // percent
	int steer_range = 100;     // percent of the axis travel that maps to full lock
	int pedal_deadzone = 2;
	ShifterMode shifter = ShifterMode::Sticky;
	bool background_input = false;
	bool allow_duplicate_devices = false;
	std::string ignore_devices = "vJoy";
};

struct FfbSettings
{
	bool enabled = true;
	std::string device;        // empty = the device steering is bound to, else the first wheel with a motor
	int strength = 100;        // percent of the game's force (0..200)
	int device_gain = 100;     // percent, DirectInput device gain
	bool invert = false;
	bool rumble = true;        // XInput pads
	int rumble_strength = 100;
	FfbMode mode = FfbMode::Modern;   // vanilla: only the force the game computes; modern: plus effects from the game's car state
	// modern effect strengths, percent of their default (0 = off)
	int fx_offroad = 30, fx_kerb = 30, fx_bump = 30, fx_collision = 50, fx_spin = 70;
	int fx_landing = 60, fx_engine = 30, fx_skid = 10, fx_air = 70, fx_understeer = 70;
	int fx_aligning = 100, fx_centering = 80, fx_menu = 80, fx_impact = 45;
	int fx_object = 30, fx_standstill = 70;
	int engine_ms_idle = 130, engine_ms_max = 60;   // period of the engine vibration at idle / at full revs (ms)
	// how long the one-off effects last: milliseconds until the effect has faded to a tenth (FfbModernConfig: the defaults)
	int ms_impact = 290, ms_kerb = 255, ms_bump = 190, ms_collision = 190, ms_object = 190, ms_landing = 330;
	void reset_effects()
	{
		const FfbSettings d;
		fx_offroad = d.fx_offroad; fx_kerb = d.fx_kerb; fx_bump = d.fx_bump; fx_collision = d.fx_collision; fx_spin = d.fx_spin;
		fx_landing = d.fx_landing; fx_engine = d.fx_engine; fx_skid = d.fx_skid; fx_air = d.fx_air; fx_understeer = d.fx_understeer;
		fx_aligning = d.fx_aligning; fx_centering = d.fx_centering; fx_menu = d.fx_menu; fx_impact = d.fx_impact;
		fx_object = d.fx_object; fx_standstill = d.fx_standstill; engine_ms_idle = d.engine_ms_idle; engine_ms_max = d.engine_ms_max;
		ms_impact = d.ms_impact; ms_kerb = d.ms_kerb; ms_bump = d.ms_bump; ms_collision = d.ms_collision; ms_object = d.ms_object; ms_landing = d.ms_landing;
	}
};

struct OutputSettings
{
	OutputMode mode = OutputMode::Off;
	int port = 8000;           // network output port
	std::string game_name = "crusnusa";
};

struct Settings
{
	// paths / game
	std::string rom;           // path of crusnusa.zip; empty until the user has pointed to it (asked for at the first start)
	std::string version = "4.5";
	std::string rom_usa, rom_world, rom_offroad;
	std::string version_usa = "4.5", version_world = "world-2.4", version_offroad = "offroad-1.63";
	std::string nvram = "cruisn_usa.nv";
	bool show_launcher = true;
	bool fast_boot = true;
	bool smooth_frames = false; // experimental, command line only (--smooth 1): frame governor off, breaks the game's timing
	int rubberband = 100;      // opponents' catch-up boost in percent of the original (0 = none)
	int rubberband_usa = 100, rubberband_world = 100;
	bool steady_cadence = true; // no third vblank per picture: the native schedule (USA 4.4 / 4.5) or the CPU gets what a frame still needs before its vblank
	int world_draw_ns = 0;     // Cruis'n World: the board's drawing time per pixel in ns (MidVUnit::blit_account); 0 = none, as in MAME
	int dsp_thread = 0;        // sound DSP on its own thread: -1 auto (4+ hardware threads), 0 off (default, see PERFORMANCE.md), 1 on

	VideoSettings video;
	AudioSettings audio;
	ControlSettings controls;
	FfbSettings ffb;
	OutputSettings outputs;
	uint16_t dsw = 0xf9bf;     // cabinet DIP switches (see the DIP page): link master, motion off
	uint16_t dsw_usa = 0xf9bf, dsw_world = 0xf9ec, dsw_offroad = 0xfffd;
	std::map<int, int> adjustments_usa, adjustments_world, adjustments_offroad;

	Settings();
	void reset_controls_to_defaults();

	bool load(const std::string &path);
	bool save(const std::string &path) const;
};

// names used in the ini and the UI
const char *to_string(Renderer r);
const char *to_string(WindowMode m);
const char *to_string(AspectMode a);
const char *to_string(HudPlacement h);
const char *to_string(ShadowMode s);
const char *to_string(FfbMode m);
// extra 3D view per side (arcade pixels) for the chosen aspect ratio; 0 for 4:3 / stretch or with the hack off
int wide_margin_for(const VideoSettings &v);
const char *to_string(OutputMode o);
const char *to_string(ShifterMode m);

// relative paths are taken relative to the executable (so the launcher and the game always agree)
std::string exe_relative(const std::string &path);

// World revisions have different CMOS checksums/layouts; keep their calibration separate.
std::string default_nvram_for_version(const std::string &version);
// the game a version string names ("4.5", "world-2.4", "offroad-1.63")
enum { kGameUsa = 0, kGameWorld = 1, kGameOffroad = 2 };
inline int game_of_version(const std::string &version)
{
	return version.rfind("world-", 0) == 0 ? kGameWorld : version.rfind("offroad-", 0) == 0 ? kGameOffroad : kGameUsa;
}

// list of actions (from actions.def)
struct ActionInfo { const char *id, *label, *def_key, *def_pad, *group; };
const std::vector<ActionInfo> &action_table();

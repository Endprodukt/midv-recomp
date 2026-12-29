// All user settings: one ini file (midvunit.ini; cruisn.ini until 13 December 2026) next to the executable, edited by the launcher.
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
	bool display_sync = false;                // one game frame per display refresh (game speed follows the display, within 6 %); implies vsync. Off by default and in both presets (the user, 13 Dec 2026: the game then does not run at its own speed)
	bool texture_filter = false;              // bilinear texture filtering on the GPU
	bool export_textures = false;
	bool export_variants = false;             // a picture per texel region and palette (false: one per region, coloured with the first palette seen)             // write every drawn texture to textures/<usa|world>/dump
	bool texture_mipmaps = true;              // a pack's smaller levels and the anisotropic filter for what is far away (off: the full level alone; flickers in motion)
	int texture_pack_mb = 2048;               // GPU memory for the replacement textures; a larger pack is loaded at half its scale
	bool replace_textures = true;             // draw textures from textures/<usa|world>/replace when a matching file exists (the game started:
	                                          // its own switch below, chosen when it starts)
	bool replace_textures_usa = true, replace_textures_world = true, replace_textures_offroad = true, replace_textures_exotica = true;   // per game (14 Dec 2026)
	bool replace_textures_calspeed = true, replace_textures_rush = true, replace_textures_rock = true, replace_textures_2049 = true, replace_textures_fury = true;
	int supersampling = 1;                    // (off by default and in no preset since 25 December 2026) 1 off, 2: with an internal resolution above 1x the picture is rendered at up to twice the window's resolution and averaged down
	bool perspective = true;                  // textures laid over the polygons with the game's own depth (MidVUnit::perspective)
	bool distance_fade = true;                // objects fade in over the last part of the draw distance (MidVUnit::distance_fade)
	int look = 0;                             // the finished picture: 0 as rendered, 2 picture tube (scanlines, mask). (1 was "modern", a glow: taken out)
	int look_strength = 50;                   // percent
	bool smooth_output = true;                // linear scaling of the final image
	bool clean_sky = true;                    // Cruis'n World: single wrong texels of the sky pictures are replaced (MidVUnit::sky_cleanup)
	bool no_dither = true;                    // California Speed (GPU renderer): smooth colours, without the Voodoo's dither (VoodooGpu::set_smooth)
	bool hide_mouse = true;                   // no mouse pointer over the game (it is shown while the options menu is open)
	bool frame_ahead_limit = true;            // the graphics driver may be one frame behind the game, not several (less input lag, steadier pictures)
	// The switch for the pictures in between as a whole. false (as on 11 December 2026, morning: picture faults that
	// were not all found): the ini's value is not taken, "Modern" leaves it off and the launcher's box is grey; a game
	// program's "--interpolate 1" still turns them on. Back to true the same evening, after the try at the game's own
	// full frame rate (native_rate) had shown to change the handling - the user: "dann versuche es wie konami viper",
	// which is what the tween of vunit_interp.cpp is.
	// 11 December 2026, late: the user - "alle optionen im bezug auf 60hz erstmal raus. auch nicht nur ausgrauen sondern
	// komplett raus". Both ways to more pictures (these and native_rate below) are out of the launcher, the ini and the
	// presets; the code stays, and a game program's "--interpolate 1" / "--native-rate 1" still work for development.
	static constexpr bool kInterpolateAvailable = false;
	bool interpolate = false;                 // pictures in between the game's own, drawn from its polygons (MidVUnit::interpolate, vunit_interp.cpp)
	bool subpixel = true;                     // polygon corners where the game computed them, not on the arcade's pixel grid (MidVUnit::subpixel)
	bool scene_depth = true;                  // cars are hidden by the ground and the scenery in front of them (MidVUnit::scene_depth)
	bool smooth_camera = true;                // USA, World: the camera behind the car turns by the exact angle, not in steps of 0.35 degrees (MidVUnit::camera_hook)

	// reserved for the widescreen / rendering stage (stored now, applied when implemented)
	bool clean_cutouts = true;                // cars: texels of neighbouring parts at the edge of a cut-out part are not drawn (MidVUnit::cutout_clip)
	bool car_depth = false;                   // the parts of a car hide each other by depth, not by the game's drawing order (MidVUnit::car_depth)
	bool no_lod = false;                      // the full model at any distance (World: far road, scenery and cars; USA: far cars; Off Road: far objects), see rom_patches.cpp; Exotica: far objects and cars, MidZeus2::apply_no_lod
	bool widescreen_hack = true;              // with a 16:9 / 21:9 aspect: show more of the world at the sides instead of stretching
	HudPlacement hud = HudPlacement::Edges;
	int draw_distance = 100;                  // percent of the original
	ShadowMode shadows = ShadowMode::Modern;
	int shadow_strength = 55;                 // percent darkness of modern shadows
	int shadow_softness = 30;                 // penumbra radius in tenths of an arcade pixel
	// A frame around the picture where the window is wider than it (video/bezel.h): a PNG of the folder "bezels" beside the
	// programs, one per game, by file name; empty = none. Not part of the presets: a picture the player chose.
	std::string bezel_usa, bezel_world, bezel_offroad, bezel_exotica, bezel_calspeed, bezel_rush, bezel_rock, bezel_2049, bezel_fury;
};

struct AudioSettings
{
	bool enabled = true;
	int volume = 100;       // percent
	int latency_ms = 60;    // target buffered audio
	// The San Francisco Rush games, whose cabinets have a front and a rear pair of speakers and one in the seat
	// (audio/surround.h; the user, 25 December 2026: 4.1 as an option, and a stereo mixer to place the channels). The five
	// in the order of surround::Role; as they start, stereo is what the boards' own mix was.
	static constexpr int kSpeakers = 5;
	static constexpr const char *kSpeakerKey[kSpeakers] = {"front_left", "front_right", "rear_left", "rear_right", "woofer"};
	bool surround = false;        // 5.1 where the playback device has it, else stereo
	bool surround_lfe = true;     // surround: the seat's speaker on the subwoofer channel
	// Rush 2049, in Modern (26 December 2026, "musik hört man in 2049 fast gar nicht"; MAME plays it the same way): only the low
	// part of the woofer's channel, which else covers the other four on two speakers, and the music from the disk louder - in
	// a race the game mixes it 6 to 26 dB below everything else
	bool woofer_lowpass = true;
	int music_level = 140;        // percent of the game's own (Seattle::set_music_level); 200 until 28 December 2026: too loud
	int mix_level[kSpeakers] = {100, 100, 100, 100, 100};      // percent
	int mix_position[kSpeakers] = {-100, 100, -100, 100, 0};   // stereo: -100 left .. 100 right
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
	AxisBinding clutch;        // (San Francisco Rush, The Rock)
	AnalogKeys steer_keys{25, 20, 20}, accel_keys{25, 20, 20}, brake_keys{25, 20, 20};
	int steer_deadzone = 3;    // percent: a bound wheel or stick
	// percent: an Xbox pad's left stick with nothing bound. It was a fixed 12 % the launcher's slider did not reach
	// (GitHub issue 16); a file without the line keeps the 12 %, unless its slider had been moved with nothing bound.
	int stick_deadzone = 12;
	int steer_range = 100;     // percent of the axis travel that maps to full lock
	// accelerator and brake from a pedal or a trigger (0..1): nothing up to the deadzone, full from 'full', and between
	// them straight (linearity 100) or finer at the start (lower; exponent 1 + (100 - x) / 50)
	int accel_deadzone = 2, accel_full = 100, accel_linearity = 100;
	int brake_deadzone = 2, brake_full = 100, brake_linearity = 100;
	int clutch_deadzone = 2, clutch_full = 100, clutch_linearity = 100;
	// Steering with a controller's stick (not a wheel; the user, 12 December 2026: a stick steered like a self-centring
	// wheel). Direct: the stick's position is the wheel's. Relative: the stick turns the wheel, which stays where it is
	// when the stick is let go, or returns at stick_return.
	// The defaults are the "Gamepad" preset (the user, 22 December 2026: "ein besseres analog stick preset für
	// controller user"): the push answers finer near the centre and the wheel follows the stick at a limited speed, back
	// to the centre twice as fast, so a thumb's jerk is not the wheel's. Before that: linearity 100, smoothing 0 (the
	// launcher's "Linear" button). A wheel is never touched by any of them.
	int stick_mode = 0;           // 0 direct, 1 relative
	int stick_sensitivity = 100;  // percent: direct - the lock at a given push; relative - the turning speed
	int stick_linearity = kStickLinearity;   // percent: 100 straight, lower = finer near the centre (exponent 1 + (100 - x) / 50)
	int stick_smoothing = kStickSmoothing;   // direct: milliseconds the wheel takes from the centre to full lock at a full push, 0 at once
	int stick_return = 0;         // percent: relative - how fast the wheel returns to the centre with the stick let go
	static constexpr int kStickLinearity = 60, kStickSmoothing = 70;
	ShifterMode shifter = ShifterMode::Sticky;
	// The selection screens (track, car, transmission) are chosen with the wheel. With this on, a steering key, a button
	// bound to steering or a d-pad's left / right goes one entry a press there and the choice stays (input/wheel_steps.h);
	// off: the keys turn the wheel as in a race. The analog wheel and stick are the same either way.
	bool menu_steps = true;
	bool background_input = false;
	bool allow_duplicate_devices = false;
	std::string ignore_devices = "vJoy";
	// Switch, PlayStation and other HID pads read through SDL3 (input/sdl_pads.h), as Xbox pads with rumble; off: as before
	// (DirectInput). Xbox pads and wheels are never read through it.
	bool sdl_gamepads = true;
	// A pad Windows reads as a plain joystick and SDL's list of pads knows (about 300 in SDL3.dll, more with a
	// gamecontrollerdb.txt beside the program) is laid out as an Xbox pad: it steers and its buttons are right without
	// binding anything. Off: such a pad under its own name with its own axis and button numbers, as before.
	bool known_pads = true;
};

struct FfbSettings
{
	bool enabled = true;
	std::string device;        // empty = the device steering is bound to, else the first wheel with a motor
	int strength = 100;        // (always 100 since 27 November 2026: the strength is set per game)
	// the strength of everything sent to the wheel, per game (percent): the three games' forces differ in strength
	int strength_usa = 100, strength_world = 100, strength_offroad = 100, strength_exotica = 100, strength_calspeed = 100;
	int strength_rush = 100, strength_rock = 100, strength_2049 = 100, strength_fury = 100;
	int game = 0;              // (not saved: the game that runs, kGameUsa / kGameWorld / kGameOffroad / kGameExotica / kGameCalspeed / kGameRush / kGameRock / kGame2049 / kGameFury)
	int game_strength() const { return strength * (game == 9 ? strength_fury : game == 8 ? strength_2049 : game == 7 ? strength_rock : game == 6 ? strength_rush : game == 5 ? strength_calspeed : game == 4 ? strength_exotica : game == 2 ? strength_offroad : game == 1 ? strength_world : strength_usa) / 100; }
	int device_gain = 100;     // percent, DirectInput device gain (always 100: no setting of its own any more)
	bool invert = false;   // ticked: the other way round. Unticked is the direction that is right for a wheel (the game's force, negated)
	bool rumble = true;        // XInput pads
	int rumble_strength = 100;
	FfbMode mode = FfbMode::Modern;   // vanilla: only the force the game computes; modern: plus effects from the game's car state
	// modern effect strengths, percent of their default (0 = off)
	int fx_offroad = 30, fx_kerb = 30, fx_bump = 30, fx_collision = 50, fx_spin = 70;
	int fx_landing = 60, fx_engine = 30, fx_skid = 10, fx_air = 70, fx_understeer = 70;
	int fx_aligning = 100, fx_centering = 80, fx_menu = 80, fx_impact = 45;
	int fx_object = 30, fx_standstill = 70;
	int fx_boost = 70;         // the shake while the car speeds up after a double press of the accelerator (17 Dec 2026)
	int fx_rev = 100;          // the engine revved standing or slow, as on the start line: shake and jerk (17 Dec 2026)
	int engine_ms_idle = 130, engine_ms_max = 60;   // period of the engine vibration at idle / at full revs (ms)
	// how long the one-off effects last: milliseconds until the effect has faded to a tenth (FfbModernConfig: the defaults)
	int ms_impact = 290, ms_kerb = 255, ms_bump = 190, ms_collision = 190, ms_object = 190, ms_landing = 330;
	void reset_effects()
	{
		const FfbSettings d;
		fx_offroad = d.fx_offroad; fx_kerb = d.fx_kerb; fx_bump = d.fx_bump; fx_collision = d.fx_collision; fx_spin = d.fx_spin;
		fx_landing = d.fx_landing; fx_engine = d.fx_engine; fx_skid = d.fx_skid; fx_air = d.fx_air; fx_understeer = d.fx_understeer;
		fx_aligning = d.fx_aligning; fx_centering = d.fx_centering; fx_menu = d.fx_menu; fx_impact = d.fx_impact;
		fx_object = d.fx_object; fx_standstill = d.fx_standstill; fx_boost = d.fx_boost; fx_rev = d.fx_rev; engine_ms_idle = d.engine_ms_idle; engine_ms_max = d.engine_ms_max;
		ms_impact = d.ms_impact; ms_kerb = d.ms_kerb; ms_bump = d.ms_bump; ms_collision = d.ms_collision; ms_object = d.ms_object; ms_landing = d.ms_landing;
	}
};

struct OutputSettings
{
	OutputMode mode = OutputMode::Off;
	int port = 8000;           // network output port
	std::string game_name = "crusnusa";
	bool operator==(const OutputSettings &) const = default;
};

struct Settings
{
	// paths / game
	std::string rom;           // path of crusnusa.zip; empty until the user has pointed to it (asked for at the first start)
	std::string version = "4.5";
	// One folder holds the ROM sets of all games (crusnusa.zip, crusnwld.zip, offroadc.zip, crusnexo.zip): "roms" beside the
	// programs
	// unless another one is chosen. rom_usa / rom_world / rom_offroad are the zips in it (resolve_roms); a configuration
	// from before the folder existed, which named each zip, is read as the folder of the first one it names.
	std::string rom_folder = "roms";
	std::string rom_usa = "roms/crusnusa.zip", rom_world = "roms/crusnwld.zip", rom_offroad = "roms/offroadc.zip";
	std::string rom_exotica = "roms/crusnexo.zip";   // (Cruis'n Exotica, the Zeus 2 board: src/main_zeus2_win.cpp)
	// (California Speed, the Seattle board: src/main_seattle_win.cpp; its hard disk, MAME's CHD, in the folder calspeed
	// beside the zip, as MAME looks for it)
	std::string rom_calspeed = "roms/calspeed.zip";
	// (San Francisco Rush and San Francisco Rush The Rock, the Flagstaff board: the same program as California Speed's;
	// their hard disks in the folders sfrush and sfrushrk beside the zips)
	std::string rom_rush = "roms/sfrush.zip", rom_rock = "roms/sfrushrk.zip";
	// (San Francisco Rush 2049, the Vegas board: the same program again; its hard disk in the folder sf2049 beside the zip.
	// The Special Edition, version_2049 "sf2049se-1.00", is a set of its own: sf2049se.zip, the disk in the folder sf2049se)
	std::string rom_2049 = "roms/sf2049.zip";
	std::string rom_fury = "roms/cartfury.zip";   // (CART Fury, the Vegas board: its hard disk in the folder cartfury beside the zip)
	void resolve_roms(bool pick_2049 = true);   // (pick_2049: Rush 2049's version where none was chosen, see version_2049_chosen)
	static const char *rom_zip_name(int game);   // kGameUsa / kGameWorld / kGameOffroad / kGameExotica ... -> the MAME set's file name
	const char *zip_name(int game) const;        // (the same for the chosen versions: Rush 2049's Special Edition has its own)
	const char *set_2049() const;                // (Rush 2049's MAME set by the chosen version: "sf2049" or "sf2049se")
	std::string &game_rom(int game);             // (a game's rom_... and version_...)
	std::string &game_version(int game);
	std::string version_usa = "4.5", version_world = "world-2.4", version_offroad = "offroad-1.63", version_exotica = "exotica-2.4", version_calspeed = "calspeed-2.1a";
	std::string version_rush = "sfrush-1.06", version_rock = "sfrushrk-1.2", version_2049 = "sf2049se-1.00", version_fury = "cartfury-1.00";
	// (Rush 2049 starts as its Special Edition - the user, 25 December 2026: "Standard sollte SE waehlen" - until a
	// version is chosen in the launcher; without the Special Edition's set in the ROM folder and with sf2049.zip there,
	// 1.04. A settings file from before, which names its version without this mark, keeps that version: chosen.)
	bool version_2049_chosen = false;
	std::string nvram = "cruisn_usa.nv";
	bool big_picture = false;     // the launcher opens as Big Picture (the row of games, for a pad), not as the menu
	bool menu_sounds = true;      // Big Picture and its menus and the games' pause menu make sounds
	bool pause_window = false;    // the pause menu as the launcher's pages in a window, not as the game's own menu from the right edge
	// the launcher looks for a new release when it opens (src/update/update.h), and the one it is not to ask about again ("0.8.0")
	bool update_check = true;
	std::string update_skip;
	bool show_launcher = false;   // the game programs start their game; the launcher is MidV Recomp Launcher (or Shift at the start)
	bool fast_boot = true;
	bool smooth_frames = false; // experimental, command line only (--smooth 1): frame governor off, breaks the game's timing
	int rubberband = 100;      // opponents' catch-up boost in percent of the original (0 = none)
	int rubberband_usa = 100, rubberband_world = 100, rubberband_offroad = 100;
	// Cruis'n USA 4.5: a game frame per refresh in a race instead of every second one - the game's own pictures, 57.9 a
	// second, nothing in between (MidVUnit::native_rate; a try of 11 December 2026, so off in both presets until it has
	// been played). Needs the native schedule, which the game program then takes whatever steady_cadence says.
	bool native_rate = false;
	// California Speed: a game picture every frame in the race instead of every second or third (Seattle::full_rate)
	bool calspeed_full_rate = true;
	bool rush_full_rate = true, rock_full_rate = true, rush2049_full_rate = true;   // (San Francisco Rush, The Rock, Rush 2049: as for California Speed)
	bool fury_full_rate = true;   // (CART Fury draws a picture every frame by itself: with this its processor has the time for it everywhere)
	// San Francisco Rush, The Rock: View 3 on the car selection steps through the car's colours, in a game alone - a
	// linked cabinet keeps the colour of its place (Seattle::colour_pick)
	bool rush_colour_pick = true, rock_colour_pick = true;
	// San Francisco Rush, The Rock: a car stays whole where a ray of light lies between it and the camera (the first
	// track's tunnel; the game cuts the car away there for a few pictures, in MAME too: Seattle::rush_solid_first)
	bool rush_solid_first = true, rock_solid_first = true;
	// San Francisco Rush, The Rock: the car selection's blinking lamps on the buttons that set something with the music
	// button held, View 2 and View 3 (Seattle::rush_view_lamps; the user, 28 December 2026)
	bool rush_view_lamps = true, rock_view_lamps = true;
	// San Francisco Rush: the announcer at the start finishes his comment; the game stops him four seconds after
	// "go" (Seattle::rush_full_announcer)
	bool rush_full_announcer = true;
	// San Francisco Rush, The Rock: the level of the announcer in the race, percent of the game's
	// (Seattle::set_rush_announcer_level). Measured between 500 and 4000 Hz against the rest of the race's sound: Rush's
	// comment -11 dB, -2 dB at 300; The Rock's laps and start -7 and -9 dB, -1 and -3 dB at 200
	int rush_announcer_level = 300, rock_announcer_level = 200;
	bool steady_cadence = true; // no third vblank per picture: the native schedule (USA 4.4 / 4.5) or the CPU gets what a frame still needs before its vblank
	int world_draw_ns = 0;     // Cruis'n World: the board's drawing time per pixel in ns (MidVUnit::blit_account); 0 = none, as in MAME
	int dsp_thread = 0;        // sound DSP on its own thread: -1 auto (4+ hardware threads), 0 off (default, see PERFORMANCE.md), 1 on
	int rush_sound_thread = -1;   // the Rush games' sound board on its own thread (Seattle::sound_thread): -1 auto (6+ hardware threads: no gain on 4), 0 off, 1 on

	VideoSettings video;
	AudioSettings audio;
	ControlSettings controls;
	FfbSettings ffb;
	// The link to other cabinets (machine/vunit_comm.h): one game hosts a room, the others join it.
	struct Network
	{
		int mode = 0;                    // 0 off, 1 host a room, 2 join one
		std::string address = "127.0.0.1";   // (join) the host's address or name
		int port = 7770;                 // TCP
		int cabinet = 2;                 // (join) this cabinet's number in the room, 2..4; the host is 1, the master
		int cabinets = 4;                // how many cabinets a room of Cruis'n World or Off Road Challenge is for (Cruis'n USA: always 2). No setting:
		                                 // a room is for as many as the game links; --link-cabinets on a game's command line for testing
		bool framesync = false;          // wait for the others' packets (the same picture everywhere; not for Off Road Challenge, not over the internet)
		bool smooth = true;              // the other cabinets' cars evenly between their packets (machine/link_smooth.h; Cruis'n USA, Cruis'n World, Cruis'n Exotica)
		bool notices = true;             // online play says over the game's picture what the connection does (waiting, joined, weak, interrupted)
		bool notices_lan = false;        // ... and play in the local network as well (off: the user, 23 December 2026)
		bool show_ping = false;          // ... and the ping all the time
		bool fair_pick = true;           // ... every player chooses a track there, one of the choices is drawn (off: the first to press the gas)
		bool auto_start = true;          // an online room's game goes to the selection by itself: coins and START pressed for everyone at once
		bool upnp = true;                // (host) ask the router to open the port (net/room.h)
		std::string name = "Room";       // (host) the room's name in the lists
		bool rooms_show = true;          // public rooms (net/reach.h): the list of rooms that are open now, in the launcher and in a game's menu
		bool rooms_notice = true;        // ... and a line over the game's picture when one opens
		std::string room_password;           // the code for a private room of one's own, as last chosen (net/reach.h's plain_code)
		std::string rooms_server = "https://ntfy.sh";   // the ntfy server that carries the list
		// The voice chat of the rooms (audio/voice_chat.h); off until the player switches it on
		bool voice = false;
		bool voice_push_to_talk = true;  // speaks while the key is held (the action "talk"); off: by itself
		bool voice_mic_off = false;      // the own microphone muted; the others are still heard
		std::string voice_mic;           // the microphone's name as the system shows it, "" its default one
		int voice_mic_volume = 100;      // percent, 0..300
		int voice_volume = 100;          // of the others, percent, 0..200
		int voice_gate = -45;            // the noise threshold, dB, -70 (off) .. -10: quieter is not sent
		std::string lobby;               // the web address of a lobby that lists rooms on the internet ("" = none; tools/lobby)
		// (not saved) the launcher's waiting room has started this game: 1 as the room's host, 2 joining room_address -
		// in place of `mode` and `address` for this start only
		int room_mode = 0;
		std::string room_address;
		int room_port = 0;               // (its port: a public room's is this end of the line to it, net/tunnel.h)
		std::string room_public;         // a public room: its secret (host) or its name (guest), to come back to it; "" another
		int room_players = 0;            // (not saved; host) the players the room had when it was started, the host among them
		// the room's in place of the settings', which stay what is saved
		void enter_room()
		{
			if (!room_mode) return;
			saved_mode = mode; saved_address = address; saved_port = port; entered = true;
			mode = room_mode;
			if (room_mode == 2) address = room_address;
			if (room_port) port = room_port;
		}
		bool entered = false;
		int saved_mode = 0, saved_port = 7770;
		std::string saved_address;
	} network;
	OutputSettings outputs;
	uint16_t dsw = 0xf9bf;     // cabinet DIP switches (see the DIP page): link master, motion off
	uint16_t dsw_usa = 0xf9bf, dsw_world = 0xf9ec, dsw_offroad = 0xfffd;
	// Cruis'n Exotica's DIPS port (MAME's crusnexo, DS1): USA, coin mode 1, dedicated, sit down, link off. The user's
	// choice (14 Dec 2026): the force feedback needs a dedicated sit-down cabinet; MAME's default (0xffff) is stand up.
	uint16_t dsw_exotica = 0xfbff;
	// California Speed's DIPS port (MAME's calspeed): every switch off, MAME's default
	uint16_t dsw_calspeed = 0xffff;
	uint16_t dsw_rush = 0xffff, dsw_rock = 0xffff;   // (San Francisco Rush, The Rock: likewise)
	uint16_t dsw_2049 = 0xfcff;   // (San Francisco Rush 2049's DIPS port)
	uint16_t dsw_2049se = 0xbfff; // (its Special Edition's: the switches lie elsewhere there, MAME's sf2049se - the 640x480 picture)
	uint16_t dsw_fury = 0xfffe;   // (CART Fury's DIPS port: the coin settings from its operator menu)
	std::map<int, int> adjustments_usa, adjustments_world, adjustments_offroad;
	std::map<int, int> adjustments_exotica;   // (the game's adjustment numbers, MidZeus2::adjustment; written at each start)
	// California Speed's GAME OPTIONS and COIN OPTIONS by the names of machine/calspeed_options.h (the choice's number);
	// written into the save at each start
	std::map<std::string, int> adjustments_calspeed;
	std::map<std::string, int> adjustments_rush, adjustments_rock;   // (San Francisco Rush, The Rock: machine/rush_options.h)
	std::map<std::string, int> adjustments_2049;   // (San Francisco Rush 2049: machine/rush2049_options.h)
	std::map<std::string, int> adjustments_fury;   // (CART Fury: machine/cartfury_options.h)

	Settings();
	void reset_controls_to_defaults();
	// The launcher's two presets (and --preset original | modern of a game program). kPresetOriginal: the picture and
	// the pace of the cabinet - every enhancement and every correction off, the software renderer. kPresetModern: all
	// of them on (a graphics renderer). Window, monitor, sound, controls and the picture-tube look are left as they are.
	enum { kPresetOriginal = 0, kPresetModern = 1 };
	void apply_preset(int which);
	bool is_preset(int which) const;      // (does the configuration have everything the preset sets)

	bool load(const std::string &path);
	bool save(const std::string &path) const;
	// A game's own settings ("Save for this game", the pause menu): midvunit.<usa|world|offroad|exotica|calspeed|rush|rock|rush2049|cartfury>.ini beside the
	// common file, with only the sections a game may have of its own (video, audio, controls, force feedback, outputs).
	// load_game lays such a file over what load gave; false: there is none.
	static std::string game_ini_path(const std::string &ini_path, int game);
	bool load_game(const std::string &path);
	bool save_game(const std::string &path) const;
	// (the launcher, whose pages show the chosen game's own settings in place of the common ones: the own sections as
	// text, key and button bindings always with them, and such a text laid over these - the way back to the common ones)
	std::string text() const { return ini_text(true, true); }
	bool load_own_text(const std::string &text) { return load_text(text, true); }
	// SAVE carries only what was changed over to all games (the user, 26 December 2026): the sections as text once before
	// and once after - a game's own ones (text()), or the rest of the common file without the bindings (rest_text()) - and a
	// third text of the same kind that gets each value in which the two differ. changed: how many.
	std::string rest_text() const;
	static std::string carry_changes(const std::string &before, const std::string &now, const std::string &onto, int *changed = nullptr);
	bool load_rest_text(const std::string &text);   // (rest_text() laid over these settings)

	// Two sets of key and button bindings (the user, 25 December 2026: what is bound in one Rush game holds in all
	// three, likewise among the Cruis'n games, Off Road Challenge and California Speed, "ausser man speichert nur fuer
	// dieses Spiel"): the Rush games' (San Francisco Rush, The Rock, Rush 2049: no start button, a clutch, abort) and
	// the others'. controls.key / controls.pad are the set of the family in use (use_bindings_of); the other family's
	// waits in other_key / other_pad. The common file has both: [digital] / [gamepad] the Cruis'n family's,
	// [digital_rush] / [gamepad_rush] the Rush games'. A game's own file has bindings ([digital] / [gamepad], its game's)
	// only when they were saved for that game alone and differed: `[own] bindings = true`, own_bindings here.
	// An own file from before carried a copy of all bindings without that mark, as they were on the day it was saved.
	// It is not a game's own set (the user, 25 December 2026, on Cruis'n USA showing such a copy as its own: "ergibt fuer
	// mich keinen Sinn" - the general settings hold for all games of the family, only what is changed in a game and
	// saved with SAVE FOR THIS GAME is that game's): the copy is not read, and the file stays as it is until it is
	// saved again. Where the common file has no Rush set yet, the first Rush game's own file gives it, since that was
	// the only place to bind a Rush game then ("duerfen vorhandene Setups NICHT ueberschreiben").
	std::map<std::string, std::string> other_key, other_pad;
	bool rush_bindings = false;
	bool own_bindings = false;
	bool rush_set_read = false;       // (the common file had a Rush set)
	void use_bindings_of(int game);
	void rush_has_no_start();                      // (the Rush cabinets have no start button: nothing is bound to it in their set)
	bool same_bindings(const Settings &o) const;   // (the sets in use, "NONE" and nothing the same)

private:
	bool load_file(const std::string &path, bool own_only);
	bool load_text(const std::string &text, bool own_only);
	std::string ini_text(bool own = false, bool with_bindings = false) const;
	static bool write_file(const std::string &path, const std::string &text);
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
// A Seattle, Flagstaff or Denver game's hard disk (MAME's CHD): where MAME looks for it, <folder>/<set>/<set>.chd, or right
// beside the zip, <folder>/<set>.chd, if it is only there
std::string seattle_chd_path(const std::string &zip, const char *set);
inline std::string calspeed_chd_path(const std::string &zip) { return seattle_chd_path(zip, "calspeed"); }

// the game a version string names ("4.5", "world-2.4", "offroad-1.63", "exotica-2.4", "calspeed-2.1a", "sfrush-1.06", "sfrushrk-1.2", "sf2049-1.04",
// "sf2049se-1.00", "cartfury-1.00")
// (3 was War Gods, now a project of its own: the number stays free so that Exotica's stays 4)
enum { kGameUsa = 0, kGameWorld = 1, kGameOffroad = 2, kGameExotica = 4, kGameCalspeed = 5, kGameRush = 6, kGameRock = 7, kGame2049 = 8, kGameFury = 9 };
inline int game_of_version(const std::string &version)
{
	return version.rfind("world-", 0) == 0 ? kGameWorld : version.rfind("offroad-", 0) == 0 ? kGameOffroad :
	       version.rfind("exotica-", 0) == 0 ? kGameExotica : version.rfind("calspeed-", 0) == 0 ? kGameCalspeed :
	       version.rfind("sfrush-", 0) == 0 ? kGameRush : version.rfind("sfrushrk-", 0) == 0 ? kGameRock :
	       version.rfind("sf2049", 0) == 0 ? kGame2049 : version.rfind("cartfury-", 0) == 0 ? kGameFury : kGameUsa;
}
// (San Francisco Rush 2049: Special Edition, MAME's sf2049se)
inline bool is_2049se(const std::string &version) { return version.rfind("sf2049se", 0) == 0; }

// a game's short name (its ini, the rooms, --app and --play, the texture folders) and its title
inline const char *game_key(int game)
{
	return game == kGameFury ? "cartfury" : game == kGame2049 ? "rush2049" : game == kGameRock ? "rock" : game == kGameRush ? "rush" : game == kGameCalspeed ? "calspeed" : game == kGameExotica ? "exotica" :
	       game == kGameOffroad ? "offroad" : game == kGameWorld ? "world" : "usa";
}
inline const char *game_title(int game)
{
	return game == kGameFury ? "CART Fury" : game == kGame2049 ? "San Francisco Rush 2049" : game == kGameRock ? "San Francisco Rush The Rock" : game == kGameRush ? "San Francisco Rush" : game == kGameCalspeed ? "California Speed" :
	       game == kGameExotica ? "Cruis'n Exotica" : game == kGameOffroad ? "Off Road Challenge" : game == kGameWorld ? "Cruis'n World" : "Cruis'n USA";
}
// (the game a short name stands for; -1: none)
inline int game_of_key(const std::string &key)
{
	for (int g : {int(kGameUsa), int(kGameWorld), int(kGameOffroad), int(kGameExotica), int(kGameCalspeed), int(kGameRush), int(kGameRock), int(kGame2049), int(kGameFury)})
		if (key == game_key(g)) return g;
	return -1;
}

// list of actions (from actions.def)
struct ActionInfo { const char *id, *label, *def_key, *def_pad, *group; };
const std::vector<ActionInfo> &action_table();

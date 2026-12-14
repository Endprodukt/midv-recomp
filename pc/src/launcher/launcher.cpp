#include "net/room.h"
#include "net/waitroom.h"
#include "launcher.h"

#include <atomic>
#include <thread>
#include <mutex>
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../machine/cmos.h"
#include "../machine/default_nvram.h"
#include "../machine/default_world_nvram.h"
#include "../machine/default_offroad_nvram.h"
#include "../machine/nvram_manager.h"
#include "../outputs/outputs.h"
#include "../platform/monitors.h"
#include "../video/png_io.h"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "comdlg32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

int g_app_kind = 0;

namespace {

enum Page { P_HOME, P_VIDEO, P_AUDIO, P_CONTROLS, P_GAME, P_DIP, P_OUTPUTS, P_NETWORK, P_ABOUT, P_COUNT };
const char *const kPageNames[P_COUNT] = {"Home", "Video", "Audio", "Controls", "Game settings", "DIP Switches", "Outputs", "Network / Link", "About"};

struct Launcher
{
	Settings &s;
	std::string ini_path;
	InputHub &hub;
	Controls &ctl;

	Page page = P_HOME;
	bool in_game = false;         // the pause menu of the running game: no Home, Game settings, Network; other buttons
	int game_action = 0;          // 1 continue, 2 return to attract, 3 exit game
	// keyboard / pad operation: which of the two columns has the focus, a request to move it (1 the list, 2 the page), the
	// Tab key, and whether something is open that "back" belongs to (a popup, a field being edited)
	bool nav_focused = false, page_focused = false, tab = false, busy = false, back_held = false;
	int focus_req = 1;
	bool dirty = false;
	bool quit = false, play = false;
	bool settings_world = false;
	bool settings_offroad = false;   // (the Game and DIP pages show Off Road Challenge; then settings_world is false)
	Renderer pending_renderer = Renderer::OpenGL;
	std::string status;

	// game settings (the save file's adjustments)
	std::vector<uint32_t> nv;
	bool nv_loaded = false, nv_dirty = false, nv_from_default = false;

	// controls page
	int ctl_tab = 0;
	int selected_device = 0;
	char ignore_buf[256] = {};

	// capture state
	enum class Cap { None, Key, Pad, Axis } cap = Cap::None;
	std::string cap_action;       // action id, or "steer"/"accel"/"brake"
	bool cap_steer_left = true;
	std::vector<std::string> cap_prompt;
	float cap_live = 0;
	double cap_started = 0;

	Launcher(Settings &st, const std::string &p, InputHub &h, Controls &c) : s(st), ini_path(p), hub(h), ctl(c)
	{
		settings_world = s.version.rfind("world-", 0) == 0;
		settings_offroad = game_of_version(s.version) == kGameOffroad;
		pending_renderer = s.video.renderer;
		std::snprintf(ignore_buf, sizeof(ignore_buf), "%s", s.controls.ignore_devices.c_str());
	}
};

void nv_save(struct Launcher &L);
void prepare_selected_nvram(Launcher &L);

void game_selector(Launcher &L)
{
	if (L.in_game) return;
	if (ImGui::RadioButton("Cruis'n USA", !L.settings_world && !L.settings_offroad))
	{
		nv_save(L); L.settings_world = false; L.settings_offroad = false; L.nv_loaded = false; prepare_selected_nvram(L);
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("Cruis'n World", L.settings_world))
	{
		nv_save(L); L.settings_world = true; L.settings_offroad = false; L.nv_loaded = false; prepare_selected_nvram(L);
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("Off Road Challenge", L.settings_offroad))
	{
		nv_save(L); L.settings_world = false; L.settings_offroad = true; L.nv_loaded = false; prepare_selected_nvram(L);
	}
	ImGui::TextDisabled("Applies to all ROM versions of the selected game.");
}

// ---- helpers -------------------------------------------------------------------------------------------

bool edited(Launcher &L, bool changed)
{
	if (changed) L.dirty = true;
	return changed;
}

template <size_t N>
bool combo(Launcher &L, const char *label, int &value, const char *const (&items)[N])
{
	bool ch = false;
	if (ImGui::BeginCombo(label, items[size_t(value)]))
	{
		for (size_t i = 0; i < N; i++)
			if (ImGui::Selectable(items[i], int(i) == value)) { value = int(i); ch = true; }
		ImGui::EndCombo();
	}
	return edited(L, ch);
}

void help(const char *text)
{
	ImGui::SameLine();
	ImGui::TextDisabled("(?)");
	// (wrapped: a text of a sentence or two stands in two or three lines, not in one across the window)
	if (ImGui::IsItemHovered() && ImGui::BeginTooltip())
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
		ImGui::TextUnformatted(text);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
}

double now_sec()
{
	return double(GetTickCount64()) / 1000.0;
}

bool vulkan_available()
{
	HMODULE m = LoadLibraryA("vulkan-1.dll");
	if (!m) return false;
	FreeLibrary(m);
	return true;
}

// ---- pages ------------------------------------------------------------------------------------------------

void page_home(Launcher &L)
{
	ImGui::TextWrapped("MidV Recomp - the original programs of Midway's V-Unit games (Cruis'n USA, Cruis'n World, Off Road Challenge), recompiled from the ROMs. "
	                   "Everything configured here is written to cruisn.ini next to the program.");
	ImGui::Spacing();
	// One folder for the ROM sets of all three games: "roms" beside the programs, or any other one.
	ImGui::SeparatorText("ROMs");
	{
		char folder[512];
		std::snprintf(folder, sizeof(folder), "%s", L.s.rom_folder.c_str());
		ImGui::SetNextItemWidth(-220);
		if (edited(L, ImGui::InputText("ROM folder", folder, sizeof(folder)))) { L.s.rom_folder = folder; L.s.resolve_roms(); }
		ImGui::SameLine();
		if (ImGui::Button("Browse..."))
		{
			std::string pth = exe_relative(L.s.rom_folder);
			if (browse_folder(GetActiveWindow(), pth, "Choose the folder with crusnusa.zip, crusnwld.zip and offroadc.zip")) { L.s.rom_folder = pth; L.s.resolve_roms(); L.dirty = true; }
		}
		help("The folder that holds the games' ROM sets as MAME names them: crusnusa.zip, crusnwld.zip, offroadc.zip (merged, non-merged or split sets). "
		     "\"roms\" is a folder of that name beside the programs; any other folder can be chosen. A game whose set is missing cannot be started.");
		static const char *const game_names[] = {"Cruis'n USA", "Cruis'n World", "Off Road Challenge", "Cruis'n Exotica"};
		for (int game = 0; game < 4; game++)
		{
			const std::string &path = game == 3 ? L.s.rom_exotica : game == 2 ? L.s.rom_offroad : game == 1 ? L.s.rom_world : L.s.rom_usa;
			const bool there = GetFileAttributesA(exe_relative(path).c_str()) != INVALID_FILE_ATTRIBUTES;
			const char *zip = Settings::rom_zip_name(game == 3 ? kGameExotica : game == 2 ? kGameOffroad : game == 1 ? kGameWorld : kGameUsa);
			if (there) ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "%s: %s found", game_names[game], zip);
			else ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s: %s is not in this folder", game_names[game], zip);
		}
	}
	ImGui::SeparatorText("Startup");
	edited(L, ImGui::Checkbox("Hide the power-up tests (loading picture, about two seconds)", &L.s.fast_boot));
	help("The arcade board tests its ROMs, RAM and sound board at every start. On: they run at full speed behind a loading picture until the first attract image. Both games start with pre-calibrated controls.");
	edited(L, ImGui::Checkbox("Show this launcher at startup", &L.s.show_launcher));
	help("Off by default: the game programs start their game. MidV Recomp Launcher always opens here. The game executables start directly when this is off; hold Shift to open the launcher.");

}

void page_video(Launcher &L)
{
	VideoSettings &v = L.s.video;
	ImGui::SeparatorText("Presets");
	{
		// (the one the configuration is at the moment is marked)
		Settings shown = L.s;
		if (L.in_game) shown.video.renderer = L.pending_renderer;
		const bool original = shown.is_preset(Settings::kPresetOriginal), modern = shown.is_preset(Settings::kPresetModern);
		const ImVec4 on = ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive);
		if (original) ImGui::PushStyleColor(ImGuiCol_Button, on);
		// (the renderer cannot change while the game runs: there it is the pending one, as in the list below)
		auto preset = [&](int which) {
			const Renderer running = v.renderer;
			if (L.in_game) v.renderer = L.pending_renderer;
			L.s.apply_preset(which);
			if (L.in_game) { L.pending_renderer = v.renderer; v.renderer = running; }
			L.dirty = true;
		};
		if (ImGui::Button("Original", ImVec2(180, 34))) preset(Settings::kPresetOriginal);
		if (original) ImGui::PopStyleColor();
		ImGui::SameLine();
		if (modern) ImGui::PushStyleColor(ImGuiCol_Button, on);
		if (ImGui::Button("Modern", ImVec2(180, 34))) preset(Settings::kPresetModern);
		if (modern) ImGui::PopStyleColor();
		help("Original: the cabinet's picture and pace - 4:3 at 512x400 from the software renderer, the game's own draw distance, models, "
		     "shadows and textures, no corrections, 57.9 pictures a second with the game's slowdowns, the opponents "
		     "as the game sets them. "
		     "Modern: every enhancement on - widescreen content on a wide aspect, the longest draw distance, full models, perspective-correct "
		     "textures, exact polygon corners, depth-tested cars, soft shadows, the corrections. "
		     "Both set the switches below (and game timing and rubber band on the Game page); each can still be changed afterwards. "
		     "Window, monitor and the picture-tube look are left alone. Applies when the game is started.");
	}
	ImGui::SeparatorText("Renderer");
	static const char *const rend[] = {"CPU (software rasterizer)", "OpenGL 4.5", "Vulkan 1.1"};
	int r = int(L.in_game ? L.pending_renderer : v.renderer);
	if (combo(L, "Renderer", r, rend))
	{
		if (L.in_game) L.pending_renderer = Renderer(r);
		else v.renderer = Renderer(r);
	}
	help("OpenGL and Vulkan render on the GPU at the internal resolution below. The CPU renderer is the exact reference "
	     "rasterizer, always at the original 512x400.");
	if (Renderer(r) == Renderer::Vulkan && !vulkan_available()) ImGui::TextColored(ImVec4(1, 0.6f, 0.2f, 1), "vulkan-1.dll not found: the game falls back to OpenGL.");

	ImGui::SeparatorText("Window");
	static const char *const modes[] = {"Window", "Borderless window", "Fullscreen (borderless, desktop resolution)"};
	int m = int(v.window_mode);
	if (combo(L, "Mode", m, modes)) v.window_mode = WindowMode(m);
	// the list the game opens its window from (platform/monitors.h), refreshed twice a second (monitors come and go)
	static std::vector<MonitorDesc> mons;
	static double mons_at = -1;
	if (mons_at < 0 || ImGui::GetTime() - mons_at > 0.5) { mons = list_monitors(); mons_at = ImGui::GetTime(); }
	if (!mons.empty())
	{
		const int cur = find_monitor(mons, v.monitor_device, v.monitor);
		if (ImGui::BeginCombo("Monitor", monitor_label(mons[size_t(cur)], cur).c_str()))
		{
			for (size_t i = 0; i < mons.size(); i++)
				if (ImGui::Selectable(monitor_label(mons[i], int(i)).c_str(), int(i) == cur))
				{
					v.monitor = int(i);
					v.monitor_device = mons[i].device;
					L.dirty = true;
				}
			ImGui::EndCombo();
		}
	}
	ImGui::BeginDisabled(v.window_mode == WindowMode::Fullscreen);
	struct Preset { const char *name; int w, h; };
	static const Preset presets[] = {{"1024 x 768  (4:3)", 1024, 768}, {"1280 x 960  (4:3)", 1280, 960}, {"1600 x 1200 (4:3)", 1600, 1200},
	                                 {"1280 x 720  (16:9)", 1280, 720}, {"1600 x 900  (16:9)", 1600, 900}, {"1920 x 1080 (16:9)", 1920, 1080},
	                                 {"2560 x 1440 (16:9)", 2560, 1440}, {"3840 x 2160 (16:9)", 3840, 2160},
	                                 {"2560 x 1080 (21:9)", 2560, 1080}, {"3440 x 1440 (21:9)", 3440, 1440}};
	char cur[64];
	std::snprintf(cur, sizeof(cur), "%d x %d", v.window_w, v.window_h);
	if (ImGui::BeginCombo("Window resolution", cur))
	{
		for (const Preset &p : presets)
			if (ImGui::Selectable(p.name, p.w == v.window_w && p.h == v.window_h)) { v.window_w = p.w; v.window_h = p.h; L.dirty = true; }
		ImGui::EndCombo();
	}
	ImGui::SetNextItemWidth(120);
	edited(L, ImGui::InputInt("Width", &v.window_w, 0, 0));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(120);
	edited(L, ImGui::InputInt("Height", &v.window_h, 0, 0));
	v.window_w = std::clamp(v.window_w, 320, 16384);
	v.window_h = std::clamp(v.window_h, 240, 16384);
	ImGui::EndDisabled();

	edited(L, ImGui::Checkbox("Integer scaling", &v.integer_scale));
	edited(L, ImGui::Checkbox("Smooth scaling to the window", &v.smooth_output));
	edited(L, ImGui::Checkbox("Hide the mouse pointer over the game", &v.hide_mouse));

	ImGui::SeparatorText("Aspect ratio and widescreen");
	bool gpu = Renderer(r) != Renderer::Cpu;
	static const char *const aspects[] = {"4:3 (original)", "16:9", "21:9", "Stretch to window"};
	int a = int(v.aspect);
	if (combo(L, "Aspect ratio", a, aspects)) v.aspect = AspectMode(a);
	help("Shape of the picture in the window. 16:9 and 21:9 stretch the 4:3 image unless real widescreen below is on.");
	ImGui::BeginDisabled(!gpu);
	edited(L, ImGui::Checkbox("Real widescreen (show more of the world at the sides)", &v.widescreen_hack));
	ImGui::EndDisabled();
	help("With the aspect ratio set to 16:9 or 21:9 the 3D view is widened instead of stretched: the game's culling is extended and the "
	     "image gets extra room left and right (about +86 px at 16:9, 192 px at 21:9 on the arcade's 512). "
	     "Takes effect at the next start of the game. Needs the OpenGL or Vulkan renderer.");
	ImGui::BeginDisabled(!gpu);
	static const char *const huds[] = {"Centre (4:3)", "Screen edges", "25% towards the edges", "50% towards the edges", "75% towards the edges"};
	int h = int(v.hud);
	if (combo(L, "HUD placement", h, huds)) v.hud = HudPlacement(h);
	ImGui::EndDisabled();
	help("Where the race HUD sits on a wide picture: in the 4:3 centre, or spread towards the left and right edge (left items left, "
	     "right items right, time and rank stay centred). Only has an effect with real widescreen. Takes effect at the next start.");

	ImGui::SeparatorText("Image quality");
	ImGui::BeginDisabled(!gpu);
	int sc = v.internal_scale;
	ImGui::SetNextItemWidth(300);
	if (edited(L, ImGui::SliderInt("Internal resolution", &sc, 1, 8, "%dx"))) v.internal_scale = sc;
	ImGui::SameLine();
	ImGui::TextDisabled("%d x %d", 512 * v.internal_scale, 400 * v.internal_scale);
	help("Multiple of the arcade's 512x400. Geometry is rendered smoothly at this size; textures stay point-sampled unless filtering is on.");
	edited(L, ImGui::Checkbox("Texture filtering (bilinear)", &v.texture_filter));
	ImGui::EndDisabled();
	bool ss = v.supersampling > 1;
	ImGui::BeginDisabled(!gpu);
	if (edited(L, ImGui::Checkbox("Supersampling", &ss))) v.supersampling = ss ? 2 : 1;
	help("With an internal resolution above 1x the picture is rendered finer than set - up to twice the window's resolution - and averaged down. "
	     "Smooths every edge and every texture, and stops the flicker of fine detail in the distance. Costs graphics memory and fill rate; "
	     "at 1x (the arcade's own pixels) it does nothing.");
	edited(L, ImGui::Checkbox("Perspective-correct textures", &v.perspective));
	help("The arcade board steps through a texture evenly along the screen, so the texture bends and swims on polygons that lead away from "
	     "the camera (road, walls, large signs). With the game's own depth of each polygon the texture is laid on it as it lies in the world. "
	     "Applies when the game is started.");
	edited(L, ImGui::Checkbox("Exact polygon corners (no pixel grid)", &v.subpixel));
	help("The cabinet puts every corner of a polygon on a whole pixel of its 512x400 picture. At a higher internal resolution each "
	     "corner then still jumps by a whole arcade pixel - four or eight pixels of the picture: edges tremble, and what stands at the "
	     "roadside wobbles as it comes nearer. On: the corners lie where the game computed them, before it rounded. All three games; "
	     "at 1x and with the software renderer it does nothing. Applies when the game is started.");
	edited(L, ImGui::Checkbox("Fade in at the draw distance", &v.distance_fade));
	help("Scenery and cars fade in over the last part of the draw distance instead of appearing at once. Applies when the game is started.");
	static const char *const looks[] = {"As rendered", "Picture tube (scanlines, mask)"};
	int look = v.look == 2 ? 1 : 0;
	if (combo(L, "Picture", look, looks)) v.look = look ? 2 : 0;
	ImGui::BeginDisabled(v.look == 0);
	edited(L, ImGui::SliderInt("Picture strength", &v.look_strength, 0, 100, "%d%%"));
	ImGui::EndDisabled();
	help("What is done to the finished picture. "
	     "Picture tube: the look of the cabinet's monitor - scanlines between the rows, a colour mask, darker corners; best at 4x or more.");
	ImGui::EndDisabled();

	ImGui::SeparatorText("Frame pacing");
	edited(L, ImGui::Checkbox("Display sync (smoothest)", &v.display_sync));
	help("The arcade board draws 57.9 pictures per second, which fits no PC display: with VSync a picture is shown twice about twice a second, "
	     "without VSync the picture tears. Display sync computes exactly one game frame per display refresh instead, so every picture is "
	     "shown equally long. The game then runs at the display's pace: 3.6 % faster on a 60 Hz display (the sound follows). Used when the "
	     "display rate is within 6 % of a multiple of 57.9 Hz (60, 120, 175 Hz ...); otherwise the exact arcade speed is kept. Turns VSync on.");
	ImGui::BeginDisabled(v.display_sync);
	edited(L, ImGui::Checkbox("VSync", &v.vsync));
	ImGui::EndDisabled();
	edited(L, ImGui::Checkbox("Low input lag (driver at most one frame behind)", &v.frame_ahead_limit));
	help("The graphics driver otherwise queues several frames: the picture then follows the wheel about 35 ms later, and at high internal "
	     "resolutions single pictures are shown a refresh early or late.");

	ImGui::SeparatorText("Detail in the distance");
	{
		static const int steps[] = {25, 50, 75, 100, 150, 200, 300, 400, 500, 600};
		static const char *const names[] = {"25% (fastest, objects vanish early)", "50%", "75%", "100% (original)", "150%", "200%", "300%", "400%", "500%", "600% (maximum)"};
		int cur = 3;
		for (int i = 0; i < 10; i++) if (steps[i] == v.draw_distance) cur = i;
		if (combo(L, "Draw distance", cur, names)) v.draw_distance = steps[cur];
		help("Below 100% far objects are dropped earlier (faster). Above 100% detailed models are kept at greater distances and traffic stays "
		     "active further out (slower on weak hardware). Takes effect at the next start of the game.");
	}
	ImGui::BeginDisabled(!gpu);
	edited(L, ImGui::Checkbox("Full detail at any distance (no level of detail)", &v.no_lod));
	help("The games draw far things more crudely and switch as they come near. Cruis'n World: the road and the scenery along it get "
	     "simpler polygons beyond a distance (the far road is a plain dark surface), the cars cruder models. Cruis'n USA: the cars only "
	     "(already off there from a draw distance of 200 % on). On: always the full version. About half as many polygons again in "
	     "Cruis'n World. Takes effect at the next start of the game.");
	ImGui::EndDisabled();

	ImGui::SeparatorText("Shadows");
	ImGui::BeginDisabled(!gpu);
	static const char *const shadows[] = {"Original (dithered raster quads)", "Modern (soft shadows)", "Off"};
	int sh = int(v.shadows);
	if (combo(L, "Shadow style", sh, shadows)) v.shadows = ShadowMode(sh);
	help("The arcade draws car shadows as dithered pixel patterns. Modern replaces them with a smooth blended shadow at the internal resolution. F4 cycles the style in game.");
	ImGui::BeginDisabled(v.shadows != ShadowMode::Modern);
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Shadow darkness", &v.shadow_strength, 0, 100, "%d%%"));
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Shadow softness", &v.shadow_softness, 0, 100, "%d"));
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	if (!gpu) ImGui::TextDisabled("Modern shadows need the OpenGL or Vulkan renderer.");

	ImGui::SeparatorText("Corrections to the original picture");
	edited(L, ImGui::Checkbox("Clean sky pictures (Cruis'n World)", &v.clean_sky));
	help("The sky pictures in Cruis'n World's ROM contain single wrong pixels: dark dots in the clouds, easy to see in Hawaii. "
	     "On: each such pixel takes the colour of its neighbour. Off: the pictures as they are on the cabinet.");
	ImGui::BeginDisabled(!gpu);
	edited(L, ImGui::Checkbox("Clean edges of car parts (wing mirrors)", &v.clean_cutouts));
	help("A car's cut-out parts read a rectangle of the texture sheet that catches the edge of the parts next to them: a few dark dots "
	     "in the air beside a wing mirror, on the cabinet as well. On: those texels are not drawn. Not with the software renderer.");
	edited(L, ImGui::Checkbox("Sort car parts by depth", &v.car_depth));
	help("The games paint a car's parts in a fixed order - far wheels, body, near wheels - so a wheel shows over the body when the car "
	     "rolls on a kerb or spins (on the cabinet as well, a few pixels wide; at a high resolution it is a wide band). On: the parts "
	     "hide each other by the depth the game itself computes. Cruis'n USA and Cruis'n World; not with the software renderer.");
	edited(L, ImGui::Checkbox("Hide cars behind ground and scenery (depth test)", &v.scene_depth));
	help("The games paint the scene back to front, object by object, and a car goes in after the piece of ground it stands on: just "
	     "behind a crest its wheels show over the hill for a few pictures, and a car can show over a wall or a sign it is behind. On: every "
	     "pixel of a car is compared with the depth of the ground and scenery painted before it, and is left out where those are nearer. "
	     "Not the car right in front of the camera. All three games; not with the software renderer. Applies when the game is started.");
	ImGui::EndDisabled();

	ImGui::SeparatorText("Textures");
	edited(L, ImGui::Checkbox("Export textures while playing", &v.export_textures));
	help("Writes every picture the game draws to textures/usa/dump or textures/world/dump next to the program, each as a PNG of its own size (tex_<hash>.png), and lists "
	     "where it belongs in pictures.txt. Only what you see gets exported: play every track, car and screen. Upscale the PNGs with any tool, "
	     "keep their names and proportions. The export is switched here only (there is no key for it in the game).");
	edited(L, ImGui::Checkbox("Export every palette variant (car colours etc.)", &v.export_variants));
	help("On: a picture is one set of texels in one palette, so a car in five colours is five files, and a cliff that the game paints as rock "
	     "and as foliage is two; the replacement is chosen by the palette in use, which gives the right colours. Off: one file per set of "
	     "texels in the first colours seen - fewer files, but a replacement then shows those colours everywhere the texels are drawn.");
	ImGui::BeginDisabled(!gpu);
	edited(L, ImGui::Checkbox("Use replacement textures", &v.replace_textures));
	help("A pack file (pack.ctp, built from the upscaled PNGs with tools/texpack/mkpack.py) in textures/usa/replace or textures/world/replace, the picture's proportions), together with pictures.txt from the export, "
	     "are drawn instead of the original textures. Takes effect at the next start of the game. See docs/TEXTURES.md.");
	edited(L, ImGui::Checkbox("Smooth replacement textures in the distance (mipmaps, anisotropic filter)", &v.texture_mipmaps));
	help("On: where a replacement texture is drawn smaller than it is - far away, or at a flat angle like the road - its texels are averaged "
	     "(smaller levels of the pack, 16x anisotropic filter): calm in motion. Off: the full texture is read point by point there - grainier "
	     "and sharper in a still picture, flickering in motion, a quarter less graphics memory. Up close there is no difference. "
	     "This is not the games' level of detail (models and road), which has its own switch.");
	if (ImGui::Button("Open texture folder"))
	{
		std::string d = exe_relative("textures");
		CreateDirectoryA(d.c_str(), nullptr);
		for (const char *game : {"/usa", "/world", "/offroad"})
		{
			CreateDirectoryA((d + game).c_str(), nullptr);
			CreateDirectoryA((d + game + "/dump").c_str(), nullptr);
			CreateDirectoryA((d + game + "/replace").c_str(), nullptr);
		}
		ShellExecuteA(nullptr, "open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}
	ImGui::EndDisabled();

	ImGui::Spacing();
	ImGui::Separator();
	if (ImGui::Button("Save settings##video", ImVec2(180, 34)))
	{
		L.dirty = false;
		L.status = L.s.save(L.ini_path) ? "Saved." : "Saving failed.";
	}
	if (!L.status.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", L.status.c_str()); }
}

void page_audio(Launcher &L)
{
	AudioSettings &a = L.s.audio;
	edited(L, ImGui::Checkbox("Sound enabled", &a.enabled));
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Volume", &a.volume, 0, 200, "%d%%"));
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Buffered audio (ms)", &a.latency_ms, 20, 300));
	help("How much sound is kept queued. Lower = less delay but more risk of crackle on a slow system.");
	ImGui::Spacing();
	ImGui::TextWrapped("The DCS sound board's program runs as translated x86 code; its stream is resampled to 48 kHz for the Windows mixer.");
}

// ---- controls ------------------------------------------------------------------------------------------------

void end_capture(Launcher &L) { L.cap = Launcher::Cap::None; L.cap_action.clear(); }

void start_capture(Launcher &L, Launcher::Cap kind, const std::string &action, bool steer_left = true)
{
	L.cap = kind;
	L.cap_action = action;
	L.cap_steer_left = steer_left;
	L.cap_started = now_sec();
	L.ctl.begin_capture();
	L.cap_live = 0;
	if (kind == Launcher::Cap::Key) L.ctl.poll_capture_key();     // arm the edge detector
}

void capture_popup(Launcher &L)
{
	if (L.cap == Launcher::Cap::None) return;
	ImGui::OpenPopup("Bind input");
	ImVec2 c = ImGui::GetMainViewport()->GetCenter();
	ImGui::SetNextWindowPos(c, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(520, 0));
	if (!ImGui::BeginPopupModal("Bind input", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize)) return;

	bool analog = L.cap == Launcher::Cap::Axis;
	const char *what = L.cap_action.c_str();
	if (analog)
	{
		if (L.cap_action == "steer") ImGui::TextWrapped("Turn the wheel (or move the stick) all the way to the %s.", L.cap_steer_left ? "LEFT" : "RIGHT");
		else if (L.cap_action == "accel") ImGui::TextWrapped("Press the ACCELERATOR pedal (or trigger) fully.");
		else ImGui::TextWrapped("Press the BRAKE pedal (or trigger) fully.");
		ImGui::TextDisabled("Every attached controller is listened to. The first axis that moves clearly is bound; its direction is learnt.");
	}
	else if (L.cap == Launcher::Cap::Key)
		ImGui::Text("Press the key for \"%s\".", what);
	else
		ImGui::Text("Press a button (or hat direction) on any controller for \"%s\".", what);
	ImGui::TextDisabled("Backspace clears the binding, Esc cancels.");
	ImGui::Spacing();
	ImGui::ProgressBar(std::clamp(float((now_sec() - L.cap_started) / 15.0), 0.0f, 1.0f), ImVec2(-1, 6), "");

	bool done = false;
	if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) done = true;
	else if ((GetAsyncKeyState(VK_BACK) & 0x8000) && now_sec() - L.cap_started > 0.3)
	{
		if (analog)
		{
			if (L.cap_action == "steer") L.s.controls.steer = AxisBinding{};
			else if (L.cap_action == "accel") L.s.controls.accel = AxisBinding{};
			else L.s.controls.brake = AxisBinding{};
		}
		else if (L.cap == Launcher::Cap::Key) L.s.controls.key[L.cap_action] = "NONE";
		else L.s.controls.pad[L.cap_action] = "";
		L.dirty = true;
		done = true;
	}
	else if (L.cap == Launcher::Cap::Key && now_sec() - L.cap_started > 0.25)
	{
		std::string k = L.ctl.poll_capture_key();
		if (!k.empty()) { L.s.controls.key[L.cap_action] = k; L.dirty = true; done = true; }
	}
	else if (L.cap == Launcher::Cap::Pad && now_sec() - L.cap_started > 0.25)
	{
		std::string b, label;
		if (L.ctl.poll_capture_button(b, label))
		{
			// a controller button belongs to one action only: take it away from the previous owner
			for (auto &kv : L.s.controls.pad)
				if (kv.first != L.cap_action && kv.second == b) { kv.second.clear(); }
			L.s.controls.pad[L.cap_action] = b;
			L.dirty = true;
			done = true;
		}
	}
	else if (analog)
	{
		AxisRole role = L.cap_action == "steer" ? AxisRole::Steer : (L.cap_action == "accel" ? AxisRole::Accel : AxisRole::Brake);
		AxisBinding ab;
		if (L.ctl.poll_capture_axis(role, L.cap_steer_left, ab, L.cap_live))
		{
			(L.cap_action == "steer" ? L.s.controls.steer : (L.cap_action == "accel" ? L.s.controls.accel : L.s.controls.brake)) = ab;
			L.dirty = true;
			done = true;
		}
	}
	if (now_sec() - L.cap_started > 15.0) done = true;
	if (done) { ImGui::CloseCurrentPopup(); end_capture(L); }
	ImGui::EndPopup();
}

void controls_devices(Launcher &L)
{
	ImGui::TextWrapped("Every attached controller is read at once, alongside the keyboard. A wheel base that Windows lists as two "
	                   "devices (Fanatec: one steers, the other carries what is plugged into the wheel) is shown with both, told apart by "
	                   "their axis and button counts. Bind the steering by turning the wheel: the device that moves is taken, and the "
	                   "motor is found on whichever of the two has it.");
	if (ImGui::Button("Refresh devices")) L.hub.refresh();
	ImGui::SetNextItemWidth(260);
	if (edited(L, ImGui::InputText("Ignore (names, comma separated)", L.ignore_buf, sizeof(L.ignore_buf)))) L.s.controls.ignore_devices = L.ignore_buf;
	ImGui::SameLine();
	if (ImGui::Button("Apply")) { L.hub.shutdown(); L.hub.init(GetActiveWindow(), L.s.controls.ignore_devices, L.s.controls.allow_duplicate_devices); }

	if (ImGui::BeginTable("devs", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Device", 0, 3.0f);
		ImGui::TableSetupColumn("API");
		ImGui::TableSetupColumn("Axes");
		ImGui::TableSetupColumn("Buttons");
		ImGui::TableSetupColumn("Motor");
		ImGui::TableSetupColumn("Part of");
		ImGui::TableHeadersRow();
		for (int i = 0; i < L.hub.count(); i++)
		{
			const DeviceInfo &d = L.hub.info(i);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if (ImGui::Selectable(d.name.c_str(), L.selected_device == i, ImGuiSelectableFlags_SpanAllColumns)) L.selected_device = i;
			ImGui::TableNextColumn(); ImGui::TextUnformatted(d.backend == Backend::XInput ? "XInput" : "DirectInput");
			ImGui::TableNextColumn(); ImGui::Text("%zu", d.axes.size());
			ImGui::TableNextColumn(); ImGui::Text("%d%s", d.buttons, d.hat ? " + hat" : "");
			ImGui::TableNextColumn(); ImGui::TextUnformatted(d.ffb ? (d.backend == Backend::XInput ? "rumble" : "force feedback") : "-");
			ImGui::TableNextColumn(); if (d.siblings) ImGui::Text("%s (%d devices)", d.base.c_str(), d.siblings + 1); else ImGui::TextDisabled("-");
		}
		ImGui::EndTable();
	}
	if (L.hub.count() == 0) ImGui::TextDisabled("No controller found. The keyboard always works.");

	const DeviceState *st = L.ctl.device_state(L.selected_device);
	if (st && L.selected_device < L.hub.count())
	{
		const DeviceInfo &d = L.hub.info(L.selected_device);
		ImGui::SeparatorText("Live input");
		for (size_t a = 0; a < d.axes.size() && a < st->axis.size(); a++)
		{
			char lbl[32];
			std::snprintf(lbl, sizeof(lbl), "%s %+.2f", d.axes[a].c_str(), st->axis[a]);
			ImGui::ProgressBar((st->axis[a] + 1.0f) * 0.5f, ImVec2(260, 0), lbl);
		}
		std::string pressed;
		for (size_t b = 0; b < st->button.size(); b++) if (st->button[b]) pressed += std::to_string(b + 1) + " ";
		ImGui::Text("Buttons down: %s", pressed.empty() ? "-" : pressed.c_str());
	}
}

void controls_bindings(Launcher &L)
{
	ControlSettings &c = L.s.controls;
	ImGui::SeparatorText("Wheel, pedals and sticks");
	ImGui::TextWrapped("Move the control when asked: the axis and its direction are learnt. A pedal also learns whether it rests at one end "
	                   "of its axis or at the centre (a combined-pedal axis, where it covers one half). Unbound controls fall back to every "
	                   "device's default.");
	struct Row { const char *id, *label; AxisBinding *b; float live; };
	Row rows[] = {{"steer", "Steering", &c.steer, L.ctl.steer_value()}, {"accel", "Accelerator", &c.accel, L.ctl.accel_value() * 2 - 1},
	              {"brake", "Brake", &c.brake, L.ctl.brake_value() * 2 - 1}};
	for (Row &r : rows)
	{
		ImGui::PushID(r.id);
		ImGui::Text("%-12s", r.label);
		ImGui::SameLine(120);
		if (ImGui::Button((L.ctl.axis_label(*r.b) + "##a").c_str(), ImVec2(420, 0)))
		{
			bool left = true;
			start_capture(L, Launcher::Cap::Axis, r.id, left);
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("Clear")) { *r.b = AxisBinding{}; L.dirty = true; }
		ImGui::SameLine();
		ImGui::ProgressBar((r.live + 1.0f) * 0.5f, ImVec2(140, 0), "");
		ImGui::PopID();
	}

	ImGui::SeparatorText("Keys and buttons");
	ImGui::TextWrapped("Bind a keyboard key and/or a controller button per action. Controller buttons are tied to the device that "
	                   "pressed them (name + button), so a button on the wheel and the same number on a shifter never mix.");
	static const char *const shifters[] = {"Buttons (sticky)", "Buttons (toggling)", "Sequential", "H-Pattern"};
	int sm = int(c.shifter);
	ImGui::SetNextItemWidth(260);
	if (combo(L, "Shifter type", sm, shifters)) c.shifter = ShifterMode(sm);
	help("Sticky: a gear button keeps that gear until another (or Neutral) is pressed.\n"
	     "Toggling: pressing the engaged gear again returns to neutral.\n"
	     "Sequential: shift up / down buttons or paddles.\n"
	     "H-Pattern: for a real shifter - a gear is engaged only while its button is held, neutral otherwise.");
	ImGui::SameLine();
	ImGui::TextDisabled("  current gear: %s", L.ctl.gear() == 0 ? "N" : std::to_string(L.ctl.gear()).c_str());
	auto visible = [&](const std::string &id) {
		if (id == "neutral") return c.shifter == ShifterMode::Sticky;
		if (id == "shift_up" || id == "shift_down") return c.shifter == ShifterMode::Sequential;
		if (id.rfind("gear", 0) == 0) return c.shifter != ShifterMode::Sequential;
		// Cruis'n Exotica's fourth view and keypad: in a running V-Unit game's menu they are only clutter
		if ((id == "view4" || id.rfind("keypad", 0) == 0) && L.in_game) return game_of_version(L.s.version) == kGameExotica;
		return true;
	};
	const char *group = "";
	if (ImGui::BeginTable("bind", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Action", 0, 2.0f);
		ImGui::TableSetupColumn("Keyboard", 0, 2.0f);
		ImGui::TableSetupColumn("Controller", 0, 3.0f);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 10.0f);
		ImGui::TableHeadersRow();
		for (const ActionInfo &a : action_table())
		{
			if (!visible(a.id)) continue;
			if (std::string(a.group) != group)
			{
				group = a.group;
				ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", a.group);
			}
			ImGui::PushID(a.id);
			ImGui::TableNextRow();
			ImGui::TableNextColumn(); ImGui::TextUnformatted(a.label);
			ImGui::TableNextColumn();
			std::string key = key_display_name(c.key[a.id]);
			// a key shared with another action (MAME itself shares Ctrl and Alt) is flagged, not refused
			bool shared = false;
			std::string with;
			if (mame_key_to_vk(c.key[a.id]))
				for (const ActionInfo &o : action_table())
					if (std::string(o.id) != a.id && c.key[o.id] == c.key[a.id]) { shared = true; with = o.label; break; }
			if (ImGui::Button((key + "##k").c_str(), ImVec2(150, 0))) start_capture(L, Launcher::Cap::Key, a.id);
			if (shared) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "also: %s", with.c_str()); }
			ImGui::TableNextColumn();
			std::string pl = L.ctl.pad_label(c.pad[a.id]);
			bool present = c.pad[a.id].empty();
			if (!present)
			{
				size_t bar = c.pad[a.id].rfind('|');
				std::string dev = bar == std::string::npos ? std::string() : c.pad[a.id].substr(0, bar);
				while (!dev.empty() && (dev.back() == ' ' || dev.back() == '\t')) dev.pop_back();
				present = !dev.empty() && L.ctl.binding_device_present(dev);
			}
			if (ImGui::Button((pl + "##p").c_str(), ImVec2(260, 0))) start_capture(L, Launcher::Cap::Pad, a.id);
			if (!present) { ImGui::SameLine(); ImGui::TextDisabled("(not attached)"); }
			ImGui::TableNextColumn();
			if (L.ctl.action_active(a.id)) ImGui::TextColored(ImVec4(0.3f, 1, 0.3f, 1), "*");
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	ImGui::Spacing();
	if (ImGui::Button("Reset keyboard + buttons to defaults (MAME)"))
	{
		AxisBinding st = c.steer, ac = c.accel, br = c.brake;
		L.s.reset_controls_to_defaults();
		L.s.controls.steer = st; L.s.controls.accel = ac; L.s.controls.brake = br;
		L.dirty = true;
	}
}

void controls_analog(Launcher &L)
{
	ControlSettings &c = L.s.controls;
	ImGui::TextWrapped("Keyboard steering and pedals use MAME's analog-input model: each frame a held key adds 'key delta' to an accumulator, "
	                   "the reported value is the accumulator times 'sensitivity', and a released key returns by 'centre delta' per frame. "
	                   "Defaults are the Cruis'n USA driver's (sensitivity 25, key delta 20).");
	struct Item { const char *label; AnalogKeys *k; };
	Item items[] = {{"Steering", &c.steer_keys}, {"Accelerator", &c.accel_keys}, {"Brake", &c.brake_keys}};
	for (Item &it : items)
	{
		ImGui::PushID(it.label);
		ImGui::SeparatorText(it.label);
		ImGui::SetNextItemWidth(260);
		edited(L, ImGui::SliderInt("Sensitivity", &it.k->sensitivity, 1, 400, "%d%%"));
		ImGui::SetNextItemWidth(260);
		edited(L, ImGui::SliderInt("Key delta", &it.k->key_delta, 1, 200));
		ImGui::SetNextItemWidth(260);
		edited(L, ImGui::SliderInt("Centre delta", &it.k->center_delta, 0, 200));
		ImGui::PopID();
	}
	if (ImGui::Button("MAME defaults"))
	{
		c.steer_keys = c.accel_keys = c.brake_keys = AnalogKeys{25, 20, 20};
		L.dirty = true;
	}
	ImGui::SeparatorText("Wheel / stick axis");
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Steering deadzone", &c.steer_deadzone, 0, 30, "%d%%"));
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Steering range (full lock at)", &c.steer_range, 20, 200, "%d%%"));
	help("Percent of the wheel's travel that gives full lock. Lower it if the wheel base rotation is larger than you want to use.");
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Pedal deadzone", &c.pedal_deadzone, 0, 30, "%d%%"));
	edited(L, ImGui::Checkbox("Read keyboard and controllers when the window is in the background", &c.background_input));
	ImGui::SeparatorText("Monitor");
	ImGui::ProgressBar((L.ctl.steer_value() + 1) * 0.5f, ImVec2(300, 0), "steer");
	ImGui::ProgressBar(L.ctl.accel_value(), ImVec2(300, 0), "accelerator");
	ImGui::ProgressBar(L.ctl.brake_value(), ImVec2(300, 0), "brake");
}

void controls_ffb(Launcher &L)
{
	FfbSettings &f = L.s.ffb;
	ImGui::TextWrapped("The game computes the force (a position servo with damping, up to +/-126) and the host carries it to the wheel as a "
	                   "DirectInput constant force along the steering axis. The axis is taken from the steering binding, or the wheel's x axis.");
	edited(L, ImGui::Checkbox("Force feedback", &f.enabled));
	static const char *const modes[] = {"Vanilla (the game's own force only)", "Modern (adds effects from the game's car state)"};
	int fm = int(f.mode);
	if (combo(L, "Mode", fm, modes)) f.mode = FfbMode(fm);
	help("Vanilla is the arcade's position servo. Modern keeps that force and adds surface, kerb, bump, collision, spin-out, jump and "
	     "tyre effects read from the game's physics while you drive. Takes effect at the next start of the game.");
	std::string cur = f.device.empty() ? "Auto (steering device, else first wheel with a motor)" : f.device;
	if (ImGui::BeginCombo("Device", cur.c_str()))
	{
		if (ImGui::Selectable("Auto (steering device, else first wheel with a motor)", f.device.empty())) { f.device.clear(); L.dirty = true; }
		for (int i = 0; i < L.hub.count(); i++)
			if (L.hub.info(i).backend == Backend::DInput && L.hub.info(i).ffb)
				if (ImGui::Selectable(L.hub.info(i).name.c_str(), f.device == L.hub.info(i).name)) { f.device = L.hub.info(i).name; L.dirty = true; }
		ImGui::EndCombo();
	}
	int tgt = L.ctl.ffb_target_device();
	ImGui::TextDisabled("Will use: %s", tgt >= 0 ? L.hub.info(tgt).name.c_str() : "no wheel with a motor found");
	// (one strength per game: the games' forces are not equally strong. The overall strength that stood above
	// them and the device gain were two more sliders for the same thing; both are fixed at 100 % now, settings.cpp)
	ImGui::SeparatorText("Strength");
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Cruis'n USA", &f.strength_usa, 0, 300, "%d%%"));
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Cruis'n World", &f.strength_world, 0, 300, "%d%%"));
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Off Road Challenge", &f.strength_offroad, 0, 300, "%d%%"));
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Cruis'n Exotica", &f.strength_exotica, 0, 300, "%d%%"));
	help("Strength of everything sent to the wheel in that game: the game's force, and in Modern mode every effect below. The wheel's own driver strength still applies on top.");
	edited(L, ImGui::Checkbox("Invert direction", &f.invert));
	ImGui::SameLine();
	if (ImGui::Button("Detect direction"))
	{
		bool inv = f.invert;
		std::string msg;
		if (L.ctl.ffb_detect_direction(GetActiveWindow(), inv, msg)) { f.invert = inv; L.dirty = true; }
		L.status = msg;
	}
	help("Briefly pushes the wheel and watches which way the steering axis moves, then sets the direction. Keep your hands off the wheel.");
	help("Turn on if the wheel pulls away from the road instead of towards it.");
	if (ImGui::Button("Test wheel (short pulse)", ImVec2(220, 0)))
		L.status = (tgt >= 0 && L.hub.test_pulse(tgt)) ? "Test pulse sent to " + L.hub.info(tgt).name : "No wheel with a motor found.";
	if (f.mode == FfbMode::Modern)
	{
		ImGui::SeparatorText("Modern effects");
		if (ImGui::CollapsingHeader("Effect strengths", ImGuiTreeNodeFlags_DefaultOpen))
		{
			auto fx = [&](const char *label, int &v, const char *tip) {
				ImGui::SetNextItemWidth(300);
				edited(L, ImGui::SliderInt(label, &v, 0, 200, "%d%%"));
				help(tip);
			};
			// an effect that is one event (a hit, a bump): its strength, and to the right of its name how long it lasts
			auto fxl = [&](const char *label, int &v, int &ms, const char *tip) {
				ImGui::PushID(label);
				ImGui::SetNextItemWidth(300);
				edited(L, ImGui::SliderInt(label, &v, 0, 200, "%d%%"));
				help(tip);
				ImGui::SameLine(520);
				ImGui::SetNextItemWidth(130);
				edited(L, ImGui::DragInt("##ms", &ms, 2.0f, 30, 1500, "%d ms", ImGuiSliderFlags_AlwaysClamp));
				help("How long the effect lasts, in milliseconds: the time until it has faded to a tenth. Drag, or double-click to type.");
				ImGui::PopID();
			};
			fx("Self-aligning torque", f.fx_aligning, "The core of the model: the front tyres' force from the game's physics. Resists you in corners, "
			                                       "gets light when the tyres give up, and throws the wheel into counter-steer in slides, spins and after hits. "
			                                       "In Off Road Challenge: the game's own steering force, which centres the wheel there.");
			fx("Self-centring", f.fx_centering, "A light centring force that grows with speed (the aligning torque already centres the wheel while the car grips).");
			fx("Menu effects", f.fx_menu, "Strength of the arcade's own force outside a race (selection screens, results). In a race the force comes from the car state only; the attract mode has no force.");
			fxl("Impact kick", f.fx_impact, f.ms_impact, "Directional kick when the car's direction changes abruptly: a hit from the left jerks the wheel left, "
			                                   "a car spinning right throws the wheel to the left.");
			fx("Off-road surface", f.fx_offroad, "Grass, dirt and gravel beside the road: a coarse rumble that gets stronger and faster with speed.");
			fxl("Roadside objects", f.fx_object, f.ms_object, "Running into signs, posts, lamps, bushes, barrels, barriers, cones and animals: a knock and a push from the side the object stood on.");
			fx("Standstill resistance", f.fx_standstill, "Weight of the wheel while the car stands or crawls: a smooth resistance against turning (the wheel's own damper effect) and a soft pull to the centre. Fades out by about 20 mph.");
			fxl("Kerb tug", f.fx_kerb, f.ms_kerb, "A sideways tug when a wheel drops off the edge of the road.");
			fxl("Bumps", f.fx_bump, f.ms_bump, "Bumps, road seams and rails.");
			fxl("Collisions", f.fx_collision, f.ms_collision, "Other cars hitting the car from any side (also from behind), walls, trees and poles.");
			fx("Spin-out", f.fx_spin, "The wheel is thrown to one side while the car spins out, and torn from side to side while it somersaults.");
			fxl("Landing", f.fx_landing, f.ms_landing, "A thump when the car touches down after a jump.");
			fx("Engine", f.fx_engine, "Vibration that follows the engine revs.");
			ImGui::SetNextItemWidth(300);
			edited(L, ImGui::SliderInt("Engine pulse at idle", &f.engine_ms_idle, 4, 200, "%d ms"));
			help("Time between two engine pulses at idle. Larger = coarser, slower throb; smaller = finer buzz.");
			ImGui::SetNextItemWidth(300);
			edited(L, ImGui::SliderInt("Engine pulse at full revs", &f.engine_ms_max, 4, 200, "%d ms"));
			help("Time between two engine pulses at the rev limit. The pulse moves between the two values with the revs.");
			fx("Tyre rattle", f.fx_skid, "Vibration while the tyres slide.");
			fx("Air time lightness", f.fx_air, "The wheel goes light while the car is airborne.");
			fx("Understeer lightness", f.fx_understeer, "The wheel lightens when the tyres lose grip.");
			if (ImGui::Button("Reset effect strengths and lengths"))
			{
				f.reset_effects(); L.dirty = true;
			}
		}
	}
	ImGui::SeparatorText("Gamepad rumble");
	edited(L, ImGui::Checkbox("Rumble on XInput pads", &f.rumble));
	ImGui::SetNextItemWidth(300);
	edited(L, ImGui::SliderInt("Rumble strength", &f.rumble_strength, 0, 200, "%d%%"));
	ImGui::Spacing();
	if (ImGui::Button("Test rumble (short pulse)", ImVec2(220, 0)))
	{
		// the gamepads only: the wheel has its own test button above
		int sent = 0; std::string names;
		for (int i = 0; i < L.hub.count(); i++)
			if (L.hub.info(i).backend == Backend::XInput && L.hub.info(i).ffb && L.hub.test_pulse(i)) { names = L.hub.info(i).name; sent = 1; break; }
		L.status = sent ? "Rumble pulse sent to " + names : "No XInput pad connected.";
	}
	if (!L.status.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", L.status.c_str()); }
	L.hub.tick();
}

void page_controls(Launcher &L)
{
	if (ImGui::BeginTabBar("ctl"))
	{
		if (ImGui::BeginTabItem("Bindings")) { controls_bindings(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Analog")) { controls_analog(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Force feedback")) { controls_ffb(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Devices")) { controls_devices(L); ImGui::EndTabItem(); }
		ImGui::EndTabBar();
	}
	capture_popup(L);
}

// ---- game settings (service-menu adjustments, edited in the save file) ---------------------------------------------

// the game the Game and DIP pages show: its version, its saved adjustments and its switches
const std::string &selected_version(const Launcher &L) { return L.settings_offroad ? L.s.version_offroad : L.settings_world ? L.s.version_world : L.s.version_usa; }
std::map<int, int> &selected_adjustments(Launcher &L) { return L.settings_offroad ? L.s.adjustments_offroad : L.settings_world ? L.s.adjustments_world : L.s.adjustments_usa; }
uint16_t &selected_dsw(Launcher &L) { return L.settings_offroad ? L.s.dsw_offroad : L.settings_world ? L.s.dsw_world : L.s.dsw_usa; }
bool selected_cells(const Launcher &L) { return L.settings_world || L.settings_offroad; }   // the CMOS format of Cruis'n World (Off Road Challenge has the same)

std::string selected_nv_path(const Launcher &L)
{
	const std::string &version = selected_version(L);
	return exe_relative(default_nvram_for_version(version));
}

void prepare_selected_nvram(Launcher &L)
{
	const std::string &version = selected_version(L);
	if (!prepare_version_nvram(L.s, version, selected_nv_path(L)))
		L.status = "Could not prepare this version's save in nvram/.";
}

const std::vector<cmos::AdjInfo> &world_adjustments()
{
	using A = cmos::AdjInfo;
	static const std::vector<A> t = {
		{26, "Free play", "No coins needed.", A::OnOff, 0, 1, 1, 1},
		{27, "First place awards free race", "", A::OnOff, 0, 1, 1, 1},
		{29, "Start time bonus", "Initial race time: 60 to 90 seconds.", A::StartTime, 0, 6, 1, 3},
		{30, "Checkpoint bonus time", "Seconds per checkpoint.", A::Number, 10, 25, 1, 20},
		{31, "Attract mode sound", "", A::OnOff, 0, 1, 1, 0},
		{32, "High score entry", "", A::OnOff, 0, 1, 1, 1},
		{33, "Minimum volume level", "The game's scale is 0 to 11; the CMOS stores it in 0 to 100 units.", A::Volume, 0, 100, 1, 100},
		{35, "Speed units", "", A::Speed, 0, 1, 1, 0},
		{36, "Show roadkill", "", A::OnOff, 0, 1, 1, 1},
		{37, "Show ending", "", A::OnOff, 0, 1, 1, 1},
		{38, "Show girls", "", A::OnOff, 0, 1, 1, 1},
		{40, "Plays to high score reset", "", A::Number, 1000, 25000, 1000, 5000},
		{28, "Game difficulty", "0 (easy) to 9 (hard).", A::Number, 0, 9, 1, 3},
		{46, "Max credits", "", A::Credits, 10, 50, 1, 30},
		{39, "Steering sensitivity", "", A::Number, 0, 5, 1, 3},
		{47, "Minimum players for free race", "Off, 2, 3 or 4 players.", A::MultiRace, 1, 4, 1, 1},
	};
	return t;
}

// Off Road Challenge 1.63: the cells its ADJUSTMENT MENU writes (found by changing each entry there once), with the
// ranges the menu allows. Not listed: the pricing, the attract mode's theme and the minimum volume.
const std::vector<cmos::AdjInfo> &offroad_adjustments()
{
	using A = cmos::AdjInfo;
	static const std::vector<A> t = {
		{28, "Free play", "No coins needed.", A::OnOff, 0, 1, 1, 1},
		{29, "First place awards free race", "", A::OnOff, 0, 1, 1, 1},
		{41, "Multi player free race", "0 off; 1, 2, 3: with 2, 3 or 4 linked players.", A::Number, 0, 3, 1, 0},
		{31, "Start bonus time", "Seconds added to (or taken from) the time a race starts with.", A::Number, -20, 20, 1, 0},
		{32, "Check point bonus time", "Seconds added to (or taken from) the time a check point gives.", A::Number, -20, 20, 1, 0},
		{40, "Continue cash bonus (x $10000)", "", A::Number, 0, 20, 1, 6},
		{33, "Attract mode sound", "", A::OnOff, 0, 1, 1, 0},
		{37, "High score entry", "", A::OnOff, 0, 1, 1, 1},
		{36, "Speed in MPH", "Off: KPH.", A::OnOff, 0, 1, 1, 1},
		{38, "Show girls", "", A::OnOff, 0, 1, 1, 1},
		{39, "Show road kill", "", A::OnOff, 0, 1, 1, 1},
		{30, "Game difficulty", "0 (easy) to 10 (hard).", A::Number, 0, 10, 1, 5},
		{45, "Max credits", "", A::Number, 10, 70, 1, 30},
	};
	return t;
}

void nv_load(Launcher &L)
{
	prepare_selected_nvram(L);
	std::string path = selected_nv_path(L);
	L.nv_from_default = false;
	if (!cmos::load_file(path, L.nv) || (selected_cells(L) ? !cmos::world_checksum_ok(L.nv) : !cmos::checksum_ok(L.nv)))
	{
		L.nv.assign(cmos::WORDS, 0xffffffffu);
		if (L.settings_offroad)
			fill_offroad_default_nvram(L.nv);
		else if (L.settings_world)
			fill_world_default_nvram(L.nv, L.s.version_world);
		else
		{
			for (const NvPair &p : kDefaultNvram) if (p.index < L.nv.size()) L.nv[p.index] = p.value;
			cmos::set(L.nv, cmos::ADJ_FREE_PLAY, 1);   // same default as MidVUnit::load_default_nvram
		}
		L.nv_from_default = true;
	}
	const auto &saved = selected_adjustments(L);
	for (const auto &[index, value] : saved)
	{
		if (L.settings_world && L.s.version_world == "world-1.3" && index == 47) continue;
		if (selected_cells(L)) cmos::set_world(L.nv, index, uint32_t(value));
		else cmos::set(L.nv, index, uint32_t(value));
	}
	L.nv_loaded = true;
	L.nv_dirty = false;
}

void nv_save(Launcher &L)
{
	if (!L.nv_loaded || !L.nv_dirty) return;
	const std::string &version = selected_version(L);
	const bool ok = prepare_version_nvram(L.s, version, selected_nv_path(L));
	const bool config_ok = ok && L.s.save(L.ini_path);
	L.status = config_ok ? "Game settings written to this version's save." : "Could not write the game settings.";
	if (config_ok) { L.nv_dirty = false; L.nv_from_default = false; L.dirty = false; }
}

void page_game(Launcher &L)
{
	game_selector(L);
	// The versions offered: Cruis'n USA 4.5 (the last one), Cruis'n World 2.5 and 2.4, Off Road Challenge 1.63. The
	// machine still loads the older revisions of the ROM sets (the test tool runs them); they are not offered here.
	if (L.settings_world)
	{
		static const char *const world_versions[] = {"2.5 (automatic)", "2.4 (manual)"};
		static const char *const world_ids[] = {"world-2.5", "world-2.4"};
		ImGui::SeparatorText("ROM version");
		int vi = L.s.version_world == world_ids[0] ? 0 : 1;
		if (combo(L, "Version", vi, world_versions)) { nv_save(L); L.s.version_world = world_ids[vi]; L.nv_loaded = false; prepare_selected_nvram(L); }
		help("Which program of the Cruis'n World ROM set is run: 2.5 (the last one) or 2.4. Each has its own save file.");
	}
	else ImGui::TextDisabled(L.settings_offroad ? "ROM version 1.63" : "ROM version 4.5");
	if (!L.nv_loaded) nv_load(L);
	{
		ImGui::SeparatorText("Opponents");
		static const int steps[] = {0, 25, 50, 100, 150};
		static const char *const names[] = {"None (no rubber banding)", "25%", "Reduced (50%)", "Original (100%)", "Stronger (150%)"};
		int cur = 3;
		int &rubberband = L.settings_offroad ? L.s.rubberband_offroad : L.settings_world ? L.s.rubberband_world : L.s.rubberband_usa;
		for (int i = 0; i < 5; i++) if (steps[i] == rubberband) cur = i;
		if (combo(L, "Rubber banding", cur, names)) rubberband = steps[cur];
		if (L.settings_offroad)
			help("The game gives all opponents less throttle the farther back in the field you are (78 % when you are last, less still when you fall "
			     "behind the field) and a little more when you lead (102 %). This scales that; at None they drive as they do with you in the middle "
			     "of the field. The driving AI stays as it is. Takes effect at the next start.");
		else
		help("The game gives the opponents more engine power when they are behind you (at least +20 %, up to +40 %, more the longer you lead) and "
		     "less when they are ahead. This scales that boost; the random power surges and the driving AI stay as they are. Takes effect at the next start.");
	}
	{
		ImGui::SeparatorText("Timing");
		static const char *const names[] = {"Arcade (the machine's own timing)", "Steady (no slowdowns)"};
		int cur = L.s.steady_cadence ? 1 : 0;
		if (combo(L, "Game timing", cur, names)) L.s.steady_cadence = cur != 0;
		help("Arcade: the machine as it was - a picture takes as many refreshes as the board needed, so busy scenes and the selection screens "
		     "run slower, as on the cabinet. Steady: every picture in the same time, without the machine's slowdowns; the game feels faster. "
		     "Takes effect at the next start.");
	}
	ImGui::SeparatorText("Operator adjustments");
	ImGui::TextWrapped("The operator adjustments the game's service menu offers, edited directly in the save file so you never need the "
	                   "service menu. They take effect at the next start. The control calibration is fixed and not listed.");
	if (L.nv_from_default) ImGui::TextDisabled("No save file yet (or it was rejected): showing the factory values; the file is created when you apply.");
	ImGui::Spacing();
	const auto &adjustments = L.settings_offroad ? offroad_adjustments() : L.settings_world ? world_adjustments() : cmos::adjustments();
	for (const cmos::AdjInfo &a : adjustments)
	{
		if (L.settings_world && L.s.version_world == "world-1.3" && a.index == 47) continue;
		ImGui::PushID(a.index);
		int v = int(selected_cells(L) ? cmos::get_world(L.nv, a.index) : cmos::get(L.nv, a.index));
		v = std::clamp(v, a.min, a.max);
		int nvv = v;
		ImGui::SetNextItemWidth(260);
		switch (a.kind)
		{
		case cmos::AdjInfo::OnOff:
		{
			bool on = v != 0;
			if (ImGui::Checkbox(a.label, &on)) nvv = on ? 1 : 0;
			break;
		}
		case cmos::AdjInfo::OnOffInverse:
		{
			bool on = v == 0;
			if (ImGui::Checkbox(a.label, &on)) nvv = on ? 0 : 1;
			break;
		}
		case cmos::AdjInfo::Speed:
		{
			static const char *const units[] = {"MPH", "KPH"};
			int u = v;
			if (ImGui::BeginCombo(a.label, units[std::clamp(u, 0, 1)]))
			{
				for (int i = 0; i < 2; i++) if (ImGui::Selectable(units[i], i == u)) nvv = i;
				ImGui::EndCombo();
			}
			break;
		}
		case cmos::AdjInfo::StartTime:
		{
			char fmt[24];
			std::snprintf(fmt, sizeof(fmt), "%d s", 60 + 5 * v);
			if (ImGui::SliderInt(a.label, &nvv, a.min, a.max, fmt)) {}
			break;
		}
		case cmos::AdjInfo::Volume:
		{
			int shown = std::clamp(int(std::lround(v * 11.0 / 100.0)), 0, 11);
			if (ImGui::SliderInt(a.label, &shown, 0, 11)) nvv = int(std::lround(shown * 100.0 / 11.0));
			break;
		}
		case cmos::AdjInfo::MultiRace:
		{
			static const char *const choices[] = {"Off", "2 players", "3 players", "4 players"};
			int chosen = std::clamp(v - 1, 0, 3);
			if (ImGui::BeginCombo(a.label, choices[chosen]))
			{
				for (int i = 0; i < 4; ++i)
					if (ImGui::Selectable(choices[i], i == chosen)) nvv = i + 1;
				ImGui::EndCombo();
			}
			break;
		}
		default:
			if (a.step > 1)
			{
				int steps = nvv / a.step;
				if (ImGui::SliderInt(a.label, &steps, a.min / a.step, a.max / a.step, "%d x 1000")) nvv = steps * a.step;
			}
			else ImGui::SliderInt(a.label, &nvv, a.min, a.max);
			break;
		}
		if (a.help && *a.help) help(a.help);
		if (nvv != v) {
			if (selected_cells(L)) { cmos::set_world(L.nv, a.index, uint32_t(nvv)); selected_adjustments(L)[a.index] = nvv; }
			else { cmos::set(L.nv, a.index, uint32_t(nvv)); L.s.adjustments_usa[a.index] = nvv; }
			L.nv_dirty = true; L.dirty = true;
		}
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ImGui::Button("Restore factory values"))
		for (const cmos::AdjInfo &a : adjustments) {
			if (selected_cells(L)) { cmos::set_world(L.nv, a.index, uint32_t(a.def)); selected_adjustments(L)[a.index] = a.def; }
			else { cmos::set(L.nv, a.index, uint32_t(a.def)); L.s.adjustments_usa[a.index] = a.def; }
			L.nv_dirty = true; L.dirty = true;
		}
	ImGui::SameLine();
	if (L.nv_dirty) nv_save(L);
	ImGui::TextDisabled("Changes are written to this version's file in nvram/ immediately.");
	if (!L.status.empty()) ImGui::TextDisabled("%s", L.status.c_str());
}

// ---- DIP switches ---------------------------------------------------------------------------------------------

struct Coinage { uint16_t value; const char *name; };
const Coinage kCoinage[] = {
	{0xfe00, "USA-1"}, {0xfa00, "USA-3"}, {0xfc00, "USA-7"}, {0xf800, "USA-8"}, {0xf600, "Norway-1"}, {0xee00, "Australia-1"},
	{0xea00, "Australia-2"}, {0xec00, "Australia-3"}, {0xe800, "Australia-4"}, {0xde00, "Swiss-1"}, {0xda00, "Swiss-2"},
	{0xdc00, "Swiss-3"}, {0xce00, "Belgium-1"}, {0xca00, "Belgium-2"}, {0xcc00, "Belgium-3"}, {0xbe00, "French-1"},
	{0xba00, "French-2"}, {0xbc00, "French-3"}, {0xb800, "French-4"}, {0xb600, "Hungary-1"}, {0xae00, "Taiwan-1"},
	{0xaa00, "Taiwan-2"}, {0xac00, "Taiwan-3"}, {0x9e00, "UK-1"}, {0x9a00, "UK-2"}, {0x9c00, "UK-3"}, {0x8e00, "Finland-1"},
	{0x7e00, "German-1"}, {0x7a00, "German-2"}, {0x7c00, "German-3"}, {0x7800, "German-4"}, {0x7600, "Denmark-1"},
	{0x6e00, "Japan-1"}, {0x6a00, "Japan-2"}, {0x6c00, "Japan-3"}, {0x5e00, "Italy-1"}, {0x5a00, "Italy-2"},
	{0x5c00, "Italy-3"}, {0x4e00, "Sweden-1"}, {0x3e00, "Canada-1"}, {0x3a00, "Canada-2"}, {0x3c00, "Canada-3"},
	{0x3600, "General-1"}, {0x3200, "General-3"}, {0x3400, "General-5"}, {0x3000, "General-7"}, {0x2e00, "Austria-1"},
	{0x2a00, "Austria-2"}, {0x2c00, "Austria-3"}, {0x2800, "Austria-4"}, {0x1e00, "Spain-1"}, {0x1a00, "Spain-2"},
	{0x1c00, "Spain-3"}, {0x1800, "Spain-4"}, {0x0e00, "Netherland-1"},
};

bool dip_bit(Launcher &L, const char *label, uint16_t bit, const char *on, const char *off, const char *tip)
{
	uint16_t &dsw = selected_dsw(L);
	// the switch reads 0 when "On": the bit set means the named 'off' state
	bool isset = (dsw & bit) != 0;
	int idx = isset ? 0 : 1;       // 0 = off-name, 1 = on-name
	const char *items[2] = {off, on};
	bool ch = false;
	ImGui::SetNextItemWidth(220);
	if (ImGui::BeginCombo(label, items[idx]))
	{
		for (int i = 0; i < 2; i++)
			if (ImGui::Selectable(items[i], i == idx))
			{
				if (i == 0) dsw |= bit; else dsw &= uint16_t(~bit);
				ch = true;
			}
		ImGui::EndCombo();
	}
	if (tip && *tip) help(tip);
	return edited(L, ch);
}

void page_dip(Launcher &L)
{
	game_selector(L);
	uint16_t &dsw = selected_dsw(L);
	ImGui::TextWrapped("The cabinet's DIP switch blocks SW2 (operator) and SW3 (coinage), as listed by the game's driver. "
	                   "Changes apply at the next start.");
	ImGui::SeparatorText("SW2");
	if (L.settings_offroad)
	{
		// Off Road Challenge (MAME's offroadc): SW2 7 to 1 are bits 1 to 7, SW3 5 to 1 the country's coinage
		dip_bit(L, "Gear shifter switch", 0x0002, "Normally open", "Normally closed", "");
		dip_bit(L, "Trophy girls", 0x0004, "Missing", "Present", "");
		dip_bit(L, "Road kill", 0x0008, "Missing", "Present", "");
		dip_bit(L, "Link", 0x0020, "Enabled", "Disabled", "Link play is not implemented: enabled, the game waits for the other cabinets at its start.");
		static const char *const link_names[] = {"4", "3", "2", "1"};
		int link = (dsw >> 6) & 3;
		if (combo(L, "Link machine", link, link_names)) dsw = uint16_t((dsw & ~0x00c0) | (link << 6));
		ImGui::SeparatorText("SW3");
		static const char *const countries[] = {"USA", "German", "French", "Canada", "Swiss", "Italy", "UK", "Spain", "Australia", "Japan", "Taiwan", "Austria",
		                                        "Belgium", "Sweden", "Finland", "Netherlands", "Norway", "Denmark", "Hungary"};
		int country = std::clamp(0x1f - ((dsw >> 11) & 0x1f), 0, 18);
		if (combo(L, "Coinage", country, countries)) dsw = uint16_t((dsw & ~0xf800) | ((0x1f - country) << 11));
		ImGui::Spacing();
		ImGui::Text("DSW = 0x%04X", dsw);
		if (ImGui::Button("Defaults")) { dsw = 0xfffd; L.dirty = true; }
		return;
	}
	if (L.settings_world)
	{
		static const char *const link_names[] = {"1", "2", "3", "4"};
		int link = dsw & 0x0003;
		if (combo(L, "Link number", link, link_names)) dsw = uint16_t((dsw & ~0x0003) | link);
	}
	else dip_bit(L, "Link status", 0x0001, "Slave", "Master", "Dual-cabinet link role (link play is not implemented yet).");
	dip_bit(L, "Linking", 0x0004, "On", "Off", "");
	if (L.settings_world)
	{
		static const char *const counts[] = {"2", "3", "4"};
		int count = (dsw & 0x0018) == 0x0010 ? 1 : (dsw & 0x0018) == 0x0018 ? 2 : 0;
		if (combo(L, "Games linked", count, counts)) dsw = uint16_t((dsw & ~0x0018) | (count == 0 ? 0x0008 : count == 1 ? 0x0010 : 0x0018));
	}
	else dip_bit(L, "Freeze", 0x0010, "On", "Off", "");
	dip_bit(L, "Cabinet", 0x0020, "Sitdown", "Upright", "Sitdown enables the seat / motion related screens.");
	if (!L.settings_world) dip_bit(L, "Motion", 0x0040, "Off", "On", "Enable motion platform (the game then tests the motion hardware at boot).");
	dip_bit(L, "Service mode", 0x0080, "Service", "Normal", "");
	ImGui::SeparatorText("SW3");
	dip_bit(L, "Coin counters", 0x0100, "2", "1", "");
	uint16_t coin = dsw & 0xfe00;
	const char *curname = "Custom";
	for (const Coinage &c : kCoinage) if (c.value == coin) curname = c.name;
	ImGui::SetNextItemWidth(220);
	if (ImGui::BeginCombo("Coinage", curname))
	{
		for (const Coinage &c : kCoinage)
			if (ImGui::Selectable(c.name, c.value == coin)) { dsw = uint16_t((dsw & ~0xfe00) | c.value); L.dirty = true; }
		ImGui::EndCombo();
	}
	ImGui::Spacing();
	ImGui::Text("DSW = 0x%04X", dsw);
	if (ImGui::Button("Defaults")) { dsw = L.settings_world ? 0xf9ec : 0xf9bf; L.dirty = true; }
}

// ---- outputs / network -------------------------------------------------------------------------------------------

void page_outputs(Launcher &L)
{
	OutputSettings &o = L.s.outputs;
	ImGui::TextWrapped("Cabinet lamps and the wheel motor for lamp tools, sent the way MAME sends them.");
	static const char *const modes[] = {"Off", "Windows (MAMEOutput window - MameHooker)", "Network (TCP - Hook Of The Reaper)"};
	int m = int(o.mode);
	if (combo(L, "Output", m, modes)) o.mode = OutputMode(m);
	ImGui::BeginDisabled(o.mode != OutputMode::Network);
	ImGui::SetNextItemWidth(160);
	edited(L, ImGui::InputInt("TCP port", &o.port, 0, 0));
	o.port = std::clamp(o.port, 1, 65535);
	ImGui::EndDisabled();
	char gn[64];
	std::snprintf(gn, sizeof(gn), "%s", o.game_name.c_str());
	ImGui::SetNextItemWidth(260);
	if (edited(L, ImGui::InputText("Game name", gn, sizeof(gn)))) o.game_name = gn;
	help("What the tools see as the running game. MAME's name for this game is crusnusa.");
	ImGui::SeparatorText("Outputs (named like the game's lamp test)");
	size_t n = 0;
	const char *const *names = Outputs::names(n);
	for (size_t i = 0; i < n; i++) ImGui::BulletText("%s", names[i]);
	ImGui::TextDisabled("Lamps are 0/1. WHEEL MOTOR is the signed force byte the game sends (-126..126).");
}

// The waiting room (net/waitroom.h): the players meet in the launcher, see who is there, and the host starts the game
// for all of them. One for the program; polled every frame whatever page is shown (draw_ui).
WaitRoom g_room;
const char *const kRoomGames[3] = {"usa", "world", "offroad"};
const char *const kRoomGameNames[3] = {"Cruis'n USA", "Cruis'n World", "Off Road Challenge"};
int room_game_index(const std::string &id) { return id == "offroad" ? 2 : id == "world" ? 1 : 0; }

void choose_game(Launcher &L, int game, HWND hwnd);

// every frame: the room's messages, and when the host has started, this launcher's game
void room_tick(Launcher &L, HWND hwnd)
{
	if (!g_room.active()) return;
	g_room.poll();
	if (!g_room.started()) return;
	const int game = room_game_index(g_room.game());
	Settings::Network &n = L.s.network;
	n.room_mode = g_room.hosting() ? 1 : 2;
	n.room_address = g_room.address();
	n.port = g_room.port();
	g_room.close(true);   // (the router's port stays open: the game needs it now)
	choose_game(L, game == 2 ? kGameOffroad : game == 1 ? kGameWorld : kGameUsa, hwnd);
	if (!L.play) { n.room_mode = 0; L.page = P_HOME; }   // (the game's ROM set is missing here: choose_game has said so)
}

void page_network(Launcher &L)
{
	Settings::Network &n = L.s.network;
	ImGui::TextWrapped("Linked play: races between cabinets, as the games have them - two in Cruis'n USA, up to four in Cruis'n World and "
	                   "Off Road Challenge.");
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.7f, 0.2f, 1));
	ImGui::TextWrapped("Work in progress: online play is switched off in this version. Linked play in the local network is unfinished too: "
	                   "expect games that do not find each other, lose the connection or run out of step.");
	ImGui::PopStyleColor();
	ImGui::Spacing();
	static char name[32]; static bool name_init = false;
	if (!name_init) { std::snprintf(name, sizeof name, "%s", n.name.c_str()); name_init = true; }
	static int game = 0;
	static char code[128] = "";
	static std::string room_error;

	// ---- Online: players elsewhere meet in a room; the host starts the game for everyone
	ImGui::SeparatorText("Online");
	// (Greyed out, 11 December 2026 - the user: not to be clicked until they have tested it themselves. A room that
	// is somehow open keeps running: room_tick does not depend on this page.)
	ImGui::BeginDisabled(true);
	if (!g_room.active())
	{
		ImGui::TextDisabled("Players elsewhere. One opens a room and passes on its invite code; the others join; the host starts the game for all.");
		ImGui::SetNextItemWidth(300);
		if (edited(L, ImGui::InputText("Your name", name, sizeof name))) n.name = name;
		ImGui::SetNextItemWidth(300);
		ImGui::Combo("Game", &game, kRoomGameNames, 3);
		if (ImGui::Button("Open a room", ImVec2(220, 0)))
		{
			room_error.clear();
			if (!g_room.open(n.port, kRoomGames[game], n.name, game == 0 ? 2 : 4, true, room_error)) room_error = "The room could not be opened: " + room_error + ".";
		}
		help("You are the host. Your launcher asks the router to let the others in and shows the invite code to pass on.");
		ImGui::Spacing();
		ImGui::SetNextItemWidth(300);
		ImGui::InputText("Invite code", code, sizeof code);
		help("The code the host gives you (like K7QF-2M9A-XP3D).");
		if (ImGui::Button("Join the room", ImVec2(220, 0)))
		{
			room_error.clear();
			std::string a; int p = n.port;
			if (!room::invite_decode(code, a, p)) room_error = "That is not an invite code.";
			else if (!g_room.join(a, p, n.name, room_error)) room_error = "Not joined: " + room_error + ".";
		}
		if (!room_error.empty()) ImGui::TextWrapped("%s", room_error.c_str());
		if (!g_room.note().empty()) ImGui::TextDisabled("%s", g_room.note().c_str());
	}
	else
	{
		ImGui::Text("%s  -  %s", g_room.hosting() ? "Your room" : "In the room", kRoomGameNames[room_game_index(g_room.game())]);
		for (const WaitRoom::Member &m : g_room.members())
			ImGui::BulletText("Cabinet %d   %s%s%s", m.cabinet, m.name.c_str(), m.cabinet == 1 ? "   (host)" : "", m.cabinet == g_room.cabinet() ? "   <- you" : "");
		ImGui::Spacing();
		if (g_room.hosting())
		{
			if (!g_room.internet_code().empty())
			{
				ImGui::Text("Invite code:  %s", g_room.internet_code().c_str());
				ImGui::SameLine();
				if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(g_room.internet_code().c_str());
			}
			else if (g_room.router_asked()) ImGui::TextDisabled("Invite code: asking the router...");
			if (!g_room.note().empty()) ImGui::TextWrapped("%s", g_room.note().c_str());
			ImGui::Spacing();
			if (ImGui::Button("Start the game for everyone", ImVec2(260, 0))) g_room.start();
			help("Every launcher in the room starts the game now, yours as the host. In the game everyone puts in a coin and presses start.");
			ImGui::SameLine();
		}
		else if (!g_room.note().empty()) ImGui::TextWrapped("%s", g_room.note().c_str());
		if (ImGui::Button(g_room.hosting() ? "Close the room" : "Leave the room", ImVec2(180, 0))) g_room.close();
	}

	// ---- Local network: cabinets that stand together. A lasting setting, off by default: with it on, this cabinet's
	// games link by themselves whenever they are started (also directly, without the launcher).
	ImGui::Spacing();
	ImGui::EndDisabled();
	ImGui::SeparatorText("Local network");
	bool on = n.mode != 0;
	if (edited(L, ImGui::Checkbox("Local network", &on))) n.mode = on ? (n.mode ? n.mode : 1) : 0;
	help("For cabinets that stand together in one network, for example two machines side by side. Off: every game runs by itself. "
	     "On: this cabinet's games link with the other cabinets every time they start, without anything to do here again.");
	if (n.mode)
	{
		static const char *const roles[] = {"Master", "Slave"};
		int role = n.mode == 2 ? 1 : 0;
		ImGui::SetNextItemWidth(300);
		if (combo(L, "This cabinet is", role, roles)) n.mode = role ? 2 : 1;
		help("One cabinet is the master, every other one a slave. Start the master's game first.");
		if (n.mode == 2)
		{
			static const char *const numbers[] = {"2", "3", "4"};
			int c = std::clamp(n.cabinet, 2, 4) - 2;
			ImGui::SetNextItemWidth(300);
			if (combo(L, "Cabinet number", c, numbers)) n.cabinet = c + 2;
			help("The master is cabinet 1; each slave has another number. Cruis'n USA links two cabinets: its slave is 2.");
			static char addr[128]; static bool addr_init = false;
			if (!addr_init) { std::snprintf(addr, sizeof addr, "%s", n.address.empty() ? "auto" : n.address.c_str()); addr_init = true; }
			ImGui::SetNextItemWidth(300);
			if (edited(L, ImGui::InputText("Master's address", addr, sizeof addr))) n.address = addr[0] ? addr : "auto";
			help("\"auto\": the slave finds the master in the network by itself when a game starts. Or the master's address, for example 192.168.1.20.");
		}
		else ImGui::TextDisabled("Cabinet number 1.  This cabinet's address: %s", room::local_ip().c_str());
		ImGui::SetNextItemWidth(300);
		edited(L, ImGui::InputInt("Port", &n.port, 0, 0));
		n.port = std::clamp(n.port, 1, 65535);
		help("The same on all cabinets (TCP and UDP).");
	}

	// ---- when a connection does not come about: what happened, to pass on
	ImGui::Spacing();
	ImGui::SeparatorText("Trouble");
	static double copied = -10;
	if (ImGui::Button("Copy the network log", ImVec2(220, 0))) { ImGui::SetClipboardText(room::log_tail().c_str()); copied = ImGui::GetTime(); }
	help("network.log beside the programs: every step of opening, finding and joining a room and of the link in the game, with the time and "
	     "Windows' error. Paste it into a message when a connection does not work.");
	if (ImGui::GetTime() - copied < 3.0) { ImGui::SameLine(); ImGui::TextDisabled("Copied."); }
}

void page_about(Launcher &)
{
	auto head = [](const char *t) { ImGui::Spacing(); ImGui::SeparatorText(t); };
	auto line = [](const char *what, const char *text) {
		ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1), "%s", what);
		ImGui::Indent();
		ImGui::TextWrapped("%s", text);
		ImGui::Unindent();
	};
	ImGui::TextWrapped("Cruis'n USA and Cruis'n World for Windows");
	ImGui::TextDisabled("Windows version by Endprodukt, 2026   -   github.com/Endprodukt/midv-recomp");
	ImGui::Spacing();
	ImGui::TextWrapped("The original game programs are recompiled: the code of both processors of the arcade board (Midway V-Unit: "
	                   "TMS320C31 CPU, ADSP-2105 of the DCS sound board) runs as x86 code made from the ROMs - with a GPU renderer, "
	                   "widescreen, force feedback and this launcher around it. The game's ROMs are not included: you need your own "
	                   "crusnusa.zip and crusnwld.zip (MAME sets: merged, non-merged or split).");
	ImGui::TextWrapped("The recompiled code - written as C++ from the ROMs and compiled - comes with the program, one module per "
	                   "version in the modules folder, and is loaded when a game starts. recomp.log beside the program says what "
	                   "was done at each start. Without a version's module its code is translated when the ROMs are loaded.");

	head("The game");
	line("Cruis'n USA (1994)", "Created by Eugene Jarvis and the team at TV Games, Inc., built and published by Midway Manufacturing Company "
	                           "under licence from Nintendo. All rights to the game, its name, artwork and ROMs belong to their owners. "
	                           "This is a fan project and is not affiliated with or endorsed by them.");
	line("Cruis'n World (1996)", "Created by Eugene Jarvis and his team at Midway Games under licence from Nintendo. The same applies: "
	                             "all rights belong to their owners.");
	line("Game source code", "\"COPYRIGHT (C) 1994 BY TV GAMES, INC.\" - the original TMS320C31 assembly source, preserved at "
	                         "github.com/historicalsource/cruisin-usa. It was the reference for every fix, the widescreen and draw "
	                         "distance changes and the force feedback; this repository is a fork of it.");
	line("Launcher artwork", "Original Cruis'n USA logo and cabinet artwork (signed Youssi), (C) Midway / Nintendo.");
	line("Game logos", "Cruis'n World and Off Road Challenge logos, (C) Midway.");

	head("Made possible by");
	line("MAME - mamedev.org", "The V-Unit driver (midvunit), the TMS3203x and ADSP-21xx CPU cores and the DCS audio emulation by Aaron Giles "
	                           "and the MAME contributors are the foundation of the hardware side: what every instruction does, and the "
	                           "reference the translation is checked against, come from there. Without two decades of "
	                           "their documentation of this board none of this would exist. Licence: BSD-3-Clause.");
	line("historicalsource", "For preserving and publishing the game's source code.");

	head("Libraries and licences");
	line("MAME cores and hardware behaviour", "BSD-3-Clause. Copyright (c) Aaron Giles and the MAME team.");
	line("Dear ImGui 1.91", "MIT licence. Copyright (c) 2014-2025 Omar Cornut. (this launcher)");
	line("miniz", "MIT licence. Copyright (c) 2013-2014 RAD Game Tools and Valve Software, 2010-2014 Rich Geldreich and Tenacious Software LLC. (zip and PNG)");
	line("volk", "MIT licence. Copyright (c) 2018-2025 Arseny Kapoulkine. (Vulkan loader)");
	line("Vulkan headers", "Apache-2.0 OR MIT. Copyright (c) The Khronos Group Inc.");
	line("Windows APIs", "OpenGL, Vulkan, WASAPI, DirectInput 8 and XInput as shipped with Windows and the graphics driver.");
	ImGui::Spacing();
	ImGui::TextDisabled("The full licence texts are in LICENSES.txt next to the program.");
}

// the launcher's pictures are resources of the program (assets/cruisn_launcher.rc)
// A game's own logo (12 December 2026: Cruis'n World's and Off Road Challenge's beside Cruis'n USA's, from the user;
// Cruis'n Exotica's, its loading picture and its icon from the user on 14 December 2026)
const char *game_logo(int game)
{
	return game == kGameExotica ? "EXOTICA_LOGO" : game == kGameOffroad ? "OFFROAD_LOGO" : game == kGameWorld ? "WORLD_LOGO" : "USA_LOGO";
}

GLuint load_picture(const char *name, int &w, int &h)
{
	HRSRC res = FindResourceA(nullptr, name, MAKEINTRESOURCEA(10));   // RT_RCDATA
	if (!res) return 0;
	HGLOBAL mem = LoadResource(nullptr, res);
	const uint8_t *data = mem ? static_cast<const uint8_t *>(LockResource(mem)) : nullptr;
	std::vector<uint8_t> rgba;
	if (!data || !png_decode_rgba(data, SizeofResource(nullptr, res), w, h, rgba)) return 0;
	GLuint tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);   // GL_CLAMP_TO_EDGE
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
	return tex;
}

// ---- window ----------------------------------------------------------------------------------------------------------

bool *g_launcher_tab = nullptr;   // the launcher's "Tab was pressed", for its window procedure

LRESULT CALLBACK launcher_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	if ((msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR) && wp == VK_TAB && g_launcher_tab) { if (msg == WM_KEYDOWN) *g_launcher_tab = true; return 1; }
	if (ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp)) return 1;
	switch (msg)
	{
	case WM_CLOSE: PostQuitMessage(0); return 0;
	case WM_DESTROY: return 0;
	}
	return DefWindowProcA(h, msg, wp, lp);
}

void apply_style()
{
	ImGuiStyle &st = ImGui::GetStyle();
	ImGui::StyleColorsDark(&st);
	st.WindowRounding = 0; st.FrameRounding = 4; st.GrabRounding = 4; st.TabRounding = 4; st.ChildRounding = 4;
	st.FramePadding = ImVec2(8, 5); st.ItemSpacing = ImVec2(8, 7);
	ImVec4 *c = st.Colors;
	c[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.10f, 0.12f, 0);       // the root window: the picture behind it shows
	c[ImGuiCol_ChildBg] = ImVec4(0.09f, 0.10f, 0.13f, 0.80f);    // the panels: see-through
	c[ImGuiCol_PopupBg] = ImVec4(0.09f, 0.10f, 0.12f, 0.97f);
	c[ImGuiCol_Border] = ImVec4(0.45f, 0.55f, 0.75f, 0.35f);
	c[ImGuiCol_Button] = ImVec4(0.20f, 0.24f, 0.32f, 1);
	c[ImGuiCol_ButtonHovered] = ImVec4(0.27f, 0.36f, 0.52f, 1);
	c[ImGuiCol_ButtonActive] = ImVec4(0.33f, 0.46f, 0.70f, 1);
	c[ImGuiCol_Header] = ImVec4(0.22f, 0.30f, 0.45f, 1);
	c[ImGuiCol_HeaderHovered] = ImVec4(0.28f, 0.38f, 0.56f, 1);
	c[ImGuiCol_FrameBg] = ImVec4(0.15f, 0.17f, 0.21f, 0.90f);
	c[ImGuiCol_TableRowBg] = ImVec4(0.10f, 0.11f, 0.14f, 0.55f);
	c[ImGuiCol_TableRowBgAlt] = ImVec4(0.16f, 0.18f, 0.22f, 0.55f);
	c[ImGuiCol_CheckMark] = ImVec4(0.45f, 0.75f, 1.0f, 1);
	c[ImGuiCol_SliderGrab] = ImVec4(0.40f, 0.65f, 0.95f, 1);
	c[ImGuiCol_PlotHistogram] = ImVec4(0.30f, 0.60f, 0.95f, 1);
}

// Keyboard and pad operation. ImGui's own navigation does the work (arrow keys / d-pad move, accept activates, back
// cancels); it is fed here from the game's input layer, so that every device's hat counts and accept / back are the bound
// actions. Call before ImGui::NewFrame. Returns true when "back" was pressed with nothing open that it would close.
bool feed_nav(Launcher &L)
{
	ImGuiIO &io = ImGui::GetIO();
	Controls::MenuNav n;
	if (L.cap == Launcher::Cap::None) n = L.ctl.menu_nav();      // (while a button is being learnt it belongs to that)
	if (io.WantTextInput) n.accept = n.back = false;             // typing: Enter and Backspace are the text field's
	io.AddKeyEvent(ImGuiKey_GamepadDpadUp, n.up);
	io.AddKeyEvent(ImGuiKey_GamepadDpadDown, n.down);
	io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, n.left);
	io.AddKeyEvent(ImGuiKey_GamepadDpadRight, n.right);
	io.AddKeyEvent(ImGuiKey_GamepadFaceDown, n.accept);
	io.AddKeyEvent(ImGuiKey_GamepadFaceRight, n.back);
	const bool esc = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 && GetForegroundWindow() == GetActiveWindow();
	const bool back = n.back || esc;
	const bool edge = back && !L.back_held;
	L.back_held = back;
	if (L.tab) { L.tab = false; if (L.cap == Launcher::Cap::None) L.focus_req = L.page_focused ? 1 : 2; }
	if (!edge || L.busy || L.cap != Launcher::Cap::None) return false;
	if (L.page_focused) { L.focus_req = 1; return false; }      // from the page back to the list
	return true;                                                 // from the list: out of the menu
}

void load_font(float scale)
{
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
	io.BackendFlags |= ImGuiBackendFlags_HasGamepad;            // (fed by feed_nav, not by the backend's own XInput code)
	if (FILE *f = std::fopen("C:/Windows/Fonts/segoeui.ttf", "rb")) { std::fclose(f); io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 16.0f * scale); }
	else { ImFontConfig fc; fc.SizePixels = 15.0f * scale; io.Fonts->AddFontDefault(&fc); }
}

void choose_game(Launcher &L, int game, HWND hwnd)
{
	const bool world = game == kGameWorld, offroad = game == kGameOffroad, exotica = game == kGameExotica;
	std::string &path = exotica ? L.s.rom_exotica : offroad ? L.s.rom_offroad : world ? L.s.rom_world : L.s.rom_usa;
	if (path.empty() || GetFileAttributesA(exe_relative(path).c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		// (the game's set is not in the ROM folder: another folder, or back to the Home page)
		std::string pth = exe_relative(L.s.rom_folder);
		const std::string title = std::string("Choose the folder with ") + Settings::rom_zip_name(game);
		if (browse_folder(hwnd, pth, title.c_str())) { L.s.rom_folder = pth; L.s.resolve_roms(); L.dirty = true; }
		if (GetFileAttributesA(exe_relative(path).c_str()) == INVALID_FILE_ATTRIBUTES)
		{
			L.page = P_HOME;
			L.status = std::string(Settings::rom_zip_name(game)) + " is not in the ROM folder.";
			return;
		}
	}
	L.s.rom = path;
	L.s.version = exotica ? L.s.version_exotica : offroad ? L.s.version_offroad : world ? L.s.version_world : L.s.version_usa;
	L.s.nvram = default_nvram_for_version(L.s.version);
	// (Cruis'n Exotica keeps its save as a folder of the board's memories and makes it itself: main_zeus2_win.cpp)
	if (exotica) { L.play = true; return; }
	if (!prepare_version_nvram(L.s, L.s.version, exe_relative(L.s.nvram)))
	{
		L.status = "Could not prepare this version's save in nvram/.";
		return;
	}
	L.play = true;
}

// the navigation column and the page beside it: the launcher's window and the game's pause menu
void draw_ui(Launcher &L, float scale, GLuint logo, int logo_w, int logo_h, HWND hwnd)
{
	if (!L.in_game) room_tick(L, hwnd);
	// The launcher's logo stands above the list of pages, on the backdrop itself (a picture with transparency: no panel
	// behind it). In the game's menu it stays inside the list's panel.
	const bool logo_above = logo && !L.in_game;
	ImGui::BeginGroup();
	if (logo_above)
	{
		const float lw = 250 * scale, lh = lw * float(logo_h) / float(logo_w);
		ImGui::Image(ImTextureID(intptr_t(logo)), ImVec2(lw, lh));
	}
	ImGui::BeginChild("nav", ImVec2(250 * scale, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
	if (L.focus_req == 1) { ImGui::SetWindowFocus(); ImGui::SetNavCursorVisible(true); }
	L.nav_focused = ImGui::IsWindowFocused();
	if (logo_above) {}
	else if (logo)
	{
		const float lw = ImGui::GetContentRegionAvail().x * 0.86f, lh = lw * float(logo_h) / float(logo_w);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - lw) * 0.5f);
		ImGui::Image(ImTextureID(intptr_t(logo)), ImVec2(lw, lh));
	}
	else ImGui::TextDisabled("%s", game_of_version(L.s.version) == kGameExotica ? "CRUIS'N EXOTICA" : game_of_version(L.s.version) == kGameOffroad ? "OFF ROAD CHALLENGE" : L.s.version.rfind("world-", 0) == 0 ? "CRUIS'N WORLD" : "CRUIS'N USA");
	if (!logo_above) ImGui::Separator();
	for (int i = 0; i < P_COUNT; i++)
	{
		if (L.in_game && (i == P_HOME || i == P_GAME || i == P_NETWORK)) continue;
		if (L.focus_req == 1 && L.page == i) ImGui::SetKeyboardFocusHere();
		if (ImGui::Selectable(kPageNames[i], L.page == i, 0, ImVec2(0, 30 * scale))) { L.page = Page(i); if (!ImGui::IsMouseReleased(0)) L.focus_req = 2; }
		// moving through the list with the keys or the pad shows each page as it is passed; accept goes into it
		if (L.focus_req == 0 && ImGui::IsItemFocused() && !ImGui::IsMouseDown(0) && L.page != i) L.page = Page(i);
	}
	// the buttons at the bottom: three games / SAVE / QUIT, in the game CONTINUE / SAVE / RETURN TO ATTRACT / EXIT GAME
	const int nb = L.in_game ? 4 : 6;
	const float bh = 36 * scale, gap = ImGui::GetStyle().ItemSpacing.y;
	ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - nb * (bh + gap) - 2 * ImGui::GetTextLineHeightWithSpacing() - ImGui::GetStyle().WindowPadding.y));
	if (L.dirty) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "unsaved changes");
	else if (!L.status.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextDisabled("%s", L.status.c_str()); ImGui::PopTextWrapPos(); }
	else ImGui::TextUnformatted("");
	ImGui::SetCursorPosY(ImGui::GetWindowHeight() - nb * (bh + gap) - ImGui::GetStyle().WindowPadding.y);
	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.45f, 0.26f, 1));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.58f, 0.33f, 1));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.24f, 0.70f, 0.40f, 1));
	if (L.in_game)
	{
		if (ImGui::Button("CONTINUE", ImVec2(-1, bh))) L.game_action = 1;
	}
	else
	{
		if (ImGui::Button("Play USA", ImVec2(-1, bh))) choose_game(L, kGameUsa, hwnd);
		if (ImGui::Button("Play World", ImVec2(-1, bh))) choose_game(L, kGameWorld, hwnd);
		if (ImGui::Button("Play Off Road", ImVec2(-1, bh))) choose_game(L, kGameOffroad, hwnd);
		if (ImGui::Button("Play Exotica", ImVec2(-1, bh))) choose_game(L, kGameExotica, hwnd);
	}
	ImGui::PopStyleColor(3);
	if (ImGui::Button("SAVE", ImVec2(-1, bh)))
	{
		L.dirty = false;
		if (!L.in_game) nv_save(L);
		L.status = L.s.save(L.ini_path) ? "Saved." : "Saving failed.";
	}
	if (L.in_game)
	{
		if (ImGui::Button("RETURN TO ATTRACT", ImVec2(-1, bh))) L.game_action = 2;
		if (ImGui::Button("EXIT GAME", ImVec2(-1, bh))) L.game_action = 3;
	}
	else if (ImGui::Button("QUIT", ImVec2(-1, bh))) L.quit = true;
	ImGui::EndChild();
	ImGui::EndGroup();
	ImGui::SameLine();
	ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
	if (L.focus_req == 2) { ImGui::SetWindowFocus(); ImGui::SetNavCursorVisible(true); }
	L.page_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
	if (L.in_game && L.page == P_VIDEO)
		ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "Renderer, monitor, aspect ratio, draw distance, display sync and textures: from the next start. The rest applies at once.");
	switch (L.page)
	{
	case P_HOME: page_home(L); break;
	case P_VIDEO: page_video(L); break;
	case P_AUDIO: page_audio(L); break;
	case P_CONTROLS: page_controls(L); break;
	case P_GAME: page_game(L); break;
	case P_DIP: page_dip(L); break;
	case P_OUTPUTS: page_outputs(L); break;
	case P_NETWORK: page_network(L); break;
	case P_ABOUT: page_about(L); break;
	default: break;
	}
	ImGui::EndChild();
	L.focus_req = 0;
	L.busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::IsAnyItemActive();
}

} // namespace

// ---- the pause menu of the running game -----------------------------------------------------------------------------

struct GameMenu::Impl
{
	Launcher L;
	HWND hwnd = nullptr;
	float scale = 1.0f;
	GLuint logo = 0;
	int logo_w = 0, logo_h = 0;
	Impl(Settings &s, const std::string &ini, InputHub &hub, Controls &ctl) : L(s, ini, hub, ctl) {}
};

bool GameMenu::init(void *hwnd_, Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls)
{
	if (m_impl) return true;
	HWND hwnd = static_cast<HWND>(hwnd_);
	// the scaling of the monitor the game is on (a TV next to the desktop monitor often has a different one)
	UINT dpi = 96;
	using DpiForWindow = UINT(WINAPI *)(HWND);
	if (auto dfw = reinterpret_cast<DpiForWindow>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow"))) dpi = dfw(hwnd);
	else if (HDC dc = GetDC(nullptr)) { dpi = UINT(GetDeviceCaps(dc, LOGPIXELSX)); ReleaseDC(nullptr, dc); }
	if (dpi < 48) dpi = 96;
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	m_impl = new Impl(settings, ini_path, hub, controls);
	m_impl->hwnd = hwnd;
	m_impl->scale = float(dpi) / 96.0f;
	load_font(m_impl->scale);
	apply_style();
	ImGui::GetStyle().ScaleAllSizes(m_impl->scale);
	if (!ImGui_ImplWin32_Init(hwnd) || !ImGui_ImplOpenGL3_Init("#version 330 core"))
	{
		ImGui::DestroyContext();
		delete m_impl; m_impl = nullptr;
		return false;
	}
	// (the menu over the game: the logo of the game that runs)
	m_impl->logo = load_picture(game_logo(game_of_version(settings.version)), m_impl->logo_w, m_impl->logo_h);
	m_impl->L.in_game = true;
	m_impl->L.page = P_VIDEO;
	return true;
}

void GameMenu::shutdown()
{
	if (!m_impl) return;
	if (m_impl->logo) glDeleteTextures(1, &m_impl->logo);
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
	delete m_impl; m_impl = nullptr;
	m_open = false;
}

void GameMenu::open()
{
	if (!m_impl) return;
	m_open = true;
	m_impl->L.game_action = 0;
	m_impl->L.status.clear();
	m_impl->L.focus_req = 1;          // the list of pages has the focus: the menu can be worked without the mouse
	m_impl->L.back_held = true;       // (a back button that is down while the menu opens has to come up first)
}

void GameMenu::close()
{
	if (!m_impl || !m_open) return;
	m_open = false;
	end_capture(m_impl->L);
	m_impl->L.s.video.renderer = m_impl->L.pending_renderer;
	if (m_impl->L.dirty) { m_impl->L.s.save(m_impl->L.ini_path); m_impl->L.dirty = false; }
}

bool GameMenu::capturing() const { return m_impl && m_impl->L.cap != Launcher::Cap::None; }

bool GameMenu::message(void *hwnd, unsigned msg, unsigned long long wp, long long lp)
{
	if (!m_impl || !m_open) return false;
	// Tab jumps between the list of pages and the page (ImGui would walk through the fields with it)
	if ((msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR) && wp == VK_TAB) { if (msg == WM_KEYDOWN) m_impl->L.tab = true; return true; }
	return ImGui_ImplWin32_WndProcHandler(static_cast<HWND>(hwnd), msg, WPARAM(wp), LPARAM(lp)) != 0;
}

GameMenu::Action GameMenu::frame()
{
	if (!m_impl || !m_open) return Action::None;
	Launcher &L = m_impl->L;
	L.hub.tick();
	if (feed_nav(L)) L.game_action = 1;        // back, with the focus on the list of pages: continue the game
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	ImGuiViewport *vp = ImGui::GetMainViewport();
	// the game's picture stays behind the menu, darkened; the menu itself is as large as the launcher's window
	ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(6, 8, 12, 150));
	const ImVec2 size(std::min(vp->Size.x, 1240.0f * m_impl->scale), std::min(vp->Size.y, 840.0f * m_impl->scale));
	ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + (vp->Size.x - size.x) * 0.5f, vp->Pos.y + (vp->Size.y - size.y) * 0.5f));
	ImGui::SetNextWindowSize(size);
	ImGui::Begin("##game_menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	draw_ui(L, m_impl->scale, m_impl->logo, m_impl->logo_w, m_impl->logo_h, m_impl->hwnd);
	ImGui::End();
	ImGui::Render();
	const int a = L.game_action;
	L.game_action = 0;
	return a == 1 ? Action::Continue : a == 2 ? Action::Attract : a == 3 ? Action::Exit : Action::None;
}

void GameMenu::render()
{
	if (!m_impl || !m_open) return;
	if (ImDrawData *dd = ImGui::GetDrawData()) ImGui_ImplOpenGL3_RenderDrawData(dd);
}

bool browse_rom(void *owner_hwnd, std::string &path)
{
	char file[MAX_PATH] = {};
	std::snprintf(file, sizeof(file), "%s", path.c_str());
	for (char &ch : file) if (ch == '/') ch = '\\';
	OPENFILENAMEA ofn{};
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = static_cast<HWND>(owner_hwnd);
	ofn.lpstrFilter = "ROM sets (crusnusa.zip; crusnwld.zip; offroadc.zip)\0crusnusa.zip;crusnwld.zip;offroadc.zip\0Zip files (*.zip)\0*.zip\0All files\0*.*\0";
	ofn.lpstrFile = file;
	ofn.nMaxFile = sizeof(file);
	ofn.lpstrTitle = "Choose a Cruis'n USA, Cruis'n World or Off Road Challenge ROM zip";
	ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	if (!GetOpenFileNameA(&ofn))
	{
		// a path that does not exist any more makes the dialog refuse to open: try again without it
		if (CommDlgExtendedError() == 0 || file[0] == 0) return false;
		file[0] = 0;
		if (!GetOpenFileNameA(&ofn)) return false;
	}
	path = file;
	return true;
}

bool browse_folder(void *owner_hwnd, std::string &path, const char *title)
{
	// (the shell's folder dialog; a path it is given is where it opens)
	struct Start { static int CALLBACK at(HWND h, UINT msg, LPARAM, LPARAM data) { if (msg == BFFM_INITIALIZED && data) SendMessageA(h, BFFM_SETSELECTIONA, TRUE, data); return 0; } };
	char start[MAX_PATH] = {};
	std::snprintf(start, sizeof(start), "%s", path.c_str());
	for (char &ch : start) if (ch == '/') ch = '\\';
	BROWSEINFOA bi{};
	bi.hwndOwner = static_cast<HWND>(owner_hwnd);
	bi.lpszTitle = title;
	bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON;
	bi.lpfn = &Start::at;
	bi.lParam = GetFileAttributesA(start) != INVALID_FILE_ATTRIBUTES ? reinterpret_cast<LPARAM>(start) : 0;
	PIDLIST_ABSOLUTE chosen = SHBrowseForFolderA(&bi);
	if (!chosen) return false;
	char folder[MAX_PATH] = {};
	const bool ok = SHGetPathFromIDListA(chosen, folder) != FALSE;
	CoTaskMemFree(chosen);
	if (!ok || !folder[0]) return false;
	path = folder;
	return true;
}

static int run_window(Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls, bool in_game,
	const std::string &test_action = {}, HWND owner = nullptr, const std::string &test_shot = {},
	const PauseBackdrop *game_backdrop = nullptr)
{
	// (the process is made DPI aware per monitor at the start of WinMain)
	HINSTANCE hi = GetModuleHandle(nullptr);
	WNDCLASSA wc{};
	wc.lpfnWndProc = launcher_proc;
	wc.hInstance = hi;
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1 + g_app_kind));   // (assets/cruisn_launcher.rc)
	if (!wc.hIcon) wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
	wc.lpszClassName = "CruisnLauncher";
	wc.hbrBackground = nullptr;
	RegisterClassA(&wc);
	UINT dpi = 96;
	bool owner_dpi = false;
	using DpiForWindow = UINT(WINAPI *)(HWND);
	if (owner)
		if (auto get_dpi = reinterpret_cast<DpiForWindow>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow")))
			{ dpi = get_dpi(owner); owner_dpi = true; }
	if (!owner_dpi)
		if (HDC dc = GetDC(nullptr)) { dpi = UINT(GetDeviceCaps(dc, LOGPIXELSX)); ReleaseDC(nullptr, dc); }
	float scale = float(dpi) / 96.0f;
	int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
	RECT r{0, 0, LONG(1120 * scale), LONG(760 * scale)};
	const DWORD style = in_game ? WS_POPUP : WS_OVERLAPPEDWINDOW;
	if (in_game && owner)
	{
		RECT client{}; GetClientRect(owner, &client);
		POINT top_left{0, 0}; ClientToScreen(owner, &top_left);
		const int ow = client.right - client.left, oh = client.bottom - client.top;
		r.right = std::max(1, ow); r.bottom = std::max(1, oh);
		x = top_left.x; y = top_left.y;
	}
	else AdjustWindowRect(&r, style, FALSE);
	HWND hwnd = CreateWindowA("CruisnLauncher", in_game ? "MidV Recomp - Paused" : "MidV Recomp Launcher", style | WS_VISIBLE, x, y,
	                          r.right - r.left, r.bottom - r.top, owner, nullptr, hi, nullptr);
	SetForegroundWindow(hwnd);
	HDC dc = GetDC(hwnd);
	PIXELFORMATDESCRIPTOR pfd{};
	pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
	pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32;
	SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
	HGLRC rc = wglCreateContext(dc);
	wglMakeCurrent(dc, rc);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	load_font(scale);
	apply_style();
	ImGui::GetStyle().ScaleAllSizes(scale);
	ImGui_ImplWin32_Init(hwnd);
	ImGui_ImplOpenGL3_Init("#version 130");

	if (!in_game) { hub.shutdown(); hub.init(hwnd, settings.controls.ignore_devices, settings.controls.allow_duplicate_devices); }

	int logo_w = 0, logo_h = 0, bg_w = 0, bg_h = 0;
	// (in a game: that game's logo; Home: the game's whose starter started the program, else the launcher's)
	const char *logo_name = in_game ? game_logo(game_of_version(settings.version)) :
	                        g_app_kind == 4 ? game_logo(kGameExotica) : g_app_kind == 3 ? game_logo(kGameOffroad) : g_app_kind == 2 ? game_logo(kGameWorld) : g_app_kind == 1 ? game_logo(kGameUsa) : "LOGO";
	const GLuint logo = load_picture(logo_name, logo_w, logo_h);
	// (the launcher's own backdrop; BACKGROUND is the loading picture of the game the program belongs to)
	GLuint backdrop = in_game ? 0 : load_picture("LAUNCHER_BACKGROUND", bg_w, bg_h);
	if (!in_game && !backdrop) backdrop = load_picture("BACKGROUND", bg_w, bg_h);
	GLuint game_tex = 0;
	if (in_game && game_backdrop && game_backdrop->width > 0 && game_backdrop->height > 0 && !game_backdrop->rgba.empty())
	{
		glGenTextures(1, &game_tex);
		glBindTexture(GL_TEXTURE_2D, game_tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, game_backdrop->width, game_backdrop->height, 0,
			GL_RGBA, GL_UNSIGNED_BYTE, game_backdrop->rgba.data());
	}

	Launcher L(settings, ini_path, hub, controls);
	L.in_game = in_game;
	if (in_game) L.page = P_VIDEO;
	if (in_game && test_action == "controls") L.page = P_CONTROLS;   // (test: --pause-do controls shows that page, then exits)
	if (const char *pg = std::getenv("CRUISN_PAGE")) L.page = Page(std::clamp(std::atoi(pg), 0, int(P_COUNT) - 1));      // testing aid
	if (const char *tb = std::getenv("CRUISN_TAB")) L.ctl_tab = std::atoi(tb);
	MachineInputs scratch;
	g_launcher_tab = &L.tab;
	bool running = true;
	int test_frames = 0;
	while (running && !L.quit && !L.play && !L.game_action)
	{
		MSG msg;
		while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE))
		{
			if (msg.message == WM_QUIT) { running = false; L.quit = true; }
			TranslateMessage(&msg);
			DispatchMessageA(&msg);
		}
		controls.update(scratch, GetForegroundWindow() == hwnd);
		hub.tick();
		feed_nav(L);

		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();
		ImGuiViewport *vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(vp->Pos);
		ImGui::SetNextWindowSize(vp->Size);
		ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

		if (backdrop)
		{
			// the picture covers the window (cropped, never stretched)
			const float wa = vp->Size.x / vp->Size.y, pa = float(bg_w) / float(bg_h);
			ImVec2 uv0(0, 0), uv1(1, 1);
			if (wa > pa) { const float k = pa / wa; uv0.y = (1 - k) * 0.5f; uv1.y = 1 - uv0.y; }
			else { const float k = wa / pa; uv0.x = (1 - k) * 0.5f; uv1.x = 1 - uv0.x; }
			ImGui::GetBackgroundDrawList()->AddImage(ImTextureID(intptr_t(backdrop)), vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), uv0, uv1);
		}

		if (in_game)
		{
			if (game_tex)
			{
				const float image_aspect = float(game_backdrop->width) / game_backdrop->height;
				const float full_w = vp->Size.x, full_h = vp->Size.y;
				const float shown_w = std::min(full_w, full_h * image_aspect), shown_h = std::min(full_h, full_w / image_aspect);
				const ImVec2 a(vp->Pos.x + (full_w - shown_w) * 0.5f, vp->Pos.y + (full_h - shown_h) * 0.5f);
				ImGui::GetBackgroundDrawList()->AddImage(ImTextureID(intptr_t(game_tex)), a, ImVec2(a.x + shown_w, a.y + shown_h));
			}
			ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(6, 8, 12, 150));
			const ImVec2 size(std::min(vp->Size.x, 1120.0f * scale), std::min(vp->Size.y, 760.0f * scale));
			ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + (vp->Size.x - size.x) * 0.5f, vp->Pos.y + (vp->Size.y - size.y) * 0.5f));
			ImGui::SetNextWindowSize(size);
			ImGui::Begin("##pause_panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
			draw_ui(L, scale, logo, logo_w, logo_h, hwnd);
			ImGui::End();
		}
		else draw_ui(L, scale, logo, logo_w, logo_h, hwnd);
		if (in_game && !test_action.empty() && ++test_frames == 120)
			L.game_action = test_action == "attract" ? 2 : test_action == "exit" || test_action == "controls" ? 3 : 1;
		ImGui::End();

		ImGui::Render();
		RECT cr;
		GetClientRect(hwnd, &cr);
		glViewport(0, 0, cr.right, cr.bottom);
		glClearColor(0.09f, 0.10f, 0.12f, 1);
		glClear(GL_COLOR_BUFFER_BIT);
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
		if (in_game && test_frames == 20 && !test_shot.empty())
		{
			std::vector<uint8_t> pixels(size_t(cr.right) * cr.bottom * 4), flipped(pixels.size());
			glReadPixels(0, 0, cr.right, cr.bottom, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
			for (int row = 0; row < cr.bottom; row++)
				std::memcpy(flipped.data() + size_t(row) * cr.right * 4,
					pixels.data() + size_t(cr.bottom - 1 - row) * cr.right * 4, size_t(cr.right) * 4);
			png_write_rgba(test_shot, cr.right, cr.bottom, flipped.data());
		}
		SwapBuffers(dc);
		Sleep(8);
	}

	g_launcher_tab = nullptr;
	if (!in_game) nv_save(L);
	else settings.video.renderer = L.pending_renderer;
	if (L.dirty || L.play) L.s.save(L.ini_path);
	if (logo) glDeleteTextures(1, &logo);
	if (backdrop) glDeleteTextures(1, &backdrop);
	if (game_tex) glDeleteTextures(1, &game_tex);
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
	wglMakeCurrent(nullptr, nullptr);
	wglDeleteContext(rc);
	ReleaseDC(hwnd, dc);
	DestroyWindow(hwnd);
	UnregisterClassA("CruisnLauncher", hi);
	return in_game ? (L.game_action ? L.game_action : 1) : (L.play ? 1 : 0);
}

LauncherResult launcher_run(Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls)
{
	return run_window(settings, ini_path, hub, controls, false) ? LauncherResult::Play : LauncherResult::Quit;
}

GameMenu::Action pause_window_run(void *owner_hwnd, Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls,
	const PauseBackdrop &backdrop, const std::string &test_action, const std::string &test_shot)
{
	const int action = run_window(settings, ini_path, hub, controls, true, test_action, static_cast<HWND>(owner_hwnd), test_shot, &backdrop);
	return action == 2 ? GameMenu::Action::Attract : action == 3 ? GameMenu::Action::Exit : GameMenu::Action::Continue;
}

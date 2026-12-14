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
#include <functional>
#include <map>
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
#include "../video/bezel.h"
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
	bool settings_wargods = false;   // (...War Gods; then the other two are false)
	bool settings_exotica = false;   // (...Cruis'n Exotica; then the other three are false)
	Renderer pending_renderer = Renderer::OpenGL;
	std::string status;

	// game settings (the save file's adjustments)
	std::vector<uint32_t> nv;
	bool nv_loaded = false, nv_dirty = false, nv_from_default = false;

	// controls page
	int ctl_tab = 0;
	bool ctl_wargods = false;    // the bindings shown: War Gods' (its players' joysticks and buttons) or the racing games'
	bool analog_shown = false;   // the Analog page was drawn last frame: the sticks do not move the menu
	int selected_device = 0;
	char ignore_buf[256] = {};

	// the bezels (Video page): the files of the folder, looked at again every two seconds, and a small picture of each one
	// chosen, with the shape of its screen (made when first shown; freed with the launcher's OpenGL context: bezel_free)
	struct BezelThumb { unsigned tex = 0; int w = 0, h = 0; float aspect = 0; std::string err; uint64_t stamp = 0; };
	std::vector<std::string> bezel_list;
	double bezel_listed = -100;
	std::map<std::string, BezelThumb> bezel_thumbs;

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
		settings_wargods = game_of_version(s.version) == kGameWarGods;
		settings_exotica = game_of_version(s.version) == kGameExotica;
		ctl_wargods = settings_wargods;
		pending_renderer = s.video.renderer;
		std::snprintf(ignore_buf, sizeof(ignore_buf), "%s", s.controls.ignore_devices.c_str());
	}
};

void nv_save(struct Launcher &L);
void prepare_selected_nvram(Launcher &L);

void game_selector(Launcher &L)
{
	if (L.in_game) return;
	if (ImGui::RadioButton("Cruis'n USA", !L.settings_world && !L.settings_offroad && !L.settings_wargods && !L.settings_exotica))
	{
		nv_save(L); L.settings_world = false; L.settings_offroad = false; L.settings_wargods = false; L.settings_exotica = false; L.nv_loaded = false; prepare_selected_nvram(L);
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("Cruis'n World", L.settings_world))
	{
		nv_save(L); L.settings_world = true; L.settings_offroad = false; L.settings_wargods = false; L.settings_exotica = false; L.nv_loaded = false; prepare_selected_nvram(L);
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("Off Road Challenge", L.settings_offroad))
	{
		nv_save(L); L.settings_world = false; L.settings_offroad = true; L.settings_wargods = false; L.settings_exotica = false; L.nv_loaded = false; prepare_selected_nvram(L);
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("War Gods", L.settings_wargods))
	{
		nv_save(L); L.settings_world = false; L.settings_offroad = false; L.settings_wargods = true; L.settings_exotica = false; L.nv_loaded = false;
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("Cruis'n Exotica", L.settings_exotica))
	{
		nv_save(L); L.settings_world = false; L.settings_offroad = false; L.settings_wargods = false; L.settings_exotica = true; L.nv_loaded = false;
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

// The frame pacing's switches side by side (the user, 12 December 2026: what each combination of display sync and VSync
// does, short): a line with a "(?)" whose tooltip is a table.
void pacing_help()
{
	ImGui::TextDisabled("Display sync and VSync together");
	ImGui::SameLine();
	ImGui::TextDisabled("(?)");
	if (!ImGui::IsItemHovered() || !ImGui::BeginTooltip()) return;
	ImGui::TextUnformatted("VSync decides WHEN a picture is shown (at the display's refresh, never in the middle of one).\n"
	                       "Display sync decides HOW FAST the game runs (one game frame per refresh).");
	ImGui::Spacing();
	if (ImGui::BeginTable("pacing", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
	{
		ImGui::TableSetupColumn("Switches");
		ImGui::TableSetupColumn("Game speed");
		ImGui::TableSetupColumn("Picture");
		ImGui::TableHeadersRow();
		const char *const rows[][3] = {
			{"Both off", "the cabinet's (57.9 pictures a second)", "tearing: a picture torn across where a new one starts"},
			{"VSync on", "the cabinet's", "no tearing, but about twice a second a picture stays for two\nrefreshes (60 Hz display): a short judder"},
			{"Display sync on\n(turns VSync on: the same\nas both on)", "the display's: 3.6 % faster on 60 Hz,\nthe music with it", "the smoothest: every picture equally long, no tearing"},
		};
		for (const auto &r : rows)
		{
			ImGui::TableNextRow();
			for (int c = 0; c < 3; c++) { ImGui::TableSetColumnIndex(c); ImGui::TextUnformatted(r[c]); }
		}
		ImGui::EndTable();
	}
	ImGui::Spacing();
	ImGui::TextUnformatted("Display sync is used on displays near a multiple of 57.9 Hz (60, 120, 175 Hz ...);\n"
	                       "on others the game keeps the cabinet's speed.");
	ImGui::EndTooltip();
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

// War Gods' hard disk image, where the machine looks for it (machine/wargods.cpp): the folder "wargods" beside the zip, or
// beside the zip itself
bool wargods_disk_there(const std::string &zip)
{
	const std::string z = exe_relative(zip);
	const size_t slash = z.find_last_of("/\\");
	const std::string dir = slash == std::string::npos ? "" : z.substr(0, slash + 1);
	for (const std::string &p : {dir + "wargods/wargods_11-07-1996.chd", dir + "wargods_11-07-1996.chd"})
		if (GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
	return false;
}

void page_home(Launcher &L)
{
	ImGui::TextWrapped("MidV Recomp - the original programs of Midway's V-Unit games (Cruis'n USA, Cruis'n World, Off Road Challenge, War Gods), recompiled from the ROMs. "
	                   "Everything configured here is written to midvunit.ini next to the program.");
	ImGui::Spacing();
	// One folder for the ROM sets of all four games: "roms" beside the programs, or any other one.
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
			if (browse_folder(GetActiveWindow(), pth, "Choose the folder with crusnusa.zip, crusnwld.zip, offroadc.zip, wargods.zip and War Gods' disk folder wargods (wargods_11-07-1996.chd)")) { L.s.rom_folder = pth; L.s.resolve_roms(); L.dirty = true; }
		}
		help("The folder that holds the games' ROM sets as MAME names them: crusnusa.zip, crusnwld.zip, offroadc.zip (merged, non-merged or split sets), "
		     "wargods.zip with War Gods' hard disk image in the folder wargods beside it (wargods/wargods_11-07-1996.chd, as MAME keeps it). "
		     "\"roms\" is a folder of that name beside the programs; any other folder can be chosen. A game whose set is missing cannot be started.");
		static const char *const game_names[] = {"Cruis'n USA", "Cruis'n World", "Off Road Challenge", "War Gods", "Cruis'n Exotica"};
		for (int game = 0; game < 5; game++)
		{
			const std::string &path = game == kGameExotica ? L.s.rom_exotica : game == kGameWarGods ? L.s.rom_wargods : game == 2 ? L.s.rom_offroad : game == 1 ? L.s.rom_world : L.s.rom_usa;
			const bool there = GetFileAttributesA(exe_relative(path).c_str()) != INVALID_FILE_ATTRIBUTES;
			const char *zip = Settings::rom_zip_name(game);
			if (!there && game == kGameWarGods)
				ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), wargods_disk_there(L.s.rom_wargods) ? "%s: its disk is here, but not %s" : "%s: neither %s nor its disk wargods/wargods_11-07-1996.chd is in this folder",
				                   game_names[game], zip);
			else if (!there) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s: %s is not in this folder", game_names[game], zip);
			else if (game == kGameWarGods && !wargods_disk_there(L.s.rom_wargods))
				ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s: %s found, but not its disk wargods/wargods_11-07-1996.chd", game_names[game], zip);
			else ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "%s: %s found", game_names[game], zip);
		}
	}
	ImGui::SeparatorText("Startup");
	edited(L, ImGui::Checkbox("Hide the power-up tests (loading picture, about two seconds)", &L.s.fast_boot));
	help("The arcade board tests its ROMs, RAM and sound board at every start. On: they run at full speed behind a loading picture until the first attract image. Both games start with pre-calibrated controls.");
	edited(L, ImGui::Checkbox("Show this launcher at startup", &L.s.show_launcher));
	help("Off by default: the game programs start their game. MidV Recomp Launcher always opens here. The game executables start directly when this is off; hold Shift to open the launcher.");

}

// when a file was last written, and its size (0: not there)
uint64_t file_stamp(const std::string &path)
{
	WIN32_FILE_ATTRIBUTE_DATA fa;
	if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fa)) return 0;
	return (uint64_t(fa.ftLastWriteTime.dwHighDateTime) << 32 | fa.ftLastWriteTime.dwLowDateTime) ^ (uint64_t(fa.nFileSizeLow) << 7);
}

// a bezel's small picture (at most 320 pixels wide) and the shape of its screen, made once per file
const Launcher::BezelThumb &bezel_thumb(Launcher &L, const std::string &file)
{
	auto it = L.bezel_thumbs.find(file);
	if (it != L.bezel_thumbs.end()) return it->second;
	Launcher::BezelThumb &t = L.bezel_thumbs[file];
	t.stamp = file_stamp(bezel_path(file));
	Bezel b;
	if (!bezel_load(bezel_path(file), b, &t.err)) return t;
	t.aspect = b.screen_aspect();
	const int k = std::max(1, (b.w + 319) / 320);   // (averaged over k x k pixels)
	t.w = b.w / k; t.h = b.h / k;
	std::vector<uint8_t> px(size_t(t.w) * t.h * 4);
	for (int y = 0; y < t.h; y++)
		for (int x = 0; x < t.w; x++)
			for (int c = 0; c < 4; c++)
			{
				unsigned sum = 0;
				for (int j = 0; j < k; j++)
					for (int i = 0; i < k; i++) sum += b.rgba[(size_t(y * k + j) * b.w + size_t(x * k + i)) * 4 + c];
				px[(size_t(y) * t.w + x) * 4 + c] = uint8_t(sum / unsigned(k * k));
			}
	GLuint tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.w, t.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
	t.tex = tex;
	return t;
}

void bezel_free(Launcher &L)
{
	for (auto &kv : L.bezel_thumbs) if (kv.second.tex) { GLuint t = kv.second.tex; glDeleteTextures(1, &t); }
	L.bezel_thumbs.clear();
}

// One frame per game, chosen from the PNGs in the folder "bezels" (video/bezel.h).
void bezel_section(Launcher &L)
{
	VideoSettings &v = L.s.video;
	ImGui::SeparatorText("Bezel");
	const double now = ImGui::GetTime();
	if (now - L.bezel_listed > 2.0)
	{
		L.bezel_list = bezel_files();
		L.bezel_listed = now;
		// (a file that was changed, replaced or taken away is read again)
		for (auto it = L.bezel_thumbs.begin(); it != L.bezel_thumbs.end();)
		{
			if (file_stamp(bezel_path(it->first)) == it->second.stamp) { ++it; continue; }
			if (it->second.tex) { GLuint t = it->second.tex; glDeleteTextures(1, &t); }
			it = L.bezel_thumbs.erase(it);
		}
	}
	const float picture = v.aspect == AspectMode::Wide169 ? 16.0f / 9.0f : v.aspect == AspectMode::Wide219 ? 21.0f / 9.0f : 4.0f / 3.0f;
	struct Row { const char *game; std::string *file; } rows[5] = {{"Cruis'n USA", &v.bezel_usa}, {"Cruis'n World", &v.bezel_world}, {"Off Road Challenge", &v.bezel_offroad}, {"War Gods", &v.bezel_wargods}, {"Cruis'n Exotica", &v.bezel_exotica}};
	for (const Row &r : rows)
	{
		ImGui::PushID(r.game);
		std::string &file = *r.file;
		ImGui::SetNextItemWidth(300);
		if (ImGui::BeginCombo(r.game, file.empty() ? "None" : file.c_str()))
		{
			if (ImGui::Selectable("None", file.empty())) { file.clear(); L.dirty = true; }
			for (const std::string &f : L.bezel_list)
			{
				const Launcher::BezelThumb &t = bezel_thumb(L, f);
				const std::string label = f + (t.err.empty() ? "   (screen " + bezel_shape(t.aspect) + ")" : "   (not usable)");
				if (ImGui::Selectable(label.c_str(), f == file)) { file = f; L.dirty = true; }
			}
			ImGui::EndCombo();
		}
		if (!file.empty())
		{
			const bool there = std::find(L.bezel_list.begin(), L.bezel_list.end(), file) != L.bezel_list.end();
			const Launcher::BezelThumb *t = there ? &bezel_thumb(L, file) : nullptr;
			if (t && t->tex)
			{
				ImGui::Image(ImTextureID(intptr_t(t->tex)), ImVec2(240.0f, 240.0f * float(t->h) / float(t->w)));
				ImGui::SameLine();
			}
			if (!t) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "The file is not in the bezels folder.");
			else if (!t->err.empty()) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Not usable: %s.", t->err.c_str());
			else if (v.aspect == AspectMode::Stretch) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Not shown: the picture is stretched to the window.");
			else if (!bezel_fits(t->aspect, picture))
				ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Not shown: its screen is %s,\nthe picture %s (aspect ratio above).", bezel_shape(t->aspect).c_str(), bezel_shape(picture).c_str());
			else ImGui::TextDisabled("Screen %s: fits the picture.", bezel_shape(t->aspect).c_str());
		}
		ImGui::PopID();
	}
	help("A frame around the picture where the screen is wider than it - for example the 4:3 picture on a 16:9 display, or 16:9 on a "
	     "21:9 display. A bezel is a PNG with a transparent screen in the middle (as RetroArch overlays and The Bezel Project's pictures "
	     "are); put it in the folder \"bezels\" beside the programs and choose it here for its game. It is scaled so that its screen lies "
	     "on the picture, whatever the display's resolution; what reaches past the window is cut off. Its screen has to have the shape of "
	     "the picture (the aspect ratio above): a 4:3 bezel for 4:3, a 16:9 one for 16:9. In 16:9 and 21:9 the menus' 4:3 picture is "
	     "shown inside it.");
	if (ImGui::Button("Open bezel folder"))
	{
		const std::string d = exe_relative("bezels");
		CreateDirectoryA(d.c_str(), nullptr);
		ShellExecuteA(nullptr, "open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		L.bezel_listed = -100;
	}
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
	ImGui::BeginDisabled(Renderer(r) != Renderer::OpenGL);
	edited(L, ImGui::Checkbox("Move lists beside the picture (War Gods)", &v.move_lists));
	ImGui::EndDisabled();
	help("In a fight of War Gods: the fighter's name and portrait, and his special moves below them - the first player's at the left "
	     "edge, the second player's at the right edge when a person plays him (not the computer). The portraits are taken from the "
	     "selection screen. Needs the OpenGL renderer.");
	ImGui::BeginDisabled(!gpu);
	static const char *const huds[] = {"Centre (4:3)", "Screen edges", "25% towards the edges", "50% towards the edges", "75% towards the edges"};
	int h = int(v.hud);
	if (combo(L, "HUD placement", h, huds)) v.hud = HudPlacement(h);
	ImGui::EndDisabled();
	help("Where the race HUD sits on a wide picture: in the 4:3 centre, or spread towards the left and right edge (left items left, "
	     "right items right, time and rank stay centred). Only has an effect with real widescreen. Takes effect at the next start.");

	bezel_section(L);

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
	pacing_help();
	edited(L, ImGui::Checkbox("Display sync (smoothest, changes the game's speed)", &v.display_sync));
	help("The arcade board draws 57.9 pictures per second, which fits no PC display: with VSync a picture is shown twice about twice a second, "
	     "without VSync the picture tears. Display sync computes exactly one game frame per display refresh instead, so every picture is "
	     "shown equally long. The game then runs at the display's pace: 3.6 % faster on a 60 Hz display (the sound follows). Used when the "
	     "display rate is within 6 % of a multiple of 57.9 Hz (60, 120, 175 Hz ...); otherwise the exact arcade speed is kept. Turns VSync on. "
	     "Off by default and in both presets: the game then runs at its own speed.");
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
		for (const char *game : {"/usa", "/world", "/offroad", "/wargods"})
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

// The analog binding an axis capture fills: "steer", "accel" or "brake"
AxisBinding &axis_target(Launcher &L, const std::string &action)
{
	ControlSettings &c = L.s.controls;
	return action == "steer" ? c.steer : action == "accel" ? c.accel : c.brake;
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
			axis_target(L, L.cap_action) = AxisBinding{};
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
			axis_target(L, L.cap_action) = ab;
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
			ImGui::TableNextColumn(); ImGui::TextUnformatted(d.backend == Backend::XInput ? "XInput" : d.xbox_layout ? "DirectInput, read as an Xbox pad" : "DirectInput");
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
	const bool wg = L.ctl_wargods;
	if (!wg)
	{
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
	}

	ImGui::SeparatorText("Keys and buttons");
	ImGui::TextWrapped("Bind a keyboard key and/or a controller button per action. Controller buttons are tied to the device that "
	                   "pressed them (name + button), so a button on the wheel and the same number on a shifter never mix.");
	if (wg)
		ImGui::TextWrapped("War Gods: the first player also moves with an Xbox or PlayStation pad's left stick. Its keys may be the racing games' keys: "
		                   "each game reads only its own actions.");
	static const char *const shifters[] = {"Buttons (sticky)", "Buttons (toggling)", "Sequential", "H-Pattern"};
	int sm = int(c.shifter);
	if (!wg)
	{
	ImGui::SetNextItemWidth(260);
	if (combo(L, "Shifter type", sm, shifters)) c.shifter = ShifterMode(sm);
	help("Sticky: a gear button keeps that gear until another (or Neutral) is pressed.\n"
	     "Toggling: pressing the engaged gear again returns to neutral.\n"
	     "Sequential: shift up / down buttons or paddles.\n"
	     "H-Pattern: for a real shifter - a gear is engaged only while its button is held, neutral otherwise.");
	ImGui::SameLine();
	ImGui::TextDisabled("  current gear: %s", L.ctl.gear() == 0 ? "N" : std::to_string(L.ctl.gear()).c_str());
	}
	// (War Gods reads the operator's, the menu's and its own group; the racing games every group but War Gods')
	auto for_game = [&](const ActionInfo &a) {
		const std::string g = a.group;
		return g == "Operator" || g == "Menu" || (g == "WarGods") == wg;
	};
	auto visible = [&](const std::string &id) {
		if (wg) return true;
		if (id == "start2") return false;   // (War Gods' second player)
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
			if (!for_game(a) || !visible(a.id)) continue;
			if (std::string(a.group) != group)
			{
				group = a.group;
				ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", std::string(a.group) == "WarGods" ? "War Gods" : a.group);
			}
			ImGui::PushID(a.id);
			ImGui::TableNextRow();
			ImGui::TableNextColumn(); ImGui::TextUnformatted(!wg && std::string(a.id) == "start" ? "Start" : a.label);
			ImGui::TableNextColumn();
			std::string key = key_display_name(c.key[a.id]);
			// a key shared with another action (MAME itself shares Ctrl and Alt) is flagged, not refused
			bool shared = false;
			std::string with;
			if (mame_key_to_vk(c.key[a.id]))
				for (const ActionInfo &o : action_table())
					if (for_game(o) && std::string(o.id) != a.id && c.key[o.id] == c.key[a.id]) { shared = true; with = o.label; break; }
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
	if (wg)
	{
		ImGui::SameLine();
		// War Gods' pad bindings alone (an ini saved before 13 December has the earlier ones), the keyboard and the
		// racing games' bindings untouched
		if (ImGui::Button("Pad: War Gods defaults"))
		{
			for (const ActionInfo &a : action_table())
				if (std::string(a.group) == "WarGods" || std::string(a.id) == "start2") c.pad[a.id] = a.def_pad;
			L.dirty = true;
		}
		help("Player 1 on an Xbox pad (PlayStation pad: square, cross, triangle, circle, R1 / R2, L1 / L2): X high punch, A low punch, Y high kick, B low kick, RB and RT block, LB and LT 3D, "
		     "d-pad and left stick move, the right stick's button the fatality, Home the menu. Only War Gods' pad bindings change.");
	}
	else
	{
		ImGui::SameLine();
		// the racing games' pad bindings alone; steering and pedals stay as they are (unbound, the pad's left stick and
		// triggers drive)
		if (ImGui::Button("Pad: racing defaults"))
		{
			for (const ActionInfo &a : action_table())
			{
				const std::string g = a.group;
				if (g == "Cabinet" || g == "Shifter" || g == "Driving" || g == "Operator" || g == "Menu") c.pad[a.id] = a.def_pad;
			}
			L.dirty = true;
		}
		help("An Xbox pad (PlayStation pad: square, cross, triangle, circle, L1 / R1, L2 / R2): left stick steers, RT accelerates, LT brakes, "
		     "X A Y B gears 1 2 3 4, RB / LB shift up / down (sequential), Back coin, Start start, Home the menu, d-pad up / right / down "
		     "views 1 / 2 / 3, d-pad left the radio. Replaces the racing games' button bindings (a wheel's buttons too). Steering and "
		     "pedals stay: while a wheel or pedals are bound and attached they drive, otherwise the pad's stick and triggers.");
	}
}

// ---- Controls > Analog: steering, accelerator and brake, each with its source, its settings and a graph of its
// response with the input on it live (the user, 12 December 2026: every analog input on the wheel, the accelerator and
// the brake shown, pedals and wheels as well; the stick has its own options on top) ---------------------------------------

// A response graph: the input across (centred: -1..1, else 0..1), the answer up (to +-top); the input marked when live.
void response_graph(const char *id, bool centred, float top, const std::function<float(float)> &f, bool live_on, float live_x,
                    const char *ylabel, const char *xl, const char *xr, const char *empty)
{
	const ImVec2 sz(300, centred ? 170 : 130);
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton(id, sz);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float x0 = p0.x + 2, y0 = p0.y + 2, w = sz.x - 4, h = sz.y - 22;
	const ImU32 grid = ImGui::GetColorU32(ImGuiCol_Border), text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	const ImU32 curve = ImGui::GetColorU32(ImGuiCol_PlotLines), live = ImGui::GetColorU32(ImGuiCol_PlotLinesHovered);
	const float lo = centred ? -1.0f : 0.0f;
	auto pt = [&](float x, float y) {
		const float ys = centred ? (std::clamp(y, -top, top) / top + 1.0f) * 0.5f : std::clamp(y, 0.0f, top) / top;
		return ImVec2(x0 + (x - lo) / (1.0f - lo) * w, y0 + h - ys * h);
	};
	dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), ImGui::GetColorU32(ImGuiCol_FrameBg));
	for (int k = 1; k < 4; k++)
	{
		const float t = centred && k == 2 ? 2.0f : 1.0f;
		dl->AddLine(ImVec2(x0 + w * k / 4, y0), ImVec2(x0 + w * k / 4, y0 + h), grid, t);
		dl->AddLine(ImVec2(x0, y0 + h * k / 4), ImVec2(x0 + w, y0 + h * k / 4), grid, t);
	}
	if (top > 1.0f)
	{   // the full answer at 100 %
		dl->AddLine(pt(lo, 1), pt(1, 1), text);
		if (centred) dl->AddLine(pt(lo, -1), pt(1, -1), text);
	}
	dl->AddLine(pt(lo, lo), pt(1, 1), text);    // straight, for comparison
	ImVec2 prev = pt(lo, f(lo));
	for (int k = 1; k <= 128; k++)
	{
		const float x = lo + (1.0f - lo) * float(k) / 128.0f;
		const ImVec2 q = pt(x, f(x));
		dl->AddLine(prev, q, curve, 2.5f);
		prev = q;
	}
	if (live_on)
	{
		dl->AddLine(ImVec2(pt(live_x, 0).x, y0), ImVec2(pt(live_x, 0).x, y0 + h), live);
		dl->AddCircleFilled(pt(live_x, f(live_x)), 6.0f, live);
	}
	dl->AddText(ImVec2(x0 + 4, y0 + 2), text, ylabel);
	if (!live_on) dl->AddText(ImVec2(x0 + 4, y0 + 18), text, empty);
	dl->AddText(ImVec2(x0, y0 + h + 3), text, xl);
	dl->AddText(ImVec2(x0 + w - ImGui::CalcTextSize(xr).x, y0 + h + 3), text, xr);
}

// A bar with what goes to the game (centred: -1..1, else 0..1), with a text in its middle.
void response_bar(float v, bool centred, const char *l, const char *mid, const char *r)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 b0 = ImGui::GetCursorScreenPos();
	const float bh = 16, bx0 = b0.x + 2, bw = 296, base = centred ? bx0 + bw * 0.5f : bx0;
	const float vx = centred ? base + std::clamp(v, -1.0f, 1.0f) * bw * 0.5f : bx0 + std::clamp(v, 0.0f, 1.0f) * bw;
	const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	ImGui::Dummy(ImVec2(300, bh + 20));
	dl->AddRectFilled(ImVec2(bx0, b0.y), ImVec2(bx0 + bw, b0.y + bh), ImGui::GetColorU32(ImGuiCol_FrameBg));
	dl->AddRectFilled(ImVec2(std::min(base, vx), b0.y + 2), ImVec2(std::max(base, vx), b0.y + bh - 2), ImGui::GetColorU32(ImGuiCol_PlotHistogram));
	if (centred) dl->AddLine(ImVec2(base, b0.y), ImVec2(base, b0.y + bh), ImGui::GetColorU32(ImGuiCol_Border), 2.0f);
	dl->AddLine(ImVec2(vx, b0.y - 2), ImVec2(vx, b0.y + bh + 2), ImGui::GetColorU32(ImGuiCol_PlotLinesHovered), 3.0f);
	dl->AddText(ImVec2(bx0, b0.y + bh + 2), text, l);
	dl->AddText(ImVec2(bx0 + bw * 0.5f - ImGui::CalcTextSize(mid).x * 0.5f, b0.y + bh + 2), text, mid);
	dl->AddText(ImVec2(bx0 + bw - ImGui::CalcTextSize(r).x, b0.y + bh + 2), text, r);
}

// The source line of an analog control: its axis, with the buttons to bind it (as on Bindings) or clear it; nothing
// bound, an Xbox pad's default ('fallback').
void analog_source(Launcher &L, const char *action, const std::string &fallback, bool live)
{
	ImGui::PushID(action);
	AxisBinding &b = axis_target(L, action);
	ImGui::TextDisabled("Source:");
	ImGui::SameLine();
	if (b.bound())
		ImGui::Text("%s%s", L.ctl.axis_label(b).c_str(), L.ctl.binding_device_present(b.device) ? "" : "  - not connected");
	else ImGui::Text("%s", live ? fallback.c_str() : "none (keyboard only)");
	ImGui::SameLine();
	if (ImGui::SmallButton("Bind...")) start_capture(L, Launcher::Cap::Axis, action, true);
	if (b.bound())
	{
		ImGui::SameLine();
		if (ImGui::SmallButton("Clear")) { b = AxisBinding{}; L.dirty = true; }
	}
	ImGui::PopID();
}

const float kGraphColumn = 30.0f;   // where the graphs stand, in font heights: one place in every section

void analog_steering(Launcher &L)
{
	ControlSettings &c = L.s.controls;
	ImGui::SeparatorText("Steering");
	const int src = L.ctl.steer_source();
	analog_source(L, "steer", "Xbox / PlayStation pad, left stick (the default with nothing bound)", src == kSteerPadStick);
	// what the graph shows: the source in use, else what is bound (a wheel is known only once it is connected)
	const int shown = src != kSteerNone ? src : c.steer.bound() ? kSteerStick : kSteerPadStick;
	const bool stick = shown != kSteerWheel, rel = stick && c.stick_mode == 1;

	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Deadzone", &c.steer_deadzone, 0, 30, "%d%%"));
	help("Around the centre, nothing steers up to this share of the travel (a bound wheel or stick; the unbound Xbox stick has its own 12 %).");
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Range (full lock at)", &c.steer_range, 20, 200, "%d%%"));
	help("The share of the travel that gives full lock. Lower it if the wheel base turns further than you want to use.");
	ImGui::Spacing();
	ImGui::TextDisabled("Controller stick only (a wheel steers 1:1):");
	static const char *const modes[] = {"Direct: the stick's position is the wheel's", "Relative: the stick turns the wheel"};
	ImGui::SetNextItemWidth(260);
	if (ImGui::BeginCombo("Stick steering", modes[c.stick_mode ? 1 : 0]))
	{
		for (int i = 0; i < 2; i++)
			if (ImGui::Selectable(modes[i], c.stick_mode == i)) { c.stick_mode = i; L.dirty = true; }
		ImGui::EndCombo();
	}
	help("For a controller's stick only: a wheel (a driving device to Windows) always steers 1:1.\n\n"
	     "Direct: push the stick halfway, the wheel turns halfway; let go, it is straight again.\n"
	     "Relative: the stick turns the wheel, the further the faster; let go, the wheel stays where it is (or goes back "
	     "at 'Return to centre'). A long bend is one push and let go instead of holding the stick at one angle.");
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Sensitivity", &c.stick_sensitivity, 10, 300, "%d%%"));
	help(c.stick_mode == 1 ? "How fast the wheel turns. 100 %: a full push turns it from straight to full lock in about a quarter second."
	                       : "How far the wheel turns for a push. 100 %: a full push is full lock; above, full lock comes before the stick's end; "
	                         "below, the stick never reaches full lock.");
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Linearity", &c.stick_linearity, 0, 100, "%d%%"));
	help("100 %: the response grows straight with the push. Lower: small pushes do much less (finer steering on the straight), "
	     "the full push still does the full amount.");
	if (c.stick_mode == 1)
	{
		ImGui::SetNextItemWidth(260);
		edited(L, ImGui::SliderInt("Return to centre", &c.stick_return, 0, 300, "%d%%"));
		help("With the stick let go: 0 % - the wheel stays where it is; 100 % - it goes back as fast as a full push turns it.");
	}
	if (ImGui::Button("Defaults##steer"))
	{
		c.steer_deadzone = 3; c.steer_range = 100;
		c.stick_mode = 0; c.stick_sensitivity = 100; c.stick_linearity = 100; c.stick_return = 0;
		L.dirty = true;
	}
	ImGui::EndGroup();

	ImGui::SameLine(ImGui::GetFontSize() * kGraphColumn);
	ImGui::BeginGroup();
	const bool on = src != kSteerNone;
	const float raw = on ? L.ctl.steer_raw() : 0.0f;
	const float top = rel ? std::max(1.0f, float(c.stick_sensitivity) / 100.0f) : 1.0f;
	response_graph("steer_graph", true, top, [&](float x) { return steer_response(x, shown, c); }, on, raw,
	               rel ? "turning speed" : "wheel", "left", "right", "(nothing analog steers)");
	// the wheel: where it stands. Relative: worked out here from the stick (the launcher's own frames), so the bar shows it
	// turning while the stick is held and staying (or going back) when let go - in the game's menu as well, where the
	// game's wheel holds still.
	static float wheel = 0.0f;
	if (!rel) wheel = steer_response(raw, shown, c);
	else
	{
		const float frames = std::min(ImGui::GetIO().DeltaTime, 0.1f) * 57.9f;   // the game turns the wheel once a frame
		const float speed = steer_response(raw, shown, c);
		if (speed != 0) wheel += speed * kStickTurnRate * frames;
		else
		{
			const float back = float(c.stick_return) / 100.0f * kStickTurnRate * frames;
			wheel = wheel > 0 ? std::max(0.0f, wheel - back) : std::min(0.0f, wheel + back);
		}
		wheel = std::clamp(wheel, -1.0f, 1.0f);
	}
	char wl[48];
	std::snprintf(wl, sizeof(wl), "wheel: %+d %%", int(std::lround(wheel * 100.0f)));
	response_bar(wheel, true, "full left", wl, "full right");
	ImGui::EndGroup();
}

void analog_pedal(Launcher &L, const char *action, const char *title, AxisBinding &b, int &dz, int &full, int &lin,
                  bool analog, float raw, const char *trigger)
{
	ImGui::SeparatorText(title);
	analog_source(L, action, std::string("Xbox / PlayStation pad, ") + trigger + " (the default with nothing bound)", analog && !b.bound());
	ImGui::PushID(action);
	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Deadzone (starts at)", &dz, 0, 50, "%d%%"));
	help("Nothing happens up to this share of the travel: a pedal or trigger that does not rest exactly at zero.");
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Full at", &full, 50, 100, "%d%%"));
	help("From this share of the travel on it is fully pressed: a pedal or trigger that does not reach its end, or for less travel.");
	ImGui::SetNextItemWidth(260);
	edited(L, ImGui::SliderInt("Linearity", &lin, 0, 100, "%d%%"));
	help("100 %: the answer grows straight with the travel. Lower: the first part of the travel does less (finer at the start), "
	     "the full press still does the full amount.");
	if (ImGui::Button("Defaults")) { dz = 2; full = 100; lin = 100; L.dirty = true; }
	ImGui::EndGroup();
	ImGui::SameLine(ImGui::GetFontSize() * kGraphColumn);
	ImGui::BeginGroup();
	const int d = dz, fu = full, li = lin;
	response_graph("graph", false, 1.0f, [=](float x) { return pedal_response(x, d, fu, li); }, analog, raw, title, "released", "pressed",
	               "(no pedal or trigger)");
	const float out = analog ? pedal_response(raw, dz, full, lin) : 0.0f;
	char ol[48];
	std::snprintf(ol, sizeof(ol), "to the game: %d %%", int(std::lround(out * 100.0f)));
	response_bar(out, false, "", ol, "");
	ImGui::EndGroup();
	ImGui::PopID();
}

void controls_analog(Launcher &L)
{
	ControlSettings &c = L.s.controls;
	L.analog_shown = true;
	analog_steering(L);
	analog_pedal(L, "accel", "Accelerator", c.accel, c.accel_deadzone, c.accel_full, c.accel_linearity, L.ctl.accel_analog(), L.ctl.accel_raw(), "right trigger");
	analog_pedal(L, "brake", "Brake", c.brake, c.brake_deadzone, c.brake_full, c.brake_linearity, L.ctl.brake_analog(), L.ctl.brake_raw(), "left trigger");
	ImGui::SeparatorText("Keyboard");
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
	edited(L, ImGui::Checkbox("Read keyboard and controllers when the window is in the background", &c.background_input));
	ImGui::SeparatorText("Monitor (what goes to the game, the keyboard included)");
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
	// The racing games share their controls; War Gods has its own. In the game's menu: the running game's.
	if (L.in_game) L.ctl_wargods = game_of_version(L.s.version) == kGameWarGods;
	else
	{
		if (ImGui::RadioButton("Cruis'n USA, Cruis'n World, Off Road Challenge", !L.ctl_wargods)) L.ctl_wargods = false;
		ImGui::SameLine();
		if (ImGui::RadioButton("War Gods", L.ctl_wargods)) L.ctl_wargods = true;
		L.ctl.game_override = L.ctl_wargods ? kGameWarGods : kGameUsa;
	}
	if (ImGui::BeginTabBar("ctl"))
	{
		// (CRUISN_TAB, a testing aid: the tab to open with, once)
		auto sel = [&](int n) { return L.ctl_tab == n ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
		if (ImGui::BeginTabItem("Bindings", nullptr, sel(0))) { controls_bindings(L); ImGui::EndTabItem(); }
		// (the wheel's, the pedals' and the motor's pages: the racing games')
		if (!L.ctl_wargods && ImGui::BeginTabItem("Analog", nullptr, sel(1))) { controls_analog(L); ImGui::EndTabItem(); }
		if (!L.ctl_wargods && ImGui::BeginTabItem("Force feedback", nullptr, sel(2))) { controls_ffb(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Devices", nullptr, sel(3))) { controls_devices(L); ImGui::EndTabItem(); }
		L.ctl_tab = -1;
		ImGui::EndTabBar();
	}
	capture_popup(L);
}

// ---- game settings (service-menu adjustments, edited in the save file) ---------------------------------------------

// the game the Game and DIP pages show: its version, its saved adjustments and its switches
const std::string &selected_version(const Launcher &L) { return L.settings_exotica ? L.s.version_exotica : L.settings_wargods ? L.s.version_wargods : L.settings_offroad ? L.s.version_offroad : L.settings_world ? L.s.version_world : L.s.version_usa; }
std::map<int, int> &selected_adjustments(Launcher &L) { return L.settings_offroad ? L.s.adjustments_offroad : L.settings_world ? L.s.adjustments_world : L.s.adjustments_usa; }
uint16_t &selected_dsw(Launcher &L) { return L.settings_exotica ? L.s.dsw_exotica : L.settings_wargods ? L.s.dsw_wargods : L.settings_offroad ? L.s.dsw_offroad : L.settings_world ? L.s.dsw_world : L.s.dsw_usa; }
bool selected_cells(const Launcher &L) { return L.settings_world || L.settings_offroad; }   // the CMOS format of Cruis'n World (Off Road Challenge has the same)

std::string selected_nv_path(const Launcher &L)
{
	const std::string &version = selected_version(L);
	return exe_relative(default_nvram_for_version(version));
}

void prepare_selected_nvram(Launcher &L)
{
	if (L.settings_wargods || L.settings_exotica) return;   // (War Gods' and Exotica's saves are their own, written by the game: nothing to prepare)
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

// Cruis'n Exotica 2.4: the operator adjustments of its ADJUSTMENTS MENU. The numbers are the game's own (each menu entry
// loads its number before it calls the adjustment routines D909 / D92A); ranges and factory values from the game's table at
// A106F1 (minimum, maximum, default per adjustment), which the game also uses at each start to put a value out of range back.
struct ExoticaAdj
{
	int n;
	const char *label, *help;
	int min, max, def, step;
	const char *const *names;   // (a list of choices, min..max, or nullptr: a number)
	bool inverse = false;       // (a checkbox that is on at 0)
};
const std::vector<ExoticaAdj> &exotica_adjustments()
{
	static const char *const speed[] = {"MPH", "KMH"};
	static const char *const entry[] = {"Off", "3", "4", "5", "6"};
	static const char *const multi[] = {"Off", "2 players", "3 players", "4 players"};
	static const std::vector<ExoticaAdj> t = {
		{0x1c, "Free play", "No coins needed.", 0, 1, 0, 1, nullptr},
		{0x1d, "First place gets free race", "", 0, 1, 1, 1, nullptr},
		{0x30, "Min players for free race", "Linked play: how many players a race needs for the winner's free race.", 1, 4, 1, 1, multi},
		{0x1e, "Game difficulty", "0 (easy) to 9 (hard).", 0, 9, 5, 1, nullptr},
		{0x1f, "Initial time (seconds)", "The time a race starts with: 60 to 90 seconds.", 60, 90, 75, 1, nullptr},
		{0x20, "Checkpoint time bonus (seconds)", "Seconds added at each checkpoint: 10 to 25.", 10, 25, 20, 1, nullptr},
		{0x26, "Manual shifter", "Off: the game offers only the automatic transmission (the operator's MANUAL TRANS DISABLE).", 0, 1, 0, 1, nullptr, true},
		{0x31, "Steering wheel power", "The strength of the wheel's force feedback motor, 1 to 10 (the original force feedback).", 1, 10, 5, 1, nullptr},
		{0x27, "Speed in MPH or KMH", "", 0, 1, 0, 1, speed},
		{0x25, "Keypad active", "The keypad on the dashboard: codes for secret cars and tracks, and the player's log-in.", 0, 1, 1, 1, nullptr},
		{0x28, "Show roadkill", "", 0, 1, 1, 1, nullptr},
		{0x29, "Show ending", "", 0, 1, 1, 1, nullptr},
		{0x2a, "Show girls", "", 0, 1, 1, 1, nullptr},
		{0x21, "Attract mode sounds", "", 0, 1, 0, 1, nullptr},
		{0x22, "Initial entry", "The high score name entry, as the service menu lists it: off, 3, 4, 5 or 6.", 0, 4, 4, 1, entry},
		{0x23, "Minimum volume level", "0 to 30.", 0, 30, 12, 1, nullptr},
		{0x2b, "Plays to high score reset", "1000 to 25000.", 1000, 25000, 5000, 1000, nullptr},
		{0x2f, "Max credits", "10 to 50.", 10, 50, 30, 1, nullptr},
	};
	return t;
}

// the adjustments as the save holds them (the timekeeper's file in the save folder), the launcher's own values over them
int exotica_adjustment(Launcher &L, const ExoticaAdj &a, const std::vector<uint8_t> &tk)
{
	auto it = L.s.adjustments_exotica.find(a.n);
	int v = a.def;
	if (it != L.s.adjustments_exotica.end()) v = it->second;
	else if (tk.size() >= size_t(4 * a.n + 4)) v = int(uint32_t(tk[4 * a.n]) << 24 | uint32_t(tk[4 * a.n + 1]) << 16 | uint32_t(tk[4 * a.n + 2]) << 8 | tk[4 * a.n + 3]);
	return (v < a.min || v > a.max) ? a.def : v;   // (as the game does at its start)
}

void page_game_exotica(Launcher &L)
{
	ImGui::TextDisabled("ROM version 2.4");
	std::string dir = default_nvram_for_version(L.s.version_exotica);
	if (dir.size() > 3 && dir.compare(dir.size() - 3, 3, ".nv") == 0) dir.resize(dir.size() - 3);
	std::vector<uint8_t> tk;
	if (FILE *f = std::fopen(exe_relative(dir + "/m48t35").c_str(), "rb")) { tk.resize(32768); tk.resize(std::fread(tk.data(), 1, tk.size(), f)); std::fclose(f); }
	ImGui::SeparatorText("Operator adjustments");
	ImGui::TextWrapped("The operator adjustments of the game's ADJUSTMENTS MENU, so you never need the service menu. They are written "
	                   "into the save at the next start and then stay; a change made later in the service menu is replaced by them "
	                   "at the start after. Pricing and calibration stay in the game's own menu (F2).");
	if (tk.empty()) ImGui::TextDisabled("No save yet: showing the factory values (the save is made at the game's first start).");
	ImGui::Spacing();
	for (const ExoticaAdj &a : exotica_adjustments())
	{
		ImGui::PushID(a.n);
		const int v = exotica_adjustment(L, a, tk);
		int nv = v;
		ImGui::SetNextItemWidth(260);
		if (a.names)
		{
			if (ImGui::BeginCombo(a.label, a.names[v - a.min]))
			{
				for (int i = a.min; i <= a.max; i++) if (ImGui::Selectable(a.names[i - a.min], i == v)) nv = i;
				ImGui::EndCombo();
			}
		}
		else if (a.max - a.min == 1 && a.min == 0)
		{
			bool on = a.inverse ? v == 0 : v != 0;
			if (ImGui::Checkbox(a.label, &on)) nv = (on != a.inverse) ? 1 : 0;
		}
		else if (a.step > 1)
		{
			int k = v / a.step;
			if (ImGui::SliderInt(a.label, &k, a.min / a.step, a.max / a.step, "%d x 1000")) nv = k * a.step;
		}
		else ImGui::SliderInt(a.label, &nv, a.min, a.max);
		if (a.help && *a.help) help(a.help);
		if (nv != v) { L.s.adjustments_exotica[a.n] = std::clamp(nv, a.min, a.max); L.dirty = true; }
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ImGui::Button("Restore factory values")) { for (const ExoticaAdj &a : exotica_adjustments()) L.s.adjustments_exotica[a.n] = a.def; L.dirty = true; }
	help("Sets every adjustment of this list to the game's factory value (written at the next start).");
	ImGui::SameLine();
	if (ImGui::Button("Keep the save's values")) { L.s.adjustments_exotica.clear(); L.dirty = true; }
	help("The launcher writes nothing: the game keeps what its own service menu set.");
	ImGui::TextDisabled("Save the settings (SAVE below); they take effect at the next start.");
}

void page_game(Launcher &L)
{
	game_selector(L);
	if (L.settings_exotica) { page_game_exotica(L); return; }
	if (L.settings_wargods)
	{
		// War Gods keeps its adjustments with its game data (the PIC's memory and its disk, nvram/wargods.nv): they are made
		// in the game's own menu. Its pace is the cabinet's: the steady cadence is the racing games'.
		ImGui::TextDisabled("ROM version 11-07-1996 (dual resolution)");
		ImGui::SeparatorText("Operator adjustments");
		ImGui::TextWrapped("War Gods keeps its adjustments (difficulty, rounds, free play, pricing...) in its own save, nvram/wargods.nv. "
		                   "Change them in the game's menu: Test / Enter (F2) in the game, as on the cabinet. They are kept when the game ends.");
		ImGui::SeparatorText("Fatalities");
		edited(L, ImGui::Checkbox("One-button fatalities", &L.s.wargods_fatality_button));
		help("A button per player: at \"PROVE YOURSELF!\" your fighter does his fatality, from any distance. At any other time it "
		     "does nothing. Off: the button does nothing. Any key or controller button can be bound, here or on the Controls page.");
		// the two buttons' bindings, the same as on the Controls page (a click binds, Backspace in the box clears)
		if (L.s.wargods_fatality_button && ImGui::BeginTable("fatbind", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit))
		{
			ControlSettings &c = L.s.controls;
			ImGui::TableSetupColumn("Button");
			ImGui::TableSetupColumn("Keyboard");
			ImGui::TableSetupColumn("Controller");
			ImGui::TableHeadersRow();
			for (const char *id : {"p1_fatality", "p2_fatality"})
			{
				ImGui::PushID(id);
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); ImGui::TextUnformatted(id[1] == '1' ? "P1 fatality" : "P2 fatality");
				ImGui::TableNextColumn();
				if (ImGui::Button((key_display_name(c.key[id]) + "##k").c_str(), ImVec2(150, 0))) start_capture(L, Launcher::Cap::Key, id);
				ImGui::TableNextColumn();
				if (ImGui::Button((L.ctl.pad_label(c.pad[id]) + "##p").c_str(), ImVec2(260, 0))) start_capture(L, Launcher::Cap::Pad, id);
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		ImGui::SeparatorText("Blood");
		edited(L, ImGui::Checkbox("Blood stays on the floor", &L.s.wargods_blood_stays));
		help("The blood's splats stay where they land for the whole fight (the newest 436), instead of going after a moment, "
		     "and each splat gets two more around it. The game's objects are made more for them when it starts: a change takes "
		     "effect at the game's next start.");
		ImGui::SeparatorText("Objects");
		edited(L, ImGui::Checkbox("More polygon memory", &L.s.wargods_more_polygon_memory));
		help("The game keeps its objects' polygons in what is left of its memory after a fight's fighters are loaded. In some "
		     "arenas that is too little for a big object, and the game leaves it out: Maximus' fatality columns in the "
		     "cathedral. With this the game gets a memory of its own for them, three times as big. Takes effect from the "
		     "next fight.");
		capture_popup(L);
		return;
	}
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
	if (L.settings_exotica)
	{
		// Cruis'n Exotica (MAME's crusnexo DIPS port, DS1): a bit set is the switch off
		ImGui::TextWrapped("The cabinet's DIP switch block DS1, as listed by the game's driver. Changes apply at the next start.");
		ImGui::SeparatorText("DS1");
		static const struct { uint16_t v; const char *name; } countries[] = {
			{0x1f, "USA"}, {0x1e, "Germany"}, {0x1d, "France"}, {0x1c, "Canada"}, {0x1b, "Switzerland"}, {0x1a, "Italy"},
			{0x19, "UK"}, {0x18, "Spain"}, {0x17, "Australia"}, {0x16, "Japan"}, {0x15, "Taiwan"}, {0x14, "Austria"},
			{0x13, "Belgium"}, {0x0f, "Sweden"}, {0x0e, "Finland"}, {0x0d, "Netherlands"}, {0x0c, "Norway"}, {0x0b, "Denmark"},
			{0x0a, "Hungary"}, {0x08, "General"}};
		const char *cur = "Other";
		for (const auto &c : countries) if (c.v == (dsw & 0x1f)) cur = c.name;
		ImGui::SetNextItemWidth(220);
		if (ImGui::BeginCombo("Country code", cur))
		{
			for (const auto &c : countries)
				if (ImGui::Selectable(c.name, c.v == (dsw & 0x1f))) { dsw = uint16_t((dsw & ~0x001f) | c.v); L.dirty = true; }
			ImGui::EndCombo();
		}
		help("The country's pricing and language of the coin texts.");
		static const char *const modes[] = {"Mode 1", "Mode 2", "Mode 3", "Mode 4"};
		int mode = 3 - ((dsw >> 5) & 3);
		ImGui::SetNextItemWidth(220);
		if (combo(L, "Coin mode", mode, modes)) dsw = uint16_t((dsw & ~0x0060) | ((3 - mode) << 5));
		help("The coinage set of the country chosen (USA: 1, 3, 7 and 8).");
		dip_bit(L, "Test switch", 0x0080, "On", "Off", "On: the game starts in its test menu.");
		dip_bit(L, "Game type", 0x0100, "Kit", "Dedicated", "The manual: must be Dedicated for proper operation.");
		dip_bit(L, "Seat motion", 0x0200, "On", "Off", "For the sit-down cabinet with the motion seat (there is none here).");
		dip_bit(L, "Cabinet", 0x0400, "Sit down", "Stand up", "");
		dip_bit(L, "Invert wheel force feedback / shifter polarity", 0x0800, "On", "Off",
		        "For a cabinet whose wheel motor and shifter are wired the other way round. Off is right here: the shifter works and the "
		        "game offers MANUAL on its transmission screen. On, it takes the shifter for wrongly wired and offers only AUTO.");
		dip_bit(L, "ROM configuration", 0x1000, "16M ROM split active", "32M ROM normal", "Leave at 32M: the board here has the 32M ROMs.");
		dip_bit(L, "Link", 0x2000, "On", "Off", "Link play is not implemented: on, the game waits for the other cabinets.");
		static const char *const ids[] = {"Master #1", "Slave #2", "Slave #3", "Slave #4"};
		int id = 3 - ((dsw >> 14) & 3);
		ImGui::SetNextItemWidth(220);
		if (combo(L, "Linking I.D.", id, ids)) dsw = uint16_t((dsw & ~0xc000) | ((3 - id) << 14));
		ImGui::Spacing();
		ImGui::Text("DSW = 0x%04X", dsw);
		if (ImGui::Button("Defaults")) { dsw = Settings().dsw_exotica; L.dirty = true; }
		help("Dedicated sit-down cabinet (the force feedback needs both), USA, coin mode 1, link off.");
		return;
	}
	if (L.settings_wargods)
	{
		// War Gods (MAME's wargods DIPS port): SW1 1 to 8 are bits 0 to 7, SW2 1 to 8 bits 8 to 15; unlisted switches are
		// unused (off)
		ImGui::TextWrapped("The cabinet's DIP switch blocks SW1 and SW2, as listed by the game's driver. Changes apply at the next start.");
		ImGui::SeparatorText("SW1");
		dip_bit(L, "Resolution", 0x0001, "Standard (15 kHz)", "Medium (24 kHz)", "The picture's resolution: medium is the 512 x 400 of the other games; standard is the low resolution set of a 15 kHz monitor.");
		dip_bit(L, "Blood", 0x0008, "Off", "On", "");
		dip_bit(L, "Graphics", 0x0010, "Family", "Normal", "Family: the game's toned-down version.");
		ImGui::SeparatorText("SW2");
		dip_bit(L, "Coinage source", 0x0100, "CMOS", "DIP switches", "CMOS: the pricing set in the game's menu; DIP switches: the coinage below.");
		static const Coinage wg_coinage[] = {
			{0x3e00, "USA-1"}, {0x3c00, "USA-2"}, {0x3a00, "USA-3"}, {0x3800, "USA-4"}, {0x3400, "USA-9"}, {0x3200, "USA-10"},
			{0x3600, "USA-ECA"}, {0x2e00, "German-1"}, {0x2c00, "German-2"}, {0x2a00, "German-3"}, {0x2800, "German-4"},
			{0x2400, "German-5"}, {0x2600, "German-ECA"}, {0x1e00, "French-1"}, {0x1c00, "French-2"}, {0x1a00, "French-3"},
			{0x1800, "French-4"}, {0x1400, "French-11"}, {0x1200, "French-12"}, {0x1600, "French-ECA"}, {0x3000, "Free play"}};
		const uint16_t coin = dsw & 0x3e00;
		const char *curname = "Custom";
		for (const Coinage &c : wg_coinage) if (c.value == coin) curname = c.name;
		ImGui::SetNextItemWidth(220);
		if (ImGui::BeginCombo("Coinage", curname))
		{
			for (const Coinage &c : wg_coinage)
				if (ImGui::Selectable(c.name, c.value == coin)) { dsw = uint16_t((dsw & ~0x3e00) | c.value); L.dirty = true; }
			ImGui::EndCombo();
		}
		dip_bit(L, "Test switch", 0x8000, "On", "Off", "On: the game starts in its test menu.");
		ImGui::Spacing();
		ImGui::Text("DSW = 0x%04X", dsw);
		if (ImGui::Button("Defaults")) { dsw = 0xffff; L.dirty = true; }
		return;
	}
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
	line("Game logos", "Cruis'n World and Off Road Challenge logos, (C) Midway. War Gods logo, (C) 1996 Midway.");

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
	return game == kGameExotica ? "EXOTICA_LOGO" : game == kGameWarGods ? "WARGODS_LOGO" : game == kGameOffroad ? "OFFROAD_LOGO" : game == kGameWorld ? "WORLD_LOGO" : "USA_LOGO";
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
	// (no stick on the Analog page: trying out a stick there must not move the menu - the d-pad still does)
	if (L.cap == Launcher::Cap::None) n = L.ctl.menu_nav(!L.analog_shown);
	L.analog_shown = false;      // (while a button is being learnt it belongs to that)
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
	const bool world = game == kGameWorld, offroad = game == kGameOffroad, wargods = game == kGameWarGods, exotica = game == kGameExotica;
	std::string &path = exotica ? L.s.rom_exotica : wargods ? L.s.rom_wargods : offroad ? L.s.rom_offroad : world ? L.s.rom_world : L.s.rom_usa;
	if (path.empty() || GetFileAttributesA(exe_relative(path).c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		// (the game's set is not in the ROM folder: another folder, or back to the Home page)
		std::string pth = exe_relative(L.s.rom_folder);
		const std::string title = std::string("Choose the folder with ") + Settings::rom_zip_name(game) + (wargods ? " and its disk folder wargods (wargods_11-07-1996.chd)" : "");
		if (browse_folder(hwnd, pth, title.c_str())) { L.s.rom_folder = pth; L.s.resolve_roms(); L.dirty = true; }
		if (GetFileAttributesA(exe_relative(path).c_str()) == INVALID_FILE_ATTRIBUTES)
		{
			L.page = P_HOME;
			L.status = std::string(Settings::rom_zip_name(game)) + (wargods ? " (with its disk wargods/wargods_11-07-1996.chd)" : "") + " is not in the ROM folder.";
			return;
		}
	}
	if (wargods && !wargods_disk_there(path))
	{
		L.page = P_HOME;
		L.status = "War Gods' disk wargods/wargods_11-07-1996.chd is not beside wargods.zip.";
		return;
	}
	L.s.rom = path;
	L.s.version = exotica ? L.s.version_exotica : wargods ? L.s.version_wargods : offroad ? L.s.version_offroad : world ? L.s.version_world : L.s.version_usa;
	L.s.nvram = default_nvram_for_version(L.s.version);
	// (Cruis'n Exotica keeps its save as a folder of the board's memories and makes it itself: main_zeus2_win.cpp)
	if (exotica) { L.play = true; return; }
	if (!wargods && !prepare_version_nvram(L.s, L.s.version, exe_relative(L.s.nvram)))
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
	else ImGui::TextDisabled("%s", game_of_version(L.s.version) == kGameExotica ? "CRUIS'N EXOTICA" : game_of_version(L.s.version) == kGameWarGods ? "WAR GODS" : game_of_version(L.s.version) == kGameOffroad ? "OFF ROAD CHALLENGE" : L.s.version.rfind("world-", 0) == 0 ? "CRUIS'N WORLD" : "CRUIS'N USA");
	if (!logo_above) ImGui::Separator();
	for (int i = 0; i < P_COUNT; i++)
	{
		if (L.in_game && (i == P_HOME || i == P_GAME || i == P_NETWORK)) continue;
		if (L.focus_req == 1 && L.page == i) ImGui::SetKeyboardFocusHere();
		if (ImGui::Selectable(kPageNames[i], L.page == i, 0, ImVec2(0, 30 * scale))) { L.page = Page(i); if (!ImGui::IsMouseReleased(0)) L.focus_req = 2; }
		// moving through the list with the keys or the pad shows each page as it is passed; accept goes into it
		if (L.focus_req == 0 && ImGui::IsItemFocused() && !ImGui::IsMouseDown(0) && L.page != i) L.page = Page(i);
	}
	// the buttons at the bottom: five games / SAVE / QUIT, in the game CONTINUE / SAVE / RETURN TO ATTRACT / EXIT GAME
	const int nb = L.in_game ? 4 : 7;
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
		if (ImGui::Button("Play War Gods", ImVec2(-1, bh))) choose_game(L, kGameWarGods, hwnd);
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
	// the move lists (GameMenu::move_lists)
	bool lists_drawn = false;
	GLuint portrait[10] = {};
	bool portrait_seen[10] = {};
	uint32_t portrait_count = ~0u;
	ImFont *list_body = nullptr;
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
	{   // (the move lists' type, sized for the window's height: 23 pixels in a full HD window)
		RECT rc{}; GetClientRect(hwnd, &rc);
		const float h = float(std::max<LONG>(rc.bottom - rc.top, 480));
		ImGuiIO &io = ImGui::GetIO();
		const char *body = "C:/Windows/Fonts/segoeui.ttf";
		if (FILE *f = std::fopen(body, "rb")) { std::fclose(f); m_impl->list_body = io.Fonts->AddFontFromFileTTF(body, std::round(h / 48.0f)); }
	}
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
	for (GLuint &t : m_impl->portrait) if (t) { glDeleteTextures(1, &t); t = 0; }
	bezel_free(m_impl->L);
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

// ---- War Gods' move lists ----------------------------------------------------------------------------------------------
// The moves and combos of the ten fighters, from Patrick McCarron's arcade move list (GameFAQs, "War Gods - Move List and
// Guide", version 1.35 of January 1997, for the game's version 1.0), the move names in our own words. Directions are the
// joystick's as seen from a fighter facing right (F towards the opponent, B away); "hold X:" holds X through the rest;
// "," between steps, "+" together. "Complete combo" is the fighter's own (predefined) combo, started with B, F and a
// punch or kick; the hits and the damage are the list's. The fatalities' keys agree with the game's move tables
// (wargods.cpp, MidVUnit::wargods_fatality).
namespace {
struct WgMove { const char *name, *input; };
struct WgFighterList { const char *name; WgMove moves[12]; WgMove combos[10]; };
const WgFighterList kWgLists[10] = {
	{"WARHEAD",
	 {{"Missiles", "D, DB, B, LP"}, {"Seeking missiles", "hold 3D: D, DB, B, LP"}, {"Shock wave", "hold 3D: B, UB, U, UF, F, HP"},
	  {"Cannonball", "B, F, HK+LK"}, {"Skull crusher (close)", "F, B, HP"}, {"Auto combo (close)", "hold 3D: B, F, HP"},
	  {"Fatality (past jump distance)", "D, D, LP, LK, HK (fast)"}},
	 {{"Complete combo: 10 hits, 36%", "B, F, HP, HP, LP, LP, LK, LK, HK, HK, LP"},
	  {"11 hits, 44%", "Shock wave, complete combo"}, {"11 hits, 44%", "HK, complete combo"},
	  {"11 hits, 49%", "Deep jump kick, Shock wave, HK, complete combo"},
	  {"4 hits, 18%", "Shock wave, HP, HP, (wait 1 s) Cannonball"}, {"3 hits, 16%", "Shock wave, HK, Cannonball"}}},
	{"TAK",
	 {{"Rock crush", "D, DB, B, HP"}, {"Boulder", "B, DB, D, DF, F, LP"}, {"Quake stomp", "hold 3D: B, UB, U, UF, F, LK"},
	  {"Overhead throw (close)", "F, B, LP"}, {"Backbreaker (in the throw)", "U, U, D"}, {"Suplex (close)", "F, B, HP"},
	  {"Auto combo (close)", "hold 3D: B, F, HP"}, {"Fatality (close)", "B, D, B, F, F, 3D+LP+HK"}},
	 {{"Complete combo: 10 hits, 33%", "B, F, HP, LP, LP, LK, LK, HP, HP, HP, HK"},
	  {"11 hits, 39%", "HK, complete combo"}, {"11 hits, 42%", "Quake stomp, HK, complete combo"},
	  {"12 hits, 39%", "Quake stomp, Boulder, complete combo, jump kick"}}},
	{"VOODOO",
	 {{"High skull bat", "D, DB, B, HP"}, {"Low skull bat", "D, DB, B, LP"}, {"Snake trap", "B, B, LP"}, {"Funnel teleport", "B, F, LK"},
	  {"Spinning claw", "B, DB, D, DF, F, HP+LP (tap HP+LP)"}, {"Nails from the sky", "hold 3D: B, U, F, HP"},
	  {"Grab and slap (close)", "B, F, LP (tap LP)"}, {"Auto combo (close)", "hold 3D: B, F, HP"},
	  {"Fatality (jump distance)", "U, U, F, HK, BL, LP (fast)"}},
	 {{"Complete combo: 12 hits, 38%", "B, F, HP, HK, HP, LK, LK, LK, LP, LP, LP, HK, HP"},
	  {"14 hits, 42% (he jumps in)", "HK, HP, Snake trap, complete combo"},
	  {"14 hits, 48%", "Deep jump kick, HP, grab, complete combo"}, {"14 hits, 49%", "Deep jump kick, HK, grab, complete combo"},
	  {"14 hits, 50%", "Jump kick, Snake trap, HK, complete combo"}, {"13 hits, 46% (he jumps in)", "HK, Snake trap, complete combo"},
	  {"13 hits, 46%", "Deep jump kick, grab, complete combo"}, {"4 hits, 38%", "Deep jump kick, Snake trap, F+HK, B+LP"}}},
	{"PAGAN",
	 {{"Skeleton trap", "B, D, F, LP"}, {"Smoke teleport", "D, D, LK"}, {"Electric shock", "D, DB, B, HP"},
	  {"Heli kick", "B, DB, D, DF, F, HK+LK (tap HK+LK, B / F steer)"}, {"Leg throw", "F, F, HK"},
	  {"Auto combo (close)", "hold 3D: B, F, HP"}, {"Fatality (jump distance)", "hold 3D+BL: U, U, D, U, D, LP, LP"}},
	 {{"Complete combo: 10 hits, 31%", "B, F, HP, HK, HP, HK, HK, HK, LK, LK, HP"},
	  {"10 hits, 39%", "HK, complete combo"}, {"10 hits, 36%", "Deep jump kick, Skeleton trap, complete combo"},
	  {"5 hits", "Deep jump kick, Skeleton trap, deep jump kick, HK, Leg throw"},
	  {"4 hits (vs. the CPU)", "Skeleton trap, HP, HP, HK, Leg throw"}, {"3 hits (vs. the CPU)", "Skeleton trap, HP, HP, Leg throw"},
	  {"3 hits (vs. the CPU)", "Skeleton trap, HP, HK, Leg throw"}, {"3 hits (he jumps in)", "HK, HP, Leg throw"},
	  {"2 hits", "Deep jump kick, Leg throw in the air"}}},
	{"KABUKI JO",
	 {{"Dragon breath", "B, F, LP"}, {"Double breath", "B, B, F, LP"}, {"Triple breath", "B, B, B, F, LP"},
	  {"Fire trap", "B, DB, D, DF, F, LK"}, {"Dragon staff (3 hits)", "F, DF, D, DB, B, HP, LP, LK"}, {"Dragon star", "D, DF, F, HP"},
	  {"Star spread", "hold 3D: D, DF, F, HP / LP / HP+LP"}, {"Sword flurry", "F, F, HP+LP (tap F+HP+LP)"},
	  {"Auto combo (close)", "hold 3D: B, F, HP"}, {"Fatality (sweep range)", "hold 3D: B, F, B, F, 3D+LK, HK, HK"}},
	 {{"Complete combo: 10 hits, 36%", "B, F, HP, HK, LP, LP, HK+LK, D, F, HK+LK"},
	  {"11 hits, 44%", "HK, complete combo"}, {"12 hits, 44%", "Deep jump kick, Fire trap, complete combo"},
	  {"4 hits, 24% (he jumps in, unconfirmed)", "HK, Dragon staff"}}},
	{"VALLAH",
	 {{"Gator skull trap", "F, DF, D, DB, B, LP"}, {"Shield slice", "D, DB, B, LP"}, {"Axe throw", "B, DB, D, DF, F, LP"},
	  {"Double axe", "hold 3D: B, DB, D, DF, F, LP"}, {"Axe chop", "B, B, HP"}, {"Sword slicer", "B, F, HP+LP"},
	  {"Shield dash", "B, F, LK+HK"}, {"Double sword slice", "hold LP: F, B, HP"},
	  {"Auto combo (close)", "hold 3D: B, F, HP"}, {"Fatality (close)", "F, F, F, D, B, BL, 3D, LK"}},
	 {{"Complete combo: 10 hits, 34%", "B, F, HP, HP, LK, LK, HP, LP, LP, HP, B, D, F, HP"},
	  {"12 hits, 45% (he jumps in)", "HK, HP, Gator trap, complete combo"},
	  {"11 hits, 39% (he jumps in)", "HK, Gator trap, complete combo"}, {"11 hits, 42%", "HK, complete combo"},
	  {"4 hits, 29%", "Deep jump kick, Gator trap, deep jump kick, Shield dash"},
	  {"4 hits, 18% (corner)", "Jump kick, HP, HP, Shield dash"}}},
	{"AHAU KIN",
	 {{"Clothesline", "F, F, HK+LK"}, {"Sunburst", "B, F, LP"}, {"Teleport gate", "D, U, LK"},
	  {"Sword swipe", "F, DF, D, DB, B, HP (F+HP: one more)"}, {"Dagger stab", "B, DB, D, DF, F, LP"}, {"Blow dart", "B, F, HP"},
	  {"Two darts", "B, B, F, HP"}, {"Three darts", "B, B, B, F, HP"},
	  {"Auto combo (close)", "hold 3D: B, F, HK"}, {"Fatality (close)", "hold BL: U, D, U, release BL, BL, 3D, HK"}},
	 {{"Complete combo: 10 hits, 30%", "B, F, HK, LK, HK, LP, LP, HP, HP, HP, HK"},
	  {"10 hits, 39%", "Jump kick, complete combo"}, {"10 hits, 39%", "HK, complete combo"},
	  {"4 hits, 18%", "Deep jump kick, Sunburst, HK, Clothesline"}, {"4 hits, 21% (corner)", "Jump kick, HP, HP, Clothesline"}}},
	{"ANUBIS",
	 {{"Staff chop", "D, DF, F, HK"}, {"Staff sweep", "F, DF, D, DB, B, LK (F, F: double chop)"}, {"Telestaff", "B, F, LK"},
	  {"Pyramid trap", "D, DB, B, LP"}, {"Staff bolt", "D, DF, F, HP"}, {"Horn charge", "F, DF, D, DB, B, HK+LK"},
	  {"Auto combo (close)", "hold 3D: B, F, HP"}, {"Fatality (sweep range)", "F, D, U, D, HP+LK+3D (or hold BL)"}},
	 {{"Complete combo: 10 hits, 32%", "B, F, HP, HK, HP, LP, BL, F, F, B, F, HK+LK"},
	  {"4 hits, 32% (he jumps in)", "Jump kick, Trap in the air, HP, Telestaff"},
	  {"4 hits, 23% (he jumps in)", "HP, Trap, HP, Staff sweep, double chop"},
	  {"3 hits, 31% (vs. the CPU)", "Trap, Telestaff, Horn charge"}, {"3 hits, 16% (he jumps in)", "HP, HP, Telestaff"},
	  {"3 hits, 15% (he jumps in, vs. the CPU)", "Trap, HP, Telestaff, Horn charge"},
	  {"3 hits, 12%", "Trap, Staff sweep, double chop"}, {"2 hits (he jumps in)", "Jump punch, Horn charge"},
	  {"2 hits", "Deep jump kick, Horn charge"}}},
	{"CY-5",
	 {{"Blender", "F, DF, D, DB, B, HP"}, {"Ground laser", "B, DB, D, DF, F, LP"}, {"Overhead laser", "hold 3D: B, U, F, HP"},
	  {"Teleport", "D, DB, B, LK"}, {"Gain an orbital (up to 4)", "B, B, LP"}, {"Fire the orbitals", "HP+LP"},
	  {"Auto combo (close)", "hold 3D: B, F, HP (or HK)"},
	  {"Fatality (jump distance)", "F, F, B, D, D, U, 3D+BL+LK, HP, HP"}},
	 {{"Complete combo: 5 hits, 23%", "B, F, HP, HP, LP, HP, LP"},
	  {"Complete combo: 13 hits, 39%", "B, F, HK, F, DF, D, DB, B, HP, HP, LP, LP"},
	  {"2 hits, 50%", "Deep jump kick, Blender"}}},
	{"MAXIMUS",
	 {{"Hammer", "D, DF, F, LP"}, {"Ground slam", "hold 3D: U, D, LP"}, {"Hammer throw", "F, DF, D, DB, B, HP"},
	  {"Noogie (close)", "F, F, HP (tap HP)"}, {"Net", "B, F, HP+LP"}, {"Head butt (close)", "B, F, LP"},
	  {"Reversal throw (close, as he attacks)", "F, B, HP"}, {"Auto combo (close)", "hold 3D: B, F, HP"},
	  {"Fatality (close)", "hold BL: D, D, U, D, D, HP+LP+HK+LK"}},
	 {{"Complete combo: 10 hits, 39%", "B, F, HP, HP, LP, F, F, LK, LP, HP, HP, LP, B, D, F"},
	  {"10 hits, 45%", "Deep jump kick, Net, complete combo"},
	  {"5 hits, 54% (corner)", "Deep jump kick, Net, deep jump kick, HK, Hammer"}}},
};
} // namespace

void GameMenu::move_lists(int p1, int p2, const uint32_t *const *portraits, uint32_t count)
{
	if (!m_impl) return;
	Impl &I = *m_impl;
	I.lists_drawn = false;
	if (m_open || (p1 < 0 && p2 < 0)) return;
	if (count != I.portrait_count && portraits)
	{
		I.portrait_count = count;
		for (int i = 0; i < 10; i++)
		{
			if (!portraits[i]) continue;
			I.portrait_seen[i] = (portraits[i][0] >> 24) != 0;
			if (!I.portrait_seen[i]) continue;
			if (!I.portrait[i]) glGenTextures(1, &I.portrait[i]);
			glBindTexture(GL_TEXTURE_2D, I.portrait[i]);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);   // (GL_CLAMP_TO_EDGE)
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 80, 80, 0, GL_RGBA, GL_UNSIGNED_BYTE, portraits[i]);
		}
	}
	ImGuiIO &io = ImGui::GetIO();
	const ImGuiConfigFlags flags = io.ConfigFlags;
	io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;   // (the game's mouse pointer stays as the game has it)
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	io.ConfigFlags = flags;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImDrawList *dl = ImGui::GetBackgroundDrawList();
	ImFont *fb = I.list_body ? I.list_body : ImGui::GetFont();
	const float W = vp->Size.x, H = vp->Size.y;
	// The panel's width: a fifth of the window's height, whatever the window's shape - in a 21:9 window the room beside
	// the 4:3 picture is half the height, and the panels hid the wide picture's sides (the user, 13 December 2026: "viel zu
	// breit"); in a narrower window they lie over the picture's edges.
	const float pw = H * 0.2f, pad = H * 0.012f;
	const float bh = H / 48.0f;   // (the size the font was made for, in a window of the height it had then)
	auto panel = [&](int id, bool right) {
		if (id < 0 || id > 9) return;
		const WgFighterList &F = kWgLists[id];
		const float x0 = vp->Pos.x + (right ? W - pw : 0.0f), x1 = x0 + pw, y0 = vp->Pos.y;
		// a dark backing, dark at the window's edge and fading out towards the picture
		const ImU32 outer = IM_COL32(0, 0, 0, 215), inner = IM_COL32(0, 0, 0, 30);
		dl->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(x1, y0 + H), right ? inner : outer, right ? outer : inner, right ? outer : inner, right ? inner : outer);
		const bool portrait = I.portrait_seen[id] && I.portrait[id];
		// The portrait (the game's own bar above the picture has the name), the moves, then the combos under a heading. A
		// list taller than the window is drawn smaller as a whole (portrait and text), so that all of it is there.
		auto lay = [&](float k, bool draw) {
			const float th = bh * k, in1 = pad * 1.5f, in2 = pad * 3.0f;
			float y = y0 + pad * 2.0f;
			if (portrait)
			{
				const float ps = std::min(pw - 2.0f * pad, H * 0.2f) * k, px = x0 + (pw - ps) * 0.5f;
				if (draw)
				{
					dl->AddRect(ImVec2(px - 2, y - 2), ImVec2(px + ps + 2, y + ps + 2), IM_COL32(150, 150, 165, 255), 0.0f, 0, 2.0f);
					dl->AddImage(ImTextureID(intptr_t(I.portrait[id])), ImVec2(px, y), ImVec2(px + ps, y + ps));
				}
				y += ps + pad * 2.0f * k;
			}
			auto entry = [&](const WgMove &mv) {   // the name, the input under it (wrapped where the panel is narrow)
				if (draw) dl->AddText(fb, th, ImVec2(x0 + in1, y), IM_COL32(235, 225, 200, 255), mv.name, nullptr, pw - in1 - pad);
				y += fb->CalcTextSizeA(th, FLT_MAX, pw - in1 - pad, mv.name).y;
				if (draw) dl->AddText(fb, th, ImVec2(x0 + in2, y), IM_COL32(255, 200, 70, 255), mv.input, nullptr, pw - in2 - pad);
				y += fb->CalcTextSizeA(th, FLT_MAX, pw - in2 - pad, mv.input).y + th * 0.4f;
			};
			for (const WgMove &mv : F.moves) { if (!mv.name) break; entry(mv); }
			if (F.combos[0].name)
			{
				y += th * 0.5f;
				if (draw) dl->AddText(fb, th, ImVec2(x0 + in1, y), IM_COL32(150, 190, 255, 255), "COMBOS");
				y += th * 1.3f;
				for (const WgMove &mv : F.combos) { if (!mv.name) break; entry(mv); }
			}
			return y - y0;
		};
		// (the largest size that fits, found by halving: the wrapping changes with the size)
		float k = 1.0f;
		if (lay(1.0f, false) > H - pad)
		{
			float lo = 0.3f, hi = 1.0f;
			for (int i = 0; i < 10; i++) { const float m = (lo + hi) * 0.5f; (lay(m, false) > H - pad ? hi : lo) = m; }
			k = lo;
		}
		lay(k, true);
	};
	panel(p1, false);
	panel(p2, true);
	ImGui::Render();
	I.lists_drawn = true;
}

void GameMenu::render()
{
	if (!m_impl || (!m_open && !m_impl->lists_drawn)) return;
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
	                        g_app_kind == 5 ? game_logo(kGameExotica) : g_app_kind == 4 ? game_logo(kGameWarGods) : g_app_kind == 3 ? game_logo(kGameOffroad) : g_app_kind == 2 ? game_logo(kGameWorld) : g_app_kind == 1 ? game_logo(kGameUsa) : "LOGO";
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
	controls.game_override = -1;   // (the Controls page's choice: the game that is started reads its own inputs)
	if (!in_game) nv_save(L);
	else settings.video.renderer = L.pending_renderer;
	if (L.dirty || L.play) L.s.save(L.ini_path);
	if (logo) glDeleteTextures(1, &logo);
	bezel_free(L);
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

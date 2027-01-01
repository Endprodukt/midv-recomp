#include "net/room.h"
#include "net/reach.h"
#include "net/waitroom.h"
#include "net/chat.h"
#include "launcher.h"
#include "menu_sound.h"
#include "../../assets/version.h"

#include <atomic>
#include <thread>
#include <mutex>
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../machine/calspeed_options.h"
#include "../machine/rush_options.h"
#include "../machine/default_rush_nvram.h"
#include "../machine/rush2049_options.h"
#include "../machine/default_rush2049_nvram.h"
#include "../machine/cartfury_options.h"
#include "../machine/cmos.h"
#include "../machine/default_nvram.h"
#include "../machine/default_world_nvram.h"
#include "../machine/default_offroad_nvram.h"
#include "../machine/nvram_manager.h"
#include "../outputs/outputs.h"
#include "../outputs/lamp_names.h"
#include "../platform/audio_wasapi.h"
#include "../audio/voice_chat.h"
#include "../platform/monitors.h"
#include "../platform/game_log.h"
#include "../update/update.h"
#include "../video/png_io.h"
#include "../video/bezel.h"
#include "../video/video_backend.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "dwmapi.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

int g_app_kind = 0;

namespace {

// The pause menu of a game whose renderer is not OpenGL (GameMenu::init with a backend): the pictures the pages show are
// made by that backend, not as OpenGL textures. nullptr: OpenGL (the launcher, the menu of an OpenGL game).
IVideoBackend *g_menu_backend = nullptr;

// a picture for ImGui::Image from RGBA pixels, and its end
GLuint make_picture(const uint8_t *rgba, int w, int h, bool clamp)
{
	if (g_menu_backend) return GLuint(g_menu_backend->menu_texture(rgba, w, h));
	GLuint tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	if (clamp)
	{
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);   // GL_CLAMP_TO_EDGE
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
	}
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	return tex;
}

void free_picture(GLuint tex)
{
	if (!tex) return;
	if (g_menu_backend) g_menu_backend->menu_texture_free(tex);
	else glDeleteTextures(1, &tex);
}

enum Page { P_HOME, P_VIDEO, P_AUDIO, P_CONTROLS, P_GAME, P_DIP, P_OUTPUTS, P_ONLINE, P_LAN, P_ABOUT, P_COUNT };
const char *const kPageNames[P_COUNT] = {"Games", "Video", "Audio", "Controls", "Game settings", "DIP Switches", "Outputs", "Multiplayer", "Local network", "About"};
extern std::string g_public;   // (the public room this PC is in: below)
bool g_room_returned = false;  // (this launcher was opened again after a room's game)
// (a page's line in a menu's list; Multiplayer says how many public rooms can be joined right now)
std::string page_line(int i)
{
	int open = 0;
	if (i == P_ONLINE) for (const reach::Room &r : reach::rooms()) open += !r.playing && !r.full() && r.id != g_public;
	return kPageNames[i] + (open ? " (" + std::to_string(open) + ")" : std::string());
}

struct Launcher
{
	Settings &s;
	std::string ini_path;
	InputHub &hub;
	Controls &ctl;

	Page page = P_HOME;
	bool in_game = false;         // the pause menu of the running game: no Home, Game settings, Network; other buttons
	int game_action = 0;          // 1 continue, 2 return to attract, 3 exit game
	// keyboard / pad operation: which of the two columns has the focus, a request to move it (1 the list, 2 the page,
	// 3 the PLAY button; focus_next: the same, asked for by the page for the next picture), the
	// Tab key, and whether something is open that "back" belongs to (a popup, a field being edited)
	bool nav_focused = false, page_focused = false, tab = false, busy = false, back_held = false;
	int focus_req = 1, focus_next = 0;
	bool want_play = false;       // (the Games page) a double click on a game: start it
	// Big Picture (draw_big): shown instead of the menu; the game in the middle counted on without end (its place in
	// kGameOrder is that modulo 8), where the row stands on its way there, and when the mode was entered (what is still
	// held from before does not count). big_return: the menu is open as the chosen game's settings, from Big Picture -
	// without the Games page, and "back" on its list goes there again. menu_pressed: Start (feed_nav).
	bool big = false, mode_changed = false, big_return = false, menu_pressed = false, menu_held = false, rooms_pressed = false, rooms_held = false;
	// Big Picture's menu (draw_console): a page is shown, not the list; nothing was entered since it opened (the pause
	// menu's cursor starts on CONTINUE); how far the panel is in (0..1), its width, how far the page is in; pictures
	// during which a new place of the cursor makes no sound, and where the cursor was
	bool con_page = false, con_first = true;
	float con_in = 0, con_w = 0, con_t = 1;
	int con_quiet = 0;
	unsigned con_nav = 0;
	int con_part = 0;             // (its Controls page: bindings, analog, force feedback, devices)
	int big_sel = 0;
	float big_pos = 0;
	double big_since = 0;
	// (the launcher) the games' logos, for the Games page and above the list of pages: loaded when first shown
	struct Logo { unsigned tex = 0; int w = 0, h = 0; bool tried = false; } logos[10], maker;   // (maker: the Endprodukt logo)
	bool dirty = false;
	// Changes on the way into the game (the user, 26 December 2026): asked once what becomes of them - draw_ask. What was
	// asked to happen waits: starting ask_game (the launcher), or ask_action (the pause menu). clean, clean_renderer: the
	// settings as they were before the first change (the pause menu), what "discard" goes back to.
	bool ask = false, ask_back = false;
	std::string room_go;          // (the pause menu: to a room when the game has ended, g_room_go)
	bool keeps_room = false;      // (the pause menu, GameMenu's) a room is joined beside the game, which goes on until the host starts
	bool room_starts = false;     // ... and now it does: this game ends without a question
	bool chat_next = false;       // (the pause menu) the game goes on with the chat's box open
	int ask_game = 0, ask_action = 0;
	// The question about a new release (draw_update): looked for at the start (or from the About page), shown, "back"
	bool update_wanted = false, update_ask = false, update_back = false, update_restart = false;   // (update_restart: it is installed, the program starts anew)
	Settings clean;
	Renderer clean_renderer = Renderer::OpenGL;
	// A game's own settings (SAVE FOR THIS GAME: its own file, Settings::game_ini_path, which the game program lays over
	// the common one). The launcher's pages are the chosen game's: with such a file they show what is in it (own_shown),
	// and the common settings' own sections wait as text (common_text) until another game is chosen.
	bool own_shown = false;
	std::string common_text;
	std::string game_ini;
	bool quit = false, play = false;
	bool settings_world = false;
	bool settings_offroad = false;   // (the Game and DIP pages show Off Road Challenge; then settings_world is false)
	bool settings_exotica = false;   // (...Cruis'n Exotica; then the other two are false)
	bool settings_calspeed = false;  // (...California Speed; then the other three are false)
	bool settings_rush = false, settings_rock = false, settings_2049 = false, settings_fury = false;   // (...San Francisco Rush, The Rock, Rush 2049, CART Fury; then the others are false)
	Renderer pending_renderer = Renderer::OpenGL;
	std::string status;

	// game settings (the save file's adjustments)
	std::vector<uint32_t> nv;
	bool nv_loaded = false, nv_dirty = false, nv_from_default = false;

	// controls page
	int ctl_tab = 0;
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
	int cap_slot = -1;            // keys and buttons: which of the action's bindings is replaced; -1 one more (the "+")
	bool cap_steer_left = true;
	std::vector<std::string> cap_prompt;
	float cap_live = 0;
	double cap_started = 0;

	// the game the launcher's pages are for (chosen on the Games page; PLAY starts it)
	void show_settings_of(int game)
	{
		settings_world = game == kGameWorld;
		settings_offroad = game == kGameOffroad;
		settings_exotica = game == kGameExotica;
		settings_calspeed = game == kGameCalspeed;
		settings_rush = game == kGameRush;
		settings_rock = game == kGameRock;
		settings_2049 = game == kGame2049;
		settings_fury = game == kGameFury;
	}
	int settings_game() const
	{
		return settings_fury ? kGameFury : settings_2049 ? kGame2049 : settings_rock ? kGameRock : settings_rush ? kGameRush : settings_calspeed ? kGameCalspeed : settings_exotica ? kGameExotica :
		       settings_offroad ? kGameOffroad : settings_world ? kGameWorld : kGameUsa;
	}

	Launcher(Settings &st, const std::string &p, InputHub &h, Controls &c) : s(st), ini_path(p), hub(h), ctl(c)
	{
		// (the game last played; a game's starter - "Cruis'n World.exe" with Shift held - opens the launcher with its game)
		static const int kinds[11] = {-1, kGameUsa, kGameWorld, kGameOffroad, -1, kGameExotica, kGameCalspeed, kGameRush, kGameRock, kGame2049, kGameFury};
		show_settings_of(g_app_kind >= 1 && g_app_kind <= 10 && kinds[g_app_kind] >= 0 ? kinds[g_app_kind] : game_of_version(s.version));
		pending_renderer = s.video.renderer;
		std::snprintf(ignore_buf, sizeof(ignore_buf), "%s", s.controls.ignore_devices.c_str());
	}
};

void nv_save(struct Launcher &L);
void prepare_selected_nvram(Launcher &L);

// What SAVE measures the changes from, per game: the settings as they were when its pages were first shown, or when they
// were last saved with one of the two buttons. (Not when they were kept by themselves - the menu closed, another game
// chosen: that is no SAVE yet.) For the program's run: the pause menu as a window is a new launcher each time.
struct SavedState { std::string own, rest; };
std::map<int, SavedState> g_saved_state;
void note_saved(const Launcher &L, bool only_first = false)
{
	const int game = L.in_game ? game_of_version(L.s.version) : L.settings_game();
	if (only_first && g_saved_state.count(game)) return;
	g_saved_state[game] = {L.s.text(), L.s.rest_text()};
}

// the pause menu: which game, and whether it has settings of its own
void set_in_game(Launcher &L)
{
	L.in_game = true;
	L.game_ini = Settings::game_ini_path(L.ini_path, game_of_version(L.s.version));
	note_saved(L, true);
}

// (the file of the shown game's own settings, and whether there is one)
std::string own_ini(const Launcher &L) { return L.in_game ? L.game_ini : Settings::game_ini_path(L.ini_path, L.settings_game()); }
bool file_there(const std::string &path) { return !path.empty() && GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// The launcher shows the chosen game's settings: its own where it has a file of them, the common ones else. Key and
// button bindings are the game's family's (settings.h, "Two sets") unless they were saved for the game alone: what is
// bound while a game's own settings are shown still belongs to its family then.
void leave_own(Launcher &L)
{
	if (!L.own_shown) return;
	const bool family = !L.s.own_bindings;
	const auto key = L.s.controls.key, pad = L.s.controls.pad;
	L.s.load_own_text(L.common_text);
	if (family) { L.s.controls.key = key; L.s.controls.pad = pad; }
	L.s.own_bindings = false;
	L.own_shown = false;
	std::snprintf(L.ignore_buf, sizeof(L.ignore_buf), "%s", L.s.controls.ignore_devices.c_str());
}
void enter_own(Launcher &L)
{
	if (L.in_game) return;
	leave_own(L);
	L.s.use_bindings_of(L.settings_game());
	const std::string common = L.s.text();
	if (!L.s.load_game(own_ini(L))) return;
	L.common_text = common;
	L.own_shown = true;
	note_saved(L, true);
	std::snprintf(L.ignore_buf, sizeof(L.ignore_buf), "%s", L.s.controls.ignore_devices.c_str());
}
// (the common settings as they are to be saved: while a game's own are shown, its own sections are the ones that wait in
// common_text - with the bindings of now, where those are not the game's own. In a game they are the file's, with what was
// changed here of the settings that no game has of its own: the game options, the link)
Settings common_settings(Launcher &L)
{
	Settings common = L.s;
	if (L.in_game)
	{
		common.load(L.ini_path);
		if (const auto was = g_saved_state.find(game_of_version(L.s.version)); was != g_saved_state.end())
			common.load_rest_text(Settings::carry_changes(was->second.rest, L.s.rest_text(), common.rest_text()));
	}
	else if (L.own_shown) common.load_own_text(L.common_text);
	else return common;
	if (!L.s.own_bindings) { common.controls.key = L.s.controls.key; common.controls.pad = L.s.controls.pad; }
	common.own_bindings = false;
	return common;
}
bool save_common(Launcher &L) { return common_settings(L).save(L.ini_path); }

// saves the settings where they are from (leaving the launcher or the pause menu with changes, starting a game): a game
// with settings of its own gets them into its file, everything else - the family's bindings too - goes into the common file
bool save_settings(Launcher &L)
{
	if (L.in_game) return file_there(L.game_ini) ? L.s.save_game(L.game_ini) && save_common(L) : L.s.save(L.ini_path);
	if (L.own_shown && !L.s.save_game(own_ini(L))) return false;
	return save_common(L);
}
// SAVE: for all games - the common file. Where the shown game has settings of its own, only what was changed here goes over
// to the others, key by key, and the game keeps its own file with the changes in it (the user, 26 December 2026; until then
// all of the game's own settings became everyone's, and its file went). changed: how many values, -1 where all are common.
bool save_all(Launcher &L, int *changed = nullptr)
{
	if (changed) *changed = -1;
	const std::string own = own_ini(L);
	if (!(L.in_game ? file_there(own) : L.own_shown))
	{
		L.s.own_bindings = false;
		if (!L.s.save(L.ini_path)) return false;
		note_saved(L);
		return true;
	}
	Settings common = common_settings(L);
	int n = 0;
	if (const auto was = g_saved_state.find(L.in_game ? game_of_version(L.s.version) : L.settings_game()); was != g_saved_state.end())
	{
		common.load_own_text(Settings::carry_changes(was->second.own, L.s.text(), common.text(), &n));
		common.own_bindings = false;
	}
	if (!common.save(L.ini_path) || (n && !L.s.save_game(own))) return false;   // (nothing changed: its file stays as it is)
	if (!L.in_game) L.common_text = common.text();
	if (changed) *changed = n;
	note_saved(L);
	return true;
}
// SAVE FOR THIS GAME: picture, sound, controls, force feedback and outputs into the shown game's own file - key and
// button bindings only where they differ from its family's (they are the game's own from then on). In the launcher the
// rest (ROM folder, game options, network) goes into the common file as ever, whose own sections stay what they were.
bool save_for_game(Launcher &L)
{
	const std::string own = own_ini(L);
	if (own.empty()) return save_all(L);
	Settings common = L.s;
	if (!L.in_game && L.own_shown) common.load_own_text(L.common_text);
	else common.load(L.ini_path);   // (what the file holds: what was changed here since belongs to the game now)
	L.s.own_bindings = !L.s.same_bindings(common);
	if (!L.in_game && !L.own_shown) { L.common_text = common.text(); L.own_shown = true; }
	if (!L.s.save_game(own) || !save_common(L)) return false;
	note_saved(L);
	return true;
}

// The game the pages are for: in the launcher the one chosen on the Games page, in the pause menu the one that runs.
// Every page lists what that game has - a setting that only other games use is not shown (the user, 25 December 2026:
// only the options that game has, force feedback included). The settings themselves stay common to
// all games (one file), so what is hidden keeps its value for the games that use it.
struct Shown
{
	int game;
	bool usa, world, offroad, exotica, calspeed, rush, rock, r2049, fury;
	bool vunit;     // Cruis'n USA, Cruis'n World, Off Road Challenge (the V-Unit board)
	bool seattle;   // California Speed, the three Rush games and CART Fury (a Voodoo card's picture)
	bool rushes;    // San Francisco Rush, The Rock, Rush 2049
	int cols, rows; // the cabinet's picture
};
Shown shown(const Launcher &L)
{
	Shown g{};
	g.game = L.in_game ? game_of_version(L.s.version) : L.settings_game();
	g.usa = g.game == kGameUsa; g.world = g.game == kGameWorld; g.offroad = g.game == kGameOffroad; g.exotica = g.game == kGameExotica;
	g.calspeed = g.game == kGameCalspeed; g.rush = g.game == kGameRush; g.rock = g.game == kGameRock; g.r2049 = g.game == kGame2049;
	g.fury = g.game == kGameFury;
	g.vunit = g.usa || g.world || g.offroad;
	g.rushes = g.rush || g.rock || g.r2049;
	g.seattle = g.calspeed || g.rushes || g.fury;
	g.cols = g.r2049 ? 640 : 512;
	g.rows = g.r2049 ? 480 : g.seattle ? 384 : 400;
	return g;
}

// the games in the order they are shown everywhere (the Games page, the rooms' list: kRoomGames)
constexpr int kGameCount = 9;
const int kGameOrder[kGameCount] = {kGameUsa, kGameWorld, kGameOffroad, kGameExotica, kGameCalspeed, kGameRush, kGameRock, kGame2049, kGameFury};
int game_order_index(int game) { for (int i = 0; i < kGameCount; i++) if (kGameOrder[i] == game) return i; return 0; }

// another game chosen on the Games page: the last one's adjustments are written, the new one's are read when its page is shown
void select_game(Launcher &L, int game)
{
	if (L.in_game || game == L.settings_game()) return;
	// (changes to a game's own settings stay with it, as the common ones' changes stay until the launcher is left)
	if (L.own_shown && L.dirty) L.s.save_game(own_ini(L));
	nv_save(L); leave_own(L); L.show_settings_of(game); enter_own(L); L.nv_loaded = false; prepare_selected_nvram(L);
}

// ---- Big Picture's menus -------------------------------------------------------------------------------------------
// In Big Picture the pages are not the Windows launcher's forms (the user, 25 December 2026: "wie Menues in Videospielen,
// die fuer Konsole gemacht sind"): a panel at the right edge with one setting to a line - its name on the left, its
// value on the right, the line under the cursor lit - worked with up / down, left / right changing the value, accept
// and back (draw_console). The pages' own code stays what it is: its switches, sliders, lists, buttons and headings
// come through `ui` below, which draws them as such lines while g_console is set and as ImGui's own otherwise.
bool g_console = false;
std::string g_console_help;      // the explanation of the line under the cursor (help()), shown beside the panel
ImGuiID g_console_row = 0;       // the line drawn last (what the page puts "on the same line" goes below it)
ImFont *g_head_font = nullptr;   // the panel's titles and its list of pages: heavy and slanted, as the arcade's titles were

ImU32 con_col(int r, int g, int b, float a = 1.0f) { return IM_COL32(r, g, b, int(255.0f * std::clamp(a * ImGui::GetStyle().Alpha, 0.0f, 1.0f))); }
ImU32 con_accent(float a = 1.0f) { return con_col(255, 184, 36, a); }

struct ConRow { ImVec2 a, b; bool lit, cursor, pressed, held; ImGuiID id; float pad; };

// the light behind the line under the cursor (or the mouse): fading to the right, a solid edge on the left
void con_light(ImDrawList *dl, const ImVec2 &a, const ImVec2 &b, float edge)
{
	dl->AddRectFilledMultiColor(a, b, con_accent(0.38f), con_accent(0.06f), con_accent(0.06f), con_accent(0.38f));
	dl->AddRectFilled(a, ImVec2(a.x + edge, b.y), con_accent());
}

// A line: as wide as the page, the name on the left (in two lines where it is long), `value_w` kept free on the right.
ConRow con_row(const char *label, float value_w)
{
	const ImGuiStyle &st = ImGui::GetStyle();
	const float w = ImGui::GetContentRegionAvail().x, pad = st.FramePadding.x * 1.5f;
	const char *const end = ImGui::FindRenderedTextEnd(label);
	const float wrap = std::max(w - value_w - 4 * pad, w * 0.3f);
	const ImVec2 ts = ImGui::CalcTextSize(label, end, false, wrap);
	const float h = std::max(ImGui::GetFrameHeight() + st.FramePadding.y, ts.y + 2 * st.FramePadding.y);
	const ImVec2 a = ImGui::GetCursorScreenPos();
	ImGui::PushID(label);
	for (ImGuiCol c : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor}) ImGui::PushStyleColor(c, ImVec4(0, 0, 0, 0));
	const bool pressed = ImGui::Selectable("##line", false, 0, ImVec2(w, h));
	ImGui::PopStyleColor(4);
	ConRow r{a, ImVec2(a.x + w, a.y + h), false, false, pressed, ImGui::IsItemActive(), ImGui::GetItemID(), pad};
	ImGui::PopID();
	r.cursor = ImGui::IsItemFocused() && GImGui->NavCursorVisible;
	r.lit = r.cursor || ImGui::IsItemHovered();
	g_console_row = r.id;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	if (r.lit) con_light(dl, r.a, r.b, std::max(3.0f, pad * 0.3f));
	dl->AddText(nullptr, 0.0f, ImVec2(a.x + pad * 1.4f, a.y + (h - ts.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text, r.lit ? 1.0f : 0.84f), label, end, wrap);
	return r;
}

// Left / right on the line under the cursor: -1 / +1 a press, again and again while held (`repeat`). The keys are the
// line's while it has the cursor: ImGui's own navigation would look for something beside it.
int con_step(const ConRow &r, bool repeat = true, float *held = nullptr)
{
	if (!r.cursor) return 0;
	int n = 0;
	for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow})
	{
		ImGui::SetKeyOwner(k, r.id);
		const int c = repeat ? ImGui::GetKeyPressedAmount(k, 0.35f, 0.05f) : ImGui::IsKeyPressed(k, false) ? 1 : 0;
		n += k == ImGuiKey_GamepadDpadLeft || k == ImGuiKey_LeftArrow ? -c : c;
		if (held) *held = std::max(*held, ImGui::GetKeyData(k)->DownDuration);
	}
	return n;
}

// The value at the line's right end, cut short with dots where it is longer than `max_w`. arrows: 1 a small arrow on
// each side while the line is lit (left / right change the value), 2 one pointing down (accept opens a list).
void con_value(const ConRow &r, const char *text, int arrows, ImU32 col, float max_w)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float fs = ImGui::GetFontSize(), aw = fs * 0.36f, gap = fs * 0.45f;
	const ImVec2 ts = ImGui::CalcTextSize(text, nullptr, false);
	const float tw = std::min(ts.x, max_w);
	const float right = r.b.x - r.pad * 1.4f, x1 = right - aw - gap, x0 = x1 - tw, cy = (r.a.y + r.b.y) * 0.5f;
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col));
	ImGui::RenderTextEllipsis(dl, ImVec2(x0, cy - ts.y * 0.5f), ImVec2(x1, cy + ts.y * 0.5f), x1, x1, text, nullptr, &ts);
	ImGui::PopStyleColor();
	if (!r.lit) return;
	const float ah = fs * 0.30f;
	if (arrows == 1)
	{
		dl->AddTriangleFilled(ImVec2(x0 - gap, cy - ah), ImVec2(x0 - gap, cy + ah), ImVec2(x0 - gap - aw, cy), con_accent());
		dl->AddTriangleFilled(ImVec2(right - aw, cy - ah), ImVec2(right - aw, cy + ah), ImVec2(right, cy), con_accent());
	}
	else if (arrows == 2)
		dl->AddTriangleFilled(ImVec2(right - aw * 1.5f, cy - ah * 0.6f), ImVec2(right, cy - ah * 0.6f), ImVec2(right - aw * 0.75f, cy + ah * 0.7f), con_accent());
}

// a switch: ON or OFF; accept, a click, left or right turn it over
bool con_check(const char *label, bool *v)
{
	const float fs = ImGui::GetFontSize();
	const ConRow r = con_row(label, ImGui::CalcTextSize("OFF").x + fs * 2.2f);
	const bool ch = r.pressed || con_step(r, false) != 0;
	if (ch) *v = !*v;
	con_value(r, *v ? "ON" : "OFF", 1, *v ? con_accent() : con_col(150, 158, 172), 1e9f);
	return ch;
}

// A number: a track with its mark and the number behind it. Left / right go a step - held for a second, a fortieth
// of the range at a time - and the mouse drags the mark.
bool con_slider(const char *label, int *v, int lo, int hi, const char *fmt)
{
	char text[64], widest[64];
	std::snprintf(widest, sizeof(widest), fmt ? fmt : "%d", std::abs(lo) > std::abs(hi) ? lo : hi);
	const float fs = ImGui::GetFontSize(), avail = ImGui::GetContentRegionAvail().x;
	// (the number's room at least five figures wide: the tracks of a page's lines stand under each other)
	const float tw = std::max(ImGui::CalcTextSize(widest).x, ImGui::CalcTextSize("00000").x) + fs * 0.3f, track = std::clamp(avail * 0.26f, fs * 4.0f, fs * 11.0f);
	const ConRow r = con_row(label, track + tw + fs * 1.4f);
	const float right = r.b.x - r.pad * 1.4f, x1 = right - tw - fs * 0.7f, x0 = x1 - track, cy = (r.a.y + r.b.y) * 0.5f;
	int nv = *v;
	float held = 0;
	if (const int n = con_step(r, true, &held)) nv += n * (held > 1.0f ? std::max(1, (hi - lo) / 40) : 1);
	if (r.held && ImGui::IsMouseDown(0))
	{
		const float from = ImGui::GetIO().MouseClickedPos[0].x;
		if (from >= x0 - fs && from <= x1 + fs) nv = lo + int(std::lround(std::clamp((ImGui::GetIO().MousePos.x - x0) / track, 0.0f, 1.0f) * float(hi - lo)));
	}
	nv = std::clamp(nv, std::min(lo, hi), std::max(lo, hi));
	const bool ch = nv != *v;
	*v = nv;
	std::snprintf(text, sizeof(text), fmt ? fmt : "%d", nv);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float k = hi != lo ? std::clamp(float(nv - lo) / float(hi - lo), 0.0f, 1.0f) : 0.0f, th = std::max(2.0f, fs * 0.14f), mx = x0 + track * k;
	dl->AddRectFilled(ImVec2(x0, cy - th), ImVec2(x1, cy + th), con_col(70, 78, 96), th);
	dl->AddRectFilled(ImVec2(x0, cy - th), ImVec2(mx, cy + th), con_accent(r.lit ? 1.0f : 0.75f), th);
	dl->AddRectFilled(ImVec2(mx - fs * 0.16f, cy - fs * 0.42f), ImVec2(mx + fs * 0.16f, cy + fs * 0.42f), r.lit ? con_col(255, 255, 255) : con_col(205, 210, 220), 2.0f);
	const ImVec2 ts = ImGui::CalcTextSize(text);
	dl->AddText(ImVec2(right - ts.x, cy - ts.y * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), text);
	return ch;
}

// A list's line: its choice on the right. Accept opens the list (the page's own Selectables, then con_end_combo);
// with `step` left / right go through the choices without opening it, and the line shows the two arrows.
bool con_begin_combo(const char *label, const char *preview, int *step = nullptr)
{
	if (!preview) preview = "";
	const float fs = ImGui::GetFontSize(), avail = ImGui::GetContentRegionAvail().x, max_w = avail * 0.55f;
	const ConRow r = con_row(label, std::min(ImGui::CalcTextSize(preview).x, max_w) + fs * 2.2f);
	if (step) *step = con_step(r);
	con_value(r, preview, step ? 1 : 2, ImGui::GetColorU32(ImGuiCol_Text), max_w);
	ImGui::PushID(label);
	if (r.pressed) ImGui::OpenPopup("##list");
	ImGui::SetNextWindowSizeConstraints(ImVec2(avail * 0.7f, 0), ImVec2(avail, ImGui::GetMainViewport()->Size.y * 0.6f));
	if (ImGui::BeginPopup("##list")) return true;   // (its ID stays pushed until con_end_combo)
	ImGui::PopID();
	return false;
}
void con_end_combo() { ImGui::EndPopup(); ImGui::PopID(); }

// Big Picture's tabs, a page's parts side by side under its title (the user, 25 December 2026: "mit Reitern bitte,
// fuer die Unteroptionen"). The strip is one line for the cursor: left / right go through the tabs there, a pad's
// shoulder buttons (Q / E on the keyboard) from anywhere on the page, a click takes one. True: another tab now.
bool con_tabs(const char *const *names, int count, int &cur)
{
	ImFont *const f = g_head_font ? g_head_font : ImGui::GetFont();
	const float fs = g_head_font ? g_head_font->FontSize * 0.62f : f->FontSize, w = ImGui::GetContentRegionAvail().x, h = fs * 1.9f;
	const ImVec2 a = ImGui::GetCursorScreenPos();
	for (ImGuiCol c : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor}) ImGui::PushStyleColor(c, ImVec4(0, 0, 0, 0));
	const bool pressed = ImGui::Selectable("##tabs", false, 0, ImVec2(w, h));
	ImGui::PopStyleColor(4);
	const ImGuiID id = ImGui::GetItemID();
	const bool cursor = ImGui::IsItemFocused() && GImGui->NavCursorVisible, hovered = ImGui::IsItemHovered();
	g_console_row = id;
	int to = cur;
	if (cursor)
		for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow})
		{
			ImGui::SetKeyOwner(k, id);
			if (ImGui::IsKeyPressed(k, false)) to += k == ImGuiKey_GamepadDpadLeft || k == ImGuiKey_LeftArrow ? -1 : 1;
		}
	if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false)) to--;
		if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false)) to++;
	}
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float tab_w = w / float(std::max(1, count)), line = std::max(2.0f, fs * 0.14f);
	dl->AddRectFilled(ImVec2(a.x, a.y + h - std::max(1.0f, line * 0.4f)), ImVec2(a.x + w, a.y + h), con_accent(0.35f));
	for (int i = 0; i < count; i++)
	{
		const ImVec2 t0(a.x + tab_w * float(i), a.y), t1(t0.x + tab_w, a.y + h);
		const bool over = hovered && ImGui::GetIO().MousePos.x >= t0.x && ImGui::GetIO().MousePos.x < t1.x;
		if (over && pressed && ImGui::IsMouseReleased(0)) to = i;
		const bool on = i == cur;
		if (on && cursor) con_light(dl, t0, ImVec2(t1.x, t1.y - line), 0.0f);
		else if (on || over) dl->AddRectFilled(t0, ImVec2(t1.x, t1.y - line), con_col(255, 255, 255, on ? 0.07f : 0.04f));
		if (on) dl->AddRectFilled(ImVec2(t0.x, t1.y - line), t1, con_accent());
		char up[48];
		size_t n = 0;
		for (; names[i][n] && n + 1 < sizeof(up); n++) up[n] = char(std::toupper(static_cast<unsigned char>(names[i][n])));
		up[n] = 0;
		// (a name wider than its tab: smaller letters)
		float size = fs;
		float tw = f->CalcTextSizeA(size, FLT_MAX, 0.0f, up).x;
		if (tw > tab_w - fs * 0.6f) { size *= (tab_w - fs * 0.6f) / tw; tw = tab_w - fs * 0.6f; }
		dl->AddText(f, size, ImVec2(t0.x + (tab_w - tw) * 0.5f, a.y + (h - line - size) * 0.5f), on ? con_col(255, 255, 255) : con_col(170, 178, 196), up);
	}
	to = std::clamp(to, 0, count - 1);
	if (to == cur) return false;
	cur = to;
	menu_sound::play(menu_sound::Value);
	return true;
}

namespace ui
{
// (a width or height given for the letters' plain size, 16 pixels: as large as the letters are now - a screen with
// Windows' scaling, as a Surface has, and Big Picture. In plain pixels the buttons' words were cut off there, 27 Dec 2026)
float px(float v) { return v * ImGui::GetFontSize() / 16.0f; }
ImVec2 px(float w, float h) { return ImVec2(px(w), px(h)); }
bool Checkbox(const char *label, bool *v) { return g_console ? con_check(label, v) : ImGui::Checkbox(label, v); }
bool SliderInt(const char *label, int *v, int lo, int hi, const char *fmt = "%d", ImGuiSliderFlags flags = 0)
{
	return g_console ? con_slider(label, v, lo, hi, fmt) : ImGui::SliderInt(label, v, lo, hi, fmt, flags);
}
bool BeginCombo(const char *label, const char *preview, ImGuiComboFlags flags = 0) { return g_console ? con_begin_combo(label, preview) : ImGui::BeginCombo(label, preview, flags); }
void EndCombo() { if (g_console) con_end_combo(); else ImGui::EndCombo(); }
// (a button of a size in pixels: never smaller than its words in Big Picture's letters)
bool Button(const char *label, const ImVec2 &size = ImVec2(0, 0))
{
	if (!g_console) return ImGui::Button(label, size);
	ImVec2 s = size;
	if (s.y > 0) s.y = std::max(s.y, ImGui::GetFrameHeight());
	if (s.x > 0) s.x = std::max(s.x, ImGui::CalcTextSize(label, nullptr, true).x + 2 * ImGui::GetStyle().FramePadding.x);
	return ImGui::Button(label, s);
}
void SeparatorText(const char *label)
{
	if (!g_console) { ImGui::SeparatorText(label); return; }
	char up[160];
	size_t n = 0;
	for (; label[n] && n + 1 < sizeof(up); n++) up[n] = char(std::toupper(static_cast<unsigned char>(label[n])));
	up[n] = 0;
	ImGui::Dummy(ImVec2(0, ImGui::GetFontSize() * 0.3f));
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(con_accent()));
	ImGui::SeparatorText(up);
	ImGui::PopStyleColor();
}
// A part of a page that is opened and closed; closed at first, as it was left after that. true: open
bool Fold(const char *label)
{
	static const bool all = std::getenv("CRUISN_FOLDS") != nullptr;   // (testing aid: all of them open, for CRUISN_SHOT's picture)
	if (all) ImGui::SetNextItemOpen(true);
	if (g_console) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(con_accent()));
	const bool open = ImGui::CollapsingHeader(label);
	if (g_console) ImGui::PopStyleColor();
	return open;
}
// (a line fills the page's width: what follows it goes below)
void SameLine(float offset = 0.0f, float spacing = -1.0f)
{
	if (g_console && g_console_row && ImGui::GetItemID() == g_console_row) return;
	ImGui::SameLine(offset, spacing);
}
} // namespace ui

// A game with settings of its own (SAVE FOR THIS GAME): the pages show those. Said for the chosen game, with the way
// back to the common settings.
void own_settings_note(Launcher &L)
{
	if (L.in_game || !L.own_shown) return;
	ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s has its own settings: these pages show them.", game_title(L.settings_game()));
	ui::SameLine();
	if (ImGui::SmallButton("Use the common settings")) { DeleteFileA(own_ini(L).c_str()); L.s.own_bindings = true; g_saved_state.erase(L.settings_game()); leave_own(L); }
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("Removes this game's own settings: it takes the ones of all games again.");
}

// (the Bindings tab) whose bindings these are: the game's family's, or - saved for it alone - its own, with the way back
void bindings_note(Launcher &L)
{
	const int game = L.in_game ? game_of_version(L.s.version) : L.settings_game();
	const bool rush = game == kGameRush || game == kGameRock || game == kGame2049;
	const char *const family = rush ? "San Francisco Rush, The Rock and Rush 2049" : "Cruis'n USA, World, Exotica, Off Road Challenge, California Speed and CART Fury";
	if (!L.s.own_bindings) { ImGui::TextDisabled("These keys and buttons hold in %s.", family); return; }
	ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s has keys and buttons of its own.", game_title(game));
	ui::SameLine();
	if (ImGui::SmallButton(rush ? "Use them in all Rush games" : "Use them in all these games"))
	{
		L.s.own_bindings = false;
		L.dirty = false;
		L.status = save_settings(L) ? "Saved." : "Saving failed.";
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("These keys and buttons for %s; this game keeps none of its own.", family);
}

GLuint load_picture(const char *name, int &w, int &h);
const char *game_logo(int game);
// (the logo of the Windows version's maker, light for a dark ground: Big Picture's corner, the About page)
const Launcher::Logo &maker_logo(Launcher &L)
{
	if (!L.maker.tried) { L.maker.tried = true; L.maker.tex = load_picture("ENDPRODUKT_LOGO", L.maker.w, L.maker.h); }
	return L.maker;
}
const Launcher::Logo &logo_of(Launcher &L, int game)
{
	Launcher::Logo &p = L.logos[std::clamp(game, 0, 9)];
	if (!p.tried) { p.tried = true; p.tex = load_picture(game_logo(game), p.w, p.h); }
	return p;
}

// ---- helpers -------------------------------------------------------------------------------------------

bool edited(Launcher &L, bool changed)
{
	if (changed) L.dirty = true;
	if (changed && g_console) menu_sound::play(menu_sound::Value);
	return changed;
}

// ---- the keys on the screen (the user, 27 December 2026: "tastatur und virtuelle tastatur fuer geraete die keine haben"):
// for a pad (its d-pad and accept), a finger or the mouse; a keyboard writes into the same text beside them.
bool g_pad_accept = false;        // (feed_nav) accept is down on a pad, not on the keyboard
bool g_pad_press = false;         // ... and was not in the picture before
bool g_keys_open = false;         // (drawn in this picture) the keyboard's Enter and Backspace are the text's then

size_t letters_of(const std::string &s) { size_t n = 0; for (const char c : s) n += (static_cast<unsigned char>(c) & 0xc0) != 0x80; return n; }
void last_letter_off(std::string &s)
{
	while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xc0) == 0x80) s.pop_back();
	if (!s.empty()) s.pop_back();
}
// what the keyboard writes, onto the end of the text. 1 Enter, 2 Esc
int typed_onto(std::string &text, size_t most)
{
	const ImGuiIO &io = ImGui::GetIO();
	for (const ImWchar c : io.InputQueueCharacters)
	{
		if (letters_of(text) >= most || c < 32 || (c >= 127 && c < 160) || c > 255) continue;
		if (c < 128) text += char(c);
		else { text += char(0xc0 | c >> 6); text += char(0x80 | (c & 63)); }
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) last_letter_off(text);
	GImGui->WantTextInputNextFrame = 1;   // (Linux: the system sends text only while somebody wants it)
	return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ? 1 : ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? 2 : 0;
}

struct ScreenKeys { bool shift = false, marks = false, begin = true; };
// The keys, `w` wide, for the text. done: what the last key says ("SEND"). 1 it was pressed, 0 not
int screen_keys(ScreenKeys &k, std::string &text, size_t most, float w, const char *done)
{
	static const char *const letters[4][11] = {
		{"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-"}, {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "?"},
		{"a", "s", "d", "f", "g", "h", "j", "k", "l", "'", "!"}, {"z", "x", "c", "v", "b", "n", "m", ",", ".", ":", ")"}};
	static const char *const marks[4][11] = {
		{"@", "#", "&", "+", "=", "/", "(", ")", "*", "%", "_"}, {"\xc3\xa4", "\xc3\xb6", "\xc3\xbc", "\xc3\x9f", "\xc3\xa9", "\xc3\xa8", "\xc3\xaa", "\xc3\xa0", "\xc3\xa2", "\xc3\xa7", "\xc3\xb1"},
		{"\xc3\xa1", "\xc3\xad", "\xc3\xb3", "\xc3\xba", "\xc3\xac", "\xc3\xb2", "\xc3\xb9", "\xc3\xae", "\xc3\xb4", "\xc3\xbb", "\xc3\xa3"}, {"\xc3\xa5", "\xc3\xa6", "\xc3\xb8", "\xc3\xab", "\xc3\xaf", "\"", ";", "<", ">", "\xc2\xbf", "\xc2\xa1"}};
	const float gap = std::max(2.0f, ImGui::GetFontSize() * 0.2f), one = (w - 10 * gap) / 11.0f, h = std::max(ImGui::GetFrameHeight(), ImGui::GetFontSize() * 2.0f);
	auto cols = [&](int n) { return ImVec2(one * float(n) + gap * float(n - 1), h); };
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
	for (int row = 0; row < 4; row++)
		for (int i = 0; i < 11; i++)
		{
			std::string c = k.marks ? marks[row][i] : letters[row][i];
			// (capital letters: the accents' lie 32 before the small ones; the sharp s has none here)
			if (k.shift && c.size() == 1) c[0] = char(std::toupper(static_cast<unsigned char>(c[0])));
			else if (k.shift && c[0] == '\xc3' && static_cast<unsigned char>(c[1]) >= 0xa0) c[1] = char(c[1] - 32);
			if (i) ImGui::SameLine();
			ImGui::PushID(row * 11 + i);
			if (k.begin && row == 1 && i == 4) { ImGui::SetKeyboardFocusHere(); ImGui::SetNavCursorVisible(true); }
			if (ImGui::Button((c + "###key").c_str(), cols(1)) && letters_of(text) < most) { text += c; k.shift = false; }
			ImGui::PopID();
		}
	k.begin = false;
	if (ImGui::Button(k.shift ? "abc###shift" : "ABC###shift", cols(2))) k.shift = !k.shift;
	ImGui::SameLine();
	if (ImGui::Button(k.marks ? "abc###marks" : "\xc3\xa4 @###marks", cols(1))) k.marks = !k.marks;
	ImGui::SameLine();
	if (ImGui::Button("SPACE", cols(4)) && letters_of(text) < most) text += ' ';
	ImGui::SameLine();
	ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
	if (ImGui::Button("DELETE", cols(2))) last_letter_off(text);
	ImGui::PopItemFlag();
	ImGui::SameLine();
	const bool end = ImGui::Button(done, cols(2));
	ImGui::PopStyleVar(2);
	return end;
}

// A line of text on a page. Chosen with a pad's accept - or with `open` - it brings the keys on the screen; they write
// into it until they are done or left. entered (may be null): Enter, or the keys' last one, `done`.
bool text_field(const char *label, char *buf, size_t size, const char *hint = "", bool *entered = nullptr, const char *done = "DONE", bool open = false)
{
	static ScreenKeys keys;
	static std::string text;
	const size_t most = size - 1;
	bool changed = ImGui::InputTextWithHint(label, hint, buf, size, entered ? ImGuiInputTextFlags_EnterReturnsTrue : 0);
	if (entered) { *entered = changed; changed = ImGui::IsItemEdited(); }
	// (a page that is entered with the pad puts the cursor on its first item, and a text field takes that for being chosen:
	// only the one the cursor was on already brings the keys)
	static ImGuiID was_on = 0;
	const ImGuiID item = ImGui::GetItemID();
	// (a field the cursor was put into is written in already, and accept does not reach it as a press: g_pad_press)
	const bool chosen = (g_pad_accept && (ImGui::IsItemActivated() || GImGui->NavActivatePressedId == item)) || (g_pad_press && ImGui::IsItemActive()), here = was_on == item;
	if (ImGui::IsItemFocused()) was_on = item;
	else if (here) was_on = 0;
	if (chosen && !here) ImGui::ClearActiveID();
	ImGui::PushID(label);
	if ((chosen && here) || open)
	{
		ImGui::ClearActiveID();
		keys = ScreenKeys();
		text = buf;
		ImGui::OpenPopup("##keys");
	}
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float fs = ImGui::GetFontSize(), w = std::min(vp->Size.x * 0.94f, fs * 46.0f);
	ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y - fs), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
	ImGui::SetNextWindowSize(ImVec2(w, 0));
	if (ImGui::BeginPopup("##keys", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
	{
		g_keys_open = true;
		const std::string before = text;
		const int key = typed_onto(text, most);
		ImGui::PushTextWrapPos(0.0f);
		ImGui::Text("%s_", text.c_str());
		ImGui::PopTextWrapPos();
		const bool end = screen_keys(keys, text, most, ImGui::GetContentRegionAvail().x, done) || key == 1;
		while (text.size() > most) last_letter_off(text);
		if (text != before) { std::snprintf(buf, size, "%s", text.c_str()); changed = true; }
		if (end && entered) { *entered = true; text.clear(); keys.begin = false; }
		if (key == 2 || (end && !entered)) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::PopID();
	return changed;
}

template <size_t N>
bool combo(Launcher &L, const char *label, int &value, const char *const (&items)[N])
{
	bool ch = false;
	// (Big Picture: left / right go through the choices, accept opens them as a list)
	int step = 0;
	if (g_console ? con_begin_combo(label, items[size_t(value)], &step) : ImGui::BeginCombo(label, items[size_t(value)]))
	{
		for (size_t i = 0; i < N; i++)
			if (ImGui::Selectable(items[i], int(i) == value)) { value = int(i); ch = true; }
		ui::EndCombo();
	}
	if (const int to = std::clamp(value + step, 0, int(N) - 1); to != value) { value = to; ch = true; }
	return edited(L, ch);
}

void help(const char *text)
{
	// (Big Picture: the explanation of the line under the cursor stands beside the panel, no mark behind the line)
	if (g_console)
	{
		if ((ImGui::IsItemFocused() && GImGui->NavCursorVisible) || ImGui::IsItemHovered()) g_console_help = text;
		return;
	}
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
	ui::SameLine();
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

// (the Linux build says some things in other words: src/platform/linux)
#ifdef _WIN32
constexpr bool kLinux = false;
#else
constexpr bool kLinux = true;
#endif

bool vulkan_available()
{
	HMODULE m = LoadLibraryA("vulkan-1.dll");
	if (!m) return false;
	FreeLibrary(m);
	return true;
}

// ---- pages ------------------------------------------------------------------------------------------------

// a game's ROM set is in the ROM folder (and its hard disk, where it has one)
bool rom_ready(Launcher &L, int game)
{
	const std::string &zip = L.s.game_rom(game);
	if (zip.empty() || GetFileAttributesA(exe_relative(zip).c_str()) == INVALID_FILE_ATTRIBUTES) return false;
	const char *set = game == kGameFury ? "cartfury" : game == kGameCalspeed ? "calspeed" : game == kGameRush ? "sfrush" : game == kGameRock ? "sfrushrk" : game == kGame2049 ? L.s.set_2049() : nullptr;
	return !set || GetFileAttributesA(exe_relative(seattle_chd_path(zip, set)).c_str()) != INVALID_FILE_ATTRIBUTES;
}

// The Games page's grid: a tile per game with its logo, its name and whether its ROM set is there. Choosing one makes it
// the game the pages are for and PLAY starts; a double click starts it at once. Chosen with a key or a pad, the focus
// goes on to PLAY: accept twice starts a game.
void game_tiles(Launcher &L)
{
	static const char *const names[kGameCount] = {"Cruis'n USA", "Cruis'n World", "Off Road Challenge", "Cruis'n Exotica", "California Speed",
	                                              "San Francisco Rush", "Rush The Rock", "Rush 2049", "CART Fury"};
	const float k = ImGui::GetFontSize() / 16.0f, gap = ImGui::GetStyle().ItemSpacing.x, line = ImGui::GetTextLineHeight();
	const int cols = ImGui::GetContentRegionAvail().x < 620 * k ? 3 : 5;
	const float tw = std::floor((ImGui::GetContentRegionAvail().x - gap * float(cols - 1)) / float(cols)), th = 136 * k;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	for (int i = 0; i < kGameCount; i++)
	{
		const int game = kGameOrder[i];
		const bool chosen = L.settings_game() == game, ready = rom_ready(L, game);
		if (i % cols) ui::SameLine();
		ImGui::PushID(game);
		const ImVec2 p = ImGui::GetCursorScreenPos();
		if (L.focus_req == 2 && chosen) ImGui::SetKeyboardFocusHere();
		if (ImGui::Selectable("##game", chosen, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(tw, th)))
		{
			select_game(L, game);
			if (ImGui::IsMouseDoubleClicked(0)) L.want_play = true;
			else if (!ImGui::IsMouseReleased(0)) L.focus_next = 3;
		}
		dl->AddRect(p, ImVec2(p.x + tw, p.y + th), ImGui::GetColorU32(chosen ? ImVec4(0.45f, 0.75f, 1.0f, 1) : ImVec4(0.45f, 0.55f, 0.75f, 0.35f)), 4 * k, 0, chosen ? 2 * k : 1.0f);
		const Launcher::Logo &logo = logo_of(L, game);
		const float box_w = tw - 28 * k, box_h = th - 2 * line - 30 * k;
		if (logo.tex)
		{
			const float s = std::min(box_w / float(logo.w), box_h / float(logo.h)), w = float(logo.w) * s, h = float(logo.h) * s;
			const ImVec2 a(p.x + (tw - w) * 0.5f, p.y + 9 * k + (box_h - h) * 0.5f);
			dl->AddImage(ImTextureID(intptr_t(logo.tex)), a, ImVec2(a.x + w, a.y + h), ImVec2(0, 0), ImVec2(1, 1), ready ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 110));
		}
		auto centred = [&](const char *text, float y, ImU32 colour) { dl->AddText(ImVec2(p.x + (tw - ImGui::CalcTextSize(text).x) * 0.5f, y), colour, text); };
		centred(names[i], p.y + th - 2 * line - 13 * k, ImGui::GetColorU32(ImGuiCol_Text));
		centred(ready ? "ready" : "ROM set missing", p.y + th - line - 8 * k, ready ? IM_COL32(140, 230, 140, 255) : IM_COL32(255, 204, 77, 255));
		ImGui::PopID();
	}
}

void page_home(Launcher &L)
{
	game_tiles(L);
	ImGui::Spacing();
	ImGui::TextDisabled("%s is chosen: the pages on the left are its settings, PLAY starts it.", game_title(L.settings_game()));
	own_settings_note(L);
	ImGui::Spacing();
	// One folder for the ROM sets of all games: "roms" beside the programs, or any other one.
	ui::SeparatorText("ROMs");
	{
		char folder[512];
		std::snprintf(folder, sizeof(folder), "%s", L.s.rom_folder.c_str());
		ImGui::SetNextItemWidth(ui::px(-220));
		if (edited(L, ImGui::InputText("ROM folder", folder, sizeof(folder)))) { L.s.rom_folder = folder; L.s.resolve_roms(); }
		ui::SameLine();
		if (ui::Button("Browse..."))
		{
			std::string pth = exe_relative(L.s.rom_folder);
			if (browse_folder(GetActiveWindow(), pth, "Choose the folder with crusnusa.zip, crusnwld.zip, offroadc.zip, crusnexo.zip, calspeed.zip, sfrush.zip, sfrushrk.zip, sf2049.zip or sf2049se.zip and cartfury.zip")) { L.s.rom_folder = pth; L.s.resolve_roms(); L.dirty = true; }
		}
		help("The folder that holds the games' ROM sets as MAME names them: crusnusa.zip, crusnwld.zip, offroadc.zip, crusnexo.zip, calspeed.zip, sfrush.zip, sfrushrk.zip, sf2049.zip or sf2049se.zip, cartfury.zip (merged, non-merged or split sets; the last five also need their hard disks, calspeed\\calspeed.chd, sfrush\\sfrush.chd, sfrushrk\\sfrushrk.chd, sf2049\\sf2049.chd and cartfury\\cartfury.chd, in the same folder as MAME keeps them, or the .chd files right beside the zips). "
		     "\"roms\" is a folder of that name beside the programs; any other folder can be chosen. A game whose set is missing cannot be started.");
		struct RomRow { int game; const char *name; const std::string *path; } const roms[] = {
			{kGameUsa, "Cruis'n USA", &L.s.rom_usa}, {kGameWorld, "Cruis'n World", &L.s.rom_world},
			{kGameOffroad, "Off Road Challenge", &L.s.rom_offroad}, {kGameExotica, "Cruis'n Exotica", &L.s.rom_exotica},
			{kGameCalspeed, "California Speed", &L.s.rom_calspeed},
			{kGameRush, "San Francisco Rush", &L.s.rom_rush}, {kGameRock, "San Francisco Rush The Rock", &L.s.rom_rock},
			{kGame2049, "San Francisco Rush 2049", &L.s.rom_2049}, {kGameFury, "CART Fury", &L.s.rom_fury}};
		for (const RomRow &r : roms)
		{
			if (r.game != L.settings_game()) continue;
			const bool there = GetFileAttributesA(exe_relative(*r.path).c_str()) != INVALID_FILE_ATTRIBUTES;
			if (!there) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s: %s is not in this folder", r.name, L.s.zip_name(r.game));
			else ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "%s: %s found", r.name, r.path->substr(r.path->find_last_of("/\\") + 1).c_str());
			if (const char *set = r.game == kGameFury ? "cartfury" : r.game == kGameCalspeed ? "calspeed" : r.game == kGameRush ? "sfrush" : r.game == kGameRock ? "sfrushrk" : r.game == kGame2049 ? L.s.set_2049() : nullptr)
			{
				// (and its hard disk, in a folder of the set's name beside the zip or right beside it)
				const std::string chd = seattle_chd_path(*r.path, set);
				if (GetFileAttributesA(exe_relative(chd).c_str()) == INVALID_FILE_ATTRIBUTES)
					ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s: the hard disk is not in this folder: %s\\%s.chd, or %s.chd beside the zip", r.name, set, set, set);
				else ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "%s: %s%s.chd found", r.name, chd.find(std::string(set) + "/" + set) != std::string::npos ? (std::string(set) + "\\").c_str() : "", set);
			}
		}
	}
	ui::SeparatorText("Startup");
	edited(L, ui::Checkbox("Hide the power-up tests (loading picture, about two seconds)", &L.s.fast_boot));
	help("The arcade board tests its ROMs, RAM and sound board at every start. On: they run at full speed behind a loading picture until the first attract image. Both games start with pre-calibrated controls.");
	edited(L, ui::Checkbox("Show this launcher at startup", &L.s.show_launcher));
	help("Off by default: the game programs start their game. MidV Recomp Launcher always opens here. The game executables start directly when this is off; hold Shift to open the launcher.");
	ui::SeparatorText("Pause menu");
	edited(L, ui::Checkbox("Pause menu as a window (this launcher's pages)", &L.s.pause_window));
	help("Off: Pause opens the game's menu, which comes in from the right edge over the picture and is made for a pad or the wheel.\nOn: Pause opens this launcher's pages in a window over the picture, for the mouse. The settings are the same in both.");
	edited(L, ui::Checkbox("Menu sounds", &L.s.menu_sounds));
	help("The sounds of Big Picture and of the games' pause menu.");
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
	t.tex = make_picture(px.data(), t.w, t.h, false);
	return t;
}

void bezel_free(Launcher &L)
{
	for (auto &kv : L.bezel_thumbs) free_picture(kv.second.tex);
	L.bezel_thumbs.clear();
}

// One frame per game, chosen from the PNGs in the folder "bezels" (video/bezel.h).
void bezel_section(Launcher &L)
{
	VideoSettings &v = L.s.video;
	ui::SeparatorText("Bezel");
	const double now = ImGui::GetTime();
	if (now - L.bezel_listed > 2.0)
	{
		L.bezel_list = bezel_files();
		L.bezel_listed = now;
		// (a file that was changed, replaced or taken away is read again)
		for (auto it = L.bezel_thumbs.begin(); it != L.bezel_thumbs.end();)
		{
			if (file_stamp(bezel_path(it->first)) == it->second.stamp) { ++it; continue; }
			free_picture(it->second.tex);
			it = L.bezel_thumbs.erase(it);
		}
	}
	const float picture = v.aspect == AspectMode::Wide169 ? 16.0f / 9.0f : v.aspect == AspectMode::Wide219 ? 21.0f / 9.0f : 4.0f / 3.0f;
	struct Row { const char *game; std::string *file; } rows[] = {{"Cruis'n USA", &v.bezel_usa}, {"Cruis'n World", &v.bezel_world}, {"Off Road Challenge", &v.bezel_offroad}, {"Cruis'n Exotica", &v.bezel_exotica}, {"California Speed", &v.bezel_calspeed},
		{"San Francisco Rush", &v.bezel_rush}, {"San Francisco Rush The Rock", &v.bezel_rock}, {"San Francisco Rush 2049", &v.bezel_2049}, {"CART Fury", &v.bezel_fury}};
	for (const Row &r : rows)
	{
		if (&r - rows != game_order_index(shown(L).game)) continue;
		ImGui::PushID(r.game);
		std::string &file = *r.file;
		ImGui::SetNextItemWidth(ui::px(300));
		if (ui::BeginCombo("Bezel", file.empty() ? "None" : file.c_str()))
		{
			if (ImGui::Selectable("None", file.empty())) { file.clear(); L.dirty = true; }
			for (const std::string &f : L.bezel_list)
			{
				const Launcher::BezelThumb &t = bezel_thumb(L, f);
				const std::string label = f + (t.err.empty() ? "   (screen " + bezel_shape(t.aspect) + ")" : "   (not usable)");
				if (ImGui::Selectable(label.c_str(), f == file)) { file = f; L.dirty = true; }
			}
			ui::EndCombo();
		}
		if (!file.empty())
		{
			const bool there = std::find(L.bezel_list.begin(), L.bezel_list.end(), file) != L.bezel_list.end();
			const Launcher::BezelThumb *t = there ? &bezel_thumb(L, file) : nullptr;
			if (t && t->tex)
			{
				ImGui::Image(ImTextureID(intptr_t(t->tex)), ui::px(240.0f, 240.0f * float(t->h) / float(t->w)));
				ui::SameLine();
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
	if (ui::Button("Open bezel folder"))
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
	const Shown g = shown(L);
	own_settings_note(L);
	ui::SeparatorText("Presets");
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
		if (ui::Button("Original", ui::px(180, 34))) preset(Settings::kPresetOriginal);
		if (original) ImGui::PopStyleColor();
		ui::SameLine();
		if (modern) ImGui::PushStyleColor(ImGuiCol_Button, on);
		if (ui::Button("Modern", ui::px(180, 34))) preset(Settings::kPresetModern);
		if (modern) ImGui::PopStyleColor();
		help("Original: the cabinet's picture and pace - 4:3 at 512x400 from the software renderer, the game's own draw distance, models, "
		     "shadows and textures, no corrections, 57.9 pictures a second with the game's slowdowns, the opponents "
		     "as the game sets them. "
		     "Modern: every enhancement on - widescreen content on a wide aspect, the longest draw distance, full models, perspective-correct "
		     "textures, exact polygon corners, depth-tested cars, soft shadows, the corrections. "
		     "Both set the switches below (and game timing and rubber band on the Game page); each can still be changed afterwards. "
		     "Window, monitor and the picture-tube look are left alone. Supersampling is in neither preset: both switch it off, "
		     "and it can be switched on on top of either. Applies when the game is started.");
	}
	ui::SeparatorText("Renderer");
	static const char *const rend[] = {"CPU (software rasterizer)", "OpenGL 4.5", "Vulkan 1.1"};
	int r = int(L.in_game ? L.pending_renderer : v.renderer);
	if (combo(L, "Renderer", r, rend))
	{
		if (L.in_game) L.pending_renderer = Renderer(r);
		else v.renderer = Renderer(r);
	}
	help("OpenGL and Vulkan render on the GPU at the internal resolution below. The CPU renderer is the exact reference "
	     "rasterizer, always at the original 512x400.");
	if (Renderer(r) == Renderer::Vulkan && !vulkan_available()) ImGui::TextColored(ImVec4(1, 0.6f, 0.2f, 1), kLinux ? "No Vulkan on this system: the game falls back to OpenGL." : "vulkan-1.dll not found: the game falls back to OpenGL.");

	ui::SeparatorText("Window");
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
		if (ui::BeginCombo("Monitor", monitor_label(mons[size_t(cur)], cur).c_str()))
		{
			for (size_t i = 0; i < mons.size(); i++)
				if (ImGui::Selectable(monitor_label(mons[i], int(i)).c_str(), int(i) == cur))
				{
					v.monitor = int(i);
					v.monitor_device = mons[i].device;
					L.dirty = true;
				}
			ui::EndCombo();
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
	if (ui::BeginCombo("Window resolution", cur))
	{
		for (const Preset &p : presets)
			if (ImGui::Selectable(p.name, p.w == v.window_w && p.h == v.window_h)) { v.window_w = p.w; v.window_h = p.h; L.dirty = true; }
		ui::EndCombo();
	}
	ImGui::SetNextItemWidth(ui::px(120));
	edited(L, ImGui::InputInt("Width", &v.window_w, 0, 0));
	ui::SameLine();
	ImGui::SetNextItemWidth(ui::px(120));
	edited(L, ImGui::InputInt("Height", &v.window_h, 0, 0));
	v.window_w = std::clamp(v.window_w, 320, 16384);
	v.window_h = std::clamp(v.window_h, 240, 16384);
	ImGui::EndDisabled();

	edited(L, ui::Checkbox("Integer scaling", &v.integer_scale));
	edited(L, ui::Checkbox("Smooth scaling to the window", &v.smooth_output));
	if (g.vunit) edited(L, ui::Checkbox("Hide the mouse pointer over the game", &v.hide_mouse));

	ui::SeparatorText("Aspect ratio and widescreen");
	bool gpu = Renderer(r) != Renderer::Cpu;
	static const char *const aspects[] = {"4:3 (original)", "16:9", "21:9", "Stretch to window"};
	int a = int(v.aspect);
	if (combo(L, "Aspect ratio", a, aspects)) v.aspect = AspectMode(a);
	help("Shape of the picture in the window. 16:9 and 21:9 stretch the 4:3 image unless real widescreen below is on.");
	ImGui::BeginDisabled(!gpu);
	edited(L, ui::Checkbox("Real widescreen (show more of the world at the sides)", &v.widescreen_hack));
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

	bezel_section(L);

	ui::SeparatorText("Image quality");
	ImGui::BeginDisabled(!gpu);
	int sc = v.internal_scale;
	ImGui::SetNextItemWidth(ui::px(300));
	if (edited(L, ui::SliderInt("Internal resolution", &sc, 1, 8, "%dx"))) v.internal_scale = sc;
	ui::SameLine();
	ImGui::TextDisabled("%d x %d", g.cols * v.internal_scale, g.rows * v.internal_scale);
	help("Multiple of the cabinet's own picture. Geometry is rendered smoothly at this size; textures stay point-sampled unless filtering is on.");
	if (g.vunit) edited(L, ui::Checkbox("Texture filtering (bilinear)", &v.texture_filter));
	ImGui::EndDisabled();
	if (g.vunit) help("The V-Unit board takes the nearest texel. Cruis'n Exotica's board filters its textures itself, always: there the setting changes nothing.");
	bool ss = v.supersampling > 1;
	ImGui::BeginDisabled(!gpu);
	if (edited(L, ui::Checkbox("Supersampling", &ss))) v.supersampling = ss ? 2 : 1;
	help("With an internal resolution above 1x the picture is rendered finer than set - up to twice the window's resolution - and averaged down. "
	     "Smooths every edge and every texture, and stops the flicker of fine detail in the distance. Costs graphics memory and fill rate; "
	     "at 1x (the arcade's own pixels) it does nothing. Off by default and in no preset: up to four times the pixels of the "
	     "internal resolution set, which is too much for many graphics cards.\n"
	     "California Speed, the Rush games and CART Fury draw every pixel with the Voodoo card's whole pipeline: there the finer picture costs the "
	     "graphics card the most. If one of them slows down, switch this off first - the internal resolution then is what is set.");
	if (gpu && ss && v.internal_scale > 1)
	{
		// what the game renders at (render_scale, main_win.cpp): the rows of its window decide, in fullscreen the monitor's
		int rows = v.window_h;
		if (v.window_mode == WindowMode::Fullscreen && !mons.empty()) rows = mons[size_t(find_monitor(mons, v.monitor_device, v.monitor))].height;
		const int base = g.r2049 ? 480 : 400;   // (render_scale: the Seattle games' programs count 400 rows, Rush 2049's 480)
		const int sc = std::clamp((2 * rows + base - 1) / base, v.internal_scale, std::min(16, v.internal_scale * 2));
		if (sc > v.internal_scale)
			ImGui::TextDisabled("      on %d rows: rendered at %dx, %g times the pixels of %dx", rows, sc,
			                    double(sc * sc) / double(v.internal_scale * v.internal_scale), v.internal_scale);
	}
	if (g.vunit) edited(L, ui::Checkbox("Perspective-correct textures", &v.perspective));
	if (g.vunit) help("The arcade board steps through a texture evenly along the screen, so the texture bends and swims on polygons that lead away from "
	     "the camera (road, walls, large signs). With the game's own depth of each polygon the texture is laid on it as it lies in the world. "
	     "Applies when the game is started. Cruis'n Exotica's board lays its textures correctly itself: there the setting changes nothing.");
	if (g.vunit) edited(L, ui::Checkbox("Exact polygon corners (no pixel grid)", &v.subpixel));
	if (g.vunit) help("The cabinet puts every corner of a polygon on a whole pixel of its 512x400 picture. At a higher internal resolution each "
	     "corner then still jumps by a whole arcade pixel - four or eight pixels of the picture: edges tremble, and what stands at the "
	     "roadside wobbles as it comes nearer. On: the corners lie where the game computed them, before it rounded. All three games; "
	     "at 1x and with the software renderer it does nothing. Applies when the game is started. Cruis'n Exotica's board keeps the exact "
	     "corners itself: there the setting changes nothing.");
	if (g.usa || g.world) edited(L, ui::Checkbox("Smooth camera behind the car", &v.smooth_camera));
	if (g.usa || g.world) help("Views 2 and 3: the games turn this camera in steps of a third of a degree, so the background stands still for a few pictures and "
	     "then jerks sideways. On: it turns evenly, as in view 1. Only the picture changes, not the way the car drives. Applies when the game is started.");
	if (g.vunit || g.exotica) edited(L, ui::Checkbox("Fade in at the draw distance", &v.distance_fade));
	if (g.vunit || g.exotica) help("Scenery and cars fade in over the last part of the draw distance instead of appearing at once. Applies when the game is started. "
	     "Cruis'n Exotica: what the game brings in at its draw distance fades in over half a second, with the game's own see-through "
	     "drawing (as the game itself fades in a new stretch of track), at any draw distance and with every renderer.");
	if (g.rushes) edited(L, ui::Checkbox("Fade in at the draw distance", &v.distance_fade));
	if (g.rushes) help("With a draw distance above 100 %: scenery and cars fade in over the last part of the draw distance instead of appearing at once. "
	     "Nothing more is drawn for it, and within the cabinet's own distance everything stays as it is.");
	static const char *const looks[] = {"As rendered", "Picture tube (scanlines, mask)"};
	int look = v.look == 2 ? 1 : 0;
	if (combo(L, "Picture", look, looks)) v.look = look ? 2 : 0;
	ImGui::BeginDisabled(v.look == 0);
	edited(L, ui::SliderInt("Picture strength", &v.look_strength, 0, 100, "%d%%"));
	ImGui::EndDisabled();
	help("What is done to the finished picture. "
	     "Picture tube: the look of the cabinet's monitor - scanlines between the rows, a colour mask, darker corners; best at 4x or more.");
	ImGui::EndDisabled();

	ui::SeparatorText("Frame pacing");
	if (g.vunit) pacing_help();
	if (g.vunit) edited(L, ui::Checkbox("Display sync (smoothest, changes the game's speed)", &v.display_sync));
	if (g.vunit) help("The arcade board draws 57.9 pictures per second, which fits no PC display: with VSync a picture is shown twice about twice a second, "
	     "without VSync the picture tears. Display sync computes exactly one game frame per display refresh instead, so every picture is "
	     "shown equally long. The game then runs at the display's pace: 3.6 % faster on a 60 Hz display (the sound follows). Used when the "
	     "display rate is within 6 % of a multiple of 57.9 Hz (60, 120, 175 Hz ...); otherwise the exact arcade speed is kept. Turns VSync on. "
	     "Off by default and in both presets: the game then runs at its own speed.");
	ImGui::BeginDisabled(g.vunit && v.display_sync);
	edited(L, ui::Checkbox("VSync", &v.vsync));
	ImGui::EndDisabled();
	edited(L, ui::Checkbox("Low input lag (driver at most one frame behind)", &v.frame_ahead_limit));
	help("The graphics driver otherwise queues several frames: the picture then follows the wheel about 35 ms later, and at high internal "
	     "resolutions single pictures are shown a refresh early or late.");

	ui::SeparatorText("Detail in the distance");
	if (!g.calspeed)
	{
		static const int steps[] = {25, 50, 75, 100, 150, 200, 300, 400, 500, 600};
		static const char *const names[] = {"25% (fastest, objects vanish early)", "50%", "75%", "100% (original)", "150%", "200%", "300%", "400%", "500%", "600% (maximum)"};
		int cur = 3;
		// (San Francisco Rush, The Rock, Rush 2049 and CART Fury keep their own distances below 100 %: the steps from 100 % on)
		const int first = g.rushes || g.fury ? 3 : 0;
		for (int i = first; i < 10; i++) if (steps[i] == v.draw_distance) cur = i;
		if (ui::BeginCombo("Draw distance", names[cur]))
		{
			for (int i = first; i < 10; i++)
				if (ImGui::Selectable(names[i], i == cur)) { v.draw_distance = steps[i]; L.dirty = true; }
			ui::EndCombo();
		}
		help("Below 100% far objects are dropped earlier (faster). Above 100% detailed models are kept at greater distances and traffic stays "
		     "active further out (slower on weak hardware). Cruis'n Exotica: more of the track is loaded ahead, its scenery is brought in "
		     "and drawn that much further out, and the game's store of objects is made larger for it. San Francisco Rush, The Rock and "
		     "Rush 2049: the scenery and the other cars are drawn that much further out. CART Fury: more of the track ahead is drawn. Takes effect at the next start of the game.");
	}
	ImGui::BeginDisabled(!gpu);
	edited(L, ui::Checkbox("Full detail at any distance (no level of detail)", &v.no_lod));
	help("The games draw far things more crudely and switch as they come near. Cruis'n World: the road and the scenery along it get "
	     "simpler polygons beyond a distance (the far road is a plain dark surface), the cars cruder models. Cruis'n USA: the cars only "
	     "(already off there from a draw distance of 200 % on). Off Road Challenge: the trucks and the scenery along the track. "
	     "Cruis'n Exotica: far scenery, and the cars, which far away also lose their wheels, driver and shadow. On: always the full version. About half as many polygons again in "
	     "Cruis'n World. Takes effect at the next start of the game.");
	ImGui::EndDisabled();

	if (!g.seattle)
	{
	ui::SeparatorText("Shadows");
	ImGui::BeginDisabled(!gpu);
	static const char *const shadows[] = {"Original (dithered raster quads)", "Modern (soft shadows)", "Off"};
	int sh = int(v.shadows);
	if (combo(L, "Shadow style", sh, shadows)) v.shadows = ShadowMode(sh);
	help("The arcade draws car shadows as dithered pixel patterns. Modern replaces them with a smooth blended shadow at the internal resolution. F4 cycles the style in game. "
	     "Cruis'n Exotica draws them as a half see-through picture with stepped edges; Modern: as dark as set, its edges as soft as set.");
	ImGui::BeginDisabled(v.shadows != ShadowMode::Modern);
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Shadow darkness", &v.shadow_strength, 0, 100, "%d%%"));
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Shadow softness", &v.shadow_softness, 0, 100, "%d"));
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	if (!gpu) ImGui::TextDisabled("Modern shadows need the OpenGL or Vulkan renderer.");
	}

	if (!g.exotica) ui::SeparatorText("Corrections to the original picture");
	if (g.world) edited(L, ui::Checkbox("Clean sky pictures", &v.clean_sky));
	if (g.world) help("The sky pictures in Cruis'n World's ROM contain single wrong pixels: dark dots in the clouds, easy to see in Hawaii. "
	     "On: each such pixel takes the colour of its neighbour. Off: the pictures as they are on the cabinet.");
	ImGui::BeginDisabled(!gpu);
	if (g.seattle) edited(L, ui::Checkbox("Smooth colours, no dithering", &v.no_dither));
	if (g.seattle) help("These games' graphics chip (a 3dfx Voodoo) keeps only 16-bit colours and covers the steps with a fine pattern of "
	     "dots, which a high resolution makes plain to see: on smoke, dust, tyre trails, the sky and the scenery far away. On: the "
	     "colours are mixed at full depth and the pattern is gone. Off: the pattern as on the cabinet. Not with the software renderer.");
	if (g.vunit) edited(L, ui::Checkbox("Clean edges of car parts (wing mirrors)", &v.clean_cutouts));
	if (g.vunit) help("A car's cut-out parts read a rectangle of the texture sheet that catches the edge of the parts next to them: a few dark dots "
	     "in the air beside a wing mirror, on the cabinet as well. On: those texels are not drawn. Not with the software renderer.");
	if (g.usa || g.world) edited(L, ui::Checkbox("Sort car parts by depth", &v.car_depth));
	if (g.usa || g.world) help("The games paint a car's parts in a fixed order - far wheels, body, near wheels - so a wheel shows over the body when the car "
	     "rolls on a kerb or spins (on the cabinet as well, a few pixels wide; at a high resolution it is a wide band). On: the parts "
	     "hide each other by the depth the game itself computes. Cruis'n USA and Cruis'n World; not with the software renderer. "
	     "(Cruis'n Exotica's board has a depth buffer of its own: nothing to correct there.)");
	if (g.vunit) edited(L, ui::Checkbox("Hide cars behind ground and scenery (depth test)", &v.scene_depth));
	if (g.vunit) help("The games paint the scene back to front, object by object, and a car goes in after the piece of ground it stands on: just "
	     "behind a crest its wheels show over the hill for a few pictures, and a car can show over a wall or a sign it is behind. On: every "
	     "pixel of a car is compared with the depth of the ground and scenery painted before it, and is left out where those are nearer. "
	     "Not the car right in front of the camera. All three games; not with the software renderer. Applies when the game is started. "
	     "(Cruis'n Exotica's board has a depth buffer of its own: nothing to correct there.)");
	ImGui::EndDisabled();

	ui::SeparatorText("Textures");
	edited(L, ui::Checkbox("Export textures while playing", &v.export_textures));
	help("Writes every picture the game draws to textures/usa/dump or textures/world/dump next to the program, each as a PNG of its own size (tex_<hash>.png), and lists "
	     "where it belongs in pictures.txt. Only what you see gets exported: play every track, car and screen. Upscale the PNGs with any tool, "
	     "keep their names and proportions. The export is switched here only (there is no key for it in the game). "
	     "Cruis'n Exotica writes to textures/exotica/dump, a file per picture and palette.");
	if (g.vunit) edited(L, ui::Checkbox("Export every palette variant (car colours etc.)", &v.export_variants));
	if (g.vunit) help("On: a picture is one set of texels in one palette, so a car in five colours is five files, and a cliff that the game paints as rock "
	     "and as foliage is two; the replacement is chosen by the palette in use, which gives the right colours. Off: one file per set of "
	     "texels in the first colours seen - fewer files, but a replacement then shows those colours everywhere the texels are drawn.");
	ImGui::BeginDisabled(!gpu);
	{
		bool &on = g.fury ? v.replace_textures_fury : g.r2049 ? v.replace_textures_2049 : g.rock ? v.replace_textures_rock : g.rush ? v.replace_textures_rush : g.calspeed ? v.replace_textures_calspeed :
		           g.exotica ? v.replace_textures_exotica : g.offroad ? v.replace_textures_offroad : g.world ? v.replace_textures_world : v.replace_textures_usa;
		edited(L, ui::Checkbox("Use replacement textures", &on));
	}
	help("A pack file (pack.ctp, built from the upscaled PNGs with tools/texpack/mkpack.py, for Cruis'n Exotica mkpack_exo.py) in textures/<game>/replace "
	     "is drawn instead of the original textures. "
	     "Takes effect at the next start of the game. See docs/TEXTURES.md.");
	edited(L, ui::Checkbox("Smooth replacement textures in the distance (mipmaps, anisotropic filter)", &v.texture_mipmaps));
	help("On: where a replacement texture is drawn smaller than it is - far away, or at a flat angle like the road - its texels are averaged "
	     "(smaller levels of the pack, 16x anisotropic filter): calm in motion. Off: the full texture is read point by point there - grainier "
	     "and sharper in a still picture, flickering in motion, a quarter less graphics memory. Up close there is no difference. "
	     "This is not the games' level of detail (models and road), which has its own switch.");
	if (ui::Button("Open texture folder"))
	{
		std::string d = exe_relative("textures");
		CreateDirectoryA(d.c_str(), nullptr);
		for (const char *game : {"/usa", "/world", "/offroad", "/exotica", "/calspeed", "/rush", "/rock", "/rush2049", "/cartfury"})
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
	if (ui::Button("Save settings##video", ui::px(180, 34)))
	{
		L.dirty = false;
		L.status = save_settings(L) ? "Saved." : "Saving failed.";
	}
	if (!L.status.empty()) { ui::SameLine(); ImGui::TextDisabled("%s", L.status.c_str()); }
}

// How many channels Windows' playback device is set to, for the Audio page: asked for again every two seconds while the
// page shows, on a thread of its own (it may be changed in Windows meanwhile). -1: not known yet, 0: no device.
int playback_channels()
{
	static std::atomic<int> channels{-1};
	static std::atomic<bool> asking{false};
	static double asked = -10.0;
	const double now = double(GetTickCount64()) / 1000.0;
	if (now - asked > 2.0 && !asking.exchange(true))
	{
		asked = now;
		std::thread([] { channels = AudioOut::device_channels(); asking = false; }).detach();
	}
	return channels;
}

void page_audio(Launcher &L)
{
	AudioSettings &a = L.s.audio;
	edited(L, ui::Checkbox("Sound enabled", &a.enabled));
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Volume", &a.volume, 0, 200, "%d%%"));
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Buffered audio (ms)", &a.latency_ms, 20, 300));
	help("How much sound is kept queued. Lower = less delay but more risk of crackle on a slow system.");
	const Shown g = shown(L);
	if (g.rushes)
	{
		ui::SeparatorText("Stereo or 5.1");
		static const char *const outputs[] = {"Stereo", "Surround 5.1"};
		int out = a.surround ? 1 : 0;
		ImGui::SetNextItemWidth(ui::px(300));
		if (combo(L, "Stereo / surround 5.1", out, outputs)) a.surround = out != 0;
		help(g.r2049 ? "The cabinet has five speakers: a pair above the monitor, a pair in the headrest and a woofer in the seat. Surround puts "
		               "each on its own channel. The system's playback device must be set to 5.1 or 7.1, else the game plays in stereo."
		             : "The cabinet has a front pair, a rear pair and a speaker in the seat (4.1). Surround puts each on its own channel. "
		               "The system's playback device must be set to 5.1 or 7.1, else the game plays in stereo.");
		// (whether 5.1 comes out is Windows' setting: said here, not found out by listening)
		if (const int have = playback_channels(); have >= 6)
			ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), kLinux ? "The playback device is set to %s: 5.1 can be played." : "Windows' playback device is set to %s: 5.1 can be played.", have == 8 ? "7.1" : have == 6 ? "5.1" : "more than 5.1");
		else if (have > 0)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, a.surround ? ImVec4(1, 0.8f, 0.3f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			if (kLinux) ImGui::TextWrapped("The playback device is set to %d channel%s: for 5.1, set it to 5.1 in the system's sound settings; until then the game plays in stereo.", have, have == 1 ? "" : "s");
			else ImGui::TextWrapped(a.surround ? "Windows' playback device is set to %d channel%s: the game plays in stereo until it is set to 5.1 in Windows' sound settings."
			                              : "Windows' playback device is set to %d channel%s: for 5.1, set it to 5.1 in Windows' sound settings as well.", have, have == 1 ? "" : "s");
			ImGui::PopStyleColor();
		}
		if (a.surround)
		{
			edited(L, ui::Checkbox("Seat speaker on the subwoofer channel", &a.surround_lfe));
			help(g.r2049 ? "On: the woofer's channel goes to the subwoofer. Off: it plays on the two front speakers."
			             : "On: the low part of all four channels goes to the subwoofer, as the cabinet's amplifier feeds the seat's speaker. "
			               "Off: the subwoofer channel stays empty, for a system that sends the bass there itself.");
		}
		if (g.r2049)
		{
			edited(L, ui::Checkbox("Woofer: bass only", &a.woofer_lowpass));
			help("The game's woofer channel carries the whole sound and is far louder than the other four. On an ordinary pair of "
			     "speakers it covers them and hardly any stereo is left. On: only its bass (below 120 Hz) is played, and left and "
			     "right are heard again. Off: as the board gives it, and as MAME plays it.");
			ImGui::SetNextItemWidth(ui::px(300));
			edited(L, ui::SliderInt("Music", &a.music_level, 25, 200, "%d%%"));
			help("How loud the music is. The game mixes it far below the engines in a race. 100 %: as the game does it, and as MAME "
			     "plays it. A change is heard from the next piece of music on.");
		}
		ui::SeparatorText("Mixer");
		static const char *const rush_names[] = {"Front left", "Front right", "Rear left", "Rear right", "Seat"};
		static const char *const r49_names[] = {"Front left", "Front right", "Headrest left", "Headrest right", "Woofer"};
		const char *const *names = g.r2049 ? r49_names : rush_names;
		for (int i = 0; i < AudioSettings::kSpeakers; i++)
		{
			const bool seat = i == AudioSettings::kSpeakers - 1;
			if (seat && !g.r2049 && !(a.surround && a.surround_lfe)) continue;   // (Rush and The Rock have no channel for it: only surround makes one)
			ImGui::PushID(i);
			char label[64];
			std::snprintf(label, sizeof(label), "%s: volume", names[i]);
			ImGui::SetNextItemWidth(ui::px(300));
			edited(L, ui::SliderInt(label, &a.mix_level[i], 0, 200, "%d%%"));
			if (!a.surround || (seat && g.r2049 && !a.surround_lfe))   // (surround has a channel for each; Rush 2049's woofer without one plays in front)
			{
				std::snprintf(label, sizeof(label), "%s: place in stereo", names[i]);
				const int p = a.mix_position[i];
				char place[16];
				if (p) std::snprintf(place, sizeof(place), "%s %d", p < 0 ? "L" : "R", std::abs(p)); else std::snprintf(place, sizeof(place), "both");
				ImGui::SetNextItemWidth(ui::px(300));
				edited(L, ui::SliderInt(label, &a.mix_position[i], -100, 100, place));
				help("Where this speaker is heard: L 100 only on the left, both on the two sides alike, R 100 only on the right.");
			}
			ImGui::PopID();
		}
		if (ui::Button("Default mix"))
		{
			const AudioSettings d;
			for (int i = 0; i < AudioSettings::kSpeakers; i++) { a.mix_level[i] = d.mix_level[i]; a.mix_position[i] = d.mix_position[i]; }
			a.woofer_lowpass = d.woofer_lowpass;
			a.music_level = d.music_level;
			L.dirty = true;
		}
		help(g.r2049 ? "Every speaker at 100 % and in its own place, the woofer with its bass only, the music at 200 %." : "Every speaker at 100 % and in its own place: the mix the game had before there was a mixer.");
	}
	else
	{
		ui::SeparatorText("Stereo or 5.1");
		ImGui::TextWrapped(g.vunit ? "This game's board has one sound channel: it plays on both speakers. 5.1 is there in San Francisco Rush, The Rock and Rush 2049."
		                           : "This game's board has two sound channels: stereo. 5.1 is there in San Francisco Rush, The Rock and Rush 2049.");
	}
	ImGui::Spacing();
	if (ui::Button("Default (all sound settings)")) { a = AudioSettings(); L.dirty = true; }
	help("Sets this page back: sound on, volume 100 %, 60 ms, stereo, the mix as the game makes it.");
	ImGui::Spacing();
	ImGui::TextWrapped(g.r2049 ? "The sound board's program is interpreted; its stream is resampled to 48 kHz for the system's mixer."
	                           : "The sound board's program runs as translated x86 code; its stream is resampled to 48 kHz for the system's mixer.");
}

// ---- controls ------------------------------------------------------------------------------------------------

void end_capture(Launcher &L) { L.cap = Launcher::Cap::None; L.cap_action.clear(); }

// How long a key or button capture waits: then it ends by itself, binding nothing. (So that every key can be bound -
// Esc and Enter too, which the user needs: no key cancels it.) The steering and pedals wait longer and Esc cancels them.
constexpr double kCaptureSeconds = 5.0, kAxisCaptureSeconds = 15.0;

void start_capture(Launcher &L, Launcher::Cap kind, const std::string &action, bool steer_left = true, int slot = 0)
{
	L.cap = kind;
	L.cap_action = action;
	L.cap_slot = slot;
	L.cap_steer_left = steer_left;
	L.cap_started = now_sec();
	L.ctl.begin_capture();
	L.cap_live = 0;
	if (kind == Launcher::Cap::Key) L.ctl.poll_capture_key();     // arm the edge detector
}

// The analog binding an axis capture fills: "steer", "accel", "brake" or "clutch"
AxisBinding &axis_target(Launcher &L, const std::string &action)
{
	ControlSettings &c = L.s.controls;
	return action == "steer" ? c.steer : action == "accel" ? c.accel : action == "clutch" ? c.clutch : c.brake;
}

void capture_popup(Launcher &L)
{
	if (L.cap == Launcher::Cap::None) return;
	ImGui::OpenPopup("Bind input");
	ImVec2 c = ImGui::GetMainViewport()->GetCenter();
	ImGui::SetNextWindowPos(c, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ui::px(520, 0));
	// (no navigation inside: Enter, Space or the pad's accept are what is being bound, not a press of "Cancel")
	if (!ImGui::BeginPopupModal("Bind input", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav)) return;

	bool analog = L.cap == Launcher::Cap::Axis;
	const char *what = L.cap_action.c_str();
	if (analog)
	{
		if (L.cap_action == "steer") ImGui::TextWrapped("Turn the wheel (or move the stick) all the way to the %s.", L.cap_steer_left ? "LEFT" : "RIGHT");
		else if (L.cap_action == "accel") ImGui::TextWrapped("Press the ACCELERATOR pedal (or trigger) fully.");
		else if (L.cap_action == "clutch") ImGui::TextWrapped("Press the CLUTCH pedal fully.");
		else ImGui::TextWrapped("Press the BRAKE pedal (or trigger) fully.");
		ImGui::TextDisabled("Every attached controller is listened to. The first axis that moves clearly is bound; its direction is learnt.");
	}
	else if (L.cap == Launcher::Cap::Key)
		ImGui::Text("Press the key for \"%s\".", what);
	else
		ImGui::Text("Press a button (or hat direction) on any controller for \"%s\".", what);
	const double limit = analog ? kAxisCaptureSeconds : kCaptureSeconds, left = limit - (now_sec() - L.cap_started);
	if (L.cap == Launcher::Cap::Key)
		ImGui::TextDisabled("Any key, Esc and Enter too. Nothing pressed for %.0f s: nothing changes (%.0f).", limit, std::ceil(std::max(0.0, left)));
	else
		ImGui::TextDisabled("Esc cancels; nothing within %.0f s, too (%.0f).", limit, std::ceil(std::max(0.0, left)));
	ImGui::Spacing();
	ImGui::ProgressBar(std::clamp(float((now_sec() - L.cap_started) / limit), 0.0f, 1.0f), ImVec2(-1, ui::px(6)), "");
	bool done = ui::Button("Cancel", ui::px(120, 0));   // (the mouse; the popup takes no keys or pad buttons for itself)

	// a key or button into the action's list: replaces the one clicked (cap_slot), or comes after the others ("+");
	// a list that has it already keeps it once
	auto put = [&](std::string &list, const std::string &one) {
		std::vector<std::string> v = split_bindings(list);
		if (L.cap_slot >= 0 && L.cap_slot < int(v.size())) v[size_t(L.cap_slot)] = one;
		else v.push_back(one);
		std::vector<std::string> u;
		for (const std::string &x : v) if (std::find(u.begin(), u.end(), x) == u.end()) u.push_back(x);
		list = join_bindings(u);
	};
	if (done) {}
	else if (L.cap != Launcher::Cap::Key && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) done = true;
	else if (L.cap == Launcher::Cap::Key && now_sec() - L.cap_started > 0.25)
	{
		std::string k = L.ctl.poll_capture_key();
		if (!k.empty())
		{
			std::string &list = L.s.controls.key[L.cap_action];
			if (split_bindings(list).empty()) list.clear();   // ("NONE")
			put(list, k);
			L.dirty = true; done = true;
		}
	}
	else if (L.cap == Launcher::Cap::Pad && now_sec() - L.cap_started > 0.25)
	{
		std::string b, label;
		if (L.ctl.poll_capture_button(b, label))
		{
			// a controller button belongs to one action only: take it away from the previous owner
			for (auto &kv : L.s.controls.pad)
				if (kv.first != L.cap_action)
				{
					std::vector<std::string> v = split_bindings(kv.second);
					const size_t n = v.size();
					v.erase(std::remove(v.begin(), v.end(), b), v.end());
					if (v.size() != n) kv.second = join_bindings(v);
				}
			put(L.s.controls.pad[L.cap_action], b);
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
	if (left <= 0) done = true;
	if (done) { ImGui::CloseCurrentPopup(); end_capture(L); }
	ImGui::EndPopup();
}

// A small square button with a drawn sign (the font has no such glyphs): a bin (clears a binding) or a plus (one more
// binding). Works with the mouse, the keys and the pad like any button; the tooltip says what it does.
enum class Icon { Bin, Plus };
bool icon_button(const char *id, Icon icon, const char *tip)
{
	const float h = ImGui::GetFrameHeight();
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const bool pressed = ImGui::InvisibleButton(id, ImVec2(h, h));
	const bool hot = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
	ImDrawList *d = ImGui::GetWindowDrawList();
	d->AddRectFilled(p, ImVec2(p.x + h, p.y + h), ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : hot ? ImGuiCol_ButtonHovered : ImGuiCol_Button), ImGui::GetStyle().FrameRounding);
	const ImU32 c = ImGui::GetColorU32(ImGuiCol_Text);
	const float u = h / 16.0f, t = std::max(1.0f, 1.4f * u);
	if (icon == Icon::Plus)
	{
		d->AddLine(ImVec2(p.x + 8 * u, p.y + 4 * u), ImVec2(p.x + 8 * u, p.y + 12 * u), c, t * 1.2f);
		d->AddLine(ImVec2(p.x + 4 * u, p.y + 8 * u), ImVec2(p.x + 12 * u, p.y + 8 * u), c, t * 1.2f);
	}
	else
	{
		// lid with its handle, then the can, narrower at the bottom, with two grooves
		d->AddLine(ImVec2(p.x + 3.5f * u, p.y + 4.5f * u), ImVec2(p.x + 12.5f * u, p.y + 4.5f * u), c, t);
		d->AddRect(ImVec2(p.x + 6.5f * u, p.y + 2.5f * u), ImVec2(p.x + 9.5f * u, p.y + 4.5f * u), c, 0, 0, t * 0.8f);
		const ImVec2 can[4] = {ImVec2(p.x + 4.5f * u, p.y + 6 * u), ImVec2(p.x + 11.5f * u, p.y + 6 * u), ImVec2(p.x + 10.8f * u, p.y + 13.5f * u), ImVec2(p.x + 5.2f * u, p.y + 13.5f * u)};
		d->AddPolyline(can, 4, c, ImDrawFlags_Closed, t);
		d->AddLine(ImVec2(p.x + 7 * u, p.y + 7.5f * u), ImVec2(p.x + 7.1f * u, p.y + 12 * u), c, t * 0.7f);
		d->AddLine(ImVec2(p.x + 9 * u, p.y + 7.5f * u), ImVec2(p.x + 8.9f * u, p.y + 12 * u), c, t * 0.7f);
	}
	if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("%s", tip);
	return pressed;
}

void controls_devices(Launcher &L)
{
	ImGui::TextWrapped("Every attached controller is read at once, alongside the keyboard. A wheel base that the system lists as two "
	                   "devices (Fanatec: one steers, the other carries what is plugged into the wheel) is shown with both, told apart by "
	                   "their axis and button counts. Bind the steering by turning the wheel: the device that moves is taken, and the "
	                   "motor is found on whichever of the two has it.");
	if (ui::Button("Refresh devices")) L.hub.refresh();
	ImGui::SetNextItemWidth(ui::px(260));
	if (edited(L, ImGui::InputText("Ignore (names, comma separated)", L.ignore_buf, sizeof(L.ignore_buf)))) L.s.controls.ignore_devices = L.ignore_buf;
	ui::SameLine();
	if (ui::Button("Apply")) { L.hub.shutdown(); L.hub.init(GetActiveWindow(), L.s.controls.ignore_devices, L.s.controls.allow_duplicate_devices, L.s.controls.sdl_gamepads, L.s.controls.known_pads); }
	if (kLinux) ImGui::TextUnformatted("Pads are read through SDL3");
	else if (edited(L, ui::Checkbox("Read Switch, PlayStation and other pads through SDL3", &L.s.controls.sdl_gamepads)))
	{
		L.hub.shutdown();
		L.hub.init(GetActiveWindow(), L.s.controls.ignore_devices, L.s.controls.allow_duplicate_devices, L.s.controls.sdl_gamepads, L.s.controls.known_pads);
	}
	if (!kLinux) help("SDL3 reads the Switch Pro Controller, Joy-Cons, DualShock 4, DualSense, 8BitDo and other pads that Windows reads badly "
	     "or without rumble, as Xbox pads with rumble. Xbox pads stay with XInput and wheels with DirectInput. Off: those pads "
	     "through DirectInput, as before.");
	ui::SameLine();
	{
		const std::string s = L.hub.sdl_status();
		if (L.s.controls.sdl_gamepads && s.rfind("SDL3 ", 0) != 0) ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "(%s)", s.c_str());
		else ImGui::TextDisabled("(%s)", s.c_str());
	}
	if (!kLinux && edited(L, ui::Checkbox("Lay out known pads as Xbox pads", &L.s.controls.known_pads)))
	{
		L.hub.shutdown();
		L.hub.init(GetActiveWindow(), L.s.controls.ignore_devices, L.s.controls.allow_duplicate_devices, L.s.controls.sdl_gamepads, L.s.controls.known_pads);
	}
	if (!kLinux) help("A pad Windows reads as a plain joystick (Logitech, Thrustmaster, 8BitDo and others in their DirectInput mode) is "
	     "looked up in SDL's list of known pads - about 300 in SDL3.dll, more with the community's gamecontrollerdb.txt put "
	     "beside the program - and laid out as an Xbox pad: its stick steers and its buttons are the right ones with nothing "
	     "bound. Needs SDL3. Off: such a pad under its own axis and button numbers, as before (bindings made then need that).");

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
			ImGui::TableNextColumn(); ImGui::TextUnformatted(d.backend == Backend::XInput ? "XInput" : d.backend == Backend::SDL ? "SDL3, read as an Xbox pad" : d.xbox_layout ? "DirectInput, read as an Xbox pad" : kLinux ? "SDL3" : "DirectInput");
			ImGui::TableNextColumn(); ImGui::Text("%zu", d.axes.size());
			ImGui::TableNextColumn(); ImGui::Text("%d%s", d.buttons, d.hat ? " + hat" : "");
			ImGui::TableNextColumn(); ImGui::TextUnformatted(d.ffb ? (d.backend == Backend::DInput ? "force feedback" : "rumble") : "-");
			ImGui::TableNextColumn(); if (d.siblings) ImGui::Text("%s (%d devices)", d.base.c_str(), d.siblings + 1); else ImGui::TextDisabled("-");
		}
		ImGui::EndTable();
	}
	if (L.hub.count() == 0) ImGui::TextDisabled("No controller found. The keyboard always works.");

	const DeviceState *st = L.ctl.device_state(L.selected_device);
	if (st && L.selected_device < L.hub.count())
	{
		const DeviceInfo &d = L.hub.info(L.selected_device);
		ui::SeparatorText("Live input");
		for (size_t a = 0; a < d.axes.size() && a < st->axis.size(); a++)
		{
			char lbl[32];
			std::snprintf(lbl, sizeof(lbl), "%s %+.2f", d.axes[a].c_str(), st->axis[a]);
			ImGui::ProgressBar((st->axis[a] + 1.0f) * 0.5f, ui::px(260, 0), lbl);
		}
		std::string pressed;
		for (size_t b = 0; b < st->button.size(); b++) if (st->button[b]) pressed += std::to_string(b + 1) + " ";
		ImGui::Text("Buttons down: %s", pressed.empty() ? "-" : pressed.c_str());
	}
}

// An action's keys or buttons: each binding its own box (a click binds it anew), then "+" (one more) on the last line
// and a bin (clears that one). The page calls capture_popup after it
void binding_cell(Launcher &L, const std::string &action, bool keys, float width)
{
	ControlSettings &c = L.s.controls;
	std::string &list = keys ? c.key[action] : c.pad[action];
	std::vector<std::string> v = split_bindings(list);
	// (as wide as the letters ask for, and no wider than the column leaves beside the two pictures)
	width = std::min(ui::px(width), ImGui::GetContentRegionAvail().x - 2 * ImGui::GetFrameHeight() - 8);
	const int n = std::max(1, int(v.size()));
	const Launcher::Cap kind = keys ? Launcher::Cap::Key : Launcher::Cap::Pad;
	for (int i = 0; i < n; i++)
	{
		ImGui::PushID(i + (keys ? 0 : 1000));
		const std::string one = i < int(v.size()) ? v[size_t(i)] : std::string();
		const std::string text = keys ? key_display_name(one.empty() ? "NONE" : one) : L.ctl.pad_label(one);
		if (ui::Button((text + "##b").c_str(), ImVec2(width, 0))) start_capture(L, kind, action, true, i);
		ui::SameLine(0, 4);
		if (i == n - 1) { if (icon_button("##add", Icon::Plus, keys ? "One more key for this action" : "One more button for this action")) start_capture(L, kind, action, true, -1); }
		else ImGui::Dummy(ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
		ui::SameLine(0, 4);
		ImGui::BeginDisabled(one.empty());
		if (icon_button("##del", Icon::Bin, "Remove this binding"))
		{
			v.erase(v.begin() + i);
			list = keys && v.empty() ? std::string("NONE") : join_bindings(v);
			L.dirty = true;
		}
		ImGui::EndDisabled();
		if (keys && !one.empty() && mame_key_to_vk(one))
		{
			// a key shared with another action (MAME itself shares Ctrl and Alt) is flagged, not refused
			for (const ActionInfo &o : action_table())
			{
				if (std::string(o.id) == action) continue;
				if ((action == "boost" && std::string(o.id) == "radio") || (action == "radio" && std::string(o.id) == "boost")) continue;   // (never in one game)
				const std::vector<std::string> ov = split_bindings(c.key[o.id]);
				if (std::find(ov.begin(), ov.end(), one) == ov.end()) continue;
				ui::SameLine(); ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "also: %s", o.label);
				break;
			}
		}
		if (!keys && !one.empty())
		{
			size_t bar = one.rfind('|');
			std::string dev = bar == std::string::npos ? std::string() : one.substr(0, bar);
			while (!dev.empty() && (dev.back() == ' ' || dev.back() == '\t')) dev.pop_back();
			if (dev.empty() || !L.ctl.binding_device_present(dev)) { ui::SameLine(); ImGui::TextDisabled("(not attached)"); }
		}
		ImGui::PopID();
	}
}

void controls_bindings(Launcher &L)
{
	ControlSettings &c = L.s.controls;
	const Shown g = shown(L);
	{
	ui::SeparatorText("Wheel, pedals and sticks");
	ImGui::TextWrapped("Move the control when asked: the axis and its direction are learnt. A pedal also learns whether it rests at one end "
	                   "of its axis or at the centre (a combined-pedal axis, where it covers one half). Unbound controls fall back to every "
	                   "device's default.");
	struct Row { const char *id, *label; AxisBinding *b; float live; };
	Row rows[] = {{"steer", "Steering", &c.steer, L.ctl.steer_value()}, {"accel", "Accelerator", &c.accel, L.ctl.accel_value() * 2 - 1},
	              {"brake", "Brake", &c.brake, L.ctl.brake_value() * 2 - 1},
	              {"clutch", "Clutch (Rush)", &c.clutch, L.ctl.clutch_value() * 2 - 1}};
	for (Row &r : rows)
	{
		if (!g.rushes && std::string(r.id) == "clutch") continue;   // (the third pedal: the Rush games')
		ImGui::PushID(r.id);
		ImGui::Text("%-12s", r.label);
		ui::SameLine(ui::px(120));
		// (what the bin and the bar to its right leave)
		const float left = ImGui::GetContentRegionAvail().x - ui::px(140) - ImGui::GetFrameHeight() - 2 * ImGui::GetStyle().ItemSpacing.x;
		if (ui::Button((L.ctl.axis_label(*r.b) + "##a").c_str(), ImVec2(std::min(ui::px(420), left), 0)))
		{
			bool left = true;
			start_capture(L, Launcher::Cap::Axis, r.id, left);
		}
		ui::SameLine();
		if (icon_button("##clear", Icon::Bin, "Clear: every device's default")) { *r.b = AxisBinding{}; L.dirty = true; }
		ui::SameLine();
		ImGui::ProgressBar((r.live + 1.0f) * 0.5f, ui::px(140, 0), "");
		ImGui::PopID();
	}
	}

	ui::SeparatorText("Keys and buttons");
	bindings_note(L);
	ImGui::TextWrapped("Bind a keyboard key and/or a controller button per action. Controller buttons are tied to the device that "
	                   "pressed them (name + button), so a button on the wheel and the same number on a shifter never mix.");
	static const char *const shifters[] = {"Buttons (sticky)", "Buttons (toggling)", "Sequential", "H-Pattern"};
	int sm = int(c.shifter);
	{
	ImGui::SetNextItemWidth(ui::px(260));
	if (combo(L, "Shifter type", sm, shifters)) c.shifter = ShifterMode(sm);
	help("Sticky: a gear button keeps that gear until another (or Neutral) is pressed.\n"
	     "Toggling: pressing the engaged gear again returns to neutral.\n"
	     "Sequential: shift up / down buttons or paddles.\n"
	     "H-Pattern: for a real shifter - a gear is engaged only while its button is held, neutral otherwise.");
	ui::SameLine();
	ImGui::TextDisabled("  current gear: %s", L.ctl.gear() == 0 ? "N" : std::to_string(L.ctl.gear()).c_str());
	}
	auto for_game = [&](const ActionInfo &) { return true; };
	auto visible = [&](const std::string &id) {
		if (id == "neutral") return c.shifter == ShifterMode::Sticky;
		if (id == "shift_up" || id == "shift_down") return c.shifter == ShifterMode::Sequential;
		if (id.rfind("gear", 0) == 0) return c.shifter != ShifterMode::Sequential;
		// (the keypad: Cruis'n Exotica's and Rush 2049's; the clutch, the reverse gear and the Abort button: the Rush games')
		if (id.rfind("keypad", 0) == 0) return g.exotica || g.r2049;
		if (id == "clutch" || id == "reverse" || id == "abort") return g.rushes;
		if (id == "boost") return g.fury;
		if (id == "radio") return !g.fury;   // (its cabinet has none)
		if (id == "start") return !g.rushes;   // (the Rush cabinets have no start button: the gas starts a game - the user, 25 December 2026)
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
				ImGui::TextDisabled("%s", a.group);
			}
			ImGui::PushID(a.id);
			ImGui::TableNextRow();
			std::string label = std::string(a.id) == "start" ? "Start" : a.label;
			ImGui::TableNextColumn(); ImGui::TextUnformatted(label.c_str());
			ImGui::TableNextColumn();
			binding_cell(L, a.id, true, 150);
			ImGui::TableNextColumn();
			binding_cell(L, a.id, false, 260);
			ImGui::TableNextColumn();
			if (L.ctl.action_active(a.id)) ImGui::TextColored(ImVec4(0.3f, 1, 0.3f, 1), "*");
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	ImGui::Spacing();
	if (ui::Button("Reset keyboard + buttons to defaults (MAME)"))
	{
		AxisBinding st = c.steer, ac = c.accel, br = c.brake, cl = c.clutch;
		L.s.reset_controls_to_defaults();
		L.s.controls.steer = st; L.s.controls.accel = ac; L.s.controls.brake = br; L.s.controls.clutch = cl;
		L.dirty = true;
	}
	{
		ui::SameLine();
		// the racing games' pad bindings alone; steering and pedals stay as they are (unbound, the pad's left stick and
		// triggers drive)
		if (ui::Button("Pad: racing defaults"))
		{
			for (const ActionInfo &a : action_table())
			{
				const std::string g = a.group;
				if (g == "Cabinet" || g == "Shifter" || g == "Driving" || g == "Operator" || g == "Menu") c.pad[a.id] = a.def_pad;
			}
			if (L.s.rush_bindings) L.s.rush_has_no_start();
			L.dirty = true;
		}
		help("An Xbox pad (PlayStation pad: square, cross, triangle, circle, L1 / R1, L2 / R2): left stick steers, RT accelerates, LT brakes, "
		     "X A Y B gears 1 2 3 4, RB / LB shift up / down (sequential), Back coin, Start start, Home the menu, d-pad up / right / down "
		     "views 1 / 2 / 3, d-pad left the radio (CART Fury: Boost). Replaces the racing games' button bindings (a wheel's buttons too). Steering and "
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
	const float k = ui::px(1);   // (a pixel at the letters' plain size)
	const ImVec2 sz(300 * k, (centred ? 170 : 130) * k);
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton(id, sz);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float x0 = p0.x + 2, y0 = p0.y + 2, w = sz.x - 4, h = sz.y - 22 * k;
	const ImU32 grid = ImGui::GetColorU32(ImGuiCol_Border), text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	const ImU32 curve = ImGui::GetColorU32(ImGuiCol_PlotLines), live = ImGui::GetColorU32(ImGuiCol_PlotLinesHovered);
	const float lo = centred ? -1.0f : 0.0f;
	auto pt = [&](float x, float y) {
		const float ys = centred ? (std::clamp(y, -top, top) / top + 1.0f) * 0.5f : std::clamp(y, 0.0f, top) / top;
		return ImVec2(x0 + (x - lo) / (1.0f - lo) * w, y0 + h - ys * h);
	};
	dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), ImGui::GetColorU32(ImGuiCol_FrameBg));
	for (int i = 1; i < 4; i++)
	{
		const float t = (centred && i == 2 ? 2.0f : 1.0f) * k;
		dl->AddLine(ImVec2(x0 + w * i / 4, y0), ImVec2(x0 + w * i / 4, y0 + h), grid, t);
		dl->AddLine(ImVec2(x0, y0 + h * i / 4), ImVec2(x0 + w, y0 + h * i / 4), grid, t);
	}
	if (top > 1.0f)
	{   // the full answer at 100 %
		dl->AddLine(pt(lo, 1), pt(1, 1), text);
		if (centred) dl->AddLine(pt(lo, -1), pt(1, -1), text);
	}
	dl->AddLine(pt(lo, lo), pt(1, 1), text);    // straight, for comparison
	ImVec2 prev = pt(lo, f(lo));
	for (int i = 1; i <= 128; i++)
	{
		const float x = lo + (1.0f - lo) * float(i) / 128.0f;
		const ImVec2 q = pt(x, f(x));
		dl->AddLine(prev, q, curve, 2.5f * k);
		prev = q;
	}
	if (live_on)
	{
		dl->AddLine(ImVec2(pt(live_x, 0).x, y0), ImVec2(pt(live_x, 0).x, y0 + h), live);
		dl->AddCircleFilled(pt(live_x, f(live_x)), 6.0f * k, live);
	}
	dl->AddText(ImVec2(x0 + 4, y0 + 2), text, ylabel);
	if (!live_on) dl->AddText(ImVec2(x0 + 4, y0 + 18 * k), text, empty);
	dl->AddText(ImVec2(x0, y0 + h + 3), text, xl);
	dl->AddText(ImVec2(x0 + w - ImGui::CalcTextSize(xr).x, y0 + h + 3), text, xr);
}

// A bar with what goes to the game (centred: -1..1, else 0..1), with a text in its middle.
void response_bar(float v, bool centred, const char *l, const char *mid, const char *r)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 b0 = ImGui::GetCursorScreenPos();
	const float bh = ui::px(16), bx0 = b0.x + 2, bw = ui::px(300) - 4, base = centred ? bx0 + bw * 0.5f : bx0;
	const float vx = centred ? base + std::clamp(v, -1.0f, 1.0f) * bw * 0.5f : bx0 + std::clamp(v, 0.0f, 1.0f) * bw;
	const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	ImGui::Dummy(ImVec2(ui::px(300), bh + ui::px(20)));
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
	ui::SameLine();
	if (b.bound())
		ImGui::Text("%s%s", L.ctl.axis_label(b).c_str(), L.ctl.binding_device_present(b.device) ? "" : "  - not connected");
	else ImGui::Text("%s", live ? fallback.c_str() : "none (keyboard only)");
	ui::SameLine();
	if (ImGui::SmallButton("Bind...")) start_capture(L, Launcher::Cap::Axis, action, true);
	if (b.bound())
	{
		ui::SameLine();
		if (ImGui::SmallButton("Clear")) { b = AxisBinding{}; L.dirty = true; }
	}
	ImGui::PopID();
}

const float kGraphColumn = 30.0f;   // where the graphs stand, in font heights: one place in every section

void analog_steering(Launcher &L)
{
	ControlSettings &c = L.s.controls;
	ui::SeparatorText("Steering");
	const int src = L.ctl.steer_source();
	analog_source(L, "steer", "Xbox / PlayStation pad, left stick (the default with nothing bound)", src == kSteerPadStick);
	// what the graph shows: the source in use, else what is bound (a wheel is known only once it is connected)
	const int shown = src != kSteerNone ? src : c.steer.bound() ? kSteerStick : kSteerPadStick;
	const bool stick = shown != kSteerWheel, rel = stick && c.stick_mode == 1;

	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(ui::px(260));
	edited(L, ui::SliderInt("Deadzone", shown == kSteerPadStick ? &c.stick_deadzone : &c.steer_deadzone, 0, 30, "%d%%"));
	help("Around the centre, nothing steers up to this share of the travel. A pad's left stick with nothing bound and a bound "
	     "wheel or stick each keep their own value; the one in use is shown. If the stick drifts, raise it. With 0 % a small push "
	     "still does little when Linearity is low.");
	ImGui::SetNextItemWidth(ui::px(260));
	edited(L, ui::SliderInt("Range (full lock at)", &c.steer_range, 20, 200, "%d%%"));
	help("The share of the travel that gives full lock. Lower it if the wheel base turns further than you want to use.");
	ImGui::Spacing();
	ImGui::TextDisabled("Controller stick only (a wheel steers 1:1):");
	static const char *const modes[] = {"Direct: the stick's position is the wheel's", "Relative: the stick turns the wheel"};
	ImGui::SetNextItemWidth(ui::px(260));
	if (ui::BeginCombo("Stick steering", modes[c.stick_mode ? 1 : 0]))
	{
		for (int i = 0; i < 2; i++)
			if (ImGui::Selectable(modes[i], c.stick_mode == i)) { c.stick_mode = i; L.dirty = true; }
		ui::EndCombo();
	}
	help("For a controller's stick only: a wheel (a driving device to the system) always steers 1:1.\n\n"
	     "Direct: push the stick halfway, the wheel turns halfway; let go, it is straight again.\n"
	     "Relative: the stick turns the wheel, the further the faster; let go, the wheel stays where it is (or goes back "
	     "at 'Return to centre'). A long bend is one push and let go instead of holding the stick at one angle.");
	ImGui::SetNextItemWidth(ui::px(260));
	edited(L, ui::SliderInt("Sensitivity", &c.stick_sensitivity, 10, 300, "%d%%"));
	help(c.stick_mode == 1 ? "How fast the wheel turns. 100 %: a full push turns it from straight to full lock in about a quarter second."
	                       : "How far the wheel turns for a push. 100 %: a full push is full lock; above, full lock comes before the stick's end; "
	                         "below, the stick never reaches full lock.");
	ImGui::SetNextItemWidth(ui::px(260));
	edited(L, ui::SliderInt("Linearity", &c.stick_linearity, 0, 100, "%d%%"));
	help("100 %: the response grows straight with the push. Lower: small pushes do much less (finer steering on the straight), "
	     "the full push still does the full amount.");
	if (c.stick_mode == 0)
	{
		ImGui::SetNextItemWidth(ui::px(260));
		edited(L, ui::SliderInt("Smoothing", &c.stick_smoothing, 0, 300, "%d ms"));
		help("The wheel follows the stick at a limited speed: the time from straight to full lock at a full push. Back towards "
		     "the centre it is twice as fast. 0: the wheel jumps with the stick, every twitch of the thumb is the wheel's.");
	}
	if (c.stick_mode == 1)
	{
		ImGui::SetNextItemWidth(ui::px(260));
		edited(L, ui::SliderInt("Return to centre", &c.stick_return, 0, 300, "%d%%"));
		help("With the stick let go: 0 % - the wheel stays where it is; 100 % - it goes back as fast as a full push turns it.");
	}
	if (ui::Button("Defaults: Gamepad##steer"))
	{
		(shown == kSteerPadStick ? c.stick_deadzone : c.steer_deadzone) = shown == kSteerPadStick ? ControlSettings{}.stick_deadzone : ControlSettings{}.steer_deadzone;
		c.steer_range = 100;
		c.stick_mode = 0; c.stick_sensitivity = 100; c.stick_return = 0;
		c.stick_linearity = ControlSettings::kStickLinearity; c.stick_smoothing = ControlSettings::kStickSmoothing;
		L.dirty = true;
	}
	help("The stick preset for gamepads: finer near the centre, the wheel follows the stick in 70 ms. A wheel is not touched.");
	ui::SameLine();
	if (ui::Button("Linear##steer"))
	{
		c.stick_mode = 0; c.stick_sensitivity = 100; c.stick_return = 0; c.stick_linearity = 100; c.stick_smoothing = 0;
		L.dirty = true;
	}
	help("The stick as before 22 December 2026: its position is the wheel's, straight and at once.");
	ImGui::EndGroup();

	// (Big Picture: its lines fill the page's width, the graph stands under them)
	if (!g_console) ImGui::SameLine(ImGui::GetFontSize() * kGraphColumn);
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
	const float frames = std::min(ImGui::GetIO().DeltaTime, 0.1f) * 57.9f;   // the game turns the wheel once a frame
	if (!rel) wheel = stick ? stick_follow(wheel, steer_response(raw, shown, c), c.stick_smoothing, frames) : steer_response(raw, shown, c);
	else
	{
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
	ui::SeparatorText(title);
	analog_source(L, action, *trigger ? std::string("Xbox / PlayStation pad, ") + trigger + " (the default with nothing bound)" : std::string("No pedal bound: the key alone"), analog && !b.bound());
	ImGui::PushID(action);
	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(ui::px(260));
	edited(L, ui::SliderInt("Deadzone (starts at)", &dz, 0, 50, "%d%%"));
	help("Nothing happens up to this share of the travel: a pedal or trigger that does not rest exactly at zero.");
	ImGui::SetNextItemWidth(ui::px(260));
	edited(L, ui::SliderInt("Full at", &full, 50, 100, "%d%%"));
	help("From this share of the travel on it is fully pressed: a pedal or trigger that does not reach its end, or for less travel.");
	ImGui::SetNextItemWidth(ui::px(260));
	edited(L, ui::SliderInt("Linearity", &lin, 0, 100, "%d%%"));
	help("100 %: the answer grows straight with the travel. Lower: the first part of the travel does less (finer at the start), "
	     "the full press still does the full amount.");
	if (ui::Button("Defaults")) { dz = 2; full = 100; lin = 100; L.dirty = true; }
	ImGui::EndGroup();
	if (!g_console) ImGui::SameLine(ImGui::GetFontSize() * kGraphColumn);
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
	if (shown(L).rushes) analog_pedal(L, "clutch", "Clutch (San Francisco Rush games, manual gearbox)", c.clutch, c.clutch_deadzone, c.clutch_full, c.clutch_linearity, L.ctl.clutch_analog(), L.ctl.clutch_raw(), "");
	ui::SeparatorText("Keyboard");
	ImGui::TextWrapped("Keyboard steering and pedals use MAME's analog-input model: each frame a held key adds 'key delta' to an accumulator, "
	                   "the reported value is the accumulator times 'sensitivity', and a released key returns by 'centre delta' per frame. "
	                   "Defaults are the Cruis'n USA driver's (sensitivity 25, key delta 20).");
	struct Item { const char *label; AnalogKeys *k; };
	Item items[] = {{"Steering", &c.steer_keys}, {"Accelerator", &c.accel_keys}, {"Brake", &c.brake_keys}};
	for (Item &it : items)
	{
		ImGui::PushID(it.label);
		ui::SeparatorText(it.label);
		ImGui::SetNextItemWidth(ui::px(260));
		edited(L, ui::SliderInt("Sensitivity", &it.k->sensitivity, 1, 400, "%d%%"));
		ImGui::SetNextItemWidth(ui::px(260));
		edited(L, ui::SliderInt("Key delta", &it.k->key_delta, 1, 200));
		ImGui::SetNextItemWidth(ui::px(260));
		edited(L, ui::SliderInt("Centre delta", &it.k->center_delta, 0, 200));
		ImGui::PopID();
	}
	if (ui::Button("MAME defaults"))
	{
		c.steer_keys = c.accel_keys = c.brake_keys = AnalogKeys{25, 20, 20};
		L.dirty = true;
	}
	edited(L, ui::Checkbox("Selection screens: keys and d-pad go one entry per press", &c.menu_steps));
	help("Track, car and transmission are chosen with the wheel's position. On: a steering key, a button bound to steering or "
	     "the d-pad's left / right goes to the next entry and the choice stays there; held, it goes on. Meanwhile the d-pad's "
	     "left and right do nothing else (by default: radio and view 2). Off: the keys turn the wheel as in a race and it runs "
	     "back to the middle when they are let go. A wheel or a stick chooses as before either way.");
	edited(L, ui::Checkbox("Read keyboard and controllers when the window is in the background", &c.background_input));
	ui::SeparatorText("Monitor (what goes to the game, the keyboard included)");
	ImGui::ProgressBar((L.ctl.steer_value() + 1) * 0.5f, ui::px(300, 0), "steer");
	ImGui::ProgressBar(L.ctl.accel_value(), ui::px(300, 0), "accelerator");
	ImGui::ProgressBar(L.ctl.brake_value(), ui::px(300, 0), "brake");
}

void controls_ffb(Launcher &L)
{
	FfbSettings &f = L.s.ffb;
	const Shown g = shown(L);
	ImGui::TextWrapped("The game computes the force (a position servo with damping, up to +/-126) and the host carries it to the wheel as a "
	                   "constant force along the steering axis. The axis is taken from the steering binding, or the wheel's x axis.");
	edited(L, ui::Checkbox("Force feedback", &f.enabled));
	static const char *const modes[] = {"Vanilla (the game's own force only)", "Modern (adds effects from the game's car state)"};
	int fm = int(f.mode);
	if (combo(L, "Mode", fm, modes)) f.mode = FfbMode(fm);
	help("Vanilla is the arcade's position servo. Modern keeps that force and adds surface, kerb, bump, collision, spin-out, jump and "
	     "tyre effects read from the game's physics while you drive. Takes effect at the next start of the game.");
	std::string cur = f.device.empty() ? "Auto (steering device, else first wheel with a motor)" : f.device;
	if (ui::BeginCombo("Device", cur.c_str()))
	{
		if (ImGui::Selectable("Auto (steering device, else first wheel with a motor)", f.device.empty())) { f.device.clear(); L.dirty = true; }
		for (int i = 0; i < L.hub.count(); i++)
			if (L.hub.info(i).backend == Backend::DInput && L.hub.info(i).ffb)
				if (ImGui::Selectable(L.hub.info(i).name.c_str(), f.device == L.hub.info(i).name)) { f.device = L.hub.info(i).name; L.dirty = true; }
		ui::EndCombo();
	}
	int tgt = L.ctl.ffb_target_device();
	ImGui::TextDisabled("Will use: %s", tgt >= 0 ? L.hub.info(tgt).name.c_str() : "no wheel with a motor found");
	// (one strength per game: the games' forces are not equally strong. The overall strength that stood above
	// them and the device gain were two more sliders for the same thing; both are fixed at 100 % now, settings.cpp)
	ui::SeparatorText("Strength");
	{
		int &strength = g.fury ? f.strength_fury : g.r2049 ? f.strength_2049 : g.rock ? f.strength_rock : g.rush ? f.strength_rush : g.calspeed ? f.strength_calspeed :
		                g.exotica ? f.strength_exotica : g.offroad ? f.strength_offroad : g.world ? f.strength_world : f.strength_usa;
		ImGui::SetNextItemWidth(ui::px(300));
		edited(L, ui::SliderInt("Strength", &strength, 0, 300, "%d%%"));
	}
	help("Strength of everything sent to the wheel in this game (each game has its own): the game's force, and in Modern mode every effect below. The wheel's own driver strength still applies on top.");
	edited(L, ui::Checkbox("Invert direction", &f.invert));
	ui::SameLine();
	if (ui::Button("Detect direction"))
	{
		bool inv = f.invert;
		std::string msg;
		if (L.ctl.ffb_detect_direction(GetActiveWindow(), inv, msg)) { f.invert = inv; L.dirty = true; }
		L.status = msg;
	}
	help("Briefly pushes the wheel and watches which way the steering axis moves, then sets the direction. Keep your hands off the wheel.");
	help("Turn on if the wheel pulls away from the road instead of towards it.");
	if (ui::Button("Test wheel (short pulse)", ui::px(220, 0)))
		L.status = (tgt >= 0 && L.hub.test_pulse(tgt)) ? "Test pulse sent to " + L.hub.info(tgt).name + (L.hub.ffb_active() && !L.hub.ffb_has_damper() ? kNoDamperNote : "")
		                                               : "No wheel with a motor found.";
	if (f.mode == FfbMode::Modern)
	{
		ui::SeparatorText("Modern effects");
		if (ImGui::CollapsingHeader("Effect strengths", ImGuiTreeNodeFlags_DefaultOpen))
		{
			auto fx = [&](const char *label, int &v, const char *tip) {
				ImGui::SetNextItemWidth(ui::px(300));
				edited(L, ui::SliderInt(label, &v, 0, 200, "%d%%"));
				help(tip);
			};
			// an effect that is one event (a hit, a bump): its strength, and to the right of its name how long it lasts
			auto fxl = [&](const char *label, int &v, int &ms, const char *tip) {
				ImGui::PushID(label);
				ImGui::SetNextItemWidth(ui::px(300));
				edited(L, ui::SliderInt(label, &v, 0, 200, "%d%%"));
				help(tip);
				ui::SameLine(ui::px(520));
				ImGui::SetNextItemWidth(ui::px(130));
				edited(L, ImGui::DragInt("##ms", &ms, 2.0f, 30, 1500, "%d ms", ImGuiSliderFlags_AlwaysClamp));
				help("How long the effect lasts, in milliseconds: the time until it has faded to a tenth. Drag, or double-click to type.");
				ImGui::PopID();
			};
			// What a game's car state cannot feed is not listed (ffb_modern.cpp against each game's telemetry): CART Fury's tracks run between walls (nothing beside the road, no kerb), things at the
			// roadside are counted by Cruis'n USA and Cruis'n World alone; Off Road Challenge's ground never changes between
			// road and not road (no kerb) and its engine speed is not read; the Rush games and CART Fury give no slip angle (their own
			// force steers the wheel), so no kick from a jump in it and no lightness from understeer,
			// and that force centres it as well.
			fx("Self-aligning torque", f.fx_aligning, "The core of the model: the front tyres' force from the game's physics. Resists you in corners, "
			                                       "gets light when the tyres give up, and throws the wheel into counter-steer in slides, spins and after hits. "
			                                       "In Off Road Challenge, the San Francisco Rush games and CART Fury: the game's own steering force, which centres the wheel there.");
			if (!g.rushes && !g.fury) fx("Self-centring", f.fx_centering, "A light centring force that grows with speed (the aligning torque already centres the wheel while the car grips).");
			fx("Menu effects", f.fx_menu, "Strength of the arcade's own force outside a race (selection screens, results). In a race the force comes from the car state only; the attract mode has no force.");
			if (!g.rushes && !g.fury) fxl("Impact kick", f.fx_impact, f.ms_impact, "Directional kick when the car's direction changes abruptly: a hit from the left jerks the wheel left, "
			                                   "a car spinning right throws the wheel to the left.");
			if (!g.fury) fx("Off-road surface", f.fx_offroad, "Grass, dirt and gravel beside the road: a coarse rumble that gets stronger and faster with speed.");
			if (g.usa || g.world) fxl("Roadside objects", f.fx_object, f.ms_object, "Running into signs, posts, lamps, bushes, barrels, barriers, cones and animals: a knock and a push from the side the object stood on.");
			fx("Standstill resistance", f.fx_standstill, "Weight of the wheel while the car stands or crawls: a smooth resistance against turning (the wheel's own damper effect) and a soft pull to the centre. Fades out by about 20 mph.");
			if (!g.offroad && !g.fury) fxl("Kerb tug", f.fx_kerb, f.ms_kerb, "A sideways tug when a wheel drops off the edge of the road.");
			fxl("Bumps", f.fx_bump, f.ms_bump, "Bumps, road seams and rails. In the Rush games also the waves, crests and dips of the road.");
			fxl("Collisions", f.fx_collision, f.ms_collision, "Other cars hitting the car from any side (also from behind), walls, trees and poles.");
			fx("Spin-out", f.fx_spin, "The wheel goes with the car while it turns about itself on the road (a spin-out, or a slide that turns it round): "
			                       "thrown into counter-steer and held there as long as it turns, harder the faster. Torn from side to side while it somersaults.");
			fxl("Landing", f.fx_landing, f.ms_landing, "A thump when the car touches down after a jump.");
			fx("Double press", f.fx_boost, "Let go of the accelerator and press it again at once: while the car then speeds up, the wheel shakes.");
			fx("Revving", f.fx_rev, "The engine revved while the car stands or crawls, as on the start line: the wheel shakes with the revs, "
			                        "jerks to the left while they rise and settles as they fall; the rev limiter buzzes. Fades out by about 12 mph.");
			fx("Engine", f.fx_engine, "Vibration that follows the engine revs.");
			ImGui::SetNextItemWidth(ui::px(300));
			edited(L, ui::SliderInt("Engine pulse at idle", &f.engine_ms_idle, 4, 200, "%d ms"));
			help("Time between two engine pulses at idle. Larger = coarser, slower throb; smaller = finer buzz.");
			if (!g.offroad) ImGui::SetNextItemWidth(ui::px(300));
			if (!g.offroad) edited(L, ui::SliderInt("Engine pulse at full revs", &f.engine_ms_max, 4, 200, "%d ms"));
			if (!g.offroad) help("Time between two engine pulses at the rev limit. The pulse moves between the two values with the revs.");
			fx("Tyre rattle", f.fx_skid, "Vibration while the tyres slide.");
			fx("Air time lightness", f.fx_air, "The wheel goes light while the car is airborne.");
			if (!g.rushes && !g.fury) fx("Understeer lightness", f.fx_understeer, "The wheel lightens when the tyres lose grip.");
			if (ui::Button("Reset effect strengths and lengths"))
			{
				f.reset_effects(); L.dirty = true;
			}
		}
	}
	ui::SeparatorText("Gamepad rumble");
	edited(L, ui::Checkbox(kLinux ? "Rumble on gamepads" : "Rumble on gamepads (XInput and SDL3)", &f.rumble));
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Rumble strength", &f.rumble_strength, 0, 200, "%d%%"));
	ImGui::Spacing();
	if (ui::Button("Test rumble (short pulse)", ui::px(220, 0)))
	{
		// the gamepads only: the wheel has its own test button above
		int sent = 0; std::string names;
		for (int i = 0; i < L.hub.count(); i++)
			if (L.hub.info(i).backend != Backend::DInput && L.hub.info(i).ffb && L.hub.test_pulse(i)) { names = L.hub.info(i).name; sent = 1; break; }
		L.status = sent ? "Rumble pulse sent to " + names : "No gamepad with rumble connected.";
	}
	if (!L.status.empty()) { ui::SameLine(); ImGui::TextDisabled("%s", L.status.c_str()); }
	L.hub.tick();
}

void page_controls(Launcher &L)
{
	// (Big Picture: its own tabs - con_tabs, the cursor starts on them - not ImGui's, which a pad only reaches from below)
	if (g_console)
	{
		static const char *const parts[] = {"Bindings", "Analog", "Force feedback", "Devices"};
		if (L.ctl_tab >= 0) L.con_part = std::min(L.ctl_tab, 3);
		L.ctl_tab = -1;
		con_tabs(parts, 4, L.con_part);
		ImGui::Dummy(ImVec2(1, ImGui::GetFontSize() * 0.2f));
		switch (L.con_part)
		{
		case 0: controls_bindings(L); break;
		case 1: controls_analog(L); break;
		case 2: controls_ffb(L); break;
		default: controls_devices(L); break;
		}
		capture_popup(L);
		return;
	}
	if (ImGui::BeginTabBar("ctl"))
	{
		// (CRUISN_TAB, a testing aid: the tab to open with, once)
		auto sel = [&](int n) { return L.ctl_tab == n ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
		if (ImGui::BeginTabItem("Bindings", nullptr, sel(0))) { controls_bindings(L); ImGui::EndTabItem(); }
		// (the wheel's, the pedals' and the motor's pages: the racing games')
		if (ImGui::BeginTabItem("Analog", nullptr, sel(1))) { controls_analog(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Force feedback", nullptr, sel(2))) { controls_ffb(L); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Devices", nullptr, sel(3))) { controls_devices(L); ImGui::EndTabItem(); }
		L.ctl_tab = -1;
		ImGui::EndTabBar();
	}
	capture_popup(L);
}

// ---- game settings (service-menu adjustments, edited in the save file) ---------------------------------------------

// the game the Game and DIP pages show: its version, its saved adjustments and its switches
const std::string &selected_version(const Launcher &L) { return L.settings_fury ? L.s.version_fury : L.settings_2049 ? L.s.version_2049 : L.settings_rock ? L.s.version_rock : L.settings_rush ? L.s.version_rush : L.settings_calspeed ? L.s.version_calspeed : L.settings_exotica ? L.s.version_exotica : L.settings_offroad ? L.s.version_offroad : L.settings_world ? L.s.version_world : L.s.version_usa; }
std::map<int, int> &selected_adjustments(Launcher &L) { return L.settings_offroad ? L.s.adjustments_offroad : L.settings_world ? L.s.adjustments_world : L.s.adjustments_usa; }
uint16_t &selected_dsw(Launcher &L) { return L.settings_fury ? L.s.dsw_fury : L.settings_2049 ? (is_2049se(L.s.version_2049) ? L.s.dsw_2049se : L.s.dsw_2049) : L.settings_rock ? L.s.dsw_rock : L.settings_rush ? L.s.dsw_rush : L.settings_calspeed ? L.s.dsw_calspeed : L.settings_exotica ? L.s.dsw_exotica : L.settings_offroad ? L.s.dsw_offroad : L.settings_world ? L.s.dsw_world : L.s.dsw_usa; }
bool selected_cells(const Launcher &L) { return L.settings_world || L.settings_offroad; }   // the CMOS format of Cruis'n World (Off Road Challenge has the same)

std::string selected_nv_path(const Launcher &L)
{
	const std::string &version = selected_version(L);
	return exe_relative(default_nvram_for_version(version));
}

// The versions a game is offered in (the Game page's "Version", and Big Picture's list under the game), the chosen
// one's place among them, and choosing one. Games with one version have none here.
struct Revisions { int count; const char *const *ids, *const *labels; };
Revisions revisions_of(int game)
{
	static const char *const world_ids[] = {"world-2.5", "world-2.4", "world-1.3"};
	static const char *const world_labels[] = {"2.5 (automatic)", "2.4 (manual)", "1.3"};
	static const char *const ids_2049[] = {"sf2049se-1.00", "sf2049-1.04"};
	static const char *const labels_2049[] = {"Special Edition 1.00 (sf2049se)", "1.04 (sf2049)"};
	if (game == kGameWorld) return {3, world_ids, world_labels};
	if (game == kGame2049) return {2, ids_2049, labels_2049};
	return {0, nullptr, nullptr};
}
int revision_index(const Launcher &L, int game)
{
	const Revisions r = revisions_of(game);
	const std::string &now = game == kGame2049 ? L.s.version_2049 : L.s.version_world;
	for (int i = 0; i < r.count; i++) if (now == r.ids[i]) return i;
	return game == kGameWorld ? 1 : 0;
}
void choose_revision(Launcher &L, int game, int index)
{
	const Revisions r = revisions_of(game);
	if (index < 0 || index >= r.count) return;
	if (game == kGameWorld) { nv_save(L); L.s.version_world = r.ids[index]; L.nv_loaded = false; prepare_selected_nvram(L); }
	else if (game == kGame2049) { L.s.version_2049 = r.ids[index]; L.s.version_2049_chosen = true; L.s.resolve_roms(); }
	L.dirty = true;
}

void prepare_selected_nvram(Launcher &L)
{
	if (L.settings_exotica || L.settings_calspeed || L.settings_rush || L.settings_rock || L.settings_2049 || L.settings_fury) return;   // (Exotica's, California Speed's, Rush's and CART Fury's saves are their own, written by the game: nothing to prepare)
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
	ui::SeparatorText("Operator adjustments");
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
		ImGui::SetNextItemWidth(ui::px(260));
		if (a.names)
		{
			if (ui::BeginCombo(a.label, a.names[v - a.min]))
			{
				for (int i = a.min; i <= a.max; i++) if (ImGui::Selectable(a.names[i - a.min], i == v)) nv = i;
				ui::EndCombo();
			}
		}
		else if (a.max - a.min == 1 && a.min == 0)
		{
			bool on = a.inverse ? v == 0 : v != 0;
			if (ui::Checkbox(a.label, &on)) nv = (on != a.inverse) ? 1 : 0;
		}
		else if (a.step > 1)
		{
			int k = v / a.step;
			if (ui::SliderInt(a.label, &k, a.min / a.step, a.max / a.step, "%d x 1000")) nv = k * a.step;
		}
		else ui::SliderInt(a.label, &nv, a.min, a.max);
		if (a.help && *a.help) help(a.help);
		if (nv != v) { L.s.adjustments_exotica[a.n] = std::clamp(nv, a.min, a.max); L.dirty = true; }
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ui::Button("Restore factory values")) { for (const ExoticaAdj &a : exotica_adjustments()) L.s.adjustments_exotica[a.n] = a.def; L.dirty = true; }
	help("Sets every adjustment of this list to the game's factory value (written at the next start).");
	ui::SameLine();
	if (ui::Button("Keep the save's values")) { L.s.adjustments_exotica.clear(); L.dirty = true; }
	help("The launcher writes nothing: the game keeps what its own service menu set.");
	ImGui::TextDisabled("Save the settings (SAVE below); they take effect at the next start.");
}

// California Speed 2.1a: the GAME OPTIONS and COIN OPTIONS of its service menu (machine/calspeed_options.h: where the
// save keeps them, the choices as the menus list them, the factory values marked there)
void page_game_calspeed(Launcher &L)
{
	ui::SeparatorText("ROM version");
	ImGui::TextUnformatted("2.1a (17 April 1998), MAME's calspeed set");
	std::string dir = default_nvram_for_version(L.s.version_calspeed);
	if (dir.size() > 3 && dir.compare(dir.size() - 3, 3, ".nv") == 0) dir.resize(dir.size() - 3);
	std::vector<uint32_t> cmos(0x8000, 0xffffffffu);
	bool have = false;
	if (FILE *f = std::fopen(exe_relative(dir + "/nvram").c_str(), "rb")) { have = std::fread(cmos.data(), 4, cmos.size(), f) == cmos.size(); std::fclose(f); }
	std::array<uint8_t, calspeed_options::kRecordBytes> rec{};
	const bool valid = have && calspeed_options::read_record(cmos.data(), rec);
	const uint32_t word[2] = {valid ? calspeed_options::get_adj(rec, calspeed_options::kCoinAdj) : 0u, valid ? calspeed_options::get_adj(rec, calspeed_options::kGameAdj) : 0u};
	{
		ui::SeparatorText("Timing");
		static const char *const names[] = {"Arcade (a picture every second or third frame)", "Full (a picture every frame)"};
		int cur = L.s.calspeed_full_rate ? 1 : 0;
		if (combo(L, "Frame rate", cur, names)) L.s.calspeed_full_rate = cur != 0;
		help("Arcade: the machine as it was - in a race the board finishes a picture every second frame, in busy scenes every third: "
		     "about 30 pictures a second. Full: the board is given four times its speed while a race or the attract mode runs, so the game draws a "
		     "new picture for every frame, 60 a second; the race itself runs by the game's clock and is as fast as before. "
		     "Takes effect at the next start.");
	}
	ui::SeparatorText("Game options");
	ImGui::TextWrapped("The game's GAME OPTIONS and COIN OPTIONS, so you never need the service menu. They are written into the save "
	                   "at the next start and then stay; a change made later in the service menu is replaced by them at the start after. "
	                   "Volume and calibration stay in the game's own menu (TEST, F2 by default).");
	if (!valid) ImGui::TextDisabled("No save yet: showing the factory values. The game makes its save at the first start; the options go in at the start after.");
	ImGui::Spacing();
	int n = 0;
	const calspeed_options::Option *t = calspeed_options::options(n);
	for (int i = 0; i < n; i++)
	{
		const calspeed_options::Option &o = t[i];
		if (i == 0) ImGui::TextDisabled("Coins");
		if (i > 0 && o.adj != t[i - 1].adj) { ImGui::Spacing(); ImGui::TextDisabled("Game"); }
		ImGui::PushID(o.key);
		auto it = L.s.adjustments_calspeed.find(o.key);
		int v = it != L.s.adjustments_calspeed.end() ? it->second : valid ? calspeed_options::field(word[o.adj == calspeed_options::kCoinAdj ? 0 : 1], o) : o.def;
		if (v < 0 || v >= o.count) v = o.def;
		int nv = v;
		ImGui::SetNextItemWidth(ui::px(260));
		if (o.count == 2 && o.choices[0] == std::string("No"))
		{
			bool on = v != 0;
			if (ui::Checkbox(o.label, &on)) nv = on ? 1 : 0;
		}
		else if (ui::BeginCombo(o.label, o.choices[v]))
		{
			for (int k = 0; k < o.count; k++) if (ImGui::Selectable(o.choices[k], k == v)) nv = k;
			ui::EndCombo();
		}
		if (o.help && *o.help) help(o.help);
		if (nv != v) { L.s.adjustments_calspeed[o.key] = nv; L.dirty = true; }
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ui::Button("Restore factory values")) { for (int i = 0; i < n; i++) L.s.adjustments_calspeed[t[i].key] = t[i].def; L.dirty = true; }
	help("Sets every option of this list to the game's factory value (written at the next start).");
	ui::SameLine();
	if (ui::Button("Keep the save's values")) { L.s.adjustments_calspeed.clear(); L.dirty = true; }
	help("The launcher writes nothing: the game keeps what its own service menu set.");
	ImGui::TextDisabled("Save the settings (SAVE below); they take effect at the next start.");
}

// San Francisco Rush 1.06 and San Francisco Rush The Rock 1.2: the Game Options and Coin Options of their service menu, as
// above (machine/rush_options.h)
void page_game_rush(Launcher &L, bool rock)
{
	ui::SeparatorText("ROM version");
	ImGui::TextUnformatted(rock ? "1.2, MAME's sfrushrk set" : "1.06, MAME's sfrush set");
	std::map<std::string, int> &own = rock ? L.s.adjustments_rock : L.s.adjustments_rush;
	bool &full_rate = rock ? L.s.rock_full_rate : L.s.rush_full_rate;
	std::string dir = default_nvram_for_version(selected_version(L));
	if (dir.size() > 3 && dir.compare(dir.size() - 3, 3, ".nv") == 0) dir.resize(dir.size() - 3);
	std::vector<uint32_t> cmos(0x8000, 0xffffffffu);
	bool have = false;
	if (FILE *f = std::fopen(exe_relative(dir + "/nvram").c_str(), "rb")) { have = std::fread(cmos.data(), 4, cmos.size(), f) == cmos.size(); std::fclose(f); }
	uint8_t rec[0x68] = {};
	uint32_t word[rush_options::kWords] = {};
	const bool saved = have && rush_options::read(cmos.data(), rock, rec, word);
	if (!saved) rush_nvram::fill_default(cmos.data(), rock);   // (what the first start begins with)
	const bool valid = saved || rush_options::read(cmos.data(), rock, rec, word);
	{
		ui::SeparatorText("Timing");
		static const char *const names[] = {"Arcade (a picture every second or third frame)", "Full (a picture every frame)"};
		int cur = full_rate ? 1 : 0;
		if (combo(L, "Frame rate", cur, names)) full_rate = cur != 0;
		help("Arcade: the machine as it was - in a race the board finishes a picture every second frame, in busy scenes every third: "
		     "about 30 pictures a second. Full: the board is given four times its speed while a race or the attract mode runs, so the game draws a "
		     "new picture for every frame, 60 a second; the race itself runs by the game's clock and is as fast as before. "
		     "Takes effect at the next start.");
	}
	ui::SeparatorText("Car selection");
	edited(L, ui::Checkbox("View 3 changes the car's colour", rock ? &L.s.rock_colour_pick : &L.s.rush_colour_pick));
	help("On the car selection each press of View 3 takes the next of the eight colours, for this game. In a linked game every "
	     "cabinet keeps its own colour. Off: as the cabinet, whose colour is its place's. Takes effect at the next start.");
	edited(L, ui::Checkbox("Blinking lamps on the right buttons", rock ? &L.s.rock_view_lamps : &L.s.rush_view_lamps));
	help("With Radio held on the car selection, View 2 sets the computer cars and View 3 the strength of the wheel. On: the lamps of "
	     "these two buttons blink. Off: as the game does it, which blinks View 1 and View 2.");
	ui::SeparatorText("Picture");
	edited(L, ui::Checkbox("Whole cars in rays of light", rock ? &L.s.rock_solid_first : &L.s.rush_solid_first));
	help("The game draws the rays of light in the first track's tunnel before the cars and lets them hide what lies behind "
	     "them: where a ray passes between you and a car, the car's body is cut away for a few pictures and only its rear "
	     "window is left (in MAME too). On: the cars are drawn first and the rays are laid over them. Off: as the game does it.");
	ui::SeparatorText("Sound");
	edited(L, ui::SliderInt("Announcer's level", rock ? &L.s.rock_announcer_level : &L.s.rush_announcer_level, 100, 400, "%d%%"));
	help("How loud the announcer is in the race: his comment at the start and the laps to go. The game mixes him far below the "
	     "engines and the music. 100 %: as the game does it.");
	if (!rock)
	{
		edited(L, ui::Checkbox("Announcer finishes his comment", &L.s.rush_full_announcer));
		help("At the start of a race an announcer comments for eight to ten seconds. The game stops him four seconds after \"go\", in "
		     "the middle of a sentence. On: he is heard to the end. Off: as the game does it.");
	}
	ui::SeparatorText("Game options");
	ImGui::TextWrapped("The game's Game Options and Coin Options, so you never need the service menu. They are written into the save "
	                   "at the next start and then stay; a change made later in the service menu is replaced by them at the start after. "
	                   "Volume stays in the game's own menu (TEST, F2 by default); the control calibration is fixed.");
	if (!saved) ImGui::TextDisabled("No save yet: the first start begins with these values.");
	ImGui::Spacing();
	int n = 0;
	const rush_options::Option *t = rush_options::options(rock, n);
	for (int i = 0; i < n; i++)
	{
		const rush_options::Option &o = t[i];
		if (i == 0) ImGui::TextDisabled("Coins");
		if (i > 0 && o.adj != t[i - 1].adj) { ImGui::Spacing(); ImGui::TextDisabled(o.adj == rush_options::kTracks ? "Tracks" : o.adj == rush_options::kLaps ? "Laps" : "Game"); }
		ImGui::PushID(o.key);
		auto it = own.find(o.key);
		int v = it != own.end() ? it->second : valid ? calspeed_options::field(word[o.adj], o) : o.def;
		if (v < 0 || v >= o.count) v = o.def;
		int nv = v;
		ImGui::SetNextItemWidth(ui::px(260));
		if (o.count == 2 && o.choices[0] == std::string("No"))
		{
			bool on = v != 0;
			if (ui::Checkbox(o.label, &on)) nv = on ? 1 : 0;
		}
		else if (ui::BeginCombo(o.label, o.choices[v]))
		{
			for (int k = 0; k < o.count; k++) if (ImGui::Selectable(o.choices[k], k == v)) nv = k;
			ui::EndCombo();
		}
		if (o.help && *o.help) help(o.help);
		if (nv != v) { own[o.key] = nv; L.dirty = true; }
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ui::Button("Restore factory values")) { for (int i = 0; i < n; i++) own[t[i].key] = t[i].def; L.dirty = true; }
	help("Sets every option of this list to the game's factory value (written at the next start).");
	ui::SameLine();
	if (ui::Button("Keep the save's values")) { own.clear(); L.dirty = true; }
	help("The launcher writes nothing: the game keeps what its own service menu set.");
	ImGui::TextDisabled("Save the settings (SAVE below); they take effect at the next start.");
}

// San Francisco Rush 2049, 1.04 or the Special Edition: the Game, Track, Lap and Coin Options of its service menu, as
// above (machine/rush2049_options.h; the save's memory is the board's timekeeper, 0x8000 bytes)
void page_game_rush2049(Launcher &L)
{
	ui::SeparatorText("ROM version");
	{
		static const char *const versions[] = {"Special Edition 1.00 (sf2049se)", "1.04 (sf2049)"};   // (revisions_of's order)
		int vi = revision_index(L, kGame2049);
		if (combo(L, "Version", vi, versions)) choose_revision(L, kGame2049, vi);
		help("Which San Francisco Rush 2049 is run: 1.04 (MAME's sf2049: sf2049.zip and the disk sf2049\\sf2049.chd) or the Special Edition "
		     "of 2003 with two more tracks (MAME's sf2049se: sf2049se.zip and the disk sf2049se\\sf2049se.chd). Each has its own save.");
	}
	const bool se = is_2049se(L.s.version_2049);
	std::map<std::string, int> &own = L.s.adjustments_2049;
	bool &full_rate = L.s.rush2049_full_rate;
	std::string dir = default_nvram_for_version(selected_version(L));
	if (dir.size() > 3 && dir.compare(dir.size() - 3, 3, ".nv") == 0) dir.resize(dir.size() - 3);
	std::vector<uint32_t> cmos(0x8000 / 4, 0xffffffffu);
	bool have = false;
	if (FILE *f = std::fopen(exe_relative(dir + "/nvram").c_str(), "rb")) { have = std::fread(cmos.data(), 4, cmos.size(), f) == cmos.size(); std::fclose(f); }
	uint8_t rec[rush2049_options::kBytes] = {};
	uint32_t word[rush2049_options::kWords] = {};
	const bool saved = have && rush2049_options::read(cmos.data(), se, rec, word);
	if (!saved) rush2049_nvram::fill_default(cmos.data(), se);   // (what the first start begins with)
	const bool valid = saved || rush2049_options::read(cmos.data(), se, rec, word);
	{
		ui::SeparatorText("Timing");
		static const char *const names[] = {"Arcade (as the board)", "Full (a picture every frame)"};
		int cur = full_rate ? 1 : 0;
		if (combo(L, "Frame rate", cur, names)) full_rate = cur != 0;
		help("Arcade: the machine as it was. Full: the game draws a new picture for every frame. Takes effect at the next start.");
	}
	ui::SeparatorText("Game options");
	ImGui::TextWrapped("The game's Game Options, Track Options, Lap Options and Coin Options, so you never need the service menu. They are "
	                   "written into the save at the next start and then stay; a change made later in the service menu is replaced by "
	                   "them at the start after. The control calibration is fixed.");
	if (!saved) ImGui::TextDisabled("No save yet: the first start begins with these values.");
	ImGui::Spacing();
	int n = 0;
	const rush2049_options::Option *t = rush2049_options::options(se, n);
	for (int i = 0; i < n; i++)
	{
		const rush2049_options::Option &o = t[i];
		if (i == 0) ImGui::TextDisabled("Coins");
		if (i > 0 && o.adj != t[i - 1].adj) { ImGui::Spacing(); ImGui::TextDisabled(o.adj == rush2049_options::kTracks ? "Tracks" : o.adj == rush2049_options::kLaps ? "Laps" : "Game"); }
		ImGui::PushID(o.key);
		auto it = own.find(o.key);
		int v = it != own.end() ? it->second : valid ? calspeed_options::field(word[o.adj], o) : o.def;
		if (v < 0 || v >= o.count) v = o.def;
		int nv = v;
		ImGui::SetNextItemWidth(ui::px(260));
		if (o.count == 2 && o.choices[0] == std::string("No"))
		{
			bool on = v != 0;
			if (ui::Checkbox(o.label, &on)) nv = on ? 1 : 0;
		}
		else if (ui::BeginCombo(o.label, o.choices[v]))
		{
			for (int k = 0; k < o.count; k++) if (ImGui::Selectable(o.choices[k], k == v)) nv = k;
			ui::EndCombo();
		}
		if (o.help && *o.help) help(o.help);
		if (nv != v) { own[o.key] = nv; L.dirty = true; }
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ui::Button("Restore factory values")) { for (int i = 0; i < n; i++) own[t[i].key] = t[i].def; L.dirty = true; }
	help("Sets every option of this list to the game's factory value (written at the next start).");
	ui::SameLine();
	if (ui::Button("Keep the save's values")) { own.clear(); L.dirty = true; }
	help("The launcher writes nothing: the game keeps what its own service menu set.");
	ImGui::TextDisabled("Save the settings (SAVE below); they take effect at the next start.");
}

// CART Fury 1.00: the adjustments of its service menu, as above (machine/cartfury_options.h; the save's memory is the
// board's timekeeper, 0x8000 bytes)
void page_game_cartfury(Launcher &L)
{
	namespace o = cartfury_options;
	ui::SeparatorText("ROM version");
	ImGui::TextUnformatted("1.00 (8 March 2000), MAME's cartfury set");
	std::map<std::string, int> &own = L.s.adjustments_fury;
	std::string dir = default_nvram_for_version(L.s.version_fury);
	if (dir.size() > 3 && dir.compare(dir.size() - 3, 3, ".nv") == 0) dir.resize(dir.size() - 3);
	std::vector<uint32_t> cmos(0x8000 / 4, 0xffffffffu);
	bool have = false;
	if (FILE *f = std::fopen(exe_relative(dir + "/nvram").c_str(), "rb")) { have = std::fread(cmos.data(), 4, cmos.size(), f) == cmos.size(); std::fclose(f); }
	uint32_t word[o::kCount + 1] = {};
	const bool saved = have && o::read(cmos.data(), word);
	{
		ui::SeparatorText("Timing");
		static const char *const names[] = {"Arcade (as the board)", "Full (time for a picture every frame)"};
		int cur = L.s.fury_full_rate ? 1 : 0;
		if (combo(L, "Frame rate", cur, names)) L.s.fury_full_rate = cur != 0;
		help("The game draws a new picture for every frame by itself, 55 a second. Arcade: the machine as it was, with its speed - in "
		     "busy scenes it leaves pictures out. Full: the board is given twice its speed while a race runs, so that none is left out. "
		     "Takes effect at the next start.");
	}
	ui::SeparatorText("Game options");
	ImGui::TextWrapped("The game's Adjustments, so you never need the service menu. They are written into the save at the next start and "
	                   "then stay; a change made later in the service menu is replaced by them at the start after. The control calibration "
	                   "is fixed.");
	if (!saved) ImGui::TextDisabled("No save yet: the first start begins with these values.");
	ImGui::Spacing();
	int n = 0;
	const o::Option *t = o::options(n);
	for (int i = 0; i < n; i++)
	{
		if (i == 0) ImGui::TextDisabled("Coins");
		if (i == 1) { ImGui::Spacing(); ImGui::TextDisabled("Game"); }
		ImGui::PushID(t[i].key);
		auto it = own.find(t[i].key);
		int v = it != own.end() ? it->second : saved ? o::choice(word, t[i]) : t[i].def;
		if (v < 0 || v >= t[i].count) v = t[i].def;
		int nv = v;
		ImGui::SetNextItemWidth(ui::px(260));
		if (t[i].count == 2 && t[i].choices[0] == std::string("No"))
		{
			bool on = v != 0;
			if (ui::Checkbox(t[i].label, &on)) nv = on ? 1 : 0;
		}
		else if (ui::BeginCombo(t[i].label, t[i].choices[v]))
		{
			for (int k = 0; k < t[i].count; k++) if (ImGui::Selectable(t[i].choices[k], k == v)) nv = k;
			ui::EndCombo();
		}
		if (t[i].help && *t[i].help) help(t[i].help);
		if (nv != v) { own[t[i].key] = nv; L.dirty = true; }
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ui::Button("Restore factory values")) { for (int i = 0; i < n; i++) own[t[i].key] = t[i].def; L.dirty = true; }
	help("Sets every option of this list to the game's factory value, with free play on (written at the next start).");
	ui::SameLine();
	if (ui::Button("Keep the save's values")) { own.clear(); L.dirty = true; }
	help("The launcher writes nothing: the game keeps what its own service menu set.");
	ImGui::TextDisabled("Save the settings (SAVE below); they take effect at the next start.");
}

void page_game(Launcher &L)
{
	if (L.settings_exotica) { page_game_exotica(L); return; }
	if (L.settings_calspeed) { page_game_calspeed(L); return; }
	if (L.settings_rush || L.settings_rock) { page_game_rush(L, L.settings_rock); return; }
	if (L.settings_2049) { page_game_rush2049(L); return; }
	if (L.settings_fury) { page_game_cartfury(L); return; }
	// The versions offered: Cruis'n USA 4.5 (the last one), Cruis'n World 2.5, 2.4 and 1.3 (the first one sold; the
	// user, 18 Dec 2026), Off Road Challenge 1.63. The
	// machine still loads the older revisions of the ROM sets (the test tool runs them); they are not offered here.
	if (L.settings_world)
	{
		static const char *const world_versions[] = {"2.5 (automatic)", "2.4 (manual)", "1.3"};   // (revisions_of's order)
		ui::SeparatorText("ROM version");
		int vi = revision_index(L, kGameWorld);
		if (combo(L, "Version", vi, world_versions)) choose_revision(L, kGameWorld, vi);
		help("Which program of the Cruis'n World ROM set is run: 2.5 (the last one), 2.4 or 1.3 (the first one). Each has its own save file.");
	}
	else ImGui::TextDisabled(L.settings_offroad ? "ROM version 1.63" : "ROM version 4.5");
	if (!L.nv_loaded) nv_load(L);
	{
		ui::SeparatorText("Opponents");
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
		ui::SeparatorText("Timing");
		static const char *const names[] = {"Arcade (the machine's own timing)", "Steady (no slowdowns)"};
		int cur = L.s.steady_cadence ? 1 : 0;
		if (combo(L, "Game timing", cur, names)) L.s.steady_cadence = cur != 0;
		help("Arcade: the machine as it was - a picture takes as many refreshes as the board needed, so busy scenes and the selection screens "
		     "run slower, as on the cabinet. Steady: every picture in the same time, without the machine's slowdowns; the game feels faster. "
		     "Takes effect at the next start.");
	}
	ui::SeparatorText("Operator adjustments");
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
		ImGui::SetNextItemWidth(ui::px(260));
		switch (a.kind)
		{
		case cmos::AdjInfo::OnOff:
		{
			bool on = v != 0;
			if (ui::Checkbox(a.label, &on)) nvv = on ? 1 : 0;
			break;
		}
		case cmos::AdjInfo::OnOffInverse:
		{
			bool on = v == 0;
			if (ui::Checkbox(a.label, &on)) nvv = on ? 0 : 1;
			break;
		}
		case cmos::AdjInfo::Speed:
		{
			static const char *const units[] = {"MPH", "KPH"};
			int u = v;
			if (ui::BeginCombo(a.label, units[std::clamp(u, 0, 1)]))
			{
				for (int i = 0; i < 2; i++) if (ImGui::Selectable(units[i], i == u)) nvv = i;
				ui::EndCombo();
			}
			break;
		}
		case cmos::AdjInfo::StartTime:
		{
			char fmt[24];
			std::snprintf(fmt, sizeof(fmt), "%d s", 60 + 5 * v);
			if (ui::SliderInt(a.label, &nvv, a.min, a.max, fmt)) {}
			break;
		}
		case cmos::AdjInfo::Volume:
		{
			int shown = std::clamp(int(std::lround(v * 11.0 / 100.0)), 0, 11);
			if (ui::SliderInt(a.label, &shown, 0, 11)) nvv = int(std::lround(shown * 100.0 / 11.0));
			break;
		}
		case cmos::AdjInfo::MultiRace:
		{
			static const char *const choices[] = {"Off", "2 players", "3 players", "4 players"};
			int chosen = std::clamp(v - 1, 0, 3);
			if (ui::BeginCombo(a.label, choices[chosen]))
			{
				for (int i = 0; i < 4; ++i)
					if (ImGui::Selectable(choices[i], i == chosen)) nvv = i + 1;
				ui::EndCombo();
			}
			break;
		}
		default:
			if (a.step > 1)
			{
				int steps = nvv / a.step;
				if (ui::SliderInt(a.label, &steps, a.min / a.step, a.max / a.step, "%d x 1000")) nvv = steps * a.step;
			}
			else ui::SliderInt(a.label, &nvv, a.min, a.max);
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
	if (ui::Button("Restore factory values"))
		for (const cmos::AdjInfo &a : adjustments) {
			if (selected_cells(L)) { cmos::set_world(L.nv, a.index, uint32_t(a.def)); selected_adjustments(L)[a.index] = a.def; }
			else { cmos::set(L.nv, a.index, uint32_t(a.def)); L.s.adjustments_usa[a.index] = a.def; }
			L.nv_dirty = true; L.dirty = true;
		}
	ui::SameLine();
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
	ImGui::SetNextItemWidth(ui::px(220));
	if (ui::BeginCombo(label, items[idx]))
	{
		for (int i = 0; i < 2; i++)
			if (ImGui::Selectable(items[i], i == idx))
			{
				if (i == 0) dsw |= bit; else dsw &= uint16_t(~bit);
				ch = true;
			}
		ui::EndCombo();
	}
	if (tip && *tip) help(tip);
	return edited(L, ch);
}

void page_dip(Launcher &L)
{
	uint16_t &dsw = selected_dsw(L);
	if (L.settings_calspeed)
	{
		// California Speed (MAME's calspeed DIPS port): a bit set is the switch off; the driver names two of the sixteen
		ImGui::TextWrapped("The Seattle board's DIP switches, as listed by the game's driver. Changes apply at the next start.");
		ui::SeparatorText("DIPS");
		dip_bit(L, "Boot ROM test", 0x0040, "On", "Off", "On: the boot ROM tests the board before the game starts.");
		dip_bit(L, "Obsidian manufacturing test", 0x0010, "On", "Off", "The factory's test; needs the boot ROM test on.");
		ImGui::Spacing();
		ImGui::Text("DSW = 0x%04X", dsw);
		if (ui::Button("Defaults")) { dsw = Settings().dsw_calspeed; L.dirty = true; }
		help("Every switch off, as MAME has it.");
		return;
	}
	if (L.settings_rush || L.settings_rock)
	{
		// San Francisco Rush and The Rock (MAME's sfrush and sfrushrk DIPS ports): a bit set is the switch off, but for The
		// Rock's first, which MAME names the other way round
		ImGui::TextWrapped("The Flagstaff board's DIP switches, as listed by the game's driver. Changes apply at the next start.");
		ui::SeparatorText("DIPS");
		if (L.settings_rock) dip_bit(L, "Calibrate at startup", 0x0001, "Off", "On", "On: the game tests the wheel when it starts. Left out as long as the power-up tests are hidden: the calibration is fixed.");
		dip_bit(L, "Boot ROM test", L.settings_rock ? 0x0040 : 0x0002, "On", "Off", "On: the boot ROM tests the board before the game starts.");
		ImGui::Spacing();
		ImGui::Text("DSW = 0x%04X", dsw);
		if (ui::Button("Defaults")) { dsw = L.settings_rock ? Settings().dsw_rock : Settings().dsw_rush; L.dirty = true; }
		help("As MAME has them.");
		return;
	}
	if (L.settings_fury)
	{
		ImGui::TextDisabled("CART Fury has no switches the PC version uses.");
		return;
	}
	if (L.settings_2049)
	{
		// San Francisco Rush 2049: no switch is named here
		ImGui::TextDisabled("San Francisco Rush 2049 has no switches the PC version uses.");
		return;
	}
	if (L.settings_exotica)
	{
		// Cruis'n Exotica (MAME's crusnexo DIPS port, DS1): a bit set is the switch off
		ImGui::TextWrapped("The cabinet's DIP switch block DS1, as listed by the game's driver. Changes apply at the next start.");
		ui::SeparatorText("DS1");
		static const struct { uint16_t v; const char *name; } countries[] = {
			{0x1f, "USA"}, {0x1e, "Germany"}, {0x1d, "France"}, {0x1c, "Canada"}, {0x1b, "Switzerland"}, {0x1a, "Italy"},
			{0x19, "UK"}, {0x18, "Spain"}, {0x17, "Australia"}, {0x16, "Japan"}, {0x15, "Taiwan"}, {0x14, "Austria"},
			{0x13, "Belgium"}, {0x0f, "Sweden"}, {0x0e, "Finland"}, {0x0d, "Netherlands"}, {0x0c, "Norway"}, {0x0b, "Denmark"},
			{0x0a, "Hungary"}, {0x08, "General"}};
		const char *cur = "Other";
		for (const auto &c : countries) if (c.v == (dsw & 0x1f)) cur = c.name;
		ImGui::SetNextItemWidth(ui::px(220));
		if (ui::BeginCombo("Country code", cur))
		{
			for (const auto &c : countries)
				if (ImGui::Selectable(c.name, c.v == (dsw & 0x1f))) { dsw = uint16_t((dsw & ~0x001f) | c.v); L.dirty = true; }
			ui::EndCombo();
		}
		help("The country's pricing and language of the coin texts.");
		static const char *const modes[] = {"Mode 1", "Mode 2", "Mode 3", "Mode 4"};
		int mode = 3 - ((dsw >> 5) & 3);
		ImGui::SetNextItemWidth(ui::px(220));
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
		dip_bit(L, "Link", 0x2000, "On", "Off", "Leave off: the Network page links the cabinets and sets Link and the Linking I.D. for that game by itself. "
		        "On here without a linked game, the game looks for the other cabinets at its start and then races alone.");
		static const char *const ids[] = {"Master #1", "Slave #2", "Slave #3", "Slave #4"};
		int id = 3 - ((dsw >> 14) & 3);
		ImGui::SetNextItemWidth(ui::px(220));
		if (combo(L, "Linking I.D.", id, ids)) dsw = uint16_t((dsw & ~0xc000) | ((3 - id) << 14));
		ImGui::Spacing();
		ImGui::Text("DSW = 0x%04X", dsw);
		if (ui::Button("Defaults")) { dsw = Settings().dsw_exotica; L.dirty = true; }
		help("Dedicated sit-down cabinet (the force feedback needs both), USA, coin mode 1, link off.");
		return;
	}
	ImGui::TextWrapped("The cabinet's DIP switch blocks SW2 (operator) and SW3 (coinage), as listed by the game's driver. "
	                   "Changes apply at the next start.");
	ui::SeparatorText("SW2");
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
		ui::SeparatorText("SW3");
		static const char *const countries[] = {"USA", "German", "French", "Canada", "Swiss", "Italy", "UK", "Spain", "Australia", "Japan", "Taiwan", "Austria",
		                                        "Belgium", "Sweden", "Finland", "Netherlands", "Norway", "Denmark", "Hungary"};
		int country = std::clamp(0x1f - ((dsw >> 11) & 0x1f), 0, 18);
		if (combo(L, "Coinage", country, countries)) dsw = uint16_t((dsw & ~0xf800) | ((0x1f - country) << 11));
		ImGui::Spacing();
		ImGui::Text("DSW = 0x%04X", dsw);
		if (ui::Button("Defaults")) { dsw = 0xfffd; L.dirty = true; }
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
	ui::SeparatorText("SW3");
	dip_bit(L, "Coin counters", 0x0100, "2", "1", "");
	uint16_t coin = dsw & 0xfe00;
	const char *curname = "Custom";
	for (const Coinage &c : kCoinage) if (c.value == coin) curname = c.name;
	ImGui::SetNextItemWidth(ui::px(220));
	if (ui::BeginCombo("Coinage", curname))
	{
		for (const Coinage &c : kCoinage)
			if (ImGui::Selectable(c.name, c.value == coin)) { dsw = uint16_t((dsw & ~0xfe00) | c.value); L.dirty = true; }
		ui::EndCombo();
	}
	ImGui::Spacing();
	ImGui::Text("DSW = 0x%04X", dsw);
	if (ui::Button("Defaults")) { dsw = L.settings_world ? 0xf9ec : 0xf9bf; L.dirty = true; }
}

// ---- outputs / network -------------------------------------------------------------------------------------------

void page_outputs(Launcher &L)
{
	OutputSettings &o = L.s.outputs;
	const Shown g = shown(L);
	ImGui::TextWrapped("Cabinet lamps and the wheel motor for lamp tools, sent the way MAME sends them.");
	static const char *const modes[] = {"Off", "Windows (MAMEOutput window - MameHooker)", "Network (TCP - Hook Of The Reaper)"};
	int m = int(o.mode);
	if (kLinux)   // (MameHooker's window is Windows' own)
	{
		static const char *const net[] = {"Off", "Network (TCP - Hook Of The Reaper)"};
		int n = o.mode == OutputMode::Network ? 1 : 0;
		if (combo(L, "Output", n, net)) o.mode = n ? OutputMode::Network : OutputMode::Off;
	}
	else if (combo(L, "Output", m, modes)) o.mode = OutputMode(m);
	ImGui::BeginDisabled(o.mode != OutputMode::Network);
	ImGui::SetNextItemWidth(ui::px(160));
	edited(L, ImGui::InputInt("TCP port", &o.port, 0, 0));
	o.port = std::clamp(o.port, 1, 65535);
	ImGui::EndDisabled();
	char gn[64];
	std::snprintf(gn, sizeof(gn), "%s", o.game_name.c_str());
	ImGui::SetNextItemWidth(ui::px(260));
	if (edited(L, ImGui::InputText("Game name", gn, sizeof(gn)))) o.game_name = gn;
	{
		std::string set = L.s.zip_name(g.game);
		// (the V-Unit games send the name as it is set; the others send their own MAME name while it is crusnusa or empty)
		if (g.vunit) help("What the tools see as the running game. MAME's name for Cruis'n USA is crusnusa.");
		else help(("What the tools see as the running game. Left at crusnusa or empty: MAME's name for this game, " + set.substr(0, set.rfind('.')) + ".").c_str());
	}
	if (g.vunit)
	{
		ui::SeparatorText("Outputs (named like the game's lamp test)");
		size_t n = 0;
		const char *const *names = Outputs::names(n);
		for (size_t i = 0; i < n; i++) ImGui::BulletText("%s", names[i]);
	}
	else
	{
		// (the lists of main_zeus2_win.cpp and main_seattle_win.cpp, as MAME names them)
		// and what the lamps are on the cabinet, sent under that name too (outputs/lamp_names.h)
		ui::SeparatorText("Outputs (by name, and as MAME numbers them)");
		{
			size_t n = 0;
			const LampName *named = lamp_names(L.in_game ? game_of_version(L.s.version) : L.settings_game(), n);
			for (size_t i = 0; i < n; i++) ImGui::BulletText("%s  (also lamp%d)", named[i].name, named[i].lamp);
		}
		ImGui::BulletText("lamp0 to lamp%d", g.rushes ? 15 : 7);
		if (g.exotica) { ImGui::BulletText("digit0 to digit6 (the rev counter's digits)"); ImGui::BulletText("led0 to led31"); }
		ImGui::BulletText("WHEEL MOTOR");
	}
	ImGui::TextDisabled("Lamps are 0/1. WHEEL MOTOR is the signed force byte the game sends (-126..126).");
}

// The waiting room (net/waitroom.h): the players meet in the launcher, see who is there, and the host starts the game
// for all of them. One for the program; polled every frame whatever page is shown (draw_ui).
WaitRoom g_room;
const char *const kRoomGames[kGameCount] = {"usa", "world", "offroad", "exotica", "calspeed", "rush", "rock", "rush2049", "cartfury"};
const char *const kRoomGameNames[kGameCount] = {"Cruis'n USA", "Cruis'n World", "Off Road Challenge", "Cruis'n Exotica", "California Speed",
                                        "San Francisco Rush", "San Francisco Rush The Rock", "San Francisco Rush 2049", "CART Fury"};
int room_game_index(const std::string &id) { return id == "cartfury" ? 8 : id == "rush2049" ? 7 : id == "rock" ? 6 : id == "rush" ? 5 : id == "calspeed" ? 4 : id == "exotica" ? 3 : id == "offroad" ? 2 : id == "world" ? 1 : 0; }
int room_game(int index) { return kGameOrder[index]; }
// the revision of a room's game that this PC would play (the host's goes to every guest: WaitRoom::open)
std::string room_version(const Launcher &L, int game)
{
	return game == 8 ? L.s.version_fury : game == 7 ? L.s.version_2049 : game == 6 ? L.s.version_rock : game == 5 ? L.s.version_rush : game == 4 ? L.s.version_calspeed : game == 3 ? L.s.version_exotica : game == 2 ? L.s.version_offroad : game == 1 ? L.s.version_world : L.s.version_usa;
}
// ("world-1.3" as the page says it: "1.3")
// (and Rush 2049's two: "1.04", "the Special Edition")
std::string revision_text(const std::string &v) { return v.rfind("world-", 0) == 0 ? v.substr(6) : is_2049se(v) ? "the Special Edition" : v.rfind("sf2049-", 0) == 0 ? v.substr(7) : v; }

// Back from a game of the room (launcher.h's g_room_return): a guest's launcher looks for the host's room, every three
// seconds for up to ten minutes, until the host is back in it too. g_room_say: what the Online page says about the
// game that ended.
// (id: a public room - it is waited for on the list instead, and the line to it made again)
struct Rejoin { bool on = false; std::string address; int port = 0; double next = 0, until = 0; std::string id; } g_rejoin;
std::string g_room_say, g_room_error;
// (a guest: the game the room was for a moment ago, and that the host has chosen another one)
std::string g_guest_game, g_guest_set;
bool g_game_changed = false;

// A public room (net/reach.h): the line to it is made first, then it is joined like one in this PC's own network, at this
// end of the line. g_public: that room's id, as long as this PC is in it or on the way.
// (a private room's with ":<code>" behind it, net/reach.h; g_code_room: the private room whose password is being asked for: draw_password)
std::string g_public, g_code_room;
bool g_code_back = false, g_code_pad = false;   // (back was pressed over that question; it was opened with a pad)
void public_join(const Launcher &L, const std::string &id)
{
	g_code_room.clear();
	g_room_error.clear();
	g_public = id;
	reach::join(id, L.s.network.upnp);
}
// every frame, whatever page is shown
void public_tick(Launcher &L)
{
	Settings::Network &n = L.s.network;
	if (!L.in_game) reach::listen(n.rooms_show, n.rooms_server);   // (a game does it itself: main_win.cpp's rooms_notice_tick)
	if (g_room.hosting() && reach::hosting()) reach::update(int(g_room.members().size()), false);
	else if (reach::hosting()) reach::leave();
	if (g_public.empty() || g_room.active()) return;
	const reach::Line line = reach::line();
	if (line == reach::Line::Failed) { g_room_error = "Not joined: " + reach::reason() + "."; if (reach::wrong_code()) g_code_room = g_public.substr(0, g_public.find(':')); }
	else if (line == reach::Line::Connected && g_room.join("127.0.0.1", reach::local_port(), n.name, g_room_error)) return;
	else if (line == reach::Line::Connected && !g_room_error.empty()) g_room_error = "Not joined: " + g_room_error + ".";
	else if (line != reach::Line::None) return;
	g_public.clear();   // (it did not work, or the room is over)
	reach::leave();
}
bool public_open(Launcher &L, int game, const std::string &secret, std::string &error)
{
	Settings::Network &n = L.s.network;
	reach::listen(n.rooms_show, n.rooms_server);
	const int most = game == 0 ? 2 : 4;
	// (the room's own port stays closed at the router: the players come in over the line, net/tunnel.h)
	if (!g_room.open(n.port, kRoomGames[game], n.name, most, false, error, room_version(L, game))) return false;
	reach::Room r;
	r.game = kRoomGames[game];
	r.version = room_version(L, game);
	r.name = n.name;
	r.cabinets = most;
	if (!reach::code_of(secret).empty()) g_room.line_only();
	if (reach::open(r, n.port, n.upnp, secret, error)) return true;
	g_room.close();
	return false;
}

// The host's choice of another game for the room that is open: everyone stays in it (the user, 27 December 2026: "dann
// muss man nicht erst einen neuen Room machen"). Between two races as well: the host's room opens again after each.
void room_change_game(const Launcher &L, int index)
{
	const int most = index == 0 ? 2 : 4;
	if (g_room.change_game(kRoomGames[index], most, room_version(L, index))) reach::change(kRoomGames[index], room_version(L, index), most);
}
bool rom_ready(Launcher &L, int game);
// the list of games for a room, open or about to be (value: kRoomGames; here: how many players are in). true: another one is chosen
bool room_game_combo(Launcher &L, int &value, int here)
{
	const int now = value;
	auto why_not = [&](int i) { return i == now ? "" : !rom_ready(L, room_game(i)) ? "   (no ROMs here)" : i == 0 && here > 2 ? "   (two players only)" : ""; };
	int step = 0, to = now;
	ImGui::SetNextItemWidth(ui::px(300));
	if (g_console ? con_begin_combo("Game", kRoomGameNames[now], &step) : ImGui::BeginCombo("Game", kRoomGameNames[now]))
	{
		for (int i = 0; i < kGameCount; i++)
		{
			const std::string why = why_not(i);
			if (ImGui::Selectable((kRoomGameNames[i] + why).c_str(), i == now, why.empty() ? 0 : ImGuiSelectableFlags_Disabled)) to = i;
		}
		ui::EndCombo();
	}
	// (Big Picture's left / right: on to the next one that can be played)
	for (int i = now + step; step && i >= 0 && i < kGameCount; i += step) if (!*why_not(i)) { to = i; break; }
	value = to;
	return to != now;
}
// The game for a new room, chosen beside the buttons that open it (the user, 27 December 2026: "das ist sonst unpraktisch mit
// auf games zurueck gehen"). It starts with the launcher's or the running game, and follows when that one changes.
int new_room_game(Launcher &L, int own)
{
	static int pick = -1, follows = -1;
	if (follows != own) follows = pick = own;
	room_game_combo(L, pick, 1);
	help("The game your room is for. You can change it later too, while the room is open. Cruis'n USA is for two players, the others for up to four.");
	return pick;
}
void room_game_choice(Launcher &L)
{
	int now = room_game_index(g_room.game());
	const bool other = room_game_combo(L, now, int(g_room.members().size()));
	help("The game this room plays. You can change it at any time while the room is open, also after a race: the other players stay in the room and "
	     "their launchers go along by themselves. Everyone needs the ROM set of the game; who has not got it is marked in the list below.");
	if (other) room_change_game(L, now);
	if (now == 1 && !g_room.version().empty()) ImGui::TextDisabled("Revision %s, as set for the game on this PC (Game settings, Version).", revision_text(g_room.version()).c_str());
}
// a guest, every frame in the room: the host has another game, and whether this PC has what it needs
void guest_game_tick(Launcher &L)
{
	if (!g_room.joined() || !g_room.cabinet()) { if (!g_room.active() && !g_rejoin.on) { g_guest_game.clear(); g_game_changed = false; } return; }
	const std::string set = g_room.game() + "|" + g_room.version();
	if (!g_guest_game.empty() && g_guest_game != g_room.game()) g_game_changed = true;
	g_guest_game = g_room.game();
	if (set == g_guest_set && g_room.roms_told()) return;
	g_guest_set = set;
	// (Rush 2049's two programs are two sets: the host's counts)
	const int game = room_game_index(g_room.game());
	const std::string own = L.s.version_2049, host = g_room.version();
	const bool other = game == 7 && (host == "sf2049-1.04" || host == "sf2049se-1.00") && host != own;
	if (other) { L.s.version_2049 = host; L.s.resolve_roms(false); }
	const bool there = rom_ready(L, room_game(game));
	if (other) { L.s.version_2049 = own; L.s.resolve_roms(false); }
	g_room.tell_roms(there);
}

// Rooms that are open in this PC's own network, looked for beside the launcher while the Online page shows them (a
// broadcast every three seconds: room::lan_find waits for the answers).
struct RoomScan
{
	std::thread th;
	std::atomic<bool> busy{false};
	std::mutex m;
	std::vector<room::Found> found;
	double next = 0;
	~RoomScan() { if (th.joinable()) th.join(); }
} g_scan;
void room_scan_tick(int port)
{
	const double t = double(GetTickCount64()) / 1000.0;
	if (g_scan.busy || t < g_scan.next) return;
	if (g_scan.th.joinable()) g_scan.th.join();
	g_scan.busy = true;
	g_scan.next = t + 3.0;
	g_scan.th = std::thread([port]() {
		std::vector<room::Found> f = room::lan_find(port, 600);
		{ std::lock_guard<std::mutex> lock(g_scan.m); g_scan.found = std::move(f); }
		g_scan.busy = false;
	});
}

// Joining with an invite code's address. A player in the host's own network: the code names the router's outside
// address, which most routers do not answer from the inside - so when that address is not reached, the room is looked
// for in this network as well (one code for everyone, 24 December 2026).
bool room_join_address(const std::string &address, int port, const std::string &name, std::string &error)
{
	if (g_room.join(address, port, name, error, 2500)) return true;
	std::string lan, e2;
	for (const room::Found &r : room::lan_find(port, 600)) if (lan.empty()) lan = r.address;
	if (lan.empty() || !g_room.join(lan, port, name, e2)) return false;
	room::log("waiting room: the code's address was not reached, the room was found in this network at %s", lan.c_str());
	error.clear();
	return true;
}

void choose_game(Launcher &L, int game, HWND hwnd, bool room = false);

// every frame: the room's messages, and when the host has started, this launcher's game
// Beside a running game (the user, 27 December 2026: "wenn man joined dann wird das aktuelle spiel geschlossen und das
// andere geoeffnet"): the room is joined and stays while that game goes on; when the host starts, that game ends and the
// program starts again right in the room's one (main_win.cpp, --room-play). Not in a game that is linked itself.
void room_tick(Launcher &L, HWND hwnd)
{
	if (L.in_game && (!L.keeps_room || L.s.network.mode != 0)) return;
	public_tick(L);
	if (!g_room.active() && g_rejoin.on && !g_rejoin.id.empty())
	{
		const double t = double(GetTickCount64()) / 1000.0;
		reach::Room r;
		const bool there = reach::find(g_rejoin.id, r);
		if (g_rejoin.next == 0) g_rejoin.next = t + 1.0;
		if (t > g_rejoin.until || (!there && reach::board() == reach::Board::Live && t > g_rejoin.next + 8.0)) { g_rejoin.on = false; g_room_say = "The host's room is not open any more."; }
		else if (there && !r.playing && g_public.empty() && t >= g_rejoin.next) { g_rejoin.next = t + 5.0; public_join(L, g_rejoin.id); }
	}
	else if (!g_room.active() && g_rejoin.on)
	{
		const double t = double(GetTickCount64()) / 1000.0;
		if (t > g_rejoin.until) { g_rejoin.on = false; g_room_say = "The host's room has not opened again."; }
		else if (t >= g_rejoin.next)
		{
			std::string e;
			g_rejoin.next = t + 3.0;
			g_room.join(g_rejoin.address, g_rejoin.port, L.s.network.name, e, 500, true);
		}
	}
	guest_game_tick(L);
	if (!g_room.active()) return;
	// (the host has set another revision of the room's game since)
	if (const int g = room_game_index(g_room.game()); g_room.hosting() && !g_room.started() && room_version(L, g) != g_room.version()) room_change_game(L, g);
	g_room.poll();
	if (g_rejoin.on && g_room.active() && g_room.cabinet()) { g_rejoin.on = false; g_room_say.clear(); }   // (back in the room)
	if (!g_room.started()) return;
	const int game = room_game_index(g_room.game());
	if (L.in_game)
	{
		if (g_room.roms_missing())
		{
			g_room_error = std::string("The host has started ") + kRoomGameNames[game] + ", and this PC has no ROM set for it.";
			g_room.close();
			return;
		}
		L.room_go = std::string("--play ") + kRoomGames[game] + " --room-play --room-players " + std::to_string(int(g_room.members().size()));
		for (const char *v : {"world-2.5", "world-2.4", "world-1.3", "sf2049-1.04", "sf2049se-1.00"}) if (g_room.version() == v) L.room_go += " --room-version " + g_room.version();
		L.room_go += !g_public.empty() ? " --room-public " + g_public : " --room-port " + std::to_string(g_room.port()) + " --room-address " + g_room.address();
		g_room.close(true);
		L.game_action = 3;
		L.room_starts = true;
		return;
	}
	Settings::Network &n = L.s.network;
	n.room_mode = g_room.hosting() ? 1 : 2;
	n.room_players = int(g_room.members().size());
	n.room_address = g_room.address();
	n.room_port = g_room.port();
	n.room_public = g_room.hosting() ? reach::secret() : g_public;
	if (reach::hosting()) reach::update(n.room_players, true);
	// (the host's revision of Cruis'n World for this start, whatever this PC's own setting, which stays: two revisions do
	// not race each other - 24 December 2026, a host on 2.4 and a guest on 1.3: the host's game started anew)
	const std::string own_world = L.s.version_world, host_version = g_room.version();
	if (game == 1 && (host_version == "world-2.5" || host_version == "world-2.4" || host_version == "world-1.3")) L.s.version_world = host_version;
	// (San Francisco Rush 2049 likewise: 1.04 and the Special Edition are two programs, and two sets)
	const std::string own_2049 = L.s.version_2049;
	if (game == 7 && (host_version == "sf2049-1.04" || host_version == "sf2049se-1.00") && host_version != own_2049) { L.s.version_2049 = host_version; L.s.resolve_roms(false); }
	g_room.close(true);   // (the router's port stays open: the game needs it now)
	choose_game(L, game == 8 ? kGameFury : game == 7 ? kGame2049 : game == 6 ? kGameRock : game == 5 ? kGameRush : game == 4 ? kGameCalspeed : game == 3 ? kGameExotica : game == 2 ? kGameOffroad : game == 1 ? kGameWorld : kGameUsa, hwnd, true);
	L.s.version_world = own_world;
	if (L.s.version_2049 != own_2049) { L.s.version_2049 = own_2049; L.s.resolve_roms(false); }
	if (!L.play) { n.room_mode = 0; L.page = P_ONLINE; }   // (the game's ROM set is missing here: choose_game has said so)
}

// GitHub's form for a new issue with the questions in it (nothing of this PC's goes into the address but the build's date)
std::string online_feedback_url()
{
	const auto enc = [](const std::string &s) {
		std::string out;
		for (const unsigned char c : s)
		{
			char h[4];
			if (std::isalnum(c) || c == '-' || c == '_' || c == '.') out += char(c);
			else { std::snprintf(h, sizeof h, "%%%02X", c); out += h; }
		}
		return out;
	};
	return "https://github.com/Endprodukt/midv-recomp/issues/new?title=" + enc("Online test: ") + "&body=" +
	       enc("**Game:** \n"
	           "**Online or local network:** \n"
	           "**Number of players:** \n"
	           "**Build:** " __DATE__ "\n\n"
	           "**What worked:** \n\n"
	           "**What did not work** (opening the room, joining, the start of the race, during the race, the finish): \n\n"
	           "**Connections** (cable / Wi-Fi, country or distance, ping if known): \n\n"
	           "**Report file** (launcher > Network / Link > Trouble > Save a report file: drag midv-report.txt into this field. It holds your PC's parts, "
	           "the settings and the ends of both logs; public IP addresses and invite codes are taken out of it):\n");
}

// What both pages of linked play say first: it is open for testing, and where feedback goes.
void network_notice()
{
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.7f, 0.2f, 1));
	ImGui::TextWrapped("OPEN FOR TESTING - not finished. Online play and play in the local network have hardly been tested: one race "
	                   "between two homes so far, the rest with several games on one PC. Expect games that do not find each other, lose the connection "
	                   "or run out of step. Everyone needs the same version of MidV Recomp.");
	ImGui::PopStyleColor();
	if (ui::Button("Write feedback on GitHub", ui::px(260, 0)))
		ShellExecuteA(nullptr, "open", online_feedback_url().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	help("Opens your browser with a prepared report: what you played, with how many, what worked and what did not. Nothing is sent by itself; "
	     "you fill it in and send it there (a free GitHub account is needed). Good news helps as well.");
	ui::SameLine();
	ImGui::TextDisabled("Tell us how it went, also when it worked.");
	ImGui::Spacing();
}

// ---- what linked play shows in the game: the switches of online play or of the local network
void network_in_game(Launcher &L, bool online)
{
	Settings::Network &n = L.s.network;
	ImGui::Spacing();
	ui::SeparatorText("In the game");
	if (online)
	{
		edited(L, ui::Checkbox("Go to the selection for everyone", &n.auto_start));
		help("A game started from an online room does not stop at its attract mode: behind the loading picture (\"GAME STARTING - GET READY\") "
		     "every player's game waits until all are loaded - as long as that takes -, then the coins and START are pressed for everyone at the "
		     "same moment and the picture opens on the selection of track and car. Off: the attract mode shows, everyone puts in coins and presses START.");
		edited(L, ui::Checkbox("Everyone chooses the track", &n.fair_pick));
		help("Linked cabinets have one track selection: the first player to press the gas chooses for all. With this every player of an "
		     "online room chooses a track; when all have, or the time is nearly up, one of the choices is drawn. Off: as on the cabinets. "
		     "The host's switch counts, and every player needs version 0.8.2 or newer.");
		edited(L, ui::Checkbox("Connection notices", &n.notices));
		help("A line at the lower edge of the game's picture says what the connection does: waiting for the other players, a player joined or "
		     "left, the host is not reached, a weak connection (ping above 200 ms or a tenth of the packets lost), a connection that brings nothing. "
		     "Off: nothing is shown over the game; network.log still records it.");
	}
	else
	{
		edited(L, ui::Checkbox("Connection notices", &n.notices_lan));
		help("A line at the lower edge of the game's picture says what the connection does: waiting for the other cabinets, a cabinet joined or "
		     "left, the master is not reached, a connection that brings nothing. Off: nothing is shown over the game; network.log still records it.");
	}
	edited(L, ui::Checkbox("Show the ping all the time", &n.show_ping));
	help("The ping to the other players at the lower edge of the game's picture during the whole linked game (online and in the local network).");
	edited(L, ui::Checkbox("Smooth the other players' cars", &n.smooth));
	help("Cruis'n USA, Cruis'n World and Cruis'n Exotica, online and in the local network. The other players' cars drive on evenly when the "
	     "connection brings their positions late or in bursts, a little behind where they really are (about two game frames). Off: every car "
	     "stands exactly where its last packet had it, as on the cabinets' cable - on a weak line it jumps. (Off Road Challenge sends no "
	     "positions; California Speed, San Francisco Rush, The Rock, Rush 2049 and CART Fury move the other cars on by themselves.)");
}

// ---- when a connection does not come about: what happened, to pass on
void network_trouble(Launcher &L)
{
	ImGui::Spacing();
	ui::SeparatorText("Trouble");
	static double copied = -10;
	if (ui::Button("Copy the network log", ui::px(220, 0))) { ImGui::SetClipboardText(room::log_tail().c_str()); copied = ImGui::GetTime(); }
	help("network.log beside the programs: every step of opening, finding and joining a room and of the link in the game, with the time and "
	     "Windows' error. Paste it into your report when a connection does not work; it can contain IP addresses, remove them before you post it in public.");
	if (ImGui::GetTime() - copied < 3.0) { ui::SameLine(); ImGui::TextDisabled("Copied."); }
	static double saved = -10;
	static bool saved_ok = false;
	if (ui::Button("Save a report file", ui::px(220, 0)))
	{
		const std::string path = exe_relative("midv-report.txt");
		saved_ok = false;
		if (FILE *f = std::fopen(path.c_str(), "wb"))
		{
			const std::string text = game_log::report(L.ini_path);
			saved_ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
			std::fclose(f);
		}
		saved = ImGui::GetTime();
		// (the folder opens with the file marked: it is there to be attached)
		if (saved_ok && kLinux) ShellExecuteA(nullptr, "open", exe_relative(".").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		else if (saved_ok) { std::string w = path; for (char &ch : w) if (ch == '/') ch = '\\'; ShellExecuteA(nullptr, "open", "explorer.exe", ("/select,\"" + w + "\"").c_str(), nullptr, SW_SHOWNORMAL); }
	}
	help("midv-report.txt beside the programs, for a report of any problem, not only the network's: this PC (system, processor, memory, graphics "
	     "card, display), the settings, and the ends of recomp.log (every start of a game, what was loaded, the pace, a crash) and network.log. "
	     "Public IP addresses and invite codes are taken out. The folder opens with the file marked; attach it to your report.");
	if (ImGui::GetTime() - saved < 4.0) { ui::SameLine(); ImGui::TextDisabled(saved_ok ? "Saved: midv-report.txt" : "The file could not be written."); }
}

// a public room's Join: at once, or - L.keeps_room off - when this game has ended
void list_join(Launcher &L, const std::string &id, const std::string &game)
{
	g_room_say.clear();
	if (!L.in_game || L.keeps_room) public_join(L, id);
	else { L.room_go = "--room-return join --room-game " + game + " --room-port 0 --room-public " + id; L.game_action = 3; }
}

// a small padlock, as high as the text it stands before
void draw_lock()
{
	const float h = ImGui::GetTextLineHeight(), w = h * 0.62f;
	const float y0 = GImGui->CurrentWindow->DC.CurrLineTextBaseOffset;
	ImVec2 p = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(w, h));
	p.y += y0;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImU32 c = IM_COL32(255, 200, 80, 255);
	const float t = std::max(1.5f, h * 0.1f), r = w * 0.32f, cx = p.x + w * 0.5f, body = p.y + h * 0.46f;
	dl->PathLineTo(ImVec2(cx - r, body));
	dl->PathArcTo(ImVec2(cx, p.y + h * 0.36f), r, 3.14159f, 6.28319f, 12);
	dl->PathLineTo(ImVec2(cx + r, body));
	dl->PathStroke(c, 0, t);
	dl->AddRectFilled(ImVec2(p.x, body), ImVec2(p.x + w, p.y + h * 0.92f), c, h * 0.08f);
}

// The rooms that are open right now: the public ones, live from the list, and those in this PC's own network. Joining: in
// the launcher and from a game's menu at once, the game going on until the host starts (room_tick). (A game whose picture
// the menu cannot be drawn over, L.keeps_room off: it ends first, and the program comes back with the room, g_room_go.)
void rooms_list(Launcher &L, bool can_join)
{
	Settings::Network &n = L.s.network;
	const ImVec4 orange(1, 0.7f, 0.2f, 1);
	room_scan_tick(n.port);
	std::vector<room::Found> lan;
	{ std::lock_guard<std::mutex> lock(g_scan.m); lan = g_scan.found; }
	const std::vector<reach::Room> rooms = reach::rooms();
	int row = 0;
	// one room: what it is, and the button (state: why there is none)
	auto line = [&](int game, const std::string &name, int players, int cabinets, const char *where, const std::string &release, const char *state, bool locked = false) {
		ImGui::TableNextRow();
		ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(kRoomGameNames[game]);
		ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding();
		if (locked) { draw_lock(); ImGui::SameLine(); }
		ImGui::TextUnformatted(name.c_str());
		if (!release.empty() && release != MIDV_VERSION_TEXT) { ui::SameLine(); ImGui::TextColored(orange, "(release %s, yours is %s)", release.c_str(), MIDV_VERSION_TEXT); }
		ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::Text("%d of %d", players, cabinets);
		ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(where);
		ImGui::TableNextColumn();
		if (!state && !rom_ready(L, room_game(game))) state = "no ROMs here";
		row++;
		if (state) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", state); return false; }
		if (!can_join) return false;
		return ImGui::Button(("Join##room" + std::to_string(row)).c_str());
	};
	// (more than eight rooms scroll in a frame of their own: what is below the list stays where it is)
	const size_t all = rooms.size() + lan.size();
	const float row_h = ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().CellPadding.y;
	const bool scrolls = all > 8;
	if (scrolls) ImGui::BeginChild("##rooms_scroll", ImVec2(0, row_h * 7.5f + 2 * ImGui::GetStyle().WindowPadding.y), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
	if (all && ImGui::BeginTable("##rooms", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
	{
		for (const reach::Room &r : rooms)
			if (line(room_game_index(r.game), r.name, r.players, r.cabinets, r.locked ? "private" : "public", r.release, r.playing ? "in a race" : r.full() ? "full" : nullptr, r.locked))
			{
				if (r.locked) { g_code_room = r.id; g_room_error.clear(); g_code_pad = g_pad_accept; }
				else list_join(L, r.id, r.game);
			}
		for (const room::Found &r : lan)
			if (line(room_game_index(r.game), r.name, r.players, r.cabinets, "your network", "", r.players >= r.cabinets ? "full" : nullptr))
			{
				g_room_error.clear(); g_room_say.clear();
				if (L.in_game && !L.keeps_room) { L.room_go = "--room-return join --room-game " + r.game + " --room-port " + std::to_string(r.port) + " --room-address " + r.address; L.game_action = 3; }
				else if (!g_room.join(r.address, r.port, n.name, g_room_error)) g_room_error = "Not joined: " + g_room_error + ".";
			}
		ImGui::EndTable();
	}
	if (scrolls) ImGui::EndChild();
	const reach::Board b = reach::board();
	if (b == reach::Board::Unreachable) ImGui::TextColored(orange, "The list of public rooms is not reached right now. It is tried again by itself.");
	else if (b == reach::Board::Connecting) ImGui::TextDisabled("Fetching the list of public rooms ...");
	else if (b == reach::Board::Off) ImGui::TextDisabled("Public rooms are switched off below. Rooms in your own network are shown.");
	else if (rooms.empty() && lan.empty()) ImGui::TextDisabled("Nobody has a room open right now. This list is live: a room is here the moment it opens.");
	else if (scrolls) ImGui::TextDisabled("%d rooms are open. This list is live.", int(all));
	else ImGui::TextDisabled("This list is live.");
}

const char *const kPublicHelp = "Everyone who has MidV Recomp sees the room in this list, with your name, the game and how many are in, and can join with one click. "
	"No port has to be forwarded: the two PCs connect to each other directly, through both routers. "
	"The players in a room learn each other's internet address, as in any game played directly; the list does not show it.";

// The chat of the room (net/chat.h): what was written, and the line to write in.
void chat_panel()
{
	static char line[chat::kMost * 2 + 1] = "";
	static size_t seen = 0;
	ui::SeparatorText("Chat");
	const std::vector<chat::Line> said = chat::lines();
	if (!said.empty())
	{
		const float lh = ImGui::GetTextLineHeightWithSpacing();
		ImGui::BeginChild("##chat", ImVec2(0, lh * float(std::clamp<size_t>(said.size(), 3, 8)) + 2 * ImGui::GetStyle().WindowPadding.y), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNav);
		for (const chat::Line &l : said)
		{
			ImGui::TextColored(l.mine ? ImVec4(0.62f, 0.78f, 1.0f, 1) : ImVec4(1.0f, 0.78f, 0.30f, 1), "%s:", l.name.c_str());
			ImGui::SameLine();
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(l.text.c_str());
			ImGui::PopTextWrapPos();
		}
		if (seen != chat::count()) { ImGui::SetScrollHereY(1.0f); seen = chat::count(); }
		ImGui::EndChild();
	}
	if (!chat::ready())
	{
		ImGui::TextDisabled("%s", g_room.members().size() < 2 ? "As soon as somebody else is in the room you can write to each other here."
		                                                       : "Nobody else here can read a chat: it needs MidV Recomp 0.8.1 or newer.");
		return;
	}
	bool send = false;
	static bool keys = false, again = false;
	if (again) ImGui::SetKeyboardFocusHere();   // (sent: on with the next line, without a click)
	again = false;
	ImGui::SetNextItemWidth(std::max(ui::px(200), ImGui::GetContentRegionAvail().x - ui::px(220)));
	text_field("##write", line, sizeof line, "Write to the others ...", &send, "SEND", keys);
	keys = false;
	ImGui::SameLine();
	send |= ImGui::Button("Send");
	ImGui::SameLine();
	keys = ImGui::Button("Keyboard");
	help("Keys on the screen, for a pad, a finger or the mouse. With a pad they come by themselves when the line is chosen.");
	if (!send) return;
	chat::say(line);
	line[0] = 0;
	again = !g_keys_open && !g_pad_accept;
}

// What push to talk is bound to, to show
std::string talk_binding(Launcher &L)
{
	std::string s;
	const std::string key = L.s.controls.key["talk"], pad = L.s.controls.pad["talk"];
	if (!key.empty() && key != "NONE") s = key_display_name(key);
	if (!pad.empty()) s += (s.empty() ? "" : " or ") + L.ctl.pad_label(pad);
	return s;
}

// Push to talk's key and button, bound where the voice chat is set (the user, 28 December 2026: "den button fuer push to
// talk muss man dort direkt einstellen koennen"). A room can play a game of the other family than the one shown, so both
// families of games get what is bound here - except where the other one uses it for something else
void talk_bind(Launcher &L)
{
	const std::string key = L.s.controls.key["talk"], pad = L.s.controls.pad["talk"];
	ImGui::PushID("talk");
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Key"); ImGui::SameLine(ui::px(90)); ImGui::BeginGroup(); binding_cell(L, "talk", true, 150); ImGui::EndGroup();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Button"); ImGui::SameLine(ui::px(90)); ImGui::BeginGroup(); binding_cell(L, "talk", false, 260); ImGui::EndGroup();
	capture_popup(L);
	ImGui::PopID();
	if (L.in_game || L.s.own_bindings) return;
	const auto also = [](std::map<std::string, std::string> &other, const std::string &now) {
		for (const std::string &one : split_bindings(now))
			for (const auto &kv : other)
				if (const std::vector<std::string> v = split_bindings(kv.second); kv.first != "talk" && std::find(v.begin(), v.end(), one) != v.end()) return;
		other["talk"] = now;
	};
	if (L.s.controls.key["talk"] != key) also(L.s.other_key, L.s.controls.key["talk"]);
	if (L.s.controls.pad["talk"] != pad) also(L.s.other_pad, L.s.controls.pad["talk"]);
}

// The voice chat's settings: how it is spoken, which microphone, how loud
void voice_settings(Launcher &L)
{
	Settings::Network &n = L.s.network;
	const voice_chat::State v = voice_chat::state();
	edited(L, ui::Checkbox("Push to talk", &n.voice_push_to_talk));
	help("On: the others hear you only while you hold the key - a key, a pad's or a wheel's button: click the box below and press it (also on the Controls page, under Menu). "
	     "Off: they hear you whenever your microphone picks up something louder than the noise threshold below.");
	if (n.voice_push_to_talk)
	{
		talk_bind(L);
		if (talk_binding(L).empty()) ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "Nothing is set for it: click a box and press a key or a button.");
	}
	{
		// (the first choice follows the system's default microphone; a chosen one that is not plugged in stays chosen)
		const std::vector<std::string> list = voice_chat::devices();
		const std::string def = "The system's default microphone";
		bool there = n.voice_mic.empty();
		for (const std::string &d : list) there |= d == n.voice_mic;
		std::vector<std::string> all{std::string()};
		if (!there) all.push_back(n.voice_mic);
		all.insert(all.end(), list.begin(), list.end());
		int now = 0, step = 0;
		for (size_t i = 0; i < all.size(); i++) if (all[i] == n.voice_mic) now = int(i);
		const auto text = [&](size_t i) { return i == 0 ? def : i == 1 && !there ? all[i] + " (not connected)" : all[i]; };
		int to = now;
		ImGui::SetNextItemWidth(ui::px(360));
		if (g_console ? con_begin_combo("Microphone", text(size_t(now)).c_str(), &step) : ImGui::BeginCombo("Microphone", text(size_t(now)).c_str()))
		{
			for (size_t i = 0; i < all.size(); i++)
			{
				ImGui::PushID(int(i));
				if (ImGui::Selectable(text(i).c_str(), int(i) == now)) to = int(i);
				ImGui::PopID();
			}
			ui::EndCombo();
		}
		to = std::clamp(to + step, 0, int(all.size()) - 1);
		if (to != now) { n.voice_mic = all[size_t(to)]; edited(L, true); }
		help("The microphone or headset you speak into. A microphone that is unplugged and comes back is used again by itself.");
	}
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Microphone volume", &n.voice_mic_volume, 0, 300, "%d%%"));
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Noise threshold", &n.voice_gate, -70, -10, float(n.voice_gate) <= voice_chat::kGateOff ? "off" : "%d dB"));
	help("What is quieter than this is not sent: fans, keys, the room's noise - with push to talk too. Test the microphone and say nothing: set it so that the bar "
	     "stays left of the line and grey. When you speak it has to turn green. All the way left: off, everything is sent.");
	static bool testing = false;
	static double drawn = 0;
	if (ImGui::GetTime() - drawn > 0.5) testing = false;   // (the page was left)
	drawn = ImGui::GetTime();
	if (ui::Button(testing ? "Stop the test" : "Test the microphone", ui::px(220, 0))) testing = !testing;
	help("Shows what the microphone picks up. Nothing is sent to anybody meanwhile.");
	voice_chat::test_mic(testing);
	if (v.mic)
	{
		const float w = std::min(ui::px(300), ImGui::GetContentRegionAvail().x), h = ImGui::GetFontSize() * 0.7f;
		const ImVec2 a = ImGui::GetCursorScreenPos();
		const auto at = [&](float db) { return a.x + w * std::clamp((db + 70.0f) / 70.0f, 0.0f, 1.0f); };
		ImDrawList *dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), IM_COL32(70, 78, 96, 255), 2.0f);
		dl->AddRectFilled(a, ImVec2(at(v.level_db), a.y + h), v.level_db > -3.0f ? IM_COL32(255, 120, 60, 255) : v.level_db < float(n.voice_gate) ? IM_COL32(140, 146, 158, 255) : IM_COL32(110, 215, 110, 255), 2.0f);
		if (float(n.voice_gate) > voice_chat::kGateOff) dl->AddLine(ImVec2(at(float(n.voice_gate)), a.y - 2), ImVec2(at(float(n.voice_gate)), a.y + h + 2), IM_COL32(255, 255, 255, 255), 2.0f);
		ImGui::Dummy(ImVec2(w, h));
		ImGui::TextDisabled("%s", v.mic_name.c_str());
	}
	ImGui::SetNextItemWidth(ui::px(300));
	edited(L, ui::SliderInt("Volume of the others", &n.voice_volume, 0, 200, "%d%%"));
	help("How loud the others' voices are, beside the game's own volume (Audio page).");
}

// The voice chat on the Multiplayer page, all of it under one line that folds (the user, 28 December 2026: "man muss alle
// optionen fuer voice chat ausblenden koennen"). room: in a room or in its game
void voice_panel(Launcher &L, bool room)
{
	Settings::Network &n = L.s.network;
	if (!ui::Fold(!n.voice ? "Voice chat: off###voice" : n.voice_mic_off ? "Voice chat: on, microphone muted###voice" : "Voice chat: on###voice")) return;
	if (edited(L, ui::Checkbox("Voice chat", &n.voice))) L.mode_changed = true;
	help("Speak with the others in the room, here and during the game. Your microphone is only on in a room with somebody who can hear you. "
	     "The others need MidV Recomp with the voice chat too, and have to switch it on.");
	const voice_chat::State v = voice_chat::state();
	if (n.voice && room)
	{
		edited(L, ui::Checkbox("Mute my microphone", &n.voice_mic_off));
		if (v.others.empty()) ImGui::TextDisabled("%s", "Nobody else here has voice chat switched on yet. Your microphone is off.");
		for (const voice_chat::Speaker &o : v.others)
		{
			ImGui::PushID(o.cabinet);
			bool muted = o.muted;
			if (ui::Checkbox(("Mute " + o.name).c_str(), &muted)) voice_chat::mute(o.name, muted);
			if (o.speaking) { ui::SameLine(); ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "speaks"); }
			ImGui::PopID();
		}
		if (!v.others.empty())
		{
			const std::string at = talk_binding(L);
			if (v.sending) ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1), "The others hear you.");
			else if (n.voice_mic_off) ImGui::TextDisabled("Your microphone is muted.");
			else if (n.voice_push_to_talk && !at.empty()) ImGui::TextDisabled("Hold %s to speak.", at.c_str());
			else if (!n.voice_push_to_talk && v.mic) ImGui::TextDisabled("Speak: the others hear you as soon as you do.");
		}
	}
	if (!v.problem.empty()) ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "%s", v.problem.c_str());
	voice_settings(L);
}

// Who speaks right now - this player too: over whatever is shown, at the left edge of a game's picture or in the
// launcher's lower right corner, where no button is (corner: how far above the lower edge; -1: not there). False: nobody
bool voice_marks(float size, bool draw, float corner = -1.0f)
{
	const voice_chat::State v = voice_chat::state();
	std::vector<std::string> who;
	if (v.sending) who.push_back("You are speaking");
	for (const voice_chat::Speaker &o : v.others) if (o.speaking && !o.muted) who.push_back(o.name);
	if (who.empty()) return false;
	if (!draw) return true;
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImFont *const f = ImGui::GetFont();
	ImDrawList *dl = ImGui::GetForegroundDrawList();
	const float line = size * 1.5f;
	float y = corner >= 0 ? vp->Pos.y + vp->Size.y - corner - size * 0.9f - line * float(who.size()) : vp->Pos.y + vp->Size.y * 0.81f;
	for (const std::string &w : who)
	{
		const ImVec2 t = f->CalcTextSizeA(size, FLT_MAX, 0.0f, w.c_str());
		const float x = corner >= 0 ? vp->Pos.x + vp->Size.x - t.x - size * 2.8f : vp->Pos.x + size * 0.9f;
		dl->AddRectFilled(ImVec2(x, y), ImVec2(x + t.x + size * 1.9f, y + line - size * 0.15f), IM_COL32(12, 14, 20, 190), size * 0.25f);
		dl->AddCircleFilled(ImVec2(x + size * 0.75f, y + line * 0.45f), size * 0.26f, &w == &who[0] && v.sending ? IM_COL32(255, 190, 70, 255) : IM_COL32(110, 215, 110, 255));
		dl->AddText(f, size, ImVec2(x + size * 1.4f, y + (line - size * 0.15f - size) * 0.5f), IM_COL32(240, 242, 248, 255), w.c_str());
		y += line;
	}
	return true;
}

// (the Multiplayer page, in the launcher and over a game) on the way into a public room
void page_joining()
{
	const ImVec4 green(0.55f, 0.9f, 0.55f, 1);
	reach::Room r;
	ui::SeparatorText("Joining");
	if (reach::find(g_public, r)) ImGui::Text("%s - %s", kRoomGameNames[room_game_index(r.game)], r.name.c_str());
	ImGui::TextColored(green, "%s", reach::line() == reach::Line::Asking ? "Asking the host to let you in ..." : "Making the direct connection to the host ...");
	if (ui::Button("Cancel", ui::px(180, 0))) { g_public.clear(); reach::leave(); }
}
// ... and in a room
void page_room(Launcher &L)
{
	const ImVec4 green(0.55f, 0.9f, 0.55f, 1), orange(1, 0.7f, 0.2f, 1);
	const int room_game = room_game_index(g_room.game());
	ui::SeparatorText(g_room.hosting() ? "Your room" : "In the room");
	if (g_room.hosting()) room_game_choice(L);
	else ImGui::Text("%s%s%s", kRoomGameNames[room_game], g_room.version().empty() || room_game != 1 ? "" : ", revision ", g_room.version().empty() || room_game != 1 ? "" : revision_text(g_room.version()).c_str());
	{
		// what is happening right now, and what there is to do
		const int here = int(g_room.members().size());
		std::string now;
		if (!g_room.hosting()) now = g_room.cabinet() ? L.in_game ? "You are in the room. Play on: when the host starts, this game ends and the room's game opens by itself."
		                                                          : "You are in the room. Nothing to do: your game starts by itself when the host starts it."
		                                              : "Connected. Waiting for the host's list of players...";
		else if (reach::hosting()) now = here < 2 ? "Your room is on the public list. Wait here for the players - they come in by themselves."
		                                          : std::to_string(here) + " players are here. Start the game when everyone is in.";
		else if (g_room.router_asked()) now = "Asking your router to let the other players in (a few seconds)...";
		else if (here < 2) now = "Your room is open. Pass on the invite code and wait here for the players.";
		else now = std::to_string(here) + " players are here. Start the game when everyone is in.";
		ImGui::TextColored(green, "%s", now.c_str());
	}
	if (!g_room.hosting() && g_game_changed) ImGui::TextColored(green, "The host has changed the game: %s is next.", kRoomGameNames[room_game]);
	if (!g_room.hosting() && g_room.roms_missing())
		ImGui::TextColored(orange, "This PC has no ROM set for %s: you cannot play along until it is in your ROM folder, or the host chooses another game.", kRoomGameNames[room_game]);
	// (two revisions of a game do not race each other, and neither do two releases of this program)
	if (!g_room.hosting() && room_game == 1 && !g_room.version().empty() && g_room.version() != L.s.version_world)
		ImGui::TextDisabled("The host plays revision %s: for this room your game starts in it too (your own setting stays %s).", revision_text(g_room.version()).c_str(), revision_text(L.s.version_world).c_str());
	if (!g_room.hosting() && room_game == 7 && !g_room.version().empty() && g_room.version() != L.s.version_2049)
		ImGui::TextDisabled("The host plays %s: for this room your game starts in it too (your own setting stays %s). It needs that set in your ROM folder.", revision_text(g_room.version()).c_str(), revision_text(L.s.version_2049).c_str());
	if (!g_room.hosting() && !g_room.other_release().empty())
		ImGui::TextColored(orange, "The host uses MidV Recomp %s, this PC %s. Linked play needs the same release on every PC.", g_room.other_release().c_str(), MIDV_VERSION_TEXT);
	for (const WaitRoom::Member &m : g_room.members())
	{
		ImGui::BulletText("Cabinet %d   %s%s%s", m.cabinet, m.name.c_str(), m.cabinet == 1 ? "   (host)" : "", m.cabinet == g_room.cabinet() ? "   <- you" : "");
		if (m.ping_ms >= 0)
		{
			// the ping between this player's launcher and the host's
			ui::SameLine();
			if (m.ping_ms < 80) ImGui::TextColored(green, "  ping %d ms - good", m.ping_ms);
			else if (m.ping_ms < 150) ImGui::TextColored(ImVec4(0.95f, 0.9f, 0.4f, 1), "  ping %d ms - playable", m.ping_ms);
			else ImGui::TextColored(orange, "  ping %d ms - slow: the other cars will lag behind", m.ping_ms);
		}
		if (!m.release.empty())
		{
			ui::SameLine();
			ImGui::TextColored(orange, "  MidV Recomp %s - another release than yours (%s)", m.release.c_str(), MIDV_VERSION_TEXT);
		}
		if (m.no_roms) { ui::SameLine(); ImGui::TextColored(orange, "  no ROM set for this game there"); }
	}
	chat_panel();
	voice_panel(L, true);
	ImGui::Spacing();
	if (g_room.hosting())
	{
		// One code (two until 24 December 2026, one for players elsewhere and one for the own network; the user: "warum
		// gibt's zwei Nummern"): the one for players elsewhere also works in the own network, where the launcher finds
		// the room by itself. Only a room the router did not open has the own network's code.
		if (reach::hosting())
		{
			const std::string own = reach::code_of(reach::secret());
			if (!own.empty())
			{
				draw_lock(); ImGui::SameLine();
				ImGui::Text("Private room. Its password:  %s", own.c_str());
				ui::SameLine();
				if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(own.c_str());
			}
			if (const std::string t = reach::trouble(); !t.empty()) ImGui::TextColored(orange, "%s", t.c_str());
			else if (!own.empty()) ImGui::TextDisabled("Everyone sees it in the list, with a lock. Only who has the password comes in.");
			else ImGui::TextDisabled("Everyone sees it. No invite code and no port forwarding is needed.");
		}
		else if (!g_room.internet_code().empty())
		{
			ImGui::Text("Invite code:  %s", g_room.internet_code().c_str());
			ui::SameLine();
			if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(g_room.internet_code().c_str());
			ImGui::TextDisabled("For everyone. Players in your own network can also pick the room from their list of open rooms.");
		}
		else if (g_room.router_asked()) ImGui::TextDisabled("Invite code: asking the router...");
		else
		{
			if (!g_room.note().empty()) ImGui::TextWrapped("%s", g_room.note().c_str());
			ImGui::TextWrapped("What helps: forward TCP and UDP port %d to this PC in your router, or let a player host whose router opens the port by itself. A public room needs neither.", g_room.port());
			if (const std::string lan = room::local_ip(); !lan.empty())
			{
				// (players in the same network do not need the router)
				const std::string c = room::invite_encode(lan, g_room.port());
				ImGui::Text("Invite code, for players in your own network only:  %s", c.c_str());
				ui::SameLine();
				if (ImGui::SmallButton("Copy##lan")) ImGui::SetClipboardText(c.c_str());
			}
		}
		ImGui::Spacing();
		if (ui::Button("Start the game for everyone", ui::px(260, 0))) { g_room_say.clear(); g_room.start(); }
		help("Every launcher in the room starts the game now, yours as the host. The games load behind their loading picture and go to the "
		     "selection of track and car together: the coins and START are pressed for everyone at the same moment "
		     "(\"Go to the selection for everyone\" below; off: everyone puts in coins and presses START). "
		     "When the game ends - Esc - everyone is back in this room.");
		ui::SameLine();
	}
	else if (!g_room.note().empty()) ImGui::TextWrapped("%s", g_room.note().c_str());
	if (ui::Button(g_room.hosting() ? "Close the room" : "Leave the room", ui::px(180, 0))) 
	{
		// (a guest's line ends with it: public_tick took a line that still stood for the way into the room and went in again
		// at once - the first race between two homes, 27 December 2026: the guest "wurde 3 mal wieder automatisch reingesetzt")
		const bool guest = !g_room.hosting();
		g_room_say.clear(); g_room_error.clear();
		g_rejoin.on = false;
		g_room.close();
		if (guest && !g_public.empty()) { g_public.clear(); reach::leave(); }
	}
}

// The button that opens a private room, and its password beside it. true: pressed, with one that will do
bool private_room(Launcher &L)
{
	Settings::Network &n = L.s.network;
	static char code[reach::kCodeMost + 1]; static bool init = false;
	if (!init) { std::snprintf(code, sizeof code, "%s", n.room_password.c_str()); init = true; }
	bool pressed = ui::Button("Open a private room", ui::px(L.in_game ? 240.0f : 220.0f, 0));
	ui::SameLine();
	ImGui::SetNextItemWidth(ui::px(160));
	if (edited(L, text_field("Password", code, sizeof code, "your own password"))) n.room_password = code;
	help("You choose the password: 4 to 12 letters or digits, small or capital makes no difference. Everyone sees the room in the list with a lock beside it; "
	     "only the players you give the password to come in. No port has to be forwarded.");
	if (!pressed) return false;
	g_room_error = reach::plain_code(n.room_password).empty() ? "Choose the room's password first: 4 to 12 letters or digits." : "";
	return g_room_error.empty();
}

// Multiplayer: players elsewhere meet in a room; the host starts the game for everyone. (One page with the local network,
// "Network / Link", until 24 December 2026; the user: each its own tab. "Online" until 27 December 2026, when the public
// rooms came and the pause menu got the page too.)
void page_online(Launcher &L)
{
	Settings::Network &n = L.s.network;
	const ImVec4 green(0.55f, 0.9f, 0.55f, 1), orange(1, 0.7f, 0.2f, 1);
	if (L.in_game)
	{
		const int game = game_order_index(game_of_version(L.s.version));
		const bool linked = n.mode != 0;
		if (linked && chat::ready())
		{
			// (the machine stands still under the menu, and the others drive on: written over the running game)
			ui::SeparatorText("Chat");
			if (ui::Button("Write to the other players", ui::px(260, 0))) { L.chat_next = true; L.game_action = 1; }
			help("The game goes on, with a line to write in over its picture - with the keyboard or with keys on the screen. In the race the key for the chat opens it too (T, Controls page).");
		}
		if (linked && n.room_mode) voice_panel(L, true);
		if (!linked && g_room.active()) page_room(L);
		else if (!linked && !g_public.empty()) page_joining();
		else
		{
			ui::SeparatorText("Open rooms");
			rooms_list(L, !linked);
			if (!g_room_error.empty()) ImGui::TextWrapped("%s", g_room_error.c_str());
		}
		if (linked) ImGui::TextWrapped("This game is linked with other players right now. Exit it to go to another room.");
		else if (!g_room.active() && g_public.empty())
		{
			ImGui::TextDisabled(L.keeps_room ? "Join, and play on until the host starts: then this game ends and the room's game opens by itself." : "Joining a room ends this game and goes to the room.");
			ui::SeparatorText("Open a room");
			ImGui::TextDisabled("Opening a room ends this game and goes to the room.");
			const int pick = new_room_game(L, game);
			const std::string go = std::string("--room-return host --room-game ") + kRoomGames[pick] + " --room-port " + std::to_string(n.port);
			if (ui::Button("Open a public room", ui::px(240, 0))) { L.room_go = go + " --room-public new"; L.game_action = 3; }
			help(kPublicHelp);
			if (private_room(L)) { L.room_go = go + " --room-public new:" + reach::plain_code(n.room_password); L.game_action = 3; }
			if (ui::Button("Open with an invite code", ui::px(240, 0))) { L.room_go = go; L.game_action = 3; }
			help("A room that is in no list, for the players you give the invite code to. Your router has to open the port for it (it is asked), or you forward it.");
		}
		ImGui::Spacing();
		if (!ui::Fold("Options")) return;
		ui::SeparatorText("Public rooms");
		edited(L, ui::Checkbox("Show public rooms", &n.rooms_show));
		help("The list is kept by ntfy.sh, a free public message service: the program listens there as long as this is on. Off: no connection to it.");
		edited(L, ui::Checkbox("Say when a room opens", &n.rooms_notice));
		help("A line at the lower edge of the game's picture for a few seconds when somebody opens a public room.");
		if (!linked && !g_room.active()) voice_panel(L, false);
		return;
	}
	ImGui::TextWrapped("Races against players elsewhere - two in Cruis'n USA, up to four in the other games. One player opens a room, the others join it, "
	                   "and the host starts the game for all.");
	if (!g_console) network_notice();   // (in Big Picture's menu at the end: the cursor starts at the rooms)
	static char name[32]; static bool name_init = false;
	if (!name_init) { std::snprintf(name, sizeof name, "%s", n.name.c_str()); name_init = true; }
	static char code[128] = "";

	// (Greyed out from 11 to 20 December 2026; since then open for testing, the user's decision.)
	if (!g_room_say.empty()) ImGui::TextColored(orange, "%s", g_room_say.c_str());
	if (!g_room.active() && g_rejoin.on)
	{
		// back from a game of the room: the host's room is looked for until it is open again
		ui::SeparatorText("Back to the room");
		ImGui::TextColored(green, "%s", !g_public.empty() ? "Connecting to the room ..."
		                                : g_room.host_in_game() ? "The host's game is still running. You are back in the room as soon as it ends - nothing to do."
		                                                        : "Looking for the host's room - you are back in it as soon as the host is. Nothing to do.");
		if (ui::Button("Stop looking", ui::px(180, 0))) { g_rejoin.on = false; g_room_say.clear(); if (!g_public.empty()) { g_public.clear(); reach::leave(); } }
	}
	else if (!g_room.active() && !g_public.empty()) page_joining();
	else if (!g_room.active())
	{
		const auto your_name = [&] {
			ImGui::SetNextItemWidth(ui::px(300));
			if (edited(L, text_field("Your name", name, sizeof name))) n.name = name;
			help("What the other players see: in the room, and for a public room in the list.");
		};
		if (!g_console) your_name();   // (in Big Picture's menu below the buttons: a pad starts at the rooms, not in a text field)

		// ---- rooms that are open right now
		ui::SeparatorText("Open rooms");
		rooms_list(L, true);
		if (!g_room_error.empty()) ImGui::TextWrapped("%s", g_room_error.c_str());
		if (!g_room.note().empty()) ImGui::TextDisabled("%s", g_room.note().c_str());

		// ---- a room of one's own
		ui::SeparatorText("Open a room");
		const int game = new_room_game(L, game_order_index(L.settings_game()));
		if (ui::Button("Open a public room", ui::px(220, 0)))
		{
			g_room_error.clear(); g_room_say.clear();
			if (!public_open(L, game, "", g_room_error)) g_room_error = "The room could not be opened: " + g_room_error + ".";
		}
		help(kPublicHelp);
		if (private_room(L))
		{
			g_room_say.clear();
			if (!public_open(L, game, ":" + reach::plain_code(n.room_password), g_room_error)) g_room_error = "The room could not be opened: " + g_room_error + ".";
		}
		if (ui::Button("Open with an invite code", ui::px(220, 0)))
		{
			g_room_error.clear(); g_room_say.clear();
			if (!g_room.open(n.port, kRoomGames[game], n.name, game == 0 ? 2 : 4, n.upnp, g_room_error, room_version(L, game))) g_room_error = "The room could not be opened: " + g_room_error + ".";
		}
		help("A room that is in no list, for the players you give the invite code to. Your launcher asks the router to let them in and shows the code to pass on. "
		     "Everyone plays the game in the revision you have set (Game settings, Version).");
		if (g_console) your_name();

		// ---- somebody else's room
		ui::SeparatorText("Join with an invite code");
		ImGui::SetNextItemWidth(ui::px(300));
		text_field("Invite code", code, sizeof code);
		help("The invite code a host gives you (like K7QF-2M9A-XP3D).");
		if (ui::Button("Join the room", ui::px(220, 0)))
		{
			g_room_error.clear(); g_room_say.clear();
			std::string a; int p = n.port;
			if (!room::invite_decode(code, a, p)) g_room_error = "That is not an invite code.";
			else if (!room_join_address(a, p, n.name, g_room_error)) g_room_error = "Not joined: " + g_room_error + ".";
		}
	}
	else page_room(L);
	// (folded, the user, 27 December 2026: "sonst ueberlaedt einen das fenster")
	ImGui::Spacing();
	if (ui::Fold("Options"))
	{
	ui::SeparatorText("Public rooms");
	edited(L, ui::Checkbox("Show public rooms", &n.rooms_show));
	help("The list is kept by ntfy.sh, a free public message service: the launcher and the games listen there as long as this is on. Off: no connection to it.");
	edited(L, ui::Checkbox("Say in a game when a room opens", &n.rooms_notice));
	help("A line at the lower edge of the game's picture for a few seconds when somebody opens a public room; the pause menu's Multiplayer page joins it.");
	network_in_game(L, true);
	if (!g_room.active()) voice_panel(L, false);
	}
	if (ui::Fold("Trouble: the log and a report file")) network_trouble(L);
	if (g_console) network_notice();
}

// Local network: cabinets that stand together. A lasting setting, off by default: with it on, this cabinet's games link by
// themselves whenever they are started (also directly, without the launcher).
void page_lan(Launcher &L)
{
	Settings::Network &n = L.s.network;
	ImGui::TextWrapped("Linked cabinets in one network, as in the arcade - two in Cruis'n USA, up to four in Cruis'n World, Off Road Challenge, "
	                   "Cruis'n Exotica, California Speed, San Francisco Rush and The Rock. Set once; from then on this cabinet's games link every time they start.");
	network_notice();
	ui::SeparatorText("Local network");
	bool on = n.mode != 0;
	if (edited(L, ui::Checkbox("Link this cabinet", &on))) n.mode = on ? (n.mode ? n.mode : 1) : 0;
	help("For cabinets that stand together in one network, for example two machines side by side. Off: every game runs by itself. "
	     "On: this cabinet's games link with the other cabinets every time they start, without anything to do here again. "
	     "Set the same revision of a game on all cabinets (Game settings, Version).");
	if (n.mode)
	{
		static const char *const roles[] = {"Master", "Slave"};
		int role = n.mode == 2 ? 1 : 0;
		ImGui::SetNextItemWidth(ui::px(300));
		if (combo(L, "This cabinet is", role, roles)) n.mode = role ? 2 : 1;
		help("One cabinet is the master, every other one a slave. Start the master's game first.");
		if (n.mode == 2)
		{
			static const char *const numbers[] = {"2", "3", "4"};
			int c = std::clamp(n.cabinet, 2, 4) - 2;
			ImGui::SetNextItemWidth(ui::px(300));
			if (combo(L, "Cabinet number", c, numbers)) n.cabinet = c + 2;
			help("The master is cabinet 1; each slave has another number. Cruis'n USA links two cabinets: its slave is 2.");
			static char addr[128]; static bool addr_init = false;
			if (!addr_init) { std::snprintf(addr, sizeof addr, "%s", n.address.empty() ? "auto" : n.address.c_str()); addr_init = true; }
			ImGui::SetNextItemWidth(ui::px(300));
			if (edited(L, ImGui::InputText("Master's address", addr, sizeof addr))) n.address = addr[0] ? addr : "auto";
			help("\"auto\": the slave finds the master in the network by itself when a game starts. Or the master's address, for example 192.168.1.20.");
		}
		else ImGui::TextDisabled("Cabinet number 1.  This cabinet's address: %s", room::local_ip().c_str());
		ImGui::SetNextItemWidth(ui::px(300));
		edited(L, ImGui::InputInt("Port", &n.port, 0, 0));
		n.port = std::clamp(n.port, 1, 65535);
		help("The same on all cabinets (TCP and UDP).");
	}
	network_in_game(L, false);
	network_trouble(L);
}

// (About page) this program's release, and whether there is a newer one
void updates_part(Launcher &L)
{
	ImGui::Spacing();
	ui::SeparatorText("Updates");
	ImGui::Text("This is version %s.", update::own_version());
	if (!update::allowed()) { ImGui::TextWrapped("RecompLauncher has started this program and installs its updates."); return; }
	const update::Info i = update::info();
	if (i.state == update::State::Available)
	{
		if (ui::Button(("Update to " + i.version + " ...").c_str())) L.update_ask = true;
	}
	else
	{
		ImGui::BeginDisabled(i.state == update::State::Checking);
		if (ui::Button("Look for a new version")) update::check();
		ImGui::EndDisabled();
		ui::SameLine();
		if (i.state == update::State::Checking) ImGui::TextDisabled("Asking GitHub ...");
		else if (i.state == update::State::UpToDate) ImGui::TextDisabled("There is no newer one.");
		else if (i.state == update::State::Failed && !i.installing) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "%s", i.error.c_str());
	}
	if (ui::Checkbox("Look for a new version when the launcher opens", &L.s.update_check)) L.mode_changed = true;
	help("The launcher asks GitHub which releases there are, and asks you before it installs one. Nothing about you or this PC is sent. "
	     "Your settings, saves, ROMs and textures stay as they are.");
}

void page_about(Launcher &L)
{
	auto head = [](const char *t) { ImGui::Spacing(); ui::SeparatorText(t); };
	auto line = [](const char *what, const char *text) {
		ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1), "%s", what);
		ImGui::Indent();
		ImGui::TextWrapped("%s", text);
		ImGui::Unindent();
	};
	ImGui::TextWrapped("Cruis'n USA, Cruis'n World, Off Road Challenge, Cruis'n Exotica, California Speed, San Francisco Rush, San Francisco Rush The Rock, San Francisco Rush 2049 and CART Fury for %s", kLinux ? "Linux and the Steam Deck" : "Windows");
	ImGui::TextDisabled("PC version by Endprodukt, 2026   -   github.com/Endprodukt/midv-recomp");
	if (const Launcher::Logo &m = maker_logo(L); m.tex)
	{
		const float w = 230.0f * ImGui::GetFontSize() / 16.0f;
		ImGui::Spacing();
		ImGui::Image(ImTextureID(intptr_t(m.tex)), ImVec2(w, w * float(m.h) / float(m.w)));
	}
	if (!L.in_game) updates_part(L);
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
	line("California Speed (1998)", "Developed by Atari Games (Milpitas), published by Atari Games and Midway. The same applies: all "
	                                "rights to the game, its name, artwork, ROMs and hard disk belong to their owners.");
	line("San Francisco Rush (1996), San Francisco Rush The Rock (1997)", "Developed and published by Atari Games (Milpitas). The same applies: all "
	                                "rights to the games, their names, artwork, ROMs and hard disks belong to their owners.");
	line("San Francisco Rush 2049 (1999)", "Developed and published by Atari Games (Milpitas). The same applies: all "
	                                "rights to the game, its name, artwork, ROMs and hard disk belong to their owners.");
	line("CART Fury Championship Racing (2000)", "Developed and published by Midway Games. The same applies: all "
	                                "rights to the game, its name, artwork, ROMs and hard disk belong to their owners.");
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
	if (kLinux)
	{
		line("SDL3", "zlib licence. Copyright (c) 1997-2026 Sam Lantinga. (window, sound, controllers)");
		line("Roboto, Barlow Condensed", "Apache License 2.0, Copyright 2011 Google Inc.; SIL Open Font License 1.1, Copyright 2017 The Barlow Project Authors. (the menus' letters)");
	}
	else line("Windows APIs", "OpenGL, Vulkan, WASAPI, DirectInput 8 and XInput as shipped with Windows and the graphics driver.");
	ImGui::Spacing();
	ImGui::TextDisabled("The full licence texts are in LICENSES.txt next to the program.");
}

// the launcher's pictures are resources of the program (assets/cruisn_launcher.rc)
// A game's own logo (12 December 2026: Cruis'n World's and Off Road Challenge's beside Cruis'n USA's, from the user;
// Cruis'n Exotica's, its loading picture and its icon from the user on 14 December 2026)
const char *game_logo(int game)
{
	return game == kGameFury ? "CARTFURY_LOGO" : game == kGame2049 ? "RUSH2049_LOGO" : game == kGameRock ? "ROCK_LOGO" : game == kGameRush ? "RUSH_LOGO" : game == kGameCalspeed ? "CALSPEED_LOGO" : game == kGameExotica ? "EXOTICA_LOGO" : game == kGameOffroad ? "OFFROAD_LOGO" : game == kGameWorld ? "WORLD_LOGO" : "USA_LOGO";
}

GLuint load_picture(const char *name, int &w, int &h)
{
	HRSRC res = FindResourceA(nullptr, name, MAKEINTRESOURCEA(10));   // RT_RCDATA
	if (!res) return 0;
	HGLOBAL mem = LoadResource(nullptr, res);
	const uint8_t *data = mem ? static_cast<const uint8_t *>(LockResource(mem)) : nullptr;
	std::vector<uint8_t> rgba;
	if (!data || !png_decode_rgba(data, SizeofResource(nullptr, res), w, h, rgba)) return 0;
	return make_picture(rgba.data(), w, h, true);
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
	// (testing aid: CRUISN_NAV, a string of presses - d u l r, a accept, b back, s Start, y Y, p n the shoulder buttons - one every eighth frame from the 16th on)
	static const char *nav_script = g_room_returned ? nullptr : std::getenv("CRUISN_NAV");   // (not in the launcher that a room's game comes back to)
	static int nav_tick = 0;
	if (nav_script)
	{
		const int i = nav_tick++ - 16;
		if (i >= 0 && size_t(i / 8) < std::strlen(nav_script) && i % 8 < 3)
		{
			const char k = nav_script[i / 8];
			n.down |= k == 'd'; n.up |= k == 'u'; n.left |= k == 'l'; n.right |= k == 'r'; n.accept |= k == 'a'; n.back |= k == 'b'; n.menu |= k == 's';
			n.prev |= k == 'p'; n.next |= k == 'n'; n.rooms |= k == 'y';
		}
	}
	const bool pad_was = g_pad_accept;
	g_pad_accept = n.pad_accept || (nav_script && n.accept);
	g_pad_press = g_pad_accept && !pad_was;
	// (the press that opened the keys from a field being written in is over first: it wrote the letter the cursor stands on)
	static bool kept = false;
	if (!g_pad_accept) kept = false;
	if (g_keys_open) { n.accept = g_pad_accept && !kept; n.back = n.pad_back; io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard; }   // (the keys on the screen, and a keyboard beside them)
	else
	{
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		kept = io.WantTextInput && g_pad_accept;
		if (io.WantTextInput) n.accept = n.back = false;             // typing: Enter and Backspace are the text field's
	}
	const bool keys_open = g_keys_open;
	g_keys_open = false;
	io.AddKeyEvent(ImGuiKey_GamepadDpadUp, n.up);
	io.AddKeyEvent(ImGuiKey_GamepadDpadDown, n.down);
	io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, n.left);
	io.AddKeyEvent(ImGuiKey_GamepadDpadRight, n.right);
	io.AddKeyEvent(ImGuiKey_GamepadFaceDown, n.accept);
	io.AddKeyEvent(ImGuiKey_GamepadFaceRight, n.back);
	io.AddKeyEvent(ImGuiKey_GamepadL1, n.prev);                  // (Big Picture's tabs: con_tabs)
	io.AddKeyEvent(ImGuiKey_GamepadR1, n.next);
	const bool esc = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 && GetForegroundWindow() == GetActiveWindow();
	const bool back = n.back || esc;
	const bool edge = back && !L.back_held;
	L.back_held = back;
	// (Big Picture: Start - or the options menu's button, or Tab - opens the chosen game's settings)
	if (n.menu && !L.menu_held) L.menu_pressed = true;
	L.menu_held = n.menu;
	if (n.rooms && !L.rooms_held) L.rooms_pressed = true;   // (and Y the page with the public rooms)
	L.rooms_held = n.rooms;
	if (L.tab && L.big) { L.tab = false; L.menu_pressed = true; }
	if (!L.big) L.menu_pressed = L.rooms_pressed = false;
	if (L.ask) { L.tab = false; L.menu_pressed = false; if (edge) L.ask_back = true; return false; }   // (the question: back to the menu)
	if (L.update_ask) { L.tab = false; L.menu_pressed = false; if (edge) L.update_back = true; return false; }
	if (!g_code_room.empty()) { L.tab = false; L.menu_pressed = false; if (edge && !keys_open) g_code_back = true; return false; }   // (a private room's password)
	if (L.tab) { L.tab = false; if (L.cap == Launcher::Cap::None) L.focus_req = L.page_focused ? 1 : 2; }
	if (!edge || L.busy || L.cap != Launcher::Cap::None) return false;
	if (L.big || L.big_return || (L.in_game && !L.s.pause_window)) menu_sound::play(menu_sound::Back);   // (Big Picture and its menus, the pause menu)
	if (L.page_focused) { L.focus_req = 1; return false; }      // from the page back to the list
	return true;                                                 // from the list: out of the menu
}

ImFont *g_big_font = nullptr;   // (Big Picture's game title)
void load_font(float scale, bool big = false, bool clear = false)
{
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
	io.BackendFlags |= ImGuiBackendFlags_HasGamepad;            // (fed by feed_nav, not by the backend's own XInput code)
	// (Big Picture's pages, `clear`: the semibold cut, which stays plain from a couch and on a handheld's small screen)
	const char *const face = clear && file_there("C:/Windows/Fonts/seguisb.ttf") ? "C:/Windows/Fonts/seguisb.ttf" : "C:/Windows/Fonts/segoeui.ttf";
	if (file_there(face)) io.Fonts->AddFontFromFileTTF(face, 16.0f * scale);
	else { ImFontConfig fc; fc.SizePixels = 15.0f * scale; io.Fonts->AddFontDefault(&fc); }
	g_big_font = nullptr;
	if (big)
		if (FILE *f = std::fopen("C:/Windows/Fonts/segoeuib.ttf", "rb")) { std::fclose(f); g_big_font = io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeuib.ttf", 40.0f * scale); }
	// (Big Picture's menu: its titles and its list of pages in a heavy slanted cut, the bold one where that is missing)
	g_head_font = nullptr;
	if (clear)
		for (const char *const head : {"C:/Windows/Fonts/seguibli.ttf", "C:/Windows/Fonts/segoeuiz.ttf", "C:/Windows/Fonts/segoeuib.ttf"})
			if (file_there(head)) { g_head_font = io.Fonts->AddFontFromFileTTF(head, 32.0f * scale); break; }
}

// Big Picture's measure for the menu's pages: by the window's height, not by the screen's scaling - 600 lines of the
// menu's measure from top to bottom (the launcher's window has 760) and never less than 960 across. A handheld's
// 1280 x 800 gets letters a third larger than the window's, a television's 1080 lines nearly twice.
float big_scale(HWND hwnd, float otherwise)
{
	RECT cr{};
	GetClientRect(hwnd, &cr);
	if (cr.bottom <= 0 || cr.right <= 0) return otherwise;
	return std::clamp(std::round(std::min(float(cr.bottom) / 600.0f, float(cr.right) / 960.0f) * 20.0f) / 20.0f, 1.0f, 5.0f);
}

// The size of everything in the menu, anew (between two frames): the fonts and the style's measures. The launcher's
// window has the screen's scaling; Big Picture goes by the window's height (big_scale).
void set_ui_scale(float scale, bool big, bool clear)
{
	ImGuiIO &io = ImGui::GetIO();
	io.Fonts->Clear();
	load_font(scale, big, clear);
	io.Fonts->Build();
	ImGui_ImplOpenGL3_DestroyFontsTexture();
	ImGui_ImplOpenGL3_CreateFontsTexture();
	ImGui::GetStyle() = ImGuiStyle();
	apply_style();
	ImGui::GetStyle().ScaleAllSizes(scale);
}

void choose_game(Launcher &L, int game, HWND hwnd, bool room)
{
	// (a room's game starts for all of its players at once: no question then, the changes are saved)
	if (L.dirty && !room) { L.ask = true; L.ask_game = game; return; }
	std::string &path = L.s.game_rom(game);
	if (path.empty() || GetFileAttributesA(exe_relative(path).c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		// (the game's set is not in the ROM folder: another folder, or back to the Home page)
		std::string pth = exe_relative(L.s.rom_folder);
		const std::string title = std::string("Choose the folder with ") + L.s.zip_name(game);
		if (browse_folder(hwnd, pth, title.c_str())) { L.s.rom_folder = pth; L.s.resolve_roms(); L.dirty = true; }
		if (GetFileAttributesA(exe_relative(path).c_str()) == INVALID_FILE_ATTRIBUTES)
		{
			L.page = P_HOME;
			L.status = std::string(L.s.zip_name(game)) + " is not in the ROM folder.";
			return;
		}
	}
	L.s.rom = path;
	L.s.version = L.s.game_version(game);
	L.s.nvram = default_nvram_for_version(L.s.version);
	// (Cruis'n Exotica keeps its save as a folder of the board's memories and makes it itself: main_zeus2_win.cpp)
	// (California Speed, San Francisco Rush, The Rock, Rush 2049 and CART Fury too: main_seattle_win.cpp)
	if (game == kGameExotica || game == kGameCalspeed || game == kGameRush || game == kGameRock || game == kGame2049 || game == kGameFury) { L.play = true; return; }
	if (!prepare_version_nvram(L.s, L.s.version, exe_relative(L.s.nvram)))
	{
		L.status = "Could not prepare this version's save in nvram/.";
		return;
	}
	L.play = true;
}

// the chosen page's contents: in the launcher's window, the pause menu and Big Picture's panel
void page_body(Launcher &L)
{
	if (L.in_game && L.page == P_VIDEO)
	{
		// (Big Picture's panel is narrower than the note: in lines there)
		if (g_console) ImGui::PushTextWrapPos(0.0f);
		ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "Renderer, monitor, draw distance, display sync and textures: from the next start; the aspect ratio too in USA, World and Off Road (in Exotica at once). The rest applies at once.");
		if (g_console) ImGui::PopTextWrapPos();
	}
	switch (L.page)
	{
	case P_HOME: page_home(L); break;
	case P_VIDEO: page_video(L); break;
	case P_AUDIO: page_audio(L); break;
	case P_CONTROLS: page_controls(L); break;
	case P_GAME: page_game(L); break;
	case P_DIP: page_dip(L); break;
	case P_OUTPUTS: page_outputs(L); break;
	case P_ONLINE: page_online(L); break;
	case P_LAN: page_lan(L); break;
	case P_ABOUT: page_about(L); break;
	default: break;
	}
	if (std::getenv("CRUISN_SCROLL")) ImGui::SetScrollY(ImGui::GetScrollMaxY());   // (testing aid: CRUISN_SHOT's picture shows the page's end)
}

// SAVE and SAVE FOR THIS GAME, as pressed in the menu's list and in Big Picture's
void save_pressed(Launcher &L, bool for_game)
{
	const char *const shown_game = game_title(L.in_game ? game_of_version(L.s.version) : L.settings_game());
	L.dirty = false;
	if (!L.in_game) nv_save(L);
	// (a renderer chosen in the pause menu waits until the menu is closed: saved as chosen)
	const Renderer running = L.s.video.renderer;
	if (L.in_game) L.s.video.renderer = L.pending_renderer;
	int changed = -1;
	if (for_game) L.status = save_for_game(L) ? std::string("Saved for ") + shown_game + " alone." : "Saving failed.";
	else if (!save_all(L, &changed)) L.status = "Saving failed.";
	else if (changed < 0) L.status = "Saved for all games.";
	else if (changed == 0) L.status = "Saved. No changes here for the other games.";
	else L.status = "Saved for all games: " + std::to_string(changed) + (changed == 1 ? " change." : " changes.");
	if (L.in_game) L.s.video.renderer = running;
}

// the settings as they were before the changes: in the pause menu as it was opened (or last saved), in the launcher as
// the files have them, with the chosen game's own where it has any
void discard_changes(Launcher &L)
{
	if (L.in_game) { L.s = L.clean; L.pending_renderer = L.clean_renderer; }
	else
	{
		Settings saved;
		saved.load(L.ini_path);
		saved.big_picture = L.s.big_picture; saved.menu_sounds = L.s.menu_sounds;   // (chosen in the menu itself: mode_changed)
		saved.update_check = L.s.update_check; saved.update_skip = L.s.update_skip;
		L.s = saved;
		L.own_shown = false;
		L.pending_renderer = L.s.video.renderer;
		L.nv_loaded = L.nv_dirty = false;
		enter_own(L);
	}
	std::snprintf(L.ignore_buf, sizeof(L.ignore_buf), "%s", L.s.controls.ignore_devices.c_str());
	L.dirty = false;
	L.status = "Changes discarded.";
}

// (the pause menu, before the pages are drawn and after) what the settings were before the first change; leaving with
// changes: the question first
void ask_keep(Launcher &L) { if (!L.dirty) { L.clean = L.s; L.clean_renderer = L.pending_renderer; } }
void ask_leaving(Launcher &L)
{
	if (!L.game_action || !L.dirty) return;
	if (!L.ask) { L.ask = true; L.ask_action = L.game_action; }
	L.game_action = 0;
}

bool con_entry(const char *label, bool opens);
// The question, over whatever menu is shown: as large lines in Big Picture and the pause menu, as buttons in the windows
void draw_ask(Launcher &L, float scale, HWND hwnd, bool console)
{
	if (!L.ask) return;
	if (!ImGui::IsPopupOpen("##ask")) { ImGui::OpenPopup("##ask"); L.ask_back = false; }
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(std::min(vp->Size.x * 0.9f, 460 * scale), 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * scale, 18 * scale));
	int choice = 0;   // 1 this game, 2 all games, 3 discard, 4 back
	if (ImGui::BeginPopupModal("##ask", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
	{
		const char *const game = game_title(L.in_game ? game_of_version(L.s.version) : L.ask_game);
		ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(con_accent()), "Settings changed");
		ImGui::PushTextWrapPos(0.0f);
		ImGui::Text("Keep the changes for %s alone, for all games, or not at all?", game);
		ImGui::PopTextWrapPos();
		ImGui::Dummy(ImVec2(1, 6 * scale));
		static const char *const names[] = {"SAVE FOR THIS GAME", "SAVE FOR ALL GAMES", "DISCARD", "BACK TO THE MENU"};
		for (int i = 0; i < 4; i++)
		{
			if (i == 0 && ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); ImGui::SetNavCursorVisible(true); }
			if (console ? con_entry(names[i], false) : ImGui::Button(names[i], ImVec2(-1, 34 * scale))) choice = i + 1;
		}
		if (L.ask_back) choice = 4;
		if (choice) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	if (!choice) return;
	L.ask = L.ask_back = false;
	if (console) menu_sound::play(choice == 4 ? menu_sound::Back : menu_sound::Start);
	if (choice == 4) { if (!L.big) L.focus_next = 1; return; }
	if (choice == 3) discard_changes(L); else save_pressed(L, choice == 1);
	L.dirty = false;
	if (L.in_game) L.game_action = L.ask_action;
	else choose_game(L, L.ask_game, hwnd);
}

// A private room's password, in a window of its own over whatever menu is shown (the user, 27 December 2026: "wenn der raum privat
// ist und man drauf klick kommt ein neues fenster mit enter password"). From rooms_list; a wrong one brings it back.
void draw_password(Launcher &L, float scale, bool console)
{
	if (g_code_room.empty()) return;
	static char typed[reach::kCodeMost + 1] = "";
	const bool begin = !ImGui::IsPopupOpen("##password");
	if (begin) { ImGui::OpenPopup("##password"); g_code_back = false; typed[0] = 0; }
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * (g_code_pad ? 0.25f : 0.5f)), ImGuiCond_Always, ImVec2(0.5f, 0.5f));   // (above the keys on the screen)
	ImGui::SetNextWindowSize(ImVec2(std::min(vp->Size.x * 0.9f, 460 * scale), 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * scale, 18 * scale));
	if (ImGui::BeginPopupModal("##password", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
	{
		reach::Room r;
		const bool there = reach::find(g_code_room, r);
		draw_lock(); ImGui::SameLine();
		ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(con_accent()), "Enter password");
		ImGui::PushTextWrapPos(0.0f);
		if (there) ImGui::Text("%s's room for %s is private.", r.name.c_str(), kRoomGameNames[room_game_index(r.game)]);
		else ImGui::TextUnformatted("The room is not open any more.");
		ImGui::PopTextWrapPos();
		ImGui::Dummy(ImVec2(1, 6 * scale));
		bool go = false, close = g_code_back;
		if (there)
		{
			ImGui::SetNextItemWidth(-1);
			if (begin && !g_code_pad) ImGui::SetKeyboardFocusHere();
			text_field("##room_password", typed, sizeof typed, "Password", &go, "JOIN", begin && g_code_pad);
			if (!g_room_error.empty()) { ImGui::PushTextWrapPos(0.0f); ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "%s", g_room_error.c_str()); ImGui::PopTextWrapPos(); }
			ImGui::Dummy(ImVec2(1, 6 * scale));
			go |= console ? con_entry("JOIN", false) : ImGui::Button("JOIN", ImVec2(-1, 34 * scale));
		}
		close |= console ? con_entry("CANCEL", false) : ImGui::Button("CANCEL", ImVec2(-1, 34 * scale));
		const std::string word = reach::plain_code(typed);
		if (go && word.empty()) { g_room_error = "A password has 4 to 12 letters or digits."; go = false; }
		if (go || close)
		{
			ImGui::CloseCurrentPopup();
			const std::string id = g_code_room;
			g_code_room.clear();
			g_room_error.clear();
			if (go) list_join(L, id + ":" + word, r.game);
		}
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
}

// The question about a new release, over whatever the launcher shows (the user, 26 December 2026: 'Beim Start kommt dann ein
// "New update available, update now?". Ja, nein, später. In dem Fenster was das Update bringt.'): yes downloads and
// installs it and starts the launcher anew, no does not ask about this release again, later asks at the next start.
void draw_update(Launcher &L, float scale, bool console)
{
	const update::Info i = update::info();
	using update::State;
	// (it comes when nothing else is going on: no other question or list open, no key being learnt, no room)
	if (L.update_wanted && i.state != State::Checking && i.state != State::Idle)
	{
		if (i.state != State::Available || i.version == L.s.update_skip) L.update_wanted = false;
		else if (!L.ask && L.cap == Launcher::Cap::None && !g_room.active() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		{
			L.update_wanted = false;
			L.update_ask = true;
		}
	}
	if (!L.update_ask) return;
	if (!ImGui::IsPopupOpen("##update")) { ImGui::OpenPopup("##update"); L.update_back = false; }
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(std::min(vp->Size.x * 0.94f, 620 * scale), 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * scale, 18 * scale));
	bool close = false, start = false;
	if (ImGui::BeginPopupModal("##update", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
	{
		const ImVec4 accent = ImGui::ColorConvertU32ToFloat4(con_accent());
		static State shown = State::Idle;   // (the cursor goes to the first line of what is shown newly)
		const bool fresh = ImGui::IsWindowAppearing() || shown != i.state;
		shown = i.state;
		auto entry = [&](const char *name, bool first) {
			if (first && fresh) { ImGui::SetKeyboardFocusHere(); ImGui::SetNavCursorVisible(true); }
			return console ? con_entry(name, false) : ImGui::Button(name, ImVec2(-1, 32 * scale));
		};
		auto bar = [&](const char *what) {
			char text[96];
			std::snprintf(text, sizeof text, "%d of %d MB", int(i.done >> 20), int(i.total >> 20));
			ImGui::Text("%s version %s ...", what, i.version.c_str());
			ImGui::Dummy(ImVec2(1, 4 * scale));
			ImGui::ProgressBar(i.total ? std::min(1.0f, float(double(i.done) / double(i.total))) : 0.0f, ImVec2(-1, 0), text);
			ImGui::Dummy(ImVec2(1, 6 * scale));
			if (entry("CANCEL", true) || L.update_back) update::cancel();
		};
		if (i.state == State::Available)
		{
			ImGui::TextColored(accent, "New update available, update now?");
			ImGui::PushTextWrapPos(0.0f);
			ImGui::Text("Version %s (you have %s), a download of %d MB. Your settings, saves, ROMs and textures stay as they are.", i.version.c_str(), update::own_version(), int((i.total + (1 << 19)) >> 20));
			ImGui::PopTextWrapPos();
			ImGui::Dummy(ImVec2(1, 4 * scale));
			// what it brings: scrolled with the mouse's wheel, or with left and right (up and down choose the answer)
			const float below = (console ? (g_head_font ? g_head_font->FontSize * 0.75f * 1.4f : ImGui::GetFontSize() * 1.4f) : 32 * scale) + ImGui::GetStyle().ItemSpacing.y;
			const float used = ImGui::GetCursorPosY() + 18 * scale + below * 3 + ImGui::GetTextLineHeightWithSpacing() + 16 * scale;
			ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, std::clamp(vp->Size.y * 0.92f - used, 60 * scale, 340 * scale)));   // (as high as the notes, up to that)
			ImGui::BeginChild("news", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoNav);
			for (size_t n = 0; n < i.news.size(); n++)
			{
				const update::Line &l = i.news[n];
				if (l.kind == update::Line::Heading) { if (n) ImGui::Spacing(); ImGui::PushTextWrapPos(0.0f); ImGui::TextColored(accent, "%s", l.text.c_str()); ImGui::PopTextWrapPos(); }
				else if (l.kind == update::Line::Bullet) { ImGui::Bullet(); ImGui::SameLine(); ImGui::TextWrapped("%s", l.text.c_str()); }
				else ImGui::TextWrapped("%s", l.text.c_str());
			}
			if (i.news.empty()) ImGui::TextDisabled("(no notes were written for this release)");
			const float turn = (ImGui::IsKeyDown(ImGuiKey_GamepadDpadRight) || ImGui::IsKeyDown(ImGuiKey_RightArrow) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyDown(ImGuiKey_LeftArrow) ? 1.0f : 0.0f);
			if (turn != 0.0f) ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + turn * 420 * scale * ImGui::GetIO().DeltaTime, 0.0f, ImGui::GetScrollMaxY()));
			const bool more = ImGui::GetScrollMaxY() > 0;
			ImGui::EndChild();
			if (more) ImGui::TextDisabled("Left / right or the mouse wheel: read on"); else ImGui::Dummy(ImVec2(1, 4 * scale));
			if (entry("YES, UPDATE NOW", true)) { update::install(); if (console) menu_sound::play(menu_sound::Start); }
			if (entry("NO, SKIP THIS VERSION", false)) { L.s.update_skip = i.version; L.mode_changed = true; close = true; }
			if (entry("LATER, ASK AT THE NEXT START", false) || L.update_back) close = true;
		}
		else if (i.state == State::Downloading) bar("Downloading");
		else if (i.state == State::Unpacking) bar("Installing");
		else if (i.state == State::Ready) { ImGui::Text("Version %s is installed. The launcher starts again ...", i.version.c_str()); start = true; }
		else
		{
			ImGui::TextColored(accent, "The update was not installed");
			ImGui::PushTextWrapPos(0.0f);
			ImGui::Text("%s%s. Nothing was changed.", i.error.empty() ? "" : std::string(1, char(std::toupper((unsigned char)i.error[0]))).c_str(), i.error.empty() ? "It did not work" : i.error.c_str() + 1);
			ImGui::PopTextWrapPos();
			ImGui::Dummy(ImVec2(1, 6 * scale));
			if (entry("TRY AGAIN", true)) update::install();
			if (entry("OPEN THE DOWNLOAD PAGE", false)) { ShellExecuteA(nullptr, "open", i.page.c_str(), nullptr, nullptr, SW_SHOWNORMAL); close = true; }
			if (entry("CLOSE", false) || L.update_back) close = true;
		}
		L.update_back = false;
		if (close) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	if (close)
	{
		L.update_ask = false;
		if (console) menu_sound::play(menu_sound::Back);
		if (!L.big) L.focus_next = 1;
	}
	if (start) { L.quit = true; L.update_restart = true; }
}

// the navigation column and the page beside it: the launcher's window and the game's pause menu
void draw_ui(Launcher &L, float scale, GLuint logo, int logo_w, int logo_h, HWND hwnd)
{
	if (!L.in_game) room_tick(L, hwnd);
	if (L.want_play) { L.want_play = false; choose_game(L, L.settings_game(), hwnd); }
	// The launcher's logo stands above the list of pages, on the backdrop itself (a picture with transparency: no panel
	// behind it). In the game's menu the game's logo is inside the list's panel - and in the launcher the chosen game's,
	// so that it is plain whose settings the pages show (a game's starter opens the launcher with its game: no logo above then).
	// (not above Big Picture's pages either: their list needs the height, and Big Picture has it in its corner)
	// (a low window - a small screen, or one scaled up in Windows - needs the height for the list of pages: the launcher's
	// logo goes first, then the game's, then the list's lines move together, and at last the list scrolls; issue 18)
	const float room = ImGui::GetContentRegionAvail().y / scale;
	const bool logo_above = logo && !L.in_game && g_app_kind == 0 && !L.big_return && room >= 720;
	const bool game_logo = L.in_game || room >= 540;
	ImGui::BeginGroup();
	if (logo_above)
	{
		const float lw = 250 * scale, lh = lw * float(logo_h) / float(logo_w);
		ImGui::Image(ImTextureID(intptr_t(logo)), ImVec2(lw, lh));
	}
	ImGui::BeginChild("nav", ImVec2(250 * scale, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
	if (L.focus_req == 1 || L.focus_req == 3) { ImGui::SetWindowFocus(); ImGui::SetNavCursorVisible(true); }
	L.nav_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
	if (!L.in_game && game_logo)
	{
		// the chosen game's logo, in a box of one height for all of them; a click goes to the Games page
		const Launcher::Logo &lg = logo_of(L, L.settings_game());
		const float bw = ImGui::GetContentRegionAvail().x, bh = 78 * scale;
		const ImVec2 p = ImGui::GetCursorScreenPos();
		if (lg.tex)
		{
			const float s = std::min(bw * 0.9f / float(lg.w), bh / float(lg.h)), w = float(lg.w) * s, h = float(lg.h) * s;
			ImGui::GetWindowDrawList()->AddImage(ImTextureID(intptr_t(lg.tex)), ImVec2(p.x + (bw - w) * 0.5f, p.y + (bh - h) * 0.5f), ImVec2(p.x + (bw + w) * 0.5f, p.y + (bh + h) * 0.5f));
		}
		else ImGui::TextDisabled("%s", game_title(L.settings_game()));
		ImGui::SetCursorScreenPos(p);
		ImGui::Dummy(ImVec2(bw, bh));
		if (ImGui::IsItemClicked()) L.page = P_HOME;
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("%s - another game: the Games page", game_title(L.settings_game()));
		ImGui::Separator();
	}
	else if (!L.in_game) {}
	else if (logo)
	{
		const float lw = ImGui::GetContentRegionAvail().x * 0.86f, lh = lw * float(logo_h) / float(logo_w);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - lw) * 0.5f);
		ImGui::Image(ImTextureID(intptr_t(logo)), ImVec2(lw, lh));
	}
	else ImGui::TextDisabled("%s", game_of_version(L.s.version) == kGameFury ? "CART FURY" : game_of_version(L.s.version) == kGame2049 ? "SAN FRANCISCO RUSH 2049" : game_of_version(L.s.version) == kGameRock ? "SAN FRANCISCO RUSH THE ROCK" : game_of_version(L.s.version) == kGameRush ? "SAN FRANCISCO RUSH" : game_of_version(L.s.version) == kGameCalspeed ? "CALIFORNIA SPEED" : game_of_version(L.s.version) == kGameExotica ? "CRUIS'N EXOTICA" : game_of_version(L.s.version) == kGameOffroad ? "OFF ROAD CHALLENGE" : L.s.version.rfind("world-", 0) == 0 ? "CRUIS'N WORLD" : "CRUIS'N USA");
	if (L.in_game) ImGui::Separator();
	// the buttons at the bottom: PLAY (the chosen game) / SAVE / QUIT, in the game CONTINUE / SAVE / RETURN TO ATTRACT / EXIT GAME
	// (until 25 December 2026 a Play button per game stood here: eight of them covered the end of the list of pages)
	const float bh = (L.in_game ? 36 : 32) * scale, gap = ImGui::GetStyle().ItemSpacing.y, play_h = 46 * scale;
	const float nb = L.in_game ? 5.0f : 3.0f + (play_h + gap) / (bh + gap);
	auto listed = [&](int i) {
		if (L.in_game) return i != P_HOME && i != P_GAME && i != P_LAN;
		return !(L.big_return && (i == P_HOME || i == P_ABOUT));   // (from Big Picture: the chosen game's settings alone)
	};
	// (what is left for the list above them and their line of text)
	int lines = 0;
	for (int i = 0; i < P_COUNT; i++) lines += listed(i);
	const float list_h = ImGui::GetWindowHeight() - ImGui::GetCursorPosY() - nb * (bh + gap) - 2 * ImGui::GetTextLineHeightWithSpacing() - ImGui::GetStyle().WindowPadding.y;
	const float line_min = ImGui::GetTextLineHeight(), line_h = std::clamp(list_h / float(lines) - gap, line_min, (L.in_game ? 30 : 27) * scale);
	const bool list_scrolls = float(lines) * (line_min + gap) > list_h;
	if (list_scrolls) ImGui::BeginChild("pages", ImVec2(0, std::max(list_h - gap, 2 * (line_min + gap))), ImGuiChildFlags_NavFlattened);
	for (int i = 0; i < P_COUNT; i++)
	{
		if (!listed(i)) continue;
		if (L.focus_req == 1 && L.page == i) ImGui::SetKeyboardFocusHere();
		if (ImGui::Selectable((page_line(i) + "###page" + std::to_string(i)).c_str(), L.page == i, 0, ImVec2(0, line_h))) { L.page = Page(i); if (!ImGui::IsMouseReleased(0)) L.focus_req = 2; }
		// moving through the list with the keys or the pad shows each page as it is passed; accept goes into it
		if (L.focus_req == 0 && ImGui::IsItemFocused() && !ImGui::IsMouseDown(0) && L.page != i) L.page = Page(i);
	}
	if (list_scrolls) ImGui::EndChild();
	const float extra = 0.0f;
	ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - nb * (bh + gap) - extra - 2 * ImGui::GetTextLineHeightWithSpacing() - ImGui::GetStyle().WindowPadding.y));
	if (L.dirty) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "unsaved changes");
	else if (!L.status.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextDisabled("%s", L.status.c_str()); ImGui::PopTextWrapPos(); }
	else ImGui::TextUnformatted("");
	ImGui::SetCursorPosY(ImGui::GetWindowHeight() - nb * (bh + gap) - extra - ImGui::GetStyle().WindowPadding.y);
	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.45f, 0.26f, 1));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.58f, 0.33f, 1));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.24f, 0.70f, 0.40f, 1));
	if (L.in_game)
	{
		if (ImGui::Button("CONTINUE", ImVec2(-1, bh))) L.game_action = 1;
	}
	else
	{
		if (L.focus_req == 3) ImGui::SetKeyboardFocusHere();
		if (ImGui::Button("PLAY", ImVec2(-1, play_h))) choose_game(L, L.settings_game(), hwnd);
	}
	ImGui::PopStyleColor(3);
	// two ways to save (until 25 December 2026 one SAVE with a tick "Save for this game" above it, in the pause menu only)
	const char *const shown_game = game_title(L.in_game ? game_of_version(L.s.version) : L.settings_game());
	if (ImGui::Button("SAVE", ImVec2(-1, bh))) save_pressed(L, false);
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_NoNavOverride))
		ImGui::SetTooltip("For all games. Where %s has settings of its own, only what you changed here goes over to\nthe others. A game with settings of its own keeps them.", shown_game);
	if (ImGui::Button("SAVE FOR THIS GAME", ImVec2(-1, bh))) save_pressed(L, true);
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_NoNavOverride))
		ImGui::SetTooltip("Picture, sound, controls, force feedback and outputs for %s alone.\nThe other games keep theirs.", shown_game);
	if (L.in_game)
	{
		if (ImGui::Button("RETURN TO ATTRACT", ImVec2(-1, bh))) L.game_action = 2;
		if (ImGui::Button("EXIT GAME", ImVec2(-1, bh))) { L.game_action = 3; L.room_go.clear(); }
	}
	else
	{
		// (side by side; the menu opened from Big Picture as a game's settings: back to it, or on to the whole menu)
		const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
		if (L.big_return)
		{
			if (ImGui::Button("BACK", ImVec2(half, bh))) L.big = true;
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_NoNavOverride)) ImGui::SetTooltip("Back to Big Picture.");
			ImGui::SameLine();
			if (ImGui::Button("FULL MENU", ImVec2(half, bh))) { L.big_return = false; L.s.big_picture = false; L.mode_changed = true; L.page = P_HOME; }
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_NoNavOverride)) ImGui::SetTooltip("The launcher's whole menu, with the Games page. The launcher opens with it from now on.");
		}
		else
		{
			if (ImGui::Button("BIG PICTURE", ImVec2(half, bh))) { L.big = true; L.s.big_picture = true; L.mode_changed = true; }
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_NoNavOverride)) ImGui::SetTooltip("The games as a row to choose from, over the whole screen: made for a pad.\nThe launcher opens with it from now on, and a game started there comes back to it.");
			ImGui::SameLine();
			if (ImGui::Button("QUIT", ImVec2(half, bh))) L.quit = true;
		}
	}
	ImGui::EndChild();
	ImGui::EndGroup();
	ImGui::SameLine();
	ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
	if (L.focus_req == 2) { ImGui::SetWindowFocus(); ImGui::SetNavCursorVisible(true); }
	L.page_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
	page_body(L);
	ImGui::EndChild();
	L.focus_req = L.focus_next;
	L.focus_next = 0;
	L.busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::IsAnyItemActive();
}

// Big Picture: the games as a row of logos that slides left and right over the launcher's picture, with a bar at the
// bottom that says what to press, on a pad and on the keyboard - the launcher for a couch or a handheld (the user,
// 25 December 2026). Everything is laid out from the window's height, so it holds on any screen. Start (or Tab) opens
// the chosen game's settings: the menu without its Games page, from which "back" returns here.
// Big Picture's backdrop: the launcher's picture, covering the window (cropped, never stretched), darker where the row
// and the bar stand - or, behind the chosen game's settings (`pages`), darker all over.
void big_backdrop(ImDrawList *dl, GLuint backdrop, int bg_w, int bg_h, bool pages)
{
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImVec2 o = vp->Pos;
	const float W = vp->Size.x, H = vp->Size.y, u = H / 760.0f;
	dl->AddRectFilled(o, ImVec2(o.x + W, o.y + H), IM_COL32(6, 8, 12, 255));
	if (backdrop)
	{
		const float wa = W / H, pa = float(bg_w) / float(bg_h);
		ImVec2 uv0(0, 0), uv1(1, 1);
		if (wa > pa) { const float k = pa / wa; uv0.y = (1 - k) * 0.5f; uv1.y = 1 - uv0.y; }
		else { const float k = wa / pa; uv0.x = (1 - k) * 0.5f; uv1.x = 1 - uv0.x; }
		dl->AddImage(ImTextureID(intptr_t(backdrop)), o, ImVec2(o.x + W, o.y + H), uv0, uv1);
	}
	if (pages) { dl->AddRectFilled(o, ImVec2(o.x + W, o.y + H), IM_COL32(6, 8, 12, 150)); return; }
	dl->AddRectFilledMultiColor(ImVec2(o.x, o.y + H * 0.22f), ImVec2(o.x + W, o.y + H * 0.44f), IM_COL32(6, 8, 12, 0), IM_COL32(6, 8, 12, 0), IM_COL32(6, 8, 12, 200), IM_COL32(6, 8, 12, 200));
	dl->AddRectFilledMultiColor(ImVec2(o.x, o.y + H * 0.44f), ImVec2(o.x + W, o.y + H), IM_COL32(6, 8, 12, 200), IM_COL32(6, 8, 12, 200), IM_COL32(6, 8, 12, 240), IM_COL32(6, 8, 12, 240));
	dl->AddRectFilledMultiColor(o, ImVec2(o.x + W, o.y + 120 * u), IM_COL32(6, 8, 12, 190), IM_COL32(6, 8, 12, 190), IM_COL32(6, 8, 12, 0), IM_COL32(6, 8, 12, 0));
}

// Big Picture's bar along the lower edge: what to press, a pad's button and the keyboard's key each, and each a button
// for the mouse (`does`). pad: 'A' / 'B' / 'Y' the face buttons, 'S' Start and 'L' the shoulder buttons (a pill with the name), '<' the d-pad's left and
// right, '^' its up and down, '+' all four. Narrower than its hints the window makes them smaller.
struct BigHint { char pad; const char *key, *key2, *label; bool *does; };
const float kBigBar = 58.0f;   // (its height, of the window's height / 760)
void big_bar(ImDrawList *dl, const BigHint *hints, int count, bool clicked)
{
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImVec2 o = vp->Pos, mouse = ImGui::GetIO().MousePos;
	const float W = vp->Size.x, H = vp->Size.y, u0 = H / 760.0f;
	ImFont *font = g_big_font ? g_big_font : ImGui::GetFont();
	auto text_w = [&](const char *t, float size) { return font->CalcTextSizeA(size, FLT_MAX, 0, t).x; };
	auto text = [&](float x, float y, float size, ImU32 colour, const char *t) { dl->AddText(font, size, ImVec2(x, y), colour, t); };
	const float bar = kBigBar * u0, y0 = o.y + H - bar;
	dl->AddRectFilled(ImVec2(o.x, y0), ImVec2(o.x + W, o.y + H), IM_COL32(6, 8, 12, 215));
	float u = u0;
	for (int fit = 0; fit < 2; fit++)
	{
		const float r = 14 * u, pad = 8 * u, between = 38 * u, fs = 17 * u, ks = 15 * u;
		auto cap_w = [&](const char *t) { return t ? text_w(t, ks) + 2 * pad + 6 * u : 0.0f; };
		auto pill = [](const BigHint &h) { return h.pad == 'S' ? "START" : h.pad == 'L' ? "LB  RB" : nullptr; };
		auto glyph_w = [&](const BigHint &h) { return pill(h) ? text_w(pill(h), 13 * u) + 2 * pad : 2 * r; };
		auto width = [&](const BigHint &h) { return glyph_w(h) + 8 * u + cap_w(h.key) + cap_w(h.key2) + text_w(h.label, fs) + 4 * u; };
		float total = -between;
		for (int i = 0; i < count; i++) total += width(hints[i]) + between;
		if (fit == 0 && total > W - 32 * u0) { u *= (W - 32 * u0) / total; continue; }
		float x = o.x + (W - total) * 0.5f;
		const float cyb = y0 + bar * 0.5f;
		for (int i = 0; i < count; i++)
		{
			const BigHint &h = hints[i];
			const float w = width(h), gw = glyph_w(h);
			const bool over = mouse.x >= x - 8 * u && mouse.x < x + w + 8 * u && mouse.y >= y0 && h.does;
			if (over) dl->AddRectFilled(ImVec2(x - 8 * u, y0 + 6 * u0), ImVec2(x + w + 8 * u, o.y + H - 6 * u0), IM_COL32(70, 100, 150, 120), 6 * u);
			if (over && clicked) *h.does = true;
			// the pad's button: A green, B red, the d-pad as a disc with its arrows, Start as a pill
			const ImVec2 c(x + gw * 0.5f, cyb);
			const ImU32 disc = h.pad == 'A' ? IM_COL32(60, 160, 80, 255) : h.pad == 'B' ? IM_COL32(190, 60, 60, 255) : h.pad == 'Y' ? IM_COL32(200, 150, 30, 255) : IM_COL32(70, 78, 96, 255);
			if (pill(h))
			{
				dl->AddRectFilled(ImVec2(x, cyb - r * 0.8f), ImVec2(x + gw, cyb + r * 0.8f), disc, r * 0.8f);
				text(x + pad, cyb - 6.5f * u, 13 * u, IM_COL32_WHITE, pill(h));
			}
			else dl->AddCircleFilled(c, r, disc, 24);
			if (h.pad == 'A' || h.pad == 'B' || h.pad == 'Y') { const char t[2] = {h.pad, 0}; text(c.x - text_w(t, fs) * 0.5f, c.y - fs * 0.5f, fs, IM_COL32_WHITE, t); }
			if (h.pad == '<' || h.pad == '+')
			{
				dl->AddTriangleFilled(ImVec2(c.x - r * 0.72f, c.y), ImVec2(c.x - r * 0.18f, c.y - r * 0.42f), ImVec2(c.x - r * 0.18f, c.y + r * 0.42f), IM_COL32_WHITE);
				dl->AddTriangleFilled(ImVec2(c.x + r * 0.72f, c.y), ImVec2(c.x + r * 0.18f, c.y + r * 0.42f), ImVec2(c.x + r * 0.18f, c.y - r * 0.42f), IM_COL32_WHITE);
			}
			if (h.pad == '^' || h.pad == '+')
			{
				dl->AddTriangleFilled(ImVec2(c.x, c.y - r * 0.72f), ImVec2(c.x + r * 0.42f, c.y - r * 0.18f), ImVec2(c.x - r * 0.42f, c.y - r * 0.18f), IM_COL32_WHITE);
				dl->AddTriangleFilled(ImVec2(c.x, c.y + r * 0.72f), ImVec2(c.x - r * 0.42f, c.y + r * 0.18f), ImVec2(c.x + r * 0.42f, c.y + r * 0.18f), IM_COL32_WHITE);
			}
			float kx = x + gw + 8 * u;
			for (const char *k : {h.key, h.key2})
			{
				if (!k) continue;
				const float kw = text_w(k, ks) + 2 * pad;
				dl->AddRectFilled(ImVec2(kx, cyb - ks * 0.5f - 5 * u), ImVec2(kx + kw, cyb + ks * 0.5f + 5 * u), IM_COL32(38, 44, 58, 255), 4 * u);
				dl->AddRect(ImVec2(kx, cyb - ks * 0.5f - 5 * u), ImVec2(kx + kw, cyb + ks * 0.5f + 5 * u), IM_COL32(120, 135, 165, 200), 4 * u);
				text(kx + pad, cyb - ks * 0.5f, ks, IM_COL32(225, 230, 240, 255), k);
				kx += kw + 6 * u;
			}
			text(kx + 4 * u, cyb - fs * 0.5f, fs, IM_COL32_WHITE, h.label);
			x += w + between;
		}
		break;
	}
}

// The sounds of Big Picture's menu, for what happened since the last picture: the cursor on another line, something
// accepted. (A changed value sounds from edited(), "back" from feed_nav.) quiet: the cursor was put somewhere by the
// menu itself - opened, into a page, out of it - which is no move of the player's.
void console_sounds(Launcher &L)
{
	const ImGuiContext &g = *GImGui;
	if (L.con_quiet > 0) L.con_quiet--;
	else if (g.NavId != L.con_nav && L.con_nav && g.NavId && g.NavCursorVisible) menu_sound::play(menu_sound::Move);
	L.con_nav = g.NavId;
	if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
	    (ImGui::IsMouseClicked(0) && g.HoveredIdPreviousFrame))
		menu_sound::play(menu_sound::Select);
}

// one of the panel's own lines - a page, something the menu does - in the titles' letters; true: accepted
bool con_entry(const char *label, bool opens)
{
	ImFont *const f = g_head_font ? g_head_font : ImGui::GetFont();
	// (the titles' letters at three quarters of the title's size)
	const float fs = g_head_font ? g_head_font->FontSize * 0.75f : f->FontSize, w = ImGui::GetContentRegionAvail().x, h = fs * 1.4f, pad = fs * 0.5f;
	const ImVec2 a = ImGui::GetCursorScreenPos();
	ImGui::PushID(label);
	for (ImGuiCol c : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor}) ImGui::PushStyleColor(c, ImVec4(0, 0, 0, 0));
	const bool pressed = ImGui::Selectable("##entry", false, 0, ImVec2(w, h));
	ImGui::PopStyleColor(4);
	ImGui::PopID();
	const bool lit = (ImGui::IsItemFocused() && GImGui->NavCursorVisible) || ImGui::IsItemHovered();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 b(a.x + w, a.y + h);
	if (lit) con_light(dl, a, b, std::max(3.0f, fs * 0.16f));
	dl->AddText(f, fs, ImVec2(a.x + pad + (lit ? fs * 0.25f : 0.0f), a.y + (h - fs) * 0.5f), lit ? con_col(255, 255, 255) : con_col(196, 204, 220), label);
	if (opens)
	{
		const float cy = (a.y + b.y) * 0.5f, ah = fs * 0.24f, x = b.x - pad;
		dl->AddTriangleFilled(ImVec2(x - ah * 1.2f, cy - ah), ImVec2(x - ah * 1.2f, cy + ah), ImVec2(x, cy), lit ? con_accent() : con_col(110, 118, 136));
	}
	return pressed;
}

// Big Picture's menu - the chosen game's settings from the row of games, and the games' pause menu (unless
// that is to be a window, the settings' pause_window): a panel that slides in from the right edge. First its list, in the titles' letters: the pages and what
// the menu does. Accept goes into a page - the panel grows to the left and shows that page's settings, a line each
// (`ui`) - and back returns to the list. The game's logo and the explanation of the line under the cursor stand on
// the left; the bar along the lower edge says what to press. Drawn into the window that covers the screen.
void draw_console(Launcher &L, float scale, HWND hwnd, GLuint logo, int logo_w, int logo_h)
{
	// (the movements' time: a picture's, but at most a thirtieth of a second. The first picture after the menu opens counts
	// the whole time since the last one, the race before the pause: the panel stood there at once)
	const float dt = std::min(ImGui::GetIO().DeltaTime, 1.0f / 30.0f);
	if (!L.in_game) room_tick(L, hwnd);
	if (L.want_play) { L.want_play = false; choose_game(L, L.settings_game(), hwnd); }
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImVec2 o = vp->Pos;
	const float W = vp->Size.x, H = vp->Size.y, bar = kBigBar * H / 760.0f;
	ImDrawList *under = ImGui::GetWindowDrawList();   // (the window behind the panel)
	console_sounds(L);
	g_console_help.clear();

	// the list or a page; the panel's width follows, and it comes in from the right when the menu opens
	if (L.focus_req == 1) { if (L.con_page) L.con_quiet = 3; L.con_page = false; }
	else if (L.focus_req == 2) { L.con_page = true; L.con_first = false; L.con_t = 0; L.con_quiet = 3; }
	const bool page = L.con_page;
	const float w_list = std::min(W, std::max(W * 0.36f, 400 * scale)), w_page = std::min(W, std::max(W * 0.64f, 640 * scale));
	const float want = page ? w_page : w_list;
	if (L.con_w <= 0) { L.con_w = w_list; L.con_quiet = 3; }
	L.con_w += (want - L.con_w) * std::min(1.0f, dt * 16.0f);
	if (std::fabs(want - L.con_w) < 1.0f) L.con_w = want;
	L.con_in = std::min(1.0f, L.con_in + dt / 0.32f);
	L.con_t = std::min(1.0f, L.con_t + dt / 0.16f);
	const float in = 1.0f - std::pow(1.0f - L.con_in, 3.0f), pw = L.con_w, px = o.x + W - pw * in, ph = H - bar;
	under->AddRectFilledMultiColor(ImVec2(px - 60 * scale, o.y), ImVec2(px, o.y + ph), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 150), IM_COL32(0, 0, 0, 150), IM_COL32(0, 0, 0, 0));

	const std::pair<ImGuiCol, ImVec4> colours[] = {
		{ImGuiCol_WindowBg, ImVec4(0.035f, 0.05f, 0.09f, 0.94f)}, {ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0)}, {ImGuiCol_PopupBg, ImVec4(0.05f, 0.07f, 0.11f, 0.98f)},
		{ImGuiCol_Text, ImVec4(0.95f, 0.96f, 0.98f, 1)}, {ImGuiCol_Border, ImVec4(1.0f, 0.72f, 0.14f, 0.55f)}, {ImGuiCol_Separator, ImVec4(1.0f, 0.72f, 0.14f, 0.35f)},
		{ImGuiCol_Button, ImVec4(0.15f, 0.18f, 0.26f, 1)}, {ImGuiCol_ButtonHovered, ImVec4(0.56f, 0.40f, 0.09f, 1)}, {ImGuiCol_ButtonActive, ImVec4(0.85f, 0.61f, 0.12f, 1)},
		{ImGuiCol_Header, ImVec4(0.46f, 0.33f, 0.08f, 0.90f)}, {ImGuiCol_HeaderHovered, ImVec4(0.60f, 0.43f, 0.10f, 0.95f)}, {ImGuiCol_HeaderActive, ImVec4(0.80f, 0.58f, 0.12f, 1)},
		{ImGuiCol_FrameBg, ImVec4(0.10f, 0.12f, 0.18f, 1)}, {ImGuiCol_FrameBgHovered, ImVec4(0.16f, 0.19f, 0.27f, 1)}, {ImGuiCol_FrameBgActive, ImVec4(0.22f, 0.26f, 0.36f, 1)},
		{ImGuiCol_NavCursor, ImVec4(1.0f, 0.72f, 0.14f, 1)}, {ImGuiCol_CheckMark, ImVec4(1.0f, 0.72f, 0.14f, 1)},
		{ImGuiCol_SliderGrab, ImVec4(1.0f, 0.72f, 0.14f, 1)}, {ImGuiCol_SliderGrabActive, ImVec4(1.0f, 0.82f, 0.36f, 1)},
		{ImGuiCol_Tab, ImVec4(0.12f, 0.14f, 0.21f, 1)}, {ImGuiCol_TabHovered, ImVec4(0.60f, 0.43f, 0.10f, 1)}, {ImGuiCol_TabSelected, ImVec4(0.46f, 0.33f, 0.08f, 1)},
		{ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0)}, {ImGuiCol_TableRowBg, ImVec4(0.08f, 0.10f, 0.15f, 0.6f)}, {ImGuiCol_TableRowBgAlt, ImVec4(0.12f, 0.14f, 0.20f, 0.6f)}};
	for (const auto &c : colours) ImGui::PushStyleColor(c.first, c.second);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * scale, 18 * scale));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10 * scale, 7 * scale));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * scale, 5 * scale));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f * scale);
	ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 2.0f * scale);
	ImGui::SetNextWindowPos(ImVec2(px, o.y));
	ImGui::SetNextWindowSize(ImVec2(pw, ph));
	ImGui::Begin("##console", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->AddRectFilled(ImVec2(px, o.y), ImVec2(px + std::max(2.0f, 3 * scale), o.y + ph), con_accent());

	// the title: the page (with the way back, for the mouse) or what the menu is; the game under it
	const int game = L.in_game ? game_of_version(L.s.version) : L.settings_game();
	bool back = false;
	{
		char title[48];
		std::snprintf(title, sizeof(title), "%s", page ? kPageNames[L.page] : L.in_game ? "Paused" : "Settings");
		for (char *c = title; *c; c++) *c = char(std::toupper(static_cast<unsigned char>(*c)));
		ImFont *const f = g_head_font ? g_head_font : ImGui::GetFont();
		const float fs = f->FontSize;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float arrow = page ? fs * 0.7f : 0.0f;
		if (page)
		{
			ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
			if (ImGui::InvisibleButton("##back", ImVec2(arrow + f->CalcTextSizeA(fs, FLT_MAX, 0.0f, title).x, fs * 1.15f))) back = true;
			const bool lit = ImGui::IsItemHovered();
			ImGui::PopItemFlag();
			const float cy = at.y + fs * 0.6f, ah = fs * 0.26f;
			dl->AddTriangleFilled(ImVec2(at.x + ah * 1.3f, cy - ah), ImVec2(at.x + ah * 1.3f, cy + ah), ImVec2(at.x, cy), con_accent(lit ? 1.0f : 0.8f));
		}
		else ImGui::Dummy(ImVec2(1, fs * 1.15f));
		dl->AddText(f, fs, ImVec2(at.x + arrow, at.y), con_col(255, 255, 255), title);
		ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(con_accent()), "%s", game_title(game));
		const ImVec2 line = ImGui::GetCursorScreenPos();
		dl->AddRectFilled(ImVec2(line.x, line.y + 2 * scale), ImVec2(line.x + ImGui::GetContentRegionAvail().x, line.y + 2 * scale + std::max(1.0f, scale)), con_accent(0.45f));
		ImGui::Dummy(ImVec2(1, 8 * scale));
	}

	// what stands under the list or the page: unsaved changes, or what was done last
	const float foot = ImGui::GetTextLineHeightWithSpacing() * 1.2f;
	g_console = true;
	if (!page)
	{
		// (longer than a small screen is high, it moves with the cursor: no scroll bar beside it)
		ImGui::BeginChild("##con_list", ImVec2(0, -foot), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
		const bool put = L.focus_req == 1;
		if (put) { ImGui::SetWindowFocus(); ImGui::SetNavCursorVisible(true); }
		if (L.in_game)
		{
			if (put && L.con_first) ImGui::SetKeyboardFocusHere();
			if (con_entry("CONTINUE", false)) L.game_action = 1;
		}
		for (int k = 0; k < P_COUNT; k++)
		{
			// (in the game Multiplayer comes first, right under CONTINUE)
			const int i = !L.in_game || k > P_ONLINE ? k : k == 0 ? int(P_ONLINE) : k - 1;
			if (i == P_HOME || i == P_ABOUT) continue;
			if (L.in_game && (i == P_GAME || i == P_LAN)) continue;
			char name[32];
			std::snprintf(name, sizeof(name), "%s", page_line(i).c_str());
			for (char *c = name; *c; c++) *c = char(std::toupper(static_cast<unsigned char>(*c)));
			if (put && L.page == i && !(L.in_game && L.con_first)) ImGui::SetKeyboardFocusHere();
			if (con_entry(name, true)) { L.page = Page(i); L.focus_next = 2; }
		}
		ImGui::Dummy(ImVec2(1, 6 * scale));
		if (con_entry("SAVE", false)) save_pressed(L, false);
		if (con_entry("SAVE FOR THIS GAME", false)) save_pressed(L, true);
		if (L.in_game)
		{
			if (con_entry("RETURN TO ATTRACT", false)) L.game_action = 2;
			if (con_entry("EXIT GAME", false)) { L.game_action = 3; L.room_go.clear(); }
		}
		else
		{
			// (the Windows launcher's menu, with its Games page: the launcher opens with it from now on)
			if (con_entry("DESKTOP MENU", false)) { L.big_return = false; L.s.big_picture = false; L.mode_changed = true; L.page = P_HOME; }
			ImGui::Dummy(ImVec2(1, 6 * scale));
			if (ui::Checkbox("Menu sounds", &L.s.menu_sounds)) { L.mode_changed = true; menu_sound::set_on(L.s.menu_sounds && IsWindowVisible(hwnd)); menu_sound::play(menu_sound::Value); }
		}
		ImGui::EndChild();
	}
	else
	{
		// (a page comes in from the right, as the panel did)
		const float t = 1.0f - std::pow(1.0f - L.con_t, 3.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (0.2f + 0.8f * t));
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (1.0f - t) * 48 * scale);
		ImGui::BeginChild("##con_page", ImVec2(0, -foot), ImGuiChildFlags_NavFlattened);
		// (the cursor on the page's first line)
		if (L.focus_req == 2) { ImGui::SetWindowFocus(); ImGui::SetNavCursorVisible(true); ImGui::SetKeyboardFocusHere(); }
		page_body(L);
		ImGui::EndChild();
		ImGui::PopStyleVar();
	}
	g_console = false;
	L.nav_focused = !page;
	L.page_focused = page;
	if (L.dirty) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(con_accent()), "unsaved changes");
	else if (!L.status.empty()) ImGui::TextDisabled("%s", L.status.c_str());
	ImGui::End();
	ImGui::PopStyleVar(6);
	ImGui::PopStyleColor(int(std::size(colours)));

	// beside the panel: the game's logo, and under it what the line under the cursor is for
	const float left = px - o.x;
	if (left > W * 0.22f)
	{
		const Launcher::Logo own = L.in_game ? Launcher::Logo{logo, logo_w, logo_h, true} : logo_of(L, game);
		if (own.tex && own.w > 0 && own.h > 0)
		{
			const float s = std::min(left * 0.74f / float(own.w), H * 0.30f / float(own.h)), w = float(own.w) * s, h = float(own.h) * s;
			const ImVec2 c(o.x + left * 0.5f, o.y + H * 0.25f);
			under->AddImage(ImTextureID(intptr_t(own.tex)), ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y + h * 0.5f), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * in)));
		}
		if (!g_console_help.empty())
		{
			// (a long one in smaller letters, so that it stays under the logo)
			const float m = 22 * scale, bw = left - 2 * m - 20 * scale, pad = 16 * scale, room = ph * 0.54f - 2 * pad;
			ImFont *const f = ImGui::GetFont();
			float fs = ImGui::GetFontSize();
			ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, bw - 2 * pad, g_console_help.c_str());
			for (int i = 0; i < 2 && ts.y > room; i++) { fs *= 0.86f; ts = f->CalcTextSizeA(fs, FLT_MAX, bw - 2 * pad, g_console_help.c_str()); }
			const float bh = std::min(ts.y, room) + 2 * pad;
			const ImVec2 a(o.x + m, o.y + ph - m - bh), b(a.x + bw, a.y + bh);
			under->AddRectFilled(a, b, IM_COL32(8, 11, 18, 225), 3 * scale);
			under->AddRectFilled(a, ImVec2(a.x + std::max(2.0f, 3 * scale), b.y), con_accent());
			under->PushClipRect(a, ImVec2(b.x, b.y - pad * 0.5f), true);
			under->AddText(f, fs, ImVec2(a.x + pad, a.y + pad), IM_COL32(226, 230, 238, 255), g_console_help.c_str(), nullptr, bw - 2 * pad);
			under->PopClipRect();
		}
	}

	// the bar: what to press
	{
		const BigHint in_list[] = {{'^', "Up", "Down", "Move", nullptr}, {'A', "Enter", nullptr, "Select", nullptr}, {'B', "Esc", nullptr, L.in_game ? "Continue" : "Back", &back}};
		const BigHint in_page[] = {{'^', "Up", "Down", "Move", nullptr}, {'<', "Left", "Right", "Change", nullptr}, {'A', "Enter", nullptr, "Select", nullptr}, {'B', "Esc", nullptr, "Back", &back}};
		// (a page with tabs: the shoulder buttons go through them)
		const BigHint tabbed[] = {in_page[0], in_page[1], {'L', "Q", "E", "Tab", nullptr}, in_page[2], in_page[3]};
		if (page && L.page == P_CONTROLS) big_bar(under, tabbed, 5, ImGui::IsMouseClicked(0));
		else if (page) big_bar(under, in_page, 4, ImGui::IsMouseClicked(0));
		else big_bar(under, in_list, 3, ImGui::IsMouseClicked(0));
	}
	if (back)
	{
		menu_sound::play(menu_sound::Back);
		if (page) L.focus_next = 1;
		else if (L.in_game) L.game_action = 1;
		else L.big = true;
	}
	L.focus_req = L.focus_next;
	L.focus_next = 0;
	L.busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::IsAnyItemActive();
}

void draw_big(Launcher &L, HWND hwnd, GLuint logo, int logo_w, int logo_h, GLuint backdrop, int bg_w, int bg_h)
{
	room_tick(L, hwnd);
	if (L.want_play) { L.want_play = false; choose_game(L, L.settings_game(), hwnd); }
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImVec2 o = vp->Pos;
	const float W = vp->Size.x, H = vp->Size.y, u = H / 760.0f, dt = ImGui::GetIO().DeltaTime;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	auto place = [](int i) { return ((i % kGameCount) + kGameCount) % kGameCount; };
	const bool ready = !L.ask && !L.update_ask && ImGui::GetTime() - L.big_since > 0.3;   // (a key still held from before does nothing)

	// what was pressed: left / right (the wheel of the mouse too), up / down (the game's versions), accept, Start, back
	int step = 0, rev_step = 0;
	bool play = false, settings = false, online = false, quit = false;
	if (ready)
	{
		auto pressed = [](ImGuiKey a, ImGuiKey b, bool repeat) {
			return repeat ? ImGui::GetKeyPressedAmount(a, 0.40f, 0.16f) + ImGui::GetKeyPressedAmount(b, 0.40f, 0.16f) > 0 : ImGui::IsKeyPressed(a, false) || ImGui::IsKeyPressed(b, false);
		};
		if (pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, true)) step--;
		if (pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow, true)) step++;
		if (ImGui::GetIO().MouseWheel != 0) step += ImGui::GetIO().MouseWheel > 0 ? -1 : 1;
		if (pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow, false)) rev_step--;
		if (pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow, false)) rev_step++;
		play = pressed(ImGuiKey_GamepadFaceDown, ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
		settings = L.menu_pressed;
		online = L.rooms_pressed || ImGui::IsKeyPressed(ImGuiKey_M, false);
		quit = pressed(ImGuiKey_GamepadFaceRight, ImGuiKey_Escape, false);
	}
	L.menu_pressed = L.rooms_pressed = false;

	big_backdrop(dl, backdrop, bg_w, bg_h, false);
	// the project's logo in the left corner, its maker's in the right
	if (logo) dl->AddImage(ImTextureID(intptr_t(logo)), ImVec2(o.x + 22 * u, o.y + 16 * u), ImVec2(o.x + 22 * u + 190 * u, o.y + 16 * u + 190 * u * float(logo_h) / float(logo_w)));
	if (const Launcher::Logo &m = maker_logo(L); m.tex)
	{
		const float w = 190 * u, h = w * float(m.h) / float(m.w);
		dl->AddImage(ImTextureID(intptr_t(m.tex)), ImVec2(o.x + W - 24 * u - w, o.y + 26 * u), ImVec2(o.x + W - 24 * u, o.y + 26 * u + h));
	}

	// the row: the chosen game in the middle and large, the others half as large and paler to both sides, without an end
	L.big_pos += (float(L.big_sel) - L.big_pos) * (1.0f - std::exp(-dt * 11.0f));
	if (std::fabs(float(L.big_sel) - L.big_pos) < 0.002f) L.big_pos = float(L.big_sel);
	const int game = kGameOrder[place(L.big_sel)];
	// (a little higher than the middle of what is left: the game's name and its versions stand under it)
	const float bw = std::min(600 * u, W * 0.42f), bh = bw * 0.46f, gap = bw * 0.80f, cy = o.y + H * 0.56f;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const bool clicked = ready && ImGui::IsMouseClicked(0);
	// (the texts: sized from the window's height as everything here, drawn from the large font where there is one)
	ImFont *font = g_big_font ? g_big_font : ImGui::GetFont();
	auto text_w = [&](const char *t, float size) { return font->CalcTextSizeA(size, FLT_MAX, 0, t).x; };
	auto text = [&](float x, float y, float size, ImU32 colour, const char *t) { dl->AddText(font, size, ImVec2(x, y), colour, t); };
	for (int pass = 0; pass < 2; pass++)   // (the far ones first, the nearer ones over them)
		for (int i = 0; i < kGameCount; i++)
		{
			float d = float(i) - L.big_pos;
			d -= float(kGameCount) * std::floor((d + 0.5f * float(kGameCount)) / float(kGameCount));
			const float a = std::fabs(d);
			if ((a >= 1.0f) != (pass == 0)) continue;
			const float s = 1.0f - 0.5f * std::min(a, 1.0f), alpha = a < 1.0f ? 1.0f - 0.35f * a : std::max(0.0f, 0.65f - 0.2f * (a - 1.0f));
			const float cx = o.x + W * 0.5f + d * gap;
			if (cx < o.x - bw || cx > o.x + W + bw) continue;
			const Launcher::Logo &p = logo_of(L, kGameOrder[i]);
			const bool there = rom_ready(L, kGameOrder[i]);
			float w = bw * s, h = bh * s;
			if (p.tex) { const float k = std::min(w / float(p.w), h / float(p.h)); w = float(p.w) * k; h = float(p.h) * k; }
			const ImVec2 p0(cx - w * 0.5f, cy - h * 0.5f), p1(cx + w * 0.5f, cy + h * 0.5f);
			if (p.tex) dl->AddImage(ImTextureID(intptr_t(p.tex)), p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * alpha * (there ? 1.0f : 0.45f))));
			else text(cx - text_w(game_title(kGameOrder[i]), 20 * u) * 0.5f, cy - 10 * u, 20 * u, IM_COL32(255, 255, 255, int(255 * alpha)), game_title(kGameOrder[i]));
			if (clicked && mouse.x >= p0.x && mouse.x < p1.x && mouse.y >= p0.y && mouse.y < p1.y)
			{
				if (a < 0.5f) play = true;
				else step += int(std::lround(d));
			}
		}
	// its name, and what is missing
	{
		const char *title = game_title(game);
		const float size = 30 * u, y = cy + bh * 0.5f + 14 * u;
		text(o.x + (W - text_w(title, size)) * 0.5f, y, size, IM_COL32_WHITE, title);
		if (!rom_ready(L, game))
		{
			const std::string missing = std::string(L.s.zip_name(game)) + (kLinux ? " is not there: put it into " + exe_relative(L.s.rom_folder) : std::string(" is not in the ROM folder: starting the game asks for it"));
			text(o.x + (W - text_w(missing.c_str(), 16 * u)) * 0.5f, y + size + 4 * u, 16 * u, IM_COL32(255, 204, 77, 255), missing.c_str());
		}
		// its versions, where it has several (the user, 25 December 2026: "kann man bei dem Spiel noch runter gehen, um
		// die andere Revision direkt zu starten"): up and down go through them, the marked one is the one that starts
		const Revisions rv = revisions_of(game);
		const int now = revision_index(L, game);
		const float line = 23 * u, rs = 17 * u;
		float ry = y + size + (rom_ready(L, game) ? 6 : 24) * u;
		for (int i = 0; i < rv.count; i++, ry += line)
		{
			const std::string label = std::string("Version ") + rv.labels[i];
			const float w = text_w(label.c_str(), rs), x0 = o.x + (W - w) * 0.5f - 14 * u, x1 = o.x + (W + w) * 0.5f + 14 * u;
			if (i == now)
			{
				dl->AddRectFilled(ImVec2(x0, ry), ImVec2(x1, ry + line - 2 * u), IM_COL32(52, 96, 168, 235), (line - 2 * u) * 0.5f);
				dl->AddRect(ImVec2(x0, ry), ImVec2(x1, ry + line - 2 * u), IM_COL32(130, 175, 245, 255), (line - 2 * u) * 0.5f);
			}
			text(o.x + (W - w) * 0.5f, ry + (line - 2 * u - rs) * 0.5f, rs, i == now ? IM_COL32_WHITE : IM_COL32(190, 198, 214, 255), label.c_str());
			if (clicked && i != now && mouse.x >= x0 && mouse.x < x1 && mouse.y >= ry && mouse.y < ry + line) rev_step = i - now;
		}
		if (rv.count && rev_step) { choose_revision(L, game, ((now + rev_step) % rv.count + rv.count) % rv.count); menu_sound::play(menu_sound::Value); }
	}

	// the bar: what to press
	{
		const bool versions = revisions_of(game).count > 0;
		const std::string rooms_label = page_line(P_ONLINE);   // (with the number of rooms open right now)
		const BigHint hints[] = {{'<', "Left", "Right", "Choose game", nullptr}, {'^', "Up", "Down", "Version", nullptr}, {'A', "Enter", nullptr, "Play", &play},
		                         {'Y', "M", nullptr, rooms_label.c_str(), &online}, {'S', "Tab", nullptr, "Game settings", &settings}, {'B', "Esc", nullptr, "Quit", &quit}};
		if (versions) big_bar(dl, hints, 6, clicked);
		else { const BigHint five[] = {hints[0], hints[2], hints[3], hints[4], hints[5]}; big_bar(dl, five, 5, clicked); }
	}

	if (step)
	{
		menu_sound::play(menu_sound::Move);
		L.big_sel += step;
		select_game(L, kGameOrder[place(L.big_sel)]);
	}
	if (play) { menu_sound::play(menu_sound::Start); choose_game(L, kGameOrder[place(L.big_sel)], hwnd); }
	// (the chosen game's settings: Big Picture's menu, draw_console, sliding in; Big Picture stays what the launcher opens as)
	if (settings || online)
	{
		menu_sound::play(menu_sound::Open);
		L.big = false; L.big_return = true; L.page = online ? P_ONLINE : P_VIDEO; L.focus_req = online ? 2 : 1;
		L.con_page = false; L.con_first = true; L.con_in = 0; L.con_w = 0;
	}
	if (quit) L.quit = true;
	L.focus_next = 0;
}

// The chosen game's settings inside Big Picture (the user, 25 December 2026: "Optionen muessen richtig ins Big Picture
// eingebaut sein", plain to read on a handheld - and, later that day, not the Windows launcher's menu made large but a
// console's): Big Picture's backdrop, a little darker, and its own menu over it (draw_console).
void draw_big_settings(Launcher &L, float scale, HWND hwnd, GLuint backdrop, int bg_w, int bg_h)
{
	big_backdrop(ImGui::GetWindowDrawList(), backdrop, bg_w, bg_h, true);
	draw_console(L, scale, hwnd, 0, 0, 0);
}

// Big Picture fills the screen: a borderless window over the monitor the launcher is on. The menu is the window it was.
void set_big_window(HWND hwnd, bool big, WINDOWPLACEMENT &was)
{
	if (big)
	{
		was.length = sizeof(was);
		GetWindowPlacement(hwnd, &was);
		MONITORINFO mi{};
		mi.cbSize = sizeof(mi);
		if (!GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return;
		SetWindowLongPtrA(hwnd, GWL_STYLE, (GetWindowLongPtrA(hwnd, GWL_STYLE) & ~LONG_PTR(WS_OVERLAPPEDWINDOW)) | WS_POPUP);
		SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
	}
	else
	{
		SetWindowLongPtrA(hwnd, GWL_STYLE, (GetWindowLongPtrA(hwnd, GWL_STYLE) & ~LONG_PTR(WS_POPUP)) | WS_OVERLAPPEDWINDOW);
		if (was.length) SetWindowPlacement(hwnd, &was);
		SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
	}
}

} // namespace

// ---- the pause menu of the running game -----------------------------------------------------------------------------

struct GameMenu::Impl
{
	Launcher L;
	HWND hwnd = nullptr;
	float scale = 1.0f;          // what the font and the style are made for now
	float dpi_scale = 1.0f;      // the monitor's scaling
	GLuint logo = 0;
	int logo_w = 0, logo_h = 0;
	// the menu drawn by the game's video backend instead of OpenGL: the backend, the font's picture, a frame's lists
	IVideoBackend *draw_by = nullptr;
	GLuint font = 0;
	std::vector<ImDrawVert> vtx;
	std::vector<ImDrawIdx> idx;
	std::vector<IVideoBackend::MenuCmd> cmds;
	// the chat's box over the running game: the text, the keys on the screen where they are wanted, and what is still down
	std::string text;
	ScreenKeys keys;
	bool show_keys = false, chat_held = true, chat_fresh = false, back_held = true;
	Impl(Settings &s, const std::string &ini, InputHub &hub, Controls &ctl) : L(s, ini, hub, ctl) {}
	void to_backend();
	void fit();
};

void GameMenu::Impl::to_backend()
{
	// this frame's lists to the backend, in one run of corners and one of indices
	const ImDrawData *dd = ImGui::GetDrawData();
	vtx.clear(); idx.clear(); cmds.clear();
	for (int n = 0; dd && n < dd->CmdListsCount; n++)
	{
		const ImDrawList *list = dd->CmdLists[n];
		const uint32_t v0 = uint32_t(vtx.size()), i0 = uint32_t(idx.size());
		vtx.insert(vtx.end(), list->VtxBuffer.Data, list->VtxBuffer.Data + list->VtxBuffer.Size);
		idx.insert(idx.end(), list->IdxBuffer.Data, list->IdxBuffer.Data + list->IdxBuffer.Size);
		for (const ImDrawCmd &c : list->CmdBuffer)
		{
			if (c.UserCallback || c.ElemCount == 0) continue;
			IVideoBackend::MenuCmd m;
			m.texture = uintptr_t(c.GetTexID());
			m.clip[0] = c.ClipRect.x - dd->DisplayPos.x; m.clip[1] = c.ClipRect.y - dd->DisplayPos.y;
			m.clip[2] = c.ClipRect.z - dd->DisplayPos.x; m.clip[3] = c.ClipRect.w - dd->DisplayPos.y;
			m.first_index = i0 + c.IdxOffset; m.index_count = c.ElemCount; m.vertex_base = v0 + c.VtxOffset;
			cmds.push_back(m);
		}
	}
	IVideoBackend::MenuDraw d;
	d.vertices = vtx.data(); d.vertex_count = int(vtx.size());
	d.indices = idx.data(); d.index_count = int(idx.size());
	d.cmds = cmds.data(); d.cmd_count = int(cmds.size());
	d.width = dd ? dd->DisplaySize.x : 0.0f; d.height = dd ? dd->DisplaySize.y : 0.0f;
	draw_by->set_menu(&d);
}

// The pause menu's letters go by the window's height (big_scale): made anew when the window has another size than when
// they were made (window and full screen). Between two frames.
void GameMenu::Impl::fit()
{
	const float want = L.s.pause_window ? dpi_scale : big_scale(hwnd, dpi_scale);
	if (want == scale) return;
	scale = want;
	if (!draw_by) { set_ui_scale(scale, false, !L.s.pause_window); return; }
	ImGuiIO &io = ImGui::GetIO();
	io.Fonts->Clear();
	load_font(scale, false, !L.s.pause_window);
	unsigned char *px = nullptr;
	int fw = 0, fh = 0;
	io.Fonts->GetTexDataAsRGBA32(&px, &fw, &fh);
	free_picture(font);
	font = GLuint(draw_by->menu_texture(px, fw, fh));
	io.Fonts->SetTexID(ImTextureID(intptr_t(font)));
	ImGui::GetStyle() = ImGuiStyle();
	apply_style();
	ImGui::GetStyle().ScaleAllSizes(scale);
}

bool GameMenu::init(void *hwnd_, Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls, IVideoBackend *draw_by)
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
	m_impl->scale = m_impl->dpi_scale = float(dpi) / 96.0f;
	// (the pause menu is as large as Big Picture's own pages, in their clear letters; as a window it is the launcher's)
	if (!settings.pause_window) m_impl->scale = big_scale(hwnd, m_impl->scale);
	load_font(m_impl->scale, false, !settings.pause_window);
	apply_style();
	ImGui::GetStyle().ScaleAllSizes(m_impl->scale);
	bool ok = ImGui_ImplWin32_Init(hwnd);
	if (ok && draw_by)
	{
		// the font's picture from the backend; ImGui's corners and indices go to it as they are (set_menu)
		static_assert(sizeof(ImDrawVert) == 20 && sizeof(ImDrawIdx) == 2, "IVideoBackend::MenuDraw takes ImGui's corners and indices as they are");
		ImGuiIO &io = ImGui::GetIO();
		unsigned char *px = nullptr;
		int fw = 0, fh = 0;
		io.Fonts->GetTexDataAsRGBA32(&px, &fw, &fh);
		m_impl->font = GLuint(draw_by->menu_texture(px, fw, fh));
		ok = m_impl->font != 0;
		if (ok)
		{
			io.Fonts->SetTexID(ImTextureID(intptr_t(m_impl->font)));
			io.BackendRendererName = "video backend";
			io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
			m_impl->draw_by = g_menu_backend = draw_by;
		}
		else ImGui_ImplWin32_Shutdown();
	}
	else if (ok && !ImGui_ImplOpenGL3_Init("#version 330 core")) { ImGui_ImplWin32_Shutdown(); ok = false; }
	if (!ok)
	{
		ImGui::DestroyContext();
		delete m_impl; m_impl = nullptr;
		return false;
	}
	// (the menu over the game: the logo of the game that runs)
	m_impl->logo = load_picture(game_logo(game_of_version(settings.version)), m_impl->logo_w, m_impl->logo_h);
	set_in_game(m_impl->L);
	m_impl->L.keeps_room = true;
	m_impl->L.page = P_VIDEO;
	return true;
}

void GameMenu::shutdown()
{
	if (!m_impl) return;
	m_chat = 0;
	m_impl->L.ctl.typing = false;
	free_picture(m_impl->logo);
	bezel_free(m_impl->L);
	if (m_impl->draw_by)
	{
		m_impl->draw_by->set_menu(nullptr);
		free_picture(m_impl->font);
		ImGui::GetIO().Fonts->SetTexID(0);
		g_menu_backend = nullptr;
	}
	else ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
	delete m_impl; m_impl = nullptr;
	m_open = false;
}

void GameMenu::open()
{
	if (!m_impl) return;
	m_open = true;
	m_notice = false;
	m_chat = 0;
	m_impl->L.ctl.typing = false;
	m_impl->fit();
	m_impl->L.game_action = 0;
	m_impl->L.ask = false;
	m_impl->L.status.clear();
	m_impl->L.focus_req = 1;          // the list of pages has the focus: the menu can be worked without the mouse
	m_impl->L.back_held = true;       // (a back button that is down while the menu opens has to come up first)
	// (the menu slides in anew, with its sounds - not from a hidden window)
	m_impl->L.con_page = false; m_impl->L.con_first = true; m_impl->L.con_in = 0; m_impl->L.con_w = 0;
	menu_sound::set_on(m_impl->L.s.menu_sounds && !m_impl->L.s.pause_window && IsWindowVisible(m_impl->hwnd));
	menu_sound::play(menu_sound::Open);
	if (const char *pg = std::getenv("CRUISN_PAGE")) m_impl->L.page = Page(std::clamp(std::atoi(pg), 0, int(P_COUNT) - 1));   // testing aids, as the launcher's
	if (const char *tb = std::getenv("CRUISN_TAB")) m_impl->L.ctl_tab = std::atoi(tb);
}

void GameMenu::close()
{
	if (!m_impl || !m_open) return;
	m_open = false;
	if (m_impl->draw_by) m_impl->draw_by->set_menu(nullptr);
	end_capture(m_impl->L);
	m_impl->L.s.video.renderer = m_impl->L.pending_renderer;
	if (m_impl->L.dirty) { save_settings(m_impl->L); m_impl->L.dirty = false; }
}

void GameMenu::leave() { if (m_impl && m_open && !m_impl->L.ask) m_impl->L.game_action = 1; }

bool GameMenu::capturing() const { return m_impl && m_impl->L.cap != Launcher::Cap::None; }

bool GameMenu::message(void *hwnd, unsigned msg, unsigned long long wp, long long lp)
{
	if (m_impl && !m_open && m_chat)
	{
		// the chat's box: the keyboard is its own but for the F keys, and a key that comes up is the game's to know too
		const WPARAM w = WPARAM(wp);
		if (msg == WM_CHAR && m_impl->chat_fresh) return true;   // (the key that opened it)
		if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && w >= VK_F1 && w <= VK_F12) return false;
		const LRESULT took = ImGui_ImplWin32_WndProcHandler(static_cast<HWND>(hwnd), msg, w, LPARAM(lp));
		return msg == WM_KEYDOWN || msg == WM_CHAR || took != 0;
	}
	if (!m_impl || !m_open) return false;
	// Tab jumps between the list of pages and the page (ImGui would walk through the fields with it)
	if ((msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR) && wp == VK_TAB) { if (msg == WM_KEYDOWN) m_impl->L.tab = true; return true; }
	return ImGui_ImplWin32_WndProcHandler(static_cast<HWND>(hwnd), msg, WPARAM(wp), LPARAM(lp)) != 0;
}

GameMenu::Action GameMenu::frame()
{
	if (!m_impl || !m_open) return Action::None;
	m_impl->fit();
	Launcher &L = m_impl->L;
	L.hub.tick();
	voice_frame(L.s, L.ctl, !IsWindowVisible(m_impl->hwnd));
	if (feed_nav(L)) L.game_action = 1;        // back, with the focus on the list of pages: continue the game
	ask_keep(L);
	::room_tick(L, m_impl->hwnd);
	if (!m_impl->draw_by) ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	ImGuiViewport *vp = ImGui::GetMainViewport();
	// the game's picture stays behind the menu, darkened; the menu itself is as large as the launcher's window
	ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(6, 8, 12, L.s.pause_window ? 150 : 110));
	if (!L.s.pause_window)
	{
		// (the menu from the right edge, in a window that covers the game's)
		ImGui::SetNextWindowPos(vp->Pos);
		ImGui::SetNextWindowSize(vp->Size);
		ImGui::Begin("##game_root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus);
		draw_console(L, m_impl->scale, m_impl->hwnd, m_impl->logo, m_impl->logo_w, m_impl->logo_h);
		ask_leaving(L);
		draw_ask(L, m_impl->scale, m_impl->hwnd, true);
		draw_password(L, m_impl->scale, true);
		ImGui::End();
	}
	else
	{
		const ImVec2 size(std::min(vp->Size.x, 1240.0f * m_impl->scale), std::min(vp->Size.y, 840.0f * m_impl->scale));
		ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + (vp->Size.x - size.x) * 0.5f, vp->Pos.y + (vp->Size.y - size.y) * 0.5f));
		ImGui::SetNextWindowSize(size);
		ImGui::Begin("##game_menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
		draw_ui(L, m_impl->scale, m_impl->logo, m_impl->logo_w, m_impl->logo_h, m_impl->hwnd);
		ask_leaving(L);
		draw_ask(L, m_impl->scale, m_impl->hwnd, false);
		draw_password(L, m_impl->scale, false);
		ImGui::End();
	}
	voice_marks(ImGui::GetFontSize(), true);
	ImGui::Render();
	if (m_impl->draw_by) m_impl->to_backend();
	const int a = L.room_starts ? 3 : L.game_action;
	L.game_action = 0;
	if (a == 3) g_room_go = L.room_go;
	return a == 1 ? Action::Continue : a == 2 ? Action::Attract : a == 3 ? Action::Exit : Action::None;
}

// A notice while the menu is closed: one small box at the lower edge, over the game's picture, drawn the menu's way.
// It takes nothing of the mouse or the keys.
void GameMenu::notice(const std::vector<std::string> &lines, bool warning)
{
	if (!m_impl || m_open) return;
	chat_step();
	// (what the others write stands there for nine seconds; with the box open its own list has it)
	std::vector<chat::Line> said;
	if (m_chat != 1)
		for (const chat::Line &l : chat::lines()) if (chat::now() - l.at < 9.0) said.push_back(l);
	if (said.size() > 5) said.erase(said.begin(), said.end() - 5);
	const bool speaks = voice_marks(0, false);
	if (lines.empty() && said.empty() && !speaks && m_chat != 1)
	{
		if (m_notice && m_impl->draw_by) m_impl->draw_by->set_menu(nullptr);
		m_notice = false;
		return;
	}
	m_notice = true;
	m_impl->fit();
	ImGuiIO &io = ImGui::GetIO();
	const ImGuiConfigFlags flags = io.ConfigFlags;
	if (m_chat == 1) io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
	else io.ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange;
	if (!m_impl->draw_by) ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float letters = std::clamp(vp->Size.y / (600.0f * m_impl->scale), 1.0f, 3.0f);   // (read from the seat, not the desk)
	const ImGuiWindowFlags still = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
	                               ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing;
	if (!lines.empty() && m_chat != 1)
	{
		ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y - 14.0f * m_impl->scale), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
		ImGui::SetNextWindowBgAlpha(0.78f);
		ImGui::Begin("##game_notice", nullptr, still);
		ImGui::SetWindowFontScale(letters);
		for (const std::string &l : lines)
		{
			if (warning) ImGui::TextColored(ImVec4(1, 0.7f, 0.2f, 1), "%s", l.c_str());
			else ImGui::TextUnformatted(l.c_str());
		}
		ImGui::End();
	}
	if (!said.empty())
	{
		// (at the left edge, above the lower one: a notice has its place in the middle)
		ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 14.0f * m_impl->scale, vp->Pos.y + vp->Size.y * 0.80f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
		ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(vp->Size.x * 0.45f, vp->Size.y * 0.5f));
		ImGui::SetNextWindowBgAlpha(0.72f);
		ImGui::Begin("##game_chat", nullptr, still);
		ImGui::SetWindowFontScale(letters);
		ImGui::PushTextWrapPos(vp->Size.x * 0.45f - 2 * ImGui::GetStyle().WindowPadding.x);
		for (const chat::Line &l : said)
		{
			ImGui::TextColored(l.mine ? ImVec4(0.62f, 0.78f, 1.0f, 1) : ImVec4(1.0f, 0.78f, 0.30f, 1), "%s:", l.name.c_str());
			ImGui::SameLine();
			ImGui::TextUnformatted(l.text.c_str());
		}
		ImGui::PopTextWrapPos();
		ImGui::End();
	}
	if (speaks) voice_marks(ImGui::GetFontSize() * letters, true);
	if (m_chat == 1) chat_draw();
	ImGui::Render();
	if (m_impl->draw_by) m_impl->to_backend();
	io.ConfigFlags = flags;
}

// The box to write in opens with its key (Controls page: "Chat"), or because the menu was left for it, and closes with
// Esc, a pad's back, a line sent from the keyboard - and when there is nobody left to read it.
void GameMenu::chat_step()
{
	Launcher &L = m_impl->L;
	const Controls::MenuNav nav = L.ctl.menu_nav(false);
	const bool key = L.ctl.action_active("chat");
	static const bool test = std::getenv("CRUISN_CHAT_OPEN") != nullptr;   // (testing aid: the box is open as soon as it can be, with its keys)
	if (!m_chat && chat::ready() && ((key && !m_impl->chat_held) || L.chat_next || test))
	{
		m_chat = 1;
		m_impl->text.clear();
		m_impl->keys = ScreenKeys();
		m_impl->show_keys = test || (L.chat_next && g_pad_accept) || (key && !(L.s.controls.key.count("chat") && (GetAsyncKeyState(mame_key_to_vk(L.s.controls.key["chat"])) & 0x8000)));   // (not from a keyboard)
		m_impl->chat_fresh = m_impl->back_held = true;
		L.chat_next = false;
		L.ctl.typing = true;
		SetCursor(LoadCursor(nullptr, IDC_ARROW));
	}
	m_impl->chat_held = key;
	if (!chat::ready()) L.chat_next = false;
	if (m_chat == 1 && !chat::ready()) m_chat = 2;
	if (m_chat == 1)
	{
		// (what opened it is up again: from now on the keyboard writes)
		const auto down = [](int vk) { return vk && (GetAsyncKeyState(vk) & 0x8000) != 0; };
		if (m_impl->chat_fresh && !down(mame_key_to_vk(L.s.controls.key.count("chat") ? L.s.controls.key["chat"] : "")) && !down(VK_RETURN)) m_impl->chat_fresh = false;
		if (nav.pad_back && !m_impl->back_held) m_chat = 2;
		m_impl->back_held = nav.pad_back;
	}
	ImGuiIO &io = ImGui::GetIO();
	const bool on = m_chat == 1 && m_impl->show_keys;
	if (m_chat)
	{
		io.AddKeyEvent(ImGuiKey_GamepadDpadUp, on && nav.up);
		io.AddKeyEvent(ImGuiKey_GamepadDpadDown, on && nav.down);
		io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, on && nav.left);
		io.AddKeyEvent(ImGuiKey_GamepadDpadRight, on && nav.right);
		io.AddKeyEvent(ImGuiKey_GamepadFaceDown, on && nav.pad_accept);
	}
	if (m_chat == 2 && !nav.pad_accept && !nav.pad_back && !(GetAsyncKeyState(VK_ESCAPE) & 0x8000) && !(GetAsyncKeyState(VK_RETURN) & 0x8000))
	{
		m_chat = 0;
		L.ctl.typing = false;
		SetCursor(nullptr);
	}
}

void GameMenu::chat_draw()
{
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float scale = m_impl->scale, letters = std::clamp(vp->Size.y / (600.0f * scale), 1.0f, 3.0f), w = std::min(vp->Size.x * 0.94f, vp->Size.y * 1.15f);
	ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y - 10.0f * scale), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
	ImGui::SetNextWindowSize(ImVec2(w, 0));
	ImGui::SetNextWindowBgAlpha(0.86f);
	ImGui::Begin("##game_write", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
	ImGui::SetWindowFontScale(m_impl->show_keys ? std::min(letters, 1.6f) : letters);
	std::vector<chat::Line> said = chat::lines();
	const size_t most = m_impl->show_keys ? 4 : 6;
	if (said.size() > most) said.erase(said.begin(), said.end() - ptrdiff_t(most));
	ImGui::PushTextWrapPos(0.0f);
	for (const chat::Line &l : said)
	{
		ImGui::TextColored(l.mine ? ImVec4(0.62f, 0.78f, 1.0f, 1) : ImVec4(1.0f, 0.78f, 0.30f, 1), "%s:", l.name.c_str());
		ImGui::SameLine();
		ImGui::TextUnformatted(l.text.c_str());
	}
	if (!said.empty()) ImGui::Separator();
	const int key = m_impl->chat_fresh ? 0 : typed_onto(m_impl->text, chat::kMost);
	GImGui->WantTextInputNextFrame = 1;
	ImGui::Text("> %s_", m_impl->text.c_str());
	ImGui::PopTextWrapPos();
	bool send = key == 1, close = key == 2;
	if (m_impl->show_keys)
	{
		if (screen_keys(m_impl->keys, m_impl->text, chat::kMost, ImGui::GetContentRegionAvail().x, "SEND") && chat::say(m_impl->text)) m_impl->text.clear();   // (and on with the next line)
	}
	else ImGui::TextDisabled("Enter sends, Esc closes.");
	if (!m_impl->show_keys) { ImGui::SameLine(); if (ImGui::SmallButton("Keyboard")) { m_impl->show_keys = true; m_impl->keys = ScreenKeys(); } }
	else { if (ImGui::SmallButton("Close")) close = true; ImGui::SameLine(); ImGui::TextDisabled("Esc or the menu's back button does it too."); }
	ImGui::End();
	if (send) { chat::say(m_impl->text); close = true; }
	if (close) m_chat = 2;
}

bool GameMenu::room_tick(std::vector<std::string> &say)
{
	if (!m_impl || m_open) return false;
	Launcher &L = m_impl->L;
	// (testing aid: CRUISN_JOIN joins the first public room that is open, as the menu's page does)
	static bool first = std::getenv("CRUISN_JOIN") != nullptr;
	if (first && !reach::rooms().empty()) { first = false; public_join(L, reach::rooms()[0].id + (reach::rooms()[0].locked ? ":" + L.s.network.room_password : "")); }
	::room_tick(L, m_impl->hwnd);
	if (L.room_starts) { g_room_go = L.room_go; return true; }
	// what has changed is said for a few seconds; how it went wrong too
	static std::string now, error;
	static double until = 0;
	static std::vector<std::string> lines;
	const double t = chat::now();
	std::string is = !g_public.empty() && !g_room.active() ? "on the way" : g_room.active() && g_room.cabinet() ? "in " + g_room.game() : "";
	if (is != now)
	{
		lines.clear();
		if (is == "on the way") lines = {"Joining the room ..."};
		else if (!is.empty())
		{
			lines = {std::string("You are in the room for ") + kRoomGameNames[room_game_index(g_room.game())] + ". Play on until the host starts."};
			if (chat::ready() && !L.s.controls.key["chat"].empty() && L.s.controls.key["chat"] != "NONE") lines.push_back("Chat: " + key_display_name(L.s.controls.key["chat"]));
			else lines.push_back("Menu > Multiplayer: the room");
		}
		else if (now.rfind("in ", 0) == 0) lines = {"You are not in the room any more."};
		until = is == "on the way" ? t + 60.0 : t + 8.0;
		now = is;
	}
	if (g_room_error != error)
	{
		error = g_room_error;
		if (!error.empty()) { lines = {error}; until = t + 10.0; }
	}
	if (t < until) say = lines;
	return false;
}

std::string room_args_now()
{
	if (!g_room.joined() || !g_room.cabinet()) return "";
	return std::string("--room-return join --room-game ") + kRoomGames[room_game_index(g_room.game())] +
	       (!g_public.empty() ? " --room-port 0 --room-public " + g_public : " --room-port " + std::to_string(g_room.port()) + " --room-address " + g_room.address());
}

void GameMenu::render()
{
	if (!m_impl || (!m_open && !m_notice) || m_impl->draw_by) return;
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
	// (testing aid: CRUISN_SCALE=<factor>, a screen with another scaling, for CRUISN_SHOT's picture)
	if (const char *sc = in_game || !std::getenv("CRUISN_SHOT") ? nullptr : std::getenv("CRUISN_SCALE")) scale = std::clamp(float(std::atof(sc)), 0.5f, 4.0f);
	int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
	RECT r{0, 0, LONG(1120 * scale), LONG(760 * scale)};
	// (testing aid: CRUISN_SIZE=<width>x<height>, the launcher's window for CRUISN_SHOT's picture)
	if (const char *sz = in_game ? nullptr : std::getenv("CRUISN_SIZE")) { int w = 0, h = 0; if (std::sscanf(sz, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) r = {0, 0, LONG(w), LONG(h)}; }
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
	// (CRUISN_SHOT, a testing aid: the window stays hidden, the page's picture goes to that file and the launcher ends)
	const char *page_shot = in_game ? nullptr : std::getenv("CRUISN_SHOT");
	// The pause's window lies over the game's. Shown at once it stood black there until OpenGL, the font and the pages were
	// set up (the user, 21 Dec 2026: "wird das bild immer einmal kurz schwarz"): it is made hidden, cloaked (the desktop
	// does not show a cloaked window), shown, and uncloaked below once its second picture is drawn. Over a game window
	// that is hidden (tests) it stays hidden.
	const bool show = !page_shot && (!in_game || !owner || IsWindowVisible(owner));
	HWND hwnd = CreateWindowA("CruisnLauncher", in_game ? "MidV Recomp - Paused" : "MidV Recomp Launcher", style | (show && !in_game ? WS_VISIBLE : 0), x, y,
	                          r.right - r.left, r.bottom - r.top, owner, nullptr, hi, nullptr);
	int cloaked = 0;   // (pictures still to draw before the window is uncloaked)
	if (show && in_game)
	{
		BOOL on = TRUE;
		if (SUCCEEDED(DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &on, sizeof(on)))) cloaked = 2;
		ShowWindow(hwnd, SW_SHOW);
	}
	if (show) SetForegroundWindow(hwnd);
	menu_sound::set_on(settings.menu_sounds && show);   // (Big Picture's and its menus'; never from a hidden window, the tests')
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
	load_font(scale, !in_game);
	apply_style();
	ImGui::GetStyle().ScaleAllSizes(scale);
	float ui_scale = scale;   // (what the fonts and the style are made for now: `scale`, or Big Picture's)
	ImGui_ImplWin32_Init(hwnd);
	if (!rc || !ImGui_ImplOpenGL3_Init("#version 130"))
	{
		// (no OpenGL 3: Windows' own OpenGL 1.1 answers where the graphics driver is missing)
		const char *have = rc ? reinterpret_cast<const char *>(glGetString(GL_VERSION)) : nullptr;
		const std::string text = std::string("The launcher needs OpenGL 3 (the games OpenGL 4.5 or Vulkan 1.1). This PC offers: ") + (have ? have : "no OpenGL") +
		    ".\n\nInstall the current driver of the graphics card.";
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		wglMakeCurrent(nullptr, nullptr);
		if (rc) wglDeleteContext(rc);
		ReleaseDC(hwnd, dc);
		DestroyWindow(hwnd);
		UnregisterClassA("CruisnLauncher", hi);
		MessageBoxA(owner, text.c_str(), "MidV Recomp Launcher", MB_ICONERROR);
		return in_game ? 1 : 0;
	}

	if (!in_game) { hub.shutdown(); hub.init(hwnd, settings.controls.ignore_devices, settings.controls.allow_duplicate_devices, settings.controls.sdl_gamepads, settings.controls.known_pads); }

	int logo_w = 0, logo_h = 0, bg_w = 0, bg_h = 0;
	// (in a game: that game's logo; Home: the game's whose starter started the program, else the launcher's)
	const char *logo_name = in_game ? game_logo(game_of_version(settings.version)) :
	                        g_app_kind == 10 ? game_logo(kGameFury) : g_app_kind == 9 ? game_logo(kGame2049) : g_app_kind == 8 ? game_logo(kGameRock) : g_app_kind == 7 ? game_logo(kGameRush) : g_app_kind == 6 ? game_logo(kGameCalspeed) : g_app_kind == 5 ? game_logo(kGameExotica) : g_app_kind == 3 ? game_logo(kGameOffroad) : g_app_kind == 2 ? game_logo(kGameWorld) : g_app_kind == 1 ? game_logo(kGameUsa) : "LOGO";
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
	if (in_game) { set_in_game(L); L.page = P_VIDEO; }
	// (the pause menu: "back" on its list continues the game - once a back button held while it opened is up)
	if (in_game && !settings.pause_window) { L.back_held = true; menu_sound::play(menu_sound::Open); }
	if (in_game && test_action == "controls") L.page = P_CONTROLS;   // (test: --pause-do controls shows that page, then exits)
	if (const char *pg = std::getenv("CRUISN_PAGE")) L.page = Page(std::clamp(std::atoi(pg), 0, int(P_COUNT) - 1));      // testing aid
	if (const char *tb = std::getenv("CRUISN_TAB")) L.ctl_tab = std::atoi(tb);
	// (testing aids: CRUISN_ROOM=open opens a room for Cruis'n USA, =join joins the one on this PC; CRUISN_SHOT_AT=<pictures>
	// is when CRUISN_SHOT's picture is taken, 20 without it)
	// (CRUISN_ROOM=open:<game> and =join:<address> for another game or host, =code:<address> as with an invite code
	// that names this address; CRUISN_ROOM_START=<pictures>: the host
	// starts the game after that many pictures of the launcher, once a second player is in; CRUISN_ROOM_GAME=<game>:
	// it changes the room to that game first, a hundred pictures before)
	const char *const room_change_to = in_game ? nullptr : std::getenv("CRUISN_ROOM_GAME");
	const int room_start_at = in_game || !std::getenv("CRUISN_ROOM_START") ? 0 : std::atoi(std::getenv("CRUISN_ROOM_START"));
	bool first_room = false;
	if (const char *rm = in_game || g_room_return.mode ? nullptr : std::getenv("CRUISN_ROOM"))
	{
		std::string e;
		const std::string r = rm, what = r.find(':') == std::string::npos ? std::string() : r.substr(r.find(':') + 1);
		const int game = room_game_index(what);
		if (r.rfind("open", 0) == 0) g_room.open(L.s.network.port, what.empty() ? "usa" : kRoomGames[game], L.s.network.name, what.empty() || game == 0 ? 2 : 4, false, e, room_version(L, what.empty() ? 0 : game));
		else if (r.rfind("code", 0) == 0) room_join_address(what, L.s.network.port, L.s.network.name, e);
		else if (r.rfind("private", 0) == 0) { if (!public_open(L, game, ":" + L.s.network.room_password, e)) g_room_error = e; }   // (=private:<game>, with the settings' room_password)
		else if (r.rfind("public", 0) == 0) { if (!public_open(L, game, "", e)) g_room_error = e; }   // (=public:<game> a public room; =first joins the first one on the list)
		else if (r == "first") first_room = true;
		else g_room.join(what.empty() ? "127.0.0.1" : what, L.s.network.port, L.s.network.name, e);
	}
	// Back from a game that the online room started (main_win.cpp's RoomBack): the Online page with the room - the host's
	// open again, a guest looking for it - and what ended the game.
	// (testing aid: CRUISN_RETURN_SHOT_AT=<pictures> is when such a launcher takes CRUISN_SHOT's picture, into <file>_return.png)
	const bool room_returned = g_room_returned = !in_game && g_room_return.mode != 0;
	if (!in_game && g_room_return.mode)
	{
		L.page = P_ONLINE;
		g_room_say = g_room_return.reason == 1 ? "The host has ended the game."
		           : g_room_return.reason == 2 ? "The host's game was not reached: it did not start there, or the connection to it does not get through."
		           : g_room_return.reason == 3 ? "No other player's game has connected to yours." : "";
		if (g_room_return.mode == 1)
		{
			std::string e;
			const int game = room_game_index(g_room_return.game);
			if (!g_room_return.id.empty() ? !public_open(L, game, g_room_return.id, e) : !g_room.open(g_room_return.port, kRoomGames[game], L.s.network.name, game == 0 ? 2 : 4, L.s.network.upnp, e, room_version(L, game)))
				g_room_say += (g_room_say.empty() ? "" : " ") + ("The room could not be opened: " + e + ".");
		}
		else g_rejoin = {true, g_room_return.address, g_room_return.port, 0.0, double(GetTickCount64()) / 1000.0 + 600.0, g_room_return.id};
		g_guest_game = g_room_return.game;
		g_room_return.mode = 0;
	}
	if (std::getenv("CRUISN_REPORT"))   // (testing aid: the report file's text into midv-report.txt, without opening its folder)
		if (FILE *f = std::fopen(exe_relative("midv-report.txt").c_str(), "wb")) { const std::string text = game_log::report(L.ini_path); std::fwrite(text.data(), 1, text.size(), f); std::fclose(f); }
	if (!in_game && std::getenv("CRUISN_DIRTY")) L.dirty = true;   // (testing aid: the line "unsaved changes" in CRUISN_SHOT's picture)
	const int shot_at = room_returned && std::getenv("CRUISN_RETURN_SHOT_AT") ? std::max(1, std::atoi(std::getenv("CRUISN_RETURN_SHOT_AT")))
	                  : std::getenv("CRUISN_SHOT_AT") ? std::max(1, std::atoi(std::getenv("CRUISN_SHOT_AT"))) : 20;
	// Big Picture (the settings' big_picture; not when a room's game has just ended: the Online page says what happened).
	// (testing aids: CRUISN_BIG=1 opens it whatever the settings say, CRUISN_BIG_AT=<place> with that game in the middle
	// and CRUISN_BIG_POS=<where the row stands> on its way there)
	if (room_returned && settings.big_picture) { L.big_return = true; L.focus_req = 2; }   // (the room in Big Picture's menu)
	if (!in_game && !room_returned) L.big = settings.big_picture || std::getenv("CRUISN_BIG");
	if (!in_game) enter_own(L);   // (the chosen game's own settings, where it has any)
	bool big_shown = false, full_shown = false, large_shown = false;
	WINDOWPLACEMENT placement{};
	if (!in_game && L.page == P_HOME) L.focus_req = 2;   // (the Games page's chosen tile: accept goes on to PLAY, accept again starts the game)
	// (a new release: looked for once, not when a room's game has just ended, nor for a hidden test's picture)
	if (!in_game && update::allowed())
	{
		update::clean_up();
		if (settings.update_check && !room_returned && (!page_shot || update::testing())) { L.update_wanted = true; update::check(); }
	}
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
		voice_frame(settings, controls, !show);
		hub.tick();
		if (feed_nav(L))
		{
			if (!in_game && L.big_return && !L.big) L.big = true;   // (back on the list of a menu opened from Big Picture)
			else if (in_game && !settings.pause_window) L.game_action = 1;
		}
		// (Big Picture - the row of games and the chosen game's settings opened from it - fills the screen)
		if (const bool full = !in_game && (L.big || L.big_return); full != full_shown)
		{
			full_shown = full;
			if (!page_shot) set_big_window(hwnd, full, placement);
		}
		// (its texts go by the window's height: big_scale - the pause menu's too)
		{
			const bool large = in_game ? !settings.pause_window : L.big || L.big_return;
			const float want = large ? big_scale(hwnd, scale) : scale;
			if (want != ui_scale || large != large_shown) { ui_scale = want; large_shown = large; set_ui_scale(ui_scale, !in_game, large); }
		}
		if (!in_game && L.big != big_shown)
		{
			big_shown = L.big;
			if (L.big)
			{
				L.big_since = ImGui::GetTime();
				L.big_sel = game_order_index(L.settings_game());
				if (const char *at = std::getenv("CRUISN_BIG_AT")) { L.big_sel = std::atoi(at); select_game(L, kGameOrder[((L.big_sel % kGameCount) + kGameCount) % kGameCount]); }
				L.big_pos = float(L.big_sel);
				if (const char *pos = std::getenv("CRUISN_BIG_POS")) L.big_pos = float(std::atof(pos));
			}
		}

		if (first_room && !reach::rooms().empty()) { first_room = false; public_join(L, reach::rooms()[0].id + (reach::rooms()[0].locked ? ":" + L.s.network.room_password : "")); }
		if (in_game) ask_keep(L);
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();
		ImGuiViewport *vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(vp->Pos);
		ImGui::SetNextWindowSize(vp->Size);
		// (the root stays behind the panel a mode puts over it - the pause menu's, Big Picture's settings - when it is clicked)
		ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

		if (backdrop && !L.big && !L.big_return)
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
			ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(6, 8, 12, settings.pause_window ? 150 : 110));
			if (!settings.pause_window) draw_console(L, ui_scale, hwnd, logo, logo_w, logo_h);
			else
			{
				const ImVec2 size(std::min(vp->Size.x, 1120.0f * ui_scale), std::min(vp->Size.y, 760.0f * ui_scale));
				ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + (vp->Size.x - size.x) * 0.5f, vp->Pos.y + (vp->Size.y - size.y) * 0.5f));
				ImGui::SetNextWindowSize(size);
				ImGui::Begin("##pause_panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
				draw_ui(L, ui_scale, logo, logo_w, logo_h, hwnd);
				ImGui::End();
			}
		}
		else if (L.big) draw_big(L, hwnd, logo, logo_w, logo_h, backdrop, bg_w, bg_h);
		else if (L.big_return) draw_big_settings(L, ui_scale, hwnd, backdrop, bg_w, bg_h);
		else draw_ui(L, ui_scale, logo, logo_w, logo_h, hwnd);
		if (in_game) ask_leaving(L);
		draw_ask(L, ui_scale, hwnd, large_shown);
		draw_password(L, ui_scale, large_shown);
		if (!in_game) draw_update(L, ui_scale, large_shown);
		voice_marks(ImGui::GetFontSize(), true, in_game ? -1.0f : L.big || L.big_return ? kBigBar * ImGui::GetIO().DisplaySize.y / 760.0f : 0.0f);
		if (room_change_to && test_frames == room_start_at - 100 && g_room.hosting()) room_change_game(L, room_game_index(room_change_to));
		if (room_start_at && !room_returned && test_frames >= room_start_at && g_room.hosting() && g_room.members().size() >= 2 && !g_room.started()) g_room.start();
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
		if (page_shot) test_frames++;
		const std::string shot = page_shot ? std::string(page_shot) + (room_returned ? "_return.png" : "") : in_game ? test_shot : std::string();
		if (test_frames == (page_shot ? shot_at : 20) && !shot.empty())
		{
			std::vector<uint8_t> pixels(size_t(cr.right) * cr.bottom * 4), flipped(pixels.size());
			glReadPixels(0, 0, cr.right, cr.bottom, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
			for (int row = 0; row < cr.bottom; row++)
				std::memcpy(flipped.data() + size_t(row) * cr.right * 4,
					pixels.data() + size_t(cr.bottom - 1 - row) * cr.right * 4, size_t(cr.right) * 4);
			for (size_t i = 3; i < flipped.size(); i += 4) flipped[i] = 255;
			png_write_rgba(shot, cr.right, cr.bottom, flipped.data());
			if (page_shot) L.quit = true;
		}
		SwapBuffers(dc);
		if (cloaked > 0 && --cloaked == 0)
		{
			BOOL off = FALSE;
			DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &off, sizeof(off));
			SetForegroundWindow(hwnd);
			L.con_in = 0;   // (the menu slides in from now on, where it can be seen)
		}
		Sleep(8);
	}

	g_launcher_tab = nullptr;
	if (!in_game) { update::cancel(); update::finish(); }   // (the window closed while it downloads: nothing is left half done)
	controls.game_override = -1;   // (the Controls page's choice: the game that is started reads its own inputs)
	if (!in_game) nv_save(L);
	else settings.video.renderer = L.pending_renderer;
	if (L.dirty || L.play || L.mode_changed) save_settings(L);
	if (!in_game) leave_own(L);   // (the game that starts lays its own settings over the common ones itself)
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
	if (in_game && L.game_action == 3) g_room_go = L.room_go;
	if (!in_game && !(L.play && L.s.network.room_mode)) { g_room.close(); reach::leave(); }   // (a room that is not played in: over)
	return in_game ? (L.game_action ? L.game_action : 1) : L.update_restart ? 2 : L.play ? 1 : 0;
}

void voice_frame(const Settings &s, Controls &controls, bool hidden, bool shown)
{
	const Settings::Network &n = s.network;
	voice_chat::Options o;
	o.on = n.voice;
	o.push_to_talk = n.voice_push_to_talk;
	o.mic_off = n.voice_mic_off;
	o.device = n.voice_mic;
	o.mic_volume = float(n.voice_mic_volume) / 100.0f;
	o.volume = float(n.voice_volume) / 100.0f;
	o.gate_db = float(n.voice_gate);
	o.hidden = hidden;
	o.shown = shown;
	bool talk = controls.action_active("talk");
	// (a line is being written, the chat's or a name: the key's letter belongs there, a pad's button does not)
	if (talk && (controls.typing || (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput)))
		if (const auto k = s.controls.key.find("talk"); k != s.controls.key.end())
			for (const std::string &one : split_bindings(k->second)) if (GetAsyncKeyState(mame_key_to_vk(one)) & 0x8000) talk = false;
	voice_chat::update(o, talk);
}

const char *room_game_name(const std::string &id) { return kRoomGameNames[room_game_index(id)]; }

LauncherResult launcher_run(Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls)
{
	const int end = run_window(settings, ini_path, hub, controls, false);
	return end == 2 ? LauncherResult::Restart : end ? LauncherResult::Play : LauncherResult::Quit;
}

GameMenu::Action pause_window_run(void *owner_hwnd, Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls,
	const PauseBackdrop &backdrop, const std::string &test_action, const std::string &test_shot)
{
	const int action = run_window(settings, ini_path, hub, controls, true, test_action, static_cast<HWND>(owner_hwnd), test_shot, &backdrop);
	return action == 2 ? GameMenu::Action::Attract : action == 3 ? GameMenu::Action::Exit : GameMenu::Action::Continue;
}

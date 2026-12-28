// Settings launcher shown before the game starts (skippable).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../config/settings.h"
#include "../input/controls.h"
#include "../input/devices.h"

enum class LauncherResult { Play, Quit, Restart };   // (Restart: an update is in place, the new program is to be started)
class IVideoBackend;

// Which program is running: 0 the launcher's, 1 Cruis'n USA's, 2 Cruis'n World's, 3 Off Road Challenge's (--app, given by
// the game's starter, src/platform/game_starter.cpp). Its window icon and the logo on Home follow it.
extern int g_app_kind;

// "Open" dialog for crusnusa.zip; false when cancelled
bool browse_rom(void *owner_hwnd, std::string &path);
bool browse_folder(void *owner_hwnd, std::string &path, const char *title);   // a folder picker; false: cancelled
// writes the factory save file (CMOS) when there is none at `path`

// The same pages inside the running game (the pause menu): drawn over the game's picture with the game's OpenGL context,
// the settings object is the one the game uses, so what the game reads every frame (bindings, force feedback strengths)
// changes at once and the frame loop applies the rest. Home, the game settings (they live in the save file the machine has
// loaded) and Network are left out. With a backend given to init (Vulkan: IVideoBackend::menu_supported) the menu needs
// no OpenGL: its pictures are the backend's and every frame's triangles are handed to it (set_menu), which draws them
// into its own window picture - no second window, nothing between the game's picture and the menu's.
class GameMenu
{
public:
	enum class Action { None, Continue, Attract, Exit };
	~GameMenu() { shutdown(); }
	bool init(void *hwnd, Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls, IVideoBackend *draw_by = nullptr);   // without draw_by: the game's OpenGL context is current
	void shutdown();
	bool available() const { return m_impl != nullptr; }
	bool is_open() const { return m_open; }
	void open();
	void close();                 // (settings still changed - the program is ending - are saved)
	void leave();                 // as CONTINUE: frame() returns it, after the question about changed settings where there are any
	bool capturing() const;       // a key or button is being learnt: the keyboard belongs to that
	bool message(void *hwnd, unsigned msg, unsigned long long wp, long long lp);   // window messages while open; true = taken
	Action frame();               // builds this frame's menu; what was chosen
	void render();                // draws it (OpenGL: called by the video backend right before the buffer swap)
	// While the menu is closed: these lines in a small box at the lower edge of the game's picture (linked play: what the
	// connection does), every frame anew; no lines, no box. warning: in the warning colour.
	// The chat stands over the game the same way (net/chat.h): a line that has come for a few seconds, and - opened with
	// its key, or from the menu's Multiplayer page - the box to write in, while the game goes on.
	void notice(const std::vector<std::string> &lines, bool warning = false);
	bool takes_input() const { return m_open || m_chat; }   // the window's messages are for message(), the pointer is shown
	// Playing alone, every frame while the menu is closed (frame() does it while it is open): the room that was joined
	// from the menu. true: its host starts, and this game ends (g_room_go). say: what there is to say about it
	bool room_tick(std::vector<std::string> &say);

private:
	struct Impl;
	Impl *m_impl = nullptr;
	bool m_open = false;
	bool m_notice = false;        // a notice was built this frame
	int m_chat = 0;               // the box to write in: 0 closed, 1 open, 2 closed, with its last key still down
	void chat_step();
	void chat_draw();
};

// A game that the online room started has ended, and the program was started again to bring the room back (main_win.cpp,
// --room-return): the launcher opens on its Online page - mode 1 the host's room open again for `game` on `port`, 2 a
// guest that looks for the host's room at `address`:`port` until it is there again. reason: main_win.cpp's
// g_room_end_reason. id: a public room (net/reach.h) - the guest's its name, the host's its secret, "new" one that is to
// be opened. mode 0: an ordinary start.
struct RoomReturn { int mode = 0; std::string game, address, id; int port = 0, reason = 0; };
extern RoomReturn g_room_return;
// The pause menu's Multiplayer page has a room joined or opened: the game ends, and the program starts again with these
// (the same --room-return). "" nothing of the kind.
extern std::string g_room_go;
// The program ends while it is in a room it joined beside its game: these bring it back there. "" it is in none.
std::string room_args_now();
const char *room_game_name(const std::string &id);   // ("world": Cruis'n World)

// The voice chat of the rooms (audio/voice_chat.h), once a picture of the launcher or the game - its menu does it itself
// while it is open -: what is set, and whether the key is held. shown: over this picture stands who speaks (GameMenu)
void voice_frame(const Settings &settings, Controls &controls, bool hidden, bool shown = true);

// Runs the launcher modally. Edits `settings` (and saves them to `ini_path` on Save / Play).
LauncherResult launcher_run(Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls);
// Same settings pages in a separate window when the active renderer cannot draw the menu itself (the CPU's picture).
struct PauseBackdrop { std::vector<uint8_t> rgba; int width = 0, height = 0; };
GameMenu::Action pause_window_run(void *owner_hwnd, Settings &settings, const std::string &ini_path, InputHub &hub, Controls &controls,
	const PauseBackdrop &backdrop, const std::string &test_action = {}, const std::string &test_shot = {});

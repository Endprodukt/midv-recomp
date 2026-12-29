// The pictures inside the program (assets/cruisn_launcher.rc): linux.cmake writes the list from that file.
#include "base.h"
#include "window.h"
#include "../../video/png_io.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <vector>

struct MidvResource { const char *name; const unsigned char *data, *end; };
extern const MidvResource midv_resources[];

HRSRC FindResourceA(HMODULE, LPCSTR name, LPCSTR)
{
	for (const MidvResource *r = midv_resources; r->name; r++)
		if (!std::strcmp(r->name, name)) return reinterpret_cast<HRSRC>(const_cast<MidvResource *>(r));
	return nullptr;
}
HGLOBAL LoadResource(HMODULE, HRSRC r) { return r; }
LPVOID LockResource(HGLOBAL r) { return const_cast<unsigned char *>(static_cast<const MidvResource *>(r)->data); }
DWORD SizeofResource(HMODULE, HRSRC r) { const auto *m = reinterpret_cast<const MidvResource *>(r); return DWORD(m->end - m->data); }

namespace { int g_icon = 1; }
HICON LoadIconA(HINSTANCE, LPCSTR id) { g_icon = int(uintptr_t(id)); return reinterpret_cast<HICON>(uintptr_t(id)); }
SDL_Surface *midv_icon()
{
	static int made = 0;
	static SDL_Surface *icon = nullptr;
	if (made == g_icon) return icon;
	made = g_icon;
	SDL_DestroySurface(icon);
	icon = nullptr;
	const HRSRC r = FindResourceA(nullptr, ("ICON_" + std::to_string(g_icon)).c_str(), RT_RCDATA);
	int w, h;
	std::vector<uint8_t> px;
	if (!r || !png_decode_rgba(static_cast<const uint8_t *>(LockResource(r)), SizeofResource(nullptr, r), w, h, px)) return nullptr;
	if (SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, px.data(), w * 4))
	{
		icon = SDL_ScaleSurface(s, 128, 128, SDL_SCALEMODE_LINEAR);
		SDL_DestroySurface(s);
	}
	return icon;
}

bool midv_desktop_entry(const char *name, int kind)
{
	static const char *const keys[] = {"", "usa", "world", "offroad", "", "exotica", "calspeed", "rush", "rock", "rush2049", "cartfury"};
	const char *home = std::getenv("HOME");
	if (!home || kind < 0 || kind > 10) return false;
	const std::string app = keys[kind], id = "midv-recomp" + (app.empty() ? app : "-" + app);
	const char *data = std::getenv("XDG_DATA_HOME");
	const std::string share = data && *data ? data : std::string(home) + "/.local/share", icon = share + "/icons/" + id + ".png";
	char exe[4096];
	GetModuleFileNameA(nullptr, exe, sizeof exe);
	for (const std::string &d : {share, share + "/icons", share + "/applications"}) CreateDirectoryA(d.c_str(), nullptr);
	if (HRSRC r = FindResourceA(nullptr, ("ICON_" + std::to_string(1 + kind)).c_str(), RT_RCDATA))
		if (FILE *f = std::fopen(icon.c_str(), "wb")) { std::fwrite(LockResource(LoadResource(nullptr, r)), 1, SizeofResource(nullptr, r), f); std::fclose(f); }
	const std::string text = "[Desktop Entry]\nType=Application\nName=" + std::string(name) + "\nExec=\"" + exe + "\"" + (app.empty() ? app : " --app " + app) +
	                         "\nIcon=" + icon + "\nTerminal=false\nCategories=Game;\n";
	// the desktop's folder has the language's name (xdg-user-dirs)
	std::string desk = std::string(home) + "/Desktop";
	if (FILE *f = std::fopen((std::string(home) + "/.config/user-dirs.dirs").c_str(), "r"))
	{
		char line[600], where[500];
		while (std::fgets(line, sizeof line, f)) if (std::sscanf(line, "XDG_DESKTOP_DIR=\"$HOME/%499[^\"]\"", where) == 1) desk = std::string(home) + "/" + where;
		std::fclose(f);
	}
	bool ok = false;
	for (const std::string &d : {share + "/applications", desk})
	{
		const std::string at = d + "/" + id + ".desktop";
		FILE *f = GetFileAttributesA(d.c_str()) == INVALID_FILE_ATTRIBUTES ? nullptr : std::fopen(at.c_str(), "w");
		if (!f) continue;
		ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
		std::fclose(f);
		::chmod(at.c_str(), 0755);
	}
	return ok;
}

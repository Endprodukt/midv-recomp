// The Linux build's windows (window.cpp) for the few places that need SDL itself.
#pragma once

#include "win32/windows.h"

#include <vector>

struct SDL_Window;
struct SDL_Surface;

bool midv_sdl();                      // SDL's video part, started at the first call; false: no display
SDL_Window *midv_window(HWND h);      // the SDL window of a window that has been drawn in, or nullptr
SDL_Surface *midv_icon();             // the program's or the game's icon (resources.cpp)
// Vulkan: what an instance needs for windows, and a window's surface (instance: VkInstance, surface: VkSurfaceKHR *)
std::vector<const char *> midv_vulkan_extensions();
bool midv_vulkan_surface(HWND h, void *instance, void *surface);

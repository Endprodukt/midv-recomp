// What the parts of the Linux layer (win32/windows.h) share, and the few places of the programs that are Linux' own.
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

// a path as it is on the disk: slashes, and the case the files really have
std::string midv_path(const char *given);
// a function GetProcAddress finds in "user32.dll" (and in place of one of SDL3's)
void midv_offer(const char *name, void (*fn)());
// a web request (net.cpp): false when nobody answered; status: the server's number; headers: lines ended by \r\n
bool midv_http(const std::string &verb, const std::string &url, const std::string &headers, const std::string &send, std::string &body, int &status);
// a file from the web: its bytes go to `take` as they come (false ends the transfer); false when nobody answered or it broke off
bool midv_download(const std::string &url, const std::function<bool(const char *, size_t)> &take, int &status);
bool midv_stream(const std::string &url, const std::function<bool(const char *, size_t)> &take, const std::atomic<bool> *stop, int &status);
// the IPv4 addresses of the network cards that are up
std::vector<std::string> midv_adapter_ips();
// a starter on the desktop and in the menu for the program (kind 0) or a game (its number in the launcher, --app)
bool midv_desktop_entry(const char *name, int kind);
// a number that changes when a pad or wheel comes or goes (input.cpp)
unsigned midv_joysticks();

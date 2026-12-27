#include "chat.h"

#include <chrono>
#include <cstdlib>
#include <deque>
#include <mutex>

namespace chat {
namespace {
std::mutex g_lock;
std::deque<Line> g_lines;
std::deque<std::string> g_out;
size_t g_count = 0;
Way g_way = Way::None;
std::string g_me;
void put(const std::string &name, const std::string &text, bool mine)
{
	g_lines.push_back({name, text, mine, now()});
	while (g_lines.size() > 60) g_lines.pop_front();
	g_count++;
}
}

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::string clean(const std::string &s)
{
	std::string o;
	size_t n = 0;
	for (size_t i = 0; i < s.size() && n < kMost;)
	{
		const unsigned char c = static_cast<unsigned char>(s[i]);
		const size_t len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
		if (c < 0x80) { if (c >= 32 && c != 127 && c != '|' && !(c == ' ' && o.empty())) { o += char(c); n++; } }
		else if (len == 2 && i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xc0) == 0x80 && (c == 0xc3 || (c == 0xc2 && static_cast<unsigned char>(s[i + 1]) >= 0xa0))) { o += s.substr(i, 2); n++; }
		else if (len > 1) { o += '?'; n++; }
		i += len;
	}
	while (!o.empty() && o.back() == ' ') o.pop_back();
	return o;
}

void add(const std::string &name, const std::string &text, bool mine)
{
	const std::string t = clean(text);
	if (t.empty()) return;
	std::lock_guard<std::mutex> g(g_lock);
	put(name, t, mine);
}
std::vector<Line> lines() { std::lock_guard<std::mutex> g(g_lock); return {g_lines.begin(), g_lines.end()}; }
size_t count() { std::lock_guard<std::mutex> g(g_lock); return g_count; }
void clear() { std::lock_guard<std::mutex> g(g_lock); g_lines.clear(); g_out.clear(); }

void way(Way way, bool on, const std::string &me)
{
	std::lock_guard<std::mutex> g(g_lock);
	if (on)
	{
		// (testing aid: CRUISN_CHAT=<text> is written as soon as there is somebody to read it)
		if (const char *text = g_way != way ? std::getenv("CRUISN_CHAT") : nullptr) { put(me, clean(text), true); g_out.push_back(clean(text)); }
		g_way = way; g_me = me;
	}
	else if (g_way == way) { g_way = Way::None; g_out.clear(); }
}
bool ready() { std::lock_guard<std::mutex> g(g_lock); return g_way != Way::None; }

bool say(const std::string &text)
{
	const std::string t = clean(text);
	std::lock_guard<std::mutex> g(g_lock);
	if (t.empty() || g_way == Way::None) return false;
	put(g_me, t, true);
	g_out.push_back(t);
	return true;
}
bool take(Way way, std::string &text)
{
	std::lock_guard<std::mutex> g(g_lock);
	if (g_way != way || g_out.empty()) return false;
	text = g_out.front();
	g_out.pop_front();
	return true;
}

bool Limit::ok()
{
	const double t = now();
	if (at[n] != 0 && t - at[n] < 10.0) return false;
	at[n] = t;
	n = (n + 1) % 8;
	return true;
}

}

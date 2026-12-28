#include "voice.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

namespace voice {
namespace {

constexpr double kGone = 5.0;       // seconds without a hello: this one does not listen any more
constexpr int kRateMost = 75;       // voice datagrams a second from one player (fifty are sent)

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void put32(uint8_t *p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }
uint32_t get32(const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// the other end of a connection: a host has one for each guest, a guest the host alone
struct End
{
	Peer peer{};
	double heard = 0;               // its last hello (0 none yet)
	bool listens = false;           // it wants to hear
	std::string name;
	double second = 0; int count = 0;   // (kRateMost)
};
// (a guest) the other guests, as the host passes their hellos on
struct Third { int cabinet; std::string name; double heard; };

std::mutex g_lock;
Way g_way = Way::None;
SOCKET g_sock = INVALID_SOCKET;
bool g_host = false, g_listens = false;
int g_me = 0, g_generation = 0;
std::string g_name;
std::vector<End> g_ends;
std::vector<Third> g_thirds;
std::vector<Packet> g_in;
double g_next_hello = 0;

std::string plain(const char *s, size_t n)
{
	std::string o;
	for (size_t i = 0; i < n && o.size() < 24; i++) if (s[i] >= 32 && s[i] < 127 && s[i] != '|') o += s[i];
	return o;
}

// A test's stand-in for a bad line, as the link's (vunit_comm.h): VUNITCOMM_NET=<delay ms>,<jitter ms>,<loss percent>, at
// the receiving side
struct Net
{
	double delay = 0, jitter = 0, loss = 0;
	std::minstd_rand rng{std::random_device{}()};
	Net() { if (const char *net = std::getenv("VUNITCOMM_NET")) std::sscanf(net, "%lf,%lf,%lf", &delay, &jitter, &loss); }
	double chance() { return std::uniform_real_distribution<double>(0.0, 1.0)(rng); }
};
Net &net() { static Net n; return n; }

void send(const End &e, int cabinet, uint8_t flags, uint16_t number, const void *d, size_t n)
{
	if (g_sock == INVALID_SOCKET || !e.peer.port || n > kFrameMost) return;
	uint8_t b[kHead + kFrameMost];
	b[0] = 0xd8; b[1] = 1;
	put32(b + 2, e.peer.key);
	b[6] = uint8_t(cabinet); b[7] = flags;
	b[8] = uint8_t(number); b[9] = uint8_t(number >> 8);
	if (n) std::memcpy(b + kHead, d, n);
	sockaddr_in to{};
	to.sin_family = AF_INET;
	to.sin_addr.s_addr = e.peer.ip;
	to.sin_port = e.peer.port;
	sendto(g_sock, reinterpret_cast<const char *>(b), int(kHead + n), 0, reinterpret_cast<const sockaddr *>(&to), sizeof to);
}
void hello(const End &e) { send(e, g_me, uint8_t(kHello | (g_listens ? kListens : 0)), 0, g_name.data(), std::min<size_t>(g_name.size(), 24)); }
bool there(const End &e, double t) { return e.heard != 0 && t - e.heard < kGone; }

void clear()
{
	g_ends.clear(); g_thirds.clear(); g_in.clear();
	g_sock = INVALID_SOCKET;
	g_next_hello = 0;
	g_generation++;
}

void third(int cabinet, const std::string &name, bool on, double t)
{
	const auto it = std::find_if(g_thirds.begin(), g_thirds.end(), [&](const Third &o) { return o.cabinet == cabinet; });
	if (it == g_thirds.end()) { if (on && g_thirds.size() < 8) g_thirds.push_back({cabinet, name, t}); }
	else if (on) { it->name = name; it->heard = t; }
	else g_thirds.erase(it);
}

}

uint32_t new_key() { std::random_device rd; uint32_t k = 0; while (!k) k = rd(); return k; }

void line(Way way, uintptr_t sock, bool host, int me, const std::string &name, const std::vector<Peer> &peers)
{
	std::lock_guard<std::mutex> g(g_lock);
	if (g_way != way || g_sock != SOCKET(sock) || g_host != host) { clear(); g_way = way; g_sock = SOCKET(sock); g_host = host; }
	g_me = me;
	if (g_name != name) g_name = plain(name.data(), name.size());
	// (who has left goes, who is new comes; what is known of the others stays)
	g_ends.erase(std::remove_if(g_ends.begin(), g_ends.end(), [&](const End &e) {
		return std::none_of(peers.begin(), peers.end(), [&](const Peer &p) { return p.key == e.peer.key; }); }), g_ends.end());
	for (const Peer &p : peers)
	{
		const auto it = std::find_if(g_ends.begin(), g_ends.end(), [&](const End &e) { return e.peer.key == p.key; });
		if (it != g_ends.end()) it->peer.cabinet = p.cabinet;
		else { End e; e.peer = p; g_ends.push_back(e); }
	}
	if (!peers.empty()) return;
	g_thirds.clear();
	g_in.clear();
}

void off(Way way)
{
	std::lock_guard<std::mutex> g(g_lock);
	if (g_way != way) return;
	clear();
	g_way = Way::None;
}

bool arrived(const uint8_t *d, size_t n, uint32_t ip, uint16_t port, double at)
{
	if (n < kHead || n > kHead + kFrameMost || d[0] != 0xd8 || d[1] != 1) return false;
	const uint32_t key = get32(d + 2);
	std::lock_guard<std::mutex> g(g_lock);
	const auto from = std::find_if(g_ends.begin(), g_ends.end(), [&](const End &e) { return e.peer.key == key; });
	if (from == g_ends.end()) return true;   // (of a connection that is over)
	const uint8_t flags = d[7];
	const uint16_t number = uint16_t(d[8] | d[9] << 8);
	const uint8_t *const data = d + kHead;
	const size_t len = n - kHead;
	const int cabinet = g_host ? from->peer.cabinet : d[6];
	if (cabinet < 1 || cabinet > 8 || cabinet == g_me) return true;
	if (g_host) { from->peer.ip = ip; from->peer.port = port; }   // (the guest's router chooses where its datagrams come from)
	const auto pass_on = [&] { for (const End &e : g_ends) if (g_host && &e != &*from && e.listens && there(e, at)) send(e, cabinet, flags, number, data, len); };
	if (flags & kHello)
	{
		const std::string name = plain(reinterpret_cast<const char *>(data), len);
		const bool on = (flags & kListens) && !(flags & kBye);
		if (g_host || cabinet == 1) { from->heard = flags & kBye ? 0 : at; from->listens = on; from->name = name; }
		else third(cabinet, name, on, at);
		if (g_host) { hello(*from); pass_on(); }
		return true;
	}
	if (at - from->second >= 1.0) { from->second = at; from->count = 0; }
	if (g_host && ++from->count > kRateMost) return true;
	pass_on();
	if (!g_listens || g_in.size() >= 512) return true;
	double due = at;
	if (Net &w = net(); w.delay > 0 || w.jitter > 0 || w.loss > 0)
	{
		if (w.chance() * 100.0 < w.loss) return true;
		due += (w.delay + w.jitter * w.chance()) / 1000.0;
	}
	g_in.push_back({cabinet, flags, number, due, std::vector<uint8_t>(data, data + len)});
	return true;
}

bool ready()
{
	std::lock_guard<std::mutex> g(g_lock);
	const double t = now();
	for (const End &e : g_ends) if (there(e, t)) return true;
	return false;
}
int generation() { std::lock_guard<std::mutex> g(g_lock); return g_generation; }

void listens(bool on)
{
	std::lock_guard<std::mutex> g(g_lock);
	if (g_listens == on) return;
	g_listens = on;
	g_next_hello = 0;
	// (switched off: said at once, so that nobody sends here any more)
	if (!on)
	{
		for (const End &e : g_ends) for (int i = 0; i < 2; i++) send(e, g_me, kHello | kBye, 0, nullptr, 0);
		g_in.clear();
	}
}

void tick()
{
	std::lock_guard<std::mutex> g(g_lock);
	const double t = now();
	g_thirds.erase(std::remove_if(g_thirds.begin(), g_thirds.end(), [&](const Third &o) { return t - o.heard > kGone; }), g_thirds.end());
	if (!g_listens || g_ends.empty() || t < g_next_hello) return;
	// (a host sends as soon as it knows where to: it answers each guest's hello, arrived())
	bool all = true;
	for (const End &e : g_ends) { all &= there(e, t); if (!g_host || there(e, t)) hello(e); }
	g_next_hello = t + (all ? 1.0 : 0.25);
}

bool say(uint8_t flags, uint16_t number, const uint8_t *frame, size_t n)
{
	std::lock_guard<std::mutex> g(g_lock);
	const double t = now();
	bool any = false;
	for (const End &e : g_ends)
	{
		// (a guest's goes to the host whatever the host's own switch says: it passes it on)
		if (!there(e, t) || (g_host && !e.listens)) continue;
		send(e, g_me, flags, number, frame, n);
		any = true;
	}
	return any;
}

void take(std::vector<Packet> &out)
{
	out.clear();
	std::lock_guard<std::mutex> g(g_lock);
	const double t = now();
	for (size_t i = 0; i < g_in.size();)
		if (g_in[i].due <= t) { out.push_back(std::move(g_in[i])); g_in.erase(g_in.begin() + ptrdiff_t(i)); }
		else i++;
}

std::vector<Other> others()
{
	std::lock_guard<std::mutex> g(g_lock);
	const double t = now();
	std::vector<Other> o;
	const auto add = [&](int cabinet, const std::string &name) {
		// (the name everyone has who has not chosen one)
		o.push_back({cabinet, name.empty() || name == "Room" || name == "Player" ? "Player " + std::to_string(cabinet) : name});
	};
	for (const End &e : g_ends) if (e.listens && there(e, t)) add(e.peer.cabinet, e.name);
	for (const Third &x : g_thirds) if (t - x.heard < kGone) add(x.cabinet, x.name);
	std::sort(o.begin(), o.end(), [](const Other &a, const Other &b) { return a.cabinet < b.cabinet; });
	return o;
}

}

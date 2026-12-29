#include "tunnel.h"
#include "room.h"

#include <algorithm>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <set>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

using seal::Key;

namespace {

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// an address of either kind: IPv4 as IPv6 writes it (::ffff:a.b.c.d), so one socket serves both
struct Addr
{
	uint8_t ip[16] = {};
	uint16_t port = 0;
	bool operator==(const Addr &o) const { return port == o.port && std::memcmp(ip, o.ip, 16) == 0; }
	bool v4() const { static const uint8_t p[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff}; return std::memcmp(ip, p, 12) == 0; }
	void set_v4(uint32_t a, uint16_t p) { std::memset(ip, 0, 10); ip[10] = ip[11] = 0xff; std::memcpy(ip + 12, &a, 4); port = p; }
};
std::string text_of(const Addr &a)
{
	char t[80] = {};
	if (a.v4()) { inet_ntop(AF_INET, a.ip + 12, t, sizeof t); return std::string(t) + ":" + std::to_string(a.port); }
	inet_ntop(AF_INET6, a.ip, t, sizeof t);
	return "[" + std::string(t) + "]:" + std::to_string(a.port);
}
bool parse(const std::string &s, Addr &a)
{
	const size_t colon = s.rfind(':');
	if (colon == std::string::npos || colon == 0 || s.size() > 60) return false;
	const int port = std::atoi(s.c_str() + colon + 1);
	if (port < 1 || port > 65535) return false;
	std::string h = s.substr(0, colon);
	if (h.front() == '[' && h.back() == ']')
	{
		if (inet_pton(AF_INET6, h.substr(1, h.size() - 2).c_str(), a.ip) != 1) return false;
		a.port = uint16_t(port);
		return true;
	}
	uint32_t v = 0;
	if (inet_pton(AF_INET, h.c_str(), &v) != 1) return false;
	a.set_v4(v, uint16_t(port));
	return true;
}
// An address the other side named may be sent to: not this PC itself, not everybody (they are its word alone).
// (low: a port below 1024 as well. What a host names to the one guest who chose its room may be one - its room port is
// the player's to set, and so all addresses of a room on port 80 were left out here, 27 December 2026: "none of the
// other side's 0 addresses was reached". A host does not send there for whoever asks.)
bool fair(const Addr &a, bool low)
{
	if (!a.port || (a.port < 1024 && !low)) return false;
	if (a.v4()) return a.ip[12] != 0 && a.ip[12] != 127 && a.ip[12] < 224 && a.ip[15] != 255;
	return (a.ip[0] & 0xe0) == 0x20 || (a.ip[0] & 0xfe) == 0xfc;   // (public, or a private network's own)
}

void nonblocking(SOCKET s) { u_long yes = 1; ioctlsocket(s, FIONBIO, &yes); }
// (Windows reports a datagram nobody took as an error of the next receive: SIO_UDP_CONNRESET turns that off)
void quiet_udp(SOCKET s)
{
#ifdef _WIN32
	BOOL off = FALSE;
	DWORD got = 0;
	WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, nullptr, 0, &got, nullptr, nullptr);
#else
	(void)s;
#endif
}
sockaddr_in here(int port)
{
	sockaddr_in a{};
	a.sin_family = AF_INET;
	a.sin_port = htons(u_short(port));
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	return a;
}

void put16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
uint16_t get16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }
void put32(uint8_t *p, uint32_t v) { seal::store(p, v); }
uint32_t get32(const uint8_t *p) { return seal::load(p); }

// ---- a TCP connection's pieces. The bytes are numbered from 0; the beginning and the end count as one each.
constexpr size_t kPiece = 1100;
constexpr uint32_t kAhead = 256 * 1024;   // bytes on their way before the program's own side has to wait
struct Piece { std::vector<uint8_t> data; uint8_t flags; double sent = 0; int tries = 0; bool there = false; };
enum : uint8_t { kFirst = 1, kEnd = 2 };
uint32_t extent(size_t n, uint8_t flags) { return uint32_t(n) + (flags & kFirst ? 1 : 0) + (flags & kEnd ? 1 : 0); }
struct Stream
{
	SOCKET sock = INVALID_SOCKET;
	bool connecting = false, local_over = false, end_sent = false, remote_over = false;
	double connect_next = 0, connect_until = 0;
	uint32_t next = 0;                     // the number of the next byte out
	std::map<uint32_t, Piece> out;         // not known to have arrived
	uint32_t want = 0;                     // the number of the next byte in
	std::map<uint32_t, Piece> early;       // arrived before their turn
	std::deque<uint8_t> in;                // for the program here
	bool ack = false;
};

struct Side
{
	uint32_t id = 0;
	Key to{}, from{};
	uint64_t count = 0, seen = 0;          // the number of each datagram, out and in (its nonce)
	std::bitset<1024> window;              // which of the last ones came: none is taken twice
	std::vector<Addr> addresses;
	Addr at;
	bool has_at = false, connected = false, lost = false;
	double born = 0, heard = 0, next_ask = 0;
	double rtt = 0.2, vary = 0.05;
	bool measured = false;
	std::map<uint32_t, Stream> streams;
	uint32_t last_stream = 0;
	std::set<uint32_t> over;               // (host) the connections that have ended: a late piece of one opens no new one
	SOCKET udp = INVALID_SOCKET;           // (host) this guest's own socket towards the room, so that the game tells them apart
};

constexpr uint8_t kMark = 0xA7;
constexpr size_t kHead = 13, kTag = 16;

}

struct Tunnel::Impl
{
	std::mutex lock;
	std::atomic<bool> stopping{false};
	int room_port = 0;
	SOCKET sock = INVALID_SOCKET;
	bool v6 = false;
	SOCKET listen = INVALID_SOCKET, udp = INVALID_SOCKET;   // (guest) for the programs on this PC
	sockaddr_in game{};                                     // (guest) where the game's datagrams come from
	bool has_game = false;
	std::vector<Addr> own;
	std::map<uint32_t, Side> peers;

	// ---- STUN (RFC 8489): what the outside sees of this socket
	struct Asked { Addr at; uint8_t id[12]; double next = 0; int tries = 0; bool answered = false; Addr told; };
	std::vector<Asked> stun;
	struct Names { std::mutex m; std::vector<Addr> found; int left = 0; };
	std::shared_ptr<Names> names = std::make_shared<Names>();
	double born = 0;

	int send_raw(const Addr &a, const uint8_t *d, size_t n)
	{
		if (v6)
		{
			sockaddr_in6 to{};
			to.sin6_family = AF_INET6;
			to.sin6_port = htons(a.port);
			std::memcpy(&to.sin6_addr, a.ip, 16);
			return int(sendto(sock, reinterpret_cast<const char *>(d), int(n), 0, reinterpret_cast<const sockaddr *>(&to), sizeof to));
		}
		if (!a.v4()) return -1;
		sockaddr_in to{};
		to.sin_family = AF_INET;
		to.sin_port = htons(a.port);
		std::memcpy(&to.sin_addr, a.ip + 12, 4);
		return int(sendto(sock, reinterpret_cast<const char *>(d), int(n), 0, reinterpret_cast<const sockaddr *>(&to), sizeof to));
	}
	// one sealed datagram: mark, the peer's number, the datagram's own number, tag, then what it holds
	void send(Side &p, const uint8_t *d, size_t n, const Addr *only = nullptr)
	{
		uint8_t b[1500], nonce[12] = {};
		if (n + kHead + kTag > sizeof b) return;
		b[0] = kMark;
		put32(b + 1, p.id);
		const uint64_t c = ++p.count;
		put32(b + 5, uint32_t(c)); put32(b + 9, uint32_t(c >> 32));
		std::memcpy(nonce, b + 5, 8);
		std::memcpy(b + kHead + kTag, d, n);
		seal::lock(b + kHead + kTag, n, b + kHead, p.to, nonce, b, kHead);
		if (only) send_raw(*only, b, n + kHead + kTag);
		else if (p.has_at) send_raw(p.at, b, n + kHead + kTag);
	}
	void ask(Side &p, double t, const Addr *only)
	{
		uint8_t b[9] = {'P'};
		const uint64_t us = uint64_t(t * 1e6);
		std::memcpy(b + 1, &us, 8);
		send(p, b, sizeof b, only);
	}
	void send_piece(Side &p, uint32_t id, uint32_t at, Piece &s, double t)
	{
		uint8_t b[10 + kPiece];
		b[0] = 'S';
		put32(b + 1, id); put32(b + 5, at);
		b[9] = s.flags;
		std::memcpy(b + 10, s.data.data(), s.data.size());
		send(p, b, 10 + s.data.size());
		s.sent = t;
		s.tries++;
	}
	void queue(Side &p, uint32_t id, Stream &s, const uint8_t *d, size_t n, uint8_t flags, double t)
	{
		Piece piece;
		piece.data.assign(d, d + n);
		piece.flags = uint8_t(flags | (s.next == 0 ? kFirst : 0));
		const uint32_t at = s.next;
		s.next += extent(n, piece.flags);
		send_piece(p, id, at, s.out.emplace(at, std::move(piece)).first->second, t);
	}
	void send_ack(Side &p, uint32_t id, uint32_t want, const std::map<uint32_t, Piece> *early)
	{
		uint8_t b[9 + 4 * 32];
		b[0] = 'K';
		put32(b + 1, id); put32(b + 5, want);
		size_t n = 9;
		if (early) for (const auto &e : *early) if (n + 4 <= sizeof b) { put32(b + n, e.first); n += 4; }
		send(p, b, n);
	}
	void close_local(Stream &s)
	{
		if (s.sock != INVALID_SOCKET) closesocket(s.sock);
		s.sock = INVALID_SOCKET;
		s.local_over = true;
		s.in.clear();
	}
	std::map<uint32_t, Stream>::iterator finish(Side &p, std::map<uint32_t, Stream>::iterator it)
	{
		if (room_port) { p.over.insert(it->first); if (p.over.size() > 500) p.over.erase(p.over.begin()); }
		return p.streams.erase(it);
	}
	void lose(Side &p)
	{
		for (auto &s : p.streams) close_local(s.second);
		p.streams.clear();
		if (p.udp != INVALID_SOCKET) closesocket(p.udp);
		p.udp = INVALID_SOCKET;
		p.connected = false;
		p.lost = true;
		if (!room_port)
		{
			// (nothing listens any more: the programs here see that the host is gone)
			if (listen != INVALID_SOCKET) closesocket(listen);
			if (udp != INVALID_SOCKET) closesocket(udp);
			listen = udp = INVALID_SOCKET;
		}
	}

	void received(Side &p, uint8_t *d, size_t n, double t)
	{
		if (n < 1) return;
		if (d[0] == 'P' && n == 9) { d[0] = 'O'; send(p, d, 9); }
		else if (d[0] == 'O' && n == 9)
		{
			uint64_t us;
			std::memcpy(&us, d + 1, 8);
			const double r = t - double(us) / 1e6;
			if (r >= 0 && r < 10)
			{
				if (!p.measured) { p.rtt = r; p.vary = r / 2; p.measured = true; }
				else { p.vary += (std::fabs(r - p.rtt) - p.vary) / 4; p.rtt += (r - p.rtt) / 8; }
			}
		}
		else if (d[0] == 'U' && n > 1)
		{
			if (room_port)
			{
				const sockaddr_in to = here(room_port);
				if (p.udp != INVALID_SOCKET) sendto(p.udp, reinterpret_cast<const char *>(d + 1), int(n - 1), 0, reinterpret_cast<const sockaddr *>(&to), sizeof to);
			}
			else if (has_game && udp != INVALID_SOCKET) sendto(udp, reinterpret_cast<const char *>(d + 1), int(n - 1), 0, reinterpret_cast<const sockaddr *>(&game), sizeof game);
		}
		else if (d[0] == 'S' && n >= 10)
		{
			const uint32_t id = get32(d + 1), at = get32(d + 5);
			const uint8_t flags = d[9];
			const uint32_t end = at + extent(n - 10, flags);
			auto it = p.streams.find(id);
			if (it == p.streams.end())
			{
				if (room_port ? p.over.count(id) || id + 500 < p.last_stream : id <= p.last_stream) { send_ack(p, id, end, nullptr); return; }   // (a connection that is over: only its sender does not know yet)
				if (!room_port || !(flags & kFirst) || p.streams.size() >= 8 || stopping) return;
				p.last_stream = std::max(p.last_stream, id);   // (two that open at once may come in the other order)
				Stream s;
				s.connecting = true;
				s.connect_until = t + 60.0;   // (between the waiting room and the game nothing listens for a while: tried again until then)
				it = p.streams.emplace(id, std::move(s)).first;
			}
			Stream &s = it->second;
			s.ack = true;
			if (int32_t(at - s.want) >= 0 && at - s.want < 2 * kAhead && s.early.size() < 1024 && !s.early.count(at))
			{
				Piece piece;
				piece.data.assign(d + 10, d + n);
				piece.flags = flags;
				s.early.emplace(at, std::move(piece));
			}
			while (!s.early.empty() && s.early.begin()->first == s.want)
			{
				Piece &e = s.early.begin()->second;
				if (!s.local_over) s.in.insert(s.in.end(), e.data.begin(), e.data.end());
				s.want += extent(e.data.size(), e.flags);
				if (e.flags & kEnd) s.remote_over = true;
				s.early.erase(s.early.begin());
			}
			if (s.in.size() > 1024 * 1024) close_local(s);
		}
		else if (d[0] == 'K' && n >= 9)
		{
			const auto it = p.streams.find(get32(d + 1));
			if (it == p.streams.end()) return;
			Stream &s = it->second;
			const uint32_t want = get32(d + 5);
			if (want > s.next) return;
			while (!s.out.empty() && s.out.begin()->first < want) s.out.erase(s.out.begin());
			double latest = 0;
			for (size_t i = 9; i + 4 <= n; i += 4)
				if (auto o = s.out.find(get32(d + i)); o != s.out.end()) { o->second.there = true; latest = std::max(latest, o->second.sent); }
			// what was sent before a piece that has arrived, and is not there itself, is lost: again at once
			if (latest > 0)
				for (auto &o : s.out) if (!o.second.there && o.second.sent < latest - 0.003 && t - o.second.sent > p.rtt * 0.8) send_piece(p, it->first, o.first, o.second, t);
		}
		else if (d[0] == 'B') { room::log("direct line: the other side has ended it"); lose(p); }
	}

	void datagram(const Addr &from, uint8_t *b, size_t n, double t)
	{
		if (n >= 20 && b[0] == 1 && b[1] == 1 && b[4] == 0x21 && b[5] == 0x12 && b[6] == 0xA4 && b[7] == 0x42)
		{
			for (Asked &a : stun)
				if (std::memcmp(b + 8, a.id, 12) == 0)
					for (size_t i = 20; i + 4 <= n;)
					{
						const size_t type = size_t(b[i] << 8 | b[i + 1]), len = size_t(b[i + 2] << 8 | b[i + 3]);
						if (type == 0x0020 && len >= 8 && i + 12 <= n && b[i + 5] == 1)
						{
							uint8_t ip[4];
							for (size_t k = 0; k < 4; k++) ip[k] = uint8_t(b[i + 8 + k] ^ b[4 + k]);
							uint32_t v;
							std::memcpy(&v, ip, 4);
							a.told.set_v4(v, uint16_t((b[i + 6] ^ b[4]) << 8 | (b[i + 7] ^ b[5])));
							if (!a.answered) room::log("direct line: the outside sees this PC's port as %d (%s)", a.told.port, a.told.port == port ? "the same as here" : "another than here");
							a.answered = true;
							a.tries = 0;
							a.next = t + 20.0;   // (asked again and again: the router keeps the port open)
						}
						i += 4 + ((len + 3) & ~size_t(3));
					}
			return;
		}
		if (n < kHead + kTag + 1 || b[0] != kMark) return;
		const auto it = peers.find(get32(b + 1));
		if (it == peers.end() || it->second.lost) return;
		Side &p = it->second;
		uint64_t c;
		std::memcpy(&c, b + 5, 8);
		if (c == 0 || (c <= p.seen && (p.seen - c >= 1024 || p.window[size_t(p.seen - c)]))) return;
		uint8_t nonce[12] = {};
		std::memcpy(nonce, b + 5, 8);
		if (!seal::unlock(b + kHead + kTag, n - kHead - kTag, b + kHead, p.from, nonce, b, kHead)) return;
		if (c > p.seen) { p.window = c - p.seen >= 1024 ? std::bitset<1024>() : p.window << size_t(c - p.seen); p.seen = c; }
		p.window[size_t(p.seen - c)] = true;
		// (the first way that works is kept; another one only when this one has gone quiet - a router with a new port)
		if (!p.has_at || (!(from == p.at) && t - p.heard > 2.0)) { p.at = from; p.has_at = true; }
		if (from == p.at) p.heard = t;
		if (!p.connected)
		{
			p.connected = true;
			p.next_ask = t;
			const bool lan = from.v4() && (from.ip[12] == 10 || (from.ip[12] == 192 && from.ip[13] == 168) || (from.ip[12] == 172 && from.ip[13] >= 16 && from.ip[13] < 32));
			room::log("direct line: connected after %.1f s (%s)", t - p.born, !from.v4() ? "IPv6" : lan ? "in the same network" : "through the routers");
			if (room_port)
			{
				p.udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
				sockaddr_in me = here(0);
				bind(p.udp, reinterpret_cast<const sockaddr *>(&me), sizeof me);
				nonblocking(p.udp);
				quiet_udp(p.udp);
			}
		}
		received(p, b + kHead + kTag, n - kHead - kTag, t);
	}

	void tick(double t)
	{
		// the STUN servers whose names have been found
		{
			std::lock_guard<std::mutex> g(names->m);
			for (const Addr &a : names->found)
			{
				Asked k;
				k.at = a;
				const Key r = seal::random_key();
				std::memcpy(k.id, r.data(), 12);
				stun.push_back(k);
			}
			names->found.clear();
		}
		for (Asked &a : stun)
			if (t >= a.next && (a.answered || a.tries < 8))
			{
				uint8_t q[20] = {0, 1, 0, 0, 0x21, 0x12, 0xA4, 0x42};
				std::memcpy(q + 8, a.id, 12);
				send_raw(a.at, q, sizeof q);
				a.tries++;
				a.next = t + (a.answered && a.tries > 5 ? 20.0 : 0.4);
			}
		for (auto &e : peers)
		{
			Side &p = e.second;
			if (p.lost) continue;
			const double quiet = t - (p.connected ? p.heard : p.born);
			if (quiet > (p.connected ? 20.0 : 15.0))
			{
				room::log(p.connected ? "direct line: nothing from the other side for 20 seconds - given up" : "direct line: none of the other side's %d addresses was reached", int(p.addresses.size()));
				lose(p);
				continue;
			}
			// asked once a second; every known address several times a second until one answers (and when it goes quiet)
			if (t >= p.next_ask)
			{
				const bool search = !p.connected || quiet > 2.5;
				if (search) for (const Addr &a : p.addresses) ask(p, t, &a);
				if (p.has_at) ask(p, t, nullptr);
				p.next_ask = t + (!search ? 1.0 : quiet < 4.0 ? 0.12 : 0.3);
			}
			if (!p.connected) continue;
			for (auto it = p.streams.begin(); it != p.streams.end();)
			{
				Stream &s = it->second;
				if (s.ack) { send_ack(p, it->first, s.want, &s.early); s.ack = false; }
				for (auto &o : s.out)
				{
					double wait = std::clamp(p.rtt + 4 * p.vary + 0.02, 0.05, 1.0);
					for (int i = 1; i < o.second.tries && wait < 2.0; i++) wait *= 1.5;
					if (!o.second.there && t - o.second.sent > wait) send_piece(p, it->first, o.first, o.second, t);
				}
				if (s.connecting && s.sock == INVALID_SOCKET && t >= s.connect_next)
				{
					if (t > s.connect_until || stopping) { s.connecting = false; s.local_over = true; }
					else
					{
						s.sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
						nonblocking(s.sock);
						const sockaddr_in to = here(room_port);
						connect(s.sock, reinterpret_cast<const sockaddr *>(&to), sizeof to);
						s.connect_next = t + 2.0;
					}
				}
				else if (s.connecting && s.sock != INVALID_SOCKET && t >= s.connect_next) { closesocket(s.sock); s.sock = INVALID_SOCKET; }
				if (s.local_over && !s.end_sent) { s.end_sent = true; queue(p, it->first, s, nullptr, 0, kEnd, t); }
				if (s.remote_over && (s.in.empty() || s.connecting)) { close_local(s); it = finish(p, it); continue; }
				if (s.end_sent && s.out.empty()) { it = finish(p, it); continue; }
				++it;
			}
		}
	}

	// ---- the thread: everything that arrives, on either side
	int port = 0;
	void run()
	{
		std::vector<uint8_t> buf(65536);
		double stop_at = 0;
		for (;;)
		{
			fd_set r, w, x;
			FD_ZERO(&r); FD_ZERO(&w); FD_ZERO(&x);
			{
				std::lock_guard<std::mutex> g(lock);
				FD_SET(sock, &r);
				if (listen != INVALID_SOCKET) FD_SET(listen, &r);
				if (udp != INVALID_SOCKET) FD_SET(udp, &r);
				for (auto &e : peers)
				{
					if (e.second.udp != INVALID_SOCKET) FD_SET(e.second.udp, &r);
					for (auto &se : e.second.streams)
					{
						Stream &s = se.second;
						if (s.sock == INVALID_SOCKET) continue;
						if (s.connecting) { FD_SET(s.sock, &w); FD_SET(s.sock, &x); continue; }
						if (!s.local_over && s.next - (s.out.empty() ? s.next : s.out.begin()->first) < kAhead) FD_SET(s.sock, &r);
						if (!s.in.empty()) FD_SET(s.sock, &w);
					}
				}
			}
			timeval tv{0, 10000};
			if (select(FD_SETSIZE, &r, &w, &x, &tv) < 0) { FD_ZERO(&r); FD_ZERO(&w); FD_ZERO(&x); Sleep(5); }

			std::lock_guard<std::mutex> g(lock);
			const double t = now();
			if (FD_ISSET(sock, &r))
				for (int i = 0; i < 256; i++)
				{
					sockaddr_storage f{};
					int len = sizeof f;
					const int n = recvfrom(sock, reinterpret_cast<char *>(buf.data()), buf.size(), 0, reinterpret_cast<sockaddr *>(&f), &len);
					if (n < 0) break;
					Addr from;
					if (f.ss_family == AF_INET6) { const auto *a = reinterpret_cast<const sockaddr_in6 *>(&f); std::memcpy(from.ip, &a->sin6_addr, 16); from.port = ntohs(a->sin6_port); }
					else { const auto *a = reinterpret_cast<const sockaddr_in *>(&f); from.set_v4(a->sin_addr.s_addr, ntohs(a->sin_port)); }
					datagram(from, buf.data(), size_t(n), t);
				}
			// (guest) the programs of this PC: a new connection, the game's datagrams
			if (listen != INVALID_SOCKET && FD_ISSET(listen, &r))
			{
				const SOCKET s = accept(listen, nullptr, nullptr);
				if (s != INVALID_SOCKET)
				{
					Side *host = nullptr;
					for (auto &e : peers) if (e.second.connected) host = &e.second;
					if (!host || stopping) closesocket(s);
					else
					{
						nonblocking(s);
						BOOL yes = TRUE;
						setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&yes), sizeof yes);
						Stream n;
						n.sock = s;
						const uint32_t id = ++host->last_stream;
						queue(*host, id, host->streams.emplace(id, std::move(n)).first->second, nullptr, 0, 0, t);   // (an empty first piece: the host's end connects)
					}
				}
			}
			if (udp != INVALID_SOCKET && FD_ISSET(udp, &r))
				for (int i = 0; i < 64; i++)
				{
					sockaddr_in f{};
					int len = sizeof f;
					const int n = recvfrom(udp, reinterpret_cast<char *>(buf.data()) + 1, 1400, 0, reinterpret_cast<sockaddr *>(&f), &len);
					if (n < 0) break;
					game = f;
					has_game = true;
					buf[0] = 'U';
					for (auto &e : peers) if (e.second.connected) send(e.second, buf.data(), size_t(n) + 1);
				}
			for (auto &e : peers)
			{
				Side &p = e.second;
				if (p.udp != INVALID_SOCKET && FD_ISSET(p.udp, &r))
					for (int i = 0; i < 64; i++)
					{
						const int n = int(recv(p.udp, reinterpret_cast<char *>(buf.data()) + 1, 1400, 0));
						if (n < 0) break;
						buf[0] = 'U';
						send(p, buf.data(), size_t(n) + 1);
					}
				for (auto &se : p.streams)
				{
					Stream &s = se.second;
					if (s.sock == INVALID_SOCKET) continue;
					if (s.connecting)
					{
						int code = 0, len = sizeof code;
						const bool w_set = FD_ISSET(s.sock, &w) != 0, x_set = FD_ISSET(s.sock, &x) != 0;
						if (!w_set && !x_set) continue;
						getsockopt(s.sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&code), &len);
						if (code || x_set) { closesocket(s.sock); s.sock = INVALID_SOCKET; s.connect_next = t + 0.3; continue; }
						s.connecting = false;
						BOOL yes = TRUE;
						setsockopt(s.sock, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&yes), sizeof yes);
					}
					if (!s.in.empty())
					{
						while (!s.in.empty())
						{
							const size_t n = std::min<size_t>(s.in.size(), 16384);
							std::copy(s.in.begin(), s.in.begin() + std::ptrdiff_t(n), buf.begin());
							const int k = int(::send(s.sock, reinterpret_cast<const char *>(buf.data()), int(n), 0));
							if (k <= 0) { if (k < 0 && WSAGetLastError() != WSAEWOULDBLOCK) close_local(s); break; }
							s.in.erase(s.in.begin(), s.in.begin() + k);
						}
						if (s.sock == INVALID_SOCKET) continue;
					}
					if (FD_ISSET(s.sock, &r) && !s.local_over)
						for (int i = 0; i < 64; i++)
						{
							const int n = int(recv(s.sock, reinterpret_cast<char *>(buf.data()), int(kPiece), 0));
							if (n > 0) { queue(p, se.first, s, buf.data(), size_t(n), 0, t); continue; }
							if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK) s.local_over = true;   // (the program here has closed it)
							break;
						}
				}
			}
			tick(t);
			if (stopping)
			{
				if (stop_at == 0) stop_at = t;
				bool under_way = t - stop_at < 0.1;
				for (auto &e : peers) if (e.second.connected) for (auto &s : e.second.streams) under_way |= !s.second.out.empty();
				if (under_way && t - stop_at < 1.0) continue;
				const uint8_t bye = 'B';
				for (int i = 0; i < 3; i++) for (auto &e : peers) if (e.second.connected) send(e.second, &bye, 1);
				for (auto &e : peers) if (!e.second.lost) lose(e.second);
				break;
			}
		}
	}
};

namespace {
// (the public servers of two providers: the outside port is the same for both unless the router is a strict one)
std::vector<std::string> stun_servers()
{
	if (const char *t = std::getenv("CRUISN_STUN"); t && *t)   // (testing: servers of the test's own, "ip:port,ip:port")
	{
		std::vector<std::string> v;
		std::string s = t;
		for (size_t a = 0; a <= s.size();) { const size_t b = std::min(s.find(',', a), s.size()); v.push_back(s.substr(a, b - a)); a = b + 1; }
		return v;
	}
	return {"stun.cloudflare.com:3478", "stun.l.google.com:19302"};
}
struct Wsa { Wsa() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); } } g_wsa;   // (kept for the program's life)
}

Tunnel::Tunnel() = default;
Tunnel::~Tunnel() { stop(); }

bool Tunnel::start(int room_port, std::string &error)
{
	stop();
	m = std::make_unique<Impl>();
	m->room_port = room_port;
	m->born = now();
	// one socket for both kinds of addresses, where the PC has IPv6. The host's port is the one after the room's when it is
	// free: the same every time, for a router that keeps it open
	m->sock = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
	if (m->sock != INVALID_SOCKET)
	{
		int off = 0;
		m->v6 = setsockopt(m->sock, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char *>(&off), sizeof off) == 0;
		if (!m->v6) closesocket(m->sock);
	}
	if (!m->v6) m->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	bool bound = false;
	for (int i = 0; i < 9 && !bound && m->sock != INVALID_SOCKET; i++)
	{
		// (a room's port below 1024: the line's is above, which is where a guest of before 0.8.1 looks at all)
		const int port = room_port && i < 8 ? room_port + 1 + i + (room_port < 1023 ? 20000 : 0) : 0;
		if (port > 65535) continue;
		if (m->v6) { sockaddr_in6 a{}; a.sin6_family = AF_INET6; a.sin6_port = htons(u_short(port)); if (room::local_only()) inet_pton(AF_INET6, "::ffff:127.0.0.1", &a.sin6_addr); bound = bind(m->sock, reinterpret_cast<const sockaddr *>(&a), sizeof a) == 0; }
		else { sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(u_short(port)); if (room::local_only()) a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); bound = bind(m->sock, reinterpret_cast<const sockaddr *>(&a), sizeof a) == 0; }
	}
	if (!bound) { error = "no network socket (" + room::wsa_text(WSAGetLastError()) + ")"; if (m->sock != INVALID_SOCKET) closesocket(m->sock); m.reset(); return false; }
	nonblocking(m->sock);
	quiet_udp(m->sock);
	{
		sockaddr_storage a{};
		int len = sizeof a;
		getsockname(m->sock, reinterpret_cast<sockaddr *>(&a), &len);
		m_port = m->port = ntohs(m->v6 ? reinterpret_cast<const sockaddr_in6 *>(&a)->sin6_port : reinterpret_cast<const sockaddr_in *>(&a)->sin_port);
	}
	m_local_port = 0;
	if (!room_port)
	{
		// TCP and UDP on the same port of this PC alone. The system picks it for the one and for the other by turns: it hands
		// out neighbours, and Windows keeps whole ranges of one kind back (Hyper-V, WSL: some hundred in a row for UDP alone) -
		// thirty TCP ports ran through such a range, 27 December 2026
		for (int i = 0; i < 30 && !m_local_port; i++)
		{
			m->listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
			m->udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			sockaddr_in a = here(0);
			int len = sizeof a;
			const SOCKET first = i & 1 ? m->udp : m->listen, second = i & 1 ? m->listen : m->udp;
			if (bind(first, reinterpret_cast<const sockaddr *>(&a), sizeof a) == 0 && getsockname(first, reinterpret_cast<sockaddr *>(&a), &len) == 0 &&
			    bind(second, reinterpret_cast<const sockaddr *>(&a), sizeof a) == 0 && ::listen(m->listen, 8) == 0)
				m_local_port = ntohs(a.sin_port);
			else { closesocket(m->listen); closesocket(m->udp); }
		}
		if (!m_local_port) { error = "no free port on this PC"; closesocket(m->sock); m.reset(); return false; }
		nonblocking(m->listen);
		nonblocking(m->udp);
		quiet_udp(m->udp);
	}
	// this PC's addresses in its own network, and its public IPv6 one
	for (const std::string &ip : room::local_ips())
		if (uint32_t v = 0; inet_pton(AF_INET, ip.c_str(), &v) == 1) { Addr a; a.set_v4(v, uint16_t(m_port)); if (m->own.size() < 4) m->own.push_back(a); }
	if (m->v6)
	{
		// (the address the system would send from towards the internet; nothing is sent)
		const SOCKET s = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
		sockaddr_in6 to{}, me{};
		to.sin6_family = AF_INET6;
		to.sin6_port = htons(53);
		inet_pton(AF_INET6, "2001:4860:4860::8888", &to.sin6_addr);
		int len = sizeof me;
		if (s != INVALID_SOCKET && connect(s, reinterpret_cast<const sockaddr *>(&to), sizeof to) == 0 && getsockname(s, reinterpret_cast<sockaddr *>(&me), &len) == 0)
		{
			Addr a;
			std::memcpy(a.ip, &me.sin6_addr, 16);
			a.port = uint16_t(m_port);
			if ((a.ip[0] & 0xe0) == 0x20) m->own.push_back(a);
		}
		if (s != INVALID_SOCKET) closesocket(s);
	}
	// (the servers' names are looked up beside: that can take seconds)
	const std::vector<std::string> servers = stun_servers();
	m->names->left = int(servers.size());
	for (const std::string &s : servers)
		std::thread([names = m->names, s] {
			const size_t colon = s.rfind(':');
			addrinfo hints{}, *res = nullptr;
			hints.ai_family = AF_INET;
			hints.ai_socktype = SOCK_DGRAM;
			const bool ok = colon != std::string::npos && getaddrinfo(s.substr(0, colon).c_str(), s.c_str() + colon + 1, &hints, &res) == 0 && res;
			std::lock_guard<std::mutex> g(names->m);
			if (ok) { const auto *a = reinterpret_cast<const sockaddr_in *>(res->ai_addr); Addr k; k.set_v4(a->sin_addr.s_addr, ntohs(a->sin_port)); names->found.push_back(k); }
			if (res) freeaddrinfo(res);
			names->left--;
		}).detach();
	m_thread = std::thread([this] { m->run(); });
	return true;
}

void Tunnel::stop()
{
	if (!m_thread.joinable()) return;
	m->stopping = true;
	m_thread.join();
	closesocket(m->sock);
	if (m->listen != INVALID_SOCKET) closesocket(m->listen);
	if (m->udp != INVALID_SOCKET) closesocket(m->udp);
	m.reset();
	m_port = m_local_port = 0;
}

std::vector<std::string> Tunnel::addresses()
{
	std::vector<std::string> v;
	if (!m) return v;
	std::lock_guard<std::mutex> g(m->lock);
	std::vector<Addr> all = m->own;
	for (const Impl::Asked &a : m->stun) if (a.answered) all.push_back(a.told);
	for (const Addr &a : all) { const std::string s = text_of(a); if (std::find(v.begin(), v.end(), s) == v.end() && v.size() < 8) v.push_back(s); }
	return v;
}

bool Tunnel::asked()
{
	if (!m) return true;
	std::lock_guard<std::mutex> g(m->lock);
	const double t = now() - m->born;
	size_t answered = 0;
	for (const Impl::Asked &a : m->stun) answered += a.answered;
	return answered >= 2 || (answered && t > 1.5) || t > 3.5;
}

bool Tunnel::strict_router()
{
	if (!m) return false;
	std::lock_guard<std::mutex> g(m->lock);
	const Impl::Asked *first = nullptr;
	for (const Impl::Asked &a : m->stun)
	{
		if (!a.answered) continue;
		if (first && !(a.told == first->told)) return true;
		first = &a;
	}
	return false;
}

void Tunnel::add_address(const std::string &s)
{
	Addr a;
	if (!m || !parse(s, a)) return;
	std::lock_guard<std::mutex> g(m->lock);
	if (std::find(m->own.begin(), m->own.end(), a) == m->own.end()) m->own.push_back(a);
}

int Tunnel::add_peer(uint32_t id, const Key &to, const Key &from, const std::vector<std::string> &addresses)
{
	if (!m) return 0;
	std::lock_guard<std::mutex> g(m->lock);
	for (auto it = m->peers.begin(); it != m->peers.end();) it = it->second.lost && it->first != id ? m->peers.erase(it) : std::next(it);
	if (auto it = m->peers.find(id); it != m->peers.end()) { m->lose(it->second); m->peers.erase(it); }
	Side p;
	p.id = id;
	p.to = to;
	p.from = from;
	p.born = now();
	std::string ports;
	for (const std::string &s : addresses)
	{
		Addr a;
		if (p.addresses.size() < 8 && parse(s, a) && fair(a, !m->room_port)) p.addresses.push_back(a);
		if (ports.size() < 60) ports += (ports.empty() ? "" : ", ") + (parse(s, a) ? std::to_string(a.port) : std::string("not an address"));
	}
	const int usable = int(p.addresses.size());
	room::log("direct line: the other side has told %d addresses, %d of them can be tried (ports %s)", int(addresses.size()), usable, ports.c_str());
	m->peers.emplace(id, std::move(p));
	return usable;
}

Tunnel::Peer Tunnel::peer(uint32_t id)
{
	if (!m) return Peer::None;
	std::lock_guard<std::mutex> g(m->lock);
	const auto it = m->peers.find(id);
	return it == m->peers.end() ? Peer::None : it->second.lost ? Peer::Lost : it->second.connected ? Peer::Connected : Peer::Trying;
}

int Tunnel::connected()
{
	if (!m) return 0;
	std::lock_guard<std::mutex> g(m->lock);
	int n = 0;
	for (const auto &e : m->peers) n += e.second.connected;
	return n;
}

#include "waitroom.h"

#include "room.h"
#include "voice.h"
#include "../../assets/version.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

namespace {
double now_seconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string plain(const std::string &s)
{
	std::string o;
	for (char c : s) if (c >= 32 && c < 127 && c != '|' && c != ':' && o.size() < 24) o += c;
	return o.empty() ? std::string("Player") : o;
}
std::vector<std::string> split(const std::string &s, char c)
{
	std::vector<std::string> out;
	size_t a = 0;
	for (size_t i = 0; i <= s.size(); i++)
		if (i == s.size() || s[i] == c) { out.push_back(s.substr(a, i - a)); a = i + 1; }
	return out;
}
void prepare(SOCKET s)
{
	u_long nb = 1;
	ioctlsocket(s, FIONBIO, &nb);
	BOOL yes = TRUE;
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&yes), sizeof yes);
}
bool send_line(SOCKET s, const std::string &line)
{
	// (a line is short and the socket's buffer empty: it goes at once or the connection is gone)
	const std::string l = line + "\n";
	return send(s, l.data(), int(l.size()), 0) == int(l.size());
}
// reads what has come; false when the other side is gone
bool read_into(SOCKET s, std::string &in)
{
	for (;;)
	{
		char buf[512];
		const int r = recv(s, buf, sizeof buf, 0);
		if (r > 0) { in.append(buf, size_t(r)); if (in.size() > 8192) return false; continue; }
		return r != 0 && WSAGetLastError() == WSAEWOULDBLOCK;
	}
}
bool take_line(std::string &in, std::string &line)
{
	const size_t n = in.find('\n');
	if (n == std::string::npos) return false;
	line = in.substr(0, n);
	in.erase(0, n + 1);
	return true;
}
}

WaitRoom::~WaitRoom() { close(); }

bool WaitRoom::open(int port, const std::string &game, const std::string &name, int most, bool upnp, std::string &error, const std::string &version)
{
	close();
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { error = "no network"; return false; }
	m_wsa = true;
	chat::clear();
	const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	BOOL yes = TRUE;
	sockaddr_in a{};
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(room::local_only() ? INADDR_LOOPBACK : INADDR_ANY);
	a.sin_port = htons(u_short(port));
	u_long nb = 1;
	if (s == INVALID_SOCKET || setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&yes), sizeof yes) != 0 ||
	    bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || listen(s, 4) != 0 || ioctlsocket(s, FIONBIO, &nb) != 0)
	{
		const int code = WSAGetLastError();
		error = "port " + std::to_string(port) + " cannot be opened (in use?)";
		room::log("waiting room: NOT opened - TCP port %d cannot be listened on: %s", port, room::wsa_text(code).c_str());
		if (s != INVALID_SOCKET) closesocket(s);
		WSACleanup(); m_wsa = false;
		return false;
	}
	m_listen = uintptr_t(s);
	const SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);   // (the question that looks for rooms on the local network)
	if (u != INVALID_SOCKET)
	{
		setsockopt(u, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&yes), sizeof yes);
		if (bind(u, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0 && ioctlsocket(u, FIONBIO, &nb) == 0) { m_udp = uintptr_t(u); open_datagrams(); } else closesocket(u);
	}
	m_mode = 1;
	m_port = port; m_game = game; m_name = plain(name); m_most = std::clamp(most, 2, 4);
	m_version = version.empty() ? std::string() : plain(version);
	m_cabinet = 1;
	m_started = false;
	m_note.clear();
	m_code.clear();
	m_router_done = false;
	m_router_open = false;
	{
		std::string all;
		for (const std::string &ip : room::local_ips()) all += (all.empty() ? "" : ", ") + ip;
		room::log("waiting room: opened for %s%s%s (up to %d cabinets) on TCP port %d, host \"%s\", MidV Recomp %s; this PC's addresses: %s; found on the local network: %s",
		          game.c_str(), m_version.empty() ? "" : ", revision ", m_version.c_str(), m_most, port, m_name.c_str(), MIDV_VERSION_TEXT, all.empty() ? "none" : all.c_str(), m_udp != ~uintptr_t(0) ? "yes" : "no (UDP port not free)");
	}
	if (upnp)
		m_router = std::thread([this, port]() {
			std::string ext, err;
			m_router_open = room::upnp_open(port, ext, err);
			m_router_code = m_router_open ? room::invite_encode(ext, port) : std::string();
			m_router_note = m_router_open ? std::string() : "Players elsewhere cannot join: " + err + ".";
			m_router_done = true;
		});
	roster();
	return true;
}

bool WaitRoom::join(const std::string &address, int port, const std::string &name, std::string &error, int wait_ms, bool quiet)
{
	close();
	m_quiet = quiet;
	if (!quiet) m_host_in_game = false;
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { error = "no network"; return false; }
	m_wsa = true;
	addrinfo hints{}, *res = nullptr;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	bool ok = false;
	int code = -1;   // (-1: the address itself is not known)
	if (!quiet) room::log("waiting room: joining %s:%d as \"%s\" (this PC: %s)", address.c_str(), port, plain(name).c_str(), room::local_ip().c_str());
	if (getaddrinfo(address.c_str(), std::to_string(port).c_str(), &hints, &res) == 0 && res)
	{
		const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (s != INVALID_SOCKET)
		{
			prepare(s);
			connect(s, res->ai_addr, int(res->ai_addrlen));
			fd_set w, e;
			FD_ZERO(&w); FD_SET(s, &w);
			FD_ZERO(&e); FD_SET(s, &e);
			timeval tv{wait_ms / 1000, (wait_ms % 1000) * 1000};
			code = WSAETIMEDOUT;
			if (select(0, nullptr, &w, &e, &tv) >= 1)
			{
				if (FD_ISSET(s, &w)) { m_sock = uintptr_t(s); ok = true; }
				else { int len = sizeof code; getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&code), &len); }
			}
			if (!ok) closesocket(s);
		}
		freeaddrinfo(res);
	}
	if (!ok)
	{
		const std::string at = address + ":" + std::to_string(port);
		error = code == -1 ? "the address " + address + " is not known"
		      : code == WSAECONNREFUSED ? "the PC at " + at + " answers, but no room is open there (the host has to open the room first)"
		      : code == WSAETIMEDOUT ? "no answer from " + at + " (the room is not open, or the host's router or firewall does not let the port through)"
		      : "no room answers at " + at + " (error " + std::to_string(code) + ")";
		if (!quiet) room::log("waiting room: NOT joined - %s", code == -1 ? "the address is not known (name not resolved)" : room::wsa_text(code).c_str());
		WSACleanup(); m_wsa = false;
		return false;
	}
	m_mode = 2;
	m_watch.start(m_sock);
	m_address = address; m_port = port; m_name = plain(name);
	m_cabinet = 0;
	m_started = false;
	m_members.clear();
	m_in.clear();
	m_version.clear();
	m_other_release.clear();
	m_roms_told.clear();
	m_note = "Connected. Waiting for the host's list...";
	if (!quiet) room::log("waiting room: connected to %s:%d, waiting for the host's list", address.c_str(), port);
	// (the name, then this launcher's release: a host from before reads the name only)
	// (and that it has the chat: the host answers "CHATS" when it has it too)
	// (and the voice chat: its answer to that is "VOICES" with this launcher's key)
	m_chat = false;
	m_voice = 0;
	chat::clear();
	send_line(SOCKET(m_sock), "HELLO|" + m_name + "|" MIDV_VERSION_TEXT "|chat|voice");
	return true;
}

void WaitRoom::close(bool keep_port)
{
	if (m_mode) room::log("waiting room: %s%s", m_mode == 1 ? "closed by this host" : "left", m_started ? " (the game starts)" : "");
	if (m_router.joinable()) m_router.join();
	if (m_mode == 1 && m_router_open && !keep_port) room::upnp_close(m_port);
	m_router_open = false;
	m_watch.stop();
	voice::off(voice::Way::Room);
	m_datagrams.stop();
	m_voice = 0;
	for (Guest &g : m_guests) closesocket(SOCKET(g.sock));
	m_guests.clear();
	for (uintptr_t *s : {&m_listen, &m_udp, &m_sock})
	{
		if (*s != ~uintptr_t(0)) closesocket(SOCKET(*s));
		*s = ~uintptr_t(0);
	}
	if (m_wsa) { WSACleanup(); m_wsa = false; }
	m_mode = 0;
	m_line_only = false;
	m_members.clear();
	m_in.clear();
	if (m_note.rfind("In the room.", 0) == 0 || m_note.rfind("Connected.", 0) == 0) m_note.clear();   // (no longer so)
	chat::way(chat::Way::Room, false);
}

bool WaitRoom::can_chat() const
{
	if (m_mode == 2) return m_chat && m_cabinet;
	for (const Guest &g : m_guests) if (g.chat) return true;
	return false;
}

void WaitRoom::open_datagrams()
{
	// (Windows reports a datagram nobody took as an error of the next read: not wanted)
	BOOL off = FALSE;
	DWORD got = 0;
	WSAIoctl(SOCKET(m_udp), _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof off, nullptr, 0, &got, nullptr, nullptr);
	m_datagrams.start(m_udp);
}

// who is there for the voice chat, and where: a guest knows the host's address, the host learns each guest's
void WaitRoom::voice_line()
{
	if (m_udp == ~uintptr_t(0)) return;
	std::vector<voice::Peer> peers;
	if (m_mode == 1) { for (const Guest &g : m_guests) if (g.voice) peers.push_back({g.voice, g.cabinet, 0, 0}); }
	else if (m_voice && m_cabinet)
	{
		sockaddr_in to{};
		int len = sizeof to;
		if (getpeername(SOCKET(m_sock), reinterpret_cast<sockaddr *>(&to), &len) == 0) peers.push_back({m_voice, 1, to.sin_addr.s_addr, to.sin_port});
	}
	voice::line(voice::Way::Room, m_udp, m_mode == 1, m_cabinet, m_name, peers);
}

void WaitRoom::roster()
{
	m_members.clear();
	m_members.push_back({1, m_name});
	for (const Guest &g : m_guests) m_members.push_back({g.cabinet, g.name, g.ping_ms, g.release == MIDV_VERSION_TEXT ? std::string() : g.release, g.no_roms});
	std::sort(m_members.begin(), m_members.end(), [](const Member &a, const Member &b) { return a.cabinet < b.cabinet; });
	m_changed = true;
}

void WaitRoom::tell_all()
{
	std::string list, pings = "PINGS";
	for (const Member &m : m_members) list += "|" + std::to_string(m.cabinet) + ":" + m.name;
	for (const Guest &g : m_guests) pings += "|" + std::to_string(g.cabinet) + ":" + std::to_string(g.ping_ms);
	for (size_t i = 0; i < m_guests.size();)
	{
		// (VERSION: the game's revision this host plays and its release of MidV Recomp - a launcher from before leaves the line out)
		if (send_line(SOCKET(m_guests[i].sock), "ROSTER|" + m_game + "|" + std::to_string(m_guests[i].cabinet) + list) && send_line(SOCKET(m_guests[i].sock), pings) &&
		    send_line(SOCKET(m_guests[i].sock), "VERSION|" + m_version + "|" MIDV_VERSION_TEXT)) { i++; continue; }
		room::log("waiting room: cabinet %d (\"%s\") is gone - the list could not be sent: %s", m_guests[i].cabinet, m_guests[i].name.c_str(), room::wsa_text(WSAGetLastError()).c_str());
		closesocket(SOCKET(m_guests[i].sock));
		m_guests.erase(m_guests.begin() + ptrdiff_t(i));
		roster();
		list.clear();
		for (const Member &m : m_members) list += "|" + std::to_string(m.cabinet) + ":" + m.name;
	}
	m_told = now_seconds();
	m_changed = false;
}

void WaitRoom::poll()
{
	// the chat: what this player has written goes to the host, or from the host to everyone
	chat::way(chat::Way::Room, can_chat(), m_name);
	for (std::string text; chat::take(chat::Way::Room, text);)
	{
		if (m_mode == 2) send_line(SOCKET(m_sock), "CHAT|" + text);
		else for (Guest &g : m_guests) if (g.chat) send_line(SOCKET(g.sock), "CHAT|" + m_name + "|" + text);
	}
	if (m_mode == 1)
	{
		if (m_router_done && m_router.joinable())
		{
			m_router.join(); m_note = m_router_note; m_code = m_router_code;
			if (!m_code.empty()) room::log("waiting room: invite code %s", m_code.c_str());
		}
		// rooms looked for on the local network
		std::vector<DatagramReader::Datagram> asked;
		m_datagrams.take(asked);
		for (const DatagramReader::Datagram &q : asked)
			if (!m_line_only && q.bytes.size() == std::strlen(room::kLanQuestion) && std::memcmp(q.bytes.data(), room::kLanQuestion, q.bytes.size()) == 0)
			{
				sockaddr_in from{};
				from.sin_family = AF_INET;
				from.sin_addr.s_addr = q.ip;
				from.sin_port = q.port;
				const std::string a = room::lan_answer(m_game, m_port, m_most, int(m_members.size()), m_name);
				sendto(SOCKET(m_udp), a.data(), int(a.size()), 0, reinterpret_cast<sockaddr *>(&from), sizeof from);
			}
		for (;;)
		{
			sockaddr_in from{};
			int flen = sizeof from;
			const SOCKET s = accept(SOCKET(m_listen), reinterpret_cast<sockaddr *>(&from), &flen);
			if (s == INVALID_SOCKET) break;
			prepare(s);
			char who[64] = "?";
			inet_ntop(AF_INET, &from.sin_addr, who, sizeof who);
			if (m_line_only && ntohl(from.sin_addr.s_addr) != INADDR_LOOPBACK) { room::log("waiting room: %s turned away - a private room, in only with its password", who); closesocket(s); continue; }
			int cabinet = 0;
			for (int c = 2; c <= m_most && !cabinet; c++)
			{
				bool taken = false;
				for (const Guest &g : m_guests) taken |= g.cabinet == c;
				if (!taken) cabinet = c;
			}
			if (!cabinet) { room::log("waiting room: %s turned away - the room is full", who); send_line(s, "FULL"); closesocket(s); continue; }
			room::log("waiting room: %s has connected, cabinet %d", who, cabinet);
			m_guests.push_back({uintptr_t(s), "", "Player", cabinet});
			m_guests.back().watch = std::make_shared<ArrivalWatch>();
			m_guests.back().watch->start(uintptr_t(s));
			roster();
		}
		for (size_t i = 0; i < m_guests.size();)
		{
			Guest &g = m_guests[i];
			const double arrived = g.watch ? g.watch->begin() : 0;   // (when the first of what is read now arrived, 0 not known)
			const bool there = read_into(SOCKET(g.sock), g.in);
			if (g.watch) g.watch->end();
			std::string line;
			bool first = true;
			while (take_line(g.in, line))
			{
				const std::vector<std::string> f = split(line, '|');
				const bool was_first = first;
				first = false;
				if (f.size() >= 2 && f[0] == "HELLO")
				{
					g.name = plain(f[1]);
					g.release = f.size() >= 3 ? plain(f[2]) : std::string("before 0.6.1");
					g.chat = f.size() >= 4 && f[3] == "chat";
					if (g.chat) send_line(SOCKET(g.sock), "CHATS");
					g.voice = f.size() >= 5 && f[4] == "voice" && m_udp != ~uintptr_t(0) ? voice::new_key() : 0;
					if (g.voice) send_line(SOCKET(g.sock), "VOICES|" + std::to_string(g.voice));
					roster();
					room::log("waiting room: cabinet %d is \"%s\", MidV Recomp %s", g.cabinet, g.name.c_str(), g.release.c_str());
				}
				else if (f.size() >= 2 && f[0] == "CHAT")
				{
					const std::string text = chat::clean(f[1]);
					if (text.empty() || !g.limit.ok()) continue;
					chat::add(g.name, text);
					for (Guest &o : m_guests) if (&o != &g && o.chat) send_line(SOCKET(o.sock), "CHAT|" + g.name + "|" + text);
				}
				else if (f.size() >= 3 && f[0] == "ROMS")
				{
					if (f[1] != m_game || g.no_roms == (f[2] == "0")) continue;
					g.no_roms = f[2] == "0";
					roster();
					room::log("waiting room: cabinet %d (\"%s\") %s", g.cabinet, g.name.c_str(), g.no_roms ? "has no ROM set for this game" : "has the game's ROM set");
				}
				else if (f.size() >= 2 && f[0] == "PONG" && std::atoi(f[1].c_str()) == g.ping_n && g.ping_sent > 0)
				{
					// (the shortest of the last eight: each side looks at its connection once a picture of its launcher)
					// (exact when the answer's arrival is known and the guest says how long the question lay there)
					double s = now_seconds() - g.ping_sent;
					if (was_first && arrived != 0 && f.size() >= 3) s = arrived - g.ping_sent - double(std::atoi(f[2].c_str())) / 1e6;
					g.ping_last[g.ping_n & 7] = std::max(1, int(s * 1000.0 + 0.5));
					const int before = g.ping_ms;
					g.ping_ms = -1;
					for (const int v : g.ping_last) if (v >= 0 && (g.ping_ms < 0 || v < g.ping_ms)) g.ping_ms = v;
					for (Member &m : m_members) if (m.cabinet == g.cabinet) m.ping_ms = g.ping_ms;
					if (before < 0) room::log("waiting room: cabinet %d (\"%s\") answers, ping %d ms", g.cabinet, g.name.c_str(), g.ping_ms);
					g.ping_sent = 0;
					g.ping_next = now_seconds() + 1.0;
				}
			}
			if (there && (g.ping_sent == 0 ? now_seconds() >= g.ping_next : now_seconds() - g.ping_sent >= 3.0))
			{
				// (a second after the last answer; unanswered, again after three)
				g.ping_n++;
				g.ping_sent = now_seconds();
				send_line(SOCKET(g.sock), "PING|" + std::to_string(g.ping_n));
			}
			if (there) { i++; continue; }
			room::log("waiting room: cabinet %d (\"%s\") has left or was cut off", g.cabinet, g.name.c_str());
			closesocket(SOCKET(g.sock));
			m_guests.erase(m_guests.begin() + ptrdiff_t(i));
			roster();
		}
		if (m_changed || now_seconds() - m_told > 2.0) tell_all();
	}
	else if (m_mode == 2)
	{
		const double arrived = m_watch.begin();
		const bool there = read_into(SOCKET(m_sock), m_in);
		m_watch.end();
		// (what answered is the host's running game - "INGAME" from this release on, the link's first packet (FE) before:
		// the room is closed while the game runs)
		if (!m_cabinet && !m_in.empty() && (m_in.rfind("INGAME", 0) == 0 || uint8_t(m_in[0]) == 0xfe))
		{
			// (said once while the launcher keeps looking for the room)
			if (!m_host_in_game) room::log("waiting room: the host's game is running at %s:%d - no room to join until it ends", m_address.c_str(), m_port);
			m_mode = 0;   // (close() without its line in the log)
			close();
			m_host_in_game = true;
			m_note = "The host's game is running. The room opens again when it ends.";
			return;
		}
		std::string line;
		bool first = true;
		while (take_line(m_in, line))
		{
			const std::vector<std::string> f = split(line, '|');
			const bool was_first = first;
			first = false;
			if (f.size() >= 3 && f[0] == "ROSTER")
			{
				const size_t before = m_members.size();
				const int cab_before = m_cabinet;
				m_game = f[1];
				m_cabinet = std::atoi(f[2].c_str());
				m_members.clear();
				for (size_t k = 3; k < f.size(); k++)
				{
					const size_t c = f[k].find(':');
					if (c != std::string::npos) m_members.push_back({std::atoi(f[k].c_str()), f[k].substr(c + 1)});
				}
				m_note = "In the room. The host starts the game.";
				m_host_in_game = m_quiet = false;
				if (m_members.size() != before || m_cabinet != cab_before) room::log("waiting room: in the room for %s as cabinet %d, %d in it", m_game.c_str(), m_cabinet, int(m_members.size()));
			}
			else if (f.size() >= 2 && f[0] == "PING")
				send_line(SOCKET(m_sock), "PONG|" + f[1] + (was_first && arrived != 0 ? "|" + std::to_string(int(std::clamp((now_seconds() - arrived) * 1e6, 0.0, 5e6))) : std::string()));
			else if (f[0] == "PINGS")
			{
				for (size_t k = 1; k < f.size(); k++)
				{
					const size_t c = f[k].find(':');
					if (c == std::string::npos) continue;
					for (Member &m : m_members) if (m.cabinet == std::atoi(f[k].c_str())) m.ping_ms = std::atoi(f[k].c_str() + c + 1);
				}
			}
			else if (f[0] == "CHATS") m_chat = true;
			else if (f.size() >= 2 && f[0] == "VOICES" && !m_voice)
			{
				const SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
				u_long nb = 1;
				if (u != INVALID_SOCKET && ioctlsocket(u, FIONBIO, &nb) == 0) { m_udp = uintptr_t(u); open_datagrams(); m_voice = uint32_t(std::strtoul(f[1].c_str(), nullptr, 10)); }
				else if (u != INVALID_SOCKET) closesocket(u);
			}
			else if (f.size() >= 3 && f[0] == "CHAT") chat::add(plain(f[1]), f[2]);
			else if (f.size() >= 3 && f[0] == "VERSION")
			{
				m_version = f[1];
				m_other_release = f[2] == MIDV_VERSION_TEXT ? std::string() : f[2];
			}
			else if (f.size() >= 2 && f[0] == "START") { m_game = f[1]; if (f.size() >= 3 && !f[2].empty()) m_version = f[2]; m_started = true; room::log("waiting room: the host starts %s - this launcher starts it as cabinet %d, joining %s:%d", m_game.c_str(), m_cabinet, m_address.c_str(), m_port); }
			else if (!f.empty() && f[0] == "FULL") { room::log("waiting room: turned away - the room is full"); m_note = "The room is full."; close(); return; }
		}
		if (!there && !m_started)
		{
			// (a launcher that looks for a room to come back and was not let in yet: not a line every three seconds)
			const bool looking = m_quiet && !m_cabinet;
			if (looking) m_mode = 0;
			else room::log("waiting room: the connection to the host has ended (the host closed the room, or it was cut off)");
			close();
			m_note = "The host has closed the room.";
		}
	}
	if (m_mode) voice_line();
}

bool WaitRoom::change_game(const std::string &game, int most, const std::string &version)
{
	if (m_mode != 1 || m_started || int(m_guests.size()) + 1 > most) return false;
	m_game = game;
	m_most = std::clamp(most, 2, 4);
	m_version = version.empty() ? std::string() : plain(version);
	// (the cabinets move up: a game for two has no third one)
	int cabinet = 1;
	std::sort(m_guests.begin(), m_guests.end(), [](const Guest &a, const Guest &b) { return a.cabinet < b.cabinet; });
	for (Guest &g : m_guests) { g.cabinet = ++cabinet; g.no_roms = false; }
	roster();   // (and with it the list to everyone, at the next picture)
	room::log("waiting room: the game is now %s%s%s (up to %d cabinets), %d in the room", m_game.c_str(), m_version.empty() ? "" : ", revision ", m_version.c_str(), m_most, int(m_members.size()));
	return true;
}

void WaitRoom::tell_roms(bool there)
{
	const std::string line = "ROMS|" + m_game + "|" + (there ? "1" : "0");
	if (m_mode != 2 || !m_cabinet || line == m_roms_told) return;
	m_roms_told = line;
	send_line(SOCKET(m_sock), line);
}

void WaitRoom::start()
{
	if (m_mode != 1) return;
	for (Guest &g : m_guests) send_line(SOCKET(g.sock), "START|" + m_game + "|" + m_version);
	m_started = true;
	room::log("waiting room: this host starts %s for %d cabinets", m_game.c_str(), int(m_members.size()));
}

#include "reach.h"
#include "room.h"
#include "seal.h"
#include "tunnel.h"
#include "../../assets/version.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

using seal::Key;

namespace reach {
namespace {

// The lines: fields between "|", the first says which kind. Another kind than these is for another version: left out.
//   MIDV2|o|<id>|<mark>|<minutes>|<game>|<revision>|<release>|<cabinets>|<players>|<w or p>|<name>   a room is open
//   MIDV2|k|...                                                  the same for a private room (0.8.0 leaves it out: it cannot give a code)
//   MIDV2|x|<id>|<proof>                                                                             it is closed
//   MIDV2|j|<guest's key>|<sealed: addresses>                 (the room's topic) somebody asks to come in; for a private room with "code:<code>" behind the addresses
//   MIDV2|a|<guest's key>|<sealed: salt, addresses>           the host's answer to that one; "!code" in place of the addresses: that was not the code
// <mark> is made from <proof>, which only the host knows until it closes the room: nobody else can close it.
constexpr const char *kTopic = "midv-recomp-rooms-2";
constexpr const char *kGames[] = {"usa", "world", "offroad", "exotica", "calspeed", "rush", "rock", "rush2049", "cartfury"};
constexpr double kNever = 1e18;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void pause(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
using Flag = std::shared_ptr<std::atomic<bool>>;
Flag flag() { return std::make_shared<std::atomic<bool>>(false); }

std::vector<std::string> split(const std::string &s, char c)
{
	std::vector<std::string> out;
	for (size_t a = 0; a <= s.size();) { const size_t b = std::min(s.find(c, a), s.size()); out.push_back(s.substr(a, b - a)); a = b + 1; }
	return out;
}
std::string plain(const std::string &s, size_t most = 24)
{
	std::string o;
	for (const char c : s) if (c >= 32 && c < 127 && c != '|' && o.size() < most) o += c;
	while (!o.empty() && o.back() == ' ') o.pop_back();
	return o;
}
// a text field of one of ntfy's lines (one JSON object to a line; a quote inside a text has a backslash before it)
std::string field(const std::string &line, const char *name)
{
	const std::string key = std::string("\"") + name + "\":";
	size_t i = line.find(key);
	if (i == std::string::npos) return "";
	i += key.size();
	while (i < line.size() && line[i] == ' ') i++;
	std::string o;
	if (i >= line.size() || line[i] != '"') { while (i < line.size() && line[i] >= '0' && line[i] <= '9') o += line[i++]; return o; }
	for (i++; i < line.size() && line[i] != '"'; i++)
	{
		if (line[i] != '\\') { o += line[i]; continue; }
		if (++i >= line.size()) break;
		if (line[i] == 'u' && i + 4 < line.size()) { const int v = int(std::strtol(line.substr(i + 1, 4).c_str(), nullptr, 16)); o += v >= 32 && v < 127 ? char(v) : '?'; i += 4; }
		else o += line[i] == 'n' ? '\n' : line[i];
	}
	return o;
}

struct Listed { Room room; std::string mark; double until = 0; };

// (never destroyed: its threads may outlive the window)
struct State
{
	std::mutex lock;
	std::string server;
	// the list
	Flag listening;
	Board board = Board::Off;
	std::map<std::string, Listed> rooms;
	double clock = 0;                // the server's time minus this PC's running time
	// what goes out, one after the other
	std::deque<std::pair<std::string, std::string>> outgoing;   // topic, text
	std::condition_variable wake;
	bool sender = false, sending = false;
	std::string post_error;
	// this PC's room
	bool hosting = false;
	Room mine;
	Key key{};
	std::string code;                // a private room's
	Flag open;
	int room_port = 0;
	double opened = 0, next_line = 0;
	bool mapped = false;
	std::map<std::string, std::pair<std::string, uint32_t>> guests;   // the ones who asked, and what each was answered
	double last_guest = 0;
	// the line to somebody else's
	Line line = Line::None;
	std::string reason;
	bool wrong_code = false;
	Flag joining;
	std::unique_ptr<Tunnel> tunnel = std::make_unique<Tunnel>();
	std::mutex tunnel_lock;          // (starting and stopping; taken before `lock`)
	uint32_t host_peer = 0;
};
State &st() { static State *s = new State; return *s; }

std::string topic_of(const std::string &id) { return "midv-room-" + id.substr(0, 40); }
std::string proof_of(const Key &key) { return seal::hex(seal::derive(key, "closed by host").data(), 32); }
std::string mark_of(const std::string &proof)
{
	Key k;
	return seal::key_of(proof, k) ? seal::hex(seal::derive(k, "mark").data(), 16) : std::string();
}
bool is_id(const std::string &s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }

// ---- sending: a thread of its own, one line after the other, a line that does not go out tried three times
void send(State &s, const std::string &topic, const std::string &text)   // (`lock` is held)
{
	s.outgoing.emplace_back(topic, text);
	s.wake.notify_all();
	if (s.sender) return;
	s.sender = true;
	std::thread([&s] {
		std::unique_lock<std::mutex> l(s.lock);
		for (;;)
		{
			s.sending = false;
			s.wake.notify_all();
			s.wake.wait(l, [&] { return !s.outgoing.empty(); });
			s.sending = true;
			const auto [topic, text] = s.outgoing.front();
			s.outgoing.pop_front();
			const std::string url = s.server + "/" + topic;
			l.unlock();
			std::string error;
			bool ok = false;
			for (int i = 0; i < 3 && !ok; i++)
			{
				if (i) pause(1500);
				ok = room::web_post(url, text, "Firebase: no", error);
				if (error.find("429") != std::string::npos) break;   // (its limit for this connection: asking on makes it worse)
			}
			if (!ok) room::log("public rooms: a line has not gone out to the list's server: %s", error.c_str());
			l.lock();
			s.post_error = ok ? std::string() : error;
		}
	}).detach();
}

// ---- listening to one topic: every message's text to `take`; opened: the server has taken the connection
void follow(const std::string &server, const std::string &topic, std::string since, const Flag &stop, const std::function<void(double)> &opened,
            const std::function<void(const std::string &, double)> &take, const std::function<void(const std::string &)> &failed)
{
	int wait = 4;
	while (!*stop)
	{
		std::string rest, error;
		const double begun = now();
		const bool ok = room::web_lines(server + "/" + topic + "/json" + (since.empty() ? "" : "?since=" + since), stop.get(), [&](const std::string &line) {
			const double time = std::atof(field(line, "time").c_str());
			const std::string event = field(line, "event");
			if (event == "open") opened(time);
			else if (event == "message") { if (const std::string id = plain(field(line, "id"), 32); !id.empty() && id.find_first_of("&?# /%") == std::string::npos) since = id; take(field(line, "message"), time); }
		}, error);
		if (*stop) return;
		(void)ok;
		failed(error);
		if (now() - begun > 60.0) wait = 2;
		if (error.find("429") != std::string::npos) wait = std::max(wait, 120);
		for (int i = 0; i < wait * 10 && !*stop; i++) pause(100);
		wait = std::min(wait * 2, 300);
	}
}

// ---- the list
void listed_line(const std::string &text, double time)
{
	const std::vector<std::string> f = split(text, '|');
	if (f.size() < 4 || f[0] != "MIDV2" || !is_id(f[2])) return;
	State &s = st();
	std::lock_guard<std::mutex> g(s.lock);
	const auto it = s.rooms.find(f[2]);
	if (f[1] == "x") { if (it != s.rooms.end() && mark_of(f[3]) == it->second.mark) s.rooms.erase(it); return; }
	if ((f[1] != "o" && f[1] != "k") || f.size() < 12) return;
	if (it != s.rooms.end() ? it->second.mark != f[3] : s.rooms.size() >= 200) return;
	Listed l;
	l.room.id = f[2];
	l.mark = f[3];
	l.until = time + 60.0 * std::clamp(std::atoi(f[4].c_str()), 1, 30);
	for (const char *k : kGames) if (f[5] == k) l.room.game = k;
	if (l.room.game.empty()) return;
	l.room.version = plain(f[6]);
	l.room.release = plain(f[7], 12);
	l.room.cabinets = std::clamp(std::atoi(f[8].c_str()), 2, 4);
	l.room.players = std::clamp(std::atoi(f[9].c_str()), 1, l.room.cabinets);
	l.room.playing = f[10] == "p";
	l.room.locked = f[1] == "k";
	l.room.name = plain(f[11]);
	if (l.room.name.empty()) l.room.name = "Room";
	s.rooms[f[2]] = l;
}
void forget_old(State &s)
{
	const double t = s.clock + now();
	for (auto it = s.rooms.begin(); it != s.rooms.end();) it = s.clock != 0 && it->second.until < t ? s.rooms.erase(it) : std::next(it);
}

// ---- the host's side
// the room's line on the list; good for a little more than twice the time to the next one
void put_line(State &s, double t)
{
	// (the servers take some 250 lines a day from one connection: every five minutes for an hour, then every ten)
	const int every = t - s.opened < 3600.0 ? 5 : 10;
	s.next_line = t + every * 60.0;
	const Room &r = s.mine;
	send(s, kTopic, std::string("MIDV2|") + (r.locked ? "k" : "o") + "|" + r.id + "|" + mark_of(proof_of(s.key)) + "|" + std::to_string(every * 2 + 1) + "|" + r.game + "|" + r.version + "|" + r.release + "|" +
	                                    std::to_string(r.cabinets) + "|" + std::to_string(r.players) + "|" + (r.playing ? "p" : "w") + "|" + r.name);
}

std::string join_text(const std::vector<std::string> &v) { std::string o; for (const std::string &s : v) o += (o.empty() ? "" : ",") + s; return o; }
std::vector<std::string> wait_addresses(Tunnel &t, const Flag &stop)
{
	for (int i = 0; i < 80 && !*stop && !t.asked(); i++) pause(50);
	return t.addresses();
}

void somebody_asks(const std::string &text, const Flag &open)
{
	const std::vector<std::string> f = split(text, '|');
	if (f.size() < 4 || f[0] != "MIDV2" || f[1] != "j" || !is_id(f[2])) return;
	State &s = st();
	Key guest, key;
	std::string room_topic, code;
	{
		std::lock_guard<std::mutex> g(s.lock);
		if (!s.hosting || s.open != open) return;
		key = s.key;
		code = s.code;
		room_topic = topic_of(s.mine.id);
		// (asked again: its answer did not come through; the same one once more)
		if (const auto it = s.guests.find(f[2]); it != s.guests.end())
		{
			if (it->second.second++ < 3) send(s, room_topic, it->second.first);
			return;
		}
		if (now() - s.last_guest < 1.0 || s.guests.size() > 500) return;   // (nobody keeps this PC busy with asking)
	}
	std::string told;
	if (!seal::key_of(f[2], guest)) return;
	const Key shared = seal::x25519(key, guest.data());
	if (!seal::unlock_text(f[3], seal::derive(shared, "ask"), told)) return;
	if (!code.empty() && ("," + told + ",").find(",code:" + code + ",") == std::string::npos)
	{
		// (told so without an address or a line; with a second's rest after each, and 500 who may ask in all, nobody guesses it)
		std::lock_guard<std::mutex> g(s.lock);
		s.last_guest = now();
		const std::string no = "MIDV2|a|" + f[2] + "|" + seal::lock_text(seal::hex(seal::random_key().data(), 16) + ",!code", seal::derive(shared, "answer"));
		s.guests[f[2]] = {no, 0};
		send(s, room_topic, no);
		room::log("public rooms: somebody asks to come in without the right password - turned away");
		return;
	}
	if (const size_t c = told.find(",code:"); c != std::string::npos) told.erase(c);
	const Key salt = seal::random_key();
	const Key session = seal::derive(shared, salt.data());
	uint32_t number;
	std::memcpy(&number, guest.data(), 4);
	std::lock_guard<std::mutex> gt(s.tunnel_lock);
	if (*open || !s.tunnel->running() || s.tunnel->connected() >= 8) return;
	const std::vector<std::string> mine = wait_addresses(*s.tunnel, open);
	s.tunnel->add_peer(number, seal::derive(session, "to guest"), seal::derive(session, "to host"), split(told, ','));
	const std::string answer = "MIDV2|a|" + f[2] + "|" + seal::lock_text(seal::hex(salt.data(), 16) + "," + join_text(mine), seal::derive(shared, "answer"));
	std::lock_guard<std::mutex> g(s.lock);
	s.last_guest = now();
	s.guests[f[2]] = {answer, 0};
	send(s, room_topic, answer);
	room::log("public rooms: a player asks to come in - making the direct line");
}

// ---- the guest's side
void fail(const Flag &stop, const std::string &why)
{
	State &s = st();
	{
		std::lock_guard<std::mutex> g(s.lock);
		if (s.joining != stop) return;
		s.line = Line::Failed;
		s.reason = why;
	}
	*stop = true;
	room::log("public rooms: not joined - %s", why.c_str());
}
// one try; false: the room has answered, but the line did not come about
bool join_once(const std::string &id, const std::string &code, const std::string &server, bool upnp, bool last, const Flag &stop)
{
	State &s = st();
	Key host;
	if (!seal::key_of(id, host)) return fail(stop, "that is not a room"), true;
	std::string mine;
	{
		std::lock_guard<std::mutex> gt(s.tunnel_lock);
		std::string error;
		if (*stop) return true;
		if (!s.tunnel->start(0, error)) return fail(stop, error), true;
		if (std::string outside; upnp && room::upnp_open(s.tunnel->port(), outside, error))
		{
			s.tunnel->add_address(outside + ":" + std::to_string(s.tunnel->port()));
			std::lock_guard<std::mutex> g(s.lock);
			s.mapped = true;
		}
		mine = join_text(wait_addresses(*s.tunnel, stop));
	}
	const Key key = seal::random_key(), shared = seal::x25519(key, host.data());
	const std::string me = seal::hex(seal::public_key(key).data(), 32);
	struct Heard { std::mutex m; bool open = false; std::string answer; };
	const auto heard = std::make_shared<Heard>();
	const auto done = flag();
	std::thread([=] {
		follow(server, topic_of(id), "", done, [=](double) { std::lock_guard<std::mutex> g(heard->m); heard->open = true; },
		       [=](const std::string &text, double) {
			       const std::vector<std::string> f = split(text, '|');
			       std::string told;
			       if (f.size() < 4 || f[0] != "MIDV2" || f[1] != "a" || f[2] != me || !seal::unlock_text(f[3], seal::derive(shared, "answer"), told)) return;
			       std::lock_guard<std::mutex> g(heard->m);
			       heard->answer = told;
		       }, [](const std::string &) {});
	}).detach();
	struct End { Flag f; ~End() { *f = true; } } end{done};
	auto have = [&](bool answer) { std::lock_guard<std::mutex> g(heard->m); return answer ? !heard->answer.empty() : heard->open; };
	for (int i = 0; i < 100 && !*stop && !have(false); i++) pause(100);
	if (*stop) return true;
	if (!have(false)) return fail(stop, "the rooms' server is not reached"), true;
	const std::string ask = "MIDV2|j|" + me + "|" + seal::lock_text(mine + (code.empty() ? "" : ",code:" + code), seal::derive(shared, "ask"));
	for (int round = 0; round < 3 && !*stop && !have(true); round++)
	{
		{ std::lock_guard<std::mutex> g(s.lock); send(s, topic_of(id), ask); }
		for (int i = 0; i < 60 && !*stop && !have(true); i++) pause(100);
	}
	if (*stop) return true;
	if (!have(true)) return fail(stop, "the room does not answer. Its host may have gone"), true;
	std::vector<std::string> told;
	{ std::lock_guard<std::mutex> g(heard->m); told = split(heard->answer, ','); }
	std::vector<uint8_t> salt;
	if (told.empty() || !seal::unhex(told[0], salt) || salt.size() != 16) return fail(stop, "the host's answer is not understood"), true;
	told.erase(told.begin());
	if (!told.empty() && told[0] == "!code")
	{
		{ std::lock_guard<std::mutex> g(s.lock); if (s.joining == stop) s.wrong_code = true; }
		return fail(stop, "that is not the room's password"), true;
	}
	const Key session = seal::derive(shared, salt.data());
	uint32_t number;
	std::memcpy(&number, seal::public_key(key).data(), 4);
	{
		std::lock_guard<std::mutex> gt(s.tunnel_lock);
		if (*stop) return true;
		if (!s.tunnel->add_peer(number, seal::derive(session, "to host"), seal::derive(session, "to guest"), told))
			return fail(stop, "the room answers, but names no address that can be reached"), true;
		std::lock_guard<std::mutex> g(s.lock);
		s.line = Line::Punching;
		s.host_peer = number;
	}
	for (;;)
	{
		pause(50);
		std::unique_lock<std::mutex> gt(s.tunnel_lock);
		if (*stop) return true;
		const Tunnel::Peer p = s.tunnel->peer(number);
		const bool strict = s.tunnel->strict_router();
		gt.unlock();
		if (p == Tunnel::Peer::Connected) break;
		if (p != Tunnel::Peer::Trying && !last) return false;
		if (p != Tunnel::Peer::Trying)
			return fail(stop, std::string("the room answers, but no direct connection to it comes about") +
			                      (strict ? ": this PC's router (or its provider) gives every connection another port" : ": one of the two routers does not let it through")), true;
	}
	std::lock_guard<std::mutex> g(s.lock);
	if (s.joining == stop && !*stop) s.line = Line::Connected;
	return true;
}
void join_thread(const std::string id, const std::string code, const std::string server, const bool upnp, const Flag stop)
{
	if (join_once(id, code, server, false, !upnp, stop)) return;
	{ State &s = st(); std::lock_guard<std::mutex> g(s.lock); if (!*stop) s.line = Line::Asking; }
	room::log("public rooms: once more, with a port opened on this PC's router if it does that");
	join_once(id, code, server, true, true, stop);
}

}

std::string plain_code(const std::string &typed)
{
	std::string o;
	for (const char c : typed)
		if (o.size() < kCodeMost && ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))) o += c;
		else if (o.size() < kCodeMost && c >= 'a' && c <= 'z') o += char(c - 32);
	return o.size() < kCodeLeast ? std::string() : o;
}
std::string code_of(const std::string &s) { const size_t c = s.find(':'); return c == std::string::npos ? std::string() : plain_code(s.substr(c + 1)); }
static std::string without_code(const std::string &s) { return s.substr(0, s.find(':')); }

void listen(bool on, const std::string &server)
{
	State &s = st();
	std::lock_guard<std::mutex> g(s.lock);
	std::string to = server;
	if (const char *t = std::getenv("CRUISN_ROOMS"); t && std::strncmp(t, "http://127.0.0.1:", 17) == 0) to = t;   // (testing: a server on this PC)
	else if (std::getenv("CRUISN_SHOT")) on = false;                                                           // (a hidden picture of the launcher: no server)
	while (!to.empty() && (to.back() == '/' || to.back() == ' ')) to.pop_back();
	if (to.rfind("https://", 0) != 0 && to.rfind("http://", 0) != 0) on = false;
	if (s.listening && (!on || to != s.server)) { *s.listening = true; s.listening.reset(); s.board = Board::Off; s.rooms.clear(); }
	if (!to.empty()) s.server = to;
	if (!on || s.listening) return;
	s.board = Board::Connecting;
	const Flag stop = s.listening = flag();
	std::thread([stop, to] {
		follow(to, kTopic, "30m", stop,
		       [stop](double time) { State &s = st(); std::lock_guard<std::mutex> g(s.lock); if (!*stop) { s.board = Board::Live; s.clock = time - now(); } },
		       [stop](const std::string &text, double time) { if (!*stop) listed_line(text, time); },
		       [stop](const std::string &error) {
			       State &s = st();
			       std::lock_guard<std::mutex> g(s.lock);
			       if (*stop) return;
			       if (s.board != Board::Unreachable) room::log("public rooms: the list's server is not reached: %s", error.c_str());
			       s.board = Board::Unreachable;
		       });
	}).detach();
}

Board board() { State &s = st(); std::lock_guard<std::mutex> g(s.lock); return s.board; }

std::vector<Room> rooms()
{
	State &s = st();
	std::lock_guard<std::mutex> g(s.lock);
	forget_old(s);
	std::vector<Room> v;
	for (const auto &e : s.rooms) if (!s.hosting || e.first != s.mine.id) v.push_back(e.second.room);
	std::stable_sort(v.begin(), v.end(), [](const Room &a, const Room &b) { return !(a.playing || a.full()) && (b.playing || b.full()); });
	return v;
}
bool find(const std::string &id, Room &room)
{
	State &s = st();
	std::lock_guard<std::mutex> g(s.lock);
	forget_old(s);
	const auto it = s.rooms.find(without_code(id));
	if (it == s.rooms.end()) return false;
	room = it->second.room;
	return true;
}

bool open(const Room &room, int room_port, bool upnp, const std::string &secret, std::string &error)
{
	leave();
	State &s = st();
	const Flag open = flag();
	Key key;
	if (!seal::key_of(without_code(secret), key)) key = seal::random_key();
	std::string server, topic;
	{
		std::lock_guard<std::mutex> gt(s.tunnel_lock);
		if (!s.tunnel->start(room_port, error)) return false;
		std::lock_guard<std::mutex> g(s.lock);
		s.hosting = true;
		s.key = key;
		s.mine = room;
		s.code = code_of(secret);
		s.mine.locked = !s.code.empty();
		s.mine.id = seal::hex(seal::public_key(key).data(), 32);
		s.mine.name = plain(room.name);
		s.mine.release = MIDV_VERSION_TEXT;
		s.open = open;
		s.room_port = room_port;
		s.opened = now();
		s.next_line = kNever;        // (first the room's own topic is listened to, then it goes on the list)
		s.guests.clear();
		s.post_error.clear();
		s.mapped = false;
		server = s.server;
		topic = topic_of(s.mine.id);
	}
	std::thread([=] {
		follow(server, topic, "", open,
		       [open](double) { State &s = st(); std::lock_guard<std::mutex> g(s.lock); if (s.open == open && s.next_line == kNever) s.next_line = 0; },
		       [open](const std::string &text, double) { somebody_asks(text, open); },
		       [open](const std::string &error) { State &s = st(); std::lock_guard<std::mutex> g(s.lock); if (s.open == open) s.post_error = error; });
	}).detach();
	// the line on the list, as long as the room is there
	std::thread([open] {
		State &s = st();
		while (!*open)
		{
			{
				std::lock_guard<std::mutex> g(s.lock);
				if (const double t = now(); s.open == open && t >= s.next_line) put_line(s, t);
			}
			pause(200);
		}
	}).detach();
	// A router that opens a port when it is asked (UPnP) lets every guest in, a strict one of theirs too: this line's
	// port, where nothing but sealed datagrams is taken - not the room's, which stays closed to the outside.
	if (upnp)
		std::thread([open] {
			State &s = st();
			int port;
			{ std::lock_guard<std::mutex> gt(s.tunnel_lock); port = s.tunnel->port(); }
			std::string outside, error;
			if (!port || !room::upnp_open(port, outside, error)) return;
			std::unique_lock<std::mutex> gt(s.tunnel_lock);
			if (*open) { gt.unlock(); room::upnp_close(port); return; }
			s.tunnel->add_address(outside + ":" + std::to_string(port));
			std::lock_guard<std::mutex> g(s.lock);
			s.mapped = true;
			room::log("public rooms: the router has opened port %d for the direct line", port);
		}).detach();
	room::log("public rooms: a room for %s is open, on the list of %s", room.game.c_str(), server.c_str());
	return true;
}

bool hosting() { State &s = st(); std::lock_guard<std::mutex> g(s.lock); return s.hosting; }
std::string secret() { State &s = st(); std::lock_guard<std::mutex> g(s.lock); return s.hosting ? seal::hex(s.key.data(), 32) + (s.code.empty() ? "" : ":" + s.code) : std::string(); }

void update(int players, bool playing)
{
	State &s = st();
	std::lock_guard<std::mutex> g(s.lock);
	if (!s.hosting || (s.mine.players == players && s.mine.playing == playing)) return;
	s.mine.players = players;
	s.mine.playing = playing;
	if (s.next_line != kNever) put_line(s, now());
}

void change(const std::string &game, const std::string &version, int cabinets)
{
	State &s = st();
	std::lock_guard<std::mutex> g(s.lock);
	if (!s.hosting) return;
	s.mine.game = game;
	s.mine.version = version;
	s.mine.cabinets = cabinets;
	// (a moment later: who goes through the games one by one puts one line on the list, not eight)
	if (s.next_line != kNever) s.next_line = std::min(s.next_line, now() + 1.5);
}

std::string trouble()
{
	State &s = st();
	std::unique_lock<std::mutex> gt(s.tunnel_lock, std::try_to_lock);
	const bool strict = gt.owns_lock() && s.tunnel->strict_router();
	std::lock_guard<std::mutex> g(s.lock);
	if (!s.hosting) return "";
	if (!s.post_error.empty()) return "The list of rooms is not reached (" + s.post_error + "): nobody sees this room right now. It is tried again.";
	if (strict && !s.mapped) return "Your router (or your provider) gives every connection another port. Some players will not get through to you; let one of them open the room then.";
	return "";
}

void join(const std::string &id, bool upnp)
{
	leave();
	State &s = st();
	std::lock_guard<std::mutex> g(s.lock);
	s.line = Line::Asking;
	s.reason.clear();
	s.wrong_code = false;
	s.joining = flag();
	std::thread(join_thread, without_code(id), code_of(id), s.server, upnp, s.joining).detach();
}
Line line()
{
	State &s = st();
	std::unique_lock<std::mutex> gt(s.tunnel_lock, std::try_to_lock);
	std::lock_guard<std::mutex> g(s.lock);
	if (s.line == Line::Connected && gt.owns_lock() && s.tunnel->peer(s.host_peer) != Tunnel::Peer::Connected) { s.line = Line::Failed; s.reason = "the connection to the host is lost"; }
	return s.line;
}
std::string reason() { State &s = st(); std::lock_guard<std::mutex> g(s.lock); return s.reason; }
bool wrong_code() { State &s = st(); std::lock_guard<std::mutex> g(s.lock); return s.wrong_code; }
int local_port() { State &s = st(); std::lock_guard<std::mutex> gt(s.tunnel_lock); return s.tunnel->local_port(); }

void leave(bool coming_back)
{
	State &s = st();
	bool was_open = false, mapped = false;
	int port = 0;
	{
		std::lock_guard<std::mutex> g(s.lock);
		if (s.joining) { *s.joining = true; s.joining.reset(); }
		if (s.open) { *s.open = true; s.open.reset(); }
		s.line = Line::None;
		was_open = s.hosting;
		mapped = s.mapped;
		if (was_open && !coming_back)
		{
			// (only when it has been on the list; its proof is told now, the key never)
			if (s.next_line != kNever && s.next_line != 0) send(s, kTopic, "MIDV2|x|" + s.mine.id + "|" + proof_of(s.key));
			room::log("public rooms: the room is closed");
		}
		s.hosting = s.mapped = false;
	}
	{
		std::lock_guard<std::mutex> gt(s.tunnel_lock);
		port = s.tunnel->port();
		s.tunnel->stop();
	}
	if (mapped && !coming_back) std::thread([port] { room::upnp_close(port); }).detach();
}

void finish()
{
	State &s = st();
	std::unique_lock<std::mutex> l(s.lock);
	if (s.sender) s.wake.wait_for(l, std::chrono::milliseconds(2500), [&] { return s.outgoing.empty() && !s.sending; });
}

}

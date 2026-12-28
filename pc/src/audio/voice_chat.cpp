#include "voice_chat.h"

#include "../net/arrival.h"
#include "../net/room.h"
#include "../net/voice.h"
#include "../platform/audio_capture.h"
#include "../platform/audio_wasapi.h"

#include <opus.h>

#include <windows.h>
#include <mmsystem.h>
#ifdef _WIN32
#include <objbase.h>
#else
#include <time.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace voice_chat {
namespace {

constexpr int kRate = 48000, kFrame = 960;       // 20 ms
constexpr double kStep = 0.02;
constexpr int kBitrate = 24000;
constexpr int kTail = 8;                         // frames sent after the key is let go: the last word's end
constexpr int kHold = 20, kBefore = 3;           // below the noise threshold: so many quiet frames end it; so many before the first loud one go along
constexpr int kLeast = 2, kMost = 10, kCap = 25; // a speaker's buffer, frames
constexpr double kKeyStale = 0.5;                // seconds without a picture (a game loads): the key counts as let go

double now() { return ArrivalWatch::now(); }

double thread_cpu()   // seconds this thread has computed so far
{
#ifdef _WIN32
	FILETIME a, b, k, u;
	if (!GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u)) return 0;
	const auto s = [](const FILETIME &f) { return double(uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) * 1e-7; };
	return s(k) + s(u);
#else
	timespec t{};
	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
	return double(t.tv_sec) + double(t.tv_nsec) * 1e-9;
#endif
}

// ---- a test's own sound, for a PC without a microphone and a screen that stays free
// CRUISN_VOICE_MIC=<wav, 48 kHz mono 16 bit>: played round and round as what the microphone hears
// CRUISN_VOICE_OUT=<wav>: what this player hears goes there instead of to a device
// CRUISN_VOICE_TALK=1 the key is held, or <on>,<off> seconds in turn; CRUISN_VOICE_GONE=<from>,<to> seconds after the
// microphone's first start: it is unplugged
struct Wav
{
	std::vector<int16_t> s;
	explicit Wav(const char *path)
	{
		std::FILE *f = path ? std::fopen(path, "rb") : nullptr;
		if (!f) return;
		char head[44];
		if (std::fread(head, 1, 44, f) == 44)
			for (int16_t b[4096]; const size_t n = std::fread(b, 2, 4096, f);) s.insert(s.end(), b, b + n);
		std::fclose(f);
	}
};
struct WavOut
{
	std::FILE *f = nullptr;
	uint32_t n = 0;
	double from = 0;
	void open(const char *path)
	{
		f = std::fopen(path, "wb");
		from = now();
		if (f) { head(); room::log("voice: test - what is heard goes to a file, from second %.3f", now()); }
	}
	void head()
	{
		uint8_t h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,0x80,0xbb,0,0,0,0x77,1,0,2,0,16,0,'d','a','t','a',0,0,0,0};
		const uint32_t all = n * 2 + 36, data = n * 2;
		std::memcpy(h + 4, &all, 4); std::memcpy(h + 40, &data, 4);
		std::fseek(f, 0, SEEK_SET); std::fwrite(h, 1, 44, f); std::fseek(f, 0, SEEK_END);
	}
	void put(const int16_t *s, int c)
	{
		// (what was not played - nobody there, a stall - is silence in the file: its time stays the clock's)
		const double behind = now() - from - double(n) / kRate;
		if (behind > 0.15)
		{
			room::log("voice: test - nothing was heard for %.2f s", behind);
			const std::vector<int16_t> none(size_t(behind * kRate) / kFrame * kFrame);
			std::fwrite(none.data(), 2, none.size(), f);
			n += uint32_t(none.size());
		}
		std::fwrite(s, 2, size_t(c), f);
		n += uint32_t(c);
		if (n % kRate < uint32_t(c)) { head(); std::fflush(f); }
	}
	~WavOut() { if (f) { head(); std::fclose(f); } }
};

// the microphone, or a test's file
struct Mic
{
	AudioIn in;
	std::unique_ptr<Wav> wav;
	const char *path = std::getenv("CRUISN_VOICE_MIC");
	bool on = false;
	double from = 0, first = 0;
	uint64_t given = 0;
	bool unplugged() const
	{
		double a = 0, b = 0;
		const char *g = std::getenv("CRUISN_VOICE_GONE");
		return g && first != 0 && std::sscanf(g, "%lf,%lf", &a, &b) == 2 && now() - first >= a && now() - first < b;
	}
	bool start(const Options &o, std::string &error)
	{
		if (path)
		{
			if (!wav) wav = std::make_unique<Wav>(path);
			if (unplugged() || wav->s.empty()) { error = "The test's microphone is gone."; return false; }
			from = now(); given = 0;
			if (first == 0) { first = from; room::log("voice: test - the microphone's file starts at second %.3f", from); }
			else given = uint64_t((from - first) * kRate), from = first;
			return on = true;
		}
		if (o.hidden) { error = "A test without a window: no microphone."; return false; }
		return on = in.start(o.device, error);
	}
	void stop() { in.stop(); on = false; }
	std::string name() const { return path ? "test" : in.name(); }
	bool moved() { return !path && in.moved(); }
	int read(int16_t *d, int most)
	{
		if (!path) return in.read(d, most);
		if (unplugged()) return -1;
		const uint64_t want = uint64_t((now() - from) * kRate);
		int n = 0;
		for (; n < most && given < want; n++, given++) d[n] = wav->s[given % wav->s.size()];
		return n;
	}
};

struct Encoder
{
	OpusEncoder *e;
	Encoder()
	{
		int err = 0;
		e = opus_encoder_create(kRate, 1, OPUS_APPLICATION_VOIP, &err);
		if (!e) return;
		opus_encoder_ctl(e, OPUS_SET_BITRATE(kBitrate));
		opus_encoder_ctl(e, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
		opus_encoder_ctl(e, OPUS_SET_COMPLEXITY(5));
		// (each frame carries a coarse copy of the one before: a single lost datagram is not heard)
		opus_encoder_ctl(e, OPUS_SET_INBAND_FEC(1));
		opus_encoder_ctl(e, OPUS_SET_PACKET_LOSS_PERC(10));
	}
	~Encoder() { if (e) opus_encoder_destroy(e); }
};

// one of the others: what has come of its voice and is not played yet
struct Voice
{
	struct Frame { uint8_t flags; std::vector<uint8_t> data; };
	OpusDecoder *dec = nullptr;
	std::map<int64_t, Frame> in;      // by number, counted on past 65535
	int64_t last = -1, next = 0;      // the newest that came, the next to play
	bool playing = false;
	double first_wait = 0;            // when the first frame came that waits for the start
	int target = 3, dry = 0, least = 1000, ticks = 0;
	double calm = 0;                  // the last time a frame came too late, or the target was changed
	bool speaking = false;
	uint64_t got = 0, lost = 0, late = 0, filled = 0;   // (for the log)

	Voice() { int err = 0; dec = opus_decoder_create(kRate, 1, &err); }
	~Voice() { if (dec) opus_decoder_destroy(dec); }
	Voice(const Voice &) = delete;
	Voice &operator=(const Voice &) = delete;

	void add(const voice::Packet &p, double t)
	{
		int64_t n = p.number;
		if (last >= 0) n = last + int16_t(uint16_t(p.number) - uint16_t(last));
		// (another count altogether: the speaker's program has started anew)
		if (last >= 0 && std::llabs(n - last) > 500) { in.clear(); playing = false; last = -1; n = p.number; }
		got++;
		if (last >= 0 && !playing && in.empty() && n <= last) { late++; return; }
		if (playing && n < next)
		{
			late++;
			if (target < kMost) target++;
			calm = t;
			return;
		}
		if (!playing && in.empty()) first_wait = t;
		last = std::max(last, n);
		in.emplace(n, Frame{p.flags, p.frame});
	}
	int decode(const Frame *f, int16_t *out, bool copy = false)
	{
		const int n = f ? opus_decode(dec, f->data.data(), opus_int32(f->data.size()), out, kFrame, copy ? 1 : 0) : opus_decode(dec, nullptr, 0, out, kFrame, 0);
		if (n < kFrame) std::memset(out + std::max(0, n), 0, size_t(kFrame - std::max(0, n)) * 2);
		return n;
	}
	// the next to play; false when its talk has ended
	bool play(int16_t *out)
	{
		const auto it = in.find(next);
		const Frame f = std::move(it->second);
		in.erase(it);
		next++;
		if (f.flags & voice::kEnd) { decode(nullptr, out); fade(out); playing = false; return false; }
		if (f.flags & voice::kStart) opus_decoder_ctl(dec, OPUS_RESET_STATE);
		decode(&f, out);
		return true;
	}
	static void fade(int16_t *o) { for (int i = 0; i < kFrame; i++) o[i] = int16_t(o[i] * (kFrame - i) / kFrame); }
	// 20 ms of it; false: silent
	bool tick(int16_t *out, double t)
	{
		speaking = false;
		if (!playing)
		{
			if (in.empty()) return false;
			const bool whole = in.rbegin()->second.flags & voice::kEnd;
			if (int(in.size()) < target && !whole && t - first_wait < target * kStep) return false;
			playing = true;
			next = in.begin()->first;
			dry = 0; least = 1000; ticks = 0;
		}
		if (t - calm > 10.0) { calm = t; if (target > kLeast) target--; }
		// too much of it waits (a stall of the line that has come through at once)
		if (int(in.size()) > kCap) { while (int(in.size()) > target) in.erase(in.begin()); next = in.begin()->first; }
		const int depth = int(in.size());
		least = std::min(least, depth);
		speaking = true;
		auto it = in.find(next);
		if (it == in.end() && !in.empty() && dry > 0)
		{
			// (the lost frame's time has been filled already, while nothing newer was there)
			next = std::min(next + dry, in.begin()->first);
			it = in.find(next);
		}
		if (it != in.end())
		{
			if (dry > 0) { if (target < kMost) target++; calm = t; dry = 0; least = 1000; ticks = 0; }
			const bool on = play(out);
			if (++ticks >= 50)
			{
				// (a second long there was more than needed: one frame is blended into a later one - the next, or where a
				// stall of the line has left a lot, the one that makes up for it)
				if (on && least > target + 1 && in.count(next))
				{
					int16_t b[kFrame];
					for (int skip = std::max(1, least - target - 1); skip > 0 && playing && in.count(next); skip--) play(b);
					for (int i = 0; i < kFrame; i++) out[i] = int16_t((out[i] * (kFrame - i) + b[i] * i) / kFrame);
				}
				ticks = 0; least = 1000;
			}
			return true;
		}
		if (!in.empty())
		{
			lost++; filled++;
			const auto after = in.find(next + 1);
			if (after != in.end() && !after->second.data.empty()) decode(&after->second, out, true);
			else decode(nullptr, out);
			next++;
			dry = 0;
			return true;
		}
		filled++;
		decode(nullptr, out);
		if (++dry >= 5) { fade(out); playing = false; dry = 0; }
		return true;
	}
};

struct Engine
{
	std::mutex lock;
	std::condition_variable wake;
	std::thread thread;
	bool quit = false;
	Options opt;
	bool key = false;
	double key_at = 0, test_at = -100, devices_at = -100;
	State st;
	std::vector<std::string> list;
	std::set<std::string> muted;
	std::atomic<bool> running{false};

	Engine()
	{
		// (what was muted stays so when the game ends and the program starts anew with the room, main_win.cpp's RoomBack)
		if (const char *m = std::getenv("CRUISN_VOICE_MUTED"))
		{
			std::string s;
			for (const char *c = m;; c++) if (*c == '|' || !*c) { if (!s.empty()) muted.insert(s); s.clear(); if (!*c) break; } else s += *c;
		}
	}
	~Engine() { end(); }
	void end()
	{
		{ std::lock_guard<std::mutex> g(lock); quit = true; }
		wake.notify_all();
		if (thread.joinable()) thread.join();
		running = false;
		quit = false;
		voice::listens(false);
	}
	void begin() { if (!running) { running = true; thread = std::thread([this] { run(); }); } }
	void run();
};
Engine &engine() { static Engine e; return e; }

float db_of(const int16_t *s, int n)
{
	double sum = 0;
	for (int i = 0; i < n; i++) sum += double(s[i]) * s[i];
	return float(std::max(-90.0, 10.0 * std::log10(sum / n / (32768.0 * 32768.0) + 1e-12)));
}
// (nothing is cut off hard: above 0.7 it bends towards full)
float bend(float x)
{
	const float a = std::fabs(x);
	if (a <= 0.7f) return x;
	const float y = 0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f);
	return x < 0 ? -y : y;
}

void Engine::run()
{
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
	timeBeginPeriod(1);
	Mic mic;
	Encoder enc;
	AudioOut out;
	WavOut file;
	bool out_on = false, out_failed = false;
	std::map<int, std::unique_ptr<Voice>> voices;
	int generation = voice::generation();
	std::vector<int16_t> heard;                       // from the microphone, not a whole frame yet
	std::vector<std::vector<int16_t>> before;         // the last quiet frames
	uint16_t number = uint16_t(voice::new_key());
	bool talking = false, was_open = false;
	int quiet = 0;
	double mic_retry = 0, mic_check = 0, out_retry = 0, devices_next = 0, tick_at = now();
	std::string mic_problem, mic_device;
	double stats_at = now() + 10.0, cpu_at = thread_cpu();
	uint64_t sent = 0;
	double talk_pattern = now();
	std::vector<voice::Packet> packets;

	const auto silence = [&] { if (talking) { voice::say(voice::kEnd, number++, nullptr, 0); talking = false; } quiet = 0; before.clear(); };
	const auto send = [&](const std::vector<int16_t> &f) {
		uint8_t d[voice::kFrameMost];
		if (!enc.e) return;
		uint8_t flags = 0;
		if (!talking) { opus_encoder_ctl(enc.e, OPUS_RESET_STATE); flags = voice::kStart; }
		const opus_int32 n = opus_encode(enc.e, f.data(), kFrame, d, sizeof d);
		if (n <= 0) return;
		talking = true;
		if (voice::say(flags, number++, d, size_t(n))) sent++;
	};

	for (;;)
	{
		Options o;
		bool pressed, test, want_list;
		{
			std::unique_lock<std::mutex> g(lock);
			if (quit) break;
			const double t = now();
			if (!opt.on && t - test_at > 0.5 && t - devices_at > 3.0 && !mic.on && !out_on && voices.empty())
			{
				st = {};
				wake.wait(g, [&] { return quit || opt.on || now() - test_at < 0.5 || now() - devices_at < 3.0; });
				if (quit) break;
				tick_at = stats_at = now();
				stats_at += 10.0;
				cpu_at = thread_cpu();
			}
			o = opt;
			pressed = key && now() - key_at < kKeyStale;
			test = now() - test_at < 0.5;
			want_list = now() - devices_at < 3.0;
		}
		if (const char *p = std::getenv("CRUISN_VOICE_TALK"))
		{
			double a = 1, b = 0;
			if (std::sscanf(p, "%lf,%lf", &a, &b) < 2) { a = 1; b = 0; }
			pressed = b <= 0 || std::fmod(now() - talk_pattern, a + b) < a;
		}
		double t = now();
		if (want_list && t >= devices_next)
		{
			std::vector<std::string> l = o.hidden ? std::vector<std::string>{} : AudioIn::devices();
			std::lock_guard<std::mutex> g(lock);
			list = std::move(l);
			devices_next = t + 2.0;
		}

		// ---- the way
		voice::listens(o.on);
		voice::tick();
		if (const int g = voice::generation(); g != generation) { generation = g; voices.clear(); silence(); }
		const std::vector<voice::Other> others = o.on ? voice::others() : std::vector<voice::Other>{};

		// ---- the microphone
		const bool open = test || (o.on && !o.mic_off && !others.empty());
		if (mic.on && (!open || mic_device != o.device)) { silence(); mic.stop(); room::log("voice: the microphone is closed"); }
		if (!open) { mic_problem.clear(); mic_retry = 0; }
		if (open && !was_open) mic_retry = 0;
		was_open = open;
		if (mic.on && t >= mic_check) { mic_check = t + 2.0; if (mic.moved()) { mic.stop(); mic_retry = 0; } }
		if (open && !mic.on && t >= mic_retry)
		{
			std::string error;
			heard.clear();
			mic_device = o.device;
			if (mic.start(o, error)) { mic_problem.clear(); mic_check = t + 2.0; room::log("voice: the microphone is open%s", test && !o.on ? " (a test, nothing is sent)" : ""); }
			else { if (error != mic_problem) room::log("voice: no microphone - it is tried again every two seconds"); mic_problem = error; mic_retry = now() + 2.0; }
			t = now();
		}
		float level = -90.0f;
		bool leveled = false;
		if (mic.on)
		{
			int16_t b[kFrame];
			for (int n; mic.on && (n = mic.read(b, kFrame)) != 0;)
			{
				if (n < 0) { silence(); mic.stop(); mic_problem = "The microphone is gone."; mic_retry = t + 1.0; room::log("voice: the microphone is gone"); break; }
				heard.insert(heard.end(), b, b + n);
			}
			// (a stall of this thread: what is old is not said late)
			if (heard.size() > size_t(kFrame * 15)) heard.erase(heard.begin(), heard.end() - kFrame * 3);
		}
		while (heard.size() >= size_t(kFrame))
		{
			std::vector<int16_t> f(heard.begin(), heard.begin() + kFrame);
			heard.erase(heard.begin(), heard.begin() + kFrame);
			if (o.mic_volume != 1.0f) for (int16_t &s : f) s = int16_t(bend(s / 32768.0f * o.mic_volume) * 32767.0f);
			const float db = db_of(f.data(), kFrame);
			level = std::max(level, db);
			leveled = true;
			// a test sends nothing, whatever the key does
			if (!o.on || test || o.mic_off || others.empty()) { silence(); continue; }
			// (the noise threshold holds with the key too: a fan is not sent while nothing is said)
			if (o.push_to_talk && !pressed)
			{
				before.clear();
				if (talking) { if (++quiet > kTail) silence(); else send(f); }
			}
			else if (!o.push_to_talk && !o.shown) silence();
			else if (db >= o.gate_db || o.gate_db <= kGateOff)
			{
				if (!talking) for (const auto &q : before) send(q);
				before.clear();
				quiet = 0;
				send(f);
			}
			else if (talking) { if (++quiet > kHold) silence(); else send(f); }
			else { before.push_back(std::move(f)); if (before.size() > size_t(kBefore)) before.erase(before.begin()); }
		}
		if (!mic.on && talking) silence();

		// ---- the others
		voice::take(packets);
		if (o.on)
			for (const voice::Packet &p : packets)
			{
				auto &v = voices[p.cabinet];
				if (!v) { v = std::make_unique<Voice>(); v->calm = t; }
				if (v->dec) v->add(p, t);
			}
		const bool play = o.on && !others.empty();
		const char *const path = std::getenv("CRUISN_VOICE_OUT");
		if (play && !out_on && t >= out_retry)
		{
			if (path) { if (!file.f) file.open(path); out_on = true; }
			else if (!o.hidden)
			{
				out.set_latency_ms(30);
				out_on = out.start();
				if (!out_on) { out.stop(); out_retry = now() + 2.0; if (!out_failed) room::log("voice: no playback device - it is tried again every two seconds"); }
				else out.clear();
				out_failed = !out_on;
			}
			else out_retry = t + 2.0;
			tick_at = now();
		}
		if (out_on && !path && (!play || out.lost()))
		{
			if (play) room::log("voice: the playback device is gone");
			out.stop(); out_on = false; out_retry = now() + 0.5;
		}
		if (!play && path) out_on = false;
		if (!o.on) voices.clear();
		if (t - tick_at > 0.2) tick_at = t;   // (a stall of this thread)
		for (; t >= tick_at; tick_at += kStep)
		{
			float mix[kFrame] = {};
			for (auto &[cabinet, v] : voices)
			{
				int16_t s[kFrame];
				if (!v->dec || !v->tick(s, t)) continue;
				bool silent = false;
				for (const voice::Other &w : others)
					if (w.cabinet == cabinet) { std::lock_guard<std::mutex> g(lock); silent = muted.count(w.name) != 0; }
				if (!silent) for (int i = 0; i < kFrame; i++) mix[i] += s[i] * (1.0f / 32768.0f);
			}
			if (!out_on) continue;
			int16_t s[kFrame];
			for (int i = 0; i < kFrame; i++) s[i] = int16_t(bend(mix[i] * o.volume) * 32767.0f);
			if (path) { if (file.f) file.put(s, kFrame); }
			else out.push(s, kFrame, kRate);
		}

		{
			std::lock_guard<std::mutex> g(lock);
			st.room = voice::ready();
			st.mic = mic.on;
			st.sending = talking && mic.on;
			st.test = test;
			if (leveled) st.level_db = std::max(level, st.level_db - 1.5f);
			else if (!mic.on) st.level_db = -90.0f;
			st.mic_name = mic.on ? mic.name() : std::string();
			st.problem = !mic_problem.empty() ? mic_problem : out_failed && play ? "There is no playback device: the others are not heard." : std::string();
			st.others.clear();
			for (const voice::Other &w : others)
			{
				const auto v = voices.find(w.cabinet);
				st.others.push_back({w.cabinet, w.name, v != voices.end() && v->second->speaking, muted.count(w.name) != 0});
			}
		}
		if (t >= stats_at)
		{
			const double cpu = thread_cpu();
			if (sent) room::log("voice: the last 10 seconds - %llu frames sent; this chat took %.2f %% of one core", (unsigned long long)sent, (cpu - cpu_at) * 100.0 / (t - stats_at + 10.0));
			for (auto &[cabinet, v] : voices)
				if (v->got)
				{
					room::log("voice: the last 10 seconds, cabinet %d - %llu frames came, %llu lost, %llu too late, %llu filled in; its buffer holds %d ms", cabinet,
					          (unsigned long long)v->got, (unsigned long long)v->lost, (unsigned long long)v->late, (unsigned long long)v->filled, v->target * 20);
					v->got = v->lost = v->late = v->filled = 0;
				}
			sent = 0;
			cpu_at = cpu;
			stats_at = t + 10.0;
		}
		std::unique_lock<std::mutex> g(lock);
		if (quit) break;
		// (nobody there: nothing to do but look)
		wake.wait_for(g, std::chrono::milliseconds(mic.on || out_on || !voices.empty() ? 4 : 30), [&] { return quit; });
	}
	silence();
	mic.stop();
	out.stop();
	timeEndPeriod(1);
	CoUninitialize();
}

}

void update(const Options &o, bool talk)
{
	Engine &e = engine();
	bool wake;
	{
		std::lock_guard<std::mutex> g(e.lock);
		wake = o.on && !e.opt.on;
		e.opt = o;
		e.key = talk;
		e.key_at = now();
	}
	if (o.on) e.begin();
	if (wake) e.wake.notify_all();
}
State state() { Engine &e = engine(); std::lock_guard<std::mutex> g(e.lock); return e.st; }
void test_mic(bool on)
{
	Engine &e = engine();
	{ std::lock_guard<std::mutex> g(e.lock); e.test_at = on ? now() : -100; }
	if (on) { e.begin(); e.wake.notify_all(); }
}
std::vector<std::string> devices()
{
	Engine &e = engine();
	std::vector<std::string> l;
	{ std::lock_guard<std::mutex> g(e.lock); e.devices_at = now(); l = e.list; }
	e.begin();
	e.wake.notify_all();
	return l;
}
void mute(const std::string &name, bool on)
{
	Engine &e = engine();
	std::lock_guard<std::mutex> g(e.lock);
	if (on) e.muted.insert(name); else e.muted.erase(name);
	std::string all;
	for (const std::string &n : e.muted) all += (all.empty() ? "" : "|") + n;
#ifdef _WIN32
	_putenv_s("CRUISN_VOICE_MUTED", all.c_str());
#else
	setenv("CRUISN_VOICE_MUTED", all.c_str(), 1);
#endif
}
void stop() { engine().end(); }

}

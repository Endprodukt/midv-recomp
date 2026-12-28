// A board with a scheduler of its own beside the machine's, for a sound board whose processor may run on another thread.
//
// In MAME's one schedule the devices take turns, and a board's timers cut the main CPU's time into slices. Here the board has
// its own timers and its own time. It stays up to two steps (`every`, a millisecond or two) behind the main CPU and is
// brought up to the exact time wherever the main CPU touches it (sync), so the main CPU always meets the board as it is at
// that time. What the board has for the main side meanwhile (interrupts, sound) is handed over at the next step.
//
// The steps are fixed times of the machine and every step is waited for at the one after it: what the game and the listener
// get does not depend on when the thread ran. Without the thread (threaded = false) the same steps run in place, with the
// same result to the bit.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

#include "mame_sched.h"

class SideClock
{
public:
	// deliver: called on the main side whenever the board has run and stands still: hand over what it has for the machine
	SideClock(msched::scheduler &main, const msched::attotime &every, bool threaded, std::function<void()> deliver);
	~SideClock();
	SideClock(const SideClock &) = delete;
	SideClock &operator=(const SideClock &) = delete;

	msched::scheduler &board() { return m_board; }
	// main side: the board up to the main CPU's time; it stands still from then until the next step
	void sync();
	// The machine has given the board something: the board is looked at every `every` while waiting() says so (some 60 times),
	// then - linger: an answer may come - at growing distances up to a quarter of a millisecond.
	void follow(const msched::attotime &every, std::function<bool()> waiting, bool linger);
	// main side, for a port written word by word: as sync, but a board less than a microsecond behind stays there
	void touch();
	// The board has answered the machine: they are talking (a sound loaded from the disk, piece by piece), and for the time
	// given the board keeps step within 50 us. Two steps late, each answer made such a load of Rush 2049's four times as long.
	void talk(const msched::attotime &span) { m_talk_until = std::max(m_talk_until, m_board.time() + span); }
	// the caller is the board, in its own time (on whichever thread)
	bool running() const { return s_running == this; }
	// main side: the step under way finished, the board not moved on
	void settle();

	uint64_t stat_steps = 0, stat_syncs = 0, stat_stolen = 0;   // (tests: steps handed out, direct uses, steps the main side ran itself)

private:
	enum : uint32_t { IDLE, POSTED, RUNNING, QUIT };
	void finish();
	void run_to(const msched::attotime &t);
	void step();
	void look();
	void worker();

	msched::scheduler &m_main;
	msched::scheduler m_board;
	std::function<void()> m_deliver;
	std::function<bool()> m_waiting;
	msched::timer *m_step_timer = nullptr, *m_follow_timer = nullptr, *m_stop = nullptr;
	int m_follows = 0;
	bool m_linger = false, m_posted = false;
	msched::attotime m_every, m_talk_until;
	static thread_local const SideClock *s_running;
	const bool m_threaded;
	msched::attotime m_to;   // (the step's end; the thread's from POSTED until IDLE)
	alignas(64) std::atomic<uint32_t> m_state{IDLE};
	std::thread m_thread;
};

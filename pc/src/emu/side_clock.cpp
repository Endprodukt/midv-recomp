// A board with a scheduler of its own beside the machine's -- see side_clock.h
#include "side_clock.h"

#if defined(_MSC_VER) || defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
static inline void cpu_relax() { _mm_pause(); }
#else
static inline void cpu_relax() {}
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
const msched::attotime kFollowEnd = msched::attotime::from_usec(250);
const msched::attotime kTouch = msched::attotime::from_usec(1);
const msched::attotime kTalk = msched::attotime::from_usec(50);
constexpr int kFollows = 60;   // (after that the steps are enough: the board is not listening)
}

thread_local const SideClock *SideClock::s_running = nullptr;

SideClock::SideClock(msched::scheduler &main, const msched::attotime &every, bool threaded, std::function<void()> deliver)
	: m_main(main), m_deliver(std::move(deliver)), m_threaded(threaded)
{
	m_stop = m_board.timer_alloc([](int32_t) {});
	m_step_timer = main.timer_alloc([this](int32_t) { step(); });
	m_follow_timer = main.timer_alloc([this](int32_t) { look(); });
	m_step_timer->adjust(every, 0, every);
	if (threaded) m_thread = std::thread([this] { worker(); });
}

SideClock::~SideClock()
{
	if (!m_thread.joinable()) return;
	finish();   // (nothing handed over any more: who took it may be gone)
	m_state.store(QUIT, std::memory_order_release);
	m_state.notify_one();
	m_thread.join();
}

void SideClock::look()
{
	sync();
	const bool talking = m_main.time() < m_talk_until;
	if (m_follows < kFollows && m_waiting()) m_follows++;
	else if (m_linger && m_every < kFollowEnd) { m_follows = kFollows; m_every *= 2; }
	else if (talking) m_every = kTalk;
	else return;
	m_follow_timer->adjust(talking ? std::min(m_every, kTalk) : m_every);
}

void SideClock::run_to(const msched::attotime &t)
{
	if (m_board.basetime() >= t) return;
	s_running = this;
	m_stop->adjust(t - m_board.basetime());
	while (m_board.basetime() < t) m_board.timeslice();
	s_running = nullptr;
}

void SideClock::settle()
{
	finish();
	m_deliver();
}

void SideClock::finish()
{
	if (!m_posted) return;
	m_posted = false;
	for (int spins = 0;;)
	{
		uint32_t s = m_state.load(std::memory_order_acquire);
		if (s == IDLE) break;
		// (the thread has not begun: the step is run here, the machine never waits for a thread to wake)
		if (s == POSTED && m_state.compare_exchange_strong(s, RUNNING, std::memory_order_acquire))
		{
			stat_stolen++;
			run_to(m_to);
			m_state.store(IDLE, std::memory_order_release);
			break;
		}
		if (++spins < 4000) cpu_relax(); else std::this_thread::yield();
	}
}

void SideClock::sync()
{
	if (running()) return;
	stat_syncs++;
	settle();
	run_to(m_main.time());
	m_deliver();
}

void SideClock::touch()
{
	if (running()) return;
	if (m_posted) settle();
	if (m_main.before(m_board.basetime() + kTouch)) return;
	run_to(m_main.time());
	m_deliver();
}

void SideClock::follow(const msched::attotime &every, std::function<bool()> waiting, bool linger)
{
	if (running()) return;
	if (m_follow_timer->enabled() && m_every == every && !m_follows) return;   // (just begun: a port written word by word)
	m_waiting = std::move(waiting);
	m_every = every;
	m_linger = linger;
	m_follows = 0;
	m_follow_timer->adjust(every);
}

void SideClock::step()
{
	settle();
	m_to = m_main.time();
	if (m_to < m_talk_until)
	{
		if (m_follow_timer->enabled()) return;
		m_follows = kFollows;
		m_linger = false;
		return look();
	}
	stat_steps++;
	if (!m_threaded) return run_to(m_to);
	m_posted = true;
	m_state.store(POSTED, std::memory_order_release);
	m_state.notify_one();
}

void SideClock::worker()
{
#ifdef _WIN32
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
	for (;;)
	{
		uint32_t s = m_state.load(std::memory_order_acquire);
		if (s == QUIT) return;
		if (s != POSTED) { m_state.wait(s, std::memory_order_acquire); continue; }
		if (!m_state.compare_exchange_strong(s, RUNNING, std::memory_order_acquire)) continue;
		run_to(m_to);
		m_state.store(IDLE, std::memory_order_release);
	}
}

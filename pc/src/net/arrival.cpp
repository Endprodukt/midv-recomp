#include "arrival.h"

#include "voice.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

struct ArrivalWatch::Impl
{
	SOCKET sock = INVALID_SOCKET;
	std::thread thread;
	std::mutex lock;              // held from begin() to end(): the thread notes nothing while the socket is read
	std::atomic<bool> quit{false};
	HANDLE read = nullptr;        // set by end(): what the thread saw has been read
	double at = 0;                // when the first of what waits arrived; 0 nothing noted
	uint64_t reads = 0;           // counts begin(): a moment noted for something read since is of no use
	bool held = false;

	void run()
	{
		while (!quit)
		{
			uint64_t before;
			{ std::lock_guard<std::mutex> g(lock); before = reads; }
			fd_set r;
			FD_ZERO(&r);
			FD_SET(sock, &r);
			timeval tv{0, 50000};
			const int n = select(0, &r, nullptr, nullptr, &tv);
			if (quit) break;
			if (n <= 0) { if (n < 0) Sleep(20); continue; }
			const double t = ArrivalWatch::now();
			bool wait = false;
			{
				std::lock_guard<std::mutex> g(lock);
				if (reads == before) { if (at == 0) at = t; wait = true; }   // (read in between: it may be something newer that waits now)
			}
			if (wait) WaitForSingleObject(read, 50);
		}
	}
};

ArrivalWatch::ArrivalWatch() {}
ArrivalWatch::~ArrivalWatch() { stop(); }

double ArrivalWatch::now()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void ArrivalWatch::start(uintptr_t sock)
{
	stop();
	m = std::make_unique<Impl>();
	m->sock = SOCKET(sock);
	m->read = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	m->thread = std::thread([this] { m->run(); });
}

void ArrivalWatch::stop()
{
	if (!m) return;
	if (m->held) { m->held = false; m->lock.unlock(); }
	m->quit = true;
	if (m->read) SetEvent(m->read);
	if (m->thread.joinable()) m->thread.join();
	if (m->read) CloseHandle(m->read);
	m.reset();
}

double ArrivalWatch::begin()
{
	if (!m || m->held) return 0;
	m->lock.lock();
	m->held = true;
	const double t = m->at;
	m->at = 0;
	m->reads++;
	return t;
}

void ArrivalWatch::end()
{
	if (!m || !m->held) return;
	m->held = false;
	m->lock.unlock();
	SetEvent(m->read);
}

struct DatagramReader::Impl
{
	SOCKET sock = INVALID_SOCKET;
	std::thread thread;
	std::mutex lock;
	std::atomic<bool> quit{false};
	std::vector<Datagram> read;

	void run()
	{
		while (!quit)
		{
			fd_set r;
			FD_ZERO(&r);
			FD_SET(sock, &r);
			timeval tv{0, 50000};
			const int n = select(0, &r, nullptr, nullptr, &tv);
			if (quit) break;
			if (n <= 0) { if (n < 0) Sleep(20); continue; }
			const double t = ArrivalWatch::now();
			for (int k = 0; k < 64; k++)
			{
				char q[1500];
				sockaddr_in from{};
				int flen = sizeof from;
				const int got = recvfrom(sock, q, sizeof q, 0, reinterpret_cast<sockaddr *>(&from), &flen);
				if (got <= 0) break;
				if (uint8_t(q[0]) == 0xd8 && voice::arrived(reinterpret_cast<const uint8_t *>(q), size_t(got), from.sin_addr.s_addr, from.sin_port, t)) continue;   // (the voice chat's: passed on here, at once)
				std::lock_guard<std::mutex> g(lock);
				// (a game that loads a track takes nothing for seconds: what comes then is dropped, as Windows did)
				if (read.size() < 1024) read.push_back({t, from.sin_addr.s_addr, from.sin_port, std::vector<uint8_t>(q, q + got)});
			}
		}
	}
};

DatagramReader::DatagramReader() {}
DatagramReader::~DatagramReader() { stop(); }

void DatagramReader::start(uintptr_t sock)
{
	stop();
	m = std::make_unique<Impl>();
	m->sock = SOCKET(sock);
	m->thread = std::thread([this] { m->run(); });
}

void DatagramReader::stop()
{
	if (!m) return;
	m->quit = true;
	if (m->thread.joinable()) m->thread.join();
	m.reset();
}

void DatagramReader::take(std::vector<Datagram> &out)
{
	out.clear();
	if (!m) return;
	std::lock_guard<std::mutex> g(m->lock);
	out.swap(m->read);
}

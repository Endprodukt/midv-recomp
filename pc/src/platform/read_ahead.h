// Reads a disk image once through in the background, so that Windows holds it in its file cache when the game asks for a
// part of it. The game's reads run on the game's thread, and a drive that has gone to sleep in between takes its time to
// answer: San Francisco Rush 2049 streams its music from the disk every 16 frames, and in its menus one frame in 16 took
// 50 to 73 ms on an NVMe drive - none of them with the image in the cache (measured, 26 December 2026; docs/RUSH2049.md).
// The memory stays Windows' to give away; a PC with little of it free is left alone.
#pragma once

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

class ReadAhead
{
public:
	~ReadAhead() { stop(); }
	void start(const std::string &path)
	{
		stop();
		m_stop = false;
		m_thread = std::thread([this, path] { run(path); });
	}
	void stop()
	{
		m_stop = true;
		if (m_thread.joinable()) m_thread.join();
	}
	// for recomp.log: megabytes read, the seconds it took, and whether the image is through
	double megabytes() const { return double(m_bytes.load()) / 1048576.0; }
	double seconds() const { return m_seconds.load(); }
	bool done() const { return m_done.load(); }

private:
	void run(const std::string &path)
	{
		HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
		if (f == INVALID_HANDLE_VALUE) return;
		LARGE_INTEGER size{};
		MEMORYSTATUSEX mem{};
		mem.dwLength = sizeof(mem);
		// (twice the image free, and a gigabyte)
		if (GetFileSizeEx(f, &size) && GlobalMemoryStatusEx(&mem) && mem.ullAvailPhys > 2 * uint64_t(size.QuadPart) + (1ull << 30))
		{
			// (the game's own reads first)
			FILE_IO_PRIORITY_HINT_INFO low{};
			low.PriorityHint = IoPriorityHintLow;
			SetFileInformationByHandle(f, FileIoPriorityHintInfo, &low, sizeof(low));
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
			const auto t0 = std::chrono::steady_clock::now();
			std::vector<uint8_t> buf(1 << 20);
			DWORD got = 0;
			while (!m_stop && ReadFile(f, buf.data(), DWORD(buf.size()), &got, nullptr) && got) m_bytes += got;
			m_done = m_bytes.load() == uint64_t(size.QuadPart);
			m_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
		}
		CloseHandle(f);
	}

	std::thread m_thread;
	std::atomic<bool> m_stop{false}, m_done{false};
	std::atomic<uint64_t> m_bytes{0};
	std::atomic<double> m_seconds{0.0};
};

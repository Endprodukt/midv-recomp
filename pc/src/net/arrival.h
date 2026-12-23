// When what waits on a socket arrived.
//
// The games and the launcher look at their sockets once a frame, so a time taken at the read is up to a frame late -
// too coarse for a ping. A thread of its own waits on the socket and notes the moment it has something to read; it reads
// nothing itself. Around a read of everything that waits: begin() gives the moment the first of it arrived (0 when not
// known), end() lets the thread watch again. (23 December 2026: the ping read up to a frame too high on each side.)
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

class ArrivalWatch
{
public:
	ArrivalWatch();
	~ArrivalWatch();
	void start(uintptr_t sock);   // (a socket this object does not own; stop() before it is closed, or right after)
	void stop();
	double begin();
	void end();
	static double now();          // seconds, the clock of begin()

private:
	struct Impl;
	std::unique_ptr<Impl> m;
};

// The same for a socket of datagrams, where every datagram's moment is wanted: the thread reads them itself and keeps
// them, each with the moment it arrived, until take() hands them over in their order. (Sending stays with the caller.)
class DatagramReader
{
public:
	struct Datagram { double arrived; uint32_t ip; uint16_t port; std::vector<uint8_t> bytes; };   // (ip and port as the socket gives them, network order)
	DatagramReader();
	~DatagramReader();
	void start(uintptr_t sock);   // (a non-blocking socket this object does not own; stop() before it is closed)
	void stop();
	void take(std::vector<Datagram> &out);

private:
	struct Impl;
	std::unique_ptr<Impl> m;
};

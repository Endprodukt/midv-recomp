// A direct line between two PCs behind routers (docs/NETWORK.md, "Public rooms"), without a port forwarded: both sides
// send to each other's outside address at the same time, and each router takes the other's datagrams for answers.
//
// Neither the waiting room nor the link of the games knows of it. The guest's end listens on this PC (127.0.0.1, TCP and
// UDP on one port) and they connect there as to a host in the same network; the host's end connects to the room's port on
// its own PC, once for every connection of a guest. Between the two everything goes over one UDP path, sealed (seal.h):
// the datagrams as they are, the TCP connections as numbered pieces that are sent again when they are lost.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "seal.h"

class Tunnel
{
public:
	Tunnel();
	~Tunnel();
	// host: room_port is where the waiting room and later the game listen on this PC. guest (room_port 0): local_port()
	bool start(int room_port, std::string &error);
	void stop();                    // what is under way goes out first (up to a second), then the other side is told
	bool running() const { return m_thread.joinable(); }

	// This PC's addresses for the other side ("ip:port", the port of this line's socket): in its own network, its IPv6
	// address, and the router's outside address, which STUN servers tell. asked(): that answer is there, or not coming.
	std::vector<std::string> addresses();
	bool asked();
	// the router gives every connection another outside port: the other side cannot know which (a line may still come about)
	bool strict_router();
	void add_address(const std::string &a);   // (opened on the router by UPnP)
	int port() const { return m_port; }
	int local_port() const { return m_local_port; }

	// the other side, with the keys for what goes there and what comes from there; punching starts at once
	// (the answer: how many of the addresses can be tried at all)
	int add_peer(uint32_t id, const seal::Key &to, const seal::Key &from, const std::vector<std::string> &addresses);
	enum class Peer { None, Trying, Connected, Lost };
	Peer peer(uint32_t id);
	int connected();                // how many are

	struct Impl;

private:
	std::unique_ptr<Impl> m;
	std::thread m_thread;
	int m_port = 0, m_local_port = 0;
};

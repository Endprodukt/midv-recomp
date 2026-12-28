// The voice chat's way between the players of a room (docs/NETWORK.md, "Voice chat"): which datagram goes to whom. What is
// in them - the microphone, the codec, the sound - is src/audio/voice_chat.h's.
//
// Voice has no connection of its own: it goes as datagrams of its own kind over the socket that is there already, the
// waiting room's (waitroom.h) and in the race the link's (machine/vunit_comm.h), and so through a public room's direct line
// (tunnel.h) as well. The host passes each player's voice on to the others. All of that happens on the thread that reads
// the socket (arrival.h's DatagramReader), not once a picture: a game that loads or stands in its menu holds nobody up,
// and nothing of the games' own traffic waits for a voice. A lost datagram is not sent again.
//
// Datagram: D8, 01, the connection's key (4 bytes; the host makes one for each guest and tells it over TCP, to a program
// that has said it knows the voice chat: an older one never gets any of this), the speaker's cabinet (1; the host's word
// counts), flags (1), the frame's number (2), then the frame - or with kHello the speaker's name, once a second, which also
// opens the way back through the guest's router.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace voice {

enum : uint8_t { kEnd = 1, kStart = 2, kHello = 4, kListens = 8, kBye = 16 };   // (kEnd: the last frame of what was said)
constexpr size_t kHead = 10, kFrameMost = 400;

// who carries the voice now, as the chat's Way (chat.h)
enum class Way { None, Room, Link };
struct Peer { uint32_t key; int cabinet; uint32_t ip; uint16_t port; };   // (address: a guest's peer is the host, whose it knows; a host learns its guests')
uint32_t new_key();
// called again and again by the way's side: what it is like now. me: this player's cabinet
void line(Way way, uintptr_t sock, bool host, int me, const std::string &name, const std::vector<Peer> &peers);
void off(Way way);          // (before its socket is closed: nothing is sent on it any more when this returns)
bool arrived(const uint8_t *d, size_t n, uint32_t ip, uint16_t port, double at);   // (the reading thread) true: it was voice

// ---- the voice chat's side
struct Packet { int cabinet; uint8_t flags; uint16_t number; double due; std::vector<uint8_t> frame; };
struct Other { int cabinet; std::string name; };
bool ready();               // there is somebody whose program has the voice chat, and a way to them
int generation();           // counts the ways: another number, another room or its game
void listens(bool on);      // this player's voice chat is on: the others' voices are wanted
void tick();                // the hellos
bool say(uint8_t flags, uint16_t number, const uint8_t *frame, size_t n);   // to everyone who listens; false: nobody does
void take(std::vector<Packet> &out);
std::vector<Other> others();   // who has the voice chat on right now

}

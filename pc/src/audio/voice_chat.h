// The voice chat of the rooms: the microphone, the codec, the others' voices (docs/NETWORK.md, "Voice chat"). Which way they
// go is net/voice.h's.
//
// A thread of its own does all of it, in the launcher and in the running game alike: the microphone's sound in frames of
// 20 ms through Opus to the others; what comes from them through a buffer for each speaker, which gives the line's
// unevenness time, into a sound stream of its own beside the game's (Windows and the sound server mix them). The game's
// own thread only says each picture what is set and whether the key is held, and reads who speaks.
//
// The microphone is open only while voice chat is on, not muted, and somebody in the room can hear it - or while the
// player tests it, and then nothing is sent.
#pragma once

#include <string>
#include <vector>

namespace voice_chat {

constexpr float kGateOff = -70.0f;
struct Options
{
	bool on = false;
	bool push_to_talk = true;
	bool mic_off = false;          // this player's microphone is muted
	std::string device;            // AudioIn's name; empty: the system's default one
	float mic_volume = 1.0f;       // 0..3
	float volume = 1.0f;           // of the others, 0..2
	float gate_db = -45.0f;        // the noise threshold: only what is louder is sent; kGateOff: everything
	bool hidden = false;           // a test without a window: no device at all (see voice_chat.cpp for a test's own sound)
	bool shown = true;             // this picture can show who speaks; where nothing can, only push to talk sends
};
struct Speaker { int cabinet; std::string name; bool speaking, muted; };
struct State
{
	bool room = false;             // a room or its game, and the host's program has the voice chat
	bool mic = false;              // the microphone is open
	bool sending = false;          // ...and what it hears goes out now
	bool test = false;
	float level_db = -90.0f;       // what it hears
	std::string mic_name, problem; // (problem: why there is no microphone, or no sound)
	std::vector<Speaker> others;   // who has the voice chat on
};

void update(const Options &o, bool talk);   // once a picture. talk: the key is held
State state();
void test_mic(bool on);        // called while the page with the test is shown; ends by itself when it is not any more
std::vector<std::string> devices();        // the microphones; asked anew every two seconds while this is called
void mute(const std::string &name, bool on);   // one of the others, for this player alone
void stop();                   // the program ends

}

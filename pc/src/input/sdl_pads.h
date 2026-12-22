// Gamepads read through SDL3 (third_party/SDL3): the pads Windows itself reads badly or without rumble - the Switch Pro
// Controller and Joy-Cons, DualShock 4 / DualSense (with rumble), 8BitDo, Steam and other HID pads. Only SDL's own HID
// drivers are used: Xbox pads stay with XInput and wheels with DirectInput (their force feedback), so nothing is read twice.
// SDL3.dll is loaded when the input starts, from the program's folder; without it everything works as before.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sdl_pads {

struct Pad
{
	uint32_t id = 0;          // SDL's instance id (stays while the pad is attached)
	std::string name;         // SDL's product name
	std::string kind;         // "Switch Pro Controller", "DualSense", ... (the binding name; DeviceInfo::kind)
	uint16_t vendor = 0, product = 0;
	bool rumble = false;
};

// Starts SDL's gamepad part (counted: every start needs a stop). false, with the reason, if SDL3.dll is missing or refuses.
bool start(std::string &why);
void stop();
bool running();
std::string version();        // "3.4.10", empty if not running

// The pads attached now; new ones are opened, gone ones closed.
std::vector<Pad> list();
// As an Xbox pad: axes lx ly rx ry (-1..1, up negative) lt rt (-1 released .. +1 pressed), buttons A B X Y LB RB Back Start
// LS RS Home (by position: the bottom face button is A), the d-pad as a hat (hundredths of a degree, -1 centred).
// false if the pad is gone.
bool read(uint32_t id, float axis[6], uint8_t button[11], int &pov);
// 0..1 each, held until changed (SDL ends a rumble after about a minute: read() sends it again before that)
void rumble(uint32_t id, float low, float high);
// The layout of a pad DirectInput reads (USB ids), from SDL's list of known pads - about 300 in SDL3.dll, and those of a
// gamecontrollerdb.txt beside the program (the community's list, SDL's format): the fields as SDL writes them
// ("a:b1,b:b2,...,leftx:a0,..."), `name` the pad's name there. Empty if the list does not have the pad or SDL is not running.
std::string mapping_for(uint16_t vendor, uint16_t product, std::string &name);

} // namespace sdl_pads

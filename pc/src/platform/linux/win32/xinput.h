// (no XInput on Linux: every pad is read through SDL, ../../../input/sdl_pads.cpp)
#pragma once
#include "windows.h"
#define XUSER_MAX_COUNT 4
#define XINPUT_GAMEPAD_DPAD_UP 0x1
#define XINPUT_GAMEPAD_DPAD_DOWN 0x2
#define XINPUT_GAMEPAD_DPAD_LEFT 0x4
#define XINPUT_GAMEPAD_DPAD_RIGHT 0x8
#define XINPUT_GAMEPAD_START 0x10
#define XINPUT_GAMEPAD_BACK 0x20
#define XINPUT_GAMEPAD_LEFT_THUMB 0x40
#define XINPUT_GAMEPAD_RIGHT_THUMB 0x80
#define XINPUT_GAMEPAD_LEFT_SHOULDER 0x100
#define XINPUT_GAMEPAD_RIGHT_SHOULDER 0x200
#define XINPUT_GAMEPAD_A 0x1000
#define XINPUT_GAMEPAD_B 0x2000
#define XINPUT_GAMEPAD_X 0x4000
#define XINPUT_GAMEPAD_Y 0x8000
struct XINPUT_GAMEPAD { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; };
struct XINPUT_STATE { DWORD dwPacketNumber; XINPUT_GAMEPAD Gamepad; };
struct XINPUT_VIBRATION { WORD wLeftMotorSpeed, wRightMotorSpeed; };
inline DWORD XInputGetState(DWORD, XINPUT_STATE *) { return ERROR_DEVICE_NOT_CONNECTED; }
inline DWORD XInputSetState(DWORD, XINPUT_VIBRATION *) { return ERROR_DEVICE_NOT_CONNECTED; }

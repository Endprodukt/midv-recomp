#pragma once
#include "windows.h"
#define SND_ASYNC 1
#define SND_NODEFAULT 2
#define SND_MEMORY 4
inline UINT timeBeginPeriod(UINT) { return 0; }
inline UINT timeEndPeriod(UINT) { return 0; }
BOOL PlaySoundA(LPCSTR wav, HMODULE, DWORD flags);   // (audio.cpp: a wave file in memory, or nullptr to stop)

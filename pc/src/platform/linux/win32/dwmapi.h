#pragma once
#include "windows.h"
// (the desktop's composition clock has no counterpart; the callers go by the display's refresh rate then)
#define DWMWA_CLOAK 13
struct UNSIGNED_RATIO { UINT32 uiNumerator, uiDenominator; };
struct DWM_TIMING_INFO { UINT32 cbSize; UNSIGNED_RATIO rateRefresh; ULONGLONG qpcRefreshPeriod; UNSIGNED_RATIO rateCompose; ULONGLONG qpcVBlank, cRefresh; };
inline HRESULT DwmGetCompositionTimingInfo(HWND, DWM_TIMING_INFO *) { return E_FAIL; }
inline HRESULT DwmSetWindowAttribute(HWND, DWORD, LPCVOID, DWORD) { return E_FAIL; }

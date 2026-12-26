#pragma once
#include "windows.h"
#define OFN_HIDEREADONLY 4
#define OFN_NOCHANGEDIR 8
#define OFN_PATHMUSTEXIST 0x800
#define OFN_FILEMUSTEXIST 0x1000
struct OPENFILENAMEA { DWORD lStructSize; HWND hwndOwner; LPCSTR lpstrFilter; LPSTR lpstrFile; DWORD nMaxFile; LPCSTR lpstrInitialDir, lpstrTitle; DWORD Flags; };
BOOL GetOpenFileNameA(OPENFILENAMEA *o);
inline DWORD CommDlgExtendedError() { return 0; }

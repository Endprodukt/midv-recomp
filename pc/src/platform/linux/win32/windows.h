// The part of the Windows interface the programs use, for the Linux build (CMakeLists.txt puts this folder on the include
// path there; the Windows build never sees it). The programs keep their one source: what they ask Windows for is answered
// here - files, time, threads and processes by ../base.cpp, windows, messages, OpenGL contexts and dialogs by ../window.cpp
// (SDL3), sound by ../audio.cpp, wheels by ../input.cpp. Only what is used is here; a function that has no counterpart
// on Linux says "not there", as Windows does on a PC without it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <strings.h>

#define WINAPI
#define CALLBACK
#define APIENTRY
#define CONST const
#define TRUE 1
#define FALSE 0
#define MAX_PATH 1024
#define INFINITE 0xFFFFFFFFu
#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(intptr_t(-1)))

using BYTE = uint8_t; using WORD = uint16_t; using USHORT = uint16_t; using SHORT = int16_t; using WCHAR = wchar_t;
using DWORD = uint32_t; using ULONG = uint32_t; using LONG = int32_t; using UINT = unsigned; using UINT32 = uint32_t; using BOOL = int; using INT = int;
using ULONGLONG = uint64_t; using LONGLONG = int64_t; using DWORD64 = uint64_t; using ULONG64 = uint64_t; using DWORD_PTR = uintptr_t;
using WPARAM = uintptr_t; using LPARAM = intptr_t; using LRESULT = intptr_t; using LONG_PTR = intptr_t; using ULONG_PTR = uintptr_t; using UINT_PTR = uintptr_t;
using HRESULT = int32_t; using ATOM = uint16_t; using COLORREF = uint32_t; using CHAR = char; using VOID = void; using SIZE_T = size_t;
using LPVOID = void *; using LPCVOID = const void *; using LPSTR = char *; using LPCSTR = const char *; using LPWSTR = wchar_t *; using LPCWSTR = const wchar_t *;
using LPDWORD = DWORD *; using PVOID = void *; using LPBYTE = BYTE *;

using HANDLE = void *;
#define MIDV_HANDLE(n) struct n##__; using n = n##__ *
MIDV_HANDLE(HWND); MIDV_HANDLE(HDC); MIDV_HANDLE(HGLRC); MIDV_HANDLE(HINSTANCE); MIDV_HANDLE(HICON); MIDV_HANDLE(HMONITOR);
MIDV_HANDLE(HRSRC); MIDV_HANDLE(HMENU);
#undef MIDV_HANDLE
using HMODULE = HINSTANCE; using HCURSOR = HICON; using HGLOBAL = HANDLE; using HGDIOBJ = HANDLE; using HBITMAP = HANDLE; using HBRUSH = HANDLE; using HFONT = HANDLE;
using FARPROC = void (*)();

union LARGE_INTEGER { struct { DWORD LowPart; LONG HighPart; }; LONGLONG QuadPart; };
struct FILETIME { DWORD dwLowDateTime, dwHighDateTime; };
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
struct RECT { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
struct SIZE { LONG cx, cy; };
using LPRECT = RECT *;
struct GUID { uint32_t Data1; uint16_t Data2, Data3; uint8_t Data4[8]; };
inline bool operator==(const GUID &a, const GUID &b) { return std::memcmp(&a, &b, sizeof(GUID)) == 0; }
inline bool operator!=(const GUID &a, const GUID &b) { return !(a == b); }
using IID = GUID; using CLSID = GUID; using REFGUID = const GUID &; using REFIID = const GUID &; using REFCLSID = const GUID &;

#define LOWORD(l) (WORD(uint32_t(l) & 0xffff))
#define HIWORD(l) (WORD((uint32_t(l) >> 16) & 0xffff))
#define MAKEWORD(a, b) (WORD(((a) & 0xff) | (((b) & 0xff) << 8)))
#define MAKELPARAM(l, h) (LPARAM(uint32_t(uint16_t(l)) | (uint32_t(uint16_t(h)) << 16)))
#define MAKEINTRESOURCEA(i) (reinterpret_cast<LPCSTR>(uintptr_t(WORD(i))))

#define S_OK 0
#define S_FALSE 1
#define E_FAIL HRESULT(0x80004005)
#define E_NOTIMPL HRESULT(0x80004001)
#define E_NOINTERFACE HRESULT(0x80004002)
#define SUCCEEDED(hr) (HRESULT(hr) >= 0)
#define FAILED(hr) (HRESULT(hr) < 0)
#define ERROR_SUCCESS 0
#define NO_ERROR 0
#define ERROR_DEVICE_NOT_CONNECTED 1167

// ---- files and folders (backslashes and the letters' case are put right: base.cpp)
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000
#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_COPY_ALLOWED 2
#define STD_INPUT_HANDLE DWORD(-10)
#define STD_OUTPUT_HANDLE DWORD(-11)
#define STD_ERROR_HANDLE DWORD(-12)
struct SECURITY_ATTRIBUTES { DWORD nLength; LPVOID lpSecurityDescriptor; BOOL bInheritHandle; };
struct WIN32_FILE_ATTRIBUTE_DATA { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow; };
struct WIN32_FIND_DATAA { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow; char cFileName[260]; };
enum GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard };
enum FILE_INFO_BY_HANDLE_CLASS { FileIoPriorityHintInfo };
enum PRIORITY_HINT { IoPriorityHintLow };
struct FILE_IO_PRIORITY_HINT_INFO { PRIORITY_HINT PriorityHint; };
DWORD GetFileAttributesA(LPCSTR path);
DWORD GetFileAttributesW(LPCWSTR path);
BOOL GetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID out);
BOOL CreateDirectoryA(LPCSTR path, SECURITY_ATTRIBUTES *);
BOOL RemoveDirectoryA(LPCSTR path);
BOOL DeleteFileA(LPCSTR path);
BOOL MoveFileA(LPCSTR from, LPCSTR to);
BOOL MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags);
HANDLE FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *fd);
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd);
BOOL FindClose(HANDLE h);
HANDLE CreateFileA(LPCSTR path, DWORD access, DWORD share, SECURITY_ATTRIBUTES *, DWORD how, DWORD flags, HANDLE);
BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER *size);
BOOL ReadFile(HANDLE h, LPVOID data, DWORD size, DWORD *got, LPVOID);
BOOL WriteFile(HANDLE h, LPCVOID data, DWORD size, DWORD *put, LPVOID);
BOOL SetFileInformationByHandle(HANDLE h, FILE_INFO_BY_HANDLE_CLASS, LPVOID, DWORD);
HANDLE GetStdHandle(DWORD which);

// ---- time
BOOL QueryPerformanceCounter(LARGE_INTEGER *t);
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f);
DWORD GetTickCount();
ULONGLONG GetTickCount64();
void GetLocalTime(SYSTEMTIME *t);
void Sleep(DWORD ms);
inline void YieldProcessor() { __builtin_ia32_pause(); }

// ---- events, threads, processes, jobs
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define WAIT_FAILED 0xFFFFFFFFu
#define THREAD_PRIORITY_LOWEST (-2)
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define CREATE_NO_WINDOW 0x08000000
#define CREATE_SUSPENDED 0x4
#define CREATE_BREAKAWAY_FROM_JOB 0x01000000
#define BELOW_NORMAL_PRIORITY_CLASS 0x4000
#define STARTF_USESHOWWINDOW 1
#define STARTF_USESTDHANDLES 0x100
#define JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE 0x2000
enum JOBOBJECTINFOCLASS { JobObjectExtendedLimitInformation };
struct JOBOBJECT_EXTENDED_LIMIT_INFORMATION { struct { DWORD LimitFlags; } BasicLimitInformation; };
struct STARTUPINFOA { DWORD cb, dwFlags; WORD wShowWindow; HANDLE hStdInput, hStdOutput, hStdError; };
struct PROCESS_INFORMATION { HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId; };
struct SYSTEM_INFO { DWORD dwNumberOfProcessors, dwPageSize; };
struct MEMORYSTATUSEX { DWORD dwLength, dwMemoryLoad; ULONGLONG ullTotalPhys, ullAvailPhys; };
struct TP_CALLBACK_INSTANCE; using PTP_CALLBACK_INSTANCE = TP_CALLBACK_INSTANCE *; using PTP_SIMPLE_CALLBACK = void (*)(PTP_CALLBACK_INSTANCE, PVOID);
HANDLE CreateEventA(SECURITY_ATTRIBUTES *, BOOL manual, BOOL set, LPCSTR);
inline HANDLE CreateEventW(SECURITY_ATTRIBUTES *s, BOOL manual, BOOL set, LPCWSTR) { return CreateEventA(s, manual, set, nullptr); }
BOOL SetEvent(HANDLE h);
BOOL ResetEvent(HANDLE h);
BOOL CloseHandle(HANDLE h);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
DWORD WaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms);
HANDLE GetCurrentThread();
HANDLE GetCurrentProcess();
DWORD GetCurrentProcessId();
DWORD GetCurrentThreadId();
BOOL SetThreadPriority(HANDLE thread, int priority);
inline BOOL SetThreadPriority(unsigned long, int) { return TRUE; }   // (std::thread's native handle: the system's own scheduling)
BOOL TrySubmitThreadpoolCallback(PTP_SIMPLE_CALLBACK fn, PVOID arg, PVOID);
BOOL CreateProcessA(LPCSTR program, LPSTR cmd, SECURITY_ATTRIBUTES *, SECURITY_ATTRIBUTES *, BOOL inherit, DWORD flags, LPVOID env, LPCSTR cwd, STARTUPINFOA *si, PROCESS_INFORMATION *pi);
DWORD ResumeThread(HANDLE);
BOOL GetExitCodeProcess(HANDLE h, DWORD *code);
BOOL TerminateProcess(HANDLE h, UINT code);
HANDLE CreateJobObjectA(SECURITY_ATTRIBUTES *, LPCSTR);
BOOL SetInformationJobObject(HANDLE, JOBOBJECTINFOCLASS, LPVOID, DWORD);
BOOL AssignProcessToJobObject(HANDLE job, HANDLE process);
BOOL TerminateJobObject(HANDLE job, UINT code);
LPSTR GetEnvironmentStringsA();
BOOL FreeEnvironmentStringsA(LPSTR);
void GetSystemInfo(SYSTEM_INFO *si);
BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX *m);
inline LONG InterlockedExchange(LONG volatile *p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }

// (the processors' classes: Linux chooses the cores itself, nothing is told)
struct PROCESSOR_NUMBER { WORD Group; BYTE Number, Reserved; };
enum CPU_SET_INFORMATION_TYPE { CpuSetInformation };
struct SYSTEM_CPU_SET_INFORMATION { DWORD Size; CPU_SET_INFORMATION_TYPE Type; struct { DWORD Id; WORD Group; BYTE LogicalProcessorIndex, CoreIndex, LastLevelCacheIndex, NumaNodeIndex, EfficiencyClass; } CpuSet; };
using PSYSTEM_CPU_SET_INFORMATION = SYSTEM_CPU_SET_INFORMATION *;
inline BOOL GetSystemCpuSetInformation(PSYSTEM_CPU_SET_INFORMATION, ULONG, ULONG *len, HANDLE, ULONG) { *len = 0; return FALSE; }
inline void GetCurrentProcessorNumberEx(PROCESSOR_NUMBER *n) { *n = PROCESSOR_NUMBER{}; }

// ---- memory
#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_RELEASE 0x8000
#define PAGE_READWRITE 4
#define PAGE_EXECUTE_READWRITE 0x40
LPVOID VirtualAlloc(LPVOID at, size_t size, DWORD type, DWORD protect);
BOOL VirtualFree(LPVOID at, size_t size, DWORD type);
inline BOOL FlushInstructionCache(HANDLE, LPCVOID, size_t) { return TRUE; }   // (x86: nothing to flush)

// ---- modules (the recompiled games' .so files; "user32.dll" and its kind: the few functions asked for by name)
#define LOAD_WITH_ALTERED_SEARCH_PATH 8
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 2
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 4
HMODULE LoadLibraryA(LPCSTR path);
HMODULE LoadLibraryExW(LPCWSTR path, HANDLE, DWORD);
FARPROC GetProcAddress(HMODULE h, LPCSTR name);
BOOL FreeLibrary(HMODULE h);
HMODULE GetModuleHandleA(LPCSTR name);
#define GetModuleHandle GetModuleHandleA
BOOL GetModuleHandleExA(DWORD flags, LPCSTR at, HMODULE *h);
DWORD GetModuleFileNameA(HMODULE h, LPSTR out, DWORD size);
DWORD GetModuleFileNameW(HMODULE h, LPWSTR out, DWORD size);
DWORD GetLastError();

// ---- text
#define CP_ACP 0
#define CP_UTF8 65001
int MultiByteToWideChar(UINT cp, DWORD, LPCSTR s, int n, LPWSTR out, int size);
int WideCharToMultiByte(UINT cp, DWORD, LPCWSTR s, int n, LPSTR out, int size, LPCSTR, BOOL *);
void OutputDebugStringA(LPCSTR);

// ---- a crash (game_log.cpp): the signals told as Windows' exceptions
#define EXCEPTION_ACCESS_VIOLATION 0xC0000005u
#define EXCEPTION_CONTINUE_SEARCH 0
#define EXCEPTION_EXECUTE_HANDLER 1
struct EXCEPTION_RECORD { DWORD ExceptionCode; DWORD NumberParameters; PVOID ExceptionAddress; ULONG_PTR ExceptionInformation[15]; };
struct EXCEPTION_POINTERS { EXCEPTION_RECORD *ExceptionRecord; PVOID ContextRecord; };
using LPTOP_LEVEL_EXCEPTION_FILTER = LONG (*)(EXCEPTION_POINTERS *);
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER f);
USHORT RtlCaptureStackBackTrace(DWORD skip, DWORD n, PVOID *frames, DWORD *);
struct OSVERSIONINFOW { DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber; };

// ---- windows and messages
#define WS_OVERLAPPED 0x00000000u
#define WS_POPUP 0x80000000u
#define WS_VISIBLE 0x10000000u
#define WS_CAPTION 0x00C00000u
#define WS_THICKFRAME 0x00040000u
#define WS_OVERLAPPEDWINDOW 0x00CF0000u
#define CW_USEDEFAULT int(0x80000000)
#define GWL_STYLE (-16)
#define GWLP_USERDATA (-21)
#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define SW_SHOW 5
#define SWP_NOSIZE 1
#define SWP_NOMOVE 2
#define SWP_NOZORDER 4
#define SWP_NOOWNERZORDER 0x200
#define SWP_NOACTIVATE 0x10
#define SWP_FRAMECHANGED 0x20
#define SWP_SHOWWINDOW 0x40
#define HWND_TOP HWND(nullptr)
#define HWND_BROADCAST (reinterpret_cast<HWND>(uintptr_t(0xffff)))
#define PM_REMOVE 1
#define QS_ALLINPUT 0x4FF
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SMTO_ABORTIFHUNG 2
#define WM_DESTROY 0x0002
#define WM_SIZE 0x0005
#define WM_SETFOCUS 0x0007
#define WM_KILLFOCUS 0x0008
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_QUIT 0x0012
#define WM_ERASEBKGND 0x0014
#define WM_SETCURSOR 0x0020
#define WM_COPYDATA 0x004A
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSKEYUP 0x0105
#define WM_SYSCOMMAND 0x0112
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_MOUSEWHEEL 0x020A
#define WM_MOUSEHWHEEL 0x020E
#define WM_DPICHANGED 0x02E0
#define SC_KEYMENU 0xF100
#define HTCLIENT 1
#define WHEEL_DELTA 120
#define IDC_ARROW MAKEINTRESOURCEA(32512)
#define MB_OK 0
#define MB_OKCANCEL 1
#define MB_YESNO 4
#define MB_ICONERROR 0x10
#define MB_ICONQUESTION 0x20
#define MB_ICONWARNING 0x30
#define MB_ICONINFORMATION 0x40
#define MB_TASKMODAL 0x2000
#define IDOK 1
#define IDCANCEL 2
#define IDYES 6
#define IDNO 7
using WNDPROC = LRESULT (*)(HWND, UINT, WPARAM, LPARAM);
struct WNDCLASSA { UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPCSTR lpszMenuName, lpszClassName; };
struct MSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; };
struct WINDOWPLACEMENT { UINT length, flags, showCmd; POINT ptMinPosition, ptMaxPosition; RECT rcNormalPosition; };
struct COPYDATASTRUCT { ULONG_PTR dwData; DWORD cbData; PVOID lpData; };
ATOM RegisterClassA(const WNDCLASSA *wc);
BOOL UnregisterClassA(LPCSTR name, HINSTANCE);
HWND CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h, HWND owner, HMENU, HINSTANCE, LPVOID);
#define CreateWindowA(cls, title, style, x, y, w, h, owner, menu, inst, param) CreateWindowExA(0, cls, title, style, x, y, w, h, owner, menu, inst, param)
BOOL DestroyWindow(HWND h);
BOOL ShowWindow(HWND h, int how);
BOOL IsWindowVisible(HWND h);
LRESULT DefWindowProcA(HWND h, UINT m, WPARAM w, LPARAM l);
BOOL PeekMessageA(MSG *m, HWND, UINT, UINT, UINT remove);
#define PeekMessage PeekMessageA
inline BOOL TranslateMessage(const MSG *) { return FALSE; }
LRESULT DispatchMessageA(const MSG *m);
#define DispatchMessage DispatchMessageA
BOOL PostMessageA(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT SendMessageA(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT SendMessageTimeoutA(HWND h, UINT m, WPARAM w, LPARAM l, UINT, UINT, DWORD_PTR *);
void PostQuitMessage(int code);
UINT RegisterWindowMessageA(LPCSTR name);
DWORD MsgWaitForMultipleObjects(DWORD, const HANDLE *, BOOL, DWORD ms, DWORD);
BOOL GetClientRect(HWND h, RECT *r);
BOOL ClientToScreen(HWND h, POINT *p);
BOOL AdjustWindowRect(RECT *r, DWORD style, BOOL menu);
LONG_PTR GetWindowLongPtrA(HWND h, int what);
LONG_PTR SetWindowLongPtrA(HWND h, int what, LONG_PTR v);
#define SetWindowLong(h, what, v) SetWindowLongPtrA(h, what, LONG_PTR(DWORD(v)))
BOOL SetWindowPos(HWND h, HWND, int x, int y, int w, int h2, UINT flags);
BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT *p);
BOOL SetWindowPlacement(HWND h, const WINDOWPLACEMENT *p);
BOOL SetWindowTextA(HWND h, LPCSTR text);
BOOL SetForegroundWindow(HWND h);
HWND GetForegroundWindow();
HWND GetActiveWindow();
int GetSystemMetrics(int what);
BOOL SetProcessDPIAware();
HCURSOR LoadCursor(HINSTANCE, LPCSTR);
HCURSOR SetCursor(HCURSOR c);
HICON LoadIconA(HINSTANCE, LPCSTR id);
SHORT GetAsyncKeyState(int vk);
SHORT GetKeyState(int vk);
int MessageBoxA(HWND owner, LPCSTR text, LPCSTR title, UINT flags);

// ---- keys
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE

// ---- monitors
#define MONITOR_DEFAULTTONEAREST 2
#define MONITORINFOF_PRIMARY 1
#define ENUM_CURRENT_SETTINGS 0xFFFFFFFFu
struct MONITORINFO { DWORD cbSize; RECT rcMonitor, rcWork; DWORD dwFlags; };
struct MONITORINFOEXA : MONITORINFO { char szDevice[64]; };
struct MONITORINFOEXW : MONITORINFO { wchar_t szDevice[64]; };
struct DEVMODEA { WORD dmSize; DWORD dmPelsWidth, dmPelsHeight, dmDisplayFrequency; };
using DEVMODEW = DEVMODEA;
struct DISPLAY_DEVICEA { DWORD cb; char DeviceName[64], DeviceString[128]; DWORD StateFlags; };
using MONITORENUMPROC = BOOL (*)(HMONITOR, HDC, LPRECT, LPARAM);
HMONITOR MonitorFromWindow(HWND h, DWORD);
BOOL GetMonitorInfoA(HMONITOR m, MONITORINFO *mi);
BOOL GetMonitorInfoW(HMONITOR m, MONITORINFO *mi);
BOOL EnumDisplayMonitors(HDC, const RECT *, MONITORENUMPROC fn, LPARAM data);
BOOL EnumDisplaySettingsA(LPCSTR device, DWORD, DEVMODEA *dm);
BOOL EnumDisplaySettingsW(LPCWSTR device, DWORD, DEVMODEW *dm);
BOOL EnumDisplayDevicesA(LPCSTR device, DWORD i, DISPLAY_DEVICEA *dd, DWORD);

// ---- drawing without a graphics interface (the reference renderer's picture): a canvas of the window's size, shown when
// its device context is given back
#define BLACKNESS 0x42u
#define SRCCOPY 0xCC0020u
#define DIB_RGB_COLORS 0
#define BI_RGB 0
#define HALFTONE 4
#define COLORONCOLOR 3
#define LOGPIXELSX 88
struct RGBQUAD { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; };
struct BITMAPINFOHEADER { DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage; LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant; };
struct BITMAPINFO { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; };
HDC GetDC(HWND h);
int ReleaseDC(HWND h, HDC dc);
HDC CreateCompatibleDC(HDC);
BOOL DeleteDC(HDC dc);
HBITMAP CreateCompatibleBitmap(HDC, int w, int h);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o);
BOOL DeleteObject(HGDIOBJ o);
BOOL PatBlt(HDC dc, int x, int y, int w, int h, DWORD);
BOOL BitBlt(HDC dc, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD);
int StretchDIBits(HDC dc, int x, int y, int w, int h, int sx, int sy, int sw, int sh, const void *px, const BITMAPINFO *bi, UINT, DWORD);
int SetStretchBltMode(HDC dc, int mode);
BOOL SetBrushOrgEx(HDC, int, int, POINT *);
int GetDeviceCaps(HDC, int what);

// ---- OpenGL's contexts
#define PFD_DOUBLEBUFFER 1
#define PFD_DRAW_TO_WINDOW 4
#define PFD_SUPPORT_OPENGL 0x20
#define PFD_TYPE_RGBA 0
struct PIXELFORMATDESCRIPTOR { WORD nSize, nVersion; DWORD dwFlags; BYTE iPixelType, cColorBits; };
int ChoosePixelFormat(HDC, const PIXELFORMATDESCRIPTOR *);
BOOL SetPixelFormat(HDC dc, int, const PIXELFORMATDESCRIPTOR *);
BOOL SwapBuffers(HDC dc);
HGLRC wglCreateContext(HDC dc);
BOOL wglMakeCurrent(HDC dc, HGLRC rc);
BOOL wglDeleteContext(HGLRC rc);
FARPROC wglGetProcAddress(LPCSTR name);

// ---- the pictures inside the program (assets/cruisn_launcher.rc, put in by linux.cmake)
#define RT_RCDATA MAKEINTRESOURCEA(10)
HRSRC FindResourceA(HMODULE, LPCSTR name, LPCSTR type);
HGLOBAL LoadResource(HMODULE, HRSRC r);
LPVOID LockResource(HGLOBAL r);
DWORD SizeofResource(HMODULE, HRSRC r);

// ---- COM: only what the sound output calls it for (mmdeviceapi.h)
#define COINIT_MULTITHREADED 0
#define COINIT_APARTMENTTHREADED 2
#define CLSCTX_ALL 23
#define CLSCTX_INPROC_SERVER 1
inline HRESULT CoInitializeEx(LPVOID, DWORD) { return S_OK; }
inline void CoUninitialize() {}
HRESULT CoCreateInstance(REFCLSID cls, LPVOID, DWORD, REFIID iid, void **out);
void CoTaskMemFree(LPVOID p);

// ---- the shell and its dialogs
HINSTANCE ShellExecuteA(HWND, LPCSTR verb, LPCSTR what, LPCSTR args, LPCSTR dir, int);

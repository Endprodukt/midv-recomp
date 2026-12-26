// The Linux build's answers to the Windows calls that need no window (win32/windows.h): files, time, events, threads,
// processes, modules, memory, text, a crash.
#include "base.h"
#include "win32/windows.h"
#include "win32/objbase.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <dirent.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern char **environ;

// ---- paths -----------------------------------------------------------------------------------------------------------
// The programs join paths with "/" or "\", and a player's files come from Windows, where "SFRush.zip" is "sfrush.zip":
// the backslashes become slashes, and a part of a path that is not there as it is written is looked for in any case.
std::string exe_path();
std::string midv_path(const char *given)
{
	std::string p = given ? given : "";
	for (char &c : p) if (c == '\\') c = '/';
	// (the menus' letters: Windows' own there, the program's own here - third_party/fonts)
	if (p.rfind("C:/Windows/Fonts/", 0) == 0)
	{
		const std::string name = p.substr(17), exe = exe_path();
		p = exe.substr(0, exe.find_last_of('/') + 1) + "fonts/" +
		    (name == "segoeuib.ttf" ? "Roboto-Bold.ttf" : name == "seguibli.ttf" || name == "segoeuiz.ttf" ? "BarlowCondensed-BoldItalic.ttf" : "Roboto-Medium.ttf");
	}
	if (p.empty() || ::access(p.c_str(), F_OK) == 0) return p;
	std::string out = p[0] == '/' ? "/" : "";
	for (size_t at = p[0] == '/' ? 1 : 0; at < p.size();)
	{
		size_t end = p.find('/', at);
		if (end == std::string::npos) end = p.size();
		const std::string part = p.substr(at, end - at);
		if (part.empty()) { at = end + 1; continue; }
		std::string there = out + part;
		if (::access(there.c_str(), F_OK) != 0)
		{
			bool found = false;
			if (DIR *d = ::opendir(out.empty() ? "." : out.c_str()))
			{
				while (dirent *e = ::readdir(d))
					if (::strcasecmp(e->d_name, part.c_str()) == 0) { there = out + e->d_name; found = true; break; }
				::closedir(d);
			}
			if (!found) return out + p.substr(at);   // (not there in any case: a new file keeps the name it is given)
		}
		out = there;
		if (end < p.size()) out += '/';
		at = end + 1;
	}
	return out;
}

// (linux.cmake links with --wrap=fopen: every path a program opens goes through here)
extern "C" FILE *__real_fopen(const char *path, const char *mode);
extern "C" FILE *__wrap_fopen(const char *path, const char *mode)
{
	if (FILE *f = path && !std::strchr(path, '\\') ? __real_fopen(path, mode) : nullptr) return f;
	return __real_fopen(midv_path(path).c_str(), mode);
}

namespace {
std::string narrow(const wchar_t *w)
{
	std::string s(w ? size_t(WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr)) : 0, '\0');
	if (!s.empty()) { WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), int(s.size()), nullptr, nullptr); s.pop_back(); }
	return s;
}
// 100 ns since 1601
FILETIME file_time(const timespec &t)
{
	const uint64_t v = (uint64_t(t.tv_sec) + 11644473600ull) * 10000000ull + uint64_t(t.tv_nsec) / 100;
	return {DWORD(v), DWORD(v >> 32)};
}
bool attributes(const std::string &path, DWORD &attr, struct stat &st)
{
	if (::stat(path.c_str(), &st) != 0) return false;
	attr = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : ::access(path.c_str(), W_OK) == 0 ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_READONLY;
	return true;
}

struct Object { enum Kind { Event, File, Process, Find, Job } kind; explicit Object(Kind k) : kind(k) {} virtual ~Object() = default; };
struct EventObject : Object { EventObject() : Object(Event) {} std::mutex m; std::condition_variable c; bool manual = false, set = false; };
struct FileObject : Object { FileObject() : Object(File) {} int fd = -1; bool own = true; ~FileObject() override { if (own && fd >= 0) ::close(fd); } };
struct ProcessObject : Object { ProcessObject() : Object(Process) {} pid_t pid = 0; bool done = false; int code = 1; };
struct FindObject : Object { FindObject() : Object(Find) {} std::string dir; std::vector<std::string> names; size_t next = 0; };
struct JobObject : Object { JobObject() : Object(Job) {} std::vector<pid_t> pids; };
Object *object(HANDLE h) { return h && h != INVALID_HANDLE_VALUE && h != GetCurrentProcess() && h != GetCurrentThread() ? static_cast<Object *>(h) : nullptr; }

bool ended(ProcessObject *p)
{
	if (p->done) return true;
	int st = 0;
	const pid_t r = ::waitpid(p->pid, &st, WNOHANG);
	if (r == 0) return false;
	p->done = true;
	p->code = r > 0 && WIFEXITED(st) ? WEXITSTATUS(st) : 1;
	return true;
}
}

DWORD GetFileAttributesA(LPCSTR path) { struct stat st; DWORD a; return attributes(midv_path(path), a, st) ? a : INVALID_FILE_ATTRIBUTES; }
DWORD GetFileAttributesW(LPCWSTR path) { return GetFileAttributesA(narrow(path).c_str()); }
BOOL GetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS, LPVOID out)
{
	auto *a = static_cast<WIN32_FILE_ATTRIBUTE_DATA *>(out);
	struct stat st;
	*a = {};
	if (!attributes(midv_path(path), a->dwFileAttributes, st)) return FALSE;
	a->ftCreationTime = file_time(st.st_ctim); a->ftLastAccessTime = file_time(st.st_atim); a->ftLastWriteTime = file_time(st.st_mtim);
	a->nFileSizeHigh = DWORD(uint64_t(st.st_size) >> 32); a->nFileSizeLow = DWORD(st.st_size);
	return TRUE;
}
BOOL CreateDirectoryA(LPCSTR path, SECURITY_ATTRIBUTES *) { return ::mkdir(midv_path(path).c_str(), 0755) == 0; }
BOOL RemoveDirectoryA(LPCSTR path) { return ::rmdir(midv_path(path).c_str()) == 0; }
BOOL DeleteFileA(LPCSTR path) { return ::unlink(midv_path(path).c_str()) == 0; }
BOOL MoveFileA(LPCSTR from, LPCSTR to)
{
	const std::string t = midv_path(to);
	return ::access(t.c_str(), F_OK) != 0 && ::rename(midv_path(from).c_str(), t.c_str()) == 0;   // (Windows' MoveFile does not replace)
}
BOOL MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags)
{
	if (!(flags & MOVEFILE_REPLACE_EXISTING)) return MoveFileA(from, to);
	return ::rename(midv_path(from).c_str(), midv_path(to).c_str()) == 0;
}
HANDLE FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *fd)
{
	std::string p = pattern ? pattern : "";
	for (char &c : p) if (c == '\\') c = '/';
	const size_t cut = p.rfind('/');
	const std::string dir = cut == std::string::npos ? "." : midv_path(p.substr(0, cut + 1).c_str()), name = cut == std::string::npos ? p : p.substr(cut + 1);
	DIR *d = ::opendir(dir.c_str());
	if (!d) return INVALID_HANDLE_VALUE;
	auto *f = new FindObject;
	f->dir = dir;
	while (dirent *e = ::readdir(d))
		if (name == "*.*" || ::fnmatch(name.c_str(), e->d_name, FNM_CASEFOLD) == 0) f->names.push_back(e->d_name);
	::closedir(d);
	std::sort(f->names.begin(), f->names.end());
	if (!FindNextFileA(f, fd)) { delete f; return INVALID_HANDLE_VALUE; }
	return f;
}
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd)
{
	auto *f = static_cast<FindObject *>(static_cast<Object *>(h));
	while (f->next < f->names.size())
	{
		const std::string &n = f->names[f->next++];
		struct stat st;
		*fd = {};
		if (!attributes(f->dir + "/" + n, fd->dwFileAttributes, st)) continue;
		fd->ftLastWriteTime = file_time(st.st_mtim);
		fd->nFileSizeHigh = DWORD(uint64_t(st.st_size) >> 32); fd->nFileSizeLow = DWORD(st.st_size);
		std::snprintf(fd->cFileName, sizeof fd->cFileName, "%s", n.c_str());
		return TRUE;
	}
	return FALSE;
}
BOOL FindClose(HANDLE h) { delete object(h); return TRUE; }
HANDLE CreateFileA(LPCSTR path, DWORD access, DWORD, SECURITY_ATTRIBUTES *, DWORD how, DWORD, HANDLE)
{
	const int fd = ::open(midv_path(path).c_str(), access & GENERIC_WRITE ? O_WRONLY | O_CLOEXEC | (how == CREATE_ALWAYS ? O_CREAT | O_TRUNC : 0) : O_RDONLY | O_CLOEXEC, 0644);
	if (fd < 0) return INVALID_HANDLE_VALUE;
	auto *f = new FileObject;
	f->fd = fd;
	return static_cast<Object *>(f);
}
namespace { int fd_of(HANDLE h) { Object *o = object(h); return o && o->kind == Object::File ? static_cast<FileObject *>(o)->fd : -1; } }
BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER *size) { struct stat st; if (::fstat(fd_of(h), &st) != 0) return FALSE; size->QuadPart = st.st_size; return TRUE; }
BOOL ReadFile(HANDLE h, LPVOID data, DWORD size, DWORD *got, LPVOID) { const ssize_t n = ::read(fd_of(h), data, size); if (got) *got = n > 0 ? DWORD(n) : 0; return n >= 0; }
BOOL WriteFile(HANDLE h, LPCVOID data, DWORD size, DWORD *put, LPVOID) { const ssize_t n = ::write(fd_of(h), data, size); if (put) *put = n > 0 ? DWORD(n) : 0; return n >= 0; }
BOOL SetFileInformationByHandle(HANDLE, FILE_INFO_BY_HANDLE_CLASS, LPVOID, DWORD)
{
	// (the only thing asked for: reads that wait for everybody else's - the calling thread's class "idle")
	return ::syscall(SYS_ioprio_set, 1, 0, 3 << 13) == 0;
}
HANDLE GetStdHandle(DWORD which)
{
	static FileObject std_file[3];
	const int i = which == STD_INPUT_HANDLE ? 0 : which == STD_OUTPUT_HANDLE ? 1 : 2;
	std_file[i].fd = i; std_file[i].own = false;
	return static_cast<Object *>(&std_file[i]);
}

// ---- time ------------------------------------------------------------------------------------------------------------
// (ten million a second, as Windows' counter runs)
BOOL QueryPerformanceCounter(LARGE_INTEGER *t) { timespec ts; ::clock_gettime(CLOCK_MONOTONIC, &ts); t->QuadPart = LONGLONG(ts.tv_sec) * 10000000 + ts.tv_nsec / 100; return TRUE; }
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 10000000; return TRUE; }
ULONGLONG GetTickCount64() { timespec ts; ::clock_gettime(CLOCK_MONOTONIC, &ts); return ULONGLONG(ts.tv_sec) * 1000 + ULONGLONG(ts.tv_nsec) / 1000000; }
DWORD GetTickCount() { return DWORD(GetTickCount64()); }
void GetLocalTime(SYSTEMTIME *t)
{
	timespec ts; ::clock_gettime(CLOCK_REALTIME, &ts);
	tm l{}; ::localtime_r(&ts.tv_sec, &l);
	*t = {WORD(l.tm_year + 1900), WORD(l.tm_mon + 1), WORD(l.tm_wday), WORD(l.tm_mday), WORD(l.tm_hour), WORD(l.tm_min), WORD(l.tm_sec), WORD(ts.tv_nsec / 1000000)};
}
void Sleep(DWORD ms)
{
	if (ms == 0) { ::sched_yield(); return; }
	timespec ts{time_t(ms / 1000), long(ms % 1000) * 1000000};
	while (::nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

// ---- events, threads, processes --------------------------------------------------------------------------------------
HANDLE CreateEventA(SECURITY_ATTRIBUTES *, BOOL manual, BOOL set, LPCSTR) { auto *e = new EventObject; e->manual = manual; e->set = set; return static_cast<Object *>(e); }
BOOL SetEvent(HANDLE h)
{
	auto *e = static_cast<EventObject *>(static_cast<Object *>(h));
	{ std::lock_guard<std::mutex> lk(e->m); e->set = true; }
	if (e->manual) e->c.notify_all(); else e->c.notify_one();
	return TRUE;
}
BOOL ResetEvent(HANDLE h) { auto *e = static_cast<EventObject *>(static_cast<Object *>(h)); std::lock_guard<std::mutex> lk(e->m); e->set = false; return TRUE; }
BOOL CloseHandle(HANDLE h) { delete object(h); return TRUE; }
DWORD WaitForSingleObject(HANDLE h, DWORD ms)
{
	Object *o = object(h);
	if (!o) return WAIT_FAILED;
	if (o->kind == Object::Event)
	{
		auto *e = static_cast<EventObject *>(o);
		std::unique_lock<std::mutex> lk(e->m);
		if (ms == INFINITE) e->c.wait(lk, [e] { return e->set; });
		else if (!e->c.wait_for(lk, std::chrono::milliseconds(ms), [e] { return e->set; })) return WAIT_TIMEOUT;
		if (!e->manual) e->set = false;
		return WAIT_OBJECT_0;
	}
	return WaitForMultipleObjects(1, &h, FALSE, ms);
}
// (processes only: the module maker's)
DWORD WaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL, DWORD ms)
{
	for (const ULONGLONG t0 = GetTickCount64();;)
	{
		for (DWORD i = 0; i < n; i++)
			if (Object *o = object(h[i]); o && o->kind == Object::Process && ended(static_cast<ProcessObject *>(o))) return WAIT_OBJECT_0 + i;
		if (ms != INFINITE && GetTickCount64() - t0 >= ms) return WAIT_TIMEOUT;
		Sleep(2);
	}
}
HANDLE GetCurrentThread() { return reinterpret_cast<HANDLE>(intptr_t(-2)); }
HANDLE GetCurrentProcess() { return reinterpret_cast<HANDLE>(intptr_t(-3)); }
DWORD GetCurrentProcessId() { return DWORD(::getpid()); }
DWORD GetCurrentThreadId() { return DWORD(::syscall(SYS_gettid)); }
BOOL SetThreadPriority(HANDLE thread, int priority)
{
	// (a program without rights can only step back; the threads that would step forward run as the others do)
	if (thread != GetCurrentThread() || priority >= 0) return FALSE;
	return ::setpriority(PRIO_PROCESS, id_t(::syscall(SYS_gettid)), priority <= THREAD_PRIORITY_LOWEST ? 10 : 5) == 0;
}
BOOL TrySubmitThreadpoolCallback(PTP_SIMPLE_CALLBACK fn, PVOID arg, PVOID) { std::thread([fn, arg] { fn(nullptr, arg); }).detach(); return TRUE; }

BOOL CreateProcessA(LPCSTR program, LPSTR cmd, SECURITY_ATTRIBUTES *, SECURITY_ATTRIBUTES *, BOOL, DWORD flags, LPVOID env, LPCSTR cwd, STARTUPINFOA *si, PROCESS_INFORMATION *pi)
{
	// the command line taken apart as Windows' programs do it: spaces part, quotes hold together
	std::vector<std::string> args;
	bool quoted = false, open = false;
	for (const char *p = cmd; p && *p; p++)
	{
		if (*p == '"') { quoted = !quoted; if (!open) { args.emplace_back(); open = true; } }
		else if (*p == ' ' && !quoted) open = false;
		else { if (!open) { args.emplace_back(); open = true; } args.back() += *p; }
	}
	if (args.empty()) return FALSE;
	for (std::string &a : args) for (char &c : a) if (c == '\\') c = '/';   // (paths are put together with backslashes)
	const std::string file = midv_path(program ? program : args[0].c_str()), dir = cwd ? midv_path(cwd) : std::string();
	std::vector<char *> argv, envp;
	for (std::string &a : args) argv.push_back(a.data());
	argv.push_back(nullptr);
	for (char *e = static_cast<char *>(env); e && *e; e += std::strlen(e) + 1) envp.push_back(e);
	envp.push_back(nullptr);
	const int out = si && (si->dwFlags & STARTF_USESTDHANDLES) ? fd_of(si->hStdOutput) : -1;
	const pid_t pid = ::fork();
	if (pid < 0) return FALSE;
	if (pid == 0)
	{
		if (flags & CREATE_BREAKAWAY_FROM_JOB) ::setsid();
		else if (flags & CREATE_SUSPENDED) { ::setpgid(0, 0); ::prctl(PR_SET_PDEATHSIG, SIGKILL); }   // (the module maker's: they end with this program)
		if (flags & BELOW_NORMAL_PRIORITY_CLASS) ::nice(5);
		if (out >= 0) { ::dup2(out, 1); ::dup2(out, 2); }
		if (!dir.empty() && ::chdir(dir.c_str()) != 0) ::_exit(127);
		if (env) environ = envp.data();
		::execvp(file.c_str(), argv.data());
		::_exit(127);
	}
	auto *p = new ProcessObject;
	p->pid = pid;
	*pi = {static_cast<Object *>(p), nullptr, DWORD(pid), 0};
	return TRUE;
}
DWORD ResumeThread(HANDLE) { return 1; }
BOOL GetExitCodeProcess(HANDLE h, DWORD *code) { auto *p = static_cast<ProcessObject *>(static_cast<Object *>(h)); *code = ended(p) ? DWORD(p->code) : 259; return TRUE; }
BOOL TerminateProcess(HANDLE h, UINT code)
{
	if (h == GetCurrentProcess()) ::_exit(int(code));
	auto *p = static_cast<ProcessObject *>(static_cast<Object *>(h));
	return ::kill(p->pid, SIGKILL) == 0;
}
HANDLE CreateJobObjectA(SECURITY_ATTRIBUTES *, LPCSTR) { return static_cast<Object *>(new JobObject); }
BOOL SetInformationJobObject(HANDLE, JOBOBJECTINFOCLASS, LPVOID, DWORD) { return TRUE; }
BOOL AssignProcessToJobObject(HANDLE job, HANDLE process) { static_cast<JobObject *>(static_cast<Object *>(job))->pids.push_back(static_cast<ProcessObject *>(static_cast<Object *>(process))->pid); return TRUE; }
BOOL TerminateJobObject(HANDLE job, UINT)
{
	auto *j = static_cast<JobObject *>(static_cast<Object *>(job));
	for (pid_t p : j->pids) if (::kill(p, 0) == 0) { ::kill(-p, SIGKILL); ::kill(p, SIGKILL); }
	j->pids.clear();
	return TRUE;
}
LPSTR GetEnvironmentStringsA()
{
	std::string all;
	for (char **e = environ; *e; e++) { all += *e; all += '\0'; }
	all += '\0';
	char *out = static_cast<char *>(std::malloc(all.size()));
	std::memcpy(out, all.data(), all.size());
	return out;
}
BOOL FreeEnvironmentStringsA(LPSTR p) { std::free(p); return TRUE; }
void GetSystemInfo(SYSTEM_INFO *si) { *si = {DWORD(std::max(1u, std::thread::hardware_concurrency())), DWORD(::sysconf(_SC_PAGESIZE))}; }
BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX *m)
{
	m->ullTotalPhys = m->ullAvailPhys = 0;
	if (FILE *f = __real_fopen("/proc/meminfo", "r"))
	{
		char line[160];
		unsigned long long kb = 0;
		while (std::fgets(line, sizeof line, f))
		{
			if (std::sscanf(line, "MemTotal: %llu", &kb) == 1) m->ullTotalPhys = kb * 1024;
			if (std::sscanf(line, "MemAvailable: %llu", &kb) == 1) m->ullAvailPhys = kb * 1024;
		}
		std::fclose(f);
	}
	return m->ullTotalPhys != 0;
}

// ---- memory ----------------------------------------------------------------------------------------------------------
namespace { std::mutex g_alloc_lock; std::vector<std::pair<void *, size_t>> g_allocs; }
LPVOID VirtualAlloc(LPVOID at, size_t size, DWORD, DWORD protect)
{
	void *p = ::mmap(at, size, PROT_READ | PROT_WRITE | (protect == PAGE_EXECUTE_READWRITE ? PROT_EXEC : 0), MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) return nullptr;
	std::lock_guard<std::mutex> lk(g_alloc_lock);
	g_allocs.emplace_back(p, size);
	return p;
}
BOOL VirtualFree(LPVOID at, size_t, DWORD)
{
	std::lock_guard<std::mutex> lk(g_alloc_lock);
	for (auto it = g_allocs.begin(); it != g_allocs.end(); ++it)
		if (it->first == at) { ::munmap(at, it->second); g_allocs.erase(it); return TRUE; }
	return FALSE;
}

// ---- modules ---------------------------------------------------------------------------------------------------------
namespace {
std::string g_dl_error;
std::vector<std::pair<std::string, FARPROC>> &named() { static std::vector<std::pair<std::string, FARPROC>> v; return v; }
char g_system_module;   // (what "user32.dll" and SDL3.dll are here: the functions midv_offer names)
HMODULE system_module() { return reinterpret_cast<HMODULE>(&g_system_module); }
}
std::string exe_path()
{
	// (as it was at the first question: after an update the running program's file lies in another folder)
	static const std::string file = [] { char p[4096]; const ssize_t n = ::readlink("/proc/self/exe", p, sizeof p - 1); return n > 0 ? std::string(p, size_t(n)) : std::string(); }();
	return file;
}
void midv_offer(const char *name, void (*fn)()) { named().emplace_back(name, fn); }

HMODULE LoadLibraryA(LPCSTR path)
{
	const std::string p = midv_path(path);
	if (p.rfind("SDL3.dll") != std::string::npos) return system_module();
	void *h = ::dlopen(p == "vulkan-1.dll" ? "libvulkan.so.1" : p.c_str(), RTLD_NOW | RTLD_LOCAL);
	if (!h) if (const char *e = ::dlerror()) g_dl_error = e;
	return static_cast<HMODULE>(h);
}
HMODULE LoadLibraryExW(LPCWSTR path, HANDLE, DWORD) { return LoadLibraryA(narrow(path).c_str()); }
FARPROC GetProcAddress(HMODULE h, LPCSTR name)
{
	if (!h || uintptr_t(name) < 0x10000) return nullptr;
	if (h != system_module()) return reinterpret_cast<FARPROC>(::dlsym(h, name));
	for (const auto &n : named()) if (n.first == name) return n.second;
	return std::strncmp(name, "SDL_", 4) == 0 ? reinterpret_cast<FARPROC>(::dlsym(RTLD_DEFAULT, name)) : nullptr;   // (SDL3 is this program's own library)
}
BOOL FreeLibrary(HMODULE h) { return !h || h == system_module() || ::dlclose(h) == 0; }
HMODULE GetModuleHandleA(LPCSTR name)
{
	if (!name) { static void *self = ::dlopen(nullptr, RTLD_NOW); return static_cast<HMODULE>(self); }
	return std::strcmp(name, "user32.dll") == 0 ? system_module() : nullptr;
}
BOOL GetModuleHandleExA(DWORD, LPCSTR at, HMODULE *h)
{
	Dl_info i{};
	if (!::dladdr(at, &i) || !i.dli_fbase) return FALSE;
	*h = static_cast<HMODULE>(i.dli_fbase);
	return TRUE;
}
DWORD GetModuleFileNameA(HMODULE h, LPSTR out, DWORD size)
{
	std::string p;
	Dl_info i{};
	if (h && h != GetModuleHandleA(nullptr) && ::dladdr(h, &i) && i.dli_fname) p = i.dli_fname;
	else p = exe_path();
	std::snprintf(out, size, "%s", p.c_str());
	return DWORD(std::min<size_t>(p.size(), size));
}
DWORD GetModuleFileNameW(HMODULE h, LPWSTR out, DWORD size)
{
	char p[4096];
	GetModuleFileNameA(h, p, sizeof p);
	const int n = MultiByteToWideChar(CP_UTF8, 0, p, -1, out, int(size));
	return n > 0 ? DWORD(n - 1) : 0;
}
DWORD GetLastError() { if (!g_dl_error.empty()) { std::fprintf(stderr, "%s\n", g_dl_error.c_str()); g_dl_error.clear(); } return DWORD(errno); }

// ---- text (UTF-8 is what every file and every name is in here) ---------------------------------------------------------
int MultiByteToWideChar(UINT, DWORD, LPCSTR s, int n, LPWSTR out, int size)
{
	if (n < 0) n = int(std::strlen(s)) + 1;
	int k = 0;
	for (int i = 0; i < n;)
	{
		const unsigned char c = (unsigned char)s[i];
		int more = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : 0;
		uint32_t v = more == 0 ? c : more == 1 ? c & 0x1f : more == 2 ? c & 0x0f : c & 0x07;
		for (i++; more > 0 && i < n; more--, i++) v = v << 6 | (uint32_t((unsigned char)s[i]) & 0x3f);
		if (size > 0) { if (k >= size) return 0; out[k] = wchar_t(v); }
		k++;
	}
	return k;
}
int WideCharToMultiByte(UINT, DWORD, LPCWSTR s, int n, LPSTR out, int size, LPCSTR, BOOL *)
{
	if (n < 0) n = int(std::wcslen(s)) + 1;
	int k = 0;
	for (int i = 0; i < n; i++)
	{
		const uint32_t v = uint32_t(s[i]);
		char b[4];
		int m = 0;
		if (v < 0x80) b[m++] = char(v);
		else if (v < 0x800) { b[m++] = char(0xC0 | v >> 6); b[m++] = char(0x80 | (v & 0x3f)); }
		else if (v < 0x10000) { b[m++] = char(0xE0 | v >> 12); b[m++] = char(0x80 | (v >> 6 & 0x3f)); b[m++] = char(0x80 | (v & 0x3f)); }
		else { b[m++] = char(0xF0 | v >> 18); b[m++] = char(0x80 | (v >> 12 & 0x3f)); b[m++] = char(0x80 | (v >> 6 & 0x3f)); b[m++] = char(0x80 | (v & 0x3f)); }
		if (size > 0) { if (k + m > size) return 0; std::memcpy(out + k, b, size_t(m)); }
		k += m;
	}
	return k;
}
void OutputDebugStringA(LPCSTR s) { std::fputs(s, stderr); }
void CoTaskMemFree(LPVOID p) { std::free(p); }

// ---- a crash ---------------------------------------------------------------------------------------------------------
namespace {
LPTOP_LEVEL_EXCEPTION_FILTER g_filter = nullptr;
void crashed(int sig, siginfo_t *info, void *context)
{
	for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) ::signal(s, SIG_DFL);
	EXCEPTION_RECORD r{};
	r.ExceptionCode = sig == SIGSEGV || sig == SIGBUS ? EXCEPTION_ACCESS_VIOLATION : sig == SIGILL ? 0xC000001Du : sig == SIGFPE ? 0xC0000094u : 0xC0000409u;
	const auto *uc = static_cast<const ucontext_t *>(context);
	r.ExceptionAddress = reinterpret_cast<PVOID>(uc->uc_mcontext.gregs[REG_RIP]);
	if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION) { r.NumberParameters = 2; r.ExceptionInformation[0] = uc->uc_mcontext.gregs[REG_ERR] & 2 ? 1 : 0; r.ExceptionInformation[1] = ULONG_PTR(info->si_addr); }
	EXCEPTION_POINTERS p{&r, context};
	if (g_filter) g_filter(&p);
	::raise(sig);
}
struct AtStart { AtStart() { ::signal(SIGPIPE, SIG_IGN); } } g_at_start;   // (a line that breaks while something is sent: an error, not the program's end)
}
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER f)
{
	const auto was = g_filter;
	g_filter = f;
	static char stack[256 * 1024];
	stack_t st{}; st.ss_sp = stack; st.ss_size = sizeof stack; ::sigaltstack(&st, nullptr);
	struct sigaction a{};
	a.sa_sigaction = crashed;
	a.sa_flags = SA_SIGINFO | SA_ONSTACK;
	for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) ::sigaction(s, &a, nullptr);
	return was;
}
USHORT RtlCaptureStackBackTrace(DWORD, DWORD n, PVOID *frames, DWORD *) { const int k = ::backtrace(frames, int(n)); return USHORT(k > 0 ? k : 0); }

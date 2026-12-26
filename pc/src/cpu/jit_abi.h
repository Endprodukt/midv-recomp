// What the translators (tms320c3x_jit.cpp, adsp2100_jit.hxx) need to know of the system they run on. The code they write
// passes its arguments as Windows does (rcx, rdx, r8, r9) and keeps rbx and rsi over a call. On Linux the routines it calls
// take them in rdi, rsi, rdx, rcx: each routine gets a small step in front that moves them over, so the translated code
// itself is the same on both.
#pragma once

#include <cstdint>
#include <cstring>

// the plain address of a member function that is not virtual (Linux: the first half of the pointer to it)
template <typename F> inline uint64_t jit_member(F fn)
{
	uint64_t a;
#ifdef _WIN32
	static_assert(sizeof(fn) == sizeof(a), "member function pointers are plain addresses in this build");
#else
	static_assert(sizeof(fn) == 2 * sizeof(a), "member function pointers are an address and an offset in this build");
#endif
	std::memcpy(&a, &fn, sizeof(a));
	return a;
}

#ifdef _WIN32
constexpr uint8_t kJitThisArg = 0xCB;   // "mov rbx, <the first argument>": rcx
inline uint64_t jit_target(uint64_t fn) { return fn; }
#else
#include <initializer_list>
#include <mutex>
#include <sys/mman.h>
#include <unordered_map>

constexpr uint8_t kJitThisArg = 0xFB;   // ...rdi
inline uint64_t jit_target(uint64_t fn)
{
	static std::mutex lock;
	static std::unordered_map<uint64_t, uint64_t> made;
	static uint8_t *at = nullptr, *end = nullptr;
	std::lock_guard<std::mutex> lk(lock);
	if (auto it = made.find(fn); it != made.end()) return it->second;
	if (end - at < 32)
	{
		void *p = ::mmap(nullptr, 65536, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (p == MAP_FAILED) return 0;
		at = static_cast<uint8_t *>(p);
		end = at + 65536;
	}
	uint8_t *const start = at;
	auto b = [&](std::initializer_list<uint8_t> v) { for (uint8_t x : v) *at++ = x; };
	b({0x56, 0x48, 0x89, 0xCF, 0x48, 0x89, 0xD6, 0x4C, 0x89, 0xC2, 0x4C, 0x89, 0xC9});   // push rsi / mov rdi, rcx / mov rsi, rdx / mov rdx, r8 / mov rcx, r9
	b({0x48, 0xB8}); std::memcpy(at, &fn, 8); at += 8;                                      // mov rax, the routine
	b({0xFF, 0xD0, 0x5E, 0xC3});                                                             // call rax / pop rsi / ret
	at = start + 32;
	return made[fn] = uint64_t(start);
}
#endif

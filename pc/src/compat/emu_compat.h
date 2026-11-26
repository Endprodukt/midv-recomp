// Minimal compatibility layer so that CPU/DSP cores derived from MAME
// (BSD-3-Clause, copyright-holders: Aaron Giles et al.) build without the
// MAME device framework.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <bit>
#include <functional>
#include <vector>

using offs_t = uint32_t;

enum line_state { CLEAR_LINE = 0, ASSERT_LINE = 1 };

#define BYTE_XOR_BE(x) ((x) ^ 1) // little-endian host

template <typename T, typename U>
constexpr bool BIT(T x, U n) { return (x >> n) & 1; }

template <typename T, typename U, typename V>
constexpr T BIT(T x, U n, V w) { return (x >> n) & ((T(1) << w) - 1); }

namespace util {
constexpr int32_t sext(uint32_t v, unsigned bits)
{
	return int32_t(v << (32 - bits)) >> (32 - bits);
}
} // namespace util

constexpr int64_t mul_32x32(int32_t a, int32_t b) { return int64_t(a) * int64_t(b); }
constexpr uint64_t mulu_32x32(uint32_t a, uint32_t b) { return uint64_t(a) * uint64_t(b); }

[[noreturn]] inline void fatalerror_impl(const char *fmt, ...);
#include <cstdarg>
[[noreturn]] inline void fatalerror_impl(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);
	std::fflush(stderr);
	std::abort();
}
#define fatalerror(...) fatalerror_impl(__VA_ARGS__)

#ifndef CRUISN_CPU_LOG
#define logerror(...) ((void)0)
#else
#define logerror(...) std::fprintf(stderr, __VA_ARGS__)
#endif

// ---- the recompiled program's copy of a core (tools/recomp) -------------------------------------------------------------
// The generated files include the CPU cores a second time, compiled by whatever compiler builds them: the program's own
// (MSVC) when it is built with the ROMs, the compiler shipped with it (zig / clang, the MinGW ABI) when the program
// recompiles them on its first start. Such a copy works on the program's own objects, so it must lay them out the same
// way. Members of library types (std::function, std::vector) are laid out differently by the two libraries: in a copy
// (CRUISN_RC_COPY) they are storage of the program's sizes (CRUISN_RC_FUNCTION_SIZE / _ALIGN, given by the generated
// file), and a std::function is called through the program (cruisn_rc_host.h), which calls the real one at that place.
#if defined(_MSC_VER)
#define CRUISN_FORCEINLINE __forceinline
#define CRUISN_NOINLINE __declspec(noinline)
#else
#define CRUISN_FORCEINLINE __attribute__((always_inline)) inline
#define CRUISN_NOINLINE __attribute__((noinline))
#endif

#ifdef CRUISN_RC_COPY
#include "cruisn_rc_host.h"
template <class T> struct cruisn_rc_vector
{
	T *first, *last, *end_;
	size_t size() const { return size_t(last - first); }
	bool empty() const { return first == last; }
	T *data() const { return first; }
	T &operator[](size_t i) const { return first[i]; }
	T *begin() const { return first; }
	T *end() const { return last; }
};
template <class Sig> struct cruisn_rc_function;
#define CRUISN_RC_FUNCTION(SIG, KIND, ...) \
	template <> struct cruisn_rc_function<SIG> \
	{ \
		alignas(CRUISN_RC_FUNCTION_ALIGN) unsigned char raw[CRUISN_RC_FUNCTION_SIZE]; \
		explicit operator bool() const { return cruisn_rc_host->KIND##_valid(this); } \
		__VA_ARGS__ \
	};
CRUISN_RC_FUNCTION(bool(), b, bool operator()() const { return cruisn_rc_host->b_call(this); })
CRUISN_RC_FUNCTION(void(), v, void operator()() const { cruisn_rc_host->v_call(this); })
CRUISN_RC_FUNCTION(void(int), vi, void operator()(int a) const { cruisn_rc_host->vi_call(this, a); })
CRUISN_RC_FUNCTION(void(int, uint32_t), viu, void operator()(int a, uint32_t b) const { cruisn_rc_host->viu_call(this, a, b); })
CRUISN_RC_FUNCTION(uint32_t(int), ui, uint32_t operator()(int a) const { return cruisn_rc_host->ui_call(this, a); })
#undef CRUISN_RC_FUNCTION
#define CRUISN_VECTOR(...) cruisn_rc_vector<__VA_ARGS__>
#define CRUISN_FUNCTION(...) cruisn_rc_function<__VA_ARGS__>
#else
#define CRUISN_VECTOR(...) std::vector<__VA_ARGS__>
#define CRUISN_FUNCTION(...) std::function<__VA_ARGS__>
#endif

// Put in front of every source file of the Linux build (linux.cmake): Microsoft's words for what the compilers here call
// something else.
#pragma once
#ifdef __cplusplus
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#endif
#include <strings.h>
#define __forceinline inline __attribute__((always_inline))
#define MIDV_DECLSPEC_dllexport __attribute__((visibility("default")))
#define MIDV_DECLSPEC_noinline __attribute__((noinline))
#define __declspec(x) MIDV_DECLSPEC_##x
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define _fseeki64 fseeko
#define _ftelli64 ftello
#ifdef __cplusplus
inline int localtime_s(tm *out, const time_t *t) { return localtime_r(t, out) ? 0 : 1; }
inline uint64_t _umul128(uint64_t a, uint64_t b, uint64_t *hi) { const unsigned __int128 r = (unsigned __int128)a * b; *hi = uint64_t(r >> 64); return uint64_t(r); }
#endif

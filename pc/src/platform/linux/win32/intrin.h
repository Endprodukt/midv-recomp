#pragma once
#include <cpuid.h>
inline void midv_cpuid(int out[4], int leaf) { unsigned a = 0, b = 0, c = 0, d = 0; __get_cpuid(unsigned(leaf), &a, &b, &c, &d); out[0] = int(a); out[1] = int(b); out[2] = int(c); out[3] = int(d); }
#undef __cpuid
#define __cpuid(out, leaf) midv_cpuid(out, leaf)

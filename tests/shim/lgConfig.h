#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace rms { class BinarySerializer; }
static inline void lgDevelBreak() {}
#define lgRASSERT(x) do { if (!(x)) { std::fprintf(stderr, "wire mismatch: %s\n", #x); std::abort(); } } while (0)
#ifndef _WIN32
#define memcpy_s(d, dn, s, n) std::memcpy(d, s, n)
#define sprintf_s snprintf
#endif

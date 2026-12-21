#pragma once
#include <cstdio>
#include <cstdlib>
inline int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

#pragma once
#include <cstdio>
#include <cstdlib>
static int g_fail = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__); ++g_fail; } } while (0)
#define DONE() do { std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail); return g_fail ? 1 : 0; } while (0)

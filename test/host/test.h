#pragma once
#include <cstdio>
#include <string>
extern int g_fail, g_pass;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (cond) {                                                         \
      g_pass++;                                                         \
    } else {                                                            \
      g_fail++;                                                         \
      printf("FALLITO %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
    }                                                                   \
  } while (0)
#define CHECK_EQ(a, b)                                                                            \
  do {                                                                                            \
    auto _a = (a);                                                                                \
    auto _b = (b);                                                                                \
    if (_a == _b) {                                                                               \
      g_pass++;                                                                                   \
    } else {                                                                                      \
      g_fail++;                                                                                   \
      printf("FALLITO %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b);                            \
    }                                                                                             \
  } while (0)

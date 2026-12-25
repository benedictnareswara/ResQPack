#pragma once

#include <stdio.h>

inline bool failed = false;

#define CHECK(condition)                                           \
  do {                                                             \
    if (!(condition)) {                                            \
      printf("    %s:%d: %s\n", __FILE__, __LINE__, #condition);   \
      failed = true;                                               \
    }                                                              \
  } while (0)

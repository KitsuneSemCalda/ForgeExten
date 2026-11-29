#pragma once

#include <cstdio>
#include <cstdlib>

// Assertion that stays on in release builds, after AK's VERIFY.
#define VERIFY(condition)                                                      \
    do {                                                                       \
        if (!(condition)) {                                                    \
            std::fprintf(stderr, "VERIFY failed: %s at %s:%d\n", #condition,   \
                         __FILE__, __LINE__);                                  \
            std::abort();                                                      \
        }                                                                      \
    } while (false)

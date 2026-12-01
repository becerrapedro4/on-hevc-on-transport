#pragma once
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif

namespace on {
inline void console_init() {
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(h, &mode)) {
        SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#endif
}
inline const char* accent() { return "\033[38;2;43;181;105m"; }
inline const char* reset() { return "\033[0m"; }
}

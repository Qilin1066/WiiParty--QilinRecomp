#pragma once
// The running program's name, as its executable is called ("wiisports"):
// each line it logs starts with it. host::set_app sets it, first thing in main.
#include <cstdarg>
#include <cstdio>

namespace qilin {
inline const char* g_program_name = "qilin";

// Where the host layer's own lines go (sound devices, controllers): the program's log, once main
// sets it (rt::log's), as well as stderr; until then (and in programs without a log) stderr alone.
// The program's name is put in front either way. Lines from the host had gone to stderr only, so a
// game started from the desktop, with no console, kept no record of its sound or controllers.
inline void (*g_log_line)(const char* text) = nullptr;
#if defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
inline void say_line(const char* format, ...) {
    char text[1024];
    va_list a;
    va_start(a, format);
    std::vsnprintf(text, sizeof text, format, a);
    va_end(a);
    if (g_log_line) g_log_line(text);
    else std::fprintf(stderr, "%s: %s\n", g_program_name, text), std::fflush(stderr);
}
}  // namespace qilin

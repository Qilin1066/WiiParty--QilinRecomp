// The crash handler (report.hpp): signals on POSIX, the unhandled-exception
// filter on Windows, and std::terminate. What it does isn't async-signal-safe
// (formatting, stdio), but the program is ending either way; SA_RESETHAND
// means a second fault inside the handler just ends it.
#include "qilin/rt/report.hpp"
#include "qilin/rt/fiber.hpp"
#include "qilin/rt/system.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <cstring>
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace qilin::rt {

namespace {
[[noreturn]] void on_terminate() {
    const char* what = "an error nothing caught (std::terminate)";
    std::string text;
    if (const std::exception_ptr e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& x) {
            text = std::string("an exception nothing caught: ") + x.what();
            what = text.c_str();
        } catch (...) {
            what = "an exception nothing caught";
        }
    }
    report_crash(what);
    std::_Exit(70);
}

// ", guest 80123456" when a faulting host address lies in the guest's memory window (the report named
// only the host address, which says nothing of where in the game's memory it was).
void guest_note(const void* host, char* out, size_t size) {
    out[0] = 0;
    const uint8_t* base = guest_base();
    const auto p = reinterpret_cast<uintptr_t>(host), b = reinterpret_cast<uintptr_t>(base);
    if (base && p >= b && p - b < (uintptr_t{1} << 32)) std::snprintf(out, size, ", guest %08X", unsigned(p - b));
}

#if defined(_WIN32)
LONG WINAPI on_exception(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    const char* kind = r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION        ? "an access violation"
                       : r.ExceptionCode == EXCEPTION_STACK_OVERFLOW        ? "a stack overflow"
                       : r.ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION   ? "an illegal instruction"
                       : r.ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO    ? "an integer division by zero"
                       : r.ExceptionCode == EXCEPTION_IN_PAGE_ERROR         ? "a page that couldn't be read in"
                                                                            : "an exception";
    char what[192], guest[32];
    if ((r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || r.ExceptionCode == EXCEPTION_GUARD_PAGE) && r.NumberParameters >= 2 &&
        Fiber::in_guard(reinterpret_cast<void*>(r.ExceptionInformation[1]))) {
        // Into the guard pages below a fiber's stack: its recursion went too deep.
        std::snprintf(what, sizeof what, "a stack overflow (a fiber's stack, at %p) at %p",
                      reinterpret_cast<void*>(r.ExceptionInformation[1]), r.ExceptionAddress);
    } else if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2) {
        guest_note(reinterpret_cast<void*>(r.ExceptionInformation[1]), guest, sizeof guest);
        std::snprintf(what, sizeof what, "%s (%s address %p%s) at %p", kind, r.ExceptionInformation[0] == 1 ? "writing" : "reading",
                      reinterpret_cast<void*>(r.ExceptionInformation[1]), guest, r.ExceptionAddress);
    }
    else if (r.ExceptionCode == EXCEPTION_STACK_OVERFLOW && Fiber::on_fiber_stack())
        std::snprintf(what, sizeof what, "a stack overflow (a fiber's stack) at %p", r.ExceptionAddress);
    else
        std::snprintf(what, sizeof what, "%s (code %08lX) at %p", kind, static_cast<unsigned long>(r.ExceptionCode), r.ExceptionAddress);
    report_crash(what);
    std::_Exit(70);
}

// The unhandled-exception filter is called from the thread's outermost frame (where the system
// started it), which a fault on a fiber's stack never unwinds to: the search ends at the fiber's
// first frame and the process ended with no report. Last among the vectored handlers (after
// texture.cpp's page watching), a fault on a fiber is reported here instead.
LONG CALLBACK on_fiber_exception(EXCEPTION_POINTERS* e) {
    if (!Fiber::on_fiber_stack()) return EXCEPTION_CONTINUE_SEARCH;  // (the filter will see it)
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    switch (r.ExceptionCode) {
    case EXCEPTION_GUARD_PAGE:  // (a fiber's trap page: its stack overflowing; any other is someone's own)
        if (r.NumberParameters < 2 || !Fiber::in_guard(reinterpret_cast<void*>(r.ExceptionInformation[1]))) return EXCEPTION_CONTINUE_SEARCH;
        [[fallthrough]];
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_DATATYPE_MISALIGNMENT:
        return on_exception(e);
    default:
        return EXCEPTION_CONTINUE_SEARCH;  // (C++ exceptions and the like: their own handlers)
    }
}
#else
void on_signal(int sig, siginfo_t* info, void*) {
    const char* kind = sig == SIGSEGV ? "a segmentation fault"
                       : sig == SIGBUS ? "a bus error"
                       : sig == SIGILL ? "an illegal instruction"
                       : sig == SIGFPE ? "an arithmetic fault"
                                       : "an abort";
    char what[160], guest[32];
    // An address only for a fault that has one: an abort's (sent by the process) held its pid and uid.
    if (info && info->si_code > 0 && (sig == SIGSEGV || sig == SIGBUS) && Fiber::in_guard(info->si_addr)) {
        std::snprintf(what, sizeof what, "a stack overflow (a fiber's stack, at %p)", info->si_addr);
    } else if (info && info->si_code > 0 && sig != SIGABRT) {
        guest_note(info->si_addr, guest, sizeof guest);
        std::snprintf(what, sizeof what, "%s (address %p%s)", kind, info->si_addr, guest);
    } else {
        std::snprintf(what, sizeof what, "%s", kind);
    }
    report_crash(what);
    std::_Exit(70);
}
#endif
}  // namespace

void install_crash_handler() {
    std::set_terminate(on_terminate);
#if defined(_WIN32)
    SetUnhandledExceptionFilter(on_exception);
    static const bool fibers = AddVectoredExceptionHandler(0, on_fiber_exception) != nullptr;  // once
    (void)fibers;
#else
    struct sigaction sa;
    std::memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal;
    sa.sa_flags = SA_SIGINFO | SA_RESETHAND | SA_ONSTACK;  // (on prepare_crash_stack's stack where the thread has one)
    sigemptyset(&sa.sa_mask);
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &sa, nullptr);
#endif
    prepare_crash_stack();
}

void prepare_crash_stack() {
    // Microsoft's runtime keeps the terminate handler per thread (the standard's is the
    // program's): each thread that asks gets it (found by Rhythm Heaven Fever's exception test).
    std::set_terminate(on_terminate);
#if defined(_WIN32)
    // What is left for the handler once the stack has overflowed: without it, a
    // report of the overflow would overflow again and end the program silently.
    ULONG reserve = 64u << 10;
    SetThreadStackGuarantee(&reserve);
#else
    struct AltStack {
        stack_t s{};
        AltStack() {
            s.ss_size = 64u << 10;
            s.ss_sp = std::malloc(s.ss_size);
            if (s.ss_sp && sigaltstack(&s, nullptr) != 0) std::free(s.ss_sp), s.ss_sp = nullptr;
        }
        ~AltStack() {  // the thread ends: the stack goes with it
            if (!s.ss_sp) return;
            stack_t off{};
            off.ss_flags = SS_DISABLE;
            sigaltstack(&off, nullptr);
            std::free(s.ss_sp);
        }
    };
    thread_local AltStack stack;
    (void)stack;
#endif
}

// (Compiled into each platform's kit, and once for each architecture of the macOS one: the
// player's own build of the game says what it runs on.)
const char* platform() {
#if defined(_WIN32)
#define QILIN_PLATFORM_OS "Windows"
#elif defined(__ANDROID__)
#define QILIN_PLATFORM_OS "Android"
#elif defined(__APPLE__) && TARGET_OS_IPHONE
#define QILIN_PLATFORM_OS "iOS"
#elif defined(__APPLE__)
#define QILIN_PLATFORM_OS "macOS"
#else
#define QILIN_PLATFORM_OS "Linux"
#endif
#if defined(__x86_64__) || defined(_M_X64)
#define QILIN_PLATFORM_ARCH "x86-64"
#elif defined(__aarch64__) || defined(_M_ARM64)
#define QILIN_PLATFORM_ARCH "ARM64"
#else
#define QILIN_PLATFORM_ARCH "(another CPU)"
#endif
    return QILIN_PLATFORM_OS " " QILIN_PLATFORM_ARCH;
#undef QILIN_PLATFORM_OS
#undef QILIN_PLATFORM_ARCH
}

}  // namespace qilin::rt

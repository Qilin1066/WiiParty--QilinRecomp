// The system asking the program to end (quit_request.hpp): on Windows the messages a sign-out sends,
// to the hidden window of this process alone.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#include "qilin/host/quit_request.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
namespace host = qilin::host;
using Clock = std::chrono::steady_clock;
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL: %s\n", what);
}
[[maybe_unused]] long long ms_since(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

void session_end() {
    using std::chrono::milliseconds;
#if defined(_WIN32)
    const auto window_there = [] {
        for (int k = 0; k < 400 && !host::session_window(); ++k) Sleep(5);
        return static_cast<HWND>(host::session_window());
    };
    // Refused: the class's name is taken.
    WNDCLASSW taken{};
    taken.lpfnWndProc = DefWindowProcW;
    taken.hInstance = GetModuleHandleW(nullptr);
    taken.lpszClassName = L"QilinSessionEnd";
    check(RegisterClassW(&taken) != 0, "(the window's class is taken)");
    host::watch_session_end();
    host::quit_done();
    check(!host::session_window() && !host::quit_requested(), "a window that can't be made: the program goes on");
    UnregisterClassW(taken.lpszClassName, taken.hInstance);

    host::watch_session_end(milliseconds(300));
    HWND window = window_there();
    DWORD process = 0;
    const DWORD thread = window ? GetWindowThreadProcessId(window, &process) : 0;
    check(window && process == GetCurrentProcessId() && thread != GetCurrentThreadId(), "the hidden window is there, on a thread of its own");
    if (!window || process != GetCurrentProcessId()) return;
    check(!IsWindowVisible(window) && GetAncestor(window, GA_PARENT) == GetDesktopWindow(), "not shown, and top-level");
    check(SendMessageW(window, WM_QUERYENDSESSION, 0, 0) == TRUE && !host::quit_requested(), "asked whether the session may end: yes, and the game goes on");
    SendMessageW(window, WM_ENDSESSION, FALSE, 0);
    SendMessageW(window, WM_CLOSE, 0, 0);
    check(!host::quit_requested() && IsWindow(window), "a cancelled sign-out leaves the game running");
    auto start = Clock::now();
    SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    const long long waited = ms_since(start);
    bool soon = false;
    check(host::quit_requested(&soon) && soon, "the session ends: the ordinary quit is asked for");
    check(waited >= 290 && waited < 2000, "a program that doesn't answer is waited for no longer than the limit");
    host::quit_done();
    check(!IsWindow(window) && !host::session_window(), "the window goes at the end");

    host::watch_session_end(milliseconds(20000));
    window = window_there();
    if (!window) return check(false, "a second window");
    start = Clock::now();
    std::atomic<long long> let_go{-1};
    std::thread system([&] {
        SendMessageW(window, WM_ENDSESSION, TRUE, 0);
        let_go = ms_since(start);
    });
    std::this_thread::sleep_for(milliseconds(300));
    check(let_go < 0, "the system is held while the game saves");
    const auto done = Clock::now();
    host::quit_done();
    check(ms_since(done) < 900, "the end doesn't wait for the window that waits for it");
    system.join();
    check(let_go >= 290 && let_go < 5000, "and let go once the saves are on the disk");
    host::quit_done();  // (twice: nothing)
#else
    host::watch_session_end(milliseconds(1));
    host::quit_done();
    check(!host::session_window() && !host::quit_requested(), "no such window outside Windows");
#endif
}
}  // namespace

int main() {
    session_end();
    const int before = host::quit_requests();
    host::request_quit();
    check(host::quit_requested() && host::quit_requests() == before + 1, "asked again: counted");
    if (!failures) std::puts("quit request test: passed");
    return failures ? 1 : 0;
}

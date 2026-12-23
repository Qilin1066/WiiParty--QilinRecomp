// Fibers: host call stacks to switch between on one host thread (from 18 Wheeler QilinRecomp). A game's
// libraries run cooperative threads (setjmp/longjmp onto another guest
// stack); each guest thread's lifted code runs on its own fiber. Switching
// saves only what the host ABI says a call preserves; the floating-point
// environment (the rounding mode FPSCR.RM sets) is shared, as the guest's
// FPSCR is.
//
// Every platform switches with a few lines of assembly of our own (Windows
// too: its system fibers keep their state where it can't be saved), so a
// suspended fiber is wholly its stack from its saved stack pointer up. That
// lets a fiber be saved and put back (save, restore): a game that copies a
// guest thread's stack away and later back (Wii Party's minigames rewinding
// a process to a checkpoint) resumes the same host state more than once.
//
// x86-64 (System V and Windows) and ARM64 (Linux, Android, macOS, iOS).
// AddressSanitizer and ThreadSanitizer are told of every switch.
// Runtime code: no std::format.
#pragma once

#include <cstddef>
#include <vector>

namespace qilin::rt {

class Fiber {
public:
    using Entry = void (*)(void* arg);

    // The fiber the calling host thread is running on now (made on first use
    // from the thread itself).
    static Fiber& current();

    // A new fiber that will run entry(arg) when first switched to. Entry must
    // not return: switch away for good instead (it stops the process if it does).
    Fiber(Entry entry, void* arg, size_t stack_size = 1u << 20);
    ~Fiber();
    Fiber(const Fiber&) = delete;
    Fiber& operator=(const Fiber&) = delete;

    bool ok() const { return ok_; }

    // Suspends the current fiber and runs this one. Returns when something
    // switches back to the one that called it.
    void switch_to();

    // A suspended fiber's state: its stack from its stack pointer up, and that pointer.
    struct Snapshot {
        std::vector<unsigned char> bytes;
        void* sp = nullptr;
    };
    // Saves this fiber as it is now. Only a suspended fiber with a stack of its own (made by the
    // constructor with an entry; not the one running): false otherwise.
    bool save(Snapshot& out) const;
    // Puts this fiber back as `s` found it: when next switched to, it returns from the switch it
    // made then, and what it did since is gone. The same conditions as save, and `s` must be one
    // of this fiber's.
    bool restore(const Snapshot& s);

    // Whether an address lies in the guard pages below the stack of the fiber this thread runs
    // (a fault there is that fiber's stack overflowing), for the crash report.
    static bool in_guard(const void* address);
    // Whether this thread runs on a fiber's own stack now (not the thread's), where the thread's
    // outermost frames, and Windows' unhandled-exception filter with them, are out of reach.
    static bool on_fiber_stack();
    // Windows: the room below a fiber's trap page that its exception handlers run on.
    static constexpr size_t kGuardReserve = 64u << 10;

    // A new fiber's first code (internal: public for the platform's start callback).
    static void start(void* self);
    // For AddressSanitizer: the bounds of this fiber's stack, where they weren't known.
    void note_stack(const void* bottom, size_t size) {
        if (!bottom_) bottom_ = bottom, size_ = size;
    }

private:
    Fiber();  // the host thread's own stack
    void* sp_ = nullptr;            // saved stack pointer (while suspended)
    void* stack_ = nullptr;         // allocated stack, guard page first (none for the thread's own)
    size_t stack_size_ = 0;
    size_t guard_ = 0;              // the guard pages (and Windows' handler room) below the stack
    unsigned char* top_ = nullptr;  // the end of what a suspended fiber's state can be in
    Entry entry_ = nullptr;
    void* arg_ = nullptr;
    bool ok_ = false;
    // For AddressSanitizer, which must be told of each switch: the stack's bounds.
    const void* bottom_ = nullptr;
    size_t size_ = 0;
    // Windows: the thread information block's stack bounds while this fiber runs.
    [[maybe_unused]] void* tib_base_ = nullptr;
    [[maybe_unused]] void* tib_limit_ = nullptr;
    [[maybe_unused]] void* tib_dealloc_ = nullptr;
    // ThreadSanitizer's fiber.
    [[maybe_unused]] void* tsan_ = nullptr;
};

}  // namespace qilin::rt

// Fibers: see fiber.hpp. Runtime code: no std::format.
#include "qilin/rt/fiber.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>

#if defined(__SANITIZE_ADDRESS__)
#define QILIN_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define QILIN_ASAN 1
#endif
#endif
#if defined(__SANITIZE_THREAD__)
#define QILIN_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define QILIN_TSAN 1
#endif
#endif
#if defined(QILIN_ASAN)
#include <sanitizer/asan_interface.h>
#include <sanitizer/common_interface_defs.h>
#endif
#if defined(QILIN_TSAN)
#include <sanitizer/tsan_interface.h>
#endif

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

// The switch: save the callee-saved registers on the stack, the stack pointer
// through the first argument, load the second, restore the registers from
// there and return into the other fiber. A new fiber's stack is laid out as if
// it had switched away, returning into the trampoline, which calls
// Fiber::start(this). Everything a suspended fiber needs is on its stack.
extern "C" void qilin_fiber_switch(void** save, void* to);
extern "C" void qilin_fiber_trampoline();

#if defined(__APPLE__)
#define QILIN_SYM(name) "_" #name
#else
#define QILIN_SYM(name) #name
#endif

#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
// Windows x64: rbx, rbp, rdi, rsi, r12-r15 and xmm6-xmm15 are preserved. MSVC
// itself has no inline assembly: fiber_win64.asm holds the same lines for it.
#if defined(__GNUC__) || defined(__clang__)
__asm__(".text\n"
        ".globl qilin_fiber_switch\n"
        "qilin_fiber_switch:\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %rdi\n  pushq %rsi\n"
        "  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  subq $168, %rsp\n"
        "  movaps %xmm6, 0(%rsp)\n  movaps %xmm7, 16(%rsp)\n  movaps %xmm8, 32(%rsp)\n"
        "  movaps %xmm9, 48(%rsp)\n  movaps %xmm10, 64(%rsp)\n  movaps %xmm11, 80(%rsp)\n"
        "  movaps %xmm12, 96(%rsp)\n  movaps %xmm13, 112(%rsp)\n  movaps %xmm14, 128(%rsp)\n"
        "  movaps %xmm15, 144(%rsp)\n"
        "  movq %rsp, (%rcx)\n"
        "  movq %rdx, %rsp\n"
        "  movaps 0(%rsp), %xmm6\n  movaps 16(%rsp), %xmm7\n  movaps 32(%rsp), %xmm8\n"
        "  movaps 48(%rsp), %xmm9\n  movaps 64(%rsp), %xmm10\n  movaps 80(%rsp), %xmm11\n"
        "  movaps 96(%rsp), %xmm12\n  movaps 112(%rsp), %xmm13\n  movaps 128(%rsp), %xmm14\n"
        "  movaps 144(%rsp), %xmm15\n"
        "  addq $168, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n"
        "  popq %rsi\n  popq %rdi\n  popq %rbx\n  popq %rbp\n"
        "  ret\n"
        ".globl qilin_fiber_trampoline\n"
        "qilin_fiber_trampoline:\n"
        "  movq %r12, %rcx\n"
        "  subq $32, %rsp\n"
        "  callq *%r13\n"
        "  ud2\n");
#endif
// 160 bytes of xmm6-xmm15 and 8 of padding, r15, r14, r13, r12, rsi, rdi, rbx, rbp (lowest
// address first), then the return address.
constexpr unsigned kFrameWords = 21 + 8 + 1;
#elif defined(_WIN32)
#error "fibers: Windows on x86-64 only"
#elif defined(__x86_64__)
// System V: rbx, rbp, r12-r15 are preserved; no vector register is.
__asm__(".text\n"
        ".globl " QILIN_SYM(qilin_fiber_switch) "\n" QILIN_SYM(qilin_fiber_switch) ":\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  movq %rsp, (%rdi)\n"
        "  movq %rsi, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n"
        "  ret\n"
        ".globl " QILIN_SYM(qilin_fiber_trampoline) "\n" QILIN_SYM(qilin_fiber_trampoline) ":\n"
        "  movq %r12, %rdi\n"
        "  callq *%r13\n"
        "  ud2\n");
// r15, r14, r13, r12, rbx, rbp (lowest address first), then the return address.
constexpr unsigned kFrameWords = 6 + 1;
#elif defined(__aarch64__)
// AAPCS64: x19-x29, x30 (the return address) and d8-d15 are preserved.
__asm__(".text\n"
        ".globl " QILIN_SYM(qilin_fiber_switch) "\n.p2align 2\n" QILIN_SYM(qilin_fiber_switch) ":\n"
        "  sub sp, sp, #176\n"
        "  stp x19, x20, [sp, #0]\n  stp x21, x22, [sp, #16]\n  stp x23, x24, [sp, #32]\n"
        "  stp x25, x26, [sp, #48]\n  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
        "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n  stp d12, d13, [sp, #128]\n  stp d14, d15, [sp, #144]\n"
        "  mov x2, sp\n  str x2, [x0]\n"
        "  mov sp, x1\n"
        "  ldp x19, x20, [sp, #0]\n  ldp x21, x22, [sp, #16]\n  ldp x23, x24, [sp, #32]\n"
        "  ldp x25, x26, [sp, #48]\n  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
        "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n  ldp d12, d13, [sp, #128]\n  ldp d14, d15, [sp, #144]\n"
        "  add sp, sp, #176\n"
        "  ret\n"
        ".globl " QILIN_SYM(qilin_fiber_trampoline) "\n.p2align 2\n" QILIN_SYM(qilin_fiber_trampoline) ":\n"
        "  mov x0, x20\n"
        "  blr x19\n"
        "  brk #0\n");
constexpr unsigned kFrameWords = 176 / 8;
#else
#error "fibers: no context switch for this architecture (64-bit x86 and ARM only)"
#endif

#if defined(QILIN_ASAN)
// A fiber put back (restore) resumes frames whose locals ASan's use-after-return check keeps off
// the stack, on its fake stack, freed and reused since: only the real stack is saved. The check
// is off wherever fibers are (ASAN_OPTIONS can still set it, and anything else).
extern "C" const char* __asan_default_options() { return "detect_stack_use_after_return=0"; }
#endif

namespace qilin::rt {

namespace {
thread_local Fiber* t_current = nullptr;
#if defined(QILIN_ASAN)
thread_local Fiber* t_from = nullptr;  // the fiber the last switch left
#endif
// The thread's own stack's fiber, made on first use and freed when the thread ends.
thread_local std::unique_ptr<Fiber> t_own;

// AddressSanitizer must be told of every switch, with the bounds of the stack
// switched to. Those of the thread's own stack are learnt the first time it
// is switched away from: the side that wakes up reports the stack it left.
void asan_arrived([[maybe_unused]] void* fake) {
#if defined(QILIN_ASAN)
    const void* bottom = nullptr;
    size_t size = 0;
    __sanitizer_finish_switch_fiber(fake, &bottom, &size);
    if (t_from) t_from->note_stack(bottom, size);
#endif
}

[[noreturn]] void die(const char* why) {
    std::fputs("qilin: ", stderr);
    std::fputs(why, stderr);
    std::fputc('\n', stderr);
    std::abort();
}

// A suspended fiber's stack, copied out and back: byte by byte past the sanitizers, which would
// call its frames' red zones and dead locals errors (they are only bytes here).
#if defined(QILIN_ASAN) || defined(QILIN_TSAN)
__attribute__((no_sanitize("address", "thread")))
#endif
void copy_stack(unsigned char* to, const unsigned char* from, size_t n) {
    for (size_t i = 0; i < n; ++i) to[i] = from[i];
}

#if defined(_WIN32)
// The thread information block's stack bounds (StackBase, StackLimit, DeallocationStack), which
// Windows' stack checks (__chkstk) and its unwinder read: each fiber's own while it runs.
struct Tib {
    void** base;
    void** limit;
    void** dealloc;
};
Tib tib() {
    auto* teb = reinterpret_cast<unsigned char*>(NtCurrentTeb());
    auto* nt = reinterpret_cast<NT_TIB*>(teb);
    return {&nt->StackBase, &nt->StackLimit, reinterpret_cast<void**>(teb + 0x1478)};
}
#endif
}  // namespace

// A fiber's first code: runs its entry, which must never return (nor throw:
// what it runs catches everything it can recover from).
void Fiber::start(void* self) {
    Fiber* f = static_cast<Fiber*>(self);
    asan_arrived(nullptr);
    try {
        f->entry_(f->arg_);
    } catch (...) {
        die("an exception left a fiber");
    }
    die("a fiber's entry returned");
}

Fiber& Fiber::current() {
    if (!t_current) {
        t_own.reset(new Fiber());  // the thread's own stack; lives as long as the thread
        t_current = t_own.get();
    }
    return *t_current;
}

Fiber::Fiber() : ok_(true) {
#if defined(QILIN_TSAN)
    tsan_ = __tsan_get_current_fiber();
#endif
}

Fiber::Fiber(Entry entry, void* arg, size_t stack_size) : entry_(entry), arg_(arg) {
#if defined(_WIN32)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    const size_t page = info.dwPageSize;
#else
    const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
#endif
#if defined(_WIN32)
    // Windows runs an exception's handlers on the stack that faulted, pushing their frames below the
    // faulting stack pointer: an overflow onto a lone no-access page left them no room, and the
    // process ended with no crash report. The usable stack ends in a guard page instead, as a thread's
    // own does; below it lie kGuardReserve bytes, within the stack's bounds, where the system raises
    // the stack overflow with room left for the handlers (the thread's SetThreadStackGuarantee), and
    // a last no-access page.
    const size_t guard = page + (kGuardReserve + page - 1) / page * page + page;
#else
    const size_t guard = page;  // (POSIX: the crash report runs on the thread's signal stack)
#endif
    stack_size_ = (stack_size + page - 1) / page * page + guard;
#if defined(_WIN32)
    // Committed whole (pages are only backed once touched): no guard-page growth to emulate.
    void* stack = VirtualAlloc(nullptr, stack_size_, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!stack) return;
    DWORD old = 0;
    if (!VirtualProtect(stack, page, PAGE_NOACCESS, &old) ||
        !VirtualProtect(static_cast<char*>(stack) + guard - page, page, PAGE_READWRITE | PAGE_GUARD, &old)) {
        VirtualFree(stack, 0, MEM_RELEASE);
        return;
    }
#else
    void* stack = mmap(nullptr, stack_size_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (stack == MAP_FAILED) return;
    // Without its guard page a guest recursion too deep would run into whatever lies below.
    if (mprotect(stack, page, PROT_NONE) != 0) {
        munmap(stack, stack_size_);
        return;
    }
#endif
    stack_ = stack;
    guard_ = guard;
    bottom_ = static_cast<char*>(stack_) + guard;
    size_ = stack_size_ - guard;
    auto* top = reinterpret_cast<uintptr_t*>((reinterpret_cast<uintptr_t>(stack_) + stack_size_) & ~uintptr_t{15});
    top_ = reinterpret_cast<unsigned char*>(top);
    const auto start_fn = reinterpret_cast<uintptr_t>(&Fiber::start);
    const auto self = reinterpret_cast<uintptr_t>(this);
    const auto trampoline = reinterpret_cast<uintptr_t>(&qilin_fiber_trampoline);
    // (The words above the frame: zero, so a stack walk out of the trampoline finds no return address.)
#if defined(_WIN32)
    // After the restores and ret the stack pointer is `top` less 4 words of zeros, 16-aligned; the
    // trampoline takes its 32 bytes of shadow space below that.
    tib_base_ = top_;
    tib_limit_ = static_cast<char*>(stack_) + page;
    tib_dealloc_ = stack_;
    uintptr_t* s = top - 4 - kFrameWords;  // (16-aligned, as the switch leaves it)
    for (uintptr_t* w = s; w < top; ++w) *w = 0;
    s[21 + 2] = start_fn;    // r13: what the trampoline calls
    s[21 + 3] = self;        // r12: its argument
    s[21 + 8] = trampoline;  // the return address
#elif defined(__x86_64__)
    // After the pops and ret the stack pointer is `top` less 2 words of zeros, 16-aligned, as a
    // call needs.
    uintptr_t* s = top - 2 - kFrameWords;
    for (uintptr_t* w = s; w < top; ++w) *w = 0;
    s[2] = start_fn;    // r13: what the trampoline calls
    s[3] = self;        // r12: its argument
    s[6] = trampoline;  // the return address
#else
    uintptr_t* s = top - 2 - kFrameWords;  // (after the restores, `top` less 2 words of zeros)
    for (uintptr_t* w = s; w < top; ++w) *w = 0;
    s[0] = start_fn;     // x19: what the trampoline calls
    s[1] = self;         // x20: its argument
    s[11] = trampoline;  // x30
#endif
    sp_ = s;
#if defined(QILIN_TSAN)
    tsan_ = __tsan_create_fiber(0);
#endif
    ok_ = true;
}

Fiber::~Fiber() {
#if defined(QILIN_TSAN)
    if (stack_ && tsan_) __tsan_destroy_fiber(tsan_);
#endif
    if (!stack_) return;
#if defined(_WIN32)
    VirtualFree(stack_, 0, MEM_RELEASE);
#else
    munmap(stack_, stack_size_);
#endif
}

bool Fiber::in_guard(const void* address) {
    const Fiber* f = t_current;
    if (!f || !f->stack_) return false;
    const auto* p = static_cast<const unsigned char*>(address);
    const auto* lo = static_cast<const unsigned char*>(f->stack_);
    return p >= lo && p < lo + f->guard_;
}

bool Fiber::on_fiber_stack() { return t_current && t_current->stack_; }

void Fiber::switch_to() {
    Fiber& from = current();
    if (&from == this) return;
    t_current = this;
#if defined(QILIN_ASAN)
    t_from = &from;
#endif
#if defined(_WIN32)
    const Tib t = tib();
    from.tib_base_ = *t.base, from.tib_limit_ = *t.limit, from.tib_dealloc_ = *t.dealloc;
    *t.base = tib_base_, *t.limit = tib_limit_, *t.dealloc = tib_dealloc_;
#endif
    [[maybe_unused]] void* fake = nullptr;
#if defined(QILIN_ASAN)
    __sanitizer_start_switch_fiber(&fake, bottom_, size_);
#endif
#if defined(QILIN_TSAN)
    __tsan_switch_to_fiber(tsan_, 0);
#endif
    qilin_fiber_switch(&from.sp_, sp_);
    asan_arrived(fake);  // back on `from`
}

bool Fiber::save(Snapshot& out) const {
    if (!stack_ || t_current == this) return false;
    const auto* from = static_cast<const unsigned char*>(sp_);
    const size_t n = static_cast<size_t>(top_ - from);
    out.bytes.resize(n);
    copy_stack(out.bytes.data(), from, n);
    out.sp = sp_;
    return true;
}

bool Fiber::restore(const Snapshot& s) {
    if (!stack_ || t_current == this || !s.sp) return false;
    auto* to = static_cast<unsigned char*>(s.sp);
    if (to < static_cast<const unsigned char*>(bottom_) || to + s.bytes.size() != top_) return false;
#if defined(QILIN_ASAN)
    // (The shadow describes the frames it ran since: the snapshot's own are unknown to it.)
    __asan_unpoison_memory_region(bottom_, size_);
#endif
    copy_stack(to, s.bytes.data(), s.bytes.size());
    sp_ = s.sp;
    return true;
}

}  // namespace qilin::rt

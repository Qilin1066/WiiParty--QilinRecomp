// setjmp and longjmp (MSL's __setjmp at 801C8A1C, longjmp at 801C8B20) as
// Wii Party uses them: for its engine's cooperative processes, each on a
// guest stack of its own (the process code at 80069AF0-8006A980).
//
// A process is made by a setjmp into its jmp_buf whose saved LR and stack
// pointer are then replaced (80069BBC: the entry 80069D70, the top of the
// process's stack), and started by a longjmp to it. The scheduler and the
// processes switch with the same two lines each time (80069DA0, 80069EAC,
// 80069F7C, 8006A910, 8006A954):
//
//     if (setjmp(mine) == 0) longjmp(theirs, 1);
//     ... (here when something longjmps back to `mine`)
//
// Lifted code can't jump into the middle of a C++ function, so each context
// runs on a host fiber (qilin/rt/fiber.hpp) of its own: a longjmp to a
// context suspended in such a switch restores the registers its jmp_buf
// holds and switches to its fiber, whose own longjmp call then returns, and
// the instruction after each of those calls is where the setjmp's nonzero
// return goes too. A longjmp to a jmp_buf whose LR or stack pointer was
// changed since its setjmp starts a new fiber that calls the saved LR. The
// jmp_buf keeps the SDK's layout (the game writes its LR and stack pointer).
#include "coroutines.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "qilin/rt/cpu.hpp"
#include "qilin/rt/fiber.hpp"
#include "qilin/rt/system.hpp"

namespace party {
namespace rt = qilin::rt;
using rt::Cpu;

namespace {

// The jmp_buf (MSL, PowerPC): LR, CR, r1, r2, (r3), r13-r31 from +0x14, then f14-f31 each as the
// double (+0x60 + 16i) and its paired singles (+0x68 + 16i), the FPSCR at +0x180.
constexpr uint32_t kLr = 0x00, kCr = 0x04, kR1 = 0x08, kR2 = 0x0C, kR13 = 0x14, kFprs = 0x60, kFpscr = 0x180;
constexpr size_t kFiberStack = 4u << 20;  // host stack for a process's lifted code

void store_double(uint32_t a, double d) {
    uint64_t v;
    std::memcpy(&v, &d, 8);
    rt::poke32(a, static_cast<uint32_t>(v >> 32));
    rt::poke32(a + 4, static_cast<uint32_t>(v));
}
double load_double(uint32_t a) {
    const uint64_t v = (uint64_t{rt::peek32(a)} << 32) | rt::peek32(a + 4);
    double d;
    std::memcpy(&d, &v, 8);
    return d;
}
void store_single(uint32_t a, double d) {
    const float f = static_cast<float>(d);
    uint32_t v;
    std::memcpy(&v, &f, 4);
    rt::poke32(a, v);
}
double load_single(uint32_t a) {
    const uint32_t v = rt::peek32(a);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

void save(const Cpu& c, uint32_t jb) {
    rt::poke32(jb + kLr, c.lr);
    rt::poke32(jb + kCr, c.cr);
    rt::poke32(jb + kR1, c.r[1]);
    rt::poke32(jb + kR2, c.r[2]);
    for (int i = 13; i < 32; ++i) rt::poke32(jb + kR13 + 4 * (i - 13), c.r[i]);
    for (int i = 14; i < 32; ++i) {
        const uint32_t at = jb + kFprs + 16 * (i - 14);
        store_double(at, c.ps0[i]);
        store_single(at + 8, c.ps0[i]);  // psq_stx with GQR0: both halves as floats
        store_single(at + 12, c.ps1[i]);
    }
    store_double(jb + kFpscr, 0);
}

void restore(Cpu& c, uint32_t jb) {
    c.lr = rt::peek32(jb + kLr);
    c.cr = rt::peek32(jb + kCr);
    c.r[1] = rt::peek32(jb + kR1);
    c.r[2] = rt::peek32(jb + kR2);
    for (int i = 13; i < 32; ++i) c.r[i] = rt::peek32(jb + kR13 + 4 * (i - 13));
    for (int i = 14; i < 32; ++i) {
        const uint32_t at = jb + kFprs + 16 * (i - 14);
        c.ps0[i] = load_double(at);
        // (longjmp's psq_lx after the lfd leaves both halves the singles)
        c.ps0[i] = load_single(at + 8);
        c.ps1[i] = load_single(at + 12);
    }
}

// Where a setjmp left each jmp_buf: the fiber that made it, and the LR and stack pointer it saved.
struct Context {
    rt::Fiber* fiber;
    uint32_t lr, sp;
};
// A fiber started for a jmp_buf: runs the function its LR names on the stack its r1 names.
struct Started {
    Cpu* cpu = nullptr;
    uint32_t jb = 0;
    std::unique_ptr<rt::Fiber> fiber;
};

struct State {
    std::unordered_map<uint32_t, Context> contexts;
    std::unordered_map<uint32_t, std::unique_ptr<Started>> started;  // by jmp_buf
    std::vector<std::unique_ptr<Started>> retired;  // replaced while running: freed later
};
thread_local State t_state;

void run_started(void* arg) {
    auto* s = static_cast<Started*>(arg);
    Cpu& c = *s->cpu;
    const uint32_t entry = c.lr;
    rt::call(c, entry);
    rt::fatal(&c, "a process started by longjmp at %08X returned (its jmp_buf %08X)", entry, s->jb);
}

void forget(rt::Fiber* fiber) {
    for (auto it = t_state.contexts.begin(); it != t_state.contexts.end();)
        it = it->second.fiber == fiber ? t_state.contexts.erase(it) : std::next(it);
}

// __setjmp(jmp_buf) -> 0
void setjmp(Cpu& c) {
    const uint32_t jb = c.r[3];
    save(c, jb);
    t_state.contexts[jb] = {&rt::Fiber::current(), c.lr, c.r[1]};
    c.r[3] = 0;
}

// longjmp(jmp_buf, value)
void longjmp(Cpu& c) {
    const uint32_t jb = c.r[3], value = c.r[4] ? c.r[4] : 1;
    rt::Fiber& here = rt::Fiber::current();
    const auto known = t_state.contexts.find(jb);
    const bool same = known != t_state.contexts.end() && known->second.lr == rt::peek32(jb + kLr) &&
                      known->second.sp == rt::peek32(jb + kR1);
    if (same) {
        rt::Fiber* there = known->second.fiber;
        if (there == &here)
            rt::fatal(&c, "longjmp to %08X, a setjmp of the same process (from %08X): not supported", jb, c.lr);
        restore(c, jb);
        c.r[3] = value;
        there->switch_to();
        return;  // resumed: by a longjmp to one of this fiber's jmp_bufs, which set the Cpu to it
    }
    // A new process: its own fiber, calling the jmp_buf's LR on the jmp_buf's stack.
    auto s = std::make_unique<Started>();
    s->cpu = &c;
    s->jb = jb;
    s->fiber = std::make_unique<rt::Fiber>(run_started, s.get(), kFiberStack);
    if (!s->fiber->ok()) rt::fatal(&c, "longjmp to %08X: no fiber for a new process", jb);
    if (auto old = t_state.started.find(jb); old != t_state.started.end()) {
        // The jmp_buf's last process is done with (abandoned in its final switch): its fiber goes.
        forget(old->second->fiber.get());
        if (old->second->fiber.get() == &here) t_state.retired.push_back(std::move(old->second));
        else old->second.reset();
    }
    Started* run = s.get();
    t_state.started[jb] = std::move(s);
    restore(c, jb);
    c.r[3] = value;
    run->fiber->switch_to();
    // (back here when something longjmps to a jmp_buf this fiber set)
    if (&rt::Fiber::current() != &here) rt::fatal(&c, "longjmp: came back on another fiber");
    t_state.retired.erase(std::remove_if(t_state.retired.begin(), t_state.retired.end(),
                                         [&](const std::unique_ptr<Started>& r) { return r->fiber.get() != &here; }),
                          t_state.retired.end());
}

const rt::Provided kReplacements[] = {
    {0x801C8A1Cu, "__setjmp", setjmp},
    {0x801C8B20u, "longjmp", longjmp},
};

}  // namespace

std::span<const rt::Provided> coroutine_replacements() { return kReplacements; }

}  // namespace party

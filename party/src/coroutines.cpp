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
// jmp_buf keeps the SDK's layout (the game writes its LR and stack pointer,
// and copies jmp_bufs whole).
//
// Not yet: resuming a point twice. mg405 (Flap Hurdles) copies a process's
// jmp_buf and guest stack at a yield (a checkpoint), lets it run on to its end,
// and later copies them back and resumes it there again; the host stack of
// that moment is gone, so the longjmp ends in "call to 85C7080C, which isn't
// the start of a function". That needs a fiber's host stack kept with each
// such point (fibers of our own on Windows too, whose system fibers can't).
#include "coroutines.hpp"

#include <cstdlib>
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

// Each setjmp is told apart by a serial it writes in the jmp_buf's unused word (+0x10, MSL's
// setjmp skips it): the game copies jmp_bufs. mg405 (Flap Hurdles) keeps a stack of process
// states, pushing a suspended process's jmp_buf and guest stack away, running other processes on
// the same jmp_buf and stack, then copying the old ones back and resuming it (85C70C60), which
// address alone can't tell from the process that last used the jmp_buf.
constexpr uint32_t kSerial = 0x10;

// A setjmp's state: the fiber that made it, and the LR and stack pointer it saved. A fiber has
// one at most, its last: once it runs on from there, its host stack no longer matches the older.
struct Point {
    rt::Fiber* fiber;
    uint32_t lr, sp;
};
// A fiber started by a longjmp: runs the function its jmp_buf's LR names on the stack its r1 names.
struct Started {
    Cpu* cpu = nullptr;
    uint32_t jb = 0;
    std::unique_ptr<rt::Fiber> fiber;
};

struct State {
    uint32_t serial = 0;
    std::unordered_map<uint32_t, Point> points;            // by serial
    std::unordered_map<rt::Fiber*, uint32_t> latest;       // each fiber's point
    std::vector<std::unique_ptr<Started>> started;
};
thread_local State t_state;
// PARTY_TRACE_JMP=1: every setjmp and longjmp in the log (from the start of a minigame on, it's many).
const bool kTrace = std::getenv("PARTY_TRACE_JMP") != nullptr;

void run_started(void* arg) {
    auto* s = static_cast<Started*>(arg);
    Cpu& c = *s->cpu;
    const uint32_t entry = c.lr;
    rt::call(c, entry);
    rt::fatal(&c, "a process started by longjmp at %08X returned (its jmp_buf %08X)", entry, s->jb);
}

// Frees the started fibers that nothing can resume: suspended with no point (done with, in a
// final longjmp). Runs on the fiber just resumed, so never frees the one running.
void collect() {
    rt::Fiber* here = &rt::Fiber::current();
    std::erase_if(t_state.started, [&](const std::unique_ptr<Started>& s) {
        return s->fiber.get() != here && !t_state.latest.contains(s->fiber.get());
    });
}

// __setjmp(jmp_buf) -> 0
void setjmp(Cpu& c) {
    const uint32_t jb = c.r[3];
    rt::Fiber* here = &rt::Fiber::current();
    save(c, jb);
    const uint32_t serial = 0x51000000u | (++t_state.serial & 0x00FFFFFFu);
    rt::poke32(jb + kSerial, serial);
    if (const auto old = t_state.latest.find(here); old != t_state.latest.end()) t_state.points.erase(old->second);
    t_state.points[serial] = {here, c.lr, c.r[1]};
    t_state.latest[here] = serial;
    if (kTrace) rt::log("setjmp %08X (%08X) from %08X, sp %08X, fiber %p", jb, serial, c.lr, c.r[1], static_cast<void*>(here));
    c.r[3] = 0;
}

// longjmp(jmp_buf, value)
void longjmp(Cpu& c) {
    const uint32_t jb = c.r[3], value = c.r[4] ? c.r[4] : 1;
    rt::Fiber& here = rt::Fiber::current();
    const uint32_t serial = rt::peek32(jb + kSerial);
    const auto known = t_state.points.find(serial);
    // A changed LR or stack pointer: the game made a new process of the jmp_buf.
    const bool resume = known != t_state.points.end() && known->second.lr == rt::peek32(jb + kLr) &&
                        known->second.sp == rt::peek32(jb + kR1);
    if (kTrace)
        rt::log("longjmp %08X (%08X) from %08X (fiber %p): %s, to %08X sp %08X", jb, serial, c.lr,
                static_cast<void*>(&here), resume ? "resume" : "new", rt::peek32(jb + kLr), rt::peek32(jb + kR1));
    rt::Fiber* there = nullptr;
    if (resume) {
        there = known->second.fiber;
        if (there == &here)
            rt::fatal(&c, "longjmp to %08X, a setjmp of the same process (from %08X): not supported", jb, c.lr);
        t_state.latest.erase(there);  // it runs on from its point
        t_state.points.erase(known);
    } else {
        auto s = std::make_unique<Started>();
        s->cpu = &c;
        s->jb = jb;
        s->fiber = std::make_unique<rt::Fiber>(run_started, s.get(), kFiberStack);
        if (!s->fiber->ok()) rt::fatal(&c, "longjmp to %08X: no fiber for a new process", jb);
        there = s->fiber.get();
        t_state.started.push_back(std::move(s));
    }
    restore(c, jb);
    c.r[3] = value;
    there->switch_to();
    // Back here when something longjmps to this fiber's point, which set the Cpu to it.
    if (&rt::Fiber::current() != &here) rt::fatal(&c, "longjmp: came back on another fiber");
    collect();
}

const rt::Provided kReplacements[] = {
    {0x801C8A1Cu, "__setjmp", setjmp},
    {0x801C8B20u, "longjmp", longjmp},
};

}  // namespace

std::span<const rt::Provided> coroutine_replacements() { return kReplacements; }

}  // namespace party

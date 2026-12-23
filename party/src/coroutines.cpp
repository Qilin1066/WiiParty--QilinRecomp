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
// A process can be resumed at the same point more than once: mg405 (Flap
// Hurdles) copies a process's jmp_buf and guest stack at a yield (a
// checkpoint), lets it run on to its end, and later copies them back and
// resumes it there again. So each time a process is resumed from a point, the
// host stack of its fiber is saved with the point first (Fiber::save), and a
// longjmp to a point its fiber has run on from puts that back (Fiber::restore)
// before switching to it; when the process rewinds itself, a helper fiber
// does it. Saved stacks are let go once the point's serial is nowhere in
// guest memory (looked for when they add up to more than kSavedBudget).
#include "coroutines.hpp"

#include <cstdlib>
#include <cstring>
#include <exception>
#include <utility>
#include <memory>
#include <unordered_map>
#include <vector>

#include "qilin/rt/cpu.hpp"
#include "qilin/rt/fiber.hpp"
#include "qilin/rt/system.hpp"
#include "modules.hpp"
#include "sdk.hpp"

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
// psq_stx and psq_lx through GQR0 (type 0), as Broadway does them: the store truncates (it doesn't
// round) and flushes a single subnormal to zero, and the load keeps a NaN's bits (the host's float
// conversions round to nearest and quiet a signalling NaN).
void store_single(uint32_t a, double d) { rt::poke32(a, rt::fp::store_single_ftz(d)); }
double load_single(uint32_t a) { return rt::fp::load_single(rt::peek32(a)); }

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
constexpr uint32_t kSerialMark = 0x51000000u;  // a serial's top byte, which the collector looks for
constexpr size_t kSavedBudget = 64u << 20;     // saved stacks' bytes before looking which are still wanted

// A setjmp's state: the fiber that made it, the LR and stack pointer it saved, and once the fiber
// has been resumed from there, its host stack as it was (else the point is only good while the
// fiber is still suspended at it).
struct Point {
    rt::Fiber* fiber;
    uint32_t lr, sp;
    std::shared_ptr<rt::Fiber::Snapshot> saved;
};
// A fiber started by a longjmp: runs the function its jmp_buf's LR names on the stack its r1 names.
struct Started {
    Cpu* cpu = nullptr;
    uint32_t jb = 0;
    std::unique_ptr<rt::Fiber> fiber;
};

struct State {
    uint32_t serial = 0;
    std::unordered_map<uint32_t, Point> points;       // by serial
    std::unordered_map<rt::Fiber*, uint32_t> at;      // the point each suspended fiber is at, if any
    std::unordered_map<rt::Fiber*, uint32_t> holding;  // how many points each fiber made (collect's "needed")
    std::vector<std::unique_ptr<Started>> started;
    size_t saved_bytes = 0;
    // The helper that puts back the fiber running now (a process rewinding itself).
    std::unique_ptr<rt::Fiber> helper;
    rt::Fiber* put_back = nullptr;
    std::shared_ptr<rt::Fiber::Snapshot> put_back_as;
    // The guest thread's own host stack (the first longjmp is made there), and what a process
    // passes back to it: OSExitThread or a cancel (threads.cpp's exceptions) unwind the thread
    // from where it began, which no fiber's stack holds (fiber.cpp: nothing may leave a fiber).
    rt::Fiber* root = nullptr;
    std::exception_ptr unwinding;
};
thread_local State t_state;
// PARTY_TRACE_JMP=1: every setjmp and longjmp in the log (from the start of a minigame on, it's many).
const bool kTrace = std::getenv("PARTY_TRACE_JMP") != nullptr;

void run_started(void* arg) {
    auto* s = static_cast<Started*>(arg);
    Cpu& c = *s->cpu;
    const uint32_t entry = c.lr;
    try {
        rt::call(c, entry);
    } catch (...) {  // the thread ends (or is cancelled) in a process: it unwinds on its own stack
        if (!t_state.root) rt::fatal(&c, "a process ended its thread, and the thread's own stack is unknown");
        t_state.unwinding = std::current_exception();
        t_state.root->switch_to();  // (never back: nothing resumes this fiber)
    }
    rt::fatal(&c, "a process started by longjmp at %08X returned (its jmp_buf %08X)", entry, s->jb);
}

void run_helper(void*) {
    for (;;) {
        rt::Fiber* f = t_state.put_back;
        if (!f || !f->restore(*t_state.put_back_as)) rt::fatal(nullptr, "longjmp: cannot put a process back");
        t_state.put_back = nullptr;
        t_state.put_back_as.reset();
        f->switch_to();
    }
}

void drop(std::unordered_map<uint32_t, Point>::iterator p) {
    if (p->second.saved) t_state.saved_bytes -= p->second.saved->bytes.size();
    if (const auto h = t_state.holding.find(p->second.fiber); h != t_state.holding.end() && --h->second == 0) t_state.holding.erase(h);
    t_state.points.erase(p);
}

// Lets go of the saved stacks whose serial is nowhere in guest memory any more (no jmp_buf, nor a
// copy of one, holds it), then of the started fibers nothing can resume.
void collect_saved() {
    std::unordered_map<uint32_t, bool> wanted;
    for (const auto& [serial, p] : t_state.points)
        if (p.saved) wanted.emplace(serial, false);
    const auto scan = [&](uint32_t from, uint32_t to) {
        const uint8_t* m = rt::guest_ptr(from);
        for (uint32_t i = 0; i + 4 <= to - from; i += 4)
            if (m[i] == (kSerialMark >> 24)) {
                const uint32_t v = (uint32_t{m[i]} << 24) | (uint32_t{m[i + 1]} << 16) | (uint32_t{m[i + 2]} << 8) | m[i + 3];
                if (auto w = wanted.find(v); w != wanted.end()) w->second = true;
            }
    };
    scan(0x80000000u, 0x81800000u);               // MEM1
    scan(0x82000000u, party::module_space_end());  // the modules' data
    scan(0x90000000u, 0x94000000u);               // MEM2
    size_t dropped = 0;
    for (const auto& [serial, found] : wanted)
        if (!found) {
            const auto p = t_state.points.find(serial);
            if (t_state.at.contains(p->second.fiber) && t_state.at[p->second.fiber] == serial) {
                // (still suspended there: only the copy goes)
                t_state.saved_bytes -= p->second.saved->bytes.size();
                p->second.saved.reset();
            } else {
                drop(p);
            }
            ++dropped;
        }
    if (kTrace) rt::log("longjmp: %zu saved stacks let go, %zu kept (%zu KB)", dropped, wanted.size() - dropped, t_state.saved_bytes >> 10);
}

// Frees the started fibers that nothing can resume (suspended at no point, with no saved stack:
// done with, in a final longjmp). Runs on the fiber just resumed, so never frees the one running.
void collect() {
    if (t_state.saved_bytes > kSavedBudget) collect_saved();
    rt::Fiber* here = &rt::Fiber::current();
    // (By the points' count per fiber, kept as they come and go: a map of every point's fiber was
    // made again at each longjmp, and with the thousands of points a menu's processes leave, that
    // was most of the game thread's time, the menus at 20 to 30 frames a second.)
    std::erase_if(t_state.started, [&](const std::unique_ptr<Started>& s) {
        rt::Fiber* f = s->fiber.get();
        return f != here && !t_state.holding.contains(f) && t_state.put_back != f;
    });
}

// __setjmp(jmp_buf) -> 0
void setjmp(Cpu& c) {
    const uint32_t jb = c.r[3];
    rt::Fiber* here = &rt::Fiber::current();
    save(c, jb);
    // Past 2^24 setjmps the serials wrap: one still held by a point (a process suspended there all
    // along) is skipped. Taking it over dropped that point while its fiber still named it, so its
    // next setjmp dropped the new owner's point and a longjmp to it called into a function's middle.
    uint32_t serial;
    do serial = kSerialMark | (++t_state.serial & 0x00FFFFFFu);
    while (t_state.points.contains(serial));
    rt::poke32(jb + kSerial, serial);
    // An earlier setjmp of this fiber's, not suspended at: good only with a saved stack.
    if (const auto old = t_state.at.find(here); old != t_state.at.end()) {
        if (const auto p = t_state.points.find(old->second); p != t_state.points.end() && !p->second.saved) drop(p);
    }
    t_state.points[serial] = {here, c.lr, c.r[1], nullptr};
    ++t_state.holding[here];
    t_state.at[here] = serial;
    if (kTrace) rt::log("setjmp %08X (%08X) from %08X, sp %08X, fiber %p", jb, serial, c.lr, c.r[1], static_cast<void*>(here));
    c.r[3] = 0;
}

// longjmp(jmp_buf, value)
void longjmp(Cpu& c) {
    const uint32_t jb = c.r[3], value = c.r[4] ? c.r[4] : 1;
    rt::Fiber& here = rt::Fiber::current();
    if (!t_state.root) t_state.root = &here;  // (fibers exist only after a first longjmp: this is the thread's stack)
    const uint32_t serial = rt::peek32(jb + kSerial);
    const auto known = t_state.points.find(serial);
    // A changed LR or stack pointer: the game made a new process of the jmp_buf.
    const bool resume = known != t_state.points.end() && known->second.lr == rt::peek32(jb + kLr) &&
                        known->second.sp == rt::peek32(jb + kR1);
    rt::Fiber* there = nullptr;
    const char* how = "new";
    if (resume) {
        Point& p = known->second;
        there = p.fiber;
        const auto at = t_state.at.find(there);
        if (at != t_state.at.end() && at->second == serial) {
            // Suspended there: saved first (its stack as it is now), then resumed.
            how = "resume";
            if (there == &here)
                rt::fatal(&c, "longjmp to %08X, a setjmp of the same process (from %08X): not supported", jb, c.lr);
            auto s = std::make_shared<rt::Fiber::Snapshot>();
            if (there->save(*s)) {
                if (p.saved) t_state.saved_bytes -= p.saved->bytes.size();
                t_state.saved_bytes += s->bytes.size();
                p.saved = std::move(s);
            }
            t_state.at.erase(at);
            if (!p.saved) drop(known);  // (the thread's own stack: not saved, so good once)
        } else {
            // Run on from there since: put back as it was.
            how = "rewind";
            if (!p.saved)
                rt::fatal(&c, "longjmp to %08X: its process has run on from that point (%08X), and its stack wasn't saved", jb,
                          p.lr);
            if (at != t_state.at.end()) {
                // (where it's suspended now is gone with the rewind)
                if (const auto q = t_state.points.find(at->second); q != t_state.points.end() && !q->second.saved) drop(q);
                t_state.at.erase(at);
            }
            if (there != &here) {
                if (!there->restore(*p.saved)) rt::fatal(&c, "longjmp to %08X: cannot put its process back", jb);
            } else {
                // This fiber itself, which can't be overwritten while it runs: by the helper.
                if (!t_state.helper) {
                    t_state.helper = std::make_unique<rt::Fiber>(run_helper, nullptr, 64u << 10);
                    if (!t_state.helper->ok()) rt::fatal(&c, "longjmp: no fiber to put a process back with");
                }
                t_state.put_back = there;
                t_state.put_back_as = p.saved;
                there = t_state.helper.get();
            }
        }
    } else {
        auto s = std::make_unique<Started>();
        s->cpu = &c;
        s->jb = jb;
        s->fiber = std::make_unique<rt::Fiber>(run_started, s.get(), kFiberStack);
        if (!s->fiber->ok()) rt::fatal(&c, "longjmp to %08X: no fiber for a new process", jb);
        there = s->fiber.get();
        t_state.started.push_back(std::move(s));
    }
    if (kTrace)
        rt::log("longjmp %08X (%08X) from %08X (fiber %p): %s, to %08X sp %08X", jb, serial, c.lr, static_cast<void*>(&here),
                how, rt::peek32(jb + kLr), rt::peek32(jb + kR1));
    restore(c, jb);
    c.r[3] = value;
    there->switch_to();
    if (t_state.unwinding) std::rethrow_exception(std::exchange(t_state.unwinding, nullptr));  // (see State::root)
    // Back here when something longjmps to this fiber's point, which set the Cpu to it.
    if (&rt::Fiber::current() != &here) rt::fatal(&c, "longjmp: came back on another fiber");
    collect();
}

// By name: the SDK table's (sdk.hpp), found in any build at lift time by their shape.
const Hle kReplacements[] = {
    {"__setjmp", setjmp},
    {"longjmp", longjmp},
};

}  // namespace

std::span<const rt::Provided> coroutine_replacements() {
    static const auto list = resolve(kReplacements);
    return list;
}

}  // namespace party

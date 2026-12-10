// Fibers (qilin/rt/fiber.hpp): switching, and a suspended fiber saved and put back, so the same
// point is resumed more than once (Wii Party's minigames rewind processes to checkpoints) -
// from deep in nested calls, with values in callee-saved integer and floating-point registers,
// after the fiber ran to its end, from a fiber other than the thread's own, and on several
// threads at once.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "qilin/rt/fiber.hpp"

using qilin::rt::Fiber;

// ThreadSanitizer keeps its own record of each fiber's calls, beside the stack: a fiber put back
// returns from calls it no longer records, and it fails. Under it only the switches are tested.
#if defined(__SANITIZE_THREAD__)
constexpr bool kRewinds = false;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
constexpr bool kRewinds = false;
#else
constexpr bool kRewinds = true;
#endif
#else
constexpr bool kRewinds = true;
#endif

namespace {

struct Run {
    Fiber* back = nullptr;  // where the worker yields to
    long value = 0;         // what it yielded
    int depth = 0;
};
thread_local Run* t_run = nullptr;

#if defined(_MSC_VER) && !defined(__clang__)
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif

NOINLINE void yield(long v) {
    t_run->value = v;
    t_run->back->switch_to();
}

// Values kept across the yields in locals (callee-saved registers or the stack), integer and
// floating-point, through several nested calls.
NOINLINE long deep(int depth, long base) {
    long local = base * 10 + depth;
    double scaled = static_cast<double>(base) * 1.5 + depth;
    if (depth == 0) {
        for (long i = 0; i < 4; ++i) {
            yield(local * 100 + i + static_cast<long>(scaled));
            scaled += 0.25;
            local += 1;
        }
        return local + static_cast<long>(scaled * 4);
    }
    const long below = deep(depth - 1, base + depth);
    return below + local + static_cast<long>(scaled * 2);
}

void worker(void* arg) {
    auto* run = static_cast<Run*>(arg);
    t_run = run;
    const long total = deep(run->depth, 7);
    for (;;) yield(-total);  // done: suspended for good, as a process that ended
}

std::atomic<int> failures{0};
void expect(bool ok, const char* what, long got, long want) {
    if (ok) return;
    std::fprintf(stderr, "fiber_test: %s: got %ld, expected %ld\n", what, got, want);
    ++failures;
}

// The worker yields v0 v1 v2 v3 then -total. Saved after v1 and rewound to there more than once,
// it yields v2 v3 -total again each time.
void scenario(Fiber& host, int depth) {
    Run run;
    run.back = &host;
    run.depth = depth;
    t_run = &run;
    Fiber w(worker, &run, 256u << 10);
    if (!w.ok()) {
        std::fprintf(stderr, "fiber_test: no fiber\n");
        std::exit(1);
    }
    std::vector<long> first;
    for (int i = 0; i < 5; ++i) {
        w.switch_to();
        first.push_back(run.value);
    }
    expect(first[4] < 0, "the worker's total", first[4], -1);
    if (!kRewinds) return;

    // Again from the start, saving after the second yield.
    Run run2 = run;
    t_run = &run2;
    Fiber w2(worker, &run2, 256u << 10);
    Fiber::Snapshot at1;
    w2.switch_to();
    w2.switch_to();
    expect(run2.value == first[1], "yield 1", run2.value, first[1]);
    if (!w2.save(at1)) expect(false, "save", 0, 1);
    for (int i = 2; i < 5; ++i) {
        w2.switch_to();
        expect(run2.value == first[static_cast<size_t>(i)], "the first pass", run2.value, first[static_cast<size_t>(i)]);
    }
    for (int again = 0; again < 3; ++again) {
        if (!w2.restore(at1)) expect(false, "restore", 0, 1);
        for (int i = 2; i < 5; ++i) {
            w2.switch_to();
            expect(run2.value == first[static_cast<size_t>(i)], "after a rewind", run2.value, first[static_cast<size_t>(i)]);
        }
    }
    // A rewind before the end, then onwards.
    w2.restore(at1);
    w2.switch_to();
    expect(run2.value == first[2], "rewound, one yield", run2.value, first[2]);
    w2.restore(at1);
    w2.switch_to();
    w2.switch_to();
    expect(run2.value == first[3], "rewound again, two yields", run2.value, first[3]);
    // Not allowed: the running fiber, or one without a stack of its own.
    Fiber::Snapshot none;
    expect(!host.save(none), "saving the running fiber", 1, 0);
}

// The same from a fiber of its own (the coroutines' case: a process rewinds another).
void nested_entry(void* arg) {
    auto* done = static_cast<Fiber**>(arg);
    Fiber& self = Fiber::current();
    scenario(self, 3);
    scenario(self, 9);
    done[0]->switch_to();
}

void thread_body() {
    scenario(Fiber::current(), 0);
    scenario(Fiber::current(), 6);
    Fiber* back[1] = {&Fiber::current()};
    Fiber nested(nested_entry, back, 1u << 20);
    nested.switch_to();
}

}  // namespace

int main() {
    thread_body();
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back(thread_body);
    for (auto& t : threads) t.join();
    if (failures.load()) {
        std::fprintf(stderr, "fiber_test: %d failures\n", failures.load());
        return 1;
    }
    std::puts("fiber_test: ok");
    return 0;
}

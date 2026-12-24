// The thread model (threads.cpp).
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "qilin/rt/system.hpp"

namespace party {

// The main thread: the OS's default thread, running on `main_cpu`.
void init_threads(qilin::rt::Cpu& main_cpu);
std::span<const qilin::rt::Provided> thread_replacements();

// Sleep the running thread on a queue (a guest OSThreadQueue's address, or a
// key of the runtime's own below 0x80000000), and wake every thread on one.
void wait_on(qilin::rt::Cpu& c, uint32_t queue);
void wake_all(qilin::rt::Cpu& c, uint32_t queue);

// Whether the running guest thread can sleep here with the others going on: not in an interrupt's
// work, with interrupts or the scheduler off, nor before the threads are set up.
bool guest_can_wait();

// A synchronous call into IOS (a NAND write) that the runtime has already done: the running
// thread sleeps `ticks` of the time base, as the console's thread waits that long for IOS's
// reply, so the game's other threads run meanwhile. Wii Party's save thread sets a busy flag,
// writes, and clears it, while the main thread waits a retrace at a time to see it set and then
// cleared: a write finished at once, within one retrace, left it waiting for good (the first
// save hung under PARTY_REPLAY every time, and could in real time on a fast disk).
void io_wait(qilin::rt::Cpu& c, uint64_t ticks);

// Run fn(arg) on a new host thread with a stack big enough for lifted code
// (16 MB), detached.
void run_on_host_thread(void (*fn)(void*), void* arg);

// A guest thread's function returned or it called OSExitThread: hand the guest
// CPU on. Returns once another thread runs; its host thread then ends.
void finish_thread(qilin::rt::Cpu& c, uint32_t value);

// For the watchdog's log (main.cpp), from another host thread while the game seems stuck: the
// running guest thread, its LR and stack pointer as last written back, and the return addresses
// on its stack's back chain. Read without a lock: a rough picture, not a consistent one.
std::string describe_running_thread();

}  // namespace party

// The SDK functions only Wii Party's December 2009 build has (or has where
// Wii Sports Resort's matching doesn't find them): what the lifted game calls
// in libraries the plan replaces. By name: where each sits is the SDK table's
// (sdk_symbols.inc, PARTY_READ in tools/analysis/sdk_symbols.py), found in any
// build at lift time by its shape (sdk.hpp).
#include "sdk_party.hpp"

#include <cstdint>

#include "sdk.hpp"

namespace party {
namespace rt = qilin::rt;
using rt::Cpu;

namespace {

void nothing(Cpu&) {}
void returns_zero(Cpu& c) { c.r[3] = 0; }

// VIGetNextField (80148A40): the field the next retrace shows. The runtime shows whole frames, as
// a progressive picture: always the first.
void VIGetNextField(Cpu& c) { c.r[3] = 1; }

// The time before the picture dims (80148F10, after VIEnableDimming: it sets the mode, 0 default,
// 1 or 2 longer, and returns the one before): kept, and never reached (VI_RetracesUntilDimming).
uint32_t g_dimming_time = 0;
void VISetTimeToDimming(Cpu& c) {
    const uint32_t before = g_dimming_time;
    g_dimming_time = c.r[3];
    c.r[3] = before;
}

// DVDSetAutoFatalMessaging (8015BAB0, and its twin at 8016EA10): whether a disc error shows the
// system's fatal message; returns the setting before. Disc reads don't fail here.
bool g_fatal_messaging[2] = {};
template <int N>
void DVDSetAutoFatalMessaging(Cpu& c) {
    const bool on = c.r[3] != 0;
    c.r[3] = g_fatal_messaging[N] ? 1 : 0;
    g_fatal_messaging[N] = on;
}

// OSGetStackPointer (801383F0): r1.
void OSGetStackPointer(Cpu& c) { c.r[3] = c.r[1]; }

// OSSwitchFiber(pc, stack) (80138400) and OSSwitchFiberEx(a0, a1, a2, a3, pc, stack) (80138430):
// call pc on another stack, a frame there linking back to the caller's (whose LR slot keeps the
// return), and come back to the caller's stack.
void switch_fiber(Cpu& c, uint32_t pc, uint32_t stack) {
    const uint32_t sp = c.r[1], lr = c.lr;
    rt::poke32(stack - 8, sp);
    rt::poke32(sp + 4, lr);
    c.r[1] = stack - 8;
    rt::call(c, pc);
    c.r[1] = sp;
    c.lr = lr;
}
void OSSwitchFiber(Cpu& c) { switch_fiber(c, c.r[3], c.r[4]); }
void OSSwitchFiberEx(Cpu& c) { switch_fiber(c, c.r[7], c.r[8]); }

const Hle kReplacements[] = {
    // DCTouchRange: a cache prefetch (dcbt over the range).
    {"DCTouchRange", nothing},
    {"OSGetStackPointer", OSGetStackPointer},
    {"OSSwitchFiber", OSSwitchFiber},
    {"OSSwitchFiberEx", OSSwitchFiberEx},
    // OSGetResetCode: the cold boot's.
    {"OSGetResetCode", returns_zero},
    // After OSSetPowerCallback (801412F0 in SUPE01): takes back a state-event callback (clears it)
    // and registers the STM event handler: returns the callback before, none here.
    {"OS_TakeStateEventCallback", returns_zero},
    {"VIGetNextField", VIGetNextField},
    {"VISetTimeToDimming", VISetTimeToDimming},
    {"DVDSetAutoFatalMessaging", DVDSetAutoFatalMessaging<0>},
    {"DVD_SetAutoFatalMessaging2", DVDSetAutoFatalMessaging<1>},
    // A channel's idle time restarted (OSGetTime into its +0xAE8): the auto-sleep count, which the
    // runtime's remotes don't keep.
    {"WPAD_RestartIdleTime", nothing},
};

}  // namespace

std::span<const rt::Provided> sdk_party_replacements() {
    static const auto list = resolve(kReplacements);
    return list;
}

}  // namespace party

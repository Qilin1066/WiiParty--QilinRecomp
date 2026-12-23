// Wii Party's relocatable modules (modules.cpp): linked at the places they were
// lifted at.
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>

#include "qilin/rt/system.hpp"

namespace party {

// The dispatcher's table: main.dol's functions, then every built module's.
std::span<const qilin::rt::FunctionEntry> modules_function_table(std::span<const qilin::rt::FunctionEntry> main_functions);
// The disc's modules placed as the recompiler placed them, and the module space backed
// with memory: after rt::init, before the game starts. `disc`: the extracted disc's folder.
void modules_init(const std::filesystem::path& disc);
// OSLink and OSUnlink.
std::span<const qilin::rt::Provided> module_replacements();
// The end of the module space (from 0x82000000; there when modules_init has run).
uint32_t module_space_end();
// The same, as the hardware's consumers read it (set by modules_init; none before).
inline uint32_t g_module_space_end = 0x82000000u;
// Where the memory holding physical address `a` (top three bits ignored, as the GPU and DSP do)
// ends: MEM1's 0x01800000, MEM2's 0x14000000, or the module space's end (physical 0x02000000 on:
// a minigame's own static vertex arrays, display lists, textures and samples are there, where the
// console has them in a heap); 0 when `a` is in none of them.
inline uint32_t physical_end(uint32_t a) {
    a &= 0x1FFFFFFFu;
    if (a < 0x01800000u) return 0x01800000u;
    if (a >= 0x10000000u && a < 0x14000000u) return 0x14000000u;
    const uint32_t modules = g_module_space_end & 0x1FFFFFFFu;
    if (a >= 0x02000000u && a < modules) return modules;
    return 0;
}
// Whether `size` bytes from physical `a` lie in one of them.
inline bool physical_in_memory(uint32_t a, uint64_t size) {
    const uint32_t end = physical_end(a);
    return end && uint64_t{a & 0x1FFFFFFFu} + size <= end;
}

}  // namespace party

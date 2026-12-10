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

}  // namespace party

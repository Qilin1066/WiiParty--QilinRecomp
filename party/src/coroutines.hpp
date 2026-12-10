// setjmp and longjmp for Wii Party's cooperative processes, on host fibers (coroutines.cpp).
#pragma once

#include <span>

#include "qilin/rt/system.hpp"

namespace party {

std::span<const qilin::rt::Provided> coroutine_replacements();

}  // namespace party

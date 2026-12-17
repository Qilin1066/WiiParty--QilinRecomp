// The SDK functions only Wii Party's build has, replaced by their names (sdk_party.cpp, sdk.hpp).
#pragma once

#include <span>

#include "qilin/rt/system.hpp"

namespace party {

std::span<const qilin::rt::Provided> sdk_party_replacements();

}  // namespace party

// Relocatable modules (REL): Wii Party's scenes and minigames, ~110 of them in
// files/rel/*.rel.lz, each linked by the game's OSLink into memory its heap
// gives it.
//
// The recompiler lifts each module ahead of time at one fixed address of its
// own, in a part of the guest address space the Wii leaves empty (the module
// space, between MEM1 and MEM2): every module, its BSS after it, in the order
// of their module IDs (`Layout`). The runtime's OSLink (party/src/modules.cpp)
// links the module the game loaded at that same address, with the same code
// as here (`link`), so the lifted code's addresses are the module's: nothing
// in the lifted code is relocated at run time.
//
// Shared by the recompiler and the runtime: runtime code, no std::format.
#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace qilin {

// Where modules are placed: virtual 0x82000000-0x8FFFFFFF, physical
// 0x02000000-0x0FFFFFFF, between MEM1's end (0x81800000) and MEM2's start.
inline constexpr uint32_t kModuleSpace = 0x82000000u;
inline constexpr uint32_t kModuleSpaceSize = 0x0E000000u;

// The LZ77 variant (type 0x11) Wii Party compresses its RELs with: what the
// game's own decompressor reads. `limit`: stop after that many bytes (a
// module's header and section table, without the rest). Errors come back as a
// message.
std::expected<std::vector<uint8_t>, std::string> lz11_decompress(std::span<const uint8_t> in, uint32_t limit = 0xFFFFFFFFu);
// The size of what a 0x11 stream holds, from its header; 0 if it isn't one.
uint32_t lz11_size(std::span<const uint8_t> in);

// A REL's header, as the file has it (version 1 to 3).
struct RelHeader {
    uint32_t id = 0, section_count = 0, section_table = 0, name_offset = 0, name_size = 0, version = 0;
    uint32_t bss_size = 0, rel_offset = 0, imp_offset = 0, imp_size = 0;
    uint8_t prolog_section = 0, epilog_section = 0, unresolved_section = 0, bss_section = 0;
    uint32_t prolog = 0, epilog = 0, unresolved = 0;
    uint32_t align = 1, bss_align = 1, fix_size = 0;
};
// `file`: the module's first bytes, at least its header and section table; `size`: the
// whole file's (0: file.size()).
std::expected<RelHeader, std::string> rel_header(std::span<const uint8_t> file, uint32_t size = 0);
// How many of a module's first bytes rel_header and place_module read: its header and section table.
uint32_t rel_head_size(std::span<const uint8_t> file);

// What placing a module takes: its first bytes (header and section table) and its size.
struct ModuleHead {
    std::vector<uint8_t> head;
    uint32_t size = 0;
};

// One module's place in the layout.
struct ModulePlace {
    uint32_t id = 0;
    uint32_t address = 0;  // the file's image
    uint32_t size = 0;     // the file's size
    uint32_t bss = 0;      // its BSS
    uint32_t bss_size = 0;
    // Each section's address (0 for an empty one; the BSS section's is `bss`) and whether it's code.
    std::vector<uint32_t> sections;
    std::vector<uint8_t> executable;
};

// Every module in ID order, each placed after the one before.
class Layout {
public:
    // From the modules' heads. Two with one ID must have the same size and section table
    // (the recompiler checks the whole files are the same).
    static std::expected<Layout, std::string> make(std::span<const ModuleHead> modules);
    const ModulePlace* find(uint32_t id) const;
    std::span<const ModulePlace> modules() const { return modules_; }
    uint32_t end() const { return end_; }

private:
    std::vector<ModulePlace> modules_;
    uint32_t end_ = kModuleSpace;
};

// The place of one module at `address` (as Layout::make places it), from its head.
ModulePlace place_module(const RelHeader& h, std::span<const uint8_t> head, uint32_t size, uint32_t address);

// A linked module: the file's bytes as OSLink leaves them at `place.address`,
// its section table made absolute, its relocations applied (against module 0,
// main.dol, by absolute address; against itself and every other module of the
// layout at their places), and its entry points.
// A branch out of the module space into main.dol is farther than a branch's 32 MB reach:
// its displacement is left 0 in the image and its target kept here, for the lifter (the
// image's code is never run: the lifted code is).
struct LinkedModule {
    std::vector<uint8_t> image;  // place.size bytes
    std::array<uint32_t, 3> entries{};  // prolog, epilog, unresolved (0 if none)
    std::vector<std::pair<uint32_t, uint32_t>> far_branches;  // (address, target)
};
std::expected<LinkedModule, std::string> link_module(std::span<const uint8_t> file, const ModulePlace& place,
                                                     const Layout& layout);

}  // namespace qilin

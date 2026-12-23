// Wii Party's relocatable modules (files/rel/*.rel.lz: the boot and loading
// scenes, the menus, every minigame), as the lifted code needs them.
//
// Each module was lifted at a place of its own in the module space
// (recomp/src/rel.hpp: from 0x82000000, in the order of the module IDs). The
// game reads a module from the disc into its heap, decompresses it and calls
// OSLink (8013CE00) on it: here, natively, the module the game loaded is
// checked against the one the program was built with (its SHA-256), copied to
// its place and linked there with the recompiler's own linker, its BSS zeroed,
// and the header the game holds filled in as the SDK's Link (8013CB10) does,
// with the addresses of the module's place. Its prolog, the virtual functions
// in its data and every pointer into it then reach the lifted code; the copy
// the game loaded stays in its heap, unused, until the game frees it.
#include "modules.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "qilin/disc_assets.hpp"
#include "qilin/path.hpp"
#include "qilin/rt/file.hpp"
#include "qilin/rt/system.hpp"
#include "dol.hpp"
#include "rel.hpp"
#include "sdk.hpp"
#include "sha256.hpp"

namespace qilin::gen {
// (generated: the modules built into this program, null-terminated)
extern const ::qilin::rt::ModuleEntry* const kModules[];
}  // namespace qilin::gen

namespace party {
namespace rt = qilin::rt;
using rt::Cpu;

namespace {

// Low-memory globals of the SDK's OSLink.c: the linked modules' list and the module-name table.
constexpr uint32_t kModuleListHead = 0x800030C8u, kModuleListTail = 0x800030CCu, kStringTable = 0x800030D0u;

struct Modules {
    qilin::Layout layout;
    std::vector<std::string> names;  // by the layout's order: the file each module came from
    std::map<uint32_t, uint32_t> linked_headers;  // guest header address to active module ID
};
std::optional<Modules> g_modules;

const rt::ModuleEntry* built(uint32_t id) {
    for (const rt::ModuleEntry* const* m = qilin::gen::kModules; *m; ++m)
        if ((*m)->id == id) return *m;
    return nullptr;
}

// A file's first `most` bytes (all of it if it's shorter); `whole` says whether that was all of it.
std::vector<uint8_t> read_start(const std::filesystem::path& path, size_t most, bool& whole) {
    std::vector<uint8_t> out;
    std::FILE* f = rt::open_file(path, "rb");
    if (!f) rt::fatal(nullptr, "cannot read %s: extract the whole disc again (files/rel next to sys)", qilin::utf8_path(path).c_str());
    uint8_t buffer[65536];
    for (size_t n; out.size() < most && (n = std::fread(buffer, 1, std::min(sizeof buffer, most - out.size()), f)) > 0;)
        out.insert(out.end(), buffer, buffer + n);
    whole = out.size() < most || std::fgetc(f) == EOF;
    const bool failed = std::ferror(f) != 0;  // (after the probe for more, which can fail too)
    std::fclose(f);
    if (failed) rt::fatal(nullptr, "cannot finish reading %s (the drive it is on stopped answering?)", qilin::utf8_path(path).c_str());
    return out;
}

// A compressed module's header and section table (its head), from as little of the file as holds
// them: its first 4 KiB, or the whole file where they reach past those (none of Wii Party's do).
// Reading every file whole took 29.6 MB from the disc at each start for 115 heads of a few hundred
// bytes.
std::vector<uint8_t> module_head(const std::filesystem::path& path, uint32_t& size) {
    constexpr size_t kStart = 4096;
    bool whole = false;
    std::vector<uint8_t> raw = read_start(path, kStart, whole);
    for (;;) {
        size = qilin::lz11_size(raw);
        auto first = qilin::lz11_decompress(raw, 0x4C);
        auto head = first ? qilin::lz11_decompress(raw, qilin::rel_head_size(*first)) : first;
        if (head) return std::move(*head);
        if (whole) rt::fatal(nullptr, "%s: %s", qilin::utf8_path(path).c_str(), head.error().c_str());
        raw = read_start(path, SIZE_MAX, whole);
    }
}

// OSLink(module, bss) -> BOOL
void OSLink(Cpu& c) {
    const uint32_t m = c.r[3], game_bss = c.r[4];
    if (!g_modules || g_modules->linked_headers.contains(m)) {
        c.r[3] = 0;
        return;
    }
    const uint32_t id = rt::peek32(m);
    if (std::ranges::any_of(g_modules->linked_headers, [id](const auto& entry) { return entry.second == id; })) {
        c.r[3] = 0;
        return;
    }
    const qilin::ModulePlace* place = g_modules->layout.find(id);
    if (!place) rt::fatal(&c, "OSLink: module %u at %08X isn't one of the disc's", id, m);
    const auto index = static_cast<size_t>(place - g_modules->layout.modules().data());
    const char* name = g_modules->names[index].c_str();
    const rt::ModuleEntry* code = built(id);
    if (!code)
        rt::fatal(&c, "the game links module %s (%u), which this program wasn't built with: build it with every module "
                  "(CMake's QILIN_PARTY_MODULES)", name, id);
    // The module the game loaded lies in its memory (MEM1 or MEM2) as far as the disc's file reaches: a
    // header elsewhere, or one the game hadn't read whole, was hashed from past the memory's end.
    // Only the cached addresses are mapped here: an uncached (0xC...), physical or locked-cache (0xE...)
    // pointer passed the check by its low bits alone and was then read from unmapped host memory.
    const uint64_t module_end = uint64_t{m} + place->size;
    if (!((m >= 0x80000000u && module_end <= 0x81800000u) || (m >= 0x90000000u && module_end <= 0x94000000u)))
        rt::fatal(&c, "OSLink: module %s at %08X (%u bytes) doesn't lie in memory", name, m, place->size);
    const std::span<const uint8_t> file(rt::guest_ptr(m), place->size);
    if (qilin::sha256_hex(file) != code->sha256)
        rt::fatal(&c, "module %s as the game loaded it at %08X isn't the one this program was built from: the disc's "
                  "files/rel/%s.rel.lz differs from the one the build lifted (modified or damaged, or the game was built from another "
                  "copy): extract the disc again, or build the game again from this one", name, m, name);
    auto linked = qilin::link_module(file, *place, g_modules->layout);
    if (!linked) rt::fatal(&c, "module %s: %s", name, linked.error().c_str());
    g_modules->linked_headers.emplace(m, id);
    std::memcpy(rt::guest_ptr(place->address), linked->image.data(), linked->image.size());
    std::memset(rt::guest_ptr(place->bss), 0, place->bss_size);

    // The header the game holds, as Link leaves it (8013CB10), with the place's addresses.
    const uint32_t tail = rt::peek32(kModuleListTail);
    if (!tail) rt::poke32(kModuleListHead, m);
    else rt::poke32(tail + 4, m);
    rt::poke32(m + 0x08, tail);  // prev
    rt::poke32(m + 0x04, 0);     // next
    rt::poke32(kModuleListTail, m);
    const uint32_t version = rt::peek32(m + 0x1C);
    rt::poke32(m + 0x10, rt::peek32(m + 0x10) + m);  // the section table
    rt::poke32(m + 0x24, rt::peek32(m + 0x24) + m);  // the relocations
    rt::poke32(m + 0x28, rt::peek32(m + 0x28) + m);  // the imports
    if (version >= 3) rt::poke32(m + 0x48, rt::peek32(m + 0x48) + m);  // fixSize, as an address
    rt::poke8(m + 0x33, 0);
    const uint32_t sections = rt::peek32(m + 0x10), count = rt::peek32(m + 0x0C);
    for (uint32_t i = 1; i < count; ++i) {
        const uint32_t e = sections + 8 * i, offset = rt::peek32(e);
        if (offset) {
            rt::poke32(e, place->address + offset);  // (the executable bit stays)
        } else if (rt::peek32(e + 4)) {
            rt::poke8(m + 0x33, static_cast<uint8_t>(i));
            rt::poke32(e, place->bss);
        }
    }
    for (uint32_t imp = rt::peek32(m + 0x28), end = imp + rt::peek32(m + 0x2C); imp < end; imp += 8)
        rt::poke32(imp + 4, rt::peek32(imp + 4) + m);
    for (int i = 0; i < 3; ++i) rt::poke32(m + 0x34 + 4 * i, linked->entries[i]);
    if (const uint32_t strings = rt::peek32(kStringTable)) rt::poke32(m + 0x14, rt::peek32(m + 0x14) + strings);
    rt::log("modules: %s (%u) linked at %08X, BSS at %08X (the game loaded it at %08X, BSS %08X)", name, id, place->address,
            place->bss, m, game_bss);
    c.r[3] = 1;
}

// OSUnlink(module) -> BOOL: off the list. Nothing else points into it: every module
// was linked against every other at its place.
void OSUnlink(Cpu& c) {
    const uint32_t m = c.r[3];
    if (!g_modules || !g_modules->linked_headers.erase(m)) {
        c.r[3] = 0;
        return;
    }
    const uint32_t next = rt::peek32(m + 4), prev = rt::peek32(m + 8);
    if (next) rt::poke32(next + 8, prev);
    else rt::poke32(kModuleListTail, prev);
    if (prev) rt::poke32(prev + 4, next);
    else rt::poke32(kModuleListHead, next);
    rt::poke32(m + 4, 0);
    rt::poke32(m + 8, 0);
    rt::log("modules: %08X unlinked (module %u)", m, rt::peek32(m));
    c.r[3] = 1;
}

// By name: the SDK table's (sdk.hpp), found in any build at lift time by their shape.
const Hle kReplacements[] = {
    {"OSLink", OSLink},  // li r5,0; b Link (8013CB10 in SUPE01)
    {"OSUnlink", OSUnlink},
};

}  // namespace

std::span<const rt::FunctionEntry> modules_function_table(std::span<const rt::FunctionEntry> main_functions) {
    static std::vector<rt::FunctionEntry> table;
    table.assign(main_functions.begin(), main_functions.end());
    std::vector<const rt::ModuleEntry*> modules;
    for (const rt::ModuleEntry* const* m = qilin::gen::kModules; *m; ++m) modules.push_back(*m);
    std::ranges::sort(modules, {}, [](const rt::ModuleEntry* m) { return m->function_count ? m->functions[0].address : 0; });
    for (const rt::ModuleEntry* m : modules) table.insert(table.end(), m->functions, m->functions + m->function_count);
    return table;
}

void modules_init(const std::filesystem::path& disc) {
    const std::filesystem::path folder = qilin::disc_assets(disc) / "rel";
    std::vector<qilin::ModuleHead> heads;
    std::vector<std::string> names;
    std::map<std::string, std::filesystem::path> files;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(folder, ec)) {
        std::string name = qilin::utf8_path(e.path().filename());
        if (!name.ends_with(".rel.lz") || !e.is_regular_file()) continue;
        name.resize(name.size() - 7);
        if (!name.empty()) files.emplace(std::move(name), e.path());
    }
    if (ec || files.empty()) rt::fatal(nullptr, "the disc has no modules in %s", qilin::utf8_path(folder).c_str());
    for (const auto& [name, path] : files) {
        qilin::ModuleHead h;
        h.head = module_head(path, h.size);
        heads.push_back(std::move(h));
        names.push_back(name);
    }
    auto layout = qilin::Layout::make(heads);
    if (!layout) rt::fatal(nullptr, "the disc's modules: %s", layout.error().c_str());
    Modules m{std::move(*layout), {}, {}};
    // Each place's name: the first file with its module ID, in the folder's order (as the lifter's).
    for (const qilin::ModulePlace& p : m.layout.modules()) {
        std::string name = "?";
        for (size_t i = 0; i < heads.size(); ++i)
            if (qilin::read_be32(heads[i].head.data()) == p.id) {
                name = names[i];
                break;
            }
        m.names.push_back(std::move(name));
    }
    if (!rt::commit(qilin::kModuleSpace, m.layout.end() - qilin::kModuleSpace))
        rt::fatal(nullptr, "cannot back the module space (%u bytes)", m.layout.end() - qilin::kModuleSpace);
    unsigned count = 0;
    for (const rt::ModuleEntry* const* e = qilin::gen::kModules; *e; ++e) ++count;
    rt::log("modules: %zu on the disc, %u built in, %08X-%08X", m.layout.modules().size(), count, qilin::kModuleSpace,
            m.layout.end());
    g_modules = std::move(m);
    g_module_space_end = g_modules->layout.end();
}

std::span<const rt::Provided> module_replacements() {
    static const auto list = resolve(kReplacements);
    return list;
}

uint32_t module_space_end() { return g_modules ? g_modules->layout.end() : qilin::kModuleSpace; }

}  // namespace party

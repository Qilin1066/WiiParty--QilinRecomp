// The modules' code path the runtime's OSLink shares with the lifter (recomp/src/rel.*): LZ77 type
// 0x11 decompression, a REL's header and section table, the layout of the module space and the
// linker's relocations, on synthetic modules (no game files). A mistake here links every
// minigame wrong, or places a module where the lifted code doesn't expect it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "rel.hpp"

namespace {

int g_failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

using Bytes = std::vector<uint8_t>;
void put32(Bytes& b, size_t at, uint32_t v) {
    if (b.size() < at + 4) b.resize(at + 4);
    b[at] = uint8_t(v >> 24), b[at + 1] = uint8_t(v >> 16), b[at + 2] = uint8_t(v >> 8), b[at + 3] = uint8_t(v);
}
uint32_t get32(const Bytes& b, size_t at) { return uint32_t{b[at]} << 24 | uint32_t{b[at + 1]} << 16 | uint32_t{b[at + 2]} << 8 | b[at + 3]; }
uint16_t get16(const Bytes& b, size_t at) { return uint16_t(b[at] << 8 | b[at + 1]); }
std::string text(const Bytes& b) { return std::string(b.begin(), b.end()); }
bool error_says(const std::string& error, const char* part) { return error.find(part) != std::string::npos; }

// ---- LZ77 type 0x11 ----

void lz11() {
    // Literals only: a flag byte of 0 for each eight.
    const Bytes hello = {0x11, 5, 0, 0, 0x00, 'h', 'e', 'l', 'l', 'o'};
    check(qilin::lz11_size(hello) == 5, "lz11: the size from the header");
    auto out = qilin::lz11_decompress(hello);
    check(out && text(*out) == "hello", "lz11: literals");
    out = qilin::lz11_decompress(hello, 2);
    check(out && text(*out) == "he", "lz11: a limit stops it early");

    // A short reference (count 3-16 in two bytes): "abc" then 6 bytes from 3 back.
    const Bytes abc = {0x11, 9, 0, 0, 0x10, 'a', 'b', 'c', 0x50, 0x02};
    out = qilin::lz11_decompress(abc);
    check(out && text(*out) == "abcabcabc", "lz11: a two-byte reference");

    // A medium reference (count 0x11-0x110 in three bytes): 'a' then 0x20 more from 1 back.
    const Bytes medium = {0x11, 0x21, 0, 0, 0x40, 'a', 0x00, 0xF0, 0x00};
    out = qilin::lz11_decompress(medium);
    check(out && *out == Bytes(0x21, 'a'), "lz11: a three-byte reference");

    // A long reference (count 0x111 and up in four bytes): 'z' then 0x116 more.
    const Bytes long_ref = {0x11, 0x17, 0x01, 0, 0x40, 'z', 0x10, 0x00, 0x50, 0x00};
    out = qilin::lz11_decompress(long_ref);
    check(out && *out == Bytes(0x117, 'z'), "lz11: a four-byte reference");

    // A size of 0 in the header's three bytes: the size is the four after it.
    const Bytes wide = {0x11, 0, 0, 0, 3, 0, 0, 0, 0x00, 'x', 'y', 'z'};
    check(qilin::lz11_size(wide) == 3, "lz11: the extended size");
    out = qilin::lz11_decompress(wide);
    check(out && text(*out) == "xyz", "lz11: data after the extended size");

    // Refusals.
    check(qilin::lz11_size(Bytes{0x10, 5, 0, 0}) == 0 && !qilin::lz11_decompress(Bytes{0x10, 5, 0, 0, 0}), "lz11: another type");
    check(qilin::lz11_size(Bytes{0x11, 5}) == 0, "lz11: a header cut short");
    out = qilin::lz11_decompress(Bytes{0x11, 5, 0, 0, 0x00, 'h', 'e'});
    check(!out && error_says(out.error(), "ends early"), "lz11: data cut short");
    out = qilin::lz11_decompress(Bytes{0x11, 4, 0, 0, 0x40, 'a', 0x20, 0x05});
    check(!out && error_says(out.error(), "before its start"), "lz11: a reference before the start");
}

// ---- RELs ----

constexpr uint32_t kText = 0x64, kTextSize = 0x20, kImports = 0x84, kRelocations = 0x94;
constexpr uint32_t kFar = 0x90000000u;  // (MEM2: farther than a branch reaches from the module space)

// A version 3 REL: sections 0 (none), 1 (code, at kText) and 2 (BSS, 0x10 bytes); its prolog at the
// start of its code. With `relocate`, relocations against itself and main.dol (and an import of
// module `missing`, which isn't in the layout, where that isn't 0).
Bytes make_rel(uint32_t id, bool relocate, uint32_t missing = 0) {
    Bytes b(kRelocations, 0);
    put32(b, 0x00, id);
    put32(b, 0x0C, 3);           // sections
    put32(b, 0x10, 0x4C);        // the section table
    put32(b, 0x1C, 3);           // version
    put32(b, 0x20, 0x10);        // BSS size
    b[0x30] = 1;                 // prolog section
    put32(b, 0x34, 0);           // prolog offset
    put32(b, 0x40, 4);           // align
    put32(b, 0x44, 8);           // BSS align
    put32(b, 0x4C + 8, kText | 1), put32(b, 0x4C + 12, kTextSize);  // section 1: code
    put32(b, 0x4C + 16, 0), put32(b, 0x4C + 20, 0x10);            // section 2: BSS
    put32(b, kText + 0x4, 0x3C600000u);  // lis r3, 0
    put32(b, kText + 0x8, 0x38630000u);  // addi r3, r3, 0
    put32(b, kText + 0xC, 0x48000001u);  // bl 0
    put32(b, kText + 0x10, 0x48000001u);  // bl 0
    if (!relocate) {
        put32(b, 0x24, kRelocations), put32(b, 0x28, kImports), put32(b, 0x2C, 0);
        return b;
    }
    const auto record = [&](uint16_t step, uint8_t type, uint8_t section, uint32_t addend) {
        const size_t at = b.size();
        b.resize(at + 8);
        b[at] = uint8_t(step >> 8), b[at + 1] = uint8_t(step), b[at + 2] = type, b[at + 3] = section;
        put32(b, at + 4, addend);
    };
    // Against itself: the word at 0 is the address of its code's +0x10, the bl at +0xC calls it.
    const uint32_t own = uint32_t(b.size());
    record(0, 202, 1, 0);           // R_DOLPHIN_SECTION 1
    record(0, 1, 1, 0x10);          // R_PPC_ADDR32 at 0
    record(0xC, 10, 1, 0x10);       // R_PPC_REL24 at 0xC
    record(0, 203, 0, 0);           // R_DOLPHIN_END
    // Against main.dol (module 0, absolute): lis/addi of 0x80128000 (the high half rounded up, as
    // the low half is negative), and a bl too far to reach.
    const uint32_t dol = uint32_t(b.size());
    record(0, 202, 1, 0);
    record(0x6, 6, 0, 0x80128000u);  // R_PPC_ADDR16_HA at 6
    record(0x4, 4, 0, 0x80128000u);  // R_PPC_ADDR16_LO at 0xA
    record(0x6, 10, 0, kFar);        // R_PPC_REL24 at 0x10
    record(0, 203, 0, 0);
    put32(b, 0x24, own);
    if (!missing) {
        put32(b, kImports, id), put32(b, kImports + 4, own);
        put32(b, kImports + 8, 0), put32(b, kImports + 12, dol);
        put32(b, 0x28, kImports), put32(b, 0x2C, 16);
        return b;
    }
    // A third import, of a module that isn't there: the table after the relocations.
    const uint32_t table = uint32_t(b.size());
    put32(b, table, id), put32(b, table + 4, own);
    put32(b, table + 8, 0), put32(b, table + 12, dol);
    put32(b, table + 16, missing), put32(b, table + 20, dol);
    put32(b, 0x28, table), put32(b, 0x2C, 24);
    return b;
}

qilin::ModuleHead head_of(const Bytes& file) {
    qilin::ModuleHead h;
    h.head.assign(file.begin(), file.begin() + std::ptrdiff_t(std::min<size_t>(qilin::rel_head_size(file), file.size())));
    h.size = uint32_t(file.size());
    return h;
}

void headers() {
    const Bytes rel = make_rel(1, true);
    check(qilin::rel_head_size(rel) == 0x4C + 3 * 8, "rel_head_size: the header and the section table");
    check(qilin::rel_head_size(Bytes(0x10, 0)) == 0x4C, "rel_head_size: too short to say: the header");
    Bytes huge = rel;
    put32(huge, 0x0C, 0x100000);
    check(qilin::rel_head_size(huge) == 0x10000, "rel_head_size: at most 64 KiB");

    auto h = qilin::rel_header(rel);
    check(h && h->id == 1 && h->version == 3 && h->section_count == 3 && h->align == 4 && h->bss_align == 8 && h->bss_size == 0x10,
          "rel_header: a version 3 header");
    Bytes bad = rel;
    put32(bad, 0x1C, 4);
    check(!qilin::rel_header(bad), "rel_header: version 4");
    bad = rel;
    put32(bad, 0x00, 0);
    check(!qilin::rel_header(bad), "rel_header: module ID 0 is main.dol's");
    bad = rel;
    put32(bad, 0x10, uint32_t(rel.size()));
    check(!qilin::rel_header(bad), "rel_header: a section table past the end");
    bad = rel;
    put32(bad, 0x40, 3);
    check(!qilin::rel_header(bad), "rel_header: an alignment that isn't a power of two");
    bad = rel;
    put32(bad, 0x2C, 8 * 1000);
    check(!qilin::rel_header(bad), "rel_header: an import table past the end");
    check(!qilin::rel_header(Bytes(0x20, 0)), "rel_header: shorter than a header");
}

void layout_and_link() {
    const Bytes one = make_rel(1, true), two = make_rel(2, false);
    // Given in any order, placed in ID order, each on a page of its own, its BSS after it.
    const std::vector<qilin::ModuleHead> heads = {head_of(two), head_of(one), head_of(one)};  // (one twice: the same file)
    auto layout = qilin::Layout::make(heads);
    check(layout.has_value(), "layout: made");
    if (!layout) return;
    check(layout->modules().size() == 2, "layout: a module given twice is placed once");
    const qilin::ModulePlace* p1 = layout->find(1);
    const qilin::ModulePlace* p2 = layout->find(2);
    check(p1 && p2 && !layout->find(3), "layout: found by ID");
    if (!p1 || !p2) return;
    check(p1->address == qilin::kModuleSpace && p1->size == one.size(), "layout: the first module at the module space's start");
    check(p1->bss == qilin::kModuleSpace + 0x1000 && p1->bss_size == 0x10, "layout: its BSS on the next page");
    check(p2->address == qilin::kModuleSpace + 0x2000 && p2->address % 0x1000 == 0, "layout: the next module after the BSS");
    check(layout->end() == qilin::kModuleSpace + 0x4000, "layout: its end");
    check(p1->sections.size() == 3 && p1->sections[0] == 0 && p1->sections[1] == p1->address + kText && p1->sections[2] == p1->bss,
          "layout: the sections' addresses");
    check(p1->executable.size() == 3 && p1->executable[1] == 1 && p1->executable[2] == 0, "layout: which sections are code");

    // Two different files with one ID.
    Bytes other = one;
    other.push_back(0);
    const std::vector<qilin::ModuleHead> clash = {head_of(one), head_of(other)};
    auto refused = qilin::Layout::make(clash);
    check(!refused && error_says(refused.error(), "module ID 1"), "layout: two different modules with one ID");

    // The links: against itself and main.dol.
    auto linked = qilin::link_module(one, *p1, *layout);
    check(linked.has_value(), "link: linked");
    if (!linked) {
        std::fprintf(stderr, "  %s\n", linked.error().c_str());
        return;
    }
    const Bytes& image = linked->image;
    const uint32_t code = p1->sections[1];
    check(image.size() == one.size(), "link: the image is the file's size");
    check(get32(image, kText) == code + 0x10, "link: R_PPC_ADDR32 against its own section");
    check(get32(image, kText + 0xC) == 0x48000005u, "link: R_PPC_REL24 within the module (+4, the link bit kept)");
    check(get16(image, kText + 0x6) == 0x8013 && get16(image, kText + 0xA) == 0x8000, "link: R_PPC_ADDR16_HA and _LO against main.dol");
    check(get32(image, kText + 0x10) == 0x48000001u, "link: a branch out of reach is left 0");
    check(linked->far_branches.size() == 1 && linked->far_branches[0].first == code + 0x10 && linked->far_branches[0].second == kFar,
          "link: and kept for the lifter");
    check(linked->entries[0] == code && linked->entries[1] == 0 && linked->entries[2] == 0, "link: the prolog's address");
    check(get32(one, kText) == 0, "link: the file itself isn't changed");

    // Refusals: another module's place, and an import of a module that isn't on the disc.
    check(!qilin::link_module(one, *p2, *layout), "link: at another module's place");
    const Bytes missing = make_rel(1, true, 77);
    qilin::ModulePlace place = *p1;
    place.size = uint32_t(missing.size());
    auto unknown = qilin::link_module(missing, place, *layout);
    check(!unknown && error_says(unknown.error(), "module 77"), "link: an import of a module that isn't on the disc");
    Bytes endless = one;
    endless.resize(endless.size() - 8);  // (main.dol's list loses its end)
    place.size = uint32_t(endless.size());
    auto cut = qilin::link_module(endless, place, *layout);
    check(!cut && error_says(cut.error(), "no end"), "link: relocations without an end");
    // Forty imports of one stream (a damaged table; two hundred thousand took hours).
    Bytes shared = one;
    const uint32_t table = uint32_t(shared.size()), own = get32(one, kImports + 4);
    for (uint32_t i = 0; i < 40; ++i) put32(shared, table + 8 * i, 1), put32(shared, table + 8 * i + 4, own);
    put32(shared, 0x28, table), put32(shared, 0x2C, 8 * 40);
    place.size = uint32_t(shared.size());
    auto overlapping = qilin::link_module(shared, place, *layout);
    check(!overlapping && error_says(overlapping.error(), "overlap"), "link: imports that share a stream");
}

}  // namespace

int main() {
    lz11();
    headers();
    layout_and_link();
    if (g_failures) {
        std::fprintf(stderr, "%d failed\n", g_failures);
        return 1;
    }
    std::printf("rel: all passed\n");
    return 0;
}

#include "rel.hpp"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>

#include "dol.hpp"

namespace qilin {

namespace {

// A refusal's text, printf's way (runtime code: no std::format), every number unsigned long long.
template <typename... Numbers>
std::string say(const char* format, Numbers... numbers) {
    char text[256];
    std::snprintf(text, sizeof text, format, static_cast<unsigned long long>(numbers)...);
    return text;
}

bool fits(uint64_t offset, uint64_t bytes, uint64_t size) { return offset <= size && bytes <= size - offset; }

void put_be32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v >> 24), p[1] = static_cast<uint8_t>(v >> 16), p[2] = static_cast<uint8_t>(v >> 8),
    p[3] = static_cast<uint8_t>(v);
}
void put_be16(uint8_t* p, uint32_t v) { p[0] = static_cast<uint8_t>(v >> 8), p[1] = static_cast<uint8_t>(v); }

uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }

// The relocation types OSLink applies (PowerPC EABI, and Nintendo's three of its own).
enum : uint8_t {
    R_PPC_NONE = 0, R_PPC_ADDR32 = 1, R_PPC_ADDR24 = 2, R_PPC_ADDR16 = 3, R_PPC_ADDR16_LO = 4, R_PPC_ADDR16_HI = 5,
    R_PPC_ADDR16_HA = 6, R_PPC_ADDR14 = 7, R_PPC_ADDR14_BRTAKEN = 8, R_PPC_ADDR14_BRNTAKEN = 9, R_PPC_REL24 = 10,
    R_PPC_REL14 = 11, R_PPC_REL14_BRTAKEN = 12, R_PPC_REL14_BRNTAKEN = 13,
    R_DOLPHIN_NOP = 201, R_DOLPHIN_SECTION = 202, R_DOLPHIN_END = 203, R_DOLPHIN_MRKREF = 204,
};

// Each module's file image and BSS start on a page of their own (the module space is
// committed whole; this keeps each module's span easy to read in a crash report).
constexpr uint32_t kPlaceAlign = 0x1000;

}  // namespace

uint32_t lz11_size(std::span<const uint8_t> in) {
    if (in.size() < 4 || in[0] != 0x11) return 0;
    uint32_t size = in[1] | uint32_t{in[2]} << 8 | uint32_t{in[3]} << 16;
    if (size == 0 && in.size() >= 8) size = in[4] | uint32_t{in[5]} << 8 | uint32_t{in[6]} << 16 | uint32_t{in[7]} << 24;
    return size;
}

std::expected<std::vector<uint8_t>, std::string> lz11_decompress(std::span<const uint8_t> in, uint32_t limit) {
    const uint32_t size = std::min(lz11_size(in), limit);
    if (!lz11_size(in)) return std::unexpected(std::string("not LZ77 type 0x11 data"));
    if (size > (256u << 20)) return std::unexpected(say("LZ77 data says it holds %llu bytes", size));
    size_t p = (in[1] | in[2] | in[3]) ? 4 : 8;
    std::vector<uint8_t> out;
    out.reserve(size);
    while (out.size() < size) {
        if (p >= in.size()) return std::unexpected(std::string("LZ77 data ends early"));
        const uint8_t flags = in[p++];
        for (int bit = 7; bit >= 0 && out.size() < size; --bit) {
            if (!(flags >> bit & 1)) {
                if (p >= in.size()) return std::unexpected(std::string("LZ77 data ends early"));
                out.push_back(in[p++]);
                continue;
            }
            if (p + 2 > in.size()) return std::unexpected(std::string("LZ77 data ends early"));
            const uint8_t b0 = in[p];
            uint32_t count = 0, distance = 0;
            switch (b0 >> 4) {
            case 0:
                if (p + 3 > in.size()) return std::unexpected(std::string("LZ77 data ends early"));
                count = ((b0 & 0xFu) << 4 | in[p + 1] >> 4) + 0x11;
                distance = ((in[p + 1] & 0xFu) << 8 | in[p + 2]) + 1;
                p += 3;
                break;
            case 1:
                if (p + 4 > in.size()) return std::unexpected(std::string("LZ77 data ends early"));
                count = ((b0 & 0xFu) << 12 | uint32_t{in[p + 1]} << 4 | in[p + 2] >> 4) + 0x111;
                distance = ((in[p + 2] & 0xFu) << 8 | in[p + 3]) + 1;
                p += 4;
                break;
            default:
                count = (b0 >> 4) + 1u;
                distance = ((b0 & 0xFu) << 8 | in[p + 1]) + 1;
                p += 2;
                break;
            }
            if (distance > out.size()) return std::unexpected(std::string("LZ77 data refers before its start"));
            for (uint32_t i = 0; i < count && out.size() < size; ++i) out.push_back(out[out.size() - distance]);
        }
    }
    return out;
}

uint32_t rel_head_size(std::span<const uint8_t> f) {
    if (f.size() < 0x14) return 0x4C;
    const uint64_t end = uint64_t{read_be32(f.data() + 0x10)} + 8ull * read_be32(f.data() + 0x0C);
    return static_cast<uint32_t>(std::min<uint64_t>(std::max<uint64_t>(end, 0x4C), 0x10000));
}

std::expected<RelHeader, std::string> rel_header(std::span<const uint8_t> f, uint32_t whole) {
    const uint64_t file_size = whole ? whole : f.size();
    if (f.size() < 0x40) return std::unexpected(std::string("not a REL: shorter than its header"));
    const auto w = [&](size_t o) { return read_be32(f.data() + o); };
    RelHeader h;
    h.id = w(0x00);
    h.section_count = w(0x0C);
    h.section_table = w(0x10);
    h.name_offset = w(0x14);
    h.name_size = w(0x18);
    h.version = w(0x1C);
    h.bss_size = w(0x20);
    h.rel_offset = w(0x24);
    h.imp_offset = w(0x28);
    h.imp_size = w(0x2C);
    h.prolog_section = f[0x30], h.epilog_section = f[0x31], h.unresolved_section = f[0x32], h.bss_section = f[0x33];
    h.prolog = w(0x34), h.epilog = w(0x38), h.unresolved = w(0x3C);
    if (h.version < 1 || h.version > 3) return std::unexpected(say("REL version %llu isn't 1 to 3", h.version));
    if (h.version >= 2) {
        if (f.size() < 0x48) return std::unexpected(std::string("not a REL: shorter than its header"));
        h.align = w(0x40), h.bss_align = w(0x44);
    }
    if (h.version >= 3) {
        if (f.size() < 0x4C) return std::unexpected(std::string("not a REL: shorter than its header"));
        h.fix_size = w(0x48);
    }
    if (!h.id) return std::unexpected(std::string("REL with module ID 0 (main.dol's)"));
    if (!h.section_count || h.section_count > 256 || h.section_table % 4 || !fits(h.section_table, h.section_count * 8ull, f.size()))
        return std::unexpected(say("REL %llu's section table is outside the file", h.id));
    if (h.imp_size % 8 || !fits(h.imp_offset, h.imp_size, file_size))
        return std::unexpected(say("REL %llu's import table is outside the file", h.id));
    if (!h.align || !std::has_single_bit(h.align) || !h.bss_align || !std::has_single_bit(h.bss_align))
        return std::unexpected(say("REL %llu's alignment isn't a power of two", h.id));
    return h;
}

ModulePlace place_module(const RelHeader& h, std::span<const uint8_t> head, uint32_t size, uint32_t address) {
    ModulePlace p;
    p.id = h.id;
    p.address = address;
    p.size = size;
    p.bss_size = h.bss_size;
    p.bss = static_cast<uint32_t>(align_up(uint64_t{address} + p.size, std::max(h.bss_align, kPlaceAlign)));
    p.sections.resize(h.section_count);
    p.executable.resize(h.section_count);
    for (uint32_t i = 0; i < h.section_count; ++i) {
        const uint32_t d = read_be32(head.data() + h.section_table + 8 * i), n = read_be32(head.data() + h.section_table + 8 * i + 4);
        p.executable[i] = d & 1;
        if (!n) continue;
        p.sections[i] = (d & ~3u) ? address + (d & ~3u) : p.bss;
    }
    return p;
}

std::expected<Layout, std::string> Layout::make(std::span<const ModuleHead> modules) {
    struct Entry {
        RelHeader h;
        const ModuleHead* m;
    };
    std::vector<Entry> entries;
    for (const ModuleHead& m : modules) {
        auto h = rel_header(m.head, m.size);
        if (!h) return std::unexpected(h.error());
        const auto same = std::ranges::find_if(entries, [&](const Entry& e) { return e.h.id == h->id; });
        if (same != entries.end()) {
            const size_t n = rel_head_size(m.head);
            if (same->m->size != m.size || n > m.head.size() || n > same->m->head.size() ||
                !std::equal(m.head.begin(), m.head.begin() + static_cast<std::ptrdiff_t>(n), same->m->head.begin()))
                return std::unexpected(say("two different RELs have module ID %llu", h->id));
            continue;
        }
        entries.push_back({*h, &m});
    }
    std::ranges::sort(entries, {}, [](const Entry& e) { return e.h.id; });
    Layout out;
    uint64_t at = kModuleSpace;
    for (const Entry& e : entries) {
        at = align_up(at, std::max(e.h.align, kPlaceAlign));
        const uint64_t bss = align_up(at + e.m->size, std::max(e.h.bss_align, kPlaceAlign));
        const uint64_t end = align_up(bss + e.h.bss_size, kPlaceAlign);
        if (end > uint64_t{kModuleSpace} + kModuleSpaceSize)
            return std::unexpected(say("the modules don't fit the module space (%llu bytes)", kModuleSpaceSize));
        out.modules_.push_back(place_module(e.h, e.m->head, e.m->size, static_cast<uint32_t>(at)));
        at = end;
    }
    out.end_ = static_cast<uint32_t>(at);
    return out;
}

const ModulePlace* Layout::find(uint32_t id) const {
    const auto it = std::ranges::lower_bound(modules_, id, {}, &ModulePlace::id);
    return it != modules_.end() && it->id == id ? &*it : nullptr;
}

std::expected<LinkedModule, std::string> link_module(std::span<const uint8_t> file, const ModulePlace& place,
                                                     const Layout& layout) {
    auto hh = rel_header(file);
    if (!hh) return std::unexpected(hh.error());
    const RelHeader& h = *hh;
    if (h.id != place.id || file.size() != place.size || place.sections.size() != h.section_count)
        return std::unexpected(say("REL %llu isn't the module the layout placed (%llu bytes)", h.id, place.size));
    if (place.address % h.align || place.bss % h.bss_align)
        return std::unexpected(say("REL %llu's place isn't aligned as it asks", h.id));
    LinkedModule out;
    out.image.assign(file.begin(), file.end());
    uint8_t* image = out.image.data();
    // Where each section's bytes are in the image (none for BSS), and its size.
    std::vector<uint32_t> offset(h.section_count), size(h.section_count);
    for (uint32_t i = 0; i < h.section_count; ++i) {
        offset[i] = read_be32(image + h.section_table + 8 * i) & ~3u;
        size[i] = read_be32(image + h.section_table + 8 * i + 4);
        if (offset[i] && !fits(offset[i], size[i], file.size()))
            return std::unexpected(say("REL %llu's section %llu is outside the file", h.id, i));
    }
    const uint8_t entry_section[3] = {h.prolog_section, h.epilog_section, h.unresolved_section};
    const uint32_t entry_offset[3] = {h.prolog, h.epilog, h.unresolved};
    for (int i = 0; i < 3; ++i) {
        if (!entry_section[i]) continue;
        if (entry_section[i] >= h.section_count || !place.sections[entry_section[i]] || entry_offset[i] >= size[entry_section[i]])
            return std::unexpected(say("REL %llu's entry point %llu is outside its section", h.id, i));
        out.entries[i] = place.sections[entry_section[i]] + entry_offset[i];
    }
    // The streams lie apart, so they come to no more than the file: a table with more to walk (damaged,
    // many imports naming one stream) took minutes.
    size_t left = file.size() / 8;
    for (uint32_t imp = h.imp_offset; imp < h.imp_offset + h.imp_size; imp += 8) {
        const uint32_t module = read_be32(image + imp), start = read_be32(image + imp + 4);
        const ModulePlace* target_module = module == 0 ? nullptr : module == h.id ? &place : layout.find(module);
        if (module && !target_module) return std::unexpected(say("REL %llu imports module %llu, which isn't on the disc", h.id, module));
        uint32_t section = 0;  // the section patched; 0: none selected yet
        uint64_t at = 0;
        bool ended = false;
        for (size_t r = start; fits(r, 8, file.size()); r += 8) {
            const uint16_t step = static_cast<uint16_t>(file[r] << 8 | file[r + 1]);
            const uint8_t type = file[r + 2], index = file[r + 3];
            const uint32_t addend = read_be32(file.data() + r + 4);
            if (type == R_DOLPHIN_END) {
                ended = true;
                break;
            }
            if (!left--) return std::unexpected(say("REL %llu: its relocation streams overlap (module %llu's)", h.id, module));
            if (type == R_DOLPHIN_SECTION) {
                if (index >= h.section_count || !offset[index])
                    return std::unexpected(say("REL %llu: a relocation selects section %llu, which has no bytes", h.id, index));
                section = index, at = 0;
                continue;
            }
            at += step;
            if (type == R_PPC_NONE || type == R_DOLPHIN_NOP || type == R_DOLPHIN_MRKREF) continue;
            if (!section) return std::unexpected(say("REL %llu: a relocation before any section (record at %llu)", h.id, r));
            const bool full_word = type == R_PPC_ADDR32 || type == R_PPC_ADDR24 || type == R_PPC_REL24 || type == R_PPC_ADDR14 ||
                type == R_PPC_ADDR14_BRTAKEN || type == R_PPC_ADDR14_BRNTAKEN || type == R_PPC_REL14 ||
                type == R_PPC_REL14_BRTAKEN || type == R_PPC_REL14_BRNTAKEN;
            if (!fits(at, full_word ? 4 : 2, size[section]))
                return std::unexpected(say("REL %llu: a relocation outside section %llu (record at %llu)", h.id, section, r));
            uint32_t target = addend;
            if (target_module) {
                if (index >= target_module->sections.size() || !target_module->sections[index])
                    return std::unexpected(say("REL %llu: a relocation into module %llu's empty section %llu", h.id, module, index));
                target += target_module->sections[index];
            }
            uint8_t* p = image + offset[section] + at;
            const uint32_t where = place.sections[section] + static_cast<uint32_t>(at);
            const uint32_t word = full_word ? read_be32(p) : 0;
            switch (type) {
            case R_PPC_ADDR32: put_be32(p, target); break;
            case R_PPC_ADDR24: put_be32(p, (word & ~0x03FFFFFCu) | (target & 0x03FFFFFCu)); break;
            case R_PPC_ADDR16: case R_PPC_ADDR16_LO: put_be16(p, target); break;
            case R_PPC_ADDR16_HI: put_be16(p, target >> 16); break;
            case R_PPC_ADDR16_HA: put_be16(p, (target >> 16) + ((target & 0x8000u) ? 1 : 0)); break;
            case R_PPC_ADDR14: case R_PPC_ADDR14_BRTAKEN: case R_PPC_ADDR14_BRNTAKEN:
                put_be32(p, (word & ~0xFFFCu) | (target & 0xFFFCu));
                break;
            case R_PPC_REL24: {
                const int64_t d = int64_t{target} - int64_t{where};
                if (d < -0x02000000 || d > 0x01FFFFFC) {
                    out.far_branches.emplace_back(where, target);
                    put_be32(p, word & ~0x03FFFFFCu);
                } else {
                    put_be32(p, (word & ~0x03FFFFFCu) | (static_cast<uint32_t>(d) & 0x03FFFFFCu));
                }
                break;
            }
            case R_PPC_REL14: case R_PPC_REL14_BRTAKEN: case R_PPC_REL14_BRNTAKEN: {
                const int64_t d = int64_t{target} - int64_t{where};
                if (d < -0x8000 || d > 0x7FFC) {
                    out.far_branches.emplace_back(where, target);
                    put_be32(p, word & ~0xFFFCu);
                } else {
                    put_be32(p, (word & ~0xFFFCu) | (static_cast<uint32_t>(d) & 0xFFFCu));
                }
                break;
            }
            default: return std::unexpected(say("REL %llu: relocation type %llu, which OSLink doesn't know", h.id, type));
            }
        }
        if (!ended) return std::unexpected(say("REL %llu: module %llu's relocations have no end", h.id, module));
    }
    return out;
}

}  // namespace qilin

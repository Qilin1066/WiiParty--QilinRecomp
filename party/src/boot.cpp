// Booting the game: main.dol into MEM1, the boot information the disc loader
// leaves in low memory, then what __start does, natively (the plan replaces
// the start-up code: docs/code-analysis.md). Which game, and where its
// start-up code is, come from its description (game.hpp).
#include "qilin/rt/report.hpp"
#include "boot.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "dol.hpp"
#include "game.hpp"
#include "os.hpp"
#include "sc.hpp"
#include "threads.hpp"
#include "qilin/path.hpp"
#include "qilin/rt/file.hpp"
#include "qilin/rt/system.hpp"

namespace party {
namespace rt = qilin::rt;

namespace {

std::vector<uint8_t> read_file(const std::filesystem::path& p) {
    std::vector<uint8_t> out;
    if (FILE* f = rt::open_file(p, "rb")) {
        uint8_t buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out.insert(out.end(), buf, buf + n);
        const bool failed = std::ferror(f) != 0;
        std::fclose(f);
        if (failed) rt::fatal(nullptr, "cannot finish reading %s (the drive it is on stopped answering?)", qilin::utf8_path(p).c_str());
    } else {
        rt::fatal(nullptr, "cannot read %s: extract the whole disc again (sys and files)", qilin::utf8_path(p).c_str());
    }
    return out;
}

// The region a disc ID's fourth letter names, for a message about another release.
const char* region_of(char letter) {
    switch (letter) {
        case 'E': return "USA";
        case 'P': return "Europe";
        case 'J': return "Japan";
        case 'K': return "Korea";
        case 'W': return "Taiwan";
        default: return "another region";
    }
}

// What the console leaves in low memory before a disc game's first instruction, by WiiBrew ("Memory
// map", "IOS53"), YAGCD's chapter 4.2.1 and the game's OSInit, which reads the memory's sizes and arenas
// here. Only the words with a public source for their value: the rest of the area stays zero.
void write_boot_info(std::span<const uint8_t> disc_header) {
    struct Word {
        uint32_t at, value;
    };
    static constexpr Word kWords[] = {
        {0x80000020, 0x0D15EA5E}, {0x80000024, 1},           // started from a disc; the area's version
        {0x80000028, 0x01800000}, {0x800000F0, 0x01800000},  // MEM1: 24 MB, real and simulated
        {0x8000002C, 0x00000023},                            // the board
        {0x80000030, 0},          {0x80000034, 0x817FEC60},  // MEM1's arena: no start given, its end
        {0x800000EC, 0x81800000}, {0x800000F4, 0},           // the debug monitor's place; no BI2
        {0x800000F8, 0x0E7BE2C0}, {0x800000FC, 0x2B73A840},  // the bus's and the processor's clock: 243 and 729 MHz
        {0x80003100, 0x01800000}, {0x80003104, 0x01800000},  // MEM1 again, as the Wii's OSInit reads it,
        {0x8000310C, 0},          {0x80003110, 0x81800000},  // its arena's start (none given) and its end
        {0x80003118, 0x04000000}, {0x8000311C, 0x04000000},  // MEM2: 64 MB, real and simulated,
        {0x80003124, 0x90000800}, {0x80003128, 0x935E0000},  // and its arena (the end: observed)
        {0x80003138, 0x00000011},                            // Hollywood's version
        {0x80003140, 0x0035161F},                            // IOS 53, version 5663
        {0x80003148, 0x93600000}, {0x8000314C, 0x93620000},  // IOS's own heap
    };
    for (const Word& w : kWords) rt::poke32(w.at, w.value);
    rt::poke32(0x800000CC, eu_rgb60() ? 5 : 0);  // the TV: PAL at 60 Hz, or NTSC
    rt::poke8(0x8000315C, 0x80);
    rt::poke16(0x8000315E, 0x0113);
    rt::poke8(0x80003184, 0x80);  // a disc game
    // The disc header's first 32 bytes, and the game's four-letter code again.
    std::memcpy(rt::guest_ptr(0x80000000), disc_header.data(), 32);
    std::memcpy(rt::guest_ptr(0x80003180), disc_header.data(), 4);
}

// The extracted disc's folder from the one given: itself where it holds sys/main.dol; the DATA folder
// in it (Dolphin's Extract Entire Disc makes one, for the game's partition); or, given the disc's sys
// folder, the one holding it. Else a message saying which folder to give.
std::filesystem::path disc_folder(const std::filesystem::path& given) {
    namespace fs = std::filesystem;
    const auto has_dol = [](const fs::path& d) {
        std::error_code ec;
        return fs::is_regular_file(d / "sys" / "main.dol", ec);
    };
    if (has_dol(given)) return given;
    if (has_dol(given / "DATA")) {
        rt::log("boot: the disc is in %s's DATA folder (the game's partition, as Dolphin's Extract Entire Disc leaves it)",
                qilin::utf8_path(given).c_str());
        return given / "DATA";
    }
    fs::path normal = qilin::normal_path(given);
    if (!normal.has_filename()) normal = normal.parent_path();  // (sys/ given with its trailing slash)
    if (normal.filename() == "sys" && has_dol(normal.parent_path())) return normal.parent_path();
    std::error_code ec;
    if (!fs::is_directory(given, ec))
        rt::fatal(nullptr, "%s isn't a folder: give the folder you extracted %s's disc into with Dolphin (the one holding sys and files)",
                  qilin::utf8_path(given).c_str(), game().title);
    rt::fatal(nullptr, "%s has no sys/main.dol: give the folder you extracted %s's disc into with Dolphin (the one holding sys and "
              "files; if Dolphin made a DATA folder inside the one you picked, that DATA folder)", qilin::utf8_path(given).c_str(), game().title);
}

}  // namespace

std::filesystem::path load_game(const std::filesystem::path& given) {
    const Game& g = game();
    const Program& program = g.main_program();
    const std::filesystem::path folder = disc_folder(given);
    set_game_folder(folder);
    // The build is the one the program was lifted from (game.hpp's choose_game): its disc and its
    // main.dol, byte for byte.
    if (!game_problem().empty())
        rt::fatal(nullptr, "%s (%s, %s revision %u): %.*s", g.title, g.region, g.id, unsigned(g.revision), int(game_problem().size()),
                  game_problem().data());
    // The disc header first: another release's or revision's disc is said as such, before main.dol's
    // checksum (which only says that it differs).
    const auto boot_path = folder / "sys" / "boot.bin";
    const std::vector<uint8_t> boot = read_file(boot_path);
    if (boot.size() < 0x20) rt::fatal(nullptr, "%s is cut short: extract the disc again", qilin::utf8_path(boot_path).c_str());
    const auto want = [&g] {
        return std::string(g.title) + " (" + g.region + ", " + g.id + ", revision " + std::to_string(g.revision) + ")";
    };
    if (std::memcmp(boot.data(), g.id, 6) != 0) {
        std::string id;
        for (int i = 0; i < 6; ++i) id += boot[size_t(i)] >= 0x20 && boot[size_t(i)] < 0x7F ? char(boot[size_t(i)]) : '?';
        if (std::memcmp(boot.data(), g.id, 3) == 0)  // the same game, another release
            rt::fatal(nullptr, "%s is the %s release of %s (%s); this program plays only %s", qilin::utf8_path(folder).c_str(),
                      region_of(id[3]), g.title, id.c_str(), want().c_str());
        rt::fatal(nullptr, "%s holds another game's disc (%s); this program plays only %s", qilin::utf8_path(folder).c_str(), id.c_str(),
                  want().c_str());
    }
    const auto dol_path = folder / qilin::native_path(program.dol);
    auto dol = qilin::Dol::load(dol_path);
    if (!dol) rt::fatal(nullptr, "%s: %s", qilin::utf8_path(dol_path).c_str(), dol.error().c_str());
    if (dol->sha256 != program.sha256)
        rt::fatal(nullptr, "%s isn't the build of %s this program was made from (SHA-256 %s): it may be modified or damaged: "
                  "extract it again from your disc, or build the game again from this disc", qilin::utf8_path(dol_path).c_str(),
                  want().c_str(), dol->sha256.c_str());
    if (boot[7] != g.revision)
        rt::log("disc: partition revision %u has the same main.dol as this build", unsigned(boot[7]));
    if (g.standing != Standing::supported)
        rt::log("disc: %s is %s: not officially supported, its addresses found by their shape when it was built. Anything "
                "that goes wrong may be this build's own.",
                want().c_str(), g.standing == Standing::described ? "a build described from a decompilation's map" : "an experimental build");
    // The image covers every section and the BSS; bytes outside the sections are zero.
    std::memcpy(rt::guest_ptr(dol->base()), dol->image().data(), dol->image().size());
    write_boot_info(std::span(boot).first(0x20));
    return folder;
}

[[noreturn]] void start_game() {
    const BootAddresses& b = game().main_program().boot;
    if (!b.known() || !b.os_init)
        rt::fatal(nullptr, "%s: the start-up addresses of main.dol aren't in the game's description yet (party/games/%s.cpp, BootAddresses)",
                  game().title, game().id);
    rt::Cpu c = rt::new_cpu();
    rt::set_thread_cpu(&c);  // for a crash report's call stack
    init_threads(c);
    // __init_registers: the stack and the two small-data bases.
    c.r[1] = b.stack_top;
    c.r[2] = b.sda2_base;
    c.r[13] = b.sda_base;
    // __init_hardware (FP on, paired singles on, FPRs and caches cleared) has
    // nothing left to do: the Cpu starts zeroed, with both on.
    // The outermost frame: a back chain and LR of -1 end the stack.
    c.r[1] -= 8;
    rt::poke32(c.r[1], 0xFFFFFFFFu);
    rt::poke32(c.r[1] + 4, 0xFFFFFFFFu);
    // __init_data: copy each ROM section to its address (none moves in a DOL),
    // zero each BSS range.
    for (uint32_t e = b.rom_copy_info;; e += 12) {
        const uint32_t size = rt::peek32(e + 8);
        if (size == 0) break;
        const uint32_t rom = rt::peek32(e), to = rt::peek32(e + 4);
        if (rom != to) std::memmove(rt::guest_ptr(to), rt::guest_ptr(rom), size);
    }
    for (uint32_t e = b.bss_init_info;; e += 8) {
        const uint32_t size = rt::peek32(e + 4);
        if (size == 0) break;
        std::memset(rt::guest_ptr(rt::peek32(e)), 0, size);
    }
    rt::poke32(0x80000044u, 0);  // the debugger's exception mask
    // DBInit (where the SDK still has one: Wii Party's start-up calls OSInit in its place), OSInit:
    // native (os.cpp). No debugger, so no MetroTRK.
    if (b.db_init) rt::call(c, b.db_init);
    rt::call(c, b.os_init);
    // __check_pad3 resets when the buttons that ask for it are held at boot: none are.
    rt::call(c, b.init_user);  // static constructors
    c.r[3] = 0;                // argc
    c.r[4] = 0;                // argv
    rt::call(c, b.main);
    rt::call(c, b.exit);  // exit(main's result)
    rt::fatal(&c, "exit returned");
}

}  // namespace party

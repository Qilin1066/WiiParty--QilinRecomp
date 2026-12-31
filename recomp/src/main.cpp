// qilin: the static recompiler for Wii Party (Wii), from the family's Wii project.
//
//   qilin info    <main.dol> [--json out.json]   SHA-256, supported build, entry point, sections, BSS
//   qilin insns   <main.dol> [-o out.txt]        every word of the text sections, decoded
//                                                (for the binutils cross-check)
//   qilin disasm  <words.bin> [--base addr] [-o out.txt]
//                                                a file of big-endian words, decoded (encoding sweep)
//   qilin profile <main.dol>                     instruction profile of the text sections
//   qilin cfg     <main.dol> [--json out.json]   function discovery + control flow, summary
//   qilin coverage <main.dol> [--list]           word accounting of the text: code / padding / unknown
//   qilin suspects <main.dol>                    functions with problems, for review
//   qilin lift    <main.dol> -o <dir> [--plan plan.tsv | --plans <dir>] [--files n] [--leaf-single] [--no-ps-vectors] [--no-pipe-runs] [--no-leaves] [--full-sync]
//                                                the game's code as C++ (--out is -o), and build_record.cpp:
//                                                the build, its start-up addresses and its SDK
//                                                functions found by their shape (sdk_match.hpp);
//                                                --game names the game when there's no sys/boot.bin;
//                                                --plans takes the plan of main.dol's own build from a
//                                                folder of plans (<ID>.tsv, <ID>_<revision>.tsv: the kit's)
//   qilin sdk     <main.dol> [--game ID] [--from ID] [-o out.inc]
//                                                the SDK functions and variables found by their shape
//                                                (exit 0 all found, and as the table says for a known build)
//   qilin lift-rel <main.dol> [--rel <folder>] --module <name|all> -o <dir> [--plan plan.tsv | --plans <dir>] [--files n]
//                                                one relocatable module (<folder>/<name>.rel.lz) as C++
//                                                (<name>_lifted_NNN.cpp, <name>_table.cpp: names unique
//                                                across modules, so MSBuild compiles them side by side),
//                                                lifted at its place in the module space (rel.hpp)
//   qilin identify <disc image or extracted disc folder> [--json] [--build <title>]
//                                                what the folder is, for the downloads' launcher: one
//                                                JSON object on stdout (identify.hpp); exit 0 the
//                                                supported build, 3 another, 2 unreadable
//   qilin extract <image> --out <folder>         a disc image (RVZ, WIA; a GameCube disc as ISO or GCZ too)
//                                                unpacked in Dolphin's layout (extract.hpp): exit 0
//                                                extracted, 4 an encrypted Wii image (ISO, WBFS, CISO,
//                                                GCZ: Dolphin's disc tool unpacks it), 2 any other failure
//
// Listings are one line per word: address, word, text ("8000310c 4e800020 bclr 20,lt,0").
// Exit status is non-zero on any error; nothing fails silently.
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <print>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "cfg.hpp"
#include "decoder.hpp"
#include "dol.hpp"
#include "extract.hpp"
#include "identify.hpp"
#include "lift.hpp"
#include "rel.hpp"
#include "sdk_match.hpp"
#include "sha256.hpp"
#include "qilin/command_line.hpp"
#include "qilin/disc_assets.hpp"
#include "qilin/path.hpp"
#include "qilin/rt/file.hpp"
#if defined(__APPLE__)
#include <mach-o/dyld.h>  // _NSGetExecutablePath (--stamp)
#endif

#ifndef QILIN_VERSION
#define QILIN_VERSION "unknown"
#endif

using namespace qilin;

namespace {

struct Failure {
    std::string message;
};

int usage() {
    std::print(stderr,
               "qilin " QILIN_VERSION "\n"
               "usage:\n"
               "  qilin info    <main.dol> [--json out.json]\n"
               "  qilin insns   <main.dol> [-o out.txt]\n"
               "  qilin disasm  <words.bin> [--base addr] [-o out.txt]\n"
               "  qilin profile <main.dol>\n"
               "  qilin cfg     <main.dol> [--json out.json]\n"
               "  qilin coverage <main.dol> [--list]\n"
               "  qilin suspects <main.dol>\n"
               "  qilin lift    <main.dol> -o <dir> [--plan plan.tsv | --plans <dir>] [--files n] [--game ID] [--leaf-single] [--no-ps-vectors] [--no-pipe-runs] [--no-leaves] [--full-sync] [--stamp <file>]\n"
               "  qilin sdk     <main.dol> [--game ID] [--from ID] [-o out.inc]\n"
               "  qilin lift-rel <main.dol> [--rel <folder>] --module <name|all> -o <dir> [--plan plan.tsv | --plans <dir>] [--files n] [--stamp <file>]\n"
               "  qilin identify <disc image or extracted disc folder> [--json] [--build <title>]\n"
               "  qilin extract <image> --out <folder>\n"
               "  qilin --version\n");
    return 2;
}

struct Args {
    std::string command, input;
    std::optional<std::string> game, from;
    std::optional<std::string> out, json, plan, plans, rel, module, stamp;
    uint32_t base = 0, files = 0;
    bool list = false, leaf_single = false, full_sync = false, no_ps_vectors = false, no_pipe_runs = false, no_leaves = false;
    std::string self;                // argv[0], to find the lifter's own executable (--stamp)
    std::vector<std::string> words;  // the command and its arguments but --stamp's, as given (--stamp)
};

uint32_t parse_u32(std::string_view s) {
    const std::string_view given = s;  // (said whole: "--base 0x" said "not a number: ")
    int radix = 10;
    if (s.starts_with("0x") || s.starts_with("0X")) {
        s.remove_prefix(2);
        radix = 16;
    }
    uint32_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v, radix);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size()) throw Failure{std::format("not a number: '{}'", given)};
    return v;
}

Args parse_args(std::span<char*> argv) {
    Args a;
    a.command = argv[1];
    a.self = argv[0];
    for (size_t i = 1; i < argv.size(); ++i) {
        if (std::string_view(argv[i]) == "--stamp") ++i;
        else a.words.push_back(argv[i]);
    }
    for (size_t i = 2; i < argv.size(); ++i) {
        const std::string_view arg = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argv.size()) throw Failure{std::format("{} needs a value", arg)};
            return argv[++i];
        };
        if (arg == "-o" || arg == "--out") a.out = value();
        else if (arg == "--json") a.json = value();
        else if (arg == "--base") a.base = parse_u32(value());
        else if (arg == "--plan") a.plan = value();
        else if (arg == "--plans") a.plans = value();
        else if (arg == "--game") a.game = value();
        else if (arg == "--from") a.from = value();
        else if (arg == "--rel") a.rel = value();
        else if (arg == "--module") a.module = value();
        else if (arg == "--files") a.files = parse_u32(value());
        else if (arg == "--stamp") a.stamp = value();
        else if (arg == "--list") a.list = true;
        else if (arg == "--leaf-single") a.leaf_single = true;
        else if (arg == "--full-sync") a.full_sync = true;
        else if (arg == "--no-ps-vectors") a.no_ps_vectors = true;
        else if (arg == "--no-pipe-runs") a.no_pipe_runs = true;
        else if (arg == "--no-leaves") a.no_leaves = true;
        else if (arg.starts_with("-")) throw Failure{std::format("unknown option {}", arg)};
        else if (a.input.empty()) a.input = arg;
        else throw Failure{std::format("unexpected argument {}", arg)};
    }
    if (a.input.empty()) throw Failure{"missing input file"};
    return a;
}

Dol load_dol(const std::string& path) {
    auto dol = Dol::load(native_path(path));
    if (!dol) throw Failure{std::format("{}: {}", path, dol.error())};
    return std::move(*dol);
}

// stdout, or the -o file.
class Output {
public:
    explicit Output(const std::optional<std::string>& path) {
        if (!path) return;
        file_ = rt::open_file(native_path(*path), "w");
        if (!file_) throw Failure{std::format("cannot write {}", *path)};
    }
    ~Output() {
        if (file_) std::fclose(file_);
    }
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;
    std::FILE* get() const { return file_ ? file_ : stdout; }

    void finish() {
        std::FILE* out = get();
        const bool ok = std::ferror(out) == 0;
        const int result = file_ ? std::fclose(out) : std::fflush(out);
        file_ = nullptr;
        if (result != 0 || !ok) throw Failure{"cannot finish writing the listing"};
    }

private:
    std::FILE* file_ = nullptr;
};

void write_text_file(const std::filesystem::path& path, std::string_view text) {
    std::ofstream f(path, std::ios::binary);
    f << text;
    f.close();
    if (!f) throw Failure{std::format("cannot write {}", utf8_path(path))};
}

void list_words(std::FILE* out, std::span<const uint8_t> bytes, uint32_t base) {
    for (size_t i = 0; i + 4 <= bytes.size(); i += 4) {
        const uint32_t pc = base + static_cast<uint32_t>(i);
        const ppc::Insn in = ppc::decode(read_be32(bytes.data() + i));
        std::println(out, "{:08x} {:08x} {}", pc, in.word, ppc::disasm(in, pc));
    }
}

// An output given as the very file read (qilin insns main.dol -o main.dol): refused before the
// game's executable is truncated and written over with text.
void refuse_overwriting_input(const Args& a, const std::optional<std::string>& output, const char* what) {
    std::error_code ec;
    if (output && std::filesystem::equivalent(native_path(a.input), native_path(*output), ec))
        throw Failure{std::format("{} {} is the input file itself: give another file", what, *output)};
}

// A disc's revision as said: "unknown" when there was no disc header to read it from (-1).
std::string revision_text(int revision) { return revision < 0 ? std::string("unknown") : std::to_string(revision); }

int cmd_info(const Args& a) {
    refuse_overwriting_input(a, a.json, "--json");
    const Dol dol = load_dol(a.input);
    const std::string json = to_json(dol);
    if (a.json) {
        write_text_file(native_path(*a.json), json);
    } else {
        std::print("{}", json);
    }
    return 0;
}

int cmd_insns(const Args& a) {
    refuse_overwriting_input(a, a.out, "-o");
    const Dol dol = load_dol(a.input);
    Output out(a.out);
    for (const DolSection& s : dol.sections)
        if (s.text) list_words(out.get(), dol.image().subspan(s.address - dol.base(), s.size), s.address);
    out.finish();
    return 0;
}

int cmd_disasm(const Args& a) {
    if (a.base % 4 != 0) throw Failure{"the disassembly base must be a multiple of 4"};
    const auto input = native_path(a.input);
    std::ifstream f(input, std::ios::binary);
    if (!f) throw Failure{std::format("cannot open {}", a.input)};
    std::error_code ec;
    const auto measured = std::filesystem::file_size(input, ec);
    const bool known_size = !ec;
    constexpr uint64_t address_space = uint64_t{1} << 32;
    if (known_size && measured % 4) throw Failure{std::format("{}: size is not a multiple of 4", a.input)};
    if (known_size && measured > address_space - a.base)
        throw Failure{std::format("{}: input extends beyond the 32-bit address space", a.input)};
    if (a.out && std::filesystem::equivalent(input, native_path(*a.out), ec))
        throw Failure{"the disassembly input and listing must be different files"};

    Output out(a.out);
    std::array<uint8_t, 16 * 1024> bytes;
    uint64_t address = a.base;
    do {
        f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (f.bad() || (f.fail() && !f.eof())) throw Failure{std::format("cannot read {}", a.input)};
        const auto count = static_cast<size_t>(f.gcount());
        if (count % 4) throw Failure{std::format("{}: size is not a multiple of 4", a.input)};
        if (count > address_space - address)
            throw Failure{std::format("{}: input extends beyond the 32-bit address space", a.input)};
        if (count) list_words(out.get(), std::span(bytes).first(count), static_cast<uint32_t>(address));
        address += count;
    } while (!f.eof());
    if (known_size && address - a.base != measured)
        throw Failure{std::format("{} changed during disassembly", a.input)};
    out.finish();
    return 0;
}

int cmd_profile(const Args& a) {
    const Dol dol = load_dol(a.input);
    std::map<ppc::Op, uint64_t> counts;
    uint64_t words = 0;
    for (const DolSection& s : dol.sections) {
        if (!s.text) continue;
        for (uint32_t pc = s.address; pc < s.end(); pc += 4, ++words) ++counts[ppc::decode(dol.u32(pc)).op];
    }
    std::vector<std::pair<ppc::Op, uint64_t>> sorted(counts.begin(), counts.end());
    const auto label = [](ppc::Op op) -> std::string_view {
        return op == ppc::Op::invalid ? "(not an instruction)" : ppc::spec(op).name;
    };
    std::ranges::sort(sorted, [&](const auto& x, const auto& y) {
        if (x.second != y.second) return x.second > y.second;
        return label(x.first) < label(y.first);
    });
    std::println("{} words in text sections, {} distinct instructions", words,
                 sorted.size() - (counts.contains(ppc::Op::invalid) ? 1 : 0));
    uint64_t paired = 0, privileged = 0, floating = 0;
    for (const auto& [op, n] : sorted) {
        const ppc::Spec& s = ppc::spec(op);
        if (s.flags & ppc::kPaired) paired += n;
        if (s.flags & ppc::kPrivileged) privileged += n;
        if (s.flags & ppc::kFloat) floating += n;
        std::println("{:>10} {:6.3f}%  {}", n, 100.0 * double(n) / double(words), label(op));
    }
    std::println("floating point {}, paired single {}, privileged {}", floating, paired, privileged);
    return 0;
}

int cmd_cfg(const Args& a) {
    refuse_overwriting_input(a, a.json, "--json");
    const Dol dol = load_dol(a.input);
    Cfg cfg(dol);
    cfg.set_shared_tails(true);  // (Wii Party's compiler shares epilogues: docs/modules.md)
    cfg.run();
    std::print("{}", cfg.summary());
    for (const Suspect& s : cfg.unread_switches()) std::println("function {:08X}: {}", s.start, s.why);
    for (const uint32_t at : cfg.table_calls()) std::println("the bctr at {:08X} calls through a table of functions", at);
    if (a.json) {
        write_text_file(native_path(*a.json), cfg.to_json());
    }
    return 0;
}

int cmd_coverage(const Args& a) {
    const Dol dol = load_dol(a.input);
    Cfg cfg(dol);
    cfg.set_shared_tails(true);  // (Wii Party's compiler shares epilogues: docs/modules.md)
    cfg.run();
    uint64_t unknown = 0;
    for (const Coverage& c : cfg.coverage()) {
        const uint64_t words = c.code + c.padding + c.dead + c.unknown;
        std::println("{} {:08X}-{:08X}: {} words: code {} ({}), padding {}, dead {}, unknown {} ({}) in {} spans", c.section,
                     c.lo, c.hi, words, c.code, percent(c.code, words, 3), c.padding, c.dead, c.unknown,
                     percent(c.unknown, words, 3), c.unknown_spans.size());
        if (a.list) {
            for (const auto& [lo, hi] : c.unknown_spans) std::println("  {:08X}-{:08X} ({} words)", lo, hi, (hi - lo) / 4);
            for (const auto& [lo, hi] : c.dead_spans) std::println("  dead {:08X}-{:08X} ({} words)", lo, hi, (hi - lo) / 4);
        }
        unknown += c.unknown;
    }
    return unknown ? 3 : 0;
}

int cmd_suspects(const Args& a) {
    const Dol dol = load_dol(a.input);
    Cfg cfg(dol);
    cfg.set_shared_tails(true);  // (Wii Party's compiler shares epilogues: docs/modules.md)
    cfg.run();
    for (const Suspect& s : cfg.suspects()) std::println("{:08X} {}", s.start, s.why);
    std::string rejected;
    for (uint32_t r : cfg.rejected()) rejected += std::format(" {:08X}", r);
    std::println("{} suspects; rejected starts: {}{}", cfg.suspects().size(), cfg.rejected().size(), rejected);
    return 0;
}

// The disc a main.dol is from: its game ID and revision, from the disc header (sys/boot.bin)
// beside it, else --game's ID (revision unknown, -1). Empty without either.
struct Disc {
    std::string id;
    int revision = -1;
};
Disc disc_of(const Args& a) {
    Disc d;
    const auto sys = native_path(a.input).parent_path();
    const auto boot = sys / "boot.bin";
    std::ifstream f(boot, std::ios::binary);
    char header[8] = {};
    std::error_code ec;
    // One that is there but can't be read, or is cut short, is said: taken as missing, the lift went
    // on without finding the SDK (and the build record had none of it).
    if (std::filesystem::exists(boot, ec) && !(f && f.read(header, sizeof header)))
        throw Failure{std::format("{} can't be read, or is too short to be a disc header: extract the disc again", utf8_path(boot))};
    if (f) {
        d.id.assign(header, 6);
        d.revision = static_cast<unsigned char>(header[7]);
        for (const char c : d.id)
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')))
                throw Failure{std::format("{} isn't a disc header (its game ID is unreadable)", utf8_path(boot))};
        std::ifstream outer(sys.parent_path() / "disc" / "header.bin", std::ios::binary);
        char disc_header[8]{};
        if (outer.read(disc_header, sizeof disc_header) && d.id == std::string_view(disc_header, 6))
            d.revision = static_cast<unsigned char>(disc_header[7]);
    }
    if (a.game) {
        if (a.game->size() < 3) throw Failure{std::format("--game {}: a disc's game ID, as SUPE01", *a.game)};
        if (d.id.empty()) d.id = *a.game;
        else if (sdk::family(d.id) != sdk::family(*a.game))
            throw Failure{std::format("{} is the disc header of {}, not of {} (--game)", utf8_path(boot), d.id, *a.game)};
    }
    return d;
}

std::string file_sha1(const std::string& path) {
    std::ifstream f(native_path(path), std::ios::binary);
    if (!f) throw Failure{std::format("cannot read {}", path)};
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (f.bad()) throw Failure{std::format("cannot read {}", path)};
    return sha1_hex(bytes);
}

// The SDK's places in `dol`, by their shape (a Failure for a game the tool has no shapes for).
sdk::Result find_sdk(const Dol& dol, const std::string& sha1, const Disc& disc, const sdk::Build* only = nullptr) {
    sdk::Result r = sdk::match(dol, sha1, disc.id, sdk::fingerprints(), only);
    if (!r.problem.empty()) throw Failure{r.problem};
    return r;
}
// "a supported build", "an unchecked build".
std::string a_build(std::string_view standing) { return std::format("{} {} build", standing.starts_with('e') ? "an" : "a", standing); }
// What the game needs and wasn't found, by name; where a known build's table says otherwise.
std::string sdk_failure(const sdk::Result& r, const Disc& disc) {
    std::string text = std::format("{} revision {} ({}", disc.id, revision_text(disc.revision), a_build(r.standing()));
    if (r.build) text += std::format(": {}", r.build->source);
    text += ")";
    if (!r.missing.empty()) {
        text += std::format(": {} of the {} SDK functions and variables the runtime uses weren't found by their shape:",
                            r.missing.size(), r.found.size());
        for (const std::string_view m : r.missing) text += std::format(" {}", m);
        text += ". Its SDK differs from every build the tool knows: tools/analysis/sdk_fingerprints.py says how to add it.";
    }
    if (!r.disagree.empty()) text += ": found elsewhere than its table says:";
    for (const std::string& d : r.disagree) text += std::format("\n  {}", d);
    return text;
}

int cmd_sdk(const Args& a) {
    refuse_overwriting_input(a, a.out, "-o");
    const Dol dol = load_dol(a.input);
    Disc disc = disc_of(a);
    if (disc.id.empty()) throw Failure{"no disc header beside the main.dol (sys/boot.bin): name the game with --game <ID>"};
    const sdk::Build* only = nullptr;
    if (a.from) {
        for (const sdk::Build& b : sdk::fingerprints().builds)
            if (b.id == *a.from && b.checked) only = &b;
        if (!only) throw Failure{std::format("--from {}: no supported build with that ID", *a.from)};
    }
    const sdk::Result r = find_sdk(dol, file_sha1(a.input), disc, only);
    if (disc.revision < 0 && r.build) disc.revision = static_cast<int>(r.build->revision);
    Output out(a.out);
    std::println(out.get(), "// {} revision {}, main.dol SHA-256 {}: {}{}", disc.id, revision_text(disc.revision), dol.sha256, a_build(r.standing()),
                 r.build ? std::format(" ({})", r.build->source) : std::string());
    for (const auto& [name, address] : r.found) std::println(out.get(), "{{\"{}\", 0x{:08X}u}},", name, address);
    out.finish();
    size_t n = 0;
    for (const auto& f : r.found) n += f.second != 0;
    std::println(stderr, "{} of {} found{}", n, r.found.size(), r.ok() ? std::string() : "; " + sdk_failure(r, disc));
    return r.ok() ? 0 : 1;
}

// build_record.cpp (runtime/include/qilin/rt/lifted_build.hpp): what the runtime chooses its description of the game by.
std::string build_record(const Dol& dol, const std::string& sha1, const Disc& disc, const sdk::Result* r, const sdk::Boot& boot) {
    std::string text = "// Generated by qilin lift: do not edit, do not commit.\n"
                       "// The build lifted (qilin/rt/lifted_build.hpp): its hashes, its disc, its start-up addresses and where\n"
                       "// its SDK functions and variables were found by their shape.\n"
                       "#include \"qilin/rt/lifted_build.hpp\"\n\nnamespace qilin::gen {\nnamespace {\n"
                       "constexpr ::qilin::lifted::Symbol kSymbols[] = {\n";
    unsigned count = 0;
    if (r)
        for (const auto& [name, address] : r->found) {
            text += std::format("    {{\"{}\", 0x{:08X}u}},\n", name, address);
            ++count;
        }
    if (!count) text += "    {\"\", 0u},\n";
    text += "};\n}  // namespace\n";
    text += std::format("extern const ::qilin::lifted::Build kLiftedBuild = {{\"{}\", \"{}\", \"{}\", {}u, \"{}\",\n"
                        "    {{0x{:08X}u, 0x{:08X}u, 0x{:08X}u, 0x{:08X}u, 0x{:08X}u, 0x{:08X}u, 0x{:08X}u, 0x{:08X}u}},\n"
                        "    kSymbols, {}u}};\n}}  // namespace qilin::gen\n",
                        dol.sha256, sha1, r ? disc.id : std::string(), disc.revision < 0 ? 0 : disc.revision,
                        r ? r->standing() : std::string_view(), boot.stack_top, boot.sda_base, boot.sda2_base, boot.rom_copy_info,
                        boot.bss_init_info, boot.init_user, boot.main, boot.exit, count);
    return text;
}

// Every function, lifted to C++ if it's all in the current slice, else a stub
// that traps with the reason. Writes functions.hpp, lifted_NNN.cpp, table.cpp
// and unlifted.txt into the -o directory.
// The library plan (data/<build>/plan.tsv): address ranges, each lifted,
// replaced (native code at the library's API) or dropped (never runs).
struct PlanRange {
    uint32_t start, end;
    std::string plan, library;
};
std::vector<PlanRange> load_plan(const std::string& path) {
    std::ifstream f(native_path(path), std::ios::binary);
    if (!f) throw Failure{std::format("cannot read {}", path)};
    std::vector<PlanRange> out;
    std::string line;
    for (unsigned n = 1; std::getline(f, line); ++n) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find('\0') != std::string::npos)
            throw Failure{std::format("{}:{}: embedded NUL in plan", path, n)};
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> col;
        for (size_t i = 0;;) {
            const size_t t = line.find('\t', i);
            col.push_back(line.substr(i, t == std::string::npos ? t : t - i));
            if (t == std::string::npos) break;
            i = t + 1;
        }
        if (col.size() != 4 || (col[2] != "lift" && col[2] != "replace" && col[2] != "drop"))
            throw Failure{std::format("{}:{}: expected start, end, lift|replace|drop, library", path, n)};
        // Hexadecimal without 0x, as identify_libraries.py writes them; a bad one said with its line.
        const auto address = [&](const std::string& text) {
            const bool hex = !text.empty() && text.size() <= 8 &&
                             std::ranges::all_of(text, [](char ch) { return std::isxdigit(static_cast<unsigned char>(ch)) != 0; });
            if (!hex) throw Failure{std::format("{}:{}: '{}' isn't an address (eight hexadecimal digits, no 0x)", path, n, text)};
            return parse_u32("0x" + text);
        };
        PlanRange r{address(col[0]), address(col[1]), col[2], col[3]};
        if (r.end <= r.start) throw Failure{std::format("{}:{}: empty range", path, n)};
        for (const PlanRange& o : out) {  // disjoint, or one inside the other
            if (r.start == o.start && r.end == o.end && (r.plan != o.plan || r.library != o.library))
                throw Failure{std::format("{}:{}: {:08X}-{:08X} has conflicting plan rows", path, n, r.start, r.end)};
            if (r.start < o.end && o.start < r.end && !(r.start >= o.start && r.end <= o.end) && !(o.start >= r.start && o.end <= r.end))
                throw Failure{std::format("{}:{}: {:08X}-{:08X} overlaps {:08X}-{:08X} without nesting", path, n, r.start, r.end, o.start, o.end)};
        }
        out.push_back(std::move(r));
    }
    if (!f.eof() || f.bad()) throw Failure{std::format("cannot read the complete plan {}", path)};
    return out;
}

// A C++ string literal holding s.
std::string cpp_string(std::string_view s) {
    std::string q = "\"";
    for (unsigned char ch : s) {
        if (ch == '"' || ch == '\\') q += '\\', q += static_cast<char>(ch);
        else if (ch < 0x20 || ch >= 0x7F) q += std::format("\\{:03o}", ch);
        else q += static_cast<char>(ch);
    }
    return q + "\"";
}

const char* native_helper(const Dol& dol, const Function& f) {
    // Match the instructions as well as the address because the fast paths
    // reproduce each routine's exact register effects.
    static constexpr struct {
        uint32_t addresses[4], size;
        std::string_view digest;
        const char* helper;
    } routines[] = {
        {{0x80004000u}, 0x50, "2ae30d938e412adf2364d7d2c9768f1b36c4b0bcefaf934345ec62b428b2a046", "try_native_memcpy_2007"},
        {{0x80004000u, 0x800043C4u}, 0x29C, "4b0937a77677e415129d2bd25a0e7f39d5b343260cdb65575a3044fac5bf9281", "try_native_memcpy_2009"},
        {{0x80004050u, 0x8000429Cu, 0x80004660u}, 0xB4, "5c05dd3ef66ec373c547f7d833fbd49a94758ee85bb65eea3509074be3e9c792", "try_native_fill_mem"},
        {{0x800B1750u, 0x800B1BD4u, 0x800071C0u, 0x801C7860u}, 0x1C, "f58f7c8d679971405aab2dad8962c759a9df2175d01e58db592f9ae361e706db", "try_native_strlen"},
        {{0x800B4F1Cu, 0x800B5420u, 0x8000AB14u, 0x801CC890u}, 0x4C, "ab681fe16038d8d49dd2cb6d793333d30bdf07835454dd43af45f03296fe3bcd", "try_native_memcmp"},
        {{0x800B8ECCu, 0x800B9414u, 0x8000E9CCu, 0x801CF62Cu}, 0x40, "24e8c9534c8f394b64dc4a77d2b554b37dffe12239c2edb866851283eac57039", "try_native_strncmp"},
        // PSMTXCopy, PSMTXTransApply, PSMTXScaleApply, PSMTXMultVec (native_math.hpp)
        {{0x8014B0C0u}, 0x34, "16a1071dcfbc5fc2775a7b929ee6903ac5ab4d946af9119d57f5c8b823f41df1", "try_native_mtx_copy"},
        {{0x8014B820u}, 0x4C, "282352ff267e0d5e83043d89188bc46363fe127380a6eb5414487ff0da6072f7", "try_native_mtx_trans_apply"},
        {{0x8014B8A0u}, 0x58, "a80e661ad837f24fd73ee2aed9890c8bd1d5b8c8236c53c33d4a636a0065c453", "try_native_mtx_scale_apply"},
        {{0x8014BD70u}, 0x54, "0e86b49668bd9172bfd1256aa2842a4326032efab48cb6b8df58523a63992e78", "try_native_mtx_mult_vec"},
        // PSMTXConcat, with the address of each build's (0, 1)
        {{0x8014B100u}, 0xCC, "5ef693f0c3458decc15881ac1c75254e67190a8ff17e6f46d0cd051171e507f8", "try_native_mtx_concat<0x802F58D0u>"},
    };
    for (const auto& routine : routines) {
        if (f.end - f.start == routine.size && std::ranges::find(routine.addresses, f.start) != std::end(routine.addresses) &&
            sha256_hex(dol.image().subspan(f.start - dol.base(), routine.size)) == routine.digest)
            return routine.helper;
    }
    return nullptr;
}

constexpr std::string_view kLiftedBanner = "// Generated by qilin lift: do not edit, do not commit.\n";
// lift-rel's: a module's code, its module.hpp and its table.
constexpr std::string_view kLiftedRelBanner = "// Generated by qilin lift-rel: do not edit, do not commit.\n";
constexpr std::string_view kModuleBanner = "// Generated by qilin lift-rel from the game's module ";
constexpr std::string_view kModuleTableBanner = "// Generated by qilin lift-rel: the module's functions, by address.";

// Does the file begin with `banner` (one of the lifter's own)?
bool written_by_lifter(const std::filesystem::path& path, std::string_view banner) {
    std::error_code ec;
    if (std::filesystem::symlink_status(path, ec).type() != std::filesystem::file_type::regular) return false;
    std::ifstream old(path, std::ios::binary);
    std::string header(banner.size(), '\0');
    old.read(header.data(), static_cast<std::streamsize>(header.size()));
    return old && header == banner;
}

// <prefix>NNN.cpp files from <prefix>`files` on, which an earlier lift wrote (they begin with its
// `banner`) and this one didn't: the launcher never empties gen/, so they would be compiled and
// linked again beside this lift's (the same functions twice).
void remove_old_chunks(const std::filesystem::path& dir, std::string_view prefix, size_t files, std::string_view banner) {
    std::vector<std::filesystem::path> obsolete;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        const std::string name = utf8_path(entry.path().filename());
        if (!name.starts_with(prefix) || !name.ends_with(".cpp")) continue;
        const auto number = std::string_view(name).substr(prefix.size(), name.size() - prefix.size() - 4);
        size_t index = 0;
        const auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), index);
        if (ec != std::errc{} || end != number.data() + number.size() ||
            index < files || name != std::format("{}{:03}.cpp", prefix, index)) continue;
        if (written_by_lifter(entry.path(), banner)) obsolete.push_back(entry.path());
    }
    for (const auto& path : obsolete) std::filesystem::remove(path);
}

// --plans <dir>: the library plan of main.dol's own build, from a folder of plans (the kit's plans/,
// named as data/'s folders): <ID>.tsv for a supported build (by its SHA-256), else <ID>_<revision>.tsv,
// the plan identify names ("plan"). It becomes --plan; true when one was taken so (the build's own).
bool take_plan(Args& a, const Dol& dol, const Disc& disc) {
    if (!a.plans) return false;
    if (a.plan) throw Failure{"lift takes --plan or --plans, not both"};
    std::string name;
    if (const KnownBuild* known = known_build(dol.sha256)) {
        name = std::string(known->disc_id);
    } else {
        if (disc.id.empty())
            throw Failure{std::format("main.dol (SHA-256 {}) is no supported build, and there's no disc header beside it (sys/boot.bin) "
                                      "to name its plan: name the game with --game <ID>",
                                      dol.sha256)};
        if (disc.revision < 0)
            throw Failure{std::format("{} (main.dol SHA-256 {}): its revision isn't known (no sys/boot.bin beside main.dol), so "
                                      "neither is its plan",
                                      disc.id, dol.sha256)};
        name = std::format("{}_{:02}", disc.id, disc.revision);
    }
    const auto root = native_path(*a.plans);
    auto file = root / (name + ".tsv");
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) file = root / name / "plan.tsv";
    if (!std::filesystem::is_regular_file(file, ec))
        throw Failure{std::format("{} revision {} (main.dol SHA-256 {}): no library plan of its own in {} ({}.tsv). It needs one "
                                  "(data/{}/plan.tsv, made from this main.dol with tools/analysis/identify_libraries.py --plan-out)",
                                  disc.id.empty() ? name : disc.id, revision_text(disc.revision), dol.sha256, *a.plans, name, name)};
    std::ifstream plan(file);
    constexpr std::string_view digest_prefix = "# main.dol SHA-256: ";
    for (std::string line; std::getline(plan, line) && (line.empty() || line.front() == '#');) {
        if (!line.starts_with(digest_prefix)) continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (std::string_view(line).substr(digest_prefix.size()) != dol.sha256)
            throw Failure{std::format("{} is for a different main.dol (this one has SHA-256 {})", utf8_path(file), dol.sha256)};
    }
    a.plan = utf8_path(file);
    a.plans.reset();
    return true;
}

// ---- --stamp <file>: a lift that would write again what it wrote last time does nothing ----
// The stamp records what decides a lift's output (the lifter's own executable, the command and its
// arguments, and every file it reads) and then every file it wrote, with its SHA-256. While all of
// that still holds, the lift is skipped: a rebuild with the same lifter and disc doesn't lift again.
// It is removed before a lift starts and written once one has finished, so a lift stopped half-way
// is done again. The launcher keeps it outside gen/ ({work}), whose every other file is part of the
// key of each object it compiles.

// The running executable, to hash: the system's answer, else argv[0] (empty if neither is a file).
std::filesystem::path own_executable(const std::string& argv0) {
    std::error_code ec;
#if defined(_WIN32)
    std::wstring name(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
    if (n > 0 && n < name.size()) return std::filesystem::path(name.substr(0, n));
#elif defined(__APPLE__)
    char name[4096];
    uint32_t size = sizeof name;
    if (_NSGetExecutablePath(name, &size) == 0) return std::filesystem::path(name);
#elif defined(__linux__)
    if (auto self = std::filesystem::read_symlink("/proc/self/exe", ec); !ec) return self;
#endif
    const std::filesystem::path given = native_path(argv0);
    return std::filesystem::is_regular_file(given, ec) ? given : std::filesystem::path{};
}

std::vector<uint8_t> whole_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw Failure{std::format("cannot read {}", utf8_path(path))};
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (f.bad()) throw Failure{std::format("cannot read {}", utf8_path(path))};
    return bytes;
}

std::string text_sha256(std::string_view text) {
    return sha256_hex(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
}

// The files a lift of main.dol reads (lift-rel's add its modules): main.dol, the disc header beside
// it, and the plan, or every plan in --plans.
std::vector<std::filesystem::path> lift_inputs(const Args& a) {
    std::vector<std::filesystem::path> out{native_path(a.input), native_path(a.input).parent_path() / "boot.bin"};
    if (a.plan) out.push_back(native_path(*a.plan));
    if (a.plans) {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(native_path(*a.plans), ec)) out.push_back(e.path());
        if (ec) throw Failure{std::format("cannot read the folder {}", *a.plans)};
    }
    return out;
}

class LiftStamp {
public:
    // `root`: the -o folder, which the outputs are named under; `inputs`: every file the lift reads.
    LiftStamp(const Args& a, const std::filesystem::path& root, const std::vector<std::filesystem::path>& inputs) : root_(root) {
        if (!a.stamp) return;
        path_ = native_path(*a.stamp);
        const std::filesystem::path self = own_executable(a.self);
        if (self.empty()) return;  // (no stamp: the lifter can't be told from another)
        head_ = "qilin lift stamp 1\nlifter " + sha256_hex(whole_file(self)) + "\n";
        for (const std::string& word : a.words) head_ += "argument " + cpp_string(word) + "\n";
        std::vector<std::string> named;
        for (const std::filesystem::path& input : inputs) {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(input, ec)) named.push_back("input " + cpp_string(utf8_path(input)) + " none");
            else named.push_back("input " + cpp_string(utf8_path(input)) + " " + sha256_hex(whole_file(input)));
        }
        std::ranges::sort(named);
        for (const std::string& line : named) head_ += line + "\n";
    }

    // The stamp matches: the same lifter, command and inputs, and every output as it was written.
    bool up_to_date() const {
        if (head_.empty()) return false;
        std::ifstream f(path_, std::ios::binary);
        if (!f) return false;
        const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (!text.starts_with(head_) || !text.ends_with("end\n")) return false;
        std::vector<std::pair<std::string, std::string>> outputs;  // (name, SHA-256)
        for (size_t at = head_.size(); at < text.size() - 4;) {
            const size_t end = text.find('\n', at);
            const std::string_view line = std::string_view(text).substr(at, end - at);
            at = end + 1;
            if (!line.starts_with("output ") || line.size() < 7 + 65) return false;
            outputs.emplace_back(std::string(line.substr(7, line.size() - 7 - 65)), std::string(line.substr(line.size() - 64)));
        }
        if (outputs.empty()) return false;
        // Hashed on every core: about 1 GB for Wii Party's modules.
        std::atomic<size_t> next{0};
        std::atomic<bool> same{true};
        auto check = [&] {
            for (size_t i; same && (i = next.fetch_add(1)) < outputs.size();) {
                try {
                    if (text_sha256(read_text(root_ / native_path(outputs[i].first))) != outputs[i].second) same = false;
                } catch (...) {
                    same = false;
                }
            }
        };
        run_on_cores(check, outputs.size());
        return same;
    }

    // Before lifting: the stamp goes (a lift stopped half-way leaves none).
    void begin() const {
        if (path_.empty()) return;
        std::error_code ec;
        std::filesystem::remove(path_, ec);
        if (ec) throw Failure{std::format("cannot remove {}: {}", utf8_path(path_), ec.message())};
    }

    // A file the lift wrote, or left alone because it already held `text` (any thread).
    void wrote(const std::filesystem::path& file, std::string_view text) {
        if (head_.empty()) return;
        const std::string line = "output " + generic_utf8(file.lexically_relative(root_)) + " " + text_sha256(text) + "\n";
        const std::lock_guard hold(lock_);
        outputs_.push_back(line);
    }

    void finish() {
        if (head_.empty()) return;
        std::ranges::sort(outputs_);
        std::string text = head_;
        for (const std::string& line : outputs_) text += line;
        text += "end\n";
        // (Without it the next lift is done again: a note, not a failure.)
        std::filesystem::path temporary = path_;
        temporary += ".tmp";
        std::error_code ec;
        try {
            write_text_file(temporary, text);
            std::filesystem::rename(temporary, path_, ec);
        } catch (const Failure& f) {
            std::println(stderr, "qilin: no stamp ({}): the next lift is done again", f.message);
            return;
        }
        if (ec) {
            std::filesystem::remove(temporary, ec);
            std::println(stderr, "qilin: no stamp ({}): the next lift is done again", utf8_path(path_));
        }
    }

private:
    static std::string read_text(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) throw Failure{"missing"};
        std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (f.bad()) throw Failure{"unreadable"};
        return text;
    }
    static std::string generic_utf8(const std::filesystem::path& path) {
        const auto text = path.generic_u8string();
        return {text.begin(), text.end()};
    }
    template <class F> static void run_on_cores(F& work, size_t items) {
        // (std::thread, joined here: the Intel Macs' Apple Clang has no std::jthread.)
        std::vector<std::thread> pool;
        const size_t workers = std::min(items, static_cast<size_t>(std::max(1u, std::thread::hardware_concurrency())));
        for (size_t t = 0; t + 1 < workers; ++t) {
            try {
                pool.emplace_back(work);
            } catch (const std::system_error&) {
                break;
            }
        }
        work();
        for (std::thread& t : pool) t.join();
    }

    std::filesystem::path root_, path_;
    std::string head_;
    std::mutex lock_;
    std::vector<std::string> outputs_;
};

int cmd_lift(const Args& given) {
    Args a = given;
    if (!a.out) throw Failure{"lift needs -o <directory>"};
    LiftStamp stamp(a, native_path(*a.out), lift_inputs(a));
    if (stamp.up_to_date()) {
        std::println("{}: as lifted before, by this lifter from the same files (--stamp {}): nothing to do", *a.out, *a.stamp);
        return 0;
    }
    stamp.begin();
    const Dol dol = load_dol(a.input);
    // The build: with a disc header (or --game), its SDK by its shape and its start-up by __start's,
    // stopping here, naming them, if what the runtime needs isn't found (sdk_match.hpp).
    Disc disc = disc_of(a);
    const std::string sha1 = file_sha1(a.input);
    std::optional<sdk::Result> sdk_found;
    const sdk::Boot boot = sdk::find_boot(dol);
    bool own_plan = false;
    if (!disc.id.empty()) {
        sdk_found = find_sdk(dol, sha1, disc);
        if (disc.revision < 0 && sdk_found->build) disc.revision = static_cast<int>(sdk_found->build->revision);
        if (!sdk_found->ok()) throw Failure{sdk_failure(*sdk_found, disc)};
        own_plan = take_plan(a, dol, disc);
        const bool supported = sdk_found->build && sdk_found->build->checked;
        if (!boot.complete() && !supported)
            throw Failure{std::format("{} revision {}: __start's shape isn't the one the tool knows; not found: {}", disc.id,
                                      revision_text(disc.revision), boot.missing())};
        // A library plan is a supported build's address ranges: another build's code is elsewhere,
        // so it takes a plan of its own (--plans).
        if (a.plan && !supported && !own_plan)
            throw Failure{std::format("{} revision {} ({}, main.dol SHA-256 {}): its SDK was found by its shape, but the "
                                      "library plan {} is the supported build's address ranges, and this build needs its own "
                                      "(tools/analysis/identify_libraries.py --plan-out, from this main.dol)",
                                      disc.id, revision_text(disc.revision), a_build(sdk_found->standing()), dol.sha256, *a.plan)};
    }
    take_plan(a, dol, disc);  // (without a disc header: a supported build's, by its SHA-256)
    Cfg cfg(dol);
    cfg.set_shared_tails(true);  // (Wii Party's compiler shares epilogues: docs/modules.md)
    cfg.run();
    // In the player's build.log: what a report of a game that stops needs.
    for (const Suspect& s : cfg.unread_switches()) std::println(stderr, "qilin: function {:08X}: {}", s.start, s.why);
    for (const uint32_t at : cfg.table_calls()) std::println(stderr, "qilin: the bctr at {:08X} calls through a table of functions", at);
    const std::vector<PlanRange> plan = a.plan ? load_plan(*a.plan) : std::vector<PlanRange>{};
    auto plan_of = [&](uint32_t start) -> const PlanRange* {
        if (!a.plan) return nullptr;
        const PlanRange* best = nullptr;  // the narrowest range holding the function decides
        for (const PlanRange& r : plan)
            if (start >= r.start && start < r.end && (!best || r.end - r.start < best->end - best->start)) best = &r;
        if (!best) throw Failure{std::format("function {:08X} is in no range of the plan", start)};
        return best;
    };
    const std::filesystem::path dir = native_path(*a.out);
    std::filesystem::create_directories(dir);
    // A file whose text is unchanged is left alone, so a build after an update
    // recompiles only what the update changed.
    auto write = [&](const std::string& name, const std::string& text) {
        stamp.wrote(dir / name, text);
        {
            std::ifstream old(dir / name, std::ios::binary);
            if (old && std::string(std::istreambuf_iterator<char>(old), {}) == text) return;
        }
        write_text_file(dir / name, text);
    };

    const size_t total = cfg.functions().size();
    const size_t kChunk = a.files ? (total + a.files - 1) / a.files : 400;
    std::string header =
        "// Generated by qilin lift from the game's main.dol: do not edit, do not commit.\n"
        "#pragma once\n#include \"qilin/rt/system.hpp\"\n\nnamespace qilin::gen {\n";
    std::string table =
        "// Generated by qilin lift: every function, by address.\n#include \"functions.hpp\"\n\n"
        "namespace qilin::gen {\nextern const FunctionEntry kFunctions[] = {\n";
    header += "using ::qilin::rt::FunctionEntry;\nusing ::qilin::rt::ReplacedEntry;\n"
              "extern const FunctionEntry kFunctions[];\nextern const unsigned kFunctionCount;\n"
              "// Functions the plan replaces or drops: each is a thunk into the runtime's registry.\n"
              "extern const ReplacedEntry kReplaced[];\nextern const unsigned kReplacedCount;\n\n";
    std::string replaced_table =
        "// Generated by qilin lift: the functions the plan replaces or drops.\n#include \"functions.hpp\"\n\n"
        "namespace qilin::gen {\nextern const ReplacedEntry kReplaced[] = {\n";
    std::string chunk, unlifted;
    bool chunk_has_native = false;
    std::map<std::string, size_t> reasons;
    size_t lifted = 0, stubs = 0, lifted_insns = 0, n = 0, files = 0, thunks = 0, dropped = 0, thunk_insns = 0;
    const std::function<bool(uint32_t)> lifted_code = [&](uint32_t start) {
        const PlanRange* r = plan_of(start);
        return !r || r->plan == "lift";
    };
    // Small functions done in place where they're called (small_leaves): lifted code, none of it with a
    // native version. Each stays as a function for every other way to it.
    const SmallLeaves leaves = a.full_sync || a.no_leaves ? SmallLeaves{} : small_leaves(cfg, [&](uint32_t start) {
        return lifted_code(start) && start != boot.main && !native_helper(dol, cfg.functions().at(start));
    });
    // What each lifted function, with everything it calls, may touch of the Cpu: a call's
    // write-backs and reads are cut down to that (lift.hpp, RegSet). Code the plan doesn't lift
    // has no summary, which makes it, and whatever can reach it, "everything".
    std::map<uint32_t, CallSummary> summaries;
    if (!a.full_sync)
        for (const auto& [start, f] : cfg.functions())
            if (lifted_code(start)) summaries[start] = summarize(lift_input(cfg, f, lifted_code, leaves.functions));
    const std::map<uint32_t, RegSet> effects = close_over_calls(summaries);
    const auto callee_regs = [&effects](uint32_t callee) {
        const auto it = effects.find(callee);
        return it == effects.end() ? nullptr : &it->second;
    };
    auto flush = [&] {
        if (chunk.empty() && !a.files) return;
        write(std::format("lifted_{:03}.cpp", files++),
              std::string(kLiftedBanner) + "#include \"functions.hpp\"\n" +
                  (chunk_has_native ? "#include \"qilin/rt/native_math.hpp\"\n#include \"qilin/rt/native_memory.hpp\"\n" : "") +
                  "\nnamespace qilin::gen {\nusing namespace ::qilin::rt;\n\n" + chunk + "}  // namespace qilin::gen\n");
        chunk.clear();
        chunk_has_native = false;
    };
    for (const auto& [start, f] : cfg.functions()) {
        header += std::format("void {}(::qilin::rt::Cpu& c);\n", fn_name(start));
        table += std::format("    {{0x{:08X}u, {}}},\n", start, fn_name(start));
        if (const PlanRange* r = plan_of(start); r && r->plan != "lift") {
            chunk += std::format("void {}(Cpu& c) {{ c.hooks->replaced(c, 0x{:08X}u); }}\n\n", fn_name(start), start);
            replaced_table += std::format("    {{0x{:08X}u, {}, {}}},\n", start, cpp_string(r->library), r->plan == "drop");
            ++thunks;
            dropped += r->plan == "drop";
            thunk_insns += f.insns.size();
            if (++n % kChunk == 0) flush();
            continue;
        }
        LiftInput input = a.full_sync ? lift_input(cfg, f) : lift_input(cfg, f, lifted_code, leaves.functions);
        input.single_leaf_only = a.leaf_single;  // (single mode as it was, to measure against)
        input.paired_vectors = !a.no_ps_vectors;  // (paired singles as two floats each, to measure against)
        input.pipe_runs = !a.no_pipe_runs;       // (each store to the pipe by itself, to measure against)
        input.callee_regs = callee_regs;         // (--full-sync: nothing known, everything goes back and forth)
        const char* native = a.full_sync ? nullptr : native_helper(dol, f);
        if (native) input.native_entry = std::format("    if ({}(c)) return;\n", native);
        const Lifted l = lift(input);
        if (l.ok) {
            chunk += l.code + "\n";
            chunk_has_native |= native != nullptr;
            ++lifted;
            lifted_insns += f.insns.size();
        } else {
            chunk += std::format("void {}(Cpu& c) {{ c.hooks->trap(c, 0x{:08X}u, \"not lifted: {} at {:08X}\"); }}\n\n",
                                 fn_name(start), start, l.why, l.why_at);
            unlifted += std::format("{:08X} {} at {:08X}\n", start, l.why, l.why_at);
            ++reasons[l.why];
            ++stubs;
        }
        if (++n % kChunk == 0) flush();
    }
    if (!chunk.empty()) flush();  // (empty when the functions divide evenly into the files)
    while (a.files && files < a.files) flush();
    if (a.files && files != a.files) throw Failure{std::format("{} functions don't fit {} files", n, a.files)};
    header += "}  // namespace qilin::gen\n";
    replaced_table += std::format("{}}};\nextern const unsigned kReplacedCount = {};\n}}  // namespace qilin::gen\n",
                                  thunks ? "" : "    {0u, nullptr, false},\n", thunks);
    write("replaced.cpp", replaced_table);
    table += std::format("}};\nextern const unsigned kFunctionCount = {};\n}}  // namespace qilin::gen\n", n);
    write("functions.hpp", header);
    write("table.cpp", table);
    write("unlifted.txt", unlifted);
    write("build_record.cpp", build_record(dol, sha1, disc, sdk_found ? &*sdk_found : nullptr, boot));
    remove_old_chunks(dir, "lifted_", files, kLiftedBanner);
    stamp.finish();

    size_t insns = 0;
    for (const auto& [start, f] : cfg.functions()) insns += f.insns.size();
    if (a.plan) {
        std::println("{} functions: {} lifted, {} replaced and {} dropped (thunks into the runtime), {} stubs; "
                     "{} of the {} instructions outside replaced and dropped code lifted ({}); {} files",
                     n, lifted, thunks - dropped, dropped, stubs, lifted_insns, insns - thunk_insns,
                     percent(lifted_insns, insns - thunk_insns, 1), files + 3);
    } else {
        std::println("{} functions: {} lifted ({}), {} stubs; {} of {} instructions lifted ({}); {} files",
                     n, lifted, percent(lifted, n, 1), stubs, lifted_insns, insns, percent(lifted_insns, insns, 1), files + 3);
    }
    if (!leaves.functions.empty())
        std::println("  {} calls of {} small functions done in place ({} instructions)", leaves.calls, leaves.functions.size(), leaves.instructions);
    std::vector<std::pair<size_t, std::string>> by;
    for (const auto& [why, k] : reasons) by.emplace_back(k, why);
    std::ranges::sort(by, std::greater{});
    for (size_t k = 0; k < by.size() && k < 15; ++k) std::println("  {:6} {}", by[k].first, by[k].second);
    return 0;
}

// ---- Relocatable modules (rel.hpp) ----

std::vector<uint8_t> read_whole(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw Failure{std::format("cannot read {}", utf8_path(path))};
    const std::streamoff size = f.tellg();
    if (size < 0) throw Failure{std::format("cannot measure {}", utf8_path(path))};
    if (size > static_cast<std::streamoff>(UINT32_MAX))
        throw Failure{std::format("{} exceeds the 32-bit REL file size", utf8_path(path))};
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    f.seekg(0);
    if (size) f.read(reinterpret_cast<char*>(bytes.data()), size);
    if (!f) throw Failure{std::format("cannot read the complete REL file {}", utf8_path(path))};
    if (f.peek() != std::char_traits<char>::eof() || f.bad())
        throw Failure{std::format("{} changed during the read", utf8_path(path))};
    return bytes;
}

// A disc's modules: each <name>.rel.lz (or <name>.rel) in the folder, by name.
std::map<std::string, std::filesystem::path> module_files(const std::string& folder) {
    std::map<std::string, std::filesystem::path> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(native_path(folder), ec)) {
        std::string name = utf8_path(e.path().filename());
        const bool compressed = name.ends_with(".rel.lz");
        if (compressed) name.resize(name.size() - 7);
        else if (name.ends_with(".rel")) name.resize(name.size() - 4);
        else continue;
        if (!e.is_regular_file()) continue;
        if (name.empty()) throw Failure{"a REL file needs a module name before its extension"};
        // Prefer the disc's compressed module when both representations are present.
        if (compressed || !out.contains(name)) out[name] = e.path();
    }
    if (ec) throw Failure{std::format("cannot read the folder {}", folder)};
    if (out.empty()) throw Failure{std::format("{} has no .rel.lz or .rel files", folder)};
    return out;
}

// A module's file, decompressed if it's compressed; `limit`: its first bytes only.
std::vector<uint8_t> module_bytes(const std::filesystem::path& path, uint32_t limit = 0xFFFFFFFFu) {
    std::vector<uint8_t> raw = read_whole(path);
    if (!utf8_path(path).ends_with(".lz")) {
        if (raw.size() > limit) raw.resize(limit);
        return raw;
    }
    auto out = lz11_decompress(raw, limit);
    if (!out) throw Failure{std::format("{}: {}", utf8_path(path), out.error())};
    return std::move(*out);
}

ModuleHead module_head(const std::filesystem::path& path) {
    ModuleHead m;
    std::vector<uint8_t> raw = read_whole(path);
    const bool lz = utf8_path(path).ends_with(".lz");
    m.size = lz ? lz11_size(raw) : static_cast<uint32_t>(raw.size());
    auto first = [&](uint32_t n) {
        if (!lz) return std::vector<uint8_t>(raw.begin(), raw.begin() + std::min<size_t>(n, raw.size()));
        auto out = lz11_decompress(raw, n);
        if (!out) throw Failure{std::format("{}: {}", utf8_path(path), out.error())};
        return std::move(*out);
    };
    m.head = first(0x4C);
    m.head = first(rel_head_size(m.head));
    return m;
}

std::string module_symbol(std::string_view name, uint32_t id) {
    const bool identifier = !name.empty() && name.front() != '_' && name.find("__") == name.npos &&
        std::ranges::all_of(name, [](char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        });
    return identifier ? std::format("kModule_{}", name) : std::format("kModuleById_{}", id);
}

int cmd_lift_rel(const Args& given) {
    Args a = given;
    if (!a.out || !a.module) throw Failure{"lift-rel needs --module <name> (or all) and -o <directory>"};
    if (!a.rel) {
        const auto disc = native_path(a.input).parent_path().parent_path();
        a.rel = utf8_path(qilin::disc_assets(disc) / "rel");
    }
    const auto files = module_files(*a.rel);
    std::vector<std::filesystem::path> inputs = lift_inputs(a);
    for (const auto& [name, path] : files) inputs.push_back(path);
    LiftStamp stamp(a, native_path(*a.out), inputs);
    if (stamp.up_to_date()) {
        std::println("{}: as lifted before, by this lifter from the same files (--stamp {}): nothing to do", *a.out, *a.stamp);
        return 0;
    }
    stamp.begin();
    const bool all = *a.module == "all";
    if (!all && !files.contains(*a.module)) throw Failure{std::format("{} has no module {}", *a.rel, *a.module)};
    std::vector<ModuleHead> heads;
    for (const auto& [name, path] : files) heads.push_back(module_head(path));
    auto layout = Layout::make(heads);
    if (!layout) throw Failure{std::format("{}: {}", *a.rel, layout.error())};

    // main.dol, whose functions the modules call.
    const Dol dol = load_dol(a.input);
    take_plan(a, dol, disc_of(a));  // --plans: the plan qilin lift took for this main.dol
    Cfg main_cfg(dol);
    main_cfg.set_shared_tails(true);  // as qilin lift's
    main_cfg.run();
    const std::vector<PlanRange> plan = a.plan ? load_plan(*a.plan) : std::vector<PlanRange>{};
    auto lifted_in_main = [&](uint32_t start) {
        const PlanRange* best = nullptr;
        for (const PlanRange& r : plan)
            if (start >= r.start && start < r.end && (!best || r.end - r.start < best->end - best->start)) best = &r;
        return !a.plan || (best && best->plan == "lift");
    };
    std::map<uint32_t, CallSummary> main_summaries;
    if (!a.full_sync)
        for (const auto& [start, f] : main_cfg.functions())
            if (lifted_in_main(start)) main_summaries[start] = summarize(lift_input(main_cfg, f));

    // One module, from its file, into its folder; what it lifted, as a line.
    auto lift_module = [&](const std::string& name, const std::filesystem::path& path, size_t index, size_t files_wanted,
                           const std::filesystem::path& dir) {
        const std::vector<uint8_t> file = module_bytes(path);
        const auto header = rel_header(file);
        if (!header) throw Failure{std::format("{}: {}", name, header.error())};
        // Two files with one ID are one module: they must be the same file.
        size_t other_index = 0;
        for (const auto& [other, other_path] : files) {
            const auto& candidate = heads[other_index++];
            if (other != name && candidate.head == heads[index].head && module_bytes(other_path) != file)
                throw Failure{std::format("{} and {} have module ID {} but differ", other, name, header->id)};
        }
        const ModulePlace* place = layout->find(header->id);
        if (!place) throw Failure{"the layout has no place for the module"};
        auto linked = link_module(file, *place, *layout);
        if (!linked) throw Failure{std::format("{}: {}", name, linked.error())};

        // The module as an image from its place to its BSS's end, its sections at their addresses.
        std::vector<uint8_t> image = std::move(linked->image);
        image.resize(place->bss + place->bss_size - place->address, 0);
        std::vector<DolSection> sections;
        for (uint32_t i = 0; i < header->section_count; ++i) {
            const uint32_t d = read_be32(file.data() + header->section_table + 8 * i);
            const uint32_t size = read_be32(file.data() + header->section_table + 8 * i + 4);
            if (!size) continue;
            sections.push_back({(d & 1u) != 0, i, d & ~3u, place->sections[i], size});
        }
        auto module = Dol::assemble(place->address, std::move(image), std::move(sections), linked->entries[0]);
        if (!module) throw Failure{std::format("{}: {}", name, module.error())};
        for (const auto& [at, target] : linked->far_branches) module->far_branches[at] = target;

        Cfg cfg(*module);
        cfg.set_external([&main_cfg](uint32_t target) { return main_cfg.functions().contains(target); });
        // Another module's image: a call there goes through the dispatcher (that module may be built in or not).
        cfg.set_foreign([&layout, place](uint32_t target) {
            for (const ModulePlace& other : layout->modules())
                if (&other != place && target >= other.address && target - other.address < other.size) return true;
            return false;
        });
        for (uint32_t e : {linked->entries[1], linked->entries[2]})
            if (e) cfg.add_entry(e);
        cfg.set_shared_tails(true);
        cfg.run();
        // (As qilin lift says them, in one piece: modules are lifted side by side. Not the calls through tables of
        // functions, which are no fault: nearly every module has one.)
        std::string unread;
        for (const Suspect& s : cfg.unread_switches()) unread += std::format("qilin: {}: function {:08X}: {}\n", name, s.start, s.why);
        if (!unread.empty()) std::print(stderr, "{}", unread);

        std::map<uint32_t, CallSummary> summaries = main_summaries;
        if (!a.full_sync)
            for (const auto& [start, f] : cfg.functions()) summaries[start] = summarize(lift_input(cfg, f));
        const std::map<uint32_t, RegSet> effects = close_over_calls(summaries);
        const auto callee_regs = [&effects](uint32_t callee) {
            const auto it = effects.find(callee);
            return it == effects.end() ? nullptr : &it->second;
        };

        std::filesystem::create_directories(dir);
        auto write = [&dir, &stamp](const std::string& file_name, const std::string& text) {
            const auto output = dir / native_path(file_name);
            stamp.wrote(output, text);
            {
                std::ifstream old(output, std::ios::binary);
                if (old && std::string(std::istreambuf_iterator<char>(old), {}) == text) return;
            }
            write_text_file(output, text);
        };
        std::string decls = std::string(kModuleBanner) + std::format(
            "{}: do not edit, do not commit.\n"
            "// Module {} at {:08X} ({} bytes), BSS at {:08X} ({} bytes).\n"
            "#pragma once\n#include \"functions.hpp\"  // main.dol's\n\nnamespace qilin::gen {{\n",
            cpp_string(name), header->id, place->address, place->size, place->bss, place->bss_size);
        std::string table = std::string(kModuleTableBanner) + std::format("\n#include \"module.hpp\"\n\n"
                                        "namespace qilin::gen {{\nnamespace {{\nconst ::qilin::rt::FunctionEntry kModuleFunctions[] = {{\n");
        const size_t total = cfg.functions().size();
        const size_t chunk_size = (total + files_wanted - 1) / files_wanted;
        std::string chunk, unlifted;
        size_t n = 0, written = 0, lifted = 0, stubs = 0;
        auto flush = [&] {
            write(std::format("{}_lifted_{:03}.cpp", name, written++),
                  std::string(kLiftedRelBanner) + "#include \"module.hpp\"\n\n"
                  "namespace qilin::gen {\nusing namespace ::qilin::rt;\n\n" + chunk + "}  // namespace qilin::gen\n");
            chunk.clear();
        };
        for (const auto& [start, f] : cfg.functions()) {
            decls += std::format("void {}(::qilin::rt::Cpu& c);\n", fn_name(start));
            table += std::format("    {{0x{:08X}u, {}}},\n", start, fn_name(start));
            LiftInput input = lift_input(cfg, f);
            input.paired_vectors = !a.no_ps_vectors;
            input.callee_regs = callee_regs;
            const Lifted l = lift(input);
            if (l.ok) {
                chunk += l.code + "\n";
                ++lifted;
            } else {
                chunk += std::format("void {}(Cpu& c) {{ c.hooks->trap(c, 0x{:08X}u, \"not lifted: {} at {:08X}\"); }}\n\n",
                                     fn_name(start), start, l.why, l.why_at);
                unlifted += std::format("{:08X} {} at {:08X}\n", start, l.why, l.why_at);
                ++stubs;
            }
            if (++n % chunk_size == 0) flush();
        }
        while (written < files_wanted) flush();
        remove_old_chunks(dir, name + "_lifted_", written, kLiftedRelBanner);
        decls += "}  // namespace qilin::gen\n";
        table += std::format("}};\n}}  // namespace\nextern const ::qilin::rt::ModuleEntry {} = {{{}u, {}, \"{}\", kModuleFunctions, {}u}};\n"
                             "}}  // namespace qilin::gen\n",
                             module_symbol(name, header->id), header->id, cpp_string(name), sha256_hex(file), n);
        write("module.hpp", decls);
        write(name + "_table.cpp", table);
        write("unlifted.txt", unlifted);
        return std::format("{}: module {} at {:08X}, {} functions: {} lifted, {} stubs; {} files", name, header->id, place->address, n, lifted,
                           stubs, written + 2);
    };

    const std::filesystem::path out = native_path(*a.out);
    if (!all) {
        size_t index = 0;
        for (const auto& [name, path] : files) {
            if (name == *a.module) {
                std::println("{}", lift_module(name, path, index, a.files ? a.files : 1, out));
                break;
            }
            ++index;
        }
        stamp.finish();
        return 0;
    }
    // Every module, each into a folder of its own named after it, side by side; a file that is a
    // copy of another (Wii Party's mg408 is mg215, and eight more: one module ID, one place) once,
    // as CMakeLists.txt does. modules.cpp lists them for the runtime (qilin::gen::kModules).
    struct Job {
        std::string name;
        std::filesystem::path path;
        size_t index;
    };
    std::vector<Job> jobs;
    std::set<uint32_t> seen;
    size_t index = 0;
    for (const auto& [name, path] : files) {
        // Layout checked the headers. Each selected module checks that its aliases' decoded payloads agree.
        const uint32_t id = read_be32(heads[index].head.data());
        if (seen.insert(id).second) jobs.push_back({name, path, index});
        ++index;
    }
    std::vector<std::string> lines(jobs.size());
    std::atomic<size_t> next{0};
    std::mutex failed_lock;
    std::exception_ptr failed;
    auto worker = [&] {
        for (size_t j; (j = next.fetch_add(1)) < jobs.size();) {
            try {
                // (The files: about 1.5 MB of compressed module each, as CMakeLists.txt's.)
                const size_t wanted = a.files ? a.files : std::filesystem::file_size(jobs[j].path) < 65536 ? 1 : 8;
                lines[j] = lift_module(jobs[j].name, jobs[j].path, jobs[j].index, wanted, out / native_path(jobs[j].name));
            } catch (...) {
                const std::lock_guard hold(failed_lock);
                if (!failed) failed = std::current_exception();
                next = jobs.size();
            }
        }
    };
    {
        // (std::thread, joined here: the Intel Macs' Apple Clang has no std::jthread.)
        std::vector<std::thread> pool;
        const size_t workers = std::min(jobs.size(), static_cast<size_t>(std::max(1u, std::thread::hardware_concurrency())));
        pool.reserve(workers);
        for (size_t t = 0; t < workers; ++t) {
            try {
                pool.emplace_back(worker);
            } catch (const std::system_error&) {
                worker();
                break;
            }
        }
        for (std::thread& t : pool) t.join();
    }
    if (failed) std::rethrow_exception(failed);
    std::string decls, list;
    for (const Job& j : jobs) {
        const std::string symbol = module_symbol(j.name, read_be32(heads[j.index].head.data()));
        decls += std::format("extern const ::qilin::rt::ModuleEntry {};\n", symbol);
        list += std::format("    &{},\n", symbol);
    }
    const std::string modules = "// Generated by qilin lift-rel --module all: the modules built into the program.\n#include \"qilin/rt/system.hpp\"\n\n"
                                "namespace qilin::gen {\n" + decls + "extern const ::qilin::rt::ModuleEntry* const kModules[] = {\n" + list +
                                "    nullptr,\n};\n}  // namespace qilin::gen\n";
    stamp.wrote(out / "modules.cpp", modules);
    {
        std::ifstream old(out / "modules.cpp", std::ios::binary);
        if (!old || std::string(std::istreambuf_iterator<char>(old), {}) != modules) {
            write_text_file(out / "modules.cpp", modules);
        }
    }
    // A module's folder that an earlier lift wrote and this one didn't (a module that is now known to be
    // a copy of another, or is gone from the folder): its files would be compiled and linked again.
    {
        std::set<std::string> lifted;
        for (const Job& j : jobs) lifted.insert(j.name);
        std::vector<std::filesystem::path> obsolete;
        for (const auto& entry : std::filesystem::directory_iterator(out)) {
            const std::filesystem::path folder = entry.path();
            std::error_code ec;
            if (!entry.is_directory(ec) || entry.is_symlink(ec) || lifted.contains(utf8_path(folder.filename()))) continue;
            if (!written_by_lifter(folder / "module.hpp", kModuleBanner)) continue;
            for (const auto& file : std::filesystem::directory_iterator(folder)) {
                const std::string name = utf8_path(file.path().filename());
                if (name == "unlifted.txt" || written_by_lifter(file.path(), kLiftedRelBanner) ||
                    written_by_lifter(file.path(), kModuleBanner) || written_by_lifter(file.path(), kModuleTableBanner))
                    obsolete.push_back(file.path());
            }
            obsolete.push_back(folder);  // (removed if nothing else is in it)
        }
        for (const auto& path : obsolete) {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    }
    stamp.finish();
    for (const std::string& line : lines) std::println("{}", line);
    std::println("{} modules ({} files, {} copies of another)", jobs.size(), files.size(), files.size() - jobs.size());
    return 0;
}

// The launcher's contract (identify.hpp): JSON whatever happens, and only
// exit codes 0, 3 and 2.
int cmd_identify(int argc, char** argv) {
    std::optional<std::string> path, build;
    bool json = false;
    std::string problem;
    for (int i = 2; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--json") json = true;
        else if (a == "--build" && i + 1 < argc) build = argv[++i];
        else if (!a.starts_with("-") && !path) path = std::string(a);
        else problem = std::format("identify: unexpected argument {}", a);
    }
    if (!path) problem = "identify takes one folder";
    Identity id;
    if (!problem.empty()) {
        id.message = problem;
    } else {
        try {
            id = identify(native_path(*path), build.value_or(""));
        } catch (const std::exception& e) {
            id = Identity{};
            id.message = std::format("The recompiler failed: {}.", e.what());
        }
    }
    // Without --json (a person at a terminal, not the launcher): the answer in words, with the same
    // exit code. It said only "identify needs --json" before, whatever the disc.
    if (!json) {
        std::FILE* to = stdout;  // (the answer, whichever it is: the exit code tells which)
        if (id.ok && !id.title.empty())
            std::println(to, "{} ({} revision {}{})", id.title, id.id, id.version, id.checked ? ", a supported build" : ", not checked");
        std::println(to, "{}", id.message);
        std::fflush(to);
        return id.code;
    }
    std::print("{}", to_json(id));
    std::fflush(stdout);
    return id.code;
}

// The launcher's contract (extract.hpp): exit 0 extracted, 4 needs Dolphin, 2 anything else;
// one line on standard output when it worked, on standard error when it didn't.
int cmd_extract(int argc, char** argv) {
    std::optional<std::string> image, out;
    for (int i = 2; i < argc; ++i) {
        const std::string_view a = argv[i];
        if ((a == "--out" || a == "-o") && i + 1 < argc) {
            out = argv[++i];
        } else if (!a.starts_with("-") && !image) {
            image = std::string(a);
        } else {
            std::println(stderr, "qilin extract: unexpected argument {}", a);
            return 2;
        }
    }
    if (!image || !out) {
        std::println(stderr, "usage: qilin extract <image> --out <folder>");
        return 2;
    }
    Extracted result;
    try {
        result = extract_image(native_path(*image), native_path(*out));
    } catch (const std::exception& e) {
        result = Extracted{2, std::format("The recompiler failed: {}.", e.what())};
    }
    std::println(result.code == 0 ? stdout : stderr, "{}", result.message);
    std::fflush(stdout);
    return result.code;
}

}  // namespace

int main(int argc, char** argv) {
    // Windows: the arguments in UTF-8 from the UTF-16 command line, not the
    // ANSI code page (a folder named in Japanese, or one with accents on a Japanese system).
    // A name Windows can't give in UTF-8 (an unpaired surrogate) is said in the commands' own
    // way, identify's JSON and exit 2, rather than ending the program unexplained.
    std::optional<qilin::CommandLine> command_line;
    try {
        command_line.emplace(argc, argv);
    } catch (const std::exception& e) {
        const std::string why = std::format("The command line can't be read ({}): rename the file or folder, whose name has "
                                            "characters Windows can't pass on, and try again.", e.what());
        if (argc >= 2 && std::string_view(argv[1]) == "identify") {
            qilin::Identity id;
            id.message = why;
            std::print("{}", qilin::to_json(id));
        } else {
            std::println(stderr, "qilin: {}", why);
        }
        return 2;
    }
    argc = command_line->count();
    argv = command_line->values();
    if (argc >= 2 && std::string_view(argv[1]) == "identify") return cmd_identify(argc, argv);
    if (argc >= 2 && std::string_view(argv[1]) == "extract") return cmd_extract(argc, argv);
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::println("qilin " QILIN_VERSION);
        return 0;
    }
    if (argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
        usage();
        return 0;  // (asked for: not an error)
    }
    // A command that isn't one is named, not only answered with the usage (a typo looked like a
    // missing argument).
    static constexpr std::string_view kCommands[] = {"info", "insns", "disasm", "profile", "cfg", "coverage", "suspects", "lift", "lift-rel", "sdk"};
    if (argc >= 2 && std::ranges::find(kCommands, std::string_view(argv[1])) == std::end(kCommands)) {
        std::println(stderr, "qilin: unknown command '{}'", argv[1]);
        return usage();
    }
    if (argc < 3) return usage();
    try {
        const Args a = parse_args(std::span(argv, static_cast<size_t>(argc)));
        if (a.command == "info") return cmd_info(a);
        if (a.command == "insns") return cmd_insns(a);
        if (a.command == "disasm") return cmd_disasm(a);
        if (a.command == "profile") return cmd_profile(a);
        if (a.command == "cfg") return cmd_cfg(a);
        if (a.command == "coverage") return cmd_coverage(a);
        if (a.command == "suspects") return cmd_suspects(a);
        if (a.command == "lift") return cmd_lift(a);
        if (a.command == "lift-rel") return cmd_lift_rel(a);
        if (a.command == "sdk") return cmd_sdk(a);
        return usage();
    } catch (const Failure& f) {
        std::println(stderr, "qilin: {}", f.message);
        return 1;
    } catch (const std::exception& e) {
        std::println(stderr, "qilin: internal error: {}", e.what());
        return 1;
    }
}

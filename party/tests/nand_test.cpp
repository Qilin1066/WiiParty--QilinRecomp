// Real NAND replacements over synthetic guest memory and a temporary save tree.
#include "boot.hpp"
#include "os.hpp"
#include "priority.hpp"
#include "threads.hpp"
#include "save_history.hpp"
#include "mii_db.hpp"
#include "sdk.hpp"
#include "held_save_cases.hpp"
#include "../../recomp/tests/deep_folder.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include "qilin/rt/file.hpp"
#if !defined(_WIN32)
#include <sys/resource.h>
#include <csignal>
#endif

namespace rt = qilin::rt;
namespace fs = std::filesystem;
namespace {
// (A name joined to it with Windows' own separators: a \\?\C:\... folder takes no '/'.)
struct DataFolder : fs::path {
    using fs::path::path;
    using fs::path::operator=;
    friend fs::path operator/(const DataFolder& folder, const fs::path& name) { return (static_cast<const fs::path&>(folder) / name).make_preferred(); }
};
DataFolder folder;
std::vector<std::function<void(rt::Cpu&)>> pending;
unsigned callbacks = 0;
uint32_t last_callback_result = 0;
uint64_t waited = 0;  // the ticks io_wait was asked for
// NAND_TEST_THREAD=1: the closes on the save thread, as in the game (CTest runs both ways).
bool threaded() {
    static const bool on = std::getenv("NAND_TEST_THREAD") != nullptr;
    return on;
}
std::function<void()> poll_saves;  // nand.cpp's timer source: posts what the save thread finished
unsigned slept = 0;                // how many times a caller slept until the save thread answered
}
namespace qilin::host {
fs::path user_folder() { return folder; }
}
namespace party {
void post_interrupt(std::function<void(rt::Cpu&)> fn) { pending.push_back(std::move(fn)); }
void guest_callback(rt::Cpu&, uint32_t, uint32_t result, uint32_t) { ++callbacks; last_callback_result = result; }
void io_wait(rt::Cpu&, uint64_t ticks) { waited += ticks; }
bool replay() { return !threaded(); }
void add_timer_source(std::function<void()> poll, std::function<uint64_t()>, bool) { poll_saves = std::move(poll); }
void wake_idle() {}
uint64_t now_ticks = 0;  // the guest's clock, moved by the test
uint64_t time_base() { return now_ticks; }
bool guest_can_wait() { return threaded(); }
void wait_on(rt::Cpu& c, uint32_t) {  // the scheduler with every thread asleep: what is due, delivered
    ++slept;
    const size_t before = pending.size();
    while (pending.size() == before) {
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        poll_saves();
    }
    for (size_t i = before; i < pending.size(); ++i) pending[i](c);
    pending.resize(before);
}
void wake_all(rt::Cpu&, uint32_t) {}
bool set_this_thread_priority(Priority) { return true; }
}
int main(int argc, char** argv) {
    // A data folder named outside the system's code page (Japanese, accents),
    // as a player's own %LOCALAPPDATA% can be: every save goes through it.
    folder = fs::temp_directory_path() / u8"wiiparty-nand-セーブ-Ærøskøbing-";
    folder += std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(std::random_device{}());
    // Or one very deep in others, named as the launcher names such a folder on Windows (\\?\C:\...).
    std::optional<deep::Folder> far_down;
    if (argc > 1 && std::strcmp(argv[1], "deep") == 0) folder = far_down.emplace("nand-test").path / u8"セーブ";
    // The shared Mii database in the test's own folder (<PARTY_SAVE_DIR>/miis), not beside it.
#if defined(_WIN32)
    _wputenv_s(L"PARTY_SAVE_DIR", folder.c_str());
#else
    setenv("PARTY_SAVE_DIR", folder.c_str(), 1);
#endif
    rt::init({{}, {}});
    // The tests' game is Wii Party (home 53555045); every NAND function at a
    // made-up address (the test calls them by name), whether or not it links it.
    party::set_symbol_lookup([](std::string_view) { return 0x80000004u; });
    auto cpu = rt::new_cpu();
    constexpr uint32_t path = 0x80100000, info = path + 0x100, buffer = path + 0x200, result = path + 0x300, block = path + 0x400;
    int failures = 0;
    const auto check = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok" : "FAIL", what);
        if (!ok) ++failures;
    };
    // With the save thread: an asynchronous call returns before its work is done, which the checks
    // then wait for (any call that reads the disk waits for it: NANDGetType), and its answer is posted.
    const auto settle = [&] {
        if (!threaded() || !poll_saves) return;
        constexpr uint32_t root = 0x80700000;
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(root)), "/");
        rt::Cpu other = cpu;
        other.r[3] = root, other.r[4] = root + 0x10;
        for (const auto& replacement : party::nand_replacements())
            if (std::strcmp("NANDGetType", replacement.name) == 0) replacement.fn(other);
        poll_saves();
    };
    const auto call = [&](const char* name, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0,
                          uint32_t e = 0, uint32_t f = 0, uint32_t g = 0) {
        cpu.r[3] = a; cpu.r[4] = b; cpu.r[5] = c; cpu.r[6] = d; cpu.r[7] = e; cpu.r[8] = f; cpu.r[9] = g;
        for (const auto& replacement : party::nand_replacements())
            if (std::strcmp(name, replacement.name) == 0) {
                replacement.fn(cpu);
                const auto answer = int32_t(cpu.r[3]);
                settle();
                return answer;
            }
        std::fprintf(stderr, "unknown test replacement: %s\n", name);
        ++failures;
        return int32_t(-999);
    };
    check(call("NANDInit") == 0, "NAND starts in temporary tree");
    // Whether a save would fit: by the disk's free space. One block fits; 0xFFFFFFFF blocks (64 TiB)
    // doesn't, and is said so (NAND_CHECK_HOME_INSSPACE and SYS_INSSPACE) rather than "fits" (as it was, whatever the disk).
    rt::poke32(result, 0xEEEEEEEEu);
    check(call("NANDCheck", 1, 1, result) == 0 && rt::peek32(result) == 0, "a save the disk can hold fits");
    check(call("NANDCheck", 0xFFFFFFFFu, 1, result) == 0 && rt::peek32(result) == 5, "one the disk can't hold doesn't");
    rt::poke32(result, 0xEEEEEEEEu);
    check(call("NANDCheckAsync", 0xFFFFFFFFu, 1, result, 123, block) == 0 && rt::peek32(result) == 5, "nor asked asynchronously");
    pending.clear();
    rt::poke32(buffer, 0x12345678u);
    check(call("ESP_SeekContentFile", 1, 0, 0) == -1017 && call("ESP_ReadContentFile", 1, buffer, 32) == -1017 &&
              rt::peek32(buffer) == 0x12345678u, "ESP content calls report the missing IOS service and leave the buffer alone");
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "save.dat");
    check(call("NANDCreate", path) == 0 && call("NANDCreate", path) == -6, "create and duplicate");
#if defined(_WIN32)
    {
        constexpr uint32_t held_path = 0x80140000, held_info = held_path + 0x100, held_dir = held_path + 0x180, held_buffer = held_path + 0x200;
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(held_path)), "held.bin");
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(held_dir)), "/tmp");
        held_cases::Game game;
        game.create = [&] { return call("NANDCreate", held_path); };
        game.type = [&] { return call("NANDGetType", held_path, held_buffer); };
        game.remove = [&] { return call("NANDDelete", held_path); };
        game.move = [&] { return call("NANDMove", held_path, held_dir); };
        game.close = [&] { return call("NANDClose", held_info); };
        game.open = [&](uint32_t mode) { return call("NANDOpen", held_path, held_info, mode); };
        game.safe_open = [&] {
            const int32_t started = call("NANDPrivateSafeOpenAsync", held_path, held_info, 3, held_buffer, 32, 123, block);
            if (started != 0) return started;
            const auto due = std::exchange(pending, {});
            for (const auto& fn : due) fn(cpu);
            return static_cast<int32_t>(last_callback_result);
        };
        game.read = [&](uint32_t size) {
            const int32_t got = call("NANDRead", held_info, held_buffer, size);
            return got > 0 ? std::string(reinterpret_cast<const char*>(rt::guest_ptr(held_buffer)), static_cast<size_t>(got)) : std::string();
        };
        game.write = [&](const std::string& bytes) {
            std::memcpy(rt::guest_ptr(held_buffer), bytes.data(), bytes.size());
            return call("NANDWrite", held_info, held_buffer, static_cast<uint32_t>(bytes.size()));
        };
        held_cases::run(game, folder / "nand", check);
        callbacks = 0;
    }
#endif
    check(call("NANDOpen", path, info, 0) == -8 && call("NANDOpen", path, info, 4) == -8, "invalid open modes rejected");
    // A name a host would read as a separator or a drive never reaches the host's folders.
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(buffer)), "..\\..\\outside.dat");
    check(call("NANDCreate", buffer) == -8 && call("NANDOpen", buffer, info, 1) == -8 && call("NANDDelete", buffer) == -8,
          "a path with a backslash is invalid");
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(buffer)), "C:outside.dat");
    check(call("NANDCreate", buffer) == -8 && call("NANDGetType", buffer, result) == -8 && call("NANDChangeDir", buffer) == -8,
          "a path with a colon is invalid");
    // Names Windows reads as a device, or with a trailing dot or space it drops, never reach the host.
    for (const char* odd : {"CON", "aux.dat", "nul.txt", "COM1", "lpt9.bin", "save.", "save "}) {
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(buffer)), odd);
        check(call("NANDCreate", buffer) == -8 && call("NANDOpen", buffer, info, 1) == -8, odd);
    }
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(buffer)), "console.dat");
    check(call("NANDCreate", buffer) == 0 && call("NANDDelete", buffer) == 0, "a name merely starting like a device is fine");
    check(call("NANDOpen", path, info, 3) == 0, "read-write open");
    rt::poke32(result, 0xEEEEEEEE);
    check(call("NANDGetLength", info, result) == 0 && rt::peek32(result) == 0, "the open descriptor is usable");
    check(call("NANDRead", info, 0, 0) == 0 && call("NANDWrite", info, 0, 0) == 0,
          "zero-byte transfers do not touch a guest buffer");
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(buffer)), "/");
    check(call("NANDDelete", buffer) == -8 && fs::is_directory(folder / "nand"), "NAND deletion protects the root directory");
    std::memcpy(rt::guest_ptr(buffer), "old-save", 8);
    waited = 0;
    check(call("NANDWrite", info, buffer, 8) == 8, "write original save");
    // The writing thread waits as the console's flash takes (a millisecond and more), so the game's
    // other threads run meanwhile; nothing written, no wait.
    check(waited >= party::kTimerHz / 1000 && waited < party::kTimerHz / 100, "a write waits a millisecond or so");
    {
        const uint64_t small = waited;
        waited = 0;
        check(call("NANDWrite", info, 0, 0) == 0 && waited == 0, "an empty write doesn't wait");
        // A save's size (80 KB, as Wii Party's) in a file of its own: tens of milliseconds.
        constexpr uint32_t big_path = 0x80300000, big_info = big_path + 0x100, big_data = 0x80400000;
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(big_path)), "big.dat");
        std::memset(rt::guest_ptr(big_data), 0x5A, 0x14000);
        check(call("NANDCreate", big_path) == 0 && call("NANDOpen", big_path, big_info, 2) == 0 &&
                  call("NANDWrite", big_info, big_data, 0x14000) == 0x14000 && waited > small * 10 &&
                  waited < party::kTimerHz / 10,
              "a save's 80 KB waits tens of milliseconds");
        check(call("NANDClose", big_info) == 0 && call("NANDDelete", big_path) == 0, "and its file goes");
    }
    check(call("NANDSeek", info, 3, 0) == 3 && call("NANDGetLength", info, result) == 0 && rt::peek32(result) == 8,
          "length query reads correct length");
    check(call("NANDSeek", info, 0, 1) == 3, "length query preserves position");
    check(call("NANDSeek", info, 0, 7) == -8, "invalid seek origin rejected");
    // Outside the file: refused, as the console's file system does, and the position kept.
    check(call("NANDSeek", info, 9, 0) == -8 && call("NANDSeek", info, 1, 2) == -8 && call("NANDSeek", info, uint32_t(-4), 1) == -8,
          "a seek past the end or before the start is refused");
    check(call("NANDSeek", info, 0, 1) == 3, "and the position stays");
    check(call("NANDSeek", info, 0, 2) == 8 && call("NANDSeek", info, uint32_t(-2), 1) == 6, "the end itself, and back from there");
    check(call("NANDSeek", info, 3, 0) == 3, "back to where it was");
    // A read, then a write with no seek between: the write goes where the read stopped.
    check(call("NANDSeek", info, 0, 0) == 0 && call("NANDRead", info, buffer + 16, 3) == 3, "read the first three bytes");
    std::memcpy(rt::guest_ptr(buffer + 16), "X", 1);
    const auto now_reads = [&](const char* want) {
        return call("NANDSeek", info, 0, 0) == 0 && call("NANDRead", info, buffer + 32, 8) == 8 &&
               std::memcmp(rt::guest_ptr(buffer + 32), want, 8) == 0;
    };
    check(call("NANDWrite", info, buffer + 16, 1) == 1 && now_reads("oldXsave"), "a write after a read lands where the read ended");
    std::memcpy(rt::guest_ptr(buffer + 16), "-", 1);
    check(call("NANDSeek", info, 3, 0) == 3 && call("NANDWrite", info, buffer + 16, 1) == 1 && now_reads("old-save"), "and put back");
    check(call("NANDClose", info) == 0 && rt::peek32(info) == 0xFFFFFFFFu, "close invalidates descriptor");
    check(call("NANDClose", info) == -8 && call("NANDRead", info, buffer, 1) == -8 &&
              call("NANDSeek", info, 0, 0) == -8 && call("NANDGetLength", info, result) == -8,
          "operations on a closed descriptor report INVALID");
    {
        // The new file was empty when first written: no copy of nothing in the history (it took one
        // of the five places and restoring it wiped the save).
        size_t copies = 0;
        for (const auto& b : party::save_backups(folder)) copies += b.label.find("save.dat") != std::string::npos;
        check(copies == 0, "a new file's first write keeps no empty copy in the history");
    }
    const size_t backups = party::save_backups(folder).size();
    check(call("NANDOpen", path, info, 1) == 0, "read-only open");
    check(call("NANDWrite", info, buffer, 8) == -1, "a write of a file opened for reading is refused (ACCESS)");
    check(party::save_backups(folder).size() == backups, "and takes no history copy");
    check(call("NANDClose", info) == 0, "the refused write leaves the close OK");
    check(call("NANDOpen", path, info, 2) == 0 && call("NANDRead", info, buffer + 16, 3) == -1 && call("NANDClose", info) == 0,
          "a read of a file opened for writing is refused (ACCESS)");
    const auto saved = folder / "nand/title/00010000/53555045/data/save.dat";
    const auto content = [&] { std::ifstream file(saved, std::ios::binary); return std::string(std::istreambuf_iterator<char>(file), {}); };
    check(content() == "old-save", "failed write leaves save intact");
    check(call("NANDPrivateSafeOpenAsync", path, info, 3, buffer, 32, 123, block) == 0 && callbacks == 0 && pending.size() == 1,
          "safe open queues rather than invokes callback");
    for (auto& fn : pending) fn(cpu);
    pending.clear();
    std::memcpy(rt::guest_ptr(buffer), "new-save", 8);
    check(call("NANDWrite", info, buffer, 8) == 8 && content() == "old-save", "safe write keeps old save until close");
    check(call("NANDSafeCloseAsync", info, 123, block) == 0 && content() == "new-save", "safe close commits complete replacement");
    check(fs::is_empty(folder / "nand/tmp"), "successful safe save leaves no temporary copies");
    check(party::take_save_warning().empty(), "a save that is written leaves nothing to tell the player");
    // One home for every region (nand.cpp's one_home): the European, Japanese and Korean title folders
    // of the game are the USA one's; another game's is its own.
    for (const char* other : {"/title/00010000/53555050/data/save.dat", "/title/00010000/5355504a/data/save.dat",
                              "/title/00010000/5355504b/data/save.dat"}) {
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), other);
        check(call("NANDOpen", path, info, 1) == 0 && call("NANDRead", info, buffer + 16, 8) == 8 &&
                  std::memcmp(rt::guest_ptr(buffer + 16), "new-save", 8) == 0 && call("NANDClose", info) == 0,
              "another region's title folder is the same save");
    }
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/title/00010000/52535045/data/save.dat");
    check(call("NANDOpen", path, info, 1) == -12, "another game's title folder is its own");
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "save.dat");
    check(call("NANDOpen", path, info, 1) == 0 && call("NANDRead", info, buffer, 32) == 8 &&
          std::memcmp(rt::guest_ptr(buffer), "new-save", 8) == 0, "short read at EOF returns bytes, not an error");
    call("NANDClose", info);
#if !defined(_WIN32)
    // Simulate a full/limited filesystem after a safe copy has been opened.
    // A later successful close must not commit a partially written copy.
    check(call("NANDPrivateSafeOpenAsync", path, info, 3, buffer, 32, 123, block) == 0, "safe open before injected write error");
    struct rlimit previous{};
    if (getrlimit(RLIMIT_FSIZE, &previous) == 0) {
        auto limited = previous; limited.rlim_cur = 8;
        const auto signal_before = std::signal(SIGXFSZ, SIG_IGN);
        if (setrlimit(RLIMIT_FSIZE, &limited) == 0) {
            std::memset(rt::guest_ptr(buffer), 'x', 16);
            const auto result_write = call("NANDWrite", info, buffer, 16);
            setrlimit(RLIMIT_FSIZE, &previous);
            check(result_write == -1, "failed flush reports write failure");
            check(call("NANDSafeCloseAsync", info, 123, block) == 0, "async close queues failed result");
            check(content() == "new-save", "failed safe write never replaces last complete save");
            for (auto& fn : pending) fn(cpu);
            pending.clear();
            check(int32_t(last_callback_result) == -1, "failed safe close reaches its callback");
            {
                const std::string said = party::take_save_warning();
                check(said.find("save.dat") != std::string::npos && said.find("disk space") != std::string::npos,
                      "a failed write is told to the player, naming the save and what to do");
                check(party::take_save_warning().empty(), "and told once");
            }
        } else { call("NANDClose", info); }
        std::signal(SIGXFSZ, signal_before);
    } else { call("NANDClose", info); }
#endif
    // A history-storage failure must preserve the last complete save too.
    check(call("NANDPrivateSafeOpenAsync", path, info, 3, buffer, 32, 123, block) == 0, "safe open before blocked backup");
    std::memcpy(rt::guest_ptr(buffer), "bad-save", 8);
    check(call("NANDWrite", info, buffer, 8) == 8, "replacement staged before history failure");
    fs::rename(folder / "save-backups", folder / "saved-history");
    { std::ofstream obstruction(folder / "save-backups"); obstruction << "blocked"; }
    call("NANDSafeCloseAsync", info, 123, block);
    for (auto& fn : pending) fn(cpu);
    pending.clear();
    check(int32_t(last_callback_result) == -1 && content() == "new-save", "backup failure aborts save replacement");
    check(party::take_save_warning().find("save.dat") != std::string::npos, "a save that can't be swapped in is told to the player");
    fs::remove(folder / "save-backups"); fs::rename(folder / "saved-history", folder / "save-backups");
    // Descriptor limit, followed by reuse of a released slot.
    for (uint32_t i = 0; i < 15; ++i) check(call("NANDOpen", path, info + i * 4, 1) == 0, "open within descriptor limit");
    check(call("NANDOpen", path, info + 60, 1) == -10, "sixteenth open reports descriptor limit");
    for (uint32_t i = 0; i < 15; ++i) call("NANDClose", info + i * 4);
    check(call("NANDOpen", path, info, 1) == 0, "released descriptor is reusable");
    call("NANDClose", info);
    {
        // A NANDFileInfo opened again while still open: the SDK writes the new descriptor over the old
        // one, which stays open out of reach. A safe write left so is never swapped in, and its copy goes.
        check(call("NANDPrivateSafeOpenAsync", path, info, 3, buffer, 32, 123, block) == 0, "a safe open");
        for (auto& fn : pending) fn(cpu);
        pending.clear();
        const uint32_t safe_fd = rt::peek32(info);
        std::memcpy(rt::guest_ptr(buffer), "lost-sav", 8);
        check(call("NANDWrite", info, buffer, 8) == 8, "written to");
        check(call("NANDOpen", path, info, 3) == 0 && rt::peek32(info) != safe_fd, "the same file info opened again: a new descriptor");
        check(content() == "new-save" && fs::is_empty(folder / "nand/tmp"), "the safe write left open is never swapped in");
        check(call("NANDRead", info, buffer, 8) == 8 && std::memcmp(rt::guest_ptr(buffer), "new-save", 8) == 0 &&
                  call("NANDClose", info) == 0, "the new descriptor reads and closes");
        // A plain open left so doesn't hold the save open: a safe save onto it still swaps in (Windows
        // refuses a rename onto an open file).
        check(call("NANDOpen", path, info, 1) == 0, "a plain open");
        const uint32_t plain_fd = rt::peek32(info);
        // An open that fails writes nothing to the info: the descriptor it holds stays its own.
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(buffer)), "missing.dat");
        check(call("NANDOpen", buffer, info, 1) == -12 && rt::peek32(info) == plain_fd &&
                  call("NANDGetLength", info, result) == 0 && rt::peek32(result) == 8,
              "a failed open again leaves the info's descriptor open and usable");
        check(call("NANDOpen", path, info, 1) == 0 && rt::peek32(info) != plain_fd && call("NANDClose", info) == 0,
              "a plain open opened again");
        check(call("NANDPrivateSafeOpenAsync", path, info, 3, buffer, 32, 123, block) == 0, "a safe open after it");
        for (auto& fn : pending) fn(cpu);
        pending.clear();
        std::memcpy(rt::guest_ptr(buffer), "re-saved", 8);
        check(call("NANDWrite", info, buffer, 8) == 8 && call("NANDSafeCloseAsync", info, 123, block) == 0, "written");
        for (auto& fn : pending) fn(cpu);
        pending.clear();
        check(last_callback_result == 0 && content() == "re-saved", "and swapped in");
        // The two left open keep their places among the 15.
        for (uint32_t i = 0; i < 13; ++i) check(call("NANDOpen", path, info + i * 4, 1) == 0, "open beside those left open");
        check(call("NANDOpen", path, info + 52, 1) == -10, "the fourteenth reports the descriptor limit");
        for (uint32_t i = 0; i < 13; ++i) call("NANDClose", info + i * 4);
    }
    {
        // A save deleted goes to the save history first (a game that deletes it and makes it again).
        const size_t before = party::save_backups(folder).size();
        check(call("NANDDelete", path) == 0 && !fs::exists(saved), "a save deleted");
        bool kept = false;
        for (const auto& backup : party::save_backups(folder)) kept |= [&] {
            std::ifstream in(backup.file, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {}) == "re-saved";
        }();
        check(party::save_backups(folder).size() == before + 1 && kept, "is in the save history");
    }

    // Directories, as the save code and the Mii library make them.
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/shared2/test2");
    check(call("NANDPrivateCreateDir", path, 0x3F, 0) == 0 && call("NANDPrivateCreateDir", path, 0x3F, 0) == -6,
          "directory made once, then it exists");
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/shared2/none/deeper");
    check(call("NANDPrivateCreateDir", path, 0x3F, 0) == -12, "directory needs its parent");
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/shared2/test2/x");
    const unsigned before = callbacks;
    check(call("NANDPrivateCreateDirAsync", path, 0x3F, 0, 0x80001234u, block) == 0 && pending.size() == 1, "async directory queued");
    for (auto& fn : pending) fn(cpu);
    pending.clear();
    check(callbacks == before + 1 && last_callback_result == 0 && fs::is_directory(folder / "nand/shared2/test2/x"),
          "async directory made, callback with OK");
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/title/00010000/53555045/data");
    check(call("NANDGetHomeDir", buffer) == 0 && std::strcmp(reinterpret_cast<const char*>(rt::guest_ptr(buffer)),
                                                              reinterpret_cast<const char*>(rt::guest_ptr(path))) == 0,
          "home directory from the game's ID");

    // A save banner: its mark, flags and two lines; an empty line is a space.
    constexpr uint32_t banner = 0x80200000u, title = banner + 0x10000, empty = title + 0x100;
    std::memset(rt::guest_ptr(banner), 0xAA, 0xF0A0);
    for (uint32_t i = 0; i < 3; ++i) rt::poke16(title + 2 * i, uint16_t(u"Wii"[i]));
    rt::poke16(title + 6, 0);
    rt::poke16(empty, 0);
    call("NANDInitBanner", banner, 0x10, title, empty);
    check(rt::peek32(banner) == 0x5749424Eu && rt::peek32(banner + 4) == 0x10 && rt::peek16(banner + 0x20) == 'W' &&
              rt::peek16(banner + 0x24) == 'i' && rt::peek16(banner + 0x26) == 0 && rt::peek16(banner + 0x60) == ' ' &&
              rt::peek16(banner + 0x62) == 0 && rt::peek32(banner + 0xF09C) == 0,
          "NANDInitBanner fills the banner");

    // The Mii database: NANDInit made the shared one, with the starter Miis, and copied it into the flash.
    std::vector<uint8_t> db, shared_db;
    std::string why;
    check(party::mii::read_all(folder / "nand/shared2/menu/FaceLib/RFL_DB.dat", db) && party::mii::valid_database(db, why) &&
              party::mii::count_miis(db) == 8 && party::mii::read_all(folder / "miis/database/RFL_DB.dat", shared_db) &&
              shared_db == db,
          "a valid Mii database with the starter Miis is made at start, shared, and copied into the flash");

    // Importing a player's database: a damaged one is refused, a good one
    // replaces it (the one before kept in the save history), and the dropped
    // file is renamed so it isn't imported again.
    namespace mii = party::mii;
    std::vector<std::string> said;
    const auto log = [&](const std::string& line) { said.push_back(line); };
    const fs::path nand = folder / "nand", drop = folder / "RFL_DB.dat", shared = folder / "miis";
    std::vector<uint8_t> mine = mii::empty_database();
    for (int k = 0; k < 8; ++k) mine[4 + 0x4A * 2 + 0x18 + k] = uint8_t(0x80 + k);  // a Mii in slot 2
    mii::seal(mine);
    std::vector<uint8_t> broken = mine;
    broken[100] ^= 1;
    check(mii::write_all(drop, broken), "damaged database dropped");
    mii::prepare(nand, folder, shared, log);
    check(fs::exists(drop) && !said.empty() && said.back().find("checksum") != std::string::npos &&
              mii::read_all(mii::database_file(nand), db) && mii::count_miis(db) == 8,
          "a damaged database is refused and the starter Miis stay");
    check(mii::write_all(drop, mine), "good database dropped");
    mii::prepare(nand, folder, shared, log);
    check(!fs::exists(drop) && fs::exists(folder / "RFL_DB.dat.imported") && mii::read_all(mii::database_file(nand), db) &&
              db == mine && mii::count_miis(db) == 1,
          "a good database is imported, and the dropped file renamed");
    check(fs::is_directory(shared / "save-backups" / "RFL_DB.dat.history"), "the database before is in the save history");
    mii::prepare(nand, folder, shared, log);
    check(mii::read_all(mii::database_file(nand), db) && db == mine, "the next start keeps the imported Miis");

    // RFL writing the database through NAND (open, write, close): its hidden part reaches the shared one.
    std::vector<uint8_t> written = db;
    written[mii::kHiddenAt + 8] = 0x80, written[mii::kHiddenAt + 15] = 0x42;  // a hidden entry's create ID
    mii::seal(written);
    constexpr uint32_t whole_db = 0x80200000;
    std::memcpy(rt::guest_ptr(whole_db), written.data(), mii::kDatabaseSize);
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/shared2/menu/FaceLib/RFL_DB.dat");
    check(call("NANDOpen", path, info, 2) == 0 && call("NANDWrite", info, whole_db, mii::kDatabaseSize) == int32_t(mii::kDatabaseSize) &&
              call("NANDClose", info) == 0,
          "the game writes the Mii database");
    std::vector<uint8_t> now;
    check(mii::read_all(mii::shared_file(shared), now) && mii::valid_database(now, why) && now[mii::kHiddenAt + 8] == 0x80 &&
              now[mii::kHiddenAt + 15] == 0x42 && mii::count_miis(now) == 1,
          "the game's write of the Mii database is shared");
    {
        // NANDMove: a file made in /tmp moved home (a save's last step), the name taken; a folder too.
        const auto home = saved.parent_path();
        { std::ofstream(folder / "nand/tmp/moved.dat", std::ios::binary) << "moved-save"; }
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/tmp/moved.dat");
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(buffer)), "/title/00010000/53555045/data");
        const auto read = [](const fs::path& p) { std::ifstream in(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); };
        check(call("NANDMove", path, buffer) == 0 && read(home / "moved.dat") == "moved-save" && !fs::exists(folder / "nand/tmp/moved.dat"),
              "a file is moved from /tmp into the save's folder");
        { std::ofstream(folder / "nand/tmp/moved.dat", std::ios::binary) << "second"; }
        check(call("NANDMove", path, buffer) == 0 && read(home / "moved.dat") == "second" && !fs::exists(folder / "nand/tmp/moved.dat"),
              "onto a file that is there: it is replaced, as IOS's rename does");
        fs::create_directories(folder / "nand/tmp/clash.dat");
        { std::ofstream(home / "clash.dat", std::ios::binary) << "file"; }
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/tmp/clash.dat");
        check(call("NANDMove", path, buffer) == -8 && read(home / "clash.dat") == "file" && fs::is_directory(folder / "nand/tmp/clash.dat"),
              "a folder onto a file: INVALID, both left as they were");
        fs::remove_all(folder / "nand/tmp/clash.dat");
        fs::remove(home / "clash.dat");
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/tmp/moved.dat");
        fs::create_directories(folder / "nand/tmp/folder");
        { std::ofstream(folder / "nand/tmp/folder/inside.dat", std::ios::binary) << "inside"; }
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/tmp/folder");
        check(call("NANDMove", path, buffer) == 0 && read(home / "folder" / "inside.dat") == "inside" && !fs::exists(folder / "nand/tmp/folder"),
              "a folder is moved with what it holds");
    }
    {  // A read-only save (copied from a disc or an archive) is replaced, not refused for good.
        const fs::path home = folder / "nand/title/00010000/53555045/data", save = home / "locked.dat";
        { std::ofstream(save, std::ios::binary) << "old-save"; }
        fs::permissions(save, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "locked.dat");
        std::memcpy(rt::guest_ptr(buffer), "new-save", 8);
        rt::poke32(info, 0xFFFFFFFFu);
        const unsigned calls_before = callbacks;
        check(call("NANDPrivateSafeOpenAsync", path, info, 3, buffer, 32, 123, block) == 0 && call("NANDWrite", info, buffer, 8) == 8 &&
                  call("NANDSafeCloseAsync", info, 123, block) == 0,
              "a safe write over a read-only save is taken");
        for (auto& fn : pending) fn(cpu);
        pending.clear();
        std::ifstream in(save, std::ios::binary);
        check(callbacks == calls_before + 2 && last_callback_result == 0 && std::string(std::istreambuf_iterator<char>(in), {}) == "new-save",
              "and replaces it");
        in.close();
        const fs::path settings = home / "settings.ini";
        { std::ofstream(settings, std::ios::binary) << "old"; }
        fs::permissions(settings, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
        const bool replaced = rt::write_file_atomically(settings, "new");
        std::ifstream settings_now(settings, std::ios::binary);
        check(replaced && std::string(std::istreambuf_iterator<char>(settings_now), {}) == "new", "a read-only settings file is written over too");
    }
    {
        // Pointers that aren't in the console's memory, null among them: INVALID, nothing read or written there.
        constexpr uint32_t bad = 0x8F000000u;
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "point.dat");
        check(call("NANDCreate", 0) == -8 && call("NANDCreate", bad) == -8 && call("NANDDelete", 0) == -8, "a path outside memory is INVALID");
        check(call("NANDCreate", path) == 0 && call("NANDOpen", path, 0, 1) == -8 && call("NANDOpen", path, bad, 1) == -8,
              "so is a file info");
        check(call("NANDOpen", path, info, 1) == 0 && call("NANDGetLength", info, 0) == -8 && call("NANDGetLength", bad, result) == -8 &&
                  call("NANDRead", info, bad, 4) == -8 && call("NANDClose", info) == 0 && call("NANDClose", bad) == -8,
              "and a place for an answer");
        check(call("NANDGetType", path, 0) == -8 && call("NANDGetHomeDir", bad) == -8 && call("NANDGetCurrentDir", 0) == -8 &&
                  call("NANDCheck", 1, 1, bad) == -8, "for every call that writes one");
        call("NANDInitBanner", bad, 0, 0, 0);
        call("NANDInitBanner", banner, 0, 0, bad);
        check(rt::peek16(banner + 0x20) == ' ' && rt::peek16(banner + 0x60) == ' ', "a banner without its lines has blanks");
        // The uncached view is the same memory.
        check(call("NANDGetType", path + 0x40000000u, result + 0x40000000u) == 0 && *rt::guest_ptr(result) == 1, "the uncached view is taken");
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/title/00010000/53555045/data/0123456789/0123456789/0123456789/12");
        check(call("NANDGetType", path, result) == -8, "a path longer than the console takes is INVALID");
    }
    {
        // A save the game holds open for reading while a safe write replaces it (the console allows
        // it): on Windows the open file blocked the swap (ACCESS after a second's retries).
        const uint32_t reader = info + 0x40, writer = info + 0x80;
        std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/title/00010000/53555045/data/held.dat");
        std::memcpy(rt::guest_ptr(buffer), "oldnew", 6);
        check(call("NANDCreate", path) == 0 && call("NANDOpen", path, writer, 2) == 0 && call("NANDWrite", writer, buffer, 3) == 3 &&
                  call("NANDClose", writer) == 0 && call("NANDOpen", path, reader, 1) == 0,
              "a save made, and held open for reading");
        check(call("NANDPrivateSafeOpenAsync", path, writer, 3, buffer, 32, 123, block) == 0 && call("NANDWrite", writer, buffer + 3, 3) == 3 &&
                  call("NANDSafeCloseAsync", writer, 123, block) == 0,
              "a safe write over it");
        for (auto& fn : pending) fn(cpu);
        pending.clear();
        std::ifstream in(saved.parent_path() / "held.dat", std::ios::binary);
        check(last_callback_result == 0 && std::string(std::istreambuf_iterator<char>(in), {}) == "new", "replaces it");
        check(call("NANDRead", reader, buffer + 8, 3) == 3 && std::memcmp(rt::guest_ptr(buffer + 8), "old", 3) == 0 &&
                  call("NANDClose", reader) == 0, "and the reader still has the old one");
    }
    if (threaded()) check(slept > 0, "a close on the save thread puts the caller to sleep, not the game");
    // A save is under way for a while of the game's own time: with the game parked (a menu over it) it stays so, however long.
    std::strcpy(reinterpret_cast<char*>(rt::guest_ptr(path)), "/tmp/half.dat");
    party::now_ticks += party::kTimerHz;
    check(call("NANDCreate", path) == 0, "a file is made");
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    check(party::save_under_way(std::chrono::milliseconds(500)) == threaded(),  // (the other runs are a replay's, which keeps no such time)
          "a save half made stays under way while the game's clock stands still");
    party::now_ticks += party::kTimerHz;
    check(!party::save_under_way(std::chrono::milliseconds(500)), "and is over half a second of the game's time after its last change");
    check(party::finish_saves(), "nothing is left to write at the end");
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, ec);
    fs::remove_all(folder, ec);
    return failures ? 1 : 0;
}

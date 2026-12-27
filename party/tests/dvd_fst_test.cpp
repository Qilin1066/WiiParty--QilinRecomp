// Exercise the actual extracted-disc loader with synthetic FST bytes and no game files.
#include "../src/dvd.cpp"
#include "../../recomp/tests/deep_folder.hpp"
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace party {
namespace {
// A read checked and made at once, as the game's thread makes one in place.
int32_t read_file(Cpu& c, uint32_t start, uint32_t addr, uint32_t length, uint32_t offset) {
    return read_in_place(c, check_read(c, start, addr, length, offset, 2, false));
}
}  // namespace
}  // namespace party
namespace fs = std::filesystem;
namespace { fs::path folder; unsigned failures = 0; }
namespace qilin::rt {
[[noreturn]] void fatal(Cpu*, const char*, ...) { throw std::runtime_error("invalid disc table"); }
void log(const char*, ...) {}
void set_thread_role(const char*) {}
uint8_t* guest_base() { static uint8_t memory[4096]; return memory; }
}
namespace party {
// A game no SDK column names (its addresses 0), with its strings set: sdk_address reads the ID.
const Game& game() {
    static const Game selected = [] { Game g{}; g.id = "TEST01"; g.exe = g.title = g.region = g.plan = "test"; return g; }();
    return selected;
}
const fs::path& game_folder() { return folder; }
std::vector<std::function<void(rt::Cpu&)>> posted;  // the interrupts, run when the test says
std::vector<std::pair<uint32_t, int32_t>> called;    // guest callbacks: (function, result)
void post_interrupt(std::function<void(rt::Cpu&)> work) { posted.push_back(std::move(work)); }
void add_timer_source(std::function<void()>, std::function<uint64_t()>, bool) {}
bool on_reader = false;  // the reads on the reader's thread, as in the game; else in place, as in PARTY_REPLAY
bool replay() { return !on_reader; }
uint64_t time_base() { return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) * 243 / 4; }
void wake_idle() {}
bool set_this_thread_priority(Priority) { return true; }
bool can_sleep = false;
bool guest_can_wait() { return can_sleep; }
unsigned beats = 0;  // how often the game's other threads could run while one waited for the drive
uint32_t frame_count() { return 0; }
void deliver_interrupts(rt::Cpu&) {}
bool enabled = true, called_enabled = true;  // the interrupts, and as the last callback found them
bool interrupting = false;
bool interrupts_enabled() { return enabled; }
void set_interrupts_enabled(bool on) { enabled = on; }
bool in_interrupt() { return interrupting; }
void preempt(rt::Cpu&) {}
// As the OS's: every interrupt posted runs, those posted meanwhile too, interrupts off.
bool deliver_interrupts_idle(rt::Cpu& c) {
    bool ran = false;
    while (!posted.empty()) {
        auto work = std::move(posted.front());
        posted.erase(posted.begin());
        const bool was = enabled;
        enabled = false, interrupting = true;
        work(c);
        enabled = was, interrupting = false;
        ran = true;
    }
    return ran;
}
// The scheduler with this thread asleep: the others run, the drive's interrupts come.
void wait_on(rt::Cpu& c, uint32_t) {
    poll_drive();
    if (!deliver_interrupts_idle(c)) ++beats, std::this_thread::sleep_for(std::chrono::milliseconds(1));
}
void wake_all(rt::Cpu&, uint32_t) {}
std::function<void(rt::Cpu&, uint32_t)> on_callback;  // a callback's own work (the test's guest code)
void guest_callback(rt::Cpu& c, uint32_t fn, uint32_t a0, uint32_t) {
    called.emplace_back(fn, static_cast<int32_t>(a0));
    called_enabled = enabled;
    if (!on_callback) return;
    const rt::Cpu saved = c;  // (as the OS's: the interrupted code's registers kept)
    on_callback(c, fn);
    c = saved;
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    folder = fs::absolute(argv[1]).lexically_normal();
    if (folder.parent_path() != fs::current_path() || !folder.filename().string().starts_with("dvd-fst-")) return 2;
    fs::create_directories(folder / "sys");
    struct Cleanup { ~Cleanup() { party::g_open_files.close_all(); std::error_code ec; fs::remove_all(folder,ec); } } cleanup;
    using Bytes = std::vector<uint8_t>;
    const auto put = [](Bytes& data, size_t at, uint32_t value) {
        for (unsigned k = 0; k < 4; ++k) data[at+k] = uint8_t(value >> (24-8*k));
    };
    const auto fixture = [&](std::string name, bool directory = false) {
        Bytes data(24 + name.size() + 1); data[0] = 1; put(data,8,2);
        data[12] = uint8_t(directory); put(data,20,directory ? 2 : 4);
        std::copy(name.begin(),name.end(),data.begin()+24); return data;
    };
    const auto check = [&](const Bytes& data, bool valid, const char* what) {
        party::g_fst.clear(); party::g_by_start.clear(); party::g_current_dir = 0;
        { std::ofstream file(folder/"sys"/"fst.bin",std::ios::binary|std::ios::trunc);
          file.write(reinterpret_cast<const char*>(data.data()),std::streamsize(data.size())); }
        bool accepted = true;
        try { party::load_fst(); } catch (const std::runtime_error&) { accepted = false; }
        if (accepted != valid) { std::fprintf(stderr,"FAIL %s\n",what); ++failures; }
    };
    auto data = fixture("file.dat"); check(data,true,"valid file");
    data = fixture("dir",true); check(data,true,"valid directory");
    data = fixture("file.dat"); data[0] = 0; check(data,false,"file root");
    data = fixture("file.dat"); data[12] = 2; check(data,false,"unknown entry type");
    data = fixture("file.dat"); put(data,12,0xffffff); check(data,false,"name offset outside table");
    data = fixture("file.dat"); data.pop_back(); check(data,false,"unterminated name");
    check(fixture(""),false,"empty name");
    for (const char* name : {"..",".","../secret","..\\secret","C:secret","/secret","bad\nname","tail.","tail ","NUL","COM1.txt"})
        check(fixture(name),false,name);
    data = fixture("dir",true); put(data,20,1); check(data,false,"directory ends at itself");
    data = fixture("dir",true); put(data,20,3); check(data,false,"directory ends outside root");
    data = fixture("dir",true); put(data,16,1); check(data,false,"directory names itself as parent");
    data = Bytes(3*12+4); data[0]=1; put(data,8,3); data[12]=1; put(data,20,2); data[24]=1; put(data,28,1); put(data,32,3);
    data[36]='a'; data[38]='b'; put(data,24,0x01000002); check(data,false,"directory names expired sibling as parent");
    // Root -> folder -> file, followed by a root sibling, exercises stack unwinding.
    data = Bytes(4*12+6); data[0]=1; put(data,8,4); data[12]=1; put(data,20,3);
    put(data,24,2); put(data,32,4); put(data,36,4); put(data,44,4);
    data[48]='a'; data[50]='b'; data[52]='c'; check(data,true,"valid nested table and sibling");
    data = Bytes(4*12+6); data[0]=1; put(data,8,4); data[12]=1; put(data,20,3); data[24]=1; put(data,28,1); put(data,32,4);
    put(data,36,4); data[48]='a'; data[50]='b'; data[52]='c'; check(data,false,"child directory escapes parent");

    // A read cancelled with DVDCancelAsync, its block then reading again before the interrupts
    // run: the first read's interrupt must not finish the second (nor call its callback with
    // success after the -3 of the cancel).
    data = fixture("file.dat"); check(data,true,"file for the reads");
    fs::create_directories(folder/"files");
    { std::ofstream file(folder/"files"/"file.dat",std::ios::binary); file.write("ABCD",4); }
    qilin::rt::Cpu cpu;
    constexpr uint32_t fi = 0x100, buffer = 0x200;
    qilin::rt::poke32(fi + 0x30, 0);  // the file's start, as DVDFastOpen leaves it
    const auto read_async = [&](uint32_t callback) {
        cpu.r[3] = fi, cpu.r[4] = buffer, cpu.r[5] = 4, cpu.r[6] = 0, cpu.r[7] = callback, cpu.r[8] = 2;
        party::DVDReadAsyncPrio(cpu);
    };
    read_async(0x111);
    cpu.r[3] = fi, cpu.r[4] = 0; party::DVDCancelAsync(cpu);
    read_async(0x222);
    for (size_t i = 0; i < party::posted.size(); ++i) party::posted[i](cpu);
    const std::vector<std::pair<uint32_t, int32_t>> want{{0x111, -3}, {0x222, 4}};
    if (party::called != want) {
        std::fprintf(stderr, "FAIL a cancelled read's interrupt: callbacks");
        for (const auto& [fn, result] : party::called) std::fprintf(stderr, " %X(%d)", fn, result);
        std::fprintf(stderr, "\n");
        ++failures;
    }
    // DVDCancelAsync of a block with nothing in flight: the SDK calls the callback before it
    // returns, interrupts off.
    party::called.clear();
    party::posted.clear();
    cpu.r[3] = fi, cpu.r[4] = 0x333; party::DVDCancelAsync(cpu);
    if (party::called != std::vector<std::pair<uint32_t, int32_t>>{{0x333, 0}} || party::called_enabled || !party::enabled || !party::posted.empty()) {
        std::fprintf(stderr, "FAIL DVDCancelAsync of an ended read: its callback not called at once with interrupts off\n");
        ++failures;
    }
    // DVDCancelAsync of the read in flight: the block stays busy, and nobody hears anything, until
    // the interrupt (the drive stopping), which sets it canceled and tells the read -3, then the
    // cancel 0; meanwhile another cancel of it is refused, as the SDK's while Canceling is set.
    party::called.clear();
    read_async(0x444);
    cpu.r[3] = fi, cpu.r[4] = 0x555; party::DVDCancelAsync(cpu);
    const uint32_t first = cpu.r[3];
    cpu.r[3] = fi, cpu.r[4] = 0x666; party::DVDCancelAsync(cpu);
    const uint32_t second = cpu.r[3];
    party::DVDGetDriveStatus(cpu);
    const uint32_t drive_stopping = cpu.r[3];
    cpu.r[3] = fi; party::DVDCancel(cpu);
    if (first != 1 || second != 0 || cpu.r[3] != 0xFFFFFFFFu || qilin::rt::peek32(fi + 0x0C) != 1 || !party::called.empty() ||
        drive_stopping != 1) {
        std::fprintf(stderr, "FAIL DVDCancelAsync of the read in flight: TRUE, busy (block and drive) and nothing told until the interrupt, a second cancel refused\n");
        ++failures;
    }
    for (size_t i = 0; i < party::posted.size(); ++i) party::posted[i](cpu);
    party::posted.clear();
    party::DVDGetDriveStatus(cpu);
    if (party::called != std::vector<std::pair<uint32_t, int32_t>>{{0x444, -3}, {0x555, 0}} || qilin::rt::peek32(fi + 0x0C) != 10 ||
        cpu.r[3] != 0) {
        std::fprintf(stderr, "FAIL the cancelled read's interrupt: not canceled, then -3 and 0\n");
        ++failures;
    }
    // DVDCancel of the read in flight: done when it returns, the read told -3, interrupts off.
    party::called.clear();
    read_async(0x777);
    cpu.r[3] = fi; party::DVDCancel(cpu);
    const bool told = party::called == std::vector<std::pair<uint32_t, int32_t>>{{0x777, -3}} && !party::called_enabled && party::enabled;
    for (size_t i = 0; i < party::posted.size(); ++i) party::posted[i](cpu);
    party::posted.clear();
    if (cpu.r[3] != 0 || !told || qilin::rt::peek32(fi + 0x0C) != 10 || party::called.size() != 1) {
        std::fprintf(stderr, "FAIL DVDCancel of the read in flight: not canceled with -3 told before it returns\n");
        ++failures;
    }
    // DVDClose cancels the read in flight as DVDCancel does, and answers TRUE.
    party::called.clear();
    read_async(0x888);
    cpu.r[3] = fi; party::DVDClose(cpu);
    const bool closed = party::called == std::vector<std::pair<uint32_t, int32_t>>{{0x888, -3}} && !party::called_enabled;
    for (size_t i = 0; i < party::posted.size(); ++i) party::posted[i](cpu);
    party::posted.clear();
    if (cpu.r[3] != 1 || !closed || qilin::rt::peek32(fi + 0x0C) != 10 || party::called.size() != 1) {
        std::fprintf(stderr, "FAIL DVDClose of a file with a read in flight: the read not cancelled (-3) before it returns\n");
        ++failures;
    }

    // A read rounded up to the drive's 32 bytes past a file's end gets what follows it on the
    // disc: the gap after a.dat's five bytes (zeros), then b.dat, 4-byte aligned after it.
    data = Bytes(4*12 + 24); data[0] = 1; put(data,8,4);
    put(data,16,0x10); put(data,20,5);                  // a.dat at 0x40, 5 bytes
    put(data,24,6); put(data,28,0x12); put(data,32,8);  // b.dat at 0x48, 8 bytes
    put(data,36,12); put(data,40,0x12);   // an empty entry sharing b.dat's offset
    std::memcpy(data.data()+48, "a.dat\0b.dat\0empty.dat", 22);
    check(data,true,"two packed files and an empty alias");
    { std::ofstream file(folder/"files"/"a.dat",std::ios::binary); file.write("AAAAA",5); }
    { std::ofstream file(folder/"files"/"b.dat",std::ios::binary); file.write("BBBBBBBB",8); }
    qilin::rt::poke32(fi + 0x30, 0x10);
    std::memset(qilin::rt::guest_ptr(buffer), 0xEE, 32);
    cpu.r[3] = fi, cpu.r[4] = buffer, cpu.r[5] = 32, cpu.r[6] = 0, cpu.r[7] = 2;
    party::DVDReadPrio(cpu);
    const std::string want_bytes = std::string("AAAAA") + std::string(3, '\0') + "BBBBBBBB" + std::string(16, '\0');
    if (cpu.r[3] != 32 || std::memcmp(qilin::rt::guest_ptr(buffer), want_bytes.data(), 32) != 0) {
        std::fprintf(stderr, "FAIL a read past a file's end: not the next file's bytes\n");
        ++failures;
    }
    // The drive's files kept open between reads: a.dat and b.dat read again and again (each read
    // above reaching into b.dat too) are opened once each, not once a read.
    {
        party::g_open_files.close_all();
        const uint64_t opens_before = party::g_open_files.opens();
        bool same = true;
        for (int k = 0; k < 6; ++k) {
            cpu.r[3] = fi, cpu.r[4] = buffer, cpu.r[5] = 32, cpu.r[6] = 0, cpu.r[7] = 2;
            party::DVDReadPrio(cpu);
            same = same && cpu.r[3] == 32 && std::memcmp(qilin::rt::guest_ptr(buffer), want_bytes.data(), 32) == 0;
            same = same && party::read_file(cpu, 0x12, buffer, 8, 0) == 8 && std::memcmp(qilin::rt::guest_ptr(buffer), "BBBBBBBB", 8) == 0;
        }
        const uint64_t opens = party::g_open_files.opens() - opens_before;
        if (!same || opens != 2 || party::g_open_files.size() != 2) {
            std::fprintf(stderr, "FAIL the drive's open files: %llu opens for 12 reads of two files (2 wanted), %zu kept, bytes %s\n",
                         static_cast<unsigned long long>(opens), party::g_open_files.size(), same ? "right" : "wrong");
            ++failures;
        }
        party::g_open_files.close_all();
        if (party::g_open_files.size() != 0) {
            std::fprintf(stderr, "FAIL the drive's open files not all closed\n");
            ++failures;
        }
    }
    // Asynchronous reads end in the console's drive order: the first (the drive is running it),
    // then those waiting by priority (0 the highest), then in the order asked. Here 2 first, then
    // the 1 asked third ahead of the 3 asked second, and of two of priority 1 the first asked first.
    {
        party::called.clear();
        party::posted.clear();
        const auto queue = [&](uint32_t block, uint32_t callback, uint32_t prio) {
            qilin::rt::poke32(block + 0x30, 0x12);
            cpu.r[3] = block, cpu.r[4] = buffer, cpu.r[5] = 8, cpu.r[6] = 0, cpu.r[7] = callback, cpu.r[8] = prio;
            party::DVDReadAsyncPrio(cpu);
        };
        queue(0x400, 0xA1, 2), queue(0x440, 0xA2, 3), queue(0x480, 0xA3, 1), queue(0x4C0, 0xA4, 1);
        for (size_t i = 0; i < party::posted.size(); ++i) party::posted[i](cpu);
        party::posted.clear();
        const std::vector<std::pair<uint32_t, int32_t>> order{{0xA1, 8}, {0xA3, 8}, {0xA4, 8}, {0xA2, 8}};
        if (party::called != order) {
            std::fprintf(stderr, "FAIL asynchronous reads not ended in the drive's order (by priority, the running one first):");
            for (const auto& [fn, result] : party::called) std::fprintf(stderr, " %X(%d)", fn, result);
            std::fprintf(stderr, "\n");
            ++failures;
        }
        // One cancelled while waiting: the others still end, in order, each once.
        party::called.clear();
        queue(0x400, 0xB1, 2), queue(0x440, 0xB2, 3), queue(0x480, 0xB3, 1);
        cpu.r[3] = 0x480; party::DVDCancel(cpu);
        for (size_t i = 0; i < party::posted.size(); ++i) party::posted[i](cpu);
        party::posted.clear();
        if (party::called != std::vector<std::pair<uint32_t, int32_t>>{{0xB3, -3}, {0xB1, 8}, {0xB2, 8}}) {
            std::fprintf(stderr, "FAIL a read cancelled while waiting: the others not ended in order, once each\n");
            ++failures;
        }
        party::called.clear();
        // A synchronous read waits its turn in the drive: the running read (priority 2) and the one
        // waiting of a better priority (1) end, their callbacks told, before it returns; the one
        // of priority 3 waits behind it, and ends at the drive's next interrupt, after it returns.
        // The priority-1 read's callback asks for another of priority 0, which goes ahead of the
        // synchronous read too, and one of priority 2, which waits behind it (FIFO in its priority);
        // the priority-0 one's callback reads synchronously from its interrupt, which can't wait:
        // it reads at once rather than wait for good.
        const auto sync_read = [&](uint32_t block, uint32_t prio) {
            qilin::rt::poke32(block + 0x30, 0x12);
            cpu.r[3] = block, cpu.r[4] = buffer, cpu.r[5] = 8, cpu.r[6] = 0, cpu.r[7] = prio;
            party::DVDReadPrio(cpu);
            return cpu.r[3];
        };
        uint32_t inner = 0;
        party::on_callback = [&](qilin::rt::Cpu&, uint32_t fn) {
            if (fn == 0xC3) queue(0x500, 0xC5, 0), queue(0x540, 0xC6, 2);
            if (fn == 0xC5) inner = sync_read(0x580, 2);
        };
        queue(0x400, 0xC1, 2), queue(0x440, 0xC2, 3), queue(0x480, 0xC3, 1);
        const uint32_t got = sync_read(0x4C0, 2);
        party::on_callback = nullptr;
        const std::vector<std::pair<uint32_t, int32_t>> before{{0xC1, 8}, {0xC3, 8}, {0xC5, 8}};
        const bool waited = party::called == before && got == 8 && inner == 8 && qilin::rt::peek32(0x4C0 + 0x0C) == 0 &&
                            qilin::rt::peek32(0x440 + 0x0C) == 1 && party::posted.size() == 1;
        for (size_t i = 0; i < party::posted.size(); ++i) party::posted[i](cpu);
        party::posted.clear();
        const std::vector<std::pair<uint32_t, int32_t>> after{{0xC1, 8}, {0xC3, 8}, {0xC5, 8}, {0xC6, 8}, {0xC2, 8}};
        if (!waited || party::called != after || party::g_drive_running || !party::g_pending_reads.empty()) {
            std::fprintf(stderr, "FAIL a synchronous read not ended in the drive's order (%s):", waited ? "after it" : "before it returned");
            for (const auto& [fn, result] : party::called) std::fprintf(stderr, " %X(%d)", fn, result);
            std::fprintf(stderr, "\n");
            ++failures;
        }
        party::called.clear();
        // With the drive idle it reads at once, nothing posted.
        if (sync_read(0x4C0, 2) != 8 || !party::posted.empty() || !party::called.empty()) {
            std::fprintf(stderr, "FAIL a synchronous read with the drive idle: not read at once\n");
            ++failures;
        }
    }
    // The reads on the reader's thread, from a drive that takes 200 ms a read: the game's thread goes on
    // meanwhile, and they end in the same order.
    {
        party::on_reader = true;
        party::g_slow_reads_ms = 200;
        party::called.clear();
        const auto queue = [&](uint32_t block, uint32_t callback, uint32_t prio) {
            qilin::rt::poke32(block + 0x30, 0x12);
            cpu.r[3] = block, cpu.r[4] = buffer + block, cpu.r[5] = 8, cpu.r[6] = 0, cpu.r[7] = callback, cpu.r[8] = prio;
            party::DVDReadAsyncPrio(cpu);
        };
        const auto run_until = [&](size_t count) {  // the game's thread, at its safe points
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            while (party::called.size() < count && std::chrono::steady_clock::now() < end) {
                party::poll_drive();
                if (!party::deliver_interrupts_idle(cpu)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        for (uint32_t block : {0x400u, 0x440u, 0x480u, 0x4C0u}) std::memset(qilin::rt::guest_ptr(buffer + block), 0xEE, 8);
        const auto asked = std::chrono::steady_clock::now();
        queue(0x400, 0xD1, 2), queue(0x440, 0xD2, 3), queue(0x480, 0xD3, 1), queue(0x4C0, 0xD4, 1);
        const bool at_once = std::chrono::steady_clock::now() - asked < std::chrono::milliseconds(150);
        const bool untouched = *qilin::rt::guest_ptr(buffer + 0x400) == 0xEE && party::called.empty() && qilin::rt::peek32(0x400 + 0x0C) == 1;
        run_until(4);
        bool bytes = true;
        for (uint32_t block : {0x400u, 0x440u, 0x480u, 0x4C0u})
            bytes = bytes && std::memcmp(qilin::rt::guest_ptr(buffer + block), "BBBBBBBB", 8) == 0;
        const std::vector<std::pair<uint32_t, int32_t>> order{{0xD1, 8}, {0xD3, 8}, {0xD4, 8}, {0xD2, 8}};
        if (!at_once || !untouched || !bytes || party::called != order || party::g_drive_running || !party::g_pending_reads.empty()) {
            std::fprintf(stderr, "FAIL reads beside the game: asked %s, before their end %s, bytes %s, order", at_once ? "at once" : "slowly",
                         untouched ? "untouched" : "touched", bytes ? "right" : "wrong");
            for (const auto& [fn, result] : party::called) std::fprintf(stderr, " %X(%d)", fn, result);
            std::fprintf(stderr, "\n");
            ++failures;
        }
        // One cancelled while the reader has it: its memory isn't touched, its callback hears -3 alone, and the next ends.
        party::called.clear();
        std::memset(qilin::rt::guest_ptr(buffer + 0x400), 0xEE, 8);
        queue(0x400, 0xE1, 2), queue(0x440, 0xE2, 2);
        cpu.r[3] = 0x400; party::DVDCancel(cpu);
        run_until(2);
        if (party::called != std::vector<std::pair<uint32_t, int32_t>>{{0xE1, -3}, {0xE2, 8}} || *qilin::rt::guest_ptr(buffer + 0x400) != 0xEE) {
            std::fprintf(stderr, "FAIL a read cancelled while the reader has it\n");
            ++failures;
        }
        // A synchronous read: its thread sleeps (the others run), behind the read ahead of it.
        const auto sync_read = [&] {
            qilin::rt::poke32(0x500 + 0x30, 0x12);
            std::memset(qilin::rt::guest_ptr(buffer), 0xEE, 8);
            cpu.r[3] = 0x500, cpu.r[4] = buffer, cpu.r[5] = 8, cpu.r[6] = 0, cpu.r[7] = 2;
            party::DVDReadPrio(cpu);
            return cpu.r[3] == 8 && std::memcmp(qilin::rt::guest_ptr(buffer), "BBBBBBBB", 8) == 0 && qilin::rt::peek32(0x500 + 0x0C) == 0;
        };
        party::called.clear(), party::beats = 0;
        party::can_sleep = true;
        queue(0x400, 0xF1, 2);
        const bool slept = sync_read() && party::called == std::vector<std::pair<uint32_t, int32_t>>{{0xF1, 8}} && party::beats >= 2;  // (Windows' sleeps are up to 16 ms)
        // Where its thread can't sleep (interrupts off), it waits all the same, in order.
        party::called.clear();
        party::can_sleep = false;
        queue(0x400, 0xF2, 2);
        const bool in_order = sync_read() && party::called == std::vector<std::pair<uint32_t, int32_t>>{{0xF2, 8}};
        party::called.clear();
        queue(0x400, 0xF3, 2);
        party::poll_drive();
        run_until(1);
        if (!slept || !in_order || party::called.size() != 1 || party::g_drive_running || party::g_drive_held || !party::g_pending_reads.empty()) {
            std::fprintf(stderr, "FAIL a synchronous read beside the game: %s, %s\n", slept ? "slept" : "didn't sleep in its turn", in_order ? "in order" : "out of order");
            ++failures;
        }
        party::called.clear(), party::posted.clear();
        party::g_slow_reads_ms = 0;
        party::on_reader = false;
    }
    party::g_open_files.close_all();  // (the files the reads keep open, before they change)
    fs::rename(folder / "files", folder / "root");
    check(data, true, "assets under root");
    if (party::read_file(cpu, 0x12, buffer, 8, 0) != 8 ||
        std::memcmp(qilin::rt::guest_ptr(buffer), "BBBBBBBB", 8) != 0) {
        std::fprintf(stderr, "FAIL reading disc data under root/\n");
        ++failures;
    }
    party::g_open_files.close_all();  // (the files the reads keep open, before they change)
    fs::rename(folder / "root", folder / "files");
    check(data, true, "assets under files again");
    // The requested range is wholly in the padding after a.dat. Its bytes
    // come from b.dat even when the nominal file is not present.
    party::g_open_files.close_all();  // (the files the reads keep open, before they change)
    fs::remove(folder / "files" / "a.dat");
    bool tail_ok = false;
    try {
        tail_ok = party::read_file(cpu, 0x10, buffer, 8, 8) == 8 &&
                  std::memcmp(qilin::rt::guest_ptr(buffer), "BBBBBBBB", 8) == 0;
    } catch (const std::runtime_error&) {}
    if (!tail_ok) {
        std::fprintf(stderr, "FAIL a padding-only read still needed the nominal file\n");
        ++failures;
    }
    { std::ofstream file(folder / "files" / "a.dat", std::ios::binary); file.write("AAAAA", 5); }

    cpu.r[3] = 1, cpu.r[4] = fi;
    party::DVDFastOpen(cpu);
    if (cpu.r[3] != 1 || qilin::rt::peek32(fi + 0x20) != 0) {
        std::fprintf(stderr, "FAIL a newly opened file retained the last transfer count\n");
        ++failures;
    }
    qilin::rt::poke32(fi + 0x20, 32);
    cpu.r[3] = fi, cpu.r[4] = buffer, cpu.r[5] = 4, cpu.r[6] = 0, cpu.r[7] = 0, cpu.r[8] = 2;
    party::DVDReadAsyncPrio(cpu);
    party::DVDGetDriveStatus(cpu);
    if (cpu.r[3] != 1 || qilin::rt::peek32(fi + 0x20) != 0) {
        std::fprintf(stderr, "FAIL an async read awaiting its interrupt reported stale status or count\n");
        ++failures;
    }
    for (auto& work : party::posted) work(cpu);
    party::posted.clear();
    party::DVDGetDriveStatus(cpu);
    if (cpu.r[3] != 0 || qilin::rt::peek32(fi + 0x20) != 4) {
        std::fprintf(stderr, "FAIL an async read's interrupt did not publish the final status and count\n");
        ++failures;
    }

    // The disc's whole folder away for a moment (a drive pulled and put back): the read waits for it.
    {
        party::g_open_files.close_all();
        std::error_code moved;
        fs::rename(folder/"files", folder/"away", moved);
        bool said = false;
        std::thread back([&] {
            for (int i = 0; i < 400 && !said; ++i) said = party::disc_folder_away(), std::this_thread::sleep_for(std::chrono::milliseconds(5));
            std::error_code ec;
            fs::rename(folder/"away", folder/"files", ec);
        });
        bool read = false;
        try { read = party::read_file(cpu, 0x12, buffer, 8, 0) == 8; } catch (const std::runtime_error&) {}
        back.join();
        if (moved || !read || !said || party::disc_folder_away() || std::memcmp(qilin::rt::guest_ptr(buffer), "BBBBBBBB", 8) != 0) {
            std::fprintf(stderr, "FAIL a read did not wait for the disc's folder to come back\n");
            ++failures;
        }
    }
    // A file shorter than the disc says (an extraction cut short) stops at once, not after the
    // 6.3 s of tries meant for a drive that stopped answering.
    {
        party::g_open_files.close_all();  // (the files the reads keep open, before they change)
        { std::ofstream file(folder/"files"/"b.dat", std::ios::binary | std::ios::trunc); file.write("BBB", 3); }
        const auto start = std::chrono::steady_clock::now();
        bool failed = false;
        try { (void)party::read_file(cpu, 0x12, buffer, 8, 0); } catch (const std::runtime_error&) { failed = true; }
        if (!failed || std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            std::fprintf(stderr, "FAIL a disc file cut short was not refused at once\n");
            ++failures;
        }
        party::g_open_files.close_all();  // (the files the reads keep open, before they change)
        { std::ofstream file(folder/"files"/"b.dat", std::ios::binary | std::ios::trunc); file.write("BBBBBBBB", 8); }
    }
    // A missing-file report can be temporarily unwritable. A later read
    // retries logging, and the first successful append marks it as reported.
    party::g_open_files.close_all();  // (the files the reads keep open, before they change)
    fs::remove(folder/"files"/"b.dat");
    const fs::path log = folder/"missing-files.log";
    fs::create_directory(log);
#if defined(_WIN32)
    if (_putenv_s("PARTY_DEV_MISSING_FILES", log.string().c_str()) != 0) return 2;
#else
    if (setenv("PARTY_DEV_MISSING_FILES", log.c_str(), 1) != 0) return 2;
#endif
    const auto missing_read = [&] { return party::read_file(cpu, 0x12, buffer, 8, 0); };
    const bool blocked_read = missing_read() == 8;
    fs::remove(log);
    const bool retry_read = missing_read() == 8;
    const bool duplicate_read = missing_read() == 8;
    std::ifstream report(log);
    std::string line, extra;
    if (!blocked_read || !retry_read || !duplicate_read || !std::getline(report, line) || line != "b.dat" || std::getline(report, extra)) {
        std::fprintf(stderr, "FAIL missing-file report did not retry or was duplicated\n");
        ++failures;
    }
    const fs::path original_folder = folder;
#if defined(_WIN32)
    folder /= "invalid|folder";
#else
    folder /= std::string(5000, 'x');
#endif
    std::error_code status_error;
    (void)fs::status(folder/"files"/"b.dat", status_error);
    if (status_error) {
        bool failed = false;
        try { (void)missing_read(); } catch (const std::runtime_error&) { failed = true; }
        if (!failed) {
            std::fprintf(stderr, "FAIL a filesystem error was treated as a missing disc file\n");
            ++failures;
        }
    }
    {
        // Very deep in folders, as the launcher names such a disc on Windows (\\?\C:\...): a file in folders of the disc's.
        const deep::Folder far_down("party-dvd");
        folder = far_down.path / "disc";
        fs::create_directories(folder / "files" / "sound" / "stream");
        std::ofstream(folder / "files" / "sound" / "stream" / "a.brstm", std::ios::binary) << "x";
        const std::string on_disc = "sound/stream/a.brstm";
        if (!std::ifstream(party::disc_file(on_disc), std::ios::binary)) {
            std::fprintf(stderr, "a file of a disc very deep in folders isn't found\n");
            ++failures;
        }
    }
    folder = original_folder;
    return failures ? 1 : 0;
}

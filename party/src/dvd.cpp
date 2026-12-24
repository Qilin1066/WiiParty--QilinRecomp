// The DVD library's replacements: the disc's file system from sys/fst.bin,
// file data from the extracted files/ folder.
//
// Guest structures (RVL SDK, dvd.h): a DVDCommandBlock is 0x30 bytes, with its
// state at +0x0C (0 done, 1 busy) and the bytes transferred at +0x20; a
// DVDFileInfo is a command block, then the file's start (in 4-byte units, as
// the Wii's FST stores it) at +0x30, its length at +0x34 and the callback for
// asynchronous reads at +0x38.
#include <cstdlib>
#include <set>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <thread>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

#include "boot.hpp"
#include "qilin/disc_assets.hpp"
#include "qilin/path.hpp"
#include "qilin/rt/file.hpp"
#include "modules.hpp"
#include "os.hpp"
#include "sdk.hpp"
#include "video.hpp"

namespace party {
namespace rt = qilin::rt;
using rt::Cpu;

namespace {

struct Entry {
    bool dir;
    std::string name;
    uint32_t parent;  // dirs: the parent's index; files: the containing dir
    uint32_t start;   // files: offset on the disc / 4; dirs: unused
    uint32_t size;    // files: length; dirs: index after the last entry inside
    std::string path; // relative to files/, with '/'
};

std::vector<Entry> g_fst;
std::filesystem::path g_fst_folder, g_files_folder;
std::map<uint32_t, uint32_t> g_by_start;  // a file's start -> its entry
uint32_t g_current_dir = 0;
bool g_auto_invalidation = true;

uint32_t be32(const std::vector<uint8_t>& d, size_t at) {
    return uint32_t{d[at]} << 24 | uint32_t{d[at + 1]} << 16 | uint32_t{d[at + 2]} << 8 | d[at + 3];
}

// Disc names become host path components. Reject names interpreted as paths or devices.
bool fst_host_name(std::string_view name) {
    if (name.empty() || name == "." || name == ".." || name.back() == '.' || name.back() == ' ') return false;
    for (unsigned char c : name)
        if (c < 0x20 || c == 0x7f || std::string_view("/\\:*?\"<>|").find(char(c)) != std::string_view::npos) return false;
    std::string stem(name.substr(0, name.find('.')));
    for (char& c : stem) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || stem == "CONIN$" || stem == "CONOUT$") return false;
    return !(stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '1' && stem[3] <= '9');
}

constexpr uintmax_t kMaxFstSize = (24ull + 64ull) << 20;  // Wii MEM1 and MEM2 combined.

void load_fst() {
    if (!g_fst.empty()) return;
    const auto path = game_folder() / "sys" / "fst.bin";
    std::error_code size_error;
    const uintmax_t size = std::filesystem::file_size(path, size_error);
    if (!size_error && size > kMaxFstSize)
        rt::fatal(nullptr, "the disc's file table %s is larger than Wii memory", qilin::utf8_path(path).c_str());
    std::vector<uint8_t> d;
    if (FILE* f = rt::open_file(path, "rb")) {
        uint8_t buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) {
            if (n > kMaxFstSize - d.size()) {
                std::fclose(f);
                rt::fatal(nullptr, "the disc's file table %s is larger than Wii memory", qilin::utf8_path(path).c_str());
            }
            d.insert(d.end(), buf, buf + n);
        }
        const bool complete = std::feof(f) != 0 && std::ferror(f) == 0;
        std::fclose(f);
        if (!complete) rt::fatal(nullptr, "cannot finish reading the disc's file table %s: extract the disc again", qilin::utf8_path(path).c_str());
    }
    if (d.size() < 12) rt::fatal(nullptr, "cannot read the disc's file table %s (missing, or cut short): extract the disc again", qilin::utf8_path(path).c_str());
    if (d[0] != 1 || be32(d, 4) != 0) rt::fatal(nullptr, "%s has an invalid root directory: the disc's copy is damaged, extract the disc again", qilin::utf8_path(path).c_str());
    const uint32_t count = be32(d, 8);
    const size_t strings = size_t{count} * 12;
    if (count == 0 || strings > d.size()) rt::fatal(nullptr, "%s is malformed: the disc's copy is damaged, extract the disc again", qilin::utf8_path(path).c_str());
    g_fst.resize(count);
    // Directories own the entries up to their end index; walk with a stack of them.
    std::vector<uint32_t> dirs{0};
    g_fst[0] = {true, "", 0, 0, count, ""};
    for (uint32_t i = 1; i < count; ++i) {
        while (dirs.size() > 1 && i >= g_fst[dirs.back()].size) dirs.pop_back();
        const size_t e = size_t{i} * 12;
        const uint32_t name_at = be32(d, e) & 0xFFFFFFu;
        if (d[e] > 1) rt::fatal(nullptr, "%s: entry %u has an unknown type", qilin::utf8_path(path).c_str(), i);
        if (name_at >= d.size() - strings) rt::fatal(nullptr, "%s: entry %u has a name outside the table", qilin::utf8_path(path).c_str(), i);
        const auto first = d.begin() + static_cast<std::ptrdiff_t>(strings + name_at);
        const auto end = std::find(first, d.end(), uint8_t{0});
        if (end == d.end() || end == first) rt::fatal(nullptr, "%s: entry %u has an empty or unterminated name", qilin::utf8_path(path).c_str(), i);
        std::string name(first, end);
        if (!fst_host_name(name)) rt::fatal(nullptr, "%s: entry %u has an unsafe host file name", qilin::utf8_path(path).c_str(), i);
        Entry& x = g_fst[i];
        x.dir = d[e] != 0;
        x.name = name;
        x.parent = dirs.back();
        x.start = be32(d, e + 4);
        x.size = be32(d, e + 8);
        x.path = g_fst[x.parent].path.empty() ? name : g_fst[x.parent].path + "/" + name;
        if (x.dir) {
            if (be32(d, e + 4) != x.parent || x.size <= i || x.size > g_fst[x.parent].size || dirs.size() >= 128)
                rt::fatal(nullptr, "%s: entry %u has an invalid directory hierarchy", qilin::utf8_path(path).c_str(), i);
            dirs.push_back(i);
        } else {
            // Empty entries and aliases can share an offset with a longer file.
            const auto [entry, added] = g_by_start.try_emplace(x.start, i);
            if (!added && g_fst[entry->second].size <= x.size) entry->second = i;
        }
    }
    g_fst_folder = game_folder();
    g_files_folder = qilin::disc_assets(g_fst_folder);
}

std::filesystem::path disc_file(const std::filesystem::path& child) {
    const auto& folder = game_folder();
    if (folder.native() == g_fst_folder.native()) return g_files_folder / child;
    return qilin::disc_assets(folder) / child;
}

bool same_name(const std::string& a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return x == y ||
                      std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// The SDK's lookup: from the current directory, or the root after a leading
// '/'; "." and ".." step in place and up; names compare without case.
int32_t path_to_entry(std::string_view path) {
    uint32_t dir = g_current_dir;
    if (!path.empty() && path[0] == '/') {
        dir = 0;
        path.remove_prefix(1);
    }
    while (!path.empty()) {
        const size_t slash = path.find('/');
        const std::string_view part = path.substr(0, slash);
        path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash + 1);
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            dir = g_fst[dir].parent;
            continue;
        }
        bool found = false;
        for (uint32_t i = dir + 1; i < g_fst[dir].size;) {
            if (same_name(g_fst[i].name, part)) {
                if (!g_fst[i].dir && !path.empty()) return -1;  // a file used as a directory
                dir = i;
                found = true;
                break;
            }
            i = g_fst[i].dir ? g_fst[i].size : i + 1;
        }
        if (!found) return -1;
    }
    return static_cast<int32_t>(dir);
}

// Whether an environment switch is on ("1", not "0" or empty).
bool env_on(const char* name, bool otherwise) {
    const char* v = std::getenv(name);
    return v && *v ? *v != '0' : otherwise;
}

// A disc file opened for reading. On Windows shared for writing, deletion and renaming as well (the
// CRT's fopen shares only reading and writing): a file kept open between reads (OpenFiles) doesn't
// stop a launcher re-extracting the disc folder, or a backup program, from replacing it.
FILE* open_disc_file(const std::filesystem::path& path) {
#if defined(_WIN32)
    if (!rt::valid_file_path(path)) return rt::open_file(path, "rb");
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        errno = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? ENOENT : EACCES;
        return nullptr;
    }
    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(h), _O_RDONLY | _O_BINARY);
    if (fd < 0) {
        CloseHandle(h);
        return nullptr;
    }
    FILE* f = _fdopen(fd, "rb");
    if (!f) _close(fd);
    return f;
#else
    return rt::open_file(path, "rb");
#endif
}

// The disc's files kept open between reads. Each read opened its file and closed it again: a
// scene's loads read a few archives in many pieces, and a sound stream reads one file a block at a
// time all through it, so nearly every open was of the file the read before had just closed, each
// going through the path lookup and the virus scanner's look at an opened file again (a fraction of
// a millisecond to tens of milliseconds a time). Now the kMost used last stay open, the least
// recently read closed first, and all of them once the drive has been idle for kIdle (the timer
// source dvd_replacements adds), so between scenes nothing is held. A read that fails drops its
// file, so the retry opens it afresh. The guest's thread only (the reads, the timer's poll).
// PARTY_DVD_KEEP_OPEN=0: each read opens and closes its file, as before (for comparing).
class OpenFiles {
public:
    static constexpr size_t kMost = 8;
    static constexpr auto kIdle = std::chrono::seconds(2);
    // The file at `path`, kept from a read before or opened now (`opened`; its time in `open_ns`).
    FILE* get(const std::filesystem::path& path, bool& opened, uint64_t& open_ns) {
        const auto now = std::chrono::steady_clock::now();
        for (Slot& s : open_)
            if (s.path == path) {
                s.used = now;
                opened = false;
                open_ns = 0;
                return s.file;
            }
        opened = true;
        FILE* f = open_disc_file(path);
        open_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - now).count());
        if (!f) return nullptr;
        ++opens_;
        if (path == last_closed_) ++reopens_;
        if (open_.size() >= kMost) {
            const auto oldest = std::min_element(open_.begin(), open_.end(), [](const Slot& a, const Slot& b) { return a.used < b.used; });
            close(*oldest);
            open_.erase(oldest);
        }
        open_.push_back({path, f, now});
        return f;
    }
    // The read is over: its file stays open (unless kept open is off, or the read failed: `drop`).
    void release(const std::filesystem::path& path, bool drop) {
        if (keep_ && !drop) return;
        for (auto it = open_.begin(); it != open_.end(); ++it)
            if (it->path == path) {
                close(*it);
                open_.erase(it);
                return;
            }
    }
    void close_idle() {
        if (open_.empty()) return;
        const auto now = std::chrono::steady_clock::now();
        for (auto it = open_.begin(); it != open_.end();)
            if (now - it->used >= kIdle) close(*it), it = open_.erase(it);
            else ++it;
    }
    void close_all() {
        for (Slot& s : open_) close(s);
        open_.clear();
    }
    size_t size() const { return open_.size(); }
    uint64_t opens() const { return opens_; }
    uint64_t reopens() const { return reopens_; }  // opens of the file closed last (what keeping them open spares)
    bool keep_ = env_on("PARTY_DVD_KEEP_OPEN", true);

private:
    struct Slot {
        std::filesystem::path path;
        FILE* file;
        std::chrono::steady_clock::time_point used;
    };
    void close(Slot& s) {
        std::fclose(s.file);
        last_closed_ = s.path;
    }
    std::vector<Slot> open_;
    std::filesystem::path last_closed_;
    uint64_t opens_ = 0, reopens_ = 0;
};
OpenFiles g_open_files;

// PARTY_DVD_TRACE=1: each read said, with where its time went and the drive's counts so far.
const bool g_dvd_trace = env_on("PARTY_DVD_TRACE", false);
uint64_t g_reads = 0;

// Disc bytes [at, at + count) after a file's end, into out (guest memory): the next files' bytes
// where they lie (the disc packs files 4 bytes apart, so a read rounded up to the drive's 32 bytes
// reaches into the next one), zeros between them. A file that can't be read leaves its part zero.
// Files are read into guest memory through the host's buffer (rt::read_file_to_guest), never
// straight in: the texture cache may have write-protected the pages.
void read_following(uint64_t at, uint8_t* out, uint32_t count) {
    std::memset(out, 0, count);
    auto it = g_by_start.upper_bound(static_cast<uint32_t>(at >> 2));
    if (it != g_by_start.begin()) --it;
    for (; it != g_by_start.end() && (uint64_t{it->first} << 2) < at + count; ++it) {
        const Entry& f = g_fst[it->second];
        const uint64_t lo = std::max(at, uint64_t{f.start} << 2), hi = std::min(at + count, (uint64_t{f.start} << 2) + f.size);
        if (lo >= hi) continue;
        const auto host = disc_file(f.path);
        bool opened = false;
        uint64_t open_ns = 0;
        if (FILE* h = g_open_files.get(host, opened, open_ns)) {
            bool ok = rt::seek_file(h, static_cast<int64_t>(lo - (uint64_t{f.start} << 2)), SEEK_SET) &&
                      rt::read_file_to_guest(h, out + (lo - at), static_cast<size_t>(hi - lo)) == hi - lo;
            if (!ok) std::memset(out + (lo - at), 0, static_cast<size_t>(hi - lo));
            g_open_files.release(host, !ok);
        }
    }
}

bool file_missing(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::status(path, ec);
    if (status.type() != std::filesystem::file_type::not_found) return false;
    if (!ec) return true;
#if defined(_WIN32)
    // MSVC's library and libc++ (llvm-mingw's, zig's) report Windows' own codes, whose generic condition
    // also labels invalid file names as missing, so only the two "not found" codes are taken. MinGW GCC's
    // libstdc++ reports the C runtime's errno instead (an invalid name is EINVAL there): its value is compared.
    if (ec.category() == std::generic_category()) return ec.value() == ENOENT || ec.value() == ENOTDIR;
    return ec == std::error_code(ERROR_FILE_NOT_FOUND, std::system_category()) ||
           ec == std::error_code(ERROR_PATH_NOT_FOUND, std::system_category());
#else
    return ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory;
#endif
}

// The read being made's priority and kind, for the trace (DVDReadPrio, DVDReadAsyncPrio).
uint32_t g_read_prio = 2;
bool g_read_async = false;

// Read from the file whose FST start is `start`: what the drive would return.
int32_t read_file(Cpu& c, uint32_t start, uint32_t addr, uint32_t length, uint32_t offset) {
    const auto it = g_by_start.find(start);
    if (it == g_by_start.end()) rt::fatal(&c, "DVD read from %09llX, which starts no file",
                                             static_cast<unsigned long long>(uint64_t{start} << 2));  // (past 4 GB on a Wii disc)
    const Entry& e = g_fst[it->second];
    // The buffer as the drive's DMA sees it: an uncached address (0xC0000000, 0xD0000000) is the same
    // memory as the cached one, which is where guest memory is mapped (the uncached range is not);
    // one outside memory is said, where it was written through as a host crash.
    if (addr >= 0xC0000000u && addr < 0xE0000000u) addr -= 0x40000000u;
    if (length && !physical_in_memory(addr & 0x1FFFFFFFu, length))
        rt::fatal(&c, "DVD read of %u bytes from %s into %08X, outside memory", length, e.path.c_str(), addr);
    // As the SDK checks (DVDReadAsyncPrio), the read ending less than
    // 32 bytes (its least transfer) past the file's end. Rounding the size up to 32 refused reads it allows: a
    // 0x100-byte file read for 0x20 at 0xF4 ends at 0x114, inside 0x120, and stopped the game.
    if (uint64_t{offset} + length >= uint64_t{e.size} + 32)
        rt::fatal(&c, "DVD read past the end of %s (%u bytes at %u)", e.path.c_str(), length, offset);
    if (length == 0) return 0;
    const auto host = disc_file(e.path);
    const uint32_t data_size = offset < e.size ? std::min(length, e.size - offset) : 0;
    const auto read_tail = [&] {
        if (data_size < length)
            read_following((uint64_t{e.start} << 2) + offset + data_size, rt::guest_ptr(addr + data_size), length - data_size);
    };
    if (data_size == 0) {
        read_tail();
        return static_cast<int32_t>(length);
    }
    // Read only the bytes owned by this file. Sector padding comes from the
    // following disc ranges and must not depend on bytes outside this file.
    uint64_t open_ns = 0, read_ns = 0;
    bool opened = false;
    const auto read = [&](const char*& why) {
        FILE* f = g_open_files.get(host, opened, open_ns);
        if (!f) {
            why = "it can't be opened";
            return false;
        }
        const auto began = std::chrono::steady_clock::now();
        const bool sought = rt::seek_file(f, offset, SEEK_SET);
        const size_t got = sought ? rt::read_file_to_guest(f, rt::guest_ptr(addr), data_size) : 0;
        const bool complete = got == data_size && std::ferror(f) == 0;
        if (!complete) std::clearerr(f);
        g_open_files.release(host, !complete);  // (a failed read's file opened afresh for the retry)
        read_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count());
        why = sought ? "a short read" : "it can't be seeked";
        if (!complete) return false;
        read_tail();
        return true;
    };
    const char* why = "";
    bool ok = read(why);
    ++g_reads;
    // A slow read (a drive spinning up, a file scanned as it opens) is said, with where its time
    // went; every read with PARTY_DVD_TRACE=1, with the drive's counts so far.
    if (ok && (g_dvd_trace || open_ns + read_ns >= 100'000'000u))
        rt::log("DVD: %u bytes at %u of %s (priority %u, %s): %.2f ms opening the file%s, %.2f ms reading; %llu reads, %llu files opened "
                "(%llu the file closed last)",
                length, offset, e.path.c_str(), g_read_prio, g_read_async ? "asynchronous" : "the game waits", double(open_ns) / 1e6,
                opened ? "" : " (kept open)", double(read_ns) / 1e6, static_cast<unsigned long long>(g_reads),
                static_cast<unsigned long long>(g_open_files.opens()), static_cast<unsigned long long>(g_open_files.reopens()));
    if (!ok && file_missing(host)) {
        // Development, with part of a disc: PARTY_DEV_MISSING_FILES=<list> reads a missing file
        // as zeros and adds its name to the list (once), to find what a scene needs.
        if (const char* list = std::getenv("PARTY_DEV_MISSING_FILES")) {
            static std::set<std::string> said;
            if (!said.contains(e.path))
                if (FILE* out = std::fopen(list, "a")) {
                    const bool written = std::fprintf(out, "%s\n", e.path.c_str()) >= 0;
                    const bool closed = std::fclose(out) == 0;
                    if (written && closed) said.insert(e.path);
                }
            std::memset(rt::guest_ptr(addr), 0, length);
            return static_cast<int32_t>(length);
        }
        rt::fatal(&c, "the game reads %s, which isn't there: extract the whole disc (files/ next to sys/)",
                  qilin::utf8_path(host).c_str());
    }
    // A file shorter than the disc says (an extraction or a copy cut short) is said at once: waiting
    // for it, and calling it a drive that stopped answering, helped nobody.
    if (!ok) {
        std::error_code size_error;
        const uint64_t on_disk = std::filesystem::file_size(host, size_error);
        if (!size_error && on_disk < e.size)
            rt::fatal(&c, "%s is %llu bytes, but the disc says %u: the disc's extraction or copy was cut short. Extract the disc again",
                      qilin::utf8_path(host).c_str(), static_cast<unsigned long long>(on_disk), e.size);
    }
    // A read that fails from a file that is there is tried again for a few seconds: a folder on a
    // network or USB drive can stop answering for a moment (a drive spinning up, a network hiccup).
    // The game waits, as the console's drive retries a bad sector; only then does it stop, saying
    // why (as Mario Kart: Double Dash's drive does).
    for (unsigned attempt = 0; !ok && attempt < 6; ++attempt) {
        rt::log("DVD read of %u bytes at %u from %s failed (%s): trying again", length, offset, qilin::utf8_path(host).c_str(), why);
        std::this_thread::sleep_for(std::chrono::milliseconds(100u << attempt));  // 0.1 s, then twice as long: 6.3 s in all
        ok = read(why);
    }
    if (!ok)
        rt::fatal(&c, "DVD read from %s: %s (the folder was removed, or the drive it is on stopped answering)",
                  qilin::utf8_path(host).c_str(), why);
    return static_cast<int32_t>(length);
}

constexpr uint32_t kCanceled = 10;  // DVD_STATE_CANCELED

struct PendingRead {
    uint64_t id;
    uint32_t callback;
    int32_t result = 0;
    uint32_t prio = 2;
};
std::map<uint32_t, PendingRead> g_pending_reads;  // DVDFileInfo address -> completion still due
uint64_t g_next_read_id = 0;

void finish(Cpu& c, uint32_t block, int32_t result) {
    const rt::Mem memory{rt::guest_base(), c};
    rt::put32(memory, block + 0x20, result < 0 ? 0 : static_cast<uint32_t>(result));
    rt::put32(memory, block + 0x0C, result < 0 ? 0xFFFFFFFFu : 0);  // DVD_STATE_END, or FATAL_ERROR
}

// The asynchronous reads waiting for their interrupt, in the order the console's drive ends them
// (block, id). The SDK's drive queue has a list for each of the four priorities (0 the highest);
// when the drive is done with a command (its callback has returned) it takes the oldest of the
// highest priority waiting, and the command it is running is never stopped for a better one. Here
// each read is made at the call and only its end waits: the first of the list is the one the drive
// is running, with its interrupt posted, and the others wait behind it by priority, then in the
// order asked; each interrupt ends its read and posts the next one's. They ended in the order asked
// whatever their priority: a stream's block asked for behind two loads heard of its end after both.
// A read cancelled or whose block was reused is passed over (its interrupt, if it was running, ends
// nothing and starts the next). PARTY_DVD_PRIORITY=0: in the order asked, as before (for comparing).
std::deque<std::pair<uint32_t, uint64_t>> g_drive_order;
bool g_drive_running = false;  // the first of g_drive_order has its interrupt posted
const bool g_by_priority = env_on("PARTY_DVD_PRIORITY", true);

bool live(const std::pair<uint32_t, uint64_t>& o) {
    const auto it = g_pending_reads.find(o.first);
    return it != g_pending_reads.end() && it->second.id == o.second;
}
void drive_interrupt(Cpu& cc);
// The drive takes the next read waiting, if any: its interrupt is posted.
void start_drive() {
    while (!g_drive_order.empty() && !live(g_drive_order.front())) g_drive_order.pop_front();
    g_drive_running = !g_drive_order.empty();
    if (g_drive_running) post_interrupt(drive_interrupt);
}
// A synchronous read's place in the drive's queue, while its caller waits (wait_for_drive): no
// DVDFileInfo is at 0. When the drive reaches it, it holds the next read until the caller has
// its answer, as the console's thread is woken by that read's own interrupt, before the next.
constexpr uint32_t kSyncRead = 0;
bool g_drive_held = false;
void queue_completion(uint32_t block, uint64_t id, uint32_t prio) {
    // Behind the running read, if any, and every one waiting of the same or a better priority.
    const auto from = g_drive_order.begin() + (g_drive_running ? 1 : 0);
    const auto at = std::find_if(from, g_drive_order.end(), [&](const std::pair<uint32_t, uint64_t>& o) {
        return live(o) && g_pending_reads.at(o.first).prio > prio;
    });
    if (at != g_drive_order.end() && g_dvd_trace)
        rt::log("DVD: a read of priority %u goes ahead of %lld waiting%s", prio, static_cast<long long>(g_drive_order.end() - at),
                g_by_priority ? "" : " (it would have)");
    g_drive_order.insert(g_by_priority ? at : g_drive_order.end(), {block, id});
    if (!g_drive_running && !g_drive_held) start_drive();
}
// The running read's end: its block ended and its callback told, then the next read waiting is
// started (a read its callback asks for waits its turn behind those already waiting, by priority).
void drive_interrupt(Cpu& cc) {
    if (g_drive_order.empty()) return void(g_drive_running = false);
    const auto running = g_drive_order.front();
    bool sync_done = false;
    if (const auto it = g_pending_reads.find(running.first); it != g_pending_reads.end() && it->second.id == running.second) {
        const uint32_t fi = running.first, completed = it->second.callback;
        const int32_t n = it->second.result;
        g_pending_reads.erase(it);
        if (fi == kSyncRead) {
            sync_done = true;
        } else {
            finish(cc, fi, n);
            if (completed) guest_callback(cc, completed, static_cast<uint32_t>(n), fi);
        }
    }
    g_drive_order.pop_front();
    if (sync_done) {
        g_drive_held = true, g_drive_running = false;
        return;
    }
    start_drive();
}
// A synchronous read (DVDReadPrio) waits its turn, as the SDK's is an asynchronous read and a
// sleep: the reads ahead of it in the drive (the running one, and those waiting of the same or a
// better priority) end first, their callbacks told, and one a callback asks for of a better
// priority goes ahead of it too. It returned at once, the reads queued before it still busy and
// their callbacks yet to run, which on a console have run before it returns. From an interrupt's
// work (a callback reading) it can't wait, and reads at once, as before.
void wait_for_drive(Cpu& c, uint32_t prio) {
    if (!g_drive_running || in_interrupt()) return;  // (the drive idle: nothing is ahead of it)
    const uint64_t id = ++g_next_read_id;
    g_pending_reads[kSyncRead] = {id, 0, 0, prio};
    queue_completion(kSyncRead, id, prio);
    // Each delivery runs every interrupt posted, those posted meanwhile with them, so one pass
    // normally reaches it; a pass that runs nothing means the drive isn't moving (never expected),
    // and the read goes ahead rather than wait for good.
    while (live({kSyncRead, id}))
        if (!deliver_interrupts_idle(c)) break;
    if (const auto it = g_pending_reads.find(kSyncRead); it != g_pending_reads.end() && it->second.id == id) g_pending_reads.erase(it);
    if (g_drive_held) {
        g_drive_held = false;
        start_drive();  // the next waiting one's interrupt, once the caller goes on
    }
    if (interrupts_enabled()) preempt(c);  // a thread a callback woke, of a better priority, runs first
}

// ---- the API
void DVDInit(Cpu&) { load_fst(); }

void DVDConvertPathToEntrynum(Cpu& c) {
    load_fst();
    c.r[3] = static_cast<uint32_t>(path_to_entry(reinterpret_cast<const char*>(rt::guest_ptr(c.r[3]))));
}

void DVDFastOpen(Cpu& c) {  // (entrynum, fileInfo) -> TRUE, or FALSE for a directory or a bad number
    load_fst();
    const uint32_t n = c.r[3], fi = c.r[4];
    if (n == 0 || n >= g_fst.size() || g_fst[n].dir) {
        c.r[3] = 0;
        return;
    }
    g_pending_reads.erase(fi);
    const rt::Mem memory{rt::guest_base(), c};
    rt::put32(memory, fi + 0x20, 0);
    rt::put32(memory, fi + 0x30, g_fst[n].start);
    rt::put32(memory, fi + 0x34, g_fst[n].size);
    rt::put32(memory, fi + 0x38, 0);
    rt::put32(memory, fi + 0x0C, 0);  // DVD_STATE_END
    c.r[3] = 1;
}

void DVDOpen(Cpu& c) {  // (path, fileInfo) -> TRUE, or FALSE if there's no such file
    load_fst();
    const int32_t n = path_to_entry(reinterpret_cast<const char*>(rt::guest_ptr(c.r[3])));
    c.r[3] = n < 0 ? 0 : static_cast<uint32_t>(n);
    DVDFastOpen(c);
}

void DVDReadPrio(Cpu& c) {  // (fileInfo, addr, length, offset, prio) -> bytes read
    const uint32_t fi = c.r[3], addr = c.r[4], length = c.r[5], offset = c.r[6], prio = std::min(c.r[7], 3u);
    wait_for_drive(c, prio);  // (the reads ahead of it in the drive end first)
    // A read of a block whose asynchronous read hasn't been told it ended: that one ends first (its
    // callback was dropped, and a game waiting on it waited for good).
    if (g_pending_reads.contains(fi)) deliver_interrupts(c);
    g_pending_reads.erase(fi);
    g_read_prio = prio, g_read_async = false;
    const int32_t n = read_file(c, rt::peek32(fi + 0x30), addr, length, offset);
    finish(c, fi, n);
    c.r[3] = static_cast<uint32_t>(n);
}

void DVDReadAsyncPrio(Cpu& c) {  // (fileInfo, addr, length, offset, callback, prio) -> TRUE
    const uint32_t fi = c.r[3], callback = c.r[7];
    // (Another read of a block still busy with one: the first ends first, with its callback, as in
    // DVDReadPrio. Overwritten, its callback never ran and a game waiting on it waited for good.)
    if (g_pending_reads.contains(fi)) deliver_interrupts(c);
    const uint32_t prio = std::min(c.r[8], 3u);
    g_read_prio = prio, g_read_async = true;
    const int32_t n = read_file(c, rt::peek32(fi + 0x30), c.r[4], c.r[5], c.r[6]);
    const rt::Mem memory{rt::guest_base(), c};
    rt::put32(memory, fi + 0x20, 0);
    rt::put32(memory, fi + 0x38, callback);
    rt::put32(memory, fi + 0x0C, 1);  // busy until the "interrupt" says it's done
    const uint64_t id = ++g_next_read_id;
    g_pending_reads[fi] = {id, callback, n, prio};
    queue_completion(fi, id, prio);  // its interrupt once the drive has ended those ahead of it
    c.r[3] = 1;
}

// The block DVDCancelAsync is stopping: the SDK's Canceling flag (one at a time).
uint32_t g_canceling = 0;

void call_interrupts_off(Cpu& c, uint32_t callback, uint32_t result, uint32_t block) {
    const bool enabled = interrupts_enabled();
    set_interrupts_enabled(false);
    guest_callback(c, callback, result, block);
    set_interrupts_enabled(enabled);
}

// (block, callback) -> TRUE. A read still waiting for its interrupt is taken back: it stays
// busy until that interrupt, which (as the SDK's, once the drive has stopped) sets the block
// canceled, tells the read's callback DVD_RESULT_CANCELED (-3), then the cancel's 0; a second
// cancel of it meanwhile is refused (FALSE), as the SDK's is while Canceling is set (its busy
// case; 800ED9A0 in Beat the Beat's copy). For a block with nothing in flight the callback hears (0, block) at
// once, interrupts off, as the SDK's DVDCancelAsync calls it for an ended, failed or canceled
// block (8013DDC0).
bool cancel_async(Cpu& c, uint32_t block, uint32_t callback) {
    // (The SDK's Canceling is one flag: while any cancel is under way, another busy block's is refused
    // too. Taken, it took the first one's place, and DVDCancel of that one no longer said -1.)
    if (rt::peek32(block + 0x0C) == 1 && g_canceling) return false;
    if (rt::peek32(block + 0x0C) == 1) {
        g_canceling = block;
        const auto read = g_pending_reads.extract(block);
        const uint32_t read_callback = read ? read.mapped().callback : 0;
        post_interrupt([read_callback, callback, block](Cpu& cc) {
            if (g_canceling == block) g_canceling = 0;
            if (!g_pending_reads.contains(block)) rt::poke32(block + 0x0C, kCanceled);  // (unless it reads again)
            if (read_callback) guest_callback(cc, read_callback, 0xFFFFFFFDu, block);
            if (callback) guest_callback(cc, callback, 0, block);
        });
    } else if (callback) {
        call_interrupts_off(c, callback, 0, block);
    }
    return true;
}
void DVDCancelAsync(Cpu& c) { c.r[3] = cancel_async(c, c.r[3], c.r[4]) ? 1 : 0; }
// (block) -> 0, or -1 while DVDCancelAsync is stopping it (the SDK's DVDCancel answers so when its
// DVDCancelAsync refuses). The SDK's sleeps until the drive has stopped, the read's callback
// having heard -3 by then: here the read is taken back and told at once, interrupts off.
void DVDCancel(Cpu& c) {
    const uint32_t block = c.r[3];
    if (rt::peek32(block + 0x0C) == 1 && block == g_canceling) {
        c.r[3] = 0xFFFFFFFFu;
        return;
    }
    if (rt::peek32(block + 0x0C) == 1) {
        rt::poke32(block + 0x0C, kCanceled);
        const auto read = g_pending_reads.extract(block);
        if (read && read.mapped().callback) call_interrupts_off(c, read.mapped().callback, 0xFFFFFFFDu, block);
    }
    c.r[3] = 0;
}
// (fileInfo) -> TRUE, as the SDK's (Wii Play 8009AC60): DVDCancel of its block (8009F800), whatever
// that answers, so a read still waiting for its interrupt is cancelled and told -3 before it returns.
void DVDClose(Cpu& c) {
    DVDCancel(c);
    c.r[3] = 1;
}

// DVDCheckDiskAsync(block, callback) -> 1: the disc is always in, so the
// check ends at once with result 1, the callback (result, block) at the next
// interrupt as a finished command's is.
void DVDCheckDiskAsync(Cpu& c) {
    const uint32_t block = c.r[3], callback = c.r[4];
    g_pending_reads.erase(block);
    rt::poke32(block + 0x0C, 0);  // DVD_STATE_END
    if (callback) post_interrupt([callback, block](Cpu& cc) { guest_callback(cc, callback, 1, block); });
    c.r[3] = 1;
}

void DVDGetCommandBlockStatus(Cpu& c) {
    deliver_interrupts(c);  // a polling loop: let a pending completion arrive
    const uint32_t s = rt::peek32(c.r[3] + 0x0C);
    c.r[3] = s == 3 ? 1 : s;  // DVD_STATE_COVER_CLOSED reads as busy
}

// The SDK's answers with the executing command's state, which only its interrupt handler moves on:
// busy (1) while a read waits for its interrupt, or a DVDCancelAsync for the one that stops it
// (the canceled read's block stays busy until then too), else idle (0). As on the console, a loop
// polling it with interrupts off waits for good.
void DVDGetDriveStatus(Cpu& c) {
    deliver_interrupts(c);
    c.r[3] = g_pending_reads.empty() && !g_canceling ? 0u : 1u;
}

void DVDSetAutoInvalidation(Cpu& c) {
    const bool was = g_auto_invalidation;
    g_auto_invalidation = c.r[3] != 0;
    c.r[3] = was;
}

const Hle kReplacements[] = {
    {"DVDInit", DVDInit},
    {"DVDConvertPathToEntrynum", DVDConvertPathToEntrynum},
    {"DVDFastOpen", DVDFastOpen},
    {"DVDOpen", DVDOpen},
    {"DVDClose", DVDClose},
    {"DVDReadPrio", DVDReadPrio},
    {"DVDReadAsyncPrio", DVDReadAsyncPrio},
    {"DVDCancel", DVDCancel},
    {"DVDCancelAsync", DVDCancelAsync},
    {"DVDCheckDiskAsync", DVDCheckDiskAsync},
    {"DVDGetCommandBlockStatus", DVDGetCommandBlockStatus},
    {"DVDGetDriveStatus", DVDGetDriveStatus},
    {"DVDSetAutoInvalidation", DVDSetAutoInvalidation},
};

}  // namespace

std::span<const rt::Provided> dvd_replacements() {
    static const auto list = [] {
        // The files kept open closed once the drive has been idle a while (looked at once a
        // retrace, while any is open: a safe point's poll is otherwise one atomic load).
        add_timer_source(
            [] {
                static uint32_t looked_at = 0;
                if (g_open_files.size() == 0) return;
                if (const uint32_t frame = frame_count(); frame != looked_at) looked_at = frame, g_open_files.close_idle();
            },
            [] { return UINT64_MAX; });
        return resolve(kReplacements);
    }();
    return list;
}

}  // namespace party

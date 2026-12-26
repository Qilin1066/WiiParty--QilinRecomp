#include "qilin/host/cache_file.hpp"

#include <algorithm>
#include <array>
#include <mutex>
#include <vector>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <process.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace qilin::host::cache_file {

namespace {
#if !defined(_WIN32)
bool sync_descriptor(int fd) {
    int result;
    do {
        result = fsync(fd);
    } while (result == -1 && errno == EINTR);
    return result == 0;
}
#endif

bool valid_path(const std::filesystem::path& path) {
    return !path.empty() && path.native().find(std::filesystem::path::value_type{}) == std::filesystem::path::string_type::npos;
}

// Road Rage's checked replacement: a unique sibling temporary, synced and
// closed before replacing the last complete cache. No game data belongs here.
template <typename Write>
bool replace(const std::filesystem::path& path, Write write_contents) {
    if (!valid_path(path)) return false;
    static std::atomic<unsigned> serial{0};
#ifdef _WIN32
    const int pid = _getpid();
#else
    const int pid = static_cast<int>(getpid());
#endif
    // The first write in a folder clears what a crash or a kill mid-save left there before: another
    // process's temporaries (a pipeline cache's size each), which nothing removed, ever.
    {
        static std::mutex swept_lock;
        static std::vector<std::filesystem::path> swept;
        const std::lock_guard held(swept_lock);
        const std::filesystem::path folder = path.parent_path();
        if (std::find(swept.begin(), swept.end(), folder) == swept.end()) {
            swept.push_back(folder);
            const std::filesystem::path any(".qilin.tmp.cache."), own(".qilin.tmp.cache." + std::to_string(pid) + ".");
            std::error_code ec;
            for (std::filesystem::directory_iterator it(folder.empty() ? std::filesystem::path(".") : folder, ec), end; !ec && it != end;
                 it.increment(ec)) {
                const auto name = it->path().filename().native();  // (native: a name the code page can't hold doesn't throw)
                if (name.starts_with(any.native()) && !name.starts_with(own.native())) {
                    std::error_code ignored;
                    std::filesystem::remove(it->path(), ignored);
                }
            }
        }
    }
    std::filesystem::path temporary;
    std::FILE* file = nullptr;
    for (unsigned attempt = 0; attempt < 32 && !file; ++attempt) {
        temporary = path.parent_path() / (".qilin.tmp.cache." + std::to_string(pid) + "." + std::to_string(serial.fetch_add(1)));
#ifdef _WIN32
        file = _wfopen(temporary.c_str(), L"wbx");
#else
        file = std::fopen(temporary.c_str(), "wbx");
#endif
        if (!file && errno != EEXIST) break;
    }
    if (!file) return false;
#if !defined(_WIN32)
    // Not kept across an exec, as qilin::rt::open_file's: a reset starts the game again in this process.
    (void)fcntl(fileno(file), F_SETFD, FD_CLOEXEC);
#endif
    bool ok = write_contents(file) && std::fflush(file) == 0;
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(file)) == 0;
#else
    if (ok) ok = sync_descriptor(fileno(file));
#endif
    if (std::fclose(file) != 0) ok = false;
    if (ok) {
#ifdef _WIN32
        // A replacement fails for a moment with ACCESS_DENIED or SHARING_VIOLATION while the file it
        // replaces is held: by another writer's rename to the same name (two at once fail this way on
        // some volumes every time), a virus scanner or the search indexer reading the new file. Tried
        // again for up to a second, not for a folder in its place. (One such moment failed the write.)
        for (int tries = 0;; ++tries) {
            ok = MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
            if (ok || tries == 100) break;
            const DWORD error = GetLastError();
            const DWORD attributes = GetFileAttributesW(path.c_str());
            if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION) ||
                (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)))
                break;
            Sleep(10);
        }
#else
        std::error_code ec;
        std::filesystem::rename(temporary, path, ec);
        ok = !ec;
        if (ok) {
            const auto parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
            const int directory = open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (directory >= 0) { (void)sync_descriptor(directory); close(directory); }
        }
#endif
    }
    if (!ok) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
    }
    return ok;
}

bool put(std::FILE* file, std::string_view bytes) {
    return bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
}

// The seal: the mark, the length, the hash and eight zero bytes (the bytes after it as aligned as the
// file's own), in this computer's byte order: the file is only ever this computer's.
constexpr std::string_view kSeal = "QILSEAL1";
constexpr size_t kSealBytes = 32;

// Eight bytes at a time (a cache can be 80 MB), each step undoable, so no one changed byte goes unseen.
uint64_t hash_of(std::string_view bytes) {
    uint64_t h = 0x9E3779B97F4A7C15u ^ bytes.size();
    for (size_t at = 0; at < bytes.size(); at += 8) {
        uint64_t word = 0;
        std::memcpy(&word, bytes.data() + at, bytes.size() - at < 8 ? bytes.size() - at : 8);
        h = (h ^ word) * 0x9FB21C651E98DF25u;
        h ^= h >> 32;
    }
    return h;
}
// Whether the file is `seal` and `bytes` already, byte for byte. (A changed cache mostly differs in the seal.)
bool holds(const std::filesystem::path& path, std::string_view seal, std::string_view bytes) {
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) != seal.size() + bytes.size() || ec) return false;
    std::ifstream file(path, std::ios::binary);
    std::array<char, 65536> block;
    for (std::string_view part : {seal, bytes})
        while (!part.empty()) {
            const size_t n = std::min(part.size(), block.size());
            if (!file.read(block.data(), static_cast<std::streamsize>(n)) || std::memcmp(block.data(), part.data(), n) != 0) return false;
            part.remove_prefix(n);
        }
    return true;
}
}  // namespace

bool write(const std::filesystem::path& path, std::string_view bytes) {
    return replace(path, [&](std::FILE* file) { return put(file, bytes); });
}

bool write_sealed(const std::filesystem::path& path, std::string_view bytes) {
    char seal[kSealBytes] = {};
    const uint64_t numbers[2] = {bytes.size(), hash_of(bytes)};
    std::memcpy(seal, kSeal.data(), kSeal.size());
    std::memcpy(seal + kSeal.size(), numbers, sizeof numbers);
    // The same again (every pipeline came out of the cache: most runs of a game played before): tens of
    // megabytes were written and synced for nothing, at each save.
    if (valid_path(path) && holds(path, {seal, sizeof seal}, bytes)) return true;
    return replace(path, [&](std::FILE* file) { return put(file, {seal, sizeof seal}) && put(file, bytes); });
}

std::optional<std::string_view> unsealed(std::string_view file) {
    if (!file.starts_with(kSeal)) return file;
    if (file.size() < kSealBytes) return std::nullopt;
    uint64_t numbers[2];
    std::memcpy(numbers, file.data() + kSeal.size(), sizeof numbers);
    const std::string_view bytes = file.substr(kSealBytes);
    if (numbers[0] != bytes.size() || numbers[1] != hash_of(bytes)) return std::nullopt;
    return bytes;
}

// Keep a key journal whole on failure, so the producer can retry every byte
// without appending a duplicate prefix or a second header after a short write.
// The renderer's saver serializes journal updates.
bool append(const std::filesystem::path& path, std::string_view bytes) {
    if (!valid_path(path)) return false;
    if (bytes.empty()) return true;
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) return false;
    if (!exists) return write(path, bytes);
    if (!std::filesystem::is_regular_file(path, ec) || ec) return false;
    // Appended in place, and cut back to its old length on any failure: it was copied whole into a
    // new file for every batch, so each save read and wrote everything saved before it.
#ifdef _WIN32
    std::FILE* file = _wfopen(path.c_str(), L"r+b");
#else
    std::FILE* file = std::fopen(path.c_str(), "r+b");
#endif
    if (!file) return false;
#ifdef _WIN32
    const bool at_end = _fseeki64(file, 0, SEEK_END) == 0;
    const long long old = at_end ? _ftelli64(file) : -1;
#else
    (void)fcntl(fileno(file), F_SETFD, FD_CLOEXEC);
    // Unbuffered: a failed write's bytes left in the stream's buffer were written again by fclose,
    // after the cut back, past the file's end (a hole of zeros, then part of the batch).
    (void)std::setvbuf(file, nullptr, _IONBF, 0);
    const bool at_end = fseeko(file, 0, SEEK_END) == 0;
    const long long old = at_end ? static_cast<long long>(ftello(file)) : -1;
#endif
    if (old < 0) {
        std::fclose(file);
        return false;
    }
    bool ok = put(file, bytes) && std::fflush(file) == 0;
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(file)) == 0;
    if (!ok) (void)_chsize_s(_fileno(file), old);
#else
    if (ok) ok = sync_descriptor(fileno(file));
    if (!ok) {
        std::clearerr(file);
        (void)!ftruncate(fileno(file), static_cast<off_t>(old));
    }
#endif
    if (std::fclose(file) != 0) ok = false;
    return ok;
}

}  // namespace qilin::host::cache_file

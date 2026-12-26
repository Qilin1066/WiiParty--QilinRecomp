#include "qilin/host/cache_file.hpp"

#include <cstdio>
#include <fstream>
#include <string>
#include <chrono>
#include <iterator>
#include <thread>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {
int failures = 0;
void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); ++failures; }
}
std::string read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
}

int main() {
    namespace fs = std::filesystem;
    namespace cache = qilin::host::cache_file;
    // Named by the process too: the clock alone (100 ns steps on Windows, one clock for every process)
    // gave two copies started together, as parallel CTest runs do, the same folder.
#ifdef _WIN32
    const int pid = _getpid();
#else
    const int pid = static_cast<int>(getpid());
#endif
    const auto root = fs::temp_directory_path() / ("qilin-cache-file-" + std::to_string(pid) + "-" +
                                                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    if (!fs::create_directory(root, ec)) return 1;
    const auto path = root / fs::path(u8"cache-\u00e9-\u4fdd\u5b58.bin"), blocked = root / "blocked";
    check(cache::write(path, "old") && cache::write(path, "new") && read(path) == "new", "replace a cache completely");
    check(cache::append(path, "tail") && read(path) == "newtail", "append a whole key batch");
    auto bad_name = path.native();
    bad_name.push_back(fs::path::value_type{});
    bad_name += fs::path("ignored").native();
    const fs::path bad_path(bad_name);
    check(!cache::write(bad_path, "bad") && read(path) == "newtail",
          "a cache destination with an embedded NUL does not replace the file before it");
    check(cache::write(path, "newtail"), "restore the fixture before checking append");
    check(!cache::append(bad_path, "bad") && read(path) == "newtail",
          "a journal path with an embedded NUL does not append to the file before it");
    check(cache::write(path, "newtail"), "restore the fixture after checking invalid paths");
    check(fs::create_directory(blocked), "create blocked destination");
    check(!cache::write(blocked, "bad") && !cache::append(blocked, "bad") && fs::is_directory(blocked),
          "failed writes preserve their destination");
    check(!cache::write(root / "missing" / "cache", "bad") && read(path) == "newtail", "missing parent does not alter another cache");
    check(fs::remove(blocked), "remove blocked destination");
    check(cache::append(blocked, "retry") && read(blocked) == "retry", "failed destinations can be retried");
    {
        // The same bytes again aren't written again (the file keeps its time); others are, of the same length
        // too, and so is a file damaged since, whose seal is right.
        const fs::path sealed = root / "sealed.bin";
        const std::string pipelines(200000, 'p');
        std::string changed = pipelines;
        changed[150000] = 'q';
        const auto set_old = [&] {
            const auto old = fs::file_time_type::clock::now() - std::chrono::hours(5);
            fs::last_write_time(sealed, old);
            return fs::last_write_time(sealed);
        };
        const auto holds = [&](const std::string& bytes) { return cache::unsealed(read(sealed)) == std::string_view(bytes); };
        check(cache::write_sealed(sealed, pipelines) && holds(pipelines), "a sealed file is written");
        auto old = set_old();
        check(cache::write_sealed(sealed, pipelines) && fs::last_write_time(sealed) == old, "the same bytes aren't written again");
        check(cache::write_sealed(sealed, changed) && fs::last_write_time(sealed) != old && holds(changed), "others of that length are");
        std::fstream(sealed, std::ios::binary | std::ios::in | std::ios::out).seekp(100000).put('x');
        old = set_old();
        check(cache::write_sealed(sealed, changed) && fs::last_write_time(sealed) != old && holds(changed), "a damaged file is written again");
        fs::remove(sealed, ec);
    }
    const std::string first(10000, 'a'), second(10000, 'b');
    bool first_ok = false, second_ok = false;
    std::thread a([&] { first_ok = cache::write(path, first); });
    std::thread b([&] { second_ok = cache::write(path, second); });
    a.join(); b.join();
    const auto result = read(path);
    check(first_ok && second_ok && (result == first || result == second), "concurrent replacements use separate temporaries");
    for (const auto& entry : fs::directory_iterator(root))
        check(entry.path().filename().native().find(fs::path(".tmp.").native()) == fs::path::string_type::npos, "no temporary files remain");
    // Sealed: what was written comes back; a changed or cut file doesn't; an earlier version's, unsealed, as it is.
    check(cache::write_sealed(path, first) && read(path).size() > first.size() && cache::unsealed(read(path)).has_value(), "a sealed cache is written");
    {
        std::string whole = read(path);
        check(cache::unsealed(whole).value_or("") == first, "a sealed cache is read as written");
        whole[whole.size() / 2] ^= 1;
        check(!cache::unsealed(whole), "one changed bit is seen");
        whole[whole.size() / 2] ^= 1;
        check(!cache::unsealed(std::string_view(whole).substr(0, whole.size() - 1)), "a cut file is seen");
        check(!cache::unsealed(std::string_view(whole).substr(0, 12)), "a file cut within its seal is seen");
        check(cache::unsealed("an older cache").value_or("") == "an older cache", "a file without the seal is given as it is");
        check(cache::write_sealed(path, "") && cache::unsealed(read(path)) == std::string_view{}, "an empty cache can be sealed");
    }
    fs::remove(path, ec);
    fs::remove(blocked, ec);
    fs::remove(root, ec);
    return failures ? 1 : 0;
}

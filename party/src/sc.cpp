// The console settings (revolution/sc) this port's Wii reports (sc.hpp): what
// a USA console's SYSCONF holds, with the aspect ratio, language, sound and
// the Wii Remote's settings from wii-remote.txt. Nothing is read from a
// SYSCONF file; SCInit's load of it finishes at once.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "boot.hpp"
#include "game.hpp"
#include "modules.hpp"
#include "os.hpp"
#include "sc.hpp"
#include "sdk.hpp"
#include "qilin/host/paths.hpp"
#include "qilin/path.hpp"
#include "qilin/rt/file.hpp"
#include "qilin/rt/file_worker.hpp"

namespace party {
namespace rt = qilin::rt;
using rt::Cpu;

namespace {

ConsoleSettings g_settings;

}  // namespace

uint32_t product_area() {
    switch (area_of(game().id)) {
    case Area::japan: return 0;
    case Area::europe: return 2;
    case Area::korea: return 7;
    case Area::usa: break;
    }
    return kProductAreaUsa;
}
uint32_t eu_rgb60() { return area_of(game().id) == Area::europe ? 1 : 0; }

namespace {

// The language asked for if the disc has it (its description's, else its region's: game.hpp),
// else the disc's first (English on the USA disc): a game given one it has no text for shows
// none.
uint32_t language() {
    const auto have = game().languages;
    for (uint8_t l : have)
        if (l == g_settings.language) return l;
    return have.empty() ? 1 : have[0];
}

void SCInit(Cpu&) {}
void SCCheckStatus(Cpu& c) { c.r[3] = 0; }  // SC_STATUS_READY
void SCGetAspectRatio(Cpu& c) { c.r[3] = g_settings.widescreen ? 1 : 0; }  // SC_ASPECT_RATIO_16x9 or 4x3
void SCGetEuRgb60Mode(Cpu& c) { c.r[3] = eu_rgb60(); }
void SCGetLanguage(Cpu& c) { c.r[3] = language(); }
void SCGetProgressiveMode(Cpu& c) { c.r[3] = kProgressive; }
void SCGetSoundMode(Cpu& c) { c.r[3] = g_settings.sound; }
void SCGetProductArea(Cpu& c) { c.r[3] = product_area(); }
void SCGetDisplayOffsetH(Cpu& c) { c.r[3] = 0; }  // the picture's sideways shift: none
// () -> u32: the clock's offset, here none. (It takes no argument: a zero went to whatever address r3
// held from before, over the game's own memory, and the bias read as 1.)
void SCGetCounterBias(Cpu& c) { c.r[3] = 0; }
void SCGetBtDpdSensibility(Cpu& c) { c.r[3] = g_settings.ir_sensitivity; }
void SCGetWpadSensorBarPosition(Cpu& c) { c.r[3] = g_settings.sensor_bar_top ? 1 : 0; }
void SCGetWpadSpeakerVolume(Cpu& c) { c.r[3] = g_settings.speaker_volume; }
// The setters return TRUE, as the SDK's (SCReplaceU8Item's answer): the argument was left in r3, so
// a volume or mode of 0 read as a failure.
void SCSetWpadSpeakerVolume(Cpu& c) {  // (volume): the HOME Button Menu's, kept in wii-remote.txt
    keep_wii_remote(static_cast<uint8_t>(c.r[3] > 127 ? 127 : c.r[3]), g_settings.rumble);
    c.r[3] = 1;
}
void SCGetWpadMotorMode(Cpu& c) { c.r[3] = g_settings.rumble ? 1 : 0; }
void SCSetWpadMotorMode(Cpu& c) {
    keep_wii_remote(g_settings.speaker_volume, c.r[3] != 0);
    c.r[3] = 1;
}
// The rest of SYSCONF the game reads or writes. Wii Party links these; their lifted bodies read the
// console's settings that SCInit (replaced) never loads, and SCFlushAsync wrote them to the flash.
// SCGetIdleMode(SCIdleModeInfo* {u8 wc24, u8 slot light}) -> TRUE: no WiiConnect24 standby.
void SCGetIdleMode(Cpu& c) {
    const uint32_t out = c.r[3];
    if (out < 0x80000000u || !physical_in_memory(out, 2)) {
        c.r[3] = 0;
        return;
    }
    rt::poke8(0x80000000u | (out & 0x1FFFFFFFu), 0);
    rt::poke8((0x80000000u | (out & 0x1FFFFFFFu)) + 1, 0);
    c.r[3] = 1;
}
void SCGetScreenSaverMode(Cpu& c) { c.r[3] = 1; }  // on, the console's own (the dimming itself isn't, vi.cpp)
// SCGetBtDeviceInfoArray(SCBtDeviceInfoArray*) -> TRUE: no remotes paired with the console (the
// runtime's remotes need none); SCSetBtDeviceInfoArray is taken and kept nowhere.
constexpr uint32_t kBtDeviceInfoArray = 0x461;  // BT.DINF's size: the count, 16 remotes, 6 guests
void SCGetBtDeviceInfoArray(Cpu& c) {
    const uint32_t out = c.r[3];
    if (out < 0x80000000u || !physical_in_memory(out, kBtDeviceInfoArray)) {
        c.r[3] = 0;
        return;
    }
    std::memset(rt::guest_ptr(0x80000000u | (out & 0x1FFFFFFFu)), 0, kBtDeviceInfoArray);
    c.r[3] = 1;
}
void SCSetBtDeviceInfoArray(Cpu& c) { c.r[3] = 1; }
// SCFlushAsync(callback(SCStatus)): the settings the game changed are the session's here (the
// settings file is the player's): done, SC_STATUS_OK, as the flash write's interrupt would say.
void SCFlushAsync(Cpu& c) {
    if (const uint32_t cb = c.r[3]) post_interrupt([cb](Cpu& cc) { guest_callback(cc, cb, 0, 0); });
}
// MPLS.MOVIE (Wii Sports Resort): whether the MotionPlus introduction movie has
// been shown. Not yet, the game hands over to the movie (OSExecl, exec.cpp),
// which here marks it shown and starts the game again.
void SCGetMplsMoviePlay(Cpu& c) { c.r[3] = mpls_movie_seen() ? 1 : 0; }
// The WiiConnect24 terms (EULA): not agreed to, as on a console that has never
// been online. The simple address (the console's region for online services):
// none set, so the call says it found nothing (FALSE).
void SCGetEULA(Cpu& c) { c.r[3] = 0; }
void SCGetSimpleAddressRegionIdHi(Cpu& c) { c.r[3] = 0; }  // (u8* id) -> BOOL

const Hle kReplacements[] = {
    {"SCInit", SCInit},
    {"SCCheckStatus", SCCheckStatus},
    {"SCGetAspectRatio", SCGetAspectRatio},
    {"SCGetEuRgb60Mode", SCGetEuRgb60Mode},
    {"SCGetLanguage", SCGetLanguage},
    {"SCGetProgressiveMode", SCGetProgressiveMode},
    {"SCGetSoundMode", SCGetSoundMode},
    {"SCGetProductArea", SCGetProductArea},
    {"SCGetDisplayOffsetH", SCGetDisplayOffsetH},
    {"SCGetCounterBias", SCGetCounterBias},
    {"SCGetBtDpdSensibility", SCGetBtDpdSensibility},
    {"SCGetWpadSensorBarPosition", SCGetWpadSensorBarPosition},
    {"SCGetWpadSpeakerVolume", SCGetWpadSpeakerVolume},
    {"SCSetWpadSpeakerVolume", SCSetWpadSpeakerVolume},
    {"SCGetWpadMotorMode", SCGetWpadMotorMode},
    {"SCSetWpadMotorMode", SCSetWpadMotorMode},
    {"SCGetIdleMode", SCGetIdleMode},
    {"SCGetScreenSaverMode", SCGetScreenSaverMode},
    {"SCGetBtDeviceInfoArray", SCGetBtDeviceInfoArray},
    {"SCSetBtDeviceInfoArray", SCSetBtDeviceInfoArray},
    {"SCFlushAsync", SCFlushAsync},
    {"SCGetMplsMoviePlay", SCGetMplsMoviePlay},
    {"SCGetEULA", SCGetEULA},
    {"SCGetSimpleAddressRegionIdHi", SCGetSimpleAddressRegionIdHi},
};

}  // namespace

namespace {
// wii-remote.txt: what a Wii keeps in its system settings about the Wii Remote (WiiSports-WiiPlay
// QilinRecomp's file). A SYSCONF in the data folder isn't read: earlier versions' games wrote one there
// that held nothing of the player's.
bool g_remote_loaded = false;
std::filesystem::path wii_remote_file() { return qilin::host::user_folder() / "wii-remote.txt"; }

std::string trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return std::string(s);
}

std::string wii_remote_text() {
    const ConsoleSettings& s = g_settings;
    return
        "# The Wii Remote settings a Wii keeps in its system settings (the Wii Menu's \"Sensor Bar\" and\n"
        "# \"Wii Remote Settings\" pages). Edit them here while the game is closed; the HOME Button Menu's\n"
        "# volume and rumble are written back here.\n"
        "#   sensor_bar: below or above (where the sensor bar sits: the pointer is aimed accordingly)\n"
        "#   ir_sensitivity: 1 to 5 (the Wii Menu's default is 3)\n"
        "#   rumble: on or off\n"
        "#   speaker_volume: 0 to 127 (the Wii Menu's default is 88)\n"
        "sensor_bar = " + std::string(s.sensor_bar_top ? "above" : "below") + "\n"
        "ir_sensitivity = " + std::to_string(s.ir_sensitivity) + "\n"
        "rumble = " + std::string(s.rumble ? "on" : "off") + "\n"
        "speaker_volume = " + std::to_string(s.speaker_volume) + "\n";
}

bool write_wii_remote_file() { return qilin::rt::write_file_atomically(wii_remote_file(), wii_remote_text()); }

void load_wii_remote_settings() {
    if (std::exchange(g_remote_loaded, true)) return;
    std::string bytes;
    const std::filesystem::path file = wii_remote_file();
    if (!qilin::rt::read_file(file, bytes)) {
        if (!write_wii_remote_file()) rt::log("console: %s can't be written", qilin::utf8_path(file).c_str());
        return;
    }
    size_t line_start = 0;
    unsigned line_number = 0;
    while (line_start < bytes.size()) {
        size_t line_end = bytes.find('\n', line_start);
        if (line_end == std::string::npos) line_end = bytes.size();
        const std::string line = trimmed(std::string_view(bytes).substr(line_start, line_end - line_start));
        line_start = line_end + 1;
        ++line_number;
        if (line.empty() || line[0] == '#') continue;
        const size_t equals = line.find('=');
        const std::string key = equals == std::string::npos ? line : trimmed(std::string_view(line).substr(0, equals));
        const std::string value = equals == std::string::npos ? std::string() : trimmed(std::string_view(line).substr(equals + 1));
        char* end = nullptr;
        const long number = std::strtol(value.c_str(), &end, 10);
        const bool is_number = !value.empty() && end && *end == 0;
        bool ok = true;
        if (key == "sensor_bar") {
            ok = value == "above" || value == "below" || value == "top" || value == "bottom";
            if (ok) g_settings.sensor_bar_top = value == "above" || value == "top";
        } else if (key == "ir_sensitivity") {
            ok = is_number && number >= 1 && number <= 5;
            if (ok) g_settings.ir_sensitivity = static_cast<uint8_t>(number);
        } else if (key == "rumble") {
            ok = value == "on" || value == "off";
            if (ok) g_settings.rumble = value == "on";
        } else if (key == "speaker_volume") {
            ok = is_number && number >= 0 && number <= 127;
            if (ok) g_settings.speaker_volume = static_cast<uint8_t>(number);
        } else {
            ok = false;
        }
        if (!ok) rt::log("console: %s line %u (\"%s\") isn't understood: left as it was", qilin::utf8_path(file).c_str(), line_number, line.c_str());
    }
}


// Written by the file worker (file_worker.hpp), as they are now: the game's thread asks.
void keep_wii_remote_settings() {
    if (!g_remote_loaded) return;  // (a test's settings, no player's)
    qilin::rt::file_worker().post([file = wii_remote_file(), text = wii_remote_text()] {
        if (!qilin::rt::write_file_atomically(file, text))
            rt::log("console: the Wii Remote settings can't be written to %s: the change lasts until the game closes",
                    qilin::utf8_path(file).c_str());
    });
}
}  // namespace

void keep_wii_remote(uint8_t volume, bool rumble) {
    volume = volume > 127 ? uint8_t{127} : volume;
    if (volume == g_settings.speaker_volume && rumble == g_settings.rumble) return;
    g_settings.speaker_volume = volume;
    g_settings.rumble = rumble;
    keep_wii_remote_settings();
}

void set_console_settings(const ConsoleSettings& settings) { g_settings = settings; }
const ConsoleSettings& console_settings() { return g_settings; }

// The settings file's [console] (main.cpp): language, widescreen, sound.
void set_console(unsigned wanted, bool widescreen, unsigned sound) {
    g_settings.language = static_cast<uint8_t>(wanted);
    g_settings.widescreen = widescreen;
    g_settings.sound = static_cast<uint8_t>(sound);
    load_wii_remote_settings();
    // A language the disc has no text for (the file's language = 2 on a USA disc) is the disc's first:
    // said in the log, as the game then reads another language than the settings name.
    if (const uint32_t used = language(); used != wanted) {
        static constexpr const char* kNames[] = {"Japanese", "English", "German", "French", "Spanish", "Italian", "Dutch"};
        const auto name = [](uint32_t l) { return l < std::size(kNames) ? kNames[l] : "unknown"; };
        std::string have;
        for (uint8_t l : game().languages) have += std::string(have.empty() ? "" : ", ") + name(l);
        rt::log("settings: [console] language = %u (%s) isn't on this disc (it has %s): the game reads %s", wanted, name(wanted),
                have.c_str(), name(used));
    }
}

std::span<const rt::Provided> sc_replacements() {
    static const auto list = resolve(kReplacements);
    return list;
}

namespace {
std::filesystem::path mpls_movie_mark() { return qilin::host::user_folder() / "mpls_movie_seen"; }
}  // namespace
bool mpls_movie_seen() {
    std::error_code ec;
    if (std::filesystem::exists(mpls_movie_mark(), ec)) return true;
    // (A mark that couldn't be written, said in the restarted process's environment: else the game
    // asked for the movie at every start, restarting for ever.)
    const char* said = std::getenv("QILIN_MPLS_MOVIE_SEEN");
    return said && *said == '1';
}
void set_mpls_movie_seen() {
    FILE* f = rt::open_file(mpls_movie_mark(), "wb");
    if (f && std::fclose(f) == 0) return;
    rt::log("the MotionPlus movie's mark can't be written in the user folder: kept for this run only");
#if defined(_WIN32)
    _putenv_s("QILIN_MPLS_MOVIE_SEEN", "1");
#else
    setenv("QILIN_MPLS_MOVIE_SEEN", "1", 1);
#endif
}

}  // namespace party

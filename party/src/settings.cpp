#include "settings.hpp"
#include "qilin/host/settings_storage.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <locale>
#include <map>
#include <mutex>
#include <string_view>
#include <system_error>

#include "game.hpp"
#include "qilin/host/pad.hpp"
#include "qilin/rt/system.hpp"
#include "qilin/rt/file.hpp"
#include "qilin/path.hpp"
#include <set>

namespace party {
namespace host = qilin::host;

namespace {

constexpr const char* kControlNames[kControlCount] = {
    "up", "down", "left", "right", "one", "two", "a", "plus", "minus", "home",
    "b", "c", "z", "stick_up", "stick_down", "stick_left", "stick_right",
    "swing_left", "swing_right", "swing_up", "swing_down", "thrust", "nunchuk_thrust", "flick", "shake",
    "twist_left", "twist_right", "tilt_forward", "tilt_back", "sideways", "recentre", "mute"};
constexpr const char* kControlLabels[kControlCount] = {
    "Up", "Down", "Left", "Right", "1", "2", "A", "+", "-", "Home",
    "B (trigger)", "Nunchuk C", "Nunchuk Z", "Nunchuk stick up", "Nunchuk stick down", "Nunchuk stick left", "Nunchuk stick right",
    "Swing left", "Swing right", "Swing up (bowl, underhand)", "Swing down (overhead)", "Thrust (punch, cue)",
    "Nunchuk thrust (left punch)", "Flick up (pull, jump)", "Shake", "Twist left", "Twist right",
    "Tilt forward (lean on)", "Tilt back (guard up)",
    "Hold sideways (switch)", "Point at the middle",
    "Sound off or on"};
struct PadName {
    const char* name;   // in the file
    const char* label;  // in the menu
    uint32_t bit;
};
constexpr const char* kColourAids[] = {"off", "protan", "deutan", "tritan"};
constexpr PadName kPadNames[] = {
    {"Up", "Pad Up", host::kPadUp},       {"Down", "Pad Down", host::kPadDown},  {"Left", "Pad Left", host::kPadLeft},
    {"Right", "Pad Right", host::kPadRight}, {"A", "Pad A", host::kPadA},           {"B", "Pad B", host::kPadB},
    {"X", "Pad X", host::kPadX},          {"Y", "Pad Y", host::kPadY},           {"Start", "Pad Start", host::kPadStart},
    {"Back", "Pad Back", host::kPadBack}, {"Guide", "Pad Guide", host::kPadGuide},
    {"LB", "Pad LB", host::kPadLB},       {"RB", "Pad RB", host::kPadRB},        {"LT", "Pad LT", host::kPadLT},
    {"RT", "Pad RT", host::kPadRT},       {"L3", "Pad L3", host::kPadL3},        {"R3", "Pad R3", host::kPadR3},
    {"Misc", "Pad Share", host::kPadMisc},  {"P1", "Pad paddle P1", host::kPadP1}, {"P2", "Pad paddle P2", host::kPadP2},
    {"P3", "Pad paddle P3", host::kPadP3},  {"P4", "Pad paddle P4", host::kPadP4}, {"Touchpad", "Pad touchpad", host::kPadTouchpad},
};

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}
std::string lower(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

// A list of inputs split at its commas. The comma key is written key:, (the settings menu binds it
// by its SDL name): a "key:" that a comma ends, with nothing but spaces before the next comma or
// the end, takes that comma as its name. So does "key:Keypad" (the keypad's comma is "Keypad ,").
std::vector<std::string> input_items(const std::string& value) {
    std::vector<std::string> items;
    for (size_t at = 0;;) {
        size_t comma = value.find(',', at);
        std::string item = value.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        if (comma != std::string::npos && (lower(trim(item)) == "key:" || lower(trim(item)) == "key:keypad")) {
            const size_t next = value.find(',', comma + 1);
            if (trim(value.substr(comma + 1, next == std::string::npos ? std::string::npos : next - comma - 1)).empty())
                item += ',', comma = next;
        }
        items.push_back(std::move(item));
        if (comma == std::string::npos) return items;
        at = comma + 1;
    }
}

bool parse_binding(const std::string& text, Binding& b, std::string& why) {
    const std::string t = trim(text);
    const std::string l = lower(t);
    if (l == "mouse" || l == "mouse:left" || l == "mouse:right" || l == "mouse:middle") {
        b = {Binding::kMouse, l == "mouse:right" ? host::kPadMouseRight : l == "mouse:middle" ? host::kPadMouseMiddle : 0u, {}};
        return true;
    }
    const size_t colon = t.find(':');
    if (colon == std::string::npos) {
        why = "'" + t + "' isn't an input: write pad:<button>, key:<key> or mouse";
        return false;
    }
    const std::string kind = lower(trim(t.substr(0, colon))), name = trim(t.substr(colon + 1));
    if (kind == "pad") {
        // "pad:LB+Up": buttons held together (a chord: controls.cpp), each named as alone.
        uint32_t mask = 0;
        for (size_t at = 0; at <= name.size();) {
            const size_t end = std::min(name.find('+', at), name.size());
            const std::string part = lower(trim(name.substr(at, end - at)));
            uint32_t bit = 0;
            for (const PadName& p : kPadNames)
                if (part == lower(p.name)) bit = p.bit;
            if (!bit) {
                why = "'" + trim(name.substr(at, end - at)) + "' isn't a pad button (Up Down Left Right A B X Y Start Back Guide LB RB LT RT L3 R3 Misc P1 P2 P3 P4 Touchpad; LB+Up for two together)";
                return false;
            }
            mask |= bit;
            at = end + 1;
        }
        b = {Binding::kPad, mask, {}};
        return true;
    }
    if (kind == "key") {
        if (name.empty()) {
            why = "key: needs a key's name";
            return false;
        }
        if (key_reserved(name)) {
            why = "key:" + name + " is kept for the program (Escape and F1 open the settings menu, F3 the frame times, F9 a capture for a report, F11 is full screen)";
            return false;
        }
        b = {Binding::kKey, 0, name};
        return true;
    }
    why = "'" + kind + "' isn't a kind of input (pad, key, mouse)";
    return false;
}

Binding pad(uint32_t bit) { return {Binding::kPad, bit, {}}; }
Binding key(const char* name) { return {Binding::kKey, 0, name}; }

const char* scaling_name(host::Scaling s) {
    switch (s) {
        case host::Scaling::integer: return "integer";
        case host::Scaling::stretch: return "stretch";
        case host::Scaling::fit: break;
    }
    return "fit";
}

const char* fsr3_name(Fsr3 f) {
    switch (f) {
        case Fsr3::native: return "native";
        case Fsr3::quality: return "quality";
        case Fsr3::balanced: return "balanced";
        case Fsr3::performance: return "performance";
        case Fsr3::off: break;
    }
    return "off";
}

}  // namespace

const char* control_name(Control c) { return kControlNames[c]; }
const char* control_label(Control c) { return kControlLabels[c]; }

const char* pad_button_name(uint32_t bit) {
    for (const PadName& p : kPadNames)
        if (p.bit == bit) return p.name;
    return nullptr;
}

bool key_reserved(const std::string& name) {
    const std::string l = lower(trim(name));
    return l == "escape" || l == "f1" || l == "f3" || l == "f9" || l == "f11";
}

std::string binding_text(const Binding& b) {
    switch (b.kind) {
        case Binding::kMouse: return b.pad == host::kPadMouseRight ? "mouse:right" : b.pad == host::kPadMouseMiddle ? "mouse:middle" : "mouse";
        case Binding::kKey: return "key:" + b.key;
        case Binding::kPad: {
            std::string out;
            for (const PadName& p : kPadNames)
                if (b.pad & p.bit) out += (out.empty() ? "pad:" : "+") + std::string(p.name);
            return out.empty() ? "?" : out;
        }
    }
    return "?";
}

std::string binding_label(const Binding& b) {
    switch (b.kind) {
        case Binding::kMouse: return b.pad == host::kPadMouseRight ? "Mouse right" : b.pad == host::kPadMouseMiddle ? "Mouse middle" : "Mouse";
        case Binding::kKey: return b.key;
        case Binding::kPad: {
            std::string out;
            for (const PadName& p : kPadNames)
                if (b.pad & p.bit) out += (out.empty() ? "" : " + ") + std::string(p.label);
            return out.empty() ? "?" : out;
        }
    }
    return "?";
}

Settings default_settings() {
    Settings s;
    s.controls[kCtlUp] = {pad(host::kPadUp), key("Up")};
    s.controls[kCtlDown] = {pad(host::kPadDown), key("Down")};
    s.controls[kCtlLeft] = {pad(host::kPadLeft), key("Left")};
    s.controls[kCtlRight] = {pad(host::kPadRight), key("Right")};
    s.controls[kCtlOne] = {pad(host::kPadX), key("1")};
    s.controls[kCtlTwo] = {pad(host::kPadY), key("2")};
    s.controls[kCtlA] = {pad(host::kPadA), {Binding::kMouse, 0, {}}, key("Space")};
    s.controls[kCtlPlus] = {pad(host::kPadStart), key("Return")};
    s.controls[kCtlMinus] = {pad(host::kPadBack), key("Backspace")};
    // (LB with Start as well: the Guide button is often taken by the system or Steam before the game sees it.)
    s.controls[kCtlHome] = {pad(host::kPadGuide), pad(host::kPadLB | host::kPadStart), key("H")};
    s.controls[kCtlB] = {pad(host::kPadB), {Binding::kMouse, host::kPadMouseRight, {}}, key("Left Shift")};
    // (Wii Party's minigames take no Nunchuk: the shoulder buttons make the strokes every player
    // needs, and the Nunchuk's C and Z, with one plugged in, are the keyboard's.)
    s.controls[kCtlC] = {key("C")};
    s.controls[kCtlZ] = {key("Z")};
    s.controls[kCtlStickUp] = {key("W")};
    s.controls[kCtlStickDown] = {key("S")};
    s.controls[kCtlStickLeft] = {key("A")};
    s.controls[kCtlStickRight] = {key("D")};
    // (LB with the cross pad: a swing, for every player on a controller; LB alone still turns the remote sideways.)
    s.controls[kCtlSwingLeft] = {pad(host::kPadLB | host::kPadLeft), key("J")};
    s.controls[kCtlSwingRight] = {pad(host::kPadLB | host::kPadRight), key("L")};
    s.controls[kCtlSwingUp] = {pad(host::kPadLB | host::kPadUp), key("I")};
    s.controls[kCtlSwingDown] = {pad(host::kPadLB | host::kPadDown), key("K")};
    s.controls[kCtlThrust] = {pad(host::kPadR3), key("U")};
    s.controls[kCtlNunchukThrust] = {key("O")};
    s.controls[kCtlFlick] = {key("Y")};
    s.controls[kCtlShake] = {pad(host::kPadRB), key("G")};
    s.controls[kCtlTwistLeft] = {pad(host::kPadLT), key("Q")};
    s.controls[kCtlTwistRight] = {pad(host::kPadRT), key("E")};
    s.controls[kCtlTiltForward] = {key("F")};
    s.controls[kCtlTiltBack] = {key("V")};
    s.controls[kCtlSideways] = {pad(host::kPadLB), key("Tab")};
    s.controls[kCtlRecentre] = {pad(host::kPadL3), {Binding::kMouse, host::kPadMouseMiddle, {}}, key("R")};
    return s;
}

void set_original_display(Settings& s, bool original) {
    if (original == bool(s.enhanced_display)) return;
    if (original) {
        s.enhanced_display = std::make_shared<Settings>(s);
        if (s.scaling == host::Scaling::stretch) s.scaling = host::Scaling::fit;
        s.anisotropy = 1;
        s.smaa = false;
        s.fsr = false;
        s.smooth = false;
        s.look = qilin::host::Look::plain;
        s.scale = 1;
        s.msaa = 1;
        s.fsr3 = Fsr3::off;
        s.fsr3_frame_generation = false;
        s.true_color = false;
        s.lod_bias = 0;
        s.frame_rate = FrameRate::original;
        s.texture_load = false;
        s.aspect_w = 0;
        s.aspect_h = 0;
        s.aspect_auto = false;
        s.hud_placement = Settings{}.hud_placement;
        s.draw_distance = 1;  // (the console's far plane: it stayed extended)
        return;
    }
    const auto enhanced = std::move(s.enhanced_display);
    s.scaling = enhanced->scaling;
    s.anisotropy = enhanced->anisotropy;
    s.smaa = enhanced->smaa;
    s.fsr = enhanced->fsr;
    s.smooth = enhanced->smooth;
    s.look = enhanced->look;
    s.scale = enhanced->scale;
    s.msaa = enhanced->msaa;
    s.fsr3 = enhanced->fsr3;
    s.fsr3_frame_generation = enhanced->fsr3_frame_generation;
    s.true_color = enhanced->true_color;
    s.lod_bias = enhanced->lod_bias;
    s.frame_rate = enhanced->frame_rate;
    s.texture_load = enhanced->texture_load;
    s.aspect_w = enhanced->aspect_w;
    s.aspect_h = enhanced->aspect_h;
    s.aspect_auto = enhanced->aspect_auto;
    s.hud_placement = enhanced->hud_placement;
    s.draw_distance = enhanced->draw_distance;
}

// Expand preset keys from older settings files.
static bool read_legacy_preset(Settings& s, const std::string& name) {
    if (name == "original" || name == "low-end") {  // the console's picture: 1x, its filtering (a Pi 4 does exactly this)
        // No SMAA (a full-screen pass of three, each reading the picture again) and no FSR (two more).
        s.scale = 1, s.anisotropy = 1, s.msaa = 1, s.vsync = true, s.smaa = false, s.fsr = false;
        s.true_color = name == "low-end";  // original: the console's 18-bit colour and its dither; low-end: 24 bits (no cost)
    } else if (name == "balanced") {  // twice the console's, for most computers
        s.scale = 2, s.anisotropy = 4, s.msaa = 4, s.vsync = true, s.smaa = false, s.fsr = false;
        s.true_color = true;
    } else if (name == "desktop") {  // a desktop GPU: 3x (1920x1584 frame buffer), 16x anisotropic, 4x MSAA
        s.scale = 0, s.anisotropy = 16, s.msaa = 4, s.vsync = true;  // scale: auto (the screen's height)
        s.true_color = true;
    } else {
        return false;
    }
    return true;
}

void apply_preset(Settings& s, const std::string& name) {
    const bool vsync = s.vsync;  // (the player's own choice, or "Least delay"'s: no preset undoes it)
    if (!read_legacy_preset(s, name)) return;
    s.vsync = vsync;
    const bool desktop = name == "desktop";
    s.fsr3 = Fsr3::off;
    s.fsr3_frame_generation = false;
    s.aspect_w = s.aspect_h = 0;
    s.aspect_auto = name != "low-end";
    s.frame_rate = desktop ? FrameRate::display : FrameRate::original;
}

void reset_picture(Settings& s) {
    const Settings d = default_settings();
    s.aspect_w = d.aspect_w, s.aspect_h = d.aspect_h, s.aspect_auto = d.aspect_auto;
    s.hud = d.hud, s.hud_placement = d.hud_placement, s.hud_inset_x = d.hud_inset_x, s.hud_inset_y = d.hud_inset_y;
    s.scaling = d.scaling, s.smooth = d.smooth, s.smaa = d.smaa, s.fsr = d.fsr, s.sharpness = d.sharpness;
    s.look = d.look, s.scanlines = d.scanlines, s.mask = d.mask;
    s.brightness = d.brightness, s.contrast = d.contrast, s.gamma = d.gamma, s.saturation = d.saturation;
    s.colour_aid = d.colour_aid, s.colour_aid_strength = d.colour_aid_strength;
    s.scale = d.scale, s.anisotropy = d.anisotropy, s.msaa = d.msaa;
    s.fsr3 = d.fsr3, s.fsr3_frame_generation = d.fsr3_frame_generation;
    s.draw_distance = d.draw_distance, s.lod_bias = d.lod_bias, s.true_color = d.true_color;
    s.vsync = d.vsync, s.low_latency = d.low_latency, s.variable_refresh = d.variable_refresh;
    s.frame_rate = d.frame_rate, s.frame_rate_hz = d.frame_rate_hz;
    s.texture_load = d.texture_load;
}

void least_delay(Settings& s) {
    s.vsync = false;
    s.low_latency = true;               // (for when vsync is put back)
    s.frame_rate = FrameRate::original;  // (pictures between the frames come a frame later)
    s.fsr3_frame_generation = false;
}

host::Picture picture_of(const Settings& s) {
    host::Picture p;
    p.scaling = s.scaling;
    p.smooth = s.smooth;
    p.smaa = s.smaa;
    p.fsr = s.fsr;
    p.sharpness = float(s.sharpness) / 100.0f;
    p.look = s.look;
    p.scanlines = float(s.scanlines) / 100.0f;
    p.mask = float(s.mask) / 100.0f;
    p.brightness = uint8_t(s.brightness), p.contrast = uint8_t(s.contrast), p.gamma = uint8_t(s.gamma), p.saturation = uint8_t(s.saturation);
    p.colour_aid = host::ColourAid(std::min(s.colour_aid, 3u)), p.colour_aid_strength = uint8_t(s.colour_aid_strength);
    p.vsync = s.vsync;
    p.low_latency = s.low_latency;
    p.match_refresh = false;  // the game's fullscreen setting uses the desktop mode
    p.variable_refresh = s.variable_refresh;
    return p;
}

float console_aspect(const Settings& s) { return s.widescreen ? 16.0f / 9.0f : 4.0f / 3.0f; }

float aspect_ratio(const Settings& s, float screen) { return aspect_ratio(s, screen, console_aspect(s)); }

float aspect_ratio(const Settings& s, float screen, float console) {
    const float wanted = s.aspect_auto ? screen : s.aspect_w && s.aspect_h ? float(s.aspect_w) / float(s.aspect_h) : console;
    return wanted > console ? (wanted < 4.0f ? wanted : 4.0f) : console;
}

namespace {

// The HUD's places, in Hud's order.
constexpr const char* kHuds[] = {"edges", "middle", "stretched"};
// A LOD bias in quarters as the file writes it: "0", "-0.5", "1.25".
std::string lod_text(int quarters) {
    // (By hand, not "%g": a C locale with a decimal comma wrote "-0,5", which the file then refused.)
    static constexpr const char* kQuarter[] = {"", ".25", ".5", ".75"};
    const unsigned q = unsigned(quarters < 0 ? -quarters : quarters);
    return (quarters < 0 ? "-" : "") + std::to_string(q / 4) + kQuarter[q % 4];
}
// The frame rates, in FrameRate's order.
constexpr const char* kFrameRates[] = {"original", "display", "unlimited"};

// A file saved as UTF-16 with its byte-order mark (Notepad's "Unicode" and "Unicode big endian",
// PowerShell 5's Out-File) as UTF-8, and one whose lines end in a carriage return alone (an old
// Mac editor's) with line feeds; anything else as it is. Read as bytes, every line of a UTF-16 file
// had a NUL in it and the whole file went back to the defaults; a CR-only file was one long line.
// An odd byte at the end, or half of a surrogate pair alone, is U+FFFD, which the line's check names.
std::string as_utf8_lines(const std::string& text) {
    std::string out;
    const auto b0 = text.size() >= 2 ? static_cast<unsigned char>(text[0]) : 0, b1 = text.size() >= 2 ? static_cast<unsigned char>(text[1]) : 0;
    const bool le = b0 == 0xFF && b1 == 0xFE, be = b0 == 0xFE && b1 == 0xFF;
    if (le || be) {
        out.reserve(text.size());
        const auto put = [&](uint32_t cp) {
            if (cp < 0x80) {
                out += static_cast<char>(cp);
            } else if (cp < 0x800) {
                out += static_cast<char>(0xC0 | cp >> 6), out += static_cast<char>(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += static_cast<char>(0xE0 | cp >> 12), out += static_cast<char>(0x80 | (cp >> 6 & 0x3F)), out += static_cast<char>(0x80 | (cp & 0x3F));
            } else {
                out += static_cast<char>(0xF0 | cp >> 18), out += static_cast<char>(0x80 | (cp >> 12 & 0x3F));
                out += static_cast<char>(0x80 | (cp >> 6 & 0x3F)), out += static_cast<char>(0x80 | (cp & 0x3F));
            }
        };
        const auto unit = [&](size_t at) {
            const auto lo = static_cast<unsigned char>(text[at + (le ? 0 : 1)]), hi = static_cast<unsigned char>(text[at + (le ? 1 : 0)]);
            return static_cast<uint32_t>(hi << 8 | lo);
        };
        size_t at = 2;
        for (; at + 1 < text.size(); at += 2) {
            const uint32_t u = unit(at);
            if (u >= 0xD800 && u < 0xDC00 && at + 3 < text.size()) {
                if (const uint32_t next = unit(at + 2); next >= 0xDC00 && next < 0xE000) {
                    put(0x10000 + ((u - 0xD800) << 10) + (next - 0xDC00));
                    at += 2;
                    continue;
                }
            }
            put(u >= 0xD800 && u < 0xE000 ? 0xFFFD : u);
        }
        if (at < text.size()) put(0xFFFD);
    } else {
        out = text;
    }
    if (out.find('\r') != std::string::npos && out.find('\n') == std::string::npos) std::replace(out.begin(), out.end(), '\r', '\n');
    return out;
}

// Every line; a bad one stops it, or with keep_going is said and skipped (the rest still read).
bool parse_lines(const std::string& text, Settings& out, std::vector<std::string>& errors, bool legacy, bool keep_going) {
    Settings s = default_settings();
    const std::string lines = as_utf8_lines(text);
    std::string line, section;
    std::set<std::string> seen;
    int n = 0;
    for (size_t start = 0; start < lines.size();) {
        const size_t end = lines.find('\n', start);
        line.assign(lines, start, end == std::string::npos ? end : end - start);
        start = end == std::string::npos ? lines.size() : end + 1;
        ++n;
        if (section == "?" && !trim(line).starts_with('[')) continue;
        auto new_key = seen.end();
      const auto one = [&]() -> bool {
        const auto fail = [&](const std::string& why) {
            errors.push_back("line " + std::to_string(n) + ": " + why);
            return false;
        };
        if (line.find('\0') != std::string::npos) return fail("a setting contains a NUL character");
        if (n == 1 && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        // A # starts a comment, except inside a value written in double quotes (a display or a
        // graphics device can be called "Monitor #2"); there, "" is a quote.
        std::string value;
        if (const size_t hash = line.find('#'), eq = line.find('='); eq != std::string::npos && (hash == std::string::npos || eq < hash)) {
            const std::string rest = trim(line.substr(eq + 1));
            if (!rest.empty() && rest.front() == '"') {
                size_t at = 1;
                for (;; ++at) {
                    if (at >= rest.size()) return fail("a value that opens with a quote needs its closing quote");
                    if (rest[at] != '"') value += rest[at];
                    else if (at + 1 < rest.size() && rest[at + 1] == '"') value += '"', ++at;
                    else break;
                }
                const std::string after = trim(rest.substr(at + 1));
                if (!after.empty() && after.front() != '#') return fail("unexpected text after the closing quote");
            } else {
                value = trim(rest.substr(0, rest.find('#')));
            }
            line.erase(eq + 1);
        } else if (hash != std::string::npos) {
            line.erase(hash);
        }
        line = trim(line);
        if (line.empty()) return true;
        if (line.front() == '[') {
            if (line.back() != ']') return fail("a section is written [name]");
            section = lower(trim(line.substr(1, line.size() - 2)));
            if (section != "display" && section != "controls" && section != "console" && !(legacy && section == "video"))
                return fail("there's no section [" + section + "] (display, controls, console)");
            return true;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) return fail("expected name = value");
        const std::string name = lower(trim(line.substr(0, eq)));
        if (section.empty()) return fail("'" + name + "' comes before any [section]");
        const auto [key, inserted] = seen.insert(section + "." + name);
        if (!inserted) return fail("'" + name + "' is set twice");
        new_key = key;
        const std::string v = lower(value);
        bool ok = true;
        const auto boolean = [&](bool& to) {
            if (v == "true") to = true;
            else if (v == "false") to = false;
            else ok = false;
            return ok ? true : fail(name + " is true or false");
        };
        const auto number = [&](unsigned& to, unsigned lo, unsigned hi) {
            unsigned x = 0;
            ok = !v.empty() && v.size() <= 4;
            for (char ch : v) ok = ok && std::isdigit(static_cast<unsigned char>(ch)), x = x * 10 + unsigned(ch - '0');
            if (!ok || x < lo || x > hi) return fail(name + " is a whole number from " + std::to_string(lo) + " to " + std::to_string(hi));
            to = x;
            return true;
        };
        if (section == "video") {  // v0.17.0's
            if (name != "scale") return fail("[video] has no '" + name + "' (scale)");
            if (!number(s.scale, 1, 8)) return false;
            return true;
        }
        if (section == "display") {
            if (name == "preset") {
                if (!read_legacy_preset(s, v)) return fail("the presets are original, low-end and desktop");
            } else if (name == "fullscreen") {
                if (!boolean(s.fullscreen)) return false;
            } else if (name == "monitor") {
                s.monitor = value;
            } else if (name == "aspect") {
                if (v == "console") {
                    s.aspect_w = s.aspect_h = 0, s.aspect_auto = false;
                } else if (v == "auto") {
                    s.aspect_w = s.aspect_h = 0, s.aspect_auto = true;
                } else {
                    // W:H, whole numbers of up to four digits; from 4:3 to 4:1 (as Mario Kart's).
                    const size_t colon = v.find(':');
                    unsigned w = 0, h = 0;
                    bool good = colon != std::string::npos && colon >= 1 && colon <= 4 && v.size() >= colon + 2 && v.size() <= colon + 5;
                    for (size_t i = 0; good && i < v.size(); ++i) {
                        if (i == colon) continue;
                        good = std::isdigit(static_cast<unsigned char>(v[i])) != 0;
                        unsigned& part = i < colon ? w : h;
                        if (good) part = part * 10 + unsigned(v[i] - '0');
                    }
                    if (!good || w == 0 || h == 0 || w * 3 < h * 4 || w > h * 4)
                        return fail("aspect is console, auto or width:height, from 4:3 to 4:1 (16:9, 21:9, 32:9)");
                    s.aspect_w = w, s.aspect_h = h, s.aspect_auto = false;
                }
            } else if (name == "hud_placement") {
                if (v == "original") s.hud_placement = HudPlacement::original;
                else if (v == "custom") s.hud_placement = HudPlacement::custom;
                else return fail("hud_placement is original or custom");
            } else if (name == "hud_inset_x") {
                if (!number(s.hud_inset_x, 0, 25)) return false;
            } else if (name == "hud_inset_y") {
                if (!number(s.hud_inset_y, 0, 25)) return false;
            } else if (name == "hud") {
                unsigned pick = 0;
                while (pick < 3 && v != kHuds[pick]) ++pick;
                if (pick == 3) return fail("hud is edges, middle or stretched");
                s.hud = Hud(pick);
            } else if (name == "scaling") {
                if (v == "integer") s.scaling = host::Scaling::integer;
                else if (v == "fit") s.scaling = host::Scaling::fit;
                else if (v == "stretch") s.scaling = host::Scaling::stretch;
                else return fail("scaling is integer, fit or stretch");
            } else if (name == "smooth") {
                if (!boolean(s.smooth)) return false;
            } else if (name == "smaa") {
                if (!boolean(s.smaa)) return false;
            } else if (name == "fsr") {
                if (!boolean(s.fsr)) return false;
            } else if (name == "sharpness") {
                if (!number(s.sharpness, 0, 100)) return false;
            } else if (name == "look") {
                if (v == "plain") s.look = host::Look::plain;
                else if (v == "crt") s.look = host::Look::crt;
                else return fail("look is plain or crt");
            } else if (name == "scanlines") {
                if (!number(s.scanlines, 0, 100)) return false;
            } else if (name == "brightness") {
                if (!number(s.brightness, 50, 150)) return false;
            } else if (name == "contrast") {
                if (!number(s.contrast, 50, 150)) return false;
            } else if (name == "gamma") {
                if (!number(s.gamma, 50, 200)) return false;
            } else if (name == "saturation") {
                if (!number(s.saturation, 0, 200)) return false;
            } else if (name == "colour_aid") {
                unsigned k = 0;
                while (k < std::size(kColourAids) && v != kColourAids[k]) ++k;
                if (k == std::size(kColourAids)) return fail("\"" + value + "\" isn't a colour_aid: off, protan, deutan or tritan");
                s.colour_aid = k;
            } else if (name == "colour_aid_strength") {
                if (!number(s.colour_aid_strength, 0, 100)) return false;
            } else if (name == "mask") {
                if (!number(s.mask, 0, 100)) return false;
            } else if (name == "internal_scale") {
                if (v == "auto" || v == "0") s.scale = 0;  // auto
                else if (!number(s.scale, 1, 8)) return false;
            } else if (name == "anisotropy") {
                unsigned level = 0;  // (stored only once it is a power of two: a rejected value leaves nothing behind)
                if (!number(level, 1, 16)) return false;
                if (level & (level - 1)) return fail("anisotropy is 1, 2, 4, 8 or 16");
                s.anisotropy = level;
            } else if (name == "msaa") {
                unsigned m = 1;  // (kept only once it has passed, as anisotropy)
                if (v != "off") {
                    const size_t said = errors.size();
                    const bool whole = number(m, 1, 8);
                    errors.resize(said);  // (number's own words: this setting has its own)
                    if (!whole || (m & (m - 1))) return fail("msaa is off, 2, 4 or 8");
                }
                s.msaa = m;
            } else if (name == "fsr3") {
                if (v == "off") s.fsr3 = Fsr3::off;
                else if (v == "native") s.fsr3 = Fsr3::native;
                else if (v == "quality") s.fsr3 = Fsr3::quality;
                else if (v == "balanced") s.fsr3 = Fsr3::balanced;
                else if (v == "performance") s.fsr3 = Fsr3::performance;
                else return fail("fsr3 is off, native, quality, balanced or performance");
            } else if (name == "fsr3_frame_generation") {
                if (!boolean(s.fsr3_frame_generation)) return false;
            } else if (name == "draw_distance") {
                unsigned distance = 0;  // (kept only once it has passed, as anisotropy: a rejected 3 was saved back)
                if (!number(distance, 1, 16)) return false;
                if (distance & (distance - 1)) return fail("draw_distance is 1, 2, 4, 8 or 16");
                s.draw_distance = distance;
            } else if (name == "texture_lod_bias") {
                // A decimal in quarters, -2 to +2: "-0.5", "1", "0.25" (as Billy Hatcher's).
                std::istringstream input(v);
                input.imbue(std::locale::classic());
                double bias = 0;
                const bool parsed = static_cast<bool>(input >> bias) && input.peek() == std::char_traits<char>::eof();
                const double q = bias * 4.0;
                if (!parsed || !(q >= -8.0 && q <= 8.0) || q != std::floor(q))
                    return fail("texture_lod_bias is -2 to 2, in quarters (-0.5, 0, 0.25, 1)");
                s.lod_bias = int(q);
            } else if (name == "true_color") {
                if (!boolean(s.true_color)) return false;
            } else if (name == "vsync") {
                if (!boolean(s.vsync)) return false;
            } else if (name == "low_latency") {
                if (!boolean(s.low_latency)) return false;
            } else if (name == "frame_rate") {
                // A word, or a number of pictures a second in custom's range.
                const bool digits = !v.empty() && v.size() <= 4 && v.find_first_not_of("0123456789") == std::string::npos;
                const unsigned hz = digits ? unsigned(std::stoul(v)) : 0;
                unsigned pick = 0;
                while (pick < 3 && v != kFrameRates[pick]) ++pick;
                if (hz == 60) s.frame_rate = FrameRate::original;
                else if (hz >= kFrameRateLeast && hz <= kFrameRateMost) s.frame_rate = FrameRate::custom, s.frame_rate_hz = hz;
                else if (pick < 3) s.frame_rate = FrameRate(pick);
                else return fail("frame_rate is original, display, unlimited or a number of pictures a second from 60 to " + std::to_string(kFrameRateMost));
            } else if (name == "menu_language") {
                bool known = v == "system";
                if (known) s.menu_language = 0;
                for (unsigned i = 0; i < std::size(kMenuLanguages); ++i)
                    if (v == kMenuLanguages[i]) s.menu_language = i + 1, known = true;
                if (!known) return fail("menu_language is system, english, german, french, spanish or italian");
            } else if (name == "menu_size") {
                if (!number(s.menu_size, kMenuSizeLeast, kMenuSizeMost)) return false;
            } else if (name == "gpu") {
                s.gpu = value;
            } else if (name == "performance_overlay") {
                if (!boolean(s.performance_overlay)) return false;
            } else if (name == "match_refresh") {
                // Accept this key in existing settings files.
                bool legacy_mode;
                if (!boolean(legacy_mode)) return false;
            } else if (name == "variable_refresh") {
                if (!boolean(s.variable_refresh)) return false;
            } else if (name == "texture_dump") {
                if (!boolean(s.texture_dump)) return false;
            } else if (name == "texture_load") {
                if (!boolean(s.texture_load)) return false;
            } else if (name == "window_width" || name == "window_height") {
                unsigned& to = name == "window_width" ? s.window_width : s.window_height;
                unsigned x = 0;
                if (v != "0" && !number(x, 320, 9999)) return false;
                to = x;
            } else if (name == "window_x" || name == "window_y") {
                int& to = name == "window_x" ? s.window_x : s.window_y;
                if (v == "center") {
                    to = kWindowCentered;
                } else {
                    // A whole number, maybe negative (a display left of or above the main one).
                    const bool negative = !v.empty() && v.front() == '-';
                    const std::string digits = negative ? v.substr(1) : v;
                    bool good = !digits.empty() && digits.size() <= 5;
                    int x = 0;
                    for (char ch : digits) good = good && std::isdigit(static_cast<unsigned char>(ch)), x = x * 10 + (ch - '0');
                    if (!good || x > 32767) return fail(name + " is center or a whole number from -32767 to 32767");
                    to = negative ? -x : x;
                }
            } else if (name == "window_maximized") {
                if (!boolean(s.window_maximized)) return false;
            } else if (name == "pause_unfocused") {
                if (!boolean(s.pause_unfocused)) return false;
            } else {
                return fail("[display] has no '" + name +
                            "' (fullscreen monitor aspect hud hud_placement hud_inset_x hud_inset_y scaling smooth smaa fsr sharpness look scanlines mask brightness contrast gamma saturation colour_aid colour_aid_strength internal_scale anisotropy msaa fsr3 fsr3_frame_generation draw_distance texture_lod_bias true_color vsync low_latency frame_rate gpu "
                            "performance_overlay menu_size menu_language variable_refresh texture_dump texture_load window_width window_height window_x window_y "
                            "window_maximized pause_unfocused)");
            }
            return true;
        }
        if (section == "console") {
            if (name == "language") {
                if (!number(s.language, 1, 5)) {
                    errors.pop_back();  // (number's own sentence: this one says what the numbers are)
                    return fail("language is 1 (English), 2 (German), 3 (French), 4 (Spanish) or 5 (Italian)");
                }
            } else if (name == "widescreen") {
                if (!boolean(s.widescreen)) return false;
            } else if (name == "sound") {
                if (v == "mono") s.sound = 0;
                else if (v == "stereo") s.sound = 1;
                else return fail("sound is mono or stereo");
            } else {
                return fail("[console] has no '" + name + "' (language widescreen sound)");
            }
            return true;
        }
        // [controls]
        if (name == "controller1") { s.controller1 = value; return true; }
        if (name == "controller2") { s.controller2 = value; return true; }
        if (name == "controller3") { s.controller3 = value; return true; }
        if (name == "controller4") { s.controller4 = value; return true; }
        if (name == "motion_controls") { if (!boolean(s.motion_controls)) return false; return true; }
        if (name == "nunchuk") {
            if (v == "game") s.nunchuk = 0;
            else if (v == "always") s.nunchuk = 1;
            else if (v == "never") s.nunchuk = 2;
            else return fail("nunchuk is game, always or never");
            return true;
        }
        if (name == "stick_threshold") { if (!number(s.stick_threshold, 5, 95)) return false; return true; }
        if (name == "trigger_threshold") { if (!number(s.trigger_threshold, 5, 95)) return false; return true; }
        if (name == "pointer_deadzone") { if (!number(s.pointer_deadzone, 0, 95)) return false; return true; }
        if (name == "rumble_strength") { if (!number(s.rumble_strength, 0, 100)) return false; return true; }
        if (name == "volume") { if (!number(s.volume, 0, 100)) return false; return true; }
        if (name == "muted") { if (!boolean(s.muted)) return false; return true; }
        if (name == "mono") { if (!boolean(s.mono)) return false; return true; }
        if (name == "night_mode") { if (!boolean(s.night_mode)) return false; return true; }
        if (name == "balance") {
            const bool left = v.starts_with('-');
            unsigned x = 0;
            ok = v.size() > (left ? 1u : 0u) && v.size() <= 4;
            for (size_t k = left ? 1 : 0; k < v.size(); ++k) ok = ok && std::isdigit(static_cast<unsigned char>(v[k])), x = x * 10 + unsigned(v[k] - '0');
            if (!ok || x > 100) return fail("balance is a whole number from -100 (left only) to 100 (right only)");
            s.balance = left ? -int(x) : int(x);
            return true;
        }
        if (name == "mute_unfocused") { if (!boolean(s.mute_unfocused)) return false; return true; }
        if (name == "pause_on_disconnect") { if (!boolean(s.pause_on_disconnect)) return false; return true; }
        if (name == "pause_asleep") { if (!boolean(s.pause_asleep)) return false; return true; }
        if (name == "sound_device") { s.sound_device = value; return true; }
        if (name == "sound_latency") {
            if (!number(s.sound_latency_ms, qilin::host::AudioOut::kLeastLatencyMs, qilin::host::AudioOut::kMostLatencyMs)) return false;
            return true;
        }
        if (name == "phone_rumble") return boolean(s.phone_rumble);
        if (name == "rumble") {
            if (!boolean(s.rumble)) return false;
            return true;
        }
        if (name == "speaker") {
            if (!boolean(s.speaker)) return false;
            return true;
        }
        if (name == "speaker_spread") {
            if (!boolean(s.speaker_spread)) return false;
            return true;
        }
        if (name == "second_player") {
            if (v == "off") s.second_player = 0;
            else if (v == "second controller") s.second_player = 1;
            else if (v == "first controller") s.second_player = 2;
            else return fail("second_player is off, second controller or first controller");
            return true;
        }
        unsigned c = 0;
        while (c < kControlCount && name != kControlNames[c]) ++c;
        if (c == kControlCount)
            return fail("'" + name + "' isn't a Wii Remote button or stroke (up down left right one two a b plus minus home, c z, stick_..., swing_..., thrust, flick, shake, twist_..., tilt_..., sideways, recentre) or a setting of [controls]");
        std::vector<Binding> list;  // (built aside and moved in whole: a bad item leaves the control as it was)
        for (std::string item : input_items(value)) {
            if (trim(item).empty()) continue;
            if (legacy && lower(trim(item)) == "key:escape") item = "key:H";  // Escape opens the menu now
            Binding b;
            std::string why;
            if (!parse_binding(item, b, why)) return fail(why);
            list.push_back(b);
        }
        s.controls[c] = std::move(list);
        return true;
      };
        if (!one()) {
            if (!keep_going) return false;
            if (new_key != seen.end()) seen.erase(new_key);  // a failed value does not block a valid later line
            // (A section that isn't one: what follows it belongs to none, until the next.)
            if (trim(line).starts_with('[')) section = "?";
        }
    }
    {
        std::string* chosen[4] = {&s.controller1, &s.controller2, &s.controller3, &s.controller4};
        // Only the places the second-player mode reads (controls.cpp): off, player one's alone; with player
        // one on the keyboard (first controller), players two to four's. An unused place may name the same
        // controller as a used one (it did after the mode changed, and the file was refused for it).
        const auto used = [&](int player) { return s.second_player == 1 || (s.second_player == 2 ? player > 0 : player == 0); };
        for (int i = 1; i < 4; ++i)
            for (int j = 0; j < i; ++j)
                if (used(i) && used(j) && !chosen[i]->empty() && *chosen[i] == *chosen[j]) {
                    errors.push_back(i == 1 ? "player one and player two cannot use the same explicit controller"
                                            : "two players cannot use the same explicit controller");
                    if (!keep_going) return false;
                    chosen[i]->clear();  // (that one: automatic)
                }
    }
    // A file written before the chords (pad:LB+Up) came holds the old defaults for Home and the swings
    // as they were: those, unchanged, take the new ones (a binding the player made stays).
    if (s.controls[kCtlHome] == std::vector<Binding>{pad(host::kPadGuide), key("H")})
        s.controls[kCtlHome] = default_settings().controls[kCtlHome];
    static constexpr struct {
        Control c;
        const char* key;
    } kOldSwings[] = {{kCtlSwingLeft, "J"}, {kCtlSwingRight, "L"}, {kCtlSwingUp, "I"}, {kCtlSwingDown, "K"}};
    for (const auto& o : kOldSwings)
        if (s.controls[o.c] == std::vector<Binding>{key(o.key)}) s.controls[o.c] = default_settings().controls[o.c];
    out = std::move(s);
    return errors.empty();
}

}  // namespace

bool parse_settings(const std::string& text, Settings& out, std::string& error, bool legacy) {
    std::vector<std::string> errors;
    Settings s;
    if (!parse_lines(text, s, errors, legacy, false)) {
        error = errors.empty() ? std::string("unreadable") : errors.front();
        return false;
    }
    error.clear();
    out = std::move(s);
    return true;
}

Settings parse_settings_keeping_going(const std::string& text, std::vector<std::string>& errors, bool legacy) {
    errors.clear();
    Settings s;
    parse_lines(text, s, errors, legacy, true);
    return s;
}


std::string settings_text(const Settings& s) {
    if (s.enhanced_display) {
        Settings saved = s;
        set_original_display(saved, false);
        return settings_text(saved);
    }
    const auto b = [](bool v) { return v ? "true" : "false"; };
    // A value as the file holds it: in quotes where it has a # (else a comment), opens with a
    // quote, or begins or ends with white space (a tab too), which reading would trim. A line
    // break can't be kept in a line: a name with one (from a driver) is written with spaces.
    const auto q = [](std::string v) {
        std::replace_if(v.begin(), v.end(), [](char ch) { return ch == '\n' || ch == '\r'; }, ' ');
        const auto space = [](char ch) { return std::isspace(static_cast<unsigned char>(ch)) != 0; };
        if (v.find('#') == std::string::npos && (v.empty() || (v.front() != '"' && !space(v.front()) && !space(v.back())))) return v;
        std::string out = "\"";
        for (char ch : v) out += ch == '"' ? std::string("\"\"") : std::string(1, ch);
        return out + "\"";
    };
    std::string t = std::string("# ") + game().title + " QilinRecomp settings."
        " The settings menu (F1 or Esc in the game) changes these and saves\n"
        "# them here; any text editor works too. Delete the file to get the defaults back.\n"
        "# Each line is name = value; # starts a comment. A value with a # in it is written in double\n"
        "# quotes (monitor = \"Monitor #2\"), and a quote inside those twice.\n"
        "\n"
        "[display]\n"
        "# Borderless full screen (F11 or Alt+Enter switch it), and on which display (its name; empty: the main one).\n"
        "fullscreen = " + std::string(b(s.fullscreen)) + "\n"
        "monitor = " + q(s.monitor) + "\n"
        "# The picture's shape: console (the Wii's own: 16:9, or 4:3 with [console] widescreen off), auto\n"
        "# (the screen's), or width:height from 4:3 to 4:1 (21:9, 32:9). Wider than the console's shows more\n"
        "# at the sides in a 3D scene (menus and movies keep the console's shape); the game still decides what\n"
        "# it draws by the console's, so something at the far sides may be missing. hud: where the game's HUD\n"
        "# goes on a wider picture: edges, middle (where the console's picture would be) or stretched.\n"
        "aspect = " + (s.aspect_auto ? std::string("auto") : s.aspect_w && s.aspect_h ? std::to_string(s.aspect_w) + ":" + std::to_string(s.aspect_h) : std::string("console")) + "\n"
        "hud = " + kHuds[unsigned(s.hud)] + "\n"
        "# hud_placement: original (where the game puts it) or custom: the HUD's corners moved in from the\n"
        "# screen's edges by hud_inset_x and hud_inset_y, percent of its width and height (0 to 25). Parts at\n"
        "# the sides move in, those also at the top or bottom down or up; the middle stays.\n"
        "hud_placement = " + (s.hud_placement == HudPlacement::custom ? "custom" : "original") + "\n"
        "hud_inset_x = " + std::to_string(s.hud_inset_x) + "\n"
        "hud_inset_y = " + std::to_string(s.hud_inset_y) + "\n"
        "# The picture's size: integer (whole multiples of the console's, the sharpest), fit (the largest that\n"
        "# keeps its shape) or stretch (the whole window). smooth: filtered; false: nearest pixel.\n"
        "scaling = " + scaling_name(s.scaling) + "\n"
        "smooth = " + b(s.smooth) + "\n"
        "# smaa: SMAA anti-aliasing (smooths jagged edges). fsr: AMD FSR 1 upscaling where the picture is shown\n"
        "# larger than it's drawn (not at whole multiples), with its sharpening, 0 to 100.\n"
        "smaa = " + b(s.smaa) + "\n"
        "fsr = " + b(s.fsr) + "\n"
        "sharpness = " + std::to_string(s.sharpness) + "\n"
        "# Its look: plain, or crt (a CRT television: raster lines and phosphor stripes). For crt, how dark the\n"
        "# gaps between lines are and how strong the stripes, 0 to 100.\n"
        "look = " + (s.look == host::Look::crt ? "crt" : "plain") + "\n"
        "scanlines = " + std::to_string(s.scanlines) + "\n"
        "mask = " + std::to_string(s.mask) + "\n"
        "# The picture's colours in percent, 100 the game's own: brightness and contrast 50 to 150, gamma 50 to 200\n"
        "# (higher: lighter shadows), saturation 0 to 200. colour_aid: off, or protan, deutan or tritan for weak red,\n"
        "# green or blue; its strength 0 to 100.\n"
        "brightness = " + std::to_string(s.brightness) + "\n"
        "contrast = " + std::to_string(s.contrast) + "\n"
        "gamma = " + std::to_string(s.gamma) + "\n"
        "saturation = " + std::to_string(s.saturation) + "\n"
        "colour_aid = " + kColourAids[std::min(s.colour_aid, 3u)] + "\n"
        "colour_aid_strength = " + std::to_string(s.colour_aid_strength) + "\n"
        "# The game's resolution, as a multiple of the Wii's 640x528: 1 to 8, or auto (the smallest that fills\n"
        "# the screen line for line). Higher is sharper and needs a faster GPU: the GPU's work grows with the\n"
        "# square (8x is 64 times 1x's pixels). PARTY_SCALE in the environment overrides it.\n"
        "internal_scale = " + (s.scale ? std::to_string(s.scale) : std::string("auto")) + "\n"
        "# Texture filtering at an angle: 1 (the console's), 2, 4, 8 or 16.\n"
        "anisotropy = " + std::to_string(s.anisotropy) + "\n"
        "# Multisample anti-aliasing: off (the console's), 2, 4 or 8 samples a pixel, at most what the GPU has.\n"
        "# It smooths polygons' edges, for GPU time and memory (more at a high internal_scale).\n"
        "msaa = " + (s.msaa > 1 ? std::to_string(s.msaa) : std::string("off")) + "\n"
        "# AMD FSR 3 in its place: off; native (the 3D scene smoothed over frames); or quality, balanced or\n"
        "# performance (the scene drawn 1.5, 1.7 or 2 times smaller and made whole). Only where internal_scale\n"
        "# is at least 2 (native), 3 (quality) or 4 (balanced, performance); below that msaa is used.\n"
        "# fsr3_frame_generation: with frame_rate display or unlimited, FSR 3's frames made halfway between\n"
        "# the game's are the pictures between them.\n"
        "fsr3 = " + fsr3_name(s.fsr3) + "\n"
        "fsr3_frame_generation = " + b(s.fsr3_frame_generation) + "\n"
        "# Draw distance: 1 (original), 2, 4, 8 or 16.\n"
        "draw_distance = " + std::to_string(s.draw_distance) + "\n"
        "# Texture LOD bias, added to each mipmapped texture's own: -2 to 2 in quarters (0, the game's; below 0,\n"
        "# sharper in the distance and maybe shimmering; above, blurrier).\n"
        "texture_lod_bias = " + lod_text(s.lod_bias) + "\n"
        "# Colour depth: true, 24-bit colour (smooth gradients); false, the console's 18 bits with its dither\n"
        "# pattern, as on a Wii.\n"
        "true_color = " + b(s.true_color) + "\n"
        "# vsync: true, no tearing; false, the lowest latency. low_latency: with vsync, at most one frame\n"
        "# waiting for the display.\n"
        "vsync = " + b(s.vsync) + "\n"
        "low_latency = " + b(s.low_latency) + "\n"
        "# Pictures a second: original (the game's own 60, each shown as it comes), display (pictures drawn\n"
        "# between the game's frames, one for each refresh of a faster display), unlimited (as fast as they\n"
        "# draw, without vsync) or a number of your own (90). All but the first show the game one frame (17 ms) later, and moving things\n"
        "# between its frames may not all be placed right: see docs/enhancements.md.\n"
        "frame_rate = " + (s.frame_rate == FrameRate::custom ? std::to_string(s.frame_rate_hz) : std::string(kFrameRates[unsigned(s.frame_rate)])) + "\n"
        "# The size of the settings menu, the hints and the frame times: 75 to 200 (percent).\n"
        "menu_size = " + std::to_string(s.menu_size) + "\n"
        "# The menu's own language: system, english, german, french, spanish or italian.\n"
        "menu_language = " + std::string(s.menu_language >= 1 && s.menu_language <= std::size(kMenuLanguages) ? kMenuLanguages[s.menu_language - 1] : "system") + "\n"
        "# The graphics device, by name (empty: the best one).\n"
        "gpu = " + q(s.gpu) + "\n"
        "# Frame rate, 1% and 0.1% lows and recent frame times in a corner (F3 switches it).\n"
        "performance_overlay = " + b(s.performance_overlay) + "\n"
        "# A G-Sync, FreeSync or VRR display with it on in its driver: no switch and no locking to the\n"
        "# refresh; the display follows the game's cadence.\n"
        "variable_refresh = " + b(s.variable_refresh) + "\n"
        "# Texture packs. texture_dump: save each texture the game draws, once, as a PNG file in textures/dump\n"
        "# in this folder (named <hash>_<format>_<width>x<height>.png). texture_load: draw each PNG file so\n"
        "# named in textures/load (or a folder inside it) in that texture's place, at any size. An empty\n"
        "# textures/load costs nothing.\n"
        "texture_dump = " + b(s.texture_dump) + "\n"
        "texture_load = " + b(s.texture_load) + "\n"
        "# The window, as last left (not in full screen): its size in pixels (0: 1280x720), where it is\n"
        "# (center, or the top left corner's place on the desktop) and whether it's maximized.\n"
        "window_width = " + std::to_string(s.window_width) + "\n"
        "window_height = " + std::to_string(s.window_height) + "\n"
        "window_x = " + (s.window_x == kWindowCentered ? std::string("center") : std::to_string(s.window_x)) + "\n"
        "window_y = " + (s.window_y == kWindowCentered ? std::string("center") : std::to_string(s.window_y)) + "\n"
        "window_maximized = " + b(s.window_maximized) + "\n"
        "# Pause the game while another window has the focus (it goes on when this one has it again).\n"
        "pause_unfocused = " + b(s.pause_unfocused) + "\n"
        "\n"
        "[controls]\n"
        "# Preferred device identities selected in the menu; empty: automatic.\n"
        "controller1 = " + q(s.controller1) + "\n"
        "controller2 = " + q(s.controller2) + "\n"
        "controller3 = " + q(s.controller3) + "\n"
        "controller4 = " + q(s.controller4) + "\n"
        "# Press thresholds, 5-95 percent. Release is 5 points lower to resist jitter.\n"
        "stick_threshold = " + std::to_string(s.stick_threshold) + "\n"
        "trigger_threshold = " + std::to_string(s.trigger_threshold) + "\n"
        "# Pointer dead zone, 0-95 percent.\n"
        "pointer_deadzone = " + std::to_string(s.pointer_deadzone) + "\n"
        "rumble_strength = " + std::to_string(s.rumble_strength) + "\n"
        "# Playback volume and optional muting while another window has focus.\n"
        "volume = " + std::to_string(s.volume) + "\n"
        "mute_unfocused = " + b(s.mute_unfocused) + "\n"
        "# No sound, the volume kept (the control \"mute\" switches it). mono: the same in both ears. balance: -100 (left\n"
        "# only) to 100 (right only). night_mode: loud moments quieter and quiet ones louder.\n"
        "muted = " + b(s.muted) + "\n"
        "mono = " + b(s.mono) + "\n"
        "balance = " + std::to_string(s.balance) + "\n"
        "night_mode = " + b(s.night_mode) + "\n"
        "# Open the settings menu (pausing the game) when a controller that was playing is disconnected.\n"
        "pause_on_disconnect = " + b(s.pause_on_disconnect) + "\n"
        "# The settings menu opens, pausing the game, when the computer has slept (a laptop's lid opened again).\n"
        "pause_asleep = " + b(s.pause_asleep) + "\n"
        "# The sound device by its name, from the next start; empty: the system's default (and one that\n"
        "# isn't connected, or won't open, plays on the default).\n"
        "sound_device = " + q(s.sound_device) + "\n"
        "# The sound queued ahead of the device, in milliseconds, 10 to 200 (from the next start). Less:\n"
        "# sound closer to the picture; too little for the PC: gaps (the log's 5-second report counts them\n"
        "# as \"ran dry\"). A device that can't be kept fed with that little gets what it needs.\n"
        "sound_latency = " + std::to_string(s.sound_latency_ms) + "\n"
        "# The Wii Remote's rumble, on the controller.\n"
        "rumble = " + b(s.rumble) + "\n"
        "# phone_rumble (Android): the phone itself rumbles while you play by touch.\n"
        "phone_rumble = " + b(s.phone_rumble) + "\n"
        "# The sounds the game plays on the Wii Remote's own speaker, from the PC's speakers.\n"
        "speaker = " + b(s.speaker) + "\n"
        "# Each remote's speaker heard from its own place, left to right by player (remote 1 at the left), so\n"
        "# sounds the game puts on one remote can be told apart; false: all of them from the middle.\n"
        "speaker_spread = " + b(s.speaker_spread) + "\n"
        "# The other players' Wii Remotes, each controller one of its own, by the same pad buttons:\n"
        "#   off                every controller plays the first Wii Remote\n"
        "#   second controller  (the default) the first controller to have a button pressed plays the first Wii\n"
        "#                      Remote (with the keyboard and mouse), the next one the second\n"
        "#   first controller   player one has the keyboard and mouse, the controller is the second Wii Remote\n"
        "second_player = " + std::string(s.second_player == 1 ? "second controller" : s.second_player == 2 ? "first controller" : "off") + "\n"
        "#                      (players three and four: the next controllers to have a button pressed)\n"
        "# A Nunchuk in each Wii Remote: game (as the game has it: Wii Party's games don't use one, so none), always, never.\n"
        "nunchuk = " + std::string(s.nunchuk == 1 ? "always" : s.nunchuk == 2 ? "never" : "game") + "\n"
        "# A controller with motion sensors (DualSense, DualShock 4, Switch Pro, Joy-Con) is the Wii Remote's\n"
        "# accelerometer and MotionPlus, and points by turning it.\n"
        "motion_controls = " + b(s.motion_controls) + "\n"
        "# The Wii Remote. Each of its controls takes a list of inputs, separated by commas; an empty list leaves\n"
        "# it unused. The settings menu's Controls page sets them by pressing them.\n"
        "#   pad:<button>  a gamepad's button by an Xbox pad's names: Up Down Left Right A B X Y Start Back Guide\n"
        "#                 LB RB LT RT L3 R3 Misc (Share) P1 P2 P3 P4 (paddles) Touchpad\n"
        "#                 (the left stick counts as Up/Down/Left/Right past half way, unless\n"
        "#                 there's a Nunchuk: then it is the Nunchuk's stick; held sideways, it tilts and turns\n"
        "#                 the remote). A B X Y are the buttons printed so on a Switch or GameCube-style pad,\n"
        "#                 and a PlayStation pad's by place (A = cross, B = circle, X = square, Y = triangle)\n"
        "#   key:<name>    a key, as SDL names it: A-Z, 0-9, Up, Down, Left, Right, Space, Return, Backspace,\n"
        "#                 Tab, Left Shift, Right Ctrl, F2 ... (not Escape, F1, F3, F9 or F11: they're the program's)\n"
        "#   mouse         the mouse's left button; mouse:right, mouse:middle the others\n"
        "# The right stick turns the virtual Wii Remote and its MotionPlus gyro; the left is the Nunchuk's stick.\n"
        "# Recentre resets its direction. The mouse aims directly. Swings, thrusts and flick draw back and strike when\n"
        "# let go; the mouse wheel and the triggers twist it. tilt_back raises its nose (and the Nunchuk's),\n"
        "# tilt_forward lowers it; held sideways they lean it back and forward.\n"
        "# up/down/left/right are the cross pad as the player sees it: held sideways (the minigames that ask for\n"
        "# the remote on its side), up is the remote's right. 'sideways' switches it.\n";
    for (unsigned c = 0; c < kControlCount; ++c) {
        std::string list;
        for (size_t i = 0; i < s.controls[c].size(); ++i) list += (i ? ", " : "") + binding_text(s.controls[c][i]);
        t += kControlNames[c];
        t += list.empty() ? " =" : " = " + q(list);  // (a key can be called #: SDL's "Keypad #")
        t += "\n";
    }
    t += "\n"
         "[console]\n"
         "# What the game reads as the Wii's own settings, from the next start.\n"
         "# language: 1 English, 2 German, 3 French, 4 Spanish, 5 Italian (a USA disc has 1, 3 and 4).\n"
         "language = " + std::to_string(s.language) + "\n"
         "# widescreen: 16:9; false, 4:3.\n"
         "widescreen = " + b(s.widescreen) + "\n"
         "# sound: mono or stereo.\n"
         "sound = " + (s.sound == 0 ? "mono" : "stereo") + "\n";
    return t;
}

std::filesystem::path settings_file(const std::filesystem::path& folder) { return folder / (std::string(game().exe) + ".ini"); }

namespace {
// Each settings file as this run last read or wrote it, so that an edit made meanwhile is known.
std::mutex g_seen_lock;
std::map<std::filesystem::path, std::string>& last_seen() {
    static auto* m = new std::map<std::filesystem::path, std::string>;  // (the file worker may write as the process ends)
    return *m;
}
void seen(const std::filesystem::path& file, const std::string& text) {
    const std::lock_guard lock(g_seen_lock);
    last_seen()[file] = text;
}
// "section.key" and its value, of the file's text.
std::map<std::string, std::string> setting_lines(const Settings& s) {
    std::map<std::string, std::string> out;
    const std::string text = settings_text(s);
    std::string section;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') section = line.substr(1, line.find(']') - 1);
        else if (const size_t eq = line.find(" ="); eq != std::string::npos)
            out[section + "." + line.substr(0, eq)] = line.size() > eq + 3 ? line.substr(eq + 3) : std::string{};
    }
    return out;
}
// Nothing in it, or zeros: the power went as it was written, or the disk lost it. (UTF-16 has zeros too, by twos.)
bool damaged_text(std::string_view text) {
    if (text.starts_with("\xff\xfe") || text.starts_with("\xfe\xff")) return false;
    return text.find_first_not_of(" \t\r\n") == text.npos || text.find(std::string_view("\0\0\0\0", 4)) != text.npos;
}
// The start of the last good copy, broken off in a line: the disk was full, or the power went.
bool torn_text(std::string_view text, std::string_view good) {
    return good.size() > text.size() && !text.ends_with('\n') && good.starts_with(text);
}
std::filesystem::path beside(std::filesystem::path file, const char* ending) { return file += ending; }
}  // namespace

std::vector<std::string> changed_settings(const Settings& s) {
    static const std::map<std::string, std::string> defaults = setting_lines(default_settings());
    std::vector<std::string> out;
    for (const auto& [key, value] : setting_lines(s)) {
        const auto it = defaults.find(key);
        if (it != defaults.end() && it->second == value) continue;
        const std::string_view name = std::string_view(key).substr(key.find('.') + 1);
        // (Sound devices, controllers and screens can carry a person's name or a serial number.)
        const bool own = name == "sound_device" || name == "monitor" || name.starts_with("controller");
        out.push_back(key + " = " + (own && !value.empty() ? "(set)" : value));
    }
    return out;
}

bool save_settings(const std::filesystem::path& folder, const Settings& s) {
    if (!s.save_allowed) return false;
    const auto text = settings_text(s);
    if (text.size() > qilin::settings_io::max_settings_bytes) return false;
    const std::filesystem::path file = settings_file(folder);
    std::string there;
    bool missing = false;
    if (qilin::settings_io::read_text(file, there, missing)) {
        // Nothing changed: not written again each time the menu closes (a synced folder sent it anew,
        // and a read-only file was reported as unsaved with nothing to save).
        if (there == text) {
            seen(file, text);
            return true;
        }
        // Changed by someone else since it was read: a player editing the file with the game open lost
        // the edit, without a word, at the next visit to the menu. It is kept beside it.
        bool edited = false;
        {
            const std::lock_guard lock(g_seen_lock);
            const auto at = last_seen().find(file);
            edited = at != last_seen().end() && at->second != there;
        }
        if (edited) {
            std::filesystem::path aside = file;
            aside += ".edited";
            if (qilin::rt::write_file_atomically(aside, there))
                qilin::rt::log("settings: %s was changed while the game ran; that copy is kept as %s", qilin::utf8_path(file).c_str(),
                               qilin::utf8_path(aside).c_str());
        }
    }
    if (!qilin::rt::write_file_atomically(file, text)) return false;
    seen(file, text);
    return true;
}

Settings load_settings(const std::filesystem::path& folder, std::vector<std::string>* problems) {
    const std::filesystem::path file = settings_file(folder), old = folder / "settings.ini";
    // A mistake in a file (an edit, a setting from another version) needn't stop the game: the
    // lines that read are kept, the others go back to their defaults, and the caller is told.
    const auto report_recovery = [&](const std::filesystem::path& from, Settings s,
                                     const std::vector<std::string>& errors, const std::filesystem::path& backup,
                                     bool repaired) {
        const std::string name = qilin::utf8_path(from.filename());
        for (const std::string& e : errors) qilin::rt::log("settings: %s, %s: left at its default", qilin::utf8_path(from).c_str(), e.c_str());
        qilin::rt::log("settings: %zu line%s of %s didn't read%s", errors.size(), errors.size() == 1 ? "" : "s", qilin::utf8_path(from).c_str(),
                       !backup.empty() ? " (the original is kept beside it)" : "");
        if (!repaired) qilin::rt::log("settings: could not repair %s on disk", qilin::utf8_path(from).c_str());
        if (problems) {
            problems->push_back(name + ": " + std::to_string(errors.size()) + (errors.size() == 1 ? " line" : " lines") +
                                " didn't read and went back to the default" + (!backup.empty() ? " (the old file is " + qilin::utf8_path(backup.filename()) + ")" : "") + ":");
            if (!repaired) problems->push_back("  The settings file could not be repaired on disk.");
            if (!s.save_allowed) problems->push_back("  Settings changes won't be saved this run.");
            for (size_t i = 0; i < errors.size() && i < 3; ++i) problems->push_back("  " + errors[i]);
            if (errors.size() > 3) problems->push_back("  ... (the log has the rest)");
        }
        return s;
    };
    std::string text;
    bool missing = false;
    if (qilin::settings_io::read_text(file, text, missing)) {
        Settings s;
        std::string error;
        seen(file, text);
        // Damaged: every setting was at its default, the controls too. The file as the last good start
        // read it instead (kept below), the damaged one beside it.
        const std::filesystem::path last = beside(file, ".last");
        if (std::string good; damaged_text(text) || !text.ends_with('\n')) {
            bool none = false;
            if (qilin::settings_io::read_text(last, good, none) && !damaged_text(good) && (damaged_text(text) || torn_text(text, good)) && parse_settings(good, s, error)) {
                if (!text.empty()) (void)qilin::rt::write_file_atomically(beside(file, ".damaged"), text);
                (void)save_settings(folder, s);
                qilin::rt::log("settings: %s was damaged (empty, zeros or cut short): the last good start's are back", qilin::utf8_path(file).c_str());
                if (problems) problems->push_back(qilin::utf8_path(file.filename()) + " was damaged: your settings are back as they were at the last good start.");
                return s;
            }
            s = {}, error.clear();
        }
        if (parse_settings(text, s, error)) {
            if (std::string kept; !damaged_text(text)) {
                bool none = false;
                if (!qilin::settings_io::read_text(last, kept, none) || kept != text) (void)qilin::rt::write_file_atomically(last, text);
            }
            qilin::rt::log("settings: read %s", qilin::utf8_path(file).c_str());
            return s;
        }
        // The file as it was is kept beside it as <exe>.ini.bad, and a clean one written.
        const auto bad = qilin::settings_io::keep_bad_copy(file, text);
        const bool backed_up = !bad.empty();
        std::vector<std::string> errors;
        s = parse_settings_keeping_going(text, errors, false);
        s.save_allowed = backed_up;
        const bool kept = save_settings(folder, s);
        return report_recovery(file, std::move(s), errors, bad, kept);
    }
    if (!missing) {
        Settings s = default_settings();
        s.save_allowed = false;
        qilin::rt::log("settings: cannot read %s; using defaults and preserving the file", qilin::utf8_path(file).c_str());
        if (problems)
            problems->push_back(qilin::utf8_path(file.filename()) + " can't be read: playing with defaults, and changes won't be saved");
        return s;
    }
    Settings s = default_settings();
    s.first_start = true;
    bool legacy_missing = false;
    if (qilin::settings_io::read_text(old, text, legacy_missing)) {  // v0.17.0's: its controls and scale carry over
        s.first_start = false;
        std::string error;
        if (!parse_settings(text, s, error, true)) {
            std::vector<std::string> errors;
            auto recovered = parse_settings_keeping_going(text, errors, true);
            s = report_recovery(old, std::move(recovered), errors, {}, true);
        }
    } else if (!legacy_missing) {
        // (Not a reason to stop every start, as it was: the defaults, and the old file left as it is.)
        qilin::rt::log("settings: cannot read the old settings %s: left as it is, and the defaults used", qilin::utf8_path(old).c_str());
        if (problems) problems->push_back("settings.ini (an earlier version's settings) can't be read: playing with the defaults");
        text.clear();
    }
    // A folder that can't be written (read-only, full) needn't stop the game: the defaults, said so.
    if (!save_settings(folder, s)) {
        qilin::rt::log("settings: %s can't be written (a read-only or full folder?): playing with %s, and changes made in the menu "
                       "won't be kept", qilin::utf8_path(file).c_str(), text.empty() ? "the defaults" : "the old file's settings");
        if (problems) problems->push_back(std::string(game().exe) + ".ini can't be written: changes made in the menu won't be kept");
        return s;
    }
    if (!text.empty()) {
        std::error_code ec;
        std::filesystem::rename(old, folder / "settings.ini.old", ec);
        if (ec)
            qilin::rt::log("settings: carried %s over into %s (the old file stays where it is: %s)", qilin::utf8_path(old).c_str(),
                           qilin::utf8_path(file).c_str(), ec.message().c_str());
        else
            qilin::rt::log("settings: moved %s into %s (the old file is settings.ini.old)", qilin::utf8_path(old).c_str(), qilin::utf8_path(file).c_str());
    } else {
        qilin::rt::log("settings: wrote the defaults to %s", qilin::utf8_path(file).c_str());
    }
    return s;
}

}  // namespace party

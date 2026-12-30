// The settings file: <exe>.ini (wiiplay.ini, ...) in the game's data folder (host/paths.hpp),
// as the other Qilin recomps keep theirs: [display], [controls] and
// [console] sections, written with every key and its comments the first time
// the game runs. The settings menu (F1 or Esc in the game) changes them and
// saves them back; the file can be edited by hand too. A preset sets the
// enhancements' defaults and any key after it overrides one. A file with a
// line that can't be read is kept as <name>.bad and the rest of it used, the
// line named on screen. Up to v0.17.0 the file was settings.ini: it's read
// once and replaced.
//
// Runtime code: no std::format (macOS 10.15).
#pragma once

#include <cstdint>
#include <memory>
#include <filesystem>
#include <string>
#include <vector>

#include "qilin/host/audio.hpp"
#include "qilin/host/picture.hpp"

namespace party {

// What the player can do with a Wii Remote (controls.cpp): its buttons (the
// cross pad as the player sees it: held sideways, the remote's own is turned
// a quarter), a Nunchuk's, the strokes made with them (motion.hpp: swings,
// thrusts, a flick, a shake), the twist and the tilt; holding it sideways, and
// pointing it back at the middle.
enum Control : unsigned {
    kCtlUp, kCtlDown, kCtlLeft, kCtlRight, kCtlOne, kCtlTwo, kCtlA, kCtlPlus, kCtlMinus, kCtlHome,
    kCtlB, kCtlC, kCtlZ, kCtlStickUp, kCtlStickDown, kCtlStickLeft, kCtlStickRight,
    kCtlSwingLeft, kCtlSwingRight, kCtlSwingUp, kCtlSwingDown, kCtlThrust, kCtlNunchukThrust, kCtlFlick, kCtlShake,
    kCtlTwistLeft, kCtlTwistRight, kCtlTiltForward, kCtlTiltBack, kCtlSideways, kCtlRecentre,
    kCtlMute,  // the sound off or on
    kControlCount
};
const char* control_name(Control c);   // as the file names it: "one"
const char* control_label(Control c);  // as the menu shows it: "1"

// One input that presses a control.
struct Binding {
    enum Kind { kPad, kKey, kMouse } kind = kPad;
    uint32_t pad = 0;  // kPad: a qilin::host::PadButton bit
    std::string key;   // kKey: the key's name, as SDL names keys ("X", "Space", "Left")
    // (Key names alike whatever their case, as SDL looks them up: a hand-written "key:a" and the
    // menu's "A" were two bindings, and one key ended up on two controls.)
    bool operator==(const Binding& o) const {
        if (kind != o.kind || pad != o.pad || key.size() != o.key.size()) return false;
        for (size_t i = 0; i < key.size(); ++i) {
            const auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? char(ch - 'A' + 'a') : ch; };
            if (lower(key[i]) != lower(o.key[i])) return false;
        }
        return true;
    }
};
// As the file writes it ("pad:A", "key:Space", "mouse", "mouse:right"), and
// as the menu shows it ("Pad A", "Space", "Mouse", "Mouse right"). A mouse
// binding's `pad` is 0 for its left button, else kPadMouseRight or kPadMouseMiddle.
std::string binding_text(const Binding& b);
std::string binding_label(const Binding& b);
// The pad buttons that can be bound, by the file's names.
const char* pad_button_name(uint32_t bit);  // null if it isn't one
// Keys kept for the program: Escape and F1 (the menu), F3 (frame times), F9 (a capture for a report), F11 (full screen).
bool key_reserved(const std::string& name);

// The HUD where the picture is wider than the console's own shape: at the
// screen's edges, in the middle (where the console's picture would be), or
// stretched with the picture.
enum class Hud : uint8_t { edges, middle, stretched };
// Where the HUD's corners are: where the game puts them, or moved in from the screen's edges by
// Settings::hud_inset_x and hud_inset_y (after Simpsons Road Rage's; hud.hpp's set_insets).
enum class HudPlacement : uint8_t { original, custom };
// Pictures a second: the game's own 60 (each frame shown as it comes), the
// display's refresh rate, as many as the computer draws, or a number of the
// player's own (Settings::frame_rate_hz). Above the game's
// own they are pictures drawn between its frames (interp.hpp).
enum class FrameRate : uint8_t { original, display, unlimited, custom };
inline constexpr unsigned kFrameRateLeast = 61, kFrameRateMost = 1000;  // custom's range
inline constexpr unsigned kMenuSizeLeast = 75, kMenuSizeMost = 200;     // Settings::menu_size's
// AMD FSR 3 (docs/enhancements.md, C): the 3D scene smoothed over frames at the internal
// resolution (native), or drawn 1.5, 1.7 or 2 times smaller and made whole (quality, balanced,
// performance).
enum class Fsr3 : uint8_t { off, native, quality, balanced, performance };
// How many times smaller FSR 3 draws the scene (1: off and native).
inline float fsr3_ratio(Fsr3 f) {
    return f == Fsr3::quality ? 1.5f : f == Fsr3::balanced ? 1.7f : f == Fsr3::performance ? 2.0f : 1.0f;
}
// The least internal_scale a mode is offered at: what FSR 3 is given (the internal resolution
// over its ratio) at least twice the console's 640x528 (2x native, 3x quality, 4x balanced and
// performance). Below it the mode is off, and msaa is the anti-aliasing as ever.
inline unsigned fsr3_least_scale(Fsr3 f) {
    return f == Fsr3::off ? 0u : f == Fsr3::native ? 2u : f == Fsr3::quality ? 3u : 4u;
}
inline bool fsr3_allowed(Fsr3 f, unsigned scale) { return f != Fsr3::off && scale >= fsr3_least_scale(f); }

// Settings::window_x and window_y for a window centred on its display.
inline constexpr int kWindowCentered = -32768;

// [display] menu_language's names (menu_text.hpp's languages).
inline constexpr const char* kMenuLanguages[] = {"english", "german", "french", "spanish", "italian"};

struct Settings {
    // [display]
    std::shared_ptr<const Settings> enhanced_display;  // set only during Original comparison
    bool fullscreen = false;          // borderless, at the desktop's mode (F11 or Alt+Enter switch it)
    std::string monitor;              // the display's name (empty: the main one)
    // The picture's shape, width:height (from 4:3 to 4:1): wider than the console's
    // own (16:9, or 4:3 with [console] widescreen off) shows more at the sides in a
    // 3D scene (enhance.hpp); 0:0 is the console's own; aspect_auto: the screen's.
    unsigned aspect_w = 0, aspect_h = 0;
    bool aspect_auto = false;
    Hud hud = Hud::edges;
    HudPlacement hud_placement = HudPlacement::original;
    unsigned hud_inset_x = 0, hud_inset_y = 0;  // custom: percent of the screen's width and height, 0-25
    qilin::host::Scaling scaling = qilin::host::Scaling::fit;
    bool smooth = true;               // bilinear; off: nearest pixel
    bool smaa = false;                // SMAA 1x anti-aliasing
    bool fsr = false;                 // AMD FSR 1 where the picture is shown larger than it's drawn
    unsigned sharpness = 80;          // FSR's sharpening, 0-100
    qilin::host::Look look = qilin::host::Look::plain;
    unsigned scanlines = 60;          // CRT: the gaps between raster lines, 0-100 (percent dark)
    unsigned mask = 30;               // CRT: the phosphor stripes, 0-100
    // The picture's colours, percent (100: the game's own), and an aid for eyes that tell colours apart less well.
    unsigned brightness = 100, contrast = 100, gamma = 100, saturation = 100;
    unsigned colour_aid = 0, colour_aid_strength = 100;  // qilin::host::ColourAid: 0 off, 1 protan, 2 deutan, 3 tritan
    unsigned scale = 1;               // internal_scale: the EFB at 1-8x the console's 640x528; 0: auto (main.cpp)
    unsigned anisotropy = 1;          // texture filtering: 1 (the console's), 2, 4, 8 or 16
    unsigned msaa = 1;                // multisampling, samples a pixel: 1 (off, the console's), 2, 4 or 8
    Fsr3 fsr3 = Fsr3::off;            // AMD FSR 3 in place of msaa, where the internal resolution allows (fsr3_allowed)
    bool fsr3_frame_generation = false;  // with FSR 3 and frame_rate above 60: its made frames are the pictures between
    unsigned draw_distance = 1;      // perspective far plane multiplier
    int lod_bias = 0;                 // texture_lod_bias in quarters (-8 to 8: -2 to +2), added to each mipmapped texture's own
    bool true_color = true;           // 24-bit colour; false: the console's 18 bits, dithered (Original comparison)
    bool vsync = true;                // at the display's refresh (no tearing); off: the lowest latency
    bool low_latency = true;          // with vsync: at most one frame waiting for the display
    FrameRate frame_rate = FrameRate::original;  // above 60: pictures between the game's frames (off by default)
    unsigned frame_rate_hz = 90;      // custom: pictures a second (the file's frame_rate = 90)
    unsigned menu_size = 100;         // the settings menu's and the readouts' size, percent
    unsigned menu_language = 0;       // the settings menu's own words: 0 the system's language, else 1 + its place in kMenuLanguages
    std::string gpu;                  // the graphics device's name (empty: the best one)
    bool performance_overlay = false; // frame rate, 1% and 0.1% lows and frame times in a corner (F3 switches it)
    bool variable_refresh = false;    // a G-Sync/FreeSync/VRR display: no mode switch, no locking to the refresh
    bool texture_dump = false;        // texture packs: every texture the game draws saved to textures/dump in the data folder
    bool texture_load = true;         // ... the replacements in textures/load drawn in their place
    // The window as last left (not in full screen): size (0: 1280x720), place (kWindowCentered:
    // centred on its display) and whether it's maximized.
    unsigned window_width = 0, window_height = 0;
    int window_x = kWindowCentered, window_y = kWindowCentered;
    bool window_maximized = false;
#if defined(__ANDROID__)
    bool pause_unfocused = true;      // the game paused while another app has the focus (split screen, the notifications, a call's screen)
#else
    bool pause_unfocused = false;     // the game paused while another window has the focus
#endif
    // [controls]
    std::string controller1, controller2, controller3, controller4;  // device identity; empty: automatic assignment
    unsigned stick_threshold = 50, trigger_threshold = 50, pointer_deadzone = 25, rumble_strength = 100;
    unsigned volume = 100;
    bool muted = false;               // no sound, the volume kept (a control of the player's own switches it)
    bool mono = false;                // both sides mixed for both ears
    int balance = 0;                  // -100 (left only) to 100 (right only)
    bool night_mode = false;          // loud moments quieter and quiet ones louder
    bool mute_unfocused = false;
    bool pause_on_disconnect = false;  // the settings menu opens (pausing) when a playing controller is unplugged
    bool pause_asleep = true;          // ... and when the computer has slept (sleep_watch.hpp)
    std::string sound_device;  // a playback device by name (Billy Hatcher's); empty: the system's default. From the next start.
    unsigned sound_latency_ms = qilin::host::AudioOut::kDefaultLatencyMs;  // queued ahead of the device, 10-200 (raised to what it can be kept fed with). From the next start.
    bool rumble = true;  // the Wii Remote's rumble on the controller
    bool phone_rumble = false;  // Android: ... on the phone itself while playing by touch
    // The other players' Wii Remotes: 0 none, every controller plays the first remote; 1 (the
    // default: Wii Party is a game for four) each controller a remote of its own in the order they
    // join, the first with the keyboard and mouse; 2 the first controller the second remote, player
    // one on the keyboard and mouse alone. With 1 or 2, players three and four too: the next to join.
    unsigned second_player = 1;
    // A Nunchuk in each Wii Remote: 0 the game's usual (Wii Sports: plugged in for Boxing,
    // out again after; Resort: yes, for Archery, Cycling, ...; Wii Play: no), 1 always, 2 never.
    unsigned nunchuk = 0;
    // A controller with motion sensors moves its Wii Remote (and points with it).
    bool motion_controls = true;
    bool speaker = true;  // the Wii Remote speaker's sounds, from the PC's speakers
    bool speaker_spread = true;  // each remote's speaker from its own place, left to right by player
    std::vector<Binding> controls[kControlCount];
    // [console]: what the game reads as the Wii's own settings
    unsigned language = 1;   // 1 English, 2 German, 3 French, 4 Spanish, 5 Italian (SC's codes; a USA disc has 1, 3 and 4)
    bool widescreen = true;  // 16:9 rather than 4:3
    unsigned sound = 1;      // 0 mono, 1 stereo

    // Session state, never written to the INI. A failed recovery must not
    // let a later menu save or autosave discard the original file.
    bool save_allowed = true;
    bool first_start = false;  // no settings file was there: the menu says how it is opened
};

Settings default_settings();
void set_original_display(Settings& s, bool original);
// The picture's settings for the least delay between a press and the screen (it may tear).
void least_delay(Settings& s);
// The menu's buttons: "low-end" (a weak device), "balanced" or "desktop", several display settings at once.
void apply_preset(Settings& s, const std::string& name);
// The picture's settings back to their defaults; the window, the display, the graphics device, the menu's size
// and the texture dump stay.
void reset_picture(Settings& s);
// The picture as the display takes it.
qilin::host::Picture picture_of(const Settings& s);
// The console's own picture shape: 16:9 with [console] widescreen, else 4:3.
float console_aspect(const Settings& s);
// The picture's shape to show the game at (width over height), on a screen of
// shape `screen`: the aspect setting's, never narrower than the console's own
// nor wider than 4:1.
float aspect_ratio(const Settings& s, float screen);
// The same for a console set to `console` (the shape the game started with: a Widescreen ticked in the
// menu is the game's only at its next start, and widened its 4:3 picture at once).
float aspect_ratio(const Settings& s, float screen, float console);

// Read settings from text. On a problem: false, with `error` saying what
// and where ("line 12: ..."). `legacy`: v0.17.0's settings.ini ([video]
// scale; Escape bound to Home is moved to H, Escape now opening the menu).
bool parse_settings(const std::string& text, Settings& out, std::string& error, bool legacy = false);
// The same, past its mistakes: every line that reads is taken, each that
// doesn't is said in `errors` ("line 12: ...") and left at its default.
Settings parse_settings_keeping_going(const std::string& text, std::vector<std::string>& errors, bool legacy = false);

// The file's text for the given settings, with comments explaining each part.
std::string settings_text(const Settings& s);

// <exe>.ini in `folder` (game.hpp): read it, or write the defaults there if it's
// missing (from v0.17.0's settings.ini, if that's there). A file with
// mistakes doesn't stop the program: the lines that read are kept, the file
// as it was is copied to <exe>.ini.bad and written again clean, and what
// went wrong is added to `problems` (for the player; the log has it all).
Settings load_settings(const std::filesystem::path& folder, std::vector<std::string>* problems = nullptr);
// Write it back (through a temporary file, so a failure leaves the old one);
// false if it can't be written. Left alone when it holds just that already; one
// edited since it was read is kept beside it as <exe>.ini.edited.
bool save_settings(const std::filesystem::path& folder, const Settings& s);
std::filesystem::path settings_file(const std::filesystem::path& folder);
// The settings that aren't the defaults', "section.key = value", for the log and a report: a device's
// or a screen's own name is only "(set)".
std::vector<std::string> changed_settings(const Settings& s);

}  // namespace party

// The settings file (party/src/settings.cpp): what it writes reads back
// the same, edits are read, and mistakes are reported with their line.
#include <chrono>
#include <cstdio>
#include <limits>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "settings.hpp"
#include "qilin/host/pad.hpp"

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}

bool same(const party::Settings& a, const party::Settings& b) {
    if (a.scale != b.scale || a.fullscreen != b.fullscreen || a.monitor != b.monitor ||
        a.scaling != b.scaling || a.smooth != b.smooth || a.smaa != b.smaa || a.fsr != b.fsr || a.sharpness != b.sharpness || a.look != b.look || a.scanlines != b.scanlines || a.mask != b.mask ||
        a.anisotropy != b.anisotropy || a.msaa != b.msaa || a.fsr3 != b.fsr3 || a.fsr3_frame_generation != b.fsr3_frame_generation || a.draw_distance != b.draw_distance || a.lod_bias != b.lod_bias || a.true_color != b.true_color || a.vsync != b.vsync || a.low_latency != b.low_latency || a.gpu != b.gpu || a.rumble != b.rumble || a.second_player != b.second_player || a.speaker != b.speaker || a.speaker_spread != b.speaker_spread ||
        a.controller1 != b.controller1 || a.controller2 != b.controller2 || a.stick_threshold != b.stick_threshold ||
        a.trigger_threshold != b.trigger_threshold || a.pointer_deadzone != b.pointer_deadzone || a.rumble_strength != b.rumble_strength || a.phone_rumble != b.phone_rumble ||
        a.brightness != b.brightness || a.contrast != b.contrast || a.gamma != b.gamma || a.saturation != b.saturation ||
        a.colour_aid != b.colour_aid || a.colour_aid_strength != b.colour_aid_strength || a.muted != b.muted || a.mono != b.mono || a.balance != b.balance || a.night_mode != b.night_mode ||
        a.volume != b.volume || a.mute_unfocused != b.mute_unfocused || a.language != b.language || a.widescreen != b.widescreen || a.sound != b.sound ||
        a.aspect_w != b.aspect_w || a.aspect_h != b.aspect_h || a.aspect_auto != b.aspect_auto || a.hud != b.hud || a.sound_device != b.sound_device || a.sound_latency_ms != b.sound_latency_ms || a.hud_placement != b.hud_placement || a.hud_inset_x != b.hud_inset_x || a.hud_inset_y != b.hud_inset_y || a.frame_rate != b.frame_rate || a.menu_size != b.menu_size || a.menu_language != b.menu_language ||
        a.window_width != b.window_width || a.window_height != b.window_height || a.window_x != b.window_x || a.window_y != b.window_y ||
        a.window_maximized != b.window_maximized || a.pause_unfocused != b.pause_unfocused || a.pause_on_disconnect != b.pause_on_disconnect || a.pause_asleep != b.pause_asleep ||
        a.texture_dump != b.texture_dump || a.texture_load != b.texture_load)
        return false;
    for (unsigned c = 0; c < party::kControlCount; ++c) {
        if (a.controls[c].size() != b.controls[c].size()) return false;
        for (size_t i = 0; i < a.controls[c].size(); ++i) {
            const auto &x = a.controls[c][i], &y = b.controls[c][i];
            if (x.kind != y.kind || x.pad != y.pad || x.key != y.key) return false;
        }
    }
    return true;
}

// The error a text gives, or "" if it reads.
std::string error_of(const std::string& text, bool legacy = false) {
    party::Settings s;
    std::string e;
    return party::parse_settings(text, s, e, legacy) ? "" : e;
}

#include "settings_cross_regressions.inc"

}  // namespace

int main() {
    {
        party::Settings display;
        display.scale = 3;
        display.anisotropy = 8;
        display.draw_distance = 4;
        display.scaling = qilin::host::Scaling::stretch;
        const std::string saved = party::settings_text(display);
        party::set_original_display(display, true);
        check(display.scaling == qilin::host::Scaling::fit, "Original keeps the console picture's shape");
        check(display.scale == 1 && display.anisotropy == 1, "Original uses native resolution and filtering");
        check(display.draw_distance == 1, "Original draws as far as the console, no further");
        check(party::settings_text(display) == saved, "Original does not change the saved picture settings");
        party::set_original_display(display, false);
        check(display.scaling == qilin::host::Scaling::stretch, "leaving Original restores stretch scaling");
        check(display.scale == 3 && display.anisotropy == 8 && display.draw_distance == 4, "leaving Original restores the enhanced settings");
    }
    {
        party::Settings s, back;
        std::string e;
        s.lod_bias = -2;
        const std::string text = party::settings_text(s);
        check(text.find("\ntexture_lod_bias = -0.5\n") != std::string::npos && party::parse_settings(text, back, e) && back.lod_bias == -2,
              "a LOD bias of -0.5 is written with a point and reads back");
        party::Binding lower{party::Binding::kKey, 0, "a"}, upper{party::Binding::kKey, 0, "A"};
        check(lower == upper, "key:a and the menu's A are the same key");
    }
    test_cross_game_settings();
    {
        std::vector<std::string> errors;
        const auto settings = party::parse_settings_keeping_going("[display]\nvsync = invalid\nvsync = false\nvsync = true\n", errors);
        check(!settings.vsync && errors.size() == 2 && errors.back().find("set twice") != std::string::npos,
              "settings recovery keeps the first valid declaration of a key");
        errors.clear();
        const auto recovered = party::parse_settings_keeping_going("[old]\nfuture = \"unterminated\n  [display]\nvsync = false\n", errors);
        check(!recovered.vsync && errors.size() == 1, "recovery skips unknown section contents until the next header");
    }
    using party::Binding;
    namespace host = qilin::host;
    const party::Settings d = party::default_settings();
    {
        // On a Switch Pro Controller (B bottom, A right, Y left, X top), the defaults put the Wii Remote's
        // A on the button printed A (east), B on B (south), 1 on X (north) and 2 on Y (west).
        using host::FaceLabel;
        const auto faces = host::face_buttons({FaceLabel::b, FaceLabel::a, FaceLabel::y, FaceLabel::x});
        const auto bound = [&](party::Control c, uint32_t bit) {
            for (const Binding& b : d.controls[c])
                if (b.kind == Binding::kPad && b.pad == bit) return true;
            return false;
        };
        check(bound(party::kCtlA, faces[1]) && bound(party::kCtlB, faces[0]) && bound(party::kCtlOne, faces[3]) &&
                  bound(party::kCtlTwo, faces[2]),
              "the defaults put A, B, 1 and 2 on a Switch pad's buttons printed A, B, X and Y");
        // Players two to four have only their controllers (the keyboard is player one's): every stroke
        // a Wii Party minigame asks for, and turning the remote sideways and pointing it back, has a pad button.
        const auto on_pad = [&](party::Control c) {
            for (const Binding& b : d.controls[c])
                if (b.kind == Binding::kPad) return true;
            return false;
        };
        check(on_pad(party::kCtlShake) && on_pad(party::kCtlSideways) && on_pad(party::kCtlRecentre) && on_pad(party::kCtlThrust) &&
                  on_pad(party::kCtlTwistLeft) && on_pad(party::kCtlTwistRight),
              "shake, sideways, recentre, thrust and twist are on every controller by default");
    }

    {
        party::Settings s;
        std::string e;
        check(party::parse_settings(party::settings_text(d), s, e) && same(s, d), "the defaults read back as written");
    }
    {
        party::Settings s;
        std::string e;
        check(party::parse_settings("", s, e) && same(s, d), "an empty file means the defaults");
    }
    {
        party::Settings s, written = d, back;
        std::string e;
        written.texture_dump = true, written.texture_load = false;
        check(!d.texture_dump && d.texture_load &&
                  party::parse_settings("[display]\ntexture_dump = true\ntexture_load = false\n", s, e) && s.texture_dump && !s.texture_load &&
                  error_of("[display]\ntexture_dump = yes\n").find("texture_dump is true or false") != std::string::npos &&
                  party::parse_settings(party::settings_text(written), back, e) && same(back, written),
              "texture packs: dumping off and loading on by default, both switches read and written");
    }
    {
        party::Settings s;
        std::string e;
        const bool ok = party::parse_settings(
            "[Display]\n"
            "internal_scale = 3   # sharper\n"
            "\n"
            "[controls]\n"
            "  TWO = pad:Y , KEY:Right Shift,mouse\n"
            "home =\n",
            s, e);
        check(ok && s.scale == 3, "internal_scale is read, sections and names in any case");
        check(ok && s.controls[party::kCtlTwo].size() == 3 && s.controls[party::kCtlTwo][0].pad == host::kPadY &&
                  s.controls[party::kCtlTwo][1].kind == Binding::kKey &&
                  s.controls[party::kCtlTwo][1].key == "Right Shift" &&
                  s.controls[party::kCtlTwo][2].kind == Binding::kMouse,
              "a control takes pads, keys with spaces in their names, and the mouse");
        check(ok && s.controls[party::kCtlHome].empty(), "an empty list leaves a control unused");
        party::Settings untouched = s;
        untouched.scale = d.scale;
        untouched.controls[party::kCtlTwo] = d.controls[party::kCtlTwo];
        untouched.controls[party::kCtlHome] = d.controls[party::kCtlHome];
        check(ok && same(untouched, d), "controls not mentioned keep their defaults");
    }
    check(error_of("[controls]\njab = pad:A\n").rfind("line 2: 'jab' isn't a Wii Remote button", 0) == 0,
          "an unknown control is reported with its line");
    check(error_of("[controls]\none = pad:Z\n").rfind("line 2: 'Z' isn't a pad button", 0) == 0, "an unknown pad button");
    check(error_of("[controls]\none = Z\n").rfind("line 2: 'Z' isn't an input", 0) == 0, "an input without its kind");
    check(error_of("[display]\ninternal_scale = 9\n").rfind("line 2: internal_scale is a whole number from 1 to 8", 0) == 0,
          "a scale out of range");
    {
        party::Settings s;
        std::string e;
        check(party::parse_settings("[display]\ninternal_scale = auto\nmatch_refresh = true\nvariable_refresh = true\n", s, e) &&
                  s.scale == 0 && !party::picture_of(s).match_refresh && s.variable_refresh,
              "auto scale and the refresh switches");
    }
    check(error_of("[video]\nscale = 2\n").rfind("line 1: there's no section [video]", 0) == 0, "v0.17.0's [video] only in the old file");
    {
        party::Settings s;
        std::string e;
        const bool ok = party::parse_settings("[video]\nscale = 4\n[controls]\nhome = pad:Guide, key:Escape\n", s, e, true);
        check(ok && s.scale == 4, "the old file's scale carries over");
        check(ok && !s.controls[party::kCtlHome].empty() && s.controls[party::kCtlHome].back().key == "H",
              "the old file's Escape (now the menu's) becomes H");
    }
    {  // chords: two pad buttons held together, written back as read
        party::Settings s, back;
        std::string e;
        const bool ok = party::parse_settings("[controls]\nswing_up = pad:LB + Up, key:I\nhome = pad:Start+lb\n", s, e);
        check(ok && s.controls[party::kCtlSwingUp].size() == 2 && s.controls[party::kCtlSwingUp][0].pad == (host::kPadLB | host::kPadUp) &&
                  s.controls[party::kCtlHome].size() == 1 && s.controls[party::kCtlHome][0].pad == (host::kPadLB | host::kPadStart),
              "a chord of pad buttons reads, in any order and case");
        check(party::binding_text(s.controls[party::kCtlSwingUp][0]) == "pad:Up+LB" &&
                  party::binding_label(s.controls[party::kCtlHome][0]) == "Pad Start + Pad LB" &&
                  party::parse_settings(party::settings_text(s), back, e) && same(back, s),
              "a chord is written as pad:A+B and read back the same");
        check(error_of("[controls]\nhome = pad:LB+Z\n").find("'Z' isn't a pad button") != std::string::npos, "a chord's unknown button");
        check(party::parse_settings("[controls]\nhome = pad:Guide, key:H\nswing_left = key:J\nswing_up = key:W\n", s, e) &&
                  s.controls[party::kCtlHome] == d.controls[party::kCtlHome] && s.controls[party::kCtlSwingLeft] == d.controls[party::kCtlSwingLeft] &&
                  s.controls[party::kCtlSwingUp].size() == 1 && s.controls[party::kCtlSwingUp][0].key == "W",
              "a file's old default Home and swings take the controller chords; a player's own binding stays");
    }
    check(error_of("[controls]\nplus = key:F1\n").find("kept for the program") != std::string::npos, "F1 can't be bound");
    check(error_of("[controls]\nplus = key:escape\n").find("kept for the program") != std::string::npos, "nor Escape");
    check(error_of("[controls]\nplus = key:F9\n").find("kept for the program") != std::string::npos, "nor F9 (a capture)");
    {  // the comma key, as the menu binds it (SDL names it ","), is written key:, and read back
        party::Settings s = party::default_settings(), back;
        s.controls[party::kCtlA] = {Binding{Binding::kKey, 0, ","}, Binding{Binding::kPad, host::kPadB, {}}};
        s.controls[party::kCtlOne] = {Binding{Binding::kPad, host::kPadA, {}}, Binding{Binding::kKey, 0, ","}};
        s.controls[party::kCtlTwo] = {Binding{Binding::kKey, 0, "Keypad ,"}, Binding{Binding::kPad, host::kPadX, {}}};  // the keypad's
        s.controls[party::kCtlPlus] = {Binding{Binding::kPad, host::kPadY, {}}, Binding{Binding::kKey, 0, "Keypad ,"}};
        std::string e;
        check(party::parse_settings(party::settings_text(s), back, e) && back.controls[party::kCtlA] == s.controls[party::kCtlA] &&
                  back.controls[party::kCtlOne] == s.controls[party::kCtlOne] && back.controls[party::kCtlTwo] == s.controls[party::kCtlTwo] &&
                  back.controls[party::kCtlPlus] == s.controls[party::kCtlPlus],
              "the comma key reads back from the file, first or last in a list");
        check(error_of("[controls]\na = key:, pad:B\n").find("needs a key's name") != std::string::npos,
              "but key: followed by another input is still a key without a name");
    }
    {  // a key whose name has a # (SDL's "Keypad #") isn't cut short there, as a comment
        party::Settings s = party::default_settings(), back;
        s.controls[party::kCtlA] = {Binding{Binding::kKey, 0, "Keypad #"}, Binding{Binding::kPad, host::kPadB, {}}};
        std::string e;
        check(party::parse_settings(party::settings_text(s), back, e) && back.controls[party::kCtlA] == s.controls[party::kCtlA],
              "a key named with a # reads back from the file");
    }
    {
        party::Settings s;
        std::string e;
        const bool ok = party::parse_settings("[display]\npreset = desktop\nanisotropy = 4\n", s, e);
        check(ok && s.scale == 0 && s.anisotropy == 4, "a preset, then a key that overrides it");
        check(!party::parse_settings("[display]\npreset = huge\n", s, e) && e.find("presets are") != std::string::npos,
              "an unknown preset");
        check(error_of("[display]\nanisotropy = 3\n").find("1, 2, 4, 8 or 16") != std::string::npos, "anisotropy is a power of two");
        check(!error_of("[display]\nmenu_language = klingon\n").empty(), "a language the menu doesn't have");
        check(s.msaa == 4 && party::Settings{}.msaa == 1, "multisampling: off by default, 4x in the desktop preset");
        {
            party::Settings o, l;
            std::string eo;
            check(party::parse_settings("[display]\npreset = original\n", o, eo) && o.msaa == 1 &&
                      party::parse_settings("[display]\npreset = low-end\n", l, eo) && l.msaa == 1,
                  "multisampling: off in the original and low-end presets");
        }
        check(party::parse_settings("[display]\nmsaa = off\n", s, e) && s.msaa == 1 && party::parse_settings("[display]\nmsaa = 2\n", s, e) &&
                  s.msaa == 2 && party::settings_text(s).find("\nmsaa = 2\n") != std::string::npos &&
                  party::settings_text(party::Settings{}).find("\nmsaa = off\n") != std::string::npos,
              "msaa: off, 2, 4 or 8, written back as read");
        check(error_of("[display]\nmsaa = 3\n").find("msaa is off, 2, 4 or 8") != std::string::npos &&
                  error_of("[display]\nmsaa = 16\n").find("msaa is off, 2, 4 or 8") != std::string::npos &&
                  error_of("[display]\nmsaa = lots\n").find("msaa is off, 2, 4 or 8") != std::string::npos,
              "msaa that isn't off or a power of two up to 8");
        check(party::Settings{}.fsr3 == party::Fsr3::off && !party::Settings{}.fsr3_frame_generation &&
                  party::settings_text(party::Settings{}).find("\nfsr3 = off\nfsr3_frame_generation = false\n") != std::string::npos,
              "FSR 3: off by default, and written so");
        check(party::parse_settings("[display]\nfsr3 = quality\nfsr3_frame_generation = true\n", s, e) && s.fsr3 == party::Fsr3::quality &&
                  s.fsr3_frame_generation && party::settings_text(s).find("\nfsr3 = quality\nfsr3_frame_generation = true\n") != std::string::npos &&
                  error_of("[display]\nfsr3 = ultra\n").find("fsr3 is off, native") != std::string::npos,
              "fsr3: its modes, written back as read");
        check(!party::fsr3_allowed(party::Fsr3::native, 1) && party::fsr3_allowed(party::Fsr3::native, 2) &&
                  !party::fsr3_allowed(party::Fsr3::quality, 2) && party::fsr3_allowed(party::Fsr3::quality, 3) &&
                  !party::fsr3_allowed(party::Fsr3::balanced, 3) && party::fsr3_allowed(party::Fsr3::balanced, 4) &&
                  !party::fsr3_allowed(party::Fsr3::performance, 3) && party::fsr3_allowed(party::Fsr3::performance, 4) &&
                  !party::fsr3_allowed(party::Fsr3::off, 8),
              "FSR 3 is offered where it's given at least twice the console's resolution");
        party::Settings o, l, t;
        std::string eo;
        check(party::parse_settings("[display]\npreset = original\n", o, eo) && !o.true_color &&
                  party::parse_settings("[display]\npreset = low-end\n", l, eo) && l.true_color &&
                  party::parse_settings("[display]\npreset = original\ntrue_color = true\n", t, eo) && t.true_color && s.true_color,
              "true colour: off in the original preset alone, and a key of its own");
    }
    {
        party::Settings s = d;
        s.fullscreen = true, s.monitor = "DELL U2720Q", s.scaling = qilin::host::Scaling::integer;
        s.smooth = false, s.look = qilin::host::Look::crt, s.scanlines = 80, s.mask = 0, s.scale = 5, s.anisotropy = 8, s.msaa = 8, s.fsr3 = party::Fsr3::balanced, s.fsr3_frame_generation = true;
        s.vsync = false, s.gpu = "AMD Radeon RX 6600", s.rumble = false, s.second_player = 2, s.speaker = false, s.speaker_spread = false, s.language = 3, s.widescreen = false, s.sound = 0;
        s.controller1 = "guid:n:70616431:0", s.controller2 = "guid:n:70616432:0";
        s.stick_threshold = 20, s.trigger_threshold = 30, s.pointer_deadzone = 10, s.rumble_strength = 45, s.phone_rumble = true;
        s.volume = 65, s.mute_unfocused = true, s.muted = true, s.mono = true, s.balance = -35, s.night_mode = true;
        s.brightness = 110, s.contrast = 90, s.gamma = 120, s.saturation = 80, s.colour_aid = 2, s.colour_aid_strength = 60;
        s.window_width = 1920, s.window_height = 1080, s.window_x = -1820, s.window_y = 40, s.window_maximized = true;
        s.pause_unfocused = true, s.pause_on_disconnect = true, s.pause_asleep = false;
        s.smaa = true, s.fsr = true, s.sharpness = 35;
        s.sound_device = "Speakers (High Definition Audio Device)", s.sound_latency_ms = 15;
        s.hud_placement = party::HudPlacement::custom, s.hud_inset_x = 5, s.hud_inset_y = 25;
        s.aspect_w = 64, s.aspect_h = 27, s.hud = party::Hud::middle, s.frame_rate = party::FrameRate::unlimited;
        s.low_latency = false, s.variable_refresh = true, s.performance_overlay = true, s.menu_size = 125, s.menu_language = 3;
        s.texture_dump = true, s.texture_load = false, s.draw_distance = 16, s.lod_bias = -3, s.true_color = false;
        s.controller3 = "guid:n:70616433:0", s.controller4 = "guid:n:70616434:0", s.nunchuk = 2, s.motion_controls = false;
        for (unsigned c = 0; c < party::kControlCount; ++c) s.controls[c] = {{Binding::kKey, 0, "Keypad " + std::to_string(c)}};
        s.controls[party::kCtlOne] = {{Binding::kPad, host::kPadLT, {}}, {Binding::kKey, 0, "Left Shift"}};
        party::Settings back;
        std::string e;
        check(party::parse_settings(party::settings_text(s), back, e) && same(back, s), "every setting reads back as written");
        // ... every one: each key the file has is written otherwise for s than for the defaults (a key
        // added to the file and not to s above would read back unchecked).
        const auto keys = [](const std::string& text) {
            std::map<std::string, std::string> out;
            std::string section;
            std::istringstream in(text);
            for (std::string l; std::getline(in, l);) {
                if (l.empty() || l[0] == '#') continue;
                if (l[0] == '[') section = l;
                else if (const size_t eq = l.find(" ="); eq != std::string::npos) out[section + l.substr(0, eq)] = l.substr(eq);
            }
            return out;
        };
        const auto written = keys(party::settings_text(s)), defaults = keys(party::settings_text(d));
        std::string unchanged;
        for (const auto& [key, value] : defaults)
            if (!written.contains(key) || written.at(key) == value) unchanged += " " + key;
        check(!defaults.empty() && unchanged.empty(), ("every key of the file is in that check (unchanged:" + unchanged + ")").c_str());
        check(party::settings_text(back) == party::settings_text(s), "and every one is written back as it was read");
        s.aspect_w = s.aspect_h = 0, s.aspect_auto = true, s.hud = party::Hud::stretched;
        check(party::parse_settings(party::settings_text(s), back, e) && same(back, s), "aspect auto and a stretched HUD read back");
    }
    {
        // The picture's shape: the console's own unless asked for wider, never past 4:1.
        party::Settings s;
        std::string e;
        check(d.aspect_w == 0 && d.aspect_h == 0 && !d.aspect_auto && d.hud == party::Hud::edges, "the console's shape by default");
        check(party::aspect_ratio(d, 3.0f, 4.0f / 3.0f) == 4.0f / 3.0f,
              "a console that started 4:3 stays 4:3 when Widescreen is ticked before its next start");
        check(party::aspect_ratio(d, 3.0f) == 16.0f / 9.0f, "by default the console's 16:9 whatever the screen");
        check(party::parse_settings("[display]\naspect = 21:9\nhud = middle\n", s, e) && s.aspect_w == 21 && s.aspect_h == 9 &&
                  s.hud == party::Hud::middle && party::aspect_ratio(s, 1.0f) == 21.0f / 9.0f,
              "aspect width:height and the HUD's place");
        check(party::parse_settings("[display]\naspect = auto\n", s, e) && s.aspect_auto && party::aspect_ratio(s, 2.4f) == 2.4f &&
                  party::aspect_ratio(s, 1.25f) == 16.0f / 9.0f && party::aspect_ratio(s, 6.0f) == 4.0f,
              "auto: the screen's, between the console's and 4:1");
        check(party::parse_settings("[display]\naspect = 4:3\n[console]\nwidescreen = false\n", s, e) &&
                  party::aspect_ratio(s, 2.0f) == 4.0f / 3.0f && party::console_aspect(s) == 4.0f / 3.0f,
              "4:3 with the console's widescreen off");
        check(party::parse_settings("[display]\naspect = 4:3\n", s, e) && party::aspect_ratio(s, 2.0f) == 16.0f / 9.0f,
              "never narrower than the console's own");
        check(error_of("[display]\naspect = 5:1\n").find("from 4:3 to 4:1") != std::string::npos, "wider than 4:1 is refused");
        check(error_of("[display]\naspect = 1:1\n").find("from 4:3 to 4:1") != std::string::npos, "narrower than 4:3 is refused");
        check(error_of("[display]\naspect = wide\n").find("aspect is console, auto") != std::string::npos, "an aspect that isn't one");
        check(error_of("[display]\nhud = left\n").find("hud is edges, middle or stretched") != std::string::npos, "a HUD place that isn't one");
        check(d.frame_rate == party::FrameRate::original, "the game's own frame rate by default");
        check(party::parse_settings("[display]\nframe_rate = display\n", s, e) && s.frame_rate == party::FrameRate::display,
              "frame_rate display");
        check(error_of("[display]\nframe_rate = 5000\n").find("frame_rate is original, display, unlimited or a number") != std::string::npos,
              "a frame rate that isn't one");
        check(party::parse_settings("[display]\nframe_rate = 90\n", s, e) && s.frame_rate == party::FrameRate::custom && s.frame_rate_hz == 90 &&
                  party::settings_text(s).find("frame_rate = 90\n") != std::string::npos,
              "a number of pictures a second of the player's own");
        check(party::parse_settings("[display]\nframe_rate = 60\n", s, e) && s.frame_rate == party::FrameRate::original, "60 is the game's own");
        party::Settings kept = d;
        kept.gpu = "a card", kept.fullscreen = true, kept.menu_size = 150;
        party::apply_preset(kept, "desktop");
        check(kept.scale == 0 && kept.msaa == 4 && kept.aspect_auto && kept.frame_rate == party::FrameRate::display, "the desktop button");
        party::reset_picture(kept);
        check(kept.scale == d.scale && kept.msaa == d.msaa && !kept.aspect_auto && kept.frame_rate == d.frame_rate && kept.gpu == "a card" &&
                  kept.fullscreen && kept.menu_size == 150,
              "the picture back to its defaults, the window, card and menu size kept");
    }
    {
        // SMAA and FSR 1 (from Billy Hatcher's): off by default and in the original preset, the display told.
        party::Settings s;
        std::string e;
        check(!d.smaa && !d.fsr && d.sharpness == 80, "SMAA and FSR off by default, sharpness 80");
        check(party::parse_settings("[display]\nsmaa = true\nfsr = true\nsharpness = 0\n", s, e) && s.smaa && s.fsr && s.sharpness == 0,
              "SMAA, FSR and its sharpness");
        const auto pic = party::picture_of(s);
        check(pic.smaa && pic.fsr && pic.sharpness == 0.0f, "and the display is told");
        check(party::parse_settings("[display]\nsmaa = true\nfsr = true\npreset = original\n", s, e) && !s.smaa && !s.fsr &&
                  party::parse_settings("[display]\npreset = original\nsmaa = true\n", s, e) && s.smaa,
              "the original preset turns SMAA and FSR off; a key after it turns one on");
        check(error_of("[display]\nsmaa = on\n").find("smaa is true or false") != std::string::npos &&
                  error_of("[display]\nfsr = yes\n").find("fsr is true or false") != std::string::npos,
              "SMAA and FSR are switches");
        check(error_of("[display]\nsharpness = 101\n").find("from 0 to 100") != std::string::npos, "sharpness out of range");
    }
    {
        // The HUD moved in from the edges (Simpsons Road Rage's hud_placement): original by default, 0-25 percent.
        party::Settings s;
        std::string e;
        check(d.hud_placement == party::HudPlacement::original && d.hud_inset_x == 0 && d.hud_inset_y == 0, "the HUD where the game puts it by default");
        check(party::parse_settings("[display]\nhud_placement = custom\nhud_inset_x = 7\nhud_inset_y = 25\n", s, e) &&
                  s.hud_placement == party::HudPlacement::custom && s.hud_inset_x == 7 && s.hud_inset_y == 25,
              "hud_placement custom and its insets");
        check(error_of("[display]\nhud_placement = moved\n").find("hud_placement is original or custom") != std::string::npos,
              "a placement that isn't one");
        check(error_of("[display]\nhud_inset_x = 26\n").find("from 0 to 25") != std::string::npos &&
                  error_of("[display]\nhud_inset_y = -1\n").find("from 0 to 25") != std::string::npos,
              "insets past 25 percent, or negative, don't read");
    }
    check(error_of("[display]\nlook = vhs\n").find("look is plain or crt") != std::string::npos, "an unknown look");
    check(error_of("[display]\nscanlines = 101\n").find("from 0 to 100") != std::string::npos, "scanlines out of range");
    check(error_of("[console]\nlanguage = 0\n").find("language is 1 (English)") != std::string::npos, "a language not on the disc");
    {
        // The phone's own motor: off unless chosen, so in a file from before it too; the controllers' rumble isn't touched.
        party::Settings t;
        std::string e;
        check(!d.phone_rumble && party::parse_settings("[controls]\nrumble = true\n", t, e) && !t.phone_rumble && t.rumble,
              "the phone doesn't rumble by itself, nor with a file that doesn't name it");
        check(party::parse_settings("[controls]\nphone_rumble = true\n", t, e) && t.phone_rumble && t.rumble == d.rumble, "it does when chosen");
        party::reset_picture(t);
        check(t.phone_rumble, "and the picture's defaults leave that");
        check(error_of("[controls]\nphone_rumble = maybe\n").find("phone_rumble is true or false") != std::string::npos, "true or false only");
    }
    check(error_of("[controls]\nrumble = maybe\n").find("rumble is true or false") != std::string::npos, "a boolean that isn't");
    check(error_of("[controls]\nsecond_player = third controller\n").find("second_player is off") != std::string::npos, "a second player that isn't");
    {
        party::Settings t;
        std::string e;
        check(party::parse_settings("[controls]\nsecond_player = first controller\n", t, e) && t.second_player == 2 && d.second_player == 1,
              "a second player on the first controller; each controller its own remote by default");
    }
    check(error_of("scale = 2\n").rfind("line 1: 'scale' comes before any [section]", 0) == 0, "a setting outside a section");
    check(error_of("[audio]\n").rfind("line 1: there's no section [audio]", 0) == 0, "an unknown section");
    {
        // The data folder's file: written with the defaults, from v0.17.0's when that's there.
        std::filesystem::path dir = std::filesystem::temp_directory_path() / "wiiparty_settings_test";
        dir += "-" + std::to_string(std::random_device{}());  // this run's own: runs at once can't share it
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        {
            std::ofstream old(dir / "settings.ini");
            old << "[video]\nscale = 2\n[controls]\nhome = key:Escape\n";
        }
        const party::Settings s = party::load_settings(dir);
        check(s.scale == 2 && std::filesystem::exists(dir / "wiiparty.ini") && std::filesystem::exists(dir / "settings.ini.old") &&
                  !std::filesystem::exists(dir / "settings.ini"),
              "v0.17.0's settings.ini becomes wiiparty.ini");
        party::Settings changed = s;
        changed.look = qilin::host::Look::crt;
        check(party::save_settings(dir, changed) && party::load_settings(dir).look == qilin::host::Look::crt,
              "saving, then loading, keeps a change");
        {
            // Nothing changed: the file isn't written again. Edited meanwhile: the edit is kept beside it.
            const auto file = dir / "wiiparty.ini", aside = dir / "wiiparty.ini.edited";
            const auto long_ago = std::filesystem::last_write_time(file) - std::chrono::hours(24);
            std::filesystem::last_write_time(file, long_ago);
            const auto then = std::filesystem::last_write_time(file);
            check(party::save_settings(dir, changed) && std::filesystem::last_write_time(file) == then, "settings that didn't change aren't written again");
            {
                std::ofstream edit(file, std::ios::app | std::ios::binary);
                edit << "# my own line\n";
            }
            party::Settings next = changed;
            next.volume = 61;
            check(party::save_settings(dir, next) && std::filesystem::exists(aside), "an edit made while the game ran is kept as wiiparty.ini.edited");
            std::ifstream in(aside, std::ios::binary);
            const std::string kept((std::istreambuf_iterator<char>(in)), {});
            check(kept.find("# my own line") != std::string::npos && party::load_settings(dir).volume == 61, "with the edit in it, and the new settings in the file");
            in.close();
            std::filesystem::remove(aside);
            next.volume = 62;
            check(party::save_settings(dir, next) && !std::filesystem::exists(aside), "the game's own changes aren't taken for an edit");
        }
        {
            party::Settings s2 = party::default_settings();
            check(party::changed_settings(s2).empty(), "the defaults have nothing changed");
            s2.volume = 40, s2.sound_device = "Alex's headphones";
            const auto lines = party::changed_settings(s2);
            check(lines.size() == 2 && lines[0] == "controls.sound_device = (set)" && lines[1] == "controls.volume = 40",
                  "a report has the changed settings, and no device's own name");
        }
        std::filesystem::remove_all(dir);
    }
    {
        // A data folder named outside the system's code page, as a Japanese or
        // accented user name makes %LOCALAPPDATA%: the file is written and read there.
        std::filesystem::path dir = std::filesystem::temp_directory_path() / u8"wiiparty_settings_test_設定_Ærø";
        dir += "-" + std::to_string(std::random_device{}());  // this run's own: runs at once can't share it
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        party::Settings changed = party::load_settings(dir);
        check(changed.first_start && !party::load_settings(dir).first_start, "the first start is known, once");
        check(std::filesystem::exists(dir / "wiiparty.ini"), "the defaults are written in a Unicode-named folder");
        changed.look = qilin::host::Look::crt;
        check(party::save_settings(dir, changed) && party::load_settings(dir).look == qilin::host::Look::crt &&
                  !std::filesystem::exists(dir / "wiiparty.ini.tmp"),
              "saving, then loading, in a Unicode-named folder");
        {
            const auto old_temporary = dir / "wiiparty.ini.tmp";
            std::filesystem::create_directory(old_temporary);
            check(party::save_settings(dir, changed) && std::filesystem::is_directory(old_temporary),
                  "saving uses a fresh temporary without consuming an existing .tmp path");
            std::filesystem::remove(old_temporary);
        }
        {
            // wiiparty.ini held for a moment while it's replaced (a virus scanner or the search indexer reading
            // it, as they do a file just written; the C runtime's open doesn't share deletion, as theirs
            // don't): the save waits for it. (It failed at once.)
            auto held = std::make_unique<std::ifstream>(dir / "wiiparty.ini", std::ios::binary);
            check(held->is_open(), "wiiparty.ini is opened as a scanner would");
            std::thread release([&held] {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                held.reset();
            });
            party::Settings held_change = changed;
            held_change.volume = 37;
            const bool saved = party::save_settings(dir, held_change);
            release.join();
            check(saved && party::load_settings(dir).volume == 37 && !std::filesystem::exists(dir / "wiiparty.ini.tmp"),
                  "a save over wiiparty.ini held for a moment waits for it and is written");
        }
        std::filesystem::remove_all(dir);
    }
    check(error_of("[controls]\na = pad:A\na = pad:B\n").rfind("line 3: 'a' is set twice", 0) == 0, "a control set twice");
    check(error_of("[controls]\r\na = pad:A\r\n").empty(), "Windows line endings");
    {
        // A file saved as UTF-16 (Notepad's "Unicode", either byte order) or with CR-only line ends reads.
        const std::string plain = "[display]\r\nlook = crt\r\n[controls]\r\nvolume = 40\r\n";
        std::string le = "\xFF\xFE", be = "\xFE\xFF";
        for (char ch : plain) le += ch, le += '\0', be += '\0', be += ch;
        party::Settings u;
        std::string e;
        check(party::parse_settings(le, u, e) && u.look == qilin::host::Look::crt && u.volume == 40, "a UTF-16 (little-endian) settings file reads");
        u = party::Settings{};
        check(party::parse_settings(be, u, e) && u.look == qilin::host::Look::crt && u.volume == 40, "a UTF-16 (big-endian) settings file reads");
        u = party::Settings{};
        check(party::parse_settings("[display]\rlook = crt\r[controls]\rvolume = 40\r", u, e) && u.look == qilin::host::Look::crt && u.volume == 40,
              "a settings file with CR-only line ends reads");
        check(!error_of(le + "x").empty(),
              "a UTF-16 file cut in the middle of a character is refused, not read as something else");
    }

    check(error_of("[controls]\nsecond_player = second controller\ncontroller1 = same\ncontroller2 = same\n").find("same explicit controller") !=
              std::string::npos,
          "one device cannot be assigned to both players");
    check(error_of("[controls]\nsecond_player = off\ncontroller1 = same\ncontroller2 = same\n").empty() &&
              error_of("[controls]\nsecond_player = first controller\ncontroller1 = same\ncontroller2 = same\n").empty() &&
              !error_of("[controls]\nsecond_player = first controller\ncontroller2 = same\ncontroller4 = same\n").empty(),
          "a place the second-player mode doesn't play may name a used place's controller (the file isn't refused for it)");
    check(error_of("[controls]\nstick_threshold = 0\n").find("from 5 to 95") != std::string::npos, "stick threshold range");
    check(error_of("[controls]\nvolume = 101\n").find("from 0 to 100") != std::string::npos, "volume range");
    {
        party::Settings s;
        std::string e;
        check(d.sound_latency_ms == 40 && party::parse_settings("[controls]\nsound_latency = 12\n", s, e) && s.sound_latency_ms == 12,
              "sound latency: 40 ms by default (as before the setting), any from 10");
    }
    check(error_of("[controls]\nsound_latency = 9\n").find("from 10 to 200") != std::string::npos &&
              error_of("[controls]\nsound_latency = 201\n").find("from 10 to 200") != std::string::npos,
          "sound latency's range");
    check(error_of("[display]\nvsync = true\nVSYNC = false\n").find("set twice") != std::string::npos, "duplicate scalar settings rejected");
    {
        // Low latency (Billy Hatcher's): on by default, a switch, and the display is told.
        party::Settings s;
        std::string e;
        check(s.low_latency && party::parse_settings("[display]\nlow_latency = false\n", s, e) && !s.low_latency, "low latency: on by default, off when set");
        check(error_of("[display]\nlow_latency = 1\n").find("low_latency is true or false") != std::string::npos, "low latency is a switch");
        check(!party::picture_of(s).low_latency, "and the display is told");
    }
    {
        // The texture LOD bias (Billy Hatcher's): none by default, in quarters, read back as written.
        party::Settings s, back;
        std::string e;
        check(party::Settings{}.lod_bias == 0 && party::settings_text(party::Settings{}).find("\ntexture_lod_bias = 0\n") != std::string::npos,
              "no LOD bias by default");
        check(party::parse_settings("[display]\ntexture_lod_bias = -0.75\n", s, e) && s.lod_bias == -3 &&
                  party::parse_settings(party::settings_text(s), back, e) && back.lod_bias == -3 &&
                  party::settings_text(s).find("\ntexture_lod_bias = -0.75\n") != std::string::npos,
              "texture_lod_bias reads in quarters, and reads back as written");
        check(party::parse_settings("[display]\ntexture_lod_bias = 2\n", s, e) && s.lod_bias == 8, "a whole number of levels");
        for (const char* bad : {"0.3", "2.25", "-3", "x", "nan", ""})
            check(error_of(std::string("[display]\ntexture_lod_bias = ") + bad + "\n").find("in quarters") != std::string::npos,
                  "a LOD bias out of range or between quarters");
    }
    check(error_of("\xEF\xBB\xBF[display]\ninternal_scale = AUTO\n").empty(), "BOM and case-insensitive auto");
    {
        // A name with a # in it is a comment's start unless the value is in quotes; "" is a quote there.
        party::Settings s;
        std::string e;
        check(party::parse_settings("[display]\ngpu = Radeon (#2)\n", s, e) && s.gpu == "Radeon (", "a # outside quotes starts a comment");
        check(party::parse_settings("[display]\ngpu = \"Radeon (#2)\"   # the second one\nmonitor = \"  LG \"\"27\"\" #1 \"\n", s, e) &&
                  s.gpu == "Radeon (#2)" && s.monitor == "  LG \"27\" #1 ",
              "a quoted value keeps its #, its quotes and its outer spaces");
        check(error_of("[display]\ngpu = \"Radeon #2\n").rfind("line 2: a value that opens with a quote needs its closing quote", 0) == 0,
              "a quote left open");
        check(error_of("[display]\ngpu = \"Radeon\" 2\n").find("unexpected text after the closing quote") != std::string::npos,
              "text after a closing quote");
        // Names from drivers can hold a #, or end in a tab: quoted, so reading doesn't cut or trim them.
        party::Settings named = d, back;
        named.gpu = "AMD Radeon #2", named.monitor = "Dell\v", named.controller1 = "\tUSB pad\t", named.controller2 = "say \"pad\"";
        check(party::parse_settings(party::settings_text(named), back, e) && same(back, named),
              "names with a #, quotes or white space at their ends read back as written");
    }
    {
        // A mistake leaves nothing behind: the lines before and after it read, and it keeps its default.
        std::vector<std::string> errors;
        const party::Settings kept = party::parse_settings_keeping_going(
            "[display]\nlook = crt\nvsync = maybe\nanisotropy = 3\n[nonsense]\nvolume = 3\n[controls]\nvolume = 40\n"
            "a = key:Q, pad:Nope\none = key:W\nsecond_player = second controller\ncontroller1 = same\ncontroller2 = same\n", errors);
        check(kept.look == qilin::host::Look::crt && kept.vsync == d.vsync && kept.anisotropy == d.anisotropy && kept.volume == 40 &&
                  kept.controls[party::kCtlA].size() == d.controls[party::kCtlA].size() &&
                  kept.controls[party::kCtlOne].size() == 1 && kept.controls[party::kCtlOne][0].key == "W" &&
                  kept.controller1 == "same" && kept.controller2.empty(),
              "past its mistakes, every line that reads is kept; the others (and a whole unknown section) are the defaults");
        check(errors.size() == 5 && errors[0].rfind("line 3: vsync is true or false", 0) == 0, "and each mistake is told with its line: five of them");
        check(error_of("[console]\nlanguage = 9\n").rfind("line 2: language is 1 (English)", 0) == 0, "one sentence for one mistake");
    }
    {
        // The file with mistakes: the game starts, the file as it was is kept beside it, and a clean one written.
        std::filesystem::path dir = std::filesystem::temp_directory_path() / u8"wiiparty_settings_test_設定_bad";
        dir += "-" + std::to_string(std::random_device{}());  // this run's own: runs at once can't share it
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        const std::string broken = "[display]\nlook = crt\nvsync = maybe\n[controls]\nvolume = 40\nplus = key:F1\n";
        { std::ofstream(dir / "wiiparty.ini", std::ios::binary) << broken; }
        std::vector<std::string> problems;
        const party::Settings kept = party::load_settings(dir, &problems);
        check(kept.look == qilin::host::Look::crt && kept.vsync == d.vsync && kept.volume == 40 &&
                  kept.controls[party::kCtlPlus].size() == d.controls[party::kCtlPlus].size(),
              "a file with mistakes doesn't stop the start: its good lines are kept");
        check(!problems.empty() && problems[0].find("2 lines") != std::string::npos && problems[0].find("wiiparty.ini.bad") != std::string::npos,
              "and the problems are told: two of them");
        check(std::filesystem::exists(dir / "wiiparty.ini.bad") && [&] {
                  std::ifstream in(dir / "wiiparty.ini.bad", std::ios::binary);
                  return std::string(std::istreambuf_iterator<char>(in), {}) == broken;
              }(),
              "the file as it was is kept as wiiparty.ini.bad");
        std::string e;
        party::Settings reread;
        check([&] {
                  std::ifstream in(dir / "wiiparty.ini", std::ios::binary);
                  return party::parse_settings(std::string(std::istreambuf_iterator<char>(in), {}), reread, e) && same(reread, kept);
              }(),
              "and wiiparty.ini is written back clean");
        // A file the power cut left empty or full of zeros: the last good start's settings are back.
        for (const std::string& lost : {std::string{}, std::string(300, '\0')}) {
            check(same(party::load_settings(dir), kept) && std::filesystem::exists(dir / "wiiparty.ini.last"), "a good start keeps a copy of the settings");
            { std::ofstream(dir / "wiiparty.ini", std::ios::binary) << lost; }
            problems.clear();
            check(same(party::load_settings(dir, &problems), kept) && problems.size() == 1, "a damaged settings file: the last good one is back, and said");
            check(same(party::load_settings(dir), kept) && std::filesystem::exists(dir / "wiiparty.ini.damaged") == !lost.empty(),
                  "in the file too, the damaged one kept unless it was empty");
        }
        // Cut short in the middle of a line: the same, for the lines after it are gone.
        {
            std::ifstream in(dir / "wiiparty.ini", std::ios::binary);
            const std::string whole((std::istreambuf_iterator<char>(in)), {});
            in.close();
            { std::ofstream(dir / "wiiparty.ini", std::ios::binary | std::ios::trunc) << whole.substr(0, whole.size() / 2 - (whole[whole.size() / 2 - 1] == '\n')); }
            problems.clear();
            check(same(party::load_settings(dir, &problems), kept) && problems.size() == 1, "a settings file cut short: the last good one is back, and said");
        }
        // A folder nothing can be written in (here: "inside" a file): the defaults, and the game goes on.
        { std::ofstream(dir / "not-a-folder") << "x"; }
        problems.clear();
        const party::Settings unwritable = party::load_settings(dir / "not-a-folder", &problems);
        check(same(unwritable, d) && !problems.empty(), "a folder that can't be written: the defaults, without stopping, and said");
        check(!party::save_settings(dir / "not-a-folder", kept), "and saving there says it failed");
        // An earlier version's settings.ini that can't be read (here: a folder) doesn't stop every start.
        {
            const auto fresh = dir / "legacy";
            std::filesystem::create_directories(fresh / "settings.ini");
            problems.clear();
            const party::Settings legacy = party::load_settings(fresh, &problems);
            check(same(legacy, d) && !problems.empty() && std::filesystem::is_directory(fresh / "settings.ini") &&
                      std::filesystem::exists(party::settings_file(fresh)),
                  "an unreadable old settings.ini: the defaults, said, and the old one left alone");
        }
        std::filesystem::remove_all(dir);
    }
    std::printf("%s\n", g_failures ? "FAILED" : "all passed");
    return g_failures ? 1 : 0;
}

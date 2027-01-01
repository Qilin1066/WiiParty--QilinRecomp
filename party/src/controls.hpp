// The players' controls, turned each poll into what their Wii Remotes do
// (input.hpp, for wpad.cpp): which controller is whose, the bindings
// (settings.hpp), the pointer, the twist, the strokes, a motion controller's
// sensors, and the scripted input of runs without a player (PARTY_INPUT,
// PARTY_POINTER and the other players' PARTY_INPUT2..4, PARTY_POINTER2..4).
//
// Players: with second_player off, every controller and the keyboard and
// mouse play the first Wii Remote. Otherwise the keyboard and mouse are
// always player one's, and the controllers go to players by the order each
// first had a button pressed (second_player's "second controller": the
// first is player one's too; "first controller": it is player two's), up
// to four, or as the settings choose them (controller1-4).
//
// Runtime code: no std::format (macOS 10.15).
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "input.hpp"
#include "settings.hpp"

namespace qilin::host {
class Display;
}

namespace party {

class Controls {
public:
    // Reads PARTY_INPUT, PARTY_INPUT2..4, PARTY_POINTER, PARTY_POINTER2..4.
    Controls();
    // The bindings' keys looked up (again after the menu changes them).
    void look_up(const Settings& s, const qilin::host::Display* display);
    // After a poll: every remote's input from its player's controls. `seconds`: game time,
    // for the scripts.
    void update(const Settings& s, qilin::host::Display* display, double seconds);
    // Every control let go (the menu open, the app in the background); after it, nothing
    // counts until everything has been let go.
    void release_all(qilin::host::Display* display);
    // PARTY_STEP's input (main.cpp), from `seconds` of game time on: "A" (a fifth of a second), "A+1.5",
    // "swing_up+0.3" (a control by its settings name), "ptr x y" (the pointer, -1 to 1, y up); "2 " in
    // front for the second Wii Remote. False: not understood.
    bool add_step(std::string_view line, double seconds);

    struct Press {
        double at, length;
        uint32_t button;    // a pad button
        uint32_t controls;  // or a Wii Remote control (bit(Control))
    };

private:
    struct KeyInput {
        int key;
        uint32_t controls;
    };
    struct Point {
        double at;
        float x, y;
    };
    // One player's state between polls.
    struct Player {
        float point_x = 0, point_y = 0;
        motion::LightPair lights;     // the sensor bar's, as a real remote's camera last saw them
        float wheel_twist = 0;
        bool sideways = false;
        uint32_t controller_instance = 0;
        uint32_t held_before = 0;     // the controls held at the last update
        // Chords (chord_filter): the pad's buttons at the last update, the leading buttons that were
        // part of a chord since pressed, when each was pressed, and until when one let go is tapped.
        uint32_t pad_before = 0, lead_chorded = 0;
        std::array<double, 32> lead_since{}, tap_until{};
        uint32_t recentre_seq = 0;
        double shake_again = 0;       // a Shake held: the game time it shakes again
        motion::GestureCommand wind[2];
        uint32_t strike_seq[2] = {0, 0};
        motion::GestureCommand strike[2];
        uint32_t follow_seq[2] = {0, 0};
        uint32_t pointer_back = 0;    // g_pointer_back last seen
        motion::GestureCommand follow[2];
        // A motion controller: its readings turned to 200 a second, the pointer's turning, and
        // its tilt (from gravity) for the twist.
        uint32_t motion_instance = 0;
        uint64_t real_ns = 0;
        double real_due = 0;
        motion::Vec3 real_force{0, 0, 1}, real_rate;
        float real_roll = 0;
        bool real = false;
    };
    // Each physical pad or mouse bit can activate several logical controls.
    std::array<uint32_t, 32> pad_controls_{}, mouse_controls_{};
    std::array<uint32_t, kControlCount> analog_triggers_{};
    std::vector<KeyInput> key_controls_;
    struct Chord {
        uint32_t mask;      // pad buttons, all held
        uint32_t controls;  // bit(Control), or none (Back + Start: the menu's)
    };
    std::vector<Chord> chords_;
    std::array<std::vector<RealSample>, kRemotes> real_out_;
    std::vector<Press> presses_[kRemotes];
    std::vector<Point> points_[kRemotes];
    unsigned scripted_present_ = 0;  // remotes 2-4 a script names (PARTY_INPUT2..4): there from the start, a bit each
    bool wait_release_ = false;
    // Every button let go but a stick or trigger still off centre: since when (unset: not so). One that
    // rests there (drift, a trigger resting at mid-range) stops holding the gate after a moment.
    std::optional<std::chrono::steady_clock::time_point> waiting_since_;
    bool focused_ = true;  // the window had the input focus at the last update
    int scene_ = -1;       // the game's scene at the last update (logged as it changes)
    std::array<Player, 4> players_;

    uint32_t chord_filter(Player& pl, uint32_t pad, double seconds, uint32_t& chorded) const;
    uint32_t controls_held(uint32_t pad_buttons, const qilin::host::Display* display, bool keys) const;
};

}  // namespace party

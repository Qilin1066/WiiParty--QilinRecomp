// The player's pad, as the host layer reports it (display.hpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace qilin::host {

// The pad's buttons, by an Xbox pad's names (any SDL gamepad maps onto them; A, B,
// X and Y follow the printed letters on a Nintendo-style pad: face_buttons).
// The left stick counts as the D-pad past half way. The keyboard is read
// key by key (key_down), for the game's settings to bind.
enum PadButton : uint32_t {
    kPadUp = 1u << 0, kPadDown = 1u << 1, kPadLeft = 1u << 2, kPadRight = 1u << 3,
    kPadA = 1u << 4, kPadB = 1u << 5, kPadX = 1u << 6, kPadY = 1u << 7,
    kPadStart = 1u << 8, kPadBack = 1u << 9, kPadGuide = 1u << 10,
    kPadClick = 1u << 11,  // the mouse's left button
    kPadLB = 1u << 12, kPadRB = 1u << 13,  // the shoulder buttons
    kPadLT = 1u << 14, kPadRT = 1u << 15,  // the triggers, past half way
    kPadL3 = 1u << 16, kPadR3 = 1u << 17,  // the sticks, pressed in
    // What some controllers have besides: the extra button in the middle (an Xbox Series pad's Share,
    // a Switch controller's Capture, a PlayStation pad's microphone), the paddles at the back (an
    // Elite pad's, a DualSense Edge's, a Steam Deck's back buttons: P1 and P3 on the right, P2 and P4
    // on the left) and a PlayStation pad's touchpad, pressed.
    kPadMisc = 1u << 26, kPadP1 = 1u << 27, kPadP2 = 1u << 28, kPadP3 = 1u << 29, kPadP4 = 1u << 30, kPadTouchpad = 1u << 31,
    kPadMouseRight = 1u << 18, kPadMouseMiddle = 1u << 19,  // the mouse's other buttons
};

// The letter printed on a face button (SDL_GetGamepadButtonLabel, without SDL).
enum class FaceLabel : uint8_t { unknown, a, b, x, y, other };

// The PadButton bits of the four face buttons, in SDL's positional order
// (south, east, west, north). SDL's face buttons are positional, but kPadA..kPadY
// mean the buttons printed A, B, X and Y when all four carry those letters, once
// each: a Switch Pro Controller or Joy-Cons (B A Y X) or a GameCube-style pad
// (A X B Y) put A where the player sees it. Anything else (a PlayStation pad's
// symbols, unknown labels) keeps an Xbox pad's places: south A, east B, west X, north Y.
inline std::array<uint32_t, 4> face_buttons(const std::array<FaceLabel, 4>& labels) {
    constexpr std::array<uint32_t, 4> positional = {kPadA, kPadB, kPadX, kPadY};
    std::array<uint32_t, 4> out{};
    uint32_t seen = 0;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        uint32_t bit = 0;
        switch (labels[i]) {
        case FaceLabel::a: bit = kPadA; break;
        case FaceLabel::b: bit = kPadB; break;
        case FaceLabel::x: bit = kPadX; break;
        case FaceLabel::y: bit = kPadY; break;
        default: return positional;
        }
        if (seen & bit) return positional;
        seen |= bit;
        out[i] = bit;
    }
    return out;
}

// One controller's state as of the last poll (Display::pad_state).
struct PadState {
    uint32_t buttons = 0;        // PadButton bits, the left stick past its threshold counting as the D-pad
    uint32_t stick_buttons = 0;  // those of them the left stick alone presses (not the D-pad itself)
    float left_x = 0, left_y = 0, right_x = 0, right_y = 0;  // -1 to 1, y up, dead zone removed
    float left_trigger = 0, right_trigger = 0;               // 0 to 1
    bool motion = false;         // it has an accelerometer and a gyroscope, both on
    int battery = -1;            // percent while it runs on its battery (SDL's reading); -1: wired, charging, or not told
};
// A motion-sensing controller's reading (SDL's axes for a pad held in front of
// you: x right, y out of its face, z towards the player): acceleration in
// m/s^2 (gravity's included, away from the earth), turning in rad/s.
struct MotionReading {
    uint64_t ns = 0;  // when, by SDL's sensor clock
    float accel[3] = {0, 0, 0}, gyro[3] = {0, 0, 0};
};

// A physical Wii Remote, including the camera data that ordinary gamepad axes cannot carry.
struct WiiRemoteState {
    bool present = false, nunchuk = false, motion_plus = false;
    uint16_t buttons = 0;  // WPAD core button bits, plus C and Z
    float stick_x = 0, stick_y = 0;
    struct Dot { uint16_t x = 0, y = 0, size = 0; };
    std::array<Dot, 4> dots{};
    float nunchuk_accel[3] = {0, 9.80665f, 0};  // SDL's axes, m/s^2
    int battery = -1;  // percent, as SDL's Wii driver reads it from the remote's status; -1: not told
};

}  // namespace qilin::host

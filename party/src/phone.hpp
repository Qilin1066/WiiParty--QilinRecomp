// What a phone or tablet says of itself, its heat and its battery mode, and its own motor (Android; the heat on an
// iPad too). Elsewhere nothing. After Mario Kart: Double Dash!!'s.
#pragma once

namespace party::phone {

// Android's thermal status, 0 none to 6 shutdown (0 where there is none to ask); an iPad's in the same scale.
int thermal_status();
// Hot from "severe" on (the clocks are being taken down), until it is "light" again: not to and fro at the edge.
constexpr bool hot_after(bool hot, int status) { return hot ? status >= 2 : status >= 3; }
// Pictures between the game's frames are left out: none of a hot phone's work that isn't the game's,
// unless they are few (at most 30 a second more than its frames), and none in a battery mode.
constexpr bool fewer_pictures(bool hot, bool saving, double present_hz, double field_hz) {
    return saving || (hot && (present_hz <= 0 || present_hz > field_hz + 32));
}

#if defined(QILIN_ANDROID) || defined(QILIN_IOS)
// Main thread, once a second: looks at the heat. True when it became hot or cool again.
bool look();
bool hot();
bool saving();
void set_saving(bool on);  // the phone's battery mode (any thread)
#else
inline bool look() { return false; }
inline bool hot() { return false; }
inline bool saving() { return false; }
#endif

#if defined(QILIN_ANDROID)
// The phone's own motor, for touch play without a controller (main thread, each pass; `strength` 0-100).
void rumble(bool on, unsigned strength);
bool has_motor();  // (a tablet or a television may have none; the same thread)
#else
inline void rumble(bool, unsigned) {}
#endif

}  // namespace party::phone

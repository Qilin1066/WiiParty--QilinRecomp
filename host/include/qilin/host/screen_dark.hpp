// Whether the screens went dark (the lid closed, the power button, a time-out): a laptop with "modern
// standby" may stay half awake with its lid closed, and the two clocks of sleep_watch.hpp then see no sleep.
#pragma once

namespace qilin::host {

// From now on, take_screen_dark() is told of the screens (Windows; nothing elsewhere).
void watch_screen_dark();
// True once after the screens went dark.
bool take_screen_dark();

}  // namespace qilin::host

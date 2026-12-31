#include "android_touch.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#if defined(QILIN_ANDROID)
#include <jni.h>

#include "qilin/host/display.hpp"
#include "phone.hpp"
#endif

namespace party::android_touch {
namespace {
// The overlay's buttons, and its stick packed as two signed bytes (x, then y above it).
std::atomic<uint32_t> g_buttons{0}, g_stick{0};
std::atomic<bool> g_enabled{false}, g_tap_a{true}, g_resumed{false}, g_blocked{true}, g_settings{false}, g_request{false},
    g_nunchuk{false};

void release() {
    g_buttons.store(0, std::memory_order_release);
    g_stick.store(0, std::memory_order_release);
}
}  // namespace

TouchHeld held(bool nunchuk) {
    g_nunchuk.store(nunchuk, std::memory_order_relaxed);
    if (!g_enabled.load(std::memory_order_acquire) || !g_resumed.load() || g_blocked.load()) return {};
    const uint32_t stick = g_stick.load(std::memory_order_acquire);
    const TouchState state{g_buttons.load(std::memory_order_acquire), int(int8_t(stick & 0xff)), int(int8_t(stick >> 8))};
    return touch_held(state, nunchuk);
}
bool tap_clicks() { return !g_enabled.load() || g_tap_a.load(); }
void update_ui(bool settings, bool blocked) {
    g_settings.store(settings);
    g_blocked.store(blocked || g_request.load());
    if (settings) release();
}
bool take_menu_request() { return g_request.exchange(false); }
void set_input(int buttons, int x, int y) {
    g_buttons.store(uint32_t(buttons), std::memory_order_release);
    g_stick.store(uint32_t(uint8_t(int8_t(std::clamp(x, -100, 100)))) | uint32_t(uint8_t(int8_t(std::clamp(y, -100, 100)))) << 8,
                  std::memory_order_release);
}
void configure(bool touch, bool tap_a) {
    release();
    g_tap_a.store(tap_a);
    g_enabled.store(touch, std::memory_order_release);
}
void set_resumed(bool resumed) {
    release();
    g_resumed.store(resumed);
}
void request_menu() {
    release();
    g_blocked.store(true);
    g_request.store(true);
}
int ui_state() { return (g_settings.load() ? 1 : 0) | (g_nunchuk.load(std::memory_order_relaxed) ? 2 : 0); }

}  // namespace party::android_touch

#if defined(QILIN_ANDROID)
// GameActivity's natives (tools/player-kit/android, io.github.qilin1066.wiiparty).
extern "C" {
JNIEXPORT void JNICALL Java_io_github_qilin1066_wiiparty_GameActivity_nativeTouch(JNIEnv*, jclass, jint buttons, jint x, jint y) {
    party::android_touch::set_input(buttons, x, y);
}
JNIEXPORT void JNICALL Java_io_github_qilin1066_wiiparty_GameActivity_nativeConfigure(JNIEnv*, jclass, jboolean touch, jboolean tap_a) {
    party::android_touch::configure(touch, tap_a);
}
JNIEXPORT void JNICALL Java_io_github_qilin1066_wiiparty_GameActivity_nativeResumed(JNIEnv*, jclass, jboolean resumed) {
    party::android_touch::set_resumed(resumed);
}
JNIEXPORT jint JNICALL Java_io_github_qilin1066_wiiparty_GameActivity_nativeUiState(JNIEnv*, jclass) {
    return party::android_touch::ui_state();
}
JNIEXPORT void JNICALL Java_io_github_qilin1066_wiiparty_GameActivity_nativeSurface(JNIEnv*, jclass) {
    qilin::host::Display::surface_replaced();
}
JNIEXPORT void JNICALL Java_io_github_qilin1066_wiiparty_GameActivity_nativeSettings(JNIEnv*, jclass) {
    party::android_touch::request_menu();
}
JNIEXPORT void JNICALL Java_io_github_qilin1066_wiiparty_GameActivity_nativeSaving(JNIEnv*, jclass, jboolean saving) {
    party::phone::set_saving(saving);
}
}
#endif

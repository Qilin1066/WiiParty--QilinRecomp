// pad.hpp's face_buttons: which PadButton each face button is, by the letters
// SDL says are printed on it (south, east, west, north). No SDL needed.
#include "qilin/host/pad.hpp"

#include <array>
#include <cstdint>
#include <cstdio>

int main() {
    using namespace qilin::host;
    using L = FaceLabel;
    int failures = 0;
    const auto check = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) ++failures;
    };
    using Bits = std::array<uint32_t, 4>;
    const Bits positional = {kPadA, kPadB, kPadX, kPadY};
    check(face_buttons({L::a, L::b, L::x, L::y}) == positional, "an Xbox pad (A B X Y) is unchanged");
    check(face_buttons({L::b, L::a, L::y, L::x}) == Bits{kPadB, kPadA, kPadY, kPadX},
          "a Switch Pro Controller or Joy-Cons (B A Y X): A is east, B south, X north, Y west");
    check(face_buttons({L::a, L::x, L::b, L::y}) == Bits{kPadA, kPadX, kPadB, kPadY},
          "a GameCube-style pad (A X B Y) follows its letters");
    check(face_buttons({L::other, L::other, L::other, L::other}) == positional,
          "a PlayStation pad (cross circle square triangle) goes by place");
    check(face_buttons({L::unknown, L::unknown, L::unknown, L::unknown}) == positional, "unknown labels go by place");
    check(face_buttons({L::b, L::a, L::y, L::unknown}) == positional, "one unknown label: by place");
    check(face_buttons({L::a, L::a, L::x, L::y}) == positional, "a letter twice: by place");
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}

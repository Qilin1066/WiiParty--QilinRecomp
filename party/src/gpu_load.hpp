// Pictures between the game's frames (interp.hpp) that the graphics card can't keep up with, given up a step
// at a time and taken back when there is room (with a window; PARTY_GPU_LOAD=0: never, 1: always). After Mario
// Kart: Double Dash!!'s.
//
// Once a second report_timing (main.cpp) says how many of the game's frames were drawn and how long the card
// took for each. A card at work nearly all the time while the game shows fewer frames than it should, for ten
// seconds in all, loses pictures between them (they are extra work and nothing of the game's): one at every
// second refresh, every third or so, by what they cost, or none; the same after four seconds in which the game
// is on time and they aren't (not with the rate unlimited, where the card is always at work). Taken back after thirty seconds in which the card, by its times now, would do the
// fuller picture with a quarter to spare, once each: a scene at the edge mustn't switch to and fro. The
// player's settings aren't touched, and choosing one starts afresh (reset).
#pragma once

#include <algorithm>

namespace party {

class GpuLoad {
public:
    struct Second {
        unsigned frames = 0;     // the game's frames drawn in it
        double gpu_ms = 0;       // the card's time for one, with the pictures after it (0: not timed)
        double field_hz = 60;    // the game's own rate
        double picture_hz = 60;  // pictures shown a second with those between frames
        bool between = false;    // pictures between frames are asked for (and not already given up)
        unsigned pictures = 0;   // pictures shown in it, those between frames too (0: not known)
        double picture_ms = 0;   // the card's time for one picture between (0: not known: all of them go at once)
        bool unlimited = false;  // as many pictures as the card can draw: it is always at work, and none are missing
    };
    enum class Change { none, fewer, more, drop, restore };

    Change second(const Second& s) {
        const double period = 1000.0 / (s.field_hz > 0 ? s.field_hz : 60.0);
        const bool timed = s.gpu_ms > 0 && s.frames > 0;
        const bool late = double(s.frames) < 0.95 * s.field_hz;
        // (By how busy it is, not by one frame's time: a scene may run at half the rate.)
        const double busy = s.gpu_ms * s.frames;
        // The frame itself, less the pictures drawn beside it.
        const double drawn = s.frames ? std::max(0.0, double(s.pictures) / double(s.frames) - 1) : 0.0, own = std::max(0.0, s.gpu_ms - drawn * s.picture_ms);
        // (Unlimited, busy says nothing: a scene at 30 is late by the card only if a frame and a picture don't fit its time.)
        const bool room = s.unlimited && s.picture_ms > 0 && s.pictures > 0 && own + s.picture_ms < period;
        // (A second or two of loading in between only takes a little off the count.)
        slow_ = timed && late && !room && busy > kBusyMs ? slow_ + 1 : slow_ > 2 ? slow_ - 2 : 0;
        // The game on time, the card always at work, and still a tenth of the pictures between missing: they come
        // when they are done, not when they are due. Fewer, each at its refresh, move more evenly.
        const bool ragged = s.between && !s.unlimited && timed && !late && s.picture_ms > 0 && s.pictures > 0 && busy > kBusyMs &&
                            s.pictures < 0.9 * s.picture_hz / share_;
        ragged_ = ragged ? ragged_ + 1 : 0;
        if (s.between && !off_ && (slow_ >= kSlowSeconds || ragged_ >= kRaggedSeconds)) {
            slow_ = roomy_ = ragged_ = 0;
            if (s.unlimited) return off_ = true, Change::drop;  // (no number to take a share of)
            const auto rate = [&s](unsigned n) { return s.picture_hz / double(n); };
            unsigned share = share_ + 1;
            while (share < 16 && rate(share) > 1.2 * s.field_hz && own + (rate(share) / s.field_hz - 1) * s.picture_ms > 0.8 * period) ++share;
            if (share_ == raised_share_) kept_share_ = true;  // (tried again and too much again)
            if (s.picture_ms > 0 && rate(share) > 1.2 * s.field_hz) return share_ = share, Change::fewer;
            return off_ = true, Change::drop;
        }
        // The fuller picture's time: a picture between frames is at most another frame.
        const bool restore_next = off_ && !back_, share_next = !off_ && s.between && share_ > 1 && !kept_share_ && s.picture_ms > 0;
        const double times = restore_next ? (s.picture_hz > s.field_hz ? s.picture_hz / share_ / s.field_hz : 1.0)
                             : share_next && s.gpu_ms > 0
                                 ? 1.0 + (s.picture_hz / double(share_ - 1) - s.picture_hz / share_) / s.field_hz * s.picture_ms / s.gpu_ms
                                 : 0.0;
        roomy_ = times > 0 && timed && !late && s.gpu_ms * times < 0.75 * period ? roomy_ + 1 : 0;
        if (roomy_ < kRoomySeconds) return Change::none;
        roomy_ = slow_ = 0;
        if (share_next) return raised_share_ = --share_, Change::more;
        return off_ = false, back_ = true, Change::restore;
    }
    void reset() { *this = GpuLoad{}; }
    bool off() const { return off_; }
    // Pictures between frames come at every so many-th of the refreshes (or of the player's own number).
    unsigned share() const { return share_; }

    static constexpr unsigned kSlowSeconds = 10, kRoomySeconds = 30, kRaggedSeconds = 4;
    static constexpr double kBusyMs = 850;  // of a second (the rest: waits for the processor's side between frames)

private:
    unsigned slow_ = 0, roomy_ = 0, ragged_ = 0;
    unsigned share_ = 1, raised_share_ = 0;  // the pictures between: one in so many, and that last tried again
    bool kept_share_ = false;                // it was too much again: not tried any more
    bool off_ = false, back_ = false;        // none are drawn; taken back once already: not again
};

}  // namespace party

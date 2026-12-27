// The 2 ms bridge at the edges of a gap in the sound (audio.hpp's AudioTransitions): a start, a
// trim of the queue, running dry and starting again, continuous sound left bit for bit, ramps
// across short callbacks; the sound's own last 2 ms faded out where the queue runs dry, a start faded
// in, a drop of queued sound crossfaded (AudioQueue) rather than jumped; the queue and the ramp across
// a change of rate; and the sound held ahead while the queue keeps running dry (AudioCushion). No device.
// (From Mario Kart: Double Dash!! QilinRecomp.)
#include "qilin/host/audio.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL: %s\n", what); ++failures; }
}
}
int main() {
    using namespace qilin::host;
    for (unsigned rate : {32000u, 48000u}) {
        AudioTransitions t;
        t.set_rate(rate);
        const size_t ramp = rate / 500;
        std::vector<int16_t> data(2 * (ramp + 1), 12000);
        t.process(data.data(), ramp + 1, ramp + 1);
        check(data[0] == 0 && data[2 * ramp] == 12000, "playback starts with a bounded fade from silence");
        std::fill(data.begin(), data.end(), int16_t(-12000));
        t.process(data.data(), ramp + 1, ramp + 1, true);
        check(data[0] == 12000 && data[2 * ramp] == -12000, "a queue trim bridges the old and new samples");
        bool smooth = true;
        for (size_t i = 1; i <= ramp; ++i) smooth &= std::abs(int(data[2 * i]) - data[2 * (i - 1)]) <= 24000 / int(ramp) + 1;
        check(smooth, "the trim does not create a full-amplitude sample jump");
        t.process(data.data(), 0, ramp + 1);
        check(data[0] == -12000 && data[2 * ramp] == 0, "running dry fades the last sample to actual silence");
        std::fill(data.begin(), data.end(), int16_t(8000));
        t.process(data.data(), ramp + 1, ramp + 1);
        check(data[0] == 0 && data[2 * ramp] == 8000, "fresh sound resumes from silence without a click");
        for (size_t i = 0; i <= ramp; ++i) data[2 * i] = int16_t(i * 5), data[2 * i + 1] = int16_t(-int(i) * 7);
        const auto expected = data;
        t.process(data.data(), ramp + 1, ramp + 1);
        check(data == expected, "continuous stereo samples pass through bit for bit");
        // Boundaries and ramps can span callbacks shorter than the ramp.
        t.set_rate(rate);
        int16_t pair[2] = {10000, -10000};
        for (size_t i = 0; i <= ramp; ++i) {
            pair[0] = 10000; pair[1] = -10000;
            t.process(pair, 1, 1);
            check(pair[0] >= 0 && pair[1] == -pair[0], "a split ramp preserves stereo polarity");
        }
        check(pair[0] == 10000 && pair[1] == -10000, "a ramp finishes across short callbacks");

        // A short refill interrupted by another gap can cross two transitions
        // within one callback, or in two: no jump either way, and the ramp nearly down at the end
        // (it is as long as the callback, and starts after the refill's three frames).
        AudioTransitions split = t;
        std::fill(data.begin(), data.end(), int16_t(-15000));
        auto separate = data;
        t.process(data.data(), 3, ramp + 1, true);
        split.process(separate.data(), 3, 3, true);
        split.process(separate.data() + 6, 0, ramp - 2);
        bool both = true;
        for (const auto* sound : {&data, &separate}) {
            both &= std::abs(int((*sound)[2 * ramp])) <= 4 * 25000 / int(ramp);
            for (size_t i = 1; i <= ramp; ++i) both &= std::abs(int((*sound)[2 * i]) - (*sound)[2 * (i - 1)]) <= 25000 / 3 + 1;
        }
        check(both, "a short refill between two gaps comes and goes without a full-amplitude jump");
    }
    // Where the queue runs dry in the middle of a callback, the sound it still had fades out over its
    // last 2 ms (it stopped where it was and its last value was held down to nothing: a tick); a
    // start after silence fades in (a square wave started at full swing under a falling offset).
    for (unsigned rate : {32000u, 48000u}) {
        AudioTransitions t;
        t.set_rate(rate);
        const size_t ramp = rate / 500, n = 4 * ramp;
        std::vector<int16_t> data(2 * n);
        const auto square = [&] { for (size_t i = 0; i < n; ++i) data[2 * i] = int16_t(i % 2 ? 12000 : -12000), data[2 * i + 1] = int16_t(-data[2 * i]); };
        square();
        t.process(data.data(), n, n);
        bool rising = true;
        for (size_t i = 0; i <= ramp; ++i) rising &= std::abs(int(data[2 * i])) <= int(12000 * i / ramp) + 1 && data[2 * i + 1] == -data[2 * i];
        check(rising && std::abs(int(data[2 * (ramp + 1)])) == 12000, "a start after silence fades in: no full swing in its first 2 ms");
        square();
        const size_t valid = 2 * ramp;
        t.process(data.data(), valid, n);
        bool falling = std::abs(int(data[2 * (valid - ramp - 1)])) == 12000;
        for (size_t i = valid - ramp; i < valid; ++i)
            falling &= std::abs(int(data[2 * i])) < std::abs(int(data[2 * (i - 1)])) && data[2 * i + 1] == -data[2 * i];
        check(falling && std::abs(int(data[2 * (valid - 1)])) <= 12000 / int(ramp) + 1, "running dry fades the sound's own last 2 ms out");
        bool quiet = true;
        for (size_t i = valid; i < n; ++i) quiet &= std::abs(int(data[2 * i])) <= 12000 / int(ramp) + 1;
        check(quiet && data[2 * (n - 1)] == 0, "and what follows is silence, with no step into it");
    }
    // A drop of queued sound (over the cap) goes from what would have played next into what plays
    // over the crossfade; without one, the jump is left (for AudioTransitions' bridge). (The last
    // callback asked for 10 frames, so the 100 of the target are kept.)
    for (const size_t fade : {size_t{20}, size_t{0}}) {
        AudioQueue q(100, 200);
        q.set_crossfade(fade);
        std::vector<int16_t> ramp_in(2 * 200), more(2 * 50), out(2 * 100);
        for (size_t i = 0; i < 200; ++i) ramp_in[2 * i] = int16_t(i * 10), ramp_in[2 * i + 1] = int16_t(-int(i) * 10);
        for (size_t i = 0; i < 50; ++i) more[2 * i] = int16_t(2000 + i * 10), more[2 * i + 1] = int16_t(-2000 - int(i) * 10);
        bool dry = false;
        q.push(ramp_in.data(), 200);
        q.pull(out.data(), 10, dry);  // (playing; frame 10 is next)
        const size_t dropped = q.push(more.data(), 50);
        q.pull(out.data(), 100, dry);
        if (fade) {
            bool smooth = true;
            for (size_t j = 1; j < fade; ++j) smooth &= std::abs(int(out[2 * j]) - out[2 * (j - 1)]) < 200 && out[2 * j + 1] == -out[2 * j];
            check(dropped == 140 && q.crossfaded() && std::abs(int(out[0]) - 100) < 100 && smooth && std::abs(int(out[2 * (fade - 1)]) - 1690) < 40 &&
                      out[2 * fade] == 1700,
                  "a drop over the cap crossfades from the next frame into the kept sound, then leaves it as it is");
        } else {
            check(dropped == 140 && !q.crossfaded() && out[0] == 1500, "with no crossfade the drop is a plain jump");
        }
        AudioQueue trim(100, 200);
        trim.set_crossfade(fade);
        trim.push(ramp_in.data(), 200);
        trim.pull(out.data(), 10, dry);
        trim.set_limits(50, 60);
        trim.pull(out.data(), 50, dry);
        check(trim.size() == 0 && trim.crossfaded() == (fade != 0) && (fade ? std::abs(int(out[0]) - 100) < 100 : out[0] == 1500),
              "a trim to a shorter cap crossfades as well");
    }
    // A change of the game's rate: the queued sound is made again at the new rate, the same time's
    // worth at the same pitch (it was dropped), playing as it was, also where it lies round the ring's end.
    {
        constexpr double pi = 3.14159265358979323846;
        for (const auto& [from, to] : {std::pair{32000u, 48000u}, std::pair{48000u, 32000u}}) {
            const size_t n = from / 25;  // 40 ms
            std::vector<int16_t> tone(2 * n);
            for (size_t i = 0; i < n; ++i)
                tone[2 * i] = int16_t(std::lround(12000.0 * std::sin(2 * pi * 1000.0 * double(i) / from))), tone[2 * i + 1] = int16_t(-tone[2 * i]);
            AudioQueue q(n / 2, n);
            std::vector<int16_t> first(2 * n);
            bool dry = false;
            q.push(tone.data(), n);
            q.pull(first.data(), n - 1, dry);  // (playing: the target's worth was there)
            q.push(tone.data(), n - 1);        // (round the ring's end)
            q.pull(first.data(), 1, dry);
            q.resample(from, to);
            const size_t m = q.size(), expected = size_t((uint64_t(n - 1) * to + from / 2) / from);
            check(m == expected, "a rate change keeps the queue's length in time");
            check(q.playing(), "and keeps it playing");
            std::vector<int16_t> out(2 * m);
            q.pull(out.data(), m, dry);
            double worst = 0;
            for (size_t j = 2; j + 2 < m; ++j) {
                const double want = 12000.0 * std::sin(2 * pi * 1000.0 * double(j) / to);
                worst = std::max({worst, std::fabs(out[2 * j] - want), std::fabs(out[2 * j + 1] + want)});
            }
            check(worst < 120.0, "the resampled tone keeps its pitch and its shape (within 1%)");
        }
        AudioQueue empty(10, 20);
        empty.resample(32000, 48000);
        check(empty.size() == 0 && !empty.playing(), "an empty queue stays empty across a rate change");
        AudioTransitions t;
        t.set_rate(32000);
        std::vector<int16_t> data(2 * 200, 9000);
        t.process(data.data(), 200, 200);  // (the fade in from silence, then steady)
        t.retime(48000);
        std::fill(data.begin(), data.end(), int16_t(9000));
        const auto expected = data;
        t.process(data.data(), 200, 200);
        check(data == expected, "a rate change leaves sound that goes on as it is");
    }
    // More sound held ahead while the queue keeps running dry, and less again once it is calm.
    // (Rhythm Heaven Fever's test.)
    {
        AudioCushion cushion;
        check(cushion.ms(0) == 0 && !cushion.dry(1'000, 60) && !cushion.dry(5'000, 60) && cushion.ms(5'000) == 0, "two dry moments change nothing");
        check(cushion.dry(9'000, 60) && cushion.ms(9'000) == 10, "three within ten seconds hold 10 ms more");
        check(!cushion.dry(9'100, 60) && !cushion.dry(9'200, 60) && cushion.dry(9'300, 60), "counted afresh after each");
        for (int i = 0; i < 20; ++i) cushion.dry(9'400 + unsigned(i), 60);
        check(cushion.ms(9'500) == AudioCushion::kMostMs, "at most 40 ms");
        check(cushion.ms(69'000) == 40 && cushion.ms(69'500) == 30 && cushion.ms(100'000) == 30, "a calm minute takes 10 ms off");
        cushion.dry(100'000, 60), cushion.dry(100'100, 60);
        check(cushion.dry(100'200, 60) && cushion.ms(100'200) == 40, "and gives them back where that was too soon");
        AudioCushion stalls;
        for (int i = 0; i < 9; ++i) stalls.dry(1'000 + 100 * unsigned(i), 400);
        check(stalls.ms(2'000) == 0, "a stall of the game (a load) isn't crackling");
    }
    check(numbered_name("Headset", 1) == "Headset" && numbered_name("Headset", 2) == "Headset (2)", "a second device of one name is listed apart");
    // Mono, balance and night mode.
    {
        AudioShaper s;
        s.set_rate(48000);
        std::vector<int16_t> data(2 * 4800);
        for (size_t i = 0; i < data.size() / 2; ++i) data[2 * i] = 20000, data[2 * i + 1] = -4000;
        auto copy = data;
        s.process(copy.data(), 4800);
        check(copy == data && s.idle(), "without a shape the samples pass as they are");
        s.set({.mono = true});
        s.process(copy.data(), 4800);
        bool smooth = true;
        for (size_t i = 1; i < 4800; ++i) smooth &= std::abs(copy[2 * i] - copy[2 * (i - 1)]) <= 20000 / 480 * 32;
        check(smooth && copy[2 * 4799] == 8000 && copy[2 * 4799 + 1] == 8000, "mono: both sides reach their middle in small steps");
        s.jump({.balance = 50});
        copy = data;
        s.process(copy.data(), 4800);
        check(copy[0] == 10000 && copy[1] == -4000, "balance to the right takes from the left only");
        s.jump({.balance = -100});
        copy = data;
        s.process(copy.data(), 4800);
        check(copy[0] == 20000 && copy[1] == 0, "all the way left: the right is silent");
        s.jump({.night = true});
        std::vector<int16_t> loud(2 * 48000), quiet(2 * 48000);
        for (size_t i = 0; i < 48000; ++i) {
            loud[2 * i] = loud[2 * i + 1] = i % 100 < 50 ? 32767 : -32768;
            quiet[2 * i] = quiet[2 * i + 1] = i % 100 < 50 ? 1000 : -1000;
        }
        s.process(loud.data(), 48000);
        check(std::abs(loud[2 * 47000]) > 10000 && std::abs(loud[2 * 47000]) < 16000, "night mode brings loud sound down");
        s.jump({.night = true});
        s.process(quiet.data(), 48000);
        check(std::abs(quiet[2 * 47000]) == 2000, "and quiet sound up");
        // A loud sound after a quiet moment: raised with it, it went past full scale for the first milliseconds.
        for (const size_t callback : {size_t(4800), size_t(480), size_t(441)}) {
            s.jump({.night = true});
            std::vector<float> onset(2 * 9600);
            for (size_t i = 0; i < 9600; ++i)
                onset[2 * i] = onset[2 * i + 1] = (i < 4810 ? 300.0f : 30000.0f) * std::sin(float(i) * 0.05f);
            const auto game = onset;
            for (size_t at = 0; at < 9600; at += callback) s.process(onset.data() + 2 * at, std::min(callback, 9600 - at));
            size_t flat = 0;
            for (size_t i = 0; i < onset.size(); ++i) flat += std::fabs(onset[i]) >= 32767.0f;
            check(flat == 0, "night mode doesn't cut a sudden loud sound off");
            check(onset[2 * 4700] == game[2 * 4700] * 2, "the quiet before it is raised");
        }
        std::vector<int16_t> six = {100, 200, 300, 400, 500, 700};
        s.jump({.mono = true});
        s.process(six.data(), 1, 6);
        check(six == std::vector<int16_t>({150, 150, 300, 400, 600, 600}), "5.1: the front and rear pairs, the centre left alone");
        s.jump({.mono = true});
        s.process(six.data(), 6, 1);
        check(six[0] == 150, "one channel has no sides");
    }
    {
        // A steady sound while the balance, mono and night mode are moved about: no step to be heard in it.
        AudioShaper shaper;
        std::vector<float> part;
        unsigned seed = 7;
        const auto next = [&](unsigned n) { return (seed = seed * 1103515245u + 12345u) / 65536u % n; };
        float last[2] = {8000, -2000}, step = 0;
        for (int k = 0; k < 4000; ++k) {
            if (next(6) == 0) shaper.set({next(2) != 0, next(2) != 0, int(next(201)) - 100});
            const size_t frames = 1 + next(700);
            part.resize(frames * 2);
            for (size_t i = 0; i < frames; ++i) part[i * 2] = 8000, part[i * 2 + 1] = -2000;
            shaper.process(part.data(), frames);
            for (size_t i = 0; i < part.size(); ++i) step = std::max(step, std::fabs(part[i] - std::exchange(last[i & 1], part[i])));
        }
        std::printf("the largest step while the sound's settings change: %.1f of 8000\n", double(step));
        check(step < 120, "changing the balance, mono and night mode makes no steps");
    }
    // The volume: a change (the mute when another window takes the focus) reaches the samples over
    // 10 ms, not in one step; full volume leaves them bit for bit.
    for (unsigned rate : {32000u, 48000u}) {
        AudioGain g;
        g.set_rate(rate);
        const size_t ramp = rate / 100;
        std::vector<int16_t> data(2 * (ramp + 8), 20000);
        for (size_t i = 0; i < ramp + 8; ++i) data[2 * i + 1] = -20000;
        auto copy = data;
        g.process(copy.data(), ramp + 8);
        check(copy == data, "full volume passes the samples as they are");
        g.set(0.0f);
        copy = data;
        for (size_t at = 0; at < ramp + 8; at += 7) g.process(copy.data() + 2 * at, std::min<size_t>(7, ramp + 8 - at));  // short callbacks
        bool smooth = copy[0] > 19000;
        for (size_t i = 1; i < ramp + 8; ++i)
            smooth &= copy[2 * i] <= copy[2 * (i - 1)] && copy[2 * (i - 1)] - copy[2 * i] <= 20000 / int(ramp) + 2 && copy[2 * i + 1] == -copy[2 * i];
        check(smooth, "muting fades over 10 ms, both channels alike, no step");
        check(copy[2 * ramp] == 0 && copy[2 * (ramp + 7)] == 0 && g.now() == 0.0f, "and is silent after it");
        g.set(0.5f);
        copy = data;
        g.process(copy.data(), ramp + 8);
        check(copy[0] > 0 && copy[0] < 200 && copy[2 * (ramp + 7)] == 10000, "unmuting rises to the volume over 5 ms (half way)");
        g.jump(0.25f);
        copy = data;
        g.process(copy.data(), 1);
        check(copy[0] == 5000 && copy[1] == -5000, "a device opened takes the volume at once");
    }
    std::printf("audio_transition_test: %d failures\n", failures);
    return failures ? 1 : 0;
}

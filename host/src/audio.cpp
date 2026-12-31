#include "qilin/host/audio.hpp"
#include "qilin/host/paths.hpp"
#include "qilin/host/vulkan.hpp"
#include "qilin/program_name.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>

namespace qilin::host {

namespace {
AudioShape unpack_shape(uint32_t bits) { return {(bits & 256) != 0, (bits & 512) != 0, int(bits & 255) - 100}; }
// SDL counts its subsystems' users without a lock: the settings menu lists the devices (main thread)
// while the sound thread may reopen its device, each starting and stopping SDL's audio.
std::mutex g_audio_subsystem;
// Through the host's fatal path (vulkan.hpp's die), so the message reaches the log.
[[noreturn]] void fail(const char* what) { die("sound: %s: %s", what, SDL_GetError()); }
// SDL holds this recursive lock while calling feed(). Public methods take
// the lifecycle mutex before this lock; callbacks never take that mutex.
struct StreamLock {
    SDL_AudioStream* stream;
    explicit StreamLock(SDL_AudioStream* s) : stream(SDL_LockAudioStream(s) ? s : nullptr) {}
    ~StreamLock() { if (stream) SDL_UnlockAudioStream(stream); }
    explicit operator bool() const { return stream != nullptr; }
};
// The device `stream` plays on, as it is now. While playing only from its own callback, which has the device
// (playing_device.hpp).
PlayingDevice::Format device_of(SDL_AudioStream* stream) {
    SDL_AudioSpec spec{};
    int frames = 0;
    if (!SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &spec, &frames)) return {};
    return {spec.freq, frames, spec.channels};
}
size_t frames_of(double ms, unsigned rate) { return static_cast<size_t>(ms * double(rate) / 1000.0); }
// SDL_EVENT_AUDIO_DEVICE_REMOVED: SDL keeps a removed device's streams going (a "zombie" that takes the sound and
// drops it), so the callback never falls silent for push to see; SDL says so only with this event, which may come
// on any thread: it only sets a flag here.
bool SDLCALL removal_watch(void* self, SDL_Event* event) {
    if (event->type == SDL_EVENT_AUDIO_DEVICE_REMOVED && !event->adevice.recording)
        static_cast<AudioOut*>(self)->device_removed(event->adevice.which);
    return true;
}
// Two devices of one name listed apart: the second is "Name (2)", so it can be chosen too. The first
// keeps its plain name, and so do settings saved with it. (Grabbed by the Ghoulies'.)
std::vector<std::pair<SDL_AudioDeviceID, std::string>> named_playback_devices() {
    std::vector<std::pair<SDL_AudioDeviceID, std::string>> out;
    int n = 0;
    if (SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&n)) {
        std::vector<std::string> plain;
        for (int i = 0; i < n; ++i) {
            const char* name = SDL_GetAudioDeviceName(ids[i]);
            if (!name || !*name) continue;
            plain.emplace_back(name);
            out.emplace_back(ids[i], numbered_name(name, static_cast<unsigned>(std::ranges::count(plain, plain.back()))));
        }
        SDL_free(ids);
    }
    return out;
}
}  // namespace

struct AudioOut::Opening {
    bool named_only = false;     // the settings' device alone, while the default plays
    bool default_first = false;  // (after a named device failed)
    unsigned rate = 0;
    // What came of it. (SDL's error text belongs to the thread that got it.)
    bool started = false, named = false, listed = false;
    SDL_AudioStream* stream = nullptr;
    std::string named_error, error;
    std::atomic<bool> done{false};
    std::thread thread;
};

void AudioOut::device_removed(uint32_t which) {
    if (which == 0 || which != stream_device_.load(std::memory_order_acquire)) return;
    if (!failed_.exchange(true, std::memory_order_acq_rel))
        say_line("sound: the output device was disconnected: opening another");
}

AudioOut::AudioOut(std::string device, unsigned latency_ms)
    : device_(std::move(device)), latency_ms_(std::clamp(latency_ms, kLeastLatencyMs, kMostLatencyMs)) {
    rate_ = 32000;
    (void)SDL_AddEventWatch(removal_watch, this);
    Opening first;
    first.rate = rate_;
    run_opening(first);
    (void)finish_opening(first);
}

std::vector<std::string> AudioOut::playback_devices() {
    std::vector<std::string> out;
    std::lock_guard subsystem(g_audio_subsystem);
    const bool started = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (started) {
        for (auto& [id, name] : named_playback_devices()) out.push_back(std::move(name));
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    return out;
}

void AudioOut::close() {
    stream_device_.store(0, std::memory_order_release);
    callback_stream_.store(nullptr, std::memory_order_release);
    // The callback never takes device_mutex_, so joining it here cannot
    // invert the public-method lock order (device mutex -> SDL stream).
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    queue_.clear();
    if (audio_initialized_) {
        std::lock_guard subsystem(g_audio_subsystem);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    audio_initialized_ = false;
}

void AudioOut::unavailable(const char* reason, const std::string& error) {
    if (!warned_) say_line("sound unavailable: %s: %s (retrying)", reason, error.c_str());
    warned_ = true;
    open_failures_.fetch_add(1, std::memory_order_relaxed);
    // Tries in a row wait 1, 2, 4, then 8 s; a success starts again at 1. (With no output at all, none
    // connected or the system's sound service stopped, one came every second for good.)
    retry_at_ = std::chrono::steady_clock::now() + std::chrono::seconds(1u << std::min(retries_, 3u));
    ++retries_;
}

void AudioOut::mark_failed(const char* reason) {
    // SDL errors are thread-local: report them on the callback/producer that
    // saw the failure, before the next producer schedules reopening.
    if (!failed_.exchange(true, std::memory_order_acq_rel))
        say_line("sound stream failure: %s: %s", reason, SDL_GetError());
}

static std::vector<SDL_AudioDeviceID> playback_candidates(const std::string& wanted) {
    std::vector<SDL_AudioDeviceID> candidates;
    for (const auto& [id, name] : named_playback_devices())
        if (wanted == name) candidates.push_back(id);
    return candidates;
}

SDL_AudioStream* AudioOut::start_shared_stream(uint32_t on, unsigned channels, unsigned rate) {
    const SDL_AudioSpec spec{SDL_AUDIO_S16, static_cast<int>(channels), static_cast<int>(rate)};
    const SDL_AudioStreamCallback feed_it = [](void* self, SDL_AudioStream* stream, int additional, int) {
        static_cast<AudioOut*>(self)->feed(stream, additional);
    };
    // A latency under the default needs a device that takes less at a time than the system's usual
    // 10 ms (the target is at least twice a period and 10 ms: audio_limits): a period that fits the
    // latency asked for, 2 to 10 ms in whole milliseconds of the device's rate, which WASAPI's shared
    // mode grants down to its driver's least (IAudioClient3) and the other systems' drivers likewise.
    // One that refuses it is opened with its own. (SDL_AUDIO_DEVICE_SAMPLE_FRAMES set by hand wins.)
    // (Billy Hatcher's.)
    // (Until push takes it, it plays silence: feed gives sound to callback_stream_ only.)
    const auto start = [](SDL_AudioStream* candidate) -> SDL_AudioStream* {
        if (!candidate || SDL_ResumeAudioStreamDevice(candidate)) return candidate;
        const std::string error = SDL_GetError();
        SDL_DestroyAudioStream(candidate);
        SDL_SetError("%s", error.c_str());
        return nullptr;
    };
    if (latency_ms_ < kDefaultLatencyMs && !SDL_GetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES)) {
        SDL_AudioSpec own{};
        const int freq = SDL_GetAudioDeviceFormat(on, &own, nullptr) && own.freq > 0 ? own.freq : 48000;
        const int ms = std::clamp((int(latency_ms_) - 10) / 2, 2, 10);
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, std::to_string(freq * ms / 1000).c_str());
        SDL_AudioStream* candidate = SDL_OpenAudioDeviceStream(on, &spec, feed_it, this);
        SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES);
        if (auto* started = start(candidate)) return started;
    }
    return start(SDL_OpenAudioDeviceStream(on, &spec, feed_it, this));
}

void AudioOut::adopt_shared_stream(SDL_AudioStream* stream) {
    // Only the chosen stream can read the queue. Stop the old callback
    // before resetting it, after the replacement has started successfully.
    callback_stream_.store(nullptr, std::memory_order_release);
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = stream;
    queue_.clear();
    const PlayingDevice::Format device = device_of(stream_);  // (just opened)
    playing_on_.set(device);
    device_period_ms_ = device.known() ? double(device.frames) * 1000.0 / double(device.rate) : 0;
    device_rate_ = device.rate > 0 ? static_cast<unsigned>(device.rate) : 0;
    band_limit_.set(rate_, device_rate_);
    const AudioLimits limits = limits_for(device_period_ms_);
    target_ms_ = limits.target_ms, cap_ms_ = limits.cap_ms;
    smoothed_ms_ = target_ms_;
    ratio_ = 1;
    ratio_ppm_.store(1000000, std::memory_order_relaxed);
    queue_.set_limits(frames_of(target_ms_, rate_), frames_of(cap_ms_, rate_));
    queue_.set_crossfade(frames_of(kCrossfadeMs, rate_));
    pause_ramp_.set_rate(rate_);
    pause_ramp_.jump(paused_ ? 0.0f : 1.0f);
    pause_faded_.store(paused_, std::memory_order_relaxed);
    dry_.store(false, std::memory_order_relaxed);
    transitions_.set_rate(rate_);
    shaper_.set_rate(rate_);
    applied_shape_ = shape_.load(std::memory_order_relaxed);
    shaper_.jump(unpack_shape(applied_shape_));
    gain_ramp_.set_rate(rate_);
    gain_ramp_.jump(gain_.load(std::memory_order_relaxed));  // (no callback yet: nothing sounding)
    discontinuity_ = false;
    failed_.store(false, std::memory_order_release);
    fed_at_ = pushed_at_ = opened_at_ = std::chrono::steady_clock::now();
    feeds_seen_ = feeds_.load(std::memory_order_relaxed);
    preferred_probe_ns_ = SDL_GetTicksNS() + (uint64_t{1'000'000'000} << preferred_backoff_);
    stream_device_.store(SDL_GetAudioStreamDevice(stream_), std::memory_order_release);
    callback_stream_.store(stream_, std::memory_order_release);
}

// While the default plays for the settings' device: is that one listed again? It is then opened aside
// (open_aside), the default playing on until it is there.
void AudioOut::look_for_preferred_device() {
    if (opening_ || !stream_ || paused_ || device_.empty() || using_named_device_) return;
    const uint64_t now = SDL_GetTicksNS();
    if (now < preferred_probe_ns_) return;
    preferred_probe_ns_ = now + 1'000'000'000;
    // Gone from the list: the next one listed is a fresh connection, looked for every second.
    if (playback_candidates(device_).empty()) preferred_backoff_ = 0;
    else open_aside(true);
}

// Any thread, one at a time: only what doesn't change while the object lives (device_, latency_ms_) is read here.
void AudioOut::run_opening(Opening& o) {
    SDL_SetHint(SDL_HINT_APP_NAME, app_title());  // the stream's name in the system's volume mixer
    {
        const std::lock_guard subsystem(g_audio_subsystem);
        o.started = SDL_InitSubSystem(SDL_INIT_AUDIO);
    }
    if (!o.started) {
        o.error = SDL_GetError();
        o.done.store(true, std::memory_order_release);
        return;
    }
    // The device asked for, if it's there (Billy Hatcher's); else the system's default, which SDL
    // moves to the new default device when the system's changes.
    // Try the default first after a named device failed. If the default
    // still cannot start, the named output may already be usable again.
    if (o.default_first) o.stream = start_shared_stream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, 2, o.rate);
    if (!o.stream && !device_.empty()) {
        const auto choices = playback_candidates(device_);
        o.listed = !choices.empty();
        for (const auto id : choices)
            if ((o.stream = start_shared_stream(id, 2, o.rate))) {
                o.named = true;
                break;
            }
        if (!o.stream) o.named_error = SDL_GetError();
    }
    if (!o.stream && !o.default_first && !o.named_only) o.stream = start_shared_stream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, 2, o.rate);
    if (!o.stream) o.error = SDL_GetError();
    o.done.store(true, std::memory_order_release);
}

// device_mutex_ held (or the constructor), run_opening done.
bool AudioOut::finish_opening(Opening& o) {
    if (o.started) {
        // One reference to SDL's audio is enough.
        const std::lock_guard subsystem(g_audio_subsystem);
        if (audio_initialized_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
        audio_initialized_ = true;
    }
    if (o.named_only) {
        preferred_probe_ns_ = SDL_GetTicksNS() + 1'000'000'000;
        if (!o.stream) {
            // Listed but refusing to open (held by another program, say): the tries come further apart.
            preferred_backoff_ = o.listed ? std::min(preferred_backoff_ + 1, 5u) : 0u;
            preferred_probe_ns_ = SDL_GetTicksNS() + (uint64_t{1'000'000'000} << preferred_backoff_);
            if (!stream_) close();  // (the default failed meanwhile: push opens again)
            return stream_ != nullptr;
        }
        if (stream_) fade_out();  // (the default is playing: not cut off in the middle of a waveform)
    } else if (!device_.empty() && !o.named && !o.default_first) {
        if (o.listed) {
            preferred_backoff_ = std::min(preferred_backoff_ + 1, 5u);  // (look_for_preferred_device's wait)
            say_line("the settings' sound device \"%s\" can't be opened (%s): using the system's default", device_.c_str(), o.named_error.c_str());
        } else if (!warned_) {
            say_line("the settings' sound device \"%s\" isn't connected: using the system's default", device_.c_str());
        }
    }
    if (!o.stream) {
        unavailable(o.started ? "no playback device" : "SDL audio cannot start", o.error);
        close();
        return false;
    }
    using_named_device_ = o.named;  // (its wait is cleared once it has played: push)
    prefer_default_ = false;
    retries_ = 0;
    rate_ = o.rate;  // (what it was opened for; push changes it to the game's of now)
    adopt_shared_stream(o.stream);
    if (o.named_only) say_line("returned to the preferred output %s", device_.c_str());
    if (warned_) {
        say_line("sound output recovered");
        recoveries_.fetch_add(1, std::memory_order_relaxed);
        warned_ = false;
    }
    return true;
}

// Opening a device can take half a second (a Bluetooth headset waking up) and push is on one of the
// game's threads: a thread of its own opens it, and push takes the stream once it is there. (Simpsons
// Road Rage's.) device_mutex_ held.
void AudioOut::open_aside(bool named_only) {
    if (opening_) return;
    opening_ = std::make_unique<Opening>();
    opening_->named_only = named_only, opening_->rate = rate_;
    opening_->default_first = !named_only && prefer_default_;
    try {
        opening_->thread = std::thread([this, o = opening_.get()] { run_opening(*o); });
    } catch (const std::system_error&) {  // no thread to be had: here, then
        run_opening(*opening_);
        collect_opening();
    }
}

void AudioOut::collect_opening() {
    if (!opening_ || !opening_->done.load(std::memory_order_acquire)) return;
    const std::unique_ptr<Opening> o = std::move(opening_);
    if (o->thread.joinable()) o->thread.join();
    (void)finish_opening(*o);
}

AudioOut::~AudioOut() {
    SDL_RemoveEventWatch(removal_watch, this);
    const std::lock_guard lock(device_mutex_);
    if (opening_) {
        if (opening_->thread.joinable()) opening_->thread.join();
        if (opening_->stream) SDL_DestroyAudioStream(opening_->stream);
        if (opening_->started) {
            const std::lock_guard subsystem(g_audio_subsystem);
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
        opening_.reset();
    }
    fade_out();
    close();
}

// The device's thread: SDL needs `bytes` more of the stream's own format.
void AudioOut::feed(SDL_AudioStream* stream, int bytes) {
    if (callback_stream_.load(std::memory_order_acquire) != stream) return;
    feeds_.fetch_add(1, std::memory_order_relaxed);  // (alive: push's look)
    playing_on_.set(device_of(stream));
    if (bytes <= 0) return;
    const size_t frames = (static_cast<size_t>(bytes) + 3) / 4;
    callbacks_.fetch_add(1, std::memory_order_relaxed);
    if (const uint32_t shape = shape_.load(std::memory_order_relaxed); shape != applied_shape_) {
        applied_shape_ = shape;
        shaper_.set(unpack_shape(shape));
    }
    // SDL copies the span before returning and the stream lock keeps it valid.
    if (!discontinuity_ && transitions_.steady_sound() && shaper_.idle() && gain_ramp_.unity() && pause_ramp_.unity()) {
        if (const int16_t* samples = queue_.try_take_contiguous(frames)) {
            transitions_.remember_last_pair(samples + 2 * frames - 2);
            if (!SDL_PutAudioStreamData(stream, band_limit_.process(samples, frames, 2), static_cast<int>(frames * 4))) mark_failed("cannot queue samples");
            return;
        }
    }
    // Pull and the transition fill initialise every requested sample. Keep
    // the largest buffer so small changes in callback size don't zero it again.
    if (feeding_.size() < frames * 2) feeding_.resize(frames * 2);
    bool ran_dry;
    const size_t n = queue_.pull(feeding_.data(), frames, ran_dry);
    if (ran_dry) empty_.fetch_add(1, std::memory_order_relaxed), dry_.store(true, std::memory_order_relaxed);
    // Everything asked for is given, what the queue lacks as silence: a gap's edges and a trim of
    // the queue are ramped over 2 ms (AudioTransitions) instead of clicking, and SDL's resampler
    // runs on through the gap rather than keeping old sound for when it ends.
    transitions_.process(feeding_.data(), n, frames, discontinuity_);
    discontinuity_ = false;
    shaper_.process(feeding_.data(), frames);
    gain_ramp_.process(feeding_.data(), frames);
    pause_ramp_.process(feeding_.data(), frames);  // (a pause's or a close's fade)
    if (pause_ramp_.now() == 0.0f) pause_faded_.store(true, std::memory_order_relaxed);
    if (!SDL_PutAudioStreamData(stream, band_limit_.process(feeding_.data(), frames, 2), static_cast<int>(frames * 4))) mark_failed("cannot queue samples");
}

void AudioOut::push(const int16_t* lr, size_t frames, unsigned rate) {
    if (!frames) return;
    if (!lr || rate == 0 || rate > 192000 || frames > size_t(std::numeric_limits<int>::max()) / 4)
        fail("invalid sound buffer or sample rate");
    const std::lock_guard device_lock(device_mutex_);
    if (paused_) return;
    // A device chosen by name that is unplugged (a USB card pulled, a Bluetooth headset gone) just
    // goes quiet, with no error: SDL moves only a stream on the default device. Its callback
    // silent for a second while the game kept pushing, it is given up for the system's default
    // (Billy Hatcher's keep_playing). A push 250 ms or more after the last (the computer asleep, a
    // long load) starts the look again: then the device isn't the one that stopped.
    const auto now = std::chrono::steady_clock::now();
    // A named device that has played for kPreferredHealthy clears its wait (look_for_preferred_device).
    if (!stream_) {
        fed_at_ = now;
    } else if (const uint64_t feeds = feeds_.load(std::memory_order_relaxed);
               feeds != feeds_seen_ || now - pushed_at_ >= std::chrono::milliseconds(250)) {
        if (feeds != feeds_seen_ && using_named_device_ && now - opened_at_ >= kPreferredHealthy) preferred_backoff_ = 0;
        feeds_seen_ = feeds, fed_at_ = now;
        // (On the default, later: SDL moves its streams to a new default itself, and asks for nothing while that one opens.)
    } else if (now - fed_at_ > std::chrono::milliseconds(using_named_device_ ? 1000 : 2500)) {
        say_line("sound: the device stopped asking for sound (unplugged?): reopening playback");
        failed_.store(true, std::memory_order_release);
        fed_at_ = now;
    }
    const double waited_ms = std::chrono::duration<double, std::milli>(now - pushed_at_).count();
    pushed_at_ = now;
    // Producers hold device_mutex_, so only this producer can clear the flag.
    if (failed_.load(std::memory_order_acquire) && failed_.exchange(false, std::memory_order_acq_rel)) {
        prefer_default_ = stream_ && using_named_device_;
        // A named device that opened but failed or went quiet waits longer before it is taken back
        // (a listed device that never asks for sound would otherwise swap with the default every ~2 s).
        if (prefer_default_ && now - opened_at_ < kPreferredHealthy) preferred_backoff_ = std::min(preferred_backoff_ + 1, 5u);
        unavailable("the audio stream failed", SDL_GetError());
        close();
        if (now - opened_at_ >= kPreferredHealthy) retry_at_ = now;  // (one that had played well, unplugged: no second of silence)
    }
    collect_opening();
    if (!stream_) {
        // (Not while one is being opened: that one is made for the rate it was asked at, and the change below follows.)
        if (!opening_) {
            rate_ = rate;
            if (now >= retry_at_) open_aside(false);
        }
        if (!stream_) {
            outage_us_.fetch_add(static_cast<uint64_t>(double(frames) * 1e6 / double(rate)), std::memory_order_relaxed);
            return;
        }
    }
    look_for_preferred_device();
    // SDL moves a stream on the system's default device to the new default when the system's
    // changes, and that device takes its sound in pieces of its own size: the period asked for at
    // open (a short one for a low latency) isn't asked of it. The queue's target follows the period,
    // read again twice a second, so a longer one doesn't run it dry until a restart; what is queued
    // stays. (As its own callbacks last had it: asked here, SDL waited for the device, playing_device.hpp.)
    double period = 0;
    unsigned device_rate = 0;
    if (now - period_read_at_ >= std::chrono::milliseconds(500)) {
        period_read_at_ = now;
        if (const PlayingDevice::Format device = playing_on_.get(); device.known())
            period = double(device.frames) * 1000.0 / double(device.rate), device_rate = static_cast<unsigned>(device.rate);
    }
    const StreamLock stream_lock(stream_);
    if (!stream_lock) {
        mark_failed("cannot lock the audio stream");
        return;
    }
    if (device_rate) device_rate_ = device_rate, band_limit_.set(rate_, device_rate_);
    hold_for_dry_moments(now, waited_ms);
    if (period > 0 && std::fabs(period - device_period_ms_) >= 0.5) {
        const double was = device_period_ms_;
        set_device_period(period);
        say_line("sound: the device's period is now %.1f ms (was %.1f): aiming for %.1f ms queued", period, was,
                     target_ms_);
    }
    size_t before, dropped;
    {
        if (rate != rate_) {
            // The game's rate changed (32 <-> 48 kHz). What is queued was made at the old rate: it is
            // made again at the new one (AudioQueue::resample) and plays on, as do the edges' ramp and
            // the volume's. (All of it was dropped: a gap of the whole queue at every change.) What
            // SDL's stream still holds stays: SDL converts it in the format it was put in.
            const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, static_cast<int>(rate)};
            if (!SDL_SetAudioStreamFormat(stream_, &spec, nullptr)) { mark_failed("cannot change format"); return; }
            queue_.resample(rate_, rate);
            rate_ = rate;
            transitions_.retime(rate_);
            shaper_.set_rate(rate_);
            gain_ramp_.set_rate(rate_);
            pause_ramp_.set_rate(rate_);
            band_limit_.set(rate_, device_rate_);
            queue_.set_crossfade(frames_of(kCrossfadeMs, rate_));
            const size_t queued = queue_.size();
            queue_.set_limits(frames_of(target_ms_, rate_), frames_of(cap_ms_, rate_));
            if (queue_.size() != queued && !queue_.crossfaded()) discontinuity_ = true;
        }
        before = queue_.size();
        dropped = queue_.push(lr, frames);
    }
    if (dropped) {
        if (!queue_.crossfaded()) discontinuity_ = true;  // (under the stream's lock, as feed is; crossfaded: nothing left to bridge)
        dropped_.fetch_add(1, std::memory_order_relaxed);
        dropped_us_.fetch_add(static_cast<uint64_t>(double(dropped) * 1e6 / double(rate)), std::memory_order_relaxed);
        smoothed_ms_ = target_ms_;
    }
    const double ms = double(before) * 1000.0 / double(rate);
    // Smoothed over about 50 pushes (a quarter second at 5 ms each): the drift is slow.
    smoothed_ms_ += ((dropped ? target_ms_ : ms) - smoothed_ms_) * 0.02;
    const double ratio = audio_rate_ratio(smoothed_ms_, target_ms_);
    if (std::fabs(ratio - ratio_) >= 0.0001) {  // SDL rebuilds its resampler: not for every push
        if (!SDL_SetAudioStreamFrequencyRatio(stream_, static_cast<float>(ratio))) { mark_failed("cannot change rate correction"); return; }
        ratio_ = ratio;
        ratio_ppm_.store(static_cast<uint32_t>(std::lround(ratio * 1e6)), std::memory_order_relaxed);
    }
    const auto us = static_cast<uint32_t>(ms * 1000.0);
    sum_us_.fetch_add(us, std::memory_order_relaxed);
    pushes_.fetch_add(1, std::memory_order_relaxed);
    uint32_t m = max_us_.load(std::memory_order_relaxed);
    while (us > m && !max_us_.compare_exchange_weak(m, us, std::memory_order_relaxed)) {}
}

// The queue ran dry since the last push, or a calm time has passed: more held ahead of the device, or
// less again (AudioCushion). Under the device's and the stream's lock. (Rhythm Heaven Fever's.)
void AudioOut::hold_for_dry_moments(std::chrono::steady_clock::time_point now, double waited_ms) {
    const auto now_ms = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
    if (dry_.exchange(false, std::memory_order_relaxed)) (void)cushion_.dry(now_ms, waited_ms);
    const int ms = cushion_.ms(now_ms);
    if (ms == cushion_ms_) return;
    const bool more = ms > cushion_ms_;
    cushion_ms_ = ms;
    set_device_period(device_period_ms_);
    say_line("sound: %s: %.0f ms queued ahead now",
                 more ? "the queue keeps running dry, so more is held" : "no gap for a while, so less is held again", target_ms_);
}

void AudioOut::set_shape(const AudioShape& s) {
    shape_.store(uint32_t(std::clamp(s.balance, -100, 100) + 100) | (s.mono ? 256u : 0u) | (s.night ? 512u : 0u), std::memory_order_relaxed);
}

void AudioOut::set_volume(unsigned percent, bool muted) {
    const float gain = muted ? 0.0f : float(std::min(percent, 100u)) / 100.0f;
    if (gain == gain_.load(std::memory_order_relaxed)) return;
    const std::lock_guard device_lock(device_mutex_);
    if (gain == gain_.load(std::memory_order_relaxed)) return;
    if (stream_) {
        const StreamLock stream_lock(stream_);
        if (stream_lock) {
            gain_ramp_.set(gain);  // (on the samples, over 10 ms: feed)
            gain_.store(gain, std::memory_order_relaxed);
            return;
        }
        mark_failed("cannot lock the audio stream");
    }
    gain_.store(gain, std::memory_order_relaxed);  // retained while unavailable, and taken at open
}

void AudioOut::set_paused(bool paused) {
    const std::lock_guard device_lock(device_mutex_);
    if (paused == paused_) return;
    paused_ = paused;  // a replacement opens in the same state
    fed_at_ = pushed_at_ = std::chrono::steady_clock::now();
    feeds_seen_ = feeds_.load(std::memory_order_relaxed);
    dry_.store(false, std::memory_order_relaxed);
    if (!stream_ || (!paused && failed_.load(std::memory_order_acquire))) return;
    // A pause fades the sound out over 10 ms before the device stops, and playing again fades it
    // in: the device stopped and started in the middle of a waveform, a click each way.
    if (paused) fade_out();
    if (!paused) {
        if (const PlayingDevice::Format device = playing_on_.get(); device.known()) {
            const StreamLock stream_lock(stream_);
            if (!stream_lock) { mark_failed("cannot lock the audio stream"); return; }
            set_device_period(double(device.frames) * 1000.0 / double(device.rate));
            device_rate_ = static_cast<unsigned>(device.rate), band_limit_.set(rate_, device_rate_);
        }
        {
            const StreamLock stream_lock(stream_);
            if (!stream_lock) { mark_failed("cannot lock the audio stream"); return; }
            pause_ramp_.set(1.0f);
            pause_faded_.store(false, std::memory_order_relaxed);
        }
        if (failed_.load(std::memory_order_acquire)) return;
    }
    if (!(paused ? SDL_PauseAudioStreamDevice(stream_) : SDL_ResumeAudioStreamDevice(stream_))) {
        if (paused) mark_failed("cannot pause the device");
        else mark_failed("cannot resume the device");
    }
    if (!paused) return;

    const StreamLock stream_lock(stream_);
    if (!stream_lock) {
        mark_failed("cannot lock the audio stream");
        return;
    }
    // A resumed game starts with fresh samples, including the SDL buffer.
    queue_.clear();
    smoothed_ms_ = target_ms_;
    ratio_ = 1.0;
    ratio_ppm_.store(1000000, std::memory_order_relaxed);
    transitions_.set_rate(rate_);
    gain_ramp_.jump(gain_.load(std::memory_order_relaxed));
    discontinuity_ = false;
    if (!SDL_ClearAudioStream(stream_)) mark_failed("cannot clear audio on pause");
    if (!SDL_SetAudioStreamFrequencyRatio(stream_, 1.0f)) mark_failed("cannot reset playback speed on pause");
}

// The sound brought to silence by feed over 10 ms, then a device period for that to be heard
// before the caller stops the device: at most about 60 ms, for one that has stopped asking.
// Under device_mutex_. (AV-Flipper's.)
void AudioOut::fade_out() {
    if (!stream_ || failed_.load(std::memory_order_acquire) || pause_faded_.load(std::memory_order_relaxed)) return;
    {
        const StreamLock stream_lock(stream_);
        if (!stream_lock) return;
        if (!queue_.playing()) return;  // (nothing sounding)
        pause_ramp_.set(0.0f);
    }
    const uint64_t start = SDL_GetTicksNS();
    while (!pause_faded_.load(std::memory_order_relaxed) && SDL_GetTicksNS() - start < 40'000'000) SDL_Delay(1);
    if (pause_faded_.load(std::memory_order_relaxed)) SDL_DelayNS(static_cast<uint64_t>(std::clamp(device_period_ms_, 1.0, 20.0) * 1e6));
}

AudioLimits AudioOut::limits_for(double period_ms) const {
    const AudioLimits asked = audio_limits(double(latency_ms_), period_ms);
    return cushion_ms_ ? audio_limits(asked.target_ms + double(cushion_ms_), period_ms) : asked;
}

// The queue's target and cap for a device period, without emptying it (device_mutex_ and the
// stream's lock held, or no stream).
void AudioOut::set_device_period(double period_ms) {
    device_period_ms_ = period_ms;
    const AudioLimits limits = limits_for(period_ms);
    target_ms_ = limits.target_ms, cap_ms_ = limits.cap_ms;
    const size_t before = queue_.size();
    queue_.set_limits(frames_of(target_ms_, rate_), frames_of(cap_ms_, rate_));
    if (const size_t dropped = before - queue_.size()) {
        if (!queue_.crossfaded()) discontinuity_ = true;
        dropped_.fetch_add(1, std::memory_order_relaxed);
        dropped_us_.fetch_add(static_cast<uint64_t>(double(dropped) * 1e6 / double(rate_)), std::memory_order_relaxed);
        smoothed_ms_ = target_ms_;
    }
}
void AudioOut::set_device_period_for_test(double period_ms) {
    const std::lock_guard device_lock(device_mutex_);
    if (!stream_) return set_device_period(period_ms);
    const StreamLock stream_lock(stream_);
    if (!stream_lock) {
        mark_failed("cannot lock the audio stream");
        return;
    }
    set_device_period(period_ms);
}

void AudioOut::stop_device_for_test() {
    const std::lock_guard device_lock(device_mutex_);
    if (stream_) (void)SDL_PauseAudioStreamDevice(stream_);
}

AudioOut::Stats AudioOut::take_stats() {
    Stats s;
    s.open_failures = open_failures_.exchange(0, std::memory_order_relaxed);
    s.recoveries = recoveries_.exchange(0, std::memory_order_relaxed);
    s.outage_ms = double(outage_us_.exchange(0, std::memory_order_relaxed)) / 1000.0;
    s.pushes = pushes_.exchange(0, std::memory_order_relaxed);
    const uint64_t sum = sum_us_.exchange(0, std::memory_order_relaxed);
    s.average_ms = s.pushes ? double(sum) / double(s.pushes) / 1000.0 : 0;
    s.max_ms = max_us_.exchange(0, std::memory_order_relaxed) / 1000.0;
    s.empty = empty_.exchange(0, std::memory_order_relaxed);
    s.dropped = dropped_.exchange(0, std::memory_order_relaxed);
    s.callbacks = callbacks_.exchange(0, std::memory_order_relaxed);
    s.dropped_ms = double(dropped_us_.exchange(0, std::memory_order_relaxed)) / 1000.0;
    s.ratio = ratio_ppm_.load(std::memory_order_relaxed) / 1e6;
    return s;
}

}  // namespace qilin::host

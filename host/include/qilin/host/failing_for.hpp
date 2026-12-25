// How long something of the display's has gone on failing, by time and not by a count.
#pragma once

#include <chrono>
#include <optional>

namespace qilin::host {

// How long something has gone on failing, counting only while it is tried: a break of two seconds or
// more (the window minimised, the PC asleep) starts the time anew. One refused try, a minute away from
// the game and one more refused would else have ended the game as if it had been refused for a minute.
class FailingFor {
public:
    using Time = std::chrono::steady_clock::time_point;
    std::chrono::steady_clock::duration failed(Time now) {
        if (!since_ || now - last_ > std::chrono::seconds(2)) since_ = now;
        last_ = now;
        return now - *since_;
    }
    void worked() { since_.reset(); }

private:
    std::optional<Time> since_;
    Time last_{};
};

}  // namespace qilin::host

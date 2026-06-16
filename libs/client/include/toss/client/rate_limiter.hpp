#pragma once
#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>

namespace toss {

/// A simple thread-safe token bucket. `acquire()` blocks until a token is
/// available. Ports the spirit of the Rust per-group GCRA limiter; a per-group
/// table can layer on top of this primitive later.
class TokenBucket {
public:
    TokenBucket(double rate_per_sec, double burst)
        : rate_(rate_per_sec), capacity_(burst), tokens_(burst), last_(clock::now()) {}

    void acquire() {
        std::unique_lock<std::mutex> lk(m_);
        for (;;) {
            refill();
            if (tokens_ >= 1.0) {
                tokens_ -= 1.0;
                return;
            }
            const double deficit = 1.0 - tokens_;
            const auto wait = std::chrono::duration<double>(deficit / rate_);
            lk.unlock();
            std::this_thread::sleep_for(std::chrono::duration_cast<std::chrono::milliseconds>(wait));
            lk.lock();
        }
    }

private:
    using clock = std::chrono::steady_clock;
    void refill() {
        const auto now = clock::now();
        const double dt = std::chrono::duration<double>(now - last_).count();
        last_ = now;
        tokens_ = std::min(capacity_, tokens_ + dt * rate_);
    }

    double rate_;
    double capacity_;
    double tokens_;
    clock::time_point last_;
    std::mutex m_;
};

}  // namespace toss

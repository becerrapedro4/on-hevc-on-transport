#pragma once

#include <chrono>
#include <cstdint>

namespace on {

inline int64_t steady_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// Counts events and converts them to a per-second rate over a window.
class RateMeter {
public:
    void add(uint64_t n = 1) { count_ += n; }

    double tick(int64_t now_ms, int64_t interval_ms) {
        double rate = 0.0;
        if (window_start_ != 0 && now_ms > window_start_) {
            rate = static_cast<double>(count_) * 1000.0 /
                   static_cast<double>(now_ms - window_start_);
        }
        (void)interval_ms;
        count_ = 0;
        window_start_ = now_ms;
        return rate;
    }

    void reset(int64_t now_ms) {
        window_start_ = now_ms;
        count_ = 0;
    }

private:
    int64_t window_start_ = 0;
    uint64_t count_ = 0;
};

// Exponential moving average, used for encode/decode latency and RTT.
class EmaMeter {
public:
    void add(double value) {
        if (samples_ == 0) {
            value_ = value;
        } else {
            value_ = value_ * 0.2 + value * 0.8;
        }
        ++samples_;
    }

    double value() const { return value_; }
    uint64_t samples() const { return samples_; }

private:
    double value_ = 0.0;
    uint64_t samples_ = 0;
};

inline void print_separator() {
    std::printf("--------------------------------------------------------------------------------\n");
}

}  // namespace on

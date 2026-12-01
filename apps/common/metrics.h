#pragma once

#include <charconv>
#include <chrono>
#include <cstdint>
#include <stdint.h>
#include <string>

namespace on {

// Format a double without going through the C library's variadic printf,
// which on MinGW misreads a double that is the first variadic argument.
inline std::string fmt_double(double value, int precision = 6) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
                                     std::chars_format::fixed, precision);
    *result.ptr = '\0';
    return std::string(buffer);
}

inline int64_t steady_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// Counts events and converts them to a per-second rate over a window.
class RateMeter {
public:
    void add(uint64_t n = 1) { count_ += n; }

    double tick(int64_t now_ms) {
        double rate = 0.0;
        if (window_start_ != 0 && now_ms > window_start_) {
            rate = static_cast<double>(count_) * 1000.0 /
                   static_cast<double>(now_ms - window_start_);
        }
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

}  // namespace on

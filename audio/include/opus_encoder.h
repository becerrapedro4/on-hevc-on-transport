#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace ON::Audio {

// Opus encoder configuration
struct OpusEncoderConfig {
    int sample_rate = 48000;    // 48 kHz professional rate
    int channels = 2;           // stereo by default
    int bitrate = 64000;       // 64 kbps default
    int application = 2048;     // Application: 2048 = Audio
    int frame_size = 960;       // 20ms at 48kHz
};

// Result of encoding a frame
struct EncoderResult {
    bool success = false;
    std::vector<uint8_t> bitstream;  // Encoded Opus data
    int64_t encode_latency_ms = 0;
};

// Class wrapping a libopus encoder
class OpusEncoder {
public:
    OpusEncoder() = default;
    ~OpusEncoder() { close(); }

    bool configure(const OpusEncoderConfig& config) {
        close();

        // Initialize libopus encoder
        encoder_ = opus_encoder_create(
            config.sample_rate,
            config.channels,
            static_cast<opus_app_id>(config.application),
            &error_code_;

        if (!encoder_) {
            std::cerr << "[Opus] Could not create encoder: " << opus_strerror(error_code_) << "\n";
            return false;
        }

        // Set bitrate
        if (opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(config.bitrate)) < 0) {
            std::cerr << "[Opus] Could not set bitrate\n";
        }

        // Set application
        opus_encoder_ctl(encoder_, OPUS_SET_APPLICATION(config.application));

        sample_rate_ = config.sample_rate;
        channels_ = config.channels;
        bitrate_ = config.bitrate;
        frame_size_ = config.frame_size;

        std::cerr << "[Opus] Encoder configured: " << sample_rate_ << " Hz, "
                  << channels_ << " ch, " << (bitrate_ / 1000) << " kbps\n";
        return true;
    }

    EncoderResult encode(const int16_t* pcm_frame, int64_t timestamp_ms) {
        EncoderResult result;

        if (!encoder_) return result;

        // Opus encodes one frame at a time
        // Maximum bytes for given channels and frame size
        size_t max_bytes =opus_max_data_size(sample_rate_, channels_, frame_size_);
        result.bitstream.resize(max_bytes);

        int bytes = opus_encode(encoder_, pcm_frame, frame_size_, 
                                result.bitstream.data(), static_cast<int>(result.bitstream.size()));

        if (bytes < 0) {
            std::cerr << "[Opus] Encode error: " << opus_strerror(bytes) << "\n";
            result.success = false;
            return result;
        }

        result.bitstream.resize(bytes);
        result.success = true;
        result.encode_latency_ms = 5;  // approximate latency

        return result;
    }

    void reset() {
        if (encoder_) {
            opus_encoder_destroy(encoder_);
            encoder_ = nullptr;
        }
    }

private:
    void close() {
        if (encoder_) {
            opus_encoder_destroy(encoder_);
            encoder_ = nullptr;
        }
    }

    // Opus encoder handle
    void* encoder_ = nullptr;

    // Error code from last operation
    int error_code_ = OPUS_OK;

    // Configuration
    int sample_rate_ = 48000;
    int channels_ = 2;
    int bitrate_ = 64000;
    int frame_size_ = 960;
};

}  // namespace ON::Audio
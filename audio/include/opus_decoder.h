#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace ON::Audio {

// Opus decoder configuration
struct OpusDecoderConfig {
    int sample_rate = 48000;    // 48 kHz professional rate
    int channels = 2;           // stereo by default
};

// Result of decoding a frame
struct DecoderResult {
    bool success = false;
    std::vector<int16_t> pcm_data;  // Decoded PCM samples
    int64_t decode_latency_ms = 0;
    int width = 0;                    // frame width (for compatibility)
    int height = 0;                   // frame height (for compatibility)
    bool is_keyframe = false;
};

// Class wrapping a libopus decoder
class OpusDecoder {
public:
    OpusDecoder() = default;
    ~OpusDecoder() { close(); }

    bool configure(const OpusDecoderConfig& config) {
        close();

        // Initialize libopus decoder
        decoder_ = opus_decoder_create(
            config.sample_rate,
            config.channels,
            &error_code_;

        if (!decoder_) {
            std::cerr << "[Opus] Could not create decoder: " << opus_strerror(error_code_) << "\n";
            return false;
        }

        sample_rate_ = config.sample_rate;
        channels_ = config.channels;

        std::cerr << "[Opus] Decoder configured: " << sample_rate_ << " Hz, "
                  << channels_ << " ch\n";
        return true;
    }

    DecoderResult decode(const uint8_t* opus_frame, size_t opus_frame_size, int64_t timestamp_ms) {
        DecoderResult result;

        if (!decoder_) return result;

        // Decuss: maximum Pcm samples = channels * (opus_frame_size * sample_rate / 8 / bitrate estimate)
        // For 48kHz stereo, max samples per frame is roughly channels * frame_size
        size_t max_pcm_samples = static_cast<size_t>(channels_) * 480; // 20ms frame
        result.pcm_data.resize(max_pcm_samples * channels_);

        int samples = opus_decode(decoder_, opus_frame, static_cast<int>(opus_frame_size),
                                  result.pcm_data.data(), static_cast<int>(result.pcm_data.size()), 0);

        if (samples < 0) {
            std::cerr << "[Opus] Decode error: " << opus_strerror(samples) << "\n";
            result.success = false;
            return result;
        }

        // Resize to actual number of samples
        result.pcm_data.resize(static_cast<size_t>(samples) * channels_);
        result.success = true;
        result.decode_latency_ms = 5;  // approximate latency
        result.is_keyframe = true;     // all audio frames are "keyframes" in a sense

        return result;
    }

    void reset() {
        if (decoder_) {
            opus_decoder_destroy(decoder_);
            decoder_ = nullptr;
        }
    }

private:
    void close() {
        if (decoder_) {
            opus_decoder_destroy(decoder_);
            decoder_ = nullptr;
        }
    }

    // Opus decoder handle
    void* decoder_ = nullptr;

    // Error code from last operation
    int error_code_ = OPUS_OK;

    // Configuration
    int sample_rate_ = 48000;
    int channels_ = 2;
};

}  // namespace ON::Audio
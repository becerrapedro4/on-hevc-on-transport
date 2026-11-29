#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <memory>

// ============================================================================
// ON Codec Abstraction Layer
// ============================================================================
// Provides a codec-independent interface for the ON transport.
// FFmpeg-backed implementations are compiled when libavcodec/libx265 are
// available.
// ============================================================================

namespace ON::Codec {

// Codec type enumeration
enum class CodecType {
    HEVC,
    H264,
    AV1,
    JPEG,
    ONC,
    COUNT
};

// Pixel format of raw frames exchanged with the codec (planar I420)
enum class PixelFormat {
    I420,
    UNKNOWN
};

// Codec capability flags
struct CodecCapabilities {
    bool hardware_acceleration = false;
    bool main_profile_supported = false;
    bool high_profile_supported = false;
    bool main10_profile_supported = false;
    bool low_latency_mode = false;
    bool b_frame_supported = false;
    int max_width = 0;
    int max_height = 0;
    int max_fps = 0;
    int min_gop_size = 1;
    int max_gop_size = 0;
};

// Codec configuration
struct CodecConfig {
    CodecType type = CodecType::HEVC;
    int width = 1920;
    int height = 1080;
    int fps_num = 60;
    int fps_den = 1;
    int bitrate_target = 8000000;   // 8 Mbps
    int bitrate_max = 8000000;
    int gop_size = 60;
    int qp = 25;
    bool low_latency = true;        // No B-frames, no lookahead
    bool force_software = false;
    std::string preset = "ultrafast";
};

// Frame metadata
struct FrameMetadata {
    int64_t timestamp = 0;         // capture timestamp (ms, source clock)
    int64_t presentation_time = 0; // presentation timestamp (ms)
    bool is_keyframe = false;
    int stream_id = 0;
};

// Encoder result
struct EncoderResult {
    bool success = false;
    std::vector<uint8_t> bitstream;     // Annex-B HEVC access unit
    FrameMetadata metadata;
    int64_t encode_latency_ms = 0;
    int used_qp = 25;
    bool has_vps = false;
    bool has_sps = false;
    bool has_pps = false;
};

// Decoder result
struct DecoderResult {
    bool success = false;
    std::vector<uint8_t> frame_data;    // Raw I420: Y plane, U plane, V plane
    bool is_keyframe = false;
    int64_t decode_latency_ms = 0;
    int width = 0;
    int height = 0;
    PixelFormat format = PixelFormat::UNKNOWN;
};

// Abstract base class for codecs
class ICodec {
public:
    virtual ~ICodec() = default;

    virtual CodecType getType() const = 0;
    virtual bool configure(const CodecConfig& config) = 0;
    virtual EncoderResult encode(const uint8_t* raw_frame, size_t frame_size) = 0;
    virtual DecoderResult decode(const uint8_t* bitstream, size_t bitstream_size) = 0;
    // Drop internal reference state (called after a lost access unit)
    virtual void reset() {}
    virtual CodecCapabilities getCapabilities() const = 0;
    virtual std::string getName() const = 0;
};

// Factory function - returns null if the implementation is not available
std::unique_ptr<ICodec> createCodec(CodecType type);

}  // namespace ON::Codec

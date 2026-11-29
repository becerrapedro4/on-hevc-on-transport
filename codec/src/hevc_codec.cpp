#include "hevc_codec.h"

// The FFmpeg headers shipped with the static build are plain C headers without
// an extern "C" wrapper; including them inside extern "C" is required so the
// compiler emits C symbols (avcodec_*) instead of C++ mangled ones.
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/pixfmt.h>
}

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

namespace ON::Codec {

namespace {

int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// Scan an Annex-B access unit for NAL unit types present in it.
struct NalInfo {
    bool has_vps = false;
    bool has_sps = false;
    bool has_pps = false;
    bool has_idr = false;
};

NalInfo scan_annexb(const uint8_t* data, size_t size) {
    NalInfo info;
    size_t i = 0;
    while (i + 4 <= size) {
        // Find start code 00 00 01 (or 00 00 00 01)
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) {
            size_t nal_pos = i + 3;
            if (nal_pos < size) {
                uint8_t nal_type = static_cast<uint8_t>((data[nal_pos] >> 1) & 0x3F);
                if (nal_type == 32) info.has_vps = true;
                if (nal_type == 33) info.has_sps = true;
                if (nal_type == 34) info.has_pps = true;
                // 16..21 are BLA/IDR/CRA (IRAP) pictures
                if (nal_type >= 16 && nal_type <= 21) info.has_idr = true;
            }
            i = nal_pos + 1;
        } else {
            ++i;
        }
    }
    return info;
}

}  // namespace

// ============================================================================
// HevcEncoder - libx265 through the FFmpeg avcodec API
// ============================================================================
class HevcEncoder : public ICodec {
public:
    HevcEncoder() = default;
    ~HevcEncoder() override { close(); }

    CodecType getType() const override { return CodecType::HEVC; }

    bool configure(const CodecConfig& config) override {
        close();
        config_ = config;

        const AVCodec* codec = avcodec_find_encoder_by_name("libx265");
        if (codec == nullptr) {
            std::cerr << "[HEVC] libx265 encoder not available\n";
            return false;
        }

        ctx_ = avcodec_alloc_context3(codec);
        if (ctx_ == nullptr) {
            std::cerr << "[HEVC] could not allocate encoder context\n";
            return false;
        }

        ctx_->width = config.width;
        ctx_->height = config.height;
        ctx_->pix_fmt = AV_PIX_FMT_YUV420P;
        ctx_->time_base = AVRational{1, config.fps_num};
        ctx_->framerate = AVRational{config.fps_num, config.fps_den};
        ctx_->gop_size = std::max(1, config.gop_size);
        ctx_->max_b_frames = 0;
        ctx_->bit_rate = config.bitrate_target;
        ctx_->rc_max_rate = config.bitrate_max > 0 ? config.bitrate_max : config.bitrate_target;
        // 0.5 s VBV buffer: x265 turns ABR into (near) CBR when vbv bounds are set
        ctx_->rc_buffer_size = static_cast<int>(std::max<int64_t>(1, ctx_->rc_max_rate / 2));
        ctx_->rc_initial_buffer_occupancy = ctx_->rc_buffer_size * 3 / 4;
        ctx_->thread_count = 0;  // let x265 pick (bounded by its own pool)

        av_opt_set(ctx_->priv_data, "preset", config.preset.c_str(), 0);

        const int64_t kbps = std::max<int64_t>(1, ctx_->rc_max_rate / 1000);
        const int64_t buf_kbps = std::max<int64_t>(1, ctx_->rc_buffer_size / 1000);
        std::string x265_params =
            "repeat-headers=1:scenecut=0:log-level=error:info=0" +
            std::string(":keyint=") + std::to_string(ctx_->gop_size) +
            ":min-keyint=" + std::to_string(std::max(1, ctx_->gop_size / 2)) +
            ":vbv-maxrate=" + std::to_string(kbps) +
            ":vbv-bufsize=" + std::to_string(buf_kbps);
        if (config.low_latency) {
            // One access unit out per frame in, no reordering delay.
            // x265 spelling of the low-latency knobs (sliced-threads is x264).
            x265_params += ":bframes=0:rc-lookahead=0:frame-threads=0";
        }
        av_opt_set(ctx_->priv_data, "x265-params", x265_params.c_str(), 0);
        ctx_->flags |= AV_CODEC_FLAG_LOW_DELAY;

        if (avcodec_open2(ctx_, codec, nullptr) < 0) {
            std::cerr << "[HEVC] could not open libx265 encoder\n";
            avcodec_free_context(&ctx_);
            return false;
        }

        frame_ = av_frame_alloc();
        if (frame_ == nullptr) {
            close();
            return false;
        }
        frame_->format = AV_PIX_FMT_YUV420P;
        frame_->width = config.width;
        frame_->height = config.height;
        if (av_frame_get_buffer(frame_, 32) < 0) {
            close();
            return false;
        }

        frame_index_ = 0;
        std::cerr << "[HEVC] encoder: libx265 " << config.width << "x" << config.height
                  << " @" << config.fps_num << "/" << config.fps_den << " fps"
                  << ", target " << (config.bitrate_target / 1000) << " kbps"
                  << ", max " << (ctx_->rc_max_rate / 1000) << " kbps"
                  << ", GOP " << ctx_->gop_size
                  << ", bframes 0, low-latency " << (config.low_latency ? "on" : "off")
                  << "\n";
        return true;
    }

    EncoderResult encode(const uint8_t* raw_frame, size_t frame_size) override {
        EncoderResult result;
        const size_t expected =
            static_cast<size_t>(config_.width) * config_.height * 3 / 2;
        if (ctx_ == nullptr || frame_ == nullptr || raw_frame == nullptr ||
            frame_size < expected) {
            return result;
        }

        if (av_frame_make_writable(frame_) < 0) return result;

        const int w = config_.width;
        const int h = config_.height;
        const uint8_t* src = raw_frame;
        for (int plane = 0; plane < 3; ++plane) {
            const int plane_w = (plane == 0) ? w : w / 2;
            const int plane_h = (plane == 0) ? h : h / 2;
            for (int y = 0; y < plane_h; ++y) {
                std::memcpy(frame_->data[plane] + static_cast<ptrdiff_t>(y) * frame_->linesize[plane],
                            src + static_cast<size_t>(y) * plane_w,
                            static_cast<size_t>(plane_w));
            }
            src += static_cast<size_t>(plane_w) * plane_h;
        }

        frame_->pts = frame_index_++;

        const int64_t start = now_ms();
        if (avcodec_send_frame(ctx_, frame_) < 0) {
            return result;
        }

        AVPacket* packet = av_packet_alloc();
        if (packet == nullptr) return result;

        int ret = avcodec_receive_packet(ctx_, packet);
        if (ret == 0) {
            result.bitstream.assign(packet->data, packet->data + packet->size);
            result.success = true;
            result.encode_latency_ms = now_ms() - start;
            const NalInfo info = scan_annexb(result.bitstream.data(), result.bitstream.size());
            result.has_vps = info.has_vps;
            result.has_sps = info.has_sps;
            result.has_pps = info.has_pps;
            result.metadata.is_keyframe = info.has_idr;
            result.metadata.timestamp = packet->pts;
        } else if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF) {
            std::cerr << "[HEVC] encode error: " << ret << "\n";
        }
        av_packet_free(&packet);
        return result;
    }

    DecoderResult decode(const uint8_t*, size_t) override { return {}; }

    void reset() override {
        if (ctx_ != nullptr) avcodec_flush_buffers(ctx_);
    }

    CodecCapabilities getCapabilities() const override {
        CodecCapabilities caps{};
        caps.hardware_acceleration = false;
        caps.main_profile_supported = true;
        caps.high_profile_supported = false;
        caps.low_latency_mode = true;
        caps.b_frame_supported = false;
        caps.max_width = 8192;
        caps.max_height = 4320;
        caps.max_fps = 120;
        caps.min_gop_size = 1;
        caps.max_gop_size = 600;
        return caps;
    }

    std::string getName() const override { return "HEVC/libx265 (FFmpeg)"; }

private:
    void close() {
        if (frame_ != nullptr) av_frame_free(&frame_);
        if (ctx_ != nullptr) avcodec_free_context(&ctx_);
    }

    CodecConfig config_{};
    AVCodecContext* ctx_ = nullptr;
    AVFrame* frame_ = nullptr;
    int64_t frame_index_ = 0;
};

// ============================================================================
// HevcDecoder - FFmpeg native HEVC decoder
// ============================================================================
class HevcDecoder : public ICodec {
public:
    HevcDecoder() = default;
    ~HevcDecoder() override { close(); }

    CodecType getType() const override { return CodecType::HEVC; }

    bool configure(const CodecConfig& config) override {
        close();
        config_ = config;

        const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
        if (codec == nullptr) {
            std::cerr << "[HEVC] HEVC decoder not available in this FFmpeg build\n";
            return false;
        }
        ctx_ = avcodec_alloc_context3(codec);
        if (ctx_ == nullptr) return false;

        ctx_->thread_count = 1;  // lowest latency
        ctx_->flags |= AV_CODEC_FLAG_LOW_DELAY;
        ctx_->flags2 |= AV_CODEC_FLAG2_FAST;

        if (avcodec_open2(ctx_, codec, nullptr) < 0) {
            std::cerr << "[HEVC] could not open HEVC decoder\n";
            avcodec_free_context(&ctx_);
            return false;
        }
        pts_ = 0;
        std::cerr << "[HEVC] decoder: " << codec->name << " (software, low latency)\n";
        return true;
    }

    EncoderResult encode(const uint8_t*, size_t) override { return {}; }

    DecoderResult decode(const uint8_t* bitstream, size_t bitstream_size) override {
        DecoderResult result;
        if (ctx_ == nullptr || bitstream == nullptr || bitstream_size == 0) return result;

        AVPacket* packet = av_packet_alloc();
        AVFrame* frame = av_frame_alloc();
        if (packet == nullptr || frame == nullptr) {
            av_packet_free(&packet);
            av_frame_free(&frame);
            return result;
        }
        av_new_packet(packet, static_cast<int>(bitstream_size));
        std::memcpy(packet->data, bitstream, bitstream_size);
        packet->pts = pts_++;

        const int64_t start = now_ms();
        int ret = avcodec_send_packet(ctx_, packet);
        av_packet_free(&packet);
        if (ret < 0) {
            // Corrupt or truncated access unit: drop reference state so the
            // stream can recover at the next keyframe.
            avcodec_flush_buffers(ctx_);
            av_frame_free(&frame);
            return result;
        }

        ret = avcodec_receive_frame(ctx_, frame);
        if (ret == 0) {
            result.width = frame->width;
            result.height = frame->height;
            result.format = PixelFormat::I420;
            result.decode_latency_ms = now_ms() - start;
            const int w = frame->width;
            const int h = frame->height;
            result.frame_data.resize(static_cast<size_t>(w) * h * 3 / 2);
            uint8_t* dst = result.frame_data.data();
            for (int plane = 0; plane < 3; ++plane) {
                const int plane_w = (plane == 0) ? w : w / 2;
                const int plane_h = (plane == 0) ? h : h / 2;
                for (int y = 0; y < plane_h; ++y) {
                    std::memcpy(dst + static_cast<size_t>(y) * plane_w,
                                frame->data[plane] + static_cast<ptrdiff_t>(y) * frame->linesize[plane],
                                static_cast<size_t>(plane_w));
                }
                dst += static_cast<size_t>(plane_w) * plane_h;
            }
            result.success = true;
            result.is_keyframe = (frame->pict_type == AV_PICTURE_TYPE_I);
            av_frame_free(&frame);
            return result;
        }

        av_frame_free(&frame);
        return result;  // EAGAIN: no output for this packet yet
    }

    void reset() override {
        if (ctx_ != nullptr) avcodec_flush_buffers(ctx_);
    }

    CodecCapabilities getCapabilities() const override {
        CodecCapabilities caps{};
        caps.main_profile_supported = true;
        caps.main10_profile_supported = true;
        caps.low_latency_mode = true;
        caps.max_width = 8192;
        caps.max_height = 4320;
        caps.max_fps = 120;
        return caps;
    }

    std::string getName() const override { return "HEVC decoder (FFmpeg)"; }

private:
    void close() {
        if (ctx_ != nullptr) avcodec_free_context(&ctx_);
    }

    CodecConfig config_{};
    AVCodecContext* ctx_ = nullptr;
    int64_t pts_ = 0;
};

// ============================================================================
// Factory
// ============================================================================

namespace Hevc {

std::unique_ptr<ICodec> createEncoder(const CodecConfig& config) {
    auto encoder = std::make_unique<HevcEncoder>();
    if (!encoder->configure(config)) return nullptr;
    return encoder;
}

std::unique_ptr<ICodec> createDecoder(const CodecConfig& config) {
    auto decoder = std::make_unique<HevcDecoder>();
    if (!decoder->configure(config)) return nullptr;
    return decoder;
}

bool hasHardwareEncoder() { return false; }

bool hasHardwareDecoder() { return false; }

CodecType getPreferredEncoder() { return CodecType::HEVC; }

CodecType getPreferredDecoder() { return CodecType::HEVC; }

}  // namespace Hevc

std::unique_ptr<ICodec> createCodec(CodecType type) {
    if (type != CodecType::HEVC) return nullptr;
    CodecConfig config{};
    return Hevc::createEncoder(config);
}

}  // namespace ON::Codec

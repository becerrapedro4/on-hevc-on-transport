#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "capture_source.h"

namespace on {

// A source of I420 frames for the sender pipeline.
class FrameSource {
public:
    virtual ~FrameSource() = default;
    virtual bool open(std::string* error) = 0;
    virtual bool read(std::vector<uint8_t>& i420, int64_t* timestamp_ms) = 0;
    virtual void close() = 0;
    virtual const char* kind() const = 0;
};

// In-process test pattern (colour bars plus real motion), paced at the
// requested frame rate. moving=false produces a static frame.
class PatternFrameSource : public FrameSource {
public:
    PatternFrameSource(int width, int height, int fps, bool moving = true);
    ~PatternFrameSource() override;
    PatternFrameSource(const PatternFrameSource&) = delete;
    PatternFrameSource& operator=(const PatternFrameSource&) = delete;

    bool open(std::string* error) override;
    bool read(std::vector<uint8_t>& i420, int64_t* timestamp_ms) override;
    void close() override;
    const char* kind() const override { return "pattern"; }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    int width_;
    int height_;
    int fps_;
    bool moving_;
    int64_t next_us_ = 0;
    uint64_t index_ = 0;
};

// Screen, window or camera capture (FFmpeg libavdevice).
class CaptureFrameSource : public FrameSource {
public:
    CaptureFrameSource(std::string spec, int width, int height, int fps);
    ~CaptureFrameSource() override;
    CaptureFrameSource(const CaptureFrameSource&) = delete;
    CaptureFrameSource& operator=(const CaptureFrameSource&) = delete;

    bool open(std::string* error) override;
    bool read(std::vector<uint8_t>& i420, int64_t* timestamp_ms) override;
    void close() override;
    const char* kind() const override { return "capture"; }

private:
    std::string spec_;
    int width_;
    int height_;
    int fps_;
    std::unique_ptr<CaptureSource> capture_;
};

struct SenderOptions {
    // LAN broadcast by default: every receiver on the network gets the stream
    // without configuring the sender with a specific IP address.
    std::string remote_ip = "255.255.255.255";
    int port = 5000;
    int local_port = 0;
    int width = 1920;
    int height = 1080;
    int fps = 60;
    int bitrate = 8000000;
    int gop = 60;
    int stream_id = 1;
    int frames = 0;      // 0 = unlimited
    int duration_s = 0;  // 0 = unlimited
    int stats_ms = 1000;
    std::string preset = "ultrafast";
    int loss_pct = 0;     // Fase 1A: injected packet loss for testing (0..100)
    bool fec_enabled = true; // Fase 1A: XOR FEC, 1 parity per up-to-8 fragments
    bool congestion_enabled = true; // Fase 1B: AIMD congestion control + adaptive bitrate
    // Fase 1C: DTLS-SRTP on the media path. peer_fingerprint is the SHA-256
    // fingerprint of the receiver certificate, pinned before any SRTP key is
    // exported. cert_file/key_file are the sender identity in PEM form (empty =
    // throw-away certificate). Secure mode requires a unicast remote.
    bool secure = false;
    std::string peer_fingerprint;
    std::string cert_file;
    std::string key_file;
    std::string srtp_profile = "SRTP_AES128_CM_SHA1_80";
};

// Runs capture -> HEVC encode -> ON fragmentation -> UDP until the source ends,
// the frame/duration limit is reached or the process is interrupted.
// Returns 0 on success, 1 on setup failure, 2 when the frame source failed.
int run_sender(const SenderOptions& options, FrameSource& source, const char* app_name);

}  // namespace on

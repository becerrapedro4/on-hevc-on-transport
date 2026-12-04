#include "sender_pipeline.h"

#include "hevc_codec.h"
#include "metrics.h"
#include "on_udp.h"
#include "secure_channel.h"
#include "test_pattern.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace on {

namespace {

std::atomic<bool> g_stop{false};

void handle_signal(int) { g_stop = true; }

struct CapturedFrame {
    std::vector<uint8_t> data;
    int64_t capture_ms = 0;
};

// Fase 1A: bounded sender buffer of the last 32 frames, used for NACK
// retransmission. Never grows beyond 32 entries.
struct SentFrame {
    uint32_t frame_id = 0;
    std::vector<uint8_t> bitstream;
    uint32_t timestamp = 0;
    bool keyframe = false;
    int64_t sent_ms = 0;
};

// Bounded capture queue: keeps the newest frames and drops older ones when the
// encoder cannot keep up (deterministic latency, no unbounded growth).
class FrameQueue {
public:
    void push(CapturedFrame&& frame) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.size() >= 2) {
            queue_.pop_front();
            ++dropped_;
        }
        queue_.push_back(std::move(frame));
        cv_.notify_one();
    }

    bool pop(CapturedFrame& out) {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!cv_.wait_for(lock, std::chrono::milliseconds(200),
                          [this] { return !queue_.empty() || !capturing_; })) {
            return false;
        }
        if (queue_.empty()) return false;
        out = std::move(queue_.front());
        queue_.pop_front();
        return true;
    }

    void finish() {
        std::lock_guard<std::mutex> lock(mutex_);
        capturing_ = false;
        cv_.notify_all();
    }

    uint64_t dropped() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return dropped_;
    }

private:
    std::deque<CapturedFrame> queue_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool capturing_ = true;
    uint64_t dropped_ = 0;
};

struct PingEntry {
    uint32_t seq = 0;
    int64_t sent_ms = 0;
    bool valid = false;
};

int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}  // namespace

// ---------------------------------------------------------------------------
// PatternFrameSource
// ---------------------------------------------------------------------------

struct PatternFrameSource::Impl {
    Impl(int width, int height) : pattern(width, height) {}
    TestPatternSource pattern;
};

PatternFrameSource::PatternFrameSource(int width, int height, int fps, bool moving)
    : width_(width), height_(height), fps_(fps), moving_(moving) {}

PatternFrameSource::~PatternFrameSource() { close(); }

bool PatternFrameSource::open(std::string*) {
    close();
    impl_ = new Impl(width_, height_);
    return true;
}

bool PatternFrameSource::read(std::vector<uint8_t>& i420, int64_t* timestamp_ms) {
    if (impl_ == nullptr) return false;

    const int64_t frame_interval_us = 1000000LL / (fps_ > 0 ? fps_ : 30);
    const int64_t now = now_us();
    if (next_us_ == 0) next_us_ = now;
    if (now < next_us_) {
        std::this_thread::sleep_for(std::chrono::microseconds(next_us_ - now));
    }
    next_us_ += frame_interval_us;

    const uint64_t index = moving_ ? index_ : 0;
    impl_->pattern.generate(index, i420);
    ++index_;

    if (timestamp_ms != nullptr) *timestamp_ms = steady_ms();
    return true;
}

void PatternFrameSource::close() {
    delete impl_;
    impl_ = nullptr;
    next_us_ = 0;
    index_ = 0;
}

// ---------------------------------------------------------------------------
// CaptureFrameSource
// ---------------------------------------------------------------------------

CaptureFrameSource::CaptureFrameSource(std::string spec, int width, int height, int fps)
    : spec_(std::move(spec)), width_(width), height_(height), fps_(fps) {}

CaptureFrameSource::~CaptureFrameSource() { close(); }

bool CaptureFrameSource::open(std::string* error) {
    close();
    capture_ = std::make_unique<CaptureSource>();
    if (!capture_->open(spec_, width_, height_, fps_, error)) {
        capture_.reset();
        return false;
    }
    return true;
}

bool CaptureFrameSource::read(std::vector<uint8_t>& i420, int64_t* timestamp_ms) {
    if (!capture_) return false;
    return capture_->read(i420, timestamp_ms);
}

void CaptureFrameSource::close() {
    if (capture_) capture_->close();
    capture_.reset();
}

// ---------------------------------------------------------------------------
// run_sender
// ---------------------------------------------------------------------------

int run_sender(const SenderOptions& options, FrameSource& source, const char* app_name) {
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);
#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);
#endif

    std::printf("=== %s ===\n", app_name);
    std::printf("source.............. %s\n", source.kind());
    std::printf("remote.............. %s:%d\n", options.remote_ip.c_str(), options.port);
    std::printf("video............... %dx%d @ %d fps, GOP %d\n", options.width,
                options.height, options.fps, options.gop);
    std::printf(
        "encoder............. libx265, preset %s, target %.2f Mbps (CBR/vbv), "
        "no B-frames\n",
        options.preset.c_str(), options.bitrate / 1e6);
    std::printf("fragmentation....... ON DATA packets, fragment header %zu B, chunk %zu B\n",
                kFragmentHeaderSize, kMaxChunk);

    ON::Codec::CodecConfig codec_config;
    codec_config.type = ON::Codec::CodecType::HEVC;
    codec_config.width = options.width;
    codec_config.height = options.height;
    codec_config.fps_num = options.fps;
    codec_config.fps_den = 1;
    codec_config.bitrate_target = options.bitrate;
    codec_config.bitrate_max = options.bitrate;
    codec_config.gop_size = options.gop;
    codec_config.low_latency = true;
    codec_config.preset = options.preset;

    auto encoder = ON::Codec::Hevc::createEncoder(codec_config);
    if (!encoder) {
        std::fprintf(stderr, "failed to create the HEVC encoder\n");
        return 1;
    }

    UdpEndpoint endpoint;
    std::string error;
    if (!endpoint.open(static_cast<uint16_t>(options.local_port), &error)) {
        std::fprintf(stderr, "transport: %s\n", error.c_str());
        return 1;
    }
    if (!endpoint.set_remote(options.remote_ip, static_cast<uint16_t>(options.port),
                             &error)) {
        std::fprintf(stderr, "transport: %s\n", error.c_str());
        return 1;
    }
    std::printf("ON transport........ UDP local port %u -> %s:%d (LAN profile)\n",
                endpoint.local_port(), options.remote_ip.c_str(), options.port);

    // Fase 1C: DTLS-SRTP with a pinned peer certificate. The handshake runs
    // before capture starts, so every media datagram is already protected.
    SecureChannel secure;
    if (options.secure) {
        secure.enable();
        secure.setIdentity(options.cert_file, options.key_file);
        secure.setPeerFingerprint(options.peer_fingerprint);
        if (!options.srtp_profile.empty()) {
            secure.setProtectionProfiles({options.srtp_profile});
        }
        if (!secure.beginClient(endpoint, options.remote_ip,
                                static_cast<uint16_t>(options.port), &error)) {
            std::fprintf(stderr, "dtls-srtp: %s\n", error.c_str());
            return 1;
        }
        std::printf("dtls-srtp........... identity %s\n",
                    secure.localFingerprint().c_str());
        std::printf("dtls-srtp........... pinned peer %s\n",
                    options.peer_fingerprint.c_str());
        std::fflush(stdout);
        if (!secure.handshake(10000, &error)) {
            std::fprintf(stderr, "dtls-srtp handshake failed: %s\n", error.c_str());
            return 1;
        }
        std::printf("dtls-srtp........... handshake complete, peer %s\n",
                    secure.peerFingerprint().c_str());
    }
    std::fflush(stdout);

    FrameQueue queue;
    const int64_t start_ms = steady_ms();

    std::atomic<uint64_t> captured{0};
    std::atomic<bool> capture_failed{false};

    // ---- capture thread -----------------------------------------------------
    std::thread capture_thread([&] {
        std::string open_error;
        if (!source.open(&open_error)) {
            std::fprintf(stderr, "[capture] %s\n", open_error.c_str());
            capture_failed = true;
            queue.finish();
            return;
        }
        std::vector<uint8_t> frame_data;
        int64_t timestamp = 0;
        while (!g_stop) {
            if (!source.read(frame_data, &timestamp)) {
                std::fprintf(stderr, "[capture] source stopped\n");
                break;
            }
            CapturedFrame frame;
            frame.data = frame_data;
            frame.capture_ms = steady_ms() - start_ms;
            queue.push(std::move(frame));
            captured.fetch_add(1);
            if (options.frames > 0 && captured.load() >= static_cast<uint64_t>(options.frames)) {
                break;
            }
        }
        source.close();
        queue.finish();
    });

    // ---- encode + send loop -------------------------------------------------
    RateMeter encode_rate;
    EmaMeter encode_latency;
    EmaMeter rtt;

    // Fase 1B: congestion control + adaptive bitrate (AIMD over RTT/loss)
    std::atomic<uint32_t> feedback_loss_x1000{0}; // receiver-reported loss * 1000
    std::atomic<uint64_t> nacks_received{0};
    double target_bitrate = static_cast<double>(options.bitrate);
    double min_bitrate = static_cast<double>(options.bitrate) / 4.0;
    double max_bitrate = static_cast<double>(options.bitrate);
    double baseline_rtt_ms = 0.0;
    bool have_baseline = false;
    int stable_intervals = 0;
    uint64_t last_nacks = 0;
    double pending_bitrate = 0.0; // Fase 1B: bitrate-based reconfiguration target

    uint64_t frames_encoded = 0;
    uint64_t frames_skipped = 0;
    uint64_t fragments_sent = 0;
    uint64_t bytes_sent = 0;
    uint64_t keyframes = 0;
    bool printed_headers = false;
    uint32_t frame_id = 0;
    std::atomic<uint32_t> seq_num{0}; // Fase 1A review F1: avoid data race (encode + control threads)
    std::srand(static_cast<unsigned>(steady_ms()));

    std::deque<SentFrame> sent_frames; // bounded: max 32
    std::mutex sent_mutex;
    uint32_t ping_seq = 0;
    int64_t last_ping_ms = 0;
    int64_t last_stats_ms = steady_ms();
    int64_t last_bytes = 0;
    uint64_t last_captured = 0;
    PingEntry pings[64];
    std::memset(pings, 0, sizeof(pings));
    std::mutex control_mutex;

    encode_rate.reset(steady_ms());

    auto send_ping = [&] {
        Header header;
        header.type = PacketType::Heartbeat;
        header.stream_id = static_cast<uint16_t>(options.stream_id);
        header.seq_num = ping_seq;
        header.timestamp = static_cast<uint32_t>(steady_ms());
        const uint8_t kind = kHeartbeatRequest;
        {
            std::lock_guard<std::mutex> lock(control_mutex);
            PingEntry& entry = pings[ping_seq % 64];
            entry.seq = ping_seq;
            entry.sent_ms = steady_ms();
            entry.valid = true;
        }
        secure.send(endpoint, header, &kind, 1);
        ++ping_seq;
    };

    // Control thread: answers heartbeats and matches replies as soon as they
    // arrive, so the RTT measurement is not delayed by encoding.
    std::thread control_thread([&] {
        while (!g_stop) {
            Packet packet;
            // Fase 1C: the peer's replies are SRTP-protected too, so the control
            // thread has to read through the channel as well.
            const int status = secure.receive(endpoint, packet, 100);
            if (status != 1) continue;
            if (packet.header.type == PacketType::Nack) {
                nacks_received.fetch_add(1);
                // Fase 1A: retransmit the requested frame if still buffered.
                uint32_t wanted = packet.header.frame_id;
                SentFrame sf{};
                bool found = false;
                {
                    std::lock_guard<std::mutex> lock(sent_mutex);
                    for (const auto& e : sent_frames) {
                        if (e.frame_id == wanted) { sf = e; found = true; break; }
                    }
                }
                if (found && !sf.bitstream.empty()) {
                    const size_t total = sf.bitstream.size();
                    const size_t count = (total + kMaxChunk - 1) / kMaxChunk;
                    for (size_t i = 0; i < count; ++i) {
                        const size_t offset = i * kMaxChunk;
                        const size_t chunk = std::min(kMaxChunk, total - offset);
                        on::FragmentHeader frag;
                        frag.index = static_cast<uint16_t>(i);
                        frag.count = static_cast<uint16_t>(count);
                        frag.frame_size = static_cast<uint32_t>(total);
                        frag.flags = sf.keyframe ? kFragFlagKeyframe : 0;
                        auto frag_bytes = serialize_fragment_header(frag);
                        std::vector<uint8_t> payload(kFragmentHeaderSize + chunk);
                        std::memcpy(payload.data(), frag_bytes.data(), kFragmentHeaderSize);
                        std::memcpy(payload.data() + kFragmentHeaderSize,
                                    sf.bitstream.data() + offset, chunk);
                        on::Header header;
                        header.type = PacketType::Data;
                        header.stream_id = static_cast<uint16_t>(options.stream_id);
                        header.frame_id = sf.frame_id & 0xFFFFFF;
                        header.seq_num = seq_num++;
                        header.timestamp = sf.timestamp;
                        header.payload_len = static_cast<uint16_t>(payload.size());
                        secure.send(endpoint, header, payload.data(), payload.size());
                    }
                }
                continue;
            }
            if (packet.header.type != PacketType::Heartbeat) continue;
            if (packet.payload.size() < 1) continue;
            if (packet.payload[0] == kHeartbeatReply) {
                std::lock_guard<std::mutex> lock(control_mutex);
                PingEntry& entry = pings[packet.header.seq_num % 64];
                if (entry.valid && entry.seq == packet.header.seq_num) {
                    rtt.add(static_cast<double>(steady_ms() - entry.sent_ms));
                    entry.valid = false;
                }
                // Fase 1B: parse receiver-reported loss (payload: kind + uint32 loss*1000)
                if (packet.payload.size() >= 5) {
                    uint32_t loss_x1000 = 0;
                    std::memcpy(&loss_x1000, packet.payload.data() + 1, 4);
                    feedback_loss_x1000.store(loss_x1000);
                }
            } else if (packet.payload[0] == kHeartbeatRequest) {
                Header reply = packet.header;
                const uint8_t kind = kHeartbeatReply;
                secure.sendToPeer(endpoint, reply, &kind, 1);
            }
        }
    });

    CapturedFrame frame;
    while (!g_stop) {
        if (options.duration_s > 0 &&
            steady_ms() - start_ms >= static_cast<int64_t>(options.duration_s) * 1000) {
            break;
        }

        const int64_t now = steady_ms();
        if (now - last_ping_ms >= 500) {
            send_ping();
            last_ping_ms = now;
        }
        if (!queue.pop(frame)) break;

        // Fase 1B: bitrate-based reconfiguration on target change.
        if (options.congestion_enabled && pending_bitrate > 0.0) {
            double new_br = pending_bitrate;
            pending_bitrate = 0.0;
            ON::Codec::CodecConfig new_config = codec_config;
            new_config.bitrate_target = static_cast<int>(new_br);
            new_config.bitrate_max = static_cast<int>(new_br);
            auto new_encoder = ON::Codec::Hevc::createEncoder(new_config);
            if (new_encoder) {
                encoder = std::move(new_encoder);
                codec_config = new_config;
                std::printf("[CC] reconfigured encoder: %d kbps\n",
                            static_cast<int>(new_br / 1000));
                std::fflush(stdout);
            }
        }

        auto result = encoder->encode(frame.data.data(), frame.data.size());
        if (!result.success) {
            ++frames_skipped;
        } else {
            ++frames_encoded;
            if (result.metadata.is_keyframe) {
                ++keyframes;
                if (!printed_headers && result.has_vps && result.has_sps && result.has_pps) {
                    std::printf("[encoder] keyframe with VPS/SPS/PPS in-band "
                                "(nal types 32/33/34) at frame %u\n",
                                frame_id);
                    printed_headers = true;
                }
            }

            encode_rate.add();
            encode_latency.add(static_cast<double>(result.encode_latency_ms));
            bytes_sent += result.bitstream.size();

            const size_t total = result.bitstream.size();
            const size_t count = (total + kMaxChunk - 1) / kMaxChunk;

            // Fase 1A: FEC grouping (up to 8 fragments per parity)
            std::vector<std::vector<uint8_t>> fec_group;
            uint8_t fec_group_number = 0;
            bool fec_group_started = false;

            for (size_t i = 0; i < count; ++i) {
                const size_t offset = i * kMaxChunk;
                const size_t chunk = std::min(kMaxChunk, total - offset);

                FragmentHeader frag;
                frag.index = static_cast<uint16_t>(i);
                frag.count = static_cast<uint16_t>(count);
                frag.frame_size = static_cast<uint32_t>(total);
                frag.flags = result.metadata.is_keyframe ? kFragFlagKeyframe : 0;

                auto frag_bytes = serialize_fragment_header(frag);
                std::vector<uint8_t> payload(kFragmentHeaderSize + chunk);
                std::memcpy(payload.data(), frag_bytes.data(), kFragmentHeaderSize);
                std::memcpy(payload.data() + kFragmentHeaderSize,
                            result.bitstream.data() + offset, chunk);

                Header header;
                header.type = PacketType::Data;
                header.stream_id = static_cast<uint16_t>(options.stream_id);
                header.frame_id = frame_id & 0xFFFFFF;
                header.seq_num = seq_num; // capture before increment
                header.timestamp = static_cast<uint32_t>(frame.capture_ms);
                header.payload_len = static_cast<uint16_t>(payload.size());

                // Fase 1A: injected packet loss for testing
                bool drop = (options.loss_pct > 0) &&
                            ((std::rand() % 100) < options.loss_pct);
                if (!drop) {
                    if (!secure.send(endpoint, header, payload.data(), payload.size())) {
                        std::fprintf(stderr, "[sender] sendto failed\n");
                    }
                }
                ++seq_num;
                ++fragments_sent;

                // Accumulate for FEC parity
                if (options.fec_enabled) {
                    if (!fec_group_started) {
                        fec_group_started = true;
                    }
                    std::vector<uint8_t> chunk_copy(chunk);
                    std::memcpy(chunk_copy.data(), result.bitstream.data() + offset, chunk);
                    chunk_copy.resize(kMaxChunk, 0);
                    fec_group.push_back(chunk_copy);
                    if (fec_group.size() >= 8) {
                        // send parity
                        std::vector<uint8_t> parity(kMaxChunk, 0);
                        for (const auto& c : fec_group)
                            for (size_t b = 0; b < kMaxChunk; ++b) parity[b] ^= c[b];
                        Header fec_header;
                        fec_header.type = PacketType::Fec;
                        fec_header.stream_id = static_cast<uint16_t>(options.stream_id);
                        fec_header.frame_id = frame_id & 0xFFFFFF;
                        fec_header.seq_num = seq_num++;
                        fec_header.timestamp = 0;
                        fec_header.payload_len = static_cast<uint16_t>(2 + kMaxChunk);
                        std::vector<uint8_t> fec_payload(2 + kMaxChunk);
                        fec_payload[0] = fec_group_number++;
                        fec_payload[1] = static_cast<uint8_t>(fec_group.size());
                        std::memcpy(fec_payload.data() + 2, parity.data(), kMaxChunk);
                        secure.send(endpoint, fec_header, fec_payload.data(),
                                    fec_payload.size());
                        fec_group.clear();
                        fec_group_started = false;
                    }
                }
            }
            // flush partial FEC group
            if (options.fec_enabled && !fec_group.empty()) {
                std::vector<uint8_t> parity(kMaxChunk, 0);
                for (const auto& c : fec_group)
                    for (size_t b = 0; b < kMaxChunk; ++b) parity[b] ^= c[b];
                Header fec_header;
                fec_header.type = PacketType::Fec;
                fec_header.stream_id = static_cast<uint16_t>(options.stream_id);
                fec_header.frame_id = frame_id & 0xFFFFFF;
                fec_header.seq_num = seq_num++;
                fec_header.timestamp = 0;
                fec_header.payload_len = static_cast<uint16_t>(2 + kMaxChunk);
                std::vector<uint8_t> fec_payload(2 + kMaxChunk);
                fec_payload[0] = fec_group_number;
                fec_payload[1] = static_cast<uint8_t>(fec_group.size());
                std::memcpy(fec_payload.data() + 2, parity.data(), kMaxChunk);
                secure.send(endpoint, fec_header, fec_payload.data(), fec_payload.size());
                fec_group.clear();
            }

            // store in bounded sender buffer
            {
                std::lock_guard<std::mutex> lock(sent_mutex);
                SentFrame sf;
                sf.frame_id = frame_id & 0xFFFFFF;
                sf.bitstream = result.bitstream;
                sf.timestamp = static_cast<uint32_t>(frame.capture_ms);
                sf.keyframe = result.metadata.is_keyframe;
                sf.sent_ms = steady_ms();
                sent_frames.push_back(sf);
                while (sent_frames.size() > 32) sent_frames.pop_front();
            }

            frame_id = (frame_id + 1) & 0xFFFFFF;
        }

        if (steady_ms() - last_stats_ms >= options.stats_ms) {
            const int64_t stamp = steady_ms();
            // Fase 1B: congestion evaluation (AIMD)
            double rtt_now = 0.0;
            {
                std::lock_guard<std::mutex> lock(control_mutex);
                rtt_now = rtt.value();
            }
            if (options.congestion_enabled) {
            if (!have_baseline || rtt_now < baseline_rtt_ms) {
                baseline_rtt_ms = (rtt_now > 0) ? rtt_now : baseline_rtt_ms;
                have_baseline = (rtt_now > 0);
            }
            const double loss = feedback_loss_x1000.load() / 1000.0;
            const uint64_t nacks_now = nacks_received.load();
            const uint64_t nacks_delta = nacks_now - last_nacks;
            last_nacks = nacks_now;
            bool congested = (loss > 0.05) || (nacks_delta > 2) ||
                             (have_baseline && rtt_now > baseline_rtt_ms * 2.0);
            if (congested) {
                target_bitrate *= 0.8;
                if (target_bitrate < min_bitrate) target_bitrate = min_bitrate;
                stable_intervals = 0;
            } else {
                ++stable_intervals;
                if (stable_intervals >= 2) {
                    target_bitrate *= 1.1;
                    if (target_bitrate > max_bitrate) target_bitrate = max_bitrate;
                    stable_intervals = 0;
                }
            }
            // Fase 1B: trigger encoder reconfigure when target changed enough
            if (std::fabs(target_bitrate - static_cast<double>(codec_config.bitrate_target)) /
                    static_cast<double>(codec_config.bitrate_target) > 0.15) {
                pending_bitrate = target_bitrate;
            }
            }
            (void)rtt_now;
            const double encode_fps = encode_rate.tick(stamp);
            const double bitrate = static_cast<double>(bytes_sent - last_bytes) * 8.0 *
                                   1000.0 / static_cast<double>(stamp - last_stats_ms);
            const double captured_fps = static_cast<double>(captured.load() - last_captured) *
                                        1000.0 / static_cast<double>(stamp - last_stats_ms);
            std::printf(
                "[TX] cap %s fps | enc %s fps | %s Mbps | enc %s ms | rtt %s ms "
                "| frames %llu | frags %llu | enc-drop %llu | cap-drop %llu\n",
                on::fmt_double(captured_fps, 1).c_str(),
                on::fmt_double(encode_fps, 1).c_str(),
                on::fmt_double(bitrate / 1e6, 2).c_str(),
                on::fmt_double(encode_latency.value(), 1).c_str(),
                on::fmt_double(rtt_now, 2).c_str(),
                static_cast<unsigned long long>(frames_encoded),
                static_cast<unsigned long long>(fragments_sent),
                static_cast<unsigned long long>(frames_skipped),
                static_cast<unsigned long long>(queue.dropped()));
            if (options.congestion_enabled) {
                std::printf("[CC] target %s Mbps | pending %s\n",
                            on::fmt_double(target_bitrate / 1e6, 2).c_str(),
                            pending_bitrate > 0 ? "yes" : "no");
            }
            std::fflush(stdout);
            last_stats_ms = stamp;
            last_bytes = bytes_sent;
            last_captured = captured.load();
        }
    }

    g_stop = true;
    queue.finish();
    if (capture_thread.joinable()) capture_thread.join();
    if (control_thread.joinable()) control_thread.join();

    const double elapsed_s = static_cast<double>(steady_ms() - start_ms) / 1000.0;
    std::printf("\n=== %s summary ===\n", app_name);
    std::printf("elapsed............... %s s\n", fmt_double(elapsed_s, 3).c_str());
    std::printf("frames captured....... %llu\n",
                static_cast<unsigned long long>(captured.load()));
    std::printf("frames encoded........ %llu\n",
                static_cast<unsigned long long>(frames_encoded));
    std::printf("frames without packet. %llu\n",
                static_cast<unsigned long long>(frames_skipped));
    std::printf("keyframes............. %llu\n",
                static_cast<unsigned long long>(keyframes));
    std::printf("HEVC bytes sent....... %llu (%s MiB)\n",
                static_cast<unsigned long long>(bytes_sent),
                fmt_double(bytes_sent / 1048576.0, 3).c_str());
    std::printf("ON fragments sent..... %llu\n",
                static_cast<unsigned long long>(fragments_sent));
    std::printf("average bitrate....... %s Mbps\n",
                fmt_double(elapsed_s > 0 ? bytes_sent * 8.0 / elapsed_s / 1e6 : 0.0, 3).c_str());
    std::printf("encode latency (avg).. %s ms\n",
                fmt_double(encode_latency.value(), 2).c_str());
    std::printf("RTT (avg, %llu probes) %s ms\n",
                static_cast<unsigned long long>(rtt.samples()),
                fmt_double(rtt.value(), 3).c_str());
    std::printf("capture drops......... %llu\n",
                static_cast<unsigned long long>(queue.dropped()));
    std::printf("VPS/SPS/PPS........... %s\n",
                printed_headers ? "confirmed in-band" : "not observed");
    if (capture_failed) {
        std::printf("capture source........ FAILED (see message above)\n");
    }
    std::fflush(stdout);
    return capture_failed ? 2 : 0;
}

}  // namespace on

// ============================================================================
// ON HEVC Sender
// ============================================================================
// Capture (test pattern or camera) -> HEVC encode (libx265) -> ON fragmentation
// -> UDP. Prints capture/encode FPS, real bitrate, encode latency and RTT.
// ============================================================================

#include "camera_source.h"
#include "hevc_codec.h"
#include "metrics.h"
#include "on_udp.h"
#include "test_pattern.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

std::atomic<bool> g_stop{false};

void handle_signal(int) { g_stop = true; }

struct Options {
    std::string remote_ip = "127.0.0.1";
    int port = 5000;
    int local_port = 0;
    int width = 1920;
    int height = 1080;
    int fps = 60;
    int bitrate = 8000000;
    int gop = 60;
    int stream_id = 1;
    int frames = 0;       // 0 = unlimited
    int duration_s = 0;   // 0 = unlimited
    int stats_ms = 1000;
    std::string preset = "ultrafast";
    std::string camera;   // empty = test pattern
};

void print_usage(const char* argv0) {
    std::printf(
        "ON HEVC Sender\n"
        "Usage: %s [options]\n"
        "  --remote <ip>        receiver IPv4 address (default 127.0.0.1)\n"
        "  --port <n>           receiver UDP port (default 5000)\n"
        "  --local-port <n>     local UDP port (default ephemeral)\n"
        "  --width <n>          frame width (default 1920)\n"
        "  --height <n>         frame height (default 1080)\n"
        "  --fps <n>            capture/encode frame rate (default 60)\n"
        "  --bitrate <bps>      target bitrate (default 8000000 = 8 Mbps)\n"
        "  --gop <n>            keyframe interval in frames (default 60)\n"
        "  --stream-id <n>      ON stream id (default 1)\n"
        "  --frames <n>         stop after n captured frames (0 = unlimited)\n"
        "  --duration <s>       stop after s seconds (0 = unlimited)\n"
        "  --preset <name>      x265 preset (default ultrafast)\n"
        "  --camera <spec>      capture device: '/dev/video0' (V4L2) or\n"
        "                       'video=Integrated Camera' (DirectShow)\n"
        "  --stats-ms <n>       statistics interval (default 1000)\n"
        "  --help               show this help\n",
        argv0);
}

bool parse_args(int argc, char** argv, Options& opt) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing value for %s\n", name);
                return nullptr;
            }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            std::exit(0);
        } else if (arg == "--remote") {
            const char* v = next("--remote"); if (!v) return false; opt.remote_ip = v;
        } else if (arg == "--port") {
            const char* v = next("--port"); if (!v) return false; opt.port = std::atoi(v);
        } else if (arg == "--local-port") {
            const char* v = next("--local-port"); if (!v) return false; opt.local_port = std::atoi(v);
        } else if (arg == "--width") {
            const char* v = next("--width"); if (!v) return false; opt.width = std::atoi(v);
        } else if (arg == "--height") {
            const char* v = next("--height"); if (!v) return false; opt.height = std::atoi(v);
        } else if (arg == "--fps") {
            const char* v = next("--fps"); if (!v) return false; opt.fps = std::atoi(v);
        } else if (arg == "--bitrate") {
            const char* v = next("--bitrate"); if (!v) return false; opt.bitrate = std::atoi(v);
        } else if (arg == "--gop") {
            const char* v = next("--gop"); if (!v) return false; opt.gop = std::atoi(v);
        } else if (arg == "--stream-id") {
            const char* v = next("--stream-id"); if (!v) return false; opt.stream_id = std::atoi(v);
        } else if (arg == "--frames") {
            const char* v = next("--frames"); if (!v) return false; opt.frames = std::atoi(v);
        } else if (arg == "--duration") {
            const char* v = next("--duration"); if (!v) return false; opt.duration_s = std::atoi(v);
        } else if (arg == "--stats-ms") {
            const char* v = next("--stats-ms"); if (!v) return false; opt.stats_ms = std::atoi(v);
        } else if (arg == "--preset") {
            const char* v = next("--preset"); if (!v) return false; opt.preset = v;
        } else if (arg == "--camera") {
            const char* v = next("--camera"); if (!v) return false; opt.camera = v;
        } else {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            return false;
        }
    }
    if (opt.width < 64 || opt.height < 64 || opt.width % 2 || opt.height % 2) {
        std::fprintf(stderr, "width/height must be even and >= 64\n");
        return false;
    }
    if (opt.fps <= 0 || opt.fps > 240) {
        std::fprintf(stderr, "fps must be 1..240\n");
        return false;
    }
    return true;
}

struct CapturedFrame {
    std::vector<uint8_t> data;
    int64_t capture_ms = 0;
};

// Bounded capture queue: keeps the newest frame and drops older ones when the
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

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) {
        print_usage(argv[0]);
        return 1;
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);
#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);
#endif

    std::printf("=== ON HEVC Sender ===\n");
    std::printf("remote.............. %s:%d\n", opt.remote_ip.c_str(), opt.port);
    std::printf("video............... %dx%d @ %d fps, GOP %d\n",
                opt.width, opt.height, opt.fps, opt.gop);
    std::printf("encoder............. libx265, preset %s, target %.2f Mbps (CBR/vbv), no B-frames\n",
                opt.preset.c_str(), opt.bitrate / 1e6);
    std::printf("fragmentation....... ON DATA packets, fragment header %zu B, chunk %zu B\n",
                on::kFragmentHeaderSize, on::kMaxChunk);

    ON::Codec::CodecConfig codec_config;
    codec_config.type = ON::Codec::CodecType::HEVC;
    codec_config.width = opt.width;
    codec_config.height = opt.height;
    codec_config.fps_num = opt.fps;
    codec_config.fps_den = 1;
    codec_config.bitrate_target = opt.bitrate;
    codec_config.bitrate_max = opt.bitrate;
    codec_config.gop_size = opt.gop;
    codec_config.low_latency = true;
    codec_config.preset = opt.preset;

    auto encoder = ON::Codec::Hevc::createEncoder(codec_config);
    if (!encoder) {
        std::fprintf(stderr, "failed to create the HEVC encoder\n");
        return 1;
    }

    on::UdpEndpoint endpoint;
    std::string error;
    if (!endpoint.open(static_cast<uint16_t>(opt.local_port), &error)) {
        std::fprintf(stderr, "transport: %s\n", error.c_str());
        return 1;
    }
    if (!endpoint.set_remote(opt.remote_ip, static_cast<uint16_t>(opt.port), &error)) {
        std::fprintf(stderr, "transport: %s\n", error.c_str());
        return 1;
    }
    std::printf("ON transport........ UDP local port %u -> %s:%d (LAN profile)\n",
                endpoint.local_port(), opt.remote_ip.c_str(), opt.port);

    FrameQueue queue;
    const int64_t start_ms = on::steady_ms();

    std::atomic<uint64_t> captured{0};
    std::atomic<bool> capture_failed{false};

    // ---- capture thread -----------------------------------------------------
    std::thread capture_thread([&] {
        if (!opt.camera.empty()) {
            on::CameraSource camera;
            std::string cam_error;
            if (!camera.open(opt.camera, opt.width, opt.height, opt.fps, &cam_error)) {
                std::fprintf(stderr, "[capture] %s\n", cam_error.c_str());
                capture_failed = true;
                queue.finish();
                return;
            }
            std::vector<uint8_t> frame;
            while (!g_stop) {
                int64_t ts = 0;
                if (!camera.read(frame, &ts)) {
                    std::fprintf(stderr, "[capture] camera read failed\n");
                    break;
                }
                CapturedFrame captured_frame;
                captured_frame.data = frame;
                captured_frame.capture_ms = on::steady_ms() - start_ms;
                queue.push(std::move(captured_frame));
                captured.fetch_add(1);
                if (opt.frames > 0 && captured.load() >= static_cast<uint64_t>(opt.frames)) {
                    break;
                }
            }
            camera.close();
            queue.finish();
            return;
        }

        on::TestPatternSource pattern(opt.width, opt.height);
        const int64_t frame_interval_us = 1000000LL / opt.fps;
        int64_t next_us = 0;
        std::vector<uint8_t> buffer;
        buffer.reserve(pattern.frame_size());
        uint64_t index = 0;

        while (!g_stop) {
            const int64_t now_us =
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count();
            if (next_us == 0) next_us = now_us;
            if (now_us < next_us) {
                std::this_thread::sleep_for(std::chrono::microseconds(next_us - now_us));
            }
            next_us += frame_interval_us;

            pattern.generate(index, buffer);
            CapturedFrame frame;
            frame.data = buffer;
            frame.capture_ms = on::steady_ms() - start_ms;
            queue.push(std::move(frame));
            captured.fetch_add(1);
            ++index;

            if (opt.frames > 0 && captured.load() >= static_cast<uint64_t>(opt.frames)) {
                break;
            }
        }
        queue.finish();
    });

    // ---- encode + send loop -------------------------------------------------
    on::RateMeter encode_rate;
    on::EmaMeter encode_latency;
    on::EmaMeter rtt;

    uint64_t frames_encoded = 0;
    uint64_t frames_skipped = 0;   // encoder produced no packet
    uint64_t fragments_sent = 0;
    uint64_t bytes_sent = 0;
    uint64_t keyframes = 0;
    bool printed_headers = false;
    uint32_t frame_id = 0;
    uint32_t seq_num = 0;
    uint32_t ping_seq = 0;
    int64_t last_ping_ms = 0;
    int64_t last_stats_ms = on::steady_ms();
    int64_t last_bytes = 0;
    uint64_t last_captured = 0;
    PingEntry pings[64];
    std::memset(pings, 0, sizeof(pings));
    std::mutex control_mutex;

    encode_rate.reset(on::steady_ms());

    auto send_ping = [&] {
        on::Header header;
        header.type = on::PacketType::Heartbeat;
        header.stream_id = static_cast<uint16_t>(opt.stream_id);
        header.seq_num = ping_seq;
        header.timestamp = static_cast<uint32_t>(on::steady_ms());
        const uint8_t kind = on::kHeartbeatRequest;
        {
            std::lock_guard<std::mutex> lock(control_mutex);
            PingEntry& entry = pings[ping_seq % 64];
            entry.seq = ping_seq;
            entry.sent_ms = on::steady_ms();
            entry.valid = true;
        }
        endpoint.send(header, &kind, 1);
        ++ping_seq;
    };

    // Control thread: answers heartbeats and matches replies as soon as they
    // arrive, so the RTT measurement is not delayed by encoding.
    std::thread control_thread([&] {
        while (!g_stop) {
            on::Packet packet;
            const int status = endpoint.receive(packet, 100);
            if (status != 1) continue;
            if (packet.header.type != on::PacketType::Heartbeat) continue;
            if (packet.payload.size() < 1) continue;
            if (packet.payload[0] == on::kHeartbeatReply) {
                std::lock_guard<std::mutex> lock(control_mutex);
                PingEntry& entry = pings[packet.header.seq_num % 64];
                if (entry.valid && entry.seq == packet.header.seq_num) {
                    rtt.add(static_cast<double>(on::steady_ms() - entry.sent_ms));
                    entry.valid = false;
                }
            } else if (packet.payload[0] == on::kHeartbeatRequest) {
                on::Header reply = packet.header;
                const uint8_t kind = on::kHeartbeatReply;
                endpoint.send_to_peer(reply, &kind, 1);
            }
        }
    });

    CapturedFrame frame;
    while (!g_stop) {
        if (opt.duration_s > 0 &&
            on::steady_ms() - start_ms >= static_cast<int64_t>(opt.duration_s) * 1000) {
            break;
        }

        // Heartbeat + control traffic (non-blocking)
        const int64_t now = on::steady_ms();
        if (now - last_ping_ms >= 500) {
            send_ping();
            last_ping_ms = now;
        }
        if (!queue.pop(frame)) {
            if (!capture_thread.joinable()) break;
            // Queue finished and drained
            break;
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
                                "(nal types 32/33/34) at frame %u\n", frame_id);
                    printed_headers = true;
                }
            }

            encode_rate.add();
            encode_latency.add(static_cast<double>(result.encode_latency_ms));
            bytes_sent += result.bitstream.size();

            const size_t total = result.bitstream.size();
            const size_t count = (total + on::kMaxChunk - 1) / on::kMaxChunk;
            for (size_t i = 0; i < count; ++i) {
                const size_t offset = i * on::kMaxChunk;
                const size_t chunk = std::min(on::kMaxChunk, total - offset);

                on::FragmentHeader frag;
                frag.index = static_cast<uint16_t>(i);
                frag.count = static_cast<uint16_t>(count);
                frag.frame_size = static_cast<uint32_t>(total);
                frag.flags = result.metadata.is_keyframe ? on::kFragFlagKeyframe : 0;

                auto frag_bytes = on::serialize_fragment_header(frag);
                std::vector<uint8_t> payload(on::kFragmentHeaderSize + chunk);
                std::memcpy(payload.data(), frag_bytes.data(), on::kFragmentHeaderSize);
                std::memcpy(payload.data() + on::kFragmentHeaderSize,
                            result.bitstream.data() + offset, chunk);

                on::Header header;
                header.type = on::PacketType::Data;
                header.stream_id = static_cast<uint16_t>(opt.stream_id);
                header.frame_id = frame_id & 0xFFFFFF;
                header.seq_num = seq_num++;
                header.timestamp = static_cast<uint32_t>(frame.capture_ms);
                header.payload_len = static_cast<uint16_t>(payload.size());

                if (!endpoint.send(header, payload.data(), payload.size())) {
                    std::fprintf(stderr, "[sender] sendto failed\n");
                }
                ++fragments_sent;
            }

            frame_id = (frame_id + 1) & 0xFFFFFF;
        }

        if (on::steady_ms() - last_stats_ms >= opt.stats_ms) {
            const int64_t stamp = on::steady_ms();
            const double encode_fps = encode_rate.tick(stamp, opt.stats_ms);
            const double bitrate = static_cast<double>(bytes_sent - last_bytes) * 8.0 *
                                   1000.0 / static_cast<double>(stamp - last_stats_ms);
            const double captured_fps =
                static_cast<double>(captured.load() - last_captured) * 1000.0 /
                static_cast<double>(stamp - last_stats_ms);
            double rtt_now = 0.0;
            {
                std::lock_guard<std::mutex> lock(control_mutex);
                rtt_now = rtt.value();
            }
            std::printf(
                "[TX] cap %.1f fps | enc %.1f fps | %.2f Mbps | enc %.1f ms | rtt %.2f ms | "
                "frames %llu | frags %llu | enc-drop %llu | cap-drop %llu\n",
                captured_fps, encode_fps, bitrate / 1e6, encode_latency.value(),
                rtt_now,
                static_cast<unsigned long long>(frames_encoded),
                static_cast<unsigned long long>(fragments_sent),
                static_cast<unsigned long long>(frames_skipped),
                static_cast<unsigned long long>(queue.dropped()));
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

    const double elapsed_s =
        static_cast<double>(on::steady_ms() - start_ms) / 1000.0;
    std::printf("\n=== Sender summary ===\n");
    std::printf("elapsed............... %.3f s\n", elapsed_s);
    std::printf("frames captured....... %llu\n", static_cast<unsigned long long>(captured.load()));
    std::printf("frames encoded........ %llu\n", static_cast<unsigned long long>(frames_encoded));
    std::printf("frames without packet. %llu\n", static_cast<unsigned long long>(frames_skipped));
    std::printf("keyframes............. %llu\n", static_cast<unsigned long long>(keyframes));
    std::printf("HEVC bytes sent....... %llu (%.3f MiB)\n",
                static_cast<unsigned long long>(bytes_sent), bytes_sent / 1048576.0);
    std::printf("ON fragments sent..... %llu\n", static_cast<unsigned long long>(fragments_sent));
    std::printf("average bitrate....... %.3f Mbps\n",
                elapsed_s > 0 ? bytes_sent * 8.0 / elapsed_s / 1e6 : 0.0);
    std::printf("encode latency (avg).. %.2f ms\n", encode_latency.value());
    std::printf("RTT (avg, %llu probes) %.3f ms\n",
                static_cast<unsigned long long>(rtt.samples()), rtt.value());
    std::printf("capture drops......... %llu\n", static_cast<unsigned long long>(queue.dropped()));
    std::printf("VPS/SPS/PPS........... %s\n", printed_headers ? "confirmed in-band" : "not observed");
    if (capture_failed) {
        std::printf("camera................ FAILED (see message above)\n");
    }
    std::fflush(stdout);
    return capture_failed ? 2 : 0;
}

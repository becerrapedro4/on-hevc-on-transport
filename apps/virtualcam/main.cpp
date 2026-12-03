#include "virtual_camera_sink.h"
#include "ansi_color.h"

#include "hevc_codec.h"
#include "metrics.h"
#include "on_udp.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

std::atomic<bool> g_stop{false};
void handle_signal(int) { g_stop = true; }

struct Options {
    int port = 5000;
    int stream_id = 0;
    int frame_timeout_ms = 200;
    int stats_ms = 1000;
    int duration_s = 0;
    int width = 0;   // 0 = learn from stream
    int height = 0;
    int fps = 30;
    std::string v4l2_device;
    std::string pipe_name;
    std::string file_path;
    bool list = false;
};

void print_usage(const char* argv0) {
    std::printf(
        "ON Virtual Camera\n"
        "Usage: %s [options]\n"
        "  --port <n>            UDP port to listen on (default 5000)\n"
        "  --stream-id <n>       only accept this ON stream id (0 = any)\n"
        "  --width <n>           force output width (default: from stream)\n"
        "  --height <n>          force output height (default: from stream)\n"
        "  --fps <n>             output frame rate (default 30)\n"
        "  --v4l2-device <path>  Linux v4l2loopback device (default /dev/video10)\n"
        "  --pipe-name <s>       Windows named pipe / macOS shm name\n"
        "  --record-file <f>     fallback: write raw I420 to file\n"
        "  --frame-timeout <ms>  drop incomplete frames after ms (default 100)\n"
        "  --duration <s>        stop after s seconds (0 = unlimited)\n"
        "  --stats-ms <n>        statistics interval (default 1000)\n"
        "  --list                list available virtual camera devices and exit\n"
        "  --help                show this help\n",
        argv0);
}

bool parse_args(int argc, char** argv, Options& opt) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", name); return nullptr; }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") { print_usage(argv[0]); std::exit(0); }
        else if (arg == "--port") { const char* v = next("--port"); if (!v) return false; opt.port = std::atoi(v); }
        else if (arg == "--stream-id") { const char* v = next("--stream-id"); if (!v) return false; opt.stream_id = std::atoi(v); }
        else if (arg == "--frame-timeout") { const char* v = next("--frame-timeout"); if (!v) return false; opt.frame_timeout_ms = std::atoi(v); }
        else if (arg == "--stats-ms") { const char* v = next("--stats-ms"); if (!v) return false; opt.stats_ms = std::atoi(v); }
        else if (arg == "--duration") { const char* v = next("--duration"); if (!v) return false; opt.duration_s = std::atoi(v); }
        else if (arg == "--width") { const char* v = next("--width"); if (!v) return false; opt.width = std::atoi(v); }
        else if (arg == "--height") { const char* v = next("--height"); if (!v) return false; opt.height = std::atoi(v); }
        else if (arg == "--fps") { const char* v = next("--fps"); if (!v) return false; opt.fps = std::atoi(v); }
        else if (arg == "--v4l2-device") { const char* v = next("--v4l2-device"); if (!v) return false; opt.v4l2_device = v; }
        else if (arg == "--pipe-name") { const char* v = next("--pipe-name"); if (!v) return false; opt.pipe_name = v; }
        else if (arg == "--record-file") { const char* v = next("--record-file"); if (!v) return false; opt.file_path = v; }
        else if (arg == "--list") { opt.list = true; }
        else { std::fprintf(stderr, "unknown option: %s\n", arg.c_str()); return false; }
    }
    return true;
}

struct Assembly {
    std::vector<uint8_t> data, have;
    uint16_t count = 0, got = 0;
    uint32_t frame_size = 0;
    int64_t first_ms = 0;
    bool keyframe = false;
};

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) { print_usage(argv[0]); return 1; }

    if (opt.list) {
        std::string err;
        auto devs = on::virtualcam::list_devices(&err);
        std::printf("Available virtual camera devices:\n");
        for (auto& d : devs) std::printf("  %s\n", d.c_str());
        if (devs.empty()) {
#if defined(_WIN32)
            std::printf("  (Windows uses the named pipe \\\\.\\pipe\\on_virtualcam;"
                        " a consumer app must open it)\n");
#elif defined(__APPLE__)
            std::printf("  (macOS uses the shared memory segment /on_virtualcam)\n");
#else
            std::printf("  (none found; install v4l2loopback on Linux)\n");
#endif
        }
        return 0;
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    on::UdpEndpoint endpoint;
    std::string error;
    if (!endpoint.open(static_cast<uint16_t>(opt.port), &error)) {
        std::fprintf(stderr, "transport: %s\n", error.c_str());
        return 1;
    }
    on::console_init();
    std::printf("%s=== ON Virtual Camera ===%s\n", on::accent(), on::reset());
    std::printf("listening........... UDP 0.0.0.0:%u\n", endpoint.local_port());

    on::virtualcam::SinkOptions sopts;
    sopts.width = opt.width > 0 ? opt.width : 1920;
    sopts.height = opt.height > 0 ? opt.height : 1080;
    sopts.fps = opt.fps > 0 ? opt.fps : 30;
    sopts.v4l2_device = opt.v4l2_device;
    sopts.pipe_name = opt.pipe_name;
    sopts.file_path = opt.file_path;

    // Sink is opened lazily once we know the stream dimensions; prepare placeholder.
    std::unique_ptr<on::virtualcam::Sink> sink;
    bool sink_opened = false;

    ON::Codec::CodecConfig codec_config;
    codec_config.type = ON::Codec::CodecType::HEVC;
    auto decoder = ON::Codec::Hevc::createDecoder(codec_config);
    if (!decoder) { std::fprintf(stderr, "failed to create HEVC decoder\n"); return 1; }

    std::unordered_map<uint64_t, Assembly> pending;
    uint64_t frames_decoded = 0;
    uint64_t bytes_received = 0;
    uint64_t frames_dropped = 0;
    std::string last_sink_error;
    bool need_keyframe = true;
    const int64_t start_ms = on::steady_ms();
    int64_t last_stats_ms = start_ms;

    auto expire_frames = [&](int64_t now) {
        for (auto it = pending.begin(); it != pending.end();) {
            if (now - it->second.first_ms > opt.frame_timeout_ms) {
                need_keyframe = true;
                it = pending.erase(it);
            } else ++it;
        }
    };

    auto finish_frame = [&](Assembly& assembly) {
        if (need_keyframe) {
            if (!assembly.keyframe) return;
            decoder->reset();
            need_keyframe = false;
        }
        auto result = decoder->decode(assembly.data.data(), assembly.data.size());
        if (!result.success) { return; }
        ++frames_decoded;
        // The decoded buffer is always w*h*3/2 for the stream's own dimensions;
        // forcing a different size here would feed the sink a mismatched frame.
        const int w = result.width;
        const int h = result.height;

        if (!sink_opened) {
            sopts.width = w; sopts.height = h;
            std::string e;
            sink = on::virtualcam::create_sink(sopts, &e);
            if (!sink) {
                std::fprintf(stderr, "virtualcam sink: %s\n", e.c_str());
                return;
            }
            std::printf("virtual camera backend: %s (%dx%d @ %d fps)\n",
                        sink->backend(), w, h, sopts.fps);
            sink_opened = true;
        }
        std::string e;
        if (!sink->write(result.frame_data.data(), w, h, on::steady_ms(), &e)) {
            ++frames_dropped;
            // One message per distinct problem instead of one per frame: the
            // feeder keeps running when no application has the camera open.
            if (e != last_sink_error) {
                std::fprintf(stderr, "virtualcam: %s\n", e.c_str());
                last_sink_error = e;
            }
        } else {
            if (!last_sink_error.empty()) {
                std::printf("virtualcam: consumer connected (%s)\n", sink->backend());
                std::fflush(stdout);
                last_sink_error.clear();
            }
            bytes_received += assembly.data.size();
        }
    };

    std::printf("waiting for HEVC over ON...\n");
    std::fflush(stdout);

    while (!g_stop) {
        if (opt.duration_s > 0 && on::steady_ms() - start_ms >= static_cast<int64_t>(opt.duration_s) * 1000) break;
        on::Packet packet;
        const int status = endpoint.receive(packet, 20);
        const int64_t now = on::steady_ms();
        if (status < 0) break;
        expire_frames(now);

        if (status == 1) {
            if (opt.stream_id != 0 && packet.header.stream_id != opt.stream_id) continue;
            if (packet.header.type == on::PacketType::Data) {
                if (packet.payload.size() < on::kFragmentHeaderSize) continue;
                on::FragmentHeader frag;
                on::parse_fragment_header(packet.payload.data(), packet.payload.size(), frag);
                if (frag.count == 0 || frag.index >= frag.count || frag.frame_size == 0 ||
                    frag.frame_size > 32u * 1024u * 1024u) continue;

                const uint64_t key = (static_cast<uint64_t>(packet.header.stream_id) << 32) | packet.header.frame_id;
                auto it = pending.find(key);
                if (it == pending.end()) {
                    Assembly a;
                    a.count = frag.count; a.frame_size = frag.frame_size; a.first_ms = now;
                    a.keyframe = (frag.flags & on::kFragFlagKeyframe) != 0;
                    a.data.assign(frag.frame_size, 0); a.have.assign(frag.count, 0);
                    it = pending.emplace(key, std::move(a)).first;
                }
                Assembly& a = it->second;
                if (a.count != frag.count || a.frame_size != frag.frame_size) continue;
                const size_t header = on::kFragmentHeaderSize;
                const size_t chunk = packet.payload.size() - header;
                const size_t offset = static_cast<size_t>(frag.index) * on::kMaxChunk;
                if (offset >= a.frame_size || chunk > a.frame_size - offset) continue;
                if (a.have[frag.index]) continue;
                std::memcpy(a.data.data() + offset, packet.payload.data() + header, chunk);
                a.have[frag.index] = 1;
                ++a.got;
                if (a.got == a.count) {
                    Assembly complete = std::move(a);
                    pending.erase(it);
                    finish_frame(complete);
                }
            }
        }

        if (now - last_stats_ms >= opt.stats_ms) {
            std::printf("[VCAM] frames %llu decoded | bytes %llu | sink %s\n",
                        static_cast<unsigned long long>(frames_decoded),
                        static_cast<unsigned long long>(bytes_received),
                        sink_opened ? sink->backend() : "pending");
            std::fflush(stdout);
            last_stats_ms = now;
        }
    }

    if (sink) sink->close();
    std::printf("\n=== Virtual Camera summary ===\n");
    std::printf("frames decoded........ %llu\n", static_cast<unsigned long long>(frames_decoded));
    std::printf("frames written........ %llu\n",
                static_cast<unsigned long long>(frames_decoded - frames_dropped));
    std::printf("frames dropped........ %llu\n", static_cast<unsigned long long>(frames_dropped));
    std::printf("bytes received........ %llu\n", static_cast<unsigned long long>(bytes_received));
    std::printf("backend............... %s\n", sink_opened ? sink->backend() : "none");
    std::fflush(stdout);
    return frames_decoded > 0 ? 0 : 2;
}

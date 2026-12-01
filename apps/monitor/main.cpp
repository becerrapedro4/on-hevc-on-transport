// ============================================================================
// ON Monitor (on_monitor)
// ============================================================================
// Receives ON streams and reports live statistics: frame rate, bitrate, packet
// loss, incomplete frames. Does not decode; use on_hevc_receiver to view video.
// ============================================================================

#include "on_udp.h"
#include "metrics.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>

namespace {
struct FrameAssembly {
    uint16_t count = 0;
    uint16_t got = 0;
    uint32_t frame_size = 0;
    int64_t first_ms = 0;
};
}

int main(int argc, char** argv) {
    int port = 5000;
    int stream_id = 0;
    int stats_ms = 1000;
    int duration_s = 0;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&](const char* n) -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", n); return nullptr; }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            std::printf("ON Monitor\nUsage: %s [--port <n>] [--stream-id <n>] [--stats-ms <n>] [--duration <s>]\n", argv[0]);
            return 0;
        } else if (arg == "--port") {
            const char* v = next("--port"); if (!v) return 1; port = std::atoi(v);
        } else if (arg == "--stream-id") {
            const char* v = next("--stream-id"); if (!v) return 1; stream_id = std::atoi(v);
        } else if (arg == "--stats-ms") {
            const char* v = next("--stats-ms"); if (!v) return 1; stats_ms = std::atoi(v);
        } else if (arg == "--duration") {
            const char* v = next("--duration"); if (!v) return 1; duration_s = std::atoi(v);
        } else {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            return 1;
        }
    }

    on::UdpEndpoint endpoint;
    std::string error;
    if (!endpoint.open(static_cast<uint16_t>(port), &error)) {
        std::fprintf(stderr, "transport: %s\n", error.c_str());
        return 1;
    }
    std::printf("=== ON Monitor ===\nlistening UDP 0.0.0.0:%u\n", endpoint.local_port());

    std::unordered_map<uint64_t, FrameAssembly> pending;
    on::RateMeter frame_rate;
    uint64_t frames_started = 0, frames_completed = 0, fragments_received = 0, malformed = 0, bytes = 0;
    int64_t last_stats = on::steady_ms();
    uint64_t last_bytes = 0;
    const int64_t start = on::steady_ms();
    frame_rate.reset(start);

    while (true) {
        if (duration_s > 0 && on::steady_ms() - start >= (int64_t)duration_s * 1000) break;
        on::Packet packet;
        int status = endpoint.receive(packet, 50);
        int64_t now = on::steady_ms();
        if (status < 0) break;
        if (status == 0) continue;
        if (stream_id != 0 && packet.header.stream_id != stream_id) continue;
        if (packet.header.type != on::PacketType::Data) continue;
        if (packet.payload.size() < on::kFragmentHeaderSize) { ++malformed; continue; }
        on::FragmentHeader frag;
        on::parse_fragment_header(packet.payload.data(), packet.payload.size(), frag);
        if (frag.count == 0 || frag.index >= frag.count || frag.frame_size == 0) { ++malformed; continue; }
        uint64_t key = ((uint64_t)packet.header.stream_id << 32) | packet.header.frame_id;
        auto it = pending.find(key);
        if (it == pending.end()) {
            FrameAssembly a;
            a.count = frag.count;
            a.frame_size = frag.frame_size;
            a.first_ms = now;
            pending[key] = a;
            ++frames_started;
            it = pending.find(key);
        }
        FrameAssembly& a = it->second;
        if (a.got < a.count) {
            ++a.got;
            ++fragments_received;
            bytes += (packet.payload.size() - on::kFragmentHeaderSize);
        }
        if (a.got == a.count && a.count > 0) {
            ++frames_completed;
            frame_rate.add();
            pending.erase(it);
        }
        // expire
        for (auto pit = pending.begin(); pit != pending.end();) {
            if (now - pit->second.first_ms > 200) pit = pending.erase(pit);
            else ++pit;
        }
        if (now - last_stats >= stats_ms) {
            double fps = frame_rate.tick(now);
            double bitrate = (double)(bytes - last_bytes) * 8.0 * 1000.0 / (double)(now - last_stats);
            std::printf("[MON] fps %s | %s Mbps | frames %llu/%llu | frags %llu | bytes %llu\n",
                        on::fmt_double(fps, 1).c_str(),
                        on::fmt_double(bitrate / 1e6, 2).c_str(),
                        (unsigned long long)frames_completed,
                        (unsigned long long)frames_started,
                        (unsigned long long)fragments_received,
                        (unsigned long long)bytes);
            std::fflush(stdout);
            last_stats = now;
            last_bytes = bytes;
        }
    }

    std::printf("monitor stopped: frames %llu/%llu\n", (unsigned long long)frames_completed, (unsigned long long)frames_started);
    return 0;
}

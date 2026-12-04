// ============================================================================
// ON HEVC Receiver
// ============================================================================
// Receives ON DATA packets, reassembles complete HEVC access units (with
// expiry of incomplete frames), decodes them with FFmpeg and renders the
// resulting I420 frames (SDL2 window when available, otherwise headless with
// optional PPM snapshots / raw I420 recording).
//
// Several senders can broadcast to the same port. Each sender gets its own
// reassembly state (frame ids are per-sender and would otherwise collide), all
// of them are listed while they are alive, and only the selected one is
// decoded. The selection is changed with the number keys in the video window or
// by writing "select <ip:port>" / "auto" on stdin, which is how ON Suite
// switches between sources.
// ============================================================================

#include "hevc_codec.h"
#include "metrics.h"
#include "on_udp.h"
#include "secure_channel.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef ON_HAVE_SDL2
#include <SDL2/SDL.h>
#endif

namespace {

std::atomic<bool> g_stop{false};

// Selection shared with the stdin reader / key presses.
std::mutex g_select_mutex;
std::string g_selected;        // "" = automatic (newest live source)
bool g_select_changed = false;

void handle_signal(int) { g_stop = true; }

struct Options {
    int port = 5000;
    int stream_id = 0;  // 0 = accept any stream
    int frame_timeout_ms = 200;
    int stats_ms = 1000;
    int duration_s = 0;
    std::string snapshots_dir;
    int snapshot_every = 60;
    int snapshot_limit = 6;
    std::string record_file;
    std::string save_hevc;  // dump the access units exactly as received over ON
    bool window = true;
    // Fase 1C: DTLS-SRTP on the media path, pinned to the sender certificate.
    bool secure = false;
    std::string peer_fingerprint;
    std::string cert_file;
    std::string key_file;
    bool print_fingerprint = false;
    std::string srtp_profile;
    std::string remote_ip;
};

void print_usage(const char* argv0) {
    std::printf(
        "ON HEVC Receiver\n"
        "Usage: %s [options]\n"
        "  --port <n>             UDP port to listen on (default 5000)\n"
        "  --stream-id <n>        only accept this ON stream id (0 = any)\n"
        "  --frame-timeout <ms>   drop incomplete frames after this age (default 100)\n"
        "  --stats-ms <n>         statistics interval (default 1000)\n"
        "  --duration <s>         stop after s seconds (0 = unlimited)\n"
        "  --snapshots <dir>      write decoded PPM frames into dir\n"
        "  --snapshot-every <n>   save one snapshot every n decoded frames (default 60)\n"
        "  --snapshot-limit <n>   maximum number of snapshots (default 6)\n"
        "  --record <file>        append decoded I420 frames to file\n"
        "  --save-hevc <file>     write the HEVC access units received over ON\n"
        "  --no-window            do not open a video window\n"
        "  --secure               protect the media path with DTLS-SRTP\n"
        "  --peer-fingerprint <hex>\n"
        "                         SHA-256 pin of the sender certificate\n"
        "  --srtp-profile <name>\n"
        "                       SRTP protection profile (e.g. SRTP_AES128_CM_SHA1_80 or SRTP_AEAD_AES_256_GCM; requires --secure)\n"
        "  --cert <pem>           own certificate for the secure session\n"
        "  --key <pem>            own private key for the secure session\n"
        "  --print-fingerprint    print this receiver's SHA-256 identity and exit\n"
        "  --help                 show this help\n"
        "\n"
        "Multiple senders: keys 1-9 in the video window pick a source, 0 follows\n"
        "the newest one. Without a window, write \"select <ip:port>\" or \"auto\"\n"
        "on stdin. Every statistics tick prints a [SOURCES] line the suite reads.\n",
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
        } else if (arg == "--port") {
            const char* v = next("--port"); if (!v) return false; opt.port = std::atoi(v);
        } else if (arg == "--stream-id") {
            const char* v = next("--stream-id"); if (!v) return false; opt.stream_id = std::atoi(v);
        } else if (arg == "--frame-timeout") {
            const char* v = next("--frame-timeout"); if (!v) return false; opt.frame_timeout_ms = std::atoi(v);
        } else if (arg == "--stats-ms") {
            const char* v = next("--stats-ms"); if (!v) return false; opt.stats_ms = std::atoi(v);
        } else if (arg == "--duration") {
            const char* v = next("--duration"); if (!v) return false; opt.duration_s = std::atoi(v);
        } else if (arg == "--snapshots") {
            const char* v = next("--snapshots"); if (!v) return false; opt.snapshots_dir = v;
        } else if (arg == "--snapshot-every") {
            const char* v = next("--snapshot-every"); if (!v) return false; opt.snapshot_every = std::atoi(v);
        } else if (arg == "--snapshot-limit") {
            const char* v = next("--snapshot-limit"); if (!v) return false; opt.snapshot_limit = std::atoi(v);
        } else if (arg == "--record") {
            const char* v = next("--record"); if (!v) return false; opt.record_file = v;
        } else if (arg == "--save-hevc") {
            const char* v = next("--save-hevc"); if (!v) return false; opt.save_hevc = v;
        } else if (arg == "--no-window") {
            opt.window = false;
        } else if (arg == "--secure") {
            opt.secure = true;
        } else if (arg == "--peer-fingerprint") {
            const char* v = next("--peer-fingerprint"); if (!v) return false; opt.peer_fingerprint = v;
        } else if (arg == "--cert") {
            const char* v = next("--cert"); if (!v) return false; opt.cert_file = v;
        } else if (arg == "--key") {
            const char* v = next("--key"); if (!v) return false; opt.key_file = v;
        } else if (arg == "--srtp-profile") {
            const char* v = next("--srtp-profile"); if (!v) return false; opt.srtp_profile = v;
        } else if (arg == "--print-fingerprint") {
            opt.print_fingerprint = true;
        } else {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            return false;
        }
    }
    if (opt.secure && opt.peer_fingerprint.empty()) {
        std::fprintf(stderr, "--secure requires --peer-fingerprint\n");
        return false;
    }
    if (opt.secure && opt.srtp_profile.empty()) {
        std::fprintf(stderr, "--secure requires --srtp-profile\n");
        return false;
    }
    if (!opt.cert_file.empty() != !opt.key_file.empty()) {
        std::fprintf(stderr, "--cert and --key must be given together\n");
        return false;
    }
    return true;
}

// ----------------------------------------------------------------------------
// Display: SDL2 window when compiled in, otherwise headless
// ----------------------------------------------------------------------------
class VideoDisplay {
public:
    bool open(int /*width*/, int /*height*/, bool want_window) {
#ifdef ON_HAVE_SDL2
        if (!want_window) return false;
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            std::fprintf(stderr, "[display] SDL_Init failed: %s (headless)\n", SDL_GetError());
            return false;
        }
        window_ = SDL_CreateWindow("ON HEVC Receiver", SDL_WINDOWPOS_CENTERED,
                                   SDL_WINDOWPOS_CENTERED, 1280, 720,
                                   SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
        if (window_ == nullptr) {
            std::fprintf(stderr, "[display] SDL_CreateWindow failed: %s (headless)\n", SDL_GetError());
            SDL_Quit();
            return false;
        }
        renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (renderer_ == nullptr) {
            renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
        }
        std::printf("[display] SDL2 window opened\n");
        active_ = true;
        return true;
#else
        (void)want_window;
        return false;
#endif
    }

    void show(const uint8_t* i420, int width, int height) {
#ifdef ON_HAVE_SDL2
        if (!active_) return;
        if (texture_ == nullptr || width != width_ || height != height_) {
            if (texture_ != nullptr) SDL_DestroyTexture(texture_);
            texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_IYUV,
                                         SDL_TEXTUREACCESS_STREAMING, width, height);
            width_ = width;
            height_ = height;
        }
        if (texture_ == nullptr) return;
        const uint8_t* planes[3] = {
            i420,
            i420 + static_cast<size_t>(width) * height,
            i420 + static_cast<size_t>(width) * height * 5 / 4};
        int pitches[3] = {width, width / 2, width / 2};
        SDL_UpdateYUVTexture(texture_, nullptr, planes[0], pitches[0],
                             planes[1], pitches[1], planes[2], pitches[2]);
        SDL_RenderClear(renderer_);
        SDL_RenderCopy(renderer_, texture_, nullptr, nullptr);
        SDL_RenderPresent(renderer_);
#else
        (void)i420; (void)width; (void)height;
#endif
    }

    // Number keys 1-9 select a source by its position in the list, 0 = auto.
    void poll(const std::vector<std::string>& labels) {
#ifdef ON_HAVE_SDL2
        if (!active_) return;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) g_stop = true;
            if (event.type != SDL_KEYDOWN) continue;
            const SDL_Keycode key = event.key.keysym.sym;
            if (key == SDLK_ESCAPE) g_stop = true;
            if (key >= SDLK_0 && key <= SDLK_9) {
                const int index = key - SDLK_0;
                std::lock_guard<std::mutex> lock(g_select_mutex);
                if (index == 0) {
                    g_selected.clear();
                } else if (index <= static_cast<int>(labels.size())) {
                    g_selected = labels[static_cast<size_t>(index - 1)];
                }
                g_select_changed = true;
            }
        }
#else
        (void)labels;
#endif
    }

    void close() {
#ifdef ON_HAVE_SDL2
        if (texture_ != nullptr) SDL_DestroyTexture(texture_);
        if (renderer_ != nullptr) SDL_DestroyRenderer(renderer_);
        if (window_ != nullptr) SDL_DestroyWindow(window_);
        if (active_) SDL_Quit();
        texture_ = nullptr;
        renderer_ = nullptr;
        window_ = nullptr;
        active_ = false;
#endif
    }

    bool active() const {
#ifdef ON_HAVE_SDL2
        return active_;
#else
        return false;
#endif
    }

private:
#ifdef ON_HAVE_SDL2
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    bool active_ = false;
#endif
    int width_ = 0;
    int height_ = 0;
};

// Count VPS(32)/SPS(33)/PPS(34) in an Annex-B access unit.
void scan_parameter_sets(const uint8_t* data, size_t size, uint64_t* vps, uint64_t* sps,
                         uint64_t* pps) {
    for (size_t i = 0; i + 3 < size; ++i) {
        if (data[i] != 0 || data[i + 1] != 0 || data[i + 2] != 1) continue;
        const size_t nal = i + 3;
        if (nal >= size) break;
        const unsigned type = (data[nal] >> 1) & 0x3F;
        if (type == 32) ++*vps;
        else if (type == 33) ++*sps;
        else if (type == 34) ++*pps;
        i = nal;  // continue right after the NAL header byte
    }
}

inline uint8_t clamp8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

bool write_ppm(const std::string& path, const uint8_t* i420, int width, int height) {
    FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) return false;
    std::fprintf(file, "P6\n%d %d\n255\n", width, height);

    const uint8_t* yp = i420;
    const uint8_t* up = i420 + static_cast<size_t>(width) * height;
    const uint8_t* vp = up + static_cast<size_t>(width / 2) * (height / 2);
    std::vector<uint8_t> row(static_cast<size_t>(width) * 3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int Y = yp[static_cast<size_t>(y) * width + x];
            const int U = up[static_cast<size_t>(y / 2) * (width / 2) + x / 2] - 128;
            const int V = vp[static_cast<size_t>(y / 2) * (width / 2) + x / 2] - 128;
            const int c = Y - 16;
            const int r = (298 * c + 409 * V + 128) >> 8;
            const int g = (298 * c - 100 * U - 208 * V + 128) >> 8;
            const int b = (298 * c + 516 * U + 128) >> 8;
            row[static_cast<size_t>(x) * 3 + 0] = clamp8(r);
            row[static_cast<size_t>(x) * 3 + 1] = clamp8(g);
            row[static_cast<size_t>(x) * 3 + 2] = clamp8(b);
        }
        std::fwrite(row.data(), 1, row.size(), file);
    }
    std::fclose(file);
    return true;
}

struct Assembly {
    std::vector<uint8_t> data;
    std::vector<uint8_t> have;
    uint16_t count = 0;
    uint16_t got = 0;
    uint32_t frame_size = 0;
    uint32_t capture_ts = 0;
    int64_t first_ms = 0;
    bool keyframe = false;
    // Fase 1A tuning: per-frame NACK state
    bool nack_sent = false;
    int64_t nack_sent_ms = 0;
};

// One sender seen on the port. Reassembly is per sender on purpose: frame ids
// restart at zero in every process, so a shared map would mix up two streams.
struct Source {
    std::string label;  // "ip:port"
    std::unordered_map<uint64_t, Assembly> pending;
    std::unordered_map<uint64_t, int64_t> expired;
    uint64_t decoded = 0;
    uint64_t dropped = 0;
    uint64_t bytes = 0;
    int64_t last_ms = 0;
    // Fase 1A: NACK tracking per source
    uint32_t highest_frame_id = 0;
    bool have_highest = false;
    std::map<uint32_t, int64_t> pending_nacks; // frame_id -> deadline ms
    // Fase 1A: FEC parity storage per frame
    struct FecBlock { uint8_t group = 0; uint8_t size = 0; std::vector<uint8_t> parity; };
    std::map<uint64_t, std::vector<FecBlock>> fec_blocks; // frame key -> blocks
    double fps = 0.0;
    double mbps = 0.0;
    int64_t window_ms = 0;
    uint64_t window_decoded = 0;
    uint64_t window_bytes = 0;
};

constexpr int64_t kSourceIdleMs = 3000;

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) {
        print_usage(argv[0]);
        return 1;
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    if (opt.print_fingerprint) {
        std::string fingerprint_error;
        if (!on::printIdentityFingerprint(opt.cert_file, opt.key_file, &fingerprint_error)) {
            std::fprintf(stderr, "%s\n", fingerprint_error.c_str());
            return 1;
        }
        return 0;
    }

    on::UdpEndpoint endpoint;
    std::string error;
    if (!endpoint.open(static_cast<uint16_t>(opt.port), &error)) {
        std::fprintf(stderr, "transport: %s\n", error.c_str());
        return 1;
    }
    std::printf("=== ON HEVC Receiver ===\n");
    std::printf("listening........... UDP 0.0.0.0:%u (ON v1, LAN profile)\n",
                endpoint.local_port());
    std::printf("frame expiry........ %d ms\n", opt.frame_timeout_ms);
#ifdef ON_HAVE_SDL2
    std::printf("display............. SDL2 window %s\n", opt.window ? "enabled" : "disabled");
#else
    std::printf("display............. headless (SDL2 not available at build time)\n");
#endif
    std::printf("sources............. keys 1-9 select, 0 = newest; stdin accepts "
                "\"select <ip:port>\"\n");

    // Fase 1C: DTLS-SRTP. The handshake runs before the media loop, so every
    // datagram that reaches the reassembly code has already been authenticated.
    on::SecureChannel secure;
    if (opt.secure) {
        secure.enable();
        secure.setIdentity(opt.cert_file, opt.key_file);
        secure.setPeerFingerprint(opt.peer_fingerprint);
        if (!opt.srtp_profile.empty()) {
            secure.setProtectionProfiles({opt.srtp_profile});
        }
        if (!secure.beginServer(endpoint, &error)) {
            std::fprintf(stderr, "dtls-srtp: %s\n", error.c_str());
            return 1;
        }
        std::printf("dtls-srtp........... identity %s\n",
                    secure.localFingerprint().c_str());
        std::printf("dtls-srtp........... pinned peer %s\n",
                    opt.peer_fingerprint.c_str());
        std::fflush(stdout);
        if (!secure.handshake(10000, &error)) {
            std::fprintf(stderr, "dtls-srtp handshake failed: %s\n", error.c_str());
            return 1;
        }
        std::printf("dtls-srtp........... handshake complete, peer %s\n",
                    secure.peerFingerprint().c_str());
        std::fflush(stdout);
    }

    // === Setup display (mirrors Android app UI) ===
    // Display configuration before starting the media loop
    std::printf("\n");
    std::printf("========================================\n");
    std::printf("       ON HEVC RECEIVER SETUP\n");
    std::printf("========================================\n");
    std::printf("\n");
    std::printf("  Mode:      %s\n", opt.secure ? "Secure (DTLS-SRTP)" : "Insecure (plain ON)");
    std::printf("  Peer FP:   %s\n", opt.peer_fingerprint.empty() ? "(none)" : opt.peer_fingerprint.c_str());
    std::printf("  SRTP Prof: %s\n", opt.srtp_profile.empty() ? "(none)" : opt.srtp_profile.c_str());
    std::printf("  Port:      %d\n", opt.port);
    std::printf("  Remote:    %s\n", opt.remote_ip.empty() ? "(none)" : opt.remote_ip.c_str());
    std::printf("\n");
    std::printf("  Press any key to continue...\n");
    std::printf("========================================\n\n");
    // Wait for user acknowledgment before starting
    { std::string dummy; std::getline(std::cin, dummy); }

    ON::Codec::CodecConfig codec_config;
    codec_config.type = ON::Codec::CodecType::HEVC;
    auto decoder = ON::Codec::Hevc::createDecoder(codec_config);
    if (!decoder) {
        std::fprintf(stderr, "failed to create the HEVC decoder\n");
        return 1;
    }

    VideoDisplay display;
    display.open(0, 0, opt.window);

    FILE* recording = nullptr;
    if (!opt.record_file.empty()) {
        recording = std::fopen(opt.record_file.c_str(), "wb");
        if (recording == nullptr) {
            std::fprintf(stderr, "cannot open recording file %s\n", opt.record_file.c_str());
        }
    }

    FILE* hevc_dump = nullptr;
    if (!opt.save_hevc.empty()) {
        hevc_dump = std::fopen(opt.save_hevc.c_str(), "wb");
        if (hevc_dump == nullptr) {
            std::fprintf(stderr, "cannot open HEVC dump %s\n", opt.save_hevc.c_str());
        }
    }
    uint64_t nal_vps = 0, nal_sps = 0, nal_pps = 0, hevc_bytes = 0;

    std::unordered_map<std::string, Source> sources;
    std::vector<std::string> order;  // creation order, drives key numbers 1-9
    std::string selected;            // resolved source label ("" = automatic)
    on::RateMeter rx_rate;
    on::RateMeter decode_rate;
    on::EmaMeter decode_latency;
    on::EmaMeter rtt;

    uint64_t frames_started = 0;
    uint64_t frames_completed = 0;
    uint64_t frames_incomplete = 0;
    uint64_t frames_decoded = 0;
    uint64_t decode_failures = 0;
    uint64_t fragments_expected = 0;
    uint64_t fragments_received = 0;
    uint64_t duplicates = 0;
    uint64_t late_fragments = 0;
    uint64_t malformed = 0;
    uint64_t bytes_received = 0;
    uint64_t snapshots = 0;
    uint64_t hevc_units = 0;
    uint64_t source_switches = 0;
    bool need_keyframe = true;
    uint32_t ping_seq = 0;
    int64_t last_ping_ms = 0;
    int64_t last_stats_ms = on::steady_ms();
    uint64_t last_bytes = 0;
    const int64_t start_ms = on::steady_ms();
    struct PingEntry { uint32_t seq = 0; int64_t sent_ms = 0; bool valid = false; };
    PingEntry pings[64];
    std::memset(pings, 0, sizeof(pings));

    const int64_t now0 = on::steady_ms();
    rx_rate.reset(now0);
    decode_rate.reset(now0);

    // --- stdin control: "select <ip:port>" / "auto" (used by ON Suite) -------
    std::thread control([&]() {
        std::string line;
        while (!g_stop && std::getline(std::cin, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
            if (line.rfind("select ", 0) == 0) {
                std::lock_guard<std::mutex> lock(g_select_mutex);
                g_selected = line.substr(7);
                g_select_changed = true;
                std::printf("[SRC] select requested: %s\n", g_selected.c_str());
            } else if (line == "auto") {
                std::lock_guard<std::mutex> lock(g_select_mutex);
                g_selected.clear();
                g_select_changed = true;
                std::printf("[SRC] automatic selection\n");
            } else if (line == "list") {
                std::lock_guard<std::mutex> lock(g_select_mutex);
                g_select_changed = true;
            }
            std::fflush(stdout);
        }
    });
    control.detach();

    auto expire_frames = [&](int64_t now) {
        for (auto& entry : sources) {
            Source& st = entry.second;
            for (auto it = st.pending.begin(); it != st.pending.end();) {
                if (now - it->second.first_ms > opt.frame_timeout_ms) {
                    ++frames_incomplete;
                    ++st.dropped;
                    if (entry.first == selected) need_keyframe = true;
                    // A frame that expires is a real loss: count its fragments.
                    fragments_expected += it->second.count;
                    fragments_received += it->second.got;
                    st.pending_nacks.erase(it->first);
                    st.expired[it->first] = now;
                    it = st.pending.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = st.expired.begin(); it != st.expired.end();) {
                if (now - it->second > 3000) {
                    it = st.expired.erase(it);
                } else {
                    ++it;
                }
            }
        }
    };

    auto finish_frame = [&](Assembly& assembly, const std::string& src_label) {
        ++frames_completed;
        rx_rate.add();

        if (hevc_dump != nullptr && !assembly.data.empty()) {
            std::fwrite(assembly.data.data(), 1, assembly.data.size(), hevc_dump);
            hevc_bytes += assembly.data.size();
            ++hevc_units;
            scan_parameter_sets(assembly.data.data(), assembly.data.size(), &nal_vps, &nal_sps,
                                &nal_pps);
        }
        if (src_label != selected) {
            return;  // other sources keep their statistics only
        }
        if (need_keyframe) {
            if (!assembly.keyframe) {
                return;  // wait for an IRAP before decoding again
            }
            decoder->reset();
            need_keyframe = false;
        }

        auto result = decoder->decode(assembly.data.data(), assembly.data.size());
        if (!result.success) {
            ++decode_failures;
            return;
        }
        ++frames_decoded;
        decode_rate.add();
        decode_latency.add(static_cast<double>(result.decode_latency_ms));
        auto source_it = sources.find(src_label);
        if (source_it != sources.end()) ++source_it->second.decoded;

        display.poll(order);
        display.show(result.frame_data.data(), result.width, result.height);

        if (recording != nullptr) {
            std::fwrite(result.frame_data.data(), 1, result.frame_data.size(), recording);
        }

        if (!opt.snapshots_dir.empty() && opt.snapshot_limit > 0 &&
            frames_decoded == 1) {
            char path[1024];
            std::snprintf(path, sizeof(path), "%s/frame_%05llu.ppm",
                          opt.snapshots_dir.c_str(),
                          static_cast<unsigned long long>(frames_decoded));
            if (write_ppm(path, result.frame_data.data(), result.width, result.height)) {
                ++snapshots;
                std::printf("[snapshot] %s (%dx%d)\n", path, result.width, result.height);
            }
        } else if (!opt.snapshots_dir.empty() && opt.snapshot_limit > 0 &&
                   opt.snapshot_every > 0 &&
                   frames_decoded % static_cast<uint64_t>(opt.snapshot_every) == 0 &&
                   snapshots < static_cast<uint64_t>(opt.snapshot_limit)) {
            char path[1024];
            std::snprintf(path, sizeof(path), "%s/frame_%05llu.ppm",
                          opt.snapshots_dir.c_str(),
                          static_cast<unsigned long long>(frames_decoded));
            if (write_ppm(path, result.frame_data.data(), result.width, result.height)) {
                ++snapshots;
                std::printf("[snapshot] %s (%dx%d)\n", path, result.width, result.height);
            }
        }
    };

    std::printf("waiting for HEVC over ON...\n");
    std::fflush(stdout);

    while (!g_stop) {
        if (opt.duration_s > 0 &&
            on::steady_ms() - start_ms >= static_cast<int64_t>(opt.duration_s) * 1000) {
            break;
        }
        display.poll(order);

        // Apply a selection request coming from stdin or from a key press.
        {
            bool changed = false;
            std::string request;
            {
                std::lock_guard<std::mutex> lock(g_select_mutex);
                changed = g_select_changed;
                g_select_changed = false;
                request = g_selected;
            }
            if (changed) {
                const std::string before = selected;
                selected = request;
                if (selected != before) {
                    ++source_switches;
                    need_keyframe = true;
                    decoder->reset();
                    std::printf("[SRC] now decoding %s\n",
                                selected.empty() ? "(newest source)" : selected.c_str());
                    std::fflush(stdout);
                }
            }
        }

        on::Packet packet;
        const int status = secure.receive(endpoint, packet, 20);
        const int64_t now = on::steady_ms();
        if (status < 0) break;
        expire_frames(now);

        // Fase 1A: send due NACKs (one per gap)
        for (auto& src_entry : sources) {
            Source& st = src_entry.second;
            if (now - st.last_ms > kSourceIdleMs) continue;
            for (auto it = st.pending_nacks.begin(); it != st.pending_nacks.end();) {
                if (now < it->second) { ++it; continue; }
                on::Header nack_header;
                nack_header.type = on::PacketType::Nack;
                nack_header.stream_id = 1;
                nack_header.frame_id = it->first;
                if (secure.sendToPeer(endpoint, nack_header, nullptr, 0)) {
                    it->second = now + 200; // resend at most every 200 ms
                    ++it;
                } else {
                    ++it;
                }
            }
        }

        // Fase 1A tuning: per-frame NACK for incomplete frames (fragment loss)
        for (auto& src_entry : sources) {
            Source& st = src_entry.second;
            if (now - st.last_ms > kSourceIdleMs) continue;
            const int64_t nack_trigger = std::max<int64_t>(20, std::min<int64_t>(50, static_cast<int64_t>(rtt.value() * 2.0 + 10.0)));
            for (auto& kv : st.pending) {
                Assembly& assembly = kv.second;
                if (assembly.got == assembly.count) continue;
                if (assembly.nack_sent && (now - assembly.nack_sent_ms) < 100) continue;
                if ((now - assembly.first_ms) < nack_trigger) continue;
                // try FEC recovery once more before NACK
                // (parity may have arrived after the fragment)
                // send NACK for the whole frame
                const uint32_t frame_id = static_cast<uint32_t>(kv.first & 0xFFFFFFFFu);
                const uint32_t stream_id = static_cast<uint32_t>(kv.first >> 32);
                on::Header nack_header;
                nack_header.type = on::PacketType::Nack;
                nack_header.stream_id = static_cast<uint16_t>(stream_id == 0 ? 1 : stream_id);
                nack_header.frame_id = frame_id;
                if (secure.sendToPeer(endpoint, nack_header, nullptr, 0)) {
                    assembly.nack_sent = true;
                    assembly.nack_sent_ms = now;
                }
            }
        }

        if (status == 1 && endpoint.has_peer() && !endpoint.peer_ip().empty()) {
            static std::string remote_set_ip;
            const std::string ip = endpoint.peer_ip();
            if (remote_set_ip != ip) {
                std::string set_error;
                endpoint.set_remote(ip, endpoint.peer_port(), &set_error);
                remote_set_ip = ip;
            }
        }

        if (status == 1) {
            if (opt.stream_id != 0 && packet.header.stream_id != opt.stream_id) {
                continue;
            }
            const std::string src_label =
                endpoint.peer_ip() + ":" + std::to_string(endpoint.peer_port());
            Source& st = sources[src_label];
            if (st.label.empty()) {
                st.label = src_label;
                order.push_back(src_label);
                st.window_ms = now;
                std::printf("[SRC] nuevo emisor %s (%zu en total)\n", src_label.c_str(),
                            order.size());
                std::fflush(stdout);
            }
            if (now - st.last_ms > 1500) {
                st.window_ms = now;
                st.window_decoded = st.decoded;
                st.window_bytes = st.bytes;
            }
            st.last_ms = now;

            if (packet.header.type == on::PacketType::Data) {
                if (packet.payload.size() < on::kFragmentHeaderSize) {
                    ++malformed;
                    continue;
                }
                on::FragmentHeader frag;
                on::parse_fragment_header(packet.payload.data(), packet.payload.size(), frag);
                if (frag.count == 0 || frag.index >= frag.count ||
                    frag.frame_size == 0 || frag.frame_size > 32u * 1024u * 1024u) {
                    ++malformed;
                    continue;
                }
                if (packet.header.frame_id == 0 && packet.header.seq_num == 0 && frames_started == 0) {
                    std::printf("[rx] first DATA packet from %s\n", src_label.c_str());
                }

                // Automatic mode follows the newest talker.
                if (selected.empty()) selected = src_label;

                const uint64_t key =
                    (static_cast<uint64_t>(packet.header.stream_id) << 32) |
                    packet.header.frame_id;
                if (st.expired.count(key) != 0) {
                    ++late_fragments;  // fragment of a frame already given up on
                    continue;
                }
                auto it = st.pending.find(key);
                if (it == st.pending.end()) {
                    Assembly assembly;
                    assembly.count = frag.count;
                    assembly.frame_size = frag.frame_size;
                    assembly.capture_ts = packet.header.timestamp;
                    assembly.first_ms = now;
                    assembly.keyframe = (frag.flags & on::kFragFlagKeyframe) != 0;
                    assembly.data.assign(frag.frame_size, 0);
                    assembly.have.assign(frag.count, 0);
                    ++frames_started;
                    it = st.pending.emplace(key, std::move(assembly)).first;
                    // Fase 1A: detect gaps in frame sequence -> schedule NACKs
                    if (!st.have_highest) {
                        st.have_highest = true;
                        st.highest_frame_id = packet.header.frame_id;
                    } else if (packet.header.frame_id > st.highest_frame_id + 1) {
                        const int64_t nack_delay = (rtt.value() > 0.0)
                            ? std::min(100.0, rtt.value() * 2.0)
                            : 100.0;
                        for (uint32_t m = st.highest_frame_id + 1; m < packet.header.frame_id; ++m) {
                            if (st.pending.find(
                                    (static_cast<uint64_t>(packet.header.stream_id) << 32) | m) ==
                                st.pending.end() &&
                                st.expired.find(m) == st.expired.end()) {
                                st.pending_nacks[m] = now + static_cast<int64_t>(nack_delay);
                            }
                        }
                        st.highest_frame_id = packet.header.frame_id;
                    } else if (packet.header.frame_id > st.highest_frame_id) {
                        st.highest_frame_id = packet.header.frame_id;
                    }
                }
                Assembly& assembly = it->second;
                if (assembly.count != frag.count || assembly.frame_size != frag.frame_size) {
                    ++malformed;
                    continue;
                }

                const size_t header = on::kFragmentHeaderSize;
                const size_t chunk = packet.payload.size() - header;
                const size_t offset = static_cast<size_t>(frag.index) * on::kMaxChunk;
                if (offset >= assembly.frame_size || chunk > assembly.frame_size - offset) {
                    ++malformed;
                    continue;
                }

                if (assembly.have[frag.index]) {
                    ++duplicates;
                    continue;
                }
                std::memcpy(assembly.data.data() + offset,
                            packet.payload.data() + header, chunk);
                assembly.have[frag.index] = 1;
                ++assembly.got;
                bytes_received += chunk;
                st.bytes += chunk;

                if (assembly.got == assembly.count) {
                    st.pending_nacks.erase(packet.header.frame_id);
                    fragments_expected += assembly.count;
                    fragments_received += assembly.count;
                    Assembly complete = std::move(assembly);
                    st.pending.erase(it);
                    finish_frame(complete, src_label);
                }
            } else if (packet.header.type == on::PacketType::Heartbeat) {
                if (packet.payload.empty()) continue;
                if (packet.payload[0] == on::kHeartbeatRequest) {
                    on::Header reply = packet.header;
                    // Fase 1B: report loss to sender for congestion control.
                    uint32_t loss_x1000 = 0;
                    if (fragments_expected > 0) {
                        double loss = 1.0 - static_cast<double>(fragments_received) /
                                             static_cast<double>(fragments_expected);
                        if (loss < 0) loss = 0;
                        if (loss > 1) loss = 1;
                        loss_x1000 = static_cast<uint32_t>(loss * 1000.0);
                    }
                    uint8_t payload[5];
                    payload[0] = on::kHeartbeatReply;
                    std::memcpy(payload + 1, &loss_x1000, 4);
                    secure.sendToPeer(endpoint, reply, payload, 5);
                } else if (packet.payload[0] == on::kHeartbeatReply) {
                    PingEntry& entry = pings[packet.header.seq_num % 64];
                    if (entry.valid && entry.seq == packet.header.seq_num) {
                        rtt.add(static_cast<double>(on::steady_ms() - entry.sent_ms));
                        entry.valid = false;
                    }
                }
            } else if (packet.header.type == on::PacketType::Fec) {
                // Fase 1A: store parity and attempt recovery of a single
                // missing fragment in the corresponding 8-fragment group.
                if (packet.payload.size() < 2 + on::kMaxChunk) continue;
                const uint8_t group_index = packet.payload[0];
                const uint8_t group_size = packet.payload[1];
                const uint64_t frame_key =
                    (static_cast<uint64_t>(packet.header.stream_id) << 32) |
                    packet.header.frame_id;
                Source::FecBlock block;
                block.group = group_index;
                block.size = group_size;
                block.parity.assign(packet.payload.data() + 2,
                                    packet.payload.data() + 2 + on::kMaxChunk);
                st.fec_blocks[frame_key].push_back(block);
                // attempt recovery if the frame is in progress
                auto pit = st.pending.find(frame_key);
                if (pit != st.pending.end()) {
                    Assembly& assembly = pit->second;
                    // try each group
                    bool recovered_any = true;
                    while (recovered_any) {
                        recovered_any = false;
                        for (const auto& fb : st.fec_blocks[frame_key]) {
                            const size_t start = static_cast<size_t>(fb.group) * 8;
                            const size_t end = std::min(start + static_cast<size_t>(fb.size),
                                                        static_cast<size_t>(assembly.count));
                            // count missing
                            int missing_idx = -1;
                            int missing_count = 0;
                            for (size_t i = start; i < end; ++i) {
                                if (!assembly.have[i]) {
                                    missing_idx = static_cast<int>(i);
                                    ++missing_count;
                                }
                            }
                            if (missing_count != 1) continue;
                            const size_t offset = static_cast<size_t>(missing_idx) * on::kMaxChunk;
                            const size_t chunk = std::min(on::kMaxChunk,
                                                          assembly.frame_size - offset);
                            std::vector<uint8_t> recovered(chunk, 0);
                            for (size_t b = 0; b < chunk; ++b) recovered[b] = fb.parity[b];
                            for (size_t i = start; i < end; ++i) {
                                if (static_cast<int>(i) == missing_idx) continue;
                                const size_t off = i * on::kMaxChunk;
                                const size_t ch = std::min(on::kMaxChunk, assembly.frame_size - off);
                                for (size_t b = 0; b < chunk && b < ch; ++b) {
                                    recovered[b] ^= assembly.data[off + b];
                                }
                            }
                            std::memcpy(assembly.data.data() + offset, recovered.data(), chunk);
                            assembly.have[missing_idx] = 1;
                            ++assembly.got;
                            recovered_any = true;
                            if (assembly.got == assembly.count) {
                                st.pending_nacks.erase(packet.header.frame_id);
                                fragments_expected += assembly.count;
                                fragments_received += assembly.count;
                                Assembly complete = std::move(assembly);
                                st.pending.erase(pit);
                                finish_frame(complete, src_label);
                                pit = st.pending.end();
                                break;
                            }
                            break;
                        }
                        if (pit == st.pending.end()) break;
                    }
                }
            }
        }

        // Receiver-initiated RTT probe (replies are echoed by the sender)
        if (now - last_ping_ms >= 1000 && endpoint.has_peer()) {
            on::Header header;
            header.type = on::PacketType::Heartbeat;
            header.stream_id = 1;
            header.seq_num = ping_seq;
            header.timestamp = static_cast<uint32_t>(now);
            const uint8_t kind = on::kHeartbeatRequest;
            if (secure.sendToPeer(endpoint, header, &kind, 1)) {
                PingEntry& entry = pings[ping_seq % 64];
                entry.seq = ping_seq;
                entry.sent_ms = now;
                entry.valid = true;
                ++ping_seq;
            }
            last_ping_ms = now;
        }

        if (now - last_stats_ms >= opt.stats_ms) {
            // A selected source that stopped talking hands control back to the
            // newest live one instead of freezing the window.
            if (!selected.empty()) {
                auto sel = sources.find(selected);
                if (sel != sources.end() && now - sel->second.last_ms > kSourceIdleMs) {
                    std::printf("[SRC] %s dejo de enviar, sigo con el mas reciente\n",
                                selected.c_str());
                    selected.clear();
                    need_keyframe = true;
                    decoder->reset();
                    ++source_switches;
                }
            }

            for (auto& entry : sources) {
                Source& st = entry.second;
                const int64_t span = now - st.window_ms;
                if (span >= 500) {
                    st.fps = (st.decoded - st.window_decoded) * 1000.0 / span;
                    st.mbps = (st.bytes - st.window_bytes) * 8.0 * 1000.0 / span / 1e6;
                    st.window_ms = now;
                    st.window_decoded = st.decoded;
                    st.window_bytes = st.bytes;
                }
            }

            // Machine-readable list consumed by ON Suite: label|fps|mbps|active
            std::string list = "[SOURCES]";
            size_t shown = 0;
            for (const auto& label : order) {
                if (shown >= 9) break;
                auto it = sources.find(label);
                if (it == sources.end()) continue;
                if (now - it->second.last_ms > kSourceIdleMs) continue;
                char buf[192];
                std::snprintf(buf, sizeof(buf), "%s %s|%.1f|%.2f|%d", shown == 0 ? "" : ";",
                              label.c_str(), it->second.fps, it->second.mbps,
                              label == selected ? 1 : 0);
                list += buf;
                ++shown;
            }
            if (shown == 0) list += " none";
            std::printf("%s\n", list.c_str());

            const double rx_fps = rx_rate.tick(now);
            const double dec_fps = decode_rate.tick(now);
            const double bitrate = static_cast<double>(bytes_received - last_bytes) * 8.0 *
                                   1000.0 / static_cast<double>(now - last_stats_ms);
            const double loss =
                fragments_expected > 0
                    ? 100.0 * (1.0 - static_cast<double>(fragments_received) /
                                         static_cast<double>(fragments_expected))
                    : 0.0;
            std::printf(
                "[RX] rx %s fps | dec %s fps | %s Mbps | dec %s ms | rtt %s ms | "
                "loss %s%% (%llu/%llu frags) | incomplete %llu | dup %llu | frames %llu/%llu | "
                "source %s\n",
                on::fmt_double(rx_fps, 1).c_str(),
                on::fmt_double(dec_fps, 1).c_str(),
                on::fmt_double(bitrate / 1e6, 2).c_str(),
                on::fmt_double(decode_latency.value(), 1).c_str(),
                on::fmt_double(rtt.value(), 2).c_str(),
                on::fmt_double(loss, 2).c_str(),
                static_cast<unsigned long long>(fragments_received),
                static_cast<unsigned long long>(fragments_expected),
                static_cast<unsigned long long>(frames_incomplete),
                static_cast<unsigned long long>(duplicates),
                static_cast<unsigned long long>(frames_completed),
                static_cast<unsigned long long>(frames_started),
                selected.empty() ? "(auto)" : selected.c_str());
            std::fflush(stdout);
            last_stats_ms = now;
            last_bytes = bytes_received;
        }
    }

    expire_frames(on::steady_ms() + opt.frame_timeout_ms + 1);
    const bool window_shown = display.active();
    display.close();
    if (recording != nullptr) std::fclose(recording);
    if (hevc_dump != nullptr) std::fclose(hevc_dump);

    const double elapsed_s = static_cast<double>(on::steady_ms() - start_ms) / 1000.0;
    const double loss =
        fragments_expected > 0
            ? 100.0 * (1.0 - static_cast<double>(fragments_received) /
                                 static_cast<double>(fragments_expected))
            : 0.0;

    std::printf("\n=== Receiver summary ===\n");
    std::printf("elapsed............... %s s\n", on::fmt_double(elapsed_s, 3).c_str());
    std::printf("frames started........ %llu\n", static_cast<unsigned long long>(frames_started));
    std::printf("frames completed...... %llu\n", static_cast<unsigned long long>(frames_completed));
    std::printf("frames decoded........ %llu\n", static_cast<unsigned long long>(frames_decoded));
    std::printf("incomplete frames..... %llu\n", static_cast<unsigned long long>(frames_incomplete));
    std::printf("decode failures....... %llu\n", static_cast<unsigned long long>(decode_failures));
    std::printf("fragments............. %llu / %llu (loss %s%%)\n",
                static_cast<unsigned long long>(fragments_received),
                static_cast<unsigned long long>(fragments_expected),
                on::fmt_double(loss, 2).c_str());
    std::printf("duplicate fragments... %llu\n", static_cast<unsigned long long>(duplicates));
    std::printf("malformed packets..... %llu\n", static_cast<unsigned long long>(malformed));
    std::printf("bytes received........ %llu\n", static_cast<unsigned long long>(bytes_received));
    std::printf("sources seen.......... %zu\n", order.size());
    std::printf("source switches....... %llu\n", static_cast<unsigned long long>(source_switches));
    for (const auto& label : order) {
        auto it = sources.find(label);
        if (it == sources.end()) continue;
        std::printf("  %-22s decoded %llu, dropped %llu, %llu bytes\n", label.c_str(),
                    static_cast<unsigned long long>(it->second.decoded),
                    static_cast<unsigned long long>(it->second.dropped),
                    static_cast<unsigned long long>(it->second.bytes));
    }
    std::printf("average bitrate....... %s Mbps\n",
                on::fmt_double(elapsed_s > 0 ? bytes_received * 8.0 / elapsed_s / 1e6 : 0.0, 3).c_str());
    std::printf("decode latency (avg).. %s ms\n",
                on::fmt_double(decode_latency.value(), 2).c_str());
    std::printf("RTT (avg, %llu probes) %s ms\n",
                static_cast<unsigned long long>(rtt.samples()),
                on::fmt_double(rtt.value(), 3).c_str());
    std::printf("HEVC access units..... %llu (%llu bytes written to %s)\n",
                static_cast<unsigned long long>(hevc_units),
                static_cast<unsigned long long>(hevc_bytes),
                opt.save_hevc.empty() ? "-" : opt.save_hevc.c_str());
    std::printf("VPS/SPS/PPS in stream. %llu / %llu / %llu\n",
                static_cast<unsigned long long>(nal_vps),
                static_cast<unsigned long long>(nal_sps),
                static_cast<unsigned long long>(nal_pps));
    std::printf("snapshots written..... %llu\n", static_cast<unsigned long long>(snapshots));
    std::printf("window................ %s\n", window_shown ? "shown (SDL2)" : "headless");
    std::fflush(stdout);
    return frames_decoded > 0 ? 0 : 2;
}

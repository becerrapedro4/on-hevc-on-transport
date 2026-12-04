// ============================================================================
// ON HEVC Sender (reference sender for the ON suite)
// ============================================================================
// A thin entry point over apps/common: the capture -> HEVC (libx265) -> ON
// fragmentation -> UDP pipeline is shared with on_capture, so this program only
// parses the command line and picks a frame source (test pattern or camera).
// ============================================================================

#include "capture_source.h"
#include "secure_channel.h"
#include "sender_pipeline.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

struct Options {
    std::string remote_ip = "255.255.255.255";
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
    int loss_pct = 0;
    bool fec_enabled = true;
    bool congestion_enabled = true;
    std::string camera;   // empty = test pattern
    // Fase 1C: DTLS-SRTP on the media path, pinned to the receiver certificate.
    bool secure = false;
    std::string peer_fingerprint;
    std::string cert_file;
    std::string key_file;
    bool print_fingerprint = false;
    std::string srtp_profile;
};

void print_usage(const char* argv0) {
    std::printf(
        "ON HEVC Sender\n"
        "Usage: %s [options]\n"
        "  --remote <ip>        receiver address (default 255.255.255.255, LAN\n"
        "                       broadcast; a specific IP sends unicast)\n"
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
        "                       (for screens and windows use on_capture)\n"
        "  --stats-ms <n>       statistics interval (default 1000)\n"
        "  --loss <pct>         inject packet loss (0-100) for testing\n"
        "  --no-fec             disable XOR FEC\n"
        "  --no-cc              disable congestion control / adaptive bitrate\n"
        "  --secure             protect the media path with DTLS-SRTP (needs a\n"
        "                       unicast --remote)\n"
        "  --peer-fingerprint <hex>\n"
        "                       SHA-256 pin of the receiver certificate\n"
        "  --srtp-profile <name>\n"
        "                       SRTP protection profile (e.g. SRTP_AES128_CM_SHA1_80 or SRTP_AEAD_AES_256_GCM; requires --secure)\n"
        "  --cert <pem>         own certificate for the secure session\n"
        "  --key <pem>          own private key for the secure session\n"
        "  --print-fingerprint  print this sender's SHA-256 identity and exit\n"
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
        } else if (arg == "--loss") {
            const char* v = next("--loss"); if (!v) return false; opt.loss_pct = std::atoi(v);
        } else if (arg == "--no-fec") {
            opt.fec_enabled = false;
        } else if (arg == "--no-cc") {
            opt.congestion_enabled = false;
        } else if (arg == "--camera") {
            const char* v = next("--camera"); if (!v) return false; opt.camera = v;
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
    if (opt.width < 64 || opt.height < 64 || opt.width % 2 || opt.height % 2) {
        std::fprintf(stderr, "width/height must be even and >= 64\n");
        return false;
    }
    if (opt.fps <= 0 || opt.fps > 240) {
        std::fprintf(stderr, "fps must be 1..240\n");
        return false;
    }
    if (opt.secure && opt.peer_fingerprint.empty()) {
        std::fprintf(stderr, "--secure requires --peer-fingerprint\n");
        return false;
    }
    if (opt.secure &&
        (opt.remote_ip == "255.255.255.255" || opt.remote_ip.rfind("255.255.255", 0) == 0)) {
        std::fprintf(stderr, "--secure needs a unicast --remote (no broadcast pinning)\n");
        return false;
    }
    if (!opt.cert_file.empty() != !opt.key_file.empty()) {
        std::fprintf(stderr, "--cert and --key must be given together\n");
        return false;
    }
    if (opt.secure && opt.srtp_profile.empty()) {
        std::fprintf(stderr, "--secure requires --srtp-profile\n");
        return false;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) {
        print_usage(argv[0]);
        return 1;
    }

    if (opt.print_fingerprint) {
        std::string fingerprint_error;
        if (!on::printIdentityFingerprint(opt.cert_file, opt.key_file, &fingerprint_error)) {
            std::fprintf(stderr, "%s\n", fingerprint_error.c_str());
            return 1;
        }
        return 0;
    }

    on::SenderOptions sender;
    sender.remote_ip = opt.remote_ip;
    sender.port = opt.port;
    sender.local_port = opt.local_port;
    sender.width = opt.width;
    sender.height = opt.height;
    sender.fps = opt.fps;
    sender.bitrate = opt.bitrate;
    sender.gop = opt.gop;
    sender.stream_id = opt.stream_id;
    sender.frames = opt.frames;
    sender.duration_s = opt.duration_s;
    sender.stats_ms = opt.stats_ms;
    sender.preset = opt.preset;
    sender.loss_pct = opt.loss_pct;
    sender.fec_enabled = opt.fec_enabled;
    sender.congestion_enabled = opt.congestion_enabled;
    sender.secure = opt.secure;
    sender.peer_fingerprint = opt.peer_fingerprint;
    sender.cert_file = opt.cert_file;
    sender.key_file = opt.key_file;
    sender.srtp_profile = opt.srtp_profile;

    if (!opt.camera.empty()) {
        on::CaptureFrameSource source("camera:" + opt.camera, opt.width, opt.height, opt.fps);
        return on::run_sender(sender, source, "ON HEVC Sender");
    }

    on::PatternFrameSource source(opt.width, opt.height, opt.fps, true);
    return on::run_sender(sender, source, "ON HEVC Sender");
}

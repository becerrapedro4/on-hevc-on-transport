// ============================================================================
// ON Desktop Capture (on_capture)
// ============================================================================
// Screen, window or camera -> HEVC (libx265) -> ON fragments -> UDP.
// The ON counterpart of OMT's Desktop Capture: pick a source, point it at a
// receiver, and everything else (encode, fragmentation, heartbeat, stats) is
// the shared sender pipeline.
// ============================================================================

#include "capture_source.h"
#include "sender_pipeline.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

struct Options {
    std::string source = "screen";
    std::string remote_ip = "127.0.0.1";
    int port = 5000;
    int local_port = 0;
    int width = 1920;
    int height = 1080;
    int fps = 30;
    int bitrate = 8000000;
    int gop = 60;
    int stream_id = 1;
    int frames = 0;
    int duration_s = 0;
    int stats_ms = 1000;
    std::string preset = "ultrafast";
    bool list = false;
};

void print_usage(const char* argv0) {
    std::printf(
        "ON Desktop Capture - send a screen, a window or a camera over ON\n"
        "Usage: %s [options]\n"
        "  --source <spec>      capture source (default: screen)\n"
        "                         screen                 whole primary display\n"
        "                         screen:<x>,<y>,<w>,<h> a region of the display\n"
        "                         window:<title>         a window by title (Windows)\n"
        "                         camera:<name>          a capture device\n"
        "  --list               list the capture devices FFmpeg reports and exit\n"
        "  --remote <ip>        receiver IPv4 address (default 127.0.0.1)\n"
        "  --port <n>           receiver UDP port (default 5000)\n"
        "  --local-port <n>     local UDP port (default ephemeral)\n"
        "  --width <n>          output width (default 1920)\n"
        "  --height <n>         output height (default 1080)\n"
        "  --fps <n>            capture/encode frame rate (default 30)\n"
        "  --bitrate <bps>      target bitrate (default 8000000 = 8 Mbps)\n"
        "  --gop <n>            keyframe interval in frames (default 60)\n"
        "  --stream-id <n>      ON stream id (default 1)\n"
        "  --frames <n>         stop after n captured frames (0 = unlimited)\n"
        "  --duration <s>       stop after s seconds (0 = unlimited)\n"
        "  --preset <name>      x265 preset (default ultrafast)\n"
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
        } else if (arg == "--list") {
            opt.list = true;
        } else if (arg == "--source") {
            const char* v = next("--source"); if (!v) return false; opt.source = v;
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

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) {
        print_usage(argv[0]);
        return 1;
    }

    if (opt.list) {
        std::string error;
        const std::vector<std::string> devices = on::CaptureSource::list_devices(&error);
        std::printf("=== ON Desktop Capture: capture devices ===\n");
        if (!error.empty()) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 2;
        }
        if (devices.empty()) {
            std::printf("no capture devices reported by FFmpeg\n");
        }
        for (const std::string& device : devices) {
            std::printf("  %s\n", device.c_str());
        }
        if (!on::CaptureSource::available()) {
            std::printf("(desktop capture was not compiled in)\n");
        }
        std::printf("\nUse one with: on_capture --source camera:\"<name>\" --remote <ip>\n");
        return 0;
    }

    std::printf("=== ON Desktop Capture ===\n");
    std::printf("capture............ %s\n", opt.source.c_str());
    std::fflush(stdout);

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

    on::CaptureFrameSource source(opt.source, opt.width, opt.height, opt.fps);
    return on::run_sender(sender, source, "ON Desktop Capture");
}

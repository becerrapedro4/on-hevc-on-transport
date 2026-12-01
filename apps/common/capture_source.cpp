#include "capture_source.h"

#include "metrics.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <vector>

#ifdef ON_HAVE_AVDEVICE
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}
#endif

namespace on {

namespace {

std::string to_lower(std::string value) {
    for (char& c : value) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return value;
}

struct ParsedSpec {
    std::string kind;  // screen | window | camera | unknown
    std::string arg;
};

ParsedSpec parse_spec(const std::string& spec) {
    if (spec.empty()) return {"screen", ""};
    const size_t colon = spec.find(':');
    const std::string head =
        to_lower(colon == std::string::npos ? spec : spec.substr(0, colon));
    const std::string tail =
        colon == std::string::npos ? std::string() : spec.substr(colon + 1);

    if (head == "screen" || head == "desktop" || head == "display") return {"screen", tail};
    if (head == "window" || head == "title") return {"window", tail};
    if (head == "camera" || head == "video" || head == "device") return {"camera", tail};
    if (colon == std::string::npos &&
        (spec.find('/') != std::string::npos || spec.find('=') != std::string::npos)) {
        return {"camera", spec};
    }
    return {"unknown", ""};
}

struct Region {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool valid = false;
};

Region parse_region(const std::string& text) {
    Region region;
    if (text.empty()) return region;

    std::vector<int> numbers;
    std::string current;
    for (char c : text) {
        if (c == ',' || c == 'x' || c == '+' || c == ' ') {
            if (!current.empty()) {
                numbers.push_back(std::atoi(current.c_str()));
                current.clear();
            }
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) numbers.push_back(std::atoi(current.c_str()));

    if (numbers.size() == 4) {
        region.x = numbers[0];
        region.y = numbers[1];
        region.w = numbers[2];
        region.h = numbers[3];
        region.valid = region.w > 0 && region.h > 0;
    }
    return region;
}

}  // namespace

bool is_desktop_spec(const std::string& spec) {
    const ParsedSpec parsed = parse_spec(spec);
    return parsed.kind == "screen" || parsed.kind == "window";
}

#ifdef ON_HAVE_AVDEVICE

struct CaptureSource::Impl {
    AVFormatContext* format = nullptr;
    AVCodecContext* decoder = nullptr;
    SwsContext* scaler = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* packet = nullptr;
    int stream_index = -1;
    int width = 0;
    int height = 0;
    int fps = 30;
};

CaptureSource::~CaptureSource() { close(); }

bool CaptureSource::available() { return true; }

std::vector<std::string> CaptureSource::list_devices(std::string* error) {
    std::vector<std::string> devices;
#if defined(_WIN32)
    const char* format_name = "dshow";
    const char* device_name = "video";
#elif defined(__APPLE__)
    const char* format_name = "avfoundation";
    const char* device_name = nullptr;
#else
    const char* format_name = "v4l2";
    const char* device_name = nullptr;
#endif

    avdevice_register_all();
    const AVInputFormat* input = av_find_input_format(format_name);
    if (input == nullptr) {
        if (error) {
            *error = std::string("this FFmpeg build has no '") + format_name +
                     "' capture input";
        }
        return devices;
    }

    AVDeviceInfoList* list = nullptr;
    const int ret = avdevice_list_input_sources(input, device_name, nullptr, &list);
    if (ret < 0 || list == nullptr) {
        if (error) {
            *error = std::string("could not enumerate '") + format_name + "' devices";
        }
        return devices;
    }

    for (int i = 0; i < list->nb_devices; ++i) {
        const AVDeviceInfo* info = list->devices[i];

        // dshow enumerates audio devices too; this program only captures video.
        if (info->nb_media_types > 0) {
            bool has_video = false;
            for (int t = 0; t < info->nb_media_types; ++t) {
                if (info->media_types[t] == AVMEDIA_TYPE_VIDEO) {
                    has_video = true;
                    break;
                }
            }
            if (!has_video) continue;
        }

        std::string line = info->device_name != nullptr ? info->device_name : "";
        if (info->device_description != nullptr && *info->device_description != '\0') {
            line += "  -  ";
            line += info->device_description;
        }
        devices.push_back(line);
    }
    avdevice_free_list_devices(&list);
    return devices;
}

bool CaptureSource::open(const std::string& spec, int width, int height, int fps,
                         std::string* error) {
    close();

    const ParsedSpec parsed = parse_spec(spec);
    if (parsed.kind == "unknown") {
        if (error) *error = "unrecognised capture source '" + spec + "'";
        return false;
    }

    const bool is_camera = parsed.kind == "camera";
    std::string format_name;
    std::string filename;

#if defined(_WIN32)
    if (parsed.kind == "screen") {
        format_name = "gdigrab";
        filename = "desktop";
    } else if (parsed.kind == "window") {
        if (parsed.arg.empty()) {
            if (error) *error = "window capture needs a title, e.g. window:Notepad";
            return false;
        }
        format_name = "gdigrab";
        filename = "title=" + parsed.arg;
    } else {
        format_name = "dshow";
        if (parsed.arg.empty()) {
            if (error) {
                *error = "camera capture needs a device name, e.g. camera:Integrated Camera";
            }
            return false;
        }
        filename = parsed.arg.find('=') != std::string::npos ? parsed.arg
                                                             : "video=" + parsed.arg;
    }
#elif defined(__APPLE__)
    if (parsed.kind == "window") {
        if (error) *error = "window capture is not supported on macOS (use screen or camera)";
        return false;
    }
    format_name = "avfoundation";
    if (is_camera) {
        filename = parsed.arg.empty() ? "0" : parsed.arg;
    } else {
        filename = parsed.arg.empty() ? "Capture screen 0:none" : parsed.arg + ":none";
    }
#else
    if (parsed.kind == "window") {
        if (error) {
            *error = "window capture is not supported on Linux (use screen:<x>,<y>,<w>,<h>)";
        }
        return false;
    }
    if (is_camera) {
        format_name = "v4l2";
        filename = parsed.arg.empty() ? "/dev/video0" : parsed.arg;
    } else {
        format_name = "x11grab";
        const char* display = std::getenv("DISPLAY");
        filename = (display != nullptr && *display != '\0') ? display : ":0.0";
    }
#endif

    avdevice_register_all();
    const AVInputFormat* input = av_find_input_format(format_name.c_str());
    if (input == nullptr) {
        if (error) {
            *error = std::string("input format '") + format_name +
                     "' is not available in this FFmpeg build";
        }
        return false;
    }

    AVDictionary* options = nullptr;
    av_dict_set(&options, "framerate", std::to_string(fps).c_str(), 0);

    const Region region = is_camera ? Region{} : parse_region(parsed.arg);
    if (is_camera) {
        const std::string size = std::to_string(width) + "x" + std::to_string(height);
        av_dict_set(&options, "video_size", size.c_str(), 0);
        if (format_name == "dshow") av_dict_set(&options, "rtbufsize", "100M", 0);
    } else {
        av_dict_set(&options, "draw_mouse", "1", 0);
        if (region.valid) {
            const std::string size =
                std::to_string(region.w) + "x" + std::to_string(region.h);
#if defined(_WIN32)
            // gdigrab takes the desktop offset and crops the frame itself.
            av_dict_set(&options, "offset_x", std::to_string(region.x).c_str(), 0);
            av_dict_set(&options, "offset_y", std::to_string(region.y).c_str(), 0);
            av_dict_set(&options, "video_size", size.c_str(), 0);
#elif !defined(__APPLE__)
            // x11grab encodes the offset in the input name: :0.0+1280,0
            filename += "+" + std::to_string(region.x) + "," + std::to_string(region.y);
            av_dict_set(&options, "video_size", size.c_str(), 0);
#endif
        }
    }

    auto* impl = new Impl();
    impl->width = width;
    impl->height = height;
    impl->fps = fps;

    int ret = avformat_open_input(&impl->format, filename.c_str(), input, &options);
    av_dict_free(&options);
    if (ret < 0) {
        if (error) {
            *error = "could not open capture source '" + spec + "' (" + format_name +
                     " " + filename + ")";
        }
        delete impl;
        return false;
    }

    ret = avformat_find_stream_info(impl->format, nullptr);
    if (ret < 0) {
        if (error) *error = "could not read capture stream info";
        avformat_close_input(&impl->format);
        delete impl;
        return false;
    }

    impl->stream_index =
        av_find_best_stream(impl->format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (impl->stream_index < 0) {
        if (error) *error = "the capture source has no video stream";
        avformat_close_input(&impl->format);
        delete impl;
        return false;
    }

    AVStream* stream = impl->format->streams[impl->stream_index];
    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (codec == nullptr) {
        if (error) *error = "no decoder for the capture stream";
        avformat_close_input(&impl->format);
        delete impl;
        return false;
    }

    impl->decoder = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(impl->decoder, stream->codecpar);
    impl->decoder->thread_count = 1;
    if (avcodec_open2(impl->decoder, codec, nullptr) < 0) {
        if (error) *error = "could not open the capture decoder";
        avcodec_free_context(&impl->decoder);
        avformat_close_input(&impl->format);
        delete impl;
        return false;
    }

    impl->frame = av_frame_alloc();
    impl->packet = av_packet_alloc();
    impl_ = impl;
    description_ = format_name + " " + filename;

    std::cerr << "[capture] opened '" << spec << "' (" << format_name << " " << filename
              << ") " << stream->codecpar->width << "x" << stream->codecpar->height
              << " -> " << width << "x" << height << " I420\n";
    return true;
}

bool CaptureSource::read(std::vector<uint8_t>& i420, int64_t* timestamp_ms) {
    if (impl_ == nullptr) return false;
    Impl* impl = impl_;

    while (true) {
        const int ret = av_read_frame(impl->format, impl->packet);
        if (ret < 0) return false;
        if (impl->packet->stream_index != impl->stream_index) {
            av_packet_unref(impl->packet);
            continue;
        }
        if (avcodec_send_packet(impl->decoder, impl->packet) < 0) {
            av_packet_unref(impl->packet);
            continue;
        }
        av_packet_unref(impl->packet);
        if (avcodec_receive_frame(impl->decoder, impl->frame) < 0) continue;
        break;
    }

    AVFrame* frame = impl->frame;
    impl->scaler = sws_getCachedContext(
        impl->scaler, frame->width, frame->height,
        static_cast<AVPixelFormat>(frame->format), impl->width, impl->height,
        AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (impl->scaler == nullptr) {
        av_frame_unref(impl->frame);
        return false;
    }

    i420.resize(static_cast<size_t>(impl->width) * impl->height * 3 / 2);
    uint8_t* dst[4] = {
        i420.data(),
        i420.data() + static_cast<size_t>(impl->width) * impl->height,
        i420.data() + static_cast<size_t>(impl->width) * impl->height * 5 / 4,
        nullptr};
    int dst_linesize[4] = {impl->width, impl->width / 2, impl->width / 2, 0};
    sws_scale(impl->scaler, frame->data, frame->linesize, 0, frame->height, dst,
              dst_linesize);

    if (timestamp_ms != nullptr) *timestamp_ms = steady_ms();
    av_frame_unref(impl->frame);
    return true;
}

void CaptureSource::close() {
    if (impl_ == nullptr) return;
    Impl* impl = impl_;
    if (impl->scaler != nullptr) sws_freeContext(impl->scaler);
    if (impl->frame != nullptr) av_frame_free(&impl->frame);
    if (impl->packet != nullptr) av_packet_free(&impl->packet);
    if (impl->decoder != nullptr) avcodec_free_context(&impl->decoder);
    if (impl->format != nullptr) avformat_close_input(&impl->format);
    delete impl;
    impl_ = nullptr;
    description_.clear();
}

#else  // !ON_HAVE_AVDEVICE

struct CaptureSource::Impl {};

CaptureSource::~CaptureSource() = default;

bool CaptureSource::available() { return false; }

std::vector<std::string> CaptureSource::list_devices(std::string* error) {
    if (error) {
        *error = "desktop capture was not compiled in (libavdevice/libavformat "
                 "not found by CMake)";
    }
    return {};
}

bool CaptureSource::open(const std::string&, int, int, int, std::string* error) {
    if (error) {
        *error = "desktop capture was not compiled in (libavdevice/libavformat "
                 "not found by CMake)";
    }
    return false;
}

bool CaptureSource::read(std::vector<uint8_t>&, int64_t*) { return false; }

void CaptureSource::close() {}

#endif

}  // namespace on

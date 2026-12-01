#include "camera_source.h"

#include "metrics.h"

#include <cstring>
#include <iostream>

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

#ifdef ON_HAVE_AVDEVICE

struct CameraSource::Impl {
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

CameraSource::~CameraSource() { close(); }

bool CameraSource::available() { return true; }

bool CameraSource::open(const std::string& spec, int width, int height, int fps,
                        std::string* error) {
    close();
    auto* impl = new Impl();
    impl->width = width;
    impl->height = height;
    impl->fps = fps;

    avdevice_register_all();

    const bool is_windows_device = spec.find('=') != std::string::npos;
    const char* format_name = is_windows_device ? "dshow" : "v4l2";
    const AVInputFormat* input_format = av_find_input_format(format_name);
    if (input_format == nullptr) {
        if (error) *error = std::string("input format '") + format_name + "' not available in this FFmpeg build";
        delete impl;
        return false;
    }

    AVDictionary* options = nullptr;
    const std::string size = std::to_string(width) + "x" + std::to_string(height);
    av_dict_set(&options, "video_size", size.c_str(), 0);
    const std::string rate = std::to_string(fps);
    av_dict_set(&options, "framerate", rate.c_str(), 0);
    if (is_windows_device) {
        av_dict_set(&options, "rtbufsize", "100M", 0);
    }

    int ret = avformat_open_input(&impl->format, spec.c_str(), input_format, &options);
    av_dict_free(&options);
    if (ret < 0) {
        if (error) *error = "could not open capture device '" + spec + "'";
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

    impl->stream_index = av_find_best_stream(impl->format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (impl->stream_index < 0) {
        if (error) *error = "capture device has no video stream";
        avformat_close_input(&impl->format);
        delete impl;
        return false;
    }

    AVStream* stream = impl->format->streams[impl->stream_index];
    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (codec == nullptr) {
        if (error) *error = "no decoder for the camera stream";
        avformat_close_input(&impl->format);
        delete impl;
        return false;
    }
    impl->decoder = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(impl->decoder, stream->codecpar);
    impl->decoder->thread_count = 1;
    if (avcodec_open2(impl->decoder, codec, nullptr) < 0) {
        if (error) *error = "could not open camera decoder";
        avcodec_free_context(&impl->decoder);
        avformat_close_input(&impl->format);
        delete impl;
        return false;
    }

    impl->frame = av_frame_alloc();
    impl->packet = av_packet_alloc();
    impl_ = impl;
    std::cerr << "[camera] opened '" << spec << "' (" << format_name << ") "
              << stream->codecpar->width << "x" << stream->codecpar->height
              << " -> " << width << "x" << height << " I420\n";
    return true;
}

bool CameraSource::read(std::vector<uint8_t>& i420, int64_t* timestamp_ms) {
    if (impl_ == nullptr) return false;
    Impl* impl = impl_;

    while (true) {
        int ret = av_read_frame(impl->format, impl->packet);
        if (ret < 0) return false;
        if (impl->packet->stream_index != impl->stream_index) {
            av_packet_unref(impl->packet);
            continue;
        }
        ret = avcodec_send_packet(impl->decoder, impl->packet);
        av_packet_unref(impl->packet);
        if (ret < 0) continue;

        ret = avcodec_receive_frame(impl->decoder, impl->frame);
        if (ret < 0) continue;
        break;
    }

    AVFrame* frame = impl->frame;
    impl->scaler = sws_getCachedContext(
        impl->scaler, frame->width, frame->height,
        static_cast<AVPixelFormat>(frame->format),
        impl->width, impl->height, AV_PIX_FMT_YUV420P,
        SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (impl->scaler == nullptr) {
        av_frame_unref(impl->frame);
        return false;
    }

    i420.resize(static_cast<size_t>(impl->width) * impl->height * 3 / 2);
    uint8_t* dst[4] = {i420.data(), i420.data() + static_cast<size_t>(impl->width) * impl->height,
                       i420.data() + static_cast<size_t>(impl->width) * impl->height * 5 / 4,
                       nullptr};
    int dst_linesize[4] = {impl->width, impl->width / 2, impl->width / 2, 0};
    sws_scale(impl->scaler, frame->data, frame->linesize, 0, frame->height,
              dst, dst_linesize);

    if (timestamp_ms != nullptr) *timestamp_ms = steady_ms();
    av_frame_unref(impl->frame);
    return true;
}

void CameraSource::close() {
    if (impl_ == nullptr) return;
    Impl* impl = impl_;
    if (impl->scaler != nullptr) sws_freeContext(impl->scaler);
    if (impl->frame != nullptr) av_frame_free(&impl->frame);
    if (impl->packet != nullptr) av_packet_free(&impl->packet);
    if (impl->decoder != nullptr) avcodec_free_context(&impl->decoder);
    if (impl->format != nullptr) avformat_close_input(&impl->format);
    delete impl;
    impl_ = nullptr;
}

#else  // !ON_HAVE_AVDEVICE

struct CameraSource::Impl {};

CameraSource::~CameraSource() = default;

bool CameraSource::available() { return false; }

bool CameraSource::open(const std::string&, int, int, int, std::string* error) {
    if (error) {
        *error = "camera support was not compiled in (libavdevice/libavformat "
                 "not found by CMake)";
    }
    return false;
}

bool CameraSource::read(std::vector<uint8_t>&, int64_t*) { return false; }

void CameraSource::close() {}

#endif

}  // namespace on

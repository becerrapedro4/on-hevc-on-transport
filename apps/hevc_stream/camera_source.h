#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace on {

// Camera capture through FFmpeg's libavdevice (DirectShow on Windows,
// V4L2 on Linux). Built only when libavdevice/libavformat are available.
class CameraSource {
public:
    CameraSource() = default;
    ~CameraSource();
    CameraSource(const CameraSource&) = delete;
    CameraSource& operator=(const CameraSource&) = delete;

    // spec: on Windows "video=Integrated Camera" (dshow),
    //       on Linux "/dev/video0" (v4l2)
    bool open(const std::string& spec, int width, int height, int fps,
              std::string* error);
    // Fill i420 with a frame of width*height*3/2 bytes.
    bool read(std::vector<uint8_t>& i420, int64_t* timestamp_ms);
    void close();

    static bool available();

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace on

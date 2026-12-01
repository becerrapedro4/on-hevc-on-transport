#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace on {

// Desktop, window and camera capture through FFmpeg's libavdevice.
//
// spec:
//   screen                      whole primary display
//   screen:<x>,<y>,<w>,<h>      region of the display
//   window:<title>              a window matched by title (Windows / gdigrab)
//   camera:<name>               capture device (DirectShow name, /dev/videoN,
//                               AVFoundation index)
//
// Frames are delivered as I420 at the requested size, which is what the HEVC
// encoder expects, so callers never deal with pixel formats themselves.
class CaptureSource {
public:
    CaptureSource() = default;
    ~CaptureSource();
    CaptureSource(const CaptureSource&) = delete;
    CaptureSource& operator=(const CaptureSource&) = delete;

    bool open(const std::string& spec, int width, int height, int fps,
              std::string* error);
    // Fill i420 with a frame of width*height*3/2 bytes.
    bool read(std::vector<uint8_t>& i420, int64_t* timestamp_ms);
    void close();

    const std::string& description() const { return description_; }

    static bool available();
    // Devices known to FFmpeg for this platform's capture backend.
    static std::vector<std::string> list_devices(std::string* error);

private:
    struct Impl;
    Impl* impl_ = nullptr;
    std::string description_;
};

// True when spec describes a screen or window capture (not a camera).
bool is_desktop_spec(const std::string& spec);

}  // namespace on

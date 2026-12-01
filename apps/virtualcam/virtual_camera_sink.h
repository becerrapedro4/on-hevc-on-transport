#pragma once

#include <cstdint>
#include <stdint.h>
#include <memory>
#include <string>
#include <vector>

namespace on {
namespace virtualcam {

struct SinkOptions {
    int width = 1920;
    int height = 1080;
    int fps = 30;
    std::string pipe_name;     // Windows named pipe / macOS shm segment name
    std::string v4l2_device;    // Linux /dev/videoN
    std::string file_path;      // fallback raw I420 file
};

class Sink {
public:
    virtual ~Sink() = default;
    virtual bool open(const SinkOptions& opts, std::string* error) = 0;
    virtual bool write(const uint8_t* i420, int width, int height, int64_t timestamp_ms,
                       std::string* error) = 0;
    virtual void close() = 0;
    virtual const char* backend() const = 0;
};

// Pick the best available backend for the current platform and options.
std::unique_ptr<Sink> create_sink(const SinkOptions& opts, std::string* error);

// List v4l2loopback devices (Linux) or available pipe names.
std::vector<std::string> list_devices(std::string* error);

}  // namespace virtualcam
}  // namespace on

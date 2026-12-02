#include "virtual_camera_sink.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace on {
namespace virtualcam {

// ---------------------------------------------------------------------------
// Linux: v4l2loopback output device. Writing I420 frames to /dev/videoN makes
// the device a real virtual camera visible to any V4L2 consumer.
// ---------------------------------------------------------------------------
#if defined(__linux__)
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/videodev2.h>

class V4l2Sink : public Sink {
public:
    bool open(const SinkOptions& opts, std::string* error) override {
        device_ = opts.v4l2_device.empty() ? "/dev/video10" : opts.v4l2_device;
        width_ = opts.width;
        height_ = opts.height;
        fps_ = opts.fps;
        fd_ = ::open(device_.c_str(), O_RDWR);
        if (fd_ < 0) {
            if (error) *error = std::string("cannot open ") + device_ +
                                " (install v4l2loopback: modprobe v4l2loopback devices=1)";
            return false;
        }
        // Configure format.
        v4l2_format fmt{};
        fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
        fmt.fmt.pix.width = width_;
        fmt.fmt.pix.height = height_;
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUV420;
        fmt.fmt.pix.field = V4L2_FIELD_NONE;
        fmt.fmt.pix.bytesperline = width_;
        fmt.fmt.pix.sizeimage = width_ * height_ * 3 / 2;
        if (ioctl(fd_, VIDIOC_S_FMT, &fmt) < 0) {
            if (error) *error = "VIDIOC_S_FMT failed on " + device_;
            ::close(fd_); fd_ = -1;
            return false;
        }
        // Framerate.
        v4l2_streamparm parm{};
        parm.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
        parm.parm.output.timeperframe.numerator = 1;
        parm.parm.output.timeperframe.denominator = fps_ > 0 ? fps_ : 30;
        ioctl(fd_, VIDIOC_S_PARM, &parm);

        // Streaming on: queue a single buffer via write() path (memory-mapped
        // output). We use the simple write() interface which v4l2loopback
        // supports for OUTPUT devices.
        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
        // STREAMON may fail on write()-based output devices; non-fatal.
        ioctl(fd_, VIDIOC_STREAMON, &type);
        opened_ = true;
        return true;
    }

    bool write(const uint8_t* i420, int width, int height, int64_t /*ts*/, std::string* error) override {
        if (!opened_ || fd_ < 0) {
            if (error) *error = "sink not open";
            return false;
        }
        const size_t bytes = static_cast<size_t>(width) * height * 3 / 2;
        ssize_t written = ::write(fd_, i420, bytes);
        if (written < 0 || static_cast<size_t>(written) != bytes) {
            if (error) *error = "v4l2 write failed";
            return false;
        }
        return true;
    }

    void close() override {
        if (fd_ >= 0) {
            v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
            ioctl(fd_, VIDIOC_STREAMOFF, &type);
            ::close(fd_);
            fd_ = -1;
        }
        opened_ = false;
    }

    const char* backend() const override { return "v4l2loopback"; }

private:
    std::string device_;
    int width_ = 0, height_ = 0, fps_ = 30;
    int fd_ = -1;
    bool opened_ = false;
};
#endif

// ---------------------------------------------------------------------------
// Windows: named pipe feeder. The companion DirectShow filter
// (on_virtualcam_ds.dll) creates the actual camera device and reads I420
// frames from this pipe. This keeps the heavy COM/registration code in a
// separate, installable module while the feeder stays a normal ON app.
//
// The pipe is created in PIPE_NOWAIT mode on purpose: a live camera feeder must
// never block waiting for a consumer. When no application has the virtual
// camera open, frames are dropped (correct for real-time video) and the
// connection is retried on the next frame, so the feeder always starts.
// ---------------------------------------------------------------------------
#if defined(_WIN32)
#include <windows.h>

class NamedPipeSink : public Sink {
public:
    ~NamedPipeSink() override { close(); }

    bool open(const SinkOptions& opts, std::string* error) override {
        name_ = opts.pipe_name.empty()
                    ? "\\\\.\\pipe\\on_virtualcam"
                    : opts.pipe_name;
        width_ = opts.width;
        height_ = opts.height;
        fps_ = opts.fps > 0 ? opts.fps : 30;
        if (!create_pipe(error)) return false;
        opened_ = true;
        return true;
    }

    bool write(const uint8_t* i420, int width, int height, int64_t /*ts*/,
               std::string* error) override {
        if (!opened_ || pipe_ == INVALID_HANDLE_VALUE) {
            if (error) *error = "sink not open";
            return false;
        }
        if (!connected_ && !try_connect()) {
            if (error) *error = "waiting for a consumer (no app has the virtual camera open)";
            return false;
        }
        const size_t bytes = static_cast<size_t>(width) * height * 3 / 2;
        DWORD written = 0;
        if (!WriteFile(pipe_, i420, static_cast<DWORD>(bytes), &written, nullptr) ||
            written != bytes) {
            disconnect(error);
            return false;
        }
        return true;
    }

    void close() override {
        if (pipe_ != INVALID_HANDLE_VALUE) {
            if (connected_) DisconnectNamedPipe(pipe_);
            CloseHandle(pipe_);
            pipe_ = INVALID_HANDLE_VALUE;
        }
        connected_ = false;
        opened_ = false;
    }

    const char* backend() const override { return "named-pipe (Windows virtual camera)"; }
    bool has_consumer() const { return connected_; }

private:
    bool create_pipe(std::string* error) {
        pipe_ = CreateNamedPipeA(name_.c_str(), PIPE_ACCESS_OUTBOUND,
                                 PIPE_TYPE_BYTE | PIPE_NOWAIT,
                                 PIPE_UNLIMITED_INSTANCES,
                                 4 * 1024 * 1024, 64 * 1024, 0, nullptr);
        if (pipe_ == INVALID_HANDLE_VALUE) {
            if (error) {
                *error = "CreateNamedPipe failed (error " +
                         std::to_string(static_cast<unsigned long>(GetLastError())) + ")";
            }
            return false;
        }
        connected_ = false;
        return true;
    }

    // Non-blocking connect: TRUE only when a consumer is attached right now.
    bool try_connect() {
        if (pipe_ == INVALID_HANDLE_VALUE) return false;
        const BOOL ok = ConnectNamedPipe(pipe_, nullptr);
        const DWORD err = ok ? ERROR_SUCCESS : GetLastError();
        if (!ok && err != ERROR_PIPE_CONNECTED) {
            // ERROR_PIPE_LISTENING means "nobody yet" in nowait mode; anything
            // else means the instance is unusable and must be recreated.
            if (err != ERROR_PIPE_LISTENING && err != ERROR_NO_DATA) {
                CloseHandle(pipe_);
                pipe_ = INVALID_HANDLE_VALUE;
                std::string ignored;
                create_pipe(&ignored);
            }
            return false;
        }
        connected_ = true;
        send_header();
        return true;
    }

    void send_header() {
        // 12-byte header: width, height, fps (little-endian), then I420 frames.
        uint8_t hdr[12]{};
        uint32_t values[3] = {static_cast<uint32_t>(width_), static_cast<uint32_t>(height_),
                              static_cast<uint32_t>(fps_)};
        for (int v = 0; v < 3; ++v) {
            for (int i = 0; i < 4; ++i) {
                hdr[v * 4 + i] = static_cast<uint8_t>((values[v] >> (8 * i)) & 0xff);
            }
        }
        DWORD written = 0;
        WriteFile(pipe_, hdr, sizeof(hdr), &written, nullptr);
    }

    void disconnect(std::string* error) {
        if (connected_) DisconnectNamedPipe(pipe_);
        connected_ = false;
        if (error) *error = "consumer disconnected, waiting for a new one";
    }

    std::string name_;
    int width_ = 0, height_ = 0, fps_ = 30;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    bool opened_ = false;
    bool connected_ = false;
};
#endif

// ---------------------------------------------------------------------------
// macOS: POSIX shared memory segment consumed by a CoreMediaIO DAL plugin.
// ---------------------------------------------------------------------------
#if defined(__APPLE__)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

class ShmSink : public Sink {
public:
    bool open(const SinkOptions& opts, std::string* error) override {
        name_ = opts.pipe_name.empty() ? "/on_virtualcam" : opts.pipe_name;
        width_ = opts.width;
        height_ = opts.height;
        fps_ = opts.fps > 0 ? opts.fps : 30;
        size_ = static_cast<size_t>(width_) * height_ * 3 / 2 + 64;
        shm_unlink(name_.c_str());
        fd_ = shm_open(name_.c_str(), O_CREAT | O_RDWR, 0666);
        if (fd_ < 0) {
            if (error) *error = "shm_open failed";
            return false;
        }
        if (ftruncate(fd_, static_cast<off_t>(size_)) < 0) {
            if (error) *error = "ftruncate failed";
            ::close(fd_); fd_ = -1;
            return false;
        }
        map_ = mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
        if (map_ == MAP_FAILED) {
            if (error) *error = "mmap failed";
            ::close(fd_); fd_ = -1; map_ = nullptr;
            return false;
        }
        // Write header.
        uint32_t* hdr = static_cast<uint32_t*>(map_);
        hdr[0] = width_; hdr[1] = height_; hdr[2] = fps_;
        data_ = static_cast<uint8_t*>(map_) + 64;
        opened_ = true;
        return true;
    }

    bool write(const uint8_t* i420, int width, int height, int64_t /*ts*/, std::string* error) override {
        if (!opened_ || data_ == nullptr) {
            if (error) *error = "sink not open";
            return false;
        }
        const size_t bytes = static_cast<size_t>(width) * height * 3 / 2;
        std::memcpy(data_, i420, bytes);
        // bump a sequence counter for consumers
        uint32_t* hdr = static_cast<uint32_t*>(map_);
        ++hdr[3];
        return true;
    }

    void close() override {
        if (map_ != nullptr && map_ != MAP_FAILED) { munmap(map_, size_); map_ = nullptr; }
        if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
        shm_unlink(name_.c_str());
        opened_ = false;
    }

    const char* backend() const override { return "shared-memory (macOS CoreMediaIO DAL plugin)"; }

private:
    std::string name_;
    int width_ = 0, height_ = 0, fps_ = 30;
    size_t size_ = 0;
    int fd_ = -1;
    void* map_ = nullptr;
    uint8_t* data_ = nullptr;
    bool opened_ = false;
};
#endif

// ---------------------------------------------------------------------------
// Fallback: raw I420 file.
// ---------------------------------------------------------------------------
class FileSink : public Sink {
public:
    bool open(const SinkOptions& opts, std::string* error) override {
        path_ = opts.file_path.empty() ? "virtualcam.i420" : opts.file_path;
        file_ = std::fopen(path_.c_str(), "wb");
        if (!file_) {
            if (error) *error = "cannot open " + path_;
            return false;
        }
        opened_ = true;
        return true;
    }
    bool write(const uint8_t* i420, int width, int height, int64_t /*ts*/, std::string* error) override {
        if (!opened_ || !file_) {
            if (error) *error = "sink not open";
            return false;
        }
        const size_t bytes = static_cast<size_t>(width) * height * 3 / 2;
        if (std::fwrite(i420, 1, bytes, file_) != bytes) {
            if (error) *error = "fwrite failed";
            return false;
        }
        std::fflush(file_);
        return true;
    }
    void close() override {
        if (file_) { std::fclose(file_); file_ = nullptr; }
        opened_ = false;
    }
    const char* backend() const override { return "raw-i420-file"; }

private:
    std::string path_;
    std::FILE* file_ = nullptr;
    bool opened_ = false;
};

std::unique_ptr<Sink> create_sink(const SinkOptions& opts, std::string* error) {
#if defined(__linux__)
    if (!opts.v4l2_device.empty() || opts.pipe_name.empty()) {
        auto s = std::make_unique<V4l2Sink>();
        if (s->open(opts, error)) return s;
        // fall through
    }
#endif
#if defined(_WIN32)
    {
        auto s = std::make_unique<NamedPipeSink>();
        std::string e;
        if (s->open(opts, &e)) return s;
        if (error) *error = e;
    }
#endif
#if defined(__APPLE__)
    {
        auto s = std::make_unique<ShmSink>();
        std::string e;
        if (s->open(opts, &e)) return s;
        if (error) *error = e;
    }
#endif
    // Fallback.
    auto s = std::make_unique<FileSink>();
    if (!s->open(opts, error)) return nullptr;
    return s;
}

std::vector<std::string> list_devices(std::string* /*error*/) {
    std::vector<std::string> out;
#if defined(__linux__)
    // Common v4l2loopback device nodes.
    for (int i = 0; i < 16; ++i) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "/dev/video%d", i);
        FILE* f = std::fopen(buf, "r");
        if (f) { std::fclose(f); out.emplace_back(buf); }
    }
#endif
    return out;
}

}  // namespace virtualcam
}  // namespace on

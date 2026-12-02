#include "virtual_camera_sink.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

// ---------------------------------------------------------------------------
// ON Webcam: a DirectShow video input device built from the MIT sources in
// third_party/softcam (tshino/softcam). The DLL is shipped next to the .exe and
// registered per user, so nothing has to be installed separately and no
// administrator prompt appears.
//
// The sender protocol is just a shared memory block plus a named mutex, so ON
// implements the sender side here: the filter's watchdog sees frames, drops
// frames when nothing reads the camera, and no DLL is linked.
//
// Layout (third_party/softcam/src/softcamcore/FrameBuffer.cpp): a 24-byte header
// followed by a top-down BGR24 image of width*height*3 bytes.
// ---------------------------------------------------------------------------
namespace {

std::string exe_dir() {
    char path[MAX_PATH] = {0};
    const DWORD len = GetModuleFileNameA(nullptr, path, sizeof(path));
    if (len == 0) return ".";
    std::string full(path, len);
    const size_t cut = full.find_last_of("\\/");
    return cut == std::string::npos ? "." : full.substr(0, cut);
}

bool reg_string(HKEY root, const std::string& path, const char* value,
                const std::string& data) {
    HKEY key = nullptr;
    if (RegCreateKeyExA(root, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const bool ok =
        RegSetValueExA(key, value, 0, REG_SZ, reinterpret_cast<const BYTE*>(data.c_str()),
                       static_cast<DWORD>(data.size() + 1)) == ERROR_SUCCESS;
    RegCloseKey(key);
    return ok;
}

// Registers on_webcam.dll for the current user only: COM finds in-process
// servers in HKCU\Software\Classes and the DirectShow device enumerator reads
// that merged view, so no elevation is needed.
bool register_webcam(std::string* error) {
    static bool done = false;
    static std::string last_error;
    if (done) return true;

    const std::string dll = exe_dir() + "\\on_webcam.dll";
    if (GetFileAttributesA(dll.c_str()) == INVALID_FILE_ATTRIBUTES) {
        last_error = "on_webcam.dll no esta junto al ejecutable";
        if (error) *error = last_error;
        return false;
    }

    const char* clsid = "{AEF3B972-5FA5-4647-9571-358EB472BC9E}";
    const char* category = "{860BB310-5D01-11d0-BD3B-00A0C911CE86}";  // video input
    const std::string clsid_key = std::string("Software\\Classes\\CLSID\\") + clsid;
    const std::string instance =
        std::string("Software\\Classes\\CLSID\\") + category + "\\Instance\\" + clsid;

    bool ok = reg_string(HKEY_CURRENT_USER, clsid_key, nullptr, "ON Webcam");
    ok = reg_string(HKEY_CURRENT_USER, clsid_key + "\\InprocServer32", nullptr, dll) && ok;
    ok = reg_string(HKEY_CURRENT_USER, clsid_key + "\\InprocServer32", "ThreadingModel",
                    "Both") && ok;
    ok = reg_string(HKEY_CURRENT_USER, instance, nullptr, "ON Webcam") && ok;
    ok = reg_string(HKEY_CURRENT_USER, instance, "CLSID", clsid) && ok;
    if (!ok) {
        last_error = "no se pudo escribir el registro de ON Webcam";
        if (error) *error = last_error;
        return false;
    }
    done = true;
    return true;
}

}  // namespace

class SoftcamSink : public Sink {
public:
    ~SoftcamSink() override { close(); }

    bool open(const SinkOptions& opts, std::string* error) override {
        std::string reg_error;
        if (!register_webcam(&reg_error)) {
            if (error) *error = reg_error;
            return false;
        }
        width_ = opts.width & ~3;   // the filter requires multiples of four
        height_ = opts.height & ~3;
        fps_ = opts.fps > 0 ? opts.fps : 30;
        if (width_ < 4 || height_ < 4) {
            if (error) *error = "ON Webcam needs at least a 4x4 image";
            return false;
        }
        const size_t image_size = static_cast<size_t>(width_) * height_ * 3;
        const size_t total = sizeof(Header) + image_size;

        mapping_ = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                      static_cast<DWORD>(total >> 32),
                                      static_cast<DWORD>(total & 0xFFFFFFFFu),
                                      kSharedMemoryName);
        const bool created = mapping_ != nullptr;
        if (mapping_ == nullptr) {
            mapping_ = OpenFileMappingA(FILE_MAP_READ | FILE_MAP_WRITE, FALSE,
                                        kSharedMemoryName);
        }
        if (mapping_ == nullptr) {
            if (error) *error = "ON Webcam shared memory unavailable";
            return false;
        }
        view_ = static_cast<uint8_t*>(MapViewOfFile(mapping_, FILE_MAP_READ | FILE_MAP_WRITE,
                                                    0, 0, total));
        if (view_ == nullptr) {
            if (error) *error = "ON Webcam MapViewOfFile failed";
            close();
            return false;
        }
        mutex_ = CreateMutexA(nullptr, FALSE, kMutexName);
        bgr_.assign(image_size, 0);

        {
            Lock lock(mutex_);
            Header* h = header();
            if (created) {
                h->frame_counter = 0;
                h->connected_min_version = 0;
            }
            h->image_offset = static_cast<uint32_t>(sizeof(Header));
            h->width = static_cast<uint16_t>(width_);
            h->height = static_cast<uint16_t>(height_);
            h->framerate = static_cast<float>(fps_);
            h->is_active = 1;
            h->sender_heartbeat = 0;
        }
        opened_ = true;
        return true;
    }

    bool write(const uint8_t* i420, int width, int height, int64_t /*ts*/, std::string* error) override {
        if (!opened_ || view_ == nullptr) {
            if (error) *error = "sink not open";
            return false;
        }
        const int w = width < width_ ? width & ~3 : width_;
        const int h = height < height_ ? height & ~3 : height_;
        convert(i420, width, height, w, h);

        Lock lock(mutex_);
        Header* frame = header();
        frame->image_offset = static_cast<uint32_t>(sizeof(Header));
        frame->width = static_cast<uint16_t>(w);
        frame->height = static_cast<uint16_t>(h);
        frame->framerate = static_cast<float>(fps_);
        frame->is_active = 1;
        std::memcpy(view_ + frame->image_offset, bgr_.data(),
                    static_cast<size_t>(w) * h * 3);
        ++frame->frame_counter;
        // The DLL's watchdog expects the sender to keep this ticking, which a
        // live frame at camera rate does by itself.
        frame->sender_heartbeat = static_cast<uint8_t>(frame->sender_heartbeat + 1);
        return true;
    }

    void close() override {
        if (view_ != nullptr && mutex_ != nullptr) {
            Lock lock(mutex_);
            header()->is_active = 0;
        }
        if (view_ != nullptr) {
            UnmapViewOfFile(view_);
            view_ = nullptr;
        }
        if (mutex_ != nullptr) {
            CloseHandle(mutex_);
            mutex_ = nullptr;
        }
        if (mapping_ != nullptr) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
        opened_ = false;
    }

    const char* backend() const override { return "on-webcam (DirectShow ON Webcam)"; }

private:
    struct Header {
        uint32_t image_offset;
        uint16_t width;
        uint16_t height;
        float framerate;
        uint8_t is_active;
        uint8_t connected_min_version;
        uint8_t sender_heartbeat;
        uint8_t receiver_heartbeat;
        uint64_t frame_counter;
    };
    static_assert(sizeof(Header) == 24, "ON Webcam header must match the DLL layout");

    struct Lock {
        explicit Lock(HANDLE handle) : handle_(handle) {
            if (handle_ != nullptr) WaitForSingleObject(handle_, INFINITE);
        }
        ~Lock() {
            if (handle_ != nullptr) ReleaseMutex(handle_);
        }
        HANDLE handle_;
    };

    static constexpr const char* kSharedMemoryName = "ON Webcam/SharedMemory";
    static constexpr const char* kMutexName = "ON Webcam/NamedMutex";

    Header* header() { return reinterpret_cast<Header*>(view_); }

    // I420 (BT.601) -> BGR24, top-down, cropped to w x h.
    void convert(const uint8_t* i420, int width, int height, int w, int h) {
        const uint8_t* y_plane = i420;
        const uint8_t* u_plane = i420 + static_cast<size_t>(width) * height;
        const uint8_t* v_plane = u_plane + (static_cast<size_t>(width) * height) / 4;
        for (int row = 0; row < h; ++row) {
            uint8_t* dst = bgr_.data() + static_cast<size_t>(row) * width_ * 3;
            const uint8_t* y_row = y_plane + static_cast<size_t>(row) * width;
            const uint8_t* u_row = u_plane + static_cast<size_t>(row / 2) * (width / 2);
            const uint8_t* v_row = v_plane + static_cast<size_t>(row / 2) * (width / 2);
            for (int col = 0; col < w; ++col) {
                const int c = static_cast<int>(y_row[col]) - 16;
                const int d = static_cast<int>(u_row[col / 2]) - 128;
                const int e = static_cast<int>(v_row[col / 2]) - 128;
                int r = (298 * c + 409 * e + 128) >> 8;
                int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
                int b = (298 * c + 516 * d + 128) >> 8;
                dst[col * 3 + 0] = static_cast<uint8_t>(b < 0 ? 0 : (b > 255 ? 255 : b));
                dst[col * 3 + 1] = static_cast<uint8_t>(g < 0 ? 0 : (g > 255 ? 255 : g));
                dst[col * 3 + 2] = static_cast<uint8_t>(r < 0 ? 0 : (r > 255 ? 255 : r));
            }
        }
    }

    int width_ = 0, height_ = 0, fps_ = 30;
    HANDLE mapping_ = nullptr;
    HANDLE mutex_ = nullptr;
    uint8_t* view_ = nullptr;
    std::vector<uint8_t> bgr_;
    bool opened_ = false;
};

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
        auto s = std::make_unique<SoftcamSink>();
        std::string e;
        if (s->open(opts, &e)) return s;
        if (error) *error = e;
    }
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

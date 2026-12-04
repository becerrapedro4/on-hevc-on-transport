// Puente JNI entre Kotlin y Open Media Transport (ON 1.0).
//
// Emisor: escucha TCP (puerto 6400 y siguientes), acepta suscriptores que envían
// <ONSubscribe .../>, comprime el cuadro con el codec VMX y lo escribe a cada uno.
// Receptor: se conecta al emisor anunciado, se suscribe a vídeo y audio, y
// decodifica los cuadros VMX a RGBA / PCM float intercalado.
//
// El formato en el cable sigue libonnet (MIT): cabecera de 16 bytes
// (version, tipo, timestamp, metadataLength, dataLength), cabecera de vídeo de
// 32 bytes y cabecera de audio de 24 bytes, todo little-endian.

#include <jni.h>
#include <android/log.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "vmx/vmxcodec.h"

#define TAG "OnBridge"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

namespace {

constexpr uint8_t kVersion = 1;
constexpr uint8_t kFrameMetadata = 1;
constexpr uint8_t kFrameVideo = 2;
constexpr uint8_t kFrameAudio = 4;

constexpr int32_t kCodecVMX1 = 0x31584D56;  // "VMX1"
constexpr int32_t kCodecFPA1 = 0x31415046;  // "FPA1", audio float planar

constexpr int kHeaderSize = 16;
constexpr int kVideoExtSize = 32;
constexpr int kAudioExtSize = 24;
constexpr int kPortFirst = 6400;
constexpr int kPortLast = 6410;
constexpr int kSendTimeoutMs = 800;

constexpr int32_t kColorSpaceBT601 = 601;
constexpr int32_t kColorSpaceBT709 = 709;

#pragma pack(push, 1)
struct FrameHeader {
    uint8_t version;
    uint8_t frameType;
    int64_t timestamp;
    uint16_t metadataLength;
    int32_t dataLength;
};

struct VideoExtHeader {
    int32_t codec;
    int32_t width;
    int32_t height;
    int32_t frameRateN;
    int32_t frameRateD;
    float aspectRatio;
    int32_t flags;
    int32_t colorSpace;
};

struct AudioExtHeader {
    int32_t codec;
    int32_t sampleRate;
    int32_t samplesPerChannel;
    int32_t channels;
    uint32_t activeChannels;
    int32_t reserved1;
};
#pragma pack(pop)

static_assert(sizeof(FrameHeader) == kHeaderSize, "cabecera ON de 16 bytes");
static_assert(sizeof(VideoExtHeader) == kVideoExtSize, "cabecera de vídeo de 32 bytes");
static_assert(sizeof(AudioExtHeader) == kAudioExtSize, "cabecera de audio de 24 bytes");

int64_t now100ns() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count() / 100;
}

// ------------------------------------------------------------- utilidades --

bool writeAll(int fd, const uint8_t *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n > 0) {
            sent += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && (errno == EINTR)) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            // El par dejó de drenar: es un suscriptor muerto, no un frame perdido.
            return false;
        }
        return false;
    }
    return true;
}

// Espera a que el socket acepte escritura, con techo de tiempo.
bool waitWritable(int fd, int timeoutMs) {
    pollfd p{fd, POLLOUT, 0};
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                              deadline - std::chrono::steady_clock::now())
                              .count();
        if (left <= 0) return false;
        const int rc = ::poll(&p, 1, static_cast<int>(left));
        if (rc > 0) return (p.revents & (POLLOUT | POLLERR | POLLHUP)) != 0;
        if (rc == 0) return false;
        if (errno != EINTR) return false;
    }
}

// Lectura exacta con vencimiento: devuelve true sólo si llenó el búfer.
bool readExact(int fd, uint8_t *data, size_t len, int timeoutMs) {
    size_t got = 0;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (got < len) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                              deadline - std::chrono::steady_clock::now())
                              .count();
        if (left <= 0) return false;
        pollfd p{fd, POLLIN, 0};
        const int rc = ::poll(&p, 1, static_cast<int>(left));
        if (rc == 0) return false;
        if (rc < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) return false;
        const ssize_t n = ::recv(fd, data + got, len - got, 0);
        if (n > 0) {
            got += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        return false;
    }
    return true;
}

bool isSubscribed(const std::string &xml, const char *what) {
    const std::string needle = std::string(what) + "=\"true\"";
    return xml.find(needle) != std::string::npos;
}

// --------------------------------------------------------------- emisor ----

struct Subscriber {
    int fd = -1;
    std::mutex writeMutex;
    std::atomic<bool> video{false};
    std::atomic<bool> audio{false};
    std::atomic<bool> alive{true};
};

struct Sender {
    int listenFd = -1;
    int port = 0;
    std::mutex subsMutex;
    std::vector<std::shared_ptr<Subscriber>> subs;
    std::atomic<bool> running{true};
    std::thread acceptThread;

    std::mutex encodeMutex;
    VMX_INSTANCE *encoder = nullptr;
    int encodeWidth = 0;
    int encodeHeight = 0;

    std::vector<uint8_t> sendBuffer;
    std::vector<uint8_t> encodedBuffer;
    std::vector<uint8_t> rgbaScratch;
    std::vector<float> planarScratch;
};

void dropSubscriber(Sender *sender, const std::shared_ptr<Subscriber> &sub) {
    bool expected = true;
    if (!sub->alive.compare_exchange_strong(expected, false)) return;
    ::shutdown(sub->fd, SHUT_RDWR);
    ::close(sub->fd);
    std::lock_guard<std::mutex> guard(sender->subsMutex);
    auto &list = sender->subs;
    list.erase(std::remove(list.begin(), list.end(), sub), list.end());
}

// Hilo por suscriptor: lee sus comandos de metadata (suscripciones).
void subscriberReader(Sender *sender, std::shared_ptr<Subscriber> sub) {
    std::vector<uint8_t> payload;
    for (;;) {
        FrameHeader header{};
        if (!readExact(sub->fd, reinterpret_cast<uint8_t *>(&header), kHeaderSize, 30000)) break;
        if (header.version != kVersion) break;
        if (header.frameType != kFrameMetadata) break;
        if (header.dataLength < 0 || header.dataLength > 65536) break;
        payload.resize(static_cast<size_t>(header.dataLength) + 1);
        if (header.dataLength > 0 &&
            !readExact(sub->fd, payload.data(), static_cast<size_t>(header.dataLength), 5000)) {
            break;
        }
        payload[static_cast<size_t>(header.dataLength)] = 0;
        const std::string xml(reinterpret_cast<char *>(payload.data()));
        if (isSubscribed(xml, "Video")) sub->video = true;
        if (isSubscribed(xml, "Audio")) sub->audio = true;
    }
    dropSubscriber(sender, sub);
}

void acceptLoop(Sender *sender) {
    while (sender->running) {
        pollfd p{sender->listenFd, POLLIN, 0};
        const int rc = ::poll(&p, 1, 300);
        if (rc <= 0) continue;
        const int fd = ::accept(sender->listenFd, nullptr, nullptr);
        if (fd < 0) continue;
        int one = 1;
        ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        int buffer = 1 << 20;
        ::setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buffer, sizeof(buffer));
        auto sub = std::make_shared<Subscriber>();
        sub->fd = fd;
        {
            std::lock_guard<std::mutex> guard(sender->subsMutex);
            sender->subs.push_back(sub);
        }
        std::thread(subscriberReader, sender, sub).detach();
        LOGI("Suscriptor ON conectado (%zu en total)", sender->subs.size());
    }
}

void broadcast(Sender *sender, uint8_t type, const void *ext, size_t extLen,
               const void *data, size_t dataLen) {
    std::vector<std::shared_ptr<Subscriber>> targets;
    {
        std::lock_guard<std::mutex> guard(sender->subsMutex);
        for (auto &sub : sender->subs) {
            const bool wanted = (type == kFrameVideo && sub->video.load()) ||
                                (type == kFrameAudio && sub->audio.load()) ||
                                type == kFrameMetadata;
            if (wanted && sub->alive) targets.push_back(sub);
        }
    }
    if (targets.empty()) return;

    FrameHeader header{};
    header.version = kVersion;
    header.frameType = type;
    header.timestamp = now100ns();
    header.metadataLength = 0;
    header.dataLength = static_cast<int32_t>(extLen + dataLen);

    sender->sendBuffer.resize(kHeaderSize + extLen + dataLen);
    std::memcpy(sender->sendBuffer.data(), &header, kHeaderSize);
    if (extLen > 0) std::memcpy(sender->sendBuffer.data() + kHeaderSize, ext, extLen);
    if (dataLen > 0) {
        std::memcpy(sender->sendBuffer.data() + kHeaderSize + extLen, data, dataLen);
    }

    for (auto &sub : targets) {
        std::unique_lock<std::mutex> lock(sub->writeMutex, std::try_to_lock);
        if (!lock.owns_lock()) continue;  // ya hay un frame saliendo: se descarta éste
        if (!waitWritable(sub->fd, kSendTimeoutMs)) {
            dropSubscriber(sender, sub);
            continue;
        }
        if (!writeAll(sub->fd, sender->sendBuffer.data(), sender->sendBuffer.size())) {
            dropSubscriber(sender, sub);
        }
    }
}

VMX_INSTANCE *ensureEncoder(Sender *sender, int width, int height) {
    if (sender->encoder && sender->encodeWidth == width && sender->encodeHeight == height) {
        return sender->encoder;
    }
    if (sender->encoder) VMX_Destroy(sender->encoder);
    VMX_SIZE size{width, height};
    // El perfil ON_SQ es el que usa libonnet por defecto para 1080p.
    sender->encoder = VMX_Create(size, VMX_PROFILE_ON_SQ, VMX_COLORSPACE_UNDEFINED);
    sender->encodeWidth = width;
    sender->encodeHeight = height;
    return sender->encoder;
}

bool hasVideoSubscribers(Sender *sender) {
    std::lock_guard<std::mutex> guard(sender->subsMutex);
    for (auto &sub : sender->subs) {
        if (sub->alive && sub->video.load()) return true;
    }
    return false;
}

bool hasAudioSubscribers(Sender *sender) {
    std::lock_guard<std::mutex> guard(sender->subsMutex);
    for (auto &sub : sender->subs) {
        if (sub->alive && sub->audio.load()) return true;
    }
    return false;
}

// ------------------------------------------------------------- receptor ----

struct Receiver {
    int fd = -1;
    std::mutex mutex;

    VMX_INSTANCE *decoder = nullptr;
    int decodeWidth = 0;
    int decodeHeight = 0;

    std::vector<uint8_t> payload;
    std::vector<uint8_t> encoded;
};

int connectTo(const std::string &host, int port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *result = nullptr;
    const std::string service = std::to_string(port);
    if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &result) != 0) return -1;

    int fd = -1;
    for (addrinfo *it = result; it != nullptr; it = it->ai_next) {
        fd = ::socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) continue;
        if (::connect(fd, it->ai_addr, it->ai_addrlen) == 0) break;
        ::close(fd);
        fd = -1;
    }
    ::freeaddrinfo(result);
    if (fd < 0) return -1;

    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    int buffer = 8 << 20;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &buffer, sizeof(buffer));
    return fd;
}

// El receptor pide vídeo y audio: el emisor no manda nada hasta recibirlo.
bool sendSubscribe(int fd, const char *what) {
    const std::string xml = std::string("<ONSubscribe ") + what + "=\"true\" />";
    FrameHeader header{};
    header.version = kVersion;
    header.frameType = kFrameMetadata;
    header.timestamp = now100ns();
    header.metadataLength = static_cast<uint16_t>(xml.size() + 1);
    header.dataLength = static_cast<int32_t>(xml.size() + 1);

    std::vector<uint8_t> buffer(kHeaderSize + header.dataLength);
    std::memcpy(buffer.data(), &header, kHeaderSize);
    std::memcpy(buffer.data() + kHeaderSize, xml.c_str(), xml.size() + 1);
    return writeAll(fd, buffer.data(), buffer.size());
}

// "on://host:6400", "host:6400" o sólo "host" (puerto 6400 por defecto).
bool parseAddress(const std::string &raw, std::string *host, int *port) {
    std::string value = raw;
    const std::string prefix = "on://";
    if (value.rfind(prefix, 0) == 0) value = value.substr(prefix.size());
    if (value.empty()) return false;
    const size_t colon = value.rfind(':');
    if (colon == std::string::npos) {
        *host = value;
        *port = kPortFirst;
        return true;
    }
    *host = value.substr(0, colon);
    *port = atoi(value.c_str() + colon + 1);
    if (*port <= 0) *port = kPortFirst;
    return !host->empty();
}

}  // namespace

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_on_mobile_on_OnNative_init(JNIEnv *, jobject) {
    return JNI_TRUE;
}

JNIEXPORT jstring JNICALL
Java_com_on_mobile_on_OnNative_sdkVersion(JNIEnv *env, jobject) {
    return env->NewStringUTF("ON 1.0");
}

// ---------------------------------------------------------------- emisor ---

JNIEXPORT jlong JNICALL
Java_com_on_mobile_on_OnNative_sendCreate(JNIEnv *env, jobject, jstring name) {
    auto *sender = new Sender();

    int fd = -1;
    for (int port = kPortFirst; port <= kPortLast && fd < 0; ++port) {
        const int candidate = ::socket(AF_INET, SOCK_STREAM, 0);
        if (candidate < 0) break;
        int one = 1;
        ::setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        address.sin_port = htons(static_cast<uint16_t>(port));
        if (::bind(candidate, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0 &&
            ::listen(candidate, 8) == 0) {
            fd = candidate;
            sender->port = port;
        } else {
            ::close(candidate);
        }
    }
    if (fd < 0) {
        LOGE("No se pudo abrir el puerto ON (%d-%d)", kPortFirst, kPortLast);
        delete sender;
        return 0;
    }

    sender->listenFd = fd;
    sender->acceptThread = std::thread(acceptLoop, sender);

    if (name) {
        const char *utf = env->GetStringUTFChars(name, nullptr);
        LOGI("Fuente ON «%s» en el puerto %d", utf ? utf : "", sender->port);
        if (utf) env->ReleaseStringUTFChars(name, utf);
    }
    return reinterpret_cast<jlong>(sender);
}

JNIEXPORT jint JNICALL
Java_com_on_mobile_on_OnNative_sendPort(JNIEnv *, jobject, jlong handle) {
    auto *sender = reinterpret_cast<Sender *>(handle);
    return sender ? sender->port : 0;
}

JNIEXPORT void JNICALL
Java_com_on_mobile_on_OnNative_sendVideo(JNIEnv *env, jobject, jlong handle,
                                               jbyteArray rgba, jint width, jint height,
                                               jint fpsNum, jint fpsDen) {
    auto *sender = reinterpret_cast<Sender *>(handle);
    if (!sender || width <= 0 || height <= 0) return;
    if (env->GetArrayLength(rgba) < static_cast<jsize>(width) * height * 4) return;
    if (!hasVideoSubscribers(sender)) return;

    std::lock_guard<std::mutex> guard(sender->encodeMutex);
    VMX_INSTANCE *encoder = ensureEncoder(sender, width, height);
    if (!encoder) return;

    // VMX espera BGRA, que es el orden nativo del Bitmap ARGB_8888 de Android.
    const size_t pixels = static_cast<size_t>(width) * height;
    sender->rgbaScratch.resize(pixels * 4);
    env->GetByteArrayRegion(rgba, 0, static_cast<jsize>(pixels * 4),
                            reinterpret_cast<jbyte *>(sender->rgbaScratch.data()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return;
    }
    // El Bitmap ARGB_8888 de Android ya está en memoria como BGRA (little-endian),
    // que es lo que espera VMX: no hace falta intercambiar R y B (hacerlo
    // dejaba los colores azules en el receptor).

    if (VMX_EncodeBGRA(encoder, sender->rgbaScratch.data(), width * 4, 0) != VMX_ERR_OK) return;

    // Búfer propio: broadcast() reutiliza sendBuffer y copiaría desde sí mismo.
    sender->encodedBuffer.resize(static_cast<size_t>(width) * height * 4 + 1024);
    const int length = VMX_SaveTo(encoder, sender->encodedBuffer.data(),
                                  static_cast<int>(sender->encodedBuffer.size()));
    if (length <= 0) return;

    VideoExtHeader ext{};
    ext.codec = kCodecVMX1;
    ext.width = width;
    ext.height = height;
    ext.frameRateN = fpsNum > 0 ? fpsNum : 30;
    ext.frameRateD = fpsDen > 0 ? fpsDen : 1;
    ext.aspectRatio = static_cast<float>(width) / static_cast<float>(height);
    ext.flags = 0;
    ext.colorSpace = height >= 720 ? kColorSpaceBT709 : kColorSpaceBT601;

    broadcast(sender, kFrameVideo, &ext, sizeof(ext), sender->encodedBuffer.data(),
              static_cast<size_t>(length));
}

JNIEXPORT void JNICALL
Java_com_on_mobile_on_OnNative_sendAudio(JNIEnv *env, jobject, jlong handle,
                                               jfloatArray pcm, jint samples,
                                               jint channels, jint sampleRate) {
    auto *sender = reinterpret_cast<Sender *>(handle);
    if (!sender || samples <= 0 || channels <= 0 || sampleRate <= 0) return;
    if (env->GetArrayLength(pcm) < static_cast<jsize>(samples) * channels) return;
    if (!hasAudioSubscribers(sender)) return;

    std::lock_guard<std::mutex> guard(sender->encodeMutex);
    const size_t total = static_cast<size_t>(samples) * channels;
    sender->planarScratch.resize(total);
    env->GetFloatArrayRegion(pcm, 0, static_cast<jsize>(total), sender->planarScratch.data());
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return;
    }

    // FPA1 guarda audio float planar y omite los canales en silencio.
    std::vector<float> planar(total);
    uint32_t active = 0;
    size_t out = 0;
    for (int ch = 0; ch < channels; ++ch) {
        bool silent = true;
        for (int i = 0; i < samples; ++i) {
            const float value = sender->planarScratch[static_cast<size_t>(i) * channels + ch];
            if (value != 0.0f) silent = false;
        }
        if (silent) continue;
        active |= (1u << ch);
        for (int i = 0; i < samples; ++i) {
            planar[out++] = sender->planarScratch[static_cast<size_t>(i) * channels + ch];
        }
    }
    if (out == 0) return;

    AudioExtHeader ext{};
    ext.codec = kCodecFPA1;
    ext.sampleRate = sampleRate;
    ext.samplesPerChannel = samples;
    ext.channels = channels;
    ext.activeChannels = active;
    ext.reserved1 = 0;

    broadcast(sender, kFrameAudio, &ext, sizeof(ext), planar.data(), out * sizeof(float));
}

JNIEXPORT jint JNICALL
Java_com_on_mobile_on_OnNative_sendConnections(JNIEnv *, jobject, jlong handle) {
    auto *sender = reinterpret_cast<Sender *>(handle);
    if (!sender) return 0;
    std::lock_guard<std::mutex> guard(sender->subsMutex);
    int count = 0;
    for (auto &sub : sender->subs) {
        if (sub->alive) ++count;
    }
    return count;
}

JNIEXPORT void JNICALL
Java_com_on_mobile_on_OnNative_sendDestroy(JNIEnv *, jobject, jlong handle) {
    auto *sender = reinterpret_cast<Sender *>(handle);
    if (!sender) return;

    sender->running = false;
    if (sender->listenFd >= 0) ::shutdown(sender->listenFd, SHUT_RDWR);
    if (sender->acceptThread.joinable()) sender->acceptThread.join();
    if (sender->listenFd >= 0) ::close(sender->listenFd);

    std::vector<std::shared_ptr<Subscriber>> subs;
    {
        std::lock_guard<std::mutex> guard(sender->subsMutex);
        subs.swap(sender->subs);
    }
    for (auto &sub : subs) {
        sub->alive = false;
        ::shutdown(sub->fd, SHUT_RDWR);
        ::close(sub->fd);
    }
    if (sender->encoder) VMX_Destroy(sender->encoder);
    delete sender;
}

// -------------------------------------------------------------- receptor ---

JNIEXPORT jlong JNICALL
Java_com_on_mobile_on_OnNative_recvCreate(JNIEnv *env, jobject, jstring name,
                                                jstring url, jboolean /*lowBandwidth*/) {
    if (!url) return 0;
    const char *utf = env->GetStringUTFChars(url, nullptr);
    std::string raw = utf ? utf : "";
    if (utf) env->ReleaseStringUTFChars(url, utf);

    std::string host;
    int port = kPortFirst;
    if (!parseAddress(raw, &host, &port)) return 0;

    const int fd = connectTo(host, port);
    if (fd < 0) {
        LOGE("No se pudo conectar a %s:%d", host.c_str(), port);
        return 0;
    }
    if (!sendSubscribe(fd, "Video") || !sendSubscribe(fd, "Audio")) {
        ::close(fd);
        return 0;
    }

    auto *receiver = new Receiver();
    receiver->fd = fd;
    LOGI("Receptor ON conectado a %s:%d", host.c_str(), port);
    return reinterpret_cast<jlong>(receiver);
}

JNIEXPORT jintArray JNICALL
Java_com_on_mobile_on_OnNative_recvPoll(JNIEnv *env, jobject, jlong handle,
                                              jbyteArray rgba, jfloatArray pcm,
                                              jint timeoutMs) {
    auto *receiver = reinterpret_cast<Receiver *>(handle);
    if (!receiver) return nullptr;

    std::lock_guard<std::mutex> guard(receiver->mutex);
    int32_t out[6] = {0, 0, 0, 0, 0, 0};

    FrameHeader header{};
    if (!readExact(receiver->fd, reinterpret_cast<uint8_t *>(&header), kHeaderSize, timeoutMs)) {
        jintArray none = env->NewIntArray(6);
        if (none) env->SetIntArrayRegion(none, 0, 6, out);
        return none;
    }
    if (header.version != kVersion || header.dataLength < 0) {
        jintArray none = env->NewIntArray(6);
        if (none) env->SetIntArrayRegion(none, 0, 6, out);
        return none;
    }

    receiver->payload.resize(static_cast<size_t>(header.dataLength));
    if (header.dataLength > 0 &&
        !readExact(receiver->fd, receiver->payload.data(),
                   static_cast<size_t>(header.dataLength), 2000)) {
        jintArray none = env->NewIntArray(6);
        if (none) env->SetIntArrayRegion(none, 0, 6, out);
        return none;
    }

    if (header.frameType == kFrameVideo &&
        header.dataLength >= static_cast<int32_t>(kVideoExtSize)) {
        VideoExtHeader ext{};
        std::memcpy(&ext, receiver->payload.data(), kVideoExtSize);
        const uint8_t *data = receiver->payload.data() + kVideoExtSize;
        const size_t dataLen = static_cast<size_t>(header.dataLength) - kVideoExtSize;
        out[1] = ext.width;
        out[2] = ext.height;
        if (ext.codec == kCodecVMX1 && ext.width > 0 && ext.height > 0) {
            const size_t needed = static_cast<size_t>(ext.width) * ext.height * 4;
            if (static_cast<size_t>(env->GetArrayLength(rgba)) >= needed) {
                if (!receiver->decoder || receiver->decodeWidth != ext.width ||
                    receiver->decodeHeight != ext.height) {
                    if (receiver->decoder) VMX_Destroy(receiver->decoder);
                    VMX_SIZE size{ext.width, ext.height};
                    receiver->decoder =
                        VMX_Create(size, VMX_PROFILE_ON_SQ, VMX_COLORSPACE_UNDEFINED);
                    receiver->decodeWidth = ext.width;
                    receiver->decodeHeight = ext.height;
                }
                jbyte *dst = env->GetByteArrayElements(rgba, nullptr);
                if (dst) {
                    if (receiver->decoder &&
                        VMX_LoadFrom(receiver->decoder, const_cast<uint8_t *>(data),
                                     static_cast<int>(dataLen)) == VMX_ERR_OK &&
                        VMX_DecodeBGRA(receiver->decoder,
                                       reinterpret_cast<uint8_t *>(dst),
                                       ext.width * 4) == VMX_ERR_OK) {
                        out[0] = 1;
                    }
                    env->ReleaseByteArrayElements(rgba, dst, 0);
                }
            } else {
                // 7 = el cuadro no entra en el búfer: Kotlin lo agranda y reintenta.
                out[0] = 7;
            }
        }
    } else if (header.frameType == kFrameAudio &&
               header.dataLength >= static_cast<int32_t>(kAudioExtSize)) {
        AudioExtHeader ext{};
        std::memcpy(&ext, receiver->payload.data(), kAudioExtSize);
        const float *planar = reinterpret_cast<const float *>(receiver->payload.data() + kAudioExtSize);
        const int samples = ext.samplesPerChannel;
        const int channels = ext.channels;
        if (samples > 0 && channels > 0 &&
            env->GetArrayLength(pcm) >= static_cast<jsize>(samples) * channels) {
            jfloat *dst = env->GetFloatArrayElements(pcm, nullptr);
            if (dst) {
                size_t read = 0;
                for (int ch = 0; ch < channels; ++ch) {
                    const bool active = (ext.activeChannels & (1u << ch)) != 0;
                    for (int i = 0; i < samples; ++i) {
                        float value = 0.0f;
                        if (active) value = planar[read + static_cast<size_t>(i)];
                        dst[static_cast<size_t>(i) * channels + ch] = value;
                    }
                    if (active) read += static_cast<size_t>(samples);
                }
                env->ReleaseFloatArrayElements(pcm, dst, 0);
                out[0] = 2;
                out[3] = samples;
                out[4] = channels;
                out[5] = ext.sampleRate;
            }
        }
    }

    jintArray result = env->NewIntArray(6);
    if (!result) return nullptr;
    env->SetIntArrayRegion(result, 0, 6, out);
    return result;
}

JNIEXPORT void JNICALL
Java_com_on_mobile_on_OnNative_recvDestroy(JNIEnv *, jobject, jlong handle) {
    auto *receiver = reinterpret_cast<Receiver *>(handle);
    if (!receiver) return;
    if (receiver->fd >= 0) {
        ::shutdown(receiver->fd, SHUT_RDWR);
        ::close(receiver->fd);
    }
    if (receiver->decoder) VMX_Destroy(receiver->decoder);
    delete receiver;
}

}  // extern "C"

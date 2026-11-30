#include "transport.h"
#include "session.h"
#include "packet.h"
#include <iostream>
#include <thread>
#include <atomic>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <functional>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>
#endif
#include <cstring>
#include <string>

// ----------------------------------------------------------------------------
// Console logging helper (conditionally compiled)
// ----------------------------------------------------------------------------

#ifndef ON_TRANSPORT_DISABLE_LOGGING
#define ON_TRANSPORT_LOG(fmt, ...) std::cerr << "[ON-Transport] " fmt << std::endl
#else
#define ON_TRANSPORT_LOG(fmt, ...) ((void)0)
#endif

// ----------------------------------------------------------------------------
// Socket portability (POSIX vs Winsock)
// ----------------------------------------------------------------------------

#ifdef _WIN32
using on_ssize_t = int;
#define ON_CLOSE_SOCKET(fd) closesocket(static_cast<SOCKET>(fd))
inline int on_last_socket_error() { return WSAGetLastError(); }
inline std::string on_socket_error_text() {
    return "WSA error " + std::to_string(on_last_socket_error());
}
inline bool on_socket_valid(int fd) { return fd != static_cast<int>(INVALID_SOCKET); }
inline void on_ensure_winsock() {
    static const int ready = [] {
        WSADATA wsa{};
        return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    (void)ready;
}
constexpr int ON_EINTR = WSAEINTR;
#else
using on_ssize_t = ssize_t;
#define ON_CLOSE_SOCKET(fd) ::close(fd)
inline int on_last_socket_error() { return errno; }
inline std::string on_socket_error_text() { return std::strerror(errno); }
inline bool on_socket_valid(int fd) { return fd >= 0; }
inline void on_ensure_winsock() {}
constexpr int ON_EINTR = EINTR;
#endif

// ----------------------------------------------------------------------------
// Real UDP transport implementation using sendto()/recvfrom()
// ----------------------------------------------------------------------------

class UDPDatagramTransport : public ON::TransportInterface {
public:
    UDPDatagramTransport() : sockfd_(-1), remote_set_(false), local_port_(5000) {}

    ~UDPDatagramTransport() override { release(); }

    ON::SessionState getState() const override { return state_.load(); }

    // Open a UDP socket and prepare for sending/receiving
    bool startSession(const ON::SessionConfig& config) override {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_.load() != ON::SessionState::IDLE) {
            ON_TRANSPORT_LOG("[UDP Transport] Session already started in state "
                             << static_cast<int>(state_.load()));
            return false;
        }

        profile_ = (config.profile == 1) ? ON::TransportProfile::WAN : ON::TransportProfile::LAN;

        // Use configured receiver port or default to 5000
        local_port_ = config.receiver_port;
        if (local_port_ <= 0) local_port_ = 5000;

        // Create UDP socket (Winsock needs an explicit initialisation first)
        on_ensure_winsock();
        sockfd_ = static_cast<int>(socket(AF_INET, SOCK_DGRAM, 0));
        if (!on_socket_valid(sockfd_)) {
            ON_TRANSPORT_LOG("[UDP Transport] Failed to create socket: " << on_socket_error_text());
            return false;
        }

        // Set socket options for low latency (LAN) or larger buffers (WAN)
        int reuse = 1;
        setsockopt(sockfd_, SOL_SOCKET, SO_REUSEADDR,
                   reinterpret_cast<const char*>(&reuse), sizeof(reuse));

        if (profile_ == ON::TransportProfile::LAN) {
            // LAN: smaller send buffer, lower latency
            int send_buf = 256 * 1024;  // 256 KB
            setsockopt(sockfd_, SOL_SOCKET, SO_SNDBUF,
                       reinterpret_cast<const char*>(&send_buf), sizeof(send_buf));
            int recv_buf = 256 * 1024;
            setsockopt(sockfd_, SOL_SOCKET, SO_RCVBUF,
                       reinterpret_cast<const char*>(&recv_buf), sizeof(recv_buf));
        } else {
            // WAN: larger buffers for congestion safety
            int send_buf = 2 * 1024 * 1024;  // 2 MB
            setsockopt(sockfd_, SOL_SOCKET, SO_SNDBUF,
                       reinterpret_cast<const char*>(&send_buf), sizeof(send_buf));
            int recv_buf = 2 * 1024 * 1024;
            setsockopt(sockfd_, SOL_SOCKET, SO_RCVBUF,
                       reinterpret_cast<const char*>(&recv_buf), sizeof(recv_buf));
        }

        // Bind to local port
        sockaddr_in local_addr{};
        local_addr.sin_family = AF_INET;
        local_addr.sin_addr.s_addr = htonl(INADDR_ANY);
        local_addr.sin_port = htons(static_cast<uint16_t>(local_port_));

        if (bind(sockfd_, reinterpret_cast<sockaddr*>(&local_addr),
                 static_cast<socklen_t>(sizeof(local_addr))) < 0) {
            ON_TRANSPORT_LOG("[UDP Transport] Failed to bind socket port " << local_port_
                             << ": " << on_socket_error_text());
            ON_CLOSE_SOCKET(sockfd_);
            sockfd_ = -1;
            return false;
        }

        state_ = ON::SessionState::ONLINE;

        ON_TRANSPORT_LOG("[UDP Transport] Session started — profile="
                         << (profile_ == ON::TransportProfile::LAN ? "LAN" : "WAN")
                         << ", codec=" << config.codec_id
                         << ", resolution=" << config.width << "x" << config.height
                         << ", fps=" << config.fps_num << "/" << config.fps_den
                         << ", bitrate=" << config.bitrate_target << " bps"
                         << ", listening on port " << local_port_);

        return true;
    }

    bool stopSession() override {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_.load() == ON::SessionState::TERMINATED) {
            return true;  // already terminated
        }

        state_ = ON::SessionState::TERMINATED;

        if (sockfd_ >= 0) {
            ON_CLOSE_SOCKET(sockfd_);
            sockfd_ = -1;
        }

        ON_TRANSPORT_LOG("[UDP Transport] Session terminated");
        return true;
    }

    // Send a complete packet (header + payload) over UDP to a remote endpoint
    bool sendPacket(const ON::ON_Packet& packet) override {
        if (state_.load() != ON::SessionState::ONLINE) {
            ON_TRANSPORT_LOG("[UDP Transport] Cannot send: session not online");
            return false;
        }

        // Serialize header + payload
        auto header_bytes = ON::PacketUtil::serializeHeader(packet.header);
        std::vector<uint8_t> packet_data;
        packet_data.reserve(header_bytes.size() + packet.payload.size());
        packet_data.insert(packet_data.end(), header_bytes.begin(), header_bytes.end());
        packet_data.insert(packet_data.end(), packet.payload.begin(), packet.payload.end());

        if (!remote_set_) {
            ON_TRANSPORT_LOG("[UDP Transport] ERROR: No remote endpoint set! ");
            return false;
        }

        // Send to remote endpoint
        on_ssize_t sent = static_cast<on_ssize_t>(sendto(
                              sockfd_, reinterpret_cast<const char*>(packet_data.data()),
                              static_cast<int>(packet_data.size()),
                              0, reinterpret_cast<sockaddr*>(&remote_addr_),
                              static_cast<socklen_t>(sizeof(remote_addr_))));

        if (sent < 0) {
            ON_TRANSPORT_LOG("[UDP Transport] sendto error: " << on_socket_error_text());
            return false;
        }

        // Update statistics atomically
        frames_sent_.fetch_add(1);
        bytes_sent_.fetch_add(static_cast<int64_t>(sent));

        ON_TRANSPORT_LOG("[UDP Transport] Sent " << sent << " bytes, type="
                         << static_cast<int>(packet.header.type)
                         << " stream=" << packet.header.stream_id
                         << " frame=" << packet.header.frame_id
                         << " to " << inet_ntoa(remote_addr_.sin_addr));

        return true;
    }

    // Send raw data encapsulating it as a DATA packet
    bool sendRawData(ON::StreamID stream_id, ON::FrameID frame_id,
                     ON::Timestamp timestamp, const uint8_t* data, size_t len) override {
        if (state_.load() != ON::SessionState::ONLINE) {
            ON_TRANSPORT_LOG("[UDP Transport] Cannot send raw data: session not online");
            return false;
        }

        // Build DATA packet
        ON::ON_Packet packet{};
        packet.header.version = 1;
        packet.header.type = static_cast<ON::PacketType>(ON::PacketType::DATA);
        packet.header.stream_id = stream_id;
        packet.header.frame_id = frame_id;
        packet.header.seq_num = next_seq_.fetch_add(1);
        packet.header.timestamp = timestamp;
        packet.header.payload_len = static_cast<ON::PayloadLen>(len);

        if (len > 0 && data != nullptr) {
            packet.payload.assign(data, data + len);
        }

        return sendPacket(packet);
    }

    // Callback registration for received packets
    void setPacketReceivedCallback(std::function<void(const ON::ON_Packet&)> callback) override {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        packet_callback_ = std::move(callback);
    }

    // Process received packet (called from receive loop)
    bool onReceivedPacket(const ON::ON_Packet& packet) override {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (packet_callback_) {
            packet_callback_(packet);
            return true;
        }
        return false;
    }

    // Start the receive loop (runs in a separate thread)
    void startReceiveLoop() {
        std::thread([this]() {
            receiveLoop();
        }).detach();
    }

    // Statistics
    ON::PublisherStats getPublisherStats(ON::StreamID /*stream_id*/) const override {
        ON::PublisherStats stats{};
        stats.frames_sent = frames_sent_.load();
        stats.frames_lost = frames_lost_.load();
        stats.bytes_sent = bytes_sent_.load();
        stats.bitrate_current = bitrate_current_.load();
        stats.bitrate_peak = bitrate_peak_.load();
        return stats;
    }

    ON::SubscriberStats getSubscriberStats(ON::StreamID /*stream_id*/) const override {
        ON::SubscriberStats stats{};
        stats.frames_received = frames_received_.load();
        stats.frames_dropped = frames_dropped_.load();
        stats.bytes_received = bytes_received_.load();
        stats.packet_loss_pct = loss_pct_.load();
        stats.jitter_ms = jitter_ms_.load();
        stats.rtt_ms = rtt_ms_.load();
        stats.bitrate_current = bitrate_current_.load();
        stats.bitrate_peak = bitrate_peak_.load();
        return stats;
    }

    ON::ConnectionMetrics getConnectionMetrics() const override {
        ON::ConnectionMetrics metrics{};
        metrics.rtt_ms = rtt_ms_.load();
        metrics.loss_pct = loss_pct_.load();
        metrics.jitter_ms = jitter_ms_.load();
        metrics.bandwidth_est_bps = bandwidth_est_.load();
        metrics.cwnd_mss = cwnd_mss_.load();
        metrics.ssthresh_mss = ssthresh_mss_.load();
        return metrics;
    }

    // Configuration
    bool setProfile(ON::TransportProfile profile) override {
        std::lock_guard<std::mutex> lock(mutex_);
        profile_ = profile;
        ON_TRANSPORT_LOG("[UDP Transport] Profile set to "
                         << (profile == ON::TransportProfile::LAN ? "LAN" : "WAN"));
        return true;
    }

    ON::TransportProfile getProfile() const override {
        return profile_;
    }

    void release() override {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = ON::SessionState::TERMINATED;
        if (sockfd_ >= 0) {
            ON_CLOSE_SOCKET(sockfd_);
            sockfd_ = -1;
        }
        ON_TRANSPORT_LOG("[UDP Transport] Transport released");
    }

    // Configure remote endpoint for sending
    void setRemoteEndpoint(const std::string& ip, int port) {
        std::lock_guard<std::mutex> lock(mutex_);
        remote_ip_ = ip;
        remote_port_ = port;
        remote_addr_.sin_family = AF_INET;
        remote_addr_.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, ip.c_str(), &remote_addr_.sin_addr);
        remote_set_ = true;
        ON_TRANSPORT_LOG("[UDP Transport] Remote endpoint set to " << ip << ":" << port);
    }

private:
    // UDP receive loop - listens for incoming packets
    void receiveLoop() {
        char buffer[65536];  // Max UDP packet size
        sockaddr_in sender_addr{};
        socklen_t sender_len = sizeof(sender_addr);

        while (state_.load() != ON::SessionState::TERMINATED) {
            // Receive packet
            on_ssize_t recv_len = static_cast<on_ssize_t>(recvfrom(
                                        sockfd_, buffer, static_cast<int>(sizeof(buffer) - 1),
                                        0, reinterpret_cast<sockaddr*>(&sender_addr),
                                        &sender_len));

            if (recv_len < 0) {
                if (on_last_socket_error() == ON_EINTR) continue;  // interrupted, try again
                if (state_.load() == ON::SessionState::TERMINATED) break;
                ON_TRANSPORT_LOG("[UDP Transport] recvfrom error: " << on_socket_error_text());
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }

            // Parse the received packet header
            ON::ON_PacketHeader hdr{};
            if (ON::PacketUtil::deserializeHeader(
                    reinterpret_cast<const uint8_t*>(buffer), static_cast<size_t>(recv_len), hdr)) {

                // Build ON_Packet from deserialized data
                ON::ON_Packet packet;
                packet.header = hdr;
                size_t payload_size = static_cast<size_t>(hdr.payload_len);
                if (payload_size > 0 && payload_size <= static_cast<size_t>(recv_len - sizeof(ON::ON_PacketHeader))) {
                    packet.payload.assign(buffer + sizeof(ON::ON_PacketHeader), buffer + sizeof(ON::ON_PacketHeader) + payload_size);
                } else {
                    packet.payload.resize(payload_size);
                }

                // Update statistics
                frames_received_.fetch_add(1);
                bytes_received_.fetch_add(static_cast<int64_t>(payload_size));

                // Invoke callback
                onReceivedPacket(packet);
            } else {
                ON_TRANSPORT_LOG("[UDP Transport] Received malformed packet from "
                                 << inet_ntoa(sender_addr.sin_addr)
                                 << " len=" << recv_len);
            }
        }
        ON_TRANSPORT_LOG("[UDP Transport] Receive loop terminated");
    }

    mutable std::mutex mutex_;
    mutable std::mutex callback_mutex_;

    // Thread-safe state
    std::atomic<ON::SessionState> state_{ON::SessionState::IDLE};
    ON::TransportProfile profile_{ON::TransportProfile::LAN};

    // Socket and addressing
    int sockfd_;
    bool remote_set_;
    std::string remote_ip_;
    int remote_port_;
    sockaddr_in remote_addr_;

    // Local bind port
    int local_port_;

    // Sequence number generation
    std::atomic<ON::FrameID> next_seq_{1};

    // Statistics (atomic for thread-safe updates)
    std::atomic<int64_t> frames_sent_{0};
    std::atomic<int64_t> frames_lost_{0};
    std::atomic<int64_t> bytes_sent_{0};
    std::atomic<double> bitrate_current_{0.0};
    std::atomic<double> bitrate_peak_{0.0};
    std::atomic<int64_t> frames_received_{0};
    std::atomic<int64_t> frames_dropped_{0};
    std::atomic<int64_t> bytes_received_{0};
    std::atomic<double> loss_pct_{0.0};
    std::atomic<double> jitter_ms_{0.0};
    std::atomic<double> rtt_ms_{0.0};
    std::atomic<double> bandwidth_est_{0.0};
    std::atomic<int> cwnd_mss_{1};
    std::atomic<int> ssthresh_mss_{64};

    // Callback
    std::function<void(const ON::ON_Packet)> packet_callback_;
};

// ----------------------------------------------------------------------------
// Transport factory
// ----------------------------------------------------------------------------

namespace ON {
std::unique_ptr<TransportInterface> createTransport() {
    return std::make_unique<UDPDatagramTransport>();
}
} // namespace ON
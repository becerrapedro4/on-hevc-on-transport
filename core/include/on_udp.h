#pragma once

// ============================================================================
// ON UDP transport (LAN profile) - low latency datagram framing
// ============================================================================
// Implements the ON v1 wire format documented in docs/ON_PROTOCOL_SPEC.md
// (18-byte header) plus the frame-fragment extension used for HEVC access
// units (10-byte fragment header carried at the start of every DATA payload).
//
// This is a quiet, allocation-light implementation intended for real-time
// audio/video: no logging in the hot path, non-blocking receive with a
// millisecond timeout.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#endif

namespace on {

constexpr uint8_t kProtocolVersion = 1;

// ON packet header size (version, type, stream, frame, seq, timestamp, length)
constexpr size_t kHeaderSize = 18;
// Frame fragment header carried inside every DATA payload
constexpr size_t kFragmentHeaderSize = 10;
// Maximum ON payload per datagram (keeps the full UDP datagram MTU-safe)
constexpr size_t kMaxPayload = 1190;
// Usable encoded bytes per fragment after the fragment header
constexpr size_t kMaxChunk = kMaxPayload - kFragmentHeaderSize;

enum class PacketType : uint16_t {
    Data = 0x0001,
    Nack = 0x0002,
    Fec = 0x0003,
    SessionInit = 0x0004,
    SessionAccept = 0x0005,
    SessionTerminate = 0x0006,
    Heartbeat = 0x0007,
    Stats = 0x0008,
};

// Fragment flags (bits in FragmentHeader::flags)
constexpr uint8_t kFragFlagKeyframe = 0x01;

struct Header {
    uint8_t version = kProtocolVersion;
    PacketType type = PacketType::Data;
    uint16_t stream_id = 1;
    uint32_t frame_id = 0;   // 24-bit on the wire
    uint32_t seq_num = 0;    // per-datagram sequence number
    uint32_t timestamp = 0;  // capture timestamp, milliseconds
    uint16_t payload_len = 0;
};

struct FragmentHeader {
    uint16_t index = 0;       // 0-based fragment index
    uint16_t count = 0;       // total fragments in this access unit
    uint32_t frame_size = 0;  // total access unit size in bytes
    uint8_t flags = 0;
    uint8_t reserved = 0;
};

struct Packet {
    Header header;
    std::vector<uint8_t> payload;
};

// Heartbeat payload kinds
constexpr uint8_t kHeartbeatRequest = 0;
constexpr uint8_t kHeartbeatReply = 1;

std::vector<uint8_t> serialize_header(const Header& header);
bool parse_header(const uint8_t* data, size_t len, Header& header);

std::vector<uint8_t> serialize_fragment_header(const FragmentHeader& frag);
bool parse_fragment_header(const uint8_t* data, size_t len, FragmentHeader& frag);

const char* packet_type_name(PacketType type);

// ----------------------------------------------------------------------------
// UdpEndpoint - ON datagram socket with an optional remote destination
// ----------------------------------------------------------------------------
class UdpEndpoint {
public:
    UdpEndpoint() = default;
    ~UdpEndpoint();
    UdpEndpoint(const UdpEndpoint&) = delete;
    UdpEndpoint& operator=(const UdpEndpoint&) = delete;

    // Bind to 0.0.0.0:local_port (0 = ephemeral port)
    bool open(uint16_t local_port, std::string* error = nullptr);
    void close();

    // Set the default destination used by send()
    bool set_remote(const std::string& ip, uint16_t port, std::string* error = nullptr);

    // Send to the default remote endpoint
    bool send(const Header& header, const uint8_t* payload, size_t len);

    // Send back to the peer that produced the last received packet
    bool send_to_peer(const Header& header, const uint8_t* payload, size_t len);

    // Raw datagram I/O for the optional secure layer (DTLS-SRTP): the ON
    // framing is already inside the encrypted datagram, so no header is
    // parsed or added here. send_datagram() goes to the remote endpoint,
    // send_datagram_to_peer() to the last sender. Broadcast mirroring is not
    // applied: a secure session always runs against one address.
    bool send_datagram(const uint8_t* data, size_t len);
    bool send_datagram_to_peer(const uint8_t* data, size_t len);

    // Receive one datagram. Returns 1 on success, 0 on timeout, -1 on error.
    int receive(Packet& out, int timeout_ms);

    // Receive one raw datagram (secure layer). Returns the datagram size,
    // 0 on timeout, -1 on error. The peer address is recorded like receive().
    int receive_datagram(uint8_t* data, size_t capacity, int timeout_ms);

    uint16_t local_port() const { return local_port_; }
    int fd() const { return fd_; }
    bool has_peer() const { return peer_valid_; }
    std::string peer_ip() const;
    uint16_t peer_port() const { return peer_valid_ ? ntohs(peer_.sin_port) : 0; }

    uint64_t packets_sent() const { return packets_sent_; }
    uint64_t bytes_sent() const { return bytes_sent_; }
    uint64_t packets_received() const { return packets_received_; }
    uint64_t bytes_received() const { return bytes_received_; }

private:
    bool send_addr(const Header& header, const uint8_t* payload, size_t len,
                   const sockaddr_in& addr, const char* what);

    int fd_ = -1;
    uint16_t local_port_ = 0;

    sockaddr_in remote_{};
    bool remote_valid_ = false;
    // True when the remote is a broadcast address: datagrams are also sent to
    // 127.0.0.1 so a receiver on this same machine still receives them.
    bool mirror_loopback_ = false;

    sockaddr_in peer_{};
    bool peer_valid_ = false;

    uint64_t packets_sent_ = 0;
    uint64_t bytes_sent_ = 0;
    uint64_t packets_received_ = 0;
    uint64_t bytes_received_ = 0;
};

}  // namespace on

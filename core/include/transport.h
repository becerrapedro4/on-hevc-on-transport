#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <functional>
#include <memory>

// =============================================================================
// ON Namespace - all types and interfaces live here
// =============================================================================

namespace ON {

// Forward declaration
class TransportInterface;

// SessionConfig full definition comes from session.h via include
// TransportInterface uses this type for startSession()/stopSession()
//
// Note: session.h includes transport.h, so SessionConfig is available
// to code that includes session.h. TransportInterface forward-references
// SessionConfig; the pure virtual declaration is valid because derived
// classes (Session) have the complete type.
//
// If compiler warns about incomplete type, the impl in session.cpp
// will use the full definition.
struct SessionConfig;

// Transport factory declaration
std::unique_ptr<TransportInterface> createTransport();


// =============================================================================
// Packet types (matches ON_PROTOCOL_SPEC.md)
// =============================================================================

enum class PacketType : uint16_t {
    DATA        = 0x0001,
    NACK        = 0x0002,
    FEC         = 0x0003,
    SESSION_INIT = 0x0004,
    SESSION_ACCEPT = 0x0005,
    SESSION_TERMINATE = 0x0006,
    HEARTBEAT   = 0x0007,
    STATS       = 0x0008
};

// Type aliases
using StreamID = uint16_t;
using FrameID = uint32_t;
using SeqNum = uint32_t;
using Timestamp = uint32_t;
using PayloadLen = uint16_t;

// =============================================================================
// Session state
// =============================================================================

enum class SessionState {
    IDLE = 0, CONNECTING = 1, ONLINE = 2, DISCONNECTED = 3, TERMINATED = 4
};

// =============================================================================
// Packet header (8 bytes, big-endian wire format)
// =============================================================================

#pragma pack(push, 1)
struct ON_PacketHeader {
    uint8_t     version;      // must be 1
    PacketType  type;        // 2 bytes, big-endian
    StreamID    stream_id;   // 2 bytes
    FrameID     frame_id;    // 3 bytes valid
    SeqNum      seq_num;     // 4 bytes
    Timestamp   timestamp;   // 4 bytes (capture timestamp, ms)
    PayloadLen  payload_len; // 2 bytes
};
#pragma pack(pop)

// =============================================================================
// Complete packet (header + payload, variable size)
// =============================================================================

struct ON_Packet {
    ON_PacketHeader header;
    std::vector<uint8_t> payload;

    size_t size() const { return sizeof(ON_PacketHeader) + payload.size(); }
    bool isData() const { return header.type == PacketType::DATA; }
    bool isNACK() const { return header.type == PacketType::NACK; }
    bool isFEC() const { return header.type == PacketType::FEC; }
    bool isControl() const {
        uint16_t t = static_cast<uint16_t>(header.type);
        return t == static_cast<uint16_t>(PacketType::SESSION_INIT) ||
               t == static_cast<uint16_t>(PacketType::SESSION_ACCEPT) ||
               t == static_cast<uint16_t>(PacketType::SESSION_TERMINATE) ||
               t == static_cast<uint16_t>(PacketType::HEARTBEAT) ||
               t == static_cast<uint16_t>(PacketType::STATS);
    }
};

// =============================================================================
// Statistics
// =============================================================================

struct PublisherStats {
    int64_t frames_sent = 0;
    int64_t frames_lost = 0;
    int64_t bytes_sent = 0;
    int64_t bytes_retransmitted = 0;
    double packet_loss_pct = 0.0;
    double jitter_ms = 0.0;
    double rtt_ms = 0.0;
    double bitrate_current = 0.0;
    double bitrate_peak = 0.0;
};

struct SubscriberStats {
    int64_t frames_received = 0;
    int64_t frames_dropped = 0;
    int64_t bytes_received = 0;
    double packet_loss_pct = 0.0;
    double jitter_ms = 0.0;
    double rtt_ms = 0.0;
    double bitrate_current = 0.0;
    double bitrate_peak = 0.0;
};

// =============================================================================
// Connection metrics
// =============================================================================

struct ConnectionMetrics {
    double rtt_ms = 0.0;
    double loss_pct = 0.0;
    double jitter_ms = 0.0;
    double bandwidth_est_bps = 0.0;
    int cwnd_mss = 1;
    int ssthresh_mss = 64;
};

// =============================================================================
// Transport profiles
// =============================================================================

enum class TransportProfile { LAN, WAN };

// =============================================================================
// Transport interface
// =============================================================================

class TransportInterface {
public:
    virtual ~TransportInterface() = default;
    virtual SessionState getState() const = 0;
    virtual bool startSession(const SessionConfig& config) = 0;
    virtual bool stopSession() = 0;
    virtual bool sendPacket(const ON_Packet& packet) = 0;
    virtual bool sendRawData(StreamID stream_id, FrameID frame_id,
                             Timestamp timestamp, const uint8_t* data, size_t len) = 0;
    virtual bool onReceivedPacket(const ON_Packet& packet) = 0;
    virtual void setPacketReceivedCallback(std::function<void(const ON_Packet&)> callback) = 0;
    virtual PublisherStats getPublisherStats(StreamID stream_id) const = 0;
    virtual SubscriberStats getSubscriberStats(StreamID stream_id) const = 0;
    virtual ConnectionMetrics getConnectionMetrics() const = 0;
    virtual bool setProfile(TransportProfile profile) = 0;
    virtual TransportProfile getProfile() const = 0;
    virtual void release() = 0;
};

// =============================================================================
// Packet utility functions (inline, used by all modules)
// =============================================================================

namespace PacketUtil {

// Create a DATA packet
inline ON_Packet makeDataPacket(StreamID stream_id, FrameID frame_id,
                                Timestamp timestamp, SeqNum seq_num,
                                PayloadLen payload_len, const uint8_t* payload_data = nullptr) {
    ON_Packet packet{};
    packet.header.version = 1;
    packet.header.type = PacketType::DATA;
    packet.header.stream_id = stream_id;
    packet.header.frame_id = frame_id;
    packet.header.seq_num = seq_num;
    packet.header.timestamp = timestamp;
    packet.header.payload_len = payload_len;
    if (payload_data && payload_len > 0) {
        packet.payload.resize(payload_len);
        std::memcpy(packet.payload.data(), payload_data, payload_len);
    }
    return packet;
}

// Create a NACK packet
inline ON_Packet makeNACKPacket(StreamID stream_id, FrameID missing_frame_id) {
    ON_Packet packet{};
    packet.header.version = 1;
    packet.header.type = PacketType::NACK;
    packet.header.stream_id = stream_id;
    packet.header.frame_id = missing_frame_id;
    packet.header.seq_num = 0;
    packet.header.timestamp = 0;
    packet.header.payload_len = 0;
    return packet;
}

// Create a FEC parity packet
inline ON_Packet makeFECPacket(StreamID stream_id, FrameID original_frame_id,
                                PayloadLen parity_data_len, const uint8_t* parity_data = nullptr) {
    ON_Packet packet{};
    packet.header.version = 1;
    packet.header.type = PacketType::FEC;
    packet.header.stream_id = stream_id;
    packet.header.frame_id = original_frame_id;
    packet.header.seq_num = 0;
    packet.header.timestamp = 0;
    packet.header.payload_len = parity_data_len;
    if (parity_data && parity_data_len > 0) {
        packet.payload.resize(parity_data_len);
        std::memcpy(packet.payload.data(), parity_data, parity_data_len);
    }
    return packet;
}

// Serialize ON_PacketHeader into big-endian byte buffer
inline std::vector<uint8_t> serializeHeader(const ON_PacketHeader& hdr) {
    std::vector<uint8_t> buf(sizeof(ON_PacketHeader));
    uint8_t* p = buf.data();

    // version (1 byte)
    *p++ = hdr.version;

    // type (2 bytes, big-endian)
    uint16_t type_val = (static_cast<uint16_t>(hdr.type) >> 8) | (static_cast<uint16_t>(hdr.type) << 8);
    *p++ = static_cast<uint8_t>(type_val >> 8);
    *p++ = static_cast<uint8_t>(type_val & 0xFF);

    // stream_id (2 bytes, big-endian)
    uint16_t sid_val = (static_cast<uint16_t>(hdr.stream_id) >> 8) | (static_cast<uint16_t>(hdr.stream_id) << 8);
    *p++ = static_cast<uint8_t>(sid_val >> 8);
    *p++ = static_cast<uint8_t>(sid_val & 0xFF);

    // frame_id (3 bytes big-endian, padded with 0)
    *p++ = static_cast<uint8_t>(hdr.frame_id >> 16);
    *p++ = static_cast<uint8_t>(hdr.frame_id >> 8);
    *p++ = static_cast<uint8_t>(hdr.frame_id & 0xFF);
    *p++ = 0x00;  // padding byte

    // seq_num (4 bytes, big-endian)
    uint32_t seq_val = (static_cast<uint32_t>(hdr.seq_num) >> 24) |
                       (static_cast<uint32_t>(hdr.seq_num) >> 8) & 0xFF00 |
                       (static_cast<uint32_t>(hdr.seq_num) << 8) & 0xFF0000 |
                       (static_cast<uint32_t>(hdr.seq_num) << 24);
    memcpy(p, &seq_val, 4);
    return buf;
}

// Deserialize from big-endian byte buffer ON_PacketHeader
// Returns true on success, false if buffer too small
inline bool deserializeHeader(const uint8_t* buf, size_t buf_len, ON_PacketHeader& hdr) {
    if (buf_len < sizeof(ON_PacketHeader)) return false;

    const uint8_t* p = buf;

    hdr.version = *p++;

    uint16_t type_val = (static_cast<uint16_t>(*p++) << 8) | static_cast<uint16_t>(*p++);
    hdr.type = static_cast<PacketType>(type_val);

    uint16_t sid_val = (static_cast<uint16_t>(*p++) << 8) | static_cast<uint16_t>(*p++);
    hdr.stream_id = static_cast<StreamID>(sid_val);

    // frame_id: 3 bytes from big-endian
    hdr.frame_id = (static_cast<FrameID>(*p++) << 16) |
                   (static_cast<FrameID>(*p++) << 8) |
                   static_cast<FrameID>(*p++);
    // padding byte already consumed

    uint32_t seq_val;
    memcpy(&seq_val, p, 4);
    hdr.seq_num = static_cast<SeqNum>(seq_val);
    p += 4;

    uint32_t ts_val;
    memcpy(&ts_val, p, 4);
    hdr.timestamp = static_cast<Timestamp>(ts_val);
    p += 4;

    uint16_t plen_val = (static_cast<uint16_t>(*p++) << 8) | static_cast<uint16_t>(*p++);
    hdr.payload_len = static_cast<PayloadLen>(plen_val);

    return true;
}

// Extract payload pointer and length
inline const uint8_t* getPacketPayload(const ON_Packet& packet, size_t& out_len) {
    out_len = packet.header.payload_len;
    return packet.payload.data();
}

// Verify packet integrity
inline bool verifyPacket(const ON_Packet& packet) {
    if (packet.header.version != 1) return false;
    if (static_cast<size_t>(packet.header.payload_len) != packet.payload.size()) return false;
    return true;
}

// String conversion
inline const char* typeToString(PacketType type) {
    switch (type) {
        case PacketType::DATA:       return "DATA";
        case PacketType::NACK:       return "NACK";
        case PacketType::FEC:        return "FEC";
        case PacketType::SESSION_INIT: return "SESSION_INIT";
        case PacketType::SESSION_ACCEPT: return "SESSION_ACCEPT";
        case PacketType::SESSION_TERMINATE: return "SESSION_TERMINATE";
        case PacketType::HEARTBEAT:  return "HEARTBEAT";
        case PacketType::STATS:      return "STATS";
        default: return "UNKNOWN";
    }
}

} // namespace PacketUtil

} // namespace ON
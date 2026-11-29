#pragma once

#include "transport.h"
#include <cstdint>
#include <chrono>
#include <string>
#include <mutex>
#include <atomic>
#include <map>
#include <vector>
#include <memory>
#include <functional>
#include <iostream>

// ============================================================================
// Session manages the lifecycle of an ON session:
//   - Initiation (SESSION_INIT -> SESSION_ACCEPT)
//   - Data transmission (publisher/subscriber)
//   - Termination (SESSION_TERMINATE)
//   - Statistics and monitoring
// ============================================================================

namespace ON {

// Session description (negotiated parameters)
struct SessionDesc {
    TransportProfile profile;    // LAN or WAN
    int codec_id;               // ON_CodecID active for this session
    int width;                  // video width in pixels
    int height;                 // video height in pixels
    int fps_num;                // frames per second numerator
    int fps_den;                // frames per second denominator
    int bitrate_target;         // target bitrate in bps
    int bitrate_max;            // maximum bitrate in bps
    int qp;                     // default quantizer (10-51, lower=better)
    int gop_size;               // frames between keyframes (1 = I-only)
    int priority;               // default source priority (1-7)
    bool fec_enabled;           // forward error correction
};

// Session identity and configuration
struct SessionIdentity {
    std::string initiator;       // initiator hostname/UUID
    std::string responder;       // responder hostname/UUID
    std::string session_name;    // user-assigned name
    int64_t created_at;        // session creation timestamp
};

// Session configuration used during initiation/acceptance
struct SessionConfig {
    int profile;          // 0=LAN, 1=WAN
    int codec_id;
    int width;
    int height;
    int fps_num;
    int fps_den;
    int bitrate_target;
    int bitrate_max;
    char local_identity[64];
    int receiver_port;    // UDP port for remote endpoint
};

// Session state machine
class Session : public std::enable_shared_from_this<Session> {
public:
    using Ptr = std::shared_ptr<Session>;

    Session() = default;

    // Delete copy/move
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;

    virtual ~Session() {
        stop();
    }

    // Factory: create a new Session instance
    static Ptr create() {
        return std::make_shared<Session>();
    }

    // Initialize a new session (initiator side)
    // Returns true on success
    bool initiate(const SessionConfig& config) {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_ != SessionState::IDLE) {
            std::cerr << "[Session] Cannot initiate: session in state "
                      << static_cast<int>(state_) << std::endl;
            return false;
        }

        // Build session description from config
        desc_.profile = (config.profile == 1) ? TransportProfile::WAN : TransportProfile::LAN;
        desc_.codec_id = config.codec_id;
        desc_.width = config.width;
        desc_.height = config.height;
        desc_.fps_num = config.fps_num;
        desc_.fps_den = config.fps_den;
        desc_.bitrate_target = config.bitrate_target;
        desc_.bitrate_max = config.bitrate_max;
        desc_.qp = 25;  // default QP
        desc_.gop_size = 1;  // I-frame only (Stage A)
        desc_.priority = 4;  // medium priority
        desc_.fec_enabled = false;  // opt-in

        // Create transport and go online
        transport_ = createTransport();
        if (!transport_) {
            std::cerr << "[Session] Failed to create transport" << std::endl;
            return false;
        }

        if (!transport_->startSession(config)) {
            std::cerr << "[Session] Failed to start transport session" << std::endl;
            return false;
        }

        state_ = SessionState::ONLINE;

        // Record creation timestamp
        created_at_ = static_cast<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());

        std::cerr << "[Session] Session initiated — profile="
                  << (desc_.profile == TransportProfile::LAN ? "LAN" : "WAN")
                  << ", " << desc_.width << "x" << desc_.height
                  << " @" << desc_.fps_num << "/" << desc_.fps_den
                  << ", " << desc_.bitrate_target << " bps" << std::endl;

        return true;
    }

    // Respond to session initiation (responder side)
    // Receive SESSION_INIT packet, validate, send SESSION_ACCEPT
    bool accept(const SessionConfig& config) {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_ != SessionState::IDLE) {
            std::cerr << "[Session] Cannot accept: session in state "
                      << static_cast<int>(state_) << std::endl;
            return false;
        }

        // Build session description from config
        desc_ = SessionDesc{};
        desc_.profile = (config.profile == 1) ? TransportProfile::WAN : TransportProfile::LAN;
        desc_.codec_id = config.codec_id;
        desc_.width = config.width;
        desc_.height = config.height;
        desc_.fps_num = config.fps_num;
        desc_.fps_den = config.fps_den;
        desc_.bitrate_target = config.bitrate_target;
        desc_.bitrate_max = config.bitrate_max;
        desc_.qp = 25;
        desc_.gop_size = 1;
        desc_.priority = 4;
        desc_.fec_enabled = false;

        // Create transport
        transport_ = createTransport();
        if (!transport_) {
            std::cerr << "[Session] Failed to create transport" << std::endl;
            return false;
        }

        if (!transport_->startSession(config)) {
            std::cerr << "[Session] Failed to start transport" << std::endl;
            return false;
        }

        state_ = SessionState::ONLINE;
        created_at_ = static_cast<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());

        std::cerr << "[Session] Session accepted — profile="
                  << (desc_.profile == TransportProfile::LAN ? "LAN" : "WAN")
                  << ", " << desc_.width << "x" << desc_.height
                  << " @" << desc_.fps_num << "/" << desc_.fps_den
                  << ", " << desc_.bitrate_target << " bps" << std::endl;

        return true;
    }

    // Terminate the session
    void stop() {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_ == SessionState::TERMINATED) return;

        if (transport_) {
            transport_->stopSession();
            transport_->release();
            transport_.reset();
        }

        state_ = SessionState::TERMINATED;
        std::cerr << "[Session] Session terminated" << std::endl;
    }

    // Get current session state
    SessionState getState() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return state_;
    }

    // Get session description
    const SessionDesc& getDescription() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return desc_;
    }

    // Get initiator identity
    const std::string& getInitiatorIdentity() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return initiator_;
    }

    // Set initiator identity
    void setInitiatorIdentity(const std::string& id) {
        std::lock_guard<std::mutex> lock(mutex_);
        initiator_ = id;
    }

    // Get responder identity
    const std::string& getResponderIdentity() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return responder_;
    }

    // Set responder identity
    void setResponderIdentity(const std::string& id) {
        std::lock_guard<std::mutex> lock(mutex_);
        responder_ = id;
    }

    // Publish a stream (create a publisher)
    bool publish(StreamID stream_name, const SessionConfig& config) {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_ != SessionState::ONLINE) {
            std::cerr << "[Session] Cannot publish: session not online" << std::endl;
            return false;
        }

        // Create publisher logic — delegate to transport
        publisher_streams_[stream_name] = config;
        std::cerr << "[Session] Publisher created: stream='" << stream_name << "', "
                  << config.width << "x" << config.height << " @ "
                  << config.fps_num << "/" << config.fps_den
                  << ", " << config.bitrate_target << " bps" << std::endl;
        return true;
    }

    // Stop publishing a stream
    void unpublish(StreamID stream_name) {
        std::lock_guard<std::mutex> lock(mutex_);
        publisher_streams_.erase(stream_name);
        std::cerr << "[Session] Publisher stopped: stream='" << stream_name << "'" << std::endl;
    }

    // Subscribe to a stream (create a subscriber)
    bool subscribe(StreamID stream_name, const SessionConfig& config) {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_ != SessionState::ONLINE) {
            std::cerr << "[Session] Cannot subscribe: session not online" << std::endl;
            return false;
        }

        subscriber_streams_[stream_name] = config;
        std::cerr << "[Session] Subscriber created: stream='" << stream_name << "', "
                  << config.width << "x" << config.height << " @ "
                  << config.fps_num << "/" << config.fps_den
                  << ", " << config.bitrate_target << " bps" << std::endl;
        return true;
    }

    // Stop subscribing to a stream
    void unsubscribe(StreamID stream_name) {
        std::lock_guard<std::mutex> lock(mutex_);
        subscriber_streams_.erase(stream_name);
        std::cerr << "[Session] Subscriber stopped: stream='" << stream_name << "'" << std::endl;
    }

    // Deliver a received packet to the session's subscriber handling
    void deliverPacket(const ON_Packet& packet) {
        std::lock_guard<std::mutex> lock(mutex_);

        if (state_ != SessionState::ONLINE) return;

        // Update RTT if this is a heartbeat or stats packet
        if (packet.isControl()) {
            updateControlMetrics(packet);
        }

        // Log packet delivery
        std::cerr << "[Session] Delivered packet: type=" << PacketUtil::typeToString(packet.header.type)
                  << ", stream=" << packet.header.stream_id
                  << ", frame=" << packet.header.frame_id << std::endl;
    }

    // Get statistics for a publisher stream
    PublisherStats getPublisherStats(StreamID stream_id) const {
        std::lock_guard<std::mutex> lock(mutex_);

        PublisherStats stats{};
        auto it = publisher_stats_.find(stream_id);
        if (it != publisher_stats_.end()) {
            stats = it->second;
        }
        return stats;
    }

    // Update publisher statistics (called by transport/publisher)
    void updatePublisherStats(StreamID stream_id, const PublisherStats& new_stats) {
        std::lock_guard<std::mutex> lock(mutex_);
        publisher_stats_[stream_id] = new_stats;
    }

    // Get statistics for a subscriber stream
    SubscriberStats getSubscriberStats(StreamID stream_id) const {
        std::lock_guard<std::mutex> lock(mutex_);

        SubscriberStats stats{};
        auto it = subscriber_stats_.find(stream_id);
        if (it != subscriber_stats_.end()) {
            stats = it->second;
        }
        return stats;
    }

    // Update subscriber statistics (called by transport/subscriber)
    void updateSubscriberStats(StreamID stream_id, const SubscriberStats& new_stats) {
        std::lock_guard<std::mutex> lock(mutex_);
        subscriber_stats_[stream_id] = new_stats;
    }

    // Send a packet through the transport (convenience for apps)
    bool sendPacket(const ON_Packet& packet) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != SessionState::ONLINE || !transport_) return false;
        return transport_->sendPacket(packet);
    }

    // Get connection metrics
    ConnectionMetrics getConnectionMetrics() const {
        if (transport_) {
            return transport_->getConnectionMetrics();
        }
        return ConnectionMetrics{};
    }

    // Session uptime
    int64_t getUptimeMs() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (created_at_ == 0) return 0;
        auto now = static_cast<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
        return now - created_at_;
    }

    // Priority management per stream
    void setStreamPriority(StreamID stream_id, int priority) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (priority >= 1 && priority <= 7) {
            stream_priorities_[stream_id] = priority;
            std::cerr << "[Session] Stream priority set to " << priority << std::endl;
        }
    }

    int getStreamPriority(StreamID stream_id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = stream_priorities_.find(stream_id);
        if (it != stream_priorities_.end()) return it->second;
        return 4;  // default medium priority
    }

private:
    // Update control metrics from HEARTBEAT/STATS packets
    void updateControlMetrics(const ON_Packet& packet) {
        (void)packet;  // suppress unused warning for now
    }

    // Thread safety
    mutable std::mutex mutex_;

    // Session state machine
    SessionState state_{SessionState::IDLE};

    // Session description (negotiated parameters)
    SessionDesc desc_;

    // Identities
    std::string initiator_;
    std::string responder_;

    // Transport
    std::unique_ptr<TransportInterface> transport_;

    // Publisher streams (stream_id -> config)
    std::map<StreamID, SessionConfig> publisher_streams_;

    // Subscriber streams (stream_id -> config)
    std::map<StreamID, SessionConfig> subscriber_streams_;

    // Per-stream publisher statistics
    std::map<StreamID, PublisherStats> publisher_stats_;

    // Per-stream subscriber statistics
    std::map<StreamID, SubscriberStats> subscriber_stats_;

    // Per-stream priorities (1-7)
    std::map<StreamID, int> stream_priorities_;

    // Timing
    int64_t created_at_{0};
};

// Session description (negotiated parameters)
}

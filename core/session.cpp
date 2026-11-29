#include "session.h"
#include <iostream>
#include <chrono>
#include <thread>

// ----------------------------------------------------------------------------
// Session constructors / destructor
// ----------------------------------------------------------------------------

ON::Session::Session() = default;

ON::Session::~Session() {
    stop();
}

// ----------------------------------------------------------------------------
// initiate — initiator starts a new session
// ----------------------------------------------------------------------------

bool ON::Session::initiate(const SessionConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (state_ != SessionState::IDLE) {
        ON_TRANSPORT_LOG("[Session] Cannot initiate: session in state %d",
                         static_cast<int>(state_));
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
        ON_TRANSPORT_LOG("[Session] Failed to create transport");
        return false;
    }

    if (!transport_->startSession(config)) {
        ON_TRANSPORT_LOG("[Session] Failed to start transport session");
        return false;
    }

    state_ = SessionState::ONLINE;

    // Record creation timestamp
    created_at_ = getCurrentTimestampMs();

    ON_TRANSPORT_LOG("[Session] Session initiated — profile=%s, %dx%d @ %dfps, %dbps",
                     desc_.profile == TransportProfile::LAN ? "LAN" : "WAN",
                     desc_.width, desc_.height, desc_.fps_num, desc_.bitrate_target);

    return true;
}

// ----------------------------------------------------------------------------
// accept — responder accepts a session initiation
// ----------------------------------------------------------------------------

bool ON::Session::accept(const SessionConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (state_ != SessionState::IDLE) {
        ON_TRANSPORT_LOG("[Session] Cannot accept: session in state %d",
                         static_cast<int>(state_));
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
    desc_.qp = 25;
    desc_.gop_size = 1;
    desc_.priority = 4;
    desc_.fec_enabled = false;

    // Create transport
    transport_ = createTransport();
    if (!transport_) {
        ON_TRANSPORT_LOG("[Session] Failed to create transport");
        return false;
    }

    if (!transport_->startSession(config)) {
        ON_TRANSPORT_LOG("[Session] Failed to start transport");
        return false;
    }

    state_ = SessionState::ONLINE;
    created_at_ = getCurrentTimestampMs();

    ON_TRANSPORT_LOG("[Session] Session accepted — profile=%s, %dx%d @ %dfps, %dbps",
                     desc_.profile == TransportProfile::LAN ? "LAN" : "WAN",
                     desc_.width, desc_.height, desc_.fps_num, desc_.bitrate_target);

    return true;
}

// ----------------------------------------------------------------------------
// stop — terminate the session
// ----------------------------------------------------------------------------

void ON::Session::stop() {
    std::lock_guard<std::mutex> lock(mutex_);

    if (state_ == SessionState::TERMINATED) return;

    if (transport_) {
        transport_->stopSession();
        transport_->release();
        transport_.reset();
    }

    state_ = SessionState::TERMINATED;
    ON_TRANSPORT_LOG("[Session] Session terminated");
}

// ----------------------------------------------------------------------------
// getState — return current session state
// ----------------------------------------------------------------------------

ON::SessionState ON::Session::getState() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

// ----------------------------------------------------------------------------
// getDescription — return negotiated session parameters
// ----------------------------------------------------------------------------

const ON::SessionDesc& ON::Session::getDescription() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return desc_;
}

// ----------------------------------------------------------------------------
// setInitiatorIdentity / getInitiatorIdentity
// ----------------------------------------------------------------------------

const std::string& ON::Session::getInitiatorIdentity() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return initiator_;
}

void ON::Session::setInitiatorIdentity(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    initiator_ = id;
}

// ----------------------------------------------------------------------------
// getResponderIdentity / setResponderIdentity
// ----------------------------------------------------------------------------

const std::string& ON::Session::getResponderIdentity() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return responder_;
}

void ON::Session::setResponderIdentity(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    responder_ = id;
}

// ----------------------------------------------------------------------------
// publish — create a publisher for a stream
// ----------------------------------------------------------------------------

bool ON::Session::publish(StreamID /*stream_name*/, const SessionConfig& /*config*/) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (state_ != SessionState::ONLINE) {
        ON_TRANSPORT_LOG("[Session] Cannot publish: session not online");
        return false;
    }

    // TODO: integrate with transport publisher
    ON_TRANSPORT_LOG("[Session] Publisher creation requested (stub)");
    return true;
}

// ----------------------------------------------------------------------------
// unpublish — stop publishing a stream
// ----------------------------------------------------------------------------

void ON::Session::unpublish(StreamID /*stream_name*/) {
    std::lock_guard<std::mutex> lock(mutex_);

    // TODO: integrate with transport unpublisher
    ON_TRANSPORT_LOG("[Session] Publisher stop requested (stub)");
}

// ----------------------------------------------------------------------------
// subscribe — create a subscriber for a stream
// ----------------------------------------------------------------------------

bool ON::Session::subscribe(StreamID /*stream_name*/, const SessionConfig& /*config*/) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (state_ != SessionState::ONLINE) {
        ON_TRANSPORT_LOG("[Session] Cannot subscribe: session not online");
        return false;
    }

    // TODO: integrate with transport subscriber
    ON_TRANSPORT_LOG("[Session] Subscriber creation requested (stub)");
    return true;
}

// ----------------------------------------------------------------------------
// unsubscribe — stop subscribing to a stream
// ----------------------------------------------------------------------------

void ON::Session::unsubscribe(StreamID /*stream_name*/) {
    std::lock_guard<std::mutex> lock(mutex_);

    // TODO: integrate with transport unsubscriber
    ON_TRANSPORT_LOG("[Session] Subscriber stop requested (stub)");
}

// ----------------------------------------------------------------------------
// deliverPacket — deliver a received packet to subscriber handling
// ----------------------------------------------------------------------------

void ON::Session::deliverPacket(const ON::ON_Packet& packet) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (state_ != SessionState::ONLINE) return;

    // Update RTT/jitter metrics from control packets
    if (packet.header.type == static_cast<uint16_t>(ON::PacketType::HEARTBEAT) ||
        packet.header.type == static_cast<uint16_t>(ON::PacketType::STATS)) {
        // Simple RTT tracking — in production use proper smoothing
        // extracted from packet timestamps if available
    }

    // Log packet delivery
    ON_TRANSPORT_LOG("[Session] Delivered packet: type={}, stream={}, frame={}",
                     ON::packetTypeToString(static_cast<ON::PacketType>(packet.header.type)),
                     packet.header.stream_id, packet.header.frame_id);
}

// ----------------------------------------------------------------------------
// getPublisherStats — retrieve per-stream publisher stats
// ----------------------------------------------------------------------------

ON::PublisherStats ON::Session::getPublisherStats(StreamID /*stream_id*/) const {
    PublisherStats stats{};
    // Return zeros as stub; real values come from transport
    return stats;
}

// ----------------------------------------------------------------------------
// updatePublisherStats — receive updated stats from publisher/transport
// ----------------------------------------------------------------------------

void ON::Session::updatePublisherStats(StreamID /*stream_id*/, const PublisherStats& /*new_stats*/) {
    // Stub: stats forwarded from transport layer
}

// ----------------------------------------------------------------------------
// getSubscriberStats — retrieve per-stream subscriber stats
// ----------------------------------------------------------------------------

ON::SubscriberStats ON::Session::getSubscriberStats(StreamID /*stream_id*/) const {
    SubscriberStats stats{};
    // Return zeros as stub; real values come from transport
    return stats;
}

// ----------------------------------------------------------------------------
// updateSubscriberStats — receive updated stats from subscriber/transport
// ----------------------------------------------------------------------------

void ON::Session::updateSubscriberStats(StreamID /*stream_id*/, const SubscriberStats& /*new_stats*/) {
    // Stub: stats forwarded from transport layer
}

// ----------------------------------------------------------------------------
// getConnectionMetrics — retrieve connection-level metrics
// ----------------------------------------------------------------------------

ON::ConnectionMetrics ON::Session::getConnectionMetrics() const {
    if (transport_) {
        return transport_->getConnectionMetrics();
    }
    return ConnectionMetrics{};
}

// ----------------------------------------------------------------------------
// getUptimeMs — return session uptime in milliseconds
// ----------------------------------------------------------------------------

ON::Timestamp ON::Session::getUptimeMs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (created_at_ == 0) return 0;
    return getCurrentTimestampMs() - created_at_;
}

// ----------------------------------------------------------------------------
// setMulticastGroup — join a multicast group (LAN only)
// ----------------------------------------------------------------------------

bool ON::Session::setMulticastGroup(const std::string& /*group_addr*/) {
    // LAN multicast not yet implemented in transport stub
    return false;
}

// ----------------------------------------------------------------------------
// setStreamPriority / getStreamPriority — per-stream priority (1-7)
// ----------------------------------------------------------------------------

void ON::Session::setStreamPriority(StreamID /*stream_id*/, int priority) {
    // TODO: enforce 1-7 range, forward to transport QoS
    (void)priority;
}

int ON::Session::getStreamPriority(StreamID /*stream_id*/) const {
    return 4;  // default medium priority
}

// ----------------------------------------------------------------------------
// Factory: create a new Session instance
// ----------------------------------------------------------------------------

ON::Session::Ptr ON::Session::create() {
    return std::make_shared<Session>();
}

// ----------------------------------------------------------------------------
// Console logging (conditionally compiled)
// ----------------------------------------------------------------------------

#ifndef ON_TRANSPORT_DISABLE_LOGGING
// Redirects std::printf-style logging with [Session] prefix
// Can be compiled out by defining ON_TRANSPORT_DISABLE_LOGGING before inclusion
#endif

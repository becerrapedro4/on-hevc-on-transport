#include "secure_channel.h"

#include <chrono>
#include <cstdio>
#include <cstring>

#ifndef _WIN32
#include <arpa/inet.h>
#endif

namespace on {

namespace {

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
}

// ON packet -> wire datagram (header with the payload length filled in).
std::vector<uint8_t> serialize_packet(const Header& header, const uint8_t* payload,
                                      size_t len) {
    Header wire = header;
    wire.payload_len = static_cast<uint16_t>(len);
    auto header_bytes = serialize_header(wire);
    std::vector<uint8_t> datagram;
    datagram.reserve(kHeaderSize + len);
    datagram.insert(datagram.end(), header_bytes.begin(), header_bytes.end());
    if (len > 0 && payload != nullptr) datagram.insert(datagram.end(), payload, payload + len);
    return datagram;
}

}  // namespace

bool SecureChannel::beginServer(UdpEndpoint& endpoint, std::string* error) {
    if (!enabled_) return true;
#ifdef ON_HAVE_SECURITY
    session_.setIdentity(cert_pem_, key_pem_);
    if (!fingerprint_.empty()) session_.setPeerFingerprint(fingerprint_);
    if (!profiles_.empty()) session_.setProtectionProfiles(profiles_);
    return session_.startServer(endpoint.fd(), error);
#else
    (void)endpoint;
    setError(error, "built without the security module (configure with -DON_SECURITY=ON)");
    return false;
#endif
}

bool SecureChannel::beginClient(UdpEndpoint& endpoint, const std::string& ip,
                                uint16_t port, std::string* error) {
    if (!enabled_) return true;
#ifdef ON_HAVE_SECURITY
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    peer.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &peer.sin_addr) != 1) {
        setError(error, "invalid peer address: " + ip);
        return false;
    }
    session_.setIdentity(cert_pem_, key_pem_);
    if (!fingerprint_.empty()) session_.setPeerFingerprint(fingerprint_);
    if (!profiles_.empty()) session_.setProtectionProfiles(profiles_);
    return session_.startClient(endpoint.fd(), peer, error);
#else
    (void)endpoint;
    (void)ip;
    (void)port;
    setError(error, "built without the security module (configure with -DON_SECURITY=ON)");
    return false;
#endif
}

bool SecureChannel::handshake(int timeout_ms, std::string* error) {
    if (!enabled_) return true;
#ifdef ON_HAVE_SECURITY
    return session_.handshake(timeout_ms, error);
#else
    (void)timeout_ms;
    setError(error, "built without the security module (configure with -DON_SECURITY=ON)");
    return false;
#endif
}

std::string SecureChannel::localFingerprint() const {
#ifdef ON_HAVE_SECURITY
    return session_.localFingerprint();
#else
    return {};
#endif
}

std::string SecureChannel::peerFingerprint() const {
#ifdef ON_HAVE_SECURITY
    return session_.peerFingerprint();
#else
    return {};
#endif
}

bool SecureChannel::send(UdpEndpoint& endpoint, const Header& header,
                         const uint8_t* payload, size_t len) {
    if (!enabled_) return endpoint.send(header, payload, len);
#ifdef ON_HAVE_SECURITY
    const std::vector<uint8_t> datagram = serialize_packet(header, payload, len);
    std::lock_guard<std::mutex> lock(seal_mutex_);
    std::vector<uint8_t> sealed;
    if (!session_.protect(++seq_, header.timestamp, ssrc_, datagram.data(),
                          datagram.size(), sealed, nullptr)) {
        return false;
    }
    return endpoint.send_datagram(sealed.data(), sealed.size());
#else
    (void)endpoint;
    (void)header;
    (void)payload;
    (void)len;
    return false;
#endif
}

bool SecureChannel::sendToPeer(UdpEndpoint& endpoint, const Header& header,
                               const uint8_t* payload, size_t len) {
    if (!enabled_) return endpoint.send_to_peer(header, payload, len);
#ifdef ON_HAVE_SECURITY
    const std::vector<uint8_t> datagram = serialize_packet(header, payload, len);
    std::lock_guard<std::mutex> lock(seal_mutex_);
    std::vector<uint8_t> sealed;
    if (!session_.protect(++seq_, header.timestamp, ssrc_, datagram.data(),
                          datagram.size(), sealed, nullptr)) {
        return false;
    }
    return endpoint.send_datagram_to_peer(sealed.data(), sealed.size());
#else
    (void)endpoint;
    (void)header;
    (void)payload;
    (void)len;
    return false;
#endif
}

int SecureChannel::receive(UdpEndpoint& endpoint, Packet& out, int timeout_ms) {
    if (!enabled_) return endpoint.receive(out, timeout_ms);
#ifdef ON_HAVE_SECURITY
    using clock = std::chrono::steady_clock;
    const clock::time_point deadline =
        clock::now() + std::chrono::milliseconds(timeout_ms);
    uint8_t buffer[2048];
    for (;;) {
        const int64_t remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                      deadline - clock::now())
                                      .count();
        const int n = endpoint.receive_datagram(buffer, sizeof(buffer),
                                                remaining > 0 ? static_cast<int>(remaining) : 0);
        if (n < 0) return -1;
        if (n == 0) return 0;

        std::vector<uint8_t> plain;
        if (!session_.unprotect(buffer, static_cast<size_t>(n), plain, nullptr)) {
            // Unauthenticated or foreign datagram: drop it like a corrupt packet.
            if (clock::now() >= deadline) return 0;
            continue;
        }
        Header header{};
        if (!parse_header(plain.data(), plain.size(), header)) continue;
        if (header.payload_len > plain.size() - kHeaderSize) continue;
        out.header = header;
        out.payload.assign(plain.begin() + kHeaderSize,
                           plain.begin() + kHeaderSize + header.payload_len);
        return 1;
    }
#else
    (void)endpoint;
    (void)out;
    (void)timeout_ms;
    return -1;
#endif
}

bool printIdentityFingerprint(const std::string& cert_pem, const std::string& key_pem,
                              std::string* error) {
#ifdef ON_HAVE_SECURITY
    UdpEndpoint endpoint;
    if (!endpoint.open(0, error)) return false;
    SecureChannel channel;
    channel.enable();
    channel.setIdentity(cert_pem, key_pem);
    if (!channel.beginServer(endpoint, error)) return false;
    const std::string fingerprint = channel.localFingerprint();
    if (fingerprint.empty()) {
        setError(error, "the identity produced no fingerprint");
        return false;
    }
    std::printf("sha256 %s\n", fingerprint.c_str());
    return true;
#else
    (void)cert_pem;
    (void)key_pem;
    setError(error, "built without the security module (configure with -DON_SECURITY=ON)");
    return false;
#endif
}

}  // namespace on

#pragma once

// ============================================================================
// ON secure media channel (Fase 1C)
// ============================================================================
// Optional wrapper around the UDP media path: DTLS 1.2 handshake plus SRTP
// protection from security/ (OpenSSL + libsrtp2, no custom cryptography).
// The ON datagram (18-byte header + payload) travels as the SRTP payload, so
// the layers above only see whole ON packets.
//
// Once enabled, every datagram on the socket must go through the channel
// (media, NACK, FEC, heartbeats): the peer authenticates each one with SRTP,
// and a plaintext datagram would be rejected.
//
// Peer authentication is certificate pinning: each side is given the SHA-256
// fingerprint of the other's certificate, as in the DTLS-SRTP module. The
// identity is a fixed certificate/key pair (--cert/--key) so its fingerprint is
// the same in every process; without one a throw-away certificate is used,
// which is only useful inside one handshake.
// ============================================================================

#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "on_udp.h"

#ifdef ON_HAVE_SECURITY
#include "dtls_srtp.h"
#endif

namespace on {

class SecureChannel {
public:
    void enable() { enabled_ = true; }
    bool enabled() const { return enabled_; }

    void setPeerFingerprint(std::string sha256_hex) {
        fingerprint_ = std::move(sha256_hex);
    }

    // SRTP profiles to offer in the DTLS use_srtp extension, in preference
    // order. Empty keeps the module default (SRTP_AES128_CM_SHA1_80).
    void setProtectionProfiles(std::vector<std::string> names) {
        profiles_ = std::move(names);
    }

    // Fixed identity in PEM form (empty paths = throw-away certificate).
    void setIdentity(const std::string& cert_pem, const std::string& key_pem) {
        cert_pem_ = cert_pem;
        key_pem_ = key_pem;
    }

    // Prepare the session on the endpoint's socket. The server learns its peer
    // from the first datagram; the client is given the address explicitly.
    bool beginServer(UdpEndpoint& endpoint, std::string* error);
    bool beginClient(UdpEndpoint& endpoint, const std::string& ip, uint16_t port,
                     std::string* error);

    // Run the handshake and, when a pin is set, verify the peer certificate
    // before any SRTP key is exported.
    bool handshake(int timeout_ms, std::string* error);

    std::string localFingerprint() const;
    std::string peerFingerprint() const;

    // Send one ON packet (seals it when enabled).
    bool send(UdpEndpoint& endpoint, const Header& header, const uint8_t* payload,
              size_t len);
    bool sendToPeer(UdpEndpoint& endpoint, const Header& header, const uint8_t* payload,
                    size_t len);

    // Receive one ON packet. Returns 1 on success, 0 on timeout, -1 on error;
    // datagrams that fail SRTP authentication are dropped.
    int receive(UdpEndpoint& endpoint, Packet& out, int timeout_ms);

private:
    bool enabled_ = false;
    std::string fingerprint_;
    std::vector<std::string> profiles_;
    std::string cert_pem_;
    std::string key_pem_;
    uint32_t seq_ = 0;
    uint32_t ssrc_ = 0x4F4E5352u;  // "ONSR"
    std::mutex seal_mutex_;

#ifdef ON_HAVE_SECURITY
    DtlsSrtpSession session_;
#endif
};

// Prints "sha256 <hex>" for the identity given by cert_pem/key_pem (a
// throw-away certificate when empty). Used by --print-fingerprint so a peer can
// be pinned by a human or a test script. Returns false when this build has no
// security module.
bool printIdentityFingerprint(const std::string& cert_pem, const std::string& key_pem,
                              std::string* error);

}  // namespace on

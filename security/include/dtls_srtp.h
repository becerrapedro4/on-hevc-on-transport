#pragma once

// ============================================================================
// ON DTLS-SRTP session (Fase 1C, prototype)
// ============================================================================
// Uses OpenSSL for the DTLS handshake and libsrtp2 for media protection. No
// custom cryptography: the SRTP master keys are derived from the DTLS handshake
// with the RFC 5764 exporter label "EXTRACTOR-dtls_srtp".
//
// The module is transport-agnostic: the caller owns the UDP socket. The session
// performs the DTLS handshake over that socket (memory BIOs + select/recvfrom)
// and then protects/unprotects individual datagrams with SRTP. A datagram is
// carried as RTP: a 12-byte RTP header (V=2, PT=96) is prepended before
// protection and stripped after unprotection.
//
// Before a successful handshake, protect() and unprotect() fail: there is no
// session without a handshake.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <netinet/in.h>
#endif

namespace on {

class DtlsSrtpSession {
public:
    DtlsSrtpSession();
    ~DtlsSrtpSession();
    DtlsSrtpSession(const DtlsSrtpSession&) = delete;
    DtlsSrtpSession& operator=(const DtlsSrtpSession&) = delete;

    // Server side: wait for a client on the bound socket. The peer address is
    // learned from the first datagram.
    bool startServer(int fd, std::string* error = nullptr);

    // Client side: connect to an explicit peer address.
    bool startClient(int fd, const sockaddr_in& peer, std::string* error = nullptr);

    // Run the DTLS handshake and derive the SRTP keys. Returns false on timeout
    // or protocol error. On success the session is usable.
    bool handshake(int timeout_ms, std::string* error = nullptr);

    // Protect one datagram (prepends an RTP header, then applies SRTP).
    bool protect(uint32_t seq, uint32_t timestamp, uint32_t ssrc,
                 const uint8_t* data, size_t len,
                 std::vector<uint8_t>& out, std::string* error = nullptr);

    // Unprotect one datagram (verifies SRTP auth/replay, strips the RTP header).
    bool unprotect(const uint8_t* data, size_t len,
                   std::vector<uint8_t>& out, std::string* error = nullptr);

    // Use a fixed identity instead of a throw-away certificate: PEM encoded
    // certificate chain and private key. Must be set before start*(). The
    // fingerprint a pinned peer is expected to hold is the one of this
    // certificate, so it survives across processes.
    void setIdentity(std::string cert_pem, std::string key_pem);

    // SRTP protection profiles offered in the DTLS use_srtp extension, in
    // preference order. Empty keeps the historical single profile
    // (SRTP_AES128_CM_SHA1_80). Both peers must offer a common profile or the
    // handshake fails; the chosen one is reported by selectedProfile().
    void setProtectionProfiles(std::vector<std::string> names) {
        profiles_ = std::move(names);
    }

    // Profile the handshake negotiated (empty until it succeeds).
    const std::string& selectedProfile() const { return selected_profile_; }

    // Pin the peer certificate: SHA-256 of its DER encoding as hex (colons,
    // spaces and hyphens are ignored, case-insensitive). Must be set before
    // handshake(). When set, the handshake fails unless the peer presents
    // exactly this certificate, and no SRTP key is exported. Empty = no pin.
    void setPeerFingerprint(std::string sha256_hex);

    // SHA-256 fingerprint of our own certificate (available after start*()).
    const std::string& localFingerprint() const { return local_fingerprint_; }

    // SHA-256 fingerprint of the certificate the peer presented (after a
    // successful handshake; empty when the peer sent none).
    const std::string& peerFingerprint() const { return peer_fingerprint_; }

    bool secure() const { return secure_; }
    bool peer(sockaddr_in* out) const;
    void close();

private:
    bool createContext(std::string* error);
    bool exportAndInitSrtp(std::string* error);
    bool pumpHandshake(int timeout_ms, std::string* error);
    void drainOutgoing();

    int fd_ = -1;
    sockaddr_in peer_{};
    bool peer_set_ = false;
    bool server_ = false;
    bool secure_ = false;

    void* ctx_ = nullptr;   // SSL_CTX*
    void* ssl_ = nullptr;   // SSL*
    void* rbio_ = nullptr;  // BIO* (owned by SSL)
    void* wbio_ = nullptr;  // BIO* (owned by SSL)
    void* srtp_in_ = nullptr;   // srtp_t
    void* srtp_out_ = nullptr;  // srtp_t
    std::vector<uint8_t> key_in_;
    std::vector<uint8_t> key_out_;
    std::string identity_cert_pem_;     // fixed identity (empty = generated)
    std::string identity_key_pem_;
    std::vector<std::string> profiles_;  // offered SRTP profiles (empty = default)
    std::string selected_profile_;       // negotiated by the handshake
    std::string expected_fingerprint_;  // pinned (hex, normalized lazily)
    std::string local_fingerprint_;     // our own certificate
    std::string peer_fingerprint_;      // what the peer actually presented
};

}  // namespace on

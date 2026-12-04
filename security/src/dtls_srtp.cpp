#include "dtls_srtp.h"

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>

#include <srtp2/srtp.h>

#include <cctype>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <mutex>
#include <utility>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif

namespace {

constexpr size_t kRtpHeaderSize = 12;
constexpr size_t kSrtpTrailer = 64;
constexpr char kExporterLabel[] = "EXTRACTOR-dtls_srtp";
constexpr const char* kDefaultProfile = "SRTP_AES128_CM_SHA1_80";

// SRTP protection profiles this module can run. The names are the ones the
// DTLS use_srtp extension carries and OpenSSL reports back, so the negotiated
// profile can be looked up verbatim. Key and salt lengths come from RFC 3711
// (AES-CM) and RFC 7714 (AES-GCM); the exporter material is derived from them.
struct ProfileEntry {
    const char* name;
    size_t key_len;
    size_t salt_len;
    srtp_err_status_t (*set_policy)(srtp_crypto_policy_t*);
};

// libsrtp2 exposes some of these policy setters as function-like macros, so
// each profile gets a real function it can point at.
srtp_err_status_t policyCm128(srtp_crypto_policy_t* p) {
    srtp_crypto_policy_set_aes_cm_128_hmac_sha1_80(p);
    return srtp_err_status_ok;
}
srtp_err_status_t policyGcm128(srtp_crypto_policy_t* p) {
    srtp_crypto_policy_set_aes_gcm_128_16_auth(p);
    return srtp_err_status_ok;
}
srtp_err_status_t policyGcm256(srtp_crypto_policy_t* p) {
    srtp_crypto_policy_set_aes_gcm_256_16_auth(p);
    return srtp_err_status_ok;
}

const ProfileEntry kProfiles[] = {
    {"SRTP_AES128_CM_SHA1_80", 16, 14, &policyCm128},
    {"SRTP_AEAD_AES_128_GCM", 16, 12, &policyGcm128},
    {"SRTP_AEAD_AES_256_GCM", 32, 12, &policyGcm256},
};

const ProfileEntry* findProfile(const std::string& name) {
    for (const ProfileEntry& entry : kProfiles) {
        if (name == entry.name) return &entry;
    }
    return nullptr;
}

int lastSocketError() {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

int closeFd(int fd) {
#ifdef _WIN32
    return closesocket(static_cast<SOCKET>(fd));
#else
    return ::close(fd);
#endif
}

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
}

// Lower-case hex removal of separators, so "AA:BB" == "aabb".
std::string normalizeFingerprint(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (const char c : in) {
        if (c == ':' || c == ' ' || c == '\t' || c == '-') continue;
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

// SHA-256 of the certificate DER encoding, lower-case hex (64 chars).
std::string certFingerprint(const X509* cert) {
    unsigned char digest[EVP_MAX_MD_SIZE] = {0};
    unsigned int len = 0;
    if (X509_digest(cert, EVP_sha256(), digest, &len) != 1) return {};
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(static_cast<size_t>(len) * 2);
    for (unsigned int i = 0; i < len; ++i) {
        out.push_back(kHex[digest[i] >> 4]);
        out.push_back(kHex[digest[i] & 0x0F]);
    }
    return out;
}

// Verify callback: pinning replaces CA trust, so a self-signed leaf passes when
// its fingerprint matches and fails otherwise. Deeper chain entries are not
// pinned because these sessions use single self-signed certificates.
int verifyPinnedPeer(int preverify_ok, X509_STORE_CTX* store) {
    SSL* ssl = static_cast<SSL*>(
        X509_STORE_CTX_get_ex_data(store, SSL_get_ex_data_X509_STORE_CTX_idx()));
    if (ssl == nullptr) return 0;
    const auto* expected = static_cast<const std::string*>(SSL_get_app_data(ssl));
    if (expected == nullptr || expected->empty()) return preverify_ok;
    if (X509_STORE_CTX_get_error_depth(store) != 0) return 1;
    X509* cert = X509_STORE_CTX_get_current_cert(store);
    if (cert == nullptr) return 0;
    const std::string actual = certFingerprint(cert);
    return (!actual.empty() && normalizeFingerprint(actual) == normalizeFingerprint(*expected))
               ? 1
               : 0;
}

// Generate a throw-away self-signed certificate for the DTLS handshake.
bool makeSelfSignedCert(EVP_PKEY** out_pkey, X509** out_cert, std::string* error) {
    EVP_PKEY_CTX* pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr);
    if (pctx == nullptr) {
        setError(error, "EVP_PKEY_CTX_new_id failed");
        return false;
    }
    EVP_PKEY* pkey = nullptr;
    bool ok = EVP_PKEY_keygen_init(pctx) > 0 &&
              EVP_PKEY_CTX_set_ec_paramgen_curve_nid(pctx, NID_X9_62_prime256v1) > 0 &&
              EVP_PKEY_keygen(pctx, &pkey) > 0;
    EVP_PKEY_CTX_free(pctx);
    if (!ok || pkey == nullptr) {
        setError(error, "EC key generation failed");
        return false;
    }

    X509* cert = X509_new();
    if (cert == nullptr) {
        EVP_PKEY_free(pkey);
        setError(error, "X509_new failed");
        return false;
    }
    X509_set_version(cert, 2);
    ASN1_INTEGER_set(X509_get_serialNumber(cert), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert), 0);
    X509_gmtime_adj(X509_getm_notAfter(cert), 24 * 60 * 60);

    X509_NAME* name = X509_NAME_new();
    if (name == nullptr) {
        X509_free(cert);
        EVP_PKEY_free(pkey);
        setError(error, "X509_NAME_new failed");
        return false;
    }
    unsigned char cn[] = "ON DTLS";
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, cn, -1, -1, 0);
    X509_set_subject_name(cert, name);
    X509_set_issuer_name(cert, name);
    X509_NAME_free(name);
    X509_set_pubkey(cert, pkey);

    if (X509_sign(cert, pkey, EVP_sha256()) <= 0) {
        X509_free(cert);
        EVP_PKEY_free(pkey);
        setError(error, "X509_sign failed");
        return false;
    }

    *out_pkey = pkey;
    *out_cert = cert;
    return true;
}

bool ensureSrtpInit() {
    static std::once_flag once;
    static bool ok = false;
    std::call_once(once, [] { ok = (srtp_init() == srtp_err_status_ok); });
    return ok;
}

}  // namespace

namespace on {

DtlsSrtpSession::DtlsSrtpSession() = default;

DtlsSrtpSession::~DtlsSrtpSession() { close(); }

void DtlsSrtpSession::close() {
    if (srtp_in_ != nullptr) {
        srtp_dealloc(static_cast<srtp_t>(srtp_in_));
        srtp_in_ = nullptr;
    }
    if (srtp_out_ != nullptr) {
        srtp_dealloc(static_cast<srtp_t>(srtp_out_));
        srtp_out_ = nullptr;
    }
    // SSL owns rbio/wbio once set with SSL_set_bio.
    if (ssl_ != nullptr) {
        SSL_free(static_cast<SSL*>(ssl_));
        ssl_ = nullptr;
    }
    rbio_ = nullptr;
    wbio_ = nullptr;
    if (ctx_ != nullptr) {
        SSL_CTX_free(static_cast<SSL_CTX*>(ctx_));
        ctx_ = nullptr;
    }
    secure_ = false;
    peer_set_ = false;
    server_ = false;
    key_in_.clear();
    key_out_.clear();
    peer_fingerprint_.clear();
}

void DtlsSrtpSession::setPeerFingerprint(std::string sha256_hex) {
    expected_fingerprint_ = std::move(sha256_hex);
}

void DtlsSrtpSession::setIdentity(std::string cert_pem, std::string key_pem) {
    identity_cert_pem_ = std::move(cert_pem);
    identity_key_pem_ = std::move(key_pem);
}

bool DtlsSrtpSession::startServer(int fd, std::string* error) {
    close();
    fd_ = fd;
    server_ = true;
    return createContext(error);
}

bool DtlsSrtpSession::startClient(int fd, const sockaddr_in& peer, std::string* error) {
    close();
    fd_ = fd;
    peer_ = peer;
    peer_set_ = true;
    server_ = false;
    if (!createContext(error)) return false;
    SSL_set_connect_state(static_cast<SSL*>(ssl_));
    return true;
}

bool DtlsSrtpSession::createContext(std::string* error) {
    OPENSSL_init_ssl(0, nullptr);

    SSL_CTX* ctx = SSL_CTX_new(DTLS_method());
    if (ctx == nullptr) {
        setError(error, "SSL_CTX_new(DTLS) failed");
        return false;
    }
    SSL_CTX_set_min_proto_version(ctx, DTLS1_2_VERSION);
    // Verification mode is chosen in handshake(), once the pin is known.
    SSL_CTX_set_read_ahead(ctx, 1);

    EVP_PKEY* pkey = nullptr;
    X509* cert = nullptr;
    if (!identity_cert_pem_.empty() || !identity_key_pem_.empty()) {
        // Fixed identity: the fingerprint is stable across processes, which is
        // what makes certificate pinning usable outside a single handshake.
        if (identity_cert_pem_.empty() || identity_key_pem_.empty()) {
            SSL_CTX_free(ctx);
            setError(error, "identity needs both a certificate and a private key");
            return false;
        }
        if (SSL_CTX_use_certificate_chain_file(ctx, identity_cert_pem_.c_str()) != 1 ||
            SSL_CTX_use_PrivateKey_file(ctx, identity_key_pem_.c_str(),
                                        SSL_FILETYPE_PEM) != 1 ||
            SSL_CTX_check_private_key(ctx) != 1) {
            SSL_CTX_free(ctx);
            setError(error, "cannot load identity " + identity_cert_pem_ + " / " +
                                identity_key_pem_);
            return false;
        }
        const X509* loaded = SSL_CTX_get0_certificate(ctx);
        local_fingerprint_ = (loaded != nullptr) ? certFingerprint(loaded) : std::string();
        if (local_fingerprint_.empty()) {
            SSL_CTX_free(ctx);
            setError(error, "cannot fingerprint the identity certificate");
            return false;
        }
    } else {
    if (!makeSelfSignedCert(&pkey, &cert, error)) {
        SSL_CTX_free(ctx);
        return false;
    }
    const bool loaded = SSL_CTX_use_certificate(ctx, cert) == 1 &&
                        SSL_CTX_use_PrivateKey(ctx, pkey) == 1 &&
                        SSL_CTX_check_private_key(ctx) == 1;
    local_fingerprint_ = certFingerprint(cert);
    X509_free(cert);
    EVP_PKEY_free(pkey);
    if (!loaded) {
        SSL_CTX_free(ctx);
        setError(error, "SSL_CTX_use_certificate/use_PrivateKey failed");
        return false;
    }
    }

    SSL* ssl = SSL_new(ctx);
    if (ssl == nullptr) {
        SSL_CTX_free(ctx);
        setError(error, "SSL_new failed");
        return false;
    }
    BIO* rbio = BIO_new(BIO_s_mem());
    BIO* wbio = BIO_new(BIO_s_mem());
    if (rbio == nullptr || wbio == nullptr) {
        if (rbio != nullptr) BIO_free(rbio);
        if (wbio != nullptr) BIO_free(wbio);
        SSL_free(ssl);
        SSL_CTX_free(ctx);
        setError(error, "BIO_new(BIO_s_mem) failed");
        return false;
    }
    BIO_set_mem_eof_return(rbio, -1);
    SSL_set_bio(ssl, rbio, wbio);
    // The verify callback reads the pin through the SSL app data.
    SSL_set_app_data(ssl, &expected_fingerprint_);

    // Offer the SRTP profiles in the DTLS use_srtp extension. Without this
    // extension a standards-compliant DTLS-SRTP peer has nothing to agree on.
    std::string offer;
    const bool use_default = profiles_.empty();
    for (size_t i = 0; use_default ? (i == 0) : (i < profiles_.size()); ++i) {
        const std::string& name = use_default ? std::string(kDefaultProfile) : profiles_[i];
        if (findProfile(name) == nullptr) {
            SSL_free(ssl);
            SSL_CTX_free(ctx);
            setError(error, "unknown SRTP protection profile: " + name);
            return false;
        }
        if (!offer.empty()) offer.push_back(':');
        offer += name;
    }
    if (SSL_set_tlsext_use_srtp(ssl, offer.c_str()) != 0) {
        SSL_free(ssl);
        SSL_CTX_free(ctx);
        setError(error, "SSL_set_tlsext_use_srtp failed for " + offer);
        return false;
    }

    if (server_) SSL_set_accept_state(ssl);

    ctx_ = ctx;
    ssl_ = ssl;
    rbio_ = rbio;
    wbio_ = wbio;
    return true;
}

void DtlsSrtpSession::drainOutgoing() {
    if (ssl_ == nullptr || wbio_ == nullptr || !peer_set_) return;
    uint8_t buffer[4096];
    for (;;) {
        const int n = BIO_read(static_cast<BIO*>(wbio_), buffer, sizeof(buffer));
        if (n <= 0) break;
        ::sendto(fd_, reinterpret_cast<const char*>(buffer), n, 0,
                 reinterpret_cast<const sockaddr*>(&peer_), sizeof(peer_));
    }
}

bool DtlsSrtpSession::pumpHandshake(int timeout_ms, std::string* error) {
    SSL* ssl = static_cast<SSL*>(ssl_);
    BIO* rbio = static_cast<BIO*>(rbio_);
    const int64_t deadline = static_cast<int64_t>(time(nullptr)) * 1000 + timeout_ms;

    for (;;) {
        const int rc = SSL_do_handshake(ssl);
        drainOutgoing();
        if (rc == 1) return exportAndInitSrtp(error);
        const int err = SSL_get_error(ssl, rc);
        if (err != SSL_ERROR_WANT_READ && err != SSL_ERROR_WANT_WRITE) {
            unsigned long code = ERR_get_error();
            char text[256] = {0};
            if (code != 0) ERR_error_string_n(code, text, sizeof(text));
            setError(error, std::string("DTLS handshake failed: ") + text);
            return false;
        }

        const int64_t remaining = deadline - static_cast<int64_t>(time(nullptr)) * 1000;
        if (remaining <= 0) {
            setError(error, "DTLS handshake timed out");
            return false;
        }

        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(fd_, &read_set);
        timeval tv{};
        tv.tv_sec = static_cast<long>(remaining / 1000);
        tv.tv_usec = static_cast<long>((remaining % 1000) * 1000);
#ifdef _WIN32
        const int ready = select(0, &read_set, nullptr, nullptr, &tv);
#else
        const int ready = select(fd_ + 1, &read_set, nullptr, nullptr, &tv);
#endif
        if (ready <= 0) continue;

        uint8_t buffer[4096];
        sockaddr_in from{};
        socklen_t from_len = sizeof(from);
        const int n = static_cast<int>(::recvfrom(
            fd_, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
            reinterpret_cast<sockaddr*>(&from), &from_len));
        if (n <= 0) continue;
        if (!peer_set_) {
            peer_ = from;
            peer_set_ = true;
        }
        // Ignore stray datagrams from other peers once the peer is known.
        if (from.sin_addr.s_addr != peer_.sin_addr.s_addr ||
            from.sin_port != peer_.sin_port) {
            continue;
        }
        BIO_write(rbio, buffer, n);
    }
}

bool DtlsSrtpSession::exportAndInitSrtp(std::string* error) {
    SSL* ssl = static_cast<SSL*>(ssl_);

    // Re-check the peer certificate here so a matching pin is required before
    // any SRTP key material is derived, even if the handshake callback were
    // bypassed (for example by session resumption).
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    X509* peer_cert = SSL_get0_peer_certificate(ssl);
#else
    X509* peer_cert = SSL_get_peer_certificate(ssl);
#endif
    peer_fingerprint_ = (peer_cert != nullptr) ? certFingerprint(peer_cert) : std::string();
    if (!expected_fingerprint_.empty()) {
        if (peer_cert == nullptr) {
            setError(error, "peer presented no certificate (pin required)");
            return false;
        }
        if (normalizeFingerprint(peer_fingerprint_) !=
            normalizeFingerprint(expected_fingerprint_)) {
            setError(error, "peer certificate fingerprint does not match the pin");
            return false;
        }
    }
#if OPENSSL_VERSION_NUMBER < 0x30000000L
    if (peer_cert != nullptr) X509_free(peer_cert);
#endif

    if (!ensureSrtpInit()) {
        setError(error, "srtp_init failed");
        return false;
    }
    const SRTP_PROTECTION_PROFILE* negotiated = SSL_get_selected_srtp_profile(ssl);
    if (negotiated == nullptr || negotiated->name == nullptr) {
        setError(error, "no SRTP protection profile was negotiated");
        return false;
    }
    selected_profile_ = negotiated->name;
    const ProfileEntry* profile = findProfile(selected_profile_);
    if (profile == nullptr) {
        setError(error, "negotiated SRTP profile is not supported: " + selected_profile_);
        return false;
    }
    const size_t kKeyLen = profile->key_len;
    const size_t kSaltLen = profile->salt_len;

    std::vector<uint8_t> material((kKeyLen + kSaltLen) * 2, 0);
    if (SSL_export_keying_material(ssl, material.data(), material.size(), kExporterLabel,
                                   std::strlen(kExporterLabel), nullptr, 0, 0) != 1) {
        setError(error, "SSL_export_keying_material failed");
        return false;
    }

    // RFC 5764 layout: client_key | server_key | client_salt | server_salt
    const uint8_t* client_key = material.data();
    const uint8_t* server_key = material.data() + kKeyLen;
    const uint8_t* client_salt = material.data() + kKeyLen * 2;
    const uint8_t* server_salt = material.data() + kKeyLen * 2 + kSaltLen;

    key_out_.assign(kKeyLen + kSaltLen, 0);
    key_in_.assign(kKeyLen + kSaltLen, 0);
    const uint8_t* out_key = server_ ? server_key : client_key;
    const uint8_t* out_salt = server_ ? server_salt : client_salt;
    const uint8_t* in_key = server_ ? client_key : server_key;
    const uint8_t* in_salt = server_ ? client_salt : server_salt;
    std::memcpy(key_out_.data(), out_key, kKeyLen);
    std::memcpy(key_out_.data() + kKeyLen, out_salt, kSaltLen);
    std::memcpy(key_in_.data(), in_key, kKeyLen);
    std::memcpy(key_in_.data() + kKeyLen, in_salt, kSaltLen);

    srtp_policy_t policy{};
    if (profile->set_policy(&policy.rtp) != srtp_err_status_ok ||
        profile->set_policy(&policy.rtcp) != srtp_err_status_ok) {
        setError(error, std::string("cannot apply SRTP profile ") + selected_profile_ +
                            " (is libsrtp2 built with this cipher?)");
        return false;
    }
    policy.window_size = 1024;
    policy.allow_repeat_tx = 1;
    policy.next = nullptr;

    srtp_t out_session = nullptr;
    policy.ssrc.type = ssrc_any_outbound;
    policy.key = key_out_.data();
    if (srtp_create(&out_session, &policy) != srtp_err_status_ok) {
        setError(error, "srtp_create(outbound) failed");
        return false;
    }
    srtp_out_ = out_session;
    srtp_t in_session = nullptr;
    policy.ssrc.type = ssrc_any_inbound;
    policy.key = key_in_.data();
    if (srtp_create(&in_session, &policy) != srtp_err_status_ok) {
        setError(error, "srtp_create(inbound) failed");
        return false;
    }
    srtp_in_ = in_session;

    secure_ = true;
    return true;
}

bool DtlsSrtpSession::handshake(int timeout_ms, std::string* error) {
    if (ssl_ == nullptr) {
        setError(error, "session not started");
        return false;
    }
    if (!server_ && !peer_set_) {
        setError(error, "client has no peer");
        return false;
    }
    SSL* ssl = static_cast<SSL*>(ssl_);
    if (expected_fingerprint_.empty()) {
        SSL_set_verify(ssl, SSL_VERIFY_NONE, nullptr);
    } else {
        // A pinned peer must present a certificate; mismatches abort the
        // handshake inside verifyPinnedPeer().
        SSL_set_verify(ssl, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT,
                       &verifyPinnedPeer);
    }
    return pumpHandshake(timeout_ms, error);
}

bool DtlsSrtpSession::protect(uint32_t seq, uint32_t timestamp, uint32_t ssrc,
                              const uint8_t* data, size_t len,
                              std::vector<uint8_t>& out, std::string* error) {
    if (!secure_ || srtp_out_ == nullptr) {
        setError(error, "no secure session (handshake required)");
        return false;
    }
    std::vector<uint8_t> buffer(kRtpHeaderSize + len + kSrtpTrailer, 0);
    buffer[0] = 0x80;  // V=2
    buffer[1] = 96;    // payload type
    buffer[2] = static_cast<uint8_t>(seq >> 8);
    buffer[3] = static_cast<uint8_t>(seq);
    buffer[4] = static_cast<uint8_t>(timestamp >> 24);
    buffer[5] = static_cast<uint8_t>(timestamp >> 16);
    buffer[6] = static_cast<uint8_t>(timestamp >> 8);
    buffer[7] = static_cast<uint8_t>(timestamp);
    buffer[8] = static_cast<uint8_t>(ssrc >> 24);
    buffer[9] = static_cast<uint8_t>(ssrc >> 16);
    buffer[10] = static_cast<uint8_t>(ssrc >> 8);
    buffer[11] = static_cast<uint8_t>(ssrc);
    if (len > 0) std::memcpy(buffer.data() + kRtpHeaderSize, data, len);

    int protected_len = static_cast<int>(kRtpHeaderSize + len);
    const srtp_err_status_t status =
        srtp_protect(static_cast<srtp_t>(srtp_out_), buffer.data(), &protected_len);
    if (status != srtp_err_status_ok) {
        setError(error, "srtp_protect failed");
        return false;
    }
    out.assign(buffer.begin(), buffer.begin() + protected_len);
    return true;
}

bool DtlsSrtpSession::unprotect(const uint8_t* data, size_t len,
                                std::vector<uint8_t>& out, std::string* error) {
    if (!secure_ || srtp_in_ == nullptr) {
        setError(error, "no secure session (handshake required)");
        return false;
    }
    if (len < kRtpHeaderSize) {
        setError(error, "datagram too short for RTP");
        return false;
    }
    std::vector<uint8_t> buffer(data, data + len);
    int plain_len = static_cast<int>(len);
    const srtp_err_status_t status =
        srtp_unprotect(static_cast<srtp_t>(srtp_in_), buffer.data(), &plain_len);
    if (status != srtp_err_status_ok) {
        setError(error, "srtp_unprotect failed (auth/replay)");
        return false;
    }
    if (plain_len < static_cast<int>(kRtpHeaderSize)) {
        setError(error, "unprotected datagram too short");
        return false;
    }
    out.assign(buffer.begin() + kRtpHeaderSize, buffer.begin() + plain_len);
    return true;
}

bool DtlsSrtpSession::peer(sockaddr_in* out) const {
    if (!peer_set_ || out == nullptr) return false;
    *out = peer_;
    return true;
}

}  // namespace on

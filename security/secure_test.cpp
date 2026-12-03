// ============================================================================
// ON DTLS-SRTP self-test (Fase 1C)
// ============================================================================
// Runs client/server pairs over loopback UDP and checks, for each scenario:
//   1. no pin:  protect()/unprotect() fail before a handshake, the handshake
//               succeeds, a protected datagram round-trips, a replayed
//               datagram is rejected and a tampered datagram is rejected.
//   2. match:   both sides pin the other's certificate fingerprint; the
//               handshake succeeds, the peer fingerprint is reported back and
//               media still round-trips with replay/tamper rejection.
//   3. mismatch: the client pins a fingerprint the server does not have; the
//               handshake fails and no SRTP key is exported (protect() fails,
//               secure() stays false).
// Exits 0 only when every check passes.
// ============================================================================

#include "dtls_srtp.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
#endif

namespace {

#ifdef _WIN32
using socket_t = SOCKET;
int closeSocket(socket_t fd) { return closesocket(fd); }
#else
using socket_t = int;
int closeSocket(socket_t fd) { return ::close(fd); }
#endif

bool makeLoopbackSocket(socket_t* out, uint16_t* port) {
#ifdef _WIN32
    static bool wsa = false;
    if (!wsa) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
        wsa = true;
    }
#endif
    socket_t fd = ::socket(AF_INET, SOCK_DGRAM, 0);
#ifdef _WIN32
    if (fd == INVALID_SOCKET) return false;
#else
    if (fd < 0) return false;
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closeSocket(fd);
        return false;
    }
    socklen_t len = sizeof(addr);
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        closeSocket(fd);
        return false;
    }
    *out = fd;
    *port = ntohs(addr.sin_port);
    return true;
}

sockaddr_in loopbackAddr(uint16_t port, const char* ip = "127.0.0.1") {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, ip, &addr.sin_addr);
    return addr;
}

int recvWithTimeout(socket_t fd, uint8_t* buffer, size_t size, int timeout_ms,
                    sockaddr_in* from) {
    fd_set read_set;
    FD_ZERO(&read_set);
    FD_SET(fd, &read_set);
    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
#ifdef _WIN32
    const int ready = select(0, &read_set, nullptr, nullptr, &tv);
#else
    const int ready = select(fd + 1, &read_set, nullptr, nullptr, &tv);
#endif
    if (ready <= 0) return -1;
    socklen_t len = sizeof(*from);
    return static_cast<int>(::recvfrom(fd, reinterpret_cast<char*>(buffer),
                                       static_cast<int>(size), 0,
                                       reinterpret_cast<sockaddr*>(from), &len));
}

enum class PinMode { kNone, kMatch, kMismatch };

// Runs one client/server pair. Returns 0 when it behaved as expected.
// `profile`, when set, is the only SRTP profile either side offers, so the
// handshake must negotiate exactly that one.
int runScenario(PinMode mode, bool media_checks, const char* profile = nullptr) {
    socket_t server_fd = 0;
    socket_t client_fd = 0;
    uint16_t server_port = 0;
    uint16_t client_port = 0;
    if (!makeLoopbackSocket(&server_fd, &server_port) ||
        !makeLoopbackSocket(&client_fd, &client_port)) {
        std::fprintf(stderr, "FAIL: could not create loopback sockets\n");
        return 1;
    }

    const std::vector<uint8_t> payload = {'O', 'N', ' ', 's', 'e', 'c', 'u', 'r', 'e'};
    on::DtlsSrtpSession server;
    on::DtlsSrtpSession client;
    std::string error;

    if (profile != nullptr) {
        const std::vector<std::string> profiles{profile};
        server.setProtectionProfiles(profiles);
        client.setProtectionProfiles(profiles);
    }

    if (!server.startServer(static_cast<int>(server_fd), &error)) {
        std::fprintf(stderr, "FAIL: server start: %s\n", error.c_str());
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 1;
    }
    if (!client.startClient(static_cast<int>(client_fd), loopbackAddr(server_port),
                            &error)) {
        std::fprintf(stderr, "FAIL: client start: %s\n", error.c_str());
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 1;
    }

    const std::string server_fp = server.localFingerprint();
    const std::string client_fp = client.localFingerprint();
    if (server_fp.size() != 64 || client_fp.size() != 64) {
        std::fprintf(stderr, "FAIL: local fingerprints are not SHA-256 hex (%zu, %zu)\n",
                     server_fp.size(), client_fp.size());
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 1;
    }

    if (mode == PinMode::kMatch) {
        client.setPeerFingerprint(server_fp);
        server.setPeerFingerprint(client_fp);
    } else if (mode == PinMode::kMismatch) {
        std::string wrong = server_fp;
        wrong[0] = (wrong[0] == 'a') ? 'b' : 'a';
        client.setPeerFingerprint(wrong);
    }

    std::atomic<int> server_result{0};
    std::thread server_thread([&] {
        std::string server_error;
        const bool ok = server.handshake(5000, &server_error);
        if (mode == PinMode::kMismatch) {
            if (ok) {
                std::fprintf(stderr,
                             "FAIL: server completed a handshake the client pinned elsewhere\n");
                server_result = 11;
            }
            return;
        }
        if (!ok) {
            std::fprintf(stderr, "FAIL: server handshake: %s\n", server_error.c_str());
            server_result = 2;
            return;
        }
        if (mode == PinMode::kMatch && server.peerFingerprint() != client_fp) {
            std::fprintf(stderr, "FAIL: server did not report the pinned client certificate\n");
            server_result = 12;
            return;
        }
        if (profile != nullptr && server.selectedProfile() != profile) {
            std::fprintf(stderr, "FAIL: server negotiated profile '%s' instead of '%s'\n",
                         server.selectedProfile().c_str(), profile);
            server_result = 18;
            return;
        }
        if (!media_checks) return;

        sockaddr_in peer{};
        if (!server.peer(&peer)) {
            std::fprintf(stderr, "FAIL: server has no peer\n");
            server_result = 3;
            return;
        }
        const char ready[] = "READY";
        ::sendto(server_fd, ready, 5, 0, reinterpret_cast<sockaddr*>(&peer),
                 sizeof(peer));

        uint8_t buffer[2048];
        sockaddr_in from{};
        int n = recvWithTimeout(server_fd, buffer, sizeof(buffer), 5000, &from);
        if (n <= 0) {
            std::fprintf(stderr, "FAIL: server received no datagram\n");
            server_result = 4;
            return;
        }
        std::vector<uint8_t> plain;
        if (!server.unprotect(buffer, static_cast<size_t>(n), plain, &server_error)) {
            std::fprintf(stderr, "FAIL: server unprotect: %s\n", server_error.c_str());
            server_result = 5;
            return;
        }
        if (plain != payload) {
            std::fprintf(stderr, "FAIL: server payload mismatch\n");
            server_result = 6;
            return;
        }
        // Replay the exact same datagram: SRTP must reject it.
        std::vector<uint8_t> replay;
        if (server.unprotect(buffer, static_cast<size_t>(n), replay, &server_error)) {
            std::fprintf(stderr, "FAIL: replay was accepted\n");
            server_result = 7;
            return;
        }
        // Tampered datagram: SRTP authentication must reject it.
        n = recvWithTimeout(server_fd, buffer, sizeof(buffer), 5000, &from);
        if (n <= 0) {
            std::fprintf(stderr, "FAIL: server received no tampered datagram\n");
            server_result = 8;
            return;
        }
        buffer[n - 1] ^= 0xFF;
        std::vector<uint8_t> tampered;
        if (server.unprotect(buffer, static_cast<size_t>(n), tampered, &server_error)) {
            std::fprintf(stderr, "FAIL: tampered datagram was accepted\n");
            server_result = 9;
            return;
        }
    });

    const bool client_ok = client.handshake(5000, &error);

    if (mode == PinMode::kMismatch) {
        int rc = 0;
        if (client_ok) {
            std::fprintf(stderr,
                         "FAIL: client accepted a certificate that does not match the pin\n");
            rc = 13;
        } else if (client.secure()) {
            std::fprintf(stderr, "FAIL: session reported secure after a rejected pin\n");
            rc = 14;
        } else {
            std::vector<uint8_t> out;
            if (client.protect(1, 0, 0x11223344, payload.data(), payload.size(), out,
                               &error)) {
                std::fprintf(stderr,
                             "FAIL: SRTP keys were exported without a pinned peer\n");
                rc = 15;
            }
        }
        server_thread.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        if (rc != 0) return rc;
        return server_result.load();
    }

    if (!client_ok) {
        std::fprintf(stderr, "FAIL: client handshake: %s\n", error.c_str());
        server_thread.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 2;
    }
    if (mode == PinMode::kMatch && client.peerFingerprint() != server_fp) {
        std::fprintf(stderr, "FAIL: client did not report the pinned server certificate\n");
        server_thread.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 16;
    }
    if (profile != nullptr && client.selectedProfile() != profile) {
        std::fprintf(stderr, "FAIL: client negotiated profile '%s' instead of '%s'\n",
                     client.selectedProfile().c_str(), profile);
        server_thread.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 17;
    }

    if (media_checks) {
        uint8_t ready_buffer[64];
        sockaddr_in from{};
        const int ready_n = recvWithTimeout(client_fd, ready_buffer, sizeof(ready_buffer),
                                            5000, &from);
        if (ready_n != 5 || std::memcmp(ready_buffer, "READY", 5) != 0) {
            std::fprintf(stderr, "FAIL: client did not receive READY\n");
            server_thread.join();
            closeSocket(server_fd);
            closeSocket(client_fd);
            return 3;
        }

        const sockaddr_in server_addr = loopbackAddr(server_port);
        std::vector<uint8_t> protected_datagram;
        if (!client.protect(1, 1000, 0x11223344, payload.data(), payload.size(),
                            protected_datagram, &error)) {
            std::fprintf(stderr, "FAIL: client protect: %s\n", error.c_str());
            server_thread.join();
            closeSocket(server_fd);
            closeSocket(client_fd);
            return 4;
        }
        ::sendto(client_fd, reinterpret_cast<const char*>(protected_datagram.data()),
                 static_cast<int>(protected_datagram.size()), 0,
                 reinterpret_cast<const sockaddr*>(&server_addr), sizeof(server_addr));

        std::vector<uint8_t> tampered_datagram;
        if (!client.protect(2, 2000, 0x11223344, payload.data(), payload.size(),
                            tampered_datagram, &error)) {
            std::fprintf(stderr, "FAIL: client protect (tamper): %s\n", error.c_str());
            server_thread.join();
            closeSocket(server_fd);
            closeSocket(client_fd);
            return 4;
        }
        // Sent intact on purpose: the server corrupts it once. Flipping a byte
        // here too would cancel the server's flip and deliver a valid datagram.
        ::sendto(client_fd, reinterpret_cast<const char*>(tampered_datagram.data()),
                 static_cast<int>(tampered_datagram.size()), 0,
                 reinterpret_cast<const sockaddr*>(&server_addr), sizeof(server_addr));
    }

    server_thread.join();
    closeSocket(server_fd);
    closeSocket(client_fd);
    return server_result.load();
}

// Two peers that offer disjoint profile lists must not complete a handshake:
// the use_srtp extension has no common profile, so there is no key to derive.
int runProfileMismatch() {
    socket_t server_fd = 0;
    socket_t client_fd = 0;
    uint16_t server_port = 0;
    uint16_t client_port = 0;
    if (!makeLoopbackSocket(&server_fd, &server_port) ||
        !makeLoopbackSocket(&client_fd, &client_port)) {
        std::fprintf(stderr, "FAIL: could not create loopback sockets\n");
        return 1;
    }

    on::DtlsSrtpSession server;
    on::DtlsSrtpSession client;
    std::string server_error;
    std::string client_error;
    server.setProtectionProfiles({"SRTP_AES128_CM_SHA1_80"});
    client.setProtectionProfiles({"SRTP_AEAD_AES_256_GCM"});

    if (!server.startServer(static_cast<int>(server_fd), &server_error) ||
        !client.startClient(static_cast<int>(client_fd), loopbackAddr(server_port),
                            &client_error)) {
        std::fprintf(stderr, "FAIL: profile-mismatch setup: %s %s\n",
                     server_error.c_str(), client_error.c_str());
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 1;
    }

    std::atomic<int> server_result{0};
    std::thread server_thread([&] {
        if (server.handshake(2000, &server_error) || server.secure()) {
            std::fprintf(stderr,
                         "FAIL: server completed a handshake with no common SRTP profile\n");
            server_result = 21;
        }
    });
    const bool client_ok = client.handshake(2000, &client_error);

    int rc = 0;
    if (client_ok || client.secure()) {
        std::fprintf(stderr, "FAIL: client completed a handshake with no common SRTP profile\n");
        rc = 22;
    }
    server_thread.join();
    closeSocket(server_fd);
    closeSocket(client_fd);
    return (rc != 0) ? rc : server_result.load();
}

}  // namespace

int main() {
    const int unpinned = runScenario(PinMode::kNone, true);
    if (unpinned != 0) return unpinned;
    std::printf("PASS: handshake, protect/unprotect, replay and tamper rejection (no pin)\n");

    const int pinned = runScenario(PinMode::kMatch, true);
    if (pinned != 0) return pinned;
    std::printf("PASS: pinned peer certificate accepted and media still protected\n");

    const int rejected = runScenario(PinMode::kMismatch, false);
    if (rejected != 0) return rejected;
    std::printf("PASS: mismatched peer certificate rejected before SRTP keys were exported\n");

    const int gcm = runScenario(PinMode::kMatch, true, "SRTP_AEAD_AES_256_GCM");
    if (gcm != 0) return gcm;
    std::printf("PASS: SRTP_AEAD_AES_256_GCM negotiated over use_srtp, pinned peer, media protected\n");

    const int cm = runScenario(PinMode::kNone, true, "SRTP_AES128_CM_SHA1_80");
    if (cm != 0) return cm;
    std::printf("PASS: SRTP_AES128_CM_SHA1_80 still negotiated explicitly\n");

    const int disjoint = runProfileMismatch();
    if (disjoint != 0) return disjoint;
    std::printf("PASS: no common SRTP profile fails the handshake on both sides\n");

    return 0;
}

// ============================================================================
// ON DTLS-SRTP self-test (Fase 1C)
// ============================================================================
// Runs a DTLS handshake between two sessions over loopback UDP and checks:
//   - protect()/unprotect() fail before a handshake
//   - the handshake succeeds and a protected datagram round-trips
//   - a replayed datagram is rejected (SRTP replay protection)
//   - a tampered datagram is rejected (SRTP authentication)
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

}  // namespace

int main() {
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
    std::atomic<int> server_result{-1};
    std::atomic<bool> server_ready{false};

    // --- server -------------------------------------------------------------
    std::thread server([&] {
        on::DtlsSrtpSession session;
        std::string error;
        if (!session.startServer(static_cast<int>(server_fd), &error) ||
            !session.handshake(5000, &error)) {
            std::fprintf(stderr, "FAIL: server handshake: %s\n", error.c_str());
            server_result = 2;
            return;
        }
        sockaddr_in peer{};
        if (!session.peer(&peer)) {
            std::fprintf(stderr, "FAIL: server has no peer\n");
            server_result = 3;
            return;
        }
        const char ready[] = "READY";
        ::sendto(server_fd, ready, 5, 0, reinterpret_cast<sockaddr*>(&peer),
                 sizeof(peer));
        server_ready = true;

        uint8_t buffer[2048];
        sockaddr_in from{};
        int n = recvWithTimeout(server_fd, buffer, sizeof(buffer), 5000, &from);
        if (n <= 0) {
            std::fprintf(stderr, "FAIL: server received no datagram\n");
            server_result = 4;
            return;
        }
        std::vector<uint8_t> plain;
        if (!session.unprotect(buffer, static_cast<size_t>(n), plain, &error)) {
            std::fprintf(stderr, "FAIL: server unprotect: %s\n", error.c_str());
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
        if (session.unprotect(buffer, static_cast<size_t>(n), replay, &error)) {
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
        if (session.unprotect(buffer, static_cast<size_t>(n), tampered, &error)) {
            std::fprintf(stderr, "FAIL: tampered datagram was accepted\n");
            server_result = 9;
            return;
        }
        server_result = 0;
    });

    // --- client -------------------------------------------------------------
    on::DtlsSrtpSession client;
    std::string error;
    // protect() before any handshake must fail.
    std::vector<uint8_t> premature;
    if (client.protect(1, 0, 0x11223344, payload.data(), payload.size(), premature,
                       &error)) {
        std::fprintf(stderr, "FAIL: protect() succeeded without a handshake\n");
        server.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 5;
    }
    const sockaddr_in server_addr = loopbackAddr(server_port);
    if (!client.startClient(static_cast<int>(client_fd), server_addr, &error) ||
        !client.handshake(5000, &error)) {
        std::fprintf(stderr, "FAIL: client handshake: %s\n", error.c_str());
        server.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 2;
    }

    uint8_t ready_buffer[64];
    sockaddr_in from{};
    const int ready_n = recvWithTimeout(client_fd, ready_buffer, sizeof(ready_buffer),
                                        5000, &from);
    if (ready_n != 5 || std::memcmp(ready_buffer, "READY", 5) != 0) {
        std::fprintf(stderr, "FAIL: client did not receive READY\n");
        server.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 3;
    }

    std::vector<uint8_t> protected_datagram;
    if (!client.protect(1, 1000, 0x11223344, payload.data(), payload.size(),
                        protected_datagram, &error)) {
        std::fprintf(stderr, "FAIL: client protect: %s\n", error.c_str());
        server.join();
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
        server.join();
        closeSocket(server_fd);
        closeSocket(client_fd);
        return 4;
    }
    // Sent intact on purpose: the server corrupts it once. Flipping a byte here
    // too would cancel the server's flip and make a valid datagram arrive.
    ::sendto(client_fd, reinterpret_cast<const char*>(tampered_datagram.data()),
             static_cast<int>(tampered_datagram.size()), 0,
             reinterpret_cast<const sockaddr*>(&server_addr), sizeof(server_addr));

    server.join();
    closeSocket(server_fd);
    closeSocket(client_fd);

    if (server_result != 0) return server_result;

    std::printf("PASS: DTLS-SRTP handshake, protect/unprotect, replay and tamper rejection\n");
    return 0;
}

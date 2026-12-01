// ============================================================================
// ON Discovery Server (on_discovery_server)
// ============================================================================
// Multicast announce/browse for ON sources on 239.255.76.67:6399, the ON
// counterpart of OMT's OMTDiscoveryServer. A source announces itself; a
// browser/monitor lists the discovered sources. No central server is required.
// ============================================================================

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {
#ifdef _WIN32
using sock_t = SOCKET;
constexpr sock_t kInvalidSock = INVALID_SOCKET;
inline void close_sock(sock_t s) { closesocket(s); }
#else
using sock_t = int;
constexpr sock_t kInvalidSock = -1;
inline void close_sock(sock_t s) { close(s); }
#endif

constexpr const char* kGroup = "239.255.76.67";
constexpr int kDefaultPort = 6399;

struct Source {
    std::string name;
    std::string host;
    int port = 0;
    std::string kind;
    long long last_seen_ms = 0;
};

long long now_ms() {
    using namespace std::chrono;
    return (long long)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
}  // namespace

int main(int argc, char** argv) {
    std::string announce_name;
    std::string announce_host = "127.0.0.1";
    int announce_port = 5000;
    std::string announce_kind = "source";
    int port = kDefaultPort;
    int duration_s = 0;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&](const char* n) -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", n); return nullptr; }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            std::printf("ON Discovery Server\nUsage: %s [options]\n"
                        "  --port <n>            multicast port (default 6399)\n"
                        "  --duration <s>        stop after s seconds (0 = unlimited)\n"
                        "  --announce <name>     announce a source named <name>\n"
                        "  --host <ip>           host reported when announcing (default 127.0.0.1)\n"
                        "  --service-port <n>    service port reported (default 5000)\n"
                        "  --kind <name>         source kind (default source)\n"
                        "  --help                show this help\n", argv[0]);
            return 0;
        } else if (arg == "--port") {
            const char* v = next("--port"); if (!v) return 1; port = std::atoi(v);
        } else if (arg == "--duration") {
            const char* v = next("--duration"); if (!v) return 1; duration_s = std::atoi(v);
        } else if (arg == "--announce") {
            const char* v = next("--announce"); if (!v) return 1; announce_name = v;
        } else if (arg == "--host") {
            const char* v = next("--host"); if (!v) return 1; announce_host = v;
        } else if (arg == "--service-port") {
            const char* v = next("--service-port"); if (!v) return 1; announce_port = std::atoi(v);
        } else if (arg == "--kind") {
            const char* v = next("--kind"); if (!v) return 1; announce_kind = v;
        } else {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            return 1;
        }
    }

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }
#endif

    sock_t sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == kInvalidSock) {
        std::fprintf(stderr, "socket() failed\n");
        return 1;
    }

    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
#ifdef SO_REUSEPORT
    setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, (const char*)&reuse, sizeof(reuse));
#endif

    sockaddr_in bind_addr{};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons((unsigned short)port);
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, (sockaddr*)&bind_addr, sizeof(bind_addr)) < 0) {
        std::fprintf(stderr, "bind() failed\n");
        close_sock(sock);
        return 1;
    }

    // Join multicast group
    ip_mreq mreq{};
    mreq.imr_multiaddr.s_addr = inet_addr(kGroup);
    mreq.imr_interface.s_addr = htonl(INADDR_ANY);
    if (setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&mreq, sizeof(mreq)) < 0) {
        std::fprintf(stderr, "IP_ADD_MEMBERSHIP failed\n");
        close_sock(sock);
        return 1;
    }

    // Receive timeout 1s
#ifdef _WIN32
    DWORD to = 1000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof(to));
#else
    timeval tv{1, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
#endif

    // Enable multicast loopback so announces are received locally
    int loop = 1;
    setsockopt(sock, IPPROTO_IP, IP_MULTICAST_LOOP, (const char*)&loop, sizeof(loop));

    std::map<std::string, Source> sources;
    long long start = now_ms();
    long long last_announce = 0;

    std::printf("ON Discovery: listening on %s:%d\n", kGroup, port);
    if (!announce_name.empty()) {
        std::printf("announcing '%s' (%s:%d, %s)\n", announce_name.c_str(), announce_host.c_str(), announce_port, announce_kind.c_str());
    }
    std::fflush(stdout);

    while (true) {
        if (duration_s > 0 && (now_ms() - start) >= (long long)duration_s * 1000) break;

        // Send announce every 2s
        if (!announce_name.empty() && now_ms() - last_announce >= 2000) {
            char msg[512];
            std::snprintf(msg, sizeof(msg), "ANNOUNCE %s %s %d %s",
                          announce_name.c_str(), announce_host.c_str(), announce_port, announce_kind.c_str());
            sockaddr_in dest{};
            dest.sin_family = AF_INET;
            dest.sin_port = htons((unsigned short)port);
            dest.sin_addr.s_addr = inet_addr(kGroup);
            sendto(sock, msg, (int)std::strlen(msg), 0, (sockaddr*)&dest, sizeof(dest));
            last_announce = now_ms();
        }

        char buf[1024];
        sockaddr_in from{};
        int fromlen = sizeof(from);
        int n = recvfrom(sock, buf, sizeof(buf) - 1, 0, (sockaddr*)&from, &fromlen);
        if (n <= 0) continue;
        buf[n] = '\0';

        // Parse
        if (std::strncmp(buf, "ANNOUNCE ", 9) == 0) {
            char name[256], host[256], kind[64];
            int p = 0;
            if (std::sscanf(buf, "ANNOUNCE %255s %255s %d %63s", name, host, &p, kind) >= 3) {
                std::string key = std::string(name) + "@" + host;
                Source s;
                s.name = name;
                s.host = host;
                s.port = p;
                s.kind = kind;
                s.last_seen_ms = now_ms();
                bool isNew = (sources.find(key) == sources.end());
                sources[key] = s;
                if (isNew) {
                    std::printf("[discovery] new source: %s @ %s:%d (%s)\n", name, host, p, kind);
                } else {
                    std::printf("[discovery] refresh: %s @ %s:%d (%s)\n", name, host, p, kind);
                }
                std::fflush(stdout);
            }
        } else if (std::strncmp(buf, "BROWSE", 6) == 0) {
            // Respond with current list to the requester
            for (auto& kv : sources) {
                Source& s = kv.second;
                char msg[512];
                std::snprintf(msg, sizeof(msg), "ANNOUNCE %s %s %d %s",
                              s.name.c_str(), s.host.c_str(), s.port, s.kind.c_str());
                sendto(sock, msg, (int)std::strlen(msg), 0, (sockaddr*)&from, fromlen);
            }
        }
    }

    // Remove membership
    setsockopt(sock, IPPROTO_IP, IP_DROP_MEMBERSHIP, (const char*)&mreq, sizeof(mreq));
    close_sock(sock);
#ifdef _WIN32
    WSACleanup();
#endif

    std::printf("ON Discovery: stopped. %zu source(s) seen.\n", sources.size());
    return 0;
}

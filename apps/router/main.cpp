// ============================================================================
// ON Matrix Router (on_router)
// ============================================================================
// Forwards ON streams from input ports to output destinations. Multiple
// --route mappings are supported: --route 5000->192.168.1.10:6000
// ============================================================================

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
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
constexpr sock_t kInvalid = INVALID_SOCKET;
inline void close_sock(sock_t s) { closesocket(s); }
#else
using sock_t = int;
constexpr sock_t kInvalid = -1;
inline void close_sock(sock_t s) { close(s); }
#endif

struct Route { int in_port; std::string out_host; int out_port; };

void forward_one(const Route& r) {
    sock_t insock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in inaddr{};
    inaddr.sin_family = AF_INET;
    inaddr.sin_port = htons((unsigned short)r.in_port);
    inaddr.sin_addr.s_addr = htonl(INADDR_ANY);
    bind(insock, (sockaddr*)&inaddr, sizeof(inaddr));

    sockaddr_in outaddr{};
    outaddr.sin_family = AF_INET;
    outaddr.sin_port = htons((unsigned short)r.out_port);
    outaddr.sin_addr.s_addr = inet_addr(r.out_host.c_str());

    std::printf("route: %d -> %s:%d\n", r.in_port, r.out_host.c_str(), r.out_port);
    std::fflush(stdout);

    char buf[65536];
    while (true) {
        sockaddr_in from{};
        int fromlen = sizeof(from);
        int n = recvfrom(insock, buf, sizeof(buf), 0, (sockaddr*)&from, &fromlen);
        if (n > 0) {
            sendto(insock, buf, n, 0, (sockaddr*)&outaddr, sizeof(outaddr));
        }
    }
}
}  // namespace

int main(int argc, char** argv) {
    std::vector<Route> routes;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::printf("ON Matrix Router\nUsage: %s --route <inPort->host:outPort> [--route ...]\n", argv[0]);
            return 0;
        } else if (arg == "--route") {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for --route\n"); return 1; }
            std::string v = argv[++i];
            size_t arrow = v.find("->");
            if (arrow == std::string::npos) { std::fprintf(stderr, "bad route: %s\n", v.c_str()); return 1; }
            int in_port = std::atoi(v.substr(0, arrow).c_str());
            std::string rest = v.substr(arrow + 2);
            size_t colon = rest.find(':');
            if (colon == std::string::npos) { std::fprintf(stderr, "bad route: %s\n", v.c_str()); return 1; }
            Route r{in_port, rest.substr(0, colon), std::atoi(rest.substr(colon + 1).c_str())};
            routes.push_back(r);
        } else {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            return 1;
        }
    }
    if (routes.empty()) {
        std::fprintf(stderr, "no routes given; use --route\n");
        return 1;
    }

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { std::fprintf(stderr, "WSAStartup failed\n"); return 1; }
#endif

    std::vector<std::thread> threads;
    for (auto& r : routes) {
        threads.emplace_back(forward_one, r);
    }
    for (auto& t : threads) t.join();

#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}

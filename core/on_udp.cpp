#include "on_udp.h"

#include <cerrno>
#include <cstring>
#include <algorithm>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/select.h>
#endif

namespace on {

namespace {

void write_u16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v >> 8);
    p[1] = static_cast<uint8_t>(v);
}

void write_u32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v >> 24);
    p[1] = static_cast<uint8_t>(v >> 16);
    p[2] = static_cast<uint8_t>(v >> 8);
    p[3] = static_cast<uint8_t>(v);
}

uint16_t read_u16(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t read_u32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

#ifndef _WIN32
int last_socket_error() { return errno; }
void close_socket(int fd) { ::close(fd); }
#else
int last_socket_error() { return WSAGetLastError(); }
void close_socket(int fd) { closesocket(static_cast<SOCKET>(fd)); }
#endif

}  // namespace

std::vector<uint8_t> serialize_header(const Header& header) {
    std::vector<uint8_t> buf(kHeaderSize, 0);
    buf[0] = header.version;
    write_u16(buf.data() + 1, static_cast<uint16_t>(header.type));
    write_u16(buf.data() + 3, header.stream_id);
    // frame id: 24 bits, big-endian
    buf[5] = static_cast<uint8_t>(header.frame_id >> 16);
    buf[6] = static_cast<uint8_t>(header.frame_id >> 8);
    buf[7] = static_cast<uint8_t>(header.frame_id);
    write_u32(buf.data() + 8, header.seq_num);
    write_u32(buf.data() + 12, header.timestamp);
    write_u16(buf.data() + 16, header.payload_len);
    return buf;
}

bool parse_header(const uint8_t* data, size_t len, Header& header) {
    if (len < kHeaderSize) return false;
    header.version = data[0];
    if (header.version != kProtocolVersion) return false;
    header.type = static_cast<PacketType>(read_u16(data + 1));
    header.stream_id = read_u16(data + 3);
    header.frame_id = (static_cast<uint32_t>(data[5]) << 16) |
                      (static_cast<uint32_t>(data[6]) << 8) |
                      static_cast<uint32_t>(data[7]);
    header.seq_num = read_u32(data + 8);
    header.timestamp = read_u32(data + 12);
    header.payload_len = read_u16(data + 16);
    return true;
}

std::vector<uint8_t> serialize_fragment_header(const FragmentHeader& frag) {
    std::vector<uint8_t> buf(kFragmentHeaderSize, 0);
    write_u16(buf.data(), frag.index);
    write_u16(buf.data() + 2, frag.count);
    write_u32(buf.data() + 4, frag.frame_size);
    buf[8] = frag.flags;
    buf[9] = frag.reserved;
    return buf;
}

bool parse_fragment_header(const uint8_t* data, size_t len, FragmentHeader& frag) {
    if (len < kFragmentHeaderSize) return false;
    frag.index = read_u16(data);
    frag.count = read_u16(data + 2);
    frag.frame_size = read_u32(data + 4);
    frag.flags = data[8];
    frag.reserved = data[9];
    return true;
}

const char* packet_type_name(PacketType type) {
    switch (type) {
        case PacketType::Data: return "DATA";
        case PacketType::Nack: return "NACK";
        case PacketType::Fec: return "FEC";
        case PacketType::SessionInit: return "SESSION_INIT";
        case PacketType::SessionAccept: return "SESSION_ACCEPT";
        case PacketType::SessionTerminate: return "SESSION_TERMINATE";
        case PacketType::Heartbeat: return "HEARTBEAT";
        case PacketType::Stats: return "STATS";
        default: return "UNKNOWN";
    }
}

UdpEndpoint::~UdpEndpoint() { close(); }

bool UdpEndpoint::open(uint16_t local_port, std::string* error) {
    close();

#ifdef _WIN32
    static bool wsa_initialized = false;
    if (!wsa_initialized) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            if (error) *error = "WSAStartup failed";
            return false;
        }
        wsa_initialized = true;
    }
#endif

    fd_ = static_cast<int>(::socket(AF_INET, SOCK_DGRAM, 0));
#ifdef _WIN32
    if (fd_ == static_cast<int>(INVALID_SOCKET)) {
#else
    if (fd_ < 0) {
#endif
        if (error) *error = "socket() failed: " + std::string(std::strerror(last_socket_error()));
        fd_ = -1;
        return false;
    }

    int reuse = 1;
    setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    // The suite's default destination is the LAN broadcast address, so the
    // socket must be allowed to send to it (Linux refuses EACCES otherwise).
    int broadcast = 1;
    setsockopt(fd_, SOL_SOCKET, SO_BROADCAST,
               reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));

    // Large buffers keep bursts of fragments from being dropped.
    int buf_size = 4 * 1024 * 1024;
    setsockopt(fd_, SOL_SOCKET, SO_RCVBUF,
               reinterpret_cast<const char*>(&buf_size), sizeof(buf_size));
    setsockopt(fd_, SOL_SOCKET, SO_SNDBUF,
               reinterpret_cast<const char*>(&buf_size), sizeof(buf_size));

    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = htons(local_port);

    if (bind(fd_, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
        if (error) {
            *error = "bind(" + std::to_string(local_port) + ") failed: " +
                     std::string(std::strerror(last_socket_error()));
        }
        close();
        return false;
    }

    socklen_t addr_len = sizeof(local);
    if (getsockname(fd_, reinterpret_cast<sockaddr*>(&local), &addr_len) == 0) {
        local_port_ = ntohs(local.sin_port);
    } else {
        local_port_ = local_port;
    }
    return true;
}

void UdpEndpoint::close() {
    if (fd_ >= 0) {
        close_socket(fd_);
        fd_ = -1;
    }
    remote_valid_ = false;
    mirror_loopback_ = false;
    peer_valid_ = false;
}

bool UdpEndpoint::set_remote(const std::string& ip, uint16_t port, std::string* error) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) {
        if (error) *error = "invalid IPv4 address: " + ip;
        return false;
    }
    remote_ = addr;
    remote_valid_ = true;

    // A broadcast destination does not loop back to sockets on this machine on
    // every platform, so a local receiver would never see the stream. Mirror
    // the datagrams to loopback to keep the single-PC workflow working.
    const uint32_t host_addr = ntohl(addr.sin_addr.s_addr);
    mirror_loopback_ = (host_addr == 0xFFFFFFFFu) || ((host_addr & 0xFFu) == 0xFFu);
    return true;
}

bool UdpEndpoint::send_addr(const Header& header, const uint8_t* payload, size_t len,
                            const sockaddr_in& addr, const char* what) {
    if (fd_ < 0) return false;
    (void)what;

    Header wire = header;
    wire.payload_len = static_cast<uint16_t>(len);
    auto header_bytes = serialize_header(wire);
    std::vector<uint8_t> datagram;
    datagram.reserve(kHeaderSize + len);
    datagram.insert(datagram.end(), header_bytes.begin(), header_bytes.end());
    if (len > 0 && payload != nullptr) {
        datagram.insert(datagram.end(), payload, payload + len);
    }

    ssize_t sent = ::sendto(fd_, reinterpret_cast<const char*>(datagram.data()),
                            static_cast<int>(datagram.size()), 0,
                            reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    if (sent < 0) return false;

    packets_sent_++;
    bytes_sent_ += static_cast<uint64_t>(sent);
    return true;
}

bool UdpEndpoint::send(const Header& header, const uint8_t* payload, size_t len) {
    if (!remote_valid_) return false;
    const bool sent = send_addr(header, payload, len, remote_, "remote");
    if (!mirror_loopback_) return sent;

    sockaddr_in loop = remote_;
    loop.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const uint64_t packets = packets_sent_;
    const uint64_t bytes = bytes_sent_;
    const bool mirrored = send_addr(header, payload, len, loop, "loopback");
    // The loopback copy is a local convenience, not part of the wire stream.
    packets_sent_ = packets;
    bytes_sent_ = bytes;
    return sent || mirrored;
}

bool UdpEndpoint::send_to_peer(const Header& header, const uint8_t* payload, size_t len) {
    if (!peer_valid_) return false;
    return send_addr(header, payload, len, peer_, "peer");
}

bool UdpEndpoint::send_datagram(const uint8_t* data, size_t len) {
    if (fd_ < 0 || !remote_valid_) return false;
    const ssize_t sent = ::sendto(fd_, reinterpret_cast<const char*>(data),
                                  static_cast<int>(len), 0,
                                  reinterpret_cast<const sockaddr*>(&remote_),
                                  sizeof(remote_));
    if (sent < 0) return false;
    packets_sent_++;
    bytes_sent_ += static_cast<uint64_t>(sent);
    return true;
}

bool UdpEndpoint::send_datagram_to_peer(const uint8_t* data, size_t len) {
    if (fd_ < 0 || !peer_valid_) return false;
    const ssize_t sent = ::sendto(fd_, reinterpret_cast<const char*>(data),
                                  static_cast<int>(len), 0,
                                  reinterpret_cast<const sockaddr*>(&peer_),
                                  sizeof(peer_));
    if (sent < 0) return false;
    packets_sent_++;
    bytes_sent_ += static_cast<uint64_t>(sent);
    return true;
}

int UdpEndpoint::receive(Packet& out, int timeout_ms) {
    if (fd_ < 0) return -1;

    fd_set read_set;
    FD_ZERO(&read_set);
    FD_SET(fd_, &read_set);

    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

#ifdef _WIN32
    int ready = select(0, &read_set, nullptr, nullptr, &tv);
#else
    int ready = select(fd_ + 1, &read_set, nullptr, nullptr, &tv);
#endif
    if (ready == 0) return 0;
    if (ready < 0) {
#ifndef _WIN32
        if (errno == EINTR) return 0;
#endif
        return -1;
    }

    uint8_t buffer[65536];
    sockaddr_in from{};
    socklen_t from_len = sizeof(from);
    ssize_t received = ::recvfrom(fd_, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                                  reinterpret_cast<sockaddr*>(&from), &from_len);
    if (received < 0) return -1;

    Header header{};
    if (!parse_header(buffer, static_cast<size_t>(received), header)) {
        return 0;  // ignore malformed / foreign datagrams
    }
    if (header.payload_len > static_cast<size_t>(received) - kHeaderSize) {
        return 0;
    }

    out.header = header;
    out.payload.assign(buffer + kHeaderSize, buffer + kHeaderSize + header.payload_len);

    peer_ = from;
    peer_valid_ = true;
    packets_received_++;
    bytes_received_ += static_cast<uint64_t>(received);
    return 1;
}

int UdpEndpoint::receive_datagram(uint8_t* data, size_t capacity, int timeout_ms) {
    if (fd_ < 0) return -1;

    fd_set read_set;
    FD_ZERO(&read_set);
    FD_SET(fd_, &read_set);

    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

#ifdef _WIN32
    const int ready = select(0, &read_set, nullptr, nullptr, &tv);
#else
    const int ready = select(fd_ + 1, &read_set, nullptr, nullptr, &tv);
#endif
    if (ready == 0) return 0;
    if (ready < 0) {
#ifndef _WIN32
        if (errno == EINTR) return 0;
#endif
        return -1;
    }

    sockaddr_in from{};
    socklen_t from_len = sizeof(from);
    const ssize_t received = ::recvfrom(fd_, reinterpret_cast<char*>(data),
                                        static_cast<int>(capacity), 0,
                                        reinterpret_cast<sockaddr*>(&from), &from_len);
    if (received < 0) return -1;

    peer_ = from;
    peer_valid_ = true;
    packets_received_++;
    bytes_received_ += static_cast<uint64_t>(received);
    return static_cast<int>(received);
}

std::string UdpEndpoint::peer_ip() const {
    if (!peer_valid_) return {};
    char text[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &peer_.sin_addr, text, sizeof(text));
    return std::string(text);
}

}  // namespace on

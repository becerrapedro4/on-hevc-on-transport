#include "transport.h"
#include "session.h"
#include <iostream>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <chrono>
#include <thread>

// ============================================================================
// ON Sender: captures frames, packetizes with headers, sends via UDP
// ============================================================================

int main(int argc, char* argv[]) {
    if (argc < 4) {
        std::cerr << "Usage: " << argv[0] << " <local_ip> <remote_ip> <remote_port>" << std::endl;
        std::cerr << "  Example: " << argv[0] << " 192.168.1.100 192.168.1.200 5000" << std::endl;
        return 1;
    }

    const char* local_ip = argv[1];
    const char* remote_ip = argv[2];
    int remote_port = std::atoi(argv[3]);

    // Initialize session config
    ON::SessionConfig config{};
    config.profile = 0;              // LAN profile
    config.codec_id = 0;             // Default codec
    config.width = 1280;             // 720p resolution
    config.height = 720;
    config.fps_num = 30;
    config.fps_den = 1;
    config.bitrate_target = 2000000; // 2 Mbps
    config.bitrate_max = 4000000;    // 4 Mbps max
    std::strncpy(config.local_identity, "sender_pc", sizeof(config.local_identity) - 1);
    config.receiver_port = remote_port;

    // Create session
    auto session = ON::Session::Ptr(ON::Session::create());
    if (!session) {
        std::cerr << "Failed to create session" << std::endl;
        return 1;
    }

    // Set initiator identity
    session->setInitiatorIdentity("sender_pc");

    // Initiate session (this creates the UDP transport and binds)
    if (!session->initiate(config)) {
        std::cerr << "Failed to initiate session" << std::endl;
        return 1;
    }

    std::cerr << "[Sender] Session initiated successfully" << std::endl;
    std::cerr << "[Sender] Resolution: " << config.width << "x" << config.height
              << " @" << config.fps_num << "/" << config.fps_den
              << " bps=" << config.bitrate_target << std::endl;

    // Configure remote endpoint (destination for UDP packets)
    ON::ON_PacketHeader remote_header{};
    remote_header.version = 1;
    remote_header.type = ON::PacketType::DATA;
    remote_header.stream_id = 0;
    remote_header.frame_id = 0;
    remote_header.seq_num = 0;
    remote_header.timestamp = 0;
    remote_header.payload_len = 0;

    // Set up remote socket address
    struct sockaddr_in remote_addr{};
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(remote_port);
    inet_pton(AF_INET, remote_ip, &remote_addr.sin_addr);

    // Main loop: generate and send video frames
    int frame_count = 0;
    int64_t last_stats_time = 0;
    auto start_time = std::chrono::steady_clock::now();

    // Simulated video frame data (solid color pattern)
    const size_t frame_size = config.width * config.height * 3 / 2;  // I420 planar
    std::vector<uint8_t> frame_data(frame_size);

    std::cerr << "[Sender] Starting video transmission..." << std::endl;

    while (true) {
        auto now = std::chrono::steady_clock::now();
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - start_time).count();

        // Send a frame every frame_duration milliseconds
        // Target FPS determines frame interval
        int frame_interval_ms = 1000 / config.fps_num;

        if (elapsed_ms - last_stats_time >= 1000) {
            auto stats = session->getPublisherStats(0);
            std::cerr << "[Sender] FPS: " << stats.frames_sent
                      << " Lost: " << stats.frames_lost
                      << " Loss: " << stats.packet_loss_pct << "%"
                      << " Bitrate: " << stats.bitrate_current << " bps" << std::endl;
            last_stats_time = elapsed_ms;
        }

        // Simulate capturing a frame - fill with test pattern
        // Fill Y plane
        for (int y = 0; y < config.height; y++) {
            for (int x = 0; x < config.width; x++) {
                int idx = y * config.width + x;
                // Simple gradient pattern
                frame_data[idx] = static_cast<uint8_t>((x * 255) / config.width);
            }
        }
        // Simplified: just send what we have

        // Create ON DATA packet
        auto packet = ON::PacketUtil::makeDataPacket(
            0,                     // stream_id
            frame_count,           // frame_id
            static_cast<ON::Timestamp>(elapsed_ms),  // timestamp (ms)
            frame_count,           // seq_num
            frame_data.size(),     // payload_len
            frame_data.data()      // payload
        );

        // Serialize header for big-endian send
        auto header_bytes = ON::PacketUtil::serializeHeader(packet.header);

        // Send via raw UDP socket
        int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
        if (sockfd < 0) {
            std::cerr << "[Sender] Failed to create socket" << std::endl;
            return 1;
        }

        // Bind to local IP if specified
        if (local_ip && std::string(local_ip) != "0.0.0.0") {
            struct sockaddr_in local_addr{};
            local_addr.sin_family = AF_INET;
            local_addr.sin_port = htons(0);  // Let OS pick port
            inet_pton(AF_INET, local_ip, &local_addr.sin_addr);
            bind(sockfd, (struct sockaddr*)&local_addr, sizeof(local_addr));
        }

        // Send the packet
        ssize_t sent = sendto(sockfd, header_bytes.data(), header_bytes.size(), 0,
                              (struct sockaddr*)&remote_addr, sizeof(remote_addr));

        close(sockfd);

        if (sent < 0) {
            std::cerr << "[Sender] sendto failed" << std::endl;
            continue;
        }

        frame_count++;
        std::this_thread::sleep_for(std::chrono::milliseconds(frame_interval_ms));
    }

    // Cleanup (never reached in this infinite loop)
    session->stop();
    return 0;
}
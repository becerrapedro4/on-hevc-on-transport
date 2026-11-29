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
#include <map>
#include <vector>

// ============================================================================
// ON Receiver: receives packets, de-fragments, displays video output
// ============================================================================

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <local_port>" << std::endl;
        std::cerr << "  Example: " << argv[0] << " 5000" << std::endl;
        return 1;
    }

    int local_port = std::atoi(argv[1]);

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
    std::strncpy(config.local_identity, "receiver_pc", sizeof(config.local_identity) - 1);
    config.receiver_port = local_port;

    // Create session
    auto session = ON::Session::Ptr(ON::Session::create());
    if (!session) {
        std::cerr << "Failed to create session" << std::endl;
        return 1;
    }

    // Set responder identity
    session->setResponderIdentity("receiver_pc");

    // Accept session (this creates the UDP transport and binds to port)
    if (!session->accept(config)) {
        std::cerr << "Failed to accept session" << std::endl;
        return 1;
    }

    std::cerr << "[Receiver] Session accepted successfully on port " << local_port << std::endl;
    std::cerr << "[Receiver] Resolution: " << config.width << "x" << config.height
              << " @" << config.fps_num << "/" << config.fps_den
              << " bps=" << config.bitrate_target << std::endl;

    // Set up UDP socket to receive packets
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        std::cerr << "[Receiver] Failed to create socket" << std::endl;
        return 1;
    }

    // Set SO_REUSEADDR
    int reuse = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    // Bind to local port
    struct sockaddr_in local_addr{};
    local_addr.sin_family = AF_INET;
    local_addr.sin_addr.s_addr = INADDR_ANY;
    local_addr.sin_port = htons(local_port);
    if (bind(sockfd, (struct sockaddr*)&local_addr, sizeof(local_addr)) < 0) {
        std::cerr << "[Receiver] Failed to bind to port " << local_port << std::endl;
        close(sockfd);
        return 1;
    }

    std::cerr << "[Receiver] Listening on port " << local_port << "..." << std::endl;

    // Frame reassembly buffer
    struct FrameInfo {
        ON::FrameID frame_id;
        int expected_frames;
        std::vector<uint8_t> fragments;
        int received_count;
    };
    std::map<ON::FrameID, FrameInfo> reassembly_buffer;
    int64_t last_stats_time = 0;

    auto start_time = std::chrono::steady_clock::now();
    int frame_count = 0;

    // Main loop: receive and process packets
    while (true) {
        char buffer[65536];
        struct sockaddr_in sender_addr;
        socklen_t sender_len = sizeof(sender_addr);

        ssize_t recv_len = recvfrom(sockfd, buffer, sizeof(buffer), 0,
                                    (struct sockaddr*)&sender_addr, &sender_len);

        if (recv_len <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        // Deserialize the packet header (8 bytes, big-endian)
        ON::ON_PacketHeader hdr;
        if (!ON::PacketUtil::deserializeHeader(
                reinterpret_cast<const uint8_t*>(buffer), 
                static_cast<size_t>(recv_len), hdr)) {
            // Packet too small or malformed, skip
            continue;
        }

        // Verify packet integrity
        if (!ON::PacketUtil::verifyPacket(ON::ON_Packet{hdr, {}})) {
            continue;
        }

        // Extract payload length and pointer
        size_t payload_len = static_cast<size_t>(hdr.payload_len);
        const uint8_t* actual_payload = reinterpret_cast<const uint8_t*>(buffer) + sizeof(ON::ON_PacketHeader);

        // Sanity check: payload shouldn't exceed received data
        if (payload_len > static_cast<size_t>(recv_len - sizeof(ON::ON_PacketHeader))) {
            continue;  // Malformed packet
        }

        // Update stats
        auto now = std::chrono::steady_clock::now();
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - start_time).count();

        if (elapsed_ms - last_stats_time >= 1000) {
            auto stats = session->getSubscriberStats(0);
            std::cerr << "[Receiver] FPS: " << stats.frames_received
                      << " Dropped: " << stats.frames_dropped
                      << " Loss: " << stats.packet_loss_pct << "%" << std::endl;
            last_stats_time = elapsed_ms;
        }

        // Process packet based on type
        uint16_t type = static_cast<uint16_t>(hdr.type);

        if (type == static_cast<uint16_t>(ON::PacketType::DATA)) {
            ON::FrameID frame_id = hdr.frame_id;

            // Handle fragmentation/reassembly
            // For Stage A (I-frames only, gop_size=1), each frame is one packet
            auto& frame_info = reassembly_buffer[frame_id];

            if (frame_info.frame_id == 0 || frame_info.frame_id != frame_id) {
                // New frame
                frame_info.frame_id = frame_id;
                frame_info.expected_frames = 1;  // gop_size=1 means one packet per frame
                frame_info.received_count = 0;
                frame_info.fragments.clear();
            }

            frame_info.fragments.insert(frame_info.fragments.end(),
                                        actual_payload, actual_payload + payload_len);
            frame_info.received_count++;

            // With gop_size=1, we have all data when we receive one packet
            if (frame_info.received_count >= frame_info.expected_frames) {
                // Frame complete - output it
                std::cerr << "[Receiver] Frame " << (int)frame_id 
                          << " complete, " << frame_info.fragments.size() << " bytes" << std::endl;

                // Here we would pass the frame to a video decoder/display
                // For now, just mark it as received and remove from buffer
                frame_info = {};  // Clear for next frame

                frame_count++;
            }
        }
        else if (type == static_cast<uint16_t>(ON::PacketType::NACK)) {
            // Handle NACK - sender will retransmit
            // std::cerr << "[Receiver] NACK received for frame " << hdr.frame_id << std::endl;
        }
        else if (type == static_cast<uint16_t>(ON::PacketType::FEC)) {
            // Forward Error Correction - use parity to recover losses
            // std::cerr << "[Receiver] FEC received for frame " << hdr.frame_id << std::endl;
        }

        // Small delay to prevent busy-wait
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // Cleanup (never reached)
    close(sockfd);
    return 0;
}
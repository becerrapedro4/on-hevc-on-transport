#include "transport.h"
#include "session.h"
#include "on_codec.h"
#include <iostream>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <chrono>
#include <thread>
#include <vector>

// ============================================================================
// ON Sender Integrado: captura frames, encode con FFmpeg/libx265, envía via UDP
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

    // Initialize session config (ON transport config, not codec config)
    ON::SessionConfig session_config;
    session_config.profile = 0;              // LAN profile
    std::strncpy(session_config.local_identity, "sender_pc", sizeof(session_config.local_identity) - 1);
    session_config.receiver_port = remote_port;

    // Initialize codec config (ON Codec layer)
    ON::Codec::CodecConfig hevc_config;
    hevc_config.type = ON::Codec::CodecType::HEVC;
    hevc_config.width = 1920;             // 1080p resolution
    hevc_config.height = 1080;
    hevc_config.fps_num = 60;
    hevc_config.fps_den = 1;
    hevc_config.bitrate_target = 8000000; // 8 Mbps
    hevc_config.bitrate_max = 8000000;    // 8 Mbps max (CBR)
    hevc_config.gop_size = 25;            // GOP configurable
    hevc_config.low_latency = true;       // No B-frames
    hevc_config.qp = 25;

    // Create session
    auto session = ON::Session::Ptr(ON::Session::create());
    if (!session) {
        std::cerr << "Failed to create session" << std::endl;
        return 1;
    }

    // Set initiator identity
    session->setInitiatorIdentity("sender_pc");

    // Initialize HEVC encoder via factory using ON::Codec::createCodec
    auto codec = ON::Codec::createCodec(ON::Codec::CodecType::HEVC);
    if (!codec) {
        std::cerr << "[Sender] Failed to create HEVC codec" << std::endl;
        return 1;
    }

    // Configure HEVC encoder with proper CodecConfig
    if (!codec->configure(hevc_config)) {
        std::cerr << "[Sender] Failed to configure HEVC encoder" << std::endl;
        return 1;
    }

    std::cerr << "[Sender] HEVC Encoder configured: 1920x1080 @60fps bps=" << hevc_config.bitrate_target << " GOP=" << hevc_config.gop_size << std::endl;

    // Initiate session (this creates the UDP transport and binds)
    if (!session->initiate(session_config)) {
        std::cerr << "Failed to initiate session" << std::endl;
        return 1;
    }

    std::cerr << "[Sender] Session initiated successfully" << std::endl;
    std::cerr << "[Sender] Resolution: " << session_config.width << "x" << session_config.height
              << " @" << session_config.fps_num << "/" << session_config.fps_den
              << " bps=" << hevc_config.bitrate_target << std::endl;

    // Configure remote endpoint
    ON::ON_PacketHeader remote_header{};
    remote_header.version = 1;
    remote_header.type = ON::PacketType::DATA;
    remote_header.stream_id = 0;
    remote_header.frame_id = 0;
    remote_header.seq_num = 0;
    remote_header.timestamp = 0;
    remote_header.payload_len = 0;

    struct sockaddr_in remote_addr{};
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(remote_port);
    inet_pton(AF_INET, remote_ip, &remote_addr.sin_addr);

    // Main loop: capture → encode → send
    int frame_count = 0;
    int64_t last_stats_time = 0;
    auto start_time = std::chrono::steady_clock::now();

    // Frame interval based on FPS
    int frame_interval_ms = 1000 / hevc_config.fps_num;

    // Allocate frame buffer (I420 format: Y + U + V planar)
    size_t frame_buf_size = hevc_config.width * hevc_config.height * 3 / 2;
    std::vector<uint8_t> frame_data(frame_buf_size);

    // Statistics
    int frames_captured = 0;
    int frames_encoded = 0;

    std::cerr << "[Sender] Starting video transmission... Press Ctrl+C to stop" << std::endl;

    while (true) {
        auto now = std::chrono::steady_clock::now();
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count();

        // Send stats every second
        if (elapsed_ms - last_stats_time >= 1000) {
            // Get stats from session
            // Note: session stats may need getter methods
            std::cerr << "[Sender] FPS sent approx: " << frames_encoded
                      << " Encoded FPS: " << frames_captured
                      << std::endl;
            frames_encoded = 0;
            frames_captured = 0;
            last_stats_time = elapsed_ms;
        }

        // ===== PASO 1: Capturar frame =====
        // Generamos un patrón de prueba con movimiento (onda senoide que se mueve)
        for (int y = 0; y < hevc_config.height; y++) {
            for (int x = 0; x < hevc_config.width; x++) {
                int idx = y * hevc_config.width + x;
                // Patrón que se mueve: gradiente que se desplaza
                uint8_t value = static_cast<uint8_t>((x + frame_count * 2) % 256);
                frame_data[idx] = value;
            }
        }
        // U/V planes (color de fondo medio)
        size_t uv_size = (hevc_config.width / 2) * (hevc_config.height / 2);
        memset(frame_data.data() + hevc_config.width * hevc_config.height, 128, uv_size);     // U plane
        memset(frame_data.data() + hevc_config.width * hevc_config.height + uv_size, 128, uv_size); // V plane

        // ===== PASO 2: Encode with HEVC =====
        auto encode_start = std::chrono::high_resolution_clock::now();

        ON::Codec::EncoderResult result = codec->encode(frame_data.data(), frame_data.size());

        auto encode_end = std::chrono::high_resolution_clock::now();
        int64_t encode_latency_ms = std::chrono::duration_cast<std::chrono::milliseconds>(encode_end - encode_start).count();

        if (result.success) {
            frames_encoded++;
            frames_captured++;

            // El bitstream ya contiene VPS/SPS/PPS + payload codificado por libx265
            size_t bitstream_size = result.bitstream.size();
            const uint8_t* bitstream_data = result.bitstream.data();

            // Crear packet ON: header (8 bytes) + bitstream HEVC
            size_t total_packet_size = sizeof(ON::ON_PacketHeader) + bitstream_size;

            std::vector<uint8_t> packet_buffer(total_packet_size);

            // Copiar header ON al inicio
            ON::ON_PacketHeader pkt_header{};
            pkt_header.version = 1;
            pkt_header.type = ON::PacketType::DATA;
            pkt_header.stream_id = 0;
            pkt_header.frame_id = frame_count;
            pkt_header.seq_num = frame_count;  // Para Stage A (GOP=1), cada frame es un packet
            pkt_header.timestamp = static_cast<ON::Timestamp>(elapsed_ms);
            pkt_header.payload_len = static_cast<uint32_t>(bitstream_size);

            memcpy(packet_buffer.data(), &pkt_header, sizeof(ON::ON_PacketHeader));

            // Copiar bitstream después del header
            memcpy(packet_buffer.data() + sizeof(ON::ON_PacketHeader), bitstream_data, bitstream_size);

            // ===== PASO 3: Enviar packet via UDP =====
            int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
            if (sockfd < 0) {
                std::cerr << "[Sender] Failed to create socket" << std::endl;
                continue;
            }

            // Bind to local IP if specified
            if (local_ip && std::string(local_ip) != "0.0.0.0") {
                struct sockaddr_in local_addr{};
                local_addr.sin_family = AF_INET;
                local_addr.sin_port = htons(0);
                inet_pton(AF_INET, local_ip, &local_addr.sin_addr);
                bind(sockfd, (struct sockaddr*)&local_addr, sizeof(local_addr));
            }

            // Send the packet
            ssize_t sent = sendto(sockfd, packet_buffer.data(), packet_buffer.size(), 0,
                                  (struct sockaddr*)&remote_addr, sizeof(remote_addr));

            close(sockfd);

            if (sent < 0) {
                std::cerr << "[Sender] sendto failed" << std::endl;
                continue;
            }

            std::cerr << "[Sender] Frame " << frame_count << " sent: " << bitstream_size
                      << " bytes, latency=" << encode_latency_ms << "ms, keyframe="
                      << (result.metadata.is_keyframe ? "true" : "false") << std::endl;
        } else {
            std::cerr << "[Sender] Frame " << frame_count << " encode failed" << std::endl;
        }

        frame_count++;

        // Control de FPS
        std::this_thread::sleep_for(std::chrono::milliseconds(frame_interval_ms));
    }

    // Cleanup (never reached)
    session->stop();
    return 0;
}
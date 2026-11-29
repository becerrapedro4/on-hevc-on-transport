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
#include <string>
#include <stdio.h>

// Usar popen para ejecutar ffmpeg como proceso externo
// El comando: ffmpeg -f rawvideo -pixel_format yuv420p -video_size 1920x1080 -r 60 -i - -c:v libx265 -preset fast -f mpegts -

int main(int argc, char* argv[]) {
    if (argc < 4) {
        std::cerr << "Usage: " << argv[0] << " <local_ip> <remote_ip> <remote_port>" << std::endl;
        std::cerr << "  Example: " << argv[0] << " 192.168.1.100 192.168.1.200 5000" << std::endl;
        return 1;
    }

    const char* local_ip = argv[1];
    const char* remote_ip = argv[2];
    int remote_port = std::atoi(argv[3]);

    // Configuration matching requirements
    const int WIDTH = 1920;
    const int HEIGHT = 1080;
    const int FPS = 60;
    const int BITRATE = 8000000;  // 8 Mbps CBR
    const char* PRESET = "fast";

    // Frame interval based on FPS
    int frame_interval_ms = 1000 / FPS;

    // Allocate frame buffer (I420 format: Y + U + V planar)
    size_t frame_buf_size = WIDTH * HEIGHT * 3 / 2;
    std::vector<uint8_t> frame_data(frame_buf_size);

    // Start ffmpeg as subprocess for HEVC encoding
    // Using libx265 with VPS/SPS/PPS generation
    std::string ffmpeg_cmd = std::string("/workspace/homes/8e0ecd880c85c2a729699d63/ffmpeg_build/bin/ffmpeg -f rawvideo -pixel_format yuv420p -video_size ")
        + std::to_string(WIDTH) + "x" + std::to_string(HEIGHT)
        + " -r " + std::to_string(FPS)
        + " -i - -c:v libx265 -preset " + std::string(PRESET)
        + " -f mpegts -";

    FILE* ffmpeg_pipe = popen(ffmpeg_cmd.c_str(), "w");
    if (!ffmpeg_pipe) {
        std::cerr << "[Sender] Failed to start ffmpeg process" << std::endl;
        return 1;
    }

    std::cerr << "[Sender] FFmpeg process started for HEVC encoding" << std::endl;
    std::cerr << "[Sender] Command: " << ffmpeg_cmd << std::endl;

    // Remote endpoint setup for UDP
    struct sockaddr_in remote_addr{};
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(remote_port);
    inet_pton(AF_INET, remote_ip, &remote_addr.sin_addr);

    // Main socket for sending UDP packets
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        pclose(ffmpeg_pipe);
        std::cerr << "[Sender] Failed to create socket" << std::endl;
        return 1;
    }

    // Bind to local IP if specified
    if (local_ip && std::string(local_ip) != "0.0.0.0") {
        struct sockaddr_in local_addr{};
        local_addr.sin_family = AF_INET;
        local_addr.sin_port = htons(0);
        inet_pton(AF_INET, local_ip, &local_addr.sin_addr);
        bind(sockfd, (struct sockaddr*)&local_addr, sizeof(local_addr));
    }

    std::cerr << "[Sender] Starting video transmission... Press Ctrl+C to stop" << std::endl;

    int frame_count = 0;
    int64_t last_stats_time = 0;
    auto start_time = std::chrono::steady_clock::now();

    // Statistics
    int frames_sent = 0;

    while (true) {
        auto now = std::chrono::steady_clock::now();
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count();

        // Send stats every second
        if (elapsed_ms - last_stats_time >= 1000) {
            double fps = frames_sent * 1000.0 / (elapsed_ms + 1);
            std::cerr << "[Sender] FPS sent approx: " << fps << " frames_total=" << frames_sent << std::endl;
            frames_sent = 0;
            last_stats_time = elapsed_ms;
        }

        // ===== PASO 1: Capturar frame I420 =====
        // Generamos un patrón de prueba con movimiento
        for (int y = 0; y < HEIGHT; y++) {
            for (int x = 0; x < WIDTH; x++) {
                int idx = y * WIDTH + x;
                uint8_t value = static_cast<uint8_t>((x + frame_count * 2) % 256);
                frame_data[idx] = value;
            }
        }
        // U/V planes
        size_t uv_size = (WIDTH / 2) * (HEIGHT / 2);
        memset(frame_data.data() + WIDTH * HEIGHT, 128, uv_size);     // U plane
        memset(frame_data.data() + WIDTH * HEIGHT + uv_size, 128, uv_size); // V plane

        // ===== PASO 2: Enviar frame a ffmpeg para encoding =====
        // Escribir frame raw al pipe de ffmpeg
        size_t written = fwrite(frame_data.data(), 1, frame_data.size(), ffmpeg_pipe);
        if (written < frame_data.size()) {
            std::cerr << "[Sender] Warning: partial write to ffmpeg pipe" << std::endl;
        }

        // Flush para asegurar que el frame sea procesado
        fflush(ffmpeg_pipe);

        // Recibir output de ffmpeg (bitstream HEVC con VPS/SPS/PPS)
        // Usamos un enfoque de polling: leemos del pipe
        // Para mpegts output, ffmpeg emitirá paquetes TS que contienen los NALUs
        
        // Leer paquetes del pipe de ffmpeg
        char pkt_buf[8192];
        int nread = fread(pkt_buf, 1, sizeof(pkt_buf), ffmpeg_pipe);
        
        if (nread > 0) {
            // Los paquetes mpegts tienen start codes 0x000001 para VPS/SPS/PPS
            // Cada packet puede contener uno o más NALUs
            // Los enviamos via UDP al receptor
            
            // Dividir el buffer en packets y enviar cada uno
            size_t offset = 0;
            while (offset + 4 <= static_cast<size_t>(nread)) {
                // Buscar start code 0x000001 o 0x000001 para identificar beginning NALU
                // En mpegts, los packets empiezan con longitud y type
                
                // Por simplicidad, enviamos cada packet que ffmpeg nos da
                // El header ON se añadirá en el receptor
                
                size_t packet_size = nread - offset;
                if (packet_size > 65536) packet_size = 65536;
                
                std::vector<uint8_t> udp_packet(packet_size);
                memcpy(udp_packet.data(), pkt_buf + offset, packet_size);
                
                // Enviar via UDP
                ssize_t sent = sendto(sockfd, udp_packet.data(), packet_size, 0,
                                      (struct sockaddr*)&remote_addr, sizeof(remote_addr));
                
                if (sent < 0) {
                    std::cerr << "[Sender] sendto failed" << std::endl;
                } else {
                    frames_sent++;
                    // Print stats every 30 frames
                    if (frame_count % 30 == 0 && frames_sent % 30 == 0) {
                        std::cerr << "[Sender] Frame " << frame_count
                                  << " sent via UDP: " << packet_size << " bytes" << std::endl;
                    }
                }
                
                offset += packet_size;
            }
        }

        frame_count++;
        std::this_thread::sleep_for(std::chrono::milliseconds(frame_interval_ms));
    }

    // Cleanup (never reached)
    pclose(ffmpeg_pipe);
    close(sockfd);
    return 0;
}
#include "transport.h"
#include "session.h"
#include "codec.h"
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
#include <atomic>

// ============================================================================
// ON Receiver Integrado: recibe packets ON, reensambla y decodifica HEVC
// ============================================================================

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <local_port>" << std::endl;
        std::cerr << "  Example: " << argv[0] << " 5000" << std::endl;
        return 1;
    }

    int local_port = std::atoi(argv[1]);

    // Initialize session config
    ON::SessionConfig config;
    config.profile = 0;              // LAN profile
    config.codec_id = ON::CodecType::HEVC;
    config.width = 1920;
    config.height = 1080;
    config.fps_num = 60;
    config.fps_den = 1;
    config.bitrate_target = 8000000;
    config.bitrate_max = 8000000;
    std::strncpy(config.local_identity, "receiver_pc", sizeof(config.local_identity) - 1);
    config.receiver_port = local_port;

    // Create session
    auto session = ON::Session::Ptr(ON::Session::create());
    if (!session) {
        std::cerr << "[Receiver] Failed to create session" << std::endl;
        return 1;
    }

    // Set responder identity
    session->setResponderIdentity("receiver_pc");

    // Accept session
    if (!session->accept(config)) {
        std::cerr << "[Receiver] Failed to accept session" << std::endl;
        return 1;
    }

    std::cerr << "[Receiver] Session accepted successfully on port " << local_port << std::endl;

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

    // Buffer para reensamblaje de frames
    // Para Stage A (gop_size=1), cada frame es un solo packet con VPS/SPS/PPS
    const int MAX_PENDING_FRAMES = 3;
    struct PendingFrame {
        int frame_id;
        bool complete;
        std::vector<uint8_t> bitstream;  // VPS/SPS/PPS + payload codificado
        int64_t timestamp;
        int64_t arrival_time;
        int consecutive_missing;
    };

    std::map<int, PendingFrame> frame_buffer;
    std::atomic<int> next_frame_id{0};
    int64_t start_time = std::chrono::steady_clock::now();
    int frame_count = 0;
    int frames_displayed = 0;

    // Statistics
    int frames_received = 0;
    int frames_complete = 0;
    int frames_incomplete = 0;
    int64_t last_stats_time = 0;

    // Decoder HEVC
    auto decoder = ON::Codec::createCodec(ON::CodecType::HEVC);
    if (!decoder) {
        std::cerr << "[Receiver] Failed to create HEVC decoder" << std::endl;
        close(sockfd);
        return 1;
    }

    ON::Codec::CodecConfig dec_config;
    dec_config.width = 1920;
    dec_config.height = 1080;
    dec_config.fps_num = 60;
    dec_config.fps_den = 1;
    dec_config.bitrate_target = 8000000;
    dec_config.bitrate_max = 8000000;
    dec_config.gop_size = 25;
    dec_config.low_latency = true;

    if (!decoder->configure(dec_config)) {
        std::cerr << "[Receiver] Failed to configure HEVC decoder" << std::endl;
        close(sockfd);
        return 1;
    }

    std::cerr << "[Receiver] HEVC Decoder configured" << std::endl;

    // Main loop: receive → reensamblar → decode → display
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

        frames_received++;

        // Deserializar header ON (primeras 8 bytes, big-endian)
        ON::ON_PacketHeader hdr;
        if (!ON::PacketUtil::deserializeHeader(
                reinterpret_cast<const uint8_t*>(buffer), static_cast<size_t>(recv_len), hdr)) {
            continue;  // Packet too small or malformed
        }

        // Verificar integridad
        if (!ON::PacketUtil::verifyPacket(ON::ON_Packet{hdr, {}})) {
            continue;
        }

        size_t payload_len = static_cast<size_t>(hdr.payload_len);
        uint16_t type = static_cast<uint16_t>(hdr.type);

        // Solo procesar packets DATA
        if (type != static_cast<uint16_t>(ON::PacketType::DATA)) {
            continue;
        }

        // El payload empieza después del header (8 bytes)
        const uint8_t* payload = reinterpret_cast<const uint8_t*>(buffer) + sizeof(ON::ON_PacketHeader);

        // Verificar que payload_len sea consistente con los datos reales
        if (payload_len > static_cast<size_t>(recv_len - sizeof(ON::ON_PacketHeader))) {
            continue;  // Malformed
        }

        int current_frame_id = static_cast<int>(hdr.frame_id);
        int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start_time).count();

        // Obtener o crear entrada de frame
        PendingFrame& pf = frame_buffer[current_frame_id];
        if (pf.frame_id == 0 || pf.frame_id != current_frame_id) {
            // Nuevo frame
            pf.frame_id = current_frame_id;
            pf.complete = false;
            pf.bitstream.clear();
            pf.timestamp = hdr.timestamp;
            pf.arrival_time = now;
            pf.consecutive_missing = 0;
        }

        // Añadir payload al bitstream (già incluye VPS/SPS/PPS desde el sender)
        pf.bitstream.insert(pf.bitstream.end(), payload, payload + payload_len);
        pf.consecutive_missing = 0;  // Recibimos este frame

        // Verificar si el frame está completo
        // Para Stage A con gop_size=1, esperamos exactamente 1 packet por frame
        // Pero también podemos verificar que el bitstream tenga VPS/SPS/PPS (start codes 00 00 00 01)
        if (!pf.complete) {
            // Buscar start codes 0x000001 para identificar VPS/SPS/PPS
            bool_has_vps = false, bool_has_sps = false, bool_has_pps = false;
            for (size_t i = 0; i + 3 < pf.bitstream.size(); i++) {
                if (pf.bitstream[i] == 0x00 && pf.bitstream[i+1] == 0x00 && pf.bitstream[i+2] == 0x00 && pf.bitstream[i+3] == 0x01) {
                    if (!bool_has_vps) bool_has_vps = true;
                    else if (!bool_has_sps) bool_has_sps = true;
                    else bool_has_pps = true;
                }
            }

            // Si tenemos los 3 headers (VPS/SPS/PPS), consideramos el frame completo
            if (bool_has_vps && bool_has_sps && bool_has_pps) {
                pf.complete = true;
            }
        }

        // Si el frame está completo, decodificar y mostrar
        if (pf.complete && frame_count % 5 == 0) {  // Every 5th frame for display to avoid flood
            // Decodificar
            ON::Codec::DecoderResult dec_result = decoder->decode(pf.bitstream.data(), pf.bitstream.size());

            if (dec_result.success) {
                // Aquí tendríamos el frame decodificado en formato I420
                // Por ahora mostramos estadísticas
                frames_complete++;
                frames_displayed++;

                // Calcular latencia
                int64_t decode_latency = now - pf.arrival_time;

                // Mostrar cada N frames
                if (frames_displayed % 20 == 0) {
                    std::cerr << "[Receiver] Frame " << pf.frame_id
                              << " decoded: " << dec_result.frame_data.size() << " bytes"
                              << " latency=" << decode_latency << "ms"
                              << " keyframe=" << (dec_result.is_keyframe ? "true" : "false")
                              << std::endl;
                }
            } else {
                std::cerr << "[Receiver] Frame " << pf.frame_id << " decode failed" << std::endl;
            }

            // Remover del buffer para liberar memoria
            frame_buffer.erase(current_frame_id);
        } else if (!pf.complete) {
            frames_incomplete++;
            // Expiración: si un frame lleva demasiado tiempo sin completarse
            if (pf.consecutive_missing > 10) {  // 10 ciclos sin completar
                std::cerr << "[Receiver] Frame " << pf.frame_id << " expired (incomplete)" << std::endl;
                frame_buffer.erase(current_frame_id);
                pf.complete = true;  // Reset para evitar acumulación
            }
        }

        // Cleanup de frames antiguos (más de 100 frames pendientes)
        if (frame_buffer.size() > 100) {
            // Remover frames viejos
            auto it = frame_buffer.begin();
            while (it != frame_buffer.end()) {
                if (it->second.arrival_time < now - 5000) {  // 5 segundos viejo
                    it = frame_buffer.erase(it);
                } else {
                    ++it;
                }
            }
        }

        // Stats cada segundo
        if (now - last_stats_time >= 1000) {
            auto elapsed = now - start_time;
            double fps = frames_received * 1000.0 / elapsed;
            double loss_pct = (frames_received > 0) ? (100.0 * (frames_received - frames_complete) / frames_received) : 0;

            std::cerr << "[Receiver] RTT stats - FPS received: " << fps
                      << " Frames complete: " << frames_complete
                      << " Incomplete: " << frames_incomplete
                      << " Loss: " << loss_pct << "%"
                      << std::endl;

            frames_received = 0;
            last_stats_time = now;
        }

        // Pequeño delay para evitar busy-wait
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // Cleanup (never reached)
    decoder->close();
    close(sockfd);
    return 0;
}
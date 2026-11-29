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
#include <vector>
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>

// ============================================================================
// ON Sender Simple: captura frames, encode con FFmpeg/libx265, envía via UDP ON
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

    // Initialize ON session config - NOTE: SessionConfig has limited fields
    ON::SessionConfig config;
    config.profile = 0;              // LAN profile
    config.codec_id = 0;             // Will use HEVC via codec type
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
    int frame_interval_ms = 1000 / 60;  // 60 FPS

    // Allocate frame buffer (I420 format: Y + U + V planar)
    size_t frame_buf_size = 1920 * 1080 * 3 / 2;
    std::vector<uint8_t> frame_data(frame_buf_size);

    // FFmpeg encoder setup - HEVC Main profile, low latency
    const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_HEVC);
    if (!codec) {
        std::cerr << "[Sender] Failed to find libx265 encoder" << std::endl;
        return 1;
    }

    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "[Sender] Failed to allocate codec context" << std::endl;
        return 1;
    }

    // Configure encoding parameters
    ctx->width = 1920;
    ctx->height = 1080;
    ctx->time_base = {1, 60};
    ctx->framerate = {60, 1};
    ctx->bit_rate = 8000000;  // 8 Mbps
    ctx->rc_max_rate = 8000000;
    ctx->rc_buffer_size = 16000000;
    ctx->gop_size = 25;       // Configurable GOP
    ctx->max_b_frames = 0;    // Low latency: no B-frames
    ctx->qmin = 10;
    ctx->qmax = 51;
    ctx->refs = 1;
    ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    // Open codec
    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "[Sender] Failed to open codec" << std::endl;
        return 1;
    }

    std::cerr << "[Sender] FFmpeg HEVC encoder opened: libx265" << std::endl;
    std::cerr << "[Sender] Resolution: 1920x1080 @60fps bps=8000000 GOP=25 low_latency=true" << std::endl;

    // SWS context for color conversion (if needed)
    SwsContext* sws_ctx = sws_getContext(1920, 1080, AV_PIX_FMT_YUV420P,
                                          1920, 1080, AV_PIX_FMT_YUV420P,
                                          SWS_BILINEAR, nullptr, nullptr, nullptr);

    std::cerr << "[Sender] Starting video transmission... Press Ctrl+C to stop" << std::endl;

    while (true) {
        auto now = std::chrono::steady_clock::now();
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count();

        // Send stats every second
        if (elapsed_ms - last_stats_time >= 1000) {
            auto stats = session->getPublisherStats(0);
            std::cerr << "[Sender] FPS sent: " << stats.frames_sent
                      << " Lost: " << stats.frames_lost
                      << " Loss: " << stats.packet_loss_pct << "%"
                      << std::endl;
            last_stats_time = elapsed_ms;
        }

        // ===== PASO 1: Capturar frame I420 =====
        // Generamos un patrón de prueba con movimiento (onda senoide que se mueve)
        for (int y = 0; y < 1080; y++) {
            for (int x = 0; x < 1920; x++) {
                int idx = y * 1920 + x;
                uint8_t value = static_cast<uint8_t>((x + frame_count * 2) % 256);
                frame_data[idx] = value;
            }
        }
        // U/V planes (color de fondo medio)
        size_t uv_size = (1920 / 2) * (1080 / 2);
        memset(frame_data.data() + 1920 * 1080, 128, uv_size);     // U plane
        memset(frame_data.data() + 1920 * 1080 + uv_size, 128, uv_size); // V plane

        // ===== PASO 2: Encode with FFmpeg/libx265 =====
        AVFrame* av_frame = av_frame_alloc();
        av_frame->format = AV_PIX_FMT_YUV420P;
        av_frame->width = ctx->width;
        av_frame->height = ctx->height;
        av_frame->pts = frame_count;

        // Allocate image buffers
        int ret = av_image_alloc(av_frame->data, av_frame->linesize,
                                 ctx->width, ctx->height, AV_PIX_FMT_YUV420P, 16);
        if (ret < 0) {
            av_frame_free(&av_frame);
            continue;
        }

        // Copy data to planes - input is already I420
        memcpy(av_frame->data[0], frame_data.data(), ctx->width * ctx->height);  // Y plane
        memcpy(av_frame->data[1], frame_data.data() + ctx->width * ctx->height, uv_size);  // U plane
        memcpy(av_frame->data[2], frame_data.data() + ctx->width * ctx->height + uv_size, uv_size);  // V plane
        av_frame->linesize[0] = ctx->width;
        av_frame->linesize[1] = ctx->width / 2;
        av_frame->linesize[2] = ctx->width / 2;

        // Send frame to encoder
        ret = avcodec_send_frame(ctx, av_frame);
        av_frame_free(&av_frame);

        if (ret < 0) {
            continue;
        }

        // Receive compressed packets
        AVPacket* pkt = av_packet_alloc();
        while (ret >= 0) {
            ret = avcodec_receive_packet(ctx, pkt);
            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                break;
            } else if (ret < 0) {
                av_packet_free(&pkt);
                break;
            } else {
                // Got a packet - this contains VPS/SPS/PPS + payload NALUs with start codes 0x000001
                // Packet size includes the complete NAL unit(s)

                // Create ON packet header
                ON::ON_PacketHeader pkt_header{};
                pkt_header.version = 1;
                pkt_header.type = ON::PacketType::DATA;
                pkt_header.stream_id = 0;
                pkt_header.frame_id = frame_count;
                pkt_header.seq_num = frame_count;
                pkt_header.timestamp = static_cast<ON::Timestamp>(elapsed_ms);
                pkt_header.payload_len = pkt->size;

                // Total packet size = header (8 bytes) + packet data
                size_t total_size = sizeof(ON::ON_PacketHeader) + pkt->size;
                std::vector<uint8_t> packet_buffer(total_size);

                // Copy header
                memcpy(packet_buffer.data(), &pkt_header, sizeof(ON::ON_PacketHeader));

                // Copy packet data (contains NALUs with start codes 0x000001 for VPS/SPS/PPS)
                memcpy(packet_buffer.data() + sizeof(ON::ON_PacketHeader), pkt->data, pkt->size);

                // Send via UDP
                int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
                if (sockfd < 0) {
                    av_packet_free(&pkt);
                    continue;
                }

                if (local_ip && std::string(local_ip) != "0.0.0.0") {
                    struct sockaddr_in local_addr{};
                    local_addr.sin_family = AF_INET;
                    local_addr.sin_port = htons(0);
                    inet_pton(AF_INET, local_ip, &local_addr.sin_addr);
                    bind(sockfd, (struct sockaddr*)&local_addr, sizeof(local_addr));
                }

                ssize_t sent = sendto(sockfd, packet_buffer.data(), packet_buffer.size(), 0,
                                      (struct sockaddr*)&remote_addr, sizeof(remote_addr));
                close(sockfd);

                if (sent < 0) {
                    av_packet_free(&pkt);
                    continue;
                }

                av_packet_unref(pkt);
                av_packet_free(&pkt);
                break;  // Solo enviamos un packet por iteración para mantener FPS
            }
        }

        frame_count++;
        std::this_thread::sleep_for(std::chrono::milliseconds(frame_interval_ms));
    }

    // Cleanup (never reached)
    avcodec_free_context(&ctx);
    session->stop();
    return 0;
}
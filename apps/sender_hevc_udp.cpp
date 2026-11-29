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
// ON Sender HEVC+UDP: captura frames, encode con FFmpeg/libx265, envía via UDP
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

    // Configuration matching requirements
    const int WIDTH = 1920;
    const int HEIGHT = 1080;
    const int FPS = 60;
    const int BITRATE = 8000000;  // 8 Mbps CBR
    const int GOP_SIZE = 25;
    const bool LOW_LATENCY = true;  // No B-frames

    // Frame interval based on FPS
    int frame_interval_ms = 1000 / FPS;

    // Allocate frame buffer (I420 format: Y + U + V planar)
    size_t frame_buf_size = WIDTH * HEIGHT * 3 / 2;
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
    ctx->width = WIDTH;
    ctx->height = HEIGHT;
    ctx->time_base = {1, FPS};
    ctx->framerate = {FPS, 1};
    ctx->bit_rate = BITRATE;
    ctx->rc_max_rate = BITRATE;
    ctx->rc_buffer_size = BITRATE * 2;
    ctx->gop_size = GOP_SIZE;
    ctx->max_b_frames = 0;  // Low latency: no B-frames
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
    std::cerr << "[Sender] Resolution: " << WIDTH << "x" << HEIGHT
              << " @" << FPS << "fps bps=" << BITRATE << " GOP=" << GOP_SIZE
              << " low_latency=" << (LOW_LATENCY ? "true" : "false") << std::endl;

    // SWS context
    SwsContext* sws_ctx = sws_getContext(WIDTH, HEIGHT, AV_PIX_FMT_YUV420P,
                                          WIDTH, HEIGHT, AV_PIX_FMT_YUV420P,
                                          SWS_BILINEAR, nullptr, nullptr, nullptr);

    // Remote endpoint setup
    struct sockaddr_in remote_addr{};
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(remote_port);
    inet_pton(AF_INET, remote_ip, &remote_addr.sin_addr);

    // Main loop: capture → encode → send
    int frame_count = 0;
    int64_t last_stats_time = 0;
    auto start_time = std::chrono::steady_clock::now();

    // Statistics socket for sending
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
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

    while (true) {
        auto now = std::chrono::steady_clock::now();
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count();

        // Send stats every second
        if (elapsed_ms - last_stats_time >= 1000) {
            // Simple FPS calculation
            double fps = frame_count * 1000.0 / (elapsed_ms + 1);
            std::cerr << "[Sender] FPS sent approx: " << fps << std::endl;
            last_stats_time = elapsed_ms;
        }

        // ===== PASO 1: Capturar frame I420 =====
        // Generamos un patrón de prueba con movimiento (onda senoide que se mueve)
        for (int y = 0; y < HEIGHT; y++) {
            for (int x = 0; x < WIDTH; x++) {
                int idx = y * WIDTH + x;
                uint8_t value = static_cast<uint8_t>((x + frame_count * 2) % 256);
                frame_data[idx] = value;
            }
        }
        // U/V planes (color de fondo medio)
        size_t uv_size = (WIDTH / 2) * (HEIGHT / 2);
        memset(frame_data.data() + WIDTH * HEIGHT, 128, uv_size);     // U plane
        memset(frame_data.data() + WIDTH * HEIGHT + uv_size, 128, uv_size); // V plane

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
                // Got a packet - this contains VPS/SPS/PPS + payload NALUs
                // with start codes 0x000001

                // Create UDP packet: we send the complete packet data
                // which includes VPS/SPS/PPS at the start (as specified by libx265)

                size_t total_size = pkt->size;
                std::vector<uint8_t> packet_buffer(total_size);

                // Copy packet data (contains NALUs with start codes 0x000001 for VPS/SPS/PPS)
                memcpy(packet_buffer.data(), pkt->data, pkt->size);

                // Send via UDP
                ssize_t sent = sendto(sockfd, packet_buffer.data(), packet_buffer.size(), 0,
                                      (struct sockaddr*)&remote_addr, sizeof(remote_addr));

                if (sent < 0) {
                    std::cerr << "[Sender] sendto failed" << std::endl;
                } else {
                    // Print stats every 30 frames
                    if (frame_count % 30 == 0) {
                        std::cerr << "[Sender] Frame " << frame_count
                                  << " sent: " << pkt->size << " bytes via UDP"
                                  << std::endl;
                    }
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
    close(sockfd);
    return 0;
}
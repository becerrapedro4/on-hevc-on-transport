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
#include <stdio.h>
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>

// ============================================================================
// ON Receiver HEVC+UDP: recibe packets UDP, reensambla y decodifica HEVC con FFmpeg
// ============================================================================

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <local_port>" << std::endl;
        std::cerr << "  Example: " << argv[0] << " 5000" << std::endl;
        return 1;
    }

    int local_port = std::atoi(argv[1]);

    // Configuration matching sender requirements
    const int WIDTH = 1920;
    const int HEIGHT = 1080;
    const int FPS = 60;

    // Allocate frame buffer
    size_t frame_buf_size = WIDTH * HEIGHT * 3 / 2;
    std::vector<uint8_t> frame_data(frame_buf_size);

    // FFmpeg decoder setup
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
    if (!codec) {
        std::cerr << "[Receiver] Failed to find HEVC decoder" << std::endl;
        return 1;
    }

    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        std::cerr << "[Receiver] Failed to allocate codec context" << std::endl;
        return 1;
    }

    // Configure decoder
    ctx->width = WIDTH;
    ctx->height = HEIGHT;
    ctx->framerate = {FPS, 1};
    ctx->flags2 |= AV_CODEC_FLAG2_FAST;

    // Open codec
    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        std::cerr << "[Receiver] Failed to open decoder" << std::endl;
        return 1;
    }

    std::cerr << "[Receiver] FFmpeg HEVC decoder opened" << std::endl;
    std::cerr << "[Receiver] Resolution: " << WIDTH << "x" << HEIGHT << " @" << FPS << "fps" << std::endl;

    // SWS context for converting to displayable format
    SwsContext* sws_ctx = sws_getContext(WIDTH, HEIGHT, AV_PIX_FMT_YUV420P,
                                          WIDTH, HEIGHT, AV_PIX_FMT_BGR0,
                                          SWS_BILINEAR, nullptr, nullptr, nullptr);

    // UDP socket setup
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        std::cerr << "[Receiver] Failed to create socket" << std::endl;
        return 1;
    }

    struct sockaddr_in local_addr{};
    local_addr.sin_family = AF_INET;
    local_addr.sin_addr.s_addr = INADDR_ANY;
    local_addr.sin_port = htons(local_port);
    bind(sockfd, (struct sockaddr*)&local_addr, sizeof(local_addr));

    std::cerr << "[Receiver] Listening on port " << local_port << "..." << std::endl;

    // Buffer para reensamblaje de frames HEVC
    // Los packets UDP contienen NALUs con start codes 0x000001
    // VPS/SPS/PPS vienen al inicio del stream
    
    // State tracking
    int64_t start_time = std::chrono::steady_clock::now();
    int frame_count = 0;
    int frames_decoded = 0;
    int64_t last_stats_time = 0;

    // Estadísticas
    int total_packets_received = 0;
    int incomplete_frames = 0;

    // Buffer para acumular el bitstream de un frame
    std::vector<uint8_t> frame_bitstream;
    int current_frame_id = -1;

    std::cerr << "[Receiver] Starting video reception... Press Ctrl+C to stop" << std::endl;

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

        total_packets_received++;

        // Obtener timestamp
        auto now = std::chrono::steady_clock::now();
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count();

        // Estadísticas cada segundo
        if (elapsed_ms - last_stats_time >= 1000) {
            double fps = frames_decoded * 1000.0 / (elapsed_ms + 1);
            double loss_pct = (total_packets_received > 0) ? 
                (100.0 * (total_packets_received - frames_decoded) / total_packets_received) : 0;
            
            std::cerr << "[Receiver] RTT stats - FPS decoded: " << fps
                      << " Packets received: " << total_packets_received
                      << " Loss: " << loss_pct << "%"
                      << std::endl;

            frames_decoded = 0;
            last_stats_time = elapsed_ms;
        }

        // El payload empieza después de cualquier header ON (asumimos que el sender_envía el bitstream crudo de ffmpeg)
        // Para este demo, recibimos el buffer tal cual y lo forward a ffmpeg
        
        // Añadir al bitstream del frame actual
        // Asumimos formato simple: cada packet es parte del bitstream continuo
        // VPS/SPS/PPS vienen en los primeros packets
        
        // Para simplificar: simplemente acumulamos todos los packets y cuando tenemos suficiente información,
        // leemos al decoder
        
        // Copiar payload al bitstream del frame
        // En un esquema real, identificaríamos boundaries de NALU por start codes 0x000001
        // Pero para este demo, simplemente forwardamos los packets al decoder
        
        // Verificar si este es un nuevo frame (marcamos por frame_id en el header ON)
        // Pero como enviamos raw bitstream, usaremos un esquema simple:
        // El primer packet de cada frame tiene un patrón identificador o confiamos en que ffmpeg maneja el buffering
        
        // Acumular datos
        frame_bitstream.insert(frame_bitstream.end(), buffer, buffer + recv_len);
        
        // Intentar decodificar cada cierto número de bytes o cada N packets
        // Para este demo, intentamos decodificar cada 100ms o cuando acumulamos suficiente data
        
        // Limitar tamaño máximo de bitstream para evitar memory blowout
        if (frame_bitstream.size() > 10 * 1024 * 1024) {  // 10 MB max
            frame_bitstream.clear();
            incomplete_frames++;
            continue;
        }
        
        // Intentar decodificar periódicamente (cada 100ms)
        static auto last_decode_time = std::chrono::steady_clock::now();
        auto now_time = std::chrono::steady_clock::now();
        auto decode_interval = std::chrono::duration_cast<std::chrono::milliseconds>(now_time - last_decode_time);
        
        if (decode_interval.count() >= 100 && !frame_bitstream.empty()) {
            last_decode_time = now_time;
            
            // Crear AVPacket desde el bitstream
            AVPacket* avpkt = av_packet_alloc();
            av_init_packet(avpkt);
            
            // Copiar bitstream al packet
            avpkt->data = static_cast<uint8_t*>(av_mallocz(frame_bitstream.size() + AV_INPUT_BUFFER_PADDING_SIZE));
            avpkt->size = frame_bitstream.size();
            memcpy(avpkt->data, frame_bitstream.data(), frame_bitstream.size());
            
            // Avanzar el frame en el decoder
            int ret = avcodec_send_packet(ctx, avpkt);
            av_packet_free(&avpkt);
            
            if (ret >= 0) {
                // Recibir frames decodificados
                while (ret >= 0) {
                    AVFrame* av_frame = av_frame_alloc();
                    ret = avcodec_receive_frame(ctx, av_frame);
                    
                    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                        av_frame_free(&av_frame);
                        break;
                    } else if (ret < 0) {
                        av_frame_free(&av_frame);
                        break;
                    } else {
                        // Tenemos un frame decodificado!
                        frames_decoded++;
                        frame_count++;
                        
                        // Convertir a BGR0 para display
                        uint8_t* data[4] = {frame_data.data(), nullptr, nullptr, nullptr};
                        int linesize[4] = {WIDTH, 0, 0, 0};
                        sws_scale(sws_ctx, av_frame->data, av_frame->linesize, 0, HEIGHT,
                                 data, linesize);
                        
                        // Aquí podríamos mostrar el frame o guardarlo
                        // Para demo, solo mostramos estadísticas cada N frames
                        if (frames_decoded % 30 == 0) {
                            std::cerr << "[Receiver] Frame " << frame_count 
                                      << " decoded and displayed" << std::endl;
                        }
                        
                        av_frame_free(&av_frame);
                    }
                }
            }
            
            // Limpiar bitstream después de decodificar
            frame_bitstream.clear();
        }
    }

    // Cleanup (never reached)
    avcodec_free_context(&ctx);
    close(sockfd);
    return 0;
}
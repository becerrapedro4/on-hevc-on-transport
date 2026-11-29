#include "transport.h"
#include "packet.h"
#include "session.h"
#include <iostream>
#include <string>
#include <memory>
#include <thread>
#include <chrono>
#include <atomic>
#include <vector>

// =============================================================================
// ON Studio - Main Application
// Controls for: video source, encoder, transmission, receiver address,
//               stream display, connection status, bitrate/FPS/packet loss
// =============================================================================

namespace {

// Global state (would be properly encapsulated in a real UI application)
std::atomic<bool> g_running{true};
std::atomic<ON::SessionState> g_session_state{ON::SessionState::IDLE};
std::shared_ptr<ON::Session> g_session;
ON::TransportProfile g_profile{ON::TransportProfile::LAN};
std::string g_initiator_id{"ON-Studio-Init"};
std::string g_responder_id{"ON-Studio-Resp"};
std::string g_receiver_address{"127.0.0.1"};
uint16_t g_receiver_port{5000};
std::atomic<double> g_bitrate_current{0.0};
std::atomic<double> g_bitrate_peak{0.0};
std::atomic<double> g_fps{30.0};
std::atomic<double> g_packet_loss{0.0};

// Simulated video frame data
std::atomic<size_t> g_frame_count{0};
std::chrono::steady_clock::time_point g_start_time;

// Packet sending thread
void packet_sending_thread() {
    using namespace std::chrono_literals;

    while (g_running.load()) {
        // If session is online, send simulated video data
        if (g_session_state.load() == ON::SessionState::ONLINE && g_session) {
            // Send a DATA packet with simulated payload
            uint8_t simulated_payload[900];  // ~900 bytes per packet
            for (int i = 0; i < 900; i++) {
                simulated_payload[i] = static_cast<uint8_t>(g_frame_count % 256);
            }

            auto pkt = ON::PacketUtil::makeDataPacket(
                1,  // stream_id
                g_frame_count,  // frame_id
                static_cast<ON::Timestamp>(std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count()),
                g_frame_count,  // seq_num
                900,  // payload_len
                simulated_payload
            );

            g_session->sendPacket(pkt);
            g_frame_count++;

            // Update statistics
            double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start_time).count();
            if (elapsed > 0) {
                g_bitrate_current.store((900.0 * 8.0) / elapsed);  // bps
                g_fps.store(900.0 / elapsed);  // frames per second
            }

            // Simulate some packet loss
            if (g_frame_count % 50 == 0) {
                g_packet_loss.store(2.0 + (std::rand() % 5));  // 2-7%
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));  // ~60 FPS
    }
}

// Parse command-line arguments
void parse_args(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "ON Studio - Over-Network Audiovisual Transport\n";
            std::cout << "Usage:\n";
            std::cout << "  ON-Studio [options]\n";
            std::cout << "Options:\n";
            std::cout << "  --profile lan|wan       Transport profile (default: lan)\n";
            std::cout << "  --initiator ID         Initiator identity (default: ON-Studio-Init)\n";
            std::cout << "  --responder ID         Responder identity (default: ON-Studio-Resp)\n";
            std::cout << "  --receiver ADDR:PORT   Receiver address (default: 127.0.0.1:5000)\n";
            std::cout << "  --codec ID             Codec ID (default: 1)\n";
            std::cout << "  --width W              Video width (default: 1920)\n";
            std::cout << "  --height H             Video height (default: 1080)\n";
            std::cout << "  --fps N                Frames per second (default: 30)\n";
            std::exit(0);
        } else if (arg.starts_with("--profile=")) {
            std::string val = arg.substr(10);
            g_profile = (val == "wan") ? ON::TransportProfile::WAN : ON::TransportProfile::LAN;
        } else if (arg.starts_with("--initiator=")) {
            g_initiator_id = arg.substr(13);
        } else if (arg.starts_with("--responder=")) {
            g_responder_id = arg.substr(12);
        } else if (arg.starts_with("--receiver=")) {
            std::string val = arg.substr(11);
            auto colon = val.find(':');
            if (colon != std::string::npos) {
                g_receiver_address = val.substr(0, colon);
                g_receiver_port = static_cast<uint16_t>(std::stoi(val.substr(colon + 1)));
            } else {
                g_receiver_address = val;
            }
        } else if (arg.starts_with("--codec=")) {
            // ignore for now
        } else if (arg.starts_with("--width=")) {
            // ignore for now
        } else if (arg.starts_with("--height=")) {
            // ignore for now
        } else if (arg.starts_with("--fps=")) {
            // ignore for now
        }
    }
}

// Display connection status UI
void display_status() {
    system("clear");  // or "cls" on Windows
    std::cout << "\n=== ON Studio ===\n";
    std::cout << "Session State: " << static_cast<int>(g_session_state.load()) << "\n";
    std::cout << "Profile: " << (g_profile == ON::TransportProfile::LAN ? "LAN" : "WAN") << "\n";
    std::cout << "Initiator: " << g_initiator_id << "\n";
    std::cout << "Responder: " << g_responder_id << "\n";
    std::cout << "Receiver: " << g_receiver_address << ":" << g_receiver_port << "\n";
    std::cout << "Bitrate: " << (g_bitrate_current.load() / 1000.0) << " Kbps (peak: " << (g_bitrate_peak.load() / 1000.0) << " Kbps)\n";
    std::cout << "FPS: " << g_fps.load() << "\n";
    std::cout << "Packet Loss: " << g_packet_loss.load() << "%\n";
    std::cout << "-----------------\n";
    std::cout << "Controls:\n";
    std::cout << "  's' - Start session\n";
    std::cout << "  'a' - Accept session (responder)\n";
    std::cout << "  'x' - Stop session\n";
    std::cout << "  'q' - Quit\n";
    std::cout << "-----------------\n";
}

} // anonymous namespace

int main(int argc, char** argv) {
    parse_args(argc, argv);

    g_start_time = std::chrono::steady_clock::now();

    // Start packet sending thread
    std::thread sender(packet_sending_thread);
    sender.detach();

    // Main loop
    char input;
    while (g_running.load()) {
        display_status();
        if (std::cin >> input) {
            switch (std::tolower(input)) {
                case 's': {
                    // Start session (initiator)
                    std::cerr << "[Studio] Initiating session..." << std::endl;
                    ON::SessionConfig config{};
                    config.profile = (g_profile == ON::TransportProfile::LAN) ? 0 : 1;
                    config.codec_id = 1;
                    config.width = 1920;
                    config.height = 1080;
                    config.fps_num = 30;
                    config.fps_den = 1;
                    config.bitrate_target = 5000000;
                    config.bitrate_max = 10000000;
                    std::strncpy(config.local_identity, g_initiator_id.c_str(), sizeof(config.local_identity) - 1);

                    g_session = std::make_shared<ON::Session>();
                    bool success = g_session->initiate(config);

                    if (success) {
                        g_session_state.store(ON::SessionState::ONLINE);
                        std::cerr << "[Studio] Session started successfully" << std::endl;
                    } else {
                        std::cerr << "[Studio] Failed to start session" << std::endl;
                        g_session_state.store(ON::SessionState::DISCONNECTED);
                    }
                    break;
                }

                case 'a': {
                    // Accept session (responder)
                    std::cerr << "[Studio] Accepting session..." << std::endl;
                    if (g_session) {
                        ON::SessionConfig config{};
                        config.profile = (g_profile == ON::TransportProfile::LAN) ? 0 : 1;
                        config.codec_id = 1;
                        config.width = 1920;
                        config.height = 1080;
                        config.fps_num = 30;
                        config.fps_den = 1;
                        config.bitrate_target = 5000000;
                        config.bitrate_max = 10000000;
                        std::strncpy(config.local_identity, g_responder_id.c_str(), sizeof(config.local_identity) - 1);

                        bool success = g_session->accept(config);
                        if (success) {
                            g_session_state.store(ON::SessionState::ONLINE);
                            std::cerr << "[Studio] Session accepted successfully" << std::endl;
                        } else {
                            std::cerr << "[Studio] Failed to accept session" << std::endl;
                        }
                    }
                    break;
                }

                case 'x': {
                    // Stop session
                    std::cerr << "[Studio] Stopping session..." << std::endl;
                    if (g_session) {
                        g_session->stop();
                        g_session_state.store(ON::SessionState::IDLE);
                        g_session.reset();
                        std::cerr << "[Studio] Session stopped" << std::endl;
                    }
                    break;
                }

                case 'q':
                case 'Q':
                    g_running.store(false);
                    std::cerr << "[Studio] Quitting..." << std::endl;
                    break;

                default:
                    std::cerr << "[Studio] Unknown command: " << input << std::endl;
            }
        } else {
            // Timeout or error
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    std::cerr << "[Studio] Application exited" << std::endl;
    return 0;
}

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
#include <map>

// =============================================================================
// ON Monitor - Monitoring Application
// Displays incoming sources and their statistics (bitrate, FPS, packet loss, RTT)
// =============================================================================

namespace {

std::atomic<bool> g_running{true};
std::shared_ptr<ON::Session> g_session;
ON::TransportProfile g_profile{ON::TransportProfile::LAN};
std::string g_source_address{"127.0.0.1"};
uint16_t g_source_port{5000};
std::atomic<double> g_bitrate_current{0.0};
std::atomic<double> g_bitrate_peak{0.0};
std::atomic<double> g_fps{30.0};
std::atomic<double> g_packet_loss{0.0};
std::atomic<double> g_rtt{0.0};
std::atomic<bool> g_connected{false};

// Source info structure
struct SourceInfo {
    std::string id;
    std::string name;
    ON::SessionState state;
    double bitrate;
    double fps;
    double packet_loss;
    double rtt;
    bool active;
};

// Simulated source tracking
std::map<std::string, SourceInfo> g_sources;

void packet_receiving_thread() {
    // Simulate receiving packets and updating statistics
    using namespace std::chrono_literals;

    while (g_running.load()) {
        // Update statistics periodically
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // Simulate receiving stats from the session
        if (g_session) {
            auto metrics = g_session->getConnectionMetrics();
            g_rtt.store(metrics.rtt_ms);
            g_packet_loss.store(metrics.loss_pct);
        }

        // Update bitrate/FPS simulation
        double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - std::chrono::steady_clock::now()).count();
        if (elapsed > 0.5) {
            g_bitrate_current.store(static_cast<double>(std::rand() % 5000000 + 1000000));  // 1-6 Mbps
            g_fps.store(25.0 + (std::rand() % 15));  // 25-39 fps
            g_bitrate_peak.store(std::max(g_bitrate_peak.load(), g_bitrate_current.load()));
        }

        // Simulate source discovery
        if (g_connected.load() && g_sources.empty()) {
            // Add a simulated source
            SourceInfo si{};
            si.id = "webcam-001";
            si.name = "Webcam";
            si.state = ON::SessionState::ONLINE;
            si.bitrate = static_cast<double>(std::rand() % 5000000 + 1000000);
            si.fps = 25.0 + (std::rand() % 15);
            si.packet_loss = 2.0 + (std::rand() % 5);
            si.rtt = 5.0 + (std::rand() % 30);
            si.active = true;
            g_sources[si.id] = si;
            g_connected.store(true);
        }
    }
}

// Display source list and statistics
void display_monitor() {
    system("clear");  // or "cls" on Windows
    std::cout << "\n=== ON Monitor ===\n";
    std::cout << "Connection: " << (g_connected.load() ? "Connected" : "Disconnected") << "\n";
    std::cout << "RTT: " << g_rtt.load() << " ms\n";
    std::cout << "Bitrate: " << (g_bitrate_current.load() / 1000.0) << " Kbps (peak: " << (g_bitrate_peak.load() / 1000.0) << " Kbps)\n";
    std::cout << "FPS: " << g_fps.load() << "\n";
    std::cout << "Packet Loss: " << g_packet_loss.load() << "%\n";
    std::cout << "-----------------\n";
    std::cout << "Sources:\n";
    std::cout << "  ID                  Name          State  Bitrate   FPL  RTT\n";
    std::cout << "  " << std::string(70, '-') << "\n";

    for (const auto& [id, si] : g_sources) {
        std::cout << "  " << std::left << std::setw(18) << id
                  << std::setw(14) << si.name
                  << std::setw(7) << static_cast<int>(si.state)
                  << std::setw(8) << (si.bitrate / 1000.0)
                  << std::setw(5) << std::fixed << std::setprecision(1) << si.packet_loss
                  << std::setw(5) << std::fixed << std::setprecision(1) << si.rtt
                  << "\n";
    }

    std::cout << "  " << std::string(70, '-') << "\n";
    std::cout << "Controls:\n";
    std::cout << "  'r' - Refresh statistics\n";
    std::cout << "  'q' - Quit\n";
    std::cout << "-----------------\n";
}

} // anonymous namespace

int main() {
    // Start receiving thread
    std::thread receiver(packet_receiving_thread);
    receiver.detach();

    // Main loop
    char input;
    while (g_running.load()) {
        display_monitor();
        if (std::cin >> input) {
            switch (std::tolower(input)) {
                case 'r':
                    // Refresh - just redisplay
                    std::cerr << "[Monitor] Refreshing statistics..." << std::endl;
                    break;

                case 'q':
                case 'Q':
                    g_running.store(false);
                    std::cerr << "[Monitor] Quitting..." << std::endl;
                    break;

                default:
                    std::cerr << "[Monitor] Unknown command: " << input << std::endl;
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    std::cerr << "[Monitor] Application exited" << std::endl;
    return 0;
}

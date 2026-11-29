#include "transport.h"
#include "session.h"
#include <iostream>
#include <cassert>

int main() {
    // Test 1: Create a DATA packet using PacketUtil
    std::cerr << "Test 1: Create DATA packet..." << std::endl;
    uint8_t test_payload[] = { 0x01, 0x02, 0x03 };
    auto data_pkt = ON::PacketUtil::makeDataPacket(1, 0, 1000, 1, 3, test_payload);
    std::cerr << "  Packet size: " << data_pkt.size() << " bytes" << std::endl;
    std::cerr << "  Version: " << static_cast<int>(data_pkt.header.version) << std::endl;
    std::cerr << "  Type: " << ON::PacketUtil::typeToString(data_pkt.header.type) << std::endl;
    assert(data_pkt.isData());
    std::cerr << "  PASS" << std::endl;

    // Test 2: Create a NACK packet
    std::cerr << "Test 2: Create NACK packet..." << std::endl;
    auto nack_pkt = ON::PacketUtil::makeNACKPacket(1, 42);
    std::cerr << "  Packet size: " << nack_pkt.size() << " bytes" << std::endl;
    std::cerr << "  Type: " << ON::PacketUtil::typeToString(nack_pkt.header.type) << std::endl;
    assert(nack_pkt.isNACK());
    std::cerr << "  PASS" << std::endl;

    // Test 3: Create a FEC packet
    std::cerr << "Test 3: Create FEC packet..." << std::endl;
    auto fec_pkt = ON::PacketUtil::makeFECPacket(1, 42, 8, test_payload);
    std::cerr << "  Packet size: " << fec_pkt.size() << " bytes" << std::endl;
    std::cerr << "  Type: " << ON::PacketUtil::typeToString(fec_pkt.header.type) << std::endl;
    assert(fec_pkt.isFEC());
    std::cerr << "  PASS" << std::endl;

    // Test 4: Serialize / Deserialize roundtrip
    std::cerr << "Test 4: Serialize/Deserialize roundtrip..." << std::endl;
    auto header_bytes = ON::PacketUtil::serializeHeader(data_pkt.header);
    ON::ON_PacketHeader deserialized_hdr{};
    bool ok = ON::PacketUtil::deserializeHeader(header_bytes.data(), header_bytes.size(), deserialized_hdr);
    assert(ok);
    std::cerr << "  Deserialized version: " << static_cast<int>(deserialized_hdr.version) << std::endl;
    assert(deserialized_hdr.version == 1);
    std::cerr << "  PASS" << std::endl;

    // Test 5: Verify packet integrity
    std::cerr << "Test 5: Verify packet integrity..." << std::endl;
    bool valid = ON::PacketUtil::verifyPacket(data_pkt);
    assert(valid);
    std::cerr << "  PASS" << std::endl;

    // Test 6: Session state
    std::cerr << "Test 6: Session state..." << std::endl;
    ON::Session s;
    assert(s.getState() == ON::SessionState::IDLE);
    std::cerr << "  Initial state is IDLE" << std::endl;
    std::cerr << "  PASS" << std::endl;

    // Test 7: Connection metrics
    std::cerr << "Test 7: Connection metrics..." << std::endl;
    auto metrics = s.getConnectionMetrics();
    std::cerr << "  RTT: " << metrics.rtt_ms << " ms" << std::endl;
    std::cerr << "  PASS" << std::endl;

    std::cerr << "\nAll basic tests PASSED!" << std::endl;
    return 0;
}

# ON Test Plan (v0.1)

## Overview
Comprehensive test plan covering all ON modules, from core transport through applications and integrations. Follows the milestone structure (M0-M14) with specific test scenarios for each.

## Test Categories

### 1. Unit Tests
Individual module tests, isolating each component.

#### Core Transport Unit Tests
- Packetization round-trip: encode packet → decode packet, verify all fields
- Fragmentation/reassembly: fragment large frame, reassemble, verify content
- Sequence number gap detection: simulate gaps, verify NACK generation
- FEC encoding/decoding: encode parity packets, decode with loss recovery
- Congestion control: cwnd/ssthresh updates on ACK/loss events
- Session state transitions: IDLE → CONNECTING → ONLINE → DISCONNECTED

#### Codec Unit Tests
- Encoder creation/destruction with all codec IDs (H.264, HEVC, AV1, ONC, JPEG)
- Decoder creation/destruction with all codec IDs
- Frame submission → packet output round-trip for each codec
- Configuration set/get round-trip (width, height, fps, bitrate, QP, GOP)
- Error handling: invalid parameters return ON_ERROR_INVALID_PARAM
- Error handling: bad state returns ON_ERROR_INVALID_STATE
- Bitstream conformance: valid bitstreams decode without error

#### SDK Unit Tests
- SDK init/cleanup round-trip
- Error code constants match across all language bindings
- Version string consistency (C, C#, Python, Kotlin return same version)
- Memory allocation tests (no leaks in mock scenarios)

#### Audio Engine Unit Tests
- PCM format validation (sample rate, channel count)
- Opus encoder/decoder configuration
- Audio timestamp alignment tests
- Drift correction calculation accuracy
- Multi-channel audio (up to 32 channels) channel mapping

### 2. Integration Tests
Cross-module tests, verifying multiple components work together.

#### Core Integration Tests
- Sender ↔ receiver on same machine (loopback UDP)
- LAN profile: connect, transmit, receive, display
- WAN profile: STUN-mediated connection (if public IPs available)
- Session establishment: SESSION_INIT → SESSION_ACCEPT → data transmission
- Heartbeat: 2-second interval, session teardown after 3 misses
- Multi-source: 2 simultaneous streams, independent stats
- A/V sync: timestamps aligned within 1 ms tolerance

#### Codec Integration Tests
- Encode → decode round-trip with H.264 for each test sequence
- Encode → decode round-trip with ONC Stage A for each test sequence
- Encode → decode round-trip with JPEG for each test sequence
- Bitrate configuration change mid-session takes effect
- GOP size change mid-session causes keyframe at new interval
- QP change mid-session adjusts quality immediately

#### Application Integration Tests
- ON Studio: camera → encode → transmit → receive → display (loopback)
- ON Studio: screen capture → encode → transmit → receive → display
- ON Studio: audio capture → transmit → receive → play
- ON Monitor: 4 simultaneous streams, statistics per source
- ON Monitor: 9 simultaneous streams, statistics per source
- ON Monitor: 16 simultaneous streams, statistics per source
- ON Mobile: camera → transmit → Studio receive → display (LAN)
- ON Mobile: multiview up to 4 simultaneous incoming streams
- ON Router: one-to-many (1 source → 2 recipients)
- ON Router: one-to-many (1 source → 4 recipients)
- ON Recorder: 6 simultaneous inputs, verify files created
- ON Diagnostics: bandwidth test measures correct throughput
- ON Diagnostics: packet loss test with simulated loss
- ON Diagnostics: jitter measurement with known amplitude
- ON Diagnostics: RTT measurement over 1000 exchanges

#### Discovery Integration Tests
- mDNS discovers ON services on same LAN subnet
- TXT records contain: codec, resolution, fps, bitrate, profile
- Connect to discovered peer via direct UDP (LAN profile)
- STUN candidate gathering (at least 1 public STUN server)
- ICE Lite connection establishment and state transitions
- DTLS-SRTP session establishment (loopback or same-network)
- Reconnection after network change (simulate interface down/up)

### 3. Packet Corruption Tests
Verify robustness against damaged payloads.

#### Test Matrix
| Corruption Type | Severity | Expected Behavior |
|----------------|----------|-------------------|
| Single bit flip in payload | Low | Decoder returns ON_ERROR_BITSTREAM_CORRUPT |
| Corrupted start code (0x00000001 → 0x00000002) | Medium | Packet rejected, not depacketized |
| Missing payload bytes (truncation) | Medium | Packet rejected, length mismatch error |
| Corrupted QP in header | High | Decoder uses fallback QP or returns error |
| Corrupted sequence number | High | Receiver detects gap, sends NACK |
| Corrupted frame type | High | Receiver ignores or uses default mode |
| All-zero payload | Critical | Decoder returns ON_ERROR_BITSTREAM_CORRUPT, no crash |

#### Corruption Injection Method
- Test harness modifies packet payload bytes before delivery to receiver
- Each corruption type tested 10 times with different byte positions
- Receiver must never crash; always return error code
- Error conditions logged, not propagated as exceptions

### 4. Packet Loss Tests
Simulate network packet loss and verify recovery mechanisms.

#### Test Matrix
| Loss Rate | FEC | NACK | Expected Behavior |
|-----------|-----|------|-------------------|
| 0% | N/A | N/A | 100% frame receipt, no recovery needed |
| 5% | ✅ | ❌ | FEC recovers most losses, < 1% residual loss |
| 5% | ❌ | ✅ | NACK triggers retransmission, < 1% residual loss |
| 5% | ✅ | ✅ | Combined FEC + NACK, minimal residual loss |
| 10% | ✅ | ❌ | FEC recovers ~2 parity-loss groups, rest NACK |
| 10% | ❌ | ✅ | NACK retransmission, some frames lost if >3 losses |
| 10% | ✅ | ✅ | Combined, residual loss < 2% |
| 20% | ✅ | ❌ | FEC groups exhausted, significant loss (>10%) |
| 20% | ❌ | ✅ | NACK + 3 retransmission attempts, ~15% residual |
| 20% | ✅ | ✅ | Combined, residual ~5% |
| 30% | ✅ | ❌ | FEC insufficient, >15% residual loss |
| 30% | ❌ | ✅ | NACK limited, ~20% residual loss |
| 30% | ✅ | ✅ | Combined, residual ~10% |

#### Loss Injection Method
- Test harness drops N out of every M packets (configurable loss rate)
- Loss rate ramp: 0% → 5% → 10% → 20% → 30%, hold each 30 seconds
- After each rate, verify statistics match expected residual
- FEC recovery measured: % of lost frames recovered by FEC
- NACK/retransmission measured: % of lost frames recovered by request

### 5. Jitter Tests
Measure and verify jitter statistics computation.

#### Test Matrix
| Configured Jitter | Measured Mean Deviation | Measured p95 | Acceptable Error |
|------------------|-------------------------|--------------|-----------------|
| 0 ms | ~0 ms | ~0 ms | < 1 ms |
| 5 ms | ~4 to 6 ms | ~9 to 11 ms | ±2 ms |
| 10 ms | ~8 to 12 ms | ~18 to 22 ms | ±2 ms |
| 20 ms | ~16 to 24 ms | ~36 to 44 ms | ±3 ms |
| 50 ms | ~40 to 60 ms | ~90 to 110 ms | ±5 ms |

#### Jitter Injection Method
- Send sequence of frames with deliberate inter-arrival time variance
- Variance follows uniform distribution: [mean - amp, mean + amp]
- Receiver computes jitter: mean absolute deviation between consecutive inter-arrival times
- Compare computed jitter to configured amplitude (within tolerance)
- Test multiple runs (5x) statistical convergence

### 6. RTT Tests
Round-trip time measurement accuracy.

#### Test Matrix
| Exchange Count | Expected Smoothed RTT | Acceptable Variance |
|---------------|----------------------|--------------------|
| 10 | within 2× single-exchange RTT | ±50 ms |
| 100 | stable within 10% of final value | ±20 ms |
| 1000 | stable within 5% of final value | ±10 ms |

#### RTT Measurement Method
- Exchange SESSION_INIT + HEARTBEAT packets (or dedicated RR/TT packets)
- Record send timestamp, receive timestamp per exchange
- Apply smoothing: weighted moving average (α = 0.8 for current, 0.2 for previous)
- Track variance: weighted standard deviation
- Report: smoothed RTT, RTT variance, max observed RTT

### 7. Latency Analysis Tests
Three-path latency separation measurement.

#### Test Paths
| Path | Measurement | Instrumentation |
|------|-------------|-----------------|
| Encode latency | frames/second encode time | Timestamp before/after encode call |
| Decode latency | frames/second decode time | Timestamp before/after decode call |
| Transport latency | send_ts → receive diff | Packet timestamps (capture at send, receive) |

#### Latency Test Method
- Single source, LAN profile, no loss
- Measure 100 frames end-to-end (capture → display)
- Glass-to-glass latency: each frame's timeline
  1. Capture timestamp (encoder start)
 2. Encode completion timestamp
 3. Packet send timestamp (network send)
 4. Packet receive timestamp (network receive)
 5. Decode completion timestamp
 6. Presentation timestamp (display)
- Calculate each path duration: encode = 2-3, transport = 4-3, decode = 5-4
- Verify: total = encode + transport + decode (within 1 ms)

#### Target Values (LAN)
- Glass-to-glass: 20-50 ms (engineering target)
- Encode: 2-8 ms (depends on codec/QP)
- Transport: 5-15 ms (LAN UDP, no congestion)
- Decode: 3-10 ms (depends on codec)
- Total: 20-50 ms (should match glass-to-glass)

### 8. Codec Benchmark Tests
Comparative quality and performance measurement.

#### Test Conditions (Identical for All Codecs)
- Source sequences: Kimono (1920×1080, 30 fps), Bosphorus (1920×1080, 30 fps)
- Resolutions: 720p30, 1080p30, 1080p60
- Codecs: H.264 (x264 medium), HEVC (x265 medium), AV1 (aomenc medium), ONC Stage A (intra only), ONC Stage F (future)
- QP values: 22, 32, 42 (same QP across all codecs for comparison)
- Test duration: 300 frames per configuration
- Test machine: identical CPU, GPU (when applicable)
- Controlled environment: no other CPU-intensive processes

#### Benchmark Metrics
| Metric | Measurement Method |
|--------|-------------------|
| Bitrate (kbps) | Total bits sent / test duration (seconds) |
| PSNR (dB) | Average Y+U+V PSNR against original source |
| SSIM | Average structural similarity index |
| VMAF | If licensed, otherwise report PSNR/SSIM |
| Encoding latency (ms/frame) | Total encode time / frame count |
| Decoding latency (ms/frame) | Total decode time / frame count |
| CPU usage (%) | % of one CPU core (top/psutil measurement) |
| GPU usage (%) | When hardware acceleration used |
| Memory consumption (MB) | Peak RSS during test |
| Frame drops (%) | (frames_sent - frames_received) / frames_sent × 100 |

#### Benchmark Report Format
- Header: test date, machine, OS, compiler version
- Source sequence name and resolution/fps
- Codec comparison table (all codecs, same QP)
- Quality table: PSNR, SSIM, VMAF (per codec)
- Performance table: encode fps, decode fps, CPU%, GPU%, memory
- Frame drop percentage (per codec)
- Graphs: bitrate vs. quality, CPU vs. quality
- Conclusion: no claiming ONC superior without reproducible evidence

### 9. Multistream Stress Tests
Test resource scaling with N simultaneous sources.

#### Test Matrix
| N (sources) | Expected FPS/Source (H.264 1080p60) | Expected CPU (%) | Expected Memory (MB) |
|------------|-------------------------------------|------------------|---------------------|
| 1 | 60 | ~15% single core | ~50 |
| 2 | 55 | ~25% single core | ~80 |
| 4 | 45 | ~40% single core | ~120 |
| 6 | 35 | ~55% single core | ~160 |
| 10 | 20 | ~80% single core | ~240 |
| 16 | 10 | ~110% single core (saturated) | ~350 |

#### Stress Test Method
- Start N simultaneous sources, each with independent stream
- Each source: different codec (or same), different QP, different bitrate
- Transmit all N sources for 5 minutes continuous
- Measure: per-source FPS (should be constant, no drops)
- Measure: total CPU usage (sum across all sources)
- Measure: total memory usage (peak RSS)
- Measure: per-source jitter, loss, RTT (should be stable)
- Failure modes: packet loss increases, jitter grows, CPU saturates
- Test repetition: 3x each N value, report averages

#### Resource Failure Thresholds
- CPU > 95% sustained → test flagged as saturation, reduce N
- Memory > 80% of available → test flagged, OOM risk
- FPS drop > 5% from target → test flagged, bitrate/quality adjustment needed
- Frame drops > 10% → test flagged, congestion or loss recovery issue

### 10. Security Tests
Basic security validation (no custom crypto, use established protocols).

#### Test Matrix
| Test | Method | Expected |
|------|--------|----------|
| TLS mutual auth cert validation | Present invalid cert, attempt session | Session rejected, error returned |
| Replay protection | Capture packet, resend with old seq num | Receiver rejects, session not established |
| SRTP AES-256-GCM decrypt | Tamper with encrypted packet payload | Decoder returns ON_ERROR_BITSTREAM_CORRUPT |
| Sequence number wrap-around | Send > 2^32 packets, check overflow | Sequence numbers modulo 2^32, wraparound documented |
| DTLS handshake with wrong PSK | Use incorrect pre-shared key | Handshake fails, session not established |
| Certificate expiry | Create cert with past expiry date | Session establishment fails, error returned |

### 11. Long-Duration Stability Tests
Extended operation verification.

#### Test Duration: 2 hours continuous

| Metric | Acceptance Threshold |
|--------|----------------------|
| Crash count | 0 (zero crashes) |
| Memory leak (MB/hr) | < 1 MB per hour (detected via valgrind/ASan) |
| Frame drop rate (avg) | < 1% over 2 hours |
| FPS stability (per source) | within ±2% of initial FPS |
| RTT stability (smoothed) | within ±20 ms of initial value |
| RTT variance stability | within ±10 ms of initial value |
| Jitter stability | within ±5 ms of initial value |
| Bitrate stability | within ±10% of target (adaptive allowed) |

#### Long-Duration Method
- Single source, LAN profile, stable network
- Transmit for exactly 2 hours (7200 seconds)
- Record all statistics at 1-minute intervals
- Plot trends: FPS, bitrate, RTT, jitter, loss over time
- Valgrind/ASan memory leak detection enabled
- No restarts, no interventions during test
- Test passes if all acceptance thresholds met

#### Long-Duration WAN
- Same as LAN but over WAN profile (Internet simulation or remote hosts)
- Additional metric: reconnection count (should be 0 or 1)
- Adaptive bitrate adjustment frequency logged
- Key rotation events logged (if applicable)

### 12. Cross-Platform Tests
Verify identical behavior across Windows, Linux, macOS.

#### Test Scenarios (per platform)
- SDK init/cleanup
- Session create/start/stop
- Publisher create/start/stop, frame submit
- Subscriber create/start/stop, frame receive
- Packetization/depacketization round-trip
- Codec encode/decode round-trip (same QP, same source)
- mDNS discovery (platform-specific implementation)
- File I/O (configuration, reports, exports)

#### Cross-Platform Success Criteria
- All unit tests pass on Windows, Linux, macOS (same binary where possible)
- All integration tests pass on all three platforms
- API behavior identical (same error codes, same return values)
- No platform-specific crashes (verified over 24h total test time)
- Performance within 20% of each other (same QP, same source, different OS)

### 13. Migration/Compatibility Tests
Verify backward compatibility within protocol versions.

#### Test Scenarios
- Sender with protocol v1, receiver with protocol v1 (baseline)
- Sender with protocol v1, receiver with protocol v0 (if backward compat claimed)
- New optional fields at end of packet: older receiver ignores them
- Version negotiation in SESSION_INIT
- Migration from v0.0.x to v0.1.0 (if applicable)

#### Compatibility Rules
- C API binary compatible within minor version (0.1.x)
- Struct layout no changes within 0.1.0 development
- Wire format: new fields added at end, older receivers ignore
- Version byte in every packet enables future breaking changes
- documented migration guide for any breaking changes

## Test Execution Priorities

### Phase 1 (M0-M2): Foundation
- Core transport unit + integration tests
- Codec API unit tests (all 5 backends)
- SDK unit tests (all language bindings)
- Packet corruption tests (basic)
- RTT measurement tests

### Phase 2 (M3-M5): Codec + Studio
- ONC Stage A conformance tests
- Encode → decode round-trip integration (all codecs)
- A/V sync integration tests
- ON Studio core functionality (camera + encode + transmit)
- Bandwidth and jitter tests
- Multistream stress N=2,4

### Phase 3 (M6-M8): Applications + Mobile
- ON Monitor: 4/9/16 multiview integration
- ON Mobile: camera + connect + multiview
- ON Recorder: 6+ inputs, file management
- Long-duration stability (30 min minimum)
- Reconnection tests (network loss + recover)

### Phase 4 (M9-M11): Router + Control + Integrations
- ON Router: one-to-many, priorities, groups
- ON Control: device discovery + remote config
- FFmpeg adapter integration test
- OBS plugin basic send/receive
- Adaptive bitrate trigger conditions
- Security: DTLS-SRTP session establishment

### Phase 5 (M12-M14): WAN + Diagnostics + Release
- WAN infrastructure: ICE/STUN/TURN, DTLS-SRTP
- Diagnostics: all test types (bandwidth, loss, jitter, RTT, codec, stress)
- Cross-platform consistency (all 3 OS)
- Release candidate validation
- Public SDK packaging verification

## Test Infrastructure

### Build Configuration
- All tests compiled with C++20, CMake 3.20+
- Debug build for unit/integration (debug symbols, assertions)
- Release build for benchmarks (optimized, accurate performance)
- Valgrind/ASan enabled for memory tests (Linux)
- Windows: CRT debug heap, AppVerifier (if available)
- macOS: Instruments, leak sanitizer

### Test Runner
- CTest (CMake test integration) for unit/integration tests
- Custom Python test orchestrator for benchmarks (300-frame runs)
- Shell scripts for long-duration tests (2-hour runs)
- CI integration: GitHub Actions or similar (on push, PR)

### Reporting
- Unit test results: pass/fail per test, summary report
- Integration test results: pass/fail per scenario, video frames captured
- Benchmark results: table + graphs + statistical analysis
- Long-duration: time-series plots + threshold summary
- Security: pass/fail per test, vulnerability summary

### Failures
- Any critical test failure (crash, data corruption) blocks milestone completion
- Non-critical failures (statistical within tolerance) documented, continue
- Benchmark "failures" (ONC not superior) noted, not blocking (expected)
- Test infrastructure failures (CTest, valgrind) reported separately

## Glossary

| Term | Definition |
|------|------------|
| Glass-to-glass latency | Capture timestamp → presentation on display (end-to-end) |
| Network transport latency | Send timestamp (in packet) → receive timestamp (in packet acknowledgment) |
| Encode latency | Frame submission → encoded packet ready (output from encoder) |
| Decode latency | Encoded packet submitted → decoded frame ready (output from decoder) |
| FEC | Forward Error Correction: parity packets enabling loss recovery without NACK |
| NACK | Negative Acknowledgment: receiver requests retransmission of missing frame |
| RTT | Round-Trip Time: time from send to receive acknowledgment |
| Jitter | Variation in inter-arrival time of packets (ms) |
| CWND | Congestion Window: sender's allowed outstanding packets (MSS units) |
| SSTHRESH | Slow Start Threshold: cwnd reduction point on packet loss |
| GOP | Group of Pictures: sequence of frames starting with I-frame |
| Intra-frame | Coded using only sample data from same frame (I-frame) |
| Inter-frame | Coded using sample data from previous frames (P/B-frames) |
| QP | Quantization Parameter: 10-51, lower = higher quality, more bits |
| CRF | Constant Rate Factor: quality-preserving bitrate control mode |
# ON Development Plan (v0.1)

## Milestone Overview

The development follows 15 milestones (M0 through M14) as defined in the Master Development Brief. Each milestone has defined scope, implementation, automated tests, documentation, demonstrable executable, and benchmark results where applicable.

### Milestone Timeline

| Milestone | Target | Description |
|-----------|--------|-------------|
| M0 | Week 1-2 | Architecture and technical research |
| M1 | Week 3-4 | ON Core transport |
| M2 | Week 5-6 | Codec API and reference backends |
| M3 | Week 7-10 | ONC experimental encoder and decoder |
| M4 | Week 11-13 | ON Studio |
| M5 | Week 14-16 | ON Discovery |
| M6 | Week 17-19 | ON Monitor |
| M7 | Week 20-24 | ON Mobile |
| M8 | Week 25-28 | ON Recorder |
| M9 | Week 29-32 | ON Router |
| M10 | Week 33-35 | ON Control |
| M11 | Week 36-38 | ON Bridge and integrations |
| M12 | Week 39-42 | WAN infrastructure and security |
| M13 | Week 43-45 | ON Diagnostics |
| M14 | Week 46-50 | Release candidate and public SDK |

---

## M0 — Architecture and Technical Research

### Scope
- Technical architecture document (complete)
- Codec technology research (H.264, HEVC, AV1 comparison)
- ON protocol specification (ON_PROTOCOL_SPEC.md)
- ON Codec specification (ON_CODEC_SPEC.md)
- ONC bitstream draft (ONC_BITSTREAM_DRAFT.md)
- Application suite specification (ON_SUITE_SPEC.md)
- SDK specification (ON_SDK_SPEC.md)
- Development plan (DEVELOPMENT_PLAN.md)
- Test plan (TEST_PLAN.md)
- Monorepo structure creation
- AGENTS.md repository rules
- Dependencies and license analysis
- Technical risks identification
- Complexity estimation

### Deliverables
- All specification documents written
- Monorepo directory structure created
- AGENTS.md written
- Dependency graph completed
- Risk register completed
- Complexity assessment documented
- Architecture reviewed and approved

### Tests
- Document review checklists
- Architecture peer review
- License compliance checklists

### Documentation
- All docs in `docs/` directory
- AGENTS.md in repository root

### Benchmarks
- N/A (research phase only)

### Completion Criteria
- [ ] All specification documents complete and reviewed
- [ ] Monorepo structure verified (build passes with empty project)
- [ ] Risk register with mitigation strategies
- [ ] Complexity estimation documented
- [ ] Architecture decision records in `docs/adr/`

---

## M1 — ON Core Transport

### Scope
Implement the native transport engine with required modules:
- Packetization and depacketization
- UDP media transport
- Stream identifiers
- Frame identifiers
- Capture timestamps
- Sequence numbers
- Fragmentation and reassembly
- Bounded frame queues
- Deadline-aware frame expiration
- Packet loss detection
- NACK and selective retransmission
- Optional FEC
- Congestion control and packet pacing
- Session management
- Connection statistics
- Audio/video synchronization
- Multi-source handling
- LAN vs WAN transport profiles

### Implementation Details
- C++20 implementation
- Binary packet format (8-byte header + variable payload)
- Big-endian wire format
- Session establishment (SESSION_INIT/ACCEPT/TERMINATE)
- Heartbeat mechanism (2-second interval)
- LAN profile: minimal latency, no NACK, minimal FEC
- WAN profile: congestion control, selective retransmission, FEC
- QUIC DATAGRAM evaluation for WAN transport
- TLS-SRTP for security
- Sequence number gap detection
- Retransmission after 2×RTT or 100ms (whichever first)
- FEC parity: 1:4 LAN, 2:8 WAN
- Congestion control: Reno-inspired, packet pacing
- Bounded frame queue: max 30 frames per source
- Deadline-aware expiration: capture_ts + 3×target_latency

### Deliverables
- C++20 transport engine implementation
- Packet format implementation
- Session management implementation
- LAN and WAN profile switching
- Statistics collection (RTT, loss, jitter)
- A/V synchronization mechanism
- Multi-source handling code
- Configuration API (profile selection, codec, bitrate)

### Tests
- Unit tests: packetization/depacketization round-trip
- Unit tests: fragmentation/reassembly correctness
- Unit tests: sequence number gap detection
- Unit tests: NACK generation and processing
- Unit tests: FEC encoding/decoding
- Integration tests: sender ↔ receiver on same machine
- Integration tests: LAN profile connectivity
- Integration tests: WAN profile with simulated loss
- Packet corruption tests (inject bad bytes, verify detection)
- Packet loss tests (simulate 1-30% loss, verify NACK/retransmission)
- Jitter tests (measure jitter under various network conditions)
- Reconnection tests (disconnect/reconnect cycle)

### Documentation
- Core module design document
- API reference for transport engine
- Configuration guide (profile selection)
- Wire format specification (already in ON_PROTOCOL_SPEC.md)

### Benchmarks
- Single-source LAN throughput (measure Mbps)
- Single-source WAN throughput with loss (measure Mbps)
- Latency: LAN glass-to-glass target 20-50 ms
- Latency: WAN glass-to-glass target 50-150 ms
- CPU usage per Mbps throughput
- Memory per concurrent stream

### Completion Criteria
- [ ] Sender and receiver compile and link
- [ ] Sender transmits packets, receiver depacketizes
- [ ] LAN profile: round-trip < 50 ms under suitable conditions
- [ ] WAN profile: selective NACK + retransmission works
- [ ] FEC recovery works in LAN configuration
- [ ] Statistics collection: RTT, loss %, jitter ms
- [ ] A/V sync: timestamps aligned within 1 ms
- [ ] Multi-source: 2 simultaneous streams work
- [ ] Benchmark results recorded for all above
- [ ] Tests: all unit + integration passing

### Key Files (to be created)
- `core/transport.cpp` / `transport.h`
- `core/packet.cpp` / `packet.h`
- `core/session.cpp` / `session.h`
- `core/lanwan.cpp` / `lanwan.h`
- `CMakeLists.txt` for core module

---

## M2 — Codec API and Reference Backends

### Scope
Implement ON Codec API independently from ONC, with required initial backends:
- H.264
- HEVC
- AV1 where supported
- ONC experimental
- JPEG for diagnostics and initial transport tests

### API Implementation
- Encoder creation, decoder creation
- Configuration (width, height, fps, bitrate, QP, GOP)
- Frame submission → packet output
- Metadata reporting (frame info, error info)
- Error codes stable across versions

### Backend Details

#### H.264 Backend
- Use reference software (x264/libx264) or implement simple profile encoder
- API compatibility with ON_CodecID::H264
- Software fallback when NVENC not available
- Support: 720p30, 1080p30, 1080p60
- Rate control: CRF and VBR modes
- GOP configuration (open/closed)

#### HEVC Backend
- Use reference software (x265/libx265) or implement simple profile
- API compatibility with ON_CodecID::HEVC
- Software fallback
- Support: 720p30, 1080p30
- Rate control similar to H.264 backend

#### AV1 Backend
- Use aomenc (AV1 reference encoder) where available
- API compatibility with ON_CodecID::AV1
- Software only (no GPU acceleration initially)
- Support: 720p30
- Slower than H.264/HEVC but royalty-free

#### ONC Backend (Stage A)
- Reference encoder/decoder from M3 work
- API compatibility with ON_CodecID::ONC
- 8-bit only, intra-frame only
- Bitstream format per ONC_BITSTREAM_DRAFT.md

#### JPEG Backend
- For diagnostics and initial transport tests
- API compatibility with ON_CodecID::JPEG
- Fast, low quality, low latency
- Use system libjpeg or simple implementation
- I-frame only, suitable for testing packetization

### Deliverables
- ON Codec C API implementation (on_codec.h / on_codec.c)
- C++ wrapper classes (on_codec_cpp.hpp)
- H.264 backend implementation
- HEVC backend implementation
- AV1 backend implementation (conditional)
- ONC Stage A backend (reference encoder/decoder)
- JPEG backend implementation
- Encoder/decoder test suite
- Configuration API

### Tests
- Unit tests: encoder creation with all codec IDs
- Unit tests: decoder creation with all codec IDs
- Unit tests: frame submission and packet output
- Unit tests: configuration set/get round-trip
- Unit tests: error handling (invalid params, bad state)
- Integration tests: encode → decode round-trip with H.264
- Integration tests: encode → decode round-trip with ONC Stage A
- Integration tests: encode → decode round-trip with JPEG
- Integration tests: bitrate/quality configuration changes
- Integration tests: GOP size configuration
- Codec conformance tests (basic: valid bitstreams decode correctly)

### Documentation
- Codec API reference
- Backend-specific documentation
- Configuration parameters guide

### Benchmarks
- H.264 encode throughput (fps) at QP 22, 32, 42
- HEVC encode throughput (fps) at QP 22, 32, 42
- AV1 encode throughput (fps) at QP 22, 32, 42
- ONC Stage A throughput (fps) - should be fastest (intra only)
- JPEG throughput (fps) - should be fastest
- PSNR/SSIM comparison at same QP across codecs
- Memory usage per codec per resolution
- CPU % per codec per resolution

### Completion Criteria
- [ ] All 5 backends compile and link (H.264, HEVC, AV1, ONC, JPEG)
- [ ] Encode → decode round-trip works for each backend
- [ ] Configuration parameters accepted and persisted
- [ ] Error handling: all error codes return correctly
- [ ] H.264: 1080p30 at QP 22 on test machine
- [ ] ONC Stage A: 1080p60 at QP 25 on test machine (fastest)
- [ ] JPEG: 1080p30 at any QP (diagnostics use case)
- [ ] All codec benchmarks recorded
- [ ] Tests: encode/decode round-trip passing for all backends

### Key Files (to be created)
- `codec/on_codec.h` / `on_codec.c`
- `codec/h264.h` / `h264.c`
- `codec/hevc.h` / `hevc.c`
- `codec/av1.h` / `av1.c`
- `codec/onc.h` / `onc.c` (Stage A reference)
- `codec/jpeg.h` / `jpeg.c`
- `CMakeLists.txt` for codec module

---

## M3 — ONC Experimental Encoder and Decoder

### Scope
Develop ONC (ON Codec) as experimental proprietary video compression technology - Stage A complete:
- Reference encoder
- Reference decoder
- Basic intra-frame coding
- Bitstream specification (already in ON_CODEC_SPEC.md)
- Deterministic decoding

### Implementation Details (Stage A)
- Intra-frame coding only (I-frames, no P/B frames)
- 8-bit sample depth
- CTU size: 16×16 pixels (configurable 32×32/16×16/8×8/4×4)
- Intra prediction modes: 4×4 (4 modes) + 16×16 (4 modes)
- 4×4 and 16×16 luma intra-prediction
- Chroma intra-prediction (same modes, reduced resolution)
- 2D DCT transform (4×4 blocks, integer approximation)
- Quantization (QP-dependent scaling matrix)
- Dequantization (exact inverse of quantization)
- Run-level encoding after quantization (CAVLC baseline)
- Entropy coded residual output
- Rate control: frame-level QP adjustment to match target bits
- GOP size: 1 (every frame is I-frame)
- Supported resolutions: 1-256 pixels wide/tall
- Deterministic: same input → same output bitstream

### Encoder Algorithm
1. Receive raw RGB frame (width×height×4 bytes, RGBA interleaved or RGB planar)
2. Split into CTUs (16×16 each, last CTUs may be smaller)
3. For each CTU:
   a. Mode decision: try all intra modes, pick min cost
   b. Apply intra prediction using previously decoded neighbors
   c. Compute residual = original - predicted
   d. Apply 2D DCT to residual blocks
   e. Quantize residual using QP scaling matrix
   f. Encode quantized coefficients using CAVLC
   g. Output CTU data to bitstream
4. Output frame header (type, width, height, QP, CTU size)
5. Append 0x00000001 start code at end (or use packetization boundary)

### Decoder Algorithm
1. Read frame header (version, type, width, height, QP, CTU size)
2. For each CTU:
   a. Read CAVLC-encoded quantized coefficients
   b. Dequantize using QP scaling matrix
   c. Apply inverse 2D DCT to reconstruct residual
   d. Apply intra prediction using previously decoded neighbors
   e. Add predicted + residual = reconstructed CTU
   f. Store reconstructed samples for neighbor prediction
3. Output decoded frame as RGBA/RGB pixel data
4. Clip values to [0, 255] range

### Deliverables
- ONC reference encoder (C++20, standalone executable)
- ONC reference decoder (C++20, standalone executable)
- Bitstream conformance test suite
- Deterministic decode verification (bit-identical output)
- Stage A test sequences and results
- Documentation of bitstream format (already in ON_CODEC_SPEC.md)
- Encoder/decoder API integration (from M2)

### Tests
- Unit tests: encoder produces valid bitstream for given input
- Unit tests: decoder reconstructs frame from bitstream
- Unit tests: deterministic decode (run 3x, compare bitstreams)
- Unit tests: corrupt bitstream detection and error return
- Unit tests: resolution boundaries (1px, 256px, 300px edge cases)
- Unit tests: QP range validation (10-51)
- Integration tests: encode → decode → PSNR comparison
- Integration tests: bitstream conformance (all test sequences)
- Integration tests: round-trip time measurement
- Integration tests: different resolutions encode/decode
- Integration tests: different QP values encode/decode

### Documentation
- ONC encoder implementation guide
- ONC decoder implementation guide
- Bitstream format details (already specified)
- Stage A feature summary

### Benchmarks
- ONC Stage A encode throughput (fps) at QP 22, 32, 42
- ONC Stage A decode throughput (fps) at QP 22, 32, 42
- Comparison: ONC vs H.264 vs HEVC vs AV1 at same QP
- PSNR comparison at same QP across codecs
- Memory usage per frame (encoder + decoder)
- CPU % per codec per resolution
- Target: ONC Stage A should be fastest (intra-frame only, no motion compensation)

### Completion Criteria
- [ ] Reference encoder compiles and runs on test machine
- [ ] Reference decoder compiles and runs on test machine
- [ ] Encode → decode → PSNR verification for at least 2 test sequences
- [ ] Deterministic decoding verified (3 runs, bitstreams identical)
- [ ] Bitstream conformance: all test sequences decode without error
- [ ] Stage A benchmark results recorded
- [ ] Tests: all passing

### Key Files (to be created)
- `codec/onc_encoder.cpp` / `onc_encoder.h`
- `codec/onc_decoder.cpp` / `onc_decoder.h`
- `codec/onc_bitstream.cpp` / `.h`
- `tests/onc_conformance.cpp`
- `tools/onc_encoder` (compiled binary)
- `tools/onc_decoder` (compiled binary)

---

## M4 — ON Studio

### Scope
Develop ON Studio - professional desktop transmitter and receiver using the ON SDK.

### Features (from ON_SUITE_SPEC.md)
- Camera capture (UVC, built-in, external)
- Screen capture (full screen, window, region)
- Audio capture (selected input device)
- Multimedia source publishing
- Multiple incoming streams (up to 16)
- Preview (local self-view)
- Encoder configuration (codec, quality, bitrate, GOP)
- Receiver configuration (decode codec, audio output)
- Quality and bitrate controls (real-time adjustment)
- Connection management (connect/disconnect/reconnect)
- Source discovery (mDNS/DNS-SD)
- Stream statistics (FPS, bitrate, loss, jitter, latency)

### Implementation Platform
- C++ with Qt or similar GUI framework (decision in M0)
- OR: C#/.NET WPF/WinForms for Windows, MAUI for cross-platform
- OR: Python + Tkinter/PyQt for rapid prototyping, then C++ rewrite
- Decision: use JUCE C++ framework for cross-platform GUI (Windows, Linux, macOS)
- JUCE provides: native widgets, audio I/O, OpenGL context, event handling
- Single codebase across all desktop platforms

### UI Components (shared language)
- Connection bar (persistent top)
- Source list (collapsible, left panel)
- Preview area (center-right)
- Source cards (each incoming stream)
- Stats bar (FPS, resolution, bitrate, loss, jitter, latency)
- Quality control (bitrate slider, QP selector, FPS dropdown)
- Codec selector (H.264/HEVC/AV1/ONC profile)
- Discovery panel (mDNS browse results)
- Connection indicator (online/offline/connecting)

### Deliverables
- ON Studio application (Windows, Linux, macOS builds)
- Camera capture integration (platform-specific)
- Screen capture integration (platform-specific)
- Audio capture integration (platform-specific)
- ON SDK integration (session management, publisher/subscriber)
- UI component library (shared across all ON apps)
- Connection management UI
- Source discovery UI
- Stream statistics display
- Encoder configuration UI
- Receiver configuration UI

### Tests
- Unit tests: UI component behavior (non-visual logic)
- Unit tests: SDK integration (session create/start/stop)
- Unit tests: encoder config changes applied correctly
- Integration tests: Studio → Studio transmission (same machine)
- Integration tests: Studio → Studio transmission (two machines, LAN)
- Integration tests: camera capture → encode → transmit → receive → display
- Integration tests: screen capture → encode → transmit → receive → display
- Integration tests: audio capture → transmit → receive → play
- Integration tests: source discovery (mDNS on LAN)
- Integration tests: connect to discovered source
- Integration tests: encoder config change mid-session
- Integration tests: encoder config change causes stream restart
- Long-duration test: 30 min continuous transmission

### Documentation
- User guide (ON Studio operation)
- Installation guide (per platform)
- UI/UX design documentation

### Benchmarks
- Glass-to-glass latency: camera → encode → transmit → decode → display
- LAN target: 20-50 ms under suitable conditions
- WAN target: 50-150 ms
- Encode latency: frames per second for each resolution/QP
- Decode latency: frames per second for each resolution/QP
- CPU usage: % of single core per resolution/QP
- Memory usage: MB during active transmission
- Bitrate: measured Mbps at each quality setting

### Completion Criteria
- [ ] ON Studio builds and runs on all three platforms (Windows, Linux, macOS)
- [ ] Camera capture works on at least one device per platform
- [ ] Screen capture works on all platforms
- [ ] Audio capture works on all platforms
- [ ] Connect to peer Studio on LAN, transmit video + audio
- [ ] Receive and display incoming streams (up to 4 simultaneous)
- [ ] Encoder configuration changes take effect
- [ ] Source discovery shows mDNS-discovered peers
- [ ] Stream statistics displayed and accurate
- [ ] Benchmark results recorded for latency, CPU, memory, bitrate
- [ ] Tests: core functionality passing, long-duration stable

### Key Files (to be created)
- `apps/studio/` - application source code
- `apps/studio/main.cpp` - entry point
- `apps/studio/window.cpp` / `.h` - main window
- `apps/studio/camera.cpp` / `.h` - camera capture
- `apps/studio/screen.cpp` / `.h` - screen capture
- `apps/studio/audio.cpp` / `.h` - audio capture
- `apps/studio/encoder.cpp` / `.h` - encoder wrapper
- `apps/studio/subscriber.cpp` / `.h` - subscriber wrapper
- `apps/studio/ui/` - UI component sources
- `CMakeLists.txt` for studio app

---

## M5 — ON Discovery

### Scope
Implement ON Discovery - LAN source discovery and WAN connectivity.

### LAN: mDNS/DNS-SD
- mDNS browsing for ON services (_on._tcp local.)
- Service discovery: name, type, domain, TXT records
- TXT records contain: codec support, width, height, fps, bitrate, profile
- Automatic source discovery in UI
- One-click connect to discovered source
- No discovery servers required (pure mDNS)

### WAN: Rendezvous + ICE/STUN/TURN
- Rendezvous service for WAN peer discovery
- STUN server discovery for NAT traversal
- TURN relay configuration (optional, third-party or self-hosted)
- ICE candidate gathering (local, server reflexive, relay)
- Connection establishment via ICE Lite
- Fallback: direct UDP if NAT allows (UPnP/NAT-PMP)
- Secure sessions: DTLS-SRTP over established connection

### Implementation
- C++ mDNS resolver (or use Boost.Asio mDNS, or simple DNS-SD browse)
- ICE Lite implementation (minimal candidate gathering)
- STUN client (RFC 8489 minimal set)
- TURN client (RFC 8656, optional)
- DTLS-SRTP setup (using OpenSSL or mbedTLS)
- Connection state machine (disconnected → connecting → online → disconnected)

### Deliverables
- mDNS/DNS-SD browser component
- STUN client implementation
- ICE Lite candidate gathering
- TURN client (optional, configureable)
- DTLS-SRTP session setup
- Connection state machine
- Discovery UI integration (in ON Studio)
- Rendezvous service configuration
- Network diagnostics (probe STUN, test TURN)

### Tests
- Unit tests: mDNS service discovery returns expected services
- Unit tests: TXT record parsing (codec, resolution, fps, bitrate, profile)
- Unit tests: STUN candidate gathering (public STUN servers)
- Unit tests: ICE candidate pair selection
- Integration tests: discover ON Studio peer on same LAN
- Integration tests: connect to discovered peer (LAN direct UDP)
- Integration tests: STUN-mediated WAN connection (if public IPs available)
- Integration tests: TURN relay connectivity (if TURN server available)
- Integration tests: DTLS-SRTP session establishment
- Integration tests: reconnection after network change

### Documentation
- Discovery service configuration
- STUN/TURN server addresses
- NAT traversal troubleshooting guide

### Benchmarks
- Discovery time: mDNS browse latency (seconds to find peer)
- Connection time: STUN + ICE candidate gathering (ms)
- Connection success rate: LAN vs WAN percentages
- TURN relay throughput (Mbps via relay)
- DTLS handshake time (ms)

### Completion Criteria
- [ ] mDNS discovers ON services on LAN (same subnet)
- [ ] TXT records contain expected fields (codec, resolution, fps, bitrate, profile)
- [ ] Connect to discovered peer via direct UDP (LAN profile)
- [ ] STUN candidate gathering works (at least 1 public STUN server)
- [ ] ICE Lite connection establishment
- [ ] DTLS-SRTP session establishes securely
- [ ] WAN connection via ICE/STUN (if public IP available)
- [ ] TURN relay test (if TURN server configured)
- [ ] Reconnection after network change works
- [ ] Tests: discovery + connection passing

### Key Files (to be created)
- `servers/discovery.cpp` / `.h` - mDNS/DNS-SD browser
- `servers/stun.cpp` / `.h` - STUN client
- `servers/ice.cpp` / `.h` - ICE Lite implementation
- `servers/turn.cpp` / `.h` - TURN client (optional)
- `servers/dtls.cpp` / `.h` - DTLS-SRTP setup
- `CMakeLists.txt` for servers module

---

## M6 — ON Monitor

### Scope
Develop ON Monitor - professional multiview application.

### Features (from ON_SUITE_SPEC.md)
- 4, 9 and 16 source layouts
- Individual source statistics (FPS, resolution, bitrate, packet loss, jitter, latency estimates)
- Audio meters (peak/RMS per channel)
- Connection status per source (color-coded)
- Layout configuration (grid sizes, drag-and-drop repositioning)
- Save/load layout presets
- Export snapshots and statistics

### Implementation
- Multi-stream reception (up to 16 simultaneous)
- Per-stream statistics collection and display
- Layout engine: grid arrangements (2x2, 3x3, 4x4), splits
- Drag-and-drop source repositioning
- Layout preset save/load (JSON configuration)
- Audio mixing: combine all incoming audio to single output
- Per-source audio level meters
- Mute/solo per source
- Snapshot: save current layout as PNG
- Export statistics: per-source CSV/JSON

### UI Layout Modes
- 4-source: 2x2 grid
- 9-source: 3x3 grid
- 16-source: 4x4 grid
- Vertical split: 2 or 3 columns
- Horizontal split: 2 or 3 rows
- Picture-in-picture: one large, others small

### Deliverables
- ON Monitor application (Windows, Linux, macOS)
- Multi-stream reception (up to 16 simultaneous streams)
- Layout engine with all configured arrangements
- Drag-and-drop source repositioning
- Layout preset system (save/load JSON)
- Per-source statistics display (FPS, bitrate, loss, jitter, latency)
- Audio meters (peak/RMS, per source)
- Mixer control (mute/solo/balance)
- Snapshot functionality (PNG export)
- Statistics export (CSV/JSON)

### Tests
- Unit tests: layout engine calculates correct geometry
- Unit tests: source statistics accumulation correctness
- Unit tests: audio meter level computation
- Integration tests: receive 4 simultaneous streams, display in 2x2 grid
- Integration tests: receive 9 simultaneous streams, display in 3x3 grid
- Integration tests: receive 16 simultaneous streams, display in 4x4 grid
- Integration tests: drag-and-drop source repositioning saves layout
- Integration tests: layout preset load/restore
- Integration tests: audio mix down produces valid output
- Integration tests: snapshot saves correct image
- Integration tests: export statistics CSV format correct

### Documentation
- User guide (ON Monitor operation)
- Layout configuration guide
- Statistics explanation guide

### Benchmarks
- Multistream performance: FPS per source as N increases (N=1,2,4,9,16)
- CPU usage: scaling with number of simultaneous streams
- Memory usage: growth with number of simultaneous streams
- Latency per stream: consistency across multiview
- Audio sync: all streams synchronized to global clock

### Completion Criteria
- [ ] ON Monitor builds and runs on all three platforms
- [ ] Receive 4 simultaneous streams, display in 2x2 grid
- [ ] Receive 9 simultaneous streams, display in 3x3 grid
- [ ] Receive 16 simultaneous streams, display in 4x4 grid
- [ ] Per-source statistics displayed and accurate for each stream
- [ ] Audio meters visible and responsive to audio levels
- [ ] Layout presets save and load correctly
- [ ] Snapshot functionality works (PNG export)
- [ ] Export statistics in correct CSV/JSON format
- [ ] Benchmark results recorded for multistream performance
- [ ] Tests: all multistream integration tests passing

### Key Files (to be created)
- `apps/monitor/` - application source code
- `apps/monitor/main.cpp` - entry point
- `apps/monitor/window.cpp` / `.h` - main window
- `apps/monitor/layouts.cpp` / `.h` - layout engine
- `apps/monitor/streams.cpp` / `.h` - multi-stream management
- `apps/monitor/audio.cpp` / `.h` - audio mixer
- `apps/monitor/ui/` - UI component sources
- `CMakeLists.txt` for monitor app

---

## M7 — ON Mobile

### Scope
Develop ON Mobile - native Android application using Kotlin/JNI API.

### Implementation
- Android Studio project with Kotlin
- JNI bridge to native C++ ON SDK
- Camera2 API (front and rear cameras)
- Screen capture (where Android permits, API 33+)
- AudioRecord/AudioTrack for audio I/O
- OKHTTP or similar for HTTP-based signaling
- mDNS library for Android (JmDNS or similar)
- SQLite for local configuration storage
- SharedPreferences for simple settings

### Screen Features
- Front camera toggle
- Rear camera toggle
- Resolution selection (720p, 1080p, 4K where available)
- Flash toggle (rear only)
- Focus/tap-to-expose
- Multiview: up to 4 simultaneous incoming streams
- Per-stream resolution and FPS selection
- Bitrate limit setting
- Hardware encoding/decoding detection (MediaCodec)

### Bottom Tab Bar
- Home: camera/transmission controls
- Streams: connected sources list, connect new
- Settings: codec, quality, bitrate, audio, reconnection

### Deliverables
- Android Studio project (ON Mobile app)
- Kotlin SDK wrapper (from ON_SDK_SPEC.md JNI bindings)
- Camera2 integration (front + rear)
- Screen capture integration (where permitted)
- Audio I/O (Record + Play)
- mDNS discovery on LAN
- Stream connection and management
- Multiview up to 4 simultaneous
- Hardware acceleration detection (MediaCodec)
- Connection status UI
- Reconnection logic
- Background operation support (foreground service)

### Tests
- Unit tests: SDK wrapper JNI calls return expected values
- Unit tests: camera2 open/close/frame capture cycle
- Unit tests: mDNS discovery returns expected services
- Integration tests: camera → encode → transmit → receive → display on same app
- Integration tests: connect to peer Studio on LAN
- Integration tests: multiview up to 4 simultaneous streams
- Integration tests: resolution/FPS selection takes effect
- Integration tests: bitrate limit applied correctly
- Integration tests: reconnection after app background/foreground
- Integration tests: hardware encoding/decoding detection

### Documentation
- User guide (ON Mobile operation)
- Installation guide (Android studio project)
- API reference (Kotlin functions and classes)

### Benchmarks
- Glass-to-glass latency: Android → Windows LAN
- Encode latency: camera → MediaCodec encode time
- Decode latency: MediaCodec decode → display
- CPU usage: % during active transmission
- Memory usage: MB during active transmission
- Battery impact: during 30 min continuous transmission

### Completion Criteria
- [ ] ON Mobile builds and runs on Android emulator (ARM64)
- [ ] Camera2: front camera captures and displays
- [ ] Camera2: rear camera captures and displays
- [ ] Switch between front/rear camera works
- [ ] mDNS discovers ON Studio peers on same LAN
- [ ] Connect to discovered Studio peer
- [ ] Transmit camera video + audio from Android to Studio
- [ ] Receive and display incoming Studio stream
- [ ] Multiview: up to 4 simultaneous incoming streams
- [ ] Resolution/FPS selection takes effect
- [ ] Bitrate limit applied and visible
- [ ] Hardware encoding/decoding detected and used when available
- [ ] Reconnection after background/foreground works
- [ ] Tests: core mobile functionality passing

### Key Files (to be created)
- `apps/mobile/` - Android Studio project
- `apps/mobile/app/src/main/kotlin/com/freebuff/onmobile/MainActivity.kt`
- `apps/mobile/app/src/main/kotlin/com/freebuff/onmobile/SdkWrapper.kt`
- `apps/mobile/app/src/main/kotlin/com/freebuff/onmobile/CameraView.kt`
- `apps/mobile/app/src/main/kotlin/com/freebuff/onmobile/StreamManager.kt`
- `apps/mobile/app/src/main/kotlin/com/freebuff/onmobile/Discovery.kt`
- `apps/mobile/app/src/main/res/layout/` - UI layouts
- `jni/` - C++ native library sources
- `AndroidManifest.xml`
- `build.gradle`

---

## M8 — ON Recorder

### Scope
Develop ON Recorder - multichannel professional recording system.

### Features (from ON_SUITE_SPEC.md)
- Six or more simultaneous inputs
- Independent recording per source
- Audio recording per source
- Timestamp synchronization
- Configurable codecs per input
- Configurable quality per input
- Automatic file segmentation
- Disk monitoring
- Recovery after interruption
- Recording status and statistics

### Input Configuration
- Up to 16 simultaneous inputs (configurable minimum 6)
- Each input: source selection (camera, screen, audio)
- Each input: codec selection (H.264, HEVC, AV1, ONC)
- Each input: quality setting (QP 10-51 or CRF)
- Each input: bitrate target (Mbps)
- Each input: audio recording (selectable tracks)

### File Management
- Filename format: `sourceName_YYYYMMDD_HHMMSS.ts` (or .mp4/.mkv)
- Segment duration: configurable (10 min, 30 min, 1 hr default)
- Segment overlap: last 2 seconds continuity between segments
- New file auto-created when segment limit reached
- Old segments preserved during recording
- Export: all recorded files as ZIP or individual

### Synchronization
- Global clock synchronized across all recording inputs
- Per-source timestamp offset correction
- File-level timecode metadata (LTC or metadata track)
- Recovery after interruption: re-sync on restart

### Deliverables
- ON Recorder application (Windows, Linux)
- Multi-input configuration UI (6+ simultaneous sources)
- Per-input codec/quality/bitrate selection
- Recording start/stop per source or all simultaneously
- File management (segmentation, naming, export)
- Disk space monitoring and warnings
- Recovery after interruption logic
- Statistics and status display

### Tests
- Unit tests: recorder start/stop per input
- Unit tests: file naming convention correctness
- Unit tests: segment duration configuration
- Unit tests: disk space monitoring threshold logic
- Integration tests: record 6 simultaneous inputs, verify files created
- Integration tests: independent codec per input works
- Integration tests: timestamp sync across inputs
- Integration tests: recovery after simulated crash
- Integration tests: file export (ZIP or individual)
- Integration tests: 30 min continuous recording, verify all files

### Documentation
- User guide (ON Recorder operation)
- File management guide
- Synchronization explaination

### Benchmarks
- Multichannel recording: FPS per input as N increases (N=1,2,6,10,16)
- Disk I/O: MB/s write speed during multichannel recording
- CPU usage: % during N simultaneous recordings
- Memory usage: MB growth with N inputs
- Sync error rate: timestamp drift across inputs over time
- Recovery success rate: after simulated interruption

### Completion Criteria
- [ ] ON Recorder builds and runs on Windows and Linux
- [ ] Configure 6+ simultaneous inputs per source type
- [ ] Each input records independently to separate file
- [ ] Files named with correct convention (sourceName_YYYYMMDD_HHMMSS.ts)
- [ ] Automatic segmentation after configured duration
- [ ] Disk space warnings at 20% and 10% free
- [ ] Recovery after interruption works (recording resumes)
- [ ] Timestamp sync across inputs within ±1 frame
- [ ] Statistics displayed (duration, file size, frame count per input)
- [ ] Benchmark results recorded for multichannel performance
- [ ] Tests: all recording integration tests passing

### Key Files (to be created)
- `apps/recorder/` - application source code
- `apps/recorder/main.cpp` - entry point
- `apps/recorder/window.cpp` / `.h` - main window
- `apps/recorder/inputs.cpp` / `.h` - input management
- `apps/recorder/recording.cpp` / `.h` - recording engine
- `apps/recorder/files.cpp` / `.h` - file management/segmentation
- `apps/recorder/ui/` - UI component sources
- `CMakeLists.txt` for recorder app

---

## M9 — ON Router

### Scope
Develop ON Router - IP audiovisual routing application.

### Features (from ON_SUITE_SPEC.md)
- Source selection (browse available ON sources)
- Destination selection (where to route)
- One-to-many distribution (same source to multiple recipients)
- Routing groups (Studio A, Studio B, All Rooms)
- Live source switching (with transition effects)
- Bandwidth management (total per-route caps)
- Source priority (1-7, affects bitrate allocation)
- Connection status per route

### Implementation
- Source browser (mDNS discovery, search, favorites)
- Destination configuration (output selection per route)
- One-to-many: single source → multiple simultaneous subscribers
- Heterogeneous recipients: different codecs/qualities per recipient
- Routing groups: membership management, group-level controls
- Live switching: preview mode, transition effects (cut, fade)
- Bandwidth: total limit, per-source caps, priority scheduling
- Priority: 1-7 scale, affects bitrate and drop order

### Deliverables
- ON Router application (Windows, Linux, macOS)
- Source browsing and selection UI
- Destination configuration UI
- One-to-many distribution engine
- Routing groups management UI
- Live source switching with transitions
- Bandwidth management controls
- Priority configuration (1-7 scale)
- Connection status per route display

### Tests
- Unit tests: router source/destination selection logic
- Unit tests: one-to-many stream distribution correctness
- Unit tests: routing group membership management
- Unit tests: priority-based bitrate allocation
- Integration tests: single source → 2 simultaneous recipients
- Integration tests: single source → 4 simultaneous recipients
- Integration tests: live source switch with transition effect
- Integration tests: bandwidth limit enforcement
- Integration tests: priority affects bitrate allocation
- Integration tests: heterogeneous recipients (different codecs)

### Documentation
- User guide (ON Router operation)
- Routing group configuration guide
- Bandwidth management guide

### Benchmarks
- One-to-many: FPS quality as recipient count increases (1, 2, 4, 8)
- Bandwidth: total throughput as recipient count increases
- Priority: bitrate difference between priority 7 vs priority 1
- Switch latency: time to switch source + transition complete
- CPU usage: % during routing with N recipients

### Completion Criteria
- [ ] ON Router builds and runs on all three platforms
- [ ] Browse and select ON sources from network
- [ ] Configure one-to-many distribution (1 source → N recipients)
- [ ] Live source switching with transition effect (cut/fade)
- [ ] Bandwidth limit enforced across all routes
- [ ] Priority 7 source gets higher bitrate than priority 1
- [ ] Routing groups: create, add members, remove members
- [ ] Heterogeneous recipients: different codecs/qualities work
- [ ] Connection status per route displayed and accurate
- [ ] Benchmark results recorded
- [ ] Tests: all router integration tests passing

### Key Files (to be created)
- `apps/router/` - application source code
- `apps/router/main.cpp` - entry point
- `apps/router/window.cpp` / `.h` - main window
- `apps/router/sources.cpp` / `.h` - source browsing
- `apps/router/destinations.cpp` / `.h` - destination config
- `apps/router/routes.cpp` / `.h` - routing engine
- `apps/router/groups.cpp` / `.h` - routing groups
- `apps/router/ui/` - UI component sources
- `CMakeLists.txt` for router app

---

## M10 — ON Control

### Scope
Develop ON Control - centralized management application.

### Features (from ON_SUITE_SPEC.md)
- Device discovery (mDNS/DNS-SD browse all ON devices)
- Source management (add/remove from central registry)
- Remote configuration (encode/decode settings per device)
- Profile management (named profiles, share between users)
- Connection management (overview, kill sessions)
- Monitoring (real-time view of all active streams)
- Session control (start/stop across all devices)

### Implementation
- Device browser (mDNS, list all ON devices on network)
- Source registry: central database of all configured sources
- Remote config: connect to any device, modify its settings
- Profile system: named profiles with codec/bitrate/quality/GOP/priority
- Profile sharing: between devices/users, version history
- Connection overview: all connected devices, status per device
- Kill connection: terminate remote session cleanly
- Real-time monitoring: view all active streams simultaneously
- Session start/stop: synchronize across all devices

### Deliverables
- ON Control application (Windows, Linux, macOS)
- Device discovery and browsing UI
- Source management interface (add/remove/edit/rename)
- Remote configuration panel (connect → configure → disconnect)
- Profile management (create/ edit/ delete/ share profiles)
- Connection overview (all devices, status, statistics)
- Monitoring view (all active streams, per-device stats)
- Session control (global start/stop)
- Audit log (operation history, configuration changes)

### Tests
- Unit tests: device discovery returns expected devices
- Unit tests: source management add/remove/edit correctness
- Unit tests: profile create/ edit/ delete/ share correctness
- Unit tests: connection overview accuracy
- Integration tests: discover ON devices on LAN
- Integration tests: remote configuration changes apply to peer device
- Integration tests: profile apply to source takes effect
- Integration tests: global session start/stop across devices
- Integration tests: audit log records operations correctly
- Integration tests: monitoring view shows all active streams

### Documentation
- User guide (ON Control operation)
- Profile management guide
- Audit log explanation

### Benchmarks
- Device discovery time (mDNS browse latency)
- Remote configuration apply time (time to take effect)
- Session start/stop time (across multiple devices)
- Monitoring CPU usage: % with N active devices
- Memory usage: MB with N devices tracked

### Completion Criteria
- [ ] ON Control builds and runs on all three platforms
- [ ] mDNS discovers all ON devices on LAN
- [ ] Source management: add, edit, remove, rename sources
- [ ] Remote configuration: connect → modify settings → disconnect works
- [ ] Profile: create, edit, delete, share between devices
- [ ] Connection overview: all devices listed with status
- [ ] Monitoring: view all active streams simultaneously
- [ ] Session start/stop: synchronize across devices
- [ ] Audit log: operations recorded with timestamps
- [ ] Benchmark results recorded
- [ ] Tests: all control integration tests passing

### Key Files (to be created)
- `apps/control/` - application source code
- `apps/control/main.cpp` - entry point
- `apps/control/window.cpp` / `.h` - main window
- `apps/control/device.cpp` / `.h` - device discovery
- `apps/control/sources.cpp` / `.h` - source management
- `apps/control/profiles.cpp` / `.h` - profile management
- `apps/control/monitoring.cpp` / `.h` - monitoring view
- `apps/control/session.cpp` / `.h` - session control
- `apps/control/audit.cpp` / `.h` - audit logging
- `apps/control/ui/` - UI component sources
- `CMakeLists.txt` for control app

---

## M11 — ON Bridge and Integrations

### Scope
Create integration projects for professional audiovisual software:
- OBS Studio source and output plugins
- vMix input/output integration
- Resolume input/output integration
- FFmpeg adapters
- NDI interoperability adapter
- SRT interoperability adapter

### Implementation Strategy
- First stabilize SDK and prove interoperability through standalone examples
- Then implement integrations one at a time
- Each integration: minimal viable plugin that sends/receives ON streams
- Focus on: seamless interoperability, not feature completeness initially

### Integration Priorities
1. **FFmpeg adapter** - highest priority (foundation for others)
   - ONC encoder plugin for ffmpeg
   - ONC decoder plugin for ffmpeg
   - H.264/AV1 wrapper for ONC compatibility
   - Use as bridge to vMix, Resolume, NDI

2. **OBS Studio plugin** - second priority
   - ONC source plugin (encode ONC from OBS scene)
   - ONC output plugin (decode ONC to OBS render target)
   - H.264/HEVC/AV1 passthrough options
   - Settings dialog: codec, quality, bitrate, GOP

3. **vMix integration** - third priority
   - ONC input plugin (receive ONC stream in vMix)
   - ONC output plugin (send ONC from vMix source)
   - Protocol: UDP-based ON protocol integration

4. **Resolume integration** - fourth priority
   - Similar pattern to vMix
   - Resolume-specific API mappings

5. **NDI interoperability** - fifth priority
   - N→HX3 or N→HX4 integration
   - Convert ON ↔ NDI streams
   - Quality and latency bridging

6. **SRT interoperability** - sixth priority
   - SRT → ON and ON → SRT gateway
   - Secure reliable transport integration
   - Use where low-latency SRT is preferred over raw UDP

### Deliverables (per integration)
- Plugin/application integration code
- Configuration UI within host application
- Send: host app source → ON network
- Receive: ON network → host app render
- Test report: integration verification

### Tests
- Unit tests: plugin loads and initializes in host application
- Unit tests: send test frame from host → receive on peer
- Unit tests: receive test frame from peer → render in host
- Integration tests: OBS → ON → Studio receiver
- Integration tests: vMix → ON → Monitor receiver
- Integration tests: FFmpeg ONC encode/decode round-trip
- Integration tests: NDI ↔ ON conversion
- Integration tests: SRT ↔ ON conversion

### Documentation
- Integration guide for each host application
- Plugin API reference
- Configuration parameters

### Benchmarks
- Integration overhead: fps loss when plugin active
- Latency: additional hop through host application
- Quality: PSNR/SSIM after encode→host→decode chain
- CPU impact: % additional usage in host application

### Completion Criteria (per integration)
- [ ] Plugin loads in host application without crashes
- [ ] Source sends ON stream from host application
- [ ] Receiver displays sent stream correctly
- [ ] Configuration UI works within host application
- [ ] Test report documented with results

### Key Files (to be created, per integration)
- Integration source code (varies by host application)
- Plugin/configuration files
- Test reports and verification results

---

## M12 — WAN Infrastructure and Security

### Scope
Implement WAN infrastructure and security features for reliable Internet connectivity.

### Features
- ICE/STUN/TURN for NAT traversal (already scoped in M5, now hardened)
- DTLS-SRTP for encryption and authentication (already scoped, now production-ready)
- Session resumption and session tickets
- Automatic reconnection with exponential backoff
- Connection quality-based adaptation (bitrate downshift)
- Secure session establishment (certificate validation)
- Replay protection (sequence numbers + timestamps)
- Key rotation during long sessions

### ICE Lite Hardening
- Complete candidate gathering (host, srflx, relay)
- Candidate pair selection (best RTT)
- ICE connection state machine (new → checking → connected → failed → disconnected)
- Fallback when no candidates succeed

### DTLS-SRTP Production
- Certificate generation or CA-signed certificates
- TLS 1.3 or 1.2 handshake
- SRTP cipher suite selection (AES-256-GCM, ChaCha20-Poly1305)
- Key derivation from TLS master secret
- Session resumption via tickets

### Adaptive Bitrate
- Monitor network conditions (RTT, loss, jitter)
- Downshift quality when degradation detected
- Upshift when conditions improve (gradual, avoid oscillation)
- Configurable thresholds (loss % trigger, RTT threshold, jitter threshold)

### Exponential Reconnection Backoff
- Initial retry: 1 second
- Maximum retry: 60 seconds
- Backoff factor: 2× per retry
- Maximum retries: 10 (then user alert)
- User-configurable backoff settings

### Deliverables
- Hardened ICE Lite implementation
- DTLS-SRTP session establishment (production-grade)
- Adaptive bitrate control algorithm
- Exponential reconnection backoff logic
- Secure session establishment flow
- Key rotation during long sessions
- Connection quality monitoring API

### Tests
- Unit tests: ICE candidate gathering (all types)
- Unit tests: ICE pair selection (best RTT chosen)
- Unit tests: ICE connection state machine transitions
- Unit tests: DTLS handshake success/failure conditions
- Unit tests: SRTP encryption/decryption with validated certs
- Unit tests: adaptive bitrate downshift trigger conditions
- Unit tests: adaptive bitrate upshift conditions
- Integration tests: WAN connection via STUN (public IPs)
- Integration tests: TURN relay connectivity (if server available)
- Integration tests: DTLS-SRTP session establishment (loopback)
- Integration tests: reconnection after network loss (simulated)
- Integration tests: adaptive bitrate downshift and upshift
- Long-duration test: 2-hour session with key rotation

### Documentation
- Security configuration guide
- STUN/TURN server addresses
- NAT traversal troubleshooting
- Certificate requirements guide

### Benchmarks
- WAN connection success rate (percentage of attempts)
- ICE candidate count per network type
- DTLS handshake time (ms)
- Reconnection time with backoff (seconds)
- Adaptive bitrate downshift/upshift frequency
- Key rotation overhead (ms per rotation)

### Completion Criteria
- [ ] ICE Lite candidate gathering completes (all types)
- [ ] ICE connection state machine works (all states)
- [ ] DTLS-SRTP session establishes with validated certificates
- [ ] Adaptive bitrate downshift triggers on network degradation
- [ ] Adaptive bitrate upshift triggers on recovery
- [ ] Exponential reconnection backoff logic correct
- [ ] Key rotation during long sessions works
- [ ] TURN relay test (if server configured)
- [ ] Long-duration stability test (2 hours continuous WAN)
- [ ] Benchmark results recorded for all above
- [ ] Tests: all WAN infrastructure tests passing

### Key Files (to be created)
- `servers/ice_hardened.cpp` / `.h` - hardened ICE Lite
- `servers/dtls_srtp.cpp` / `.h` - DTLS-SRTP production
- `servers/adaptive_br.cpp` / `.h` - adaptive bitrate logic
- `servers/reconnect.cpp` / `.h` - exponential backoff
- `CMakeLists.txt` for WAN infrastructure module

---

## M13 — ON Diagnostics

### Scope
Develop ON Diagnostics - professional network and codec testing.

### Features (from ON_SUITE_SPEC.md)
- Bandwidth testing (upload/download)
- Packet loss testing
- Jitter measurement
- RTT measurement
- Latency analysis (glass-to-glass separate from network)
- Codec benchmarks
- Multistream stress testing
- Exportable reports

### Bandwidth Testing
- Upload test: transmit known data size, measure throughput
- Download test: receive known data size, measure throughput
- Configurable duration: 10s, 30s, 60s, 5min
- Results: avg throughput, peak, minimum, samples per second
- Graph: throughput over time during test

### Packet Loss Testing
- Transmit known pattern of frames with increasing loss rates
- Measure received loss rate vs. sent
- Test FEC recovery effectiveness
- NACK/retransmission effectiveness
- Results: loss % with/without FEC, with/without NACK
- Configurable loss rates: 0%, 5%, 10%, 20%, 30%

### Jitter Measurement
- Send sequence of frames with constant inter-send time
- Measure arrival time variance
- Report: mean deviation, max deviation, p90, p95, p99
- Configurable jitter amplitude: 0ms, 5ms, 10ms, 20ms, 50ms

### RTT Measurement
- Exchange SESSION_INIT/HEARTBEAT packets
- Measure round-trip time per exchange
- Smoothed RTT, RTT variance
- Configurable count: 10, 100, 1000 exchanges
- Graph: RTT over time

### Latency Analysis
- Glass-to-glass latency: capture → display (target LAN 20-50 ms)
- Network transport latency: send timestamp → receive timestamp
- Codec encode latency: measure separately
- Codec decode latency: measure separately
- Three separate measurement paths documented and isolated

### Codec Benchmarks
- Same test sequences as M3 benchmark protocol
- Measure: bitrate, PSNR, SSIM, VMAF, encode time, decode time
- CPU %, GPU %, memory consumption
- Compare: H.264, HEVC, AV1, ONC (various stages)
- Configurable test sequences, resolutions, frame rates

### Multistream Stress Testing
- N simultaneous sources (N = 2, 4, 6, 10, 16)
- Each with independent codec, quality, bitrate
- Total bandwidth monitoring
- Resource usage scaling (CPU, memory, network)
- Failure modes: packet loss, jitter, congestion
- Exportable stress test report

### Exportable Reports
- All test results saveable: CSV, JSON, PDF
- Report includes: test parameters, results, graphs
- Comparative reports: multiple codecs/parameters side-by-side
- Save/load test configurations for repeatability

### Deliverables
- ON Diagnostics application (Windows, Linux, macOS)
- Bandwidth test component (upload/download)
- Packet loss test component
- Jitter measurement component
- RTT measurement component
- Latency analysis component (three paths)
- Codec benchmark component
- Multistream stress test component
- Report export (CSV, JSON, PDF formats)
- Test configuration save/load

### Tests
- Unit tests: bandwidth test computes correct throughput
- Unit tests: packet loss test measures known loss rate
- Unit tests: jitter measurement computes correct statistics
- Unit tests: RTT measurement accurate against reference
- Unit tests: latency analysis three paths isolate correctly
- Unit tests: codec benchmark produces expected metric ranges
- Integration tests: bandwidth test on LAN (measure known throughput)
- Integration tests: packet loss test with simulated loss (verify FEC/NACK)
- Integration tests: jitter measurement with known jitter amplitude
- Integration tests: RTT measurement consistency over 1000 exchanges
- Integration tests: latency analysis separates encode/transport/decode
- Integration tests: codec benchmark compares all four codecs
- Integration tests: multistream stress test scales as expected
- Integration tests: report export CSV/JSON format correct
- Long-duration test: 1 hour continuous diagnostics

### Documentation
- Diagnostics user guide
- Test methodology guide
- Report format specification

### Benchmarks
- Bandwidth: measured throughput vs. expected (Gbps Ethernet LAN)
- Packet loss: error rate vs. configured loss, FEC recovery %
- Jitter: measured deviation vs. configured amplitude
- RTT: average and variance over sample count
- Codec: PSNR/SSIM/VMAF at same QP across codecs
- Multistream: FPS scaling, CPU/memory growth, sync error rate
- Latency: three-path separation accuracy

### Completion Criteria
- [ ] ON Diagnostics builds and runs on all three platforms
- [ ] Bandwidth test: measure known throughput on LAN
- [ ] Packet loss test: measure configured loss rate, verify FEC recovery
- [ ] Jitter test: measure known jitter amplitude accurately
- [ ] RTT test: measure over 1000 exchanges, report average/variance
- [ ] Latency analysis: three paths isolate and measure correctly
- [ ] Codec benchmark: compare H.264, HEVC, AV1, ONC at same QP
- [ ] Multistream stress test: N=2,4,6,10,16 sources stability
- [ ] Report export: CSV, JSON formats correct, PDF generates
- [ ] Test configuration: save and load repeatable configurations
- [ ] Long-duration test: 1 hour continuous diagnostics stable
- [ ] Tests: all diagnostics integration tests passing

### Key Files (to be created)
- `apps/diagnostics/` - application source code
- `apps/diagnostics/main.cpp` - entry point
- `apps/diagnostics/bandwidth.cpp` / `.h` - bandwidth test
- `apps/diagnostics/packet_loss.cpp` / `.h` - packet loss test
- `apps/diagnostics/jitter.cpp` / `.h` - jitter measurement
- `apps/diagnostics/rtt.cpp` / `.h` - RTT measurement
- `apps/diagnostics/latency.cpp` / `.h` - latency analysis
- `apps/diagnostics/codec_bench.cpp` / `.h` - codec benchmarks
- `apps/diagnostics/stress.cpp` / `.h` - multistream stress test
- `apps/diagnostics/report.cpp` / `.h` - report export
- `apps/diagnostics/ui/` - UI component sources
- `CMakeLists.txt` for diagnostics app

---

## M14 — Release Candidate and Public SDK

### Scope
Finalize release candidate, stabilize SDK, prepare public release.

### Activities
- Freeze API changes (C API stable, no breaking changes)
- Final bug fixes across all modules
- Performance optimization across all components
- Comprehensive test suite execution and fixes
- Documentation finalization (all docs, examples, API refs)
- Benchmark suite finalization (all recorded, compared)
- Release candidate build (tag v0.1.0-rc1)
- Public SDK packaging (binaries, headers, examples)
- Socialize: invite test users, gather feedback
- Prepare M15 (if continued) or conclude M14

### Release Candidate Criteria
- All prior milestones complete (M0-M13)
- All automated tests passing (unit + integration + benchmarks)
- All specification documents finalized and published
- ON Studio, ON Monitor, ON Mobile build and run on all platforms
- ON Core transport verified LAN + WAN
- ONC Stage A encoder/decoder verified deterministic
- All integration points tested (at least FFmpeg adapter)
- Benchmark results documented for all target scenarios
- No critical blockers (crashes, data corruption, security issues)

### Public SDK Packaging
- `libon_sdk.a` (static library)
- `libon_sdk.so` (shared library, Linux)
- `on_sdk.dll` (Windows)
- `libon_sdk.dylib` (macOS)
- `libon_sdk.so` (Android ARM64)
- `include/on_sdk.h` (C API header)
- `include/on_sdk_cpp.hpp` (C++ wrapper)
- Examples for all languages (C, C#, Python, Kotlin)
- Doxygen-generated API documentation
- Version: 0.1.0

### Completion Criteria
- [ ] All milestones M0-M13 complete with documented results
- [ ] All automated tests passing (full suite)
- [ ] API stable: no breaking changes in C API
- [ ] All specification documents finalized
- [ ] ON Studio: build + run on Windows, Linux, macOS ✅
- [ ] ON Mobile: build + run on Android emulator ✅
- [ ] ON Core: LAN + WAN transport verified ✅
- [ ] ONC Stage A: deterministic encode+decode ✅
- [ ] All benchmark results documented for target scenarios ✅
- [ ] No critical blockers remaining
- [ ] Release candidate tagged: v0.1.0-rc1
- [ ] Public SDK packaged and distributed
- [ ] Feedback gathered from test users

### Key Activities (final 2 weeks)
- Final integration testing across all applications
- Performance optimization and bottleneck removal
- Security review and penetration testing (basic)
- User acceptance testing with external reviewers
- Final bug sweep (all open issues resolved or deferred)
- Release notes documentation
- SDK packaging and upload to distribution channel
- Announcement and public preview preparation

## Cross-Milestone Dependencies

| Dependent | Required From | Description |
|-----------|--------------|-------------|
| M2 | M0 | Specification documents before implementation |
| M3 | M2 | Codec API before ONC implementation |
| M4 | M1 + M3 | Core transport + codec API before Studio |
| M5 | M1 | Core transport before discovery |
| M6 | M1 + M4 | Core + Monitor before Monitor (self-use) |
| M7 | M5 | Discovery before Mobile connect |
| M8 | M1 + M4 + M6 | Core + Studio + Monitor before Recorder |
| M9 | M1 + M4 + M7 | Core + Studio + Mobile before Router |
| M10 | M1 + M4 + M7 + M8 | Core + all prior apps before Control |
| M11 | M2 + M4 + M7 + M9 | Codec API + apps before integrations |
| M12 | M1 + M5 | Core + discovery before WAN hardening |
| M13 | M1 + M2 + M4 + M7 + M9 + M12 | Full foundation before diagnostics |

## Milestone Success Metrics

Each milestone must have:
- ✅ Defined scope (documented in this plan)
- ✅ Implementation (code complete and building)
- ✅ Automated tests (unit + integration passing)
- ✅ Documentation (all spec docs updated)
- ✅ Demonstrable executable (build + run on target platforms)
- ✅ Benchmark results where applicable (recorded and analyzed)
- ✅ Completion report (this section filled for each milestone)
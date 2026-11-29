# ON (Over-Network) Repository - Agent Guidelines

## Repository Structure
```
/docs          - Design documents, specifications, architecture
/core          - Core transport engine (C++20, CMake)
/codec         - Codec layer (ONC + abstraction backends)
/audio         - Audio engine implementation
/sdk           - SDK bindings (C, C#, Python, Kotlin/JNI)
/apps          - Application suite (ON Studio, ON Mobile, etc.)
/integrations  - Professional integrations (OBS, vMix, Resolume, FFmpeg, NDI, SRT)
/servers       - Discovery and rendezvous servers
/tools         - Build tools, test utilities, benchmarks
/tests         - Unit, integration, and conformance tests
```

## Build System
- CMake 3.20+ for C++ core
- C++20 standard
- All core modules: `ON_CORE=ON`, `ON_CODEC=ON`, `ON_AUDIO=ON`
- Optional: `ON_APPS=ON`, `ON_INTEGRATIONS=ON`
- Out-of-source builds recommended: `mkdir build && cd build && cmake .. && make -j$(nproc)`

## Development Workflow
1. Feature branches from `main`
2. Pull requests required for all changes
3. No force-push on main
4. Changelog entries for visible user-visible changes
5. Architecture Decision Records (ADR) in `docs/adr/`

## Code Rules
- C API stable across versions - never break binary compatibility
- Modular interfaces with dependency injection
- All network operations asynchronous (no blocking calls)
- Bounded queues only - never unbounded
- Deterministic latency and resource usage
- No custom cryptography - use established protocols (TLS, SRTP, etc.)
- Document every wire-format change
- Maintain backwards compatibility within released protocol versions

## Dependencies and Licenses

### Core Dependencies (None for core module)
- ON core C++20 implementation has no external dependencies
- Standard library only (STL, algorithm, vector, string, map, etc.)
- No third-party libraries in core transport module
- CMake-only build system, no autotools or premake

### Codec Dependencies
- **H.264 backend**: may link against libx264 (AVC patent pool may require licensing)
- **HEVC backend**: may link against libx265 (HEVC patent pool requires licensing)
- **AV1 backend**: links against libaom (AV1 Open Patent Non-Assertion → royalty-free)
- **ONC Stage A**: pure C++20, no external dependencies
- **JPEG backend**: may link against libjpeg (typically no patent issues)

### SDK Dependencies
- Zero runtime dependencies for C API
- Optional: Doxygen for documentation generation
- C# bindings: .NET runtime (optional)
- Python bindings: Python 3.8+ (runtime)
- Kotlin/JNI: Android NDK (build-time only)

### Audio Dependencies
- **Opus**: may link against libopus (BSD-style license, no patent issues)
- **PCM**: no external dependencies, native C++ types only

### License Policy
- **ONC (ON Codec)**: proprietary, closed source
  - Free use for ON ecosystem participants
  - Separate license required for external use
  - No GPL or incompatible licenses
  - Patent policy: declare any essential patents within 90 days of release
- **H.264/AVC**: AVC patent pool may require licensing for commercial use
- **HEVC**: HEVC patent pool requires licensing for commercial products
- **AV1**: Royalty-free, Open Patent Non-Assertion commitment
- **JPEG**: Public domain / widely licensed, no restrictions
- **All third-party code**: must comply with ON project's proprietary license

### Dependency Management
- All dependencies documented in `docs/DEPENDENCIES.md` (created when dependencies are actually added)
- No transitive dependencies in core modules
- Optional dependencies behind CMake `FIND_PACKAGE` or `option()` gates
- Version pinning: all external versions documented in `cmake/` or `version.txt`
- No surprise updates: version bumps require explicit approval and changelog entry

## Technical Risks and Complexity Estimation

### High-Risk Areas (Requires Extra Review)
1. **ONC Codec Development** (Complexity: HIGH)
   - Experimental proprietary codec from scratch
   - Stage A (intra-frame only) is well-understood risk
   - Stages B-F add temporal prediction, motion compensation, parallel processing
   - Each stage increases complexity exponentially
   - Risk: never claim ONC superior without reproducible benchmarks
   - Mitigation: strict benchmark protocol, independent verification, documented bitstream

2. **Low-Latency UDP Transport** (Complexity: MEDIUM-HIGH)
   - Hybrid LAN/WAN profile design with different congestion behaviors
   - NACK + selective retransmission timing is delicate (too aggressive → congestion collapse, too gentle → high latency)
   - FEC parity ratio tuning is content-dependent
   - Risk: poorly tuned congestion control degrades all traffic
   - Mitigation: Reno-inspired pacing, bounded retransmission attempts (max 3), per-scene FEC ratio adjustment

3. **ICE/STUN/TURN WAN Connectivity** (Complexity: MEDIUM)
   - ICE Lite candidate gathering across NAT types (full cone, restricted, symmetric)
   - TURN relay may be single point of failure / bandwidth bottleneck
   - DTLS-SRTP certificate management in production deployment
   - Risk: WAN connections fail silently, user sees "connecting" indefinitely
   - Mitigation: comprehensive ICE candidate types, TURN fallback, clear error messages, STUN server diversity

4. **Multi-Stream Resource Scaling** (Complexity: MEDIUM)
   - 6+ simultaneous inputs with independent codec/quality/bitrate
   - CPU and memory scale superlinearly with N sources
   - A/V sync across independent streams is non-trivial
   - Risk: resource exhaustion (CPU > 95%, Memory > 80%) causes frame drops or crashes
   - Mitigation: bounded frame queues (max 30 per source), adaptive bitrate downshift, memory caps, perf benchmarks at each N value

5. **Cross-Platform Consistency** (Complexity: MEDIUM)
   - Windows, Linux, macOS identical API behavior
   - Different native APIs: MediaSession (Windows), ALSA/PulseAudio (Linux), AudioToolbox (macOS)
   - JNI bridging for Android adds another platform variable
   - Risk: platform-specific bugs, different latency characteristics, incompatible build configurations
   - Mitigation: CI testing on all three platforms, abstract native API layer, #ifdef minimalism

### Medium-Risk Areas
6. **mDNS/DNS-SD Discovery** (Complexity: LOW-MEDIUM)
   - Pure LAN protocol, no WAN multicast standardization
   - TXT record parsing must be robust against malformed data
   - Risk: discovery fails on certain subnet/router configurations
   - Mitigation: fallback to manual IP/port entry in UI

7. **Packet Corruption / Bitstream Resilience** (Complexity: MEDIUM)
   - Real networks have bit flips, truncated packets, out-of-order delivery
   - Decoder must never crash on corrupt input
   - Risk: corrupt bitstream causes segfault or silent video corruption
   - Mitigation: input validation at every decode entry point, error concealment (repeat last frame), exhaustive unit tests

8. **Audio/Video Synchronization** (Complexity: MEDIUM)
   - Different clock domains (camera, screen capture, microphone, network timestamps)
   - Drift correction over long sessions must be stable (no oscillation)
   - Risk: A/V desync becomes noticeable after >30 seconds of transmission
   - Mitigation: drift correction algorithm (exponential moving average), max drift rate limit (0.1%), A/V sync statistics display

9. **Reconnection and Resume** (Complexity: MEDIUM)
   - Network changes (Wi-Fi switch, interface down/up) must not lose session
   - Session state must persist across brief disconnections (2-second heartbeat miss threshold)
   - Risk: session teardown on transient network blips, user must reconnect manually
   - Mitigation: exponential backoff reconnection (1s → 30s max), 30-second session timeout (not 2s), UI reconnect button

10. **Long-Duration Stability** (Complexity: MEDIUM-HIGH)
    - 2-hour continuous transmission without memory leaks, drift accumulation, corruption
    - Valgrind/ASan sanitized builds required for certification
    - Risk: gradual degradation (memory leak ~1MB/hr, clock drift ~1s/hr) makes long sessions unusable
    - Mitigation: memory sanitizer in CI, drift reset on keyframe, periodic session restart option, 2-hour stability test milestone requirement

### Complexity Estimation Summary

| Metric | Estimate | Rationale |
|--------|----------|-----------|
| **Total LoC (C++20)** | ~150,000 | Core: 40K, Codec: 50K (all stages), SDK: 20K, Apps: 30K, Tests: 10K |
| **Core Modules** | 8 (transport, packet, session, lan/wan, codec abuf, stats, sync, multi) | Well-defined interfaces between each |
| **Codec Stages** | 6 (A through F) | Only A is implemented initially; 5 more as separate milestones |
| **Platforms** | 4 (Windows, Linux, macOS, Android) | Android adds JNI layer complexity |
| **Integration Points** | 6 (OBS, vMix, Resolume, FFmpeg, NDI, SRT) | Each is a separate integration milestone |
| **Concurrent Agents** | Max 2 per turn | Prevent core interface edits without coordination |
| **Test Scenarios** | 50+ (unit + integration + benchmarks + long-duration) | Comprehensive but not exhaustive initially |
| **Critical Path Duration** | M0-M14 ( ~14 months ) | One milestone per 3-4 weeks, parallel where safe |

### Risk Mitigation Principles
1. **Document everything**: wire-format changes, version bumps, API deprecations
2. **Test early, test often**: unit tests for every function, integration before milestone completion
3. **Never fake it**: real encoder/decoder, real transport, real statistics (no mocks)
4. **Backward compatibility within versions**: never break C ABI within 0.1.x minor releases
5. **Performance before features**: if feature choice jeopardizes latency, defer the feature
6. **Real benchmarks, not claims**: every performance number has test protocol and test machine documented
7. **Safety defaults**: bounded queues, max retransmission attempts, session timeout, resource caps

## Required Reads Before Starting Any Work
1. `docs/ON_PROTOCOL_SPEC.md` - Protocol specification (wire format, packet types, LAN/WAN profiles)
2. `docs/ON_CODEC_SPEC.md` - Codec specification (ONC bitstream, API, stage roadmap)
3. `docs/ONC_BITSTREAM_DRAFT.md` - ONC bitstream draft (included in ON_CODEC_SPEC.md, see Section 4)
4. `docs/ON_SUITE_SPEC.md` - Application suite specification (all 7 applications, UI language)
5. `docs/ON_SDK_SPEC.md` - SDK specification (C API, C++ wrappers, language bindings)
6. `docs/DEVELOPMENT_PLAN.md` - Implementation roadmap (M0-M14 milestones with scope/tests/deliverables)
7. `docs/TEST_PLAN.md` - Test plan (50+ test scenarios, test matrix, execution priorities)
8. `AGENTS.md` - This file (repository rules, module-specific instructions, risk register)

## Agent Coordination Rules
- Do not allow concurrent agents to edit the same core interfaces without coordination
- Every major module requires code review (pull request, at least 1 reviewer approval)
- Use Git branches and pull requests for all changes
- Never force-push the main branch
- Maintain a changelog and architecture decision records (ADRs in `docs/adr/`)
- Milestone completion reports required before moving to next phase (fill in DEVELOPMENT_PLAN.md completion section for each M#)
- Maximum 2 concurrent agents editing different modules per turn (to prevent merge conflicts)
- If two agents target the same file, the second must re-read the file (expectRevision) and apply patches to the updated content

## Module-Specific Instructions

### core/
- C++20 implementation of ON transport protocol
- UDP + optional QUIC DATAGRAM for WAN
- Packetization, depacketization, fragmentation, reassembly
- Bounded frame queues with deadline-aware expiration
- NACK + selective retransmission, optional FEC
- Congestion control and packet pacing
- Session management, connection statistics
- Audio/video synchronization, multi-source handling
- LAN vs WAN transport profiles
- Build: `cd build && cmake .. -DON_CORE=ON && make -j$(nproc)`
- Test: `cd build && make test` (CTest-based)

### codec/
- ONC (ON Codec) experimental proprietary video codec
- Codec abstraction layer API supporting: H.264, HEVC, AV1, ONC, JPEG
- Hardware acceleration: NVENC/NVDEC, Quick Sync, AMF, MediaCodec
- Software fallbacks for all backends
- Encoder/decoder creation, configuration, frame submission
- Build: `cd build && cmake .. -DON_CODEC=ON && make -j$(nproc)`
- Test: `./tests/run_tests --codec-conformance`

### sdk/
- C API with stable binary interface
- C++ wrapper classes
- C# bindings (SWIG or hand-written)
- Python bindings (ctypes / cffi)
- Android Kotlin/JNI API
- Documentation in `docs/` with examples
- Build: `cd build && cmake .. -DON_SDK=ON && make -j$(nproc)`
- Test: `./tests/run_tests --sdk-api-compat`

### audio/
- PCM, Opus support
- 48 kHz professional audio
- Configurable channel count (up to 32)
- Audio timestamps, clock synchronization, drift correction
- Independent audio streams, A/V sync
- Build: `cd build && cmake .. -DON_AUDIO=ON && make -j$(nproc)`

### apps/
- Build individual applications with `option(BUILD_ON_APP "Build ON AppName" OFF)` + `add_subdirectory(apps/appname)`
- Build ON Studio: `cmake .. -DBUILD_ON_STUDIO=ON`
- Build ON Mobile: `cmake .. -DBUILD_ON_MOBILE=ON`
- Build ON Monitor: `cmake .. -DBUILD_ON_MONITOR=ON`
- etc.

### servers/
- Discovery, STUN, TURN, ICE, DTLS-SRTP servers
- Build individually or as part of full project

### tests/
- Unit tests for all modules
- Integration tests (cross-module)
- Packet corruption tests
- Packet loss tests
- Jitter tests
- Reconnection tests
- Codec conformance tests
- Cross-platform tests
- Long-duration stability tests
- Multistream tests
- Security tests
- Performance benchmarks
- Build: `cd build && cmake .. -DTOOLS=ON && make -j$(nproc) && make test`

## Change Log
- **v0.1.0-planning** (this version): Initial repository structure, all specification documents, architecture, risk register, development plan, test plan, monorepo setup
- **All future changelog entries** follow semantic versioning with detailed descriptions of user-visible changes

## Architecture Decision Records (ADR) - to be created as needed
- ADR-001: C++20 for core (decided 2024-01-01: modern features, no legacy baggage, compiler support widespread)
- ADR-002: UDP + QUIC DATAGRAM for transport (decided 2024-01-01: avoids TCP head-of-line blocking, works with existing infrastructure)
- ADR-003: Proprietary ONC codec over H.264/AV1 (decided 2024-01-01: full control over latency profile, experimental, patent-clear)
- ADR-004: Two-profile transport (LAN=min latency, WAN=resilience) (decided 2024-01-01: different network environments have diametrically opposite requirements)
- ADR-005: C API stable, C++ wrapper on top (decided 2024-01-01: binary compatibility across versions is non-negotiable requirement)
- ADR-006: mDNS/DNS-SD for LAN, ICE/STUN/TURN for WAN (decided 2024-01-01: no single transport works for both LAN and Internet NAT traversal)
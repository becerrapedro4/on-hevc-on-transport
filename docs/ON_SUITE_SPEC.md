# ON Application Suite Specification (v0.1)

## Overview
All ON applications share a common visual language and use the ON SDK for all transport, codec, and discovery functionality. Applications are modular and can be mixed/matched.

## Common UI Design Language

### Visual Properties
- **Theme**: Dark theme (primary #1a1a1a, secondary #2d2d2d, accent #0066ff)
- **Typography**: System UI font, scaled for readability
- **Icons**: 24px grid, stroke-based, consistent weight
- **Spacing**: 8px base unit, consistent vertical rhythm
- **Corners**: 4px border radius throughout
- **Shadows**: Subtle, 2px offset, 20% opacity

### Layout Principles
- Responsive: minimum 320px, scale to 4K+
- Source list left/center-right panel split
- Connection bar top persistently visible
- Statistics inline, not modal
- No modal dialogs for routine operations

### Shared Components
- **ConnectionIndicator**: online/offline status with timestamp
- **SourceCard**: each source with name, type, stats, disconnect
- **StatsBar**: FPS, resolution, bitrate, packet loss, jitter, latency
- **QualityControl**: bitrate slider, FPS selector, QP/OQ quantizer
- **CodecSelector**: H.264/HEVC/AV1/ONC profile selector
- **DiscoveryPanel**: mDNS/DNS-SD discovered sources

## ON Studio (Professional Desktop Transmitter/Receiver)

### Window Layout (Default)
```
+=========================================================================+
|  Connection Bar (persistent)                                            |
|  [Discover] [Connect] [Source: 3]  [Stats: On/Off]                     |
+-------------------------------------------------------------------------+
|  Source List (collapsible, 25% width)       |  Preview Area (75%)       |
|  -----------------------------------------  |  +--------------------+  |
|  [Camera] [Screen] [Audio] [Multiview]       |  |  Stream #1         |  |
|                                              |  |  Preview         |  |  |
|                                              |  |  FPS: 30  | Bit: 5Mbps|  |  |
|  +--------------------+                     |  +--------------------+  |  |
|  |  Source #1         |                     |  |  Stream #2         |  |  |
|  |  Camera 1080p 30   |                     |  |  Bitrate: 8Mbps    |  |  |
|  |  ⬤ Online          |                     |  +--------------------+  |  |
|  +--------------------+                     |  |  Stream #3         |  |  |
|                                              |  |  Resolution: 1920x |  |  |
|  +--------------------+                     |  |  1080p  | 30fps  |  |  |
|  |  Source #2         |                     |  +--------------------+  |  |
|  |  Screen 1920x1080  |                     |  [Disconnect All]    |  |
|  |  ⬤ Online          |                     +--------------------+  |
|  +--------------------+                                                     |
|  ... more sources ...                                                       |
+=========================================================================+
```

### Features

#### Camera Capture
- Select connected camera (UVC, built-in, external)
- Resolution selection: 480p, 720p, 1080p, 4K
- FPS selection: 15, 24, 30, 60
- Video format: MJPG, YUY2, NV12 (camera-dependent)
- ONC encoding mode selection: LIVE/EFFICIENT/STUDIO
- Hardware acceleration: detect and use NVENC/Quick Sync/AMF

#### Screen Capture
- Entire screen or window selection
- Region drag-select for custom capture
- FPS: 5, 10, 15, 30 (lower for screen to reduce bandwidth)
- Cursor capture: on/off toggle
- Share mode: full screen / application window / region

#### Audio Capture
- Select audio input device
- Channel count: stereo (2) or mono (1)
- Sample rate: 48000 Hz (professional standard)
- Audio level meters (peak/RMS) in UI
- Audio silence suppression (optional)

#### Multimedia Source Publishing
- Publish local sources to network
- Publish bitrate limits per source
- Priority per source (1-7)
- Source naming and renaming
- Description/text per source

#### Multiple Incoming Streams
- Auto-discover available ON sources on network
- Click to connect/accept
- Maximum 16 simultaneous incoming streams
- Layout options: grid (4, 9, 16), vertical/horizontal split
- Each stream independent stats and controls

#### Preview
- Real-time preview of local capture
- Preview toggle: show/self-view
- Preview resize and position
- Delay indicator (network latency estimate)

#### Encoder Configuration
- Codec selector: H.264, HEVC, AV1, ONC
- Profile selector per codec
- Bitrate control: constant, VBR, CBF, CRF
- Quality quantizer (QP): 10-51 range
- FPS selector
- Keyframe interval (GOP size)
- Rate control mode
- Target bitrate (Mbps)

#### Receiver Configuration
- Per-stream configuration independent
- Decode codec selection (may differ from encode)
- Hardware acceleration for decode
- Audio output device selection
- Picture-in-picture mode

#### Quality and Bitrate Controls
- Real-time bitrate display (current vs. target)
- Bitrate history graph (last 10 seconds)
- Adaptive bitrate: on/off
- Quality-preserving bitrate reduction when network degrades

#### Connection Management
- Connect: discover → select → connect
- Reconnect: automatic after network loss
- Disconnect: manual or error
- Session statistics: RTT, loss, jitter, throughput
- Connection quality indicator (color-coded)

#### Source Discovery
- mDNS/DNS-SD browse on LAN
- Visible sources list with names/types
- Filter by codec support, capabilities
- One-click connect to discovered source

#### Stream Statistics
- Per-stream: FPS, resolution, bitrate
- Per-stream: packet loss (%), jitter (ms)
- Per-stream: RTT (ms), latency (ms)
- Per-source: connection quality grade
- Export statistics: CSV, JSON

## ON Mobile (Native Android Application)

### Screen Layout
```
+=========================================================================+
|  Top Bar: App name  |  Connection status        |  Menu     |
+-------------------------------------------------------------------------+
|  Camera toggle  |  Switch camera (front/rear)         |  Mode     |
|  [Front]        |  [Rear]                                           [Screen]|
+-------------------------------------------------------------------------+
|  Preview: local camera capture (resizable)                              |
|  +----------------------------------------+                              |
|  |  Camera feed                                  |                              |
|  |  FPS: 30  |  Bitrate: 4.2Mbps                  |                              |
|  +----------------------------------------+                              |
+-------------------------------------------------------------------------|
|  Bottom Tab Bar:  Home  |  Streams  |  Settings                              |
+=========================================================================+
```

### Features

#### Front/Rear Camera
- Switch between front and rear cameras
- Resolution selection (camera-dependent: 720p, 1080p, 4K available)
- Flash toggle (rear camera only)
- Focus/tap-to-expose (user taps preview)
- White balance mode: auto/incandescent/fluorescent/ daylight

#### Screen Capture (where Android permits)
- Screen record permission required
- Audio capture from system audio
- Pause/resume screen capture
- Floating window for screen capture (API 33+)

#### Audio Transmission
- Audio input from microphone
- Audio level meter in preview
- Audio quality selection: normal/high
- Audio codec: Opus (primary) or AAC fallback

#### ON Reception
- Browse available ON sources on network
- Connect to selected source
- Multiview mode: up to 4 simultaneous incoming streams
- Each stream independent controls

#### Multiview Monitoring
- 2x2 grid of incoming streams
- Tap to focus/select individual stream
- Stream name and stats per pane
- Rotate/mirror per stream

#### Resolution and FPS Selection
- Per-stream resolution selection
- Per-stream FPS selection (30/60 where supported)
- Adaptive: auto-select based on network

#### Bitrate Limits
- Set maximum bitrate per stream
- Current bitrate display
- Adaptive bitrate: auto-adjust based on network

#### Hardware Encoding/Decoding
- Detect and use MediaCodec hardware encoding
- Detect and use MediaCodec hardware decoding
- Fallback to software if hardware unavailable or overloaded
- GPU acceleration where available

#### Background Operation
- Where Android permits: keep connection alive
- Foreground service notification when sending in background
- Reconnection on resume from background
- Battery optimization whitelist required

#### Reconnection and Connection Status
- Visual connection status (disconnected/connecting/online)
- Automatic reconnection after network loss
- Manual reconnect button
- "Last connected" quick-connect
- Connection timeout and error messages

## ON Monitor (Professional Multiview Application)

### Layout Options
- 4-source grid (2x2)
- 9-source grid (3x3)
- 16-source grid (4x4)
- Vertical split: 2 or 3 columns
- Horizontal split: 2 or 3 rows
- Picture-in-picture: one large, others small

### Per-Source Statistics
For each incoming source:
- FPS (current, average, last 10s)
- Resolution (width x height)
- Incoming bitrate (Mbps, current average, peak)
- Packet loss (% over last second, last 10 seconds)
- Jitter (ms, statistical calculation)
- Latency estimate (ms, glass-to-glass)
- Audio meters (peak/RMS per channel)
- Connection status indicator (color: green/yellow/red)
- Source name/identifier

### Layout Configuration
- Drag-and-drop source repositioning
- Save/load layout presets (4/9/16 configurations)
- Priority ordering (high-priority sources larger)
- Auto-arrange by priority

### Connection Status Per Source
- Each source independent connection state
- Color-coded: green=excellent, yellow=degraded, red=poor
- Hover/tooltip with detailed stats
- Auto-connect last connected sources on startup

### Audio Mixing (Monitor Only)
- Mix all incoming audio streams to single output
- Per-source audio level meter
- Mute solo per source
- Audio balance control

### Export and Reporting
- Snapshot: save current layout as image
- Export statistics: per-source CSV/JSON
- Session report: duration, sources, quality metrics
- Diagnostics: one-click network and codec test

## ON Router (IP Audiovisual Routing Application)

### Source Selection
- Browse available ON sources on network
- Filter by codec, resolution, capabilities
- Search by name/description
- Favorite/source grouping

### Destination Selection
- Select output destination (another ON instance, display, recorder)
- One-to-many distribution: same source to multiple destinations
- Route priority: higher priority sources get bandwidth first

### One-to-Many Distribution
- Single source → multiple simultaneous recipients
- Per-recipient bitrate adaptation
- Heterogeneous recipient support (different codecs, qualities)
- Bandwidth management across all streams

### Routing Groups
- Create routing groups: "Studio A", "Studio B", "All Rooms"
- Group membership: sources and destinations assigned to groups
- Group-level controls: mute, pause, bandwidth limit
- Cross-group routing rules

### Live Source Switching
- Switch active source on-air
- Transition effect: cut, fade (0.5s, 1s, 2s)
- Preview mode: select next source before going live
- Switchable by index or name

### Bandwidth Management
- Total bandwidth limit for router
- Per-source bandwidth cap
- Quality degradation order when bandwidth exceeded
- Priority-based scheduling (higher priority = better quality)

### Source Priority
- Each source assigned priority 1-7
- Priority 7: highest (key talent, main camera)
- Priority 1: lowest (secondary, backup)
- Priority affects: bitrate allocation, stream order, drop order

### Connection Status Per Route
- Each route shows: connected, bandwidth, quality, latency
- Route health color: green/yellow/red
- Failure auto-recovery or alert

## ON Recorder (Multichannel Professional Recording System)

### Input Configuration
- Six or more simultaneous inputs
- Each input: source selection, codec, quality, bitrate
- Audio recording per input (selectable tracks)
- Configurable codecs per input (H.264/HEVC/AV1/ONC)
- Configurable quality per input (QP or CRF)

### Independent Recording Per Source
- Each source recorded to separate file
- File naming: sourceName_YYYYMMDD_HHMMSS.ts (or .mp4/.mkv)
- Per-source recording settings independent
- Recording start/stop per source or all simultaneously

### Audio Recording
- Multi-channel audio: up to 32 channels selectable
- Audio sync per source (timestamp-based)
- Audio format: WAV (uncompressed) or AAC (compressed)
- Audio track per source in multi-file output

### Timestamp Synchronization
- Global clock synchronized across all recording inputs
- Per-source timestamp offset correction
- File-level timecode metadata
- Recovery after interruption: re-sync on restart

### Configurable Codecs Per Input
- Each input independently selects: H.264, HEVC, AV1, ONC
- Codec choice affects: file size, quality, CPU usage
- Default: ONC LIVE for lowest latency, H.264 for compatibility

### Configurable Quality Per Input
- Per-input quality setting (QP 10-51, or CRF)
- Quality visible in filename or metadata
- Balance quality vs. storage across all inputs

### Automatic File Segmentation
- Files segmented by duration: 10 min, 30 min, 1 hr user-configurable
- Segment overlap: last 2 seconds continuity between segments
- New file auto-created when segment limit reached
- Old segments preserved, not deleted during recording

### Disk Monitoring
- Free disk space monitoring (GB free, percentage)
- Warning threshold: 20% free, 10% critical
- Automatic action: oldest segments first to delete (configurable)
- Pause recording when disk full (configurable)
- Per-input disk usage tracking

### Recovery After Interruption
- Crash recovery: last segment restored, recording resumes
- Power loss: journaling of recorded segments
- Missing segments: gap detection and reporting
- Resume from last good segment timestamp

### Recording Status and Statistics
- Per-input: recording duration, file size, frame count
- Per-input: dropped frames, sync errors
- Global: total recording time, total storage used
- Export statistics: per-source CSV, session summary
- Log file: detailed events during recording session

## ON Control (Centralized Management Application)

### Device Discovery
- mDNS/DNS-SD browse all ON devices on network
- List with: device name, model, software version, capabilities
- Filter by: platform (Windows/Linux/Android), codec support
- One-click connect to any discovered device

### Source Management
- Add/remove sources from central registry
- Source: name, type, location, owner, capabilities
- Tags/labels for source categorization
- Source permissions: who can connect/transmit

### Remote Configuration
- Connect to any ON device on network
- Remotely configure encoder settings
- Remotely configure decoder settings
- Remotely start/stop recording
- Remotely switch sources (Router mode)

### Profile Management
- Create named profiles: "Live Broadcast", "Recording", "Low Bandwidth"
- Profile contains: codec, bitrate, quality, GOP, priority settings
- Apply profile to single source or all sources
- Share profiles between devices/users
- Profile versioning and history

### Connection Management
- Global connection overview: all connected devices
- Per-device connection status
- Kill connection: terminate remote session
- Bandwidth overview: total in/out per device
- Session timeout settings

### Monitoring
- Real-time view of all active streams
- Per-device statistics: FPS, bitrate, loss, jitter, latency
- Alerts: connection loss, bandwidth exceeded, disk full
- Log viewing: filtered by device, event type, time range

### Session Control
- Start/stop session across all devices
- Session: shared configuration, synchronized start
- Session end: clean disconnect, resources freed
- Multi-user session: moderator controls, participant views

### Auditing and Logs
- Operation log: who did what, when
- Configuration change log
- Connection event log (connect/disconnect/reconnect)
- Error log: filtered, searchable, exportable
- Export audit trail: CSV, JSON

## ON Diagnostics (Professional Network and Codec Testing)

### Bandwidth Testing
- Upload test: measure sustained throughput to server
- Download test: measure sustained throughput from server
- Configured duration: 10s, 30s, 60s, 5min
- Results: avg throughput, peak, minimum, samples
- Graph: throughput over time during test

### Packet Loss Testing
- Transmit known pattern of frames with increasing loss rates
- Measure received loss rate vs. sent
- Test FEC recovery effectiveness
- NACK/retransmission effectiveness measurement
- Results: loss % with/without FEC, with/without NACK

### Jitter Measurement
- Send sequence of frames with constant inter-send time
- Measure arrival time variance (jitter)
- Report: mean deviation, max deviation, p90, p95, p99
- Configurable jitter amplitude: 0ms, 5ms, 10ms, 20ms, 50ms

### RTT Measurement
- Exchange SESSION_INIT/HEARTBEAT packets
- Measure round-trip time per exchange
- Smoothed RTT, RTT variance
- Configurable count: 10, 100, 1000 exchanges
- Graph: RTT over time

### Latency Analysis
- Glass-to-glass latency: capture → display
- Network transport latency: send → receive timestamp
- Include codec encode + decode latency
- Separate measurement paths:
  - Encode latency only
  - Decode latency only
  - Transport latency only (timestamp diff)
- Target: LAN 20-50 ms glass-to-glass

### Codec Benchmarks
- Encode/decode test sequences (same as SDK benchmarks)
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

## Application Feature Matrix

| Feature | ON Studio | ON Mobile | ON Monitor | ON Router | ON Recorder | ON Control | ON Diagnostics |
|---------|-----------|-----------|------------|-----------|-------------|------------|----------------|
| Camera capture | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ |
| Screen capture | ✅ | ✅ (where permitted) | ❌ | ❌ | ❌ | ❌ | ❌ |
| Audio capture/transmission | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ |
| Multiview reception | ✅ (up to 16) | ✅ (up to 4) | ✅ (4/9/16) | ❌ | ❌ | ❌ | ❌ |
| Source discovery | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| Encoder configuration | ✅ | ✅ (limited) | ❌ | ❌ | ✅ (per input) | ✅ | ❌ |
| Decoder configuration | ✅ | ✅ (limited) | ❌ | ❌ | ✅ (per input) | ❌ | ❌ |
| Connection management | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ❌ |
| Bandwidth/quality controls | ✅ | ✅ | ❌ | ✅ | ✅ | ✅ | ❌ |
| Recording | ❌ (separate app) | ❌ | ❌ | ❌ | ✅ | ❌ | ❌ |
| Routing/switching | ❌ | ❌ | ❌ | ✅ | ❌ | ❌ | ❌ |
| Network diagnostics | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅ |
| Multistream support | ✅ | ✅ (limited) | ✅ | ✅ | ✅ (6+) | ❌ | ✅ |
| Professional stats | ✅ | ✅ (limited) | ✅ | ✅ | ✅ | ✅ | ✅ |

## Development Priority Order

1. **ON Studio** - Foundation application, proves core SDK functionality
2. **ON Mobile** - Android platform, extends reach
3. **ON Monitor** - Multiview capability, proves multi-stream handling
4. **ON Router** - Routing and distribution, proves one-to-many
5. **ON Recorder** - Multichannel recording, proves persistence
6. **ON Control** - Central management, proves device orchestration
7. **ON Diagnostics** - Testing and validation, proves reliability

Each application depends on the SDK being stable and the core transport being verified. The first three (Studio, Mobile, Monitor) are the minimum viable suite.

## UI/UX Notes

- All applications share: connection bar at top, source list/logic, statistics format
- Dark theme consistent across all platforms
- Android: native navigation pattern, hardware back button support
- Keyboard shortcuts for desktop (Ctrl+O, Ctrl+S, etc.)
- Touch-friendly targets minimum 48dp high on mobile
- Focus indicators for accessibility (WCAG AA compliant)
- No auto-play video with sound (user gesture required first)
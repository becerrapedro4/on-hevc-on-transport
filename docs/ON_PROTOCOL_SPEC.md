# ON Protocol Specification (v0.1)

## Overview
The ON protocol is a hybrid codec + low-latency UDP transport for professional real-time audiovisual transmission over IP networks. It distinguishes between LAN (minimum latency) and WAN (controlled latency, congestion safety, connection resilience) transport profiles.

## Packet Format (Binary, Versioned)

Each ON packet begins with an 18-byte header:

```
+---------------+-------------------------------+------------------+
|  Version (1)  |  Type (2)  |  Stream ID (2)  | Frame ID (3)     |
+---------------+----------+------------------+--------------------+
|  Seq Num (4)  |  Timestamp (4)  |  Payload Len (2)  |  ...
+---------------+----------+-------------------+--------------------+
|                         Payload (variable)                         |
+----------------------------------------------------------------------+
```

### Fields

| Field | Size | Description |
|-------|------|-------------|
| Version | 1 byte | Protocol version (must be 1 for v0.1) |
| Type | 2 bytes | Packet type (see below) |
| Stream ID | 2 bytes | Identifier for the audio/video stream (per session) |
| Frame ID | 3 bytes | Identifier for the frame within a stream |
| Seq Num | 4 bytes | Sequence number for loss detection |
| Timestamp | 4 bytes | Capture timestamp in milliseconds (source clock) |
| Payload Len | 2 bytes | Length of payload in bytes |
| Payload | variable | Encoded frame data or control data |

### Packet Types (2 bytes, big-endian)

| Value | Name | Direction | Description |
|-------|------|-----------|-------------|
| 0x0001 | DATA | Both | Encoded video/audio frame |
| 0x0002 | NACK | Receiver | Request retransmission of missing frames |
| 0x0003 | FEC | Sender | Forward Error Correction symbols |
| 0x0004 | SESSION_INIT | Both | Initialize a new session |
| 0x0005 | SESSION_ACCEPT | Both | Accept session initiation |
| 0x0006 | SESSION_TERMINATE | Either | Terminate session |
| 0x0007 | HEARTBEAT | Both | Keep-alive, detect dead peers |
| 0x0008 | STATS | Both | Performance statistics report |

## Transport Profiles

### LAN Profile (Minimum Latency)
- UDP only, no congestion control
- Packetization interval: 1-2 ms
- No NACK/retransmission (latency too high)
- Optional minimal FEC (1 parity packet per 4 data packets)
- Max hops: 1 (same LAN segment)
- Priority: minimize end-to-end latency
- Target glass-to-glass: 20-50 ms

### WAN Profile (Controlled Latency, Resilience)
- UDP with congestion control and packet pacing
- Selective NACK + retransmission (after 2x nominal RTT)
- Optional FEC (2 parity per 8 data packets)
- ICE/STUN/TURN for NAT traversal
- QUIC DATAGRAM where available
- Session establishment with TLS-SRTP
- Max hops: unlimited (Internet)
- Priority: resilience + controlled latency
- Target glass-to-glass: 50-150 ms

## Stream and Frame Identification

### Stream Identifier
- 16-bit per-session identifier
- Assigned during SESSION_INIT
- Uniqueness guaranteed within a session
- Recycled after session termination

### Frame Identifier
- 24-bit monotonically increasing per stream
- Wraps after 16M frames (unlikely in practice)
- Used for NACK targeting and FEC generation

## Fragmentation and Reassembly

### Fragmentation Threshold
- Maximum payload per packet: 1190 bytes ON (1180 bytes of encoded data after the 10-byte fragment header; MTU-safe for typical Ethernet) [code: core/include/on_udp.h kChunkSize]
- Larger frames fragmented across multiple packets
- Fragment sequence number in lower bits of Type field (0xF000 mask)
- First fragment has MSB set, subsequent fragments clear

### Reassembly Rules
- Reassemble window: 100 ms (discard stale fragments) [code: apps/hevc_stream/receiver.cpp --frame-timeout default]
- Out-of-order fragments buffered per frame
- Complete frame only emitted when all fragments received or timeout
- Partial frames never emitted

## Bounded Frame Queues

### Policy
- Maximum queue depth per source: 30 frames
- Oldest frame dropped when queue full (newest retained)
- Each frame carries deadline timestamp
- Frame expired beyond deadline discarded
- Dropped frames counted in statistics

### Deadline-Aware Expiration
- Capture timestamp + 3x target latency = deadline
- Example: 20 ms target latency → 60 ms deadline
- Expired frames logged, not emitted
- A/V sync maintained by timestamp alignment

## Packet Loss Detection

### Sequence Number Gaps
- Receiver tracks expected vs. received sequence numbers
- Gap of 1+ frames triggers NACK
- NACK sent after 2 RTT samples or 100 ms, whichever is first
- Cumulative NACKs suppressed (one NACK per gap)

### NACK Format
- Packet Type: 0x0002
- Single Field: missing Frame ID (3 bytes)
- Receiver may request multiple frames in separate NACKs
- NACKs reliable only via transport-level retry

## Selective Retransmission

### On NACK Reception
- Sender identifies missing frame by Frame ID
- Re-transmits exact same packet containing the frame
- Retransmission tagged with same Frame ID + incremented Seq Num
- Maximum 3 retransmission attempts per frame
- After 3 failures, frame marked "lost" in statistics

### Retransmission Window
- Retransmissions only within 2 seconds of original send
- After 2 seconds, frame considered lost and removed from queue
- Prevents unbounded memory growth

## Optional FEC (Forward Error Correction)

### FEC Packet Structure
- Type: 0x0003
- Contains XOR of N original data packets
- Parity ratio: 1:4 LAN, 2:8 WAN
- Receiver applies XOR to recover any single lost packet
- FEC packets sent at regular intervals (every 100 ms)

### FEC Recovery
- Receiver applies XOR of received + FEC packets
- Recovery successful if ≤ parity packets lost in group
- Recovery failure → NACK sent for unrecoverable frames

## Congestion Control and Packet Pacing

### Algorithm (UDP-based, Reno-inspired)
- Sender maintains congestion window (cwnd)
- cwnd increased cautiously after ACK (1 MSS per RTT)
- cwnd decreased on packet loss (halved)
- Slow start threshold (ssthresh) adjusted accordingly
- Packet pacing: inter-packet spacing respects cwnd / rate

### Pacing Timer
- Minimum inter-packet time: RTT / cwnd
- Prevents burst sending that triggers packet loss
- Adapts dynamically to network conditions

### Connection Metrics Tracked
- RTT (round-trip time, smoothed)
- Packet loss rate (%)
- Bandwidth estimate (bytes/sec)
- cwnd (congestion window MSS)
- ssthresh (slow start threshold)

## Session Management

### Session Initiation (SESSION_INIT)
1. Initiator sends SESSION_INIT with:
   - Protocol version (1)
   - Preferred profile (LAN=0, WAN=1)
   - Audio sample rate
   - Video width/height/fps
   - Supported codecs list
   - Client identity (hostname or UUID)
2. Responder sends SESSION_ACCEPT or SESSION_TERMINATE
3. On ACCEPT, both sides begin data transmission

### Session Properties
- Unidirectional or bidirectional media flow
- Per-session stream identifiers
- Configurable per-stream codec, quality, bitrate
- Heartbeat interval: 2 seconds (misses → session teardown)
- Session timeout: 30 seconds no data → tear down

### Session Termination
- SESSION_TERMINATE packet exchanged
- All queues drained and flushed
- Resources freed on both sides
- Statistics reported final time

## Audio/Video Synchronization

### Common Clock Source
- Sender captures timestamps in milliseconds
- Receiver uses timestamps for sample presentation
- Drift correction: adjust clock based on RTT measurements
- Max drift tolerance: 0.1% (1 ms per second)

### A/V Sync Mechanism
- Each frame carries capture timestamp
- Receiver buffers frames to aligned timestamps
- Audio frames presented at their timestamp
- Video frames presented at their timestamp
- If video ahead of audio: drop video frame (or hold audio)
- If audio ahead of video: buffer video until audio catch-up

### Multi-Source Synchronization
- Global clock derived from sender
- Each source independent but timestamps aligned
- Receiver tracks per-source sync error
- Drift correction applied per source

## Multi-Source Handling

### Simultaneous Streams
- Each source has independent Stream ID
- Packets interleaved in send order per source
- Receiver processes streams independently
- Per-source queue depth and deadline tracking
- Statistics per source: loss, jitter, latency

### Priority Handling
- Each source assigned priority (1-7, 7=highest)
- Higher priority frames sent first
- Lower priority frames subject to earlier drop
- Priority carried in packet header (3 bits in Type field)

## Multicast Support (Optional)

### Multicast Mode
- LAN profile only (WAN multicast not standardized)
- Group address assigned per session
- Senders transmit to multicast group
- Receivers join via mDNS/DNS-SD
- No NACK/retransmission in multicast
- FEC packets sent to group address
- TTL limited to 1 (local LAN only)

## Wire-Format Changes Documentation

### Versioning
- Protocol version byte in every packet
- Increment version on any wire-format change
- Backwards compatible changes: new optional fields at end
- Breaking changes: new protocol version number
- Receivers must support last 2 protocol versions

### Change Log
- All wire-format changes documented in `docs/CHANGES.md`
- Each change: version bump, reason, migration guide
- Zero-downtime upgrades via version negotiation in SESSION_INIT

## Security Considerations

### Authentication
- Session initiation includes TLS mutual authentication
- Certificates validated against trusted CA
- Session keys derived from TLS handshake
- Replay protection via sequence numbers + timestamps

### Encryption
- SRTP (Secure Real-time Transport) over UDP
- AES-256-GCM for confidentiality + integrity
- Keys established via TLS handshake
- Per-session key rotation

### Replay Protection
- Sequence numbers monotonically increasing
- Receiver rejects packets with old sequence numbers
- Timestamp window: ±500 ms tolerance
- Replay attempts logged and counted

## LAN vs WAN Profile Summary

| Feature | LAN | WAN |
|---------|-----|-----|
| Transport | UDP only | UDP + ICE/STUN/TURN + QUIC |
| Congestion Control | None (minimal FEC) | Reno-inspired, pacing |
| Retransmission | None (latency critical) | Selective NACK after 2×RTT |
| FEC | 1 parity / 4 data | 2 parity / 8 data |
| NAT Traversal | Direct UDP | ICE/STUN/TURN |
| Security | DTLS-SRTP | DTLS-SRTP |
| Max Latency Target | 20-50 ms | 50-150 ms |
| Multicast | Supported | Not supported |
| Recommended MTU | 1500 | 1200 (path MTU discovery) |
